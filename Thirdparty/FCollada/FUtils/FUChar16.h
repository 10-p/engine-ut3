/*
	FUChar16.h: FCollada's string functions for 16-bit characters (char16_t), for a build whose fchar is that
	(FCOLLADA_CHAR16, Platforms.h): the C library has them only for wchar_t, which is 32-bit off Windows.
	Not part of Feeling Software's FCollada 1.14; MIT licence as the rest.
*/

#ifndef _FU_CHAR16_H_
#define _FU_CHAR16_H_

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wctype.h>

namespace FUChar16
{
	inline size_t StrLen(const char16_t* s) { size_t n = 0; while (s[n] != 0) ++n; return n; }

	inline int StrCmp(const char16_t* a, const char16_t* b)
	{
		while (*a != 0 && *a == *b) { ++a; ++b; }
		return (int)*a - (int)*b;
	}

	inline char16_t Lower(char16_t c) { return (char16_t)towlower((wint_t)c); }

	inline int StrICmp(const char16_t* a, const char16_t* b)
	{
		while (*a != 0 && Lower(*a) == Lower(*b)) { ++a; ++b; }
		return (int)Lower(*a) - (int)Lower(*b);
	}

	inline char16_t* StrNCpy(char16_t* d, const char16_t* s, size_t n)
	{
		size_t i = 0;
		for (; i < n && s[i] != 0; ++i) d[i] = s[i];
		for (; i < n; ++i) d[i] = 0;
		return d;
	}

	inline char16_t* StrRChr(const char16_t* s, char16_t c)
	{
		const char16_t* found = NULL;
		for (;; ++s) { if (*s == c) found = s; if (*s == 0) break; }
		return (char16_t*)found;
	}

	inline char16_t* StrLwr(char16_t* s) { for (char16_t* it = s; *it != 0; ++it) *it = Lower(*it); return s; }

	/**
		vsnprintf for a 16-bit format: %s takes a 16-bit string; every other conversion is the C library's, with
		Microsoft's I32/I64 sizes read as int and long long. Returns the length written (the output is always
		terminated when its size is not zero).
	*/
	inline int VSNPrintf(char16_t* out, size_t size, const char16_t* format, va_list args)
	{
		size_t n = 0;
		#define FU_PUT(c) do { if (n + 1 < size) out[n] = (char16_t)(c); ++n; } while (0)
		for (const char16_t* f = format; *f != 0; ++f)
		{
			if (*f != '%') { FU_PUT(*f); continue; }
			++f;
			if (*f == '%') { FU_PUT('%'); continue; }
			char spec[32]; size_t k = 0; spec[k++] = '%';
			while (*f != 0 && strchr("-+ #0123456789.", (int)*f) != NULL && k < 20) spec[k++] = (char)*f++;
			int longs = 0;
			for (;;)
			{
				if (f[0] == 'I' && f[1] == '3' && f[2] == '2') { f += 3; continue; }
				if (f[0] == 'I' && f[1] == '6' && f[2] == '4') { f += 3; longs = 2; continue; }
				if (*f == 'l') { ++f; ++longs; continue; }
				if (*f == 'h') { ++f; continue; }
				break;
			}
			if (*f == 0) break;
			char conv = (char)*f;
			char text[128]; text[0] = 0;
			if (conv == 's')
			{
				const char16_t* str = va_arg(args, const char16_t*);
				if (str == NULL) str = u"(null)";
				for (; *str != 0; ++str) FU_PUT(*str);
				continue;
			}
			if (conv == 'c') { FU_PUT((char16_t)va_arg(args, int)); continue; }
			if (longs >= 2) { spec[k++] = 'l'; spec[k++] = 'l'; }
			else if (longs == 1) spec[k++] = 'l';
			spec[k++] = conv; spec[k] = 0;
			switch (conv)
			{
			case 'd': case 'i': case 'u': case 'x': case 'X': case 'o':
				if (longs >= 2) snprintf(text, sizeof(text), spec, va_arg(args, long long));
				else if (longs == 1) snprintf(text, sizeof(text), spec, va_arg(args, long));
				else snprintf(text, sizeof(text), spec, va_arg(args, int));
				break;
			case 'f': case 'F': case 'g': case 'G': case 'e': case 'E':
				snprintf(text, sizeof(text), spec, va_arg(args, double));
				break;
			case 'p':
				snprintf(text, sizeof(text), "%p", va_arg(args, void*));
				break;
			default:
				break;
			}
			for (const char* t = text; *t != 0; ++t) FU_PUT(*t);
		}
		if (size > 0) out[n < size ? n : size - 1] = 0;
		#undef FU_PUT
		return (int)n;
	}

	inline int SNPrintf(char16_t* out, size_t size, const char16_t* format, ...)
	{
		va_list args;
		va_start(args, format);
		int n = VSNPrintf(out, size, format, args);
		va_end(args);
		return n;
	}
}

#endif // _FU_CHAR16_H_
