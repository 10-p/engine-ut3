/*=============================================================================
	HlslCompilerVkd3d.cpp: compiling shaders for the Direct3D 9 shader platform without D3DX, with the HLSL
	compiler of vkd3d (Thirdparty/vkd3d). It writes the same kind of bytecode, with its constant table, so
	what is compiled here is cached and drawn as what D3DX compiled is.
=============================================================================*/

#include "EnginePrivate.h"

#if UT3_WITH_VKD3D

#include "vkd3d_shader.h"

/** The text of a shader file as the compiler takes it, in an array of its own. */
static ANSICHAR* Vkd3dSourceText( const FString& InText, INT& OutLength )
{
	// vkd3d takes an attribute before a loop only; "[isolate]" before a block is a hint D3DX itself ignores.
	const FString Text = InText.Replace( TEXT("[isolate]"), TEXT("") );
	OutLength = Text.Len();
	ANSICHAR* Ansi = new ANSICHAR[OutLength + 1];
	appStrncpyANSI( Ansi, TCHAR_TO_ANSI(*Text), OutLength + 1 );
	return Ansi;
}

/** An #include: a file the compile's environment supplies (Material.usf, VertexFactory.usf), else one of Engine/Shaders. */
static int Vkd3dOpenInclude( const char* Filename, bool bLocal, const char* ParentData, void* Context, struct vkd3d_shader_code* Out )
{
	const FShaderCompilerEnvironment& Environment = *(const FShaderCompilerEnvironment*)Context;
	const FString Name( ANSI_TO_TCHAR(Filename) );
	const FString* Override = Environment.IncludeFiles.Find( Name );
	INT Length = 0;
	Out->code = Vkd3dSourceText( Override ? *Override : LoadShaderSourceFile(*Name), Length );
	Out->size = Length;
	return VKD3D_OK;
}

static void Vkd3dCloseInclude( const struct vkd3d_shader_code* Code, void* Context )
{
	delete [] (ANSICHAR*)Code->code;
}

/**
 * Reads the constant table of a compiled shader into the parameter map, as the Direct3D compiler's path does from
 * D3DX's table object: samplers by their register, other constants by the bytes of four floats per register.
 */
static void Vkd3dReadConstantTable( const DWORD* Tokens, INT NumTokens, FShaderParameterMap& ParameterMap )
{
	// (the version token, then comments: the table is the comment that starts with "CTAB")
	for( INT TokenIndex=1; TokenIndex<NumTokens; )
	{
		const DWORD Token = Tokens[TokenIndex];
		if( (Token & 0xFFFF) != 0xFFFE )
		{
			break;
		}
		const INT NumCommentTokens = (Token >> 16) & 0x7FFF;
		const DWORD* Comment = Tokens + TokenIndex + 1;
		if( NumCommentTokens >= 8 && TokenIndex + 1 + NumCommentTokens <= NumTokens && Comment[0] == 0x42415443 /* "CTAB" */ )
		{
			const BYTE* Table = (const BYTE*)(Comment + 1);
			const INT TableSize = (NumCommentTokens - 1) * sizeof(DWORD);
			const DWORD NumConstants = *(const DWORD*)(Table + 12);
			const DWORD InfoOffset = *(const DWORD*)(Table + 16);
			for( DWORD ConstantIndex=0; ConstantIndex<NumConstants; ConstantIndex++ )
			{
				const BYTE* Info = Table + InfoOffset + ConstantIndex * 20;
				if( Info + 20 > Table + TableSize )
				{
					break;
				}
				const DWORD NameOffset = *(const DWORD*)Info;
				const WORD RegisterSet = *(const WORD*)(Info + 4);
				const WORD RegisterIndex = *(const WORD*)(Info + 6);
				const WORD RegisterCount = *(const WORD*)(Info + 8);
				if( NameOffset >= (DWORD)TableSize )
				{
					continue;
				}
				const TCHAR* Name = ANSI_TO_TCHAR( (const ANSICHAR*)(Table + NameOffset) );
				if( RegisterSet == 3 /* a sampler */ )
				{
					ParameterMap.AddParameterAllocation( Name, 0, RegisterIndex, RegisterCount, RegisterIndex );
				}
				else
				{
					ParameterMap.AddParameterAllocation( Name, 0, RegisterIndex * sizeof(FLOAT) * 4, RegisterCount * sizeof(FLOAT) * 4, 0 );
				}
			}
		}
		TokenIndex += 1 + NumCommentTokens;
	}
}

