/*=============================================================================
	Launch.cpp: Game launcher.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifdef __EMSCRIPTEN__
#include <emscripten.h>	// (before the engine's headers: they define clock() as a macro)
#endif
#include "LaunchPrivate.h"
#if PLATFORM_UNIX
#include <signal.h>
#endif
#if PLATFORM_ANDROID
#include <android/log.h>
#include <pthread.h>
#include <unistd.h>
#endif

#if UT3_WITH_UNREALED
#define HAVE_WXWIDGETS 1
#endif

// Epic's hook into the main loop of its wxWidgets 2.8 (wxUnrealCallbacks); a build on wxWidgets 3 has the loop
// in its application class (WxLaunchApp::OnRun).
#if HAVE_WXWIDGETS && !UT3_WX3
#define HAVE_WX_UNREAL_CALLBACKS 1
#endif

#if HAVE_WXWIDGETS
// use wxWidgets as a DLL
#include <wx/evtloop.h>  // has our base callback class
#if PLATFORM_WEB
#include <wx/init.h>
#include <wx/log.h>
#include "LaunchApp.h"
#endif
#endif

FEngineLoop	GEngineLoop;
/** Whether to use wxWindows when running the game */
UBOOL		GUsewxWindows;

/** Whether we should pause before exiting. used by UCC */
UBOOL		GShouldPauseBeforeExit;

#if STATS
/** Global for tracking FPS */
FFPSCounter GFPSCounter;
#endif 
 
#if PLATFORM_UNIX && !UT3_WITH_UNREALED
#if UT3_WITH_SDL2 && !PLATFORM_WEB
// (SDL2Drv's SDL2Splash.cpp)
extern void appShowSplash( const TCHAR* SplashName );
extern void appHideSplash();
#else
#define appShowSplash(x)
#define appHideSplash()
#endif
#endif

/*-----------------------------------------------------------------------------
	WinMain.
-----------------------------------------------------------------------------*/

#if _WINDOWS
extern TCHAR MiniDumpFilenameW[1024];
extern char  MiniDumpFilenameA[1024];
extern INT CreateMiniDump( LPEXCEPTION_POINTERS ExceptionInfo );

// use wxWidgets as a DLL
extern bool IsUnrealWindowHandle( HWND hWnd );
#if !UT3_WITH_UNREALED
extern void appShowSplash( const TCHAR* SplashName );
extern void appHideSplash();
#endif
#endif

#if PLATFORM_UNIX && HAVE_WXWIDGETS
// (UnrealEd's Utils.cpp)
extern void appShowSplash( const TCHAR* SplashName );
extern void appHideSplash();
#endif

#if HAVE_WX_UNREAL_CALLBACKS
class WxUnrealCallbacks : public wxUnrealCallbacks
{
public:

	virtual bool IsUnrealWindowHandle(HWND hwnd) const
	{
		return ::IsUnrealWindowHandle(hwnd);
	}

	virtual bool IsRequestingExit() const 
	{ 
		return GIsRequestingExit ? true : false; 
	}

	virtual void SetRequestingExit( bool bRequestingExit ) 
	{ 
		GIsRequestingExit = bRequestingExit ? true : false; 
	}

	/** Called for exceptions thrown from wxWidgets' window procedures. */
	virtual INT WndProcExceptionFilter( LPEXCEPTION_POINTERS ExceptionInfo )
	{
		if( IsDebuggerPresent() )
		{
			appDebugBreak();
			return EXCEPTION_CONTINUE_SEARCH;
		}
		return CreateMiniDump( ExceptionInfo );
	}

	/** Called for unhandled exceptions from wxWidgets' window procedures. */
	virtual void WndProcUnhandledExceptionCallback();

};

static WxUnrealCallbacks s_UnrealCallbacks;
#endif


/**
 * Performs any required cleanup in the case of a fatal error.
 */
