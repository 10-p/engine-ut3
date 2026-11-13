//=============================================================================
// Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
// Confidential.
//=============================================================================
#include "UTGame.h"
#include "UTGameUIClasses.h"
#include "EngineAnimClasses.h"


IMPLEMENT_CLASS(UUTMissionInfo);
IMPLEMENT_CLASS(UUTUIScene_Campaign);
IMPLEMENT_CLASS(UUTUIScene_CMissionSelection);
IMPLEMENT_CLASS(UUTUIScene_CMissionBriefing);
IMPLEMENT_CLASS(UUTSeqObj_SPMission);
IMPLEMENT_CLASS(UUTSeqObj_SPRootMission);
IMPLEMENT_CLASS(UUTSeqAct_ServerTravel);
IMPLEMENT_CLASS(AUTMissionGRI);
IMPLEMENT_CLASS(AUTMissionPlayerController);
IMPLEMENT_CLASS(UUTSeqAct_TutorialMsg);
IMPLEMENT_CLASS(UUTSeqAct_TimedTutorialMsg);

/*=========================================================================================
  UTMissionInfo - The main Mission Database
  ========================================================================================= */

INT UUTMissionInfo::GetMissionIndex(INT MissionID)
{
	for (INT i=0; i<Missions.Num(); i++)
	{
		if ( Missions(i).MissionID == MissionID )
		{
			return i;
		}
	}
	return INDEX_NONE;
}

UBOOL UUTMissionInfo::GetMission(INT MissionID, FEMissionInformation &Mission)
{
	INT i = GetMissionIndex(MissionID);
	if (i!= INDEX_NONE)
	{
		Mission = Missions(i);
		return true;
	}
	return false;
}

/*=========================================================================================
  UTSeqObj_SPMission - This is the main object that holds information about the mission
  ========================================================================================= */


/**
 * Store off the index for later so once we know the new index we can adjust it.
 *
 * @param PropertyThatWillChange	The UProperty that is about to change
 */
void UUTSeqObj_SPMission::PreEditChange(UProperty* PropertyThatWillChange)
{
}

/**
 * Manage data as it changes.
 *
 * @param PropertyThatChanged	The UProperty that changed.
 */
void UUTSeqObj_SPMission::PostEditChange( class FEditPropertyChain& PropertyThatChanged )
{

	UProperty* Prop = PropertyThatChanged.GetActiveNode()->GetValue();
	UProperty* ParentProp = PropertyThatChanged.GetActiveMemberNode()->GetValue();

	if (Prop->GetName() == TEXT("bFirstMission") )	
	{
		// Only the root can be flagged as such
		bFirstMission = false;
	}

	// If something in the MissionInfo changed, update the various fields.
	else if ( ParentProp->GetName() == TEXT("Progression") )
	{
		// Remove mission links that are no longer needed.
		if ( OutputLinks.Num() > Progression.Num() )
		{
			OutputLinks.Remove(Progression.Num(), OutputLinks.Num() - Progression.Num());
		}

		if ( OutputLinks.Num() < Progression.Num() )
		{
			for (INT i=OutputLinks.Num(); i<Progression.Num(); i++)
			{
				OutputLinks.AddZeroed();
			}
		}

		for (INT i=0;i<Progression.Num(); i++)
		{
			switch( Progression(i).MissionResult)
			{
				case EMResult_Any : OutputLinks(i).LinkDesc = FString::Printf(TEXT("Any")); break;
				case EMResult_Won : OutputLinks(i).LinkDesc = FString::Printf(TEXT("Win")); break;
				case EMResult_Lost: OutputLinks(i).LinkDesc = FString::Printf(TEXT("Loss")); break;
			}
		}
	}
}

/** 
 * Custom Draw Code
 */
