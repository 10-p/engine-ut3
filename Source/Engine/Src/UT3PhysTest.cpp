/*=============================================================================
	UT3PhysTest.cpp: a scripted physics test and a record of what the physics library gives back, for comparing
	two builds (PhysX 2.7 on Windows, the layer over PhysX 3.4 elsewhere) on the same inputs.

	-phystest=<script> runs the script; -physlog=<file> writes the record (default <script>.log). Run both
	sides with -benchmark, which gives every frame the same length, on a dedicated server or with a display.

	A script line is "<seconds> <command>", the time counted from the start of play of the map:
	  spawn <class> <tag> <dx> <dy> <dz> [<yaw>]   an actor at the first PlayerStart plus the offset
	  spawnat <class> <tag> <name> <n> <dz> [<dx> <dy>]
	                                               an actor <dz> above (and <dx>, <dy> beside) the n-th actor
	                                               (from 0) whose class name contains <name>, turned as that
	                                               actor is. Beside a vehicle factory there is open ground; on
	                                               it the factory's own vehicle stands
	  tag <tag> <name> <n>                         records the n-th actor (from 0, or from the end below 0) of the map
	                                               whose class name contains <name>: one the test did not make (a
	                                               factory's own vehicle, a gib, a ride's vehicle: -1)
	  drive <tag> <throttle> <steering> [<rise>]   a vehicle's inputs from then on; the vehicle is its own driver
	  leave <tag>                                  the vehicle has no driver any more
	  probe <tag> <half> <step> [above]            the static world under the actor, asked of the physics library:
	                                               rays straight down on a grid of <step> units out to <half>
	                                               around where the actor was made, one record line each:
	                                               G <tag> <dx> <dy> <z of the hit, or "none"> <shape type>
	                                               <z of the engine's own trace of the world there>
	  ride <class> [<ahead> [<up>]]                a vehicle made <ahead> (400) in front of and <up> (150) above the
	                                               first local player's pawn, with the pawn in its driver's seat
	                                               (out of the vehicle it sat in, if any): for a player who drives
	                                               one vehicle after the other wherever the match has put it
	  near <tag> <radius>                          the actors that collide within <radius> of the actor, one record line each:
	                                               N <tag> <name> <x> <y> <z> <distance> <collides with actors> <physics>
	  impulse <tag> <x> <y> <z>                    an impulse on the actor's body
	  player <tag>                                 records what the first local player controls from then on: the
	                                               pawn, or the vehicle it sits in or rides (needs a client run);
	                                               a pawn that dies is followed until the player has another.
	                                               The script waits here until the player has a pawn, and the
	                                               later lines' times count as if it had one at this line's time
	  console <command...>                         a console command through the first local player, once
	  hold <key>                                   the first local player presses a key (W, A, SpaceBar ...) and
	  release <key>                                lets it go: through the player's input, as a keyboard's keys go
	  kill <name>                                  every pawn whose class name contains <name>, but the local player's,
	                                               killed (damage enough to die of, of the plain damage type)
	  hit <tag> <damage class> <damage>            that damage of that type (package.class) to a recorded actor, dead or alive
	  rand                                         one number of the engine's random stream (appRand), as a record
	                                               line X <frame> rand <n>: whether two builds draw the same numbers
	  census                                       what the scene holds, two record lines:
	                                               C <frame> actors <n> moving <n> kinematic <n> awake <n> out <n>
	                                                 joints <n> cloths <n> reports <n> force <sum>   (out: moving
	                                                 bodies under KillZ; reports: contact reports the game was given
	                                                 since the start, and the sum of their normal forces)
	                                               K <frame> static|kinematic|moving <shapes by NxShapeType 0-7>
	                                               H <frame> cached <n> recooked <n> cooked <n>   (sets of hulls
	                                                 made from cached data as it is, cooked again because it
	                                                 could not be read, cooked without any)
	                                               and, once "census pairs" ran, R <frame> <class> <class> <n>:
	                                                 the reports by the classes of the pair's two actors
	  census pairs                                 from here on, count the contact reports by the pair's classes
	  census shapes                                every body that does not move: S <frame> static|kinematic
	                                                 <actor> <component> <shapes by NxShapeType 0-7> <x> <y> <z>
	  cloth <every>                                every cloth in the world kept awake (not frozen when out of view)
	                                               and its particles recorded every <every> frames, once with
	                                               what it was made of:
	                                               Q <owner> <particles> <triangles> <flags> <thickness> <stretching>
	                                                 <bending> <damping> <iterations> <friction> <density>
	                                               QV <owner> <i> <x> <y> <z>   (its mesh as the library keeps it)
	                                               QT <owner> <t> <a> <b> <c>
	                                               L <frame> <time> <owner> <particles> <x> <y> <z> ...   (the
	                                                 application's mesh data, in the library's units)
	  quit                                         end the run
	'#' starts a comment.

	An impulse the engine gives a recorded actor's body, as it is given:
	  I <frame> <tag> impulse|velchange <x> <y> <z> at <x> <y> <z> then <vx> <vy> <vz> <wx> <wy> <wz>
	  I <frame> <tag> radial|radialvel <radius> <strength> <falloff> at <origin x> <y> <z> then ...
	A pawn that is a ragdoll, every body each frame, and with a body a bone spring pulls to its animated bone (a
	death animation's hips) how far off the body is and where the bone is:
	  R <frame> <time> <tag> <bone> <x> <y> <z> <vx> <vy> <vz>
	  A <frame> <time> <tag> <bone> <units off> <degrees off> <x> <y> <z>
	The record, one line per frame and recorded actor, in Unreal units:
	  B <frame> <time> <tag> <x> <y> <z> <pitch> <yaw> <roll> <vx> <vy> <vz> <wx> <wy> <wz> <awake>
	and per wheel of a vehicle:
	  W <frame> <time> <tag> <wheel> <on ground> <suspension position> <spin> <long slip> <lat slip>
	    <contact force> <long impulse> <lat impulse> <suspension position asked for>
	    <motor torque> <brake torque> <steer>   (these three are what the engine gives the wheel)
	and once per actor, in the physics library's units, what the library was given and made of it:
	  M <tag> <mass> <inertia x y z> <centre of mass x y z> <gravity z> <linear damping> <angular damping>
	    <max angular velocity> <shapes>
=============================================================================*/

#include "EnginePrivate.h"
#include "EnginePhysicsClasses.h"
#include "EngineUserInterfaceClasses.h"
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
	/** the entry follows the first local player's pawn, whatever that is in each frame */
	UBOOL	bPlayer;
	UBOOL	bDrive;
	UBOOL	bMassLogged;
	FLOAT	Throttle, Steering, Rise;
	/** where the actor was made: the same place in every build, whatever became of the actor since */
	FVector	SpawnLocation;
};

