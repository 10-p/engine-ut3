/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "EnginePrivate.h"
#include "DynamicLightEnvironmentComponent.h"

IMPLEMENT_CLASS(UDynamicLightEnvironmentComponent);

/*-----------------------------------------------------------------------------
	The shadow light's distance. Retail puts the point light that casts a light environment's shadow LightDistance
	bounds radii from its owner, whatever lit it: a character's shadow fans out as from a lamp a step away, in
	sunlight too. With [LightEnvironment] ShadowLightFollowsLights (the engine ini; console SHADOWLIGHT) the light
	is as far as the lights it stands for are: the environment's summary keeps their closeness. A lamp by the
	owner still gives the fanned shadow, the sun one with parallel edges.
-----------------------------------------------------------------------------*/

static UBOOL GShadowLightFollowsLights = TRUE;
/** The farthest the shadow light is put, in bounds radii: what stands for infinity. */
static FLOAT GShadowLightMaxDistance = 32.0f;
static UBOOL GShadowLightSettingsLoaded = FALSE;
/** SHADOWLIGHT LOG <frames>: until this frame every shadow light that is made is logged. */
static QWORD GShadowLightLogUntilFrame = 0;

static void LoadShadowLightSettings()
{
	if( !GShadowLightSettingsLoaded && GConfig )
	{
		GConfig->GetBool( TEXT("LightEnvironment"), TEXT("ShadowLightFollowsLights"), GShadowLightFollowsLights, GEngineIni );
		GConfig->GetFloat( TEXT("LightEnvironment"), TEXT("MaxShadowLightDistance"), GShadowLightMaxDistance, GEngineIni );
		GShadowLightMaxDistance = Clamp( GShadowLightMaxDistance, 2.0f, 256.0f );
		GShadowLightSettingsLoaded = TRUE;
	}
}

/** Console: SHADOWLIGHT [<0|1> [<farthest distance in bounds radii>]]: retail's fixed distance, or the lights' own. */
UBOOL LightEnvironmentExec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	if( !ParseCommand( &Cmd, TEXT("SHADOWLIGHT") ) )
	{
		return FALSE;
	}
	LoadShadowLightSettings();
	if( ParseCommand( &Cmd, TEXT("LOG") ) )
	{
		GShadowLightLogUntilFrame = GFrameCounter + Max( appAtoi( Cmd ), 1 );
		return TRUE;
	}
	FString Token;
	if( ParseToken( Cmd, Token, FALSE ) )
	{
		GShadowLightFollowsLights = appAtoi( *Token ) != 0;
		if( ParseToken( Cmd, Token, FALSE ) && appAtof( *Token ) > 0.0f )
		{
			GShadowLightMaxDistance = Clamp( appAtof( *Token ), 2.0f, 256.0f );
		}
		if( GConfig )
		{
			GConfig->SetBool( TEXT("LightEnvironment"), TEXT("ShadowLightFollowsLights"), GShadowLightFollowsLights, GEngineIni );
			GConfig->SetFloat( TEXT("LightEnvironment"), TEXT("MaxShadowLightDistance"), GShadowLightMaxDistance, GEngineIni );
			GConfig->Flush( FALSE, GEngineIni );
		}
	}
	Ar.Logf( TEXT("SHADOWLIGHT %i %g"), GShadowLightFollowsLights ? 1 : 0, GShadowLightMaxDistance );
	Ar.Logf( TEXT("  1. 1 a character's shadow light is as far as the lights it stands for, 0 always a step away (the game's own)") );
	Ar.Logf( TEXT("  2. the farthest it is put, in the character's bounds radii: what a sun is shown as (32)") );
	Ar.Logf( TEXT("  SHADOWLIGHT LOG <frames> logs each shadow light made in the next frames: whose, and how far") );
	return TRUE;
}

/** Compute the direction which the spherical harmonic is highest at. */
static FVector SHGetMaximumDirection(const FSHVector& SH,UBOOL bLowerHemisphere,UBOOL bUpperHemisphere)
{
	// This is an approximation which only takes into account first and second order spherical harmonics.
	FLOAT Z = SH.V[2];
	if(!bLowerHemisphere)
	{
		Z = Max(Z,0.0f);
	}
	if(!bUpperHemisphere)
	{
		Z = Min(Z,0.0f);
	}
	return FVector(
		-SH.V[3],
		-SH.V[1],
		Z
		);
}

/** Compute the direction which the spherical harmonic is lowest at. */
static FVector SHGetMinimumDirection(const FSHVector& SH,UBOOL bLowerHemisphere,UBOOL bUpperHemisphere)
{
	// This is an approximation which only takes into account first and second order spherical harmonics.
	FLOAT Z = -SH.V[2];
	if(!bLowerHemisphere)
	{
		Z = Max(Z,0.0f);
	}
	if(!bUpperHemisphere)
	{
		Z = Min(Z,0.0f);
	}
	return FVector(
		+SH.V[3],
		+SH.V[1],
		Z
		);
}

