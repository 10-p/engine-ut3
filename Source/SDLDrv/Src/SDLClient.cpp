/*=============================================================================
	SDLClient.cpp: USDLClient code.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "SDLDrv.h"
#include "EngineAudioDeviceClasses.h"

#if 0 // !!! FIXME
/**
 * Exported function used inside wxWindows to see whether the window handle is used by Unreal
 * or not.
 *
 * @param	hWnd	Window handle to check whether it is a handle used for rendering
 * @return	TRUE if we created the window, FALSE otherwise
 */
bool IsUnrealWindowHandle( HWND hWnd )
{
	bool KnownWindowHandle = false;
	if( GEngine && GEngine->Client )
	{
		USDLClient* Client = CastChecked<USDLClient>(GEngine->Client);
		for( INT ViewportIndex=0; ViewportIndex<Client->Viewports.Num(); ViewportIndex++ )
		{
			FSDLViewport* Viewport = Client->Viewports(ViewportIndex);
			if( Viewport && Viewport->GetWindow() == hWnd )
			{
				KnownWindowHandle = true;
				break;
			}
		}
	}
	return KnownWindowHandle;
}
#endif

/*-----------------------------------------------------------------------------
	Class implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(USDLClient);

/*-----------------------------------------------------------------------------
	USDLClient implementation.
-----------------------------------------------------------------------------*/

