/*=============================================================================
	AutoFov.h: AutoFOV, the aspect-correct field of view of the sibling engines (engine-uc2, engine-ut2004).
=============================================================================*/

#ifndef _INC_AUTOFOV
#define _INC_AUTOFOV

//
// The engine's field of view is the horizontal one: the projection of a player's view takes FOVAngle across the
// width and derives the height from the aspect, so a wider window buys its width out of height (90 degrees at 4:3
// show 73.7 vertically, at 16:9 only 58.7, at 21:9 46.4: the world looks zoomed in). AutoFOV derives the horizontal
// field of view from the view's aspect so that the vertical one stays what it is at the reference aspect:
//
//   Off      (0) - stock: FOVAngle as it is.
//   HorPlus  (1) - 2*atan( tan(Fov/2) * Aspect/Ref ): the vertical field of view of Ref at any aspect.
//   Adaptive (2) - max(Fov, HorPlus), the default: Hor+ on views wider than Ref, stock on narrower ones (where
//                  Hor+ would cut both axes).
//
// It is applied where a player's view gets its projection (ULocalPlayer::CalcSceneView) and nowhere else: the
// world, the first-person weapon (drawn in the same view here) and the HUD's projections follow, while script,
// the mouse's scale and the cull distances keep the player's own FOVAngle. A view whose aspect the camera
// constrains (a cinematic with black bars) is left as its author framed it.
//
// Config, as in the sibling engines: [ufront.AutoFOV] of the engine ini, AutoFOV (0, 1 or 2), ReferenceAspect
// (1.333333) and SplitClampToFullScreen (a split-screen view wider than the window gets the window's field of
// view, not a wider one); -ini:Engine:[ufront.AutoFOV]:AutoFOV=0 for one run. Console: AUTOFOV [Off|HorPlus|
// Adaptive|0|1|2], for the session. At the reference aspect nothing changes, bit for bit.
//
enum EAutoFovMode
{
	AUTOFOV_Off      = 0,
	AUTOFOV_HorPlus  = 1,
	AUTOFOV_Adaptive = 2,
};

/**
 * The horizontal field of view to draw a view of SizeX by SizeY with. BaseFov unchanged when AutoFOV is off, at
 * the reference aspect or for a size without area. bLog: with -UFRONTLOG, the one-line report whenever the inputs
 * change (the first player's view only).
 */
FLOAT ufrontEffectiveFov( FLOAT BaseFov, FLOAT SizeX, FLOAT SizeY, UBOOL bLog = FALSE );

/** [ufront.AutoFOV] SplitClampToFullScreen. */
UBOOL ufrontAutoFovSplitClamp();

/** Console: AUTOFOV [Off|HorPlus|Adaptive|0|1|2] (the session's; the ini keeps its value). */
UBOOL ufrontAutoFovExec( const TCHAR* Cmd, FOutputDevice& Ar );

#endif
