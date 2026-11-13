//=============================================================================
// Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
// Confidential.
//=============================================================================

#include "UTGame.h"
#include "UTGameOnslaughtClasses.h"
#include "UTGameVehicleClasses.h"
#include "UnPath.h"


IMPLEMENT_CLASS(AUTOnslaughtObjective);
IMPLEMENT_CLASS(AUTOnslaughtPanelNode);
IMPLEMENT_CLASS(AUTOnslaughtPowernode);
IMPLEMENT_CLASS(AUTOnslaughtPowerCore);
IMPLEMENT_CLASS(AUTOnslaughtNodeObjective);
IMPLEMENT_CLASS(AUTVehicleFactory);
IMPLEMENT_CLASS(AUTOnslaughtFlag);
IMPLEMENT_CLASS(AUTEmit_OrbLinkEffect);
IMPLEMENT_CLASS(AUTOnslaughtGodBeam);
IMPLEMENT_CLASS(ULinkRenderingComponent);
IMPLEMENT_CLASS(UUTOnslaughtMapInfo);
IMPLEMENT_CLASS(AUTOnslaughtMiningRobot);
IMPLEMENT_CLASS(AUTOnslaughtNodeEnhancement);
IMPLEMENT_CLASS(UUTCustomLinkSetup);
IMPLEMENT_CLASS(AUTOnslaughtFlagBase);

UBOOL AUTOnslaughtFlag::ShouldHideActor(FVector CameraLocation)
{
	return (Location - CameraLocation).SizeSquared() < Square(OrbMinViewDist);
}

void AUTOnslaughtFlag::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);

	if ( Holder && (WorldInfo->TimeSeconds - LastUsefulTime > MaxHoldTime) )
	{
		eventOrbUnused();
	}

	// update god beam position
	if ( MyGodBeam )
	{
		AActor *DesiredBase = (Base && Base->GetAPawn()) ? Base : this;
		if ( MyGodBeam->Base != DesiredBase )
		{
			GWorld->FarMoveActor(MyGodBeam,Location,0,1,0);
			MyGodBeam->SetBase(Base);
			MyGodBeam->NodeBeamEffect->SetHiddenGame( Base && Base->GetAPawn() && Base->GetAPawn()->IsHumanControlled() && Base->GetAPawn()->IsLocallyControlled() );
		}
		MyGodBeam->SetRotation(FRotator(0,0,0));
	}

	// make attachment to pawn springy
	if (WorldInfo->NetMode != NM_DedicatedServer && Mesh && (WorldInfo->TimeSeconds - Mesh->LastRenderTime < 0.2f) )
	{
		Mesh->Scale = bHome ? HomeOrbScale : NormalOrbScale;
		if ( Base && Base->GetAPawn() )
		{
			AVehicle* HolderVehicle = Base->GetAPawn()->DrivenVehicle;
			if ( HolderVehicle && HolderVehicle->IsHumanControlled() && HolderVehicle->IsLocallyControlled() )
			{
				// make smaller if holder is on hoverboard
				Mesh->Scale = HoverboardOrbScale;
			}

			// figure out where the mesh should be now
			FVector OldMeshLocation = Mesh->LocalToWorld.GetOrigin() - Location + OldLocation;
			FVector Diff = Location - OldMeshLocation;
			FVector NewMeshLocation = OldMeshLocation + Diff.SafeNormal() * Diff.Size() * DeltaSeconds;
			// determine the translation needed to get it there
			Mesh->Translation = WorldToLocal().TransformFVector(NewMeshLocation);
			// if the translation is too large, clamp it
			if (Mesh->Translation.Size() > MaxSpringDistance)
			{
				Mesh->Translation = MaxSpringDistance * Mesh->Translation.SafeNormal();
			}
		}
		else
		{
			if (!Mesh->Translation.IsZero())
			{
				// quickly translate back to zero
				if (Mesh->Translation.Size() < MaxSpringDistance * DeltaSeconds)
				{
					Mesh->Translation = FVector(0.f, 0.f, 0.f);
				}
				else
				{
					Mesh->Translation -= Mesh->Translation.UnsafeNormal() * (MaxSpringDistance * DeltaSeconds);
				}
			}
		}

		// apply Mesh transforms to effect as well
		if (FlagEffectComp != NULL && (FlagEffectComp->Translation != Mesh->Translation || FlagEffectComp->Scale != Mesh->Scale))
		{
			FlagEffectComp->Translation = Mesh->Translation;
			FlagEffectComp->Scale = Mesh->Scale;
			FlagEffectComp->BeginDeferredUpdateTransform();
		}

		// Rotate
		Mesh->Rotation += RotationRate * DeltaSeconds;
		Mesh->BeginDeferredUpdateTransform();
	}
	OldLocation = Location;
}

