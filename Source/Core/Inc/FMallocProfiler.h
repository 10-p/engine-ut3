/*=============================================================================
	FMallocProfiler.h: Memory profiling support.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/
#ifndef FMALLOC_PROFILER_H
#define FMALLOC_PROFILER_H

#include "UMemoryDefines.h"

/*=============================================================================
	FBufferedFileWriter
=============================================================================*/

/**
 * Special buffered file writer, used to serialize data before GFileManager is initialized.
 */
class FBufferedFileWriter : public FArchive
{
public:
	/** Internal file writer used to serialize to HDD.							*/
	FArchive*		FileWriter;
	/** Buffered data being serialized before GFileManager has been set up.		*/
	TArray<BYTE>	BufferedData;
	/** Base filename to use when writing to HDD.								*/
	const TCHAR*	BaseFilename;
	/** timestamped filename with path */
	FFilename		FullFilepath;

	/**
	 * Constructor. Called before GMalloc is initialized!!!
	 */
	FBufferedFileWriter( const TCHAR* InBaseFilename );

	/**
	 * Destructor, cleaning up FileWriter.
	 */
	virtual ~FBufferedFileWriter();

	/**
	 * Whether we are currently buffering to memory or directly writing to file.
	 *
	 * @return	TRUE if buffering to memory, FALSE otherwise
	 */
	UBOOL IsBufferingToMemory();

	// FArchive interface.
	virtual void Serialize( void* V, INT Length );
	virtual void Seek( INT InPos );
	virtual UBOOL Close();
	virtual INT Tell();
};

/*=============================================================================
	FMallocProfiler
=============================================================================*/

/**
 * Memory profiling malloc, routing allocations to real malloc and writing information on all 
 * operations to a file for analysis by a standalone tool.
 */
class FMallocProfiler : public FMalloc
{
private:
	/** Malloc we're based on, aka using under the hood												*/
	FMalloc*			UsedMalloc;
	/** Whether operations should be tracked. FALSE e.g. in tracking internal functions.			*/
	UBOOL				bShouldTrackOperations;
	/** Time malloc profiler was created. Used to convert arbitrary DOUBLE time to relative FLOAT.	*/
	DOUBLE				StartTime;
	/** File writer used to serialize data. Safe to call before GFileManager has been initialized.	*/
	FBufferedFileWriter BufferedFileWriter;
    /** This is the FileWriter which writes out the symbols for this me profile run **/
	FBufferedFileWriter BufferedFileWriterSymbols;

#if PROFILER_TRACK_USCRIPT_STACKS
	/** Mapping from program counter to index in the call stack debug info array.					*/
	TMap<void*,INT> ProgramCounterToDebugInfoMap;
	/** Mapping from debug info string to index in the call stack debug info array.					*/
	TMap<FString,INT> DebugInfoStringMap;
	/** Array of unique debug info.																	*/
	TArray<struct FCallStackDebugInfo> CallStackDebugInfoArray;
#else  //#if PROFILER_TRACK_USCRIPT_STACKS
	/** Mapping from program counter to index in program counter array.								*/
	TMap<QWORD,INT> ProgramCounterToIndexMap;
	/** Array of unique call stack address infos.													*/
	TArray<struct FCallStackAddressInfo> CallStackAddressInfoArray;
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

	/** Mapping from callstack CRC to index in call stack info array.								*/
	TMap<DWORD,INT> CRCToCallStackIndexMap;
	/** Array of unique call stack infos.															*/
	TArray<struct FCallStackInfo> CallStackInfoArray;

	/** Mapping from name to index in name array.													*/
	TMap<FString,INT> NameToNameTableIndexMap;
	/** Array of unique names.																		*/
	TArray<FString> NameArray;

	/** keeps track of tagged allocations that we want to serialize frees for */
	TMap<void*,DWORD> PointerToTagMap;
	/** currently active mem tags */
	DWORD CurrentMemTags;

