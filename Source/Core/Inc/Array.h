/*=============================================================================
	Array.h: Dynamic array definitions.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __ARRAY_H__
#define __ARRAY_H__

/**
 * Generic non-const iterator which can operate on types that expose the following:
 * - A type called ElementType representing the contained type.
 * - A method IndexType Num() const that returns the number of items in the container.
 * - A method UBOOL IsValidIndex(IndexType index) which returns whether a given index is valid in the container.
 * - A method T& operator(IndexType index) which returns a reference to a contained object by index.
 */
template< typename ContainerType, typename IndexType = INT >
class TIndexedContainerIterator
{
public:
	typedef typename ContainerType::ElementType ElementType;

	TIndexedContainerIterator(ContainerType& InContainer)
		:	Container( InContainer )
		,	Index(0)
	{
	}

	/** Advances iterator to the next element in the container. */
	TIndexedContainerIterator& operator++()
	{
		++Index;
		return *this;
	}
	TIndexedContainerIterator operator++(int)
	{
		TIndexedContainerIterator Tmp(*this);
		++Index;
		return Tmp;
	}

	/** Moves iterator to the previous element in the container. */
	TIndexedContainerIterator& operator--()
	{
		--Index;
		return *this;
	}
	TIndexedContainerIterator operator--(int)
	{
		TIndexedContainerIterator Tmp(*this);
		--Index;
		return Tmp;
	}

	/** pointer arithmetic support */
	TIndexedContainerIterator& operator+=(INT Offset)
	{
		Index += Offset;
		return *this;
	}

	TIndexedContainerIterator operator+(INT Offset) const
	{
		TIndexedContainerIterator Tmp(*this);
		return Tmp += Offset;
	}

	TIndexedContainerIterator& operator-=(INT Offset)
	{
		return *this += -Offset;
	}

	TIndexedContainerIterator operator-(INT Offset) const
	{
		TIndexedContainerIterator Tmp(*this);
		return Tmp -= Offset;
	}

	TIndexedContainerIterator operator()(INT Offset) const
	{
		return *this + Offset;
	}

	/** @name Element access */
	//@{
	ElementType& operator* () const
	{
		return Container( Index );
	}

	ElementType* operator-> () const
	{
		return &Container( Index );
	}
	//@}

	/** conversion to "bool" returning TRUE if the iterator has not reached the last element. */
	typedef IndexType TIndexedContainerIterator::*PrivateBooleanType;
	operator PrivateBooleanType() const
	{
		return Container.IsValidIndex(Index) ? &TIndexedContainerIterator::Index : NULL;
	}

	/** inverse of the "bool" operator */
	bool operator !() const
	{
		return !operator PrivateBooleanType();
	}

	/** Returns an index to the current element. */
	IndexType GetIndex() const
	{
		return Index;
	}

	/** Resets the iterator to the first element. */
	void Reset()
	{
		Index = 0;
	}
private:
	ContainerType&	Container;
	IndexType		Index;
};

/** operator + */
template< typename ContainerType, typename IndexType >
TIndexedContainerIterator<ContainerType, IndexType> operator+(
	INT Offset,
	TIndexedContainerIterator<ContainerType, IndexType> RHS)
{
	return RHS + Offset;
}



/**
* Generic const iterator which can operate on types that expose the following:
* - A type called ElementType representing the contained type.
* - A method IndexType Num() const that returns the number of items in the container.
* - A method UBOOL IsValidIndex(IndexType index) which returns whether a given index is valid in the container.
* - A method T& operator(IndexType index) const which returns a reference to a contained object by index.
*/
template< typename ContainerType, typename IndexType = INT >
class TIndexedContainerConstIterator
{
public:
	typedef typename ContainerType::ElementType ElementType;

	TIndexedContainerConstIterator(const ContainerType& InContainer)
		:	Container( InContainer )
		,	Index(0)
	{
	}

	/** Advances iterator to the next element in the container. */
	TIndexedContainerConstIterator& operator++()
	{
		++Index;
		return *this;
	}
	TIndexedContainerConstIterator operator++(int)
	{
		TIndexedContainerConstIterator Tmp(*this);
		++Index;
		return Tmp;
	}

	/** Moves iterator to the previous element in the container. */
	TIndexedContainerConstIterator& operator--()
	{
		--Index;
		return *this;
	}
	TIndexedContainerConstIterator operator--(int)
	{
		TIndexedContainerConstIterator Tmp(*this);
		--Index;
		return Tmp;
	}

	/** iterator arithmetic support */
	TIndexedContainerConstIterator& operator+=(INT Offset)
	{
		Index += Offset;
		return *this;
	}

	TIndexedContainerConstIterator operator+(INT Offset) const
	{
		TIndexedContainerConstIterator Tmp(*this);
		return Tmp += Offset;
	}

	TIndexedContainerConstIterator& operator-=(INT Offset)
	{
		return *this += -Offset;
	}

	TIndexedContainerConstIterator operator-(INT Offset) const
	{
		TIndexedContainerConstIterator Tmp(*this);
		return Tmp -= Offset;
	}

	TIndexedContainerConstIterator operator()(INT Offset) const
	{
		return *this + Offset;
	}

	/** @name Element access */
	//@{
	const ElementType& operator* () const
	{
		return Container( Index );
	}

	const ElementType* operator-> () const
	{
		return Container( Index );
	}
	//@}

	/** conversion to "bool" returning TRUE if the iterator has not reached the last element. */
	typedef IndexType TIndexedContainerConstIterator::*PrivateBooleanType;
	operator PrivateBooleanType() const
	{
		return Container.IsValidIndex(Index) ? &TIndexedContainerConstIterator::Index : NULL;
	}

	/** inverse of the "bool" operator */
	bool operator !() const
	{
		return !operator PrivateBooleanType();
	}

	/** Returns an index to the current element. */
	IndexType GetIndex() const
	{
		return Index;
	}

	/** Resets the iterator to the first element. */
	void Reset()
	{
		Index = 0;
	}
private:
	const ContainerType&	Container;
	IndexType				Index;
};

