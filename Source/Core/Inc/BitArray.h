/*=============================================================================
	BitArray.h: Bit array definition.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __BITARRAY_H__
#define __BITARRAY_H__

/**
 * Serializer (predefined for no friend injection in gcc 411)
 */
FArchive& operator<<(FArchive& Ar, class FBitArray& BitArray);

/**
 * A dynamically sized bit array.
 * An array of Booleans.  They stored in one bit/Boolean.  There are iterators that efficiently iterate over only set bits.
 */
class FBitArray
{
private:
	enum { NumBitsPerDWORD = 32 };
	enum { NumBitsPerDWORDLogTwo = 5 };
public:

	/** Used to read/write a bit in the array as a UBOOL. */
	class FBitReference
	{
	public:

		FBitReference(DWORD& InData,DWORD InMask):
			Data(InData),
			Mask(InMask)
		{}

		operator UBOOL() const;
		void operator=(const UBOOL NewValue);

	private:
		DWORD& Data;
		DWORD Mask;
	};

	/** Used to read a bit in the array as a UBOOL. */
	class FConstBitReference
	{
	public:

		FConstBitReference(const DWORD& InData,DWORD InMask):
			Data(InData),
			Mask(InMask)
		{}

		operator UBOOL() const;

	private:
		const DWORD& Data;
		DWORD Mask;
	};

	/** The base type of the bit array iterators. Can be used to access the element with the same index in another array. */
	class FBaseIterator
	{
		friend class FBitArray;
	protected:

		/** Initialization constructor. */
		FBaseIterator(INT BitIndex):
			CurrentBitMask(1 << (BitIndex & (NumBitsPerDWORD - 1))),
			DWORDIndex(BitIndex >> NumBitsPerDWORDLogTwo)
		{}

		DWORD CurrentBitMask;
		INT DWORDIndex;
	};

	/**
	 * Minimal initialization constructor.
	 * @param Value - The value to initial the bits to.
	 * @param InNumBits - The initial number of bits in the array.
	 */
	FBitArray( const UBOOL Value = FALSE, const INT InNumBits = 0 );

	/**
	 * Copy constructor.
	 */
	FBitArray(const FBitArray& Copy);

	/**
	 * Assignment operator.
	 */
	FBitArray& operator=(const FBitArray& Copy);

	/**
	 * Destructor.
	 */
	~FBitArray();

	/**
	 * Serializer
	 */
	friend FArchive& operator<<(FArchive& Ar, FBitArray& BitArray);

	/**
	 * Adds a bit to the array with the given value.
	 * @return The index of the added bit.
	 */
	INT AddItem(const UBOOL Value);

	/**
	 * Removes all bits from the array, potentially leaving space allocated for an expected number of bits about to be added.
	 * @param ExpectedNumBits - The expected number of bits about to be added.
	 */
	void Empty(INT ExpectedNumBits = 0);

	/**
	 * Resets the array's contents.
	 * @param Value - The value to initial the bits to.
	 * @param NumBits - The number of bits in the array.
	 */
	void Init(UBOOL Value,INT InNumBits);

	/**
	 * Removes bits from the array.
	 * @param BaseIndex - The index of the first bit to remove.
	 * @param NumBitsToRemove - The number of consecutive bits to remove.
	 */
	void Remove(INT BaseIndex,INT NumBitsToRemove = 1);

	/** 
	 * Helper function to return the amount of memory allocated by this container 
	 * @return number of bytes allocated by this container
	 */
	DWORD GetAllocatedSize( void ) const
	{
		return (MaxBits / NumBitsPerDWORD) * sizeof(DWORD);
	}

	/** Tracks the container's memory use through an archive. */
	void CountBytes(FArchive& Ar)
	{
		Ar.CountBytes(
			(NumBits / NumBitsPerDWORD) * sizeof(DWORD),
			(MaxBits / NumBitsPerDWORD) * sizeof(DWORD)
			);
	}

	// Accessors.
	FORCEINLINE INT Num() const { return NumBits; }
	FORCEINLINE FBitReference operator()(INT Index)
	{
		checkSlow(Index >= 0);
		checkSlow(Index < NumBits);
		return FBitArray::FBitReference(
			GetData()[Index / NumBitsPerDWORD],
			1 << (Index & (NumBitsPerDWORD - 1))
			);
	}
	FORCEINLINE const FConstBitReference operator()(INT Index) const
	{
		checkSlow(Index >= 0);
		checkSlow(Index < NumBits);
		return FBitArray::FConstBitReference(
			GetData()[Index / NumBitsPerDWORD],
			1 << (Index & (NumBitsPerDWORD - 1))
			);
	}
	FORCEINLINE FBitReference AccessCorrespondingBit(const FBaseIterator& Iterator)
	{
		checkSlow(Iterator.CurrentBitMask);
		checkSlow(Iterator.DWORDIndex >= 0);
		checkSlow(((UINT)Iterator.DWORDIndex + 1) * NumBitsPerDWORD - 1 - appCountLeadingZeros(Iterator.CurrentBitMask) < (UINT)NumBits);
		return FBitArray::FBitReference(
			GetData()[Iterator.DWORDIndex],
			Iterator.CurrentBitMask
			);
	}
	FORCEINLINE const FConstBitReference AccessCorrespondingBit(const FBaseIterator& Iterator) const
	{
		checkSlow(Iterator.CurrentBitMask);
		checkSlow(Iterator.DWORDIndex >= 0);
		checkSlow(((UINT)Iterator.DWORDIndex + 1) * NumBitsPerDWORD - 1 - appCountLeadingZeros(Iterator.CurrentBitMask) < (UINT)NumBits);
		return FBitArray::FConstBitReference(
			GetData()[Iterator.DWORDIndex],
			Iterator.CurrentBitMask
			);
	}

