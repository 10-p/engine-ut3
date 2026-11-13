/*=============================================================================
	UnTChar16.h: string functions for a 16-bit TCHAR on platforms whose wchar_t
	is 32 bits wide (Linux, the web).

	There TCHAR is char16_t and TEXT("x") is u"x": strings have the same bytes in
	memory, in packages, on the network and in checksums as on Windows, where
	TCHAR is the 16-bit wchar_t. The C library's wide functions take the 32-bit
	wchar_t, so they cannot be called with a TCHAR string by mistake: the types do
	not match. What the engine needs of them is here.

	The formatted output follows Visual C++'s wide printf, which the engine's
	format strings are written for: %s is a TCHAR string, %S and %hs a char
	string, %c a TCHAR, %I64d a 64-bit integer.
=============================================================================*/

#ifndef UN_TCHAR16_H
#define UN_TCHAR16_H

#include <stddef.h>
#include <stdarg.h>

size_t		tc16len( const char16_t* String );
char16_t*	tc16cpy( char16_t* Dest, const char16_t* Src );
char16_t*	tc16ncpy( char16_t* Dest, const char16_t* Src, size_t Count );
char16_t*	tc16cat( char16_t* Dest, const char16_t* Src );
int			tc16cmp( const char16_t* A, const char16_t* B );
int			tc16ncmp( const char16_t* A, const char16_t* B, size_t Count );
/** Case is folded for A to Z only, as the C locale does on Windows. */
int			tc16icmp( const char16_t* A, const char16_t* B );
int			tc16nicmp( const char16_t* A, const char16_t* B, size_t Count );
char16_t*	tc16chr( const char16_t* String, int Ch );
char16_t*	tc16rchr( const char16_t* String, int Ch );
char16_t*	tc16str( const char16_t* String, const char16_t* Find );
char16_t*	tc16upr( char16_t* String );
/** strtok_s: tokens of String (NULL: go on with Context) separated by any of Delimiters; String is cut up. */
char16_t*	tc16tok( char16_t* String, const char16_t* Delimiters, char16_t** Context );

long			tc16tol( const char16_t* String, char16_t** End, int Base );
unsigned long	tc16toul( const char16_t* String, char16_t** End, int Base );
long long		tc16toll( const char16_t* String, char16_t** End, int Base );
double			tc16tod( const char16_t* String, char16_t** End );

/**
 * Formats into Dest as Visual C++'s _vsnwprintf does.
 *
 * @return	the number of characters written, without the terminator; -1 when Dest is too small (it is then
 *			filled and not terminated, as _vsnwprintf leaves it)
 */
int			tc16vsnprintf( char16_t* Dest, size_t Count, const char16_t* Format, va_list Args );
int			tc16snprintf( char16_t* Dest, size_t Count, const char16_t* Format, ... );

/** sscanf for numbers and single characters (%d %i %u %x %f %g %c with their length modifiers); no strings. */
int			tc16sscanf( const char16_t* String, const char16_t* Format, ... );

#endif
