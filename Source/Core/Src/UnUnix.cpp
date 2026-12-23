/*=============================================================================
	UnUnix.cpp: Unix core.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

// Core includes.
#include "CorePrivate.h"

#if PLATFORM_UNIX

#include "UnThreadingUnix.h"		// For getting thread context in the stack walker.
#include "../../IpDrv/Inc/UnIpDrv.h"		// For GDebugComm
#include "ChartCreation.h"  // !!! FIXME: layering violation.

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <float.h>
#include <sys/time.h>
#include <time.h>
#include <errno.h>
#include <sys/stat.h>
#include <dlfcn.h>
#include <assert.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <pwd.h>
#if PLATFORM_MACOSX
#include <sys/sysctl.h>
#endif

#if PLATFORM_LINUX
#define HAVE_EXECINFO_H 1
#if PLATFORM_ANDROID
#include "UnUnixBacktraceAndroid.h"
#else
#include <execinfo.h>
#endif
#include <ucontext.h>
#include <limits.h>
#endif

int GArgc = 0;
char **GArgv = NULL;

#if UNTHREADINGUNIX_ATOMIC_BY_MUTEXING
pthread_mutex_t UnixAtomicMutex;
#endif

//
// Sends the message to the debugging output.
//
void appOutputDebugString( const TCHAR *Message )
{
    fprintf(stderr, "%s", TCHAR_TO_UTF8(Message));
	//OutputDebugString( Message );
#if WITH_UE3_NETWORKING && !SHIPPING_PC_GAME
	if ( GDebugChannel )
	{
		GDebugChannel->SendText( FDebugServer::CHANNEL_Debug, TCHAR_TO_ANSI(Message) );
	}
#endif
}

/** Sends a message to a remote tool. */
void appSendNotificationString( const ANSICHAR *Message )
{
	fprintf(stderr, "%s", Message);
#if WITH_UE3_NETWORKING && !SHIPPING_PC_GAME
	if ( GDebugChannel )
	{
		GDebugChannel->SendText( FDebugServer::CHANNEL_Remote, Message );
	}
#endif
/*
	if ( GDebugComm )
	{
		GDebugComm->SendText( Message );
	}
	OutputDebugString( ANSI_TO_TCHAR(Message) );
*/
}

//
// Immediate exit.
//
void appRequestExit( UBOOL Force )
{
	debugf( TEXT("appRequestExit(%i)"), Force );
	if( Force )
	{
		// Force immediate exit. Dangerous because config code isn't flushed, etc.
		// (Flush the log, though, so any errors stand a chance at being recorded.)
		if (GLog != NULL)
		{
			GLog->Flush();
		}
		// As ExitProcess on Windows: at once, without the destructors of globals, which would report what a run
		// that ends in an error has not released as a second error.
		fflush( NULL );
		_exit(1);
	}
	else
	{
		// Tell the platform specific code we want to exit cleanly from the main loop.
		GIsRequestingExit = 1;
	}
}

//
// Get system error.
//
const TCHAR* appGetSystemErrorMessage( INT Error )
{
	static TCHAR Msg[1024];
	*Msg = 0;
    STUBBED("use strerror(errno) here");
	if( appStrchr(Msg,'\r') )
		*appStrchr(Msg,'\r')=0;
	if( appStrchr(Msg,'\n') )
		*appStrchr(Msg,'\n')=0;
	return Msg;
}

/*-----------------------------------------------------------------------------
	Clipboard.
-----------------------------------------------------------------------------*/

//
// Copy text to clipboard.
//
// The window system's clipboard, given by the client that has one (SDL2Drv). Without a client there is none.
void (*GUnixClipboardCopy)( const TCHAR* Str ) = NULL;
FString (*GUnixClipboardPaste)() = NULL;

void appClipboardCopy( const TCHAR* Str )
{
	if( GUnixClipboardCopy )
	{
		GUnixClipboardCopy( Str );
	}
}

//
// Paste text from clipboard.
//
FString appClipboardPaste()
{
	return GUnixClipboardPaste ? GUnixClipboardPaste() : FString();
}

/*-----------------------------------------------------------------------------
	DLLs.
-----------------------------------------------------------------------------*/

void* appGetDllHandle( const TCHAR* Filename )
{
	check(Filename);	
	return dlopen(TCHAR_TO_UTF8(Filename), RTLD_GLOBAL | RTLD_NOW);
}

//
// Free a DLL.
//
void appFreeDllHandle( void* DllHandle )
{
	check(DllHandle);
    dlclose(DllHandle);
}

//
// Lookup the address of a DLL function.
//
void* appGetDllExport( void* DllHandle, const TCHAR* ProcName )
{
	check(DllHandle);
	check(ProcName);
	return (void*)dlsym(DllHandle, TCHAR_TO_ANSI(ProcName));
}

/*-----------------------------------------------------------------------------
	Formatted printing and messages.
-----------------------------------------------------------------------------*/

/**
* Helper function to write formatted output using an argument list
*
* @param Dest - destination string buffer
* @param DestSize - size of destination buffer
* @param Count - number of characters to write (not including null terminating character)
* @param Fmt - string to print
* @param Args - argument list
* @return number of characters written or -1 if truncated
*/
INT appGetVarArgs( TCHAR* Dest, SIZE_T DestSize, INT Count, const TCHAR*& Fmt, va_list ArgPtr )
{
#if UNICODE
	// Visual C++'s wide printf rules (%s is a TCHAR string), for a 16-bit TCHAR: UnTChar16.h
	INT Result = tc16vsnprintf(Dest, Count, Fmt, ArgPtr);
#else
	INT Result = vsnprintf(Dest,Count,Fmt,ArgPtr);
#endif
	va_end( ArgPtr );
	return Result;
}

/**
* Helper function to write formatted output using an argument list
* ASCII version
*
* @param Dest - destination string buffer
* @param DestSize - size of destination buffer
* @param Count - number of characters to write (not including null terminating character)
* @param Fmt - string to print
* @param Args - argument list
* @return number of characters written or -1 if truncated
*/
INT appGetVarArgsAnsi( ANSICHAR* Dest, SIZE_T DestSize, INT Count, const ANSICHAR*& Fmt, va_list ArgPtr )
{
	INT Result = vsnprintf(Dest,Count,Fmt,ArgPtr);
	va_end( ArgPtr );
	return Result;
}

void appDebugMessagef( const TCHAR* Fmt, ... )
{
	TCHAR TempStr[4096]=TEXT("");
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), ARRAY_COUNT(TempStr)-1, Fmt, Fmt );
	if( GIsUnattended == TRUE )
	{
		debugf(TEXT("%s"), TempStr);
	}
	else
	{
        STUBBED("MessageBox");
		//MessageBox(NULL, TempStr, TEXT("appDebugMessagef"),MB_OK|MB_SYSTEMMODAL);
	}
}

