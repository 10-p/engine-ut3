/*=============================================================================
FMallocProfiler.cpp: Memory profiling support.
Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "CorePrivate.h"

#include "FMallocProfiler.h"

/** Maximum depth of stack backtrace										*/
#define	MEMORY_PROFILER_MAX_BACKTRACE_DEPTH		50
/** Number of backtrace entris to skip */
#define MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES	5

/** Magic value, determining that file is a memory profiler file.			*/
#define MEMORY_PROFILER_MAGIC					0xDA15F7D8
/** Version of memory profiler.												*/
#define MEMORY_PROFILER_VERSION					2

/** Whether to start with capture enabled */
#define START_TRACKING_ON_LAUNCH				TRUE

#define TRACK_FREE_AFTER_STOPTRACKING			FALSE

// enable this to get timestamps,threadid info for allocations
#define EXTRA_INFO 0

enum EProfilingPayloadType
{
	TYPE_Malloc  = 0,
	TYPE_Free	 = 1,
	TYPE_Realloc = 2,
	TYPE_Other   = 3,
	// Don't add more than 4 values - we only have 2 bits to store this.
};

enum EProfilingPayloadSubType
{
	SUBTYPE_EndOfStreamMarker	= 0,
	SUBTYPE_TagStart			= 1,
	SUBTYPE_TagStop				= 2,
};


/*=============================================================================
Profiler header.
=============================================================================*/

/** 
 * The names of all the data files that this profiler has written out.  We split up the profiler data into the Symbols and then all of the
 * specific callstacks.  The specific callstacks can grow really huge so we need to split them up into multiple mprof files.
 **/
TArray<FString> DataFiles;
DWORD DataFilesOffSet = -1;
DWORD DataFilesNum = -1;

struct FProfilerHeader
{
	/** Magic to ensure we're opening the right file.	*/
	DWORD	Magic;
	/** Version number to detect version mismatches.	*/
	DWORD	Version;
	/** Platform that was captured.						*/
	DWORD	Platform;
	/** Back trace depth.								*/
	DWORD	BackTraceDepth;

	/** Offset in file for name table.					*/
	DWORD	NameTableOffset;
	/** Number of name table entries.					*/
	DWORD	NameTableEntries;

	/** Offset in file for callstack address table.		*/
	DWORD	CallStackAddressTableOffset;
	/** Number of callstack address entries.			*/
	DWORD	CallStackAddressTableEntries;

	/** Offset in file for callstack table.				*/
	DWORD	CallStackTableOffset;
	/** Number of callstack entries.					*/
	DWORD	CallStackTableEntries;

	/**
	 * Serialization operator.
	 *
	 * @param	Ar			Archive to serialize to
	 * @param	Header		Header to serialize
	 * @return	Passed in archive
	 */
	friend FArchive& operator << ( FArchive& Ar, FProfilerHeader Header )
	{
		Ar	<< Header.Magic
			<< Header.Version
			<< Header.Platform
			<< Header.BackTraceDepth
			<< Header.NameTableOffset
			<< Header.NameTableEntries
			<< Header.CallStackAddressTableOffset
			<< Header.CallStackAddressTableEntries
			<< Header.CallStackTableOffset
			<< Header.CallStackTableEntries
			<< DataFilesOffSet
			<< DataFilesNum
			;
		return Ar;
	}
};

/*=============================================================================
CallStack address information.
=============================================================================*/

/**
* Helper structure encapsulating a single address/ point in a callstack
*/
#if PROFILER_TRACK_USCRIPT_STACKS
struct FCallStackDebugInfo
{
	/** The type of this call stack element this debug info was derived from. */
	FCallStackElement::EType Type;

	/** Program counter address of entry.			*/
	void*	ProgramCounter;
	/** Index into name table for module.			*/
	INT		ModuleNameTableIndex;
	/** Index into name table for filename.			*/
	INT		FilenameNameTableIndex;
	/** Index into name table for function name.	*/
	INT		FunctionNameTableIndex;
	/** Line number in file.						*/
	INT		LineNumber;
	/** Symbol displacement of address.				*/
	INT		SymbolDisplacement;

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	AddressInfo	AddressInfo to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FCallStackDebugInfo& AddressInfo )
	{
		QWORD ProgramCounter = (QWORD)AddressInfo.ProgramCounter;

		Ar	<< ProgramCounter
			<< AddressInfo.ModuleNameTableIndex
			<< AddressInfo.FilenameNameTableIndex
			<< AddressInfo.FunctionNameTableIndex
			<< AddressInfo.LineNumber
			<< AddressInfo.SymbolDisplacement;
		return Ar;
	}
};
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
struct FCallStackAddressInfo
{
	/** Program counter address of entry.			*/
	QWORD	ProgramCounter;
	/** Index into name table for module.			*/
	INT		ModuleNameTableIndex;
	/** Index into name table for filename.			*/
	INT		FilenameNameTableIndex;
	/** Index into name table for function name.	*/
	INT		FunctionNameTableIndex;
	/** Line number in file.						*/
	INT		LineNumber;
	/** Symbol displacement of address.				*/
	INT		SymbolDisplacement;

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	AddressInfo	AddressInfo to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FCallStackAddressInfo AddressInfo )
	{
		Ar	<< AddressInfo.ProgramCounter
			<< AddressInfo.ModuleNameTableIndex
			<< AddressInfo.FilenameNameTableIndex
			<< AddressInfo.FunctionNameTableIndex
			<< AddressInfo.LineNumber
			<< AddressInfo.SymbolDisplacement;
		return Ar;
	}
};
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

