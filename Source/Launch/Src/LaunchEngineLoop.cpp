/*=============================================================================
	LaunchEngineLoop.cpp: Main engine loop.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "LaunchPrivate.h"
#include "UnConsoleSupportContainer.h"

/*-----------------------------------------------------------------------------
	Defines.
-----------------------------------------------------------------------------*/

/*-----------------------------------------------------------------------------
	Initializing registrants.
-----------------------------------------------------------------------------*/

// Static linking support forward declaration.
void InitializeRegistrantsAndRegisterNames();

// Please note that not all of these apply to every game/platform, but it's
// safe to declare them here and never define or reference them.

//	AutoInitializeRegistrants* declarations.
extern void AutoInitializeRegistrantsCore( INT& Lookup );
extern void AutoInitializeRegistrantsEngine( INT& Lookup );
extern void AutoInitializeRegistrantsGameFramework( INT& Lookup );
extern void AutoInitializeRegistrantsUnrealScriptTest( INT& Lookup );
extern void AutoInitializeRegistrantsIpDrv( INT& Lookup );
extern void AutoInitializeRegistrantsUWeb( INT& Lookup );
extern void AutoInitializeRegistrantsXeAudio( INT& Lookup );
extern void AutoInitializeRegistrantsXeDrv( INT& Lookup );
extern void AutoInitializeRegistrantsPS3Drv( INT& Lookup );
extern void AutoInitializeRegistrantsEditor( INT& Lookup );
extern void AutoInitializeRegistrantsUnrealEd( INT& Lookup );
extern void AutoInitializeRegistrantsALAudio( INT& Lookup );
extern void AutoInitializeRegistrantsNullAudio( INT& Lookup );
extern void AutoInitializeRegistrantsWinDrv( INT& Lookup );
extern void AutoInitializeRegistrantsSDLDrv( INT& Lookup );
extern void AutoInitializeRegistrantsSDL2Drv( INT& Lookup );
extern void AutoInitializeRegistrantsWebRTCDrv( INT& Lookup );
extern void AutoInitializeRegistrantsWarfareGame( INT& Lookup );
extern void AutoInitializeRegistrantsWarfareEditor( INT& Lookup );
extern void AutoInitializeRegistrantsOnlineSubsystemLive( INT& Lookup );
extern void AutoInitializeRegistrantsOnlineSubsystemPC( INT& Lookup );
extern void AutoInitializeRegistrantsOnlineSubsystemGameSpy( INT& Lookup );
extern void AutoInitializeRegistrantsGearGame( INT& Lookup );
extern void AutoInitializeRegistrantsGearEditor( INT& Lookup );
extern void AutoInitializeRegistrantsUTGame( INT& Lookup );
extern void AutoInitializeRegistrantsUTEditor( INT& Lookup );
extern void AutoInitializeRegistrantsExampleGame( INT& Lookup );
extern void AutoInitializeRegistrantsExampleEditor( INT& Lookup );

//	AutoGenerateNames* declarations.
extern void AutoGenerateNamesCore();
extern void AutoGenerateNamesEngine();
extern void AutoGenerateNamesGameFramework();
extern void AutoGenerateNamesUnrealScriptTest();
extern void AutoGenerateNamesEditor();
extern void AutoGenerateNamesUnrealEd();
extern void AutoGenerateNamesIpDrv();
extern void AutoGenerateNamesUWeb();
extern void AutoGenerateNamesOnlineSubsystemLive();
extern void AutoGenerateNamesWarfareGame();
extern void AutoGenerateNamesWarfareEditor();
extern void AutoGenerateNamesOnlineSubsystemLive();
extern void AutoGenerateNamesOnlineSubsystemPC();
extern void AutoGenerateNamesOnlineSubsystemPS3();
extern void AutoGenerateNamesOnlineSubsystemGameSpy();
extern void AutoGenerateNamesGearGame();
extern void AutoGenerateNamesGearEditor();
extern void AutoGenerateNamesUTGame();
extern void AutoGenerateNamesUTEditor();
extern void AutoGenerateNamesExampleGame();
extern void AutoGenerateNamesExampleEditor();

// (a build with UnrealEd has both in its Utils.cpp, one with the SDL client in SDL2Splash.cpp; a page and a
// build without a client show no splash)
#if PLATFORM_UNIX && !UT3_WITH_UNREALED && !(UT3_WITH_SDL2 && !PLATFORM_WEB)
#define appShowSplash(x)
void appHideSplash() {}
#elif PLATFORM_UNIX
extern void appShowSplash( const TCHAR* SplashName );
extern void appHideSplash();
#endif


/*-----------------------------------------------------------------------------
	Global variables.
-----------------------------------------------------------------------------*/

#define SPAWN_CHILD_PROCESS_TO_COMPILE 0

// General.
#if _WINDOWS && !CONSOLE
extern "C" {HINSTANCE hInstance;}
#endif

#if PS3
// we use a different GPackage here so that PS3 will use PS3Launch.log to not conflict with PC's
// Launch.log when using -writetohost
extern "C" {TCHAR GPackage[64]=TEXT("PS3Launch");}
#else
extern "C" {TCHAR GPackage[64]=TEXT("Launch");}
#endif

/** Critical section used by MallocThreadSafeProxy for synchronization										*/

#if XBOX
/** Remote debug command																					*/
static CHAR							RemoteDebugCommand[1024];		
/** Critical section for accessing remote debug command														*/
static FCriticalSection				RemoteDebugCriticalSection;	
#endif

/** Helper function called on first allocation to create and initialize GMalloc */
void GCreateMalloc()
{
#if PS3
	#include "FMallocPS3.h"

	// give malloc a buffer to use instead of calling malloc internally
	static char buf[0x8000];
	setvbuf(stdout, buf, _IOLBF, sizeof(buf));

#if USE_FMALLOC_BUILTIN
	FMallocPS3Builtin::StaticInit();
	static FMallocPS3Builtin MallocPS3;
#endif

#if USE_FMALLOC_POOLED
	FMallocPS3Pooled::StaticInit();
	static FMallocPS3Pooled MallocPS3;
#endif

#if USE_FMALLOC_DL
	FMallocPS3DL::StaticInit();
	static FMallocPS3DL MallocPS3;
#endif

	// point to the static object
	GMalloc = &MallocPS3;

#elif defined(XBOX)

#if USE_FMALLOC_POOLED && !USE_FMALLOC_DL
	GMalloc = new FMallocXenonPooled();
#elif USE_FMALLOC_DL
	GMalloc = new FMallocXenonDL();
#endif

#elif _DEBUG && !USE_MALLOC_PROFILER
	GMalloc = new FMallocDebug();
#elif PLATFORM_UNIX || _WIN64
	// (FMallocWindows finds a block's pool from the low 32 bits of its address)
	GMalloc = new FMallocAnsi();
#elif _WINDOWS
	GMalloc = new FMallocWindows();
#else
	#error Please define your platform.
#endif

// so now check to see if we are using a Mem Profiler which wraps the GMalloc
#if TRACK_MEM_USING_TAGS
#if USE_MALLOC_PROFILER || TRACK_MEM_USING_STAT_SECTIONS || KEEP_ALLOCATION_BACKTRACE
	#error Only a single memory allocator should be used at once.  There are multiple defined
#endif	//#if USE_MALLOC_PROFILER || TRACK_MEM_USING_STAT_SECTIONS || KEEP_ALLOCATION_BACKTRACE
	GMalloc = new FMallocProxySimpleTag( GMalloc );
#elif TRACK_MEM_USING_STAT_SECTIONS
#if USE_MALLOC_PROFILER
	warnf(TEXT("Running with multiple allocators defined!"));
#endif	//#if USE_MALLOC_PROFILER
	GMalloc = new FMallocProxySimpleTrack( GMalloc );
#elif KEEP_ALLOCATION_BACKTRACE
    #if _WINDOWS
	    GMalloc = new FMallocProfiler( GMalloc );
    #else
	    GMalloc = new FMallocDebugProxy( GMalloc );
    #endif
#elif USE_MALLOC_PROFILER
	#if (_WINDOWS && !_DEBUG && !LOAD_SYMBOLS_FOR_STACK_WALKING)
		#pragma message("**** MallocProfile not supported in this configuration!**** ")
	#endif
	GMalloc = new FMallocProfiler( GMalloc );
#endif

	// if the allocator is already thread safe, there is no need for the thread safe proxy
	if (!GMalloc->IsInternallyThreadSafe())
	{
		GMalloc = new FMallocThreadSafeProxy( GMalloc );
	}
}

#if defined(XBOX)
static FOutputDeviceFile					Log;
static FOutputDeviceAnsiError				Error;
static FFeedbackContextAnsi					GameWarn;
static FFileManagerXenon					FileManager;
#elif PS3
#include "PS3DownloadableContent.h"
static FSynchronizeFactoryPU				SynchronizeFactory;
static FThreadFactoryPU						ThreadFactory;
static FOutputDeviceFile					Log;
static FOutputDeviceAnsiError				Error;
static FFeedbackContextAnsi					GameWarn;
static FFileManagerPS3						FileManager;
static FQueuedThreadPoolPS3					ThreadPool;
#elif PLATFORM_UNIX
#if UT3_WITH_UNREALED
#include "FFeedbackContextEditor.h"
#endif
#include "ALAudio.h"
#if UT3_WITH_UNREALED
static FFeedbackContextEditor				UnrealEdWarn;
static FCallbackEventDeviceEditor			UnrealEdEventCallback;
static FCallbackQueryDeviceEditor			UnrealEdQueryCallback;
#endif
static FSynchronizeFactoryUnix				SynchronizeFactory;
static FThreadFactoryUnix					ThreadFactory;
static FOutputDeviceFile					Log;
static FOutputDeviceAnsiError				Error;
static FFeedbackContextAnsi					GameWarn;
static FFileManagerUnix						FileManager;
static FQueuedThreadPoolUnix				ThreadPool;
#else
#if UT3_WITH_UNREALED
#include "FFeedbackContextEditor.h"
#endif
#include "ALAudio.h"
static FOutputDeviceFile					Log;
static FOutputDeviceWindowsError			Error;
static FFeedbackContextWindows				GameWarn;
static FFileManagerWindows					FileManager;
#if UT3_WITH_UNREALED
static FFeedbackContextEditor				UnrealEdWarn;
static FCallbackEventDeviceEditor			UnrealEdEventCallback;
static FCallbackQueryDeviceEditor			UnrealEdQueryCallback;
#endif
static FOutputDeviceConsoleWindows			LogConsole;
static FOutputDeviceConsoleWindowsInherited InheritedLogConsole(LogConsole);
static FSynchronizeFactoryWin				SynchronizeFactory;
static FThreadFactoryWin					ThreadFactory;
static FQueuedThreadPoolWin					ThreadPool;
#endif

#include "DownloadableContent.h"
#if GAMENAME == UTGAME
#include "UTDownloadableContent.h"
#include "UTPatchHelper.h"
#endif



static FCallbackEventObserver				GameEventCallback;
static FCallbackQueryDevice					GameQueryCallback;

#if !FINAL_RELEASE
	#if WITH_UE3_NETWORKING
		// this will allow the game to receive object propagation commands from the network
		FListenPropagator					ListenPropagator;
	#endif	//#if WITH_UE3_NETWORKING
#endif

extern	TCHAR								GCmdLine[16384];
/** Whether we are using wxWindows or not */
extern	UBOOL								GUsewxWindows;

/** Thread used for async IO manager */
FRunnableThread*							AsyncIOThread;

/** 
* if TRUE then FDeferredUpdateResource::UpdateResources needs to be called 
* (should only be set on the rendering thread)
*/
UBOOL FDeferredUpdateResource::bNeedsUpdate = TRUE;

#if _WINDOWS
#include "../../Launch/Resources/resource.h"
/** Resource ID of icon to use for Window */
#if   GAMENAME == WARGAME || GAMENAME == GEARGAME
INT			GGameIcon	= IDICON_GoW;
INT			GEditorIcon	= IDICON_Editor;
#elif GAMENAME == UTGAME
INT			GGameIcon	= IDICON_UTGame;
INT			GEditorIcon	= IDICON_Editor;
#elif GAMENAME == EXAMPLEGAME
INT			GGameIcon	= IDICON_DemoGame;
INT			GEditorIcon	= IDICON_DemoEditor;
#else
	#error Hook up your game name here
#endif

#include "../Debugger/UnDebuggerCore.h"
#endif

#if USE_BINK_CODEC
#include "../Bink/Src/FullScreenMovieBink.h"
#endif
#if UT3_WITH_LIBAVMOVIE
#include "LibavMovie.h"
#endif
#if UT3_WEB_PAGE
#include "ue_fsreader_abi.h"
#endif

#if UT3_WEB_PAGE && UT3_WITH_LIBAVMOVIE
#include "ue_pagemovie_abi.h"

/** The page's own player shows the loading movies (the front end's pagemovie module), by their paths there. */
static FString PageMoviePath( const TCHAR* Path )
{
	return FString( Path ).Replace( TEXT("\\"), TEXT("/") );
}
static UBOOL PagePrepareMovie( const TCHAR* Path )
{
	return ue_pagemovie_prepare( TCHAR_TO_UTF8(*PageMoviePath( Path )) ) > 0;
}
static UBOOL PagePlayMovie( const TCHAR* Path )
{
	return ue_pagemovie_play( TCHAR_TO_UTF8(*PageMoviePath( Path )) ) > 0;
}
static void PageStopMovie()
{
	ue_pagemovie_stop();
}
static UBOOL PageMovieSize( const TCHAR* Path, INT& Width, INT& Height )
{
	int W = 0, H = 0;
	if( ue_pagemovie_size( TCHAR_TO_UTF8(*PageMoviePath( Path )), &W, &H ) <= 0 )
	{
		return FALSE;
	}
	Width = W;
	Height = H;
	return TRUE;
}
static void PageMovieOverlay( const BYTE* RGBA, INT Width, INT Height, INT X, INT Y, INT FrameWidth, INT FrameHeight )
{
	ue_pagemovie_overlay( RGBA, Width, Height, X, Y, FrameWidth, FrameHeight );
}
#endif

/** global for full screen movie player */
FFullScreenMovieSupport* GFullScreenMovie = NULL;
/** Initialize the global full screen movie player */
void appInitFullScreenMoviePlayer()
{
	check( GFullScreenMovie == NULL );

	UBOOL bUseSound = !(ParseParam(appCmdLine(),TEXT("nosound")) || GIsBenchmarking);

#if UT3_WITH_LIBAVMOVIE
	// movie textures decode whatever plays (the editor's and with -nomovie too)
	LibavMovieRegisterTextureDecoder();
#endif

	// handle disabling of movies
	if( appStrfind(GCmdLine, TEXT("nomovie")) != NULL || GIsEditor || !GIsGame )
	{
		GFullScreenMovie = FFullScreenMovieFallback::StaticInitialize(bUseSound);
	}
	else
	{
#if USE_BINK_CODEC
		GFullScreenMovie = FFullScreenMovieBink::StaticInitialize(bUseSound);
#elif UT3_WITH_LIBAVMOVIE
		GFullScreenMovie = LibavMovieStaticInitialize(bUseSound);
#if UT3_WEB_PAGE
		const FLibavPageMovies PageMovies = { PagePrepareMovie, PagePlayMovie, PageStopMovie, PageMovieSize, PageMovieOverlay };
		LibavMovieSetPageMovies( PageMovies );
#endif
#else
		GFullScreenMovie = FFullScreenMovieFallback::StaticInitialize(bUseSound);
#endif
	}
	check( GFullScreenMovie != NULL );
}