UBOOL AUTOnslaughtFlagBase::ReachedBy(APawn* P, const FVector& TestPosition, const FVector& Dest)
{
	// if no flag, then don't need to touch
	UBOOL bOldMustTouchToReach = bMustTouchToReach;
	bMustTouchToReach = (bOldMustTouchToReach && myFlag != NULL && myFlag->bHome);
	UBOOL bResult = Super::ReachedBy(P, TestPosition, Dest);
	bMustTouchToReach = bOldMustTouchToReach;
	return bResult;
}

void AUTEmit_OrbLinkEffect::TickSpecial(FLOAT DeltaTime)
{
	Super::TickSpecial(DeltaTime);

	AUTOnslaughtFlag* Flag = Cast<AUTOnslaughtFlag>(Base);
	if (Flag != NULL && Flag->Mesh != NULL)
	{
		GWorld->FarMoveActor(this, Flag->Location + (FRotationMatrix(Flag->Rotation).TransformFVector(Flag->Mesh->Translation)), FALSE, FALSE, TRUE);
	}
}

/** @return the optimal location to fire weapons at this actor */
FVector AUTOnslaughtPowernode::GetTargetLocation(AActor* RequestedBy, UBOOL bRequestAlternateLoc) const
{
	if (bRequestAlternateLoc)
	{
		return Location;
	}
	else
	{
		return (EnergySphereCollision != NULL) ? EnergySphereCollision->LocalToWorld.GetOrigin() : Location;
	}
}

FVector AUTOnslaughtPowerCore::GetTargetLocation(AActor* RequestedBy, UBOOL bRequestAlternateLoc) const
{
	FVector TargetLocation = Super::GetTargetLocation(RequestedBy, bRequestAlternateLoc);
	if (bRequestAlternateLoc)
	{
		TargetLocation += AlternateTargetLocOffset;
	}
	return TargetLocation;
}

UBOOL AUTOnslaughtNodeObjective::ProscribePathTo(ANavigationPoint* Nav, AScout* Scout)
{
	// auto-proscribe paths to nearby nodes that are never active simultaneously in a link setup
	AUTOnslaughtNodeObjective* OtherNode = Cast<AUTOnslaughtNodeObjective>(Nav);
	if (OtherNode != NULL && (OtherNode->Location - Location).Size() < Scout->GetSize(FName(TEXT("Human"),FNAME_Find)).X * 2.0f)
	{
		UUTOnslaughtMapInfo* MapInfo = Cast<UUTOnslaughtMapInfo>(WorldInfo->GetMapInfo());
		if (MapInfo != NULL && MapInfo->LinkSetups.Num() > 0)
		{
			UBOOL bBothNodesAreActive = FALSE;
			for (INT i = 0; i < MapInfo->LinkSetups.Num(); i++)
			{
				UBOOL bThisNodeIsActive = FALSE, bOtherNodeIsActive = FALSE;
				// check node links and standalone nodes for presence of the two nodes we're testing
				for (INT j = 0; j < MapInfo->LinkSetups(i).NodeLinks.Num(); j++)
				{
					if (MapInfo->LinkSetups(i).NodeLinks(j).FromNode == this || MapInfo->LinkSetups(i).NodeLinks(j).ToNode == this)
					{
						bThisNodeIsActive = TRUE;
					}
					else if (MapInfo->LinkSetups(i).NodeLinks(j).FromNode == OtherNode || MapInfo->LinkSetups(i).NodeLinks(j).ToNode == OtherNode)
					{
						bOtherNodeIsActive = TRUE;
					}
				}
				if (MapInfo->LinkSetups(i).StandaloneNodes.ContainsItem(this))
				{
					bThisNodeIsActive = TRUE;
				}
				if (MapInfo->LinkSetups(i).StandaloneNodes.ContainsItem(OtherNode))
				{
					bOtherNodeIsActive = TRUE;
				}

				bBothNodesAreActive = (bThisNodeIsActive && bOtherNodeIsActive);
				if (bBothNodesAreActive)
				{
					break;
				}
			}
			if (!bBothNodesAreActive)
			{
				// proscribe the path
				UReachSpec* NewSpec = ConstructObject<UReachSpec>(UProscribedReachSpec::StaticClass(),GetOuter(),NAME_None);
				NewSpec->Start = this;
				NewSpec->End = Nav;
				NewSpec->Distance = appTrunc((Location - Nav->Location).Size());
				PathList.AddItem(NewSpec);
				return TRUE;
			}
		}
	}

	return Super::ProscribePathTo(Nav, Scout);
}

