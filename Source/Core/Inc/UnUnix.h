/*=============================================================================
	UnGnuG.h: Unreal definitions for GNU C/C++ Compiler.
	This file is used on Mac OS X and Unix, but not on consoles that might
	use GCC, at least at this time.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

// !!! FIXME: Maybe just make this UnUnix.h?

/*----------------------------------------------------------------------------
	Platform compiler definitions.
----------------------------------------------------------------------------*/

#ifndef UNGCC_HEADER
#define UNGCC_HEADER

#include <string.h>
#include <alloca.h>
#include <stdlib.h>
#include <stdio.h>
#include <float.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <math.h>
#include <sys/time.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#if PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

/*----------------------------------------------------------------------------
	Platform specifics types and defines.
----------------------------------------------------------------------------*/

#ifndef __GNUC__
#error __GNUC__ is not defined...you probably should not compile this header.
#endif

// _DEBUG is used some places, DEBUG in others. Clean this up someday.
#if DEBUG || _DEBUG
#if !defined(_DEBUG)
#define _DEBUG 1
#endif
#if !defined(DEBUG)
#define DEBUG 1
#endif
#endif

// Generates GCC version like this:  xxyyzz (eg. 030401)
// xx: major version, yy: minor version, zz: patch level
#define GCC_VERSION	(__GNUC__*10000 + __GNUC_MINOR__*100 + __GNUC_PATCHLEVEL)

// Comment this out if you have no need for unicode strings (ie asian languages, etc).
#ifndef UNICODE
#define UNICODE 1
#endif

// Undo any defines.
#undef NULL
#undef BYTE
#undef WORD
#undef DWORD
#undef DWORD64
#undef INT
#undef FLOAT
#undef MAXBYTE
#undef MAXWORD
#undef MAXDWORD
#undef MAXINT
#undef CDECL

// Make sure HANDLE is defined.
#ifndef _WINDOWS_
	#define HANDLE void*
	#define HINSTANCE void*
#endif

#if _DEBUG
#define STUBBED(x) \
do { \
	static UBOOL AlreadySeenThisStubbedSection = FALSE; \
	if (!AlreadySeenThisStubbedSection) \
	{ \
		AlreadySeenThisStubbedSection = TRUE; \
		fprintf(stderr, "STUBBED: %s at %s:%d (%s)\n", x, __FILE__, __LINE__, __FUNCTION__); \
	} \
} while (0)
#else
#define STUBBED(x)
#endif

enum {DEFAULT_ALIGNMENT = 8 }; // Default boundary to align memory allocations on.
#define RENDER_DATA_ALIGNMENT DEFAULT_ALIGNMENT // the value to align some renderer bulk data to

// Optimization macros (preceeded by #pragma).
#define DISABLE_OPTIMIZATION optimize("",off)
#if _DEBUG
	#define ENABLE_OPTIMIZATION  optimize("",off)
#else
	#define ENABLE_OPTIMIZATION  optimize("",on)
#endif

// Function type macros.
#define VARARGS     					/* Functions with variable arguments */
#define CDECL	    					/* Standard C function */
#define STDCALL						/* Standard calling convention */
#define FORCENOINLINE __attribute__((noinline))   /* Force code to be NOT inline */
#define ZEROARRAY                           /* Zero-length arrays in structs */

// Some external headers expect this.
#ifndef __cdecl
#define __cdecl
#endif

// Don't _actually_ force inlining in debug builds. It makes stepping in gdb a pain.
#if _DEBUG
#define FORCEINLINE inline
#else
#define FORCEINLINE inline __attribute__((always_inline))			/* Force code to be inline */
#endif

// pointer aliasing restricting
#define RESTRICT __restrict

// Compiler name.
#if _DEBUG
	#define COMPILER "Compiled with GNU C++ " __VERSION__ " debug"
#else
	#define COMPILER "Compiled with GNU C++ " __VERSION__
#endif

