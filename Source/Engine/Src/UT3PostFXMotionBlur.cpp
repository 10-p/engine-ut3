/*=============================================================================
	UT3PostFXMotionBlur.cpp: motion blur with a strength and a sample count (UT3PostFX.h).

	The strength scales retail's blur amount (how far a pixel is smeared for a given movement) before the velocity
	pass and the blur pass read it; nothing else about them changes. The sample count picks one of four pixel
	shaders compiled from PostFXMotionBlurShader.usf, which the pass draws with in place of retail's five-sample one.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "SceneFilterRendering.h"
#include "UT3PostFXPrivate.h"

#if UT3_WITH_POSTFX

/** The pixel shader's parameters, which are retail's (UnMotionBlurEffect.cpp). */
class FPostFXMotionBlurPixelShaderBase : public FGlobalShader
{
public:

	FPostFXMotionBlurPixelShaderBase() {}

	FPostFXMotionBlurPixelShaderBase(const FGlobalShaderType::CompiledShaderInitializerType& Initializer)
		:	FGlobalShader(Initializer)
	{
		SceneTextureParameters.Bind(Initializer.ParameterMap);
		VelocityBuffer.Bind(Initializer.ParameterMap, TEXT("VelocityBuffer"), TRUE );
		PrevViewProjParameter.Bind(Initializer.ParameterMap, TEXT("PrevViewProjMatrix"), TRUE );
		StaticVelocityParameters.Bind(Initializer.ParameterMap, TEXT("StaticVelocityParameters"), TRUE );
		DynamicVelocityParameters.Bind(Initializer.ParameterMap, TEXT("DynamicVelocityParameters"), TRUE );
		RenderTargetClampParameter.Bind(Initializer.ParameterMap, TEXT("RenderTargetClampParameter"), TRUE );
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << SceneTextureParameters << VelocityBuffer << PrevViewProjParameter << StaticVelocityParameters << DynamicVelocityParameters << RenderTargetClampParameter;
		return bShaderHasOutdatedParameters;
	}

	/** As FMotionBlurPixelShader::SetParameters. */
	void SetParameters( const FViewInfo& View, FLOAT BlurAmount, FLOAT MaxVelocity )
	{
		const FSceneViewState* ViewState = (FSceneViewState*)View.State;

		SceneTextureParameters.Set( &View, this, SF_Linear);
		SetTextureParameter( GetPixelShader(), VelocityBuffer, TStaticSamplerState<SF_Nearest>::GetRHI(), GSceneRenderTargets.GetVelocityTexture() );

		// The longest blur (MAX_PIXELVELOCITY is per frame at 30 a second).
		const FLOAT SizeX = View.SizeX;
		const FLOAT SizeY = View.SizeY;
		FLOAT VelocityX = MAX_PIXELVELOCITY * MaxVelocity;
		FLOAT VelocityY = MAX_PIXELVELOCITY * MaxVelocity * SizeY / SizeX;
		BlurAmount *= ViewState->MotionBlurTimeScale;

		SetPixelShaderValue( GetPixelShader(), StaticVelocityParameters, FVector4( 0.5f*BlurAmount, -0.5f*BlurAmount, VelocityX, VelocityY ) );
		SetPixelShaderValue( GetPixelShader(), DynamicVelocityParameters, FVector4( VelocityX, -VelocityY, 0.0f, 0.0f ) );

		FMatrix ScreenToWorld = FMatrix(
				FPlane(1,0,0,0),
				FPlane(0,1,0,0),
				FPlane(0,0,(1.0f - Z_PRECISION),1),
				FPlane(0,0,-View.NearClippingDistance * (1.0f - Z_PRECISION),0) ) * View.InvViewProjectionMatrix;
		ScreenToWorld.M[0][3] = 0.f;
		ScreenToWorld.M[1][3] = 0.f;
		ScreenToWorld.M[2][3] = 0.f;
		ScreenToWorld.M[3][3] = 1.f;
		SetPixelShaderValue( GetPixelShader(), PrevViewProjParameter, ScreenToWorld * View.PrevViewProjMatrix );

		const FVector4 RenderTargetClampValues(
			(View.RenderTargetX - GPixelCenterOffset) / (FLOAT)GSceneRenderTargets.GetBufferSizeX(),
			(View.RenderTargetY - GPixelCenterOffset) / (FLOAT)GSceneRenderTargets.GetBufferSizeY(),
			(View.RenderTargetX + View.RenderTargetSizeX - GPixelCenterOffset) / (FLOAT)GSceneRenderTargets.GetBufferSizeX(),
			(View.RenderTargetY + View.RenderTargetSizeY - GPixelCenterOffset) / (FLOAT)GSceneRenderTargets.GetBufferSizeY());
		SetPixelShaderValue( GetPixelShader(), RenderTargetClampParameter, RenderTargetClampValues );
	}

	FSceneTextureShaderParameters SceneTextureParameters;
	FShaderResourceParameter VelocityBuffer;
	FShaderParameter PrevViewProjParameter;
	FShaderParameter StaticVelocityParameters;
	FShaderParameter DynamicVelocityParameters;
	FShaderParameter RenderTargetClampParameter;
};

/** The whole picture blurred, by the camera's movement and by what moves in it. */
template<UINT NumSamples>
class TPostFXMotionBlurPixelShader : public FPostFXMotionBlurPixelShaderBase
{
	DECLARE_SHADER_TYPE(TPostFXMotionBlurPixelShader,Global);
public:
	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2;
	}
	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("NUM_SAMPLES"),*FString::Printf(TEXT("%u"),NumSamples));
	}
	TPostFXMotionBlurPixelShader() {}
	TPostFXMotionBlurPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FPostFXMotionBlurPixelShaderBase(Initializer)
	{
	}
};

