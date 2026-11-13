//=============================================================================
// Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
//=============================================================================

#include "UnrealEd.h"
#include "Properties.h"
#include "EngineMaterialClasses.h"
#include "UTEditor.h"
#include "UTEditorFactories.h"
#include "UTGameUIClasses.h"
#include "SourceControlIntegration.h"
#include "FConfigCacheIni.h"
#include "BusyCursor.h"
#include "ScopedTransaction.h"
#include "UTGameOnslaughtClasses.h"

#define STATIC_LINKING_MOJO 1

// Register things.
#define NAMES_ONLY
#define AUTOGENERATE_NAME(name) FName UTEDITOR_##name;
#define AUTOGENERATE_FUNCTION(cls,idx,name) IMPLEMENT_FUNCTION(cls,idx,name)
#include "UTEditorClasses.h"
#undef AUTOGENERATE_FUNCTION
#undef AUTOGENERATE_NAME
#undef NAMES_ONLY

// Register natives.
#define NATIVES_ONLY
#define NAMES_ONLY
#define AUTOGENERATE_NAME(name)
#define AUTOGENERATE_FUNCTION(cls,idx,name)
#include "UTEditorClasses.h"
#undef AUTOGENERATE_FUNCTION
#undef AUTOGENERATE_NAME
#undef NATIVES_ONLY
#undef NAMES_ONLY

/**
 * Initialize registrants, basically calling StaticClass() to create the class and also 
 * populating the lookup table.
 *
 * @param	Lookup	current index into lookup table
 */
void AutoInitializeRegistrantsUTEditor( INT& Lookup )
{
	AUTO_INITIALIZE_REGISTRANTS_UTEDITOR;
}

/**
 * Auto generates names.
 */
void AutoGenerateNamesUTEditor()
{
	#define NAMES_ONLY
	#define AUTOGENERATE_FUNCTION(cls,idx,name)
    #define AUTOGENERATE_NAME(name) UTEDITOR_##name = FName(TEXT(#name));
	#include "UTEditorClasses.h"
	#undef AUTOGENERATE_FUNCTION
	#undef AUTOGENERATE_NAME
	#undef NAMES_ONLY
}

IMPLEMENT_CLASS(UUTMapMusicInfoFactoryNew);
IMPLEMENT_CLASS(UGenericBrowserType_UTMapMusicInfo);
IMPLEMENT_CLASS(UUTEditorEngine);
IMPLEMENT_CLASS(UUTUnrealEdEngine);

IMPLEMENT_CLASS(UUTCheckCustomCharPartsCommandlet);

/*------------------------------------------------------------------------------
     UUTMapMusicInfoFactoryNew.
------------------------------------------------------------------------------*/

void UUTMapMusicInfoFactoryNew::StaticConstructor()
{
	new(GetClass()->HideCategories) FName(NAME_Object);
}

/**
 * Initializes property values for intrinsic classes.  It is called immediately after the class default object
 * is initialized against its archetype, but before any objects of this class are created.
 */
void UUTMapMusicInfoFactoryNew::InitializeIntrinsicPropertyValues()
{
	SupportedClass		= UUTMapMusicInfo::StaticClass();
	bCreateNew			= TRUE;
	bEditAfterNew		= TRUE;
	Description			= TEXT("UT Map Music");
}

UObject* UUTMapMusicInfoFactoryNew::FactoryCreateNew(UClass* Class,UObject* InParent,FName Name,EObjectFlags Flags,UObject* Context,FFeedbackContext* Warn)
{
	return StaticConstructObject(Class,InParent,Name,Flags);
}

void UGenericBrowserType_UTMapMusicInfo::Init()
{
	SupportInfo.AddItem(FGenericBrowserTypeInfo(UUTMapMusicInfo::StaticClass(), FColor(200,128,128), NULL, 0, this));
}

/** checks if the given file is read only. If so, attempts to check it out to make it not read only.
 * @return whether the file is still read only
 */
static UBOOL CheckReadOnly(const FString& Filename, UBOOL bSkipCheckout, UBOOL bAutoCheckout)
{
	if (GFileManager->IsReadOnly(*Filename))
	{
#if HAVE_SCC
		if (!bSkipCheckout && (bAutoCheckout || GWarn->YesNof(LocalizeSecure(LocalizeQuery(TEXT("CheckoutPerforce"),TEXT("Core")), *Filename))))
		{
			// Attempt to check out the file
			FSourceControlIntegration* SCC = new FSourceControlIntegration;
			SCC->CheckOut(*(GFileManager->GetCurrentDirectory() + Filename));
			delete SCC;
		}
#endif // HAVE_SCC
		if (GFileManager->IsReadOnly(*Filename))
		{
			return TRUE;
		}
	}

	return FALSE;
}

/** gets the full path of the .ini file we should use for autoexporting the specified class's menu data */
static FString GetIniPath(UUTUIResourceDataProvider* Provider, UClass* TheClass)
{
	FString IniPath = appGameConfigDir();
	if (Provider->IniName != TEXT(""))
	{
		IniPath += Provider->IniName + TEXT(".ini");
	}
	else if (TheClass->GetOutermost()->GetName().StartsWith(TEXT("UT")))
	{
		IniPath += FString::Printf(TEXT("%s.ini"), *TheClass->GetOutermost()->GetName());
	}
	else
	{
		IniPath += FString::Printf(TEXT("UT%s.ini"), *TheClass->GetOutermost()->GetName());
	}
	return IniPath;
}

