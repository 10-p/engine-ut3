/*=============================================================================
	UT3GLRenderTarget.cpp: OpenGL render target implementation.
=============================================================================*/

#include "UT3GLDrvPrivate.h"
#include "ScreenRendering.h"

static UBOOL IsDepthFormat(BYTE Format)
{
	return GOpenGLFormats[Format].bDepth;
}

FOpenGLSurface::~FOpenGLSurface()
{
	if( Renderbuffer && GOpenGLRHI )
	{
		GOpenGLRHI->OnRenderbufferDeleted(Renderbuffer);
		GL.DeleteRenderbuffers(1,&Renderbuffer);
	}
	if( SingleSampleRenderbuffer && GOpenGLRHI )
	{
		GOpenGLRHI->OnRenderbufferDeleted(SingleSampleRenderbuffer);
		GL.DeleteRenderbuffers(1,&SingleSampleRenderbuffer);
	}
}

/** Whether a multisampled buffer is resolved through a renderbuffer of one sample per pixel before it is copied into
 *  its texture: -1 until the first resolve tells (CopyToResolveTarget). */
static INT GResolveThroughRenderbuffer = -1;

UINT FOpenGLDynamicRHI::GetNumSamples(DWORD Flags,BYTE Format)
{
	if( !(Flags & TargetSurfCreate_Multisample) )
	{
		return 1;
	}
	UINT NumSamples = 1;
	if( GSystemSettings.MaxMultiSamples > 1 && GL.RenderbufferStorageMultisample && !ParseParam(appCmdLine(),TEXT("nomsaa")) )
	{
		NumSamples = Clamp<INT>(GSystemSettings.MaxMultiSamples,1,MaxSamples);
	}
	// (said when the scene's targets are first made, and again when the count changes)
	static UINT SaidSamples = 0;
	if( NumSamples != SaidSamples )
	{
		SaidSamples = NumSamples;
		debugf(NAME_Init,TEXT("OpenGL renderer: the scene is drawn with %u sample%s per pixel"),NumSamples,NumSamples == 1 ? TEXT("") : TEXT("s"));
	}
	return NumSamples;
}

GLuint FOpenGLDynamicRHI::GetDepthRenderbufferFor(FOpenGLSurface* Color,FOpenGLSurface* Depth)
{
	if( !Depth || !Depth->Renderbuffer )
	{
		return 0;
	}
	if( Depth->NumSamples <= 1 || !Color || Color->NumSamples == Depth->NumSamples )
	{
		return Depth->Renderbuffer;
	}

	// A colour target with one sample per pixel cannot be drawn to with a multisampled depth buffer: it gets the
	// depth buffer's copy with one sample per pixel, brought up to date now.
	if( !Depth->SingleSampleRenderbuffer )
	{
		GL.GenRenderbuffers(1,&Depth->SingleSampleRenderbuffer);
		GL.BindRenderbuffer(GL_RENDERBUFFER,Depth->SingleSampleRenderbuffer);
		GL.RenderbufferStorage(GL_RENDERBUFFER,GOpenGLFormats[Depth->Format].InternalFormat,Depth->SizeX,Depth->SizeY);
	}
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,ScratchReadFramebuffer);
	AttachRenderbufferToScratch(GL_READ_FRAMEBUFFER,Depth->Renderbuffer,Depth->Format);
	GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,ScratchDrawFramebuffer);
	AttachRenderbufferToScratch(GL_DRAW_FRAMEBUFFER,Depth->SingleSampleRenderbuffer,Depth->Format);
	GL.Disable(GL_SCISSOR_TEST);
	GL.BlitFramebuffer(0,0,Depth->SizeX,Depth->SizeY,0,0,Depth->SizeX,Depth->SizeY,
		GL_DEPTH_BUFFER_BIT | (Depth->Format == PF_DepthStencil ? GL_STENCIL_BUFFER_BIT : 0),GL_NEAREST);
	if( bScissorEnabled )
	{
		GL.Enable(GL_SCISSOR_TEST);
	}
	return Depth->SingleSampleRenderbuffer;
}

/*-----------------------------------------------------------------------------
	Framebuffer objects.
-----------------------------------------------------------------------------*/

void FOpenGLDynamicRHI::OnTextureDeleted(GLuint Texture)
{
	for( INT Index=Framebuffers.Num()-1; Index>=0; Index-- )
	{
		if( Framebuffers(Index).ColorTexture == Texture || Framebuffers(Index).DepthTexture == Texture )
		{
			if( Framebuffers(Index).Framebuffer == CurrentFramebuffer )
			{
				CurrentFramebuffer = 0;
				GL.BindFramebuffer(GL_FRAMEBUFFER,0);
			}
			GL.DeleteFramebuffers(1,&Framebuffers(Index).Framebuffer);
			Framebuffers.Remove(Index);
		}
	}
}

