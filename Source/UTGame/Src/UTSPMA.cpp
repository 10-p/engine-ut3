/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
#include "UTGame.h"
#include "EngineAnimClasses.h"
#include "UTGameVehicleClasses.h"
#include "UTGameAnimationClasses.h"
#include "EngineMaterialClasses.h"
#include "LensFlare.h"

IMPLEMENT_CLASS(AUTVehicle_SPMA);
IMPLEMENT_CLASS(AUTVWeap_SPMACannon);
IMPLEMENT_CLASS(AUTProj_SPMACamera);

/**
 * If we are deployed with a camera out, then the WeaponRotation has to be calculated from the Aimpoint and the location
 */

void AUTVehicle_SPMA::ApplyWeaponRotation(INT SeatIndex, FRotator NewRotation)
{
	FRotator OldWeaponRotation = WeaponRotation;

	Super::ApplyWeaponRotation(SeatIndex,NewRotation);

	if ( SeatIndex == 1 )
	{
		if ( DeployedState != EDS_Undeployed  && DeployedState != EDS_UnDeploying)
		{
			AUTVWeap_SPMACannon* Gun = Cast<AUTVWeap_SPMACannon>(Seats(1).Gun);
			if (Gun != NULL)
			{
				if (Gun->RemoteCamera != NULL)
				{
					// If camera is in flight, don't move turret.
					if(!Gun->RemoteCamera->bDeployed)
					{
						WeaponRotation = OldWeaponRotation;
					}
					// Cam is deployed, use arc calculation for turret angle
					else
					{
						WeaponRotation = (Gun->RemoteCamera->GetCurrentTargetLocation(Controller) - Location).Rotation();
						Gun->eventCalcTargetVelocity();
						WeaponRotation.Pitch = Gun->TargetVelocity.Rotation().Pitch;
					}
				}
				else if (Seats(SeatIndex).SeatPawn != NULL && Cast<AAIController>(Seats(SeatIndex).SeatPawn->Controller) != NULL)
				{
					WeaponRotation = (Seats(SeatIndex).SeatPawn->Controller->FocalPoint - Location).Rotation();
					Gun->eventCalcTargetVelocity();
					// make bot aim slightly above intended target when aiming the camera so the artillery shells won't hit it
					WeaponRotation.Pitch = Min<INT>(Gun->TargetVelocity.Rotation().Pitch + 500, 16384);
				}
			}
		}
		// Not deployed - turret just matches vehicle
		else
		{
			WeaponRotation = Rotation;
		}

		for (INT i = 0; i < Seats(SeatIndex).TurretControllers.Num(); i++)
		{
			Seats(SeatIndex).TurretControllers(i)->DesiredBoneRotation = WeaponRotation;
		}
	}
	else if ( DeployedState == EDS_Undeployed  || DeployedState == EDS_UnDeploying)
	{
		for (INT i = 0; i < Seats(1).TurretControllers.Num(); i++)
		{
			Seats(1).TurretControllers(i)->DesiredBoneRotation = Rotation;
		}
	} 
}

void AUTVehicle_SPMA::TickSpecial( FLOAT DeltaSeconds )
{
	// Calculate the best Firing Angle

	Super::TickSpecial(DeltaSeconds);

	if ( bDeadVehicle )
		return;

	// client side effects follow - return if server
	//@todo FIXMESTEVE - skip if far away
	if ( WorldInfo->NetMode == NM_DedicatedServer || bDeadVehicle )
		return;

	FLOAT Speed = Velocity.Size() * 0.01f;
	if ( Speed < 0.2f )
		Speed = 0.f;
	else if ( (Velocity | Rotation.Vector()) < 0.f )
		Speed *= -1.f;

	FLOAT TreadSpeed = 0.f;
	FLOAT SmallWheelSpeed = 0.f;
	if(EDS_Undeployed == DeployedState)
	{
		// Use the average speed of back wheels for track speed.
		FLOAT AvgRearWheelSpeed = 0.5f * (Wheels(3)->SpinVel + Wheels(2)->SpinVel);
		TreadSpeed = AvgRearWheelSpeed * DeltaSeconds * (45.f/(FLOAT)PI) * 0.7f;
		SmallWheelSpeed = TreadSpeed * SmallWheelSpinFactor;
	}
	TreadPan += TreadSpeed;

	// pan tread materials
	if ( TreadMaterialInstance )
	{
		TreadMaterialInstance->SetScalarParameterValue(TreadSpeedParameterName, TreadPan);
	}

	// rotate other wheels
	if ( Speed != 0.f )
	{
		USkelControlWheel* SkelControl = NULL; 

		for ( INT i=0; i<3; i++ )
		{
			SkelControl = Cast<USkelControlWheel>( Mesh->FindSkelControl(LeftSmallWheels[i]) );
			if(SkelControl)
			{
				SkelControl->WheelRoll = appFmod(SkelControl->WheelRoll + (SmallWheelSpeed * DeltaSeconds), 360.f);
			}
		}

		for ( INT i=0; i<3; i++ )
		{
			SkelControl = Cast<USkelControlWheel>( Mesh->FindSkelControl(RightSmallWheels[i]) );
			if(SkelControl)
			{
				SkelControl->WheelRoll = appFmod(SkelControl->WheelRoll + (SmallWheelSpeed * DeltaSeconds), 360.f);
			}
		}
	}
}