/** operator + */
template< typename ContainerType, typename IndexType >
TIndexedContainerConstIterator<ContainerType, IndexType> operator+(
	INT Offset,
	TIndexedContainerConstIterator<ContainerType, IndexType> RHS)
{
	return RHS + Offset;
}


/**
 * Base dynamic array.
 * An untyped data array; mirrors a TArray's members, but doesn't need a C++ type for the elements.  
 * Used to access dynamic arrays of script types in the script runtime.
 **/
class FArray
{
public:
	void* GetData()
	{
		return Data;
	}
	const void* GetData() const
	{
		return Data;
	}
	UBOOL IsValidIndex( INT i ) const
	{
		return i>=0 && i<ArrayNum;
	}
	FORCEINLINE INT Num() const
	{
		checkSlow(ArrayNum>=0);
		checkSlow(ArrayMax>=ArrayNum);
		return ArrayNum;
	}
	void InsertZeroed( INT Index, INT Count, INT ElementSize, DWORD Alignment )
	{
		Insert( Index, Count, ElementSize, Alignment );
		appMemzero( (BYTE*)Data+Index*ElementSize, Count*ElementSize );
	}
	void Insert( INT Index, INT Count, INT ElementSize, DWORD Alignment )
	{
		check(Count>=0);
		check(ArrayNum>=0);
		check(ArrayMax>=ArrayNum);
		check(Index>=0);
		check(Index<=ArrayNum);

		const INT OldNum = ArrayNum;
		if( (ArrayNum+=Count)>ArrayMax )
		{
			ArrayMax = CalculateSlack( ElementSize );
			Realloc( ElementSize, Alignment );
		}
		appMemmove
		(
			(BYTE*)Data + (Index+Count )*ElementSize,
			(BYTE*)Data + (Index       )*ElementSize,
			              (OldNum-Index)*ElementSize
		);
	}
	INT Add( INT Count, INT ElementSize, DWORD Alignment )
	{
		check(Count>=0);
		checkSlow(ArrayNum>=0);
		checkSlow(ArrayMax>=ArrayNum);

		const INT Index = ArrayNum;
		if( (ArrayNum+=Count)>ArrayMax )
		{
			ArrayMax = CalculateSlack( ElementSize );
			Realloc( ElementSize, Alignment );
		}

		return Index;
	}
	INT AddZeroed( INT Count, INT ElementSize, DWORD Alignment )
	{
		const INT Index = Add( Count, ElementSize, Alignment );
		appMemzero( (BYTE*)Data+Index*ElementSize, Count*ElementSize );
		return Index;
	}
	void Shrink( INT ElementSize, DWORD Alignment )
	{
		checkSlow(ArrayNum>=0);
		checkSlow(ArrayMax>=ArrayNum);
		if( ArrayMax != ArrayNum )
		{
			ArrayMax = ArrayNum;
			Realloc( ElementSize, Alignment );
		}
	}
	void Empty( INT ElementSize, DWORD Alignment, INT Slack=0 )
	{
		checkSlow(Slack>=0);
		ArrayNum = 0;
		// only reallocate if we need to, I don't trust realloc to the same size to work
		if (ArrayMax != Slack)
		{
			ArrayMax = Slack;
			Realloc( ElementSize, Alignment );
		}
	}
	void Swap(INT A, INT B, INT ElementSize)
	{
		appMemswap((BYTE*)Data+(ElementSize*A),(BYTE*)Data+(ElementSize*B),ElementSize);
	}
	FArray()
	:	Data	( NULL )
	,   ArrayNum( 0 )
	,	ArrayMax( 0 )

	{}
	FArray( ENoInit )
	{}
	~FArray()
	{
		if( Data )
		{
			appFree( Data );
		}
		Data = NULL;
		ArrayNum = ArrayMax = 0;
	}
	void CountBytes( FArchive& Ar, INT ElementSize )
	{
		Ar.CountBytes( ArrayNum*ElementSize, ArrayMax*ElementSize );
	}
	/**
	 * Returns the amount of slack in this array in elements.
	 */
	INT GetSlack() const
	{
		return ArrayMax - ArrayNum;
	}
	void Remove( INT Index, INT Count, INT ElementSize, DWORD Alignment );
	// RemoveSwap, this version is much more efficient O(Count) instead of O(ArrayNum), but does not preserve the order
	void RemoveSwap( INT Index, INT Count, INT ElementSize, DWORD Alignment );
protected:
	void Realloc( INT ElementSize, DWORD Alignment )
	{
		// Avoid calling appRealloc( NULL, 0 ) as ANSI C mandates returning a valid pointer which is not what we want.
		if( Data || ArrayMax )
		{
			check(((QWORD)ArrayMax*(QWORD)ElementSize < (QWORD)INT_MAX));
			Data = appRealloc( Data, ArrayMax*ElementSize, Alignment );
		}
	}
	INT CalculateSlack( INT ElementSize ) const;

	FArray( INT InNum, INT ElementSize, DWORD Alignment )
	:   Data    ( NULL  )
	,   ArrayNum( InNum )
	,	ArrayMax( InNum )

	{
		Realloc( ElementSize, Alignment );
	}
	void* Data;
	INT	  ArrayNum;
	INT	  ArrayMax;
};


/**
 * Templated dynamic array, with optional alignment (defaults to the DEFAULT_ALIGNMENT #define)
 *
 * A dynamically sized array of typed elements.  Makes the assumption that your elements are relocate-able; 
 * i.e. that they can be transparently moved to new memory without a copy constructor.  The main implication 
 * is that pointers to elements in the TArray may be invalidated by adding or removing other elements to the array. 
 * Removal of elements is O(N) and invalidates the indices of subsequent elements.
 *
 **/
