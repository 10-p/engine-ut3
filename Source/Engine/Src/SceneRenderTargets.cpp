/*=============================================================================
	SceneRenderTargets.cpp: Scene render target implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"

/*-----------------------------------------------------------------------------
FSceneRenderTargets
-----------------------------------------------------------------------------*/

/** The global render targets used for scene rendering. */
TGlobalResource<FSceneRenderTargets> GSceneRenderTargets;

void FSceneRenderTargets::Allocate(UINT MinSizeX,UINT MinSizeY)
{
#if CONSOLE
	// force to always use the global screen sizes iot avoid reallocating the scene buffers
	MinSizeX = GScreenWidth;
	MinSizeY = GScreenHeight;
#endif

	if(BufferSizeX < MinSizeX || BufferSizeY < MinSizeY)
	{
		// Reinitialize the render targets for the given size.
		SetBufferSize( Max(BufferSizeX,MinSizeX), Max(BufferSizeY,MinSizeY) );

		UpdateRHI();
	}
}

void FSceneRenderTargets::BeginRenderingFilter()
{
	// Set the filter color surface as the render target
	RHISetRenderTarget( GetFilterColorSurface(), FSurfaceRHIRef());
	RHISetViewport(0,0,0.0f,GSceneRenderTargets.GetFilterBufferSizeX(),GSceneRenderTargets.GetFilterBufferSizeY(),1.0f);
}

void FSceneRenderTargets::FinishRenderingFilter()
{
	// Resolve the filter color surface 
	RHICopyToResolveTarget(GetFilterColorSurface(), FALSE, FResolveParams());
}

/**
* Sets the scene color target and restores its contents if necessary
* @param bRestoreContents - if TRUE then copies contents of SceneColorTexture to the SceneColorSurface
*/
void FSceneRenderTargets::BeginRenderingSceneColor(UBOOL bRestoreContents)
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingSceneColor"));

	if(bRestoreContents)
	{
		// Initialize the scene color surface to its previously resolved contents.
		RHICopyFromResolveTarget(GetSceneColorSurface());
	}

	// Set the scene color surface as the render target, and the scene depth surface as the depth-stencil target.
	RHISetRenderTarget( GetSceneColorSurface(), GetSceneDepthSurface());
}

/**
* Called when finished rendering to the scene color surface
* @param bKeepChanges - if TRUE then the SceneColorSurface is resolved to the SceneColorTexture
*/
void FSceneRenderTargets::FinishRenderingSceneColor(UBOOL bKeepChanges, const FResolveParams& ResolveParams)
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingSceneColor"));

	if(bKeepChanges)
	{
		// Resolve the scene color surface to the scene color texture.
		RHICopyToResolveTarget(GetSceneColorSurface(), TRUE, ResolveParams);
	}
}

/**
* Sets the LDR version of the scene color target.
*/
void FSceneRenderTargets::BeginRenderingSceneColorLDR()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingSceneColorLDR"));

	// Set the light attenuation surface as the render target, and the scene depth buffer as the depth-stencil surface.
	RHISetRenderTarget(GetSceneColorLDRSurface(),GetSceneDepthSurface());
}

/**
* Called when finished rendering to the LDR version of the scene color surface.
* @param bKeepChanges - if TRUE then the SceneColorSurface is resolved to the LDR SceneColorTexture
* @param ResolveParams - optional resolve params
*/
void FSceneRenderTargets::FinishRenderingSceneColorLDR(UBOOL bKeepChanges,const FResolveParams& ResolveParams)
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingSceneColorLDR"));

	if(bKeepChanges)
	{
		// Resolve the scene color surface to the scene color texture.
		RHICopyToResolveTarget(GetSceneColorLDRSurface(), TRUE, ResolveParams);
	}
}


/**
* Saves a previously rendered scene color target
*/
void FSceneRenderTargets::ResolveSceneColor(const FResolveParams& ResolveParams)
{
    SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("ResolveSceneColor"));
	RHICopyToResolveTarget(GetSceneColorSurface(), TRUE, ResolveParams);
}

/**
* Sets the raw version of the scene color target.
*/
void FSceneRenderTargets::BeginRenderingSceneColorRaw()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingSceneColorRaw"));

	// Use the raw version of the scene color as the render target, and use the standard scene depth buffer as the depth-stencil surface.
	RHISetRenderTarget( GetSceneColorRawSurface(), GetSceneDepthSurface());
}

/**
 * Saves a previously rendered scene color surface in the raw bit format.
 */
void FSceneRenderTargets::SaveSceneColorRaw()
{
	RHICopyToResolveTarget(GetSceneColorRawSurface(), TRUE, FResolveParams());
}