void AUTOnslaughtPowernode::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);

	if (WorldInfo->NetMode != NM_DedicatedServer && GWorld->GetWorldInfo()->TimeSeconds - LastRenderTime < 0.2f)
	{
		// rotate energy sphere and spinner mesh
		const INT RotationChange = Max<INT>(1, appTrunc(DeltaSeconds * YawRotationRate));
		if (EnergySphere != NULL && !EnergySphere->HiddenGame)
		{
			EnergySphere->Rotation.Yaw += RotationChange;
			// this is just visual, so we don't need to update it immediately
			EnergySphere->BeginDeferredReattach();
		}
		if (NodeBaseSpinner != NULL)
		{
			NodeBaseSpinner->Rotation.Yaw += RotationChange;
			NodeBaseSpinner->BeginDeferredReattach();
		}
		if (FlagLinkEffect != NULL)
		{
			const INT StraightYaw = (Location - FlagLinkEffect->Location).Rotation().Yaw;
			const INT DeltaYaw = StraightYaw - FlagLinkEffect->Rotation.Yaw;
			/* RIGHT CURVE */
			if(DeltaYaw != 8192)
			{
				FRotator NewRot = FlagLinkEffect->Rotation;
				NewRot.Yaw = StraightYaw + 8192;
				FlagLinkEffect->ParticleSystemComponent->Rotation = NewRot;
				FlagLinkEffect->ParticleSystemComponent->BeginDeferredUpdateTransform();
			}			
			/* Dead Straight*/ // Left commented for testing if needed since straight lines are nice and easy to see visually.
			/*
			if(DeltaYaw != 0)
			{
				FRotator NewRot = FlagLinkEffect->Rotation;
				NewRot.Yaw = StraightYaw;
				FlagLinkEffect->ParticleSystemComponent->Rotation = NewRot;
				FlagLinkEffect->ParticleSystemComponent->BeginDeferredUpdateTransform();
			}
			*/
		}
	}
}