static void StaticShutdownAfterError()
{
	// Make sure Novodex is correctly torn down.
	DestroyGameRBPhys();

#if WITH_FACEFX
	// Make sure FaceFX is shutdown.
	UnShutdownFaceFX();
#endif // WITH_FACEFX

#if HAVE_WXWIDGETS
	// Unbind DLLs (e.g. SCC integration)
	WxLaunchApp* LaunchApp = (WxLaunchApp*) wxTheApp;
	if( LaunchApp )
	{
		LaunchApp->ShutdownAfterError();
	}
#endif
}

#if HAVE_WX_UNREAL_CALLBACKS
void WxUnrealCallbacks::WndProcUnhandledExceptionCallback()
{
	GError->HandleError();
	StaticShutdownAfterError();
}
#endif

/**
* Sets global to TRUE if the app should pause infinitely before exit.
* Currently used by UCC.
*/
void SetShouldPauseBeforeExit(INT ErrorLevel)
{
	// If we are UCC, determine 
	if( GIsUCC )
	{
		// UCC.
		UBOOL bInheritConsole = FALSE;

#if !CONSOLE
		if(NULL != GLogConsole)
		{
			// if we're running from a console we inherited, do not sleep indefinitely
			bInheritConsole = GLogConsole->IsInherited();
		}
#endif
#if PLATFORM_UNIX
		// a Unix program writes to the terminal it was started from: it has no window of its own to hold open
		bInheritConsole = TRUE;
#endif

		// Either close log window manually or press CTRL-C to exit if not in "silent" or "nopause" mode.
		GShouldPauseBeforeExit = !bInheritConsole && !GIsSilent && !ParseParam(appCmdLine(),TEXT("NOPAUSE"));
		// if it was specified to not pause if successful, then check that here
		if (ParseParam(appCmdLine(),TEXT("NOPAUSEONSUCCESS")) && ErrorLevel == 0)
		{
			// we succeeded, so don't pause 
			GShouldPauseBeforeExit = FALSE;
		}
	}
}

/** TRUE once the main loop has been handed to a page's event loop (always FALSE elsewhere). */
static UBOOL GWebLoopRuns = FALSE;

#if PLATFORM_WEB
/** One frame of the engine, called by the page's event loop; ends the engine when it asks to exit. */
static void WebFrame()
{
	if( GIsRequestingExit )
	{
		emscripten_cancel_main_loop();
		GWebLoopRuns = FALSE;
		GEngineLoop.Exit();
		appExit();
		// the host of the page takes over: it knows this line, and the launcher is where the page goes back to
		MAIN_THREAD_EM_ASM({
			if (typeof window !== 'undefined') {
				console.log('[SHELL] Engine exit requested, returning to menu');
				setTimeout(function() { window.location.href = window.location.pathname; }, 0);
			}
		});
		return;
	}
	// (no new frame while the graphics card is behind with the ones it has: the next call asks again)
	if( GRHIFramesAreWaiting && GRHIFramesAreWaiting() )
	{
		return;
	}
#if STATS
	GFPSCounter.Update(appSeconds());
#endif
	{
		SCOPE_CYCLE_COUNTER(STAT_FrameTime);
		GEngineLoop.Tick();
	}
#if STATS
	GStatManager.AdvanceFrame();
#endif
}

#if HAVE_WXWIDGETS
/** One turn of the editor's main loop, called by the page's event loop; ends the editor and the engine when asked. */
static void WebEditorFrame()
{
	WxLaunchApp* App = (WxLaunchApp*)wxTheApp;
	if( App && App->WebFrame() )
	{
		return;
	}
	emscripten_cancel_main_loop();
	GWebLoopRuns = FALSE;
	if( App )
	{
		App->OnExit();
	}
	wxEntryCleanup();
	GEngineLoop.Exit();
	appExit();
	MAIN_THREAD_EM_ASM({
		if (typeof window !== 'undefined') {
			console.log('[SHELL] Engine exit requested, returning to menu');
			setTimeout(function() { window.location.href = window.location.pathname; }, 0);
		}
	});
}
#endif

/**
 * The host page's way to run a console command (the glue's ue_abi.h): the first player's commands first, then the
 * engine's. Called on the engine's thread, between frames. The text returned stays valid until the next call.
 */
