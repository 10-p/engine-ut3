/*=============================================================================
	ShaderCompiler.cpp: Platform independent shader compilation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnConsoleTools.h"

UBOOL CanBlendWithFPRenderTarget(UINT Platform)
{
	if(Platform == SP_PCD3D_SM2)
	{
		return FALSE;
	}
	else
	{
		return TRUE;
	}
}

UBOOL CanAccessFacingRegister(UINT Platform)
{
	if(Platform != SP_PCD3D_SM2)
	{
		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

/**
* Converts shader platform to human readable string. 
*
* @param ShaderPlatform	Shader platform enum
* @return text representation of enum
*/
const TCHAR* ShaderPlatformToText( EShaderPlatform ShaderPlatform )
{
	switch( ShaderPlatform )
	{
	case SP_PCD3D_SM2:
		return TEXT("PC-D3D-SM2");
		break;
	case SP_PCD3D_SM3:
		return TEXT("PC-D3D-SM3");
		break;
	case SP_XBOXD3D:
		return TEXT("Xbox360");
		break;
	case SP_PS3:
		return TEXT("PS3");
		break;
	case SP_PCD3D_SM4:
		return TEXT("PC-D3D-SM4");
		break;
	default:
		return TEXT("Unknown");
		break;
	}
}

FConsoleShaderPrecompiler* GConsoleShaderPrecompilers[SP_NumPlatforms] = { NULL, NULL, NULL, NULL};

DECLARE_STATS_GROUP(TEXT("ShaderCompiling"),STATGROUP_ShaderCompiling);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Total Material Shader Compiling Time"),STAT_ShaderCompiling_MaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Total Global Shader Compiling Time"),STAT_ShaderCompiling_GlobalShaders,STATGROUP_ShaderCompiling);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("RHI Compile Time"),STAT_ShaderCompiling_RHI,STATGROUP_ShaderCompiling);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("CRCing Shader Files"),STAT_ShaderCompiling_CRCingShaderFiles,STATGROUP_ShaderCompiling);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Loading Shader Files"),STAT_ShaderCompiling_LoadingShaderFiles,STATGROUP_ShaderCompiling);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("HLSL Translation"),STAT_ShaderCompiling_HLSLTranslation,STATGROUP_ShaderCompiling);

DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Total Material Shaders"),STAT_ShaderCompiling_NumTotalMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Special Material Shaders"),STAT_ShaderCompiling_NumSpecialMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Terrain Material Shaders"),STAT_ShaderCompiling_NumTerrainMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Decal Material Shaders"),STAT_ShaderCompiling_NumDecalMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Particle Material Shaders"),STAT_ShaderCompiling_NumParticleMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Skinned Material Shaders"),STAT_ShaderCompiling_NumSkinnedMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Lit Material Shaders"),STAT_ShaderCompiling_NumLitMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Unlit Material Shaders"),STAT_ShaderCompiling_NumUnlitMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Transparent Material Shaders"),STAT_ShaderCompiling_NumTransparentMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Opaque Material Shaders"),STAT_ShaderCompiling_NumOpaqueMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Masked Material Shaders"),STAT_ShaderCompiling_NumMaskedMaterialShaders,STATGROUP_ShaderCompiling);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Num Shaders w/ Resources Initialized"),STAT_ShaderCompiling_NumShadersInitialized,STATGROUP_ShaderCompiling);

// vkd3d's HLSL compiler compiles the shader model 3 shaders of every build that has it and no D3DX: all but a
// Windows build with Direct3D 9.
#if UT3_WITH_VKD3D && !(_WINDOWS && UT3_WITH_D3D9)
	#define UT3_VKD3D_COMPILES 1
#else
	#define UT3_VKD3D_COMPILES 0
#endif

/**
 * Whether this build can compile shaders for a platform. Without a compiler the engine runs on the shaders
 * its shader caches hold.
 */
UBOOL ShaderCompilerAvailable(EShaderPlatform Platform)
{
#if _WINDOWS
	if(Platform == SP_PCD3D_SM4)
	{
		return UT3_WITH_D3D10;
	}
	if(Platform == SP_PCD3D_SM3 || Platform == SP_PCD3D_SM2)
	{
		return UT3_WITH_D3D9 || (UT3_VKD3D_COMPILES && Platform == SP_PCD3D_SM3);
	}
	return GConsoleShaderPrecompilers[Platform] != NULL;
#elif UT3_WITH_VKD3D
	return Platform == SP_PCD3D_SM3;
#else
	return FALSE;
#endif
}

extern void Vkd3dGatherShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment
	);
extern void Vkd3dCompileGathered();

extern UBOOL Vkd3dCompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment,
	FShaderCompilerOutput& Output,
	UBOOL bSilent
	);

extern UBOOL D3D9CompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment,
	FShaderCompilerOutput& Output,
	UBOOL bSilent
	);

extern UBOOL D3D10CompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment,
	FShaderCompilerOutput& Output,
	UBOOL bSilent
	);

