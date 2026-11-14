/*=============================================================================
	SDL2Viewport.cpp: FSDL2Viewport code.
=============================================================================*/

#ifdef __EMSCRIPTEN__
#include <emscripten.h>			// (before the engine's headers: they define clock() as a macro)
#include <emscripten/html5.h>
#endif
#include "SDL2Drv.h"
#include "EngineUserInterfaceClasses.h"

#if PLATFORM_WEB
/**
 * The size of the page's canvas in device pixels: its CSS box, which is the page's business, times the device
 * pixel ratio. A frame of another size would be resampled by the browser. Both calls are answered by the
 * browser's main thread.
 */
static UBOOL WebCanvasSize( UINT& OutSizeX, UINT& OutSizeY )
{
	double CssX = 0.0, CssY = 0.0;
	if( emscripten_get_element_css_size("#canvas",&CssX,&CssY) != EMSCRIPTEN_RESULT_SUCCESS )
	{
		return FALSE;
	}
	const double Ratio = emscripten_get_device_pixel_ratio();
	const INT SizeX = (INT)(CssX * Ratio + 0.5);
	const INT SizeY = (INT)(CssY * Ratio + 0.5);
	if( SizeX < 320 || SizeY < 200 )
	{
		return FALSE;
	}
	OutSizeX = SizeX;
	OutSizeY = SizeY;
	return TRUE;
}
#endif

/** Extra SDL_WindowFlags for the windows viewports create; a renderer that needs its own kind of window sets them. */
Uint32 GSDL2WindowFlags = 0;

/** Sends the callbacks the engine expects around the handling of an input event. */
class FSDL2CallbackHelper
{
	FViewport* Viewport;
public:
	FSDL2CallbackHelper(FViewport* InViewport, UINT InMessage)
	:	Viewport( InViewport )
	{
		GCallbackEvent->Send( CALLBACK_PreWindowsMessage, Viewport, InMessage );
	}
	~FSDL2CallbackHelper()
	{
		GCallbackEvent->Send( CALLBACK_PostWindowsMessage, Viewport, 0 );
	}
};

//
//	FSDL2Viewport::FSDL2Viewport
//
FSDL2Viewport::FSDL2Viewport(USDL2Client* InClient,FViewportClient* InViewportClient,const TCHAR* InName,UINT InSizeX,UINT InSizeY,UBOOL InFullscreen,INT InPosX, INT InPosY)
	:	FViewport(InViewportClient)
	,	Client(InClient)
	,	Window(NULL)
	,	Name(InName)
	,	bPerformingSize(FALSE)
	,	bWindowFullscreen(FALSE)
	,	bWindowBorderless(FALSE)
	,	WindowedSizeX(0)
	,	WindowedSizeY(0)
	,	PendingSizeX(0)
	,	PendingSizeY(0)
	,	PendingSizeTime(0.0)
	,	WindowedPosX(SDL_WINDOWPOS_UNDEFINED)
	,	WindowedPosY(SDL_WINDOWPOS_UNDEFINED)
	,	WindowedBorderLeft(0)
	,	WindowedBorderTop(0)
	,	bCapturingMouseInput(FALSE)
	,	bCapturingJoystickInput(TRUE)
	,	bMouseLockRequested(FALSE)
	,	SystemMouseCursor(MC_Arrow)
	,	MouseX(0)
	,	MouseY(0)
	,	MouseDeltaX(0)
	,	MouseDeltaY(0)
{
	appMemzero( Cursors, sizeof(Cursors) );

	Client->Viewports.AddItem(this);

	// Creates the viewport window.
	Resize(InSizeX,InSizeY,InFullscreen,InPosX,InPosY);
}

//
//	FSDL2Viewport::Destroy
//
void FSDL2Viewport::Destroy()
{
	ViewportClient = NULL;

	// Release the viewport RHI.
	UpdateViewportRHI(TRUE,0,0,FALSE);

	// Release the mouse.
	CaptureMouse(FALSE);
	bMouseLockRequested = FALSE;
	if( Window )
	{
		if( SDL_GetRelativeMouseMode() )
		{
			SDL_SetRelativeMouseMode(SDL_FALSE);
		}
		SDL_SetWindowGrab(Window,SDL_FALSE);
	}
	SDL_ShowCursor(SDL_ENABLE);

	for( INT CursorIndex=0; CursorIndex<ARRAY_COUNT(Cursors); CursorIndex++ )
	{
		if( Cursors[CursorIndex] )
		{
			SDL_FreeCursor(Cursors[CursorIndex]);
			Cursors[CursorIndex] = NULL;
		}
	}

	// Destroy the viewport's window; the client deletes viewports without one.
	if( Window )
	{
		SDL_DestroyWindow(Window);
		Window = NULL;
	}
}