VARARG_BODY( UBOOL, appMsgf, const TCHAR*, VARARG_EXTRA(EAppMsgType Type) )
{
	TCHAR TempStr[16384]=TEXT("");
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), ARRAY_COUNT(TempStr)-1, Fmt, Fmt );
	if( GIsUnattended == TRUE )
	{
		if (GWarn)
		{
			warnf(TEXT("%s"), TempStr);
		}

		switch(Type)
		{
		case AMT_YesNo:
			return 0; // No
		case AMT_OKCancel:
			return 1; // Cancel
		case AMT_YesNoCancel:
			return 2; // Cancel
		case AMT_CancelRetryContinue:
			return 0; // Cancel
		case AMT_YesNoYesAllNoAll:
			return ART_No; // No
		default:
			return 1;
		}
	}
	else
	{
    #if 1
        STUBBED("MessageBox");
    #else
		HWND ParentWindow = GWarn ? (HWND)GWarn->hWndEditorFrame : (HWND)NULL;
		switch( Type )
		{
			case AMT_YesNo:
				return MessageBox( ParentWindow, TempStr, TEXT("Message"), MB_YESNO|MB_SYSTEMMODAL ) == IDYES;
				break;
			case AMT_OKCancel:
				return MessageBox( ParentWindow, TempStr, TEXT("Message"), MB_OKCANCEL|MB_SYSTEMMODAL ) == IDOK;
				break;
			case AMT_YesNoCancel:
				{
					INT Return = MessageBox(ParentWindow, TempStr, TEXT("Message"), MB_YESNOCANCEL | MB_ICONQUESTION | MB_SYSTEMMODAL);
					// return 0 for Yes, 1 for No, 2 for Cancel
					return Return == IDYES ? 0 : (Return == IDNO ? 1 : 2);
				}
			case AMT_CancelRetryContinue:
				{
					INT Return = MessageBox(ParentWindow, TempStr, TEXT("Message"), MB_CANCELTRYCONTINUE | MB_ICONQUESTION | MB_DEFBUTTON2 | MB_SYSTEMMODAL);
					// return 0 for Cancel, 1 for Retry, 2 for Continue
					return Return == IDCANCEL ? 0 : (Return == IDTRYAGAIN ? 1 : 2);
				}
				break;
			case AMT_YesNoYesAllNoAll:
				return MessageBoxExt( AMT_YesNoYesAllNoAll, ParentWindow, TempStr, TEXT("Message") );
				// return 0 for No, 1 for Yes, 2 for YesToAll, 3 for NoToAll
				break;
			case AMT_YesNoYesAllNoAllCancel:
				return MessageBoxExt( AMT_YesNoYesAllNoAllCancel, ParentWindow, TempStr, TEXT("Message") );
				// return 0 for No, 1 for Yes, 2 for YesToAll, 3 for NoToAll, 4 for Cancel
				break;
			default:
				MessageBox( ParentWindow, TempStr, TEXT("Message"), MB_OK|MB_SYSTEMMODAL );
				break;
		}
    #endif
	}
	return 1;
}

void appGetLastError( void )
{
STUBBED("use strerror(errno) here?");
#if 0
	TCHAR TempStr[MAX_SPRINTF]=TEXT("");
	appSprintf( TempStr, TEXT("GetLastError : %d\n\n%s"), GetLastError(), appGetSystemErrorMessage() );
	if( GIsUnattended == TRUE )
	{
		appErrorf(TEXT("%s"), TempStr);
	}
	else
	{
        STUBBED("MessageBox");
		//MessageBox( NULL, TempStr, TEXT("System Error"), MB_OK|MB_SYSTEMMODAL );
	}
#endif
}

// Interface for recording loading errors in the editor
void EdClearLoadErrors()
{
	GEdLoadErrors.Empty();
}

VARARG_BODY( void VARARGS, EdLoadErrorf, const TCHAR*, VARARG_EXTRA(INT Type) )
{
	TCHAR TempStr[4096]=TEXT("");
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), ARRAY_COUNT(TempStr)-1, Fmt, Fmt );

	// Check to see if this error already exists ... if so, don't add it.
	// NOTE : for some reason, I can't use AddUniqueItem here or it crashes
	for( INT x = 0 ; x < GEdLoadErrors.Num() ; ++x )
		if( GEdLoadErrors(x) == FEdLoadError( Type, TempStr ) )
			return;

	new( GEdLoadErrors )FEdLoadError( Type, TempStr );
}


/*-----------------------------------------------------------------------------
	Timing.
-----------------------------------------------------------------------------*/

//
// Sleep this thread for Seconds, 0.0 means release the current
// timeslice to let other threads get some attention.
//
void appSleep( FLOAT Seconds )
{
	// Zero is for the loops that wait by asking again and again (the rendering thread for commands, the frame
	// limiter, a streaming flush): on Windows Sleep(0) comes straight back. Here it is the shortest real sleep,
	// about a tenth of a millisecond, so that a thread with nothing to do does not keep a processor busy.
	const INT usec = appTrunc(Seconds * 1000000.0f);
	usleep((usec > 0) ? usec : 50);
}

/**
 * Sleeps forever. This function does not return!
 */
void appSleepInfinite()
{
    while (true)
	    sleep(0xFFFFFFFF);  // 49710 days.  :)
}

//
// Return the system time.
//
void appSystemTime( INT& Year, INT& Month, INT& DayOfWeek, INT& Day, INT& Hour, INT& Min, INT& Sec, INT& MSec )
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm lt;
    localtime_r(&tv.tv_sec, &lt);

	Year		= lt.tm_year + 1900;
	Month		= lt.tm_mon + 1;
	DayOfWeek	= lt.tm_wday;
	Day			= lt.tm_mday;
	Hour		= lt.tm_hour;
	Min			= lt.tm_min;
	Sec			= lt.tm_sec;
	MSec		= tv.tv_usec / 1000;
}

/**
* Returns a string with a unique timestamp (useful for creating log filenames)
*/
FString appSystemTimeString( void )
{
	// Create string with system time to create a unique filename.
	INT Year, Month, DayOfWeek, Day, Hour, Min, Sec, MSec;

	appSystemTime( Year, Month, DayOfWeek, Day, Hour, Min, Sec, MSec );
	FString	CurrentTime = FString::Printf( TEXT( "%i.%02i.%02i-%02i.%02i.%02i" ), Year, Month, Day, Hour, Min, Sec );

	return( CurrentTime );
}

/*-----------------------------------------------------------------------------
	Link functions.
-----------------------------------------------------------------------------*/

//
// Launch a uniform resource locator (i.e. http://www.epicgames.com/unreal).
// This is expected to return immediately as the URL is launched by another
// task.
//
void appLaunchURL( const TCHAR* URL, const TCHAR* Parms, FString* Error )
{
#if 1
    STUBBED("Launch web browser");  // !!! FIXME: merge this from UT2-Code.
    if (Error)
        *Error = TEXT("Unimplemented.");
#else
	debugf( NAME_Log, TEXT("LaunchURL %s %s"), URL, Parms?Parms:TEXT("") );
	INT Code = (INT)TCHAR_CALL_OS(ShellExecuteW(NULL,TEXT("open"),URL,Parms?Parms:TEXT(""),TEXT(""),SW_SHOWNORMAL),ShellExecuteA(NULL,"open",TCHAR_TO_ANSI(URL),Parms?TCHAR_TO_ANSI(Parms):"","",SW_SHOWNORMAL));
	if( Error )
		*Error = Code<=32 ? LocalizeError(TEXT("UrlFailed"),TEXT("Core")) : TEXT("");
#endif
}

//
// Creates a new process and its primary thread. The new process runs the
// specified executable file in the security context of the calling process.
//
void *appCreateProc( const TCHAR* URL, const TCHAR* Parms )
{
#if 1
    STUBBED("Launch process");
    return NULL;
#else
	debugf( NAME_Log, TEXT("CreateProc %s %s"), URL, Parms );

	FString CommandLine = FString::Printf(TEXT("%s %s"), URL, Parms);

	PROCESS_INFORMATION ProcInfo;
	SECURITY_ATTRIBUTES Attr;
	Attr.nLength = sizeof(SECURITY_ATTRIBUTES);
	Attr.lpSecurityDescriptor = NULL;
	Attr.bInheritHandle = TRUE;

#if UNICODE
	if( GUnicode && !GUnicodeOS )
	{
		STARTUPINFOA StartupInfoA = { sizeof(STARTUPINFO), NULL, NULL, NULL,
			CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
			NULL, NULL, NULL, NULL, SW_HIDE, NULL, NULL,
			NULL, NULL, NULL };
		if( !CreateProcessA( NULL, TCHAR_TO_ANSI(CommandLine.GetCharArray().GetTypedData()), &Attr, &Attr, TRUE, DETACHED_PROCESS | REALTIME_PRIORITY_CLASS,
			NULL, NULL, &StartupInfoA, &ProcInfo ) )
			return NULL;
	}
	else
#endif
	{
		STARTUPINFO StartupInfo = { sizeof(STARTUPINFO), NULL, NULL, NULL,
			CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
			NULL, NULL, NULL, NULL, SW_HIDE, NULL, NULL,
			NULL, NULL, NULL };
		if( !CreateProcess( NULL, CommandLine.GetCharArray().GetTypedData(), &Attr, &Attr, TRUE, DETACHED_PROCESS | REALTIME_PRIORITY_CLASS,
			NULL, NULL, &StartupInfo, &ProcInfo ) )
			return NULL;
	}
	return (void*)ProcInfo.hProcess;
#endif
}

