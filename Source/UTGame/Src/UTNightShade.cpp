/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
#include "UTGame.h"
#include "EngineAnimClasses.h"
#include "UTGamevehicleClasses.h"
#include "UTGameAnimationClasses.h"

//#include "EngineParticleClasses.h"
#include "EngineMaterialClasses.h"

IMPLEMENT_CLASS(AUTStealthVehicle);
IMPLEMENT_CLASS(AUTVehicle_NightShade);
IMPLEMENT_CLASS(AUTVehicle_StealthBender);

void AUTStealthVehicle::SetArmLocation(FLOAT DeltaSeconds)
{
	if(DeployableTurretCached)
	{
		if(DeployedState == EDS_UnDeploying || DeployedState==EDS_Undeployed)
		{
			FRotator Desire = Mesh->LocalToWorld.Rotator();
			FVector DesiredVector = -Desire.Vector();
			Desire = DesiredVector.Rotation();
			DeployableTurretCached->bConstrainYaw = false; // we know where we're going.
			DeployableTurretCached->DesiredBoneRotation = Desire;
			DeployableTurretCached->LagDegreesPerSecond	= 1.8f * LagDegreesPerSecondDefault; //stiffen the lag so tight turns don't lose it
		}
		else
		{
			// If we are not pointing at the desired rotation, check that we can still move within the next timestep
			if (DeployableTurretCached->bIsInMotion || ArmDeltaYaw != 0)
			{
				DeployableTurretCached->LagDegreesPerSecond	= LagDegreesPerSecondDefault;

				//Play sound as long as we're moving
				if( !TurretArmMoveSound->bWasPlaying || TurretArmMoveSound->bFinished )
				{
					TurretArmMoveSound->Play();
				}

				//Clamp armspeed
				ArmDeltaYaw = Clamp(ArmDeltaYaw, -ArmSpeedTune, ArmSpeedTune);
				
				//Test in the direction of motion
				if (ArmDeltaYaw < 0)
				{
					DeployArmTestDir = -0.25f * ArmSpeedTune;
				}
				else if (ArmDeltaYaw > 0)
				{
					DeployArmTestDir = 0.25f * ArmSpeedTune;
				}

				//Line check in the direction we're moving
				const FName DeployArmEndpointName(TEXT("DeployableDrop"));
				FVector TraceStart;
				Mesh->GetSocketWorldLocationAndRotation(DeployArmEndpointName, TraceStart, NULL);

				//Get the world matrix of the bone we're on
				const FName ElbowName(TEXT("ArmShoulder"));
				INT BoneIdx = Mesh->MatchRefBone(ElbowName);
				FMatrix ElbowLocalToWorld = Mesh->GetBoneMatrix(BoneIdx);
				ElbowLocalToWorld.RemoveScaling();

				//Convert start point to local space
				const FVector TraceStartLocal = ElbowLocalToWorld.InverseTransformFVector( TraceStart );

				//Transform by delta yaw
				const FRotator DeltaYaw(0, appTrunc(DeployArmTestDir), 0);
				FRotationMatrix RotMatrix(DeltaYaw);  
				FVector TraceEndLocal = RotMatrix.TransformFVector(TraceStartLocal);

				//Convert new end point to world space
				const FVector TraceEnd = ElbowLocalToWorld.TransformFVector(TraceEndLocal);

				//Do a line check in the direction we're moving
				FCheckResult Hit(1.f);
				if (GWorld->SingleLineCheck(Hit, this, TraceEnd, TraceStart, TRACE_AllBlocking | TRACE_SingleResult))
				{
					//Nothing hit, continue moving
					AimYawOffset += ArmDeltaYaw;
				}
				else
				{
					//Hit something, go back toward the center of the vehicle
					AimYawOffset -= appTrunc(0.08f * (FLOAT)AimYawOffset);
				}

				//Clamp to +/- 90 to the back of the vehicle
				AimYawOffset = Clamp(AimYawOffset, -16384, 16384);

				//Apply the relative rotation
				FVector BackVector = -(Mesh->LocalToWorld.Rotator().Vector());
				DeployableTurretCached->DesiredBoneRotation = BackVector.Rotation();
				DeployableTurretCached->DesiredBoneRotation.Yaw += AimYawOffset;
				DeployableTurretCached->DesiredBoneRotation.Yaw &= 65535;

				//Debug
				if (0)
				{
					FVector BoneOrigin = ElbowLocalToWorld.GetOrigin();
					DrawDebugLine(BoneOrigin, BoneOrigin + DeployableTurretCached->ConstrainedBoneRotation.Vector() * 750.0f, 0,255,0,FALSE);
					DrawDebugLine(BoneOrigin, BoneOrigin + DeployableTurretCached->DesiredBoneRotation.Vector() * 750.0f, 255,0,0,FALSE);
					DrawDebugLine(BoneOrigin, TraceEnd, 0,0,255,FALSE);
					DrawDebugLine(TraceStart, TraceEnd, 255,255,255,FALSE);
				}
			}
			else
			{
				//Stop playing motion sound
				TurretArmMoveSound->Stop();
			}
		}
	}
}