void UUTSeqObj_SPMission::DrawSeqObj(FCanvas* Canvas, UBOOL bSelected, UBOOL bMouseOver, INT MouseOverConnType, INT MouseOverConnIndex, FLOAT MouseOverTime)
{
	Super::DrawSeqObj(Canvas, bSelected, bMouseOver, MouseOverConnType, MouseOverConnIndex, MouseOverTime);
	if (bMouseOver)
	{
		FLOAT X = ObjPosX+1;
		FLOAT Y = ObjPosY + DrawHeight+3;
		FLOAT XL = 318;
		FLOAT YL = 0.0;

		FString MissionDescription = FString::Printf(TEXT("MissionID: %i"),MissionID);

		DrawStringWrapped( Canvas, false, X, Y, XL, YL, GEngine->SmallFont, *MissionDescription, FLinearColor::White);
		DrawTile(Canvas, X-1, Y-1, XL+2, YL+2, 0.0f,0.0f,0.0f,0.0f, FColor(255,255,64) );
		DrawTile(Canvas, X, Y, XL, YL, 0.0f,0.0f,0.0f,0.0f, FColor(64,64,64) );
		DrawStringWrapped( Canvas, true, X, Y, XL, YL, GEngine->SmallFont, *MissionDescription, FLinearColor::White);
	}
}


/*=========================================================================================
	AUTMissionGRI - The GRI for the mission game type
  ========================================================================================= */

void AUTMissionGRI::FillMissionList()
{

	USequence* FirstSequence = GWorld->GetGameSequence(0);
	if ( FirstSequence )
	{
		FullMissionList.Empty();
		TArray<USequenceObject*> Seqs;
		FirstSequence->FindSeqObjectsByClass(UUTSeqObj_SPMission::StaticClass(), Seqs, true);
		
		for (INT i=0; i<Seqs.Num(); i++)
		{
			UUTSeqObj_SPMission* Mission= Cast<UUTSeqObj_SPMission>(Seqs(i));
			if ( Mission )
			{
				FullMissionList.AddItem(Mission);
			}
		}
	}

}

void AUTMissionGRI::PlayBinkMovie(const FString &MovieToPlay)
{
	if( GFullScreenMovie )
	{
		if(GFullScreenMovie->GameThreadIsMoviePlaying(TEXT("")))
		{
			StopBinkMovie();
		}

		// Play movie and block on playback.
		GFullScreenMovie->GameThreadPlayMovie(MM_PlayOnceFromStream, *MovieToPlay);
		MovieThatIsPlaying = MovieToPlay;
	}

	bPlayingBinkMovie = TRUE;
}

void AUTMissionGRI::StopBinkMovie()
{
	if( GFullScreenMovie )
	{
		// Stop Movie
		GFullScreenMovie->GameThreadStopMovie();
	}
	bPlayingBinkMovie = FALSE;
}

void AUTMissionGRI::TickSpecial(FLOAT DeltaSeconds)
{
	Super::TickSpecial(DeltaSeconds);

	// call delegate if we stopped playing a movie
	if ( GFullScreenMovie && bWasPlayingBinkMovie )
	{
		bPlayingBinkMovie = GFullScreenMovie->GameThreadIsMoviePlaying(*MovieThatIsPlaying);
	}

	if (bWasPlayingBinkMovie != bPlayingBinkMovie)
	{
		if (!bPlayingBinkMovie)
		{
			if ( DELEGATE_IS_SET(OnBinkMovieFinished) )
			{
				delegateOnBinkMovieFinished();
			}
		}
	}

	bWasPlayingBinkMovie = bPlayingBinkMovie;
}



/*=========================================================================================
	UTSeqObj_SPRootMission - This is the first mission
  ========================================================================================= */

void UUTSeqObj_SPRootMission::OnCreated()
{
	Super::OnCreated();
	MissionInfo.MissionIndex = 0;
	ObjComment = FString::Printf(TEXT("From Menus"));	

}

/**
 * Manage data as it changes.
 *
 * @param PropertyThatChanged	The UProperty that changed.
 */
