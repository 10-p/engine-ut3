/*=============================================================================
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "SceneFilterRendering.h"
#include "AmbientOcclusionRendering.h"

/** Controls whether ambient occlusion is rendered or not.  @Todo: make this a show flag. */
UBOOL GRenderAmbientOcclusion = TRUE;

/** 
 * If TRUE, calculated ambient occlusion will be combined with scene color, 
 * otherwise scene color will be overwritten by the AO factor for visualization purposes. 
 */
UBOOL GAOCombineWithSceneColor = TRUE;

/*-----------------------------------------------------------------------------
	FDownsampleDimensions
-----------------------------------------------------------------------------*/

FDownsampleDimensions::FDownsampleDimensions(const FViewInfo& View)
{
	Factor = GSceneRenderTargets.GetAmbientOcclusionDownsampleFactor();
	TargetX = View.RenderTargetX / Factor;
	TargetY = View.RenderTargetY / Factor;
	TargetSizeX = View.RenderTargetSizeX / Factor;
	TargetSizeY = View.RenderTargetSizeY / Factor;
	// Round off odd view sizes
	ViewSizeX = appFloor(View.SizeX / Factor);
	ViewSizeY = appFloor(View.SizeY / Factor);
}

/*-----------------------------------------------------------------------------
	FAmbientOcclusionParams
-----------------------------------------------------------------------------*/

void FAmbientOcclusionParams::Bind(const FShaderParameterMap& ParameterMap)
{
	AmbientOcclusionTextureParameter.Bind(ParameterMap,TEXT("AmbientOcclusionTexture"), TRUE);
	AOScreenPositionScaleBiasParameter.Bind(ParameterMap,TEXT("AOScreenPositionScaleBias"), TRUE);
}

void FAmbientOcclusionParams::Set(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, FShader* PixelShader)
{
	// Transform from NDC [-1, 1] to screen space so that positions can be used as texture coordinates to lookup into ambient occlusion buffers.
	// This handles the view size being smaller than the buffer size, and applies a half pixel offset on required platforms.
	// Scale in xy, Bias in zw.
	AOScreenPositionScaleBias = FVector4(
		DownsampleDimensions.ViewSizeX / GSceneRenderTargets.GetAmbientOcclusionBufferSizeX() / +2.0f,
		DownsampleDimensions.ViewSizeY / GSceneRenderTargets.GetAmbientOcclusionBufferSizeY() / -2.0f,
		(DownsampleDimensions.ViewSizeX / 2.0f + GPixelCenterOffset + DownsampleDimensions.TargetX) / GSceneRenderTargets.GetAmbientOcclusionBufferSizeX(),
		(DownsampleDimensions.ViewSizeY / 2.0f + GPixelCenterOffset + DownsampleDimensions.TargetY) / GSceneRenderTargets.GetAmbientOcclusionBufferSizeY());

	SetPixelShaderValue(PixelShader->GetPixelShader(), AOScreenPositionScaleBiasParameter, AOScreenPositionScaleBias);

	if (AmbientOcclusionTextureParameter.IsBound())
	{
		SetTextureParameter(
			PixelShader->GetPixelShader(),
			AmbientOcclusionTextureParameter,
			TStaticSamplerState<SF_Nearest,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI(),
			GSceneRenderTargets.GetAmbientOcclusionTexture()
			);
	}
}

FArchive& operator<<(FArchive& Ar,FAmbientOcclusionParams& Parameters)
{
	Ar << Parameters.AmbientOcclusionTextureParameter;
	Ar << Parameters.AOScreenPositionScaleBiasParameter;
	return Ar;
}

/*-----------------------------------------------------------------------------
	FDownsampleDepthVertexShader
-----------------------------------------------------------------------------*/

class FDownsampleDepthVertexShader : public FShader
{
	DECLARE_SHADER_TYPE(FDownsampleDepthVertexShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform) 
	{ 
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	FDownsampleDepthVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer)
	{
		HalfSceneColorTexelSizeParameter.Bind(Initializer.ParameterMap,TEXT("HalfSceneColorTexelSize"), TRUE);
	}

	FDownsampleDepthVertexShader() {}

	void SetParameters(const FViewInfo& View)
	{
		const FVector2D HalfSceneColorTexelSize = FVector2D(
			0.5f / (FLOAT)GSceneRenderTargets.GetBufferSizeX(), 
			0.5f / (FLOAT)GSceneRenderTargets.GetBufferSizeY());

		SetVertexShaderValue(GetVertexShader(), HalfSceneColorTexelSizeParameter, HalfSceneColorTexelSize);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << HalfSceneColorTexelSizeParameter;
		return bShaderHasOutdatedParameters;
	}

private:
	FShaderParameter HalfSceneColorTexelSizeParameter;
};

IMPLEMENT_SHADER_TYPE(,FDownsampleDepthVertexShader,TEXT("AmbientOcclusionShader"),TEXT("DownsampleDepthVertexMain"),SF_Vertex,0,0);

/*-----------------------------------------------------------------------------
	FDownsampleDepthPixelShader
-----------------------------------------------------------------------------*/

class FDownsampleDepthPixelShader : public FShader
{
	DECLARE_SHADER_TYPE(FDownsampleDepthPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform) 
	{ 
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	FDownsampleDepthPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer)
	{
		SceneTextureParameters.Bind(Initializer.ParameterMap);
	}

	FDownsampleDepthPixelShader() {}

	void SetParameters(const FViewInfo& View)
	{
		SceneTextureParameters.Set(&View, this);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << SceneTextureParameters;
		return bShaderHasOutdatedParameters;
	}

private:
	FSceneTextureShaderParameters SceneTextureParameters;
};

IMPLEMENT_SHADER_TYPE(,FDownsampleDepthPixelShader,TEXT("AmbientOcclusionShader"),TEXT("DownsampleDepthPixelMain"),SF_Pixel,0,0);

FGlobalBoundShaderState DepthDownsampleBoundShaderState;

extern TGlobalResource<FFilterVertexDeclaration> GFilterVertexDeclaration;

/**
 * Down-samples depth to the occlusion buffer.
 */