void UUTEditorEngine::PostScriptCompile()
{
	if (ParseParam(appCmdLine(), TEXT("NOINIEXPORT")))
	{
		return;
	}

	// load up all of the providers in .ini files, so that if a mutator has an entry in a different .ini than we expect, we can still find it
	UUTUIDataStore_MenuItems* DefaultDataStore = UUTUIDataStore_MenuItems::StaticClass()->GetDefaultObject<UUTUIDataStore_MenuItems>();
	TArray<UUTUIResourceDataProvider*> Providers;
	DefaultDataStore->GetAllResourceDataProviders(UUTUIDataProvider_Mutator::StaticClass(), Providers);
	Providers.Reset();
	DefaultDataStore->GetAllResourceDataProviders(UUTUIDataProvider_GameModeInfo::StaticClass(), Providers);
	Providers.Reset();
	DefaultDataStore->GetAllResourceDataProviders(UUTUIDataProvider_Weapon::StaticClass(), Providers);

	// find all concrete, exportable Mutator, GameInfo, and Weapon classes
	// also get all Ammo classes, used when exporting weapons
	TArray<UClass*> MutatorClasses;
	TArray<UClass*> GameInfoClasses;
	TArray<UClass*> WeaponClasses;
	TArray<UClass*> AmmoClasses;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (!(It->ClassFlags & CLASS_Abstract))
		{
			if (It->IsChildOf(AUTMutator::StaticClass()))
			{
				if (It->GetDefaultObject<AUTMutator>()->bExportMenuData)
				{
					MutatorClasses.AddItem(*It);
				}
			}
			else if (It->IsChildOf(AUTGame::StaticClass()))
			{
				if (It->GetDefaultObject<AUTGame>()->bExportMenuData)
				{
					GameInfoClasses.AddItem(*It);
				}
			}
			else if (It->IsChildOf(AUTWeapon::StaticClass()))
			{
				if (It->GetDefaultObject<AUTWeapon>()->bExportMenuData)
				{
					WeaponClasses.AddItem(*It);
				}
			}
			else if (It->IsChildOf(AUTAmmoPickupFactory::StaticClass()))
			{
				AmmoClasses.AddItem(*It);
			}
		}
	}

	const UBOOL bSkipCheckout = (ParseParam(appCmdLine(), TEXT("SILENTBUILD")) || ParseParam(appCmdLine(), TEXT("UNATTENDED")));
	const UBOOL bAutoCheckout = ParseParam(appCmdLine(), TEXT("auto"));

	// for each class found, find its resource provider entry in the .ini and update it if necessary (creating it if one does not yet exist)

	// Mutators
	for (INT i = 0; i < MutatorClasses.Num(); i++)
	{
		AMutator* DefaultMut = MutatorClasses(i)->GetDefaultObject<AMutator>();
		FString MutatorGroupString;
		for (INT j = 0; j < DefaultMut->GroupNames.Num(); j++)
		{
			if (j > 0)
			{
				MutatorGroupString += TEXT("|");
			}
			MutatorGroupString += DefaultMut->GroupNames(j);
		}

		UUTUIDataProvider_Mutator* Provider = FindObject<UUTUIDataProvider_Mutator>(GetTransientPackage(), *MutatorClasses(i)->GetName(), TRUE);
		UBOOL bNeedToSave;
		if (Provider != NULL)
		{
			bNeedToSave = (Provider->GroupNames != MutatorGroupString);
		}
		else
		{
			Provider = ConstructObject<UUTUIDataProvider_Mutator>(UUTUIDataProvider_Mutator::StaticClass(), GetTransientPackage(), MutatorClasses(i)->GetFName());
			bNeedToSave = TRUE;
		}

		if (bNeedToSave)
		{
			FString IniPath = GetIniPath(Provider, MutatorClasses(i));
			bNeedToSave = !CheckReadOnly(IniPath, bSkipCheckout, bAutoCheckout);
			if (bNeedToSave)
			{
				warnf(TEXT("Updating %s's menu information in %s"), *MutatorClasses(i)->GetName(), *FFilename(IniPath).GetCleanFilename());
				Provider->ClassName = MutatorClasses(i)->GetPathName();
				Provider->GroupNames = MutatorGroupString;
				if (Provider->FriendlyName == TEXT(""))
				{
					Provider->FriendlyName = MutatorClasses(i)->GetName();
				}
				Provider->SaveConfig(0, *IniPath);
			}
			else
			{
				warnf(TEXT("Unable to update %s's menu information in %s because the file is read-only"), *MutatorClasses(i)->GetName(), *FFilename(IniPath).GetCleanFilename());
			}
		}
	}
	// GameInfos
	for (INT i = 0; i < GameInfoClasses.Num(); i++)
	{
		AUTGame* DefaultGame = GameInfoClasses(i)->GetDefaultObject<AUTGame>();
		FString MapPrefixesString;
		for (INT j = 0; j < DefaultGame->MapPrefixes.Num(); j++)
		{
			if (j > 0)
			{
				MapPrefixesString += TEXT("|");
			}
			MapPrefixesString += DefaultGame->MapPrefixes(j);
		}

		UUTUIDataProvider_GameModeInfo* Provider = FindObject<UUTUIDataProvider_GameModeInfo>(GetTransientPackage(), *GameInfoClasses(i)->GetName(), TRUE);
		UBOOL bNeedToSave;
		if (Provider != NULL)
		{
			bNeedToSave = (MapPrefixesString != Provider->Prefixes);
		}
		else
		{
			Provider = ConstructObject<UUTUIDataProvider_GameModeInfo>(UUTUIDataProvider_GameModeInfo::StaticClass(), GetTransientPackage(), GameInfoClasses(i)->GetFName());
			bNeedToSave = TRUE;
		}

		if (bNeedToSave)
		{
			FString IniPath = GetIniPath(Provider, GameInfoClasses(i));
			bNeedToSave = !CheckReadOnly(IniPath, bSkipCheckout, bAutoCheckout);
			if (bNeedToSave)
			{
				warnf(TEXT("Updating %s's menu information in %s"), *GameInfoClasses(i)->GetName(), *FFilename(IniPath).GetCleanFilename());
				Provider->GameMode = GameInfoClasses(i)->GetPathName();
				Provider->Prefixes = MapPrefixesString;
				
				if (Provider->FriendlyName == TEXT(""))
				{
					Provider->FriendlyName = GameInfoClasses(i)->GetName();
				}
				if (Provider->GameSettingsClass == TEXT(""))
				{
					Provider->GameSettingsClass = TEXT("UTGameSettingsDM");
				}
				if (Provider->OptionSet == TEXT(""))
				{
					Provider->OptionSet = TEXT("DM");
				}
				Provider->SaveConfig(0, *IniPath);
			}
			else
			{
				warnf(TEXT("Unable to update %s's menu information in %s because the file is read-only"), *GameInfoClasses(i)->GetName(), *FFilename(IniPath).GetCleanFilename());
			}
		}
	}
	// Weapons
	for (INT i = 0; i < WeaponClasses.Num(); i++)
	{
		// get the ammo class used by this weapon (if any)
		UClass* MyAmmoClass = NULL;
		for (INT j = 0; j < AmmoClasses.Num(); j++)
		{
			if (AmmoClasses(j)->GetDefaultObject<AUTAmmoPickupFactory>()->TargetWeapon == WeaponClasses(i))
			{
				MyAmmoClass = AmmoClasses(j);
				break;
			}
		}
		UUTUIDataProvider_Weapon* Provider = FindObject<UUTUIDataProvider_Weapon>(GetTransientPackage(), *WeaponClasses(i)->GetName(), TRUE);
		UBOOL bNeedToSave;
		if (Provider != NULL)
		{
			// multiple ammo types could point to the same weapon, so only re-export if the current value is completely invalid
			bNeedToSave = (Provider->AmmoClassPath != TEXT("")) ? (FindObject<UClass>(NULL, *Provider->AmmoClassPath, TRUE) == NULL) : (MyAmmoClass != NULL);
		}
		else
		{
			Provider = ConstructObject<UUTUIDataProvider_Weapon>(UUTUIDataProvider_Weapon::StaticClass(), GetTransientPackage(), WeaponClasses(i)->GetFName());
			bNeedToSave = TRUE;
		}

		if (bNeedToSave)
		{
			FString IniPath = GetIniPath(Provider, WeaponClasses(i));
			bNeedToSave = !CheckReadOnly(IniPath, bSkipCheckout, bAutoCheckout);
			if (bNeedToSave)
			{
				warnf(TEXT("Updating %s's menu information in %s"), *WeaponClasses(i)->GetName(), *FFilename(IniPath).GetCleanFilename());
				Provider->ClassName = WeaponClasses(i)->GetPathName();
				
				if (Provider->FriendlyName == TEXT(""))
				{
					Provider->FriendlyName = WeaponClasses(i)->GetName();
				}
				Provider->AmmoClassPath = (MyAmmoClass != NULL) ? MyAmmoClass->GetPathName() : TEXT("");
				Provider->SaveConfig(0, *IniPath);
			}
			else
			{
				warnf(TEXT("Unable to update %s's menu information in %s because the file is read-only"), *WeaponClasses(i)->GetName(), *FFilename(IniPath).GetCleanFilename());
			}
		}
	}
}

