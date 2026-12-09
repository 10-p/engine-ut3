/*=============================================================================
	UT3GLPresent.cpp: how an HDR frame leaves the OpenGL renderer (UT3HDR.h).

	The frame's back buffer holds colours encoded with the display's gamma, 1.0 the paper white. The encode pass
	turns them into what the output takes: it decodes them as an SDR display would, gives paper white its nits,
	and writes HDR10 (BT.2020 primaries, PQ), scRGB (linear, 1.0 = 80 nits), a page's extended sRGB (1.0 = the
	browser's SDR white) or, for looking at an HDR frame on an SDR window, the colours cut off at paper white.

	On Android the encode pass draws into the window's own surface: a ten bit one for HDR10, a half float one for
	scRGB, whose dataspace and light levels the window is told (ANativeWindow), as Android composes HDR video.
=============================================================================*/

#ifdef __EMSCRIPTEN__
#include <emscripten.h>			// (before the engine's headers: they define clock() as a macro)
#endif
#include "UT3GLDrvPrivate.h"
#include "UT3GLHDRDisplay.h"

#if UT3_WITH_HDR

#if PLATFORM_UNIX && !PLATFORM_WEB
/** A splash picture SDL shows goes (SDL2Splash.cpp). */
extern void appHideSplash();
#endif

#if PLATFORM_ANDROID
#include <dlfcn.h>
#include <jni.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <android/native_window.h>
#include <android/data_space.h>
#include <android/hdr_metadata.h>
#include "SDL_syswm.h"

/**
 * Whether Android calls the display an HDR10 one (Display.getHdrCapabilities), and the peak it gives in nits (0 when
 * it gives none). Asked of the activity through JNI.
 */
static UBOOL AndroidDisplayTakesHDR10( FLOAT& OutPeakNits )
{
	OutPeakNits = 0.0f;
	JNIEnv* Env = (JNIEnv*)SDL_AndroidGetJNIEnv();
	jobject Activity = (jobject)SDL_AndroidGetActivity();
	if( !Env || !Activity )
	{
		return FALSE;
	}
	UBOOL bHDR10 = FALSE;
	jclass ActivityClass = Env->GetObjectClass( Activity );
	jmethodID GetWindowManager = Env->GetMethodID( ActivityClass, "getWindowManager", "()Landroid/view/WindowManager;" );
	jobject WindowManager = GetWindowManager ? Env->CallObjectMethod( Activity, GetWindowManager ) : NULL;
	jclass WindowManagerClass = WindowManager ? Env->GetObjectClass( WindowManager ) : NULL;
	jmethodID GetDisplay = WindowManagerClass ? Env->GetMethodID( WindowManagerClass, "getDefaultDisplay", "()Landroid/view/Display;" ) : NULL;
	jobject Display = GetDisplay ? Env->CallObjectMethod( WindowManager, GetDisplay ) : NULL;
	jclass DisplayClass = Display ? Env->GetObjectClass( Display ) : NULL;
	jmethodID GetCapabilities = DisplayClass ? Env->GetMethodID( DisplayClass, "getHdrCapabilities", "()Landroid/view/Display$HdrCapabilities;" ) : NULL;
	jobject Capabilities = GetCapabilities ? Env->CallObjectMethod( Display, GetCapabilities ) : NULL;
	if( Capabilities && !Env->ExceptionCheck() )
	{
		jclass CapabilitiesClass = Env->GetObjectClass( Capabilities );
		jmethodID GetTypes = Env->GetMethodID( CapabilitiesClass, "getSupportedHdrTypes", "()[I" );
		jmethodID GetPeak = Env->GetMethodID( CapabilitiesClass, "getDesiredMaxLuminance", "()F" );
		jintArray Types = GetTypes ? (jintArray)Env->CallObjectMethod( Capabilities, GetTypes ) : NULL;
		if( Types )
		{
			const jsize NumTypes = Env->GetArrayLength( Types );
			jint* Values = Env->GetIntArrayElements( Types, NULL );
			for( jsize Index=0; Index<NumTypes && Values; Index++ )
			{
				// (Display.HdrCapabilities.HDR_TYPE_HDR10)
				bHDR10 = bHDR10 || Values[Index] == 2;
			}
			if( Values )
			{
				Env->ReleaseIntArrayElements( Types, Values, JNI_ABORT );
			}
			Env->DeleteLocalRef( Types );
		}
		OutPeakNits = GetPeak ? Env->CallFloatMethod( Capabilities, GetPeak ) : 0.0f;
		Env->DeleteLocalRef( CapabilitiesClass );
	}
	if( Env->ExceptionCheck() )
	{
		Env->ExceptionClear();
		bHDR10 = FALSE;
	}
	jobject Locals[] = { Capabilities, DisplayClass, Display, WindowManagerClass, WindowManager, ActivityClass, Activity };
	for( INT Index=0; Index<ARRAY_COUNT(Locals); Index++ )
	{
		if( Locals[Index] )
		{
			Env->DeleteLocalRef( Locals[Index] );
		}
	}
	return bHDR10;
}

/**
 * Whether EGL can make the window's surface for an output: the platform composes that colour space
 * (EGL_EXT_gl_colorspace_bt2020_pq, EGL_EXT_gl_colorspace_scrgb_linear) and has an OpenGL ES 3 window config of
 * ten bits (HDR10) or half floats (scRGB). EGL is the library SDL loads; the engine links none of it.
 */
