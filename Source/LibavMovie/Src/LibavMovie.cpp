/*=============================================================================
	LibavMovie.cpp: the full-screen movie player on FFmpeg's decoders (LibavMovie.h).

	FLibavMovieFile reads one movie through GFileManager and decodes it with libavformat and libavcodec, with no
	thread of its own (libavcodec's frame threads decode VP9 and AV1). Pictures follow the sound's clock (the frames
	the audio device has played), or real time for a silent or looping movie.

	FFullScreenMovieLibav is Epic's movie interface over it, as Epic's Bink player implements it: a rendering-thread
	tickable that draws the movie, the text overlays of the loading screens and the cinematics' subtitles with the
	engine's canvas; the startup sequence ([FullScreenMovie] StartupMovies, the last one looping, a stop waiting for
	the ones before it); the skippable movies (SkippableMovies) a key or a click ends. The sound tracks are mixed as
	retail's player had Bink mix them: a movie of six tracks or more plays tracks 0 to 4 (left, right, left, right,
	centre) and the dialogue track of the language (5 English, 6 French, 7 Italian, 8 German, 9 Spanish) in the
	centre; other movies play every track in the centre. The mix tracks take the MovieEffects volume, the dialogue
	MovieVoice (the sound groups of the inis).
=============================================================================*/

// (FFmpeg's structs laid out as its libraries were compiled: the Windows builds default to 4-byte packing)
#pragma pack(push,8)
extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
#pragma pack(pop)

#include "EnginePrivate.h"
#include "EngineAudioDeviceClasses.h"
#include "UnCodecs.h"
#include "LibavMovie.h"

/** The volume of every sound of a sound group is scaled by it (UnAudio.cpp): 0 while a movie plays. */
extern FLOAT GGlobalAudioMultiplier;

/** Seconds of sound kept queued on the audio device ahead of what plays. */
#define LIBAV_SOUND_AHEAD	0.5
/** Video packets kept waiting at most while the sound reads ahead. */
#define LIBAV_MAX_VIDEO_PACKETS	240

/*-----------------------------------------------------------------------------
	FLibavMovieFile.
-----------------------------------------------------------------------------*/

/** libavformat reads the movie through an archive of the engine's file manager (case, the published folders). */
static int LibavRead( void* Opaque, uint8_t* Buffer, int Size )
{
	FArchive* Ar = (FArchive*)Opaque;
	const INT Remaining = Ar->TotalSize() - Ar->Tell();
	if( Remaining <= 0 )
	{
		return AVERROR_EOF;
	}
	const INT Count = Min<INT>( Size, Remaining );
	Ar->Serialize( Buffer, Count );
	return Ar->IsError() ? AVERROR(EIO) : Count;
}

static int64_t LibavSeek( void* Opaque, int64_t Offset, int Whence )
{
	FArchive* Ar = (FArchive*)Opaque;
	if( Whence & AVSEEK_SIZE )
	{
		return Ar->TotalSize();
	}
	Whence &= ~AVSEEK_FORCE;
	const int64_t Position = Whence == SEEK_SET ? Offset : (Whence == SEEK_CUR ? Ar->Tell() + Offset : Ar->TotalSize() + Offset);
	if( Position < 0 || Position > Ar->TotalSize() )
	{
		return AVERROR(EINVAL);
	}
	Ar->Seek( (INT)Position );
	return Position;
}

/** The game's language as retail's player numbered it for the dialogue track (0: English and every other). */
static INT LibavLanguageIndex()
{
	const FString Lang = appGetLanguageExt();
	static const TCHAR* Languages[] = { TEXT("FRA"), TEXT("ITA"), TEXT("DEU"), TEXT("ESN"), TEXT("ESM"), TEXT("JPN") };
	for( INT i = 0; i < ARRAY_COUNT(Languages); i++ )
	{
		if( appStricmp( *Lang, Languages[i] ) == 0 )
		{
			return i + 1;
		}
	}
	return 0;
}

/** One sound track of the mix: its decoder, its conversion to float at the mix's rate, its pan and volume. */
struct FLibavTrack
{
	INT				Stream;
	AVCodecContext*	Codec;
	SwrContext*		Resampler;
	INT				Channels;		// 1 or 2 after the conversion
	INT				Pan;			// Bink's: 0 left, 32768 centre, 65535 right
	UBOOL			bVoice;			// the dialogue: MovieVoice (else MovieEffects)
	TArray<FLOAT>	Pending;		// converted frames not yet mixed, interleaved
	UBOOL			bDrained;		// the decoder has given its last frame

	FLibavTrack() : Stream(-1), Codec(NULL), Resampler(NULL), Channels(1), Pan(32768), bVoice(FALSE), bDrained(FALSE) {}
	INT PendingFrames() const { return Pending.Num() / Channels; }
};

class FLibavMovieFile
{
public:
	FLibavMovieFile()
	:	Ar(NULL), Format(NULL), Io(NULL), VideoStream(-1), VideoCodec(NULL), Scaler(NULL), Next(NULL), Work(NULL),
		bHaveNext(FALSE), NextTime(0.0), Width(0), Height(0), Revision(0), Frame(-1), FrameDuration(1.0 / 30.0),
		PassOffset(0.0), PassLength(0.0), LastPictureTime(-1.0), FirstPts(AV_NOPTS_VALUE), bDemuxEnded(FALSE),
		bVideoFlushed(FALSE), bVideoDrained(FALSE), bLoop(FALSE), AudioStreams(0), Sound(NULL), MixRate(0), bSoundDone(FALSE),
		bMuted(FALSE), EffectsVolume(0.7f), VoiceVolume(0.7f), WallStart(0.0), bWallFromSound(FALSE), WallBase(0.0),
		bPaused(FALSE), PauseStart(0.0), PausedTotal(0.0)
	{}
	~FLibavMovieFile() { Close(); }

	/**
	 * Opens a movie.
	 *
	 * @param Path			the file
	 * @param bInLoop		frame 0 follows the last frame
	 * @param AudioDevice	where to play its sound (NULL: silent, on real time)
	 */
	UBOOL Open( const FString& Path, UBOOL bInLoop, UAudioDevice* AudioDevice, FLOAT InEffectsVolume, FLOAT InVoiceVolume )
	{
		FArchive* FileAr = GFileManager->CreateFileReader( *Path );
		if( !FileAr )
		{
			debugf( NAME_Warning, TEXT("Movie: cannot open %s"), *Path );
			return FALSE;
		}
		return OpenArchive( FileAr, Path, bInLoop, AudioDevice, InEffectsVolume, InVoiceVolume );
	}

	/** The same from an archive the movie file keeps and deletes (a movie texture's bytes); Path names it. */
	UBOOL OpenArchive( FArchive* InAr, const FString& Path, UBOOL bInLoop, UAudioDevice* AudioDevice, FLOAT InEffectsVolume, FLOAT InVoiceVolume )
	{
		bLoop = bInLoop;
		EffectsVolume = Clamp( InEffectsVolume, 0.f, 1.f );
		VoiceVolume = Clamp( InVoiceVolume, 0.f, 1.f );
		Ar = InAr;
		const INT IoSize = 65536;
		BYTE* IoBuffer = (BYTE*)av_malloc( IoSize );
		Io = avio_alloc_context( IoBuffer, IoSize, 0, Ar, LibavRead, NULL, LibavSeek );
		Format = avformat_alloc_context();
		Format->pb = Io;
		Format->flags |= AVFMT_FLAG_CUSTOM_IO;
		// (the name helps the probe: an extension names the container)
		if( avformat_open_input( &Format, TCHAR_TO_ANSI( *FFilename(Path).GetCleanFilename() ), NULL, NULL ) < 0 )
		{
			Format = NULL;
			debugf( NAME_Warning, TEXT("Movie: %s is no container FFmpeg reads"), *Path );
			return FALSE;
		}
		if( avformat_find_stream_info( Format, NULL ) < 0 )
		{
			debugf( NAME_Warning, TEXT("Movie: %s: no stream information"), *Path );
			return FALSE;
		}
		VideoStream = av_find_best_stream( Format, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0 );
		if( VideoStream < 0 || !OpenVideo() )
		{
			debugf( NAME_Warning, TEXT("Movie: %s has no picture this build decodes"), *Path );
			return FALSE;
		}
		if( AudioDevice )
		{
			OpenSound( AudioDevice );
		}
		Work = av_frame_alloc();
		Next = av_frame_alloc();
		WallStart = appSeconds();
		debugf( NAME_Log, TEXT("Movie: %s: %s %ix%i at %.3f frames a second, %i sound tracks, %i mixed%s (MovieEffects %.2f, MovieVoice %.2f)%s"),
			*Path, ANSI_TO_TCHAR(VideoCodec->codec->name), VideoCodec->width, VideoCodec->height, 1.0 / FrameDuration, AudioStreams,
			Tracks.Num(), Sound ? TEXT("") : TEXT(" silent"), EffectsVolume, VoiceVolume, bLoop ? TEXT(", looping") : TEXT("") );
		return TRUE;
	}

	void Close()
	{
		for( INT i = 0; i < Tracks.Num(); i++ )
		{
			avcodec_free_context( &Tracks(i).Codec );
			swr_free( &Tracks(i).Resampler );
		}
		Tracks.Empty();
		for( INT i = 0; i < VideoPackets.Num(); i++ )
		{
			av_packet_free( &VideoPackets(i) );
		}
		VideoPackets.Empty();
		if( Sound )
		{
			delete Sound;
			Sound = NULL;
		}
		av_frame_free( &Work );
		av_frame_free( &Next );
		avcodec_free_context( &VideoCodec );
		sws_freeContext( Scaler );
		Scaler = NULL;
		if( Format )
		{
			avformat_close_input( &Format );
		}
		if( Io )
		{
			av_freep( &Io->buffer );
			avio_context_free( &Io );
		}
		delete Ar;
		Ar = NULL;
	}

	/**
	 * Brings the picture up to the movie's clock and keeps the sound fed.
	 *
	 * @return FALSE once the movie has ended (never for a looping one)
	 */
	UBOOL Advance()
	{
		FeedSound();
		const DOUBLE Clock = GetClock();
		UBOOL bNewPicture = FALSE;
		for( ;; )
		{
			if( !bHaveNext && !DecodePicture() )
			{
				break;
			}
			if( NextTime > Clock && Frame >= 0 )
			{
				break;
			}
			// (a picture whose time has come; a later one due too replaces it without being converted)
			av_frame_unref( Work );
			av_frame_move_ref( Work, Next );
			bHaveNext = FALSE;
			LastPictureTime = NextTime;
			Frame++;
			bNewPicture = TRUE;
		}
		if( bNewPicture )
		{
			Convert( Work );
		}
		if( bHaveNext || !bVideoDrained )
		{
			return TRUE;
		}
		// the last picture shows for its duration, and the sound plays out
		if( Clock < LastPictureTime + FrameDuration )
		{
			return TRUE;
		}
		return Sound && !bLoop && (!bSoundDone || Sound->QueuedFrames() > 0) ? TRUE : FALSE;
	}

