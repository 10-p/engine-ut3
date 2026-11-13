/*=============================================================================
	Map.h: Dynamic map definitions.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __MAP_H__
#define __MAP_H__

#include "Array.h"
#include "Set.h"
#include "MapPairs.h"

// Forward declarations.
template<typename ElementType>
class TLookupMap;

// Apparently Apple's compiler needs this.
#if PLATFORM_MACOSX
inline DWORD GetTypeHash( PTRINT A )
{
	return (DWORD)A;
}
#endif

// GCC has issues with declaring this GetTypeHash after TSet (or so it appears to be the problem).
// declare it early to allow for compiling
#if PS3
extern DWORD GetTypeHash(const struct FBoundShaderStateRHIRef &Key);
#endif

#define ExchangeB(A,B) {UBOOL T=A; A=B; B=T;}

/**
 * A hashing function that works well for pointers.
 */
template<class T>
inline DWORD PointerHash(const T* Key,DWORD C = 0)
{
#define mix(a,b,c) \
{ \
  a -= b; a -= c; a ^= (c>>13); \
  b -= c; b -= a; b ^= (a<<8); \
  c -= a; c -= b; c ^= (b>>13); \
  a -= b; a -= c; a ^= (c>>12);  \
  b -= c; b -= a; b ^= (a<<16); \
  c -= a; c -= b; c ^= (b>>5); \
  a -= b; a -= c; a ^= (c>>3);  \
  b -= c; b -= a; b ^= (a<<10); \
  c -= a; c -= b; c ^= (b>>15); \
}

	DWORD A;
	DWORD B;
	A = B = 0x9e3779b9;
	// Avoid LHS stalls on PS3 and Xbox 360
	A += reinterpret_cast<DWORD>(Key);
	mix(A,B,C);
	return C;

#undef mix
}

/** 
 * The base class of maps from keys to values.  Implemented using a TSet of key-value pairs with a custom KeyFuncs, 
 * with the same O(1) addition, removal, and finding. 
 **/
