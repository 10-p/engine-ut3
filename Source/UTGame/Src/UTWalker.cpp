/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
#include "UTGame.h"
#include "EngineAnimClasses.h"
#include "UTGameVehicleClasses.h"
#include "UTGameAIClasses.h"

IMPLEMENT_CLASS(AUTVehicle_Walker);
IMPLEMENT_CLASS(AUTVehicle_Scavenger);
IMPLEMENT_CLASS(AUTVehicle_DarkWalker);
IMPLEMENT_CLASS(AUTWalkerBody);
IMPLEMENT_CLASS(AUTWalkerBody_Scavenger);
IMPLEMENT_CLASS(UUTWalkerStepHandle);

/** Utility function to move a vector into the given space */
static inline FVector TransformWorldToLocal(FVector const& WorldVect, FRotator const& SystemRot)
{
	return FRotationMatrix(SystemRot).InverseTransformNormal( WorldVect );
}
/** Utility function to move a vector out of a given space */
static inline FVector TransformLocalToWorld(FVector const& LocalVect, FRotator const& SystemRot)
{
	return FRotationMatrix(SystemRot).TransformNormal( LocalVect );
}

/* Given a walker and foot position create a basis for foot orientation (radial vector out, inv normal down, tangent right) */
inline FQuat UpdateConstraintOrientation(const FVector& WalkerCenter, const FVector& LegLocation, const FVector& SurfaceNormal)
{
	//Invert surface normal for "down bone direction"
	FVector InvNormal = -SurfaceNormal;

	//Create a radial vector that represents "up direction"
	FVector RadialVector = LegLocation - WalkerCenter;
	RadialVector.Z = 0.0f;
	RadialVector = RadialVector.SafeNormal();

	//Create a tangent vector for a "right direction"
	FVector TangentVector = RadialVector ^ InvNormal;
	InvNormal = TangentVector ^ RadialVector;
	InvNormal.Normalize();

	//Constrain the foot to the following orientation
	FVector Zero(0.0f,0.0f,0.0f);
	FMatrix ConstraintOrientation(InvNormal, TangentVector, RadialVector, Zero);
	return FQuat(ConstraintOrientation);
}

FLOAT AUTWalkerBody::GetGravityZ()
{
	return CustomGravityScale * GWorld->GetGravityZ();
}

FLOAT AUTVehicle_DarkWalker::GetGravityZ()
{
	return CustomGravityScaling * Super::GetGravityZ();
}

UBOOL AUTVehicle_Walker::Tick( FLOAT DeltaTime, enum ELevelTick TickType )
{
	bWasOnGround = bVehicleOnGround;
	return Super::Tick(DeltaTime, TickType);
}

/** 
 * Returns TRUE if the walker is considered "moving" in the XY place, ie above
 * a certain XY velocity threshold.
 */
UBOOL AUTVehicle_Walker::IsMoving2D() const
{
	return (Velocity.SizeSquared2D() > 10000.f);
}

void AUTVehicle_Scavenger::InitStayUpright()
{
	if ( StayUprightConstraintInstance )
	{
		StayUprightConstraintInstance->InitConstraint(NULL, CollisionComponent, StayUprightConstraintSetup, 1.0f, this, NULL, FALSE);
	}
}

void AUTVehicle_Scavenger::ImpactEffect(FVector HitPos)
{
	if(ImpactParticle)
	{
		FRotationTranslationMatrix LocalMatrix(Rotation,Location); // where we are
		FRotationTranslationMatrix HitMatrix((HitPos-Location).Rotation(),HitPos); // where we hit
		const FMatrix& ResultMatrix = HitMatrix * LocalMatrix.Inverse();
		const FRotator& ImpactRot = ResultMatrix.Rotator();
		const FVector& ImpactPos = ResultMatrix.GetOrigin();
		ImpactParticle->Rotation = ImpactRot;
		ImpactParticle->Translation = ImpactPos;
		ImpactParticle->BeginDeferredUpdateTransform();
		ImpactParticle->ActivateSystem();
		
	}
}