//
// Retrieves the termination status of the specified process.
//
UBOOL appGetProcReturnCode( void* ProcHandle, INT* ReturnCode )
{
#if 1
    STUBBED("waitpid");
    if (ReturnCode) *ReturnCode = 1;
    return 0;
#else
	return GetExitCodeProcess( (HANDLE)ProcHandle, (DWORD*)ReturnCode ) && *((DWORD*)ReturnCode) != STILL_ACTIVE;
#endif
}

/*-----------------------------------------------------------------------------
	File finding.
-----------------------------------------------------------------------------*/

//
// Deletes 1) all temporary files; 2) all cache files that are no longer wanted.
//
void appCleanFileCache()
{
	// do standard cache cleanup
	GSys->PerformPeriodicCacheCleanup();

	// perform any other platform-specific cleanup here
}

/*-----------------------------------------------------------------------------
	Guids.
-----------------------------------------------------------------------------*/

//
// Create a new globally unique identifier.
//
void appGetGUID( void* GUID );  // part of UnGUID.cpp...
FGuid appCreateGuid()
{
	FGuid Result(0,0,0,0);
    assert(sizeof (Result) == 16);
	appGetGUID(&Result);
	return Result;
}

static TCHAR *MakeRealDir(const char *AnsiPath)
{
	char Resolved[PATH_MAX];
	const char *Path = ((realpath(AnsiPath, Resolved) == NULL) ? AnsiPath : Resolved);
	FString StrPath(UTF8_TO_TCHAR(Path));
	if (StrPath.Right(1) != TEXT("/"))
	{
		StrPath += TEXT("/");
	}
	TCHAR *RetVal = new TCHAR[StrPath.Len() + 1];
	appStrcpy(RetVal, StrPath.Len() + 1, *StrPath);
	return RetVal;
}

// Get startup directory.  NOTE: Only one return value is valid at a time!
const TCHAR* appBaseDir()
{
	static TCHAR *Result = NULL;
	if (Result != NULL)
	{
		return Result;  // already calculated.
	}

#if PLATFORM_WEB
	// The program is no file there (argv[0] is a made-up name): whoever starts it makes Binaries the current folder.
	Result = MakeRealDir(".");
	if (Result != NULL)
	{
		return Result;
	}
#endif
#if PLATFORM_ANDROID
	// The program is Android's app_process: the app names the game folder's Binaries (Android/app/src/main/cpp/android_bridge.cpp).
	const char* AndroidBaseDir = getenv("UT3_ANDROID_BASEDIR");
	Result = MakeRealDir(AndroidBaseDir ? AndroidBaseDir : ".");
	if (Result != NULL)
	{
		return Result;
	}
#endif

	// fast path: we have a path on argv[0]?
	char *AnsiBuf = NULL;
	const char *Argv0 = GArgv[0];
	char *Ptr = NULL;

	if (Argv0 != NULL)
	{
		const INT Len = strlen(Argv0)+1;
		AnsiBuf = new char[Len];
		strcpy(AnsiBuf, Argv0);
		Ptr = strrchr(AnsiBuf, '/');
		if (Ptr != NULL)
		{
			*Ptr = '\0';
			Result = MakeRealDir(AnsiBuf);
		}
		delete[] AnsiBuf;
	}

	if (Result == NULL)
	{
		// okay, argv[0] has no dir separator...we're being run from the $PATH.

		// If there's a Linux-like /proc filesystem, you can get the full path
		//  to the current process from the /proc/self/exe symlink.
		UBOOL bIsLink = TRUE;
		struct stat StatBuf;
		char ProcSelfBuf[64];
		snprintf(ProcSelfBuf, sizeof (ProcSelfBuf), "/proc/self/exe");
		if ((lstat(ProcSelfBuf, &StatBuf) == -1) || (S_ISLNK(StatBuf.st_mode) == 0))
		{
			// Try a process ID (older Linux kernels, maybe FreeBSD emulation?)
			snprintf(ProcSelfBuf, sizeof (ProcSelfBuf), "/proc/%d/exe", (int) getpid());
			if ((lstat(ProcSelfBuf, &StatBuf) == -1) || (S_ISLNK(StatBuf.st_mode) == 0))
			{
				bIsLink = FALSE;
			}
		}

		if (bIsLink)
		{
			size_t Len = PATH_MAX+1;
			AnsiBuf = new char[Len];
			Len = readlink(ProcSelfBuf, AnsiBuf, Len-1);
			if (Len != -1)
			{
				AnsiBuf[Len] = '\0';  // readlink doesn't null-terminate.
				Ptr = strrchr(AnsiBuf, '/');
				if (Ptr != NULL)
				{
					*Ptr = '\0';
					Result = MakeRealDir(AnsiBuf);
				}
			}
			delete[] AnsiBuf;
		}
	}

	// drastic measures...search the $PATH.
	if ((Result == NULL) && (Argv0 != NULL))
	{
		// If there's no dirsep on argv0, then look through $PATH for it.
		const char *ConstEnvironmentVar = getenv("PATH");
		if (ConstEnvironmentVar != NULL)
		{
			FString PathEnvironment(UTF8_TO_TCHAR(ConstEnvironmentVar));
			TArray<FString> Elements;
			PathEnvironment.ParseIntoArray(&Elements, TEXT(":"), TRUE);
			for (INT i = 0; i < Elements.Num(); i++)
			{
				const FString &Item = Elements(i);
				FString FullPath(Item);
				FullPath += TEXT("/");
				FullPath += UTF8_TO_TCHAR(Argv0);
				if (access(TCHAR_TO_UTF8(*FullPath), X_OK) == 0)  // Exists as executable? Found it.
				{
					Result = MakeRealDir(TCHAR_TO_UTF8(*Item));
					break;
				}
			}
		}
	}

	if (Result == NULL)
	{
		Result = MakeRealDir("./");  // oh well.
	}

	return Result;
}

// Get computer name.  NOTE: Only one return value is valid at a time!
const TCHAR* appComputerName()
{
	static TCHAR Result[256]=TEXT("");
	if( !Result[0] )
	{
		char buf[256];
		if (gethostname(buf, sizeof (buf)) == -1)
			strcpy(buf, "unknown");
        appStrcpy(Result, ARRAY_COUNT(Result), UTF8_TO_TCHAR(buf));

		DWORD Size=ARRAY_COUNT(Result);
		TCHAR *c, *d;
		for( c=Result, d=Result; *c!=0; c++ )
			if( appIsAlnum(*c) )
				*d++ = *c;
		*d++ = 0;
	}
	return Result;
}

// Get user name.  NOTE: Only one return value is valid at a time!
const TCHAR* appUserName()
{
	static TCHAR Result[256]=TEXT("");
	if( !Result[0] )
	{
		struct passwd pw;
		struct passwd *rc = NULL;
		long Len = sysconf(_SC_GETPW_R_SIZE_MAX);
		if (Len <= 0)
		{
			Len = 1024;  // hopefully that covers it.
		}

		char *PwBuffer = new char[Len];
		if ((getpwuid_r(getuid(), &pw, PwBuffer, Len, &rc) != 0) || (rc == NULL))
		{
			appStrcpy(Result, ARRAY_COUNT(Result), TEXT("unknown"));
		}
		else
		{
			appStrncpy(Result, UTF8_TO_TCHAR(pw.pw_name), ARRAY_COUNT(Result));
		}
		delete[] PwBuffer;

		DWORD Size=ARRAY_COUNT(Result);
		TCHAR *c, *d;
		for( c=Result, d=Result; *c!=0; c++ )
		{
			if( appIsAlnum(*c) )
			{
				*d++ = *c;
			}
		}
		*d++ = 0;
	}
	return Result;
}

// shader dir relative to appBaseDir
const TCHAR* appShaderDir()
{
	static TCHAR Result[256] = TEXT("..") PATH_SEPARATOR TEXT("Engine") PATH_SEPARATOR TEXT("Shaders");
	return Result;
}

/**
 * Retrieve a environment variable from the system
 *
 * @param VariableName The name of the variable (ie "Path")
 * @param Result The string to copy the value of the variable into
 * @param ResultLength The size of the Result string
 */
