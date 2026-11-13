/**
 * UISceneClient used when playing a game.
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class GameUISceneClient extends UISceneClient
	within UIInteraction
	native(UIPrivate)
	config(UI);

`include(Core/Globals.uci)

/**
 * the list of scenes currently open.  A scene corresponds to a top-level UI construct, such as a menu or HUD
 * There is always at least one scene in the stack - the transient scene.  The transient scene is used as the
 * container for all widgets created by unrealscript and is always rendered last.
 */
var	const	transient 							array<UIScene>		ActiveScenes;

/**
 * The mouse cursor that is currently being used.  Updated by scenes & widgets as they change states by calling ChangeMouseCursor.
 */
var	const	transient							UITexture			CurrentMouseCursor;

/**
 * Determines whether the cursor should be rendered.  Set by UpdateMouseCursor()
 */
var	const	transient							bool				bRenderCursor;

/** Cached DeltaTime value from the last Tick() call */
var	const	transient							float				LatestDeltaTime;

/** The time (in seconds) that the last "key down" event was recieved from a key that can trigger double-click events */
var	const	transient							double				DoubleClickStartTime;

/**
 * The location of the mouse the last time a key press was received.  Used to determine when to simulate a double-click
 * event.
 */
var const	transient							IntPoint			DoubleClickStartPosition;

/** Textures for general use by the UI */
var	const	transient							Texture				DefaultUITexture[EUIDefaultPenColor];

/**
 * map of controllerID to list of keys which were pressed when the UI began processing input
 * used to ignore the initial "release" key event from keys which were already pressed when the UI began processing input.
 */
var	const	transient	native					Map_Mirror			InitialPressedKeys{TMap<INT,TArray<FName> >};

/**
 * Indicates that the input processing status of the UI has potentially changed; causes UpdateInputProcessingStatus to be called
 * in the next Tick().
 */
var	const	transient							bool				bUpdateInputProcessingStatus;

/**
* Indicates that the input processing status of the UI has potentially changed; causes UpdateCursorRenderStatus to be called
* in the next Tick().
*/
var const	transient							bool				bUpdateCursorRenderStatus;

/** Controls whether debug input commands are accepted */
var			config								bool				bEnableDebugInput;
/** Controls whether debug information about the scene is rendered */
var			config								bool				bRenderDebugInfo;
/** Controls whether debug information is rendered at the top or bottom of the screen */
var	globalconfig								bool				bRenderDebugInfoAtTop;
/** Controls whether debug information is rendered about the active control */
var	globalconfig								bool				bRenderActiveControlInfo;
/** Controls whether debug information is rendered about the currently focused control */
var	globalconfig								bool				bRenderFocusedControlInfo;
/** Controls whether debug information is rendered about the targeted control */
var	globalconfig								bool				bRenderTargetControlInfo;
/** Controls whether a widget must be visible to become the debug target */
var	globalconfig								bool				bSelectVisibleTargetsOnly;
var	globalconfig								bool				bInteractiveMode;
var	globalconfig								bool				bDisplayFullPaths;
var	globalconfig								bool				bShowWidgetPath;
var	globalconfig								bool				bShowRenderBounds;
var	globalconfig								bool				bShowCurrentState;
var	globalconfig								bool				bShowMousePos;

/**
 * A multiplier value (between 0.0 and 1.f) used for adjusting the transparency of scenes rendered behind scenes which have
 * bRenderParentScenes set to TRUE.  The final alpha used for rendering background scenes is cumulative.
 */
var	config										float				OverlaySceneAlphaModulation;

/**
 * Controls whether a widget can become the scene client's ActiveControl if it isn't in the top-most/focused scene.
 * False allows widgets in background scenes to become the active control.
 */
var	config										bool				bRestrictActiveControlToFocusedScene;

/**
 * For debugging - the widget that is currently being watched.
 */
var	const	transient							UIScreenObject		DebugTarget;

/** Holds a list of all available animations for an object */
var transient array<UIAnimationSeq> AnimSequencePool;

/** Holds a list of UIObjects that have animations being applied to them */
var transient array<UIObject> AnimSubscribers;

/** Will halt the restoring of the menu progression */
var transient bool bKillRestoreMenuProgression;


