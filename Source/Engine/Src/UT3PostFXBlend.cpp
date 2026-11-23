/*=============================================================================
	UT3PostFXBlend.cpp: the uber pass with the soft bloom and a choice of tone mapper (UT3PostFX.h).

	Retail's uber pass blends the depth of field, adds its bloom, grades the picture and applies the gamma in one
	pixel shader. This is that pass with a pixel shader of our own: the same depth of field, the soft bloom's five
	levels added to the unclamped colour, then the tone mapper (which is given the frame's grading values, so a
	map's volumes and fades keep their say), then the same gamma. One pixel shader is compiled per tone mapper,
	and one more each for an HDR frame (UT3HDR.h), which the tone mapper's HDR function draws to the display's peak.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "SceneFilterRendering.h"
#include "DOFAndBloomEffect.h"
#include "UT3PostFXPrivate.h"
#include "UT3HDR.h"

#if UT3_WITH_POSTFX

extern TGlobalResource<FFilterVertexDeclaration> GFilterVertexDeclaration;

/*-----------------------------------------------------------------------------
	The tone mappers. A new one: its PostFXToneMap_<Name>.usf, a row here, its #elif in PostFXBlendPixelShader.usf
	and its shader type below.
-----------------------------------------------------------------------------*/

const FPostFXToneMapper GPostFXToneMappers[] =
{
	// Retail's grading: clamp at 1, then shadows, highlights, midtones and desaturation.
	{ TEXT("Legacy"), 0, {} },
	// PostFXToneMap_Natural.usf: a roll-off in place of the clamp, the map's grading in part.
	{ TEXT("Natural"), 8, {
		{ TEXT("Exposure"),				1.05f,	0.25f,	4.0f },
		{ TEXT("WhitePoint"),			2.5f,	1.0f,	16.0f },
		{ TEXT("ShoulderStart"),		0.75f,	0.0f,	0.95f },
		{ TEXT("Toe"),					0.1f,	0.0f,	1.0f },
		{ TEXT("GradeAmount"),			0.8f,	0.0f,	1.0f },
		{ TEXT("DesaturationAmount"),	0.5f,	0.0f,	1.0f },
		{ TEXT("Vibrance"),				0.25f,	0.0f,	1.0f },
		{ TEXT("HueKeep"),				0.5f,	0.0f,	1.0f },
	} },
};
const INT GPostFXNumToneMappers = ARRAY_COUNT(GPostFXToneMappers);

/*-----------------------------------------------------------------------------
	The pixel shader.
-----------------------------------------------------------------------------*/

class FPostFXBlendPixelShaderBase : public FGlobalShader
{
public:

	FPostFXBlendPixelShaderBase() {}

	FPostFXBlendPixelShaderBase(const FGlobalShaderType::CompiledShaderInitializerType& Initializer)
		:	FGlobalShader(Initializer)
		,	DOFParameters(Initializer.ParameterMap)
	{
		SceneTextureParameters.Bind(Initializer.ParameterMap);
		BlurredImageParameter.Bind(Initializer.ParameterMap,TEXT("BlurredImage"),TRUE);
		for( INT Level = 0; Level < POSTFX_BLOOM_LEVELS; Level++ )
		{
			BloomLevelParameters[Level].Bind(Initializer.ParameterMap,*FString::Printf(TEXT("PostFXBloomLevel%i"),Level),TRUE);
		}
		BloomWeightsParameter.Bind(Initializer.ParameterMap,TEXT("PostFXBloomWeights"),TRUE);
		BloomUVScaleParameter.Bind(Initializer.ParameterMap,TEXT("PostFXBloomUVScale"),TRUE);
		GradeShadowsParameter.Bind(Initializer.ParameterMap,TEXT("PostFXGradeShadows"),TRUE);
		GradeInvHighLightsParameter.Bind(Initializer.ParameterMap,TEXT("PostFXGradeInvHighLights"),TRUE);
		GradeMidTonesParameter.Bind(Initializer.ParameterMap,TEXT("PostFXGradeMidTones"),TRUE);
		ToneMapValuesParameter.Bind(Initializer.ParameterMap,TEXT("PostFXToneMapValues"),TRUE);
		GammaColorScaleAndInverseParameter.Bind(Initializer.ParameterMap,TEXT("GammaColorScaleAndInverse"),TRUE);
		GammaOverlayColorParameter.Bind(Initializer.ParameterMap,TEXT("GammaOverlayColor"),TRUE);
		HDRValuesParameter.Bind(Initializer.ParameterMap,TEXT("PostFXHDRValues"),TRUE);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << DOFParameters << SceneTextureParameters << BlurredImageParameter;
		for( INT Level = 0; Level < POSTFX_BLOOM_LEVELS; Level++ )
		{
			Ar << BloomLevelParameters[Level];
		}
		Ar << BloomWeightsParameter << BloomUVScaleParameter;
		Ar << GradeShadowsParameter << GradeInvHighLightsParameter << GradeMidTonesParameter << ToneMapValuesParameter;
		Ar << GammaColorScaleAndInverseParameter << GammaOverlayColorParameter << HDRValuesParameter;
		return bShaderHasOutdatedParameters;
	}

