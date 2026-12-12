/*=============================================================================
	SDL2Pads.cpp: game pads through SDL's GameController API.

	What a pad does is what the Windows client's Xbox 360 path does with XInput (WinViewport.cpp,
	FWindowsViewport::ProcessInput): sixteen buttons under the XboxTypeS key names, a trigger a button
	once it is past 30 of 255, the four stick axes as they are (the bindings have the dead zones), a held
	button repeating after the client's InitialButtonRepeatDelay and then every ButtonRepeatDelay, and the
	pad's port as the controller id. Port 0 is player one's, together with the keyboard and the mouse.

	[SDL2Drv.SDL2Client] UseJoystick (True) switches the pads off, as on the sibling engines.

	PadsStartAtPlayerTwo (False) keeps real pads off port 0, as on the sibling engines: the first pad is player
	two's (a split screen's second view) and the keyboard and mouse stay player one's. A pad whose port has no
	local player drives the menus as player one's input while a menu is up (the front end has player one alone),
	and nothing in play; player one's controller id never changes.

	Rumble: the game's force feedback waveforms reach a pad's two motors through SDL (in a page through the
	browser's own haptics, which SDL does not have there), as on the sibling engines. [SDL2Drv.SDL2Client]
	PadRumble (True) switches it off, PadRumbleScale (1.0) scales it.
=============================================================================*/

#include "SDL2Drv.h"
#if PLATFORM_WEB
#include <emscripten/em_asm.h>
#endif

enum { SDL2_MAX_PADS = 4, SDL2_PAD_BUTTONS = 16 };

/** XInput's XINPUT_GAMEPAD_TRIGGER_THRESHOLD, of 255: a trigger past it is a pressed button. */
static const INT GTriggerThreshold = 30;

struct FSDL2Pad
{
	SDL_GameController*	Controller;
	SDL_JoystickID		InstanceID;
	UBOOL				States[SDL2_PAD_BUTTONS];
	DOUBLE				NextRepeatTime[SDL2_PAD_BUTTONS];
	/** In a page: the buttons that were down when the browser listed the pad, until they are let go (below). */
	DWORD				HeldAtConnect;
	/** the motors' levels as last sent, when, and (in a page) the browser's pad and until when its effect runs */
	WORD				RumbleLeft, RumbleRight;
	DOUBLE				RumbleSentTime, WebHoldUntil;
	INT					WebIndex;
	UBOOL				bWebHaptics;
	/** the controller id the sticks last went out with, and each held button's press (PadControllerId) */
	INT					AxisId;
	INT					PressedAs[SDL2_PAD_BUTTONS];
};

static FSDL2Pad	GPads[SDL2_MAX_PADS];
static UBOOL	GPadsInitialized = FALSE;
static UBOOL	GPadsOn = FALSE;
static UBOOL	GPadRumble = TRUE;
static FLOAT	GPadRumbleScale = 1.f;
static UBOOL	GPadsStartAtTwo = FALSE;

/**
 * The controller id a port's input goes out with: the port. With PadsStartAtPlayerTwo a pad whose port has no local
 * player is player one's while a menu is up.
 */
static INT PadControllerId( INT PadIndex )
{
	if( !GPadsStartAtTwo || PadIndex == 0 || !GEngine )
	{
		return PadIndex;
	}
	for( INT PlayerIndex=0; PlayerIndex<GEngine->GamePlayers.Num(); PlayerIndex++ )
	{
		if( GEngine->GamePlayers(PlayerIndex) && GEngine->GamePlayers(PlayerIndex)->ControllerId == PadIndex )
		{
			return PadIndex;
		}
	}
	return SDL2MenusUp( NULL ) ? 0 : PadIndex;
}