void DownsampleDepth(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions)
{
	SCOPED_DRAW_EVENT(OcclusionEventView)(DEC_SCENE_ITEMS,TEXT("DownsampleDepth"));

	// Bind the occlusion buffer as a render target.
	GSceneRenderTargets.BeginRenderingAmbientOcclusion();

	TShaderMapRef<FDownsampleDepthVertexShader> VertexShader(GetGlobalShaderMap());
	TShaderMapRef<FDownsampleDepthPixelShader> PixelShader(GetGlobalShaderMap());

	SetGlobalBoundShaderState(DepthDownsampleBoundShaderState, GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex));

	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
	// Disable depth test and writes
	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
	RHISetBlendState(TStaticBlendState<>::GetRHI());

	// Set the viewport to the current view in the occlusion buffer.
	RHISetViewport(DownsampleDimensions.TargetX, DownsampleDimensions.TargetY, 0.0f, 
		DownsampleDimensions.TargetX + DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetY + DownsampleDimensions.TargetSizeY, 1.0f);				

	VertexShader->SetParameters(View);
	PixelShader->SetParameters(View);

	// Draw a full-view quad whose texture coordinates are setup to read from the current view in scene color,
	// and whose positions are setup to render to the entire viewport in the occlusion buffer.
	DrawDenormalizedQuad(
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		View.RenderTargetX, View.RenderTargetY,
		View.RenderTargetSizeX, View.RenderTargetSizeY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		GSceneRenderTargets.GetBufferSizeX(), GSceneRenderTargets.GetBufferSizeY()
		);

	GSceneRenderTargets.FinishRenderingAmbientOcclusion();
}

/*-----------------------------------------------------------------------------
	FAmbientOcclusionVertexShader
-----------------------------------------------------------------------------*/

class FAmbientOcclusionVertexShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FAmbientOcclusionVertexShader,Global);
public:
	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	/** Default constructor. */
	FAmbientOcclusionVertexShader() {}

	/** Initialization constructor. */
	FAmbientOcclusionVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		: FGlobalShader(Initializer)
	{
		ScreenToViewParameter.Bind(Initializer.ParameterMap,TEXT("ScreenToView"), TRUE);
	}

	// FShader interface.
	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << ScreenToViewParameter;
		return bShaderHasOutdatedParameters;
	}

	void SetParameters(const FViewInfo& View)
	{
		FMatrix ScreenToView = FMatrix(
			FPlane(1,0,0,0),
			FPlane(0,1,0,0),
			FPlane(0,0,(1.0f - Z_PRECISION),1),
			FPlane(0,0,-View.NearClippingDistance * (1.0f - Z_PRECISION),0)
			) *
			View.ProjectionMatrix.Inverse() *
			FTranslationMatrix(-(FVector)View.ViewOrigin);

		SetVertexShaderValue(GetVertexShader(),ScreenToViewParameter,ScreenToView);
	}

private:
	FShaderParameter ScreenToViewParameter;
};

/** Policy for rendering the lowest quality AO */
class FLowQualityAO
{
public:
	static const UINT QualityIndex = 0;
	static const UINT NumSamples = 8;
	static FVector4 SampleOffsets[NumSamples];
	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return TRUE;
	}
};

/** Samples in a unit sphere, at cube corners. */
FVector4 FLowQualityAO::SampleOffsets[FLowQualityAO::NumSamples] = 
{
	FVector(1.0f, 1.0f, 1.0f).UnsafeNormal(), FVector(1.0f, 1.0f, -1.0f).UnsafeNormal(), FVector(1.0f, -1.0f, 1.0f).UnsafeNormal(), FVector(-1.0f, 1.0f, 1.0f).UnsafeNormal(),
	FVector(1.0f, -1.0f, -1.0f).UnsafeNormal(), FVector(-1.0f, -1.0f, 1.0f).UnsafeNormal(), FVector(-1.0f, 1.0f, -1.0f).UnsafeNormal(), FVector(-1.0f, -1.0f, -1.0f).UnsafeNormal(),
};

/** Policy for rendering high quality AO */
class FHighQualityAO
{
public:
	static const UINT QualityIndex = 2;
	static const UINT NumSamples = 16;
	static FVector4 SampleOffsets[NumSamples];
	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return TRUE;
	}
};

/** Samples in a unit sphere, at cube corners and halfway to cube corners. */
FVector4 FHighQualityAO::SampleOffsets[FHighQualityAO::NumSamples] = 
{
	FVector(1.0f, 1.0f, 1.0f).UnsafeNormal(), FVector(1.0f, 1.0f, -1.0f).UnsafeNormal(), FVector(1.0f, -1.0f, 1.0f).UnsafeNormal(), FVector(-1.0f, 1.0f, 1.0f).UnsafeNormal(),
	FVector(1.0f, -1.0f, -1.0f).UnsafeNormal(), FVector(-1.0f, -1.0f, 1.0f).UnsafeNormal(), FVector(-1.0f, 1.0f, -1.0f).UnsafeNormal(), FVector(-1.0f, -1.0f, -1.0f).UnsafeNormal(),
	FVector(1.0f, 1.0f, 1.0f).UnsafeNormal() * .5f, FVector(1.0f, 1.0f, -1.0f).UnsafeNormal() * .5f, FVector(1.0f, -1.0f, 1.0f).UnsafeNormal() * .5f, FVector(-1.0f, 1.0f, 1.0f).UnsafeNormal() * .5f,
	FVector(1.0f, -1.0f, -1.0f).UnsafeNormal() * .5f, FVector(-1.0f, -1.0f, 1.0f).UnsafeNormal() * .5f, FVector(-1.0f, 1.0f, -1.0f).UnsafeNormal() * .5f, FVector(-1.0f, -1.0f, -1.0f).UnsafeNormal() * .5f,
};
/*-----------------------------------------------------------------------------
	TAmbientOcclusionPixelShader
-----------------------------------------------------------------------------*/