/**
* Helper structure encapsulating a callstack.
*/
#if PROFILER_TRACK_USCRIPT_STACKS
struct FCallStackInfo
{
	/** CRC of program counters for this callstack.				*/
	DWORD	CRC;
	/** Array of indices into callstack debug info array.		*/
	INT		DebugInfoIndices[MEMORY_PROFILER_MAX_BACKTRACE_DEPTH];

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	AllocInfo	Callstack info to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FCallStackInfo& CallStackInfo )
	{
		Ar << CallStackInfo.CRC;
		for( INT i=0; i<ARRAY_COUNT(CallStackInfo.DebugInfoIndices); i++ )
		{
			Ar << CallStackInfo.DebugInfoIndices[i];
		}
		return Ar;
	}
};
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
struct FCallStackInfo
{
	/** CRC of program counters for this callstack.				*/
	DWORD	CRC;
	/** Array of indices into callstack address info array.		*/
	INT		AddressIndices[MEMORY_PROFILER_MAX_BACKTRACE_DEPTH];

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	AllocInfo	Callstack info to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FCallStackInfo CallStackInfo )
	{
		Ar << CallStackInfo.CRC;
		for( INT i=0; i<ARRAY_COUNT(CallStackInfo.AddressIndices); i++ )
		{
			Ar << CallStackInfo.AddressIndices[i];
		}
		return Ar;
	}
};
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

/*=============================================================================
Allocation infos.
=============================================================================*/

/**
* Relevant information for a single malloc operation.
*
* 20 bytes (assuming 32 bit pointers)
*/
struct FProfilerAllocInfo
{
	/** Pointer of allocation, lower two bits are used for payload type.	*/
	PTRINT Pointer;
	/** Index of callstack.													*/
	INT CallStackIndex;
	/** Size of allocation.													*/
	DWORD Size;
#if EXTRA_INFO
	/** 0 based time of allocation.											*/
	FLOAT CurrentTime;
	/** Thread Id of calling code.											*/
	DWORD ThreadId;
#endif

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	AllocInfo	Allocation info to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FProfilerAllocInfo AllocInfo )
	{
		Ar	<< AllocInfo.Pointer
			<< AllocInfo.CallStackIndex
			<< AllocInfo.Size;
#if EXTRA_INFO
		Ar	<< AllocInfo.CurrentTime
			<< AllocInfo.ThreadId;
#endif
		return Ar;
	}
};

/**
* Relevant information for a single free operation.
*
* 16 bytes (assuming 32 bit pointers)
*/
struct FProfilerFreeInfo
{
	/** Free'd pointer, lower two bits are used for payload type.			*/
	PTRINT Pointer;
	/** Index of callstack.													*/
	INT CallStackIndex;
#if EXTRA_INFO
	/** 0 based time of allocation.											*/
	FLOAT CurrentTime;
	/** Thread Id of calling code.											*/
	DWORD ThreadId;
#endif

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	FreeInfo	Free info to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FProfilerFreeInfo FreeInfo )
	{
		Ar	<< FreeInfo.Pointer
			<< FreeInfo.CallStackIndex;
#if EXTRA_INFO
		Ar	<< FreeInfo.CurrentTime
			<< FreeInfo.ThreadId;
#endif
		return Ar;
	}
};

/**
* Relevant information for a single realloc operation.
*
* 24 bytes (assuming 32 bit pointers)
*/
struct FProfilerReallocInfo
{
	/** Old pointer, lower two bits are used for payload type.				*/
	PTRINT OldPointer;
	/** New pointer, might be indentical to old.							*/
	PTRINT NewPointer;
	/** Index of callstack.													*/
	INT CallStackIndex;
	/** Size of allocation.													*/
	DWORD Size;
#if EXTRA_INFO
	/** 0 based time of allocation.											*/
	FLOAT CurrentTime;
	/** Thread Id of calling code.											*/
	DWORD ThreadId;
#endif

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	ReallocInfo	Realloc info to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FProfilerReallocInfo ReallocInfo )
	{
		Ar	<< ReallocInfo.OldPointer
			<< ReallocInfo.NewPointer
			<< ReallocInfo.CallStackIndex
			<< ReallocInfo.Size;
#if EXTRA_INFO
		Ar	<< ReallocInfo.CurrentTime
			<< ReallocInfo.ThreadId;
#endif
		return Ar;
	}
};

