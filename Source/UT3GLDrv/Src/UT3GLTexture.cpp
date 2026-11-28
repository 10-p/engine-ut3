/*=============================================================================
	UT3GLTexture.cpp: OpenGL texture RHI implementation.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

/** The texture unit kept for creating and filling textures, above the ones pixel shaders sample. */
#define SCRATCH_TEXTURE_UNIT 16

void FOpenGLDynamicRHI::BindScratchTexture(GLenum Target,GLuint Texture)
{
	GL.ActiveTexture(GL_TEXTURE0 + SCRATCH_TEXTURE_UNIT);
	GL.BindTexture(Target,Texture);
}

/*-----------------------------------------------------------------------------
	FOpenGLTextureBase.
-----------------------------------------------------------------------------*/

FOpenGLTextureBase::FOpenGLTextureBase(GLenum InTarget,UINT InSizeX,UINT InSizeY,BYTE InFormat,UINT InNumMips,DWORD Flags)
:	Texture(0)
,	Target(InTarget)
,	SizeX(InSizeX)
,	SizeY(InSizeY)
,	Format(InFormat)
,	NumMips(Max<UINT>(InNumMips,1))
,	bSRGB((Flags & TexCreate_SRGB) != 0)
,	bDynamic((Flags & TexCreate_Dynamic) != 0)
,	PendingLevels(0)
,	AppliedBaseLevel(0)
,	FirstKeptLevel((Flags & (TexCreate_LevelsCopiedLater | TexCreate_Dynamic)) ? 0 : (Flags & TexCreate_SmallerLevelsCopiedLater) ? 1 : NumMips)
{
	const FOpenGLFormat& GLFormat = GOpenGLFormats[Format];
	if( !GLFormat.InternalFormat )
	{
		appErrorf(TEXT("The OpenGL renderer has no texture format for %s"),GPixelFormats[Format].Name);
	}

	GL.GenTextures(1,&Texture);
	GOpenGLRHI->BindScratchTexture(Target,Texture);
	AppliedWrapS = AppliedWrapT = AppliedMinFilter = AppliedMagFilter = 0;
	AppliedAnisotropy = 1.0f;
	if( GOpenGLES2 )
	{
		// (no sampler objects and no level count there: the texture is given its filtering as it is bound)
		GL.TexParameteri(Target,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
		GL.TexParameteri(Target,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
		AppliedMinFilter = AppliedMagFilter = GL_NEAREST;
	}
	else
	{
	GL.TexParameteri(Target,GL_TEXTURE_MAX_LEVEL,NumMips - 1);
	// (samplers come from sampler objects; these only keep the texture usable without one)
	GL.TexParameteri(Target,GL_TEXTURE_MIN_FILTER,NumMips > 1 ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST);
	GL.TexParameteri(Target,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
	}
	if( Format == PF_FilteredShadowDepth && !GOpenGLES2 )
	{
		// read through a shadow sampler: 1 where the coordinate's depth is not behind the texture's, filtered
		GL.TexParameteri(Target,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
		GL.TexParameteri(Target,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
	}
	// (WebGL 2 has no swizzle: there the components a format lacks read 0, 0, 1, which the game's shaders do not look at)
	if( !PLATFORM_WEB && !GOpenGLES2 && (GLFormat.Swizzle[0] != GL_RED || GLFormat.Swizzle[1] != GL_GREEN || GLFormat.Swizzle[2] != GL_BLUE || GLFormat.Swizzle[3] != GL_ALPHA) )
	{
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_R,GLFormat.Swizzle[0]);
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_G,GLFormat.Swizzle[1]);
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_B,GLFormat.Swizzle[2]);
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_A,GLFormat.Swizzle[3]);
	}

	// Every level gets its storage now, the largest first, and is filled later: a level that is never filled is
	// black, as with Direct3D, and a driver never sees small levels before the level they belong under.
	const GLenum InternalFormat = bSRGB ? GLFormat.InternalFormatSRGB : GLFormat.InternalFormat;
	// (a format without a sized name, WebGL 2's luminance, has no storage call: its levels are specified one by one)
	if( GL.TexStorage2D && InternalFormat != GL_LUMINANCE )
	{
		GL.TexStorage2D(Target,NumMips,InternalFormat,SizeX,SizeY);
	}
	else
	{
		TArray<BYTE> Zeros;
		for( UINT MipIndex=0; MipIndex<NumMips; MipIndex++ )
		{
			const UINT MipSizeX = Max<UINT>(SizeX >> MipIndex,1);
			const UINT MipSizeY = Max<UINT>(SizeY >> MipIndex,1);
			UINT Stride = 0;
			const UINT MipBytes = GetMipSize(MipIndex,Stride);
			// (a level encoded again when it is uploaded has that encoding's size)
			const UBOOL bTranscoded = GOpenGLTranscode && (Format == PF_DXT1 || Format == PF_DXT3 || Format == PF_DXT5);
			const UINT StoredBytes = bTranscoded ? OpenGLTranscodedLevelSize(InternalFormat,MipSizeX,MipSizeY) : MipBytes;
			if( GLFormat.bCompressed && !Zeros.Num() )
			{
				Zeros.AddZeroed(Max(StoredBytes,MipBytes));
			}
			const UINT NumFaces = Target == GL_TEXTURE_CUBE_MAP ? 6 : 1;
			for( UINT FaceIndex=0; FaceIndex<NumFaces; FaceIndex++ )
			{
				const GLenum FaceTarget = Target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + FaceIndex : Target;
				if( GLFormat.bCompressed )
				{
					GL.CompressedTexImage2D(FaceTarget,MipIndex,InternalFormat,MipSizeX,MipSizeY,0,StoredBytes,&Zeros(0));
				}
				else
				{
					// (OpenGL ES 2.0: the format given with the data is the internal format, sRGB ones too)
					GL.TexImage2D(FaceTarget,MipIndex,InternalFormat,MipSizeX,MipSizeY,0,GOpenGLES2 ? InternalFormat : GLFormat.Format,GLFormat.Type,NULL);
				}
			}
		}
	}
	OpenGLCheckError(TEXT("texture creation"));
}

void FOpenGLTextureBase::ApplyBaseLevel()
{
	GLint Base = 0;
	for( INT MipIndex=(INT)NumMips - 1; MipIndex>=0; MipIndex-- )
	{
		if( PendingLevels & (1u << MipIndex) )
		{
			Base = Min<INT>(MipIndex + 1,(INT)NumMips - 1);
			break;
		}
	}
	if( Base != AppliedBaseLevel )
	{
		GL.TexParameteri(Target,GL_TEXTURE_BASE_LEVEL,Base);
		AppliedBaseLevel = Base;
	}
}

FOpenGLTextureBase::~FOpenGLTextureBase()
{
	for( TMap<DWORD,TArray<BYTE>*>::TIterator It(FilledLevels); It; ++It )
	{
		delete It.Value();
	}
	FilledLevels.Empty();
	for( INT LockIndex=0; LockIndex<Locks.Num(); LockIndex++ )
	{
		delete Locks(LockIndex);
	}
	if( Texture && GOpenGLRHI )
	{
		GOpenGLRHI->OnTextureDeleted(Texture);
		GL.DeleteTextures(1,&Texture);
	}
}

UINT FOpenGLTextureBase::GetMipSize(UINT MipIndex,UINT& OutStride) const
{
	const FPixelFormatInfo& Info = GPixelFormats[Format];
	const UINT MipSizeX = Max<UINT>(SizeX >> MipIndex,1);
	const UINT MipSizeY = Max<UINT>(SizeY >> MipIndex,1);
	const UINT NumBlocksX = (MipSizeX + Info.BlockSizeX - 1) / Info.BlockSizeX;
	const UINT NumBlocksY = (MipSizeY + Info.BlockSizeY - 1) / Info.BlockSizeY;
	OutStride = NumBlocksX * Info.BlockBytes;
	return OutStride * NumBlocksY;
}

void* FOpenGLTextureBase::Lock(GLenum FaceTarget,UINT MipIndex,UBOOL bIsDataBeingWrittenTo,UINT& DestStride)
{
	const FOpenGLFormat& GLFormat = GOpenGLFormats[Format];
	FLock* NewLock = new FLock;
	NewLock->FaceTarget = FaceTarget;
	NewLock->MipIndex = MipIndex;
	NewLock->bWrite = bIsDataBeingWrittenTo;
	const UINT MipBytes = GetMipSize(MipIndex,DestStride);
	NewLock->Data.Add(MipBytes);
	if( bIsDataBeingWrittenTo )
	{
		// What is not written is black; with -glcheck a pattern, so that an unlock can tell memory nobody wrote to.
		appMemset(&NewLock->Data(0),GOpenGLCheckErrors ? 0xCD : 0,MipBytes);
	}
	if( !bIsDataBeingWrittenTo && (GOpenGLES || GOpenGLTranscode) )
	{
		// what the level was filled with (a level that never was is black)
		TArray<BYTE>** Filled = FilledLevels.Find((FaceTarget << 8) | MipIndex);
		if( Filled && (*Filled)->Num() == (INT)MipBytes )
		{
			appMemcpy(&NewLock->Data(0),&(**Filled)(0),MipBytes);
		}
		else
		{
			// (said always, a few times: what is copied from here is black)
			static INT NumSaid = 0;
			if( MipIndex < FirstKeptLevel && NumSaid < 8 )
			{
				NumSaid++;
				debugf(NAME_Warning,TEXT("OpenGL: level %u of a %ux%u %s texture is read, and the texture was not made to keep it: black is given"),MipIndex,SizeX,SizeY,GPixelFormats[Format].Name);
			}
			appMemzero(&NewLock->Data(0),MipBytes);
		}
	}
	else if( !bIsDataBeingWrittenTo )
	{
		// read the level back
		GOpenGLRHI->BindScratchTexture(Target,Texture);
		if( GLFormat.bCompressed )
		{
			GL.GetCompressedTexImage(FaceTarget,MipIndex,&NewLock->Data(0));
		}
		else
		{
			GL.GetTexImage(FaceTarget,MipIndex,GLFormat.Format,GLFormat.Type,&NewLock->Data(0));
		}
		OpenGLCheckError(TEXT("texture read back"));
		if( OPENGL_CHECKING )
		{
			const DWORD* Uploaded = UploadedCrcs.Find((FaceTarget << 8) | MipIndex);
			if( !Uploaded )
			{
				debugf(NAME_Warning,TEXT("glcheck: level %u of a %ux%u %s texture is read back and was never filled"),MipIndex,SizeX,SizeY,GPixelFormats[Format].Name);
			}
			else if( *Uploaded != appMemCrc(&NewLock->Data(0),MipBytes) )
			{
				debugf(NAME_Warning,TEXT("glcheck: level %u of a %ux%u %s texture reads back different from what it was filled with"),MipIndex,SizeX,SizeY,GPixelFormats[Format].Name);
			}
		}
	}
	Locks.AddItem(NewLock);
	return &NewLock->Data(0);
}

void FOpenGLTextureBase::Unlock(GLenum FaceTarget,UINT MipIndex)
{
	for( INT LockIndex=0; LockIndex<Locks.Num(); LockIndex++ )
	{
		FLock* TheLock = Locks(LockIndex);
		if( TheLock->FaceTarget == FaceTarget && TheLock->MipIndex == MipIndex )
		{
			if( TheLock->bWrite )
			{
				if( OPENGL_CHECKING && TheLock->Data.Num() >= 16 )
				{
					INT NumUntouched = 0;
					for( INT ByteIndex=0; ByteIndex<TheLock->Data.Num(); ByteIndex++ )
					{
						NumUntouched += TheLock->Data(ByteIndex) == 0xCD;
					}
					if( NumUntouched > TheLock->Data.Num() / 2 )
					{
						debugf(NAME_Warning,TEXT("glcheck: a %ux%u %s texture's level %u was unlocked with %i of %i bytes never written"),SizeX,SizeY,GPixelFormats[Format].Name,MipIndex,NumUntouched,TheLock->Data.Num());
					}
				}
				const FOpenGLFormat& GLFormat = GOpenGLFormats[Format];
				const UINT MipSizeX = Max<UINT>(SizeX >> MipIndex,1);
				const UINT MipSizeY = Max<UINT>(SizeY >> MipIndex,1);
				GOpenGLRHI->BindScratchTexture(Target,Texture);
				if( (GOpenGLES || GOpenGLTranscode) && MipIndex >= FirstKeptLevel )
				{
					// kept for read locks: the driver gives nothing back
					const DWORD LevelKey = (FaceTarget << 8) | MipIndex;
					TArray<BYTE>** Filled = FilledLevels.Find(LevelKey);
					TArray<BYTE>* Copy = Filled ? *Filled : FilledLevels.Set(LevelKey,new TArray<BYTE>);
					*Copy = TheLock->Data;
				}
				if( GLFormat.bCompressed && GOpenGLTranscode && (Format == PF_DXT1 || Format == PF_DXT3 || Format == PF_DXT5) )
				{
					// what the card reads instead of S3TC
					const GLenum UploadFormat = bSRGB ? GLFormat.InternalFormatSRGB : GLFormat.InternalFormat;
					TArray<BYTE> Encoded;
					if( OpenGLTranscodeLevelLater(this,FaceTarget,MipIndex,(EPixelFormat)Format,UploadFormat,MipSizeX,MipSizeY,TheLock->Data) )
					{
						// (encoded on another thread; the texture is drawn from its smaller levels until it is there)
						ApplyBaseLevel();
					}
					else if( OpenGLTranscodeLevel((EPixelFormat)Format,UploadFormat,MipSizeX,MipSizeY,&TheLock->Data(0),Encoded) )
					{
						GL.CompressedTexSubImage2D(FaceTarget,MipIndex,0,0,MipSizeX,MipSizeY,UploadFormat,Encoded.Num(),&Encoded(0));
					}
				}
				else if( GLFormat.bCompressed )
				{
					GL.CompressedTexSubImage2D(FaceTarget,MipIndex,0,0,MipSizeX,MipSizeY,bSRGB ? GLFormat.InternalFormatSRGB : GLFormat.InternalFormat,TheLock->Data.Num(),&TheLock->Data(0));
				}
				else
				{
					if( GLFormat.bSwapRedBlue )
					{
						// blue, green, red, alpha in memory; the driver takes red first
						BYTE* Pixel = &TheLock->Data(0);
						for( INT PixelIndex=0; PixelIndex<TheLock->Data.Num() / 4; PixelIndex++, Pixel += 4 )
						{
							Exchange(Pixel[0],Pixel[2]);
						}
					}
					// (OpenGL ES 2.0: an sRGB texture's data is named by its sRGB format)
					GL.TexSubImage2D(FaceTarget,MipIndex,0,0,MipSizeX,MipSizeY,(GOpenGLES2 && bSRGB) ? GLFormat.InternalFormatSRGB : GLFormat.Format,GLFormat.Type,&TheLock->Data(0));
				}
				OpenGLCheckError(TEXT("texture upload"));
				if( OPENGL_CHECKING && GLFormat.bCompressed && !GOpenGLES && !GOpenGLTranscode )
				{
					// read the level straight back
					TArray<BYTE> Check;
					Check.Add(TheLock->Data.Num());
					GL.GetCompressedTexImage(FaceTarget,MipIndex,&Check(0));
					static INT NumBad = 0, NumGood = 0;
					if( appMemcmp(&Check(0),&TheLock->Data(0),Check.Num()) != 0 )
					{
						if( NumBad++ < 8 )
						{
							debugf(NAME_Warning,TEXT("glcheck: immediate read back differs: texture %u %ux%u %s level %u, %i bytes (after %i good ones)"),Texture,SizeX,SizeY,GPixelFormats[Format].Name,MipIndex,Check.Num(),NumGood);
						}
					}
					else
					{
						NumGood++;
					}
				}
				if( OPENGL_CHECKING )
				{
					UploadedCrcs.Set((FaceTarget << 8) | MipIndex,appMemCrc(&TheLock->Data(0),TheLock->Data.Num()));
				}
			}
			delete TheLock;
			Locks.Remove(LockIndex);
			return;
		}
	}
}

/*-----------------------------------------------------------------------------
	Texture allocator support.
-----------------------------------------------------------------------------*/

UBOOL FOpenGLDynamicRHI::GetTextureMemoryStats( INT& /*AllocatedMemorySize*/, INT& /*AvailableMemorySize*/ )
{
	return FALSE;
}

/*-----------------------------------------------------------------------------
	2D texture support.
-----------------------------------------------------------------------------*/

FTexture2DRHIRef FOpenGLDynamicRHI::CreateTexture2D(UINT SizeX,UINT SizeY,BYTE Format,UINT NumMips,DWORD Flags,FResourceBulkDataInterface* BulkData)
{
	return new FOpenGLTexture2D(GL_TEXTURE_2D,SizeX,SizeY,Format,NumMips,Flags);
}

void* FOpenGLDynamicRHI::LockTexture2D(FTexture2DRHIParamRef TextureRHI,UINT MipIndex,UBOOL bIsDataBeingWrittenTo,UINT& DestStride,UBOOL bLockWithinMiptail)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Texture2D,Texture);
	return Texture->Lock(GL_TEXTURE_2D,MipIndex,bIsDataBeingWrittenTo,DestStride);
}