/** Computes a brightness and a fixed point color from a floating point color. */
static void ComputeLightBrightnessAndColor(const FLinearColor& InLinearColor,FColor& OutColor,FLOAT& OutBrightness)
{
	FLOAT MaxComponent = Max(DELTA,Max(InLinearColor.R,Max(InLinearColor.G,InLinearColor.B)));
	OutColor = InLinearColor / MaxComponent;
	OutBrightness = MaxComponent;
}

/** Clamps each color component above 0. */
static FLinearColor GetPositiveColor(const FLinearColor& Color)
{
	return FLinearColor(
		Max(Color.R,0.0f),
		Max(Color.G,0.0f),
		Max(Color.B,0.0f),
		Color.A
		);
}

/**
 * Calculates the intensity to use for a light that minimizes Dot(RemainingLightEnvironment,RemainingLightEnvironment),
 * given RemainingLightEnvironment = LightEnvironment - UnitLightFunction * <resulting intensity>.
 * In other words, it tries to set a light intensity that accounts for as much of the light environment as possible given UnitLightFunction.
 * @param LightEnvironment - The light environment to subtract the light function from.
 * @param UnitLightFunction - The incident lighting that would result from a light intensity of 1.
 * @return The light intensity that minimizes the light remaining in the environment.
 */
static FLinearColor GetLightIntensity(const FSHVectorRGB& LightEnvironment,const FSHVector& UnitLightFunction)
{
	return GetPositiveColor(Dot(LightEnvironment,UnitLightFunction) / Dot(UnitLightFunction,UnitLightFunction));
}

/** Remove skylighting from a light environment. */
static void ExtractEnvironmentSkyLight(FSHVectorRGB& LightEnvironment,FLinearColor& OutSkyColor,UBOOL bLowerHemisphere,UBOOL bUpperHemisphere)
{
	// Set up SH coefficients representing incident lighting from a sky light of unit brightness.
	FSHVector SkyFunction;
	if(bLowerHemisphere)
	{
		SkyFunction += FSHVector::LowerSkyFunction();
	}
	if(bUpperHemisphere)
	{
		SkyFunction += FSHVector::UpperSkyFunction();
	}

	// Calculate the sky light intensity.
	const FLinearColor Intensity = GetLightIntensity(LightEnvironment,SkyFunction);
	if(Intensity.R > 0.0f || Intensity.G > 0.0f || Intensity.B > 0.0f)
	{
		OutSkyColor += Intensity;
		LightEnvironment -= SkyFunction * Intensity;
	}
}

/** Adds a skylight to a light environment. */
static void AddSkyLightEnvironment(const USkyLightComponent* SkyLight,FSHVectorRGB& OutLightEnvironment)
{
	OutLightEnvironment = OutLightEnvironment +
		FSHVector::UpperSkyFunction() * (FLinearColor(SkyLight->LightColor) * SkyLight->Brightness) +
		FSHVector::LowerSkyFunction() * (FLinearColor(SkyLight->LowerColor) * SkyLight->LowerBrightness);
}

/** Reflects the given light environment. */
static FSHVectorRGB ReflectEnvironment(const FSHVectorRGB& LightEnvironment)
{
	FSHVectorRGB Result;
	for(INT BasisIndex = 0;BasisIndex < MAX_SH_BASIS;BasisIndex++)
	{
		// Inverting all but the first coefficient reflects the light environment.
		const FLOAT BasisScale = BasisIndex == 0 ? +1.0f : -1.0f;
		Result.R.V[BasisIndex] = LightEnvironment.R.V[BasisIndex] * BasisScale;
		Result.G.V[BasisIndex] = LightEnvironment.G.V[BasisIndex] * BasisScale;
		Result.B.V[BasisIndex] = LightEnvironment.B.V[BasisIndex] * BasisScale;
	}
	return Result;
}

FDynamicLightEnvironmentState::FDynamicLightEnvironmentState(UDynamicLightEnvironmentComponent* InComponent):
	Component(InComponent)
,	PredictedOwnerPosition(0,0,0)
,	LastUpdateTime(0)
,	InvisibleUpdateTime(InComponent->InvisibleUpdateTime)
,	MinTimeBetweenFullUpdates(InComponent->MinTimeBetweenFullUpdates)
,	bFirstFullUpdate(TRUE)
{
	// Initialize the random light visibility sample points.
	const INT NumLightVisibilitySamplePoints = Component->NumVolumeVisibilitySamples;
	LightVisibilitySamplePoints.Empty(NumLightVisibilitySamplePoints);
	for(INT PointIndex = 1;PointIndex < NumLightVisibilitySamplePoints;PointIndex++)
	{
		// (drawn last to first, as Visual C++ evaluates a call's arguments: the same points on every platform)
		const FLOAT RandZ = appSRand(), RandY = appSRand(), RandX = appSRand();
		LightVisibilitySamplePoints.AddItem(
			FVector(
				-1.0f + 2.0f * RandX,
				-1.0f + 2.0f * RandY,
				-1.0f + 2.0f * RandZ
				)
			);
	}

	// Always place one sample at the center of the owner's bounds.
	LightVisibilitySamplePoints.AddItem(FVector(0,0,0));
}