/** Waiting for the local player's pawn (the "player" line), the time of that line, and what the wait added to the script's times. */
static UBOOL					GPhysTestWaitPlayer = FALSE;
static FLOAT					GPhysTestWaitTime = 0.f;
static FLOAT					GPhysTestTimeOffset = 0.f;

static UBOOL					GPhysTestRead = FALSE;
static TArray<FPhysTestCommand>	GPhysTestCommands;
static TArray<FPhysTestActor>	GPhysTestActors;
static FArchive*				GPhysTestLog = NULL;
static INT						GPhysTestFrame = 0;
/** "cloth <every>": every so many frames the cloths' particles (0: none) */
static INT						GPhysTestClothEvery = 0;

static void PhysTestWrite( const FString& Line )
{
	if( GPhysTestLog )
	{
		const FTCHARToUTF8 Utf8( *Line );
		GPhysTestLog->Serialize( (void*)(const ANSICHAR*)Utf8, strlen( (const ANSICHAR*)Utf8 ) );
		GPhysTestLog->Serialize( (void*)"\n", 1 );
	}
}

/** Whether a bone spring pulls a body of the pawn to its animated bone. */
static UBOOL PhysTestIsHeld( APawn* Pawn )
{
	UPhysicsAssetInstance* Instance = Pawn->Mesh ? Pawn->Mesh->PhysicsAssetInstance : NULL;
	for( INT b=0; Instance && b<Instance->Bodies.Num(); b++ )
	{
		if( Instance->Bodies(b) && Instance->Bodies(b)->BoneSpring )
		{
			return TRUE;
		}
	}
	return FALSE;
}

#if WITH_NOVODEX
/** An impulse the engine gave a recorded actor's body (UPrimitiveComponent::AddImpulse, AddRadialImpulse): the
	record's I line, with the body's speed and spin right after it. */
void UT3PhysTestImpulse( AActor* Owner, const TCHAR* Kind, const FVector& Impulse, const FVector& Position, NxActor* nActor )
{
	for( INT i=0; GPhysTestLog && Owner && i<GPhysTestActors.Num(); i++ )
	{
		if( GPhysTestActors(i).Actor == Owner )
		{
			const NxVec3 V = nActor->getLinearVelocity() * P2UScale, W = nActor->getAngularVelocity();
			PhysTestWrite( FString::Printf( TEXT("I %i %s %s %.3f %.3f %.3f at %.3f %.3f %.3f then %.3f %.3f %.3f %.4f %.4f %.4f"), GPhysTestFrame,
				*GPhysTestActors(i).Tag, Kind, Impulse.X, Impulse.Y, Impulse.Z, Position.X, Position.Y, Position.Z, V.x, V.y, V.z, W.x, W.y, W.z ) );
		}
	}
}
#endif

/** Actors the game has destroyed: they are out of the world's lists at once, and the garbage collector frees them
	later; the entries let them go before anything reads them. */
