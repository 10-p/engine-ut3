/*=============================================================================
	UnAutoFov.cpp: AutoFOV (AutoFov.h).
=============================================================================*/

#include "EnginePrivate.h"
#include "AutoFov.h"

// Read once from [ufront.AutoFOV] of the engine ini (the section the sibling engines share); AUTOFOV on the
// console changes the mode for the session.
static UBOOL	GAutoFovParsed		= FALSE;
static INT		GAutoFovMode		= AUTOFOV_Adaptive;
static FLOAT	GAutoFovRef			= 4.0f / 3.0f;
static UBOOL	GAutoFovSplitClamp	= TRUE;
static UBOOL	GAutoFovLog			= FALSE;
static FLOAT	GAutoFovLastX		= -1.0f;
static FLOAT	GAutoFovLastY		= -1.0f;
static FLOAT	GAutoFovLastBase	= -1.0f;
static INT		GAutoFovLastMode	= -1;

static const TCHAR* AutoFovModeName( INT Mode )
{
	return Mode==AUTOFOV_Off ? TEXT("Off") : Mode==AUTOFOV_HorPlus ? TEXT("HorPlus") : TEXT("Adaptive");
}

static void ufrontParseAutoFov()
{
	GAutoFovParsed = TRUE;
	INT   Mode = GAutoFovMode;
	FLOAT Ref  = GAutoFovRef;
	if( GConfig )
	{
		GConfig->GetInt  ( TEXT("ufront.AutoFOV"), TEXT("AutoFOV"),                Mode, GEngineIni );
		GConfig->GetFloat( TEXT("ufront.AutoFOV"), TEXT("ReferenceAspect"),        Ref,  GEngineIni );
		GConfig->GetBool ( TEXT("ufront.AutoFOV"), TEXT("SplitClampToFullScreen"), GAutoFovSplitClamp, GEngineIni );
	}
	GAutoFovMode = Clamp( Mode, (INT)AUTOFOV_Off, (INT)AUTOFOV_Adaptive );
	GAutoFovRef  = (Ref > 0.01f) ? Ref : (4.0f / 3.0f);
	GAutoFovLog  = ParseParam( appCmdLine(), TEXT("UFRONTLOG") );
	debugf( NAME_Init, TEXT("[AutoFOV] mode=%i (%s) referenceAspect=%f splitClampToFullScreen=%i"), GAutoFovMode, AutoFovModeName(GAutoFovMode), GAutoFovRef, GAutoFovSplitClamp );
}

/** How much wider than the reference the view is, in the tangent of the half angle; 1 for "leave it". */
static DOUBLE AutoFovWiden( FLOAT SizeX, FLOAT SizeY )
{
	if( !GAutoFovParsed )
	{
		ufrontParseAutoFov();
	}
	if( GAutoFovMode == AUTOFOV_Off || SizeX <= 0.0f || SizeY <= 0.0f )
	{
		return 1.0;
	}
	const DOUBLE K = ((DOUBLE)SizeX / (DOUBLE)SizeY) / (DOUBLE)GAutoFovRef;
	// At the reference aspect nothing may change, bit for bit (1024x768): the ini's 1.333333 is not exactly 4/3,
	// and 2*atan(tan(x)) is not exactly x in floating point.
	if( Abs(K - 1.0) < 1e-4 )
	{
		return 1.0;
	}
	if( GAutoFovMode == AUTOFOV_Adaptive && K < 1.0 )
	{
		return 1.0;
	}
	return K;
}

FLOAT ufrontEffectiveFov( FLOAT BaseFov, FLOAT SizeX, FLOAT SizeY, UBOOL bLog )
{
	const DOUBLE K = AutoFovWiden( SizeX, SizeY );
	FLOAT Effective = BaseFov;
	if( K != 1.0 )
	{
		const DOUBLE Base = Clamp( BaseFov, 1.0f, 170.0f );
		Effective = (FLOAT)( appAtan( appTan( Base * PI / 360.0 ) * K ) * 360.0 / PI );
		Effective = Clamp( Effective, 1.0f, 170.0f );
	}
	// One line whenever the inputs change (the view's size, the base field of view by more than half a degree, the
	// mode): the sibling engines' format, which the front end's AutoFOV test reads. A zoom costs a line per frame
	// of its interpolation, once.
	if( bLog && GAutoFovLog && ( SizeX != GAutoFovLastX || SizeY != GAutoFovLastY || Abs(BaseFov - GAutoFovLastBase) > 0.5f || GAutoFovMode != GAutoFovLastMode ) )
	{
		GAutoFovLastX    = SizeX;
		GAutoFovLastY    = SizeY;
		GAutoFovLastBase = BaseFov;
		GAutoFovLastMode = GAutoFovMode;
		if( GAutoFovMode != AUTOFOV_Off )
		{
			debugf( TEXT("[AutoFOV] viewport=%ix%i aspect=%f base=%f effective=%f"), appRound(SizeX), appRound(SizeY), SizeX / SizeY, BaseFov, Effective );
		}
	}
	return Effective;
}

UBOOL ufrontAutoFovSplitClamp()
{
	if( !GAutoFovParsed )
	{
		ufrontParseAutoFov();
	}
	return GAutoFovSplitClamp && GAutoFovMode != AUTOFOV_Off;
}

UBOOL ufrontAutoFovExec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	if( !ParseCommand(&Cmd,TEXT("AUTOFOV")) )
	{
		return FALSE;
	}
	if( !GAutoFovParsed )
	{
		ufrontParseAutoFov();
	}
	const FString Word = ParseToken( Cmd, 0 );
	if( Word.Len() )
	{
		if( Word == TEXT("Off") || Word == TEXT("0") )				GAutoFovMode = AUTOFOV_Off;
		else if( Word == TEXT("HorPlus") || Word == TEXT("1") )		GAutoFovMode = AUTOFOV_HorPlus;
		else if( Word == TEXT("Adaptive") || Word == TEXT("2") )	GAutoFovMode = AUTOFOV_Adaptive;
		else Ar.Logf( TEXT("AUTOFOV: unknown mode '%s' (Off, HorPlus, Adaptive or 0, 1, 2)"), *Word );
	}
	Ar.Logf( TEXT("[AutoFOV] mode=%i (%s) referenceAspect=%f"), GAutoFovMode, AutoFovModeName(GAutoFovMode), GAutoFovRef );
	return TRUE;
}
