/*=============================================================================
	UT3PhysTest.cpp: a scripted physics test and a record of what the physics library gives back, for comparing
	two builds (PhysX 2.7 on Windows, the layer over PhysX 3.4 elsewhere) on the same inputs.

	-phystest=<script> runs the script; -physlog=<file> writes the record (default <script>.log). Run both
	sides with -benchmark, which gives every frame the same length, on a dedicated server or with a display.

	A script line is "<seconds> <command>", the time counted from the start of play of the map:
	  spawn <class> <tag> <dx> <dy> <dz> [<yaw>]   an actor at the first PlayerStart plus the offset
	  spawnat <class> <tag> <name> <n> <dz>        an actor <dz> above the n-th actor (from 0) whose class name
	                                               contains <name>, turned as that actor is: a vehicle factory's
	                                               pad is flat, open ground
	  drive <tag> <throttle> <steering> [<rise>]   a vehicle's inputs from then on (it drives without a driver,
	                                               and is kept awake while an input is not zero)
	  impulse <tag> <x> <y> <z>                    an impulse on the actor's body
	  quit                                         end the run
	'#' starts a comment.

	The record, one line per frame and recorded actor, in Unreal units:
	  B <frame> <time> <tag> <x> <y> <z> <pitch> <yaw> <roll> <vx> <vy> <vz> <wx> <wy> <wz>
	and per wheel of a vehicle:
	  W <frame> <time> <tag> <wheel> <on ground> <suspension position> <spin> <long slip> <lat slip>
	    <contact force> <long impulse> <lat impulse> <suspension position asked for>
	and once per actor, in the physics library's units, what the library was given and made of it:
	  M <tag> <mass> <inertia x y z> <centre of mass x y z> <gravity z> <linear damping> <angular damping>
	    <max angular velocity> <shapes>
=============================================================================*/

#include "EnginePrivate.h"
#include "EnginePhysicsClasses.h"
#if WITH_NOVODEX
#include "UnNovodexSupport.h"
#endif

struct FPhysTestCommand
{
	FLOAT			Time;
	TArray<FString>	Tokens;
	UBOOL			bDone;
};

struct FPhysTestActor
{
	FString	Tag;
	AActor*	Actor;
	UBOOL	bDrive;
	UBOOL	bMassLogged;
	FLOAT	Throttle, Steering, Rise;
};

static UBOOL					GPhysTestRead = FALSE;
static TArray<FPhysTestCommand>	GPhysTestCommands;
static TArray<FPhysTestActor>	GPhysTestActors;
static FArchive*				GPhysTestLog = NULL;
static INT						GPhysTestFrame = 0;

static void PhysTestWrite( const FString& Line )
{
	if( GPhysTestLog )
	{
		const FTCHARToUTF8 Utf8( *Line );
		GPhysTestLog->Serialize( (void*)(const ANSICHAR*)Utf8, strlen( (const ANSICHAR*)Utf8 ) );
		GPhysTestLog->Serialize( (void*)"\n", 1 );
	}
}

static FPhysTestActor* PhysTestFind( const FString& Tag )
{
	for( INT i=0; i<GPhysTestActors.Num(); i++ )
	{
		if( GPhysTestActors(i).Tag == Tag )
		{
			return &GPhysTestActors(i);
		}
	}
	return NULL;
}