cpptext
{
	/* =======================================
		FExec interface
	======================================= */
	virtual UBOOL Exec(const TCHAR* Cmd,FOutputDevice& Ar);

	/* === FCallbackEventDevice interface === */
	/**
	 * Called when the viewport has been resized.
	 */
	virtual void Send( ECallbackEventType InType, class FViewport* InViewport, UINT InMessage);

	/* =======================================
		UUISceneClient interface
	======================================= */
	/**
	 * Performs any initialization for the UISceneClient.
	 *
	 * @param	InitialSkin		UISkin that should be set to the initial ActiveSkin
	 */
	virtual void InitializeClient( UUISkin* InitialSkin );

	/**
	 * Changes the active skin to the skin specified, initializes the skin and performs all necessary cleanup and callbacks.
	 * This method should only be called from script.
	 *
	 * @param	NewActiveScene	The skin to activate
	 *
	 * @return	TRUE if the skin was successfully changed.
	 */
	virtual UBOOL ChangeActiveSkin( UUISkin* NewActiveSkin );

	/**
	 * Refreshes all existing UI elements with the styles from the currently active skin.
	 */
	virtual void OnActiveSkinChanged();

	/**
	 * Assigns the viewport that scenes will use for rendering.
	 *
	 * @param	inViewport	the viewport to use for rendering scenes
	 */
	virtual void SetRenderViewport( FViewport* SceneViewport );

	/**
	 * Retrieves the point of origin for the viewport for the scene specified.  This should always be 0,0 during the game,
	 * but may be different in the UI editor if the editor window is configured to have a gutter around the viewport.
	 *
	 * @param	out_ViewportOrigin	[out] will be filled in with the position of the starting point of the viewport.
	 *
	 * @return	TRUE if the viewport origin was successfully retrieved
	 */
	virtual UBOOL GetViewportOrigin( const UUIScene* Scene, FVector2D& out_ViewportOrigin );

	/**
	 * Retrieves the size of the viewport for the scene specified.
	 *
	 * @param	out_ViewportSize	[out] will be filled in with the width & height that the scene should use as the viewport size
	 *
	 * @return	TRUE if the viewport size was successfully retrieved
	 */
	virtual UBOOL GetViewportSize( const UUIScene* Scene, FVector2D& out_ViewportSize );

	/**
	 * Recalculates the matrix used for projecting local coordinates into screen (normalized device)
	 * coordinates.  This method should be called anytime the viewport size or origin changes.
	 */
	virtual void UpdateCanvasToScreen();

	/**
	 * Process an input event which interacts with the in-game scene debugging overlays
	 *
	 * @param	Key		the key that was pressed
	 * @param	Event	the type of event received
	 *
	 * @return	TRUE if the input event was processed; FALSE otherwise.
	 */
	UBOOL DebugInputKey( FName Key, EInputEvent Event );

	/**
	 * Check a key event received by the viewport.
	 *
	 * @param	Viewport - The viewport which the key event is from.
	 * @param	ControllerId - The controller which the key event is from.
	 * @param	Key - The name of the key which an event occured for.
	 * @param	Event - The type of event which occured.
	 * @param	AmountDepressed - For analog keys, the depression percent.
	 * @param	bGamepad - input came from gamepad (ie xbox controller)
	 *
	 * @return	True to consume the key event, false to pass it on.
	 */
	virtual UBOOL InputKey(INT ControllerId,FName Key,EInputEvent Event,FLOAT AmountDepressed=1.f,UBOOL bGamepad=FALSE);

	/**
	 * Check an axis movement received by the viewport.
	 *
	 * @param	Viewport - The viewport which the axis movement is from.
	 * @param	ControllerId - The controller which the axis movement is from.
	 * @param	Key - The name of the axis which moved.
	 * @param	Delta - The axis movement delta.
	 * @param	DeltaTime - The time since the last axis update.
	 *
	 * @return	True to consume the axis movement, false to pass it on.
	 */
	virtual UBOOL InputAxis(INT ControllerId,FName Key,FLOAT Delta,FLOAT DeltaTime, UBOOL bGamepad=FALSE);

	/**
	 * Check a character input received by the viewport.
	 *
	 * @param	Viewport - The viewport which the axis movement is from.
	 * @param	ControllerId - The controller which the axis movement is from.
	 * @param	Character - The character.
	 *
	 * @return	True to consume the character, false to pass it on.
	 */
	virtual UBOOL InputChar(INT ControllerId,TCHAR Character);

	/* =======================================
		UGameUISceneClient interface
	======================================= */
	/**
	 * Creates the scene that will be used to contain transient widgets that are created in unrealscript
	 */
	void CreateTransientScene();

	/**
	 * Creates a new instance of the scene class specified.
	 *
	 * @param	SceneTemplate	the template to use for the new scene
	 * @param	InOuter			the outer for the scene
	 * @param	SceneTag		if specified, the scene will be given this tag when created
	 * @param	SceneClass		the class to use for creating the new scene; if not specified, uses the SceneTemplate's class
	 *
	 * @return	a UIScene instance of the class specified
	 */
	 UUIScene* CreateScene( UUIScene* SceneTemplate, UObject* InOuter, FName SceneTag=NAME_None, UClass* SceneClass=NULL );

	/**
	 * Determines which widget is currently under the mouse cursor by performing hit tests against bounding regions.
	 */
	void UpdateActiveControl();

	/**
	 * Resets the time and mouse position values used for simulating double-click events to the current value or invalid values.
	 */
	void ResetDoubleClickTracking( UBOOL bClearValues );

	/**
	 * Checks the current time and mouse position to determine whether a double-click event should be simulated.
	 */
	UBOOL ShouldSimulateDoubleClick() const;

	/**
	 * Set the mouse position to the coordinates specified
	 *
	 * @param	NewX	the X position to move the mouse cursor to (in pixels)
	 * @param	NewY	the Y position to move the mouse cursor to (in pixels)
	 */
	virtual void SetMousePosition( INT NewMouseX, INT NewMouseY );

	/**
	 * Sets the values of MouseX & MouseY to the current position of the mouse
	 */
	virtual void UpdateMousePosition();

	/**
	 * Gets the size (in pixels) of the mouse cursor current in use.
	 *
	 * @return	TRUE if MouseXL/YL were filled in; FALSE if there is no mouse cursor or if the UI is configured to not render a mouse cursor.
	 */
	virtual UBOOL GetCursorSize( FLOAT& MouseXL, FLOAT& MouseYL );

	/**
	 * Called whenever a scene is added or removed from the list of active scenes.  Calls any functions that handle updating the
	 * status of various tracking variables, such as whether the UI is currently capable of processing input.
	 */
	virtual void SceneStackModified();

	/**
	 * Changes the resource that is currently being used as the mouse cursor.  Called by widgets as they changes states which
	 * affect the mouse cursor
	 *
	 * @param	CursorName	the name of the mouse cursor resource to use.  Should correspond to a name from the active UISkin's
	 *						MouseCursorMap
	 *
	 * @return	TRUE if the cursor was successfully changed.  FALSE if the cursor name was invalid or wasn't found in the current
	 *			skin's MouseCursorMap
	 */
	virtual UBOOL ChangeMouseCursor( FName CursorName );

	/**
	 * Adds the specified scene to the list of active scenes, loading the scene and performing initialization as necessary.
	 *
	 * @param	Scene			the scene to open; if the scene specified is contained in a content package, a copy of the scene will be created
	 *							and the copy will be opened instead.
	 * @param	SceneOwner		the player that should be associated with the new scene.  Will be assigned to the scene's
	 *							PlayerOwner property.
	 * @param	OpenedScene		the scene that was actually opened.  If Scene is located in a content package, OpenedScene will be
	 *							the copy of the scene that was created.  Otherwise, OpenedScene will be the same as the scene passed in.
	 *
	 * @return TRUE if the scene was successfully opened
	 */
	virtual UBOOL OpenScene( class UUIScene* Scene, class ULocalPlayer* SceneOwner=NULL, class UUIScene** OpenedScene=NULL );

	/**
	 * Removes the specified scene from the ActiveScenes array.
	 *
	 * @param	Scene	the scene to deactivate
	 *
	 * @return true if the scene was successfully removed from the ActiveScenes array
	 */
	virtual UBOOL CloseScene( UUIScene* Scene );

	/**
	 * Called once a frame to update the UI's state.
	 *
	 * @param	DeltaTime - The time since the last frame.
	 */
	virtual void Tick(FLOAT DeltaTime);

	/**
	 * Render all the active scenes
	 */
	virtual void RenderScenes( FCanvas* Canvas );

	/**
	 * Re-initializes all primitives in the specified scene.  Will occur on the next tick.
	 *
	 * @param	Sender	the scene to re-initialize primitives for.
	 */
	virtual void RequestPrimitiveReinitialization( class UUIScene* Sender );

	/**
	 * Gives all UIScenes a chance to create, attach, and/or initialize any primitives contained in the UIScene.
	 *
	 * @param	CanvasScene		the scene to use for attaching any 3D primitives
	 */
	virtual void InitializePrimitives( class FCanvasScene* CanvasScene );

	/**
	 * Updates 3D primitives for all active scenes
	 *
	 * @param	CanvasScene		the scene to use for attaching any 3D primitives
	 */
	virtual void UpdateActivePrimitives( class FCanvasScene* CanvasScene );

	/**
	 * Returns true if there is an unhidden fullscreen UI active
	 *
	 * @param	Flags	modifies the logic which determines wether hte UI is active
	 *
	 * @return TRUE if the UI is currently active
	 */
	virtual UBOOL IsUIActive( DWORD Flags=0 ) const;

	/**
	 * Returns whether the specified scene has been fully initialized.  Different from UUIScene::IsInitialized() in that this
	 * method returns true only once all objects related to this scene have been created and initialized (e.g. in the UI editor
	 * only returns TRUE once the editor window for this scene has finished creation).
	 *
	 * @param	Scene	the scene to check.
	 */
	virtual UBOOL IsSceneInitialized( const class UUIScene* Scene ) const;

protected:

	/**
	 * Determines whether the scene client should delay axis input.   This method is pretty much a hack for UT to fix the
	 * command/taunt menu causing the player's axis input to stutter.  real fix is described in UTUIScene.
	 */
	virtual UBOOL ShouldApplyAxisRepeatDelay() const { return TRUE; }

	/**
	 * Gets the list of scenes that should be rendered.  Some active scenes might not be rendered if scenes later in the
	 * scene stack prevent it, for example.
	 */
	void GetScenesToRender( TArray<UUIScene*>& ScenesToRender );

	/**
	 * Adds the specified scene to the list of active scenes.
	 *
	 * @param	SceneToActivate		the scene to activate
	 */
	virtual void ActivateScene( UUIScene* SceneToActivate );

	/**
	 * Removes the specified scene from the list of active scenes.  If this scene is not the top-most scene, all
	 * scenes which occur after the specified scene in the ActiveScenes array will be deactivated as well.
	 *
	 * @param	SceneToDeactivate	the scene to remove
	 *
	 * @return	TRUE if the scene was successfully removed from the list of active scenes.
	 */
	virtual UBOOL DeactivateScene( UUIScene* SceneToDeactivate );

	/**
	 * Searches all scenes to determine if any are configured to display a cursor.  Sets the value of bRenderCursor accordingly.
	 */
	virtual void UpdateCursorRenderStatus();

	/**
	 * Updates the value of UIInteraction.bProcessingInput to reflect whether any scenes are capable of processing input.
	 */
	void UpdateInputProcessingStatus();

	/**
	 * Ensures that the game's paused state is appropriate considering the state of the UI.  If any scenes are active which require
	 * the game to be paused, pauses the game...otherwise, unpauses the game.
	 */
	virtual void UpdatePausedState();

	/**
	 * Clears the arrays of pressed keys for all local players in the game; used when the UI begins processing input.  Also
	 * updates the InitialPressedKeys maps for all players.
	 */
	void FlushPlayerInput();

	/**
	 * Renders debug information to the screen canvas.
	 */
	virtual void RenderDebugInfo( FCanvas* Canvas );

public:
}