/**
 * Restores a previously saved raw-scene color surface.
 */
void FSceneRenderTargets::RestoreSceneColorRaw()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("RestoreSceneColorRaw"));

	// Initialize the scene color surface to its previously resolved contents.
	RHICopyFromResolveTargetFast(GetSceneColorRawSurface());

	// Set the scene color surface as the render target, and the scene depth surface as the depth-stencil target.
	RHISetRenderTarget( GetSceneColorSurface(), GetSceneDepthSurface());
}

/**
 * Sets the HDR scene color scratch pad render target, which is used during the base pass for SM2.
 */
void FSceneRenderTargets::BeginRenderingSceneColorScratch()
{
	RHISetRenderTarget( GetSceneColorScratchSurface(), GetSceneDepthSurface() );
}

void FSceneRenderTargets::BeginRenderingPrePass()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingPrePass"));

	// Set the scene depth surface and a DUMMY buffer as color buffer
	// (as long as it's the same dimension as the depth buffer),
	RHISetRenderTarget( GetLightAttenuationSurface(), GetSceneDepthSurface());

	// Disable color writes since we only want z depths
	RHISetColorWriteEnable( FALSE);
}

void FSceneRenderTargets::FinishRenderingPrePass()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingPrePass"));

	// Re-enable color writes
	RHISetColorWriteEnable( TRUE);
}

void FSceneRenderTargets::BeginRenderingShadowVolumes()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingShadowVolumes"));

	// Make sure we are writing to the same depth stencil buffer as
	// BeginRenderingSceneColor and BeginRenderingLightAttenuation.
	//
	// Note that we're not actually writing anything to the color
	// buffer here. It could be anything with the same dimension.
	RHISetRenderTarget(GetLightAttenuationSurface(),GetSceneDepthSurface());
	RHISetColorWriteEnable(FALSE);
}

void FSceneRenderTargets::FinishRenderingShadowVolumes()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingShadowVolumes"));
	RHISetColorWriteEnable(TRUE);
}

void FSceneRenderTargets::BeginRenderingShadowDepth()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingShadowDepth"));

	if(GSupportsHardwarePCF || GSupportsFetch4)
	{
		// set the shadow z surface as the depth buffer
		// have to bind a color target that is the same size as the depth texture on platforms that support Hardware PCF and Fetch4
		RHISetRenderTarget(GetShadowDepthColorSurface(), GetShadowDepthZSurface());   
		// disable color writes since we only want z depths
		RHISetColorWriteEnable(FALSE);
	}
	else if( GSupportsDepthTextures)
	{
		// set the shadow z surface as the depth buffer
		RHISetRenderTarget(FSurfaceRHIRef(), GetShadowDepthZSurface());   
		// disable color writes since we only want z depths
		RHISetColorWriteEnable(FALSE);
	}
	else
	{
		// Set the shadow color surface as the render target, and the shadow z surface as the depth buffer
		RHISetRenderTarget(GetShadowDepthColorSurface(), GetShadowDepthZSurface());
	}
}

/**
* Called when finished rendering to the subject shadow depths so the surface can be copied to texture
* @param ResolveParams - optional resolve params
*/
void FSceneRenderTargets::FinishRenderingShadowDepth(const FResolveParams& ResolveParams)
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingShadowDepth"));

	if( GSupportsDepthTextures || GSupportsHardwarePCF || GSupportsFetch4)
	{
		// Resolve the shadow depth z surface.
		RHICopyToResolveTarget(GetShadowDepthZSurface(), FALSE, ResolveParams);
		// restore color writes
		RHISetColorWriteEnable(TRUE);
	}
	else
	{
		// Resolve the shadow depth color surface.
		RHICopyToResolveTarget(GetShadowDepthColorSurface(), FALSE, ResolveParams);
	}
}

#if SUPPORTS_VSM
void FSceneRenderTargets::BeginRenderingShadowVariance()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingShadowVariance"));
	// Set the shadow variance surface
	RHISetRenderTarget(GetShadowVarianceSurface(), FSurfaceRHIRef());
}

void FSceneRenderTargets::FinishRenderingShadowVariance(const FResolveParams& ResolveParams)
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingShadowVariance"));
	// Resolve the shadow variance surface.
	RHICopyToResolveTarget(GetShadowVarianceSurface(), FALSE,ResolveParams);
}

UINT FSceneRenderTargets::GetShadowVarianceTextureResolution() const
{
	return Clamp(GSystemSettings.RenderThreadSettings.MaxShadowResolution,1,GMaxShadowDepthBufferSize);
}
#endif //#if SUPPORTS_VSM

