/*=============================================================================
	UT3Cheats.cpp: the position commands TELEPORT and WHEREAMI, and AFTER.
	docs/CHEAT-COMMANDS.md is the reference; names and format of the position
	commands are those of the other engines of the frontend.

	  WHEREAMI                         the local player's position and view:
	                                   "<x> <y> <z> <yaw> <pitch>" (x y z: world units, one
	                                   decimal; yaw 0..65535, pitch -32768..32767: Unreal
	                                   rotation units), on the console, on the screen and in
	                                   the log as "Cheat: WHEREAMI <x> <y> <z> <yaw> <pitch>"
	  TELEPORT <x> <y> <z> [<yaw> [<pitch>]]
	                                   puts the local player there: the pawn, or the
	                                   spectator's camera when there is none. WHEREAMI's output
	                                   pasted back gives the same place and view; without yaw
	                                   and pitch the view is kept. TELEPORT with no arguments is
	                                   CheatManager.Teleport (to the surface looked at).

	Allowed for the local player of a standalone game and of a listen server. A network
	client and a dedicated server refuse, unless [Engine.GameEngine] AllowNetCheats=True
	(test harnesses set it with -ini:; it is never in a shipped ini).

	  AFTER <seconds> <command>        runs the command as the first local player once the
	                                   world's game time has gone on that many seconds: an
	                                   exec file's commands that need the player's pawn, which
	                                   spawns after the file has run. Each command is checked
	                                   as if typed then.
=============================================================================*/

#include "EnginePrivate.h"

/** The log line of a command, and the short form for the console when that is not the log itself. */
static void CheatLog( FOutputDevice& Ar, const TCHAR* Text )
{
	debugf( NAME_Log, TEXT("Cheat: %s"), Text );
	if( &Ar != GLog )
	{
		Ar.Log( Text );
	}
}

/** May position commands run in this process now? Logs the refusal. */
static UBOOL CheatsAllowed( const TCHAR* Command, FOutputDevice& Ar )
{
	const INT NetMode = GWorld ? GWorld->GetNetMode() : NM_Standalone;
	if( NetMode == NM_Standalone || NetMode == NM_ListenServer )
	{
		return TRUE;
	}
	UBOOL bAllowNetCheats = FALSE;
	GConfig->GetBool( TEXT("Engine.GameEngine"), TEXT("AllowNetCheats"), bAllowNetCheats, GEngineIni );
	if( bAllowNetCheats )
	{
		return TRUE;
	}
	CheatLog( Ar, *FString::Printf( TEXT("%s refused: not a standalone game or a listen server"), Command ) );
	return FALSE;
}

/** A command given with AFTER and the world time it runs at, in the order given. */
struct FAfterCommand
{
	FLOAT	Time;
	FString	Command;
};
static TArray<FAfterCommand> GAfterCommands;

/** Runs the AFTER commands whose time has come; called once a frame, after the world's tick. */
void UT3CheatTick()
{
	if( GAfterCommands.Num() == 0 || !GWorld )
	{
		return;
	}
	const FLOAT Now = GWorld->GetTimeSeconds();
	UGameEngine* Engine = Cast<UGameEngine>(GEngine);
	for( INT Index = 0; Index < GAfterCommands.Num(); )
	{
		if( GAfterCommands(Index).Time > Now )
		{
			Index++;
			continue;
		}
		const FString Command = GAfterCommands(Index).Command;
		GAfterCommands.Remove( Index );
		if( Engine && Engine->GamePlayers.Num() && Engine->GamePlayers(0) )
		{
			debugf( NAME_Log, TEXT("Cheat: AFTER runs %s"), *Command );
			Engine->GamePlayers(0)->Exec( *Command, *GLog );
		}
	}
}

static FString DescribePosition( APlayerController* PC )
{
	const AActor* Body = PC->Pawn ? (AActor*)PC->Pawn : (AActor*)PC;
	INT Pitch = PC->Rotation.Pitch & 65535;
	if( Pitch >= 32768 )
	{
		Pitch -= 65536;
	}
	return FString::Printf( TEXT("%.1f %.1f %.1f %i %i"), Body->Location.X, Body->Location.Y, Body->Location.Z, PC->Rotation.Yaw & 65535, Pitch );
}

