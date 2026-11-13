/*=============================================================================
	SDLViewport.cpp: FSDLViewport code.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "SDLDrv.h"
#include "EngineUserInterfaceClasses.h"

/** If TRUE, FSDLViewport::UpdateModifierState() will enqueue rather than process immediately. */
UBOOL GShouldEnqueueModifierStateUpdates = FALSE;

//
//	FSDLViewport::FSDLViewport
//
FSDLViewport::FSDLViewport(USDLClient* InClient,FViewportClient* InViewportClient,const TCHAR* InName,UINT InSizeX,UINT InSizeY,UBOOL InFullscreen,INT InPosX, INT InPosY)
	:	FViewport(InViewportClient)
	,	bUpdateModifierStateEnqueued( FALSE )
	,	PreventCapture(FALSE)
{
	Client					= InClient;

	Name					= InName;
	Window					= NULL;

	bMouseIsGrabbed 		= 0;
	bCapturingMouseInput 	= 0;
	bCapturingJoystickInput	= 1;
	bLockingMouseToWindow	= 0;

	Minimized				= 0;
	Maximized				= 0;
	Resizing				= 0;
	bPerformingSize			= FALSE;
	
	LastMouseXEventTime		= 0;
	LastMouseYEventTime		= 0;

	Client->Viewports.AddItem(this);

	// if win positions are default, attempt to read from cmdline
	if (InPosX == -1)
	{
		Parse(appCmdLine(),TEXT("PosX="),InPosX);
	}
	if (InPosY == -1)
	{
		Parse(appCmdLine(),TEXT("PosY="),InPosY);
	}

	// Creates the viewport window.
	Resize(InSizeX,InSizeY,InFullscreen,InPosX,InPosY);

	// Set initial key state.
	for(UINT KeyIndexInt = 0; KeyIndexInt < 256; KeyIndexInt++)
	{
		const SDLKey KeyIndex = (SDLKey) KeyIndexInt;
		if ( Client->KeyMapVirtualToName.HasKey(KeyIndex) )
		{
			STUBBED("move this to after SDL_SetVideoMode");
			//KeyStates[KeyIndexInt] = ::GetKeyState(KeyIndex) & 0x8000;
			KeyStates[KeyIndexInt] = 0;
		}
	}
}

//
//	FSDLViewport::Destroy
//

void FSDLViewport::Destroy()
{
	ViewportClient = NULL;

	// Release the viewport RHI.
	UpdateViewportRHI(TRUE,0,0,FALSE);

	// Release the mouse capture.
	CaptureMouseInput(FALSE);

	// Destroy the viewport's window.
	//DestroyWindow(Window);
}

//
//	FSDLViewport::Resize
//
void FSDLViewport::Resize(UINT NewSizeX,UINT NewSizeY,UBOOL NewFullscreen,INT InPosX, INT InPosY)
{
	if( bPerformingSize )
	{
		debugf(NAME_Error,TEXT("bPerformingSize == 1, FSDLViewport::Resize"));
		appDebugBreak();
		return;
	}

	// This makes sure that the Play From Here window in the editor can't go fullscreen
	if (NewFullscreen && appStricmp(*Name, PLAYWORLD_VIEWPORT_NAME) == 0)
	{
		return;
	}

	bPerformingSize			= TRUE;

	// #19088: Based on certain startup patterns, there can be a case when all viewports are destroyed, which in turn frees up the D3D device (which results in badness).
	// There are plans to fix the initialization code, but until then hack the known case when a viewport is deleted due to being resized to zero width or height.
	// (D3D does not handle the zero width or zero height case)
	if( NewSizeX && !NewSizeY )
	{
		NewSizeY = 1;
	}
	else if( !NewSizeX && NewSizeY )
	{
		NewSizeX = 1;
	}
	// End hack


	// Make sure we're using a supported fullscreen resolution.
	if ( NewFullscreen )
	{
#if USE_OPENGL_RHI
		FOpenGLViewport::GetSupportedResolution( NewSizeX, NewSizeY );
#endif
	}

	if( Window == NULL )
	{
		int WindowPosX = InPosX;
		if (!Parse(appCmdLine(), TEXT("WindowPosX="), WindowPosX))
		{
			WindowPosX = -1;
		}

		int WindowPosY = InPosY;
		if (!Parse(appCmdLine(), TEXT("WindowPosX="), WindowPosY))
		{
			WindowPosY = -1;
		}

		const char *VideoWindowPosEnvrCStr = "SDL_VIDEO_WINDOW_POS";

		// No position explicitly requested? Let the window manager set it.
		if ((WindowPosX == -1) && (WindowPosY == -1))
		{
			unsetenv(VideoWindowPosEnvrCStr);
		}

		else
		{
			// Only one position specified?! Set the other.
			if (WindowPosX == -1)
			{
				// if VideoInfo is NULL, you're probably going to have serious problems later, but we'll try to go on.
				const SDL_VideoInfo *VideoInfo = SDL_GetVideoInfo();
				const INT ScreenWidth = ((VideoInfo) ? VideoInfo->current_w : 1024);
				WindowPosX = (ScreenWidth - NewSizeX) / 6;
			}
			else if (WindowPosY == -1)
			{
				// if VideoInfo is NULL, you're probably going to have serious problems later, but we'll try to go on.
				const SDL_VideoInfo *VideoInfo = SDL_GetVideoInfo();
				const INT ScreenHeight = ((VideoInfo) ? VideoInfo->current_h : 768);
				WindowPosY = (ScreenHeight - NewSizeY) / 6;
			}

			const FString WinPosStr(FString::Printf(TEXT("%d,%d"), WindowPosX, WindowPosY));
			setenv(VideoWindowPosEnvrCStr, TCHAR_TO_UTF8(*WinPosStr), 1);
		}

		//  (the actual window creation happens in OpenGLDrv. Just set state here.)
		SDL_WM_SetCaption(TCHAR_TO_UTF8(*Name), TCHAR_TO_UTF8(*Name));
	}

	// Initialize the viewport's render device.
	if( NewSizeX && NewSizeY )
	{
		UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,NewFullscreen);
		Window = SDL_GetVideoSurface();
		check(Window != NULL);
	}
	else
	{
		UpdateViewportRHI(TRUE,NewSizeX,NewSizeY,NewFullscreen);
		Window = NULL;
	}

	bPerformingSize = FALSE;

	UpdateMouseIsGrabbed();
}