	void SetMuted( UBOOL bInMuted ) { bMuted = bInMuted; }
	void SetLoop( UBOOL bInLoop ) { bLoop = bInLoop; }
	INT GetCodedSizeX() const { return VideoCodec ? VideoCodec->width : 0; }
	INT GetCodedSizeY() const { return VideoCodec ? VideoCodec->height : 0; }
	FLOAT GetFrameRate() const { return FrameDuration > 0.0 ? (FLOAT)(1.0 / FrameDuration) : 0.f; }
	FLOAT GetDuration() const { return Format && Format->duration > 0 ? (FLOAT)(Format->duration / (DOUBLE)AV_TIME_BASE) : 0.f; }

	/** Back to the first picture, the clock at 0 (a silent movie: movie textures). */
	void Rewind()
	{
		if( !Format || av_seek_frame( Format, -1, 0, AVSEEK_FLAG_BACKWARD ) < 0 )
		{
			return;
		}
		avcodec_flush_buffers( VideoCodec );
		for( INT i = 0; i < VideoPackets.Num(); i++ )
		{
			av_packet_free( &VideoPackets(i) );
		}
		VideoPackets.Empty();
		bHaveNext = FALSE;
		Frame = -1;
		PassOffset = PassLength = 0.0;
		LastPictureTime = -1.0;
		bDemuxEnded = bVideoFlushed = bVideoDrained = FALSE;
		WallStart = appSeconds();
		PausedTotal = 0.0;
		if( bPaused )
		{
			PauseStart = WallStart;
		}
	}

	void Pause( UBOOL bPause )
	{
		if( bPause == bPaused )
		{
			return;
		}
		bPaused = bPause;
		if( bPause )
		{
			PauseStart = appSeconds();
		}
		else
		{
			PausedTotal += appSeconds() - PauseStart;
		}
		if( Sound )
		{
			Sound->Pause( bPause );
		}
	}

	DOUBLE GetClock()
	{
		if( Sound && !bLoop && !bWallFromSound )
		{
			const DOUBLE SoundTime = Sound->PlayedFrames() / MixRate;
			if( bSoundDone && Sound->QueuedFrames() == 0 )
			{
				// (the sound has ended: the pictures go on in real time from there)
				bWallFromSound = TRUE;
				WallBase = appSeconds() - SoundTime;
			}
			return SoundTime;
		}
		const DOUBLE Now = bPaused ? PauseStart : appSeconds();
		return Now - (bWallFromSound ? WallBase : WallStart) - PausedTotal;
	}

	INT				Width, Height;
	TArray<BYTE>	BGRA;			// the picture shown, Width x Height, rows from the top
	INT				Revision;		// counts the pictures converted into BGRA
	INT				Frame;			// the picture shown, from 0 (counting on through loops)

private:
	FArchive*			Ar;
	AVFormatContext*	Format;
	AVIOContext*		Io;
	// pictures
	INT					VideoStream;
	AVCodecContext*		VideoCodec;
	SwsContext*			Scaler;
	TArray<AVPacket*>	VideoPackets;	// read, not yet given to the decoder
	AVFrame*			Next;			// decoded, not yet due
	AVFrame*			Work;
	UBOOL				bHaveNext;
	DOUBLE				NextTime;
	DOUBLE				FrameDuration;
	DOUBLE				PassOffset;		// movie time at which the current pass started (looping)
	DOUBLE				PassLength;		// of the pass that ended
	DOUBLE				LastPictureTime;
	int64_t				FirstPts;
	UBOOL				bDemuxEnded, bVideoFlushed, bVideoDrained, bLoop;
	// sound
	INT					AudioStreams;
	TArray<FLibavTrack>	Tracks;
	FMovieAudioStream*	Sound;
	INT					MixRate;
	UBOOL				bSoundDone, bMuted;
	FLOAT				EffectsVolume, VoiceVolume;
	TArray<SWORD>		Mix;
	// clock
	DOUBLE				WallStart;
	UBOOL				bWallFromSound;
	DOUBLE				WallBase;
	UBOOL				bPaused;
	DOUBLE				PauseStart, PausedTotal;

	UBOOL OpenVideo()
	{
		AVStream* Stream = Format->streams[VideoStream];
		const AVCodec* Decoder = avcodec_find_decoder( Stream->codecpar->codec_id );
		if( !Decoder )
		{
			return FALSE;
		}
		VideoCodec = avcodec_alloc_context3( Decoder );
		avcodec_parameters_to_context( VideoCodec, Stream->codecpar );
		// libavcodec's frame threads (VP9, AV1, Theora); Bink decodes on this thread
#if PLATFORM_WEB
		VideoCodec->thread_count = 2;
#else
		VideoCodec->thread_count = Clamp<INT>( GNumHardwareThreads - 1, 1, 4 );
#endif
		VideoCodec->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
		if( avcodec_open2( VideoCodec, Decoder, NULL ) < 0 )
		{
			return FALSE;
		}
		AVRational Rate = Stream->avg_frame_rate.num ? Stream->avg_frame_rate : Stream->r_frame_rate;
		if( Rate.num > 0 && Rate.den > 0 )
		{
			FrameDuration = av_q2d( av_inv_q( Rate ) );
		}
		return TRUE;
	}

	void OpenSound( UAudioDevice* AudioDevice )
	{
		TArray<INT> Streams;
		for( UINT i = 0; i < Format->nb_streams; i++ )
		{
			if( Format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO )
			{
				Streams.AddItem( i );
			}
		}
		AudioStreams = Streams.Num();
		if( Streams.Num() >= 6 )
		{
			// retail: tracks 0 to 4 and the language's dialogue track, 5 + its index (English when the movie lacks it)
			static const INT Pans[5] = { 0, 65535, 0, 65535, 32768 };
			INT Dialogue = 5 + LibavLanguageIndex();
			if( Dialogue >= Streams.Num() )
			{
				Dialogue = 5;
			}
			for( INT i = 0; i < 5; i++ )
			{
				AddTrack( Streams(i), Pans[i], FALSE );
			}
			AddTrack( Streams(Dialogue), 32768, TRUE );
		}
		else
		{
			for( INT i = 0; i < Streams.Num(); i++ )
			{
				AddTrack( Streams(i), 32768, FALSE );
			}
		}
		if( Tracks.Num() == 0 )
		{
			return;
		}
		Sound = AudioDevice->OpenMovieAudio( MixRate, 2 );
		if( !Sound )
		{
			// (the device cannot stream: silent, on real time)
			for( INT i = 0; i < Tracks.Num(); i++ )
			{
				avcodec_free_context( &Tracks(i).Codec );
				swr_free( &Tracks(i).Resampler );
			}
			Tracks.Empty();
		}
	}

	void AddTrack( INT StreamIndex, INT Pan, UBOOL bVoice )
	{
		AVCodecParameters* Par = Format->streams[StreamIndex]->codecpar;
		const AVCodec* Decoder = avcodec_find_decoder( Par->codec_id );
		if( !Decoder )
		{
			debugf( NAME_Warning, TEXT("Movie: no decoder for sound track %i (%s)"), StreamIndex, ANSI_TO_TCHAR(avcodec_get_name( Par->codec_id )) );
			return;
		}
		FLibavTrack Track;
		Track.Stream = StreamIndex;
		Track.Pan = Pan;
		Track.bVoice = bVoice;
		Track.Codec = avcodec_alloc_context3( Decoder );
		avcodec_parameters_to_context( Track.Codec, Par );
		if( avcodec_open2( Track.Codec, Decoder, NULL ) < 0 )
		{
			avcodec_free_context( &Track.Codec );
			return;
		}
		if( MixRate == 0 )
		{
			MixRate = Track.Codec->sample_rate;
		}
		Track.Channels = Track.Codec->ch_layout.nb_channels >= 2 ? 2 : 1;
		AVChannelLayout OutLayout;
		av_channel_layout_default( &OutLayout, Track.Channels );
		if( swr_alloc_set_opts2( &Track.Resampler, &OutLayout, AV_SAMPLE_FMT_FLT, MixRate, &Track.Codec->ch_layout,
				Track.Codec->sample_fmt, Track.Codec->sample_rate, 0, NULL ) < 0 || swr_init( Track.Resampler ) < 0 )
		{
			avcodec_free_context( &Track.Codec );
			swr_free( &Track.Resampler );
			return;
		}
		Tracks.AddItem( Track );
	}

	/** Reads the next packet: a picture's waits for its decoder, a sound track's is decoded at once. FALSE at the end. */
	UBOOL ReadPacket()
	{
		if( bDemuxEnded )
		{
			return FALSE;
		}
		AVPacket* Packet = av_packet_alloc();
		if( av_read_frame( Format, Packet ) < 0 )
		{
			av_packet_free( &Packet );
			bDemuxEnded = TRUE;
			for( INT i = 0; i < Tracks.Num(); i++ )
			{
				DecodeSound( Tracks(i), NULL );
				Tracks(i).bDrained = TRUE;
			}
			return FALSE;
		}
		if( Packet->stream_index == VideoStream )
		{
			VideoPackets.AddItem( Packet );
			return TRUE;
		}
		for( INT i = 0; i < Tracks.Num(); i++ )
		{
			if( Tracks(i).Stream == Packet->stream_index )
			{
				DecodeSound( Tracks(i), Packet );
				break;
			}
		}
		av_packet_free( &Packet );
		return TRUE;
	}