void AUTOnslaughtPowerCore::TickSpecial(FLOAT DeltaTime)
{
	Super::TickSpecial(DeltaTime);

	if (WorldInfo->NetMode != NM_DedicatedServer && BaseMesh != NULL)
	{
		// only rotate if not rendered if local player is nearby
		UBOOL bAlwaysAnimate = FALSE;
		for( INT iPlayers=0; iPlayers<GEngine->GamePlayers.Num(); iPlayers++ )
		{
			if ( GEngine->GamePlayers(iPlayers) && GEngine->GamePlayers(iPlayers)->Actor && GEngine->GamePlayers(iPlayers)->Actor->ViewTarget 
				&& ((GEngine->GamePlayers(iPlayers)->Actor->ViewTarget->Location - Location).SizeSquared() < 9000000.f) )
			{
				bAlwaysAnimate = TRUE;
				break;
			}
		}
		BaseMesh->bUpdateSkelWhenNotRendered = bAlwaysAnimate;
		BaseMesh->bIgnoreControllersWhenNotRendered = !bAlwaysAnimate;

		FLOAT MaxEnergyEffectDistSquared = Square(MaxEnergyEffectDist);
		for (INT i = 0; i < ARRAY_COUNT(EnergyEffects); i++)
		{
			if (EnergyEffects[i].Effect != NULL && !EnergyEffects[i].Effect->HiddenGame)
			{
				for (INT j = 0; j < 2; j++)
				{
					if (EnergyEffects[i].CurrentEndPointBones[j] != NAME_None)
					{
						FVector BoneLoc = BaseMesh->GetBoneLocation(EnergyEffects[i].CurrentEndPointBones[j]);
						if ((BoneLoc - EnergyEffects[i].Effect->GetOrigin()).SizeSquared2D() > MaxEnergyEffectDistSquared)
						{
							// too far away, clear it
							EnergyEffects[i].CurrentEndPointBones[j] = NAME_None;
						}
						else
						{
							// update endpoint location
							EnergyEffects[i].Effect->SetVectorParameter(EnergyEndPointParameterNames[j], BoneLoc);
						}
					}
					if (EnergyEffects[i].CurrentEndPointBones[j] == NAME_None)
					{
						// choose a new bone for the endpoint by picking a random location on the powercore sphere that's close to the effect start location
						FVector BoneLoc;
						FVector TestLocation = EnergyEffects[i].Effect->GetOrigin() + (EnergyEffects[i].Effect->LocalToWorld.GetAxis(0) * -50.f) +
												(EnergyEffects[i].Effect->LocalToWorld.GetAxis(1) * (MaxEnergyEffectDist * appFrand())) +
												FVector(0.f, 0.f, (-MaxEnergyEffectDist * 0.5f) + (1.5f * MaxEnergyEffectDist * appFrand()));
						EnergyEffects[i].CurrentEndPointBones[j] = BaseMesh->FindClosestBone(TestLocation, &BoneLoc);
						// don't let both beams target the same bone and don't let a beam target a bone that doesn't have the correct prefix
						if ( EnergyEffects[i].CurrentEndPointBones[j] == EnergyEffects[i].CurrentEndPointBones[1 - j] ||
							(EnergyEndPointBonePrefix.Len() > 0 && !EnergyEffects[i].CurrentEndPointBones[j].ToString().StartsWith(EnergyEndPointBonePrefix)) )
						{
							EnergyEffects[i].CurrentEndPointBones[j] = NAME_None;
						}
						else if (EnergyEffects[i].CurrentEndPointBones[j] != NAME_None)
						{
							EnergyEffects[i].Effect->SetVectorParameter(EnergyEndPointParameterNames[j], BoneLoc);
						}
					}
				}
			}
		}
	}
}
						

void ULinkRenderingComponent::UpdateBounds()
{
	FBox BoundingBox(0);

	AUTOnslaughtNodeObjective *node = Cast<AUTOnslaughtNodeObjective>(Owner);
	if ( node )
	{
		BoundingBox += node->Location;

		for (INT i=0; i<UCONST_MAXNUMLINKS; i++)
		{
			if ( node->LinkedNodes[i] )
				BoundingBox += node->LinkedNodes[i]->Location;
		}
	}
	Bounds = FBoxSphereBounds(BoundingBox);
}

static void DrawLineArrow(FPrimitiveDrawInterface* PDI,const FVector &start,const FVector &end,const FColor &color,FLOAT mag)
{
	// draw a pretty arrow
	FVector dir = end - start;
	FLOAT dirMag = dir.Size();
	dir /= dirMag;
	FMatrix arrowTM = FMatrix::Identity;
	arrowTM.SetOrigin(start);
	FVector YAxis, ZAxis;
	dir.FindBestAxisVectors(YAxis,ZAxis);
	arrowTM.SetAxis(0,dir);
	arrowTM.SetAxis(1,YAxis);
	arrowTM.SetAxis(2,ZAxis);
	DrawDirectionalArrow(PDI,arrowTM,color,dirMag,mag,SDPG_World);
}