static UBOOL AndroidEGLTakes( EHDROutput Output, UBOOL bForce, FString& OutWhy )
{
	void* Library = dlopen( "libEGL.so", RTLD_NOW | RTLD_LOCAL );
	typedef EGLDisplay (*FGetDisplay)( EGLNativeDisplayType );
	typedef EGLBoolean (*FInitialize)( EGLDisplay, EGLint*, EGLint* );
	typedef const char* (*FQueryString)( EGLDisplay, EGLint );
	typedef EGLBoolean (*FChooseConfig)( EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint* );
	FGetDisplay GetDisplay = Library ? (FGetDisplay)dlsym( Library, "eglGetDisplay" ) : NULL;
	FInitialize Initialize = Library ? (FInitialize)dlsym( Library, "eglInitialize" ) : NULL;
	FQueryString QueryString = Library ? (FQueryString)dlsym( Library, "eglQueryString" ) : NULL;
	FChooseConfig ChooseConfig = Library ? (FChooseConfig)dlsym( Library, "eglChooseConfig" ) : NULL;
	EGLDisplay Display = GetDisplay ? GetDisplay( EGL_DEFAULT_DISPLAY ) : EGL_NO_DISPLAY;
	EGLint Major = 0, Minor = 0;
	if( !QueryString || !ChooseConfig || Display == EGL_NO_DISPLAY || !Initialize( Display, &Major, &Minor ) )
	{
		OutWhy = TEXT("no EGL display");
		return FALSE;
	}
	const char* Extensions = QueryString( Display, EGL_EXTENSIONS );
	const UBOOL bFloat = Output == HDRO_scRGB;
	const char* ColorSpace = bFloat ? "EGL_EXT_gl_colorspace_scrgb_linear" : "EGL_EXT_gl_colorspace_bt2020_pq";
	if( !bForce && (!Extensions || !strstr( Extensions, ColorSpace )) )
	{
		OutWhy = FString::Printf( TEXT("EGL has no %s"), ANSI_TO_TCHAR(ColorSpace) );
		return FALSE;
	}
	if( bFloat && (!Extensions || !strstr( Extensions, "EGL_EXT_pixel_format_float" )) )
	{
		OutWhy = TEXT("EGL has no EGL_EXT_pixel_format_float");
		return FALSE;
	}
	EGLint Attributes[] =
	{
		EGL_RED_SIZE, bFloat ? 16 : 10, EGL_GREEN_SIZE, bFloat ? 16 : 10, EGL_BLUE_SIZE, bFloat ? 16 : 10,
		EGL_ALPHA_SIZE, bFloat ? 16 : 2,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
		bFloat ? EGL_COLOR_COMPONENT_TYPE_EXT : EGL_NONE, EGL_COLOR_COMPONENT_TYPE_FLOAT_EXT,
		EGL_NONE
	};
	EGLConfig Config = NULL;
	EGLint NumConfigs = 0;
	if( !ChooseConfig( Display, Attributes, &Config, 1, &NumConfigs ) || NumConfigs < 1 )
	{
		OutWhy = bFloat ? TEXT("EGL has no half float window config") : TEXT("EGL has no ten bit window config");
		return FALSE;
	}
	return TRUE;
}

typedef int32_t (*FSetBuffersDataSpace)( ANativeWindow*, int32_t );
typedef int (*FSetBuffersSmpte2086)( ANativeWindow*, const AHdrMetadata_smpte2086* );
typedef int (*FSetBuffersCta8613)( ANativeWindow*, const AHdrMetadata_cta861_3* );

/** A function of Android's window library, looked up: the app runs on Android versions that lack some. */
static void* AndroidWindowFunction( const char* Name )
{
	static void* Library = NULL;
	if( !Library )
	{
		Library = dlopen( "libnativewindow.so", RTLD_NOW | RTLD_LOCAL );
		if( !Library )
		{
			Library = dlopen( "libandroid.so", RTLD_NOW | RTLD_LOCAL );
		}
	}
	return Library ? dlsym( Library, Name ) : NULL;
}