static void PhysTestForget()
{
	for( INT i=0; i<GPhysTestActors.Num(); i++ )
	{
		FPhysTestActor& Entry = GPhysTestActors(i);
		UBOOL bInWorld = FALSE;
		for( FActorIterator It; Entry.Actor && It && !bInWorld; ++It )
		{
			bInWorld = *It == Entry.Actor;
		}
		if( Entry.Actor && !bInWorld )
		{
			debugf( TEXT("PhysTest: %s is gone"), *Entry.Tag );
			Entry.Actor = NULL;
		}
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
			Entry.bPlayer = FALSE;
			Entry.bDrive = FALSE;
			Entry.bMassLogged = FALSE;
			Entry.SpawnLocation = Location;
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
		const FVector Location = Where->Location + FVector( T.Num() > 6 ? appAtof(*T(6)) : 0.f, T.Num() > 7 ? appAtof(*T(7)) : 0.f, appAtof(*T(5)) );
		AActor* Actor = GWorld->SpawnActor( Class, NAME_None, Location, FRotator( 0, Where->Rotation.Yaw, 0 ), NULL, TRUE );
		debugf( TEXT("PhysTest: spawn %s as %s above %s at %.1f %.1f %.1f: %s"), *T(1), *T(2), *Where->GetName(), Location.X, Location.Y, Location.Z, Actor ? *Actor->GetName() : TEXT("FAILED") );
		if( Actor )
		{
			FPhysTestActor Entry;
			Entry.Tag = T(2);
			Entry.Actor = Actor;
			Entry.bPlayer = FALSE;
			Entry.bDrive = FALSE;
			Entry.bMassLogged = FALSE;
			Entry.SpawnLocation = Location;
			Entry.Throttle = Entry.Steering = Entry.Rise = 0.f;
			GPhysTestActors.AddItem( Entry );
		}
	}
	else if( T(0) == TEXT("tag") && T.Num() >= 4 )
	{
		// (n from 0, or below 0 from the end: -1 is the last one made, as the vehicle of a "ride")
		TArray<AActor*> Matches;
		for( FActorIterator It; It; ++It )
		{
			if( It->GetClass()->GetName().InStr( *T(2), FALSE, TRUE ) != INDEX_NONE )
			{
				Matches.AddItem( *It );
			}
		}
		const INT Index = appAtoi(*T(3)) < 0 ? Matches.Num() + appAtoi(*T(3)) : appAtoi(*T(3));
		AActor* Found = Matches.IsValidIndex( Index ) ? Matches(Index) : NULL;
		debugf( TEXT("PhysTest: tag %s is %s"), *T(1), Found ? *Found->GetName() : TEXT("NOTHING") );
		if( Found )
		{
			FPhysTestActor Entry;
			Entry.Tag = T(1);
			Entry.Actor = Found;
			Entry.bPlayer = FALSE;
			Entry.bDrive = FALSE;
			Entry.bMassLogged = FALSE;
			Entry.SpawnLocation = Found->Location;
			Entry.Throttle = Entry.Steering = Entry.Rise = 0.f;
			GPhysTestActors.AddItem( Entry );
		}
	}
	else if( T(0) == TEXT("ride") && T.Num() >= 2 )
	{
		// a vehicle of the class made ahead of the local player's pawn, wherever that is, and the pawn put in its
		// driver's seat (the player's own "use" needs the vehicle to have come to rest in reach)
		ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num()) ? GEngine->GamePlayers(0) : NULL;
		APawn* Pawn = (Player && Player->Actor) ? Player->Actor->Pawn : NULL;
		AVehicle* Seated = Cast<AVehicle>( Pawn );
		if( Seated )
		{
			// (in a vehicle still: out of it first)
			Seated->eventDriverLeave( TRUE );
			Pawn = Player->Actor->Pawn;
		}
		UClass* Class = UObject::StaticLoadClass( AActor::StaticClass(), NULL, *T(1), NULL, LOAD_None, NULL );
		if( !Pawn || !Class || Cast<AVehicle>( Pawn ) )
		{
			debugf( TEXT("PhysTest: ride %s failed: %s"), *T(1), Class ? TEXT("the player has no pawn on foot") : TEXT("no such class") );
			return;
		}
		const FRotator Facing( 0, Pawn->Rotation.Yaw, 0 );
		const FVector Location = Pawn->Location + Facing.Vector() * (T.Num() > 2 ? appAtof(*T(2)) : 400.f) + FVector( 0.f, 0.f, T.Num() > 3 ? appAtof(*T(3)) : 150.f );
		AVehicle* Vehicle = Cast<AVehicle>( GWorld->SpawnActor( Class, NAME_None, Location, Facing, NULL, TRUE ) );
		UBOOL bDrives = FALSE;
		if( Vehicle )
		{
			struct { APawn* P; UBOOL ReturnValue; } Parms = { Pawn, FALSE };
			UFunction* Function = Vehicle->FindFunction( FName(TEXT("TryToDrive")) );
			if( Function )
			{
				Vehicle->ProcessEvent( Function, &Parms );
				bDrives = Parms.ReturnValue;
			}
		}
		debugf( TEXT("PhysTest: ride %s: %s"), *T(1), !Vehicle ? TEXT("NOT MADE") : bDrives ? *Vehicle->GetName() : TEXT("made, the player did not get in") );
	}
	else if( T(0) == TEXT("near") && T.Num() >= 3 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		const FLOAT Radius = appAtof(*T(2));
		if( Entry && Entry->Actor )
		{
			for( FActorIterator It; It; ++It )
			{
				const FLOAT Dist = (It->Location - Entry->Actor->Location).Size();
				if( *It != Entry->Actor && Dist <= Radius && (It->bCollideActors || It->CollisionComponent) )
				{
					PhysTestWrite( FString::Printf( TEXT("N %s %s %.1f %.1f %.1f %.1f %i %i"), *Entry->Tag, *It->GetName(), It->Location.X, It->Location.Y, It->Location.Z, Dist,
						It->bCollideActors ? 1 : 0, (INT)It->Physics ) );
				}
			}
		}
	}
	else if( T(0) == TEXT("shapes") && T.Num() >= 3 )
	{
#if WITH_NOVODEX
		// What the library holds around a tagged actor: every shape of its own body, and every shape of another
		// actor whose bounds are within so many units of it (kind, bounds in Unreal units, group, the four words
		// of its mask, flags, skin width, and whether the pair with the tagged body's first shape is switched off).
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		const FLOAT Radius = appAtof(*T(2)) * U2PScale;
		NxActor* Mine = (Entry && Entry->Actor && Entry->Actor->CollisionComponent) ? Entry->Actor->CollisionComponent->GetNxActor() : NULL;
		if( Mine )
		{
			NxScene& Scene = Mine->getScene();
			const NxVec3 At = Mine->getGlobalPosition();
			for( NxU32 a=0; a<Scene.getNbActors(); a++ )
			{
				NxActor* Other = Scene.getActors()[a];
				for( NxU32 i=0; i<Other->getNbShapes(); i++ )
				{
					NxShape* Shape = Other->getShapes()[i];
					NxBounds3 Bounds;
					Shape->getWorldBounds( Bounds );
					const UBOOL bNear = Bounds.min.x - Radius < At.x && At.x < Bounds.max.x + Radius && Bounds.min.y - Radius < At.y && At.y < Bounds.max.y + Radius
						&& Bounds.min.z - Radius < At.z && At.z < Bounds.max.z + Radius;
					if( Other != Mine && ( !bNear || Shape->getType() == NX_SHAPE_WHEEL ) )
					{
						continue;
					}
					const NxGroupsMask Mask = Shape->getGroupsMask();
					const TCHAR* Kind = Shape->isPlane() ? TEXT("plane") : Shape->isBox() ? TEXT("box") : Shape->isSphere() ? TEXT("sphere") : Shape->isCapsule() ? TEXT("capsule")
						: Shape->isConvexMesh() ? TEXT("hull") : Shape->isTriangleMesh() ? TEXT("mesh") : Shape->isHeightField() ? TEXT("heightfield") : Shape->getType() == NX_SHAPE_WHEEL ? TEXT("wheel") : TEXT("other");
					// (in parts: the Windows build's Printf takes only so many arguments)
					FString Line = FString::Printf( TEXT("H %s %s %s %.0f %.0f %.0f to %.0f %.0f %.0f"), *Entry->Tag, Other == Mine ? TEXT("own") : Other->isDynamic() ? TEXT("dynamic") : TEXT("static"), Kind,
						Bounds.min.x * P2UScale, Bounds.min.y * P2UScale, Bounds.min.z * P2UScale, Bounds.max.x * P2UScale, Bounds.max.y * P2UScale, Bounds.max.z * P2UScale );
					Line += FString::Printf( TEXT(" group %i mask %08x %08x %08x %08x flags %x skin %.4f"), (INT)Shape->getGroup(), (UINT)Mask.bits0, (UINT)Mask.bits1, (UINT)Mask.bits2, (UINT)Mask.bits3,
						(UINT)( (Shape->getFlag(NX_SF_DISABLE_COLLISION) ? 1 : 0) | (Shape->getFlag(NX_SF_DISABLE_RAYCASTING) ? 2 : 0) | (Shape->getFlag(NX_SF_DISABLE_RESPONSE) ? 4 : 0) ), Shape->getSkinWidth() );
					Line += FString::Printf( TEXT(" actor group %i flags %x%s"), (INT)Other->getGroup(),
						(UINT)( (Other->readActorFlag(NX_AF_DISABLE_COLLISION) ? 1 : 0) | (Other->readActorFlag(NX_AF_DISABLE_RESPONSE) ? 2 : 0) ),
						( Other != Mine && Mine->getNbShapes() && ( Scene.getShapePairFlags( *Mine->getShapes()[0], *Shape ) & NX_IGNORE_PAIR ) ) ? TEXT(" pair ignored") : TEXT("") );
					if( Shape->isBox() )
					{
						// (a box as it stands: half sizes, middle and axes, in the library's units)
						const NxVec3 D = Shape->isBox()->getDimensions(), C = Shape->getGlobalPosition();
						const NxMat33 M = Shape->getGlobalOrientation();
						Line += FString::Printf( TEXT(" | half %.4f %.4f %.4f at %.4f %.4f %.4f"), D.x, D.y, D.z, C.x, C.y, C.z );
						Line += FString::Printf( TEXT(" axes %.4f %.4f %.4f, %.4f %.4f %.4f, %.4f %.4f %.4f"), M.getColumn(0).x, M.getColumn(0).y, M.getColumn(0).z,
							M.getColumn(1).x, M.getColumn(1).y, M.getColumn(1).z, M.getColumn(2).x, M.getColumn(2).y, M.getColumn(2).z );
					}
					PhysTestWrite( Line );
				}
			}
			{
				const NxVec3 C = Mine->getCMassGlobalPosition(), P = Mine->getGlobalPosition();
				PhysTestWrite( FString::Printf( TEXT("H %s body at %.4f %.4f %.4f centre of mass %.4f %.4f %.4f"), *Entry->Tag, P.x, P.y, P.z, C.x, C.y, C.z ) );
			}
			debugf( TEXT("PhysTest: shapes around %s written"), *T(1) );
		}
#endif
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
	else if( T(0) == TEXT("leave") && T.Num() >= 2 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		ASVehicle* Vehicle = Entry ? Cast<ASVehicle>( Entry->Actor ) : NULL;
		if( Vehicle )
		{
			Entry->bDrive = FALSE;
			Vehicle->Driver = NULL;
			Vehicle->bDriving = FALSE;
			Vehicle->Throttle = Vehicle->Steering = Vehicle->Rise = 0.f;
			debugf( TEXT("PhysTest: %s is left without a driver"), *T(1) );
		}
	}
#if WITH_NOVODEX
	else if( T(0) == TEXT("probe") && T.Num() >= 4 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		NxScene* nScene = (GWorld && GWorld->RBPhysScene) ? GWorld->RBPhysScene->GetNovodexPrimaryScene() : NULL;
		if( Entry && Entry->Actor && nScene )
		{
			const INT Half = appAtoi(*T(2)), Step = Max( appAtoi(*T(3)), 1 );
			// (rays from so far above the place the actor was made, 1,500 unless given, down 2,500 past it)
			const FLOAT Above = T.Num() >= 5 ? appAtof(*T(4)) : 1500.f, Length = Above + 2500.f;
			const FVector Centre = Entry->SpawnLocation;
			for( INT dy=-Half; dy<=Half; dy+=Step )
			{
				for( INT dx=-Half; dx<=Half; dx+=Step )
				{
					const FVector From = Centre + FVector( dx, dy, Above );
					NxRay nRay( U2NPosition(From), NxVec3( 0.f, 0.f, -1.f ) );
					NxRaycastHit nHit;
					NxShape* nShape = nScene->raycastClosestShape( nRay, NX_STATIC_SHAPES, nHit, 0xffffffff, Length * U2PScale );
					// the engine's own collision, which no physics library has a part in
					FCheckResult Hit(1.f);
					const UBOOL bMissed = GWorld->SingleLineCheck( Hit, NULL, From - FVector(0.f,0.f,Length), From, TRACE_World | TRACE_StopAtAnyHit * 0 );
					const FLOAT OwnZ = bMissed ? -99999.f : Hit.Location.Z;
					if( nShape )
					{
						PhysTestWrite( FString::Printf( TEXT("G %s %i %i %.1f %i %.1f"), *Entry->Tag, dx, dy, nHit.worldImpact.z * P2UScale, (INT)nShape->getType(), OwnZ ) );
					}
					else
					{
						PhysTestWrite( FString::Printf( TEXT("G %s %i %i none -1 %.1f"), *Entry->Tag, dx, dy, OwnZ ) );
					}
				}
			}
			debugf( TEXT("PhysTest: probed the world under %s"), *T(1) );
		}
	}
#endif
	else if( T(0) == TEXT("impulse") && T.Num() >= 5 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		if( Entry && Entry->Actor && Entry->Actor->CollisionComponent )
		{
			Entry->Actor->CollisionComponent->AddImpulse( FVector( appAtof(*T(2)), appAtof(*T(3)), appAtof(*T(4)) ) );
			debugf( TEXT("PhysTest: impulse on %s"), *T(1) );
		}
	}
	else if( T(0) == TEXT("spin") && T.Num() >= 5 )
	{
		// a turning speed added about the actor's own axes (radians a second): x rolls it, y pitches it, z yaws it
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		if( Entry && Entry->Actor && Entry->Actor->CollisionComponent )
		{
			const FVector Local( appAtof(*T(2)), appAtof(*T(3)), appAtof(*T(4)) );
			Entry->Actor->CollisionComponent->WakeRigidBody();
			Entry->Actor->CollisionComponent->SetRBAngularVelocity( Entry->Actor->LocalToWorld().TransformNormal( Local ), TRUE );
			debugf( TEXT("PhysTest: spin on %s"), *T(1) );
		}
	}
	else if( T(0) == TEXT("player") && T.Num() >= 2 )
	{
		FPhysTestActor Entry;
		Entry.Tag = T(1);
		Entry.Actor = NULL;
		Entry.bPlayer = TRUE;
		Entry.bDrive = FALSE;
		Entry.bMassLogged = FALSE;
		Entry.SpawnLocation = FVector( 0.f, 0.f, 0.f );
		Entry.Throttle = Entry.Steering = Entry.Rise = 0.f;
		GPhysTestActors.AddItem( Entry );
		GPhysTestWaitPlayer = TRUE;
		GPhysTestWaitTime = Command.Time;
		debugf( TEXT("PhysTest: %s is what the local player controls"), *T(1) );
	}
	else if( T(0) == TEXT("console") && T.Num() >= 2 )
	{
		FString Line;
		for( INT i=1; i<T.Num(); i++ )
		{
			if( Line.Len() )
			{
				Line += TEXT(" ");
			}
			Line += T(i);
		}
		if( GEngine && GEngine->GamePlayers.Num() && GEngine->GamePlayers(0) )
		{
			debugf( TEXT("PhysTest: console: %s"), *Line );
			GEngine->GamePlayers(0)->Exec( *Line, *GLog );
		}
		else
		{
			debugf( TEXT("PhysTest: console: no local player (a server run?)") );
		}
	}
	else if( (T(0) == TEXT("hold") || T(0) == TEXT("release")) && T.Num() >= 2 )
	{
		ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num()) ? GEngine->GamePlayers(0) : NULL;
		if( Player && Player->Actor && Player->Actor->PlayerInput )
		{
			const UBOOL bPress = T(0) == TEXT("hold");
			Player->Actor->PlayerInput->InputKey( Player->ControllerId, FName(*T(1)), bPress ? IE_Pressed : IE_Released, 1.f, FALSE );
			debugf( TEXT("PhysTest: key %s %s"), *T(1), bPress ? TEXT("pressed") : TEXT("released") );
		}
		else
		{
			debugf( TEXT("PhysTest: %s: no local player with input (a server run?)"), *T(0) );
		}
	}
	else if( T(0) == TEXT("look") && T.Num() >= 3 )
	{
		// where the local player looks: yaw and pitch in Unreal's units (65536 a turn)
		ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num()) ? GEngine->GamePlayers(0) : NULL;
		if( Player && Player->Actor )
		{
			Player->Actor->SetRotation( FRotator( appAtoi(*T(2)), appAtoi(*T(1)), 0 ) );
		}
	}
	else if( T(0) == TEXT("kill") && T.Num() >= 2 )
	{
		// every pawn whose class name has this in it, but the local player's, dealt damage enough to die of it
		ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num()) ? GEngine->GamePlayers(0) : NULL;
		APawn* Mine = (Player && Player->Actor) ? Player->Actor->Pawn : NULL;
		TArray<APawn*> Victims;
		for( FActorIterator It; It; ++It )
		{
			APawn* Pawn = Cast<APawn>( *It );
			if( Pawn && Pawn != Mine && !Pawn->bDeleteMe && Pawn->Health > 0 && Pawn->GetClass()->GetName().InStr( *T(1), FALSE, TRUE ) != INDEX_NONE )
			{
				Victims.AddItem( Pawn );
			}
		}
		for( INT i=0; i<Victims.Num(); i++ )
		{
			Victims(i)->eventTakeDamage( 10000, NULL, Victims(i)->Location, FVector( 0.f, 0.f, 0.f ), UDamageType::StaticClass() );
		}
		debugf( TEXT("PhysTest: kill %s: %i"), *T(1), Victims.Num() );
	}
	else if( T(0) == TEXT("hit") && T.Num() >= 4 )
	{
		FPhysTestActor* Entry = PhysTestFind( T(1) );
		UClass* DamageClass = LoadObject<UClass>( NULL, *T(2), NULL, LOAD_None, NULL );
		if( Entry && Entry->Actor && !Entry->Actor->bDeleteMe && DamageClass )
		{
			Entry->Actor->eventTakeDamage( appAtoi( *T(3) ), NULL, Entry->Actor->Location, FVector( 0.f, 0.f, 0.f ), DamageClass );
		}
	}
	else if( T(0) == TEXT("rand") )
	{
		// one number of the engine's random stream, so that two builds can be seen to draw the same ones
		PhysTestWrite( FString::Printf( TEXT("X %i rand %i"), GPhysTestFrame, appRand() ) );
	}