static FString ConvertUnicodeFStringToAnsi(FString UniCodeString)
{
	if ( UniCodeString == TEXT("") || appIsPureAnsi(*UniCodeString) )
	{
		return UniCodeString;
	}

	for (INT i=0;i<UniCodeString.Len();i++)
	{
		INT Ord = INT( UniCodeString[i] );
		if ( Ord > 255 )
		{
			if ( Ord == 8217 )
			{
				UniCodeString[i] = '\'';
			}
			else if (Ord == 8220 || Ord == 8221)
			{
				UniCodeString[i] = '\"';
			}
			else
			{
				UniCodeString[i] = '?';
			}
		}
	}

	FString Result( TCHAR_TO_ANSI(*UniCodeString) );
	if ( !appIsPureAnsi(*Result) )
	{
		debugf(TEXT("Converting [%s] Failed"),*UniCodeString);
	}
	else
	{
		debugf(TEXT("Converted [%s]"),*Result);
	}

	return Result;
}

/** version of the string entry dialog that takes pre-localized strings */
class WxUTDlgGenericStringEntry : public WxDlgGenericStringEntry
{
public:
	int ShowModal(const TCHAR* DialogTitle, const TCHAR* Caption, const TCHAR* DefaultString)
	{
		SetTitle(DialogTitle);
		GetStringCaption().SetLabel(Caption);

		GetStringEntry().SetValue(DefaultString);

		return wxDialog::ShowModal();
	}
};

