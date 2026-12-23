/*=============================================================================
	SDL2Drv.h: Unreal viewport and platform driver on SDL 2 (window, keyboard, mouse).
=============================================================================*/

#ifndef _INC_SDL2DRV
#define _INC_SDL2DRV

// Unreal includes.
#include "Engine.h"

// the launcher has its own main()
#define SDL_MAIN_HANDLED
#include "SDL.h"

class FSDL2Viewport;

#if PLATFORM_WEB
/** In a page: where a window of the toolkit is on the page (its client area's top left, in CSS pixels), the toolkit's
 *  page window it lies in (0 for the main one), how many windows lie under that one, and whether it is shown there; set
 *  by whoever knows the toolkit (UnrealEd). */
extern UBOOL (*GSDL2PageWindowOrigin)( void* ParentWindow, INT& OutX, INT& OutY, INT& OutLayer, INT& OutStack );
/** In a page: a view inside this window of the toolkit was pressed (the toolkit does not hear of it); set as the above. */
extern void (*GSDL2PageWindowPressed)( void* ParentWindow );
/** In a page, where the views and the toolkit both hear every key: whether the keys are the toolkit's now (one of its
 *  controls has the focus); set as the above. */
extern UBOOL (*GSDL2PageToolkitHasKeys)();
/** In a page: the editor's view with this handle (FViewport::GetWindow) is to have the page's canvas. */
void appSDL2GiveCanvasTo( void* Window );
#endif

/** Extra SDL_WindowFlags for the windows viewports create; a renderer that needs its own kind of window sets them. */
extern Uint32 GSDL2WindowFlags;

/** The client's ticks so far (USDL2Client::Tick; it also ticks while a movie is waited for, when the engine's frames stop). */
extern QWORD GSDL2ClientTicks;

//
//	USDL2Client - SDL-specific client code.
//
class USDL2Client : public UClient
{
	DECLARE_CLASS(USDL2Client,UClient,CLASS_Transient|CLASS_Config,SDL2Drv)

	// Static variables.
	static TArray<FSDL2Viewport*>	Viewports;

	/** TRUE when SDL runs on a video driver without a screen (the null renderer's company). */
	static UBOOL					bNoDisplay;

	/**
	 * Fullscreen is borderless: the window over its display, at the display's own resolution, and the game at
	 * that size. FALSE: exclusive fullscreen, a display mode of the game's own.
	 * [SDL2Drv.SDL2Client] BorderlessFullscreen in the engine's ini; -exclusivefullscreen and -borderless.
	 */
	static UBOOL					bBorderlessFullscreen;

	// Variables.
	UEngine*				Engine;

	/** SDL key code to the engine's key name, and back. */
	TMap<INT,FName>			KeyMapVirtualToName;
	TMap<FName,INT>			KeyMapNameToVirtual;

	/** Whether attached viewports process window events or not */
	UBOOL					ProcessWindowsMessages;

	// Audio device.
	UClass*					AudioDeviceClass;
	UAudioDevice*			AudioDevice;

	// Constructors.
	USDL2Client();
	void StaticConstructor();

	// UObject interface.
	virtual void Serialize(FArchive& Ar);
	virtual void FinishDestroy();
	virtual void ShutdownAfterError();

	// UClient interface.
	virtual void Init(UEngine* InEngine);
	virtual void Tick( FLOAT DeltaTime );
	virtual void AllowMessageProcessing( UBOOL InValue ) { ProcessWindowsMessages = InValue; }

	virtual FViewportFrame* CreateViewportFrame(FViewportClient* ViewportClient,const TCHAR* InName,UINT SizeX,UINT SizeY,UBOOL Fullscreen = 0);
	virtual FViewport* CreateWindowChildViewport(FViewportClient* ViewportClient,void* ParentWindow,UINT SizeX=0,UINT SizeY=0,INT InPosX = -1, INT InPosY = -1);
	virtual void CloseViewport(FViewport* Viewport);

	virtual class UAudioDevice* GetAudioDevice() { return AudioDevice; }

	/** Function to immediately stop any force feedback vibration that might be going on this frame. */
	virtual void ForceClearForceFeedback() {}

	/**
	 * Retrieves the name of the key mapped to the specified character code.
	 *
	 * @param	KeyCode	the key code to get the name for; should be the key's ANSI value
	 */
	virtual FName GetVirtualKeyName( INT KeyCode ) const;

