/*=============================================================================
	UnCodecs.h: Movie codec definitions.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef CODECS_H
#define CODECS_H

#ifndef USE_BINK_CODEC
#error UnBuild.h must be included before including this file (UnCodecs.h).
#endif

#if USE_BINK_CODEC
#include "../Bink/Src/UnCodecBink.h"
#else
/**
 * The movie of a TextureMovie decoded by what the build has for it (LibavMovie: FFmpeg's decoders, which read
 * retail's Bink and the open formats). Made by GCreateMovieTextureDecoder; played on the rendering thread.
 */
class FMovieTextureDecoder
{
public:
	virtual ~FMovieTextureDecoder() {}
	/** Takes the movie's bytes (appMalloc'ed; the decoder frees them). */
	virtual UBOOL Open( void* Source, DWORD Size ) = 0;
	virtual UINT GetSizeX() = 0;
	virtual UINT GetSizeY() = 0;
	virtual FLOAT GetFrameRate() = 0;
	virtual FLOAT GetDuration() = 0;
	virtual void Play( UBOOL bLooping, UBOOL bOneFrameOnly ) = 0;
	virtual void Pause( UBOOL bPause ) = 0;
	virtual void Stop() = 0;
	virtual void ResetStream() = 0;
	/** Brings the picture up to the movie's time and draws it into the texture's target. */
	virtual void GetFrame( class FTextureMovieResource* InTextureMovieResource ) = 0;
	virtual void ReleaseDynamicResources() = 0;
};

/** Set by the package that decodes movie textures; NULL: they stay the fallback's black. */
extern FMovieTextureDecoder* (*GCreateMovieTextureDecoder)();

/** The codec retail's movie textures name; it plays them with the build's FMovieTextureDecoder. */
class UCodecMovieBink : public UCodecMovie
{
	DECLARE_CLASS(UCodecMovieBink,UCodecMovie,CLASS_Intrinsic|CLASS_Transient,Engine)

	FMovieTextureDecoder* MovieDecoder;

	virtual UBOOL IsSupported() { return GCreateMovieTextureDecoder != NULL; }
	virtual UINT GetSizeX() { return MovieDecoder ? MovieDecoder->GetSizeX() : 0; }
	virtual UINT GetSizeY() { return MovieDecoder ? MovieDecoder->GetSizeY() : 0; }
	virtual EPixelFormat GetFormat() { return PF_A8R8G8B8; }
	virtual FLOAT GetFrameRate() { return MovieDecoder ? MovieDecoder->GetFrameRate() : 0.f; }
	virtual UBOOL Open( void* Source, DWORD Size );
	virtual void Close();
	virtual void ResetStream() { if( MovieDecoder ) MovieDecoder->ResetStream(); }
	virtual void GetFrame( class FTextureMovieResource* InTextureMovieResource ) { if( MovieDecoder ) MovieDecoder->GetFrame( InTextureMovieResource ); }
	virtual void Play( UBOOL bLooping, UBOOL bOneFrameOnly ) { if( MovieDecoder ) MovieDecoder->Play( bLooping, bOneFrameOnly ); }
	virtual void Pause( UBOOL bPause ) { if( MovieDecoder ) MovieDecoder->Pause( bPause ); }
	virtual void Stop() { if( MovieDecoder ) MovieDecoder->Stop(); }
	virtual void ReleaseDynamicResources() { if( MovieDecoder ) MovieDecoder->ReleaseDynamicResources(); }
	virtual void FinishDestroy() { Close(); Super::FinishDestroy(); }
};
#endif //USE_BINK_CODEC

#endif //CODECS_H




