/*=============================================================================
	UnPrecompileShaderCommandlet.cpp: Shader precompiler (both local/reference cache).
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EditorPrivate.h"
#include "EngineMaterialClasses.h"
#include "UnTerrain.h"
#include "GPUSkinVertexFactory.h"
#include "UnConsoleSupportContainer.h"

/*-----------------------------------------------------------------------------
	UPrecompileShadersCommandlet implementation.
-----------------------------------------------------------------------------*/

static FShaderType* FindShaderTypeByKeyword(const TCHAR* Keyword, UBOOL bVertexShader)
{
	for(TLinkedList<FShaderType*>::TIterator ShaderTypeIt(FShaderType::GetTypeList());ShaderTypeIt;ShaderTypeIt.Next())
	{
		if (appStristr(ShaderTypeIt->GetName(), Keyword) && appStristr(ShaderTypeIt->GetName(), bVertexShader ? TEXT("Vertex") : TEXT("Pixel")))
		{
			return *ShaderTypeIt;
		}
	}
	return NULL;
}

FLOAT MaterialProcessingTime = 0;

void UPrecompileShadersCommandlet::ProcessMaterial(UMaterial* Material)
{
	DOUBLE MaterialProcessingStart = appSeconds();
	if(Material->IsTemplate())
	{
		// Material templates don't have shaders.
		return;
	}

	SET_WARN_COLOR(COLOR_WHITE);
	warnf(TEXT("Processing %s..."), *Material->GetPathName());
	CLEAR_WARN_COLOR();

	UBOOL bForceCompile = FALSE;
	// if the name contains our force string, then flush the shader from the cache
	if (ForceName.Len() && Material->GetPathName().ToUpper().InStr(ForceName.ToUpper()) != -1)
	{
		SET_WARN_COLOR(COLOR_DARK_YELLOW);
		warnf(TEXT("Flushing shaders for %s"), *Material->GetPathName());
		CLEAR_WARN_COLOR();

		bForceCompile = TRUE;
	}

	// compile for the platform!
	for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
	{
		const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);
	    TRefCountPtr<FMaterialShaderMap> MapRef;
	    const EMaterialShaderPlatform MaterialPlatform = GetMaterialPlatform(ShaderPlatform);
	    FMaterialResource * MaterialResource = Material->GetMaterialResource(MaterialPlatform);
	    if (MaterialResource == NULL)
	    {
		    SET_WARN_COLOR(COLOR_YELLOW);
		    warnf(NAME_Warning, TEXT("%s has a NULL MaterialResource"), *Material->GetFullName());
		    CLEAR_WARN_COLOR();
		    return;
	    }
 
	    FStaticParameterSet EmptySet(MaterialResource->GetId());
	    if (!MaterialResource->Compile(&EmptySet, ShaderPlatform, MapRef, bForceCompile))
	    {
		    // handle errors
		    warnf(NAME_Warning, TEXT("Material failed to be compiled:"));
		    const TArray<FString>& CompileErrors = MaterialResource->GetCompileErrors();
		    for(INT ErrorIndex = 0; ErrorIndex < CompileErrors.Num(); ErrorIndex++)
		    {
			    warnf(NAME_Warning, TEXT("%s"), *CompileErrors(ErrorIndex));
		    }
	    }
	}
	MaterialProcessingTime += appSeconds() - MaterialProcessingStart;
}

FLOAT MaterialInstanceProcessingTime = 0;