/** UT-specific editor console commands. */
UBOOL UUTUnrealEdEngine::Exec( const TCHAR* Str, FOutputDevice& Ar )
{
	if (ParseCommand(&Str, TEXT("SAVELINKSETUP")))
	{
		if (GWorld != NULL)
		{
			UUTOnslaughtMapInfo* MapInfo = Cast<UUTOnslaughtMapInfo>(GWorld->GetWorldInfo()->GetMapInfo());
			if (MapInfo != NULL)
			{
				FString SetupName;
				if (!Parse(Str, TEXT("NAME="), SetupName))
				{
					// present a dialog to get the name instead
					WxUTDlgGenericStringEntry Dialog;
					FString SaveLinkSetupTitle = Localize(TEXT("UTUnrealEd"), TEXT("SaveLinkSetupTitle"), TEXT("UTEditor"));
					FString SaveLinkSetupCaption = Localize(TEXT("UTUnrealEd"), TEXT("SaveLinkSetupCaption"), TEXT("UTEditor"));
					INT Result = Dialog.ShowModal( *SaveLinkSetupTitle, *FString::Printf(LocalizeSecure(SaveLinkSetupCaption, *GWorld->GetOutermost()->GetName())),
													MapInfo->EditorPreviewSetup != NAME_None ? *MapInfo->EditorPreviewSetup.ToString() : TEXT("") );
					if (Result == wxID_OK)
					{
						SetupName = Dialog.GetEnteredString();
					}
				}

				if (SetupName != TEXT(""))
				{
					MapInfo->SaveLinkSetupToIni(FName(*SetupName));
				}
			}
		}

		return TRUE;
	}
	else if( ParseCommand(&Str,TEXT("PREPARECHAR")) )
	{
		// Rest of string is assumed to be custom char data
		FString CharText;
		if( Parse(Str, TEXT("CHAR="), CharText) )
		{
			UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());

			// Turn text into character data struct
			FCustomCharData NewCharData = Data->CharDataFromString(CharText);
			if(NewCharData.FamilyID.Len() > 0)
			{
				// Load packages needed, and force textures to stream in in readyness.
				UUTCharFamilyAssetStore* AssetStore = Data->LoadFamilyAssets(NewCharData.FamilyID, TRUE, FALSE);
				for(INT i=0; i<AssetStore->FamilyAssets.Num(); i++)
				{
					UTexture2D* Tex2D = Cast<UTexture2D>(AssetStore->FamilyAssets(i));
					if(Tex2D)
					{
						Tex2D->bForceMiplevelsToBeResident = TRUE;
					}
				}
			}
		}

		return TRUE;
	}
	else if( ParseCommand(&Str,TEXT("BUILDCHAR")) )
	{
		// Must have character description
		FString CharText;
		if( Parse(Str, TEXT("CHAR="), CharText) )
		{
			FString TeamString;
			Parse(Str, TEXT("TEAM="), TeamString);

			UBOOL bFullRes=FALSE;
			ParseUBOOL(Str, TEXT("FULLRES="), bFullRes);

			debugf(TEXT("DESC='%s' TEAM='%s' FULLRES=%s"), *CharText, *TeamString, bFullRes ? TEXT("TRUE") : TEXT("FALSE"));

			WxDlgPackageGroupName dlg;
			const FString Empty;
			if( dlg.ShowModal(Empty, Empty, Empty) == wxID_OK )
			{
				UPackage* NewPackage = NULL;
				FString NewObjName;
				UBOOL bValidPackage = dlg.ProcessNewAssetDlg(&NewPackage, &NewObjName, FALSE, USkeletalMesh::StaticClass());
				if(bValidPackage)
				{
					check(NewPackage);
					check(NewObjName.Len() > 0);

					// Create mesh in desired package with desired name.
					USkeletalMesh* NewMesh = ConstructObject<USkeletalMesh>( USkeletalMesh::StaticClass(), NewPackage, *NewObjName, RF_Public|RF_Transactional|RF_Standalone );
					check(NewMesh);

					UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());

					// Turn text into character data struct
					FCustomCharData NewCharData = Data->CharDataFromString(CharText);
					if(NewCharData.FamilyID.Len() > 0)
					{
						// Load packages needed
						UUTCharFamilyAssetStore* AssetStore = Data->LoadFamilyAssets(NewCharData.FamilyID, TRUE, FALSE);

						// Do merging
						FCustomCharMergeState State = Data->StartCustomCharMerge(NewCharData, TeamString, NewMesh, bFullRes);
						USkeletalMesh* ResultMesh = Data->FinishCustomCharMerge(State);
						if(ResultMesh)
						{
							check(ResultMesh == NewMesh);
							appMsgf(AMT_OK,TEXT("Success!"));
							return TRUE;
						}
						else
						{
							appMsgf(AMT_OK,TEXT("Character building failed - possibly textures not streamed in?"));
						}
						Data->ResetCustomCharMerge(State);
					}
					else
					{
						appMsgf(AMT_OK, TEXT("Invalid Character Data."));
					}

					// Merging failed for some reason - allow garbage collection to get rid of this mesh.
					NewMesh->ClearFlags( RF_Standalone );
					UObject::CollectGarbage( GARBAGE_COLLECTION_KEEPFLAGS );
				}
			}
		}


		return TRUE;
	}
	else if( ParseCommand(&Str,TEXT("HEADSHOT")) )
	{
		// Rest of string is assumed to be skel mesh name
		FString MeshName;
		if( Parse(Str, TEXT("MESH="), MeshName ))
		{
			// Find the mesh we want to take a portrait of
			USkeletalMesh* Mesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *MeshName);
			if(Mesh)
			{
				// Pop up dialog to say where to create new texture.
				WxDlgPackageGroupName dlg;
				const FString Empty;
				if( dlg.ShowModal(Empty, Empty, Empty) == wxID_OK )
				{
					UPackage* NewPackage = NULL;
					FString NewObjName;
					UBOOL bValidPackage = dlg.ProcessNewAssetDlg(&NewPackage, &NewObjName, TRUE, UTexture2D::StaticClass());
					if(bValidPackage)
					{
						check(NewPackage);
						check(NewObjName.Len() > 0);

						UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());

						// Render mesh to render target in transient package.
						UTexture* Portrait = Data->MakeCharPortraitTexture(Mesh, Data->PortraitSetup, Data->PortraitBackgroundMesh);
						if(Portrait)
						{
							// This may return a UTexture2D or a UTextureRenderTarget2D.
							// If its UTexture2D, just duplicate to correct place.
							UTexture2D* PortraitTex2D = Cast<UTexture2D>(Portrait);
							if(PortraitTex2D)
							{
								UTexture2D* NewTex2D = Cast<UTexture2D>(StaticDuplicateObject(PortraitTex2D, PortraitTex2D, NewPackage, *NewObjName, 0));
								NewTex2D->SetFlags(RF_Public|RF_Transactional|RF_Standalone);
							}
							// If not, convert to desired place.
							else
							{
								UTextureRenderTarget2D* Target = CastChecked<UTextureRenderTarget2D>(Portrait);
								Target->ConstructTexture2D(NewPackage, NewObjName, RF_Public|RF_Transactional|RF_Standalone);
							}
						}
						else
						{
							appMsgf(AMT_OK, TEXT("Portrait Rendering Failed."));
						}
					}
				}
			}
			else
			{
				appMsgf(AMT_OK, TEXT("Mesh not found: '%s'"), *MeshName);
			}
		}

		return TRUE;
	}
	else if( ParseCommand(&Str,TEXT("EDITMISSION")) )
	{
		UUTMissionInfo* MissionInfo = FindObject<UUTMissionInfo>(UObject::GetTransientPackage(),TEXT("MissionInfo"));

		if ( !MissionInfo )
		{
			UClass* MissionInfoClass = LoadClass<UUTMissionInfo>(NULL,TEXT("UTGameContent.UTMissionInfo_Content"), NULL, LOAD_None, NULL);
			if (MissionInfoClass)
			{
//				MissionInfo = CastChecked<UUTMissionInfo>(StaticConstructObject(UUTMissionInfo::StaticClass(), UObject::GetTransientPackage(), FName(TEXT("MissionInfo")) ));
				MissionInfo = CastChecked<UUTMissionInfo>(StaticConstructObject(MissionInfoClass, UObject::GetTransientPackage(), FName(TEXT("MissionInfo")) ));
				MissionInfo->AddToRoot();	
			}
			else
			{
				debugf(TEXT("Couldn't Load Class"));
			}
		}

		if (MissionInfo)
		{
			WxPropertyWindowFrame* PropWindow = new WxPropertyWindowFrame;
			PropWindow->Create( GApp->EditorFrame, -1 ,0 ,NULL);
			PropWindow->SetObject( MissionInfo, 1, 1, 1);
			PropWindow->Show();
		}
		return TRUE;
	}
	else if( ParseCommand(&Str,TEXT("SAVEMISSION")) )
	{
		UUTMissionInfo* MissionInfo = FindObject<UUTMissionInfo>(UObject::GetTransientPackage(),TEXT("MissionInfo"));
		if (MissionInfo)
		{
			for (INT i=0;i<MissionInfo->Missions.Num();i++)
			{
				FEMissionInformation Mission = MissionInfo->Missions(i);

				Mission.Title = ConvertUnicodeFStringToAnsi(Mission.Title);
				Mission.Map = ConvertUnicodeFStringToAnsi(Mission.Map);
				Mission.URL = ConvertUnicodeFStringToAnsi(Mission.URL);
				Mission.OpponentFaction = ConvertUnicodeFStringToAnsi(Mission.OpponentFaction);
				for (INT j=0;j<Mission.RequiredTeammates.Num();j++)
				{
					Mission.RequiredTeammates(j) = ConvertUnicodeFStringToAnsi(Mission.RequiredTeammates(j));
				}

				for (INT j=0;j<Mission.RequiredOpponents.Num();j++)
				{
					Mission.RequiredOpponents(j) = ConvertUnicodeFStringToAnsi(Mission.RequiredOpponents(j));
				}
				
				Mission.Location = ConvertUnicodeFStringToAnsi(Mission.Location);
				Mission.BriefingText = ConvertUnicodeFStringToAnsi(Mission.BriefingText);
				Mission.ObjectiveText = ConvertUnicodeFStringToAnsi(Mission.ObjectiveText);

				for (INT j=0;j<Mission.Objectives.Num(); j++)
				{
					Mission.Objectives(j).Text = ConvertUnicodeFStringToAnsi(Mission.Objectives(j).Text);
				}
				MissionInfo->Missions(i) = Mission;
			}
			MissionInfo->SaveConfig();
			debugf(TEXT("Mission Saved"));
		}
		return TRUE;
	}
	else if( ParseCommand(&Str,TEXT("CONVERTMISSION")) )
	{
		UUTMissionInfo* MissionInfo = FindObject<UUTMissionInfo>(UObject::GetTransientPackage(),TEXT("MissionInfo"));

		if ( !MissionInfo )
		{
				MissionInfo = CastChecked<UUTMissionInfo>(StaticConstructObject(UUTMissionInfo::StaticClass(), UObject::GetTransientPackage(), FName(TEXT("MissionInfo")) ));
		}

		if (MissionInfo)
		{
			const TCHAR* InFilename = TEXT("..\\UTGame\\Localization\\INT\\UTGameUI.int");
			const UBOOL bReadOnly = GFileManager->IsReadOnly(InFilename);

			// See if the file is writable, if it isn't, try to check it out using SCC.
			if(bReadOnly == TRUE)
			{
				UBOOL bAbort = TRUE;
#if HAVE_SCC
				if ( GApp->SCC )
				{
					const UBOOL ReturnVal = appMsgf(AMT_YesNo, LocalizeSecure(LocalizeUnrealEd("CheckoutPerforce"), InFilename));
					if(ReturnVal == TRUE)
					{
						GApp->SCC->CheckOut(InFilename);
						if( !GFileManager->IsReadOnly(InFilename) )
						{
							bAbort = FALSE;
						}
					}
				}
#endif // HAVE_SCC
				if ( bAbort )
				{
					debugf(TEXT("Operation aborted; file isn't writable."));
					return TRUE;
				}
			}


			FString Section = TEXT("CampaignObjectiveDesc");
			for (INT i=0;i<MissionInfo->Missions.Num(); i++)
			{
				FString Tag = FString::Printf(TEXT("ObjDesc%i"),MissionInfo->Missions(i).MissionID);
				FString Value = MissionInfo->Missions(i).ObjectiveText;
				FString DataStoreTag = FString::Printf(TEXT("<Strings:UTGameUI.CampaignObjectiveDesc.%s>"),*Tag);
				MissionInfo->Missions(i).ObjectiveText = DataStoreTag;
				GConfig->SetString(*Section, *Tag, *Value, InFilename);

				FString ObjSection = TEXT("CampaignObjectives");
				for (INT j=0;j<MissionInfo->Missions(i).Objectives.Num();j++)
				{
					FString ObjTag = FString::Printf(TEXT("ObjDesc%i_%i"),MissionInfo->Missions(i).MissionID,j);
					FString ObjValue = MissionInfo->Missions(i).Objectives(j).Text;
					FString ObjDataStoreTag = FString::Printf(TEXT("<Strings:UTGameUI.CampaignObjectives.%s>"),*ObjTag);
					MissionInfo->Missions(i).Objectives(j).Text = ObjDataStoreTag;
					GConfig->SetString(*ObjSection, *ObjTag, *ObjValue, InFilename);
				}
			}

			// Reinitialize the config provider since it changed.
			FConfigFile* File = GConfig->FindConfigFile(InFilename);

			if(File)
			{
				File->Write(InFilename);
			}

			MissionInfo->SaveConfig();
		}
	}
	else if( ParseCommand(&Str,TEXT("ADDPICKUPLIGHTS")) )
	{
		const FScopedBusyCursor BusyCursor;
		const FScopedTransaction Transaction( TEXT("Add Pickup Lights") );

		UBOOL bLevelWasModified = FALSE;

		// Delete all existing lights first, while at the same time making a list of pickup factories.
		TArray<AUTPickupFactory*> PickupFactories;
		for( FActorIterator It ; It ; ++It )
		{
			if( It->IsA( AUTPickupLight::StaticClass() ) )
			{
				GWorld->EditorDestroyActor( *It, TRUE );
				bLevelWasModified = TRUE;
			}
			else if ( It->IsA( AUTPickupFactory::StaticClass() ) )
			{
				PickupFactories.AddItem( (AUTPickupFactory*)*It );
			}
		}

		// Loop over pickups, creating lightings for those that need them.
		for( INT FactoryIndex = 0 ; FactoryIndex < PickupFactories.Num() ; ++FactoryIndex )
		{
			AUTPickupFactory* PickupFactory = PickupFactories(FactoryIndex);

			const UBOOL bIsArmorPickup			= PickupFactory->IsA( AUTArmorPickupFactory::StaticClass() );
			const UBOOL bIsHealthPickup			= PickupFactory->IsA( AUTHealthPickupFactory::StaticClass() ) && !PickupFactory->IsA( AUTPickupFactory_HealthVial::StaticClass() );
			const UBOOL bIsWeaponPickup			= PickupFactory->IsA( AUTWeaponPickupFactory::StaticClass() );
			const UBOOL bIsWeaponLockerPickup	= PickupFactory->IsA( AUTWeaponLocker::StaticClass() );

			FVector NewLocation( PickupFactory->Location );
			UClass* LightClass = NULL;
			if( bIsArmorPickup )
			{
				NewLocation += FVector(0,0,-12);
				LightClass = AUTArmorPickupLight::StaticClass();
			}
			else if( bIsHealthPickup )
			{
				NewLocation += FVector(0,0,-12);
				LightClass = AUTHealthPickupLight::StaticClass();
			}
			else if( bIsWeaponPickup )
			{
				NewLocation += FVector(0,0,-12);
				LightClass = AUTWeaponPickupLight::StaticClass();
			}
			else if( bIsWeaponLockerPickup )
			{
				LightClass = AUTWeaponLockerPickupLight::StaticClass();
			}

			if ( LightClass )
			{
				AActor* NewLight = GWorld->SpawnActor( LightClass, NAME_None, NewLocation );
				NewLight->InvalidateLightingCache();
				NewLight->PostEditMove( TRUE );
				NewLight->MarkPackageDirty();
				bLevelWasModified = TRUE;
			}
		}

		if ( bLevelWasModified )
		{
			RedrawLevelEditingViewports();
			GCallbackEvent->Send( CALLBACK_LevelDirtied );
			GCallbackEvent->Send( CALLBACK_RefreshEditor_LevelBrowser );
		}
		return TRUE;
	}

	const UBOOL bProcessed = Super::Exec(Str, Ar);
	return bProcessed;
}