template< typename T, DWORD Alignment > class TArray : public FArray
{
protected:
	/**
	 * Copies data from one array into this array. Uses the fast path if the
	 * data in question does not need a constructor.
	 *
	 * @param Source the source array to copy
	 */
	FORCEINLINE void Copy(const TArray<T,Alignment>& Source)
	{
		if (this != &Source)
		{
			// Just empty our array if there is nothing to copy
			if (Source.ArrayNum > 0)
			{
				// Presize the array so there are no extra allocs/memcpys
				Empty(Source.ArrayNum);
				// Determine whether we need per element construction or bulk
				// copy is fine
				if (TContainerTraits<T>::NeedsConstructor)
				{
					// Use the inplace new to copy the element to an array element
					for (INT Index = 0; Index < Source.ArrayNum; Index++)
					{
						new((T*)Data + Index) T(Source(Index));
					}
				}
				else
				{
					// Use the much faster path for types that allow it
					appMemcpy(Data,&Source(0),sizeof(T) * Source.ArrayNum);
				}
				ArrayNum = Source.ArrayNum;
			}
			else
			{
				Empty();
			}
		}
	}

public:
	typedef T ElementType;
	TArray()
	:	FArray()
	{}
	explicit TArray( INT InNum )
	:	FArray( InNum, sizeof(T), Alignment )
	{}

	/**
	 * Copy constructor. Use the common routine to perform the copy
	 *
	 * @param Other the source array to copy
	 */
	TArray(const TArray& Other) : FArray()
	{
		Copy(Other);
	}

	TArray( ENoInit )
	: FArray( E_NoInit )
	{}
	~TArray()
	{
		checkSlow(ArrayNum>=0);
		checkSlow(ArrayMax>=ArrayNum);
		if( TContainerTraits<T>::NeedsDestructor )
			for( INT i=0; i<ArrayNum; i++ )
				(&(*this)(i))->~T();

		#if defined(_MSC_VER)
			// ensure that DebugGet gets instantiated.
			//@todo it would be nice if we had a cleaner solution for DebugGet
			volatile const T* Dummy = &DebugGet(0);
		#endif
	}

	/**
	 * Helper function for returning a typed pointer to the first array entry.
	 *
	 * @return pointer to first array entry or NULL if ArrayMax==0
	 */
	T* GetTypedData()
	{
		return (T*)Data;
	}
	/**
	 * Helper function for returning a typed pointer to the first array entry.
	 *
	 * @return pointer to first array entry or NULL if ArrayMax==0
	 */
	const T* GetTypedData() const
	{
		return (T*)Data;
	}
	/** 
	 * Helper function returning the size of the inner type
	 *
	 * @return size in bytes of array type
	 */
	DWORD GetTypeSize() const
	{
		return sizeof(T);
	}

	/** 
	 * Helper function to return the amount of memory allocated by this container 
	 *
	 * @return number of bytes allocated by this container
	 */
	DWORD GetAllocatedSize( void ) const
	{
		return( ArrayMax * sizeof( T ) );
	}

	T& operator()( INT i )
	{
		checkSlow(i>=0);
		checkSlow(i<ArrayNum||(i==0 && ArrayNum==0)); // (i==0 && ArrayNum==0) is workaround for &MyArray(0) abuse
		checkSlow(ArrayMax>=ArrayNum);
		return ((T*)Data)[i];
	}
	const T& operator()( INT i ) const
	{
		checkSlow(i>=0);
		checkSlow(i<ArrayNum||(i==0 && ArrayNum==0)); // (i==0 && ArrayNum==0) is workaround for &MyArray(0) abuse
		checkSlow(ArrayMax>=ArrayNum);
		return ((T*)Data)[i];
	}
	T Pop()
	{
		check(ArrayNum>0);
		checkSlow(ArrayMax>=ArrayNum);
		T Result = ((T*)Data)[ArrayNum-1];
		Remove( ArrayNum-1 );
		return Result;
	}
	void Push( const T& Item )
	{
		AddItem(Item);
	}
	T& Top()
	{
		return Last();
	}
	const T& Top() const
	{
		return Last();
	}
	T& Last( INT c=0 )
	{
		check(Data);
		check(c<ArrayNum);
		checkSlow(ArrayMax>=ArrayNum);
		return ((T*)Data)[ArrayNum-c-1];
	}
	const T& Last( INT c=0 ) const
	{
		check(Data);
		checkSlow(c<ArrayNum);
		checkSlow(ArrayMax>=ArrayNum);
		return ((T*)Data)[ArrayNum-c-1];
	}
	void Shrink()
	{
		FArray::Shrink( sizeof(T), Alignment );
	}
	UBOOL FindItem( const T& Item, INT& Index ) const
	{
		for( Index=0; Index<ArrayNum; Index++ )
			if( (*this)(Index)==Item )
				return TRUE;
		return FALSE;
	}
	INT FindItemIndex( const T& Item ) const
	{
		for( INT Index=0; Index<ArrayNum; Index++ )
			if( (*this)(Index)==Item )
				return Index;
		return INDEX_NONE;
	}
	UBOOL ContainsItem( const T& Item ) const
	{
		return ( FindItemIndex(Item) != INDEX_NONE );
	}
	UBOOL operator==(const TArray<T,Alignment>& OtherArray) const
	{
		if(Num() != OtherArray.Num())
			return FALSE;
		for(INT Index = 0;Index < Num();Index++)
		{
			if(!((*this)(Index) == OtherArray(Index)))
				return FALSE;
		}
		return TRUE;
	}
	UBOOL operator!=(const TArray<T,Alignment>& OtherArray) const
	{
		if(Num() != OtherArray.Num())
			return TRUE;
		for(INT Index = 0;Index < Num();Index++)
		{
			if(!((*this)(Index) == OtherArray(Index)))
				return TRUE;
		}
		return FALSE;
	}
	friend FArchive& operator<<( FArchive& Ar, TArray& A )
	{
		A.CountBytes( Ar );
		if( sizeof(T)==1 )
		{
			// Serialize simple bytes which require no construction or destruction.
			Ar << A.ArrayNum;
			if( Ar.IsLoading() )
			{
				if( !Ar.CheckCount( A.ArrayNum ) )
				{
					A.ArrayNum = 0;
				}
				A.ArrayMax = A.ArrayNum;
				A.Realloc( sizeof(T), Alignment );
			}
			Ar.Serialize( A.GetData(), A.Num() );
		}
		else if( Ar.IsLoading() )
		{
			// Load array.
			INT NewNum;
			Ar << NewNum;
			if( !Ar.CheckCount( NewNum ) )
			{
				NewNum = 0;
			}
			A.Empty( NewNum );
			for( INT i=0; i<NewNum; i++ )
			{
				Ar << *::new(A)T;
			}
		}
		else
		{
			// Save array.
			Ar << A.ArrayNum;
			for( INT i=0; i<A.ArrayNum; i++ )
			{
				Ar << A( i );
			}
		}
		return Ar;
	}
	/**
	 * Bulk serialize array as a single memory blob when loading. Uses regular serialization code for saving
	 * and doesn't serialize at all otherwise (e.g. transient, garbage collection, ...).
	 * 
	 * Requirements:
	 *   - T's << operator needs to serialize ALL member variables in the SAME order they are layed out in memory.
	 *   - T's << operator can NOT perform any fixup operations. This limitation can be lifted by manually copying
	 *     the code after the BulkSerialize call.
	 *   - T can NOT contain any member variables requiring constructor calls or pointers
	 *   - sizeof(T) must be equal to the sum of sizes of it's member variables.
	 *        - e.g. use pragma pack (push,1)/ (pop) to ensure alignment
	 *        - match up BYTE/ WORDs so everything always end up being properly aligned
	 *   - Code can not rely on serialization of T if neither ArIsLoading nor ArIsSaving is TRUE.
	 *   - Can only be called platforms that either have the same endianness as the one the content was saved with
	 *     or had the endian conversion occur in a cooking process like e.g. for consoles.
	 *
	 * Notes:
	 *   - it is safe to call BulkSerialize on TTransArrays
	 *
	 * IMPORTANT:
	 *   - This is Overridden in XeD3dResourceArray.h  Please make certain changes are propogated accordingly
	 *
	 * @param Ar	FArchive to bulk serialize this TArray to/from
	 */
	void BulkSerialize(FArchive& Ar)
	{
		// Serialize element size to detect mismatch across platforms.
		INT SerializedElementSize = 0;
		SerializedElementSize = sizeof(T);
		Ar << SerializedElementSize;
#if !__INTEL_BYTE_ORDER__ && !CONSOLE
		// We need to handle endian conversion of content as all non cooked content will always be in 
		// Intel endian format. Consoles have their data converted to the appropriate endianness on
		// cooking which is why we don't have to hit this codepath for the console case.
		Ar << *this;
#else
		if( Ar.IsSaving() || Ar.Ver() < GPackageFileVersion || Ar.LicenseeVer() < GPackageFileLicenseeVersion )
		{
			// Use regular endian clean saving to correctly handle content cooking.
			// @todo: in theory we only need to do this if ArForceByteSwapping though for now it also 
			// @todo: serves as a good sanity check to ensure that bulk serialization matches up with 
			// @todo: regular serialization.
			Ar << *this;
		}
		else 
		{
			CountBytes(Ar);
			if( Ar.IsLoading() )
			{
				// Basic sanity checking to ensure that sizes match.
				checkf(SerializedElementSize==0 || SerializedElementSize==sizeof(T),TEXT("Expected %i, Got: %i"),sizeof(T),SerializedElementSize);
				// Serialize the number of elements, block allocate the right amount of memory and deserialize
				// the data as a giant memory blob in a single call to Serialize. Please see the function header
				// for detailed documentation on limitations and implications.
				INT NewArrayNum;
				Ar << NewArrayNum;
				if( !Ar.CheckCount( NewArrayNum ) || (NewArrayNum > 0 && !Ar.CheckCount( NewArrayNum > MAXINT / (INT)sizeof(T) ? INDEX_NONE : NewArrayNum * (INT)sizeof(T) )) )
				{
					NewArrayNum = 0;
				}
				Empty( NewArrayNum );
				Add( NewArrayNum );
				Ar.Serialize( GetData(), NewArrayNum * sizeof(T) );
			}
		}
#endif
	}
	void CountBytes( FArchive& Ar )
	{
		FArray::CountBytes( Ar, sizeof(T) );
	}

	// Add, Insert, Remove, Empty interface.
	INT Add( INT Count=1 )
	{
		return FArray::Add( Count, sizeof(T), Alignment );
	}
	void Insert( INT Index, INT Count=1 )
	{
		FArray::Insert( Index, Count, sizeof(T), Alignment );
	}
	void InsertZeroed( INT Index, INT Count=1 )
	{
		FArray::InsertZeroed( Index, Count, sizeof(T), Alignment );
	}
	INT InsertItem( const T& Item, INT Index )
	{
		// construct a copy in place at Index (this new operator will insert at 
		// Index, then construct that memory with Item)
		FArray::Insert(Index,1,sizeof(T), Alignment);
		new((T*)Data + Index) T(Item);
		return Index;
	}
	void Remove( INT Index, INT Count=1 )
	{
		check(Index>=0);
		check(Index<=ArrayNum);
		check(Index+Count<=ArrayNum);
		if( TContainerTraits<T>::NeedsDestructor )
			for( INT i=Index; i<Index+Count; i++ )
				(&(*this)(i))->~T();
		FArray::Remove( Index, Count, sizeof(T), Alignment );
	}
	// RemoveSwap, this version is much more efficient O(Count) instead of O(ArrayNum), but does not preserve the order
	void RemoveSwap( INT Index, INT Count=1 )
	{
		check(Index>=0);
		check(Index<=ArrayNum);
		check(Index+Count<=ArrayNum);
		if( TContainerTraits<T>::NeedsDestructor )
			for( INT i=Index; i<Index+Count; i++ )
				(&(*this)(i))->~T();
		FArray::RemoveSwap( Index, Count, sizeof(T), Alignment );
	}
	void Empty( INT Slack=0 )
	{
		if( TContainerTraits<T>::NeedsDestructor )
			for( INT i=0; i<ArrayNum; i++ )
				(&(*this)(i))->~T();
		FArray::Empty( sizeof(T), Alignment, Slack );
	}

	/**
	 * Appends the specified array to this array.
	 * Cannot append to self.
	 */
	FORCEINLINE void Append(const TArray<T,Alignment>& Source)
	{
		// Do nothing if the source and target match, or the source is empty.
		if ( this != &Source && Source.Num() > 0 )
		{
			// Allocate memory for the new elements.
			Reserve( ArrayNum + Source.ArrayNum );

			if ( TContainerTraits<T>::NeedsConstructor )
			{
				// Construct each element.
				for ( INT Index = 0 ; Index < Source.ArrayNum ; ++Index )
				{
					new((T*)Data + ArrayNum + Index) T(Source(Index));
				}
			}
			else
			{
				// Do a bulk copy.
				appMemcpy( (BYTE*)Data + ArrayNum * sizeof(T), Source.Data, sizeof(T) * Source.ArrayNum );
			}
			ArrayNum += Source.ArrayNum;
		}
	}

	/**
	 * Appends the specified array to this array.
	 * Cannot append to self.
	 */
	TArray& operator+=( const TArray& Other )
	{
		Append( Other );
		return *this;
	}

	/**
	 * Copies the source array into this one. Uses the common copy method
	 *
	 * @param Other the source array to copy
	 */
	TArray& operator=( const TArray& Other )
	{
		Copy(Other);
		return *this;
	}

	INT AddItem( const T& Item )
	{
		const INT Index = FArray::Add(1,sizeof(T), Alignment);
		new((T*)Data + Index) T(Item);
		return Index;
	}
	INT AddZeroed( INT Count=1 )
	{
		return FArray::AddZeroed( Count, sizeof(T), Alignment );
	}
	INT AddUniqueItem( const T& Item )
	{
		for( INT Index=0; Index<ArrayNum; Index++ )
			if( (*this)(Index)==Item )
				return Index;
		return AddItem( Item );
	}

	/**
	 * Reserves memory such that the array can contain at least Number elements.
	 */
	void Reserve(INT Number)
	{
		if (Number > ArrayMax)
		{
			ArrayMax = Number;
			FArray::Realloc( sizeof(T), Alignment );
		}
	}

	INT RemoveItem( const T& Item )
	{
		check( ((&Item) < (T*)Data) || ((&Item) >= (T*)Data+ArrayMax) );
		const INT OriginalNum=ArrayNum;
		for( INT Index=0; Index<ArrayNum; Index++ )
			if( (*this)(Index)==Item )
				Remove( Index-- );
		return OriginalNum - ArrayNum;
	}
	void SwapItems(INT A, INT B)
	{
		check((A >= 0) && (B >= 0));
		check((ArrayNum > A) && (ArrayNum > B));
		if (A != B)
		{
			FArray::Swap(A,B,sizeof(T));
		}
	}

	/**
	 * Same as empty, but doesn't change memory allocations. It calls the
	 * destructors on held items if needed and then zeros the ArrayNum.
	 */
	void Reset(void)
	{
		if (TContainerTraits<T>::NeedsDestructor)
		{
			for (INT i = 0; i < ArrayNum; i++)
			{
				(&(*this)(i))->~T();
			}
		}
		ArrayNum = 0;
	}

	/**
	 * Searches for the first entry of the specified type, will only work
	 * with TArray<UObject*>.  Optionally return the item's index, and can
	 * specify the start index.
	 */
	template<typename SearchType> UBOOL FindItemByClass(SearchType **Item = NULL, INT *ItemIndex = NULL, INT StartIndex = 0)
	{
		UClass* SearchClass = SearchType::StaticClass();
		for (INT Idx = StartIndex; Idx < ArrayNum; Idx++)
		{
			if ((*this)(Idx)->IsA(SearchClass))
			{
				if (Item != NULL)
				{
					*Item = (SearchType*)((*this)(Idx));
				}
				if (ItemIndex != NULL)
				{
					*ItemIndex = Idx;
				}
				return TRUE;
			}
		}
		return FALSE;
	}

	// Iterators
	typedef TIndexedContainerIterator< TArray<T> >  TIterator;
	typedef TIndexedContainerConstIterator< TArray<T> >  TConstIterator;

#if defined(_MSC_VER)
private:
	/**
	* Helper function that can be used inside the debuggers watch window to debug TArrays. E.g. "*Class->Defaults.DebugGet(5)". 
	*
	* @param	i	Index
	* @return		pointer to type T at Index i
	*/
	const T& DebugGet( INT i ) const
	{
		return ((T*)Data)[i];
	}
#endif
};

