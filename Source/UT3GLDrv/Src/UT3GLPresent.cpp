/*=============================================================================
	UT3GLPresent.cpp: how an HDR frame leaves the OpenGL renderer (UT3HDR.h).
=============================================================================*/

#include "UT3GLDrvPrivate.h"

#if UT3_WITH_HDR

void FOpenGLDynamicRHI::InitHDROutput()
{
	const FHDRSettings& Settings = HDRGetSettings();
	if( !Settings.bEnabled )
	{
		HDRSetOutput( HDRO_None, TEXT("[HDR] Enabled is off") );
	}
	else if( !HDRWanted() )
	{
		HDRSetOutput( HDRO_None, TEXT("the editor and the commandlets draw no HDR frame") );
	}
	else if( GOpenGLES2 )
	{
		HDRSetOutput( HDRO_None, TEXT("the simple renderer has no floating point frame") );
	}
	else if( Settings.Output == HDRW_Preview )
	{
		HDRSetOutput( HDRO_Preview, TEXT("on an SDR window, cut off at paper white") );
	}
	else
	{
		HDRSetOutput( HDRO_None, TEXT("this build has no way to show an HDR frame") );
	}
}

void FOpenGLDynamicRHI::DumpHDRFrame()
{
	FString BaseFilename;
	if( !HDRIsActive() || !HDRTakeDumpRequest( BaseFilename ) )
	{
		return;
	}
	// The back buffer as the frame's passes left it: gamma encoded, 1.0 paper white.
	TArray<FLOAT> Pixels;
	Pixels.Add( BackBuffer->SizeX * BackBuffer->SizeY * 4 );
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,GetFramebuffer(BackBuffer,NULL));
	GL.ReadPixels(0,0,BackBuffer->SizeX,BackBuffer->SizeY,GL_RGBA,GL_FLOAT,&Pixels(0));
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,0);
	HDRWriteFloatMap( *(BaseFilename + TEXT("-back.pfm")), &Pixels(0), BackBuffer->SizeX, BackBuffer->SizeY );
	OpenGLCheckError(TEXT("DumpHDRFrame"));
}

#endif // UT3_WITH_HDR