/**
* Helper structure for misc data like e.g. end of stream marker.
*
* 12 bytes (assuming 32 bit pointers)
*/
struct FProfilerOtherInfo
{
	/** Dummy pointer as all tokens start with a pointer (TYPE_Other)		*/
	PTRINT	DummyPointer;
	/** Subtype.															*/
	INT		SubType;
	/** Subtype specific payload.											*/
	DWORD	Payload;

	/**
	* Serialization operator.
	*
	* @param	Ar			Archive to serialize to
	* @param	OtherInfo	Info to serialize
	* @return	Passed in archive
	*/
	friend FArchive& operator << ( FArchive& Ar, FProfilerOtherInfo OtherInfo )
	{
		Ar	<< OtherInfo.DummyPointer
			<< OtherInfo.SubType
			<< OtherInfo.Payload;
		return Ar;
	}
};

/*=============================================================================
FMallocProfiler implementation.
=============================================================================*/


/**
* Constructor, initializing all member variables and potentially loading symbols.
*
* @param	InMalloc	The allocator wrapped by FMallocProfiler that will actually do the allocs/deallocs.
*/
FMallocProfiler::FMallocProfiler(FMalloc* InMalloc)
:	UsedMalloc( InMalloc )
,	bShouldTrackOperations( START_TRACKING_ON_LAUNCH )
,	BufferedFileWriter( TEXT("MemoryProfilerData") )
,   BufferedFileWriterSymbols( TEXT("MemoryProfilerSymbol") )
,	CurrentMemTags(0)
{
#if LOAD_SYMBOLS_FOR_STACK_WALKING
	// Initialize symbols.
	appInitStackWalking();
#endif
	StartTime = appSeconds();

	// Serialize dummy header, overwritten in EndProfiling.
	FProfilerHeader DummyHeader;
	appMemzero( &DummyHeader, sizeof(DummyHeader) );
	BufferedFileWriterSymbols << DummyHeader;
}

UBOOL bUpdatingPointerMap=FALSE;

/**
* Tracks malloc operation.
*
* @param	Ptr		Allocated pointer 
* @param	Size	Size of allocated pointer
*/
void FMallocProfiler::TrackMalloc( void* Ptr, DWORD Size )
{
	if( bUpdatingPointerMap )
		return;

	// Avoid tracking operations caused by tracking!
	if( bShouldTrackOperations )
	{
		// Disable allocation tracking as we're using malloc & co internally.
		bShouldTrackOperations		= FALSE;

#if TRACK_FREE_AFTER_STOPTRACKING
		if( CurrentMemTags )
		{
			bUpdatingPointerMap = TRUE;
			PointerToTagMap.Set(Ptr,CurrentMemTags);
			bUpdatingPointerMap = FALSE;
		}
#endif

		// Gather information about operation.
		FProfilerAllocInfo AllocInfo;
		AllocInfo.Pointer			= (PTRINT) Ptr | TYPE_Malloc;
		AllocInfo.CallStackIndex	= GetCallStackIndex();
		AllocInfo.Size				= Size;
#if EXTRA_INFO
		AllocInfo.CurrentTime		= (FLOAT) (appSeconds() - StartTime);
		AllocInfo.ThreadId			= appGetCurrentThreadId();
#endif

		// Serialize to HDD.
		BufferedFileWriter << AllocInfo;

		// Re-enable allocation tracking again.
		PossiblySplitMprof();
		bShouldTrackOperations		= TRUE;
	}
}


/**
* Tracks free operation
*
* @param	Ptr		Freed pointer
*/
void FMallocProfiler::TrackFree( void* Ptr )
{
#if TRACK_FREE_AFTER_STOPTRACKING
	if( bUpdatingPointerMap )
		return;

	// Disable allocation tracking as we're using malloc & co internally.
	bUpdatingPointerMap = TRUE;
	DWORD* Tag = PointerToTagMap.Find(Ptr);
	DWORD FoundTag = Tag ? *Tag : 0;
	PointerToTagMap.Remove(Ptr);
	bUpdatingPointerMap = FALSE;
#else
	DWORD FoundTag = 0;
#endif

	// Avoid tracking operations caused by tracking!
	if( FoundTag || 
		bShouldTrackOperations )
	{
		// Disable allocation tracking as we're using malloc & co internally.
		bShouldTrackOperations = FALSE;

		// Gather information about operation.
		FProfilerFreeInfo FreeInfo;
		FreeInfo.Pointer			= (PTRINT) Ptr | TYPE_Free;
		FreeInfo.CallStackIndex		= GetCallStackIndex();
#if EXTRA_INFO
		FreeInfo.CurrentTime		= (FLOAT) (appSeconds() - StartTime);
		FreeInfo.ThreadId			= appGetCurrentThreadId();
#endif

		// Serialize to HDD.
		BufferedFileWriter << FreeInfo;

		// Re-enable allocation tracking again.
		PossiblySplitMprof();
		bShouldTrackOperations		= TRUE;
	}
}

