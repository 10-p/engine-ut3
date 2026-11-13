/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "EnginePrivate.h"
#include "DynamicLightEnvironmentComponent.h"

IMPLEMENT_CLASS(UDynamicLightEnvironmentComponent);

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
		LightVisibilitySamplePoints.AddItem(
			FVector(
				-1.0f + 2.0f * appSRand(),
				-1.0f + 2.0f * appSRand(),
				-1.0f + 2.0f * appSRand()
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

	// Iterate over static lights and update the static light environment.
	const INT MaxStaticLightIndex = GWorld->StaticLightList.GetMaxIndex();
	for(TSparseArray<ULightComponent*>::TConstIterator LightIt(GWorld->StaticLightList);LightIt;++LightIt)
	{
		const ULightComponent* Light = *LightIt;

		// Add static light to static light environment
		AddLightToEnvironment( Light, NewStaticLightEnvironment, NewStaticShadowEnvironment, PredictedOwnerPosition );
	}

	// Saturate and add a portion of the light environment back as reflected light.
    const FSHVector LuminanceSH = NewStaticLightEnvironment.GetLuminance();
    const FLOAT DesaturationFraction = Component->BouncedLightingDesaturation;
    const FSHVectorRGB SaturatedLightEnvironmentSH =
	    NewStaticLightEnvironment * (1.0f - DesaturationFraction) +
	    LuminanceSH * (FLinearColor::White * DesaturationFraction);
    const FSHVectorRGB ReflectedSaturatedLightEnvironmentSH = ReflectEnvironment(SaturatedLightEnvironmentSH);

    NewStaticLightEnvironment += ReflectedSaturatedLightEnvironmentSH * Component->BouncedLightingIntensity;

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

		// Iterate over dynamic lights and update the dynamic light environment.
		const INT MaxDynamicLightIndex = GWorld->DynamicLightList.GetMaxIndex();
		for(TSparseArray<ULightComponent*>::TConstIterator LightIt(GWorld->DynamicLightList);LightIt;++LightIt)
		{
			ULightComponent* Light = *LightIt;

			// Add the dynamic light to the light environment.
			AddLightToEnvironment(Light,DynamicLightEnvironment,DynamicShadowEnvironment,OwnerBounds.Origin);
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

void FDynamicLightEnvironmentState::CreateRepresentativeLight(FSHVectorRGB& RemainingLightEnvironment,UBOOL bCastLight,UBOOL bCastShadows) const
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
			// Remove this light from the environment.
			RemainingLightEnvironment -= UnitLightSH * Intensity;

			// Construct a directional light to represent the brightest direction of the remaining light environment.
			UPointLightComponent* Light = AllocateLight<UPointLightComponent>();
			const FVector LightDirection = MaxDirection.SafeNormal();
			const FVector LightPosition = OwnerBounds.Origin + LightDirection * OwnerBounds.SphereRadius * Component->LightDistance;
			Light->LightingChannels = OwnerLightingChannels;
			Light->Radius = OwnerBounds.SphereRadius * (Component->LightDistance + Component->ShadowDistance + 2);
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
				Light->LightShadowMode = Component->LightShadowMode;
				Light->ShadowFalloffExponent = 1.0f / 3.0f;
				Light->ModShadowFadeoutTime = Component->ModShadowFadeoutTime;
				Light->ModShadowFadeoutExponent = Component->ModShadowFadeoutExponent;
				Light->ShadowFilterQuality = Component->ShadowFilterQuality;

				// Choose a ModShadowColor based on the percent of the light environment that this light represents.
				FLinearColor RemainingIntensity = GetLightIntensity(RemainingLightEnvironment,FSHVector::AmbientFunction());
				Light->ModShadowColor.R = Min(1.0f,RemainingIntensity.R / Max(RemainingIntensity.R + Intensity.R,DELTA));
				Light->ModShadowColor.G = Min(1.0f,RemainingIntensity.G / Max(RemainingIntensity.G + Intensity.G,DELTA));
				Light->ModShadowColor.B = Min(1.0f,RemainingIntensity.B / Max(RemainingIntensity.B + Intensity.B,DELTA));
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

	if(Component->bSynthesizePointLight)
	{
		// Create a point light that is representative of the light environment.
		CreateRepresentativeLight(RemainingLightEnvironment,TRUE,FALSE);
	}

	// Create a shadow-only point light that is representative of the shadow-casting light environment.
	if( Component->bCastShadows && GSystemSettings.bAllowLightEnvironmentShadows )
	{
		FSHVectorRGB RemainingShadowLightEnvironment = StaticShadowEnvironment + DynamicShadowEnvironment;
		CreateRepresentativeLight(RemainingShadowLightEnvironment,FALSE,TRUE);
	}

	if(Component->bSynthesizeSHLight)
	{
	    // Create a SH light for the lights not represented by the directional lights.
	    USphericalHarmonicLightComponent* SHLight = AllocateLight<USphericalHarmonicLightComponent>();
	    SHLight->LightingChannels = OwnerLightingChannels;
	    SHLight->LightEnvironment = Component;
	    SHLight->WorldSpaceIncidentLighting = RemainingLightEnvironment;
    
	    // Attach the SH light after it is associated with the light environment to ensure it is only attached once.
	    SHLight->ConditionalAttach(Component->GetScene(),NULL,FMatrix::Identity);
	}
    else
    {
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

void FDynamicLightEnvironmentState::AddLightToEnvironment(const ULightComponent* Light, FSHVectorRGB& LightEnvironment, FSHVectorRGB& ShadowEnvironment,const FVector& OwnerPosition)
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