//
// USDLClient constructor.
//
USDLClient::USDLClient()
{
	//KeyMapVirtualToName.Set(VK_LBUTTON,KEY_LeftMouseButton);
	//KeyMapVirtualToName.Set(VK_RBUTTON,KEY_RightMouseButton);
	//KeyMapVirtualToName.Set(VK_MBUTTON,KEY_MiddleMouseButton);
	
	//KeyMapVirtualToName.Set(VK_XBUTTON1,KEY_ThumbMouseButton);
	//KeyMapVirtualToName.Set(VK_XBUTTON2,KEY_ThumbMouseButton);

	KeyMapVirtualToName.Set(SDLK_BACKSPACE,KEY_BackSpace);
	KeyMapVirtualToName.Set(SDLK_TAB,KEY_Tab);
	KeyMapVirtualToName.Set(SDLK_RETURN,KEY_Enter);
	KeyMapVirtualToName.Set(SDLK_PAUSE,KEY_Pause);

	KeyMapVirtualToName.Set(SDLK_CAPSLOCK,KEY_CapsLock);
	KeyMapVirtualToName.Set(SDLK_ESCAPE,KEY_Escape);
	KeyMapVirtualToName.Set(SDLK_SPACE,KEY_SpaceBar);
	KeyMapVirtualToName.Set(SDLK_PAGEUP,KEY_PageUp);
	KeyMapVirtualToName.Set(SDLK_PAGEDOWN,KEY_PageDown);
	KeyMapVirtualToName.Set(SDLK_END,KEY_End);
	KeyMapVirtualToName.Set(SDLK_HOME,KEY_Home);

	KeyMapVirtualToName.Set(SDLK_LEFT,KEY_Left);
	KeyMapVirtualToName.Set(SDLK_UP,KEY_Up);
	KeyMapVirtualToName.Set(SDLK_RIGHT,KEY_Right);
	KeyMapVirtualToName.Set(SDLK_DOWN,KEY_Down);

	KeyMapVirtualToName.Set(SDLK_INSERT,KEY_Insert);
	KeyMapVirtualToName.Set(SDLK_DELETE,KEY_Delete);

	KeyMapVirtualToName.Set(SDLK_0,KEY_Zero);
	KeyMapVirtualToName.Set(SDLK_1,KEY_One);
	KeyMapVirtualToName.Set(SDLK_2,KEY_Two);
	KeyMapVirtualToName.Set(SDLK_3,KEY_Three);
	KeyMapVirtualToName.Set(SDLK_4,KEY_Four);
	KeyMapVirtualToName.Set(SDLK_5,KEY_Five);
	KeyMapVirtualToName.Set(SDLK_6,KEY_Six);
	KeyMapVirtualToName.Set(SDLK_7,KEY_Seven);
	KeyMapVirtualToName.Set(SDLK_8,KEY_Eight);
	KeyMapVirtualToName.Set(SDLK_9,KEY_Nine);

	KeyMapVirtualToName.Set(SDLK_a,KEY_A);
	KeyMapVirtualToName.Set(SDLK_b,KEY_B);
	KeyMapVirtualToName.Set(SDLK_c,KEY_C);
	KeyMapVirtualToName.Set(SDLK_d,KEY_D);
	KeyMapVirtualToName.Set(SDLK_e,KEY_E);
	KeyMapVirtualToName.Set(SDLK_f,KEY_F);
	KeyMapVirtualToName.Set(SDLK_g,KEY_G);
	KeyMapVirtualToName.Set(SDLK_h,KEY_H);
	KeyMapVirtualToName.Set(SDLK_i,KEY_I);
	KeyMapVirtualToName.Set(SDLK_j,KEY_J);
	KeyMapVirtualToName.Set(SDLK_k,KEY_K);
	KeyMapVirtualToName.Set(SDLK_l,KEY_L);
	KeyMapVirtualToName.Set(SDLK_m,KEY_M);
	KeyMapVirtualToName.Set(SDLK_n,KEY_N);
	KeyMapVirtualToName.Set(SDLK_o,KEY_O);
	KeyMapVirtualToName.Set(SDLK_p,KEY_P);
	KeyMapVirtualToName.Set(SDLK_q,KEY_Q);
	KeyMapVirtualToName.Set(SDLK_r,KEY_R);
	KeyMapVirtualToName.Set(SDLK_s,KEY_S);
	KeyMapVirtualToName.Set(SDLK_t,KEY_T);
	KeyMapVirtualToName.Set(SDLK_u,KEY_U);
	KeyMapVirtualToName.Set(SDLK_v,KEY_V);
	KeyMapVirtualToName.Set(SDLK_w,KEY_W);
	KeyMapVirtualToName.Set(SDLK_x,KEY_X);
	KeyMapVirtualToName.Set(SDLK_y,KEY_Y);
	KeyMapVirtualToName.Set(SDLK_z,KEY_Z);

	KeyMapVirtualToName.Set(SDLK_KP0,KEY_NumPadZero);
	KeyMapVirtualToName.Set(SDLK_KP1,KEY_NumPadOne);
	KeyMapVirtualToName.Set(SDLK_KP2,KEY_NumPadTwo);
	KeyMapVirtualToName.Set(SDLK_KP3,KEY_NumPadThree);
	KeyMapVirtualToName.Set(SDLK_KP4,KEY_NumPadFour);
	KeyMapVirtualToName.Set(SDLK_KP5,KEY_NumPadFive);
	KeyMapVirtualToName.Set(SDLK_KP6,KEY_NumPadSix);
	KeyMapVirtualToName.Set(SDLK_KP7,KEY_NumPadSeven);
	KeyMapVirtualToName.Set(SDLK_KP8,KEY_NumPadEight);
	KeyMapVirtualToName.Set(SDLK_KP9,KEY_NumPadNine);

	KeyMapVirtualToName.Set(SDLK_KP_MULTIPLY,KEY_Multiply);
	KeyMapVirtualToName.Set(SDLK_KP_PLUS,KEY_Add);
	KeyMapVirtualToName.Set(SDLK_KP_MINUS,KEY_Subtract);
	KeyMapVirtualToName.Set(SDLK_KP_PERIOD,KEY_Decimal);
	KeyMapVirtualToName.Set(SDLK_KP_DIVIDE,KEY_Divide);

	KeyMapVirtualToName.Set(SDLK_F1,KEY_F1);
	KeyMapVirtualToName.Set(SDLK_F2,KEY_F2);
	KeyMapVirtualToName.Set(SDLK_F3,KEY_F3);
	KeyMapVirtualToName.Set(SDLK_F4,KEY_F4);
	KeyMapVirtualToName.Set(SDLK_F5,KEY_F5);
	KeyMapVirtualToName.Set(SDLK_F6,KEY_F6);
	KeyMapVirtualToName.Set(SDLK_F7,KEY_F7);
	KeyMapVirtualToName.Set(SDLK_F8,KEY_F8);
	KeyMapVirtualToName.Set(SDLK_F9,KEY_F9);
	KeyMapVirtualToName.Set(SDLK_F10,KEY_F10);
	KeyMapVirtualToName.Set(SDLK_F11,KEY_F11);
	KeyMapVirtualToName.Set(SDLK_F12,KEY_F12);

	KeyMapVirtualToName.Set(SDLK_NUMLOCK,KEY_NumLock);

	KeyMapVirtualToName.Set(SDLK_SCROLLOCK,KEY_ScrollLock);

	KeyMapVirtualToName.Set(SDLK_LSHIFT,KEY_LeftShift);
	KeyMapVirtualToName.Set(SDLK_RSHIFT,KEY_RightShift);
	KeyMapVirtualToName.Set(SDLK_LCTRL,KEY_LeftControl);
	KeyMapVirtualToName.Set(SDLK_RCTRL,KEY_RightControl);
	KeyMapVirtualToName.Set(SDLK_LALT,KEY_LeftAlt);
	KeyMapVirtualToName.Set(SDLK_RALT,KEY_RightAlt);

	STUBBED("More keymaps");
#if 0  // !!! FIXME
	KeyMapVirtualToName.Set(SDLK_OEM_1,KEY_Semicolon);
	KeyMapVirtualToName.Set(SDLK_OEM_PLUS,KEY_Equals);
	KeyMapVirtualToName.Set(SDLK_OEM_COMMA,KEY_Comma);
	KeyMapVirtualToName.Set(SDLK_OEM_MINUS,KEY_Underscore);
	KeyMapVirtualToName.Set(SDLK_OEM_PERIOD,KEY_Period);
	KeyMapVirtualToName.Set(SDLK_OEM_2,KEY_Slash);
	KeyMapVirtualToName.Set(SDLK_OEM_3,KEY_Tilde);
	KeyMapVirtualToName.Set(SDLK_OEM_4,KEY_LeftBracket);
	KeyMapVirtualToName.Set(SDLK_OEM_5,KEY_Backslash);
	KeyMapVirtualToName.Set(SDLK_OEM_6,KEY_RightBracket);
	KeyMapVirtualToName.Set(SDLK_OEM_7,KEY_Quote);
#endif

	for(UINT KeyIndexInt = 0; KeyIndexInt < 256; KeyIndexInt++)
	{
		const SDLKey KeyIndex = (SDLKey) KeyIndexInt;
		if(KeyMapVirtualToName.Find(KeyIndex))
		{
			KeyMapNameToVirtual.Set(KeyMapVirtualToName.FindRef(KeyIndex),KeyIndex);
		}
	}

	// set up the Windows joystick mappings
	PS2ToXboxControllerMapping[0] = 3;		// triangle
	PS2ToXboxControllerMapping[1] = 1;		// circle
	PS2ToXboxControllerMapping[2] = 0;		// cross
	PS2ToXboxControllerMapping[3] = 2;		// square
	PS2ToXboxControllerMapping[4] = 10;		// L2
	PS2ToXboxControllerMapping[5] = 11;		// R2
	PS2ToXboxControllerMapping[6] = 4;		// L1 
	PS2ToXboxControllerMapping[7] = 5;		// R1
	PS2ToXboxControllerMapping[8] = 7;		// start
	PS2ToXboxControllerMapping[9] = 6;		// select
	PS2ToXboxControllerMapping[10] = 8;		// Left stick push
	PS2ToXboxControllerMapping[11] = 9;		// Righ stick down
	PS2ToXboxControllerMapping[12] = 12;
	PS2ToXboxControllerMapping[13] = 13;
	PS2ToXboxControllerMapping[14] = 14;
	PS2ToXboxControllerMapping[15] = 15;

	// Support X360 Controller on PC
	X360ToXboxControllerMapping[0] = 0;		// A
	X360ToXboxControllerMapping[1] = 1;		// B
	X360ToXboxControllerMapping[2] = 2;		// X
	X360ToXboxControllerMapping[3] = 3;		// Y
	X360ToXboxControllerMapping[4] = 4;		// L1
	X360ToXboxControllerMapping[5] = 5;		// R1
	X360ToXboxControllerMapping[6] = 7;		// Back 
	X360ToXboxControllerMapping[7] = 6;		// Start
	X360ToXboxControllerMapping[8] = 8;		// Left thumbstick
	X360ToXboxControllerMapping[9] = 9;		// Right thumbstick
	X360ToXboxControllerMapping[10] = 10;	// L2
	X360ToXboxControllerMapping[11] = 11;	// R2
	X360ToXboxControllerMapping[12] = 12;	// Dpad up
	X360ToXboxControllerMapping[13] = 13;	// Dpad down
	X360ToXboxControllerMapping[14] = 14;	// Dpad left
	X360ToXboxControllerMapping[15] = 15;	// Dpad right

	JoyNames[0] = KEY_XboxTypeS_A;
	JoyNames[1] = KEY_XboxTypeS_B;
	JoyNames[2] = KEY_XboxTypeS_X;
	JoyNames[3] = KEY_XboxTypeS_Y;
	JoyNames[4] = KEY_XboxTypeS_LeftShoulder;
	JoyNames[5] = KEY_XboxTypeS_RightShoulder;
	JoyNames[6] = KEY_XboxTypeS_Start;
	JoyNames[7] = KEY_XboxTypeS_Back;
	JoyNames[8] = KEY_XboxTypeS_LeftThumbstick;
	JoyNames[9] = KEY_XboxTypeS_RightThumbstick;
	JoyNames[10] = KEY_XboxTypeS_LeftTrigger;
	JoyNames[11] = KEY_XboxTypeS_RightTrigger;
	JoyNames[12] = KEY_XboxTypeS_DPad_Up;
	JoyNames[13] = KEY_XboxTypeS_DPad_Down;
	JoyNames[14] = KEY_XboxTypeS_DPad_Left;
	JoyNames[15] = KEY_XboxTypeS_DPad_Right;

	AudioDevice				= NULL;
	ProcessWindowsMessages	= TRUE;
}