/**
 * Same as TArray except that byte swapping for its elements can be
 * forced on/off.
 */
template<typename T,UBOOL DisableByteSwap> 
class TArrayForceByteSwap : public TArray<T>
{
public:	
	TArrayForceByteSwap( INT InNum )
	:	TArray<T>( InNum )
	{}

	friend FArchive& operator<<( FArchive& Ar, TArrayForceByteSwap& A )
	{
		A.CountBytes( Ar );
		if( sizeof(T)==1 )
		{
			// Serialize simple bytes which require no construction or destruction.
			Ar << A.ArrayNum;
			if( Ar.IsLoading() )
			{
				if( !Ar.CheckCount( A.ArrayNum ) )
				{
					A.ArrayNum = 0;
				}
				A.ArrayMax = A.ArrayNum;
				A.Realloc( sizeof(T) );
			}
			// toggle byte swapping of array elements
			const DWORD SavedForceSwap = Ar.ForceByteSwapping();
			Ar.SetByteSwapping( SavedForceSwap && !DisableByteSwap );

			// serialize the byte array
			Ar.Serialize( A.GetData(), A.Num() );

			// restore archives byte swap setting
			Ar.SetByteSwapping( SavedForceSwap );
		}
		else if( Ar.IsLoading() )
		{
			// Load array.
			INT NewNum;
			Ar << NewNum;
			if( !Ar.CheckCount( NewNum ) )
			{
				NewNum = 0;
			}
			A.Empty( NewNum );
			for( INT i=0; i<NewNum; i++ )
			{
				Ar << *::new(A)T;
			}
		}
		else
		{
			// Save array.
			Ar << A.ArrayNum;

			// toggle byte swapping of array elements
			const DWORD SavedForceSwap = Ar.ForceByteSwapping();
			Ar.SetByteSwapping( SavedForceSwap && !DisableByteSwap );

			// serialize array elements
			for( INT i=0; i<A.ArrayNum; i++ )
			{
				Ar << A( i );
			}

			// restore archives byte swap setting
			Ar.SetByteSwapping( SavedForceSwap );
		}
		return Ar;
	}
};