// From UMakeCommandlet.cpp - See if scripts need rebuilding at runtime
extern UBOOL AreScriptPackagesOutOfDate();

// Lets each platform perform any post appInit processing
extern void appPlatformPostInit();

#if WITH_PANORAMA || _XBOX
/**
 * Returns the title id for this game
 * Licensees need to add their own game(s) here!
 */
DWORD appGetTitleId(void)
{
#if   GAMENAME == EXAMPLEGAME
	return 0;
#elif GAMENAME == WARGAME
	return 0x4D53082B;
#elif GAMENAME == UTGAME
	return 0x4D5707DB;
#elif GAMENAME == GEARGAME
	return 0x4D53082D;
#else
	#error Hook up your game's title id here
#endif
}
#endif

#if WITH_GAMESPY
/**
 * Returns the game name to use with GameSpy
 * Licensees need to add their own game(s) here!
 */
const TCHAR* appGetGameSpyGameName(void)
{
#if GAMENAME == UTGAME
#if PS3
	static TCHAR GSGameName[7];
	GSGameName[0] = TEXT('u');
	GSGameName[1] = TEXT('t');
	GSGameName[2] = TEXT('3');
	GSGameName[3] = TEXT('p');
	GSGameName[4] = TEXT('s');
	GSGameName[5] = TEXT('3');
	GSGameName[6] = 0;
	return GSGameName;
#else
	static TCHAR GSGameName[7];
	GSGameName[0] = TEXT('u');
	GSGameName[1] = TEXT('t');
	GSGameName[2] = TEXT('3');
	GSGameName[3] = TEXT('p');
	GSGameName[4] = TEXT('c');
	GSGameName[5] = 0;
	return GSGameName;
#endif
#elif GAMENAME == WARGAME || GAMENAME == GEARGAME || GAMENAME == EXAMPLEGAME
	return NULL;
#else
	#error Hook up your game's GameSpy game name here
#endif
}

/**
 * Returns the secret key used by this game
 * Licensees need to add their own game(s) here!
 */
const TCHAR* appGetGameSpySecretKey(void)
{
#if GAMENAME == UTGAME
	static TCHAR GSSecretKey[7];
	GSSecretKey[0] = TEXT('n');
	GSSecretKey[1] = TEXT('T');
	GSSecretKey[2] = TEXT('2');
	GSSecretKey[3] = TEXT('M');
	GSSecretKey[4] = TEXT('t');
	GSSecretKey[5] = TEXT('z');
	GSSecretKey[6] = 0;
	return GSSecretKey;
#elif GAMENAME == WARGAME || GAMENAME == GEARGAME || GAMENAME == EXAMPLEGAME
	return NULL;
#else
	#error Hook up your game's secret key here
#endif
}
#endif

/**
 * The single function that sets the gamename based on the #define GAMENAME
 * Licensees need to add their own game(s) here!
 */
void appSetGameName()
{
	// Initialize game name
#if   GAMENAME == EXAMPLEGAME
	appStrcpy(GGameName, TEXT("Example"));
#elif GAMENAME == WARGAME
	appStrcpy(GGameName, TEXT("War"));
#elif GAMENAME == GEARGAME
	appStrcpy(GGameName, TEXT("Gear"));
#elif GAMENAME == UTGAME
	appStrcpy(GGameName, TEXT("UT"));
#else
	#error Hook up your game name here
#endif
}

/**
 * A single function to get the list of the script packages that are used by 
 * the current game (as specified by the GAMENAME #define)
 *
 * @param PackageNames					The output array that will contain the package names for this game (with no extension)
 * @param bCanIncludeEditorOnlyPackages	If possible, should editor only packages be included in the list?
 */
void appGetGameScriptPackageNames(TArray<FString>& PackageNames, UBOOL bCanIncludeEditorOnlyPackages)
{
#if CONSOLE || PLATFORM_UNIX
	// consoles and unix NEVER want to load editor only packages
	bCanIncludeEditorOnlyPackages = FALSE;
#endif

#if   GAMENAME == EXAMPLEGAME
	PackageNames.AddItem(TEXT("ExampleGame"));
//	@todo: ExampleEditor is not in .u form yet
//	if (bCanIncludeEditorOnlyPackages)
//	{
//		PackageNames.AddItem(TEXT("ExampleEditor"));
//	}
#elif GAMENAME == WARGAME
	PackageNames.AddItem(TEXT("WarfareGame"));
	PackageNames.AddItem(TEXT("WarfareGameContent"));
	// we need to cook this as it has weapons which players can carry across maps
	// all non-native script packages need to be identified during cook for SHA signing
	PackageNames.AddItem(TEXT("WarfareGameContentWeapons"));
	if (bCanIncludeEditorOnlyPackages)
	{
		PackageNames.AddItem(TEXT("WarfareEditor"));
	}
#elif GAMENAME == GEARGAME
	PackageNames.AddItem(TEXT("GearGame"));
	PackageNames.AddItem(TEXT("GearGameContent"));
	// we need to cook this as it has weapons which players can carry across maps
	//PackageNames.AddItem(TEXT("GearGameContentWeapons"));
	if (bCanIncludeEditorOnlyPackages)
	{
		PackageNames.AddItem(TEXT("GearEditor"));
	}

#elif GAMENAME == UTGAME
	PackageNames.AddItem(TEXT("UTGame"));
	PackageNames.AddItem(TEXT("UTGameContent"));
#if WITH_UE3_NETWORKING && !CONSOLE
	PackageNames.AddItem(TEXT("UWeb"));
	PackageNames.AddItem(TEXT("WebAdmin"));
#endif
	if (bCanIncludeEditorOnlyPackages)
	{
		PackageNames.AddItem(TEXT("UTEditor"));
	}

#else
	#error Hook up your game name here
#endif
}

/**
 * A single function to get the list of the script packages containing native
 * classes that are used by the current game (as specified by the GAMENAME #define)
 * Licensees need to add their own game(s) to the definition of this function!
 *
 * @param PackageNames					The output array that will contain the package names for this game (with no extension)
 * @param bCanIncludeEditorOnlyPackages	If possible, should editor only packages be included in the list?
 */
void appGetGameNativeScriptPackageNames(TArray<FString>& PackageNames, UBOOL bCanIncludeEditorOnlyPackages)
{
#if CONSOLE || !UT3_WITH_UNREALED
	// consoles and unix NEVER want to load editor only packages
	// (the games' editor packages need UnrealEd, so a build without it skips them too)
	bCanIncludeEditorOnlyPackages = FALSE;
#endif

#if   GAMENAME == EXAMPLEGAME
	PackageNames.AddItem(TEXT("ExampleGame"));
#if XBOX
	#if WITH_UE3_NETWORKING
		// only include this if we are not checking native class sizes.  Currently, the native classes which reside on specific console
		// platforms will cause native class size checks to fail even tho class sizes are hopefully correct on the target platform as the PC 
		// doesn't have access to that native class.
		if( ParseParam(appCmdLine(),TEXT("CHECK_NATIVE_CLASS_SIZES")) == FALSE )
		{
			PackageNames.AddItem(TEXT("OnlineSubsystemLive"));
		}
	#endif	//#if WITH_UE3_NETWORKING
#elif PS3 
#else
	#if WITH_UE3_NETWORKING
		PackageNames.AddItem(TEXT("OnlineSubsystemPC"));
	#endif	//#if WITH_UE3_NETWORKING
#endif
#elif GAMENAME == WARGAME
	PackageNames.AddItem(TEXT("WarfareGame"));
	if (bCanIncludeEditorOnlyPackages)
	{
		PackageNames.AddItem(TEXT("WarfareEditor"));
	}

#if XBOX
	#if WITH_UE3_NETWORKING
		// only include this if we are not checking native class sizes.  Currently, the native classes which reside on specific console
		// platforms will cause native class size checks to fail even tho class sizes are hopefully correct on the target platform as the PC 
		// doesn't have access to that native class.
		if( ParseParam(appCmdLine(),TEXT("CHECK_NATIVE_CLASS_SIZES")) == FALSE )
		{
			PackageNames.AddItem(TEXT("OnlineSubsystemLive"));
		}
	#endif	//#if WITH_UE3_NETWORKING
#elif PS3
	#if WITH_UE3_NETWORKING
		// only include this if we are not checking native class sizes.  Currently, the native classes which reside on specific console
		// platforms will cause native class size checks to fail even tho class sizes are hopefully correct on the target platform as the PC 
		// doesn't have access to that native class.
		if( ParseParam(appCmdLine(),TEXT("CHECK_NATIVE_CLASS_SIZES")) == FALSE )
		{
			PackageNames.AddItem(TEXT("OnlineSubsystemPS3"));
		}
	#endif	//#if WITH_UE3_NETWORKING
#else
#if WITH_PANORAMA
	#if WITH_UE3_NETWORKING
		PackageNames.AddItem(TEXT("OnlineSubsystemLive"));
	#endif	//#if WITH_UE3_NETWORKING
#else
	#if WITH_UE3_NETWORKING
		PackageNames.AddItem(TEXT("OnlineSubsystemPC"));
	#endif	//#if WITH_UE3_NETWORKING
#endif
#endif
#elif GAMENAME == GEARGAME
	PackageNames.AddItem(TEXT("GearGame"));
	if (bCanIncludeEditorOnlyPackages)
	{
		PackageNames.AddItem(TEXT("GearEditor"));
	}
#elif GAMENAME == UTGAME
	PackageNames.AddItem(TEXT("UTGame"));
	if (bCanIncludeEditorOnlyPackages)
	{
		PackageNames.AddItem(TEXT("UTEditor"));
	}
#if WITH_UE3_NETWORKING && !CONSOLE
	PackageNames.AddItem(TEXT("UWeb"));
#endif
#if XBOX
	#if WITH_UE3_NETWORKING
		// only include this if we are not checking native class sizes.  Currently, the native classes which reside on specific console
		// platforms will cause native class size checks to fail even tho class sizes are hopefully correct on the target platform as the PC 
		// doesn't have access to that native class.
		if( ParseParam(appCmdLine(),TEXT("CHECK_NATIVE_CLASS_SIZES")) == FALSE )
		{
			PackageNames.AddItem(TEXT("OnlineSubsystemLive"));
		}
	#endif	//#if WITH_UE3_NETWORKING
#elif PS3 
#if WITH_GAMESPY
	#if WITH_UE3_NETWORKING
		PackageNames.AddItem(TEXT("OnlineSubsystemGameSpy"));
	#endif	//#if WITH_UE3_NETWORKING
#endif
#else
#if WITH_UE3_NETWORKING
	if (GIsCooking && GCookingTarget == UE3::PLATFORM_Xenon)
	{
		PackageNames.AddItem(TEXT("OnlineSubsystemLive"));
	}
	else
	{
#if WITH_GAMESPY
		PackageNames.AddItem(TEXT("OnlineSubsystemGameSpy"));
#else
		// without the GameSpy SDK the game runs on the local online subsystem (see UEngine::InitializeObjectReferences)
		PackageNames.AddItem(TEXT("OnlineSubsystemPC"));
#endif
	}
#endif	//#if WITH_UE3_NETWORKING
#endif
#else
	#error Hook up your game name here
#endif
}

/**
 * A single function to get the list of the script packages that are used by the base engine.
 *
 * @param PackageNames					The output array that will contain the package names for this game (with no extension)
 * @param bCanIncludeEditorOnlyPackages	If possible, should editor only packages be included in the list?
 */
void appGetEngineScriptPackageNames(TArray<FString>& PackageNames, UBOOL bCanIncludeEditorOnlyPackages)
{
#if CONSOLE || PLATFORM_UNIX
	// consoles and unix NEVER want to load editor only packages
	bCanIncludeEditorOnlyPackages = FALSE;
#endif
	PackageNames.AddItem(TEXT("Core"));
	PackageNames.AddItem(TEXT("Engine"));
	PackageNames.AddItem(TEXT("GameFramework"));
	if( bCanIncludeEditorOnlyPackages )
	{
#if UT3_WITH_EDITOR_COMMANDLETS
		PackageNames.AddItem(TEXT("Editor"));
#endif
#if UT3_WITH_UNREALED
		PackageNames.AddItem(TEXT("UnrealEd"));
#endif
	}	
	PackageNames.AddItem(TEXT("UnrealScriptTest"));
#if WITH_UE3_NETWORKING
	PackageNames.AddItem(TEXT("IpDrv"));
#endif	//#if WITH_UE3_NETWORKING
}

/**
 * Gets the list of all native script packages that the game knows about.
 * 
 * @param PackageNames The output list of package names
 * @param bExcludeGamePackages TRUE if the list should only contain base engine packages
 * @param bIncludeLocalizedSeekFreePackages TRUE if the list should include the _LOC_int loc files
 */
void GetNativeScriptPackageNames(TArray<FString>& PackageNames, UBOOL bExcludeGamePackages, UBOOL bIncludeLocalizedSeekFreePackages)
{
	// Assemble array of native script packages.
	appGetEngineScriptPackageNames(PackageNames, !GUseSeekFreeLoading);
	if( !bExcludeGamePackages )
	{
		appGetGameNativeScriptPackageNames(PackageNames, !GUseSeekFreeLoading);
	}

	// required for seek free loading
#if SUPPORTS_SCRIPTPATCH_CREATION
	//@script patcher
	if ( GUseSeekFreeLoading || GIsScriptPatcherActive )
#else
	if( GUseSeekFreeLoading )
#endif
	{
	bIncludeLocalizedSeekFreePackages = TRUE;
	}

	// insert any localization for Seek free packages if requested
	if (bIncludeLocalizedSeekFreePackages)
	{
		for( INT PackageIndex=0; PackageIndex<PackageNames.Num(); PackageIndex++ )
		{
			// only insert localized package if it exists
			FString LocalizedPackageName = PackageNames(PackageIndex) + LOCALIZED_SEEKFREE_SUFFIX;
			FString LocalizedFileName;
			if( !GUseSeekFreeLoading || GPackageFileCache->FindPackageFile( *LocalizedPackageName, NULL, LocalizedFileName ) )
			{
				PackageNames.InsertItem(*LocalizedPackageName, PackageIndex);
				// skip over the package that we just localized
				PackageIndex++;
			}
		}
	}
}

/**
 * Gets the list of packages that are precached at startup for seek free loading
 *
 * @param PackageNames The output list of package names
 * @param EngineConfigFilename Optional engine config filename to use to lookup the package settings
 */
