/* x87-precision.c: preloaded into physcall's 2.7.3 build (a 32-bit program), sets the x87's precision before main
   from FPCW_PC (24, 53 or 64 bits) and prints the control word to stderr. The core library for Linux is x87 code only;
   its step sets 64 bits itself, so this runs everything outside the step (creation, cooking, fetchResults) in float,
   double or extended precision:
     clang -m32 -O1 -shared -fPIC x87-precision.c -o x87-precision.so
     FPCW_PC=24 LD_PRELOAD=$PWD/x87-precision.so <work>/.cache/physcall/physcall-273 > 273-pc24.txt */
#include <stdio.h>
#include <stdlib.h>

__attribute__((constructor)) static void SetPrecision(void)
{
	const char* Pc = getenv("FPCW_PC");
	unsigned short Cw;
	__asm__ volatile("fnstcw %0" : "=m"(Cw));
	if (Pc)
	{
		const int Bits = atoi(Pc);
		Cw &= ~0x300;
		Cw |= Bits == 24 ? 0x000 : Bits == 53 ? 0x200 : 0x300;
		__asm__ volatile("fldcw %0" : : "m"(Cw));
	}
	__asm__ volatile("fnstcw %0" : "=m"(Cw));
	fprintf(stderr, "fpcw 0x%04x\n", Cw);
}