/** The key of each button, in the order of the Windows client's JoyNames. */
static FName PadKey( INT ButtonIndex )
{
	switch( ButtonIndex )
	{
		case 0:		return KEY_XboxTypeS_A;
		case 1:		return KEY_XboxTypeS_B;
		case 2:		return KEY_XboxTypeS_X;
		case 3:		return KEY_XboxTypeS_Y;
		case 4:		return KEY_XboxTypeS_LeftShoulder;
		case 5:		return KEY_XboxTypeS_RightShoulder;
		case 6:		return KEY_XboxTypeS_Start;
		case 7:		return KEY_XboxTypeS_Back;
		case 8:		return KEY_XboxTypeS_LeftThumbstick;
		case 9:		return KEY_XboxTypeS_RightThumbstick;
		case 10:	return KEY_XboxTypeS_LeftTrigger;
		case 11:	return KEY_XboxTypeS_RightTrigger;
		case 12:	return KEY_XboxTypeS_DPad_Up;
		case 13:	return KEY_XboxTypeS_DPad_Down;
		case 14:	return KEY_XboxTypeS_DPad_Left;
		default:	return KEY_XboxTypeS_DPad_Right;
	}
}

/** SDL's button for each of the fourteen that are buttons on the pad too (10 and 11 are the triggers). */
static const SDL_GameControllerButton GPadButtons[SDL2_PAD_BUTTONS] =
{
	SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
	SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
	SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK,
	SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
	SDL_CONTROLLER_BUTTON_INVALID, SDL_CONTROLLER_BUTTON_INVALID,
	SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
};

#if PLATFORM_WEB
/**
 * The buttons down right now on the pad a browser lists under this id, as bits in this file's button order; 0
 * when it lists none. A browser lists a pad only at its first press, and SDL's driver takes that press as the
 * pad's resting state and reports changes only: the press that woke the pad is read here once.
 * (The browser's standard mapping: 0-3 the face buttons, 4-5 the shoulders, 6-7 the triggers, 8 back, 9 start,
 * 10-11 the sticks, 12-15 the d-pad. Asked on the page's main thread: the engine's thread has no pads. In the
 * block: no comma outside parentheses, the macro would split its arguments there.)
 */
static DWORD WebPadHeld( const char* Id )
{
	return (DWORD)MAIN_THREAD_EM_ASM_INT({
		if (typeof navigator === 'undefined' || !navigator.getGamepads) return 0;
		var id = UTF8ToString($0);
		var pads = navigator.getGamepads();
		var order = ([0, 1, 2, 3, 4, 5, 9, 8, 10, 11, 6, 7, 12, 13, 14, 15]);
		for (var i = 0; i < pads.length; i++) {
			var g = pads[i];
			if (!g || g.id !== id || !g.buttons) continue;
			var m = 0;
			for (var b = 0; b < 16; b++) {
				var s = g.buttons[order[b]];
				if (s && s.pressed) m = m | (1 << b);
			}
			return m;
		}
		return 0;
	}, Id );
}
#endif

#if PLATFORM_WEB
/**
 * The browser's pad with this id (the Ordinal-th of them): its index twice, plus one when it has a dual-rumble
 * actuator; -1 when the browser lists none.
 */
static INT WebPadProbe( const char* Id, INT Ordinal )
{
	return MAIN_THREAD_EM_ASM_INT({
		if (typeof navigator === 'undefined' || !navigator.getGamepads) return -1;
		var id = UTF8ToString($0);
		var k = $1;
		var pads = navigator.getGamepads();
		for (var i = 0; i < pads.length; i++) {
			var g = pads[i];
			if (!g || g.id !== id || k-- > 0) continue;
			var a = g.vibrationActuator;
			var dual = !!a && typeof a.playEffect === 'function' &&
				(!a.effects || a.effects.indexOf('dual-rumble') >= 0) && (!a.type || a.type === 'dual-rumble');
			return (g.index << 1) | (dual ? 1 : 0);
		}
		return -1;
	}, Id, Ordinal );
}