	FDOFShaderParameters			DOFParameters;
	FSceneTextureShaderParameters	SceneTextureParameters;
	FShaderResourceParameter		BlurredImageParameter;
	FShaderResourceParameter		BloomLevelParameters[POSTFX_BLOOM_LEVELS];
	FShaderParameter				BloomWeightsParameter;
	FShaderParameter				BloomUVScaleParameter;
	FShaderParameter				GradeShadowsParameter;
	FShaderParameter				GradeInvHighLightsParameter;
	FShaderParameter				GradeMidTonesParameter;
	FShaderParameter				ToneMapValuesParameter;
	FShaderParameter				GammaColorScaleAndInverseParameter;
	FShaderParameter				GammaOverlayColorParameter;
	FShaderParameter				HDRValuesParameter;
};

/** The blend pixel shader with tone mapper number ToneMapper of GPostFXToneMappers. */
template<UINT ToneMapper>
class TPostFXBlendPixelShader : public FPostFXBlendPixelShaderBase
{
	DECLARE_SHADER_TYPE(TPostFXBlendPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2;
	}

	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("POSTFX_TONEMAPPER"),*FString::Printf(TEXT("%u"),ToneMapper));
	}

	TPostFXBlendPixelShader() {}

	TPostFXBlendPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FPostFXBlendPixelShaderBase(Initializer)
	{
	}
};

IMPLEMENT_SHADER_TYPE(template<>,TPostFXBlendPixelShader<0>,TEXT("PostFXBlendPixelShader"),TEXT("Main"),SF_Pixel,0,0);
IMPLEMENT_SHADER_TYPE(template<>,TPostFXBlendPixelShader<1>,TEXT("PostFXBlendPixelShader"),TEXT("Main"),SF_Pixel,0,0);

/** The shader type of each tone mapper, in GPostFXToneMappers' order. */
static FGlobalShaderType* GPostFXBlendShaderTypes[] =
{
	&TPostFXBlendPixelShader<0>::StaticType,
	&TPostFXBlendPixelShader<1>::StaticType,
};

#if UT3_WITH_HDR
/** The blend pixel shader of an HDR frame with tone mapper number ToneMapper. */
template<UINT ToneMapper>
class TPostFXBlendHDRPixelShader : public FPostFXBlendPixelShaderBase
{
	DECLARE_SHADER_TYPE(TPostFXBlendHDRPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2;
	}

	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("POSTFX_TONEMAPPER"),*FString::Printf(TEXT("%u"),ToneMapper));
		OutEnvironment.Definitions.Set(TEXT("POSTFX_HDR"),TEXT("1"));
	}

	TPostFXBlendHDRPixelShader() {}

	TPostFXBlendHDRPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FPostFXBlendPixelShaderBase(Initializer)
	{
	}
};

IMPLEMENT_SHADER_TYPE(template<>,TPostFXBlendHDRPixelShader<0>,TEXT("PostFXBlendPixelShader"),TEXT("Main"),SF_Pixel,0,0);
IMPLEMENT_SHADER_TYPE(template<>,TPostFXBlendHDRPixelShader<1>,TEXT("PostFXBlendPixelShader"),TEXT("Main"),SF_Pixel,0,0);