void FOpenGLDynamicRHI::UpdateAndroidHDRWindow(SDL_Window* Window)
{
	SDL_SysWMinfo Info;
	SDL_VERSION(&Info.version);
	if( !Window || !SDL_GetWindowWMInfo(Window,&Info) || !Info.info.android.window )
	{
		return;
	}
	const FHDRSettings& Settings = HDRGetSettings();
	if( Info.info.android.window == HDRAndroidSurface && Settings.MaxBrightness == HDRAndroidPeak )
	{
		return;
	}
	ANativeWindow* Surface = Info.info.android.window;
	const UBOOL bNewSurface = Surface != HDRAndroidSurface;
	HDRAndroidSurface = Surface;
	HDRAndroidPeak = Settings.MaxBrightness;
	static FSetBuffersDataSpace SetDataSpace = (FSetBuffersDataSpace)AndroidWindowFunction( "ANativeWindow_setBuffersDataSpace" );
	static FSetBuffersSmpte2086 SetSmpte2086 = (FSetBuffersSmpte2086)AndroidWindowFunction( "ANativeWindow_setBuffersSmpte2086Metadata" );
	static FSetBuffersCta8613 SetCta8613 = (FSetBuffersCta8613)AndroidWindowFunction( "ANativeWindow_setBuffersCta8613Metadata" );
	const EHDROutput Output = HDRGetOutput();
	const int32_t DataSpace = Output == HDRO_scRGB ? ADATASPACE_SCRGB_LINEAR : ADATASPACE_BT2020_PQ;
	const INT DataSpaceResult = SetDataSpace ? SetDataSpace( Surface, DataSpace ) : -1;
	// The frame's colours are BT.709's inside the container, white D65; nothing in it is brighter than the peak
	// (the Vulkan presenter tells a display the same).
	INT MetadataResult = -1;
	if( Output == HDRO_HDR10 && DataSpaceResult == 0 && SetSmpte2086 && SetCta8613 )
	{
		AHdrMetadata_smpte2086 Mastering;
		Mastering.displayPrimaryRed.x = 0.708f;		Mastering.displayPrimaryRed.y = 0.292f;
		Mastering.displayPrimaryGreen.x = 0.170f;	Mastering.displayPrimaryGreen.y = 0.797f;
		Mastering.displayPrimaryBlue.x = 0.131f;	Mastering.displayPrimaryBlue.y = 0.046f;
		Mastering.whitePoint.x = 0.3127f;			Mastering.whitePoint.y = 0.3290f;
		Mastering.maxLuminance = Max(Settings.MaxBrightness,Settings.PaperWhite);
		Mastering.minLuminance = 0.001f;
		AHdrMetadata_cta861_3 Content;
		Content.maxContentLightLevel = Mastering.maxLuminance;
		Content.maxFrameAverageLightLevel = Min(Settings.PaperWhite,Mastering.maxLuminance);
		MetadataResult = SetSmpte2086( Surface, &Mastering );
		if( MetadataResult == 0 )
		{
			MetadataResult = SetCta8613( Surface, &Content );
		}
	}
	if( bNewSurface )
	{
		const FString DataSpaceText = DataSpaceResult == 0 ? FString(TEXT("set"))
			: SetDataSpace ? FString::Printf(TEXT("refused (%i)"),DataSpaceResult) : FString(TEXT("this Android has no ANativeWindow_setBuffersDataSpace (before Android 9)"));
		const FString MetadataText = Output != HDRO_HDR10 ? FString(TEXT("none for scRGB")) : DataSpaceResult != 0 ? FString(TEXT("not told"))
			: (!SetSmpte2086 || !SetCta8613) ? FString(TEXT("not told (before Android 10)")) : MetadataResult == 0 ? FString(TEXT("told")) : FString::Printf(TEXT("refused (%i)"),MetadataResult);
		debugf(NAME_Init,TEXT("HDR: the window's surface takes %s (dataspace %i: %s; light levels: %s)"),
			Output == HDRO_scRGB ? TEXT("scRGB") : TEXT("BT.2020 PQ"), (INT)DataSpace, *DataSpaceText, *MetadataText);
	}
	if( DataSpaceResult != 0 )
	{
		// (an HDR frame shown as the colours it holds up to paper white, rather than its codes read as SDR colours)
		HDRSetOutput( HDRO_Preview, TEXT("Android refused the window's HDR dataspace: the display takes none") );
		debugf(NAME_Init,TEXT("HDR: Android refused the window's HDR dataspace: the frame is shown cut off at paper white"));
	}
}
#endif

#if PLATFORM_WEB
/**
 * What the page's browser has for an HDR frame: 0 no HDR drawing buffer for WebGL, 1 one but the browser calls the
 * display no HDR one (or HDR is off), 2 both. Asked of the page's main thread: a worker has no media queries.
 */
static INT PageHDRSupport()
{
	return MAIN_THREAD_EM_ASM_INT({
		if( typeof WebGL2RenderingContext === 'undefined'
			|| !('drawingBufferStorage' in WebGL2RenderingContext.prototype)
			|| !('drawingBufferToneMapping' in WebGL2RenderingContext.prototype) )
		{
			return 0;
		}
		return (typeof matchMedia === 'function' && matchMedia('(dynamic-range: high)').matches) ? 2 : 1;
	});
}
#endif

/** Whether the display shows HDR, as each platform can tell (UT3HDR.h, HDRDisplaySupport: the menu's HDR entries). */
static EHDRDisplay QueryHDRDisplay( FString& OutWhat )
{
#if PLATFORM_WEB
	const INT Support = PageHDRSupport();
	OutWhat = Support == 0 ? TEXT("not HDR: this browser's WebGL has no HDR drawing buffer (Chrome has it with its experimental web platform features on)")
		: Support == 1 ? TEXT("not HDR: the browser says the display is not an HDR one, or has HDR off")
		: TEXT("HDR: the browser says the display is an HDR one");
	return Support == 2 ? HDRD_Yes : HDRD_No;
#elif PLATFORM_ANDROID
	FLOAT PeakNits = 0.0f;
	const UBOOL bHDR10 = AndroidDisplayTakesHDR10( PeakNits );
	OutWhat = !bHDR10 ? FString( TEXT("not HDR: Android calls the display no HDR10 one") )
		: PeakNits > 0.0f ? FString::Printf( TEXT("HDR: Android calls the display an HDR10 one, peak %g nits"), PeakNits )
		: FString( TEXT("HDR: Android calls the display an HDR10 one") );
	return bHDR10 ? HDRD_Yes : HDRD_No;
#elif _MSC_VER
	return UT3GLDXGIHDRDisplay( OutWhat );
#elif PLATFORM_LINUX
	return UT3GLWaylandHDRDisplay( OutWhat );
#else
	OutWhat = TEXT("cannot tell: this platform has no way to ask");
	return HDRD_Unknown;
#endif
}

