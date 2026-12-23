/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "EnginePrivate.h"
#include "EngineUserInterfaceClasses.h"
#include "EngineUIPrivateClasses.h"
#include "DownloadableContent.h"

// @todo: figure out a good way to use Combine without including FConfigCacheIni.h maybe?
#include "FConfigCacheIni.h"



// global objects
FDownloadableContent* GDownloadableContent = NULL;
FPlatformDownloadableContent* GPlatformDownloadableContent = NULL;


// are mods disabled?
UBOOL GNoInstallMods = FALSE;


FDLCBundle::FDLCBundle(const FString& InDLCRoot, const FString& InDirectory)
	:	Directory( InDirectory )
{
	// Find all the packages in the content.
	appFindFilesInDirectory(PackageFiles, *(InDLCRoot + Directory), TRUE, FALSE);
	// Find all the non-packages in the content.
	appFindFilesInDirectory(NonPackageFiles, *(InDLCRoot + Directory), FALSE, TRUE);
}

void FDLCBundle::FindDLCFiles(const FString& DLCRoot, TArray<FDLCBundle>& OutBundles)
{
	TArray<FString> DLCDirectories;
	GFileManager->FindFiles(DLCDirectories, *(DLCRoot + TEXT("*")), FALSE, TRUE);

	// Create bundles for any subdirectory of the root.  We don't load files from
	// the root itself because each bundle needs a name (ie the directory name).
	for (INT DLCIndex = 0; DLCIndex < DLCDirectories.Num(); DLCIndex++)
	{
		new(OutBundles) FDLCBundle( DLCRoot,  DLCDirectories(DLCIndex) );
	}
}

/**
 * This will add files that were downloaded (or similar mechanism) to the engine. The
 * files themselves will have been found in a platform-specific method.
 *
 * @param Name Friendly, displayable name of the DLC
 * @param PackageFiles The list of files that are game content packages (.upk etc)
 * @param NonPacakgeFiles The list of files in the DLC that are everything but packages (.ini, etc)
 * @param UserIndex Optional user index to associate with the content (used for removing)
 */
