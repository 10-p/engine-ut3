/*=============================================================================
	UT3GLDevice.cpp: OpenGL device RHI implementation: the context, capabilities, viewports and presenting.
=============================================================================*/

#ifdef __EMSCRIPTEN__
#include <emscripten.h>			// (before the engine's headers: they define clock() as a macro)
#include <emscripten/html5.h>
#endif
#include "UT3GLDrvPrivate.h"
#include "../Src/SceneRenderTargets.h"

/*
	In a browser the context is WebGL 2's, made on the engine's thread for the page's canvas (which that thread
	owns) with Emscripten's own calls: SDL's way to a context goes through the page's first thread, where the
	canvas no longer is. SDL keeps the window and the input there. One thread draws; a frame is shown when that
	thread returns to its event loop.
*/
#if PLATFORM_WEB
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE GWebGLContext = 0;
#if UT3_WITH_UNREALED
extern "C" void emscripten_glGetBufferSubData(GLenum Target,GLintptr Offset,GLsizeiptr Size,void* Data);
#endif
#endif

/** A function of the OpenGL library by name. */
static void* OpenGLGetProcAddress(const ANSICHAR* Name)
{
#if PLATFORM_WEB
	return emscripten_webgl_get_proc_address(Name);
#else
	return SDL_GL_GetProcAddress(Name);
#endif
}

/** Whether the context has an extension (named as on the desktop, with "GL_"). */
static UBOOL OpenGLHasExtension(const ANSICHAR* Name)
{
	// -glwithout=<part of a name>[+<part>...]: those extensions count as absent (for trying what the renderer
	// does on a browser or card that lacks them).
	static FString Without;
	static UBOOL bParsed = FALSE;
	if( !bParsed )
	{
		bParsed = TRUE;
		Parse(appCmdLine(),TEXT("glwithout="),Without);
	}
	if( Without.Len() )
	{
		TArray<FString> Parts;
		Without.ParseIntoArray(&Parts,TEXT("+"),TRUE);
		for( INT PartIndex=0; PartIndex<Parts.Num(); PartIndex++ )
		{
			if( FString(ANSI_TO_TCHAR(Name)).InStr(*Parts(PartIndex)) != INDEX_NONE )
			{
				return FALSE;
			}
		}
	}
#if PLATFORM_WEB
	// (WebGL's names have no "GL_"; asking for one turns it on)
	return emscripten_webgl_enable_extension(GWebGLContext,strncmp(Name,"GL_",3) == 0 ? Name + 3 : Name);
#else
	return SDL_GL_ExtensionSupported(Name);
#endif
}

FOpenGLFunctions GL;
FOpenGLFormat GOpenGLFormats[PF_MAX];
FOpenGLDynamicRHI* GOpenGLRHI = NULL;
UBOOL GOpenGLCheckErrors = FALSE;
INT GOpenGLTraceFrames = 0;
INT GOpenGLTracePixelX = -1;
INT GOpenGLTracePixelY = -1;

/**
 * GLTRACE <frames> [<x> <y>]: the trace -gltrace= gives (render targets and draw calls) for that many frames from the
 * next one on, for where the command line cannot be changed once the game runs (a page); each render target left is
 * read at that pixel (its middle without one).
 */
static class FOpenGLTraceExec : public FSelfRegisteringExec
{
public:
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar )
	{
		if( ParseCommand(&Cmd,TEXT("GLTRACE")) )
		{
			FString Frames, PixelX, PixelY;
			ParseToken( Cmd, Frames, FALSE );
			GOpenGLTracePixelX = ParseToken( Cmd, PixelX, FALSE ) ? appAtoi(*PixelX) : -1;
			GOpenGLTracePixelY = ParseToken( Cmd, PixelY, FALSE ) ? appAtoi(*PixelY) : -1;
			GOpenGLTraceFrames = Max( appAtoi(*Frames), 1 );
			Ar.Logf( TEXT("gltrace: the next %i frame(s), pixel %i,%i"), GOpenGLTraceFrames, GOpenGLTracePixelX, GOpenGLTracePixelY );
			return TRUE;
		}
		return FALSE;
	}
} GOpenGLTraceExec;
INT GOpenGLTraceDraws = 0;
INT GOpenGLTraceSkippedDraws = 0;

/** Extra flags of the windows SDL2Drv creates. */
extern Uint32 GSDL2WindowFlags;

/** The rendering thread's hooks (RenderingThread.cpp). */
extern void (*GRHIAcquireThreadOwnership)();
extern void (*GRHIReleaseThreadOwnership)();
extern void (*GRHIWindowSystemClosing)();

FDynamicRHI* UT3GLCreateRHI()
{
	return new FOpenGLDynamicRHI();
}

static UBOOL OpenGLFramesAreWaiting();

static void OpenGLAcquireThreadOwnership()
{
	if( GOpenGLRHI )
	{
		GOpenGLRHI->AcquireThreadOwnership();
	}
}

static void OpenGLReleaseThreadOwnership()
{
	if( GOpenGLRHI )
	{
		GOpenGLRHI->ReleaseThreadOwnership();
	}
}

/** SDL is about to close its windows and to unload the OpenGL library: no resource has anything to delete there. */
static void OpenGLWindowSystemClosing()
{
	OpenGLReleaseThreadOwnership();
	GOpenGLRHI = NULL;
}

void OpenGLCheckError(const TCHAR* Where)
{
	if( OPENGL_CHECKING )
	{
		for( GLenum Error = GL.GetError(); Error != GL_NO_ERROR; Error = GL.GetError() )
		{
			debugf(NAME_Warning,TEXT("OpenGL error 0x%04x at %s"),Error,Where);
		}
	}
}

UBOOL GOpenGLES = FALSE;
UBOOL GOpenGLES2 = FALSE;
UBOOL GOpenGLSimpleSession = FALSE;
UBOOL GOpenGLES3Features = TRUE;

static void SetFormat(EPixelFormat Format,GLenum InternalFormat,GLenum InternalFormatSRGB,GLenum GLFormat,GLenum Type,UBOOL bCompressed,UBOOL bDepth,GLint G = GL_GREEN,GLint B = GL_BLUE,GLint A = GL_ALPHA,GLint R = GL_RED)
{
	FOpenGLFormat& Info = GOpenGLFormats[Format];
	Info.InternalFormat = InternalFormat;
	Info.InternalFormatSRGB = InternalFormatSRGB;
	Info.Format = GLFormat;
	Info.Type = Type;
	Info.bCompressed = bCompressed;
	Info.bDepth = bDepth;
	Info.Swizzle[0] = R;
	Info.Swizzle[1] = G;
	Info.Swizzle[2] = B;
	Info.Swizzle[3] = A;
	Info.bSwapRedBlue = FALSE;
	GPixelFormats[Format].PlatformFormat = InternalFormat;
	GPixelFormats[Format].Supported = InternalFormat != 0;
}

/**
 * OpenGL ES 2.0 names a texture's format once (the internal format is the format), has four-channel colour only, and
 * half-float and float channels by extension; InitContext looks at what the context really has.
 */
static void SetES2Formats()
{
	const GLenum HalfFloat = 0x8D61;	// GL_HALF_FLOAT_OES
	SetFormat( PF_A32B32G32R32F,	GL_RGBA,			GL_RGBA,			GL_RGBA,			GL_FLOAT,			FALSE, FALSE );
	SetFormat( PF_A8R8G8B8,			GL_RGBA,			0x8C42,				GL_RGBA,			GL_UNSIGNED_BYTE,	FALSE, FALSE );	// GL_SRGB_ALPHA_EXT
	GOpenGLFormats[PF_A8R8G8B8].bSwapRedBlue = TRUE;
	SetFormat( PF_G8,				GL_LUMINANCE,		GL_LUMINANCE,		GL_LUMINANCE,		GL_UNSIGNED_BYTE,	FALSE, FALSE );
	SetFormat( PF_FloatRGB,			GL_RGBA,			GL_RGBA,			GL_RGBA,			HalfFloat,			FALSE, FALSE );
	SetFormat( PF_FloatRGBA,		GL_RGBA,			GL_RGBA,			GL_RGBA,			HalfFloat,			FALSE, FALSE );
	SetFormat( PF_R32F,				GL_RGBA,			GL_RGBA,			GL_RGBA,			GL_FLOAT,			FALSE, FALSE );
	SetFormat( PF_G16R16,			GL_RGBA,			GL_RGBA,			GL_RGBA,			HalfFloat,			FALSE, FALSE );
	SetFormat( PF_G16R16F,			GL_RGBA,			GL_RGBA,			GL_RGBA,			HalfFloat,			FALSE, FALSE );
	SetFormat( PF_G32R32F,			GL_RGBA,			GL_RGBA,			GL_RGBA,			GL_FLOAT,			FALSE, FALSE );
	SetFormat( PF_A2B10G10R10,		GL_RGBA,			GL_RGBA,			GL_RGBA,			HalfFloat,			FALSE, FALSE );
	SetFormat( PF_A16B16G16R16,		GL_RGBA,			GL_RGBA,			GL_RGBA,			HalfFloat,			FALSE, FALSE );
	// (render buffers: depth with stencil by extension, OES_packed_depth_stencil)
	SetFormat( PF_DepthStencil,		GL_DEPTH24_STENCIL8,	GL_DEPTH24_STENCIL8,	GL_DEPTH_STENCIL,	GL_UNSIGNED_INT_24_8,	FALSE, TRUE );
	SetFormat( PF_ShadowDepth,		GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT,	FALSE, TRUE );
	SetFormat( PF_FilteredShadowDepth, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, FALSE, TRUE );
	SetFormat( PF_D24,				GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT,	FALSE, TRUE );
}

FOpenGLDynamicRHI::FOpenGLDynamicRHI(UBOOL bSimpleSession,INT SimpleLevel):
	Context(NULL),
	DeviceWindow(NULL),
	DrawWindow(NULL),
	DeviceSizeX(0),
	DeviceSizeY(0),
	VertexArray(0),
	UPVertexBuffer(0),
	UPIndexBuffer(0),
	CurrentFramebuffer(0),
	ScratchReadFramebuffer(0),
	ScratchDrawFramebuffer(0),
	CopyProgram(0),
	CopyProgramUV(-1),
	CopyVertexBuffer(0),
#if UT3_WITH_HDR
	HDRProgram(0),
	HDRProgramUV(-1),
	HDRProgramValues(-1),
	HDRProgramPattern(-1),
	HDRPresenter(NULL),
	HDRImageTexture(0),
	HDRImageFramebuffer(0),
	HDRImageSizeX(0),
	HDRImageSizeY(0),