/** (set before any menu can ask) */
static struct FHDRDisplayQueryRegistration
{
	FHDRDisplayQueryRegistration()
	{
		GHDRDisplayQuery = &QueryHDRDisplay;
	}
} GHDRDisplayQueryRegistration;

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
	else if( GOpenGLSimpleSession )
	{
		HDRSetOutput( HDRO_None, TEXT("the simple renderer has no floating point frame") );
	}
	else if( Settings.Output == HDRW_Preview && !ParseParam(appCmdLine(),TEXT("VKPRESENT")) )
	{
		HDRSetOutput( HDRO_Preview, TEXT("on an SDR window, cut off at paper white") );
	}
	else
	{
#if UT3_WITH_VULKAN_PRESENT && !PLATFORM_WEB
		// A Vulkan swap chain shows what an OpenGL window cannot. (Preview with -VKPRESENT: an SDR one, for trying
		// the presenter where no display takes HDR.)
		UBOOL bAskedForWayland = FALSE;
#if PLATFORM_UNIX
		// On a Wayland desktop an HDR surface is the compositor's own, which only SDL's Wayland driver reaches: it
		// is asked for first, unless the run names a driver. A splash picture shown through another driver goes.
		if( Settings.Output != HDRW_Preview && SDL_getenv("WAYLAND_DISPLAY") && !SDL_getenv("SDL_VIDEODRIVER") )
		{
			if( SDL_WasInit(SDL_INIT_VIDEO) && strcmp(SDL_GetCurrentVideoDriver(),"wayland") != 0 )
			{
				appHideSplash();
			}
			if( !SDL_WasInit(SDL_INIT_VIDEO) )
			{
				SDL_SetHint(SDL_HINT_VIDEODRIVER,"wayland,x11");
				bAskedForWayland = TRUE;
			}
		}
#endif
		FString Reason;
		if( GOpenGLES )
		{
			Reason = TEXT("an OpenGL ES session has no presenter");
		}
		else if( SDL_InitSubSystem(SDL_INIT_VIDEO) != 0 )
		{
			Reason = FString::Printf(TEXT("SDL opens no display (%s)"),UTF8_TO_TCHAR(SDL_GetError()));
		}
		else
		{
			HDRPresenter = OpenGLCreateVulkanHDRPresenter( Settings.Output, Reason );
			if( !HDRPresenter )
			{
				// (the renderer starts SDL's video itself, on the driver it would have had without HDR)
				SDL_QuitSubSystem(SDL_INIT_VIDEO);
			}
		}
		if( bAskedForWayland && !HDRPresenter )
		{
			SDL_SetHint(SDL_HINT_VIDEODRIVER,"");
		}
		if( HDRPresenter )
		{
			HDRSetOutput( HDRPresenter->GetOutput(), HDRPresenter->GetDescription() );
		}
		else
		{
			HDRSetOutput( HDRO_None, *Reason );
		}
#elif PLATFORM_WEB
		// A page (experimental): WebGL's own HDR drawing buffer, where the browser has it and the display is an
		// HDR one. Asked of the page's main thread: a worker has no media queries. (-HDRFORCE: whatever the
		// display says.)
		const INT Support = PageHDRSupport();
		if( Support == 0 )
		{
			HDRSetOutput( HDRO_None, TEXT("this browser's WebGL has no HDR drawing buffer (Chrome has it with its experimental web platform features on)") );
		}
		else if( Support == 1 && !ParseParam(appCmdLine(),TEXT("HDRFORCE")) )
		{
			HDRSetOutput( HDRO_None, TEXT("the browser says the display is not an HDR one, or has HDR off") );
		}
		else
		{
			HDRSetOutput( HDRO_ExtendedSRGB, TEXT("the page's canvas, WebGL's HDR drawing buffer") );
		}
#elif PLATFORM_ANDROID
		// The window's own surface, as Android composes HDR video: HDR10 where the display is an HDR10 one, else
		// scRGB if asked for. (-HDRFORCE: whatever the display and EGL say of the colour spaces.)
		const UBOOL bForce = ParseParam(appCmdLine(),TEXT("HDRFORCE"));
		FLOAT PeakNits = 0.0f;
		const UBOOL bDisplayHDR10 = AndroidDisplayTakesHDR10( PeakNits );
		FString WhyNotHDR10, WhyNotScRGB;
		UBOOL bHDR10 = FALSE, bScRGB = FALSE;
		if( Settings.Output != HDRW_scRGB )
		{
			if( !bDisplayHDR10 && !bForce )
			{
				WhyNotHDR10 = TEXT("Android calls the display no HDR10 one");
			}
			else
			{
				bHDR10 = AndroidEGLTakes( HDRO_HDR10, bForce, WhyNotHDR10 );
			}
		}
		if( !bHDR10 && Settings.Output != HDRW_HDR10 )
		{
			bScRGB = (bDisplayHDR10 || bForce) && AndroidEGLTakes( HDRO_scRGB, bForce, WhyNotScRGB );
			if( !bDisplayHDR10 && !bForce )
			{
				WhyNotScRGB = TEXT("Android calls the display no HDR one");
			}
		}
		debugf(NAME_Init,TEXT("HDR: the display %s HDR10 (peak %.0f nits, as Android gives it)"),bDisplayHDR10 ? TEXT("takes") : TEXT("does not take"),PeakNits);
		if( bHDR10 )
		{
			HDRAndroidSurfaceBits = 10;
			HDRSetOutput( HDRO_HDR10, TEXT("the window's ten bit surface, dataspace BT.2020 PQ") );
		}
		else if( bScRGB )
		{
			HDRAndroidSurfaceBits = 16;
			HDRSetOutput( HDRO_scRGB, TEXT("the window's half float surface, dataspace scRGB") );
		}
		else if( bForce && Settings.Output != HDRW_scRGB )
		{
			// (for trying the path where EGL has no ten bit config, an emulator's: PQ in eight bits bands)
			HDRAndroidSurfaceBits = 8;
			HDRSetOutput( HDRO_HDR10, *FString::Printf(TEXT("the window's eight bit surface, dataspace BT.2020 PQ (-HDRFORCE; %s)"),*WhyNotHDR10) );
		}
		else
		{
			const FString Why = WhyNotHDR10.Len() && WhyNotScRGB.Len() ? FString::Printf(TEXT("HDR10: %s; scRGB: %s"),*WhyNotHDR10,*WhyNotScRGB)
				: WhyNotHDR10.Len() ? WhyNotHDR10 : WhyNotScRGB;
			HDRSetOutput( HDRO_None, *Why );
		}
#else
		HDRSetOutput( HDRO_None, TEXT("this build has no way to show an HDR frame") );
#endif
	}
}

