/*=============================================================================
	UnTChar16.cpp: string functions for a 16-bit TCHAR where wchar_t is 32 bits
	wide. See UnTChar16.h.
=============================================================================*/

#if !defined(_MSC_VER)

#include "UnTChar16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

size_t tc16len( const char16_t* String )
{
	const char16_t* End = String;
	while( *End )
	{
		End++;
	}
	return End - String;
}

char16_t* tc16cpy( char16_t* Dest, const char16_t* Src )
{
	char16_t* Out = Dest;
	while( (*Out++ = *Src++) != 0 )
	{
	}
	return Dest;
}

char16_t* tc16ncpy( char16_t* Dest, const char16_t* Src, size_t Count )
{
	size_t Index = 0;
	for( ; Index < Count && Src[Index]; Index++ )
	{
		Dest[Index] = Src[Index];
	}
	// the rest is zero-filled, and nothing terminates a full buffer: wcsncpy's contract
	for( ; Index < Count; Index++ )
	{
		Dest[Index] = 0;
	}
	return Dest;
}

char16_t* tc16cat( char16_t* Dest, const char16_t* Src )
{
	tc16cpy( Dest + tc16len(Dest), Src );
	return Dest;
}

int tc16cmp( const char16_t* A, const char16_t* B )
{
	for( ; *A && *A == *B; A++, B++ )
	{
	}
	return (int)*A - (int)*B;
}

int tc16ncmp( const char16_t* A, const char16_t* B, size_t Count )
{
	for( ; Count; Count--, A++, B++ )
	{
		if( *A != *B )
		{
			return (int)*A - (int)*B;
		}
		if( !*A )
		{
			break;
		}
	}
	return 0;
}

static inline int FoldCase( char16_t Ch )
{
	return (Ch >= 'A' && Ch <= 'Z') ? Ch + ('a' - 'A') : Ch;
}

int tc16icmp( const char16_t* A, const char16_t* B )
{
	for( ; *A && FoldCase(*A) == FoldCase(*B); A++, B++ )
	{
	}
	return FoldCase(*A) - FoldCase(*B);
}

int tc16nicmp( const char16_t* A, const char16_t* B, size_t Count )
{
	for( ; Count; Count--, A++, B++ )
	{
		const int CharA = FoldCase(*A), CharB = FoldCase(*B);
		if( CharA != CharB )
		{
			return CharA - CharB;
		}
		if( !CharA )
		{
			break;
		}
	}
	return 0;
}

char16_t* tc16chr( const char16_t* String, int Ch )
{
	for( ; ; String++ )
	{
		if( *String == (char16_t)Ch )
		{
			return (char16_t*)String;
		}
		if( !*String )
		{
			return NULL;
		}
	}
}

char16_t* tc16rchr( const char16_t* String, int Ch )
{
	const char16_t* Last = NULL;
	for( ; ; String++ )
	{
		if( *String == (char16_t)Ch )
		{
			Last = String;
		}
		if( !*String )
		{
			return (char16_t*)Last;
		}
	}
}

char16_t* tc16str( const char16_t* String, const char16_t* Find )
{
	if( !*Find )
	{
		return (char16_t*)String;
	}
	const size_t FindLen = tc16len(Find);
	for( ; *String; String++ )
	{
		if( *String == *Find && tc16ncmp(String, Find, FindLen) == 0 )
		{
			return (char16_t*)String;
		}
	}
	return NULL;
}

char16_t* tc16upr( char16_t* String )
{
	for( char16_t* Ch = String; *Ch; Ch++ )
	{
		if( *Ch >= 'a' && *Ch <= 'z' )
		{
			*Ch -= 'a' - 'A';
		}
	}
	return String;
}

char16_t* tc16tok( char16_t* String, const char16_t* Delimiters, char16_t** Context )
{
	char16_t* Token = String ? String : *Context;
	if( !Token )
	{
		return NULL;
	}
	// skip leading delimiters
	while( *Token && tc16chr(Delimiters, *Token) )
	{
		Token++;
	}
	if( !*Token )
	{
		*Context = NULL;
		return NULL;
	}
	char16_t* End = Token;
	while( *End && !tc16chr(Delimiters, *End) )
	{
		End++;
	}
	if( *End )
	{
		*End = 0;
		*Context = End + 1;
	}
	else
	{
		*Context = NULL;
	}
	return Token;
}

/**
 * Copies the start of a 16-bit string that can be part of a number into a char buffer, for the C library's parsers.
 * Characters outside ASCII end it.
 */
static size_t NarrowNumber( const char16_t* String, char* Buffer, size_t BufferSize )
{
	size_t Index = 0;
	for( ; Index + 1 < BufferSize && String[Index] && String[Index] < 128; Index++ )
	{
		Buffer[Index] = (char)String[Index];
	}
	Buffer[Index] = 0;
	return Index;
}

long tc16tol( const char16_t* String, char16_t** End, int Base )
{
	char Buffer[128], *BufferEnd;
	NarrowNumber( String, Buffer, sizeof(Buffer) );
	const long Result = strtol( Buffer, &BufferEnd, Base );
	if( End )
	{
		*End = (char16_t*)String + (BufferEnd - Buffer);
	}
	return Result;
}