template<class QualityPolicy>
class TAmbientOcclusionPixelShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(TAmbientOcclusionPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		// NumSamples must be a multiple of 4
		checkSlow(QualityPolicy::NumSamples % 4 == 0);

		return QualityPolicy::ShouldCache(Platform)
			&& Platform != SP_PCD3D_SM2 
			&& Platform != SP_PS3;
	}

	/** Default constructor. */
	TAmbientOcclusionPixelShader() 
	{
	}

	/** Initialization constructor. */
	TAmbientOcclusionPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FGlobalShader(Initializer)
	{
		SampleOffsetsParameter.Bind(Initializer.ParameterMap,TEXT("OcclusionSampleOffsets"), TRUE);
		RandomNormalTextureParameter.Bind(Initializer.ParameterMap,TEXT("RandomNormalTexture"), TRUE);
		ProjectionScaleParameter.Bind(Initializer.ParameterMap,TEXT("ProjectionScale"), TRUE);
		NoiseScaleParameter.Bind(Initializer.ParameterMap,TEXT("NoiseScale"), TRUE);
		AOParams.Bind(Initializer.ParameterMap);
		OcclusionCalcParameters.Bind(Initializer.ParameterMap,TEXT("OcclusionCalcParameters"), TRUE);
		OcclusionRemapParameters.Bind(Initializer.ParameterMap,TEXT("OcclusionRemapParameters"), TRUE);
		OcclusionFadeoutParameters.Bind(Initializer.ParameterMap,TEXT("OcclusionFadeoutParameters"), TRUE);
		MaxRadiusTransformParameter.Bind(Initializer.ParameterMap,TEXT("MaxRadiusTransform"), TRUE);
	}

	// FShader interface.
	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << SampleOffsetsParameter;
		Ar << RandomNormalTextureParameter;
		Ar << ProjectionScaleParameter;
		Ar << NoiseScaleParameter;
		Ar << AOParams;
		Ar << OcclusionCalcParameters;
		Ar << OcclusionRemapParameters;
		Ar << OcclusionFadeoutParameters;
		Ar << MaxRadiusTransformParameter;
		return bShaderHasOutdatedParameters;
	}

	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("NUM_OCCLUSION_SAMPLES"), *FString::Printf(TEXT("%u"), QualityPolicy::NumSamples));
		OutEnvironment.Definitions.Set(TEXT("AO_QUALITY"), *FString::Printf(TEXT("%u"), QualityPolicy::QualityIndex));
	}

	void SetParameters(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, const FAmbientOcclusionSettings& AOSettings)
	{
		AOParams.Set(View, DownsampleDimensions, this);

		SetPixelShaderValues(GetPixelShader(), SampleOffsetsParameter, QualityPolicy::SampleOffsets, QualityPolicy::NumSamples);

		SetTextureParameter(
			GetPixelShader(),
			RandomNormalTextureParameter,
			TStaticSamplerState<SF_Nearest,AM_Wrap,AM_Wrap,AM_Wrap>::GetRHI(),
			GEngine->RandomNormalTexture->Resource->TextureRHI
			);

		// Assuming that the projection matrix is not off-center and only scales x and y.
		checkSlow(View.ProjectionMatrix.M[3][0] < KINDA_SMALL_NUMBER && View.ProjectionMatrix.M[3][1] < KINDA_SMALL_NUMBER);
		// Combining two scales into one parameter, Projection matrix scaling of x and y and scaling from clip to screen space.
		const FVector2D ProjectionScale = FVector2D(View.ProjectionMatrix.M[0][0], View.ProjectionMatrix.M[1][1])
			* FVector2D(AOParams.AOScreenPositionScaleBias.X, AOParams.AOScreenPositionScaleBias.Y);
		SetPixelShaderValue(GetPixelShader(), ProjectionScaleParameter, ProjectionScale);

		// Maps one pixel of the occlusion buffer to one texel of the random normal texture.
		// @todo - Use per-frame noise in conjunction with the history buffer to reduce artifacts.
		const FVector4 NoiseScale = FVector4(
			GSceneRenderTargets.GetAmbientOcclusionBufferSizeX() / (FLOAT)GEngine->RandomNormalTexture->SizeX, 
			GSceneRenderTargets.GetAmbientOcclusionBufferSizeY() / (FLOAT)GEngine->RandomNormalTexture->SizeY,
			0.0f,
			0.0f);

		SetPixelShaderValue(GetPixelShader(), NoiseScaleParameter, NoiseScale);

		// Set occlusion heuristic tweakables
		SetPixelShaderValue(
			GetPixelShader(), 
			OcclusionCalcParameters, 
			FVector4(AOSettings.OcclusionRadius, AOSettings.OcclusionAttenuation, AOSettings.HaloDistanceThreshold, AOSettings.HaloOcclusion));

		// Set contrast and brightness tweakables
		SetPixelShaderValue(
			GetPixelShader(), 
			OcclusionRemapParameters, 
			FVector4(AOSettings.OcclusionPower, AOSettings.OcclusionScale, AOSettings.OcclusionBias, AOSettings.MinOcclusion));

		const FLOAT FadeoutRange = 1.0f / (AOSettings.OcclusionFadeoutMaxDistance - AOSettings.OcclusionFadeoutMinDistance);
		SetPixelShaderValue(
			GetPixelShader(), 
			OcclusionFadeoutParameters, 
			FVector4(AOSettings.OcclusionFadeoutMinDistance, FadeoutRange, 0.0f, 0.0f));

		// Maximum screenspace radius allowed, used to limit texture cache thrashing.
		const FLOAT MaxScreenSpaceRadius = 70.0f / GSceneRenderTargets.GetBufferSizeX();
		// Transform screenspace radius into a viewspace horizontal vector.  Multiplication by view space z is done in the pixel shader.
		const FLOAT MaxRadiusTransform = MaxScreenSpaceRadius / (View.ProjectionMatrix.M[0][0] * AOParams.AOScreenPositionScaleBias.X);
		SetPixelShaderValue(GetPixelShader(), MaxRadiusTransformParameter, MaxRadiusTransform);
	}

private:
	FShaderParameter SampleOffsetsParameter;
	FShaderResourceParameter RandomNormalTextureParameter;
	FShaderParameter ProjectionScaleParameter;
	FShaderParameter NoiseScaleParameter;
	FAmbientOcclusionParams AOParams;
	FShaderParameter OcclusionCalcParameters;
	FShaderParameter OcclusionRemapParameters;
	FShaderParameter OcclusionFadeoutParameters;
	FShaderParameter MaxRadiusTransformParameter;
};

IMPLEMENT_SHADER_TYPE(template<>,TAmbientOcclusionPixelShader<FLowQualityAO>,TEXT("AmbientOcclusionShader"),TEXT("OcclusionPixelMain"),SF_Pixel,0,0);
IMPLEMENT_SHADER_TYPE(template<>,TAmbientOcclusionPixelShader<FHighQualityAO>,TEXT("AmbientOcclusionShader"),TEXT("OcclusionPixelMain"),SF_Pixel,0,0);
IMPLEMENT_SHADER_TYPE(,FAmbientOcclusionVertexShader,TEXT("AmbientOcclusionShader"),TEXT("OcclusionVertexMain"),SF_Vertex,0,0);

FGlobalBoundShaderState LowQualityAOBoundShaderState;
FGlobalBoundShaderState HighQualityAOBoundShaderState;

/** 
 * Calculates an occlusion value for each pixel dependent only on scene depth.
 */