//
// Static init.
//
void USDLClient::StaticConstructor()
{
	new(GetClass(),TEXT("AudioDeviceClass"),     RF_Public)UClassProperty(CPP_PROPERTY(AudioDeviceClass),    TEXT("Audio"),    CPF_Config,UAudioDevice::StaticClass());

	UClass* TheClass = GetClass();
	TheClass->EmitObjectReference( STRUCT_OFFSET( USDLClient, Engine ) );
	TheClass->EmitObjectReference( STRUCT_OFFSET( USDLClient, AudioDeviceClass ) );
	TheClass->EmitObjectReference( STRUCT_OFFSET( USDLClient, AudioDevice ) );

// !!! FIXME: some stuff from UE2 that we may still want to support.
	UseJoystick = FALSE;
	MacAllowCommandQKeys = TRUE;
	MacFakeMouseButtons = TRUE;
	MacKeepAllScreensOn = TRUE;
	IgnoreUngrabbedMouse = FALSE;
	IgnoreCtrlG = FALSE;
	IgnoreAltEnter = FALSE;
	ThumbMouseButtonMapping = 6;

#if 0
	new(GetClass(),TEXT("UseJoystick"),          RF_Public)UBoolProperty(CPP_PROPERTY(UseJoystick),          TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("MacAllowCommandQKeys"),    RF_Public)UBoolProperty(CPP_PROPERTY(AllowCommandQKeys), TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("MacFakeMouseButtons"),  RF_Public)UBoolProperty(CPP_PROPERTY(MacFakeMouseButtons),  TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("MacKeepAllScreensOn"),  RF_Public)UBoolProperty(CPP_PROPERTY(MacKeepAllScreensOn),  TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("JoystickNumber"),       RF_Public)UIntProperty(CPP_PROPERTY(JoystickNumber),        TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("JoystickHatNumber"),    RF_Public)UIntProperty(CPP_PROPERTY(JoystickHatNumber),     TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("StartupFullscreen"),    RF_Public)UBoolProperty(CPP_PROPERTY(StartupFullscreen),    TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("ScaleJBX"),             RF_Public)UFloatProperty(CPP_PROPERTY(ScaleJBX),            TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("ScaleJBY"),             RF_Public)UFloatProperty(CPP_PROPERTY(ScaleJBY),            TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("IgnoreHat"),            RF_Public)UBoolProperty(CPP_PROPERTY(IgnoreHat),            TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("IgnoreUngrabbedMouse"), RF_Public)UBoolProperty(CPP_PROPERTY(IgnoreUngrabbedMouse), TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("AllowUnicodeKeys"),     RF_Public)UBoolProperty(CPP_PROPERTY(AllowUnicodeKeys),     TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("TextToSpeechFile"),     RF_Public)UStrProperty(CPP_PROPERTY(TextToSpeechFile),      TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("MacNativeTextToSpeech"),RF_Public)UBoolProperty(CPP_PROPERTY(MacNativeTextToSpeech),TEXT("Display"),  CPF_Config );
#endif

}