unsigned long tc16toul( const char16_t* String, char16_t** End, int Base )
{
	char Buffer[128], *BufferEnd;
	NarrowNumber( String, Buffer, sizeof(Buffer) );
	const unsigned long Result = strtoul( Buffer, &BufferEnd, Base );
	if( End )
	{
		*End = (char16_t*)String + (BufferEnd - Buffer);
	}
	return Result;
}

long long tc16toll( const char16_t* String, char16_t** End, int Base )
{
	char Buffer[128], *BufferEnd;
	NarrowNumber( String, Buffer, sizeof(Buffer) );
	const long long Result = strtoll( Buffer, &BufferEnd, Base );
	if( End )
	{
		*End = (char16_t*)String + (BufferEnd - Buffer);
	}
	return Result;
}

double tc16tod( const char16_t* String, char16_t** End )
{
	char Buffer[512], *BufferEnd;
	NarrowNumber( String, Buffer, sizeof(Buffer) );
	const double Result = strtod( Buffer, &BufferEnd );
	if( End )
	{
		*End = (char16_t*)String + (BufferEnd - Buffer);
	}
	return Result;
}

/*-----------------------------------------------------------------------------
	Formatted output.
-----------------------------------------------------------------------------*/

/** Collects formatted characters into Dest until Count of them are there. */
struct FTChar16Output
{
	char16_t*	Dest;
	size_t		Count;
	size_t		Written;

	bool IsFull() const
	{
		return Written >= Count;
	}
	void Put( char16_t Ch )
	{
		if( Written < Count )
		{
			Dest[Written++] = Ch;
		}
	}
	void Pad( int Num, char16_t Ch )
	{
		for( ; Num > 0 && Written < Count; Num-- )
		{
			Dest[Written++] = Ch;
		}
	}
};

