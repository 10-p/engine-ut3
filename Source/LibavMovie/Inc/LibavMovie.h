/*=============================================================================
	LibavMovie.h: the full-screen movie player on FFmpeg's decoding libraries (libavformat, libavcodec, dav1d).
	It plays what those decode: retail's Bink movies, and Theora, VP8, VP9 or AV1 in Ogg, Matroska or WebM (the
	page's movies are VP9 in WebM). Movies/<Name> is looked for with the extensions .bik, .webm, .mkv, .ogv and .ogg.
=============================================================================*/

#ifndef _INC_LIBAVMOVIE
#define _INC_LIBAVMOVIE

/**
 * Creates the player (once).
 *
 * @param bUseSound FALSE: every movie plays silent, on real time
 */
FFullScreenMovieSupport* LibavMovieStaticInitialize( UBOOL bUseSound );

/** Movie textures (TextureMovie) decode with the same decoders from now on; adds the console command MOVIETEXTURE. */
void LibavMovieRegisterTextureDecoder();

#endif
