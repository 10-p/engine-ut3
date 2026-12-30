/*=============================================================================
	SDL2Client.cpp: USDL2Client code.
=============================================================================*/

#include "SDL2Drv.h"
#include "EngineAudioDeviceClasses.h"
#include "NullAudio.h"
#if _WINDOWS
#include "SDL_syswm.h"
#endif

/** The renderer's hook (RenderingThread.cpp). */
extern void (*GRHIWindowSystemClosing)();

/** The system's handle of an SDL window, for a renderer that needs one (Direct3D). */
static void* SDL2GetNativeWindowHandle( void* Window )
{
#if _WINDOWS
	SDL_SysWMinfo Info;
	SDL_VERSION(&Info.version);
	if( Window && SDL_GetWindowWMInfo((SDL_Window*)Window,&Info) )
	{
		return Info.info.win.window;
	}
#endif
	return Window;
}

#if !_WINDOWS
/*-----------------------------------------------------------------------------
	The clipboard, for Core's appClipboardCopy and appClipboardPaste (UnUnix.cpp).
-----------------------------------------------------------------------------*/

#if PLATFORM_WEB
#include <pthread.h>
#include <emscripten/em_asm.h>

/** The most characters one paste types (engine-uc2's PASTE_MAX_CHARACTERS). */
#define SDL2_PASTE_MAX_CHARACTERS 1024

// SDL2Paste.js: the page's paste events go to Callback on Thread with the pasted text (UTF-8, NUL-terminated), cut
// to what MaxChars typed characters can need.
extern "C" void ut3_web_listen_paste( bool (*Callback)( int EventType, void* Text, void* UserData ), pthread_t Thread, int MaxChars );

// The text of each paste the page handed over since the last Tick. Only this thread touches it: the page's pastes
// arrive on it through Emscripten's proxying queue, as its key events do.
static TArray<FString> GWebPastes;

static bool WebPasteArrived( int EventType, void* Text, void* UserData )
{
	new(GWebPastes) FString( UTF8_TO_TCHAR((const char*)Text) );
	return 0;
}
#endif

