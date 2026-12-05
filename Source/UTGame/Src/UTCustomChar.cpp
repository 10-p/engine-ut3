/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "UTGame.h"
#include "UnSkeletalMeshMerge.h"
#include "EngineMaterialClasses.h"
#include "EngineAnimClasses.h"
#include "UnNet.h"
#include "FConfigCacheIni.h"

IMPLEMENT_CLASS(AUTCustomChar_Preview);
IMPLEMENT_CLASS(UUTCustomChar_Data);
IMPLEMENT_CLASS(UUTCharFamilyAssetStore);
IMPLEMENT_CLASS(UUTFamilyInfo);

static UBOOL HelmetAllowsFaceParts(const TArray<FCustomCharPart>& Parts, const FString& InFamilyID, const FString& InHelmetID, UBOOL& bOutNoFacemask, UBOOL& bOutNoGoggles, UBOOL& bOutNeckStump)
{
	bOutNoGoggles = FALSE;
	bOutNoFacemask = FALSE;

	for(INT i=0; i<Parts.Num(); i++)
	{
		const FCustomCharPart& PartInfo = Parts(i);
		if( PartInfo.FamilyID == InFamilyID &&
			PartInfo.Part == PART_Helmet &&
			PartInfo.PartID == InHelmetID && 
			PartInfo.ObjectName.Len() > 0 )
		{			
			bOutNoGoggles = PartInfo.bNoGoggles;
			bOutNoFacemask = PartInfo.bNoFacemask;
			bOutNeckStump = PartInfo.bUseNeckStumpForHead;
			return TRUE;
		}
	}

	return FALSE;
}

static FString GetPartIDFromData(const FCustomCharData& InCharData, BYTE InPart)
{
	switch(InPart)
	{
	case(PART_Head): return InCharData.HeadID;
	case(PART_Helmet): return InCharData.HelmetID;
	case(PART_Facemask): return InCharData.FacemaskID;
	case(PART_Goggles): return InCharData.GogglesID;
	case(PART_Torso): return InCharData.TorsoID;
	case(PART_ShoPad): return InCharData.ShoPadID;
	case(PART_Arms): return InCharData.ArmsID;
	case(PART_Thighs): return InCharData.ThighsID;
	case(PART_Boots): return InCharData.BootsID;
	}
	return FString(TEXT(""));
}

/** Util for getting which skin colour head uses ("SK1", "SK2" or "SK3") */
static FString GetHeadSkinString(USkeletalMesh* HeadMesh)
{
	FString OutString(TEXT("SK1"));

	if(HeadMesh)
	{
		UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>( HeadMesh->Materials(0) );
		if(MIC)
		{
			UTexture* TempTex = NULL;
			MIC->GetTextureParameterValue(FName(TEXT("Char_Diffuse")), TempTex);
			if(TempTex)
			{
				FString DiffuseName = TempTex->GetName();
				if(DiffuseName.InStr(TEXT("_SK1")) != INDEX_NONE)
				{
					OutString = TEXT("SK1");
				}
				else if(DiffuseName.InStr(TEXT("_SK2")) != INDEX_NONE)
				{
					OutString = TEXT("SK2");
				}
				else if(DiffuseName.InStr(TEXT("_SK3")) != INDEX_NONE)
				{
					OutString = TEXT("SK3");
				}
			}
			else
			{
				debugf(TEXT("GetHeadSkinString: Char_Diffuse not found in MIC '%s'."), *MIC->GetPathName());
			}
		}
		else
		{
			debugf(TEXT("GetHeadSkinString: No MIC on head mesh '%s'."), *HeadMesh->GetPathName());
		}
	}

	return OutString;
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
	FString PostSubstring = InString.Mid(SubstringPos + Substring.Len());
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

//////////////////////////////////////////////////////////////////////////
// AUTCustomChar_Preview
//////////////////////////////////////////////////////////////////////////

/** 
 *	Utility for getting the component for a particular part of the preview character. 
 *	Passing in PART_ShoPad is invalid, as there are two components for that.
 */
USkeletalMeshComponent* AUTCustomChar_Preview::GetPartComponent(BYTE Part)
{
	if(Part == PART_Head)
	{
		return HeadComp;
	}
	else if(Part == PART_Helmet)
	{
		return HelmetComp;
	}
	else if(Part == PART_Facemask)
	{
		return FacemaskComp;
	}
	else if(Part == PART_Goggles)
	{
		return GogglesComp;
	}
	else if(Part == PART_Torso)
	{
		return TorsoComp;
	}
	else if(Part == PART_Arms)
	{
		return ArmsComp;
	}
	else if(Part == PART_Thighs)
	{
		return ThighsComp;
	}
	else if(Part == PART_Boots)
	{
		return BootsComp;
	}
	else
	{
		appErrorf(TEXT("Invalid Part"));
		return NULL;
	}
}

void AUTCustomChar_Preview::PostEditChange(UProperty* PropertyThatChanged)
{
	Super::PostEditChange(PropertyThatChanged);

	{
		FComponentReattachContext ReattachContext(AnimComp);
		AnimComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(HeadComp);
		HeadComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(HelmetComp);
		HelmetComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(FacemaskComp);
		FacemaskComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(GogglesComp);
		GogglesComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(TorsoComp);
		TorsoComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(LShoPadComp);
		LShoPadComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(RShoPadComp);
		RShoPadComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(ArmsComp);
		ArmsComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(ThighsComp);
		ThighsComp->LightingChannels = CharLightingChannels;
	}

	{
		FComponentReattachContext ReattachContext(BootsComp);
		BootsComp->LightingChannels = CharLightingChannels;
	}
}

/** Create a new MIC and assign to slot 0, using the correct skin-coloured diffuse texture. */
void AddSkinColourMIC(USkeletalMeshComponent* PartComp, const FString& InSkinString)
{
	// Must have a SkelMeshComp with a mesh
	if(!PartComp || !PartComp->SkeletalMesh)
	{
		debugf(TEXT("AddSkinColourMIC : No SkeletalMeshComponent or missing SkeletalMesh."));
		return;
	}

	// Iterate over each material - creating an MIC and replacing the diffuse and specular with skin-tone variant
	for(INT i=0; i<PartComp->SkeletalMesh->Materials.Num(); i++)
	{
		UMaterialInstanceConstant* CurrentMIC = Cast<UMaterialInstanceConstant>( PartComp->SkeletalMesh->Materials(i) );
		if(CurrentMIC)
		{
			UTexture* DiffuseTex = NULL;
			CurrentMIC->GetTextureParameterValue(FName(TEXT("Char_Diffuse")), DiffuseTex);

			UTexture* SpecTex = NULL;
			CurrentMIC->GetTextureParameterValue(FName(TEXT("Char_Specular")), SpecTex);

			if(DiffuseTex && SpecTex)
			{
				// Create a new MIC child of that material.
				UMaterialInstanceConstant* NewMIC = ConstructObject<UMaterialInstanceConstant>(UMaterialInstanceConstant::StaticClass(), PartComp);
				NewMIC->SetParent(CurrentMIC);

				UTexture2D* NewDiffuse = FindTeamSkinVariant( Cast<UTexture2D>(DiffuseTex), TEXT("V01"), InSkinString);
				NewMIC->SetTextureParameterValue(FName(TEXT("Char_Diffuse")), NewDiffuse);

				UTexture2D* NewSpec = FindTeamSkinVariant( Cast<UTexture2D>(SpecTex), TEXT("V01"), InSkinString);
				NewMIC->SetTextureParameterValue(FName(TEXT("Char_Specular")), NewSpec);

				PartComp->SetMaterial(i, NewMIC);
			}
			else
			{
				debugf(TEXT("AddSkinColourMIC : '%s' - cannot find Char_Diffuse or Char_Specular."), *CurrentMIC->GetPathName());
			}
		}
		else
		{
			debugf(TEXT("AddSkinColourMIC : '%s' Material %d - no MIC!"), *PartComp->SkeletalMesh->GetPathName(), i);
		}
	}
}


/** Set a particular part of the preview character, based on its short ID. */
void AUTCustomChar_Preview::SetPart(BYTE InPart, const FString& InPartID)
{
	// Find the object name for the part we want.
	UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());

	// Find the skin colour by looking at the head.
	USkeletalMesh* HeadMesh = Data->FindPartSkelMesh(Character.CharData.FamilyID, PART_Head, Character.CharData.HeadID, TRUE, FALSE, Character.CharData.BasedOnCharID);
	FString SkinString = GetHeadSkinString(HeadMesh);

	UBOOL bNoFacemask = FALSE;
	UBOOL bNoGoggles = FALSE;
	UBOOL bNeckStump = FALSE;
	UBOOL bHasHelmet = HelmetAllowsFaceParts(Data->Parts, Character.CharData.FamilyID, Character.CharData.HelmetID, bNoFacemask, bNoGoggles, bNeckStump );

	// Have to do some special work for shoulder pads - two skeletal meshes.
	if(InPart == PART_ShoPad)
	{
		check(LShoPadComp);
		check(RShoPadComp);

		// Left Shoulder
		USkeletalMesh* LeftSkelMesh = Data->FindPartSkelMesh(Character.CharData.FamilyID, PART_ShoPad, InPartID, TRUE, bHasHelmet, Character.CharData.BasedOnCharID);
		if(LeftSkelMesh)
		{
			LShoPadComp->SetSkeletalMesh(LeftSkelMesh, TRUE);
			AddSkinColourMIC(LShoPadComp, SkinString);
		}
		LShoPadComp->SetHiddenGame(!Character.CharData.bHasLeftShoPad);

		// Right Shoulder
		USkeletalMesh* RightSkelMesh = Data->FindPartSkelMesh(Character.CharData.FamilyID, PART_ShoPad, InPartID, FALSE, bHasHelmet, Character.CharData.BasedOnCharID);
		if(RightSkelMesh)
		{
			RShoPadComp->SetSkeletalMesh(RightSkelMesh, TRUE);
			AddSkinColourMIC(RShoPadComp, SkinString);
		}
		RShoPadComp->SetHiddenGame(!Character.CharData.bHasRightShoPad);
	}
	else
	{
		USkeletalMeshComponent* Comp = GetPartComponent(InPart);
		check(Comp);

		USkeletalMesh* SkelMesh = Data->FindPartSkelMesh(Character.CharData.FamilyID, InPart, InPartID, FALSE, bHasHelmet, Character.CharData.BasedOnCharID);

		// Special case - look for neck stump mesh if desired
		if(InPart == PART_Head && bNeckStump)
		{
			// Find the UTFamilyInfo object 
			UUTFamilyInfo* FamilyInfo = NULL;
			UClass* FamilyInfoClass = Data->FindFamilyInfo(Character.CharData.FamilyID);
			if(FamilyInfoClass && FamilyInfoClass->IsChildOf(UUTFamilyInfo::StaticClass()))
			{
				FamilyInfo = CastChecked<UUTFamilyInfo>(FamilyInfoClass->GetDefaultObject());
			}

			if(FamilyInfo)
			{
				USkeletalMesh* NeckStumpMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *FamilyInfo->NeckStumpName);
				if(NeckStumpMesh)
				{
					SkelMesh = NeckStumpMesh;
				}
			}
		}

		if(SkelMesh)
		{
			// Get the component for that part, and assign the new skel mesh.
			Comp->SetSkeletalMesh(SkelMesh, TRUE);
			AddSkinColourMIC(Comp, SkinString);
			Comp->SetHiddenGame(FALSE);
		}
		else
		{
			Comp->SetHiddenGame(TRUE);
		}
	}

	// Save the string of this part into the slot in the character info, so its up to date.
	if(InPart == PART_Head)
	{
		Character.CharData.HeadID = InPartID;
	}
	else if(InPart == PART_Helmet)
	{
		Character.CharData.HelmetID = InPartID;
	}
	else if(InPart == PART_Facemask)
	{
		Character.CharData.FacemaskID = InPartID;
	}
	else if(InPart == PART_Goggles)
	{
		Character.CharData.GogglesID = InPartID;
	}
	else if(InPart == PART_Torso)
	{
		Character.CharData.TorsoID = InPartID;
	}
	else if(InPart == PART_ShoPad)
	{
		Character.CharData.ShoPadID = InPartID;
	}
	else if(InPart == PART_Arms)
	{
		Character.CharData.ArmsID = InPartID;
	}
	else if(InPart == PART_Thighs)
	{
		Character.CharData.ThighsID = InPartID;
	}
	else if(InPart == PART_Boots)
	{
		Character.CharData.BootsID = InPartID;
	}


	// Handle helmet possibly blocking display of goggles and/or facemask
	if(InPart == PART_Facemask || InPart == PART_Goggles)
	{
		if(bNoFacemask)
		{
			FacemaskComp->SetHiddenGame(TRUE);
		}

		if(bNoGoggles)
		{
			GogglesComp->SetHiddenGame(TRUE);
		}
	}
	// When helmet itself changes - just re-set the facemask and goggle parts, so they re-check the helmet and possbily get hidden.
	else if(InPart == PART_Helmet)
	{
		SetPart(PART_Facemask, Character.CharData.FacemaskID);
		SetPart(PART_Goggles, Character.CharData.GogglesID);
		SetPart(PART_Head, Character.CharData.HeadID);
	}
}