template<typename KeyType,typename ValueType,UBOOL bInAllowDuplicateKeys> class TMapBase
{
public:

	typedef typename TContainerTraits<KeyType>::ConstInitType KeyInitType;
	typedef typename TContainerTraits<ValueType>::ConstInitType ValueInitType;

	/** Default constructor. */
	TMapBase() {}

	/** Copy constructor. */
	TMapBase(const TMapBase& Other)
	:	Pairs( Other.Pairs )
	{}

	/** Assignment operator. */
	TMapBase& operator=(const TMapBase& Other)
	{
		Pairs = Other.Pairs;
		return *this;
	}

	// Legacy comparison operators.  Note that these also test whether the map's key-value pairs were added in the same order!
	friend UBOOL LegacyCompareEqual(const TMapBase& A,const TMapBase& B)
	{
		return LegacyCompareEqual(A.Pairs,B.Pairs);
	}
	friend UBOOL LegacyCompareNotEqual(const TMapBase& A,const TMapBase& B)
	{
		return LegacyCompareNotEqual(A.Pairs,B.Pairs);
	}

	/**
	 * Removes all elements from the map, potentially leaving space allocated for an expected number of elements about to be added.
	 * @param ExpectedNumElements - The number of elements about to be added to the set.
	 */
	void Empty(INT ExpectedNumElements = 0)
	{
		Pairs.Empty(ExpectedNumElements);
	}

    /** Efficiently empties out the map but preserves all allocations and capacities */
    void Reset()
    {
        Empty(Num());
    }

	/** Shrinks the pair set to avoid slack. */
	void Shrink()
	{
		Pairs.Shrink();
	}

	/** @return The number of elements in the map. */
	INT Num() const
	{
		return Pairs.Num();
	}

	/**
	 * Returns the unique keys contained within this map
	 * @param	OutKeys	- Upon return, contains the set of unique keys in this map.
	 * @return The number of unique keys in the map.
	 */
	INT GetKeys(TLookupMap<KeyType>& OutKeys) const;

	/** 
	 * Helper function to return the amount of memory allocated by this container 
	 * @return number of bytes allocated by this container
	 */
	DWORD GetAllocatedSize( void ) const
	{
		return Pairs.GetAllocatedSize();
	}

	/** Tracks the container's memory use through an archive. */
	void CountBytes(FArchive& Ar)
	{
		Pairs.CountBytes(Ar);
	}

	/**
	 * Sets the value associated with a key.
	 * If the key is already associated with any values, the existing values are replaced by the new value.
	 * @param InKey - The key to associate the value with.
	 * @param InValue - The value to associate with the key.
	 * @return A reference to the value as stored in the map.  The reference is only valid until the next change to any key in the map.
	 */
	ValueType& Set(KeyInitType InKey,ValueInitType InValue)
	{
		// Remove existing values associated with the specified key.
		// This is only necessary if the TSet allows duplicate keys; otherwise TSet::Add replaces the existing key-value pair.
		if(KeyFuncs::bAllowDuplicateKeys)
		{
			for(typename PairSetType::TKeyIterator It(Pairs,InKey);It;++It)
			{
				It.RemoveCurrent();
			}
		}

		// Add the key-value pair to the set.  TSet::Add will replace any existing key-value pair that has the same key.
		const FSetElementId PairId = Pairs.Add(FPairInitializer(InKey,InValue));

		return Pairs(PairId).Value;
	}

	/**
	 * Removes all value associations for a key.
	 * @param InKey - The key to remove associated values for.
	 * @return The number of values that were associated with the key.
	 */
	INT Remove(KeyInitType InKey)
	{
		const INT NumRemovedPairs = Pairs.RemoveKey(InKey);
		return NumRemovedPairs;
	}
	INT RemoveKey(KeyInitType InKey)
	{
		return Remove(InKey);
	}

	/**
	 * Returns the key associated with the specified value.  The time taken is O(N) in the number of pairs.
	 * @param	Value - The value to search for
	 * @return	A pointer to the key associated with the specified value, or NULL if the value isn't contained in this map.  The pointer
	 *			is only valid until the next change to any key in the map.
	 */
	const KeyType* FindKey(ValueInitType Value) const
	{
		for(typename PairSetType::TConstIterator PairIt(Pairs);PairIt;++PairIt)
		{
			if(PairIt->Value == Value)
			{
				return &PairIt->Key;
			}
		}
		return NULL;
	}

	/**
	 * Returns the value associated with a specified key.
	 * @param	Key - The key to search for.
	 * @return	A pointer to the value associated with the specified key, or NULL if the key isn't contained in this map.  The pointer
	 *			is only valid until the next change to any key in the map.
	 */
	ValueType* Find(KeyInitType Key)
	{
		FPair* Pair = Pairs.Find(Key);
		return Pair ? &Pair->Value : NULL;
	}
	const ValueType* Find(KeyInitType Key) const
	{
		const FPair* Pair = Pairs.Find(Key);
		return Pair ? &Pair->Value : NULL;
	}

	/**
	 * Returns the value associated with a specified key.
	 * @param	Key - The key to search for.
	 * @return	The value associated with the specified key, or the default value for the ValueType if the key isn't contained in this map.
	 */
	ValueType FindRef(KeyInitType Key) const
	{
		const FPair* Pair = Pairs.Find(Key);
		return Pair ? Pair->Value : (ValueType)0;
	}

	/**
	 * Checks if map contains the specified key.
	 * @return Key - The key to check for.
	 * @return TRUE if the map contains the key.
	 */
	UBOOL HasKey(KeyInitType Key) const
	{
		return Pairs.Contains(Key);
	}

	/**
	 * Generates an array from the keys in this map.
	 */
	void GenerateKeyArray(TArray<KeyType>& OutArray) const
	{
		OutArray.Empty(Pairs.Num());
		for(typename PairSetType::TConstIterator PairIt(Pairs);PairIt;++PairIt)
		{
			new(OutArray) KeyType(PairIt->Key);
		}
	}

	/**
	 * Generates an array from the values in this map.
	 */
	void GenerateValueArray(TArray<ValueType>& OutArray) const
	{
		OutArray.Empty(Pairs.Num());
		for(typename PairSetType::TConstIterator PairIt(Pairs);PairIt;++PairIt)
		{
			new(OutArray) ValueType(PairIt->Value);
		}
	}

	/** Serializer. */
	friend FArchive& operator<<(FArchive& Ar,TMapBase& Map)
	{
		return Ar << Map.Pairs;
	}

	/**
	 * Describes the map's contents through an output device.
	 * @param Ar - The output device to describe the map's contents through.
	 */
	void Dump(FOutputDevice& Ar)
	{
		Pairs.Dump(Ar);
	}

protected:

	/** An initializer type for pairs that's passed to the pair set when adding a new pair. */
	class FPairInitializer
	{
	public:

		KeyInitType Key;
		ValueInitType Value;

		/** Initialization constructor. */
		FPairInitializer(KeyInitType InKey,ValueInitType InValue):
			Key(InKey),
			Value(InValue)
		{}
	};

	/** A key-value pair in the map. */
	class FPair
	{
	public:

		KeyType Key;
		ValueType Value;

		/** Default constructor. */
		FPair()
		{}

		/** Initialization constructor. */
		FPair(const FPairInitializer& InInitializer)
		:	Key(InInitializer.Key)
		,	Value(InInitializer.Value)
		{}

		/** Copy constructor. */
		FPair(const FPair& InCopy)
		:	Key(InCopy.Key)
		,	Value(InCopy.Value)
		{}

		/** Serializer. */
		friend FArchive& operator<<(FArchive& Ar,FPair& Pair)
		{
			return Ar << Pair.Key << Pair.Value;
		}

		// Comparison operators
		inline UBOOL operator==(const FPair& Other) const
		{
			return Key == Other.Key && Value == Other.Value;
		}
		inline UBOOL operator!=(const FPair& Other) const
		{
			return Key != Other.Key || Value != Other.Value;
		}

		/** Implicit conversion to pair initializer. */
		operator FPairInitializer() const
		{
			return FPairInitializer(Key,Value);
		}
	};

	/** Defines how the map's pairs are hashed. */
	struct KeyFuncs : BaseKeyFuncs<FPair,KeyType,bInAllowDuplicateKeys>
	{
		typedef typename TContainerTraits<KeyType>::ConstInitType	KeyInitType;
		typedef const FPairInitializer&								ElementInitType;

		static KeyInitType GetSetKey(const FPairInitializer& Element)
		{
			return Element.Key;
		}
		static UBOOL Matches(KeyInitType A,KeyInitType B)
		{
			return A == B;
		}
		static DWORD GetKeyHash(KeyInitType Key)
		{
			return GetTypeHash(Key);
		}
	};

	/** The base of TMapBase iterators. */
	template<typename PairItType,typename MapType,typename ItKeyType,typename ItValueType>
	class TBaseIterator
	{
	private:
		// private class for safe bool conversion
		struct PrivateBooleanHelper { INT Value; };

	public:

		/** Initialization constructor. */
		TBaseIterator(MapType& InMap,INT StartIndex = 0)
		:	PairIt(InMap.Pairs,StartIndex)
		{}

		TBaseIterator& operator++()			{ ++PairIt; return *this; }
		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT PrivateBooleanHelper::*PrivateBooleanType;
		operator PrivateBooleanType() const { return PairIt ? &PrivateBooleanHelper::Value : NULL; }
		bool operator !() const { return !operator PrivateBooleanType(); }
		ItKeyType& Key() const		{ return PairIt->Key; }
		ItValueType& Value() const	{ return PairIt->Value; }

	protected:
		PairItType PairIt;
	};

	/** The base type of iterators that iterate over the values associated with a specified key. */
	template<typename SetItType,typename ItKeyType,typename ItValueType>
	class TBaseKeyIterator
	{
	private:
		// private class for safe bool conversion
		struct PrivateBooleanHelper { INT Value; };

	public:
		/** Initialization constructor. */
		TBaseKeyIterator(const SetItType& InSetIt)
		:	SetIt(InSetIt)
		{}

		TBaseKeyIterator& operator++()			{ ++SetIt; return *this; }
		/** conversion to "bool" returning TRUE if the iterator is valid. */
		typedef INT PrivateBooleanHelper::*PrivateBooleanType;
		operator PrivateBooleanType() const { return SetIt ? &PrivateBooleanHelper::Value : NULL; }
		bool operator !() const { return !operator PrivateBooleanType(); }
		ItKeyType& Key() const		{ return SetIt->Key; }
		ItValueType& Value() const	{ return SetIt->Value; }

	protected:
		SetItType SetIt;
	};

	// The pairs are stored as the UT3 branch stores them (MapPairs.h): retail script fixes the size of a TMap.
	typedef TMapPairs<FPair,KeyFuncs> PairSetType;

	typedef TBaseIterator<typename PairSetType::TConstIterator,const TMapBase,const KeyType,const ValueType>	TConstIteratorBase;
	typedef TBaseIterator<typename PairSetType::TIterator,TMapBase,KeyType,ValueType>							TIteratorBase;

	typedef TBaseKeyIterator<typename PairSetType::TConstKeyIterator,const KeyType,const ValueType>				TConstKeyIteratorBase;
	typedef TBaseKeyIterator<typename PairSetType::TKeyIterator,KeyType,ValueType>								TKeyIteratorBase;

	/** A set of the key-value pairs in the map. */
	PairSetType Pairs;

public:

	/** Map iterator. */
	class TIterator : public TIteratorBase
	{
	public:

		/** Initialization constructor. */
		TIterator(TMapBase& InMap,UBOOL bInRequiresRehashOnRemoval = FALSE,INT StartIndex = 0) 
		:	TIteratorBase(InMap,StartIndex)
		,	Map(InMap)
		,	bElementsHaveBeenRemoved(FALSE)
		,	bRequiresRehashOnRemoval(bInRequiresRehashOnRemoval)
		{}

		/** Destructor. */
		~TIterator()
		{
			// the pair storage needs its hash built again after any removal
			if(bElementsHaveBeenRemoved)
			{
				Map.Pairs.Relax();
			}
		}

		/** Removes the current pair from the map. */
		void RemoveCurrent()
		{
			TIteratorBase::PairIt.RemoveCurrent();
			bElementsHaveBeenRemoved = TRUE;
		}

	private:
		TMapBase& Map;
		UBOOL bElementsHaveBeenRemoved;
		UBOOL bRequiresRehashOnRemoval;
	};

	/** Const map iterator. */
	class TConstIterator : public TConstIteratorBase
	{
	public:
		TConstIterator(const TMapBase& InMap,INT StartIndex = 0)
		:	TConstIteratorBase(InMap,StartIndex)
		{}
	};

	/** Iterates over values associated with a specified key in a const map. */
	class TConstKeyIterator : public TConstKeyIteratorBase
	{
	public:
		TConstKeyIterator(const TMapBase& InMap,KeyInitType InKey)
		:	TConstKeyIteratorBase(typename PairSetType::TConstKeyIterator(InMap.Pairs,InKey))
		{}
	};

	/** Iterates over values associated with a specified key in a map. */
	class TKeyIterator : public TKeyIteratorBase
	{
	public:
		TKeyIterator(TMapBase& InMap,KeyInitType InKey)
		:	TKeyIteratorBase(typename PairSetType::TKeyIterator(InMap.Pairs,InKey))
		{}

		/** Removes the current key-value pair from the map. */
		void RemoveCurrent()
		{
			TKeyIteratorBase::SetIt.RemoveCurrent();
		}
	};
};

