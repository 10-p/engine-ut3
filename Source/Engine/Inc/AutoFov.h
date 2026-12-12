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
// world and the HUD's projections follow, while script, the mouse's scale and the cull distances keep the player's
// own FOVAngle. A first-person weapon is drawn at a field of view of its own (UTSkeletalMeshComponent's FOV), and
// its beams and socket effects at the world's: the view carries the factor its tangent was widened by
// (FSceneView::AutoFovScale) and the weapon's is widened by the same, so the two stay as they are at the reference
// aspect. The weapon's placement is the game's script's, wide-screen offset included, as in the sibling engines.
// There is no WeaponScale (engine-ut2004's and engine-uc2's blend between the stock and the widened weapon): a
// weapon widened less than the world leaves its beams and muzzle effects behind, as engine-u2 found. A view whose
// aspect the camera constrains (a cinematic with black bars) is left as its author framed it, and so is the view of
// a player controller that widens its own field of view (OwnFovControllers, below).
//
// Config, as in the sibling engines: [ufront.AutoFOV] of the engine ini, AutoFOV (0, 1 or 2), ReferenceAspect
// (1.333333) and SplitClampToFullScreen (a split-screen view wider than the window gets the window's field of
// view, not a wider one); -ini:Engine:[ufront.AutoFOV]:AutoFOV=0 for one run. Console: AUTOFOV [Off|HorPlus|
// Adaptive|0|1|2], for the session. At the reference aspect nothing changes, bit for bit.
// OwnFovControllers (this engine's own key, empty by default): comma-separated player controller classes,
// Package.Class, whose views AutoFOV leaves as they are, and their subclasses' (a mod whose controller does its own
// Hor+). The names are matched against the loaded classes, so the engine knows nothing of the mod; a name with no
// loaded class is said once in the log and counts once its class is loaded.
// OwnFovRefresh (empty by default): the function, with no parameters, that such a controller works its field of
// view out with; the engine calls it on each of them a tick after the window changes size (a mod whose Hor+ is
// worked out only when it reads its settings).
//
enum EAutoFovMode
{
	AUTOFOV_Off      = 0,
	AUTOFOV_HorPlus  = 1,
	AUTOFOV_Adaptive = 2,
};

/**
 * The horizontal field of view to draw a view of SizeX by SizeY with. BaseFov unchanged when AutoFOV is off, at
 * the reference aspect, for a size without area or when ControllerClass (the view's player controller's class)
 * is or derives from an OwnFovControllers class. bLog: with -UFRONTLOG, the one-line report whenever the inputs
 * change (the first player's view only).
 */
FLOAT ufrontEffectiveFov( FLOAT BaseFov, FLOAT SizeX, FLOAT SizeY, UBOOL bLog = FALSE, UClass* ControllerClass = NULL );

/**
 * With -UFRONTLOG, engine-uc2's "[AutoFOV] weapon viewport=WxH base=B drawFov=D" line whenever its inputs change:
 * the field of view a first-person weapon asks for and the one it is drawn at. Any thread.
 */
void ufrontLogWeaponFov( INT SizeX, INT SizeY, FLOAT BaseFov, FLOAT DrawFov );

/** Every tick: OwnFovRefresh on the OwnFovControllers players once the window has a new size. */
void ufrontAutoFovViewportTick( class UGameViewportClient* Client );

/** [ufront.AutoFOV] SplitClampToFullScreen. */
UBOOL ufrontAutoFovSplitClamp();

/** Console: AUTOFOV [Off|HorPlus|Adaptive|0|1|2] (the session's; the ini keeps its value). */
UBOOL ufrontAutoFovExec( const TCHAR* Cmd, FOutputDevice& Ar );

#endif