UBOOL FDownloadableContent::InstallDownloadableContent(const TCHAR* Name, const TArray<FString>& PackageFiles, const TArray<FString>& NonPackageFiles, INT UserIndex)
{
	// if installing mods is disal
	if (GNoInstallMods)
	{
		// add this DLC to the list of "installed" DLCs so that the UI can still delete the mods
		InstalledDLCs.AddItem(Name);
		return TRUE;
	}

	// attempt to case the engine to a GameEngine
	UGameEngine* GameEngine = Cast<UGameEngine>(GEngine);

	// temporarily allow the GConfigCache to perform file operations if they were off
	UBOOL bWereFileOpsDisabled = GConfig->AreFileOperationsDisabled();
	GConfig->EnableFileOperations();

	// tell ini cache that any new ini sections in the loop below are special downloaded sections
	GConfig->StartUsingDownloadedCache(UserIndex);

	// get a list of all known config files
	TArray<FFilename> ConfigFiles;
	GConfig->GetConfigFilenames(ConfigFiles);

	// tell the ini cache about all the new ini files
	UBOOL bIsDLCValid = TRUE;
	// go over all ini/loc files and make sure they are valid (otherwise, deny the DLC)
	for (INT FileIndex = 0; FileIndex < NonPackageFiles.Num(); FileIndex++)
	{
		FFilename FullFilename = FFilename(NonPackageFiles(FileIndex));
		FFilename ContentFile = FullFilename.GetCleanFilename();

		// get filename extension
		FString Ext = ContentFile.GetExtension();
			
		// skip any non-ini/loc (for current language) files
		if (Ext != TEXT("ini") && Ext != UObject::GetLanguage())
		{
			continue;
		}

		// look for the optional special divider string
		#define DividerString TEXT("__")
		INT Divider = ContentFile.InStr(DividerString);
		// if we found it, just use what's after the divider
		if (Divider != -1)
		{
			ContentFile = ContentFile.Right(ContentFile.Len() - (Divider + appStrlen(DividerString)));
		}

		// check if the game will allow this 
		if (!IsIniOrLocFileValid(FullFilename, ContentFile, ConfigFiles))
		{
			bIsDLCValid = FALSE;
			debugf(TEXT("Mod/DLC %s is not safe due to ini file %s. It will not be installed!"), Name, *FullFilename.GetCleanFilename());
		}
	}

	// only install it if it was valid
	if (bIsDLCValid)
	{
		//debugf(TEXT("----- Mod/DLC %s is safe!"), Name );

		// tell the package cache about all the new packages
		for (INT PackageIndex = 0; PackageIndex < PackageFiles.Num(); PackageIndex++)
		{
			//debugf(TEXT("-----!!!!!!!!!!! caching %s"), *PackageFiles(PackageIndex) );
			GPackageFileCache->CacheDownloadedPackage(*PackageFiles(PackageIndex), UserIndex);
		}

		// always fully load the GuidCache while the DLC is loaded
		TArray<FName> GuidCache;
		GuidCache.AddItem(FName(*(FString("GuidCache_") + Name)));
		GameEngine->AddPackagesToFullyLoad(FULLYLOAD_Always, TEXT(""), GuidCache, TRUE);

		// classes and per-object-config objects the installed files have sections for: they read their settings again
		TArray<UClass*> ClassesToReload;
		TArray<UObject*> ObjectsToReload;

		for (INT FileIndex = 0; FileIndex < NonPackageFiles.Num(); FileIndex++)
		{
			FFilename ContentFile = FFilename(NonPackageFiles(FileIndex)).GetCleanFilename();
			//debugf(TEXT("----- Installing %s"), *ContentFile );

			// get filename extension
			FString Ext = ContentFile.GetExtension();
				
			// skip any non-ini/loc (for current language) files
			if (Ext != TEXT("ini") && Ext != UObject::GetLanguage())
			{
				continue;
			}

			// look for the optional special divider string
			#define DividerString TEXT("__")
			INT Divider = ContentFile.InStr(DividerString);
			// if we found it, just use what's after the divider
			if (Divider != -1)
			{
				ContentFile = ContentFile.Right(ContentFile.Len() - (Divider + appStrlen(DividerString)));
			}

			FConfigFile* NewConfigFile = NULL;
			FString NewConfigFilename;

			// look for the filename in the config files
			UBOOL bWasCombined = FALSE;
			for (INT ConfigFileIndex = 0; ConfigFileIndex < ConfigFiles.Num() && !bWasCombined; ConfigFileIndex++)
			{
				// does the config file (without path) match the DLC file?
				if (ConfigFiles(ConfigFileIndex).GetCleanFilename() == ContentFile)
				{
					//debugf(TEXT("--------- Accepting %s"), *ConfigFiles(ConfigFileIndex) );
					// get the configfile object
					NewConfigFile = GConfig->FindConfigFile(*ConfigFiles(ConfigFileIndex));
					check(NewConfigFile);

					// merge our ini file into the existing one
					NewConfigFile->Combine(*NonPackageFiles(FileIndex));

					debugf(TEXT("Merged DLC config file '%s' into existing config '%s'"), *NonPackageFiles(FileIndex), *ConfigFiles(ConfigFileIndex));

					// mark that we have combined
					bWasCombined = TRUE;

					// remember the filename
					NewConfigFilename = ConfigFiles(ConfigFileIndex);
				}
/*
				else
				{
					debugf(TEXT("--------- Rejecting %s"), *ConfigFiles(ConfigFileIndex) );
				}
*/
			}

			// if it wasn't combined, add a new file
			if (!bWasCombined)
			{
				// we need to create a usable pathname for the new ini/loc file
				if (Ext == TEXT("ini"))
				{
					NewConfigFilename = appGameConfigDir() + ContentFile;
				}
				else
				{
					// put this into any localization directory in the proper language sub-directory (..\ExampleGame\Localization\fra\DLCMap.fra)
					NewConfigFilename = GSys->LocalizationPaths(0) * Ext * ContentFile;
				}
				// first we set a value into the config for this filename (since we will be reading from a different
				// path than we want to store the config under, we can't use LoadFile)
				GConfig->SetBool(TEXT("DLCDummy"), TEXT("A"), FALSE, *NewConfigFilename);

				// now get the one we just made
				NewConfigFile = GConfig->FindConfigFile(*NewConfigFilename);
				
				// read in the file
				NewConfigFile->Combine(*NonPackageFiles(FileIndex));

				debugf(TEXT("Read new DLC config file '%s' into the config cache"), *NonPackageFiles(FileIndex));
			}
			
			check(NewConfigFile);

			// note what the file has sections for (as the later main line's UDownloadableContentManager does)
			{
				FConfigFile InstalledFile;
				InstalledFile.Read(*NonPackageFiles(FileIndex));
				for (TMap<FString, FConfigSection>::TIterator It(InstalledFile); It; ++It)
				{
					const FString& Section = It.Key();
					UClass* SectionClass = FindObject<UClass>(NULL, *Section, TRUE);
					if (SectionClass)
					{
						ClassesToReload.AddUniqueItem(SectionClass);
					}
					else
					{
						const INT Space = Section.InStr(TEXT(" "));
						UObject* PerObject = Space != INDEX_NONE ? FindObject<UObject>(ANY_PACKAGE, *Section.Left(Space), FALSE) : NULL;
						if (PerObject)
						{
							ObjectsToReload.AddUniqueItem(PerObject);
						}
					}
				}
			}

			if (GameEngine)
			{
				// look for packages to load for maps
				TMap<FName, TArray<FName> > MapMappings;
				GConfig->Parse1ToNSectionOfNames(TEXT("Engine.PackagesToFullyLoadForDLC"), TEXT("MapName"), TEXT("Package"), MapMappings, *NewConfigFilename);

				// tell the game engine about the parsed settings
				for(TMap<FName, TArray<FName> >::TIterator It(MapMappings); It; ++It)
				{
					GameEngine->AddPackagesToFullyLoad(FULLYLOAD_Map, It.Key().ToString(), It.Value(), TRUE);
				}

				// now get the per-gametype packages
				for (INT PrePost = 0; PrePost < 2; PrePost++)
				{
					TMap<FString, TArray<FString> > GameMappings;
					GConfig->Parse1ToNSectionOfStrings(TEXT("Engine.PackagesToFullyLoadForDLC"), PrePost ? TEXT("GameType_PostLoadClass") : TEXT("GameType_PreLoadClass"), TEXT("Package"), GameMappings, *NewConfigFilename);

					// tell the game engine about the parsed settings
					for(TMap<FString, TArray<FString> >::TIterator It(GameMappings); It; ++It)
					{
						// convert array of string package names to names
						TArray<FName> PackageNames;
						for (INT PackageIndex = 0; PackageIndex < It.Value().Num(); PackageIndex++)
						{
							PackageNames.AddItem(FName(*It.Value()(PackageIndex)));
						}
						GameEngine->AddPackagesToFullyLoad(PrePost ? FULLYLOAD_Game_PostLoadClass : FULLYLOAD_Game_PreLoadClass, It.Key(), PackageNames, TRUE);
					}
				}

				// Finally, register the "for all gametype" packages.
				const TCHAR* LoadForAllGameTypesIniSection = TEXT("LoadForAllGameTypes");
				const TMultiMap<FString,FString>* AllGameTypeList = GConfig->GetSectionPrivate( LoadForAllGameTypesIniSection, FALSE, TRUE, *NewConfigFilename );
				if ( LoadForAllGameTypesIniSection && AllGameTypeList )
				{
					TArray<FName> PackageNames;
					for( TMultiMap<FString,FString>::TConstIterator It(*AllGameTypeList) ; It ; ++It )
					{
						const FString& PackageName = It.Value();
						PackageNames.AddItem(FName(*PackageName));
						//debugf(TEXT("----------- Adding %s"), *PackageName);
					}
					GameEngine->AddPackagesToFullyLoad( FULLYLOAD_Game_PostLoadClass, TEXT("LoadForAllGameTypes"), PackageNames, TRUE );
				}
			}
		}

		// the settings are in the config cache now: objects that have read theirs before read them again
		if (ClassesToReload.Num())
		{
			for (FObjectIterator It; It; ++It)
			{
				UClass* Class = It->GetClass();
				// per-object-config objects are named by their own sections
				if (Class->HasAnyClassFlags(CLASS_Config | CLASS_Localized) && !Class->HasAnyClassFlags(CLASS_PerObjectConfig))
				{
					for (INT ClassIndex = 0; ClassIndex < ClassesToReload.Num(); ClassIndex++)
					{
						if (It->IsA(ClassesToReload(ClassIndex)))
						{
							It->ReloadConfig();
							It->ReloadLocalized();
							break;
						}
					}
				}
			}
		}
		for (INT ObjectIndex = 0; ObjectIndex < ObjectsToReload.Num(); ObjectIndex++)
		{
			ObjectsToReload(ObjectIndex)->ReloadConfig();
			ObjectsToReload(ObjectIndex)->ReloadLocalized();
		}
	}
/*
	else
	{
		debugf(TEXT("----- Mod/DLC %s is not safe! It will not be installed!"), Name );
	}
*/

	// put the ini cache back to normal
	GConfig->StopUsingDownloadedCache();
	
	// re-disable file ops if they were before
	if (bWereFileOpsDisabled)
	{
		GConfig->DisableFileOperations();
	}

	// update everything if it was installed
	if (bIsDLCValid)
	{
		// add this DLC to the list of installed DLCs
		InstalledDLCs.AddItem(Name);

		// let per-game native code run to update anything needed
		OnDownloadableContentChanged(TRUE);
	}
#if PS3
	// if it was invalid, just delete it from the HD
	else
	{
		GPlatformDownloadableContent->DeleteDownloadableContent(Name);
	}
#endif

	return bIsDLCValid;
}