/** Util for finding and replacing a substring within another string. */
static FString ReplaceSubstring(const FString& InString, const FString& Substring, const FString& ReplaceWith)
{
	INT SubstringPos = InString.InStr(Substring);
	if(SubstringPos == INDEX_NONE)
	{
		return TEXT("");
	}

	FString PreSubstring = InString.Left(SubstringPos);
	FString PostSubstring = InString.Mid(SubstringPos+4);
	FString WithSubstring = PreSubstring + ReplaceWith + PostSubstring;

	return WithSubstring;
}

/** Util that takes the currently assigned texture, and looks for a variant for a particular team and skin color. */
static UTexture2D* FindTeamSkinVariant(UTexture2D* InTex, const FString& Team, const FString& Skin)
{
	// Handle null Texture2D
	if(!InTex)
	{
		return NULL;
	}

	FString InTexName = InTex->GetPathName();

	// First, look for V01 and replace with desired team
	FString WithTeam = ReplaceSubstring(InTexName, TEXT("_V01"), FString(TEXT("_")) + Team);
	if(WithTeam.Len() > 0)
	{
		// Then try looking for SK1 and replacing with skin name
		FString WithTeamAndSkin = ReplaceSubstring(WithTeam, TEXT("_SK1"), FString(TEXT("_")) + Skin);
		if(WithTeamAndSkin.Len() > 0)
		{
			// Find that object
			//debugf(TEXT("Looking For: %s"), *WithTeamAndSkin);
			UTexture2D* Tex1 = FindObject<UTexture2D>(ANY_PACKAGE, *WithTeamAndSkin);
			// If successful, use this texture
			if(Tex1)
			{
				return Tex1;
			}
		}

		// Couldn't replace or find - try looking with just Team replaced
		//debugf(TEXT("Looking For: %s"), *WithTeam);
		UTexture2D* Tex2 = FindObject<UTexture2D>(ANY_PACKAGE, *WithTeam);
		if(Tex2)
		{
			return Tex2;
		}
	}

	// If V01 not found, try just replacing SK1 with skin name
	FString WithSkin = ReplaceSubstring(InTexName, TEXT("_SK1"), FString(TEXT("_")) + Skin);
	if(WithSkin.Len() > 0)
	{
		//debugf(TEXT("Looking For: %s"), *WithSkin);
		UTexture2D* Tex3 = FindObject<UTexture2D>(ANY_PACKAGE, *WithSkin);
		if(Tex3)
		{
			return Tex3;
		}
	}

	// Couldn't find any useful variation
	return InTex;
}