/** An effect on the browser's pad: the strong (large) and weak motors 0 to 1 for a time; a time of 0 stops it. */
static void WebPadEffect( INT Index, DOUBLE Strong, DOUBLE Weak, INT DurationMs )
{
	MAIN_THREAD_ASYNC_EM_ASM({
		var pads = navigator.getGamepads ? navigator.getGamepads() : [];
		var g = pads[$0];
		var a = g && g.vibrationActuator;
		if (!a || typeof a.playEffect !== 'function') return;
		var p = $3 > 0 || typeof a.reset !== 'function'
			? a.playEffect('dual-rumble', { startDelay: 0, duration: $3, weakMagnitude: $2, strongMagnitude: $1 })
			: a.reset();
		if (p && typeof p.catch === 'function') p.catch(function () {});
	}, Index, Strong, Weak, DurationMs );
}
#endif

void USDL2Client::InitPads()
{
	appMemzero( GPads, sizeof(GPads) );
	for( INT PadIndex=0; PadIndex<SDL2_MAX_PADS; PadIndex++ )
	{
		GPads[PadIndex].InstanceID = -1;
	}
	if( SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0 )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: SDL_INIT_GAMECONTROLLER failed: %s"), UTF8_TO_TCHAR(SDL_GetError()) );
		return;
	}
	GPadsInitialized = TRUE;
	GPadsOn = TRUE;
	GConfig->GetBool( TEXT("SDL2Drv.SDL2Client"), TEXT("UseJoystick"), GPadsOn, GEngineIni );
	GConfig->GetBool( TEXT("SDL2Drv.SDL2Client"), TEXT("PadRumble"), GPadRumble, GEngineIni );
	GConfig->GetFloat( TEXT("SDL2Drv.SDL2Client"), TEXT("PadRumbleScale"), GPadRumbleScale, GEngineIni );
	GConfig->GetBool( TEXT("SDL2Drv.SDL2Client"), TEXT("PadsStartAtPlayerTwo"), GPadsStartAtTwo, GEngineIni );
	// (pads already there arrive as SDL_CONTROLLERDEVICEADDED with the first events)
	debugf( NAME_Init, TEXT("SDL2 pads: GameController API up, %i joystick(s) present, trigger threshold %i/255"), SDL_NumJoysticks(), GTriggerThreshold );
	if( !GPadsOn )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: off (UseJoystick=False)") );
	}
	else if( GPadsStartAtTwo )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: pads start at port 1 (PadsStartAtPlayerTwo=True)") );
	}
}

void USDL2Client::ExitPads()
{
	for( INT PadIndex=0; PadIndex<SDL2_MAX_PADS; PadIndex++ )
	{
		if( GPads[PadIndex].Controller )
		{
			SDL_GameControllerClose( GPads[PadIndex].Controller );
			GPads[PadIndex].Controller = NULL;
			GPads[PadIndex].InstanceID = -1;
		}
	}
	if( GPadsInitialized )
	{
		SDL_QuitSubSystem( SDL_INIT_GAMECONTROLLER );
	}
	GPadsInitialized = FALSE;
}

INT USDL2Client::PadPort( INT InstanceID ) const
{
	for( INT PadIndex=0; PadIndex<SDL2_MAX_PADS; PadIndex++ )
	{
		if( GPads[PadIndex].Controller && GPads[PadIndex].InstanceID == InstanceID )
		{
			return PadIndex;
		}
	}
	return INDEX_NONE;
}

/**
 * A pad was connected: it takes the first free port, as the console's four, from port 1 with PadsStartAtPlayerTwo.
 * Android's on-screen pad is player one's while no real pad is: with a real pad on port 0 it takes no port (its
 * overlay hides), and a real pad that comes takes port 0 from it, which it gets back when that pad goes (engine-uc2
 * keeps it off port 1 likewise: Start there would be a second player's).
 */