// This in an atexit() function, just in case. This probably shouldn't be needed,
//  since legitimate shutdown and signal handlers should all eventually call
//  SDL_Quit(), but we want to absolutely make sure the video subsystem shuts
//  down, so X11 users don't get their mouse or vidmode locked, which would be
//  problematic.
void USDLClient::UnrealSDLAtExitHandler(void)
{
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}


//
// Initialize the platform-specific viewport manager subsystem.
// Must be called after the Unreal object manager has been initialized.
// Must be called before any viewports are created.
//

/** Resource ID of icon to use for Window */
extern INT GGameIcon;

static void SetEnvironmentVariable(const char *EnvrVar, const char *EnvrVarValue)
{
	if (getenv(EnvrVar) != NULL)
	{
		debugf( NAME_Warning, TEXT("We are overriding environment variable '%s' to '%s'"),
		        UTF8_TO_TCHAR(EnvrVar), UTF8_TO_TCHAR(EnvrVarValue) );
	}
	setenv(EnvrVar, EnvrVarValue, 1);
}


void USDLClient::Init( UEngine* InEngine )
{
	Engine = InEngine;

	debugf( NAME_Init, TEXT("Initializing SDL client..."));

	SDL_Quit();  // just in case a splash screen existed...

	if (!MacFakeMouseButtons)
	{
		SetEnvironmentVariable("SDL_HAS3BUTTONMOUSE", "1");
	}

	if (MacKeepAllScreensOn)
	{
		SetEnvironmentVariable("SDL_SINGLEDISPLAY", "1");
	}

	if (SDL_Init(SDL_INIT_VIDEO) == -1)
	{
		appErrorf(TEXT("SDL_Init(SDL_INIT_VIDEO) failed: %s"), UTF8_TO_TCHAR(SDL_GetError()));
	}

	atexit(USDLClient::UnrealSDLAtExitHandler);

	const SDL_version *LinkedSDLVersion = SDL_Linked_Version();
	SDL_version CompiledSDLVersion;
	SDL_VERSION(&CompiledSDLVersion);
	debugf( NAME_Init, TEXT("Compiled against SDL v%d.%d.%d and linked against SDL v%d.%d.%d"),
	        (int) CompiledSDLVersion.major, (int) CompiledSDLVersion.minor, (int) CompiledSDLVersion.patch,
	        (int) LinkedSDLVersion->major, (int) LinkedSDLVersion->minor, (int) LinkedSDLVersion->patch );

	// Stop people that swap out the SDL we provide with something obsolete.
	//  We need at least 1.2.10, since it adds fields to SDL_GetVideoInfo(), but let's force a recent stable release.
	const INT LinkedSDLVersionInt = SDL_VERSIONNUM((INT) LinkedSDLVersion->major, (INT) LinkedSDLVersion->minor, (INT) LinkedSDLVersion->patch);
	if (LinkedSDLVersionInt < SDL_VERSIONNUM(1, 2, 11))
	{
		SDL_Quit();
		appErrorf(TEXT("Your SDL installation is too old. You must be using 1.2.11 or later."));
	}

	// Initialize the audio device.
	if( GEngine->bUseSound )
	{
		AudioDevice = ConstructObject<UAudioDevice>( AudioDeviceClass );
		if( !AudioDevice->Init() )
		{
			AudioDevice = NULL;
		}
	}

	if (UseJoystick)
	{
		if (SDL_Init(SDL_INIT_JOYSTICK) == -1)
		{
			debugf( NAME_Warning, TEXT("SDL_Init(SDL_INIT_JOYSTICK) failed: %s"), UTF8_TO_TCHAR(SDL_GetError()));
			debugf( NAME_Warning, TEXT("Disabling joystick support."));
			UseJoystick = FALSE;
		}
	}

	if (UseJoystick)
	{
		STUBBED("joystick init");
#if 0
		// Pre-create 4 joysticks for XInput controllers.
		for ( INT JoystickIndex=0; JoystickIndex < 4; ++JoystickIndex )
		{
			FJoystickInfo *JoystickInfo = new(Joysticks) FJoystickInfo;
			appMemzero( JoystickInfo, sizeof(*JoystickInfo) );
			JoystickInfo->ControllerId = JoystickIndex;
			JoystickInfo->JoystickType = JOYSTICK_X360;
		}

		DirectInput8->EnumDevices( DI8DEVCLASS_GAMECTRL, EnumJoystickChangesCallback, NULL, DIEDFL_ATTACHEDONLY );
#endif
	}

	// Success.
	debugf( NAME_Init, TEXT("SDL client initialized") );
}

