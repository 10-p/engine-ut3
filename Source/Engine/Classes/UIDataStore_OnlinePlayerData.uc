/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

/**
 * This class is responsible for retrieving the friends list from the online
 * subsystem and populating the UI with that data.
 */
class UIDataStore_OnlinePlayerData extends UIDataStore_Remote
	native(inherit)
	implements(UIListElementProvider)
	config(Engine)
	transient;

`include(Core/Globals.uci)

/** Provides access to the player's online friends list */
var UIDataProvider_OnlineFriends FriendsProvider;

/** Provides access to the player's recent online players list */
var UIDataProvider_OnlinePlayers PlayersProvider;

/** Provides access to the player's clan members list */
var UIDataProvider_OnlineClanMates ClanMatesProvider;

/** Holds the player that this provider is getting friends for */
var LocalPlayer Player;

/** The online nick name for the player */
var string PlayerNick;

/** The ranking value of the logged in player */
var int PlayerRanking;

/** The timestamp (sec) when the PlayerRanking was last successfully recorded */
var float PlayerRankingLastQueryTime; 

/** The OnlineStatsRead class that will retrieve the ranking value */
var config string PlayerRankingQueryClassName;

/** Class used to create an OnlineStatsRead object for the ranking query */
var class<OnlineStatsRead> PlayerRankingQueryClass;

/** An instance of the ranking query OnlineStatsRead class */
var OnlineStatsRead CurrentRankingQuery;

/** Are we in the middle of a query to get the player ranking */
var bool bIsRankingQueryInProgress;

/** The number of new downloads for this player */
var int NumNewDownloads;

/** The total number of downloads for this player */
var int NumTotalDownloads;

/** The name of the OnlineProfileSettings class to use as the default */
var config string ProfileSettingsClassName;

/** The class that should be created when a player is bound to this data store */
var class<OnlineProfileSettings> ProfileSettingsClass;

/** Provides access to the player's profile data */
var UIDataProvider_OnlineProfileSettings ProfileProvider;

/** Provides access to any friend messages */
var UIDataProvider_OnlineFriendMessages FriendMessagesProvider;

/** The name of the data provider class to use as the default for friends */
var config string FriendsProviderClassName;

/** The class that should be created when a player is bound to this data store */
var class<UIDataProvider_OnlineFriends> FriendsProviderClass;

/** The name of the data provider class to use as the default for recent players list */
var config string PlayersProviderClassName;

/** The class that should be created when a player is bound to this data store */
var class<UIDataProvider_OnlinePlayers> PlayersProviderClass;

/** The name of the data provider class to use as the default for clan mates */
var config string ClanMatesProviderClassName;

/** The class that should be created when a player is bound to this data store */
var class<UIDataProvider_OnlineClanMates> ClanMatesProviderClass;

/** The name of the data provider class to use as the default for messages */
var config string FriendMessagesProviderClassName;

/** The class that should be created when a player is bound to this data store */
var class<UIDataProvider_OnlineFriendMessages> FriendMessagesProviderClass;


cpptext
{
/* === UIDataStore interface === */

	/**
	 * Loads the game specific OnlineProfileSettings class
	 */
	virtual void LoadDependentClasses(void);

	/**
	 * Creates the data providers exposed by this data store
	 */
	virtual void InitializeDataStore(void);

	/**
	 * Forwards the calls to the data providers so they can do their start up
	 *
	 * @param Player the player that will be associated with this DataStore
	 */
	virtual void OnRegister(ULocalPlayer* Player);

	/**
	 * Tells all of the child providers to clear their player data
	 *
	 * @param Player ignored
	 */
	virtual void OnUnregister(ULocalPlayer*);

	/**
	 * Gets the list of data fields exposed by this data provider
	 *
	 * @param OutFields Filled in with the list of fields supported by its aggregated providers
	 */
	virtual void GetSupportedDataFields(TArray<FUIDataProviderField>& OutFields);

	/**
	 * Gets the value for the specified field
	 *
	 * @param	FieldName		the field to look up the value for
	 * @param	OutFieldValue	out param getting the value
	 * @param	ArrayIndex		ignored
	 */
	virtual UBOOL GetFieldValue(const FString& FieldName,FUIProviderFieldValue& OutFieldValue,INT ArrayIndex=INDEX_NONE );

	/**
	 * Resolves PropertyName into a list element provider that provides list elements for the property specified.
	 *
	 * @param	PropertyName	the name of the property that corresponds to a list element provider supported by this data store
	 *
	 * @return	a pointer to an interface for retrieving list elements associated with the data specified, or NULL if
	 *			there is no list element provider associated with the specified property.
	 */
	virtual TScriptInterface<class IUIListElementProvider> ResolveListElementProvider( const FString& PropertyName );

/* === IUIListElementProvider interface === */

	/**
	 * Retrieves the list of all data tags contained by this element provider which correspond to list element data.
	 *
	 * @return	the list of tags supported by this element provider which correspond to list element data.
	 */
	virtual TArray<FName> GetElementProviderTags();

	/**
	 * Returns the number of list elements associated with the data tag specified.
	 *
	 * @param	FieldName	the name of the property to get the element count for.  guaranteed to be one of the values returned
	 *						from GetElementProviderTags.
	 *
	 * @return	the total number of elements that are required to fully represent the data specified.
	 */
	virtual INT GetElementCount( FName FieldName );

	/**
	 * Retrieves the list elements associated with the data tag specified.
	 *
	 * @param	FieldName		the name of the property to get the element count for.  guaranteed to be one of the values returned
	 *							from GetElementProviderTags.
	 * @param	out_Elements	will be filled with the elements associated with the data specified by DataTag.
	 *
	 * @return	TRUE if this data store contains a list element data provider matching the tag specified.
	 */
	virtual UBOOL GetListElements( FName FieldName, TArray<INT>& out_Elements );

	/**
	 * Retrieves a list element for the specified data tag that can provide the list with the available cells for this list element.
	 * Used by the UI editor to know which cells are available for binding to individual list cells.
	 *
	 * @param	FieldName		the tag of the list element data provider that we want the schema for.
	 *
	 * @return	a pointer to some instance of the data provider for the tag specified.  only used for enumerating the available
	 *			cell bindings, so doesn't need to actually contain any data (i.e. can be the CDO for the data provider class, for example)
	 */
	virtual TScriptInterface<class IUIListElementCellProvider> GetElementCellSchemaProvider( FName FieldName );

	/**
	 * Retrieves a UIListElementCellProvider for the specified data tag that can provide the list with the values for the cells
	 * of the list element indicated by CellValueProvider.DataSourceIndex
	 *
	 * @param	FieldName		the tag of the list element data field that we want the values for
	 * @param	ListIndex		the list index for the element to get values for
	 *
	 * @return	a pointer to an instance of the data provider that contains the value for the data field and list index specified
	 */
	virtual TScriptInterface<class IUIListElementCellProvider> GetElementCellValueProvider( FName FieldName, INT ListIndex );
}

/**
 * Binds the player to this provider. Starts the async friends list gathering
 *
 * @param InPlayer the player that we are retrieving friends for
 */
event OnRegister(LocalPlayer InPlayer)
{
	local OnlineSubsystem OnlineSub;
	local OnlinePlayerInterface PlayerInterface;

	Player = InPlayer;
	// Figure out if we have an online subsystem registered
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None)
	{
		// Grab the player interface to verify the subsystem supports it
		PlayerInterface = OnlineSub.PlayerInterface;
		if (PlayerInterface != None)
		{
			// We need to know when the player's login changes
			PlayerInterface.AddLoginChangeDelegate(OnLoginChange,Player.ControllerId);
		}
		if (OnlineSub.PlayerInterfaceEx != None)
		{
			// We need to know when the player changes data (change nick name, etc)
			OnlineSub.PlayerInterfaceEx.AddProfileDataChangedDelegate(Player.ControllerId,OnPlayerDataChange);
		}
		if (OnlineSub.ContentInterface != None)
		{
			// Set the delegate for updating the downloadable content info
			OnlineSub.ContentInterface.AddQueryAvailableDownloadsComplete(Player.ControllerId,OnDownloadableContentQueryDone);
		}
	}
	// Force a refresh
	OnLoginChange();
}

/**
 * Clears our delegate for getting login change notifications
 */
event OnUnregister()
{
	local OnlineSubsystem OnlineSub;
	local OnlinePlayerInterface PlayerInterface;

	// Figure out if we have an online subsystem registered
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None)
	{
		// Grab the player interface to verify the subsystem supports it
		PlayerInterface = OnlineSub.PlayerInterface;
		if (PlayerInterface != None)
		{
			// Clear our delegate
			PlayerInterface.ClearLoginChangeDelegate(OnLoginChange,Player.ControllerId);
		}
		if (OnlineSub.PlayerInterfaceEx != None)
		{
			// Clear for GC reasons
			OnlineSub.PlayerInterfaceEx.ClearProfileDataChangedDelegate(Player.ControllerId,OnPlayerDataChange);
		}
		if (OnlineSub.ContentInterface != None)
		{
			// Clear the delegate for updating the downloadable content info
			OnlineSub.ContentInterface.ClearQueryAvailableDownloadsComplete(Player.ControllerId,OnDownloadableContentQueryDone);
		}

		if (OnlineSub.StatsInterface != None)
		{
			// Clear the delete for updating the current player rating
			OnlineSub.StatsInterface.ClearReadOnlineStatsCompleteDelegate(OnReadOnlinePlayerRankingComplete);
		}
	}
}

/**
 * Refetches the player's nick name from the online subsystem
 */
function OnLoginChange()
{
	local OnlineSubsystem OnlineSub;
	local OnlinePlayerInterface PlayerInterface;

	// Figure out if we have an online subsystem registered
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None)
	{
		// Grab the player interface to verify the subsystem supports it
		PlayerInterface = OnlineSub.PlayerInterface;
		if (PlayerInterface != None)
		{
			// Start a query for downloadable content...
			if(OnlineSub.ContentInterface != None)
			{
				OnlineSub.ContentInterface.QueryAvailableDownloads(Player.ControllerId);
			}
			// Get the name and force a refresh
			PlayerNick = PlayerInterface.GetPlayerNickname(Player.ControllerId);
			RefreshSubscribers();
		}

		QueryLoggedInPlayerRanking();
	}
}

/**
 * Refetches the player's nick name from the online subsystem
 */
function OnPlayerDataChange()
{
	local OnlineSubsystem OnlineSub;

	// Figure out if we have an online subsystem registered
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None)
	{
		if (OnlineSub.PlayerInterface != None)
		{
			// Get the name and force a refresh
			PlayerNick = OnlineSub.PlayerInterface.GetPlayerNickname(Player.ControllerId);
			RefreshSubscribers();
		}
	}
}

/**
 * Registers the delegates with the providers so we can know when async data changes
 */
event RegisterDelegates()
{
	FriendsProvider.AddPropertyNotificationChangeRequest(OnProviderChanged);
	FriendMessagesProvider.AddPropertyNotificationChangeRequest(OnProviderChanged);
	PlayersProvider.AddPropertyNotificationChangeRequest(OnProviderChanged);
	ClanMatesProvider.AddPropertyNotificationChangeRequest(OnProviderChanged);
	ProfileProvider.AddPropertyNotificationChangeRequest(OnProviderChanged);
}

/**
 * Handles notification that one of our providers has changed and in turn
 * notifies the UI system
 *
 * @param	SourceProvider	the data provider that generated the notification
 * @param	PropTag			the property that changed
 */
function OnProviderChanged(UIDataProvider SourceProvider, optional name PropTag)
{
	RefreshSubscribers(PropTag, true, SourceProvider);
}

/**
 * Caches the downloadable content info for the player we're bound to
 *
 * @param bWasSuccessful true if the async action completed without error, false if there was an error
 */
function OnDownloadableContentQueryDone(bool bWasSuccessful)
{
	local OnlineSubsystem OnlineSub;

	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None && OnlineSub.ContentInterface != None)
	{
		if (bWasSuccessful == true)
		{
			// Read the data and tell the UI to refresh
			OnlineSub.ContentInterface.GetAvailableDownloadCounts(Player.ControllerId,
				NumNewDownloads,NumTotalDownloads);
			RefreshSubscribers();
		}
		else
		{
			`Log("Failed to query for downloaded content");
		}
	}
}