void FOpenGLDynamicRHI::UnlockTexture2D(FTexture2DRHIParamRef TextureRHI,UINT MipIndex,UBOOL bLockWithinMiptail)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Texture2D,Texture);
	Texture->Unlock(GL_TEXTURE_2D,MipIndex);
}

INT FOpenGLDynamicRHI::GetMipTailIdx(FTexture2DRHIParamRef Texture)
{
	return -1;
}

void FOpenGLDynamicRHI::CopyTexture2D(FTexture2DRHIParamRef DstTextureRHI, UINT MipIdx, INT BaseSizeX, INT BaseSizeY, INT Format, const TArray<FCopyTextureRegion2D>& Regions)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Texture2D,DstTexture);
	check( DstTexture );

	// scale the base SizeX,SizeY for the current mip level
	INT MipSizeX = Max((INT)GPixelFormats[Format].BlockSizeX,BaseSizeX >> MipIdx);
	INT MipSizeY = Max((INT)GPixelFormats[Format].BlockSizeY,BaseSizeY >> MipIdx);

	// lock the destination texture
	UINT DstStride;
	BYTE* DstData = (BYTE*)RHILockTexture2D( DstTexture, MipIdx, TRUE, DstStride, FALSE );

	for( INT RegionIdx=0; RegionIdx < Regions.Num(); RegionIdx++ )		
	{
		const FCopyTextureRegion2D& Region = Regions(RegionIdx);
		check( Region.SrcTexture );

		// lock source RHI texture
		UINT SrcStride=0;
		BYTE* SrcData = (BYTE*)RHILockTexture2D( 
			Region.SrcTexture,
			// it is possible for the source texture to have > mips than the dest so start at the FirstMipIdx
			Region.FirstMipIdx + MipIdx,
			FALSE,
			SrcStride,
			FALSE
			);	

		// align/truncate the region offset to block size
		INT RegionOffsetX = (Clamp( Region.OffsetX, 0, MipSizeX - GPixelFormats[Format].BlockSizeX ) / GPixelFormats[Format].BlockSizeX) * GPixelFormats[Format].BlockSizeX;
		INT RegionOffsetY = (Clamp( Region.OffsetY, 0, MipSizeY - GPixelFormats[Format].BlockSizeY ) / GPixelFormats[Format].BlockSizeY) * GPixelFormats[Format].BlockSizeY;
		// scale region size to the current mip level. Size is aligned to the block size
		check(Region.SizeX != 0 && Region.SizeY != 0);
		INT RegionSizeX = Clamp( Align( Region.SizeX, GPixelFormats[Format].BlockSizeX), 0, MipSizeX );
		INT RegionSizeY = Clamp( Align( Region.SizeY, GPixelFormats[Format].BlockSizeY), 0, MipSizeY );
		// handle special case for full copy
		if( Region.SizeX == -1 || Region.SizeY == -1 )
		{
			RegionSizeX = MipSizeX;
			RegionSizeY = MipSizeY;
		}

		// size in bytes of an entire row for this mip
		DWORD PitchBytes = (MipSizeX / GPixelFormats[Format].BlockSizeX) * GPixelFormats[Format].BlockBytes;
		// size in bytes of the offset to the starting part of the row to copy for this mip
		DWORD RowOffsetBytes = (RegionOffsetX / GPixelFormats[Format].BlockSizeX) * GPixelFormats[Format].BlockBytes;
		// size in bytes of the amount to copy within each row
		DWORD RowSizeBytes = (RegionSizeX / GPixelFormats[Format].BlockSizeX) * GPixelFormats[Format].BlockBytes;

		// copy each region row in increments of the block size
		for( INT CurOffsetY=RegionOffsetY; CurOffsetY < (RegionOffsetY+RegionSizeY); CurOffsetY += GPixelFormats[Format].BlockSizeY )
		{
			INT CurBlockOffsetY = CurOffsetY / GPixelFormats[Format].BlockSizeY;

			BYTE* SrcOffset = SrcData + (CurBlockOffsetY * PitchBytes) + RowOffsetBytes;
			BYTE* DstOffset = DstData + (CurBlockOffsetY * PitchBytes) + RowOffsetBytes;
			appMemcpy( DstOffset, SrcOffset, RowSizeBytes );
		}

		// done reading from source mip so unlock it
		RHIUnlockTexture2D( Region.SrcTexture, Region.FirstMipIdx + MipIdx, FALSE );
	}

	// unlock the destination texture
	RHIUnlockTexture2D( DstTexture, MipIdx, FALSE );
}

