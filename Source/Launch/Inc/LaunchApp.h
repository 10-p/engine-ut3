/*=============================================================================
	LaunchApp.h: Unreal wxApp
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __HEADER_LAUNCHAPP_H
#define __HEADER_LAUNCHAPP_H

/**
 * Base wxApp implemenation used for the game and UnrealEdApp to inherit from.	
 */
class WxLaunchApp : public wxApp
{
public:
	/**
	 * Gets called on initialization from within wxEntry.	
	 */
	virtual bool	OnInit();
	/** 
	 * Gets called after leaving main loop before wxWindows is shut down.
	 */
	virtual int		OnExit();

	/**
	 * Callback from wxWindows' main loop to signal that we should tick the engine.
	 */
	virtual void	TickUnreal();

	/**
	 * Performs any required cleanup in the case of a fatal error.
	 */
	virtual void	ShutdownAfterError();

#if UT3_WX3
	/** The main loop: the toolkit's events, and a frame of the engine whenever there are none (wxWidgets 3 has no hook for it). */
	virtual int		OnRun();
	/** The toolkit asks for the main loop to end (the last window closed). */
	virtual void	ExitMainLoop();
#if PLATFORM_WEB
	/** In a page: one turn of the main loop, called by the page's event loop; FALSE once the editor is to end. */
	UBOOL			WebFrame();
#endif
#endif

protected:
#if UT3_WX3
	UBOOL			bExitMainLoop;
#endif
};

#endif

