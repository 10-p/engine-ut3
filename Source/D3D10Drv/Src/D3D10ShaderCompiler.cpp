/*=============================================================================
	D3D10ShaderCompiler.cpp: D3D shader compiler implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "D3D10DrvPrivate.h"

/**
 * An implementation of the D3DX include interface to access a FShaderCompilerEnvironment.
 */
class FD3DIncludeEnvironment : public ID3D10Include
{
public:

	STDMETHOD(Open)(D3D10_INCLUDE_TYPE Type,LPCSTR Name,LPCVOID ParentData,LPCVOID* Data,UINT* Bytes)
	{
		FString Filename(ANSI_TO_TCHAR(Name));
		FString FileContents;

		FString* OverrideContents = Environment.IncludeFiles.Find(*Filename);
		if(OverrideContents)
		{
			FileContents = *OverrideContents;
		}
		else
		{
			FileContents = LoadShaderSourceFile(*Filename);
		}

		// Convert the file contents to ANSI.
		ANSICHAR* AnsiFileContents = new ANSICHAR[FileContents.Len() + 1];
		appStrncpyANSI( AnsiFileContents, TCHAR_TO_ANSI(*FileContents), FileContents.Len()+1 );

		// Write the result to the output parameters.
		*Data = (LPCVOID)AnsiFileContents;
		*Bytes = FileContents.Len();

		// Write out to file, if requested.
		if ( bSaveShaderIncludes )
		{
			const TCHAR* ShaderPath = TEXT("..") PATH_SEPARATOR TEXT("Engine") PATH_SEPARATOR TEXT("Shaders");
			appSaveStringToFile( FileContents, *(FString(ShaderPath) + PATH_SEPARATOR + TEXT("CompilingShader-") + Filename) );
		}
		return S_OK;
	}

	STDMETHOD(Close)(LPCVOID Data)
	{
		delete Data;
		return S_OK;
	}

	FD3DIncludeEnvironment(const FShaderCompilerEnvironment& InEnvironment,UBOOL bInSaveShaderIncludes):
		Environment(InEnvironment),
		bSaveShaderIncludes(bInSaveShaderIncludes)
	{}

private:

	FShaderCompilerEnvironment Environment;
	UBOOL bSaveShaderIncludes;
};

/**
 * TranslateCompilerFlag - translates the platform-independent compiler flags into D3DX defines
 * @param CompilerFlag - the platform-independent compiler flag to translate
 * @return DWORD - the value of the appropriate D3DX enum
 */
static DWORD TranslateCompilerFlag(ECompilerFlags CompilerFlag)
{
	switch(CompilerFlag)
	{
	case CFLAG_PreferFlowControl: return D3D10_SHADER_PREFER_FLOW_CONTROL;
	case CFLAG_Debug: return D3D10_SHADER_DEBUG | D3D10_SHADER_SKIP_OPTIMIZATION;
	case CFLAG_AvoidFlowControl: return D3D10_SHADER_AVOID_FLOW_CONTROL;
	default: return 0;
	};
}

/**
 * The D3DX/HLSL shader compiler.
 */ 