//
//	FSDLViewport::ShutdownAfterError - Minimalist shutdown.
//
void FSDLViewport::ShutdownAfterError()
{
	SDL_Quit();
	Window = NULL;
}

//
//	FSDLViewport::CaptureInput
//
void FSDLViewport::CaptureMouseInput(UBOOL Capture,UBOOL bLockMouse/*=TRUE*/)
{
	// SDL doesn't actually "capture" like Windows does...it only offers the equivalent of LockMouseToWindow().
	SDL_ShowCursor(Capture ? 1 : 0);
	LockMouseToWindow(bLockMouse);
	bCapturingMouseInput = Capture;
}

void FSDLViewport::UpdateMouseIsGrabbed()
{
	bMouseIsGrabbed = ( (Window != NULL) &&
	                   ((Window->flags & SDL_FULLSCREEN) ||
	                   (SDL_WM_GrabInput(SDL_GRAB_QUERY) == SDL_GRAB_ON)) );
}

void FSDLViewport::LockMouseToWindow(UBOOL bLock)
{
	SDL_WM_GrabInput(bLock ? SDL_GRAB_ON : SDL_GRAB_OFF);
	bLockingMouseToWindow = bLock;
	UpdateMouseIsGrabbed();
}

//
//	FSDLViewport::CaptureJoystickInput
//
UBOOL FSDLViewport::CaptureJoystickInput(UBOOL Capture)
{
	bCapturingJoystickInput	= Capture;

	return bCapturingJoystickInput;
}

//
//	FSDLViewport::KeyState
//
UBOOL FSDLViewport::KeyState(FName Key) const
{
STUBBED("Need to use SDL_GetKeyState()");
#if 0
	BYTE* VirtualKey = Client->KeyMapNameToVirtual.Find(Key);

	if( VirtualKey )
	{
		return ::GetKeyState(*VirtualKey) & 0x8000 ? TRUE : FALSE;
	}
	else
#endif
	{
		return 0;
	}
}

//
//	FSDLViewport::GetMouseX
//
INT FSDLViewport::GetMouseX()
{
	int X, Y;
	SDL_GetMouseState(&X, &Y);
	return (INT)X;
}

//
//	FSDLViewport::GetMouseY
//
INT FSDLViewport::GetMouseY()
{
	int X, Y;
	SDL_GetMouseState(&X, &Y);
	return (INT)Y;
}

void FSDLViewport::GetMousePos( FIntPoint& MousePosition )
{
	int X, Y;
	SDL_GetMouseState(&X, &Y);
	MousePosition.X = (INT)X;
	MousePosition.Y = (INT)Y;
}

void FSDLViewport::SetMouse(INT x, INT y)
{
	STUBBED("Might need to mask off a motion event");
	SDL_WarpMouse((Uint16)x, (Uint16)y);
}

//
//	FSDLViewport::InvalidateDisplay
//