//
//	FSDL2Viewport::Resize
//
void FSDL2Viewport::Resize(UINT NewSizeX,UINT NewSizeY,UBOOL NewFullscreen,INT InPosX, INT InPosY)
{
	if( bPerformingSize )
	{
		debugf(NAME_Error,TEXT("bPerformingSize == 1, FSDL2Viewport::Resize"));
		appDebugBreak();
		return;
	}

	// This makes sure that the Play From Here window in the editor can't go fullscreen
	if (NewFullscreen && appStricmp(*Name, PLAYWORLD_VIEWPORT_NAME) == 0)
	{
		return;
	}

#if PLATFORM_WEB
	// In a page the viewport is the canvas: it has the canvas's size whatever size is asked for, it is a window
	// (fullscreen is the page's to give), and the game's own resolution stays as it is.
	UINT CanvasSizeX = 0, CanvasSizeY = 0;
	const UBOOL bCanvasSize = WebCanvasSize(CanvasSizeX,CanvasSizeY);
	if( bCanvasSize && NewSizeX && NewSizeY )
	{
		if( !Window )
		{
			debugf(NAME_Init,TEXT("The canvas is %ux%u device pixels (ratio %.2f): drawing at that size, not at %ux%u"),CanvasSizeX,CanvasSizeY,emscripten_get_device_pixel_ratio(),NewSizeX,NewSizeY);
		}
		NewSizeX = CanvasSizeX;
		NewSizeY = CanvasSizeY;
	}
	NewFullscreen = FALSE;
#endif

	bPerformingSize				= TRUE;
	const UBOOL bWasFullscreen	= IsFullscreen();
	const UBOOL bWasBorderless	= bWasFullscreen && bWindowBorderless;
	const UBOOL bBorderless		= NewFullscreen && USDL2Client::bBorderlessFullscreen;
	static const UBOOL bTraceInput = ParseParam(appCmdLine(),TEXT("inputtrace"));
	if( bTraceInput )
	{
		debugf(TEXT("inputtrace: %.2f: resize to %ux%u, fullscreen %i (was %i)"),appSeconds() - GStartTime,NewSizeX,NewSizeY,(INT)NewFullscreen,(INT)bWasFullscreen);
	}

	SDL_DisplayMode ExclusiveMode;
	UBOOL bHaveExclusiveMode = FALSE;
	if( NewFullscreen )
	{
		// (a window that starts fullscreen: the size asked for is the one it has when it leaves fullscreen)
		if( !WindowedSizeX || !WindowedSizeY )
		{
			WindowedSizeX = NewSizeX;
			WindowedSizeY = NewSizeY;
		}
		if( bBorderless )
		{
			// Borderless fullscreen has the display's own size, whatever size is asked for.
			if( bWasBorderless && (NewSizeX != GetSizeX() || NewSizeY != GetSizeY()) )
			{
				debugf(TEXT("Resolution %ux%u not applied: borderless fullscreen stays at %ux%u"),NewSizeX,NewSizeY,GetSizeX(),GetSizeY());
			}
			SDL_DisplayMode Desktop;
			if( SDL_GetDesktopDisplayMode( Window ? Max(SDL_GetWindowDisplayIndex(Window),0) : 0, &Desktop ) == 0 )
			{
				NewSizeX = Desktop.w;
				NewSizeY = Desktop.h;
			}
		}
		else if( GRendererOwnsFullscreen )
		{
			// Make sure we're using a supported fullscreen resolution.
			RHIGetSupportedResolution(NewSizeX,NewSizeY);
		}
		else
		{
			// the display mode nearest to the size asked for
			SDL_DisplayMode Wanted;
			appMemzero( &Wanted, sizeof(Wanted) );
			Wanted.w = NewSizeX;
			Wanted.h = NewSizeY;
			if( SDL_GetClosestDisplayMode( Window ? Max(SDL_GetWindowDisplayIndex(Window),0) : 0, &Wanted, &ExclusiveMode ) )
			{
				bHaveExclusiveMode = TRUE;
				NewSizeX = ExclusiveMode.w;
				NewSizeY = ExclusiveMode.h;
			}
		}
	}
	else if( bWasBorderless && NewSizeX == GetSizeX() && NewSizeY == GetSizeY() && WindowedSizeX && WindowedSizeY )
	{
		// Leaving borderless fullscreen at its own size (Alt+Enter, the settings' screen mode) gives the window
		// back the size it had.
		NewSizeX = WindowedSizeX;
		NewSizeY = WindowedSizeY;
	}

	// A renderer cannot have a viewport without area: keep one pixel of a side that is zero while the other is not.
	if( NewSizeX && !NewSizeY )
	{
		NewSizeY = 1;
	}
	else if( !NewSizeX && NewSizeY )
	{
		NewSizeX = 1;
	}

	if( NewSizeX && NewSizeY )
	{
		// Exclusive fullscreen is SDL's mode change, or the renderer's own (Direct3D sizes the window of an
		// exclusive fullscreen device itself).
		const UBOOL bSDLExclusive = NewFullscreen && !bBorderless && !GRendererOwnsFullscreen;

		if( Window == NULL )
		{
			// Center the window, unless the position is given.
			INT WindowPosX = InPosX;
			INT WindowPosY = InPosY;
			if( WindowPosX == -1 && !Parse(appCmdLine(), TEXT("WindowPosX="), WindowPosX) )
			{
				WindowPosX = SDL_WINDOWPOS_CENTERED;
			}
			if( WindowPosY == -1 && !Parse(appCmdLine(), TEXT("WindowPosY="), WindowPosY) )
			{
				WindowPosY = SDL_WINDOWPOS_CENTERED;
			}

			Uint32 WindowFlags = GSDL2WindowFlags | SDL_WINDOW_RESIZABLE;
#if PLATFORM_WEB
			// (SDL would give a "resizable" canvas its CSS size, in CSS pixels, at every resize of the page)
			WindowFlags &= ~SDL_WINDOW_RESIZABLE;
#endif
			if( bBorderless )
			{
				WindowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
			}
			else if( bSDLExclusive )
			{
				WindowFlags |= SDL_WINDOW_FULLSCREEN;
			}

			// (a borderless window is made with the size it will have as a window)
			const UINT CreateSizeX = bBorderless ? WindowedSizeX : NewSizeX;
			const UINT CreateSizeY = bBorderless ? WindowedSizeY : NewSizeY;
			Window = SDL_CreateWindow( TCHAR_TO_UTF8(*Name), WindowPosX, WindowPosY, CreateSizeX, CreateSizeY, WindowFlags );
			if( Window == NULL )
			{
				appErrorf(TEXT("SDL_CreateWindow(%ux%u) failed: %s"), CreateSizeX, CreateSizeY, UTF8_TO_TCHAR(SDL_GetError()));
			}
			SDL_SetWindowMinimumSize(Window,320,240);
			SDL_GetMouseState(&MouseX,&MouseY);
		}
		else
		{
			if( bWasFullscreen && !NewFullscreen )
			{
				// SDL 2 on X11 puts the window back with the borders of a fullscreen window, none, in mind:
				// lower and further right by its title and frame, more each time. Tell it a place that
				// allows for them.
				const char* VideoDriver = SDL_GetCurrentVideoDriver();
				if( (SDL_GetWindowFlags(Window) & SDL_WINDOW_FULLSCREEN) && WindowedPosX != (INT)SDL_WINDOWPOS_UNDEFINED && VideoDriver && strcmp(VideoDriver,"x11") == 0 )
				{
					SDL_SetWindowPosition(Window,WindowedPosX - WindowedBorderLeft,WindowedPosY - WindowedBorderTop);
				}
				SDL_SetWindowFullscreen(Window,0);
			}
			else if( !bWasFullscreen && NewFullscreen )
			{
				SDL_GetWindowPosition(Window,&WindowedPosX,&WindowedPosY);
				WindowedBorderLeft = WindowedBorderTop = 0;
				SDL_GetWindowBordersSize(Window,&WindowedBorderTop,&WindowedBorderLeft,NULL,NULL);
			}

			if( !NewFullscreen || bSDLExclusive )
			{
				SDL_SetWindowSize(Window,NewSizeX,NewSizeY);
			}
			if( bBorderless )
			{
				// SDL's desktop fullscreen: the display keeps its mode.
				SDL_SetWindowFullscreen(Window,SDL_WINDOW_FULLSCREEN_DESKTOP);
			}
			else if( bSDLExclusive )
			{
				if( bHaveExclusiveMode )
				{
					SDL_SetWindowDisplayMode(Window,&ExclusiveMode);
				}
				SDL_SetWindowFullscreen(Window,SDL_WINDOW_FULLSCREEN);
			}
		}
		if( bTraceInput )
		{
			debugf(TEXT("inputtrace: %.2f: window set"),appSeconds() - GStartTime);
		}

		PendingSizeX = PendingSizeY = 0;
		bWindowFullscreen = NewFullscreen;
		bWindowBorderless = bBorderless;
		if( !NewFullscreen )
		{
			WindowedSizeX = NewSizeX;
			WindowedSizeY = NewSizeY;
		}
		if( bBorderless && !bWasBorderless )
		{
			debugf(TEXT("Borderless fullscreen at %ux%u"),NewSizeX,NewSizeY);
		}

		// Initialize the viewport's render device. A borderless window is a window to the renderer: "fullscreen"
		// there is a display mode of the game's own.
		UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,NewFullscreen && !bBorderless);
		if( bTraceInput )
		{
			debugf(TEXT("inputtrace: %.2f: renderer set"),appSeconds() - GStartTime);
		}

		// Update system settings which actually saves the resolution. It is the window's: borderless fullscreen
		// leaves it as it is.
#if PLATFORM_WEB
		if( !bCanvasSize )
#endif
		GSystemSettings.SetResolution(bBorderless ? WindowedSizeX : NewSizeX, bBorderless ? WindowedSizeY : NewSizeY, NewFullscreen);
	}
	else
	{
		UpdateViewportRHI(TRUE,NewSizeX,NewSizeY,NewFullscreen && !bBorderless);
	}

	bPerformingSize = FALSE;

	UpdateMouseCursor();
	UpdateMouseLock();
	if( bTraceInput )
	{
		debugf(TEXT("inputtrace: %.2f: resized"),appSeconds() - GStartTime);
	}
}