static FGlobalShaderType* GPostFXBlendHDRShaderTypes[] =
{
	&TPostFXBlendHDRPixelShader<0>::StaticType,
	&TPostFXBlendHDRPixelShader<1>::StaticType,
};

/** Whether the HDR frame's blend shaders are in the global shader map. */
static UBOOL PostFXBlendHDRShadersAvailable()
{
	static UBOOL bAvailable = FALSE;
	if( !bAvailable && GRHIShaderPlatform != SP_PCD3D_SM2 )
	{
		bAvailable = TRUE;
		for( INT Index = 0; Index < ARRAY_COUNT(GPostFXBlendHDRShaderTypes) && bAvailable; Index++ )
		{
			bAvailable = GetGlobalShaderMap()->HasShader( GPostFXBlendHDRShaderTypes[Index] );
		}
	}
	return bAvailable;
}
#endif

UBOOL PostFXShadersAvailable()
{
	// Once they are there they stay.
	static UBOOL bAvailable = FALSE;
	if( !bAvailable && GRHIShaderPlatform != SP_PCD3D_SM2 )
	{
		bAvailable = PostFXBloomShadersAvailable() && PostFXMotionBlurShadersAvailable();
		for( INT Index = 0; Index < ARRAY_COUNT(GPostFXBlendShaderTypes) && bAvailable; Index++ )
		{
			bAvailable = GetGlobalShaderMap()->HasShader( GPostFXBlendShaderTypes[Index] );
		}
	}
	return bAvailable;
}

/*-----------------------------------------------------------------------------
	The scene proxy.
-----------------------------------------------------------------------------*/

/** The bloom scale of a world that sets none ([Engine.WorldInfo] DefaultPostProcessSettings): a map's is read against it. */
static const FLOAT GPostFXReferenceBloomScale = 0.2f;

class FPostFXUberSceneProxy : public FDOFAndBloomPostProcessSceneProxy
{
public:

	FPostFXUberSceneProxy(const UUberPostProcessEffect* InEffect,const FPostProcessSettings* WorldSettings,const FPostFXSettings& InSettings)
		:	FDOFAndBloomPostProcessSceneProxy(InEffect, WorldSettings)
		,	SceneShadows(WorldSettings ? WorldSettings->Scene_Shadows : InEffect->SceneShadows)
		,	SceneHighLights(WorldSettings ? WorldSettings->Scene_HighLights : InEffect->SceneHighLights)
		,	SceneMidTones(WorldSettings ? WorldSettings->Scene_MidTones : InEffect->SceneMidTones)
		,	SceneDesaturation(WorldSettings ? WorldSettings->Scene_Desaturation : InEffect->SceneDesaturation)
		,	Settings(InSettings)
	{
		if(WorldSettings && !WorldSettings->bEnableSceneEffect)
		{
			SceneShadows = FVector(0.f, 0.f, 0.f);
			SceneHighLights = FVector(1.f, 1.f, 1.f);
			SceneMidTones = FVector(1.f, 1.f, 1.f);
			SceneDesaturation = 0.f;
		}

		// The soft bloom takes the place of retail's: the gather pass is told to collect none, and the strength
		// follows what the map asked of retail's (none where the map has it off).
		SoftBloomScale = 0.0f;
		if( Settings.bSoftBloom )
		{
			const FLOAT MapScale = Clamp( BloomScale / GPostFXReferenceBloomScale, 0.0f, 2.0f );
			SoftBloomScale = BloomScale > 0.0f ? Settings.BloomStrength * Lerp( 1.0f, MapScale, Settings.BloomMapScaleInfluence ) : 0.0f;
			BloomScale = 0.0f;
		}
	}

	UBOOL Render(UINT InDepthPriorityGroup,FViewInfo& View,const FMatrix& CanvasTransform)
	{
		SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("PostFXUberPostProcessing"));

		check(SDPG_PostProcess==InDepthPriorityGroup);
		check(FALSE==View.bUseLDRSceneColor);