	/** Decodes a sound packet (NULL: the end) into the track's pending frames. */
	void DecodeSound( FLibavTrack& Track, AVPacket* Packet )
	{
		if( avcodec_send_packet( Track.Codec, Packet ) < 0 && Packet )
		{
			return;
		}
		AVFrame* Decoded = av_frame_alloc();
		for( ;; )
		{
			const int Result = avcodec_receive_frame( Track.Codec, Decoded );
			if( Result == AVERROR_EOF )
			{
				Track.bDrained = TRUE;
				break;
			}
			if( Result < 0 )
			{
				break;
			}
			const INT MaxOut = swr_get_out_samples( Track.Resampler, Decoded->nb_samples );
			if( MaxOut <= 0 )
			{
				av_frame_unref( Decoded );
				continue;
			}
			const INT Start = Track.Pending.Num();
			Track.Pending.Add( MaxOut * Track.Channels );
			uint8_t* Out = (uint8_t*)&Track.Pending(Start);
			const INT Got = swr_convert( Track.Resampler, &Out, MaxOut, (const uint8_t**)Decoded->extended_data, Decoded->nb_samples );
			Track.Pending.Remove( Start + Max(Got, 0) * Track.Channels, (MaxOut - Max(Got, 0)) * Track.Channels );
			av_frame_unref( Decoded );
		}
		av_frame_free( &Decoded );
	}

	/** Mixes the tracks to stereo and gives the device what it can take, keeping LIBAV_SOUND_AHEAD queued. */
	void FeedSound()
	{
		if( !Sound || bSoundDone )
		{
			return;
		}
		const INT Wanted = appTrunc( LIBAV_SOUND_AHEAD * MixRate );
		while( Sound->QueuedFrames() < Wanted )
		{
			const INT Free = Sound->FreeFrames();
			if( Free <= 0 )
			{
				break;
			}
			// what can be mixed now: the least any track still decoding has; drained tracks give what they have left
			UBOOL bAnyDecoding = FALSE;
			INT Ready = MAXINT, MostPending = 0;
			for( INT i = 0; i < Tracks.Num(); i++ )
			{
				MostPending = Max( MostPending, Tracks(i).PendingFrames() );
				if( !Tracks(i).bDrained )
				{
					bAnyDecoding = TRUE;
					Ready = Min( Ready, Tracks(i).PendingFrames() );
				}
			}
			if( !bAnyDecoding )
			{
				Ready = MostPending;
				if( Ready == 0 )
				{
					bSoundDone = TRUE;
					break;
				}
			}
			if( Ready == 0 )
			{
				// a track needs more: read on (a picture's packet waits for its decoder, up to a point)
				if( VideoPackets.Num() >= LIBAV_MAX_VIDEO_PACKETS || (!ReadPacket() && !bDemuxEnded) )
				{
					break;
				}
				continue;
			}
			MixTracks( Min( Ready, Free ) );
		}
	}

	void MixTracks( INT Count )
	{
		Mix.Empty( Count * 2 );
		Mix.Add( Count * 2 );
		for( INT f = 0; f < Count; f++ )
		{
			FLOAT Left = 0.f, Right = 0.f;
			for( INT i = 0; i < Tracks.Num(); i++ )
			{
				const FLibavTrack& Track = Tracks(i);
				if( f >= Track.PendingFrames() )
				{
					continue;
				}
				// Bink's pan: the far side fades as the track moves off the centre
				const FLOAT Volume = bMuted ? 0.f : (Track.bVoice ? VoiceVolume : EffectsVolume);
				const FLOAT GainL = Volume * (Track.Pan <= 32768 ? 1.f : (65536 - Track.Pan) / 32768.f);
				const FLOAT GainR = Volume * (Track.Pan >= 32768 ? 1.f : Track.Pan / 32768.f);
				if( Track.Channels == 2 )
				{
					Left += Track.Pending(f * 2) * GainL;
					Right += Track.Pending(f * 2 + 1) * GainR;
				}
				else
				{
					Left += Track.Pending(f) * GainL;
					Right += Track.Pending(f) * GainR;
				}
			}
			Mix(f * 2) = (SWORD)Clamp<INT>( appTrunc( Left * 32767.f ), -32768, 32767 );
			Mix(f * 2 + 1) = (SWORD)Clamp<INT>( appTrunc( Right * 32767.f ), -32768, 32767 );
		}
		for( INT i = 0; i < Tracks.Num(); i++ )
		{
			FLibavTrack& Track = Tracks(i);
			Track.Pending.Remove( 0, Min( Count, Track.PendingFrames() ) * Track.Channels );
		}
		Sound->Write( &Mix(0), Count );
	}

	/** Decodes the next picture into Next. FALSE when there is none (the end of a movie that does not loop). */
	UBOOL DecodePicture()
	{
		for( ;; )
		{
			const int Result = avcodec_receive_frame( VideoCodec, Next );
			if( Result == 0 )
			{
				const int64_t Pts = Next->best_effort_timestamp != AV_NOPTS_VALUE ? Next->best_effort_timestamp : Next->pts;
				if( FirstPts == AV_NOPTS_VALUE && Pts != AV_NOPTS_VALUE )
				{
					FirstPts = Pts;
				}
				const DOUBLE Time = Pts != AV_NOPTS_VALUE ? (Pts - FirstPts) * av_q2d( Format->streams[VideoStream]->time_base )
					: (LastPictureTime < PassOffset ? 0.0 : LastPictureTime - PassOffset + FrameDuration);
				NextTime = PassOffset + Time;
				PassLength = Max( PassLength, Time + FrameDuration );
				bHaveNext = TRUE;
				return TRUE;
			}
			if( Result == AVERROR_EOF )
			{
				if( bLoop && PassLength > 0.0 && Restart() )
				{
					continue;
				}
				bVideoDrained = TRUE;
				return FALSE;
			}
			if( Result != AVERROR(EAGAIN) )
			{
				ANSICHAR Error[128] = "";
				av_strerror( Result, Error, sizeof(Error) );
				debugf( NAME_Warning, TEXT("Movie: the picture decoder stopped: %s"), ANSI_TO_TCHAR(Error) );
				bVideoDrained = TRUE;
				return FALSE;
			}
			if( VideoPackets.Num() )
			{
				AVPacket* Packet = VideoPackets(0);
				VideoPackets.Remove( 0 );
				avcodec_send_packet( VideoCodec, Packet );
				av_packet_free( &Packet );
				continue;
			}
			if( !ReadPacket() )
			{
				if( bVideoFlushed )
				{
					bVideoDrained = TRUE;
					return FALSE;
				}
				avcodec_send_packet( VideoCodec, NULL );
				bVideoFlushed = TRUE;
			}
		}
	}

	/** Back to the start for the next pass of a looping movie. */
	UBOOL Restart()
	{
		if( av_seek_frame( Format, -1, 0, AVSEEK_FLAG_BACKWARD ) < 0 && avformat_seek_file( Format, -1, 0, 0, 0, 0 ) < 0 )
		{
			return FALSE;
		}
		avcodec_flush_buffers( VideoCodec );
		for( INT i = 0; i < Tracks.Num(); i++ )
		{
			avcodec_flush_buffers( Tracks(i).Codec );
			Tracks(i).bDrained = FALSE;
		}
		PassOffset += PassLength;
		PassLength = 0.0;
		bDemuxEnded = bVideoFlushed = FALSE;
		return TRUE;
	}

	void Convert( AVFrame* Picture )
	{
		Width = Picture->width;
		Height = Picture->height;
		Scaler = sws_getCachedContext( Scaler, Width, Height, (AVPixelFormat)Picture->format, Width, Height, AV_PIX_FMT_BGRA,
			SWS_POINT, NULL, NULL, NULL );
		if( !Scaler )
		{
			return;
		}
		const int Space = Picture->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_ITU601;
		sws_setColorspaceDetails( Scaler, sws_getCoefficients( Space ), Picture->color_range == AVCOL_RANGE_JPEG ? 1 : 0,
			sws_getCoefficients( SWS_CS_DEFAULT ), 1, 0, 1 << 16, 1 << 16 );
		if( BGRA.Num() != Width * Height * 4 )
		{
			BGRA.Empty( Width * Height * 4 );
			BGRA.Add( Width * Height * 4 );
		}
		uint8_t* Destination[1] = { &BGRA(0) };
		const int DestinationStride[1] = { Width * 4 };
		sws_scale( Scaler, Picture->data, Picture->linesize, 0, Height, Destination, DestinationStride );
		Revision++;
	}
};

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

/** The movie's picture as a texture the canvas draws (with a gamma of 1: the picture's own values reach the screen).
    It lives as long as the player; a picture of another size replaces it and the one before goes a frame later. (A
    texture deleted right after the frame that drew with it made the next scene's resolve hang in Mesa's software
    renderer, llvmpipe: every time under wine, now and then on Linux.) */
class FLibavMovieTexture : public FTexture
{
public:
	FTexture2DRHIRef Texture2D;
	FTexture2DRHIRef Retired;
	UINT SizeX, SizeY;

	FLibavMovieTexture() : SizeX(0), SizeY(0) {}
	virtual UINT GetSizeX() const { return SizeX; }
	virtual UINT GetSizeY() const { return SizeY; }

	void Upload( const BYTE* Pixels, UINT InSizeX, UINT InSizeY )
	{
		Retired.SafeRelease();
		if( !IsValidRef(Texture2D) || InSizeX != SizeX || InSizeY != SizeY )
		{
			Retired = Texture2D;
			Release();
			Texture2D = RHICreateTexture2D( InSizeX, InSizeY, PF_A8R8G8B8, 1, TexCreate_Dynamic | TexCreate_NoTiling, NULL );
			TextureRHI = Texture2D;
			FSamplerStateInitializerRHI Sampler = { SF_Linear, AM_Clamp, AM_Clamp, AM_Clamp, MIPBIAS_None };
			SamplerStateRHI = RHICreateSamplerState( Sampler );
			SizeX = InSizeX;
			SizeY = InSizeY;
		}
		UINT Stride = 0;
		BYTE* Dest = (BYTE*)RHILockTexture2D( Texture2D, 0, TRUE, Stride, FALSE );
		if( Dest )
		{
			for( UINT Row = 0; Row < SizeY; Row++ )
			{
				appMemcpy( Dest + Row * Stride, Pixels + Row * SizeX * 4, SizeX * 4 );
			}
		}
		RHIUnlockTexture2D( Texture2D, 0, FALSE );
	}

	void Release()
	{
		Texture2D.SafeRelease();
		TextureRHI.SafeRelease();
		SamplerStateRHI.SafeRelease();
		SizeX = SizeY = 0;
	}
};

/** The viewport's back buffer as the canvas's render target (the viewport's own surface is set by its own drawing).
    Gamma: what the canvas writes its colours with; 0, the display's. */
