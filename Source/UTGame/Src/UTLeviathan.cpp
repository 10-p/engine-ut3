/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
#include "UTGame.h"
#include "EngineAnimClasses.h"
#include "UTGameVehicleClasses.h"
#include "UTGameAnimationClasses.h"

IMPLEMENT_CLASS(AUTVehicle_Leviathan);

FVector AUTVehicle_Leviathan::GetTargetLocation(AActor* RequestedBy, UBOOL bRequestAlternateLoc) const
{
	if ( !RequestedBy )
		return Super::GetTargetLocation();

	const INT NearestTurret = CheckActiveTurret(RequestedBy->Location, 0.f);

	if ( NearestTurret >= 0 )
	{
		return TurretCollision[NearestTurret]->LocalToWorld.GetOrigin() + FVector(0.f, 0.f, 45.f);
	}
	else
	{
		return Super::GetTargetLocation();
	}
}


INT AUTVehicle_Leviathan::CheckActiveTurret(FVector HitLocation, FLOAT MaxDist) const
{
	INT MinIndex = -1;
	FLOAT MinDistSq = 0.f;
	for ( INT i=0; i<4; i++ )
	{
		if ( TurretAlive(i) )
		{
			FLOAT DistSq = (HitLocation - TurretCollision[i]->LocalToWorld.GetOrigin()).SizeSquared();
			if (MinIndex==-1 || DistSq < MinDistSq)
			{
				MinDistSq = DistSq;
				MinIndex = i;
			}
		}
	}

	if ( MaxDist <= 0.f || MinDistSq < MaxDist*MaxDist )
	{
		return MinIndex;
	}

	return -1;
}

UBOOL AUTVehicle_Leviathan::TurretAlive(INT TurretIndex) const
{
	switch (TurretIndex)
	{
		case 0:	return LFTurretHealth>0;
		case 1:	return RFTurretHealth>0;
		case 2:	return LRTurretHealth>0;
		case 3:	return RRTurretHealth>0;
	}
	return FALSE;
}

void AUTVehicle_Leviathan::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);

	if ( bDeadVehicle )
		return;

	// Play shaking camera anim on nearby local PCs

	for(INT i=0; i<GEngine->GamePlayers.Num(); i++)
	{
		ULocalPlayer* LP = GEngine->GamePlayers(i);
		if( LP && 
			LP->Actor && 
			LP->Actor->ViewTarget && 
			!LP->Actor->ViewTarget->GetAVehicle() )
		{
			AUTPlayerController* UTPC = Cast<AUTPlayerController>(LP->Actor);
			if(UTPC && UTPC->CameraAnimPlayer)
			{
				// Have scale that drops off from 1 to 0
				FLOAT RumbleScale = 1.f - ((LP->Actor->ViewTarget->Location - Location).Size()/RumbleRange);

				// If less than zero - we are out of range - make sure anim is stopped
				if(RumbleScale < 0.f || Velocity.SizeSquared() < (10.f * 10.f))
				{
					if(UTPC->CameraAnimPlayer->CamAnim == RumbleCameraAnim && !UTPC->CameraAnimPlayer->bFinished && !UTPC->CameraAnimPlayer->bBlendingOut)
					{
						UTPC->CameraAnimPlayer->Stop(FALSE);
					}
				}
				// Greater than zero - within range
				else
				{
					// Make sure anim is going
					if(UTPC->CameraAnimPlayer->CamAnim == NULL || UTPC->CameraAnimPlayer->bFinished)
					{
						UTPC->CameraAnimPlayer->Play(RumbleCameraAnim, UTPC, 1.f, 1.f, 0.5f, 0.5f, TRUE, TRUE);
					}

					// If playing leviathan rumble, update scale
					if(UTPC->CameraAnimPlayer->CamAnim == RumbleCameraAnim && !UTPC->CameraAnimPlayer->bFinished)
					{
						UTPC->CameraAnimPlayer->PlayScale = RumbleScale;
					}
				}
			}
		}
	}
}

/**
 * Handle Processing the different turrets depending on the mode 
 */

void AUTVehicle_Leviathan::ApplyWeaponRotation(INT SeatIndex, FRotator NewRotation)
{
	Super::ApplyWeaponRotation(SeatIndex,NewRotation);
	
	FRotator DriverRot, MainRot, WeapRot;

	if (SeatIndex == 0 && Weapon)
	{
		if (DeployedState != EDS_Deployed || !Weapon->eventIsFiring())
		{
			WeapRot = SeatWeaponRotation(SeatIndex,MainRot,TRUE);

			if (DeployedState == EDS_Undeployed)
			{
				DriverRot = WeapRot;
				MainRot = Rotation;
			}
			else if (DeployedState == EDS_Deployed)
			{
				MainRot = WeapRot;
				DriverRot = Rotation;
			}
			else
			{
				MainRot = Rotation;
				DriverRot = Rotation;
			}

			if(bFreezeMainGunRotation)
			{
				bFreezeMainGunRotation = FALSE;
				bNetDirty = TRUE;
			}

			if( CachedTurrets[0] != NULL ) { CachedTurrets[0]->DesiredBoneRotation = DriverRot; }
			if( CachedTurrets[1] != NULL ) { CachedTurrets[1]->DesiredBoneRotation = DriverRot; }
			if( CachedTurrets[2] != NULL ) { CachedTurrets[2]->DesiredBoneRotation = MainRot; }
			if( CachedTurrets[3] != NULL ) { CachedTurrets[3]->DesiredBoneRotation = MainRot; }
		}
		else if (DeployedState == EDS_Deployed)
		{
			if(!bFreezeMainGunRotation)
			{
				bFreezeMainGunRotation = TRUE;
				bNetDirty = TRUE;
			}

			if( CachedTurrets[0] != NULL ) { CachedTurrets[0]->DesiredBoneRotation = Rotation; }
			if( CachedTurrets[1] != NULL ) { CachedTurrets[1]->DesiredBoneRotation = Rotation; }
		}

		
	}
}

FVector AUTVehicle_Leviathan::GetSeatPivotPoint(INT SeatIndex)
{
	if ( SeatIndex > 0 )
	{
		return Super::GetSeatPivotPoint(SeatIndex);
	}
	else
	{
		if (DeployedState == EDS_Deployed)
		{
			return Mesh->GetBoneLocation(MainTurretPivot);
		}
		else
		{
			return Mesh->GetBoneLocation(DriverTurretPivot);
		}
	}
}
