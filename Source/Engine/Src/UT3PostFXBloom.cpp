/*=============================================================================
	UT3PostFXBloom.cpp: the soft bloom (UT3PostFX.h).

	The bright parts of the scene, taken at half size with a soft threshold, are blurred over five levels, each
	half the size of the one before and with a wider kernel, each level read from the one before. The uber pass
	adds the five back with weights that go from "tight glow" to "wide haze" (UT3PostFXBlend.cpp). The blurs are
	drawn with retail's filter shaders; only the threshold pass is a shader of its own.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "SceneFilterRendering.h"
#include "UT3PostFXPrivate.h"

#if UT3_WITH_POSTFX

extern TGlobalResource<FFilterVertexDeclaration> GFilterVertexDeclaration;

/*-----------------------------------------------------------------------------
	The threshold pass's pixel shader.
-----------------------------------------------------------------------------*/

class FPostFXBloomBrightPixelShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FPostFXBloomBrightPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2;
	}

	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
	}

	FPostFXBloomBrightPixelShader() {}

	FPostFXBloomBrightPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FGlobalShader(Initializer)
	{
		SceneTextureParameters.Bind(Initializer.ParameterMap);
		ThresholdParameter.Bind(Initializer.ParameterMap,TEXT("PostFXBloomThreshold"),TRUE);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << SceneTextureParameters << ThresholdParameter;
		return bShaderHasOutdatedParameters;
	}

	FSceneTextureShaderParameters SceneTextureParameters;
	FShaderParameter ThresholdParameter;
};

IMPLEMENT_SHADER_TYPE(,FPostFXBloomBrightPixelShader,TEXT("PostFXBloomBrightPixelShader"),TEXT("Main"),SF_Pixel,0,0);

UBOOL PostFXBloomShadersAvailable()
{
	return GetGlobalShaderMap()->HasShader( &FPostFXBloomBrightPixelShader::StaticType );
}

/*-----------------------------------------------------------------------------
	The render targets: the thresholded half-size scene, and per level a scratch and a result.
-----------------------------------------------------------------------------*/

class FPostFXBloomTargets : public FRenderResource
{
public:

	enum { BrightTarget = 0, FirstScratch = 1, FirstResult = 1 + POSTFX_BLOOM_LEVELS, NumTargets = 1 + 2 * POSTFX_BLOOM_LEVELS };

	FPostFXBloomTargets()
		:	BufferSizeX(0), BufferSizeY(0)
	{
	}

	/** The targets for a scene colour buffer of this size; (0,0) gives them back. */
	void Allocate( UINT InBufferSizeX, UINT InBufferSizeY )
	{
		if( BufferSizeX != InBufferSizeX || BufferSizeY != InBufferSizeY )
		{
			BufferSizeX = InBufferSizeX;
			BufferSizeY = InBufferSizeY;
			UpdateRHI();
		}
	}

	/** A level's size: the scene colour buffer's, halved Level+1 times and rounded up. */
	UINT LevelSizeX( INT Level ) const { return Max<UINT>( 1, (BufferSizeX + (1 << (Level + 1)) - 1) >> (Level + 1) ); }
	UINT LevelSizeY( INT Level ) const { return Max<UINT>( 1, (BufferSizeY + (1 << (Level + 1)) - 1) >> (Level + 1) ); }

	virtual void InitDynamicRHI()
	{
		if( BufferSizeX > 0 && BufferSizeY > 0 )
		{
			for( INT TargetIndex = 0; TargetIndex < NumTargets; TargetIndex++ )
			{
				const INT Level = TargetLevel( TargetIndex );
				Textures[TargetIndex] = RHICreateTexture2D( LevelSizeX(Level), LevelSizeY(Level), PF_A16B16G16R16, 1, TexCreate_ResolveTargetable, NULL );
				Surfaces[TargetIndex] = RHICreateTargetableSurface( LevelSizeX(Level), LevelSizeY(Level), PF_A16B16G16R16, Textures[TargetIndex], 0, TEXT("PostFXBloom") );
			}
		}
	}

	virtual void ReleaseDynamicRHI()
	{
		RHISetRenderTarget( FSurfaceRHIRef(), FSurfaceRHIRef() );
		for( INT TargetIndex = 0; TargetIndex < NumTargets; TargetIndex++ )
		{
			Textures[TargetIndex].SafeRelease();
			Surfaces[TargetIndex].SafeRelease();
		}
	}

	/** The thresholded scene has the first level's size. */
	static INT TargetLevel( INT TargetIndex )
	{
		return TargetIndex == BrightTarget ? 0 : (TargetIndex - FirstScratch) % POSTFX_BLOOM_LEVELS;
	}

	UINT				BufferSizeX, BufferSizeY;
	FTexture2DRHIRef	Textures[NumTargets];
	FSurfaceRHIRef		Surfaces[NumTargets];
};