/* == Delegates == */

/* == Natives == */
/**
 * @return	the current netmode, or NM_MAX if there is no valid world
 */
native static final function WorldInfo.ENetMode GetCurrentNetMode();

/**
 * Get a reference to the transient scene, which is used to contain transient widgets that are created by unrealscript
 *
 * @return	pointer to the UIScene that owns transient widgets
 */
native final function UIScene GetTransientScene() const;

/**
 * Creates an instance of the scene class specified.  Used to create scenes from unrealscript.  Does not initialize
 * the scene - you must call OpenScene, passing in the result of this function as the scene to be opened.
 *
 * @param	SceneClass		the scene class to open
 * @param	SceneTag		if specified, the scene will be given this tag when created
 * @param	SceneTemplate	if specified, will be used as the template for the newly created scene if it is a subclass of SceneClass
 *
 * @return	a UIScene instance of the class specified
 */
native final noexport function coerce UIScene CreateScene( class<UIScene> SceneClass, optional name SceneTag, optional UIScene SceneTemplate );

/**
 * Create a temporary widget for presenting data from unrealscript
 *
 * @param	WidgetClass		the widget class to create
 * @param	WidgetTag		the tag to assign to the widget.
 * @param	Owner			the UIObject that should contain the widget
 *
 * @return	a pointer to a fully initialized widget of the class specified, contained within the transient scene
 * @todo - add support for metacasting using a property flag (i.e. like spawn auto-casts the result to the appropriate type)
 */