void FDynamicLightEnvironmentState::UpdateOwner()
{
	AActor* Owner = Component->GetOwner();
	check(Owner);
	check(Owner->AllComponents.ContainsItem(Component));

	// Ensure that the owner's other components have been attached before we gather their attributes.
	for(INT ComponentIndex = 0;ComponentIndex < Owner->Components.Num();ComponentIndex++)
	{
		UActorComponent* Component = Owner->Components(ComponentIndex);
		if(Component && !Component->IsAttached())
		{
			Component->ConditionalAttach(GWorld->Scene,Owner,Owner->LocalToWorld());
		}
	}

	// Find the owner's bounds and lighting channels.
	const FBoxSphereBounds PreviousOwnerBounds = OwnerBounds;
	OwnerBounds = FBoxSphereBounds(Owner->Location,FVector(0,0,0),50);
	OwnerLightingChannels.Bitfield = 0;
	OwnerLightingChannels.bInitialized = TRUE;
	for(INT ComponentIndex = 0;ComponentIndex < Owner->AllComponents.Num();ComponentIndex++)
	{
		UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Owner->AllComponents(ComponentIndex));

		// Only look at primitives which use this light environment.
		if(Primitive && Primitive->LightEnvironment == Component)
		{
			// Add the primitive's bounds to the composite owner bounds.
			OwnerBounds = OwnerBounds + Primitive->Bounds;

			// Add the primitive's lighting channels to the composite owner lighting channels.
			OwnerLightingChannels.Bitfield |= Primitive->LightingChannels.Bitfield;
		}
	}

	// Find the owner's package.
	OwnerPackage = Owner->GetOutermost();

	PredictedOwnerPosition = OwnerBounds.Origin;
}

void FDynamicLightEnvironmentState::UpdateStaticEnvironment()
{
	SCOPE_CYCLE_COUNTER(STAT_UpdateStaticEnvironmentTime);
	INC_DWORD_STAT(STAT_StaticEnvironmentUpdates);

	// Reset as the below code is going to accumulate from scratch.
	NewStaticLightEnvironment = FSHVectorRGB();
	NewStaticShadowEnvironment	= FSHVectorRGB();
	NewStaticShadowCloseness = FSHVector();

	// Iterate over static lights and update the static light environment.
	const INT MaxStaticLightIndex = GWorld->StaticLightList.GetMaxIndex();
	for(TSparseArray<ULightComponent*>::TConstIterator LightIt(GWorld->StaticLightList);LightIt;++LightIt)
	{
		const ULightComponent* Light = *LightIt;

		// Add static light to static light environment
		AddLightToEnvironment( Light, NewStaticLightEnvironment, NewStaticShadowEnvironment, NewStaticShadowCloseness, PredictedOwnerPosition );
	}

	// Add the ambient glow.
	NewStaticLightEnvironment += FSHVector::AmbientFunction() * (Component->AmbientGlow * 4.0f);

	// Add the ambient shadow source.
	const FSHVector AmbientShadowSH = SHBasisFunction(Component->AmbientShadowSourceDirection.SafeNormal());
	NewStaticShadowEnvironment += AmbientShadowSH * Component->AmbientShadowColor;
}

void FDynamicLightEnvironmentState::UpdateDynamicEnvironment()
{
	// If we're using composite dynamic lights, add them to the light environment.  Otherwise, the lights are attached directly.
	if( GSystemSettings.bUseCompositeDynamicLights )
	{
		SCOPE_CYCLE_COUNTER(STAT_UpdateDynamicEnvironmentTime);
		INC_DWORD_STAT(STAT_DynamicEnvironmentUpdates);
		
		DynamicLightEnvironment = FSHVectorRGB();
		DynamicShadowEnvironment = FSHVectorRGB();
		DynamicShadowCloseness = FSHVector();

		// Iterate over dynamic lights and update the dynamic light environment.
		const INT MaxDynamicLightIndex = GWorld->DynamicLightList.GetMaxIndex();
		for(TSparseArray<ULightComponent*>::TConstIterator LightIt(GWorld->DynamicLightList);LightIt;++LightIt)
		{
			ULightComponent* Light = *LightIt;

			// Add the dynamic light to the light environment.
			AddLightToEnvironment(Light,DynamicLightEnvironment,DynamicShadowEnvironment,DynamicShadowCloseness,OwnerBounds.Origin);
		}
	}
}

void FDynamicLightEnvironmentState::UpdateEnvironmentInterpolation(FLOAT DeltaTime,FLOAT TimeBetweenUpdates)
{
	SCOPE_CYCLE_COUNTER(STAT_UpdateEnvironmentInterpolationTime);

	// Smoothly interpolate the static light set.
	const FLOAT RemainingTransitionTime = Max(DELTA,LastUpdateTime + TimeBetweenUpdates - GWorld->GetTimeSeconds());
	const FLOAT TransitionAlpha = Clamp(DeltaTime / RemainingTransitionTime,0.0f,1.0f);
	StaticLightEnvironment = StaticLightEnvironment * (1.0f - TransitionAlpha) + NewStaticLightEnvironment * TransitionAlpha;
	StaticShadowEnvironment = StaticShadowEnvironment * (1.0f - TransitionAlpha) + NewStaticShadowEnvironment * TransitionAlpha;
	StaticShadowCloseness = StaticShadowCloseness * (1.0f - TransitionAlpha) + NewStaticShadowCloseness * TransitionAlpha;
}