class FLibavBackBuffer : public FRenderTarget
{
public:
	FSurfaceRHIRef Surface;
	UINT SizeX, SizeY;
	FLOAT Gamma;
	FLibavBackBuffer() : SizeX(0), SizeY(0), Gamma(0.f) {}
	virtual const FSurfaceRHIRef& GetRenderTargetSurface() const { return Surface; }
	virtual UINT GetSizeX() const { return SizeX; }
	virtual UINT GetSizeY() const { return SizeY; }
	virtual FLOAT GetDisplayGamma() const { return Gamma > 0.f ? Gamma : FRenderTarget::GetDisplayGamma(); }
};

/** A text overlay of a loading screen (UEngine::AddOverlay): places in 0..1 of the movie's picture. */
struct FLibavOverlay
{
	UFont*	Font;
	FString	Text;
	FLOAT	X, Y, ScaleX, ScaleY;
	UBOOL	bIsCentered, bIsWrapped;
	FLOAT	WrapWidth;
};

/** The overlays as a picture for a page to lay over its movie (FLibavPageMovies::Overlay): RGBA, straight alpha,
    rows top first, Width x Height at X,Y of the movie's frame of FrameWidth x FrameHeight. */
struct FLibavOverlayPicture
{
	TArray<BYTE>	RGBA;
	INT		Width, Height, X, Y, FrameWidth, FrameHeight;
	FLibavOverlayPicture() : Width(0), Height(0), X(0), Y(0), FrameWidth(0), FrameHeight(0) {}
};

/** Where a picture of Aspect (width over height) shows in a viewport of SizeX x SizeY: as large as fits, centred. */
static void LibavFitFrame( UINT SizeX, UINT SizeY, FLOAT Aspect, FLOAT& FrameX, FLOAT& FrameY, FLOAT& FrameW, FLOAT& FrameH )
{
	FrameX = 0.f;
	FrameY = 0.f;
	FrameW = SizeX;
	FrameH = SizeY;
	if( (FLOAT)SizeX / SizeY < Aspect )
	{
		FrameH = SizeX / Aspect;
		FrameY = (SizeY - FrameH) * 0.5f;
	}
	else
	{
		FrameW = SizeY * Aspect;
		FrameX = (SizeX - FrameW) * 0.5f;
	}
}

/** A subtitle of a cinematic (Movies/<Name>.txt): from, to (milliseconds) and the key in Subtitles.int. */
struct FLibavSubtitle
{
	INT		Start, Stop;
	FString	Key;
};

/** A movie of the startup sequence. */
struct FLibavStartupMovie
{
	FString	Name, Path;
	UBOOL	bSkippable;
};

/** Movies/<Name> with the first extension found ("" when there is none); a total conversion's (-mod=<folder>) own
    movie of that name first. */
static FString LibavLocateMovie( const FString& Name )
{
	static const TCHAR* Extensions[] = { TEXT(".bik"), TEXT(".webm"), TEXT(".mkv"), TEXT(".ogv"), TEXT(".ogg") };
	const FString ModDir = appModDir();
	const FString Bases[2] = { ModDir.Len() > 0 ? ModDir + TEXT("Movies") PATH_SEPARATOR + Name : FString(),
		appGameDir() + TEXT("Movies") PATH_SEPARATOR + Name };
	for( INT b = 0; b < ARRAY_COUNT(Bases); b++ )
	{
		for( INT i = 0; i < ARRAY_COUNT(Extensions) && Bases[b].Len() > 0; i++ )
		{
			if( GFileManager->FileSize( *(Bases[b] + Extensions[i]) ) > 0 )
			{
				return Bases[b] + Extensions[i];
			}
		}
	}
	return FString();
}

/** The page's player for the loading movies (LibavMovieSetPageMovies); none outside a page. */
static FLibavPageMovies GLibavPageMovies = { NULL, NULL, NULL, NULL, NULL };

/*-----------------------------------------------------------------------------
	FFullScreenMovieLibav.
-----------------------------------------------------------------------------*/

class FFullScreenMovieLibav : public FFullScreenMovieSupport
{
public:
	FFullScreenMovieLibav( UBOOL bInUseSound )
	:	FFullScreenMovieSupport( TRUE ), bUseSound(bInUseSound), CurrentFrame(-1), Movie(NULL), Viewport(NULL),
		AudioDevice(NULL), EffectsVolume(0.7f), VoiceVolume(0.7f), bSkippable(FALSE), bMuted(FALSE), StartupStep(-1),
		bWaitingForEndOfRequiredMovies(FALSE), UploadedRevision(-1), LastDrawTime(0.0), LastSizeX(0), LastSizeY(0),
		bRedraw(FALSE), bGameSilenced(FALSE), bPageMovie(FALSE), bPageStopPending(FALSE)
	{
		MovieFinishEvent = GSynchronizeFactory->CreateSynchEvent( TRUE );
		MovieFinishEvent->Trigger();
		TMultiMap<FString,FString>* Section = GConfig->GetSectionPrivate( TEXT("FullScreenMovie"), FALSE, TRUE, GEngineIni );
		if( Section )
		{
			for( TMultiMap<FString,FString>::TIterator It(*Section); It; ++It )
			{
				if( It.Key() == TEXT("StartupMovies") )
				{
					StartupMovieNames.AddItem( It.Value() );
				}
				else if( It.Key() == TEXT("SkippableMovies") )
				{
					SkippableMovieNames.AddItem( It.Value() );
				}
				else if( It.Key() == TEXT("LoadMapMovies") )
				{
					LoadMapMovieNames.AddItem( It.Value() );
				}
			}
		}
	}

	// FTickableObject interface.

	virtual void Tick( FLOAT DeltaTime )
	{
		// (a page has no rendering thread: this runs on the game thread, after the frame the game drew again)
		if( bPageStopPending )
		{
			bPageStopPending = FALSE;
			GLibavPageMovies.Stop();
		}
		if( !Movie )
		{
			return;
		}
		if( !Movie->Advance() )
		{
			StopCurrentAndPlayNext( TRUE );
			return;
		}
		CurrentFrame = Movie->Frame;
		Draw();
	}

	virtual UBOOL IsTickable() const
	{
		return Movie != NULL || bPageStopPending;
	}

	// FViewportClient interface.

	virtual UBOOL InputKey( FViewport* InViewport, INT ControllerId, FName Key, EInputEvent Event, FLOAT AmountDepressed = 1.f, UBOOL bGamepad = FALSE )
	{
		if( Event != IE_Pressed || !GIsRunning || MovieFinishEvent->Wait( 0 ) )
		{
			return FALSE;
		}
		if( Key == KEY_Escape || Key == KEY_LeftMouseButton || Key == KEY_Enter || Key == KEY_SpaceBar ||
			Key == KEY_XboxTypeS_A || Key == KEY_XboxTypeS_Start || Key == KEY_XboxTypeS_Back )
		{
			ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER( LibavSkipMovie, FFullScreenMovieLibav*, Player, this,
			{
				Player->SkipMovie();
			});
			return TRUE;
		}
		return FALSE;
	}

	// FFullScreenMovieSupport interface.