void USDL2Client::PadAdded( INT DeviceIndex )
{
	if( !GPadsInitialized || !GPadsOn || !SDL_IsGameController(DeviceIndex) )
	{
		return;
	}
	const SDL_JoystickID InstanceID = SDL_JoystickGetDeviceInstanceID( DeviceIndex );
	if( PadPort( InstanceID ) != INDEX_NONE )
	{
		return;
	}
#if PLATFORM_ANDROID
	// SDL lists every Android input device with a D-pad as a joystick, keyboards and remote controls among them; a
	// pad has sticks or at least a hat, those have neither.
	if( !IsTouchPad( InstanceID ) )
	{
		SDL_Joystick* Joystick = SDL_JoystickOpen( DeviceIndex );
		const INT NumAxes = Joystick ? SDL_JoystickNumAxes( Joystick ) : 0;
		const INT NumHats = Joystick ? SDL_JoystickNumHats( Joystick ) : 0;
		if( Joystick )
		{
			SDL_JoystickClose( Joystick );
		}
		if( NumAxes <= 0 && NumHats <= 0 )
		{
			debugf( NAME_Log, TEXT("SDL2 pads: %s is no pad (no stick, no hat: a keyboard's or a remote's keys)"), UTF8_TO_TCHAR(SDL_JoystickNameForIndex(DeviceIndex)) );
			return;
		}
	}
#endif
	const UBOOL bTouchPad = IsTouchPad( InstanceID );
	const UBOOL bPort0IsTouchPad = GPads[0].Controller && IsTouchPad( GPads[0].InstanceID );
	const INT FirstPort = (GPadsStartAtTwo && !bTouchPad) ? 1 : 0;
	if( bTouchPad && GPads[0].Controller )
	{
		debugf( NAME_Log, TEXT("SDL2 pads: the on-screen pad takes no port: port 0 is %s"), UTF8_TO_TCHAR(SDL_GameControllerName(GPads[0].Controller)) );
		return;
	}
	if( !bTouchPad && bPort0IsTouchPad && FirstPort == 0 )
	{
		debugf( NAME_Log, TEXT("SDL2 pads: the on-screen pad gives port 0 to %s"), UTF8_TO_TCHAR(SDL_GameControllerNameForIndex(DeviceIndex)) );
		PadRemoved( GPads[0].InstanceID );
	}
	INT FreePort = INDEX_NONE;
	for( INT PadIndex=SDL2_MAX_PADS-1; PadIndex>=FirstPort; PadIndex-- )
	{
		if( GPads[PadIndex].Controller && GPads[PadIndex].InstanceID == InstanceID )
		{
			return;
		}
		if( !GPads[PadIndex].Controller )
		{
			FreePort = PadIndex;
		}
	}
	if( FreePort == INDEX_NONE )
	{
		debugf( NAME_Log, TEXT("SDL2 pads: no free port for %s"), UTF8_TO_TCHAR(SDL_GameControllerNameForIndex(DeviceIndex)) );
		return;
	}
	SDL_GameController* Controller = SDL_GameControllerOpen( DeviceIndex );
	if( !Controller )
	{
		debugf( NAME_Log, TEXT("SDL2 pads: a pad could not be opened: %s"), UTF8_TO_TCHAR(SDL_GetError()) );
		return;
	}
	FSDL2Pad& Pad = GPads[FreePort];
	appMemzero( &Pad, sizeof(Pad) );
	Pad.Controller = Controller;
	Pad.InstanceID = InstanceID;
	Pad.AxisId = FreePort;
	const char* Name = SDL_GameControllerName( Controller );
	debugf( NAME_Log, TEXT("SDL2 pads: port %i connected: %s"), FreePort, UTF8_TO_TCHAR(Name ? Name : "a pad without a name") );
#if PLATFORM_WEB
	Pad.HeldAtConnect = WebPadHeld( SDL_JoystickName(SDL_GameControllerGetJoystick(Controller)) );
	debugf( NAME_Log, TEXT("SDL2 pads: port %i buttons held at connect: %04x"), FreePort, Pad.HeldAtConnect );
	// SDL has no rumble in a page: the browser's haptics on this pad, looked for once.
	Pad.WebIndex = -1;
	const char* JoyName = SDL_JoystickName( SDL_GameControllerGetJoystick(Controller) );
	INT Ordinal = 0;
	for( INT PadIndex=0; PadIndex<SDL2_MAX_PADS && JoyName; PadIndex++ )
	{
		if( PadIndex != FreePort && GPads[PadIndex].Controller && GPads[PadIndex].InstanceID < InstanceID )
		{
			const char* Other = SDL_JoystickName( SDL_GameControllerGetJoystick(GPads[PadIndex].Controller) );
			Ordinal += (Other && !SDL_strcmp(Other,JoyName)) ? 1 : 0;
		}
	}
	const INT Probe = JoyName ? WebPadProbe( JoyName, Ordinal ) : -1;
	Pad.WebIndex = Probe >= 0 ? (Probe >> 1) : -1;
	Pad.bWebHaptics = Probe >= 0 && (Probe & 1);
	if( Pad.bWebHaptics )
	{
		debugf( NAME_Log, TEXT("SDL2 pads: port %i rumble through the browser: Gamepad %i vibrationActuator, dual-rumble"), FreePort, Pad.WebIndex );
	}
	else
	{
		debugf( NAME_Log, TEXT("SDL2 pads: port %i has no rumble: %s"), FreePort,
			Probe < 0 ? TEXT("the browser lists no pad with its id") : TEXT("this browser gives the pad no vibrationActuator") );
	}
#else
	debugf( NAME_Log, TEXT("SDL2 pads: port %i rumble: %s"), FreePort, SDL_GameControllerHasRumble(Controller) ? TEXT("SDL_GameControllerRumble") : TEXT("none on this pad") );
#endif
}

