/*=============================================================================
	UT3GLHDRDisplayDXGI.cpp: whether a Windows display shows HDR (UT3HDR.h, HDRDisplaySupport).

	Windows shows HDR on a monitor whose "Use HDR" is on: DXGI then describes that output with the BT.2020 PQ
	colour space (IDXGIOutput6::GetDesc1, Windows 10 1703 and later), and gives the display's peak. The monitor is
	the one of the game's window, else the primary one. dxgi.dll is opened at run time; nothing is linked.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

#if UT3_WITH_HDR && _MSC_VER

#include <windows.h>
#include <dxgi1_6.h>
#include "SDL_syswm.h"
#include "UT3GLHDRDisplay.h"

/** The monitor the game's window is on: the window with the keyboard's focus, else the primary monitor. */
static HMONITOR GameMonitor()
{
	SDL_Window* Window = SDL_GetKeyboardFocus();
	SDL_SysWMinfo Info;
	SDL_VERSION( &Info.version );
	if( Window && SDL_GetWindowWMInfo( Window, &Info ) && Info.subsystem == SDL_SYSWM_WINDOWS )
	{
		return MonitorFromWindow( Info.info.win.window, MONITOR_DEFAULTTOPRIMARY );
	}
	const POINT Origin = { 0, 0 };
	return MonitorFromPoint( Origin, MONITOR_DEFAULTTOPRIMARY );
}

EHDRDisplay UT3GLDXGIHDRDisplay( FString& OutWhat )
{
	typedef HRESULT (WINAPI *FCreateFactory)( REFIID, void** );
	HMODULE Library = LoadLibraryW( L"dxgi.dll" );
	FCreateFactory CreateFactory = Library ? (FCreateFactory)GetProcAddress( Library, "CreateDXGIFactory1" ) : NULL;
	IDXGIFactory1* Factory = NULL;
	if( !CreateFactory || FAILED( CreateFactory( __uuidof(IDXGIFactory1), (void**)&Factory ) ) || !Factory )
	{
		OutWhat = TEXT("cannot tell: no DXGI to ask");
		return HDRD_Unknown;
	}

	const HMONITOR Monitor = GameMonitor();
	EHDRDisplay Answer = HDRD_Unknown;
	OutWhat = TEXT("cannot tell: DXGI lists no output for the game's monitor");
	IDXGIAdapter1* Adapter = NULL;
	for( UINT AdapterIndex = 0; Answer == HDRD_Unknown && Factory->EnumAdapters1( AdapterIndex, &Adapter ) != DXGI_ERROR_NOT_FOUND; AdapterIndex++ )
	{
		IDXGIOutput* Output = NULL;
		for( UINT OutputIndex = 0; Answer == HDRD_Unknown && Adapter->EnumOutputs( OutputIndex, &Output ) != DXGI_ERROR_NOT_FOUND; OutputIndex++ )
		{
			DXGI_OUTPUT_DESC Desc;
			if( SUCCEEDED( Output->GetDesc( &Desc ) ) && Desc.Monitor == Monitor )
			{
				IDXGIOutput6* Output6 = NULL;
				DXGI_OUTPUT_DESC1 Desc1;
				if( SUCCEEDED( Output->QueryInterface( __uuidof(IDXGIOutput6), (void**)&Output6 ) ) && Output6 && SUCCEEDED( Output6->GetDesc1( &Desc1 ) ) )
				{
					if( Desc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 )
					{
						Answer = HDRD_Yes;
						OutWhat = FString::Printf( TEXT("HDR: Windows has HDR on for this monitor, peak %g nits as it says"), Desc1.MaxLuminance );
					}
					else
					{
						Answer = HDRD_No;
						OutWhat = TEXT("not HDR: Windows has HDR off for this monitor (Settings, System, Display, Use HDR)");
					}
				}
				else
				{
					Answer = HDRD_No;
					OutWhat = TEXT("not HDR: this Windows has no HDR output (IDXGIOutput6 came with Windows 10 1703)");
				}
				if( Output6 )
				{
					Output6->Release();
				}
			}
			Output->Release();
		}
		Adapter->Release();
	}
	Factory->Release();
	return Answer;
}

#endif