	/** The viewport that owns an SDL window, or NULL. */
	FSDL2Viewport* FindViewport( Uint32 WindowID ) const;

	/** Game pads (SDL2Pads.cpp). */
	void InitPads();
	void ExitPads();
	void PadAdded( INT DeviceIndex );
	void PadRemoved( INT InstanceID );
	void ReadPads( FSDL2Viewport* Viewport, FLOAT DeltaTime );
	/** a pad's two motors, 0 to 65535 each, for as long as the levels hold */
	void SetPadRumble( INT PadIndex, WORD Left, WORD Right, FLOAT HoldSeconds );
	/** The port of the pad with this SDL instance id, or INDEX_NONE. */
	INT PadPort( INT InstanceID ) const;

	/** Android's on-screen pad, a virtual SDL controller (SDL2Android.cpp; nothing elsewhere). */
	void InitTouchPad();
	void ExitTouchPad();
	void FeedTouchPad();
	UBOOL IsTouchPad( INT InstanceID ) const;
	/** The on-screen pad's SDL device index, or INDEX_NONE. */
	INT TouchPadDeviceIndex() const;
	void PublishTouchPadState();
	/** Android: gyro aiming turns player one's view in play. */
	void ApplyGyro( FLOAT DeltaTime );
	/** Android's Back: whether it has nothing left to go back to (the front end's main menu), and the activity's question whether to exit. */
	UBOOL BackLeavesGame();
	void AskToExit();
	/** Android: the app goes into the background and comes back (the window's surface goes and comes). */
	void EnterBackground();
	void WaitInBackground();
	void EnterForeground();
	/** Where the system has a screen keyboard: text input, and with it the keyboard, while something takes typing. */
	void UpdateTextInput();
};

/** Whether the menus are up (the front end, or a scene that shows the cursor on top), and which; else "play". */
UBOOL SDL2MenusUp( const TCHAR** OutWhy );

/** A mouse press the viewport passed on, where in the viewport (for the screen keyboard: SDL2Android.cpp). */
void SDL2NotePointerPress( INT X, INT Y );

/**
 * The force feedback manager of the SDL client's pads: Epic's waveforms worked out as the Xbox 360 manager of the
 * Windows client does (WinDrv's UXnaForceFeedbackManager), given to SDL's rumble by the client. Retail's PC inis
 * name no manager; the client gives a local player this one when a pad is connected.
 */
class USDL2ForceFeedbackManager : public UForceFeedbackManager
{
	DECLARE_CLASS(USDL2ForceFeedbackManager,UForceFeedbackManager,CLASS_Config|CLASS_Transient,SDL2Drv)

	USDL2ForceFeedbackManager()
	{
		bAllowsForceFeedback = 1;
		ScaleAllWaveformsBy = 1.f;
	}

	virtual void ApplyForceFeedback(INT DeviceID,FLOAT DeltaTime);
	virtual void ForceClearWaveformData(INT DeviceID);

	/** the two motors' levels for the waveform as it stands after DeltaTime, and how long they hold */
	void GetRumbleState(FLOAT DeltaTime,WORD& LeftAmount,WORD& RightAmount,FLOAT& HoldSeconds);

private:
	WORD EvaluateFunction(BYTE Function,BYTE Amplitude,FLOAT DeltaTime,FLOAT Duration);
};

/**
 * An SDL implementation of FViewport and FViewportFrame.
 */
class FSDL2Viewport : public FViewportFrame, public FViewport
{
public:

	/**
	 * Minimal initialization constructor.
	 */
	FSDL2Viewport(
		USDL2Client* InClient,
		FViewportClient* InViewportClient,
		const TCHAR* InName,
		UINT InSizeX,
		UINT InSizeY,
		UBOOL InFullscreen,
		INT InPosX = -1,
		INT InPosY = -1,
		void* InParentWindow = NULL
		);

	// FViewport interface.
	/** The SDL window; in a page, a view of the editor answers with its toolkit window (the views share the page's
	 *  canvas, and that is how the renderer tells them apart). */
	virtual void*	GetWindow() { return bPageChild ? ParentWindow : Window; }
	virtual UBOOL	IsFullscreen();