/** Set the entire preview character to a specified profile. */
void AUTCustomChar_Preview::SetCharacter(const FString& InFaction, const FString& InCharID)
{
	// Find the object name for the part we want.
	UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());
	FCharacterInfo NewCharacter = Data->FindCharacter(InFaction, InCharID);

	// If we found a profile, apply it to this preview actor.
	if(NewCharacter.CharName != FString(TEXT("")))
	{
		Character.Faction = NewCharacter.Faction;

		FCustomCharData& NewData = NewCharacter.CharData;
		Character.CharData.BasedOnCharID = NewCharacter.CharID;
		SetCharacterData(NewData);
	}
	else
	{
		debugf(TEXT("No Character '%s' in Faction '%s' found"), *InCharID, *InFaction);
	}
}

/** Sets the preview character's data to the specified char data struct. */
void AUTCustomChar_Preview::SetCharacterData(FCustomCharData InCharData)
{
	Character.CharData.FamilyID = InCharData.FamilyID;

	// Find the object name for the part we want.
	UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());
	UClass* FamilyInfoClass = Data->FindFamilyInfo(Character.CharData.FamilyID);
	if(FamilyInfoClass && FamilyInfoClass->IsChildOf(UUTFamilyInfo::StaticClass()))
	{
		UUTFamilyInfo* FamilyInfo = CastChecked<UUTFamilyInfo>(FamilyInfoClass->GetDefaultObject());
		check(FamilyInfo->MasterSkeleton);
		check(AnimComp);
		AnimComp->AnimSets = FamilyInfo->AnimSets;
		AnimComp->SetSkeletalMesh(FamilyInfo->MasterSkeleton);
		// Set physics to be correct
		AnimComp->SetPhysicsAsset(FamilyInfo->PhysAsset, TRUE);
		// Let the flappy bones be free.
		if(AnimComp->PhysicsAssetInstance)
		{
			AnimComp->PhysicsAssetInstance->SetFullAnimWeightBonesFixed(FALSE, AnimComp);
		}

		// Set correct idle animation.
		UAnimNodeSequence* SeqNode = Cast<UAnimNodeSequence>(AnimComp->Animations);
		if(SeqNode)
		{
			SeqNode->SetAnim(FamilyInfo->CharEditorIdleAnimName);
		}
	}

	// Set each part based on the new profile
	SetPart(PART_Head, InCharData.HeadID);
	SetPart(PART_Helmet, InCharData.HelmetID);
	SetPart(PART_Facemask, InCharData.FacemaskID);
	SetPart(PART_Goggles, InCharData.GogglesID);

	SetPart(PART_Torso, InCharData.TorsoID);

	Character.CharData.bHasLeftShoPad = InCharData.bHasLeftShoPad;
	Character.CharData.bHasRightShoPad = InCharData.bHasRightShoPad;
	SetPart(PART_ShoPad, InCharData.ShoPadID);

	SetPart(PART_Arms, InCharData.ArmsID);
	SetPart(PART_Thighs, InCharData.ThighsID);
	SetPart(PART_Boots, InCharData.BootsID);
}



/** Notification when the character data has changed so the preview actor can update the data in-game. */
void AUTCustomChar_Preview::NotifyCharacterDataChanged()
{
	//@todo: This is probably not the best way to do this, reset all the parts for now.
	SetPart(PART_Head, Character.CharData.HeadID);
	SetPart(PART_Helmet, Character.CharData.HelmetID);
	SetPart(PART_Facemask, Character.CharData.FacemaskID);
	SetPart(PART_Goggles, Character.CharData.GogglesID);
	SetPart(PART_Torso, Character.CharData.TorsoID);
	SetPart(PART_ShoPad, Character.CharData.ShoPadID);
	SetPart(PART_Arms, Character.CharData.ArmsID);
	SetPart(PART_Thighs, Character.CharData.ThighsID);
	SetPart(PART_Boots, Character.CharData.BootsID);
}

//////////////////////////////////////////////////////////////////////////
// UUTCustomChar_Data
//////////////////////////////////////////////////////////////////////////


/** Util for taking 'generic' shoulder pad name and making it left or right. */
FString UUTCustomChar_Data::GetShoulderObjName(const FString& ShoPadName, UBOOL bLefShoulder)
{
	INT SidePos = ShoPadName.InStr(TEXT("XShoPad"));
	if(SidePos == INDEX_NONE)
	{
		debugf(TEXT("Not Valid Shoulder Name: %s"), *ShoPadName);
		return FString(TEXT(""));
	}

	FString OutName = ShoPadName;
	if(bLefShoulder)
	{
		OutName[SidePos] = TCHAR('L');
	}
	else
	{
		OutName[SidePos] = TCHAR('R');
	}
	return OutName;
}

/** Given a family, part and ID string, give the SkeletalMesh object name to use. */
FString UUTCustomChar_Data::FindPartObjName(const FString& InFamilyID, BYTE InPart, const FString& InPartID)
{
	//debugf(TEXT("Checking %d Parts for %s"), Parts.Num(), *InPartID);

	// Linear search over parts in database, looking for one that matches
	for(INT i=0; i<Parts.Num(); i++)
	{
		FCustomCharPart& PartInfo = Parts(i);
		if( PartInfo.FamilyID == InFamilyID &&
			PartInfo.Part == InPart &&
			PartInfo.PartID == InPartID )
		{
			// Found a match - return its object name.
			return PartInfo.ObjectName;
		}
	}

	// No match - return empty string.
	return FString(TEXT(""));
}

/** */
USkeletalMesh* UUTCustomChar_Data::FindPartSkelMesh(const FString& InFamilyID, BYTE InPart, const FString& InPartId, UBOOL bLeftShoPad, UBOOL bUseHelmetHead, const FString& InBasedOnCharID)
{
	// No string in - no mesh out.
	if(InPartId == FString(TEXT("")) || InPartId == FString(TEXT("NONE")))
	{
		return NULL;
	}

	FString PartName = FindPartObjName(InFamilyID, InPart, InPartId);

	// If we didn't get a part obj name - it might be that we are missing the part package - so just fall back to the 'based on' char.
	if(PartName == FString(TEXT("")))
	{
		debugf(TEXT("Cannot find PartID '%s' - Falling back to BasedOnChar."), *InPartId);
		UClass* FamilyClass = FindFamilyInfo(InFamilyID);
		if(FamilyClass)
		{
			UUTFamilyInfo* FamilyInfo = CastChecked<UUTFamilyInfo>(FamilyClass->GetDefaultObject());
			FCharacterInfo BasedOnCharInfo = FindCharacter(FamilyInfo->Faction, InBasedOnCharID);
			if(BasedOnCharInfo.CharData.FamilyID == InFamilyID)
			{
				FString BaseOnCharPartID = GetPartIDFromData(BasedOnCharInfo.CharData, InPart);
				PartName = FindPartObjName(InFamilyID, InPart, BaseOnCharPartID);
			}
		}
	}

	if(PartName != FString(TEXT("")))
	{
		if(InPart == PART_ShoPad)
		{
			PartName = GetShoulderObjName(PartName, bLeftShoPad);
		}

		// First, look for 'helmet' version of head
		// If we don't find it we look for the regular version
		if(bUseHelmetHead && InPart == PART_Head)
		{
			FString HelmetHeadPartName = PartName + TEXT("_ForHelmet");
			USkeletalMesh* HelmetHeadSkelMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *HelmetHeadPartName);
			if(HelmetHeadSkelMesh)
			{
				return HelmetHeadSkelMesh;
			}
		}

		// Assume objects are loaded - try and find it now.
		USkeletalMesh* PartSkelMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *PartName);
		if(PartSkelMesh)
		{
			return PartSkelMesh;
		}
		else
		{
			debugf(TEXT("FindPartSkelMesh: Failed to find/load part: %s"), *PartName);
		}
	}
	else
	{
		debugf(TEXT("FindPartSkelMesh: Failed to find Family:%s Part:%d PartID:%s"), *InFamilyID, InPart, *InPartId);
	}

	return NULL;
}

/** Given a faction and character name, find the profile that defines all its parts. */
FCharacterInfo UUTCustomChar_Data::FindCharacter(const FString& InFaction, const FString& InCharID)
{
	//debugf(TEXT("Checking %d Profiles for %s"), Profiles.Num(), *InCharName);

	for(INT i=0; i<Characters.Num(); i++)
	{
		FCharacterInfo& TestChar = Characters(i);
		if( TestChar.Faction == InFaction &&
			TestChar.CharID == InCharID )
		{
			return TestChar;
		}
	}

	// No match - return empty profile.
	FCharacterInfo EmptyChar;
	appMemzero(&EmptyChar, sizeof(FCharacterInfo));
	return EmptyChar;
}

/** Find the info class for a particular family */
UClass* UUTCustomChar_Data::FindFamilyInfo(const FString& InFamilyID)
{
	// Families of mods are named in the ini (ModFamilies): they join the list on the first lookup.
	if( !bAddedModFamilies && GBackgroundFileHook )
	{
		// Where files arrive while the game runs (a page), a mod family joins once its class is loaded, which
		// LoadFamilyAssets does with the family's packages: loading them all here would wait for their downloads.
		UBOOL bAllJoined = TRUE;
		for(INT i=0; i<ModFamilies.Num(); i++)
		{
			UClass* ModFamily = FindObject<UClass>(NULL, *ModFamilies(i));
			UPackage* ModPackage = ModFamily ? ModFamily->GetOutermost() : NULL;
			if( ModFamily && ModPackage && ModPackage->IsFullyLoaded() && ModFamily->IsChildOf(UUTFamilyInfo::StaticClass()) )
			{
				Families.AddUniqueItem(ModFamily);
			}
			else
			{
				bAllJoined = FALSE;
			}
		}
		bAddedModFamilies = bAllJoined;
	}
	else if( !bAddedModFamilies )
	{
		bAddedModFamilies = TRUE;
		for(INT i=0; i<ModFamilies.Num(); i++)
		{
			UClass* ModFamily = StaticLoadClass(UUTFamilyInfo::StaticClass(), NULL, *ModFamilies(i), NULL, LOAD_NoWarn, NULL);
			if(ModFamily)
			{
				Families.AddUniqueItem(ModFamily);
			}
			else
			{
				debugf(NAME_Warning, TEXT("Mod family %s could not be loaded"), *ModFamilies(i));
			}
		}
	}

	for(INT i=0; i<Families.Num(); i++)
	{
		UClass* InfoClass = Families(i);
		if(InfoClass)
		{
			UUTFamilyInfo* Info = CastChecked<UUTFamilyInfo>(InfoClass->GetDefaultObject());
			if(Info->FamilyID == InFamilyID)
			{
				return Families(i);
			}
		}
	}

	return NULL;
}

/** Callback executed when each asset package has finished async loading. */
static void AsyncLoadFamilyAssetsCompletionCallback(UObject* Package, void* InAssetStore)
{
	UUTCharFamilyAssetStore* Store = (UUTCharFamilyAssetStore*)InAssetStore;

	debugf(TEXT("Family Asset Package Loaded: %s"), *Package->GetName());
	(Store->NumPendingPackages)--;

	if (!(Cast<UPackage>(Package)->PackageFlags & PKG_ServerSideOnly))
	{
		debugf(NAME_Error, TEXT("Character creation package '%s' doesn't have ServerSideOnly flag set. Set this using the 'SetPackageFlags' commandlet."), *Package->GetName());
	}

	// Add all objects within this package to the asset store, to stop them from being GC'd
	for( TObjectIterator<UObject> It; It; ++It )
	{
		UObject* Obj = *It;
		if (Obj->IsIn(Package))
		{
			Store->FamilyAssets.AddItem(Obj);
		}
	}

	// If we finished loading, print how long it took.
	if(GWorld && Store->NumPendingPackages == 0)
	{
		debugf(TEXT("CONSTRUCTIONING: LoadFamilyAsset (%s) Took: %3.2f secs"), *Store->FamilyID, appSeconds() - Store->StartLoadTime);
	}

#if WITH_UE3_NETWORKING
	// in a network game ping the other side by sending empty control channel bunches
	// so that if we're doing a blocking load we don't get disconnected due to connection timeout
	if (GWorld != NULL && GWorld->NetDriver != NULL)
	{
		if (GWorld->NetDriver->ServerConnection != NULL)
		{
			if (GWorld->NetDriver->ServerConnection->Channels[0] != NULL && !GWorld->NetDriver->ServerConnection->Channels[0]->Closing)
			{
				FOutBunch Bunch(GWorld->NetDriver->ServerConnection->Channels[0], FALSE);
				Bunch.bReliable = 0;
				if (!Bunch.IsError())
				{
					GWorld->NetDriver->ServerConnection->Channels[0]->SendBunch(&Bunch, FALSE);
					GWorld->NetDriver->ServerConnection->FlushNet();
				}
			}
		}
		else
		{
			for (INT i = 0; i < GWorld->NetDriver->ClientConnections.Num(); i++)
			{
				UNetConnection* Conn = GWorld->NetDriver->ClientConnections(i);
				if (Conn != NULL && Conn->Channels[0] != NULL && !Conn->Channels[0]->Closing && Conn->GetUChildConnection() == NULL)
				{
					FOutBunch Bunch(Conn->Channels[0], FALSE);
					Bunch.bReliable = 0;
					if (!Bunch.IsError())
					{
						Conn->Channels[0]->SendBunch(&Bunch, FALSE);
						Conn->FlushNet();
					}
				}
			}
		}
	}
#endif
}