/** A pad went: what it held is let go, and its port is free. */
void USDL2Client::PadRemoved( INT InstanceID )
{
	for( INT PadIndex=0; PadIndex<SDL2_MAX_PADS; PadIndex++ )
	{
		FSDL2Pad& Pad = GPads[PadIndex];
		if( Pad.Controller && Pad.InstanceID == InstanceID )
		{
			for( INT ViewportIndex=0; ViewportIndex<Viewports.Num(); ViewportIndex++ )
			{
				FViewportClient* ViewportClient = Viewports(ViewportIndex)->GetClient();
				for( INT ButtonIndex=0; ButtonIndex<SDL2_PAD_BUTTONS && ViewportClient; ButtonIndex++ )
				{
					if( Pad.States[ButtonIndex] )
					{
						ViewportClient->InputKey( Viewports(ViewportIndex), Pad.PressedAs[ButtonIndex], PadKey(ButtonIndex), IE_Released, 1.f, TRUE );
					}
				}
			}
			SDL_GameControllerClose( Pad.Controller );
			appMemzero( &Pad, sizeof(Pad) );
			Pad.InstanceID = -1;
			debugf( NAME_Log, TEXT("SDL2 pads: port %i removed"), PadIndex );
		}
	}
	// (port 0 back to the on-screen pad: PadAdded)
	if( !IsTouchPad( InstanceID ) && !GPads[0].Controller && TouchPadDeviceIndex() != INDEX_NONE )
	{
		PadAdded( TouchPadDeviceIndex() );
	}
}

/** One frame of every pad, for a viewport that has the focus (FWindowsViewport::ProcessInput's Xbox 360 branch). */
void USDL2Client::ReadPads( FSDL2Viewport* Viewport, FLOAT DeltaTime )
{
	FViewportClient* ViewportClient = Viewport->GetClient();
	if( !GPadsInitialized || !GPadsOn || !ViewportClient )
	{
		return;
	}
	const DOUBLE CurrentTime = appSeconds();
	for( INT PadIndex=0; PadIndex<SDL2_MAX_PADS; PadIndex++ )
	{
		FSDL2Pad& Pad = GPads[PadIndex];
		if( !Pad.Controller )
		{
			continue;
		}
		UBOOL CurrentStates[SDL2_PAD_BUTTONS];
		for( INT ButtonIndex=0; ButtonIndex<SDL2_PAD_BUTTONS; ButtonIndex++ )
		{
			CurrentStates[ButtonIndex] = GPadButtons[ButtonIndex] != SDL_CONTROLLER_BUTTON_INVALID
				&& SDL_GameControllerGetButton( Pad.Controller, GPadButtons[ButtonIndex] ) != 0;
		}
		// (SDL gives a trigger 0 to 32767)
		CurrentStates[10] = SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT ) * 255 / 32767 > GTriggerThreshold;
		CurrentStates[11] = SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT ) * 255 / 32767 > GTriggerThreshold;
