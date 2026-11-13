/*=============================================================================
	D3D9VertexBuffer.cpp: D3D viewport RHI implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "D3D9DrvPrivate.h"

//
// Globals.
//

FD3D9Viewport::FD3D9Viewport(FD3D9DynamicRHI* InD3DRHI,void* InWindowHandle,UINT InSizeX,UINT InSizeY,UBOOL bInIsFullscreen):
	D3DRHI(InD3DRHI),
	WindowHandle(InWindowHandle),
	SizeX(InSizeX),
	SizeY(InSizeY),
	bIsFullscreen(bInIsFullscreen)
{
	D3DRHI->Viewports.AddItem(this);
	D3DRHI->UpdateD3DDeviceFromViewports();
}

FD3D9Viewport::~FD3D9Viewport()
{
	D3DRHI->Viewports.RemoveItem(this);
	D3DRHI->UpdateD3DDeviceFromViewports();
}

void FD3D9Viewport::Resize(UINT InSizeX,UINT InSizeY,UBOOL bInIsFullscreen)
{
	SizeX = InSizeX;
	SizeY = InSizeY;
	bIsFullscreen = bInIsFullscreen;
	D3DRHI->UpdateD3DDeviceFromViewports();
}

/*=============================================================================
 *	The following RHI functions must be called from the main thread.
 *=============================================================================*/
FViewportRHIRef FD3D9DynamicRHI::CreateViewport(void* WindowHandle,UINT SizeX,UINT SizeY,UBOOL bIsFullscreen)
{
	check( IsInGameThread() );
	// A client that is not the Windows client (SDL 2) hands out its own kind of window: Direct3D takes the HWND
	// behind it, and switches display modes itself.
	if( GGetNativeWindowHandle )
	{
		WindowHandle = GGetNativeWindowHandle(WindowHandle);
		GRendererOwnsFullscreen = TRUE;
	}
	return new FD3D9Viewport(this,WindowHandle,SizeX,SizeY,bIsFullscreen);
}

void FD3D9DynamicRHI::ResizeViewport(FViewportRHIParamRef ViewportRHI,UINT SizeX,UINT SizeY,UBOOL bIsFullscreen)
{
	DYNAMIC_CAST_D3DRESOURCE(Viewport,Viewport);

	check( IsInGameThread() );
	Viewport->Resize(SizeX,SizeY,bIsFullscreen);
}

void FD3D9DynamicRHI::Tick( FLOAT DeltaTime )
{
	check( IsInGameThread() );

	// Check to see if the device has been lost.
	if ( bDeviceLost )
	{
		UpdateD3DDeviceFromViewports();
	}
}

/*=============================================================================
 *	Viewport functions.
 *=============================================================================*/

void FD3D9DynamicRHI::BeginDrawingViewport(FViewportRHIParamRef ViewportRHI)
{
	DYNAMIC_CAST_D3DRESOURCE(Viewport,Viewport);

	SCOPE_CYCLE_COUNTER(STAT_D3D9PresentTime);

	check(!DrawingViewport);
	DrawingViewport = Viewport;

	// Tell D3D we're going to start rendering.
	Direct3DDevice->BeginScene();

	// update any resources that needed a deferred update
	FDeferredUpdateResource::UpdateResources();

	// Set the configured D3D render state.
	for(INT SamplerIndex = 0;SamplerIndex < 16;SamplerIndex++)
	{
		Direct3DDevice->SetSamplerState(SamplerIndex,D3DSAMP_MAXANISOTROPY,Clamp(GSystemSettings.MaxAnisotropy,1,16));
	}

	// Set the render target and viewport.
	SetRenderTarget(BackBuffer, FSurfaceRHIRef());

	// Allow the user to force minimum driver shader optimizations on legacy NVIDIA hardware to reduce hitching.
	if (GGPUAdapterID.VendorId == GGPUVendorNVIDIA)
	{
		UBOOL bUseMinimalNVIDIADriverShaderOptimization = FALSE;
		GConfig->GetBool(TEXT("Engine.ISVHacks"), TEXT("UseMinimalNVIDIADriverShaderOptimization"), bUseMinimalNVIDIADriverShaderOptimization, GEngineIni);
		if(bUseMinimalNVIDIADriverShaderOptimization)
		{
			Direct3DDevice->SetRenderState(D3DRS_ADAPTIVETESS_Y,MAKEFOURCC('C','O','P','M'));
		}
	}
}

void FD3D9DynamicRHI::EndDrawingViewport(FViewportRHIParamRef ViewportRHI,UBOOL bPresent,UBOOL bLockToVsync)
{
	DYNAMIC_CAST_D3DRESOURCE(Viewport,Viewport);

	SCOPE_CYCLE_COUNTER(STAT_D3D9PresentTime);

	check(DrawingViewport.GetReference() == Viewport);
	DrawingViewport = NULL;

	// Clear references the device might have to resources.
	Direct3DDevice->SetRenderTarget(0,*BackBuffer);
	Direct3DDevice->SetDepthStencilSurface(NULL);

	for(UINT TextureIndex = 0;TextureIndex < 16;TextureIndex++)
	{
		Direct3DDevice->SetTexture(TextureIndex,NULL);
	}

	Direct3DDevice->SetVertexShader(NULL);

	for(UINT StreamIndex = 0;StreamIndex < 16;StreamIndex++)
	{
		Direct3DDevice->SetStreamSource(StreamIndex,NULL,0,0);
	}

	Direct3DDevice->SetIndices(NULL);
	Direct3DDevice->SetPixelShader(NULL);

	#if WITH_PANORAMA
		extern void appPanoramaRenderHookRender(void);
		// Allow G4WLive to render the Live Guide as needed (or toasts)
		appPanoramaRenderHookRender();
	#endif

	// Tell D3D we're done rendering.
	Direct3DDevice->EndScene();

	if(bPresent)
	{
		// Present the back buffer to the viewport window.
		HRESULT Result;
		if(Viewport->IsFullscreen())
		{
			Result = Direct3DDevice->Present(NULL,NULL,NULL,NULL);
		}
		else
		{
			RECT SourceRect;
			SourceRect.left		= SourceRect.top = 0;
			SourceRect.right	= Viewport->GetSizeX();
			SourceRect.bottom	= Viewport->GetSizeY();
			Result				= Direct3DDevice->Present(&SourceRect,NULL,(HWND)Viewport->GetWindowHandle(),NULL);
		}

		// Detect a lost device.
		if(Result == D3DERR_DEVICELOST)
		{
			// This variable is checked periodically by the main thread.
			bDeviceLost = TRUE;
		}
		else
		{
			VERIFYD3DRESULT(Result);
		}
	}

	// Wait for the GPU to finish rendering the previous frame before finishing this frame.
	FrameSyncEvent.WaitForCompletion();
	FrameSyncEvent.IssueEvent();

	// If the input latency timer has been triggered, block until the GPU is completely
	// finished displaying this frame and calculate the delta time.
	if ( GInputLatencyTimer.RenderThreadTrigger )
	{
		FrameSyncEvent.WaitForCompletion();
		DWORD EndTime = appCycles();
		GInputLatencyTimer.DeltaTime = EndTime - GInputLatencyTimer.StartTime;
		GInputLatencyTimer.RenderThreadTrigger = FALSE;
	}
}

FSurfaceRHIRef FD3D9DynamicRHI::GetViewportBackBuffer(FViewportRHIParamRef Viewport)
{
	return BackBuffer.GetReference();
}