/** Whether the world's game is making a match's first characters (UTGameReplicationInfo) and no local player plays this family. */
static UBOOL IsMakingFirstCharactersWithout( const FString& InFamilyID )
{
	AUTGameReplicationInfo* GRI = GWorld ? Cast<AUTGameReplicationInfo>(GWorld->GetWorldInfo()->GRI) : NULL;
	if( GRI == NULL || GRI->bProcessedInitialCharacters || GRI->CharStatus.Num() == 0 )
	{
		return FALSE;
	}
	for( INT PlayerIndex=0; GEngine && PlayerIndex<GEngine->GamePlayers.Num(); PlayerIndex++ )
	{
		ULocalPlayer* LocalPlayer = GEngine->GamePlayers(PlayerIndex);
		AUTPlayerReplicationInfo* PRI = (LocalPlayer && LocalPlayer->Actor) ? Cast<AUTPlayerReplicationInfo>(LocalPlayer->Actor->PlayerReplicationInfo) : NULL;
		if( PRI && PRI->CharacterData.FamilyID == InFamilyID )
		{
			return FALSE;
		}
	}
	return TRUE;
}

/** For each family ID of an installed mod, the family classes (ModFamilies) the mod's UTCustomChar.ini names with it. */
static TMap<FString, TArray<FString> > GModFamilyClassesByID;

/** Notes the family classes an installed mod's UTCustomChar.ini names, under the family IDs of its characters and parts. */
void UTNoteModFamilies( const FConfigFile& File )
{
	const FConfigSection* Section = File.Find( TEXT("UTGame.UTCustomChar_Data") );
	if( Section == NULL )
	{
		return;
	}
	TArray<FString> Classes;
	TArray<FString> FamilyIDs;
	for( FConfigSection::TConstIterator It(*Section); It; ++It )
	{
		FString Key = It.Key();
		if( Key.Len() && Key[0] == '-' )
		{
			continue;
		}
		while( Key.Len() && (Key[0] == '+' || Key[0] == '.' || Key[0] == '!') )
		{
			Key = Key.Mid(1);
		}
		const FString& Value = It.Value();
		if( Key == TEXT("ModFamilies") )
		{
			Classes.AddUniqueItem( Value );
		}
		else if( Key == TEXT("Parts") || Key == TEXT("Characters") )
		{
			const INT IDAt = Value.InStr( TEXT("FamilyID=\"") );
			const FString Rest = IDAt != INDEX_NONE ? Value.Mid( IDAt + 10 ) : FString();
			const INT IDEnd = Rest.InStr( TEXT("\"") );
			if( IDEnd > 0 )
			{
				FamilyIDs.AddUniqueItem( Rest.Left(IDEnd).ToUpper() );
			}
		}
	}
	for( INT IDIndex=0; IDIndex<FamilyIDs.Num(); IDIndex++ )
	{
		const TArray<FString>* Known = GModFamilyClassesByID.Find( FamilyIDs(IDIndex) );
		TArray<FString> Named = Known ? *Known : TArray<FString>();
		for( INT ClassIndex=0; ClassIndex<Classes.Num(); ClassIndex++ )
		{
			Named.AddUniqueItem( Classes(ClassIndex) );
		}
		GModFamilyClassesByID.Set( *FamilyIDs(IDIndex), Named );
	}
}

/** A package's imports that a load of it may read from another package: each object's path and that package's name. */
struct FPackageImportReads
{
	TArray<FString>	ObjectPaths;
	TArray<FString>	PackageNames;
};
/** The imports of the packages whose files were on the device, read from their linkers once. */
static TMap<FString, FPackageImportReads> GPackageImportReads;

/**
 * Whether loading a package reads only what is on the device: its file and, for each object it imports that is not in
 * memory (a load looks there first), the package that object is in, the same way. An import whose outer is an export
 * of the file (a seekfree file's forced exports) is read from the file itself. A file that is not here is asked for in
 * the background (a page). A package the async loader is still making, whose imports were not read before, is not
 * here until that load is done.
 */
static UBOOL IsPackageClosureHere( const FString& PackageName, TArray<FString>& Seen )
{
	if( Seen.ContainsItem(PackageName) )
	{
		return TRUE;
	}
	Seen.AddItem( PackageName );
	UPackage* Package = FindObject<UPackage>( NULL, *PackageName );
	if( Package && Package->IsFullyLoaded() )
	{
		return TRUE;
	}
	FString Filename;
	if( !GPackageFileCache->FindPackageFile( *PackageName, NULL, Filename ) )
	{
		return TRUE;
	}
	const INT State = appBackgroundFileState( Filename, 1000 );
	if( State != BGFILE_Local && State != BGFILE_Unknown )
	{
		return FALSE;
	}
	if( GPackageImportReads.Find(PackageName) == NULL )
	{
		// The file is here: its linker (made as the async loader makes one) names what a load of it imports
		if( Package == NULL )
		{
			// FindObject does not see a package the async loader is making, and making it here would replace it
			if( UObject::IsBeingAsyncLoaded( UPackage::StaticClass(), NULL, FName(*PackageName) ) )
			{
				return FALSE;
			}
			Package = UObject::CreatePackage( NULL, *PackageName );
		}
		ULinkerLoad* Linker = ULinkerLoad::CreateLinker( Package, *Filename, (GIsGame && !GIsEditor) ? (LOAD_SeekFree | LOAD_NoVerify) : LOAD_None );
		FPackageImportReads Reads;
		for( INT ImportIndex=0; ImportIndex<Linker->ImportMap.Num(); ImportIndex++ )
		{
			if( Linker->ImportMap(ImportIndex).ClassName == NAME_Package )
			{
				continue;
			}
			// The outermost import of this object is the package it is read from, unless an outer is an export
			INT OuterIndex = -ImportIndex - 1;
			FName FromPackage = NAME_None;
			while( IS_IMPORT_INDEX(OuterIndex) )
			{
				const FObjectImport& Outer = Linker->ImportMap( -OuterIndex - 1 );
				if( Outer.OuterIndex == ROOTPACKAGE_INDEX )
				{
					FromPackage = Outer.ObjectName;
					break;
				}
				OuterIndex = Outer.OuterIndex;
			}
			if( FromPackage != NAME_None )
			{
				Reads.ObjectPaths.AddItem( Linker->GetImportPathName(ImportIndex) );
				Reads.PackageNames.AddItem( FromPackage.ToString() );
			}
		}
		GPackageImportReads.Set( *PackageName, Reads );
	}
	const FPackageImportReads Reads = *GPackageImportReads.Find( PackageName );
	UBOOL bHere = TRUE;
	for( INT ReadIndex=0; ReadIndex<Reads.ObjectPaths.Num(); ReadIndex++ )
	{
		if( !Seen.ContainsItem(Reads.PackageNames(ReadIndex)) && UObject::StaticFindObject( UObject::StaticClass(), NULL, *Reads.ObjectPaths(ReadIndex) ) == NULL )
		{
			bHere = IsPackageClosureHere( Reads.PackageNames(ReadIndex), Seen ) && bHere;
		}
	}
	return bHere;
}

/** Whether loading these packages reads only what is on the device; what is not is asked for in the background. */
static UBOOL AreFamilyPackagesHere( const TArray<FString>& PackageNames )
{
	TArray<FString> Seen;
	UBOOL bHere = TRUE;
	for( INT PackageIndex=0; PackageIndex<PackageNames.Num(); PackageIndex++ )
	{
		bHere = IsPackageClosureHere( PackageNames(PackageIndex), Seen ) && bHere;
	}
	return bHere;
}

/** Starts the async loads of a family's packages into its store. */
static void StartFamilyLoads( UUTCharFamilyAssetStore* Store, const TArray<FString>& PackageNames )
{
	for( INT PackageIndex=0; PackageIndex<PackageNames.Num(); PackageIndex++ )
	{
		UObject::LoadPackageAsync( PackageNames(PackageIndex), AsyncLoadFamilyAssetsCompletionCallback, Store );
	}
}

/** The family loads that wait on a page until every file they read is on the device, and then start. */
class FFamilyLoadsWaitingForFiles : public FTickableObject
{
public:
	struct FWaitingLoad
	{
		UUTCharFamilyAssetStore*	Store;
		TArray<FString>				PackageNames;
	};
	TArray<FWaitingLoad> Loads;
	DOUBLE NextCheckTime;

	FFamilyLoadsWaitingForFiles() : NextCheckTime(0.0) {}

	void Add( UUTCharFamilyAssetStore* Store, const TArray<FString>& PackageNames )
	{
		Store->AddToRoot();
		const INT LoadIndex = Loads.AddZeroed();
		Loads(LoadIndex).Store = Store;
		Loads(LoadIndex).PackageNames = PackageNames;
	}

	virtual UBOOL IsTickable() const { return Loads.Num() > 0; }
	virtual UBOOL IsTickableWhenPaused() const { return TRUE; }
	virtual void Tick( FLOAT DeltaTime )
	{
		const DOUBLE Now = appSeconds();
		if( Now < NextCheckTime )
		{
			return;
		}
		NextCheckTime = Now + 0.25;
		for( INT LoadIndex=Loads.Num()-1; LoadIndex>=0; LoadIndex-- )
		{
			if( AreFamilyPackagesHere( Loads(LoadIndex).PackageNames ) )
			{
				const FWaitingLoad Load = Loads(LoadIndex);
				Loads.Remove( LoadIndex );
				Load.Store->RemoveFromRoot();
				debugf( TEXT("LoadFamilyAssets : the files of family '%s' are here; its packages load"), *Load.Store->FamilyID );
				StartFamilyLoads( Load.Store, Load.PackageNames );
			}
		}
	}
};
static FFamilyLoadsWaitingForFiles* GFamilyLoadsWaitingForFiles = NULL;

/** 
 *	This function initiates async loading of all the assets for a particular custom character family. 
 *	When UUTCharFamilyAssetStore.NumPendingPackages hits zero, all assets are in place and you can begin creating merged characters.
 *	@param bBlocking	If true, game will block until all assets are loaded.
 *	@param bArms		Load package containing arm mesh for this family
 */