void AUTVehicle_Scavenger::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);
	if ( Role == ROLE_Authority )
	{
		// manager seeker
		if ( !Driver || BallStatus.bIsInBallMode )
		{
			if ( ActiveSeeker )
			{
				GWorld->DestroyActor( ActiveSeeker );
				ActiveSeeker = NULL;
			}
		}
		else if ( !ActiveSeeker || ActiveSeeker->bDeleteMe )
		{
			eventSpawnSeeker();
		}
	}

	if ( bDeadVehicle )
		return;

	if ( LandingFinishTime > WorldInfo->TimeSeconds )
	{
		//N seconds of time right after the jump
		Rise = -1.f;
	}
	else if ( bWasOnGround )
	{
		if ( bPreviousInAir )
		{
			if ( WorldInfo->TimeSeconds - InAirStart > 0.5f )
			{
				//Just landed
				eventOnLanded();
				LandingFinishTime = WorldInfo->TimeSeconds + 0.4f;
			}
		}

		//On the ground
		InAirStart = WorldInfo->TimeSeconds + 100.f;
	}
	else if ( !bPreviousInAir )
	{
		//Just started a jump
		InAirStart = WorldInfo->TimeSeconds;
	}

	if (BodyActor)
	{
		AUTWalkerBody_Scavenger* ScavBody = Cast<AUTWalkerBody_Scavenger>(BodyActor);
		if (ScavBody && ScavBody->bAreFeetReleased && !bBallBoostActivated && !BallStatus.bIsInBallMode && (WorldInfo->TimeSeconds - LastJumpTime) > 0.5f && Velocity.Z < -10.f)
		{
			//On the way back down, check for landing
			const FVector TraceStart = Location + LegTraceOffset;
			const FVector TraceEnd = TraceStart + FVector(0.0f, 0.0f, -0.707f* BodyActor->MaxLegReach);

			if (0)
			{
				DrawDebugLine(TraceStart, TraceEnd, 255, 255, 255, FALSE);
			}

			//Try to see if we are about to land
			FCheckResult HitRes(1.0f);
			if (!GWorld->SingleLineCheck(HitRes, this, TraceEnd, TraceStart, TRACE_World))
			{
				if (HitRes.Time < 1.0f)
				{
					//Constraints are grabbed here
					ScavBody->InitFeetOnLanding();

					//Don't do this check anymore since we've already started our landing
					ScavBody->bAreFeetReleased = FALSE;
				}
			}
		}
	}

	bPreviousInAir = !bWasOnGround;
	if ( Driver )
	{
		if ( !BallStatus.bIsInBallMode )
		{
			if ( Rise > 0.f )
			{
				// trying to jump
				//debugf(TEXT("bWasOnGround %d bHoldingDuck %d (WorldInfo->TimeSeconds - JumpDelay %f  >= LastJumpTime %f)"),bWasOnGround, bHoldingDuck, (WorldInfo->TimeSeconds - JumpDelay), LastJumpTime);
				if ( bWasOnGround && !bHoldingDuck && (WorldInfo->TimeSeconds - JumpDelay >= LastJumpTime) )
				{
					// If we are on the ground, and press Rise, and we not currently in the middle of a jump, start a new one.
					eventOnJump();			  

					AddImpulse( FVector(0.f,0.f,JumpForceMag) );
					if ( Cast<AUTBot>(Controller) )
						Rise = 0.f;

					LastJumpTime = WorldInfo->TimeSeconds;
				}
			}
			else if ( Rise < 0.f )
			{
				// Duck!
				if ( !bHoldingDuck )
				{
					bHoldingDuck = TRUE;

					eventScavengerDuckEffect();
					
					if ( Cast<AUTBot>(Controller) )
						Rise = 0.f;
				}
			}
			else
			{
				if (bHoldingDuck)
				{
					bHoldingDuck = FALSE;
					eventScavengerDuckEffect();
				}
			}
			bNoZDamping = (WorldInfo->TimeSeconds - 0.25f < LastJumpTime);
			if(RollAudioComp)
			{
				RollAudioComp->Stop();
			}
		}
		else 
		{
			if( (WorldInfo->NetMode != NM_DedicatedServer) && RollAudioComp )
			{
				UBOOL bFoundViewer = FALSE;
				// only do this if close enough to a local player
				for( INT iPlayers=0; iPlayers<GEngine->GamePlayers.Num(); iPlayers++ )
				{
					if ( GEngine->GamePlayers(iPlayers) && GEngine->GamePlayers(iPlayers)->Actor )
					{
						APlayerController *PC = GEngine->GamePlayers(iPlayers)->Actor;
						if ( PC->ViewTarget && ((Location - PC->ViewTarget->Location).SizeSquared()< MaxWheelEffectDistSq) )
						{
							bFoundViewer = TRUE;
							break;
						}
					}
				}
				if ( bFoundViewer )
				{
					const FLOAT curSpd = Velocity.Size2D();
					if( curSpd > 10.f ) // if we're moving or we're on the gas.
					{
						FCheckResult HitRes(1.0f);
						FTraceHitInfo HitInfo;
						FVector TraceStart(Location.X,Location.Y,Location.Z);
						if (CylinderComponent != NULL)
						{
							TraceStart.Z -= CylinderComponent->CollisionHeight - CylinderComponent->Translation.Z;
						}
						FVector EndPt(TraceStart.X,TraceStart.Y,TraceStart.Z-100.f);  // got these numbers from UTPawn's GetMaterialBelowFeet()

						//DrawDebugLine(TraceStart,EndPt,0,255,0,false);

						GWorld->SingleLineCheck(HitRes, this, EndPt, TraceStart, TRACE_World | TRACE_Material);

						DetermineCorrectPhysicalMaterial<FCheckResult, FTraceHitInfo>( HitRes, HitInfo );
						// we now have a phys material so we can see if we need to update the sound
						HitInfo.Material = HitRes.Material ? HitRes.Material->GetMaterial() : NULL;
						const UUTPhysicalMaterialProperty* UTPMP = (HitInfo.Material && HitInfo.Material->PhysMaterial)
																? Cast<UUTPhysicalMaterialProperty>(HitInfo.Material->PhysMaterial->PhysicalMaterialProperty)
																: NULL;
						if (RollAudioComp != NULL && UTPMP != NULL && UTPMP->MaterialType != CurrentRollMaterial) // if we're on a material that's not what we're on already.
						{
							INT match = -1;
							for(INT i=0;i<RollSoundList.Num();++i)
							{
								if(RollSoundList(i).MaterialType == UTPMP->MaterialType)
								{
									match = i;
									CurrentRollMaterial = UTPMP->MaterialType;
									break;
								}
							}
							if(match != -1)
							{
								if(RollAudioComp->bWasPlaying) // we have a new match, so fade out the old one and let the garbage collector take care of it.
								{
									RollAudioComp->FadeOut(0.3f,0.0f);
								}
								RollAudioComp = CreateAudioComponent(RollSoundList(match).Sound, FALSE, TRUE, FALSE);
							}
						}
						if (RollAudioComp != NULL)
						{
							if(HitRes.Time == 1.f)
							{
								RollAudioComp->Stop();
								BallAudio->Stop();
							}
							else
							{
								if(!RollAudioComp->bWasPlaying)
								{
									RollAudioComp->Play();
								}
								if(BallAudio)
								{
									BallAudio->AdjustVolume(0.1f, Min<FLOAT>(1.0f,curSpd/(AirSpeed*0.10f)));
									BallAudio->SetFloatParameter( FName(TEXT("PitchModulationParam")), SimObj->GetEngineOutput( this ) );
								}
								RollAudioComp->AdjustVolume(0.1f, Min<FLOAT>(1.0f,curSpd/(AirSpeed*0.10f)) ); // go to full volume if >10%, else to the % of 10%
								RollAudioComp->PitchMultiplier = 0.5f + 1.25f*(curSpd/AirSpeed); // 0 = 0.5, 40% = 1.0, 80% = 1.5
							}
						}
					}
					else if (RollAudioComp != NULL) // not moving, stop Rolls.
					{
						RollAudioComp->Stop();
					}
				}
				else if (RollAudioComp != NULL) // not moving, stop Rolls.
				{
					RollAudioComp->Stop();
				}
			}
			
			if( bSpinAttackActive && (Role == ROLE_Authority) && Instigator )
			{
				// hit all overlapping actors
				FMemMark Mark(GMem);
				FCheckResult* Link = GWorld->Hash->ActorOverlapCheck(GMem, this, Location, SpinAttackRadius);
				for( FCheckResult* result=Link; result; result=result->GetNext())
				{
					APawn* TargetPawn = Link->Actor ? Link->Actor->GetAPawn() : NULL;
					if ( TargetPawn && TargetPawn->IsValidEnemyTargetFor(Instigator->PlayerReplicationInfo, FALSE) )
					{
						eventSpinAttackVictim(TargetPawn, DeltaSeconds);
					}
					
				}
				Mark.Pop();
				if( WorldInfo->TimeSeconds - SpinAttackStartTime > SpinAttackTotalTime )
				{
					eventEndBallMode();
				}
			}

			if ( (Role == ROLE_Authority) || IsLocallyControlled() )
			{
				if ( bBallBoostActivated &&  (WorldInfo->TimeSeconds - BoostStartTime > MaxBoostDuration) ) 
				{
					// Ran out of Boost
					eventDeactivateBallBooster();
				}
			}
		}
	}
}

void AUTVehicle_Scavenger::StoppedBeingVisible()
{
	if(!BallStatus.bIsInBallMode)
	{
		Super::StoppedBeingVisible();
	}
}

void AUTVehicle_Scavenger::StartedBeingVisible()
{
	if(!BallStatus.bIsInBallMode)
	{
		Super::StartedBeingVisible();
	}
}

void AUTVehicle_DarkWalker::TickSpecial( FLOAT DeltaSeconds )
{
	//@hack: handle replicated copy of bHoldingDuck for clients
	if (Controller != NULL)
	{
		bIsDucking = bHoldingDuck;
	}
	else
	{
		bHoldingDuck = bIsDucking;
	}

	Super::TickSpecial(DeltaSeconds);

	if ( bDeadVehicle )
		return;

	/*
	if ( LandingFinishTime > WorldInfo->TimeSeconds )
	{
		Rise = -1.f;
	}
	else if ( bWasOnGround )
	{
		if ( bPreviousInAir )
		{
			if ( WorldInfo->TimeSeconds - InAirStart > 0.5f )
				LandingFinishTime = WorldInfo->TimeSeconds + 0.4f;
		}
		InAirStart = WorldInfo->TimeSeconds + 100.f;
	}
	else if ( !bPreviousInAir )
	{
		InAirStart = WorldInfo->TimeSeconds;
	}
	*/
	bPreviousInAir = !bWasOnGround;

	if ( Driver )
	{
		if ( Rise < 0.f )
		{
			// Duck!
			if ( !bHoldingDuck )
			{
				bHoldingDuck = true;
				eventWalkerDuckEffect();
				
				if ( Cast<AUTBot>(Controller) )
    				Rise = 0.f;
    		}
		}
		else if ( bHoldingDuck )
		{
			bHoldingDuck = false;
			eventWalkerDuckEffect();
		}
	}

	if ( bDriving )
	{
		for (FPlayerIterator It(GEngine); It; ++It)
		{
			if(It->Actor && It->Actor->IsLocalPlayerController() && It->Actor->Pawn )
			{
				PlayWarningSoundIfInCone(It->Actor->Pawn);
			}
		}
	}
	else
	{
		// put to sleep if not driving and suspension has settled
		if ( Mesh && !bSkipAggresiveSleep)
		{
			UBOOL bWheelsSettled = TRUE;
			INT const NumWheels = Wheels.Num();
			for (INT i=0; i<NumWheels; i++)
			{
				// NOTE:  testing floats here for equality are these going to get set correctly?
				if (Wheels(i)->SuspensionTravel != WheelSuspensionTravel[CurrentStance])
				{
					bWheelsSettled = FALSE;
					break;
				}
			}

			if (bWheelsSettled)
			{
				Mesh->PutRigidBodyToSleep();
			}
		}
	}
}

