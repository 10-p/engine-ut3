/*=============================================================================
	SDLDrv.h: Unreal viewport and platform driver for Simple Directmedia Layer.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef _INC_SDLDRV
#define _INC_SDLDRV

/**
 * The joystick support is hardcoded to either handle an Xbox 1 Type S controller or
 * a PlayStation 2 Dual Shock controller plugged into a PC.
 *
 * See http://www.redcl0ud.com/xbcd.html for Windows drivers for Xbox 1 Type S.
 */

/** This is how many joystick buttons are supported. Must be less than 256 */
#define MAX_JOYSTICK_BUTTONS		16

#define SAFE_RELEASE(p) { if(p) { (p)->Release(); (p)=NULL; } }

// Unreal includes.
#include "Engine.h"

#include "SDL.h"

// Catch old SDL headers here.
#if (!SDL_VERSION_ATLEAST(1, 2, 11))
#error Your SDL headers are too old. Install at least 1.2.11.
#endif


// Forward declarations.
class FSDLViewport;

/**
 * Joystick types supported by console controller emulation.	
 */
enum EJoystickType
{
	JOYSTICK_None,
	JOYSTICK_PS2_Old_Converter,
	JOYSTICK_PS2_New_Converter,
	JOYSTICK_X360,
	JOYSTICK_Xbox_Type_S
};

#define JOYSTICK_NUM_XINPUT_CONTROLLERS	4

/**
 * Information about a joystick.
 */
struct FJoystickInfo
{
	int writeme;
#if 0  // !!! FIXME
	/** The DirectInput interface to this Joystick. NULL for XInput controllers or if it's unplugged. */
	LPDIRECTINPUTDEVICE8 DirectInput8Joystick;

	/** The joystick's type. */
	EJoystickType JoystickType;

	/** The joystick's controller ID. All XInput controllers are set to JOYSTICK_X360. */
	INT ControllerId;

	/** Last frame's joystick button states, so we only send events on edges */
	UBOOL JoyStates[MAX_JOYSTICK_BUTTONS];

	/** Next time a IE_Repeat event should be generated for each button */
	DOUBLE NextRepeatTime[MAX_JOYSTICK_BUTTONS];

	/** Store previous joy state. Sometimes DInput fails to query joystick, we don't want to have negative impacts such as zero acceleration */
	DIJOYSTATE2 PreviousState;

	/** Device GUID */
	GUID DeviceGUID;
#endif
};

//
//	USDLClient - SDL-specific client code.
//
class USDLClient : public UClient
{
	DECLARE_CLASS(USDLClient,UClient,CLASS_Transient|CLASS_Config,SDLDrv)

	// Static variables.
	static TArray<FSDLViewport*>	Viewports;
	static TArray<FJoystickInfo> Joysticks;

	// Variables.
	UEngine*							Engine;
	FString								WindowClassName;

	TMap<SDLKey,FName>					KeyMapVirtualToName;
	TMap<FName,SDLKey>					KeyMapNameToVirtual;

	/** A quick lookup to map PS2 controller button indices to Xbox controller button indices */
	BYTE					PS2ToXboxControllerMapping[MAX_JOYSTICK_BUTTONS];
	/** A quick lookup to map X360 XInput controller button indices to Xbox controller button indices */
	BYTE					X360ToXboxControllerMapping[MAX_JOYSTICK_BUTTONS];
	/** An array of FNames that are sent to the input system. Maps Xbox button indices to FNames */
	FName					JoyNames[MAX_JOYSTICK_BUTTONS];

	/** Whether attached viewports process windows messages or not */
	UBOOL								ProcessWindowsMessages;

	// Audio device.
	UClass*								AudioDeviceClass;
	UAudioDevice*						AudioDevice;

	// !!! FIXME: fill in some of these from UE2.
	UBOOL UseJoystick;
	UBOOL MacAllowCommandQKeys;
	UBOOL MacFakeMouseButtons;
	UBOOL MacKeepAllScreensOn;
	UBOOL IgnoreUngrabbedMouse;
	UBOOL IgnoreCtrlG;
	UBOOL IgnoreAltEnter;
    INT ThumbMouseButtonMapping;
	//new(GetClass(),TEXT("JoystickNumber"),       RF_Public)UIntProperty(CPP_PROPERTY(JoystickNumber),        TEXT("Joystick"), CPF_Config );
	//new(GetClass(),TEXT("JoystickHatNumber"),    RF_Public)UIntProperty(CPP_PROPERTY(JoystickHatNumber),     TEXT("Joystick"), CPF_Config );
	//new(GetClass(),TEXT("StartupFullscreen"),    RF_Public)UBoolProperty(CPP_PROPERTY(StartupFullscreen),    TEXT("Display"),  CPF_Config );
	//new(GetClass(),TEXT("ScaleJBX"),             RF_Public)UFloatProperty(CPP_PROPERTY(ScaleJBX),            TEXT("Joystick"), CPF_Config );
	//new(GetClass(),TEXT("ScaleJBY"),             RF_Public)UFloatProperty(CPP_PROPERTY(ScaleJBY),            TEXT("Joystick"), CPF_Config );
	//new(GetClass(),TEXT("IgnoreHat"),            RF_Public)UBoolProperty(CPP_PROPERTY(IgnoreHat),            TEXT("Joystick"), CPF_Config );
	//new(GetClass(),TEXT("AllowUnicodeKeys"),     RF_Public)UBoolProperty(CPP_PROPERTY(AllowUnicodeKeys),     TEXT("Display"),  CPF_Config );
	//new(GetClass(),TEXT("TextToSpeechFile"),     RF_Public)UStrProperty(CPP_PROPERTY(TextToSpeechFile),      TEXT("Display"),  CPF_Config );
	//new(GetClass(),TEXT("MacNativeTextToSpeech"),RF_Public)UBoolProperty(CPP_PROPERTY(MacNativeTextToSpeech),TEXT("Display"),  CPF_Config );

