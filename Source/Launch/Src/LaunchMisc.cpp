/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "LaunchPrivate.h"
#if UT3_WITH_UNREALED
#include "PropertyWindowManager.h"
#if UT3_WX3
#include <wx/evtloop.h>
#endif
#endif
#if _WINDOWS
#include <ErrorRep.h>

#pragma comment(lib, "Faultrep.lib")
#endif

#if _WINDOWS

//
// Minidump support/ exception handling.
//

#pragma pack(push,8)
#include <DbgHelp.h>
#pragma pack(pop)

TCHAR MiniDumpFilenameW[1024] = TEXT("");
char  MiniDumpFilenameA[1024] = "";			// We can't use alloca before writing out minidump so we avoid the TCHAR_TO_ANSI macro

INT CreateMiniDump( LPEXCEPTION_POINTERS ExceptionInfo )
{
	// Try to create file for minidump.
	HANDLE FileHandle	= TCHAR_CALL_OS( 
		CreateFileW( MiniDumpFilenameW, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL ), 
		CreateFileA( MiniDumpFilenameA, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL ) 
		);

	// Write a minidump.
	if( FileHandle != INVALID_HANDLE_VALUE )
	{
		MINIDUMP_EXCEPTION_INFORMATION DumpExceptionInfo;

		DumpExceptionInfo.ThreadId			= GetCurrentThreadId();
		DumpExceptionInfo.ExceptionPointers	= ExceptionInfo;
		DumpExceptionInfo.ClientPointers	= true;

		MiniDumpWriteDump( GetCurrentProcess(), GetCurrentProcessId(), FileHandle, MiniDumpNormal, &DumpExceptionInfo, NULL, NULL );
		CloseHandle( FileHandle );
	}

	const SIZE_T StackTraceSize = 65535;
	ANSICHAR* StackTrace = (ANSICHAR*) appSystemMalloc( StackTraceSize );
	StackTrace[0] = 0;
	// Walk the stack and dump it to the allocated memory.
	appStackWalkAndDump( StackTrace, StackTraceSize, 0, ExceptionInfo->ContextRecord );
	appStrncat( GErrorHist, ANSI_TO_TCHAR(StackTrace), ARRAY_COUNT(GErrorHist) - 1 );
	appSystemFree( StackTrace );

#if SHIPPING_PC_GAME 
	DWORD dwOpt = 0;
	EFaultRepRetVal repret = ReportFault( ExceptionInfo, dwOpt);
#endif

	return EXCEPTION_EXECUTE_HANDLER;
}

#endif // _WINDOWS

#if UT3_WITH_UNREALED

#if !_WINDOWS
// (UnrealEd's Utils.cpp and WxPortable.cpp)
extern void appShowSplash( const TCHAR* SplashName );
extern void appHideSplash();
extern void appInitWxPortable();
#endif

//
//	WxLaunchApp implementation.
//

/**
 * Gets called on initialization from within wxEntry.	
 */
bool WxLaunchApp::OnInit()
{
	wxApp::OnInit();

	if( ParseParam(appCmdLine(),TEXT("NOSPLASH")) != TRUE )
	{
		FString SplashPath;
		// make sure a splash was found
		if (appGetSplashPath(GIsEditor ? TEXT("PC\\EdSplash.bmp") : TEXT("PC\\Splash.bmp"), SplashPath) == TRUE)
		{
			appShowSplash( *SplashPath );
		}
	}

#if !_WINDOWS
	// The toolkit's part of the client's child viewports.
	appInitWxPortable();
#endif

	// Initialize XML resources
	wxXmlResource::Get()->InitAllHandlers();
	verify( wxXmlResource::Get()->Load( TEXT("wxRC/UnrealEd*.xrc") ) );

	INT ErrorLevel = GEngineLoop.Init();
	if ( ErrorLevel )
	{
		appHideSplash( );
		return 0;
	}

	// Init subsystems
	InitPropertySubSystem();

	if ( !GIsEditor )
	{
		appHideSplash( );
	}

	return 1;
}

/** 
 * Gets called after leaving main loop before wxWindows is shut down.
 */
int WxLaunchApp::OnExit()
{
	return wxApp::OnExit();
}

/**
 * Performs any required cleanup in the case of a fatal error.
 */
void WxLaunchApp::ShutdownAfterError()
{
}

/**
 * Callback from wxWindows main loop to signal that we should tick the engine.
 */