	/** BitArray iterator. */
	class FIterator : public FBaseIterator
	{
	public:
		FIterator(FBitArray& InArray,INT StartIndex = 0)
		:	FBaseIterator(StartIndex)
		,	Array(InArray)
		,	Index(StartIndex)
		{
		}
		FORCEINLINE FIterator& operator++()
		{
			++Index;
			CurrentBitMask <<= 1;
			if(!CurrentBitMask)
			{
				// Advance to the next DWORD.
				CurrentBitMask = 1;
				++DWORDIndex;
			}
			return *this;
		}
		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT FIterator::*PrivateBooleanType;
		FORCEINLINE operator PrivateBooleanType() const { return Index < Array.Num() ? &FIterator::Index : NULL; }
		FORCEINLINE bool operator !() const { return !operator PrivateBooleanType(); }

		FORCEINLINE FBitReference GetValue() const { return FBitReference(Array.GetData()[DWORDIndex],CurrentBitMask); }
		FORCEINLINE INT GetIndex() const { return Index; }
	private:
		FBitArray& Array;
		INT Index;
	};

	/** Const BitArray iterator. */
	class FConstIterator : public FBaseIterator
	{
	public:
		FConstIterator(const FBitArray& InArray,INT StartIndex = 0)
		:	FBaseIterator(StartIndex)
		,	Array(InArray)
		,	Index(StartIndex)
		{
		}
		FORCEINLINE FConstIterator& operator++()
		{
			++Index;
			CurrentBitMask <<= 1;
			if(!CurrentBitMask)
			{
				// Advance to the next DWORD.
				CurrentBitMask = 1;
				++DWORDIndex;
			}
			return *this;
		}
		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT FConstIterator::*PrivateBooleanType;
		FORCEINLINE operator PrivateBooleanType() const { return Index < Array.Num() ? &FConstIterator::Index : NULL; }
		FORCEINLINE bool operator !() const { return !operator PrivateBooleanType(); }

		FORCEINLINE FConstBitReference GetValue() const { return FConstBitReference(Array.GetData()[DWORDIndex],CurrentBitMask); }
		FORCEINLINE INT GetIndex() const { return Index; }
	private:
		const FBitArray& Array;
		INT Index;
	};

	/** An iterator which only iterates over set bits. */
	class FConstSetBitIterator : public FBaseIterator
	{
	public:

		/** Constructor. */
		FConstSetBitIterator(const FBitArray& InArray,INT StartIndex = 0)
		:	FBaseIterator(StartIndex)
		,	Array(InArray)
		,	UnvisitedBitMask((~0) << (StartIndex & (NumBitsPerDWORD - 1)))
		,	CurrentBitIndex(StartIndex)
		,	BaseBitIndex(StartIndex & ~(NumBitsPerDWORD - 1))
		{
			FindFirstSetBit();
		}

		/** Advancement operator. */
		FORCEINLINE FConstSetBitIterator& operator++()
		{
			// Mark the current bit as visited.
			UnvisitedBitMask &= ~CurrentBitMask;

			// Find the first set bit that hasn't been visited yet.
			FindFirstSetBit();

			return *this;
		}

		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT FConstSetBitIterator::*PrivateBooleanType;
		FORCEINLINE operator PrivateBooleanType() const { return CurrentBitIndex < Array.Num() ? &FConstSetBitIterator::CurrentBitIndex : NULL; }
		FORCEINLINE bool operator !() const { return !operator PrivateBooleanType(); }

		/** Index accessor. */
		FORCEINLINE INT GetIndex() const
		{
			return CurrentBitIndex;
		}

	private:

		const FBitArray& Array;

		DWORD UnvisitedBitMask;
		INT CurrentBitIndex;
		INT BaseBitIndex;