/** Forwards the call to the provider */
event bool SaveProfileData()
{
	if (ProfileProvider != None)
	{
		return ProfileProvider.SaveProfileData();
	}
	return false;
}

/** Stores the player rating stored in the OnlineStatsRead **/
native function StorePlayerRankingQueryValue(OnlineStatsRead RankingQuery);

/** Delegate called when a player rating stats read has completed */
function OnReadOnlinePlayerRankingComplete(bool bWasSuccessful)
{
	local OnlineSubsystem OnlineSub;
	if (bWasSuccessful && CurrentRankingQuery != None)
	{
		StorePlayerRankingQueryValue(CurrentRankingQuery);
		`log(`location@"Player ranking query success for player:"@CurrentRankingQuery.Rows[0].NickName@PlayerRanking@"at"@PlayerRankingLastQueryTime,,'DevOnline');
	}
	else
	{
		`log(`location@"Player ranking query failed.",,'DevOnline');
	}
	
	// Consider this a newbie
	if (PlayerRanking <= 0)
	{
		PlayerRanking = 1000;
	}

	//Tell the PRI (and potentially the server) of my ranking
	Player.Actor.RegisterPlayerRanking(PlayerRanking);
    //Tell anyone subscribed to this data store the value is updated
	RefreshSubscribers();

    //Cleanup
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	OnlineSub.StatsInterface.ClearReadOnlineStatsCompleteDelegate(OnReadOnlinePlayerRankingComplete);
	bIsRankingQueryInProgress = false;
}

