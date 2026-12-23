/*=============================================================================
	SparseArray.h: Sparse array definition.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __SPARSEARRAY_H__
#define __SPARSEARRAY_H__

#include "Array.h"
#include "BitArray.h"

// Forward declarations.
template<typename ElementType,DWORD Alignment = DEFAULT_ALIGNMENT>
class TSparseArray;

/**
 * The result of a sparse array allocation.
 */
template<typename ElementType>
struct TSparseArrayAllocationInfo
{
	TSparseArray<ElementType>* Array;
	INT Index;
};

/**
 * A dynamically sized array where element indices aren't necessarily contiguous.  Memory is allocated for all 
 * elements in the array's index range, so it doesn't save memory; but it does allow O(1) element removal that 
 * doesn't invalidate the indices of subsequent elements.  It uses FArray to store the elements (untyped to allow 
 * control over construction/destruction), TArray to store a list of unallocated indices (so adding an element is O(1)),
 * and a FBitArray to store whether each element index is allocated (for fast iteration over allocated elements).
 *
 **/
template<typename ElementType,DWORD Alignment>
class TSparseArray
{
public:

	/** Destructor. */
	~TSparseArray()
	{
		// Destruct the elements in the array.
		Empty();
	}

	/**
	 * Allocates space for an element in the array.  The element is not initialized, and you must use the corresponding placement new operator
	 * to construct the element in the allocated memory.
	 */
	TSparseArrayAllocationInfo<ElementType> Add()
	{
		TSparseArrayAllocationInfo<ElementType> Result;
		Result.Array = this;

		if(FreeElements.Num())
		{
			// Allocate one of the free elements for the item.
			Result.Index = FreeElements.Pop();
		}
		else
		{
			// Add a new element for the item.
			Result.Index = Elements.Add(1,sizeof(ElementType),Alignment);
			AllocationFlags.AddItem(TRUE);
		}

		// Flag the element as allocated.
		AllocationFlags(Result.Index) = TRUE;

		return Result;
	}

	/**
	 * Adds an element to the array.
	 */
	INT AddItem(typename TContainerTraits<ElementType>::ConstInitType Item)
	{
		TSparseArrayAllocationInfo<ElementType> Allocation = Add();
		new(Allocation) ElementType(Item);
		return Allocation.Index;
	}

	/**
	 * Removes an element from the array.
	 */
	void Remove(INT BaseIndex,INT Count = 1)
	{
		for(INT Index = 0;Index < Count;Index++)
		{
			check(AllocationFlags(BaseIndex + Index));

			// Destruct the element being removed.
			if(TContainerTraits<ElementType>::NeedsDestructor)
			{
				(*this)(BaseIndex + Index).~ElementType();
			}

			// Mark the element as free and add it to the free element list.
			FreeElements.AddItem(BaseIndex + Index);
			AllocationFlags(BaseIndex + Index) = FALSE;
		}
	}

	/**
	 * Removes all elements from the array, potentially leaving space allocated for an expected number of elements about to be added.
	 * @param ExpectedNumElements - The expected number of elements about to be added.
	 */
	void Empty(INT ExpectedNumElements = 0)
	{
		// Destruct the allocated elements.
		if( TContainerTraits<ElementType>::NeedsDestructor )
		{
			for(TIterator It(*this);It;++It)
			{
				ElementType& Element = *It;
				Element.~ElementType();
			}
		}

		// Free the allocated elements.
		Elements.Empty(sizeof(ElementType),Alignment,ExpectedNumElements);
		FreeElements.Empty();
		AllocationFlags.Empty(ExpectedNumElements);
	}