/** The base type of sortable maps. */
template<typename KeyType,typename ValueType,UBOOL bInAllowDuplicateKeys>
class TSortableMapBase : public TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>
{
public:

	/** Default constructor. */
	TSortableMapBase() {}

	/** Copy constructor. */
	TSortableMapBase(const TSortableMapBase& InCopy)
	:	TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>(InCopy)
	{}

	/** Assignment operator. */
	TSortableMapBase& operator=( const TSortableMapBase& Other )
	{
		TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::operator=( Other );
		return *this;
	}

	/**
	 * Sorts the pairs array using each pair's Key as the sort criteria, then rebuilds the map's hash.
	 * Invoked using "MyMapVar.KeySort<COMPARE_CONSTREF_CLASS(KeyType,Filename)>();"
	 */
	template<typename CompareClass>
	void KeySort()
	{
		TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::Pairs.Sort<KeyComparisonClass<CompareClass> >();
	}

	/**
	 * Sorts the pairs array using each pair's Value as the sort criteria, then rebuilds the map's hash.
	 * Invoked using "MyMapVar.ValueSort<COMPARE_CONSTREF_CLASS(ValueType,Filename)>();"
	 */
	template<typename CompareClass>
	void ValueSort()
	{
		TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::Pairs.Sort<ValueComparisonClass<CompareClass> >();
	}

private:

	/** Extracts the pair's key from the map's pair structure and passes it to the user provided comparison class. */
	template<typename CompareClass>
	class KeyComparisonClass
	{
	public:
		static INT Compare(
			const typename TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::FPair& A,
			const typename TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::FPair& B
			)
		{
			return CompareClass::Compare(A.Key,B.Key);
		}
	};

	/** Extracts the pair's value from the map's pair structure and passes it to the user provided comparison class. */
	template<typename CompareClass>
	class ValueComparisonClass
	{
	public:
		static INT Compare(
			const typename TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::FPair& A,
			const typename TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::FPair& B
			)
		{
			return CompareClass::Compare(A.Value, B.Value);
		}
	};
};

/** A TMapBase specialization that only allows a single value associated with each key.*/
template<typename KeyType,typename ValueType>
class TMap : public TSortableMapBase<KeyType,ValueType,FALSE>
{
public:

	typedef TSortableMapBase<KeyType,ValueType,FALSE> Super;
	typedef typename Super::KeyInitType KeyInitType;

	/** Default constructor. */
	TMap() {}

	/** Copy constructor. */
	TMap(const TMap& InCopy)
	:	TSortableMapBase<KeyType,ValueType,FALSE>(InCopy)
	{}

	/** Assignment operator. */
	TMap& operator=( const TMap& Other )
	{
		TSortableMapBase<KeyType,ValueType,FALSE>::operator=( Other );
		return *this;
	}