void FSceneRenderTargets::BeginRenderingLightAttenuation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingLightAttenuation"));

	// Set the light attenuation surface as the render target, and the scene depth buffer as the depth-stencil surface.
	RHISetRenderTarget(GetLightAttenuationSurface(),GetSceneDepthSurface());
}

void FSceneRenderTargets::FinishRenderingLightAttenuation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingLightAttenuation"));

	// Resolve the light attenuation surface.
	RHICopyToResolveTarget(GetLightAttenuationSurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::BeginRenderingAmbientOcclusion()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingAmbientOcclusion"));
	RHISetRenderTarget(GetAmbientOcclusionSurface(),FSurfaceRHIRef());
}

void FSceneRenderTargets::FinishRenderingAmbientOcclusion()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingAmbientOcclusion"));
	RHICopyToResolveTarget(GetAmbientOcclusionSurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::BeginRenderingAOHistory()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingAOHistory"));
	RHISetRenderTarget(GetAOHistorySurface(),FSurfaceRHIRef());
}

void FSceneRenderTargets::FinishRenderingAOHistory()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingAOHistory"));
	RHICopyToResolveTarget(GetAOHistorySurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::BeginRenderingDistortionAccumulation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingDistortionAccumulation"));

	// use RGBA8 light target for accumulating distortion offsets	
	// R = positive X offset
	// G = positive Y offset
	// B = negative X offset
	// A = negative Y offset

	RHISetRenderTarget(GetLightAttenuationSurface(),GetSceneDepthSurface());
}

void FSceneRenderTargets::FinishRenderingDistortionAccumulation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingDistortionAccumulation"));

	RHICopyToResolveTarget(GetLightAttenuationSurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::BeginRenderingDistortionDepth()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingDistortionDepth"));
}

void FSceneRenderTargets::FinishRenderingDistortionDepth()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingDistortionDepth"));
}

/** Starts rendering to the velocity buffer. */
void FSceneRenderTargets::BeginRenderingVelocities()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingVelocities"));

	// Set the motion blur velocity buffer as the render target, and the scene depth surface as the depth-stencil target.
	RHISetRenderTarget( GetVelocitySurface(), GetSceneDepthSurface());
}

/** Stops rendering to the velocity buffer. */
void FSceneRenderTargets::FinishRenderingVelocities()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingVelocities"));

	// Resolve the velocity buffer to a texture, so it can be read later.
	RHICopyToResolveTarget(GetVelocitySurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::BeginRenderingFogFrontfacesIntegralAccumulation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingFogFrontfacesIntegralAccumulation"));
	RHISetRenderTarget(GetFogFrontfacesIntegralAccumulationSurface(),FSurfaceRHIRef());
}

void FSceneRenderTargets::FinishRenderingFogFrontfacesIntegralAccumulation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingFogFrontfacesIntegralAccumulation"));

	RHICopyToResolveTarget(GetFogFrontfacesIntegralAccumulationSurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::BeginRenderingFogBackfacesIntegralAccumulation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("BeginRenderingFogBackfacesIntegralAccumulation"));
	RHISetRenderTarget(GetFogBackfacesIntegralAccumulationSurface(),FSurfaceRHIRef());
}

void FSceneRenderTargets::FinishRenderingFogBackfacesIntegralAccumulation()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("FinishRenderingFogBackfacesIntegralAccumulation"));

	RHICopyToResolveTarget(GetFogBackfacesIntegralAccumulationSurface(), FALSE, FResolveParams());
}

void FSceneRenderTargets::ResolveSceneDepthTexture()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("ResolveSceneDepthTexture"));

	if(GSupportsDepthTextures)
	{
		// Resolve the scene depth surface.
		RHICopyToResolveTarget(GetSceneDepthSurface(), TRUE, FResolveParams());
	}
}

void FSceneRenderTargets::BeginRenderingHitProxies()
{
	RHISetRenderTarget(GetHitProxySurface(),GetSceneDepthSurface());
}

void FSceneRenderTargets::FinishRenderingHitProxies()
{
	RHICopyToResolveTarget(GetHitProxySurface(), FALSE, FResolveParams());
}

UINT Aling(UINT Size, UINT Alignment)
{
	return (Size + Alignment - 1) & ~(Alignment - 1);
}