void AUTVehicle_DarkWalker::PlayWarningSoundIfInCone(APawn* Target)
{
	if(Target == NULL) { debugf(NAME_Warning, TEXT("No Target on Darkwalker Warning Cone Sound")); return; }
	if(WarningConeSound == NULL) { debugf(NAME_Warning, TEXT("No Sound for Darkwalker Warning Cone")); return;}
	FVector PointOnCone;
	FVector StartPt(0, 0, 0);
	FRotator ViewRotation(0, 0, 0);
	eventGetBarrelLocationAndRotation(0,StartPt,&ViewRotation);
	
	const FVector& MyViewDirection = ViewRotation.Vector() * LengthDarkWalkerWarningCone; // = (WeaponRotation).Vector() * LengthDarkWalkerWarningCone;
	// HANDY DEBUG:
	//FColor DColor = FColor(0,255,0);
	//DrawDebugCone(StartPt,MyViewDirection, LengthDarkWalkerWarningCone, .52, .52, 10, DColor, false); 
	const FVector& VectorToTarget = Target->Location-StartPt;
	//FLOAT DistToTarget = VectorToTarget.Size();

	const FLOAT dotResult = VectorToTarget.SafeNormal() | MyViewDirection.SafeNormal(); // = cos of angle.
	
	FLOAT score;
	const FLOAT WithinAngle = 0.866025404f; // 30 DEGREES COS
	if(dotResult >= WithinAngle)
	{
		score = (dotResult-WithinAngle)/(1-WithinAngle);
		//score *= DistToTarget/LengthDarkWalkerWarningCone; // We're going to use an attenuation node
		//now we play sound at volume modifier score
		WarningConeSound->AdjustVolume(0.0f,score);
		WarningConeSound->SetFloatParameter(ConeParam,score);
		if(!(WarningConeSound->bWasPlaying) || WarningConeSound->bFinished) // either not playing or it was and it has finished
		{
			WarningConeSound->Play();
		}
	}
	else
	{
		WarningConeSound->Stop();
	}
}


FVector AUTVehicle_Walker::GetWalkerBodyLoc()
{
	FVector NewLoc;
	FRotator NewRot;
	Mesh->GetSocketWorldLocationAndRotation(BodyAttachSocketName, NewLoc, &NewRot);
	NewLoc = Location;
	return NewLoc;
}

FVector AUTVehicle_Scavenger::GetWalkerBodyLoc()
{
	FVector NewLoc; 
	FRotator NewRot;
	const AUTWalkerBody_Scavenger* Scav = Cast<AUTWalkerBody_Scavenger>(BodyActor);
	if(Scav)
	{
		Mesh->GetSocketWorldLocationAndRotation(Scav->SphereCenterName,NewLoc,&NewRot);
		if(BodyActor->SkeletalMeshComponent->PhysicsWeight != 0.f)
		{
			const FVector& CentLoc = Super::GetWalkerBodyLoc();
			const FVector& Diff = CentLoc - NewLoc;
			return CentLoc + (Diff * (1.f - Scav->SkeletalMeshComponent->PhysicsWeight));
		}
		else
		{
			return NewLoc;
		}
	}
	return Super::GetWalkerBodyLoc();
}

void AUTVehicle_Walker::StoppedBeingVisible()
{
	if(BodyActor)
	{
		UPhysicsAssetInstance* PAI = BodyActor->SkeletalMeshComponent->PhysicsAssetInstance;
		if(PAI)
		{
			PAI->SetAllBodiesFixed(TRUE);
		}

		//Disable the legs from their constraints
		for (INT LegIdx=0; LegIdx<3; LegIdx++)
		{
			BodyActor->IgnoreFoot[LegIdx] = 1;
		}

		StoppedBeingVisibleLocation = Location;
	}
}

void AUTVehicle_Walker::StartedBeingVisible()
{
	if(BodyActor)
	{
		const FVector DeltaTranslation = Location - StoppedBeingVisibleLocation;
		UBOOL bTeleportPhysics = (DeltaTranslation.SizeSquared() > 10.f*10.f);

		UPhysicsAssetInstance* PAI = BodyActor->SkeletalMeshComponent->PhysicsAssetInstance;
		if(PAI)
		{
			if(bTeleportPhysics)
			{
				// Apply same delta to rider bodies. Need to work out where root body should be
				URB_BodyInstance* RootBodyInst = PAI->Bodies(PAI->RootBodyIndex);
				if(RootBodyInst->IsValidBodyInstance())
				{
					FMatrix RootBodyMatrix = RootBodyInst->GetUnrealWorldTM();
					FVector NewLoc = RootBodyMatrix.GetOrigin() + DeltaTranslation;

					// This will move all bodies.
					BodyActor->SkeletalMeshComponent->SetRBPosition(NewLoc);
				}
			}

			PAI->SetAllBodiesFixed(FALSE);
		}

		// Update handle holding legs
		if(BodyHandle && bTeleportPhysics)
		{
			FVector Vel2D = Velocity;
			Vel2D.Z = 0.f;
			FRotator const LegsRot = Vel2D.Rotation();

			FRotator const CurrentRot(BodyHandle->GetOrientation());
			INT const DeltaYaw = FRotator::NormalizeAxis(LegsRot.Yaw - CurrentRot.Yaw);

			FRotator GoalRot = LegsRot;
			if (Abs(DeltaYaw) > 10923)		// 10923 = (int)65536/6 = 60 deg
			{
				if (DeltaYaw < 0)
				{
					GoalRot.Yaw += 10923;
				}
				else
				{
					GoalRot.Yaw -= 10923;
				}
			}

			BodyHandle->SetOrientation(GoalRot.Quaternion());
		}

		//Enable the legs from their constraints
		for (INT LegIdx=0; LegIdx<3; LegIdx++)
		{
			BodyActor->IgnoreFoot[LegIdx] = 0;
		}

		if(bTeleportPhysics)
		{
			BodyActor->InitFeetOnLanding();
		}
	}
}

void AUTVehicle_Walker::TickSpecial( FLOAT DeltaSeconds )
{
	Super::TickSpecial(DeltaSeconds);

	if (bDeadVehicle)
	{
		if(bAnimateDeadLegs && BodyActor)
		{
			BodyActor->AnimateLegs(DeltaSeconds, (WorldInfo->TimeSeconds - InAirStart > 0.6f) );
		}
		return;
	}

#if 0
	// Special code to stop walking physics when not visible.
	const UBOOL bTopRenderedRecently = (WorldInfo->TimeSeconds - Mesh->LastRenderTime) < 1.0f;
	const UBOOL bLegsRenderedRecently = (BodyActor && (WorldInfo->TimeSeconds - BodyActor->SkeletalMeshComponent->LastRenderTime) < 1.0f);
	UBOOL bIsVisible = (bTopRenderedRecently || bLegsRenderedRecently);
	if(!bIsVisible && bCurrentlyVisible)
	{
		StoppedBeingVisible();
	}
	else if(bIsVisible && !bCurrentlyVisible)
	{
		StartedBeingVisible();
	}
	bCurrentlyVisible = bIsVisible;
#endif

	if (Driver)
	{
		//Adjust the eye positioning to give a feel of heft when the feet step
		EyeHeight = (1.f - EyeStepBlendRate*DeltaSeconds) * EyeHeight + EyeStepBlendRate*DeltaSeconds*(EyeStepOffset+BaseEyeHeight);
		EyeStepOffset *= (1.f - EyeStepFadeRate*DeltaSeconds);
	}

	// figure out what stance we're in
	{
		PreviousStance = CurrentStance;
		if ( bDriving )
		{
			CurrentStance = bHoldingDuck ? WalkerStance_Crouched : WalkerStance_Standing;
		}
		else
		{
			CurrentStance = WalkerStance_Parked;
		}
	}

	// update body handle to move body along with the vehicle
	if (BodyActor)
	{
		// make sure body handle is grabbed
		if ( !BodyHandle->GrabbedComponent )
		{
			URB_BodyInstance* const BodyInst = BodyActor->SkeletalMeshComponent->FindBodyInstanceNamed(BodyActor->BodyBoneName);
			if (BodyInst && BodyInst->IsValidBodyInstance())
			{
				FRotationMatrix R(Rotation);
				BodyHandle->GrabComponent(BodyActor->SkeletalMeshComponent, BodyActor->BodyBoneName, BodyInst->GetUnrealWorldTM().GetOrigin() + BaseBodyOffset.X*R.GetAxis(0) + BaseBodyOffset.Y*R.GetAxis(1) + BaseBodyOffset.Z*R.GetAxis(2), TRUE);
			}
		}
			
		// update body handle location
		FVector NewLoc;
		NewLoc = GetWalkerBodyLoc();
		BodyHandle->SetLocation(NewLoc);
		
		// update body handle orientation
		if (IsMoving2D())
		{
			// we are going to find which of 3 possible leg mesh orientations
			// is best to align the feet to the direction we are walking.
			// if we aren't walking, we'll just keep the orientation we have until we move again.
			FVector Vel2D = Velocity;
			Vel2D.Z = 0.f;
			FRotator const LegsRot = Vel2D.Rotation();

			FRotator const CurrentRot(BodyHandle->GetOrientation());
			INT const DeltaYaw = FRotator::NormalizeAxis(LegsRot.Yaw - CurrentRot.Yaw);

			FRotator GoalRot = LegsRot;
			if (Abs(DeltaYaw) > 10923)		// 10923 = (int)65536/6 = 60 deg
			{
				if (DeltaYaw < 0)
				{
					GoalRot.Yaw += 10923;
				}
				else
				{
					GoalRot.Yaw -= 10923;
				}
			}

			const FRotator& CurBodyHandleRot(BodyHandle->GetOrientation());
			const FRotator& InterpedGoalRot = RInterpTo(CurBodyHandleRot, GoalRot, DeltaSeconds, BodyHandleOrientInterpSpeed);
			BodyHandle->SetOrientation(InterpedGoalRot.Quaternion());		
		}

		BodyActor->AnimateLegs(DeltaSeconds, (WorldInfo->TimeSeconds - InAirStart > 0.6f) );
	}

	// adjust wheel suspension depending on whether driving, parked, or crouched
	const FLOAT DesiredSuspensionTravel = WheelSuspensionTravel[CurrentStance];

	const FLOAT ClampedDeltaSeconds = ::Min(DeltaSeconds, 0.1f);
	for (INT i = 0; i < Wheels.Num(); i++)
	{
		UBOOL bAdjustSuspension = false;

		if ( Wheels(i)->SuspensionTravel > DesiredSuspensionTravel )
		{
			bAdjustSuspension = true;
			Wheels(i)->SuspensionTravel = ::Max(DesiredSuspensionTravel, Wheels(i)->SuspensionTravel - SuspensionTravelAdjustSpeed*ClampedDeltaSeconds);
		}
		else if ( Wheels(i)->SuspensionTravel < DesiredSuspensionTravel )
		{
			bAdjustSuspension = true;
			Wheels(i)->SuspensionTravel = ::Min(DesiredSuspensionTravel, Wheels(i)->SuspensionTravel + SuspensionTravelAdjustSpeed*ClampedDeltaSeconds);
		}
		if ( bAdjustSuspension )
		{
#if WITH_NOVODEX
			NxWheelShape* WheelShape = Wheels(i)->GetNxWheelShape();
			SimObj->SetNxWheelShapeParams(WheelShape, Wheels(i));
#endif
		}
	}
}

