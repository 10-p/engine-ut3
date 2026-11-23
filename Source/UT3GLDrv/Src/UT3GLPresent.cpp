/*=============================================================================
	UT3GLPresent.cpp: how an HDR frame leaves the OpenGL renderer (UT3HDR.h).

	The frame's back buffer holds colours encoded with the display's gamma, 1.0 the paper white. The encode pass
	turns them into what the output takes: it decodes them as an SDR display would, gives paper white its nits,
	and writes HDR10 (BT.2020 primaries, PQ), scRGB (linear, 1.0 = 80 nits), a page's extended sRGB (1.0 = the
	browser's SDR white) or, for looking at an HDR frame on an SDR window, the colours cut off at paper white.
=============================================================================*/

#ifdef __EMSCRIPTEN__
#include <emscripten.h>			// (before the engine's headers: they define clock() as a macro)
#endif
#include "UT3GLDrvPrivate.h"

#if UT3_WITH_HDR

#if PLATFORM_UNIX && !PLATFORM_WEB
/** A splash picture SDL shows goes (SDL2Splash.cpp). */
extern void appHideSplash();
#endif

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
		const INT Support = MAIN_THREAD_EM_ASM_INT({
			if( typeof WebGL2RenderingContext === 'undefined'
				|| !('drawingBufferStorage' in WebGL2RenderingContext.prototype)
				|| !('drawingBufferToneMapping' in WebGL2RenderingContext.prototype) )
			{
				return 0;
			}
			return (typeof matchMedia === 'function' && matchMedia('(dynamic-range: high)').matches) ? 2 : 1;
		});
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
	// x: 1 the calibration picture, y: the quad's width over its height
	"uniform vec4 u_pattern;\n"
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
	"void main()\n"
	"{\n"
	// The frame as an SDR display would show it, paper white at its nits, nothing above the display's peak.
	"	vec3 nits = min(pow(max(texture(u_tex, v_uv).rgb, 0.0), vec3(u_values.w)) * u_values.x, u_values.y);\n"
	"	if( u_pattern.x > 0.5 )\n"
	"	{\n"
	// The calibration picture: on a dim field a box as bright as a signal can say, which a display shows at its
	// own peak, and in it a box at the peak that is set: the setting is right when the inner box is just lost in
	// the outer one. Bars of paper white above and below.
	"		vec2 p = abs(v_pos - 0.5) * vec2(u_pattern.y, 1.0);\n"
	"		float d = max(p.x, p.y);\n"
	"		nits = vec3(d < 0.12 ? u_values.y : d < 0.25 ? 10000.0 : p.y > 0.4 ? u_values.x : 10.0);\n"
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
	const FLOAT Pattern[4] = { Settings.bPattern ? 1.0f : 0.0f, (FLOAT)SizeX / Max(SizeY,1), 0.0f, 0.0f };
	GL.Uniform4fv(HDRProgramPattern,1,Pattern);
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