void RenderOcclusion(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, const FAmbientOcclusionSettings& AOSettings)
{
	SCOPED_DRAW_EVENT(OcclusionEventView)(DEC_SCENE_ITEMS,TEXT("Occlusion"));

	GSceneRenderTargets.BeginRenderingAmbientOcclusion();

	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
	RHISetBlendState(TStaticBlendState<>::GetRHI());
	// Disable depth test and writes
	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());

	RHISetViewport(DownsampleDimensions.TargetX, DownsampleDimensions.TargetY, 0.0f, 
		DownsampleDimensions.TargetX + DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetY + DownsampleDimensions.TargetSizeY, 1.0f);				

	TShaderMapRef<FAmbientOcclusionVertexShader> VertexShader(GetGlobalShaderMap());
	VertexShader->SetParameters(View);

	if (AOSettings.OcclusionQuality == AO_Low || AOSettings.OcclusionQuality == AO_Medium)
	{
		TShaderMapRef<TAmbientOcclusionPixelShader<FLowQualityAO> > PixelShader(GetGlobalShaderMap());
		SetGlobalBoundShaderState(LowQualityAOBoundShaderState, GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex));
		PixelShader->SetParameters(View, DownsampleDimensions, AOSettings);
	}
	else
	{
		TShaderMapRef<TAmbientOcclusionPixelShader<FHighQualityAO> > PixelShader(GetGlobalShaderMap());
		SetGlobalBoundShaderState(HighQualityAOBoundShaderState, GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex));
		PixelShader->SetParameters(View, DownsampleDimensions, AOSettings);
	}

	DrawDenormalizedQuad(
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		GSceneRenderTargets.GetAmbientOcclusionBufferSizeX(), GSceneRenderTargets.GetAmbientOcclusionBufferSizeY()
		);

	GSceneRenderTargets.FinishRenderingAmbientOcclusion();
}

/*-----------------------------------------------------------------------------
	FEdgePreservingFilterVertexShader
-----------------------------------------------------------------------------*/

class FEdgePreservingFilterVertexShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FEdgePreservingFilterVertexShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	/** Default constructor. */
	FEdgePreservingFilterVertexShader() {}

	/** Initialization constructor. */
	FEdgePreservingFilterVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FGlobalShader(Initializer)
	{
	}

	/** Serializer */
	virtual UBOOL Serialize(FArchive& Ar)
	{
		return FShader::Serialize(Ar);
	}
};

/*-----------------------------------------------------------------------------
	TEdgePreservingFilterPixelShader
-----------------------------------------------------------------------------*/

template<UINT NumSamples>
class TEdgePreservingFilterPixelShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(TEdgePreservingFilterPixelShader,Global);
public:

	/** The number of 4D constant registers used to hold the packed 2D sample offsets. */
	enum { NumSampleChunks = (NumSamples + 1) / 2 };

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("NUM_FILTER_SAMPLES"), *FString::Printf(TEXT("%u"), NumSamples));
	}

	/** Default constructor. */
	TEdgePreservingFilterPixelShader() {}

	/** Initialization constructor. */
	TEdgePreservingFilterPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FGlobalShader(Initializer)
	{
		AOParams.Bind(Initializer.ParameterMap);
		SampleOffsetsParameter.Bind(Initializer.ParameterMap,TEXT("FilterSampleOffsets"), TRUE);
		FilterParameters.Bind(Initializer.ParameterMap,TEXT("FilterParameters"), TRUE);
	}

	/** Serializer */
	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << AOParams;
		Ar << SampleOffsetsParameter;
		Ar << FilterParameters;
		return bShaderHasOutdatedParameters;
	}

	/** Sets shader parameter values */
	void SetParameters(
		const FViewInfo& View, 
		const FDownsampleDimensions& DownsampleDimensions, 
		const FAmbientOcclusionSettings& AOSettings,
		UBOOL bHorizontal, 
		const FVector2D* SampleOffsets)
	{
		AOParams.Set(View, DownsampleDimensions, this);
		
		// Pack float2 offsets into float4's
		FVector4 PackedSampleOffsets[NumSampleChunks];
		for(INT SampleIndex = 0; SampleIndex < NumSamples; SampleIndex += 2)
		{
			PackedSampleOffsets[SampleIndex / 2].X = SampleOffsets[SampleIndex + 0].X;
			PackedSampleOffsets[SampleIndex / 2].Y = SampleOffsets[SampleIndex + 0].Y;
			if(SampleIndex + 1 < NumSamples)
			{
				PackedSampleOffsets[SampleIndex / 2].Z = SampleOffsets[SampleIndex + 1].X;
				PackedSampleOffsets[SampleIndex / 2].W = SampleOffsets[SampleIndex + 1].Y;
			}
		}
		SetPixelShaderValues(GetPixelShader(),SampleOffsetsParameter,PackedSampleOffsets,NumSampleChunks);

		// Calculate the screen space radius of the input view space distance
		FLOAT ScreenSpaceRadius = 0.0f;
		if (bHorizontal)
		{
			ScreenSpaceRadius = AOSettings.FilterDistanceScale 
				* View.ScreenPositionScaleBias.X 
				* View.ProjectionMatrix.M[0][0] 
				* GSceneRenderTargets.GetBufferSizeX() 
				/ (.5f * NumSamples);
		}
		else
		{
			ScreenSpaceRadius = AOSettings.FilterDistanceScale 
				* Abs(View.ScreenPositionScaleBias.Y) 
				* View.ProjectionMatrix.M[1][1] 
				* GSceneRenderTargets.GetBufferSizeY() 
				/ (.5f * NumSamples);
		}

		SetPixelShaderValue(GetPixelShader(), FilterParameters, FVector4(AOSettings.EdgeDistanceThreshold, AOSettings.EdgeDistanceScale, ScreenSpaceRadius, 0.0f));
	}

private:

	FAmbientOcclusionParams AOParams;
	FShaderParameter SampleOffsetsParameter;
	FShaderParameter FilterParameters;
};

IMPLEMENT_SHADER_TYPE(,FEdgePreservingFilterVertexShader,TEXT("AmbientOcclusionShader"),TEXT("FilterVertexMain"),SF_Vertex,0,0);

/** A macro for implementing a specific permutation of the edge filter pixel shader. */
#define IMPLEMENT_EDGEFILTER_SHADER_TYPE(NumSamples) \
IMPLEMENT_SHADER_TYPE(template<>,TEdgePreservingFilterPixelShader<NumSamples>,TEXT("AmbientOcclusionShader"),TEXT("FilterPixelMain"),SF_Pixel,0,0);

const INT MinFilterSamples = 2;
const INT MaxFilterSamples = 30;

// Implement supported filter kernel sizes, bounded by MinFilterSamples and MaxFilterSamples.
IMPLEMENT_EDGEFILTER_SHADER_TYPE(2);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(4);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(6);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(8);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(10);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(12);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(14);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(16);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(18);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(20);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(22);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(24);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(26);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(28);
IMPLEMENT_EDGEFILTER_SHADER_TYPE(30);