void CheckTex(UTexture* Tex, INT Size, INT LODGroup, TArray<UTexture*>& AllTextures, UMaterialInstanceConstant* MIC)
{
	if(!Tex)
	{
		GWarn->Logf(NAME_Log, TEXT("ERROR: No Texture!"));
		return;
	}

	AllTextures.RemoveItem(Tex);

	UTexture2D* TempTex2D = Cast<UTexture2D>(Tex);
	if(!TempTex2D)
	{
		GWarn->Logf(NAME_Log, TEXT("ERROR: Texture %s not Texture2D."), *Tex->GetName());
		return;
	}

	// Check size
	if( TempTex2D->SizeX != Size || TempTex2D->SizeY != Size )
	{
		GWarn->Logf(NAME_Log, TEXT("ERROR: Texture %s wrong size = (%dx%d) not (%dx%d)."), *Tex->GetName(), TempTex2D->SizeX, TempTex2D->SizeY, Size, Size);
	}

	// Check texture is in correct texture group.
	if( TempTex2D->LODGroup != LODGroup )
	{
		TArray<FString> TextureGroupNames = FTextureLODSettings::GetTextureGroupNames();
		GWarn->Logf(NAME_Log, TEXT("ERROR: Texture %s in wrong LOD Group OR in wrong texture param slot OR duplicated when it should not be. Current LODGroup: %s  Should be in: %s  Used in this MIC: %s"), *Tex->GetName(), *TextureGroupNames(TempTex2D->LODGroup), *TextureGroupNames(LODGroup), *MIC->GetPathName() );
	}

	// Check texture format
	if(TempTex2D->Format != PF_DXT1)
	{
		GWarn->Logf(NAME_Log, TEXT("ERROR: Texture %s not DXT1."), *Tex->GetName());
	}
}

void CheckPartPresent(UUTCustomChar_Data* Data, BYTE InPart, FString& FamilyID, FString& PartID, FString& CharName)
{
	FString PartName = TEXT("");
	if(PartID != TEXT("") && PartID != TEXT("NONE"))
	{
		PartName = Data->FindPartObjName(FamilyID, InPart, PartID);
		if(PartName.Len() == 0)
		{
			GWarn->Logf(NAME_Log, TEXT("ERROR: Character '%s' using Part %d Called '%s' but doesn't exist."), *CharName, InPart, *PartID);
		}
	}
}

#define PART_POLY_COUNTS 0