// Unsigned base types.
typedef uint8_t					BYTE;		// 8-bit  unsigned.
typedef uint16_t				WORD;		// 16-bit unsigned.
typedef uint32_t				UINT;		// 32-bit unsigned.
#if PLATFORM_64BITS
// (long is 64 bits on 64-bit Unix: DWORD is UINT's type there, and the overloads that keep the two apart are left out)
typedef uint32_t				DWORD;		// 32-bit unsigned.
#define PLATFORM_DWORD_IS_UINT 1
#else
typedef unsigned long			DWORD;		// 32-bit unsigned.
#endif
// wasm32 and 32-bit ARM align 8-byte scalars to 8 where i386 and Visual C++ under /Zp4 align them to 4. The classes
// and structs the script lays out, and data that is read into structs as it is, have the 4-byte layout: there the
// engine's own 8-byte types are declared with that alignment, so every struct built from them comes out as on the
// other 32-bit builds. (The C library's types are not touched.)
#if PLATFORM_WEB || defined(__arm__)
#define UT3_8BYTE_TYPES_ALIGN_4 1
#else
#define UT3_8BYTE_TYPES_ALIGN_4 0
#endif
#if UT3_8BYTE_TYPES_ALIGN_4
typedef uint64_t QWORD __attribute__((aligned(4)));
#else
typedef uint64_t				QWORD;		// 64-bit unsigned.
#endif
typedef uint64_t				DWORD64;		// 64-bit unsigned.

// Signed base types.
typedef int8_t					SBYTE;		// 8-bit  signed.
typedef int16_t					SWORD;		// 16-bit signed.
typedef int32_t					INT;		// 32-bit signed.
#if PLATFORM_64BITS
typedef int32_t					LONG;		// 32-bit signed.
#else
typedef long					LONG;		// 32-bit signed.
#endif
#if UT3_8BYTE_TYPES_ALIGN_4
typedef int64_t SQWORD __attribute__((aligned(4)));
#else
typedef int64_t					SQWORD;		// 64-bit unsigned.
#endif

// Character types.
typedef char					ANSICHAR;	// An ANSI character.
typedef char16_t				UNICHAR;	// A unicode character.
typedef char16_t				WCHAR;		// A unicode character.

// Other base types.
typedef UINT					UBOOL;		// Boolean 0 (false) or 1 (true).
typedef INT						BOOL;		// Must be sint32 to match windows.h
typedef float					FLOAT;		// 32-bit IEEE floating point.
#if UT3_8BYTE_TYPES_ALIGN_4
typedef double DOUBLE __attribute__((aligned(4)));
#else
typedef double					DOUBLE;		// 64-bit IEEE double.
#endif
typedef unsigned long			SIZE_T;     // Should be size_t, but windows uses this
#if PLATFORM_WEB
typedef int						PTRINT;		// (intptr_t is long there; int, as on i386, keeps the overloads apart)
#else
typedef intptr_t				PTRINT;		// Integer large enough to hold a pointer.
#endif

// Bitfield type.
typedef uint32_t				BITFIELD;	// For bitfields.

// MSVC has this as an intrinsic; so has Clang with -fms-extensions, which this tree is compiled with.
#if !defined(__clang__)
typedef int64_t					__int64;	// 64-bit signed.
#endif


#define DECLARE_UINT64(x)	x##ULL


// Make sure characters are unsigned.
#ifdef _CHAR_UNSIGNED
	#error "Bad GCC option: Characters must be signed"
#endif

// No asm if not compiling for x86.
#if __i386__
	#define ASM_X86 1
#else
	#define ASM_X86 0
#endif

// !!! FIXME: rewrite all the inline asm in gas syntax...
#undef ASM_X86
#define ASM_X86 0

#if defined(__x86_64__) || defined(__i386__)
	#define __INTEL_BYTE_ORDER__ 1
	#ifndef __INTEL__
	#define __INTEL__ 1
	#endif
#elif defined(__wasm__)
	// (little-endian like x86, without its instruction set)
	#define __INTEL_BYTE_ORDER__ 1
#elif defined(__aarch64__) || (defined(__arm__) && defined(__ARMEL__))
	// (ARM as Android runs it: little-endian, without x86's instruction set)
	#define __INTEL_BYTE_ORDER__ 1