UUTCharFamilyAssetStore* UUTCustomChar_Data::LoadFamilyAssets(const FString& InFamilyID, UBOOL bBlocking, UBOOL bArms)
{
	// Wait for garbage collection to finish purging objects before loading the next family; the previously loaded family may still be
	// consuming memory.  This wait ensures that only one character family is loaded at a time.
	UObject::IncrementalPurgeGarbage(FALSE);

	// First find all packages required by parts of this family
	TArray<FString> FamilyPackageNames;

	if(bArms)
	{
		if(InFamilyID == TEXT("") || InFamilyID == TEXT("NONE"))
		{
			FamilyPackageNames.AddUniqueItem(DefaultArmMeshPackageName);
			FamilyPackageNames.AddUniqueItem(DefaultArmSkinPackageName);
		}
		else
		{
			UClass* FamilyInfoClass = FindFamilyInfo(InFamilyID);
			if(FamilyInfoClass)
			{
				UUTFamilyInfo* FamilyInfo = CastChecked<UUTFamilyInfo>(FamilyInfoClass->GetDefaultObject());
				FamilyPackageNames.AddUniqueItem(FamilyInfo->ArmMeshPackageName);
				FamilyPackageNames.AddUniqueItem(FamilyInfo->ArmSkinPackageName);
			}
		}
	}
	else
	{
		for(INT i=0; i<Parts.Num(); i++)
		{
			FCustomCharPart& Part = Parts(i);
			if(Part.FamilyID == InFamilyID)
			{
				INT PackageDotPos = Part.ObjectName.InStr(TEXT("."));
				FString PackageName = Part.ObjectName.Left(PackageDotPos);
				if(PackageName.Len() > 0)
				{
					FamilyPackageNames.AddUniqueItem(PackageName);
				}
			}
		}

		// On a page a mod family's class loads with the family's packages (FindFamilyInfo takes it once it is loaded)
		const TArray<FString>* ModClasses = GBackgroundFileHook && FamilyPackageNames.Num() && FindFamilyInfo(InFamilyID) == NULL ? GModFamilyClassesByID.Find(InFamilyID.ToUpper()) : NULL;
		for( INT ClassIndex=0; ModClasses && ClassIndex<ModClasses->Num(); ClassIndex++ )
		{
			const INT ClassDotPos = (*ModClasses)(ClassIndex).InStr(TEXT("."));
			if( ClassDotPos > 0 )
			{
				FamilyPackageNames.AddUniqueItem( (*ModClasses)(ClassIndex).Left(ClassDotPos) );
			}
		}
	}

	// Check there are some packages to load.
	if(FamilyPackageNames.Num() == 0)
	{
		debugf(TEXT("LoadFamilyAssets : No packages found for Family: %s"), *InFamilyID);
		return NULL;
	}

	// The packages as they load: a part's package's seekfree companion where there is one.
	TArray<FString> LoadNames;
	for( INT PackageIndex=0; PackageIndex<FamilyPackageNames.Num(); PackageIndex++ )
	{
		FString Filename;
		const FString SFPackageName = FamilyPackageNames(PackageIndex) + STANDALONE_SEEKFREE_SUFFIX;
		LoadNames.AddItem( GPackageFileCache->FindPackageFile(*SFPackageName, NULL, Filename) ? SFPackageName : FamilyPackageNames(PackageIndex) );
		// A family whose package the game has no file of (a game with fewer characters than its script knows, the
		// UT3 demo's): its players have the default character, as for a family whose parts cannot be loaded.
		if( !GPackageFileCache->FindPackageFile(*LoadNames.Last(), NULL, Filename) )
		{
			debugf(TEXT("LoadFamilyAssets : the game has no package %s of family '%s'; its players have the default character"), *LoadNames.Last(), *InFamilyID);
			return NULL;
		}
	}

	// Where files arrive while the game runs (a page), a load never waits for a download: a family is loaded once
	// every file its packages read is on the device (their own and those of the packages they import), and what is
	// not here is asked for in the background, ahead of every texture's. While the game makes a match's first
	// characters, a family that is not here is not waited for: the game holds the match behind its "Precaching"
	// screen until they are made. Its players get the default character this match, as the script answers parts that
	// cannot be loaded, and the files serve the next match. A local player's family is waited for, body and arms
	// alike, and so is a family loaded anywhere else (the character menu's model): its loads start once its files are here.
	UBOOL bWaitsForFiles = FALSE;
	if( GBackgroundFileHook && !bBlocking && !AreFamilyPackagesHere(LoadNames) )
	{
		if( !bArms && IsMakingFirstCharactersWithout(InFamilyID) )
		{
			debugf(TEXT("LoadFamilyAssets : the packages of family '%s' are still arriving; its players have the default character this match"), *InFamilyID);
			return NULL;
		}
		bWaitsForFiles = TRUE;
	}

	// Create asset store object
	UUTCharFamilyAssetStore* NewStore = ConstructObject<UUTCharFamilyAssetStore>(UUTCharFamilyAssetStore::StaticClass());
	NewStore->FamilyID = InFamilyID;
	NewStore->NumPendingPackages = LoadNames.Num();
	NewStore->StartLoadTime = appSeconds();

	//
	debugf(TEXT("Begin Async loading packages for Family '%s':"), *InFamilyID);
	for(INT i=0; i<LoadNames.Num(); i++)
	{
		debugf(TEXT("- %s"), *(LoadNames(i)));
	}
	if( bWaitsForFiles )
	{
		debugf(TEXT("LoadFamilyAssets : family '%s' waits for its files"), *InFamilyID);
		if( GFamilyLoadsWaitingForFiles == NULL )
		{
			GFamilyLoadsWaitingForFiles = new FFamilyLoadsWaitingForFiles;
		}
		GFamilyLoadsWaitingForFiles->Add( NewStore, LoadNames );
	}
	else
	{
		StartFamilyLoads( NewStore, LoadNames );
	}

	// If desired, block now until package is loaded.
	if(bBlocking)
	{
		UObject::FlushAsyncLoading();
	}

	return NewStore;
}


/** Util for checking texture is correct, and marking it to stream in if so. */
static UTexture2D* ValidatePartTexture(UTexture* InTex, INT ExpectedSize, const FString& MICName)
{
	UTexture2D* TempTex2D = Cast<UTexture2D>(InTex);
	if(!TempTex2D)
	{
		return NULL;
	}

	// Check texture is in correct texture group.
	if( TempTex2D->LODGroup != TEXTUREGROUP_Character && 
		TempTex2D->LODGroup != TEXTUREGROUP_CharacterNormalMap && 
		TempTex2D->LODGroup != TEXTUREGROUP_CharacterSpecular )
	{
		debugf(TEXT("Part Texture: '%s' (MIC: '%s') in incorrect TEXTUREGROUP (%d)"), *TempTex2D->GetPathName(), *MICName, TempTex2D->LODGroup);
		return NULL;
	}

#if 0
	// Check size
	if(TempTex2D->SizeX != ExpectedSize || TempTex2D->SizeY != ExpectedSize)
	{
		debugf(TEXT("Part Texture: '%s' (MIC: '%s') incorrect size (%dx%d) not (%dx%d)"), *TempTex2D->GetPathName(), *MICName, TempTex2D->SizeX, TempTex2D->SizeY, ExpectedSize, ExpectedSize);
		return NULL;
	}
#endif

	// Load all the texture mips needed for compositing.
	TempTex2D->bForceMiplevelsToBeResident = TRUE;

	if(GStreamingManager)
	{
		// Ensure that the streaming manager polls all textures while waiting for character textures to stream in.
		GStreamingManager->SetNumIterationsForNextFrame(10);

		// Ignore world texture streaming until the character textures needed have been loaded.
		GStreamingManager->SetDisregardWorldResourcesForFrames(1000000);
	}

	return TempTex2D;
}

/** 
 *	Utility for finding all UTexture2Ds used by a particular mesh and setting them in the supplied 'regions'. 
 *	Returns parent MaterialInterface used for this part.
 */
static void AddPartTextures( USkeletalMesh* PartMesh, 
							  FSourceTexture2DRegion& Diffuse, 
							  FSourceTexture2DRegion& Normal, 
							  FSourceTexture2DRegion& Specular, 
							  FSourceTexture2DRegion& SpecPower, 
							  FSourceTexture2DRegion& EmMask,
							  const FString& TeamString,
							  const FString& SkinString,
							  INT SectionIndex )
{
	// Check we have a mesh
	if(!PartMesh)
	{
		return;
	}

	// Check it has a material applied
	if(PartMesh->Materials.Num() == 0)
	{
		debugf(TEXT("Part '%s' has no Material set."), *PartMesh->GetPathName());
		return;
	}

	// Check it has just one material (section)
	if(SectionIndex >= PartMesh->Materials.Num())
	{
		debugf(TEXT("Part '%s' does not contain section %d."), *PartMesh->GetPathName(), SectionIndex);
		SectionIndex = 0;
	}

	// Check it is a MaterialInstanceConstant
	UMaterialInstanceConstant* PartMIC = Cast<UMaterialInstanceConstant>(PartMesh->Materials(SectionIndex));
	if(!PartMIC)
	{
		debugf(TEXT("Part '%s' not using MIC."), *PartMesh->GetPathName());
		return;
	}

	// Read the parameters from the MIC for each type of texture.
	UBOOL bTexOK = TRUE;
	FString MICName = PartMIC->GetPathName();

	UTexture* TempTex = NULL;
	bTexOK &= !PartMIC->GetTextureParameterValue(FName(TEXT("Char_Diffuse")), TempTex);
	Diffuse.Texture2D = ValidatePartTexture( FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TeamString, SkinString ), 2048, MICName );

	TempTex = NULL;
	bTexOK &= !PartMIC->GetTextureParameterValue(FName(TEXT("Char_Normal")), TempTex);
	Normal.Texture2D = ValidatePartTexture(TempTex, 2048, MICName);

	TempTex = NULL;
	bTexOK &= !PartMIC->GetTextureParameterValue(FName(TEXT("Char_Specular")), TempTex);
	Specular.Texture2D = ValidatePartTexture( FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TeamString, SkinString ), 2048, MICName );

	TempTex = NULL;
	bTexOK &= !PartMIC->GetTextureParameterValue(FName(TEXT("Char_SpecPower")), TempTex);
	SpecPower.Texture2D = ValidatePartTexture(TempTex, 512, MICName);

	TempTex = NULL;
	bTexOK &= !PartMIC->GetTextureParameterValue(FName(TEXT("Char_Emissive")), TempTex);
	EmMask.Texture2D = ValidatePartTexture(TempTex, 2048, MICName);

	// Output warning if any parameters were missing.
	if(!bTexOK)
	{
		//debugf(TEXT("Problems finding all required TextureParameters from '%s'"), *PartMIC->GetPathName());
	}
}

/** Necris have a specific texture for 'pipes' that can be used by any parts. Here is where we set that up to be copied. */
static void AddNecrisPipeRegion(UUTCustomChar_Data* Data, UBOOL bFemale,
								FSourceTexture2DRegion& Diffuse, 
								FSourceTexture2DRegion& Normal, 
								FSourceTexture2DRegion& Specular, 
								FSourceTexture2DRegion& SpecPower, 
								FSourceTexture2DRegion& EmMask,
								const FString& TeamString,
								const FString& SkinString)
{
	UTexture* TempTex = NULL;

	FString PipeName(TEXT("PIPES"));

	TempTex = FindObject<UTexture2D>(ANY_PACKAGE, bFemale ? *Data->NecrisFemalePipeTextures[0] : *Data->NecrisMalePipeTextures[0]);
	if(!TempTex) debugf(TEXT("Pipe Diffuse Texture '%s' Not Found."), bFemale ? *Data->NecrisFemalePipeTextures[0] : *Data->NecrisMalePipeTextures[0]);
	Diffuse.Texture2D = ValidatePartTexture( FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TeamString, SkinString ), 2048, PipeName);

	TempTex = FindObject<UTexture2D>(ANY_PACKAGE, bFemale ? *Data->NecrisFemalePipeTextures[1] : *Data->NecrisMalePipeTextures[1]);
	if(!TempTex) debugf(TEXT("Pipe Normal Texture '%s' Not Found."), bFemale ? *Data->NecrisFemalePipeTextures[1] : *Data->NecrisMalePipeTextures[1]);
	Normal.Texture2D = ValidatePartTexture(TempTex, 2048, PipeName);

	TempTex = FindObject<UTexture2D>(ANY_PACKAGE, bFemale ? *Data->NecrisFemalePipeTextures[2] : *Data->NecrisMalePipeTextures[2]);
	if(!TempTex) debugf(TEXT("Pipe Specular Texture '%s' Not Found."), bFemale ? *Data->NecrisFemalePipeTextures[2] : *Data->NecrisMalePipeTextures[2]);
	Specular.Texture2D = ValidatePartTexture( FindTeamSkinVariant( Cast<UTexture2D>(TempTex), TeamString, SkinString ), 2048, PipeName );

	TempTex = FindObject<UTexture2D>(ANY_PACKAGE, bFemale ? *Data->NecrisFemalePipeTextures[3] : *Data->NecrisMalePipeTextures[3]);
	if(!TempTex) debugf(TEXT("Pipe SpecPower Texture '%s' Not Found."), bFemale ? *Data->NecrisFemalePipeTextures[3] : *Data->NecrisMalePipeTextures[3]);
	SpecPower.Texture2D = ValidatePartTexture(TempTex, 512, PipeName);

	TempTex = FindObject<UTexture2D>(ANY_PACKAGE, bFemale ? *Data->NecrisFemalePipeTextures[4] : *Data->NecrisMalePipeTextures[4]);
	if(!TempTex) debugf(TEXT("Pipe Emissive Texture '%s' Not Found."), bFemale ? *Data->NecrisFemalePipeTextures[4] : *Data->NecrisMalePipeTextures[4]);
	EmMask.Texture2D = ValidatePartTexture(TempTex, 2048, PipeName);
}

/** 
 *	Does 2 things:
 *	1) Remove any regions with NULL texture
 *	2) scale (shift) all source region sizes/offsets to match new texture size. 
 */