void FSceneRenderTargets::SetBufferSize( const UINT InBufferSizeX, const UINT InBufferSizeY )
{
	BufferSizeX = InBufferSizeX;
	BufferSizeY = InBufferSizeY;
	FilterDownsampleFactor = 4;
	FilterBufferSizeX = BufferSizeX / FilterDownsampleFactor + 2;
	FilterBufferSizeY = BufferSizeY / FilterDownsampleFactor + 2;

	FogAccumulationDownsampleFactor = 2;
	FogAccumulationBufferSizeX = BufferSizeX / FogAccumulationDownsampleFactor;
	FogAccumulationBufferSizeY = BufferSizeY / FogAccumulationDownsampleFactor;

	AmbientOcclusionDownsampleFactor = 2;
	AmbientOcclusionBufferSizeX = BufferSizeX / AmbientOcclusionDownsampleFactor;
	AmbientOcclusionBufferSizeY = BufferSizeY / AmbientOcclusionDownsampleFactor;
}

void FSceneRenderTargets::InitDynamicRHI()
{
	if(BufferSizeX > 0 && BufferSizeY > 0)
	{
		// Don't use MSAA in the editor, for performance and to avoid dealing with MSAA hit proxy rendering.
		const DWORD MultiSampleFlag = TargetSurfCreate_Multisample; 

		// Create the filter targetable texture and surface.
		RenderTargets[FilterColor].Texture = RHICreateTexture2D(FilterBufferSizeX,FilterBufferSizeY,PF_A16B16G16R16,1,TexCreate_ResolveTargetable,NULL);
		RenderTargets[FilterColor].Surface = RHICreateTargetableSurface(
			FilterBufferSizeX,FilterBufferSizeY,PF_A16B16G16R16,RenderTargets[FilterColor].Texture,TargetSurfCreate_Dedicated|MultiSampleFlag,TEXT("FilterColor"));

		SceneColorBufferFormat = PF_FloatRGB;
		if(GSupportsDepthTextures)
		{
			// Create a texture to store the resolved scene depth, and a render-targetable surface to hold the unresolved scene depth.
			RenderTargets[SceneDepthZ].Texture = RHICreateTexture2D(BufferSizeX,BufferSizeY,PF_DepthStencil,1,TexCreate_ResolveTargetable|TexCreate_DepthStencil,NULL);
			RenderTargets[SceneDepthZ].Surface = RHICreateTargetableSurface(
				BufferSizeX,BufferSizeY,PF_DepthStencil,RenderTargets[SceneDepthZ].Texture,MultiSampleFlag,TEXT("DefaultDepth"));
		}
		else
		{
			// Create a surface to store the unresolved scene depth.
			RenderTargets[SceneDepthZ].Surface = RHICreateTargetableSurface(
				BufferSizeX,BufferSizeY,PF_DepthStencil,FTexture2DRHIRef(),TargetSurfCreate_Dedicated|MultiSampleFlag,TEXT("DefaultDepth"));
			// Allocate an alpha channel in the scene color texture to store the resolved scene depth.
			SceneColorBufferFormat = PF_FloatRGBA; 
		}

		if (!CanBlendWithFPRenderTarget(GRHIShaderPlatform))
		{
			// In SM2, create a scratch pad floating point render target, 
			// which will be used to render scene color and depth during the same pass (the World DPG's Base Pass) without requiring MRT support.
			// @todo: use MRT where supported to render scene color and depth without needing the scratch render target.
			RenderTargets[SceneColorScratch].Texture = RHICreateTexture2D(BufferSizeX,BufferSizeY,PF_FloatRGBA,1,TexCreate_ResolveTargetable,NULL);
			RenderTargets[SceneColorScratch].Surface = RHICreateTargetableSurface(
				BufferSizeX,BufferSizeY,PF_FloatRGBA,RenderTargets[SceneColorScratch].Texture,MultiSampleFlag,TEXT("SceneColorScratch"));

			// Use LDR scene color in SM2.  The alpha channel will be used to store a luminance scale for post process effects.
			SceneColorBufferFormat = PF_A8R8G8B8;
		}

#if XBOX && !USE_NULL_RHI
		// Create a texture to store the resolved scene colors, and a dedicated render-targetable surface to hold the unresolved scene colors.
		extern SIZE_T XeCalculateTextureBytes(DWORD SizeX,DWORD SizeY,DWORD SizeZ,BYTE Format);
		const SIZE_T ExpandedSceneColorSize = XeCalculateTextureBytes(BufferSizeX,BufferSizeY,1,SceneColorBufferFormat);
		const SIZE_T RawSceneColorSize = XeCalculateTextureBytes(BufferSizeX,BufferSizeY,1,PF_A2B10G10R10);
		const SIZE_T SharedSceneColorSize = Max(ExpandedSceneColorSize,RawSceneColorSize);
		FSharedMemoryResourceRHIRef MemoryBuffer = RHICreateSharedMemory(SharedSceneColorSize);

		RenderTargets[SceneColor].Texture = RHICreateSharedTexture2D(BufferSizeX,BufferSizeY,SceneColorBufferFormat,1,MemoryBuffer,TexCreate_ResolveTargetable);
		RenderTargets[SceneColor].Surface = RHICreateTargetableSurface(
			BufferSizeX,BufferSizeY,SceneColorBufferFormat,RenderTargets[SceneColor].Texture,TargetSurfCreate_Dedicated|MultiSampleFlag,TEXT("DefaultColor"));

		// Create a version of the scene color textures that represent the raw bits (i.e. that can do the resolves without any format conversion)
		RenderTargets[SceneColorRaw].Texture = RHICreateSharedTexture2D(BufferSizeX,BufferSizeY,PF_A2B10G10R10,1,MemoryBuffer,TexCreate_ResolveTargetable);
		RenderTargets[SceneColorRaw].Surface = RHICreateTargetableSurface(
			BufferSizeX,BufferSizeY,PF_A2B10G10R10,RenderTargets[SceneColorRaw].Texture,TargetSurfCreate_Dedicated|MultiSampleFlag,TEXT("DefaultColorRaw"));
#else
		// Create a texture to store the resolved scene colors, and a dedicated render-targetable surface to hold the unresolved scene colors.
		RenderTargets[SceneColor].Texture = RHICreateTexture2D(BufferSizeX,BufferSizeY,SceneColorBufferFormat,1,TexCreate_ResolveTargetable,NULL);
		RenderTargets[SceneColor].Surface = RHICreateTargetableSurface(
			BufferSizeX,BufferSizeY,SceneColorBufferFormat,RenderTargets[SceneColor].Texture,TargetSurfCreate_Dedicated|MultiSampleFlag,TEXT("DefaultColor"));
		RenderTargets[SceneColorRaw].Texture = RenderTargets[SceneColor].Texture;
		RenderTargets[SceneColorRaw].Surface = RenderTargets[SceneColor].Surface;
#endif

#if SUPPORTS_VSM
		// We need a 2-channel format to support VSM, and a dedicated surface to work with the filtering
		EPixelFormat ShadowVarianceFmt=PF_G16R16F_FILTER;
		RenderTargets[ShadowVariance].Texture = RHICreateTexture2D(GetShadowVarianceTextureResolution(),GetShadowVarianceTextureResolution(), ShadowVarianceFmt,1,TexCreate_ResolveTargetable,NULL);
		RenderTargets[ShadowVariance].Surface = RHICreateTargetableSurface(
			GetShadowVarianceTextureResolution(),
			GetShadowVarianceTextureResolution(), 
			ShadowVarianceFmt,RenderTargets[ShadowVariance].Texture,
			TargetSurfCreate_Dedicated,TEXT("ShadowVariance")
			);
#endif //#if SUPPORTS_VSM

		// Create a texture to store the resolved light attenuation values, and a render-targetable surface to hold the unresolved light attenuation values.
		RenderTargets[LightAttenuation].Texture = RHICreateTexture2D(BufferSizeX,BufferSizeY,PF_A8R8G8B8,1,TexCreate_ResolveTargetable,NULL);
		RenderTargets[LightAttenuation].Surface = RHICreateTargetableSurface(
			BufferSizeX,BufferSizeY,PF_A8R8G8B8,RenderTargets[LightAttenuation].Texture,MultiSampleFlag,TEXT("LightAttenuation"));

		// Allocate render targets needed for ambient occlusion calculations if allowed
		if ( GSystemSettings.RenderThreadSettings.bAllowAmbientOcclusion )
		{
			const EPixelFormat AmbientOcclusionFormat = PF_G16R16F;
			// @todo: use fixed point on ATI cards for filtering support
			const EPixelFormat AOHistoryFormat = PF_G16R16F_FILTER;

			// Create a dedicated render target for ambient occlusion, since it will be filtered in several passes.
			RenderTargets[AmbientOcclusion].Texture = RHICreateTexture2D(AmbientOcclusionBufferSizeX,AmbientOcclusionBufferSizeY,AmbientOcclusionFormat,1,TexCreate_ResolveTargetable,NULL);
			RenderTargets[AmbientOcclusion].Surface = RHICreateTargetableSurface(
				AmbientOcclusionBufferSizeX,AmbientOcclusionBufferSizeY,AmbientOcclusionFormat,RenderTargets[AmbientOcclusion].Texture,TargetSurfCreate_Dedicated,TEXT("AmbientOcclusion"));

			// Create a dedicated render target for ambient occlusion history, since we will be reading from the history and writing to it in the same draw call.
			RenderTargets[AOHistory].Texture = RHICreateTexture2D(AmbientOcclusionBufferSizeX,AmbientOcclusionBufferSizeY,AOHistoryFormat,1,TexCreate_ResolveTargetable,NULL);
			RenderTargets[AOHistory].Surface = RHICreateTargetableSurface(
				AmbientOcclusionBufferSizeX,AmbientOcclusionBufferSizeY,AOHistoryFormat,RenderTargets[AOHistory].Texture,TargetSurfCreate_Dedicated,TEXT("AOHistory"));

			bAOHistoryNeedsCleared = TRUE;
		}

		// Reuse the light attenuation texture/surface for hit proxies.
		RenderTargets[HitProxy] = RenderTargets[LightAttenuation];

		// Is motion blur allowed?
		if ( GSystemSettings.RenderThreadSettings.bAllowMotionBlur )
		{
			// Create a texture to store the resolved velocity 2d-vectors, and a render-targetable surface to hold them.
			RenderTargets[VelocityBuffer].Texture = RHICreateTexture2D(BufferSizeX,BufferSizeY,PF_G16R16,1,TexCreate_ResolveTargetable,NULL);
			RenderTargets[VelocityBuffer].Surface = RHICreateTargetableSurface(
				BufferSizeX,BufferSizeY,PF_G16R16,RenderTargets[VelocityBuffer].Texture,MultiSampleFlag,TEXT("VelocityBuffer"));
		}

		// Are dynamic shadows allowed?
		if ( GSystemSettings.RenderThreadSettings.bAllowDynamicShadows )
		{
			#if !PS3
				if ( !GSupportsDepthTextures && !IsValidRef(RenderTargets[ShadowDepthColor].Surface) )
				{
					//create the shadow depth color surface
					//platforms with GSupportsDepthTextures don't need a depth color target
					//platforms with GSupportsHardwarePCF still need a color target due to API restrictions (except PS3)
					RenderTargets[ShadowDepthColor].Texture = RHICreateTexture2D(GetShadowDepthTextureResolution(),GetShadowDepthTextureResolution(),PF_R32F,1,TexCreate_ResolveTargetable,NULL);
					RenderTargets[ShadowDepthColor].Surface = RHICreateTargetableSurface(
						GetShadowDepthTextureResolution(),GetShadowDepthTextureResolution(),PF_R32F,RenderTargets[ShadowDepthColor].Texture,0,TEXT("ShadowDepthRT"));
				}
			#endif

			//create the shadow depth texture and/or surface
			if (GSupportsHardwarePCF)
			{
				// Create a depth texture, used to sample PCF values
				RenderTargets[ShadowDepthZ].Texture = RHICreateTexture2D(
					GetShadowDepthTextureResolution(),GetShadowDepthTextureResolution(),PF_FilteredShadowDepth,1,TexCreate_DepthStencil,NULL);
    
				// Don't create a dedicated surface
				RenderTargets[ShadowDepthZ].Surface = RHICreateTargetableSurface(
					GetShadowDepthTextureResolution(),
					GetShadowDepthTextureResolution(),
					PF_FilteredShadowDepth,
					RenderTargets[ShadowDepthZ].Texture,
					0,
					TEXT("ShadowDepthZ")
					);
			}
			else if (GSupportsFetch4)
			{
				// Create a D24 depth stencil texture for use with Fetch4 shadows
				RenderTargets[ShadowDepthZ].Texture = RHICreateTexture2D(
					GetShadowDepthTextureResolution(),GetShadowDepthTextureResolution(),PF_D24,1,TexCreate_DepthStencil,NULL);
    
				// Don't create a dedicated surface
				RenderTargets[ShadowDepthZ].Surface = RHICreateTargetableSurface(
					GetShadowDepthTextureResolution(),
					GetShadowDepthTextureResolution(),
					PF_D24,
					RenderTargets[ShadowDepthZ].Texture,
					0,
					TEXT("ShadowDepthZ")
					);
			}
			else
			{
				if( GSupportsDepthTextures )
				{
					// Create a texture to store the resolved shadow depth
					RenderTargets[ShadowDepthZ].Texture = RHICreateTexture2D(
						GetShadowDepthTextureResolution(),GetShadowDepthTextureResolution(),PF_ShadowDepth,1,TexCreate_ResolveTargetable,NULL);
				}
    
				// Create a dedicated depth-stencil target surface for shadow depth rendering.
				RenderTargets[ShadowDepthZ].Surface = RHICreateTargetableSurface(
					GetShadowDepthTextureResolution(),
					GetShadowDepthTextureResolution(),
					PF_ShadowDepth,
					RenderTargets[ShadowDepthZ].Texture,
					TargetSurfCreate_Dedicated,
					TEXT("ShadowDepthZ")
					);
			}
		}
		
		// Are fog volumes allowed?
		if ( GSystemSettings.RenderThreadSettings.bAllowFogVolumes )
		{
			#if !XBOX
			if (CanBlendWithFPRenderTarget(GRHIShaderPlatform))
			{
				//FogFrontfacesIntegralAccumulation texture and surface not used
				//allocate the highest precision render target with blending and filtering
				//@todo dw - ATI x1x00 cards don't filter this format!
				RenderTargets[FogBackfacesIntegralAccumulation].Texture = RHICreateTexture2D(FogAccumulationBufferSizeX,FogAccumulationBufferSizeY,SceneColorBufferFormat,1,TexCreate_ResolveTargetable,NULL);
				RenderTargets[FogBackfacesIntegralAccumulation].Surface = RHICreateTargetableSurface(
					FogAccumulationBufferSizeX,FogAccumulationBufferSizeY,SceneColorBufferFormat,RenderTargets[FogBackfacesIntegralAccumulation].Texture,0,TEXT("FogBackfacesIntegralAccumulationRT"));
			}
			else
			#endif
		    {
			    //have to use a low precision format that supports blending and filtering since the only fp format Xenon can blend to (7e3) doesn't have enough precision
			    RenderTargets[FogFrontfacesIntegralAccumulation].Texture = RHICreateTexture2D(FogAccumulationBufferSizeX,FogAccumulationBufferSizeY,PF_A8R8G8B8,1,TexCreate_ResolveTargetable,NULL);
			    RenderTargets[FogFrontfacesIntegralAccumulation].Surface = RHICreateTargetableSurface(
				    FogAccumulationBufferSizeX,FogAccumulationBufferSizeY,PF_A8R8G8B8,RenderTargets[FogFrontfacesIntegralAccumulation].Texture,0,TEXT("FogFrontfacesIntegralAccumulationRT"));
    
			    RenderTargets[FogBackfacesIntegralAccumulation].Texture = RHICreateTexture2D(FogAccumulationBufferSizeX,FogAccumulationBufferSizeY,PF_A8R8G8B8,1,TexCreate_ResolveTargetable,NULL);
			    RenderTargets[FogBackfacesIntegralAccumulation].Surface = RHICreateTargetableSurface(
				    FogAccumulationBufferSizeX,FogAccumulationBufferSizeY,PF_A8R8G8B8,RenderTargets[FogBackfacesIntegralAccumulation].Texture,0,TEXT("FogBackfacesIntegralAccumulationRT"));
		    }
	    }
	}
}