void appGetEnvironmentVariable(const TCHAR* VariableName, TCHAR* Result, INT ResultLength)
{
    *Result = 0;
    const char *envr = getenv(TCHAR_TO_UTF8(VariableName));
    if (envr != NULL)
        appStrncpy(Result, UTF8_TO_TCHAR(envr), ResultLength);
}

/*-----------------------------------------------------------------------------
	App init/exit.
-----------------------------------------------------------------------------*/

//
// Platform specific initialization.
//
static void DoCPUID( int i, DWORD *A, DWORD *B, DWORD *C, DWORD *D )
{
    STUBBED("migrate from UT2-Code");
	*A=*B=*C=*D=0;
}

/** Original C- Runtime pure virtual call handler that is being called in the (highly likely) case of a double fault */
//_purecall_handler DefaultPureCallHandler;

/**
 * Our own pure virtual function call handler, set by appPlatformPreInit. Falls back
 * to using the default C- Runtime handler in case of double faulting.
 */
static void PureCallHandler()
{
	static INT AlreadyCalled = 0;
	appDebugBreak();
	if( AlreadyCalled )
	{
		// Call system handler if we're double faulting.
STUBBED("default pure call handler");
#if 0
		if( DefaultPureCallHandler )
			DefaultPureCallHandler();
#endif
	}
	else
	{
		AlreadyCalled = 1;
		if( GIsRunning )
		{
			appMsgf( AMT_OK, TEXT("Pure virtual function being called while application was running (GIsRunning == 1).") );
		}
		appErrorf(TEXT("Pure virtual function being called") );
	}
}

/** Does PC specific initialization of timing information */
void appInitTiming(void)
{
    // we use gettimeofday() instead of rdtsc, so it's 1000000 "cycles" per second on this faked CPU.
    GSecondsPerCycle = 1.0 / 1000000.0;
	GStartTime = appSeconds();
}


static pid_t mainPID;

void appPlatformPreInit()
{
	mainPID = getpid();

#if UNTHREADINGUNIX_ATOMIC_BY_MUTEXING
	pthread_mutex_init(&UnixAtomicMutex, NULL);
#endif

	STUBBED("Mac stuff here from UT2-Code");
#if 0
	// Check Windows version.
	OSVERSIONINFO Version;
	Version.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);
	GetVersionEx(&Version);
	GUnicodeOS = Version.dwPlatformId==VER_PLATFORM_WIN32_NT;

	DefaultPureCallHandler = _set_purecall_handler( PureCallHandler );
#endif
}


static void HandleChild(int Signal)
{
	int Status;
	pid_t pid;
	while( (pid=waitpid(-1, &Status, WNOHANG)) > 0 )
	{
		//ExitCodeMap->Set( pid, WEXITSTATUS(Status) );
	}
}

#if HAVE_EXECINFO_H

/** Appends formatted text to a buffer of a fixed size. */
static void UnixAppend( ANSICHAR* Out, SIZE_T OutSize, const ANSICHAR* Format, ... )
{
	const SIZE_T Used = strlen(Out);
	if( Used + 1 < OutSize )
	{
		va_list Args;
		va_start( Args, Format );
		vsnprintf( Out + Used, OutSize - Used, Format, Args );
		va_end( Args );
	}
}

/** A source path from the build as the part people know: from "Source/" on. */
static const ANSICHAR* UnixShortPath( const ANSICHAR* Path )
{
	const ANSICHAR* Source = strstr( Path, "/Source/" );
	return Source ? Source + 1 : Path;
}

/**
 * Describes program counters as text, a numbered line each: the function, the source file and the line, with the
 * functions inlined there. That is read from the executable's debug information by addr2line (binutils); without
 * debug information or without addr2line the line names the module and the offset in it, which addr2line turns
 * into the rest later ("addr2line -f -C -i -e <module> <offset>").
 *
 * @param FaultIndex	the entry that is where the program stopped; the others are where calls return to, and the
 *						line wanted is the call's
 */
static void UnixDescribeAddresses( void** Addresses, INT Count, INT FaultIndex, ANSICHAR* Out, SIZE_T OutSize )
{
	enum { MAX_FRAMES = 64 };
	Count = Min<INT>( Count, MAX_FRAMES );

	// The executable, and where it is loaded.
	static ANSICHAR ExePath[PATH_MAX];
	Dl_info ExeInfo;
	appMemzero( &ExeInfo, sizeof(ExeInfo) );
	dladdr( (void*)&UnixDescribeAddresses, &ExeInfo );
	const ssize_t ExePathLength = readlink( "/proc/self/exe", ExePath, sizeof(ExePath) - 1 );
	ExePath[Max<ssize_t>(ExePathLength,0)] = 0;
#if PLATFORM_ANDROID
	// (the program is Android's app_process: the engine is the library this code is in)
	if( ExeInfo.dli_fname )
	{
		snprintf( ExePath, sizeof(ExePath), "%s", ExeInfo.dli_fname );
	}
#endif

	// addr2line on the frames that are the executable's.
	static ANSICHAR Offsets[MAX_FRAMES][20];
	static ANSICHAR Symbolized[32768];
	const ANSICHAR* Arguments[MAX_FRAMES + 10];
	INT NumArguments = 0, NumOffsets = 0;
	Arguments[NumArguments++] = "addr2line";
	Arguments[NumArguments++] = "-a";
	Arguments[NumArguments++] = "-p";
	Arguments[NumArguments++] = "-f";
	Arguments[NumArguments++] = "-C";
	Arguments[NumArguments++] = "-i";
	Arguments[NumArguments++] = "-e";
	Arguments[NumArguments++] = ExePath;
	Dl_info Info[MAX_FRAMES];
	UBOOL bOfExe[MAX_FRAMES];
	for( INT Index=0; Index<Count; Index++ )
	{
		appMemzero( &Info[Index], sizeof(Info[Index]) );
		dladdr( Addresses[Index], &Info[Index] );
		bOfExe[Index] = ExeInfo.dli_fbase && Info[Index].dli_fbase == ExeInfo.dli_fbase;
		if( bOfExe[Index] )
		{
			const size_t Offset = (size_t)Addresses[Index] - (size_t)ExeInfo.dli_fbase - (Index == FaultIndex ? 0 : 1);
			snprintf( Offsets[NumOffsets], sizeof(Offsets[0]), "0x%zx", Offset );
			Arguments[NumArguments++] = Offsets[NumOffsets++];
		}
	}
	Arguments[NumArguments] = NULL;

	Symbolized[0] = 0;
	int Pipe[2];
	if( NumOffsets && ExePath[0] && pipe(Pipe) == 0 )
	{
		const pid_t Child = fork();
		if( Child == 0 )
		{
			dup2( Pipe[1], 1 );
			close( Pipe[0] );
			close( Pipe[1] );
			const int Null = open( "/dev/null", O_WRONLY );
			if( Null >= 0 )
			{
				dup2( Null, 2 );
			}
			execvp( "addr2line", (char* const*)Arguments );
			_exit( 127 );
		}
		close( Pipe[1] );
		if( Child > 0 )
		{
			size_t Length = 0;
			ssize_t Got;
			while( Length + 1 < sizeof(Symbolized) && (Got = read( Pipe[0], Symbolized + Length, sizeof(Symbolized) - 1 - Length )) > 0 )
			{
				Length += Got;
			}
			Symbolized[Length] = 0;
			int Status;
			waitpid( Child, &Status, 0 );
		}
		close( Pipe[0] );
	}

	// addr2line's text has, per address, a line "0x<offset>: <function> at <file>:<line>" and a line
	// " (inlined by) ..." for every function that one is inlined into.
	const ANSICHAR* Block = Symbolized;
	for( INT Index=0; Index<Count; Index++ )
	{
		const size_t ModuleOffset = Info[Index].dli_fbase ? (size_t)Addresses[Index] - (size_t)Info[Index].dli_fbase : (size_t)Addresses[Index];
		const ANSICHAR* Module = Info[Index].dli_fname ? Info[Index].dli_fname : "?";
		const ANSICHAR* ModuleName = strrchr( Module, '/' ) ? strrchr( Module, '/' ) + 1 : Module;
		UBOOL bDescribed = FALSE;
		if( bOfExe[Index] && Block && Block[0] == '0' && Block[1] == 'x' )
		{
			// this address's block: up to the next line that starts with "0x"
			const ANSICHAR* End = Block;
			UBOOL bFirstLine = TRUE;
			while( *End )
			{
				const ANSICHAR* LineEnd = strchr( End, '\n' );
				const size_t LineLength = LineEnd ? (size_t)(LineEnd - End) : strlen(End);
				if( !bFirstLine && End[0] == '0' && End[1] == 'x' )
				{
					break;
				}
				static ANSICHAR Line[1024];
				snprintf( Line, sizeof(Line), "%.*s", (int)Min<size_t>(LineLength,sizeof(Line)-1), End );
				// (the first line begins with the offset and a colon; a function without information is "?? ??:0")
				const ANSICHAR* Text = bFirstLine && strchr( Line, ':' ) ? strchr( Line, ':' ) + 2 : Line;
				if( bFirstLine )
				{
					bDescribed = strncmp( Text, "??", 2 ) != 0;
					if( bDescribed )
					{
						ANSICHAR* At = strstr( (ANSICHAR*)Text, " at " );
						if( At )
						{
							*At = 0;
							UnixAppend( Out, OutSize, "[%2i] %s\n         %s\n", Index + 1, Text, UnixShortPath(At + 4) );
						}
						else
						{
							UnixAppend( Out, OutSize, "[%2i] %s\n", Index + 1, Text );
						}
					}
				}
				else if( bDescribed )
				{
					ANSICHAR* At = strstr( (ANSICHAR*)Text, " at " );
					if( At )
					{
						*At = 0;
						UnixAppend( Out, OutSize, "    %s\n         %s\n", Text, UnixShortPath(At + 4) );
					}
					else
					{
						UnixAppend( Out, OutSize, "    %s\n", Text );
					}
				}
				bFirstLine = FALSE;
				End = LineEnd ? LineEnd + 1 : End + LineLength;
			}
			Block = End;
		}
		if( !bDescribed )
		{
			if( Info[Index].dli_sname )
			{
				UnixAppend( Out, OutSize, "[%2i] %s (%s+0x%zx)\n", Index + 1, Info[Index].dli_sname, ModuleName, ModuleOffset );
			}
			else
			{
				UnixAppend( Out, OutSize, "[%2i] %s+0x%zx\n", Index + 1, ModuleName, ModuleOffset );
			}
		}
	}
	if( NumOffsets && !Symbolized[0] )
	{
		UnixAppend( Out, OutSize, "(no function names: addr2line of binutils did not run. \"addr2line -f -C -i -e %s <offset>\" names an offset of %s.)\n", ExePath, strrchr(ExePath,'/') ? strrchr(ExePath,'/') + 1 : ExePath );
	}
}