	/**
	 * Removes the pair with the specified key and copies the value that was removed to the ref parameter
	 * @param Key - the key to search for
	 * @param OutRemovedValue - if found, the value that was removed (not modified if the key was not found)
	 * @return whether or not the key was found
	 */
	UBOOL RemoveAndCopyValue(KeyInitType Key,ValueType& OutRemovedValue)
	{
		const FSetElementId PairId = Super::Pairs.FindId(Key);
		if(PairId.IsValidId())
		{
			OutRemovedValue = Super::Pairs(PairId).Value;
			Super::Pairs.Remove(PairId);
			return TRUE;
		}
		else
		{
			return FALSE;
		}
	}
};

/** A TMapBase specialization that allows multiple values to be associated with each key. */
template<typename KeyType,typename ValueType>
class TMultiMap : public TSortableMapBase<KeyType,ValueType,TRUE>
{
public:

	typedef TSortableMapBase<KeyType,ValueType,TRUE> Super;
	typedef typename Super::KeyInitType KeyInitType;
	typedef typename Super::ValueInitType ValueInitType;

	/** Default constructor. */
	TMultiMap() {}

	/** Copy constructor. */
	TMultiMap(const TMultiMap& InCopy)
	:	TSortableMapBase<KeyType,ValueType,TRUE>(InCopy)
	{}