native final function coerce UIObject CreateTransientWidget( class<UIObject> WidgetClass, Name WidgetTag, optional UIObject Owner );

/**
 * Searches through the ActiveScenes array for a UIScene with the tag specified
 *
 * @param	SceneTag	the name of the scene to locate
 * @param	SceneOwner	if specified, only scenes that have the specified SceneOwner will be considered.
 *
 * @return	pointer to the UIScene that has a SceneName matching SceneTag, or NULL if no scenes in the ActiveScenes
 *			stack have that name
 */
native final function UIScene FindSceneByTag( name SceneTag, optional LocalPlayer SceneOwner ) const;

/**
 * Triggers a call to UpdateInputProcessingStatus on the next Tick().
 */
native final function RequestInputProcessingUpdate();

/**
 * Triggers a call to UpdateCursorRenderStatus on the next Tick().
 */
native final function RequestCursorRenderUpdate();

/**
 * Callback which allows the UI to prevent unpausing if scenes which require pausing are still active.
 * @see PlayerController.SetPause
 */
native final function bool CanUnpauseInternalUI();

/**
 * Changes this scene client's ActiveControl to the specified value, which might be NULL.  If there is already an ActiveControl
 *
 * @param	NewActiveControl	the widget that should become to ActiveControl, or NULL to clear the ActiveControl.
 *
 * @return	TRUE if the ActiveControl was updated successfully.
 */
native function bool SetActiveControl( UIObject NewActiveControl );

/* == Events == */

/**
 * Toggles the game's paused state if it does not match the desired pause state.
 *
 * @param	bDesiredPauseState	TRUE indicates that the game should be paused.
 */