//
//	FSDL2Viewport::ShutdownAfterError - Minimalist shutdown.
//
void FSDL2Viewport::ShutdownAfterError()
{
	if( Window )
	{
		SDL_DestroyWindow(Window);
		Window = NULL;
	}
}

UBOOL FSDL2Viewport::HasFocus() const
{
	// a window of the dummy video driver is never focused by anything; it is the only one, so it has the input
	return Window && ( Client->bNoDisplay || (SDL_GetWindowFlags(Window) & SDL_WINDOW_INPUT_FOCUS) );
}

void FSDL2Viewport::ShowCursor( UBOOL bVisible )
{
	SDL_ShowCursor( bVisible ? SDL_ENABLE : SDL_DISABLE );
}

void FSDL2Viewport::CaptureMouse( UBOOL bCapture )
{
	if( bCapture != bCapturingMouseInput )
	{
		bCapturingMouseInput = bCapture;
		// movement that came before the capture is not the new owner's
		if( bCapture )
		{
			MouseDeltaX = MouseDeltaY = 0;
		}
		SDL_CaptureMouse( bCapture ? SDL_TRUE : SDL_FALSE );
	}
}

void FSDL2Viewport::LockMouseToWindow(UBOOL bLock)
{
	bMouseLockRequested = bLock;
	UpdateMouseLock();
}