void UUTSeqObj_SPRootMission::PostEditChange( class FEditPropertyChain& PropertyThatChanged )
{

	UProperty* Prop = PropertyThatChanged.GetActiveNode()->GetValue();

	if ( Prop->GetName() == TEXT("MissionIndex") )	// Adjust all of the indicies
	{
		MissionInfo.MissionIndex = 0;
	}
	else if (Prop->GetName() == TEXT("bFirstMission") )	// Set this mission as the first
	{
		eventChangeItAll();
		bFirstMission = true;
		return;
	}



	Super::PostEditChange(PropertyThatChanged);

}

/*=========================================================================================
	UTSeqAct_ServerTravel - Allow Kismet to perform a server travel
  ========================================================================================= */

/**
 * Performs a server travel to a new map.
 */
void UUTSeqAct_ServerTravel::OnReceivedImpulse( class USequenceOp* ActivatorOp, INT InputLinkIndex )
{

	AWorldInfo* WorldInfo = GWorld->GetWorldInfo();

	if (WorldInfo && WorldInfo->NetMode < NM_Client && WorldInfo->Game)
	{
		FString FinalURL;
		FinalURL = FString::Printf(TEXT("%s?Difficulty=%i"),*TravelURL, WorldInfo->Game->GameDifficulty);
		WorldInfo->eventServerTravel(FinalURL,true);
	}
}

/*=========================================================================================
	UTMissionPlayerController - The PC
  ========================================================================================= */


UBOOL AUTMissionPlayerController::Tick( FLOAT DeltaTime, enum ELevelTick TickType )
{
	if ( (CameraStartPoint.DestGlobe && CameraStartPoint.DestGlobe->SkeletalMeshComponent) &&
			(CameraEndPoint.DestGlobe && CameraEndPoint.DestGlobe->SkeletalMeshComponent))	   
	{
		FVector BoneLoc; // = CameraTransitionPoint.DestGlobe->SkeletalMeshComponent->GetBoneLocation(CameraTransitionPoint.BoneName);

		if ( CameraTransitionState == ETS_Fly )
		{
			// We are flying Get where we are going to..

			FVector StartLoc;
			FVector EndLoc;
			FVector StartLook;
			FVector	EndLook;
			FVector StartTan;
			FVector EndTan;

			FLOAT CameraTransitionDuration;

 			if ( CameraStartPoint.BoneName != NAME_None )
			{
				BoneLoc = CameraStartPoint.DestGlobe->SkeletalMeshComponent->GetBoneLocation(CameraStartPoint.BoneName);
				StartTan = (BoneLoc - CameraStartPoint.DestGlobe->Location).SafeNormal();
				StartLoc = BoneLoc + (StartTan * CameraStartPoint.MapDist);
			}
			else
			{
				BoneLoc = CameraEndPoint.DestGlobe->SkeletalMeshComponent->GetBoneLocation(CameraStartPoint.BoneName);
				StartTan = (BoneLoc - CameraStartPoint.DestGlobe->Location).SafeNormal();
				StartLoc = BoneLoc + (StartTan * CameraPullBackDistance);
			}
			
			StartLook = (BoneLoc - StartLoc).SafeNormal();

			BoneLoc = CameraEndPoint.DestGlobe->SkeletalMeshComponent->GetBoneLocation(CameraEndPoint.BoneName);
			EndTan = (BoneLoc - CameraEndPoint.DestGlobe->Location).SafeNormal();
			EndLoc = BoneLoc + (EndTan * CameraEndPoint.MapDist);
			EndLook = (BoneLoc - EndLoc).SafeNormal();

			CameraTransitionDuration = CameraInTransitionDuration;
			StartTan = FVector(0,0,0);

			StartTan *= Tanmod;
			EndTan *= Tanmod;

			FLOAT Position = Clamp<FLOAT>( (1.0 - (CameraTransitionTime / CameraTransitionDuration)), 0.f, 1.f);
			FLOAT AdjPosition = CubicInterp<FLOAT>(0.f,0.f,1.f,0.f,Position);

			CameraLocation = CubicInterp(StartLoc, StartTan, EndLoc, EndTan, AdjPosition);

			FVector VCameraLookDir;
			VCameraLookDir = Lerp<FVector>(StartLook, EndLook, AdjPosition);
			CameraLook =  VCameraLookDir.Rotation();

			if ( CameraTransitionTime > 0.f )
			{
				CameraTransitionTime -= DeltaTime * GWorld->GetWorldInfo()->TimeDilation;
			}
			if (CameraTransitionTime <= 0.f)
			{
				eventCameraTransitionDone();
			}
		}
		else
		{
			BoneLoc = CameraEndPoint.DestGlobe->SkeletalMeshComponent->GetBoneLocation(CameraEndPoint.BoneName);
			FVector CamTan = (BoneLoc - CameraEndPoint.DestGlobe->Location).SafeNormal();
			CameraLocation = BoneLoc + (CamTan * CameraEndPoint.MapDist);
			CameraLook = (BoneLoc - CameraLocation).SafeNormal().Rotation();

		}
	}
	return Super::Tick(DeltaTime, TickType);
}