int tc16vsnprintf( char16_t* Dest, size_t Count, const char16_t* Format, va_list Args )
{
	FTChar16Output Out = { Dest, Count, 0 };

	// (a full Dest means -1 whatever follows, so the formatting stops there)
	for( const char16_t* Fmt = Format; *Fmt && !Out.IsFull(); Fmt++ )
	{
		if( *Fmt != '%' )
		{
			Out.Put( *Fmt );
			continue;
		}
		Fmt++;
		if( *Fmt == '%' )
		{
			Out.Put( '%' );
			continue;
		}

		// %[flags][width][.precision][length]conversion; the narrow spec is rebuilt for the C library's snprintf
		char Spec[48];
		int SpecLen = 0;
		Spec[SpecLen++] = '%';
		bool bLeft = false;
		for( ; *Fmt == '-' || *Fmt == '+' || *Fmt == ' ' || *Fmt == '#' || *Fmt == '0'; Fmt++ )
		{
			bLeft |= (*Fmt == '-');
			if( SpecLen < 8 )
			{
				Spec[SpecLen++] = (char)*Fmt;
			}
		}
		int Width = -1;
		if( *Fmt == '*' )
		{
			Width = va_arg( Args, int );
			if( Width < 0 )
			{
				bLeft = true;
				Width = -Width;
				if( SpecLen < 8 )
				{
					Spec[SpecLen++] = '-';
				}
			}
			Fmt++;
		}
		else if( *Fmt >= '0' && *Fmt <= '9' )
		{
			for( Width = 0; *Fmt >= '0' && *Fmt <= '9'; Fmt++ )
			{
				Width = Width * 10 + (*Fmt - '0');
			}
		}
		int Precision = -1;
		if( *Fmt == '.' )
		{
			Fmt++;
			Precision = 0;
			if( *Fmt == '*' )
			{
				Precision = va_arg( Args, int );
				Fmt++;
			}
			else
			{
				for( ; *Fmt >= '0' && *Fmt <= '9'; Fmt++ )
				{
					Precision = Precision * 10 + (*Fmt - '0');
				}
			}
		}
		// length: h, hh, l, ll, L, z, and Visual C++'s I64 and I32
		bool bShort = false, bLong = false, bLongLong = false, bSize = false;
		for( ; ; Fmt++ )
		{
			if( *Fmt == 'h' )			{ bShort = true; }
			else if( *Fmt == 'l' )		{ if( bLong ) { bLongLong = true; } bLong = true; }
			else if( *Fmt == 'L' || *Fmt == 'q' )	{ bLongLong = true; }
			else if( *Fmt == 'z' )		{ bSize = true; }
			else if( *Fmt == 'I' && Fmt[1] == '6' && Fmt[2] == '4' )	{ bLongLong = true; Fmt += 2; }
			else if( *Fmt == 'I' && Fmt[1] == '3' && Fmt[2] == '2' )	{ Fmt += 2; }
			else { break; }
		}
		const char16_t Conversion = *Fmt;
		if( !Conversion )
		{
			break;
		}

		if( Width >= 0 && Width < 100000 )
		{
			SpecLen += snprintf( Spec + SpecLen, sizeof(Spec) - SpecLen - 8, "%d", Width );
		}
		if( Precision >= 0 && Precision < 100000 )
		{
			SpecLen += snprintf( Spec + SpecLen, sizeof(Spec) - SpecLen - 8, ".%d", Precision );
		}

		char Number[512];
		Number[0] = 0;
		switch( Conversion )
		{
		case 'd': case 'i': case 'u': case 'x': case 'X': case 'o':
			if( bLongLong )
			{
				Spec[SpecLen++] = 'l'; Spec[SpecLen++] = 'l'; Spec[SpecLen++] = (char)Conversion; Spec[SpecLen] = 0;
				snprintf( Number, sizeof(Number), Spec, va_arg( Args, long long ) );
			}
			else if( bLong || bSize )
			{
				Spec[SpecLen++] = 'l'; Spec[SpecLen++] = (char)Conversion; Spec[SpecLen] = 0;
				snprintf( Number, sizeof(Number), Spec, va_arg( Args, long ) );
			}
			else
			{
				Spec[SpecLen++] = (char)Conversion; Spec[SpecLen] = 0;
				snprintf( Number, sizeof(Number), Spec, va_arg( Args, int ) );
			}
			break;

		case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
			Spec[SpecLen++] = (char)Conversion; Spec[SpecLen] = 0;
			snprintf( Number, sizeof(Number), Spec, va_arg( Args, double ) );
			break;

		case 'p':
			// Visual C++ prints eight upper-case hex digits without a prefix
			snprintf( Number, sizeof(Number), "%08lX", (unsigned long)(size_t)va_arg( Args, void* ) );
			break;

		case 'c': case 'C':
		{
			// %c is a TCHAR, %hc and %C a char; both arrive as int
			const char16_t Ch = (char16_t)va_arg( Args, int );
			if( !bLeft ) { Out.Pad( Width - 1, ' ' ); }
			Out.Put( Ch );
			if( bLeft ) { Out.Pad( Width - 1, ' ' ); }
			continue;
		}

		case 's': case 'S':
		{
			// %s and %ls are TCHAR strings; %S and %hs are char strings
			const bool bNarrow = (Conversion == 'S' && !bLong) || (Conversion == 's' && bShort);
			// (read no further than fills Dest or the width: past that the length changes nothing written)
			size_t Limit = Out.Count - Out.Written;
			if( Width > 0 && (size_t)Width > Limit ) { Limit = Width; }
			if( Precision >= 0 && (size_t)Precision < Limit ) { Limit = Precision; }
			int Len = 0;
			if( bNarrow )
			{
				const char* String = va_arg( Args, const char* );
				if( !String ) { String = "(null)"; }
				for( ; String[Len] && (size_t)Len < Limit; Len++ ) {}
				if( !bLeft ) { Out.Pad( Width - Len, ' ' ); }
				for( int Index = 0; Index < Len; Index++ ) { Out.Put( (unsigned char)String[Index] ); }
			}
			else
			{
				const char16_t* String = va_arg( Args, const char16_t* );
				if( !String ) { String = u"(null)"; }
				for( ; String[Len] && (size_t)Len < Limit; Len++ ) {}
				if( !bLeft ) { Out.Pad( Width - Len, ' ' ); }
				for( int Index = 0; Index < Len; Index++ ) { Out.Put( String[Index] ); }
			}
			if( bLeft ) { Out.Pad( Width - Len, ' ' ); }
			continue;
		}

		case 'n':
			*va_arg( Args, int* ) = (int)Out.Written;
			continue;

		default:
			// not a conversion: printed as it stands
			Out.Put( '%' );
			Out.Put( Conversion );
			continue;
		}

		for( const char* Ch = Number; *Ch; Ch++ )
		{
			Out.Put( (unsigned char)*Ch );
		}
	}

	if( Out.Written < Count )
	{
		Dest[Out.Written] = 0;
		return (int)Out.Written;
	}
	return -1;
}

int tc16snprintf( char16_t* Dest, size_t Count, const char16_t* Format, ... )
{
	va_list Args;
	va_start( Args, Format );
	const int Result = tc16vsnprintf( Dest, Count, Format, Args );
	va_end( Args );
	return Result;
}

int tc16sscanf( const char16_t* String, const char16_t* Format, ... )
{
	// numbers and characters only, so both strings go through the C library as ASCII
	char NarrowString[1024], NarrowFormat[256];
	size_t Index = 0;
	for( ; Index + 1 < sizeof(NarrowString) && String[Index]; Index++ )
	{
		NarrowString[Index] = String[Index] < 128 ? (char)String[Index] : '?';
	}
	NarrowString[Index] = 0;
	for( Index = 0; Index + 1 < sizeof(NarrowFormat) && Format[Index]; Index++ )
	{
		NarrowFormat[Index] = Format[Index] < 128 ? (char)Format[Index] : '?';
	}
	NarrowFormat[Index] = 0;

	va_list Args;
	va_start( Args, Format );
	const int Result = vsscanf( NarrowString, NarrowFormat, Args );
	va_end( Args );
	return Result;
}

#endif	// !_MSC_VER