FVector AUTVehicle_SPMA::GetTargetLocation(AActor* RequestedBy, UBOOL bRequestAlternateLoc)
{
	if (bRequestAlternateLoc && Seats.Num() > 1)
	{
		AUTVWeap_SPMACannon* Gun = Cast<AUTVWeap_SPMACannon>(Seats(1).Gun);
		if (Gun != NULL && Gun->RemoteCamera != NULL && Gun->RemoteCamera->bDeployed)
		{
			return Gun->RemoteCamera->GetTargetLocation(RequestedBy, FALSE);
		}
	}
	return Super::GetTargetLocation(RequestedBy, bRequestAlternateLoc);
}

void AUTVWeap_SPMACannon::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);

	// Each frame, we have to calculate the best angle for the turret 
	if ( RemoteCamera && RemoteCamera->bDeployed && Instigator && Instigator->Controller && Instigator->Controller->IsLocalPlayerController() )
	{
		UBOOL bAimCorrect = eventIsAimCorrect();
		RemoteCamera->SetTargetIndicator( bAimCorrect );
		RemoteCamera->SimulateTrajectory(TargetVelocity);
	}
}

void AUTProj_SPMACamera::SetTargetIndicator(UBOOL bCanHit)
{
	if (!PSC_EndPoint )
	{
		return;
	}

	if( bCanHit ) // change to 'on target'
	{
		if(PSC_EndPoint->Template != PS_EndPointOnTarget)
		{
			PSC_EndPoint->SetTemplate(PS_EndPointOnTarget);
		}
	}
	else  // change to 'off target'
	{
		if(PSC_EndPoint->Template != PS_EndPointOffTarget)
		{
			PSC_EndPoint->SetTemplate(PS_EndPointOffTarget);
		}
	}
}

FVector AUTProj_SPMACamera::GetCurrentTargetLocation(class AController* C)
{
	if (C != NULL)
	{
		if (C->GetAPlayerController())
		{
			FVector Start = Location;
			FVector End = Start + ( C->Rotation.Vector() * MaxTargetRange);

			AUTVehicle* SPMA = NULL;
			if(InstigatorGun)
			{
				SPMA = InstigatorGun->MyVehicle;
			}

			// Default to end of line and vertical hit normal
			LastTargetLocation = End;
			LastTargetNormal = FVector(0,0,1);

			// Trace out along cam view
			FMemMark Mark(GMem);
			FCheckResult* HitResult = GWorld->MultiLineCheck(GMem, End, Start, FVector(0,0,0), TRACE_ProjTargets, this );
			AActor* HitActor = NULL;

			// Walk through results looking for one that is not the SPMA and not a volume
			while(HitResult && !HitActor)
			{
				if(HitResult->Actor && HitResult->Actor != SPMA && !HitResult->Actor->GetAVolume())
				{
					LastTargetLocation = HitResult->Location;
					LastTargetNormal = HitResult->Normal;
					HitActor = HitResult->Actor;
				}

				HitResult = HitResult->GetNext();
			}
			Mark.Pop();
		}
		else
		{
			LastTargetLocation = C->FocalPoint;
			LastTargetNormal = FVector(0,0,1);
		}
	}


	if(PSC_EndPoint)
	{
		PSC_EndPoint->Rotation = LastTargetNormal.Rotation();
		
		PSC_EndPoint->Translation=LastTargetLocation;
		PSC_EndPoint->BeginDeferredUpdateTransform();

		if(!PSC_EndPoint->bIsActive || PSC_EndPoint->bWasDeactivated)
		{
			PSC_EndPoint->ActivateSystem();
		}
	}
	
	return LastTargetLocation;
}