void FSDLViewport::InvalidateDisplay()
{
	STUBBED("Push an SDL_VIDEOEXPOSE event onto the queue");
//	::InvalidateRect(Window,NULL,0);
}

FViewportFrame* FSDLViewport::GetViewportFrame()
{
	return this;
}

/**
 * Helper structure for keeping track of polled mouse events.
 */
struct FMouseEvent
{
	/**
	 * Constructor, initializing all member variables to passed in ones.
	 *
	 * @param InTimeStamp	Time stamp of event
	 * @param InDelta		Movement delta of event
	 */
	FMouseEvent( DWORD InTimeStamp, INT InDelta )
	:	TimeStamp( InTimeStamp )
	,	Delta( InDelta )
	{}
	/** Time stamp of event in ms (arbitrarily based) */
	DWORD	TimeStamp;
	/** Movement delta of event */
	INT		Delta;	
};


//
//	FSDLViewport::ProcessInput
//
void FSDLViewport::ProcessInput( FLOAT DeltaTime )
{
	RunSDLEventQueue();

STUBBED("process input separate from SDL event queue?");
#if 0
	if( !ViewportClient )
	{
		return;
	}

	// Process mouse input.

	if( bCapturingMouseInput || ViewportClient->RequiresUncapturedAxisInput() )
	{
		// Focus issues with Viewports: Force mouse input
		USDLClient::DirectInput8Mouse->Unacquire();
		USDLClient::DirectInput8Mouse->SetCooperativeLevel(GetForegroundWindow(),DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
		if( SUCCEEDED( USDLClient::DirectInput8Mouse->Acquire() ) )
		{
			USDLClient::DirectInput8Mouse->Poll();

			TArray<FMouseEvent>	MouseXEvents;
			TArray<FMouseEvent>	MouseYEvents;
			DIDEVICEOBJECTDATA	Event;
			DWORD				Elements = 1;
			while( SUCCEEDED( USDLClient::DirectInput8Mouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA),&Event,&Elements,0) ) && (Elements > 0) )
			{
				switch( Event.dwOfs ) 
				{
				case DIMOFS_X:
					{
						MouseXEvents.AddItem( FMouseEvent( Event.dwTimeStamp, (INT)Event.dwData ) );
						bMouseHasMoved = 1;
						break;
					}
				case DIMOFS_Y: 
					{
						MouseYEvents.AddItem( FMouseEvent( Event.dwTimeStamp, -(INT)Event.dwData ) );
						bMouseHasMoved = 1;
						break; 
					}
				case DIMOFS_Z:
					if ( bCapturingMouseInput )
					{
						if( ((INT)Event.dwData) < 0 )
						{
							ViewportClient->InputKey(this,0,KEY_MouseScrollDown,IE_Pressed);
							ViewportClient->InputKey(this,0,KEY_MouseScrollDown,IE_Released);
						}
						else if( ((INT)Event.dwData) > 0)
						{
							ViewportClient->InputKey(this,0,KEY_MouseScrollUp,IE_Pressed);
							ViewportClient->InputKey(this,0,KEY_MouseScrollUp,IE_Released);
						}
						break;
					}
				default:
					break;
				}
			}

#if MERGE_SAME_TIMESTAMPS
			// Merge duplicate entries.
			for( INT EventIndex=1; EventIndex<MouseXEvents.Num(); EventIndex++ )
			{
				FMouseEvent& PreviousMouseEvent = MouseXEvents( EventIndex - 1 );
				FMouseEvent& CurrentMouseEvent	= MouseXEvents( EventIndex );
				// Merge entries with duplicate timestamps to allow proper delta time calculation.
				if( PreviousMouseEvent.TimeStamp == CurrentMouseEvent.TimeStamp )
				{			
					PreviousMouseEvent.Delta += CurrentMouseEvent.Delta;
					MouseXEvents.Remove( EventIndex-- );
				}
			}
			for( INT EventIndex=1; EventIndex<MouseYEvents.Num(); EventIndex++ )
			{
				FMouseEvent& PreviousMouseEvent = MouseYEvents( EventIndex - 1 );
				FMouseEvent& CurrentMouseEvent	= MouseYEvents( EventIndex );
				// Merge entries with duplicate timestamps to allow proper delta time calculation.
				if( PreviousMouseEvent.TimeStamp == CurrentMouseEvent.TimeStamp )
				{			
					PreviousMouseEvent.Delta += CurrentMouseEvent.Delta;
					MouseYEvents.Remove( EventIndex-- );
				}
			}
#endif

			// Route mouse events to input.
			for( INT EventIndex=0; EventIndex<MouseXEvents.Num(); EventIndex++ )
			{
				FMouseEvent Event		= MouseXEvents( EventIndex );
				DWORD		DeltaTicks	= Event.TimeStamp - LastMouseXEventTime;
				ViewportClient->InputAxis( this, 0, KEY_MouseX, Event.Delta, DeltaTicks / 1000.f );
				LastMouseXEventTime = Event.TimeStamp;
			}
			for( INT EventIndex=0; EventIndex<MouseYEvents.Num(); EventIndex++ )
			{
				FMouseEvent Event		= MouseYEvents( EventIndex );
				DWORD		DeltaTicks	= Event.TimeStamp - LastMouseYEventTime;
				ViewportClient->InputAxis( this, 0, KEY_MouseY, Event.Delta, DeltaTicks / 1000.f );
				LastMouseYEventTime = Event.TimeStamp;
			}
		}
	}

	if( (bCapturingJoystickInput || ViewportClient->RequiresUncapturedAxisInput()) && FocusWindow == Window )
	{
		for(INT JoystickIndex = 0;JoystickIndex < USDLClient::Joysticks.Num();JoystickIndex++)
		{
			DIJOYSTATE2 State;
			XINPUT_STATE XIstate;
			FJoystickInfo& JoystickInfo = USDLClient::Joysticks(JoystickIndex);
			UBOOL bIsConnected = FALSE;

			ZeroMemory( &XIstate, sizeof(XIstate) );
			ZeroMemory( &State, sizeof(State) );

			if ( JoystickInfo.DirectInput8Joystick )
			{
				// Focus issues with Viewports: Force gamepad input
				JoystickInfo.DirectInput8Joystick->Unacquire();
				JoystickInfo.DirectInput8Joystick->SetCooperativeLevel(GetForegroundWindow(),DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
				bIsConnected = ( SUCCEEDED(JoystickInfo.DirectInput8Joystick->Acquire()) && SUCCEEDED(JoystickInfo.DirectInput8Joystick->Poll()) );
				if( bIsConnected && SUCCEEDED(JoystickInfo.DirectInput8Joystick->GetDeviceState(sizeof(DIJOYSTATE2), &State)) )
				{
					// Store state
					JoystickInfo.PreviousState = State;
				}
				else
				{
					// if failed to get device state, use previous one.
					// this seems to happen quite frequently unfortunately :(
					State = JoystickInfo.PreviousState;
				}
			}
			else if ( JoystickIndex < JOYSTICK_NUM_XINPUT_CONTROLLERS )
			{
				// Simply get the state of the controller from XInput.
				bIsConnected = ( XInputGetState( JoystickIndex, &XIstate ) == ERROR_SUCCESS ) ? TRUE : FALSE;
			}

			if ( bIsConnected )
			{
				// see the USDLClient::USDLClient calls below for which slots in this array map to which names
				// 1 means pressed, 0 means not pressed
				UBOOL CurrentStates[MAX_JOYSTICK_BUTTONS] = {0};

				if( JoystickInfo.JoystickType == JOYSTICK_Xbox_Type_S )
				{
					// record our current button pressed state
					for (INT ButtonIndex = 0; ButtonIndex < 12; ButtonIndex++)
					{
						CurrentStates[ButtonIndex] = State.rgbButtons[ButtonIndex];
					}
					CurrentStates[12] = State.rgdwPOV[0] == 0;
					CurrentStates[13] = State.rgdwPOV[0] == 18000;
					CurrentStates[14] = State.rgdwPOV[0] == 27000;
					CurrentStates[15] = State.rgdwPOV[0] == 9000;

					// Axis, convert range 0..65536 set up in EnumAxesCallback to +/- 1.
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_LeftX	, (State.lX  - 32768.f) / 32768.f, DeltaTime, TRUE );
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_LeftY	, -(State.lY  - 32768.f) / 32768.f, DeltaTime, TRUE );
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightX	, (State.lRx - 32768.f) / 32768.f, DeltaTime, TRUE );
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightY	, (State.lRy - 32768.f) / 32768.f, DeltaTime, TRUE );
				}
				// Support X360 controller
				else if( JoystickInfo.JoystickType == JOYSTICK_X360 )
				{
					CurrentStates[Client->X360ToXboxControllerMapping[0]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_A;
					CurrentStates[Client->X360ToXboxControllerMapping[1]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_B;
					CurrentStates[Client->X360ToXboxControllerMapping[2]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_X;
					CurrentStates[Client->X360ToXboxControllerMapping[3]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_Y;
					CurrentStates[Client->X360ToXboxControllerMapping[4]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER;
					CurrentStates[Client->X360ToXboxControllerMapping[5]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER;
					CurrentStates[Client->X360ToXboxControllerMapping[6]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_BACK;
					CurrentStates[Client->X360ToXboxControllerMapping[7]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_START;
					CurrentStates[Client->X360ToXboxControllerMapping[8]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB;
					CurrentStates[Client->X360ToXboxControllerMapping[9]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB;

					CurrentStates[Client->X360ToXboxControllerMapping[10]] = XIstate.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
					CurrentStates[Client->X360ToXboxControllerMapping[11]] = XIstate.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;

					// record our current button pressed state
					CurrentStates[Client->X360ToXboxControllerMapping[12]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_UP;
					CurrentStates[Client->X360ToXboxControllerMapping[13]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN;
					CurrentStates[Client->X360ToXboxControllerMapping[14]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT;
					CurrentStates[Client->X360ToXboxControllerMapping[15]] = XIstate.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT;

					// Axis, convert range -32768..+32767 set up in EnumAxesCallback to +/- 1.
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_LeftX	, XIstate.Gamepad.sThumbLX / 32768.f, DeltaTime, TRUE );
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_LeftY	, XIstate.Gamepad.sThumbLY / 32768.f, DeltaTime, TRUE );
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightX, XIstate.Gamepad.sThumbRX / 32768.f, DeltaTime, TRUE );
					// this needs to be inverted as the XboxTypeS axis are flipped from the "norm"
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightY, -XIstate.Gamepad.sThumbRY / 32768.f, DeltaTime, TRUE );

					// Now update any waveform data
					UForceFeedbackManager* Manager = ViewportClient->GetForceFeedbackManager(JoystickIndex);
					if (Manager != NULL)
					{
						Manager->ApplyForceFeedback(JoystickIndex,DeltaTime);
					}
				}
				else if( JoystickInfo.JoystickType == JOYSTICK_PS2_Old_Converter || JoystickInfo.JoystickType == JOYSTICK_PS2_New_Converter )
				{
					// PS2 controller has to be mapped funny, since we use Xbox button mapping below
					for (INT ButtonIndex = 0; ButtonIndex < 12; ButtonIndex++)
					{
						CurrentStates[Client->PS2ToXboxControllerMapping[ButtonIndex]] = State.rgbButtons[ButtonIndex];
					}

					CurrentStates[12] = State.rgdwPOV[0] == 0;
					CurrentStates[13] = State.rgdwPOV[0] == 18000;
					CurrentStates[14] = State.rgdwPOV[0] == 27000;
					CurrentStates[15] = State.rgdwPOV[0] == 9000;

					// Axis, convert range 0..65536 set up in EnumAxesCallback to +/- 1.
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_LeftX			, (State.lX  - 32768.f) / 32768.f, DeltaTime, TRUE );
					ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_LeftY			, (State.lY  - 32768.f) / 32768.f, DeltaTime, TRUE );
					if( JoystickInfo.JoystickType == JOYSTICK_PS2_Old_Converter )
					{
						ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightX, (State.lRz - 32768.f) / 32768.f, DeltaTime, TRUE );
						ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightY, (State.lZ  - 32768.f) / 32768.f, DeltaTime, TRUE );
					}
					else
					{
						ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightX, (State.lZ  - 32768.f) / 32768.f, DeltaTime, TRUE );
						ViewportClient->InputAxis( this, JoystickInfo.ControllerId, KEY_XboxTypeS_RightY, (State.lRz - 32768.f) / 32768.f, DeltaTime, TRUE );
					}
				}

				const DOUBLE CurrentTime = appSeconds();

				// Buttons (treated as digital buttons).
				for (INT ButtonIndex = 0; ButtonIndex < MAX_JOYSTICK_BUTTONS; ButtonIndex++)
				{
					if (CurrentStates[ButtonIndex] != JoystickInfo.JoyStates[ButtonIndex])
					{
						ViewportClient->InputKey(this, JoystickInfo.ControllerId, Client->JoyNames[ButtonIndex], CurrentStates[ButtonIndex] ? IE_Pressed : IE_Released, 1.f, TRUE );
						if ( CurrentStates[ButtonIndex] != 0 )
						{
							// this button was pressed - set the button's NextRepeatTime to the InitialButtonRepeatDelay
							JoystickInfo.NextRepeatTime[ButtonIndex] = CurrentTime + Client->InitialButtonRepeatDelay;
						}
					}
					else if ( CurrentStates[ButtonIndex] != 0 && JoystickInfo.NextRepeatTime[ButtonIndex] <= CurrentTime )
					{
						// it is time to generate an IE_Repeat event for this joystick button
						ViewportClient->InputKey(this, JoystickInfo.ControllerId, Client->JoyNames[ButtonIndex], IE_Repeat, 1.f, TRUE );

						// set the button's NextRepeatTime to the ButtonRepeatDelay
						JoystickInfo.NextRepeatTime[ButtonIndex] = CurrentTime + Client->ButtonRepeatDelay;
					}
				}

				// update last frames state
				appMemcpy(JoystickInfo.JoyStates, CurrentStates, sizeof(JoystickInfo.JoyStates));
			}
		}
	}

	// Process keyboard input.

	for( UINT KeyIndex = 0;KeyIndex < 256;KeyIndex++ )
	{
		FName* KeyName = Client->KeyMapVirtualToName.Find(KeyIndex);

		if(  KeyName )
		{
			UBOOL NewKeyState = ::GetKeyState(KeyIndex) & 0x8000;

			// wxWindows does not let you tell the left and right shift apart, so the problem is pressing the right shift
			// results in a left shift event. Then this code looks to see if left shift is down, and it isn't, so it calls
			// a Released event straight away. This code means that both shift have to be up to generate a Release event.
			// This isn't perfect, but means you can use the right shift as a modifier in the editor etc.
			if(KeyIndex == VK_RSHIFT)
			{
				NewKeyState = NewKeyState || ::GetKeyState(VK_LSHIFT) & 0x8000;
			}
			else if(KeyIndex == VK_LSHIFT)
			{
				NewKeyState = NewKeyState || ::GetKeyState(VK_RSHIFT) & 0x8000;
			}


			if (*KeyName != KEY_LeftMouseButton 
			&&  *KeyName != KEY_RightMouseButton 
			&&  *KeyName != KEY_MiddleMouseButton 
			&&	*KeyName != KEY_ThumbMouseButton)
			{
				if( !NewKeyState && KeyStates[KeyIndex] )
				{
					ViewportClient->InputKey(this,0,*KeyName,IE_Released);
					KeyStates[KeyIndex] = 0;
				}
			}
			else if ( GIsGame && KeyStates[KeyIndex] )
			{
				//@todo. The Repeat event should really be sent in both editor and game,
				// but the editor viewport input handlers need to be updated accordingly.
				// This would involve changing the lock mouse to windows functionality 
				// (which does not check the button for a press event, but simply 
				// captures if the mouse button state is true - which is the case for
				// repeats). It would also require verifying each function makes no 
				// assumptions about what event is passed in.
				ViewportClient->InputKey(this, 0, *KeyName, IE_Repeat);
			}
		}
	}

#if WITH_IME
	// Tick/init the input method editor
	bSupportsIME = CheckIMESupport( Window );
#endif
#endif
}