	/**
	 * Preallocates enough memory to contain the specified number of elements.
	 *
	 * @param	ExpectedNumElements		the total number of elements that the array will have
	 */
	void Reserve(INT ExpectedNumElements)
	{
		if ( ExpectedNumElements > Elements.Num() )
		{
			const INT ElementsToAdd = ExpectedNumElements - Elements.Num();
			if ( ElementsToAdd > 0 )
			{
				// allocate memory in the array itself
				INT ElementIndex = Elements.Add(ElementsToAdd, sizeof(ElementType), Alignment);

				// now mark the new elements as free
				INT Index = FreeElements.Add(ElementsToAdd);
				for ( INT i = Index; i < FreeElements.Num(); i++ )
				{
					FreeElements(i) = ElementIndex++;
				}
				//@fixme - this will have to do until FBitArray has a Reserve method....
				for ( INT i = 0; i < ElementsToAdd; i++ )
				{
					AllocationFlags.AddItem(FALSE);
				}
			}
		}
	}

	/** Shrinks the array's storage to avoid slack. */
	void Shrink()
	{
		// Determine the highest allocated index in the Elements array.
		INT MaxAllocatedIndex = INDEX_NONE;
		for(FBitArray::FConstSetBitIterator AllocatedIndexIt(AllocationFlags);AllocatedIndexIt;++AllocatedIndexIt)
		{
			MaxAllocatedIndex = Max(MaxAllocatedIndex,AllocatedIndexIt.GetIndex());
		}

		const INT FirstIndexToRemove = MaxAllocatedIndex + 1;
		if(FirstIndexToRemove < Elements.Num())
		{
			// Truncate unallocated elements at the end of the elements array.
			Elements.Remove(FirstIndexToRemove,Elements.Num() - FirstIndexToRemove,sizeof(ElementType),Alignment);
			AllocationFlags.Remove(FirstIndexToRemove,AllocationFlags.Num() - FirstIndexToRemove);

			// Remove the truncated elements from the free list.
			for(INT FreeIndex = 0;FreeIndex < FreeElements.Num();FreeIndex++)
			{
				if(FreeElements(FreeIndex) >= FirstIndexToRemove)
				{
					FreeElements.RemoveSwap(FreeIndex--);
				}
			}
		}

		// Shrink the elements and free list arrays.
		Elements.Shrink(sizeof(ElementType),Alignment);
		FreeElements.Shrink();
	}

	/** Compacts the allocated elements into a contiguous index range. */
	void Compact()
	{
		// Copy the existing elements to a new array.
		TSparseArray<ElementType,Alignment> CompactedArray;
		CompactedArray.Empty(Num());
		for(TConstIterator It(*this);It;++It)
		{
			new(CompactedArray.Add()) ElementType(*It);
		}

		// Replace this array with the compacted array.
		Exchange(*this,CompactedArray);
	}

	/** 
	 * Helper function to return the amount of memory allocated by this container 
	 * @return number of bytes allocated by this container
	 */
	DWORD GetAllocatedSize( void ) const
	{
		return	(Elements.Num() + Elements.GetSlack()) * sizeof(ElementType) +
				FreeElements.GetAllocatedSize() +
				AllocationFlags.GetAllocatedSize();
	}

	/** Tracks the container's memory use through an archive. */
	void CountBytes(FArchive& Ar)
	{
		Elements.CountBytes(Ar,sizeof(ElementType));
		FreeElements.CountBytes(Ar);
		AllocationFlags.CountBytes(Ar);
	}

	/** Serializer. */
	friend FArchive& operator<<(FArchive& Ar,TSparseArray& Array)
	{
		Array.CountBytes(Ar);
		if( Ar.IsLoading() )
		{
			// Load array.
			INT NewNumElements;
			Ar << NewNumElements;
			if( !Ar.CheckCount( NewNumElements ) )
			{
				NewNumElements = 0;
			}
			Array.Empty( NewNumElements );
			for(INT ElementIndex = 0;ElementIndex < NewNumElements;ElementIndex++)
			{
				Ar << *::new(Array.Add())ElementType;
			}
		}
		else
		{
			// Save array.
			INT NewNumElements = Array.Num();
			Ar << NewNumElements;
			for(TIterator It(Array);It;++It)
			{
				Ar << *It;
			}
		}
		return Ar;
	}