#if WITH_NOVODEX
	else if( T(0) == TEXT("census") && T.Num() >= 2 && T(1) == TEXT("pairs") )
	{
		// from here on the contact reports are also counted by the classes of the two actors (census-detail.txt)
		extern UBOOL GPhysContactPairsOn;
		GPhysContactPairsOn = TRUE;
	}
	else if( T(0) == TEXT("census") && T.Num() >= 2 && T(1) == TEXT("shapes") )
	{
		// every body that does not move: its actor and component, its shapes by kind (NxShapeType 0-7)
		NxScene* nScene = (GWorld && GWorld->RBPhysScene) ? GWorld->RBPhysScene->GetNovodexPrimaryScene() : NULL;
		for( NxU32 i=0; nScene && i<nScene->getNbActors(); i++ )
		{
			NxActor* nActor = nScene->getActors()[i];
			if( nActor->isDynamic() && !nActor->readBodyFlag( NX_BF_KINEMATIC ) )
			{
				continue;
			}
			URB_BodyInstance* Body = (URB_BodyInstance*)nActor->userData;
			UPrimitiveComponent* Component = Body ? Body->OwnerComponent : NULL;
			AActor* Owner = Component ? Component->GetOwner() : NULL;
			INT Kinds[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
			for( NxU32 j=0; j<nActor->getNbShapes(); j++ )
			{
				Kinds[ Min<INT>( nActor->getShapes()[j]->getType(), 7 ) ]++;
			}
			const NxVec3 P = nActor->getGlobalPosition() * P2UScale;
			PhysTestWrite( FString::Printf( TEXT("S %i %s %s %s %i %i %i %i %i %i %i %i %.0f %.0f %.0f"), GPhysTestFrame, nActor->isDynamic() ? TEXT("kinematic") : TEXT("static"),
				Owner ? *Owner->GetName() : TEXT("None"), Component ? *Component->GetName() : TEXT("None"),
				Kinds[0], Kinds[1], Kinds[2], Kinds[3], Kinds[4], Kinds[5], Kinds[6], Kinds[7], P.x, P.y, P.z ) );
		}
	}
	else if( T(0) == TEXT("census") )
	{
		// What the physics holds (census.txt): its bodies, those that move (not kinematic), those of them awake,
		// those under the world's KillZ, its joints and cloths.
		NxScene* nScene = (GWorld && GWorld->RBPhysScene) ? GWorld->RBPhysScene->GetNovodexPrimaryScene() : NULL;
		if( nScene )
		{
			const FLOAT KillZ = GWorld->GetWorldInfo() ? GWorld->GetWorldInfo()->KillZ : -HALF_WORLD_MAX;
			INT Moving = 0, Kinematic = 0, Awake = 0, Out = 0;
			// (shapes by kind, NxShapeType 0-7, for static, kinematic and moving bodies)
			INT Shapes[3][8];
			appMemzero( Shapes, sizeof(Shapes) );
			for( NxU32 i=0; i<nScene->getNbActors(); i++ )
			{
				NxActor* nActor = nScene->getActors()[i];
				const INT Kind = !nActor->isDynamic() ? 0 : nActor->readBodyFlag( NX_BF_KINEMATIC ) ? 1 : 2;
				for( NxU32 j=0; j<nActor->getNbShapes(); j++ )
				{
					const INT Type = nActor->getShapes()[j]->getType();
					Shapes[Kind][Type < 8 ? Type : 7]++;
				}
				if( Kind == 0 )
				{
					continue;
				}
				if( Kind == 1 )
				{
					Kinematic++;
					continue;
				}
				Moving++;
				Awake += nActor->isSleeping() ? 0 : 1;
				Out += nActor->getGlobalPosition().z * P2UScale < KillZ ? 1 : 0;
			}
			extern INT GPhysContactReports;
			extern DOUBLE GPhysContactForce;
			PhysTestWrite( FString::Printf( TEXT("C %i actors %u moving %i kinematic %i awake %i out %i joints %u cloths %u reports %i force %.0f"), GPhysTestFrame,
				nScene->getNbActors(), Moving, Kinematic, Awake, Out, nScene->getNbJoints(), nScene->getNbCloths(), GPhysContactReports, GPhysContactForce ) );
			for( INT Kind=0; Kind<3; Kind++ )
			{
				FString Line = FString::Printf( TEXT("K %i %s"), GPhysTestFrame, Kind == 0 ? TEXT("static") : Kind == 1 ? TEXT("kinematic") : TEXT("moving") );
				for( INT Type=0; Type<8; Type++ )
				{
					Line += FString::Printf( TEXT(" %i"), Shapes[Kind][Type] );
				}
				PhysTestWrite( Line );
			}
			extern INT GPhysHullSets[3];
			PhysTestWrite( FString::Printf( TEXT("H %i cached %i recooked %i cooked %i"), GPhysTestFrame, GPhysHullSets[0], GPhysHullSets[1], GPhysHullSets[2] ) );
			// (the reports by the classes of the pair's actors, once "census pairs" has turned the count on)
			extern TMap<FString,INT> GPhysContactPairs;
			for( TMap<FString,INT>::TIterator It( GPhysContactPairs ); It; ++It )
			{
				PhysTestWrite( FString::Printf( TEXT("R %i %s %i"), GPhysTestFrame, *It.Key(), It.Value() ) );
			}
		}
	}
#endif
	else if( T(0) == TEXT("cloth") && T.Num() >= 2 )
	{
		GPhysTestClothEvery = Max( 1, appAtoi(*T(1)) );
#if WITH_NOVODEX && !NX_DISABLE_CLOTH
		for( TObjectIterator<USkeletalMeshComponent> It; It; ++It )
		{
			USkeletalMeshComponent* Comp = *It;
			NxCloth* nCloth = (NxCloth*)Comp->ClothSim;
			if( !nCloth || !Comp->GetOwner() )
			{
				continue;
			}
			Comp->bAutoFreezeClothWhenNotRendered = FALSE;
			Comp->SetClothFrozen( FALSE );
			const FString Owner = Comp->GetOwner()->GetName();
			NxClothMeshDesc Desc;
			nCloth->getClothMesh()->saveToDesc( Desc );
			PhysTestWrite( FString::Printf( TEXT("Q %s %i %i %u %.5f %.5f %.5f %.5f %i %.5f %.5f"), *Owner, (INT)nCloth->getNumberOfParticles(), (INT)Desc.numTriangles,
				(UINT)nCloth->getFlags(), nCloth->getThickness(), nCloth->getStretchingStiffness(), nCloth->getBendingStiffness(), nCloth->getDampingCoefficient(),
				(INT)nCloth->getSolverIterations(), nCloth->getFriction(), nCloth->getDensity() ) );
			for( NxU32 v=0; v<Desc.numVertices; v++ )
			{
				const NxVec3& P = *(const NxVec3*)((const BYTE*)Desc.points + v * Desc.pointStrideBytes);
				PhysTestWrite( FString::Printf( TEXT("QV %s %u %.6f %.6f %.6f"), *Owner, v, P.x, P.y, P.z ) );
			}
			for( NxU32 t=0; t<Desc.numTriangles; t++ )
			{
				const BYTE* Tri = (const BYTE*)Desc.triangles + t * Desc.triangleStrideBytes;
				const UBOOL b16 = (Desc.flags & NX_MF_16_BIT_INDICES) != 0;
				const NxU32 A = b16 ? ((const NxU16*)Tri)[0] : ((const NxU32*)Tri)[0], B = b16 ? ((const NxU16*)Tri)[1] : ((const NxU32*)Tri)[1], C = b16 ? ((const NxU16*)Tri)[2] : ((const NxU32*)Tri)[2];
				PhysTestWrite( FString::Printf( TEXT("QT %s %u %u %u %u"), *Owner, t, A, B, C ) );
			}
		}
#endif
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
	PhysTestForget();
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
	// What loads in the background (packages, and the textures a player's character waits for before it is made)
	// is finished here, every frame: it then ends on a frame the game decides, not the disk, and two builds or two
	// runs draw the game's random numbers alike.
	if( GPhysTestCommands.Num() )
	{
		if( UObject::IsAsyncLoading() )
		{
			UObject::FlushAsyncLoading();
		}
		if( GStreamingManager )
		{
			GStreamingManager->BlockTillAllRequestsFinished();
		}
	}
	if( !GPhysTestCommands.Num() || !GWorld || !GWorld->HasBegunPlay() )
	{
		return;
	}
	const FLOAT Time = GWorld->GetTimeSeconds();

	// A paused game never reaches the script's later lines (a menu that opened by itself pauses a game without
	// other players): after ten seconds with the game's clock standing still the run ends.
	static FLOAT LastTime = -1.f;
	static DOUBLE StillSince = 0.0;
	// (two runs step alike only when every frame has one length: -benchmarkfps; a server ignores -benchmark)
	static FLOAT FrameLength = 0.f;
	if( LastTime >= 0.f && Time > LastTime )
	{
		if( FrameLength > 0.f && Abs( (Time - LastTime) - FrameLength ) > 0.0005f )
		{
			debugf( TEXT("PhysTest: the frame that ends at %.4f was %.4f s long, the one before %.4f: the run is not one to compare step by step (-benchmarkfps=)"), Time, Time - LastTime, FrameLength );
		}
		FrameLength = Time - LastTime;
	}
	if( Time != LastTime )
	{
		LastTime = Time;
		StillSince = 0.0;
	}
	else if( StillSince == 0.0 )
	{
		StillSince = appSeconds();
	}
	else if( appSeconds() - StillSince > 10.0 && !GIsRequestingExit )
	{
		debugf( TEXT("PhysTest: the game's clock stood still for ten seconds at %.2f (paused), quit"), Time );
		appRequestExit( 0 );
	}

	for( INT i=0; i<GPhysTestActors.Num(); i++ )
	{
		FPhysTestActor& Entry = GPhysTestActors(i);
		if( Entry.bPlayer )
		{
			ULocalPlayer* Player = (GEngine && GEngine->GamePlayers.Num()) ? GEngine->GamePlayers(0) : NULL;
			AActor* Controlled = (Player && Player->Actor) ? Player->Actor->Pawn : NULL;
			// (a pawn that died is followed, as the ragdoll it becomes, until the player has another)
			const UBOOL bDeadPawn = !Controlled && Entry.Actor && !Entry.Actor->bDeleteMe && Entry.Actor->IsA( APawn::StaticClass() );
			if( Controlled != Entry.Actor && !bDeadPawn )
			{
				Entry.Actor = Controlled;
				Entry.bMassLogged = FALSE;
				if( Controlled && GPhysTestWaitPlayer )
				{
					GPhysTestWaitPlayer = FALSE;
					GPhysTestTimeOffset = Time - GPhysTestWaitTime;
				}
				debugf( TEXT("PhysTest: %s is now %s"), *Entry.Tag, Controlled ? *Controlled->GetName() : TEXT("nothing") );
			}
		}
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
		const UBOOL bAwake = Actor->CollisionComponent && Actor->CollisionComponent->RigidBodyIsAwake();
		PhysTestWrite( FString::Printf( TEXT("B %i %.4f %s %.3f %.3f %.3f %i %i %i %.3f %.3f %.3f %.4f %.4f %.4f %i"), GPhysTestFrame, Time, *Entry.Tag,
			Actor->Location.X, Actor->Location.Y, Actor->Location.Z, Actor->Rotation.Pitch, Actor->Rotation.Yaw, Actor->Rotation.Roll,
			Actor->Velocity.X, Actor->Velocity.Y, Actor->Velocity.Z, AngVel.X, AngVel.Y, AngVel.Z, bAwake ? 1 : 0 ) );
		// A pawn that is a ragdoll, or dead and held by a death animation: every body of it, by its bone's name.
		APawn* Pawn = Cast<APawn>( Actor );
		if( Pawn && (Pawn->Physics == PHYS_RigidBody || (Pawn->bPlayedDeath && PhysTestIsHeld( Pawn ))) && Pawn->Mesh && Pawn->Mesh->PhysicsAsset && Pawn->Mesh->PhysicsAssetInstance )
		{
			UPhysicsAsset* Asset = Pawn->Mesh->PhysicsAsset;
			UPhysicsAssetInstance* Instance = Pawn->Mesh->PhysicsAssetInstance;
#if WITH_NOVODEX
			// Once per ragdoll: what the library holds for every body (its mass, and each shape's kind, size in
			// the library's units, group, skin width and whether it collides).
			static AActor* ShapesWritten = NULL;
			if( ShapesWritten != Actor )
			{
				ShapesWritten = Actor;
				for( INT b=0; b<Instance->Bodies.Num() && b<Asset->BodySetup.Num(); b++ )
				{
					URB_BodyInstance* Body = Instance->Bodies(b);
					NxActor* nActor = (Body && Asset->BodySetup(b)) ? Body->GetNxActor() : NULL;
					if( nActor )
					{
						FString Line = FString::Printf( TEXT("S %s %s mass %.4f damping %.3f %.3f iterations %i"), *Entry.Tag, *Asset->BodySetup(b)->BoneName.ToString(),
							nActor->getMass(), nActor->getLinearDamping(), nActor->getAngularDamping(), (INT)nActor->getSolverIterationCount() );
						for( NxU32 i=0; i<nActor->getNbShapes(); i++ )
						{
							NxShape* Shape = nActor->getShapes()[i];
							const NxVec3 At = Shape->getLocalPosition();
							FString Kind = TEXT("other");
							if( Shape->isBox() )
							{
								const NxVec3 D = Shape->isBox()->getDimensions();
								Kind = FString::Printf( TEXT("box %.4f %.4f %.4f"), D.x, D.y, D.z );
							}
							else if( Shape->isSphere() )
							{
								Kind = FString::Printf( TEXT("sphere %.4f"), Shape->isSphere()->getRadius() );
							}
							else if( Shape->isCapsule() )
							{
								Kind = FString::Printf( TEXT("capsule %.4f %.4f"), Shape->isCapsule()->getRadius(), Shape->isCapsule()->getHeight() );
							}
							else if( Shape->isConvexMesh() )
							{
								Kind = TEXT("hull");
							}
							Line += FString::Printf( TEXT(" | %s at %.4f %.4f %.4f group %i skin %.4f%s"), *Kind, At.x, At.y, At.z, (INT)Shape->getGroup(), Shape->getSkinWidth(),
								Shape->getFlag( NX_SF_DISABLE_COLLISION ) ? TEXT(" no collision") : TEXT("") );
						}
						PhysTestWrite( Line );
					}
				}
			}
#endif
			for( INT b=0; b<Instance->Bodies.Num() && b<Asset->BodySetup.Num(); b++ )
			{
				URB_BodyInstance* Body = Instance->Bodies(b);
				if( Body && Body->IsValidBodyInstance() && Asset->BodySetup(b) )
				{
					const FVector At = Body->GetUnrealWorldTM().GetOrigin(), Speed = Body->GetUnrealWorldVelocity();
					PhysTestWrite( FString::Printf( TEXT("R %i %.4f %s %s %.3f %.3f %.3f %.3f %.3f %.3f"), GPhysTestFrame, Time, *Entry.Tag,
						*Asset->BodySetup(b)->BoneName.ToString(), At.X, At.Y, At.Z, Speed.X, Speed.Y, Speed.Z ) );
#if WITH_NOVODEX
					// (one a bone spring pulls to its animated bone: where that is, and how far off the body is)
					if( Body->BoneSpring && !Body->BoneSpringKinActor )
					{
						NxD6JointDesc Desc;
						((NxJoint*)Body->BoneSpring)->isD6Joint()->saveToDesc( Desc );
						const FVector Wanted = N2UPosition( Desc.localAnchor[1] );
						const FMatrix TM = Body->GetUnrealWorldTM();
						const FVector X = N2UVectorCopy( Desc.localAxis[1] ), Y = N2UVectorCopy( Desc.localNormal[1] ), Z = X ^ Y;
						const FLOAT Cosine = 0.5f * ((X | TM.GetAxis(0)) + (Y | TM.GetAxis(1)) + (Z | (TM.GetAxis(0) ^ TM.GetAxis(1))) - 1.f);
						PhysTestWrite( FString::Printf( TEXT("A %i %.4f %s %s %.3f %.2f %.3f %.3f %.3f"), GPhysTestFrame, Time, *Entry.Tag, *Asset->BodySetup(b)->BoneName.ToString(),
							(At - Wanted).Size(), appAcos( Clamp<FLOAT>( Cosine, -1.f, 1.f ) ) * 180.f / PI, Wanted.X, Wanted.Y, Wanted.Z ) );
					}
#endif
				}
			}
		}
		ASVehicle* Vehicle = Cast<ASVehicle>( Actor );
		if( Vehicle )
		{
			// What the game's own vehicle code works with this frame (V): the speed ahead it reads, what the
			// driver asks, and the throttle the simulation object has ramped to (a property of the game's class,
			// read by name).
			{
				FLOAT ActualThrottle = 0.f;
				UBOOL bForce = FALSE, bForced = FALSE;
				if( Vehicle->SimObj )
				{
					UFloatProperty* Throttle = FindField<UFloatProperty>( Vehicle->SimObj->GetClass(), TEXT("ActualThrottle") );
					UBoolProperty* Force = FindField<UBoolProperty>( Vehicle->SimObj->GetClass(), TEXT("bForceThrottle") );
					UBoolProperty* Forced = FindField<UBoolProperty>( Vehicle->SimObj->GetClass(), TEXT("bHasForcedThrottle") );
					if( Throttle )
					{
						ActualThrottle = *(FLOAT*)((BYTE*)Vehicle->SimObj + Throttle->Offset);
					}
					bForce = Force && (*(BITFIELD*)((BYTE*)Vehicle->SimObj + Force->Offset) & Force->BitMask);
					bForced = Forced && (*(BITFIELD*)((BYTE*)Vehicle->SimObj + Forced->Offset) & Forced->BitMask);
				}
				PhysTestWrite( FString::Printf( TEXT("V %i %.4f %s ahead %.5f gas %.3f brake %.3f steer %.3f throttle %.5f %i %i driving %i"), GPhysTestFrame, Time, *Entry.Tag,
					Vehicle->ForwardVel, Vehicle->OutputGas, Vehicle->OutputBrake, Vehicle->OutputSteering, ActualThrottle, bForce ? 1 : 0, bForced ? 1 : 0, Vehicle->bDriving ? 1 : 0 ) );
			}
			for( INT w=0; w<Vehicle->Wheels.Num(); w++ )
			{
				USVehicleWheel* Wheel = Vehicle->Wheels(w);
				if( Wheel )
				{
					PhysTestWrite( FString::Printf( TEXT("W %i %.4f %s %i %i %.3f %.3f %.4f %.4f %.3f %.4f %.4f %.3f %.3f %.3f %.3f"), GPhysTestFrame, Time, *Entry.Tag, w,
						Wheel->bWheelOnGround ? 1 : 0, Wheel->SuspensionPosition, Wheel->SpinVel, Wheel->LongSlipRatio, Wheel->LatSlipAngle,
						Wheel->ContactForce, Wheel->LongImpulse, Wheel->LatImpulse, Wheel->DesiredSuspensionPosition,
						Wheel->MotorTorque, Wheel->BrakeTorque, Wheel->Steer ) );
#if WITH_NOVODEX
					// Once per vehicle: every wheel as the library was given it (D), and the scene's timing (T).
					// (again whenever the tires' stiffness changes: parked, driven, the hand brake)
					static AActor* WheelsWritten = NULL;
					static FLOAT StiffnessWritten = -1.f;
					const FLOAT StiffnessNow = Wheel->GetNxWheelShape() ? Wheel->GetNxWheelShape()->getLateralTireForceFunction().stiffnessFactor + 3.f * Wheel->GetNxWheelShape()->getLongitudalTireForceFunction().stiffnessFactor : -1.f;
					if( w == 0 && Wheel->GetNxWheelShape() && ( WheelsWritten != Actor || StiffnessWritten != StiffnessNow ) )
					{
						WheelsWritten = Actor;
						StiffnessWritten = StiffnessNow;
						NxReal MaxStep = 0.f;
						NxU32 MaxIter = 0;
						NxTimeStepMethod Method = NX_TIMESTEP_FIXED;
						Wheel->GetNxWheelShape()->getActor().getScene().getTiming( MaxStep, MaxIter, Method );
						PhysTestWrite( FString::Printf( TEXT("T %s at %.4f step %.6f iterations %i method %i body iterations %i"), *Entry.Tag, Time, MaxStep, (INT)MaxIter, (INT)Method,
							(INT)Wheel->GetNxWheelShape()->getActor().getSolverIterationCount() ) );
						for( INT d=0; d<Vehicle->Wheels.Num(); d++ )
						{
							NxWheelShape* Each = Vehicle->Wheels(d) ? Vehicle->Wheels(d)->GetNxWheelShape() : NULL;
							if( Each )
							{
								NxWheelShapeDesc Desc;
								Each->saveToDesc( Desc );
								FString Line = FString::Printf( TEXT("D %s %i at %.4f %.4f %.4f radius %.4f travel %.4f spring %.3f %.3f %.4f invmass %.5f flags %u"),
									*Entry.Tag, d, Desc.localPose.t.x, Desc.localPose.t.y, Desc.localPose.t.z, Desc.radius, Desc.suspensionTravel,
									Desc.suspension.spring, Desc.suspension.damper, Desc.suspension.targetValue, Desc.inverseWheelMass, (UINT)Desc.wheelFlags );
								Line += FString::Printf( TEXT(" lat %.4f %.4f %.4f %.4f %.2f long %.4f %.4f %.4f %.4f %.2f"),
									Desc.lateralTireForceFunction.extremumSlip, Desc.lateralTireForceFunction.extremumValue, Desc.lateralTireForceFunction.asymptoteSlip,
									Desc.lateralTireForceFunction.asymptoteValue, Desc.lateralTireForceFunction.stiffnessFactor,
									Desc.longitudalTireForceFunction.extremumSlip, Desc.longitudalTireForceFunction.extremumValue, Desc.longitudalTireForceFunction.asymptoteSlip,
									Desc.longitudalTireForceFunction.asymptoteValue, Desc.longitudalTireForceFunction.stiffnessFactor );
								PhysTestWrite( Line );
							}
						}
					}
					// What the wheel's ray met, as the library says it: the point and the ground's normal (in the
					// library's units and axes), how far along the ray, and the shape's kind.
					NxWheelShape* Shape = Wheel->GetNxWheelShape();
					if( Shape )
					{
						NxWheelContactData Met;
						Met.contactPosition = 0.f;
						Met.contactForce = 0.f;
						NxShape* Other = Shape->getContact( Met );
						if( Other )
						{
							PhysTestWrite( FString::Printf( TEXT("C %i %.4f %s %i %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.2f %s"), GPhysTestFrame, Time, *Entry.Tag, w,
								Met.contactPoint.x, Met.contactPoint.y, Met.contactPoint.z, Met.contactNormal.x, Met.contactNormal.y, Met.contactNormal.z,
								Met.contactPosition, Met.contactForce,
								Other->isPlane() ? TEXT("plane") : Other->isBox() ? TEXT("box") : Other->isConvexMesh() ? TEXT("hull") : Other->isTriangleMesh() ? TEXT("mesh") : Other->isHeightField() ? TEXT("heightfield") : TEXT("other") ) );
						}
					}
#endif
				}
			}
			if( Entry.bDrive )
			{
				// (the car's own code brakes a vehicle that has no driver: the vehicle stands for one itself, so that
				// no pawn with a mind of its own sits in it)
				Vehicle->Driver = Vehicle;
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
#if WITH_NOVODEX && !NX_DISABLE_CLOTH
	if( GPhysTestClothEvery > 0 && GPhysTestFrame % GPhysTestClothEvery == 0 )
	{
		for( TObjectIterator<USkeletalMeshComponent> It; It; ++It )
		{
			USkeletalMeshComponent* Comp = *It;
			if( !Comp->ClothSim || !Comp->GetOwner() || Comp->GetOwner()->bDeleteMe )
			{
				continue;
			}
			const INT Num = Min( Comp->NumClothMeshVerts, Comp->ClothMeshPosData.Num() );
			FString Line = FString::Printf( TEXT("L %i %.4f %s %i"), GPhysTestFrame, Time, *Comp->GetOwner()->GetName(), Num );
			for( INT v=0; v<Num; v++ )
			{
				const FVector& P = Comp->ClothMeshPosData(v);
				Line += FString::Printf( TEXT(" %.5f %.5f %.5f"), P.X, P.Y, P.Z );
			}
			PhysTestWrite( Line );
		}
	}
#endif
	GPhysTestFrame++;

	for( INT i=0; i<GPhysTestCommands.Num(); i++ )
	{
		FPhysTestCommand& Command = GPhysTestCommands(i);
		if( GPhysTestWaitPlayer )
		{
			break;
		}
		if( !Command.bDone && Time - GPhysTestTimeOffset >= Command.Time )
		{
			Command.bDone = TRUE;
			PhysTestRun( Command );
		}
	}
}
