/*=============================================================================
	MapPairs.h: The key-value pairs of a map, stored the way the UT3 branch
	stores them: an array of pairs in insertion order and a hash of chains
	through it.

	Retail UT3 script mirrors a TMap in native classes as 20 bytes
	(Object.Map_Mirror: Pairs array, Hash, HashNum).  Epic's main line moved
	TMap onto TSet in late 2007, which is larger; this class keeps the main
	line's TMap code and gives it the older storage, behind the part of the
	TSet interface that TMapBase uses.
=============================================================================*/

#ifndef __MAPPAIRS_H__
#define __MAPPAIRS_H__

template<typename ElementType,typename KeyFuncs>
class TMapPairs
{
public:

	typedef typename KeyFuncs::KeyInitType KeyInitType;
	typedef typename KeyFuncs::ElementInitType ElementInitType;

	TMapPairs()
	:	Hash(NULL)
	,	HashCount(0)
	{}

	TMapPairs(const TMapPairs& Copy)
	:	Elements(Copy.Elements)
	,	Hash(NULL)
	,	HashCount(Copy.HashCount)
	{
		Rehash();
	}

	~TMapPairs()
	{
		FreeHash();
		HashCount = 0;
	}

	TMapPairs& operator=(const TMapPairs& Copy)
	{
		if(this != &Copy)
		{
			Elements = Copy.Elements;
			HashCount = Copy.HashCount;
			Rehash();
		}
		return *this;
	}

	/** Removes all elements, leaving room for an expected number of them. */
	void Empty(INT ExpectedNumElements = 0)
	{
		Elements.Empty(ExpectedNumElements);
		FreeHash();
		HashCount = 0;
	}

	/** Gives back the array's slack. */
	void Shrink()
	{
		Elements.Shrink();
	}

	/** Sizes the hash to the number of elements. */
	void Relax()
	{
		while(HashCount > Elements.Num() * 2 + 8)
		{
			HashCount /= 2;
		}
		Rehash();
	}

	INT Num() const
	{
		return Elements.Num();
	}

	DWORD GetAllocatedSize() const
	{
		return Elements.GetAllocatedSize() + (Hash ? HashCount * sizeof(INT) : 0);
	}

	void CountBytes(FArchive& Ar)
	{
		Elements.CountBytes(Ar);
		Ar.CountBytes(HashCount * sizeof(INT),HashCount * sizeof(INT));
	}

	ElementType& operator()(FSetElementId Id)
	{
		return Elements(Id).Value;
	}
	const ElementType& operator()(FSetElementId Id) const
	{
		return Elements(Id).Value;
	}

	/** The element at a place in the order the elements were added. */
	ElementType& GetByIndex(INT Index)
	{
		return Elements(Index).Value;
	}
	const ElementType& GetByIndex(INT Index) const
	{
		return Elements(Index).Value;
	}

	/** Removes the element at a place; the elements after it move down one place. */
	void RemoveByIndex(INT Index)
	{
		Elements.Remove(Index);
		Rehash();
	}

	/**
	 * Adds an element.  Without duplicate keys, an element with the same key is replaced in place.
	 * @return the id of the element; valid until the next removal
	 */
	FSetElementId Add(ElementInitType InElement)
	{
		if(!KeyFuncs::bAllowDuplicateKeys)
		{
			const INT ExistingIndex = FindIndex(KeyFuncs::GetSetKey(InElement));
			if(ExistingIndex != INDEX_NONE)
			{
				ElementType NewValue(InElement);
				Elements(ExistingIndex).Value = NewValue;
				return FSetElementId(ExistingIndex);
			}
		}

		const INT Index = Elements.Num();
		new(Elements) FElement(InElement);

		if(Hash == NULL || HashCount * 2 + 8 < Elements.Num())
		{
			// the first element, or the hash has become too small
			Rehash();
		}
		else
		{
			const INT Bucket = KeyFuncs::GetKeyHash(KeyFuncs::GetSetKey(Elements(Index).Value)) & (HashCount - 1);
			Elements(Index).HashNext = Hash[Bucket];
			Hash[Bucket] = Index;
		}
		return FSetElementId(Index);
	}

	/** Removes an element; the elements after it move down one place. */
	void Remove(FSetElementId Id)
	{
		Elements.Remove(Id);
		Rehash();
	}

	/** Removes every element with the given key. @return the number removed */
	INT RemoveKey(KeyInitType Key)
	{
		INT NumRemoved = 0;
		for(INT Index = Elements.Num() - 1;Index >= 0;Index--)
		{
			if(KeyFuncs::Matches(KeyFuncs::GetSetKey(Elements(Index).Value),Key))
			{
				Elements.Remove(Index);
				NumRemoved++;
				if(!KeyFuncs::bAllowDuplicateKeys)
				{
					break;
				}
			}
		}
		if(NumRemoved)
		{
			Relax();
		}
		return NumRemoved;
	}