/**
* Tracks realloc operation
*
* @param	OldPtr	Previous pointer
* @param	NewPtr	New pointer
* @param	NewSize	New size of allocation
*/
void FMallocProfiler::TrackRealloc( void* OldPtr, void* NewPtr, DWORD NewSize )
{
#if TRACK_FREE_AFTER_STOPTRACKING
	if( bUpdatingPointerMap )
		return;

	bUpdatingPointerMap = TRUE;
	DWORD* Tag = PointerToTagMap.Find(OldPtr);
	DWORD FoundTag = Tag ? *Tag : 0;
	PointerToTagMap.Remove(OldPtr);
	if( FoundTag )
	{
		PointerToTagMap.Set(NewPtr,FoundTag);
	}	
	else if( bShouldTrackOperations && CurrentMemTags )
	{
		PointerToTagMap.Set(NewPtr,CurrentMemTags);
	}
	bUpdatingPointerMap = FALSE;
#else
	DWORD FoundTag = 0;
#endif

	// Avoid tracking operations caused by tracking!
	if( FoundTag || 
		bShouldTrackOperations )
	{
		// Disable allocation tracking as we're using malloc & co internally.
		bShouldTrackOperations		= FALSE;

		// Gather information about operation.
		FProfilerReallocInfo ReallocInfo;
		ReallocInfo.OldPointer		= (PTRINT) OldPtr | TYPE_Realloc;
		ReallocInfo.NewPointer		= (PTRINT) NewPtr;
		ReallocInfo.CallStackIndex	= GetCallStackIndex();
		ReallocInfo.Size			= NewSize;
#if EXTRA_INFO
		ReallocInfo.CurrentTime		= (FLOAT) (appSeconds() - StartTime);
		ReallocInfo.ThreadId		= appGetCurrentThreadId();
#endif

		// Serialize to HDD.
		BufferedFileWriter << ReallocInfo;

		// Re-enable allocation tracking again.
		PossiblySplitMprof();
		bShouldTrackOperations		= TRUE;
	}
}