void FixRegions(TArray<FSourceTexture2DRegion>& Regions, const FString& Area, INT TexType)
{
	// Remove regions with no texture
	for(INT i=Regions.Num()-1; i>=0; i--)
	{
		 if(!Regions(i).Texture2D)
		 {
			Regions.Remove(i);
		 }
	}

	// Bail out if no regions left
	if(Regions.Num() == 0)
	{
		debugf(TEXT("No Textures Found For: %s Texture: %d"), *Area, TexType);
		return;
	}

	// Grab first texture to use as basis
	UTexture2D* Tex = Regions(0).Texture2D;

	// Texture co-ords are based around 2048 textures. 
	// Find how far we need to shift sizes to get from 2048 to this texture size.
	INT ShiftBy = 0;
	INT TestSize = 2048;
	while(TestSize > Tex->SizeX)
	{
		ShiftBy++;
		TestSize = TestSize >> 1;
	}

	for(INT i=0; i<Regions.Num(); i++)
	{
		FSourceTexture2DRegion& Region = Regions(i);
		Region.OffsetX = Region.OffsetX >> ShiftBy;
		Region.OffsetY = Region.OffsetY >> ShiftBy;
		Region.SizeX = Region.SizeX >> ShiftBy;
		Region.SizeY = Region.SizeY >> ShiftBy;
	}
}

/** Must match size of HeadTextures and BodyTextures array. */
static const INT NumCharTextures = 5;

// Textures array: Diffuse, Normal, Specular, SpecPower, EmMask
static const TCHAR* TextureNames[] = {TEXT("D01"), TEXT("N01"), TEXT("S01"), TEXT("SP01"), TEXT("E01")};

FCustomCharMergeState UUTCustomChar_Data::StartCustomCharMerge(FCustomCharData InCharData, const FString& InTeamString, USkeletalMesh* UseMesh, BYTE TextureRes)
{
	const DOUBLE StartTime = appSeconds();

	FCustomCharMergeState NewMergeState;
	appMemzero(&NewMergeState, sizeof(FCustomCharMergeState));

	// First save the profile/postfix into we are using for this new character.
	NewMergeState.CharData = InCharData;
	NewMergeState.TeamString = InTeamString;
	NewMergeState.UseMesh = UseMesh;

	// If a mesh is supplied, use its outer to create the textures we need as well.
	UObject* TexturePackage = INVALID_OBJECT;
	EObjectFlags TextureFlags = 0;
	if(NewMergeState.UseMesh)
	{		
		TexturePackage = CastChecked<UPackage>(NewMergeState.UseMesh->GetOuter());
		TextureFlags = RF_Public|RF_Transactional|RF_Standalone;
	}

	// Use special rules for Krall
	if(NewMergeState.CharData.FamilyID == FString(TEXT("KRAM")))
	{
		NewMergeState.bUseKrallRules = TRUE;
	}
	else if(NewMergeState.CharData.FamilyID == FString(TEXT("NECM")))
	{
		NewMergeState.bUseNecrisMaleRules = TRUE;
	}
	else if(NewMergeState.CharData.FamilyID == FString(TEXT("NECF")))
	{
		NewMergeState.bUseNecrisFemaleRules = TRUE;
	}

	check(HeadRegions.Num() == 9);
	check(BodyRegions.Num() == 5);

	// First up we need to create the 'pending' UTexture2DComposite's, and being streaming all the input textures in.
	for(INT i=0; i<NumCharTextures; i++)
	{
		FName HeadTexName = NAME_None;
		FName BodyTexName = NAME_None;
		if(NewMergeState.UseMesh)
		{
			HeadTexName = FName( *FString::Printf(TEXT("%s_HEAD_%s"), *NewMergeState.UseMesh->GetName(), TextureNames[i]) );
			BodyTexName = FName( *FString::Printf(TEXT("%s_BODY_%s"), *NewMergeState.UseMesh->GetName(), TextureNames[i]) );
		}

		NewMergeState.HeadTextures[i] = ConstructObject<UTexture2DComposite>(UTexture2DComposite::StaticClass(), TexturePackage, HeadTexName, TextureFlags);
		NewMergeState.HeadTextures[i]->SourceRegions = HeadRegions;

		NewMergeState.BodyTextures[i] = ConstructObject<UTexture2DComposite>(UTexture2DComposite::StaticClass(), TexturePackage, BodyTexName, TextureFlags);
		NewMergeState.BodyTextures[i]->SourceRegions = BodyRegions;
	}

	UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());
	USkeletalMesh* PartMesh = NULL;

	UBOOL bIsNecris = (NewMergeState.bUseNecrisMaleRules || NewMergeState.bUseNecrisFemaleRules);

	// Find the UTFamilyInfo object 
	UUTFamilyInfo* FamilyInfo = NULL;
	UClass* FamilyInfoClass = FindFamilyInfo(NewMergeState.CharData.FamilyID);
	if(FamilyInfoClass && FamilyInfoClass->IsChildOf(UUTFamilyInfo::StaticClass()))
	{
		FamilyInfo = CastChecked<UUTFamilyInfo>(FamilyInfoClass->GetDefaultObject());
	}

	// Textures array: Diffuse, Normal, Specular, SpecPower, EmMask

	// HEAD: 0- head, 1- eyes, 2- teeth, 3- stump, 4- helmet or hair, 5- facemask, 6- eyewear, 7- kneepad/chest-skin/pipes, 8- arm-skin
	// BODY: 0- chest, 1- thighs, 2- shoulder pads, 3- arms, 4- boots 


	UBOOL bMissingImportantPart = FALSE;

	// See if we should be using the head stump for the head.
	UBOOL bNoFacemask = FALSE;
	UBOOL bNoGoggles = FALSE;
	UBOOL bNeckStump = FALSE;
	UBOOL bHasHelmet = HelmetAllowsFaceParts(Data->Parts, NewMergeState.CharData.FamilyID, NewMergeState.CharData.HelmetID, bNoFacemask, bNoGoggles, bNeckStump );

	///// HEAD TEXTURES
	// Head
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Head, NewMergeState.CharData.HeadID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	bMissingImportantPart |= (PartMesh == NULL);

	// Get the skin colour to use from the head mesh.
	FString SkinString = GetHeadSkinString(PartMesh);


	if(bNeckStump && FamilyInfo)
	{
		USkeletalMesh* NeckStumpMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *FamilyInfo->NeckStumpName);
		if(NeckStumpMesh)
		{
			PartMesh = NeckStumpMesh;
		}
	}

	const DOUBLE StartStreamingTime = appSeconds();

	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(0), 
		NewMergeState.HeadTextures[1]->SourceRegions(0), 
		NewMergeState.HeadTextures[2]->SourceRegions(0),
		NewMergeState.HeadTextures[3]->SourceRegions(0), 
		NewMergeState.HeadTextures[4]->SourceRegions(0),
		InTeamString, SkinString, 0);

	// Eyes
	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(1), 
		NewMergeState.HeadTextures[1]->SourceRegions(1), 
		NewMergeState.HeadTextures[2]->SourceRegions(1), 
		NewMergeState.HeadTextures[3]->SourceRegions(1), 
		NewMergeState.HeadTextures[4]->SourceRegions(1),
		InTeamString, SkinString, 0);
	// Teeth
	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(2), 
		NewMergeState.HeadTextures[1]->SourceRegions(2), 
		NewMergeState.HeadTextures[2]->SourceRegions(2), 
		NewMergeState.HeadTextures[3]->SourceRegions(2), 
		NewMergeState.HeadTextures[4]->SourceRegions(2),
		InTeamString, SkinString, 0);
	// Stump
	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(3), 
		NewMergeState.HeadTextures[1]->SourceRegions(3), 
		NewMergeState.HeadTextures[2]->SourceRegions(3), 
		NewMergeState.HeadTextures[3]->SourceRegions(3), 
		NewMergeState.HeadTextures[4]->SourceRegions(3),
		InTeamString, SkinString, 0);

	// Helmet
	USkeletalMesh* HelmetMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Helmet, NewMergeState.CharData.HelmetID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	// If there is no helmet mesh, we copy that region from the head instead.
	if(HelmetMesh)
	{
		PartMesh = HelmetMesh;
	}
	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(4), 
		NewMergeState.HeadTextures[1]->SourceRegions(4), 
		NewMergeState.HeadTextures[2]->SourceRegions(4), 
		NewMergeState.HeadTextures[3]->SourceRegions(4), 
		NewMergeState.HeadTextures[4]->SourceRegions(4),
		InTeamString, SkinString, 0);

	// Facemask
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Facemask, NewMergeState.CharData.FacemaskID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(5), 
		NewMergeState.HeadTextures[1]->SourceRegions(5), 
		NewMergeState.HeadTextures[2]->SourceRegions(5), 
		NewMergeState.HeadTextures[3]->SourceRegions(5), 
		NewMergeState.HeadTextures[4]->SourceRegions(5),
		InTeamString, SkinString, 0);
	// Goggles
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Goggles, NewMergeState.CharData.GogglesID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	AddPartTextures(PartMesh, 
		NewMergeState.HeadTextures[0]->SourceRegions(6), 
		NewMergeState.HeadTextures[1]->SourceRegions(6), 
		NewMergeState.HeadTextures[2]->SourceRegions(6), 
		NewMergeState.HeadTextures[3]->SourceRegions(6), 
		NewMergeState.HeadTextures[4]->SourceRegions(6),
		InTeamString, SkinString, 0);
	// Kneepad
	if(NewMergeState.bUseKrallRules)
	{
		PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Boots, NewMergeState.CharData.BootsID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
		AddPartTextures(PartMesh, 
			NewMergeState.HeadTextures[0]->SourceRegions(7), 
			NewMergeState.HeadTextures[1]->SourceRegions(7), 
			NewMergeState.HeadTextures[2]->SourceRegions(7), 
			NewMergeState.HeadTextures[3]->SourceRegions(7), 
			NewMergeState.HeadTextures[4]->SourceRegions(7),
			InTeamString, SkinString, 0);
	}
	// Pipe region
	else if(bIsNecris)
	{
		AddNecrisPipeRegion(Data, NewMergeState.bUseNecrisFemaleRules,
			NewMergeState.HeadTextures[0]->SourceRegions(7), 
			NewMergeState.HeadTextures[1]->SourceRegions(7), 
			NewMergeState.HeadTextures[2]->SourceRegions(7), 
			NewMergeState.HeadTextures[3]->SourceRegions(7), 
			NewMergeState.HeadTextures[4]->SourceRegions(7),
			InTeamString, SkinString);
	}

	///// BODY TEXTURES
	// Chest
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Torso, NewMergeState.CharData.TorsoID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	bMissingImportantPart |= (PartMesh == NULL);

	if(PartMesh != NULL)
	{
		if(PartMesh->Materials.Num() == 1)
		{
			AddPartTextures(PartMesh, 
				NewMergeState.BodyTextures[0]->SourceRegions(0), 
				NewMergeState.BodyTextures[1]->SourceRegions(0), 
				NewMergeState.BodyTextures[2]->SourceRegions(0),
				NewMergeState.BodyTextures[3]->SourceRegions(0),
				NewMergeState.BodyTextures[4]->SourceRegions(0),
				InTeamString, SkinString, 0);
		}
		else if(PartMesh->Materials.Num() == 2)
		{
			if(NewMergeState.bUseKrallRules)
			{
				debugf(TEXT("Error! Krall cannot have two section on torso mesh! (%s)"), *PartMesh->GetPathName());
			}

			// if necris - first section is 'pipes' which is handled separately.
			if(!bIsNecris)
			{
				AddPartTextures(PartMesh, 
					NewMergeState.HeadTextures[0]->SourceRegions(7), 
					NewMergeState.HeadTextures[1]->SourceRegions(7), 
					NewMergeState.HeadTextures[2]->SourceRegions(7),
					NewMergeState.HeadTextures[3]->SourceRegions(7),
					NewMergeState.HeadTextures[4]->SourceRegions(7),
					InTeamString, SkinString, 0);
			}

			AddPartTextures(PartMesh, 
				NewMergeState.BodyTextures[0]->SourceRegions(0), 
				NewMergeState.BodyTextures[1]->SourceRegions(0), 
				NewMergeState.BodyTextures[2]->SourceRegions(0),
				NewMergeState.BodyTextures[3]->SourceRegions(0),
				NewMergeState.BodyTextures[4]->SourceRegions(0),
				InTeamString, SkinString, 1);
		}
	}

	// Thighs
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Thighs, NewMergeState.CharData.ThighsID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	bMissingImportantPart |= (PartMesh == NULL);
	// For Necris - they sometimes use the 'pipe' region, which would be section 0, so area that goes to body texture is section 1.
	INT ThighSourceSectionIndex = 0;
	if(bIsNecris && PartMesh && PartMesh->Materials.Num() == 2)
	{
		ThighSourceSectionIndex = 1;
	}
	AddPartTextures(PartMesh, 
		NewMergeState.BodyTextures[0]->SourceRegions(1), 
		NewMergeState.BodyTextures[1]->SourceRegions(1), 
		NewMergeState.BodyTextures[2]->SourceRegions(1),
		NewMergeState.BodyTextures[3]->SourceRegions(1),
		NewMergeState.BodyTextures[4]->SourceRegions(1),
		InTeamString, SkinString, ThighSourceSectionIndex);
	// Boots
	// Special case for Krall - grab boot texture from thigh mesh as well (no boots)
	if(!NewMergeState.bUseKrallRules)
	{
		PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Boots, NewMergeState.CharData.BootsID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
		bMissingImportantPart |= (PartMesh == NULL);
	}
	// Necris special case (see thigh)
	INT BootSourceSectionIndex = 0;
	if(bIsNecris && PartMesh && PartMesh->Materials.Num() == 2)
	{
		BootSourceSectionIndex = 1;
	}
	AddPartTextures(PartMesh, 
		NewMergeState.BodyTextures[0]->SourceRegions(4), 
		NewMergeState.BodyTextures[1]->SourceRegions(4), 
		NewMergeState.BodyTextures[2]->SourceRegions(4),
		NewMergeState.BodyTextures[3]->SourceRegions(4),
		NewMergeState.BodyTextures[4]->SourceRegions(4),
		InTeamString, SkinString, BootSourceSectionIndex);
	// Pads
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_ShoPad, NewMergeState.CharData.ShoPadID, TRUE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	// Necris special case (see thigh)
	INT PadSourceSectionIndex = 0;
	if(bIsNecris && PartMesh && PartMesh->Materials.Num() == 2)
	{
		PadSourceSectionIndex = 1;
	}
	AddPartTextures(PartMesh, 
		NewMergeState.BodyTextures[0]->SourceRegions(2), 
		NewMergeState.BodyTextures[1]->SourceRegions(2), 
		NewMergeState.BodyTextures[2]->SourceRegions(2),
		NewMergeState.BodyTextures[3]->SourceRegions(2),
		NewMergeState.BodyTextures[4]->SourceRegions(2),
		InTeamString, SkinString, PadSourceSectionIndex);
	// Arms
	PartMesh = Data->FindPartSkelMesh(NewMergeState.CharData.FamilyID, PART_Arms, NewMergeState.CharData.ArmsID, FALSE, bHasHelmet, NewMergeState.CharData.BasedOnCharID);
	bMissingImportantPart |= (PartMesh == NULL);
	if( PartMesh != NULL )
	{
		if(PartMesh->Materials.Num() == 1)
		{
			AddPartTextures(PartMesh, 
				NewMergeState.BodyTextures[0]->SourceRegions(3), 
				NewMergeState.BodyTextures[1]->SourceRegions(3), 
				NewMergeState.BodyTextures[2]->SourceRegions(3),
				NewMergeState.BodyTextures[3]->SourceRegions(3),
				NewMergeState.BodyTextures[4]->SourceRegions(3),
				InTeamString, SkinString, 0);
		}
		else if(PartMesh->Materials.Num() == 2)
		{
			AddPartTextures(PartMesh, 
				NewMergeState.HeadTextures[0]->SourceRegions(8), 
				NewMergeState.HeadTextures[1]->SourceRegions(8), 
				NewMergeState.HeadTextures[2]->SourceRegions(8),
				NewMergeState.HeadTextures[3]->SourceRegions(8),
				NewMergeState.HeadTextures[4]->SourceRegions(8),
				InTeamString, SkinString, 0);

			AddPartTextures(PartMesh, 
				NewMergeState.BodyTextures[0]->SourceRegions(3), 
				NewMergeState.BodyTextures[1]->SourceRegions(3), 
				NewMergeState.BodyTextures[2]->SourceRegions(3),
				NewMergeState.BodyTextures[3]->SourceRegions(3),
				NewMergeState.BodyTextures[4]->SourceRegions(3),
				InTeamString, SkinString, 1);
		}
	}

	for(INT i=0; i<NumCharTextures; i++)
	{
		// Remove NULL textures and adjust source region positions to take into account different size source textures.
		FixRegions(NewMergeState.HeadTextures[i]->SourceRegions, TEXT("HEAD"), i);
		FixRegions(NewMergeState.BodyTextures[i]->SourceRegions, TEXT("BODY"), i);

		if(TextureRes == CCTR_Normal)
		{
			// Set max texture size in composite textures to 'normal'
			NewMergeState.HeadTextures[i]->MaxTextureSize = HeadMaxTexSize[i];		
			NewMergeState.BodyTextures[i]->MaxTextureSize = BodyMaxTexSize[i];
		}
		else if(TextureRes == CCTR_Self)
		{
			// Set max texture size in composite textures to 'self' quality
			NewMergeState.HeadTextures[i]->MaxTextureSize = SelfHeadMaxTexSize[i];		
			NewMergeState.BodyTextures[i]->MaxTextureSize = SelfBodyMaxTexSize[i];
		}
		// If neither - then don't limit texture size.
	}

	// Set flag to indicate merge in progress
	NewMergeState.bMergeInProgress = TRUE;

	// Set flag to indicate if we want to push out LOD transitions
	if(TextureRes == CCTR_Self)
	{
		NewMergeState.bPushOutLODTransitions = TRUE;
	}

	// Set flag indicating if this char is ok.
	NewMergeState.bInvalidChar = bMissingImportantPart;

	const DOUBLE EndTime = appSeconds();
	debugf(
		TEXT("StartCustomCharMerge: %f ms initializing, %f ms texture streaming"),
		(StartStreamingTime - StartTime) * 1000.0,
		(EndTime - StartStreamingTime) * 1000.0
		);

	return NewMergeState;
}

