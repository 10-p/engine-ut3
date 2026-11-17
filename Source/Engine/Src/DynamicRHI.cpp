/*=============================================================================
	DynamicRHI.cpp: Dynamically bound Render Hardware Interface implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"

#if USE_DYNAMIC_RHI

// External dynamic RHI factory functions.
extern FDynamicRHI* NullCreateRHI();

#if _WINDOWS && UT3_WITH_D3D9
extern FDynamicRHI* D3D9CreateRHI();
#endif
#if _WINDOWS && UT3_WITH_D3D10
extern FDynamicRHI* D3D10CreateRHI();
extern UBOOL IsDirect3D10Supported();
#endif

// Globals.
FDynamicRHI* GDynamicRHI = NULL;

/** The renderer of a build that has one which is not Direct3D: set by the launcher, which knows what was built. */
FDynamicRHI* (*GCreatePlatformRHI)() = NULL;

/** Set by a client whose windows are not the system's own handles: gives the system's handle (a HWND) of one. */
void* (*GGetNativeWindowHandle)(void* Window) = NULL;

/** Set by a renderer that switches the display mode itself (Direct3D's exclusive fullscreen): the client then leaves the mode alone. */
UBOOL GRendererOwnsFullscreen = FALSE;

void RHIFitFrameInWindow(INT FrameSizeX,INT FrameSizeY,INT WindowSizeX,INT WindowSizeY,INT& OutX,INT& OutY,INT& OutSizeX,INT& OutSizeY)
{
	OutX = OutY = 0;
	OutSizeX = WindowSizeX;
	OutSizeY = WindowSizeY;
	if( FrameSizeX > 0 && FrameSizeY > 0 && WindowSizeX > 0 && WindowSizeY > 0 )
	{
		if( WindowSizeX * FrameSizeY > WindowSizeY * FrameSizeX )
		{
			// the window is the wider one: bars at the sides
			OutSizeX = Max( 1, (WindowSizeY * FrameSizeX + FrameSizeY / 2) / FrameSizeY );
			OutX = (WindowSizeX - OutSizeX) / 2;
		}
		else
		{
			OutSizeY = Max( 1, (WindowSizeX * FrameSizeY + FrameSizeX / 2) / FrameSizeX );
			OutY = (WindowSizeY - OutSizeY) / 2;
		}
	}
}

/**
 * Whether this run uses the Windows client (WinDrv) instead of the SDL 2 client: when asked with -windrv, for the
 * editor on Windows (its views are child windows of the toolkit's, which only the Windows client makes there), or
 * where the SDL 2 client is not built. (The editor token is read here: the renderer starts before GIsEditor is set.)
 */
UBOOL appUseLegacyWindowsClient()
{
#if UT3_WITH_SDL2
#if _WINDOWS
	const TCHAR* FirstTokenStream = appCmdLine();
	if( ParseToken( FirstTokenStream, FALSE ).Trim() == TEXT("EDITOR") )
	{
		return TRUE;
	}
#endif
	return ParseParam(appCmdLine(),TEXT("windrv"));
#else
	return TRUE;
#endif
}

/**
 * Whether this run draws with the build's own renderer (OpenGL) and not with Direct3D: where it is built, unless
 * Direct3D is asked for (-d3d9, -d3d10) or the Windows client is used, whose windows OpenGL here cannot take.
 */
static UBOOL UsePlatformRHI()
{
	if( !GCreatePlatformRHI )
	{
		return FALSE;
	}
#if _WINDOWS
	if( ParseParam(appCmdLine(),TEXT("d3d9")) || ParseParam(appCmdLine(),TEXT("d3d10")) || appUseLegacyWindowsClient() )
	{
		return FALSE;
	}
#endif
	return TRUE;
}

void RHIInit()
{
	if(!GDynamicRHI)
	{	
		if(ParseParam(appCmdLine(),TEXT("nullrhi")) || USE_NULL_RHI || GIsUCC)
		{
			// Use the null RHI if it was specified during compile or on the command line, or if a commandlet is running.
			GDynamicRHI = NullCreateRHI();
		}
		else if( UsePlatformRHI() )
		{
			GDynamicRHI = GCreatePlatformRHI();
		}
#if _WINDOWS
		else
		{
#if UT3_WITH_D3D10
			// Try to create the D3D10 RHI if it's supported and either allowed by the system settings or specified on the command-line.
			// For the moment, only use D3D10 if it's explicitly requested.
			UBOOL bAllowD3D10 = GSystemSettings.bAllowD3D10 || ParseParam(appCmdLine(),TEXT("d3d10"));
			if(bAllowD3D10 && IsDirect3D10Supported())
			{
				GDynamicRHI = D3D10CreateRHI();
			}
			else
#endif
			{
#if UT3_WITH_D3D9
				// If D3D10 wasn't desired and supported, try the D3D9 RHI.
				GDynamicRHI = D3D9CreateRHI();
#endif
			}
		}
#endif

		if(!GDynamicRHI)
		{
			// No renderer was built for this platform: run with the null RHI.
			debugf(NAME_Init,TEXT("No rendering device is available in this build; using the null RHI."));
			GDynamicRHI = NullCreateRHI();
		}

		check(GDynamicRHI);
	}
}

void RHIExit()
{
	// Destruct the dynamic RHI.
	delete GDynamicRHI;
	GDynamicRHI = NULL;
}

#endif