	FSetElementId FindId(KeyInitType Key) const
	{
		return FSetElementId(FindIndex(Key));
	}

	ElementType* Find(KeyInitType Key)
	{
		const INT Index = FindIndex(Key);
		return Index != INDEX_NONE ? &Elements(Index).Value : NULL;
	}
	const ElementType* Find(KeyInitType Key) const
	{
		const INT Index = FindIndex(Key);
		return Index != INDEX_NONE ? &Elements(Index).Value : NULL;
	}

	UBOOL Contains(KeyInitType Key) const
	{
		return FindIndex(Key) != INDEX_NONE;
	}

	/** Sorts the elements; CompareClass::Compare takes two elements. */
	template<typename CompareClass>
	void Sort()
	{
		::Sort<FElement,ElementCompareClass<CompareClass> >((FElement*)Elements.GetData(),Elements.Num());
		Rehash();
	}

	friend FArchive& operator<<(FArchive& Ar,TMapPairs& Set)
	{
		Ar << Set.Elements;
		if(Ar.IsLoading())
		{
			Set.HashCount = 0;
			Set.Rehash();
		}
		return Ar;
	}

	void Dump(FOutputDevice& Ar)
	{
		ConditionalRehash();
		Ar.Logf( TEXT("TMapPairs: %i elements, %i hash slots"), Elements.Num(), HashCount );
		for(INT HashIndex = 0;Hash && HashIndex < HashCount;HashIndex++)
		{
			INT NumElementsInBucket = 0;
			for(INT Index = Hash[HashIndex];Index != INDEX_NONE;Index = Elements(Index).HashNext)
			{
				NumElementsInBucket++;
			}
			Ar.Logf(TEXT("   Hash[%i] = %i"),HashIndex,NumElementsInBucket);
		}
	}

	// Legacy comparison: the same elements, added in the same order.
	friend UBOOL LegacyCompareEqual(const TMapPairs& A,const TMapPairs& B)
	{
		if(A.Elements.Num() != B.Elements.Num())
		{
			return FALSE;
		}
		for(INT Index = 0;Index < A.Elements.Num();Index++)
		{
			if(!(A.Elements(Index).Value == B.Elements(Index).Value))
			{
				return FALSE;
			}
		}
		return TRUE;
	}
	friend UBOOL LegacyCompareNotEqual(const TMapPairs& A,const TMapPairs& B)
	{
		return !LegacyCompareEqual(A,B);
	}

private:

	/** An element and its link in a hash chain. */
	class FElement
	{
	public:
		ElementType Value;
		INT HashNext;

		FElement()
		:	HashNext(INDEX_NONE)
		{}
		FElement(ElementInitType InValue)
		:	Value(InValue)
		,	HashNext(INDEX_NONE)
		{}

		friend FArchive& operator<<(FArchive& Ar,FElement& Element)
		{
			return Ar << Element.Value;
		}
	};

	template<typename CompareClass>
	class ElementCompareClass
	{
	public:
		static INT Compare(const FElement& A,const FElement& B)
		{
			return CompareClass::Compare(A.Value,B.Value);
		}
	};

	/** The elements, in the order they were added.  Layout: Object.Map_Mirror in retail script. */
	TArray<FElement> Elements;

	/**
	 * Head of the chain of each bucket.  NULL for an empty set, and while an iterator is removing elements:
	 * the hash is then built again by Relax() or by the next lookup.
	 */
	mutable INT* Hash;

	/** Number of buckets, a power of two, or 0. */
	mutable INT HashCount;

	void FreeHash() const
	{
		if(Hash != NULL)
		{
			appFree(Hash);
			Hash = NULL;
		}
	}

	/** Builds the hash.  A chain runs from the element added last to the one added first. */
	void Rehash() const
	{
		FreeHash();
		if(Elements.Num() == 0)
		{
			return;
		}
		if(HashCount < 8)
		{
			HashCount = 8;
		}
		while(HashCount * 2 + 8 < Elements.Num())
		{
			HashCount *= 2;
		}
		Hash = (INT*)appMalloc(HashCount * sizeof(INT));
		for(INT Bucket = 0;Bucket < HashCount;Bucket++)
		{
			Hash[Bucket] = INDEX_NONE;
		}
		TArray<FElement>& MutableElements = const_cast<TArray<FElement>&>(Elements);
		for(INT Index = 0;Index < Elements.Num();Index++)
		{
			const INT Bucket = KeyFuncs::GetKeyHash(KeyFuncs::GetSetKey(Elements(Index).Value)) & (HashCount - 1);
			MutableElements(Index).HashNext = Hash[Bucket];
			Hash[Bucket] = Index;
		}
	}