static void AddMeshIfNotNull(TArray<USkeletalMesh*>& PartMeshes, USkeletalMesh* Mesh, TArray<FSkelMeshMergeSectionMapping>& Sections, INT SectionIndex)
{
	if(Mesh)
	{
		check(Mesh->LODModels.Num()>0);
		FStaticLODModel& SrcLODModel = Mesh->LODModels(0);

		// Check each LOD has the same number of sections.
		INT BaseNumSections = SrcLODModel.Sections.Num();
		for(INT i=1; i<Mesh->LODModels.Num(); i++)
		{
			if(Mesh->LODModels(i).Sections.Num() != BaseNumSections)
			{
				debugf(TEXT("ERROR: Mesh '%s' has LODs with different numbers of sections! Ignoring."), *Mesh->GetPathName());
				return;
			}
		}

		PartMeshes.AddItem(Mesh);

		// create a new entry for mapping the source mesh sections to the merged mesh sections
		FSkelMeshMergeSectionMapping* SectionMapping = new(Sections) FSkelMeshMergeSectionMapping;

		// Special case - when two sections 0 always is head and 1 is always body
		if(SrcLODModel.Sections.Num() == 2)
		{
			SectionMapping->SectionIDs.AddItem( Clamp<INT>(SrcLODModel.Sections(0).MaterialIndex, 0, 1) );
			SectionMapping->SectionIDs.AddItem( Clamp<INT>(SrcLODModel.Sections(1).MaterialIndex, 0, 1) );
		}
		// If not 2 sections, all go into same target section.
		else
		{
			// We only support 1 or 2 sections
			if(SrcLODModel.Sections.Num() != 1)
			{
				debugf(TEXT("Source mesh can only have 1 or 2 sections. (%s)"), *Mesh->GetPathName());
			}

			for( INT Idx=0; Idx < SrcLODModel.Sections.Num(); Idx++ )
			{
				SectionMapping->SectionIDs.AddItem(SectionIndex);
			}
		}
	}
}

void UUTCustomChar_Data::ResetCustomCharMerge(FCustomCharMergeState& MergeState)
{
	// Allow textures we used for compositing to stream out again.
	for(INT i=0; i<NumCharTextures; i++)
	{
		if(MergeState.HeadTextures[i])
		{
			MergeState.HeadTextures[i]->ClearFlags( RF_Standalone ); // Make sure texture will be GC'd
			MergeState.HeadTextures[i]->ResetSourceRegions();
		}
		MergeState.HeadTextures[i] = NULL;

		if(MergeState.BodyTextures[i])
		{
			MergeState.BodyTextures[i]->ClearFlags( RF_Standalone );
			MergeState.BodyTextures[i]->ResetSourceRegions();
		}
		MergeState.BodyTextures[i] = NULL;
	}

	FCustomCharData EmptyData(EC_EventParm);
	MergeState.CharData = EmptyData;

	MergeState.bMergeInProgress = FALSE;
	MergeState.bInvalidChar = FALSE;
	MergeState.bPushOutLODTransitions = FALSE;
	MergeState.bUseKrallRules = FALSE;
	MergeState.bUseNecrisMaleRules = FALSE;
	MergeState.bUseNecrisFemaleRules = FALSE;
}