/**
* Ends profiling operation and closes file.
*/
void FMallocProfiler::EndProfiling()
{
	// Stop all further tracking operations. This cannot be re-enabled as we close the file writer at the end.
	bShouldTrackOperations = FALSE;

	debugf(TEXT("FMallocProfiler: dumping file [%s]"),*BufferedFileWriterSymbols.FullFilepath.GetCleanFilename());

#if !CONSOLE
#if PROFILER_TRACK_USCRIPT_STACKS
	// Fill in callstack address information by performing symbol lookup.
	for( INT InfoIndex=0; InfoIndex<CallStackDebugInfoArray.Num(); InfoIndex++ )
	{
		FCallStackDebugInfo& DebugInfo = CallStackDebugInfoArray(InfoIndex);

		if(DebugInfo.Type == FCallStackElement::CSET_Call)
		{
			// Look up symbols.
			const FProgramCounterSymbolInfo SymbolInfo	= appProgramCounterToSymbolInfo( DebugInfo.ProgramCounter );

			// Convert to strings, and clean up in the process.
			const FString ModuleName	= FFilename(SymbolInfo.ModuleName).GetCleanFilename();
			const FString FileName		= FString(SymbolInfo.Filename);
			const FString FunctionName	= FString(SymbolInfo.FunctionName);

			// Propagate to our own struct, also populating name table.
			DebugInfo.ModuleNameTableIndex		= GetNameTableIndex( ModuleName );	
			DebugInfo.FilenameNameTableIndex	= GetNameTableIndex( FileName );
			DebugInfo.FunctionNameTableIndex	= GetNameTableIndex( FunctionName );
			DebugInfo.LineNumber				= SymbolInfo.LineNumber;
			DebugInfo.SymbolDisplacement		= SymbolInfo.SymbolDisplacement;	
		}
	}
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
	for( INT AddressIndex=0; AddressIndex<CallStackAddressInfoArray.Num(); AddressIndex++ )
	{
		FCallStackAddressInfo&	AddressInfo = CallStackAddressInfoArray(AddressIndex);
		// Look up symbols.
		const FProgramCounterSymbolInfo SymbolInfo	= appProgramCounterToSymbolInfo( AddressInfo.ProgramCounter );

		// Convert to strings, and clean up in the process.
		const FString ModulName		= FFilename(SymbolInfo.ModuleName).GetCleanFilename();
		const FString FileName		= FString(SymbolInfo.Filename);
		const FString FunctionName	= FString(SymbolInfo.FunctionName);

		// Propagate to our own struct, also populating name table.
		AddressInfo.ModuleNameTableIndex	= GetNameTableIndex( ModulName );	
		AddressInfo.FilenameNameTableIndex	= GetNameTableIndex( FileName );
		AddressInfo.FunctionNameTableIndex	= GetNameTableIndex( FunctionName );
		AddressInfo.LineNumber				= SymbolInfo.LineNumber;
		AddressInfo.SymbolDisplacement		= SymbolInfo.SymbolDisplacement;	
	}
#endif //#if PROFILER_TRACK_USCRIPT_STACKS
#endif // !CONSOLE

	// Write end of stream marker.
	FProfilerOtherInfo EndOfStream;
	EndOfStream.DummyPointer	= TYPE_Other;
	EndOfStream.SubType			= SUBTYPE_EndOfStreamMarker;
	EndOfStream.Payload			= 0;
	BufferedFileWriterSymbols << EndOfStream;

	// Real header, written at start of the file but written out right before we close the file.
	FProfilerHeader Header;
	Header.Magic				= MEMORY_PROFILER_MAGIC;
	Header.Version				= MEMORY_PROFILER_VERSION;
	Header.Platform				= appGetPlatformType();
	Header.BackTraceDepth		= MEMORY_PROFILER_MAX_BACKTRACE_DEPTH;

	// Write out name table and update header with offset and count.
	Header.NameTableOffset				= BufferedFileWriterSymbols.Tell();
	Header.NameTableEntries				= NameArray.Num();
	for( INT NameIndex=0; NameIndex<NameArray.Num(); NameIndex++ )
	{
		const FString&	Name	= NameArray(NameIndex);
		INT		Length	= Name.Len();
		BufferedFileWriterSymbols << Length;
		for( INT CharIndex=0; CharIndex<Name.Len(); CharIndex++ )
		{
			ANSICHAR AnsiChar = ToAnsi( Name[CharIndex] );
			BufferedFileWriterSymbols << AnsiChar;
		}
	}

	// Write out callstack address infos and update header with offset and count.
	Header.CallStackAddressTableOffset	= BufferedFileWriterSymbols.Tell();
#if PROFILER_TRACK_USCRIPT_STACKS
	Header.CallStackAddressTableEntries	= CallStackDebugInfoArray.Num();
	for( INT InfoIndex=0; InfoIndex<CallStackDebugInfoArray.Num(); InfoIndex++ )
	{
		BufferedFileWriterSymbols << CallStackDebugInfoArray(InfoIndex);
	}
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
	Header.CallStackAddressTableEntries	= CallStackAddressInfoArray.Num();
	for( INT CallStackAddressIndex=0; CallStackAddressIndex<CallStackAddressInfoArray.Num(); CallStackAddressIndex++ )
	{
		BufferedFileWriterSymbols << CallStackAddressInfoArray(CallStackAddressIndex);
	}
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

	// Write out callstack infos and update header with offset and count.
	Header.CallStackTableOffset			= BufferedFileWriterSymbols.Tell();
	Header.CallStackTableEntries		= CallStackInfoArray.Num();
	for( INT CallStackIndex=0; CallStackIndex<CallStackInfoArray.Num(); CallStackIndex++ )
	{
		BufferedFileWriterSymbols << CallStackInfoArray(CallStackIndex);
	}

    // write out the DataFile names
	DataFilesOffSet = BufferedFileWriterSymbols.Tell();
	DataFilesNum = DataFiles.Num();

	for( INT DataFilesIndex=0; DataFilesIndex<DataFiles.Num(); ++DataFilesIndex )
	{
		const FString& Name = DataFiles(DataFilesIndex);
		INT	Length = Name.Len();
		BufferedFileWriterSymbols << Length;
		for( INT CharIndex=0; CharIndex<Name.Len(); CharIndex++ )
		{
			ANSICHAR AnsiChar = ToAnsi( Name[CharIndex] );
			BufferedFileWriterSymbols << AnsiChar;
		}
	}

	// Seek to the beginning of the file and write out proper header.
	BufferedFileWriterSymbols.Seek( 0 );
	BufferedFileWriterSymbols << Header;

	// At last, close file writer.
	BufferedFileWriterSymbols.Close();

	debugf(TEXT("FMallocProfiler: done writing file [%s]"),*BufferedFileWriterSymbols.FullFilepath.GetCleanFilename());
}