extern "C" EMSCRIPTEN_KEEPALIVE char* ue_exec_command( const char* Cmd )
{
	static TArray<ANSICHAR> Result;
	FStringOutputDevice Output;
	const FString Command = UTF8_TO_TCHAR(Cmd ? Cmd : "");
	if( appStricmp(*Command,TEXT("flushconfig")) == 0 )
	{
		if( GConfig )
		{
			GConfig->Flush( FALSE );
			// (the answer the sibling engines give: the host's tests wait for it)
			Output.Log( TEXT("flushed config to disk") );
		}
	}
	else if( GEngine )
	{
		UBOOL bHandled = FALSE;
		if( GEngine->GamePlayers.Num() && GEngine->GamePlayers(0) )
		{
			bHandled = GEngine->GamePlayers(0)->Exec( *Command, Output );
		}
		if( !bHandled )
		{
			GEngine->Exec( *Command, Output );
		}
	}
	FTCHARToUTF8 Utf8( *Output );
	const INT Length = strlen( (const ANSICHAR*)Utf8 );
	Result.Empty( Length + 1 );
	Result.Add( Length + 1 );
	appMemcpy( Result.GetData(), (const ANSICHAR*)Utf8, Length + 1 );
	return (char*)Result.GetData();
}
#endif

/**
 * Static guarded main function. Rolled into own function so we can have error handling for debug/ release builds depending
 * on whether a debugger is attached or not.
 */
static INT GuardedMain( const TCHAR* CmdLine, HINSTANCE hInInstance, HINSTANCE hPrevInstance, INT nCmdShow )
{
	// make sure GEngineLoop::Exit() is always called.
	// (not when the loop has been handed to the page's event loop: the engine goes on running after this returns)
	struct EngineLoopCleanupGuard  { ~EngineLoopCleanupGuard() { if( !GWebLoopRuns ) { GEngineLoop.Exit(); } } } CleanupGuard;

	// Set up minidump filename. We cannot do this directly inside main as we use an FString that requires 
	// destruction and main uses SEH.
	// These names will be updated as soon as the Filemanager is set up so we can write to the log file.
	// That will also use the user folder for installed builds so we don't write into program files or whatever.
#if _WINDOWS
	appStrcpy( MiniDumpFilenameW, *FString::Printf( TEXT("unreal-v%i-%s.dmp"), GEngineVersion, *appSystemTimeString() ) );
	appStrcpyANSI( MiniDumpFilenameA, TCHAR_TO_ANSI( MiniDumpFilenameW ) );

	CmdLine = RemoveExeName(CmdLine);
#endif


	INT ErrorLevel	= GEngineLoop.PreInit( CmdLine );
	
	SetShouldPauseBeforeExit(ErrorLevel);

	GUsewxWindows = 0;
#if HAVE_WXWIDGETS
	GUsewxWindows	= GIsEditor || ParseParam(appCmdLine(),TEXT("WXWINDOWS")) || ParseParam(appCmdLine(),TEXT("REMOTECONTROL"));
#endif

	// exit if PreInit failed.
	if ( ErrorLevel != 0 || GIsRequestingExit )
	{
		return ErrorLevel;
	}

	if( GUsewxWindows )
	{
#if HAVE_WXWIDGETS
#if HAVE_WX_UNREAL_CALLBACKS
		// use wxWidgets as a DLL
		// set the call back class here
		SetUnrealCallbacks( &s_UnrealCallbacks );
#endif

		// UnrealEd of game with wxWindows.
#if _WINDOWS
		ErrorLevel = wxEntry( hInInstance, hPrevInstance, "", nCmdShow);
#elif PLATFORM_WEB
		// In a page the engine's thread goes back to the browser after every frame: the toolkit is started and the
		// application initialised here, and the page's event loop runs the main loop a turn at a time
		// (WebEditorFrame) instead of wxEntry's loop, which would never give the browser its turn.
		int ToolkitArgc = 1;
		if( wxEntryStart( ToolkitArgc, GArgv ) )
		{
			// (the toolkit's own messages go to the page's console: its log window would be a dialog of its own)
			delete wxLog::SetActiveTarget( new wxLogStderr() );
		}
		if( wxTheApp && wxTheApp->CallOnInit() )
		{
			GWebLoopRuns = TRUE;
			emscripten_set_main_loop( WebEditorFrame, 0, 0 );
			return 0;
		}
		ErrorLevel = 1;
#else
		// (the toolkit on X11, where the viewports are child windows of its windows; it gets the program's name
		// only: the command line is the engine's)
		setenv( "GDK_BACKEND", "x11", 1 );
		// The engine's handler for ended child processes collects every child of the program. The toolkit starts
		// helper processes of its own (its image loaders) and must hear itself how they ended.
		signal( SIGCHLD, SIG_DFL );
		int ToolkitArgc = 1;
		ErrorLevel = wxEntry( ToolkitArgc, GArgv );
#endif
#endif
	}
	else
	{
		// Game without wxWindows.
		if( !ParseParam(appCmdLine(),TEXT("NOSPLASH")) )
		{
			FString SplashPath;
			if (appGetSplashPath(GIsEditor ? TEXT("PC\\EdSplash.bmp") : TEXT("PC\\Splash.bmp"), SplashPath) == TRUE)
			{
				appShowSplash( *SplashPath );
			}
		}
		ErrorLevel = GEngineLoop.Init();
		if ( !GIsGame )
		{
			appHideSplash();
		}

#if PLATFORM_WEB
		if( GIsWebPage && !GIsRequestingExit )
		{
			// In a page the engine's thread has to return to its event loop after every frame (that is when a
			// frame is shown, input arrives and the host's messages are heard): the loop is the browser's.
			// (which engine this is: the module's JavaScript holds the time it was linked)
			{
				ANSICHAR Stamp[64] = "";
				EM_ASM({ stringToUTF8((typeof Module !== 'undefined' && Module['ut3BuildStamp']) || 'at a time the module does not say', $0, 64); }, Stamp);
				debugf( NAME_Init, TEXT("Engine built %s"), ANSI_TO_TCHAR(Stamp) );
			}
			GWebLoopRuns = TRUE;
			emscripten_set_main_loop( WebFrame, 0, 0 );
			return ErrorLevel;
		}
#endif
		while( !GIsRequestingExit )
		{
#if STATS
			GFPSCounter.Update(appSeconds());
#endif
			{
				SCOPE_CYCLE_COUNTER(STAT_FrameTime);
				GEngineLoop.Tick();
			}
#if STATS
			// Write all stats for this frame out
			GStatManager.AdvanceFrame();

			if(GIsThreadedRendering)
			{
				ENQUEUE_UNIQUE_RENDER_COMMAND(AdvanceFrame,{GStatManager.AdvanceFrameForThread();});
			}
#endif
		}
	}
	return ErrorLevel;
}

