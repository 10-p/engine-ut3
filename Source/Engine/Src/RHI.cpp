/*=============================================================================
	RHI.cpp: Render Hardware Interface implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"

//
// RHI globals.
//

UBOOL GIsRHIInitialized = FALSE;
INT GMaxTextureMipCount = MAX_TEXTURE_MIP_COUNT;
INT GMinTextureResidentMipCount = 7;
UBOOL GSupportsDepthTextures = FALSE;
UBOOL GRHITextureStreamingOnlyStreamsIn = FALSE;
UBOOL (*GRHIFramesAreWaiting)() = NULL;
UBOOL GRHIDrawingOnce = FALSE;
UBOOL GRHIDrawUnderPageMovie = FALSE;
UBOOL (*GRHIPageViewRect)(void* WindowHandle,INT& OutX,INT& OutY,INT& OutSizeX,INT& OutSizeY) = NULL;
INT (*GRHIPageViewStack)(void* WindowHandle) = NULL;
UBOOL GSupportsHardwarePCF = FALSE;
const TCHAR* GRHIShaderTypeBeingCreated = NULL;
UBOOL GRHINoLightPasses = FALSE;
UBOOL GRHIOcclusionQueriesCountPixels = TRUE;
UBOOL GSupportsFetch4 = FALSE;
UBOOL GSupportsFPFiltering = TRUE;
UBOOL GSupportsQuads = FALSE;
UBOOL GUsesInvertedZ = FALSE;
FLOAT GPixelCenterOffset = 0.5f;
INT GMaxShadowDepthBufferSize = 2048;
INT GCurrentColorExpBias = 0;
UBOOL GUseTilingCode = FALSE;
INT GDrawUPVertexCheckCount = MAXINT;
INT GDrawUPIndexCheckCount = MAXINT;
UBOOL GSupportsVertexInstancing = FALSE;
UBOOL GVertexElementsCanShareStreamOffset = TRUE;

/* A global depth bias to use when user clip planes are enabled, to avoid z-fighting. */
FLOAT GDepthBiasOffset = 0.0f;

FVertexElementTypeSupportInfo GVertexElementTypeSupport;