void ULinkRenderingComponent::Render(const FSceneView* View,FPrimitiveDrawInterface* PDI)
{
#if GEMINI_TODO
	if (Context.View &&	!(View->Family->ShowFlags & SHOW_Paths) )
#endif
	{
		// draw node links - only if not rendering paths
		AUTOnslaughtNodeObjective *node = Cast<AUTOnslaughtNodeObjective>(Owner);
		if ( node )
		{
			for (INT i=0; i<UCONST_MAXNUMLINKS; i++)
			{
				if ( node->LinkedNodes[i] != NULL )
					DrawLineArrow(PDI,node->Location,node->LinkedNodes[i]->Location,FColor(255,0,255,0),8.f);
			}
		}
	}
}

void UUTOnslaughtMapInfo::PostEditChange(UProperty* PropertyThatChanged)
{
	// save the link setup if the user clicks the bSaveSetupToIni checkbox
	// hacky - ideally we'd have a menu item or something, but the editor isn't extendable that way from game-specific code
	if (PropertyThatChanged != NULL && PropertyThatChanged->GetFName() == FName(TEXT("bSaveSetupToIni")))
	{
		GEngine->Exec(TEXT("SAVELINKSETUP"), *GLog);

		bSaveSetupToIni = FALSE;
		GCallbackEvent->Send(CALLBACK_RefreshPropertyWindows);
	}

	// make sure no two setups are named the same
	for (INT i = 0; i < LinkSetups.Num(); i++)
	{
		for (INT j = i + 1; j < LinkSetups.Num(); j++)
		{
			if (LinkSetups(i).SetupName == LinkSetups(j).SetupName)
			{
				LinkSetups(j).SetupName = FName(*(LinkSetups(j).SetupName.ToString() + TEXT("_Dup")));
			}
		}
	}

	// find the current preview link setup index
	INT SetupIndex = INDEX_NONE;
	for (INT i = 0; i < LinkSetups.Num(); i++)
	{
		if (LinkSetups(i).SetupName == EditorPreviewSetup)
		{
			SetupIndex = i;
			break;
		}
	}

	for (FActorIterator It; It; ++It)
	{
		if (!bEnableEditorPreview || SetupIndex == INDEX_NONE)
		{
			// if we're not previewing a link setup, don't hide anything
			It->bHiddenEdCustom = FALSE;
		}
		else if (LinkSetups(SetupIndex).DeactivatedActors.ContainsItem(*It) || LinkSetups(SetupIndex).DeactivatedGroups.ContainsItem(It->Group))
		{
			// this actor is deactivated, so hide it
			It->bHiddenEdCustom = TRUE;
		}
		else if (It->IsA(AUTOnslaughtNodeObjective::StaticClass()))
		{
			// hide the node if not standalone and no links reference it
			It->bHiddenEdCustom = TRUE;
			if (LinkSetups(SetupIndex).StandaloneNodes.ContainsItem((AUTOnslaughtNodeObjective*)*It))
			{
				It->bHiddenEdCustom = FALSE;
			}
			else
			{
				for (INT i = 0; i < LinkSetups(SetupIndex).NodeLinks.Num(); i++)
				{
					if (LinkSetups(SetupIndex).NodeLinks(i).FromNode == *It || LinkSetups(SetupIndex).NodeLinks(i).ToNode == *It)
					{
						It->bHiddenEdCustom = FALSE;
						break;
					}
				}
			}
		}
		else
		{
			// this actor is active in this link setup
			It->bHiddenEdCustom = FALSE;
		}
	}

	// update all components so the changes to bHiddenEdCustom take effect
	GWorld->UpdateComponents(FALSE);

	Super::PostEditChange(PropertyThatChanged);
}