/** Writes a report to the terminal and, line by line, to the log. */
static void UnixPrintReport( const ANSICHAR* Report )
{
	fprintf( stderr, "%s", Report );
	fflush( stderr );
	const ANSICHAR* Line = Report;
	while( *Line )
	{
		const ANSICHAR* LineEnd = strchr( Line, '\n' );
		const size_t Length = LineEnd ? (size_t)(LineEnd - Line) : strlen(Line);
		ANSICHAR Text[1024];
		snprintf( Text, sizeof(Text), "%.*s", (int)Min<size_t>(Length,sizeof(Text)-1), Line );
		debugf( TEXT("%s"), ANSI_TO_TCHAR(Text) );
		Line = LineEnd ? LineEnd + 1 : Line + Length;
	}
	if( GLog )
	{
		GLog->Flush();
	}
}

/** Where the program stopped and what it touched, from the signal's own information. */
static void* GSignalProgramCounter = NULL;
static void* GSignalFaultAddress = NULL;

/** The stack of the crash as plain addresses and how far its report got, for the report that did not finish. */
static void* GCrashAddresses[64];
static INT GCrashAddressCount = 0;
static const char* GCrashSignalText = "";
static volatile INT GCrashReportStage = 0;

/**
 * The crash report did not finish in time: a crash in a damaged heap leaves the allocator locked and the report
 * allocates. Writes the stack without names (nothing here allocates) and ends the program.
 */
static void HandleStuckReport( int )
{
	static const char Head[] = "\n=== Crash report (short: the full one did not finish, the heap is probably damaged) ===\n";
	static const char Tail[] = "(addr2line -f -C -i -e <module> <offset> names an entry)\n=== End of the crash report ===\n";
	static const char Late[] = "\nThe shutdown after the crash report did not finish: ending the program.\n";
	if( GCrashReportStage < 2 )
	{
		write( STDERR_FILENO, Head, sizeof(Head) - 1 );
		write( STDERR_FILENO, GCrashSignalText, strlen(GCrashSignalText) );
		// (the place and the address touched, in hexadecimal digits made here)
		char Where[64] = " at 0x00000000, touching 0x00000000\n";
		const PTRINT Values[2] = { (PTRINT)GSignalProgramCounter, (PTRINT)GSignalFaultAddress };
		static const INT Ends[2] = { 13, 34 };
		for( INT v=0; v<2; v++ )
		{
			for( INT Digit=0; Digit<8; Digit++ )
			{
				Where[Ends[v] - Digit] = "0123456789abcdef"[ ((DWORD)Values[v] >> (4 * Digit)) & 15 ];
			}
		}
		write( STDERR_FILENO, Where, strlen(Where) );
		backtrace_symbols_fd( GCrashAddresses, GCrashAddressCount, STDERR_FILENO );
		write( STDERR_FILENO, Tail, sizeof(Tail) - 1 );
	}
	else
	{
		write( STDERR_FILENO, Late, sizeof(Late) - 1 );
	}
	_exit(1);
}

#endif // HAVE_EXECINFO_H

static UBOOL bAlreadyAborting = FALSE;
static INT SignalExit = 0;
static INT SignalCritical = 0;