	virtual void GameThreadPlayMovie( EMovieMode InMovieMode, const TCHAR* MovieFilename, INT StartFrame = 0 )
	{
		if( !MovieFinishEvent->Wait( 0 ) )
		{
			debugf( NAME_Log, TEXT("Movie: %s is playing; not starting %s"), *GameThreadMovieName, MovieFilename );
			return;
		}
		GameThreadMovieName = FFilename( MovieFilename ).GetBaseFilename();
		const FString Path = LocateMovie( GameThreadMovieName );
		if( Path.Len() == 0 )
		{
			debugf( NAME_Log, TEXT("Movie: no movie %s in %sMovies"), *GameThreadMovieName, *appGameDir() );
			return;
		}
		if( !GameThreadPrepare() )
		{
			return;
		}
		const UBOOL bIsSkippable = SkippableMovieNames.FindItemIndex( GameThreadMovieName ) != INDEX_NONE &&
			(!GWorld || GWorld->GetWorldInfo()->NetMode != NM_Client);
		FPlayParams Params = { GameThreadMovieName, Path, (InMovieMode & MF_LoopPlayback) != 0, bIsSkippable, -1 };
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavPlayMovie, FFullScreenMovieLibav*, Player, this, FPlayParams, Params, Params,
		{
			Player->PlayMovie( Params );
		});
	}

	virtual void GameThreadStopMovie( FLOAT DelayInSeconds = 0.0f, UBOOL bWaitForMovie = TRUE, UBOOL bForceStop = FALSE )
	{
		if( bPageMovie )
		{
			// the page hides its movie at the next frame, once this one of the game's has reached the screen; its text
			// and the game's silence end with it, as an engine movie's (StopCurrentAndPlayNext, Finish)
			bPageMovie = FALSE;
			bPageStopPending = TRUE;
			debugf( NAME_Log, TEXT("Movie: %s ends; the game draws again"), *GameThreadMovieName );
			ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER( LibavPageMovieEnds, FFullScreenMovieLibav*, Player, this,
			{
				Player->Overlays.Empty();
				Player->SilenceGame( FALSE );
			});
			FViewport::SetGameRenderingEnabled( TRUE );
			MovieFinishEvent->Trigger();
			return;
		}
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavStopMovie, FFullScreenMovieLibav*, Player, this, UBOOL, bForce, bForceStop,
		{
			Player->StopMovie( bForce );
		});
		if( bWaitForMovie )
		{
			GameThreadWaitForMovie();
		}
	}

	virtual void GameThreadWaitForMovie()
	{
		// (a page shows its frames only between the engine's frames: it cannot wait here, the movie plays on)
		if( GIsWebPage )
		{
			return;
		}
		DOUBLE LastTime = appSeconds();
		while( !MovieFinishEvent->Wait( 1 ) && !GIsRequestingExit )
		{
			const DOUBLE Now = appSeconds();
			const FLOAT DeltaTime = Now - LastTime;
			LastTime = Now;
			// input (a key skips) and, without a rendering thread, the movie itself
#if _WINDOWS
			appWinPumpMessages();
#endif
			if( GEngine && GEngine->Client )
			{
				GEngine->Client->Tick( DeltaTime );
			}
			if( !GIsThreadedRendering )
			{
				Tick( DeltaTime );
			}
		}
	}

	virtual UBOOL GameThreadIsMovieFinished( const TCHAR* MovieFilename )
	{
		if( IsThisMovie( MovieFilename ) )
		{
			return MovieFinishEvent->Wait( 0 );
		}
		return FALSE;
	}

	virtual UBOOL GameThreadIsMoviePlaying( const TCHAR* MovieFilename )
	{
		if( IsThisMovie( MovieFilename ) )
		{
			return !MovieFinishEvent->Wait( 0 );
		}
		return FALSE;
	}

	virtual FString GameThreadGetLastMovieName()
	{
		return GameThreadMovieName;
	}

	virtual UBOOL GameThreadPlayPageMovie( const TCHAR* MovieFilename )
	{
		if( !GLibavPageMovies.Play || !MovieFinishEvent->Wait( 0 ) )
		{
			return FALSE;
		}
		const FString Name = FFilename( MovieFilename ).GetBaseFilename();
		const FString Path = LocateMovie( Name );
		if( Path.Len() == 0 || !GLibavPageMovies.Play( *Path ) )
		{
			// (the loading screen's text was added for this movie: no later movie shows it)
			debugf( NAME_Log, TEXT("Movie: the page has no %s to show; the map loads without it"), *Name );
			GameThreadRemoveAllOverlays();
			return FALSE;
		}
		// as GameThreadPrepare, the game draws nothing while the movie shows, unless the renderer has it draw on under
		// the movie (GRHIDrawUnderPageMovie): the level's first frames, and the shaders they finish, are then behind it
		GameThreadMovieName = Name;
		bPageMovie = TRUE;
		bPageStopPending = FALSE;
		FViewport::SetGameRenderingEnabled( GRHIDrawUnderPageMovie );
		MovieFinishEvent->Reset();
		if( bUseSound && GEngine->Client && GEngine->Client->GetAudioDevice() )
		{
			ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER( LibavPageMovieSilence, FFullScreenMovieLibav*, Player, this,
			{
				Player->SilenceGame( TRUE );
			});
		}
		debugf( NAME_Log, TEXT("Movie: %s plays in the page, silent%s"), *Path,
			GRHIDrawUnderPageMovie ? TEXT(", the game drawing under it") : TEXT("") );
		GameThreadShowPageOverlays( Path );
		return TRUE;
	}

	virtual void GameThreadInitiateStartupSequence()
	{
		PreparePageMovies();
		if( ParseParam( appCmdLine(), TEXT("nostartupmovies") ) || StartupMovieNames.Num() == 0 || !MovieFinishEvent->Wait( 0 ) )
		{
			return;
		}
		TArray<FLibavStartupMovie> Sequence;
		for( INT i = 0; i < StartupMovieNames.Num(); i++ )
		{
			FLibavStartupMovie Startup;
			Startup.Name = StartupMovieNames(i);
			Startup.Path = LocateMovie( Startup.Name );
			Startup.bSkippable = SkippableMovieNames.FindItemIndex( Startup.Name ) != INDEX_NONE;
			Sequence.AddItem( Startup );
		}
		if( !GameThreadPrepare() )
		{
			return;
		}
		GameThreadMovieName = Sequence(0).Name;
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavStartupSequence, FFullScreenMovieLibav*, Player, this,
			TArray<FLibavStartupMovie>, Sequence, Sequence,
		{
			Player->StartupMovies = Sequence;
			Player->StartupStep = -1;
			Player->bWaitingForEndOfRequiredMovies = FALSE;
			if( !Player->PlayNextStartupMovie() )
			{
				Player->Finish();
			}
		});
	}

	virtual INT GameThreadGetCurrentFrame()
	{
		return CurrentFrame;
	}

	virtual void Mute( UBOOL InMute )
	{
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavMute, FFullScreenMovieLibav*, Player, this, UBOOL, bMute, InMute,
		{
			Player->bMuted = bMute;
			if( Player->Movie )
			{
				Player->Movie->SetMuted( bMute );
			}
		});
	}

	virtual void GameThreadRemoveAllOverlays()
	{
		ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER( LibavRemoveOverlays, FFullScreenMovieLibav*, Player, this,
		{
			Player->Overlays.Empty();
			Player->bRedraw = TRUE;
		});
	}

	virtual void GameThreadAddOverlay( UFont* Font, const FString& Text, FLOAT X, FLOAT Y, FLOAT ScaleX, FLOAT ScaleY, UBOOL bIsCentered, UBOOL bIsWrapped, FLOAT WrapWidth )
	{
		if( !Font )
		{
			return;
		}
		FLibavOverlay Overlay;
		Overlay.Font = Font;
		Overlay.Text = Text;
		Overlay.X = X;
		Overlay.Y = Y;
		Overlay.ScaleX = ScaleX;
		Overlay.ScaleY = ScaleY;
		Overlay.bIsCentered = bIsCentered;
		Overlay.bIsWrapped = bIsWrapped;
		Overlay.WrapWidth = WrapWidth;
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavAddOverlay, FFullScreenMovieLibav*, Player, this, FLibavOverlay, Overlay, Overlay,
		{
			Player->Overlays.AddItem( Overlay );
			Player->bRedraw = TRUE;
		});
	}

	virtual void GameThreadRequestDelayedStopMovie()
	{
		// (Epic's: the game draws again, presenting two frames later, and then its viewport stops the movie)
		FViewport::SetGameRenderingEnabled( TRUE, 2 );
	}

	virtual void ReleaseDynamicResources()
	{
	}

