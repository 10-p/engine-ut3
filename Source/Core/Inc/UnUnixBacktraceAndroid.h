/*=============================================================================
	UnUnixBacktraceAndroid.h: execinfo's backtrace() on Android.

	Bionic has <execinfo.h> only from API level 33 on; the game runs from 24. The stack is walked with the
	unwinder the NDK links into every program (<unwind.h>), and each frame is printed as glibc prints it:
	module(function+offset) [address], with dladdr's names.
=============================================================================*/

#ifndef _INC_UNUNIXBACKTRACEANDROID
#define _INC_UNUNIXBACKTRACEANDROID

#include <unwind.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct FUT3AndroidBacktrace
{
	void** Addresses;
	int Max;
	int Count;
};

static _Unwind_Reason_Code UT3AndroidBacktraceFrame( struct _Unwind_Context* Context, void* Arg )
{
	FUT3AndroidBacktrace* Trace = (FUT3AndroidBacktrace*)Arg;
	const uintptr_t PC = _Unwind_GetIP( Context );
	if( PC != 0 )
	{
		if( Trace->Count >= Trace->Max )
		{
			return _URC_END_OF_STACK;
		}
		Trace->Addresses[Trace->Count++] = (void*)PC;
	}
	return _URC_NO_REASON;
}

/** The return addresses of the calling stack, innermost first, as glibc's backtrace() gives them. */
static inline int UT3AndroidBacktrace( void** Addresses, int Max )
{
	FUT3AndroidBacktrace Trace = { Addresses, Max, 0 };
	if( Max > 0 )
	{
		_Unwind_Backtrace( UT3AndroidBacktraceFrame, &Trace );
	}
	return Trace.Count;
}

/** One line per address on a file descriptor, without allocating, as glibc's backtrace_symbols_fd() writes them. */
static inline void UT3AndroidBacktraceSymbolsFd( void* const* Addresses, int Count, int Fd )
{
	for( int Index = 0; Index < Count; Index++ )
	{
		Dl_info Info;
		memset( &Info, 0, sizeof(Info) );
		char Line[512];
		if( dladdr( Addresses[Index], &Info ) && Info.dli_fname )
		{
			if( Info.dli_sname )
			{
				snprintf( Line, sizeof(Line), "%s(%s+0x%zx) [%p]\n", Info.dli_fname, Info.dli_sname,
					(size_t)((char*)Addresses[Index] - (char*)Info.dli_saddr), Addresses[Index] );
			}
			else
			{
				snprintf( Line, sizeof(Line), "%s(+0x%zx) [%p]\n", Info.dli_fname,
					(size_t)((char*)Addresses[Index] - (char*)Info.dli_fbase), Addresses[Index] );
			}
		}
		else
		{
			snprintf( Line, sizeof(Line), "[%p]\n", Addresses[Index] );
		}
		if( write( Fd, Line, strlen(Line) ) < 0 )
		{
			return;
		}
	}
}

#define backtrace UT3AndroidBacktrace
#define backtrace_symbols_fd UT3AndroidBacktraceSymbolsFd

#endif