	/** Assignment operator. */
	TMultiMap& operator=(const TMultiMap& Other)
	{
		TSortableMapBase<KeyType,ValueType,TRUE>::operator=( Other );
		return *this;
	}

	/**
	 * Finds all values associated with the specified key.
	 * @param Key - The key to find associated values for.
	 * @param OutValues - Upon return, contains the values associated with the key.
	 * @param bMaintainOrder - TRUE if the Values array should be in the same order as the map's pairs.
	 */
	void MultiFind(KeyInitType Key,TArray<ValueType>& OutValues,UBOOL bMaintainOrder = FALSE) const
	{
		for(typename Super::PairSetType::TConstKeyIterator It(Super::Pairs,Key);It;++It)
		{
			new(OutValues) ValueType(It->Value);
		}

		if(bMaintainOrder)
		{
			// Create an array with the values in reverse enumerated order; i.e. the order they were inserted in the map.
			TArray<ValueType> OrderedValues;
			OrderedValues.Empty(OutValues.Num());
			for(INT Index = OutValues.Num() - 1;Index >= 0;Index--)
			{
				new(OrderedValues) ValueType(OutValues(Index));
			}

			// Swap the ordered array into the output array.
			Exchange(OrderedValues,OutValues);
		}
	}

	/**
	 * Adds a key-value association to the map.  The association doesn't replace any of the key's existing associations.
	 * @param InKey - The key to associate.
	 * @param InValue - The value to associate.
	 * @return A reference to the value as stored in the map; the reference is only valid until the next change to any key in the map.
	 */
	ValueType& Add(KeyInitType InKey,ValueInitType InValue)
	{
		const FSetElementId PairId = Super::Pairs.Add(typename Super::FPairInitializer(InKey,InValue));
		return Super::Pairs(PairId).Value;
	}

	/**
	 * Adds a key-value association to the map.  The association doesn't replace any of the key's existing associations.
	 * However, if both the key and value match an existing association in the map, no new association is made and the existing association's
	 * value is returned.
	 * @param InKey - The key to associate.
	 * @param InValue - The value to associate.
	 * @return A reference to the value as stored in the map; the reference is only valid until the next change to any key in the map.
	 */
	ValueType& AddUnique(KeyInitType InKey,ValueInitType InValue)
	{
		// Check for an existing association between the same key and value.
		for(typename Super::PairSetType::TKeyIterator It(Super::Pairs,InKey);It;++It)
		{
			if(It->Value == InValue)
			{
				return It->Value;
			}
		}

		// If there's no existing association with the same key and value, create one.
		return Add(InKey,InValue);
	}

	/**
	 * Removes associations between the specified key and value from the map.
	 * @param InKey - The key part of the pair to remove.
	 * @param InValue - The value part of the pair to remove.
	 * @return The number of associations removed.
	 */
	INT RemovePair(KeyInitType InKey,ValueInitType InValue)
	{
		// Iterate over pairs with a matching key.
		INT NumRemovedPairs = 0;
		for(typename Super::PairSetType::TKeyIterator It(Super::Pairs,InKey);It;++It)
		{
			// If this pair has a matching value as well, remove it.
			if(It->Value == InValue)
			{
				It.RemoveCurrent();
				++NumRemovedPairs;
			}
		}
		return NumRemovedPairs;
	}

	/**
	 * Finds an association between a specified key and value.
	 * @param Key - The key to find.
	 * @param Value - The value to find.
	 * @return If the map contains a matching association, a pointer to the value in the map is returned.  Otherwise NULL is returned.
	 *			The pointer is only valid as long as the map isn't changed.
	 */
	ValueType* FindPair(KeyInitType Key,ValueInitType Value)
	{
		// Iterate over pairs with a matching key.
		for(typename Super::PairSetType::TKeyIterator It(Super::Pairs,Key);It;++It)
		{
			// If the pair's value matches, return a pointer to it.
			if(It->Value == Value)
			{
				return &It->Value;
			}
		}

		return NULL;
	}