template<typename T> class TArrayNoInit : public TArray<T>
{
public:
	TArrayNoInit()
	: TArray<T>(E_NoInit)
	{}
	TArrayNoInit& operator=( const TArrayNoInit& Other )
	{
		TArray<T>::operator=(Other);
		return *this;
	}
	TArrayNoInit& operator=( const TArray<T>& Other )
	{
		TArray<T>::operator=(Other);
		return *this;
	}
};

//
// Array operator news.
//
template <class T, DWORD Alignment> void* operator new( size_t Size, TArray<T, Alignment>& Array )
{
	check(Size == sizeof(T));
	const INT Index = Array.FArray::Add(1,sizeof(T), Alignment);
	return &Array(Index);
}
template <class T, DWORD Alignment> void* operator new( size_t Size, TArray<T, Alignment>& Array, INT Index )
{
	check(Size == sizeof(T));
	Array.FArray::Insert(Index,1,sizeof(T), Alignment);
	return &Array(Index);
}

/** A specialization of the exchange macro that avoids reallocating when exchanging two arrays. */
template <typename T> inline void Exchange( TArray<T>& A, TArray<T>& B )
{
	appMemswap( &A, &B, sizeof(TArray<T>) );
}

/** A specialization of the exchange macro that avoids reallocating when exchanging two arrays. */
template <> inline void Exchange( FArray& A, FArray& B )
{
	appMemswap( &A, &B, sizeof(FArray) );
}