/** Queries the online system for this player's rating (1000 is new player) */
function bool QueryLoggedInPlayerRanking()
{
	local array<UniqueNetId> Players;
	local UniqueNetId ZeroNetId, LoggedInPlayerId;
	local OnlineSubsystem OnlineSub;

	if (bIsRankingQueryInProgress)
	{
		`log(`location@"Player ranking query already in progress.",,'DevOnline');
		return false;
	}

	//Return valid cached data if possible (only valid for an hour)
	if (PlayerRanking > 0 && class'Engine'.static.GetCurrentWorldInfo().RealTimeSeconds - PlayerRankingLastQueryTime < 3600)
	{
		`log(`location@"using cached value of"@ PlayerRanking,,'DevOnline');
		//Tell the PRI (and potentially the server) of my ranking
		Player.Actor.RegisterPlayerRanking(PlayerRanking);
		return true;
	}

	// Figure out if we have an online subsystem registered
	OnlineSub = class'GameEngine'.static.GetOnlineSubsystem();
	if (OnlineSub != None && OnlineSub.StatsInterface != None && OnlineSub.PlayerInterface != None)
	{
		if (OnlineSub.PlayerInterface.GetLoginStatus(Player.ControllerId) == LS_LoggedIn)
		{
			OnlineSub.PlayerInterface.GetUniquePlayerId(Player.ControllerId, LoggedInPlayerId);
			if (LoggedInPlayerId != ZeroNetId)
			{
				// Get the player id of the local player and then read the stats
				Players[0] = LoggedInPlayerId;

				if (CurrentRankingQuery == None)
				{
					CurrentRankingQuery = new PlayerRankingQueryClass;
				}

				if (CurrentRankingQuery != None)
				{
					OnlineSub.StatsInterface.AddReadOnlineStatsCompleteDelegate(OnReadOnlinePlayerRankingComplete);
					OnlineSub.StatsInterface.FreeStats(CurrentRankingQuery);
					bIsRankingQueryInProgress = OnlineSub.StatsInterface.ReadOnlineStats(Players, CurrentRankingQuery);
					if (!bIsRankingQueryInProgress)
					{
						OnReadOnlinePlayerRankingComplete(false);
						CurrentRankingQuery = None;
					}
				}
			}
			else
			{
				`log(`location@"Player id is zero",,'DevOnline');
			}
		}
		else
		{
			`log(`location@"Player not logged in",,'DevOnline');
		}
	}
	else
	{
		`log(`location@"Online subsystem doesn't exist",,'DevOnline');
	}

	return bIsRankingQueryInProgress;
}

defaultproperties
{
	Tag=OnlinePlayerData
	// So something shows up in the editor
	PlayerNick="PlayerNickNameHere"
}