	/** 
	 * Returns index of callstack, captured by this function into array of callstack infos. If not found, adds it.
	 *
	 * @return index into callstack array
	 */
	INT GetCallStackIndex();

#if PROFILER_TRACK_USCRIPT_STACKS
	/**
	 * Returns index of passed in call stack element into call stack element array. If not found, adds it.
	 *
	 * @param	CallStackElement	The call stack element to find the unique index for
	 * @return	Index of passed in call stack element if it's not NULL, INDEX_NONE otherwise
	 */
	INT GetUniqueCallStackElementInfo(const FCallStackElement& CallStackElement);
#else  //#if PROFILER_TRACK_USCRIPT_STACKS
	/**
	 * Returns index of passed in program counter into program counter array. If not found, adds it.
	 *
	 * @param	ProgramCounter	Program counter to find index for
	 * @return	Index of passed in program counter if it's not NULL, INDEX_NONE otherwise
	 */
	INT GetProgramCounterIndex( QWORD ProgramCounter );
#endif //#if PROFILER_TRACK_USCRIPT_STACKS

	/**
	 * Returns index of passed in name into name array. If not found, adds it.
	 *
	 * @param	Name	Name to find index for
	 * @return	Index of passed in name
	 */
	INT GetNameTableIndex( const FString& Name );

	/**
	 * Tracks malloc operation.
	 *
	 * @param	Ptr		Allocated pointer 
	 * @param	Size	Size of allocated pointer
	 */
	void TrackMalloc( void* Ptr, DWORD Size );
	
	/**
	 * Tracks free operation
	 *
	 * @param	Ptr		Freed pointer
	 */
	void TrackFree( void* Ptr );
	
	/**
	 * Tracks realloc operation
	 *
	 * @param	OldPtr	Previous pointer
	 * @param	NewPtr	New pointer
	 * @param	NewSize	New size of allocation
	 */
	void TrackRealloc( void* OldPtr, void* NewPtr, DWORD NewSize );

	/**
	 * Ends profiling operation and closes file.
	 */
	void EndProfiling();

    /** 
     * This will check to see if we should split the current .mprof and then make a new .mprof file for the data to be written to 
     * Basically, this data can grow really big so we want to keep the indiv files around 2GB
     **/
	void PossiblySplitMprof();

public:
	/**
	 * Constructor, initializing all member variables and potentially loading symbols.
	 *
	 * @param	InMalloc	The allocator wrapped by FMallocProfiler that will actually do the allocs/deallocs.
	 */
	FMallocProfiler(FMalloc* InMalloc);

	void* Malloc( DWORD Size, DWORD Alignment )
	{
		void* Ptr = UsedMalloc->Malloc( Size, Alignment );
		TrackMalloc( Ptr, Size );
		return Ptr;
	}
	void* Realloc( void* OldPtr, DWORD NewSize, DWORD Alignment )
	{
		void* NewPtr = UsedMalloc->Realloc( OldPtr, NewSize, Alignment );
		TrackRealloc( OldPtr, NewPtr, NewSize );
		return NewPtr;
	}
	void Free( void* Ptr )
	{
		UsedMalloc->Free( Ptr );
		TrackFree( Ptr );
	}
	void* PhysicalAlloc( DWORD Size, ECacheBehaviour InCacheBehaviour )
	{
		void* Ptr = UsedMalloc->PhysicalAlloc( Size, InCacheBehaviour );
		TrackMalloc( Ptr, Size );
		return Ptr;
	}
	void PhysicalFree( void* Ptr )
	{
		UsedMalloc->PhysicalFree( Ptr );
		TrackFree( Ptr );
	}

	/**
	 * Passes request for gathering memory allocations for both virtual and physical allocations
	 * on to used memory manager.
	 *
	 * @param Virtual	[out] size of virtual allocations
	 * @param Physical	[out] size of physical allocations	
	 */
	void GetAllocationInfo( SIZE_T& Virtual, SIZE_T& Physical )
	{
		UsedMalloc->GetAllocationInfo( Virtual, Physical );
	}

	/**
	 * Exec handler. Parses command and returns TRUE if handled.
	 *
	 * @param	Cmd		Command to parse
	 * @param	Ar		Output device to use for logging
	 * @return	TRUE if handled, FALSE otherwise
	 */
	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar );
};

#endif	//#ifndef FMALLOC_PROFILER_H