/**
 * Removes downloadable content from the system. Can use UserIndex's or not. Will always remove
 * content that did not have a user index specified
 * 
 * @param MaxUserIndex (Platform-dependent) max number of users to flush (this will iterate over all users from 0 to MaxNumUsers), as well as NO_USER 
 */
void FDownloadableContent::RemoveAllDownloadableContent(INT MaxUserIndex)
{
	// clear out all DLCs from the list
	InstalledDLCs.Empty();

	// remove content not associated with a user
	GPackageFileCache->ClearDownloadedPackages();
	GConfig->RemoveDownloadedSections();

	// remove any existing content packages for all users
	for (INT UserIndex = 0; UserIndex < MaxUserIndex; UserIndex++)
	{
		GPackageFileCache->ClearDownloadedPackages(UserIndex);
		GConfig->RemoveDownloadedSections(UserIndex);
	}

	// let per-game native code run to update anything needed
	OnDownloadableContentChanged(FALSE);

	// cleanup the list of packages to load for maps
	UGameEngine* GameEngine = Cast<UGameEngine>(GEngine);
	if (GameEngine)
	{
		// cleanup all of the fully loaded packages for maps (may not free memory until next GC)
		GameEngine->CleanupAllPackagesToFullyLoad();
	}
}

/**
 * Game-specific code to handle DLC being added or removed
 * 
 * @param bContentWasInstalled TRUE if DLC was installed, FALSE if it was removed
 */