/** 
 * Filter the occlusion values to reduce noise, preserving boundaries between objects.
 */
void EdgePreservingFilter(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, UBOOL bHorizontal, const FAmbientOcclusionSettings& AOSettings)
{
	SCOPED_DRAW_EVENT(FilterEventView)(DEC_SCENE_ITEMS,TEXT("EdgePreservingFilter"));

	GSceneRenderTargets.BeginRenderingAmbientOcclusion();
	
	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
	RHISetBlendState(TStaticBlendState<>::GetRHI());
	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());

	// Calculate how many samples are needed based on the filter size and downsample factor.
	INT NumFilterSamples = AOSettings.FilterSize / GSceneRenderTargets.GetAmbientOcclusionDownsampleFactor();
	// Clamp the number of samples to the range supported by implemented filter shaders, round to nearest even number of samples.
	NumFilterSamples = Clamp(NumFilterSamples - NumFilterSamples % 2, MinFilterSamples, MaxFilterSamples);

	// Setup offsets to sample each horizontal or vertical texel, skipping over the current texel.
	FVector2D SampleOffsets[MaxFilterSamples];
	for (INT i = 0; i < NumFilterSamples; i++)
	{
		INT Offset = i - NumFilterSamples / 2;
		// Skip the current texel, which has an offset of 0.
		if (Offset >= 0)
		{
			Offset++;
		}

		if (bHorizontal)
		{
			SampleOffsets[i] = FVector2D(Offset, 0.0f);
		}
		else
		{
			SampleOffsets[i] = FVector2D(0.0f, Offset);
		}
	}

	const FVector2D AmbientOcclusionTexelSize = FVector2D(
		1.0f / (FLOAT)GSceneRenderTargets.GetAmbientOcclusionBufferSizeX(), 
		1.0f / (FLOAT)GSceneRenderTargets.GetAmbientOcclusionBufferSizeY());

	// Convert texel offsets into texture coordinate offsets.
	for (INT i = 0; i < NumFilterSamples; i++)
	{
		SampleOffsets[i] *= AmbientOcclusionTexelSize;
	}

	RHISetViewport(DownsampleDimensions.TargetX, DownsampleDimensions.TargetY, 0.0f, 
		DownsampleDimensions.TargetX + DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetY + DownsampleDimensions.TargetSizeY, 1.0f);				

	TShaderMapRef<FEdgePreservingFilterVertexShader> VertexShader(GetGlobalShaderMap());

	// A macro to handle setting the filter shader for a specific number of samples.
#define SET_FILTER_SHADER_TYPE(NumSamples) \
	case NumSamples: \
	{ \
		TShaderMapRef<TEdgePreservingFilterPixelShader<NumSamples> > PixelShader(GetGlobalShaderMap()); \
		PixelShader->SetParameters(View, DownsampleDimensions, AOSettings, bHorizontal, SampleOffsets); \
		{ \
			static FGlobalBoundShaderState FilterBoundShaderState[2]; \
			SetGlobalBoundShaderState(FilterBoundShaderState[bHorizontal], GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex)); \
		} \
		break; \
	};

	// Set the appropriate filter shader for the given number of samples.
	switch(NumFilterSamples)
	{
		SET_FILTER_SHADER_TYPE(2);
		SET_FILTER_SHADER_TYPE(4);
		SET_FILTER_SHADER_TYPE(6);
		SET_FILTER_SHADER_TYPE(8);
		SET_FILTER_SHADER_TYPE(10);
		SET_FILTER_SHADER_TYPE(12);
		SET_FILTER_SHADER_TYPE(14);
		SET_FILTER_SHADER_TYPE(16);
		SET_FILTER_SHADER_TYPE(18);
		SET_FILTER_SHADER_TYPE(20);
		SET_FILTER_SHADER_TYPE(22);
		SET_FILTER_SHADER_TYPE(24);
		SET_FILTER_SHADER_TYPE(26);
		SET_FILTER_SHADER_TYPE(28);
		SET_FILTER_SHADER_TYPE(30);
		default:
			appErrorf(TEXT("Invalid number of filter samples: %u"), NumFilterSamples);
	}

	DrawDenormalizedQuad(
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		GSceneRenderTargets.GetAmbientOcclusionBufferSizeX(), GSceneRenderTargets.GetAmbientOcclusionBufferSizeY()
		);
	
	GSceneRenderTargets.FinishRenderingAmbientOcclusion();
}

/*-----------------------------------------------------------------------------
	FHistoryUpdateVertexShader
-----------------------------------------------------------------------------*/

class FHistoryUpdateVertexShader : public FShader
{
	DECLARE_SHADER_TYPE(FHistoryUpdateVertexShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform) 
	{ 
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	FHistoryUpdateVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer)
	{
		ScreenToWorldOffsetParameter.Bind(Initializer.ParameterMap,TEXT("ScreenToWorldOffset"), TRUE);
	}

	FHistoryUpdateVertexShader() {}

	void SetParameters(const FViewInfo& View)
	{
		// Remove translation to the world origin to avoid floating point precision issues far from the origin.
		FMatrix InvViewRotationProjMatrix = View.InvProjectionMatrix * View.ViewMatrix.RemoveTranslation().Inverse();
		FMatrix ScreenToWorldOffset = FMatrix(
			FPlane(1,0,0,0),
			FPlane(0,1,0,0),
			FPlane(0,0,(1.0f - Z_PRECISION),1),
			FPlane(0,0,-View.NearClippingDistance * (1.0f - Z_PRECISION),0)
			) *
			InvViewRotationProjMatrix;

		SetVertexShaderValue(GetVertexShader(), ScreenToWorldOffsetParameter, ScreenToWorldOffset);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << ScreenToWorldOffsetParameter;
		return bShaderHasOutdatedParameters;
	}

private:
	FShaderParameter ScreenToWorldOffsetParameter;
};

IMPLEMENT_SHADER_TYPE(,FHistoryUpdateVertexShader,TEXT("AmbientOcclusionShader"),TEXT("HistoryUpdateVertexMain"),SF_Vertex,0,0);

/*-----------------------------------------------------------------------------
	FHistoryUpdatePixelShader
-----------------------------------------------------------------------------*/