#if PROFILER_TRACK_USCRIPT_STACKS
/**
 * Returns index of passed in call stack element into call stack element array. If not found, adds it.
*
 * @param	CallStackElement	The call stack element to find the unique index for
 * @return	Index of passed in call stack element if it's not NULL, INDEX_NONE otherwise
*/
INT FMallocProfiler::GetUniqueCallStackElementInfo(const FCallStackElement& CallStackElement)
{
	INT	Index = INDEX_NONE;

	// Look up index in unique array of program counter infos, if we have a valid program counter.
	if( CallStackElement.Type == FCallStackElement::CSET_Call )
	{
		// Use index if found.
		INT* IndexPtr = ProgramCounterToDebugInfoMap.Find( CallStackElement.Data );
		if( IndexPtr )
		{
			Index = *IndexPtr;
		}
		// Encountered new program counter, add to array and set index mapping.
		else
		{
			// Add to array and set mapping for future use.
			Index = CallStackDebugInfoArray.AddZeroed();
			ProgramCounterToDebugInfoMap.Set( CallStackElement.Data, Index );

			// Only initialize program counter, rest will be filled in at the end, once symbols are loaded.
			FCallStackDebugInfo& CallStackDebugInfo = CallStackDebugInfoArray(Index);
			CallStackDebugInfo.Type = FCallStackElement::CSET_Call;
			CallStackDebugInfo.ProgramCounter = CallStackElement.Data;
		}
		check(Index!=INDEX_NONE);
	}
	else if( CallStackElement.Type == FCallStackElement::CSET_DebugInfo )
	{
		FScopedDebugInfo* DebugInfo = (FScopedDebugInfo*)CallStackElement.Data;
		const FString DebugInfoFunctionName = DebugInfo->GetFunctionName();
		// Use index if found.
		INT* IndexPtr = DebugInfoStringMap.Find( *DebugInfoFunctionName );
		if( IndexPtr )
		{
			Index = *IndexPtr;
		}
		// Encountered new program counter, add to array and set index mapping.
		else
		{
			// Add to array and set mapping for future use.
			Index = CallStackDebugInfoArray.AddZeroed();
			DebugInfoStringMap.Set( *DebugInfoFunctionName, Index );

			// For debug info on the callstack, we fill in the names immediately.
			FCallStackDebugInfo& CallStackDebugInfo = CallStackDebugInfoArray(Index);
			CallStackDebugInfo.Type						= FCallStackElement::CSET_DebugInfo;
			CallStackDebugInfo.ModuleNameTableIndex		= GetNameTableIndex( TEXT("") );
			CallStackDebugInfo.FilenameNameTableIndex	= GetNameTableIndex( DebugInfo->GetFilename() );
			CallStackDebugInfo.FunctionNameTableIndex	= GetNameTableIndex( DebugInfoFunctionName );
			CallStackDebugInfo.LineNumber				= DebugInfo->GetLineNumber();
			CallStackDebugInfo.SymbolDisplacement		= 0;
		}
		check(Index!=INDEX_NONE);
	}

	return Index;
}
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
/**
 * Returns index of passed in program counter into program counter array. If not found, adds it.
 *
 * @param	ProgramCounter	Program counter to find index for
 * @return	Index of passed in program counter if it's not NULL, INDEX_NONE otherwise
 */
INT FMallocProfiler::GetProgramCounterIndex( QWORD ProgramCounter )
{
	INT	Index = INDEX_NONE;

	// Look up index in unique array of program counter infos, if we have a valid program counter.
	if( ProgramCounter )
	{
		// Use index if found.
		INT* IndexPtr = ProgramCounterToIndexMap.Find( ProgramCounter );
		if( IndexPtr )
		{
			Index = *IndexPtr;
		}
		// Encountered new program counter, add to array and set index mapping.
		else
		{
			// Add to aray and set mapping for future use.
			Index = CallStackAddressInfoArray.AddZeroed();
			ProgramCounterToIndexMap.Set( ProgramCounter, Index );

			// Only initialize program counter, rest will be filled in at the end, once symbols are loaded.
			FCallStackAddressInfo& CallStackAddressInfo = CallStackAddressInfoArray(Index);
			CallStackAddressInfo.ProgramCounter = ProgramCounter;
		}
		check(Index!=INDEX_NONE);
	}

	return Index;
}
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