	/**
	 * Equality comparison operator.
	 * Checks that both arrays have the same elements and element indices; that means that unallocated elements are signifigant!
	 */
	friend UBOOL operator==(const TSparseArray& A,const TSparseArray& B)
	{
		if(A.GetMaxIndex() != B.GetMaxIndex())
		{
			return FALSE;
		}

		for(INT ElementIndex = 0;ElementIndex < A.GetMaxIndex();ElementIndex++)
		{
			const UBOOL bIsAllocatedA = A.IsAllocated(ElementIndex);
			const UBOOL bIsAllocatedB = B.IsAllocated(ElementIndex);
			if(bIsAllocatedA != bIsAllocatedB)
			{
				return FALSE;
			}
			else if(bIsAllocatedA)
			{
				if(A(ElementIndex) != B(ElementIndex))
				{
					return FALSE;
				}
			}
		}

		return TRUE;
	}

	/**
	 * Inequality comparison operator.
	 * Checks that both arrays have the same elements and element indices; that means that unallocated elements are signifigant!
	 */
	friend UBOOL operator!=(const TSparseArray& A,const TSparseArray& B)
	{
		return !(A == B);
	}

	/** Default constructor. */
	TSparseArray()
	{}

	/** Copy constructor. */
	TSparseArray(const TSparseArray& InCopy)
	{
		*this = InCopy;
	}

	/** Assignment operator. */
	TSparseArray& operator=(const TSparseArray& InCopy)
	{
		if(this != &InCopy)
		{
			// Reallocate the array.
			Empty(InCopy.GetMaxIndex());
			Elements.Add(InCopy.GetMaxIndex(),sizeof(ElementType),Alignment);

			// Copy the other array's element allocation state.
			FreeElements = InCopy.FreeElements;
			AllocationFlags = InCopy.AllocationFlags;

			// Use the inplace new to copy the element to an array element
			for(INT Index = 0;Index < InCopy.GetMaxIndex();Index++)
			{
				if(InCopy.IsAllocated(Index))
				{
					::new(&(*this)(Index)) ElementType(InCopy(Index));
				}
			}
		}
		return *this;
	}

	// Accessors.
	ElementType& operator()(INT Index)
	{
		checkSlow(Index >= 0);
		checkSlow(Index < Elements.Num());
		checkSlow(Index < AllocationFlags.Num());
		checkSlow(AllocationFlags(Index));
		return *((ElementType*)Elements.GetData() + Index);
	}
	const ElementType& operator()(INT Index) const
	{
		checkSlow(Index >= 0);
		checkSlow(Index < Elements.Num());
		checkSlow(AllocationFlags(Index));
		return *((ElementType*)Elements.GetData() + Index);
	}
	UBOOL IsAllocated(INT Index) const { return AllocationFlags(Index); }
	INT GetMaxIndex() const { return Elements.Num(); }
	INT Num() const { return Elements.Num() - FreeElements.Num(); }
	ElementType* GetTypedData() { return (ElementType*)Elements.GetData(); }

private:

	/** The base class of sparse array iterators. */
	template<typename ArrayType,typename ItElementType>
	class TBaseIterator
	{
	private:
		// private class for safe bool conversion
		struct PrivateBooleanHelper { INT Value; };

	public:
		TBaseIterator(ArrayType& InArray,INT StartIndex = 0):
			Array(InArray),
			BitArrayIt(InArray.AllocationFlags,StartIndex)
		{}
		FORCEINLINE TBaseIterator& operator++()
		{
			// Iterate to the next set allocation flag.
			++BitArrayIt;
			return *this;
		}
		FORCEINLINE INT GetIndex() const { return BitArrayIt.GetIndex(); }

		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT PrivateBooleanHelper::*PrivateBooleanType;
		FORCEINLINE operator PrivateBooleanType() const { return BitArrayIt ? &PrivateBooleanHelper::Value : NULL; }
		FORCEINLINE bool operator !() const { return !operator PrivateBooleanType(); }