#elif defined(__POWERPC__) || defined(__POWERPC64__)
	#define __INTEL_BYTE_ORDER__ 0
#else
	#error Please define your platform.
#endif

// DLL file extension.
// !!! FIXME: this probably shouldn't be here.
#if PLATFORM_MACOSX
#define DLLEXT TEXT(".dylib")
#else
#define DLLEXT TEXT(".so")
#endif

// Pathnames.
#define PATH(s) s

// NULL.
#define NULL 0

#define FALSE 0
#define TRUE 1

// Platform support options.
//#define FORCE_ANSI_LOG           1

// OS unicode function calling.
#ifndef UNICODE
	#define TCHAR ANSICHAR
	#define TCHAR_CALL_OS(funcW,funcA) (funcA)
	#define TCHAR_TO_ANSI(str) str
	#define ANSI_TO_TCHAR(str) str
#else
	// TCHAR is 16 bits wide, as on Windows: strings have the same bytes in memory, in packages and in checksums.
	// wchar_t is 32 bits here, so the C library's wide functions do not take a TCHAR string (UnTChar16.h).
	typedef char16_t TCHAR;
	#define _TCHAR_DEFINED
	#define _TEXT_DEFINED
	#undef TEXT
	#define TEXT(s) u##s
	#define _US_DEFINED
	#undef US
	#define US FString(u"")
	#include "UnTChar16.h"

	#define CP_OEMCP 1
	#define CP_ACP 1

	#include <wchar.h>
	#include <wctype.h>
	//#include <xwcc.h>

	// String conversion classes
	#include "UnStringConv.h"

	/**
	* NOTE: The objects these macros declare have very short lifetimes. They are
	* meant to be used as parameters to functions. You cannot assign a variable
	* to the contents of the converted string as the object will go out of
	* scope and the string released.
	*
	* NOTE: The parameter you pass in MUST be a proper string, as the parameter
	* is typecast to a pointer. If you pass in a char, not char* it will crash.
	*
	* Usage:
	*
	*		SomeApi(TCHAR_TO_ANSI(SomeUnicodeString));
	*
	*		const char* SomePointer = TCHAR_TO_ANSI(SomeUnicodeString); <--- Bad!!!
	*/
	#define TCHAR_TO_ANSI(str) (ANSICHAR*)FTCHARToANSI((const TCHAR*)str)
	#define TCHAR_TO_UTF8(str) (ANSICHAR*)FTCHARToUTF8((const TCHAR*)str)
	#define UTF8_TO_TCHAR(str) (TCHAR*)FUTF8ToTCHAR((const ANSICHAR*)str)
	#define TCHAR_TO_OEM(str) (ANSICHAR*)FTCHARToUTF8((const TCHAR*)str)
	#define ANSI_TO_TCHAR(str) (TCHAR*)FANSIToTCHAR((const ANSICHAR*)str)
	#undef CP_OEMCP
	#undef CP_ACP

	#define TCHAR_CALL_OS(funcW,funcA) (GUnicodeOS ? (funcW) : (funcA))
#endif

// Strings.
#define LINE_TERMINATOR TEXT("\n")
#define PATH_SEPARATOR TEXT("/")
#define appIsPathSeparator( Ch )	((Ch) == TEXT('/'))

// defines for the "standard" unicode-safe string functions
#if !UNICODE
#define _tcscpy strcpy
#define _tcslen strlen
#define _tcsstr strstr
#define _tcschr strchr
#define _tcsrchr strrchr
#define _tcscat strcat
#define _tcscmp strcmp
#define _tcsicmp strcasecmp
#define _tcsncmp strncmp
#define _tcsupr gccupr //strupr
#define _tcstoul strtoul
#define _tcsnicmp strncasecmp
#define _tstoi atoi
#define _tstof atof
#define _tcstod strtod
#define _tcsncpy strncpy
#define _stscanf sscanf
#else
#define _tcscpy tc16cpy
#define _tcslen tc16len
#define _tcsstr tc16str
#define _tcschr tc16chr
#define _tcsrchr tc16rchr
#define _tcscat tc16cat
#define _tcscmp tc16cmp
#define _tcsncmp tc16ncmp
#define _tcsupr tc16upr
#define _tcstoul tc16toul
#define _tcstol tc16tol
#define _tstoi(s) ((int)tc16tol(s, 0, 10))
#define _tstoi64(s) tc16toll(s, 0, 10)
#define _tstof(s) tc16tod(s, 0)
#define _tcstod tc16tod
#define _tcsncpy tc16ncpy
#define _stscanf tc16sscanf
#define _tcsicmp tc16icmp
#define _tcsnicmp tc16nicmp
#define _tcstok_s tc16tok
#endif