void FSceneRenderTargets::ReleaseDynamicRHI()
{
	// make sure no scene render targets and textures are in use before releasing them
	RHISetRenderTarget(FSurfaceRHIRef(),FSurfaceRHIRef());

	for( INT RTIdx=0; RTIdx < MAX_SCENE_RENDERTARGETS; RTIdx++ )
	{
		RenderTargets[RTIdx].Texture.SafeRelease();
		RenderTargets[RTIdx].Surface.SafeRelease();
	}
}

UINT FSceneRenderTargets::GetShadowDepthTextureResolution() const
{
	return Clamp(GSystemSettings.RenderThreadSettings.MaxShadowResolution * 2,1,GMaxShadowDepthBufferSize);
}

/*-----------------------------------------------------------------------------
FSceneTextureShaderParameters
-----------------------------------------------------------------------------*/

//
void FSceneTextureShaderParameters::Bind(const FShaderParameterMap& ParameterMap)
{
	// only used if Material has an expression that requires SceneColorTexture
	SceneColorTextureParameter.Bind(ParameterMap,TEXT("SceneColorTexture"),TRUE);
	// only used if Material has an expression that requires SceneDepthTexture
	SceneDepthTextureParameter.Bind(ParameterMap,TEXT("SceneDepthTexture"),TRUE);
	// only used if Material has an expression that requires SceneDepthTexture
	SceneDepthCalcParameter.Bind(ParameterMap,TEXT("MinZ_MaxZRatio"),TRUE);
	// only used if Material has an expression that requires ScreenPosition biasing
	ScreenPositionScaleBiasParameter.Bind(ParameterMap,TEXT("ScreenPositionScaleBias"),TRUE);
}

