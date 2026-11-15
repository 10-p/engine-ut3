/*
 * Included first in every file of the texture encoders on 32-bit x86: etcpak stores vectors into plain arrays
 * on the stack, which 64-bit x86 aligns to 16 bytes and 32-bit x86 does not. The aligned loads and stores become
 * the unaligned ones (as fast on any processor that has SSE4.1 when the address happens to be aligned).
 */
#ifndef UT3_TEXENCODERS_UNALIGNED_H
#define UT3_TEXENCODERS_UNALIGNED_H
#include <smmintrin.h>
#define _mm_store_si128 _mm_storeu_si128
#define _mm_load_si128 _mm_loadu_si128
#define _mm_store_ps _mm_storeu_ps
#define _mm_load_ps _mm_loadu_ps
#endif
