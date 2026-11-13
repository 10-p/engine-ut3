/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
#ifndef UMEMORY_DEFINES_H
#define UMEMORY_DEFINES_H

/**
 *	IMPORTANT:	The malloc proxy flags are mutually exclusive.
 *				You can have either none of them set or only one of them.
 */
/** TRACK_MEM_USING_TAGS			- Define this to use the FMallocProxySimpleTag allocator.	*/
/** USE_MALLOC_PROFILER				- Define this to use the FMallocProfiler allocator.			*/
/** ENABLE_MEM_TAGGING              - This needs to be "on" to use the FMallocProfiler          */
/** TRACK_MEM_USING_STAT_SECTIONS	- Define this to use the FMallocProxySimpleTrack allocator.	*/


#if PS3
    #ifndef TRACK_MEM_USING_TAGS
    #define TRACK_MEM_USING_TAGS			0
    #endif
    #ifndef USE_MALLOC_PROFILER
    #define USE_MALLOC_PROFILER				0
    #endif
    #ifndef ENABLE_MEM_TAGGING
    #define ENABLE_MEM_TAGGING (USE_MALLOC_PROFILER && !FINAL_RELEASE)
    #endif
    #ifndef TRACK_MEM_USING_STAT_SECTIONS
    #define TRACK_MEM_USING_STAT_SECTIONS	0
    #endif
#elif _XBOX
    #ifndef TRACK_MEM_USING_TAGS
    #define TRACK_MEM_USING_TAGS			0
    #endif
    #ifndef USE_MALLOC_PROFILER
    #define USE_MALLOC_PROFILER				0
    #endif
    #ifndef ENABLE_MEM_TAGGING
    #define ENABLE_MEM_TAGGING (USE_MALLOC_PROFILER && !FINAL_RELEASE)
    #endif
    #ifndef TRACK_MEM_USING_STAT_SECTIONS
    #define TRACK_MEM_USING_STAT_SECTIONS	0
    #endif
#elif _WINDOWS
    #ifndef TRACK_MEM_USING_TAGS
    #define TRACK_MEM_USING_TAGS			0
    #endif
    #ifndef USE_MALLOC_PROFILER
    #define USE_MALLOC_PROFILER				0
    #endif
    #ifndef ENABLE_MEM_TAGGING
    #define ENABLE_MEM_TAGGING (USE_MALLOC_PROFILER && !FINAL_RELEASE)
    #endif
    #ifndef TRACK_MEM_USING_STAT_SECTIONS
    #define TRACK_MEM_USING_STAT_SECTIONS	0
    #endif
#else
    #ifndef TRACK_MEM_USING_TAGS
    #define TRACK_MEM_USING_TAGS			0
    #endif
    #ifndef USE_MALLOC_PROFILER
    #define USE_MALLOC_PROFILER				0
    #endif
    #ifndef ENABLE_MEM_TAGGING
    #define ENABLE_MEM_TAGGING (USE_MALLOC_PROFILER && !FINAL_RELEASE)
    #endif
    #ifndef TRACK_MEM_USING_STAT_SECTIONS
    #define TRACK_MEM_USING_STAT_SECTIONS	0
    #endif
#endif

/** 
 *	Define this to trace UScript call stacks.
 *	Only valid if USE_MALLOC_PROFILER is enabled.
 */
#if PS3
    #ifndef PROFILER_TRACK_USCRIPT_STACKS
	#define PROFILER_TRACK_USCRIPT_STACKS	0
    #endif
#elif _XBOX
    #ifndef PROFILER_TRACK_USCRIPT_STACKS
    #define PROFILER_TRACK_USCRIPT_STACKS	0
    #endif
#elif _WINDOWS
    #ifndef PROFILER_TRACK_USCRIPT_STACKS
    #define PROFILER_TRACK_USCRIPT_STACKS	0
    #endif
#else
    #ifndef PROFILER_TRACK_USCRIPT_STACKS
    #define PROFILER_TRACK_USCRIPT_STACKS	0
    #endif
#endif

/**
 * Whether to load symbols at startup. This might result in better results for walking the stack but will
 * also severely slow down the stack walking itself.
 */
#if !CONSOLE
	#define LOAD_SYMBOLS_FOR_STACK_WALKING 0
#endif



#if USE_MALLOC_PROFILER
/** 
 *	Information about one element in a call stack.
 *	Used internally when USE_MALLOC_PROFILER is enabled.
 */ 
struct FCallStackElement
{
	enum EType
	{
		CSET_None = 0,
		CSET_Call = 1,
		CSET_DebugInfo = 2
	};

	/** The type of element this is. */	
	EType Type;

	/**
	 * The element data.
	 * If this is a call, points to the program counter the call returns to.
	 * If this is debug info, points to a NULL terminated string of TCHARs.
	 */
	void* Data;
};

#endif // USE_MALLOC_PROFILER



#endif	//#ifndef UMEMORY_DEFINES_H