#if PLATFORM_WEB
		// The press that made the browser list the pad stays down until SDL sees that button change.
		if( Pad.HeldAtConnect )
		{
			const DWORD StillHeld = WebPadHeld( SDL_JoystickName(SDL_GameControllerGetJoystick(Pad.Controller)) );
			Pad.HeldAtConnect &= StillHeld;
			for( INT ButtonIndex=0; ButtonIndex<SDL2_PAD_BUTTONS; ButtonIndex++ )
			{
				CurrentStates[ButtonIndex] = CurrentStates[ButtonIndex] || (Pad.HeldAtConnect & (1 << ButtonIndex)) != 0;
			}
		}
#endif

		// Sticks: XInput's y axes point up and SDL's down, and the Windows client turns the right stick's y over. A
		// press repeats and is let go under the id it went out with; a new id leaves the old one's sticks at rest.
		const INT ControllerId = PadControllerId( PadIndex );
		if( ControllerId != Pad.AxisId )
		{
			ViewportClient->InputAxis( Viewport, Pad.AxisId, KEY_XboxTypeS_LeftX, 0.f, DeltaTime, TRUE );
			ViewportClient->InputAxis( Viewport, Pad.AxisId, KEY_XboxTypeS_LeftY, 0.f, DeltaTime, TRUE );
			ViewportClient->InputAxis( Viewport, Pad.AxisId, KEY_XboxTypeS_RightX, 0.f, DeltaTime, TRUE );
			ViewportClient->InputAxis( Viewport, Pad.AxisId, KEY_XboxTypeS_RightY, 0.f, DeltaTime, TRUE );
			Pad.AxisId = ControllerId;
		}
		ViewportClient->InputAxis( Viewport, ControllerId, KEY_XboxTypeS_LeftX,  SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_LEFTX ) / 32768.f, DeltaTime, TRUE );
		ViewportClient->InputAxis( Viewport, ControllerId, KEY_XboxTypeS_LeftY, -SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_LEFTY ) / 32768.f, DeltaTime, TRUE );
		ViewportClient->InputAxis( Viewport, ControllerId, KEY_XboxTypeS_RightX, SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_RIGHTX ) / 32768.f, DeltaTime, TRUE );
		ViewportClient->InputAxis( Viewport, ControllerId, KEY_XboxTypeS_RightY, SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_RIGHTY ) / 32768.f, DeltaTime, TRUE );

		// Buttons, with their repeats.
		for( INT ButtonIndex=0; ButtonIndex<SDL2_PAD_BUTTONS; ButtonIndex++ )
		{
			if( CurrentStates[ButtonIndex] != Pad.States[ButtonIndex] )
			{
				if( CurrentStates[ButtonIndex] )
				{
					Pad.PressedAs[ButtonIndex] = ControllerId;
				}
				ViewportClient->InputKey( Viewport, Pad.PressedAs[ButtonIndex], PadKey(ButtonIndex), CurrentStates[ButtonIndex] ? IE_Pressed : IE_Released, 1.f, TRUE );
				if( CurrentStates[ButtonIndex] )
				{
					Pad.NextRepeatTime[ButtonIndex] = CurrentTime + InitialButtonRepeatDelay;
				}
			}
			else if( CurrentStates[ButtonIndex] && Pad.NextRepeatTime[ButtonIndex] <= CurrentTime )
			{
				ViewportClient->InputKey( Viewport, Pad.PressedAs[ButtonIndex], PadKey(ButtonIndex), IE_Repeat, 1.f, TRUE );
				Pad.NextRepeatTime[ButtonIndex] = CurrentTime + ButtonRepeatDelay;
			}
		}
		appMemcpy( Pad.States, CurrentStates, sizeof(Pad.States) );

		// Rumble (the Windows client's ApplyForceFeedback after a pad's input). A local player without a force
		// feedback manager gets this client's: retail's PC inis name none.
		UGameViewportClient* GameClient = GEngine ? GEngine->GameViewport : NULL;
		if( GameClient && GEngine->GamePlayers.Num() > PadIndex && GEngine->GamePlayers(PadIndex) && GEngine->GamePlayers(PadIndex)->Actor )
		{
			APlayerController* Actor = GEngine->GamePlayers(PadIndex)->Actor;
			if( !Actor->ForceFeedbackManager )
			{
				Actor->ForceFeedbackManager = ConstructObject<UForceFeedbackManager>( USDL2ForceFeedbackManager::StaticClass(), Actor );
			}
		}
		UForceFeedbackManager* Manager = ViewportClient->GetForceFeedbackManager( PadIndex );
		if( Manager )
		{
			Manager->ApplyForceFeedback( PadIndex, DeltaTime );
		}
		else
		{
			SetPadRumble( PadIndex, 0, 0, 0.f );
		}
	}
}

