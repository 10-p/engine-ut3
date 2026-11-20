/*=============================================================================
	UT3PostFX.cpp: the experimental post-processing's settings and console command (UT3PostFX.h).
=============================================================================*/

#include "EnginePrivate.h"
#include "UT3PostFX.h"

#if UT3_WITH_POSTFX

static const TCHAR* GPostFXSection = TEXT("PostFX");

enum EPostFXValueType { PFV_Bool, PFV_Int, PFV_Float };

/** One [PostFX] key: where it lives in FPostFXSettings, its default and its range. */
struct FPostFXValueDesc
{
	const TCHAR*		Name;
	EPostFXValueType	Type;
	INT					Offset;
	FLOAT				Default, Min, Max;
};

#define POSTFX_FIELD(Field) ((INT)STRUCT_OFFSET(FPostFXSettings,Field))
#define POSTFX_FACTOR(Index) (POSTFX_FIELD(BloomFactor) + (Index) * (INT)sizeof(FLOAT))

static const FPostFXValueDesc GPostFXValues[] =
{
	{ TEXT("Enabled"),					PFV_Bool,	POSTFX_FIELD(bEnabled),					1.0f,	0.0f,	1.0f },
	{ TEXT("AlwaysBlend"),				PFV_Bool,	POSTFX_FIELD(bAlwaysBlend),				0.0f,	0.0f,	1.0f },
	{ TEXT("SoftBloom"),				PFV_Bool,	POSTFX_FIELD(bSoftBloom),				1.0f,	0.0f,	1.0f },
	{ TEXT("BloomStrength"),			PFV_Float,	POSTFX_FIELD(BloomStrength),			1.0f,	0.0f,	4.0f },
	{ TEXT("BloomThreshold"),			PFV_Float,	POSTFX_FIELD(BloomThreshold),			0.8f,	0.0f,	4.0f },
	{ TEXT("BloomKnee"),				PFV_Float,	POSTFX_FIELD(BloomKnee),				0.4f,	0.01f,	4.0f },
	{ TEXT("BloomRadius"),				PFV_Float,	POSTFX_FIELD(BloomRadius),				0.4f,	0.0f,	1.0f },
	{ TEXT("BloomMapScaleInfluence"),	PFV_Float,	POSTFX_FIELD(BloomMapScaleInfluence),	1.0f,	0.0f,	1.0f },
	{ TEXT("BloomKernelScale"),			PFV_Float,	POSTFX_FIELD(BloomKernelScale),			1.0f,	0.25f,	1.36f },
	{ TEXT("BloomFactor0"),				PFV_Float,	POSTFX_FACTOR(0),						1.0f,	0.0f,	2.0f },
	{ TEXT("BloomFactor1"),				PFV_Float,	POSTFX_FACTOR(1),						0.8f,	0.0f,	2.0f },
	{ TEXT("BloomFactor2"),				PFV_Float,	POSTFX_FACTOR(2),						0.6f,	0.0f,	2.0f },
	{ TEXT("BloomFactor3"),				PFV_Float,	POSTFX_FACTOR(3),						0.4f,	0.0f,	2.0f },
	{ TEXT("BloomFactor4"),				PFV_Float,	POSTFX_FACTOR(4),						0.2f,	0.0f,	2.0f },
	{ TEXT("MotionBlurStrength"),		PFV_Float,	POSTFX_FIELD(MotionBlurStrength),		5.0f,	0.0f,	10.0f },
	{ TEXT("MotionBlurSamples"),		PFV_Int,	POSTFX_FIELD(MotionBlurSamples),		8.0f,	4.0f,	16.0f },
};

static FPostFXSettings	GPostFX;
static UBOOL			GPostFXLoaded = FALSE;
/** Whether a changed setting is written to the engine ini (not while a list of variants plays). */
static UBOOL			GPostFXSave = TRUE;

static FLOAT ReadValue( const FPostFXValueDesc& Desc )
{
	const BYTE* Address = (const BYTE*)&GPostFX + Desc.Offset;
	return Desc.Type == PFV_Float ? *(const FLOAT*)Address : Desc.Type == PFV_Int ? (FLOAT)*(const INT*)Address : (*(const UBOOL*)Address ? 1.0f : 0.0f);
}