/** The number of instructions of a compiled shader: its tokens walked, comments and declarations left out. */
static UINT Vkd3dCountInstructions( const DWORD* Tokens, INT NumTokens )
{
	UINT NumInstructions = 0;
	for( INT TokenIndex=1; TokenIndex<NumTokens; )
	{
		const DWORD Token = Tokens[TokenIndex];
		const DWORD Opcode = Token & 0xFFFF;
		if( Opcode == 0xFFFF /* end */ )
		{
			break;
		}
		if( Opcode == 0xFFFE /* comment */ )
		{
			TokenIndex += 1 + ((Token >> 16) & 0x7FFF);
			continue;
		}
		if( Opcode != 31 /* dcl */ && Opcode != 81 /* def */ && Opcode != 48 /* defi */ && Opcode != 47 /* defb */ )
		{
			NumInstructions++;
		}
		TokenIndex += 1 + ((Token >> 24) & 0xF);
	}
	return NumInstructions;
}

UBOOL Vkd3dCompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment,
	FShaderCompilerOutput& Output,
	UBOOL bSilent
	)
{
	if( Target.Platform != SP_PCD3D_SM3 )
	{
		return FALSE;
	}

	// The environment's definitions, and the ones the Direct3D path adds. Attributes before statements are off,
	// as for Direct3D's older compiler: vkd3d takes them before loops only.
	TArray<ANSICHAR*> Strings;
	TArray<vkd3d_shader_macro> Macros;
	for( TMap<FName,FString>::TConstIterator DefinitionIt(Environment.Definitions); DefinitionIt; ++DefinitionIt )
	{
		const FString Name = DefinitionIt.Key().ToString();
		const FString Definition = DefinitionIt.Value();
		ANSICHAR* AnsiName = new ANSICHAR[Name.Len() + 1];
		appStrncpyANSI( AnsiName, TCHAR_TO_ANSI(*Name), Name.Len() + 1 );
		ANSICHAR* AnsiDefinition = new ANSICHAR[Definition.Len() + 1];
		appStrncpyANSI( AnsiDefinition, TCHAR_TO_ANSI(*Definition), Definition.Len() + 1 );
		Strings.AddItem( AnsiName );
		Strings.AddItem( AnsiDefinition );
		vkd3d_shader_macro Macro;
		Macro.name = AnsiName;
		Macro.value = AnsiDefinition;
		Macros.AddItem( Macro );
	}
	{
		vkd3d_shader_macro Macro;
		Macro.name = "COMPILER_HLSL";
		Macro.value = "1";
		Macros.AddItem( Macro );
		Macro.name = "COMPILER_SUPPORTS_ATTRIBUTES";
		Macro.value = "0";
		Macros.AddItem( Macro );
	}

	INT SourceLength = 0;
	ANSICHAR* Source = Vkd3dSourceText( LoadShaderSourceFile(SourceFilename), SourceLength );
	const FString SourceName = FString(SourceFilename) + TEXT(".usf");
	const FTCHARToANSI AnsiSourceName( *SourceName );
	const FTCHARToANSI AnsiFunctionName( FunctionName );

	vkd3d_shader_preprocess_info PreprocessInfo;
	appMemzero( &PreprocessInfo, sizeof(PreprocessInfo) );
	PreprocessInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO;
	PreprocessInfo.macros = &Macros(0);
	PreprocessInfo.macro_count = Macros.Num();
	PreprocessInfo.pfn_open_include = &Vkd3dOpenInclude;
	PreprocessInfo.pfn_close_include = &Vkd3dCloseInclude;
	PreprocessInfo.include_context = (void*)&Environment;

	vkd3d_shader_hlsl_source_info HlslInfo;
	appMemzero( &HlslInfo, sizeof(HlslInfo) );
	HlslInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
	HlslInfo.next = &PreprocessInfo;
	HlslInfo.entry_point = (const ANSICHAR*)AnsiFunctionName;
	HlslInfo.profile = Target.Frequency == SF_Pixel ? "ps_3_0" : "vs_3_0";

	vkd3d_shader_compile_option Options[3];
	Options[0].name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
	Options[0].value = VKD3D_SHADER_API_VERSION_2_1;
	// (Epic's shaders declare global "half" values)
	Options[1].name = VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY;
	Options[1].value = VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS;
	// Arithmetic folded as D3DX folds it (x * 0 is 0): the materials' code counts on it to fit a pixel shader's registers.
	Options[2].name = VKD3D_SHADER_COMPILE_OPTION_IEEE_754_FP;
	Options[2].value = 0;

	vkd3d_shader_compile_info CompileInfo;
	appMemzero( &CompileInfo, sizeof(CompileInfo) );
	CompileInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
	CompileInfo.next = &HlslInfo;
	CompileInfo.source.code = Source;
	CompileInfo.source.size = SourceLength;
	CompileInfo.source_type = VKD3D_SHADER_SOURCE_HLSL;
	CompileInfo.target_type = VKD3D_SHADER_TARGET_D3D_BYTECODE;
	CompileInfo.options = Options;
	CompileInfo.option_count = ARRAY_COUNT(Options);
	CompileInfo.log_level = VKD3D_SHADER_LOG_WARNING;
	CompileInfo.source_name = (const ANSICHAR*)AnsiSourceName;

	vkd3d_shader_code Code;
	appMemzero( &Code, sizeof(Code) );
	char* Messages = NULL;
	const int Result = vkd3d_shader_compile( &CompileInfo, &Code, &Messages );

	const UBOOL bFailed = Result < 0 || Code.size < 2 * sizeof(DWORD);
	if( bFailed && !bSilent )
	{
		// The whole text that failed, with its includes and definitions resolved, beside the log.
		vkd3d_shader_code Preprocessed;
		appMemzero( &Preprocessed, sizeof(Preprocessed) );
		if( vkd3d_shader_preprocess( &CompileInfo, &Preprocessed, NULL ) >= 0 )
		{
			static INT NumFailed = 0;
			const FString DumpName = appGameLogDir() + FString::Printf( TEXT("FailedShader-%i-%s-%s-%s.hlsl"), NumFailed++, SourceFilename, FunctionName, ANSI_TO_TCHAR(HlslInfo.profile) );
			if( FArchive* Ar = GFileManager->CreateFileWriter( *DumpName ) )
			{
				Ar->Serialize( (void*)Preprocessed.code, Preprocessed.size );
				delete Ar;
			}
			vkd3d_shader_free_shader_code( &Preprocessed );
		}
	}

	delete [] Source;
	for( INT StringIndex=0; StringIndex<Strings.Num(); StringIndex++ )
	{
		delete [] Strings(StringIndex);
	}

	if( bFailed )
	{
		FString* ErrorString = new(Output.Errors) FString( Messages ? ANSI_TO_TCHAR(Messages) : TEXT("Compile failed without a message.") );
		if( !bSilent )
		{
			warnf( NAME_Warning, TEXT("Shader compile error (%s, %s): %s"), SourceFilename, FunctionName, **ErrorString );
		}
		if( Messages )
		{
			vkd3d_shader_free_messages( Messages );
		}
		if( Result >= 0 )
		{
			vkd3d_shader_free_shader_code( &Code );
		}
		return FALSE;
	}
	if( Messages )
	{
		vkd3d_shader_free_messages( Messages );
	}

	Output.Code.Empty( Code.size );
	Output.Code.Add( Code.size );
	appMemcpy( &Output.Code(0), Code.code, Code.size );
	vkd3d_shader_free_shader_code( &Code );

	const DWORD* Tokens = (const DWORD*)&Output.Code(0);
	const INT NumTokens = Output.Code.Num() / sizeof(DWORD);
	Vkd3dReadConstantTable( Tokens, NumTokens, Output.ParameterMap );
	Output.Target = Target;
	Output.NumInstructions = Vkd3dCountInstructions( Tokens, NumTokens );
	return TRUE;
}

#endif // UT3_WITH_VKD3D