//
//	USDLClient::Serialize - Make sure objects the client reference aren't garbage collected.
//
void USDLClient::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	Ar << Engine << AudioDeviceClass << AudioDevice;
}

//
//	USDLClient::Destroy - Shut down the platform-specific viewport manager subsystem.
//
void USDLClient::FinishDestroy()
{
	if ( !HasAnyFlags(RF_ClassDefaultObject) )
	{
		if( GFullScreenMovie )
		{
			// force movie playback to stop
			GFullScreenMovie->GameThreadStopMovie(0,FALSE,TRUE);
		}

		// Close all viewports.
		for(INT ViewportIndex = 0;ViewportIndex < Viewports.Num();ViewportIndex++)
		{
			Viewports(ViewportIndex)->Destroy();
			delete Viewports(ViewportIndex);
		}
		Viewports.Empty();

		STUBBED("joystick deinit");
#if 0
		for(INT JoystickIndex = 0;JoystickIndex < Joysticks.Num();JoystickIndex++)
		{
			SAFE_RELEASE( Joysticks(JoystickIndex).DirectInput8Joystick );
		}
		Joysticks.Empty();

		SAFE_RELEASE( DirectInput8Mouse );
		SAFE_RELEASE( DirectInput8 );
#endif

		SDL_Quit();

		debugf( NAME_Exit, TEXT("SDL client shut down") );
	}
	Super::FinishDestroy();
}

