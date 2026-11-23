/*=============================================================================
	UT3PostFXHDR.cpp: an HDR frame's scene colour copied to the view's render target (UT3HDR.h).

	Retail's copy (FSceneRenderer::FinishRenderViewTarget, GammaCorrectionPixelShader.usf) cuts every colour off
	at 1 before the gamma. For an HDR frame this one takes its place: the scene colour is either the tone mapped
	frame the uber pass left there (UT3PostFXBlend.cpp), or, when no uber pass drew, the scene as it was lit, which
	is rolled off to the display's peak here.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "SceneFilterRendering.h"
#include "UT3PostFXPrivate.h"
#include "UT3HDR.h"

#if UT3_WITH_HDR

extern TGlobalResource<FFilterVertexDeclaration> GFilterVertexDeclaration;

class FPostFXHDRCopyPixelShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FPostFXHDRCopyPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return Platform != SP_PCD3D_SM2;
	}

	FPostFXHDRCopyPixelShader() {}

	FPostFXHDRCopyPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		:	FGlobalShader(Initializer)
	{
		SceneTextureParameter.Bind(Initializer.ParameterMap,TEXT("SceneColorTexture"),TRUE);
		InverseGammaParameter.Bind(Initializer.ParameterMap,TEXT("InverseGamma"),TRUE);
		ColorScaleParameter.Bind(Initializer.ParameterMap,TEXT("ColorScale"),TRUE);
		OverlayColorParameter.Bind(Initializer.ParameterMap,TEXT("OverlayColor"),TRUE);
		HDRValuesParameter.Bind(Initializer.ParameterMap,TEXT("PostFXHDRValues"),TRUE);
		CopyValuesParameter.Bind(Initializer.ParameterMap,TEXT("PostFXHDRCopyValues"),TRUE);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FGlobalShader::Serialize(Ar);
		Ar << SceneTextureParameter << InverseGammaParameter << ColorScaleParameter << OverlayColorParameter << HDRValuesParameter << CopyValuesParameter;
		return bShaderHasOutdatedParameters;
	}

	FShaderResourceParameter	SceneTextureParameter;
	FShaderParameter			InverseGammaParameter;
	FShaderParameter			ColorScaleParameter;
	FShaderParameter			OverlayColorParameter;
	FShaderParameter			HDRValuesParameter;
	FShaderParameter			CopyValuesParameter;
};

IMPLEMENT_SHADER_TYPE(,FPostFXHDRCopyPixelShader,TEXT("PostFXHDRCopyPixelShader"),TEXT("Main"),SF_Pixel,0,0);

UBOOL PostFXFinishHDRViewTarget( const FViewInfo* View, const FSceneViewFamily& ViewFamily, FShader* VertexShader )
{
	if( !HDRIsOutputTarget(ViewFamily.RenderTarget) || GRHIShaderPlatform == SP_PCD3D_SM2
		|| !GetGlobalShaderMap()->HasShader( &FPostFXHDRCopyPixelShader::StaticType ) )
	{
		return FALSE;
	}

	TShaderMapRef<FPostFXHDRCopyPixelShader> PixelShader(GetGlobalShaderMap());
	static FGlobalBoundShaderState BoundShaderState;
	SetGlobalBoundShaderState( BoundShaderState, GFilterVertexDeclaration.VertexDeclarationRHI, VertexShader, *PixelShader, sizeof(FFilterVertex));

	const FLOAT DisplayGamma = ViewFamily.RenderTarget->GetDisplayGamma();
	SetPixelShaderValue( PixelShader->GetPixelShader(), PixelShader->InverseGammaParameter, 1.0f / DisplayGamma );
	SetPixelShaderValue( PixelShader->GetPixelShader(), PixelShader->ColorScaleParameter, View->ColorScale );
	SetPixelShaderValue( PixelShader->GetPixelShader(), PixelShader->OverlayColorParameter, View->OverlayColor );
	// The peak and the roll-off to it; whether to roll off here.
	SetPixelShaderValue( PixelShader->GetPixelShader(), PixelShader->HDRValuesParameter, HDRGetShaderValues( DisplayGamma ) );
	SetPixelShaderValue( PixelShader->GetPixelShader(), PixelShader->CopyValuesParameter, FVector4( View->bPostFXToneMapped ? 0.0f : 1.0f, 0.0f, 0.0f, 0.0f ) );

	// The rest as retail's copy from the floating point scene colour does it.
	if( GSystemSettings.NeedsUpscale() )
	{
		INT UnscaledViewX = 0;
		INT UnscaledViewY = 0;
		UINT UnscaledViewSizeX = 0;
		UINT UnscaledViewSizeY = 0;
		GSystemSettings.UnScaleScreenCoords(
			UnscaledViewX, UnscaledViewY,
			UnscaledViewSizeX, UnscaledViewSizeY,
			View->X, View->Y,
			View->SizeX, View->SizeY);

		RHISetViewport( 0, 0, 0.0f, ViewFamily.RenderTarget->GetSizeX(), ViewFamily.RenderTarget->GetSizeY(), 1.0f );

		FSamplerStateRHIParamRef SceneTextureSamplerState = TStaticSamplerState<>::GetRHI();
		if( GSupportsFPFiltering || !CanBlendWithFPRenderTarget(GRHIShaderPlatform) )
		{
			SceneTextureSamplerState = TStaticSamplerState<SF_Linear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI();
		}
		SetTextureParameter( PixelShader->GetPixelShader(), PixelShader->SceneTextureParameter, SceneTextureSamplerState, GSceneRenderTargets.GetSceneColorTexture() );

		DrawDenormalizedQuad(
			UnscaledViewX,UnscaledViewY,
			UnscaledViewSizeX,UnscaledViewSizeY,
			View->RenderTargetX,View->RenderTargetY,
			View->RenderTargetSizeX,View->RenderTargetSizeY,
			ViewFamily.RenderTarget->GetSizeX(),ViewFamily.RenderTarget->GetSizeY(),
			GSceneRenderTargets.GetBufferSizeX(),GSceneRenderTargets.GetBufferSizeY()
			);
	}
	else
	{
		SetTextureParameter( PixelShader->GetPixelShader(), PixelShader->SceneTextureParameter, TStaticSamplerState<>::GetRHI(), GSceneRenderTargets.GetSceneColorTexture() );

		DrawDenormalizedQuad(
			View->X,View->Y,
			View->SizeX,View->SizeY,
			View->RenderTargetX,View->RenderTargetY,
			View->RenderTargetSizeX,View->RenderTargetSizeY,
			ViewFamily.RenderTarget->GetSizeX(),ViewFamily.RenderTarget->GetSizeY(),
			GSceneRenderTargets.GetBufferSizeX(),GSceneRenderTargets.GetBufferSizeY()
			);
	}
	return TRUE;
}

#endif // UT3_WITH_HDR
