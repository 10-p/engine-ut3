/*=============================================================================
	DynamicMap.h: TDynamicMap, a map optimized for adding and removing values.
	Epic's, from the main line of March 2007: the main line dropped it later,
	the UT3 branch kept it and retail script mirrors it in native classes
	(Object.DynamicMap_Mirror).
=============================================================================*/

#ifndef __DYNAMICMAP_H__
#define __DYNAMICMAP_H__


/**
 * A mapping from keys to values.  Like TMap, but optimized for dynamically
 * adding and removing values at the cost of a little additional memory
 * overhead.
 */
template<class KeyType,class ValueType> class TDynamicMap
{
protected:
	struct FPair
	{
		KeyType		Key;
		ValueType	Value;
		UBOOL		Free;
		FPair*		HashNext;

		FPair(typename TContainerTraits<KeyType>::ConstInitType InKey,typename TContainerTraits<ValueType>::ConstInitType InValue):
			Key(InKey),
			Value(InValue),
			Free(FALSE),
			HashNext(NULL)
		{}
		FPair():
		HashNext(NULL)
		{}
		friend FArchive& operator<<(FArchive& Ar,FPair& Pair)
		{
			return Ar << Pair.Key << Pair.Value;
		}
	};
	FPair**					Hash;
	INT						HashSize;
	INT						Count;
	TIndirectArray<FPair>	Pairs;
	FPair*					FreePairs;
	UBOOL AllocHash( UBOOL bRehashPairs=FALSE )
	{
		INT	NewHashSize = 1 << appCeilLogTwo(Pairs.Num() / 8 + 8);
		if(NewHashSize != HashSize || !Hash || bRehashPairs)
		{
			Count = 0;
	
			delete [] Hash;
			HashSize = NewHashSize;
			Hash = new FPair*[HashSize];
				
			appMemzero(Hash,sizeof(FPair*) * HashSize);

			for(INT PairIndex = 0;PairIndex < Pairs.Num();PairIndex++)
			{
				FPair& Pair = Pairs(PairIndex);
				if(!Pair.Free)
				{
					INT	HashIndex = (GetTypeHash(Pair.Key) & (HashSize - 1));
					Pair.HashNext = Hash[HashIndex];
					Hash[HashIndex] = &Pair;
					Count++;
				}
			}

			return TRUE;
		}
		else
		{
			return FALSE;
		}
	}
	ValueType& Add(typename TContainerTraits<KeyType>::ConstInitType InKey,typename TContainerTraits<ValueType>::ConstInitType InValue)
	{
		FPair*	Pair;
		if(FreePairs)
		{
			Pair = FreePairs;
			FreePairs = FreePairs->HashNext;
			Pair->Free = 0;
			Pair->Key = InKey;
			Pair->Value = InValue;
		}
		else
		{
			Pair = new(Pairs)FPair(InKey,InValue);
		}

		if(!AllocHash())
		{
			INT	HashIndex = GetTypeHash(Pair->Key) & (HashSize - 1);
			Pair->HashNext = Hash[HashIndex];
			Hash[HashIndex] = Pair;
			Count++;
		}

		return Pair->Value;
	}
	void RemoveIndex(INT PairIndex)
	{
		if(Hash)
		{
			FPair**	PrevHashNext = &Hash[GetTypeHash(Pairs(PairIndex).Key) & (HashSize - 1)];
			for(FPair* HashPair = *PrevHashNext;HashPair;PrevHashNext = &HashPair->HashNext,HashPair = HashPair->HashNext)
			{
				if(HashPair->Key == Pairs(PairIndex).Key)
				{
					*PrevHashNext = HashPair->HashNext;
					HashPair->HashNext = FreePairs;
					FreePairs = HashPair;
					HashPair->Free = 1;
					HashPair->Value = ValueType();
					Count--;
					break;
				}
			}
		}
	}
public:
	TDynamicMap():
		Hash(NULL),
		HashSize(0),
		Count(0),
		FreePairs(NULL)
	{}
	~TDynamicMap()
	{
		delete [] Hash;
		Hash = NULL;
	}
	INT Num()
	{
		return Count;
	}
	void Shrink()
	{
		FreePairs = NULL;
		for(INT PairIndex = Pairs.Num() - 1;PairIndex >= 0;PairIndex--)
		{
			if(Pairs(PairIndex).Free)
			{
				Pairs.Remove(PairIndex);
			}
		}
	}
	void Empty( INT Slack=0 )
	{
		Pairs.Empty( Slack );
		FreePairs = NULL;
		HashSize = 0;
		delete [] Hash;
		Hash = NULL;
		Count = 0;
	}
	/** 
	* Helper function to return the amount of memory allocated by this container 
	*
	* @return number of bytes allocated by this container
	*/
	DWORD GetAllocatedSize( void ) const
	{
		return( Pairs.GetAllocatedSize() + ( HashSize * sizeof( FPair* ) ) );
	}
	void CountBytes( FArchive& Ar )
	{
		Pairs.CountBytes( Ar );
	}
	ValueType& Set(typename TContainerTraits<KeyType>::ConstInitType InKey,typename TContainerTraits<ValueType>::ConstInitType InValue)
	{
		AllocHash();

		for(FPair* HashPair = Hash[GetTypeHash(InKey) & (HashSize - 1)];HashPair;HashPair = HashPair->HashNext)
		{
			if(HashPair->Key == InKey)
			{
				HashPair->Value = InValue;
				return HashPair->Value;
			}
		}
		return Add(InKey,InValue);
	}
	void Remove(typename TContainerTraits<KeyType>::ConstInitType InKey)
	{
		if(Hash)
		{
			FPair**	PrevHashNext = &Hash[GetTypeHash(InKey) & (HashSize - 1)];
			for(FPair* HashPair = *PrevHashNext;HashPair;PrevHashNext = &HashPair->HashNext,HashPair = HashPair->HashNext)
			{
				if(HashPair->Key == InKey)
				{
					*PrevHashNext = HashPair->HashNext;
					HashPair->HashNext = FreePairs;
					FreePairs = HashPair;
					HashPair->Free = 1;
					HashPair->Value = ValueType();
					Count--;
					break;
				}
			}
		}
	}
	const KeyType* FindKey(const ValueType& Value) const
	{
		for(INT PairIndex = 0;PairIndex < Pairs.Num();PairIndex++)
		{
			if(Pairs(PairIndex).Value == Value)
			{
				return &Pairs(PairIndex).Key;
			}
		}
		return NULL;
	}
	ValueType FindRef(const KeyType& InKey) const
	{
		if(Hash)
		{
			for(FPair* HashPair = Hash[GetTypeHash(InKey) & (HashSize - 1)];HashPair;HashPair = HashPair->HashNext)
			{
				if(HashPair->Key == InKey)
				{
					return HashPair->Value;
				}
			}
		}
		return (ValueType) NULL;
	}
	ValueType* Find(const KeyType& InKey)
	{
		if(Hash)
		{
			for(FPair* HashPair = Hash[GetTypeHash(InKey) & (HashSize - 1)];HashPair;HashPair = HashPair->HashNext)
			{
				if(HashPair->Key == InKey)
				{
					return &HashPair->Value;
				}
			}
		}
		return NULL;
	}
	const ValueType* Find(const KeyType& InKey) const
	{
		if(Hash)
		{
			for(const FPair* HashPair = Hash[GetTypeHash(InKey) & (HashSize - 1)];HashPair;HashPair = HashPair->HashNext)
			{
				if(HashPair->Key == InKey)
				{
					return &HashPair->Value;
				}
			}
		}
		return NULL;
	}
	friend FArchive& operator<<(FArchive& Ar,TDynamicMap& M)
	{
		if(Ar.IsSaving())
		{
			M.Shrink();
		}
		Ar << M.Pairs;
		if( Ar.IsLoading() )
		{
			if( M.Pairs.Num() )
			{
				M.AllocHash();
			}
			else
			{
				delete [] M.Hash;
				M.Hash = NULL;
			}
		}
		return Ar;
	}
	void Dump( FOutputDevice& Ar ) const
	{
		Ar.Logf(TEXT("TDynamicMap: %i items, %i hash slots"),Pairs.Num(),HashSize);
		for(INT HashIndex = 0;HashIndex < HashSize;HashIndex++)
		{
			INT	Depth = 0;
			for(const FPair* HashPair = Hash[HashIndex];HashPair;HashPair = HashPair->HashNext)
			{
				Depth++;
			}
			Ar.Logf(TEXT("\tHash[%i] = %i"),HashIndex,Depth);
		}
	}
	class TIterator
	{
	public:
		TIterator(TDynamicMap& InMap):
			Map(InMap),
			Pairs(InMap.Pairs),
			Index(-1)
		{
			++(*this);
		}
		void operator++()
		{
			do Index++; while(Index < Pairs.Num() && Pairs(Index).Free);
		}
		void RemoveCurrent()
		{
			Map.RemoveIndex(Index--);
		}
		operator UBOOL() const     { return Pairs.IsValidIndex(Index); }
		const KeyType& Key() const { return Pairs(Index).Key; }
		ValueType& Value() const   { return Pairs(Index).Value; }
	private:
		TDynamicMap& Map;
		TIndirectArray<FPair>& Pairs;
		INT Index;
		INT Removed;
	};
	class TConstIterator
	{
	public:
		TConstIterator(const TDynamicMap& InMap):
			Map(InMap),
			Pairs(InMap.Pairs),
			Index(-1)
		{
			++(*this);
		}
		void operator++()
		{
			do Index++; while(Index < Pairs.Num() && Pairs(Index).Free);
		}
		operator UBOOL() const     { return Pairs.IsValidIndex(Index); }
		const KeyType& Key() const       { return Pairs(Index).Key; }
		const ValueType& Value() const   { return Pairs(Index).Value; }
	private:
		const TDynamicMap& Map;
		const TIndirectArray<FPair>& Pairs;
		INT Index;
	};
	friend class TIterator;
	friend class TConstIterator;


	/**
	 * Helper class for sorting the pairs using each pair's Key; forwards calls to Compare to the class provided by the CompareClass parameter.
	 */
	template<class CompareClass>
	class KeyComparisonClass
	{
	public:
		static INT Compare(const FPair* A, const FPair* B)
		{
			if ( A->Free )
			{
				return 1;
			}
			else if ( B->Free )
			{
				return -1;
			}
			return CompareClass::Compare(A->Key, B->Key);
		}
	};


	/**
	 * Helper class for sorting the pairs array using each pair's Value; forwards calls to Compare to the class provided by the CompareClass parameter.
	 */
	template<class CompareClass>
	class ValueComparisonClass
	{
	public:
		static INT Compare( const FPair* A, const FPair* B )
		{
			if ( A->Free )
			{
				return 1;
			}
			else if ( B->Free )
			{
				return -1;
			}
			return CompareClass::Compare(A->Value, B->Value);
		}
	};

	/**
	 * Sorts the pairs array using each pair's Key as the sort criteria, then rebuilds the map's hash.
	 *
	 * Invoked using "MyMapVar.KeySort<COMPARE_CONSTREF_CLASS(KeyType,UniqueSortClassName)>();"
	 */
	template<class CompareClass>
	void KeySort()
	{
		Sort<FPair*, KeyComparisonClass<CompareClass> >( Pairs.GetTypedData(), Pairs.Num() );
		AllocHash(TRUE);
	}


	/**
	 * Sorts the pairs array using each pair's Value as the sort criteria, then rebuilds the map's hash.
	 *
	 * Invoked using "MyMapVar.ValueSort<COMPARE_CONSTREF_CLASS(ValueType,UniqueSortClassName)>();"
	 */
	template<class CompareClass>
	void ValueSort()
	{
		Sort<FPair*, ValueComparisonClass<CompareClass> >( Pairs.GetTypedData(), Pairs.Num() );
		AllocHash(TRUE);
	}
};

#endif