//
// Failsafe routine to shut down viewport manager subsystem
// after an error has occured. Not guarded.
//
void USDLClient::ShutdownAfterError()
{
	debugf( NAME_Exit, TEXT("Executing USDLClient::ShutdownAfterError") );

	SDL_WM_GrabInput(SDL_GRAB_OFF);
	SDL_ShowCursor(1);

	for(UINT ViewportIndex = 0;ViewportIndex < (UINT)Viewports.Num();ViewportIndex++)
		Viewports(ViewportIndex)->ShutdownAfterError();

	SDL_Quit();

	Super::ShutdownAfterError();
}

//
//	USDLClient::Tick - Perform timer-tick processing on all visible viewports.
//
void USDLClient::Tick( FLOAT DeltaTime )
{
	{
		SCOPE_CYCLE_COUNTER(STAT_InputTime);

		// Process input.
		for(UINT ViewportIndex = 0;ViewportIndex < (UINT)Viewports.Num();ViewportIndex++)
		{
			GCallbackEvent->Send( CALLBACK_PreWindowsMessage, Viewports(ViewportIndex), 0 );
			Viewports(ViewportIndex)->ProcessInput( DeltaTime );
			GCallbackEvent->Send( CALLBACK_PostWindowsMessage, Viewports(ViewportIndex), 0 );
		}
	}

	// Cleanup viewports that have been destroyed.
	for(INT ViewportIndex = 0;ViewportIndex < Viewports.Num();ViewportIndex++)
	{
		if(!Viewports(ViewportIndex)->GetWindow())
		{
			delete Viewports(ViewportIndex);
			Viewports.Remove(ViewportIndex--);
		}
	}

	// Scan for gamepad removal/insertion
	// NOTE: This is commented out because EnumDevices leaks handles like crazy. :(
	{
		// Detect unplugged gamepads.
		//INT NumJoysticks = Joysticks.Num();
		//for ( INT JoystickIndex=JOYSTICK_NUM_XINPUT_CONTROLLERS; JoystickIndex < NumJoysticks; ++JoystickIndex )
		//{
		//	FJoystickInfo &JoystickInfo = Joysticks(JoystickIndex);
		//	HRESULT DeviceStatus = DirectInput8->GetDeviceStatus( JoystickInfo.DeviceGUID );
		//	if ( JoystickInfo.DirectInput8Joystick && DeviceStatus != DI_OK )	// DI_NOTATTACHED
		//	{
		//		SAFE_RELEASE( JoystickInfo.DirectInput8Joystick );
		//		appMemzero( &JoystickInfo, sizeof(JoystickInfo) );
		//	}
		//}

		//// Check for new gamepads.
		//DirectInput8->EnumDevices( DI8DEVCLASS_GAMECTRL, EnumJoystickChangesCallback, NULL, DIEDFL_ATTACHEDONLY );
	}
}