/**
 * Asks the viewport client which cursor the system should show over the viewport, and shows it.
 */
void FSDL2Viewport::UpdateMouseCursor()
{
	if( Window == NULL )
	{
		return;
	}

	EMouseCursor NewCursor = MC_Arrow;
	if( IsFullscreen() )
	{
		NewCursor = MC_None;
	}
	else if( ViewportClient )
	{
		NewCursor = ViewportClient->GetCursor(this,MouseX,MouseY);
	}

	// MC_NoChange: somebody else sets the cursor.
	if( NewCursor == MC_NoChange || NewCursor == SystemMouseCursor )
	{
		return;
	}
	SystemMouseCursor = NewCursor;

	if( SystemMouseCursor == MC_None )
	{
		SDL_ShowCursor(SDL_DISABLE);
	}
	else
	{
		if( Cursors[SystemMouseCursor] == NULL )
		{
			SDL_SystemCursor CursorId = SDL_SYSTEM_CURSOR_ARROW;
			switch(SystemMouseCursor)
			{
				case MC_Arrow:					CursorId = SDL_SYSTEM_CURSOR_ARROW; break;
				case MC_Cross:					CursorId = SDL_SYSTEM_CURSOR_CROSSHAIR; break;
				case MC_SizeAll:				CursorId = SDL_SYSTEM_CURSOR_SIZEALL; break;
				case MC_SizeUpRightDownLeft:	CursorId = SDL_SYSTEM_CURSOR_SIZENESW; break;
				case MC_SizeUpLeftDownRight:	CursorId = SDL_SYSTEM_CURSOR_SIZENWSE; break;
				case MC_SizeLeftRight:			CursorId = SDL_SYSTEM_CURSOR_SIZEWE; break;
				case MC_SizeUpDown:				CursorId = SDL_SYSTEM_CURSOR_SIZENS; break;
				case MC_Hand:					CursorId = SDL_SYSTEM_CURSOR_HAND; break;
				default:						break;
			};
			Cursors[SystemMouseCursor] = SDL_CreateSystemCursor(CursorId);
		}
		if( Cursors[SystemMouseCursor] )
		{
			SDL_SetCursor(Cursors[SystemMouseCursor]);
		}
		SDL_ShowCursor(SDL_ENABLE);
	}
}

/**
 * Keeps the mouse inside the window when it should be, and switches to relative movement while no cursor is shown.
 */