void FOpenGLDynamicRHI::CopyMipToMipAsync(FTexture2DRHIParamRef SrcTextureRHI, INT SrcMipIndex, FTexture2DRHIParamRef DestTextureRHI, INT DestMipIndex, INT Size, FThreadSafeCounter& Counter)
{
	DYNAMIC_CAST_OPENGLRESOURCE(Texture2D,SrcTexture);
	DYNAMIC_CAST_OPENGLRESOURCE(Texture2D,DestTexture);

	// Lock old and new texture.
	UINT SrcStride;
	UINT DestStride;

	void* Src = RHILockTexture2D( SrcTexture, SrcMipIndex, FALSE, SrcStride, FALSE );
	void* Dst = RHILockTexture2D( DestTexture, DestMipIndex, TRUE, DestStride, FALSE );
	check(SrcStride == DestStride);
	appMemcpy( Dst, Src, Size );
	RHIUnlockTexture2D( SrcTexture, SrcMipIndex, FALSE );
	RHIUnlockTexture2D( DestTexture, DestMipIndex, FALSE );
}

void FOpenGLDynamicRHI::FinalizeAsyncMipCopy(FTexture2DRHIParamRef SrcTextureRHI, INT SrcMipIndex, FTexture2DRHIParamRef DestTextureRHI, INT DestMipIndex)
{
}