//
//	FSDLViewport::HandlePossibleSizeChange
//
void FSDLViewport::HandlePossibleSizeChange()
{
	if (Window != NULL)
	{
		const UINT NewSizeX = Window->w;
		const UINT NewSizeY = Window->h;

		if(!IsFullscreen() && (NewSizeX != GetSizeX() || NewSizeY != GetSizeY()))
		{
			Resize( NewSizeX, NewSizeY, 0 );

			if(ViewportClient)
				ViewportClient->ReceivedFocus(this);
		}
	}
}


FName FSDLViewport::MapMouseButtonToName(const Uint8 Button)
{
	FName Key;
	if( Button == SDL_BUTTON_LEFT)
	{
		Key = KEY_LeftMouseButton;
	}
	else if( Button == SDL_BUTTON_MIDDLE)
	{
		Key = KEY_MiddleMouseButton;
	}
	else if( Button == SDL_BUTTON_RIGHT)
	{
		Key = KEY_RightMouseButton;
	}
	else if( Button == SDL_BUTTON_WHEELUP)
	{
		Key = KEY_MouseScrollUp;
	}
	else if( Button == SDL_BUTTON_WHEELDOWN)
	{
		Key = KEY_MouseScrollDown;
	}
	else if( Button == Client->ThumbMouseButtonMapping )
	{
		Key = KEY_ThumbMouseButton;
	}

	return Key;
}