event ConditionalPause( bool bDesiredPauseState )
{
	local PlayerController PlayerOwner;

	if ( GamePlayers.Length > 0 )
	{
		PlayerOwner = GamePlayers[0].Actor;
		if ( PlayerOwner != None )
		{
			if ( bDesiredPauseState != PlayerOwner.IsPaused() )
			{
				PlayerOwner.SetPause(bDesiredPauseState, CanUnpauseInternalUI);
			}
		}
	}
}

/**
 * Returns whether widget tooltips should be displayed.
 */
event bool CanShowToolTips()
{
	// if tooltips are disabled globally, can't show them
	if ( bDisableToolTips )
		return false;

	// the we're currently dragging a slider or resizing a list column or something, don't display tooltips
//	if ( ActivePage != None && ActivePage.bCaptureMouse )
//		return false;
//
	// if we're currently in the middle of a drag-n-drop operation, don't show tooltips
//	if ( DropSource != None || DropTarget != None )
//		return false;

	return true;
}

/* == Unrealscript == */

/**
 * Called when the current map is being unloaded.  Cleans up any references which would prevent garbage collection.
 */
function NotifyGameSessionEnded()
{
	local int i;
	local array<UIScene> CurrentlyActiveScenes;
	local string OutStringValue;
	local OnlineSubsystem OnlineSub;
	local OnlineGameSettings GameSettings;
	local bool bIsLanClient;

	// Determine if we are a client in a LAN game
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None && OnlineSub.GameInterface != None)
	{
		GameSettings = OnlineSub.GameInterface.GetGameSettings();
		if (GetDataStoreStringValue("<Registry:LanClient>", OutStringValue) && OutStringValue == "1")
		{
			SetDataStoreStringValue("<Registry:LanClient>", "0");
			bIsLanClient = GameSettings.bIsLanMatch;
		}
	}
	
	// Do not save menu progression if we are a LAN client - doing so
	// would bring us back to the Internet Game search after disconnecting
	if ( !bIsLanClient )
	{
		SaveMenuProgression();
	}

	// copy the list of active scenes into a temporary array in case scenes start removing themselves when
	// they receive this notification
	CurrentlyActiveScenes = ActiveScenes;

	// starting with the most recently opened scene (or the top-most, anyway), notify them all that the
	// map is about to change
	for ( i = CurrentlyActiveScenes.Length - 1; i >= 0; i-- )
	{
		if ( CurrentlyActiveScenes[i] != None )
		{
			CurrentlyActiveScenes[i].NotifyGameSessionEnded();
		}
		else
		{
			CurrentlyActiveScenes.Remove(i,1);
		}
	}

	// if any scenes are still open (usually due to not calling Super.NotifyGameSessionEnded()) try to close them again
	for ( i = CurrentlyActiveScenes.Length - 1; i >= 0; i-- )
	{
		if ( CurrentlyActiveScenes[i].bCloseOnLevelChange )
		{
			CurrentlyActiveScenes[i].CloseScene(CurrentlyActiveScenes[i], true, true);
		}
	}
}


/**
 * Called when a system level connection change notification occurs.
 *
 * @param ConnectionStatus the new connection status.
 */
function NotifyOnlineServiceStatusChanged( EOnlineServerConnectionStatus NewConnectionStatus )
{
	local UIScene Scene;

	Scene = GetActiveScene();
	if ( Scene != None )
	{
		Scene.NotifyOnlineServiceStatusChanged(NewConnectionStatus);
	}
}

/**
 * Called when the status of the platform's network connection changes.
 */
function NotifyLinkStatusChanged( bool bConnected )
{
	local UIScene Scene;

	Scene = GetActiveScene();
	if ( Scene != None )
	{
		Scene.NotifyLinkStatusChanged(bConnected);
	}
}

/**
 * Called when a new player has been added to the list of active players (i.e. split-screen join)
 *
 * @param	PlayerIndex		the index [into the GamePlayers array] where the player was inserted
 * @param	AddedPlayer		the player that was added
 */
function NotifyPlayerAdded( int PlayerIndex, LocalPlayer AddedPlayer )
{
	local int SceneIndex;

	// notify all currently active scenes about the new player
	for ( SceneIndex = 0; SceneIndex < ActiveScenes.Length; SceneIndex++ )
	{
		ActiveScenes[SceneIndex].CreatePlayerData(PlayerIndex, AddedPlayer);
	}
}

/**
 * Called when a player has been removed from the list of active players (i.e. split-screen players)
 *
 * @param	PlayerIndex		the index [into the GamePlayers array] where the player was located
 * @param	RemovedPlayer	the player that was removed
 */
function NotifyPlayerRemoved( int PlayerIndex, LocalPlayer RemovedPlayer )
{
	local int SceneIndex;

	// notify all currently active scenes about the player removal
	for ( SceneIndex = 0; SceneIndex < ActiveScenes.Length; SceneIndex++ )
	{
		ActiveScenes[SceneIndex].RemovePlayerData(PlayerIndex, RemovedPlayer);
	}
}

/**
 * Returns the currently active scene
 */