/*-----------------------------------------------------------------------------
	MRU array.
-----------------------------------------------------------------------------*/

/**
 * Same as TArray except:
 * - Has an upper limit of the number of items it will store.
 * - Any item that is added to the array is moved to the top.
 */
template<typename T> class TMRUArray : public TArray<T>
{
public:

	/** The maximum number of items we can store in this array. */
	INT MaxItems;

	TMRUArray<T>()
		:	TArray<T>()
	{
		MaxItems = 0;
	}
	TMRUArray<T>( INT InNum )
		:	TArray<T>( InNum, sizeof(T*) )
	{
		MaxItems = 0;
	}
	TMRUArray<T>( const TMRUArray& Other )
		:	TArray<T>( Other.ArrayNum, sizeof(T*) )
	{
		MaxItems = 0;
	}
	TMRUArray<T>( ENoInit )
		: TArray<T>( E_NoInit )
	{
		MaxItems = 0;
	}
	~TMRUArray()
	{
		checkSlow(this->ArrayNum>=0);
		checkSlow(this->ArrayMax>=this->ArrayNum);
		this->Remove( 0, this->ArrayNum );
	}

	T& operator()( INT i )
	{
		checkSlow(i>=0);
		checkSlow(i<this->ArrayNum);
		checkSlow(this->ArrayMax>=this->ArrayNum);
		return ((T*)this->Data)[i];
	}
	const T& operator()( INT i ) const
	{
		checkSlow(i>=0);
		checkSlow(i<this->ArrayNum);
		checkSlow(this->ArrayMax>=this->ArrayNum);
		return ((T*)this->Data)[i];
	}

	void Empty( INT Slack=0 )
	{
		TArray<T>::Empty( Slack );
	}
	INT AddItem( const T& Item )
	{
		const INT idx = TArray<T>::AddItem( Item );
		this->SwapItems( idx, 0 );
		CullArray();
		return 0;
	}
	INT AddZeroed( INT Count=1 )
	{
		const INT idx = TArray<T>::AddZeroed( Count, sizeof(T) );
		this->SwapItems( idx, 0 );
		CullArray();
		return 0;
	}
	INT AddUniqueItem( const T& Item )
	{
		// Remove any existing copies of the item.
		this->RemoveItem(Item);

		this->Insert( 0 );
		(*this)(0) = Item;

		CullArray();

		return 0;
	}

	/**
	 * Makes sure that the array never gets beyond MaxItems in size.
	 */

	void CullArray()
	{
		// 0 = no limit
		if( !MaxItems )
		{
			return;
		}

		while( this->Num() > MaxItems )
		{
			this->Remove( this->Num()-1, 1 );
		}
	}
};

/*-----------------------------------------------------------------------------
	Indirect array.
	Same as a TArray above, but stores pointers to the elements, to allow
	resizing the array index without relocating the actual elements.

	NOTE: Does not currently allow for alignment, given the way it works, it
	doesn't make much sense
-----------------------------------------------------------------------------*/