/*=========================================================================================
	UUTSeqAct_TutorialMsg
  ========================================================================================= */
ULocalPlayer* UUTSeqAct_TutorialMsg::GetFirstLocalPlayer()
{
	if ( GEngine )
	{
		for ( INT Idx = 0; Idx < GEngine->GamePlayers.Num(); Idx++ )
		{
			if ( GEngine->GamePlayers(Idx) )
			{
				return GEngine->GamePlayers(Idx);
			}
		}
	}

	return NULL;
}

UBOOL UUTSeqAct_TutorialMsg::UpdateOp(FLOAT deltaTime)
{
	return bFinished;
}


/*=========================================================================================
	UUTSeqAct_TimedTutorialMsg
  ========================================================================================= */
ULocalPlayer* UUTSeqAct_TimedTutorialMsg::GetFirstLocalPlayer()
{
	if ( GEngine )
	{
		for ( INT Idx = 0; Idx < GEngine->GamePlayers.Num(); Idx++ )
		{
			if ( GEngine->GamePlayers(Idx) )
			{
				return GEngine->GamePlayers(Idx);
			}
		}
	}

	return NULL;
}

UBOOL UUTSeqAct_TimedTutorialMsg::UpdateOp(FLOAT deltaTime)
{
	// Keep track of how long we've existed
	TimeSinceCreated += deltaTime;
	if( TimeSinceCreated >= Duration )
	{
		// Time to go away!  This will set bFinished to TRUE
		eventCloseSceneAndDie();
	}

	return bFinished;
}


/*=========================================================================================
	UTUIScene_CMissionSelection
  ========================================================================================= */

void UUTUIScene_CMissionSelection::Tick(FLOAT DeltaTime)
{
	Super::Tick(DeltaTime);

	// Update the Player Lists

	INT LblIndex=0;
	AWorldInfo* WI = GWorld->GetWorldInfo();
	if (WI && WI->GRI)
	{
		for ( INT i=0; i<WI->GRI->PRIArray.Num() && LblIndex <4 ;i++)
		{
			APlayerReplicationInfo* PRI = WI->GRI->PRIArray(i);
			if (PRI && !PRI->bOnlySpectator && !PRI->bBot)
			{
				PlayerLabels[LblIndex]->SetValue(PRI->GetPlayerAlias());
				if ( !PlayerLabels[LblIndex]->IsVisible() )
				{
					PlayerLabels[LblIndex]->eventSetVisibility(true);
				}

				if ( !PlayerReady[LblIndex]->IsVisible() )
				{
					PlayerReady[LblIndex]->eventSetVisibility(true);
				}
				
				if (PRI->bReadyToPlay)
				{
					PlayerReady[LblIndex]->Opacity = 1.0;
				}
				else
				{
					PlayerReady[LblIndex]->Opacity = 0.25;
				}
				LblIndex++;
			}
		}
	}

	if (GIsGame)
	{

		if ( PlayerBox )
		{
			if ( LblIndex <= 1 )
			{
				if ( PlayerBox->IsVisible() )
				{
					PlayerBox->eventSetVisibility(false);
				}
			}
			else
			{
				if ( PlayerBox->IsHidden() )
				{
					PlayerBox->eventSetVisibility(true);
				}
			}
		}


		for (INT i=LblIndex; i<4 ;i++)
		{
			if ( PlayerLabels[i]->IsVisible() )
			{
				PlayerLabels[i]->eventSetVisibility(false);
			}
		}
	}

}


