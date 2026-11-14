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
#include <execinfo.h>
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
}

/** Sends a message to a remote tool. */
void appSendNotificationString( const ANSICHAR *Message )
{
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
		exit(1);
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
void appClipboardCopy( const TCHAR* Str )
{
    STUBBED("write me");  // !!! FIXME
}

//
// Paste text from clipboard.
//
FString appClipboardPaste()
{
	FString Result;
    STUBBED("write me");  // !!! FIXME
	return Result;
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
		debugf(TempStr);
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
			warnf(TempStr);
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
		appErrorf(TempStr);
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
		if (gethostname(buf, sizeof (buf)) != -1)
			strcpy(buf, "unknown");  // !!! FIXME: not sure that's right.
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
				void *aTrace[64];
				char **tString;
				int size = backtrace(aTrace, ARRAY_COUNT(aTrace));
				tString = backtrace_symbols(aTrace, size);
				debugf(TEXT("\nDeveloper Backtrace:"));
				for (int i = 0; i < size; i++)
					debugf(TEXT("[%2.i]  %s"), i+1, ANSI_TO_TCHAR(tString[i]));
				GLog->Flush();
				printf( "\nCrash information will be saved to your logfile.\n" );
			#endif

			appExit();
		}
		exit(1);
	}
	if ( SignalExit == 1 )
	{
		printf("%s\n", sig_text);
		printf("Requesting Exit.\n");
		appRequestExit( 0 );
	}
}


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

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGSEGV, &SigAction, 0 );

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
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

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGTRAP, &SigAction, 0 );

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGIOT, &SigAction, 0 );

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
	sigemptyset( &SigAction.sa_mask );
	sigaction( SIGBUS, &SigAction, 0 );

	SigAction.sa_handler	= HandleSignal;
	SigAction.sa_flags		= DefaultFlag;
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
    STUBBED("backtrace");   // !!! FIXME: glibc can hook us up here.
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
    STUBBED("backtrace");   // !!! FIXME: glibc can hook us up here.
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
    STUBBED("program counter");   // !!! FIXME: glibc can hook us up here.
}

/**
 * Initializes the symbol engine if needed.
 */ 
UBOOL appInitStackWalking()
{
    STUBBED("backtrace");   // !!! FIXME: glibc can hook us up here.
	return 0;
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