// Alignment.
#define GCC_BITFIELD_MAGIC __attribute__((aligned(sizeof(BITFIELD))))
#define GCC_PACK(n) __attribute__((packed,aligned(n)))
#define GCC_ALIGN(n) __attribute__((aligned(n)))
#define MS_ALIGN(n)

// GCC doesn't support __noop, but there is a workaround :)
#define COMPILER_SUPPORTS_NOOP 1
#define __noop(...)

FORCEINLINE int appUnixDebugBreak()
{
#if __GNUC__ && (__i386__ || __x86_64__)
	__asm__ __volatile__ ("int $3 \n\t");
#else
	raise(SIGTRAP);
#endif
	return 1;
}

#if !_DEBUG
#define appUnixIsDebuggerPresent() FALSE
#elif PLATFORM_MACOSX
extern int appMacIsDebuggerPresent();
#define appUnixIsDebuggerPresent() appMacIsDebuggerPresent()
#else
#define appUnixIsDebuggerPresent() TRUE
#endif

/*----------------------------------------------------------------------------
	Globals.
----------------------------------------------------------------------------*/

// System identification.

extern int GArgc;
extern char **GArgv;

/** Screen width													*/
extern INT			GScreenWidth;
/** Screen height													*/
extern INT			GScreenHeight;

/** The One-And-Only SPURS Instance. */
struct CellSpurs;
extern CellSpurs *	GSPURS;

/** Thread context */
typedef DWORD		FThreadContext;

/** @todo appCreateBitmap needs this - what is a valid number for all platforms? */
#define MAX_PATH	PATH_MAX


/*----------------------------------------------------------------------------
	Stack walking.
----------------------------------------------------------------------------*/

/** @name ObjectFlags
* Flags used to control the output from stack tracing
*/
typedef DWORD EVerbosityFlags;

#define VF_DISPLAY_BASIC		0x00000000
#define VF_DISPLAY_FILENAME		0x00000001
#define VF_DISPLAY_MODULE		0x00000002
#define VF_DISPLAY_ALL			0xffffffff

// !!! FIXME
#define CONTEXT int

/**
 * Symbol information associated with a program counter.
 */
struct FProgramCounterSymbolInfo
{
	/** Module name.					*/
	ANSICHAR	ModuleName[1024];
	/** Function name.					*/
	ANSICHAR	FunctionName[1024];
	/** Filename.						*/
	ANSICHAR	Filename[1024];
	/** Line number in file.			*/
	INT			LineNumber;
	/** Symbol displacement of address.	*/
	INT			SymbolDisplacement;
};

/**
 * Initializes stack traversal and symbol. Must be called before any other stack/symbol functions. Safe to reenter.
 */
UBOOL appInitStackWalking();

/**
 * Converts the passed in program counter address to a human readable string and appends it to the passed in one.
 * @warning: The code assumes that HumanReadableString is large enough to contain the information.
 *
 * @param	ProgramCounter			Address to look symbol information up for
 * @param	HumanReadableString		String to concatenate information with
 * @param	HumanReadableStringSize size of string in characters
 * @param	VerbosityFlags			Bit field of requested data for output. -1 for all output.
 */ 
void appProgramCounterToHumanReadableString( QWORD ProgramCounter, ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize, EVerbosityFlags VerbosityFlags = VF_DISPLAY_ALL );

/**
 * Converts the passed in program counter address to a symbol info struct, filling in module and filename, line number and displacement.
 * @warning: The code assumes that the destination strings are big enough
 *
 * @param	ProgramCounter			Address to look symbol information up for
 * @return	symbol information associated with program counter
 */