void UPrecompileShadersCommandlet::ProcessMaterialInstance(UMaterialInstance* MaterialInstance)
{
	DOUBLE MIProcessingStart = appSeconds();

	// only compile this material instance if it has a static permutation resource
	if(MaterialInstance->bHasStaticPermutationResource)
	{
		SET_WARN_COLOR(COLOR_WHITE);
		warnf(TEXT("Processing %s..."), *MaterialInstance->GetPathName());
		CLEAR_WARN_COLOR();

		UBOOL bForceCompile = FALSE;
		// if the name contains our force string, then flush the shader from the cache
		if (ForceName.Len() && MaterialInstance->GetPathName().ToUpper().InStr(ForceName.ToUpper()) != -1)
		{
			SET_WARN_COLOR(COLOR_DARK_YELLOW);
			warnf(TEXT("Flushing shaders for %s"), *MaterialInstance->GetPathName());
			CLEAR_WARN_COLOR();

			bForceCompile = TRUE;
		}

		for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
		{
			const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);
		    const EMaterialShaderPlatform RequestedMaterialPlatform = GetMaterialPlatform(ShaderPlatform);
    
		    // compile the material instance's shaders for the platform
		    MaterialInstance->CacheResourceShaders(ShaderPlatform, bForceCompile, FALSE);
    
		    const EMaterialShaderPlatform MaterialPlatform = GetMaterialPlatform(ShaderPlatform);
		    FMaterialResource* MaterialResource = MaterialInstance->GetMaterialResource(MaterialPlatform);
		    check(MaterialResource);
		    TRefCountPtr<FMaterialShaderMap> MaterialShaderMapRef = MaterialResource->GetShaderMap();
		    if (!MaterialShaderMapRef)
		    {
			    // handle errors
			    warnf(NAME_Warning, TEXT("Failed to compile Material Instance:"));
			    const TArray<FString>& CompileErrors = MaterialResource->GetCompileErrors();
			    for(INT ErrorIndex = 0; ErrorIndex < CompileErrors.Num(); ErrorIndex++)
			    {
				    warnf(NAME_Warning, TEXT("%s"), *CompileErrors(ErrorIndex));
			    }
		    }
		}
	}
	MaterialInstanceProcessingTime += appSeconds() - MIProcessingStart;
}

FLOAT TerrainProcessingTime = 0;

void UPrecompileShadersCommandlet::ProcessTerrain(ATerrain* Terrain)
{
	DOUBLE TerrainProcessingStart = appSeconds();

	// Make sure materials are compiled for the target platform and add them to the shader cache embedded into seekfree packages.
	for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
	{
		const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);
	    const EMaterialShaderPlatform MaterialPlatform = GetMaterialPlatform(ShaderPlatform);
	    TArrayNoInit<FTerrainMaterialResource*>& CachedMaterials = Terrain->GetCachedTerrainMaterials(MaterialPlatform);
	    for (INT CachedMatIndex = 0; CachedMatIndex < CachedMaterials.Num(); CachedMatIndex++)
	    {
		    FTerrainMaterialResource* TMatRes = CachedMaterials(CachedMatIndex);
		    if (TMatRes)
		    {
			    SET_WARN_COLOR(COLOR_WHITE);
			    warnf(TEXT("Processing %s[%d]..."), *Terrain->GetPathName(), CachedMatIndex);
			    CLEAR_WARN_COLOR();
    
			    // Compile the material...
			    FStaticParameterSet EmptySet(TMatRes->GetId());
			    TRefCountPtr<FMaterialShaderMap> MaterialShaderMapRef;
			    if (!TMatRes->Compile(&EmptySet, ShaderPlatform, MaterialShaderMapRef, FALSE))
			    {
				    // handle errors
				    warnf(NAME_Warning, TEXT("Terrain material failed to be compiled:"));
				    const TArray<FString>& CompileErrors = TMatRes->GetCompileErrors();
				    for(INT ErrorIndex = 0; ErrorIndex < CompileErrors.Num(); ErrorIndex++)
				    {
					    warnf(NAME_Warning, TEXT("%s"), *CompileErrors(ErrorIndex));
				    }
			    }
		    }
	    }
	}
	TerrainProcessingTime += appSeconds() - TerrainProcessingStart;
}