		const UINT BufferSizeX = GSceneRenderTargets.GetBufferSizeX();
		const UINT BufferSizeY = GSceneRenderTargets.GetBufferSizeY();
		const UINT FilterBufferSizeX = GSceneRenderTargets.GetFilterBufferSizeX();
		const UINT FilterBufferSizeY = GSceneRenderTargets.GetFilterBufferSizeY();
		const UINT FilterDownsampleFactor = GSceneRenderTargets.GetFilterDownsampleFactor();
		const UINT DownsampledSizeX = View.RenderTargetSizeX / FilterDownsampleFactor;
		const UINT DownsampledSizeY = View.RenderTargetSizeY / FilterDownsampleFactor;

		if( BloomScale > 0.0f || MaxNearBlurAmount > 0.0f || MaxFarBlurAmount > 0.0f )
		{
			// Retail's gather and blur: the depth of field's blurred scene (and retail's bloom when the soft one is off).
			RenderDOFAndBloomGatherPass( View);
			GaussianBlurFilterBuffer( DownsampledSizeX,DownsampledSizeY,BlurKernelSize);
		}
		else
		{
			// Nothing to gather: the blend reads "no blurred scene" from a cleared filter buffer.
			RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
			RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
			RHISetBlendState(TStaticBlendState<>::GetRHI());
			GSceneRenderTargets.BeginRenderingFilter();
			RHIClear(TRUE,FLinearColor(0,0,0,0),FALSE,0,FALSE,0);
			GSceneRenderTargets.FinishRenderingFilter();
		}

		FPostFXBloomLevels BloomLevels;
		const UBOOL bDrawSoftBloom = SoftBloomScale > 0.0f;
		if( bDrawSoftBloom )
		{
			PostFXRenderBloom( View, Settings, BloomLevels );
		}

		FLOAT DisplayGamma = View.Family->RenderTarget->GetDisplayGamma();

		UBOOL bHDR = FALSE;
		FVector4 HDRShaderValues( 1.0f, 1.0f, 0.0f, 0.0f );
#if UT3_WITH_HDR
		// An HDR frame (UT3HDR.h): the tone mapper's HDR function, to the display's peak.
		if( View.Family->bResolveScene && HDRIsOutputTarget(View.Family->RenderTarget) && PostFXBlendHDRShadersAvailable() )
		{
			bHDR = TRUE;
			HDRShaderValues = HDRGetShaderValues( DisplayGamma );
		}
#endif
		// An HDR frame that another effect or an upscale follows stays in the scene colour, tone mapped and linear
		// (the 8-bit LDR scene colour would cut it off at 1): the copy to the view's target gives it the gamma and
		// the view's colour scale (PostFXFinishHDRViewTarget).
		const UBOOL bHDRInSceneColor = bHDR && !(FinalEffectInGroup && !GSystemSettings.NeedsUpscale());

		// if the scene wasn't meant to be resolved to LDR then continue rendering to HDR
		if( !View.Family->bResolveScene || bHDRInSceneColor )
		{
			GSceneRenderTargets.BeginRenderingSceneColor();
			DisplayGamma = 1.0f;
		}
		else
		{
			// the final effect renders straight to the view's render target unless an upscale is needed
			if (FinalEffectInGroup && !GSystemSettings.NeedsUpscale())
			{
				RHISetRenderTarget(View.Family->RenderTarget->GetRenderTargetSurface(), FSurfaceRHIRef());
			}
			else
			{
				GSceneRenderTargets.BeginRenderingSceneColorLDR();
			}
		}

		TShaderMapRef<FDOFAndBloomBlendVertexShader> BlendVertexShader(GetGlobalShaderMap());
		FGlobalShaderType* BlendShaderType = GPostFXBlendShaderTypes[Settings.ToneMapper];
#if UT3_WITH_HDR
		if( bHDR )
		{
			BlendShaderType = GPostFXBlendHDRShaderTypes[Settings.ToneMapper];
		}
#endif
		FPostFXBlendPixelShaderBase* BlendPixelShader = (FPostFXBlendPixelShaderBase*)GetGlobalShaderMap()->GetShader( BlendShaderType );
		check(BlendPixelShader);