function UIScene GetActiveScene()
{
	local UIScene TopmostScene;

	if (ActiveScenes.Length > 0)
	{
		TopmostScene = ActiveScenes[ActiveScenes.Length-1];
	}

	return TopmostScene;
}

/**
 * Stores the list of currently active scenes which are restorable to the Registry data store for retrieval when
 * returning back to the front end menus.
 */
function SaveMenuProgression()
{
	local DataStoreClient DSClient;
	local UIDataStore_Registry RegistryDS;
	local UIDynamicFieldProvider RegistryProvider;
	local int i;
	local UIScene SceneResource, CurrentScene, NextScene;
	local string ScenePathName;

	// can only restore menu progression in the front-end
	if ( class'UIInteraction'.static.IsMenuLevel() )
	{
		DSClient = class'UIInteraction'.static.GetDataStoreClient();
		if ( DSClient != None )
		{
			RegistryDS = UIDataStore_Registry(DSClient.FindDataStore('Registry'));
			if ( RegistryDS != None )
			{
				RegistryProvider = RegistryDS.GetDataProvider();
				if ( RegistryProvider != None )
				{
					// clear out any existing values.
					RegistryProvider.ClearCollectionValueArray('MenuProgression');

					`log("Storing menu progression (" $ ActiveScenes.Length @ "open scenes)",,'DevUI');
					for ( i = 0; i < ActiveScenes.Length - 1; i++ )
					{
						// for each open scene, check to see if the next scene in the stack is configured to be restored
						//@todo - this assumes that the scene stack is completely linear; this code may need to be altered
						// if your game doesn't have a linear scene progression.
						CurrentScene = ActiveScenes[i];
						NextScene = ActiveScenes[i + 1];

						if ( CurrentScene != None && NextScene != None && CurrentScene != NextScene )
						{
							// for each scene, we use the scene's tag as the "key" or CellTag in the Registry's 'MenuProgression'
							// collection array.  if the next scene in the stack can be restored, store the path name of its
							// archetype as the value for this scene's entry in the menu progression.  Basically we just want to
							// remember which scene should be opened next when this scene is opened.
							if ( NextScene.bMenuLevelRestoresScene )
							{
								SceneResource = UIScene(NextScene.ObjectArchetype);
								if ( SceneResource != None )
								{
									ScenePathName = PathName(SceneResource);
									if ( RegistryProvider.InsertCollectionValue(
										'MenuProgression', ScenePathName, INDEX_NONE, false, false, CurrentScene.SceneTag) )
									{
										`log("Storing" @ ScenePathName @ "as next menu in progression for" @ CurrentScene.SceneTag,,'DevUI');

										//@todo - call a function in NextScene to notify it that it has been placed in the list of
										// scenes that will be restored.  This allows the scene to store additional information,
										// such as the currently active tab page [for scenes which have tab controls].
									}
									else
									{
										`warn("Failed to store scene '" $ ScenePathName $ "' menu progression in Registry");
										break;
									}
								}
							}
						}
					}
				}
			}
		}
	}
}

/**
 * Clears out any existing stored menu progression values.
 */
function ClearMenuProgression()
{
	local DataStoreClient DSClient;
	local UIDataStore_Registry RegistryDS;
	local UIDynamicFieldProvider RegistryProvider;

	DSClient = class'UIInteraction'.static.GetDataStoreClient();
	if ( DSClient != None )
	{
		RegistryDS = UIDataStore_Registry(DSClient.FindDataStore('Registry'));
		if ( RegistryDS != None )
		{
			RegistryProvider = RegistryDS.GetDataProvider();
			if ( RegistryProvider != None )
			{
				// clear out the stored menu progression
				RegistryProvider.ClearCollectionValueArray('MenuProgression');
			}
		}
	}
}

/**
 * Re-opens the scenes which were saved off to the Registry data store.  Should be called from your game's main front-end
 * menu.
 *
 * @param	BaseScene	the scene to use as the starting point for restoring scenes; if not specified, uses the currently
 *						active scene.
 */
function RestoreMenuProgression( optional UIScene BaseScene )
{
	local DataStoreClient DSClient;
	local UIDataStore_Registry RegistryDS;
	local UIDynamicFieldProvider RegistryProvider;
	local UIScene CurrentScene, NextSceneTemplate, SceneInstance;
	local string ScenePathName;
	local bool bHasValidNetworkConnection;

	bKillRestoreMenuProgression = false;

	// can only restore menu progression in the front-end
	if ( class'UIInteraction'.static.IsMenuLevel() )
	{
		// if no BaseScene was specified, use the currently active scene.
		if ( BaseScene == None && IsUIActive() )
		{
			BaseScene = ActiveScenes[ActiveScenes.Length - 1];
		}

		if ( BaseScene != None )
		{
			DSClient = class'UIInteraction'.static.GetDataStoreClient();
			if ( DSClient != None )
			{
				RegistryDS = UIDataStore_Registry(DSClient.FindDataStore('Registry'));
				if ( RegistryDS != None )
				{
					RegistryProvider = RegistryDS.GetDataProvider();
					if ( RegistryProvider != None )
					{
						`log("Restoring menu progression from '" $ PathName(BaseScene) $ "'",,'DevUI');
						bHasValidNetworkConnection = class'UIInteraction'.static.HasLinkConnection();

						CurrentScene = BaseScene;
						while ( CurrentScene != None && !bKillRestoreMenuProgression )
						{
							ScenePathName = "";

							// get the path name of the scene that should come after CurrentScene
							if ( RegistryProvider.GetCollectionValue('MenuProgression', 0, ScenePathName, false, CurrentScene.SceneTag) )
							{
								if ( ScenePathName != "" )
								{
									// found it - open the scene.
									NextSceneTemplate = UIScene(DynamicLoadObject(ScenePathName, class'UIScene'));
									if ( NextSceneTemplate != None )
									{
										// if this scene requires a network connection and we don't have one,
										if ( NextSceneTemplate.bRequiresNetwork && !bHasValidNetworkConnection )
										{
											break;
										}

										SceneInstance = CurrentScene.OpenScene(NextSceneTemplate, true);
										if ( SceneInstance != None )
										{
											CurrentScene = SceneInstance;

											//@todo - notify the scene that it has been restored.  This allows the scene to perform
											// additional custom initialization, such as activating a specific page in a tab control, for example.
										}
										else
										{
											`warn("Failed to restore scene '" $ PathName(NextSceneTemplate) $ "': call to OpenScene failed.");
											break;
										}
									}
									else
									{
										`warn("Failed to restore scene '" $ ScenePathName $ "' by name: call to DynamicLoadObject() failed.");
										break;
									}
								}
								else
								{
									`log(`location@"'MenuProgression' value was empty for '" $ PathName(CurrentScene) $ "'",,'DevUI');
									break;
								}
							}
							else
							{
								`log(`location@"No 'MenuProgression' found in the Registry data store for '" $ CurrentScene.SceneTag $ "'",,'DevUI');
								break;
							}
						}

						// clear out the stored menu progression
						RegistryProvider.ClearCollectionValueArray('MenuProgression');
					}
				}
			}
		}
	}
}