static void PhysTestRun( FPhysTestCommand& Command )
{
	const TArray<FString>& T = Command.Tokens;
	if( T(0) == TEXT("spawn") && T.Num() >= 6 )
	{
		UClass* Class = UObject::StaticLoadClass( AActor::StaticClass(), NULL, *T(1), NULL, LOAD_None, NULL );
		AActor* Start = NULL;
		for( FActorIterator It; It && !Start; ++It )
		{
			if( It->IsA( APlayerStart::StaticClass() ) )
			{
				Start = *It;
			}
		}
		if( !Class || !Start )
		{
			debugf( TEXT("PhysTest: spawn %s failed: %s"), *T(1), Class ? TEXT("the map has no PlayerStart") : TEXT("no such class") );
			return;
		}
		const FVector Location = Start->Location + FVector( appAtof(*T(3)), appAtof(*T(4)), appAtof(*T(5)) );
		const FRotator Rotation( 0, T.Num() > 6 ? appAtoi(*T(6)) : 0, 0 );
		AActor* Actor = GWorld->SpawnActor( Class, NAME_None, Location, Rotation, NULL, TRUE );
		debugf( TEXT("PhysTest: spawn %s as %s at %.1f %.1f %.1f: %s"), *T(1), *T(2), Location.X, Location.Y, Location.Z, Actor ? *Actor->GetName() : TEXT("FAILED") );
		if( Actor )
		{
			FPhysTestActor Entry;
			Entry.Tag = T(2);
			Entry.Actor = Actor;
			Entry.bDrive = FALSE;
			Entry.bMassLogged = FALSE;
			Entry.Throttle = Entry.Steering = Entry.Rise = 0.f;
			GPhysTestActors.AddItem( Entry );
		}
	}
	else if( T(0) == TEXT("spawnat") && T.Num() >= 6 )
	{
		UClass* Class = UObject::StaticLoadClass( AActor::StaticClass(), NULL, *T(1), NULL, LOAD_None, NULL );
		AActor* Where = NULL;
		INT Skip = appAtoi(*T(4));
		for( FActorIterator It; It && !Where; ++It )
		{
			if( It->GetClass()->GetName().InStr( *T(3), FALSE, TRUE ) != INDEX_NONE && Skip-- == 0 )
			{
				Where = *It;
			}
		}
		if( !Class || !Where )
		{
			debugf( TEXT("PhysTest: spawnat %s failed: %s"), *T(1), Class ? TEXT("no such actor in the map") : TEXT("no such class") );
			return;
		}
		const FVector Location = Where->Location + FVector( 0.f, 0.f, appAtof(*T(5)) );
		AActor* Actor = GWorld->SpawnActor( Class, NAME_None, Location, FRotator( 0, Where->Rotation.Yaw, 0 ), NULL, TRUE );
		debugf( TEXT("PhysTest: spawn %s as %s above %s at %.1f %.1f %.1f: %s"), *T(1), *T(2), *Where->GetName(), Location.X, Location.Y, Location.Z, Actor ? *Actor->GetName() : TEXT("FAILED") );
		if( Actor )
		{
			FPhysTestActor Entry;
			Entry.Tag = T(2);
			Entry.Actor = Actor;
			Entry.bDrive = FALSE;
			Entry.bMassLogged = FALSE;
			Entry.Throttle = Entry.Steering = Entry.Rise = 0.f;
			GPhysTestActors.AddItem( Entry );
		}
	}
	else if( T(0) == TEXT("drive") && T.Num() >= 4 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		if( Entry )
		{
			Entry->bDrive = TRUE;
			Entry->Throttle = appAtof(*T(2));
			Entry->Steering = appAtof(*T(3));
			Entry->Rise = T.Num() > 4 ? appAtof(*T(4)) : 0.f;
			debugf( TEXT("PhysTest: drive %s throttle %.2f steering %.2f rise %.2f"), *T(1), Entry->Throttle, Entry->Steering, Entry->Rise );
		}
	}
	else if( T(0) == TEXT("impulse") && T.Num() >= 5 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		if( Entry && Entry->Actor && Entry->Actor->CollisionComponent )
		{
			Entry->Actor->CollisionComponent->AddImpulse( FVector( appAtof(*T(2)), appAtof(*T(3)), appAtof(*T(4)) ) );
			debugf( TEXT("PhysTest: impulse on %s"), *T(1) );
		}
	}
	else if( T(0) == TEXT("quit") )
	{
		debugf( TEXT("PhysTest: quit") );
		if( GPhysTestLog )
		{
			delete GPhysTestLog;
			GPhysTestLog = NULL;
		}
		appRequestExit( FALSE );
	}
	else
	{
		debugf( TEXT("PhysTest: line not understood: %s"), *T(0) );
	}
}

