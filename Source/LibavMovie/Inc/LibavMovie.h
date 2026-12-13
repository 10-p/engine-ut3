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

/** A page's own movie player, for the loading movies: the page shows them over the game, silent. */
struct FLibavPageMovies
{
	/** The page fetches the movie at Path and keeps it; FALSE when it cannot show it. */
	UBOOL (*Prepare)( const TCHAR* Path );
	/** TRUE when the page shows the movie at Path now, looping, until Stop. */
	UBOOL (*Play)( const TCHAR* Path );
	/** The page hides its movie. */
	void (*Stop)();
	/** The picture size of the movie at Path; FALSE while the page does not know it. */
	UBOOL (*Size)( const TCHAR* Path, INT& Width, INT& Height );
	/** A picture over the movie on show until it stops: Width x Height, RGBA (straight alpha), rows top first, at X,Y
	    of the movie's picture taken as FrameWidth x FrameHeight. */
	void (*Overlay)( const BYTE* RGBA, INT Width, INT Height, INT X, INT Y, INT FrameWidth, INT FrameHeight );
};

/** In a page, the loading movies (LoadMapMovies) play in the page's player. */
void LibavMovieSetPageMovies( const FLibavPageMovies& PageMovies );

#endif