/**
 * The motors' levels to SDL: sent when they change and again every half second while they run (SDL wants a
 * time; the Xbox's motors run until told otherwise). In a page to the browser's haptics instead: an effect per
 * change of level that lasts HoldSeconds and 50 ms more, sent again if the level still holds when it runs out.
 */
void USDL2Client::SetPadRumble( INT PadIndex, WORD Left, WORD Right, FLOAT HoldSeconds )
{
	if( PadIndex < 0 || PadIndex >= SDL2_MAX_PADS || !GPads[PadIndex].Controller )
	{
		return;
	}
	FSDL2Pad& Pad = GPads[PadIndex];
	if( !GPadRumble )
	{
		Left = Right = 0;
	}
	else if( GPadRumbleScale != 1.f )
	{
		Left = (WORD)Clamp( appRound(Left * GPadRumbleScale), 0, 65535 );
		Right = (WORD)Clamp( appRound(Right * GPadRumbleScale), 0, 65535 );
	}
	const DOUBLE Now = appSeconds();
	const UBOOL bChanged = Left != Pad.RumbleLeft || Right != Pad.RumbleRight;
#if PLATFORM_WEB
	if( Pad.bWebHaptics )
	{
		if( !bChanged && (!(Left | Right) || Now < Pad.WebHoldUntil) )
		{
			return;
		}
		const FLOAT Hold = (Left | Right) ? (HoldSeconds > 0.f ? HoldSeconds : 0.5f) : 0.f;
		const INT DurationMs = (Left | Right) ? Clamp( appRound(1000.f * Hold) + 50, 50, 5000 ) : 0;
		WebPadEffect( Pad.WebIndex, Left / 65535.0, Right / 65535.0, DurationMs );
		if( bChanged )
		{
			debugf( NAME_Input, TEXT("SDL2 pads: port %i rumble %u %u -> browser dual-rumble strong %.3f weak %.3f, %i ms"), PadIndex, (DWORD)Left, (DWORD)Right, Left / 65535.0, Right / 65535.0, DurationMs );
		}
		Pad.RumbleLeft = Left;
		Pad.RumbleRight = Right;
		Pad.RumbleSentTime = Now;
		Pad.WebHoldUntil = Now + Hold;
		return;
	}
#endif
	if( !bChanged && (!(Left | Right) || Now - Pad.RumbleSentTime < 0.5) )
	{
		return;
	}
	// (the Xbox's left motor is the large, low one: SDL's first)
	const INT Result = SDL_GameControllerRumble( Pad.Controller, Left, Right, (Left | Right) ? 1000 : 0 );
	if( bChanged )
	{
		debugf( NAME_Input, TEXT("SDL2 pads: port %i rumble %u %u -> SDL_GameControllerRumble %i"), PadIndex, (DWORD)Left, (DWORD)Right, Result );
	}
	Pad.RumbleLeft = Left;
	Pad.RumbleRight = Right;
	Pad.RumbleSentTime = Now;
}