void FDynamicLightEnvironmentState::Update()
{
	UpdateOwner();
	UpdateStaticEnvironment();

	if(Component->bDynamic)
	{
		UpdateDynamicEnvironment();
	}

	// Immediately transition to the newly computed light environment.
	StaticLightEnvironment = NewStaticLightEnvironment;
	StaticShadowEnvironment = NewStaticShadowEnvironment;
	StaticShadowCloseness = NewStaticShadowCloseness;

	// Update the lights from the environment.
	CreateEnvironmentLightList();
}

void FDynamicLightEnvironmentState::Tick(FLOAT DeltaTime)
{
	INC_DWORD_STAT(STAT_NumEnvironments);

	const FVector PreviousPredictedOwnerPosition = PredictedOwnerPosition;
	const FBoxSphereBounds PreviousOwnerBounds = OwnerBounds;

	if(bFirstFullUpdate)
	{
		// The first time a light environment is ticked, perform a full update.
		Update();
		bFirstFullUpdate = FALSE;
	}
	else if(!bFirstFullUpdate && Component->bDynamic)
	{
		// Update the owner bounds and other info.
		UpdateOwner();

		// Determine the distance of the light environment's owner from the closest local player's view.
		FLOAT MinPlayerDistanceSquared = 0.0f;
		if(GIsGame)
		{
			MinPlayerDistanceSquared = Square(WORLD_MAX);
			for(INT PlayerIndex = 0;PlayerIndex < GEngine->GamePlayers.Num();PlayerIndex++)
			{
				if(GEngine->GamePlayers(PlayerIndex))
				{
					const FVector& PlayerViewLocation = GEngine->GamePlayers(PlayerIndex)->LastViewLocation;
					MinPlayerDistanceSquared = Min(MinPlayerDistanceSquared,(PlayerViewLocation - OwnerBounds.Origin).SizeSquared());
				}
			}
		}
		const FLOAT FullSpeedUpdateMaxDistance = Max(DELTA,OwnerBounds.SphereRadius * 2.0f);
		const FLOAT TimeBetweenUpdatesDistanceFactor = Clamp(appSqrt(MinPlayerDistanceSquared) / FullSpeedUpdateMaxDistance,1.0f,10.0f);

		// Determine if the light environment's primitives have been rendered in the last second.
		const FLOAT CurrentTime			= GWorld->GetTimeSeconds();
		const FLOAT TimeSinceLastUpdate	= CurrentTime - LastUpdateTime;
		const UBOOL bVisible = (CurrentTime - Component->LastRenderTime) < 1.0f;
		const FLOAT TimeBetweenUpdatesVisibilityFactor = bVisible ?
			MinTimeBetweenFullUpdates :
			InvisibleUpdateTime;

		// Only update the light environment if it's visible, or it hasn't been updated for the last InvisibleUpdateTime seconds.
		const FLOAT TimeBetweenUpdates = TimeBetweenUpdatesVisibilityFactor * TimeBetweenUpdatesDistanceFactor;
		const UBOOL bDynamicUpdateNeeded = TimeSinceLastUpdate > TimeBetweenUpdates;
		UBOOL bPerformFullUpdate = FALSE;
		if(bDynamicUpdateNeeded)
		{
			LastUpdateTime = CurrentTime;

			// Only perform an update of the static light environment after the first update if the primitive has moved.
			if( (PredictedOwnerPosition != PreviousPredictedOwnerPosition) 
			||	(OwnerBounds.SphereRadius != PreviousOwnerBounds.SphereRadius) )
			{
				UpdateStaticEnvironment();
			}

			// Spread out updating light environments over several frames to avoid frame time spikes for level
			// placed light environments that start being ticked on the same frame.
			InvisibleUpdateTime = Component->InvisibleUpdateTime * (0.8 + 0.4 * appSRand());
			MinTimeBetweenFullUpdates	= Component->MinTimeBetweenFullUpdates * (0.8 + 0.4 * appSRand());
		}

		// Update the light environment.
		UpdateDynamicEnvironment();

		// Interpolate toward the previously calculated light environment state.
		UpdateEnvironmentInterpolation(DeltaTime,TimeBetweenUpdates);

		// When the owner is visible, create lights to represent the environment.
		if(bVisible)
		{
			CreateEnvironmentLightList();
		}
	}
}