void FOpenGLDynamicRHI::OnRenderbufferDeleted(GLuint Renderbuffer)
{
	for( INT Index=Framebuffers.Num()-1; Index>=0; Index-- )
	{
		if( Framebuffers(Index).ColorRenderbuffer == Renderbuffer || Framebuffers(Index).DepthRenderbuffer == Renderbuffer )
		{
			if( Framebuffers(Index).Framebuffer == CurrentFramebuffer )
			{
				CurrentFramebuffer = 0;
				GL.BindFramebuffer(GL_FRAMEBUFFER,0);
			}
			GL.DeleteFramebuffers(1,&Framebuffers(Index).Framebuffer);
			Framebuffers.Remove(Index);
		}
	}
}

GLuint FOpenGLDynamicRHI::GetFramebuffer(FOpenGLSurface* Color,FOpenGLSurface* Depth)
{
	FOpenGLFramebuffer Key;
	appMemzero(&Key,sizeof(Key));
	if( Color )
	{
		Key.ColorTexture = Color->AttachTexture;
		Key.ColorTarget = Color->AttachTexture ? Color->AttachTarget : 0;
		Key.ColorRenderbuffer = Color->Renderbuffer;
	}
	if( Depth )
	{
		Key.DepthTexture = Depth->AttachTexture;
		Key.DepthRenderbuffer = GetDepthRenderbufferFor(Color,Depth);
		Key.bDepthHasStencil = Depth->Format == PF_DepthStencil;
	}
	for( INT Index=0; Index<Framebuffers.Num(); Index++ )
	{
		const FOpenGLFramebuffer& Existing = Framebuffers(Index);
		if( Existing.ColorTexture == Key.ColorTexture && Existing.ColorTarget == Key.ColorTarget && Existing.ColorRenderbuffer == Key.ColorRenderbuffer
		&&	Existing.DepthTexture == Key.DepthTexture && Existing.DepthRenderbuffer == Key.DepthRenderbuffer )
		{
			return Existing.Framebuffer;
		}
	}

	GL.GenFramebuffers(1,&Key.Framebuffer);
	GL.BindFramebuffer(GL_FRAMEBUFFER,Key.Framebuffer);
	if( Key.ColorTexture )
	{
		// a depth texture drawn to as the "colour" target (a shadow depth buffer) goes to the depth attachment
		const GLenum Attachment = (Color && IsDepthFormat(Color->Format)) ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
		GL.FramebufferTexture2D(GL_FRAMEBUFFER,Attachment,Key.ColorTarget,Key.ColorTexture,0);
	}
	else if( Key.ColorRenderbuffer )
	{
		GL.FramebufferRenderbuffer(GL_FRAMEBUFFER,(Color && IsDepthFormat(Color->Format)) ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,Key.ColorRenderbuffer);
	}
	const UBOOL bHasColor = Color && !IsDepthFormat(Color->Format);
	if( !bHasColor && GL.DrawBuffers )
	{
		const GLenum None = GL_NONE;
		GL.DrawBuffers(1,&None);
		GL.ReadBuffer(GL_NONE);
	}
	const GLenum DepthAttachment = Key.bDepthHasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
	if( Key.DepthTexture )
	{
		GL.FramebufferTexture2D(GL_FRAMEBUFFER,DepthAttachment,Depth->AttachTarget,Key.DepthTexture,0);
	}
	else if( Key.DepthRenderbuffer && GOpenGLES2 && !PLATFORM_WEB && Key.bDepthHasStencil )
	{
		// (OpenGL ES 2.0 has no attachment point for both: the one render buffer goes to each)
		GL.FramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,Key.DepthRenderbuffer);
		GL.FramebufferRenderbuffer(GL_FRAMEBUFFER,GL_STENCIL_ATTACHMENT,GL_RENDERBUFFER,Key.DepthRenderbuffer);
	}
	else if( Key.DepthRenderbuffer )
	{
		GL.FramebufferRenderbuffer(GL_FRAMEBUFFER,DepthAttachment,GL_RENDERBUFFER,Key.DepthRenderbuffer);
	}
	// (asking holds a browser's frame up until its graphics process has made the framebuffer: there only with -glcheck)
	const GLenum Status = (PLATFORM_WEB && !OPENGL_CHECKING) ? GL_FRAMEBUFFER_COMPLETE : GL.CheckFramebufferStatus(GL_FRAMEBUFFER);
	if( Status != GL_FRAMEBUFFER_COMPLETE )
	{
		debugf(NAME_Warning,TEXT("OpenGL framebuffer is not complete (0x%04x): colour %s %ux%u, depth %s %ux%u"),Status,
			Color ? GPixelFormats[Color->Format].Name : TEXT("none"),Color ? Color->SizeX : 0,Color ? Color->SizeY : 0,
			Depth ? GPixelFormats[Depth->Format].Name : TEXT("none"),Depth ? Depth->SizeX : 0,Depth ? Depth->SizeY : 0);
	}
	Framebuffers.AddItem(Key);
	// (the caller binds what it needs; what was bound before is not any more)
	CurrentFramebuffer = Key.Framebuffer;
	return Key.Framebuffer;
}