	// Constructors.
	USDLClient();
	void StaticConstructor();

	// UObject interface.
	virtual void Serialize(FArchive& Ar);
	virtual void FinishDestroy();
	virtual void ShutdownAfterError();

	// UClient interface.
	virtual void Init(UEngine* InEngine);
	virtual void Tick( FLOAT DeltaTime );
	/**
	 * PC only, debugging only function to prevent the engine from reacting to OS messages. Used by e.g. the script
	 * debugger to avoid script being called from within message loop (input).
	 *
	 * @param InValue	If FALSE disallows OS message processing, otherwise allows OS message processing (default)
	 */
	virtual void AllowMessageProcessing( UBOOL InValue ) { ProcessWindowsMessages = InValue; }

	virtual FViewportFrame* CreateViewportFrame(FViewportClient* ViewportClient,const TCHAR* InName,UINT SizeX,UINT SizeY,UBOOL Fullscreen = 0);
	virtual FViewport* CreateWindowChildViewport(FViewportClient* ViewportClient,void* ParentWindow,UINT SizeX=0,UINT SizeY=0,INT InPosX = -1, INT InPosY = -1);
	virtual void CloseViewport(FViewport* Viewport);

	virtual class UAudioDevice* GetAudioDevice() { return AudioDevice; }
		
	/** Function to immediately stop any force feedback vibration that might be going on this frame. */
	virtual void ForceClearForceFeedback();

	/**
	 * Toggles accessibility shortcut keys on and off
	 * 
	 * @param State - TRUE to enable shortcuts, FALSE to disable
	 */
	void AllowAccessibilityShortcutKeys( UBOOL AllowKeys );

	/**
	 * Retrieves the name of the key mapped to the specified character code.
	 *
	 * @param	KeyCode	the key code to get the name for; should be the key's ANSI value
	 */
	virtual FName GetVirtualKeyName( INT KeyCode ) const;

private:
	static void UnrealSDLAtExitHandler();
};

/**
 * An SDL implementation of FViewport and FViewportFrame.
 */
class FSDLViewport : public FViewportFrame, public FViewport
{
public:

	enum EForceCapture		{EC_ForceCapture};

	/**
	 * Minimal initialization constructor.
	 */
	FSDLViewport(
		USDLClient* InClient,
		FViewportClient* InViewportClient,
		const TCHAR* InName,
		UINT InSizeX,
		UINT InSizeY,
		UBOOL InFullscreen,
		INT InPosX = -1,
		INT InPosY = -1
		);

	// FViewport interface.
	virtual void* GetWindow() { return Window; }

	virtual void CaptureMouseInput(UBOOL Capture,UBOOL bLockMouse=TRUE);
	virtual void LockMouseToWindow(UBOOL bLock);
	virtual UBOOL KeyState(FName Key) const;

	virtual UBOOL CaptureJoystickInput(UBOOL Capture);

	virtual INT GetMouseX();
	virtual INT GetMouseY();
	virtual void GetMousePos( FIntPoint& MousePosition );
	virtual void SetMouse(INT x, INT y);

	virtual UBOOL MouseHasMoved() { return bMouseHasMoved; }

	virtual void InvalidateDisplay();

	virtual FViewportFrame* GetViewportFrame();
	void ProcessInput( FLOAT DeltaTime );

	// FViewportFrame interface.
	virtual FViewport* GetViewport() { return this; }
	virtual void Resize(UINT NewSizeX,UINT NewSizeY,UBOOL NewFullscreen,INT InPosX = -1, INT InPosY = -1);

	// FSDLViewport interface.
	void Destroy();
	void ShutdownAfterError();	

private:

	// Viewport state.
	USDLClient*				Client;
	SDL_Surface*			Window;

	FString					Name;

	UBOOL					Minimized;
	UBOOL					Maximized;
	UBOOL					Resizing;			// TRUE when the user is resizing by dragging
	UBOOL					PreventCapture;
	UBOOL					bPerformingSize;	// TRUE when the game is resizing insde Resize()

	UBOOL					KeyStates[256];
	UBOOL					bMouseHasMoved;

	// Info saved during captures and fullscreen sessions.
	UBOOL					bMouseIsGrabbed;
	UBOOL					bCapturingMouseInput;
	UBOOL					bCapturingJoystickInput;
	UBOOL					bLockingMouseToWindow;

	/** Last time in ms (arbitrarily based) we received an input event for mouse x axis */
	DWORD					LastMouseXEventTime;
	/** Last time in ms (arbitrarily based) we received an input event for mouse y axis */
	DWORD					LastMouseYEventTime;

	/** If TRUE, an UpdateModifierState() is enqueued. */
	UBOOL					bUpdateModifierStateEnqueued;

	void	HandlePossibleSizeChange();
	void	UpdateModifierState();
	void	UpdateModifierState( INT VirtKey );
	inline void	UpdateMouseIsGrabbed();

	inline FName MapMouseButtonToName(const Uint8 Button);
	void	HandleEvent(const SDL_Event &Event);
	void	RunSDLEventQueue();
};

#endif //_INC_SDLDRV

