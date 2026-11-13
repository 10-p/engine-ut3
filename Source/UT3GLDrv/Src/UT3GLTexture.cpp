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
{
	const FOpenGLFormat& GLFormat = GOpenGLFormats[Format];
	if( !GLFormat.InternalFormat )
	{
		appErrorf(TEXT("The OpenGL renderer has no texture format for %s"),GPixelFormats[Format].Name);
	}

	GL.GenTextures(1,&Texture);
	GOpenGLRHI->BindScratchTexture(Target,Texture);
	GL.TexParameteri(Target,GL_TEXTURE_MAX_LEVEL,NumMips - 1);
	// (samplers come from sampler objects; these only keep the texture usable without one)
	GL.TexParameteri(Target,GL_TEXTURE_MIN_FILTER,NumMips > 1 ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST);
	GL.TexParameteri(Target,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
	if( GLFormat.Swizzle[0] != GL_RED || GLFormat.Swizzle[1] != GL_GREEN || GLFormat.Swizzle[2] != GL_BLUE || GLFormat.Swizzle[3] != GL_ALPHA )
	{
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_R,GLFormat.Swizzle[0]);
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_G,GLFormat.Swizzle[1]);
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_B,GLFormat.Swizzle[2]);
		GL.TexParameteri(Target,GL_TEXTURE_SWIZZLE_A,GLFormat.Swizzle[3]);
	}

	// Formats that are not compressed get their storage now (a render target is never filled from memory);
	// a compressed level gets its storage with its data.
	if( !GLFormat.bCompressed )
	{
		const GLenum InternalFormat = bSRGB ? GLFormat.InternalFormatSRGB : GLFormat.InternalFormat;
		for( UINT MipIndex=0; MipIndex<NumMips; MipIndex++ )
		{
			const UINT MipSizeX = Max<UINT>(SizeX >> MipIndex,1);
			const UINT MipSizeY = Max<UINT>(SizeY >> MipIndex,1);
			if( Target == GL_TEXTURE_CUBE_MAP )
			{
				for( UINT FaceIndex=0; FaceIndex<6; FaceIndex++ )
				{
					GL.TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + FaceIndex,MipIndex,InternalFormat,MipSizeX,MipSizeY,0,GLFormat.Format,GLFormat.Type,NULL);
				}
			}
			else
			{
				GL.TexImage2D(Target,MipIndex,InternalFormat,MipSizeX,MipSizeY,0,GLFormat.Format,GLFormat.Type,NULL);
			}
		}
	}
	OpenGLCheckError(TEXT("texture creation"));
}

FOpenGLTextureBase::~FOpenGLTextureBase()
{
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
	if( !bIsDataBeingWrittenTo )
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
				const FOpenGLFormat& GLFormat = GOpenGLFormats[Format];
				const UINT MipSizeX = Max<UINT>(SizeX >> MipIndex,1);
				const UINT MipSizeY = Max<UINT>(SizeY >> MipIndex,1);
				GOpenGLRHI->BindScratchTexture(Target,Texture);
				if( GLFormat.bCompressed )
				{
					GL.CompressedTexImage2D(FaceTarget,MipIndex,bSRGB ? GLFormat.InternalFormatSRGB : GLFormat.InternalFormat,MipSizeX,MipSizeY,0,TheLock->Data.Num(),&TheLock->Data(0));
				}
				else
				{
					GL.TexSubImage2D(FaceTarget,MipIndex,0,0,MipSizeX,MipSizeY,GLFormat.Format,GLFormat.Type,&TheLock->Data(0));
				}
				OpenGLCheckError(TEXT("texture upload"));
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