/** Function to immediately stop any force feedback vibration that might be going on this frame. */
void USDLClient::ForceClearForceFeedback()
{
	for(UINT ViewportIndex = 0;ViewportIndex < (UINT)Viewports.Num();ViewportIndex++)
	{
		if(Viewports(ViewportIndex) && Viewports(ViewportIndex)->GetClient())
		{
			for(INT JoystickIndex = 0; JoystickIndex < USDLClient::Joysticks.Num(); JoystickIndex++)
			{
				UForceFeedbackManager* Manager = Viewports(ViewportIndex)->GetClient()->GetForceFeedbackManager(JoystickIndex);
				if(Manager)
				{
					Manager->ForceClearWaveformData(JoystickIndex);
				}
			}
		}
	}
}

//
//	USDLClient::CreateViewport
//
FViewportFrame* USDLClient::CreateViewportFrame(FViewportClient* ViewportClient,const TCHAR* InName,UINT SizeX,UINT SizeY,UBOOL Fullscreen)
{
	return new FSDLViewport(this,ViewportClient,InName,SizeX,SizeY,Fullscreen);
}

//
//	USDLClient::CreateWindowChildViewport
//
FViewport* USDLClient::CreateWindowChildViewport(FViewportClient* ViewportClient,void* ParentWindow,UINT SizeX,UINT SizeY,INT InPosX,INT InPosY)
{
	check(ParentWindow == NULL);
	return new FSDLViewport(this,ViewportClient,TEXT(""),SizeX,SizeY,0,InPosX,InPosY);
}

//
//	USDLClient::CloseViewport
//
void USDLClient::CloseViewport(FViewport* Viewport)
{
	// Shutdown any rumbling.
	ForceClearForceFeedback();

	FSDLViewport* SDLViewport = (FSDLViewport*)Viewport;
	SDLViewport->Destroy();
}

/**
 * Retrieves the name of the key mapped to the specified character code.
 *
 * @param	KeyCode	the key code to get the name for; should be the key's ANSI value
 */
FName USDLClient::GetVirtualKeyName( INT KeyCode ) const
{
	if ( KeyCode < 255 )
	{
		const FName* VirtualName = KeyMapVirtualToName.Find((SDLKey)KeyCode);
		if ( VirtualName != NULL )
		{
			return *VirtualName;
		}
	}

	return NAME_None;
}

//
//	Static variables.
//
TArray<FSDLViewport*>		USDLClient::Viewports;
TArray<FJoystickInfo> 		USDLClient::Joysticks;

// end of SDLClient.cpp ...