class FHistoryUpdatePixelShader : public FShader
{
	DECLARE_SHADER_TYPE(FHistoryUpdatePixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform) 
	{ 
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	FHistoryUpdatePixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer)
	{
		AOParams.Bind(Initializer.ParameterMap);
		AOHistoryTextureParameter.Bind(Initializer.ParameterMap,TEXT("AOHistoryTexture"), TRUE);
		PrevViewProjMatrixParameter.Bind(Initializer.ParameterMap,TEXT("PrevViewProjMatrix"), TRUE);
		HistoryDistanceThresholdParameter.Bind(Initializer.ParameterMap,TEXT("HistoryDistanceThreshold"), TRUE);
		HistoryConvergenceRateParameter.Bind(Initializer.ParameterMap,TEXT("HistoryConvergenceRate"), TRUE);
		ScreenEdgeLimitsParameter.Bind(Initializer.ParameterMap,TEXT("ScreenEdgeLimits"), TRUE);
	}

	FHistoryUpdatePixelShader() 
	{
	}

	void SetParameters(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, const FAmbientOcclusionSettings& AOSettings)
	{
		AOParams.Set(View, DownsampleDimensions, this);

		SetTextureParameter(
			GetPixelShader(),
			AOHistoryTextureParameter,
			TStaticSamplerState<SF_Linear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI(),
			GSceneRenderTargets.GetAOHistoryTexture()
			);

		// Instead of finding the world space position of the current pixel, calculate the world space position offset by the camera position, 
		// then translate by the difference between last frame's camera position and this frame's camera position,
		// then apply the rest of the transforms.  This effectively avoids precision issues near the extents of large levels whose world space position is very large.
		FVector ViewOriginDelta = View.ViewOrigin - View.PrevViewOrigin;
		SetPixelShaderValue(GetPixelShader(), PrevViewProjMatrixParameter, FTranslationMatrix(ViewOriginDelta) * View.PrevViewRotationProjMatrix);

		SetPixelShaderValue(GetPixelShader(), HistoryDistanceThresholdParameter, AOSettings.HistoryDistanceThreshold);

		const FLOAT CurrentFPS = 1.0f / Max(View.Family->DeltaWorldTime, 0.0001f);
		// Calculate framerate dependent convergence rate using the approximation that a weight of W will converge in 1 / (1 - W) frames.
		FLOAT ConvergenceRate = Clamp(1.0f - 1.0f / (CurrentFPS * AOSettings.HistoryConvergenceTime), 0.0f, .9999f);
		if (View.bPrevTransformsReset)
		{
			// Discard the occlusion history on frames when the previous transforms have been reset
			ConvergenceRate = 0.0f;
		}

		SetPixelShaderValue(GetPixelShader(), HistoryConvergenceRateParameter, ConvergenceRate);

		// Find the edges of the viewport in screenspace, used to identify new pixels along the edges of the viewport so their history can be discarded.
		const FVector2D ClipToScreenScale = FVector2D(AOParams.AOScreenPositionScaleBias.X, AOParams.AOScreenPositionScaleBias.Y);
		const FVector2D ClipToScreenBias = FVector2D(AOParams.AOScreenPositionScaleBias.Z, AOParams.AOScreenPositionScaleBias.W);
		const FVector2D ScreenSpaceMin = FVector2D(-1.0f, 1.0f) * ClipToScreenScale + ClipToScreenBias;
		const FVector2D ScreenSpaceMax = FVector2D(1.0f, -1.0f) * ClipToScreenScale + ClipToScreenBias;

		SetPixelShaderValue(GetPixelShader(), ScreenEdgeLimitsParameter, FVector4(ScreenSpaceMin.X, ScreenSpaceMin.Y, ScreenSpaceMax.X, ScreenSpaceMax.Y));
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << AOParams;
		Ar << AOHistoryTextureParameter;
		Ar << PrevViewProjMatrixParameter;
		Ar << HistoryDistanceThresholdParameter;
		Ar << HistoryConvergenceRateParameter;
		Ar << ScreenEdgeLimitsParameter;
		return bShaderHasOutdatedParameters;
	}

private:
	FAmbientOcclusionParams AOParams;
	FShaderResourceParameter AOHistoryTextureParameter;
	FShaderParameter PrevViewProjMatrixParameter;
	FShaderParameter HistoryDistanceThresholdParameter;
	FShaderParameter HistoryConvergenceRateParameter;
	FShaderParameter ScreenEdgeLimitsParameter;
};

IMPLEMENT_SHADER_TYPE(,FHistoryUpdatePixelShader,TEXT("AmbientOcclusionShader"),TEXT("HistoryUpdatePixelMain"),SF_Pixel,0,0);

FGlobalBoundShaderState HistoryUpdateBoundShaderState;

/**
 * Updates the occlusion history buffer
 */
void HistoryUpdate(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, const FAmbientOcclusionSettings& AOSettings)
{
	SCOPED_DRAW_EVENT(OcclusionEventView)(DEC_SCENE_ITEMS,TEXT("HistoryUpdate"));

	if (GSceneRenderTargets.bAOHistoryNeedsCleared)
	{
		// Clear the entire history buffer to ensure the contents are valid. (no NAN/INFs)
		GSceneRenderTargets.BeginRenderingAOHistory();
		RHIClear(TRUE, FLinearColor::Black, FALSE, 0, FALSE, 0);
		GSceneRenderTargets.FinishRenderingAOHistory();
		GSceneRenderTargets.bAOHistoryNeedsCleared = FALSE;
	}
	
	// Bind the ambient occlusion history buffer as a render target.
	GSceneRenderTargets.BeginRenderingAOHistory();

	TShaderMapRef<FHistoryUpdateVertexShader> VertexShader(GetGlobalShaderMap());
	TShaderMapRef<FHistoryUpdatePixelShader> PixelShader(GetGlobalShaderMap());

	SetGlobalBoundShaderState(HistoryUpdateBoundShaderState, GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex));

	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
	// Disable depth test and writes
	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
	RHISetBlendState(TStaticBlendState<>::GetRHI());

	// Set the viewport to the current view in the occlusion history buffer.
	RHISetViewport(DownsampleDimensions.TargetX, DownsampleDimensions.TargetY, 0.0f, 
		DownsampleDimensions.TargetX + DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetY + DownsampleDimensions.TargetSizeY, 1.0f);				

	VertexShader->SetParameters(View);
	PixelShader->SetParameters(View, DownsampleDimensions, AOSettings);

	DrawDenormalizedQuad(
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		GSceneRenderTargets.GetAmbientOcclusionBufferSizeX(), GSceneRenderTargets.GetAmbientOcclusionBufferSizeY()
		);

	GSceneRenderTargets.FinishRenderingAOHistory();
}

/*-----------------------------------------------------------------------------
	TAOApplyPixelShader
-----------------------------------------------------------------------------*/

