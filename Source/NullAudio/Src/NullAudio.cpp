/*=============================================================================
	NullAudio.cpp: audio device without output.
=============================================================================*/

#include "NullAudio.h"

IMPLEMENT_CLASS(UNullAudioDevice);

/**
 * Initialize registrants, basically calling StaticClass() to create the class and also
 * populating the lookup table.
 *
 * @param	Lookup	current index into lookup table
 */
void AutoInitializeRegistrantsNullAudio( INT& Lookup )
{
	UNullAudioDevice::StaticClass();
}

/**
 * Auto generates names.
 */
void AutoRegisterNamesNullAudio()
{
}

/*------------------------------------------------------------------------------------
	UNullAudioDevice.
------------------------------------------------------------------------------------*/

UBOOL UNullAudioDevice::Init( void )
{
	Effects = NULL;

	// The ini sections of the real devices set this; the null device needs no entry of its own.
	if( MaxChannels < 1 )
	{
		MaxChannels = 32;
	}

	for( INT i = 0; i < Min( MaxChannels, MAX_AUDIOCHANNELS ); i++ )
	{
		FNullSoundSource* Source = new FNullSoundSource( this );
		Sources.AddItem( Source );
		FreeSources.AddItem( Source );
	}

	// The effects manager base class computes the effect state and applies nothing.
	Effects = new FAudioEffectsManager( this );

	// Initialize base class last as it's going to precache already loaded audio.
	Super::Init();
	return( TRUE );
}

void UNullAudioDevice::Teardown( void )
{
	Flush( NULL );

	for( INT i = 0; i < Sources.Num(); i++ )
	{
		delete Sources( i );
	}
	Sources.Empty();
	FreeSources.Empty();

	if( Effects )
	{
		delete Effects;
		Effects = NULL;
	}
}

void UNullAudioDevice::FinishDestroy( void )
{
	if( !HasAnyFlags( RF_ClassDefaultObject ) )
	{
		Teardown();
	}
	Super::FinishDestroy();
}

void UNullAudioDevice::ShutdownAfterError( void )
{
	Super::ShutdownAfterError();
}

/*------------------------------------------------------------------------------------
	FNullSoundSource.
------------------------------------------------------------------------------------*/

UBOOL FNullSoundSource::Init( FWaveInstance* InWaveInstance )
{
	if( InWaveInstance->WaveData == NULL )
	{
		return( FALSE );
	}

	WaveInstance = InWaveInstance;
	Position = 0.0f;
	LastTime = appSeconds();
	Update();
	return( TRUE );
}

void FNullSoundSource::Advance( void )
{
	DOUBLE Now = appSeconds();
	if( WaveInstance && Playing && !Paused )
	{
		Position += ( FLOAT )( Now - LastTime ) * Clamp<FLOAT>( WaveInstance->Pitch, 0.4f, 2.0f );
	}
	LastTime = Now;
}

void FNullSoundSource::Update( void )
{
	if( !WaveInstance || Paused )
	{
		return;
	}
	Advance();
}

void FNullSoundSource::Play( void )
{
	if( WaveInstance )
	{
		LastTime = appSeconds();
		Paused = FALSE;
		Playing = TRUE;
	}
}

void FNullSoundSource::Stop( void )
{
	if( WaveInstance )
	{
		Paused = FALSE;
		Playing = FALSE;
	}
	FSoundSource::Stop();
}

void FNullSoundSource::Pause( void )
{
	if( WaveInstance )
	{
		Advance();
		Paused = TRUE;
	}
}

UBOOL FNullSoundSource::IsFinished( void )
{
	if( WaveInstance )
	{
		Advance();

		FLOAT Duration = WaveInstance->WaveData->Duration;
		if( Position < Duration )
		{
			return( FALSE );
		}

		switch( WaveInstance->LoopingMode )
		{
		case LOOP_Forever:
			Position = Duration > 0.0f ? appFmod( Position, Duration ) : 0.0f;
			return( FALSE );

		case LOOP_WithNotification:
			// One notification per pass through the wave, as a real device sends them.
			Position = Duration > 0.0f ? appFmod( Position, Duration ) : 0.0f;
			WaveInstance->NotifyFinished();
			return( FALSE );

		default:
			WaveInstance->NotifyFinished();
			return( TRUE );
		}
	}

	return( TRUE );
}

/*------------------------------------------------------------------------------------
	Device selection.
------------------------------------------------------------------------------------*/

UAudioDevice* appCreateAudioDevice( UClass* ConfiguredClass )
{
	UClass* NullClass = UNullAudioDevice::StaticClass();

	if( ParseParam( appCmdLine(), TEXT( "nullaudio" ) ) )
	{
		ConfiguredClass = NullClass;
	}
	else if( ConfiguredClass == NULL )
	{
		debugf( NAME_Init, TEXT( "The configured audio device is not part of this build; using NullAudio.NullAudioDevice." ) );
		ConfiguredClass = NullClass;
	}

	UAudioDevice* AudioDevice = ConstructObject<UAudioDevice>( ConfiguredClass );
	if( AudioDevice->Init() )
	{
		return AudioDevice;
	}

	if( ConfiguredClass != NullClass )
	{
		debugf( NAME_Init, TEXT( "%s failed to start; using NullAudio.NullAudioDevice." ), *ConfiguredClass->GetPathName() );
		AudioDevice = ConstructObject<UAudioDevice>( NullClass );
		if( AudioDevice->Init() )
		{
			return AudioDevice;
		}
	}
	return NULL;
}