USkeletalMesh* UUTCustomChar_Data::FinishCustomCharMerge(FCustomCharMergeState& MergeState)
{
	// Ensure that the streaming manager polls all textures while waiting for character textures to stream in.
	if(GStreamingManager)
	{
		GStreamingManager->SetNumIterationsForNextFrame(10);
	}

	// Check we have actually started  merge
	if(!MergeState.bMergeInProgress)
	{
		debugf(TEXT("FinishCustomCharMerge called before StartCustomCharMerge"));
		return NULL;
	}

	// Iterate over all pending composite textures, and bail out if any are not streamed in
	for(INT i=0; i<NumCharTextures; i++)
	{
		if(	!MergeState.HeadTextures[i]->SourceTexturesFullyStreamedIn() ||
			!MergeState.BodyTextures[i]->SourceTexturesFullyStreamedIn() )
		{
			return NULL;
		}
	}

	DOUBLE StartComposite = appSeconds();
	for(INT i=0; i<NumCharTextures; i++)
	{
		// Do actual compositing work
		MergeState.HeadTextures[i]->UpdateCompositeTexture(0);
		MergeState.BodyTextures[i]->UpdateCompositeTexture(0);
	}
	FLOAT CompositeTimeMs = (appSeconds() - StartComposite) * 1000.f;

	UUTCustomChar_Data* Data = CastChecked<UUTCustomChar_Data>(UUTCustomChar_Data::StaticClass()->GetDefaultObject());

	// Find the UTFamilyInfo object 
	UUTFamilyInfo* FamilyInfo = NULL;
	UClass* FamilyInfoClass = FindFamilyInfo(MergeState.CharData.FamilyID);
	if(FamilyInfoClass && FamilyInfoClass->IsChildOf(UUTFamilyInfo::StaticClass()))
	{
		FamilyInfo = CastChecked<UUTFamilyInfo>(FamilyInfoClass->GetDefaultObject());
	}

	// Array to store all the SkeletalMeshes we want to merge.
	TArray<USkeletalMesh*> PartMeshes;
	// Array to indicate which section each mesh should be merged in to
	TArray<FSkelMeshMergeSectionMapping> Sections;

	USkeletalMesh* PartMesh = NULL;

	// Find out if the helmet rules out goggles and/or facemask
	UBOOL bNoFacemask = FALSE;
	UBOOL bNoGoggles = FALSE;
	UBOOL bNeckStump = FALSE;
	UBOOL bHasHelmet = HelmetAllowsFaceParts(Data->Parts, MergeState.CharData.FamilyID, MergeState.CharData.HelmetID, bNoFacemask, bNoGoggles, bNeckStump);

	// HEAD
	PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Head, MergeState.CharData.HeadID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);

	if(bNeckStump && FamilyInfo)
	{
		USkeletalMesh* NeckStumpMesh = FindObject<USkeletalMesh>(ANY_PACKAGE, *FamilyInfo->NeckStumpName);
		if(NeckStumpMesh)
		{
			PartMesh = NeckStumpMesh;
		}
	}

	AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 0);

	// HELMET
	PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Helmet, MergeState.CharData.HelmetID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
	AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 0);

	// FACEMASK
	if(!bNoFacemask)
	{
		PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Facemask, MergeState.CharData.FacemaskID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
		AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 0);
	}

	// GOGGLES
	if(!bNoGoggles)
	{
		PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Goggles, MergeState.CharData.GogglesID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
		AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 0);
	}

	// TORSO
	PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Torso, MergeState.CharData.TorsoID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
	AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 1);

	// SHOULDER PADS
	if(MergeState.CharData.bHasLeftShoPad)
	{
		PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_ShoPad, MergeState.CharData.ShoPadID, TRUE, bHasHelmet, MergeState.CharData.BasedOnCharID);
		AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 1);
	}

	if(MergeState.CharData.bHasRightShoPad)
	{
		PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_ShoPad, MergeState.CharData.ShoPadID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
		AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 1);
	}

	// ARMS
	PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Arms, MergeState.CharData.ArmsID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
	AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 1);

	// THIGHS
	PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Thighs, MergeState.CharData.ThighsID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
	AddMeshIfNotNull(PartMeshes, PartMesh, Sections, 1);

	// BOOTS
	PartMesh = Data->FindPartSkelMesh(MergeState.CharData.FamilyID, PART_Boots, MergeState.CharData.BootsID, FALSE, bHasHelmet, MergeState.CharData.BasedOnCharID);
	// This is kneepads for Krall, which are part of head section
	AddMeshIfNotNull(PartMeshes, PartMesh, Sections, MergeState.bUseKrallRules ? 0 : 1);


	// First, try using mesh that was passed in.
	USkeletalMesh* NewMesh = MergeState.UseMesh;
	if(!NewMesh)
	{
		// Create new SkeletalMesh in the transient package.
		FName MeshName = UObject::MakeUniqueObjectName( UObject::GetTransientPackage(), USkeletalMesh::StaticClass(), *(FString(TEXT("UTCustomChar_")) + MergeState.CharData.FamilyID) );
		NewMesh = ConstructObject<USkeletalMesh>(USkeletalMesh::StaticClass(),UObject::GetTransientPackage(),MeshName);
	}
	check(NewMesh);

	// Don't strip LODs in editor use case, or if bEnableHighPolyChars is set
	INT StripLODs = 0;
	if(!MergeState.UseMesh && FamilyInfo && !GSystemSettings.bEnableHighPolyChars)
	{
		StripLODs = FamilyInfo->MergeLODsToStrip;
	}

	// Do the actual merging
	DOUBLE StartMerge = appSeconds();
	FSkeletalMeshMerge Merge(NewMesh, PartMeshes, Sections, StripLODs);
	UBOOL bSuccess = Merge.DoMerge();
	FLOAT MergeTimeMs = (appSeconds() - StartMerge) * 1000.f;

	debugf(TEXT("CUSTOMCHAR: Merge Mesh: %3.2fms  Composite Tex: %3.2fms"), MergeTimeMs, CompositeTimeMs);

	// Check new mesh looks good
	if(NewMesh->LODModels.Num() == 0 || NewMesh->LODModels(0).Sections.Num() == 0)
	{
		debugf(TEXT("New Mesh has zero LODModels or Sections. Failed."));
		bSuccess = FALSE;
	}

	if(bSuccess)
	{
		if(FamilyInfo)
		{
			if(FamilyInfo->BaseMICParent && FamilyInfo->BioDeathMICParent)
			{
				INT NumSections = NewMesh->LODModels(0).Sections.Num();
				if(NumSections != 2)
				{
					debugf(TEXT("FinishCustomCharMerge: WARNING: Resulting Mesh has %d sections - should have 2."), NumSections);
				}
				else
				{					
					// If a mesh is supplied, use its outer to create the textures we need as well.
					UObject* TexturePackage = INVALID_OBJECT;
					EObjectFlags TextureFlags = 0;
					FName HeadMICName = NAME_None;
					FName BodyMICName = NAME_None;
					FName HeadBioMICName = NAME_None;
					FName BodyBioMICName = NAME_None;

					if(MergeState.UseMesh)
					{		
						TexturePackage = CastChecked<UPackage>(MergeState.UseMesh->GetOuter());
						TextureFlags = RF_Public|RF_Transactional|RF_Standalone;

						HeadMICName = FName( *FString::Printf(TEXT("%s_HEAD_MIC"), *MergeState.UseMesh->GetName()) );
						BodyMICName = FName( *FString::Printf(TEXT("%s_BODY_MIC"), *MergeState.UseMesh->GetName()) );
						HeadBioMICName = FName( *FString::Printf(TEXT("%s_HEAD_BIO_MIC"), *MergeState.UseMesh->GetName()) );
						BodyBioMICName = FName( *FString::Printf(TEXT("%s_BODY_BIO_MIC"), *MergeState.UseMesh->GetName()) );
					}

					// Glow colour
					FLinearColor EColor = FamilyInfo->NonTeamEmissiveColor;
					FLinearColor TeamColor = FamilyInfo->NonTeamTintColor;
					FLOAT TintAmount = 1.f;
					if(MergeState.TeamString == FString("VRed"))
					{
						EColor		= FLinearColor(10.f,0.2f,0.2f,0.f);
						TeamColor	= FLinearColor(8.0f,0.1f,0.1f,0.f);
					}
					else if(MergeState.TeamString == FString("VBlue"))
					{
						EColor		= FLinearColor(1.f,1.f,10.f,0.f);
						TeamColor	= FLinearColor(0.5f,1.f,10.f,0.f);
					}

					// DEFAULT
					// Create new MIC for head, and set new textures.
					MergeState.DefaultHeadMIC = ConstructObject<UMaterialInstanceConstant>(UMaterialInstanceConstant::StaticClass(), TexturePackage, HeadMICName, TextureFlags);
					MergeState.DefaultHeadMIC->SetParent(FamilyInfo->BaseMICParent);
					MergeState.DefaultHeadMIC->SetTextureParameterValue(FName(TEXT("Char_Diffuse")), MergeState.HeadTextures[0]);
					MergeState.DefaultHeadMIC->SetTextureParameterValue(FName(TEXT("Char_Normal")), MergeState.HeadTextures[1]);
					MergeState.DefaultHeadMIC->SetTextureParameterValue(FName(TEXT("Char_Specular")), MergeState.HeadTextures[2]);
					MergeState.DefaultHeadMIC->SetTextureParameterValue(FName(TEXT("Char_SpecPower")), MergeState.HeadTextures[3]);
					MergeState.DefaultHeadMIC->SetTextureParameterValue(FName(TEXT("Char_Emissive")), MergeState.HeadTextures[4]);
					MergeState.DefaultHeadMIC->SetVectorParameterValue(FName(TEXT("Char_Emissive_Color")), EColor);
					MergeState.DefaultHeadMIC->SetVectorParameterValue(FName(TEXT("Char_TeamColor")), TeamColor);
					MergeState.DefaultHeadMIC->SetScalarParameterValue(FName(TEXT("Char_DistSaturateSwitch")), TintAmount);

					// Create new MIC for body, and set new textures.
					MergeState.DefaultBodyMIC = ConstructObject<UMaterialInstanceConstant>(UMaterialInstanceConstant::StaticClass(), TexturePackage, BodyMICName, TextureFlags);
					MergeState.DefaultBodyMIC->SetParent(FamilyInfo->BaseMICParent);
					MergeState.DefaultBodyMIC->SetTextureParameterValue(FName(TEXT("Char_Diffuse")), MergeState.BodyTextures[0]);
					MergeState.DefaultBodyMIC->SetTextureParameterValue(FName(TEXT("Char_Normal")), MergeState.BodyTextures[1]);
					MergeState.DefaultBodyMIC->SetTextureParameterValue(FName(TEXT("Char_Specular")), MergeState.BodyTextures[2]);
					MergeState.DefaultBodyMIC->SetTextureParameterValue(FName(TEXT("Char_SpecPower")), MergeState.BodyTextures[3]);
					MergeState.DefaultBodyMIC->SetTextureParameterValue(FName(TEXT("Char_Emissive")), MergeState.BodyTextures[4]);
					MergeState.DefaultBodyMIC->SetVectorParameterValue(FName(TEXT("Char_Emissive_Color")), EColor);
					MergeState.DefaultBodyMIC->SetVectorParameterValue(FName(TEXT("Char_TeamColor")), TeamColor);
					MergeState.DefaultBodyMIC->SetScalarParameterValue(FName(TEXT("Char_DistSaturateSwitch")), TintAmount);

					// Apply new MICs to new SkeletalMesh
					check(NewMesh->Materials.Num() == 2);
					NewMesh->Materials(0) = MergeState.DefaultHeadMIC;
					NewMesh->Materials(1) = MergeState.DefaultBodyMIC;

					// Push out LOD transitions if desired - done for your own mesh.
					FLOAT LODDisplayFactorScale = (MergeState.bPushOutLODTransitions) ? 0.3f : 1.0f;

					// Set distance for LOD transitions. TODO: Should be in ini?
					check(NewMesh->LODInfo.Num() == NewMesh->LODModels.Num());
					if(NewMesh->LODModels.Num() >= 2)
					{
						NewMesh->LODInfo(1).DisplayFactor = Data->LOD1DisplayFactor * LODDisplayFactorScale;
					}

					if(NewMesh->LODModels.Num() >= 3)
					{
						NewMesh->LODInfo(2).DisplayFactor = Data->LOD2DisplayFactor * LODDisplayFactorScale;
					}

					if(NewMesh->LODModels.Num() >= 4)
					{
						NewMesh->LODInfo(3).DisplayFactor = Data->LOD3DisplayFactor * LODDisplayFactorScale;
					}
				}
			}
		}
	}
	else
	{
		debugf(TEXT("CreateCustomCharMesh: Problem combining parts."));
		NewMesh = NULL; // New mesh will be GC'd in time.
	}

	// Reset merge state when we're done - set bMergeInProgress to false.
	ResetCustomCharMerge(MergeState);

	return NewMesh;
}

FSceneView* CalcPortraitSceneView(FSceneViewFamily* ViewFamily, FLOAT FOV, INT TextureSize)
{
	FMatrix ViewMatrix = FMatrix::Identity;	

	INT X = 0;
	INT Y = 0;
	UINT SizeX = TextureSize;
	UINT SizeY = TextureSize;

	// Take screen percentage option into account if percentage != 100.
	GSystemSettings.ScaleScreenCoords(X,Y,SizeX,SizeY);

	ViewMatrix = ViewMatrix * FMatrix(
			FPlane(0,	0,	1,	0),
			FPlane(1,	0,	0,	0),
			FPlane(0,	1,	0,	0),
			FPlane(0,	0,	0,	1));


	FMatrix ProjectionMatrix = FPerspectiveMatrix(
		FOV * (FLOAT)PI / 360.0f,
		SizeX,
		SizeY,
		NEAR_CLIPPING_PLANE
		);

	FSceneView* View = new FSceneView(
		ViewFamily,
		NULL,
		-1,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		X,
		Y,
		SizeX,
		SizeY,
		ViewMatrix,
		ProjectionMatrix,
		FLinearColor::Black,
		FLinearColor(0,0,0,0),
		FLinearColor::White,
		TArray<FPrimitiveSceneInfo*>()
		);
	ViewFamily->Views.AddItem(View);
	return View;
}