template<UBOOL bReadFromAOHistory>
class TAOApplyPixelShader : public FShader
{
	DECLARE_SHADER_TYPE(TAOApplyPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform) 
	{ 
		return Platform != SP_PCD3D_SM2 && Platform != SP_PS3; 
	}

	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("APPLY_FROM_AOHISTORY"), bReadFromAOHistory ? TEXT("1") : TEXT("0"));
	}

	TAOApplyPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
	FShader(Initializer)
	{
		AOParams.Bind(Initializer.ParameterMap);
		AOHistoryTextureParameter.Bind(Initializer.ParameterMap,TEXT("AOHistoryTexture"), TRUE);
		OcclusionColorParameter.Bind(Initializer.ParameterMap,TEXT("OcclusionColor"), TRUE);
	}
	TAOApplyPixelShader() {}

	void SetParameters(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, FLinearColor OcclusionColor)
	{
		if (bReadFromAOHistory)
		{
			SetTextureParameter(
				GetPixelShader(),
				AOHistoryTextureParameter,
				// Use linear filtering for the occlusion value on the upsample
				TStaticSamplerState<SF_Linear,AM_Wrap,AM_Wrap,AM_Wrap>::GetRHI(),
				GSceneRenderTargets.GetAOHistoryTexture()
				);
		}
		else
		{
			AOParams.Set(View, DownsampleDimensions, this);
		}

		SetPixelShaderValue(GetPixelShader(), OcclusionColorParameter, OcclusionColor);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << AOParams;
		Ar << AOHistoryTextureParameter;
		Ar << OcclusionColorParameter;
		return bShaderHasOutdatedParameters;
	}

private:
	FAmbientOcclusionParams AOParams;
	FShaderResourceParameter AOHistoryTextureParameter;
	FShaderParameter OcclusionColorParameter;
};

IMPLEMENT_SHADER_TYPE(template<>,TAOApplyPixelShader<FALSE>,TEXT("AmbientOcclusionShader"),TEXT("AOApplyMain"),SF_Pixel,0,0);
IMPLEMENT_SHADER_TYPE(template<>,TAOApplyPixelShader<TRUE>,TEXT("AmbientOcclusionShader"),TEXT("AOApplyMain"),SF_Pixel,0,0);

FGlobalBoundShaderState AOApplyBoundShaderState[2];

/** 
 * Applies the calculated occlusion value to scene color.
 */
void AmbientOcclusionApply(const FViewInfo& View, const FDownsampleDimensions& DownsampleDimensions, FLinearColor OcclusionColor, UBOOL bReadFromHistoryBuffer)
{
	SCOPED_DRAW_EVENT(OcclusionEventView)(DEC_SCENE_ITEMS,TEXT("AmbientOcclusionApply"));
	// Render to the scene color buffer.
	GSceneRenderTargets.BeginRenderingSceneColor();

	if (GRenderAmbientOcclusion && !GAOCombineWithSceneColor)
	{
		// Rendering AO but not scene color, so overwrite previous scene color calculations.
		// This is useful as a visualization of the occlusion factor.
		RHISetBlendState(TStaticBlendState<BO_Add,BF_SourceAlpha,BF_Zero>::GetRHI());
		OcclusionColor = FLinearColor::White;
	}
	else if (GRenderAmbientOcclusion && GAOCombineWithSceneColor)
	{
		// Lerp between the occlusion color and existing scene color (which only contains lighting) based on the calculated occlusion factor.
		RHISetBlendState(TStaticBlendState<BO_Add,BF_InverseSourceAlpha,BF_SourceAlpha>::GetRHI());
	}
	else
	{
		check(FALSE);
	}

	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
	// Disable depth test and writes
	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
	// Preserve destination scene color alpha, which contains scene depth on some platforms.
	RHISetColorWriteMask(CW_RGB);

	// Set the viewport to the current view
	RHISetViewport(View.RenderTargetX, View.RenderTargetY, 0.0f, View.RenderTargetX + View.RenderTargetSizeX, View.RenderTargetY + View.RenderTargetSizeY, 1.0f);				

	TShaderMapRef<FAmbientOcclusionVertexShader> VertexShader(GetGlobalShaderMap());
	VertexShader->SetParameters(View);

	if (bReadFromHistoryBuffer)
	{
		TShaderMapRef<TAOApplyPixelShader<TRUE> > PixelShader(GetGlobalShaderMap());
		PixelShader->SetParameters(View, DownsampleDimensions, OcclusionColor);
		SetGlobalBoundShaderState(AOApplyBoundShaderState[TRUE], GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex));
	}
	else
	{
		TShaderMapRef<TAOApplyPixelShader<FALSE> > PixelShader(GetGlobalShaderMap());
		PixelShader->SetParameters(View, DownsampleDimensions, OcclusionColor);
		SetGlobalBoundShaderState(AOApplyBoundShaderState[FALSE], GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex));
	}
	
	// Draw a full-view quad, with texture coordinates setup to read from the view in the occlusion buffer.
	DrawDenormalizedQuad(
		View.RenderTargetX, View.RenderTargetY,
		View.RenderTargetSizeX, View.RenderTargetSizeY,
		DownsampleDimensions.TargetX, DownsampleDimensions.TargetY,
		DownsampleDimensions.TargetSizeX, DownsampleDimensions.TargetSizeY,
		View.RenderTargetSizeX, View.RenderTargetSizeY,
		GSceneRenderTargets.GetAmbientOcclusionBufferSizeX(), GSceneRenderTargets.GetAmbientOcclusionBufferSizeY()
		);

	RHISetColorWriteMask(CW_RGBA);

	GSceneRenderTargets.FinishRenderingSceneColor(!(GRenderAmbientOcclusion && GAOCombineWithSceneColor));
}

FAmbientOcclusionSettings::FAmbientOcclusionSettings(const UAmbientOcclusionEffect* InEffect) :
	OcclusionColor(InEffect->OcclusionColor),
	OcclusionPower(InEffect->OcclusionPower),
	OcclusionScale(InEffect->OcclusionScale),
	OcclusionBias(InEffect->OcclusionBias),
	MinOcclusion(InEffect->MinOcclusion),
	OcclusionRadius(InEffect->OcclusionRadius),
	OcclusionAttenuation(InEffect->OcclusionAttenuation),
	HaloDistanceThreshold(InEffect->HaloDistanceThreshold),
	HaloOcclusion(InEffect->HaloOcclusion),
	OcclusionQuality((EAmbientOcclusionQuality)InEffect->OcclusionQuality),
	OcclusionFadeoutMinDistance(InEffect->OcclusionFadeoutMinDistance),
	OcclusionFadeoutMaxDistance(InEffect->OcclusionFadeoutMaxDistance),
	EdgeDistanceThreshold(InEffect->EdgeDistanceThreshold),
	EdgeDistanceScale(InEffect->EdgeDistanceScale),
	FilterDistanceScale(InEffect->FilterDistanceScale),
	FilterSize(InEffect->FilterSize),
	HistoryDistanceThreshold(InEffect->HistoryDistanceThreshold),
	HistoryConvergenceTime(InEffect->HistoryConvergenceTime)
{
}