private:
	struct FPlayParams
	{
		FString	Name, Path;
		UBOOL	bLoop, bSkippable;
		INT		StartupStep;
	};

	// game thread
	UBOOL					bUseSound;
	FString					GameThreadMovieName;
	TArray<FString>			StartupMovieNames, SkippableMovieNames, LoadMapMovieNames;
	FEvent*					MovieFinishEvent;
	UBOOL					bPageMovie, bPageStopPending;
	volatile INT			CurrentFrame;
	// rendering thread
	FLibavMovieFile*		Movie;
	FString					MovieName;
	FViewport*				Viewport;
	UAudioDevice*			AudioDevice;
	FLOAT					EffectsVolume, VoiceVolume;
	UBOOL					bSkippable, bMuted;
	TArray<FLibavStartupMovie>	StartupMovies;
	INT						StartupStep;
	UBOOL					bWaitingForEndOfRequiredMovies;
	TArray<FLibavOverlay>	Overlays;
	TArray<FLibavSubtitle>	Subtitles;
	FLibavMovieTexture		Texture;
	INT						UploadedRevision;
	DOUBLE					LastDrawTime;
	UINT					LastSizeX, LastSizeY;
	UBOOL					bRedraw;
	UBOOL					bGameSilenced;
	FString					ShownSubtitle;

	static FString LocateMovie( const FString& Name ) { return LibavLocateMovie( Name ); }

	/** The overlays' texts, quoted, for the log. */
	FString OverlayTexts() const
	{
		FString Texts;
		for( INT i = 0; i < Overlays.Num(); i++ )
		{
			Texts += FString::Printf( TEXT("%s\"%s\""), Texts.Len() ? TEXT(", ") : TEXT(""), *Overlays(i).Text );
		}
		return Texts;
	}

	/** In a page: the page fetches the loading movies now, so that a map's load finds its movie on the device. */
	void PreparePageMovies()
	{
		if( !GLibavPageMovies.Prepare || LoadMapMovieNames.Num() == 0 )
		{
			return;
		}
		INT Taken = 0;
		for( INT i = 0; i < LoadMapMovieNames.Num(); i++ )
		{
			const FString Path = LocateMovie( LoadMapMovieNames(i) );
			Taken += Path.Len() > 0 && GLibavPageMovies.Prepare( *Path ) ? 1 : 0;
		}
		debugf( NAME_Log, TEXT("Movie: the page fetches %i of %i loading movies"), Taken, LoadMapMovieNames.Num() );
	}

	UBOOL IsThisMovie( const TCHAR* MovieFilename ) const
	{
		return !MovieFilename || !MovieFilename[0] || GameThreadMovieName.Len() == 0 ||
			GameThreadMovieName == FFilename( MovieFilename ).GetBaseFilename();
	}

	/** Takes, on the game thread, what the rendering thread needs to play: the viewport, the sound, its volumes. */
	UBOOL GameThreadPrepare()
	{
		FViewport* GameViewport = GEngine && GEngine->GameViewport ? GEngine->GameViewport->Viewport : NULL;
		if( !GameViewport )
		{
			debugf( NAME_Log, TEXT("Movie: no game viewport to play %s in"), *GameThreadMovieName );
			return FALSE;
		}
		UAudioDevice* Device = bUseSound && GEngine->Client ? GEngine->Client->GetAudioDevice() : NULL;
		FLOAT Effects = 0.7f, Voice = 0.7f;
		if( Device )
		{
			const FSoundGroupProperties* EffectsGroup = Device->GetSoundGroupProperties( FName(TEXT("MovieEffects")) );
			const FSoundGroupProperties* VoiceGroup = Device->GetSoundGroupProperties( FName(TEXT("MovieVoice")) );
			Effects = EffectsGroup ? EffectsGroup->Volume : Effects;
			Voice = VoiceGroup ? VoiceGroup->Volume : Voice;
		}
		FViewport::SetGameRenderingEnabled( FALSE );
		MovieFinishEvent->Reset();
		struct FPrepareParams { FViewport* Viewport; UAudioDevice* Device; FLOAT Effects, Voice; };
		FPrepareParams Params = { GameViewport, Device, Effects, Voice };
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavPrepare, FFullScreenMovieLibav*, Player, this, FPrepareParams, Params, Params,
		{
			Player->Viewport = Params.Viewport;
			Player->AudioDevice = Params.Device;
			Player->EffectsVolume = Params.Effects;
			Player->VoiceVolume = Params.Voice;
		});
		return TRUE;
	}

	/** Opens and starts a movie, the one playing closed first. FALSE when it cannot be played. */
	UBOOL PlayMovie( const FPlayParams& Params )
	{
		CloseMovie();
		Movie = new FLibavMovieFile();
		if( !Movie->Open( Params.Path, Params.bLoop, AudioDevice, EffectsVolume, VoiceVolume ) )
		{
			delete Movie;
			Movie = NULL;
			if( Params.StartupStep < 0 )
			{
				Finish();
			}
			return FALSE;
		}
		Movie->SetMuted( bMuted );
		if( AudioDevice )
		{
			SilenceGame( TRUE );
		}
		MovieName = Params.Name;
		bSkippable = Params.bSkippable;
		if( Overlays.Num() )
		{
			debugf( NAME_Log, TEXT("Movie: %s has the text %s over it"), *MovieName, *OverlayTexts() );
		}
		LoadSubtitles( Params.Path );
		UploadedRevision = -1;
		bRedraw = TRUE;
		// the first picture now
		Tick( 0.f );
		return TRUE;
	}

	void CloseMovie()
	{
		delete Movie;
		Movie = NULL;
		Subtitles.Empty();
		ShownSubtitle.Empty();
		CurrentFrame = -1;
	}

	/** The next playable movie of the startup sequence (the last one loops). FALSE when the sequence is over. */
	UBOOL PlayNextStartupMovie()
	{
		for( StartupStep++; StartupStep < StartupMovies.Num(); StartupStep++ )
		{
			const UBOOL bLast = StartupStep == StartupMovies.Num() - 1;
			if( bLast && bWaitingForEndOfRequiredMovies )
			{
				break;
			}
			const FLibavStartupMovie& Startup = StartupMovies(StartupStep);
			if( Startup.Path.Len() == 0 )
			{
				continue;
			}
			FPlayParams Params = { Startup.Name, Startup.Path, bLast, Startup.bSkippable, StartupStep };
			if( PlayMovie( Params ) )
			{
				return TRUE;
			}
		}
		StartupStep = -1;
		bWaitingForEndOfRequiredMovies = FALSE;
		return FALSE;
	}

	/** Epic's rule: a stop asked during the startup sequence, before its last movie, waits for the movies before it. */
	void StopMovie( UBOOL bForce )
	{
		if( !bForce && !bWaitingForEndOfRequiredMovies && StartupStep != -1 && StartupStep < StartupMovies.Num() - 1 )
		{
			bWaitingForEndOfRequiredMovies = TRUE;
			return;
		}
		StopCurrentAndPlayNext( !bForce );
	}

	void SkipMovie()
	{
		if( Movie && bSkippable )
		{
			StopMovie( FALSE );
		}
	}

	void StopCurrentAndPlayNext( UBOOL bPlayNext )
	{
		CloseMovie();
		Overlays.Empty();
		if( !bPlayNext || StartupStep == -1 || !PlayNextStartupMovie() )
		{
			Finish();
		}
	}

	/** No movie: the game draws again and the waiting game thread goes on. */
	void Finish()
	{
		if( MovieName.Len() )
		{
			debugf( NAME_Log, TEXT("Movie: %s ends; the game draws again"), *MovieName );
			MovieName.Empty();
		}
		CloseMovie();
		StartupStep = -1;
		bWaitingForEndOfRequiredMovies = FALSE;
		SilenceGame( FALSE );
		FViewport::SetGameRenderingEnabled( TRUE );
		MovieFinishEvent->Trigger();
	}

	/**
	 * Retail's player: every sound of the game's sound groups is silent while a movie plays (GGlobalAudioMultiplier),
	 * playing on unheard, and is heard again when the last movie ends.
	 */
	void SilenceGame( UBOOL bSilence )
	{
		if( bSilence != bGameSilenced )
		{
			GGlobalAudioMultiplier = bSilence ? 0.f : 1.f;
			bGameSilenced = bSilence;
			debugf( NAME_Log, TEXT("Movie: the game's sound %s"), bSilence ? TEXT("is silent while it plays") : TEXT("is heard again") );
		}
	}

	void LoadSubtitles( const FString& Path )
	{
		Subtitles.Empty();
		FString Text;
		// Movies/<Name>.txt: a total conversion's own (-mod=<folder>) first, then the game's
		const FString Name = FFilename(Path).GetBaseFilename() + TEXT(".txt");
		const FString Candidates[2] = { appModDir() + TEXT("Movies") PATH_SEPARATOR + Name,
			appGameDir() + TEXT("Movies") PATH_SEPARATOR + Name };
		UBOOL bFound = FALSE;
		for( INT i = appModDir().Len() > 0 ? 0 : 1; i < ARRAY_COUNT(Candidates) && !bFound; i++ )
		{
			bFound = appLoadFileToString( Text, *Candidates[i] );
		}
		if( !bFound )
		{
			return;
		}
		Text.ReplaceInline( TEXT("\r"), TEXT("\n") );
		TArray<FString> Lines;
		Text.ParseIntoArray( &Lines, TEXT("\n"), TRUE );
		if( Lines.Num() < 2 )
		{
			return;
		}
		// the first line is the time scale (1000: milliseconds); then "start, stop, key"
		const INT TimeScale = Max( 1, appAtoi( *Lines(0) ) );
		for( INT i = 1; i < Lines.Num(); i++ )
		{
			TArray<FString> Fields;
			Lines(i).Replace( TEXT(","), TEXT(" ") ).ParseIntoArrayWS( &Fields );
			if( Fields.Num() == 3 )
			{
				FLibavSubtitle Subtitle;
				Subtitle.Start = appAtoi( *Fields(0) ) * 1000 / TimeScale;
				Subtitle.Stop = appAtoi( *Fields(1) ) * 1000 / TimeScale;
				Subtitle.Key = Fields(2);
				Subtitles.AddItem( Subtitle );
			}
		}
	}

	FString CurrentSubtitle()
	{
		if( !Subtitles.Num() || !GEngine || !GEngine->bSubtitlesEnabled || !Movie )
		{
			return FString();
		}
		const INT Now = appTrunc( Movie->GetClock() * 1000.0 );
		for( INT i = 0; i < Subtitles.Num(); i++ )
		{
			if( Now >= Subtitles(i).Start && Now < Subtitles(i).Stop )
			{
				return Localize( TEXT("Subtitles"), *Subtitles(i).Key, TEXT("Subtitles"), NULL, TRUE );
			}
		}
		return FString();
	}

	/** Draws the picture, the overlays and the subtitle when one of them changed (and twice a second regardless). */
	void Draw()
	{
		if( !Viewport || !IsValidRef( Viewport->GetViewportRHI() ) || Movie->Width <= 0 || !Movie->BGRA.Num() )
		{
			return;
		}
		const UINT SizeX = Viewport->GetSizeX();
		const UINT SizeY = Viewport->GetSizeY();
		const FString Subtitle = CurrentSubtitle();
		const DOUBLE Now = appSeconds();
		if( !bRedraw && Movie->Revision == UploadedRevision && SizeX == LastSizeX && SizeY == LastSizeY &&
			Subtitle == ShownSubtitle && Now - LastDrawTime < 0.5 )
		{
			return;
		}
		if( SizeX == 0 || SizeY == 0 )
		{
			return;
		}
		if( Movie->Revision != UploadedRevision )
		{
			Texture.Upload( &Movie->BGRA(0), Movie->Width, Movie->Height );
			UploadedRevision = Movie->Revision;
		}
		bRedraw = FALSE;
		LastSizeX = SizeX;
		LastSizeY = SizeY;
		LastDrawTime = Now;
		ShownSubtitle = Subtitle;

		// the picture fills the viewport at its own aspect, black bars on the sides that are left
		FLOAT FrameX, FrameY, FrameW, FrameH;
		LibavFitFrame( SizeX, SizeY, (FLOAT)Movie->Width / Movie->Height, FrameX, FrameY, FrameW, FrameH );

		RHIBeginDrawingViewport( Viewport->GetViewportRHI() );
		FLibavBackBuffer BackBuffer;
		BackBuffer.Surface = RHIGetViewportBackBuffer( Viewport->GetViewportRHI() );
		BackBuffer.SizeX = SizeX;
		BackBuffer.SizeY = SizeY;
		RHISetRenderTarget( BackBuffer.Surface, FSurfaceRHIRef() );
		RHISetViewport( 0, 0, 0.f, SizeX, SizeY, 1.f );
		RHIClear( TRUE, FLinearColor::Black, FALSE, 0.f, FALSE, 0 );
		{
			// (the canvas takes a texture's values as linear and writes them with its gamma: 1 leaves the picture as
			// it was decoded, as retail's player drew it; the text below is the engine's usual)
			FLibavBackBuffer Picture;
			Picture.Surface = BackBuffer.Surface;
			Picture.SizeX = SizeX;
			Picture.SizeY = SizeY;
			Picture.Gamma = 1.f;
			FCanvas PictureCanvas( &Picture, NULL );
			DrawTile( &PictureCanvas, FrameX, FrameY, FrameW, FrameH, 0.f, 0.f, 1.f, 1.f, FLinearColor::White, &Texture, FALSE );
			PictureCanvas.Flush();
		}
		{
			FCanvas Canvas( &BackBuffer, NULL );
			const FLOAT Left = SizeX * 0.1f, Right = SizeX * 0.9f;
			DrawOverlays( &Canvas, SizeX, FrameX, FrameY, FrameW, FrameH );
			if( Subtitle.Len() )
			{
				// (above the bottom tenth, each line centred by its own width, a shadow under it)
				UFont* Font = GEngine->GetMediumFont();
				TArray<FString> Lines;
				WrapLines( Font, Subtitle, Right - Left, Lines );
				INT Height = 0;
				for( INT i = 0; i < Lines.Num(); i++ )
				{
					INT LineXL = 0, LineYL = 0;
					StringSize( Font, LineXL, LineYL, *Lines(i) );
					Height += LineYL;
				}
				FLOAT LineY = Min( FrameY + FrameH, SizeY * 0.9f ) - Height - SizeY * 0.02f;
				for( INT i = 0; i < Lines.Num(); i++ )
				{
					INT LineXL = 0, LineYL = 0;
					StringSize( Font, LineXL, LineYL, *Lines(i) );
					const FLOAT LineX = (SizeX - LineXL) * 0.5f;
					DrawString( &Canvas, LineX + 1.f, LineY + 1.f, *Lines(i), Font, FLinearColor::Black );
					DrawString( &Canvas, LineX, LineY, *Lines(i), Font, FLinearColor::White );
					LineY += LineYL;
				}
			}
			Canvas.Flush();
		}
		RHIEndDrawingViewport( Viewport->GetViewportRHI(), TRUE, FALSE );
	}

	/** The overlays over a viewport SizeX wide whose movie picture is the frame given (their places are in 0..1 of it). */
	void DrawOverlays( FCanvas* Canvas, UINT SizeX, FLOAT FrameX, FLOAT FrameY, FLOAT FrameW, FLOAT FrameH ) const
	{
		const FLOAT Right = SizeX * 0.9f;
		for( INT i = 0; i < Overlays.Num(); i++ )
		{
			const FLibavOverlay& Overlay = Overlays(i);
			const FLOAT X = FrameX + FrameW * Overlay.X;
			const FLOAT Y = FrameY + FrameH * Overlay.Y;
			if( Overlay.bIsCentered )
			{
				INT XL = 0, YL = 0;
				StringSize( Overlay.Font, XL, YL, *Overlay.Text );
				DrawString( Canvas, (SizeX - XL * Overlay.ScaleX) * 0.5f, Y, *Overlay.Text, Overlay.Font, FLinearColor::White, Overlay.ScaleX, Overlay.ScaleY );
			}
			else if( Overlay.bIsWrapped )
			{
				FLOAT XL = Min( SizeX * Overlay.WrapWidth, Right - X ), YL = 0.f;
				DrawStringWrapped( Canvas, TRUE, X, Y, XL, YL, Overlay.Font, *Overlay.Text, FLinearColor::White );
			}
			else
			{
				DrawString( Canvas, X, Y, *Overlay.Text, Overlay.Font, FLinearColor::White, Overlay.ScaleX, Overlay.ScaleY );
			}
		}
	}

	/** DrawString's width of Text at ScaleX over a target SizeY high (the font's page and scale for that height). */
	static FLOAT StringWidth( UFont* Font, const FString& Text, FLOAT ScaleX, UINT SizeY )
	{
		const INT PageIndex = Font->GetResolutionPageIndex( SizeY );
		const FLOAT XScale = ScaleX * Font->GetScalingFactor( SizeY );
		FLOAT Width = 0.f;
		for( INT i = 0; i < Text.Len(); i++ )
		{
			FLOAT CharX = 0.f, CharY = 0.f;
			Font->GetCharSize( Text[i], CharX, CharY, PageIndex );
			Width += (CharX + (i + 1 < Text.Len() && !appIsWhitespace( Text[i + 1] ) ? Font->Kerning : 0)) * XScale;
		}
		return Width;
	}

	/**
	 * The box DrawOverlays draws in, in whole pixels of the viewport, with a line's height to spare on every side
	 * (glyphs sit below their line's top by their own offsets); FALSE when it draws nothing. Canvas: one over a target
	 * of the viewport's size, for the wrapped lines' height (DrawStringWrapped measures without drawing).
	 */
	UBOOL OverlaysBox( FCanvas* Canvas, UINT SizeX, UINT SizeY, FLOAT FrameX, FLOAT FrameY, FLOAT FrameW, FLOAT FrameH,
		INT& BoxX, INT& BoxY, INT& BoxW, INT& BoxH ) const
	{
		const FLOAT Right = SizeX * 0.9f;
		FLOAT MinX = SizeX, MinY = SizeY, MaxX = 0.f, MaxY = 0.f;
		for( INT i = 0; i < Overlays.Num(); i++ )
		{
			const FLibavOverlay& Overlay = Overlays(i);
			if( !Overlay.Text.Len() )
			{
				continue;
			}
			const FLOAT X = FrameX + FrameW * Overlay.X;
			const FLOAT Y = FrameY + FrameH * Overlay.Y;
			// a line's height, and the wrapped lines' (DrawStringWrapped measures without drawing)
			FLOAT LineXL = SizeX * 8.f, LineYL = 0.f;
			DrawStringWrapped( Canvas, FALSE, X, Y, LineXL, LineYL, Overlay.Font, *Overlay.Text, FLinearColor::White );
			FLOAT Left = X, Width = 0.f, Height = 0.f;
			if( Overlay.bIsWrapped )
			{
				FLOAT XL = Min( SizeX * Overlay.WrapWidth, Right - X ), YL = 0.f;
				DrawStringWrapped( Canvas, FALSE, X, Y, XL, YL, Overlay.Font, *Overlay.Text, FLinearColor::White );
				Width = XL;
				Height = YL;
			}
			else
			{
				// (a centred line is placed by StringSize, which may take another of the font's pages: the whole width)
				LineYL *= Overlay.ScaleY;
				Left = Overlay.bIsCentered ? 0.f : X;
				Width = Overlay.bIsCentered ? SizeX : StringWidth( Overlay.Font, Overlay.Text, Overlay.ScaleX, SizeY );
				Height = LineYL;
			}
			const FLOAT Spare = Max( LineYL, 1.f );
			MinX = Min( MinX, Left - Spare );
			MinY = Min( MinY, Y - Spare );
			MaxX = Max( MaxX, Left + Width + Spare );
			MaxY = Max( MaxY, Y + Height + Spare );
		}
		BoxX = Clamp<INT>( appFloor( MinX ), 0, SizeX );
		BoxY = Clamp<INT>( appFloor( MinY ), 0, SizeY );
		BoxW = Clamp<INT>( appCeil( MaxX ), 0, SizeX ) - BoxX;
		BoxH = Clamp<INT>( appCeil( MaxY ), 0, SizeY ) - BoxY;
		return BoxW > 0 && BoxH > 0;
	}

	/**
	 * The overlays alone, for a page's movie: placed as Draw places them over Viewport showing a picture of Aspect, drawn
	 * on black and again on white (what a pixel lets through of the background is its 1 - alpha, the rest its colour),
	 * cut to what they cover. The target is only the box they are in; it reports the viewport's size, which the fonts'
	 * pages and scales go by, and the canvas is moved by the box's corner.
	 */
	void DrawOverlayPicture( FViewport* InViewport, FLOAT Aspect, FLibavOverlayPicture& Picture ) const
	{
		const UINT SizeX = InViewport->GetSizeX();
		const UINT SizeY = InViewport->GetSizeY();
		FLOAT FrameX, FrameY, FrameW, FrameH;
		LibavFitFrame( SizeX, SizeY, Aspect, FrameX, FrameY, FrameW, FrameH );
		const FSurfaceRHIRef BackBuffer = RHIGetViewportBackBuffer( InViewport->GetViewportRHI() );
		FLibavBackBuffer Target;
		Target.Surface = BackBuffer;
		Target.SizeX = SizeX;
		Target.SizeY = SizeY;
		INT BoxX = 0, BoxY = 0, BoxW = 0, BoxH = 0;
		{
			FCanvas Measure( &Target, NULL );
			if( !OverlaysBox( &Measure, SizeX, SizeY, FrameX, FrameY, FrameW, FrameH, BoxX, BoxY, BoxW, BoxH ) )
			{
				return;
			}
		}
		const FTexture2DRHIRef Texture = RHICreateTexture2D( BoxW, BoxH, PF_A8R8G8B8, 1, TexCreate_ResolveTargetable, NULL );
		Target.Surface = RHICreateTargetableSurface( BoxW, BoxH, PF_A8R8G8B8, Texture, 0, TEXT("LibavOverlays") );
		TArray<BYTE> OnBlack, OnWhite;
		// (drawn once: no draw of it may wait for a later frame)
		GRHIDrawingOnce = TRUE;
		for( INT Pass = 0; Pass < 2; Pass++ )
		{
			RHISetRenderTarget( Target.Surface, FSurfaceRHIRef() );
			RHISetScissorRect( FALSE, 0, 0, 0, 0 );
			RHIClear( TRUE, Pass ? FLinearColor::White : FLinearColor::Black, FALSE, 0.f, FALSE, 0 );
			FCanvas Canvas( &Target, NULL );
			Canvas.PushRelativeTransform( FTranslationMatrix( FVector( -BoxX, -BoxY, 0.f ) ) );
			DrawOverlays( &Canvas, SizeX, FrameX, FrameY, FrameW, FrameH );
			Canvas.Flush();
			RHIReadSurfaceData( Target.Surface, 0, 0, BoxW - 1, BoxH - 1, Pass ? OnWhite : OnBlack, CubeFace_PosX );
		}
		GRHIDrawingOnce = FALSE;
		RHISetRenderTarget( BackBuffer, FSurfaceRHIRef() );
		const INT Pixels = BoxW * BoxH;
		if( OnBlack.Num() != Pixels * 4 || OnWhite.Num() != Pixels * 4 )
		{
			return;
		}

		// alpha (into OnWhite's), and the box where it is not 0; the bytes are blue, green, red, alpha
		INT MinX = BoxW, MinY = BoxH, MaxX = -1, MaxY = -1;
		BYTE* White = &OnWhite(0);
		const BYTE* Black = &OnBlack(0);
		for( INT Y = 0; Y < BoxH; Y++ )
		{
			for( INT X = 0; X < BoxW; X++, White += 4, Black += 4 )
			{
				const INT Through = Min( Min( White[0] - Black[0], White[1] - Black[1] ), White[2] - Black[2] );
				White[3] = (BYTE)Clamp( 255 - Through, 0, 255 );
				if( White[3] )
				{
					MinX = Min( MinX, X );
					MaxX = Max( MaxX, X );
					MinY = Min( MinY, Y );
					MaxY = Max( MaxY, Y );
				}
			}
		}
		if( MaxX < 0 )
		{
			return;
		}
		Picture.Width = MaxX - MinX + 1;
		Picture.Height = MaxY - MinY + 1;
		Picture.X = BoxX + MinX - appRound( FrameX );
		Picture.Y = BoxY + MinY - appRound( FrameY );
		Picture.FrameWidth = appRound( FrameW );
		Picture.FrameHeight = appRound( FrameH );
		Picture.RGBA.Empty( Picture.Width * Picture.Height * 4 );
		Picture.RGBA.Add( Picture.Width * Picture.Height * 4 );
		BYTE* Out = &Picture.RGBA(0);
		for( INT Y = MinY; Y <= MaxY; Y++ )
		{
			for( INT X = MinX; X <= MaxX; X++, Out += 4 )
			{
				const BYTE* In = &OnBlack( (Y * BoxW + X) * 4 );
				const INT Alpha = OnWhite( (Y * BoxW + X) * 4 + 3 );
				Out[0] = Alpha ? (BYTE)Min( (In[2] * 255 + Alpha / 2) / Alpha, 255 ) : 0;
				Out[1] = Alpha ? (BYTE)Min( (In[1] * 255 + Alpha / 2) / Alpha, 255 ) : 0;
				Out[2] = Alpha ? (BYTE)Min( (In[0] * 255 + Alpha / 2) / Alpha, 255 ) : 0;
				Out[3] = (BYTE)Alpha;
			}
		}
	}

	/** In a page: the overlays the loading screen added, drawn as over a native movie, laid over the page's movie at Path. */
	void GameThreadShowPageOverlays( const FString& Path )
	{
		FViewport* GameViewport = GEngine && GEngine->GameViewport ? GEngine->GameViewport->Viewport : NULL;
		INT MovieX = 0, MovieY = 0;
		if( !GLibavPageMovies.Size || !GLibavPageMovies.Overlay || !GameViewport || GameViewport->GetSizeX() == 0 ||
			GameViewport->GetSizeY() == 0 || !GLibavPageMovies.Size( *Path, MovieX, MovieY ) || MovieX <= 0 || MovieY <= 0 )
		{
			debugf( NAME_Log, TEXT("Movie: the page has no size for %s yet: no text over it"), *Path );
			return;
		}
		const DOUBLE StartTime = appSeconds();
		FLibavOverlayPicture Picture;
		struct FParams { FViewport* Viewport; FLOAT Aspect; FLibavOverlayPicture* Picture; };
		FParams Params = { GameViewport, (FLOAT)MovieX / MovieY, &Picture };
		ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavDrawOverlayPicture, FFullScreenMovieLibav*, Player, this, FParams, Params, Params,
		{
			Player->DrawOverlayPicture( Params.Viewport, Params.Aspect, *Params.Picture );
		});
		FlushRenderingCommands();
		if( Picture.Width > 0 )
		{
			GLibavPageMovies.Overlay( &Picture.RGBA(0), Picture.Width, Picture.Height, Picture.X, Picture.Y, Picture.FrameWidth, Picture.FrameHeight );
		}
		const FString Texts = OverlayTexts();
		debugf( NAME_Log, TEXT("Movie: over it %s, %ix%i at %i,%i of %ix%i, in %.1f ms"), Texts.Len() ? *Texts : TEXT("nothing"),
			Picture.Width, Picture.Height, Picture.X, Picture.Y, Picture.FrameWidth, Picture.FrameHeight, (appSeconds() - StartTime) * 1000.0 );
	}

	/** Splits a text into lines no wider than Width (at spaces). */
	static void WrapLines( UFont* Font, const FString& Text, FLOAT Width, TArray<FString>& Lines )
	{
		TArray<FString> Words;
		Text.ParseIntoArrayWS( &Words );
		FString Line;
		for( INT i = 0; i < Words.Num(); i++ )
		{
			const FString Candidate = Line.Len() ? Line + TEXT(" ") + Words(i) : Words(i);
			INT XL = 0, YL = 0;
			StringSize( Font, XL, YL, *Candidate );
			if( XL > Width && Line.Len() )
			{
				Lines.AddItem( Line );
				Line = Words(i);
			}
			else
			{
				Line = Candidate;
			}
		}
		if( Line.Len() )
		{
			Lines.AddItem( Line );
		}
	}
};