		SetPixelShaderValue( BlendPixelShader->GetPixelShader(), BlendPixelShader->HDRValuesParameter, HDRShaderValues );

		BlendPixelShader->DOFParameters.Set(
			BlendPixelShader,
			FocusDistance,
			FocusInnerRadius,
			FalloffExponent,
			MaxNearBlurAmount,
			MaxFarBlurAmount
			);

		// The frame's grading values, as retail's shader takes them.
		const FLOAT Desaturation = Clamp(SceneDesaturation, 0.f, 1.f);
		SetPixelShaderValue( BlendPixelShader->GetPixelShader(), BlendPixelShader->GradeShadowsParameter,
			FVector4( SceneShadows.X, SceneShadows.Y, SceneShadows.Z, Desaturation ) );
		SetPixelShaderValue( BlendPixelShader->GetPixelShader(), BlendPixelShader->GradeInvHighLightsParameter,
			FVector4( 1.f / SceneHighLights.X, 1.f / SceneHighLights.Y, 1.f / SceneHighLights.Z, 0.f ) );
		SetPixelShaderValue( BlendPixelShader->GetPixelShader(), BlendPixelShader->GradeMidTonesParameter,
			FVector4( SceneMidTones.X, SceneMidTones.Y, SceneMidTones.Z, 0.f ) );

		// The tone mapper's own numbers.
		FVector4 ToneMapValues[POSTFX_TONEMAP_VALUES / 4];
		for( INT Index = 0; Index < POSTFX_TONEMAP_VALUES; Index++ )
		{
			ToneMapValues[Index / 4][Index % 4] = Settings.ToneMapValues[Settings.ToneMapper][Index];
		}
		SetPixelShaderValues( BlendPixelShader->GetPixelShader(), BlendPixelShader->ToneMapValuesParameter, ToneMapValues, POSTFX_TONEMAP_VALUES / 4 );

		// The gamma, as retail's shader takes it.
		{
			const FLOAT InvDisplayGamma = 1.f / Max<FLOAT>(DisplayGamma,KINDA_SMALL_NUMBER);
			// (an HDR frame that stays in the scene colour gets its colour scale and overlay with the gamma, later)
			const FLinearColor ColorScale = bHDRInSceneColor ? FLinearColor(1.f,1.f,1.f,1.f) : View.ColorScale;
			const FLinearColor OverlayColor = bHDRInSceneColor ? FLinearColor(0.f,0.f,0.f,0.f) : View.OverlayColor;
			const FLOAT OneMinusOverlayBlend = 1.f - OverlayColor.A;
			FVector4 ColorScaleAndInverse;
			ColorScaleAndInverse.X = Max<FLOAT>(ColorScale.R * OneMinusOverlayBlend, KINDA_SMALL_NUMBER);
			ColorScaleAndInverse.Y = Max<FLOAT>(ColorScale.G * OneMinusOverlayBlend, KINDA_SMALL_NUMBER);
			ColorScaleAndInverse.Z = Max<FLOAT>(ColorScale.B * OneMinusOverlayBlend, KINDA_SMALL_NUMBER);
			ColorScaleAndInverse.W = InvDisplayGamma;
			SetPixelShaderValue( BlendPixelShader->GetPixelShader(), BlendPixelShader->GammaColorScaleAndInverseParameter, ColorScaleAndInverse );
			SetPixelShaderValue( BlendPixelShader->GetPixelShader(), BlendPixelShader->GammaOverlayColorParameter,
				FVector4(
					OverlayColor.R * OverlayColor.A / ColorScaleAndInverse.X,
					OverlayColor.G * OverlayColor.A / ColorScaleAndInverse.Y,
					OverlayColor.B * OverlayColor.A / ColorScaleAndInverse.Z,
					0.f ) );
		}

		BlendPixelShader->SceneTextureParameters.Set(&View,BlendPixelShader);

		SetTextureParameter(
			BlendPixelShader->GetPixelShader(),
			BlendPixelShader->BlurredImageParameter,
			TStaticSamplerState<SF_Linear>::GetRHI(),
			GSceneRenderTargets.GetFilterColorTexture()
			);