	/** Returns the number of values within this map associated with the specified key */
	INT Num(KeyInitType Key) const
	{
		// Iterate over pairs with a matching key.
		INT NumMatchingPairs = 0;
		for(typename Super::PairSetType::TConstKeyIterator It(Super::Pairs,Key);It;++It)
		{
			++NumMatchingPairs;
		}
		return NumMatchingPairs;
	}

	// Since we implement an overloaded Num() function in TMultiMap, we need to reimplement TMapBase::Num to make it visible.
	INT Num() const
	{
		return Super::Num();
	}
};

/**
 * This specialized set designed to be used in place of a TArray in cases where fast lookup is required. It presents a minimal
 * TArray-style interface and provides access to the indices of the underlying Pairs array in a protected fashion, so that an element (key) can
 * be easily retrieved by providing an index.
 *
 * The value for an element in this map is the index into the Pairs array for the corresponding key.
 */
template<typename ElementType>
class TLookupMap : public TMapBase<ElementType,INT,TRUE>
{
public:

	typedef TMapBase<ElementType,INT,TRUE> Super;
	typedef typename TContainerTraits<ElementType>::ConstInitType ElementInitType;

	/** Default constructor. */
	TLookupMap() {}

	/** Copy constructor. */
	TLookupMap(const TLookupMap& InCopy)
	:	Super(InCopy)
	,	UniqueElements(InCopy.UniqueElements)
	{}

	/** Assignment operator. */
	TLookupMap& operator=(const TLookupMap& Other)
	{
		Super::operator=(Other);
		UniqueElements = Other.UniqueElements;
		return *this;
	}

	/**
	 * Adds a new element to the map.  If the element already exists, do not add it again.
	 *
	 * @param	InElement			the element to add.
	 * @param	bAllowDuplicates	specify TRUE to allow the element to be inserted even if that element
	 *								already exists at a different location in the array.
	 *
	 * @return	the index [into the Pairs array] where the element was inserted, or the location
	 *			of any previously existing values.
	 */
	INT AddItem(ElementInitType Element,UBOOL bAllowDuplicates=FALSE )
	{
		INT Result = INDEX_NONE;

		// If desired, check that the element isn't in the map yet.
		INT* CurrentIndex = NULL;
		if(!bAllowDuplicates)
		{
			CurrentIndex = Find(Element);
		}

		if(CurrentIndex != NULL)
		{
			// The element is already in the map; return the existing index
			Result = *CurrentIndex;
		}
		else
		{
			// Append the element to the array of unique elements.
			Result = UniqueElements.AddItem(Element);

			// Add the element's index to the map.
			Super::Pairs.Add(typename Super::FPairInitializer(Element,Result));
		}

		return Result;
	}
	INT AddItemEx( const ElementType& Element, UBOOL bAllowDuplicates=FALSE )
	{
		INT Result = INDEX_NONE;

		// If desired, check that the element isn't in the map yet.
		INT* CurrentIndex = NULL;
		if(!bAllowDuplicates)
		{
			CurrentIndex = Find(Element);
		}

		if(CurrentIndex != NULL)
		{
			// The element is already in the map; return the existing index
			Result = *CurrentIndex;
		}
		else
		{
			// Append the element to the array of unique elements.
			Result = UniqueElements.AddItem(Element);

			// Add the element's index to the map.
			Super::Pairs.Add(typename Super::FPairInitializer(Element,Result));
		}

		return Result;
	}