void FOpenGLDynamicRHI::RestoreFramebuffer()
{
	// (between frames nothing is set)
	CurrentFramebuffer = (CurrentRenderTarget || CurrentDepthTarget) ? GetFramebuffer(CurrentRenderTarget,CurrentDepthTarget) : 0;
	GL.BindFramebuffer(GL_FRAMEBUFFER,CurrentFramebuffer);
}

void FOpenGLDynamicRHI::SetRenderTarget(FSurfaceRHIParamRef NewRenderTargetRHI, FSurfaceRHIParamRef NewDepthStencilTargetRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Surface,NewRenderTarget);
	DYNAMIC_CAST_OPENGLRESOURCE(Surface,NewDepthStencilTarget);

	if( OPENGL_TRACING && CurrentRenderTarget && CurrentFramebuffer && !GOpenGLFormats[CurrentRenderTarget->Format].bDepth && CurrentRenderTarget->NumSamples <= 1 )
	{
		// what the target that is left holds at the traced pixel (GLTRACE <frames> <x> <y>; its middle by default):
		// a float target read as floats, any other as bytes
		FLOAT Pixel[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
		const INT X = GOpenGLTracePixelX >= 0 ? Min<INT>(GOpenGLTracePixelX,CurrentRenderTarget->SizeX - 1) : CurrentRenderTarget->SizeX / 2;
		const INT Y = GOpenGLTracePixelY >= 0 ? Min<INT>(GOpenGLTracePixelY,CurrentRenderTarget->SizeY - 1) : CurrentRenderTarget->SizeY / 2;
		GL.BindFramebuffer(GOpenGLES2 ? GL_FRAMEBUFFER : GL_READ_FRAMEBUFFER,CurrentFramebuffer);
		const EPixelFormat Format = (EPixelFormat)CurrentRenderTarget->Format;
		if( Format == PF_FloatRGBA || Format == PF_A32B32G32R32F || Format == PF_R32F || Format == PF_G16R16F || Format == PF_FloatRGB )
		{
			GL.ReadPixels(X,Y,1,1,GL_RGBA,GL_FLOAT,Pixel);
		}
		else
		{
			BYTE Bytes[4] = { 0, 0, 0, 0 };
			GL.ReadPixels(X,Y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,Bytes);
			for( INT Channel = 0; Channel < 4; Channel++ )
			{
				Pixel[Channel] = Bytes[Channel] / 255.0f;
			}
		}
		debugf(TEXT("gltrace: leaving %s %ux%u%s after %i draws (%i skipped): pixel %i,%i = %g %g %g %g"),GPixelFormats[CurrentRenderTarget->Format].Name,
			CurrentRenderTarget->SizeX,CurrentRenderTarget->SizeY,CurrentRenderTarget->bBackBuffer ? TEXT(" (back buffer)") : TEXT(""),
			GOpenGLTraceDraws,GOpenGLTraceSkippedDraws,X,Y,Pixel[0],Pixel[1],Pixel[2],Pixel[3]);
		GL.GetError();
	}

	// Without a colour target Direct3D draws to the back buffer.
	if( !NewRenderTarget )
	{
		check( BackBuffer );
		NewRenderTarget = BackBuffer;
	}
	CurrentRenderTarget = NewRenderTarget;
	CurrentDepthTarget = NewDepthStencilTarget;
	CurrentFramebuffer = GetFramebuffer(NewRenderTarget,NewDepthStencilTarget);
	GL.BindFramebuffer(GL_FRAMEBUFFER,CurrentFramebuffer);

	// Direct3D sets the viewport to the whole of a new render target, and ends scissoring to the old one's size.
	UINT SizeX = NewRenderTarget->SizeX;
	UINT SizeY = NewRenderTarget->SizeY;
	if( DrawingViewport && NewRenderTarget == BackBuffer )
	{
		SizeX = DrawingViewport->GetSizeX();
		SizeY = DrawingViewport->GetSizeY();
	}
	SetViewport(0,0,0.0f,SizeX,SizeY,1.0f);
	RepeatUnusedClear();
	OpenGLCheckError(TEXT("SetRenderTarget"));
}

/*-----------------------------------------------------------------------------
	Surfaces.
-----------------------------------------------------------------------------*/