INT UUTCheckCustomCharPartsCommandlet::Main(const FString& Params)
{
	UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());

	for(INT i=0; i<Data->Families.Num(); i++)
	{
		UClass* InfoClass = Data->Families(i);
		if(InfoClass)
		{
			UUTFamilyInfo* Info = CastChecked<UUTFamilyInfo>(InfoClass->GetDefaultObject());
			GWarn->Logf(NAME_Log, TEXT("Loading Family: %s"), *Info->FamilyID);
			UUTCharFamilyAssetStore* Store = Data->LoadFamilyAssets(Info->FamilyID, TRUE, FALSE);
			if(!Store)
			{
				GWarn->Logf(NAME_Log, TEXT("SKIPPING"));
				continue;
			}

			GWarn->Logf(NAME_Log, TEXT("DONE (%d objects)"), Store->FamilyAssets.Num());

			// Make set of all SkeletalMeshes in family asset packages.
			TArray<USkeletalMesh*> AllSkelMeshes;
			TArray<UTexture*> AllTextures;
			for(INT j=0; j<Store->FamilyAssets.Num(); j++)
			{
				USkeletalMesh* FamilyMesh = Cast<USkeletalMesh>(Store->FamilyAssets(j));
				if(FamilyMesh)
				{
					AllSkelMeshes.AddItem(FamilyMesh);
				}

				UTexture* FamilyTex = Cast<UTexture>(Store->FamilyAssets(j));
				if(FamilyTex)
				{
					AllTextures.AddItem(FamilyTex);
				}
			}

			// All meshes used by parts
			TArray<USkeletalMesh*> PartMeshes;

			// Iterate over part information.
			for(INT j=0; j<Data->Parts.Num(); j++)
			{
				FCustomCharPart& Part = Data->Parts(j);

				if((Data->Parts(j).FamilyID == Info->FamilyID) && (Data->Parts(j).ObjectName.Len() > 0))
				{
					// Shoulder pad special case - can result in 2 meshes
					if(Data->Parts(j).Part == PART_ShoPad)
					{
						// Left pad
						FString LPadName = UUTCustomChar_Data::GetShoulderObjName(Data->Parts(j).ObjectName, TRUE);
						USkeletalMesh* LSkelMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *LPadName);
						if(LSkelMesh)
						{
							PartMeshes.AddItem(LSkelMesh);

#if PART_POLY_COUNTS
							if(LSkelMesh->LODModels.Num() > 1)
							{
								GWarn->Logf(NAME_Log, TEXT("%s %d %d"), *LSkelMesh->GetName(), Data->Parts(j).Part, LSkelMesh->LODModels(1).GetTotalFaces());
							}
#endif
						}
						else
						{
							GWarn->Logf(NAME_Log, TEXT("ERROR: %s Not Found."), *LPadName);
						}

						// Right pad
						FString RPadName = UUTCustomChar_Data::GetShoulderObjName(Data->Parts(j).ObjectName, FALSE);
						USkeletalMesh* RSkelMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *RPadName);
						if(RSkelMesh)
						{
							PartMeshes.AddItem(RSkelMesh);

#if PART_POLY_COUNTS
							if(RSkelMesh->LODModels.Num() > 1)
							{
								GWarn->Logf(NAME_Log, TEXT("%s %d %d"), *RSkelMesh->GetName(), Data->Parts(j).Part, RSkelMesh->LODModels(1).GetTotalFaces());
							}
#endif
						}
						else
						{
							GWarn->Logf(NAME_Log, TEXT("ERROR: %s Not Found."), *RPadName);
						}
					}
					// Usual case
					else
					{
						USkeletalMesh* SkelMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *Data->Parts(j).ObjectName);
						if(SkelMesh)
						{
							PartMeshes.AddItem(SkelMesh);

							// Check arm sockets are present
							if(Part.Part == PART_Arms)
							{
								UBOOL bFoundWeaponPoint = FALSE;
								UBOOL bFoundDualWeaponPoint = FALSE;

								for(INT s=0; s<SkelMesh->Sockets.Num(); s++)
								{
									if(SkelMesh->Sockets(s))
									{
										if(SkelMesh->Sockets(s)->SocketName == FName(TEXT("DualWeaponPoint")))
										{
											bFoundDualWeaponPoint = TRUE;
										}

										if(SkelMesh->Sockets(s)->SocketName == FName(TEXT("WeaponPoint")))
										{
											bFoundWeaponPoint = TRUE;
										}
									}
								}

								if(!bFoundWeaponPoint)
								{
									GWarn->Logf(NAME_Log, TEXT("ERROR: 'WeaponPoint' Socket Not Found on %s."), *Data->Parts(j).ObjectName);
								}

								if(!bFoundDualWeaponPoint)
								{
									GWarn->Logf(NAME_Log, TEXT("ERROR: 'DualWeaponPoint' Socket Not Found on %s."), *Data->Parts(j).ObjectName);
								}
							}

							// Check boot sockets are present (check thighs not boots on krall)
							if((Part.FamilyID != TEXT("KRAM") && Part.Part == PART_Boots) || (Part.FamilyID == TEXT("KRAM") && Part.Part == PART_Thighs))
							{
								UBOOL bFoundLeftJet = FALSE;
								UBOOL bFoundRightJet = FALSE;

								for(INT s=0; s<SkelMesh->Sockets.Num(); s++)
								{
									if(SkelMesh->Sockets(s))
									{
										if(SkelMesh->Sockets(s)->SocketName == FName(TEXT("L_JB")))
										{
											bFoundLeftJet = TRUE;
										}

										if(SkelMesh->Sockets(s)->SocketName == FName(TEXT("R_JB")))
										{
											bFoundRightJet = TRUE;
										}
									}
								}

								if(!bFoundLeftJet)
								{
									GWarn->Logf(NAME_Log, TEXT("ERROR: 'L_JB' Socket Not Found on %s."), *Data->Parts(j).ObjectName);
								}

								if(!bFoundRightJet)
								{
									GWarn->Logf(NAME_Log, TEXT("ERROR: 'R_JB' Socket Not Found on %s."), *Data->Parts(j).ObjectName);
								}
							}

#if PART_POLY_COUNTS
							if(SkelMesh->LODModels.Num() > 1)
							{
								GWarn->Logf(NAME_Log, TEXT("%s %d %d"), *SkelMesh->GetName(), Data->Parts(j).Part, SkelMesh->LODModels(1).GetTotalFaces());
							}
#endif
						}
						else
						{
							GWarn->Logf(NAME_Log, TEXT("ERROR: %s Not Found."), *Data->Parts(j).ObjectName);
						}
					}
				}
			}

			// Iterate over each referenced mesh
			for(INT j=0; j<PartMeshes.Num(); j++)
			{
				USkeletalMesh* SkelMesh = PartMeshes(j);

				AllSkelMeshes.RemoveItem(SkelMesh);

				if(SkelMesh->LODModels.Num() == 1)
				{
					GWarn->Logf(NAME_Log, TEXT("WARNING: %s Has No LODs."), *SkelMesh->GetName());
				}

				// Materials
				for(INT MatIndex=0; MatIndex<SkelMesh->Materials.Num(); MatIndex++)
				{
					UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(SkelMesh->Materials(MatIndex));
					if(MIC)
					{
						UTexture* TempTex = NULL;
						UTexture* TempRed = NULL;
						UTexture* TempBlue = NULL;

						// diffuse
						TempTex = NULL;
						MIC->GetTextureParameterValue(FName(TEXT("Char_Diffuse")), TempTex);
						CheckTex(TempTex, 2048, TEXTUREGROUP_Character, AllTextures, MIC);

						TempRed = FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TEXT("VRed"), TEXT("SK1") );
						CheckTex(TempRed, 2048, TEXTUREGROUP_Character, AllTextures, MIC);
						TempBlue = FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TEXT("VBlue"), TEXT("SK1") );
						CheckTex(TempBlue, 2048, TEXTUREGROUP_Character, AllTextures, MIC);

						// normal
						TempTex = NULL;
						MIC->GetTextureParameterValue(FName(TEXT("Char_Normal")), TempTex);
						CheckTex(TempTex, 2048, TEXTUREGROUP_CharacterNormalMap, AllTextures, MIC);

						// spec colour
						TempTex = NULL;
						MIC->GetTextureParameterValue(FName(TEXT("Char_Specular")), TempTex);
						CheckTex(TempTex, 2048, TEXTUREGROUP_CharacterSpecular, AllTextures, MIC);

						TempRed = FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TEXT("VRed"), TEXT("SK1") );
						CheckTex(TempRed, 2048, TEXTUREGROUP_CharacterSpecular, AllTextures, MIC);
						TempBlue = FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TEXT("VBlue"), TEXT("SK1") );
						CheckTex(TempBlue, 2048, TEXTUREGROUP_CharacterSpecular, AllTextures, MIC);

						// spec power
						TempTex = NULL;
						MIC->GetTextureParameterValue(FName(TEXT("Char_SpecPower")), TempTex);
						CheckTex(TempTex, 512, TEXTUREGROUP_Character, AllTextures, MIC);

						// emissive
						TempTex = NULL;
						MIC->GetTextureParameterValue(FName(TEXT("Char_Emissive")), TempTex);
						CheckTex(TempTex, 2048, TEXTUREGROUP_Character, AllTextures, MIC);
					}
					else
					{
						GWarn->Logf(NAME_Log, TEXT("ERROR: %s - No MIC (%d)."), *SkelMesh->GetName(), MatIndex);
					}
				}

				// LODs
				FStaticLODModel& BaseLODModel = SkelMesh->LODModels(0);
				for(INT LODIndex = 0; LODIndex<SkelMesh->LODModels.Num(); LODIndex++)
				{
					FStaticLODModel& LODModel = SkelMesh->LODModels(LODIndex);
					// Check section count
					if(LODModel.Sections.Num() == BaseLODModel.Sections.Num())
					{
						// Check section order
						for(INT SectionIndex = 0; SectionIndex<LODModel.Sections.Num(); SectionIndex++)
						{
							if(LODModel.Sections(SectionIndex).MaterialIndex != BaseLODModel.Sections(SectionIndex).MaterialIndex)
							{
								GWarn->Logf(NAME_Log, TEXT("ERROR: %s (LOD %d) sections in incorrect order (%d not %d)."), 
									*SkelMesh->GetName(), LODIndex, LODModel.Sections(SectionIndex).MaterialIndex, BaseLODModel.Sections(SectionIndex).MaterialIndex);
							}
						}
					}
					else
					{
						GWarn->Logf(NAME_Log, TEXT("ERROR: %s (LOD %d) has %d sections - should have %d."), *SkelMesh->GetName(), LODIndex, LODModel.Sections.Num(), BaseLODModel.Sections.Num());
					}
				}
			}