//
void FSceneTextureShaderParameters::Set(const FSceneView* View,FShader* PixelShader, ESamplerFilter ColorFilter/*=SF_Nearest*/) const
{
	if (SceneColorTextureParameter.IsBound() == TRUE)
	{
		FSamplerStateRHIRef Filter;
		switch ( ColorFilter )
		{
			case SF_Linear:
				Filter = TStaticSamplerState<SF_Linear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI();
				break;
			case SF_AnisotropicLinear:
				Filter = TStaticSamplerState<SF_AnisotropicLinear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI();
				break;
			case SF_Nearest:
			default:
				Filter = TStaticSamplerState<SF_Nearest,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI();
				break;
		}

		SetTextureParameter(
			PixelShader->GetPixelShader(),
			SceneColorTextureParameter,
			Filter,
			View->bUseLDRSceneColor ? GSceneRenderTargets.GetSceneColorLDRTexture() : GSceneRenderTargets.GetSceneColorTexture()
			);
	}
	if (SceneDepthTextureParameter.IsBound())
	{
		if (GSupportsDepthTextures && IsValidRef(GSceneRenderTargets.GetSceneDepthTexture()))
		{
			// Bind the zbuffer as a texture if depth textures are supported
			SetTextureParameter(
				PixelShader->GetPixelShader(),
				SceneDepthTextureParameter,
				TStaticSamplerState<SF_Nearest,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI(),
				GSceneRenderTargets.GetSceneDepthTexture()
				);
		}
		else if (GRHIShaderPlatform == SP_PCD3D_SM2 && IsValidRef(GSceneRenderTargets.GetSceneColorScratchTexture()))
		{
			// Bind the scene color scratch surface in SM2, whose alpha contains scene depth from the base pass.
			SetTextureParameter(
				PixelShader->GetPixelShader(),
				SceneDepthTextureParameter,
				TStaticSamplerState<SF_Nearest,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI(),
				GSceneRenderTargets.GetSceneColorScratchTexture()
				);
		}
	}

	RHISetViewPixelParameters( View, PixelShader->GetPixelShader(), &SceneDepthCalcParameter, &ScreenPositionScaleBiasParameter );
}