FSurfaceRHIRef FOpenGLDynamicRHI::CreateTargetableSurface(
	UINT SizeX,
	UINT SizeY,
	BYTE Format,
	FTexture2DRHIParamRef ResolveTargetTextureRHI,
	DWORD Flags,
	const TCHAR* UsageStr
	)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Texture2D,ResolveTargetTexture);

	FOpenGLSurface* Surface = new FOpenGLSurface(SizeX,SizeY,Format);
	Surface->NumSamples = GetNumSamples(Flags,Format);
	if( Surface->NumSamples > 1 )
	{
		// Multisampled: a render buffer with several samples per pixel, resolved into the texture when asked.
		checkMsg(!(Flags&TargetSurfCreate_Readable),TEXT("Cannot allocate resolvable surfaces with the readable flag."));
		Surface->ResolveTargetTexture2D = ResolveTargetTexture;
		GL.GenRenderbuffers(1,&Surface->Renderbuffer);
		GL.BindRenderbuffer(GL_RENDERBUFFER,Surface->Renderbuffer);
		GL.RenderbufferStorageMultisample(GL_RENDERBUFFER,Surface->NumSamples,GOpenGLFormats[Format].InternalFormat,SizeX,SizeY);
	}
	else if(ResolveTargetTexture)
	{
		checkMsg(!(Flags&TargetSurfCreate_Readable),TEXT("Cannot allocate resolvable surfaces with the readable flag."));
		Surface->ResolveTargetTexture2D = ResolveTargetTexture;
		if(Flags&TargetSurfCreate_Dedicated)
		{
			// A texture of its own to draw to, copied to the resolve target when asked.
			Surface->Texture2D = new FOpenGLTexture2D(GL_TEXTURE_2D,SizeX,SizeY,Format,1,TexCreate_ResolveTargetable);
		}
		else
		{
			// Simply draw to the level 0 of the resolve target texture.
			Surface->Texture2D = ResolveTargetTexture;
		}
		Surface->AttachTexture = Surface->Texture2D->Texture;
		Surface->AttachTarget = GL_TEXTURE_2D;
	}
	else
	{
		checkMsg((Flags&TargetSurfCreate_Dedicated),TEXT("Cannot allocated non-dedicated unresolvable surfaces."));
		if(IsDepthFormat(Format))
		{
			// A depth buffer nothing reads as a texture.
			GL.GenRenderbuffers(1,&Surface->Renderbuffer);
			GL.BindRenderbuffer(GL_RENDERBUFFER,Surface->Renderbuffer);
			GL.RenderbufferStorage(GL_RENDERBUFFER,GOpenGLFormats[Format].InternalFormat,SizeX,SizeY);
		}
		else
		{
			checkMsg((Flags&TargetSurfCreate_Readable),TEXT("Surface created which isn't readable or resolvable.  Is that intentional?"));
			Surface->Texture2D = new FOpenGLTexture2D(GL_TEXTURE_2D,SizeX,SizeY,Format,1,TexCreate_ResolveTargetable);
			Surface->AttachTexture = Surface->Texture2D->Texture;
			Surface->AttachTarget = GL_TEXTURE_2D;
		}
	}
	OpenGLCheckError(TEXT("CreateTargetableSurface"));
	return Surface;
}

FSurfaceRHIRef FOpenGLDynamicRHI::CreateTargetableCubeSurface(
	UINT SizeX,
	BYTE Format,
	FTextureCubeRHIParamRef ResolveTargetTextureRHI,
	ECubeFace CubeFace,
	DWORD Flags,
	const TCHAR* UsageStr
	)
{
	DYNAMIC_CAST_OPENGLRESOURCE(TextureCube,ResolveTargetTexture);

	check(Format != PF_DepthStencil);
	if(!ResolveTargetTexture)
	{
		checkMsg(FALSE,TEXT("No resolve target cube texture specified.  Just use RHICreateTargetableSurface instead."));
		return NULL;
	}
	checkMsg(!(Flags&TargetSurfCreate_Readable),TEXT("Cannot allocate resolvable surfaces with the readable flag."));

	FOpenGLSurface* Surface = new FOpenGLSurface(SizeX,SizeX,Format);
	Surface->ResolveTargetTextureCube = ResolveTargetTexture;
	if(Flags&TargetSurfCreate_Dedicated)
	{
		// A 2D texture to draw to, copied to a face of the cube when asked.
		Surface->Texture2D = new FOpenGLTexture2D(GL_TEXTURE_2D,SizeX,SizeX,Format,1,TexCreate_ResolveTargetable);
		Surface->AttachTexture = Surface->Texture2D->Texture;
		Surface->AttachTarget = GL_TEXTURE_2D;
	}
	else
	{
		// Draw to the face itself.
		Surface->TextureCube = ResolveTargetTexture;
		Surface->AttachTexture = ResolveTargetTexture->Texture;
		Surface->AttachTarget = GL_TEXTURE_CUBE_MAP_POSITIVE_X + CubeFace;
	}
	return Surface;
}