void FSDL2Viewport::UpdateMouseLock()
{
	if( Window == NULL )
	{
		return;
	}

	const UBOOL bIsSystemCursorVisible	= (SystemMouseCursor != MC_None);
	const UBOOL bIsGameCursorVisible	= (GEngine && GEngine->GameViewport && GEngine->GameViewport->bDisplayingUIMouseCursor);
	const UBOOL bIsAnyCursorVisible		= bIsSystemCursorVisible || bIsGameCursorVisible;
	// Without a cursor the mouse is relative, which keeps the pointer in by itself. With one, the pointer is
	// kept in the window when the game asks for it and in exclusive fullscreen; a borderless window lets it go.
	const UBOOL bShouldBeRelative		= HasFocus() && !bIsAnyCursorVisible;
	const UBOOL bShouldMouseLock		= HasFocus() && !bShouldBeRelative && ((IsFullscreen() && !bWindowBorderless) || bMouseLockRequested);

	if( bShouldMouseLock != (SDL_GetWindowGrab(Window) == SDL_TRUE) )
	{
		SDL_SetWindowGrab( Window, bShouldMouseLock ? SDL_TRUE : SDL_FALSE );
	}

	// With no cursor on screen the mouse only steers: relative movement does not stop at the window's edge.
	if( bShouldBeRelative != (SDL_GetRelativeMouseMode() == SDL_TRUE) )
	{
		SDL_SetRelativeMouseMode( bShouldBeRelative ? SDL_TRUE : SDL_FALSE );
		if( !bShouldBeRelative )
		{
			SDL_GetMouseState(&MouseX,&MouseY);
			WindowToViewport(MouseX,MouseY);
		}
	}
}

//
//	FSDL2Viewport::CaptureJoystickInput
//
UBOOL FSDL2Viewport::CaptureJoystickInput(UBOOL Capture)
{
	bCapturingJoystickInput	= Capture;

	return bCapturingJoystickInput;
}

//
//	FSDL2Viewport::KeyState
//
UBOOL FSDL2Viewport::KeyState(FName Key) const
{
	if( ButtonsDown.ContainsItem(Key) )
	{
		return TRUE;
	}
	const INT* KeyCode = Client->KeyMapNameToVirtual.Find(Key);
	if( KeyCode )
	{
		// two keys can share a name (the two Enter keys)
		for( INT KeyIndex=0; KeyIndex<KeysDown.Num(); KeyIndex++ )
		{
			const FName* DownName = Client->KeyMapVirtualToName.Find(KeysDown(KeyIndex));
			if( DownName && *DownName == Key )
			{
				return TRUE;
			}
		}
	}
	return FALSE;
}

INT FSDL2Viewport::GetMouseX()
{
	return MouseX;
}

INT FSDL2Viewport::GetMouseY()
{
	return MouseY;
}

void FSDL2Viewport::GetMousePos( FIntPoint& MousePosition )
{
	MousePosition.X = MouseX;
	MousePosition.Y = MouseY;
}

//
//	The viewport's pixels and the window's are not the same ones while the frame is fitted into a window of
//	another size (fullscreen, or a window being sized).
//
void FSDL2Viewport::WindowToViewport( INT& X, INT& Y ) const
{
	INT WindowSizeX = 0, WindowSizeY = 0;
	SDL_GetWindowSize(Window,&WindowSizeX,&WindowSizeY);
	const INT FrameSizeX = GetSizeX();
	const INT FrameSizeY = GetSizeY();
	if( FrameSizeX > 0 && FrameSizeY > 0 && WindowSizeX > 0 && WindowSizeY > 0 && (WindowSizeX != FrameSizeX || WindowSizeY != FrameSizeY) )
	{
		INT FitX = 0, FitY = 0, FitSizeX = WindowSizeX, FitSizeY = WindowSizeY;
		if( !GRendererOwnsFullscreen )
		{
			RHIFitFrameInWindow(FrameSizeX,FrameSizeY,WindowSizeX,WindowSizeY,FitX,FitY,FitSizeX,FitSizeY);
		}
		X = Clamp( (X - FitX) * FrameSizeX / FitSizeX, 0, FrameSizeX - 1 );
		Y = Clamp( (Y - FitY) * FrameSizeY / FitSizeY, 0, FrameSizeY - 1 );
	}
}

void FSDL2Viewport::ViewportToWindow( INT& X, INT& Y ) const
{
	INT WindowSizeX = 0, WindowSizeY = 0;
	SDL_GetWindowSize(Window,&WindowSizeX,&WindowSizeY);
	const INT FrameSizeX = GetSizeX();
	const INT FrameSizeY = GetSizeY();
	if( FrameSizeX > 0 && FrameSizeY > 0 && WindowSizeX > 0 && WindowSizeY > 0 && (WindowSizeX != FrameSizeX || WindowSizeY != FrameSizeY) )
	{
		INT FitX = 0, FitY = 0, FitSizeX = WindowSizeX, FitSizeY = WindowSizeY;
		if( !GRendererOwnsFullscreen )
		{
			RHIFitFrameInWindow(FrameSizeX,FrameSizeY,WindowSizeX,WindowSizeY,FitX,FitY,FitSizeX,FitSizeY);
		}
		X = FitX + X * FitSizeX / FrameSizeX;
		Y = FitY + Y * FitSizeY / FrameSizeY;
	}
}