exec function ShowDockingStacks()
{
	local int i;

	for ( i = 0; i < ActiveScenes.Length; i++ )
	{
		ActiveScenes[i].LogDockingStack();
	}
}

exec function ShowRenderBounds()
{
	local int i;

	for ( i = 0; i < ActiveScenes.Length; i++ )
	{
		ActiveScenes[i].LogRenderBounds(0);
	}
}

exec function ShowMenuStates()
{
	local int i;

	for ( i = 0; i < ActiveScenes.Length; i++ )
	{
		ActiveScenes[i].LogCurrentState(0);
	}
}

exec function ToggleDebugInput( optional bool bEnable=!bEnableDebugInput )
{
	bEnableDebugInput = bEnable;
	`log( (bEnableDebugInput ? "Enabling" : "Disabling") @ "debug input processing");
}

`if(`notdefined(ShippingPC))
exec function CreateMenu( class<UIScene> SceneClass, optional int PlayerIndex=INDEX_NONE )
{
	local UIScene Scene;
	local LocalPlayer SceneOwner;

	`log("Attempting to create script menu '" $ SceneClass $"'");

	Scene = CreateScene(SceneClass);
	if ( Scene != None )
	{
		if ( PlayerIndex != INDEX_NONE )
		{
			SceneOwner = GamePlayers[PlayerIndex];
		}

		OpenScene(Scene, SceneOwner);
	}
	else
	{
		`log("Failed to create menu '" $ SceneClass $"'");
	}
}

exec function OpenMenu( string MenuPath, optional int PlayerIndex=INDEX_NONE )
{
	local UIScene Scene;
	local LocalPlayer SceneOwner;

	`log("Attempting to load menu by name '" $ MenuPath $"'");
	Scene = UIScene(DynamicLoadObject(MenuPath, class'UIScene'));
	if ( Scene != None )
	{
		if ( PlayerIndex != INDEX_NONE )
		{
			SceneOwner = GamePlayers[PlayerIndex];
		}

		OpenScene(Scene,SceneOwner);
	}
	else
	{
		`log("Failed to load menu '" $ MenuPath $"'");
	}
}

exec function CloseMenu( name SceneName )
{
	local int i;
	for ( i = 0; i < ActiveScenes.Length; i++ )
	{
		if ( ActiveScenes[i].SceneTag == SceneName )
		{
			`log("Closing scene '"$ ActiveScenes[i].GetWidgetPathName() $ "'");
			CloseScene(ActiveScenes[i]);
			return;
		}
	}

	`log("No scenes found in ActiveScenes array with name matching '"$SceneName$"'");
}

exec function ShowDataStoreField( string DataStoreMarkup )
{
	local string Value;

	if ( class'UIRoot'.static.GetDataStoreStringValue(DataStoreMarkup, Value) )
	{
		`log("Successfully retrieved value for markup string (" $ DataStoreMarkup $ "): '" $ Value $ "'");
	}
	else
	{
		`log("Failed to resolve value for data store markup (" $ DataStoreMarkup $ ")");
	}
}

exec function RefreshFormatting()
{
	local UIScene ActiveScene;

	ActiveScene = GetActiveScene();
	if ( ActiveScene != None )
	{
		`log("Forcing a formatting update and scene refresh for" @ ActiveScene);
		ActiveScene.RequestFormattingUpdate();
	}
}