/**
 * One-time initialization to set up the legs and feet. 
 */
void AUTWalkerBody::InitFeet()
{
	if ( (WalkerVehicle == NULL) || bIsDead )
	{
		return;
	}

	AssignFootDirections();
	CalcDesiredFootLocations();

	// assign an initial position to each foot
	for ( INT i=0; i<3; i++ )
	{
		StepStage[i] = -1;
		IgnoreFoot[i] = 0;
		MoveFootToLoc(LegMapping[i], StepAnimData[i].DesiredFootPosition, StepAnimData[i].DesiredFootPosNormal, 0.f);
	}
}

void AUTWalkerBody::InitFeetOnLanding()
{
	if ( (WalkerVehicle == NULL) || bIsDead )
	{
		return;
	}

	AssignFootDirections();
	CalcDesiredFootLocations();

	// assign a new position to each foot
	for (int LegIdx=0; LegIdx<WalkerLeg_MAX; LegIdx++)
	{
        //We care about the feet again
		IgnoreFoot[LegIdx] = 0;
        //Reattach the constraints 
		MoveFootToLoc(LegIdx, SkeletalMeshComponent->GetBoneLocation(FootBoneName[LegIdx]), FVector(0.0f,0.0f,1.0f), 0.0f);
		//Begin the 'jab the foot down' stepping stage
        BeginStepStage((EWalkerLegID)LegIdx, 1);
	}
};

void AUTWalkerBody::AssignFootDirections()
{
	// strategy here is to have overall minumum traversal

	// get directional vectors to desired foot locations
	FVector ToDesiredFootLocXYDir[WalkerLeg_MAX];
	{
		FRotator LegsRot;
		GetLegsFacingRot(LegsRot);

		for (INT i=0; i<WalkerLeg_MAX; ++i)
		{
			ToDesiredFootLocXYDir[i] = TransformLocalToWorld(BaseLegDirLocal[i], LegsRot);
		}
	}

	// get current shoulder directional vectors
	FVector CurrentShoulderXYDir[3];
	{
		for ( INT i=0; i<3; i++ )
		{
			// shoulder directions
			FRotator BodyHandleRot(WalkerVehicle->BodyHandle->GetOrientation());

			// note: there's a subtle dependence here that the model is set up such that
			// the leg indices match up with the EWalkerLegID enum.  That is, leg 0 in the model
			// is the rear, leg 1 is the front left, leg 2 is the front right.  If the model changes
			// it would be easy enough to store a separate BaseLegDirLocal in leg-index space.
			CurrentShoulderXYDir[i] = TransformLocalToWorld(BaseLegDirLocal[i], BodyHandleRot);
		}
	}

	// debug
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location+CurrentShoulderXYDir[0]*380.f, 255, 0, 0, FALSE);	// red
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location+CurrentShoulderXYDir[1]*380.f, 0, 255, 0, FALSE);	// green
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location+CurrentShoulderXYDir[2]*380.f, 0, 0, 255, FALSE);	// blue
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location+ToDesiredFootLocXYDir[0]*280.f, 255, 255, 0, FALSE);		// yellow
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location+ToDesiredFootLocXYDir[1]*280.f, 0, 255, 255, FALSE);		// cyan
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location+ToDesiredFootLocXYDir[2]*280.f, 255, 0, 255, FALSE);		// magenta
	//DrawDebugLine(Location, Location+Rotation.Vector()*1024.f, 255, 255, 255, FALSE);

	// calc angles.  these will be in the range [0..Pi)
	// optimization -- can speed this up by minimizing acos calls?  might be able to get away with 5 acos calls to 
	// calc chain of delta angles (A to B, B to C, C to D, etc), then use addition to find final angles
	// Angles from shoulder to desired foot loc, range [0..Pi)
	FLOAT Leg0Angles[3], Leg1Angles[3], Leg2Angles[3];
	for (INT i=0; i<3; ++i)
	{
		Leg0Angles[i] = appAcos(CurrentShoulderXYDir[0] | ToDesiredFootLocXYDir[i]);
		Leg1Angles[i] = appAcos(CurrentShoulderXYDir[1] | ToDesiredFootLocXYDir[i]);
		Leg2Angles[i] = appAcos(CurrentShoulderXYDir[2] | ToDesiredFootLocXYDir[i]);
	}

	// the 6 possible ways to map the feet
	static const INT CandiateLegMapping[6][3] = 
	{
		{0,1,2}, {0,2,1}, {1,0,2}, {1,2,0}, {2,1,0}, {2,0,1},
	};

	// find best leg mapping (best meaning has the lowest total angular traversal to achieve).
	const INT* BestLegMapping = NULL;
	FLOAT BestCost = 99999.f;
	for (INT i=0; i<6; ++i)
	{
		const INT* const LM = CandiateLegMapping[i];
		const FLOAT AngularCost = Leg0Angles[LM[0]] + Leg1Angles[LM[1]] + Leg2Angles[LM[2]];

		if (AngularCost < BestCost)
		{
			BestCost = AngularCost;
			BestLegMapping = LM;
		}
	}

	check(BestLegMapping != NULL);
	
	// we did the angular calcs for candidate mapping from legindex->legid, but we
	// want to store legid->legidx, so we invert here
	LegMapping[BestLegMapping[0]] = 0;
	LegMapping[BestLegMapping[1]] = 1;
	LegMapping[BestLegMapping[2]] = 2;
}


// will be a parallel to xy plane
void AUTWalkerBody::GetLegsFacingRot(FRotator &OutRot) const
{
	FVector Vel2D = WalkerVehicle->Velocity;
	Vel2D.Z = 0.f;

	if (WalkerVehicle->IsMoving2D())
	{
		OutRot = Vel2D.Rotation();
	}
	else
	{
		OutRot = WalkerVehicle->Rotation;
		OutRot.Pitch = 0;
		OutRot.Roll = 0;
	}
}


