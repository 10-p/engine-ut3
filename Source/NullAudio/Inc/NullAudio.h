/*=============================================================================
	NullAudio.h: audio device without output.
=============================================================================*/

#ifndef _INC_NULLAUDIO
#define _INC_NULLAUDIO

#include "Core.h"
#include "Engine.h"
#include "EngineAudioDeviceClasses.h"
#include "EngineSoundNodeClasses.h"
#include "UnAudioEffect.h"

class UNullAudioDevice;

/**
 * A sound source that produces no output and tracks how far its wave would have played, so that sounds end,
 * loop and notify at the times they would on a real device.
 */
class FNullSoundSource : public FSoundSource
{
public:
	FNullSoundSource( UAudioDevice* InAudioDevice )
	:	FSoundSource( InAudioDevice ),
		Position( 0.0f ),
		LastTime( 0.0 )
	{}

	virtual UBOOL Init( FWaveInstance* InWaveInstance );
	virtual void Update( void );
	virtual void Play( void );
	virtual void Stop( void );
	virtual void Pause( void );
	virtual UBOOL IsFinished( void );

private:
	/** Moves Position forward by the real time elapsed since the last call, at the wave instance's pitch. */
	void Advance( void );

	/** Seconds of the wave played so far. */
	FLOAT	Position;
	/** appSeconds() at the last Advance. */
	DOUBLE	LastTime;
};

/**
 * Audio device for builds and machines without audio output. Selected by AudioDeviceClass in the ini, by
 * -nullaudio, or as the fallback when the configured device is absent or fails to start.
 */
class UNullAudioDevice : public UAudioDevice
{
	DECLARE_CLASS(UNullAudioDevice,UAudioDevice,CLASS_Config|CLASS_Intrinsic,NullAudio)

	virtual UBOOL Init( void );
	virtual void FinishDestroy( void );
	virtual void ShutdownAfterError( void );

private:
	void Teardown( void );
};

/**
 * Creates and starts the audio device a client should use.
 *
 * @param	ConfiguredClass		the client's AudioDeviceClass; NULL when the ini names a class this build lacks
 * @return	a started device; NULL only if not even the null device starts
 */
UAudioDevice* appCreateAudioDevice( UClass* ConfiguredClass );

#endif