/** Only what moves blurred. */
template<UINT NumSamples>
class TPostFXMotionBlurDynamicPixelShader : public FPostFXMotionBlurPixelShaderBase
{
	DECLARE_SHADER_TYPE(TPostFXMotionBlurDynamicPixelShader,Global);
public:
	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2;
	}
	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.Definitions.Set(TEXT("NUM_SAMPLES"),*FString::Printf(TEXT("%u"),NumSamples));
	}
	TPostFXMotionBlurDynamicPixelShader() {}
	TPostFXMotionBlurDynamicPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FPostFXMotionBlurPixelShaderBase(Initializer)
	{
	}
};

#define IMPLEMENT_POSTFX_MOTIONBLUR_SHADER_TYPE(NumSamples) \
	IMPLEMENT_SHADER_TYPE(template<>,TPostFXMotionBlurPixelShader<NumSamples>,TEXT("PostFXMotionBlurShader"),TEXT("MainPixelShader"),SF_Pixel,0,0); \
	IMPLEMENT_SHADER_TYPE(template<>,TPostFXMotionBlurDynamicPixelShader<NumSamples>,TEXT("PostFXMotionBlurShader"),TEXT("MainPixelShaderDynamicVelocitiesOnly"),SF_Pixel,0,0);

IMPLEMENT_POSTFX_MOTIONBLUR_SHADER_TYPE(4);
IMPLEMENT_POSTFX_MOTIONBLUR_SHADER_TYPE(8);
IMPLEMENT_POSTFX_MOTIONBLUR_SHADER_TYPE(12);
IMPLEMENT_POSTFX_MOTIONBLUR_SHADER_TYPE(16);

/** The sample counts there are shaders for, and each one's two shader types. */
enum { POSTFX_MOTIONBLUR_VARIANTS = 4 };
static const INT GPostFXMotionBlurSamples[POSTFX_MOTIONBLUR_VARIANTS] = { 4, 8, 12, 16 };
static FGlobalShaderType* GPostFXMotionBlurShaderTypes[POSTFX_MOTIONBLUR_VARIANTS][2] =
{
	{ &TPostFXMotionBlurPixelShader<4>::StaticType,		&TPostFXMotionBlurDynamicPixelShader<4>::StaticType },
	{ &TPostFXMotionBlurPixelShader<8>::StaticType,		&TPostFXMotionBlurDynamicPixelShader<8>::StaticType },
	{ &TPostFXMotionBlurPixelShader<12>::StaticType,	&TPostFXMotionBlurDynamicPixelShader<12>::StaticType },
	{ &TPostFXMotionBlurPixelShader<16>::StaticType,	&TPostFXMotionBlurDynamicPixelShader<16>::StaticType },
};

UBOOL PostFXMotionBlurShadersAvailable()
{
	for( INT Variant = 0; Variant < POSTFX_MOTIONBLUR_VARIANTS; Variant++ )
	{
		if( !GetGlobalShaderMap()->HasShader( GPostFXMotionBlurShaderTypes[Variant][0] ) || !GetGlobalShaderMap()->HasShader( GPostFXMotionBlurShaderTypes[Variant][1] ) )
		{
			return FALSE;
		}
	}
	return TRUE;
}

/** The variant whose sample count is nearest. */
static INT MotionBlurVariant( INT NumSamples )
{
	return Clamp( (NumSamples + 1) / 4 - 1, 0, POSTFX_MOTIONBLUR_VARIANTS - 1 );
}

INT PostFXAdjustMotionBlur( FLOAT& MotionBlurAmount, FLOAT& MaxVelocity )
{
	const FPostFXSettings& Settings = PostFXGetSettings();
	if( !Settings.bEnabled || !PostFXShadersAvailable() )
	{
		return 0;
	}
	// Strength 5 is retail's blur. Each two steps double (or halve) how far a pixel is smeared for the same
	// movement; the longest smear allowed follows at half that rate, so a fast turn at a high strength is still a
	// blur and not a wipe. 0 is no blur at all.
	const FLOAT Steps = Settings.MotionBlurStrength - 5.0f;
	MotionBlurAmount *= Settings.MotionBlurStrength <= 0.0f ? 0.0f : appPow( 2.0f, Steps / 2.0f );
	MaxVelocity *= appPow( 2.0f, Steps / 4.0f );
	return GPostFXMotionBlurSamples[ MotionBlurVariant( Settings.MotionBlurSamples ) ];
}

void PostFXSetMotionBlurShaders( const FViewInfo& View, FShader* VertexShader, INT NumSamples, UBOOL bFullMotionBlur, FLOAT MotionBlurAmount, FLOAT MaxVelocity )
{
	extern TGlobalResource<FFilterVertexDeclaration> GFilterVertexDeclaration;
	static FGlobalBoundShaderState BoundShaderStates[POSTFX_MOTIONBLUR_VARIANTS][2];

	const INT Variant = MotionBlurVariant( NumSamples );
	const INT Kind = bFullMotionBlur ? 0 : 1;
	FPostFXMotionBlurPixelShaderBase* PixelShader = (FPostFXMotionBlurPixelShaderBase*)GetGlobalShaderMap()->GetShader( GPostFXMotionBlurShaderTypes[Variant][Kind] );
	check(PixelShader);
	SetGlobalBoundShaderState( BoundShaderStates[Variant][Kind], GFilterVertexDeclaration.VertexDeclarationRHI, VertexShader, PixelShader, sizeof(FFilterVertex) );
	PixelShader->SetParameters( View, MotionBlurAmount, MaxVelocity );
}

#endif // UT3_WITH_POSTFX