/**
 * Debug console command for dumping all registered data stores to the log
 *
 * @param	bFullDump	specify TRUE to show detailed information about each registered data store.
 */
exec function ShowDataStores( optional bool bVerbose )
{
	`log("Dumping data store info to log - if you don't see any results, you probably need to unsuppress DevDataStore");

	if ( DataStoreManager != None )
	{
		DataStoreManager.DebugDumpDataStoreInfo(bVerbose);
	}
	else
	{
		`log(Self @ "has a NULL DataStoreManager!",,'DevDataStore');
	}
}
`endif

exec function ShowMenuProgression()
{
	local DataStoreClient DSClient;
	local UIDataStore_Registry RegistryDS;
	local UIDynamicFieldProvider RegistryProvider;
	local array<string> Values;
	local array<name> SceneTags;
	local int SceneIndex, MenuIndex;

	`log("Current stored menu progression:");
	DSClient = class'UIInteraction'.static.GetDataStoreClient();
	if ( DSClient != None )
	{
		RegistryDS = UIDataStore_Registry(DSClient.FindDataStore('Registry'));
		if ( RegistryDS != None )
		{
			RegistryProvider = RegistryDS.GetDataProvider();
			if ( RegistryProvider != None )
			{
				if ( RegistryProvider.GetCollectionValueSchema('MenuProgression', SceneTags) )
				{
					for ( SceneIndex = 0; SceneIndex < SceneTags.Length; SceneIndex++ )
					{
						if ( RegistryProvider.GetCollectionValueArray('MenuProgression', Values, false, SceneTags[SceneIndex]) )
						{
							for ( MenuIndex = 0; MenuIndex < Values.Length; MenuIndex++ )
							{
								`log("    Scene:" @ SceneTags[SceneIndex] @ "Menu" @ MenuIndex $ ":" @ Values[MenuIndex]);
							}
						}
						else
						{
							`log("No menu progression data found for scene" @ SceneIndex $ ":" @ SceneTags[SceneIndex]);
						}
					}
				}
				else
				{
					`log("No menu progression data found in the Registry data store");
				}
			}
		}
	}
}

// ===============================================
// ANIMATIONS
// ===============================================


/**
 * Subscribes a UIObject so that it will receive TickAnim calls
 */
function AnimSubscribe(UIObject Target)
{
	local int i;
	i = AnimSubscribers.Find(Target);
	if (i == INDEX_None )
	{
		`log(">>> Subscribing"@ PathName(Target) @ "at index" @ AnimSubscribers.Length - 1 @ "(" $ AnimSubscribers.Length $ ")",,'DevUIAnimation');
		AnimSubscribers[AnimSubscribers.Length] = Target;
	}
	else
	{
		`log(">>> Subscribing " $ PathName(Target) @ "failed because it was already in the stack at" @ i @ "(" $ AnimSubscribers.Length $ ")",,'DevUIAnimation');
	}
}

/**
 * UnSubscribe a UIObject so that it will receive TickAnim calls
 */
function AnimUnSubscribe(UIObject Target)
{
	local int i;
	i = AnimSubscribers.Find(Target);
	if (i != INDEX_None )
	{
		`log("<<< UnSubscribing"@ PathName(Target) @ "from position" @ i @ "(" $ AnimSubscribers.Length $ ")",,'DevUIAnimation');
		AnimSubscribers.Remove(i,1);
	}
	else
	{
		`log("<<< UnSubscribing" @ PathName(Target) @ "failed because it wasn't in the AnimSubscribers list" @ "(" $ AnimSubscribers.Length $ ")",,'DevUIAnimation');
	}
}

/**
 * Attempt to find an animation in the AnimSequencePool.
 *
 * @Param SequenceName		The sequence to find
 * @returns the sequence if it was found otherwise returns none
 */
function UIAnimationSeq AnimLookupSequence(name SequenceName)
{
	local int i;
	for (i=0;i<AnimSequencePool.Length;i++)
	{
		if ( AnimSequencePool[i].SeqName == SequenceName )
		{
			return AnimSequencePool[i];
		}
	}
	return none;
}

DefaultProperties
{
	DefaultUITexture(UIPEN_White)=Texture2D'EngineResources.White'
	DefaultUITexture(UIPEN_Black)=Texture2D'EngineResources.Black'
	DefaultUITexture(UIPEN_Grey)=Texture2D'EngineResources.Gray'
}