void FDynamicLightEnvironmentState::CreateRepresentativeLight(FSHVectorRGB& RemainingLightEnvironment,UBOOL bCastLight,UBOOL bCastShadows,const FSHVector* Closeness) const
{
	// Find the direction in the light environment with the highest luminance.
	FSHVector RemainingLuminance = RemainingLightEnvironment.GetLuminance();
	FVector MaxDirection = SHGetMaximumDirection(RemainingLuminance,TRUE,TRUE);
	if(MaxDirection.SizeSquared() >= DELTA)
	{
		// Calculate the light intensity for this direction.
		FSHVector UnitLightSH = SHBasisFunction(MaxDirection.SafeNormal());

		const FLinearColor Intensity = GetLightIntensity(RemainingLightEnvironment,UnitLightSH).Desaturate(Component->LightDesaturation);

		if(Intensity.R > 0.0f || Intensity.G > 0.0f || Intensity.B > 0.0f)
		{
			// The shadow light as far as the lights of this direction are: their mean closeness, each light weighing
			// what it adds to the environment there. Never closer than retail puts it, and no farther than stands
			// for infinity.
			const FLOAT RetailLightDistance = OwnerBounds.SphereRadius * Component->LightDistance;
			FLOAT LightDistance = RetailLightDistance;
			LoadShadowLightSettings();
			if( Closeness && GShadowLightFollowsLights )
			{
				const FLOAT DirectionWeight = Dot(RemainingLuminance,UnitLightSH);
				const FLOAT DirectionCloseness = Max(Dot(*Closeness,UnitLightSH),0.0f);
				const FLOAT MaxLightDistance = OwnerBounds.SphereRadius * Max(GShadowLightMaxDistance,Component->LightDistance);
				LightDistance = (DirectionWeight > DELTA && DirectionCloseness * MaxLightDistance > DirectionWeight)
					? Max(DirectionWeight / DirectionCloseness,RetailLightDistance)
					: MaxLightDistance;
			}

			// Remove this light from the environment.
			RemainingLightEnvironment -= UnitLightSH * Intensity;

			// Construct a directional light to represent the brightest direction of the remaining light environment.
			UPointLightComponent* Light = AllocateLight<UPointLightComponent>();
			const FVector LightDirection = MaxDirection.SafeNormal();
			const FVector LightPosition = OwnerBounds.Origin + LightDirection * LightDistance;
			Light->LightingChannels = OwnerLightingChannels;
			// (the shadow ends as far past the owner as it does with the light at retail's distance)
			const FLOAT ShadowReach = OwnerBounds.SphereRadius * (Component->ShadowDistance + 2);
			Light->Radius = LightDistance + ShadowReach;
			Light->LightEnvironment = Component;

			if( bCastLight )
			{
				const FLOAT RadialAttenuation = appPow(Max(1.0f - ((LightPosition - OwnerBounds.Origin) / Light->Radius).SizeSquared(),0.0f),Light->FalloffExponent);
				FLinearColor LinearLightColor = Intensity / RadialAttenuation;
				ComputeLightBrightnessAndColor(LinearLightColor,Light->LightColor,Light->Brightness);
			}
			else
			{
				Light->Brightness = 0.0f;
			}

			Light->CastShadows = bCastShadows;
			if(bCastShadows)
			{
				Light->LightShadowMode = LightShadow_Modulate;
				Light->ShadowFalloffExponent = 1.0f / 3.0f;
				Light->ModShadowFadeoutTime = Component->ModShadowFadeoutTime;
				Light->ModShadowFadeoutExponent = Component->ModShadowFadeoutExponent;
				Light->ShadowFilterQuality = Component->ShadowFilterQuality;

				// Choose a ModShadowColor based on the percent of the light environment that this light represents.
				FLinearColor RemainingIntensity = GetLightIntensity(RemainingLightEnvironment,FSHVector::AmbientFunction());
				Light->ModShadowColor.R = Min(1.0f,RemainingIntensity.R / Max(RemainingIntensity.R + Intensity.R,DELTA));
				Light->ModShadowColor.G = Min(1.0f,RemainingIntensity.G / Max(RemainingIntensity.G + Intensity.G,DELTA));
				Light->ModShadowColor.B = Min(1.0f,RemainingIntensity.B / Max(RemainingIntensity.B + Intensity.B,DELTA));

				if( LightDistance > RetailLightDistance )
				{
					// A modulated shadow fades with the distance from its light as a part of the light's radius
					// (ModShadowCommon.usf: (1 - (d / Radius)^2) ^ exponent between white and the shadow's colour), so
					// from a far light it would be all but faded where it begins. The exponent and the colour are set
					// so that the shadow is as dark at the owner's far side as with the light at retail's distance:
					// the exponent retail's or as near it as a black shadow colour allows (a lower one fades later
					// and faster), then the colour for what is left.
					const FLOAT OwnerFarSide = OwnerBounds.SphereRadius;
					const FLOAT RetailFade = appPow( 1.0f - Square( (RetailLightDistance + OwnerFarSide) / (RetailLightDistance + ShadowReach) ), Light->ShadowFalloffExponent );
					const FLOAT FarFadeBase = Clamp( 1.0f - Square( (LightDistance + OwnerFarSide) / Light->Radius ), 0.0001f, 0.9999f );
					const FLOAT DarkestWanted = RetailFade * (1.0f - Min(Light->ModShadowColor.R,Min(Light->ModShadowColor.G,Light->ModShadowColor.B)));
					if( DarkestWanted > DELTA )
					{
						Light->ShadowFalloffExponent = Min( Light->ShadowFalloffExponent, appLoge(Min(DarkestWanted,0.9999f)) / appLoge(FarFadeBase) );
						const FLOAT FarFade = appPow( FarFadeBase, Light->ShadowFalloffExponent );
						Light->ModShadowColor.R = Clamp( 1.0f - (1.0f - Light->ModShadowColor.R) * RetailFade / FarFade, 0.0f, 1.0f );
						Light->ModShadowColor.G = Clamp( 1.0f - (1.0f - Light->ModShadowColor.G) * RetailFade / FarFade, 0.0f, 1.0f );
						Light->ModShadowColor.B = Clamp( 1.0f - (1.0f - Light->ModShadowColor.B) * RetailFade / FarFade, 0.0f, 1.0f );
					}
				}
				if( GFrameCounter < GShadowLightLogUntilFrame )
				{
					debugf( TEXT("ShadowLight: %s: %.1f bounds radii away (retail %.1f), from %.2f %.2f %.2f, fade exponent %.3f, colour %.2f %.2f %.2f"),
						Component->GetOwner() ? *Component->GetOwner()->GetName() : TEXT("?"), LightDistance / Max(OwnerBounds.SphereRadius,DELTA), Component->LightDistance,
						LightDirection.X, LightDirection.Y, LightDirection.Z, Light->ShadowFalloffExponent, Light->ModShadowColor.R, Light->ModShadowColor.G, Light->ModShadowColor.B );
				}
			}
			
			// Attach the light after it is associated with the light environment to ensure it is only attached once.
			Light->ConditionalAttach(Component->GetScene(),NULL,FTranslationMatrix(LightPosition));
		}
	}
}

