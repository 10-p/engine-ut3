/*=============================================================================
	SDL2Pads.cpp: game pads through SDL's GameController API.

	What a pad does is what the Windows client's Xbox 360 path does with XInput (WinViewport.cpp,
	FWindowsViewport::ProcessInput): sixteen buttons under the XboxTypeS key names, a trigger a button
	once it is past 30 of 255, the four stick axes as they are (the bindings have the dead zones), a held
	button repeating after the client's InitialButtonRepeatDelay and then every ButtonRepeatDelay, and the
	pad's port as the controller id. Port 0 is player one's, together with the keyboard and the mouse.

	[SDL2Drv.SDL2Client] UseJoystick (True) switches the pads off, as on the sibling engines.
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
};

static FSDL2Pad	GPads[SDL2_MAX_PADS];
static UBOOL	GPadsInitialized = FALSE;
static UBOOL	GPadsOn = FALSE;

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
	// (pads already there arrive as SDL_CONTROLLERDEVICEADDED with the first events)
	debugf( NAME_Init, TEXT("SDL2 pads: GameController API up, %i joystick(s) present, trigger threshold %i/255"), SDL_NumJoysticks(), GTriggerThreshold );
	if( !GPadsOn )
	{
		debugf( NAME_Init, TEXT("SDL2 pads: off (UseJoystick=False)") );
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

/** A pad was connected: it takes the first free port, as the console's four. */
void USDL2Client::PadAdded( INT DeviceIndex )
{
	if( !GPadsInitialized || !GPadsOn || !SDL_IsGameController(DeviceIndex) )
	{
		return;
	}
	const SDL_JoystickID InstanceID = SDL_JoystickGetDeviceInstanceID( DeviceIndex );
	INT FreePort = INDEX_NONE;
	for( INT PadIndex=SDL2_MAX_PADS-1; PadIndex>=0; PadIndex-- )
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
	const char* Name = SDL_GameControllerName( Controller );
	debugf( NAME_Log, TEXT("SDL2 pads: port %i connected: %s"), FreePort, UTF8_TO_TCHAR(Name ? Name : "a pad without a name") );
#if PLATFORM_WEB
	Pad.HeldAtConnect = WebPadHeld( SDL_JoystickName(SDL_GameControllerGetJoystick(Controller)) );
	debugf( NAME_Log, TEXT("SDL2 pads: port %i buttons held at connect: %04x"), FreePort, Pad.HeldAtConnect );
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
						ViewportClient->InputKey( Viewports(ViewportIndex), PadIndex, PadKey(ButtonIndex), IE_Released, 1.f, TRUE );
					}
				}
			}
			SDL_GameControllerClose( Pad.Controller );
			appMemzero( &Pad, sizeof(Pad) );
			Pad.InstanceID = -1;
			debugf( NAME_Log, TEXT("SDL2 pads: port %i removed"), PadIndex );
		}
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

		// Sticks: XInput's y axes point up and SDL's down, and the Windows client turns the right stick's y over.
		ViewportClient->InputAxis( Viewport, PadIndex, KEY_XboxTypeS_LeftX,  SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_LEFTX ) / 32768.f, DeltaTime, TRUE );
		ViewportClient->InputAxis( Viewport, PadIndex, KEY_XboxTypeS_LeftY, -SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_LEFTY ) / 32768.f, DeltaTime, TRUE );
		ViewportClient->InputAxis( Viewport, PadIndex, KEY_XboxTypeS_RightX, SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_RIGHTX ) / 32768.f, DeltaTime, TRUE );
		ViewportClient->InputAxis( Viewport, PadIndex, KEY_XboxTypeS_RightY, SDL_GameControllerGetAxis( Pad.Controller, SDL_CONTROLLER_AXIS_RIGHTY ) / 32768.f, DeltaTime, TRUE );

		// Buttons, with their repeats.
		for( INT ButtonIndex=0; ButtonIndex<SDL2_PAD_BUTTONS; ButtonIndex++ )
		{
			if( CurrentStates[ButtonIndex] != Pad.States[ButtonIndex] )
			{
				ViewportClient->InputKey( Viewport, PadIndex, PadKey(ButtonIndex), CurrentStates[ButtonIndex] ? IE_Pressed : IE_Released, 1.f, TRUE );
				if( CurrentStates[ButtonIndex] )
				{
					Pad.NextRepeatTime[ButtonIndex] = CurrentTime + InitialButtonRepeatDelay;
				}
			}
			else if( CurrentStates[ButtonIndex] && Pad.NextRepeatTime[ButtonIndex] <= CurrentTime )
			{
				ViewportClient->InputKey( Viewport, PadIndex, PadKey(ButtonIndex), IE_Repeat, 1.f, TRUE );
				Pad.NextRepeatTime[ButtonIndex] = CurrentTime + ButtonRepeatDelay;
			}
		}
		appMemcpy( Pad.States, CurrentStates, sizeof(Pad.States) );
	}
}