UBOOL AUTWalkerBody::FindGroundForFoot(FVector const& TraceSeed, INT LegID)
{
	FCheckResult Hit(1.f);

	// start trace up somewhat to deal with crawling up steep hills
	FVector StartTrace = TraceSeed;
	StartTrace.Z += WalkerVehicle->LegTraceZUpAmount;

	// trace from TraceSeed upwards to StartTrace to make sure we're not going to
	// try and put the foot on a platform above our heads
	GWorld->SingleLineCheck(Hit, WalkerVehicle, StartTrace, TraceSeed, TRACE_AllBlocking | TRACE_SingleResult);
	//DrawDebugLine(StartTrace, TraceSeed, 0,255,0,FALSE);
	if (Hit.Time < 1.f)
	{
		StartTrace = Hit.Location;
	}

	// end trace straight down a bunch
	FVector EndTrace = StartTrace;
	EndTrace.Z -= (3.0f * MaxLegReach); //Should be a function of its potential reach (looking forward in time as well) //2000.f;

	// do the main trace
	GWorld->SingleLineCheck(Hit, WalkerVehicle, EndTrace, StartTrace, TRACE_AllBlocking | TRACE_SingleResult | TRACE_ComplexCollision);
	//DrawDebugLine(StartTrace, EndTrace, 0,0,255,FALSE);
	if (Hit.Time < 1.f)
	{
		if ( (Hit.Location - WalkerVehicle->Location).SizeSquared() > Square(MaxLegReach) )
		{
			// will I be able to reach momentarily?  Look forward a half second.
			const FVector& AnticipatedWalkerLocation = WalkerVehicle->Location + WalkerVehicle->Velocity * 0.5f;
			if ( (Hit.Location - AnticipatedWalkerLocation).SizeSquared() > Square(MaxLegReach) )
			{
				// farther away than leg will reach, fail
				return FALSE;
			}
		}

		StepAnimData[LegID].DesiredFootPosition = Hit.Location - (Hit.Normal * FootEmbedDistance);
		StepAnimData[LegID].DesiredFootPosNormal = Hit.Normal;
		StepAnimData[LegID].DesiredFootPosPhysMaterial = Hit.PhysMaterial;
		StepAnimData[LegID].bNoValidFootHold = FALSE;
		//DrawDebugLine(StepAnimData[LegID].DesiredFootPosition, StepAnimData[LegID].DesiredFootPosition * FVector(0,0,1) * 75.0f, LegID == 0 ? 255 : 0, LegID == 1 ? 255 : 0, LegID == 2 ? 255 : 0, TRUE);
		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

void AUTWalkerBody::CalcDesiredFootLocations()
{
	// desired positions form an equilateral triangle around the base of the walker, with 
	// one vertex directly behind

	const FLOAT LegLength = MaxLegReach * LegSpreadFactor;

	// get XY velocity info
	FVector Vel2D = WalkerVehicle->Velocity;
	Vel2D.Z = 0.f;
	const FLOAT Vel2DMag = Vel2D.Size();
	//FVector Vel2DNorm = Vel2D / Vel2DMag;

	// find distance to ground beneath walker body
	FLOAT HoverDist = WalkerVehicle->WheelSuspensionTravel[WalkerVehicle->CurrentStance] + WalkerVehicle->HoverAdjust[WalkerVehicle->CurrentStance];
	if (WalkerVehicle->Wheels.Num() > 0)
	{
		HoverDist += WalkerVehicle->Wheels(0)->WheelRadius;
	}
	const FLOAT FootRadius = (LegLength > HoverDist) ? appSqrt(Square(LegLength) - Square(HoverDist)) : 0.f;

	FRotator LegsRot;
	GetLegsFacingRot(LegsRot);

	for (INT LegID=0; LegID<WalkerLeg_MAX; ++LegID)
	{
		// adjust positions for velocity, to offset motion during steps and so feet appear to reach
		// forward to pull the walker
		const FVector& VelocityAdjustment = Vel2D * FootPosVelAdjScale[LegID];
		const FVector& OffsetLocal = BaseLegDirLocal[LegID] * FootRadius;
		FVector TraceSeed = WalkerVehicle->Location + WalkerVehicle->LegTraceOffset + TransformLocalToWorld(OffsetLocal, LegsRot) + VelocityAdjustment;
		
	    // we check to see if the previous location of the walker and its legs is the same as it is now.
	    // if it is then we don't need to do the expensive line traces
		const FVector& LegPositionDifference = ( PreviousTraceSeedLocation[LegID] - TraceSeed );
		
		if( LegPositionDifference.Size() > 1.0f )
		{
			PreviousTraceSeedLocation[LegID] = TraceSeed;

			//Try to see if anything is preventing us from reaching all the way out
			FCheckResult HitRes(1.0f);
			if (!GWorld->SingleLineCheck(HitRes, this, TraceSeed, WalkerVehicle->Location + WalkerVehicle->LegTraceOffset, TRACE_World))
			{
				FVector UpVec(0.0f, 0.0f, 1.0f);
				//Only adjust the intersection if we're colliding with non-ground
				if (HitRes.Time < 1.0f && ((HitRes.Normal | UpVec) < 0.15f))
				{
					TraceSeed = HitRes.Location;
				}
			}

			//DrawDebugLine(WalkerVehicle->Location + WalkerVehicle->LegTraceOffset, TraceSeed, 255, 0, 0, FALSE);

			if (!FindGroundForFoot(TraceSeed, LegID))
			{
				// back it up halfway and try again
				TraceSeed += (WalkerVehicle->Location - TraceSeed) * 0.5f;
				if (!FindGroundForFoot(TraceSeed, LegID))
				{
					// back up almost all the way and try one last time
					TraceSeed += (WalkerVehicle->Location - TraceSeed) * 0.9f;
					if (!FindGroundForFoot(TraceSeed, LegID))
					{
						// leg cannot find ground.  dangle.
						StepAnimData[LegID].bNoValidFootHold = TRUE;
					}
				}
			}
		}
	}
}

/** Returns true if walker is stationary but out of balance (as in, it needs to reposition its feet to appear balanced) */
UBOOL AUTWalkerBody::IsUnbalanced() const
{
	UBOOL bStepping = FALSE;

	// are any of the legs stretched to the wig-out limit?
	for (INT i=0; i<3; ++i)	
	{
		if ( ((CurrentFootPosition[i] - WalkerVehicle->Location).Size()) > MaxLegReach )
		{
			// leg stretched too far
			return TRUE;
		}

		if (StepStage[i] >= 0.f)
		{
			bStepping = TRUE;
		}
	}

	// are the legs roughly evenly spaced around the body?
	// only test this if all legs are on the ground
	if (!bStepping)
	{
		FVector VSum(0.f);
		for (INT i=0; i<3; ++i)	
		{
			VSum += (WalkerVehicle->Location - StepAnimData[i].DesiredFootPosition).SafeNormal2D();
		}
		if (VSum.SizeSquared() > 1.f)
		{
			return TRUE;
		}
	}

	return FALSE;
}

void AUTWalkerBody_Scavenger::SetPhysicsOn()
{
	if(Physics == PHYS_None)
	{
		setPhysics(PHYS_RigidBody);
	}
}

void AUTWalkerBody_Scavenger::SetPhysicsOff()
{
	if(Physics != PHYS_None)
	{
		setPhysics(PHYS_None);	
	}
}

void AUTWalkerBody_Scavenger::TickSpecial(float DeltaSeconds)
{
	Super::TickSpecial(DeltaSeconds);

	// set leg attach beam endpoints
	// we check to see if the previous location of the walker and its legs is the same as it is now.
	// if it is then we don't need to update the particle systems.
	if(WalkerVehicle)
	{
		FVector LegSocketLoc;
		FVector CenterOfWalker;
		WalkerVehicle->Mesh->GetSocketWorldLocationAndRotation(SphereCenterName, CenterOfWalker, NULL);

		for (INT Idx=0; Idx < 3; ++Idx)
		{
			SkeletalMeshComponent->GetSocketWorldLocationAndRotation(TopLegSocketName[Idx], LegSocketLoc, NULL);

			if ((PreviousCenterOfWalkerLocation - CenterOfWalker).SizeSquared() > 1.0f ||
				(PreviousLegLocation[Idx] - LegSocketLoc).SizeSquared() > 1.0f)
			{
				// location of the shield relative to the beam
				FVector ShieldLocation = CenterOfWalker - LegSocketLoc; // line from leg to center
				ShieldLocation -= ShieldLocation.SafeNormal() * ShieldRadius; // subtract off from the center to shield radius
				ShieldLocation += LegSocketLoc;

				const FRotator& ShieldRotation = (LegSocketLoc - CenterOfWalker).Rotation();//Rotator(SocketLoc - ShieldLocation);

				OrbConnectionEffect[Idx]->Translation = ShieldLocation;
				OrbConnectionEffect[Idx]->Rotation = ShieldRotation;
				OrbConnectionEffect[Idx]->BeginDeferredUpdateTransform();

				LegAttachBeams[Idx]->SetVectorParameter(LegAttachBeamEndPointParamName, ShieldLocation);
				PreviousLegLocation[Idx] = LegSocketLoc;
			}
		}

		PreviousCenterOfWalkerLocation = CenterOfWalker;
	}
}

void AUTWalkerBody_Scavenger::AnimateLegs( FLOAT DeltaSeconds, UBOOL bIsFalling )
{
	//DrawDebugCoordinateSystem(WalkerVehicle->Location, FVector(1.0f,0.0f,0.0f).Rotation(), 200.0f, FALSE);
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location + Rotation.Vector() * 100.0f, 255,0,0,FALSE); 
	//DrawDebugLine(WalkerVehicle->Location, WalkerVehicle->Location + FRotationMatrix(WalkerVehicle->BodyHandle->GetOrientation()).Rotator().Vector() * 100.0f, 0,255,0,FALSE); 
	
	if ( bIsInBallMode )
	{
		SkeletalMeshComponent->PhysicsWeight = Max(SkeletalMeshComponent->PhysicsWeight-(DeltaSeconds*1.5f),0.0f);
		
		const AUTVehicle_Scavenger* Scav = Cast<AUTVehicle_Scavenger>(WalkerVehicle);
		if (Scav != NULL && Scav->bSpinAttackActive && Scav->bStartedBallMode)
		{
			//Do a line check to get the current surface normal for spinner alignment
			FCheckResult HitRes(1.0f);
			FVector TraceStart(Location.X,Location.Y,Location.Z);
			FVector TraceEnd(TraceStart.X,TraceStart.Y,TraceStart.Z-100);  // got these numbers from UTPawn's GetMaterialBelowFeet()
			if (!GWorld->SingleLineCheck(HitRes, this, TraceEnd, TraceStart, TRACE_World))
			{
				DesiredSurfaceNormal = HitRes.Normal;
			}

			//Smooth approach to the desired normal
			CurrentSurfaceNormal = Lerp(CurrentSurfaceNormal, DesiredSurfaceNormal, 0.15f);
			CurrentSurfaceNormal.Normalize();

			//Do a premultiply of the spinner rotation with the surface alignment
			FVector XAxis, YAxis;
			FRotator SpinRot(0, SpinRotation, 0);
			XAxis = SpinRot.Vector();
			YAxis = CurrentSurfaceNormal ^ XAxis;
			YAxis.Normalize();
			XAxis = YAxis ^ CurrentSurfaceNormal;

			//Create the new rotation for the spinner arms
			FVector Zero(0.0f,0.0f,0.0f);
			FMatrix SpinnerOrientation(XAxis, YAxis, CurrentSurfaceNormal, Zero);

			//Accumulate spin
			SpinRotation += appFloor(DeltaSeconds*spinRate);
			//Increase the rate of spin
			spinRate = Min(spinRate + appFloor(200000.f*DeltaSeconds), 131072);

            //Orient both the geometry and the physics handle
			SetRotation(SpinnerOrientation.Rotator());

            //The physics handle orientation is crucial to picking proper leg positions
            //when we return from ball mode
			WalkerVehicle->BodyHandle->SetOrientation((FQuat)SpinnerOrientation);
		}
		else
		{
			SpinRotation = 0;
			spinRate = 32768;
		}

		FVector NewLoc;
		WalkerVehicle->Mesh->GetSocketWorldLocationAndRotation(SphereCenterName, NewLoc, NULL);
        SetLocation(NewLoc);

		return;
	}
	else if(Physics == PHYS_None)
	{
		FVector NewLoc;
		WalkerVehicle->Mesh->GetSocketWorldLocationAndRotation(SphereCenterName, NewLoc, NULL);
		SetLocation(NewLoc);

        //Bring the actor orientation back to 0,0,0 for physics
		const FRotator LegsRot(0,0,0);
		static float InterpSpeed = 4.0f;
		FRotator NewRotation = RInterpTo(Rotation, LegsRot, DeltaSeconds, InterpSpeed);
		SetRotation(NewRotation);

		//The physics handle orientation is crucial to picking proper leg positions
		//when we return from ball mode
		WalkerVehicle->BodyHandle->SetOrientation(NewRotation.Quaternion());
		return;
	}

	SkeletalMeshComponent->PhysicsWeight = Min(SkeletalMeshComponent->PhysicsWeight+(DeltaSeconds*0.66f),1.0f);
	//debugf(TEXT("Weight: %f -- Strength %f"),SkeletalMeshComponent->PhysicsWeight,ShoulderSkelControl[0]->StrengthTarget);
	if(SkeletalMeshComponent->PhysicsWeight == 1.0f && ShoulderSkelControl[0]->StrengthTarget != 1.f)
	{
		for ( INT LegIdx=0; LegIdx<3; LegIdx++ )
		{
			ShoulderSkelControl[LegIdx]->SetSkelControlActive(TRUE);
		}
	}
	Super::AnimateLegs(DeltaSeconds, bIsFalling);
}


void AUTWalkerBody::AnimateLegs( FLOAT DeltaSeconds, UBOOL bIsFalling )
{
	if ( bIsDead || !WalkerVehicle || !SkeletalMeshComponent )
	{
		// no leg animation when walker is dead
		return;
	}

	// cache current foot locations
	for ( INT i=0; i<3; i++ )
	{
		CurrentFootPosition[i] = SkeletalMeshComponent->GetBoneLocation(FootBoneName[i]);
	}

	if (0)
	{
        //Draw the axis for the foot constraint orientation
		for ( INT i=0; i<3; i++ )
		{
			const FVector& Origin = FootConstraints[i]->Location;
			const FQuat& Rot = FootConstraints[i]->GetOrientation();
			const FQuatRotationTranslationMatrix AMatrix(Rot, Origin);
			DrawDebugLine(Origin, Origin + 200.0f*AMatrix.GetAxis(0), 255, 0, 0);
			DrawDebugLine(Origin, Origin + 200.0f*AMatrix.GetAxis(1), 0, 255, 0);
			DrawDebugLine(Origin, Origin + 200.0f*AMatrix.GetAxis(2), 0, 0, 255);
		}
	}
	if (0)
	{
        //Draw the positions of the leg bones and leg constraints 
		//DrawDebugSphere(WalkerVehicle->Location + WalkerVehicle->LegTraceOffset,30,10,255,255,255,FALSE);
		for (INT LegID = 0; LegID < 3; LegID++)														  
		{
			INT const LegIdx = LegMapping[LegID];
			DrawDebugSphere(CurrentFootPosition[LegIdx], 35, 6, StepStage[LegIdx] == 0 ? 255 : 0, StepStage[LegIdx] == 1 ? 255 : 0, StepStage[LegIdx] == 2 ? 255 : 0, 0);
			DrawDebugSphere(FootConstraints[LegIdx]->Location, 20, 6, FootConstraints[LegIdx]->GrabbedComponent ? 255 : 0,0,0);
		}
	}

	// check for water effects if on client and rendered recently
	if (WorldInfo->NetMode != NM_DedicatedServer && WorldInfo->TimeSeconds - LastRenderTime < 0.2f)
	{
		FMemMark Mark(GMem);
		for (INT i = 0; i < 3; i++)														  
		{
			UBOOL bNowInWater = FALSE;
			for (const FCheckResult* Link = GWorld->Hash->ActorPointCheck(GMem, CurrentFootPosition[i], FVector(0.f,0.f,0.f), TRACE_PhysicsVolumes); Link != NULL; Link = Link->GetNext())
			{
				const APhysicsVolume* const Volume = Cast<APhysicsVolume>(Link->Actor);
				if (Volume != NULL && Volume->bWaterVolume)
				{
					bNowInWater = TRUE;
					break;
				}
			}

			if (bNowInWater != FootInWater[i])
			{
				eventSpawnFootWaterEffect(i);
				FootInWater[i] = bNowInWater;
			}
		}
		Mark.Pop();
	}

	const UBOOL bMoving = (WalkerVehicle->bDriving && WalkerVehicle->IsMoving2D());

	// do we need to reposition the feet because we changed stances?
	UBOOL bRepositionFeetBecauseStanceChanged = FALSE;
	if (WalkerVehicle->CurrentStance != WalkerVehicle->PreviousStance)
	{
		// don't reposition for transitions to crouch
		if (WalkerVehicle->CurrentStance != WalkerStance_Crouched)
		{
			bRepositionFeetBecauseStanceChanged = TRUE;
		}
	}

	if ( bMoving || bRepositionFeetBecauseStanceChanged || (!WalkerVehicle->bDriving && !WalkerVehicle->IsSleeping()) || IsUnbalanced() )
	{
		// if not moving, we'll just skip this and hold where we are
		AssignFootDirections(); 
		CalcDesiredFootLocations();
		SkeletalMeshComponent->bUpdateJointsFromAnimation = TRUE;
	}
	else
	{
		SkeletalMeshComponent->bUpdateJointsFromAnimation = FALSE;
	}

	// debug code for measuring leg reach
	//for (INT i=0; i<3; ++i)
	//{
	//	FLOAT V = (WalkerVehicle->Location - DesiredFootPositionNew[i]).Size();
	//	debugf(TEXT("Leg %d: %f"), i, V);
	//}

	// debug to show desired foot locations
	static UBOOL bShowDesiredFootLocations = FALSE;
	if (bShowDesiredFootLocations)
	{
		DrawDebugSphere(StepAnimData[WalkerLeg_Rear].DesiredFootPosition, 100.f, 6, 255, 0, 0, FALSE);		// rear
		DrawDebugSphere(StepAnimData[WalkerLeg_FrontLeft].DesiredFootPosition, 100.f, 6, 0, 255, 0, FALSE);		// front left
		DrawDebugSphere(StepAnimData[WalkerLeg_FrontRight].DesiredFootPosition, 100.f, 6, 0, 0, 255, FALSE);		// front right
		//	DrawDebugCoordinateSystem(Location, Rotation, 256, FALSE);					// pos/rot of legs actor
		//	DrawDebugCoordinateSystem(WalkerVehicle->Location, WalkerVehicle->Rotation, 256, FALSE);					// pos/rot of legs actor
	}

	// crouching if parked or user presses crouch
	UBOOL const bCrouchedMode = bHasCrouchMode && (!WalkerVehicle->bDriving || WalkerVehicle->bHoldingDuck);

	// tick any active step sequences
	ProcessSteps(DeltaSeconds);

	// see if we have any legs that are overextended or otherwise need to be immediately dealt with
	for ( INT LegID=0; LegID<3; LegID++ )
	{
		INT const LegIdx = LegMapping[LegID];
		if ( (StepStage[LegIdx] < 0) && (IgnoreFoot[LegIdx] == 0) )
		{
			const FLOAT FootDistFromBodySq = (WalkerVehicle->Location - CurrentFootPosition[LegIdx]).SizeSquared();
			if ( FootDistFromBodySq > Square(MaxLegReach) )
			{
				if (StepAnimData[LegID].bNoValidFootHold)
				{
					// stretched too far and no place to go, just release foot and dangle
					FootConstraints[LegIdx]->ReleaseComponent();
				}			
				else
				{
					// do an emergency step to get back into a good place
					const FLOAT DeltaZ = CurrentFootPosition[LegIdx].Z - StepAnimData[LegID].DesiredFootPosition.Z;
					if (DeltaZ < MaxLegReach*0.5f)		// half of leg reach seems like a decent threshold
					{
						// foot below or roughly even with desired loc, do a normal step
						PerformStep((EWalkerLegID)LegID);
					}
					else
					{
						// foot is above desired loc, just bring it down
						BeginStepStage((EWalkerLegID)LegID, 1);
					}
				}
			}
		}
		else if (IgnoreFoot[LegIdx] == 1)
		{
			FootConstraints[LegIdx]->ReleaseComponent();
		}
	}

	// only allow one foot in the air at a time for normal stepping
	INT StepCount = 0;
	for (INT i=0; i<3; ++i)
	{
		if (StepStage[i] >= 0)
		{
			++StepCount;
		}
	}

	if (StepCount == 0)
	{
		FLOAT BestDistSq = 0.f;
		INT BestLegID = -1;

		// see if any foot is too far, if so, move furthest
		// to be clear, we're iterating over the legs in EWalkerLegID space
		for ( INT LegID=0; LegID<3; LegID++ )
		{
			const INT LegIdx = LegMapping[LegID];

			if (IgnoreFoot[LegIdx] == 0)
			{
				const FLOAT FootDistFromIdealSq = (StepAnimData[LegID].DesiredFootPosition - CurrentFootPosition[LegIdx]).SizeSquared2D();

				if ( (FootDistFromIdealSq > Square(MinStepDist)) /*&& (NextStepStageTime[LegIdx] < WorldInfo->TimeSeconds)*/ )
				{
					if ( FootDistFromIdealSq > BestDistSq )
					{
						BestDistSq = FootDistFromIdealSq;
						BestLegID = LegID;
					}
				}
			}
		}

		if ( BestLegID >= 0 )
		{
			//debugf(TEXT("Bestfoot %d at %f"),BestFoot,WorldInfo->TimeSeconds);
			PerformStep((EWalkerLegID)BestLegID);
		}
	}

	// point shoulders toward goal foot positions
	for (INT LegIdx=0; LegIdx<3; ++LegIdx)
	{
		const FVector& ShoulderBoneLoc = SkeletalMeshComponent->GetBoneLocation(ShoulderBoneName[LegIdx]);
		const FVector& ToLookatNorm = (FootConstraints[LegIdx]->Location - ShoulderBoneLoc).SafeNormal();
		ShoulderSkelControl[LegIdx]->DesiredTargetLocation = ShoulderBoneLoc + ToLookatNorm * 256.f;

		// for debugging
		if (0)
		{
			DrawDebugBox(ShoulderSkelControl[LegIdx]->TargetLocation, FVector(16.f,16.f,16.f), 255, 255, 255);
		}
	}

	//Update the constraint orientation so the legs move nicely
	for (INT LegID = 0; LegID<3; LegID++)
	{
		INT const LegIdx = LegMapping[LegID];
		const FQuat& ConstraintOrientation = UpdateConstraintOrientation(WalkerVehicle->Location, CurrentFootPosition[LegIdx], StepAnimData[LegID].DesiredFootPosNormal);
		FootConstraints[LegIdx]->SetOrientation(ConstraintOrientation);
	}
}

/** experimental walker leg code */
void AUTWalkerBody::DoTestStep(INT LegIdx, FLOAT Mag)
{
	if ( (LegIdx >= 0) && (LegIdx < 3)/* && (Mag != 0.f) */)
	{
		PerformStep((EWalkerLegID)LegIdx);
	}
}

/** 
 * Moves specified foot to the specified location.
 * 
 * @param LegIdx Leg index (not LedID) of the foot you want to move.
 * @param Loc Destination position
 * @param SurfaceNormal Normal of the surface at the desired.
 * @param MoveTime How long the interpolation should take.
 */
void AUTWalkerBody::MoveFootToLoc(INT LegIdx, FVector const& Loc, FVector const& SurfaceNormal, FLOAT MoveTime)
{
	// make sure foot component is grabbed
	if (FootConstraints[LegIdx]->GrabbedComponent == NULL)
	{
		//It's safer to get the physics body position because the animation blending may lead to inaccurate bone positions
		//The foot bone name is the same as the rigid body name (at present)
		check(SkeletalMeshComponent);
		FVector FootLocation;
		if (SkeletalMeshComponent->PhysicsAssetInstance && SkeletalMeshComponent->PhysicsAsset)
		{
			URB_BodyInstance* BodyInstance = SkeletalMeshComponent->PhysicsAssetInstance->FindBodyInstance(FootBoneName[LegIdx], SkeletalMeshComponent->PhysicsAsset);
			check(BodyInstance);
			FootLocation = BodyInstance->GetUnrealWorldTM().GetOrigin();	
		}
		else
		{
			warnf(TEXT("MoveFootToLoc grabbed the bone location instead.  SMC %s has a NULL PhysicsAssetInstance."), *SkeletalMeshComponent->GetPathName());
#if !CONSOLE && !SHIPPING_PC_GAME
			appDumpCallStackToLog();
#endif
			FootLocation = SkeletalMeshComponent->GetBoneLocation(FootBoneName[LegIdx]);
		}
		FootConstraints[LegIdx]->GrabComponent(SkeletalMeshComponent, FootBoneName[LegIdx], FootLocation, TRUE);
	}

	if (MoveTime > 0.f)
	{
		FootConstraints[LegIdx]->SetSmoothLocation(Loc, MoveTime);
	}
	else
	{
		FootConstraints[LegIdx]->SetLocation(Loc);
	}

	//Calculate a valid orientation for this foot
	const FQuat& RotQuat = UpdateConstraintOrientation(WalkerVehicle->Location, Loc, SurfaceNormal);
	FootConstraints[LegIdx]->SetOrientation( RotQuat );
}

/** Stop performing a step on the specified leg. */
void AUTWalkerBody::FinishStep(INT LegIdx)
{
	StepStage[LegIdx] = -1;

	if ( WalkerVehicle )
	{
		// Footstep event only if local player controller or close enough
		APlayerController *NearbyPC = WalkerVehicle->Controller ? WalkerVehicle->Controller->GetAPlayerController() : NULL;
		NearbyPC = NearbyPC && NearbyPC->IsLocalPlayerController() ? NearbyPC : NULL;

		if ( !NearbyPC )
		{
			for (FPlayerIterator It(GEngine); It; ++It)
			{
				if(It->Actor && It->Actor->IsLocalPlayerController() && It->Actor->Pawn && ((Location - It->Actor->Pawn->Location).SizeSquared() < Square(MaxFootStepEffectDist)) )
				{
					NearbyPC = It->Actor;
					break;
				}
			}
		}

		if ( NearbyPC && WalkerVehicle->bWasOnGround )
		{
			eventPlayFootStep(LegIdx);
		}
	}
}

/** experimental walker leg code */
void AUTWalkerBody::ProcessSteps(FLOAT DeltaTime)
{
	for (INT LegID=0; LegID<3; ++LegID)
	{
		INT const LegIdx = LegMapping[LegID];
		
		if (StepStage[LegIdx] >= 0)
		{
			if ( (WorldInfo->TimeSeconds > NextStepStageTime[LegIdx]) && (NextStepStageTime[LegIdx] > 0.f) )
			{
				// advance stage
				//debugf(TEXT("ProcessSteps\n\tAdvancing StepStage Leg:%d Stage:%d"), LegIdx, StepStage[LegIdx]+1);
				BeginStepStage((EWalkerLegID)LegID, StepStage[LegIdx]+1);
			}
			else
			{
				// process step stages
				//debugf(TEXT("ProcessSteps\n\tBeginStepStage Leg:%d Stage:%d"), LegIdx, StepStage[LegIdx]);
				switch (StepStage[LegIdx])
				{
				case 0:
				case 1:
					{
						FVector EndInterp = StepAnimData[LegID].DesiredFootPosition;
						EndInterp.Z += FootStepEndLift;
						FootConstraints[LegIdx]->UpdateSmoothLocationWithGoalInterp(EndInterp);
					}
					break;
				case 2:
					{
						const URB_Handle* const FootHandle = FootConstraints[LegIdx];

						FVector GoalPos;
						{
							if (FootHandle->GrabbedComponent == NULL)
							{
								// Foot isn't being moved anywhere, so we're happy where we are
								GoalPos = CurrentFootPosition[LegIdx];
							}
							else if (FootHandle->bInterpolating)
							{
								// handle is moving, goal is where it will end up
								GoalPos = FootHandle->Destination;
							}
							else
							{
								// handle is stationary, goal is where it is
								GoalPos = FootHandle->Location;
							}
						}

						const FLOAT DistSqFromGoal = (CurrentFootPosition[LegIdx] - GoalPos).SizeSquared();

						if (DistSqFromGoal < LandedFootDistSq)
						{
							FinishStep(LegIdx);
						}
						else
						{
							if (FootHandle->bInterpolating)
							{
								FootConstraints[LegIdx]->UpdateSmoothLocation(StepAnimData[LegID].DesiredFootPosition);
							}
							else
							{
								FootConstraints[LegIdx]->SetSmoothLocation(StepAnimData[LegID].DesiredFootPosition, Max(0.01f, NextStepStageTime[LegIdx] - WorldInfo->TimeSeconds));
							}
						}
					}
					break;

				default:
					break;
				}

			}
		}
	}
}


/** Cause specified leg to begin doing a step to its desired location. */
void AUTWalkerBody::PerformStep(EWalkerLegID LegID)
{
	BeginStepStage(LegID, 0);
}


/** Begin executing the specified state of a step sequence. */
void AUTWalkerBody::BeginStepStage(EWalkerLegID LegID, INT StageIdx)
{
	INT const LegIdx = LegMapping[LegID];

	// store it
	StepStage[LegIdx] = StageIdx;

	switch (StageIdx)
	{
	case 0:
		// starting step.  animation does much of the work, but the physics is not strong enough
		// to lift the leg as much as we'd like.  So we augment that moving an rb_handle attached to the foot.
		// In order to create a nice smooth curvy step path for the foot, the handle interpolates towards a moving
		// target.  This target begins FootStepStartLift units over the starting foot location, and ends 
		// FootStepEndLift units above the desired foot location.
		{
			FVector StartInterp = CurrentFootPosition[LegIdx];
			StartInterp.Z += FootStepStartLift;

			FVector EndInterp = StepAnimData[LegID].DesiredFootPosition;
			EndInterp.Z += FootStepEndLift;

			FootConstraints[LegIdx]->SetSmoothLocationWithGoalInterp(StartInterp, EndInterp, StepStageTimes(0));

			// play step anim.
			if (FootStepAnimNode[LegIdx])
			{
				FootStepAnimNode[LegIdx]->PlayAnim();
			}

			// set timer for next stage
			NextStepStageTime[LegIdx] = WorldInfo->TimeSeconds + StepStageTimes(0);
		}
		break;
	case 1:
		// Foot is hovering over our goal location.  Stick it to ground in the goal position by quickly
		// moving the foot handle.
		{
			FootConstraints[LegIdx]->StopGoalInterp();
			MoveFootToLoc(LegIdx, StepAnimData[LegID].DesiredFootPosition, StepAnimData[LegID].DesiredFootPosNormal, StepStageTimes(1));
			NextStepStageTime[LegIdx] = WorldInfo->TimeSeconds + StepStageTimes(1);
		}
		break;
	case 2:
		// All done, just spin here, code elsewhere will detect end of step.
		{
			NextStepStageTime[LegIdx] = WorldInfo->TimeSeconds + StepStageTimes(2);
		}
		break;
	case 3:
		// This is the safety net -- if leg hasn't finished the step by now, force it to finish.
		// if this gets hit, foot will likely try to step again since it never made it to its goal
		FinishStep(LegIdx);
		NextStepStageTime[LegIdx] = 0.f;		// stop advancing
		break;
	default:
		break;
			
	}
}

void UUTWalkerStepHandle::Tick(FLOAT DeltaTime)
{
	// interpolate the handle's goal location and update it, if necessary
	if (InterpFactor < 1.f)
	{
		bInterpolating = TRUE;			// make sure the RB_Handle is still interpolating, even if it gets to where it's going
		InterpFactor += DeltaTime / InterpTime;
		InterpFactor = Min(InterpFactor, 1.f);
		FVector const CurrentHandleGoalLoc = GoalInterpStartLoc + (GoalInterpDelta * InterpFactor);
		UpdateSmoothLocation(CurrentHandleGoalLoc);

		if (0)
		{
			Owner->DrawDebugLine(GoalInterpStartLoc, GoalInterpStartLoc + GoalInterpDelta, 255, 255, 0);
			Owner->DrawDebugLine(Location, Destination, 255, 0, 0);
			Owner->DrawDebugBox(CurrentHandleGoalLoc, FVector(16.f,16.f,16.f), 255, 255, 0);
		}
	}

	Super::Tick(DeltaTime);
}

void UUTWalkerStepHandle::SetSmoothLocationWithGoalInterp(const FVector& StartLoc,const FVector& EndLoc,FLOAT MoveTime)
{
	GoalInterpDelta = EndLoc - StartLoc;
	GoalInterpStartLoc = StartLoc;
	InterpTime = MoveTime;
	InterpFactor = 0.f;

	SetSmoothLocation(StartLoc, MoveTime);
}

void UUTWalkerStepHandle::UpdateSmoothLocationWithGoalInterp(const FVector& NewEndLoc)
{
	GoalInterpDelta = NewEndLoc - GoalInterpStartLoc;
}

void UUTWalkerStepHandle::StopGoalInterp()
{
	InterpFactor = 1.f;
}

BYTE AUTWalkerBody::GetTeamNum()
{
	return WalkerVehicle ? WalkerVehicle->GetTeamNum() : Super::GetTeamNum();
}

