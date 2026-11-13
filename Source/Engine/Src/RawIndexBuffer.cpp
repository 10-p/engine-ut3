/*=============================================================================
	RawIndexBuffer.cpp: Raw index buffer implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"

#if !CONSOLE && !PLATFORM_UNIX
#include "NvTriStrip.h"

/**
* Converts a triangle list into a triangle strip.
*/
INT StripifyIndexBuffer(TArray<WORD>& Indices)
{
	PrimitiveGroup*	PrimitiveGroups = NULL;
	WORD			NumPrimitiveGroups = 0;

	SetListsOnly(false);
	GenerateStrips(&Indices(0),Indices.Num(),&PrimitiveGroups,&NumPrimitiveGroups);

	Indices.Empty();
	Indices.Add(PrimitiveGroups->numIndices);
	appMemcpy(&Indices(0),PrimitiveGroups->indices,Indices.Num() * sizeof(WORD));

	delete [] PrimitiveGroups;

	return Indices.Num() - 2;
}

/**
* Orders a triangle list for better vertex cache coherency.
*/
void CacheOptimizeIndexBuffer(TArray<WORD>& Indices)
{
	PrimitiveGroup*	PrimitiveGroups = NULL;
	WORD			NumPrimitiveGroups = 0;

	SetListsOnly(true);
	GenerateStrips(&Indices(0),Indices.Num(),&PrimitiveGroups,&NumPrimitiveGroups);

	Indices.Empty();
	Indices.Add(PrimitiveGroups->numIndices);
	appMemcpy(&Indices(0),PrimitiveGroups->indices,Indices.Num() * sizeof(WORD));

	delete [] PrimitiveGroups;
}
#endif //#if !CONSOLE && !PLATFORM_UNIX

/*-----------------------------------------------------------------------------
FRawIndexBuffer
-----------------------------------------------------------------------------*/

/**
* Converts a triangle list into a triangle strip.
*/
INT FRawIndexBuffer::Stripify()
{
#if !CONSOLE && !PLATFORM_UNIX
	return StripifyIndexBuffer(Indices);
#else
	return 0;
#endif
}

/**
* Orders a triangle list for better vertex cache coherency.
*/
void FRawIndexBuffer::CacheOptimize()
{
#if !CONSOLE && !PLATFORM_UNIX
	CacheOptimizeIndexBuffer(Indices);
#endif
}

void FRawIndexBuffer::InitRHI()
{
	DWORD Size = Indices.Num() * sizeof(WORD);
	if( Size > 0 )
	{
		// Create the index buffer.
		IndexBufferRHI = RHICreateIndexBuffer(sizeof(WORD),Size,NULL,FALSE);

		// Initialize the buffer.
		void* Buffer = RHILockIndexBuffer(IndexBufferRHI,0,Size);
		appMemcpy(Buffer,&Indices(0),Size);
		RHIUnlockIndexBuffer(IndexBufferRHI);		
	}
}

FArchive& operator<<(FArchive& Ar,FRawIndexBuffer& I)
{
	I.Indices.BulkSerialize( Ar );
	return Ar;
}

/*-----------------------------------------------------------------------------
FRawIndexBuffer32
-----------------------------------------------------------------------------*/

void FRawIndexBuffer32::InitRHI()
{
	DWORD Size = Indices.Num() * sizeof(DWORD);
	if( Size > 0 )
	{
		// Create the index buffer.
		IndexBufferRHI = RHICreateIndexBuffer(sizeof(DWORD),Size,NULL,FALSE);

		// Initialize the buffer.
		void* Buffer = RHILockIndexBuffer(IndexBufferRHI,0,Size);
		appMemcpy(Buffer,&Indices(0),Size);
		RHIUnlockIndexBuffer(IndexBufferRHI);
	}
}

FArchive& operator<<(FArchive& Ar,FRawIndexBuffer32& I)
{
	I.Indices.BulkSerialize( Ar );
	return Ar;
}