FProgramCounterSymbolInfo appProgramCounterToSymbolInfo( QWORD ProgramCounter );

/**
 * Capture a stack backtrace and optionally use the passed in exception pointers.
 *
 * @param	BackTrace			[out] Pointer to array to take backtrace
 * @param	MaxDepth			Entries in BackTrace array
 * @param	Context				Optional thread context information
 */
void appCaptureStackBackTrace( QWORD* BackTrace, DWORD MaxDepth, CONTEXT* Context = NULL );

/**
 * Walks the stack and appends the human readable string to the passed in one.
 * @warning: The code assumes that HumanReadableString is large enough to contain the information.
 *
 * @param	HumanReadableString	String to concatenate information with
 * @param	HumanReadableStringSize size of string in characters
 * @param	IgnoreCount			Number of stack entries to ignore (some are guaranteed to be in the stack walking code)
 * @param	Context				Optional thread context information
 */ 
void appStackWalkAndDump( ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize, INT IgnoreCount, CONTEXT* Context = NULL );

/** 
 * Dump current function call stack to log file.
 */
void appDumpCallStackToLog(INT IgnoreCount=2);

/*----------------------------------------------------------------------------
	Math functions.
----------------------------------------------------------------------------*/

// !!! FIXME: check these against UT2-Code...Apple and AMD fought with these
// !!! FIXME:  for Linux, Mac OS X and Win64...

const FLOAT	SRandTemp = 1.f;
extern INT GSRandSeed;

inline INT appTrunc( FLOAT F )
{
	return (INT)F;
//	return (INT)truncf(F);
}

inline FLOAT appExp( FLOAT Value ) { return expf(Value); }
inline FLOAT appLoge( FLOAT Value ) {	return logf(Value); }
inline FLOAT appFmod( FLOAT Y, FLOAT X ) { return fmodf(Y,X); }
inline FLOAT appSin( FLOAT Value ) { return sinf(Value); }
inline FLOAT appAsin( FLOAT Value ) { return asinf( (Value<-1.f) ? -1.f : ((Value<1.f) ? Value : 1.f) ); }
inline FLOAT appCos( FLOAT Value ) { return cosf(Value); }
inline FLOAT appAcos( FLOAT Value ) { return acosf( (Value<-1.f) ? -1.f : ((Value<1.f) ? Value : 1.f) ); }
inline FLOAT appTan( FLOAT Value ) { return tanf(Value); }
inline FLOAT appAtan( FLOAT Value ) { return atanf(Value); }
inline FLOAT appAtan2( FLOAT Y, FLOAT X ) { return atan2f(Y,X); }
inline FLOAT appSqrt( FLOAT Value );
inline FLOAT appPow( FLOAT A, FLOAT B ) { return powf(A,B); }
inline UBOOL appIsNaN( FLOAT A ) { return isnan(A) != 0; }
inline UBOOL appIsFinite( FLOAT A ) { return TRUE; }		//@todo: implement
inline INT appFloor( FLOAT F );
inline INT appCeil( FLOAT Value ) { return appTrunc(ceilf(Value)); }
// Microsoft's rand() and its range, a stream for each thread as Microsoft's library keeps: the random numbers retail
// UT3 had on Windows, so that a seed gives what it gave there (a hover's jostle, a script's Rand, a death's spin)
extern thread_local DWORD GAppRandState;
#define APP_RAND_MAX 0x7fff
inline INT appRand() { GAppRandState = GAppRandState * 214013u + 2531011u; return (INT)((GAppRandState >> 16) & APP_RAND_MAX); }
inline FLOAT appCopySign( FLOAT A, FLOAT B ) { return copysignf(A,B); }
inline void appRandInit(INT Seed) { GAppRandState = (DWORD)Seed; }
inline void appSRandInit( INT Seed ) { GSRandSeed = Seed; }
inline FLOAT appFractional( FLOAT Value ) { return Value - appTrunc( Value ); }

/**
 * Counts the number of leading zeros in the bit representation of the value
 *
 * @param Value the value to determine the number of leading zeros for
 *
 * @return the number of zeros before the first "on" bit
 */
