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
static INT		GAutoFovLastOwn		= INDEX_NONE;

// OwnFovControllers: the player controller classes, by name, whose views AutoFOV leaves as they are (with their
// subclasses). bReported: "not loaded" was said once.
struct FAutoFovOwnFovClass
{
	FString	Package;
	FString	Class;
	UBOOL	bReported;
};
static TArray<FAutoFovOwnFovClass> GAutoFovOwnFov;

// OwnFovRefresh: the function of such a controller that works its field of view out again, called when the window
// changes size (NAME_None: none). The window's size seen at the last tick, and the one the controllers last had.
static FName		GAutoFovRefresh		= NAME_None;
static FIntPoint	GAutoFovSizeSeen( -1, -1 );
static FIntPoint	GAutoFovSizeDone( -1, -1 );
static DWORD		GAutoFovSizeFrame	= 0;

// The last controller class looked up and the entry it falls under (INDEX_NONE: none); its names guard against
// another class allocated where a collected one was.
static UClass*	GAutoFovSeenClass	= NULL;
static FName	GAutoFovSeenName	= NAME_None;
static FName	GAutoFovSeenOuter	= NAME_None;
static INT		GAutoFovSeenOwn		= INDEX_NONE;

static const TCHAR* AutoFovModeName( INT Mode )
{
	return Mode==AUTOFOV_Off ? TEXT("Off") : Mode==AUTOFOV_HorPlus ? TEXT("HorPlus") : TEXT("Adaptive");
}

/** OwnFovControllers' comma-separated Package.Class names; an entry of another form is said and dropped. */
static void ufrontParseOwnFov( const FString& List )
{
	GAutoFovOwnFov.Empty();
	TArray<FString> Names;
	List.ParseIntoArray( &Names, TEXT(","), TRUE );
	for( INT i = 0; i < Names.Num(); i++ )
	{
		FString Name = Names(i);
		Name.Trim();
		Name.TrimTrailing();
		if( !Name.Len() )
		{
			continue;
		}
		const INT Dot = Name.InStr( TEXT(".") );
		if( Dot <= 0 || Dot == Name.Len() - 1 || Name.InStr( TEXT("."), TRUE ) != Dot )
		{
			warnf( NAME_Warning, TEXT("[AutoFOV] OwnFovControllers: '%s' is not Package.Class; ignored"), *Name );
			continue;
		}
		FAutoFovOwnFovClass* Entry = new(GAutoFovOwnFov) FAutoFovOwnFovClass;
		Entry->Package   = Name.Left( Dot );
		Entry->Class     = Name.Mid( Dot + 1 );
		Entry->bReported = FALSE;
	}
}

static FString AutoFovOwnFovList()
{
	FString List;
	for( INT i = 0; i < GAutoFovOwnFov.Num(); i++ )
	{
		List += FString::Printf( TEXT("%s%s.%s"), i ? TEXT(",") : TEXT(""), *GAutoFovOwnFov(i).Package, *GAutoFovOwnFov(i).Class );
	}
	return List.Len() ? List : FString( TEXT("(none)") );
}

static void ufrontParseAutoFov()
{
	GAutoFovParsed = TRUE;
	INT   Mode = GAutoFovMode;
	FLOAT Ref  = GAutoFovRef;
	FString OwnFov, Refresh;
	if( GConfig )
	{
		GConfig->GetInt   ( TEXT("ufront.AutoFOV"), TEXT("AutoFOV"),                Mode, GEngineIni );
		GConfig->GetFloat ( TEXT("ufront.AutoFOV"), TEXT("ReferenceAspect"),        Ref,  GEngineIni );
		GConfig->GetBool  ( TEXT("ufront.AutoFOV"), TEXT("SplitClampToFullScreen"), GAutoFovSplitClamp, GEngineIni );
		GConfig->GetString( TEXT("ufront.AutoFOV"), TEXT("OwnFovControllers"),      OwnFov, GEngineIni );
		GConfig->GetString( TEXT("ufront.AutoFOV"), TEXT("OwnFovRefresh"),          Refresh, GEngineIni );
	}
	Refresh.Trim();
	Refresh.TrimTrailing();
	GAutoFovRefresh = Refresh.Len() ? FName( *Refresh ) : NAME_None;
	GAutoFovMode = Clamp( Mode, (INT)AUTOFOV_Off, (INT)AUTOFOV_Adaptive );
	GAutoFovRef  = (Ref > 0.01f) ? Ref : (4.0f / 3.0f);
	GAutoFovLog  = ParseParam( appCmdLine(), TEXT("UFRONTLOG") );
	ufrontParseOwnFov( OwnFov );
	debugf( NAME_Init, TEXT("[AutoFOV] mode=%i (%s) referenceAspect=%f splitClampToFullScreen=%i ownFovControllers=%s ownFovRefresh=%s"), GAutoFovMode, AutoFovModeName(GAutoFovMode), GAutoFovRef, GAutoFovSplitClamp, *AutoFovOwnFovList(), GAutoFovRefresh != NAME_None ? *GAutoFovRefresh.ToString() : TEXT("(none)") );
}