void FDynamicLightEnvironmentState::DetachRepresentativeLights() const
{
	// Detach the environment's representative lights.
	for(INT LightIndex = 0;LightIndex < RepresentativeLightPool.Num();LightIndex++)
	{
		RepresentativeLightPool(LightIndex)->ConditionalDetach();
	}
}

void FDynamicLightEnvironmentState::CreateEnvironmentLightList() const
{
	SCOPE_CYCLE_COUNTER(STAT_CreateLightsTime);

	FSHVectorRGB RemainingLightEnvironment = StaticLightEnvironment + DynamicLightEnvironment;

	// Detach the old representative lights.
	DetachRepresentativeLights();

	// Create a point light that is representative of the light environment.
	// (a renderer that draws no pass per light takes that light's direction and colour in its base pass instead)
	FVector BaseLightDirection(0,0,0);
	FLinearColor BaseLightColor(FLinearColor::Black);
	if( !GRHINoLightPasses )
	{
		CreateRepresentativeLight(RemainingLightEnvironment,TRUE,FALSE);
	}
	else
	{
		ExtractBaseLight(RemainingLightEnvironment,BaseLightDirection,BaseLightColor);
	}

	// Create a shadow-only point light that is representative of the shadow-casting light environment.
	if( Component->bCastShadows && GSystemSettings.bAllowLightEnvironmentShadows && !GRHINoLightPasses )
	{
		FSHVectorRGB RemainingShadowLightEnvironment = StaticShadowEnvironment + DynamicShadowEnvironment;
		const FSHVector ShadowCloseness = StaticShadowCloseness + DynamicShadowCloseness;
		CreateRepresentativeLight(RemainingShadowLightEnvironment,FALSE,TRUE,&ShadowCloseness);
	}

	// Move as much light as possible into the sky light.
	FLinearColor LowerSkyLightColor(FLinearColor::Black);
	FLinearColor UpperSkyLightColor(FLinearColor::Black);
	ExtractEnvironmentSkyLight(RemainingLightEnvironment,UpperSkyLightColor,FALSE,TRUE);
	ExtractEnvironmentSkyLight(RemainingLightEnvironment,LowerSkyLightColor,TRUE,FALSE);

	// Create a sky light for the lights not represented by the directional lights.
	USkyLightComponent* SkyLight = AllocateLight<USkyLightComponent>();
	SkyLight->LightingChannels = OwnerLightingChannels;
	SkyLight->LightEnvironment = Component;

	// Desaturate sky light color and add ambient glow afterwards.
	UpperSkyLightColor = UpperSkyLightColor.Desaturate( Component->LightDesaturation );
	LowerSkyLightColor = LowerSkyLightColor.Desaturate( Component->LightDesaturation );

	// Convert linear color to color and brightness pair.
	ComputeLightBrightnessAndColor(UpperSkyLightColor,SkyLight->LightColor,SkyLight->Brightness);
	ComputeLightBrightnessAndColor(LowerSkyLightColor,SkyLight->LowerColor,SkyLight->LowerBrightness);

	// Attach the skylight after it is associated with the light environment to ensure it is only attached once.
	SkyLight->ConditionalAttach(Component->GetScene(),NULL,FMatrix::Identity);

	// (after the sky light: the scene has a record of the environment by then)
	if( GRHINoLightPasses && Component->GetScene() )
	{
		Component->GetScene()->SetLightEnvironmentBaseLight(Component,BaseLightDirection,BaseLightColor);
	}
}