void FOpenGLDynamicRHI::AttachRenderbufferToScratch(GLenum FramebufferTarget,GLuint Renderbuffer,BYTE Format)
{
	const UBOOL bDepth = IsDepthFormat(Format);
	GL.FramebufferTexture2D(FramebufferTarget,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
	GL.FramebufferTexture2D(FramebufferTarget,GL_DEPTH_STENCIL_ATTACHMENT,GL_TEXTURE_2D,0,0);
	if( bDepth )
	{
		GL.FramebufferRenderbuffer(FramebufferTarget,Format == PF_DepthStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,Renderbuffer);
	}
	else
	{
		GL.FramebufferRenderbuffer(FramebufferTarget,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,Renderbuffer);
	}
	if( !GL.DrawBuffers )
	{
		// (OpenGL ES 2.0: one colour attachment, nothing to choose)
	}
	else if( FramebufferTarget == GL_READ_FRAMEBUFFER )
	{
		GL.ReadBuffer(bDepth ? GL_NONE : GL_COLOR_ATTACHMENT0);
	}
	else
	{
		const GLenum Buffer = bDepth ? GL_NONE : GL_COLOR_ATTACHMENT0;
		GL.DrawBuffers(1,&Buffer);
	}
}

void FOpenGLDynamicRHI::AttachToScratch(GLenum FramebufferTarget,FOpenGLTextureBase* Texture,GLenum FaceTarget)
{
	// (render buffers of an earlier use go)
	GL.FramebufferRenderbuffer(FramebufferTarget,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,0);
	GL.FramebufferRenderbuffer(FramebufferTarget,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,0);
	// both attachment points are set, so that nothing of the last use stays
	const UBOOL bDepth = IsDepthFormat(Texture->Format);
	GL.FramebufferTexture2D(FramebufferTarget,GL_COLOR_ATTACHMENT0,bDepth ? GL_TEXTURE_2D : FaceTarget,bDepth ? 0 : Texture->Texture,0);
	GL.FramebufferTexture2D(FramebufferTarget,GL_DEPTH_ATTACHMENT,bDepth ? FaceTarget : GL_TEXTURE_2D,bDepth ? Texture->Texture : 0,0);
	if( !GL.DrawBuffers )
	{
		// (OpenGL ES 2.0: one colour attachment, nothing to choose)
	}
	else if( FramebufferTarget == GL_READ_FRAMEBUFFER )
	{
		GL.ReadBuffer(bDepth ? GL_NONE : GL_COLOR_ATTACHMENT0);
	}
	else
	{
		const GLenum Buffer = bDepth ? GL_NONE : GL_COLOR_ATTACHMENT0;
		GL.DrawBuffers(1,&Buffer);
	}
}

/**
* Copies the contents of the given surface to its resolve target texture.
* @param SourceSurface - surface with a resolve texture to copy to
* @param bKeepOriginalSurface - TRUE if the original surface will still be used after this function so must remain valid
* @param ResolveParams - optional resolve params
*/
void FOpenGLDynamicRHI::CopyToResolveTarget(FSurfaceRHIParamRef SourceSurfaceRHI, UBOOL bKeepOriginalSurface, const FResolveParams& ResolveParams)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Surface,SourceSurface);

	// A surface that draws straight into its resolve target has nothing to copy.
	FOpenGLTextureBase* Destination = NULL;
	GLenum DestinationTarget = GL_TEXTURE_2D;
	if( SourceSurface->ResolveTargetTexture2D )
	{
		if( SourceSurface->Texture2D == SourceSurface->ResolveTargetTexture2D )
		{
			return;
		}
		Destination = SourceSurface->ResolveTargetTexture2D;
	}
	else if( SourceSurface->ResolveTargetTextureCube )
	{
		if( SourceSurface->TextureCube == SourceSurface->ResolveTargetTextureCube )
		{
			return;
		}
		Destination = SourceSurface->ResolveTargetTextureCube;
		DestinationTarget = GL_TEXTURE_CUBE_MAP_POSITIVE_X + ResolveParams.CubeFace;
	}
	if( !Destination || (!SourceSurface->Texture2D && SourceSurface->NumSamples <= 1) )
	{
		return;
	}

	INT X1 = 0, Y1 = 0, X2 = Min(SourceSurface->SizeX,Destination->SizeX), Y2 = Min(SourceSurface->SizeY,Destination->SizeY);
	if (ResolveParams.X1 >= 0 && ResolveParams.X2 >= 0 && ResolveParams.Y1 >= 0 && ResolveParams.Y2 >= 0)
	{
		X1 = ResolveParams.X1;
		Y1 = ResolveParams.Y1;
		X2 = ResolveParams.X2;
		Y2 = ResolveParams.Y2;
	}

	if( GOpenGLES2 )
	{
		// No blit there: the part is drawn into the destination, texel for texel. (A depth format cannot be.)
		if( SourceSurface->Texture2D && !IsDepthFormat(SourceSurface->Format) && !IsDepthFormat(Destination->Format) )
		{
			GL.BindFramebuffer(GL_FRAMEBUFFER,ScratchDrawFramebuffer);
			AttachToScratch(GL_FRAMEBUFFER,Destination,DestinationTarget);
			FOpenGLTextureBase* Source = SourceSurface->Texture2D;
			DrawCopyQuad(Source,(FLOAT)X1 / Source->SizeX,(FLOAT)Y1 / Source->SizeY,(FLOAT)X2 / Source->SizeX,(FLOAT)Y2 / Source->SizeY,X1,Y1,X2 - X1,Y2 - Y1,FALSE);
			RestoreFramebuffer();
			OpenGLCheckError(TEXT("CopyToResolveTarget"));
		}
		return;
	}

	// Both textures hold their rows in the same order: a plain copy.
	const GLbitfield Mask = IsDepthFormat(SourceSurface->Format) ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT;
	GL.Disable(GL_SCISSOR_TEST);
	UBOOL bCopied = FALSE;
	if( SourceSurface->NumSamples <= 1 || GResolveThroughRenderbuffer != 1 )
	{
		const UBOOL bFirstResolve = SourceSurface->NumSamples > 1 && GResolveThroughRenderbuffer < 0;
		if( bFirstResolve )
		{
			while( GL.GetError() != GL_NO_ERROR )
			{
			}
		}
		GL.BindFramebuffer(GL_READ_FRAMEBUFFER,ScratchReadFramebuffer);
		if( SourceSurface->NumSamples > 1 )
		{
			// (the copy of a multisampled buffer is its resolve: each pixel the mean of its samples)
			AttachRenderbufferToScratch(GL_READ_FRAMEBUFFER,SourceSurface->Renderbuffer,SourceSurface->Format);
		}
		else
		{
			AttachToScratch(GL_READ_FRAMEBUFFER,SourceSurface->Texture2D,GL_TEXTURE_2D);
		}
		GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,ScratchDrawFramebuffer);
		AttachToScratch(GL_DRAW_FRAMEBUFFER,Destination,DestinationTarget);
		GL.BlitFramebuffer(X1,Y1,X2,Y2,X1,Y1,X2,Y2,Mask,GL_NEAREST);
		bCopied = TRUE;
		if( bFirstResolve )
		{
			// (the Android emulator's OpenGL ES translator refuses it, for a texture of the same format and size)
			GResolveThroughRenderbuffer = GL.GetError() == GL_INVALID_OPERATION ? 1 : 0;
			bCopied = !GResolveThroughRenderbuffer;
			if( GResolveThroughRenderbuffer )
			{
				debugf(NAME_Init,TEXT("OpenGL renderer: the driver resolves no multisampled buffer into a texture; the resolve goes through a renderbuffer"));
			}
		}
	}
	if( !bCopied )
	{
		// The resolve into a renderbuffer of one sample per pixel and the source's format, then a plain copy.
		if( !SourceSurface->SingleSampleRenderbuffer )
		{
			GL.GenRenderbuffers(1,&SourceSurface->SingleSampleRenderbuffer);
			GL.BindRenderbuffer(GL_RENDERBUFFER,SourceSurface->SingleSampleRenderbuffer);
			GL.RenderbufferStorage(GL_RENDERBUFFER,GOpenGLFormats[SourceSurface->Format].InternalFormat,SourceSurface->SizeX,SourceSurface->SizeY);
		}
		GL.BindFramebuffer(GL_READ_FRAMEBUFFER,ScratchReadFramebuffer);
		AttachRenderbufferToScratch(GL_READ_FRAMEBUFFER,SourceSurface->Renderbuffer,SourceSurface->Format);
		GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,ScratchDrawFramebuffer);
		AttachRenderbufferToScratch(GL_DRAW_FRAMEBUFFER,SourceSurface->SingleSampleRenderbuffer,SourceSurface->Format);
		GL.BlitFramebuffer(X1,Y1,X2,Y2,X1,Y1,X2,Y2,Mask,GL_NEAREST);
		AttachRenderbufferToScratch(GL_READ_FRAMEBUFFER,SourceSurface->SingleSampleRenderbuffer,SourceSurface->Format);
		AttachToScratch(GL_DRAW_FRAMEBUFFER,Destination,DestinationTarget);
		GL.BlitFramebuffer(X1,Y1,X2,Y2,X1,Y1,X2,Y2,Mask,GL_NEAREST);
	}
	if( bScissorEnabled )
	{
		GL.Enable(GL_SCISSOR_TEST);
	}
	RestoreFramebuffer();
	OpenGLCheckError(TEXT("CopyToResolveTarget"));
}

