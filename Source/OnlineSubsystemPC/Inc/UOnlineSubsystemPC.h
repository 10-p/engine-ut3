/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
#if WITH_UE3_NETWORKING

protected:
	/**
	 * Handles updating of any async tasks that need to be performed
	 *
	 * @param DeltaTime the amount of time that has passed since the last tick
	 */
	virtual void Tick(FLOAT DeltaTime);

	/**
	 * Checks any queued async tasks for status, allows the task a change
	 * to process the results, and fires off their delegates if the task is
	 * complete
	 */
	void TickAsyncTasks(void);

	/**
	 * Determines whether the user's profile file exists or not
	 */
	UBOOL DoesProfileExist(void);

	/** The profile's folder and extension as the game started with them: a server's script changes neither */
	static FString StartProfileDirectory;
	static FString StartProfileExtension;

	/**
	 * Builds a file name for the user's profile data
	 */
	inline FString CreateProfileName(void)
	{
		// The class's login name names the file, not the nick (the name the game starts with, Init): one profile
		// holds the player's settings and progress whatever name they play under
		const FString ProfileName = appScriptFilename( *GetClass()->GetDefaultObject<UOnlineSubsystemPC>()->LoggedInPlayerName );
		return appIsServerScript() ? StartProfileDirectory * ProfileName + StartProfileExtension : ProfileDataDirectory * ProfileName + ProfileDataExtension;
	}

public:

#endif	//#if WITH_UE3_NETWORKING