extern UBOOL XeD3DCompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& Environment,
	FShaderCompilerOutput& Output
	);

UBOOL GShaderCompileGathering = FALSE;

UBOOL ShaderCompilerGathers(EShaderPlatform Platform)
{
#if UT3_VKD3D_COMPILES
	return Platform == SP_PCD3D_SM3 && ShaderCompilerAvailable(Platform) && !ParseParam(appCmdLine(),TEXT("NOSHADERTHREADS"));
#else
	return FALSE;
#endif
}

void CompileGatheredShaders()
{
#if UT3_VKD3D_COMPILES
	Vkd3dCompileGathered();
#endif
}

UBOOL CompileShader(
	const TCHAR* SourceFilename,
	const TCHAR* FunctionName,
	FShaderTarget Target,
	const FShaderCompilerEnvironment& InEnvironment,
	FShaderCompilerOutput& Output,
	UBOOL bSilent = FALSE
	)
{
	STAT(DOUBLE RHICompileTime = 0);

#if USE_OPENGL_RHI
    STUBBED("need shader compiler");
    return TRUE;
#else
	UBOOL bResult = FALSE;
	UBOOL bRetry;
	
	FShaderCompilerEnvironment Environment( InEnvironment );

	// #define PIXELSHADER and VERTEXSHADER accordingly
	{
		Environment.Definitions.Set( TEXT("PIXELSHADER"),  (Target.Frequency == SF_Pixel) ? TEXT("1") : TEXT("0") );
		Environment.Definitions.Set( TEXT("VERTEXSHADER"), (Target.Frequency == SF_Vertex) ? TEXT("1") : TEXT("0") );
	}

	do 
	{
		SCOPE_SECONDS_COUNTER(RHICompileTime);
		bRetry = FALSE;

#if defined(_COMPILESHADER_DEBUG_DUMP_)
		warnf(TEXT("   Compiling shader %s[%s] for platform %d"), SourceFilename, FunctionName, Target.Platform);
#endif	//#if defined(_COMPILESHADER_DEBUG_DUMP_)

#if XBOX
		if(Target.Platform == SP_XBOXD3D)
		{
			bResult = XeD3DCompileShader(SourceFilename,FunctionName,Target,Environment,Output);
		}
		else
#endif
#if _WINDOWS
		if(!ShaderCompilerAvailable((EShaderPlatform)Target.Platform))
		{
			bResult = FALSE;
		}
#if UT3_WITH_D3D10
		else if(Target.Platform == SP_PCD3D_SM4)
		{
			bResult = D3D10CompileShader(SourceFilename,FunctionName,Target,Environment,Output,bSilent);
		}
#endif
#if UT3_WITH_D3D9
		else if(Target.Platform == SP_PCD3D_SM3 || Target.Platform == SP_PCD3D_SM2)
		{
			bResult = D3D9CompileShader(SourceFilename,FunctionName,Target,Environment,Output,bSilent);
		}
#elif UT3_VKD3D_COMPILES
		else if(GShaderCompileGathering)
		{
			// (noted for the threads; the caller takes FALSE as "not yet")
			Vkd3dGatherShader(SourceFilename,FunctionName,Target,Environment);
			return FALSE;
		}
		else if(Target.Platform == SP_PCD3D_SM3)
		{
			bResult = Vkd3dCompileShader(SourceFilename,FunctionName,Target,Environment,Output,bSilent);
		}
#endif
		else
		{
			// if we have a global shader precompiler object, use that to compile the shader instead
			check(GConsoleShaderPrecompilers[Target.Platform]);
			bResult = GConsoleShaderPrecompilers[Target.Platform]->CallPrecompiler(SourceFilename, FunctionName, Target, Environment, Output);
		}
#elif UT3_WITH_VKD3D
		if(!ShaderCompilerAvailable((EShaderPlatform)Target.Platform))
		{
			bResult = FALSE;
		}
		else if(GShaderCompileGathering)
		{
			// (noted for the threads; the caller takes FALSE as "not yet")
			Vkd3dGatherShader(SourceFilename,FunctionName,Target,Environment);
			return FALSE;
		}
		else
		{
			bResult = Vkd3dCompileShader(SourceFilename,FunctionName,Target,Environment,Output,bSilent);
		}
#else
		{
			appErrorf(TEXT("Attempted to compile \'%s\' shader for non-native platform %d on console."),SourceFilename,Target.Platform);
		}
#endif

#if defined(_DEBUG) && !CONSOLE
		// Give the user a chance to fix the shader error.
		if (!bSilent)
		{
			if ( !bResult && GWarn->YesNof( TEXT("Failed to compile %s:\r\n%s\r\n\r\nWould you like to try again?"), SourceFilename, Output.Errors.Num() ? *Output.Errors(0) : TEXT("<unknown error>") ) )
			{
				FlushShaderFileCache();
				bRetry = TRUE;
			}
		}
		
#endif
	} while ( bRetry );

	INC_FLOAT_STAT_BY(STAT_ShaderCompiling_RHI,(FLOAT)RHICompileTime);

	return bResult;
#endif
}