		// The soft bloom's levels and what each adds: its factor, turned towards the wide levels by the radius, times
		// the strength. Without the soft bloom the levels weigh nothing and the filter buffer stands in for them.
		FVector4 BloomWeights[POSTFX_BLOOM_LEVELS];
		FVector4 BloomUVScale[POSTFX_BLOOM_LEVELS];
		for( INT Level = 0; Level < POSTFX_BLOOM_LEVELS; Level++ )
		{
			const FLOAT Factor = Lerp( Settings.BloomFactor[Level], 1.2f - Settings.BloomFactor[Level], Settings.BloomRadius );
			const FLOAT Weight = bDrawSoftBloom ? SoftBloomScale * Factor * POSTFX_BLOOM_RANGE : 0.0f;
			BloomWeights[Level] = FVector4( Weight, Weight, Weight, 0.0f );
			BloomUVScale[Level] = bDrawSoftBloom ? FVector4( BloomLevels.UVScale[Level].X, BloomLevels.UVScale[Level].Y, 0.0f, 0.0f ) : FVector4( 1.0f, 1.0f, 0.0f, 0.0f );
			SetTextureParameter(
				BlendPixelShader->GetPixelShader(),
				BlendPixelShader->BloomLevelParameters[Level],
				TStaticSamplerState<SF_Linear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI(),
				bDrawSoftBloom ? BloomLevels.Textures[Level] : GSceneRenderTargets.GetFilterColorTexture()
				);
		}
		SetPixelShaderValues( BlendPixelShader->GetPixelShader(), BlendPixelShader->BloomWeightsParameter, BloomWeights, POSTFX_BLOOM_LEVELS );
		SetPixelShaderValues( BlendPixelShader->GetPixelShader(), BlendPixelShader->BloomUVScaleParameter, BloomUVScale, POSTFX_BLOOM_LEVELS );

		SetGlobalBoundShaderState( BlendBoundShaderStates[bHDR ? 1 : 0][Settings.ToneMapper], GFilterVertexDeclaration.VertexDeclarationRHI, *BlendVertexShader, BlendPixelShader, sizeof(FFilterVertex));

		if( FinalEffectInGroup
			&& View.Family->bResolveScene
			&& !GSystemSettings.NeedsUpscale() )
		{
			// Straight into the view's render target: the scene colour's coordinates are worked out for that target
			// (and for a view that does not start at its corner), as retail's uber pass does.
			UINT TargetSizeX = View.Family->RenderTarget->GetSizeX();
			UINT TargetSizeY = View.Family->RenderTarget->GetSizeY();

			FLOAT ScaleX = TargetSizeX / static_cast<float>(BufferSizeX);
			FLOAT ScaleY = TargetSizeY / static_cast<float>(BufferSizeY);

			FLOAT UVScaleX  = +0.5f * ScaleX;
			FLOAT UVScaleY  = -0.5f * ScaleY;

			FLOAT UVOffsetX = +0.5f * ScaleX + GPixelCenterOffset / static_cast<float>(BufferSizeX);
			FLOAT UVOffsetY = +0.5f * ScaleY + GPixelCenterOffset / static_cast<float>(BufferSizeY);

			UVOffsetX -= (View.X - View.RenderTargetX ) / BufferSizeX;
			UVOffsetY -= (View.Y - View.RenderTargetY ) / BufferSizeY;

			SetVertexShaderValue(
				BlendVertexShader->GetVertexShader(),
				BlendVertexShader->SceneCoordinateScaleBiasParameter,
				FVector4(
					UVScaleX,
					UVScaleY,
					UVOffsetY,
					UVOffsetX
					)
				);

			DrawDenormalizedQuad(
				View.X, View.Y, View.SizeX, View.SizeY,
				1,1, DownsampledSizeX,DownsampledSizeY,
				TargetSizeX, TargetSizeY,
				FilterBufferSizeX, FilterBufferSizeY);
		}
		else
		{
			SetVertexShaderValue(
				BlendVertexShader->GetVertexShader(),
				BlendVertexShader->SceneCoordinateScaleBiasParameter,
				FVector4(
					+0.5f,
					-0.5f,
					+0.5f + GPixelCenterOffset / BufferSizeY,
					+0.5f + GPixelCenterOffset / BufferSizeX
					)
				);

			if( bHDRInSceneColor )
			{
				// (the scene colour's alpha is the scene's depth, which the effects after this one read)
				RHISetColorWriteMask( CW_RED|CW_GREEN|CW_BLUE );
			}

			DrawDenormalizedQuad(
				View.RenderTargetX,View.RenderTargetY, View.RenderTargetSizeX,View.RenderTargetSizeY,
				1,1, DownsampledSizeX,DownsampledSizeY,
				BufferSizeX, BufferSizeY,
				FilterBufferSizeX, FilterBufferSizeY);

			if( bHDRInSceneColor )
			{
				RHISetColorWriteMask( CW_RED|CW_GREEN|CW_BLUE|CW_ALPHA );
			}

			FResolveParams ResolveParams;
			ResolveParams.X1 = View.RenderTargetX;
			ResolveParams.Y1 = View.RenderTargetY;
			ResolveParams.X2 = View.RenderTargetX + View.RenderTargetSizeX;
			ResolveParams.Y2 = View.RenderTargetY + View.RenderTargetSizeY;

			if( View.Family->bResolveScene && !bHDRInSceneColor )
			{
				GSceneRenderTargets.FinishRenderingSceneColorLDR(TRUE,ResolveParams);
			}
			else
			{
				GSceneRenderTargets.FinishRenderingSceneColor(TRUE);
			}
		}

#if UT3_WITH_HDR
		if( bHDRInSceneColor )
		{
			// The scene colour is still the floating point one, tone mapped.
			View.bPostFXToneMapped = TRUE;
		}
		else
#endif
		{
			// From here on the scene colour is in an LDR surface.
			View.bUseLDRSceneColor = TRUE;
		}