void GetNonNativeStartupPackageNames(TArray<FString>& PackageNames, const TCHAR* EngineConfigFilename=NULL)
{
	// if we aren't cooking, we actually just want to use the cooked startup package as the only startup package
	if (!GIsUCC && !GIsEditor)
	{
		// make sure the startup package exists
		PackageNames.AddItem(FString(TEXT("Startup")));
	}
	else
	{
		// look for any packages that we want to force preload at startup
		TMultiMap<FString,FString>* PackagesToPreload = GConfig->GetSectionPrivate( TEXT("Engine.StartupPackages"), 0, 1, 
			EngineConfigFilename ? EngineConfigFilename : GEngineIni );
		if (PackagesToPreload)
		{
			// go through list and add to the array
			for( TMultiMap<FString,FString>::TIterator It(*PackagesToPreload); It; ++It )
			{
				if (It.Key() == TEXT("Package"))
				{
					// add this package to the list to be fully loaded later
					PackageNames.AddItem(*(It.Value()));
				}
			}
		}
	}
}

/**
 * Kicks off a list of packages to be read in asynchronously in the background by the
 * async file manager. The package will be serialized from RAM later.
 * 
 * @param PackageNames The list of package names to async preload
 */
void AsyncPreloadPackageList(const TArray<FString>& PackageNames)
{
	// Iterate over all native script packages and preload them.
	for (INT PackageIndex=0; PackageIndex<PackageNames.Num(); PackageIndex++)
	{
		// let ULinkerLoad class manage preloading
		ULinkerLoad::AsyncPreloadPackage(*PackageNames(PackageIndex));
	}
}

/**
 * Fully loads a list of packages.
 * 
 * @param PackageNames The list of package names to load
 */
void LoadPackageList(const TArray<FString>& PackageNames)
{
	// Iterate over all native script packages and fully load them.
	for( INT PackageIndex=0; PackageIndex<PackageNames.Num(); PackageIndex++ )
	{
		UObject* Package = UObject::LoadPackage(NULL, *PackageNames(PackageIndex), LOAD_None);
	}
}

/**
 * This will load up all of the various "core" .u packages.
 * 
 * We do this as an optimization for load times.  We also do this such that we can be assured that 
 * all of the .u classes are loaded so we can then verify them.
 *
 * @param bExcludeGamePackages	Whether to exclude game packages
 */
void LoadAllNativeScriptPackages( UBOOL bExcludeGamePackages )
{
	TArray<FString> PackageNames;

	// call the shared function to get all native script package names
	GetNativeScriptPackageNames(PackageNames, bExcludeGamePackages, FALSE);

	// load them
	LoadPackageList(PackageNames);
}

/**
 * This function will look at the given command line and see if we have passed in a map to load.
 * If we have then use that.
 * If we have not then use the DefaultLocalMap which is stored in the Engine.ini
 * 
 * @see UGameEngine::Init() for this method of getting the correct start up map
 *
 * @param CommandLine Commandline to use to get startup map (NULL or "" will return default startup map)
 *
 * @return Name of the startup map without an extension (so can be used as a package name)
 */
FString GetStartupMap(const TCHAR* CommandLine)
{
	FURL DefaultURL;
	DefaultURL.LoadURLConfig( TEXT("DefaultPlayer"), GGameIni );

	// convert commandline to a URL
	FString Error;
	TCHAR Parm[4096]=TEXT("");
	const TCHAR* Tmp = CommandLine ? CommandLine : TEXT("");
	if (!ParseToken( Tmp, Parm, ARRAY_COUNT(Parm), 0 ) || Parm[0]=='-')
	{
		appStrcpy(Parm, *FURL::DefaultLocalMap);
	}
	FURL URL(&DefaultURL, Parm, TRAVEL_Partial);

	// strip off extension of the map if there is one
	return FFilename(URL.Map).GetBaseFilename();
}

/**
 * Load all startup packages. If desired preload async followed by serialization from memory.
 * Only native script packages are loaded from memory if we're not using the GUseSeekFreeLoading
 * codepath as we need to reset the loader on those packages and don't want to keep the bulk
 * data around. Native script packages don't have any bulk data so this doesn't matter.
 *
 * The list of additional packages can be found at Engine.StartupPackages and if seekfree loading
 * is enabled, the startup map is going to be preloaded as well.
 */
void LoadStartupPackages()
{
	// should script packages load from memory?
	UBOOL bSerializeStartupPackagesFromMemory = FALSE;
	GConfig->GetBool(TEXT("Engine.StartupPackages"), TEXT("bSerializeStartupPackagesFromMemory"), bSerializeStartupPackagesFromMemory, GEngineIni);

	// Get all native script package names.
	TArray<FString> NativeScriptPackages;
	GetNativeScriptPackageNames(NativeScriptPackages, FALSE, FALSE);

	// Get list of non-native startup packages.
	TArray<FString> NonNativeStartupPackages;
	GetNonNativeStartupPackageNames(NonNativeStartupPackages);

	if( bSerializeStartupPackagesFromMemory )
	{
		// start preloading them
		AsyncPreloadPackageList(NativeScriptPackages);

		if( GUseSeekFreeLoading )
		{
			// kick them off to be preloaded
			AsyncPreloadPackageList(NonNativeStartupPackages);

			// get default startup map
			FString DefaultStartupMap = GetStartupMap(NULL);

			// get commandline startup map
			FString UsedStartupMap = GetStartupMap(appCmdLine());

			// kick off startup map (but don't add it to the list to load later, because UGameEngine::Init will load it)
			// but only if we are loading into the startup map
			if (UsedStartupMap == DefaultStartupMap)
			{
				debugf(TEXT("Preloading (default) startup map %s"), *DefaultStartupMap);
				ULinkerLoad::AsyncPreloadPackage(*DefaultStartupMap);
			}
		}
	}

	// Load the native script packages.
	LoadPackageList(NativeScriptPackages);

	if( !GUseSeekFreeLoading && !GIsEditor )
	{
		// Reset loaders on native script packages as they are always fully loaded. This ensures the memory
		// for the async preloading process can be reclaimed.
		for( INT PackageIndex=0; PackageIndex<NativeScriptPackages.Num(); PackageIndex++ )
		{
			const FString& PackageName = NativeScriptPackages(PackageIndex);
			UPackage* Package = FindObjectChecked<UPackage>(NULL,*PackageName,TRUE);
			UObject::ResetLoaders( Package );
		}
	}
#if !CONSOLE
	// with PC seekfree, the shadercaches are loaded specially, they aren't cooked in, so at 
	// this point, their linkers are still in memory and should be reset
	else
	{
		for (TObjectIterator<UShaderCache> It; It; ++It)
		{
			UObject::ResetLoaders(It->GetOutermost());
		}
	}
#endif

	// Load the other startup packages.
	LoadPackageList(NonNativeStartupPackages);
}

/**
 * Get a list of all packages that may be needed at startup, and could be
 * loaded async in the background when doing seek free loading
 *
 * @param PackageNames The output list of package names
 * @param EngineConfigFilename Optional engine config filename to use to lookup the package settings
 */
void appGetAllPotentialStartupPackageNames(TArray<FString>& PackageNames, const TCHAR* EngineConfigFilename)
{
	// native script packages
	GetNativeScriptPackageNames(PackageNames, FALSE, TRUE);
	// startup packages from .ini
	GetNonNativeStartupPackageNames(PackageNames, EngineConfigFilename);
	// add the startup map
	PackageNames.AddItem(*GetStartupMap(NULL));

	// go through and add localized versions of each package for all known languages
	// since they could be used at runtime depending on the language at runtime
	INT NumPackages = PackageNames.Num();
	for (INT PackageIndex = 0; PackageIndex < NumPackages; PackageIndex++)
	{
		// add the packagename with _XXX language extension
	    for (INT LangIndex = 0; GKnownLanguageExtensions[LangIndex]; LangIndex++)
		{
			PackageNames.AddItem(*(PackageNames(PackageIndex) + TEXT("_") + GKnownLanguageExtensions[LangIndex]));
		}
	}
}

/**
* Add a new entry to the list of shader source files
* Only unique entries which can be loaded are added as well as their #include files
*
* @param ShaderSourceFiles - [out] list of shader source files to add to
* @param ShaderFilename - shader file to add
*/
static void AddShaderSourceFileEntry( TArray<FString>& ShaderSourceFiles, const FString& ShaderFilename)
{
	FString ShaderFilenameBase( FFilename(ShaderFilename).GetBaseFilename() );

	// get the filename for the the vertex factory type
	if( !ShaderSourceFiles.ContainsItem(ShaderFilenameBase) )
	{
		ShaderSourceFiles.AddItem(ShaderFilenameBase);

		TArray<FString> ShaderIncludes;
		GetShaderIncludes(*ShaderFilenameBase,ShaderIncludes);
		for( INT IncludeIdx=0; IncludeIdx < ShaderIncludes.Num(); IncludeIdx++ )
		{
			ShaderSourceFiles.AddUniqueItem(ShaderIncludes(IncludeIdx));
		}
	}
}

/**
* Generate a list of shader source files that engine needs to load
*
* @param ShaderSourceFiles - [out] list of shader source files to add to
*/
void appGetAllShaderSourceFiles( TArray<FString>& ShaderSourceFiles )
{
	// add all shader source files for hashing
	for( TLinkedList<FVertexFactoryType*>::TIterator FactoryIt(FVertexFactoryType::GetTypeList()); FactoryIt; FactoryIt.Next() )
	{
		FVertexFactoryType* VertexFactoryType = *FactoryIt;
		if( VertexFactoryType )
		{
			FString ShaderFilename(VertexFactoryType->GetShaderFilename());
			AddShaderSourceFileEntry(ShaderSourceFiles,ShaderFilename);
		}
	}
	for( TLinkedList<FShaderType*>::TIterator ShaderIt(FShaderType::GetTypeList()); ShaderIt; ShaderIt.Next() )
	{
		FShaderType* ShaderType = *ShaderIt;
		if( ShaderType )
		{
			FString ShaderFilename(ShaderType->GetShaderFilename());
			AddShaderSourceFileEntry(ShaderSourceFiles,ShaderFilename);
		}
	}
	// also always add the MaterialTemplate.usf shader file
	AddShaderSourceFileEntry(ShaderSourceFiles,FString(TEXT("MaterialTemplate")));
	AddShaderSourceFileEntry(ShaderSourceFiles,FString(TEXT("Common")));
	AddShaderSourceFileEntry(ShaderSourceFiles,FString(TEXT("Definitions")));	
}

/**
* Kick off SHA verification for all shader source files
*/
void VerifyShaderSourceFiles()
{
	// get the list of shader files that can be used
	TArray<FString> ShaderSourceFiles;
	appGetAllShaderSourceFiles(ShaderSourceFiles);
	for( INT ShaderFileIdx=0; ShaderFileIdx < ShaderSourceFiles.Num(); ShaderFileIdx++ )
	{
		// load each shader source file. This will cache the shader source data after it has been verified
		LoadShaderSourceFile(*ShaderSourceFiles(ShaderFileIdx));
	}
}


/**
 * Checks for native class script/ C++ mismatch of class size and member variable
 * offset. Note that only the first and last member variable of each class in addition
 * to all member variables of noexport classes are verified to work around a compiler
 * limitation. The code is disabled by default as it has quite an effect on compile
 * time though is an invaluable tool for sanity checking and bringing up new
 * platforms.
 */
// one very long function of independent checks: optimizing it takes the compiler many minutes and gains nothing
#pragma optimize("", off)
void CheckNativeClassSizes()
{
#if CHECK_NATIVE_CLASS_SIZES  // pass in via /DCHECK_NATIVE_CLASS_SIZES or set CL=/DCHECK_NATIVE_CLASS_SIZES and then this will be activated.  Good for setting up on your continuous integration machine
	debugf(TEXT("CheckNativeClassSizes..."));
	UBOOL Mismatch = FALSE;
	VERIFY_CLASS_SIZE_NODIE(AWeapon);
	VERIFY_CLASS_SIZE_NODIE(AKActor);
	#define NAMES_ONLY
	#define AUTOGENERATE_NAME(name)
	#define AUTOGENERATE_FUNCTION(cls,idx,name)
	#define VERIFY_CLASS_SIZES
	#include "CoreClasses.h"
	#include "EngineGameEngineClasses.h"
	#include "EngineClasses.h"
	#include "EngineAIClasses.h"
	#include "EngineMaterialClasses.h"
	#include "EngineTerrainClasses.h"
	#include "EnginePhysicsClasses.h"
	#include "EngineSequenceClasses.h"
	#include "EngineSoundClasses.h"
	#include "EngineInterpolationClasses.h"
	#include "EngineParticleClasses.h"
	#include "EngineAnimClasses.h"
	#include "EngineDecalClasses.h"
	#include "EngineFogVolumeClasses.h"
	#include "EnginePrefabClasses.h"
	#include "EngineUserInterfaceClasses.h"
	#include "EngineUIPrivateClasses.h"
	#include "EngineUISequenceClasses.h"
	#include "EngineFoliageClasses.h"
	#include "EngineSpeedTreeClasses.h"
	#include "EngineLensFlareClasses.h"
	#include "GameFrameworkClasses.h"
	#include "GameFrameworkAnimClasses.h"
	#include "UnrealScriptTestClasses.h"
#if UT3_WITH_EDITOR_COMMANDLETS
	#include "EditorClasses.h"
#endif
#if UT3_WITH_UNREALED
	#include "UnrealEdClasses.h"
	#include "UnrealEdCascadeClasses.h"
	#include "UnrealEdPrivateClasses.h"
#endif
#if WITH_UE3_NETWORKING
	#include "IpDrvClasses.h"
#endif	//#if WITH_UE3_NETWORKING
#if GAMENAME == WARGAME
#include "WarfareGameClasses.h"
#include "WarfareGameCameraClasses.h"
#include "WarfareGameSequenceClasses.h"
#include "WarfareGameSpecialMovesClasses.h"
#include "WarfareGameVehicleClasses.h"
#include "WarfareGameSoundClasses.h"
#include "WarfareGameAIClasses.h"
#if !CONSOLE
	#include "WarfareEditorClasses.h"
#endif
#elif GAMENAME == GEARGAME
#include "GearGameClasses.h"
#include "GearGameCameraClasses.h"
#include "GearGameSequenceClasses.h"
#include "GearGameSpecialMovesClasses.h"
#include "GearGameVehicleClasses.h"
#include "GearGameSoundClasses.h"
#include "GearGameAIClasses.h"
#include "GearGameWeaponClasses.h"
#include "GearGameUIClasses.h"
#if !CONSOLE
	#include "GearEditorClasses.h"
#endif
#elif GAMENAME == UTGAME
#include "UTGameClasses.h"
#include "UTGameAnimationClasses.h"
#include "UTGameSequenceClasses.h"
#include "UTGameUIClasses.h"
#include "UTGameAIClasses.h"
#include "UTGamevehicleClasses.h"
#include "UTGameOnslaughtClasses.h"
#include "UTGameUIFrontEndClasses.h"
#if WITH_UE3_NETWORKING && !CONSOLE
	#include "UWebClasses.h"
#endif
#if UT3_WITH_UNREALED
	#include "UTEditorClasses.h"
#endif

#elif GAMENAME == EXAMPLEGAME
	#include "ExampleGameClasses.h"
#if UT3_WITH_UNREALED
    #include "ExampleEditorClasses.h"
#endif
#else
	#error Hook up your game name here
#endif
	#undef AUTOGENERATE_FUNCTION
	#undef AUTOGENERATE_NAME
	#undef NAMES_ONLY
	#undef VERIFY_CLASS_SIZES

	if( ( Mismatch == TRUE ) && ( GIsUnattended == TRUE ) )
	{
		appErrorf( NAME_Error, *LocalizeUnrealEd("Error_ScriptClassSizeMismatch") );
	}
	else if( Mismatch == TRUE )
	{
		appErrorf( NAME_FriendlyError, *LocalizeUnrealEd("Error_ScriptClassSizeMismatch") );
	}
	else
	{
		debugf(TEXT("CheckNativeClassSizes completed with no errors"));
	}
#endif  // #fi CHECK_NATIVE_CLASS_SIZES 
}
#pragma optimize("", on)