	virtual UBOOL	HasMouseCapture() const { return bCapturingMouseInput; }
	virtual UBOOL	HasFocus() const;
	virtual void	CaptureMouse( UBOOL bCapture );
	virtual void	LockMouseToWindow( UBOOL bLock );
	virtual void	ShowCursor( UBOOL bVisible );

	virtual UBOOL	CaptureJoystickInput(UBOOL Capture);
	virtual UBOOL	KeyState(FName Key) const;
	virtual INT		GetMouseX();
	virtual INT		GetMouseY();
	virtual void	GetMousePos( FIntPoint& MousePosition );
	virtual void	SetMouse(INT x, INT y);
	virtual UBOOL	ShowsSystemCursorForUI() const;
	virtual void	ProcessInput( FLOAT DeltaTime );
	virtual void	InvalidateDisplay();

	virtual FViewportFrame* GetViewportFrame() { return this; }

	// FViewportFrame interface.
	virtual FViewport* GetViewport() { return this; }
	virtual void Resize(UINT NewSizeX,UINT NewSizeY,UBOOL NewFullscreen,INT InPosX = -1, INT InPosY = -1);

	// FSDL2Viewport interface.
	void Destroy();
	void ShutdownAfterError();
	void Tick( FLOAT DeltaTime );
	void HandleEvent( const SDL_Event& Event );
	Uint32 GetWindowID() const { return Window ? SDL_GetWindowID(Window) : 0; }
	UBOOL IsChildWindow() const { return ChildXWindow != 0; }
	void* GetParentWindow() const { return ParentWindow; }
	/** The toolkit's window a child viewport lives in loses its system window (bGone), or has one again. */
	void ParentWindowChanged( UBOOL bGone );
	/** Places the window of a child viewport inside its parent's, and gives the viewport that size. */
	void MoveChildWindow( INT X, INT Y, UINT NewSizeX, UINT NewSizeY );
#if PLATFORM_WEB
	/** In a page: this view takes the pointer and the keys (the page canvas's SDL window) from the view that has them. */
	void TakePageCanvas();
	/** In a page: the canvas over the editor's views, each view's place in it, and the place that takes the pointer. */
	static void PlacePageViews( TArray<FSDL2Viewport*>& Viewports );
	/** In a page: the view of the editor that has the page canvas's SDL window, if any. */
	static FSDL2Viewport* PageCanvasHolder( TArray<FSDL2Viewport*>& Viewports );
	/** In a page: where the view with this window handle is shown in the canvas (GRHIPageViewRect). */
	static UBOOL PageViewRect( void* WindowHandle, INT& OutX, INT& OutY, INT& OutSizeX, INT& OutSizeY );
	/** In a page: how many of the toolkit's windows lie under the view's with this window handle (GRHIPageViewStack). */
	static INT PageViewStack( void* WindowHandle );
	/** In a page: the topmost view of the editor at a place in the canvas, if any. */
	static FSDL2Viewport* PageViewAt( TArray<FSDL2Viewport*>& Viewports, INT X, INT Y );
	/** In a page, before a viewport is drawn: the game's frame takes the shape of what is drawn, a menu's or play's (GWebViewportBeforeDraw). */
	static void WebBeforeDraw( FViewport* InViewport );
#endif
	/** A child viewport takes the keyboard, wherever the pointer goes, until a window of the toolkit is clicked. */
	void TakeKeyboard();
	FViewportClient* GetClient() const { return ViewportClient; }
	/** Lets go of every key and mouse button that is held. */
	void	ReleaseButtons();

private:

	// Viewport state.
	USDL2Client*			Client;
	SDL_Window*				Window;

	/**
	 * A child viewport (the editor's): the window of the toolkit it lives in, where that window's widget is inside
	 * it, and the X window made there for the viewport, which SDL knows as a foreign window.
	 */
	void*					ParentWindow;
	INT						ParentOffsetX;
	INT						ParentOffsetY;
	unsigned long			ChildXWindow;
	/** Where the child window is in its parent, and whether it waits for its parent to have a window again. */
	INT						ChildPosX;
	INT						ChildPosY;
	UBOOL					bChildParked;
	/** In a page: a viewport inside a window of the toolkit (the editor's views), which has no system window there,
	 *  and its size in its parent. */
	UBOOL					bPageChild;
	UINT					PageChildSizeX;
	UINT					PageChildSizeY;
	/** In a page: where this view is on the page (CSS pixels; a size of 0 while it is hidden). */
	INT						PlacedX;
	INT						PlacedY;
	INT						PlacedSizeX;
	INT						PlacedSizeY;
	/** In a page: where this view is in the canvas the views share, and the toolkit's page window it lies in. */
	INT						PageOffsetX;
	INT						PageOffsetY;
	INT						PageLayer;
	/** How many of the toolkit's windows lie under that one. */
	INT						PageStack;
	FString					Name;