void FSDL2Viewport::SetMouse(INT x, INT y)
{
	if( Window )
	{
		INT WindowX = x, WindowY = y;
		ViewportToWindow(WindowX,WindowY);
		SDL_WarpMouseInWindow(Window,WindowX,WindowY);
	}
	// the system reports the move later; the game reads the position back at once
	MouseX = x;
	MouseY = y;
}

//
//	FSDL2Viewport::InvalidateDisplay
//
void FSDL2Viewport::InvalidateDisplay()
{
	if( ViewportClient )
	{
		ViewportClient->RedrawRequested(this);
	}
}

void FSDL2Viewport::Tick( FLOAT DeltaTime )
{
	// The window the user is sizing: the viewport takes its size once it has rested for a moment (every step
	// of a drag would make the renderer's targets again); until then the frame is fitted into the window.
	if( PendingSizeX && PendingSizeY && !bPerformingSize && appSeconds() - PendingSizeTime > 0.25 )
	{
		const UINT NewSizeX = PendingSizeX;
		const UINT NewSizeY = PendingSizeY;
		PendingSizeX = PendingSizeY = 0;
		if( NewSizeX != GetSizeX() || NewSizeY != GetSizeY() )
		{
			if( !IsFullscreen() )
			{
				Resize( NewSizeX, NewSizeY, FALSE );
			}
			else if( bWindowBorderless )
			{
				// (the window manager gave the borderless window another size than the display's mode)
				UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,FALSE);
			}
			if( ViewportClient )
			{
				ViewportClient->ReceivedFocus(this);
			}
		}
	}

#if PLATFORM_WEB
	// The page gave the canvas another box (its window was sized, it went fullscreen, the zoom changed): asked
	// twice a second, taken like a window the user sized.
	static DOUBLE LastCanvasCheck = 0.0;
	const DOUBLE Now = appSeconds();
	if( Window && !bPerformingSize && Now - LastCanvasCheck > 0.5 )
	{
		LastCanvasCheck = Now;
		UINT CanvasSizeX = 0, CanvasSizeY = 0;
		if( WebCanvasSize(CanvasSizeX,CanvasSizeY) && (CanvasSizeX != GetSizeX() || CanvasSizeY != GetSizeY())
		&&	(CanvasSizeX != PendingSizeX || CanvasSizeY != PendingSizeY) )
		{
			PendingSizeX = CanvasSizeX;
			PendingSizeY = CanvasSizeY;
			PendingSizeTime = Now;
		}
	}
#endif

	// Update the cursor and the mouse lock every frame.
	UpdateMouseCursor();
	UpdateMouseLock();
}

//
//	FSDL2Viewport::ProcessInput
//
void FSDL2Viewport::ProcessInput( FLOAT DeltaTime )
{
	if( !ViewportClient )
	{
		return;
	}

	// Mouse movement gathered from the events of this frame. Up is positive.
	const INT DeltaX = MouseDeltaX;
	const INT DeltaY = MouseDeltaY;
	MouseDeltaX = MouseDeltaY = 0;
	if( HasFocus() || bCapturingMouseInput || ViewportClient->RequiresUncapturedAxisInput() )
	{
		if( DeltaX )
		{
			ViewportClient->InputAxis( this, 0, KEY_MouseX, DeltaX, DeltaTime );
		}
		if( DeltaY )
		{
			ViewportClient->InputAxis( this, 0, KEY_MouseY, DeltaY, DeltaTime );
		}
	}

	// Mouse buttons repeat while they are held.
	if( GIsGame )
	{
		// (a handler may release a button: walk a copy)
		TArray<FName> HeldButtons = ButtonsDown;
		for( INT ButtonIndex=0; ButtonIndex<HeldButtons.Num() && ViewportClient; ButtonIndex++ )
		{
			ViewportClient->InputKey(this, 0, HeldButtons(ButtonIndex), IE_Repeat);
		}
	}
}

void FSDL2Viewport::SetKeyDown( INT KeyCode, UBOOL bDown )
{
	if( bDown )
	{
		KeysDown.AddUniqueItem(KeyCode);
	}
	else
	{
		KeysDown.RemoveItem(KeyCode);
	}
}