#if _WINDOWS
/**
 * Moved creation of the named mutex into a function so that the MutexName
 * array wasn't on the stack during the entire run of the game
 */
HANDLE MakeNamedMutex()
{
	TCHAR MutexName[MAX_SPRINTF]=TEXT("");
	appSprintf(MutexName, TEXT("UnrealEngine3_%d"), GAMENAME);
	return CreateMutex( NULL, TRUE, MutexName);
}

/**
 * Handler for crt parameter validation. Triggers error
 *
 * @param Expression - the expression that failed crt validation
 * @param Function - function which failed crt validation
 * @param File - file where failure occured
 * @param Line - line number of failure
 * @param Reserved - not used
 */
void InvalidParameterHandler(const TCHAR* Expression,
							 const TCHAR* Function, 
							 const TCHAR* File, 
							 UINT Line, 
							 uintptr_t Reserved)
{
	// Temp workaround to fix crash in release.
#if 1
	appErrorf(TEXT("SECURE CRT: Invalid parameter detected."));
#else
	appErrorf(TEXT("SECURE CRT: Invalid parameter detected. Expression: %s Function: %s. File: %s Line: %d\n"), 
		Expression ? Expression : TEXT("Unknown"), 
		Function ? Function : TEXT("Unknown"), 
		File ? File : TEXT("Unknown"), 
		Line );
#endif
}