/*-----------------------------------------------------------------------------
	USDL2ForceFeedbackManager: the waveform's levels, worked out as UXnaForceFeedbackManager does (WinDrv).
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(USDL2ForceFeedbackManager);

void USDL2ForceFeedbackManager::ApplyForceFeedback(INT DeviceID,FLOAT DeltaTime)
{
	WORD Left = 0, Right = 0;
	FLOAT Hold = 0.f;
	GetRumbleState( DeltaTime, Left, Right, Hold );
	USDL2Client* Client = GEngine ? Cast<USDL2Client>(GEngine->Client) : NULL;
	if( Client )
	{
		Client->SetPadRumble( DeviceID, Left, Right, Hold );
	}
}

void USDL2ForceFeedbackManager::ForceClearWaveformData(INT DeviceID)
{
	USDL2Client* Client = GEngine ? Cast<USDL2Client>(GEngine->Client) : NULL;
	if( Client )
	{
		Client->SetPadRumble( DeviceID, 0, 0, 0.f );
	}
}

void USDL2ForceFeedbackManager::GetRumbleState(FLOAT DeltaTime,WORD& LeftAmount,WORD& RightAmount,FLOAT& HoldSeconds)
{
	LeftAmount = RightAmount = 0;
	HoldSeconds = 0.f;
	// Only update time/sample if there is a current waveform playing
	if (FFWaveform != NULL && bIsPaused == 0)
	{
		// Update the current tick for this
		UpdateWaveformData(DeltaTime);
		// Only calculate a new waveform amount if the waveform is still valid
		if (FFWaveform != NULL)
		{
			const FWaveformSample& Sample = FFWaveform->Samples(CurrentSample);
			LeftAmount = EvaluateFunction(Sample.LeftFunction,Sample.LeftAmplitude,DeltaTime,Sample.Duration);
			RightAmount = EvaluateFunction(Sample.RightFunction,Sample.RightAmplitude,DeltaTime,Sample.Duration);
			// Scale the samples if the user requested it
			if (ScaleAllWaveformsBy != 1.f)
			{
				LeftAmount = (WORD)((FLOAT)LeftAmount * ScaleAllWaveformsBy);
				RightAmount = (WORD)((FLOAT)RightAmount * ScaleAllWaveformsBy);
			}
			// (how long these levels hold: the rest of the sample, for where an effect needs a time)
			HoldSeconds = Max( Sample.Duration - ElapsedTime, 0.f );
		}
	}
}

WORD USDL2ForceFeedbackManager::EvaluateFunction(BYTE Function,BYTE Amplitude,FLOAT DeltaTime,FLOAT Duration)
{
	// Default to no rumble in case of unknown type
	WORD Amount = 0;
	switch(Function)
	{
		case WF_Constant:
			// Constant values represent percentage
			Amount = Amplitude * (65535 / 100);
			break;
		case WF_LinearIncreasing:
			// From zero to the amplitude over the sample's time
			Amount = (Amplitude * (ElapsedTime / Duration)) * (65535 / 100);
			break;
		case WF_LinearDecreasing:
			// From the amplitude to zero
			Amount = (Amplitude * (1.f - (ElapsedTime / Duration))) * (65535 / 100);
			break;
		case WF_Sin0to90:
			Amount = (Amplitude * (appSin(PI/2 * (DeltaTime / Duration)))) * (65535 / 100);
			break;
		case WF_Sin90to180:
			Amount = (Amplitude * (appSin(PI/2 + PI/2 * (DeltaTime / Duration)))) * (65535 / 100);
			break;
		case WF_Sin0to180:
			Amount = (Amplitude * (appSin(PI * (DeltaTime / Duration)))) * (65535 / 100);
			break;
		case WF_Noise:
			// A random value between 0 and the amplitude
			Amount = (Amplitude * (65535 / 100)) * appFrand();
			break;
	};
	return Amount;
}
