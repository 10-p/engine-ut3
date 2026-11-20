/*=============================================================================
	UT3PostFXPrivate.h: what the experimental post-processing's files share (Inc/UT3PostFX.h).
=============================================================================*/

#ifndef _INC_UT3POSTFXPRIVATE
#define _INC_UT3POSTFXPRIVATE

#include "UT3PostFX.h"

#if UT3_WITH_POSTFX

/** The bloom levels hold scene brightness divided by this (their format is fixed point, 0 to 1). */
#define POSTFX_BLOOM_RANGE 8.0f

/** The soft bloom's result for one view: the five blurred levels and where the view lies in each. */
struct FPostFXBloomLevels
{
	FTexture2DRHIRef	Textures[POSTFX_BLOOM_LEVELS];
	/** A level's texture coordinate is the scene colour buffer's times this. */
	FVector2D			UVScale[POSTFX_BLOOM_LEVELS];
};

/** Draws the soft bloom's levels for the view from the resolved scene colour (rendering thread). */
void PostFXRenderBloom( const FViewInfo& View, const FPostFXSettings& Settings, FPostFXBloomLevels& OutLevels );

/** Gives the soft bloom's render targets back (rendering thread). */
void PostFXReleaseBloomTargets();

UBOOL PostFXBloomShadersAvailable();
UBOOL PostFXMotionBlurShadersAvailable();

#endif // UT3_WITH_POSTFX

#endif