static TGlobalResource<FPostFXBloomTargets> GPostFXBloomTargets;

void PostFXReleaseBloomTargets()
{
	GPostFXBloomTargets.Allocate( 0, 0 );
}

/*-----------------------------------------------------------------------------
	The passes.
-----------------------------------------------------------------------------*/

/** A rectangle of a render target or texture, in its pixels. */
struct FPostFXRect
{
	FLOAT X, Y, SizeX, SizeY;
};

static void BeginTarget( INT TargetIndex )
{
	const INT Level = FPostFXBloomTargets::TargetLevel( TargetIndex );
	RHISetRenderTarget( GPostFXBloomTargets.Surfaces[TargetIndex], FSurfaceRHIRef() );
	RHISetViewport( 0, 0, 0.0f, GPostFXBloomTargets.LevelSizeX(Level), GPostFXBloomTargets.LevelSizeY(Level), 1.0f );
	// What lies beside the view's part of a level is black: a blur at the view's edge reads it.
	RHIClear( TRUE, FLinearColor(0,0,0,0), FALSE, 0, FALSE, 0 );
}

static void FinishTarget( INT TargetIndex )
{
	RHICopyToResolveTarget( GPostFXBloomTargets.Surfaces[TargetIndex], FALSE, FResolveParams() );
}

/**
 * One direction of a level's Gaussian blur, from one target to another. The taps are a texel of the destination
 * apart, so a source twice the size is halved by the same pass.
 * @param Radius - the kernel's radius in texels; its standard deviation is a third of that
 */
static void BlurPass( INT SourceIndex, const FPostFXRect& SourceRect, INT DestIndex, const FPostFXRect& DestRect, UBOOL bHorizontal, INT Radius )
{
	const INT SourceLevel = FPostFXBloomTargets::TargetLevel( SourceIndex );
	const INT DestLevel = FPostFXBloomTargets::TargetLevel( DestIndex );
	const UINT DestSizeX = GPostFXBloomTargets.LevelSizeX( DestLevel );
	const UINT DestSizeY = GPostFXBloomTargets.LevelSizeY( DestLevel );
	const FVector2D Step = bHorizontal ? FVector2D( 1.0f / DestSizeX, 0.0f ) : FVector2D( 0.0f, 1.0f / DestSizeY );

	// The centre tap, then pairs of taps on either side, each pair read as one sample between the two.
	FVector2D Offsets[MAX_FILTER_SAMPLES];
	FLinearColor Weights[MAX_FILTER_SAMPLES];
	UINT NumSamples = 0;
	FLOAT WeightSum = 0.0f;
	const FLOAT Sigma = Radius / 3.0f;
#define POSTFX_GAUSS(X) appExp( -0.5f * (X) * (X) / (Sigma * Sigma) )
	Offsets[NumSamples] = FVector2D( 0.0f, 0.0f );
	Weights[NumSamples] = FLinearColor::White;
	WeightSum += 1.0f;
	NumSamples++;
	for( INT Tap = 1; Tap < Radius && NumSamples + 2 <= MAX_FILTER_SAMPLES; Tap += 2 )
	{
		const FLOAT Weight0 = POSTFX_GAUSS( Tap );
		const FLOAT Weight1 = Tap + 1 < Radius ? POSTFX_GAUSS( Tap + 1 ) : 0.0f;
		const FLOAT PairWeight = Weight0 + Weight1;
		const FLOAT PairOffset = (Tap * Weight0 + (Tap + 1) * Weight1) / PairWeight;
		Offsets[NumSamples] = Step * PairOffset;
		Offsets[NumSamples + 1] = Step * -PairOffset;
		Weights[NumSamples] = Weights[NumSamples + 1] = FLinearColor::White * PairWeight;
		WeightSum += 2.0f * PairWeight;
		NumSamples += 2;
	}
#undef POSTFX_GAUSS
	for( UINT SampleIndex = 0; SampleIndex < NumSamples; SampleIndex++ )
	{
		Weights[SampleIndex] /= WeightSum;
	}

	BeginTarget( DestIndex );
	SetFilterShaders(
		TStaticSamplerState<SF_Linear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI(),
		GPostFXBloomTargets.Textures[SourceIndex],
		Offsets,
		Weights,
		NumSamples
		);
	DrawDenormalizedQuad(
		DestRect.X, DestRect.Y, DestRect.SizeX, DestRect.SizeY,
		SourceRect.X, SourceRect.Y, SourceRect.SizeX, SourceRect.SizeY,
		DestSizeX, DestSizeY,
		GPostFXBloomTargets.LevelSizeX( SourceLevel ), GPostFXBloomTargets.LevelSizeY( SourceLevel )
		);
	FinishTarget( DestIndex );
}