static void SDL2ClipboardCopy( const TCHAR* Str )
{
#if PLATFORM_WEB
	// The page's clipboard takes text on the page's thread, and only soon after a key or a click there.
	MAIN_THREAD_EM_ASM({
		if (typeof navigator !== 'undefined' && navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(UTF8ToString($0)).catch(function () {});
	}, (const char*)TCHAR_TO_UTF8(Str));
#else
	SDL_SetClipboardText( TCHAR_TO_UTF8(Str) );
#endif
}

static FString SDL2ClipboardPaste()
{
#if PLATFORM_WEB
	// A page cannot read the clipboard when asked: what is pasted comes with the page's paste event (Tick).
	return FString();
#else
	char* Text = SDL_GetClipboardText();
	const FString Result = UTF8_TO_TCHAR(Text ? Text : "");
	SDL_free( Text );
	return Result;
#endif
}
#endif

/*-----------------------------------------------------------------------------
	Class implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(USDL2Client);

//
//	Static variables.
//
TArray<FSDL2Viewport*>		USDL2Client::Viewports;
UBOOL						USDL2Client::bNoDisplay = FALSE;
UBOOL						USDL2Client::bBorderlessFullscreen = TRUE;
QWORD						GSDL2ClientTicks = 0;

/*-----------------------------------------------------------------------------
	USDL2Client implementation.
-----------------------------------------------------------------------------*/

//
// USDL2Client constructor.
//
USDL2Client::USDL2Client()
{
	// The key names follow the character a key produces, as Windows virtual keys do.
	KeyMapVirtualToName.Set(SDLK_BACKSPACE,KEY_BackSpace);
	KeyMapVirtualToName.Set(SDLK_TAB,KEY_Tab);
	KeyMapVirtualToName.Set(SDLK_RETURN,KEY_Enter);
	KeyMapVirtualToName.Set(SDLK_KP_ENTER,KEY_Enter);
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

	KeyMapVirtualToName.Set(SDLK_KP_0,KEY_NumPadZero);
	KeyMapVirtualToName.Set(SDLK_KP_1,KEY_NumPadOne);
	KeyMapVirtualToName.Set(SDLK_KP_2,KEY_NumPadTwo);
	KeyMapVirtualToName.Set(SDLK_KP_3,KEY_NumPadThree);
	KeyMapVirtualToName.Set(SDLK_KP_4,KEY_NumPadFour);
	KeyMapVirtualToName.Set(SDLK_KP_5,KEY_NumPadFive);
	KeyMapVirtualToName.Set(SDLK_KP_6,KEY_NumPadSix);
	KeyMapVirtualToName.Set(SDLK_KP_7,KEY_NumPadSeven);
	KeyMapVirtualToName.Set(SDLK_KP_8,KEY_NumPadEight);
	KeyMapVirtualToName.Set(SDLK_KP_9,KEY_NumPadNine);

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

	KeyMapVirtualToName.Set(SDLK_NUMLOCKCLEAR,KEY_NumLock);
	KeyMapVirtualToName.Set(SDLK_SCROLLLOCK,KEY_ScrollLock);

	KeyMapVirtualToName.Set(SDLK_LSHIFT,KEY_LeftShift);
	KeyMapVirtualToName.Set(SDLK_RSHIFT,KEY_RightShift);
	KeyMapVirtualToName.Set(SDLK_LCTRL,KEY_LeftControl);
	KeyMapVirtualToName.Set(SDLK_RCTRL,KEY_RightControl);
	KeyMapVirtualToName.Set(SDLK_LALT,KEY_LeftAlt);
	KeyMapVirtualToName.Set(SDLK_RALT,KEY_RightAlt);

	KeyMapVirtualToName.Set(SDLK_SEMICOLON,KEY_Semicolon);
	KeyMapVirtualToName.Set(SDLK_EQUALS,KEY_Equals);
	KeyMapVirtualToName.Set(SDLK_COMMA,KEY_Comma);
	KeyMapVirtualToName.Set(SDLK_MINUS,KEY_Underscore);
	KeyMapVirtualToName.Set(SDLK_PERIOD,KEY_Period);
	KeyMapVirtualToName.Set(SDLK_SLASH,KEY_Slash);
	KeyMapVirtualToName.Set(SDLK_BACKQUOTE,KEY_Tilde);
	KeyMapVirtualToName.Set(SDLK_LEFTBRACKET,KEY_LeftBracket);
	KeyMapVirtualToName.Set(SDLK_BACKSLASH,KEY_Backslash);
	KeyMapVirtualToName.Set(SDLK_RIGHTBRACKET,KEY_RightBracket);
	KeyMapVirtualToName.Set(SDLK_QUOTE,KEY_Quote);
#if PLATFORM_ANDROID
	// The system's Back (trapped: SDL_HINT_ANDROID_TRAP_BACK_BUTTON) is Escape, back in the menus (engine-uc2's).
	KeyMapVirtualToName.Set(SDLK_AC_BACK,KEY_Escape);
#endif

	for( TMap<INT,FName>::TConstIterator It(KeyMapVirtualToName); It; ++It )
	{
		if( !KeyMapNameToVirtual.Find(It.Value()) )
		{
			KeyMapNameToVirtual.Set(It.Value(),It.Key());
		}
	}

	AudioDevice				= NULL;
	ProcessWindowsMessages	= TRUE;
}

//
// Static init.
//
void USDL2Client::StaticConstructor()
{
	new(GetClass(),TEXT("AudioDeviceClass")	,RF_Public)UClassProperty(CPP_PROPERTY(AudioDeviceClass)	,TEXT("Audio")	,CPF_Config,UAudioDevice::StaticClass());

	UClass* TheClass = GetClass();
	TheClass->EmitObjectReference( STRUCT_OFFSET( USDL2Client, Engine ) );
	TheClass->EmitObjectReference( STRUCT_OFFSET( USDL2Client, AudioDeviceClass ) );
	TheClass->EmitObjectReference( STRUCT_OFFSET( USDL2Client, AudioDevice ) );
}

//
// Initialize the platform-specific viewport manager subsystem.
// Must be called after the Unreal object manager has been initialized.
// Must be called before any viewports are created.
//
/** Whether the second press of a double click is a double click (as the Windows client's window class: not in the game). */
UBOOL GSDL2DoubleClicks = FALSE;
/** The X server's time of the last mouse button press read (FSDL2Viewport::IsDoubleClick); 0 where it is not known. */
DWORD GSDL2LastXPressTime = 0;
#if SDL2_CHILD_WINDOWS
extern int SDL2X11ButtonPressTime( const SDL_SysWMmsg* Message, unsigned int* OutTime );
#endif

void USDL2Client::Init( UEngine* InEngine )
{
	Engine = InEngine;
	GSDL2DoubleClicks = !GIsGame;

	debugf( NAME_Init, TEXT("Initializing SDL client...") );
	GGetNativeWindowHandle = SDL2GetNativeWindowHandle;

#if PLATFORM_UNIX && !PLATFORM_WEB
	// The editor's viewports are X11 child windows of the toolkit's (SDL2ChildWindowX11.cpp): on a Wayland
	// desktop both go through its X server.
	if( GIsEditor && !GIsUCC )
	{
		SDL_setenv("SDL_VIDEODRIVER","x11",1);
		// A click on a viewport gives it the keyboard; SDL would drop a click read within 10 ms of that focus (the
		// second press of a double click on a slow frame). Windows passes the click that activates a window on.
		SDL_SetHint( SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1" );
	}
#endif
#if PLATFORM_ANDROID
	// Landscape only, either way up: SDLActivity sets the orientation from this hint and the window's shape when the
	// window is made (engine-uc2's SDL2Client). The system's Back is a key, the game's Escape.
	SDL_SetHint( SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight" );
	SDL_SetHint( SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1" );
#endif
	if( SDL_InitSubSystem(SDL_INIT_VIDEO) != 0 )
	{
		// Without a display the game still runs on the null renderer: SDL's dummy video driver has windows nobody sees.
		const FString FirstError = UTF8_TO_TCHAR(SDL_GetError());
		SDL_setenv("SDL_VIDEODRIVER","dummy",1);
		if( SDL_InitSubSystem(SDL_INIT_VIDEO) != 0 )
		{
			appErrorf(TEXT("SDL_Init(SDL_INIT_VIDEO) failed: %s"), *FirstError);
		}
		debugf( NAME_Init, TEXT("No display (%s); using SDL's dummy video driver."), *FirstError );
	}

#if SDL2_CHILD_WINDOWS
	if( GSDL2DoubleClicks )
	{
		// (the X server's times of mouse presses, for double clicks)
		SDL_EventState( SDL_SYSWMEVENT, SDL_ENABLE );
	}
#endif
	const char* VideoDriver = SDL_GetCurrentVideoDriver();
	bNoDisplay = VideoDriver && (strcmp(VideoDriver,"dummy") == 0 || strcmp(VideoDriver,"offscreen") == 0);

	// Fullscreen is borderless unless the ini or the command line asks for exclusive fullscreen.
	bBorderlessFullscreen = TRUE;
	GConfig->GetBool( TEXT("SDL2Drv.SDL2Client"), TEXT("BorderlessFullscreen"), bBorderlessFullscreen, GEngineIni );
	if( ParseParam(appCmdLine(),TEXT("exclusivefullscreen")) )
	{
		bBorderlessFullscreen = FALSE;
	}
	else if( ParseParam(appCmdLine(),TEXT("borderless")) )
	{
		bBorderlessFullscreen = TRUE;
	}
	debugf( NAME_Init, TEXT("Fullscreen is %s"), bBorderlessFullscreen ? TEXT("borderless, at the display's resolution") : TEXT("exclusive, in a display mode of its own") );

	InitPads();
	// The on-screen pad, a virtual SDL controller (Android).
	InitTouchPad();

#if !_WINDOWS
	GUnixClipboardCopy = SDL2ClipboardCopy;
	GUnixClipboardPaste = SDL2ClipboardPaste;
#if PLATFORM_WEB
	// A paste on the page (Ctrl+V, Shift+Insert, the browser's menu) comes as the page's paste event; the Node
	// host has no page.
	if( GIsWebPage )
	{
		ut3_web_listen_paste( WebPasteArrived, pthread_self(), SDL2_PASTE_MAX_CHARACTERS );
	}
#endif
#endif

	SDL_version CompiledSDLVersion, LinkedSDLVersion;
	SDL_VERSION(&CompiledSDLVersion);
	SDL_GetVersion(&LinkedSDLVersion);
	debugf( NAME_Init, TEXT("Compiled against SDL v%d.%d.%d and linked against SDL v%d.%d.%d, video driver %s"),
		(INT) CompiledSDLVersion.major, (INT) CompiledSDLVersion.minor, (INT) CompiledSDLVersion.patch,
		(INT) LinkedSDLVersion.major, (INT) LinkedSDLVersion.minor, (INT) LinkedSDLVersion.patch,
		UTF8_TO_TCHAR(VideoDriver ? VideoDriver : "none") );

	// Initialize the audio device.
	if( GEngine->bUseSound )
	{
		// inis written for Windows name the audio device in the Windows client's section
		if( AudioDeviceClass == NULL )
		{
			FString ClassName;
			if( GConfig->GetString( TEXT("WinDrv.WindowsClient"), TEXT("AudioDeviceClass"), ClassName, GEngineIni ) )
			{
				AudioDeviceClass = StaticLoadClass( UAudioDevice::StaticClass(), NULL, *ClassName, NULL, LOAD_NoWarn|LOAD_Quiet, NULL );
			}
		}
		// The configured device, or one without output when that is not in this build or does not start.
		AudioDevice = appCreateAudioDevice( AudioDeviceClass );
	}

	// remove bulk data if no sounds were initialized
	if( !GIsEditor && GIsGame && AudioDevice == NULL )
	{
		appSoundNodeRemoveBulkData();
	}

	// Success.
	debugf( NAME_Init, TEXT("SDL client initialized") );
}

//
//	USDL2Client::Serialize - Make sure objects the client reference aren't garbage collected.
//
void USDL2Client::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	Ar << Engine << AudioDeviceClass << AudioDevice;
}

//
//	USDL2Client::FinishDestroy - Shut down the platform-specific viewport manager subsystem.
//
void USDL2Client::FinishDestroy()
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

		ExitTouchPad();
		ExitPads();
		// (SDL unloads the graphics library it loaded: the renderer lets go of it first)
		StopRenderingThread();
		if( GRHIWindowSystemClosing )
		{
			GRHIWindowSystemClosing();
		}
		SDL_QuitSubSystem(SDL_INIT_VIDEO);

		debugf( NAME_Exit, TEXT("SDL client shut down") );
	}
	Super::FinishDestroy();
}

//
// Failsafe routine to shut down viewport manager subsystem
// after an error has occured. Not guarded.
//
void USDL2Client::ShutdownAfterError()
{
	debugf( NAME_Exit, TEXT("Executing USDL2Client::ShutdownAfterError") );

	// give the mouse back before anything else
	SDL_SetRelativeMouseMode(SDL_FALSE);
	SDL_ShowCursor(SDL_ENABLE);

	for(INT ViewportIndex = 0;ViewportIndex < Viewports.Num();ViewportIndex++)
	{
		Viewports(ViewportIndex)->ShutdownAfterError();
	}

	SDL_QuitSubSystem(SDL_INIT_VIDEO);

	Super::ShutdownAfterError();
}

FSDL2Viewport* USDL2Client::FindViewport( Uint32 WindowID ) const
{
	for(INT ViewportIndex = 0;ViewportIndex < Viewports.Num();ViewportIndex++)
	{
		if( Viewports(ViewportIndex)->GetWindowID() == WindowID )
		{
			return Viewports(ViewportIndex);
		}
	}
	return NULL;
}

//
//	USDL2Client::Tick - Perform timer-tick processing on all visible viewports.
//
void USDL2Client::Tick( FLOAT DeltaTime )
{
	GSDL2ClientTicks++;
	{
		SCOPE_CYCLE_COUNTER(STAT_InputTime);

		// The on-screen pad's state, which SDL reads when it updates its joysticks in the poll below (Android).
		FeedTouchPad();

		// Hand the queued events to the viewports they belong to.
		SDL_Event Event;
		while( ProcessWindowsMessages && SDL_PollEvent(&Event) )
		{
			FSDL2Viewport* Viewport = NULL;
			switch( Event.type )
			{
				case SDL_WINDOWEVENT:		Viewport = FindViewport(Event.window.windowID); break;
				case SDL_KEYDOWN:
				case SDL_KEYUP:
					Viewport = FindViewport(Event.key.windowID);
					if( Viewport == NULL && SDL_GetMouseFocus() )
					{
						// (a key that came to a child viewport's window, which never has the window system's focus)
						Viewport = FindViewport(SDL_GetWindowID(SDL_GetMouseFocus()));
						if( Viewport && !Viewport->IsChildWindow() )
						{
							Viewport = NULL;
						}
					}
					break;
				case SDL_TEXTINPUT:			Viewport = FindViewport(Event.text.windowID); break;
				case SDL_MOUSEMOTION:		Viewport = FindViewport(Event.motion.windowID); break;
				case SDL_MOUSEBUTTONDOWN:
				case SDL_MOUSEBUTTONUP:		Viewport = FindViewport(Event.button.windowID); break;
				case SDL_MOUSEWHEEL:		Viewport = FindViewport(Event.wheel.windowID); break;
				case SDL_QUIT:				Viewport = Viewports.Num() ? Viewports(0) : NULL; break;
				case SDL_CONTROLLERDEVICEADDED:		PadAdded( Event.cdevice.which ); break;
				case SDL_CONTROLLERDEVICEREMOVED:	PadRemoved( Event.cdevice.which ); break;
				// (Android: SDL sends these from the poll itself, on this thread)
				case SDL_APP_WILLENTERBACKGROUND:	EnterBackground(); break;
				case SDL_APP_DIDENTERBACKGROUND:	WaitInBackground(); break;
				case SDL_APP_DIDENTERFOREGROUND:	EnterForeground(); break;
#if SDL2_CHILD_WINDOWS
				case SDL_SYSWMEVENT:
				{
					// (SDL sends a press's X event just before the press)
					unsigned int PressTime = 0;
					if( SDL2X11ButtonPressTime( Event.syswm.msg, &PressTime ) )
					{
						GSDL2LastXPressTime = PressTime ? PressTime : 1;
					}
					break;
				}
#endif
				default:					break;
			}
			static const UBOOL bTraceInput = ParseParam(appCmdLine(),TEXT("inputtrace"));
			if( bTraceInput && Viewport == NULL && (Event.type == SDL_MOUSEBUTTONDOWN || Event.type == SDL_MOUSEBUTTONUP) )
			{
				debugf(TEXT("inputtrace: %.2f: mouse button %i %s for window %u, which is no viewport's"),appSeconds() - GStartTime,(INT)Event.button.button,Event.type == SDL_MOUSEBUTTONDOWN ? TEXT("down") : TEXT("up"),(UINT)Event.button.windowID);
			}
			if( Viewport )
			{
				Viewport->HandleEvent( Event );
			}
		}
#if PLATFORM_WEB
		// The page's pastes, after the key events that came before them (the Ctrl+V of a paste among them): typed
		// into whatever takes typing, control characters left out.
		for( INT PasteIndex=0; PasteIndex<GWebPastes.Num(); PasteIndex++ )
		{
			FViewportClient* PasteClient = Viewports.Num() ? Viewports(0)->GetClient() : NULL;
			const FString& Text = GWebPastes(PasteIndex);
			INT Typed = 0;
			for( INT CharIndex=0; CharIndex<Text.Len() && Typed<SDL2_PASTE_MAX_CHARACTERS && PasteClient; CharIndex++ )
			{
				if( Text[CharIndex] >= 32 && Text[CharIndex] != 127 )
				{
					PasteClient->InputChar( Viewports(0), 0, Text[CharIndex] );
					Typed++;
				}
			}
			debugf( NAME_Input, TEXT("SDL2 client: the page's paste, %i characters typed"), Typed );
		}
		GWebPastes.Empty();
#endif

		// What the on-screen pad shows (Android), the screen keyboard, and gyro aiming before the world's tick.
		PublishTouchPadState();
		UpdateTextInput();
		ApplyGyro( DeltaTime );

		// Update the viewports and process their input.
		for(INT ViewportIndex = 0;ViewportIndex < Viewports.Num();ViewportIndex++)
		{
			Viewports(ViewportIndex)->Tick( DeltaTime );
			Viewports(ViewportIndex)->ProcessInput( DeltaTime );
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
}

//
//	USDL2Client::CreateViewportFrame
//
FViewportFrame* USDL2Client::CreateViewportFrame(FViewportClient* ViewportClient,const TCHAR* InName,UINT SizeX,UINT SizeY,UBOOL Fullscreen)
{
	return new FSDL2Viewport(this,ViewportClient,InName,SizeX,SizeY,Fullscreen);
}

//
//	USDL2Client::CreateWindowChildViewport
//
FViewport* USDL2Client::CreateWindowChildViewport(FViewportClient* ViewportClient,void* ParentWindow,UINT SizeX,UINT SizeY,INT InPosX,INT InPosY)
{
	return new FSDL2Viewport(this,ViewportClient,TEXT(""),SizeX,SizeY,0,InPosX,InPosY,ParentWindow);
}

/** Places the window of a child viewport (FViewport::GetWindow) inside its parent's. */
void appSDL2MoveChildViewport( void* Window, INT X, INT Y, INT Width, INT Height )
{
	for(INT ViewportIndex = 0;ViewportIndex < USDL2Client::Viewports.Num();ViewportIndex++)
	{
		FSDL2Viewport* Viewport = USDL2Client::Viewports(ViewportIndex);
		if( Window && Viewport->GetWindow() == Window )
		{
			Viewport->MoveChildWindow( X, Y, Max(Width,0), Max(Height,0) );
			break;
		}
	}
}

/** The toolkit's window loses its system window (bGone) or has one again: the child viewports in it are told. */
void appSDL2ParentWindowChanged( void* ParentWindow, UBOOL bGone )
{
	for(INT ViewportIndex = 0;ViewportIndex < USDL2Client::Viewports.Num();ViewportIndex++)
	{
		FSDL2Viewport* Viewport = USDL2Client::Viewports(ViewportIndex);
		if( ParentWindow && Viewport->GetParentWindow() == ParentWindow )
		{
			Viewport->ParentWindowChanged( bGone );
		}
	}
}

/** Asked when the editor wants a viewport to have the keyboard (Win32's SetFocus on its window); in a page the view
 *  takes the page's canvas with it. */
void appSDL2FocusChildViewport( void* Window )
{
	for(INT ViewportIndex = 0;ViewportIndex < USDL2Client::Viewports.Num();ViewportIndex++)
	{
		FSDL2Viewport* Viewport = USDL2Client::Viewports(ViewportIndex);
		if( Window && Viewport->GetWindow() == Window )
		{
#if PLATFORM_WEB
			Viewport->TakePageCanvas();
#endif
			Viewport->TakeKeyboard();
			break;
		}
	}
}

#if PLATFORM_WEB
void appSDL2GiveCanvasTo( void* Window )
{
	for(INT ViewportIndex = 0;ViewportIndex < USDL2Client::Viewports.Num();ViewportIndex++)
	{
		FSDL2Viewport* Viewport = USDL2Client::Viewports(ViewportIndex);
		if( Window && Viewport->GetWindow() == Window )
		{
			Viewport->TakePageCanvas();
			break;
		}
	}
}
#endif

#if SDL2_CHILD_WINDOWS
extern int SDL2X11SetInputFocus( unsigned long Window );
#endif
extern UBOOL GSDL2ChildViewportHasKeyboard;

/** A window of the toolkit was clicked: a child viewport that has the keyboard gives it to that window's top level. */
void appSDL2ToolkitClicked( void* TopLevelWindow )
{
	static const UBOOL bTraceInput = ParseParam(appCmdLine(),TEXT("inputtrace"));
	if( bTraceInput )
	{
		debugf(TEXT("inputtrace: %.2f: a window of the toolkit was clicked (a viewport %s the keyboard)"),appSeconds() - GStartTime,GSDL2ChildViewportHasKeyboard ? TEXT("had") : TEXT("did not have"));
	}
#if SDL2_CHILD_WINDOWS
	if( GSDL2ChildViewportHasKeyboard && TopLevelWindow && SDL2X11SetInputFocus( (unsigned long)(PTRINT)TopLevelWindow ) )
	{
		GSDL2ChildViewportHasKeyboard = FALSE;
	}
#endif
}

#if SDL2_CHILD_WINDOWS
extern int SDL2X11HandPointerToToolkit( SDL_Window* Window, unsigned int ButtonMask );
#endif

/**
 * A toolkit menu is about to open from a press in a viewport (the editor's menus that open as the button goes
 * down): the viewport's window holds the pointer while the button is down, which the menu needs.
 */
void appSDL2HandPointerToToolkit()
{
#if SDL2_CHILD_WINDOWS
	SDL_Window* MouseWindow = SDL_GetMouseFocus();
	const Uint32 Buttons = SDL_GetMouseState( NULL, NULL );
	if( MouseWindow && Buttons )
	{
		SDL_CaptureMouse( SDL_FALSE );
		SDL2X11HandPointerToToolkit( MouseWindow, Buttons );
	}
#endif
}

//
//	USDL2Client::CloseViewport
//
void USDL2Client::CloseViewport(FViewport* Viewport)
{
	FSDL2Viewport* SDLViewport = (FSDL2Viewport*)Viewport;
	SDLViewport->Destroy();
}

/**
 * Retrieves the name of the key mapped to the specified character code.
 *
 * @param	KeyCode	the key code to get the name for; should be the key's ANSI value
 */
FName USDL2Client::GetVirtualKeyName( INT KeyCode ) const
{
	if ( KeyCode < 255 )
	{
		// SDL names letter keys by their lower case character
		if( KeyCode >= 'A' && KeyCode <= 'Z' )
		{
			KeyCode += 'a' - 'A';
		}
		const FName* VirtualName = KeyMapVirtualToName.Find(KeyCode);
		if ( VirtualName != NULL )
		{
			return *VirtualName;
		}
	}

	return NAME_None;
}
