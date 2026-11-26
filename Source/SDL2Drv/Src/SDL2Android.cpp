/*=============================================================================
	SDL2Android.cpp: what the client does on Android, after engine-uc2's SDL2Android.cpp.

	The on-screen pad: GameActivity (Android/app/src/main/java/com/ut3/android/GameActivity.java) draws a pad
	over SDL's surface in play and reports its buttons and sticks through the JNI functions below, from Android's
	UI thread. The client gives SDL a virtual game controller (SDL_JoystickAttachVirtualEx) and copies that state
	into it before every event poll, so the on-screen pad reaches the game as any SDL pad does (SDL2Pads.cpp: its
	port, the pad bindings). In the menus the overlay stands aside and a touch is the mouse (SDL's touch-to-mouse
	events), which the PC game's menus are made for. The overlay asks whether the menus are up and whether the pad
	has a port through nativeTouchPadState.

	Gyro aiming (GyroAim.java, the launcher's switch and sensitivities) sends the view's turn in degrees through
	nativeGyroLook; ApplyGyro turns player one's view by it in play.

	Back on the front end's main menu, which has no Back of its own (UTUIFrontEnd_MainMenu's bSupportBackButton is
	false), asks the activity to confirm leaving the game (GameActivity.showExitDialog); everywhere else Back is
	Escape.

	The background: Android takes the window's surface away while the app is out of sight. SDL's event pump holds
	this thread until the app is back, then makes the OpenGL context current on this thread with the new surface
	(SDL's android_egl_context_backup and android_egl_context_restore). A context held by the rendering thread
	would stay on the old surface, so the rendering thread stops first (the context comes to this thread) and
	starts again after.

	Off Android the client's functions here do nothing, except the screen keyboard, which follows SDL's answer to
	whether the system has one (SDL_HasScreenKeyboardSupport).
=============================================================================*/

// The standard headers before the engine's, which declare their own global operator new and delete.
#if defined(__ANDROID__)
#include <jni.h>
#include <atomic>
#endif

#include "SDL2Drv.h"
#include "EngineUserInterfaceClasses.h"
#include "EngineUIPrivateClasses.h"

/*-----------------------------------------------------------------------------
	The menus.
-----------------------------------------------------------------------------*/

UBOOL SDL2MenusUp( const TCHAR** OutWhy )
{
	UGameViewportClient* GameViewport = GEngine ? GEngine->GameViewport : NULL;
	// (the top scene decides, as it decides the scene client's own cursor: UGameUISceneClient::UpdateCursorRenderStatus)
	UGameUISceneClient* SceneClient = (GameViewport && GameViewport->UIController) ? GameViewport->UIController->SceneClient : NULL;
	UUIScene* TopScene = (SceneClient && SceneClient->ActiveScenes.Num() > 0) ? SceneClient->ActiveScenes.Last() : NULL;
	const TCHAR* Why = NULL;
	if( UUIInteraction::IsMenuLevel() )
	{
		Why = TEXT("the front end");
	}
	else if( TopScene && TopScene->bDisplayCursor && TopScene->IsVisible() )
	{
		Why = TEXT("a menu");
	}
	if( OutWhy )
	{
		*OutWhy = Why ? Why : TEXT("play");
	}
	return Why != NULL;
}

/*-----------------------------------------------------------------------------
	The screen keyboard.
-----------------------------------------------------------------------------*/

/** Whether the screen keyboard is asked for, as this file last set it (-1: not yet), and the field it is for. */
static INT GTextInputOn = -1;
static SDL_Rect GTextInputRect = { 0, 0, 0, 0 };
/** The edit box the keyboard was asked for by a press on it (compared, never followed). */
static UUIObject* GKeyboardFor = NULL;
/** A pointer press the UI has had since the last look, and where (in the viewport). */
static UBOOL GPressPending = FALSE;
static INT GPressX = 0, GPressY = 0;

void SDL2NotePointerPress( INT X, INT Y )
{
	GPressPending = TRUE;
	GPressX = X;
	GPressY = Y;
}