#if PLATFORM_ANDROID
	HDRAndroidSurface(NULL),
	HDRAndroidPeak(0.0f),
	HDRAndroidSurfaceBits(8),
#endif
#endif
	UnusedClearFramebuffer(0),
	UnusedClearFlags(0),
	UnusedClearDepth(1.0f),
	UnusedClearStencil(0),
	UnusedClearX(0),
	UnusedClearY(0),
	UnusedClearSizeX(0),
	UnusedClearSizeY(0),
	ProgramGeneration(1),
	CurrentProgram(0),
	bProgramCacheDirty(FALSE),
	bProgramCacheEnabled(TRUE),
	LastProgramCacheSaveTime(0.0),
	DriverHash(0),
	NumProgramsCompiled(0),
	NumProgramsFromBinaries(0),
	NumProgramsLinkedAhead(0),
	NumEndedFrames(0),
	ProgramCompileSeconds(0.0),
	ProgramBinarySeconds(0.0),
	LongestProgramSeconds(0.0),
	VertexConstantsSerial(1),
	PixelConstantsSerial(1),
	PosFixSerial(1),
	AlphaTestSerial(1),
	bParallelShaderCompile(FALSE),
	NextWantedProgram(0),
	WantedProgramsAskedFrame(~0u),
	NewProgramsPerFrame(0),
	FinishAheadMsPerFrame(0),
	bLimitNewPrograms(FALSE),
	bFinishAhead(FALSE),
	bFinishingAhead(FALSE),
	NumProgramsFinishedAhead(0),
	NumNewProgramsThisFrame(0),
	HeldBackSince(0.0),
	HeldBackFrames(0),
	bHeldBackThisFrame(FALSE),
	AheadLinksBehind(0),
	AheadLinksAllowedBehind(32),
	AheadBatchStartTime(0.0),
	AheadLoadFrame(~0u),
	AheadLoadStartTime(0.0),
	AheadLoadStartCount(0),
	bContextLossNoted(FALSE),
	AheadLinkWaitSeconds(0.0),
	NumAheadLinkWaits(0),
	NumFrameFences(0),
	MaxFramesWaiting(0),
	FramesHeldSince(0.0),
	CurrentVertexArray(NULL),
	IndexBufferGeneration(0),
	bRasterizerStateKnown(FALSE),
	EnabledAttribMask(0),
	InstancedAttribMask(0),
	AttribValuesSet(0),
	PendingInstances(1),
	ViewportX(0), ViewportY(0), ViewportSizeX(0), ViewportSizeY(0),
	bScissorEnabled(FALSE),
	bDepthTestEnabled(FALSE),
	bBlendEnabled(FALSE),
	bCullEnabled(FALSE),
	bStencilTestEnabled(FALSE),
	ScissorX(0), ScissorY(0), ScissorSizeX(0), ScissorSizeY(0),
	ColorWriteMask(CW_RGBA),
	bDepthWriteEnabled(TRUE),
	StencilWriteMask(0xFFFFFFFF),
	MaxAnisotropy(1.0f),
	MaxSamples(1),
	PendingBegunDrawPrimitiveUP(FALSE),
	PendingNumVertices(0),
	PendingVertexDataStride(0),
	PendingPrimitiveType(0),
	PendingNumPrimitives(0),
	PendingMinVertexIndex(0),
	PendingIndexDataStride(0),
	PendingNumIndices(0)
{
	// This should be called once at the start 
	check( IsInGameThread() );
	check( !GIsThreadedRendering );

	GOpenGLRHI = this;
	GOpenGLCheckErrors = ParseParam(appCmdLine(),TEXT("glcheck"));
	Parse(appCmdLine(),TEXT("gltrace="),GOpenGLTraceFrames);
	appMemzero(VertexConstants,sizeof(VertexConstants));
	appMemzero(PixelConstants,sizeof(PixelConstants));
	appMemzero(PosFix,sizeof(PosFix));
	appMemzero(TraceUnitTexture,sizeof(TraceUnitTexture));
	appMemzero(TraceUnitSizeX,sizeof(TraceUnitSizeX));
	appMemzero(TraceUnitSizeY,sizeof(TraceUnitSizeY));
	appMemzero(bTraceUnitNoTexture,sizeof(bTraceUnitNoTexture));
	TracePrimitives = TraceIndexBuffer = 0;
	appMemzero(AlphaTest,sizeof(AlphaTest));
	appMemzero(&GL,sizeof(GL));

#if PLATFORM_UNIX && !PLATFORM_WEB
	// The editor's viewports are X11 child windows of the toolkit's (SDL2ChildWindowX11.cpp): on a Wayland
	// desktop both go through its X server.
	if( GIsEditor && !GIsUCC )
	{
		SDL_setenv("SDL_VIDEODRIVER","x11",1);
	}
#endif
	// The simple renderer's session is OpenGL ES's: 2.0 at its GLES2 level, 3.0 at GLES3 (2.0 where the driver has no
	// 3.0, InitContext). A page's context is WebGL 2 at either level; GLES2 there leaves OpenGL ES 3.0's features off.
	GOpenGLSimpleSession = bSimpleSession;
	GOpenGLES2 = bSimpleSession && SimpleLevel < 3 && !PLATFORM_WEB;
	GOpenGLES3Features = !(bSimpleSession && SimpleLevel < 3);
	GOpenGLES = PLATFORM_WEB || PLATFORM_ANDROID || bSimpleSession || ParseParam(appCmdLine(),TEXT("gles"));
#if UT3_WITH_HDR
	// HDR output (UT3HDR.h): how the frame leaves is settled before the first window is made, and with it which of
	// SDL's video drivers this run is on.
	InitHDROutput();
#endif
	// The windows of this run are OpenGL windows; the context is made with the first of them.
	if( SDL_InitSubSystem(SDL_INIT_VIDEO) != 0 )
	{
		appErrorf(TEXT("SDL cannot open a display for the OpenGL renderer (%s). -nullrhi runs without one."),UTF8_TO_TCHAR(SDL_GetError()));
	}
#if !PLATFORM_WEB
	if( GOpenGLES )
	{
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,GOpenGLES2 ? 2 : 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
	}
	else
	{
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3);
	}
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
	// the window's own buffer only takes the finished frame
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE,0);
#if UT3_WITH_HDR && PLATFORM_ANDROID
	// (the window's surface for an HDR output: ten bits for HDR10, half floats for scRGB; InitHDROutput found one)
	if( (HDRGetOutput() == HDRO_HDR10 || HDRGetOutput() == HDRO_scRGB) && HDRAndroidSurfaceBits > 8 )
	{
		const UBOOL bFloat = HDRGetOutput() == HDRO_scRGB;
		SDL_GL_SetAttribute(SDL_GL_RED_SIZE,bFloat ? 16 : 10);
		SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE,bFloat ? 16 : 10);
		SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE,bFloat ? 16 : 10);
		SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,bFloat ? 16 : 2);
		SDL_GL_SetAttribute(SDL_GL_FLOATBUFFERS,bFloat ? 1 : 0);
	}
#endif
	GSDL2WindowFlags |= SDL_WINDOW_OPENGL;
#if UT3_WITH_HDR
	if( HDRPresenter )
	{
		// (a window the presenter shows in is its kind of window: the context stays with the device's own window)
		GSDL2WindowFlags = (GSDL2WindowFlags & ~SDL_WINDOW_OPENGL) | HDRPresenter->GetWindowFlags();
	}
#endif
#endif

	GRHIAcquireThreadOwnership = OpenGLAcquireThreadOwnership;
	GRHIReleaseThreadOwnership = OpenGLReleaseThreadOwnership;
	GRHIWindowSystemClosing = OpenGLWindowSystemClosing;

	// The game's shaders as they are: Direct3D 9 shader model 3 bytecode, and Direct3D's pixel centres.
	GRHIShaderPlatform = SP_PCD3D_SM3;
	GCurrentMaterialPlatform = GetMaterialPlatform(GRHIShaderPlatform);
	GPixelCenterOffset = 0.5f;

	// Scene depth is read from a colour target (reading depth itself needs shaders written for it). Shadow depth
	// is a depth texture sampled with comparison, Direct3D's hardware shadow filtering, for which retail has
	// shaders: OpenGL 3.3 and OpenGL ES 3.0 have such samplers, OpenGL ES 2.0 has not, and the simple renderer draws
	// no shadow projection. -NOHWPCF takes the colour target and the shaders that compare by hand.
	GSupportsDepthTextures = FALSE;
	GSupportsHardwarePCF = !GOpenGLSimpleSession && !ParseParam(appCmdLine(),TEXT("NOHWPCF"));
	GSupportsFetch4 = FALSE;
	// OpenGL ES's occlusion queries say whether any sample passed, and count none.
	GRHIOcclusionQueriesCountPixels = !GOpenGLES;
	GSupportsFPFiltering = TRUE;
	// (instanced draws and per-instance attributes are in OpenGL 3.3 and in OpenGL ES 3.0)
	GSupportsVertexInstancing = !GOpenGLES2;
	GVertexElementsCanShareStreamOffset = TRUE;

	GVertexElementTypeSupport.SetSupported( VET_PackedNormal, TRUE );
	GVertexElementTypeSupport.SetSupported( VET_UByte4, TRUE );
	GVertexElementTypeSupport.SetSupported( VET_UByte4N, TRUE );
	GVertexElementTypeSupport.SetSupported( VET_Short2N, TRUE );
	// (OpenGL ES 2.0 has no half floats in a vertex stream: the simple renderer, whose session may fall back to it
	// once meshes are loaded, has the engine make them floats when it loads a mesh)
	GVertexElementTypeSupport.SetSupported( VET_Half2, !GOpenGLSimpleSession );

	// Pixel formats. A sampler reads 1 for the components a format lacks, as Direct3D gives it.
	appMemzero(GOpenGLFormats,sizeof(GOpenGLFormats));
	for( INT FormatIndex=0; FormatIndex<PF_MAX; FormatIndex++ )
	{
		GPixelFormats[FormatIndex].PlatformFormat = 0;
	}
	SetFormat( PF_A32B32G32R32F,	GL_RGBA32F,				GL_RGBA32F,				GL_RGBA,			GL_FLOAT,							FALSE, FALSE );
	SetFormat( PF_A8R8G8B8,			GL_RGBA8,				GL_SRGB8_ALPHA8,		GL_BGRA,			GL_UNSIGNED_INT_8_8_8_8_REV,		FALSE, FALSE );
	SetFormat( PF_G8,				GL_R8,					GL_R8,					GL_RED,				GL_UNSIGNED_BYTE,					FALSE, FALSE, GL_RED, GL_RED, GL_ONE );
	SetFormat( PF_DXT1,				GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT, GL_RGBA, GL_UNSIGNED_BYTE,	TRUE,  FALSE );
	SetFormat( PF_DXT3,				GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT, GL_RGBA, GL_UNSIGNED_BYTE,	TRUE,  FALSE );
	SetFormat( PF_DXT5,				GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT, GL_RGBA, GL_UNSIGNED_BYTE,	TRUE,  FALSE );
	SetFormat( PF_FloatRGB,			GL_RGBA16F,				GL_RGBA16F,				GL_RGBA,			GL_HALF_FLOAT,						FALSE, FALSE );
	SetFormat( PF_FloatRGBA,		GL_RGBA16F,				GL_RGBA16F,				GL_RGBA,			GL_HALF_FLOAT,						FALSE, FALSE );
	SetFormat( PF_DepthStencil,		GL_DEPTH24_STENCIL8,	GL_DEPTH24_STENCIL8,	GL_DEPTH_STENCIL,	GL_UNSIGNED_INT_24_8,				FALSE, TRUE );
	SetFormat( PF_ShadowDepth,		GL_DEPTH_COMPONENT24,	GL_DEPTH_COMPONENT24,	GL_DEPTH_COMPONENT,	GL_UNSIGNED_INT,					FALSE, TRUE );
	SetFormat( PF_FilteredShadowDepth, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT24,	GL_DEPTH_COMPONENT,	GL_UNSIGNED_INT,					FALSE, TRUE );
	SetFormat( PF_D24,				GL_DEPTH_COMPONENT24,	GL_DEPTH_COMPONENT24,	GL_DEPTH_COMPONENT,	GL_UNSIGNED_INT,					FALSE, TRUE );
	SetFormat( PF_R32F,				GL_R32F,				GL_R32F,				GL_RED,				GL_FLOAT,							FALSE, FALSE, GL_ONE, GL_ONE, GL_ONE );
	SetFormat( PF_G16R16,			GL_RG16,				GL_RG16,				GL_RG,				GL_UNSIGNED_SHORT,					FALSE, FALSE, GL_GREEN, GL_ONE, GL_ONE );
	SetFormat( PF_G16R16F,			GL_RG16F,				GL_RG16F,				GL_RG,				GL_HALF_FLOAT,						FALSE, FALSE, GL_GREEN, GL_ONE, GL_ONE );
	SetFormat( PF_G32R32F,			GL_RG32F,				GL_RG32F,				GL_RG,				GL_FLOAT,							FALSE, FALSE, GL_GREEN, GL_ONE, GL_ONE );
	SetFormat( PF_A2B10G10R10,		GL_RGB10_A2,			GL_RGB10_A2,			GL_RGBA,			GL_UNSIGNED_INT_2_10_10_10_REV,		FALSE, FALSE );
	SetFormat( PF_A16B16G16R16,		GL_RGBA16,				GL_RGBA16,				GL_RGBA,			GL_UNSIGNED_SHORT,					FALSE, FALSE );