static void HandleSignal( int Signal )
{
	char* sig_text;
	switch (Signal)
	{
		case SIGHUP:
			sig_text = "Signal: SIGHUP [hangup]";
			SignalExit++;
			break;
		case SIGQUIT:
			sig_text = "Signal: SIGQUIT [quit]";
			SignalExit++;
			break;
		case SIGILL:
			sig_text = "Signal: SIGILL [illegal instruction]";
			SignalCritical++;
			break;
		case SIGTRAP:
			sig_text = "Signal: SIGTRAP [trap]";
			SignalCritical++;
			break;
		case SIGIOT:
			sig_text = "Signal: SIGIOT [iot trap]";
			SignalCritical++;
			break;
		case SIGBUS:
			sig_text = "Signal: SIGBUS [bus error]";
			SignalCritical++;
			break;
		case SIGFPE:
			sig_text = "Signal: SIGFPE [floating point exception]";
			SignalCritical++;
			break;
		case SIGSEGV:
			sig_text = "Signal: SIGSEGV [segmentation fault]";
			SignalCritical++;
			break;
		case SIGTERM:
			sig_text = "Signal: SIGTERM [terminate]";
			SignalExit++;
			break;
		case SIGINT:  // must have gone through HandleInterrupt previously.
			sig_text = "Signal: SIGINT [interrupt]";
			SignalCritical++;
			break;
		default:
			sig_text = "Signal: UNKNOWN SIGNAL [%i]";
			SignalCritical++;
			break;
	}

	// One request to end often arrives more than once (the process's own signal, then its group's): a repeat within
	// a few seconds of the first is the same request, not somebody insisting.
	static time_t FirstExitSignalTime = 0;
	if ( SignalCritical == 0 && SignalExit > 0 )
	{
		const time_t Now = time(NULL);
		if ( SignalExit == 1 )
		{
			FirstExitSignalTime = Now;
		}
		else if ( Now - FirstExitSignalTime <= 5 )
		{
			SignalExit = 1;
			if ( GIsRequestingExit )
			{
				return;
			}
		}
	}

	if ( (SignalCritical > 0) || (SignalExit > 1) )
	{
		if (!bAlreadyAborting)
		{
			// Avoid calling appExit again.
			bAlreadyAborting = TRUE;

			printf( "%s\n", sig_text );
			printf( "Aborting.\n\n" );

			#if HAVE_EXECINFO_H
				// The report: what stopped the program and where, then the stack of the thread it stopped in,
				// from the place it stopped (the handler's own frames left out). On the terminal and in the log.
				static ANSICHAR Report[49152];
				// (a report that cannot finish is replaced by the short one after a minute)
				GCrashSignalText = sig_text;
				GCrashReportStage = 1;
				signal( SIGALRM, HandleStuckReport );
				alarm( 60 );
				void *aTrace[64];
				int size = backtrace(aTrace, ARRAY_COUNT(aTrace));
				INT FaultIndex = INDEX_NONE;
				for (int i = 0; i < size; i++)
				{
					if (GSignalProgramCounter && aTrace[i] == GSignalProgramCounter)
					{
						FaultIndex = i;
						break;
					}
				}
				const INT Skip = FaultIndex != INDEX_NONE ? FaultIndex : Min(2,size);
				GCrashAddressCount = size - Skip;
				memcpy( GCrashAddresses, aTrace + Skip, GCrashAddressCount * sizeof(void*) );
				Report[0] = 0;
				UnixAppend( Report, sizeof(Report), "\n=== Crash report ===\n%s", sig_text );
				if( GSignalProgramCounter )
				{
					UnixAppend( Report, sizeof(Report), ", touching address %p", GSignalFaultAddress );
				}
				UnixAppend( Report, sizeof(Report), "\nThread: %s\n", (GIsGameThreadIdInitialized && appGetCurrentThreadId() == GGameThreadId) ? "the game thread" : "not the game thread (rendering, loading, audio or a worker)" );
				UnixAppend( Report, sizeof(Report), "Engine version %i, command line: %s\n", GEngineVersion, TCHAR_TO_UTF8(appCmdLine()) );
				UnixAppend( Report, sizeof(Report), "Stack, innermost first%s:\n", FaultIndex != INDEX_NONE ? "" : " (the place it stopped is not known: the first entries may be the handler's)" );
				UnixDescribeAddresses( aTrace + Skip, size - Skip, FaultIndex != INDEX_NONE ? 0 : INDEX_NONE, Report, sizeof(Report) );
				UnixAppend( Report, sizeof(Report), "=== End of the crash report (it is in the log too, after what the game logged before) ===\n" );
				UnixPrintReport( Report );
				GCrashReportStage = 2;
				alarm( 30 );
			#endif

			appExit();
		}
		// (at once: the destructors of globals would report what the crashed run did not release as another error)
		fflush( NULL );
		_exit(1);
	}
	if ( SignalExit == 1 )
	{
		printf("%s\n", sig_text);
		printf("Requesting Exit.\n");
		appRequestExit( 0 );
	}
}


#if HAVE_EXECINFO_H
/** A signal that stops the program: keeps where it stopped and what it touched for the report. */
static void HandleSignalWithInfo( int Signal, siginfo_t* Info, void* Context )
{
	GSignalFaultAddress = Info ? Info->si_addr : NULL;
#if defined(__i386__)
	GSignalProgramCounter = Context ? (void*)((ucontext_t*)Context)->uc_mcontext.gregs[REG_EIP] : NULL;
#elif defined(__x86_64__)
	GSignalProgramCounter = Context ? (void*)((ucontext_t*)Context)->uc_mcontext.gregs[REG_RIP] : NULL;
#elif defined(__aarch64__)
	GSignalProgramCounter = Context ? (void*)((ucontext_t*)Context)->uc_mcontext.pc : NULL;
#elif defined(__arm__)
	GSignalProgramCounter = Context ? (void*)((ucontext_t*)Context)->uc_mcontext.arm_pc : NULL;
#endif
	HandleSignal( Signal );
}
#endif

#if PLATFORM_ANDROID
/**
 * A function whose stack protector finds its frame overwritten calls this. The C library's own one aborts, which
 * under the emulator's ARM translation goes to the system's crash dumper (it shows the translator's frames) and not to
 * HandleSignal: this one, hidden in the engine's library so that the engine's code calls it, reports as a crash does,
 * with the stack of the function that found it.
 */
extern "C" __attribute__((visibility("hidden"), noreturn)) void __stack_chk_fail()
{
	static const char Message[] = "Stack corruption detected: a function's stack protector found its frame overwritten\n";
	if( write( STDERR_FILENO, Message, sizeof(Message) - 1 ) < 0 )
	{
	}
	HandleSignal( SIGABRT );
	_exit(1);
}
#endif

// special case for CTRL-C.  --ryan.
static void HandleInterrupt( int Signal )
{
	check(Signal == SIGINT);

	if (getpid() == mainPID)
	{
		static UBOOL bAlreadyTriggered = FALSE;

		if (bAlreadyTriggered)
		{
			// User is mashing CTRL-C, or appRequestExit() work is deadlocked.
			// Pass SIGINT to our standard interrupt handler for panic crash.
			HandleSignal(Signal);
		}

		bAlreadyTriggered = TRUE;

		if (GIsRunning)   // already in main loop.
		{
			// let the engine try to shut down cleanly.
			debugf(TEXT("CTRL-C has been pressed.\n"));
			appRequestExit(0);
		}

		else
		{
			// Need to force an immediate termination with _exit(),
			//  since things with static destructors may not be initialized
			//  yet! Otherwise, this could cause a confusing segfault in
			//  the normal exit() processing. Please note that calling
			//  appRequestExit(1) will result in a normal exit() call.
			printf("CTRL-C outside main loop ... forcing immediate exit.\n");
			_exit(42);  // all threads should die.
		}
	}
}


static void InitializeUnixSignalHandlers()
{
	struct sigaction SigAction;

	// Only try once.
	INT DefaultFlag			= SA_RESETHAND;

#if HAVE_EXECINFO_H
	// (the first backtrace loads the unwinder's library, which allocates: done here, not inside a crash)
	void* FirstTrace[2];
	backtrace( FirstTrace, ARRAY_COUNT(FirstTrace) );
	SigAction.sa_sigaction	= HandleSignalWithInfo;
	SigAction.sa_flags		= DefaultFlag | SA_SIGINFO;
#else
	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
#endif
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGSEGV, &SigAction, 0 );

#if HAVE_EXECINFO_H
	SigAction.sa_sigaction	= HandleSignalWithInfo;
	SigAction.sa_flags		= DefaultFlag | SA_SIGINFO;
#else
	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
#endif
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGILL, &SigAction, 0 );

	// Try multiple times.
	DefaultFlag				= 0;

	SigAction.sa_handler	= HandleChild;
	SigAction.sa_flags		= 0;
	sigemptyset( &SigAction.sa_mask );
	sigaction(SIGCHLD, &SigAction, 0);

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGHUP, &SigAction, 0 );

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGQUIT, &SigAction, 0 );

#if HAVE_EXECINFO_H
	SigAction.sa_sigaction	= HandleSignalWithInfo;
	SigAction.sa_flags		= DefaultFlag | SA_SIGINFO;
#else
	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
#endif
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGTRAP, &SigAction, 0 );

#if HAVE_EXECINFO_H
	SigAction.sa_sigaction	= HandleSignalWithInfo;
	SigAction.sa_flags		= DefaultFlag | SA_SIGINFO;
#else
	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
#endif
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGIOT, &SigAction, 0 );

#if HAVE_EXECINFO_H
	SigAction.sa_sigaction	= HandleSignalWithInfo;
	SigAction.sa_flags		= DefaultFlag | SA_SIGINFO;
#else
	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
#endif
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGBUS, &SigAction, 0 );

#if HAVE_EXECINFO_H
	SigAction.sa_sigaction	= HandleSignalWithInfo;
	SigAction.sa_flags		= DefaultFlag | SA_SIGINFO;
#else
	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
#endif
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGFPE, &SigAction, 0 );

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGTERM, &SigAction, 0 );

	SigAction.sa_handler	= HandleInterrupt;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGINT, &SigAction, 0 );

	signal( SIGPIPE, SIG_IGN );
}