#if PLATFORM_WEB
UBOOL FOpenGLDynamicRHI::SetPageHDRDrawingBuffer()
{
	return EM_ASM_INT({
		var gl = GL.currentContext && GL.currentContext.GLctx;
		if( !gl || !gl.drawingBufferStorage || !gl.drawingBufferToneMapping )
		{
			return 0;
		}
		if( gl.drawingBufferFormat !== gl.RGBA16F )
		{
			try
			{
				gl.getExtension('EXT_color_buffer_float');
				gl.drawingBufferStorage(gl.RGBA16F, gl.drawingBufferWidth, gl.drawingBufferHeight);
				gl.drawingBufferToneMapping({ mode: 'extended' });
			}
			catch( e )
			{
				return 0;
			}
			// (a call the context refuses leaves an error behind, which is the answer and not the engine's to find)
			while( gl.getError() !== gl.NO_ERROR ) {}
		}
		return gl.drawingBufferFormat === gl.RGBA16F ? 1 : 0;
	}) != 0;
}
#endif

void FOpenGLDynamicRHI::PresentHDRFrame(FOpenGLViewport* Viewport,UINT SourceSizeX,UINT SourceSizeY)
{
	SDL_Window* Window = Viewport->GetWindow();
	INT SizeX = 0, SizeY = 0;
	if( !HDRPresenter->BeginFrame(Window,GSystemSettings.bUseVSync,SizeX,SizeY) )
	{
		return;
	}
	GLenum InternalFormat = GL_RGBA8, Format = GL_RGBA, Type = GL_UNSIGNED_BYTE;
	INT BytesPerPixel = 4;
	HDRPresenter->GetImageFormat(InternalFormat,Format,Type,BytesPerPixel);

	// The encoded image, as large as what the presenter shows.
	if( !HDRImageTexture || HDRImageSizeX != SizeX || HDRImageSizeY != SizeY )
	{
		if( HDRImageTexture )
		{
			GL.DeleteFramebuffers(1,&HDRImageFramebuffer);
			GL.DeleteTextures(1,&HDRImageTexture);
		}
		GL.GenTextures(1,&HDRImageTexture);
		GL.ActiveTexture(GL_TEXTURE0);
		GL.BindTexture(GL_TEXTURE_2D,HDRImageTexture);
		GL.TexImage2D(GL_TEXTURE_2D,0,InternalFormat,SizeX,SizeY,0,Format,Type,NULL);
		GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
		GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
		GL.BindTexture(GL_TEXTURE_2D,0);
		GL.GenFramebuffers(1,&HDRImageFramebuffer);
		GL.BindFramebuffer(GL_FRAMEBUFFER,HDRImageFramebuffer);
		GL.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,HDRImageTexture,0);
		HDRImageSizeX = SizeX;
		HDRImageSizeY = SizeY;
	}

	// The frame as large as fits, black beside it; its top row is the image's first, as the presenter takes it.
	INT FitX, FitY, FitSizeX, FitSizeY;
	RHIFitFrameInWindow(SourceSizeX,SourceSizeY,SizeX,SizeY,FitX,FitY,FitSizeX,FitSizeY);
	GL.BindFramebuffer(GL_FRAMEBUFFER,HDRImageFramebuffer);
	GL.Disable(GL_SCISSOR_TEST);
	if( FitSizeX != SizeX || FitSizeY != SizeY )
	{
		GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
		GL.ClearColor(0.0f,0.0f,0.0f,1.0f);
		GL.Clear(GL_COLOR_BUFFER_BIT);
	}
	FOpenGLTextureBase* Frame = BackBuffer->Texture2D;
	const UBOOL bSameSize = FitSizeX == (INT)SourceSizeX && FitSizeY == (INT)SourceSizeY;
	DrawHDREncodeQuad(Frame,0.0f,0.0f,(FLOAT)SourceSizeX / Frame->SizeX,(FLOAT)SourceSizeY / Frame->SizeY,FitX,FitY,FitSizeX,FitSizeY,!bSameSize,HDRPresenter->GetOutput());

	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,HDRImageFramebuffer);
	GL.ReadPixels(0,0,SizeX,SizeY,Format,Type,HDRPresenter->GetPixelBuffer(Window));
	GL.BindFramebuffer(GL_FRAMEBUFFER,0);
	HDRPresenter->EndFrame(Window);
}