#if 0
			for(INT i=0; i<AllSkelMeshes.Num(); i++)
			{
				GWarn->Logf(NAME_Log, TEXT("WARNING: SkeletalMesh %s Is Unused."), *AllSkelMeshes(i)->GetName());
			}

			for(INT i=0; i<AllTextures.Num(); i++)
			{
				GWarn->Logf(NAME_Log, TEXT("WARNING: Texture %s Is Unused."), *AllTextures(i)->GetName());
			}
#endif
		}
	}

	// Check char does not reference parts that don't exist.
	for(INT i=0; i<Data->Characters.Num(); i++)	
	{
		FCharacterInfo& Char = Data->Characters(i);
		CheckPartPresent(Data, PART_Head,		Char.CharData.FamilyID, Char.CharData.HeadID,		Char.CharName);
		CheckPartPresent(Data, PART_Helmet,		Char.CharData.FamilyID, Char.CharData.HelmetID,		Char.CharName);
		CheckPartPresent(Data, PART_Facemask,	Char.CharData.FamilyID, Char.CharData.FacemaskID,	Char.CharName);
		CheckPartPresent(Data, PART_Goggles,	Char.CharData.FamilyID, Char.CharData.GogglesID,	Char.CharName);
		CheckPartPresent(Data, PART_Torso,		Char.CharData.FamilyID, Char.CharData.TorsoID,		Char.CharName);
		CheckPartPresent(Data, PART_ShoPad,		Char.CharData.FamilyID, Char.CharData.ShoPadID,		Char.CharName);
		CheckPartPresent(Data, PART_Arms,		Char.CharData.FamilyID, Char.CharData.ArmsID,		Char.CharName);
		CheckPartPresent(Data, PART_Thighs,		Char.CharData.FamilyID, Char.CharData.ThighsID,		Char.CharName);
		CheckPartPresent(Data, PART_Boots,		Char.CharData.FamilyID, Char.CharData.BootsID,		Char.CharName);
	}

	return 0;
}