/**
 * Where the system has a screen keyboard, SDL keeps text input off, and with it the keyboard, until asked for. Typed
 * text is taken from any keyboard at any time, as on a desktop (a hardware keyboard's text needs SDL's text events
 * on). The screen keyboard comes while the console takes typing, and for an edit box that has the focus once it was
 * pressed (a tap: a field the menus' navigation lands on does not cover half the screen by itself); a press on it
 * again brings the keyboard back after the system's Back hid it. SDL is told where the field is, and the system keeps
 * it in view above the keyboard.
 */
void USDL2Client::UpdateTextInput()
{
	if( !SDL_HasScreenKeyboardSupport() || Viewports.Num() == 0 )
	{
		return;
	}
	FSDL2Viewport* Viewport = Viewports(0);
	UGameViewportClient* GameViewport = GEngine ? GEngine->GameViewport : NULL;
	UBOOL bWant = FALSE;
	UBOOL bPressedOnField = FALSE;
	SDL_Rect Rect = { 0, 0, 0, 0 };
	const TCHAR* What = TEXT("");
	UConsole* Console = GameViewport ? GameViewport->ViewportConsole : NULL;
	const FName ConsoleState = (Console && Console->GetStateFrame() && Console->GetStateFrame()->StateNode) ? Console->GetStateFrame()->StateNode->GetFName() : NAME_None;
	UGameUISceneClient* SceneClient = (GameViewport && GameViewport->UIController) ? GameViewport->UIController->SceneClient : NULL;
	UUIScene* TopScene = (SceneClient && SceneClient->ActiveScenes.Num() > 0) ? SceneClient->ActiveScenes.Last() : NULL;
	UUIObject* Focused = TopScene ? TopScene->GetFocusedControl( TRUE, 0 ) : NULL;
	if( !(Focused && Focused->IsA( UUIEditBox::StaticClass() ) && Focused->IsVisible() && Focused->IsEnabled( 0 )) )
	{
		Focused = NULL;
	}
	if( ConsoleState == FName(TEXT("Typing")) || ConsoleState == FName(TEXT("Open")) )
	{
		bWant = TRUE;
		What = TEXT("the console");
		// (the console's line is at the bottom of the screen)
		Rect.x = 0;
		Rect.y = Max<INT>( (INT)Viewport->GetSizeY() - 64, 0 );
		Rect.w = Viewport->GetSizeX();
		Rect.h = 64;
	}
	else if( Focused )
	{
		Rect.x = appFloor( Focused->RenderBounds[UIFACE_Left] );
		Rect.y = appFloor( Focused->RenderBounds[UIFACE_Top] );
		Rect.w = Max( appCeil( Focused->RenderBounds[UIFACE_Right] ) - Rect.x, 1 );
		Rect.h = Max( appCeil( Focused->RenderBounds[UIFACE_Bottom] ) - Rect.y, 1 );
		bPressedOnField = GPressPending && GPressX >= Rect.x && GPressX < Rect.x + Rect.w && GPressY >= Rect.y && GPressY < Rect.y + Rect.h;
		if( bPressedOnField )
		{
			GKeyboardFor = Focused;
		}
		bWant = GKeyboardFor == Focused;
		What = TEXT("an edit box");
	}
	if( Focused != GKeyboardFor )
	{
		GKeyboardFor = NULL;
	}
	GPressPending = FALSE;
	if( bWant != (GTextInputOn == 1) || (bWant && (bPressedOnField || appMemcmp( &Rect, &GTextInputRect, sizeof(Rect) ) != 0)) )
	{
		if( bWant )
		{
			// (the rectangle in the window's coordinates, which are the viewport's on Android)
			SDL_SetTextInputRect( &Rect );
			if( GTextInputOn != 1 || bPressedOnField )
			{
				SDL_StartTextInput();
				debugf( NAME_Log, TEXT("SDL2Drv: the screen keyboard for %s at %i,%i %ix%i"), What, Rect.x, Rect.y, Rect.w, Rect.h );
			}
		}
		else
		{
			SDL_StopTextInput();
			if( GTextInputOn == 1 )
			{
				debugf( NAME_Log, TEXT("SDL2Drv: no more typing: the screen keyboard goes") );
			}
		}
		// (text from a hardware keyboard all the same)
		SDL_EventState( SDL_TEXTINPUT, SDL_ENABLE );
		GTextInputOn = bWant ? 1 : 0;
		GTextInputRect = Rect;
	}
}