/*-----------------------------------------------------------------------------
FRawStaticIndexBuffer
-----------------------------------------------------------------------------*/

/**
* Create the index buffer RHI resource and initialize its data
*/
void FRawStaticIndexBuffer::InitRHI()
{
	if(Indices.Num())
	{
		// Create the index buffer.
		IndexBufferRHI = RHICreateIndexBuffer(sizeof(WORD),Indices.Num() * sizeof(WORD),&Indices,FALSE);
	}    
}

/**
* Serializer for this class
* @param Ar - archive to serialize to
* @param I - data to serialize
*/
FArchive& operator<<(FArchive& Ar,FRawStaticIndexBuffer& I)
{
	I.Indices.BulkSerialize( Ar );
	return Ar;
}

/**
* Converts a triangle list into a triangle strip.
*/
INT FRawStaticIndexBuffer::Stripify()
{
#if !CONSOLE && !PLATFORM_UNIX
	return StripifyIndexBuffer(Indices);
#else
	return 0;
#endif
}

/**
* Orders a triangle list for better vertex cache coherency.
*/
void FRawStaticIndexBuffer::CacheOptimize()
{
#if !CONSOLE && !PLATFORM_UNIX
	CacheOptimizeIndexBuffer(Indices);
#endif
}


/*-----------------------------------------------------------------------------
	FRawGPUIndexBuffer
-----------------------------------------------------------------------------*/

/**
 *	Renderthread API.
 *	Create the index buffer RHI resource and initialize its data.
 */
void FRawGPUIndexBuffer::InitRHI()
{
	if ( !bIsDynamic )
	{
		IndexBufferRHI = RHICreateIndexBuffer(sizeof(WORD), NumIndices * sizeof(WORD), NULL, bIsDynamic );
		bIsEmpty = TRUE;
	}
}

/**
 *	Renderthread API.
 *	Releases a dynamic index buffer RHI resource.
 *	Called when the resource is released, or when reseting all RHI resources.
 */
void FRawGPUIndexBuffer::ReleaseRHI()
{
	if ( !bIsDynamic )
	{
		IndexBufferRHI.SafeRelease();
	}
}

/**
 *	Renderthread API.
 *	Create an empty dynamic index buffer RHI resource.
 */
void FRawGPUIndexBuffer::InitDynamicRHI()
{
	if ( bIsDynamic )
	{
		IndexBufferRHI = RHICreateIndexBuffer(sizeof(WORD), NumIndices * sizeof(WORD), NULL, bIsDynamic );
		bIsEmpty = TRUE;
	}
}

/**
 *	Renderthread API.
 *	Releases a dynamic index buffer RHI resource.
 *	Called when the resource is released, or when reseting all RHI resources.
 */
void FRawGPUIndexBuffer::ReleaseDynamicRHI()
{
	if ( bIsDynamic )
	{
		IndexBufferRHI.SafeRelease();
	}
}

/**
 *	Renderthread API.
 *	Locks the index buffer and returns a pointer to the first index in the locked region.
 *
 *	@param FirstIndex		- First index in the locked region. Defaults to the first index in the buffer.
 *	@param NumIndices		- Number of indices to lock. Defaults to the remainder of the buffer.
 */
WORD* FRawGPUIndexBuffer::Lock( UINT FirstIndex, UINT InNumIndices )
{
	if ( InNumIndices == 0 )
	{
		InNumIndices = NumIndices - FirstIndex;
	}
	return (WORD*) RHILockIndexBuffer( IndexBufferRHI, FirstIndex * sizeof(WORD), InNumIndices * sizeof(WORD) );
}

/**
 *	Renderthread API.
 *	Unlocks the index buffer.
 */
void FRawGPUIndexBuffer::Unlock( )
{
	RHIUnlockIndexBuffer( IndexBufferRHI );
	bIsEmpty = FALSE;
}
