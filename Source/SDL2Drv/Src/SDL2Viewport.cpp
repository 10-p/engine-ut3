/*=============================================================================
	SDL2Viewport.cpp: FSDL2Viewport code.
=============================================================================*/

#include "SDL2Drv.h"
#include "EngineUserInterfaceClasses.h"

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

	bPerformingSize			= TRUE;
	UBOOL bWasFullscreen	= IsFullscreen();

	// Make sure we're using a supported fullscreen resolution.
	if ( NewFullscreen )
	{
		RHIGetSupportedResolution(NewSizeX,NewSizeY);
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

			Uint32 WindowFlags = GSDL2WindowFlags;
			if( NewFullscreen && !GRendererOwnsFullscreen )
			{
				WindowFlags |= SDL_WINDOW_FULLSCREEN;
			}
			else if( !GIsGame )
			{
				WindowFlags |= SDL_WINDOW_RESIZABLE;
			}

			Window = SDL_CreateWindow( TCHAR_TO_UTF8(*Name), WindowPosX, WindowPosY, NewSizeX, NewSizeY, WindowFlags );
			if( Window == NULL )
			{
				appErrorf(TEXT("SDL_CreateWindow(%ux%u) failed: %s"), NewSizeX, NewSizeY, UTF8_TO_TCHAR(SDL_GetError()));
			}
			SDL_GetMouseState(&MouseX,&MouseY);
		}
		else if( GRendererOwnsFullscreen )
		{
			// (Direct3D sizes the window of an exclusive fullscreen device itself)
			if( !NewFullscreen )
			{
				SDL_SetWindowSize(Window,NewSizeX,NewSizeY);
			}
		}
		else
		{
			if( bWasFullscreen && !NewFullscreen )
			{
				SDL_SetWindowFullscreen(Window,0);
			}
			SDL_SetWindowSize(Window,NewSizeX,NewSizeY);
			if( NewFullscreen )
			{
				// the display mode nearest to the size asked for
				SDL_DisplayMode Wanted, Closest;
				appMemzero( &Wanted, sizeof(Wanted) );
				Wanted.w = NewSizeX;
				Wanted.h = NewSizeY;
				if( SDL_GetClosestDisplayMode( Max(SDL_GetWindowDisplayIndex(Window),0), &Wanted, &Closest ) )
				{
					SDL_SetWindowDisplayMode(Window,&Closest);
				}
				SDL_SetWindowFullscreen(Window,SDL_WINDOW_FULLSCREEN);
			}
		}

		// Initialize the viewport's render device.
		UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,NewFullscreen);

		// Update system settings which actually saves the resolution
		GSystemSettings.SetResolution(NewSizeX, NewSizeY, NewFullscreen);
	}
	else
	{
		UpdateViewportRHI(TRUE,NewSizeX,NewSizeY,NewFullscreen);
	}

	bPerformingSize = FALSE;

	UpdateMouseCursor();
	UpdateMouseLock();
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
	const UBOOL bShouldMouseLock		= HasFocus() && (IsFullscreen() || !bIsAnyCursorVisible || bMouseLockRequested);

	if( bShouldMouseLock != (SDL_GetWindowGrab(Window) == SDL_TRUE) )
	{
		SDL_SetWindowGrab( Window, bShouldMouseLock ? SDL_TRUE : SDL_FALSE );
	}

	// With no cursor on screen the mouse only steers: relative movement does not stop at the window's edge.
	const UBOOL bShouldBeRelative = HasFocus() && !bIsAnyCursorVisible;
	if( bShouldBeRelative != (SDL_GetRelativeMouseMode() == SDL_TRUE) )
	{
		SDL_SetRelativeMouseMode( bShouldBeRelative ? SDL_TRUE : SDL_FALSE );
		if( !bShouldBeRelative )
		{
			SDL_GetMouseState(&MouseX,&MouseY);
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

void FSDL2Viewport::SetMouse(INT x, INT y)
{
	if( Window )
	{
		SDL_WarpMouseInWindow(Window,x,y);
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
					if( !bPerformingSize && !IsFullscreen() && NewSizeX && NewSizeY && (NewSizeX != GetSizeX() || NewSizeY != GetSizeY()) )
					{
						Resize( NewSizeX, NewSizeY, FALSE );
						if( ViewportClient )
						{
							ViewportClient->ReceivedFocus(this);
						}
					}
					break;
				}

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
