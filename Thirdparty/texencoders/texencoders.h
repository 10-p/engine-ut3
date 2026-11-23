/*
 * The two texture encoders behind the OpenGL renderer's S3TC transcoding (Source/UT3GLDrv/Src/UT3GLTranscode.cpp):
 * ARM's astc-encoder (Thirdparty/astcenc, Apache-2.0) and etcpak (Thirdparty/etcpak, BSD-3-Clause), behind three
 * C functions. As the gl4es fork of the sibling engines has them (src/gl/texture_encoders.cpp there).
 */
#ifndef UT3_TEXENCODERS_H
#define UT3_TEXENCODERS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Nonzero when the ASTC encoder's tables could be made (made once, kept for the process). */
int ut3_astc_encoder_ready(void);

/** RGBA (red in the low byte) of whole 4x4 blocks to ASTC 4x4, 16 bytes a block; 0 on success. Any number of threads
 *  may call it at once: each has an encoder context of its own, made at its first call and kept. */
int ut3_encode_astc4x4(const unsigned char* rgba, int width, int height, unsigned char* out, size_t size);

/** RGBA of whole 4x4 blocks to ETC2: RGB8 (8 bytes a block), or RGBA8 with EAC alpha (16) when alpha is nonzero. */
int ut3_encode_etc2(const unsigned char* rgba, int width, int height, int alpha, unsigned char* out);

#ifdef __cplusplus
}
#endif

#endif