static void IncreaseUnixResourceLimits()
{
	// attempt to change max file handles for this process...
	const INT DesiredFileHandles = 1024;
	struct rlimit ResourceLimits;
	if (getrlimit(RLIMIT_NOFILE, &ResourceLimits) != -1)
	{
		debugf(NAME_Init, TEXT("File handle limit is soft=(%d), hard=(%d)."), (int) ResourceLimits.rlim_cur, (int) ResourceLimits.rlim_max);
	}
	else
	{
		ResourceLimits.rlim_cur = DesiredFileHandles; // wing it.
		ResourceLimits.rlim_max = RLIM_INFINITY;
	}

	if ( ((ResourceLimits.rlim_cur != RLIM_INFINITY) && (ResourceLimits.rlim_cur < DesiredFileHandles)) ||
	     ((ResourceLimits.rlim_max != RLIM_INFINITY) && (ResourceLimits.rlim_max < DesiredFileHandles)) )
	{
		UBOOL Changed = FALSE;
		if ((ResourceLimits.rlim_cur != RLIM_INFINITY) && (ResourceLimits.rlim_cur < DesiredFileHandles))
		{
			ResourceLimits.rlim_cur = DesiredFileHandles;
		}
		if ((ResourceLimits.rlim_max != RLIM_INFINITY) && (ResourceLimits.rlim_max < DesiredFileHandles))
		{
			ResourceLimits.rlim_max = RLIM_INFINITY;
		}

		Changed = (setrlimit(RLIMIT_NOFILE, &ResourceLimits) != -1);
		if (!Changed)
		{
			debugf(NAME_Init, TEXT("Failed to set open file limit to %d, %d."), (int) ResourceLimits.rlim_cur, (int) ResourceLimits.rlim_max);
			ResourceLimits.rlim_max = DesiredFileHandles;
			Changed = (setrlimit(RLIMIT_NOFILE, &ResourceLimits) != -1);
			if (!Changed)
			{
				debugf(NAME_Init, TEXT("Failed to set open file limit to %d, %d."), (int) ResourceLimits.rlim_cur, (int) ResourceLimits.rlim_max);
			}
		}

		if (Changed)
		{
			getrlimit(RLIMIT_NOFILE, &ResourceLimits);
			debugf(NAME_Init, TEXT("Changed file handle limit to soft=(%d), hard=(%d)."), (int) ResourceLimits.rlim_cur, (int) ResourceLimits.rlim_max);
		}
	}
}


void appPlatformInit()
{
	InitializeUnixSignalHandlers();
	IncreaseUnixResourceLimits();

	// Randomize.
	if( GIsBenchmarking )
	{
		srand( 0 );
	}
	else
	{
		srand( (unsigned)time( NULL ) );
	}

	// Set granularity of sleep and such to 1 ms.
	//timeBeginPeriod( 1 );

	// Identity.
	debugf( NAME_Init, TEXT("Computer: %s"), appComputerName() );
	debugf( NAME_Init, TEXT("User: %s"), appUserName() );

	// Get CPU info.
#if PLATFORM_MACOSX
	int SysCtlId[2] = { CTL_HW, HW_NCPU };
	int CpuCount = 1;
	size_t CpuCountSize = sizeof (CpuCount);
	if (sysctl(SysCtlId, ARRAY_COUNT(SysCtlId), &CpuCount, &CpuCountSize, NULL, 0) == -1)
	{
		debugf( NAME_Init, TEXT("Failed to obtain number of CPUs: %s"), UTF8_TO_TCHAR(strerror(errno)) );
		CpuCount = 1;
	}
	GNumHardwareThreads = CpuCount;
#elif PLATFORM_LINUX
	int CpuCount = sysconf(_SC_NPROCESSORS_CONF);
	if (CpuCount == -1)
	{
		debugf( NAME_Init, TEXT("Failed to obtain number of CPUs: %s"), UTF8_TO_TCHAR(strerror(errno)) );
		CpuCount = 1;
	}
	GNumHardwareThreads = CpuCount;
#elif PLATFORM_WEB
	// A thread is a worker there, taken from a pool that is sized when the program is linked: the engine is
	// told of two processors whatever the machine has, so it does not ask for a thread per core.
	GNumHardwareThreads = Clamp<INT>( sysconf(_SC_NPROCESSORS_ONLN), 1, 2 );
#else
#	error Please define your platform.
	GNumHardwareThreads = 1;
#endif

#if ASM_X86
	// Check processor version with CPUID.
	DWORD A=0, B=0, C=0, D=0;
	DoCPUID(0,&A,&B,&C,&D);
	TCHAR Brand[13];
	Brand[ 0] = (ANSICHAR)(B);
	Brand[ 1] = (ANSICHAR)(B>>8);
	Brand[ 2] = (ANSICHAR)(B>>16);
	Brand[ 3] = (ANSICHAR)(B>>24);
	Brand[ 4] = (ANSICHAR)(D);
	Brand[ 5] = (ANSICHAR)(D>>8);
	Brand[ 6] = (ANSICHAR)(D>>16);
	Brand[ 7] = (ANSICHAR)(D>>24);
	Brand[ 8] = (ANSICHAR)(C);
	Brand[ 9] = (ANSICHAR)(C>>8);
	Brand[10] = (ANSICHAR)(C>>16);
	Brand[11] = (ANSICHAR)(C>>24);
	Brand[12] = (ANSICHAR)(0);
	DoCPUID( 1, &A, &B, &C, &D );
	if( !(D & 0x02000000) )
	{
		appErrorf(TEXT("Engine requires processor with SSE support"));
	}
	// Print features.
	debugf( NAME_Init, TEXT("CPU Detected: %s"), Brand );
#endif

	// Timer resolution.
	//debugf( NAME_Init, TEXT("High frequency timer resolution =%f MHz"), 0.000001 / GSecondsPerCycle );

STUBBED("Memory status");
#if 0
	// Get memory.
	MEMORYSTATUS M;
	GlobalMemoryStatus(&M);
	debugf( NAME_Init, TEXT("Memory total: Phys=%iK Pagef=%iK Virt=%iK"), M.dwTotalPhys/1024, M.dwTotalPageFile/1024, M.dwTotalVirtual/1024 );

#if STATS
	// set our max physical memory available
	GStatManager.SetAvailableMemory(MCR_Physical, M.dwTotalPhys);
#endif
#endif
}

void appPlatformPostInit()
{
}

void appShowGameWindow()
{
	STUBBED("show game window");
}

/*-----------------------------------------------------------------------------
	Stack walking.
-----------------------------------------------------------------------------*/

/**
 * Capture a stack backtrace and optionally use the passed in exception pointers.
 *
 * @param	BackTrace			[out] Pointer to array to take backtrace
 * @param	MaxDepth			Entries in BackTrace array
 * @param	Context				Optional thread context information
 */
void appCaptureStackBackTrace( DWORD64* BackTrace, DWORD MaxDepth, CONTEXT* Context )
{
#if HAVE_EXECINFO_H
	void* Addresses[128];
	const INT Count = backtrace( Addresses, Min<INT>(MaxDepth,ARRAY_COUNT(Addresses)) );
	for( DWORD Index=0; Index<MaxDepth; Index++ )
	{
		BackTrace[Index] = (INT)Index < Count ? (DWORD64)(size_t)Addresses[Index] : 0;
	}
#else
    STUBBED("backtrace");   // !!! FIXME: glibc can hook us up here.
#endif
}


/**
 * Walks the stack and appends the human readable string to the passed in one.
 * @warning: The code assumes that HumanReadableString is large enough to contain the information.
 *
 * @param	HumanReadableString	String to concatenate information with
 * @param	IgnoreCount			Number of stack entries to ignore (some are guaranteed to be in the stack walking code)
 * @param	Context				Optional thread context information
 */ 
void appStackWalkAndDump( ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize, INT IgnoreCount, CONTEXT* Context )
{
#if HAVE_EXECINFO_H
	// The callers' counts are Windows': there the capture itself is two frames, here it is this function alone.
	void* Addresses[64];
	const INT Count = backtrace( Addresses, ARRAY_COUNT(Addresses) );
	const INT Skip = Min<INT>( Max<INT>( IgnoreCount - 1, 1 ), Count );
	UnixDescribeAddresses( Addresses + Skip, Count - Skip, INDEX_NONE, HumanReadableString, HumanReadableStringSize );
#else
    STUBBED("backtrace");   // !!! FIXME: glibc can hook us up here.
#endif
}


/**
 * Dump current function call stack to log file.
 */