/** 
* Returns index of callstack, captured by this function into array of callstack infos. If not found, adds it.
*
* @return index into callstack array
*/
INT FMallocProfiler::GetCallStackIndex()
{
	// Index of callstack in callstack info array.
	INT Index = INDEX_NONE;

#if PROFILER_TRACK_USCRIPT_STACKS
	// Capture callstack and create CRC.
	FCallStackElement FullBackTrace[MEMORY_PROFILER_MAX_BACKTRACE_DEPTH + MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES];
	appCaptureStackBackTrace( FullBackTrace, MEMORY_PROFILER_MAX_BACKTRACE_DEPTH + MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES );
	// Skip first 5 entries as they are inside the allocator.
	FCallStackElement* BackTrace = &FullBackTrace[MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES];
	DWORD CRC = appMemCrc( BackTrace, MEMORY_PROFILER_MAX_BACKTRACE_DEPTH * sizeof(FullBackTrace[0]), 0 );
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
	// Capture callstack and create CRC.
	QWORD FullBackTrace[MEMORY_PROFILER_MAX_BACKTRACE_DEPTH + MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES];
	appCaptureStackBackTrace( FullBackTrace, MEMORY_PROFILER_MAX_BACKTRACE_DEPTH + MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES );
	// Skip first 5 entries as they are inside the allocator.
	QWORD* BackTrace = &FullBackTrace[MEMORY_PROFILER_SKIP_NUM_BACKTRACE_ENTRIES];
	DWORD CRC = appMemCrc( BackTrace, MEMORY_PROFILER_MAX_BACKTRACE_DEPTH * sizeof(QWORD), 0 );
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

	// Use index if found
	INT* IndexPtr = CRCToCallStackIndexMap.Find( CRC );
	if( IndexPtr )
	{
		Index = *IndexPtr;
	}
	// Encountered new call stack, add to array and set index mapping.
	else
	{
		// Add to array and set mapping for future use.
		Index = CallStackInfoArray.Add();
		CRCToCallStackIndexMap.Set( CRC, Index );

		// Set up callstack info with captured call stack, translating program counters
		// to indices in program counter array (unique entries).
		FCallStackInfo& CallStackInfo = CallStackInfoArray(Index);
		CallStackInfo.CRC = CRC;
		for( INT i=0; i<MEMORY_PROFILER_MAX_BACKTRACE_DEPTH; i++ )
		{
#if PROFILER_TRACK_USCRIPT_STACKS
			CallStackInfo.DebugInfoIndices[i] = GetUniqueCallStackElementInfo( BackTrace[i] );
#else	//#if PROFILER_TRACK_USCRIPT_STACKS
			CallStackInfo.AddressIndices[i] = GetProgramCounterIndex( BackTrace[i] );
#endif //#if PROFILER_TRACK_USCRIPT_STACKS
		}
	}

	check(Index!=INDEX_NONE);
	return Index;
}	

/**
* Returns index of passed in name into name array. If not found, adds it.
*
* @param	Name	Name to find index for
* @return	Index of passed in name
*/
INT FMallocProfiler::GetNameTableIndex( const FString& Name )
{
	// Index of name in name table.
	INT Index = INDEX_NONE;

	// Use index if found.
	INT* IndexPtr = NameToNameTableIndexMap.Find( Name );
	if( IndexPtr )
	{
		Index = *IndexPtr;
	}
	// Encountered new name, add to array and set index mapping.
	else
	{
		Index = NameArray.Num();
		new(NameArray)FString(Name);
		NameToNameTableIndexMap.Set(*Name,Index);
	}

	check(Index!=INDEX_NONE);
	return Index;
}

/**
* Exec handler. Parses command and returns TRUE if handled.
*
* @param	Cmd		Command to parse
* @param	Ar		Output device to use for logging
* @return	TRUE if handled, FALSE otherwise
*/
UBOOL FMallocProfiler::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	// End profiling.
    if( ParseCommand(&Cmd,TEXT("DUMPALLOCSTOFILE")) )
	{
		FProfilerOtherInfo EndOfStream;
		EndOfStream.DummyPointer	= TYPE_Other;
		EndOfStream.SubType			= SUBTYPE_EndOfStreamMarker;
		EndOfStream.Payload			= 0;
		BufferedFileWriter << EndOfStream;
		BufferedFileWriter.Close();

		warnf(TEXT("FMallocProfiler: DUMPALLOCSTOFILE"));
		EndProfiling();
		return TRUE;
	}
	else if( ParseCommand(&Cmd,TEXT("STARTTRACKING") ) )
	{
		{
			Ar.Logf(TEXT("FMallocProfiler: STARTTRACKING"));
			bShouldTrackOperations = TRUE;
		}
		return TRUE;
	}
	else if( ParseCommand(&Cmd,TEXT("STOPTRACKING")) )
	{
		{
			Ar.Logf(TEXT("FMallocProfiler: STOPTRACKING"));
			bShouldTrackOperations = FALSE;
		}
		return TRUE;
	}
	// Tag memory for sorting in frontend.
	else if( ParseCommand(&Cmd,TEXT("TAGMEMORY")) )
	{
		UBOOL bShouldTrackOperationsSaved = bShouldTrackOperations;
		bShouldTrackOperations = FALSE;

		INT		Tag				= -1;
		INT		SubType			= SUBTYPE_TagStart;

		// Start tagging with a specific tag.
		if( ParseCommand(&Cmd,TEXT("START")) )
		{
			Tag		= appAtoi( Cmd );
			SubType	= SUBTYPE_TagStart;
			CurrentMemTags |= (1 << Tag);
		}
		// Stop tagging a specific tag.
		else if( ParseCommand(&Cmd,TEXT("STOP")) )
		{
			Tag		= appAtoi( Cmd );
			SubType	= SUBTYPE_TagStop;
			CurrentMemTags &= ~(1 << Tag);
		}

		// Make sure tag is in range and we specified the proper usage.
		if( Tag >= 0 && Tag <= 31 )
		{
			// Write tagging marker
			FProfilerOtherInfo TagMarker;
			TagMarker.DummyPointer	= TYPE_Other;
			TagMarker.SubType		= SubType;
			TagMarker.Payload		= (1 << Tag);
			BufferedFileWriter << TagMarker;

			// Log status
			Ar.Logf(TEXT("FMallocProfiler: %s tagging memory with tag %i"), SubType == SUBTYPE_TagStart ? TEXT("Start") : TEXT("Stop"), Tag);
		}
		// Print out usage help.
		else
		{
			Ar.Logf( TEXT("FMallocProfiler: Usage is TAGMEMORY START/STOP VALUE with VALUE in range 0..31") );
		}

		bShouldTrackOperations = bShouldTrackOperationsSaved;
		return TRUE;
	}	
	return UsedMalloc->Exec(Cmd, Ar);
}