#if PLATFORM_ANDROID

/*-----------------------------------------------------------------------------
	The on-screen pad and gyro aiming, from Android's UI thread.
-----------------------------------------------------------------------------*/

// What the overlay holds: SDL_GameControllerButton bits and SDL_GameControllerAxis values (sticks -1..1 with y
// positive down, as SDL's; triggers 0..1). Written by the UI thread, read by the engine's.
static std::atomic<DWORD>	GTouchButtons( 0 );
static std::atomic<FLOAT>	GTouchAxes[SDL_CONTROLLER_AXIS_MAX];
// Buttons and triggers pressed since the engine last read them: a tap shorter than a frame is still one press.
static std::atomic<DWORD>	GTouchPressed( 0 );
static std::atomic<DWORD>	GTouchTriggersPressed( 0 );

// For the overlay, written once a tick by the engine's thread.
enum
{
	TOUCHPAD_Attached	= 1,	// the virtual controller exists
	TOUCHPAD_InUse		= 2,	// it has a pad port (no real pad has port 0)
	TOUCHPAD_Menu		= 4,	// the menus are up, or a movie plays
	TOUCHPAD_Busy		= 8,	// the engine has not ticked for a quarter of a second (a load)
};
static std::atomic<INT>		GTouchState( 0 );
static std::atomic<DOUBLE>	GTouchStateTime( 0.0 );

// Commands the overlay's own keys ask for (TOUCHCMD_*), run on the engine's thread.
enum { TOUCHCMD_Talk = 1 };
static std::atomic<DWORD>	GTouchCommands( 0 );

// Gyro aiming's turn in view degrees, to the right and up: the UI thread adds, the engine's thread takes it.
static std::atomic<FLOAT>	GGyroYaw( 0.f );
static std::atomic<FLOAT>	GGyroPitch( 0.f );

static void AtomicAdd( std::atomic<FLOAT>& Value, FLOAT Delta )
{
	FLOAT Old = Value.load();
	while( !Value.compare_exchange_weak( Old, Old + Delta ) ) {}
}

extern "C"
{

JNIEXPORT void JNICALL Java_com_ut3_android_GameActivity_nativeTouchPadButton( JNIEnv*, jclass, jint Button, jboolean Down )
{
	if( Button < 0 || Button >= SDL_CONTROLLER_BUTTON_MAX )
	{
		return;
	}
	if( Down )
	{
		GTouchButtons.fetch_or( 1u << Button );
		GTouchPressed.fetch_or( 1u << Button );
	}
	else
	{
		GTouchButtons.fetch_and( ~(1u << Button) );
	}
}

JNIEXPORT void JNICALL Java_com_ut3_android_GameActivity_nativeTouchPadAxis( JNIEnv*, jclass, jint Axis, jfloat Value )
{
	if( Axis < 0 || Axis >= SDL_CONTROLLER_AXIS_MAX )
	{
		return;
	}
	GTouchAxes[Axis].store( Value );
	if( (Axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || Axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) && Value > 0.5f )
	{
		GTouchTriggersPressed.fetch_or( 1u << Axis );
	}
}

JNIEXPORT jint JNICALL Java_com_ut3_android_GameActivity_nativeTouchPadState( JNIEnv*, jclass )
{
	INT State = GTouchState.load();
	if( appSeconds() - GTouchStateTime.load() > 0.25 )
	{
		State |= TOUCHPAD_Busy;
	}
	return State;
}

JNIEXPORT void JNICALL Java_com_ut3_android_GameActivity_nativeTouchPadCommand( JNIEnv*, jclass, jint Command )
{
	GTouchCommands.fetch_or( (DWORD)Command );
}

JNIEXPORT void JNICALL Java_com_ut3_android_GameActivity_nativeGyroLook( JNIEnv*, jclass, jfloat YawDegrees, jfloat PitchDegrees )
{
	AtomicAdd( GGyroYaw, YawDegrees );
	AtomicAdd( GGyroPitch, PitchDegrees );
}

} // extern "C"