void FOpenGLDynamicRHI::CopyFromResolveTargetFast(FSurfaceRHIParamRef DestSurface)
{
	// these need to be referenced in order for the FScreenVertexShader/FScreenPixelShader types to not be compiled out on PC
	TShaderMapRef<FScreenVertexShader> ScreenVertexShader(GetGlobalShaderMap());
	TShaderMapRef<FScreenPixelShader> ScreenPixelShader(GetGlobalShaderMap());
}

void FOpenGLDynamicRHI::CopyFromResolveTarget(FSurfaceRHIParamRef DestSurface)
{
	// not needed
}

/** Helper for accessing R16G16 colors. */
struct FOpenGLR16G16
{
	WORD R;
	WORD G;
};

void FOpenGLDynamicRHI::ReadSurfaceData(FSurfaceRHIParamRef SurfaceRHI,UINT MinX,UINT MinY,UINT MaxX,UINT MaxY,TArray<BYTE>& OutData,ECubeFace CubeFace)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Surface,Surface);

	const UINT SizeX = MaxX - MinX + 1;
	const UINT SizeY = MaxY - MinY + 1;

	// Allocate the output buffer.
	OutData.Empty(SizeX * SizeY * sizeof(FColor));
	OutData.Add(SizeX * SizeY * sizeof(FColor));

	// Read what a sampler of the surface's texture would see.
	const GLenum ReadTarget = GOpenGLES2 ? GL_FRAMEBUFFER : GL_READ_FRAMEBUFFER;
	GL.BindFramebuffer(ReadTarget,ScratchReadFramebuffer);
	if( Surface->ResolveTargetTextureCube )
	{
		AttachToScratch(ReadTarget,Surface->ResolveTargetTextureCube,GL_TEXTURE_CUBE_MAP_POSITIVE_X + CubeFace);
	}
	else if( Surface->ResolveTargetTexture2D )
	{
		AttachToScratch(ReadTarget,Surface->ResolveTargetTexture2D,GL_TEXTURE_2D);
	}
	else if( Surface->Texture2D )
	{
		AttachToScratch(ReadTarget,Surface->Texture2D,GL_TEXTURE_2D);
	}
	else
	{
		appMemzero(&OutData(0),OutData.Num());
		RestoreFramebuffer();
		return;
	}

	const GLenum InternalFormat = GOpenGLFormats[Surface->Format].InternalFormat;
	if( Surface->bBackBuffer && InternalFormat == GL_RGBA16F )
	{
		// An HDR frame (UT3HDR.h): its colours as they are, what is brighter than paper white cut off there.
		TArray<FLOAT> FloatData;
		FloatData.Add(SizeX * SizeY * 4);
		GL.ReadPixels(MinX,MinY,SizeX,SizeY,GL_RGBA,GL_FLOAT,&FloatData(0));
		BYTE* Pixel = &OutData(0);
		for( UINT PixelIndex=0; PixelIndex<SizeX*SizeY; PixelIndex++, Pixel += 4 )
		{
			const FLOAT* SrcPtr = &FloatData(PixelIndex * 4);
			Pixel[0] = (BYTE)Clamp<INT>(appTrunc(SrcPtr[2] * 255.0f + 0.5f),0,255);
			Pixel[1] = (BYTE)Clamp<INT>(appTrunc(SrcPtr[1] * 255.0f + 0.5f),0,255);
			Pixel[2] = (BYTE)Clamp<INT>(appTrunc(SrcPtr[0] * 255.0f + 0.5f),0,255);
			Pixel[3] = (BYTE)Clamp<INT>(appTrunc(SrcPtr[3] * 255.0f + 0.5f),0,255);
		}
	}
	else if( InternalFormat == GL_RGBA16F || InternalFormat == GL_RGBA32F )
	{
		// A floating point target: scaled into the range it covers, as D3D9Drv does.
		TArray<FLOAT> FloatData;
		FloatData.Add(SizeX * SizeY * 4);
		GL.ReadPixels(MinX,MinY,SizeX,SizeY,GL_RGBA,GL_FLOAT,&FloatData(0));

		FPlane	MinValue(0.0f,0.0f,0.0f,0.0f),
				MaxValue(1.0f,1.0f,1.0f,1.0f);
		for( UINT PixelIndex=0; PixelIndex<SizeX*SizeY; PixelIndex++ )
		{
			const FLOAT* SrcPtr = &FloatData(PixelIndex * 4);
			MinValue.X = Min<FLOAT>(SrcPtr[0],MinValue.X);
			MinValue.Y = Min<FLOAT>(SrcPtr[1],MinValue.Y);
			MinValue.Z = Min<FLOAT>(SrcPtr[2],MinValue.Z);
			MinValue.W = Min<FLOAT>(SrcPtr[3],MinValue.W);
			MaxValue.X = Max<FLOAT>(SrcPtr[0],MaxValue.X);
			MaxValue.Y = Max<FLOAT>(SrcPtr[1],MaxValue.Y);
			MaxValue.Z = Max<FLOAT>(SrcPtr[2],MaxValue.Z);
			MaxValue.W = Max<FLOAT>(SrcPtr[3],MaxValue.W);
		}
		FColor* DestPtr = (FColor*)&OutData(0);
		for( UINT PixelIndex=0; PixelIndex<SizeX*SizeY; PixelIndex++ )
		{
			const FLOAT* SrcPtr = &FloatData(PixelIndex * 4);
			FColor NormalizedColor(
				FLinearColor(
				SrcPtr[0] / (MaxValue.X - MinValue.X),
				SrcPtr[1] / (MaxValue.Y - MinValue.Y),
				SrcPtr[2] / (MaxValue.Z - MinValue.Z),
				SrcPtr[3] / (MaxValue.W - MinValue.W)
				));
			DestPtr[PixelIndex] = NormalizedColor;
		}
	}
	else
	{
		// FColor's bytes are blue, green, red, alpha; the rows come top first, as they are stored.
		if( GOpenGLES )
		{
			// (red first is all OpenGL ES promises to read)
			GL.ReadPixels(MinX,MinY,SizeX,SizeY,GL_RGBA,GL_UNSIGNED_BYTE,&OutData(0));
			BYTE* Pixel = &OutData(0);
			for( UINT PixelIndex=0; PixelIndex<SizeX*SizeY; PixelIndex++, Pixel += 4 )
			{
				Exchange(Pixel[0],Pixel[2]);
			}
		}
		else
		{
			GL.ReadPixels(MinX,MinY,SizeX,SizeY,GL_BGRA,GL_UNSIGNED_BYTE,&OutData(0));
		}
	}
	RestoreFramebuffer();
	OpenGLCheckError(TEXT("ReadSurfaceData"));
}