// !!! FIXME: this shouldn't be in UnUnix/UnVcWin32.cpp...
void appDumpCallStackToLog(INT IgnoreCount/* =2 */)
{
	// Initialize stack walking... loads up symbol information.
	appInitStackWalking();

	// Capture C++ callstack
	#define MAX_DEPTH 100
	QWORD FullBackTrace[MAX_DEPTH];
	memset( FullBackTrace, 0, sizeof(FullBackTrace) );
	appCaptureStackBackTrace( FullBackTrace, MAX_DEPTH );
	FString CallStackString;

	// Iterate over all addresses in the callstack to look up symbol name. Skipping IgnoreCount first entries.
	for( INT AddressIndex=IgnoreCount; AddressIndex<ARRAY_COUNT(FullBackTrace) && FullBackTrace[AddressIndex]; AddressIndex++ )
	{
		ANSICHAR AddressInformation[512];
		AddressInformation[0] = 0;
		appProgramCounterToHumanReadableString( FullBackTrace[AddressIndex], AddressInformation, ARRAY_COUNT(AddressInformation)-1, VF_DISPLAY_FILENAME );
		CallStackString = CallStackString + TEXT("\t") + FString(AddressInformation) + TEXT("\r\n");
	}

	// Finally log callstack
	debugf(TEXT("%s \r\n\r\n"),*CallStackString);
}


/**
 * Converts the passed in program counter address to a human readable string and appends it to the passed in one.
 * @warning: The code assumes that HumanReadableString is large enough to contain the information.
 *
 * @param	ProgramCounter			Address to look symbol information up for
 * @param	HumanReadableString		String to concatenate information with
 * @param	VerbosityFlags			Bit field of requested data for output.
 */ 
void appProgramCounterToHumanReadableString( QWORD ProgramCounter, ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize, EVerbosityFlags VerbosityFlags )
{
#if HAVE_EXECINFO_H
	// The module and the offset in it, and the function's name where the module exports it: cheap enough to be
	// asked for often (the memory tracker does). appStackWalkAndDump has files and lines.
	Dl_info Info;
	appMemzero( &Info, sizeof(Info) );
	dladdr( (void*)(size_t)ProgramCounter, &Info );
	const ANSICHAR* Module = Info.dli_fname ? Info.dli_fname : "?";
	const ANSICHAR* ModuleName = strrchr( Module, '/' ) ? strrchr( Module, '/' ) + 1 : Module;
	const size_t Offset = Info.dli_fbase ? (size_t)ProgramCounter - (size_t)Info.dli_fbase : (size_t)ProgramCounter;
	UnixAppend( HumanReadableString, HumanReadableStringSize, "%s%s%s+0x%zx", Info.dli_sname ? Info.dli_sname : "", Info.dli_sname ? " " : "", ModuleName, Offset );
#else
    STUBBED("program counter");   // !!! FIXME: glibc can hook us up here.
#endif
}

/**
 * Initializes the symbol engine if needed.
 */ 
UBOOL appInitStackWalking()
{
#if HAVE_EXECINFO_H
	// (nothing to load: the stack is walked by the C library, names come from the executable when asked for)
	return 1;
#else
    STUBBED("backtrace");   // !!! FIXME: glibc can hook us up here.
	return 0;
#endif
}

/** Returns the language setting that is configured for the platform */
FString appGetLanguageExt(void)
{
	FString Temp;
	GConfig->GetString( TEXT("Engine.Engine"), TEXT("Language"), Temp, GEngineIni );
	if (Temp.Len() == 0)
	{
		Temp = TEXT("INT");
	}
	return Temp;
}


/*-----------------------------------------------------------------------------
	SHA-1 functions.
-----------------------------------------------------------------------------*/

/**
 * Gets the stored SHA hash from the platform, if it exists. This function
 * must be able to be called from any thread.
 *
 * @param Pathname Pathname to the file to get the SHA for
 * @param Hash 20 byte array that receives the hash
 *
 * @return TRUE if the hash was found, FALSE otherwise
 */
UBOOL appGetFileSHAHash(const TCHAR* Pathname, BYTE Hash[20])
{
	return FALSE;
}

/**
 * Callback that is called if the asynchronous SHA verification fails
 * This will be called from a pooled thread.
 *
 * @param FailedPathname Pathname of file that failed to verify
 * @param bFailedDueToMissingHash TRUE if the reason for the failure was that the hash was missing, and that was set as being an error condition
 */
void appOnFailSHAVerification(const TCHAR* FailedPathname, UBOOL bFailedDueToMissingHash)
{
	// as on Windows: an error only in a build that verifies hashes
#if USE_HASHES_SHA && !DISABLE_AUTHENTICATION_FOR_DEV
	appErrorf(TEXT("SHA Verification failed for '%s'. Reason: %s"), 
		FailedPathname ? FailedPathname : TEXT("Unknown file"),
		bFailedDueToMissingHash ? TEXT("Missing hash") : TEXT("Bad hash"));
#else
	debugfSuppressed(NAME_DevSHA, TEXT("SHA Verification failed for '%s'. Reason: %s"), 
		FailedPathname ? FailedPathname : TEXT("Unknown file"),
		bFailedDueToMissingHash ? TEXT("Missing hash") : TEXT("Bad hash"));
#endif
}

/** 
 * This will update the passed in FMemoryChartEntry with the platform specific data
 *
 * @param FMemoryChartEntry the struct to fill in
 **/
void appUpdateMemoryChartStats( struct FMemoryChartEntry& MemoryEntry )
{
	// !!! FIXME
	//@todo fill in these values

	// set the memory chart data
	MemoryEntry.GPUMemUsed = 0;

	MemoryEntry.NumAllocations = 0;
	MemoryEntry.AllocationOverhead = 0;
	MemoryEntry.AllignmentWaste = 0;
}

UBOOL appEncryptBuffer(const BYTE* SrcBuffer,const DWORD SrcLen,BYTE* DestBuffer,DWORD& DestLen)
{
    STUBBED("encryption code");
    return FALSE;
}

UBOOL appDecryptBuffer(const BYTE* SrcBuffer,const DWORD SrcLen,BYTE* DestBuffer,DWORD& DestLen)
{
    STUBBED("decryption code");
    return FALSE;
}


// (appRand's state: Microsoft's library starts every thread's at 1)
thread_local DWORD GAppRandState = 1;

// SpeedTree's rand and srand (Thirdparty/SpeedTree/msvcrand.c): on Windows they are the same library's as appRand,
// one stream for each thread, so a tree's seed and draws move the game's stream there, and here too.
extern "C" int UT3SpeedTreeRand() { return appRand(); }
extern "C" void UT3SpeedTreeSrand( unsigned int Seed ) { appRandInit( (INT)Seed ); }

// Detecting a debugger under Mac OS X is compliments of Technical Q&A QA1361:
//   http://developer.apple.com/qa/qa2004/qa1361.html

#if PLATFORM_MACOSX && _DEBUG
INT GDebuggerIsPresent = -1;
UBOOL appMacIsDebuggerPresent()
{
	// we only check this the first time. The below code will actually
	//  handle debuggers attached after the program starts, but I don't
	//  want the overhead for every call. Set GDebuggerIsPresent in gdb
	//  if you want to redetect after attaching.
	if (GDebuggerIsPresent == -1)  // must detect?
	{
		GDebuggerIsPresent = 0;

		int junk;
		int mib[4];
		struct kinfo_proc info;
		size_t size;

		// Initialize the flags so that, if sysctl fails for some bizarre
		// reason, we get a predictable result.

		info.kp_proc.p_flag = 0;

		// Initialize mib, which tells sysctl the info we want, in this case
		// we're looking for information about a specific process ID.

		mib[0] = CTL_KERN;
		mib[1] = KERN_PROC;
		mib[2] = KERN_PROC_PID;
		mib[3] = getpid();

		// Call sysctl.
		size = sizeof(info);
		junk = sysctl(mib, sizeof(mib) / sizeof(*mib), &info, &size, NULL, 0);
		if (junk == 0)
		{
			// We're being debugged if the P_TRACED flag is set.
			GDebuggerIsPresent = ( (info.kp_proc.p_flag & P_TRACED) != 0 ) ? 1 : 0;
		}
	}

	return GDebuggerIsPresent == 1;
}
#endif  // PLATFORM_MACOSX

#endif