void UUTOnslaughtMapInfo::CheckForErrors()
{
	Super::CheckForErrors();

	// verify that the link setups affect valid actors
	for (INT i = 0; i < LinkSetups.Num(); i++)
	{
		for (INT j = 0; j < LinkSetups(i).DeactivatedActors.Num(); j++)
		{
			if (LinkSetups(i).DeactivatedActors(j) != NULL && LinkSetups(i).DeactivatedActors(j)->bStatic)
			{
				GWarn->MapCheck_Add(MCTYPE_ERROR, GetOuter(), *FString::Printf(TEXT("Link Setup '%s' contains static actor '%s' in its DeactivatedActors list"), *LinkSetups(i).SetupName.ToString(), *LinkSetups(i).DeactivatedActors(j)->GetName()));
			}
		}

		for (INT j = 0; j < LinkSetups(i).ActivatedActors.Num(); j++)
		{
			if (LinkSetups(i).ActivatedActors(j) != NULL && LinkSetups(i).ActivatedActors(j)->bStatic)
			{
				GWarn->MapCheck_Add(MCTYPE_ERROR, GetOuter(), *FString::Printf(TEXT("Link Setup '%s' contains static actor '%s' in its ActivatedActors list"), *LinkSetups(i).SetupName.ToString(), *LinkSetups(i).ActivatedActors(j)->GetName()));
			}
		}
	}
}

/** saves the passed in setup to an .ini file of the same name as the current map */
void UUTOnslaughtMapInfo::SaveLinkSetupToIni(FName SetupName)
{
	for (INT i = 0; i < LinkSetups.Num(); i++)
	{
		if (LinkSetups(i).SetupName == SetupName)
		{
			UUTCustomLinkSetup* CustomSetup = ConstructObject<UUTCustomLinkSetup>(UUTCustomLinkSetup::StaticClass(), INVALID_OBJECT, SetupName);
			CustomSetup->TheLinkSetup = LinkSetups(i);
			CustomSetup->SaveLinkSetup();
		}
	}
}

/** finds and loads the link setup of this object's name from the map's .ini
 * @return whether setup was successfully found and loaded
 */
UUTCustomLinkSetup* UUTCustomLinkSetup::LoadLinkSetup(FName SetupName)
{
	FString Filename = (appGameConfigDir() + GWorld->GetOutermost()->GetName()) + TEXT(".ini");

	TArray<FString> Values;
	if (GConfig->GetSection(*FString::Printf(TEXT("%s %s"), *SetupName.ToString(), *GetClass()->GetName()), Values, *Filename))
	{
		// load the object
		UUTCustomLinkSetup* CustomSetup = ConstructObject<UUTCustomLinkSetup>(UUTCustomLinkSetup::StaticClass(), INVALID_OBJECT, SetupName);
		CustomSetup->LoadConfig(NULL, *Filename);

		// strip out any '.' so that we can be sure the import code won't attempt to load anything
		CustomSetup->SavedText.ReplaceInline(TEXT("."), TEXT(""));

		// import the saved text into the link setup
		UStructProperty* LinkSetupProp = FindField<UStructProperty>(GetClass(), TEXT("TheLinkSetup"));
		checkSlow(LinkSetupProp != NULL);
		checkSlow(LinkSetupProp->ArrayDim == 1);
		LinkSetupProp->ImportText(*CustomSetup->SavedText, (BYTE*)CustomSetup + LinkSetupProp->Offset, 0, NULL);

		return CustomSetup;
	}
	else
	{
		return NULL;
	}
}

/** saves the link setup to a section of this object's name in the current map's .ini */
void UUTCustomLinkSetup::SaveLinkSetup()
{
	// export the link setup into our saved text buffer
	UStructProperty* LinkSetupProp = FindField<UStructProperty>(GetClass(), TEXT("TheLinkSetup"));
	checkSlow(LinkSetupProp != NULL);
	// we pass GWorld as Parent so that level actors are exported as unqualified names, which prevents the possibility of the import code attempting
	// to load a different level in the case of the user using the link setup with the wrong level
	LinkSetupProp->ExportText(0, SavedText, (BYTE*)this, (BYTE*)GetClass()->GetDefaultObject() + LinkSetupProp->Offset, GWorld, PPF_ExportsNotFullyQualified);

	SaveConfig(0, *(appGameConfigDir() + GWorld->GetOutermost()->GetName() + TEXT(".ini")));
}