/** The loaded class an OwnFovControllers entry names, or NULL; looked up without adding to the name table. */
static UClass* AutoFovFindOwnFovClass( const FAutoFovOwnFovClass& Entry )
{
	const FName PackageName( *Entry.Package, FNAME_Find );
	const FName ClassName( *Entry.Class, FNAME_Find );
	if( PackageName == NAME_None || ClassName == NAME_None )
	{
		return NULL;
	}
	UObject* Package = UObject::StaticFindObjectFast( UPackage::StaticClass(), NULL, PackageName );
	return Package ? (UClass*)UObject::StaticFindObjectFast( UClass::StaticClass(), Package, ClassName ) : NULL;
}

/**
 * The OwnFovControllers entry a player controller's class is or derives from, INDEX_NONE for none. Looked up once
 * per class: a class that derives from a listed one has it loaded, so the answer for a class does not change.
 */
static INT AutoFovOwnFovIndex( UClass* ControllerClass )
{
	if( !ControllerClass || !GAutoFovOwnFov.Num() )
	{
		return INDEX_NONE;
	}
	const FName OuterName = ControllerClass->GetOuter() ? ControllerClass->GetOuter()->GetFName() : NAME_None;
	if( ControllerClass == GAutoFovSeenClass && ControllerClass->GetFName() == GAutoFovSeenName && OuterName == GAutoFovSeenOuter )
	{
		return GAutoFovSeenOwn;
	}
	GAutoFovSeenClass = ControllerClass;
	GAutoFovSeenName  = ControllerClass->GetFName();
	GAutoFovSeenOuter = OuterName;
	GAutoFovSeenOwn   = INDEX_NONE;
	for( INT i = 0; i < GAutoFovOwnFov.Num(); i++ )
	{
		FAutoFovOwnFovClass& Entry = GAutoFovOwnFov(i);
		UClass* Listed = AutoFovFindOwnFovClass( Entry );
		if( !Listed )
		{
			if( !Entry.bReported )
			{
				Entry.bReported = TRUE;
				debugf( TEXT("[AutoFOV] OwnFovControllers: %s.%s is not a loaded class yet; it counts once it is"), *Entry.Package, *Entry.Class );
			}
			continue;
		}
		if( GAutoFovSeenOwn == INDEX_NONE && ControllerClass->IsChildOf( Listed ) )
		{
			GAutoFovSeenOwn = i;
		}
	}
	return GAutoFovSeenOwn;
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

FLOAT ufrontEffectiveFov( FLOAT BaseFov, FLOAT SizeX, FLOAT SizeY, UBOOL bLog, UClass* ControllerClass )
{
	const DOUBLE K = AutoFovWiden( SizeX, SizeY );
	// A controller that widens its own field of view keeps it: widened again, it would be a fish-eye.
	const INT Own = GAutoFovMode != AUTOFOV_Off ? AutoFovOwnFovIndex( ControllerClass ) : INDEX_NONE;
	FLOAT Effective = BaseFov;
	if( K != 1.0 && Own == INDEX_NONE )
	{
		const DOUBLE Base = Clamp( BaseFov, 1.0f, 170.0f );
		Effective = (FLOAT)( appAtan( appTan( Base * PI / 360.0 ) * K ) * 360.0 / PI );
		Effective = Clamp( Effective, 1.0f, 170.0f );
	}
	// One line whenever the inputs change (the view's size, the base field of view by more than half a degree, the
	// mode, whether the controller keeps its own): the sibling engines' format, which the front end's AutoFOV test
	// reads, and why when the view is left alone. A zoom costs a line per frame of its interpolation, once.
	if( bLog && GAutoFovLog && ( SizeX != GAutoFovLastX || SizeY != GAutoFovLastY || Abs(BaseFov - GAutoFovLastBase) > 0.5f || GAutoFovMode != GAutoFovLastMode || Own != GAutoFovLastOwn ) )
	{
		GAutoFovLastX    = SizeX;
		GAutoFovLastY    = SizeY;
		GAutoFovLastBase = BaseFov;
		GAutoFovLastMode = GAutoFovMode;
		GAutoFovLastOwn  = Own;
		if( GAutoFovMode != AUTOFOV_Off )
		{
			FString Why;
			if( Own != INDEX_NONE )
			{
				const FString Listed = GAutoFovOwnFov(Own).Package + TEXT(".") + GAutoFovOwnFov(Own).Class;
				const FString Controller = ControllerClass->GetPathName();
				Why = Controller == Listed
					? FString::Printf( TEXT(" (left alone: the player controller %s is in OwnFovControllers)"), *Controller )
					: FString::Printf( TEXT(" (left alone: the player controller %s is a %s, which is in OwnFovControllers)"), *Controller, *Listed );
			}
			debugf( TEXT("[AutoFOV] viewport=%ix%i aspect=%f base=%f effective=%f%s"), appRound(SizeX), appRound(SizeY), SizeX / SizeY, BaseFov, Effective, *Why );
		}
	}
	return Effective;
}

void ufrontLogWeaponFov( INT SizeX, INT SizeY, FLOAT BaseFov, FLOAT DrawFov )
{
	// Called from the weapon's draw, on the rendering thread where there is one: the ini was read by then (the
	// view's own field of view is worked out first), and lines from that thread are buffered by the log.
	static INT		LastX		= -1;
	static INT		LastY		= -1;
	static FLOAT	LastBase	= -1.0f;
	static FLOAT	LastDraw	= -1.0f;
	if( !GAutoFovLog || !GAutoFovParsed || GAutoFovMode == AUTOFOV_Off )
	{
		return;
	}
	if( SizeX != LastX || SizeY != LastY || Abs(BaseFov - LastBase) > 0.5f || Abs(DrawFov - LastDraw) > 0.01f )
	{
		LastX    = SizeX;
		LastY    = SizeY;
		LastBase = BaseFov;
		LastDraw = DrawFov;
		debugf( TEXT("[AutoFOV] weapon viewport=%ix%i base=%f drawFov=%f"), SizeX, SizeY, BaseFov, DrawFov );
	}
}

void ufrontAutoFovViewportTick( UGameViewportClient* Client )
{
	if( !GAutoFovParsed )
	{
		ufrontParseAutoFov();
	}
	if( GAutoFovRefresh == NAME_None || !Client || !Client->Viewport || !GEngine )
	{
		return;
	}
	// A new size counts from the next tick: a frame has been drawn at it by then, so the controller's script reads
	// it from its canvas. The first size is the one the controllers work out for themselves.
	const FIntPoint Size( Client->Viewport->GetSizeX(), Client->Viewport->GetSizeY() );
	if( Size != GAutoFovSizeSeen )
	{
		GAutoFovSizeSeen = Size;
		GAutoFovSizeFrame = (DWORD)GFrameCounter;
		return;
	}
	if( Size == GAutoFovSizeDone )
	{
		return;
	}
	const UBOOL bFirst = GAutoFovSizeDone.X < 0;
	GAutoFovSizeDone = Size;
	if( bFirst )
	{
		return;
	}
	INT Called = 0;
	for( INT PlayerIndex = 0; PlayerIndex < GEngine->GamePlayers.Num(); PlayerIndex++ )
	{
		ULocalPlayer* Player = GEngine->GamePlayers(PlayerIndex);
		APlayerController* Controller = Player ? Player->Actor : NULL;
		if( !Controller || Controller->IsPendingKill() || AutoFovOwnFovIndex( Controller->GetClass() ) == INDEX_NONE )
		{
			continue;
		}
		UFunction* Function = Controller->FindFunction( GAutoFovRefresh );
		if( Function && Function->ParmsSize == 0 )
		{
			Controller->ProcessEvent( Function, NULL );
			Called++;
		}
	}
	if( GAutoFovLog && Called )
	{
		debugf( TEXT("[AutoFOV] window %ix%i from frame %u: %s on %i player controller(s) at frame %u"), Size.X, Size.Y, GAutoFovSizeFrame, *GAutoFovRefresh.ToString(), Called, (DWORD)GFrameCounter );
	}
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