/*-----------------------------------------------------------------------------
	Movie textures.
-----------------------------------------------------------------------------*/

/** A movie texture's movie (FMovieTextureDecoder, UnCodecs.h): its bytes in memory, silent, on its own clock. Each
    new picture is drawn into the texture's target and resolved into the texture, as retail's Bink codec did. */
class FLibavTextureDecoder : public FMovieTextureDecoder
{
public:
	FLibavTextureDecoder() : Movie(NULL), UploadedRevision(-1), NumPictures(0) {}
	virtual ~FLibavTextureDecoder() { delete Movie; }

	virtual UBOOL Open( void* Source, DWORD Size )
	{
		if( !Source || !Size )
		{
			appFree( Source );
			return FALSE;
		}
		// (the archive frees the bytes when the movie closes)
		Movie = new FLibavMovieFile();
		if( !Movie->OpenArchive( new FBufferReader( Source, Size, TRUE ), TEXT("TextureMovie"), FALSE, NULL, 0.f, 0.f ) )
		{
			delete Movie;
			Movie = NULL;
			return FALSE;
		}
		return TRUE;
	}
	virtual UINT GetSizeX() { return Movie ? Movie->GetCodedSizeX() : 0; }
	virtual UINT GetSizeY() { return Movie ? Movie->GetCodedSizeY() : 0; }
	virtual FLOAT GetFrameRate() { return Movie ? Movie->GetFrameRate() : 0.f; }
	virtual FLOAT GetDuration() { return Movie ? Movie->GetDuration() : 0.f; }
	virtual void Play( UBOOL bLooping, UBOOL bOneFrameOnly )
	{
		if( Movie )
		{
			Movie->SetLoop( bLooping );
			Movie->Pause( bOneFrameOnly );
		}
	}
	virtual void Pause( UBOOL bPause ) { if( Movie ) Movie->Pause( bPause ); }
	virtual void Stop() { if( Movie ) Movie->Pause( TRUE ); }
	virtual void ResetStream() { if( Movie ) Movie->Rewind(); }