//#define EPICINTERNAL_CHECK_FOR_WARFARE_MILESTONE_BUILD 0 // this is set by the build machine
#define EPICINTERNAL_THIS_IS_WARFARE_MILESTONE_BUILD 0 // in the warfare branch set this to 1.  In the main branch set this to 0
/**
 * This is meant for internal epic usage to check and see if the game is allowed to run.
 * This is specifically meant to be used to check and see if warfare is using a special
 * milestone build or not
 **/
void CheckForWarfareMiletoneBuild()
{
	if( ( FString(GGameName) == TEXT("War") )
		&& ( EPICINTERNAL_THIS_IS_WARFARE_MILESTONE_BUILD == 0 )
		)
	{
		appMsgf( AMT_OK, TEXT("Your build is not the special warfare build!  Please use the warfare-artist-sync.bat to get the correct build." ) );
		GIsRequestingExit = TRUE;
	}
}

/**
 * Update GCurrentTime/ GDeltaTime while taking into account max tick rate.
 */
void appUpdateTimeAndHandleMaxTickRate()
{
	// start at now minus a millisecond so we don't get a zero delta.
	static DOUBLE LastTime = appSeconds() - 0.0001;

	// Figure out whether we want to use real or fixed time step.
	UBOOL bUseFixedTimeStep = GIsBenchmarking;
#if ALLOW_TRACEDUMP
	extern UBOOL GShouldTraceGameTick;
	extern UBOOL GShouldTraceRenderTick;
	bUseFixedTimeStep = bUseFixedTimeStep || GShouldTraceGameTick || GShouldTraceRenderTick;
#endif

	// Calculate delta time and update time.
	// -benchmarkfps=<n>: every frame is 1/n seconds long, whatever the clock says (a dedicated server's frames are
	// otherwise as long as its tick rate makes them): for tests that must step alike in two builds, and for tests
	// of what depends on the frame's length.
	static FLOAT FixedFPS = -1.f;
	if( FixedFPS < 0.f && (!Parse( appCmdLine(), TEXT("benchmarkfps="), FixedFPS ) || FixedFPS < 1.f) )
	{
		FixedFPS = 0.f;
	}
	bUseFixedTimeStep = bUseFixedTimeStep || FixedFPS > 0.f;
	if( bUseFixedTimeStep )
	{
		GDeltaTime		= 1.0f / (FixedFPS > 0.f ? FixedFPS : 30.0f);
		LastTime		= GCurrentTime;
		GCurrentTime	+= GDeltaTime;
	}
	else
	{
		// Calculate delta time.
		GCurrentTime		= appSeconds();
		FLOAT DeltaTime		= GCurrentTime - LastTime;

		// Negative delta time means something is wrong with the system. Error out so user can address issue.
		if( DeltaTime < 0 )
		{
			// AMD dual-core systems are a known issue that require AMD CPU drivers to be installed. Installer will take care of this for shipping.
			appErrorf(TEXT("Detected negative delta time - on AMD systems please install http://www.amd.com/us-en/Processors/TechnicalResources/0,,30_182_871_13118,00.html"));
		}

		// Get max tick rate based on network settings and current delta time.
		// (In a page the browser paces the frames, one per display refresh at most: the smoothed rate would wait
		// inside a frame for a rate it works out from frames that already waited for the display.)
		FLOAT MaxTickRate	= GEngine->GetMaxTickRate( DeltaTime, !GIsWebPage );
		FLOAT WaitTime		= 0;
		// Convert from max FPS to wait time.
		if( MaxTickRate > 0 )
		{
			WaitTime = Max( 1.f / MaxTickRate - DeltaTime, 0.f );
		}

		// Enforce maximum framerate and smooth framerate by waiting.
		STAT( DOUBLE ActualWaitTime = 0.f ); 
		if( WaitTime > 0 )
		{
			STAT(FScopeSecondsCounter ActualWaitTimeTimer(ActualWaitTime));
			SCOPE_CYCLE_COUNTER(STAT_GameTickWaitTime);

			// Sleep if we're waiting more than 5 ms. We set the scheduler granularity to 1 ms
			// at startup on PC. We reserve 2 ms of slack time which we will wait for by giving
			// up our timeslice.
			if( WaitTime > 5 / 1000.f )
			{
				appSleep( WaitTime - 3 / 1000.f );
			}

			// Give up timeslice for remainder of wait time.
			DOUBLE WaitStartTime = GCurrentTime;
			while( GCurrentTime - WaitStartTime < WaitTime )
			{
				GCurrentTime = appSeconds();
				appSleep( 0 );
			}
		}

		SET_FLOAT_STAT(STAT_GameTickWantedWaitTime,WaitTime * 1000.f);
		SET_FLOAT_STAT(STAT_GameTickAdditionalWaitTime,Max<FLOAT>((ActualWaitTime-WaitTime)*1000.f,0.f));

		GDeltaTime		= GCurrentTime - LastTime;
		LastTime		= GCurrentTime;
	}
}

/*-----------------------------------------------------------------------------
	FEngineLoop implementation.
-----------------------------------------------------------------------------*/

