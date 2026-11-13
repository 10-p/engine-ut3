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
		Key.DepthRenderbuffer = Depth->Renderbuffer;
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
	if( !bHasColor )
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
	else if( Key.DepthRenderbuffer )
	{
		GL.FramebufferRenderbuffer(GL_FRAMEBUFFER,DepthAttachment,GL_RENDERBUFFER,Key.DepthRenderbuffer);
	}
	const GLenum Status = GL.CheckFramebufferStatus(GL_FRAMEBUFFER);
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

	if( GOpenGLTraceFrames > 0 && CurrentRenderTarget && CurrentFramebuffer && !GOpenGLFormats[CurrentRenderTarget->Format].bDepth )
	{
		// what the target that is left holds in its middle
		FLOAT Pixel[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
		GL.BindFramebuffer(GL_READ_FRAMEBUFFER,CurrentFramebuffer);
		GL.ReadPixels(CurrentRenderTarget->SizeX / 2,CurrentRenderTarget->SizeY / 2,1,1,GL_RGBA,GL_FLOAT,Pixel);
		debugf(TEXT("gltrace: leaving %s %ux%u%s after %i draws (%i skipped): middle = %g %g %g %g"),GPixelFormats[CurrentRenderTarget->Format].Name,
			CurrentRenderTarget->SizeX,CurrentRenderTarget->SizeY,CurrentRenderTarget->bBackBuffer ? TEXT(" (back buffer)") : TEXT(""),
			GOpenGLTraceDraws,GOpenGLTraceSkippedDraws,Pixel[0],Pixel[1],Pixel[2],Pixel[3]);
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
	if(ResolveTargetTexture)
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

void FOpenGLDynamicRHI::AttachToScratch(GLenum FramebufferTarget,FOpenGLTextureBase* Texture,GLenum FaceTarget)
{
	// both attachment points are set, so that nothing of the last use stays
	const UBOOL bDepth = IsDepthFormat(Texture->Format);
	GL.FramebufferTexture2D(FramebufferTarget,GL_COLOR_ATTACHMENT0,bDepth ? GL_TEXTURE_2D : FaceTarget,bDepth ? 0 : Texture->Texture,0);
	GL.FramebufferTexture2D(FramebufferTarget,GL_DEPTH_ATTACHMENT,bDepth ? FaceTarget : GL_TEXTURE_2D,bDepth ? Texture->Texture : 0,0);
	if( FramebufferTarget == GL_READ_FRAMEBUFFER )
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
	if( !Destination || !SourceSurface->Texture2D )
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

	// Both textures hold their rows in the same order: a plain copy.
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,ScratchReadFramebuffer);
	AttachToScratch(GL_READ_FRAMEBUFFER,SourceSurface->Texture2D,GL_TEXTURE_2D);
	GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,ScratchDrawFramebuffer);
	AttachToScratch(GL_DRAW_FRAMEBUFFER,Destination,DestinationTarget);
	GL.Disable(GL_SCISSOR_TEST);
	GL.BlitFramebuffer(X1,Y1,X2,Y2,X1,Y1,X2,Y2,IsDepthFormat(SourceSurface->Format) ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT,GL_NEAREST);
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
	GL.BindFramebuffer(GL_READ_FRAMEBUFFER,ScratchReadFramebuffer);
	if( Surface->ResolveTargetTextureCube )
	{
		AttachToScratch(GL_READ_FRAMEBUFFER,Surface->ResolveTargetTextureCube,GL_TEXTURE_CUBE_MAP_POSITIVE_X + CubeFace);
	}
	else if( Surface->ResolveTargetTexture2D )
	{
		AttachToScratch(GL_READ_FRAMEBUFFER,Surface->ResolveTargetTexture2D,GL_TEXTURE_2D);
	}
	else if( Surface->Texture2D )
	{
		AttachToScratch(GL_READ_FRAMEBUFFER,Surface->Texture2D,GL_TEXTURE_2D);
	}
	else
	{
		appMemzero(&OutData(0),OutData.Num());
		RestoreFramebuffer();
		return;
	}

	const GLenum InternalFormat = GOpenGLFormats[Surface->Format].InternalFormat;
	if( InternalFormat == GL_RGBA16F || InternalFormat == GL_RGBA32F )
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
		GL.ReadPixels(MinX,MinY,SizeX,SizeY,GL_BGRA,GL_UNSIGNED_BYTE,&OutData(0));
	}
	RestoreFramebuffer();
	OpenGLCheckError(TEXT("ReadSurfaceData"));
}