INT UPrecompileShadersCommandlet::Main(const FString& Params)
{
#if !SHIPPING_PC_GAME
	// in a shipping game, don't bother checking for another instance, won't find it

	if( ( !GIsFirstInstance ) && ( ParseParam(appCmdLine(),TEXT("ALLOW_PARALLEL_PRECOMPILESHADERS")) == FALSE ) )
	{
		SET_WARN_COLOR_AND_BACKGROUND(COLOR_RED, COLOR_WHITE);
		warnf(TEXT(""));
		warnf(TEXT("ANOTHER INSTANCE IS RUNNING, THIS WILL NOT BE ABLE TO SAVE SHADER CACHE... QUITTING!"));
		CLEAR_WARN_COLOR();
		return 1;
	}
#endif

	// get some parameter
	FString Platform;
	if (!Parse(*Params, TEXT("PLATFORM="), Platform))
	{
		SET_WARN_COLOR(COLOR_YELLOW);
		warnf(TEXT("Usage: PrecompileShaders platform=<platform> [package=<package> [-depends]]\n   Platform is ps3 or xbox360 (or xenon)\n   Specifying no package will look in all packages\n   -depends will also look in dependencies of the package"));
		CLEAR_WARN_COLOR();
		return 1;
	}

	UBOOL bProcessDependencies = FALSE;

	// are we making the ref shader cache?
	UBOOL bSaveReferenceShaderCache = ParseParam(*Params, TEXT("refcache"));

	// Whether we should skip maps or not.
	UBOOL bShouldSkipMaps = ParseParam(*Params, TEXT("skipmaps"));

	// Determine the platform DLL and shader platform specified by the command-line platform ID.
	const UBOOL bCompileForAllPlatforms = (Platform == TEXT("ALL"));
	if(bCompileForAllPlatforms || Platform == TEXT("PS3"))
	{
		ShaderPlatforms.AddItem(SP_PS3);
	}
	if(bCompileForAllPlatforms || Platform == TEXT("xenon") || Platform == TEXT("xbox360"))
	{	
		ShaderPlatforms.AddItem(SP_XBOXD3D);
	}
	if(bCompileForAllPlatforms || Platform == TEXT("allpc") || Platform == TEXT("pc") || Platform == TEXT("pc_sm3"))
	{
		ShaderPlatforms.AddItem(SP_PCD3D_SM3);
	}
	if (bCompileForAllPlatforms || Platform == TEXT("allpc") || Platform == TEXT("pc_sm2"))
	{
		ShaderPlatforms.AddItem(SP_PCD3D_SM2);
	}
	if (bCompileForAllPlatforms || Platform == TEXT("allpc") || Platform == TEXT("pc_sm4"))
	{
		ShaderPlatforms.AddItem(SP_PCD3D_SM4);
	}

	// Find the target platform PC-side support implementations.
	static const TCHAR* ShaderPlatformToPlatformNameMap[] =
	{
		TEXT("PC"),		// SP_PCD3D_SM3
		TEXT("PS3"),	// SP_PS3
		TEXT("Xenon"),	// SP_XBOXD3D
		TEXT("PC"),		// SP_PCD3D_SM2
		TEXT("PC"),		// SP_PCD3D_SM4
	};
	check(ARRAY_COUNT(ShaderPlatformToPlatformNameMap) == SP_NumPlatforms);
	for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
	{
		const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);
		const TCHAR* ConsolePlatform = ShaderPlatformToPlatformNameMap[ShaderPlatform];
		FConsoleSupport* ConsoleSupport = GConsoleSupportContainer->GetConsoleSupport(ConsolePlatform);
		if(!ConsoleSupport)
		{
			SET_WARN_COLOR(COLOR_RED);
			warnf(NAME_Error, TEXT("Can't load the platform DLL for %s - shaders won't be compiled for that platform!"), ConsolePlatform);
			CLEAR_WARN_COLOR();

			ShaderPlatforms.Remove(PlatformIndex--);
		}
		else
		{
			warnf(TEXT("Compiling shaders for %s"),ShaderPlatformToText(ShaderPlatform));

			// Create the shader precompiler for the target platform.
			check(!GConsoleShaderPrecompilers[ShaderPlatform]);
			if( ShaderPlatform != SP_PCD3D_SM4 &&
				ShaderPlatform != SP_PCD3D_SM3 &&
				ShaderPlatform != SP_PCD3D_SM2)
			{
				GConsoleShaderPrecompilers[ShaderPlatform] = ConsoleSupport->GetGlobalShaderPrecompiler();
			}
		}
	}

	if(!ShaderPlatforms.Num())
	{
		SET_WARN_COLOR(COLOR_RED);
		warnf(NAME_Error, TEXT("No valid platforms specified. Run with no parameters for list of known platforms."));
		CLEAR_WARN_COLOR();
		return 1;
	}

	// figure out what packages to iterate over
	TArray<FString> PackageList;
	FString SinglePackage;
	if (Parse(*Params, TEXT("PACKAGE="), SinglePackage))
	{
		FString PackagePath;
		if (!GPackageFileCache->FindPackageFile(*SinglePackage, NULL, PackagePath))
		{
			SET_WARN_COLOR(COLOR_RED);
			warnf(NAME_Error, TEXT("Failed to find file %s"), *SinglePackage);
			CLEAR_WARN_COLOR();
			return 1;
		}
		else
		{
			PackageList.AddItem(PackagePath);

			bProcessDependencies = ParseParam(*Params, TEXT("depends"));
		}
	}
	else
	{
		PackageList = GPackageFileCache->GetPackageFileList();
	}

	FString ForceName;
	Parse(*Params, TEXT("FORCE="), ForceName);

	// make sure we have all global shaders for the platform
	for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
	{
		const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);
		VerifyGlobalShaders(ShaderPlatform);
	}

	FLOAT PackageLoadingTime = 0;
	FLOAT ObjectLoadingTime = 0;
	FLOAT TotalProcessingTime = 0;
	FLOAT GCTime = 0;

	UINT NumFastPackages = 0;
	UINT NumFullyLoadedPackages = 0;

	DOUBLE StartProcessingTime = appSeconds();
	for (INT PackageIndex = 0; PackageIndex < PackageList.Num(); PackageIndex++)
	{
		// Skip maps with default map extension if -skipmaps command line option is used.
		if( bShouldSkipMaps && FFilename(PackageList(PackageIndex)).GetExtension() == FURL::DefaultMapExt )
		{
			SET_WARN_COLOR(COLOR_DARK_GREEN);
			warnf(TEXT("Skipping map %s..."), *PackageList(PackageIndex));
			CLEAR_WARN_COLOR();
			continue;
		}

		if (PackageList(PackageIndex). InStr(TEXT("ShaderCache")) != -1)
		{
			SET_WARN_COLOR(COLOR_DARK_GREEN);
			warnf(TEXT("Skipping shader cache %s..."), *PackageList(PackageIndex));
			CLEAR_WARN_COLOR();
			continue;
		}

		SET_WARN_COLOR(COLOR_GREEN);
		warnf(TEXT("Loading %s..."), *PackageList(PackageIndex));
		CLEAR_WARN_COLOR();

		ULinkerLoad* PackageLinker = NULL;
		UBOOL bFullyLoadPackage = FALSE;

		// Check if there are any terrain actors in the package.  
		// If there are, we need to load the whole package to workaround LoadObject<ATerrain>() failing.
		if (!bProcessDependencies)
		{
			// Load the package's linker.
			UObject::BeginLoad();
			PackageLinker = UObject::GetPackageLinker(NULL,*PackageList(PackageIndex),LOAD_None,NULL,NULL);
			UObject::EndLoad();

			if(PackageLinker)
			{
				for(INT ExportIndex = 0;ExportIndex < PackageLinker->ExportMap.Num();ExportIndex++)
				{
					if(PackageLinker->GetExportClassName(ExportIndex) == ATerrain::StaticClass()->GetFName())
					{
						// There is at least one terrain actor in the package, the whole package needs to be loaded.
						bFullyLoadPackage = TRUE;
						break;
					}
				}
			}
		}

		if (bProcessDependencies || bFullyLoadPackage)
		{
			NumFullyLoadedPackages++;
			// If we're processing dependencies, we need to load the package to determine its dependencies.

			DOUBLE StartLoadPackageTime = appSeconds();
			// Load the package.
			UPackage* Package = Cast<UPackage>(UObject::LoadPackage( NULL, *PackageList(PackageIndex), LOAD_None ));
			PackageLoadingTime += appSeconds() - StartLoadPackageTime;

			// go over all the materials
			for (TObjectIterator<UMaterial> It; It; ++It)
			{
				UMaterial* Material = *It;

				// if we are loading a single package, and we want to process its dependencies, then don't restrict by package
				if (bProcessDependencies || Material->IsIn(Package))
				{
					ProcessMaterial(Material);
				}
			}

			// go over all the material instances with static parameters
			for (TObjectIterator<UMaterialInstance> It; It; ++It)
			{
				UMaterialInstance* MaterialInstance = *It;
				// if we are loading a single package, and we want to process its dependencies, then don't restrict by package
				if (bProcessDependencies || MaterialInstance->IsIn(Package))
				{
					ProcessMaterialInstance(MaterialInstance);
				}
			}

			for (TObjectIterator<ATerrain> It; It; ++It)
			{
				ATerrain* Terrain = *It;
				if (Terrain && Terrain->IsIn(Package))
				{
					ProcessTerrain(Terrain);
				}
			}
		}
		else if (PackageLinker)
		{
			NumFastPackages++;
			// If we don't need to process dependencies, we can skip loading the entire package and only load the relevant objects.
			for(INT ExportIndex = 0;ExportIndex < PackageLinker->ExportMap.Num();ExportIndex++)
			{
				FName ClassName = PackageLinker->GetExportClassName(ExportIndex);
				FName ClassPackageName = PackageLinker->GetExportClassPackage(ExportIndex);

				DOUBLE StartLoadObjectTime = appSeconds();
				// Load the object's class so we can do a robust comparison, handling inheritance.
				UClass* ObjectClass = LoadObject<UClass>(NULL,*(ClassPackageName.ToString() + "." + ClassName.ToString()),NULL,LOAD_None,NULL);
				ObjectLoadingTime += appSeconds() - StartLoadObjectTime;

				if (ObjectClass)
				{
					if (ObjectClass->IsChildOf(UMaterial::StaticClass()))
					{
						StartLoadObjectTime = appSeconds();
						UMaterial* Material = LoadObject<UMaterial>(NULL,*PackageLinker->GetExportPathName(ExportIndex),*PackageList(PackageIndex),LOAD_None,NULL);
						ObjectLoadingTime += appSeconds() - StartLoadObjectTime;

						if(Material)
						{
							ProcessMaterial(Material);
						}
					}
					else if (ObjectClass->IsChildOf(UMaterialInstance::StaticClass()))
					{
						StartLoadObjectTime = appSeconds();
						UMaterialInstance* MaterialInstance = LoadObject<UMaterialInstance>(NULL,*PackageLinker->GetExportPathName(ExportIndex),*PackageList(PackageIndex),LOAD_None,NULL);
						ObjectLoadingTime += appSeconds() - StartLoadObjectTime;

						if(MaterialInstance)
						{
							ProcessMaterialInstance(MaterialInstance);
						}
					}
				}

				if(ClassName == ATerrain::StaticClass()->GetFName())
				{
					appErrorf(TEXT("Terrain actor found when trying to use the fast path!"));
				}
			}
		}

		// save out the local shader caches
		SaveLocalShaderCaches();

		DOUBLE StartGCTime = appSeconds();
		// close the package
		UObject::CollectGarbage(RF_Native);
		GCTime += appSeconds() - StartGCTime;
	}
	TotalProcessingTime += appSeconds() - StartProcessingTime;

	warnf(TEXT("Package processing complete.\n")
		TEXT("	TotalProcessingTime = %f,\n")
		TEXT("	Material = %f, MI = %f, Terrain = %f,\n")
		TEXT("	NumFullyLoadedPackages = %u, PackageLoadingTime = %f,\n")
		TEXT("	NumFastPackages = %u, ObjectLoadingTime = %f,\n")
		TEXT("	GCTime = %f\n"),
		TotalProcessingTime,
		MaterialProcessingTime, MaterialInstanceProcessingTime, TerrainProcessingTime,
		NumFullyLoadedPackages, PackageLoadingTime,
		NumFastPackages, ObjectLoadingTime,
		GCTime);

	// Reset the shader precompiler reference to NULL;
	for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
	{
		const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);

		// destroy the precompiler objects
		GConsoleShaderPrecompilers[ShaderPlatform] = NULL;
	}

	// save out the local shader caches
	SaveLocalShaderCaches();

	// if we're saving the ref shader cache, save it now
	if (bSaveReferenceShaderCache)
	{
		for(INT PlatformIndex = 0;PlatformIndex < ShaderPlatforms.Num();PlatformIndex++)
		{
			const EShaderPlatform ShaderPlatform = ShaderPlatforms(PlatformIndex);

			// mark it as dirty so it will save
			GetLocalShaderCache(ShaderPlatform)->MarkDirty();

			// save it as the reference package
			SaveLocalShaderCache(ShaderPlatform,*GetReferenceShaderCacheFilename(ShaderPlatform));
		}
	}

	return 0;
}
IMPLEMENT_CLASS(UPrecompileShadersCommandlet)