INT WINAPI WinMain( HINSTANCE hInInstance, HINSTANCE hPrevInstance, char*, INT nCmdShow )
{
	// all crt validation should trigger the callback
	_set_invalid_parameter_handler(InvalidParameterHandler);

#ifdef _DEBUG
	// Disable the message box for assertions and just write to debugout instead
	_CrtSetReportMode( _CRT_ASSERT, _CRTDBG_MODE_DEBUG );
	// don't fill buffers with 0xfd as we make assumptions for FNames st we only use a fraction of the entire buffer
	_CrtSetDebugFillThreshold( 0 );
#endif

	// Initialize all timing info
	appInitTiming();
	// default to no game
	appStrcpy(GGameName, TEXT("None"));

	INT ErrorLevel			= 0;
	UBOOL bCrashReported	= FALSE;
	GIsStarted				= 1;
	hInstance				= hInInstance;
	const TCHAR* CmdLine	= GetCommandLine();
	
#if !SHIPPING_PC_GAME
	// Named mutex we use to figure out whether we are the first instance of the game running. This is needed to e.g.
	// make sure there is no contention when trying to save the shader cache.
	HANDLE NamedMutex = MakeNamedMutex();
	if( NamedMutex 
	&&	GetLastError() != ERROR_ALREADY_EXISTS 
	&& !ParseParam(CmdLine,TEXT("NEVERFIRST")) )
	{
		// We're the first instance!
		GIsFirstInstance = TRUE;
	}
	else
	{
		// There is already another instance of the game running.
		GIsFirstInstance = FALSE;
		NamedMutex = NULL;
	}
#endif

#ifdef _DEBUG
	if( TRUE )
#else
	// -noexceptionhandler leaves a crash to the system (a debugger started on demand sees it where it happened).
	if( IsDebuggerPresent() || ParseParam(CmdLine,TEXT("noexceptionhandler")) )
#endif
	{
		// Don't use exception handling when a debugger is attached to exactly trap the crash. This does NOT check
		// whether we are the first instance or not!
		ErrorLevel = GuardedMain( CmdLine, hInInstance, hPrevInstance, nCmdShow );
	}
	else
	{
		// Use structured exception handling to trap any crashs, walk the the stack and display a crash dialog box.
		__try
		{
			GIsGuarded = 1;
			// Run the guarded code.
			ErrorLevel = GuardedMain( CmdLine, hInInstance, hPrevInstance, nCmdShow );
			GIsGuarded = 0;
		}
		__except( CreateMiniDump( GetExceptionInformation() ) )
		{
#if !SHIPPING_PC_GAME
			// Release the mutex in the error case to ensure subsequent runs don't find it.
			ReleaseMutex( NamedMutex );
			NamedMutex = NULL;
#endif
			// Crashed.
			ErrorLevel = 1;
			bCrashReported = TRUE;
			GError->HandleError();
			StaticShutdownAfterError();
		}
	}

	// Final shut down.
	appExit();
#if !SHIPPING_PC_GAME
	// Release the named mutex again now that we are done.
	ReleaseMutex( NamedMutex );
	NamedMutex = NULL;
#endif

	// pause if we should
	if (GShouldPauseBeforeExit)
	{
		Sleep(INFINITE);
	}

	// After a reported crash the engine was not shut down in order: the process ends here, before the runtime
	// destroys statics that log through devices that are gone (a second fault after the report).
	if( bCrashReported )
	{
		TerminateProcess( GetCurrentProcess(), ErrorLevel );
	}
	
	GIsStarted = 0;
	return ErrorLevel;
}


#elif PLATFORM_UNIX

static void BuildUnixCommandLine(FString &CmdLineStr, int argc, char **argv)
{
	CmdLineStr.Empty();
	if (argc >= 2)
	{
		CmdLineStr = UTF8_TO_TCHAR(argv[1]);
	}

	for (int i = 2; i < argc; i++)
	{
		CmdLineStr += TEXT(" ");
		CmdLineStr += UTF8_TO_TCHAR(argv[i]);
	}
}

#if UT3_WEB_PAGE
#include "ue_bgfile_abi.h"