#if PLATFORM_WEB
	// WebGL 2 has no swizzle to make red, red, red, 1 of a one-channel texture; it has luminance, which reads so.
	SetFormat( PF_G8,				GL_LUMINANCE,			GL_LUMINANCE,			GL_LUMINANCE,		GL_UNSIGNED_BYTE,					FALSE, FALSE );
#endif
	if( GOpenGLES )
	{
		// no GL_BGRA there: the bytes are swapped when a level is uploaded
		GOpenGLFormats[PF_A8R8G8B8].Format = GL_RGBA;
		GOpenGLFormats[PF_A8R8G8B8].Type = GL_UNSIGNED_BYTE;
		GOpenGLFormats[PF_A8R8G8B8].bSwapRedBlue = TRUE;
	}
	if( GOpenGLES2 )
	{
		SetES2Formats();
	}
	GPixelFormats[PF_FloatRGB].BlockBytes = 8;
	GPixelFormats[PF_FloatRGBA].BlockBytes = 8;
	GPixelFormats[PF_UYVY].Supported = 0;
}

FOpenGLDynamicRHI::~FOpenGLDynamicRHI()
{
	check(IsInGameThread() && IsInRenderingThread());

	if( GIsRHIInitialized )
	{
		// Ask all initialized FRenderResources to release their RHI resources.
		for(TLinkedList<FRenderResource*>::TIterator ResourceIt(FRenderResource::GetResourceList());ResourceIt;ResourceIt.Next())
		{
			ResourceIt->ReleaseRHI();
		}
		for(TLinkedList<FRenderResource*>::TIterator ResourceIt(FRenderResource::GetResourceList());ResourceIt;ResourceIt.Next())
		{
			ResourceIt->ReleaseDynamicRHI();
		}
		GIsRHIInitialized = FALSE;
	}
	// (their vertex array objects go while the context is there)
	VertexDeclarations.Empty();

	CurrentBoundShaderState = NULL;
	CurrentRenderTarget = NULL;
	CurrentDepthTarget = NULL;
	for( INT StreamIndex=0; StreamIndex<MAX_STREAMS; StreamIndex++ )
	{
		Streams[StreamIndex].VertexBuffer = NULL;
		Streams[StreamIndex].bInstanceData = FALSE;
		Streams[StreamIndex].NumInstances = 1;
	}
	BackBuffer = NULL;
#if UT3_WITH_HDR
	HDRSetBackBuffer( NULL );
	delete HDRPresenter;
	HDRPresenter = NULL;
#endif

	GRHIAcquireThreadOwnership = NULL;
	GRHIReleaseThreadOwnership = NULL;
	GRHIWindowSystemClosing = NULL;
	GRHIFramesAreWaiting = NULL;
	if( Context )
	{
		for( TMap<FOpenGLProgramKey,FOpenGLProgram*>::TIterator It(Programs); It; ++It )
		{
			GL.DeleteProgram(It.Value()->Program);
			delete It.Value();
		}
		Programs.Empty();
		WantedPrograms.Empty();
		DeadPrograms.Empty();
#if PLATFORM_WEB
		emscripten_webgl_destroy_context(GWebGLContext);
		GWebGLContext = 0;
#else
		SDL_GL_MakeCurrent(DeviceWindow,NULL);
		SDL_GL_DeleteContext(Context);
#endif
		Context = NULL;
	}
	if( DeviceWindow && !PLATFORM_ANDROID )
	{
		SDL_DestroyWindow(DeviceWindow);
	}
	DeviceWindow = NULL;
	GOpenGLRHI = NULL;
}

void FOpenGLDynamicRHI::AcquireThreadOwnership()
{
#if !PLATFORM_WEB
	if( Context && SDL_GL_MakeCurrent(DrawWindow ? DrawWindow : DeviceWindow,Context) != 0 )
	{
		debugf(NAME_Warning,TEXT("The OpenGL context could not be made current: %s"),UTF8_TO_TCHAR(SDL_GetError()));
	}
#endif
}

void FOpenGLDynamicRHI::ReleaseThreadOwnership()
{
#if !PLATFORM_WEB
	if( Context )
	{
		SDL_GL_MakeCurrent(DeviceWindow,NULL);
	}
#endif
}

void FOpenGLDynamicRHI::OnWindowClosing(SDL_Window* Window)
{
	// (called on the game thread, with the rendering thread stopped: the context is this thread's)
#if UT3_WITH_HDR
	if( HDRPresenter )
	{
		HDRPresenter->OnWindowClosing(Window);
	}
#endif
#if !PLATFORM_WEB
	if( Context && DrawWindow == Window )
	{
		DrawWindow = NULL;
		SDL_GL_MakeCurrent(DeviceWindow,Context);
	}
	if( Context && DeviceWindow == Window )
	{
		// (Android: the context's window is the game's, which is going)
		SDL_GL_MakeCurrent(Window,NULL);
		DeviceWindow = NULL;
	}
#endif
	// (the last moment of a run at which the renderer is told anything)
	SaveProgramCache(TRUE);
}

/** -glcheck: a message of the driver's about a call (errors only, and each text a few times). */
static void APIENTRY OpenGLDebugMessage(GLenum Source,GLenum Type,GLuint Id,GLenum Severity,GLsizei Length,const GLchar* Message,const void*)
{
	static TMap<FString,INT> Seen;
	if( Type == 0x824C /*GL_DEBUG_TYPE_ERROR*/ && GLog )
	{
		const FString Text = ANSI_TO_TCHAR(Message);
		INT* Counted = Seen.Find(Text);
		const INT Count = Counted ? *Counted : 0;
		Seen.Set(*Text,Count + 1);
		if( Count < 3 )
		{
			debugf(NAME_Warning,TEXT("glcheck: the driver says: %s"),*Text);
		}
	}
}

/** The functions of the table that OpenGL ES 3.0 does not have. */
static UBOOL IsDesktopOnlyFunction(const ANSICHAR* Name)
{
	static const ANSICHAR* Names[] = { "PolygonMode", "DepthRange", "ClearDepth", "GetTexImage", "GetCompressedTexImage", "GetBufferSubData" };
	for( INT Index=0; Index<ARRAY_COUNT(Names); Index++ )
	{
		if( strcmp(Name,Names[Index]) == 0 )
		{
			return TRUE;
		}
	}
	return FALSE;
}

/** Functions of OpenGL ES 3.0 that an OpenGL ES 2.0 context lacks (a driver may still answer to their names). */
static UBOOL IsES3OnlyFunction(const ANSICHAR* Name)
{
	static const ANSICHAR* Names[] =
	{
		"GenSamplers", "DeleteSamplers", "BindSampler", "SamplerParameteri", "SamplerParameterf",
		"DrawBuffers", "ReadBuffer", "BlitFramebuffer", "RenderbufferStorageMultisample",
		"GenVertexArrays", "BindVertexArray", "DeleteVertexArrays", "VertexAttribDivisor", "DrawElementsInstanced",
		"GenQueries", "DeleteQueries", "BeginQuery", "EndQuery", "GetQueryObjectuiv",
	};
	for( INT Index=0; Index<ARRAY_COUNT(Names); Index++ )
	{
		if( strcmp(Name,Names[Index]) == 0 )
		{
			return TRUE;
		}
	}
	return FALSE;
}

