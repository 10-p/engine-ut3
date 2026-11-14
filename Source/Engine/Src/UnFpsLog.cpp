/*=============================================================================
	UnFpsLog.cpp: the frame rate in the log, one line per interval. Quiet by default.

	STAT FPS draws the frame rate on the screen only; a benchmark run by a tool, a headless run and a browser run
	need it in the log, and a mean alone hides the slow frames players notice. The same setting, command and line
	as engine-uc2 and engine-ut2004 have.

	Setting:
	  [Engine.GameEngine] FpsLogSeconds=<seconds>   0 (default) = off; at least 1 s otherwise
	Console command (also the web's ue_exec_command):
	  FPSLOG <seconds>   start a new interval now and log every <seconds> (0 stops it; at least 1 s)
	  FPSLOG             say what it is set to

	A line, logged under the name FPS at the end of each interval:
	  FPS: <secs> s <frames> frames <fps> fps; frame ms avg <a> min <b> max <c> p99 <d>; 1% low <e> fps; <W>x<H>; 0.1% low <f> fps
	A frame is the wall time between two calls of UGameEngine::Tick: the whole main-loop iteration. 1% low and
	0.1% low are the frame rate of the average of the slowest 1%, 0.1% of the frames (at least one).
=============================================================================*/

#include "EnginePrivate.h"

static FLOAT			GFpsLogSeconds = -1.f;	// -1: the ini not read yet
static DOUBLE			GFpsLogStart   = 0.0;	// start of the interval (0: the next frame starts one)
static DOUBLE			GFpsLogLast    = 0.0;	// the previous Tick
static TArray<FLOAT>	GFpsLogFrames;			// frame lengths of this interval, seconds

static QSORT_RETURN CDECL CompareFrameDesc( const void* A, const void* B )
{
	const FLOAT X = *(const FLOAT*)A, Y = *(const FLOAT*)B;
	return X > Y ? -1 : X < Y ? 1 : 0;
}

static void FpsLogReport( DOUBLE Seconds )
{
	const INT N = GFpsLogFrames.Num();
	if( N <= 0 || Seconds <= 0.0 )
	{
		return;
	}
	TArray<FLOAT> Sorted = GFpsLogFrames;
	DOUBLE Sum = 0.0;
	for( INT i=0; i<N; i++ )
	{
		Sum += Sorted(i);
	}
	appQsort( &Sorted(0), N, sizeof(FLOAT), CompareFrameDesc );
	const INT Slow = Max( 1, N / 100 ), Slowest = Max( 1, N / 1000 );
	DOUBLE SlowSum = 0.0, SlowestSum = 0.0;
	for( INT i=0; i<Slow; i++ )
	{
		SlowSum += Sorted(i);
		if( i < Slowest )
		{
			SlowestSum += Sorted(i);
		}
	}
	const INT P99 = Min( N-1, (INT)(N * 0.01f) );	// descending: index 1% from the slow end
	INT SizeX = 0, SizeY = 0;
	if( GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport )
	{
		SizeX = GEngine->GameViewport->Viewport->GetSizeX();
		SizeY = GEngine->GameViewport->Viewport->GetSizeY();
	}
	static const FName NAME_FPS( TEXT("FPS") );
	debugf( (EName)NAME_FPS.GetIndex(),
		TEXT("%.2f s %i frames %.1f fps; frame ms avg %.2f min %.2f max %.2f p99 %.2f; 1%% low %.1f fps; %ix%i; 0.1%% low %.1f fps"),
		Seconds, N, N / Seconds,
		1000.0 * Sum / N, 1000.f * Sorted(N-1), 1000.f * Sorted(0), 1000.f * Sorted(P99),
		SlowSum > 0.0 ? Slow / SlowSum : 0.0,
		SizeX, SizeY,
		SlowestSum > 0.0 ? Slowest / SlowestSum : 0.0 );
}

/** Called once per UGameEngine::Tick. */
void FpsLogTick()
{
	if( GFpsLogSeconds < 0.f )
	{
		GFpsLogSeconds = 0.f;
		GConfig->GetFloat( TEXT("Engine.GameEngine"), TEXT("FpsLogSeconds"), GFpsLogSeconds, GEngineIni );
		GFpsLogSeconds = GFpsLogSeconds > 0.f ? Max( 1.f, GFpsLogSeconds ) : 0.f;
		if( GFpsLogSeconds > 0.f )
		{
			debugf( NAME_Init, TEXT("FpsLogSeconds=%g: the frame rate is logged every %g s"), GFpsLogSeconds, GFpsLogSeconds );
		}
	}
	if( GFpsLogSeconds <= 0.f )
	{
		return;
	}
	const DOUBLE Now = appSeconds();
	if( GFpsLogStart == 0.0 )
	{
		GFpsLogStart = GFpsLogLast = Now;
		return;
	}
	GFpsLogFrames.AddItem( (FLOAT)(Now - GFpsLogLast) );
	GFpsLogLast = Now;
	if( Now - GFpsLogStart >= GFpsLogSeconds )
	{
		FpsLogReport( Now - GFpsLogStart );
		GFpsLogStart = Now;
		GFpsLogFrames.Empty( GFpsLogFrames.Num() );
	}
}

/** FPSLOG [seconds] */
UBOOL FpsLogExec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	if( !ParseCommand( &Cmd, TEXT("FPSLOG") ) )
	{
		return FALSE;
	}
	if( *Cmd )
	{
		const FLOAT Seconds = appAtof( Cmd );
		GFpsLogSeconds = Seconds > 0.f ? Max( 1.f, Seconds ) : 0.f;
		GFpsLogStart = GFpsLogLast = 0.0;
		GFpsLogFrames.Empty( GFpsLogFrames.Num() );
	}
	Ar.Logf( TEXT("FPSLOG: %g s (0 = off)"), Max( 0.f, GFpsLogSeconds ) );
	return TRUE;
}