INT FEngineLoop::PreInit( const TCHAR* CmdLine )
{
	// remember thread id of the main thread
	GGameThreadId = appGetCurrentThreadId();
	GIsGameThreadIdInitialized = TRUE;

	// setup the streaming resource flush function pointer
	GFlushStreamingFunc = &FlushResourceStreaming;

	// Set the game name.
	appSetGameName();

	// Figure out whether we want to override the package map with the seekfree version. Needs to happen before the first call
	// to UClass::Link!
	GUseSeekFreePackageMap	= GUseSeekFreePackageMap || ParseParam( CmdLine, TEXT("SEEKFREEPACKAGEMAP") );
	// Figure out whether we are cooking for the demo or not.
	GIsCookingForDemo		= ParseParam( CmdLine, TEXT("COOKFORDEMO"));

	// look early for the editor token
	UBOOL bHasEditorToken = FALSE;
#if !CONSOLE
	// Figure out whether we're the editor, ucc or the game.
	const SIZE_T CommandLineSize = appStrlen(CmdLine)+1;
	TCHAR* CommandLineCopy			= new TCHAR[ CommandLineSize ];
	appStrcpy( CommandLineCopy, CommandLineSize, CmdLine );
	const TCHAR* ParsedCmdLine	= CommandLineCopy;
	FString Token				= ParseToken( ParsedCmdLine, 0);

	// trim any whitespace at edges of string - this can happen if the token was quoted with leaing or trailing whitespace
	// VC++ tends to do this in its "external tools" config
	Token = Token.Trim();

	bHasEditorToken = Token == TEXT("EDITOR");

	// set the seek free loading flag if it's given if we are running a commandlet or not
#if SHIPPING_PC_GAME
	// shipping PC game implies seekfreeloading for non-commandlets/editor
	GUseSeekFreeLoading = !bHasEditorToken;
#else
	GUseSeekFreeLoading = ParseParam(CmdLine, TEXT("SEEKFREELOADING")) && !bHasEditorToken;
	// neither asked for nor refused (-noseekfreeloading): appInit decides by what the game folder holds
	GDetectCookedGame = !GUseSeekFreeLoading && !bHasEditorToken && !ParseParam(CmdLine, TEXT("NOSEEKFREELOADING"));
#endif
#endif

	// Force a log flush after each line
	GForceLogFlush = ParseParam( CmdLine, TEXT("FORCELOGFLUSH") );

	// Override compression settings wrt size.
	GAlwaysBiasCompressionForSize = ParseParam( CmdLine, TEXT("BIASCOMPRESSIONFORSIZE") );


#ifdef XBOX
	appInit( CmdLine, &Log, NULL       , &Error, &GameWarn, &FileManager, &GameEventCallback, &GameQueryCallback, FConfigCacheIni::Factory );
	// WarGame uses a movie so we don't need to load and display the splash screen.
	#if GAMENAME != WARGAME
	appXenonShowSplash(TEXT("Xbox360\\Splash.bmp"));
	#endif
#else  // XBOX
	// This is done in appXenonInit on Xenon.
	GSynchronizeFactory = &SynchronizeFactory;
	GThreadFactory		= &ThreadFactory;

	GThreadPool = &ThreadPool;
	verify(GThreadPool->Create(1));

	FOutputDeviceConsole *LogConsolePtr = NULL;
#if _WINDOWS
	// see if we were launched from our .com command line launcher
	InheritedLogConsole.Connect();
	LogConsolePtr = &InheritedLogConsole;
#endif

	#if GAMENAME == UTGAME
		#if WITH_GAMESPY
		FString ModdedCmdLine(CmdLine);
		FString IgnoredString;
		// Append the default engine ini overload if not present
		if (Parse(CmdLine,TEXT("DEFENGINEINI="),IgnoredString) == FALSE)
		{
			ModdedCmdLine += TEXT(" -DEFENGINEINI=");
			ModdedCmdLine += appGameConfigDir();
			ModdedCmdLine += TEXT("DefaultEngineGameSpy.ini");
			CmdLine = *ModdedCmdLine;
		}
		#endif
	#elif GAMENAME == WARGAME
		#if WITH_PANORAMA
		FString ModdedCmdLine(CmdLine);
		FString IgnoredString;
		// Append the default engine ini overload if not present
		if (Parse(CmdLine,TEXT("DEFENGINEINI="),IgnoredString) == FALSE)
		{
			ModdedCmdLine += TEXT(" -DEFENGINEINI=");
			ModdedCmdLine += appGameConfigDir();
			ModdedCmdLine += TEXT("DefaultEngineG4WLive.ini");
			CmdLine = *ModdedCmdLine;
		}
		#endif
	#endif


	FOutputDevice* LogToUse = &Log;
	if (ParseParam( CmdLine, TEXT("nowrite")))
	{
		LogToUse = GNull;
	}
	appInit( CmdLine, &Log, LogConsolePtr, &Error, &GameWarn, &FileManager, &GameEventCallback, &GameQueryCallback, FConfigCacheIni::Factory );

#endif	// XBOX

#if _WINDOWS
	const INT MinResolution[] = {640,480};
	if ( GetSystemMetrics(SM_CXSCREEN) < MinResolution[0] || GetSystemMetrics(SM_CYSCREEN) < MinResolution[1] )
	{
		appMsgf(AMT_OK, *LocalizeError(TEXT("Error_ResolutionTooLow"), TEXT("Launch")));
		appRequestExit( FALSE );
	}

	extern UBOOL HandleGameExplorerIntegration(const TCHAR* CmdLine);
	// allow for game explorer processing (including parental controls)
	if (HandleGameExplorerIntegration(appCmdLine()) == FALSE)
	{
		appRequestExit(FALSE);
	}

#if WITH_FIREWALL_SUPPORT
	extern void HandleFirewallIntegration(const TCHAR* CmdLine);
	if( ParseParam( appCmdLine(), TEXT( "installfw" ) ) || ParseParam( appCmdLine(), TEXT( "uninstallfw" ) ) )
	{
		HandleFirewallIntegration( appCmdLine() );
		appRequestExit( FALSE );
	}
#endif // WITH_FIREWALL_SUPPORT
#endif // _WINDOWS

#if !CONSOLE
	// The renderer of a game run: a switch, the choice kept from an earlier run, or the default.
	if( !bHasEditorToken && Token != TEXT("SERVER") && Token != TEXT("MAKE") )
	{
		extern void ufrontSelectRenderDevice( const TCHAR* DefaultDevice );
#if UT3_WITH_GL
		ufrontSelectRenderDevice( TEXT("UT3GL") );
#elif UT3_WITH_D3D9
		ufrontSelectRenderDevice( TEXT("D3D9") );
#else
		ufrontSelectRenderDevice( TEXT("Null") );
#endif
	}
#endif

	// Initialize system settings before anyone tries to use it...
	GSystemSettings.Initialize( bHasEditorToken );
	
	// Initialize global shadow volume setting
    GConfig->GetBool( TEXT("Engine.Engine"), TEXT("AllowShadowVolumes"), GAllowShadowVolumes, GEngineIni );

#if _WINDOWS
	// see if we are running a remote desktop session
	UBOOL bRunningRemoteDesktop = GetSystemMetrics(SM_REMOTESESSION);
#elif !CONSOLE
	UBOOL bRunningRemoteDesktop = FALSE;
#endif

	// (every desktop system: the game's packages are cooked for these levels, the top mips of textures are gone)
#if !CONSOLE
	// get compatibility level
	const FCompatibilityLevelInfo MachineCompatLevel = appGetCompatibilityLevel();

	// set compatibility setting the first time the game is run
	// Don't set the CompatLevel if we're running remote desktop or in the editor.
	if ( !bRunningRemoteDesktop && !bHasEditorToken )
	{
		// deliberately write AppCompat info to EngineIni because if it is regenerated it won't have compat level settings copied into it.
		// By adding the CompatLevel results to the EngineIni file we ensure that always generate the Compat level settings when EngineIni is
		// regenerated.
		const TCHAR* AppCompatStr = TEXT("AppCompat");
		const TCHAR* AppCompatCompositeEntryStr = TEXT("CompatLevelComposite");
		const TCHAR* AppCompatCPUEntryStr = TEXT("CompatLevelCPU");
		const TCHAR* AppCompatGPUEntryStr = TEXT("CompatLevelGPU");
		FCompatibilityLevelInfo NewAppCompatLevel(0,0,0);
		FCompatibilityLevelInfo PreviouslySetCompatLevel(0,0,0);
		UBOOL bCompatLevelPreviouslySet = GConfig->GetInt( AppCompatStr, AppCompatCompositeEntryStr, (INT&)PreviouslySetCompatLevel.CompositeLevel, GEngineIni );
		bCompatLevelPreviouslySet &= GConfig->GetInt( AppCompatStr, AppCompatCPUEntryStr, (INT&)PreviouslySetCompatLevel.CPULevel, GEngineIni );
		bCompatLevelPreviouslySet &= GConfig->GetInt( AppCompatStr, AppCompatGPUEntryStr, (INT&)PreviouslySetCompatLevel.GPULevel, GEngineIni );
		debugf(NAME_Init, TEXT("Machine  detected compatibility level: Composite: %d. CPU: %d. GPU: %d."), MachineCompatLevel.CompositeLevel, MachineCompatLevel.CPULevel, MachineCompatLevel.GPULevel);
		debugf(NAME_Init, TEXT("Previous detected compatibility level: Composite: %d. CPU: %d. GPU: %d."), PreviouslySetCompatLevel.CompositeLevel, PreviouslySetCompatLevel.CPULevel, PreviouslySetCompatLevel.GPULevel);

		if (bCompatLevelPreviouslySet)
		{
			NewAppCompatLevel = PreviouslySetCompatLevel;
		}

		// Check if compatibility settings are given in the command line. They could override PCCompat tool settings.
		UBOOL bCompatScaleOverriden = Parse(appCmdLine(), TEXT("CompatScale="), (INT&)NewAppCompatLevel.CompositeLevel);
		if (bCompatScaleOverriden)
		{
			NewAppCompatLevel.CPULevel = NewAppCompatLevel.CompositeLevel;
			NewAppCompatLevel.GPULevel = NewAppCompatLevel.CompositeLevel;
			// if they specify < 0 override, use the detected compat level (gives a way to re-detect the defaults)
			if (NewAppCompatLevel.CompositeLevel < 0)
			{
				NewAppCompatLevel = MachineCompatLevel;
				debugf(NAME_Init, TEXT("Compatibility level overriden from the command line: forcing to detected level."));
			} else
			{
				debugf(NAME_Init, TEXT("Compatibility level overriden from the command line: %d"), NewAppCompatLevel.CompositeLevel);
			}
		}

		// set the detected compat level if we didn't override it and haven't set it before
		if (!bCompatScaleOverriden && !bCompatLevelPreviouslySet)
		{
			NewAppCompatLevel = MachineCompatLevel;
		}

		// only set the new compat level if:
		// * command line override
		// OR
		// * we haven't set it before.
		if (bCompatScaleOverriden || !bCompatLevelPreviouslySet )
		{
			// apply the new settings, but only write to the ini if we didn't explicitly override
			if (appSetCompatibilityLevel(NewAppCompatLevel, !bCompatScaleOverriden))
			{
				if (!bCompatScaleOverriden)
				{
					debugf(NAME_Init, TEXT("Writing new compatibility level to ini. Composite: %d. CPU: %d. GPU: %d."), NewAppCompatLevel.CompositeLevel, NewAppCompatLevel.CPULevel, NewAppCompatLevel.GPULevel);
					GConfig->SetInt( AppCompatStr, AppCompatCompositeEntryStr, NewAppCompatLevel.CompositeLevel, GEngineIni );
					GConfig->SetInt( AppCompatStr, AppCompatCPUEntryStr, NewAppCompatLevel.CPULevel, GEngineIni );
					GConfig->SetInt( AppCompatStr, AppCompatGPUEntryStr, NewAppCompatLevel.GPULevel, GEngineIni );
					GConfig->Flush( FALSE, GEngineIni );
					// (the level's values, now in the ini, went over what the command line's -ini: switches ask
					// of [SystemSettings]: they are put back and read again)
					extern void appApplyIniOverrides( UBOOL bSay );
					appApplyIniOverrides( FALSE );
					GSystemSettings.ReloadFromIni();
				}
			}
		}
	}
#endif

	// Initialize the RHI.
#if UT3_WITH_GL
	{
		// the renderers this build has beside the null one: UT3GL, and SimpleGL when the run's choice is that one
		// (-SIMPLEGLRENDERER: the switch, or the choice an earlier run kept, see RenderChoice.h)
		extern FDynamicRHI* UT3GLCreateRHI();
		extern FDynamicRHI* SimpleGLCreateRHI();
		extern FDynamicRHI* (*GCreatePlatformRHI)();
		GCreatePlatformRHI = ParseParam(appCmdLine(),TEXT("SIMPLEGLRENDERER")) ? &SimpleGLCreateRHI : &UT3GLCreateRHI;
	}
#endif
	RHIInit();

#if !CONSOLE && !PLATFORM_UNIX   // !!! FIXME: get this into Unix port.
#if SPAWN_CHILD_PROCESS_TO_COMPILE
	// If the scripts need rebuilding, ask the user if they'd like to rebuild them
	//@script patcher
	if(Token != TEXT("MAKE") && Token != TEXT("PatchScript"))
	{	
		UBOOL bIsDone = FALSE;
		while (!bIsDone && AreScriptPackagesOutOfDate())
		{
			// figure out if we should compile scripts or not
			UBOOL bShouldCompileScripts = GIsUnattended;
			if( ( GIsUnattended == FALSE ) && ( GUseSeekFreeLoading == FALSE ) )
			{
				INT Result = appMsgf(AMT_YesNoCancel,TEXT("Scripts are outdated. Would you like to rebuild now?"));

				// check for Cancel
				if (Result == 2)
				{
					exit(1);
				}
				else
				{
					// 0 is Yes, 1 is No (unlike AMT_YesNo, where 1 is Yes)
					bShouldCompileScripts = Result == 0;
				}
			}

			if (bShouldCompileScripts)
			{
#ifdef _MSC_VER
				// get executable name
				TCHAR ExeName[MAX_PATH];
				GetModuleFileName(NULL, ExeName, ARRAY_COUNT(ExeName));

				// create the new process, with params as follows:
				//  - if we are running unattended, pass on the unattended flag
				//  - if not unattended, then tell the subprocess to pause when there is an error compiling
				//  - if we are running silently, pass on the flag
				void* ProcHandle = appCreateProc(ExeName, *FString::Printf(TEXT("make %s %s"), 
					GIsUnattended ? TEXT("-unattended") : TEXT("-nopauseonsuccess"), 
					GIsSilent ? TEXT("-silent") : TEXT("")));
				
				INT ReturnCode;
				// wait for it to finish and get return code
				while (!appGetProcReturnCode(ProcHandle, &ReturnCode))
				{
					appSleep(0);
				}

				// if we are running unattended, we can't run forever, so only allow one pass of compiling script code
				if (GIsUnattended)
				{
					bIsDone = TRUE;
				}
#else
				// if we can't spawn childprocess, just make within this process
				Token = TEXT("MAKE");
				bHasEditorToken = false;
				bIsDone = TRUE;
#endif
			}
			else
			{
				bIsDone = TRUE;
			}
		}

		// reload the package cache, as the child process may have created script packages!
		GPackageFileCache->CachePaths();
	}
#else // SPAWN_CHILD_PROCESS_TO_COMPILE

	// If the scripts need rebuilding, ask the user if they'd like to rebuild them
	//@script patcher
	if(Token != TEXT("MAKE") && Token != TEXT("PATCHSCRIPT") && AreScriptPackagesOutOfDate())
	{
		// If we are unattended, don't popup the dialog, just continue and do nothing
		// Default response in unattended mode for appMsgf is cancel - which exits immediately. It should default to 'No' in this case
		if( ( GIsUnattended == FALSE ) && ( GUseSeekFreeLoading == FALSE ) )
		{
			switch ( appMsgf(AMT_YesNoCancel, TEXT("Scripts are outdated. Would you like to rebuild now?")) )
			{
				case 0:		// Yes - compile
					Token = TEXT("MAKE");
					bHasEditorToken = false;
					break;

				case 1:		// No - do nothing
					break;

				case 2:		// Cancel - exit
					appRequestExit( TRUE );
			}
		}
	}

#endif
#endif	// !CONSOLE && !PLATFORM_UNIX

#if !CONSOLE
	// (on Unix too: only the "scripts are outdated" check above is Windows code)
	if( Token == TEXT("MAKE") )
	{
		// allow ConditionalLink() to call Link() for non-intrinsic classes during make
		GUglyHackFlags |= HACK_ClassLoadingDisabled;

		// Rebuilding script requires some hacks in the engine so we flag that.
		GIsUCCMake = TRUE;
	}
#endif	// CONSOLE

	// Deal with static linking.
	InitializeRegistrantsAndRegisterNames();

	UBOOL bLoadStartupPackagesForCommandlet = FALSE;
#if !CONSOLE
	// if we are running a commandlet, disable GUseSeekfreeLoading at this point, so
	// look for special tokens

	// the server can handle seekfree loading, so don't disable it
	if (Token == TEXT("SERVER") || Token == TEXT("SERVERCOMMANDLET"))
	{
		// do nothing
	}
	// make wants seekfree loading off
	else if (Token == TEXT("MAKE") || Token == TEXT("MAKECOMMANDLET") ||
			 Token == TEXT("RUN"))
	{
		GUseSeekFreeLoading = FALSE;
		bLoadStartupPackagesForCommandlet = TRUE;
	}
	// otherwise, look if first token is a native commandlet
	else if( Token.Len() && appStrnicmp(*Token, TEXT("-"), 1) != 0)
	{
		// look for the commandlet by name
		UClass* Class = FindObject<UClass>(ANY_PACKAGE, *Token, FALSE);
		
		// tack on "Commandlet" and try again if not found
		if (!Class)
		{
			Class = FindObject<UClass>(ANY_PACKAGE, *(Token + TEXT("Commandlet")), FALSE);
		}

		// if a commandlet was specified, disable seekfree loading
		if (Class && Class->IsChildOf(UCommandlet::StaticClass()))
		{
			GUseSeekFreeLoading = FALSE;
			bLoadStartupPackagesForCommandlet = TRUE;
		}
	}
#endif



	// create global debug communications object (for talking to UnrealConsole)
//#if CONSOLE
#if !FINAL_RELEASE && !SHIPPING_PC_GAME && WITH_UE3_NETWORKING && !PLATFORM_WEB
	// (it runs the commands of anyone who reaches its port: opened only on request, as the remote console in it)
	if( FDebugServer::IsRequested() )
	{
		GDebugChannel = new FDebugServer();
		GDebugChannel->Init(DefaultDebugChannelReceivePort, DefaultDebugChannelSendPort);
	}
#endif
//#endif

	// Create the streaming manager and add the default streamers.
	FStreamingManagerTexture* TextureStreamingManager = new FStreamingManagerTexture();
	TextureStreamingManager->AddTextureStreamingHandler( new FStreamingHandlerTextureStatic() );
	TextureStreamingManager->AddTextureStreamingHandler( new FStreamingHandlerTextureLevelForced() );
	GStreamingManager = new FStreamingManagerCollection();
	GStreamingManager->AddStreamingManager( TextureStreamingManager );
	
	GIOManager = new FIOManager();

	// Create the async IO manager.
#if XBOX
	FAsyncIOSystemXenon*	AsyncIOSystem = new FAsyncIOSystemXenon();
#elif PS3
	FAsyncIOSystemPS3*		AsyncIOSystem = new FAsyncIOSystemPS3();
#elif _MSC_VER
	FAsyncIOSystemWindows*	AsyncIOSystem = new FAsyncIOSystemWindows();
#elif PLATFORM_UNIX
	FAsyncIOSystemUnix*		AsyncIOSystem = new FAsyncIOSystemUnix();
#else
	#error implement async io manager for platform
#endif
	// This will auto- register itself with GIOMananger and be cleaned up when the manager is destroyed.
	// A page that serves the engine's thread alone, keeps no files or fetches none in the background (-nobackgroundfiles):
	// the IO system gets no thread and fulfills each request as it is made.
	UBOOL bPageReadsOnOneThread = FALSE;
#if UT3_WEB_PAGE
	bPageReadsOnOneThread = GIsWebPage && (GBackgroundFileHook == NULL || ue_fsreader_threads() < 1);
	debugf( NAME_Init, TEXT("Async IO: %s"), bPageReadsOnOneThread ? TEXT("on the thread that asks") : TEXT("a thread of its own, which the page serves on channels of its own") );
#endif
	if( bPageReadsOnOneThread )
	{
		GAsyncIOInline = TRUE;
		AsyncIOSystem->Init();
		AsyncIOThread = NULL;
	}
	else
	{
	AsyncIOThread = GThreadFactory->CreateThread( AsyncIOSystem, TEXT("AsyncIOSystem"), 0, 0, 0, TPri_BelowNormal );
	check(AsyncIOThread);
	}
#if XBOX
	// See UnXenon.h
	AsyncIOThread->SetProcessorAffinity(ASYNCIO_HWTHREAD);
#endif

	// Init physics engine before loading anything, in case we want to do things like cook during post-load.
	InitGameRBPhys();

#if WITH_FACEFX
	// Make sure FaceFX is initialized.
	UnInitFaceFX();
#endif // WITH_FACEFX

	// create the game specific DLC manager here
#if GAMENAME == UTGAME
	GDownloadableContent = new FUTDownloadableContent;
	GGamePatchHelper = new FUTPatchHelper;
#else
	GDownloadableContent = new FDownloadableContent;
	GGamePatchHelper = new FGamePatchHelper;
#endif

	// create the platform specific DLC helper here
#if PS3
	GPlatformDownloadableContent = new FPS3DownloadableContent;
#else
	GPlatformDownloadableContent = new FPCPlatformDownloadableContent;
#endif

	// Delete temporary files in cache.
	appCleanFileCache();

#if !CONSOLE
#if !UT3_WITH_UNREALED
	if( bHasEditorToken )
	{
		appErrorf(TEXT("This build has no editor."));
	}
#else
	if( bHasEditorToken )
	{	
#if DEMOVERSION
		appErrorf(TEXT("Editor not supported in demo version."));
#endif

#if _WINDOWS
		// release our .com launcher -- this is to mimic previous behavior of detaching the console we launched from
		InheritedLogConsole.DisconnectInherited();

		// here we start COM (used by some console support DLLs)
		CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

		// make sure we aren't running on Remote Desktop
		if (bRunningRemoteDesktop)
		{
			appMsgf(AMT_OK, *Localize(TEXT("Errors"), TEXT("Error_RemoteDesktop"), TEXT("Launch")));
			appRequestExit(FALSE);
			return 1;
		}
#endif

		// We're the editor.
		GIsClient	= 1;
		GIsServer	= 1;
		GIsEditor	= 1;
		GIsUCC		= 0;
#if _WINDOWS
		GGameIcon	= GEditorIcon;
#endif

		// UnrealEd requires a special callback handler and feedback context.
		GCallbackEvent	= &UnrealEdEventCallback;
		GCallbackQuery	= &UnrealEdQueryCallback;
		GWarn		= &UnrealEdWarn;

		// Remove "EDITOR" from command line.
		appStrcpy( GCmdLine, ParsedCmdLine );

		// Set UnrealEd as the current package (used for e.g. log and localization files).
		appStrcpy( GPackage, TEXT("UnrealEd") );
 	}
	else
#endif // _WINDOWS
	{
		// See whether the first token on the command line is a commandlet.

		//@hack: We need to set these before calling StaticLoadClass so all required data gets loaded for the commandlets.
		GIsClient	= 1;
		GIsServer	= 1;
		GIsEditor	= 1;
		GIsUCC		= 1;
		UBOOL bIsSeekFreeDedicatedServer = FALSE;

		UClass* Class = NULL;

#if SHIPPING_PC_GAME
		const UBOOL bIsRunningAsUser = TRUE;
#else
		const UBOOL bIsRunningAsUser = ParseParam(appCmdLine(), TEXT("user"));
#endif
		if ( bIsRunningAsUser )
		{
			const UBOOL bIsCooking = (appStristr(appCmdLine(), TEXT("CookPackages")) != NULL);
			const UBOOL bIsMaking = GIsUCCMake;
			if ( bIsCooking || bIsMaking || bLoadStartupPackagesForCommandlet )
			{
				// disable this flag to make package loading work as expected internally
				GIsUCC = FALSE;

				// load up the seekfree startup packages
				LoadStartupPackages();

				// restore the flag
				GIsUCC = TRUE;
			}
		}

		// We need to disregard the empty token as we try finding Token + "Commandlet" which would result in finding the
		// UCommandlet class if Token is empty.
		if( Token.Len() && appStrnicmp(*Token,TEXT("-"),1) != 0 )
		{
			DWORD CommandletLoadFlags = LOAD_NoWarn|LOAD_Quiet;
			UBOOL bNoFail = FALSE;
			UBOOL bIsUsingRunOption = Token == TEXT("RUN");

			if ( bIsUsingRunOption )
			{
				Token = ParseToken( ParsedCmdLine, 0);
				if ( Token.Len() == 0 )
				{
					warnf(TEXT("You must specify a commandlet to run, e.g. game.exe run test.samplecommandlet"));
					appRequestExit(FALSE);
					return 1;
				}
				bNoFail = TRUE;
				if ( Token == TEXT("MAKE") || Token == TEXT("MAKECOMMANDLET") )
				{
					// We can't bind to .u files if we want to build them via the make commandlet, hence the LOAD_DisallowFiles.
					CommandletLoadFlags |= LOAD_DisallowFiles;

					// allow the make commandlet to be invoked without requiring the package name
					Token = TEXT("Editor.MakeCommandlet");
				}

				if ( Token == TEXT("SERVER") || Token == TEXT("SERVERCOMMANDLET") )
				{
					// allow the server commandlet to be invoked without requiring the package name
					Token = TEXT("Engine.ServerCommandlet");
					bIsSeekFreeDedicatedServer = GUseSeekFreeLoading;
				}

				Class = LoadClass<UCommandlet>(NULL, *Token, NULL, CommandletLoadFlags, NULL );
				if ( Class == NULL && Token.InStr(TEXT("Commandlet")) == INDEX_NONE )
				{
					Class = LoadClass<UCommandlet>(NULL, *(Token+TEXT("Commandlet")), NULL, CommandletLoadFlags, NULL );
				}
			}
			else
			{
				// allow these commandlets to be invoked without requring the package name
				if ( Token == TEXT("MAKE") || Token == TEXT("MAKECOMMANDLET") )
				{
					// We can't bind to .u files if we want to build them via the make commandlet, hence the LOAD_DisallowFiles.
					CommandletLoadFlags |= LOAD_DisallowFiles;

					// allow the make commandlet to be invoked without requiring the package name
					Token = TEXT("Editor.MakeCommandlet");
				}

				else if ( Token == TEXT("SERVER") || Token == TEXT("SERVERCOMMANDLET") )
				{
					// allow the server commandlet to be invoked without requiring the package name
					Token = TEXT("Engine.ServerCommandlet");
					bIsSeekFreeDedicatedServer = GUseSeekFreeLoading;
				}
			}

			if (bIsSeekFreeDedicatedServer)
			{
				// when starting up a seekfree dedicated server, we act like we're the game starting up with the seekfree
				GIsEditor = FALSE;
				GIsUCC = FALSE;
				GIsGame = TRUE;

				// load up the seekfree startup packages
				LoadStartupPackages();
			}

			// See whether we're trying to run a commandlet. @warning: only works for native commandlets
			 
			//  Try various common name mangling approaches to find the commandlet class...
			if( !Class )
			{
				Class = FindObject<UClass>(ANY_PACKAGE,*Token,FALSE);
			}
			if( !Class )
			{
				Class = FindObject<UClass>(ANY_PACKAGE,*(Token+TEXT("Commandlet")),FALSE);
			}

			// Only handle '.' if we're using RUN commandlet option so we can specify maps including the extension.
			if( bIsUsingRunOption )
			{
				if( !Class && Token.InStr(TEXT(".")) != -1)
				{
					Class = LoadObject<UClass>(NULL,*Token,NULL,LOAD_NoWarn,NULL);
				}
				if( !Class && Token.InStr(TEXT(".")) != -1 )
				{
					Class = LoadObject<UClass>(NULL,*(Token+TEXT("Commandlet")),NULL,LOAD_NoWarn,NULL);
				}
			}

			// ... and if successful actually load it.
 			if( Class )
			{
				if ( Class->HasAnyClassFlags(CLASS_Intrinsic) )
				{
					// if this commandlet is native-only, we'll need to manually load its parent classes to ensure that it has
					// correct values in its PropertyLink array after it has been linked
					TArray<UClass*> ClassHierarchy;
					for ( UClass* ClassToLoad = Class->GetSuperClass(); ClassToLoad != NULL; ClassToLoad = ClassToLoad->GetSuperClass() )
					{
						ClassHierarchy.AddItem(ClassToLoad);
					}
					for ( INT i = ClassHierarchy.Num() - 1; i >= 0; i-- )
					{
						UClass* LoadedClass = UObject::StaticLoadClass( UObject::StaticClass(), NULL, *(ClassHierarchy(i)->GetPathName()), NULL, CommandletLoadFlags, NULL );
						check(LoadedClass);
					}
				}
				Class = UObject::StaticLoadClass( UCommandlet::StaticClass(), NULL, *Class->GetPathName(), NULL, CommandletLoadFlags, NULL );
			}
			
			if ( Class == NULL && bNoFail == TRUE )
			{
				appMsgf(AMT_OK, TEXT("Failed to find a commandlet named '%s'"), *Token);
				appRequestExit(FALSE);
				return 1;
			}
		}

		if( Class != NULL )
		{
#if DEMOVERSION
			if( !Class->IsChildOf(UServerCommandlet::StaticClass()) )
			{
				appErrorf(TEXT("Only supporting SERVER commandlet in demo version."));
			}
#endif
			//@todo - make this block a separate function

			// The first token was a commandlet so execute it.
	
			// Remove commandlet name from command line.
			appStrcpy( GCmdLine, ParsedCmdLine );

			// Set UCC as the current package (used for e.g. log and localization files).
			appStrcpy( GPackage, TEXT("UCC") );

			// Bring up console unless we're a silent build.
			if( GLogConsole && !GIsSilent )
			{
				GLogConsole->Show( TRUE );
			}

			// log out the engine meta data when running a commandlet
			debugf( NAME_Init, TEXT("Version: %i"), GEngineVersion );
			debugf( NAME_Init, TEXT("Epic Internal: %i"), GIsEpicInternal );
			debugf( NAME_Init, TEXT("Compiled: %s %s"), ANSI_TO_TCHAR(__DATE__), ANSI_TO_TCHAR(__TIME__) );
			debugf( NAME_Init, TEXT("Command line: %s"), appCmdLine() );
			debugf( NAME_Init, TEXT("Base directory: %s"), appBaseDir() );
			debugf( NAME_Init, TEXT("Character set: %s"), sizeof(TCHAR)==1 ? TEXT("ANSI") : TEXT("Unicode") );
			debugf( TEXT("Executing %s"), *Class->GetFullName() );

			// Allow commandlets to individually override those settings.
			UCommandlet* Default = CastChecked<UCommandlet>(Class->GetDefaultObject(TRUE));
			Class->ConditionalLink();

			if ( GIsRequestingExit )
			{
				// commandlet set GIsRequestingExit in StaticInitialize
				return 1;
			}

			GIsClient	= Default->IsClient;
			GIsServer	= Default->IsServer;
			GIsEditor	= Default->IsEditor;
			GIsGame		= !GIsEditor;
			GIsUCC		= TRUE;

			// Reset aux log if we don't want to log to the console window.
			if( !Default->LogToConsole )
			{
				GLog->RemoveOutputDevice( GLogConsole );
			}

#if _WINDOWS
			if( ParseParam(appCmdLine(),TEXT("AUTODEBUG")) )
			{
				debugf(TEXT("Attaching UnrealScript Debugger and breaking at first bytecode."));
				UDebuggerCore* Debugger = new UDebuggerCore();
				GDebugger 			= Debugger;

				// we want the UDebugger to break on the first bytecode it processes
				Debugger->SetBreakASAP(TRUE);

				// we need to allow the debugger to process debug opcodes prior to the first tick, so enable the debugger.
				Debugger->EnableDebuggerProcessing(TRUE);
			}
			else if ( ParseParam(appCmdLine(),TEXT("VADEBUG")) )
			{
				debugf(TEXT("Attaching UnrealScript Debugger"));

				// otherwise, if we are running the script debugger from within VS.NET, we need to create the UDebugger
				// so that we can receive log messages from the game and user input events (e.g. set breakpoint) from VS.NET
				UDebuggerCore* Debugger = new UDebuggerCore();
				GDebugger 			= Debugger;

				// we'll also attach the debugger so that it will break at any breakpoints which were set
				Debugger->AttachScriptDebugger(TRUE);

				// no ticking when running a commandlet and there is no script callstack at this point, so it's safe to enable the debugger.
				Debugger->EnableDebuggerProcessing(TRUE);
			}
#endif

			// Commandlets can't use disregard for GC optimizations as FEngineLoop::Init is not being called which does all 
			// the required fixup of creating defaults and marking dependencies as part of the root set.
			UObject::GObjFirstGCIndex = 0;

			GIsInitialLoad		= FALSE;

			//@hack: we don't want GIsRequestingExit=TRUE here for the server commandlet because it will break networking
			// as that code checks for this and doesn't add net packages to the package map when it is true
			// (probably should be checking something different, or maybe not checking it at all, or commandlets should be setting this flag themselves...
			// but this is the safer fix for now
			if (!Class->IsChildOf(UServerCommandlet::StaticClass()))
			{
				GIsRequestingExit	= TRUE;	// so CTRL-C will exit immediately
			}

			// allow the commandlet the opportunity to create a custom engine
			Class->GetDefaultObject<UCommandlet>()->CreateCustomEngine();
			if ( GEngine == NULL )
			{
#if !UT3_WITH_EDITOR_COMMANDLETS
				// a build without the Editor package has no editor engine to give a commandlet
#else
				if ( GIsEditor )
				{
					UClass* EditorEngineClass	= LoadEditorEngineClass( LOAD_None );

					// must do this here so that the engine object that we create on the next line receives the correct property values
					EditorEngineClass->GetDefaultObject(TRUE);
					EditorEngineClass->ConditionalLink();
					GEngine = GEditor			= ConstructObject<UEditorEngine>( EditorEngineClass );
					debugf(TEXT("Initializing Editor Engine..."));
					GEditor->InitEditor();
					debugf(TEXT("Initializing Editor Engine Completed"));
				}
				else
#endif
				{
					// pretend we're the game (with no client) again while loading/initializing the engine from seekfree 
					if (bIsSeekFreeDedicatedServer)
					{
						GIsEditor = FALSE;
						GIsGame = TRUE;
						GIsUCC = FALSE;
					}
					UClass* EngineClass = UObject::StaticLoadClass( UEngine::StaticClass(), NULL, TEXT("engine-ini:Engine.Engine.GameEngine"), NULL, LOAD_None, NULL );
					// must do this here so that the engine object that we create on the next line receives the correct property values
					EngineClass->GetDefaultObject(TRUE);
					EngineClass->ConditionalLink();
					GEngine = ConstructObject<UEngine>( EngineClass );
					debugf(TEXT("Initializing Game Engine..."));
					GEngine->Init();
					debugf(TEXT("Initializing Game Engine Completed"));

					// reset the flags if needed
					if (bIsSeekFreeDedicatedServer)
					{
						GIsEditor	= Default->IsEditor;
						GIsGame		= !GIsEditor;
						GIsUCC		= FALSE;
					}
				}
			}
	

#if !CONSOLE
			// Load in the console support dlls so commandlets can convert data
			GConsoleSupportContainer->LoadAllConsoleSupportModules();
#endif //!_CONSOLE

			UCommandlet* Commandlet = ConstructObject<UCommandlet>( Class );
			check(Commandlet);

			// Execute the commandlet.
			DOUBLE CommandletExecutionStartTime = appSeconds();

			Commandlet->InitExecution();
			Commandlet->ParseParms( appCmdLine() );
			// -checkclasssizes: the native class size check before a commandlet (a server, a test) runs; the game
			// makes it at every start. For a platform that has no window to start the game in.
			if( ParseParam(appCmdLine(),TEXT("CHECKCLASSSIZES")) )
			{
				// The editor's script packages too: a commandlet loads them only when it uses them. Not before make,
				// which may have to delete and write them again.
				TArray<FString> EditorPackageNames;
				if( !GIsUCCMake )
				{
#if UT3_WITH_EDITOR_COMMANDLETS
					EditorPackageNames.AddItem(TEXT("Editor"));
#endif
#if UT3_WITH_UNREALED
					EditorPackageNames.AddItem(TEXT("UnrealEd"));
#endif
				}
				for( INT PackageIndex=0; PackageIndex<EditorPackageNames.Num(); PackageIndex++ )
				{
					FString PackageFileName;
					if( GPackageFileCache->FindPackageFile( *EditorPackageNames(PackageIndex), NULL, PackageFileName ) )
					{
						UObject::LoadPackage( NULL, *EditorPackageNames(PackageIndex), LOAD_None );
					}
				}
				extern void CheckNativeClassSizes();
				CheckNativeClassSizes();
			}
			INT ErrorLevel = Commandlet->Main( appCmdLine() );

			// Log warning/ error summary.
			if( Commandlet->ShowErrorCount )
			{
				if( GWarn->Errors.Num() || GWarn->Warnings.Num() )
				{
					SET_WARN_COLOR(COLOR_WHITE);
					warnf(TEXT(""));
					warnf(TEXT("Warning/Error Summary"));
					warnf(TEXT("---------------------"));

					SET_WARN_COLOR(COLOR_RED);
					for(INT I = 0; I < Min(50, GWarn->Errors.Num()); I++)
					{
						warnf(TEXT("%s"), (TCHAR*)GWarn->Errors(I).GetCharArray().GetData());
					}
					if (GWarn->Errors.Num() > 50)
					{
						SET_WARN_COLOR(COLOR_WHITE);
						warnf(TEXT("NOTE: Only first 50 warnings displayed."));
					}

					SET_WARN_COLOR(COLOR_YELLOW);
					for(INT I = 0; I < Min(50, GWarn->Warnings.Num()); I++)
					{
						warnf(TEXT("%s"), (TCHAR*)GWarn->Warnings(I).GetCharArray().GetData());
					}
					if (GWarn->Warnings.Num() > 50)
					{
						SET_WARN_COLOR(COLOR_WHITE);
						warnf(TEXT("NOTE: Only first 50 warnings displayed."));
					}
				}

				warnf(TEXT(""));

				if( ErrorLevel != 0 )
				{
					SET_WARN_COLOR(COLOR_RED);
					warnf( TEXT("Commandlet->Main return this error code: %d"), ErrorLevel );
					warnf( TEXT("With %d error(s), %d warning(s)"), GWarn->Errors.Num(), GWarn->Warnings.Num() );
				}
				else if( ( GWarn->Errors.Num() == 0 ) )
				{
					SET_WARN_COLOR(GWarn->Warnings.Num() ? COLOR_YELLOW : COLOR_GREEN);
					warnf( TEXT("Success - %d error(s), %d warning(s)"), GWarn->Errors.Num(), GWarn->Warnings.Num() );
				}
				else
				{
					SET_WARN_COLOR(COLOR_RED);
					warnf( TEXT("Failure - %d error(s), %d warning(s)"), GWarn->Errors.Num(), GWarn->Warnings.Num() );
					ErrorLevel = 1;
				}
				CLEAR_WARN_COLOR();
			}
			else
			{
				warnf( TEXT("Finished.") );
			}
		
			DOUBLE CommandletExecutionEndTime = appSeconds();
			warnf( TEXT("\nExecution of commandlet took:  %.2f seconds"), CommandletExecutionEndTime - CommandletExecutionStartTime );

			// We're ready to exit!
			return ErrorLevel;
		}
		else
#else
	{
#endif
		{
#if _WINDOWS
			// make sure we aren't running on Remote Desktop
			if (bRunningRemoteDesktop)
			{
				appMsgf(AMT_OK, *LocalizeError(TEXT("Error_RemoteDesktop"), TEXT("Launch")));
				appRequestExit(FALSE);
				return 1;
			}
#endif

			// We're a regular client.
			GIsClient		= 1;
			GIsServer		= 0;
#if !CONSOLE
			GIsEditor		= 0;
			GIsUCC			= 0;
#endif

// handle launching dedicated server on console
#if CONSOLE
			// copy command line
			TCHAR* CommandLine	= new TCHAR[ appStrlen(appCmdLine())+1 ];
			appStrcpy( CommandLine, appStrlen(appCmdLine())+1, appCmdLine() );	
			// parse first token
			const TCHAR* ParsedCmdLine	= CommandLine;
			FString Token = ParseToken( ParsedCmdLine, 0);
			Token = Token.Trim();
			// dedicated server command line option
			if( Token == TEXT("SERVER") )
			{
				GIsClient = 0;
				GIsServer = 1;

				// Pretend RHI hasn't been initialized to mimick PC behavior.
				GIsRHIInitialized = FALSE;

				// Remove commandlet name from command line
				appStrcpy( GCmdLine, ParsedCmdLine );
#if XBOX
				// show server splash screen
				appXenonShowSplash(TEXT("Xbox360\\SplashServer.bmp"));
#endif
			}		
#endif

#if !FINAL_RELEASE
	#if WITH_UE3_NETWORKING
			// regular clients can listen for propagation requests: it runs the commands of anyone who reaches the port
			if( FDebugServer::IsRequested() )
			{
				FObjectPropagator::SetPropagator(&ListenPropagator);
			}
	#endif	//#if WITH_UE3_NETWORKING
#endif
		}
	}

	// at this point, GIsGame is always not GIsEditor, because the only other way to set GIsGame is to be in a PIE world
	GIsGame = !GIsEditor;

#if EPICINTERNAL_CHECK_FOR_WARFARE_MILESTONE_BUILD
	CheckForWarfareMiletoneBuild(); // this will set GIsRequestingExit
#endif

#if !PS3
	// Exit if wanted.
	if( GIsRequestingExit )
	{
		if ( GEngine != NULL )
		{
			GEngine->PreExit();
		}
		appPreExit();
		// appExit is called outside guarded block.
		return 1;
	}
#endif

	// Movie recording.
	GIsDumpingMovie	= ParseParam(appCmdLine(),TEXT("DUMPMOVIE"));

	GIsDumpingTileShotMovie = Parse( appCmdLine(), TEXT("DUMPMOVIE_TILEDSHOT="), GScreenshotResolutionMultiplier );
	GIsTiledScreenshot = GIsDumpingTileShotMovie;

	// Benchmarking.
	GIsBenchmarking	= ParseParam(appCmdLine(),TEXT("BENCHMARK"));

	// create the global full screen movie player. 
	// This needs to happen before the rendering thread starts since it adds a rendering thread tickable object
	appInitFullScreenMoviePlayer();
	
#if _WINDOWS
	if(!GIsBenchmarking)
	{
		// release our .com launcher -- this is to mimic previous behavior of detaching the console we launched from
		InheritedLogConsole.DisconnectInherited();
	}

#endif

	// Don't update ini files if benchmarking or -noini
	if( GIsBenchmarking || ParseParam(appCmdLine(),TEXT("NOINI")))
	{
		GConfig->Detach( GEngineIni );
		GConfig->Detach( GInputIni );
		GConfig->Detach( GGameIni );
		GConfig->Detach( GEditorIni );
	}

	// do any post appInit processing, before the renderthread is started.
	appPlatformPostInit();

	// -onethread will disable renderer thread
	// (in a page the thread that owns the canvas draws: no rendering thread)
	if (GIsClient && !GIsWebPage && !ParseParam(appCmdLine(),TEXT("ONETHREAD")))
	{
		// Create the rendering thread.  Note that commandlets don't make it to this point.
		if(GNumHardwareThreads > 1)
		{
			GUseThreadedRendering = TRUE;
			StartRenderingThread();
		}
	}

	return 0;
}

INT FEngineLoop::Init()
{	
#if PS3
	if (GFullScreenMovie)
	{
		// play a looping movie from RAM while booting up
		GFullScreenMovie->GameThreadInitiateStartupSequence();
	}
#endif

#if !CONSOLE
	// verify that all shader source files are intact
	VerifyShaderSourceFiles();
#endif

	// Load all startup packages, always including all native script packages. This is a superset of 
	// LoadAllNativeScriptPackages, which is done by the cooker, etc.
	LoadStartupPackages();

	if( !GUseSeekFreeLoading )
	{
		// Load the shader cache for the current shader platform if it hasn't already been loaded.
		GetLocalShaderCache( GRHIShaderPlatform );
	}

	// Iterate over all class objects and force the default objects to be created. Additionally also
	// assembles the token reference stream at this point. This is required for class objects that are
	// not taken into account for garbage collection but have instances that are.
	for( TObjectIterator<UClass> It; It; ++It )
	{
		UClass*	Class = *It;
		// Force the default object to be created.
		Class->GetDefaultObject( TRUE );
		// Assemble reference token stream for garbage collection/ RTGC.
		Class->AssembleReferenceTokenStream();
	}

	// Iterate over all objects and mark them to be part of root set.
	INT NumAlwaysLoadedObjects = 0;
	for( FObjectIterator It; It; ++It )
	{
		UObject*		Object		= *It;
		ULinkerLoad*	LinkerLoad	= Cast<ULinkerLoad>(Object);
		// Exclude linkers from root set if we're using seekfree loading.
		if( !GUseSeekFreeLoading || (LinkerLoad == NULL || LinkerLoad->HasAnyFlags(RF_ClassDefaultObject)) )
		{
			Object->AddToRoot();
			NumAlwaysLoadedObjects++;
		}
	}
	debugf(TEXT("%i objects as part of root set at end of initial load."), NumAlwaysLoadedObjects);
	debugf(TEXT("%i out of %i bytes used by permanent object pool."), UObject::GPermanentObjectPoolTail - UObject::GPermanentObjectPool, UObject::GPermanentObjectPoolSize );

	GIsInitialLoad = FALSE;

	// Figure out which UEngine variant to use.
	UClass* EngineClass = NULL;
	if( !GIsEditor )
	{
		// We're the game.
		EngineClass = UObject::StaticLoadClass( UGameEngine::StaticClass(), NULL, TEXT("engine-ini:Engine.Engine.GameEngine"), NULL, LOAD_None, NULL );
		GEngine = ConstructObject<UEngine>( EngineClass );
	}
	else
	{
#if !CONSOLE && UT3_WITH_UNREALED
		// We're UnrealEd.
		EngineClass = UObject::StaticLoadClass( UUnrealEdEngine::StaticClass(), NULL, TEXT("engine-ini:Engine.Engine.UnrealEdEngine"), NULL, LOAD_None, NULL );
		GEngine = GEditor = GUnrealEd = ConstructObject<UUnrealEdEngine>( EngineClass );

		// we don't want any of the Live Update/Play On * functionality in a shipping pc editor
#if !SHIPPING_PC_GAME
		// load any Console support modules that exist
		GConsoleSupportContainer->LoadAllConsoleSupportModules();

		debugf(TEXT("Supported Consoles:"));
		for (FConsoleSupportIterator It; It; ++It)
		{
			debugf(TEXT("  %s"), It->GetConsoleName());
		}
#endif

#else
		check(0);
#endif
	}

	// If the -nosound or -benchmark parameters are used, disable sound.
	if(ParseParam(appCmdLine(),TEXT("nosound")) || GIsBenchmarking)
	{
		GEngine->bUseSound = FALSE;
	}

	check( GEngine );
	debugf(TEXT("Initializing Engine..."));
	GEngine->Init();
	debugf(TEXT("Initializing Engine Completed"));

	// A renderer chosen by a switch has started: it is the next run's renderer too.
	if( GIsGame && GIsClient )
	{
		extern void ufrontPersistRenderChoice();
		ufrontPersistRenderChoice();
	}

	// Verify native class sizes and member offsets.
	CheckNativeClassSizes();

	// Init variables used for benchmarking and ticking.
	GCurrentTime				= appSeconds();
	MaxFrameCounter				= 0;
	MaxTickTime					= 0;
	TotalTickTime				= 0;
	LastFrameCycles				= appCycles();

	FLOAT FloatMaxTickTime		= 0;
	Parse(appCmdLine(),TEXT("SECONDS="),FloatMaxTickTime);
	MaxTickTime					= FloatMaxTickTime;
	MaxFrameCounter				= appTrunc( MaxTickTime * 30 );

	// Optionally Exec an exec file
	FString Temp;
	if( Parse(appCmdLine(), TEXT("EXEC="), Temp) )
	{
		Temp = FString(TEXT("exec ")) + Temp;
		UGameEngine* Engine = Cast<UGameEngine>(GEngine);
		if ( Engine != NULL && Engine->GamePlayers.Num() && Engine->GamePlayers(0) )
		{
			Engine->GamePlayers(0)->Exec( *Temp, *GLog );
		}
	}

	GIsRunning		= TRUE;

	// let the propagator do it's thing now that we are done initializing
	GObjectPropagator->Unpause();

#if !CONSOLE || XBOX
	// play a looping movie from RAM while booting up
	GFullScreenMovie->GameThreadInitiateStartupSequence();
#endif

	// stop the initial startup movies now. 
	// movies won't actually stop until startup sequence has finished
	GFullScreenMovie->GameThreadStopMovie();

	warnf(TEXT(">>>>>>>>>>>>>> Initial startup: %.2fs <<<<<<<<<<<<<<<"), appSeconds() - GStartTime);

	// handle test movie
	if( appStrfind(GCmdLine, TEXT("movietest")) != NULL )
	{
		// make sure language is correct for localized center channel
		UObject::SetLanguage(*appGetLanguageExt());
		// get the optional moviename from the command line (-movietest=Test.sfd)
		FString TestMovieName;
		Parse(GCmdLine, TEXT("movietest="), TestMovieName);
		// use default if not specified
		if( TestMovieName.Len() > 0 )
		{
			// play movie and wait for it to be done
			GFullScreenMovie->GameThreadPlayMovie(MM_PlayOnceFromStream, *TestMovieName);
			GFullScreenMovie->GameThreadWaitForMovie();			
		}
	}

	return 0;
}

void FEngineLoop::Exit()
{
	GIsRunning	= 0;
	GLogConsole	= NULL;

#if TRACK_FILEIO_STATS
	if( ParseParam( appCmdLine(), TEXT("DUMPFILEIOSTATS") ) )
	{
		GetFileIOStats()->DumpStats();
	}
#endif

#if !CONSOLE
	// Save the local shader cache if it has changed. This avoids loss of shader compilation work due to crashing.
    // GEMINI_TODO: Revisit whether this is worth thet slowdown in material editing once the engine has stabilized.
	SaveLocalShaderCaches();
#endif

	// Output benchmarking data.
	if( GIsBenchmarking )
	{
		FLOAT	MinFrameTime = 1000.f,
				MaxFrameTime = 0.f,
				AvgFrameTime = 0;

		// Determine min/ max framerate (discarding first 10 frames).
		for( INT i=10; i<FrameTimes.Num(); i++ )
		{		
			MinFrameTime = Min( MinFrameTime, FrameTimes(i) );
			MaxFrameTime = Max( MaxFrameTime, FrameTimes(i) );
			AvgFrameTime += FrameTimes(i);
		}
		AvgFrameTime /= FrameTimes.Num() - 10;

		// Output results to Benchmark/benchmark.log
		FString OutputString = TEXT("");
		appLoadFileToString( OutputString, *(appGameDir() + TEXT("Logs\\benchmark.log")) );
		OutputString += FString::Printf(TEXT("min= %6.2f   avg= %6.2f   max= %6.2f%s"), 1000.f / MaxFrameTime, 1000.f / AvgFrameTime, 1000.f / MinFrameTime, LINE_TERMINATOR );
		appSaveStringToFile( OutputString, *(appGameDir() + TEXT("Logs\\benchmark.log")) );

		FrameTimes.Empty();
	}

#if PS3
	debugf(TEXT("================================================"));
	debugf(TEXT("PS3 is known to crash on shutdown. This is OK."));
	debugf(TEXT("================================================"));
#endif


	// Make sure we're not in the middle of loading something.
	UObject::FlushAsyncLoading();
	// Block till all outstanding resource streaming requests are fulfilled.
	GStreamingManager->BlockTillAllRequestsFinished();
	
	if ( GEngine != NULL )
	{
		GEngine->PreExit();
	}
	appPreExit();
	DestroyGameRBPhys();

#if WITH_FACEFX
	// Make sure FaceFX is shutdown.
	UnShutdownFaceFX();
#endif // WITH_FACEFX

	// Stop the rendering thread.
	StopRenderingThread();

	delete GStreamingManager;
	GStreamingManager	= NULL;

	delete GIOManager;
	GIOManager			= NULL;

	// shutdown debug communications
#if WITH_UE3_NETWORKING && !SHIPPING_PC_GAME
	delete GDebugChannel;
	GDebugChannel = NULL;
#endif	//#if WITH_UE3_NETWORKING

	if( AsyncIOThread )
	{
		GThreadFactory->Destroy( AsyncIOThread );
	}

#if STATS
	// Shutdown stats
	GStatManager.Destroy();
#endif
#if WITH_UE3_NETWORKING
	// Shutdown sockets layer
	appSocketExit();
#endif	//#if WITH_UE3_NETWORKING
}

void FEngineLoop::Tick()
{
	if (GHandleDirtyDiscError)
	{
		appSleepInfinite();
	}

	// Flush debug output which has been buffered by other threads.
	GLog->FlushThreadedLogs();

#if !CONSOLE
	// If the local shader cache has changed, save it.
	static UBOOL bIsFirstTick = TRUE;
	if ((!GIsEditor && !UObject::IsAsyncLoading()) || bIsFirstTick)
	{
		SaveLocalShaderCaches();
		ReportMaterialsCompiledAtLoad();
		bIsFirstTick = FALSE;
	}
#endif

	if( GDebugger )
	{
		GDebugger->NotifyBeginTick();
	}

	// Exit if frame limit is reached in benchmark mode.
	if( (GIsBenchmarking && MaxFrameCounter && (GFrameCounter > MaxFrameCounter))
	// or timelimt is reached if set.
	||	(MaxTickTime && (TotalTickTime > MaxTickTime)) )
	{
		GEngine->DumpFPSChart();
		appRequestExit(0);
	}

	// Set GCurrentTime, GDeltaTime and potentially wait to enforce max tick rate.
	appUpdateTimeAndHandleMaxTickRate();

	// handle some per-frame tasks on the rendering thread
	ENQUEUE_UNIQUE_RENDER_COMMAND(
		ResetDeferredUpdatesAndTickTickables,
	{
		FDeferredUpdateResource::ResetNeedsUpdate();

		// make sure that rendering thread tickables get a change to tick, even if the game thread
		// is keeping the rendering queue always full
		TickRenderingTickables();
	});

	// Update.
	GEngine->Tick( GDeltaTime );

	// Update RHI.
	RHITick( GDeltaTime );

	// Activate certain system settings on the renderthread
	GSystemSettings.ApplySystemSettingsToRenderThread();

	// Increment global frame counter. Once for each engine tick.
	GFrameCounter++;

	// Disregard first few ticks for total tick time as it includes loading and such.
	if( GFrameCounter > 5 )
	{
		TotalTickTime+=GDeltaTime;
	}

	// Find the objects which need to be cleaned up the next frame.
	FPendingCleanupObjects* PreviousPendingCleanupObjects = PendingCleanupObjects;
	PendingCleanupObjects = GetPendingCleanupObjects();

	// Keep track of this frame's location in the rendering command queue.
	PendingFrameFence.BeginFence();

	// Give the rendering thread time to catch up to the gamethread if it's more than one frame behind (if thread lag is enabled), otherwise sync.
	PendingFrameFence.Wait( GSystemSettings.bAllowOneFrameThreadLag ? 1 : 0 );

	// Delete the objects which were enqueued for deferred cleanup before the previous frame.
	delete PreviousPendingCleanupObjects;

#if !CONSOLE && !PLATFORM_UNIX
	// Handle all incoming messages if we're not using wxWindows in which case this is done by their
	// message loop.
	if( !GUsewxWindows )
	{
		appWinPumpMessages();
	}

	
	// check to see if the window in the foreground was made by this process (ie, does this app
	// have focus)
	DWORD ForegroundProcess;
	GetWindowThreadProcessId(GetForegroundWindow(), &ForegroundProcess);
	UBOOL HasFocus = ForegroundProcess == GetCurrentProcessId();

	// If editor thread doesn't have the focus, don't suck up too much CPU time.
	if( GIsEditor )
	{
		static UBOOL HadFocus=1;
		if( HadFocus && !HasFocus )
		{
			// Drop our priority to speed up whatever is in the foreground.
			SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL );
		}
		else if( HasFocus && !HadFocus )
		{
			// Boost our priority back to normal.
			SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_NORMAL );
		}
		if( !HasFocus )
		{
			// Sleep for a bit to not eat up all CPU time.
			appSleep(0.005f);
		}
		HadFocus = HasFocus;
	}

	// if its our window, allow sound, otherwise silence it
	GALGlobalVolumeMultiplier = HasFocus ? 1.0f : 0.0f;

