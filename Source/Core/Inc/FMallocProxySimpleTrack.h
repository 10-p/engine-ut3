/*=============================================================================
	FMallocProxySimpleTrack.h: Simple named-section tracking for allocations.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "TrackAllocSections.h"

class FMallocProxySimpleTrack : public FMalloc
{
public:

	const static UINT MAX_MEM_ENTRIES = 300;
	const static UINT MAX_SECTION_SIZE = 64;

	struct FSimpleAlloc
	{
		TCHAR Section[MAX_SECTION_SIZE];
		UINT Size;
		UINT Num;
	};
	IMPLEMENT_COMPARE_CONSTREF(FSimpleAlloc,FMallocProxySimpleTrack,{ return appStrnicmp(A.Section,B.Section,ARRAY_COUNT(A.Section)) >= 0 ? 1 : -1; })


	struct FSimpleAllocOverTime
	{
		TCHAR Section[MAX_SECTION_SIZE];
		TArray<UINT> Sizes;
		TArray<UINT> Nums;

		FSimpleAllocOverTime()
		{
			appMemzero(&Section, sizeof(TCHAR)*MAX_SECTION_SIZE);
			Sizes.Reserve( MAX_MEM_ENTRIES * 2 );
			Nums.Reserve( MAX_MEM_ENTRIES * 2 );
		}
	};
	IMPLEMENT_COMPARE_CONSTREF(FSimpleAllocOverTime,FMallocProxySimpleTrack,{ return appStrnicmp(A.Section,B.Section,ARRAY_COUNT(A.Section)) >= 0 ? 1 : -1; })



	/** Allocator we are actually passing requests to. */
	FMalloc*							UsedMalloc;
	/** Map from allocation pointer to size.			*/
	TMap<PTRINT,FSimpleAlloc>	AllocToSizeMap;
	/** Total size of current allocations in bytes.				*/
	SIZE_T								TotalAllocSize;
	/** Number of allocations.									*/
	SIZE_T								NumAllocs;
	/** Used to avoid re-entrancy (i.e. when doing map allocations) */
	UBOOL								bIsTracking;

	TArray<FSimpleAllocOverTime> AllocationsOverTime;

	FMallocProxySimpleTrack(FMalloc* InMalloc)
		:	UsedMalloc( InMalloc )
	{
		TotalAllocSize = 0;
		NumAllocs = 0;
		bIsTracking = FALSE;

		AllocationsOverTime.Reserve( MAX_MEM_ENTRIES );
	}

	/** Create the synch object if we are tracking allocations */
	virtual ~FMallocProxySimpleTrack(void)
	{
	}

	void* Malloc( DWORD Size, DWORD Alignment )
	{
		void* Pointer = UsedMalloc->Malloc(Size, Alignment);
		AddAllocation( Pointer, Size, GAllocSectionState.GetCurrentSectionName() );
		return Pointer;
	}
	void* Realloc( void* Ptr, DWORD NewSize, DWORD Alignment )
	{
		RemoveAllocation( Ptr );
		void* Pointer = UsedMalloc->Realloc(Ptr, NewSize, Alignment);
		AddAllocation( Pointer, NewSize, GAllocSectionState.GetCurrentSectionName() );
		return Pointer;
	}
	void Free( void* Ptr )
	{
		RemoveAllocation( Ptr );
		UsedMalloc->Free(Ptr);
	}
	void* PhysicalAlloc( DWORD Size, ECacheBehaviour InCacheBehaviour )
	{
		void* Pointer = UsedMalloc->PhysicalAlloc(Size, InCacheBehaviour);
		AddAllocation( Pointer, Size, GAllocSectionState.GetCurrentSectionName() );
		return Pointer;
	}
	void PhysicalFree( void* Ptr )
	{
		RemoveAllocation( Ptr );
		UsedMalloc->PhysicalFree(Ptr);
	}

	void GetAllocationInfo( SIZE_T& Virtual, SIZE_T& Physical )
	{
		UsedMalloc->GetAllocationInfo( Virtual, Physical );
	}

	/**
	 * Add allocation to keep track of.
	 *
	 * @param	Pointer		Allocation
	 * @param	Size		Allocation size in bytes
	 */
	void AddAllocation( void* Pointer, SIZE_T Size, const TCHAR* Section )
	{
		if(!GExitPurge && !bIsTracking)
		{
			bIsTracking = TRUE;

			NumAllocs++;
			TotalAllocSize += Size;

			FSimpleAlloc Alloc;
			appMemzero(&Alloc, sizeof(FSimpleAlloc));
			appStrncpy(Alloc.Section, Section, ARRAY_COUNT(Alloc.Section));
			Alloc.Size = Size;
			Alloc.Num = 1;

			AllocToSizeMap.Set( (PTRINT) Pointer, Alloc );

			bIsTracking = FALSE;
		}
	}
	
	/**
	 * Remove allocation from list to track.
	 *
	 * @param	Pointer		Allocation
	 */
	void RemoveAllocation( void* Pointer )
	{
		if(!GExitPurge && !bIsTracking)
		{
			if(Pointer)
			{
				bIsTracking = TRUE;

				NumAllocs--;
				FSimpleAlloc* AllocPtr = AllocToSizeMap.Find( (PTRINT) Pointer );
				check(AllocPtr);
				TotalAllocSize -= AllocPtr->Size;
				AllocToSizeMap.Remove( (PTRINT) Pointer );

				bIsTracking = FALSE;
			}
		}
	}

	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar )
	{
		if( ParseCommand(&Cmd,TEXT("DUMPALLOCS")) )
		{
			Ar.Logf(TEXT("DUMPALLOCS"));

			bIsTracking = TRUE;
			// we need to scope the below so all the stack allocations are deleted when we leave this scope
			{
				// Group allocations by file/line
				TArray<FSimpleAlloc> GroupedAllocs;

				// Iterate over all allocations
				for ( TMap<PTRINT,FSimpleAlloc>::TIterator AllocIt(AllocToSizeMap); AllocIt; ++AllocIt )
				{
					FSimpleAlloc Alloc = AllocIt.Value();

					// See if we have this location already.
					INT EntryIndex = INDEX_NONE;
					for(INT i=0; i<GroupedAllocs.Num(); i++)
					{
						if((appStrncmp(GroupedAllocs(i).Section, Alloc.Section, MAX_SECTION_SIZE) == 0))
						{
							EntryIndex = i;
							break;
						}
					}

					// If we found it - update size
					if(EntryIndex != INDEX_NONE)
					{
						FSimpleAlloc& FoundAlloc = GroupedAllocs(EntryIndex);
						FoundAlloc.Size += Alloc.Size;
						FoundAlloc.Num++;
					}
					// If we didn't add to array.
					else
					{
						GroupedAllocs.AddItem(Alloc);
					}
				}

				// always add the current Mem of the system to the list
				FSimpleAlloc AllocVM;
				appMemzero(&AllocVM, sizeof(FSimpleAlloc));

				appStrncpy(AllocVM.Section, TEXT("VirtualMemory"), 14);

				SIZE_T VirtualAllocationSize	= 0;
				SIZE_T PhysicalAllocationSize	= 0;
				GMalloc->GetAllocationInfo( VirtualAllocationSize, PhysicalAllocationSize );

#if PS3
				AllocVM.Size = PhysicalAllocationSize;
#else
				AllocVM.Size = VirtualAllocationSize;
#endif

				AllocVM.Num = 1;
				GroupedAllocs.AddItem( AllocVM );


#if PS3
				FSimpleAlloc AllocGPU;
				appMemzero(&AllocGPU, sizeof(FSimpleAlloc));

				DWORD FreeMem, TotalMem, FreeGPU, TotalGPU, FreeHost, TotalHost;
				appPS3GetFreeMemoryByRegion(FreeMem, TotalMem, FreeGPU, TotalGPU, FreeHost, TotalHost);

				appStrncpy(AllocGPU.Section, TEXT("GPUMem"), 7);

				AllocGPU.Size = PhysicalAllocationSize - FreeGPU;
				AllocGPU.Num = 1;
				GroupedAllocs.AddItem( AllocGPU );
#endif


				// sort if desired
				const UBOOL bAlphaSort = ParseParam( Cmd, TEXT("ALPHASORT") );
				if( bAlphaSort )
				{
					Sort<USE_COMPARE_CONSTREF(FSimpleAlloc,FMallocProxySimpleTrack)>(&GroupedAllocs(0),GroupedAllocs.Num());
				}

				// Now print out amount allocated for each allocating location.
				Ar.Logf( TEXT("===== Dumping stat allocations [Section],[Size],[NumAllocs]") );			
				for(INT AllocIndex = 0; AllocIndex < GroupedAllocs.Num(); AllocIndex++)
				{
					const FSimpleAlloc& Alloc = GroupedAllocs(AllocIndex);
					Ar.Logf( TEXT("%s,%d,%d"), Alloc.Section, Alloc.Size, Alloc.Num );
				}

				// this is O(N^2) as we currently have a TArray with the allocation data
				for( INT AllocIndex = 0; AllocIndex < GroupedAllocs.Num(); ++AllocIndex )
				{
					const FSimpleAlloc& Alloc = GroupedAllocs(AllocIndex);
					UBOOL bFound = FALSE;
					for( INT OverTimeIndex = 0; OverTimeIndex < AllocationsOverTime.Num(); ++OverTimeIndex )
					{
						//warnf( TEXT( "compare: %s %s"), Alloc.Section, AllocationsOverTime(OverTimeIndex).Section );

						if( (appStrncmp(AllocationsOverTime(OverTimeIndex).Section, Alloc.Section, MAX_SECTION_SIZE) == 0) )
						{
							//warnf( TEXT( "  MATCH!") );
							FSimpleAllocOverTime& AllocOverTime = AllocationsOverTime(OverTimeIndex);
							AllocOverTime.Sizes.AddItem( Alloc.Size );
							AllocOverTime.Nums.AddItem( Alloc.Num );
							bFound = TRUE;
							break;
						}
					}
					// we need to add this stat to the overtime
					if( bFound == FALSE )
					{
						//warnf( TEXT( " NEW! %s"), Alloc.Section );
						FSimpleAllocOverTime NewDatum;
						appStrncpy(NewDatum.Section, Alloc.Section, ARRAY_COUNT(Alloc.Section));
						NewDatum.Sizes.AddItem( Alloc.Size );
						NewDatum.Nums.AddItem( Alloc.Num );

						AllocationsOverTime.AddItem( NewDatum );
					}
				}

				if( bAlphaSort )
				{
					Sort<USE_COMPARE_CONSTREF(FSimpleAllocOverTime,FMallocProxySimpleTrack)>(&AllocationsOverTime(0),AllocationsOverTime.Num());
				}

				Ar.Logf( TEXT("===== Dumping stat allocations [Section],[Size]") );		
				for( INT OverTimeIndex = 0; OverTimeIndex < AllocationsOverTime.Num(); ++OverTimeIndex )
				{
					const FSimpleAllocOverTime& AllocOverTime = AllocationsOverTime(OverTimeIndex);

					FString Tmp;
					Tmp += FString::Printf( TEXT("%s,"), AllocOverTime.Section );
					for( INT Idx = 0; Idx < AllocOverTime.Sizes.Num(); ++Idx )
					{
						Tmp += FString::Printf( TEXT("%d,"), AllocOverTime.Sizes(Idx) );
					}
					Ar.Logf( TEXT("%s"), *Tmp );
				}

				Ar.Logf( TEXT("===== Dumping stat allocations [Section],[NumAllocs]") );	
				for( INT OverTimeIndex = 0; OverTimeIndex < AllocationsOverTime.Num(); ++OverTimeIndex )
				{
					const FSimpleAllocOverTime& AllocOverTime = AllocationsOverTime(OverTimeIndex);

					FString Tmp;
					Tmp += FString::Printf( TEXT("%s,"), AllocOverTime.Section );
					for( INT Idx = 0; Idx < AllocOverTime.Nums.Num(); ++Idx )
					{
						Tmp += FString::Printf( TEXT("%d,"), AllocOverTime.Nums(Idx) );
					}
					Ar.Logf( TEXT("%s"), *Tmp );
				}
			}

			bIsTracking = FALSE;

			return TRUE;
		}

		return UsedMalloc->Exec(Cmd, Ar);
	}
};