/*-----------------------------------------------------------------------------
	The on-screen pad, on the engine's thread.
-----------------------------------------------------------------------------*/

/** The virtual controller, and whether it is wanted ([SDL2Drv.SDL2Client] TouchPad, True). */
static SDL_Joystick*	GTouchPadJoystick = NULL;
static UBOOL			GTouchPadOn = TRUE;

/**
 * The virtual controller: every SDL controller button and axis, in SDL's own order (SDL maps a virtual controller's
 * buttons and axes to the controller's one for one), so the on-screen pad is read like any pad.
 */
void USDL2Client::InitTouchPad()
{
	GConfig->GetBool( TEXT("SDL2Drv.SDL2Client"), TEXT("TouchPad"), GTouchPadOn, GEngineIni );
	if( !GTouchPadOn )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: no on-screen pad (TouchPad=False)") );
		return;
	}
	if( !SDL_WasInit( SDL_INIT_GAMECONTROLLER ) )
	{
		return;
	}
	for( INT Axis=0; Axis<SDL_CONTROLLER_AXIS_MAX; Axis++ )
	{
		GTouchAxes[Axis].store( 0.f );
	}
	SDL_VirtualJoystickDesc Desc;
	SDL_zero( Desc );
	Desc.version	= SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
	Desc.type		= SDL_JOYSTICK_TYPE_GAMECONTROLLER;
	Desc.naxes		= SDL_CONTROLLER_AXIS_MAX;
	Desc.nbuttons	= SDL_CONTROLLER_BUTTON_MAX;
	Desc.name		= "UT3 on-screen pad";
	const INT Index = SDL_JoystickAttachVirtualEx( &Desc );
	if( Index < 0 )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: no on-screen pad: SDL_JoystickAttachVirtualEx failed: %s"), UTF8_TO_TCHAR(SDL_GetError()) );
		return;
	}
	GTouchPadJoystick = SDL_JoystickOpen( Index );
	if( !GTouchPadJoystick )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: no on-screen pad: SDL_JoystickOpen failed: %s"), UTF8_TO_TCHAR(SDL_GetError()) );
		SDL_JoystickDetachVirtual( Index );
		return;
	}
	FeedTouchPad();
	// (the controller arrives as an SDL_CONTROLLERDEVICEADDED event and takes its port there: PadAdded)
	debugf( NAME_Init, TEXT("SDL2 pads: on-screen pad attached (virtual SDL controller, device %i)"), Index );
}

void USDL2Client::ExitTouchPad()
{
	if( !GTouchPadJoystick )
	{
		return;
	}
	const SDL_JoystickID ID = SDL_JoystickInstanceID( GTouchPadJoystick );
	SDL_JoystickClose( GTouchPadJoystick );
	GTouchPadJoystick = NULL;
	for( INT Index=0; Index<SDL_NumJoysticks(); Index++ )
	{
		if( SDL_JoystickGetDeviceInstanceID( Index ) == ID && SDL_JoystickIsVirtual( Index ) )
		{
			SDL_JoystickDetachVirtual( Index );
			break;
		}
	}
	GTouchState.store( 0 );
}

/**
 * The overlay's state into the virtual controller. SDL applies it when it next updates its joysticks (every event
 * poll), so this runs right before Tick polls.
 */