	virtual void GetFrame( FTextureMovieResource* Resource )
	{
		if( !Movie || !Resource )
		{
			return;
		}
		Movie->Advance();
		if( Movie->Revision == UploadedRevision || !Movie->BGRA.Num() )
		{
			return;
		}
		FLibavBackBuffer Target;
		Target.Surface = Resource->GetRenderTargetSurface();
		Target.SizeX = Resource->GetSizeX();
		Target.SizeY = Resource->GetSizeY();
		Target.Gamma = 1.f;
		if( !IsValidRef( Target.Surface ) || !Target.SizeX || !Target.SizeY )
		{
			return;
		}
		Texture.Upload( &Movie->BGRA(0), Movie->Width, Movie->Height );
		UploadedRevision = Movie->Revision;
		NumPictures++;
		{
			FCanvas Canvas( &Target, NULL );
			DrawTile( &Canvas, 0.f, 0.f, Target.SizeX, Target.SizeY, 0.f, 0.f, 1.f, 1.f, FLinearColor::White, &Texture, FALSE );
			Canvas.Flush();
		}
		RHICopyToResolveTarget( Target.Surface, FALSE, FResolveParams() );
	}

	virtual void ReleaseDynamicResources()
	{
		Texture.Release();
		UploadedRevision = -1;
	}

	/** Pictures drawn into the texture so far. */
	INT NumPictures;

private:
	FLibavMovieFile*	Movie;
	FLibavMovieTexture	Texture;
	INT					UploadedRevision;
};

static FMovieTextureDecoder* LibavCreateTextureDecoder()
{
	return new FLibavTextureDecoder();
}

/**
 * MOVIETEXTURE <movie>: a movie texture made of Movies/<movie> (any file the player reads), looping, as a package's
 * would be. MOVIETEXTURE SHOT: what its texture holds, saved as MovieTexture<n>.bmp in the screenshot folder. To
 * check movie textures without content that has one.
 */
class FLibavMovieTextureExec : public FSelfRegisteringExec
{
public:
	UTextureMovie* Texture;
	FLibavMovieTextureExec() : Texture(NULL) {}

	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar )
	{
		if( !ParseCommand( &Cmd, TEXT("MOVIETEXTURE") ) )
		{
			return FALSE;
		}
		if( ParseCommand( &Cmd, TEXT("SHOT") ) )
		{
			FTextureMovieResource* Resource = Texture ? Texture->GetTextureMovieResource() : NULL;
			if( !Resource )
			{
				Ar.Logf( TEXT("MOVIETEXTURE: no movie texture") );
				return TRUE;
			}
			TArray<BYTE> Pixels;
			FlushRenderingCommands();
			ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER( LibavReadMovieTexture, FTextureMovieResource*, Resource, Resource,
				TArray<BYTE>*, Pixels, &Pixels,
			{
				RHIReadSurfaceData( Resource->GetRenderTargetSurface(), 0, 0, Resource->GetSizeX() - 1, Resource->GetSizeY() - 1, *Pixels, CubeFace_PosX );
			});
			FlushRenderingCommands();
			UCodecMovieBink* Codec = Cast<UCodecMovieBink>( Texture->Decoder );
			const INT NumPictures = Codec && Codec->MovieDecoder ? ((FLibavTextureDecoder*)Codec->MovieDecoder)->NumPictures : 0;
			if( Pixels.Num() == (INT)(Texture->SizeX * Texture->SizeY * sizeof(FColor)) )
			{
				appCreateBitmap( *(GSys->ScreenShotPath + PATH_SEPARATOR + TEXT("MovieTexture")), Texture->SizeX, Texture->SizeY, (FColor*)&Pixels(0), GFileManager );
			}
			Ar.Logf( TEXT("MOVIETEXTURE: %ix%i saved in %s, %i pictures drawn into it"), Texture->SizeX, Texture->SizeY, *GSys->ScreenShotPath, NumPictures );
			return TRUE;
		}
		const FString Path = LibavLocateMovie( ParseToken( Cmd, FALSE ) );
		TArray<BYTE> Bytes;
		if( Path.Len() == 0 || !appLoadFileToArray( Bytes, *Path ) || Bytes.Num() == 0 )
		{
			Ar.Logf( TEXT("MOVIETEXTURE: no such movie") );
			return TRUE;
		}
		Texture = ConstructObject<UTextureMovie>( UTextureMovie::StaticClass(), UObject::GetTransientPackage() );
		Texture->AddToRoot();
		Texture->DecoderClass = UCodecMovieBink::StaticClass();
		Texture->Looping = TRUE;
		Texture->AutoPlay = TRUE;
		void* Data = Texture->Data.Lock( LOCK_READ_WRITE );
		Data = Texture->Data.Realloc( Bytes.Num() );
		appMemcpy( Data, &Bytes(0), Bytes.Num() );
		Texture->Data.Unlock();
		// (as an edited texture: the decoder opens, the size is taken, the resource is made and the movie plays)
		Texture->PostEditChange( NULL );
		Ar.Logf( TEXT("MOVIETEXTURE: %s, %ix%i, %.2f frames a second, %.2f s, decoder %s"), *Path, Texture->SizeX, Texture->SizeY,
			Texture->Decoder ? Texture->Decoder->GetFrameRate() : 0.f, Texture->Decoder ? Texture->Decoder->GetDuration() : 0.f,
			Texture->Decoder ? *Texture->Decoder->GetClass()->GetName() : TEXT("none") );
		return TRUE;
	}
};

void LibavMovieRegisterTextureDecoder()
{
	if( !GCreateMovieTextureDecoder )
	{
		GCreateMovieTextureDecoder = &LibavCreateTextureDecoder;
		// (made here, after the engine's static data: the command registers itself)
		new FLibavMovieTextureExec();
	}
}

void LibavMovieSetPageMovies( const FLibavPageMovies& PageMovies )
{
	GLibavPageMovies = PageMovies;
}

FFullScreenMovieSupport* LibavMovieStaticInitialize( UBOOL bUseSound )
{
	static FFullScreenMovieLibav* Player = NULL;
	if( !Player )
	{
		Player = new FFullScreenMovieLibav( bUseSound );
		debugf( NAME_Init, TEXT("Movies: FFmpeg %s, %s"), ANSI_TO_TCHAR(av_version_info()), bUseSound ? TEXT("with sound") : TEXT("silent") );
	}
	return Player;
}