/*-----------------------------------------------------------------------------
	Copies in a context without glBlitFramebuffer (GOpenGLES2).
-----------------------------------------------------------------------------*/

void FOpenGLDynamicRHI::DrawCopyQuad(FOpenGLTextureBase* Source,FLOAT U0,FLOAT V0,FLOAT U1,FLOAT V1,INT X,INT Y,INT SizeX,INT SizeY,UBOOL bLinear)
{
	if( !CopyProgram )
	{
		static const ANSICHAR* VertexText =
			"attribute vec2 a_pos;\nuniform vec4 u_uv;\nvarying vec2 v_uv;\n"
			"void main()\n{\n\tv_uv = u_uv.xy + a_pos * u_uv.zw;\n\tgl_Position = vec4(a_pos * 2.0 - 1.0, 0.0, 1.0);\n}\n";
		static const ANSICHAR* PixelText =
			"precision highp float;\nuniform sampler2D u_tex;\nvarying vec2 v_uv;\n"
			"void main()\n{\n\tgl_FragColor = texture2D(u_tex, v_uv);\n}\n";
		const GLuint VertexShader = GL.CreateShader(GL_VERTEX_SHADER);
		GL.ShaderSource(VertexShader,1,&VertexText,NULL);
		GL.CompileShader(VertexShader);
		const GLuint PixelShader = GL.CreateShader(GL_FRAGMENT_SHADER);
		GL.ShaderSource(PixelShader,1,&PixelText,NULL);
		GL.CompileShader(PixelShader);
		CopyProgram = GL.CreateProgram();
		GL.AttachShader(CopyProgram,VertexShader);
		GL.AttachShader(CopyProgram,PixelShader);
		GL.BindAttribLocation(CopyProgram,0,"a_pos");
		GL.LinkProgram(CopyProgram);
		GLint bLinked = 0;
		GL.GetProgramiv(CopyProgram,GL_LINK_STATUS,&bLinked);
		if( !bLinked )
		{
			appErrorf(TEXT("The OpenGL renderer's copy program does not link."));
		}
		GL.DeleteShader(VertexShader);
		GL.DeleteShader(PixelShader);
		GL.UseProgram(CopyProgram);
		GL.Uniform1i(GL.GetUniformLocation(CopyProgram,"u_tex"),0);
		CopyProgramUV = GL.GetUniformLocation(CopyProgram,"u_uv");
		static const FLOAT Corners[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
		GL.GenBuffers(1,&CopyVertexBuffer);
		GL.BindBuffer(GL_ARRAY_BUFFER,CopyVertexBuffer);
		GL.BufferData(GL_ARRAY_BUFFER,sizeof(Corners),Corners,GL_STATIC_DRAW);
	}

	// Nothing but the copy: the states the engine set are turned off, and put back. (They are known here: asking
	// the context for them is slow in a browser.)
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

	GL.UseProgram(CopyProgram);
	CurrentProgram = CopyProgram;
	const FLOAT UV[4] = { U0, V0, U1 - U0, V1 - V0 };
	GL.Uniform4fv(CopyProgramUV,1,UV);
	GL.ActiveTexture(GL_TEXTURE0);
	GL.BindTexture(GL_TEXTURE_2D,Source->Texture);
	FOpenGLSamplerState CopySampler;
	CopySampler.WrapS = CopySampler.WrapT = GL_CLAMP_TO_EDGE;
	CopySampler.MinFilter = CopySampler.MagFilter = bLinear ? GL_LINEAR : GL_NEAREST;
	ApplySamplerToTexture(Source,&CopySampler);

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