/** Utility for creating a random player character. */
UTexture* UUTCustomChar_Data::MakeCharPortraitTexture(USkeletalMesh* CharMesh, FCharPortraitSetup Setup, UStaticMesh* BackgroundMesh)
{
	// Scene we will use for rendering this mesh to a texture.
	// The destructor of FPreviewScene removes all the components from it.
	FPreviewScene CharScene(Setup.DirLightRot, Setup.SkyBrightness, Setup.DirLightBrightness, FALSE);

	CharScene.RemoveComponent(CharScene.SkyLight);
	CharScene.SkyLight->LightColor = Setup.SkyColor;
	CharScene.SkyLight->LowerBrightness = Setup.SkyLowerBrightness;
	CharScene.SkyLight->LowerColor = Setup.SkyLowerColor;
	// Make sure the light is not affected by GSystemSettings.bAllowDynamicLights
	CharScene.SkyLight->bCanAffectDynamicPrimitivesOutsideDynamicChannel = TRUE;
	CharScene.AddComponent(CharScene.SkyLight, FMatrix::Identity);

	CharScene.RemoveComponent(CharScene.DirectionalLight);
	CharScene.DirectionalLight->bCanAffectDynamicPrimitivesOutsideDynamicChannel = TRUE;
	CharScene.DirectionalLight->LightColor = Setup.DirLightColor;
	CharScene.AddComponent(CharScene.DirectionalLight, FRotationMatrix(Setup.DirLightRot));

	UDirectionalLightComponent* DirLight2 = ConstructObject<UDirectionalLightComponent>(UDirectionalLightComponent::StaticClass());
	DirLight2->Brightness = Setup.DirLight2Brightness;
	DirLight2->LightColor = Setup.DirLight2Color;
	DirLight2->bCanAffectDynamicPrimitivesOutsideDynamicChannel = TRUE;
	CharScene.AddComponent(DirLight2, FRotationMatrix(Setup.DirLight2Rot));

	UDirectionalLightComponent* DirLight3 = ConstructObject<UDirectionalLightComponent>(UDirectionalLightComponent::StaticClass());
	DirLight3->Brightness = Setup.DirLight3Brightness;
	DirLight3->LightColor = Setup.DirLight3Color;
	DirLight3->bCanAffectDynamicPrimitivesOutsideDynamicChannel = TRUE;
	CharScene.AddComponent(DirLight3, FRotationMatrix(Setup.DirLight3Rot));

	if(BackgroundMesh)
	{
		UStaticMeshComponent* BackgroundComp = ConstructObject<UStaticMeshComponent>(UStaticMeshComponent::StaticClass());
		BackgroundComp->SetStaticMesh(BackgroundMesh);
		FScaleMatrix BGTM(5.f);
		BGTM.SetOrigin(Setup.PortraitBackgroundTranslation);
		CharScene.AddComponent(BackgroundComp, BGTM);
		//BackgroundComp->SetMaterial(0, Setup.BackgroundMaterial);
	}

	// Add the mesh
	USkeletalMeshComponent* PreviewSkelComp = ConstructObject<USkeletalMeshComponent>(USkeletalMeshComponent::StaticClass());
	PreviewSkelComp->SetSkeletalMesh(CharMesh);
	CharScene.AddComponent(PreviewSkelComp,FRotationMatrix(Setup.MeshRot));

	FVector UseOffset = Setup.MeshOffset;
	if(Setup.CenterOnBone != NAME_None)
	{
		INT BoneIndex = PreviewSkelComp->MatchRefBone(Setup.CenterOnBone);
		if(BoneIndex != INDEX_NONE)
		{
			FMatrix BoneTM = PreviewSkelComp->GetBoneMatrix(BoneIndex);
			UseOffset -= BoneTM.GetOrigin();
		}
	}

	FMatrix NewTM = FRotationMatrix(Setup.MeshRot);
	NewTM.SetOrigin(UseOffset);
	CharScene.RemoveComponent(PreviewSkelComp);
	CharScene.AddComponent(PreviewSkelComp, NewTM);

	// Create the output texture we'll render to
	UTextureRenderTarget2D* PortraitTex = ConstructObject<UTextureRenderTarget2D>(UTextureRenderTarget2D::StaticClass());
	check(PortraitTex);
	PortraitTex->bUpdateImmediate = TRUE;
	PortraitTex->bNeedsTwoCopies = FALSE;
	PortraitTex->bRenderOnce = TRUE;
	PortraitTex->Init(Setup.TextureSize, Setup.TextureSize, PF_A8R8G8B8);

	// TEMP: Block on scene being rendered.
	FlushRenderingCommands();

	// Create view family
	FSceneViewFamilyContext CharSceneViewFamily(
		PortraitTex->GetRenderTargetResource(),
		CharScene.GetScene(),
		(SHOW_DefaultGame & ~SHOW_PostProcess),
		appSeconds(),
		0.0f,
		appSeconds(), 
		NULL);

	// Calculate scene view and add to ViewFamily
	CalcPortraitSceneView(&CharSceneViewFamily, Setup.CamFOV, Setup.TextureSize);

	// Make a Canvas
	FCanvas Canvas(PortraitTex->GetRenderTargetResource(), NULL);

	FViewport* UseViewport = GEngine->GetAViewport();
	if(!UseViewport)
	{
		appErrorf(TEXT("MakeCharPortraitTexture - Couldn't find FViewport!"));
	}

	ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
		BeginDrawingCommand,
		FViewport*,Viewport,UseViewport,
	{
		// (the portrait is drawn once: no draw of it may wait for a later frame)
		GRHIDrawingOnce = TRUE;
		RHIBeginDrawingViewport(Viewport->GetViewportRHI());
	}); 

	// Send a command to render this scene.
	BeginRenderingViewFamily(&Canvas, &CharSceneViewFamily);

	ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER(
		EndDrawingCommand,
		FViewport*,Viewport,UseViewport,
		FRenderTarget*,RenderTarget,PortraitTex->GetRenderTargetResource(),
	{
		RHIEndDrawingViewport(Viewport->GetViewportRHI(), FALSE, FALSE);
		RHICopyToResolveTarget(RenderTarget->GetRenderTargetSurface(), TRUE, FResolveParams());
		GRHIDrawingOnce = FALSE;
	});

	// TEMP: Block on scene being rendered.
	FlushRenderingCommands();

	UTexture* OutPortraitTex = PortraitTex;

#if !CONSOLE
	//On PC, copy the render target to a texture.  This avoids needing to re-render the portrait everytime the d3d device is reset, eg when going into fullscreen.
	UTexture2D* StaticPortraitTex = PortraitTex->ConstructTexture2D(PortraitTex->GetOuter(), TEXT(""), PortraitTex->GetFlags(), FALSE, FALSE);
	check(StaticPortraitTex);
	OutPortraitTex = StaticPortraitTex;
#endif

	// Return the texture we created.
	return OutPortraitTex;
}


/** Util for find a random part ID within a given faction and type. */
static FString FindRandomPartID(const TArray<FCustomCharPart>& InParts, const FString& InFamilyID, BYTE InPart)
{
	TArray<FString> FilteredPartIDs;

	for(INT i=0; i<InParts.Num(); i++)
	{
		const FCustomCharPart& Part = InParts(i);
		if( Part.FamilyID == InFamilyID &&
			Part.Part == InPart)
		{
			FilteredPartIDs.AddItem(Part.PartID);
		}
	}

	// If no parts found- return empty string.
	FString OutString = TEXT("");
	if(FilteredPartIDs.Num() > 0)
	{
		INT RandomPartIdx = (appRand() % FilteredPartIDs.Num());
		OutString = FilteredPartIDs(RandomPartIdx);
	}

	//debugf(TEXT("%s %d %s"), *InFamilyID, InPart, *OutString);
	return OutString;
}

/** Utility to randomly generate a new character. */
FCustomCharData UUTCustomChar_Data::MakeRandomCharData()
{
	// Make list of unlcoked chars.
	TArray<INT> UnlockedChars;
	for(INT i=0; i<Characters.Num(); i++)
	{
		if(!Characters(i).bLocked)
		{
			UnlockedChars.AddItem(i);
		}
	}

	// First pick a random character to base data on.
	INT BaseCharIdx = UnlockedChars(appRand() % UnlockedChars.Num());
	FCharacterInfo& BaseChar = Characters(BaseCharIdx);

	FCustomCharData NewData;
	appMemzero(&NewData, sizeof(FCustomCharData));

	NewData.BasedOnCharID = BaseChar.CharID;
	NewData.FamilyID = BaseChar.CharData.FamilyID;

	// Head always comes from base character
	NewData.HeadID = BaseChar.CharData.HeadID;

	// Pick random parts for the rest of the body
	NewData.HelmetID	= FindRandomPartID(Parts, NewData.FamilyID, PART_Helmet);
	NewData.FacemaskID	= FindRandomPartID(Parts, NewData.FamilyID, PART_Facemask);
	NewData.GogglesID	= FindRandomPartID(Parts, NewData.FamilyID, PART_Goggles);
	NewData.TorsoID		= FindRandomPartID(Parts, NewData.FamilyID, PART_Torso);
	NewData.ShoPadID	= FindRandomPartID(Parts, NewData.FamilyID, PART_ShoPad);
	NewData.ArmsID		= FindRandomPartID(Parts, NewData.FamilyID, PART_Arms);
	NewData.ThighsID	= FindRandomPartID(Parts, NewData.FamilyID, PART_Thighs);
	NewData.BootsID		= FindRandomPartID(Parts, NewData.FamilyID, PART_Boots);

	// Pick whether shoulder pads are on randomly.
	NewData.bHasLeftShoPad = (appFrand() < 0.5f);
	NewData.bHasRightShoPad = (appFrand() < 0.5f);

#if 0
	//////////////////////////////////////////////////////////////////////////
	FString Tmp = CharDataToString(NewData);
	debugf(TEXT("Tmp= %s"), *Tmp);
	FCustomCharData Tmp2 = CharDataFromString(Tmp);
	check(Tmp2.BasedOnCharID == NewData.BasedOnCharID);
	check(Tmp2.FamilyID == NewData.FamilyID);
	check(Tmp2.HeadID == NewData.HeadID);
	check(Tmp2.HelmetID == NewData.HelmetID);
	check(Tmp2.FacemaskID == NewData.FacemaskID);
	check(Tmp2.GogglesID == NewData.GogglesID);
	check(Tmp2.TorsoID == NewData.TorsoID);
	check(Tmp2.ShoPadID == NewData.ShoPadID);
	check(Tmp2.ArmsID == NewData.ArmsID);
	check(Tmp2.ThighsID == NewData.ThighsID);
	check(Tmp2.BootsID == NewData.BootsID);
	check(Tmp2.bHasLeftShoPad == NewData.bHasLeftShoPad);
	check(Tmp2.bHasRightShoPad == NewData.bHasRightShoPad);
	//////////////////////////////////////////////////////////////////////////
#endif

	return NewData;
}

static FString MakeNoneIfEmpty(const FString& InString)
{
	if(InString.Len() == 0)
	{
		return FString(TEXT("NONE"));
	}
	else
	{
		return InString;
	}
}

/** Utility for converting custom char data into one string */
FString UUTCustomChar_Data::CharDataToString(FCustomCharData InCharData)
{
	FString OutString = FString::Printf(TEXT("%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s"),
		*MakeNoneIfEmpty(InCharData.BasedOnCharID),
		*MakeNoneIfEmpty(InCharData.FamilyID),
		*MakeNoneIfEmpty(InCharData.HeadID),
		*MakeNoneIfEmpty(InCharData.HelmetID),
		*MakeNoneIfEmpty(InCharData.FacemaskID),
		*MakeNoneIfEmpty(InCharData.GogglesID),
		*MakeNoneIfEmpty(InCharData.TorsoID),
		*MakeNoneIfEmpty(InCharData.ShoPadID),
		*MakeNoneIfEmpty(InCharData.ArmsID),
		*MakeNoneIfEmpty(InCharData.ThighsID),
		*MakeNoneIfEmpty(InCharData.BootsID),
		(InCharData.bHasLeftShoPad?TEXT("T"):TEXT("F")),
		(InCharData.bHasRightShoPad?TEXT("T"):TEXT("F")) );

	return OutString;
}

/** Utility for converting a string into a custom char data. */
FCustomCharData UUTCustomChar_Data::CharDataFromString(const FString& InString)
{
	FCustomCharData NewData;
	appMemzero(&NewData, sizeof(FCustomCharData));

	TArray<FString> PartStrings;
	InString.ParseIntoArrayWS(&PartStrings, TEXT(","));
	if(PartStrings.Num() == 13)
	{
		NewData.BasedOnCharID	= MakeNoneIfEmpty(PartStrings(0));
		NewData.FamilyID		= MakeNoneIfEmpty(PartStrings(1));
		NewData.HeadID			= MakeNoneIfEmpty(PartStrings(2));
		NewData.HelmetID		= MakeNoneIfEmpty(PartStrings(3));
		NewData.FacemaskID		= MakeNoneIfEmpty(PartStrings(4));
		NewData.GogglesID		= MakeNoneIfEmpty(PartStrings(5));
		NewData.TorsoID			= MakeNoneIfEmpty(PartStrings(6));
		NewData.ShoPadID		= MakeNoneIfEmpty(PartStrings(7));
		NewData.ArmsID			= MakeNoneIfEmpty(PartStrings(8));
		NewData.ThighsID		= MakeNoneIfEmpty(PartStrings(9));
		NewData.BootsID			= MakeNoneIfEmpty(PartStrings(10));
		NewData.bHasLeftShoPad	= (PartStrings(11).InStr(TEXT("T")) != -1);
		NewData.bHasRightShoPad = (PartStrings(12).InStr(TEXT("T")) != -1);
	}
	else
	{
		debugf(TEXT("CharDataFromString: Invalid string - %d elements found, expected 13"), PartStrings.Num());
	}

	return NewData;
}

/** Find the index of this char in the unlockable char array. */
static INT FindUnlockableCharIndex(const TArray<FString>& UnlockableChars, const FString& InChar)
{
	for(INT i=0; i<UnlockableChars.Num(); i++)
	{
		if(UnlockableChars(i) == InChar)
		{
			return i;
		}
	}

	return INDEX_NONE;
}

/** Sets/unsets bit in CurrentStatus for the supplied character name. */
INT	UUTCustomChar_Data::SetCharLockedStatus(const FString& CharName, UBOOL bLocked, INT CurrentStatus)
{
	INT CharIndex = FindUnlockableCharIndex(UnlockableChars, CharName);
	if(CharIndex == INDEX_NONE || CharIndex >= 31)
	{
		return CurrentStatus;
	}
	else
	{
		// Make bit mask for this char.
#if !__INTEL_BYTE_ORDER__
		INT BitMask = (1 << (31 - CharIndex));
#else
		INT BitMask = (1 << CharIndex);
#endif

		// Unset bit if still locked
		if(bLocked)
		{
			CurrentStatus &= ~BitMask;
		}
		// Set bit if unlocked
		else
		{
			CurrentStatus |= BitMask;
		}

		return CurrentStatus;
	}
}

/** See if a particular character is unlocked.*/
UBOOL UUTCustomChar_Data::CharIsUnlocked(const FString& CharName, INT CurrentStatus)
{
	INT CharIndex = FindUnlockableCharIndex(UnlockableChars, CharName);
	if(CharIndex != INDEX_NONE || CharIndex >= 31)
	{
		// Make bit mask for this char.
#if !__INTEL_BYTE_ORDER__
		INT BitMask = (1 << (31 - CharIndex));
#else
		INT BitMask = (1 << CharIndex);
#endif

		// See if that bit is set in CurrentStatus
		if(CurrentStatus & BitMask)
		{
			return TRUE;
		}
		else
		{
			return FALSE;
		}
	}
	else
	{
		return FALSE;
	}
}