void FOpenGLDynamicRHI::InitContext()
{
	check(!Context);
#if PLATFORM_WEB
	EmscriptenWebGLContextAttributes Attributes;
	emscripten_webgl_init_context_attributes(&Attributes);
	// (WebGL 2 for both renderers; the simple renderer's GLES2 level is a clamp inside it)
	Attributes.majorVersion = 2;
	Attributes.minorVersion = 0;
	// the canvas only takes the finished frame; where the editor's views share it, it is see-through around them
	const TCHAR* CommandLine = appCmdLine();
	FString FirstToken;
	const UBOOL bViewsShareCanvas = ParseToken(CommandLine,FirstToken,FALSE) && appStricmp(*FirstToken,TEXT("editor")) == 0;
	Attributes.alpha = bViewsShareCanvas ? 1 : 0;
#if UT3_WITH_HDR
	// (a browser gives a floating point drawing buffer, an HDR frame's, only to a canvas with an alpha channel)
	if( HDRGetOutput() == HDRO_ExtendedSRGB )
	{
		Attributes.alpha = 1;
	}
#endif
	Attributes.depth = 0;
	Attributes.stencil = 0;
	Attributes.antialias = 0;
	Attributes.premultipliedAlpha = 0;
	Attributes.enableExtensionsByDefault = 1;
	GWebGLContext = emscripten_webgl_create_context("#canvas",&Attributes);
	if( GWebGLContext <= 0 )
	{
		appErrorf(TEXT("The browser gave no WebGL 2 context for the page's canvas (%i). -nullrhi runs without one."),(INT)GWebGLContext);
	}
	emscripten_webgl_make_context_current(GWebGLContext);
	Context = (SDL_GLContext)(PTRINT)GWebGLContext;
#if UT3_WITH_HDR
	if( HDRGetOutput() == HDRO_ExtendedSRGB )
	{
		if( SetPageHDRDrawingBuffer() )
		{
			debugf(NAME_Init,TEXT("HDR: the page's canvas has a floating point drawing buffer, shown beyond the page's white"));
		}
		else
		{
			// (the frame stays an HDR one, shown cut off at the page's white: the canvas has its alpha channel now)
			HDRSetOutput( HDRO_Preview, TEXT("the browser gave the canvas no HDR drawing buffer") );
		}
	}
#endif
#elif PLATFORM_ANDROID
	// (Android has one window, the game's: the context is made on the first viewport's)
	DeviceWindow = Viewports.Num() ? Viewports(0)->GetWindow() : NULL;
	Context = DeviceWindow ? SDL_GL_CreateContext(DeviceWindow) : NULL;
#else
	DeviceWindow = SDL_CreateWindow("",0,0,16,16,SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	Context = DeviceWindow ? SDL_GL_CreateContext(DeviceWindow) : NULL;
#endif
#if !PLATFORM_WEB
	if( !Context && GOpenGLSimpleSession && !GOpenGLES2 )
	{
		// A driver without OpenGL ES 3.0: the simple renderer's GLES2 level, in OpenGL ES 2.0.
		debugf(NAME_Init,TEXT("SimpleGL renderer: no OpenGL ES 3.0 context (%s); OpenGL ES 2.0"),UTF8_TO_TCHAR(SDL_GetError()));
		GOpenGLES2 = TRUE;
		GOpenGLES3Features = FALSE;
		SetES2Formats();
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
#if !PLATFORM_ANDROID
		if( DeviceWindow )
		{
			SDL_DestroyWindow(DeviceWindow);
		}
		DeviceWindow = SDL_CreateWindow("",0,0,16,16,SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
#endif
		Context = DeviceWindow ? SDL_GL_CreateContext(DeviceWindow) : NULL;
	}
#endif
	if( !Context )
	{
		appErrorf(TEXT("No %s context: %s"),GOpenGLES2 ? TEXT("OpenGL ES 2.0") : GOpenGLES ? TEXT("OpenGL ES 3.0") : TEXT("OpenGL 3.3 core"),UTF8_TO_TCHAR(SDL_GetError()));
	}

	// Look the functions up. (OpenGL ES has not all of them: those are not called there, see GOpenGLES.)
#define UT3GL_LOAD(Result, Name, Parameters) \
	*(void**)&GL.Name = OpenGLGetProcAddress("gl" #Name); \
	if( GOpenGLES2 && IsES3OnlyFunction(#Name) ) { *(void**)&GL.Name = NULL; } \
	else if( !GL.Name && !(GOpenGLES && IsDesktopOnlyFunction(#Name)) ) { appErrorf(TEXT("The OpenGL driver has no gl%s"),TEXT(#Name)); }
	UT3GL_FUNCTIONS(UT3GL_LOAD)
#undef UT3GL_LOAD
	*(void**)&GL.DepthRangef = OpenGLGetProcAddress("glDepthRangef");
	*(void**)&GL.ClearDepthf = OpenGLGetProcAddress("glClearDepthf");
	*(void**)&GL.MapBufferRange = OpenGLGetProcAddress("glMapBufferRange");
	*(void**)&GL.FenceSync = GOpenGLES3Features ? OpenGLGetProcAddress("glFenceSync") : NULL;
	*(void**)&GL.ClientWaitSync = GOpenGLES3Features ? OpenGLGetProcAddress("glClientWaitSync") : NULL;
	*(void**)&GL.DeleteSync = GOpenGLES3Features ? OpenGLGetProcAddress("glDeleteSync") : NULL;
	*(void**)&GL.UnmapBuffer = OpenGLGetProcAddress("glUnmapBuffer");
	if( GOpenGLES )
	{
		// (a desktop driver hands these out for any context; they are errors in an OpenGL ES one)
		GL.PolygonMode = NULL;
		GL.DepthRange = NULL;
		GL.ClearDepth = NULL;
		GL.GetTexImage = NULL;
		GL.GetCompressedTexImage = NULL;
#if !PLATFORM_WEB
		GL.GetBufferSubData = NULL;
#elif UT3_WITH_UNREALED
		// (WebGL 2 has it, Emscripten's table of function names does not: the editor's wireframe views read indices)
		GL.GetBufferSubData = emscripten_glGetBufferSubData;
#endif
	}
	*(void**)&GL.TexStorage2D = OpenGLGetProcAddress("glTexStorage2D");
	*(void**)&GL.GetProgramBinary = OpenGLGetProcAddress("glGetProgramBinary");
	*(void**)&GL.ProgramBinary = OpenGLGetProcAddress("glProgramBinary");
	*(void**)&GL.ProgramParameteri = OpenGLGetProcAddress("glProgramParameteri");
	if( GOpenGLES2 )
	{
		GL.MapBufferRange = NULL;
		GL.UnmapBuffer = NULL;
		GL.GetBufferSubData = NULL;
		GL.TexStorage2D = NULL;
		GL.GetProgramBinary = NULL;
		GL.ProgramBinary = NULL;
		GL.ProgramParameteri = NULL;

		// Instanced draws are an extension there (or the driver's context is a later OpenGL ES, as desktop drivers
		// give): with them the engine draws foliage, which it only draws instanced.
		static const ANSICHAR* DivisorNames[] = { "glVertexAttribDivisor", "glVertexAttribDivisorANGLE", "glVertexAttribDivisorEXT" };
		static const ANSICHAR* DrawNames[] = { "glDrawElementsInstanced", "glDrawElementsInstancedANGLE", "glDrawElementsInstancedEXT" };
		const UBOOL bInstancing = OpenGLHasExtension("GL_EXT_instanced_arrays") || OpenGLHasExtension("GL_ANGLE_instanced_arrays")
			|| appStrstr(UTF8_TO_TCHAR((const char*)GL.GetString(GL_VERSION)),TEXT("OpenGL ES 3")) != NULL;
		for( INT NameIndex=0; NameIndex<3 && bInstancing; NameIndex++ )
		{
			if( !GL.VertexAttribDivisor ) { *(void**)&GL.VertexAttribDivisor = OpenGLGetProcAddress(DivisorNames[NameIndex]); }
			if( !GL.DrawElementsInstanced ) { *(void**)&GL.DrawElementsInstanced = OpenGLGetProcAddress(DrawNames[NameIndex]); }
		}
		if( !GL.VertexAttribDivisor || !GL.DrawElementsInstanced )
		{
			GL.VertexAttribDivisor = NULL;
			GL.DrawElementsInstanced = NULL;
		}
		GSupportsVertexInstancing = GL.VertexAttribDivisor != NULL;

		// Vertex array objects are an extension there too (OES_vertex_array_object): without them every draw
		// sets every attribute again.
		static const ANSICHAR* GenNames[] = { "glGenVertexArrays", "glGenVertexArraysOES" };
		static const ANSICHAR* BindNames[] = { "glBindVertexArray", "glBindVertexArrayOES" };
		static const ANSICHAR* DeleteNames[] = { "glDeleteVertexArrays", "glDeleteVertexArraysOES" };
		const UBOOL bVertexArrays = !ParseParam(appCmdLine(),TEXT("glnovao")) && (OpenGLHasExtension("GL_OES_vertex_array_object")
			|| appStrstr(UTF8_TO_TCHAR((const char*)GL.GetString(GL_VERSION)),TEXT("OpenGL ES 3")) != NULL);
		for( INT NameIndex=0; NameIndex<2 && bVertexArrays; NameIndex++ )
		{
			if( !GL.GenVertexArrays ) { *(void**)&GL.GenVertexArrays = OpenGLGetProcAddress(GenNames[NameIndex]); }
			if( !GL.BindVertexArray ) { *(void**)&GL.BindVertexArray = OpenGLGetProcAddress(BindNames[NameIndex]); }
			if( !GL.DeleteVertexArrays ) { *(void**)&GL.DeleteVertexArrays = OpenGLGetProcAddress(DeleteNames[NameIndex]); }
		}
		if( !GL.GenVertexArrays || !GL.BindVertexArray || !GL.DeleteVertexArrays )
		{
			GL.GenVertexArrays = NULL;
			GL.BindVertexArray = NULL;
			GL.DeleteVertexArrays = NULL;
		}
		debugf(NAME_Init,TEXT("OpenGL ES 2 session: vertex array objects %s"),GL.GenVertexArrays ? TEXT("yes") : TEXT("no"));
		debugf(NAME_Init,TEXT("OpenGL ES 2 session: instanced draws %s"),GSupportsVertexInstancing ? TEXT("yes") : TEXT("no (foliage is not drawn)"));
	}
#if PLATFORM_WEB
	// (WebGL has no program binaries, whatever names the library answers to)
	GL.GetProgramBinary = NULL;
	GL.ProgramBinary = NULL;
	GL.ProgramParameteri = NULL;
#endif
	// Occlusion queries: OpenGL ES 3.0's and WebGL 2's own. Without OpenGL ES 3.0's features, the same calls by
	// GL_EXT_occlusion_query_boolean where the driver lists it; WebGL has no such extension (WebGL 1 has no
	// occlusion queries at all), so a page at the simple renderer's GLES2 level has none.
	if( !GOpenGLES3Features )
	{
		GL.GenQueries = NULL;
		GL.DeleteQueries = NULL;
		GL.BeginQuery = NULL;
		GL.EndQuery = NULL;
		GL.GetQueryObjectuiv = NULL;
		if( OpenGLHasExtension("GL_EXT_occlusion_query_boolean") )
		{
			*(void**)&GL.GenQueries = OpenGLGetProcAddress("glGenQueriesEXT");
			*(void**)&GL.DeleteQueries = OpenGLGetProcAddress("glDeleteQueriesEXT");
			*(void**)&GL.BeginQuery = OpenGLGetProcAddress("glBeginQueryEXT");
			*(void**)&GL.EndQuery = OpenGLGetProcAddress("glEndQueryEXT");
			*(void**)&GL.GetQueryObjectuiv = OpenGLGetProcAddress("glGetQueryObjectuivEXT");
			if( !GL.GenQueries || !GL.DeleteQueries || !GL.BeginQuery || !GL.EndQuery || !GL.GetQueryObjectuiv )
			{
				GL.GenQueries = NULL;
				GL.DeleteQueries = NULL;
				GL.BeginQuery = NULL;
				GL.EndQuery = NULL;
				GL.GetQueryObjectuiv = NULL;
			}
		}
	}
	if( GOpenGLSimpleSession )
	{
		debugf(NAME_Init,TEXT("SimpleGL renderer: the %s level in %s; occlusion queries %s"),GOpenGLES3Features ? TEXT("GLES3") : TEXT("GLES2"),
			PLATFORM_WEB ? TEXT("WebGL 2") : GOpenGLES2 ? TEXT("OpenGL ES 2.0") : TEXT("OpenGL ES 3.0"),
			!GL.BeginQuery ? TEXT("none (everything in view is drawn)") : GOpenGLES3Features ? TEXT("OpenGL ES 3.0's") : TEXT("by GL_EXT_occlusion_query_boolean"));
	}

	debugf(NAME_Init,TEXT("OpenGL renderer: %s"),UTF8_TO_TCHAR((const char*)GL.GetString(GL_RENDERER)));
	debugf(NAME_Init,TEXT("OpenGL vendor  : %s"),UTF8_TO_TCHAR((const char*)GL.GetString(GL_VENDOR)));
	debugf(NAME_Init,TEXT("OpenGL version : %s, GLSL %s"),UTF8_TO_TCHAR((const char*)GL.GetString(GL_VERSION)),UTF8_TO_TCHAR((const char*)GL.GetString(GL_SHADING_LANGUAGE_VERSION)));

	const UBOOL bS3TC = OpenGLHasExtension("GL_EXT_texture_compression_s3tc") || OpenGLHasExtension("GL_WEBGL_compressed_texture_s3tc");
	if( GOpenGLES2 )
	{
		// What the frame needs beyond OpenGL ES 2.0 itself; the context of a desktop driver has these.
		static const ANSICHAR* Needed[] =
		{
			"GL_OES_texture_half_float", "GL_EXT_color_buffer_half_float", "GL_OES_texture_half_float_linear",
			"GL_OES_texture_float", "GL_OES_element_index_uint", "GL_OES_standard_derivatives", "GL_EXT_shader_texture_lod",
		};
		for( INT Index=0; Index<ARRAY_COUNT(Needed); Index++ )
		{
			if( !OpenGLHasExtension(Needed[Index]) )
			{
				debugf(NAME_Warning,TEXT("OpenGL ES 2: the context has no %s; what needs it will not draw as it should."),ANSI_TO_TCHAR(Needed[Index]));
			}
		}
		if( !OpenGLHasExtension("GL_OES_packed_depth_stencil") )
		{
			debugf(NAME_Warning,TEXT("OpenGL ES 2: the context has no depth buffer with stencil."));
		}
		// sRGB textures: by extension, for plain and for S3TC ones; without it they are read as they are stored.
		const UBOOL bSRGB = OpenGLHasExtension("GL_EXT_sRGB");
		const UBOOL bSRGBS3TC = OpenGLHasExtension("GL_EXT_texture_compression_s3tc_srgb") || OpenGLHasExtension("GL_EXT_texture_sRGB");
		if( !bSRGB )
		{
			GOpenGLFormats[PF_A8R8G8B8].InternalFormatSRGB = GOpenGLFormats[PF_A8R8G8B8].InternalFormat;
		}
		if( !bSRGBS3TC )
		{
			GOpenGLFormats[PF_DXT1].InternalFormatSRGB = GOpenGLFormats[PF_DXT1].InternalFormat;
			GOpenGLFormats[PF_DXT3].InternalFormatSRGB = GOpenGLFormats[PF_DXT3].InternalFormat;
			GOpenGLFormats[PF_DXT5].InternalFormatSRGB = GOpenGLFormats[PF_DXT5].InternalFormat;
		}
		debugf(NAME_Init,TEXT("OpenGL ES 2 session: sRGB textures %s, sRGB S3TC textures %s"),bSRGB ? TEXT("yes") : TEXT("read as stored"),bSRGBS3TC ? TEXT("yes") : TEXT("read as stored"));
	}
	if( GOpenGLES && !GOpenGLES2 )
	{
		// What an OpenGL ES 3.0 / WebGL 2 context has only by extension. (Asking turns an extension on in a page.)
		if( !OpenGLHasExtension("GL_EXT_color_buffer_float") && !OpenGLHasExtension("GL_EXT_color_buffer_half_float") )
		{
			debugf(NAME_Warning,TEXT("OpenGL ES 3: the context cannot draw to float colour targets (EXT_color_buffer_float), which the scene's colour is: the picture will be wrong."));
		}
		if( !OpenGLHasExtension("GL_EXT_texture_norm16") )
		{
			// (the velocities of motion blur, and the four-channel targets the scene's effects draw to: half floats
			// hold them nearly as well, and a context without the extension cannot draw to 16-bit normalized ones)
			GOpenGLFormats[PF_G16R16] = GOpenGLFormats[PF_G16R16F];
			GOpenGLFormats[PF_A16B16G16R16] = GOpenGLFormats[PF_FloatRGBA];
			debugf(NAME_Init,TEXT("OpenGL ES 3: no 16-bit normalized textures (EXT_texture_norm16); two- and four-channel ones are half floats."));
		}
		// (a desktop driver's OpenGL ES context names its sRGB S3TC formats in other extensions)
		if( bS3TC && !OpenGLHasExtension("GL_EXT_texture_compression_s3tc_srgb") && !OpenGLHasExtension("GL_WEBGL_compressed_texture_s3tc_srgb")
			&& (PLATFORM_WEB || (!OpenGLHasExtension("GL_NV_sRGB_formats") && !OpenGLHasExtension("GL_EXT_texture_sRGB"))) )
		{
			GOpenGLFormats[PF_DXT1].InternalFormatSRGB = GOpenGLFormats[PF_DXT1].InternalFormat;
			GOpenGLFormats[PF_DXT3].InternalFormatSRGB = GOpenGLFormats[PF_DXT3].InternalFormat;
			GOpenGLFormats[PF_DXT5].InternalFormatSRGB = GOpenGLFormats[PF_DXT5].InternalFormat;
			debugf(NAME_Init,TEXT("OpenGL ES 3: no sRGB S3TC textures; they are read as they are stored (the picture is much too bright)."));
		}
	}
	// S3TC textures where the card reads none (a phone's): encoded again as ASTC, else as ETC2, when uploaded.
	// -gltranscode=astc|etc2 does that where the card reads S3TC too. An OpenGL ES 2 context has both by extension,
	// sRGB included.
	{
		FString Wanted;
		Parse(appCmdLine(),TEXT("gltranscode="),Wanted);
		if( !bS3TC || Wanted.Len() )
		{
			const UBOOL bASTC = OpenGLHasExtension("GL_KHR_texture_compression_astc_ldr") || OpenGLHasExtension("GL_WEBGL_compressed_texture_astc");
			const UBOOL bETC2 = OpenGLHasExtension("GL_WEBGL_compressed_texture_etc") || OpenGLHasExtension("GL_ARB_ES3_compatibility")
				|| (GOpenGLES && !GOpenGLES2 && !PLATFORM_WEB);
			if( bASTC && Wanted != TEXT("etc2") && OpenGLInitTranscode(OPENGL_TRANSCODE_ASTC) )
			{
			}
			else if( bETC2 && Wanted != TEXT("astc") && OpenGLInitTranscode(OPENGL_TRANSCODE_ETC2) )
			{
			}
			else if( !bS3TC )
			{
				appErrorf(TEXT("The OpenGL driver reads no S3TC (DXT) textures, which the game's textures are, and none of what they can be turned into (ASTC %s, ETC2 %s)."),
					bASTC ? TEXT("yes") : TEXT("no"),bETC2 ? TEXT("yes") : TEXT("no"));
			}
			debugf(NAME_Init,TEXT("OpenGL renderer: S3TC textures %s; they are %s"),bS3TC ? TEXT("can be read") : TEXT("cannot be read"),
				GOpenGLTranscode == OPENGL_TRANSCODE_ASTC ? TEXT("encoded as ASTC 4x4 when uploaded") : GOpenGLTranscode == OPENGL_TRANSCODE_ETC2 ? TEXT("encoded as ETC2 when uploaded") : TEXT("uploaded as they are"));
		}
	}
	// (-glstreamout: textures stream out again as the settings say, for comparing)
	GRHITextureStreamingOnlyStreamsIn = (PLATFORM_WEB || GOpenGLTranscode) && !ParseParam(appCmdLine(),TEXT("glstreamout"));
	if( OpenGLHasExtension("GL_EXT_texture_filter_anisotropic") )
	{
		GL.GetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT,(GLint*)&MaxAnisotropy);
		GLint Max = 1;
		GL.GetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT,&Max);
		MaxAnisotropy = Max;
	}

	if( GOpenGLCheckErrors )
	{
		// -glcheck: what the driver itself says about a call it refuses (KHR_debug), at the call
		typedef void (APIENTRY *FDebugProc)(GLenum,GLenum,GLuint,GLenum,GLsizei,const GLchar*,const void*);
		void (APIENTRY *DebugMessageCallback)(FDebugProc,const void*) = NULL;
		*(void**)&DebugMessageCallback = OpenGLGetProcAddress("glDebugMessageCallback");
		if( !DebugMessageCallback )
		{
			*(void**)&DebugMessageCallback = OpenGLGetProcAddress("glDebugMessageCallbackKHR");
		}
		if( DebugMessageCallback )
		{
			DebugMessageCallback(OpenGLDebugMessage,NULL);
			GL.Enable(0x92E0 /*GL_DEBUG_OUTPUT*/);
			GL.Enable(0x8242 /*GL_DEBUG_OUTPUT_SYNCHRONOUS*/);
			while( GL.GetError() != GL_NO_ERROR ) {}
		}
	}

	GL.GetIntegerv(GL_MAX_SAMPLES,&MaxSamples);

	GLint MaxTextureSize = 2048;
	GL.GetIntegerv(GL_MAX_TEXTURE_SIZE,&MaxTextureSize);
	GMaxTextureMipCount = appCeilLogTwo( MaxTextureSize ) + 1;
	GMaxTextureMipCount = Min<INT>( MAX_TEXTURE_MIP_COUNT, GMaxTextureMipCount );

#if !PLATFORM_WEB
	SDL_GL_SetSwapInterval( GSystemSettings.bUseVSync ? 1 : 0 );
#endif

	// State that stays.
	if( GL.GenVertexArrays )
	{
		GL.GenVertexArrays(1,&VertexArray);
		GL.BindVertexArray(VertexArray);
	}
	GL.GenBuffers(1,&UPVertexBuffer);
	GL.GenBuffers(1,&UPIndexBuffer);
	GL.GenFramebuffers(1,&ScratchReadFramebuffer);
	GL.GenFramebuffers(1,&ScratchDrawFramebuffer);
	GL.PixelStorei(GL_UNPACK_ALIGNMENT,1);
	GL.PixelStorei(GL_PACK_ALIGNMENT,1);
	// (-glwaitforshaders: a draw waits for its program, as where the driver cannot say whether one is ready)
	bParallelShaderCompile = (OpenGLHasExtension("GL_KHR_parallel_shader_compile") || OpenGLHasExtension("GL_ARB_parallel_shader_compile"))
		&& !ParseParam(appCmdLine(),TEXT("glwaitforshaders"));
	debugf(NAME_Init,TEXT("OpenGL renderer: a shader pair that is not ready when it is first drawn with %s"),
		bParallelShaderCompile ? TEXT("is left out until the driver has it") : TEXT("holds the frame up"));
	ReadProgramSettings();
#if PLATFORM_WEB
	// A page's frame waits while the card has more than one frame unfinished (-glframesahead=N: more than N;
	// 0: frames are handed over as fast as they are made).
	MaxFramesWaiting = 1;
	Parse(appCmdLine(),TEXT("glframesahead="),MaxFramesWaiting);
	MaxFramesWaiting = Clamp<INT>(MaxFramesWaiting,0,MAX_FRAME_FENCES - 1);
	if( MaxFramesWaiting > 0 && GL.FenceSync && GL.ClientWaitSync && GL.DeleteSync )
	{
		GRHIFramesAreWaiting = OpenGLFramesAreWaiting;
		debugf(NAME_Init,TEXT("OpenGL renderer: a frame waits while the graphics card has more than %i unfinished"),MaxFramesWaiting);
	}
	else
	{
		MaxFramesWaiting = 0;
	}
#endif
	// A triangle Direct3D calls clockwise comes out counter-clockwise once y is turned over; that is the front.
	GL.FrontFace(GL_CCW);
	GL.Disable(GL_DITHER);
	OpenGLCheckError(TEXT("InitContext"));

	// What earlier runs learned about the game's shaders, before the first of them is created.
	LoadProgramCache();

	// Notify all initialized FRenderResources that there's a valid RHI device to create their RHI resources for now.
	check(!GIsRHIInitialized);
	GIsRHIInitialized = TRUE;
	for(TLinkedList<FRenderResource*>::TIterator ResourceIt(FRenderResource::GetResourceList());ResourceIt;ResourceIt.Next())
	{
		ResourceIt->InitDynamicRHI();
	}
	for(TLinkedList<FRenderResource*>::TIterator ResourceIt(FRenderResource::GetResourceList());ResourceIt;ResourceIt.Next())
	{
		ResourceIt->InitRHI();
	}
}

void FOpenGLDynamicRHI::UpdateDeviceFromViewports()
{
	check( IsInGameThread() );

	// Wait for the rendering thread to go idle.
	SCOPED_SUSPEND_RENDERING_THREAD();

	if( Viewports.Num() == 0 )
	{
		return;
	}

	// The back buffer is as large as the largest viewport, and the context belongs to the first one's window.
	UINT NewDeviceSizeX = 0;
	UINT NewDeviceSizeY = 0;
	for( INT ViewportIndex=0; ViewportIndex<Viewports.Num(); ViewportIndex++ )
	{
		NewDeviceSizeX = Max(NewDeviceSizeX,Viewports(ViewportIndex)->GetSizeX());
		NewDeviceSizeY = Max(NewDeviceSizeY,Viewports(ViewportIndex)->GetSizeY());
	}

	if( !Context )
	{
		InitContext();
	}

	if( NewDeviceSizeX != DeviceSizeX || NewDeviceSizeY != DeviceSizeY || !BackBuffer )
	{
		const UBOOL bHadBackBuffer = BackBuffer != NULL;
		if( bHadBackBuffer )
		{
			// What depends on the size of the device is made again, as after a Direct3D device reset.
			for(TLinkedList<FRenderResource*>::TIterator ResourceIt(FRenderResource::GetResourceList());ResourceIt;ResourceIt.Next())
			{
				ResourceIt->ReleaseDynamicRHI();
			}
			if( GSceneRenderTargets.GetBufferSizeX() > 0 && GSceneRenderTargets.GetBufferSizeY() > 0 )
			{
				GSceneRenderTargets.SetBufferSize( NewDeviceSizeX, NewDeviceSizeY );
			}
		}

		DeviceSizeX = NewDeviceSizeX;
		DeviceSizeY = NewDeviceSizeY;
		CurrentRenderTarget = NULL;
		CurrentDepthTarget = NULL;

		// The frame is drawn into a texture and shown from there.
		EPixelFormat BackBufferFormat = PF_A8R8G8B8;
#if UT3_WITH_HDR
		// (an HDR frame's highlights are above 1: UT3HDR.h)
		if( HDRIsActive() )
		{
			BackBufferFormat = PF_FloatRGBA;
		}
#endif
		FOpenGLTexture2D* BackBufferTexture = new FOpenGLTexture2D(GL_TEXTURE_2D,DeviceSizeX,DeviceSizeY,BackBufferFormat,1,TexCreate_ResolveTargetable);
		BackBuffer = new FOpenGLSurface(DeviceSizeX,DeviceSizeY,BackBufferFormat);
		BackBuffer->Texture2D = BackBufferTexture;
		BackBuffer->AttachTexture = BackBufferTexture->Texture;
		BackBuffer->AttachTarget = GL_TEXTURE_2D;
		BackBuffer->bBackBuffer = TRUE;
#if UT3_WITH_HDR
		HDRSetBackBuffer( HDRIsActive() ? (const void*)(FSurfaceRHIParamRef)BackBuffer.GetReference() : NULL );
#endif

		if( bHadBackBuffer )
		{
			for(TLinkedList<FRenderResource*>::TIterator ResourceIt(FRenderResource::GetResourceList());ResourceIt;ResourceIt.Next())
			{
				ResourceIt->InitDynamicRHI();
			}
		}
	}
}

/*-----------------------------------------------------------------------------
	Viewports.
-----------------------------------------------------------------------------*/

FOpenGLViewport::FOpenGLViewport(FOpenGLDynamicRHI* InRHI,void* InWindowHandle,UINT InSizeX,UINT InSizeY,UBOOL bInIsFullscreen):
	RHI(InRHI),
	WindowHandle(InWindowHandle),
	SizeX(InSizeX),
	SizeY(InSizeY),
	bIsFullscreen(bInIsFullscreen)
{
	KeptTexture = KeptFramebuffer = 0;
	KeptSizeX = KeptSizeY = 0;
	RHI->Viewports.AddItem(this);
	RHI->UpdateDeviceFromViewports();
}

FOpenGLViewport::~FOpenGLViewport()
{
	if( KeptFramebuffer )
	{
		GL.DeleteFramebuffers(1,&KeptFramebuffer);
		GL.DeleteTextures(1,&KeptTexture);
	}
	RHI->Viewports.RemoveItem(this);
	RHI->OnWindowClosing(GetWindow());
}

void FOpenGLViewport::Resize(UINT InSizeX,UINT InSizeY,UBOOL bInIsFullscreen)
{
	SizeX = InSizeX;
	SizeY = InSizeY;
	bIsFullscreen = bInIsFullscreen;
	RHI->UpdateDeviceFromViewports();
}

FViewportRHIRef FOpenGLDynamicRHI::CreateViewport(void* WindowHandle,UINT SizeX,UINT SizeY,UBOOL bIsFullscreen)
{
	check( IsInGameThread() );
	return new FOpenGLViewport(this,WindowHandle,SizeX,SizeY,bIsFullscreen);
}

void FOpenGLDynamicRHI::ResizeViewport(FViewportRHIParamRef ViewportRHI,UINT SizeX,UINT SizeY,UBOOL bIsFullscreen)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Viewport,Viewport);
	check( IsInGameThread() );
	Viewport->Resize(SizeX,SizeY,bIsFullscreen);
}

void FOpenGLDynamicRHI::Tick( FLOAT DeltaTime )
{
}

void FOpenGLDynamicRHI::BeginDrawingViewport(FViewportRHIParamRef ViewportRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Viewport,Viewport);

	check(!DrawingViewport);
	DrawingViewport = Viewport;

	if( bLimitNewPrograms )
	{
		NumNewProgramsThisFrame = 0;
		ReportHeldBackDraws();
	}
	FinishWantedPrograms();
	if( bFinishAhead )
	{
		FinishAheadPrograms();
	}
	DeleteDeadPrograms();

	// update any resources that needed a deferred update of their RHI resources
	FDeferredUpdateResource::UpdateResources();

#if PLATFORM_WEB
	// A view that shares the page's canvas draws over its own last frame (black before its first), as a viewport
	// draws over its own back buffer elsewhere: the back buffer here holds whichever view drew last.
	INT ViewX = 0, ViewY = 0, ViewSizeX = 0, ViewSizeY = 0;
	if( BackBuffer && !GOpenGLES2 && GRHIPageViewRect && GRHIPageViewRect((void*)Viewport->GetWindow(),ViewX,ViewY,ViewSizeX,ViewSizeY) )
	{
		GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,GetFramebuffer(BackBuffer,NULL));
		GL.Disable(GL_SCISSOR_TEST);
		if( Viewport->KeptFramebuffer )
		{
			GL.BindFramebuffer(GL_READ_FRAMEBUFFER,Viewport->KeptFramebuffer);
			GL.BlitFramebuffer(0,0,Viewport->KeptSizeX,Viewport->KeptSizeY,0,0,Viewport->KeptSizeX,Viewport->KeptSizeY,GL_COLOR_BUFFER_BIT,GL_NEAREST);
		}
		else
		{
			GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
			GL.ClearColor(0.0f,0.0f,0.0f,1.0f);
			GL.Clear(GL_COLOR_BUFFER_BIT);
			GL.ColorMask(
				(ColorWriteMask & CW_RED) ? GL_TRUE : GL_FALSE,
				(ColorWriteMask & CW_GREEN) ? GL_TRUE : GL_FALSE,
				(ColorWriteMask & CW_BLUE) ? GL_TRUE : GL_FALSE,
				(ColorWriteMask & CW_ALPHA) ? GL_TRUE : GL_FALSE);
		}
		if( bScissorEnabled )
		{
			GL.Enable(GL_SCISSOR_TEST);
		}
		GL.BindFramebuffer(GL_FRAMEBUFFER,0);
	}
#endif

	// Set the configured render target.
	SetRenderTarget(BackBuffer, FSurfaceRHIRef());
}

void FOpenGLDynamicRHI::EndDrawingViewport(FViewportRHIParamRef ViewportRHI,UBOOL bPresent,UBOOL bLockToVsync)
{
	NumEndedFrames++;
	AheadLinksBehind = 0;
	EndFrameReport();
	// (levels encoded on other threads go to the card here, a few milliseconds' worth a frame)
	OpenGLTranscodeFinishSome(0.003);
	DYNAMIC_CAST_OPENGLRESOURCE(Viewport,Viewport);

	check(DrawingViewport.GetReference() == Viewport);
	DrawingViewport = NULL;

	// Clear references the device might have to resources.
	CurrentBoundShaderState = NULL;
	for( INT StreamIndex=0; StreamIndex<MAX_STREAMS; StreamIndex++ )
	{
		Streams[StreamIndex].VertexBuffer = NULL;
		Streams[StreamIndex].bInstanceData = FALSE;
		Streams[StreamIndex].NumInstances = 1;
	}
	for( UINT TextureIndex=0; TextureIndex<MAX_TEXTURE_UNITS; TextureIndex++ )
	{
		GL.ActiveTexture(GL_TEXTURE0 + TextureIndex);
		GL.BindTexture(GL_TEXTURE_2D,0);
		GL.BindTexture(GL_TEXTURE_CUBE_MAP,0);
	}

	if( bPresent && BackBuffer && OPENGL_TRACING && BackBuffer->NumSamples <= 1 && !(GOpenGLES && BackBuffer->Format != PF_A8R8G8B8) )
	{
		// the finished frame at the traced pixel, as it is shown
		BYTE Bytes[4] = { 0, 0, 0, 0 };
		const INT X = GOpenGLTracePixelX >= 0 ? Min<INT>(GOpenGLTracePixelX,BackBuffer->SizeX - 1) : BackBuffer->SizeX / 2;
		const INT Y = GOpenGLTracePixelY >= 0 ? Min<INT>(GOpenGLTracePixelY,BackBuffer->SizeY - 1) : BackBuffer->SizeY / 2;
		GL.BindFramebuffer(GOpenGLES2 ? GL_FRAMEBUFFER : GL_READ_FRAMEBUFFER,GetFramebuffer(BackBuffer,NULL));
		GL.ReadPixels(X,Y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,Bytes);
		debugf(TEXT("gltrace: the frame shown: pixel %i,%i = %u %u %u %u"),X,Y,Bytes[0],Bytes[1],Bytes[2],Bytes[3]);
		GL.GetError();
	}
	if( OPENGL_TRACING )
	{
		debugf(TEXT("gltrace: frame ends: %i draw calls, %i skipped, %i programs, %i framebuffers"),GOpenGLTraceDraws,GOpenGLTraceSkippedDraws,Programs.Num(),Framebuffers.Num());
		GOpenGLTraceDraws = GOpenGLTraceSkippedDraws = 0;
		GOpenGLTraceFrames--;
	}

	SaveProgramCache(FALSE);

#if UT3_WITH_HDR
	if( bPresent && BackBuffer )
	{
		DumpHDRFrame( Min(Viewport->GetSizeX(),DeviceSizeX), Min(Viewport->GetSizeY(),DeviceSizeY) );
		if( HDRPresenter )
		{
			// (shown through the presenter, not through an OpenGL window: UT3GLPresent.cpp)
			PresentHDRFrame( Viewport, Min(Viewport->GetSizeX(),DeviceSizeX), Min(Viewport->GetSizeY(),DeviceSizeY) );
			OpenGLCheckError(TEXT("PresentHDRFrame"));
			bPresent = FALSE;
		}
	}
#endif
#if UT3_WITH_HDR && PLATFORM_WEB
	if( bPresent && BackBuffer && HDRGetOutput() == HDRO_ExtendedSRGB )
	{
		// (a canvas that was sized again may have its plain drawing buffer back)
		SetPageHDRDrawingBuffer();
	}
#endif
	if( bPresent && BackBuffer )
	{
#if UT3_WITH_HDR && PLATFORM_ANDROID
		// (the window's surface told its dataspace before the frame is encoded for it)
		if( HDRGetOutput() == HDRO_HDR10 || HDRGetOutput() == HDRO_scRGB )
		{
			UpdateAndroidHDRWindow((SDL_Window*)Viewport->GetWindow());
		}
#endif
		// The frame was drawn top row first; the window shows it turned over, which is the right way up.
		INT WindowSizeX = Viewport->GetSizeX();
		INT WindowSizeY = Viewport->GetSizeY();
#if PLATFORM_WEB
		// (the canvas is the window)
		emscripten_get_canvas_element_size("#canvas",&WindowSizeX,&WindowSizeY);
#else
		SDL_GL_GetDrawableSize(Viewport->GetWindow(),&WindowSizeX,&WindowSizeY);
#endif
		const UINT SourceSizeX = Min(Viewport->GetSizeX(),DeviceSizeX);
		const UINT SourceSizeY = Min(Viewport->GetSizeY(),DeviceSizeY);

#if !PLATFORM_WEB
		if( DrawWindow != Viewport->GetWindow() )
		{
			if( SDL_GL_MakeCurrent(Viewport->GetWindow(),Context) == 0 )
			{
				DrawWindow = Viewport->GetWindow();
				SDL_GL_SetSwapInterval( GSystemSettings.bUseVSync ? 1 : 0 );
			}
			else
			{
				static INT NumWarnings = 0;
				if( NumWarnings++ < 8 )
				{
					debugf(NAME_Warning,TEXT("The OpenGL context could not be made current in a viewport's window: %s"),UTF8_TO_TCHAR(SDL_GetError()));
				}
			}
		}
#endif
#if PLATFORM_WEB
		// A view of the editor that shares the page's canvas with others is shown with them (ShowPageViews).
		INT ViewX = 0, ViewY = 0, ViewSizeX = 0, ViewSizeY = 0;
		if( !GOpenGLES2 && GRHIPageViewRect && GRHIPageViewRect((void*)Viewport->GetWindow(),ViewX,ViewY,ViewSizeX,ViewSizeY) )
		{
			ShowPageViews(Viewport,SourceSizeX,SourceSizeY,WindowSizeX,WindowSizeY);
		}
		else
#endif
		{
			// A window of another size than the frame (fullscreen, a window being sized) shows it as large as fits.
			INT FitX, FitY, FitSizeX, FitSizeY;
			RHIFitFrameInWindow(SourceSizeX,SourceSizeY,WindowSizeX,WindowSizeY,FitX,FitY,FitSizeX,FitSizeY);

			if( GOpenGLES2 )
			{
				GL.BindFramebuffer(GL_FRAMEBUFFER,0);
			}
			else
			{
				GL.BindFramebuffer(GL_READ_FRAMEBUFFER,GetFramebuffer(BackBuffer,NULL));
				GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
			}
			GL.Disable(GL_SCISSOR_TEST);
			if( FitSizeX != WindowSizeX || FitSizeY != WindowSizeY )
			{
				// black beside the frame
				GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
				GL.ClearColor(0.0f,0.0f,0.0f,1.0f);
				GL.Clear(GL_COLOR_BUFFER_BIT);
				GL.ColorMask(
					(ColorWriteMask & CW_RED) ? GL_TRUE : GL_FALSE,
					(ColorWriteMask & CW_GREEN) ? GL_TRUE : GL_FALSE,
					(ColorWriteMask & CW_BLUE) ? GL_TRUE : GL_FALSE,
					(ColorWriteMask & CW_ALPHA) ? GL_TRUE : GL_FALSE);
			}
			const UBOOL bSameSize = FitSizeX == (INT)SourceSizeX && FitSizeY == (INT)SourceSizeY;
#if UT3_WITH_HDR
			if( HDRIsActive() )
			{
				// (an HDR frame goes through its encode pass, turned over as it is shown)
				FOpenGLTextureBase* Frame = BackBuffer->Texture2D;
				DrawHDREncodeQuad(Frame,0.0f,(FLOAT)SourceSizeY / Frame->SizeY,(FLOAT)SourceSizeX / Frame->SizeX,0.0f,FitX,FitY,FitSizeX,FitSizeY,!bSameSize,HDRGetOutput());
			}
			else
#endif
			if( GOpenGLES2 )
			{
				// (the frame's row 0 is its top row: turned over as it is shown)
				FOpenGLTextureBase* Frame = BackBuffer->Texture2D;
				DrawCopyQuad(Frame,0.0f,(FLOAT)SourceSizeY / Frame->SizeY,(FLOAT)SourceSizeX / Frame->SizeX,0.0f,FitX,FitY,FitSizeX,FitSizeY,!bSameSize);
			}
			else
			{
				GL.BlitFramebuffer(0,0,SourceSizeX,SourceSizeY,FitX,FitY + FitSizeY,FitX + FitSizeX,FitY,GL_COLOR_BUFFER_BIT,bSameSize ? GL_NEAREST : GL_LINEAR);
			}
			if( bScissorEnabled )
			{
				GL.Enable(GL_SCISSOR_TEST);
			}
		}
#if !PLATFORM_WEB
		// (in a page the frame is shown when this thread returns to its event loop)
		SDL_GL_SwapWindow(Viewport->GetWindow());
#else
		AddFrameFence();
#endif
		OpenGLCheckError(TEXT("EndDrawingViewport"));
	}

	CurrentRenderTarget = NULL;
	CurrentDepthTarget = NULL;
	CurrentFramebuffer = 0;
	GL.BindFramebuffer(GL_FRAMEBUFFER,0);
}

/*-----------------------------------------------------------------------------
	The editor's views in a page.
-----------------------------------------------------------------------------*/

/**
 * The editor's views in a page share the page's one canvas, each in its own place (GRHIPageViewRect), and the
 * canvas keeps nothing from one frame to the next: a view that does not draw in a frame would be gone. Each view
 * keeps its last frame in a texture of its own, and whenever one of them is shown, every view's last frame is shown
 * in its place; the canvas is see-through around them.
 */
void FOpenGLDynamicRHI::ShowPageViews(FOpenGLViewport* Viewport,UINT SourceSizeX,UINT SourceSizeY,INT CanvasSizeX,INT CanvasSizeY)
{
	// (the textures are bound on the last unit, which EndDrawingViewport has just emptied)
	if( !Viewport->KeptFramebuffer || Viewport->KeptSizeX != SourceSizeX || Viewport->KeptSizeY != SourceSizeY )
	{
		if( Viewport->KeptFramebuffer )
		{
			GL.DeleteFramebuffers(1,&Viewport->KeptFramebuffer);
			GL.DeleteTextures(1,&Viewport->KeptTexture);
		}
		GL.GenTextures(1,&Viewport->KeptTexture);
		GL.BindTexture(GL_TEXTURE_2D,Viewport->KeptTexture);
		GL.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,SourceSizeX,SourceSizeY,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
		GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
		GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
		GL.BindTexture(GL_TEXTURE_2D,0);
		GL.GenFramebuffers(1,&Viewport->KeptFramebuffer);
		GL.BindFramebuffer(GL_FRAMEBUFFER,Viewport->KeptFramebuffer);
		GL.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,Viewport->KeptTexture,0);
		Viewport->KeptSizeX = SourceSizeX;
		Viewport->KeptSizeY = SourceSizeY;
	}
	GL.Disable(GL_SCISSOR_TEST);
	GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,GetFramebuffer(BackBuffer,NULL));
	GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,Viewport->KeptFramebuffer);
	GL.BlitFramebuffer(0,0,SourceSizeX,SourceSizeY,0,0,SourceSizeX,SourceSizeY,GL_COLOR_BUFFER_BIT,GL_NEAREST);

	GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
	GL.ClearColor(0.0f,0.0f,0.0f,0.0f);
	GL.Clear(GL_COLOR_BUFFER_BIT);