/** The page's answer about a file that arrives while the game runs (the front end's bgfile module). */
static INT PageBackgroundFile( const TCHAR* FileName, INT Priority, UBOOL bFetch )
{
	FString Path( FileName );
	Path = Path.Replace( TEXT("\\"), TEXT("/") );
	return bFetch ? ue_bgfile_fetch( TCHAR_TO_UTF8(*Path), Priority ) : ue_bgfile_state( TCHAR_TO_UTF8(*Path) );
}
#endif

#if PLATFORM_ANDROID
static int UT3Main(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
	GArgc = argc;
	GArgv = argv;

#if PLATFORM_WEB || PLATFORM_ANDROID
	// Static constructors ran on the program's first thread; main() and the engine are on another one there, and
	// that is the thread the log calls its master.
	GLog->SetCurrentThreadAsMasterThread();
#endif
#if PLATFORM_WEB
#if UT3_WEB_PAGE
	// The page build: the host's file system has the game's folders at its root and no Binaries beside them.
	GIsWebPage = TRUE;
	mkdir( "/Binaries", 0777 );
	chdir( "/Binaries" );
	// Files a page reads during play are fetched while the game runs (-nobackgroundfiles: each when it is first read).
	for( INT ArgIndex=1; ArgIndex<=argc; ArgIndex++ )
	{
		if( ArgIndex == argc )
		{
			GBackgroundFileHook = PageBackgroundFile;
		}
		else if( strcasecmp( argv[ArgIndex], "-nobackgroundfiles" ) == 0 )
		{
			break;
		}
	}
#endif
#endif

#if HAVE_WXWIDGETS && !PLATFORM_WEB
	// The editor's viewports are X11 child windows of the toolkit's windows (SDL2ChildWindowX11.cpp): SDL and the
	// toolkit both go through the X server, on a Wayland desktop through the one it provides. Said before
	// anything starts either of them (the renderer starts SDL's video early, and SDL prefers Wayland).
	if( argc > 1 && strcasecmp( argv[1], "editor" ) == 0 )
	{
		setenv( "SDL_VIDEODRIVER", "x11", 1 );
		setenv( "GDK_BACKEND", "x11", 1 );
	}
#endif

	// Initialize all timing info
	appInitTiming();
	// default to no game
	appStrcpy(GGameName, TEXT("None"));

	int ErrorLevel			= 0;
	GIsStarted				= 1;
	
#if PLATFORM_WEB && HAVE_WXWIDGETS
	// The page's launcher gives its URL first (the map and the player's options, or the options alone) and the
	// engine options after it: with "editor" among those, the editor starts as "editor [map] switches", the URL's
	// map as the editor's and its options left out (the editor reads its first word only).
	static char* EditorArgv[256];
	int EditorAt = 0;
	for( int ArgIndex = 1; ArgIndex < argc && !EditorAt; ArgIndex++ )
	{
		EditorAt = strcasecmp( argv[ArgIndex], "editor" ) == 0 ? ArgIndex : 0;
	}
	if( EditorAt && argc < 256 )
	{
		static char EditorMap[1024];
		int EditorArgc = 0;
		EditorArgv[EditorArgc++] = argv[0];
		EditorArgv[EditorArgc++] = argv[EditorAt];
		// (no URL before the options when the map field is empty: the editor then starts without a map)
		strncpy( EditorMap, EditorAt > 1 ? argv[1] : "", sizeof(EditorMap) - 1 );
		if( char* Options = strchr( EditorMap, '?' ) )
		{
			*Options = 0;
		}
		if( EditorMap[0] && !strchr( EditorMap, '=' ) )
		{
			EditorArgv[EditorArgc++] = EditorMap;
		}
		for( int ArgIndex = EditorAt > 1 ? 2 : 1; ArgIndex < argc; ArgIndex++ )
		{
			if( ArgIndex != EditorAt )
			{
				EditorArgv[EditorArgc++] = argv[ArgIndex];
			}
		}
		argc = EditorArgc;
		argv = EditorArgv;
		GArgc = argc;
		GArgv = argv;
	}
#endif
	FString CmdLine;
	BuildUnixCommandLine(CmdLine, argc, argv);
	ErrorLevel = GuardedMain( *CmdLine, NULL, NULL, 0 );
	if( GWebLoopRuns )
	{
		// (the page's event loop calls the engine from here on; this thread goes back to it)
		return 0;
	}

	// Final shut down.
	appExit();

	// pause if we should
	if (GShouldPauseBeforeExit)
	{
		sleep(0xFFFFFFFF);
	}

	GIsStarted = 0;
#if PLATFORM_WEB
	// main() runs on a thread of its own there, and returning from it would run the static destructors on the
	// program's first thread, which the engine is not on: under Node the process is ended from that first thread
	// without them. (In a browser there is no process to end: the page that hosts the engine takes over.)
	fflush(stdout);
	fflush(stderr);
	MAIN_THREAD_EM_ASM({ if (typeof process !== 'undefined' && process.exit) { process.exit($0); } }, ErrorLevel);
#endif
	return ErrorLevel;
}

