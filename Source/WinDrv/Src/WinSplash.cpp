/*=============================================================================
	WinSplash.cpp: the splash window shown while the game starts.
	The same code as in UnrealEd/Src/Utils.cpp, for builds without UnrealEd.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "WinDrv.h"

#if !UT3_WITH_UNREALED

/**
 * Splash screen functions and static globals
 */

static HANDLE GSplashScreenThread = NULL;
static HBITMAP GSplashScreenBitmap = NULL;
static HWND GSplashScreenWnd = NULL; 
static TCHAR* GSplashScreenFileName;

/**
 * Window's proc for splash screen
 */
LRESULT CALLBACK SplashScreenWindowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	HDC hdc;
    PAINTSTRUCT ps;

	switch( message )
	{
		case WM_PAINT:
			hdc = BeginPaint(hWnd, &ps);
			DrawState(hdc, DSS_NORMAL, NULL, (LPARAM)GSplashScreenBitmap, 0, 0, 0, 0, 0, DST_BITMAP);
			EndPaint(hWnd, &ps);
			break;
		case WM_DESTROY:
			PostQuitMessage(0);
			break;
		default:
			return DefWindowProc(hWnd, message, wParam, lParam);
	}

	return 0;
}

/**
 * Splash screen thread entry function
 */
DWORD WINAPI StartSplashScreenThread( LPVOID unused )
{
    WNDCLASS wc;
	wc.style       = 0; 
	wc.lpfnWndProc = (WNDPROC) SplashScreenWindowProc; 
	wc.cbClsExtra  = 0; 
	wc.cbWndExtra  = 0; 
	wc.hInstance   = hInstance; 
	wc.hIcon       = LoadIcon((HINSTANCE) NULL, IDI_APPLICATION); 
	wc.hCursor     = LoadCursor((HINSTANCE) NULL, IDC_ARROW); 
	wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
	wc.lpszMenuName  = NULL;
	wc.lpszClassName = TEXT("SplashScreenClass"); 
 
	if(!RegisterClass(&wc)) 
	{
		return 0; 
    } 

	// Load splash screen image, display it and handle all window's messages
	GSplashScreenBitmap = (HBITMAP) LoadImage(hInstance, (LPCTSTR)GSplashScreenFileName, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
	if(GSplashScreenBitmap)
	{
		BITMAP bm;
		GetObject(GSplashScreenBitmap, sizeof(bm), &bm);
		INT ScreenPosX = (GetSystemMetrics(SM_CXSCREEN) - bm.bmWidth) / 2;
		INT ScreenPosY = (GetSystemMetrics(SM_CYSCREEN) - bm.bmHeight) / 2;

		GSplashScreenWnd = CreateWindowEx(WS_EX_TOOLWINDOW, wc.lpszClassName, TEXT("SplashScreen"), WS_BORDER|WS_POPUP,
			ScreenPosX, ScreenPosY, bm.bmWidth, bm.bmHeight, (HWND) NULL, (HMENU) NULL, hInstance, (LPVOID) NULL); 

		if (GSplashScreenWnd)
		{
			ShowWindow(GSplashScreenWnd, SW_SHOW); 
			UpdateWindow(GSplashScreenWnd); 
		 
			MSG message;
			while (GetMessage(&message, NULL, 0, 0))
			{
				TranslateMessage(&message);
				DispatchMessage(&message);
			}
		}

		DeleteObject(GSplashScreenBitmap);
		GSplashScreenBitmap = NULL;
	}

	UnregisterClass(wc.lpszClassName, hInstance);
    return 0; 
}

/**
 * Displays a splash window with the specified image.  The function does not use wxWidgets.  The splash
 * screen variables are stored in static global variables (SplashScreen*).  If the image file doesn't exist,
 * the function does nothing.
 * 
 * @param SplashName		Image filename, including extension. The file should be located under the %appGameDir%/Splash/ directory.
 */
void appShowSplash( const TCHAR* SplashName )
{
	const FString Filepath = appGameDir() + SplashName;
	GSplashScreenFileName = (TCHAR*) appMalloc(MAX_PATH*sizeof(TCHAR));
	appStrncpy(GSplashScreenFileName, *Filepath, MAX_PATH);
	GSplashScreenThread = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)StartSplashScreenThread, (LPVOID)NULL, 0, NULL);
}

/**
 * Destroys the splash window that was previously shown by appShowSplash(). If the splash screen isn't active,
 * it will do nothing.
 */
void appHideSplash( )
{
	if(GSplashScreenThread)
	{
		if(GSplashScreenWnd)
		{
			// Send message to splash screen window to destroy itself
			PostMessage(GSplashScreenWnd, WM_DESTROY, 0, 0);
		}

		// Wait for splash screen thread to finish
		WaitForSingleObject(GSplashScreenThread, INFINITE);

		// Clean up
		CloseHandle(GSplashScreenThread);
		appFree(GSplashScreenFileName);
		GSplashScreenFileName = NULL; 
		GSplashScreenThread = NULL;
		GSplashScreenWnd = NULL;
	}
}

#endif // !UT3_WITH_UNREALED