#if UT3_WITH_UNREALED
	// (in the order their windows lie in: a floating window's view covers the main frame's)
	TArray<FOpenGLViewport*> StackedViews;
	TArray<INT> Stacks;
	for( INT ViewportIndex = 0; ViewportIndex < Viewports.Num(); ViewportIndex++ )
	{
		const INT Stack = GRHIPageViewStack ? GRHIPageViewStack((void*)Viewports(ViewportIndex)->GetWindow()) : 0;
		INT InsertAt = Stacks.Num();
		while( InsertAt > 0 && Stacks(InsertAt - 1) > Stack )
		{
			InsertAt--;
		}
		Stacks.InsertItem(Stack,InsertAt);
		StackedViews.InsertItem(Viewports(ViewportIndex),InsertAt);
	}
#else
	const TArray<FOpenGLViewport*>& StackedViews = Viewports;
#endif
	for( INT ViewportIndex = 0; ViewportIndex < StackedViews.Num(); ViewportIndex++ )
	{
		FOpenGLViewport* View = StackedViews(ViewportIndex);
		INT X = 0, Y = 0, SizeX = 0, SizeY = 0;
		if( !View->KeptFramebuffer || !GRHIPageViewRect((void*)View->GetWindow(),X,Y,SizeX,SizeY) || SizeX <= 0 || SizeY <= 0 )
		{
			continue;
		}
		// (the place's rows counted from the canvas's bottom; the frame turned over as it is shown, black beside it
		// when the place has another size, and opaque: the frame's alpha is not coverage)
		const INT Bottom = CanvasSizeY - (Y + SizeY);
		INT FitX, FitY, FitSizeX, FitSizeY;
		RHIFitFrameInWindow(View->KeptSizeX,View->KeptSizeY,SizeX,SizeY,FitX,FitY,FitSizeX,FitSizeY);
		GL.Enable(GL_SCISSOR_TEST);
		GL.Scissor(X,Bottom,SizeX,SizeY);
		if( FitSizeX != SizeX || FitSizeY != SizeY )
		{
			GL.ClearColor(0.0f,0.0f,0.0f,1.0f);
			GL.Clear(GL_COLOR_BUFFER_BIT);
		}
		const UBOOL bSameSize = FitSizeX == (INT)View->KeptSizeX && FitSizeY == (INT)View->KeptSizeY;
		GL.BindFramebuffer(GL_READ_FRAMEBUFFER,View->KeptFramebuffer);
		GL.BlitFramebuffer(0,0,View->KeptSizeX,View->KeptSizeY,X + FitX,Bottom + FitY + FitSizeY,X + FitX + FitSizeX,Bottom + FitY,GL_COLOR_BUFFER_BIT,bSameSize ? GL_NEAREST : GL_LINEAR);
		GL.ColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_TRUE);
		GL.ClearColor(0.0f,0.0f,0.0f,1.0f);
		GL.Clear(GL_COLOR_BUFFER_BIT);
		GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
	}
	GL.ColorMask(
		(ColorWriteMask & CW_RED) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_GREEN) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_BLUE) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_ALPHA) ? GL_TRUE : GL_FALSE);
	GL.Scissor(ScissorX,ScissorY,ScissorSizeX,ScissorSizeY);
	if( bScissorEnabled )
	{
		GL.Enable(GL_SCISSOR_TEST);
	}
	else
	{
		GL.Disable(GL_SCISSOR_TEST);
	}
}