inline DWORD appCountLeadingZeros(DWORD Value)
{
	if (Value == 0)
	{
		return 32;
	}

	DWORD NumZeros = 0;

	while ((Value & 0x80000000) == 0)
	{
		++NumZeros;
		Value <<= 1;
	}

	return NumZeros;
}


/**
 * Computes the base 2 logarithm for an integer value that is greater than 0.
 * The result is rounded down to the nearest integer.
 *
 * @param Value the value to compute the log of
 */
inline DWORD appFloorLog2(DWORD Value)
{
	return 31 - appCountLeadingZeros(Value);
}

inline FLOAT appSRand() 
{ 
	GSRandSeed = (GSRandSeed * 196314165) + 907633515; 
	union { FLOAT f; INT i; } Result;
	union { FLOAT f; INT i; } Temp;
	Temp.f = SRandTemp;
	Result.i = (Temp.i & 0xff800000) | (GSRandSeed & 0x007fffff);
	return appFractional( Result.f );
} 

inline FLOAT appFrand() { return appRand() / (FLOAT)APP_RAND_MAX; }

inline INT appRound( FLOAT F )
{
	return appTrunc(roundf(F));
}

inline INT appFloor( FLOAT F )
{
	return appTrunc(floorf(F));
}

inline FLOAT appInvSqrt( FLOAT F )
{
	return 1.0f / sqrtf(F);
}

/**
 * Fast inverse square root using the estimate intrinsic with Newton-Raphson refinement
 * Accurate to at least 0.00000001 of appInvSqrt() and 2.45x faster
 *
 * @param F the float to estimate the inverse square root of
 *
 * @return the inverse square root
 */
inline FLOAT appInvSqrtEst(FLOAT F)
{
    // !!! FIXME: PowerPC can use faster opcode here.
    return appInvSqrt(F);
}

inline FLOAT appSqrt( FLOAT F )
{
	return sqrtf(F);
}

//#define appAlloca(size) _alloca((size+7)&~7)
#define appAlloca(size) ((size==0) ? 0 : alloca((size+7)&~7))

#ifndef UNICODE
inline TCHAR* gccupr(TCHAR* str)
{
	for (TCHAR* c = str; *c; c++)
	{
		*c = toupper(*c);
	}
	return str;
}
#endif



/*----------------------------------------------------------------------------
	Misc functions.
----------------------------------------------------------------------------*/

/** @return True if called from the rendering thread. */
extern UBOOL IsInRenderingThread();

/** @return True if called from the game thread. */
extern UBOOL IsInGameThread();

/**
 * Capture a stack backtrace and optionally use the passed in exception pointers.
 *
 * @param	BackTrace			[out] Pointer to array to take backtrace
 * @param	MaxDepth			Entries in BackTrace array
 * @param	Context				Optional thread context information
 * @return	Number of function pointers captured
 */
DWORD appCaptureStackBackTrace( PTRINT* BackTrace, DWORD MaxDepth, FThreadContext* Context = NULL );

/**
 * Handles IO failure by ending gameplay.
 *
 * @param Filename	If not NULL, name of the file the I/O error occured with
 */
FORCEINLINE void appHandleIOFailure( const TCHAR* Filename )
{
}


/*----------------------------------------------------------------------------
	Time functions.
----------------------------------------------------------------------------*/

extern DOUBLE GSecondsPerCycle;
extern QWORD GNumTimingCodeCalls;

// rdtsc is unreliable on modern machines...just pretend we have a counter
//  that reliably increments 1000000 times a second and use the system's monotonic clock...
#define DEFINED_appCycles 1
/**
 * Current high resolution cycle counter. Origin is arbitrary.
 *
 * @return current value of high resolution cycle counter - origin is aribtrary
 */
