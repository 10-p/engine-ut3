/*=============================================================================
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __AMBIENTOCCLUSIONRENDERING_H__
#define __AMBIENTOCCLUSIONRENDERING_H__

struct FDownsampleDimensions
{
	UINT Factor;
	INT TargetX;
	INT TargetY;
	INT TargetSizeX;
	INT TargetSizeY;
	FLOAT ViewSizeX;
	FLOAT ViewSizeY;

	FDownsampleDimensions(const FViewInfo& View);
};

/** Sets common ambient occlusion parameters */
class FAmbientOcclusionParams
{
public:

	/** Binds the parameters using a compiled shader's parameter map. */
	void Bind(const FShaderParameterMap& ParameterMap);

	/** Sets the scene texture parameters for the given view. */
	void Set(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, FShader* PixelShader);

	/** Serializer. */
	friend FArchive& operator<<(FArchive& Ar,FAmbientOcclusionParams& P);

	FVector4 AOScreenPositionScaleBias;

private:
	FShaderResourceParameter AmbientOcclusionTextureParameter;
	FShaderParameter AOScreenPositionScaleBiasParameter;
};

struct FAmbientOcclusionSettings
{
	//See AmbientOcclusionEffect.uc for descriptions
	FLinearColor OcclusionColor;
	FLOAT OcclusionPower;
	FLOAT OcclusionScale;
	FLOAT OcclusionBias;
	FLOAT MinOcclusion;
	FLOAT OcclusionRadius;
	FLOAT OcclusionAttenuation;
	FLOAT HaloDistanceThreshold;
	FLOAT HaloOcclusion;
	EAmbientOcclusionQuality OcclusionQuality;
	FLOAT OcclusionFadeoutMinDistance;
	FLOAT OcclusionFadeoutMaxDistance;
	FLOAT EdgeDistanceThreshold;
	FLOAT EdgeDistanceScale;
	FLOAT FilterDistanceScale;
	INT FilterSize;
	FLOAT HistoryDistanceThreshold;
	FLOAT HistoryConvergenceTime;

	FAmbientOcclusionSettings(const UAmbientOcclusionEffect* InEffect);
};

#endif
