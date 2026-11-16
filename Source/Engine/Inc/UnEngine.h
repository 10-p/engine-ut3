/*=============================================================================
	UnEngine.h: Unreal engine helper definitions.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

/*-----------------------------------------------------------------------------
	UServerCommandlet.
-----------------------------------------------------------------------------*/

BEGIN_COMMANDLET(Server,Engine)
	void StaticInitialize()
	{
		IsClient = FALSE;
		IsEditor = FALSE;
		LogToConsole = TRUE;
	}
END_COMMANDLET


BEGIN_COMMANDLET(SmokeTest,Engine)
	void StaticInitialize()
	{
		IsClient = FALSE;
		IsEditor = FALSE;
		LogToConsole = TRUE;
	}
END_COMMANDLET



//
//	FPlayerIterator - Iterates over local players in the game.
//

class FPlayerIterator
{
protected:

	UEngine*	Engine;
	INT			Index;

public:

	// Constructor.

	FPlayerIterator(UEngine* InEngine):
		Engine(InEngine),
		Index(-1)
	{
		++*this;
	}

	void operator++()
	{
		if ( Engine != NULL )
		{
			while (Engine->GamePlayers.IsValidIndex(++Index) && !Engine->GamePlayers(Index));
		}
	}
	ULocalPlayer* operator*()
	{
		return Engine && Engine->GamePlayers.IsValidIndex(Index) ? Engine->GamePlayers(Index) : NULL;
	}
	ULocalPlayer* operator->()
	{
		return Engine && Engine->GamePlayers.IsValidIndex(Index) ? Engine->GamePlayers(Index) : NULL;
	}
	operator UBOOL()
	{
		return Engine && Engine->GamePlayers.IsValidIndex(Index);
	}
	void RemoveCurrent()
	{
		checkSlow(Engine);
		check(Engine->GamePlayers.IsValidIndex(Index));
		Engine->GamePlayers.Remove(Index--);
	}
};

/*-----------------------------------------------------------------------------
	Tick/ update stats helper for profiling.
-----------------------------------------------------------------------------*/

/**
 * Helper structure encapsulating all information gathered.
 */
struct FTickStats
{
	/** Object associated with instances. Included for sorting via TArray. */
	const UObject* Object;
	/** Total accumulative time captured. */
	FLOAT TotalTime;
	/** Number of captures this frame. */
	INT Count;

	/** Compare helper for Sort<> */
	static inline INT Compare( const FTickStats& A, const FTickStats& B	)
	{
		return (B.TotalTime - A.TotalTime) > 0 ? 1 : -1;
	}
};

/**
 * Helper struct for gathering detailed per object tick stats.
 */
struct FDetailedTickStats
{
	/** Constructor, private on purpose and initializing all members. */
	FDetailedTickStats( INT InNumClassesToReport, FLOAT InTimeBetweenLogDumps, FLOAT InMinTimeBetweenLogDumps, FLOAT InTimesToReport, const TCHAR* InOperationPerformed );

	/**
	 * Add instance of object to stats
	 *
	 * @param Object	Object instance
	 * @param DeltaTime	Time operation took this instance
	 */
	void AddObjectTime( const UObject* Object, FLOAT DeltaTime );

	/**
	 * Reset stats to clean slate.
	 */
	void Reset();

	/**
	 * Dump gathered stats informatoin to the log.
	 */
	void DumpStats();

private:
	/** Mapping from lcass to tick stats. */
	TMap<const UObject*,FTickStats> ObjectToStatsMap;

	/** Number of objects to report. Top X */
	INT	NumObjectsToReport;
	/** Time between dumping to the log in seconds. */
	FLOAT TimeBetweenLogDumps;
	/** Minimum time between log dumps, used for e.g. slow frames dumping. */
	FLOAT MinTimeBetweenLogDumps;
	/** Last time stats where dumped to the log. */
	DOUBLE LastTimeOfLogDump;
	/** Tick time in ms to report if above. */
	FLOAT TimesToReport;
	/** Name of operation performed that is being tracked. */
	FString OperationPerformed;
};

/** Scoped helper structure for capturing tick time. */
struct FScopedDetailTickStats
{
	/**
	 * Constructor, keeping track of object and start time.
	 */
	FScopedDetailTickStats( FDetailedTickStats& InDetailedTickStats, const UObject* ObjectToTrack );

	/**
	 * Destructor, calculating delta time and updating global helper.
	 */
	~FScopedDetailTickStats();

private:
	/** Object to track. */
	const UObject* Object;
	/** Tick start time. */
	DWORD StartCycles;
	/** Detailed tick stats to update. */
	FDetailedTickStats& DetailedTickStats;
};

/**
 * Empty base class for post-ship patching support, allowing per-game
 * code-based level patching, etc.
 */
class FGamePatchHelper
{
public:
	/**
	 * Fix up the world in code however necessary
	 *
	 * @param World UWorld object for the world to fix
	 */
	virtual void FixupWorld(UWorld* World)
	{
	}
};

/** Global GamePatchHelper object that a game can override */
extern FGamePatchHelper* GGamePatchHelper;