	/**
	 * Removes an element at a specified index from the map.
	 *
	 * @param	IndexToRemove	the index of the element that should be removed
	 *
	 * @return	TRUE if the element was successfully removed.
	 */
	UBOOL Remove( INT IndexToRemove )
	{
		if ( UniqueElements.IsValidIndex(IndexToRemove) )
		{
			RemoveItem(UniqueElements(IndexToRemove));

			return TRUE;
		}

		return FALSE;
	}

	/**
	 * Removes an element from the map.
	 *
	 * @param	InKey	the element that should be removed
	 *
	 * @return	the number of elements that were removed.
	 */
	INT RemoveItem(ElementInitType Element)
	{
		INT NumElementsRemoved = 0;
		for(typename Super::TKeyIterator It(*this,Element);It;++It)
		{
			const INT IndexToRemove = It.Value();

			// Remove each matching element from the unique elements array and the index map.
			UniqueElements.Remove(IndexToRemove);
			It.RemoveCurrent();

			// after removal of the element, all pairs which occur in the array AFTER the
			// the element removed no longer have the correct value for the Pair.Value
			SynchronizeIndexValues(IndexToRemove);

			++NumElementsRemoved;
		}
		return NumElementsRemoved;
	}

	/* === TArray interface === */
	/**
	 * Retrieve the element (key) at the specified index
	 */
	ElementType& GetItem( INT ElementIndex )
	{
		checkSlow(IsValidIndex(ElementIndex));
		return UniqueElements(ElementIndex);
	}
	const ElementType& GetItem( INT ElementIndex ) const
	{
		checkSlow(IsValidIndex(ElementIndex));
		return UniqueElements(ElementIndex);
	}
	ElementType& operator()( INT ElementIndex )
	{
		checkSlow(IsValidIndex(ElementIndex));
		return UniqueElements(ElementIndex);
	}
	const ElementType& operator()( INT ElementIndex ) const
	{
		checkSlow(IsValidIndex(ElementIndex));
		return UniqueElements(ElementIndex);
	}
	UBOOL IsValidIndex( INT ElementIndex ) const
	{
		return UniqueElements.IsValidIndex(ElementIndex);
	}

	const TArray<ElementType>& GetUniqueElements() const
	{
		return UniqueElements;
	}

	/** Replaces the elements in this lookup map with the items from the specified array.  The TArray must be of the same type as this lookup map */
	TLookupMap& operator=(const TArray<ElementType>& Other)
	{
		Empty(Other.Num());
		for(INT Index = 0;Index < Other.Num();Index++)
		{
			AddItem(Other(Index));
		}
		return *this;
	}
	/** Appends the specified array to this lookup map.  The TArray must be of the same type as this lookup map */
	TLookupMap& operator+=(const TArray<ElementType>& Other)
	{
		for(INT Index = 0;Index < Other.Num();Index++)
		{
			AddItem(Other(Index));
		}
		return *this;
	}
	
private:

	TArray<ElementType> UniqueElements;

	/**
	 * Makes sure that the Value member for each element in the Pairs array is the index of that
	 * element in the Pairs array.
	 *
	 * @param	StartIndex	the index to begin checking.  If not specified, synchronizes the entire array.
	 */
	void SynchronizeIndexValues(INT StartIndex = 0)
	{
		for(INT ElementIndex = StartIndex;ElementIndex < UniqueElements.Num();ElementIndex++)
		{
			INT* OldElementIndex = Find(UniqueElements(ElementIndex));
			check(OldElementIndex);
			*OldElementIndex = ElementIndex;
		}
	}
};

// This function must be defined outside of the TMultiMap declaration because it uses TLookupMap, which uses TMultiMap.
template<typename KeyType,typename ValueType,UBOOL bInAllowDuplicateKeys>
INT TMapBase<KeyType,ValueType,bInAllowDuplicateKeys>::GetKeys(TLookupMap<KeyType>& OutKeys) const
{
	for(typename PairSetType::TConstIterator It(Pairs);It;++It)
	{
		OutKeys.AddItemEx(It->Key);
	}
	return OutKeys.Num();
}

#include "DynamicMap.h"

#endif