void FDynamicLightEnvironmentState::ExtractBaseLight(FSHVectorRGB& RemainingLightEnvironment,FVector& OutDirection,FLinearColor& OutColor) const
{
	OutDirection = FVector(0,0,0);
	OutColor = FLinearColor::Black;
	const FVector MaxDirection = SHGetMaximumDirection(RemainingLightEnvironment.GetLuminance(),TRUE,TRUE);
	if( MaxDirection.SizeSquared() >= DELTA )
	{
		const FSHVector UnitLightSH = SHBasisFunction(MaxDirection.SafeNormal());
		const FLinearColor Intensity = GetLightIntensity(RemainingLightEnvironment,UnitLightSH).Desaturate(Component->LightDesaturation);
		if( Intensity.R > 0.0f || Intensity.G > 0.0f || Intensity.B > 0.0f )
		{
			RemainingLightEnvironment -= UnitLightSH * Intensity;
			OutDirection = MaxDirection.SafeNormal();
			OutColor = Intensity;
		}
	}
}

void FDynamicLightEnvironmentState::AddReferencedObjects(TArray<UObject*>& ObjectArray)
{
	// Add the light environment's representative lights.
	for(INT LightIndex = 0;LightIndex < RepresentativeLightPool.Num();LightIndex++)
	{
		UObject::AddReferencedObject(ObjectArray,RepresentativeLightPool(LightIndex));
	}
}

UBOOL FDynamicLightEnvironmentState::IsLightVisible(const ULightComponent* Light,const FVector& OwnerPosition,FLOAT& OutVisibilityFactor)
{
	SCOPE_CYCLE_COUNTER(STAT_LightVisibilityTime);

	// Sky lights are always visible.
	if(Light->IsA(USkyLightComponent::StaticClass()))
	{
		OutVisibilityFactor = 1.0f;
		return TRUE;
	}

	// Lights which don't cast static shadows are always visible.
	if(!Light->CastShadows || !Light->CastStaticShadows)
	{
		OutVisibilityFactor = 1.0f;
		return TRUE;
	}

	// Get the owning actor
	AActor* OwnerActor = Component ? Component->GetOwner() : NULL;

	// Compute light visibility for one or more points within the owner's bounds.
	INT NumVisibleSamples = 0;
	for(INT SampleIndex = 0;SampleIndex < LightVisibilitySamplePoints.Num();SampleIndex++)
	{
		// Determine a random point to test visibility for in the owner's bounds.
		const FVector VisibilityTestPoint = PredictedOwnerPosition + LightVisibilitySamplePoints(SampleIndex) * OwnerBounds.BoxExtent;

		// Determine the direction from the primitive to the light.
		FVector4 LightPosition = Light->GetPosition();
		FVector LightVector = (FVector)LightPosition - VisibilityTestPoint * LightPosition.W;

		// Check the line between the light and the primitive's origin for occlusion.
		FCheckResult Hit(1.0f);
		const UBOOL bPointIsLit = GWorld->SingleLineCheck(
			Hit,
			OwnerActor,
			VisibilityTestPoint,
			VisibilityTestPoint + LightVector,
			TRACE_Level|TRACE_Actors|TRACE_ShadowCast|TRACE_StopAtAnyHit,
			FVector(0,0,0),
			const_cast<ULightComponent*>(Light)
			);
		if(bPointIsLit)
		{
			NumVisibleSamples++;
		}
	}

	OutVisibilityFactor = (FLOAT)NumVisibleSamples / (FLOAT)LightVisibilitySamplePoints.Num();

	return OutVisibilityFactor > 0.0f;
}

template<typename LightType>
LightType* FDynamicLightEnvironmentState::AllocateLight() const
{
	// Try to find an unattached light of matching type in the representative light pool.
	for(INT LightIndex = 0;LightIndex < RepresentativeLightPool.Num();LightIndex++)
	{
		ULightComponent* Light = RepresentativeLightPool(LightIndex);
		if(Light && !Light->IsAttached() && Light->IsA(LightType::StaticClass()))
		{
			return CastChecked<LightType>(Light);
		}
	}

	// Create a new light.
	LightType* NewLight = ConstructObject<LightType>(LightType::StaticClass(),Component);
	RepresentativeLightPool.AddItem(NewLight);
	return NewLight;
}

UBOOL FDynamicLightEnvironmentState::DoesLightAffectOwner(const ULightComponent* Light,const FVector& OwnerPosition)
{
	// Skip disabled lights.
	if(!Light->bEnabled)
	{
		return FALSE;
	}

	// Use the CompositeDynamic lighting channel as the Dynamic lighting channel. 
	FLightingChannelContainer ConvertedLightingChannels = Light->LightingChannels;
	ConvertedLightingChannels.Dynamic = FALSE;
	if(ConvertedLightingChannels.CompositeDynamic)
	{
		ConvertedLightingChannels.CompositeDynamic = FALSE;
		ConvertedLightingChannels.Dynamic = TRUE;
	}

	// Skip lights which don't affect the owner's lighting channels.
	if(!ConvertedLightingChannels.OverlapsWith(OwnerLightingChannels))
	{
		return FALSE;
	}

	// Skip lights which don't affect the owner's level.
	if(!Light->AffectsLevel(OwnerPackage))
	{
		return FALSE;
	}

	// Skip lights which don't affect the owner's predicted bounds.
	if(!Light->AffectsBounds(FBoxSphereBounds(OwnerPosition,OwnerBounds.BoxExtent,OwnerBounds.SphereRadius)))
	{
		return FALSE;
	}

	return TRUE;
}