void WxLaunchApp::TickUnreal()
{
#if STATS
	GFPSCounter.Update(appSeconds());
#endif
	if( !GIsRequestingExit )
	{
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

#if UT3_WX3
/**
 * The main loop, as Epic's loop in its wxWidgets 2.8 runs it: a frame of the engine and the toolkit's idle work
 * while no event waits, then the events.
 */
int WxLaunchApp::OnRun()
{
	wxEventLoop Loop;
	wxEventLoopActivator Activate( &Loop );
	bExitMainLoop = FALSE;
	while( !GIsRequestingExit )
	{
		do
		{
			TickUnreal();
			ProcessPendingEvents();
			ProcessIdle();
		} while( !Loop.Pending() && !GIsRequestingExit && !bExitMainLoop );

		while( Loop.Pending() )
		{
			Loop.Dispatch();
		}
		if( bExitMainLoop )
		{
			GIsRequestingExit = TRUE;
		}
	}
	return 0;
}

void WxLaunchApp::ExitMainLoop()
{
	bExitMainLoop = TRUE;
}

#if PLATFORM_WEB
#include <emscripten.h>

/**
 * One turn of the main loop above, for a page, where the engine's thread goes back to the browser after every frame:
 * a frame of the engine, then the toolkit's events (the page's input reaches this thread between frames), its
 * painting and its idle work, as the toolkit's own loop does them in a page (ProcessEvents, src/wasm/evtloop.cpp).
 */
UBOOL WxLaunchApp::WebFrame()
{
	static wxEventLoop* Loop = NULL;
	if( Loop == NULL )
	{
		bExitMainLoop = FALSE;
		Loop = new wxEventLoop;
		wxEventLoopBase::SetActive( Loop );
		// (the editor's frame is the main window, which the toolkit fits to the page; it does not name it itself)
		if( GIsEditor && GApp && GApp->EditorFrame )
		{
			SetTopWindow( GApp->EditorFrame );
		}
		// (the page is the screen: the toolkit hears its size as it hears every later one, ResizeCallback)
		const int Width = MAIN_THREAD_EM_ASM_INT({ return window.innerWidth; });
		const int Height = MAIN_THREAD_EM_ASM_INT({ return window.innerHeight; });
		wxSizeEvent PageSize( wxSize( Width, Height ) );
		HandleSizeEvent( PageSize );
	}
	if( GIsRequestingExit || bExitMainLoop )
	{
		return FALSE;
	}
	// (the editor's frame fills the page whatever size it was saved with; another window, a floating browser saved
	// at a place of a desktop, is brought into the page with its title bar)
	const wxSize Page = wxGetDisplaySize();
	if( GetTopWindow() && GetTopWindow()->GetSize() != Page )
	{
		GetTopWindow()->SetSize( 0, 0, Page.x, Page.y );
		GetTopWindow()->Refresh();
	}
	// (the windows already placed; one that is gone is forgotten)
	static TArray<wxWindow*> PlacedWindows;
	for( INT Index = PlacedWindows.Num() - 1; Index >= 0; Index-- )
	{
		if( !wxTopLevelWindows.Find( PlacedWindows(Index) ) )
		{
			PlacedWindows.Remove( Index );
		}
	}
	for( wxWindowList::compatibility_iterator Node = wxTopLevelWindows.GetFirst(); Node; Node = Node->GetNext() )
	{
		wxWindow* Window = Node->GetData();
		if( Window == GetTopWindow() || !Window->IsShown() )
		{
			continue;
		}
		const wxRect Was = Window->GetRect();
		// (a frame or a dialog has a title bar to be moved by; menus and other pop-ups are top-level windows of the
		// toolkit too, and stay where they open)
		const UBOOL bMovable = wxDynamicCast( Window, wxTopLevelWindow ) != NULL;
		const UBOOL bFirst = PlacedWindows.FindItemIndex( Window ) == INDEX_NONE;
		wxRect Fits = Was;
		if( bFirst || !bMovable )
		{
			Fits.width = Min( Was.width, Page.x );
			Fits.height = Min( Was.height, Page.y );
		}
		// (a floating frame, the browsers' container, is placed when it is first shown: a wide one along the page's
		// right side, any other below the main frame's menu and tool bars, leaving them and the frame's views free)
		if( bFirst )
		{
			PlacedWindows.AddItem( Window );
			if( wxDynamicCast( Window, wxFrame ) && GetTopWindow() )
			{
				const INT BarsHeight = GetTopWindow()->GetClientAreaOrigin().y + 60;
				if( Was.width > Page.x / 2 )
				{
					Fits = wxRect( Page.x - Page.x * 45 / 100, BarsHeight, Page.x * 45 / 100, Page.y - BarsHeight );
				}
				else
				{
					Fits.y = Max( Fits.y, BarsHeight );
					Fits.height = Min( Fits.height, Page.y - BarsHeight );
				}
			}
		}
		if( bFirst || !bMovable )
		{
			Fits.x = Clamp( Fits.x, 0, Page.x - Fits.width );
			Fits.y = Clamp( Fits.y, 0, Page.y - Fits.height );
		}
		else
		{
			// (once placed, a window may lie partly outside the page, as on a desktop, while some of its title bar
			// stays in it to be taken)
			const INT Grip = 60, TitleBarHeight = 22;
			Fits.x = Clamp( Fits.x, Grip - Fits.width, Page.x - Grip );
			Fits.y = Clamp( Fits.y, 0, Page.y - TitleBarHeight );
		}
		if( Fits != Was )
		{
			Window->SetSize( Fits );
		}
	}
	TickUnreal();
	ProcessPendingEvents();
	Paint();
	ProcessIdle();
	return !GIsRequestingExit && !bExitMainLoop;
}
#endif
#endif

/**
 * The below is a manual expansion of wxWindows's IMPLEMENT_APP to allow multiple wxApps.
 *
 * @warning: when upgrading wxWindows, make sure that the below is how IMPLEMENT_APP looks like
 */
wxAppConsole * wxCreateApp()
{
	wxApp::CheckBuildOptions(WX_BUILD_OPTIONS_SIGNATURE, "UnrealEngine3");
	return GIsEditor ? new WxUnrealEdApp : new WxLaunchApp;
}
wxAppInitializer wxTheAppInitializer((wxAppInitializerFunction) wxCreateApp);
WxLaunchApp& wxGetApp() { return *(WxLaunchApp *)wxTheApp; }

#endif // UT3_WITH_UNREALED