/*=========================================================================================
	UTUIScene_CMissionBriefing
  ========================================================================================= */

void UUTUIScene_CMissionBriefing::Tick(FLOAT DeltaTime)
{
	if (!bFinalStage)
	{
		AWorldInfo* WI = GWorld->GetWorldInfo();
		if (WI)
		{
			AUTGameReplicationInfo* UTGRI = Cast<AUTGameReplicationInfo>(WI->GRI);
			if ( UTGRI )
			{
				AUTMissionGRI* MGRI = Cast<AUTMissionGRI>(UTGRI);
				if (!MGRI)
				{
					if ( UTGRI->CharStatus.Num() <= 0)
					{
						if( !StartGameButton->IsVisible() )
						{
							// Start button is becoming visible!
							eventMissionReadyToStart();
						}
						StartGameButton->eventSetVisibility(true);
						LoadingLabel->eventSetVisibility(false);
						LoadingImage->eventSetVisibility(false);
						LoadingLogo->eventSetVisibility(false);
					}
				}
			}
		}
	}

	if ( GIsGame )
	{
		if ( ObjectiveDisplayIndex>=0 && FinalMission.Objectives.Num() > 0 )
		{
			ObjectiveTimer -= DeltaTime;
			if ( ObjectiveTimer <= 0.0f )
			{
				eventNextObjective();
			}
		}

		if ( LoadingImage && LoadingImage->IsVisible() )
		{
			FRotator R = LoadingImage->Rotation.Rotation;
			R.Yaw += appTrunc(65535.0 * DeltaTime);
			LoadingImage->Rotation.Rotation = R;
			LoadingImage->UpdateRotationMatrix();
		}

	}

	INT LblIndex=0;
	AWorldInfo* WI = GWorld->GetWorldInfo();
	if (WI && WI->GRI)
	{
		for ( INT i=0; i<WI->GRI->PRIArray.Num() && LblIndex <4 ;i++)
		{
			APlayerReplicationInfo* PRI = WI->GRI->PRIArray(i);
			if (PRI && !PRI->bOnlySpectator && !PRI->bBot)
			{
				PlayerLabels[LblIndex]->SetValue(PRI->GetPlayerAlias());
				if ( !PlayerLabels[LblIndex]->IsVisible() )
				{
					PlayerLabels[LblIndex]->eventSetVisibility(true);
				}

				if ( !PlayerReady[LblIndex]->IsVisible() )
				{
					PlayerReady[LblIndex]->eventSetVisibility(true);
				}
				
				if (PRI->bReadyToPlay)
				{
					PlayerReady[LblIndex]->Opacity = 1.0;
				}
				else
				{
					PlayerReady[LblIndex]->Opacity = 0.25;
				}
				LblIndex++;
			}
		}
	}

	if (GIsGame)
	{

		if ( PlayerBox )
		{
			if ( LblIndex <= 1 )
			{
				if ( PlayerBox->IsVisible() )
				{
					PlayerBox->eventSetVisibility(false);
				}
			}
			else
			{
				if ( PlayerBox->IsHidden() )
				{
					PlayerBox->eventSetVisibility(true);
				}
			}
		}


		for (INT i=LblIndex; i<4 ;i++)
		{
			if ( PlayerLabels[i]->IsVisible() )
			{
				PlayerLabels[i]->eventSetVisibility(false);
			}
		}
	}

	Super::Tick(DeltaTime);

}