#endif

	if( GIsBenchmarking )
	{
#if STATS
		FrameTimes.AddItem( GFPSCounter.GetFrameTime() * 1000.f );
#endif
	}

#if XBOX
	// Handle remote debugging commands.
	{
		FScopeLock ScopeLock(&RemoteDebugCriticalSection);
		if( RemoteDebugCommand[0] != '\0' )
		{
			new(GEngine->DeferredCommands) FString(ANSI_TO_TCHAR(RemoteDebugCommand));
		}
		RemoteDebugCommand[0] = '\0';
	}
#endif

#if WITH_UE3_NETWORKING && !SHIPPING_PC_GAME
	if ( GDebugChannel )
	{
		GDebugChannel->Tick();
	}
#endif	//#if WITH_UE3_NETWORKING

	// Execute deferred commands.
	for( INT DeferredCommandsIndex=0; DeferredCommandsIndex<GEngine->DeferredCommands.Num(); DeferredCommandsIndex++ )
	{
		// Use LocalPlayer if available...
		if( GEngine->GamePlayers.Num() && GEngine->GamePlayers(0) )
		{
			ULocalPlayer* Player = GEngine->GamePlayers(0);
			{
				Player->Exec( *GEngine->DeferredCommands(DeferredCommandsIndex), *GLog );
			}
		}
		// and fall back to UEngine otherwise.
		else
		{
			GEngine->Exec( *GEngine->DeferredCommands(DeferredCommandsIndex), *GLog );
		}
		
	}
	GEngine->DeferredCommands.Empty();
}


