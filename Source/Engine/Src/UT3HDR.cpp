/*=============================================================================
	UT3HDR.cpp: HDR display output's settings, state and console command (UT3HDR.h).
=============================================================================*/

#include "EnginePrivate.h"
#include "UT3HDR.h"

#if UT3_WITH_HDR

static const TCHAR* GHDRSection = TEXT("HDR");

static const TCHAR* GHDROutputNames[HDRO_Num] = { TEXT("none"), TEXT("Preview"), TEXT("HDR10"), TEXT("scRGB"), TEXT("extended sRGB") };
static const TCHAR* GHDRWantedNames[HDRW_Num] = { TEXT("Auto"), TEXT("HDR10"), TEXT("scRGB"), TEXT("Preview") };

static FHDRSettings	GHDR;
static UBOOL		GHDRLoaded = FALSE;

/** How the frame leaves, as the renderer said; before it has, the frame is not HDR. */
static EHDROutput	GHDROutput = HDRO_None;
static FString		GHDRReason = TEXT("the renderer has not started");
static const void*	GHDRBackBuffer = NULL;

static UBOOL		GHDRDumpRequest = FALSE;
/** The frame from which the request is honoured. */
static QWORD		GHDRDumpFrame = 0;
static INT			GHDRDumpNumber = 0;

/** The ranges a value is kept in. */
static const FLOAT GHDRMinBrightness = 100.0f, GHDRMaxBrightness = 10000.0f;
static const FLOAT GHDRMinPaperWhite = 50.0f, GHDRMaxPaperWhite = 1000.0f;

EHDRDisplay (*GHDRDisplayQuery)( FString& OutWhat ) = NULL;

EHDRDisplay HDRDisplaySupport( FString* OutWhat )
{
	FString What = TEXT("the platform cannot tell whether the display shows HDR");
	const EHDRDisplay Answer = GHDRDisplayQuery ? GHDRDisplayQuery( What ) : HDRD_Unknown;
	if( OutWhat )
	{
		*OutWhat = What;
	}
	return Answer;
}