/*-----------------------------------------------------------------------------
	Frames held back for the graphics card (a page).
-----------------------------------------------------------------------------*/

static UBOOL OpenGLFramesAreWaiting()
{
	return GOpenGLRHI && GOpenGLRHI->FramesAreWaiting();
}

void FOpenGLDynamicRHI::AddFrameFence()
{
	if( MaxFramesWaiting <= 0 || !GL.FenceSync || !GL.ClientWaitSync || !GL.DeleteSync )
	{
		return;
	}
	if( NumFrameFences == MAX_FRAME_FENCES )
	{
		GL.DeleteSync(FrameFences[0]);
		appMemmove(&FrameFences[0],&FrameFences[1],(MAX_FRAME_FENCES - 1) * sizeof(GLsync));
		NumFrameFences--;
	}
	GLsync Fence = GL.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
	if( Fence )
	{
		FrameFences[NumFrameFences++] = Fence;
		// (the fence goes to the card now, not with the next frame's commands)
		GL.Flush();
	}
}

UBOOL FOpenGLDynamicRHI::FramesAreWaiting()
{
	// The fences the card has passed are done with.
	while( NumFrameFences > 0 )
	{
		const GLenum State = GL.ClientWaitSync(FrameFences[0],0,0);
		if( State == GL_TIMEOUT_EXPIRED )
		{
			break;
		}
		GL.DeleteSync(FrameFences[0]);
		appMemmove(&FrameFences[0],&FrameFences[1],(MAX_FRAME_FENCES - 1) * sizeof(GLsync));
		NumFrameFences--;
	}
	if( MaxFramesWaiting <= 0 || NumFrameFences <= MaxFramesWaiting )
	{
		FramesHeldSince = 0.0;
		return FALSE;
	}
	// (a fence that never passes, a lost context's, must not stop the game: a quarter of a second at most)
	const DOUBLE Now = appSeconds();
	if( FramesHeldSince == 0.0 )
	{
		FramesHeldSince = Now;
	}
	if( Now - FramesHeldSince > 0.25 )
	{
		FramesHeldSince = 0.0;
		return FALSE;
	}
	return TRUE;
}