	UBOOL					bPerformingSize;	// TRUE when the game is resizing inside Resize()

	/** The window is fullscreen, and in the borderless way. (The renderer is told "fullscreen" only for a display mode of the game's own.) */
	UBOOL					bWindowFullscreen;
	UBOOL					bWindowBorderless;

	/** The size of the window when it is not fullscreen: the resolution that is saved. */
	UINT					WindowedSizeX;
	UINT					WindowedSizeY;

	/** A redraw was asked for (InvalidateDisplay); the client's tick does it. */
	UBOOL					bRedrawPending;

	/** The size the user is giving the window, and when it last changed; the viewport follows once it rests. */
	UINT					PendingSizeX;
	UINT					PendingSizeY;
	DOUBLE					PendingSizeTime;

	/** Where the window was before it went fullscreen (SDL_WINDOWPOS_UNDEFINED: nowhere yet), and its borders. */
	INT						WindowedPosX;
	INT						WindowedPosY;
	INT						WindowedBorderLeft;
	INT						WindowedBorderTop;

	/** SDL key codes and mouse buttons (as key names) that are down. */
	TArray<INT>				KeysDown;
	TArray<FName>			ButtonsDown;
	/** The last press of a mouse button (for double clicks): the button, where, when (the X server's time), and whether it was the second of a double click. */
	INT						LastPressButton;
	INT						LastPressX;
	INT						LastPressY;
	DWORD					LastPressTime;
	UBOOL					bLastPressDouble;
	/** Whether a press is the second of a double click, as Windows decides it (the Windows client's viewport gets those outside the game). */
	UBOOL	IsDoubleClick( const SDL_MouseButtonEvent& Button );

	UBOOL					bCapturingMouseInput;
	UBOOL					bCapturingJoystickInput;
	UBOOL					bMouseLockRequested;

	/** What the system's cursor shows over the viewport; MC_None hides it. */
	EMouseCursor			SystemMouseCursor;
	SDL_Cursor*				Cursors[MC_Hand+1];

	/** Where the mouse is in the window, and its movement since the last ProcessInput. */
	INT						MouseX;
	INT						MouseY;
	INT						MouseDeltaX;
	INT						MouseDeltaY;

	/**
	 * A touch's mouse events (SDL's touch-to-mouse) held back, and the client tick each came in: a touch moves the
	 * pointer, presses and lets go within one tick, and the UI finds the control under the pointer once a tick. Its
	 * press goes in the tick after the pointer moved there, its release in the tick after the press.
	 */
	struct FDeferredTouchEvent
	{
		SDL_Event	Event;
		QWORD		Tick;
	};
	TArray<FDeferredTouchEvent>	DeferredTouchEvents;
	UBOOL					bReplayingTouch;
	void	ReplayTouchEvents();

	void	CreateChildWindow( INT X, INT Y, UINT NewSizeX, UINT NewSizeY );
	void	WindowToViewport( INT& X, INT& Y ) const;
	void	ViewportToWindow( INT& X, INT& Y ) const;
	void	UpdateMouseCursor();
	void	UpdateMouseLock();
	void	SetKeyDown( INT KeyCode, UBOOL bDown );
	void	ButtonEvent( FName Key, UBOOL bDown, UBOOL bDoubleClick = FALSE );
#if PLATFORM_WEB
	/** In a page, the game's viewport: whether the pointer is locked for play rather than free for the menus, and why. */
	UBOOL	WebPointerLocked( const TCHAR** OutWhy = NULL ) const;
	/** What WebPointerLocked last gave (-1: nothing yet), for the -UFRONTLOG line on each change. */
	INT						WebPointerState;
#endif
};

#endif //_INC_SDL2DRV