void USDL2Client::FeedTouchPad()
{
	// (TALK: chat, which has a key on a keyboard only; the console's line then brings the screen keyboard)
	if( GTouchCommands.exchange( 0 ) & TOUCHCMD_Talk )
	{
		ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num() > 0) ? GEngine->GamePlayers(0) : NULL;
		if( Player )
		{
			Player->Exec( TEXT("Talk"), *GLog );
		}
	}
	if( !GTouchPadJoystick )
	{
		return;
	}
	const DWORD Buttons = GTouchButtons.load() | GTouchPressed.exchange( 0 );
	const DWORD TriggersPressed = GTouchTriggersPressed.exchange( 0 );
	for( INT Button=0; Button<SDL_CONTROLLER_BUTTON_MAX; Button++ )
	{
		SDL_JoystickSetVirtualButton( GTouchPadJoystick, Button, (Buttons >> Button) & 1 );
	}
	for( INT Axis=0; Axis<SDL_CONTROLLER_AXIS_MAX; Axis++ )
	{
		const FLOAT Value = (TriggersPressed & (1u << Axis)) ? 1.f : GTouchAxes[Axis].load();
		INT Raw;
		if( Axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || Axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT )
		{
			// (a trigger's whole range is released..pressed)
			Raw = appRound( -32768.f + Clamp( Value, 0.f, 1.f ) * 65535.f );
		}
		else
		{
			Raw = appRound( Clamp( Value, -1.f, 1.f ) * 32767.f );
		}
		SDL_JoystickSetVirtualAxis( GTouchPadJoystick, Axis, (Sint16)Clamp( Raw, -32768, 32767 ) );
	}
}

UBOOL USDL2Client::IsTouchPad( INT InstanceID ) const
{
	return GTouchPadJoystick && SDL_JoystickInstanceID( GTouchPadJoystick ) == InstanceID;
}