/*-----------------------------------------------------------------------------
	The encode pass.
-----------------------------------------------------------------------------*/

static const ANSICHAR* GHDRVertexText =
	"in vec2 a_pos;\n"
	"uniform vec4 u_uv;\n"
	"out vec2 v_uv;\n"
	"out vec2 v_pos;\n"
	"void main()\n"
	"{\n"
	"	v_uv = u_uv.xy + a_pos * u_uv.zw;\n"
	"	v_pos = a_pos;\n"
	"	gl_Position = vec4(a_pos * 2.0 - 1.0, 0.0, 1.0);\n"
	"}\n";

static const ANSICHAR* GHDRPixelText =
	"uniform sampler2D u_tex;\n"
	// x: paper white in nits, y: the display's peak in nits, z: the output (EHDROutput), w: the gamma to decode with
	"uniform vec4 u_values;\n"
	// The test pattern (UT3HDR.h): [0] x 1 to show it, y the desktop's white in nits (0: none); [1] to [3] its
	// gradient, boxes and whites, x, y, width, height in fractions of the frame from its top left
	"uniform vec4 u_pattern[4];\n"
	"uniform vec4 u_uv;\n"
	"in vec2 v_uv;\n"
	"in vec2 v_pos;\n"
	"out vec4 o_color;\n"
	// SMPTE ST 2084's inverse EOTF: nits to a signal of 0 to 1.
	"vec3 pq(vec3 nits)\n"
	"{\n"
	"	vec3 p = pow(clamp(nits / 10000.0, 0.0, 1.0), vec3(0.1593017578125));\n"
	"	return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375));\n"
	"}\n"
	"vec3 srgb(vec3 c)\n"
	"{\n"
	"	return mix(12.92 * c, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));\n"
	"}\n"
	// PQ's EOTF: a signal of 0 to 1 to nits.
	"float pqnits(float e)\n"
	"{\n"
	"	float p = pow(clamp(e, 0.0, 1.0), 1.0 / 78.84375);\n"
	"	return 10000.0 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125);\n"
	"}\n"
	// Where a point of the frame is in a part of the picture, (0, 0) to (1, 1) inside it.
	"vec2 inpart(vec2 f, vec4 r)\n"
	"{\n"
	"	return (f - r.xy) / max(r.zw, vec2(1e-6));\n"
	"}\n"
	"bool inside(vec2 p)\n"
	"{\n"
	"	return all(greaterThanEqual(p, vec2(0.0))) && all(lessThan(p, vec2(1.0)));\n"
	"}\n"
	"void main()\n"
	"{\n"
	// The frame as an SDR display would show it, paper white at its nits, nothing above the display's peak.
	"	vec3 nits = min(pow(max(texture(u_tex, v_uv).rgb, 0.0), vec3(u_values.w)) * u_values.x, u_values.y);\n"
	"	if( u_pattern[0].x > 0.5 )\n"
	"	{\n"
	// The test pattern's light parts, on the panel the canvas drew (the frame's top row is v_uv's first
	// when the quad is drawn the frame's way up, its last when it is turned over).
	"		vec2 f = vec2(v_pos.x, u_uv.w < 0.0 ? 1.0 - v_pos.y : v_pos.y);\n"
	// A gradient from paper white to the peak that is set, in even steps of PQ's signal: a display whose own peak
	// is lower shows its end flat.
	"		vec2 g = inpart(f, u_pattern[1]);\n"
	"		if( inside(g) )\n"
	"		{\n"
	"			nits = vec3(pqnits(mix(pq(vec3(u_values.x)).x, pq(vec3(u_values.y)).x, g.x)));\n"
	"		}\n"
	// A box as bright as a signal can say, which a display shows at its own peak, and in it a box at the peak that
	// is set: it is lost in the outer one when the setting is at the display's peak or above.
	"		vec2 b = inpart(f, u_pattern[2]);\n"
	"		if( inside(b) )\n"
	"		{\n"
	"			nits = vec3(max(abs(b.x - 0.5), abs(b.y - 0.5)) < 0.2 ? u_values.y : 10000.0);\n"
	"		}\n"
	// Paper white beside the desktop's white, a gap between.
	"		vec2 w = inpart(f, u_pattern[3]);\n"
	"		if( u_pattern[0].y > 0.0 && inside(w) && abs(w.x - 0.5) > 0.03 )\n"
	"		{\n"
	"			nits = vec3(w.x < 0.5 ? u_values.x : u_pattern[0].y);\n"
	"		}\n"
	"	}\n"
	"	vec3 c;\n"
	"	if( u_values.z < 1.5 )\n"
	"	{\n"
	// (an SDR window: the colours as they were, cut off at paper white)
	"		c = min(pow(nits / u_values.x, vec3(1.0 / u_values.w)), 1.0);\n"
	"	}\n"
	"	else if( u_values.z < 2.5 )\n"
	"	{\n"
	// (HDR10: BT.709's primaries in BT.2020's, then PQ)
	"		c = pq(mat3(0.627404, 0.069097, 0.016391, 0.329283, 0.919540, 0.088013, 0.043313, 0.011362, 0.895595) * nits);\n"
	"	}\n"
	"	else if( u_values.z < 3.5 )\n"
	"	{\n"
	// (scRGB: linear, 1.0 at 80 nits)
	"		c = nits / 80.0;\n"
	"	}\n"
	"	else\n"
	"	{\n"
	// (a page: up to its SDR white the colours as they were, above it sRGB's curve carried on)
	"		vec3 l = nits / u_values.x;\n"
	"		c = mix(pow(l, vec3(1.0 / u_values.w)), srgb(l), step(vec3(1.0), l));\n"
	"	}\n"
	"	o_color = vec4(c, 1.0);\n"
	"}\n";