inline DWORD appCycles()
{
#if !FINAL_RELEASE
	GNumTimingCodeCalls++;
#endif
#if PLATFORM_WEB
	// CLOCK_MONOTONIC's own source in a page, read without the two 64-bit values clock_gettime makes in script.
	return (DWORD) (QWORD) (emscripten_get_now() * 1000.0);
#else
	struct timespec ts;
	clock_gettime( CLOCK_MONOTONIC, &ts );
	return (DWORD) ((((QWORD)ts.tv_sec) * 1000000ULL) + (((QWORD)ts.tv_nsec) / 1000ULL));
#endif
}


#define DEFINED_appSeconds 1
/**
 * Returns time in seconds. Origin is arbitrary.
 *
 * @return time in seconds (arbitrary origin)
 */
inline DOUBLE appSeconds()
{
#if !FINAL_RELEASE
	GNumTimingCodeCalls++;
#endif
	// The monotonic clock (the wall clock can be set back, and seconds since 1970 lose minutes in a FLOAT).
#if PLATFORM_WEB
	// Read directly in a page, as in appCycles.
	// Add big number to make bugs apparent where return value is being passed to FLOAT
	return emscripten_get_now() / 1000.0 + 16777216.0;
#else
	struct timespec ts;
	clock_gettime( CLOCK_MONOTONIC, &ts );
	// Add big number to make bugs apparent where return value is being passed to FLOAT
	return ((DOUBLE) ts.tv_sec) + (((DOUBLE) ts.tv_nsec) / 1000000000.0) + 16777216.0;
#endif
}


/*----------------------------------------------------------------------------
	App compatibility functions. These only apply to PC platforms.
----------------------------------------------------------------------------*/

/** 
 * Holds info about compatibility levels.
 * Each level ranges from 0..5, where 0 means unsupported.
 */
struct FCompatibilityLevelInfo
{
	FCompatibilityLevelInfo(UINT InCompositeLevel, UINT InCPULevel, UINT InGPULevel)
		:CompositeLevel(InCompositeLevel)
		,CPULevel(InCPULevel)
		,GPULevel(InGPULevel)
	{}

	/** 
	 * Clamps each level to a 1..5 range. 0 normally means unsupported, 
	 * but gets clamped to 1 if the user chooses to continue anyway. 
	 */
	FCompatibilityLevelInfo ClampToValidRange() const;

	UINT CompositeLevel;
	UINT CPULevel;
	UINT GPULevel;
};

/**
 * Get a compatibility level for the app
 */
FCompatibilityLevelInfo appGetCompatibilityLevel();

/**
 * Set compatibility level for the app.
 * 
 * @param	Level		compatibility level to set
 * @praram  bWriteToIni whether to write the new settings to the ini file
 * 
 * @return	UBOOL		TRUE if setting was successful
*/
UBOOL appSetCompatibilityLevel(FCompatibilityLevelInfo Level, UBOOL bWriteToIni);

/**
 * Returns whether the line can be broken between these two characters
 */
UBOOL appCanBreakLineAt( TCHAR Previous, TCHAR Current );

/**
 * Enforces strict memory load/store ordering across the memory barrier call.
 */
FORCEINLINE void appMemoryBarrier()
{
	//@todo ps3 gcc: do we need to implement this? x86 doesn't.
	//__lwsync();
    // !!! FIXME: do something here?
#if defined(__aarch64__) || defined(__arm__)
	// (ARM orders loads and stores less than x86 does: the rendering thread's command buffer needs a real fence)
	__atomic_thread_fence( __ATOMIC_SEQ_CST );
#endif
}

// This is a hack, but MUST be defined for 64-bit platforms right now! --ryan.
#if PLATFORM_64BITS
#define SERIAL_POINTER_INDEX 1
#define MAX_SERIALIZED_POINTERS (1024 * 128)
extern void *GSerializedPointers[MAX_SERIALIZED_POINTERS];
extern DWORD GTotalSerializedPointers;
DWORD SerialPointerIndex(void *ptr);
#endif

/** 
 * Support functions for overlaying an object/name pointer onto an index (like in script code
 */
inline DWORD appPointerToDWORD(void* Pointer)
{
#if SERIAL_POINTER_INDEX
	return SerialPointerIndex(Pointer);
#else
	return (DWORD)Pointer;
#endif
}

