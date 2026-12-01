/*=============================================================================
	UT3GLHDRDisplay.h: whether the display shows HDR, per platform (UT3HDR.h, HDRDisplaySupport).
=============================================================================*/

#ifndef _INC_UT3GLHDRDISPLAY
#define _INC_UT3GLHDRDISPLAY

#if UT3_WITH_HDR

/** Windows: whether the monitor of the game's window (else the primary one) has Windows' HDR on (DXGI). */
EHDRDisplay UT3GLDXGIHDRDisplay( FString& OutWhat );

/** Linux: whether the Wayland compositor has an output in HDR mode (its colour management); an X11 session has none. */
EHDRDisplay UT3GLWaylandHDRDisplay( FString& OutWhat );

#endif

#endif