		/** Find the first set bit starting with the current bit, inclusive. */
		void FindFirstSetBit()
		{
			const DWORD* ArrayData = Array.GetData();

			// Advance to the next non-zero DWORD.
			DWORD RemainingBitMask = ArrayData[DWORDIndex] & UnvisitedBitMask;
			while(!RemainingBitMask)
			{
				DWORDIndex++;
				BaseBitIndex += NumBitsPerDWORD;
				const INT LastDWORDIndex = (Array.Num() - 1) / NumBitsPerDWORD;
				if(DWORDIndex <= LastDWORDIndex)
				{
					RemainingBitMask = ArrayData[DWORDIndex];
					UnvisitedBitMask = ~0;
				}
				else
				{
					// We've advanced past the end of the array.
					CurrentBitIndex = Array.Num();
					return;
				}
			};

			// We can assume that RemainingBitMask!=0 here.
			checkSlow(RemainingBitMask);

			// This operation has the effect of unsetting the lowest set bit of BitMask
			const DWORD NewRemainingBitMask = RemainingBitMask & (RemainingBitMask - 1);

			// This operation XORs the above mask with the original mask, which has the effect
			// of returning only the bits which differ; specifically, the lowest bit
			CurrentBitMask = NewRemainingBitMask ^ RemainingBitMask;

			// If the Nth bit was the lowest set bit of BitMask, then this gives us N
			CurrentBitIndex = BaseBitIndex + NumBitsPerDWORD - 1 - appCountLeadingZeros(CurrentBitMask);
		}
	};

	/** An iterator which only iterates over the bits which are set in both of two bit-arrays. */
	class FConstDualSetBitIterator : public FBaseIterator
	{
	public:

		/** Constructor. */
		FConstDualSetBitIterator(const FBitArray& InArrayA,const FBitArray& InArrayB,INT StartIndex = 0)
		:	FBaseIterator(StartIndex)
		,	ArrayA(InArrayA)
		,	ArrayB(InArrayB)
		,	UnvisitedBitMask((~0) << (StartIndex & (NumBitsPerDWORD - 1)))
		,	CurrentBitIndex(StartIndex)
		,	BaseBitIndex(StartIndex & ~(NumBitsPerDWORD - 1))
		{
			check(ArrayA.Num() == ArrayB.Num());

			FindFirstSetBit();
		}

		/** Advancement operator. */
		FORCEINLINE FConstDualSetBitIterator& operator++()
		{
			checkSlow(ArrayA.Num() == ArrayB.Num());

			// Mark the current bit as visited.
			UnvisitedBitMask &= ~CurrentBitMask;

			// Find the first set bit that hasn't been visited yet.
			FindFirstSetBit();

			return *this;

		}

		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT FConstDualSetBitIterator::*PrivateBooleanType;
		FORCEINLINE operator PrivateBooleanType() const { return CurrentBitIndex < ArrayA.Num() ? &FConstDualSetBitIterator::CurrentBitIndex : NULL; }
		FORCEINLINE bool operator !() const { return !operator PrivateBooleanType(); }

		/** Index accessor. */
		FORCEINLINE INT GetIndex() const
		{
			return CurrentBitIndex;
		}

	private:

		const FBitArray& ArrayA;
		const FBitArray& ArrayB;

		DWORD UnvisitedBitMask;
		INT CurrentBitIndex;
		INT BaseBitIndex;

		/** Find the first bit that is set in both arrays, starting with the current bit, inclusive. */
		void FindFirstSetBit()
		{
			const DWORD* ArrayDataA = ArrayA.GetData();
			const DWORD* ArrayDataB = ArrayB.GetData();

			// Advance to the next non-zero DWORD.
			DWORD RemainingBitMask = ArrayDataA[DWORDIndex] & ArrayDataB[DWORDIndex] & UnvisitedBitMask;
			while(!RemainingBitMask)
			{
				DWORDIndex++;
				BaseBitIndex += NumBitsPerDWORD;
				const INT LastDWORDIndex = (ArrayA.Num() - 1) / NumBitsPerDWORD;
				if(DWORDIndex <= LastDWORDIndex)
				{
					RemainingBitMask = ArrayDataA[DWORDIndex] & ArrayDataB[DWORDIndex];
					UnvisitedBitMask = ~0;
				}
				else
				{
					// We've advanced past the end of the array.
					CurrentBitIndex = ArrayA.Num();
					return;
				}
			};

			// We can assume that RemainingBitMask!=0 here.
			checkSlow(RemainingBitMask);

			// This operation has the effect of unsetting the lowest set bit of BitMask
			const DWORD NewRemainingBitMask = RemainingBitMask & (RemainingBitMask - 1);

			// This operation XORs the above mask with the original mask, which has the effect
			// of returning only the bits which differ; specifically, the lowest bit
			CurrentBitMask = NewRemainingBitMask ^ RemainingBitMask;

			// If the Nth bit was the lowest set bit of BitMask, then this gives us N
			CurrentBitIndex = BaseBitIndex + NumBitsPerDWORD - 1 - appCountLeadingZeros(CurrentBitMask);
		}
	};

private:
	void* ExternalData;
	INT NumBits;
	INT MaxBits;

	enum { NumReservedDWORDs = 4 };
	DWORD ReservedData[NumReservedDWORDs];

	FORCEINLINE const DWORD* GetData() const
	{
		return IfAThenAElseB<const DWORD>((const DWORD*)ExternalData,ReservedData);
	}

	FORCEINLINE DWORD* GetData()
	{
		return IfAThenAElseB<DWORD>((DWORD*)ExternalData,ReservedData);
	}

	void Realloc();
};

/** A specialization of the exchange macro that avoids reallocating when exchanging two bit arrays. */
template<> inline void Exchange(FBitArray& A,FBitArray& B)
{
	appMemswap(&A,&B,sizeof(FBitArray));
}

#endif