//
//	FSDLViewport::HandleEvent - Main viewport window function.
//
void FSDLViewport::HandleEvent(const SDL_Event &Event)
{
	if ((!ViewportClient) || (!Client) || (!Window))
	{
		return;
	}

	// Process any enqueued UpdateModifierState requests.
	if ( bUpdateModifierStateEnqueued )
	{
		UpdateModifierState();
	}

	// Helper class to aid in sending callbacks, but still let each message return in their case statements
	class FCallbackHelper
	{
		FViewport* Viewport;
	public:
		FCallbackHelper(FViewport* InViewport, UINT InMessage) 
		:	Viewport( InViewport )
		{ 
			GCallbackEvent->Send( CALLBACK_PreWindowsMessage, Viewport, InMessage ); 
		}
		~FCallbackHelper() 
		{ 
			GCallbackEvent->Send( CALLBACK_PostWindowsMessage, Viewport, 0 ); 
		}
	};

	// Message handler.
    const UINT Message = (UINT) Event.type;
	switch(Message)
	{
		case SDL_QUIT:
			ViewportClient->CloseRequested(this);
			break;

		case SDL_VIDEOEXPOSE:
			ViewportClient->RedrawRequested(this);
			break;

		case SDL_ACTIVEEVENT:
			if (Event.active.state & SDL_APPINPUTFOCUS)
			{
				if (Event.active.gain)
					ViewportClient->ReceivedFocus(this);
				else
					ViewportClient->LostFocus(this);
			}
			UpdateModifierState();
			break;

		case SDL_MOUSEMOTION:
			if (!bMouseIsGrabbed && Client->IgnoreUngrabbedMouse)
			{
				break;
			}

			if( !bCapturingMouseInput )
			{
				// the destruction of this will send the PostWindowsMessage callback
				FCallbackHelper CallbackHelper(this, Message);

				const INT	X = (INT)Event.motion.x;
				const INT	Y = (INT)Event.motion.y;
				ViewportClient->MouseMove(this,X,Y);
				bMouseHasMoved = 1;
			}
			break;

		case SDL_KEYDOWN:
			{
				// the destruction of this will send the PostWindowsMessage callback
				FCallbackHelper CallbackHelper(this, Message);

				// Get key code.
				FName* Key = Client->KeyMapVirtualToName.Find(Event.key.keysym.sym);
				if( !Key )
				{
					break;
				}

				// Update the cached key state.
				const UINT KeyCode = (UINT) Event.key.keysym.sym;
				UBOOL OldKeyState = KeyStates[KeyCode];
				KeyStates[KeyCode] = TRUE;

				// Send key to input system.
				if( *Key==KEY_Enter && (Event.key.keysym.mod & KMOD_ALT) && !Client->IgnoreAltEnter )
				{
					Resize(GetSizeX(),GetSizeY(),!IsFullscreen());

					// enable mouse capture
					//@fixme - but this is undesired if the UI is active, since it will have released mouse capture.
					// currently this is hidden by the fact that UGameEngine::Tick() calls UpdateMouseCapture every frame
					// to guarantee that the mouse capture state is up to date, but if that call is removed for optimization,
					// this call to CaptureMouseInput() will need to be updated to be aware of other factors
					CaptureMouseInput(TRUE);
				}
				else if( *Key==KEY_G && (Event.key.keysym.mod & KMOD_CTRL) && !Client->IgnoreCtrlG )
				{
					if ((Window->flags & SDL_FULLSCREEN) == 0)   // don't touch locking if we're fullscreen.
					{
						LockMouseToWindow(!bMouseIsGrabbed);
					}
				}
				else
				{
					ViewportClient->InputKey(this,0,*Key,OldKeyState ? IE_Repeat : IE_Pressed);
				}

				if (Event.key.keysym.unicode != 0)
				{
					ViewportClient->InputChar(this,0,(TCHAR)Event.key.keysym.unicode);
				}
			}
			break;

		case SDL_KEYUP:
			{
				// the destruction of this will send the PostWindowsMessage callback
				FCallbackHelper CallbackHelper(this, Message);

				// Get key code.
				FName* Key = Client->KeyMapVirtualToName.Find(Event.key.keysym.sym);
				if( !Key )
				{
					break;
				}

				// Update the cached key state.
				const UINT KeyCode = (UINT) Event.key.keysym.sym;
				KeyStates[KeyCode] = FALSE;

				// Send key to input system.
				ViewportClient->InputKey(this,0,*Key,IE_Released);
			}
			break;

		#if 0  // !!! FIXME
		case WM_LBUTTONDBLCLK:
		case WM_RBUTTONDBLCLK:
		case WM_MBUTTONDBLCLK:
		case WM_XBUTTONDBLCLK:
			{		
				// the destruction of this will send the PostWindowsMessage callback
				FCallbackHelper CallbackHelper(this, Message);

				FName Key;
				if( Message == WM_LBUTTONDBLCLK )
					Key = KEY_LeftMouseButton;
				else
				if( Message == WM_MBUTTONDBLCLK )
					Key = KEY_MiddleMouseButton;
				else 
				if( Message == WM_RBUTTONDBLCLK )
					Key = KEY_RightMouseButton;
				else
				if( Message == WM_XBUTTONDBLCLK )
				{
					Key = KEY_ThumbMouseButton;
				}
				
				if(ViewportClient)
				{
					::SetFocus( Window );			// Focus issues with Viewports: Force focus on Window
					ViewportClient->InputKey(this,0,Key,IE_DoubleClick);
				}
			}			
			bMouseHasMoved = 0;
			return 0;
		#endif

		case SDL_MOUSEBUTTONDOWN:
			{
				// the destruction of this will send the PostWindowsMessage callback
				FCallbackHelper CallbackHelper(this, Message);

				FName Key = MapMouseButtonToName(Event.button.button);
				if (Key != NAME_None)
				{
					ViewportClient->InputKey(this,0,Key,IE_Pressed);
				}
			}
			bMouseHasMoved = 0;
			break;

		case SDL_MOUSEBUTTONUP:
			{
				// the destruction of this will send the PostWindowsMessage callback
				FCallbackHelper CallbackHelper(this, Message);

				// allow mouse capture to resume after resizing
				PreventCapture = 0;

				FName Key = MapMouseButtonToName(Event.button.button);
				if (Key != NAME_None)
				{
					ViewportClient->InputKey(this,0,Key,IE_Released);
				}
			}
			break;

		// !!! FIXME: handle this.
		#if 0
		case SDL_VIDEORESIZE:
			if ( !bPerformingSize )
			{
				if(bCapturingMouseInput)
				{
					CaptureMouseInput(FALSE);
					CaptureMouseInput(TRUE);
				}
				// Show mouse cursor if we're being minimized.
				if( SIZE_MINIMIZED == wParam )
				{
					CaptureMouseInput( FALSE );
					Minimized = true;
					Maximized = false;
				}
				else if( SIZE_MAXIMIZED == wParam )
				{
					Minimized = false;
					Maximized = true;
					HandlePossibleSizeChange();
				}
				else if( SIZE_RESTORED == wParam )
				{
					if( Maximized )
					{
						Maximized = false;
						HandlePossibleSizeChange();
					}
					else if( Minimized)
					{
						Minimized = false;
						HandlePossibleSizeChange();
					}
					else
					{
						// Game:
						// If we're neither maximized nor minimized, the window size 
						// is changing by the user dragging the window edges.  In this 
						// case, we don't reset the device yet -- we wait until the 
						// user stops dragging, and a WM_EXITSIZEMOVE message comes.
						if(!Resizing)
							HandlePossibleSizeChange();
					}
				}
			}
			break;
		#endif

		default:
			break;
	}
}