void FSDL2Viewport::ButtonEvent( FName Key, UBOOL bDown )
{
	if( Key == NAME_None )
	{
		return;
	}
	if( bDown )
	{
		ButtonsDown.AddUniqueItem(Key);
		if( ViewportClient )
		{
			ViewportClient->InputKey(this,0,Key,IE_Pressed);
		}
	}
	else
	{
		// a release without the press that this viewport saw is not passed on
		const UBOOL bChangedState = ButtonsDown.RemoveItem(Key) > 0;
		if( ViewportClient && bChangedState )
		{
			ViewportClient->InputKey(this,0,Key,IE_Released);
		}
	}
}

/**
 * Lets go of everything that is held: the releases go to another window once the focus is lost.
 */
void FSDL2Viewport::ReleaseButtons()
{
	TArray<FName> HeldButtons = ButtonsDown;
	for( INT ButtonIndex=0; ButtonIndex<HeldButtons.Num(); ButtonIndex++ )
	{
		ButtonEvent( HeldButtons(ButtonIndex), FALSE );
	}

	TArray<INT> HeldKeys = KeysDown;
	KeysDown.Empty();
	for( INT KeyIndex=0; KeyIndex<HeldKeys.Num(); KeyIndex++ )
	{
		const FName* Key = Client->KeyMapVirtualToName.Find(HeldKeys(KeyIndex));
		if( Key && ViewportClient )
		{
			ViewportClient->InputKey(this,0,*Key,IE_Released);
		}
	}
}

static FName MapMouseButtonToName( Uint8 Button )
{
	switch( Button )
	{
		case SDL_BUTTON_LEFT:	return KEY_LeftMouseButton;
		case SDL_BUTTON_MIDDLE:	return KEY_MiddleMouseButton;
		case SDL_BUTTON_RIGHT:	return KEY_RightMouseButton;
		case SDL_BUTTON_X1:		return KEY_ThumbMouseButton;
		case SDL_BUTTON_X2:		return KEY_ThumbMouseButton2;
		default:				return NAME_None;
	}
}