inline void* appDWORDToPointer(DWORD Value)
{
#if SERIAL_POINTER_INDEX
	return GSerializedPointers[Value];
#else
	return (void*)Value;
#endif
}

/**
 * Retrieve a environment variable from the system
 *
 * @param VariableName The name of the variable (ie "Path")
 * @param Result The string to copy the value of the variable into
 * @param ResultLength The size of the Result string
 */
void appGetEnvironmentVariable(const TCHAR* VariableName, TCHAR* Result, INT ResultLength);  // !!! FIXME: should be in UnUnix, not UnGCC.

/**
 * Push a marker for external profilers.
 *
 * @param MarkerName A descriptive name for the marker to display in the profiler
 */
inline void appPushMarker( const TCHAR* MarkerName )
{
    // no-op.
}

/**
 * Pop the previous marker for external profilers.
 */
inline void appPopMarker( )
{
    // no-op.
}

// Variable arguments.
/**
* Helper function to write formatted output using an argument list
*
* @param Dest - destination string buffer
* @param DestSize - size of destination buffer
* @param Count - number of characters to write (not including null terminating character)
* @param Fmt - string to print
* @param Args - argument list
* @return number of characters written or -1 if truncated
*/
INT appGetVarArgs( TCHAR* Dest, SIZE_T DestSize, INT Count, const TCHAR*& Fmt, va_list ArgPtr );

/**
* Helper function to write formatted output using an argument list
* ASCII version
*
* @param Dest - destination string buffer
* @param DestSize - size of destination buffer
* @param Count - number of characters to write (not including null terminating character)
* @param Fmt - string to print
* @param Args - argument list
* @return number of characters written or -1 if truncated
*/
INT appGetVarArgsAnsi( ANSICHAR* Dest, SIZE_T DestSize, INT Count, const ANSICHAR*& Fmt, va_list ArgPtr );

#define GET_VARARGS(msg,msgsize,len,lastarg,fmt) {va_list ap; va_start(ap,lastarg);appGetVarArgs(msg,msgsize,len,fmt,ap);}
#define GET_VARARGS_ANSI(msg,msgsize,len,lastarg,fmt) {va_list ap; va_start(ap,lastarg);appGetVarArgsAnsi(msg,msgsize,len,fmt,ap);}
#define GET_VARARGS_RESULT(msg,msgsize,len,lastarg,fmt,result) {va_list ap; va_start(ap, lastarg); result = appGetVarArgs(msg,msgsize,len,fmt,ap); }
#define GET_VARARGS_RESULT_ANSI(msg,msgsize,len,lastarg,fmt,result) { va_list ap; va_start(ap,lastarg); result = appGetVarArgsAnsi(msg,msgsize,len,fmt,ap); }

/**
 * Encrypts a buffer using the crypto API
 *
 * @param SrcBuffer the source data being encrypted
 * @param SrcLen the size of the buffer in bytes
 * @param DestBuffer (out) chunk of memory that is written to
 * @param DestLen (in) the size of the dest buffer, (out) the size of the encrypted data
 *
 * @return TRUE if the encryption worked, FALSE otherwise
 */
UBOOL appEncryptBuffer(const BYTE* SrcBuffer,const DWORD SrcLen,BYTE* DestBuffer,DWORD& DestLen);

/**
 * Decrypts a buffer using the crypto API
 *
 * @param SrcBuffer the source data being decrypted
 * @param SrcLen the size of the buffer in bytes
 * @param DestBuffer (out) chunk of memory that is written to
 * @param DestLen (in) the size of the dest buffer, (out) the size of the encrypted data
 *
 * @return TRUE if the decryption worked, FALSE otherwise
 */
UBOOL appDecryptBuffer(const BYTE* SrcBuffer,const DWORD SrcLen,BYTE* DestBuffer,DWORD& DestLen);

/** The window system's clipboard for appClipboardCopy and appClipboardPaste, set by the client that has one. */
class FString;
extern void (*GUnixClipboardCopy)( const TCHAR* Str );
extern FString (*GUnixClipboardPaste)();

#endif // UNGCC_HEADER


/*----------------------------------------------------------------------------
	The End.
----------------------------------------------------------------------------*/