UBOOL D3D10CompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment,
	FShaderCompilerOutput& Output,
	UBOOL bSilent = FALSE
	)
{
	TRefCountPtr<ID3D10Blob> Shader;
	TRefCountPtr<ID3D10Blob> Errors;

	// Translate the input environment's definitions to D3DXMACROs.
	TArray<D3D10_SHADER_MACRO> Macros;
	for(TMap<FName,FString>::TConstIterator DefinitionIt(Environment.Definitions);DefinitionIt;++DefinitionIt)
	{
		FString Name = DefinitionIt.Key().ToString();
		FString Definition = DefinitionIt.Value();

		D3D10_SHADER_MACRO* Macro = new(Macros) D3D10_SHADER_MACRO;
		ANSICHAR* tName = new ANSICHAR[Name.Len() + 1];
		strncpy_s(tName,Name.Len() + 1,TCHAR_TO_ANSI(*Name),Name.Len() + 1);
		Macro->Name = tName;
		ANSICHAR* tDefinition = new ANSICHAR[Definition.Len() + 1];
		strncpy_s(tDefinition,Definition.Len() + 1,TCHAR_TO_ANSI(*Definition),Definition.Len() + 1);
		Macro->Definition = tDefinition;
	}

	// set the COMPILER type
	D3D10_SHADER_MACRO* Macro = new(Macros) D3D10_SHADER_MACRO;
#define COMPILER_NAME "COMPILER_HLSL"
	ANSICHAR* tName1 = new ANSICHAR[strlen(COMPILER_NAME) + 1];
	strcpy_s(tName1, strlen(COMPILER_NAME) + 1, COMPILER_NAME);
	Macro->Name = tName1;

	ANSICHAR* tDefinition1 = new ANSICHAR[2];
	strcpy_s(tDefinition1, 2, "1");
	Macro->Definition = tDefinition1;

	// set the SM4_PROFILE definition
	static const char* ProfileName = "SM4_PROFILE";
	D3D10_SHADER_MACRO* ProfileMacro = new(Macros) D3D10_SHADER_MACRO;
	ProfileMacro->Name = appStrcpyANSI(new ANSICHAR[strlen(ProfileName) + 1],strlen(ProfileName) + 1,ProfileName);
	ProfileMacro->Definition = appStrcpyANSI(new ANSICHAR[2],2,"1");

	// set the SUPPORTS_DEPTH_TEXTURES if needed
	if( GSupportsDepthTextures )
	{
		D3D10_SHADER_MACRO* MacroDepthSupport = new(Macros) D3D10_SHADER_MACRO;
		ANSICHAR* tName2 = new ANSICHAR[strlen("SUPPORTS_DEPTH_TEXTURES") + 1];
		strcpy_s(tName2, strlen("SUPPORTS_DEPTH_TEXTURES") + 1, "SUPPORTS_DEPTH_TEXTURES");
		MacroDepthSupport->Name = tName2;

		ANSICHAR* tDefinition2 = new ANSICHAR[2];
		strcpy_s(tDefinition2, 2, "1");
		MacroDepthSupport->Definition = tDefinition2;
	}

	DWORD CompileFlags = 0;
	CompileFlags = D3D10_SHADER_ENABLE_BACKWARDS_COMPATIBILITY;
	if (DEBUG_SHADERS) 
	{
		//add the debug flags
		CompileFlags |= D3D10_SHADER_DEBUG | D3D10_SHADER_SKIP_OPTIMIZATION;
	}
	else
	{
		CompileFlags |= D3D10_SHADER_OPTIMIZATION_LEVEL3;
	}

	for(INT FlagIndex = 0;FlagIndex < Environment.CompilerFlags.Num();FlagIndex++)
	{
		//accumulate flags set by the shader
		CompileFlags |= TranslateCompilerFlag(Environment.CompilerFlags(FlagIndex));
	}

	UBOOL bShaderCompileFailed = FALSE;

	{
		FString SourceFile = LoadShaderSourceFile(SourceFilename);
		const TCHAR* ShaderPath = TEXT("..") PATH_SEPARATOR TEXT("Engine") PATH_SEPARATOR TEXT("Shaders");

		TCHAR ShaderProfile[32];
		//set defines and profiles for the appropriate shader paths
		if (Target.Frequency == SF_Pixel)
		{
			appStrcpy(ShaderProfile, TEXT("ps_4_0"));
		}
		else
		{
			appStrcpy(ShaderProfile, TEXT("vs_4_0"));
		}

		// Terminate the Macros list.
		D3D10_SHADER_MACRO* TerminatorMacro = new(Macros) D3D10_SHADER_MACRO;
		TerminatorMacro->Name = NULL;
		TerminatorMacro->Definition = NULL;

		const TCHAR* SourceData = *SourceFile;
		FD3DIncludeEnvironment IncludeEnvironment(Environment,FALSE);
		HRESULT Result = D3DX10CompileFromMemory(
			TCHAR_TO_ANSI(SourceData),
			SourceFile.Len(),
			TCHAR_TO_ANSI(SourceFilename),
			&Macros(0),
			&IncludeEnvironment,
			TCHAR_TO_ANSI(FunctionName),
		    TCHAR_TO_ANSI(ShaderProfile),
			CompileFlags,
			0,
			NULL,
			Shader.GetInitReference(),
			Errors.GetInitReference(),
			NULL
			);

		if(FAILED(Result))
		{
			if (!bSilent && Errors)
			{
				// Copy the error text to the output.
				FString* ErrorString = new(Output.Errors) FString(ANSI_TO_TCHAR(Errors->GetBufferPointer()));

				// Log the compilation error.
				warnf( NAME_Warning, TEXT("Shader compile error: %s"), **ErrorString );

				// Write out everything to file.
				appSaveStringToFile( SourceFile, *(FString(ShaderPath) + PATH_SEPARATOR + TEXT("CompilingShader-") + SourceFilename + TEXT(".usf")) );
				FD3DIncludeEnvironment DumpShadersIncludeEnvironment(Environment,TRUE);
				HRESULT Result = D3DX10CompileFromMemory(
					(LPCSTR)TCHAR_TO_ANSI(SourceData),
					SourceFile.Len(),
					"Irrelevant",	//TODO: Why pass in the name of the file?
					&Macros(0),
					&DumpShadersIncludeEnvironment,
					TCHAR_TO_ANSI(FunctionName),
					TCHAR_TO_ANSI(ShaderProfile),
					CompileFlags,
					0,
					NULL,
					Shader.GetInitReference(),
					Errors.GetInitReference(),
					NULL
					);
			}

			bShaderCompileFailed = TRUE;
		}
		else
		{
			// The shader compiled successfully, break out of the retry loop.
			bShaderCompileFailed = FALSE;
		}
	}

	// Free temporary strings allocated for the macros.
	for(INT MacroIndex = 0;MacroIndex < Macros.Num();MacroIndex++)
	{
		delete Macros(MacroIndex).Name;
		delete Macros(MacroIndex).Definition;
	}

	// if the shader failed to compile we need to tell the caller that Compiling the shader failed
	if( bShaderCompileFailed == TRUE )
	{
		return FALSE;
	}


	UINT NumShaderBytes = Shader->GetBufferSize();
	Output.Code.Empty(NumShaderBytes);
	Output.Code.Add(NumShaderBytes);
	appMemcpy(&Output.Code(0),Shader->GetBufferPointer(),NumShaderBytes);

	// Read the constant table description.
	ID3D10ShaderReflection* Reflector = NULL;
	VERIFYD3DRESULT(D3DX10ReflectShader(Shader->GetBufferPointer(),Shader->GetBufferSize(),(ID3D10ShaderReflection1**)&Reflector));
	D3D10_SHADER_DESC ShaderDesc;
	Reflector->GetDesc(&ShaderDesc);

	// Constant buffers
	for(UINT i=0; i<ShaderDesc.BoundResources; i++ )
	{
		D3D10_SHADER_INPUT_BIND_DESC BindDesc;
		Reflector->GetResourceBindingDesc(i,&BindDesc);
		if(BindDesc.Type == D3D10_SIT_CBUFFER || BindDesc.Type == D3D10_SIT_TBUFFER)
		{
			UINT CBIndex = BindDesc.BindPoint;
			ID3D10ShaderReflectionConstantBuffer* ConstantBuffer = Reflector->GetConstantBufferByName(BindDesc.Name);
			D3D10_SHADER_BUFFER_DESC CBDesc;
			ConstantBuffer->GetDesc(&CBDesc);

			if( CBDesc.Size > MAX_CONSTANT_BUFFER_SIZE && CBDesc.Size != BONE_CONSTANT_BUFFER_SIZE )
			{
				appErrorf(TEXT("Set MAX_CONSTANT_BUFFER_SIZE to >= \'%d\'"), CBDesc.Size);
			}

			// Track all of the variables in this constant buffer.
			for(UINT ConstantIndex = 0;ConstantIndex < CBDesc.Variables;ConstantIndex++)
			{
				ID3D10ShaderReflectionVariable* Variable = ConstantBuffer->GetVariableByIndex(ConstantIndex);
				D3D10_SHADER_VARIABLE_DESC VariableDesc;
				Variable->GetDesc(&VariableDesc);
				if(VariableDesc.uFlags & D3D10_SVF_USED)
				{
					Output.ParameterMap.AddParameterAllocation(
						ANSI_TO_TCHAR(VariableDesc.Name),
						CBIndex,
						VariableDesc.StartOffset,
						VariableDesc.Size,
						0
						);
				}
			}
		}
		else if(BindDesc.Type == D3D10_SIT_SAMPLER)
		{
			// Find the texture that goes with this sampler
			for(UINT R2 = 0;R2 < ShaderDesc.BoundResources;R2++)
			{
				D3D10_SHADER_INPUT_BIND_DESC TextureDesc;
				Reflector->GetResourceBindingDesc(R2,&TextureDesc);

				if(TextureDesc.Type == D3D10_SIT_TEXTURE)
				{
					if(!strcmp(TextureDesc.Name,BindDesc.Name))
					{
						Output.ParameterMap.AddParameterAllocation(
							ANSI_TO_TCHAR(BindDesc.Name),
							0,
							TextureDesc.BindPoint,
							TextureDesc.BindCount,
							BindDesc.BindPoint
							);
						break;
					}
				}
			}
		}
	}

	// Set the number of instructions.
	Output.NumInstructions = ShaderDesc.InstructionCount;

	// Reflector is a com interface, so it needs to be released.
	Reflector->Release();

	// Pass the target through to the output.
	Output.Target = Target;

	return TRUE;
}