void FOpenGLDynamicRHI::DrawHDREncodeQuad(FOpenGLTextureBase* Source,FLOAT U0,FLOAT V0,FLOAT U1,FLOAT V1,INT X,INT Y,INT SizeX,INT SizeY,UBOOL bLinear,EHDROutput Output)
{
	if( !HDRProgram )
	{
		const ANSICHAR* Version = GOpenGLES ? "#version 300 es\nprecision highp float;\n" : "#version 330 core\n";
		const ANSICHAR* VertexTexts[2] = { Version, GHDRVertexText };
		const ANSICHAR* PixelTexts[2] = { Version, GHDRPixelText };
		const GLuint VertexShader = GL.CreateShader(GL_VERTEX_SHADER);
		GL.ShaderSource(VertexShader,2,VertexTexts,NULL);
		GL.CompileShader(VertexShader);
		const GLuint PixelShader = GL.CreateShader(GL_FRAGMENT_SHADER);
		GL.ShaderSource(PixelShader,2,PixelTexts,NULL);
		GL.CompileShader(PixelShader);
		HDRProgram = GL.CreateProgram();
		GL.AttachShader(HDRProgram,VertexShader);
		GL.AttachShader(HDRProgram,PixelShader);
		GL.BindAttribLocation(HDRProgram,0,"a_pos");
		GL.LinkProgram(HDRProgram);
		GLint bLinked = 0;
		GL.GetProgramiv(HDRProgram,GL_LINK_STATUS,&bLinked);
		if( !bLinked )
		{
			ANSICHAR Log[1024] = "";
			GL.GetShaderInfoLog(PixelShader,sizeof(Log),NULL,Log);
			appErrorf(TEXT("The OpenGL renderer's HDR encode program does not link: %s"),ANSI_TO_TCHAR(Log));
		}
		GL.DeleteShader(VertexShader);
		GL.DeleteShader(PixelShader);
		GL.UseProgram(HDRProgram);
		GL.Uniform1i(GL.GetUniformLocation(HDRProgram,"u_tex"),0);
		HDRProgramUV = GL.GetUniformLocation(HDRProgram,"u_uv");
		HDRProgramValues = GL.GetUniformLocation(HDRProgram,"u_values");
		HDRProgramPattern = GL.GetUniformLocation(HDRProgram,"u_pattern");
	}
	if( !CopyVertexBuffer )
	{
		static const FLOAT Corners[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
		GL.GenBuffers(1,&CopyVertexBuffer);
		GL.BindBuffer(GL_ARRAY_BUFFER,CopyVertexBuffer);
		GL.BufferData(GL_ARRAY_BUFFER,sizeof(Corners),Corners,GL_STATIC_DRAW);
	}

	// Nothing but the quad: the states the engine set are turned off, and put back (as DrawCopyQuad does).
	static const GLenum Capabilities[4] = { GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_STENCIL_TEST };
	const GLint WasEnabled[4] = { bDepthTestEnabled, bBlendEnabled, bCullEnabled, bStencilTestEnabled };
	for( INT Index=0; Index<4; Index++ )
	{
		if( WasEnabled[Index] )
		{
			GL.Disable(Capabilities[Index]);
		}
	}
	GL.Disable(GL_SCISSOR_TEST);
	GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
	GL.Viewport(X,Y,SizeX,SizeY);

	const FHDRSettings& Settings = HDRGetSettings();
	GL.UseProgram(HDRProgram);
	CurrentProgram = HDRProgram;
	const FLOAT UV[4] = { U0, V0, U1 - U0, V1 - V0 };
	GL.Uniform4fv(HDRProgramUV,1,UV);
	const FLOAT Values[4] = { Settings.PaperWhite, Max(Settings.MaxBrightness,Settings.PaperWhite), (FLOAT)Output, HDR_DISPLAY_GAMMA };
	GL.Uniform4fv(HDRProgramValues,1,Values);
	// (laid out for the frame's size, as the canvas laid out the picture's panel and text)
	FHDRPatternLayout Layout;
	HDRGetPatternLayout(appRound(Abs(U1 - U0) * Source->SizeX),appRound(Abs(V1 - V0) * Source->SizeY),Layout);
	FLOAT Pattern[16] = { Settings.bPattern ? 1.0f : 0.0f, GHDRDesktopWhite, 0.0f, 0.0f };
	appMemcpy(&Pattern[4],Layout.GradientUV,sizeof(Layout.GradientUV));
	appMemcpy(&Pattern[8],Layout.BoxUV,sizeof(Layout.BoxUV));
	appMemcpy(&Pattern[12],Layout.WhitesUV,sizeof(Layout.WhitesUV));
	GL.Uniform4fv(HDRProgramPattern,4,Pattern);
	GL.ActiveTexture(GL_TEXTURE0);
	GL.BindTexture(GL_TEXTURE_2D,Source->Texture);
	FOpenGLSamplerState Sampler;
	Sampler.WrapS = Sampler.WrapT = GL_CLAMP_TO_EDGE;
	Sampler.MinFilter = Sampler.MagFilter = bLinear ? GL_LINEAR : GL_NEAREST;
	ApplySamplerToTexture(Source,&Sampler);

	BindDefaultVertexArray();
	GL.BindBuffer(GL_ARRAY_BUFFER,CopyVertexBuffer);
	GL.VertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,NULL);
	for( INT Location=0; (EnabledAttribMask | 1) >> Location; Location++ )
	{
		const UBOOL bEnabled = (EnabledAttribMask >> Location) & 1;
		if( Location == 0 && !bEnabled )
		{
			GL.EnableVertexAttribArray(0);
		}
		else if( Location != 0 && bEnabled )
		{
			GL.DisableVertexAttribArray(Location);
		}
	}
	EnabledAttribMask = 1;
	GL.DrawArrays(GL_TRIANGLE_STRIP,0,4);

	for( INT Index=0; Index<4; Index++ )
	{
		if( WasEnabled[Index] )
		{
			GL.Enable(Capabilities[Index]);
		}
	}
	if( bScissorEnabled )
	{
		GL.Enable(GL_SCISSOR_TEST);
	}
	GL.ColorMask(
		(ColorWriteMask & CW_RED) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_GREEN) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_BLUE) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_ALPHA) ? GL_TRUE : GL_FALSE);
	GL.Viewport(ViewportX,ViewportY,ViewportSizeX,ViewportSizeY);
}