//
//	FSDL2Viewport::HandleEvent - one event of the window of this viewport.
//
void FSDL2Viewport::HandleEvent( const SDL_Event& Event )
{
	if( !Window )
	{
		return;
	}

	// -inputtrace: what the window system sends, in the log
	static const UBOOL bTraceInput = ParseParam(appCmdLine(),TEXT("inputtrace"));
	if( bTraceInput )
	{
		switch( Event.type )
		{
			case SDL_WINDOWEVENT:
			{
				INT BorderTop = -1, BorderLeft = -1;
				SDL_GetWindowBordersSize(Window,&BorderTop,&BorderLeft,NULL,NULL);
				debugf(TEXT("inputtrace: %.2f: window event %i (%i,%i), borders %i %i"),appSeconds() - GStartTime,(INT)Event.window.event,(INT)Event.window.data1,(INT)Event.window.data2,BorderTop,BorderLeft);
				break;
			}
			case SDL_MOUSEMOTION:		debugf(TEXT("inputtrace: %.2f: mouse at %i,%i moved %i,%i relative=%i grab=%i"),appSeconds() - GStartTime,(INT)Event.motion.x,(INT)Event.motion.y,(INT)Event.motion.xrel,(INT)Event.motion.yrel,(INT)SDL_GetRelativeMouseMode(),(INT)SDL_GetWindowGrab(Window)); break;
			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP:		debugf(TEXT("inputtrace: %.2f: mouse button %i %s at %i,%i"),appSeconds() - GStartTime,(INT)Event.button.button,Event.type == SDL_MOUSEBUTTONDOWN ? TEXT("down") : TEXT("up"),(INT)Event.button.x,(INT)Event.button.y); break;
			case SDL_KEYDOWN:
			case SDL_KEYUP:				debugf(TEXT("inputtrace: %.2f: key %i %s"),appSeconds() - GStartTime,(INT)Event.key.keysym.sym,Event.type == SDL_KEYDOWN ? TEXT("down") : TEXT("up")); break;
			default: break;
		}
	}

	switch( Event.type )
	{
		case SDL_QUIT:
			if( ViewportClient )
			{
				ViewportClient->CloseRequested(this);
			}
			break;

		case SDL_WINDOWEVENT:
			switch( Event.window.event )
			{
				case SDL_WINDOWEVENT_CLOSE:
					if( ViewportClient )
					{
						ViewportClient->CloseRequested(this);
					}
					break;

				case SDL_WINDOWEVENT_EXPOSED:
					if( ViewportClient )
					{
						ViewportClient->RedrawRequested(this);
					}
					break;

				case SDL_WINDOWEVENT_SIZE_CHANGED:
				{
					// the user (or the window manager) gave the window another size
					const UINT NewSizeX = Event.window.data1;
					const UINT NewSizeY = Event.window.data2;
					if( (!IsFullscreen() || bWindowBorderless) && NewSizeX && NewSizeY && (NewSizeX != GetSizeX() || NewSizeY != GetSizeY()) )
					{
						PendingSizeX = NewSizeX;
						PendingSizeY = NewSizeY;
						PendingSizeTime = appSeconds();
					}
					else
					{
						PendingSizeX = PendingSizeY = 0;
					}
					break;
				}

				case SDL_WINDOWEVENT_TAKE_FOCUS:
					// The window manager had the keyboard (its window switcher) and gives it back; the keys
					// let go meanwhile were never reported. All keys up: one still held comes again as it repeats.
					SDL_ResetKeyboard();
					break;

				case SDL_WINDOWEVENT_FOCUS_GAINED:
					if( GIsGame && GEngine )
					{
						GEngine->OnLostFocusPause(FALSE);
					}
					if( ViewportClient )
					{
						ViewportClient->ReceivedFocus(this);
					}
					if ( GFullScreenMovie )
					{
						GFullScreenMovie->Mute( FALSE );
					}
					SystemMouseCursor = MC_NoChange;	// set the cursor again
					UpdateMouseCursor();
					UpdateMouseLock();
					break;

				case SDL_WINDOWEVENT_FOCUS_LOST:
					if( ViewportClient )
					{
						ViewportClient->LostFocus(this);
					}
					if ( GFullScreenMovie )
					{
						GFullScreenMovie->Mute( TRUE );
					}
					LockMouseToWindow( FALSE );
					CaptureMouse( FALSE );
					ReleaseButtons();
					if( GIsGame && GEngine )
					{
						GEngine->OnLostFocusPause(TRUE);
					}
					break;

				default:
					break;
			}
			break;

		case SDL_MOUSEMOTION:
			MouseDeltaX += Event.motion.xrel;
			MouseDeltaY -= Event.motion.yrel;
			// in relative mode the cursor has no position that means anything
			if( !SDL_GetRelativeMouseMode() )
			{
				MouseX = Event.motion.x;
				MouseY = Event.motion.y;
				WindowToViewport(MouseX,MouseY);
				if( !bCapturingMouseInput && ViewportClient )
				{
					FSDL2CallbackHelper CallbackHelper(this, Event.type);
					ViewportClient->MouseMove(this,MouseX,MouseY);
				}
			}
			break;

		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);
			ButtonEvent( MapMouseButtonToName(Event.button.button), Event.type == SDL_MOUSEBUTTONDOWN );
			break;
		}

		case SDL_MOUSEWHEEL:
			if( ViewportClient && Event.wheel.y != 0 )
			{
				FSDL2CallbackHelper CallbackHelper(this, Event.type);
				const FName Key = Event.wheel.y > 0 ? KEY_MouseScrollUp : KEY_MouseScrollDown;
				ViewportClient->InputKey(this,0,Key,IE_Pressed);
				if( ViewportClient )
				{
					ViewportClient->InputKey(this,0,Key,IE_Released);
				}
			}
			break;

		case SDL_KEYDOWN:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);

			const INT KeyCode = Event.key.keysym.sym;
			const FName* Key = Client->KeyMapVirtualToName.Find(KeyCode);
			if( Key )
			{
				// Update the cached key state.
				const UBOOL OldKeyState = KeysDown.ContainsItem(KeyCode);
				SetKeyDown(KeyCode,TRUE);

				// Send key to input system.
				if( *Key==KEY_Enter && (Event.key.keysym.mod & KMOD_ALT) )
				{
					if( !OldKeyState )
					{
						Resize(GetSizeX(),GetSizeY(),!IsFullscreen());
					}
				}
				else if( ViewportClient )
				{
					ViewportClient->InputKey(this,0,*Key,OldKeyState ? IE_Repeat : IE_Pressed);
				}
			}
			break;
		}

		case SDL_KEYUP:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);

			const INT KeyCode = Event.key.keysym.sym;
			const FName* Key = Client->KeyMapVirtualToName.Find(KeyCode);
			if( Key )
			{
				const UBOOL OldKeyState = KeysDown.ContainsItem(KeyCode);
				SetKeyDown(KeyCode,FALSE);
				if( ViewportClient && OldKeyState )
				{
					ViewportClient->InputKey(this,0,*Key,IE_Released);
				}
			}
			break;
		}

		case SDL_TEXTINPUT:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);

			// the text arrives as UTF-8; the engine takes one character at a time
			const FString Text = UTF8_TO_TCHAR(Event.text.text);
			for( INT CharIndex=0; CharIndex<Text.Len() && ViewportClient; CharIndex++ )
			{
				ViewportClient->InputChar(this,0,Text[CharIndex]);
			}
			break;
		}

		default:
			break;
	}
}