#if PLATFORM_ANDROID
/** Standard output and error (printf, crash reports, the libraries' messages) to logcat, tag UT3-stdio: an app's
 *  stdio goes nowhere. A pipe takes them and a thread writes each line as an entry. */
static int GStdioPipe[2] = { -1, -1 };
static void* StdioToLogcat( void* )
{
	char Line[1000];
	size_t Length = 0;
	char Buffer[512];
	ssize_t Count;
	while( (Count = read( GStdioPipe[0], Buffer, sizeof(Buffer) )) > 0 )
	{
		for( ssize_t Index = 0; Index < Count; Index++ )
		{
			if( Buffer[Index] == '\n' || Length == sizeof(Line) - 1 )
			{
				Line[Length] = 0;
				if( Length )
				{
					__android_log_write( ANDROID_LOG_INFO, "UT3-stdio", Line );
				}
				Length = 0;
				if( Buffer[Index] == '\n' )
				{
					continue;
				}
			}
			if( Buffer[Index] != '\r' )
			{
				Line[Length++] = Buffer[Index];
			}
		}
	}
	return NULL;
}

struct FUT3MainArguments { int argc; char** argv; int Result; };
static void* UT3MainThread( void* Arg )
{
	FUT3MainArguments* Arguments = (FUT3MainArguments*)Arg;
	Arguments->Result = UT3Main( Arguments->argc, Arguments->argv );
	return NULL;
}

/** Android: SDLActivity loads libUT3.so and calls SDL_main on its SDL thread, whose stack is Android's default 1 MB.
 *  The engine runs on a thread with the 8 MB a Linux main thread has (the script VM and the level code recurse
 *  deeply), and SDL_main waits for it. SDL's Android calls attach whichever thread makes them. */
extern "C" __attribute__((visibility("default"))) int SDL_main( int argc, char** argv )
{
	setvbuf( stdout, NULL, _IOLBF, 0 );
	setvbuf( stderr, NULL, _IONBF, 0 );
	if( pipe( GStdioPipe ) == 0 )
	{
		dup2( GStdioPipe[1], STDOUT_FILENO );
		dup2( GStdioPipe[1], STDERR_FILENO );
		pthread_t Reader;
		if( pthread_create( &Reader, NULL, StdioToLogcat, NULL ) == 0 )
		{
			pthread_detach( Reader );
		}
	}
	FUT3MainArguments Arguments = { argc, argv, 1 };
	pthread_attr_t Attributes;
	pthread_attr_init( &Attributes );
	pthread_attr_setstacksize( &Attributes, 8 * 1024 * 1024 );
	pthread_t Thread;
	if( pthread_create( &Thread, &Attributes, UT3MainThread, &Arguments ) != 0 )
	{
		__android_log_print( ANDROID_LOG_ERROR, "UT3", "could not start the engine's thread: running it on SDL's" );
		Arguments.Result = UT3Main( argc, argv );
	}
	else
	{
		pthread_join( Thread, NULL );
	}
	pthread_attr_destroy( &Attributes );
	return Arguments.Result;
}
#endif
#endif