/*=============================================================================
FBufferedFileWriter implementation
=============================================================================*/

/**
* Constructor. Called before GMalloc is initialized!!!
*/
FBufferedFileWriter::FBufferedFileWriter( const TCHAR* InBaseFilename )
:	FileWriter( NULL )
,	BaseFilename( InBaseFilename )
{
	ArIsSaving		= TRUE;
	ArIsPersistent	= TRUE;
}

/**
* Destructor, cleaning up FileWriter.
*/
FBufferedFileWriter::~FBufferedFileWriter()
{
	if( FileWriter )
	{
		delete FileWriter;
		FileWriter = NULL;
	}
}

/**
 * Whether we are currently buffering to memory or directly writing to file.
 *
 * @return	TRUE if buffering to memory, FALSE otherwise
 */
UBOOL FBufferedFileWriter::IsBufferingToMemory()
{
	return FileWriter == NULL;
}

// FArchive interface.

void FBufferedFileWriter::Serialize( void* V, INT Length )
{
#if ALLOW_DEBUG_FILES
	// Copy to buffered memory array if file manager hasn't been set up yet.
	if( GFileManager == NULL )
	{
		INT Index = BufferedData.Add( Length );
		appMemcpy( &BufferedData(Index), V, Length );
	} 
	// File manager is set up but we haven't created file writer yet, do it now.
	else if( FileWriter == NULL )
	{
		// Create file writer to serialize data to HDD.
		if( FullFilepath.GetBaseFilename() == TEXT("") )
		{
			FullFilepath = appGameLogDir() + FString(BaseFilename) + TEXT("-") + appSystemTimeString() + TEXT(".mprof");
			if( FString(BaseFilename) != TEXT("MemoryProfilerSymbol") )
			{
                // appGameLogDir() +  seems to break the memory profiler's ability to read files dumped from the ps3
				DataFiles.AddItem( appGameLogDir() + FString(BaseFilename) + TEXT("-") + appSystemTimeString() + TEXT(".mprof") );
			}
		}

		FileWriter = GFileManager->CreateFileWriter( *FullFilepath );
		check( FileWriter );

		// Serialize existing buffered data and empty array.
		FileWriter->Serialize( BufferedData.GetData(), BufferedData.Num() );
		BufferedData.Empty();
	}

	// Serialize data to HDD via FileWriter if it already has been created.
	if( FileWriter )
	{
		FileWriter->Serialize( V, Length );
	}
#endif
}

void FBufferedFileWriter::Seek( INT InPos )
{
	check( FileWriter );
	FileWriter->Seek( InPos );
}

UBOOL FBufferedFileWriter::Close()
{
	check( FileWriter );
	return FileWriter->Close();
}

INT FBufferedFileWriter::Tell()
{
	check( FileWriter );
	return FileWriter->Tell();
}


 /** 
  * This will check to see if we should split the currnet .mprof and then make a new .mprof file for the data to be written to 
  * Basically, this data can grow really big so we want to keep the indiv files around 2GB
  **/
void FMallocProfiler::PossiblySplitMprof()
{
	// Nothing to do if we haven't created a file write yet. This happens at startup as GFileManager is initialized after
	// quite a few allocations.
	if( !BufferedFileWriter.IsBufferingToMemory() )
	{
		const INT CurrLen = BufferedFileWriter.Tell();

		#define SIZE_OF_DATA_FILE 1 * 1024 * 1024 * 1024  // 1 gig file size before making a new one
		if( CurrLen > SIZE_OF_DATA_FILE ) 
		{
			warnf(TEXT("Should Change mprof: %i"), CurrLen );

			FProfilerOtherInfo EndOfStream;
			EndOfStream.DummyPointer	= TYPE_Other;
			EndOfStream.SubType			= SUBTYPE_EndOfStreamMarker;
			EndOfStream.Payload			= 0;
			BufferedFileWriter << EndOfStream;

			// make a new buffer writer  (it is added to the DataFiles list when it actually has data written out
			BufferedFileWriter.Close();
			BufferedFileWriter = FBufferedFileWriter( TEXT("MemoryProfilerData") );
		}
	}
}


