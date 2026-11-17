/*=============================================================================
	ALAudioMovie.cpp: a movie's sound on the OpenAL device (FMovieAudioStream, Engine/Inc/UnAudio.h).

	One 2D source with a queue of small buffers the movie player fills; the played frames (the processed buffers
	and AL_SAMPLE_OFFSET in the one playing) are the clock the movie's pictures follow. Gain 1: the player mixes
	its tracks with the MovieEffects and MovieVoice volumes itself, as retail's player set Bink's track volumes.
	Used from the thread that plays the movie only; the device's teardown detaches what is still open.
=============================================================================*/

#include "ALAudioPrivate.h"

enum { MOVIE_BUFFER_FRAMES = 2048, MOVIE_BUFFERS = 16 };	// 16 x 2048 = 0.74 s at 44.1 kHz

class FALMovieStream;
/** Streams open on the device, which its teardown detaches. */
static TArray<FALMovieStream*> GALMovieStreams;

class FALMovieStream : public FMovieAudioStream
{
public:
	UBOOL			bAttached;
	ALuint			Source;
	ALuint			Buffers[MOVIE_BUFFERS];
	TArray<ALuint>	Free;
	TArray<INT>		QueuedSizes;	// frames of each queued buffer, oldest first
	INT				Rate, Channels;
	DOUBLE			PlayedBase, LastPlayed;
	INT				Queued;
	UBOOL			bPaused;

	FALMovieStream( INT InRate, INT InChannels )
	:	bAttached(TRUE), Source(0), Rate(InRate), Channels(InChannels), PlayedBase(0.0), LastPlayed(0.0), Queued(0),
		bPaused(FALSE)
	{
		alGenSources( 1, &Source );
		alGenBuffers( MOVIE_BUFFERS, Buffers );
		for( INT i = 0; i < MOVIE_BUFFERS; i++ )
		{
			Free.AddItem( Buffers[i] );
		}
		alSourcei( Source, AL_SOURCE_RELATIVE, AL_TRUE );
		alSource3f( Source, AL_POSITION, 0.f, 0.f, 0.f );
		alSourcef( Source, AL_GAIN, 1.f );
		GALMovieStreams.AddItem( this );
		debugf( NAME_DevAudio, TEXT("Movie sound stream opened (%i Hz, %i channels)"), Rate, Channels );
	}
	void Detach()
	{
		if( !bAttached )
		{
			return;
		}
		alSourceStop( Source );
		alSourcei( Source, AL_BUFFER, 0 );
		alDeleteSources( 1, &Source );
		alDeleteBuffers( MOVIE_BUFFERS, Buffers );
		GALMovieStreams.RemoveItem( this );
		bAttached = FALSE;
	}
	virtual ~FALMovieStream()
	{
		Detach();
		debugf( NAME_DevAudio, TEXT("Movie sound stream closed after %.3f s played"), LastPlayed / Rate );
	}
	/** Takes back the buffers that have played. */
	void Service()
	{
		if( !bAttached )
		{
			return;
		}
		ALint Processed = 0;
		alGetSourcei( Source, AL_BUFFERS_PROCESSED, &Processed );
		while( Processed-- > 0 && QueuedSizes.Num() )
		{
			ALuint Buffer = 0;
			alSourceUnqueueBuffers( Source, 1, &Buffer );
			PlayedBase += QueuedSizes(0);
			Queued -= QueuedSizes(0);
			QueuedSizes.Remove( 0 );
			Free.AddItem( Buffer );
		}
	}
	virtual INT FreeFrames()
	{
		Service();
		return bAttached ? Free.Num() * MOVIE_BUFFER_FRAMES : 0;
	}
	virtual void Write( const SWORD* Pcm, INT Frames )
	{
		Service();
		while( bAttached && Frames > 0 && Free.Num() )
		{
			const INT Count = Min<INT>( Frames, MOVIE_BUFFER_FRAMES );
			ALuint Buffer = Free.Pop();
			alBufferData( Buffer, Channels == 2 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16, Pcm, Count * Channels * sizeof(SWORD), Rate );
			alSourceQueueBuffers( Source, 1, &Buffer );
			QueuedSizes.AddItem( Count );
			Queued += Count;
			Pcm += Count * Channels;
			Frames -= Count;
		}
		Kick();
	}
	/** Starts the source on its first data, or again after the queue ran dry. */
	void Kick()
	{
		if( !bAttached || bPaused )
		{
			return;
		}
		ALint State = AL_STOPPED;
		alGetSourcei( Source, AL_SOURCE_STATE, &State );
		if( State != AL_PLAYING && Queued > 0 )
		{
			alSourcePlay( Source );
		}
	}
	virtual DOUBLE PlayedFrames()
	{
		Service();
		if( !bAttached )
		{
			return LastPlayed;
		}
		ALint Offset = 0;
		alGetSourcei( Source, AL_SAMPLE_OFFSET, &Offset );
		const DOUBLE Played = PlayedBase + (QueuedSizes.Num() ? Min<INT>( Offset, QueuedSizes(0) ) : 0);
		// (never backwards: a buffer can finish between the two queries)
		LastPlayed = Max( LastPlayed, Played );
		Kick();
		return LastPlayed;
	}
	virtual INT QueuedFrames()
	{
		Service();
		return Queued;
	}
	virtual void Pause( UBOOL bPause )
	{
		bPaused = bPause;
		if( !bAttached )
		{
			return;
		}
		if( bPause )
		{
			alSourcePause( Source );
		}
		else
		{
			Kick();
		}
	}
};

FMovieAudioStream* UALAudioDevice::OpenMovieAudio( INT Rate, INT Channels )
{
	if( !SoundContext || Rate <= 0 || Channels < 1 || Channels > 2 )
	{
		return NULL;
	}
	return new FALMovieStream( Rate, Channels );
}

/** Detaches the movie streams still open before the device's sources and context go. */
void ALDetachMovieStreams()
{
	while( GALMovieStreams.Num() )
	{
		GALMovieStreams.Last()->Detach();
	}
}