//
FArchive& operator<<(FArchive& Ar,FSceneTextureShaderParameters& Parameters)
{
	Ar << Parameters.SceneColorTextureParameter;
	Ar << Parameters.SceneDepthTextureParameter;
	Ar << Parameters.SceneDepthCalcParameter;
	Ar << Parameters.ScreenPositionScaleBiasParameter;
	return Ar;
}

/*-----------------------------------------------------------------------------
FSceneRenderTargetProxy
-----------------------------------------------------------------------------*/

/**
* Constructor
*/
FSceneRenderTargetProxy::FSceneRenderTargetProxy()
:	SizeX(0)
,	SizeY(0)
{	
}

/**
* Set SizeX and SizeY of proxy and re-allocate scene targets as needed
*
* @param InSizeX - scene render target width requested
* @param InSizeY - scene render target height requested
*/
void FSceneRenderTargetProxy::SetSizes(UINT InSizeX,UINT InSizeY)
{
	SizeX = InSizeX;
	SizeY = InSizeY;

	if( IsInRenderingThread() )
	{
		GSceneRenderTargets.Allocate(SizeX,SizeY);
	}
	else
	{
		struct FRenderTargetSizeParams
		{
			UINT SizeX;
			UINT SizeY;
		};
		FRenderTargetSizeParams RenderTargetSizeParams = {SizeX,SizeY};
		ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
			RenderTargetAllocProxyCommand,
			FRenderTargetSizeParams,Parameters,RenderTargetSizeParams,
		{
			GSceneRenderTargets.Allocate(Parameters.SizeX, Parameters.SizeY);
		});
	}
}

/**
* @return RHI surface for setting the render target
*/
const FSurfaceRHIRef& FSceneRenderTargetProxy::GetRenderTargetSurface() const
{
	return GSceneRenderTargets.GetSceneColorSurface();
}

/**
* @return width of the scene render target this proxy will render to
*/
UINT FSceneRenderTargetProxy::GetSizeX() const
{
	return SizeX;
}

/**
* @return height of the scene render target this proxy will render to
*/
UINT FSceneRenderTargetProxy::GetSizeY() const
{
	return SizeY;
}

/**
* @return gamma this render target should be rendered with
*/
FLOAT FSceneRenderTargetProxy::GetDisplayGamma() const
{
	return 1.0f;
}

/**
* @return RHI surface for setting the render target
*/
const FSurfaceRHIRef& FSceneDepthTargetProxy::GetDepthTargetSurface() const
{
	return GSceneRenderTargets.GetSceneDepthSurface();
}