/*-----------------------------------------------------------------------------
Shared texture support.
-----------------------------------------------------------------------------*/

FSharedMemoryResourceRHIRef FOpenGLDynamicRHI::CreateSharedMemory(SIZE_T Size)
{
	// create the shared memory resource
	FSharedMemoryResourceRHIRef SharedMemory(NULL);
	return SharedMemory;
}

FSharedTexture2DRHIRef FOpenGLDynamicRHI::CreateSharedTexture2D(UINT SizeX,UINT SizeY,BYTE Format,UINT NumMips,FSharedMemoryResourceRHIParamRef SharedMemoryRHI,DWORD Flags)
{
	return new FOpenGLSharedTexture2D(GL_TEXTURE_2D,SizeX,SizeY,Format,NumMips,Flags);
}

/*-----------------------------------------------------------------------------
	Cubemap texture support.
-----------------------------------------------------------------------------*/

FTextureCubeRHIRef FOpenGLDynamicRHI::CreateTextureCube( UINT Size, BYTE Format, UINT NumMips, DWORD Flags,FResourceBulkDataInterface* BulkData )
{
	return new FOpenGLTextureCube(GL_TEXTURE_CUBE_MAP,Size,Size,Format,NumMips,Flags);
}

void* FOpenGLDynamicRHI::LockTextureCubeFace(FTextureCubeRHIParamRef TextureCubeRHI,UINT FaceIndex,UINT MipIndex,UBOOL bIsDataBeingWrittenTo,UINT& DestStride,UBOOL bLockWithinMiptail)
{
	DYNAMIC_CAST_OPENGLRESOURCE(TextureCube,TextureCube);
	// (faces are numbered alike, and both libraries take a face's rows from the top)
	return TextureCube->Lock(GL_TEXTURE_CUBE_MAP_POSITIVE_X + FaceIndex,MipIndex,bIsDataBeingWrittenTo,DestStride);
}

void FOpenGLDynamicRHI::UnlockTextureCubeFace(FTextureCubeRHIParamRef TextureCubeRHI,UINT FaceIndex,UINT MipIndex,UBOOL bLockWithinMiptail)
{
	DYNAMIC_CAST_OPENGLRESOURCE(TextureCube,TextureCube);
	TextureCube->Unlock(GL_TEXTURE_CUBE_MAP_POSITIVE_X + FaceIndex,MipIndex);
}