		return TRUE;
	}

protected:
	/** the frame's grading values (UberPostProcessEffect.uc) */
	FVector			SceneShadows;
	FVector			SceneHighLights;
	FVector			SceneMidTones;
	FLOAT			SceneDesaturation;

	/** the feature's settings when the proxy was made */
	FPostFXSettings	Settings;
	/** the soft bloom's strength for this frame; 0: none is drawn */
	FLOAT			SoftBloomScale;

	/** [1]: of an HDR frame's shaders */
	static FGlobalBoundShaderState BlendBoundShaderStates[2][POSTFX_MAX_TONEMAPPERS];
};

FGlobalBoundShaderState FPostFXUberSceneProxy::BlendBoundShaderStates[2][POSTFX_MAX_TONEMAPPERS];

FPostProcessSceneProxy* PostFXCreateUberProxy( const UUberPostProcessEffect* Effect, const FPostProcessSettings* WorldSettings )
{
	FPostFXSettings Settings = PostFXGetSettings();
	UBOOL bWanted = Settings.bEnabled && (Settings.bSoftBloom || Settings.ToneMapper != 0 || Settings.bAlwaysBlend) && PostFXShadersAvailable();
#if UT3_WITH_HDR
	// An HDR frame (UT3HDR.h) is drawn by this pass whatever else is set: retail's cuts every colour off at 1.
	if( !bWanted && HDRIsActive() && PostFXShadersAvailable() )
	{
		if( !Settings.bEnabled )
		{
			Settings.bSoftBloom = FALSE;
			Settings.ToneMapper = 0;
		}
		bWanted = TRUE;
	}
#endif

	// The soft bloom's render targets are held only while it may draw.
	static UBOOL bHoldsBloomTargets = FALSE;
	const UBOOL bNeedsBloomTargets = bWanted && Settings.bSoftBloom;
	if( bHoldsBloomTargets && !bNeedsBloomTargets )
	{
		ENQUEUE_UNIQUE_RENDER_COMMAND( PostFXReleaseBloomTargetsCommand, { PostFXReleaseBloomTargets(); } );
	}
	bHoldsBloomTargets = bNeedsBloomTargets;

	return bWanted ? new FPostFXUberSceneProxy( Effect, WorldSettings, Settings ) : NULL;
}

#endif // UT3_WITH_POSTFX
