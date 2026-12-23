/*=============================================================================
	BitArray.cpp: Bit array implementation
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "CorePrivate.h"

FBitArray::FBitReference::operator UBOOL() const
{
	 return (Data & Mask) != 0;
}

void FBitArray::FBitReference::operator=(const UBOOL NewValue)
{
	if(NewValue)
	{
		Data |= Mask;
	}
	else
	{
		Data &= ~Mask;
	}
}

FBitArray::FConstBitReference::operator UBOOL() const
{
	 return (Data & Mask) != 0;
}

FBitArray::FBitArray( const UBOOL Value, const INT InNumBits ):
	ExternalData(NULL)
{
	// Initialize the reserved data to zero.
	appMemzero(ReservedData,sizeof(ReservedData));

	Init(Value,InNumBits);
}

FBitArray::FBitArray(const FBitArray& Copy):
	ExternalData(NULL)
{
	*this = Copy;
}

FBitArray::~FBitArray()
{
	Empty();
}

FBitArray& FBitArray::operator =(const FBitArray& Copy)
{
	// check for self assignment since we don't use swamp() mechanic
	if( this == &Copy )
	{
		return *this;
	}

	Empty(Copy.Num());
	NumBits = MaxBits = Copy.NumBits;
	if(NumBits)
	{
		const INT NumDWORDs = (MaxBits + NumBitsPerDWORD - 1) / NumBitsPerDWORD;
		Realloc();
		appMemcpy(GetData(),Copy.GetData(),NumDWORDs * sizeof(DWORD));
	}
	return *this;
}

/**
 * Serializer
 */
FArchive& operator<<(FArchive& Ar, FBitArray& BitArray)
{
	// serialize number of bits
	Ar << BitArray.NumBits;

	if (Ar.IsLoading())
	{
		if (!Ar.CheckCount(BitArray.NumBits < 0 ? INDEX_NONE : BitArray.NumBits / 8))
		{
			BitArray.NumBits = 0;
		}
		// delete any old data
		BitArray.Empty(BitArray.NumBits);
	}

	if (Ar.IsLoading())
	{
		// no need for slop when reading
		BitArray.MaxBits = BitArray.NumBits;

		// allocate room for new bits
		BitArray.Realloc();
	}

	// calc the number of dwords for all the bits
	const INT NumDWORDs = (BitArray.NumBits + FBitArray::NumBitsPerDWORD - 1) / FBitArray::NumBitsPerDWORD;

	// serialize the data as one big chunk
	Ar.Serialize(BitArray.GetData(), NumDWORDs * sizeof(DWORD));

	return Ar;
}

INT FBitArray::AddItem(const UBOOL Value)
{
	const INT Index = NumBits;
	const UBOOL bReallocate = (NumBits + 1) > MaxBits;

	NumBits++;

	if(bReallocate)
	{
		// Allocate memory for the new bits.
		const UINT MaxDWORDs = (NumBits + 3 * NumBits / 8 + 31 + NumBitsPerDWORD - 1) / NumBitsPerDWORD;
		MaxBits = MaxDWORDs * NumBitsPerDWORD;
		Realloc();
	}

	(*this)(Index) = Value;

	return Index;
}

void FBitArray::Empty(INT ExpectedNumBits)
{
	NumBits = 0;

	// If the expected number of bits doesn't match the allocated number of bits, reallocate.
	if(MaxBits != ExpectedNumBits)
	{
		if(ExternalData)
		{
			appFree(ExternalData);
		}
		ExternalData = NULL;
		MaxBits = ExpectedNumBits;
		Realloc();
	}
}

void FBitArray::Init(UBOOL Value,INT InNumBits)
{
	NumBits = 0;
	MaxBits = InNumBits;
	Realloc();
	if(InNumBits)
	{
		NumBits = InNumBits;
		appMemset(GetData(),Value ? 0xff : 0,(NumBits + NumBitsPerDWORD - 1) / NumBitsPerDWORD * sizeof(DWORD));
	}
}

void FBitArray::Remove(INT BaseIndex,INT NumBitsToRemove)
{
	check(BaseIndex >= 0 && BaseIndex + NumBitsToRemove <= NumBits);

	// Until otherwise necessary, this is an obviously correct implementation rather than an efficient implementation.
	FBitArray::FIterator WriteIt(*this);
	for(FBitArray::FConstIterator ReadIt(*this);ReadIt;++ReadIt)
	{
		// If this bit isn't being removed, write it back to the array at its potentially new index.
		if(ReadIt.GetIndex() < BaseIndex || ReadIt.GetIndex() >= BaseIndex + NumBitsToRemove)
		{
			if(WriteIt.GetIndex() != ReadIt.GetIndex())
			{
				WriteIt.GetValue() = (UBOOL)ReadIt.GetValue();
			}
			++WriteIt;
		}
	}
	NumBits -= NumBitsToRemove;
}

void FBitArray::Realloc()
{
	if(MaxBits)
	{
		const INT NumDWORDs = (NumBits + NumBitsPerDWORD - 1) / NumBitsPerDWORD;
		const INT MaxDWORDs = (MaxBits + NumBitsPerDWORD - 1) / NumBitsPerDWORD;

		if(MaxDWORDs <= NumReservedDWORDs)
		{
			// If the old allocation wasn't in the reserved data area, move it into the reserved data area.
			if(ExternalData)
			{
				appMemcpy(ReservedData,ExternalData,NumDWORDs * sizeof(DWORD));
				appFree(ExternalData);
			}

			// Clear our external data reference.
			ExternalData = NULL;
		}
		else
		{
			if(!ExternalData)
			{
				// The new allocation will be on the heap.
				ExternalData = appMalloc(MaxDWORDs * sizeof(DWORD));

				// Move the data out of the reserved data area into the new allocation.
				appMemcpy(ExternalData,ReservedData,NumDWORDs * sizeof(DWORD));
			}
			else
			{
				// Reallocate the data for the new size.
				ExternalData = appRealloc(ExternalData,MaxDWORDs * sizeof(DWORD));
			}

			// Reset the newly allocated slack DWORDs.
			appMemzero((DWORD*)ExternalData + NumDWORDs,(MaxDWORDs - NumDWORDs) * sizeof(DWORD));
		}
	}
}