void FDownloadableContent::OnDownloadableContentChanged(UBOOL bContentWasInstalled)
{
	// game-specific, nothing to do here
}

/**
 * @return the list of all installed DLC
 */
TArray<FString> FDownloadableContent::GetDownloadableContentList()
{
	return InstalledDLCs;
}

/** Default implementation is to simply call InstallDownloadableContent against each bundle. */
void FDownloadableContent::InstallDLCBundles(TArray<FDLCBundle>& Bundles)
{
	for ( INT BundleIndex = 0 ; BundleIndex < Bundles.Num() ; ++BundleIndex )
	{
		const FDLCBundle& Bundle = Bundles(BundleIndex);
		InstallDownloadableContent( *Bundle.Directory, Bundle.PackageFiles, Bundle.NonPackageFiles );
	}
}





/**
 * Looks on disk for DLC and install it
 */
void FPlatformDownloadableContent::FindDownloadableContent()
{
	debugf(TEXT("Looking for DLC..."));

	// look for any DLC installed
	TArray<FString> DLCDirectories;
	FString DLCRoot = TEXT("..\\DLC\\");
	GFileManager->FindFiles(DLCDirectories, *(DLCRoot + TEXT("*")), FALSE, TRUE);

	// the DLCDirectories should now contain a list of all DLCs
	for (INT DLCIndex = 0; DLCIndex < DLCDirectories.Num(); DLCIndex++)
	{
		debugf(TEXT("  Found DLC dir %s..."), *DLCDirectories(DLCIndex));
		TArray<FString> PackageFiles;
		TArray<FString> NonPackageFiles;

		// find all the packages in the content
		appFindFilesInDirectory(PackageFiles, *(DLCRoot + DLCDirectories(DLCIndex)), TRUE, FALSE);

		// find all the non-packages in the content
		appFindFilesInDirectory(NonPackageFiles, *(DLCRoot + DLCDirectories(DLCIndex)), FALSE, TRUE);

		// tell engine about the DLC
		GDownloadableContent->InstallDownloadableContent(*DLCDirectories(DLCIndex), PackageFiles, NonPackageFiles);
	}

	// the shaders of the known mods, now that the player's packages are known
	LoadShippedShaderCache();
}