void PostFXRenderBloom( const FViewInfo& View, const FPostFXSettings& Settings, FPostFXBloomLevels& OutLevels )
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("PostFXBloom"));

	const UINT BufferSizeX = GSceneRenderTargets.GetBufferSizeX();
	const UINT BufferSizeY = GSceneRenderTargets.GetBufferSizeY();
	GPostFXBloomTargets.Allocate( BufferSizeX, BufferSizeY );

	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
	RHISetBlendState(TStaticBlendState<>::GetRHI());

	// The view's rectangle in each level.
	FPostFXRect LevelRects[POSTFX_BLOOM_LEVELS];
	for( INT Level = 0; Level < POSTFX_BLOOM_LEVELS; Level++ )
	{
		const FLOAT Scale = 1.0f / (FLOAT)(1 << (Level + 1));
		LevelRects[Level].X = View.RenderTargetX * Scale;
		LevelRects[Level].Y = View.RenderTargetY * Scale;
		LevelRects[Level].SizeX = View.RenderTargetSizeX * Scale;
		LevelRects[Level].SizeY = View.RenderTargetSizeY * Scale;
		OutLevels.Textures[Level] = GPostFXBloomTargets.Textures[FPostFXBloomTargets::FirstResult + Level];
		OutLevels.UVScale[Level] = FVector2D(
			(FLOAT)BufferSizeX * Scale / (FLOAT)GPostFXBloomTargets.LevelSizeX( Level ),
			(FLOAT)BufferSizeY * Scale / (FLOAT)GPostFXBloomTargets.LevelSizeY( Level ) );
	}

	// The scene at half size, each pixel the average of the four by four scene pixels around it, kept where it is
	// brighter than the threshold.
	{
		FVector2D SampleOffsets[4];
		for( INT SampleIndex = 0; SampleIndex < 4; SampleIndex++ )
		{
			SampleOffsets[SampleIndex] = FVector2D(
				((SampleIndex & 1) ? 1.0f : -1.0f) / (FLOAT)BufferSizeX,
				((SampleIndex & 2) ? 1.0f : -1.0f) / (FLOAT)BufferSizeY );
		}
		TShaderMapRef<TFilterVertexShader<4> > VertexShader(GetGlobalShaderMap());
		TShaderMapRef<FPostFXBloomBrightPixelShader> PixelShader(GetGlobalShaderMap());

		BeginTarget( FPostFXBloomTargets::BrightTarget );
		VertexShader->SetParameters( SampleOffsets );
		PixelShader->SceneTextureParameters.Set( &View, *PixelShader, SF_Linear );
		SetPixelShaderValue( PixelShader->GetPixelShader(), PixelShader->ThresholdParameter,
			FVector4( Settings.BloomThreshold, Settings.BloomKnee, 1.0f / POSTFX_BLOOM_RANGE, 0.0f ) );
		static FGlobalBoundShaderState BoundShaderState;
		SetGlobalBoundShaderState( BoundShaderState, GFilterVertexDeclaration.VertexDeclarationRHI, *VertexShader, *PixelShader, sizeof(FFilterVertex) );
		DrawDenormalizedQuad(
			LevelRects[0].X, LevelRects[0].Y, LevelRects[0].SizeX, LevelRects[0].SizeY,
			View.RenderTargetX, View.RenderTargetY, View.RenderTargetSizeX, View.RenderTargetSizeY,
			GPostFXBloomTargets.LevelSizeX(0), GPostFXBloomTargets.LevelSizeY(0),
			BufferSizeX, BufferSizeY
			);
		FinishTarget( FPostFXBloomTargets::BrightTarget );
	}

	// The levels: across into the level's scratch (from the level above, which halves it), then down into its result.
	static const INT BaseRadius[POSTFX_BLOOM_LEVELS] = { 3, 5, 7, 9, 11 };
	for( INT Level = 0; Level < POSTFX_BLOOM_LEVELS; Level++ )
	{
		const INT Radius = Clamp( appRound( BaseRadius[Level] * Settings.BloomKernelScale ), 1, MAX_FILTER_SAMPLES - 1 );
		const INT SourceIndex = Level == 0 ? (INT)FPostFXBloomTargets::BrightTarget : FPostFXBloomTargets::FirstResult + Level - 1;
		const FPostFXRect& SourceRect = LevelRects[ Level == 0 ? 0 : Level - 1 ];
		BlurPass( SourceIndex, SourceRect, FPostFXBloomTargets::FirstScratch + Level, LevelRects[Level], TRUE, Radius );
		BlurPass( FPostFXBloomTargets::FirstScratch + Level, LevelRects[Level], FPostFXBloomTargets::FirstResult + Level, LevelRects[Level], FALSE, Radius );
	}
}

#endif // UT3_WITH_POSTFX
