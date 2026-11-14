// What the library needs when it is not compiled by Visual C++; force-included into every file of it
// (Thirdparty/CMakeLists.txt).
#ifndef SPEEDTREE_PORT_H
#define SPEEDTREE_PORT_H

// The library asks "#ifdef BIG_ENDIAN" before it swaps the bytes of tree data. The C libraries of Linux and of
// Emscripten define that name on every machine, as one of the values BYTE_ORDER can have: read their header first,
// then take the name away.
#if defined(__has_include)
#if __has_include(<endian.h>)
#include <endian.h>
#endif
#endif
#include <stdlib.h>
#include <sys/types.h>
#if defined(BIG_ENDIAN) && defined(BYTE_ORDER) && BYTE_ORDER != BIG_ENDIAN
#undef BIG_ENDIAN
#endif

// A tree is grown from its parameters and from random numbers, and some of those come from the C library's rand()
// (the trunk's flares, the wind's gusts). The trees in the game's packages were made on Windows: only Visual C++'s
// generator gives them their shape. So rand, srand and RAND_MAX are Visual C++'s here (msvcrand.c).
#ifdef __cplusplus
// (the standard library's own users of std::rand are read before the names are replaced)
#include <cstdlib>
#include <algorithm>
extern "C" {
#else
#include <stdlib.h>
#endif
int SpeedTreeMsvcRand(void);
void SpeedTreeMsvcSrand(unsigned int Seed);
#ifdef __cplusplus
}
#endif
#undef RAND_MAX
#define RAND_MAX 0x7fff
#define rand SpeedTreeMsvcRand
#define srand SpeedTreeMsvcSrand
#endif