void AUTStealthVehicle::ApplyWeaponRotation(INT SeatIndex, FRotator NewRotation)
{
	//If we are deployed, don't let the turret gun move with us
	if ( DeployedState != EDS_Undeployed)
	{
		UUTSkelControl_TurretConstrained* SkelControl = NULL;

		for (INT i = 0; i < Seats(SeatIndex).TurretControllers.Num(); i++)
		{
			SkelControl = Seats(SeatIndex).TurretControllers(i);
			if (SkelControl != DeployableTurretCached)
			{
				SkelControl->DesiredBoneRotation = Rotation;
			}
		}
	}
	else
	{
		//Do the weapon rotation as normal
		Super::ApplyWeaponRotation(SeatIndex,NewRotation);
	}
}


/**
@RETURN true if pawn is invisible to AI
*/
UBOOL AUTStealthVehicle::IsInvisible()
{
	//return bDriving && (DeployedState == EDS_Undeployed);
	return bIsVehicleCloaked;
}


void AUTStealthVehicle::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);

	// go slower (less visible) if holding crouch
	AirSpeed = (Rise < 0.f) ? SlowSpeed : (bIsVehicleCloaked ? CloakedSpeedModifier * VisibleAirSpeed : VisibleAirSpeed);

	// fade out inner color (set to 1.0 by taking damage, etc)
	const FLOAT Fade = 1.f - 3.f*::Min(0.3f,DeltaSeconds);
	HitEffectColor *= Fade; // fade down

	//Has a cloak in/out been triggered
	//Go a tad over on the time to make sure we get back to 0
	if (CloakTransitionTime < CloakTotalResTime + 0.1f)
	{
		FLOAT RezPct = 0;
		
		//Accumulate time
		CloakTransitionTime += DeltaSeconds;

		//Halfway through the cloaking we switch and start counting down
		if (CloakTransitionTime < CloakTotalResTime * 0.5f)
		{
			RezPct = (CloakTransitionTime / CloakTotalResTime) * 2.0f; //0 - 1 over 1/2 Total time
		}
		else
		{
			RezPct = (CloakTransitionTime - CloakTotalResTime * 0.5f) / (CloakTotalResTime * 0.5f);
			RezPct = 1.0f - RezPct;
			RezPct = Clamp(RezPct, 0.0f, 1.0f);
		}

		const FLinearColor CurrentRezColor = OverlayTeamRezColor[Team] * RezPct;

		//Apply the overlay color to the 'visible' material
		if (DamageMaterialInstance[0])
		{
			DamageMaterialInstance[0]->SetVectorParameterValue(OverlayColorName, CurrentRezColor);
		}
		if (DamageMaterialInstance[1])
		{
			DamageMaterialInstance[1]->SetVectorParameterValue(OverlayColorName, CurrentRezColor);
		}

		//Brighten the hiteffect color to the cloaked material (trying to blend with existing set color)
		if ( CloakedBodyMIC != NULL )
		{
			CloakedBodyMIC->SetScalarParameterValue(HitEffectName, Max(HitEffectScale*HitEffectColor,RezPct));
		}
	}
	else if ( CloakedBodyMIC != NULL )
	{
		//If you get hit while cloaking in/out you won't see it because of above (do we care?)
		CloakedBodyMIC->SetScalarParameterValue(HitEffectName, HitEffectScale*HitEffectColor);
	}

	SetArmLocation(DeltaSeconds);
}


void AUTVehicle_NightShade::TickSpecial( FLOAT DeltaSeconds )
{
	if (0 && bDriving) //waiting on param from Wyeth
	{
		//Update the dust on the nightshade (-5/5 with 0 meaning no movement)
		const FName DustParamName(TEXT("Direction"));
		const FVector& VelDir = Velocity.SafeNormal2D();
		const FVector& FwdDir = Rotation.Vector().SafeNormal2D();
		const FVector RightDir(-FwdDir.Y, FwdDir.X, 0.0f);
		const FLOAT FwdDot = VelDir | FwdDir;
		const FLOAT RightDot = VelDir | RightDir;

		const FVector Movement(FwdDot*5.0f,RightDot*5.0f,0.0f);
		HoverDustPSC->SetVectorParameter(DustParamName, Movement);
	}

	Super::TickSpecial(DeltaSeconds);
}