static INT FindWantedOutput( const TCHAR* Name )
{
	for( INT Index = 0; Index < HDRW_Num; Index++ )
	{
		if( appStricmp( GHDRWantedNames[Index], Name ) == 0 )
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

static void LoadSettings()
{
	GHDR.bEnabled = FALSE;
	GHDR.MaxBrightness = 1000.0f;
	GHDR.PaperWhite = 203.0f;
	GHDR.Output = HDRW_Auto;
	GHDR.RollOffStart = 1.0f;
	GHDR.HighlightHue = 0.5f;
	GHDR.bPattern = FALSE;
	if( GConfig )
	{
		FString OutputName;
		GConfig->GetBool( GHDRSection, TEXT("Enabled"), GHDR.bEnabled, GEngineIni );
		GConfig->GetFloat( GHDRSection, TEXT("MaxBrightness"), GHDR.MaxBrightness, GEngineIni );
		GConfig->GetFloat( GHDRSection, TEXT("PaperWhite"), GHDR.PaperWhite, GEngineIni );
		GConfig->GetFloat( GHDRSection, TEXT("RollOffStart"), GHDR.RollOffStart, GEngineIni );
		GConfig->GetFloat( GHDRSection, TEXT("HighlightHue"), GHDR.HighlightHue, GEngineIni );
		if( GConfig->GetString( GHDRSection, TEXT("Output"), OutputName, GEngineIni ) && FindWantedOutput( *OutputName ) != INDEX_NONE )
		{
			GHDR.Output = FindWantedOutput( *OutputName );
		}
	}
	// (-HDR and -NOHDR turn it on and off for one run, -HDROUTPUT= names the output: nothing is saved)
	if( ParseParam( appCmdLine(), TEXT("HDR") ) )
	{
		GHDR.bEnabled = TRUE;
	}
	if( ParseParam( appCmdLine(), TEXT("NOHDR") ) )
	{
		GHDR.bEnabled = FALSE;
	}
	FString OutputName;
	if( Parse( appCmdLine(), TEXT("HDROUTPUT="), OutputName ) && FindWantedOutput( *OutputName ) != INDEX_NONE )
	{
		GHDR.Output = FindWantedOutput( *OutputName );
	}
	GHDR.MaxBrightness = Clamp( GHDR.MaxBrightness, GHDRMinBrightness, GHDRMaxBrightness );
	GHDR.PaperWhite = Clamp( GHDR.PaperWhite, GHDRMinPaperWhite, GHDRMaxPaperWhite );
	GHDR.RollOffStart = Clamp( GHDR.RollOffStart, 0.5f, 4.0f );
	GHDR.HighlightHue = Clamp( GHDR.HighlightHue, 0.0f, 1.0f );
	// (asked before the inis are read, the answer is the default's, and is asked again)
	GHDRLoaded = GConfig != NULL;
}

const FHDRSettings& HDRGetSettings()
{
	if( !GHDRLoaded )
	{
		LoadSettings();
	}
	return GHDR;
}

UBOOL HDRWanted()
{
	// (asked when the renderer starts: a renderer is made for a client only)
	return HDRGetSettings().bEnabled && !GIsEditor && !GIsUCC;
}

void HDRSetOutput( EHDROutput Output, const TCHAR* Reason )
{
	GHDROutput = Output;
	GHDRReason = Reason ? Reason : TEXT("");
	if( HDRGetSettings().bEnabled )
	{
		if( Output != HDRO_None )
		{
			debugf( NAME_Init, TEXT("HDR: output %s%s%s, at most %g nits, paper white %g nits"), GHDROutputNames[Output],
				GHDRReason.Len() ? TEXT(" (") : TEXT(""), GHDRReason.Len() ? *(GHDRReason + TEXT(")")) : TEXT(""), GHDR.MaxBrightness, GHDR.PaperWhite );
		}
		else
		{
			debugf( NAME_Init, TEXT("HDR: enabled, but the frame is not HDR: %s"), *GHDRReason );
		}
	}
}

EHDROutput HDRGetOutput()
{
	return GHDROutput;
}

const TCHAR* HDRGetOutputName( EHDROutput Output )
{
	return GHDROutputNames[Output];
}

void HDRSetBackBuffer( const void* Surface )
{
	GHDRBackBuffer = Surface;
}

UBOOL HDRIsOutputTarget( const FRenderTarget* Target )
{
	if( GHDROutput == HDRO_None || !GHDRBackBuffer || !Target )
	{
		return FALSE;
	}
	const FSurfaceRHIRef& Surface = Target->GetRenderTargetSurface();
	return (const void*)(FSurfaceRHIParamRef)Surface == GHDRBackBuffer;
}

FLOAT HDRGetMaxOutput( FLOAT DisplayGamma )
{
	const FLOAT Peak = Max( GHDR.MaxBrightness / GHDR.PaperWhite, 1.0f );
	return appPow( Peak, Max( DisplayGamma, 0.5f ) / HDR_DISPLAY_GAMMA );
}

FVector4 HDRGetShaderValues( FLOAT DisplayGamma )
{
	const FLOAT MaxOutput = HDRGetMaxOutput( DisplayGamma );
	// (the roll-off begins below the peak, at paper white when the peak is no higher)
	return FVector4( MaxOutput, Min( GHDR.RollOffStart, MaxOutput ), GHDR.HighlightHue, 0.0f );
}

UBOOL HDRTakeDumpRequest( FString& OutBaseFilename )
{
	if( !GHDRDumpRequest || GFrameCounter < GHDRDumpFrame )
	{
		return FALSE;
	}
	GHDRDumpRequest = FALSE;
	OutBaseFilename = GSys->ScreenShotPath * FString::Printf( TEXT("HDRDump%02i"), GHDRDumpNumber++ );
	return TRUE;
}

void HDRWriteFloatMap( const TCHAR* Filename, const FLOAT* Pixels, INT SizeX, INT SizeY )
{
	GFileManager->MakeDirectory( *FFilename(Filename).GetPath(), TRUE );
	FArchive* Ar = GFileManager->CreateFileWriter( Filename );
	if( !Ar )
	{
		debugf( NAME_Warning, TEXT("HDR: cannot write %s"), Filename );
		return;
	}
	// (a negative scale says the numbers are little endian; the format's rows run bottom first)
	const FString Header = FString::Printf( TEXT("PF\n%i %i\n-1.0\n"), SizeX, SizeY );
	Ar->Serialize( (void*)TCHAR_TO_ANSI(*Header), Header.Len() );
	TArray<FLOAT> Row;
	Row.Add( SizeX * 3 );
	for( INT Y = SizeY - 1; Y >= 0; Y-- )
	{
		const FLOAT* Source = Pixels + Y * SizeX * 4;
		for( INT X = 0; X < SizeX; X++ )
		{
			Row(X * 3 + 0) = Source[X * 4 + 0];
			Row(X * 3 + 1) = Source[X * 4 + 1];
			Row(X * 3 + 2) = Source[X * 4 + 2];
		}
		Ar->Serialize( &Row(0), SizeX * 3 * sizeof(FLOAT) );
	}
	delete Ar;
	debugf( TEXT("HDR: wrote %s (%ix%i)"), Filename, SizeX, SizeY );
}

UBOOL HDRGetValue( const TCHAR* Name, FLOAT& OutValue )
{
	const FHDRSettings& Settings = HDRGetSettings();
	if( appStricmp( Name, TEXT("Enabled") ) == 0 )
	{
		OutValue = Settings.bEnabled ? 1.0f : 0.0f;
	}
	else if( appStricmp( Name, TEXT("MaxBrightness") ) == 0 )
	{
		OutValue = Settings.MaxBrightness;
	}
	else if( appStricmp( Name, TEXT("PaperWhite") ) == 0 )
	{
		OutValue = Settings.PaperWhite;
	}
	else if( appStricmp( Name, TEXT("Output") ) == 0 )
	{
		OutValue = Settings.Output;
	}
	else if( appStricmp( Name, TEXT("RollOffStart") ) == 0 )
	{
		OutValue = Settings.RollOffStart;
	}
	else if( appStricmp( Name, TEXT("HighlightHue") ) == 0 )
	{
		OutValue = Settings.HighlightHue;
	}
	else
	{
		return FALSE;
	}
	return TRUE;
}

UBOOL HDRSetValue( const TCHAR* Name, FLOAT Value )
{
	HDRGetSettings();
	if( appStricmp( Name, TEXT("Enabled") ) == 0 )
	{
		GHDR.bEnabled = Value >= 0.5f;
		if( GConfig )
		{
			GConfig->SetBool( GHDRSection, TEXT("Enabled"), GHDR.bEnabled, GEngineIni );
		}
	}
	else if( appStricmp( Name, TEXT("MaxBrightness") ) == 0 )
	{
		GHDR.MaxBrightness = Clamp( Value, GHDRMinBrightness, GHDRMaxBrightness );
		if( GConfig )
		{
			GConfig->SetFloat( GHDRSection, TEXT("MaxBrightness"), GHDR.MaxBrightness, GEngineIni );
		}
	}
	else if( appStricmp( Name, TEXT("PaperWhite") ) == 0 )
	{
		GHDR.PaperWhite = Clamp( Value, GHDRMinPaperWhite, GHDRMaxPaperWhite );
		if( GConfig )
		{
			GConfig->SetFloat( GHDRSection, TEXT("PaperWhite"), GHDR.PaperWhite, GEngineIni );
		}
	}
	else if( appStricmp( Name, TEXT("RollOffStart") ) == 0 )
	{
		GHDR.RollOffStart = Clamp( Value, 0.5f, 4.0f );
		if( GConfig )
		{
			GConfig->SetFloat( GHDRSection, TEXT("RollOffStart"), GHDR.RollOffStart, GEngineIni );
		}
	}
	else if( appStricmp( Name, TEXT("HighlightHue") ) == 0 )
	{
		GHDR.HighlightHue = Clamp( Value, 0.0f, 1.0f );
		if( GConfig )
		{
			GConfig->SetFloat( GHDRSection, TEXT("HighlightHue"), GHDR.HighlightHue, GEngineIni );
		}
	}
	else if( appStricmp( Name, TEXT("Output") ) == 0 )
	{
		GHDR.Output = Clamp( appRound( Value ), 0, HDRW_Num - 1 );
		if( GConfig )
		{
			GConfig->SetString( GHDRSection, TEXT("Output"), GHDRWantedNames[GHDR.Output], GEngineIni );
		}
	}
	else
	{
		return FALSE;
	}
	if( GConfig )
	{
		GConfig->Flush( FALSE, GEngineIni );
	}
	return TRUE;
}

static UBOOL IsNumber( const FString& Token )
{
	return Token.Len() && ( appIsDigit( Token[0] ) || ( Token.Len() > 1 && Token[0] == '.' ) );
}

UBOOL HDRExec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	if( !ParseCommand( &Cmd, TEXT("HDR") ) )
	{
		return FALSE;
	}
	HDRGetSettings();
	if( ParseCommand( &Cmd, TEXT("PATTERN") ) )
	{
		// (alone it turns the picture on and off)
		FString PatternToken;
		GHDR.bPattern = ParseToken( Cmd, PatternToken, FALSE ) ? appAtoi( *PatternToken ) != 0 : !GHDR.bPattern;
		Ar.Logf( TEXT("HDR: calibration picture %s%s"), GHDR.bPattern ? TEXT("on: raise the maximum brightness (HDR - <nits>) until the inner box stops getting brighter than the ring around it") : TEXT("off"),
			HDRIsActive() ? TEXT("") : TEXT(" (shown only while the frame is HDR)") );
		return TRUE;
	}
	if( ParseCommand( &Cmd, TEXT("DUMP") ) )
	{
		// (DUMP <frames>: of the frame that many frames from now)
		GHDRDumpFrame = GFrameCounter + Max( appAtoi( Cmd ), 0 );
		GHDRDumpRequest = TRUE;
		Ar.Logf( TEXT("HDR: a frame's floating point pictures go to %s"), *GSys->ScreenShotPath );
		return TRUE;
	}
	if( ParseCommand( &Cmd, TEXT("OUTPUT") ) )
	{
		const FString Name = ParseToken( Cmd, FALSE );
		const INT Output = FindWantedOutput( *Name );
		if( Output == INDEX_NONE )
		{
			Ar.Logf( TEXT("HDR: OUTPUT Auto | HDR10 | scRGB | Preview") );
		}
		else
		{
			HDRSetValue( TEXT("Output"), Output );
			Ar.Logf( TEXT("HDR: output %s from the next start"), GHDRWantedNames[GHDR.Output] );
		}
		return TRUE;
	}

	if( ParseCommand( &Cmd, TEXT("TUNE") ) )
	{
		static const TCHAR* TuneNames[2] = { TEXT("RollOffStart"), TEXT("HighlightHue") };
		FString TuneToken;
		for( INT Index = 0; Index < ARRAY_COUNT(TuneNames) && ParseToken( Cmd, TuneToken, FALSE ); Index++ )
		{
			if( TuneToken != TEXT("-") && IsNumber( TuneToken ) )
			{
				HDRSetValue( TuneNames[Index], appAtof( *TuneToken ) );
			}
		}
		Ar.Logf( TEXT("HDR TUNE %g %g"), GHDR.RollOffStart, GHDR.HighlightHue );
		Ar.Logf( TEXT("  1. where highlights begin to roll off to the peak, in multiples of paper white (1)") );
		Ar.Logf( TEXT("  2. how far a rolled off highlight keeps its hue: 1 all of it, 0 it goes towards white (0.5)") );
		return TRUE;
	}

	// The line: on, the display's peak, paper white.
	static const TCHAR* Names[3] = { TEXT("Enabled"), TEXT("MaxBrightness"), TEXT("PaperWhite") };
	const UBOOL bWasEnabled = GHDR.bEnabled;
	FString Token;
	UBOOL bAlone = TRUE;
	for( INT Index = 0; Index < ARRAY_COUNT(Names) && ParseToken( Cmd, Token, FALSE ); Index++ )
	{
		bAlone = FALSE;
		if( Token == TEXT("-") )
		{
			continue;
		}
		if( !IsNumber( Token ) )
		{
			Ar.Logf( TEXT("HDR: '%s' is not a number; the values after it are not set"), *Token );
			break;
		}
		HDRSetValue( Names[Index], appAtof( *Token ) );
	}
	Ar.Logf( TEXT("HDR %i %g %g"), GHDR.bEnabled ? 1 : 0, GHDR.MaxBrightness, GHDR.PaperWhite );
	if( bAlone )
	{
		Ar.Logf( TEXT("  1. 1 HDR output, 0 off: from the next start") );
		Ar.Logf( TEXT("  2. the display's maximum brightness in nits: highlights are rolled off to it") );
		Ar.Logf( TEXT("  3. paper white in nits: white in the menus and the HUD, a white wall in the scene") );
		Ar.Logf( TEXT("  '-' keeps a value; HDR PATTERN shows and hides a calibration picture; HDR OUTPUT Auto|HDR10|scRGB|Preview") );
	}
	FString DisplayWhat;
	HDRDisplaySupport( &DisplayWhat );
	Ar.Logf( TEXT("  the display: %s"), *DisplayWhat );
	if( HDRIsActive() )
	{
		Ar.Logf( TEXT("  the frame is HDR: %s%s%s"), GHDROutputNames[GHDROutput], GHDRReason.Len() ? TEXT(", ") : TEXT(""), *GHDRReason );
	}
	else if( GHDR.bEnabled && bWasEnabled )
	{
		Ar.Logf( TEXT("  the frame is not HDR: %s"), *GHDRReason );
	}
	if( GHDR.bEnabled != bWasEnabled )
	{
		Ar.Logf( TEXT("  (%s from the next start)"), GHDR.bEnabled ? TEXT("on") : TEXT("off") );
	}
	return TRUE;
}

#endif // UT3_WITH_HDR
