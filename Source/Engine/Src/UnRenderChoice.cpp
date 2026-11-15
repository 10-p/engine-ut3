/*=============================================================================
	UnRenderChoice.cpp: which renderer a run starts with, and a chosen one kept for the next run,
	as the sibling engines' launchers do it (same log lines, same ini key).
=============================================================================*/

#include "EnginePrivate.h"
#include "RenderChoice.h"

/** A renderer a switch selects: the switch, the renderer's name, and the engine switch that starts it. */
struct FRenderSwitch
{
	const TCHAR* Param;
	const TCHAR* Device;
	const TCHAR* EngineSwitch;
};

static const FRenderSwitch GRenderSwitches[] =
{
	// (named as the sibling engines name theirs: -XOPENGLRENDERER, -NULLRENDERER; -nullrhi is Epic's own switch)
	{ TEXT("UT3GLRENDERER"),	TEXT("UT3GL"),		NULL },
	{ TEXT("SIMPLEGLRENDERER"),	TEXT("SimpleGL"),	TEXT("SIMPLEGLRENDERER") },
	{ TEXT("NULLRENDERER"),		TEXT("Null"),		TEXT("nullrhi") },
	{ TEXT("nullrhi"),			TEXT("Null"),		TEXT("nullrhi") },
};

/** The renderer a switch of this run asked for; empty when none did. */
static FString GRequestedRenderDevice;

/** Adds a switch to the command line unless it is there. */
static void AddEngineSwitch( const TCHAR* Switch )
{
	if( Switch && !ParseParam(appCmdLine(),Switch) )
	{
		TCHAR* CmdLine = const_cast<TCHAR*>(appCmdLine());
		appStrcat( CmdLine, 16384, TEXT(" -") );
		appStrcat( CmdLine, 16384, Switch );
	}
}

void ufrontSelectRenderDevice( const TCHAR* DefaultDevice )
{
	// 1) A switch on the command line: the first one found wins.
	for( INT SwitchIndex=0; SwitchIndex<ARRAY_COUNT(GRenderSwitches); SwitchIndex++ )
	{
		const FRenderSwitch& Switch = GRenderSwitches[SwitchIndex];
		if( ParseParam(appCmdLine(),Switch.Param) )
		{
			debugf( TEXT("ufront: -%s selects render device %s"), Switch.Param, Switch.Device );
			AddEngineSwitch( Switch.EngineSwitch );
			GRequestedRenderDevice = Switch.Device;
			return;
		}
	}

	// 2) The choice an earlier run kept.
	FString Persisted;
	if( GConfig->GetString( TEXT("Engine.Engine"), TEXT("ufrontUserRenderDevice"), Persisted, GEngineIni ) && Persisted.Len() > 0 )
	{
		for( INT SwitchIndex=0; SwitchIndex<ARRAY_COUNT(GRenderSwitches); SwitchIndex++ )
		{
			const FRenderSwitch& Switch = GRenderSwitches[SwitchIndex];
			if( appStricmp( *Persisted, Switch.Device ) == 0 )
			{
				debugf( TEXT("ufront: using the persisted user-selected render device %s"), Switch.Device );
				AddEngineSwitch( Switch.EngineSwitch );
				return;
			}
		}
		debugf( NAME_Warning, TEXT("ufront: persisted render device %s is not in this build -> the default"), *Persisted );
	}

	// 3) The build's default.
	debugf( TEXT("ufront: default render device %s (preference order)"), DefaultDevice );
}

void ufrontPersistRenderChoice()
{
	// A run nobody attends (tests, servers started by scripts) leaves no choice behind.
	if( GRequestedRenderDevice.Len() == 0 || GIsUnattended )
	{
		return;
	}
	GConfig->SetString( TEXT("Engine.Engine"), TEXT("ufrontUserRenderDevice"), *GRequestedRenderDevice, GEngineIni );
	GConfig->Flush( FALSE, GEngineIni );
	debugf( TEXT("ufront: persisted render device %s as a user selection (sticks next boot)"), *GRequestedRenderDevice );
}