/**
 * WHEREAMI and TELEPORT <x> <y> <z> [<yaw> [<pitch>]] for a local player. Called first by ULocalPlayer::Exec,
 * so that TELEPORT with coordinates is not taken by CheatManager.Teleport, which has no parameters.
 *
 * @return TRUE when the command was one of the two and has been handled
 */
UBOOL UT3CheatExec( APlayerController* PC, const TCHAR* Cmd, FOutputDevice& Ar )
{
	const TCHAR* Str = Cmd;
	if( ParseCommand( &Str, TEXT("AFTER") ) )
	{
		FString Seconds;
		if( !ParseToken( Str, Seconds, FALSE ) )
		{
			Seconds = TEXT("");
		}
		while( *Str == ' ' || *Str == '\t' )
		{
			Str++;
		}
		if( Seconds.Len() == 0 || *Str == 0 || !GWorld )
		{
			CheatLog( Ar, TEXT("AFTER failed: usage AFTER <seconds> <command>, in a game") );
			return TRUE;
		}
		FAfterCommand* Entry = new(GAfterCommands) FAfterCommand;
		Entry->Time = GWorld->GetTimeSeconds() + appAtof( *Seconds );
		Entry->Command = Str;
		CheatLog( Ar, *FString::Printf( TEXT("AFTER %.2f: %s"), Entry->Time, Str ) );
		return TRUE;
	}
	if( ParseCommand( &Str, TEXT("WHEREAMI") ) )
	{
		if( !CheatsAllowed( TEXT("WHEREAMI"), Ar ) )
		{
			return TRUE;
		}
		if( !PC )
		{
			CheatLog( Ar, TEXT("WHEREAMI failed: no local player") );
			return TRUE;
		}
		const FString Position = DescribePosition( PC );
		CheatLog( Ar, *FString::Printf( TEXT("WHEREAMI %s"), *Position ) );
		PC->eventClientMessage( Position );
		return TRUE;
	}
	if( ParseCommand( &Str, TEXT("TELEPORT") ) )
	{
		FString Tokens[5];
		INT NumTokens = 0;
		while( NumTokens < 5 && ParseToken( Str, Tokens[NumTokens], FALSE ) )
		{
			NumTokens++;
		}
		// TELEPORT alone is the script's
		if( NumTokens == 0 )
		{
			return FALSE;
		}
		if( !CheatsAllowed( TEXT("TELEPORT"), Ar ) )
		{
			return TRUE;
		}
		if( NumTokens < 3 )
		{
			CheatLog( Ar, TEXT("TELEPORT failed: usage TELEPORT <x> <y> <z> [<yaw> [<pitch>]]") );
			return TRUE;
		}
		if( !PC || !GWorld || GWorld->GetNetMode() == NM_Client )
		{
			CheatLog( Ar, TEXT("TELEPORT failed: no local player this process moves (a network client cannot)") );
			return TRUE;
		}
		const FVector Destination( appAtof(*Tokens[0]), appAtof(*Tokens[1]), appAtof(*Tokens[2]) );
		UBOOL bMoved;
		if( PC->Pawn )
		{
			bMoved = GWorld->FarMoveActor( PC->Pawn, Destination, FALSE, FALSE );
			PC->Pawn->Velocity = FVector(0,0,0);
			PC->Pawn->Acceleration = FVector(0,0,0);
		}
		else
		{
			// a spectator's camera goes anywhere
			bMoved = GWorld->FarMoveActor( PC, Destination, FALSE, TRUE );
			PC->Velocity = FVector(0,0,0);
		}
		if( NumTokens >= 4 )
		{
			const INT Yaw = appAtoi( *Tokens[3] );
			const INT Pitch = NumTokens >= 5 ? appAtoi( *Tokens[4] ) : 0;
			if( PC->Pawn )
			{
				PC->Pawn->Rotation = FRotator( 0, Yaw, 0 );
			}
			PC->Rotation = FRotator( Pitch, Yaw, 0 );
		}
		CheatLog( Ar, *FString::Printf( TEXT("TELEPORT %s: %s"), bMoved ? TEXT("ok") : TEXT("failed (no room there)"), *DescribePosition( PC ) ) );
		return TRUE;
	}
	return FALSE;
}
