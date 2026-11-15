/*
 * For the web build of the texture encoders: etcpak includes <x86intrin.h> for its SSE4.1 code, and Emscripten
 * gives the SSE headers (over WebAssembly SIMD) one by one, without that umbrella header.
 */
#ifndef UT3_TEXENCODERS_WASM_X86INTRIN_H
#define UT3_TEXENCODERS_WASM_X86INTRIN_H
#include <smmintrin.h>
#endif