INT USDL2Client::TouchPadDeviceIndex() const
{
	if( !GTouchPadJoystick )
	{
		return INDEX_NONE;
	}
	const SDL_JoystickID ID = SDL_JoystickInstanceID( GTouchPadJoystick );
	for( INT Index=0; Index<SDL_NumJoysticks(); Index++ )
	{
		if( SDL_JoystickGetDeviceInstanceID( Index ) == ID )
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

void USDL2Client::PublishTouchPadState()
{
	INT State = 0;
	if( GTouchPadJoystick )
	{
		State |= TOUCHPAD_Attached;
		if( PadPort( SDL_JoystickInstanceID( GTouchPadJoystick ) ) != INDEX_NONE )
		{
			State |= TOUCHPAD_InUse;
		}
	}
	// (a movie is skipped with a touch, as with the mouse)
	if( SDL2MenusUp( NULL ) || (GFullScreenMovie && GFullScreenMovie->GameThreadIsMoviePlaying( TEXT("") )) )
	{
		State |= TOUCHPAD_Menu;
	}
	GTouchState.store( State );
	GTouchStateTime.store( appSeconds() );
}

/*-----------------------------------------------------------------------------
	Gyro aiming.
-----------------------------------------------------------------------------*/

// Degrees waiting for the player's tick and the fractions of a rotation unit not applied yet (yaw, pitch), and the
// totals in play since the gyro last rested (for the log).
static FLOAT	GGyroPending[2] = { 0.f, 0.f };
static FLOAT	GGyroCarry[2] = { 0.f, 0.f };
static DOUBLE	GGyroDegrees[2] = { 0.0, 0.0 };
static INT		GGyroUnits[2] = { 0, 0 };
static FLOAT	GGyroZoom = 1.f;
static DOUBLE	GGyroLastTime = 0.0;
static UBOOL	GGyroUnlogged = FALSE;
// The last update's time: a turn sent while the game did not tick for half a second (a load) is not aim.
static DOUBLE	GGyroTickTime = 0.0;

/** Degrees as whole rotation units (65536 a turn, toward zero), the fraction carried to the next tick. */
static INT GyroUnits( FLOAT Degrees, FLOAT& Carry )
{
	const FLOAT Units = Degrees * ( 65536.f / 360.f ) + Carry;
	const INT Whole = (INT)Units;
	Carry = Units - (FLOAT)Whole;
	return Whole;
}

/**
 * Gyro aiming, once a client tick before the world's: it turns player one's controller rotation by whole rotation
 * units, as engine-uc2 does. The controller's UpdateRotation starts its view from that rotation and adds the pad's
 * and the mouse's turn to it, and limits the pitch (LimitViewRotation). Zoom slows the turn as it slows the pad's
 * and the mouse's (PlayerInput's FOV scaling): times DesiredFOV / DefaultFOV. Nothing in the menus, while the game
 * is paused or in a cinematic, nor what came while the game did not tick for half a second (a load).
 */
void USDL2Client::ApplyGyro( FLOAT DeltaTime )
{
	GGyroPending[0] += GGyroYaw.exchange( 0.f );
	GGyroPending[1] += GGyroPitch.exchange( 0.f );
	ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num() > 0) ? GEngine->GamePlayers(0) : NULL;
	APlayerController* PC = Player ? Player->Actor : NULL;
	const DOUBLE Now = appSeconds();
	const UBOOL bTicking = Now - GGyroTickTime < 0.5;
	GGyroTickTime = Now;
	const UBOOL bInPlay = bTicking && PC && GWorld && !GWorld->IsPaused() && !SDL2MenusUp( NULL ) && !PC->bCinematicMode;
	if( !bInPlay )
	{
		GGyroPending[0] = GGyroPending[1] = 0.f;
		GGyroCarry[0] = GGyroCarry[1] = 0.f;
	}
	else if( DeltaTime > 0.f && (GGyroPending[0] != 0.f || GGyroPending[1] != 0.f) )
	{
		const FLOAT Zoom = PC->DefaultFOV > 0.f && PC->DesiredFOV > 0.f ? PC->DesiredFOV / PC->DefaultFOV : 1.f;
		const INT YawUnits = GyroUnits( GGyroPending[0] * Zoom, GGyroCarry[0] );
		const INT PitchUnits = GyroUnits( GGyroPending[1] * Zoom, GGyroCarry[1] );
		PC->Rotation.Yaw += YawUnits;
		PC->Rotation.Pitch = (PC->Rotation.Pitch + PitchUnits) & 65535;
		GGyroDegrees[0] += GGyroPending[0];
		GGyroDegrees[1] += GGyroPending[1];
		GGyroUnits[0] += YawUnits;
		GGyroUnits[1] += PitchUnits;
		GGyroZoom = Zoom;
		GGyroPending[0] = GGyroPending[1] = 0.f;
		GGyroLastTime = Now;
		GGyroUnlogged = TRUE;
		return;
	}
	if( GGyroUnlogged && Now - GGyroLastTime >= 0.25 )
	{
		GGyroUnlogged = FALSE;
		debugf( NAME_Input, TEXT("Gyro: %.3f degrees right and %.3f up in play in all, %i yaw and %i pitch units (zoom %.4f)"),
			GGyroDegrees[0], GGyroDegrees[1], GGyroUnits[0], GGyroUnits[1], GGyroZoom );
	}
}

/*-----------------------------------------------------------------------------
	Back.
-----------------------------------------------------------------------------*/

/** Whether a class is the named one or comes from it (a script class of a package this one does not link). */
static UBOOL IsClassNamed( UClass* Class, const TCHAR* Name )
{
	for( ; Class; Class = Class->GetSuperClass() )
	{
		if( appStricmp( *Class->GetName(), Name ) == 0 )
		{
			return TRUE;
		}
	}
	return FALSE;
}

/**
 * Whether Back has nothing left to go back to: the front end with its main menu on top, which turns the scenes' own
 * Back off (bSupportBackButton).
 */
UBOOL USDL2Client::BackLeavesGame()
{
	if( !UUIInteraction::IsMenuLevel() )
	{
		return FALSE;
	}
	UGameViewportClient* GameViewport = GEngine ? GEngine->GameViewport : NULL;
	UGameUISceneClient* SceneClient = (GameViewport && GameViewport->UIController) ? GameViewport->UIController->SceneClient : NULL;
	UUIScene* TopScene = (SceneClient && SceneClient->ActiveScenes.Num() > 0) ? SceneClient->ActiveScenes.Last() : NULL;
	const UBOOL bMainMenu = TopScene && IsClassNamed( TopScene->GetClass(), TEXT("UTUIFrontEnd_MainMenu") );
	debugf( NAME_Log, TEXT("SDL2Drv: Back in the front end on %s%s"), TopScene ? *TopScene->GetPathName() : TEXT("no scene"),
		bMainMenu ? TEXT(": asking to exit") : TEXT("") );
	return bMainMenu;
}

/** GameActivity.showExitDialog: its dialog quits through SDL (SDL_QUIT, then the engine's own exit). */
void USDL2Client::AskToExit()
{
	JNIEnv* Env = (JNIEnv*)SDL_AndroidGetJNIEnv();
	jobject Activity = (jobject)SDL_AndroidGetActivity();
	if( !Env || !Activity )
	{
		debugf( NAME_Warning, TEXT("SDL2Drv: no activity to ask whether to exit") );
		return;
	}
	jclass Class = Env->GetObjectClass( Activity );
	jmethodID Show = Env->GetMethodID( Class, "showExitDialog", "()V" );
	if( Show )
	{
		Env->CallVoidMethod( Activity, Show );
	}
	if( Env->ExceptionCheck() )
	{
		Env->ExceptionClear();
		debugf( NAME_Warning, TEXT("SDL2Drv: GameActivity.showExitDialog failed") );
	}
	Env->DeleteLocalRef( Class );
	Env->DeleteLocalRef( Activity );
}

/*-----------------------------------------------------------------------------
	The background.
-----------------------------------------------------------------------------*/

/** The rendering thread was stopped for the background and starts again when the app is back. */
static UBOOL GRestartRenderingThread = FALSE;

void USDL2Client::EnterBackground()
{
	debugf( NAME_Log, TEXT("SDL2Drv: the app goes into the background%s"), GIsThreadedRendering ? TEXT(": the rendering thread stops") : TEXT("") );
	if( GIsThreadedRendering )
	{
		StopRenderingThread();
		GRestartRenderingThread = TRUE;
	}
	for( INT ViewportIndex=0; ViewportIndex<Viewports.Num(); ViewportIndex++ )
	{
		Viewports(ViewportIndex)->ReleaseButtons();
	}
	GTouchButtons.store( 0 );
	GTouchPressed.store( 0 );
	GTouchTriggersPressed.store( 0 );
	for( INT Axis=0; Axis<SDL_CONTROLLER_AXIS_MAX; Axis++ )
	{
		GTouchAxes[Axis].store( 0.f );
	}
}

/**
 * SDL holds this thread in its event pump while the app is in the background, from the second pump after
 * SDL_APP_DIDENTERBACKGROUND was taken from the queue. Pumping here, before the rest of the frame is drawn, makes the
 * thread wait at once: a load that kept the pump from running for half a second has let Android take the window's
 * surface away already, and the frame's OpenGL calls would have no context (SDL makes none current without a surface
 * where EGL cannot do without one). The events of the return come after.
 */
void USDL2Client::WaitInBackground()
{
	for( INT Pump=0; Pump<3; Pump++ )
	{
		SDL_PumpEvents();
	}
}

void USDL2Client::EnterForeground()
{
	// (SDL has made the context current on this thread with the window's new surface)
	debugf( NAME_Log, TEXT("SDL2Drv: the app is back%s"), GRestartRenderingThread ? TEXT(": the rendering thread starts again") : TEXT("") );
	if( GRestartRenderingThread )
	{
		GRestartRenderingThread = FALSE;
		StartRenderingThread();
	}
}

#else

void USDL2Client::InitTouchPad() {}
void USDL2Client::ExitTouchPad() {}
void USDL2Client::FeedTouchPad() {}
UBOOL USDL2Client::IsTouchPad( INT InstanceID ) const { return FALSE; }
INT USDL2Client::TouchPadDeviceIndex() const { return INDEX_NONE; }
void USDL2Client::PublishTouchPadState() {}
void USDL2Client::ApplyGyro( FLOAT DeltaTime ) {}
UBOOL USDL2Client::BackLeavesGame() { return FALSE; }
void USDL2Client::AskToExit() {}
void USDL2Client::EnterBackground() {}
void USDL2Client::WaitInBackground() {}
void USDL2Client::EnterForeground() {}

#endif