/*-----------------------------------------------------------------------------
	Static linking support.
-----------------------------------------------------------------------------*/

/**
 * Initializes all registrants and names for static linking support.
 */
void InitializeRegistrantsAndRegisterNames()
{
	// Static linking.
	for( INT k=0; k<ARRAY_COUNT(GNativeLookupFuncs); k++ )
	{
		GNativeLookupFuncs[k] = NULL;
	}
	INT Lookup = 0;
	// Auto-generated lookups and statics
	AutoInitializeRegistrantsCore( Lookup );
	AutoInitializeRegistrantsEngine( Lookup );
	AutoInitializeRegistrantsGameFramework( Lookup );
	AutoInitializeRegistrantsUnrealScriptTest( Lookup );
#if WITH_UE3_NETWORKING
	AutoInitializeRegistrantsIpDrv( Lookup );
#endif	//#if WITH_UE3_NETWORKING
	AutoInitializeRegistrantsNullAudio( Lookup );
#if defined(XBOX)
	AutoInitializeRegistrantsXeAudio( Lookup );
	AutoInitializeRegistrantsXeDrv( Lookup );
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemLive( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#elif PS3
	AutoInitializeRegistrantsPS3Drv( Lookup );
#else
	// every desktop build: the editor commandlets and OpenAL if built, then the platform's window and input driver
#if UT3_WITH_EDITOR_COMMANDLETS
	AutoInitializeRegistrantsEditor( Lookup );
#endif
#if UT3_WITH_UNREALED
	AutoInitializeRegistrantsUnrealEd( Lookup );
#endif
	AutoInitializeRegistrantsALAudio( Lookup );
#if _WINDOWS
	AutoInitializeRegistrantsWinDrv( Lookup );
#elif UT3_WITH_SDLDRV
	AutoInitializeRegistrantsSDLDrv( Lookup );
#endif
#if UT3_WITH_SDL2
	AutoInitializeRegistrantsSDL2Drv( Lookup );
#endif
#if UT3_WITH_WEBRTCDRV
	// the page's network driver (UNetDriver::GetDriverClass takes it where it is built)
	AutoInitializeRegistrantsWebRTCDrv( Lookup );
#endif
#endif

#if   GAMENAME == WARGAME
	AutoInitializeRegistrantsWarfareGame( Lookup );
#if _WINDOWS
	AutoInitializeRegistrantsWarfareEditor( Lookup );
#endif
#if WITH_PANORAMA
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemLive( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if !CONSOLE  // !!! FIXME: Need GameSpy on Mac
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemPC( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if PS3
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemPS3( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if defined(XBOX)
	#if WITH_UE3_NETWORKING
	#endif	//#if WITH_UE3_NETWORKING
#endif

#elif GAMENAME == GEARGAME
	AutoInitializeRegistrantsGearGame( Lookup );
#if _WINDOWS
	AutoInitializeRegistrantsGearEditor( Lookup );
#endif

#elif GAMENAME == UTGAME
	AutoInitializeRegistrantsUTGame( Lookup );
#if WITH_UE3_NETWORKING && !CONSOLE
	AutoInitializeRegistrantsUWeb( Lookup );
#endif
#if !CONSOLE
#if UT3_WITH_UNREALED
	AutoInitializeRegistrantsUTEditor( Lookup );
#endif
	AutoInitializeRegistrantsOnlineSubsystemGameSpy( Lookup );
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemGameSpy( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if WITH_GAMESPY
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemGameSpy( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#elif WITH_UE3_NETWORKING
	// the local online subsystem, for a build without the GameSpy SDK
	AutoInitializeRegistrantsOnlineSubsystemPC( Lookup );
#endif

#elif GAMENAME == EXAMPLEGAME
	AutoInitializeRegistrantsExampleGame( Lookup );
#if _WINDOWS && UT3_WITH_UNREALED
	AutoInitializeRegistrantsExampleEditor( Lookup );
#endif
#if !CONSOLE
	#if WITH_UE3_NETWORKING
		AutoInitializeRegistrantsOnlineSubsystemPC( Lookup );
	#endif	//#if WITH_UE3_NETWORKING
#endif

#else
	#error Hook up your game name here
#endif
	// It is safe to increase the array size of GNativeLookupFuncs if this assert gets triggered.
	check( Lookup < ARRAY_COUNT(GNativeLookupFuncs) );

//	AutoGenerateNames* declarations.
	AutoGenerateNamesCore();
	AutoGenerateNamesEngine();
	AutoGenerateNamesGameFramework();
	AutoGenerateNamesUnrealScriptTest();
#if !CONSOLE && UT3_WITH_EDITOR_COMMANDLETS
	AutoGenerateNamesEditor();
#endif
#if UT3_WITH_UNREALED
	AutoGenerateNamesUnrealEd();
#endif
#if WITH_UE3_NETWORKING
	AutoGenerateNamesIpDrv();
#endif	//#if WITH_UE3_NETWORKING
#if XBOX
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemLive();
	#endif	//#if WITH_UE3_NETWORKING
#endif

#if   GAMENAME == WARGAME
	AutoGenerateNamesWarfareGame();
#if _WINDOWS
	AutoGenerateNamesWarfareEditor();
#if WITH_UE3_NETWORKING
#endif
#if WITH_PANORAMA
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemLive();
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if !CONSOLE  // !!! FIXME: GameSpy on the Mac.
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemPC();
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if PS3
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemPS3();
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if XBOX
	#if WITH_UE3_NETWORKING
	#endif	//#if WITH_UE3_NETWORKING
#endif
#endif	//#if WITH_UE3_NETWORKING

#elif GAMENAME == GEARGAME
	AutoGenerateNamesGearGame();
#if _WINDOWS
	AutoGenerateNamesGearEditor();
#endif

#elif GAMENAME == UTGAME
	AutoGenerateNamesUTGame();
#if WITH_UE3_NETWORKING && !CONSOLE
	AutoGenerateNamesUWeb();
#endif
#if !CONSOLE
#if UT3_WITH_UNREALED
	AutoGenerateNamesUTEditor();
#endif
	AutoGenerateNamesOnlineSubsystemGameSpy();
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemGameSpy();
	#endif	//#if WITH_UE3_NETWORKING
#endif
#if WITH_GAMESPY
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemGameSpy();
	#endif	//#if WITH_UE3_NETWORKING
#elif WITH_UE3_NETWORKING
	AutoGenerateNamesOnlineSubsystemPC();
#endif

#elif GAMENAME == EXAMPLEGAME
	AutoGenerateNamesExampleGame();
#if _WINDOWS && UT3_WITH_UNREALED
	AutoGenerateNamesExampleEditor();
#endif
#if !CONSOLE
	#if WITH_UE3_NETWORKING
		AutoGenerateNamesOnlineSubsystemPC();
	#endif	//#if WITH_UE3_NETWORKING
#endif

#else
	#error Hook up your game name here
#endif
}

/*-----------------------------------------------------------------------------
	Remote debug channel support.
-----------------------------------------------------------------------------*/

#if (defined XBOX) && ALLOW_NON_APPROVED_FOR_SHIPPING_LIB

static int dbgstrlen( const CHAR* str )
{
    const CHAR* strEnd = str;
    while( *strEnd )
        strEnd++;
    return strEnd - str;
}
static inline CHAR dbgtolower( CHAR ch )
{
    if( ch >= 'A' && ch <= 'Z' )
        return ch - ( 'A' - 'a' );
    else
        return ch;
}
static INT dbgstrnicmp( const CHAR* str1, const CHAR* str2, int n )
{
    while( n > 0 )
    {
        if( dbgtolower( *str1 ) != dbgtolower( *str2 ) )
            return *str1 - *str2;
        --n;
        ++str1;
        ++str2;
    }
    return 0;
}
static void dbgstrcpy( CHAR* strDest, const CHAR* strSrc )
{
    while( ( *strDest++ = *strSrc++ ) != 0 );
}

HRESULT __stdcall DebugConsoleCmdProcessor( const CHAR* Command, CHAR* Response, DWORD ResponseLen, PDM_CMDCONT pdmcc )
{
	// Skip over the command prefix and the exclamation mark.
	Command += dbgstrlen("UNREAL") + 1;

	// Check if this is the initial connect signal
	if( dbgstrnicmp( Command, "__connect__", 11 ) == 0 )
	{
		// If so, respond that we're connected
		lstrcpynA( Response, "Connected.", ResponseLen );
		return XBDM_NOERR;
	}

	{
		FScopeLock ScopeLock(&RemoteDebugCriticalSection);
		if( RemoteDebugCommand[0] )
		{
			// This means the application has probably stopped polling for debug commands
			dbgstrcpy( Response, "Cannot execute - previous command still pending." );
		}
		else
		{
			dbgstrcpy( RemoteDebugCommand, Command );
		}
	}

	return XBDM_NOERR;
}

#endif

/** 
* Returns whether the line can be broken between these two characters
*/
UBOOL appCanBreakLineAt( TCHAR Previous, TCHAR Current )
{
#if (GAMENAME == WARGAME) && _WINDOWS
	// This function is part of code from the Microsoft's July XDK and so cannot be used on the PS3
	extern bool WordWrap_CanBreakLineAt( WCHAR prev, WCHAR curr );

	return( WordWrap_CanBreakLineAt( Previous, Current ) );
#else
	return appIsPunct(Previous) && Previous != TEXT('\'') || appIsWhitespace(Current);
#endif
}

