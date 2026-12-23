/*=============================================================================
	HlslCompilerVkd3d.cpp: compiling shaders for the Direct3D 9 shader platform without D3DX, with the HLSL
	compiler of vkd3d (Thirdparty/vkd3d). It writes the same kind of bytecode, with its constant table, so
	what is compiled here is cached and drawn as what D3DX compiled is.
=============================================================================*/

#include "EnginePrivate.h"

#if UT3_WITH_VKD3D

#if _WINDOWS
// (the library is linked statically: without this its header declares the functions as a DLL's)
#define LIBVKD3D_SHADER_SOURCE
#endif
#include "vkd3d_shader.h"
#if _WINDOWS
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

IMPLEMENT_COMPARE_CONSTREF( FString, HlslCompilerVkd3d, { return appStricmp(*A,*B); } )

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
				const FString Name = ANSI_TO_TCHAR( (const ANSICHAR*)(Table + NameOffset) );
				if( RegisterSet == 3 /* a sampler */ )
				{
					ParameterMap.AddParameterAllocation( *Name, 0, RegisterIndex, RegisterCount, RegisterIndex );
				}
				else
				{
					ParameterMap.AddParameterAllocation( *Name, 0, RegisterIndex * sizeof(FLOAT) * 4, RegisterCount * sizeof(FLOAT) * 4, 0 );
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

/*-----------------------------------------------------------------------------
	Compiling ahead on several threads.

	A material is some thirty shaders, each a compile of its own. The engine asks for them one after the other;
	in a first pass (GShaderCompileGathering) each call is only noted here, with everything it reads copied
	into arrays of its own, so that any thread can compile it; Vkd3dCompileGathered compiles what was noted on
	every processor, and the calls made again take their code from here. A compile that fails here is left for
	the call itself, which compiles it as before and says what is wrong.
-----------------------------------------------------------------------------*/

struct FVkd3dAhead
{
	FString						Key;
	TArray<ANSICHAR>			Source, SourceName, Function;
	UBOOL						bPixel;
	TArray< TArray<ANSICHAR> >	MacroNames, MacroValues;
	TArray< TArray<ANSICHAR> >	IncludeNames, IncludeTexts;
	TArray<BYTE>				Code;
	UBOOL						bCompiled;
};

static TArray<FVkd3dAhead*>			GVkd3dAhead;
/** every file of the shader folder, read once before the first threads run (the engine's own cache of them is not for threads) */
static TArray< TArray<ANSICHAR> >	GVkd3dFileNames, GVkd3dFileTexts;
static volatile INT					GVkd3dNextAhead = 0;
/** the list has been compiled: what is still in it when the next material is noted was never asked for again */
static UBOOL						GVkd3dAheadCompiled = FALSE;

static void Vkd3dAnsiArray( TArray<ANSICHAR>& Out, const FString& In )
{
	Out.Empty( In.Len() + 1 );
	Out.Add( In.Len() + 1 );
	appStrncpyANSI( &Out(0), TCHAR_TO_ANSI(*In), In.Len() + 1 );
}

/** What tells two compiles apart: file, function, stage, definitions and the texts given for includes. */
static FString Vkd3dAheadKey( const TCHAR* SourceFilename, const TCHAR* FunctionName, FShaderTarget Target, const FShaderCompilerEnvironment& Environment )
{
	FString Key = FString::Printf( TEXT("%s|%s|%i"), SourceFilename, FunctionName, (INT)Target.Frequency );
	TArray<FString> Parts;
	for( TMap<FName,FString>::TConstIterator DefinitionIt(Environment.Definitions); DefinitionIt; ++DefinitionIt )
	{
		Parts.AddItem( DefinitionIt.Key().ToString() + TEXT("=") + DefinitionIt.Value() );
	}
	for( TMap<FString,FString>::TConstIterator IncludeIt(Environment.IncludeFiles); IncludeIt; ++IncludeIt )
	{
		Parts.AddItem( FString::Printf( TEXT("%s:%i:%08x"), *IncludeIt.Key(), IncludeIt.Value().Len(), appStrCrc(*IncludeIt.Value()) ) );
	}
	Sort<USE_COMPARE_CONSTREF(FString,HlslCompilerVkd3d)>( &Parts(0), Parts.Num() );
	for( INT PartIndex=0; PartIndex<Parts.Num(); PartIndex++ )
	{
		Key += TEXT("|");
		Key += Parts(PartIndex);
	}
	return Key;
}

void Vkd3dGatherShader( const TCHAR* SourceFilename, const TCHAR* FunctionName, FShaderTarget Target, const FShaderCompilerEnvironment& Environment )
{
	if( Target.Platform != SP_PCD3D_SM3 )
	{
		return;
	}
	if( GVkd3dAheadCompiled )
	{
		GVkd3dAheadCompiled = FALSE;
		for( INT AheadIndex=0; AheadIndex<GVkd3dAhead.Num(); AheadIndex++ )
		{
			delete GVkd3dAhead(AheadIndex);
		}
		GVkd3dAhead.Empty();
	}
	const FString Key = Vkd3dAheadKey( SourceFilename, FunctionName, Target, Environment );
	for( INT AheadIndex=0; AheadIndex<GVkd3dAhead.Num(); AheadIndex++ )
	{
		if( GVkd3dAhead(AheadIndex)->Key == Key )
		{
			return;
		}
	}
	FVkd3dAhead* Ahead = new FVkd3dAhead;
	Ahead->Key = Key;
	Ahead->bPixel = Target.Frequency == SF_Pixel;
	Ahead->bCompiled = FALSE;
	Vkd3dAnsiArray( Ahead->Source, LoadShaderSourceFile(SourceFilename).Replace( TEXT("[isolate]"), TEXT("") ) );
	Vkd3dAnsiArray( Ahead->SourceName, FString(SourceFilename) + TEXT(".usf") );
	Vkd3dAnsiArray( Ahead->Function, FunctionName );
	for( TMap<FName,FString>::TConstIterator DefinitionIt(Environment.Definitions); DefinitionIt; ++DefinitionIt )
	{
		Vkd3dAnsiArray( *new(Ahead->MacroNames) TArray<ANSICHAR>, DefinitionIt.Key().ToString() );
		Vkd3dAnsiArray( *new(Ahead->MacroValues) TArray<ANSICHAR>, DefinitionIt.Value() );
	}
	for( TMap<FString,FString>::TConstIterator IncludeIt(Environment.IncludeFiles); IncludeIt; ++IncludeIt )
	{
		Vkd3dAnsiArray( *new(Ahead->IncludeNames) TArray<ANSICHAR>, IncludeIt.Key() );
		Vkd3dAnsiArray( *new(Ahead->IncludeTexts) TArray<ANSICHAR>, IncludeIt.Value().Replace( TEXT("[isolate]"), TEXT("") ) );
	}
	GVkd3dAhead.AddItem( Ahead );
}

/** An #include of a compile on a thread: a text the compile was given, else a file of the shader folder as read before. */
static int Vkd3dAheadOpenInclude( const char* Filename, bool bLocal, const char* ParentData, void* Context, struct vkd3d_shader_code* Out )
{
	const FVkd3dAhead& Ahead = *(const FVkd3dAhead*)Context;
	for( INT IncludeIndex=0; IncludeIndex<Ahead.IncludeNames.Num(); IncludeIndex++ )
	{
		if( !strcasecmp( &Ahead.IncludeNames(IncludeIndex)(0), Filename ) )
		{
			Out->code = &Ahead.IncludeTexts(IncludeIndex)(0);
			Out->size = Ahead.IncludeTexts(IncludeIndex).Num() - 1;
			return VKD3D_OK;
		}
	}
	for( INT FileIndex=0; FileIndex<GVkd3dFileNames.Num(); FileIndex++ )
	{
		if( !strcasecmp( &GVkd3dFileNames(FileIndex)(0), Filename ) )
		{
			Out->code = &GVkd3dFileTexts(FileIndex)(0);
			Out->size = GVkd3dFileTexts(FileIndex).Num() - 1;
			return VKD3D_OK;
		}
	}
	return VKD3D_ERROR;
}

static void Vkd3dAheadCloseInclude( const struct vkd3d_shader_code* Code, void* Context )
{
}

/** One noted compile, on whatever thread: nothing of the engine's is touched but the allocator. */
static void Vkd3dAheadCompile( FVkd3dAhead& Ahead )
{
	TArray<vkd3d_shader_macro> Macros;
	for( INT MacroIndex=0; MacroIndex<Ahead.MacroNames.Num(); MacroIndex++ )
	{
		vkd3d_shader_macro Macro;
		Macro.name = &Ahead.MacroNames(MacroIndex)(0);
		Macro.value = &Ahead.MacroValues(MacroIndex)(0);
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

	vkd3d_shader_preprocess_info PreprocessInfo;
	appMemzero( &PreprocessInfo, sizeof(PreprocessInfo) );
	PreprocessInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO;
	PreprocessInfo.macros = &Macros(0);
	PreprocessInfo.macro_count = Macros.Num();
	PreprocessInfo.pfn_open_include = &Vkd3dAheadOpenInclude;
	PreprocessInfo.pfn_close_include = &Vkd3dAheadCloseInclude;
	PreprocessInfo.include_context = (void*)&Ahead;

	vkd3d_shader_hlsl_source_info HlslInfo;
	appMemzero( &HlslInfo, sizeof(HlslInfo) );
	HlslInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
	HlslInfo.next = &PreprocessInfo;
	HlslInfo.entry_point = &Ahead.Function(0);
	HlslInfo.profile = Ahead.bPixel ? "ps_3_0" : "vs_3_0";

	vkd3d_shader_compile_option Options[3];
	Options[0].name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
	Options[0].value = VKD3D_SHADER_API_VERSION_2_1;
	Options[1].name = VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY;
	Options[1].value = VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS;
	Options[2].name = VKD3D_SHADER_COMPILE_OPTION_IEEE_754_FP;
	Options[2].value = 0;

	vkd3d_shader_compile_info CompileInfo;
	appMemzero( &CompileInfo, sizeof(CompileInfo) );
	CompileInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
	CompileInfo.next = &HlslInfo;
	CompileInfo.source.code = &Ahead.Source(0);
	CompileInfo.source.size = Ahead.Source.Num() - 1;
	CompileInfo.source_type = VKD3D_SHADER_SOURCE_HLSL;
	CompileInfo.target_type = VKD3D_SHADER_TARGET_D3D_BYTECODE;
	CompileInfo.options = Options;
	CompileInfo.option_count = ARRAY_COUNT(Options);
	CompileInfo.log_level = VKD3D_SHADER_LOG_NONE;
	CompileInfo.source_name = &Ahead.SourceName(0);

	vkd3d_shader_code Code;
	appMemzero( &Code, sizeof(Code) );
	const int Result = vkd3d_shader_compile( &CompileInfo, &Code, NULL );
	if( Result >= 0 )
	{
		if( Code.size >= 2 * sizeof(DWORD) )
		{
			Ahead.Code.Empty( Code.size );
			Ahead.Code.Add( Code.size );
			appMemcpy( &Ahead.Code(0), Code.code, Code.size );
			Ahead.bCompiled = TRUE;
		}
		vkd3d_shader_free_shader_code( &Code );
	}
}

/** Takes noted compiles, one after the other, until none is left. */
static void Vkd3dAheadWork()
{
	for(;;)
	{
		const INT AheadIndex = appInterlockedIncrement( (INT*)&GVkd3dNextAhead ) - 1;
		if( AheadIndex >= GVkd3dAhead.Num() )
		{
			break;
		}
		Vkd3dAheadCompile( *GVkd3dAhead(AheadIndex) );
	}
}

class FVkd3dAheadRunnable : public FRunnable
{
public:
	virtual UBOOL Init() { return TRUE; }
	virtual DWORD Run() { Vkd3dAheadWork(); return 0; }
	virtual void Stop() {}
	virtual void Exit() {}
};

void Vkd3dCompileGathered()
{
	GVkd3dAheadCompiled = TRUE;
	if( GVkd3dAhead.Num() == 0 )
	{
		return;
	}
	if( GVkd3dFileNames.Num() == 0 )
	{
		TArray<FString> Files;
		const FString Folder = FString(appBaseDir()) * appShaderDir();
		GFileManager->FindFiles( Files, *(Folder * TEXT("*.usf")), TRUE, FALSE );
		for( INT FileIndex=0; FileIndex<Files.Num(); FileIndex++ )
		{
			Vkd3dAnsiArray( *new(GVkd3dFileNames) TArray<ANSICHAR>, Files(FileIndex) );
			Vkd3dAnsiArray( *new(GVkd3dFileTexts) TArray<ANSICHAR>, LoadShaderSourceFile(*Files(FileIndex)).Replace( TEXT("[isolate]"), TEXT("") ) );
		}
	}

	// Every processor but the ones the game keeps busy; a page's threads come from a pool of a fixed size.
#if PLATFORM_WEB
	const INT NumThreads = 3;
#else
	const INT NumThreads = Clamp<INT>( (INT)GNumHardwareThreads - 1, 0, 7 );
#endif
	GVkd3dNextAhead = 0;
	FVkd3dAheadRunnable Runnable;
	TArray<FRunnableThread*> Threads;
	const INT NumWanted = Min<INT>( NumThreads, GVkd3dAhead.Num() - 1 );
	for( INT ThreadIndex=0; ThreadIndex<NumWanted && GThreadFactory; ThreadIndex++ )
	{
		FRunnableThread* Thread = GThreadFactory->CreateThread( &Runnable, TEXT("ShaderCompile"), FALSE, FALSE, 1024 * 1024 );
		if( Thread )
		{
			Threads.AddItem( Thread );
		}
	}
	Vkd3dAheadWork();
	for( INT ThreadIndex=0; ThreadIndex<Threads.Num(); ThreadIndex++ )
	{
		Threads(ThreadIndex)->WaitForCompletion();
		GThreadFactory->Destroy( Threads(ThreadIndex) );
	}
}

/** The code of a compile that was made ahead, if it was: taken out of the list. */
static UBOOL Vkd3dTakeAhead( const FString& Key, TArray<BYTE>& OutCode )
{
	for( INT AheadIndex=0; AheadIndex<GVkd3dAhead.Num(); AheadIndex++ )
	{
		FVkd3dAhead* Ahead = GVkd3dAhead(AheadIndex);
		if( Ahead->Key == Key )
		{
			const UBOOL bCompiled = Ahead->bCompiled;
			if( bCompiled )
			{
				OutCode = Ahead->Code;
			}
			delete Ahead;
			GVkd3dAhead.Remove( AheadIndex );
			return bCompiled;
		}
	}
	return FALSE;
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

	if( GVkd3dAhead.Num() && Vkd3dTakeAhead( Vkd3dAheadKey( SourceFilename, FunctionName, Target, Environment ), Output.Code ) )
	{
		const DWORD* AheadTokens = (const DWORD*)&Output.Code(0);
		const INT NumAheadTokens = Output.Code.Num() / sizeof(DWORD);
		Vkd3dReadConstantTable( AheadTokens, NumAheadTokens, Output.ParameterMap );
		Output.Target = Target;
		Output.NumInstructions = Vkd3dCountInstructions( AheadTokens, NumAheadTokens );
		return TRUE;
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