void FDynamicLightEnvironmentState::AddLightToEnvironment(const ULightComponent* Light, FSHVectorRGB& LightEnvironment, FSHVectorRGB& ShadowEnvironment, FSHVector& ShadowCloseness,const FVector& OwnerPosition)
{
	// Determine whether the light affects the owner, and its visibility factor.
	FLOAT VisibilityFactor;
	if(DoesLightAffectOwner(Light,OwnerPosition) && IsLightVisible(Light,OwnerPosition,VisibilityFactor))
	{
		if(Light->IsA(USkyLightComponent::StaticClass()))
		{
			const USkyLightComponent* SkyLight = ConstCast<USkyLightComponent>(Light);

			// Add the sky light SH to the light environment SH.
			AddSkyLightEnvironment(SkyLight,LightEnvironment);

			if(Light->bCastCompositeShadow)
			{
				// Add the sky light SH to the shadow casting environment SH.
				AddSkyLightEnvironment(SkyLight,ShadowEnvironment);
			}
		}
		else
		{
			// Determine the direction from the primitive to the light.
			FVector4 LightPosition = Light->GetPosition();
			FVector LightVector = (FVector)LightPosition - OwnerPosition * LightPosition.W;

			// Compute the light's intensity at the actor's origin.
			const FLinearColor Intensity = Light->GetDirectIntensity(OwnerPosition) * VisibilityFactor;
			const FSHVectorRGB IndividualLightEnvironment = SHBasisFunction(LightVector.SafeNormal()) * Intensity;

			// Add the light to the light environment SH.
			LightEnvironment += IndividualLightEnvironment;

			if(Light->bCastCompositeShadow)
			{
				// Add the light to the shadow casting environment SH.
				ShadowEnvironment += IndividualLightEnvironment;

				// And how close it is: nothing for a light at infinity (a directional light's position has w 0).
				const FLOAT Distance = LightVector.Size();
				if( LightPosition.W > 0.0f && Distance > DELTA )
				{
					ShadowCloseness += IndividualLightEnvironment.GetLuminance() * (1.0f / Distance);
				}
			}
		}
	}
}

void UDynamicLightEnvironmentComponent::FinishDestroy()
{
	Super::FinishDestroy();

	// Clean up the light environment's state.
	delete State;
	State = NULL;
}

void UDynamicLightEnvironmentComponent::AddReferencedObjects(TArray<UObject*>& ObjectArray)
{
	Super::AddReferencedObjects(ObjectArray);

	if(State)
	{
		State->AddReferencedObjects(ObjectArray);
	}
}

void UDynamicLightEnvironmentComponent::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	if(!Ar.IsSaving() && !Ar.IsLoading())
	{
		// If serialization is being used to find references for garbage collection, use AddReferencedObjects to gather a list to serialize.
		TArray<UObject*> ReferencedObjects;
		AddReferencedObjects(ReferencedObjects);
		Ar << ReferencedObjects;
	}
}

void UDynamicLightEnvironmentComponent::Tick(FLOAT DeltaTime)
{
	Super::Tick(DeltaTime);

	if(bEnabled)
	{
		// Update the light environment's state.
		check(State);
		State->Tick(DeltaTime);
	}
}

void UDynamicLightEnvironmentComponent::Attach()
{
	Super::Attach();

	if(bEnabled)
	{
		// Initialize the light environment's state the first time it's attached.
		if(!State)
		{
			State = new FDynamicLightEnvironmentState(this);
		}

		// Outside the game we're not ticked, so update the light environment on attach.
		if(!GIsGame)
		{
			State->Update();
		}

		// Add the light environment to the world's list, so it can be updated when static lights change.
		if(!GIsGame && Scene->GetWorld())
		{
			Scene->GetWorld()->LightEnvironmentList.AddItem(this);
		}

		// Recreate the lights.
		State->CreateEnvironmentLightList();
	}
}

void UDynamicLightEnvironmentComponent::UpdateTransform()
{
	Super::UpdateTransform();

	if(bEnabled)
	{
		// Outside the game we're not ticked, so update the light environment on attach.
		if(!GIsGame)
		{
			State->Update();

			State->CreateEnvironmentLightList();
		}
	}
}

void UDynamicLightEnvironmentComponent::Detach( UBOOL bWillReattach )
{
	Super::Detach( bWillReattach );

	// Remove the light environment from the world's list.
	if(!GIsGame && Scene->GetWorld())
	{
		for(TSparseArray<ULightEnvironmentComponent*>::TIterator It(Scene->GetWorld()->LightEnvironmentList);It;++It)
		{
			if(*It == this)
			{
				Scene->GetWorld()->LightEnvironmentList.Remove(It.GetIndex());
				break;
			}
		}
	}

	if(State)
	{
		// Detach the light environment's representative lights.
		State->DetachRepresentativeLights();
	}
}

void UDynamicLightEnvironmentComponent::UpdateLight(const ULightComponent* Light)
{
	if(bEnabled && IsAttached())
	{
		if(!GIsGame)
		{
			// Outside the game, update the environment if any light changes.
			BeginDeferredUpdateTransform();
		}
	}
}