/**
Hook to allow actors to render HUD overlays for themselves.
Assumes that appropriate font has already been set
*/
void AUTOnslaughtFlag::NativePostRenderFor(APlayerController *PC, UCanvas *Canvas, FVector CameraPosition, FVector CameraDir)
{
	// pictograph if pawn is touching enemy orb
	if ( !bHome && PC && PC->Pawn && !PC->Pawn->GetAVehicle() && WorldInfo->GRI && !WorldInfo->GRI->OnSameTeam(this, PC)
		&& ((Location - PC->Pawn->Location).SizeSquared() < UsePictographDistSq)  )
	{
		// check if actually touching
		for( INT i=0; i<Touching.Num(); i++ )
		{
			if ( Touching(i) == PC->Pawn )
			{
				eventDrawUsePictograph(PC, Canvas);
				break;
			}
		}
	}

	// no beacon while held or behind player
	if ( !HolderPRI && ((CameraDir | (Location - CameraPosition)) > 0.f) )
	{
		if ( WorldInfo->GRI && WorldInfo->GRI->OnSameTeam(this, PC) )
		{
			eventPostRenderFor(PC, Canvas, CameraPosition, CameraDir);
		}
		else if ( RemainingDropTime > 0.f )
		{
			ULocalPlayer *MyLocalPlayer = PC ? Cast<ULocalPlayer>(PC->Player) : NULL;
			if ( MyLocalPlayer && MyLocalPlayer->GetActorVisibility(this) )
			{
				eventPostRenderFor(PC, Canvas, CameraPosition, CameraDir);
			}
		}
	}
}

/**
Hook to allow actors to render HUD overlays for themselves.
Assumes that appropriate font has already been set
*/
void AUTOnslaughtObjective::NativePostRenderFor(APlayerController *PC, UCanvas *Canvas, FVector CameraPosition, FVector CameraDir)
{
	// no beacon while held or behind player
	if ( (CameraDir | (Location - CameraPosition)) > 0.f ) 
	{
		AUTPlayerController *UTPC = Cast<AUTPlayerController>(PC);
		if ( !UTPC || !IsKeyBeaconObjective(UTPC) )
		{
			// if not key objective, only postrender if visible
			ULocalPlayer *MyLocalPlayer = PC ? Cast<ULocalPlayer>(PC->Player) : NULL;
			if ( !MyLocalPlayer 
				|| (!bPostRenderIfNotVisible && !MyLocalPlayer->GetActorVisibility(this)) )
			{
				return;
			}
			// only draw objectives that aren't currently relevant if very close as well as visible
			FLOAT DistSq = (CameraPosition - Location).SizeSquared();

			if ( Square(PC->LODDistanceFactor) * DistSq > Square(MaxBeaconDistance) )
			{
				return;
			}
		}
		eventPostRenderFor(PC, Canvas, CameraPosition, CameraDir);
	}
}


BYTE AUTOnslaughtMiningRobot::GetTeamNum()
{
	return ControllingNode ? ControllingNode->DefenderTeamIndex : 255;
}

BYTE AUTOnslaughtNodeEnhancement::GetTeamNum()
{
	return ControllingNode ? ControllingNode->GetTeamNum() : 255;
}

BYTE AUTOnslaughtFlag::GetTeamNum()
{
	if ( !Team && (Role == ROLE_Authority) )
	{
		eventSetOrbTeam();
	}
	return Team ? Team->TeamIndex : 255;
}

UBOOL AUTOnslaughtObjective::IsKeyBeaconObjective(AUTPlayerController *PC)
{
	return PC && (this == PC->LastAutoObjective);
}