void AUTProj_SPMACamera::KillTrajectory()
{
	if(PSC_Trail)
	{
		PSC_Trail->DeactivateSystem();
		PSC_Trail->KillParticlesForced();
	}
	if(PSC_StartPoint)
	{
		PSC_StartPoint->DeactivateSystem();
		PSC_StartPoint->KillParticlesForced();
	}
	if(PSC_EndPoint)
	{
		PSC_EndPoint->DeactivateSystem();
		PSC_EndPoint->KillParticlesForced();
	}
}

void AUTProj_SPMACamera::SimulateTrajectory(FVector TossVelocity)
{
	if( !Instigator || !InstigatorGun )
	{
		return;
	}

	if( (WorldInfo->NetMode == NM_DedicatedServer) || !Instigator->IsLocallyControlled() || !Instigator->IsHumanControlled() )
	{
		if(PSC_Trail)
		{
			PSC_Trail->DeactivateSystem();
		}
		if(PSC_StartPoint)
		{
			PSC_StartPoint->DeactivateSystem();
		}
		if(PSC_EndPoint)
		{
			PSC_EndPoint->DeactivateSystem();
		}
		return;
	}

	if ( !bDisplayingArc )
	{
		eventSetUpSimulation();
	}
	if ( !PSC_Trail )
	{
		return;
	}
	FVector Destination = GetCurrentTargetLocation(Instigator->Controller);
	FVector LastLoc = PSC_Trail->Translation;
	if( !InstigatorGun->bCanHitTargetVector || ((LastTargetVelocity - InstigatorGun->TargetVelocity).SizeSquared()>1000.f) || ((Destination - LastLoc).SizeSquared()>400.f) )
	{
		FVector Start = InstigatorGun->eventGetPhysFireStartLocation();
		FLOAT Gravity = InstigatorGun->MyVehicle->PhysicsVolume ? InstigatorGun->MyVehicle->PhysicsVolume->GetGravityZ() : GWorld->GetGravityZ();
		FVector GravVect = FVector(0.f,0.f,2.f*Gravity);
		LastTargetVelocity = InstigatorGun->TargetVelocity;
		if(PSC_StartPoint)
		{
			PSC_StartPoint->DeactivateSystem();
		}
		FVector NewLoc = Start;
		LastLoc = Start;
		INT SimulationCount = 0;

		PSC_Trail->DeactivateSystem();
		PSC_Trail->Translation = Start;
		PSC_Trail->ActivateSystem();
		PSC_Trail->KillParticlesForced();

		if ( InstigatorGun->bCanHitTargetVector && !InstigatorGun->eventIsFiring() )
		{
			// updated trajectory trail system
			PSC_Trail->SetSkipUpdateDynamicDataDuringTick(TRUE);
			UBOOL bHitGround = false; // for trace while not aiming correctly
			FLOAT SimInterval = (Destination - Start).Size()/(TrajectorySteps * 4000.f);

			while( (Destination - NewLoc).SizeSquared()>1000.f )
			{
				SimulationCount++;
				if ( SimulationCount > 100 )
				{
					break;
				}
				else
				{
					FVector NewVel = TossVelocity + (0.5f*SimInterval*GravVect)*SimulationCount*SimulationCount;
					NewVel += InstigatorGun->MyVehicle->PhysicsVolume->ZoneVelocity;
					NewLoc = NewLoc + (NewVel * SimInterval * SimulationCount);
				}

				PSC_Trail->Translation = NewLoc;
				PSC_Trail->ConditionalUpdateTransform();
				PSC_Trail->ConditionalTick(0.05f);
			}
			PSC_Trail->SetSkipUpdateDynamicDataDuringTick(FALSE);
		}

		if(PSC_StartPoint)
		{
			PSC_StartPoint->Translation = Start;
			PSC_StartPoint->BeginDeferredUpdateTransform();
			if(!PSC_StartPoint->bIsActive)
			{
				PSC_StartPoint->ActivateSystem();
			}
		}
	}
	else if ( InstigatorGun->eventIsFiring() )
	{
		PSC_Trail->KillParticlesForced();
	}
}

AActor* AUTVehicle_SPMA::GetAlternateLockTarget()
{
	AUTVWeap_SPMACannon* Gun = Cast<AUTVWeap_SPMACannon>(Seats(1).Gun);
	return Gun ? Gun->RemoteCamera : NULL;
}