/*-----------------------------------------------------------------------------
	FAmbientOcclusionSceneProxy
-----------------------------------------------------------------------------*/

class FAmbientOcclusionSceneProxy : public FPostProcessSceneProxy
{
public:
	/** 
	 * Initialization constructor. 
	 * @param InEffect - effect to mirror in this proxy
	 */
	FAmbientOcclusionSceneProxy(const UAmbientOcclusionEffect* InEffect,const FPostProcessSettings* WorldSettings) :
		FPostProcessSceneProxy(InEffect),
		AOSettings(InEffect)
	{
	}

	/**
	 * Render the post process effect
	 * Called by the rendering thread during scene rendering
	 * @param InDepthPriorityGroup - scene DPG currently being rendered
	 * @param View - current view
	 * @param CanvasTransform - same canvas transform used to render the scene
	 * @return TRUE if anything was rendered
	 */
	UBOOL Render(UINT InDepthPriorityGroup, FViewInfo& View, const FMatrix& CanvasTransform)
	{
		if (!GRenderAmbientOcclusion)
		{
			return FALSE;
		}

		// Currently untested on PS3 and unsupported on SM2
		if (GRHIShaderPlatform == SP_PS3 
			|| GRHIShaderPlatform == SP_PCD3D_SM2
			|| !GSystemSettings.RenderThreadSettings.bAllowAmbientOcclusion)
		{
			return FALSE;
		}

		// Should be enforced by the post process effect
		check(InDepthPriorityGroup == SDPG_World);

		SCOPED_DRAW_EVENT(AmbientOcclusionEvent)(DEC_SCENE_ITEMS,TEXT("AmbientOcclusion"));

		FDownsampleDimensions DownsampleDimensions(View);

		// Downsample depth and store it in the occlusion buffer.  
		// This reduces texture lookups required during the filter passes and redundant operations, 
		// such as using the max depth or converting to linear depth.
		DownsampleDepth(View, DownsampleDimensions);

		// Render the occlusion factor
		RenderOcclusion(View, DownsampleDimensions, AOSettings);

		// Filter the occlusion factor to reduce noise
		EdgePreservingFilter(View, DownsampleDimensions, TRUE, AOSettings);
		EdgePreservingFilter(View, DownsampleDimensions, FALSE, AOSettings);
		
		const UBOOL bUseHistoryBuffer = AOSettings.OcclusionQuality != AO_Low
			// Only use the history when realtime update is on, since the algorithm requires continuous frames.
			&& View.Family->bRealtimeUpdate;
		if (bUseHistoryBuffer)
		{
			// Lerp between the new occlusion value and the running history to reduce noise
			HistoryUpdate(View, DownsampleDimensions, AOSettings);
		}

		// Apply to scene color
		AmbientOcclusionApply(View, DownsampleDimensions, AOSettings.OcclusionColor, bUseHistoryBuffer);

		// Scene color needs to be resolved before being read again.
		return TRUE;
	}

	/**
	 * Tells FSceneRenderer whether to store the previous frame's transforms.
	 */
	virtual UBOOL RequiresPreviousTransforms() const
	{
		return TRUE;
	}

private:
	/** Mirrored properties. */
	FAmbientOcclusionSettings AOSettings;
};

IMPLEMENT_CLASS(UAmbientOcclusionEffect);

/**
 * Creates a proxy to represent the render info for a post process effect
 * @param WorldSettings - The world's post process settings for the view.
 * @return The proxy object.
 */
FPostProcessSceneProxy* UAmbientOcclusionEffect::CreateSceneProxy(const FPostProcessSettings* WorldSettings)
{
	return new FAmbientOcclusionSceneProxy(this,WorldSettings);
}

/**
 * @param View - current view
 * @return TRUE if the effect should be rendered
 */
UBOOL UAmbientOcclusionEffect::IsShown(const FSceneView* View) const
{
	if (IsInGameThread())
	{
		return GSystemSettings.bAllowAmbientOcclusion && UPostProcessEffect::IsShown(View);
	}
	else
	{
		return GSystemSettings.RenderThreadSettings.bAllowAmbientOcclusion && UPostProcessEffect::IsShown(View);
	}
}

void UAmbientOcclusionEffect::PostEditChange(UProperty* PropertyThatChanged)
{
	Super::PostEditChange(PropertyThatChanged);

	// Maximum world space threshold allowed
	const FLOAT WorldThresholdMax = 5000.0f;

	// Clamp settings to valid ranges.
	SceneDPG = SDPG_World;
	OcclusionPower = Clamp(OcclusionPower, 0.0001f, 50.0f);
	MinOcclusion = Clamp(MinOcclusion, 0.0f, 1.0f);
	OcclusionRadius = Max(0.0f, OcclusionRadius);
	OcclusionAttenuation = Clamp(OcclusionAttenuation, 1.0f, WorldThresholdMax);
	HaloDistanceThreshold = Clamp(HaloDistanceThreshold, 0.0f, WorldThresholdMax);
	HaloOcclusion = Clamp(HaloOcclusion, 0.0f, 100.0f);
	EdgeDistanceThreshold = Clamp(EdgeDistanceThreshold, 0.0f, WorldThresholdMax);
	EdgeDistanceScale = Clamp(EdgeDistanceScale, 0.0f, 1.0f);
	OcclusionFadeoutMinDistance = Clamp(OcclusionFadeoutMinDistance, 0.0f, (FLOAT)HALF_WORLD_MAX);
	OcclusionFadeoutMaxDistance = Clamp(OcclusionFadeoutMaxDistance, OcclusionFadeoutMinDistance, (FLOAT)HALF_WORLD_MAX);
	FilterDistanceScale = Clamp(FilterDistanceScale, 1.0f, WorldThresholdMax);
	FilterSize = Clamp<INT>(FilterSize, 2, 60);
	HistoryDistanceThreshold = Clamp(HistoryDistanceThreshold, 0.0f, WorldThresholdMax);
	HistoryConvergenceTime = Clamp(HistoryConvergenceTime, 0.001f, 30.0f);
}	