	void ConditionalRehash() const
	{
		if(Hash == NULL && Elements.Num() > 0)
		{
			Rehash();
		}
	}

	/** First element of the bucket a key hashes to, INDEX_NONE for an empty set. */
	INT FirstInBucket(KeyInitType Key) const
	{
		ConditionalRehash();
		return Hash ? Hash[KeyFuncs::GetKeyHash(Key) & (HashCount - 1)] : INDEX_NONE;
	}

	/** The element with a key that was added last. */
	INT FindIndex(KeyInitType Key) const
	{
		for(INT Index = FirstInBucket(Key);Index != INDEX_NONE;Index = Elements(Index).HashNext)
		{
			if(KeyFuncs::Matches(KeyFuncs::GetSetKey(Elements(Index).Value),Key))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	/** The base of the iterators over all elements, in the order they were added. */
	template<typename SetType,typename ItElementType>
	class TBaseIterator
	{
	public:
		TBaseIterator(SetType& InSet,INT StartIndex = 0)
		:	Set(InSet)
		,	Index(StartIndex)
		{}
		TBaseIterator& operator++()
		{
			++Index;
			return *this;
		}
		operator UBOOL() const
		{
			return Index >= 0 && Index < Set.Elements.Num();
		}
		ItElementType* operator->() const
		{
			return &Set.Elements(Index).Value;
		}
		ItElementType& operator*() const
		{
			return Set.Elements(Index).Value;
		}
		FSetElementId GetId() const
		{
			return FSetElementId(Index);
		}
	protected:
		SetType& Set;
		INT Index;
	};

	/** The base of the iterators over the elements with one key, from the one added last to the first. */
	template<typename SetType,typename ItElementType>
	class TBaseKeyIterator
	{
	public:
		TBaseKeyIterator(SetType& InSet,KeyInitType InKey)
		:	Set(InSet)
		,	Key(InKey)
		,	Index(INDEX_NONE)
		,	NextIndex(INDEX_NONE)
		,	bRemoved(FALSE)
		{
			SkipTo(Set.FirstInBucket(Key));
		}
		TBaseKeyIterator& operator++()
		{
			SkipTo(NextIndex);
			return *this;
		}
		operator UBOOL() const
		{
			return bRemoved || Index != INDEX_NONE;
		}
		ItElementType* operator->() const
		{
			return &Set.Elements(Index).Value;
		}
		ItElementType& operator*() const
		{
			return Set.Elements(Index).Value;
		}
	protected:
		SetType& Set;
		KeyInitType Key;
		INT Index;
		INT NextIndex;
		UBOOL bRemoved;

		/** Moves to the first element with the key at or after a place in the chain. */
		void SkipTo(INT StartIndex)
		{
			bRemoved = FALSE;
			Index = StartIndex;
			while(Index != INDEX_NONE && !KeyFuncs::Matches(KeyFuncs::GetSetKey(Set.Elements(Index).Value),Key))
			{
				Index = Set.Elements(Index).HashNext;
			}
			NextIndex = Index != INDEX_NONE ? Set.Elements(Index).HashNext : INDEX_NONE;
		}
	};

public:

	class TConstIterator : public TBaseIterator<const TMapPairs,const ElementType>
	{
	public:
		TConstIterator(const TMapPairs& InSet,INT StartIndex = 0)
		:	TBaseIterator<const TMapPairs,const ElementType>(InSet,StartIndex)
		{}
	};

	class TIterator : public TBaseIterator<TMapPairs,ElementType>
	{
	public:
		TIterator(TMapPairs& InSet,INT StartIndex = 0)
		:	TBaseIterator<TMapPairs,ElementType>(InSet,StartIndex)
		{}

		/** Removes the current element.  Whoever iterates calls Relax() when done (TMapBase::TIterator does). */
		void RemoveCurrent()
		{
			this->Set.Elements.Remove(this->Index--);
			this->Set.FreeHash();
		}
	};

	class TConstKeyIterator : public TBaseKeyIterator<const TMapPairs,const ElementType>
	{
	public:
		TConstKeyIterator(const TMapPairs& InSet,KeyInitType InKey)
		:	TBaseKeyIterator<const TMapPairs,const ElementType>(InSet,InKey)
		{}
	};

	class TKeyIterator : public TBaseKeyIterator<TMapPairs,ElementType>
	{
	public:
		TKeyIterator(TMapPairs& InSet,KeyInitType InKey)
		:	TBaseKeyIterator<TMapPairs,ElementType>(InSet,InKey)
		{}

		/**
		 * Removes the current element.  The rest of the chain comes before it in the array, so the places
		 * of the elements still to visit do not change.
		 */
		void RemoveCurrent()
		{
			this->Set.Elements.Remove(this->Index);
			this->Set.Rehash();
			this->Index = INDEX_NONE;
			this->bRemoved = TRUE;
		}
	};
};

#endif