/** Called once per frame before the world ticks: records the state the last tick left, then gives the inputs. */
void UT3PhysTestTick()
{
	if( !GPhysTestRead )
	{
		GPhysTestRead = TRUE;
		FString ScriptName;
		if( !Parse( appCmdLine(), TEXT("phystest="), ScriptName ) )
		{
			return;
		}
		FString Text;
		if( !appLoadFileToString( Text, *ScriptName ) )
		{
			debugf( TEXT("PhysTest: cannot read %s"), *ScriptName );
			return;
		}
		TArray<FString> Lines;
		Text.Replace( TEXT("\r"), TEXT("") ).ParseIntoArray( &Lines, TEXT("\n"), TRUE );
		for( INT i=0; i<Lines.Num(); i++ )
		{
			FString Line = Lines(i);
			const INT Comment = Line.InStr( TEXT("#") );
			if( Comment != INDEX_NONE )
			{
				Line = Line.Left( Comment );
			}
			FPhysTestCommand Command;
			Command.bDone = FALSE;
			Line.ParseIntoArray( &Command.Tokens, TEXT(" "), TRUE );
			if( Command.Tokens.Num() >= 2 )
			{
				Command.Time = appAtof( *Command.Tokens(0) );
				Command.Tokens.Remove( 0 );
				GPhysTestCommands.AddItem( Command );
			}
		}
		FString LogName = ScriptName + TEXT(".log");
		Parse( appCmdLine(), TEXT("physlog="), LogName );
		GPhysTestLog = GFileManager->CreateFileWriter( *LogName );
		debugf( TEXT("PhysTest: %i commands from %s, the record goes to %s"), GPhysTestCommands.Num(), *ScriptName, *LogName );
	}
	if( !GPhysTestCommands.Num() || !GWorld || !GWorld->HasBegunPlay() )
	{
		return;
	}
	const FLOAT Time = GWorld->GetTimeSeconds();

	for( INT i=0; i<GPhysTestActors.Num(); i++ )
	{
		FPhysTestActor& Entry = GPhysTestActors(i);
		AActor* Actor = Entry.Actor;
		if( !Actor || Actor->bDeleteMe )
		{
			continue;
		}
		FVector AngVel( 0.f, 0.f, 0.f );
		if( Actor->CollisionComponent && Actor->CollisionComponent->GetRootBodyInstance() )
		{
			AngVel = Actor->CollisionComponent->GetRootBodyInstance()->GetUnrealWorldAngularVelocity();
		}
#if WITH_NOVODEX
		if( !Entry.bMassLogged && Actor->CollisionComponent && Actor->CollisionComponent->GetNxActor() )
		{
			Entry.bMassLogged = TRUE;
			NxActor* nActor = Actor->CollisionComponent->GetNxActor();
			const NxVec3 I = nActor->getMassSpaceInertiaTensor();
			const NxVec3 C = nActor->getCMassLocalPosition();
			NxVec3 G;
			nActor->getScene().getGravity( G );
			PhysTestWrite( FString::Printf( TEXT("M %s %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %i"), *Entry.Tag, nActor->getMass(), I.x, I.y, I.z, C.x, C.y, C.z, G.z,
				nActor->getLinearDamping(), nActor->getAngularDamping(), nActor->getMaxAngularVelocity(), (INT)nActor->getNbShapes() ) );
		}
#endif
		PhysTestWrite( FString::Printf( TEXT("B %i %.4f %s %.3f %.3f %.3f %i %i %i %.3f %.3f %.3f %.4f %.4f %.4f"), GPhysTestFrame, Time, *Entry.Tag,
			Actor->Location.X, Actor->Location.Y, Actor->Location.Z, Actor->Rotation.Pitch, Actor->Rotation.Yaw, Actor->Rotation.Roll,
			Actor->Velocity.X, Actor->Velocity.Y, Actor->Velocity.Z, AngVel.X, AngVel.Y, AngVel.Z ) );
		ASVehicle* Vehicle = Cast<ASVehicle>( Actor );
		if( Vehicle )
		{
			for( INT w=0; w<Vehicle->Wheels.Num(); w++ )
			{
				USVehicleWheel* Wheel = Vehicle->Wheels(w);
				if( Wheel )
				{
					PhysTestWrite( FString::Printf( TEXT("W %i %.4f %s %i %i %.3f %.3f %.4f %.4f %.3f %.4f %.4f %.3f"), GPhysTestFrame, Time, *Entry.Tag, w,
						Wheel->bWheelOnGround ? 1 : 0, Wheel->SuspensionPosition, Wheel->SpinVel, Wheel->LongSlipRatio, Wheel->LatSlipAngle,
						Wheel->ContactForce, Wheel->LongImpulse, Wheel->LatImpulse, Wheel->DesiredSuspensionPosition ) );
				}
			}
			if( Entry.bDrive )
			{
				Vehicle->bDriving = TRUE;
				Vehicle->Throttle = Entry.Throttle;
				Vehicle->Steering = Entry.Steering;
				Vehicle->Rise = Entry.Rise;
				// (a vehicle at rest sleeps and takes no input; a driver who gets in wakes it)
				if( (Entry.Throttle != 0.f || Entry.Steering != 0.f || Entry.Rise != 0.f) && Vehicle->CollisionComponent )
				{
					Vehicle->CollisionComponent->WakeRigidBody();
				}
			}
		}
	}
	GPhysTestFrame++;

	for( INT i=0; i<GPhysTestCommands.Num(); i++ )
	{
		FPhysTestCommand& Command = GPhysTestCommands(i);
		if( !Command.bDone && Time >= Command.Time )
		{
			Command.bDone = TRUE;
			PhysTestRun( Command );
		}
	}
}