static void WriteValue( const FPostFXValueDesc& Desc, FLOAT Value )
{
	BYTE* Address = (BYTE*)&GPostFX + Desc.Offset;
	Value = Clamp( Value, Desc.Min, Desc.Max );
	if( Desc.Type == PFV_Float )
	{
		*(FLOAT*)Address = Value;
	}
	else if( Desc.Type == PFV_Int )
	{
		*(INT*)Address = appRound( Value );
	}
	else
	{
		*(UBOOL*)Address = Value >= 0.5f;
	}
}

static FString ToneMapSection( INT ToneMapper )
{
	return FString::Printf( TEXT("PostFX.ToneMap.%s"), GPostFXToneMappers[ToneMapper].Name );
}

static INT FindToneMapper( const TCHAR* Name )
{
	for( INT Index = 0; Index < GPostFXNumToneMappers; Index++ )
	{
		if( appStricmp( GPostFXToneMappers[Index].Name, Name ) == 0 )
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

static void SetDefaults()
{
	appMemzero( &GPostFX, sizeof(GPostFX) );
	for( INT Index = 0; Index < ARRAY_COUNT(GPostFXValues); Index++ )
	{
		WriteValue( GPostFXValues[Index], GPostFXValues[Index].Default );
	}
	GPostFX.ToneMapper = 0;
	for( INT ToneMapper = 0; ToneMapper < GPostFXNumToneMappers; ToneMapper++ )
	{
		for( INT Index = 0; Index < GPostFXToneMappers[ToneMapper].NumValues; Index++ )
		{
			GPostFX.ToneMapValues[ToneMapper][Index] = GPostFXToneMappers[ToneMapper].Values[Index].Default;
		}
	}
}

/** The keys the ini has replace the defaults. */
static void LoadSettings()
{
	check( GPostFXNumToneMappers <= POSTFX_MAX_TONEMAPPERS );
	SetDefaults();
	if( GConfig )
	{
		for( INT Index = 0; Index < ARRAY_COUNT(GPostFXValues); Index++ )
		{
			const FPostFXValueDesc& Desc = GPostFXValues[Index];
			if( Desc.Type == PFV_Bool )
			{
				UBOOL Value = FALSE;
				if( GConfig->GetBool( GPostFXSection, Desc.Name, Value, GEngineIni ) )
				{
					WriteValue( Desc, Value ? 1.0f : 0.0f );
				}
			}
			else
			{
				FLOAT Value = 0.0f;
				if( GConfig->GetFloat( GPostFXSection, Desc.Name, Value, GEngineIni ) )
				{
					WriteValue( Desc, Value );
				}
			}
		}
		FString ToneMapperName;
		if( GConfig->GetString( GPostFXSection, TEXT("ToneMapper"), ToneMapperName, GEngineIni ) )
		{
			const INT ToneMapper = FindToneMapper( *ToneMapperName );
			if( ToneMapper != INDEX_NONE )
			{
				GPostFX.ToneMapper = ToneMapper;
			}
			else
			{
				debugf( NAME_Warning, TEXT("PostFX: no tone mapper '%s', %s is used"), *ToneMapperName, GPostFXToneMappers[0].Name );
			}
		}
		for( INT ToneMapper = 0; ToneMapper < GPostFXNumToneMappers; ToneMapper++ )
		{
			const FPostFXToneMapper& Mapper = GPostFXToneMappers[ToneMapper];
			for( INT Index = 0; Index < Mapper.NumValues; Index++ )
			{
				FLOAT Value = 0.0f;
				if( GConfig->GetFloat( *ToneMapSection(ToneMapper), Mapper.Values[Index].Name, Value, GEngineIni ) )
				{
					GPostFX.ToneMapValues[ToneMapper][Index] = Clamp( Value, Mapper.Values[Index].Min, Mapper.Values[Index].Max );
				}
			}
		}
	}
	GPostFXLoaded = TRUE;
	debugf( NAME_Init, TEXT("PostFX: %s, soft bloom %s, tone mapper %s, motion blur strength %g with %i samples"),
		GPostFX.bEnabled ? TEXT("on") : TEXT("off"), GPostFX.bSoftBloom ? TEXT("on") : TEXT("off"),
		GPostFXToneMappers[GPostFX.ToneMapper].Name, GPostFX.MotionBlurStrength, GPostFX.MotionBlurSamples );
}

static void EnsureLoaded()
{
	if( !GPostFXLoaded )
	{
		LoadSettings();
	}
}

/*-----------------------------------------------------------------------------
	POSTFX PLAY: a tuning aid. Each line of a text file is a set of settings, "<name>=<value> <name>=<value> ...",
	shown for a number of frames before the next line's; an empty line changes nothing. A screen shot is taken of
	each line's last frame, so one run gives a picture of every line. Nothing a line sets is saved.
-----------------------------------------------------------------------------*/

extern UBOOL		GScreenShotRequest;
extern FString		GScreenShotName;

static TArray<FString>	GPostFXPlayLines;
static QWORD			GPostFXPlayStart = 0;
static INT				GPostFXPlayFrames = 30;
static INT				GPostFXPlayLine = INDEX_NONE;

static void TickPlay()
{
	if( GPostFXPlayLines.Num() )
	{
		const INT Line = (INT)((GFrameCounter - GPostFXPlayStart) / GPostFXPlayFrames);
		if( Line >= GPostFXPlayLines.Num() )
		{
			GPostFXPlayLines.Empty();
		}
		else if( Line != GPostFXPlayLine )
		{
			GPostFXPlayLine = Line;
			GPostFXSave = FALSE;
			const TCHAR* Text = *GPostFXPlayLines(Line);
			FString Token;
			while( ParseToken( Text, Token, FALSE ) )
			{
				FString Name, Value;
				if( !Token.Split( TEXT("="), &Name, &Value ) || !PostFXSetValueString( *Name, *Value ) )
				{
					debugf( NAME_Warning, TEXT("PostFX: PLAY line %i: '%s' sets nothing"), Line + 1, *Token );
				}
			}
			GPostFXSave = TRUE;
			debugf( TEXT("PostFX: PLAY line %i at frame %u: %s"), Line + 1, (DWORD)GFrameCounter, *GPostFXPlayLines(Line) );
		}
		// A screen shot of each line, of the last frame it is shown for: ScreenShots/PostFXPlay<line>.
		if( GPostFXPlayLines.Num() && (GFrameCounter - GPostFXPlayStart) % GPostFXPlayFrames == (QWORD)(GPostFXPlayFrames - 1) )
		{
			GScreenShotName = FString::Printf( TEXT("PostFXPlay%02i-"), Line + 1 );
			GScreenShotRequest = TRUE;
		}
	}
}

const FPostFXSettings& PostFXGetSettings()
{
	EnsureLoaded();
	TickPlay();
	return GPostFX;
}

static const FPostFXValueDesc* FindValue( const TCHAR* Name )
{
	for( INT Index = 0; Index < ARRAY_COUNT(GPostFXValues); Index++ )
	{
		if( appStricmp( GPostFXValues[Index].Name, Name ) == 0 )
		{
			return &GPostFXValues[Index];
		}
	}
	return NULL;
}

/** "<ToneMapper>.<Value>" to its indices. */
static UBOOL FindToneMapValue( const TCHAR* Name, INT& OutToneMapper, INT& OutIndex )
{
	const TCHAR* Dot = appStrchr( Name, '.' );
	if( Dot )
	{
		const INT ToneMapper = FindToneMapper( *FString(Name).Left( Dot - Name ) );
		if( ToneMapper != INDEX_NONE )
		{
			for( INT Index = 0; Index < GPostFXToneMappers[ToneMapper].NumValues; Index++ )
			{
				if( appStricmp( GPostFXToneMappers[ToneMapper].Values[Index].Name, Dot + 1 ) == 0 )
				{
					OutToneMapper = ToneMapper;
					OutIndex = Index;
					return TRUE;
				}
			}
		}
	}
	return FALSE;
}

UBOOL PostFXGetValue( const TCHAR* Name, FLOAT& OutValue )
{
	EnsureLoaded();
	INT ToneMapper = 0, Index = 0;
	if( const FPostFXValueDesc* Desc = FindValue( Name ) )
	{
		OutValue = ReadValue( *Desc );
		return TRUE;
	}
	else if( appStricmp( Name, TEXT("ToneMapper") ) == 0 )
	{
		OutValue = GPostFX.ToneMapper;
		return TRUE;
	}
	else if( FindToneMapValue( Name, ToneMapper, Index ) )
	{
		OutValue = GPostFX.ToneMapValues[ToneMapper][Index];
		return TRUE;
	}
	return FALSE;
}

UBOOL PostFXSetValue( const TCHAR* Name, FLOAT Value )
{
	EnsureLoaded();
	INT ToneMapper = 0, Index = 0;
	if( const FPostFXValueDesc* Desc = FindValue( Name ) )
	{
		WriteValue( *Desc, Value );
		if( GConfig && GPostFXSave )
		{
			if( Desc->Type == PFV_Bool )
			{
				GConfig->SetBool( GPostFXSection, Desc->Name, ReadValue( *Desc ) != 0.0f, GEngineIni );
			}
			else if( Desc->Type == PFV_Int )
			{
				GConfig->SetInt( GPostFXSection, Desc->Name, appRound( ReadValue( *Desc ) ), GEngineIni );
			}
			else
			{
				GConfig->SetFloat( GPostFXSection, Desc->Name, ReadValue( *Desc ), GEngineIni );
			}
		}
	}
	else if( appStricmp( Name, TEXT("ToneMapper") ) == 0 )
	{
		GPostFX.ToneMapper = Clamp( appRound( Value ), 0, GPostFXNumToneMappers - 1 );
		if( GConfig && GPostFXSave )
		{
			GConfig->SetString( GPostFXSection, TEXT("ToneMapper"), GPostFXToneMappers[GPostFX.ToneMapper].Name, GEngineIni );
		}
	}
	else if( FindToneMapValue( Name, ToneMapper, Index ) )
	{
		const FPostFXToneMapValue& Desc = GPostFXToneMappers[ToneMapper].Values[Index];
		GPostFX.ToneMapValues[ToneMapper][Index] = Clamp( Value, Desc.Min, Desc.Max );
		if( GConfig && GPostFXSave )
		{
			GConfig->SetFloat( *ToneMapSection(ToneMapper), Desc.Name, GPostFX.ToneMapValues[ToneMapper][Index], GEngineIni );
		}
	}
	else
	{
		return FALSE;
	}
	if( GConfig && GPostFXSave )
	{
		GConfig->Flush( FALSE, GEngineIni );
	}
	return TRUE;
}

UBOOL PostFXGetValueString( const TCHAR* Name, FString& OutValue )
{
	EnsureLoaded();
	if( appStricmp( Name, TEXT("ToneMapper") ) == 0 )
	{
		OutValue = GPostFXToneMappers[GPostFX.ToneMapper].Name;
		return TRUE;
	}
	FLOAT Value = 0.0f;
	if( PostFXGetValue( Name, Value ) )
	{
		const FPostFXValueDesc* Desc = FindValue( Name );
		OutValue = (Desc && Desc->Type != PFV_Float) ? FString::Printf( TEXT("%i"), appRound( Value ) ) : FString::Printf( TEXT("%g"), Value );
		return TRUE;
	}
	return FALSE;
}

UBOOL PostFXSetValueString( const TCHAR* Name, const TCHAR* Value )
{
	if( appStricmp( Name, TEXT("ToneMapper") ) == 0 && !appIsDigit( Value[0] ) )
	{
		const INT ToneMapper = FindToneMapper( Value );
		return ToneMapper != INDEX_NONE && PostFXSetValue( Name, ToneMapper );
	}
	if( appStricmp( Value, TEXT("True") ) == 0 )
	{
		return PostFXSetValue( Name, 1.0f );
	}
	if( appStricmp( Value, TEXT("False") ) == 0 )
	{
		return PostFXSetValue( Name, 0.0f );
	}
	return PostFXSetValue( Name, appAtof( Value ) );
}

void PostFXGetValueNames( TArray<FString>& OutNames )
{
	for( INT Index = 0; Index < ARRAY_COUNT(GPostFXValues); Index++ )
	{
		new(OutNames) FString( GPostFXValues[Index].Name );
	}
	new(OutNames) FString( TEXT("ToneMapper") );
	for( INT ToneMapper = 0; ToneMapper < GPostFXNumToneMappers; ToneMapper++ )
	{
		for( INT Index = 0; Index < GPostFXToneMappers[ToneMapper].NumValues; Index++ )
		{
			new(OutNames) FString( FString::Printf( TEXT("%s.%s"), GPostFXToneMappers[ToneMapper].Name, GPostFXToneMappers[ToneMapper].Values[Index].Name ) );
		}
	}
}

UBOOL PostFXExec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	if( !ParseCommand( &Cmd, TEXT("POSTFX") ) )
	{
		return FALSE;
	}
	EnsureLoaded();
	if( ParseCommand( &Cmd, TEXT("SET") ) )
	{
		const FString Name = ParseToken( Cmd, FALSE );
		const FString Value = ParseToken( Cmd, FALSE );
		FString NewValue;
		if( Name.Len() && Value.Len() && PostFXSetValueString( *Name, *Value ) && PostFXGetValueString( *Name, NewValue ) )
		{
			Ar.Logf( TEXT("PostFX: %s = %s"), *Name, *NewValue );
		}
		else
		{
			Ar.Logf( TEXT("PostFX: SET <name> <value>; no setting '%s' (POSTFX DUMP lists them)"), *Name );
		}
	}
	else if( ParseCommand( &Cmd, TEXT("PLAY") ) )
	{
		const FString Filename = ParseToken( Cmd, FALSE );
		const INT Frames = appAtoi( Cmd );
		FString Text;
		GPostFXPlayLines.Empty();
		if( appLoadFileToString( Text, *Filename ) )
		{
			Text.Replace( TEXT("\r"), TEXT("") ).ParseIntoArray( &GPostFXPlayLines, TEXT("\n"), FALSE );
			GPostFXPlayStart = GFrameCounter;
			GPostFXPlayFrames = Frames > 0 ? Frames : 30;
			GPostFXPlayLine = INDEX_NONE;
		}
		Ar.Logf( TEXT("PostFX: PLAY %s: %i lines, %i frames each"), *Filename, GPostFXPlayLines.Num(), GPostFXPlayFrames );
	}
	else if( ParseCommand( &Cmd, TEXT("ENABLE") ) )
	{
		PostFXSetValue( TEXT("Enabled"), appAtoi( Cmd ) != 0 ? 1.0f : 0.0f );
		Ar.Logf( TEXT("PostFX: %s"), GPostFX.bEnabled ? TEXT("on") : TEXT("off") );
	}
	else if( ParseCommand( &Cmd, TEXT("RESET") ) )
	{
		TArray<FString> Names;
		PostFXGetValueNames( Names );
		const UBOOL bEnabled = GPostFX.bEnabled;
		SetDefaults();
		GPostFX.bEnabled = bEnabled;
		for( INT Index = 0; Index < Names.Num(); Index++ )
		{
			FLOAT Value = 0.0f;
			PostFXGetValue( *Names(Index), Value );
			PostFXSetValue( *Names(Index), Value );
		}
		Ar.Logf( TEXT("PostFX: every setting is at its default") );
	}
	else
	{
		// DUMP, and the command alone
		TArray<FString> Names;
		PostFXGetValueNames( Names );
		Ar.Logf( TEXT("PostFX: shaders %s"), PostFXShadersAvailable() ? TEXT("available") : TEXT("missing (retail's post-processing draws)") );
		for( INT Index = 0; Index < Names.Num(); Index++ )
		{
			FString Value;
			PostFXGetValueString( *Names(Index), Value );
			Ar.Logf( TEXT("  %s = %s"), *Names(Index), *Value );
		}
	}
	return TRUE;
}

#endif // UT3_WITH_POSTFX