/**
 * Deletes a single DLC from the system (physically removes it, not just uninstalls it)
 *
 * @param Name Name of the DLC to delete
 */
void FPlatformDownloadableContent::DeleteDownloadableContent(const TCHAR* Name)
{
	// make path to DLC directory
	FString DLCRoot = TEXT("/../DLC/");
	DLCRoot += Name;

	// delete the entire directory, just like that :)
	GFileManager->DeleteDirectory(*DLCRoot, FALSE, TRUE);
}




/**
 * Looks on disk for DLC and install it
 */
void FPCPlatformDownloadableContent::FindDownloadableContent()
{
	debugf(TEXT("Looking for DLC..."));

	// look for any DLC and install it.
	const FString DLCRoot = TEXT("..\\UTGame\\Published\\CookedPC\\");
	TArray<FDLCBundle> Bundles;
	FDLCBundle::FindDLCFiles( DLCRoot, Bundles );
	// and a total conversion's (-mod=<folder>): each folder of its Published, Unpublished with -useunpublished
	const FString ModDir = appModDir();
	if( ModDir.Len() > 0 )
	{
		FDLCBundle::FindDLCFiles( ModDir + (ParseParam(appCmdLine(), TEXT("UseUnpublished")) ? TEXT("Unpublished") : TEXT("Published")) + PATH_SEPARATOR, Bundles );
	}
	if( GIsEditor )
	{
		// UnrealEd opens the content's maps and what they use: their packages are known by name, their inis stay the game's
		for( INT BundleIndex = 0; BundleIndex < Bundles.Num(); BundleIndex++ )
		{
			const TArray<FString>& PackageFiles = Bundles(BundleIndex).PackageFiles;
			for( INT FileIndex = 0; FileIndex < PackageFiles.Num(); FileIndex++ )
			{
				GPackageFileCache->CacheDownloadedPackage( *PackageFiles(FileIndex) );
			}
		}
	}
	else
	{
		GDownloadableContent->InstallDLCBundles( Bundles );
	}

	// the shaders of the known mods, now that the player's packages are known
	LoadShippedShaderCache();
}