FSurfaceRHIRef FOpenGLDynamicRHI::GetViewportBackBuffer(FViewportRHIParamRef Viewport)
{
	return BackBuffer.GetReference();
}

DWORD FOpenGLDynamicRHI::GetGPUFrameCycles()
{
	return 0;
}

DWORD FOpenGLDynamicRHI::GetAvailableTextureMemory()
{
	// OpenGL does not say; in megabytes
	return 1024;
}

/*-----------------------------------------------------------------------------
	Resolutions.
-----------------------------------------------------------------------------*/

void FOpenGLDynamicRHI::GetSupportedResolution(UINT& Width,UINT& Height)
{
	// Any size will do: fullscreen is a window as large as the desktop and the frame is fitted into it.
}

UBOOL FOpenGLDynamicRHI::GetAvailableResolutions(FScreenResolutionArray& Resolutions, UBOOL bIgnoreRefreshRate)
{
#if PLATFORM_WEB
	// A page has one size, the frame's: the canvas's in device pixels (SDL2Viewport.cpp). SDL's one display mode is
	// the screen in CSS pixels, which is no size the frame is drawn at.
	for( INT ViewportIndex=0; ViewportIndex<Viewports.Num(); ViewportIndex++ )
	{
		const UINT SizeX = Viewports(ViewportIndex)->GetSizeX(), SizeY = Viewports(ViewportIndex)->GetSizeY();
		UBOOL bListed = FALSE;
		for( INT Index=0; Index<Resolutions.Num(); Index++ )
		{
			bListed = bListed || (Resolutions(Index).Width == SizeX && Resolutions(Index).Height == SizeY);
		}
		if( !bListed )
		{
			const INT Index = Resolutions.AddZeroed();
			Resolutions(Index).Width = SizeX;
			Resolutions(Index).Height = SizeY;
		}
	}
	if( Resolutions.Num() > 0 )
	{
		return TRUE;
	}
#endif
	const INT NumModes = SDL_GetNumDisplayModes(0);
	for( INT ModeIndex=0; ModeIndex<NumModes; ModeIndex++ )
	{
		SDL_DisplayMode Mode;
		if( SDL_GetDisplayMode(0,ModeIndex,&Mode) != 0 )
		{
			continue;
		}
		UBOOL bAddIt = TRUE;
		for( INT Index=0; Index<Resolutions.Num(); Index++ )
		{
			const FScreenResolutionRHI& Existing = Resolutions(Index);
			if( Existing.Width == (DWORD)Mode.w && Existing.Height == (DWORD)Mode.h && (bIgnoreRefreshRate || Existing.RefreshRate == (DWORD)Mode.refresh_rate) )
			{
				bAddIt = FALSE;
				break;
			}
		}
		if( bAddIt )
		{
			const INT Index = Resolutions.AddZeroed();
			Resolutions(Index).Width = Mode.w;
			Resolutions(Index).Height = Mode.h;
			Resolutions(Index).RefreshRate = Mode.refresh_rate;
		}
	}
	return Resolutions.Num() > 0;
}
