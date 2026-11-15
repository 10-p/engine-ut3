/*=============================================================================
	SDL2Splash.cpp: the splash picture while the game starts, where the client is SDL's and no toolkit shows one:
	a window without borders in the middle of the screen with the bitmap in it, as the Windows client shows it.
=============================================================================*/

#include "SDL2Drv.h"

#if PLATFORM_UNIX && !PLATFORM_WEB && !UT3_WITH_UNREALED

static SDL_Window* GSplashWindow = NULL;

void appShowSplash( const TCHAR* SplashName )
{
	if( GSplashWindow || GIsUnattended || ParseParam( appCmdLine(), TEXT("nullrhi") ) )
	{
		return;
	}
	if( SDL_InitSubSystem( SDL_INIT_VIDEO ) != 0 )
	{
		return;
	}
	// (the path is Epic's, with Windows separators)
	FString Path = FString(SplashName).Replace( TEXT("\\"), TEXT("/") );
	SDL_Surface* Picture = SDL_LoadBMP( TCHAR_TO_UTF8(*Path) );
	if( !Picture )
	{
		return;
	}
	GSplashWindow = SDL_CreateWindow( "", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, Picture->w, Picture->h, SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_SKIP_TASKBAR );
	if( GSplashWindow )
	{
		SDL_Surface* Screen = SDL_GetWindowSurface( GSplashWindow );
		if( Screen )
		{
			SDL_BlitSurface( Picture, NULL, Screen, NULL );
			SDL_UpdateWindowSurface( GSplashWindow );
			// (a window is shown once the events of its making have been taken)
			SDL_PumpEvents();
			SDL_UpdateWindowSurface( GSplashWindow );
		}
	}
	SDL_FreeSurface( Picture );
}

void appHideSplash()
{
	if( GSplashWindow )
	{
		SDL_DestroyWindow( GSplashWindow );
		GSplashWindow = NULL;
		SDL_PumpEvents();
	}
}

#endif