/*-----------------------------------------------------------------------------
	HDR DUMP: the frame's numbers.
-----------------------------------------------------------------------------*/

void FOpenGLDynamicRHI::DumpHDRFrame(UINT SourceSizeX,UINT SourceSizeY)
{
	FString BaseFilename;
	if( !HDRIsActive() || !HDRTakeDumpRequest( BaseFilename ) )
	{
		return;
	}
	TArray<FLOAT> Pixels;
	Pixels.Add( SourceSizeX * SourceSizeY * 4 );

	// The back buffer as the frame's passes left it: gamma encoded, 1.0 paper white.
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,GetFramebuffer(BackBuffer,NULL));
	GL.ReadPixels(0,0,SourceSizeX,SourceSizeY,GL_RGBA,GL_FLOAT,&Pixels(0));
	HDRWriteFloatMap( *(BaseFilename + TEXT("-back.pfm")), &Pixels(0), SourceSizeX, SourceSizeY );

	// What the encode pass makes of it for each output, top row first as the frame is.
	GLuint Texture = 0, Framebuffer = 0;
	GL.GenTextures(1,&Texture);
	GL.ActiveTexture(GL_TEXTURE0);
	GL.BindTexture(GL_TEXTURE_2D,Texture);
	GL.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,SourceSizeX,SourceSizeY,0,GL_RGBA,GL_FLOAT,NULL);
	GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
	GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
	GL.GenFramebuffers(1,&Framebuffer);
	GL.BindFramebuffer(GL_FRAMEBUFFER,Framebuffer);
	GL.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,Texture,0);
	static const TCHAR* Names[HDRO_Num] = { NULL, TEXT("-preview.pfm"), TEXT("-hdr10.pfm"), TEXT("-scrgb.pfm"), TEXT("-extsrgb.pfm") };
	FOpenGLTextureBase* Frame = BackBuffer->Texture2D;
	for( INT Output = HDRO_Preview; Output < HDRO_Num; Output++ )
	{
		DrawHDREncodeQuad(Frame,0.0f,0.0f,(FLOAT)SourceSizeX / Frame->SizeX,(FLOAT)SourceSizeY / Frame->SizeY,0,0,SourceSizeX,SourceSizeY,FALSE,(EHDROutput)Output);
		GL.ReadPixels(0,0,SourceSizeX,SourceSizeY,GL_RGBA,GL_FLOAT,&Pixels(0));
		HDRWriteFloatMap( *(BaseFilename + Names[Output]), &Pixels(0), SourceSizeX, SourceSizeY );
	}
	GL.BindFramebuffer(GL_FRAMEBUFFER,0);
	GL.DeleteFramebuffers(1,&Framebuffer);
	GL.BindTexture(GL_TEXTURE_2D,0);
	GL.DeleteTextures(1,&Texture);
	OpenGLCheckError(TEXT("DumpHDRFrame"));
}

#endif // UT3_WITH_HDR