/*
 * Resends the state of the modifier keys (Ctrl, Shift, Alt).
 * Used when receiving focus, otherwise these keypresses may
 * be lost to some other process in the system.
 */
void FSDLViewport::UpdateModifierState()
{
	STUBBED("Editor thing?");
#if 0
	if ( GShouldEnqueueModifierStateUpdates )
	{
		bUpdateModifierStateEnqueued = TRUE;
	}
	else
	{
		// Clear any enqueued UpdateModifierState requests.
		bUpdateModifierStateEnqueued = FALSE;
		UpdateModifierState( VK_LCONTROL );
		UpdateModifierState( VK_RCONTROL );
		UpdateModifierState( VK_LSHIFT );
		UpdateModifierState( VK_RSHIFT );
		UpdateModifierState( VK_LMENU );
		UpdateModifierState( VK_RMENU );
	}
#endif
}

/*
 * Resends the state of the specified key to the viewport client.
 * It would've been nice to call InputKey only if the current state differs from what 
 * FEditorLevelViewportClient::Input thinks, but I can't access that here... :/
 */
void FSDLViewport::UpdateModifierState( INT VirtKey )
{
STUBBED("Editor thing?");
#if 0
	if ( !ViewportClient || !Client )
	{
		return;
	}

	FName* Key = Client->KeyMapVirtualToName.Find( (SDLKey) VirtKey );
	if (!Key)
	{
		return;
	}

	KeyStates[VirtKey] = FALSE;
	INT bDown = (::GetKeyState(VirtKey) & 0x8000) ? TRUE : FALSE;
	ViewportClient->InputKey(this, 0, *Key, bDown ? IE_Pressed : IE_Released );
#endif
}


void FSDLViewport::RunSDLEventQueue()
{
	if (Window != NULL)
	{
		SDL_Event Event;

		if( !ViewportClient || !Client->ProcessWindowsMessages )
		{
			if ( bUpdateModifierStateEnqueued )
			{
				UpdateModifierState();
			}

			// Just flush the SDL event queue and return.
			while (SDL_PollEvent(&Event)) { /* no-op */ }
		}
		else
		{
			while (SDL_PollEvent(&Event))
			{
				HandleEvent(Event);
			}
		}
	}
}