		FORCEINLINE ItElementType& operator*() const { return Array(GetIndex()); }
		FORCEINLINE ItElementType* operator->() const { return &Array(GetIndex()); }
		FORCEINLINE operator const FBitArray::FBaseIterator& () const { return BitArrayIt; }

		/** Safely removes the current element from the array. */
		void RemoveCurrent()
		{
			Array.Remove(GetIndex());
		}
	private:
		ArrayType& Array;
		FBitArray::FConstSetBitIterator BitArrayIt;
	};

public:

	/** Iterates over all allocated elements in a sparse array. */
	class TIterator : public TBaseIterator<TSparseArray<ElementType>,ElementType>
	{
	public:
		TIterator(TSparseArray<ElementType>& InArray,INT StartIndex = 0):
			TBaseIterator<TSparseArray<ElementType>,ElementType>(InArray,StartIndex)
		{}
	};

	/** Iterates over all allocated elements in a const sparse array. */
	class TConstIterator : public TBaseIterator<const TSparseArray<ElementType>,const ElementType>
	{
	public:
		TConstIterator(const TSparseArray<ElementType>& InArray,INT StartIndex = 0):
			TBaseIterator<const TSparseArray<ElementType>,const ElementType>(InArray,StartIndex)
		{}
	};

	/** An iterator which only iterates over the elements of the array which correspond to set bits in a separate bit array. */
	class TConstSubsetIterator
	{
	private:
		// private class for safe bool conversion
		struct PrivateBooleanHelper { INT Value; };

	public:
		TConstSubsetIterator( const TSparseArray<ElementType>& InArray, const FBitArray& InBitArray ):
			Array(InArray),
			BitArrayIt(InArray.AllocationFlags,InBitArray)
		{}
		FORCEINLINE TConstSubsetIterator& operator++()
		{
			// Iterate to the next element which is both allocated and has its bit set in the other bit array.
			++BitArrayIt;
			return *this;
		}
		FORCEINLINE INT GetIndex() const { return BitArrayIt.GetIndex(); }
		
		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT PrivateBooleanHelper::*PrivateBooleanType;
		FORCEINLINE operator PrivateBooleanType() const { return BitArrayIt ? &PrivateBooleanHelper::Value : NULL; }
		FORCEINLINE bool operator !() const { return !operator PrivateBooleanType(); }

		FORCEINLINE const ElementType& operator*() const { return Array(GetIndex()); }
		FORCEINLINE const ElementType* operator->() const { return &Array(GetIndex()); }
		FORCEINLINE operator const FBitArray::FBaseIterator& () const { return BitArrayIt; }
	private:
		const TSparseArray<ElementType>& Array;
		FBitArray::FConstDualSetBitIterator BitArrayIt;
	};

	/** Concatenation operators */
	TSparseArray& operator+=( const TSparseArray& OtherArray )
	{
		this->Reserve(OtherArray.Num());
		for ( typename TSparseArray<ElementType>::TConstIterator It(OtherArray); It; ++It )
		{
			this->AddItem(*It);
		}
		return *this;
	}
	TSparseArray& operator+=( const TArray<ElementType>& OtherArray )
	{
		this->Reserve(OtherArray.Num());
		for ( INT Idx = 0; Idx < OtherArray.Num(); Idx++ )
		{
			this->AddItem(OtherArray(Idx));
		}
		return *this;
	}

private:
	FArray Elements;
	TArray<INT> FreeElements;
	FBitArray AllocationFlags;
};

/**
 * A placement new operator which constructs an element in a sparse array allocation.
 */
template<typename T> void* operator new(size_t Size,const TSparseArrayAllocationInfo<T>& Allocation)
{
	return &(*Allocation.Array)(Allocation.Index);
}

/** A specialization of the exchange macro that avoids reallocating when exchanging two arrays. */
template <typename ElementType,DWORD Alignment>
inline void Exchange(TSparseArray<ElementType,Alignment>& A,TSparseArray<ElementType,Alignment>& B)
{
	appMemswap( &A, &B, sizeof(A) );
}

#endif