template<typename T> class TIndirectArray : public FArray
{
public:
	typedef T ElementType;
	TIndirectArray()
	:	FArray()
	{}
	TIndirectArray( INT InNum )
	:	FArray( InNum, sizeof(T*) )
	{}
	TIndirectArray( const TIndirectArray& Other )
	:	FArray( Other.ArrayNum, sizeof(T*), DEFAULT_ALIGNMENT )
	{
		ArrayNum=0;
		for( INT i=0; i<Other.ArrayNum; i++ )
		{
			new(*this)T(Other(i));
		}
	}
	TIndirectArray( ENoInit )
	: FArray( E_NoInit )
	{}
	~TIndirectArray()
	{
		checkSlow(ArrayNum>=0);
		checkSlow(ArrayMax>=ArrayNum);
		Remove( 0, ArrayNum );
	}
	/**
	 * Helper function for returning a typed pointer to the first array entry.
	 *
	 * @return pointer to first array entry or NULL if ArrayMax==0
	 */
	T** GetTypedData()
	{
		return (T**)Data;
	}
	/**
	 * Helper function for returning a typed pointer to the first array entry.
	 *
	 * @return pointer to first array entry or NULL if ArrayMax==0
	 */
	const T** GetTypedData() const
	{
		return (T**)Data;
	}
	/** 
	 * Helper function returning the size of the inner type
	 *
	 * @return size in bytes of array type
	 */
	DWORD GetTypeSize() const
	{
		return sizeof(T*);
	}
	/**
	 * Copies the source array into this one.
	 *
	 * @param Other the source array to copy
	 */
	TIndirectArray& operator=( const TIndirectArray& Other )
	{
		Empty( Other.Num() );
		for( INT i=0; i<Other.Num(); i++ )
		{
			new(*this)T(Other(i));
		}	
		return *this;
	}
    T& operator()( INT i )
	{
		checkSlow(i>=0);
		checkSlow(i<ArrayNum);
		checkSlow(ArrayMax>=ArrayNum);
		return *((T**)Data)[i];
	}
	const T& operator()( INT i ) const
	{
		checkSlow(i>=0);
		checkSlow(i<ArrayNum);
		checkSlow(ArrayMax>=ArrayNum);
		return *((T**)Data)[i];
	}
	void Shrink()
	{
		FArray::Shrink( sizeof(T*), DEFAULT_ALIGNMENT );
	}
	UBOOL FindItem( const T*& Item, INT& Index ) const
	{
		for( Index=0; Index<ArrayNum; Index++ )
		{
			if( (*this)(Index)==*Item )
			{
				return TRUE;
			}
		}
		return FALSE;
	}
	INT FindItemIndex( const T*& Item ) const
	{
		for( INT Index=0; Index<ArrayNum; Index++ )
		{
			if( (*this)(Index)==*Item )
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}
	/**
	 * Special serialize function passing the owning UObject along as required by FUnytpedBulkData
	 * serialization.
	 *
	 * @param	Ar		Archive to serialize with
	 * @param	Owner	UObject this structure is serialized within
	 */
	void Serialize( FArchive& Ar, UObject* Owner )
	{
		CountBytes( Ar );
		if( Ar.IsLoading() )
		{
			// Load array.
			INT NewNum;
			Ar << NewNum;
			Empty( NewNum );
			for( INT i=0; i<NewNum; i++ )
			{
				new(*this) T;
			}
			for( INT i=0; i<NewNum; i++ )
			{
				(*this)(i).Serialize( Ar, Owner, i );
			}
		}
		else
		{
			// Save array.
			Ar << ArrayNum;
			for( INT i=0; i<ArrayNum; i++ )
			{
				(*this)(i).Serialize( Ar, Owner, i );
			}
		}
	}
	friend FArchive& operator<<( FArchive& Ar, TIndirectArray& A )
	{
		A.CountBytes( Ar );
		if( Ar.IsLoading() )
		{
			// Load array.
			INT NewNum;
			Ar << NewNum;
			if( !Ar.CheckCount( NewNum ) )
			{
				NewNum = 0;
			}
			A.Empty( NewNum );
			for( INT i=0; i<NewNum; i++ )
			{
				Ar << *new(A)T;
			}
		}
		else
		{
			// Save array.
			Ar << A.ArrayNum;
			for( INT i=0; i<A.ArrayNum; i++ )
			{
				Ar << A( i );
			}
		}
		return Ar;
	}
	void CountBytes( FArchive& Ar )
	{
		FArray::CountBytes( Ar, sizeof(T*) );
	}
	void Remove( INT Index, INT Count=1 )
	{
		check(Index>=0);
		check(Index<=ArrayNum);
		check(Index+Count<=ArrayNum);
		for( INT i=Index; i<Index+Count; i++ )
		{
			delete ((T**)Data)[i];
		}
		FArray::Remove( Index, Count, sizeof(T*), DEFAULT_ALIGNMENT );
	}
	void Empty( INT Slack=0 )
	{
		for( INT i=0; i<ArrayNum; i++ )
		{
			delete ((T**)Data)[i];
		}
		FArray::Empty( sizeof(T*), DEFAULT_ALIGNMENT, Slack );
	}
	INT AddRawItem(T* Item)
	{
		const INT	Index = FArray::Add(1,sizeof(T*), DEFAULT_ALIGNMENT);
		((T**)Data)[Index] = Item;
		return Index;
	}
	/** 
	* Helper function to return the amount of memory allocated by this container 
	*
	* @return number of bytes allocated by this container
	*/
	DWORD GetAllocatedSize( void ) const
	{
		return( ArrayMax * (sizeof(T) + sizeof(T*)) );
	}
};

template<typename T> void* operator new( size_t Size, TIndirectArray<T>& Array )
{
	check(Size == sizeof(T));
	const INT Index = Array.AddRawItem((T*)appMalloc(Size));
	return &Array(Index);
}

/*-----------------------------------------------------------------------------
	Transactional array.
-----------------------------------------------------------------------------*/

// NOTE: Right now, you can't make these aligned (a la TArray's Alignment parameter). If
// you need to do it, you will have to fix up FTransaction::FObjectRecord::SerializeContents()
// to pass the Alignment to the FArray functions
template< typename T > class TTransArray : public TArray<T>
{
public:
	// Constructors.
	TTransArray( UObject* InOwner, INT InNum=0 )
	:	TArray<T>( InNum )
	,	Owner( InOwner )
	{
		checkSlow(Owner);
	}
	TTransArray( UObject* InOwner, const TArray<T>& Other )
	:	TArray<T>( Other )
	,	Owner( InOwner )
	{
		checkSlow(Owner);
	}
	TTransArray& operator=( const TTransArray& Other )
	{
		operator=( (const TArray<T>&)Other );
		return *this;
	}

	// Add, Insert, Remove, Empty interface.
	INT Add( INT Count=1 )
	{
		const INT Index = TArray<T>::Add( Count );
		if( GUndo )
		{
			GUndo->SaveArray( Owner, this, Index, Count, 1, sizeof(T), SerializeItem, DestructItem );
		}
		return Index;
	}
	void Insert( INT Index, INT Count=1 )
	{
		FArray::Insert( Index, Count, sizeof(T), DEFAULT_ALIGNMENT );
		if( GUndo )
		{
			GUndo->SaveArray( Owner, this, Index, Count, 1, sizeof(T), SerializeItem, DestructItem );
		}
	}
	void Remove( INT Index, INT Count=1 )
	{
		if( GUndo )
		{
			GUndo->SaveArray( Owner, this, Index, Count, -1, sizeof(T), SerializeItem, DestructItem );
		}
		TArray<T>::Remove( Index, Count );
	}
	void Empty( INT Slack=0 )
	{
		if( GUndo )
		{
			GUndo->SaveArray( Owner, this, 0, this->ArrayNum, -1, sizeof(T), SerializeItem, DestructItem );
		}
		TArray<T>::Empty( Slack );
	}

	// Functions dependent on Add, Remove.
	TTransArray& operator=( const TArray<T>& Other )
	{
		if( this != &Other )
		{
			Empty( Other.Num() );
			for( INT i=0; i<Other.Num(); i++ )
			{
				new( *this )T( Other(i) );
			}
		}
		return *this;
	}
	INT AddItem( const T& Item )
	{
		new(*this) T(Item);
		return this->Num() - 1;
	}
	INT AddZeroed( INT n=1 )
	{
		const INT Index = Add(n);
		appMemzero( &(*this)(Index), n*sizeof(T) );
		return Index;
	}
	INT AddUniqueItem( const T& Item )
	{
		for( INT Index=0; Index<this->ArrayNum; Index++ )
		{
			if( (*this)(Index)==Item )
			{
				return Index;
			}
		}
		return AddItem( Item );
	}
	INT RemoveItem( const T& Item )
	{
		check( ((&Item) < (T*)this->Data) || ((&Item) >= (T*)this->Data+this->ArrayMax) );
		const INT OriginalNum=this->ArrayNum;
		for( INT Index=0; Index<this->ArrayNum; Index++ )
		{
			if( (*this)(Index)==Item )
			{
				Remove( Index-- );
			}
		}
		return OriginalNum - this->ArrayNum;
	}

	// TTransArray interface.
	UObject* GetOwner()
	{
		return Owner;
	}
	void SetOwner( UObject* NewOwner )
	{
		Owner = NewOwner;
	}
	void ModifyItem( INT Index )
	{
		if( GUndo )
			GUndo->SaveArray( Owner, this, Index, 1, 0, sizeof(T), SerializeItem, DestructItem );
	}
	void ModifyAllItems()
	{
		if( GUndo )
		{
			GUndo->SaveArray( Owner, this, 0, this->Num(), 0, sizeof(T), SerializeItem, DestructItem );
		}
	}
	friend FArchive& operator<<( FArchive& Ar, TTransArray& A )
	{
		Ar << A.Owner;
		Ar << (TArray<T>&)A;
		return Ar;
	}
protected:
	static void SerializeItem( FArchive& Ar, void* TPtr )
	{
		Ar << *(T*)TPtr;
	}
	static void DestructItem( void* TPtr )
	{
		((T*)TPtr)->~T();
	}
	UObject* Owner;
private:

	// Disallow the copy constructor.
	TTransArray( const TArray<T>& Other )
	{}
};

//
// Transactional array operator news.
//
template <typename T> void* operator new( size_t Size, TTransArray<T>& Array )
{
	check(Size == sizeof(T));
	const INT Index = Array.Add();
	return &Array(Index);
}
template <typename T> void* operator new( size_t Size, TTransArray<T>& Array, INT Index )
{
	check(Size == sizeof(T));
	Array.Insert(Index);
	return &Array(Index);
}

/**
 * A statically allocated array with a dynamic number of elements.
 */
template<typename Type,UINT MaxElements>
class TStaticArray
{
public:
	TStaticArray(): NumElements(0) {}

	UINT AddUniqueItem(const Type& Item)
	{
		for(UINT Index = 0;Index < Num();Index++)
		{
			if(Elements[Index] == Item)
			{
				return Index;
			}
		}
		return AddItem(Item);
	}

	UINT AddItem(const Type& Item)
	{
		//checkSlow(NumElements < MaxElements);
		Elements[NumElements] = Item;
		return NumElements++;
	}

	void Remove(UINT BaseIndex,UINT Count = 1)
	{
		checkSlow(Count >= 0);
		checkSlow(BaseIndex >= 0); 
		checkSlow(BaseIndex <= NumElements);
		checkSlow(BaseIndex + Count <= NumElements);

		// Destruct the elements being removed.
		if(TContainerTraits<Type>::NeedsDestructor)
		{
			for(UINT Index = BaseIndex;Index < BaseIndex + Count;Index++)
			{
				(&Elements[Index])->~Type();
			}
		}

		// Move the elements which have a greater index than the removed elements into the gap.
		appMemmove
		(
			(BYTE*)Elements + (BaseIndex      ) * sizeof(Type),
			(BYTE*)Elements + (BaseIndex+Count) * sizeof(Type),
			(NumElements - BaseIndex - Count ) * sizeof(Type)
		);
		NumElements -= Count;

		checkSlow(NumElements >= 0);
		checkSlow(MaxElements >= NumElements);
	}

	void Empty()
	{
		NumElements = 0;
	}

	Type& operator()(UINT Index)
	{
		//checkSlow(Index < NumElements);
		return Elements[Index];
	}

	const Type& operator()(UINT Index) const
	{
		//checkSlow(Index < NumElements);
		return Elements[Index];
	}

	UINT Num() const
	{
		return NumElements;
	}
	/** 
	* Helper function to return the amount of memory allocated by this container 
	*
	* @return number of bytes allocated by this container
	*/
	DWORD GetAllocatedSize( void ) const
	{
		return( MaxElements * sizeof( Type ) );
	}
private:
	Type Elements[MaxElements];
	UINT NumElements;
};

#endif
