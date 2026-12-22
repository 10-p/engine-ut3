// physcall: single PhysX 2 calls with fixed arguments, and the numbers they give, step by step.
//
// The same source is built against the PhysX 2.7.3 SDK (PHYSCALL_REAL) and against Source/NxCompat, the layer that
// gives those calls over PhysX 3.4. Each case prints lines "case step values..."; tools/dev/physcall/compare.py
// lines two outputs up. A case uses only what the engine's physics code uses, with arguments of the kind it passes.
//
//   physcall                 every case
//   physcall drive wheel     the cases whose names start with one of the words

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#include "NxStream.h"
#include "NxCooking.h"
#endif

static NxPhysicsSDK* GSdk = NULL;

class FOutput : public NxUserOutputStream
{
public:
	virtual void reportError( NxErrorCode Code, const char* Message, const char* File, int Line )
	{
		fprintf( stderr, "physx error %d: %s (%s:%d)\n", (int)Code, Message, File, Line );
	}
	virtual NxAssertResponse reportAssertViolation( const char* Message, const char* File, int Line )
	{
		fprintf( stderr, "physx assert: %s (%s:%d)\n", Message, File, Line );
		return NX_AR_CONTINUE;
	}
	virtual void print( const char* Message )
	{
		fprintf( stderr, "physx: %s\n", Message );
	}
};
static FOutput GOutput;

/**
 * PHYSCALL_NUDGE=<n>: gravity of every scene that has any is n of itself stronger and leans n of itself sideways.
 * Run on the library, it shows how much a case's numbers depend on so small a change: what the library itself
 * leaves undetermined (a body that tumbles, which of two wheels carries more), which compare.py then allows.
 */
static const NxReal GNudge = getenv( "PHYSCALL_NUDGE" ) ? (NxReal)atof( getenv( "PHYSCALL_NUDGE" ) ) : 0.0f;

/**
 * PHYSCALL_SHIFT=<n>: a ragdoll's bodies are made n further along x (0.002: a tenth of a game unit), to see how far a
 * ragdoll's fall strays on the library itself. A probe: no comparison allows it.
 */
static const NxReal GShift = getenv( "PHYSCALL_SHIFT" ) ? (NxReal)atof( getenv( "PHYSCALL_SHIFT" ) ) : 0.0f;

/** A scene that steps in the calling thread, with the fixed sub-step the engine asks for. */
// The scenes' own angles, computed in double and rounded once: the same in every build (the C libraries' float
// functions differ in their last bit, the page's from glibc's and Visual C++'s)
static NxReal SetupSin( NxReal A ) { return (NxReal)sin( (double)A ); }
static NxReal SetupCos( NxReal A ) { return (NxReal)cos( (double)A ); }
static NxReal SetupTan( NxReal A ) { return (NxReal)tan( (double)A ); }
static NxReal SetupAtan2( NxReal Y, NxReal X ) { return (NxReal)atan2( (double)Y, (double)X ); }

static NxScene* MakeScene( const NxVec3& Gravity, NxReal MaxTimestep = 1.0f / 60.0f, NxU32 MaxIter = 8 )
{
	NxSceneDesc Desc;
	Desc.gravity = Gravity;
	if( GNudge != 0.0f && Gravity.magnitude() > 0.0f )
	{
		Desc.gravity = Gravity * ( 1.0f + GNudge ) + NxVec3( GNudge * Gravity.magnitude(), 0.0f, 0.0f );
	}
	Desc.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	Desc.maxTimestep = MaxTimestep;
	Desc.maxIter = MaxIter;
	Desc.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* Scene = GSdk->createScene( Desc );
	if( !Scene )
	{
		fprintf( stderr, "no scene\n" );
		exit( 2 );
	}
	Scene->setTiming( MaxTimestep, MaxIter, NX_TIMESTEP_FIXED );
	return Scene;
}

static void Step( NxScene* Scene, NxReal DeltaTime = 1.0f / 60.0f )
{
	Scene->simulate( DeltaTime );
	Scene->flushStream();
	Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
}

/** A dynamic box with the mass and the inertia given: nothing is left for the library to work out. */
static NxActor* MakeBody( NxScene* Scene, const NxVec3& Pos, NxReal Mass, const NxVec3& Inertia, const NxBodyDesc* Template = NULL,
	const NxVec3& Half = NxVec3( 0.5f, 0.5f, 0.5f ), NxDominanceGroup Dominance = 0 )
{
	NxBoxShapeDesc Box;
	Box.dimensions = Half;
	NxBodyDesc Body;
	if( Template )
	{
		Body = *Template;
	}
	else
	{
		Body.angularDamping = 0.0f;
	}
	Body.mass = Mass;
	Body.massSpaceInertia = Inertia;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t = Pos;
	Desc.dominanceGroup = Dominance;
	NxActor* Actor = Scene->createActor( Desc );
	if( !Actor )
	{
		fprintf( stderr, "no actor\n" );
		exit( 2 );
	}
	return Actor;
}

static void MakeGround( NxScene* Scene )
{
	NxPlaneShapeDesc Plane;
	Plane.normal.set( 0.0f, 1.0f, 0.0f );
	Plane.d = 0.0f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Plane );
	Scene->createActor( Desc );
}

static void MakeTerrain( NxScene* Scene );
static void MakeRubGround( NxScene* Scene, int Kind, NxMaterial* Material, NxReal Friction );
static NxConvexMesh* CookHull( const NxVec3* Points, int NumPoints );

static void PrintVec( const NxVec3& V )
{
	printf( " %.5f %.5f %.5f", V.x, V.y, V.z );
}
static void PrintQuat( const NxQuat& Q )
{
	// one of the two equal quaternions: the one with a positive w
	const NxReal Sign = Q.w < 0.0f ? -1.0f : 1.0f;
	printf( " %.5f %.5f %.5f %.5f", Sign * Q.x, Sign * Q.y, Sign * Q.z, Sign * Q.w );
}

/*-----------------------------------------------------------------------------
	Damping: a body's own linear and angular damping, with nothing else acting.
-----------------------------------------------------------------------------*/

static void CaseDamping()
{
	static const NxReal Dampings[] = { 0.0f, 0.1f, 1.0f, 5.0f, 20.0f };
	static const NxReal Timesteps[] = { 1.0f / 60.0f, 1.0f / 30.0f };
	for( int t=0; t<2; t++ )
	{
		for( int d=0; d<5; d++ )
		{
			NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), Timesteps[t] );
			NxBodyDesc Body;
			Body.linearDamping = Dampings[d];
			Body.angularDamping = Dampings[d];
			Body.linearVelocity.set( 10.0f, 0.0f, 0.0f );
			Body.angularVelocity.set( 0.0f, 0.0f, 5.0f );
			Body.maxAngularVelocity = 100.0f;
			NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ), &Body );
			for( int s=1; s<=20; s++ )
			{
				Step( Scene, Timesteps[t] );
				printf( "damping.d%g.dt%d %d %.5f %.5f %.5f\n", Dampings[d], t ? 30 : 60, s, Actor->getLinearVelocity().x, Actor->getAngularVelocity().z, Actor->getGlobalPosition().x );
			}
			GSdk->releaseScene( *Scene );
		}
	}
	// damping against gravity: the speed a falling body settles at
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
		NxBodyDesc Body;
		Body.linearDamping = 1.0f;
		Body.angularDamping = 0.0f;
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 1000.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ), &Body );
		for( int s=1; s<=120; s++ )
		{
			Step( Scene );
			if( s % 6 == 0 )
			{
				printf( "damping.fall %d %.5f\n", s, Actor->getLinearVelocity().y );
			}
		}
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Forces: what each force mode adds to a body's velocity, in one step and in a step of two sub-steps.
-----------------------------------------------------------------------------*/

static void CaseForce()
{
	static const char* ModeNames[] = { "force", "impulse", "velchange", "smoothimpulse", "smoothvelchange", "acceleration" };
	for( int Sub=1; Sub<=2; Sub++ )
	{
		for( int m=0; m<6; m++ )
		{
			// a frame of 1/60 s, as one step or as two sub-steps of 1/120 s
			NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 1.0f / ( 60.0f * Sub ) );
			NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 4.0f, NxVec3( 2.0f, 2.0f, 2.0f ) );
			Actor->setMaxAngularVelocity( 100.0f );
			Actor->addForce( NxVec3( 8.0f, 0.0f, 0.0f ), (NxForceMode)m );
			Actor->addTorque( NxVec3( 0.0f, 0.0f, 6.0f ), (NxForceMode)m );
			for( int s=1; s<=3; s++ )
			{
				Step( Scene, 1.0f / 60.0f );
				printf( "force.%s.sub%d %d %.5f %.5f\n", ModeNames[m], Sub, s, Actor->getLinearVelocity().x, Actor->getAngularVelocity().z );
			}
			GSdk->releaseScene( *Scene );
		}
	}
	// a force every frame, as the engine's vehicles apply theirs
	for( int Sub=1; Sub<=2; Sub++ )
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 1.0f / ( 60.0f * Sub ) );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 4.0f, NxVec3( 2.0f, 2.0f, 2.0f ) );
		Actor->setMaxAngularVelocity( 100.0f );
		for( int s=1; s<=5; s++ )
		{
			Actor->addForce( NxVec3( 8.0f, 0.0f, 0.0f ), NX_FORCE );
			Actor->addForceAtLocalPos( NxVec3( 0.0f, 4.0f, 0.0f ), NxVec3( 1.0f, 0.0f, 0.0f ), NX_FORCE );
			Step( Scene, 1.0f / 60.0f );
			printf( "force.everyframe.sub%d %d", Sub, s );
			PrintVec( Actor->getLinearVelocity() );
			PrintVec( Actor->getAngularVelocity() );
			printf( "\n" );
		}
		GSdk->releaseScene( *Scene );
	}
	// the cap on angular velocity
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxBodyDesc Body;
		Body.angularDamping = 0.0f;
		Body.angularVelocity.set( 0.0f, 0.0f, 20.0f );
		Body.maxAngularVelocity = 7.0f;
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 4.0f, NxVec3( 2.0f, 2.0f, 2.0f ), &Body );
		for( int s=1; s<=3; s++ )
		{
			Step( Scene );
			printf( "force.maxangvel %d %.5f\n", s, Actor->getAngularVelocity().z );
		}
		Actor->addTorque( NxVec3( 0.0f, 0.0f, 100.0f ), NX_VELOCITY_CHANGE );
		Step( Scene );
		printf( "force.maxangvel 4 %.5f\n", Actor->getAngularVelocity().z );
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Timing: how many fixed sub-steps a frame of a given length is given.
-----------------------------------------------------------------------------*/

static void CaseTiming()
{
	static const NxReal Frames[] = { 0.010f, 0.010f, 0.020f, 0.0166667f, 0.050f, 0.004f, 0.300f, 0.0166667f };
	for( int MaxIter=2; MaxIter<=8; MaxIter+=6 )
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, -10.0f, 0.0f ), 1.0f / 60.0f, MaxIter );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 1.0f, NxVec3( 1.0f, 1.0f, 1.0f ) );
		for( int s=0; s<8; s++ )
		{
			Step( Scene, Frames[s] );
			printf( "timing.maxiter%d %d %.5f %.5f\n", MaxIter, s + 1, Actor->getLinearVelocity().y, Actor->getGlobalPosition().y );
		}
		GSdk->releaseScene( *Scene );
	}
	// the engine's way: a frame cut into N equal sub-steps
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, -10.0f, 0.0f ) );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 1.0f, NxVec3( 1.0f, 1.0f, 1.0f ) );
		static const NxReal EngineFrames[] = { 0.0166667f, 0.033f, 0.05f, 0.011f, 0.1f };
		for( int s=0; s<5; s++ )
		{
			const NxU32 NumSubSteps = (NxU32)ceilf( EngineFrames[s] / ( 1.0f / 60.0f ) - 0.001f );
			Scene->setTiming( EngineFrames[s] / NumSubSteps, NumSubSteps, NX_TIMESTEP_FIXED );
			Step( Scene, EngineFrames[s] );
			printf( "timing.engine %d %.5f %.5f\n", s + 1, Actor->getLinearVelocity().y, Actor->getGlobalPosition().y );
		}
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Joint drives: a body held to the world by a D6 joint and pulled to its rest pose by a drive.
-----------------------------------------------------------------------------*/

struct FDriveCase
{
	const char*	Name;
	NxU32		DriveType;
	NxReal		Spring;
	NxReal		Damping;
};
static const FDriveCase GDriveCases[] =
{
	{ "pos.k100.c10",		NX_D6JOINT_DRIVE_POSITION,								100.0f,	10.0f },
	{ "posvel.k100.c10",	NX_D6JOINT_DRIVE_POSITION | NX_D6JOINT_DRIVE_VELOCITY,	100.0f,	10.0f },
	{ "pos.k100.c0",		NX_D6JOINT_DRIVE_POSITION,								100.0f,	0.0f },
	{ "vel.k100.c10",		NX_D6JOINT_DRIVE_VELOCITY,								100.0f,	10.0f },
	{ "pos.k1000.c100",		NX_D6JOINT_DRIVE_POSITION,								1000.0f, 100.0f },
	{ "pos.k10.c0.5",		NX_D6JOINT_DRIVE_POSITION,								10.0f,	0.5f },
};

/** Which angular drive of the joint a case uses. */
enum EAngularDrive { AD_Swing, AD_Twist, AD_Slerp };

static void RunAngularDrive( const char* Kind, EAngularDrive Which, const NxVec3& StartAxis, NxReal StartAngle = 30.0f, const NxVec3& Inertia = NxVec3( 1.0f, 1.0f, 1.0f ) )
{
	for( unsigned c=0; c<sizeof(GDriveCases)/sizeof(GDriveCases[0]); c++ )
	{
		const FDriveCase& Case = GDriveCases[c];
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, Inertia );
		Actor->setMaxAngularVelocity( 100.0f );

		NxD6JointDesc Desc;
		Desc.actor[0] = NULL;
		Desc.actor[1] = Actor;
		Desc.xMotion = Desc.yMotion = Desc.zMotion = NX_D6JOINT_MOTION_LOCKED;
		Desc.swing1Motion = Desc.swing2Motion = Desc.twistMotion = NX_D6JOINT_MOTION_FREE;
		NxJointDriveDesc Drive;
		Drive.driveType = Case.DriveType;
		Drive.spring = Case.Spring;
		Drive.damping = Case.Damping;
		if( Which == AD_Swing )
		{
			Desc.swingDrive = Drive;
		}
		else if( Which == AD_Twist )
		{
			Desc.twistDrive = Drive;
		}
		else
		{
			Desc.slerpDrive = Drive;
			Desc.flags |= NX_D6JOINT_SLERP_DRIVE;
		}
		Desc.driveOrientation.id();
		Desc.driveAngularVelocity.zero();
		NxJoint* Joint = Scene->createJoint( Desc );
		if( !Joint )
		{
			fprintf( stderr, "no joint\n" );
			exit( 2 );
		}

		// turned away from the pose the drive pulls to, and let go
		NxQuat Start;
		Start.fromAngleAxis( StartAngle, StartAxis );
		Actor->setGlobalOrientationQuat( Start );
		for( int s=1; s<=90; s++ )
		{
			Step( Scene );
			if( s <= 12 || s % 6 == 0 )
			{
				printf( "drive.%s.%s %d", Kind, Case.Name, s );
				PrintQuat( Actor->getGlobalOrientationQuat() );
				PrintVec( Actor->getAngularVelocity() );
				printf( "\n" );
			}
		}
		GSdk->releaseScene( *Scene );
	}
}

static void CaseDrive()
{
	// the joint's axis is the world's z (twist); swing1 is about x, swing2 about y
	RunAngularDrive( "swing", AD_Swing, NxVec3( 0.0f, 1.0f, 0.0f ) );
	RunAngularDrive( "twist", AD_Twist, NxVec3( 0.0f, 0.0f, 1.0f ) );
	RunAngularDrive( "slerp", AD_Slerp, NxVec3( 0.0f, 1.0f, 0.0f ) );
	// a slerp drive from far away, about an axis that is none of the joint's, on a body with uneven inertia
	RunAngularDrive( "slerp90", AD_Slerp, NxVec3( 0.0f, 1.0f, 0.0f ), 90.0f );
	RunAngularDrive( "slerp150", AD_Slerp, NxVec3( 0.2672612f, 0.5345225f, 0.8017837f ), 150.0f );
	RunAngularDrive( "slerp100.uneven", AD_Slerp, NxVec3( 0.2672612f, 0.5345225f, 0.8017837f ), 100.0f, NxVec3( 2.0f, 1.0f, 0.5f ) );

	// a linear drive along the joint's axis
	for( unsigned c=0; c<sizeof(GDriveCases)/sizeof(GDriveCases[0]); c++ )
	{
		const FDriveCase& Case = GDriveCases[c];
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ) );
		NxD6JointDesc Desc;
		Desc.actor[0] = NULL;
		Desc.actor[1] = Actor;
		// the joint's x axis is its axis, which the description leaves along the world's z
		Desc.xMotion = NX_D6JOINT_MOTION_FREE;
		Desc.yMotion = Desc.zMotion = NX_D6JOINT_MOTION_LOCKED;
		Desc.swing1Motion = Desc.swing2Motion = Desc.twistMotion = NX_D6JOINT_MOTION_LOCKED;
		Desc.xDrive.driveType = Case.DriveType;
		Desc.xDrive.spring = Case.Spring;
		Desc.xDrive.damping = Case.Damping;
		Desc.drivePosition.zero();
		Desc.driveLinearVelocity.zero();
		Scene->createJoint( Desc );
		Actor->setGlobalPosition( NxVec3( 0.0f, 0.0f, 1.0f ) );
		for( int s=1; s<=90; s++ )
		{
			Step( Scene );
			if( s <= 12 || s % 6 == 0 )
			{
				printf( "drive.linear.%s %d %.5f %.5f\n", Case.Name, s, Actor->getGlobalPosition().z, Actor->getLinearVelocity().z );
			}
		}
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Joint limits: a hard limit and a soft one (a spring past the limit), on twist and on swing.
-----------------------------------------------------------------------------*/

static void CaseLimit()
{
	struct FLimitCase { const char* Name; NxReal Spring, Damping; };
	static const FLimitCase Cases[] = { { "hard", 0.0f, 0.0f }, { "soft.k50.c0", 50.0f, 0.0f }, { "soft.k50.c5", 50.0f, 5.0f }, { "soft.k500.c20", 500.0f, 20.0f } };
	for( int Axis=0; Axis<2; Axis++ )
	{
		for( int c=0; c<4; c++ )
		{
			NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
			NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ) );
			Actor->setMaxAngularVelocity( 100.0f );
			NxD6JointDesc Desc;
			Desc.actor[0] = NULL;
			Desc.actor[1] = Actor;
			Desc.xMotion = Desc.yMotion = Desc.zMotion = NX_D6JOINT_MOTION_LOCKED;
			Desc.swing1Motion = Desc.swing2Motion = Desc.twistMotion = NX_D6JOINT_MOTION_LOCKED;
			const NxReal Limit = 20.0f * 3.14159265f / 180.0f;
			if( Axis == 0 )
			{
				Desc.twistMotion = NX_D6JOINT_MOTION_LIMITED;
				Desc.twistLimit.low.value = -Limit;
				Desc.twistLimit.high.value = Limit;
				Desc.twistLimit.low.spring = Desc.twistLimit.high.spring = Cases[c].Spring;
				Desc.twistLimit.low.damping = Desc.twistLimit.high.damping = Cases[c].Damping;
			}
			else
			{
				Desc.swing1Motion = NX_D6JOINT_MOTION_LIMITED;
				Desc.swing1Limit.value = Limit;
				Desc.swing1Limit.spring = Cases[c].Spring;
				Desc.swing1Limit.damping = Cases[c].Damping;
			}
			Scene->createJoint( Desc );
			// spun towards the limit: twist is about the joint's axis (the world's z), swing1 about its normal (x)
			Actor->setAngularVelocity( Axis == 0 ? NxVec3( 0.0f, 0.0f, 3.0f ) : NxVec3( 3.0f, 0.0f, 0.0f ) );
			for( int s=1; s<=60; s++ )
			{
				Step( Scene );
				if( s % 3 == 0 )
				{
					printf( "limit.%s.%s %d", Axis == 0 ? "twist" : "swing", Cases[c].Name, s );
					PrintQuat( Actor->getGlobalOrientationQuat() );
					PrintVec( Actor->getAngularVelocity() );
					printf( "\n" );
				}
			}
			GSdk->releaseScene( *Scene );
		}
	}
}

/*-----------------------------------------------------------------------------
	The joint that keeps a vehicle upright (SVehicle's stay-upright constraint): nothing held but the tilt, both
	swings limited softly about the world's up axis; and other cones, and a limit between two bodies.
-----------------------------------------------------------------------------*/

static NxActor* MakeUpright( NxScene* Scene, NxReal Limit1Deg, NxReal Limit2Deg, NxReal Spring, NxReal Damping, const NxVec3& Inertia )
{
	NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, Inertia );
	Actor->setMaxAngularVelocity( 100.0f );
	NxD6JointDesc Desc;
	Desc.actor[0] = NULL;
	Desc.actor[1] = Actor;
	Desc.xMotion = Desc.yMotion = Desc.zMotion = NX_D6JOINT_MOTION_FREE;
	Desc.twistMotion = NX_D6JOINT_MOTION_FREE;
	Desc.swing1Motion = Desc.swing2Motion = NX_D6JOINT_MOTION_LIMITED;
	Desc.swing1Limit.value = Limit1Deg * 3.14159265f / 180.0f;
	Desc.swing2Limit.value = Limit2Deg * 3.14159265f / 180.0f;
	Desc.swing1Limit.spring = Desc.swing2Limit.spring = Spring;
	Desc.swing1Limit.damping = Desc.swing2Limit.damping = Damping;
	Scene->createJoint( Desc );
	return Actor;
}

static void CaseUpright()
{
	struct FUprightCase { const char* Name; NxReal Limit1, Limit2, Spring, Damping; NxVec3 Inertia; NxVec3 TiltAxis; NxReal StartDeg; NxVec3 W0; NxVec3 Torque; };
	static const FUprightCase Cases[] =
	{
		{ "tilt.x",			5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,0,0), 0,  NxVec3(3,0,0), NxVec3(0,0,0) },
		{ "tilt.y",			5, 5, 450, 20, NxVec3(1,1,1), NxVec3(0,1,0), 0,  NxVec3(0,3,0), NxVec3(0,0,0) },
		{ "tilt.xy",		5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,1,0), 0,  NxVec3(2.1213f,2.1213f,0), NxVec3(0,0,0) },
		{ "beyond.x",		5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,0,0), 15, NxVec3(0,0,0), NxVec3(0,0,0) },
		{ "beyond.xy",		5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,1,0), 15, NxVec3(0,0,0), NxVec3(0,0,0) },
		{ "torque.x",		5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,0,0), 0,  NxVec3(0,0,0), NxVec3(60,0,0) },
		{ "torque.big",		5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,0,0), 0,  NxVec3(0,0,0), NxVec3(300,0,0) },
		{ "torque.spin",	5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,0,0), 0,  NxVec3(0,0,2), NxVec3(60,0,0) },
		{ "beyond.spin",	5, 5, 450, 20, NxVec3(1,1,1), NxVec3(1,0,0), 15, NxVec3(0,0,2), NxVec3(0,0,0) },
		{ "wide.inertia",	5, 5, 450, 20, NxVec3(4,9,12), NxVec3(1,0,0), 0, NxVec3(2,1,0.5f), NxVec3(40,-20,0) },
		{ "cone.hard.x",	10, 30, 0, 0,  NxVec3(1,1,1), NxVec3(1,0,0), 0,  NxVec3(3,0,0), NxVec3(0,0,0) },
		{ "cone.hard.y",	10, 30, 0, 0,  NxVec3(1,1,1), NxVec3(0,1,0), 0,  NxVec3(0,3,0), NxVec3(0,0,0) },
		{ "cone.hard.xy",	10, 30, 0, 0,  NxVec3(1,1,1), NxVec3(1,1,0), 0,  NxVec3(2.1213f,2.1213f,0), NxVec3(0,0,0) },
		{ "cone.soft.xy",	10, 30, 50, 5, NxVec3(1,1,1), NxVec3(1,2,0), 0,  NxVec3(1.5f,3.0f,0), NxVec3(0,0,0) },
	};
	for( unsigned c=0; c<sizeof(Cases)/sizeof(Cases[0]); c++ )
	{
		const FUprightCase& C = Cases[c];
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxActor* Actor = MakeUpright( Scene, C.Limit1, C.Limit2, C.Spring, C.Damping, C.Inertia );
		if( C.StartDeg != 0.0f )
		{
			NxVec3 Axis = C.TiltAxis; Axis.normalize();
			NxQuat Q; Q.fromAngleAxis( C.StartDeg, Axis );
			Actor->setGlobalOrientationQuat( Q );
		}
		Actor->setAngularVelocity( C.W0 );
		for( int s=1; s<=60; s++ )
		{
			if( C.Torque.magnitudeSquared() > 0.0f )
			{
				Actor->addTorque( C.Torque );
			}
			Step( Scene );
			if( s % 3 == 0 )
			{
				printf( "upright.%s %d", C.Name, s );
				PrintQuat( Actor->getGlobalOrientationQuat() );
				PrintVec( Actor->getAngularVelocity() );
				printf( "\n" );
			}
		}
		GSdk->releaseScene( *Scene );
	}

	// A limit between two bodies that both move: a soft twist limit, the second body spun towards it.
	for( int c=0; c<2; c++ )
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxActor* First = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 2.0f, 2.0f, 2.0f ) );
		NxActor* Second = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 1.0f ), 5.0f, NxVec3( 1.0f, 1.0f, 1.0f ) );
		First->setMaxAngularVelocity( 100.0f );
		Second->setMaxAngularVelocity( 100.0f );
		NxD6JointDesc Desc;
		Desc.actor[0] = First;
		Desc.actor[1] = Second;
		Desc.setGlobalAnchor( NxVec3( 0.0f, 0.0f, 0.5f ) );
		Desc.setGlobalAxis( NxVec3( 0.0f, 0.0f, 1.0f ) );
		Desc.xMotion = Desc.yMotion = Desc.zMotion = NX_D6JOINT_MOTION_LOCKED;
		Desc.swing1Motion = Desc.swing2Motion = NX_D6JOINT_MOTION_LOCKED;
		Desc.twistMotion = NX_D6JOINT_MOTION_LIMITED;
		Desc.twistLimit.low.value = -20.0f * 3.14159265f / 180.0f;
		Desc.twistLimit.high.value = 20.0f * 3.14159265f / 180.0f;
		Desc.twistLimit.low.spring = Desc.twistLimit.high.spring = c ? 50.0f : 0.0f;
		Desc.twistLimit.low.damping = Desc.twistLimit.high.damping = c ? 5.0f : 0.0f;
		Scene->createJoint( Desc );
		Second->setAngularVelocity( NxVec3( 0.0f, 0.0f, 3.0f ) );
		for( int s=1; s<=60; s++ )
		{
			Step( Scene );
			if( s % 3 == 0 )
			{
				printf( "upright.pair.%s %d", c ? "soft" : "hard", s );
				PrintQuat( First->getGlobalOrientationQuat() );
				PrintQuat( Second->getGlobalOrientationQuat() );
				PrintVec( First->getAngularVelocity() );
				PrintVec( Second->getAngularVelocity() );
				printf( "\n" );
			}
		}
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Dominance: two bodies of different dominance groups held together by a joint, one of them pushed.
-----------------------------------------------------------------------------*/

static void CaseDominance()
{
	// groups of the first and the second body; the engine sets groups only and leaves the pair table as it comes
	static const int Groups[][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 15, 16 } };
	for( int Joint=0; Joint<2; Joint++ )
	{
		for( int g=0; g<4; g++ )
		{
			for( int Pushed=0; Pushed<2; Pushed++ )
			{
				NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
				NxActor* A = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ), NULL, NxVec3( 0.5f, 0.5f, 0.5f ), (NxDominanceGroup)Groups[g][0] );
				NxActor* B = MakeBody( Scene, NxVec3( 2.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ), NULL, NxVec3( 0.5f, 0.5f, 0.5f ), (NxDominanceGroup)Groups[g][1] );
				NxD6JointDesc Desc;
				Desc.actor[0] = A;
				Desc.actor[1] = B;
				Desc.localAnchor[0].set( 1.0f, 0.0f, 0.0f );
				Desc.localAnchor[1].set( -1.0f, 0.0f, 0.0f );
				Desc.yMotion = Desc.zMotion = NX_D6JOINT_MOTION_LOCKED;
				Desc.swing1Motion = Desc.swing2Motion = Desc.twistMotion = NX_D6JOINT_MOTION_LOCKED;
				if( Joint == 0 )
				{
					Desc.xMotion = NX_D6JOINT_MOTION_LOCKED;
				}
				else
				{
					// a spring between the two instead of a rigid hold
					Desc.xMotion = NX_D6JOINT_MOTION_FREE;
					Desc.xDrive.driveType = NX_D6JOINT_DRIVE_POSITION;
					Desc.xDrive.spring = 200.0f;
					Desc.xDrive.damping = 20.0f;
				}
				Scene->createJoint( Desc );
				( Pushed ? B : A )->addForce( NxVec3( 10.0f, 0.0f, 0.0f ), NX_VELOCITY_CHANGE );
				for( int s=1; s<=30; s++ )
				{
					Step( Scene );
					if( s <= 4 || s % 10 == 0 )
					{
						printf( "dominance.%s.g%d-%d.push%c %d %.5f %.5f\n", Joint == 0 ? "locked" : "spring", Groups[g][0], Groups[g][1], Pushed ? 'B' : 'A', s,
							A->getLinearVelocity().x, B->getLinearVelocity().x );
					}
				}
				GSdk->releaseScene( *Scene );
			}
		}
	}
	// contacts: a body of each group pushed into the other
	for( int g=0; g<3; g++ )
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxActor* A = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ), NULL, NxVec3( 0.5f, 0.5f, 0.5f ), (NxDominanceGroup)Groups[g][0] );
		NxActor* B = MakeBody( Scene, NxVec3( 1.5f, 0.0f, 0.0f ), 10.0f, NxVec3( 1.0f, 1.0f, 1.0f ), NULL, NxVec3( 0.5f, 0.5f, 0.5f ), (NxDominanceGroup)Groups[g][1] );
		A->setLinearVelocity( NxVec3( 4.0f, 0.0f, 0.0f ) );
		for( int s=1; s<=30; s++ )
		{
			Step( Scene );
			if( s % 5 == 0 )
			{
				printf( "dominance.contact.g%d-%d %d %.5f %.5f\n", Groups[g][0], Groups[g][1], s, A->getLinearVelocity().x, B->getLinearVelocity().x );
			}
		}
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Wheels: a body on four wheel shapes over a plane, settling on its suspension, then pushed sideways.
-----------------------------------------------------------------------------*/

static void RunWheel( const char* Name, NxU32 WheelFlags, NxReal Spring, NxReal Damper, NxReal Mass, bool bPush, bool bRaise = false )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );

	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = Spring;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].suspension.targetValue = 0.0f;
		Wheels[w].inverseWheelMass = 0.1f;
		Wheels[w].wheelFlags = WheelFlags;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * 1.4f, Mass * 1.7f, Mass * 0.35f );
	Body.angularDamping = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 1.2f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( !Actor )
	{
		fprintf( stderr, "no wheeled actor\n" );
		exit( 2 );
	}
	NxWheelShape* Wheel = NULL;
	for( NxU32 i=0; i<Actor->getNbShapes(); i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			Wheel = (NxWheelShape*)Shape;
			break;
		}
	}
	for( int s=1; s<=180; s++ )
	{
		if( bRaise && s > 120 && s <= 150 )
		{
			// a hover vehicle engaging: every wheel's travel grows step by step, and the body is thrust ahead
			for( NxU32 i=0; i<Actor->getNbShapes(); i++ )
			{
				NxShape* Shape = Actor->getShapes()[i];
				if( Shape->getType() == NX_SHAPE_WHEEL )
				{
					((NxWheelShape*)Shape)->setSuspensionTravel( 0.3f + 0.03f * (NxReal)(s - 120) );
				}
			}
			Actor->addForce( NxVec3( 0.0f, 0.0f, 8.0f * Mass ) );
		}
		if( bPush && s == 121 )
		{
			// settled: now sliding sideways and rolling forward at once
			Actor->setLinearVelocity( NxVec3( 3.0f, 0.0f, 6.0f ) );
		}
		Step( Scene );
		if( s <= 6 || s % 6 == 0 || ( s >= 12 && s <= 24 ) || ( ( bPush || bRaise ) && s > 120 && ( s <= 130 || s % 2 == 0 ) ) )
		{
			NxWheelContactData Contact;
			Contact.contactForce = 0.0f;
			Contact.contactPosition = 0.0f;
			Contact.lateralSlip = 0.0f;
			Contact.longitudalSlip = 0.0f;
			NxShape* Hit = Wheel ? Wheel->getContact( Contact ) : NULL;
			printf( "wheel.%s %d %.5f %.5f", Name, s, Actor->getGlobalPosition().y, Actor->getLinearVelocity().y );
			printf( " %d %.4f %.3f", Hit ? 1 : 0, Hit ? Contact.contactPosition : 0.0f, Hit ? Contact.contactForce : 0.0f );
			if( bPush )
			{
				printf( " %.5f %.5f %.4f %.4f", Actor->getLinearVelocity().x, Actor->getLinearVelocity().z, Hit ? Contact.lateralSlip : 0.0f, Hit ? Contact.longitudalSlip : 0.0f );
			}
			printf( "\n" );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseWheel()
{
	RunWheel( "plain.k4000.c300",		0,																	4000.0f,	300.0f,	400.0f, false );
	RunWheel( "unscaled.k4000.c300",	NX_WF_UNSCALED_SPRING_BEHAVIOR,										4000.0f,	300.0f,	400.0f, false );
	RunWheel( "engine.k4000.c300",		NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL,	4000.0f,	300.0f,	400.0f, false );
	// soft and springy, as a hover board's two wheels are: spring 200, damper 20
	RunWheel( "engine.k200.c20",		NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL,	200.0f,		20.0f,	20.0f, false );
	RunWheel( "engine.k200.c0",			NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL,	200.0f,		0.0f,	20.0f, false );
	RunWheel( "push.k4000.c300",		NX_WF_UNSCALED_SPRING_BEHAVIOR,										4000.0f,	300.0f,	400.0f, true );
	// too heavy for its springs: the body comes to rest on the ends of its suspensions
	RunWheel( "bottom.k200.c20",		NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL,	200.0f,		20.0f,	400.0f, false );
	RunWheel( "bottom.k4000.c300",		NX_WF_UNSCALED_SPRING_BEHAVIOR,										4000.0f,	300.0f,	3000.0f, false );
	RunWheel( "raise.k200.c20",			NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL,	200.0f,		20.0f,	20.0f, false, true );
	RunWheel( "raise.k4000.c300",		NX_WF_UNSCALED_SPRING_BEHAVIOR,										4000.0f,	300.0f,	400.0f, false, true );
	RunWheel( "push.clamped",			NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_CLAMPED_FRICTION,			4000.0f,	300.0f,	400.0f, true );
}

/*-----------------------------------------------------------------------------
	Tires: a body settled on four wheel shapes, then given a speed across and along its wheels, with or without
	motor and brake torques and steering. Three kinds of lines: the body's velocities, the first wheel's report
	(across without its sign: at a standstill that is the sign of nothing), and how much of the sideways speed
	each step leaves.
-----------------------------------------------------------------------------*/

struct FTireRun
{
	const char*	Name;
	NxReal		LatStiffness, LongStiffness;
	NxReal		SpeedAcross, SpeedAlong;
	NxReal		Motor, Brake, Steer;
	/** the centre of mass against the body's origin: -0.6146 puts it on the ground, where a tire's push turns nothing over */
	NxReal		ComY;
	int			Steps;
	/** with bTracks the wheels' spins are given, as a tank's are: one for the wheels of each side, set before every step */
	bool		bTracks;
	NxReal		SpinLeft, SpinRight;
	/** with Drop the body is not settled first: it starts that much higher and falls, its centre of mass ComZ ahead of the middle */
	NxReal		Drop, ComZ;
	/** how much the ground rises across and along the body per unit of length */
	NxReal		SlopeX, SlopeZ;
	/** a force straight down on the body in the measured steps: it sinks on its suspension */
	NxReal		Push;
	/** wheel flags on top of the others (the clamped friction model) */
	NxU32		Flags;
	/** the wheels' radius (0: 0.4) and one over their inertia (0: 1) */
	NxReal		Radius, InvMass;
};

static void RunTire( const FTireRun& Run )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( -Run.SlopeX, 1.0f, -Run.SlopeZ );
		Plane.normal.normalize();
		Plane.d = 0.0f;
		NxActorDesc Ground;
		Ground.shapes.pushBack( &Plane );
		Scene->createActor( Ground );
	}

	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.0f, 0.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = Run.Radius > 0.0f ? Run.Radius : 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = 4000.0f;
		Wheels[w].suspension.damper = 300.0f;
		Wheels[w].inverseWheelMass = Run.InvMass > 0.0f ? Run.InvMass : 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | ( Run.bTracks ? NX_WF_AXLE_SPEED_OVERRIDE : 0 ) | Run.Flags;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = Run.LatStiffness;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 1.0f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 0.01f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = Run.LongStiffness;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, 0.0f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 400.0f * 1.4f, 400.0f * 1.7f, 400.0f * 0.35f );
	Body.massLocalPose.t.set( 0.0f, Run.ComY, Run.ComZ );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.57f + Run.Drop + ( Run.Radius > 0.0f ? Run.Radius - 0.4f : 0.0f ), 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( !Actor )
	{
		fprintf( stderr, "no wheeled actor\n" );
		exit( 2 );
	}
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=0; s<240 && Run.Drop == 0.0f; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
	}
	Actor->setLinearVelocity( NxVec3( Run.SpeedAcross, 0.0f, Run.SpeedAlong ) );
	Actor->setAngularVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
	for( int w=0; w<Count; w++ )
	{
		All[w]->setMotorTorque( Run.Motor );
		All[w]->setBrakeTorque( Run.Brake );
		// (the wheels with the larger z are the front ones)
		if( All[w]->getLocalPosition().z > 0.0f )
		{
			All[w]->setSteerAngle( Run.Steer );
		}
	}
	NxReal Before = Run.SpeedAcross;
	for( int s=1; s<=Run.Steps; s++ )
	{
		for( int w=0; w<Count && Run.bTracks; w++ )
		{
			All[w]->setAxleSpeed( All[w]->getLocalPosition().x < 0.0f ? Run.SpinLeft : Run.SpinRight );
		}
		if( Run.Push != 0.0f )
		{
			Actor->addForce( NxVec3( 0.0f, -Run.Push, 0.0f ) );
		}
		Step( Scene );
		NxWheelContactData Contact;
		Contact.lateralSlip = Contact.longitudalSlip = Contact.lateralImpulse = Contact.longitudalImpulse = Contact.contactForce = 0.0f;
		NxShape* Hit = Count ? All[0]->getContact( Contact ) : NULL;
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "tire.%s.body %d %.5f %.5f %.5f %.5f %.5f\n", Run.Name, s, V.x, V.z, W.x, W.y, W.z );
		if( Run.Drop != 0.0f || Run.SlopeX != 0.0f || Run.SlopeZ != 0.0f )
		{
			const NxMat33 M = Actor->getGlobalOrientation();
			printf( "tire.%s.fall %d %.5f %.5f %.5f %.5f\n", Run.Name, s, Actor->getGlobalPosition().y, V.y, M.getColumn(2).y, M.getColumn(0).y );
		}
		printf( "tire.%s.wheel %d %d %.4f %.4f %.4f %.3f %.3f %.2f\n", Run.Name, s, Hit ? 1 : 0, Count ? All[0]->getAxleSpeed() : 0.0f,
			Hit ? ::fabsf(Contact.lateralSlip) : 0.0f, Hit ? Contact.longitudalSlip : 0.0f, Hit ? ::fabsf(Contact.lateralImpulse) : 0.0f, Hit ? Contact.longitudalImpulse : 0.0f, Hit ? Contact.contactForce : 0.0f );
		if( Run.SpeedAcross != 0.0f && s <= 7 )
		{
			printf( "tire.%s.left %d %.4f\n", Run.Name, s, ::fabsf(Before) > 0.002f * ::fabsf(Run.SpeedAcross) ? V.x / Before : 0.0f );
		}
		Before = V.x;
	}
	GSdk->releaseScene( *Scene );
}

static void CaseTire()
{
	static const FTireRun Runs[] =
	{
		//	name				across	along	sideways fwd	motor	brake	steer	com		steps
		{ "side.weak",			200,	200,	1.0f,	0.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "side.mid",			2000,	200,	1.0f,	0.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "side.strong",		20000,	200,	0.5f,	0.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "side.fast",			20000,	200,	3.0f,	0.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "roll.weak",			200,	200,	1.0f,	5.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "roll.mid",			2000,	200,	1.0f,	5.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "roll.strong",		20000,	200,	2.0f,	5.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "roll.strong.fast",	20000,	200,	1.0f,	20.0f,	0,		0,		0,		-0.6146f, 10 },
		// slow enough along that the tire holds in one step and lets go in the next
		{ "creep.mid",			2000,	200,	0.5f,	1.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "creep.6000",			6000,	200,	0.5f,	1.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "creep.strong",		20000,	200,	0.5f,	1.0f,	0,		0,		0,		-0.6146f, 10 },
		{ "creep.slower",		6000,	200,	0.5f,	0.4f,	0,		0,		0,		-0.6146f, 10 },
		{ "locked",				2000,	200,	0.0f,	1.0f,	0,		1.0e9f,	0,		-0.6146f, 10 },
		{ "locked.slow",		2000,	200,	0.0f,	0.2f,	0,		1.0e9f,	0,		-0.6146f, 10 },
		{ "locked.fast",		2000,	200,	0.0f,	5.0f,	0,		1.0e9f,	0,		-0.6146f, 10 },
		{ "locked.aslant",		2000,	2000,	1.0f,	1.0f,	0,		1.0e9f,	0,		-0.6146f, 10 },
		{ "motor.rest",			2000,	200,	0.0f,	0.0f,	20,		0,		0,		-0.6146f, 10 },
		{ "motor.rest.strong",	2000,	20000,	0.0f,	0.0f,	20,		0,		0,		-0.6146f, 10 },
		{ "motor.rolling",		2000,	200,	0.0f,	1.0f,	100,	0,		0,		-0.6146f, 10 },
		{ "brake.rolling",		2000,	200,	0.0f,	1.0f,	0,		50,		0,		-0.6146f, 10 },
		{ "brake.to.stop",		2000,	20000,	0.0f,	1.0f,	0,		200,	0,		-0.6146f, 14 },
		// the game's numbers (250 along, 20,000 across), the centre of mass where a car has it, a steered turn
		{ "car.turn",			20000,	250,	0.0f,	8.0f,	40,		0,		0.2f,	-0.25f,	  30 },
		{ "car.slide",			20000,	250,	4.0f,	8.0f,	0,		0,		0,		-0.25f,	  30 },
		{ "car.handbrake",		1000,	250,	2.0f,	8.0f,	0,		1.0e9f,	0.2f,	-0.25f,	  30 },
		// tracks: the spins given per side, as the engine drives a tank
		{ "track.pull",			20000,	250,	0.0f,	0.0f,	0,		0,		0,		-0.6146f, 12, true, 6.0f, 6.0f },
		{ "track.pull.strong",	20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.6146f, 12, true, 6.0f, 6.0f },
		{ "track.overrun",		20000,	250,	0.0f,	4.0f,	0,		0,		0,		-0.6146f, 12, true, 2.0f, 2.0f },
		{ "track.stopped",		20000,	250,	0.0f,	2.0f,	0,		0,		0,		-0.6146f, 12, true, 0.0f, 0.0f },
		{ "track.turn",			20000,	250,	0.0f,	2.0f,	0,		0,		0,		-0.6146f, 30, true, 8.0f, 2.0f },
		{ "track.spin",			20000,	250,	0.0f,	0.0f,	0,		0,		0,		-0.6146f, 30, true, 5.0f, -5.0f },
		{ "track.spin.weak",	1000,	250,	0.0f,	0.0f,	0,		0,		0,		-0.6146f, 30, true, 5.0f, -5.0f },
		{ "tank.turn",			20000,	250,	0.0f,	2.0f,	0,		0,		0,		-0.25f,	  40, true, 8.0f, 2.0f },
		{ "tank.spin",			20000,	250,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  40, true, 5.0f, -5.0f },
		// dropped onto its wheels, nose-heavy: free wheels, braked wheels, a tank's standing tracks
		{ "drop.free",			20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, false, 0, 0, 0.5f, 0.4f },
		{ "drop.braked",		20000,	20000,	0.0f,	0.0f,	0,		1.0e9f,	0,		-0.25f,	  60, false, 0, 0, 0.5f, 0.4f },
		{ "drop.tracks",		20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, true, 0, 0, 0.5f, 0.4f },
		{ "drop.tracks.weak",	200,	200,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, true, 0, 0, 0.5f, 0.4f },
		// dropped while moving sideways, and while rolling over to one side
		{ "drop.sideways",		20000,	20000,	0.3f,	0.0f,	0,		0,		0,		-0.25f,	  40, true, 0, 0, 0.5f, 0.0f },
		{ "drop.sideways.free",	20000,	20000,	0.3f,	0.0f,	0,		0,		0,		-0.25f,	  40, false, 0, 0, 0.5f, 0.0f },
		{ "drop.forward",		20000,	20000,	0.0f,	0.3f,	0,		0,		0,		-0.25f,	  40, true, 0, 0, 0.5f, 0.0f },
		// the same on ground that rises ahead and to one side; then standing and driving on such ground
		{ "slope.drop.free",	20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, false, 0, 0, 0.5f, 0.0f, 0.05f, 0.07f },
		{ "slope.drop.tracks",	20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, true, 0, 0, 0.5f, 0.0f, 0.05f, 0.07f },
		{ "slope.drop.across",	20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, true, 0, 0, 0.5f, 0.0f, 0.07f, 0.0f },
		{ "slope.drop.along",	20000,	20000,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, true, 0, 0, 0.5f, 0.0f, 0.0f, 0.07f },
		{ "slope.drop.weak",	200,	200,	0.0f,	0.0f,	0,		0,		0,		-0.25f,	  60, true, 0, 0, 0.5f, 0.0f, 0.05f, 0.07f },
		// standing on a slope with the wheels held, then pressed down: the body sinks on its suspension
		{ "slope.stand",		20000,	20000,	0.0f,	0.0f,	0,		1.0e9f,	0,		-0.25f,	  30, false, 0, 0, 0, 0, 0.0f, 0.1f, 0 },
		{ "slope.press.along",	20000,	20000,	0.0f,	0.0f,	0,		1.0e9f,	0,		-0.25f,	  30, false, 0, 0, 0, 0, 0.0f, 0.1f, 4000.0f },
		{ "slope.press.across",	20000,	20000,	0.0f,	0.0f,	0,		1.0e9f,	0,		-0.25f,	  30, false, 0, 0, 0, 0, 0.1f, 0.0f, 4000.0f },
		{ "slope.press.weak",	200,	200,	0.0f,	0.0f,	0,		1.0e9f,	0,		-0.25f,	  30, false, 0, 0, 0, 0, 0.0f, 0.1f, 4000.0f },
		{ "flat.press",			20000,	20000,	0.0f,	0.0f,	0,		1.0e9f,	0,		-0.25f,	  30, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f },
		// pressed down until the suspension is at its end (a Leviathan stands so: its springs carry a hundredth of
		// it), then driven, rolling, braked, sliding
		{ "bottom.motor",		20000,	12000,	0.0f,	0.0f,	20,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f },
		{ "bottom.motor.hard",	20000,	12000,	0.0f,	0.0f,	150,	0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f },
		{ "bottom.roll",		20000,	12000,	0.0f,	3.0f,	0,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f },
		{ "bottom.brake",		20000,	12000,	0.0f,	3.0f,	0,		8,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f },
		{ "bottom.side",		20000,	12000,	1.0f,	3.0f,	0,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f },
		{ "bottom.heavy.motor",	20000,	12000,	0.0f,	0.0f,	20,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 12000.0f },
		{ "bottom.heavy.roll",	20000,	12000,	0.0f,	3.0f,	0,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 12000.0f },
		// large wheels and small torques (a Leviathan's wheels are 1.8 and 2 across, its motor gives 0.5 to 2.5)
		{ "big.motor",			20000,	12000,	0.0f,	0.0f,	2,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0, 1.8f },
		{ "big.motor.pressed",	20000,	12000,	0.0f,	0.0f,	2,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 4000.0f, 0, 1.8f },
		{ "big.motor.strong",	20000,	12000,	0.0f,	0.0f,	20,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0, 1.8f },
		{ "big.roll",			20000,	12000,	0.0f,	6.0f,	0,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0, 1.8f },
		{ "big.brake",			20000,	12000,	0.0f,	6.0f,	0,		8,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0, 1.8f },
		{ "big.motor.rolling",	20000,	12000,	0.0f,	3.0f,	2.5f,	0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0, 1.8f },
		{ "big.light.motor",	20000,	12000,	0.0f,	0.0f,	2,		0,		0,		-0.25f,	  40, false, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0, 1.8f, 5.0f },
		{ "small.motor.weak",	20000,	12000,	0.0f,	0.0f,	2,		0,		0,		-0.25f,	  40 },
		// a hover vehicle's wheels: no stiffness at all (the engine gives 0 for both while such a vehicle is driven)
		{ "hover.slide",		0,		0,		3.0f,	0.0f,	0,		0,		0,		-0.25f,	  40 },
		{ "hover.slide.rolling",0,		0,		3.0f,	8.0f,	0,		0,		0,		-0.25f,	  40 },
		{ "hover.braked",		0,		0,		0.0f,	3.0f,	0,		8,		0,		-0.25f,	  40 },
		{ "hover.across.only",	20000,	0,		3.0f,	3.0f,	0,		8,		0,		-0.25f,	  40 },
		{ "hover.along.only",	0,		12000,	3.0f,	3.0f,	0,		8,		0,		-0.25f,	  40 },
		// the clamped friction model (a car's: Scorpion, Hellbender)
		{ "clamp.side",			20000,	250,	1.0f,	0.0f,	0,		0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.side.slow",	20000,	250,	0.1f,	0.0f,	0,		0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.roll",			20000,	250,	2.0f,	5.0f,	0,		0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.roll.small",	20000,	250,	0.2f,	5.0f,	0,		0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.locked",		20000,	250,	0.0f,	2.0f,	0,		1.0e9f,	0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.locked.slow",	20000,	250,	0.0f,	0.2f,	0,		1.0e9f,	0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.motor.rest",	20000,	250,	0.0f,	0.0f,	20,		0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.motor.hard",	20000,	250,	0.0f,	0.0f,	150,	0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.motor.roll",	20000,	250,	0.0f,	2.0f,	100,	0,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.brake",		20000,	250,	0.0f,	2.0f,	0,		50,		0,		-0.6146f, 12, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.car.turn",		20000,	250,	0.0f,	8.0f,	40,		0,		0.2f,	-0.25f,	  30, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
		{ "clamp.car.slide",	20000,	250,	2.0f,	8.0f,	0,		0,		0,		-0.25f,	  30, false, 0, 0, 0, 0, 0, 0, 0, NX_WF_CLAMPED_FRICTION },
	};
	for( size_t i=0; i<sizeof(Runs)/sizeof(Runs[0]); i++ )
	{
		RunTire( Runs[i] );
	}
}

/*-----------------------------------------------------------------------------
	Contacts: a box dropped on a plane and a box sliding over it.
-----------------------------------------------------------------------------*/

static void CaseContact()
{
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
		MakeGround( Scene );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 3.0f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
		for( int s=1; s<=120; s++ )
		{
			Step( Scene );
			if( s % 6 == 0 )
			{
				printf( "contact.drop %d %.4f %.4f\n", s, Actor->getGlobalPosition().y, Actor->getLinearVelocity().y );
			}
		}
		GSdk->releaseScene( *Scene );
	}
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
		MakeGround( Scene );
		NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 0.5f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
		Actor->setLinearVelocity( NxVec3( 5.0f, 0.0f, 0.0f ) );
		for( int s=1; s<=120; s++ )
		{
			Step( Scene );
			if( s % 6 == 0 )
			{
				printf( "contact.slide %d %.4f %.4f\n", s, Actor->getGlobalPosition().x, Actor->getLinearVelocity().x );
			}
		}
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	Rubbing: a body sliding over the ground with materials as the engine makes them (static and dynamic friction
	equal, the two shapes' multiplied). How fast it slows on one face, on two feet, on a ball that cannot roll,
	sliding askew, and whether a push below what the friction holds moves it.
-----------------------------------------------------------------------------*/

static void RunRub( const char* Name, int Kind, NxReal Friction, const NxVec3& Speed, NxReal Push )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	NxMaterialDesc MatDesc;
	MatDesc.dynamicFriction = MatDesc.staticFriction = Friction;
	MatDesc.restitution = 0.0f;
	MatDesc.frictionCombineMode = NX_CM_MULTIPLY;
	MatDesc.restitutionCombineMode = NX_CM_MAX;
	NxMaterial* Material = Scene->createMaterial( MatDesc );
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Plane.d = 0.0f;
		Plane.materialIndex = Material->getMaterialIndex();
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		Scene->createActor( Desc );
	}
	NxBoxShapeDesc Box, Foot[2];
	NxSphereShapeDesc Ball, Balls[3];
	NxActorDesc Desc;
	NxReal Height = 0.25f;
	if( Kind == 0 )
	{
		Box.dimensions.set( 0.5f, 0.25f, 1.0f );
		Box.materialIndex = Material->getMaterialIndex();
		Desc.shapes.pushBack( &Box );
	}
	else if( Kind == 1 )
	{
		for( int f=0; f<2; f++ )
		{
			Foot[f].dimensions.set( 0.5f, 0.25f, 0.2f );
			Foot[f].localPose.t.set( 0.0f, 0.0f, f ? 0.8f : -0.8f );
			Foot[f].materialIndex = Material->getMaterialIndex();
			Desc.shapes.pushBack( &Foot[f] );
		}
	}
	else if( Kind == 2 )
	{
		Ball.radius = 0.25f;
		Ball.materialIndex = Material->getMaterialIndex();
		Desc.shapes.pushBack( &Ball );
	}
	else if( Kind == 3 )
	{
		// (two feet that stand on an edge each: boxes turned an eighth about the way the body slides)
		for( int f=0; f<2; f++ )
		{
			Foot[f].dimensions.set( 0.2f, 0.2f, 0.5f );
			Foot[f].localPose.t.set( f ? 0.6f : -0.6f, 0.0f, 0.0f );
			Foot[f].localPose.M.rotZ( NxPi * 0.25f );
			Foot[f].materialIndex = Material->getMaterialIndex();
			Desc.shapes.pushBack( &Foot[f] );
		}
		Height = 0.2f * 1.41421f;
	}
	else
	{
		// (three balls as feet)
		for( int f=( Kind == 7 ? 2 : 0 ); f<( Kind == 6 ? 2 : 3 ); f++ )
		{
			Balls[f].radius = 0.25f;
			Balls[f].localPose.t.set( f == 0 ? 0.0f : ( f == 1 ? -0.6f : 0.6f ), 0.0f, f == 0 ? 0.8f : -0.6f );
			Balls[f].materialIndex = Material->getMaterialIndex();
			Desc.shapes.pushBack( &Balls[f] );
		}
	}
	NxBodyDesc Body;
	Body.mass = 10.0f;
	// (a ball that cannot roll: it would not rub otherwise)
	Body.massSpaceInertia = ( Kind == 2 || Kind >= 5 ) ? NxVec3( 1.0e6f, 1.0e6f, 1.0e6f ) : NxVec3( 4.0f, 4.5f, 1.2f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Height, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=0; s<60; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	Actor->setLinearVelocity( Speed );
	for( int s=1; s<=40; s++ )
	{
		if( Push != 0.0f )
		{
			Actor->addForce( NxVec3( 0.0f, 0.0f, Push ) );
		}
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "rub.%s %d %.4f %.4f %.4f %.4f\n", Name, s, V.z, V.x, W.x, W.y );
		// (how high it rides and how far it has tipped forward)
		printf( "rub.%s.pose %d %.4f %.4f %.4f\n", Name, s, Actor->getGlobalPosition().y, Actor->getGlobalOrientation().getColumn(2).y, V.y );
	}
	GSdk->releaseScene( *Scene );
}

/**
 * The law of a box sliding on its face, one line per box: at the eighth step of a slide begun at 5, the speed lost
 * in the step, the box's vertical speed, its turn about the axis across its way, how far it has tipped, and how
 * high it rides: by its height, its length, the friction and its solver's iterations.
 */
static void RubLaw( const char* Name, NxReal Half, NxReal Length, NxReal Friction, NxU32 Iterations, NxReal Mass, int Ground = 0, bool bHull = false )
{
	const NxReal StepLength = 1.0f / 60.0f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 1 );
	NxMaterialDesc MatDesc;
	MatDesc.dynamicFriction = MatDesc.staticFriction = Friction;
	MatDesc.restitution = 0.0f;
	MatDesc.frictionCombineMode = NX_CM_MULTIPLY;
	NxMaterial* Material = Scene->createMaterial( MatDesc );
	MakeRubGround( Scene, Ground, Material, Friction );
	NxBoxShapeDesc Box;
	NxConvexShapeDesc HullShape;
	Box.dimensions.set( 0.5f, Half, Length );
	Box.materialIndex = Material->getMaterialIndex();
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * ( Half * Half + Length * Length ) / 3.0f, Mass * ( 0.25f + Length * Length ) / 3.0f, Mass * ( 0.25f + Half * Half ) / 3.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	if( bHull )
	{
		// (the same box as a cooked hull, as a vehicle's collision is)
		NxVec3 Corners[8];
		for( int c=0; c<8; c++ )
		{
			Corners[c].set( ( c & 1 ) ? Box.dimensions.x : -Box.dimensions.x, ( c & 2 ) ? Box.dimensions.y : -Box.dimensions.y, ( c & 4 ) ? Box.dimensions.z : -Box.dimensions.z );
		}
		HullShape.meshData = CookHull( Corners, 8 );
		HullShape.materialIndex = Material->getMaterialIndex();
		Desc.shapes.pushBack( &HullShape );
	}
	else
	{
		Desc.shapes.pushBack( &Box );
	}
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Half, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=0; s<60; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, 5.0f ) );
	NxReal Before = 5.0f;
	for( int s=1; s<=8; s++ )
	{
		Before = Actor->getLinearVelocity().z;
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
	printf( "rublaw.%s 8 %.5f %.5f %.5f %.5f %.5f\n", Name, Before - V.z, V.y, W.x, Actor->getGlobalOrientation().getColumn(2).y, Actor->getGlobalPosition().y - Half );
	GSdk->releaseScene( *Scene );
}

/**
 * A box let down tipped onto the ground, with and without friction: how its pose comes back level step by step
 * against the velocities the library reports (whether the velocity reported is the one the pose moves with).
 */
static void RubTip( const char* Name, NxReal Tip, NxReal Friction, NxReal Sink, int Ground = 0, bool bHull = false )
{
	const NxReal StepLength = 1.0f / 60.0f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 1 );
	NxMaterialDesc MatDesc;
	MatDesc.dynamicFriction = MatDesc.staticFriction = Friction;
	MatDesc.restitution = 0.0f;
	MatDesc.frictionCombineMode = NX_CM_MULTIPLY;
	NxMaterial* Material = Scene->createMaterial( MatDesc );
	MakeRubGround( Scene, Ground, Material, Friction );
	NxBoxShapeDesc Box;
	NxConvexShapeDesc HullShape;
	Box.dimensions.set( 0.5f, 0.25f, 1.0f );
	Box.materialIndex = Material->getMaterialIndex();
	NxBodyDesc Body;
	Body.mass = 10.0f;
	Body.massSpaceInertia.set( 10.0f * ( 0.0625f + 1.0f ) / 3.0f, 10.0f * 1.25f / 3.0f, 10.0f * 0.3125f / 3.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	if( bHull )
	{
		// (the same box as a cooked hull, as a vehicle's collision is)
		NxVec3 Corners[8];
		for( int c=0; c<8; c++ )
		{
			Corners[c].set( ( c & 1 ) ? Box.dimensions.x : -Box.dimensions.x, ( c & 2 ) ? Box.dimensions.y : -Box.dimensions.y, ( c & 4 ) ? Box.dimensions.z : -Box.dimensions.z );
		}
		HullShape.meshData = CookHull( Corners, 8 );
		HullShape.materialIndex = Material->getMaterialIndex();
		Desc.shapes.pushBack( &HullShape );
	}
	else
	{
		Desc.shapes.pushBack( &Box );
	}
	Desc.body = &Body;
	Desc.density = 0.0f;
	// (tipped about the axis across, the front corner Sink below the rest depth, the rear one above it)
	Desc.globalPose.M.rotX( Tip );
	Desc.globalPose.t.set( 0.0f, 0.25f - 0.05f - Sink, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=1; s<=12; s++ )
	{
		const NxReal TiltBefore = Actor->getGlobalOrientation().getColumn(2).y, YBefore = Actor->getGlobalPosition().y;
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		const NxReal Tilt = Actor->getGlobalOrientation().getColumn(2).y, Y = Actor->getGlobalPosition().y;
		// (what the pose did in the step, as speeds, beside what is reported)
		printf( "rubtip.%s %d %.5f %.5f %.5f %.5f %.5f %.5f\n", Name, s, Y, Tilt, V.y, ( Y - YBefore ) / StepLength, W.x, ( Tilt - TiltBefore ) / StepLength );
	}
	GSdk->releaseScene( *Scene );
}

/**
 * Friction at one point: a ball that can spin, sliding (and spinning) on the ground. From one step's change of its
 * speed and spin the friction impulse is read off whole: along and across, against the limit friction times load.
 * Line per step: the speed along x and z, the spin about x and z, and the height.
 */
static void RubPoint( const char* Name, NxReal Friction, const NxVec3& Speed, const NxVec3& Spin, NxReal Radius, NxU32 Iterations )
{
	const NxReal StepLength = 1.0f / 60.0f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 1 );
	NxMaterialDesc MatDesc;
	MatDesc.dynamicFriction = MatDesc.staticFriction = Friction;
	MatDesc.restitution = 0.0f;
	MatDesc.frictionCombineMode = NX_CM_MULTIPLY;
	NxMaterial* Material = Scene->createMaterial( MatDesc );
	NxPlaneShapeDesc Plane;
	Plane.normal.set( 0.0f, 1.0f, 0.0f );
	Plane.materialIndex = Material->getMaterialIndex();
	NxActorDesc GroundDesc;
	GroundDesc.shapes.pushBack( &Plane );
	Scene->createActor( GroundDesc );
	NxSphereShapeDesc Ball;
	Ball.radius = Radius;
	Ball.materialIndex = Material->getMaterialIndex();
	NxBodyDesc Body;
	Body.mass = 10.0f;
	const NxReal I = 0.4f * 10.0f * Radius * Radius;
	Body.massSpaceInertia.set( I, I, I );
	Body.angularDamping = 0.0f;
	Body.maxAngularVelocity = 1000.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Ball );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Radius - 0.05f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=0; s<30; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	Actor->setLinearVelocity( Speed );
	Actor->setAngularVelocity( Spin );
	for( int s=1; s<=12; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "rubpoint.%s %d %.5f %.5f %.5f %.5f %.5f\n", Name, s, V.x, V.z, W.x, W.z, Actor->getGlobalPosition().y );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseRub()
{
	//			name				friction	speed							spin							radius	iterations
	RubPoint( "slide",				0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	8 );
	RubPoint( "slide.askew",		0.7f,		NxVec3( 3.0f, 0.0f, 4.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	8 );
	RubPoint( "slide.diagonal",		0.7f,		NxVec3( 3.5355f, 0.0f, 3.5355f ),	NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	8 );
	RubPoint( "slide.x",			0.7f,		NxVec3( 5.0f, 0.0f, 0.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	8 );
	RubPoint( "slide.slow",			0.7f,		NxVec3( 0.0f, 0.0f, 0.5f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	8 );
	RubPoint( "slide.slippery",		0.3f,		NxVec3( 0.0f, 0.0f, 5.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	8 );
	RubPoint( "slide.iter1",		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	1 );
	RubPoint( "slide.iter4",		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.5f,	4 );
	RubPoint( "spin",				0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		NxVec3( 20.0f, 0.0f, 0.0f ),	0.5f,	8 );
	RubPoint( "spin.askew",			0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		NxVec3( 12.0f, 0.0f, 16.0f ),	0.5f,	8 );
	RubPoint( "roll",				0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		NxVec3( 10.0f, 0.0f, 0.0f ),	0.5f,	8 );
	RubPoint( "small",				0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ),		0.2f,	8 );

	//		name			tip			friction	sink
	RubTip( "level.deep",	0.0f,		0.0f,		0.01f );
	RubTip( "tipped",		0.01f,		0.0f,		0.0f );
	RubTip( "tipped.rough",	0.01f,		0.7f,		0.0f );
	RubTip( "tipped.more",	0.03f,		0.0f,		0.0f );
	// (on each kind of static ground the engine makes, and as a hull: 1 terrain, 2 a mesh, 3 a box, 4 a hull)
	static const char* Grounds[] = { "plane", "terrain", "mesh", "box", "hull" };
	for( int g=1; g<5; g++ )
	{
		for( int h=0; h<2; h++ )
		{
			char Name[64];
			sprintf( Name, "%s%s.level.deep", Grounds[g], h ? ".hull" : "" );
			RubTip( Name, 0.0f, 0.0f, 0.01f, g, h != 0 );
			sprintf( Name, "%s%s.tipped", Grounds[g], h ? ".hull" : "" );
			RubTip( Name, 0.01f, 0.0f, 0.0f, g, h != 0 );
			sprintf( Name, "%s%s.tipped.rough", Grounds[g], h ? ".hull" : "" );
			RubTip( Name, 0.01f, 0.7f, 0.0f, g, h != 0 );
			sprintf( Name, "%s%s.base", Grounds[g], h ? ".hull" : "" );
			RubLaw( Name, 0.25f, 1.0f, 0.7f, 8, 10.0f, g, h != 0 );
			sprintf( Name, "%s%s.short", Grounds[g], h ? ".hull" : "" );
			RubLaw( Name, 0.25f, 0.5f, 0.7f, 8, 10.0f, g, h != 0 );
			sprintf( Name, "%s%s.slippery", Grounds[g], h ? ".hull" : "" );
			RubLaw( Name, 0.25f, 1.0f, 0.3f, 8, 10.0f, g, h != 0 );
		}
	}
	RubLaw( "hull.base.onplane",	0.25f,	1.0f,	0.7f,	8,	10.0f,	0,	true );

	//		name				half	length	friction	iterations	mass
	RubLaw( "base",				0.25f,	1.0f,	0.7f,		8,			10.0f );
	RubLaw( "low",				0.1f,	1.0f,	0.7f,		8,			10.0f );
	RubLaw( "tall",				0.5f,	1.0f,	0.7f,		8,			10.0f );
	RubLaw( "taller",			1.0f,	1.0f,	0.7f,		8,			10.0f );
	RubLaw( "short",			0.25f,	0.5f,	0.7f,		8,			10.0f );
	RubLaw( "long",				0.25f,	2.0f,	0.7f,		8,			10.0f );
	RubLaw( "slippery",			0.25f,	1.0f,	0.3f,		8,			10.0f );
	RubLaw( "rough",			0.25f,	1.0f,	1.0f,		8,			10.0f );
	RubLaw( "iter4",			0.25f,	1.0f,	0.7f,		4,			10.0f );
	RubLaw( "iter16",			0.25f,	1.0f,	0.7f,		16,			10.0f );
	RubLaw( "iter1",			0.25f,	1.0f,	0.7f,		1,			10.0f );
	RubLaw( "heavy",			0.25f,	1.0f,	0.7f,		8,			100.0f );

	//		name				kind	friction	speed							push
	RunRub( "face",				0,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "face.slippery",	0,		0.3f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "face.rough",		0,		1.0f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "face.askew",		0,		0.7f,		NxVec3( 3.0f, 0.0f, 4.0f ),		0.0f );
	RunRub( "feet",				1,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "feet.across",		1,		0.7f,		NxVec3( 5.0f, 0.0f, 0.0f ),		0.0f );
	RunRub( "ball",				2,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "edges",			3,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "edges.across",		3,		0.7f,		NxVec3( 5.0f, 0.0f, 0.0f ),		0.0f );
	RunRub( "balls",			4,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	// (three balls and two on a body that cannot turn)
	RunRub( "balls.stiff",		5,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	RunRub( "balls.two",		6,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	// (and one ball away from the body's middle)
	RunRub( "ball.aside",		7,		0.7f,		NxVec3( 0.0f, 0.0f, 5.0f ),		0.0f );
	// (the weight is 208: the friction holds 102 of a push at 0.7, 18.7 at 0.3)
	RunRub( "face.held",		0,		0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		80.0f );
	RunRub( "face.pushed",		0,		0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		150.0f );
	RunRub( "feet.pushed",		1,		0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		150.0f );
	RunRub( "ball.pushed",		2,		0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		150.0f );
	RunRub( "ball.pushed.hard",	2,		0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		400.0f );
	RunRub( "face.pushed.hard",	0,		0.7f,		NxVec3( 0.0f, 0.0f, 0.0f ),		400.0f );
	RunRub( "ball.pushed.moving",2,		0.7f,		NxVec3( 0.0f, 0.0f, 1.0f ),		150.0f );
}

/*-----------------------------------------------------------------------------
	What a contact report says (the engine turns it into the impact a game hears and acts on: UnNovodexSupport.cpp
	reads the pair's order, its summed normal and friction forces and its points). A box dropped on the ground and
	left, sliding on it, a box dropped on another, a box sliding into a wall at an angle.
-----------------------------------------------------------------------------*/

struct FReportProbe : public NxUserContactReport
{
	NxActor*	Watched;
	int			Calls;
	NxU32		Events;
	int			Order;
	NxVec3		Normal, Friction;
	int			Points, ShapeOrder;
	NxReal		PointForces, Depth;
	NxVec3		PatchNormal;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		Calls++;
		Events |= InEvents;
		Order = Pair.actors[0] == Watched ? 0 : ( Pair.actors[1] == Watched ? 1 : 2 );
		Normal = Pair.sumNormalForce;
		Friction = Pair.sumFrictionForce;
		Points = 0;
		PointForces = 0.0f;
		Depth = 0.0f;
		ShapeOrder = -1;
		PatchNormal.zero();
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
		{
			if( ShapeOrder < 0 )
			{
				ShapeOrder = &It.getShape( 0 )->getActor() == Watched ? 0 : 1;
			}
			while( It.goNextPatch() )
			{
				if( PatchNormal.isZero() )
				{
					PatchNormal = It.getPatchNormal();
				}
				while( It.goNextPoint() )
				{
					Points++;
					PointForces += It.getPointNormalForce();
					Depth = NxMath::min( Depth, It.getSeparation() );
				}
			}
		}
	}
};
static FReportProbe GReport;

static void RunReport( const char* Name, int Kind )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setStaticFriction( 0.5f );
	Default->setDynamicFriction( 0.5f );
	Default->setRestitution( 0.0f );
	NxActor* Box = NULL;
	if( Kind >= 4 )
	{
		// (the box made before what it lands on: the ground, or a box on the ground)
		Box = MakeBody( Scene, NxVec3( 0.0f, Kind == 4 ? 1.5f : 1.8f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
	}
	MakeGround( Scene );
	NxActor* Other = Scene->getActors()[Kind >= 4 ? 1 : 0];
	if( Kind == 5 )
	{
		Other = MakeBody( Scene, NxVec3( 0.2f, 0.5f, 0.1f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
	}
	if( Kind >= 4 )
	{
	}
	else if( Kind == 2 )
	{
		// (a box resting on the ground, another dropped on it: the report is of the two boxes)
		Other = MakeBody( Scene, NxVec3( 0.0f, 0.5f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
		Box = MakeBody( Scene, NxVec3( 0.2f, 1.8f, 0.1f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
	}
	else if( Kind == 3 )
	{
		// (a wall across the box's way, turned 30 degrees)
		NxBoxShapeDesc Wall;
		Wall.dimensions.set( 0.5f, 2.0f, 6.0f );
		NxActorDesc WallDesc;
		WallDesc.shapes.pushBack( &Wall );
		WallDesc.globalPose.t.set( 3.0f, 2.0f, 0.0f );
		WallDesc.globalPose.M.rotY( 0.5236f );
		Other = Scene->createActor( WallDesc );
		Box = MakeBody( Scene, NxVec3( 0.0f, 0.5f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
		Box->setLinearVelocity( NxVec3( 6.0f, 0.0f, 0.0f ) );
	}
	else
	{
		Box = MakeBody( Scene, NxVec3( 0.0f, Kind == 0 ? 1.5f : 0.5f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
		if( Kind == 1 )
		{
			Box->setLinearVelocity( NxVec3( 5.0f, 0.0f, 0.0f ) );
		}
	}
	GReport.Watched = Box;
	Scene->setUserContactReport( &GReport );
	Scene->setActorPairFlags( *Box, *Other, NX_NOTIFY_FORCES | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	for( int s=1; s<=40; s++ )
	{
		GReport.Calls = 0;
		GReport.Events = 0;
		GReport.Order = -1;
		GReport.Normal.zero();
		GReport.Friction.zero();
		GReport.Points = 0;
		GReport.PointForces = GReport.Depth = 0.0f;
		GReport.ShapeOrder = -1;
		GReport.PatchNormal.zero();
		Step( Scene );
		printf( "report.%s.event %d %d %u %d %d %d\n", Name, s, GReport.Calls, GReport.Events, GReport.Order, GReport.ShapeOrder, GReport.Points );
		printf( "report.%s.patch %d %.4f %.4f %.4f %.4f\n", Name, s, GReport.PatchNormal.x, GReport.PatchNormal.y, GReport.PatchNormal.z, GReport.Depth );
		printf( "report.%s.force %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", Name, s, GReport.Normal.x, GReport.Normal.y, GReport.Normal.z,
			GReport.Friction.x, GReport.Friction.y, GReport.Friction.z, GReport.PointForces );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseReport()
{
	RunReport( "drop", 0 );
	RunReport( "slide", 1 );
	RunReport( "stack", 2 );
	RunReport( "wall", 3 );
	RunReport( "drop.first", 4 );
	RunReport( "stack.first", 5 );
}

/*-----------------------------------------------------------------------------
	Strikes: a box sliding over the ground into a wall at an angle, as a vehicle's hull meets a building. What it
	keeps of its speed and what spin it comes away with, for materials as the engine makes them.
-----------------------------------------------------------------------------*/

static void RunStrike( const char* Name, NxReal Yaw, NxReal Speed, NxReal Friction, NxReal Restitution, bool bOnGround )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, bOnGround ? -9.81f : 0.0f, 0.0f ) );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setDynamicFriction( Friction );
	Default->setStaticFriction( Friction );
	Default->setRestitution( Restitution );
	MakeGround( Scene );
	{
		NxBoxShapeDesc Wall;
		Wall.dimensions.set( 8.0f, 3.0f, 0.5f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Wall );
		Desc.globalPose.t.set( 0.0f, 3.0f, 5.0f );
		Scene->createActor( Desc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.5f, 2.0f );
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 560.0f, 680.0f, 170.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, bOnGround ? 0.5f : 1.5f, 0.0f );
	Desc.globalPose.M.rotY( Yaw );
	NxActor* Actor = Scene->createActor( Desc );
	if( !Actor )
	{
		fprintf( stderr, "no actor\n" );
		exit( 2 );
	}
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, Speed ) );
	for( int s=1; s<=60; s++ )
	{
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "strike.%s %d %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, P.x, P.z, V.x, V.z, W.y, Actor->getGlobalOrientation().getColumn(2).x );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseStrike()
{
	//          name                  yaw     speed  friction restitution on the ground
	RunStrike( "free.smooth",		0.5f,	8.0f,	0.0f,	0.0f,	false );
	RunStrike( "free.rough",		0.5f,	8.0f,	0.7f,	0.0f,	false );
	RunStrike( "free.bouncy",		0.5f,	8.0f,	0.7f,	0.3f,	false );
	RunStrike( "free.shallow",		0.15f,	8.0f,	0.7f,	0.3f,	false );
	RunStrike( "ground.smooth",		0.5f,	8.0f,	0.0f,	0.0f,	true );
	RunStrike( "ground.rough",		0.5f,	8.0f,	0.7f,	0.0f,	true );
	RunStrike( "ground.bouncy",		0.5f,	8.0f,	0.7f,	0.3f,	true );
	RunStrike( "ground.slow",		0.5f,	2.0f,	0.7f,	0.3f,	true );
	RunStrike( "ground.headon",		0.0f,	8.0f,	0.7f,	0.3f,	true );
}

/*-----------------------------------------------------------------------------
	A kick: a light body (a life ring of vCTF-Stranded, 0.53 by its mass and inertia: a box, or a disc of sixteen
	sides) stands on edge on the ground with its face against a wall, falls asleep there, and is given an impulse
	into the wall, upwards and sideways, as an explosion's radial push gives it (stranded.txt). Printed each step
	for ten: where it is and how fast it goes and turns, and whether it sleeps.
-----------------------------------------------------------------------------*/

#ifdef PHYSCALL_REAL
#define COOKING(Call)	NxGetCookingLib(NX_PHYSICS_SDK_VERSION)->Call
#else
#define COOKING(Call)	Call
#endif

static NxConvexMesh* CookHull( const NxVec3* Points, int NumPoints );

static void RunKick( const char* Name, bool bDisc, NxReal Restitution, NxReal Speed )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ) );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setDynamicFriction( 0.7f );
	Default->setStaticFriction( 0.7f );
	Default->setRestitution( Restitution );
	MakeGround( Scene );
	{
		NxBoxShapeDesc Wall;
		Wall.dimensions.set( 8.0f, 3.0f, 0.5f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Wall );
		Desc.globalPose.t.set( 0.0f, 3.0f, 0.5f );
		Scene->createActor( Desc );
	}
	// (the face against the wall's side at z = 0, the rim on the ground; the disc's axis along z)
	const NxReal Radius = 0.66f, Half = 0.16f, Skin = 0.025f;
	NxBodyDesc Body;
	Body.mass = 0.53f;
	Body.massSpaceInertia.set( 0.0619f, 0.0619f, 0.115f );
	Body.angularDamping = 0.0f;
	NxActorDesc Desc;
	NxBoxShapeDesc Box;
	NxConvexShapeDesc Disc;
	if( bDisc )
	{
		NxVec3 Points[32];
		for( int i=0; i<16; i++ )
		{
			const NxReal A = 2.0f * NxPi * i / 16.0f;
			Points[i].set( Radius * SetupCos( A ), Radius * SetupSin( A ), -Half );
			Points[16 + i].set( Radius * SetupCos( A ), Radius * SetupSin( A ), Half );
		}
		Disc.meshData = CookHull( Points, 32 );
		Desc.shapes.pushBack( &Disc );
	}
	else
	{
		Box.dimensions.set( Radius, Radius, Half );
		Desc.shapes.pushBack( &Box );
	}
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Radius + Skin, -Half - Skin );
	NxActor* Actor = Scene->createActor( Desc );
	if( !Actor )
	{
		fprintf( stderr, "no actor\n" );
		exit( 2 );
	}
	// (leaning a little into the wall, it comes to rest against it)
	Actor->setAngularVelocity( NxVec3( 0.3f, 0.0f, 0.0f ) );
	int Settle = 0;
	for( ; Settle<600 && !Actor->isSleeping(); Settle++ )
	{
		Step( Scene );
	}
	printf( "kick.%s 0 %d", Name, Settle );
	PrintVec( Actor->getGlobalPosition() );
	printf( "\n" );
	const NxVec3 Push = NxVec3( 0.62f, 0.34f, 0.68f ) * (Speed * Body.mass);
	Actor->addForce( Push, NX_IMPULSE );
	Actor->wakeUp();
	for( int s=1; s<=10; s++ )
	{
		Step( Scene );
		printf( "kick.%s %d %d", Name, s, Actor->isSleeping() ? 1 : 0 );
		PrintVec( Actor->getGlobalPosition() );
		PrintVec( Actor->getLinearVelocity() );
		PrintVec( Actor->getAngularVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseKick()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	static const NxReal Restitutions[] = { 0.0f, 0.3f, 0.7f, 1.0f };
	static const char* Names[] = { "e0", "e3", "e7", "e10" };
	for( int r=0; r<4; r++ )
	{
		char Name[64];
		snprintf( Name, sizeof(Name), "box.%s", Names[r] );
		RunKick( Name, false, Restitutions[r], 4.8f );
		snprintf( Name, sizeof(Name), "disc.%s", Names[r] );
		RunKick( Name, true, Restitutions[r], 4.8f );
		snprintf( Name, sizeof(Name), "disc.%s.hard", Names[r] );
		RunKick( Name, true, Restitutions[r], 26.0f );
	}
}

/*-----------------------------------------------------------------------------
	Mass: what the library works out from shapes when it is given a density or a total mass.
-----------------------------------------------------------------------------*/

#ifdef PHYSCALL_REAL
#define COOKING(Call)	NxGetCookingLib(NX_PHYSICS_SDK_VERSION)->Call
#else
#define COOKING(Call)	Call
#endif

static NxConvexMesh* CookHull( const NxVec3* Points, int NumPoints );

/** A body of one sphere, and one of one cooked hull (a box's corners, and a wedge), each by a density. */
static void MassOfOne( const char* Name, NxShapeDesc* Shape )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxBodyDesc Body;
	NxActorDesc Desc;
	Desc.shapes.pushBack( Shape );
	Desc.body = &Body;
	Desc.density = 2.0f;
	NxActor* Actor = Scene->createActor( Desc );
	printf( "mass.%s 1 %.5f", Name, Actor->getMass() );
	PrintVec( Actor->getMassSpaceInertiaTensor() );
	PrintVec( Actor->getCMassLocalPosition() );
	printf( "\n" );
	GSdk->releaseScene( *Scene );
}

static void CaseMass()
{
	{
		COOKING(NxInitCooking)( NULL, &GOutput );
		NxSphereShapeDesc Sphere;
		Sphere.radius = 0.75f;
		MassOfOne( "sphere", &Sphere );
		static const NxVec3 Corners[] =
		{
			NxVec3( -0.5f, -1.0f, -2.0f ), NxVec3( 0.5f, -1.0f, -2.0f ), NxVec3( 0.5f, -1.0f, 2.0f ), NxVec3( -0.5f, -1.0f, 2.0f ),
			NxVec3( -0.5f, 1.0f, -2.0f ), NxVec3( 0.5f, 1.0f, -2.0f ), NxVec3( 0.5f, 1.0f, 2.0f ), NxVec3( -0.5f, 1.0f, 2.0f ),
		};
		NxConvexShapeDesc Hull;
		Hull.meshData = CookHull( Corners, 8 );
		MassOfOne( "hull", &Hull );
		static const NxVec3 Wedge[] =
		{
			NxVec3( -1.0f, 0.0f, -1.0f ), NxVec3( 1.0f, 0.0f, -1.0f ), NxVec3( 1.0f, 0.0f, 1.0f ), NxVec3( -1.0f, 0.0f, 1.0f ),
			NxVec3( -1.0f, 1.5f, -1.0f ), NxVec3( -1.0f, 1.5f, 1.0f ),
		};
		NxConvexShapeDesc WedgeHull;
		WedgeHull.meshData = CookHull( Wedge, 6 );
		MassOfOne( "wedge", &WedgeHull );
	}
	for( int Mode=0; Mode<2; Mode++ )
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxBoxShapeDesc Box;
		Box.dimensions.set( 0.5f, 1.0f, 2.0f );
		NxCapsuleShapeDesc Capsule;
		Capsule.radius = 0.5f;
		Capsule.height = 2.0f;
		Capsule.localPose.t.set( 0.0f, 2.0f, 0.0f );
		NxBodyDesc Body;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Box );
		Desc.shapes.pushBack( &Capsule );
		Desc.body = &Body;
		if( Mode == 0 )
		{
			Desc.density = 2.0f;
		}
		else
		{
			Desc.density = 0.0f;
			Body.mass = 30.0f;
		}
		NxActor* Actor = Scene->createActor( Desc );
		printf( "mass.%s 1 %.5f", Mode == 0 ? "density" : "total", Actor->getMass() );
		PrintVec( Actor->getMassSpaceInertiaTensor() );
		PrintVec( Actor->getCMassLocalPosition() );
		printf( "\n" );
		GSdk->releaseScene( *Scene );
	}
}

/*-----------------------------------------------------------------------------
	The mass a body with wheel shapes gets (a vehicle's: the engine gives the body its shapes and a total mass and
	reads back the inertia): a wheel alone, a box with one wheel beside it, four wheels, a wheel turned, a longer
	travel, and the inertia's frame.
-----------------------------------------------------------------------------*/

static void MassWithWheels( const char* Name, int NumWheels, NxReal Radius, NxReal Travel, NxReal Turn, bool bBox, NxReal TotalMass )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.4f, 2.0f );
	Box.localPose.t.set( 0.0f, 0.5f, 0.3f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	if( bBox )
	{
		Desc.shapes.pushBack( &Box );
	}
	for( int w=0; w<NumWheels; w++ )
	{
		Wheels[w].radius = Radius;
		Wheels[w].suspensionTravel = Travel;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 1.2f : -1.2f, -0.2f, ( w & 2 ) ? 1.5f : -1.7f );
		Wheels[w].localPose.M.rotY( Turn );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	NxActor* Actor = NULL;
	if( TotalMass > 0.0f )
	{
		Body.mass = TotalMass;
		Desc.density = 0.0f;
	}
	else
	{
		Desc.density = 1.0f;
	}
	Desc.body = &Body;
	Actor = Scene->createActor( Desc );
	if( !Actor )
	{
		printf( "mass.wheels.%s 1 0 0 0 0 0 0 0 0 0 0\n", Name );
		GSdk->releaseScene( *Scene );
		return;
	}
	const NxMat33 M = Actor->getCMassLocalOrientation();
	printf( "mass.wheels.%s 1 %.5f", Name, Actor->getMass() );
	PrintVec( Actor->getMassSpaceInertiaTensor() );
	PrintVec( Actor->getCMassLocalPosition() );
	printf( "\n" );
	// (the inertia in the body's frame, which is one whatever the library chooses as axes where two moments are equal)
	const NxVec3 I = Actor->getMassSpaceInertiaTensor();
	const NxVec3 A[3] = { M.getColumn(0), M.getColumn(1), M.getColumn(2) };
	NxReal T[3][3] = { { 0 } };
	for( int k=0; k<3; k++ )
	{
		for( int i=0; i<3; i++ )
		{
			for( int j=0; j<3; j++ )
			{
				T[i][j] += I[k] * A[k][i] * A[k][j];
			}
		}
	}
	printf( "mass.wheels.%s.tensor 1 %.5f %.5f %.5f %.5f %.5f %.5f\n", Name, T[0][0], T[1][1], T[2][2], T[0][1], T[0][2], T[1][2] );
	GSdk->releaseScene( *Scene );
}

static void CaseMassWheels()
{
	//				name				wheels	radius	travel	turned	box		total mass
	MassWithWheels( "box",				0,		0.54f,	0.8f,	0.0f,	true,	0.0f );
	MassWithWheels( "one",				1,		0.54f,	0.8f,	0.0f,	true,	0.0f );
	MassWithWheels( "one.alone",		1,		0.54f,	0.8f,	0.0f,	false,	0.0f );
	MassWithWheels( "one.travel",		1,		0.54f,	0.2f,	0.0f,	true,	0.0f );
	MassWithWheels( "one.small",		1,		0.3f,	0.8f,	0.0f,	true,	0.0f );
	MassWithWheels( "one.turned",		1,		0.54f,	0.8f,	0.7f,	true,	0.0f );
	MassWithWheels( "four",				4,		0.54f,	0.8f,	0.0f,	true,	0.0f );
	MassWithWheels( "four.total",		4,		0.54f,	0.8f,	0.0f,	true,	26.0777f );
}

/*-----------------------------------------------------------------------------
	Sliver: a hull of 64 corners held against a wall that has a triangle with next to no area (three corners on
	one line to within 3e-7, as DM-Morbias has), at thousands of orientations. Every body must come back with a
	finite pose: turned into the hull's frame such a triangle can lose its area altogether.
-----------------------------------------------------------------------------*/

class FMemoryStream : public NxStream
{
public:
	FMemoryStream() : Data(NULL), Size(0), Max(0), Pos(0) {}
	virtual ~FMemoryStream() { free( Data ); }
	virtual NxU8	readByte() const	{ NxU8 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxU16	readWord() const	{ NxU16 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxU32	readDword() const	{ NxU32 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxF32	readFloat() const	{ NxF32 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxF64	readDouble() const	{ NxF64 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual void	readBuffer( void* Buffer, NxU32 Count ) const
	{
		memcpy( Buffer, Data + Pos, Count );
		Pos += Count;
	}
	virtual NxStream& storeByte( NxU8 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeWord( NxU16 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeDword( NxU32 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeFloat( NxF32 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeDouble( NxF64 V )	{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeBuffer( const void* Buffer, NxU32 Count )
	{
		if( Size + Count > Max )
		{
			Max = (Size + Count) * 2;
			Data = (NxU8*)realloc( Data, Max );
		}
		memcpy( Data + Size, Buffer, Count );
		Size += Count;
		return *this;
	}
private:
	NxU8* Data;
	NxU32 Size, Max;
	mutable NxU32 Pos;
};

static NxU32 GSliverSeed = 12345;
static NxReal SliverRandom()
{
	GSliverSeed = GSliverSeed * 1664525u + 1013904223u;
	return (NxReal)(GSliverSeed >> 8) / 16777216.0f;
}

static void CaseSliver()
{
	COOKING(NxInitCooking)( NULL, &GOutput );

	// the wall: two large triangles in the plane x = 100.16, and the sliver in the same plane (corners not shared)
	static const NxVec3 WallVerts[] =
	{
		NxVec3( 100.16f, -56.0f, -4.0f ), NxVec3( 100.16f, -72.0f, -4.0f ), NxVec3( 100.16f, -72.0f, 6.0f ), NxVec3( 100.16f, -56.0f, 6.0f ),
		NxVec3( 100.159996f, -58.8799973f, 0.639999986f ), NxVec3( 100.159996f, -64.0f, 0.639999986f ), NxVec3( 100.159996f, -66.2399902f, 0.639999688f ),
	};
	static const NxU32 WallTris[] = { 0, 1, 2,  0, 2, 3,  4, 5, 6 };
	NxTriangleMeshDesc WallDesc;
	WallDesc.numVertices = 7;
	WallDesc.numTriangles = 3;
	WallDesc.pointStrideBytes = sizeof(NxVec3);
	WallDesc.triangleStrideBytes = 3 * sizeof(NxU32);
	WallDesc.points = WallVerts;
	WallDesc.triangles = WallTris;
	FMemoryStream WallData;
	if( !COOKING(NxCookTriangleMesh)( WallDesc, WallData ) )
	{
		fprintf( stderr, "the wall did not cook\n" );
		exit( 2 );
	}
	NxTriangleMesh* WallMesh = GSdk->createTriangleMesh( WallData );

	// the hull: 64 points on an ellipsoid
	NxVec3 HullVerts[64];
	for( int i=0; i<64; i++ )
	{
		const NxReal Y = 1.0f - 2.0f * ((NxReal)i + 0.5f) / 64.0f, R = sqrtf( 1.0f - Y * Y ), A = 2.39996323f * (NxReal)i;
		HullVerts[i].set( 0.30f * R * SetupCos(A), 0.22f * Y, 0.16f * R * SetupSin(A) );
	}
	NxConvexMeshDesc HullDesc;
	HullDesc.numVertices = 64;
	HullDesc.pointStrideBytes = sizeof(NxVec3);
	HullDesc.points = HullVerts;
	HullDesc.flags = NX_CF_COMPUTE_CONVEX;
	FMemoryStream HullData;
	if( !COOKING(NxCookConvexMesh)( HullDesc, HullData ) )
	{
		fprintf( stderr, "the hull did not cook\n" );
		exit( 2 );
	}
	NxConvexMesh* HullMesh = GSdk->createConvexMesh( HullData );

	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxTriangleMeshShapeDesc WallShape;
	WallShape.meshData = WallMesh;
	NxActorDesc WallActor;
	WallActor.shapes.pushBack( &WallShape );
	Scene->createActor( WallActor );

	enum { NUM_BODIES = 48, NUM_STEPS = 2000 };
	NxActor* Bodies[NUM_BODIES];
	for( int b=0; b<NUM_BODIES; b++ )
	{
		NxConvexShapeDesc HullShape;
		HullShape.meshData = HullMesh;
		NxBodyDesc Body;
		Body.mass = 5.0f;
		Body.massSpaceInertia.set( 0.1f, 0.1f, 0.1f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &HullShape );
		Desc.body = &Body;
		Desc.density = 0.0f;
		Desc.globalPose.t.set( 100.39f, -63.0667f, 0.816349f );
		Bodies[b] = Scene->createActor( Desc );
	}
	for( int s=1; s<=NUM_STEPS; s++ )
	{
		// every body is put back beside the sliver, turned another way
		for( int b=0; b<NUM_BODIES; b++ )
		{
			NxQuat Q;
			Q.setXYZW( SliverRandom() - 0.5f, SliverRandom() - 0.5f, SliverRandom() - 0.5f, SliverRandom() - 0.5f );
			Q.normalize();
			Bodies[b]->setGlobalOrientationQuat( Q );
			Bodies[b]->setGlobalPosition( NxVec3( 100.36f + 0.06f * SliverRandom(), -64.5f + 3.0f * SliverRandom(), 0.5f + 0.4f * SliverRandom() ) );
			Bodies[b]->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
			Bodies[b]->setAngularVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
		}
		Step( Scene );
		if( s % 250 == 0 )
		{
			int Finite = 0;
			for( int b=0; b<NUM_BODIES; b++ )
			{
				const NxVec3 P = Bodies[b]->getGlobalPosition();
				const NxVec3 V = Bodies[b]->getLinearVelocity();
				Finite += ( P.isFinite() && V.isFinite() && fabsf(P.x - 100.4f) < 2.0f ) ? 1 : 0;
			}
			printf( "sliver.finite %d %d\n", s, Finite );
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	Hulls without a volume.

	A map can hold a volume whose brush is a flat sheet (eight corners, two of its sides in one plane) or a line.
	The engine cooks its corners as a convex hull like any other brush's; what the library makes of it decides
	whether the volume collides.
-----------------------------------------------------------------------------*/

static void CookFlat( const char* Name, const NxVec3* Points, int NumPoints, bool bPlain = false )
{
	NxConvexMeshDesc Desc;
	Desc.numVertices = NumPoints;
	Desc.pointStrideBytes = sizeof(NxVec3);
	Desc.points = Points;
	// (the engine's flags for a brush or a mesh's hull; plain: for the hull data of its own traces, not grown)
	Desc.flags = bPlain ? NX_CF_COMPUTE_CONVEX : NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
	FMemoryStream Data;
	const bool bCooked = COOKING(NxCookConvexMesh)( Desc, Data );
	printf( "flat.%s.cooked 0 %d\n", Name, bCooked ? 1 : 0 );
	if( !bCooked )
	{
		return;
	}
	NxConvexMesh* Mesh = GSdk->createConvexMesh( Data );
	printf( "flat.%s.made 0 %d\n", Name, Mesh ? 1 : 0 );
	if( !Mesh )
	{
		return;
	}
	// the hull's size: its corners' extent along each axis
	const NxU32 NumVerts = Mesh->getCount( 0, NX_ARRAY_VERTICES );
	const NxU32 Stride = Mesh->getStride( 0, NX_ARRAY_VERTICES );
	const NxU8* Base = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES );
	NxVec3 Min( 1.0e9f, 1.0e9f, 1.0e9f ), Max( -1.0e9f, -1.0e9f, -1.0e9f );
	for( NxU32 v=0; v<NumVerts; v++ )
	{
		const NxVec3& P = *(const NxVec3*)(Base + v * Stride);
		Min.min( P );
		Max.max( P );
	}
	const NxReal Skins = 0.0f;
	printf( "flat.%s.size 0 %.3f %.3f %.3f\n", Name, Max.x - Min.x - Skins, Max.y - Min.y - Skins, Max.z - Min.z - Skins );
	printf( "flat.%s.middle 0 %.3f %.3f %.3f\n", Name, 0.5f * (Max.x + Min.x), 0.5f * (Max.y + Min.y), 0.5f * (Max.z + Min.z) );
	printf( "flat.%s.corners 0 %u\n", Name, (unsigned)NumVerts );
}

/*-----------------------------------------------------------------------------
	Needles: points far thinner across than they are long, cooked with the engine's flags for a hull. A brush
	volume whose planes do not close it gives its hull two corners at the world's top and bottom: CTF-CBP3-SacredArt
	has 34 such blocking volumes, 32 units across and the world high. PhysX 2.7 cooks no hull of them; a grower that
	keeps its start box makes one as large as the points are long in every direction.
-----------------------------------------------------------------------------*/

static void CookNeedle( const char* Name, const NxVec3* Points, int NumPoints )
{
	NxConvexMeshDesc Desc;
	Desc.numVertices = NumPoints;
	Desc.pointStrideBytes = sizeof(NxVec3);
	Desc.points = Points;
	Desc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
	FMemoryStream Data;
	NxConvexMesh* Mesh = COOKING(NxCookConvexMesh)( Desc, Data ) ? GSdk->createConvexMesh( Data ) : NULL;
	printf( "needle.%s.cooked 0 %d\n", Name, Mesh ? 1 : 0 );
	if( !Mesh )
	{
		return;
	}
	const NxU32 NumVerts = Mesh->getCount( 0, NX_ARRAY_VERTICES );
	const NxU32 Stride = Mesh->getStride( 0, NX_ARRAY_VERTICES );
	const NxU8* Base = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES );
	NxVec3 Min( 1.0e9f, 1.0e9f, 1.0e9f ), Max( -1.0e9f, -1.0e9f, -1.0e9f );
	for( NxU32 v=0; v<NumVerts; v++ )
	{
		const NxVec3& P = *(const NxVec3*)(Base + v * Stride);
		Min.min( P );
		Max.max( P );
	}
	printf( "needle.%s.size 0 %.3f %.3f %.3f\n", Name, Max.x - Min.x, Max.y - Min.y, Max.z - Min.z );
	printf( "needle.%s.corners 0 %u\n", Name, (unsigned)NumVerts );
	GSdk->releaseConvexMesh( *Mesh );
}

static void CaseNeedle()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxCookingParams Params = COOKING(NxGetCookingParams)();
	Params.skinWidth = 0.025f;
	COOKING(NxSetCookingParams)( Params );
	// CTF-CBP3-SacredArt's BlockingVolume_100: three corners at the world's bottom, one at its top
	static const NxVec3 SacredArt[] =
	{
		NxVec3( -1.92031229f, 17.2803116f, 5242.87988f ), NxVec3( -1.91999996f, 17.2799988f, -5242.87988f ),
		NxVec3( -2.55999994f, 18.0f, -5242.87988f ), NxVec3( -2.55998945f, 17.2799625f, -5242.87988f ),
	};
	CookNeedle( "sacredart", SacredArt, 4 );
	// the same wedge shortened: a hull at a thirtieth of its length, none from a tenth
	static const NxReal Lengths[] = { 0.03f, 0.1f };
	static const char* LengthNames[] = { "wedge.30th", "wedge.10th" };
	for( int l=0; l<2; l++ )
	{
		NxVec3 Short[4];
		for( int i=0; i<4; i++ )
		{
			Short[i].set( SacredArt[i].x, SacredArt[i].y, SacredArt[i].z * Lengths[l] );
		}
		CookNeedle( LengthNames[l], Short, 4 );
	}
	// boxes of 0.64 x 0.72 across, 105 and 1049 long; rods of 1 x 1, 1000 and 3000 long; a plate 0.5 thick, 1000 wide
	const NxVec3 Sizes[] = { NxVec3( 0.64f, 0.72f, 104.8576f ), NxVec3( 0.64f, 0.72f, 1048.576f ), NxVec3( 1.0f, 1.0f, 1000.0f ),
		NxVec3( 1.0f, 1.0f, 3000.0f ), NxVec3( 0.5f, 1000.0f, 1000.0f ) };
	static const char* SizeNames[] = { "box.105", "box.1049", "rod.1000", "rod.3000", "plate.1000" };
	for( int b=0; b<5; b++ )
	{
		NxVec3 Box[8];
		for( int c=0; c<8; c++ )
		{
			Box[c].set( (c & 1) ? Sizes[b].x : 0.0f, (c & 2) ? Sizes[b].y : 0.0f, (c & 4) ? Sizes[b].z : 0.0f );
		}
		CookNeedle( SizeNames[b], Box, 8 );
	}
}

static void CaseFlat()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	// a sheet: a brush of 256 x 0 x 32 units (in the scene's units, a fiftieth), each corner twice
	static const NxVec3 Sheet[] =
	{
		NxVec3( -2.56f, 0.0f, -0.32f ), NxVec3( 2.56f, 0.0f, -0.32f ), NxVec3( 2.56f, 0.0f, 0.32f ), NxVec3( -2.56f, 0.0f, 0.32f ),
		NxVec3( -2.56f, 0.0f, -0.32f ), NxVec3( 2.56f, 0.0f, -0.32f ), NxVec3( 2.56f, 0.0f, 0.32f ), NxVec3( -2.56f, 0.0f, 0.32f ),
	};
	CookFlat( "sheet", Sheet, 8 );
	// a sheet that is nearly flat (a thousandth of a unit thick)
	static const NxVec3 Thin[] =
	{
		NxVec3( -2.56f, -0.00001f, -0.32f ), NxVec3( 2.56f, -0.00001f, -0.32f ), NxVec3( 2.56f, -0.00001f, 0.32f ), NxVec3( -2.56f, -0.00001f, 0.32f ),
		NxVec3( -2.56f, 0.00001f, -0.32f ), NxVec3( 2.56f, 0.00001f, -0.32f ), NxVec3( 2.56f, 0.00001f, 0.32f ), NxVec3( -2.56f, 0.00001f, 0.32f ),
	};
	CookFlat( "thin", Thin, 8 );
	// a line
	static const NxVec3 Line[] =
	{
		NxVec3( -2.56f, 0.0f, 0.0f ), NxVec3( 2.56f, 0.0f, 0.0f ), NxVec3( 1.0f, 0.0f, 0.0f ), NxVec3( -1.0f, 0.0f, 0.0f ),
	};
	CookFlat( "line", Line, 4 );
	// the sheet away from the origin
	NxVec3 Moved[8];
	for( int i=0; i<8; i++ )
	{
		Moved[i] = Sheet[i] + NxVec3( 10.0f, 16.0f, 3.0f );
	}
	CookFlat( "moved", Moved, 8 );
	// another shape of sheet (6 x 0 x 1), to tell which side sets its thickness
	static const NxVec3 Long[] =
	{
		NxVec3( -3.0f, 0.0f, -0.5f ), NxVec3( 3.0f, 0.0f, -0.5f ), NxVec3( 3.0f, 0.0f, 0.5f ), NxVec3( -3.0f, 0.0f, 0.5f ),
		NxVec3( -3.0f, 0.0f, -0.5f ), NxVec3( 3.0f, 0.0f, -0.5f ), NxVec3( 3.0f, 0.0f, 0.5f ), NxVec3( -3.0f, 0.0f, 0.5f ),
	};
	CookFlat( "long", Long, 8 );
	// the sheet turned by 30 degrees about the upright axis
	NxVec3 Turned[8];
	for( int i=0; i<8; i++ )
	{
		Turned[i].set( 0.8660254f * Sheet[i].x - 0.5f * Sheet[i].y, 0.5f * Sheet[i].x + 0.8660254f * Sheet[i].y, Sheet[i].z );
	}
	CookFlat( "turned", Turned, 8 );
	// a flat triangle
	static const NxVec3 Triangle[] =
	{
		NxVec3( 0.0f, 0.0f, 0.0f ), NxVec3( 4.0f, 0.0f, 0.0f ), NxVec3( 0.0f, 0.0f, 2.0f ),
		NxVec3( 0.0f, 0.0f, 0.0f ), NxVec3( 4.0f, 0.0f, 0.0f ), NxVec3( 0.0f, 0.0f, 2.0f ),
	};
	CookFlat( "triangle", Triangle, 6 );
	// what a brush that is one flat polygon gives the cooker: the four corners of its plane's part of the world
	static const NxVec3 World[] =
	{
		NxVec3( 5242.88f, 16.0f, 5242.88f ), NxVec3( -5242.88f, 16.0f, 5242.88f ), NxVec3( -5242.88f, 16.0f, -5242.88f ), NxVec3( 5242.88f, 16.0f, -5242.88f ),
	};
	CookFlat( "world", World, 4 );
	// and four corners of an ordinary size
	static const NxVec3 Four[] =
	{
		NxVec3( 2.56f, 16.0f, 0.32f ), NxVec3( -2.56f, 16.0f, 0.32f ), NxVec3( -2.56f, 16.0f, -0.32f ), NxVec3( 2.56f, 16.0f, -0.32f ),
	};
	CookFlat( "four", Four, 4 );
	// a proper box, for the two to agree on
	static const NxVec3 Box[] =
	{
		NxVec3( -2.56f, -1.0f, -0.32f ), NxVec3( 2.56f, -1.0f, -0.32f ), NxVec3( 2.56f, -1.0f, 0.32f ), NxVec3( -2.56f, -1.0f, 0.32f ),
		NxVec3( -2.56f, 1.0f, -0.32f ), NxVec3( 2.56f, 1.0f, -0.32f ), NxVec3( 2.56f, 1.0f, 0.32f ), NxVec3( -2.56f, 1.0f, 0.32f ),
	};
	CookFlat( "box", Box, 8 );
	// the same cooked plain, as the engine cooks its own trace data (FKConvexElem::GenerateHullData), and slabs
	// thinner and thicker than two skins
	CookFlat( "plain.sheet", Sheet, 8, true );
	CookFlat( "plain.thin", Thin, 8, true );
	CookFlat( "plain.line", Line, 4, true );
	CookFlat( "plain.box", Box, 8, true );
	static const float Slabs[] = { 0.002f, 0.01f, 0.03f, 0.049f, 0.051f, 0.08f };
	static const char* SlabNames[] = { "plain.slab002", "plain.slab010", "plain.slab030", "plain.slab049", "plain.slab051", "plain.slab080" };
	for( int s=0; s<6; s++ )
	{
		NxVec3 Slab[8];
		for( int i=0; i<8; i++ )
		{
			Slab[i] = Box[i];
			Slab[i].y = Box[i].y > 0.0f ? 0.5f * Slabs[s] : -0.5f * Slabs[s];
		}
		CookFlat( SlabNames[s], Slab, 8, true );
		CookFlat( SlabNames[s] + 6, Slab, 8 );
	}
}

/*-----------------------------------------------------------------------------
	Where a cooked hull's surface is: for a ray, and for a body that comes to rest on it.

	The 2.7 cooker grows a hull by the skin width (NX_CF_INFLATE_CONVEX, the engine's flag for every hull).
-----------------------------------------------------------------------------*/

static NxConvexMesh* CookHull( const NxVec3* Points, int NumPoints )
{
	NxConvexMeshDesc Desc;
	Desc.numVertices = NumPoints;
	Desc.pointStrideBytes = sizeof(NxVec3);
	Desc.points = Points;
	Desc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
	FMemoryStream Data;
	if( !COOKING(NxCookConvexMesh)( Desc, Data ) )
	{
		fprintf( stderr, "a hull did not cook\n" );
		exit( 2 );
	}
	return GSdk->createConvexMesh( Data );
}

/**
 * A box's corners cooked as the engine cooks every hull, and read back as the engine reads it to see whether the hull
 * is a box (it then makes a box shape in the hull's place): how many vertices and triangles, how many of the
 * triangles' normals fall on three axes and their opposites, and how far the hull reaches each way. Printed: whether
 * that makes it a box, and the reach. PHYSCALL_HULLBOX=1 lists the counts and runs a search over sizes and turns.
 */
static void RunHullBox( const char* Name, NxReal X, NxReal Y, NxReal Z, NxReal Turn, const NxVec3& Middle )
{
	NxMat33 Rot;
	Rot.rotY( Turn );
	NxMat33 Tilt;
	Tilt.rotX( Turn * 0.5f );
	NxVec3 Corners[8];
	for( int i=0; i<8; i++ )
	{
		Corners[i] = Middle + Tilt * ( Rot * NxVec3( ( i & 1 ) ? X : -X, ( i & 2 ) ? Y : -Y, ( i & 4 ) ? Z : -Z ) );
	}
	NxConvexMesh* Mesh = CookHull( Corners, 8 );
	const NxU32 NumVerts = Mesh->getCount( 0, NX_ARRAY_VERTICES ), NumTris = Mesh->getCount( 0, NX_ARRAY_TRIANGLES );
	const NxU8* Verts = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES );
	const NxU8* Tris = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_TRIANGLES );
	const NxU32 VertStride = Mesh->getStride( 0, NX_ARRAY_VERTICES ), TriStride = Mesh->getStride( 0, NX_ARRAY_TRIANGLES );
	const bool bShort = Mesh->getFormat( 0, NX_ARRAY_TRIANGLES ) == NX_FORMAT_SHORT;
	// (the reach along the box's own axes, so that a turned box reads as an upright one)
	NxMat33 Back;
	Back.setTransposed( Tilt * Rot );
	NxVec3 Reach( 0.0f, 0.0f, 0.0f );
	for( NxU32 v=0; v<NumVerts; v++ )
	{
		const NxVec3 P = Back * ( *(const NxVec3*)( Verts + v * VertStride ) - Middle );
		Reach.x = NxMath::max( Reach.x, NxMath::abs( P.x ) );
		Reach.y = NxMath::max( Reach.y, NxMath::abs( P.y ) );
		Reach.z = NxMath::max( Reach.z, NxMath::abs( P.z ) );
	}
	int OnAxes = 0;
	NxVec3 Axes[3];
	int NumAxes = 0;
	for( NxU32 t=0; t<NumTris; t++ )
	{
		NxU32 Index[3];
		for( int k=0; k<3; k++ )
		{
			Index[k] = bShort ? ( (const NxU16*)( Tris + t * TriStride ) )[k] : ( (const NxU32*)( Tris + t * TriStride ) )[k];
		}
		const NxVec3& A = *(const NxVec3*)( Verts + Index[0] * VertStride );
		const NxVec3& B = *(const NxVec3*)( Verts + Index[1] * VertStride );
		const NxVec3& C = *(const NxVec3*)( Verts + Index[2] * VertStride );
		NxVec3 N;
		N.cross( B - A, C - A );
		N.normalize();
		int a = 0;
		for( ; a<NumAxes; a++ )
		{
			if( NxMath::abs( N.dot( Axes[a] ) ) > 1.0f - 0.5e-6f )
			{
				break;
			}
		}
		if( a < NumAxes )
		{
			OnAxes++;
		}
		else if( NumAxes < 3 )
		{
			Axes[NumAxes++] = N;
			OnAxes++;
		}
	}
	// (whether the engine would take it for a box, and its reach: the corners of a hull that stays a hull differ by cooker)
	printf( "hullbox.%s 0 %d %.4f %.4f %.4f\n", Name, ( NumVerts == 8 && NumTris == 12 && OnAxes == 12 ) ? 1 : 0, Reach.x, Reach.y, Reach.z );
	if( getenv( "PHYSCALL_HULLBOX" ) )
	{
		NxVec3 Lo = Corners[0], Hi = Corners[0];
		for( int i=1; i<8; i++ )
		{
			Lo.min( Corners[i] );
			Hi.max( Corners[i] );
		}
		fprintf( stderr, "HULLBOX %s tris on axes %d of %u, verts %u, sizes %.3f %.3f %.3f, corner furthest %.3f\n", Name, OnAxes, NumTris, NumVerts, Hi.x - Lo.x, Hi.y - Lo.y, Hi.z - Lo.z,
			NxMath::max( NxMath::max( NxMath::max( NxMath::abs(Lo.x), NxMath::abs(Hi.x) ), NxMath::max( NxMath::abs(Lo.y), NxMath::abs(Hi.y) ) ), NxMath::max( NxMath::abs(Lo.z), NxMath::abs(Hi.z) ) ) );
	}
}

static void CaseHullBox()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	//			name			half sizes				turned	middle
	RunHullBox( "unit",			1.0f, 1.0f, 1.0f,		0.0f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunHullBox( "slab",			3.66f, 0.66f, 6.1f,		0.0f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunHullBox( "slab.far",		3.66f, 0.66f, 6.1f,		0.0f,	NxVec3( -135.3f, -123.0f, 4.8f ) );
	RunHullBox( "slab.turned",	3.66f, 0.66f, 6.1f,		0.4f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunHullBox( "slab.turned.far",3.66f, 0.66f, 6.1f,	0.4f,	NxVec3( -135.3f, -123.0f, 4.8f ) );
	RunHullBox( "small",		0.2f, 0.1f, 0.3f,		0.0f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunHullBox( "small.turned",	0.2f, 0.1f, 0.3f,		1.1f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunHullBox( "long",			40.0f, 0.5f, 0.5f,		0.0f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunHullBox( "long.turned",	40.0f, 0.5f, 0.5f,		0.7f,	NxVec3( 20.0f, 5.0f, -60.0f ) );
	RunHullBox( "thin",			2.0f, 0.04f, 2.0f,		0.0f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	// (turned boxes ever longer for their thickness, and turned ever further)
	const NxReal Lengths[] = { 2.0f, 5.0f, 10.0f, 15.0f, 20.0f, 30.0f };
	for( size_t i=0; i<sizeof(Lengths)/sizeof(Lengths[0]); i++ )
	{
		char Name[64];
		sprintf( Name, "long%d.turned", (int)Lengths[i] );
		RunHullBox( Name, Lengths[i], 0.5f, 0.5f, 0.7f, NxVec3( 0.0f, 0.0f, 0.0f ) );
		sprintf( Name, "wide%d.turned", (int)Lengths[i] );
		RunHullBox( Name, Lengths[i], 0.5f, Lengths[i], 0.7f, NxVec3( 0.0f, 0.0f, 0.0f ) );
	}
	if( getenv( "PHYSCALL_HULLBOX" ) )
	{
		// (a search for where the 2.7 cooker stops giving a box: not part of the comparison)
		for( int i=0; i<24; i++ )
		{
			char Name[64];
			sprintf( Name, "search.long%d", i );
			RunHullBox( Name, 14.0f + 0.5f * (NxReal)i, 0.5f, 0.5f, 0.7f, NxVec3( 0.0f, 0.0f, 0.0f ) );
			sprintf( Name, "search.wide%d", i );
			RunHullBox( Name, 5.0f + 0.25f * (NxReal)i, 0.5f, 5.0f + 0.25f * (NxReal)i, 0.7f, NxVec3( 0.0f, 0.0f, 0.0f ) );
			sprintf( Name, "search.far%d", i );
			RunHullBox( Name, 3.0f, 0.5f, 3.0f, 0.7f, NxVec3( 2.0f * (NxReal)i, 0.0f, 0.0f ) );
			sprintf( Name, "search.turn%d", i );
			RunHullBox( Name, 9.0f, 0.5f, 9.0f, 0.07f * (NxReal)i, NxVec3( 0.0f, 0.0f, 0.0f ) );
		}
	}
	const NxReal Turns[] = { 0.01f, 0.05f, 0.2f, 0.7854f, 1.3f, 1.5708f };
	for( size_t i=0; i<sizeof(Turns)/sizeof(Turns[0]); i++ )
	{
		char Name[64];
		sprintf( Name, "slab.turn%d", (int)( Turns[i] * 100.0f + 0.5f ) );
		RunHullBox( Name, 3.66f, 0.66f, 6.1f, Turns[i], NxVec3( 0.0f, 0.0f, 0.0f ) );
	}
}

static void RunSurface( const char* Name, const NxVec3* Points, int NumPoints, NxReal RayX, bool bHullBody )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	NxConvexShapeDesc Hull;
	Hull.meshData = CookHull( Points, NumPoints );
	NxActorDesc Static;
	Static.shapes.pushBack( &Hull );
	Scene->createActor( Static );
	// a ray straight down at the hull
	NxRay Ray( NxVec3( RayX, 10.0f, 0.0f ), NxVec3( 0.0f, -1.0f, 0.0f ) );
	NxRaycastHit Hit;
	NxShape* Found = Scene->raycastClosestShape( Ray, NX_ALL_SHAPES, Hit );
	printf( "surface.%s.ray 0 %.4f\n", Name, Found ? 10.0f - Hit.distance : -99.0f );
	// a body let down on it: a box, or a hull of the box's corners
	NxActor* Body;
	if( bHullBody )
	{
		static const NxVec3 Corners[] =
		{
			NxVec3( -0.5f, -0.5f, -0.5f ), NxVec3( 0.5f, -0.5f, -0.5f ), NxVec3( 0.5f, -0.5f, 0.5f ), NxVec3( -0.5f, -0.5f, 0.5f ),
			NxVec3( -0.5f, 0.5f, -0.5f ), NxVec3( 0.5f, 0.5f, -0.5f ), NxVec3( 0.5f, 0.5f, 0.5f ), NxVec3( -0.5f, 0.5f, 0.5f ),
		};
		NxConvexShapeDesc BodyHull;
		BodyHull.meshData = CookHull( Corners, 8 );
		NxBodyDesc BodyDesc;
		BodyDesc.angularDamping = 0.0f;
		BodyDesc.mass = 10.0f;
		BodyDesc.massSpaceInertia.set( 1.67f, 1.67f, 1.67f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &BodyHull );
		Desc.body = &BodyDesc;
		Desc.density = 0.0f;
		Desc.globalPose.t.set( RayX, 2.0f, 0.0f );
		Body = Scene->createActor( Desc );
	}
	else
	{
		Body = MakeBody( Scene, NxVec3( RayX, 2.0f, 0.0f ), 10.0f, NxVec3( 1.67f, 1.67f, 1.67f ) );
	}
	for( int s=1; s<=240; s++ )
	{
		Step( Scene );
		if( s % 60 == 0 )
		{
			printf( "surface.%s.rest %d %.4f\n", Name, s, Body->getGlobalPosition().y );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSurface()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	// a slab 8 x 1 x 8 with its top at 0.5
	static const NxVec3 Slab[] =
	{
		NxVec3( -4.0f, -0.5f, -4.0f ), NxVec3( 4.0f, -0.5f, -4.0f ), NxVec3( 4.0f, -0.5f, 4.0f ), NxVec3( -4.0f, -0.5f, 4.0f ),
		NxVec3( -4.0f, 0.5f, -4.0f ), NxVec3( 4.0f, 0.5f, -4.0f ), NxVec3( 4.0f, 0.5f, 4.0f ), NxVec3( -4.0f, 0.5f, 4.0f ),
	};
	RunSurface( "slab.box", Slab, 8, 0.0f, false );
	RunSurface( "slab.hull", Slab, 8, 0.0f, true );
	// a wedge whose top falls from 2 at x = -4 to 0 at x = 4 (a slope of 14 degrees), and a steep one (63 degrees)
	static const NxVec3 Wedge[] =
	{
		NxVec3( -4.0f, -1.0f, -4.0f ), NxVec3( 4.0f, -1.0f, -4.0f ), NxVec3( 4.0f, -1.0f, 4.0f ), NxVec3( -4.0f, -1.0f, 4.0f ),
		NxVec3( -4.0f, 2.0f, -4.0f ), NxVec3( 4.0f, 0.0f, -4.0f ), NxVec3( 4.0f, 0.0f, 4.0f ), NxVec3( -4.0f, 2.0f, 4.0f ),
	};
	RunSurface( "wedge", Wedge, 8, 0.0f, false );
	static const NxVec3 Steep[] =
	{
		NxVec3( -1.0f, -1.0f, -4.0f ), NxVec3( 1.0f, -1.0f, -4.0f ), NxVec3( 1.0f, -1.0f, 4.0f ), NxVec3( -1.0f, -1.0f, 4.0f ),
		NxVec3( -1.0f, 4.0f, -4.0f ), NxVec3( 1.0f, 0.0f, -4.0f ), NxVec3( 1.0f, 0.0f, 4.0f ), NxVec3( -1.0f, 4.0f, 4.0f ),
	};
	RunSurface( "steep", Steep, 8, 0.0f, false );
}

/*-----------------------------------------------------------------------------
	A body that starts deep inside a static box (a volume that covers where things are made).
-----------------------------------------------------------------------------*/

static void RunInside( const char* Name, const NxVec3& BoxHalf, const NxVec3& BoxPos, const NxVec3& BodyPos )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxBoxShapeDesc Box;
	Box.dimensions = BoxHalf;
	NxActorDesc Static;
	Static.shapes.pushBack( &Box );
	Static.globalPose.t = BoxPos;
	Scene->createActor( Static );
	NxActor* Body = MakeBody( Scene, BodyPos, 20.0f, NxVec3( 4.0f, 4.0f, 4.0f ) );
	for( int s=1; s<=30; s++ )
	{
		Step( Scene );
		if( s <= 4 || s % 10 == 0 )
		{
			const NxVec3 P = Body->getGlobalPosition(), V = Body->getLinearVelocity();
			printf( "inside.%s.pos %d %.3f %.3f %.3f\n", Name, s, P.x, P.y, P.z );
			printf( "inside.%s.vel %d %.3f %.3f %.3f\n", Name, s, V.x, V.y, V.z );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseInside()
{
	// the slab of a flat world-size brush, with a body 440 units inside its nearest side
	RunInside( "slab",		NxVec3( 10485.76f, 524.288f, 10485.76f ),	NxVec3( 0.0f, 16.0f, 0.0f ),	NxVec3( 3.0f, 100.0f, 0.0f ) );
	// a box of a room's size with a body in its middle, and one with a body 2 units inside a side
	RunInside( "room",		NxVec3( 20.0f, 20.0f, 20.0f ),				NxVec3( 0.0f, 0.0f, 0.0f ),		NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunInside( "shallow",	NxVec3( 20.0f, 20.0f, 20.0f ),				NxVec3( 0.0f, 0.0f, 0.0f ),		NxVec3( 0.0f, 18.0f, 0.0f ) );
}

/*-----------------------------------------------------------------------------
	Main.
-----------------------------------------------------------------------------*/

/*-----------------------------------------------------------------------------
	A heavy vehicle on large wheels whose springs carry next to nothing (a Leviathan: six wheels of 1.8, springs
	of 50, the body down on the ends of its suspension), settled and then driven by a small torque that grows.
-----------------------------------------------------------------------------*/

static void RunHeavy( const char* Name, NxReal Spring, NxReal Damper, NxReal Target, int NumWheels, NxReal Radius, NxReal Gravity, NxReal Stiffness )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -Gravity, 0.0f ) );
	MakeGround( Scene );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 2.0f, 0.5f, 4.0f );
	Box.localPose.t.set( 0.0f, 2.0f, 0.0f );
	NxWheelShapeDesc Wheels[6];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<NumWheels; w++ )
	{
		Wheels[w].radius = Radius;
		Wheels[w].suspensionTravel = 0.8f;
		Wheels[w].suspension.spring = Spring;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].suspension.targetValue = Target;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 20000.0f;
		// (the engine's tire along: SVehicleSimBase's defaults)
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = Stiffness;
		const int Row = NumWheels == 6 ? w / 2 : w / 2 * 2;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 2.5f : -2.5f, 0.0f, -3.0f + 3.0f * (NxReal)Row );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 208.77f;
	Body.massSpaceInertia.set( 1949.0f, 6557.0f, 5468.0f );
	Body.massLocalPose.t.set( 0.0f, 0.0f, 0.0f );
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.01f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Radius + 0.9f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	NxWheelShape* All[6];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<6; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
			All[Count-1]->setBrakeTorque( 8.0f );
		}
	}
	for( int s=0; s<300; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
	}
	printf( "heavy.%s.rest 0 %.4f\n", Name, Actor->getGlobalPosition().y );
	for( int s=1; s<=40; s++ )
	{
		const NxReal Torque = 0.116f * (NxReal)s < 2.5f ? 0.116f * (NxReal)s : 2.5f;
		for( int w=0; w<Count; w++ )
		{
			All[w]->setBrakeTorque( 0.0f );
			All[w]->setMotorTorque( Torque );
		}
		Actor->wakeUp();
		Step( Scene );
		NxWheelContactData Contact;
		Contact.contactForce = 0.0f;
		Contact.longitudalSlip = 0.0f;
		Contact.longitudalImpulse = 0.0f;
		Contact.contactPosition = 0.0f;
		NxShape* Hit = All[0]->getContact( Contact );
		printf( "heavy.%s.body %d %.5f %.5f\n", Name, s, Actor->getLinearVelocity().z, Actor->getLinearVelocity().y );
		printf( "heavy.%s.wheel %d %d %.4f %.4f %.3f %.2f %.4f\n", Name, s, Hit ? 1 : 0, All[0]->getAxleSpeed(), Hit ? Contact.longitudalSlip : 0.0f,
			Hit ? Contact.longitudalImpulse : 0.0f, Hit ? Contact.contactForce : 0.0f, Hit ? Contact.contactPosition : 0.0f );
		// (how the wheels share the load: the first made is at the back on the left, the last at the front on the right)
		printf( "heavy.%s.loads %d", Name, s );
		for( int w=0; w<Count; w++ )
		{
			NxWheelContactData Each;
			Each.contactForce = 0.0f;
			printf( " %.2f", All[w]->getContact( Each ) ? Each.contactForce : 0.0f );
		}
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseHeavy()
{
	//			name				spring		damper	target	wheels	radius	gravity	stiffness
	RunHeavy( "leviathan",			50.0f,		75.0f,	0.7f,	6,		1.8f,	20.8f,	12000.0f );
	RunHeavy( "no.target",			50.0f,		75.0f,	0.0f,	6,		1.8f,	20.8f,	12000.0f );
	RunHeavy( "sprung",				4000.0f,	300.0f,	0.0f,	6,		1.8f,	20.8f,	12000.0f );
	RunHeavy( "four",				50.0f,		75.0f,	0.7f,	4,		1.8f,	20.8f,	12000.0f );
	RunHeavy( "small",				50.0f,		75.0f,	0.7f,	6,		0.4f,	20.8f,	12000.0f );
	RunHeavy( "gravity",			50.0f,		75.0f,	0.7f,	6,		1.8f,	9.81f,	12000.0f );
	RunHeavy( "parked",				50.0f,		75.0f,	0.7f,	6,		1.8f,	20.8f,	20000.0f );
}

/*-----------------------------------------------------------------------------
	A body on four wheels that runs onto a ledge: the ground under its wheels rises by a step from one simulation
	step to the next, less than the suspension's travel or more (then the wheels are past their end at once).
	Without tire stiffness the wheels are a hover vehicle's.
-----------------------------------------------------------------------------*/

static void RunLedge( const char* Name, NxReal Height, NxReal Speed, NxReal LongStiffness, NxReal LatStiffness, NxReal Spring, NxReal Damper, NxReal Slant )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	{
		// the ledge: a box whose top is Height above the ground, from z = 3 on (Slant turns its edge away from square:
		// the edge then lies across the body's way from z = 3 on its nearer side, so that the body comes to it as to
		// the square one. It stood under the body from the start before: the front wheels began on it, and a rear
		// wheel's ray met its side a hair under the top edge on one library and over it on the other)
		NxBoxShapeDesc Ledge;
		Ledge.dimensions.set( 30.0f, Height, 20.0f );
		NxActorDesc LedgeDesc;
		LedgeDesc.shapes.pushBack( &Ledge );
		LedgeDesc.globalPose.t.set( 0.0f, 0.0f, Slant == 0.0f ? 23.0f : 3.0f + 0.8f * SetupTan( NxMath::abs( Slant ) ) + 20.0f / SetupCos( Slant ) );
		LedgeDesc.globalPose.M.rotY( Slant );
		Scene->createActor( LedgeDesc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.2f, 0.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = Spring;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = LatStiffness;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = LongStiffness;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 560.0f, 680.0f, 140.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.82f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=0; s<240; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
	}
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, Speed ) );
	for( int s=1; s<=90; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		const NxMat33 M = Actor->getGlobalOrientation();
		printf( "ledge.%s.body %d %.4f %.4f %.4f %.4f\n", Name, s, P.y, P.z, V.y, V.z );
		printf( "ledge.%s.turn %d %.4f %.4f %.4f %.4f %.4f\n", Name, s, M.getColumn(2).y, M.getColumn(0).y, W.x, W.y, W.z );
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A wheel whose ray meets a steep face: a body standing on four wheels with a slab leaning under its two right
	wheels, so that their rays end on a face that looks mostly sideways (the side of another vehicle, of a kerb, of
	a ledge the body comes to tilted). What those wheels report and where the body is pushed.
-----------------------------------------------------------------------------*/

static void RunSteep( const char* Name, NxReal Degrees, NxReal Spring, NxReal Damper, NxReal Above, NxReal Aside = 0.0f, NxReal Speed = 0.0f )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	{
		// the slab's upper face goes through the place Above over the ground under the right wheels, and leans
		// Degrees from level, looking towards the body's middle
		const NxReal Angle = Degrees * NxPi / 180.0f;
		const NxVec3 Normal( -SetupSin( Angle ), SetupCos( Angle ), 0.0f );
		NxBoxShapeDesc Slab;
		Slab.dimensions.set( 0.6f, 0.5f, 5.0f );
		NxActorDesc SlabDesc;
		SlabDesc.shapes.pushBack( &Slab );
		SlabDesc.globalPose.M.rotZ( Angle );
		// (Aside: the slab stands that much further to the right, and the body comes to it sideways at Speed)
		SlabDesc.globalPose.t = NxVec3( 0.8f + Aside, Above, 0.0f ) - Normal * 0.5f;
		Scene->createActor( SlabDesc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.2f, 0.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = Spring;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 560.0f, 680.0f, 140.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.82f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( Speed != 0.0f )
	{
		// (settled on level ground first, then sent sideways)
		for( int s=0; s<240; s++ )
		{
			Actor->wakeUp();
			Step( Scene );
		}
		Actor->setLinearVelocity( NxVec3( Speed, 0.0f, 0.0f ) );
	}
	NxWheelShape* Right = NULL;
	NxWheelShape* Left = NULL;
	for( NxU32 i=0; i<Actor->getNbShapes(); i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL && Shape->getLocalPosition().z < 0.0f )
		{
			( Shape->getLocalPosition().x > 0.0f ? Right : Left ) = (NxWheelShape*)Shape;
		}
	}
	for( int s=1; s<=60; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		NxWheelContactData OnSlab, OnGround;
		OnSlab.contactForce = OnGround.contactForce = 0.0f;
		OnSlab.contactPosition = OnGround.contactPosition = 0.0f;
		OnSlab.contactNormal.zero();
		NxShape* HitSlab = Right->getContact( OnSlab );
		NxShape* HitGround = Left->getContact( OnGround );
		printf( "steep.%s.body %d %.4f %.4f %.4f %.4f %.4f\n", Name, s, P.x, P.y, V.x, V.y, W.z );
		printf( "steep.%s.wheel %d %d %.4f %.2f %.4f %.4f %.2f\n", Name, s, HitSlab ? 1 : 0, HitSlab ? OnSlab.contactPosition : 0.0f, HitSlab ? OnSlab.contactForce : 0.0f,
			HitSlab ? OnSlab.contactNormal.x : 0.0f, HitSlab ? OnSlab.contactNormal.y : 0.0f, HitGround ? OnGround.contactForce : 0.0f );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSteep()
{
	//			name		degrees	spring		damper	above the ground
	RunSteep( "level",		0.0f,	4000.0f,	300.0f,	0.05f );
	RunSteep( "slope30",	30.0f,	4000.0f,	300.0f,	0.05f );
	RunSteep( "slope60",	60.0f,	4000.0f,	300.0f,	0.05f );
	RunSteep( "slope75",	75.0f,	4000.0f,	300.0f,	0.05f );
	RunSteep( "slope84",	84.0f,	4000.0f,	300.0f,	0.05f );
	RunSteep( "slope89",	89.0f,	4000.0f,	300.0f,	0.05f );
	RunSteep( "slope84.soft",	84.0f,	200.0f,	20.0f,	0.05f );
	RunSteep( "slope84.high",	84.0f,	4000.0f,	300.0f,	0.3f );
	// (the body slides sideways into the leaning slab: its right wheels' rays meet the face while it moves)
	RunSteep( "slope84.come",		84.0f,	4000.0f,	300.0f,	0.3f,	1.0f,	3.0f );
	RunSteep( "slope84.come.fast",	84.0f,	4000.0f,	300.0f,	0.3f,	1.0f,	8.0f );
	RunSteep( "slope84.come.low",	84.0f,	4000.0f,	300.0f,	0.05f,	1.0f,	3.0f );
	RunSteep( "slope60.come",		60.0f,	4000.0f,	300.0f,	0.3f,	1.0f,	3.0f );
	RunSteep( "slope30.come",		30.0f,	4000.0f,	300.0f,	0.3f,	1.0f,	3.0f );
}

/*-----------------------------------------------------------------------------
	A body at rest with its front wheels on a ledge and its rear wheels on the ground: where it comes to rest, and
	what each wheel says of its ground. A ledge higher than the suspension's travel has the front wheels on their
	stops.
-----------------------------------------------------------------------------*/

static void RunPerch( const char* Name, NxReal Height, NxReal Spring, NxReal Damper, NxU32 Flags )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	if( Height > 0.0f )
	{
		// the ledge: from z = 0.75 on, between the axles
		NxBoxShapeDesc Ledge;
		Ledge.dimensions.set( 30.0f, Height, 20.0f );
		NxActorDesc LedgeDesc;
		LedgeDesc.shapes.pushBack( &Ledge );
		LedgeDesc.globalPose.t.set( 0.0f, 0.0f, 20.75f );
		Scene->createActor( LedgeDesc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.2f, 0.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = Spring;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 560.0f, 680.0f, 140.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.82f + Height, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=1; s<=400; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
		if( s <= 40 || s % 40 == 0 )
		{
			const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
			const NxMat33 M = Actor->getGlobalOrientation();
			printf( "perch.%s.height %d %.4f\n", Name, s, P.y );
			printf( "perch.%s.tilt %d %.4f\n", Name, s, M.getColumn(2).y );
			printf( "perch.%s.speed %d %.4f %.4f\n", Name, s, V.y, W.x );
			// (a rear wheel, then a front one)
			for( int w=0; w<Count; w+=2 )
			{
				NxWheelContactData Contact;
				Contact.contactForce = Contact.contactPosition = 0.0f;
				NxShape* Hit = All[w]->getContact( Contact );
				printf( "perch.%s.%s.at %d %.4f\n", Name, All[w]->getLocalPosition().z > 0.0f ? "front" : "rear", s, Hit ? Contact.contactPosition : 0.0f );
				printf( "perch.%s.%s.load %d %.2f\n", Name, All[w]->getLocalPosition().z > 0.0f ? "front" : "rear", s, Hit ? Contact.contactForce : 0.0f );
			}
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CasePerch()
{
	//			name			height	spring		damper	flags
	RunPerch( "flat",			0.0f,	4000.0f,	300.0f,	0 );
	RunPerch( "low",			0.1f,	4000.0f,	300.0f,	0 );
	RunPerch( "mid",			0.2f,	4000.0f,	300.0f,	0 );
	RunPerch( "high",			0.35f,	4000.0f,	300.0f,	0 );
	RunPerch( "higher",			0.5f,	4000.0f,	300.0f,	0 );
	RunPerch( "high.axis",		0.35f,	4000.0f,	300.0f,	NX_WF_WHEEL_AXIS_CONTACT_NORMAL );
	RunPerch( "high.soft",		0.37f,	200.0f,		20.0f,	0 );
	RunPerch( "high.stiff",		0.35f,	12000.0f,	600.0f,	0 );
}

/*-----------------------------------------------------------------------------
	A body on four wheels on flat ground with other things near it that neither it nor its wheels' rays touch:
	low boxes under its belly between the wheels. Where it rests and what a wheel says it carries.
	Kind 0: so many static actors of one box each; 1: one static actor of so many boxes; 2: the boxes far away;
	3: so many kinematic actors; 4: so many static actors beside the body, outside its hull's bounds but inside
	its wheels'.
-----------------------------------------------------------------------------*/

static void RunNear( const char* Name, int Kind, int Number, NxU32 Iterations )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	NxBoxShapeDesc Boxes[4];
	NxActorDesc Together;
	NxBodyDesc Moved;
	Moved.flags |= NX_BF_KINEMATIC;
	Moved.mass = 1.0f;
	Moved.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
	for( int i=0; i<Number && i<4; i++ )
	{
		Boxes[i].dimensions.set( 0.1f, 0.1f, 0.1f );
		const NxVec3 At( Kind == 4 ? 0.8f : -0.3f + 0.2f * (NxReal)i, 0.1f, Kind == 2 ? 60.0f : ( Kind == 4 ? -0.4f + 0.3f * (NxReal)i : 0.0f ) );
		if( Kind == 1 )
		{
			Boxes[i].localPose.t = At;
			Together.shapes.pushBack( &Boxes[i] );
		}
		else
		{
			NxActorDesc One;
			One.shapes.pushBack( &Boxes[i] );
			One.globalPose.t = At;
			if( Kind == 3 )
			{
				One.body = &Moved;
				One.density = 0.0f;
			}
			Scene->createActor( One );
		}
	}
	if( Kind == 1 && Number > 0 )
	{
		Scene->createActor( Together );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.2f, 0.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = 4000.0f;
		Wheels[w].suspension.damper = 300.0f;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 560.0f, 680.0f, 140.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.82f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	NxWheelShape* First = NULL;
	for( NxU32 i=0; i<Actor->getNbShapes() && !First; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			First = (NxWheelShape*)Shape;
		}
	}
	for( int s=1; s<=240; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
		if( s <= 20 || s == 240 )
		{
			NxWheelContactData Contact;
			Contact.contactForce = Contact.contactPosition = 0.0f;
			NxShape* Hit = First->getContact( Contact );
			printf( "near.%s.body %d %.4f %.4f\n", Name, s, Actor->getGlobalPosition().y, Actor->getLinearVelocity().y );
			printf( "near.%s.load %d %.2f\n", Name, s, Hit ? Contact.contactForce : 0.0f );
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A body on four wheels whose wheels stand on different things of almost the same height: the ground and slabs
	whose tops are a centimetre above it. Layout 0: all four on one slab; 1: the front pair on a slab, the rear on
	the ground; 2: the left pair on a slab; 3: each front wheel on a slab of its own, the rear on the ground;
	4: every wheel on a slab of its own; 5: the front pair on a second box of the ground's own actor.
-----------------------------------------------------------------------------*/

static void RunStand( const char* Name, int Layout, NxU32 Iterations )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	NxBoxShapeDesc Slabs[4];
	int NumSlabs = 0;
	// (a slab: its middle and its half size on the ground)
	const NxReal Places[6][4][4] =
	{
		{ { 0.0f, 0.0f, 10.0f, 10.0f } },
		{ { 0.0f, 10.75f, 10.0f, 10.0f } },
		{ { -10.4f, 0.0f, 10.0f, 10.0f } },
		{ { -5.4f, 5.75f, 5.0f, 5.0f }, { 5.4f, 5.75f, 5.0f, 5.0f } },
		{ { -5.4f, 5.75f, 5.0f, 5.0f }, { 5.4f, 5.75f, 5.0f, 5.0f }, { -5.4f, -5.75f, 5.0f, 5.0f }, { 5.4f, -5.75f, 5.0f, 5.0f } },
		{ { 0.0f, 10.75f, 10.0f, 10.0f } },
	};
	const int Counts[6] = { 1, 1, 1, 2, 4, 1 };
	NxPlaneShapeDesc Plane;
	NxActorDesc Ground;
	Ground.shapes.pushBack( &Plane );
	for( int i=0; i<Counts[Layout]; i++ )
	{
		Slabs[i].dimensions.set( Places[Layout][i][2], 0.5f, Places[Layout][i][3] );
		const NxVec3 At( Places[Layout][i][0], -0.49f, Places[Layout][i][1] );
		if( Layout == 5 )
		{
			Slabs[i].localPose.t = At;
			Ground.shapes.pushBack( &Slabs[i] );
		}
		else
		{
			NxActorDesc One;
			One.shapes.pushBack( &Slabs[i] );
			One.globalPose.t = At;
			Scene->createActor( One );
		}
	}
	Scene->createActor( Ground );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.2f, 0.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = 4000.0f;
		Wheels[w].suspension.damper = 300.0f;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 0.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 400.0f;
	Body.massSpaceInertia.set( 560.0f, 680.0f, 140.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.83f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=1; s<=240; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
		if( s <= 20 || s == 240 )
		{
			printf( "stand.%s.body %d %.4f %.4f\n", Name, s, Actor->getGlobalPosition().y, Actor->getLinearVelocity().y );
			printf( "stand.%s.loads %d", Name, s );
			for( int w=0; w<Count; w++ )
			{
				NxWheelContactData Contact;
				Contact.contactForce = 0.0f;
				printf( " %.2f", All[w]->getContact( Contact ) ? Contact.contactForce : 0.0f );
			}
			printf( "\n" );
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A hover vehicle as the game makes one (a Manta: 7.8 of mass, three wheels of 0.2 on suspensions of 2.9 with
	springs of 20, tires of the parked stiffness 20,000 both ways, the scene's step 1/54.5 s, gravity 20.8). Its
	tires meet the ground three units under its centre of mass. Coming down with speed ahead, to the side and
	downwards; or settled first and then turned about its height or pushed sideways.
-----------------------------------------------------------------------------*/

static void RunHover( const char* Name, NxReal Ahead, NxReal Side, NxReal Down, NxReal Turn, bool bSettle, NxReal Stiffness, NxReal Mass )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.2f, 1.5f );
	Box.localPose.t.set( 0.0f, 0.5f, 0.0f );
	NxWheelShapeDesc Wheels[3];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	const NxVec3 Places[3] = { NxVec3( 2.0067f, -0.0902f, -0.9633f ), NxVec3( -1.9933f, -0.0902f, -0.9633f ), NxVec3( 0.0067f, -0.0902f, 1.6367f ) };
	for( int w=0; w<3; w++ )
	{
		Wheels[w].radius = 0.2f;
		Wheels[w].suspensionTravel = 2.9f;
		Wheels[w].suspension.spring = 20.0f;
		Wheels[w].suspension.damper = 1.0f;
		Wheels[w].suspension.targetValue = 0.0f;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = Stiffness;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = Stiffness;
		Wheels[w].localPose.t = Places[w];
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( 12.5796f * Mass / 7.8019f, 25.7483f * Mass / 7.8019f, 17.0408f * Mass / 7.8019f );
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.01f;
	Body.maxAngularVelocity = 7.1906f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, bSettle ? 2.0f : 3.45f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	NxWheelShape* All[3];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<3; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=0; s<400 && bSettle; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	if( bSettle )
	{
		printf( "hover.%s.rest 0 %.4f\n", Name, Actor->getGlobalPosition().y );
	}
	Actor->setLinearVelocity( NxVec3( Side, -Down, Ahead ) );
	Actor->setAngularVelocity( NxVec3( 0.0f, Turn, 0.0f ) );
	for( int s=1; s<=60; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		const NxMat33 M = Actor->getGlobalOrientation();
		printf( "hover.%s.speed %d %.4f %.4f %.4f\n", Name, s, V.x, V.y, V.z );
		printf( "hover.%s.turn %d %.4f %.4f %.4f\n", Name, s, W.x, W.y, W.z );
		// (how high, and how it is turned: its forward axis against the world's, its side axis's height)
		printf( "hover.%s.pose %d %.4f %.4f %.4f %.4f\n", Name, s, P.y, M.getColumn(2).x, M.getColumn(2).y, M.getColumn(0).y );
		for( int w=0; w<Count; w++ )
		{
			NxWheelContactData Contact;
			Contact.contactForce = Contact.lateralSlip = Contact.lateralImpulse = Contact.contactPosition = 0.0f;
			NxShape* Hit = All[w]->getContact( Contact );
			printf( "hover.%s.wheel%d %d %d %.4f %.2f %.3f %.4f\n", Name, w, s, Hit ? 1 : 0, Hit ? Contact.lateralSlip : 0.0f, Hit ? Contact.contactForce : 0.0f,
				Hit ? Contact.lateralImpulse : 0.0f, Hit ? Contact.contactPosition : 0.0f );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseHover()
{
	//			name				ahead	side	down	turn	settle	stiffness	mass
	RunHover( "land",				12.9f,	10.1f,	4.6f,	0.0f,	false,	20000.0f,	7.8019f );
	RunHover( "land.straight",		12.9f,	0.0f,	4.6f,	0.0f,	false,	20000.0f,	7.8019f );
	RunHover( "land.side",			0.0f,	10.1f,	4.6f,	0.0f,	false,	20000.0f,	7.8019f );
	RunHover( "land.side.slow",		0.0f,	2.0f,	4.6f,	0.0f,	false,	20000.0f,	7.8019f );
	RunHover( "land.gently",		12.9f,	10.1f,	1.0f,	0.0f,	false,	20000.0f,	7.8019f );
	RunHover( "land.heavy",			12.9f,	10.1f,	4.6f,	0.0f,	false,	20000.0f,	78.019f );
	RunHover( "land.soft.tire",		12.9f,	10.1f,	4.6f,	0.0f,	false,	1000.0f,	7.8019f );
	RunHover( "rest.turn",			0.0f,	0.0f,	0.0f,	2.0f,	true,	20000.0f,	7.8019f );
	RunHover( "rest.push",			0.0f,	1.0f,	0.0f,	0.0f,	true,	20000.0f,	7.8019f );
	RunHover( "rest.push.hard",		0.0f,	5.0f,	0.0f,	0.0f,	true,	20000.0f,	7.8019f );
	RunHover( "rest.slide",			6.0f,	2.0f,	0.0f,	0.0f,	true,	20000.0f,	7.8019f );
	RunHover( "rest.slide.turn",	6.0f,	0.0f,	0.0f,	2.0f,	true,	20000.0f,	7.8019f );
}

/*-----------------------------------------------------------------------------
	Two things in the same place: a body that finds itself inside another shape, and how the library takes them
	apart. Kind 0: the body is made overlapping a static box by Depth. Kind 1: a kinematic capsule (a pawn's) is
	put inside the body for Steps steps and then taken away (a driver getting in: the pawn is moved into the
	vehicle before it stops colliding). Kind 2: the same with the capsule made there and released after.
-----------------------------------------------------------------------------*/

static void RunOverlap( const char* Name, int Kind, NxReal Depth, int Steps, NxReal Mass, NxReal Gravity, NxU32 Iterations )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -Gravity, 0.0f ) );
	if( Gravity > 0.0f )
	{
		MakeGround( Scene );
	}
	NxActor* Capsule = NULL;
	if( Kind == 0 )
	{
		NxBoxShapeDesc Wall;
		Wall.dimensions.set( 2.0f, 2.0f, 2.0f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Wall );
		// (its face towards the body is Depth inside the body's side)
		Desc.globalPose.t.set( 1.0f + 2.0f - Depth, 3.0f, 0.0f );
		Scene->createActor( Desc );
	}
	else
	{
		NxCapsuleShapeDesc Shape;
		Shape.radius = 0.42f;
		Shape.height = 0.9f;
		NxBodyDesc Moved;
		Moved.flags |= NX_BF_KINEMATIC;
		Moved.mass = 1.0f;
		Moved.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Shape );
		Desc.body = &Moved;
		Desc.density = 0.0f;
		Desc.globalPose.t.set( 0.0f, 30.0f, 0.0f );
		Capsule = Scene->createActor( Desc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.5f, 2.0f );
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * 1.4f, Mass * 1.7f, Mass * 0.42f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 3.0f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=1; s<=40; s++ )
	{
		if( Capsule )
		{
			// (inside the body, off its middle: Depth to the side, and ahead)
			const NxVec3 In( Depth, 3.0f, 0.5f ), Away( 0.0f, 30.0f, 0.0f );
			if( s <= Steps )
			{
				if( Kind == 1 ) Capsule->setGlobalPosition( In ); else Capsule->moveGlobalPosition( In );
			}
			else if( s == Steps + 1 )
			{
				Capsule->setGlobalPosition( Away );
			}
		}
		Actor->wakeUp();
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "overlap.%s.place %d %.4f %.4f %.4f %.4f\n", Name, s, P.x, P.y, P.z, Actor->getGlobalOrientation().getColumn(2).x );
		printf( "overlap.%s.speed %d %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	GSdk->releaseScene( *Scene );
}

/** A box's eight corners as a cooked hull. */
static NxConvexMesh* BoxHull( NxReal X, NxReal Y, NxReal Z )
{
	NxVec3 Corners[8];
	for( int i=0; i<8; i++ )
	{
		Corners[i].set( ( i & 1 ) ? X : -X, ( i & 2 ) ? Y : -Y, ( i & 4 ) ? Z : -Z );
	}
	return CookHull( Corners, 8 );
}

/**
 * The same overlap with hulls: a body (a box or a hull of the box's shape) made Depth inside a static thing (a box or
 * such a hull), asleep for two steps and then woken, as a vehicle made inside a blocking volume is woken by its driver.
 */
static void RunSunk( const char* Name, bool bBodyHull, bool bWallHull, NxReal Depth, NxReal Mass, NxReal Gravity, bool bAsleep )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -Gravity, 0.0f ) );
	NxBoxShapeDesc WallBox;
	WallBox.dimensions.set( 2.0f, 2.0f, 2.0f );
	NxConvexShapeDesc WallHull;
	WallHull.meshData = bWallHull ? BoxHull( 2.0f, 2.0f, 2.0f ) : NULL;
	{
		NxActorDesc Desc;
		Desc.shapes.pushBack( bWallHull ? (NxShapeDesc*)&WallHull : (NxShapeDesc*)&WallBox );
		// (its face towards the body is Depth inside the body's side; turned a little, as nothing in a map is square to anything)
		Desc.globalPose.t.set( 1.0f + 2.0f - Depth, 3.0f, 0.3f );
		Desc.globalPose.M.rotY( 0.2f );
		Scene->createActor( Desc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.5f, 2.0f );
	NxConvexShapeDesc Hull;
	Hull.meshData = bBodyHull ? BoxHull( 1.0f, 0.5f, 2.0f ) : NULL;
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * 1.4f, Mass * 1.7f, Mass * 0.42f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( bBodyHull ? (NxShapeDesc*)&Hull : (NxShapeDesc*)&Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 3.0f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( bAsleep )
	{
		Actor->putToSleep();
	}
	for( int s=1; s<=40; s++ )
	{
		if( !bAsleep || s > 2 )
		{
			Actor->wakeUp();
		}
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "sunk.%s.place %d %.4f %.4f %.4f %.4f\n", Name, s, P.x, P.y, P.z, Actor->getGlobalOrientation().getColumn(2).x );
		printf( "sunk.%s.speed %d %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSunk()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	//		name					body hull	wall hull	depth	mass	gravity	asleep
	RunSunk( "box.box",				false,		false,		0.57f,	196.0f,	0.0f,	false );
	RunSunk( "hull.box",			true,		false,		0.57f,	196.0f,	0.0f,	false );
	RunSunk( "box.hull",			false,		true,		0.57f,	196.0f,	0.0f,	false );
	RunSunk( "hull.hull",			true,		true,		0.57f,	196.0f,	0.0f,	false );
	RunSunk( "hull.hull.shallow",	true,		true,		0.1f,	196.0f,	0.0f,	false );
	RunSunk( "hull.hull.deep",		true,		true,		0.9f,	196.0f,	0.0f,	false );
	RunSunk( "hull.hull.light",		true,		true,		0.57f,	8.0f,	0.0f,	false );
	RunSunk( "hull.hull.woken",		true,		true,		0.57f,	196.0f,	0.0f,	true );
	RunSunk( "hull.hull.falling",	true,		true,		0.57f,	196.0f,	20.8f,	true );
}

static void CaseOverlap()
{
	//			name					kind	depth	steps	mass	gravity	iterations
	RunOverlap( "wall.shallow",			0,		0.1f,	0,		400.0f,	0.0f,	8 );
	RunOverlap( "wall.deeper",			0,		0.3f,	0,		400.0f,	0.0f,	8 );
	RunOverlap( "wall.deep",			0,		0.8f,	0,		400.0f,	0.0f,	8 );
	RunOverlap( "wall.deep.light",		0,		0.8f,	0,		8.0f,	0.0f,	8 );
	RunOverlap( "wall.deep.i4",			0,		0.8f,	0,		400.0f,	0.0f,	4 );
	RunOverlap( "pawn.one.step",		1,		0.3f,	1,		196.0f,	0.0f,	8 );
	RunOverlap( "pawn.two.steps",		1,		0.3f,	2,		196.0f,	0.0f,	8 );
	RunOverlap( "pawn.five.steps",		1,		0.3f,	5,		196.0f,	0.0f,	8 );
	RunOverlap( "pawn.middle",			1,		0.0f,	2,		196.0f,	0.0f,	8 );
	RunOverlap( "pawn.light",			1,		0.3f,	2,		8.0f,	0.0f,	8 );
	RunOverlap( "pawn.moved",			2,		0.3f,	2,		196.0f,	0.0f,	8 );
}

/*-----------------------------------------------------------------------------
	A body that is kinematic for a while and then let go: what speed it has after. Kind 0: moved to a new place
	each step (moveGlobalPosition) and then released; 1: put at a new place each step (setGlobalPosition) and
	released; 2: a body that was moving, made kinematic and left where it is for some steps, then released;
	3: moved and turned, released; 4: moved, held still for two steps, released.
-----------------------------------------------------------------------------*/

static void RunRelease( const char* Name, int Kind )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.5f, 2.0f );
	NxBodyDesc Body;
	Body.mass = 196.0f;
	Body.massSpaceInertia.set( 274.0f, 333.0f, 82.0f );
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	if( Kind == 2 )
	{
		Body.linearVelocity.set( 3.0f, 0.0f, 1.0f );
		Body.angularVelocity.set( 0.0f, 1.0f, 0.0f );
	}
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 3.0f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( Kind == 2 )
	{
		Step( Scene );
	}
	Actor->raiseBodyFlag( NX_BF_KINEMATIC );
	for( int s=1; s<=12; s++ )
	{
		if( s <= 3 )
		{
			const NxVec3 To( 0.2f * (NxReal)s, 3.0f, 0.1f * (NxReal)s );
			if( Kind == 0 || Kind == 3 || Kind == 4 )
			{
				Actor->moveGlobalPosition( To );
				if( Kind == 3 )
				{
					NxMat33 Turned;
					Turned.rotY( 0.05f * (NxReal)s );
					Actor->moveGlobalOrientation( Turned );
				}
			}
			else if( Kind == 1 )
			{
				Actor->setGlobalPosition( To );
			}
		}
		if( s == ( Kind == 4 ? 6 : 4 ) )
		{
			Actor->clearBodyFlag( NX_BF_KINEMATIC );
			Actor->wakeUp();
		}
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "release.%s %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, P.x, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseRelease()
{
	RunRelease( "moved", 0 );
	RunRelease( "placed", 1 );
	RunRelease( "was.moving", 2 );
	RunRelease( "moved.turned", 3 );
	RunRelease( "moved.held", 4 );
}

/*-----------------------------------------------------------------------------
	A light body on the ground with a heavy one on it: a ragdoll's foot under the body. The heavy body is set
	down on the light one (Kind 0), dropped on it from a little above (1), or hangs on it by a joint that lets
	it turn (2: a ball joint, as an ankle is). How far the light body is pressed into the ground.
-----------------------------------------------------------------------------*/

/** Flat ground as the engine makes a terrain's: a height field of 17 x 17 samples a unit and a bit apart, its columns' scale negative. */
static void MakeTerrain( NxScene* Scene )
{
	static NxHeightField* Field = NULL;
	if( !Field )
	{
		static NxHeightFieldSample Samples[17 * 17];
		memset( Samples, 0, sizeof(Samples) );
		for( int i=0; i<17*17; i++ )
		{
			Samples[i].height = 0;
			Samples[i].materialIndex0 = Samples[i].materialIndex1 = 0;
			Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
		}
		NxHeightFieldDesc Desc;
		Desc.nbColumns = 17;
		Desc.nbRows = 17;
		Desc.samples = Samples;
		Desc.sampleStride = sizeof(NxU32);
		Desc.flags = NX_HF_NO_BOUNDARY_EDGES;
		Field = GSdk->createHeightField( Desc );
	}
	NxHeightFieldShapeDesc Shape;
	Shape.heightField = Field;
	Shape.shapeFlags = NX_SF_FEATURE_INDICES | NX_SF_VISUALIZATION;
	Shape.heightScale = 0.01f;
	Shape.rowScale = 1.28f;
	Shape.columnScale = -1.28f;
	Shape.meshFlags = 0;
	Shape.materialIndexHighBits = 0;
	Shape.holeMaterial = 2;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Shape );
	// (the field's middle under the scene's origin: rows run along x, columns along -z)
	Desc.globalPose.t.set( -8.0f * 1.28f, 0.0f, 8.0f * 1.28f );
	Scene->createActor( Desc );
}

/** Static ground of a kind for the rubbing cases, its top at height 0, of this material (the default one too). */
static void MakeRubGround( NxScene* Scene, int Kind, NxMaterial* Material, NxReal Friction )
{
	static bool bCooking = false;
	if( !bCooking )
	{
		COOKING(NxInitCooking)( NULL, &GOutput );
		bCooking = true;
	}
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setStaticFriction( Friction );
	Default->setDynamicFriction( Friction );
	Default->setRestitution( 0.0f );
	Default->setFrictionCombineMode( NX_CM_MULTIPLY );
	static const NxVec3 Slab[] =
	{
		NxVec3( -10.0f, -2.0f, -10.0f ), NxVec3( 10.0f, -2.0f, -10.0f ), NxVec3( 10.0f, -2.0f, 10.0f ), NxVec3( -10.0f, -2.0f, 10.0f ),
		NxVec3( -10.0f, 0.0f, -10.0f ), NxVec3( 10.0f, 0.0f, -10.0f ), NxVec3( 10.0f, 0.0f, 10.0f ), NxVec3( -10.0f, 0.0f, 10.0f ),
	};
	NxPlaneShapeDesc Plane;
	NxBoxShapeDesc GroundBox;
	NxConvexShapeDesc GroundHull;
	NxTriangleMeshShapeDesc GroundMesh;
	NxActorDesc GroundDesc;
	if( Kind == 1 )
	{
		MakeTerrain( Scene );
		return;
	}
	if( Kind == 0 )
	{
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Plane.materialIndex = Material->getMaterialIndex();
		GroundDesc.shapes.pushBack( &Plane );
	}
	else if( Kind == 3 )
	{
		GroundBox.dimensions.set( 10.0f, 1.0f, 10.0f );
		GroundBox.materialIndex = Material->getMaterialIndex();
		GroundDesc.shapes.pushBack( &GroundBox );
		GroundDesc.globalPose.t.set( 0.0f, -1.0f, 0.0f );
	}
	else if( Kind == 4 )
	{
		GroundHull.meshData = CookHull( Slab, 8 );
		GroundHull.materialIndex = Material->getMaterialIndex();
		GroundDesc.shapes.pushBack( &GroundHull );
	}
	else
	{
		static const NxU32 Tris[] = { 4, 6, 5,  4, 7, 6 };
		NxTriangleMeshDesc MeshDesc;
		MeshDesc.numVertices = 8;
		MeshDesc.numTriangles = 2;
		MeshDesc.pointStrideBytes = sizeof(NxVec3);
		MeshDesc.triangleStrideBytes = 3 * sizeof(NxU32);
		MeshDesc.points = Slab;
		MeshDesc.triangles = Tris;
		FMemoryStream MeshData;
		if( !COOKING(NxCookTriangleMesh)( MeshDesc, MeshData ) )
		{
			fprintf( stderr, "the ground did not cook\n" );
			exit( 2 );
		}
		GroundMesh.meshData = GSdk->createTriangleMesh( MeshData );
		GroundMesh.materialIndex = Material->getMaterialIndex();
		GroundDesc.shapes.pushBack( &GroundMesh );
	}
	Scene->createActor( GroundDesc );
}

static void RunStack( const char* Name, int Kind, NxReal LightMass, NxReal HeavyMass, NxU32 Iterations, bool bTerrain = false )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	if( bTerrain )
	{
		MakeTerrain( Scene );
	}
	else
	{
		MakeGround( Scene );
	}
	NxBoxShapeDesc FootBox;
	FootBox.dimensions.set( 0.12f, 0.1f, 0.19f );
	NxBodyDesc FootBody;
	FootBody.mass = LightMass;
	FootBody.massSpaceInertia.set( LightMass * 0.02f, LightMass * 0.02f, LightMass * 0.01f );
	FootBody.linearDamping = 0.01f;
	FootBody.angularDamping = 2.0f;
	FootBody.solverIterationCount = Iterations;
	FootBody.sleepLinearVelocity = 0.0f;
	FootBody.sleepAngularVelocity = 0.0f;
	NxActorDesc FootDesc;
	FootDesc.shapes.pushBack( &FootBox );
	FootDesc.body = &FootBody;
	FootDesc.density = 0.0f;
	FootDesc.globalPose.t.set( 0.0f, 0.1f, 0.0f );
	NxActor* Foot = Scene->createActor( FootDesc );
	NxSphereShapeDesc Ball;
	Ball.radius = 0.25f;
	NxBodyDesc Heavy;
	Heavy.mass = HeavyMass;
	Heavy.massSpaceInertia.set( HeavyMass * 0.03f, HeavyMass * 0.03f, HeavyMass * 0.03f );
	Heavy.linearDamping = 0.01f;
	Heavy.angularDamping = 2.0f;
	Heavy.solverIterationCount = Iterations;
	Heavy.sleepLinearVelocity = 0.0f;
	Heavy.sleepAngularVelocity = 0.0f;
	NxActorDesc HeavyDesc;
	HeavyDesc.shapes.pushBack( &Ball );
	HeavyDesc.body = &Heavy;
	HeavyDesc.density = 0.0f;
	HeavyDesc.globalPose.t.set( 0.0f, Kind == 1 ? 0.75f : Kind == 2 ? 0.9f : 0.45f, 0.0f );
	NxActor* Above = Scene->createActor( HeavyDesc );
	if( Kind == 2 )
	{
		// the heavy body sits on a ball joint a little above the light one, and may swing only a little
		NxD6JointDesc Joint;
		Joint.actor[0] = Above;
		Joint.actor[1] = Foot;
		Joint.setGlobalAnchor( NxVec3( 0.0f, 0.3f, 0.0f ) );
		Joint.setGlobalAxis( NxVec3( 0.0f, 1.0f, 0.0f ) );
		Joint.xMotion = Joint.yMotion = Joint.zMotion = NX_D6JOINT_MOTION_LOCKED;
		Joint.swing1Motion = Joint.swing2Motion = Joint.twistMotion = NX_D6JOINT_MOTION_LIMITED;
		Joint.swing1Limit.value = Joint.swing2Limit.value = 0.3f;
		Joint.twistLimit.low.value = -0.3f;
		Joint.twistLimit.high.value = 0.3f;
		Scene->createJoint( Joint );
	}
	if( Kind == 3 )
	{
		// (the heavy body alone, beside the light one)
		Foot->setGlobalPosition( NxVec3( 3.0f, 0.1f, 0.0f ) );
	}
	if( Kind == 4 || Kind == 5 )
	{
		// (the light body alone, pressed by a force as heavy as the other body, at its middle or off it)
		Above->setGlobalPosition( NxVec3( 3.0f, 0.45f, 0.0f ) );
	}
	for( int s=1; s<=80; s++ )
	{
		Foot->wakeUp();
		Above->wakeUp();
		if( Kind == 4 )
		{
			Foot->addForce( NxVec3( 0.0f, -HeavyMass * 20.8f, 0.0f ) );
		}
		if( Kind == 5 )
		{
			Foot->addForceAtLocalPos( NxVec3( 0.0f, -HeavyMass * 20.8f, 0.0f ), NxVec3( 0.05f, 0.1f, 0.08f ) );
		}
		Step( Scene, StepLength );
		const NxVec3 A = Foot->getGlobalPosition(), B = Above->getGlobalPosition();
		printf( "stack.%s %d %.4f %.4f %.4f %.4f\n", Name, s, A.y, Foot->getLinearVelocity().y, B.y, Above->getLinearVelocity().y );
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	From how far apart two things are held: a light box (or ball) put at a height above (or a depth in) the ground,
	a plane or a terrain's height field, and pressed down hard for one step. A ground that holds it lets it come
	down only by a share of the way to where it would rest; one that does not yet lets it fall freely.
-----------------------------------------------------------------------------*/

static void RunReach( const char* Name, bool bTerrain, bool bBall, NxReal Gap )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	if( bTerrain )
	{
		MakeTerrain( Scene );
	}
	else
	{
		MakeGround( Scene );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 0.12f, 0.1f, 0.19f );
	NxSphereShapeDesc Ball;
	Ball.radius = 0.1f;
	NxBodyDesc Body;
	Body.mass = 0.05f;
	Body.massSpaceInertia.set( 0.001f, 0.001f, 0.0005f );
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( bBall ? (NxShapeDesc*)&Ball : (NxShapeDesc*)&Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	// (a little off the middle of a cell of the height field)
	Desc.globalPose.t.set( 0.3f, 0.1f + Gap, 0.4f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=1; s<=4; s++ )
	{
		Actor->wakeUp();
		if( s == 1 )
		{
			Actor->addForce( NxVec3( 0.0f, -52.0f, 0.0f ) );
		}
		Step( Scene, StepLength );
		printf( "reach.%s %d %.4f %.4f\n", Name, s, Actor->getGlobalPosition().y, Actor->getLinearVelocity().y );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseReach()
{
	static const NxReal Gaps[] = { 0.03f, 0.01f, 0.002f, 0.0f, -0.002f, -0.01f, -0.02f, -0.025f, -0.03f, -0.04f, -0.048f };
	for( int i=0; i<(int)(sizeof(Gaps)/sizeof(Gaps[0])); i++ )
	{
		char Name[64];
		const int Mm = (int)( Gaps[i] * 1000.0f + ( Gaps[i] < 0.0f ? -0.5f : 0.5f ) );
		sprintf( Name, "plane.box.%s%d", Mm < 0 ? "in" : "out", Mm < 0 ? -Mm : Mm );
		RunReach( Name, false, false, Gaps[i] );
		sprintf( Name, "terrain.box.%s%d", Mm < 0 ? "in" : "out", Mm < 0 ? -Mm : Mm );
		RunReach( Name, true, false, Gaps[i] );
		sprintf( Name, "plane.ball.%s%d", Mm < 0 ? "in" : "out", Mm < 0 ? -Mm : Mm );
		RunReach( Name, false, true, Gaps[i] );
		sprintf( Name, "terrain.ball.%s%d", Mm < 0 ? "in" : "out", Mm < 0 ? -Mm : Mm );
		RunReach( Name, true, true, Gaps[i] );
	}
}

/*-----------------------------------------------------------------------------
	A body that stands on two driven wheels at the back and on its own hull at the front (a skid: a box under its
	nose), as a car stands whose front wheels hang over a hollow. Settled, then driven by a motor torque: how fast
	it pulls away, with a skid that slides freely or one that rubs, with the clamped tire model or without.
-----------------------------------------------------------------------------*/

/** What the hull and the ground push each other with, and where they touch. */
struct FSkidReport : public NxUserContactReport
{
	NxVec3	Force, Rub;
	int		NumPoints;
	NxVec3	Points[8];
	NxReal	Depths[8], Forces[8];
	virtual void onContactNotify( NxContactPair& Pair, NxU32 Events )
	{
		Force = Pair.sumNormalForce;
		Rub = Pair.sumFrictionForce;
		NumPoints = 0;
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
		{
			while( It.goNextPatch() )
			{
				while( It.goNextPoint() )
				{
					if( NumPoints < 8 )
					{
						Points[NumPoints] = It.getPoint();
						Depths[NumPoints] = It.getSeparation();
						Forces[NumPoints] = It.getPointNormalForce();
						NumPoints++;
					}
				}
			}
		}
	}
};
static FSkidReport GSkidReport;

static void RunSkid( const char* Name, NxReal Torque, NxU32 Flags, NxReal SkidFriction, NxReal Mass, bool bFourWheels, NxU32 Iterations = 8, bool bBelly = false )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxMaterialDesc Smooth;
	Smooth.dynamicFriction = Smooth.staticFriction = SkidFriction;
	Smooth.restitution = 0.0f;
	NxMaterial* SkidMaterial = Scene->createMaterial( Smooth );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.0f, 0.0f );
	NxBoxShapeDesc Skid;
	Skid.dimensions.set( 0.5f, 0.2f, 0.3f );
	// (its underside a little above where the wheels would hold the nose: it carries the front)
	Skid.localPose.t.set( 0.0f, bFourWheels ? -0.25f : -0.05f, 1.6f );
	if( bBelly )
	{
		// (a body on four driven wheels whose belly rests on the ground between them and carries a part of it)
		Skid.localPose.t.set( 0.0f, -0.494f, 0.0f );
	}
	Skid.materialIndex = SkidMaterial->getMaterialIndex();
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.shapes.pushBack( &Skid );
	const int NumWheels = bFourWheels ? 4 : 2;
	for( int w=0; w<NumWheels; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = 1000.0f;
		Wheels[w].suspension.damper = 60.0f;
		Wheels[w].inverseWheelMass = 5.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 6.8f : 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 6.8f : 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 1000000.0f : 20000.0f;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 2.0f : 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 1.2f : 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 1000000.0f : 12000.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, 0.0f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * 1.4f, Mass * 1.7f, Mass * 0.35f );
	Body.massLocalPose.t.set( 0.0f, 0.3f, 0.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.75f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	GSkidReport.Force.zero();
	GSkidReport.Rub.zero();
	GSkidReport.NumPoints = 0;
	Scene->setUserContactReport( &GSkidReport );
	Scene->setActorPairFlags( *Actor, *Scene->getActors()[0], NX_NOTIFY_ON_TOUCH | NX_NOTIFY_FORCES );
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=0; s<300; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	{
		NxWheelContactData Contact;
		Contact.contactForce = 0.0f;
		All[0]->getContact( Contact );
		printf( "skid.%s.rest 0 %.4f %.4f %.2f\n", Name, Actor->getGlobalPosition().y, Actor->getGlobalOrientation().getColumn(2).y, Contact.contactForce );
		// (where the wheel stands on its travel, and how low the skid's two lower edges are)
		const NxVec3 Front = Actor->getGlobalPose() * NxVec3( 0.0f, bBelly ? -0.694f : ( bFourWheels ? -0.45f : -0.25f ), bBelly ? 0.3f : 1.9f );
		const NxVec3 Back = Actor->getGlobalPose() * NxVec3( 0.0f, bBelly ? -0.694f : ( bFourWheels ? -0.45f : -0.25f ), bBelly ? -0.3f : 1.3f );
		printf( "skid.%s.stand 0 %.4f %.4f %.4f\n", Name, Contact.contactPosition, Front.y, Back.y );
		// (what the other wheel of the pair carries, and whether the body turns as it stands)
		NxWheelContactData Other;
		Other.contactForce = 0.0f;
		All[1]->getContact( Other );
		printf( "skid.%s.pair 0 %.2f %.4f %.4f\n", Name, Other.contactForce, Actor->getAngularVelocity().y, Actor->getLinearVelocity().x );
		// (what the hull carries)
		printf( "skid.%s.hull 0 %.2f\n", Name, GSkidReport.Force.magnitude() );
		// (PHYSCALL_TOUCH=1 lists the points: the 2.7 library reports the wheels' among them, and its hull's in the shape's own order)
		for( int p=0; getenv( "PHYSCALL_TOUCH" ) && p<GSkidReport.NumPoints; p++ )
		{
			fprintf( stderr, "TOUCH skid.%s %d at %.4f %.4f depth %.4f force %.2f\n", Name, p, GSkidReport.Points[p].x, GSkidReport.Points[p].z, GSkidReport.Depths[p], GSkidReport.Forces[p] );
		}
	}
	for( int s=1; s<=40; s++ )
	{
		for( int w=0; w<Count; w++ )
		{
			if( bBelly || All[w]->getLocalPosition().z < 0.0f )
			{
				All[w]->setMotorTorque( Torque * ( s < 10 ? 0.1f * (NxReal)s : 1.0f ) );
			}
		}
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		NxWheelContactData Contact;
		Contact.contactForce = Contact.longitudalSlip = Contact.longitudalImpulse = 0.0f;
		NxShape* Hit = All[0]->getContact( Contact );
		printf( "skid.%s.body %d %.4f %.4f %.4f %.4f\n", Name, s, V.z, V.y, W.x, Actor->getGlobalPosition().y );
		printf( "skid.%s.wheel %d %.4f %.4f %.3f %.2f\n", Name, s, All[0]->getAxleSpeed(), Hit ? Contact.longitudalSlip : 0.0f, Hit ? Contact.longitudalImpulse : 0.0f, Hit ? Contact.contactForce : 0.0f );
		// (what the hull is held up with, as a size: the two libraries sign it differently)
		printf( "skid.%s.held %d %.2f\n", Name, s, GSkidReport.Force.magnitude() );
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A car at rest: a body with a Scorpion's mass, inertia, centre of mass and wheels (the clamped tire model, weak
	springs with little damping, as the game gives them), dropped a little and left standing for six seconds, with
	the brake the game holds a standing car with or without it. Whether it comes to rest or keeps rocking on its
	springs, and how fast it then creeps.
-----------------------------------------------------------------------------*/

static void RunRock( const char* Name, NxReal Brake, NxReal Drop, NxU32 Flags, NxReal Damper, NxReal RiseAhead = 0.0f, NxReal RiseAside = 0.0f, NxReal Bump = 0.0f, bool bUpright = false )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	{
		// (ground that rises ahead of the car or to its side by so much per unit)
		NxPlaneShapeDesc Plane;
		Plane.normal.set( -RiseAside, 1.0f, -RiseAhead );
		Plane.normal.normalize();
		Plane.d = 0.0f;
		NxActorDesc GroundDesc;
		GroundDesc.shapes.pushBack( &Plane );
		Scene->createActor( GroundDesc );
	}
	if( Bump > 0.0f )
	{
		// (uneven ground: a slab that high under one front wheel, so that the car stands twisted, two wheels
		// across a diagonal carrying more than the other two)
		NxBoxShapeDesc Slab;
		Slab.dimensions.set( 0.5f, Bump, 0.5f );
		NxActorDesc SlabDesc;
		SlabDesc.shapes.pushBack( &Slab );
		SlabDesc.globalPose.t.set( -1.4386f, 0.0f, 0.437f );
		Scene->createActor( SlabDesc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.4f, 0.3f, 1.7f );
	Box.localPose.t.set( 0.0f, 1.2f, -0.9f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		const bool bFront = ( w & 2 ) != 0;
		Wheels[w].radius = 0.54f;
		Wheels[w].suspensionTravel = 0.8f;
		Wheels[w].suspension.spring = 100.0f;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].suspension.targetValue = 0.1f;
		Wheels[w].inverseWheelMass = 5.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = bFront ? 8.1f : 6.8062f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = bFront ? 8.1f : 6.8062f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 1000000.0f;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 1.2f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 1000000.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? -1.4386f : 1.4386f, -0.22f, bFront ? 0.437f : -2.2954f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 26.0777f;
	Body.massSpaceInertia.set( 49.3326f, 76.5189f, 36.8273f );
	Body.massLocalPose.t.set( 0.0f, -0.864f, -0.96f );
	Body.linearDamping = 0.01f;
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 1.25f + Drop, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( bUpright )
	{
		// (the joint the game keeps a car upright with: free to turn about the world's up, its two swings limited
		// to five degrees by a spring)
		NxD6JointDesc Joint;
		Joint.actor[0] = NULL;
		Joint.actor[1] = Actor;
		Joint.localAxis[0].set( 0.0f, 1.0f, 0.0f );
		Joint.localNormal[0].set( 0.0f, 0.0f, 1.0f );
		Joint.localAxis[1].set( 0.0f, 1.0f, 0.0f );
		Joint.localNormal[1].set( 0.0f, 0.0f, 1.0f );
		Joint.xMotion = Joint.yMotion = Joint.zMotion = NX_D6JOINT_MOTION_FREE;
		Joint.twistMotion = NX_D6JOINT_MOTION_FREE;
		Joint.swing1Motion = Joint.swing2Motion = NX_D6JOINT_MOTION_LIMITED;
		Joint.swing1Limit.value = Joint.swing2Limit.value = 5.0f * NxPi / 180.0f;
		Joint.swing1Limit.spring = Joint.swing2Limit.spring = 450.0f;
		Joint.swing1Limit.damping = Joint.swing2Limit.damping = 20.0f;
		Scene->createJoint( Joint );
	}
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=1; s<=330; s++ )
	{
		for( int w=0; w<Count; w++ )
		{
			All[w]->setBrakeTorque( Brake );
		}
		Actor->wakeUp();
		Step( Scene, StepLength );
		if( s % 5 == 0 )
		{
			const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
			NxWheelContactData Back, Front;
			Back.contactForce = Front.contactForce = 0.0f;
			NxShape* HitBack = All[0]->getContact( Back );
			NxShape* HitFront = All[2]->getContact( Front );
			printf( "rock.%s %d %.4f %.4f %.4f %.4f %.2f %.2f\n", Name, s, V.z, V.y, W.x, Actor->getGlobalPosition().y, HitBack ? Back.contactForce : 0.0f, HitFront ? Front.contactForce : 0.0f );
			// (what a rear tire reports while the car stands: its slips and what it gives along and across)
			printf( "rock.%s.tire %d %.4f %.4f %.4f %.4f %.4f\n", Name, s, HitBack ? Back.longitudalSlip : 0.0f, HitBack ? Back.lateralSlip : 0.0f,
				HitBack ? Back.longitudalImpulse : 0.0f, HitBack ? Back.lateralImpulse : 0.0f, V.x );
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A parked car bumped from behind: the car of "rock" (clamped tires, braked) left to stand, then a box driven into
	its back at a steady speed for a second (its velocity set every step, without gravity, as a hoverboard or a
	vehicle is driven), then let go. The box in a higher dominance group than the car, as the game puts a hoverboard
	(16) against a vehicle (15), or in the same group, as two vehicles. Where the car goes along its length.
-----------------------------------------------------------------------------*/

static void RunBump( const char* Name, NxReal PusherMass, NxReal Speed, NxDominanceGroup CarGroup, NxDominanceGroup PusherGroup, NxReal CarMass = 26.0777f, bool bTow = false, bool bLow = false )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Plane.d = 0.0f;
		NxActorDesc GroundDesc;
		GroundDesc.shapes.pushBack( &Plane );
		Scene->createActor( GroundDesc );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.4f, 0.3f, 1.7f );
	Box.localPose.t.set( 0.0f, 1.2f, -0.9f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		const bool bFront = ( w & 2 ) != 0;
		Wheels[w].radius = 0.54f;
		Wheels[w].suspensionTravel = 0.8f;
		Wheels[w].suspension.spring = 100.0f;
		Wheels[w].suspension.damper = 3.0f;
		Wheels[w].suspension.targetValue = 0.1f;
		Wheels[w].inverseWheelMass = 5.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_CLAMPED_FRICTION;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = bFront ? 8.1f : 6.8062f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = bFront ? 8.1f : 6.8062f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 1000000.0f;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 1.2f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 1000000.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? -1.4386f : 1.4386f, -0.22f, bFront ? 0.437f : -2.2954f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = CarMass;
	Body.massSpaceInertia.set( 49.3326f * CarMass / 26.0777f, 76.5189f * CarMass / 26.0777f, 36.8273f * CarMass / 26.0777f );
	Body.massLocalPose.t.set( 0.0f, -0.864f, -0.96f );
	Body.linearDamping = 0.01f;
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.dominanceGroup = CarGroup;
	Desc.globalPose.t.set( 0.0f, 1.3f, 0.0f );
	NxActor* Car = Scene->createActor( Desc );
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Car->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Car->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	NxActor* Pusher = NULL;
	NxReal CarStart = 0.0f;
	for( int s=1; s<=330; s++ )
	{
		for( int w=0; w<Count; w++ )
		{
			All[w]->setBrakeTorque( 5.0f );
		}
		Car->wakeUp();
		if( s == 120 )
		{
			// (the box at the height of the car's hull, its front a fifth of a unit behind the car's back)
			// (a low box goes under the car's back wheels: ground level, as thin as a hoverboard)
			const NxVec3 Back = bLow ? NxVec3( Car->getGlobalPosition().x + 1.4386f, 0.15f, Car->getGlobalPosition().z - 2.6f ) : Car->getGlobalPose() * NxVec3( 0.0f, 1.2f, -2.6f );
			CarStart = Car->getGlobalPosition().z;
			NxBodyDesc PusherBody;
			PusherBody.angularDamping = 0.0f;
			PusherBody.flags |= NX_BF_DISABLE_GRAVITY;
			Pusher = MakeBody( Scene, Back - NxVec3( 0.0f, 0.0f, 0.7f ), PusherMass, NxVec3( 0.2f, 0.2f, 0.2f ) * PusherMass, &PusherBody,
				bLow ? NxVec3( 0.5f, 0.15f, 0.5f ) : NxVec3( 0.5f, 0.25f, 0.5f ), PusherGroup );
			if( bTow )
			{
				// (the hoverboard's tow cable as the game makes it, AUTVehicle_Hoverboard::AttachTowCable: a joint from
				// the car's back to the box's front, its three linear motions limited, softly, to their distance when
				// made, collision between the two kept)
				NxD6JointDesc Tow;
				Tow.actor[0] = Car;
				Tow.actor[1] = Pusher;
				Tow.localAnchor[0].set( 0.0f, 1.2f, -2.6f );
				Tow.localAnchor[1].set( 0.0f, 0.0f, 0.5f );
				Tow.localAxis[0].set( 1.0f, 0.0f, 0.0f );
				Tow.localNormal[0].set( 0.0f, 1.0f, 0.0f );
				Tow.localAxis[1].set( 1.0f, 0.0f, 0.0f );
				Tow.localNormal[1].set( 0.0f, 1.0f, 0.0f );
				Tow.xMotion = Tow.yMotion = Tow.zMotion = NX_D6JOINT_MOTION_LIMITED;
				Tow.twistMotion = Tow.swing1Motion = Tow.swing2Motion = NX_D6JOINT_MOTION_FREE;
				Tow.linearLimit.value = 0.2f;
				Tow.linearLimit.spring = 30.0f;
				Tow.linearLimit.damping = 6.0f;
				Tow.jointFlags = NX_JF_COLLISION_ENABLED;
				Scene->createJoint( Tow );
			}
		}
		if( Pusher && s < 175 )
		{
			Pusher->setLinearVelocity( NxVec3( 0.0f, 0.0f, Speed ) );
			Pusher->setAngularVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
		}
		Step( Scene, StepLength );
		if( Pusher && s % 5 == 0 )
		{
			printf( "bump.%s %d %.3f %.3f %.3f\n", Name, s, Car->getGlobalPosition().z - CarStart, Car->getLinearVelocity().z, Pusher->getGlobalPosition().z - CarStart );
			if( bLow )
			{
				// (the car's height and its rise speed while the box passes under a wheel)
				printf( "bump.%s.rise %d %.3f %.3f\n", Name, s, Car->getGlobalPosition().y, Car->getLinearVelocity().y );
			}
			if( bTow )
			{
				// (how far the box's front is inside the car's back, and the car's rise speed)
				const NxVec3 BackNow = Car->getGlobalPose() * NxVec3( 0.0f, 1.2f, -2.6f );
				printf( "bump.%s.inside %d %.3f %.3f\n", Name, s, Pusher->getGlobalPosition().z + 0.5f - BackNow.z, Car->getLinearVelocity().y );
			}
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A small body on wheels (a hoverboard's mass, in a higher dominance group) standing on a parked car's roof,
	its wheels driven for a second: whether the car takes the push of the small body's wheels.
-----------------------------------------------------------------------------*/

static void RunRide( const char* Name, NxDominanceGroup CarGroup, NxDominanceGroup RiderGroup, NxReal Torque, NxReal CarMass = 26.0f )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Plane.d = 0.0f;
		NxActorDesc GroundDesc;
		GroundDesc.shapes.pushBack( &Plane );
		Scene->createActor( GroundDesc );
	}
	// the car: a box resting on the ground (no wheels of its own: what moves it here is the rider alone)
	NxBodyDesc CarBody;
	CarBody.angularDamping = 0.0f;
	NxActor* Car = MakeBody( Scene, NxVec3( 0.0f, 0.6f, 0.0f ), CarMass, NxVec3( 49.0f, 76.0f, 37.0f ) * ( CarMass / 26.0f ), &CarBody, NxVec3( 1.4f, 0.6f, 1.7f ), CarGroup );
	// the rider: a small box on four driven wheels, on the car's roof
	NxBoxShapeDesc Deck;
	Deck.dimensions.set( 0.3f, 0.05f, 0.6f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Deck );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.15f;
		Wheels[w].suspensionTravel = 0.2f;
		Wheels[w].suspension.spring = 20.0f;
		Wheels[w].suspension.damper = 1.0f;
		Wheels[w].inverseWheelMass = 5.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].longitudalTireForceFunction.extremumValue = Wheels[w].longitudalTireForceFunction.asymptoteValue = 2.0f;
		Wheels[w].lateralTireForceFunction.extremumValue = Wheels[w].lateralTireForceFunction.asymptoteValue = 2.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? -0.25f : 0.25f, 0.0f, ( w & 2 ) ? 0.5f : -0.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = 2.0f;
	Body.massSpaceInertia.set( 0.3f, 0.3f, 0.1f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.dominanceGroup = RiderGroup;
	Desc.globalPose.t.set( 0.0f, 1.2f + 0.35f, 0.0f );
	NxActor* Rider = Scene->createActor( Desc );
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Rider->getNbShapes() && Count<4; i++ )
	{
		if( Rider->getShapes()[i]->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Rider->getShapes()[i];
		}
	}
	for( int s=1; s<=150; s++ )
	{
		for( int w=0; w<Count; w++ )
		{
			All[w]->setMotorTorque( s > 60 && s <= 110 ? Torque : 0.0f );
		}
		Rider->wakeUp();
		Car->wakeUp();
		Step( Scene, StepLength );
		if( s % 5 == 0 )
		{
			printf( "ride.%s %d %.3f %.3f %.3f %.3f %.3f\n", Name, s, Car->getGlobalPosition().z, Car->getLinearVelocity().z, Car->getGlobalPosition().y, Rider->getGlobalPosition().z, Rider->getGlobalPosition().y );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseRide()
{
	RunRide( "dominated",	15,	16,	20.0f );
	RunRide( "equal",		15,	15,	20.0f );
	// (the body under the wheels in a higher group than the rider's, as a ragdoll's (20) under a hoverboard (16); light)
	RunRide( "over",		20,	16,	20.0f );
	RunRide( "over.light",	20,	16,	20.0f,	0.5f );
	RunRide( "equal.light",	15,	15,	20.0f,	0.5f );
	RunRide( "dominated.light",	15,	16,	20.0f,	0.5f );
}

static void CaseBump()
{
	//			name					pusher mass	speed	car group	pusher group
	RunBump( "board",					2.0f,		10.0f,	15,			16 );
	RunBump( "board.slow",				2.0f,		3.0f,	15,			16 );
	RunBump( "board.equal",				2.0f,		10.0f,	15,			15 );
	RunBump( "vehicle",					26.0f,		6.0f,	15,			15 );
	RunBump( "vehicle.slow",			26.0f,		2.0f,	15,			15 );
	// (a car of the mass of a Leviathan, by a hoverboard)
	RunBump( "board.heavy",				2.0f,		10.0f,	15,			16,			400.0f );
	// (the box on a tow cable from the car's back, driven into it: the game's towed hoverboard)
	RunBump( "tow.board",				2.0f,		10.0f,	15,			16,			26.0777f,	true );
	RunBump( "tow.board.heavy",			2.0f,		10.0f,	15,			16,			400.0f,		true );
	// (the box low, under a back wheel, at a towed board's speeds)
	RunBump( "under",					2.0f,		10.0f,	15,			16,			26.0777f,	false,	true );
	RunBump( "under.fast",				2.0f,		30.0f,	15,			16,			26.0777f,	false,	true );
}

/*-----------------------------------------------------------------------------
	The hoverboard's tow cable as the game makes it (AUTVehicle_Hoverboard::AttachTowCable, InitConstraint with a
	kinematic stand-in for the towing vehicle, moved to it every tick): a joint from the board's front to a point of
	the stand-in, its three linear motions limited, softly (spring 30, damper 6), to their distance when made. The
	board has the game's mass and inertia, in dominance group 16. Holding forward shortens the cable by 6 units a
	second (300 game units) to nothing.
	  shrink:	the cable shortened from 6 to nothing, nothing in the way
	  pull:		the stand-in driven away at 10 a second, the cable kept at 6
	  slack:	the board let go 2 beyond the cable's length
	  wall:		the stand-in's point half a unit inside a box (the towing vehicle's hull, as a Goliath's tow points are
				at its treads), the cable shortened to nothing: where the board comes to rest against the box, and how
				still. "dyn" makes the box a heavy body of group 15 that the stand-in follows, as the game's vehicle
-----------------------------------------------------------------------------*/

static void RunTow( const char* Name, int Mode, bool bDynamicWall = false, NxU32 Iterations = 8, NxReal StepLength = 0.018333f )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	const NxReal Speed = 6.0f;
	// the towing vehicle's hull, the cable's far end half a unit inside its face (x = 0)
	NxActor* Wall = NULL;
	if( Mode == 3 )
	{
		NxBoxShapeDesc Box;
		Box.dimensions.set( 2.0f, 1.0f, 2.0f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Box );
		Desc.globalPose.t.set( 2.0f, 0.0f, 0.0f );
		NxBodyDesc Body;
		if( bDynamicWall )
		{
			Body.mass = 400.0f;
			Body.massSpaceInertia.set( 500.0f, 700.0f, 500.0f );
			Body.angularDamping = 0.0f;
			Body.solverIterationCount = 8;
			Desc.body = &Body;
			Desc.density = 0.0f;
			Desc.dominanceGroup = 15;
		}
		Wall = Scene->createActor( Desc );
	}
	// the stand-in: a kinematic body without collision at the towing vehicle's place
	NxActor* Truck;
	{
		NxSphereShapeDesc Sphere;
		Sphere.radius = 1.0f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Sphere );
		Desc.flags |= NX_AF_DISABLE_COLLISION;
		NxBodyDesc Body;
		Body.flags |= NX_BF_KINEMATIC;
		Desc.body = &Body;
		Desc.density = 1.0f;
		Desc.globalPose.t.set( Mode == 3 ? 2.0f : 0.0f, 0.0f, 0.0f );
		Truck = Scene->createActor( Desc );
	}
	const NxVec3 TruckAnchor = Mode == 3 ? NxVec3( -1.5f, 0.0f, 0.0f ) : NxVec3( 0.0f, 0.0f, 0.0f );
	// the board: the game's mass and inertia, the cable at its front
	NxBodyDesc BoardBody;
	BoardBody.angularDamping = 0.0f;
	BoardBody.linearDamping = 0.01f;
	BoardBody.solverIterationCount = Iterations;
	const NxVec3 BoardAnchor( 0.6f, 0.0f, 0.0f );
	const NxReal Length = Mode == 2 ? 8.0f : 6.0f;
	NxActor* Board = MakeBody( Scene, NxVec3( ( Mode == 3 ? 0.5f : 0.0f ) - Length - BoardAnchor.x, 0.0f, 0.0f ), 12.8156f, NxVec3( 6.9861f, 12.3972f, 9.8470f ), &BoardBody,
		NxVec3( 0.6f, 0.1f, 0.3f ), 16 );
	NxD6JointDesc Tow;
	Tow.actor[0] = Board;
	Tow.actor[1] = Truck;
	Tow.localAnchor[0] = BoardAnchor;
	Tow.localAnchor[1] = TruckAnchor;
	Tow.localAxis[0].set( 1.0f, 0.0f, 0.0f );
	Tow.localNormal[0].set( 0.0f, 1.0f, 0.0f );
	Tow.localAxis[1].set( 1.0f, 0.0f, 0.0f );
	Tow.localNormal[1].set( 0.0f, 1.0f, 0.0f );
	Tow.xMotion = Tow.yMotion = Tow.zMotion = NX_D6JOINT_MOTION_LIMITED;
	Tow.twistMotion = Tow.swing1Motion = Tow.swing2Motion = NX_D6JOINT_MOTION_FREE;
	Tow.linearLimit.value = 6.0f;
	Tow.linearLimit.spring = 30.0f;
	Tow.linearLimit.damping = 6.0f;
	Tow.jointFlags = NX_JF_COLLISION_ENABLED;
	NxD6Joint* Joint = (NxD6Joint*)Scene->createJoint( Tow );
	NxReal Limit = 6.0f;
	NxReal TruckX = Truck->getGlobalPosition().x;
	for( int s=1; s<=240; s++ )
	{
		if( ( Mode == 0 || Mode == 3 ) && s > 10 && Limit > 0.0f )
		{
			// (the engine: CurrentTowDistance less the change speed times the frame, SetLinearLimitSize)
			Limit = NxMath::max( Limit - Speed * StepLength, 0.0f );
			NxD6JointDesc Desc;
			Joint->saveToDesc( Desc );
			Desc.linearLimit.value = Limit;
			Joint->loadFromDesc( Desc );
		}
		if( Mode == 1 && s > 10 )
		{
			TruckX += 10.0f * StepLength;
			NxMat34 Pose = Truck->getGlobalPose();
			Pose.t.x = TruckX;
			Truck->moveGlobalPose( Pose );
		}
		if( Mode == 3 && bDynamicWall )
		{
			// (the stand-in follows the vehicle, as MoveKinActorTransform puts it at the vehicle's place each tick)
			Truck->moveGlobalPose( Wall->getGlobalPose() );
		}
		Step( Scene, StepLength );
		if( s % 5 == 0 )
		{
			const NxVec3 A = Board->getGlobalPose() * BoardAnchor;
			const NxVec3 B = Truck->getGlobalPose() * TruckAnchor;
			printf( "tow.%s %d %.4f %.4f %.4f %.4f\n", Name, s, ( A - B ).magnitude(), Board->getLinearVelocity().x, Board->getGlobalPosition().x, Limit );
			if( Mode == 3 )
			{
				// (how far the board's front is inside the box's face, and the box's own place)
				printf( "tow.%s.inside %d %.4f %.4f %.4f\n", Name, s, Board->getGlobalPosition().x + 0.6f - ( Wall->getGlobalPosition().x - 2.0f ), Wall->getGlobalPosition().x, Board->getLinearVelocity().y );
			}
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A D6 joint's linear limit (probes/limit-linear.cpp): a body held by a joint to the world at the distance its limit
	allows, hard and soft, started beyond it, moving out from inside it, on a limit of no size, pressed out by a
	force or hanging under gravity, on one or two limited axes (the others free or locked).
-----------------------------------------------------------------------------*/

struct FLinLimitCase { const char* Name; NxU32 Iter; NxReal Mass, Spring, Damping, Restitution, Limit, Start, V0, Force; int Axes; NxReal Side; bool bGravity; };

static void RunLinLimit( const FLinLimitCase& C )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( C.bGravity ? NxVec3( 0.0f, -20.8f, 0.0f ) : NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	NxBodyDesc Body;
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.0f;
	Body.solverIterationCount = C.Iter;
	NxActor* Actor = MakeBody( Scene, NxVec3( -C.Start, C.Side, 0.0f ), C.Mass, NxVec3( 1.0f, 1.0f, 1.0f ), &Body, NxVec3( 0.1f, 0.1f, 0.1f ) );
	NxD6JointDesc D;
	D.actor[0] = Actor;
	D.actor[1] = NULL;
	D.localAxis[0].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[0].set( 0.0f, 1.0f, 0.0f );
	D.localAxis[1].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[1].set( 0.0f, 1.0f, 0.0f );
	// (Axes: 3 all three limited, 1 x alone with the others free, 2 x and y with z free, 4 x with the others locked)
	D.xMotion = NX_D6JOINT_MOTION_LIMITED;
	D.yMotion = C.Axes == 1 ? NX_D6JOINT_MOTION_FREE : C.Axes == 4 ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_LIMITED;
	D.zMotion = ( C.Axes == 1 || C.Axes == 2 ) ? NX_D6JOINT_MOTION_FREE : C.Axes == 4 ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_LIMITED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
	D.linearLimit.value = C.Limit;
	D.linearLimit.spring = C.Spring;
	D.linearLimit.damping = C.Damping;
	D.linearLimit.restitution = C.Restitution;
	Scene->createJoint( D );
	Actor->setLinearVelocity( NxVec3( -C.V0, 0.0f, 0.0f ) );
	for( int s=1; s<=60; s++ )
	{
		if( C.Force != 0.0f )
		{
			Actor->addForce( NxVec3( -C.Force, 0.0f, 0.0f ) );
		}
		Step( Scene, StepLength );
		if( s <= 20 || s % 5 == 0 )
		{
			const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity();
			printf( "linlimit.%s %d %.5f %.5f %.5f %.5f %.5f\n", C.Name, s, P.magnitude(), P.x, P.y, V.x, V.y );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseLinLimit()
{
	static const FLinLimitCase Cases[] =
	{
		//  name				iter	m		k		c		e		limit	start	v0		force	axes	side	gravity
		{ "soft.beyond",		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		0,		false },
		{ "soft.beyond.it1",	1,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		0,		false },
		{ "soft.beyond.light",	8,		1,		30,		6,		0,		6,		8,		0,		0,		3,		0,		false },
		{ "soft.beyond.stiff",	8,		12.8f,	300,	60,		0,		6,		8,		0,		0,		3,		0,		false },
		{ "soft.beyond.nodamp",	8,		12.8f,	30,		0,		0,		6,		8,		0,		0,		3,		0,		false },
		{ "soft.inside.fast",	8,		12.8f,	30,		6,		0,		6,		5,		5,		0,		3,		0,		false },
		{ "soft.inside.slow",	8,		12.8f,	30,		6,		0,		6,		5.99f,	0.3f,	0,		3,		0,		false },
		{ "soft.zero",			8,		12.8f,	30,		6,		0,		0,		2,		0,		0,		3,		0,		false },
		{ "soft.zero.out",		8,		12.8f,	30,		6,		0,		0,		0.0001f, 3,		0,		3,		0,		false },
		{ "soft.force",			8,		12.8f,	30,		6,		0,		6,		6,		0,		100,	3,		0,		false },
		{ "soft.hang",			8,		12.8f,	30,		6,		0,		1,		0,		0,		0,		3,		-1,		true },
		{ "soft.x",				8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		1,		1,		false },
		{ "soft.xy",			8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		2,		1,		false },
		{ "soft.xlocked",		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		4,		0,		false },
		{ "hard.beyond",		8,		12.8f,	0,		0,		0,		6,		7,		0,		0,		3,		0,		false },
		{ "hard.inside.fast",	8,		12.8f,	0,		0,		0,		6,		5,		5,		0,		3,		0,		false },
		{ "hard.inside.slow",	8,		12.8f,	0,		0,		0,		6,		5.99f,	0.3f,	0,		3,		0,		false },
		{ "hard.bounce",		8,		12.8f,	0,		0,		0.5f,	6,		5,		5,		0,		3,		0,		false },
		{ "hard.zero",			8,		12.8f,	0,		0,		0,		0,		2,		0,		0,		3,		0,		false },
		{ "hard.force",			8,		12.8f,	0,		0,		0,		6,		6,		0,		100,	3,		0,		false },
		{ "hard.hang",			8,		12.8f,	0,		0,		0,		1,		0,		0,		0,		3,		-1,		true },
		{ "hard.x",				8,		12.8f,	0,		0,		0,		6,		7,		0,		0,		1,		1,		false },
	};
	for( unsigned i=0; i<sizeof(Cases)/sizeof(Cases[0]); i++ )
	{
		RunLinLimit( Cases[i] );
	}
}

static void CaseTow()
{
	//		name			mode
	RunTow( "shrink",		0 );
	RunTow( "pull",			1 );
	RunTow( "slack",		2 );
	RunTow( "wall",			3 );
	RunTow( "wall.dyn",		3,	true );
	RunTow( "shrink.it4",	0,	false,	4 );
	RunTow( "pull.60",		1,	false,	8,	1.0f / 60.0f );
}

/*-----------------------------------------------------------------------------
	A ragdoll as the game makes it: the bodies, shapes, joints and pairs that do not collide of the player's
	character (the Necris Reaper, vCTF-Sandstorm) as the layer was given them when a feign death made the bodies
	move, read out with the layer's switch for it. Hard angular limits only: cones, hinges (one swing limited, the
	other and the twist locked) and twist ranges; no drive, no projection. The ground is a flat height field, as the
	level's terrain under the place. Each named body's height and distance from the hips, as it falls from standing
	and as it falls pushed (every body given 3 units a second sideways and 1 up, as a shot gives a death).
-----------------------------------------------------------------------------*/

struct FRagBody { const char* Name; NxReal Pose[7]; NxReal Mass; NxReal Inertia[3]; NxReal CMass[7]; NxReal LinDamp, AngDamp, MaxAng; NxU32 Iterations; NxReal SleepDamp; };
struct FRagShape { int Body; NxShapeType Type; NxReal Local[7]; NxReal Dims[3]; NxReal Material[3]; int FrictionCombine, RestitutionCombine; };
struct FRagJoint { int Actor0, Actor1; NxReal Anchor0[3], Axis0[3], Normal0[3], Anchor1[3], Axis1[3], Normal1[3]; int Motion[6]; NxReal Linear[4], Swing1[4], Swing2[4], TwistLow[4], TwistHigh[4]; };

static const FRagBody GRagBodies[] =
{
	{ "b_Hips", { 0.0f, 0.0f, 0.8764873f, 0.6959293f, -0.134296f, 0.6759499f, 0.2018382f }, 0.1321058f, { 0.003363979f, 0.003363979f, 0.003363979f }, { 0.01112748f, -0.008662017f, -0.001236248f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_LeftLegUpper", { 0.1011f, -0.0528f, 0.8759503f, 0.7748193f, -0.1186167f, -0.4814296f, -0.3921872f }, 0.08934381f, { 0.0009295295f, 0.003244249f, 0.003244249f }, { 0.18275f, -0.016125f, -0.01075f, 0.3826834f, 0.0f, 0.0f, 0.9238796f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightLegUpper", { -0.1012f, 0.0528f, 0.8770244f, -0.5895079f, 0.03480732f, 0.7633038f, 0.2619854f }, 0.08934381f, { 0.0009295295f, 0.003244249f, 0.003244249f }, { 0.18275f, -0.016125f, 0.005375f, 0.3826834f, 0.0f, 0.0f, 0.9238796f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_Spine", { 0.0029f, 0.0046f, 0.9775092f, 0.7059962f, -0.1331688f, 0.6477311f, 0.253535f }, 0.1273467f, { 0.00267599f, 0.003836924f, 0.003836925f }, { 0.03408103f, -0.01985925f, -3.444707e-06f, 0.0f, 0.0f, 0.0004742144f, 0.9999999f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_01", { 0.1879f, 0.1472f, 0.7987917f, 0.6686077f, -0.209952f, 0.6564015f, 0.2793225f }, 0.00395937f, { 2.27234e-05f, 3.671651e-05f, 2.235713e-05f }, { -0.1328003f, -0.01035483f, 0.01830189f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_05", { 0.0125f, 0.2387f, 0.7997233f, 0.7143041f, -0.05691262f, 0.6868079f, 0.12176f }, 0.003567381f, { 1.888815e-05f, 3.226352e-05f, 1.937609e-05f }, { -0.1328003f, -0.02110483f, -0.008573115f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_back_01", { -0.0058f, -0.192f, 0.8363425f, 0.7159243f, -0.0224712f, 0.6790756f, 0.1606354f }, 0.003555872f, { 1.799353e-05f, 3.087511e-05f, 1.932574e-05f }, { -0.1134972f, 0.00140195f, 0.01104589f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_back_04", { -0.1545f, -0.1145f, 0.8371319f, 0.6797391f, -0.1717464f, 0.6419457f, 0.310425f }, 0.003195233f, { 1.271751e-05f, 2.422604e-05f, 1.74323e-05f }, { -0.1134972f, 0.00140195f, -0.01045411f, 0.0f, 2.041066e-07f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_LeftLeg", { 0.3384f, 0.0377f, 0.484266f, 0.727878f, -0.2908753f, -0.5576898f, -0.2730701f }, 0.07764323f, { 0.0007619793f, 0.002248055f, 0.002248055f }, { 0.2424776f, 0.007266483f, -0.01673901f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightLeg", { -0.1795f, 0.2203f, 0.4484144f, -0.5508438f, 0.2128431f, 0.8068365f, 0.01684934f }, 0.07764323f, { 0.0007619793f, 0.002248055f, 0.002248055f }, { 0.2424776f, 0.007266483f, -0.01673901f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_Spine1", { 0.0178f, 0.0213f, 1.094543f, 0.7211076f, -0.1200577f, 0.6132023f, 0.2992875f }, 0.1393512f, { 0.003219466f, 0.00448615f, 0.00448615f }, { 0.02992712f, -0.002819454f, -3.42449e-06f, 0.0f, 0.0f, 0.0004968939f, 0.9999999f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_02", { 0.1764f, 0.1274f, 0.5694981f, 0.663868f, -0.2244889f, 0.6623384f, 0.2649379f }, 0.004075098f, { 2.195259e-05f, 3.771084e-05f, 2.516017e-05f }, { -0.1059253f, 0.0003951672f, 0.007551895f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_06", { 0.0009f, 0.2189f, 0.5704297f, 0.7128924f, -0.07248295f, 0.6893005f, 0.1067493f }, 0.004171017f, { 2.40818e-05f, 4.036972e-05f, 2.559361e-05f }, { -0.1059253f, -0.004979833f, -0.008573105f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_back_02", { -0.0232f, -0.2342f, 0.6142457f, 0.7255363f, -0.01550006f, 0.6618885f, 0.1877774f }, 0.00404443f, { 1.846221e-05f, 4.393357e-05f, 3.285203e-05f }, { -0.1349972f, 0.00140195f, 0.0110459f, 0.0f, 1.83031e-07f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_back_05", { -0.181f, -0.1519f, 0.615084f, 0.6770986f, -0.1397005f, 0.6473249f, 0.3209232f }, 0.003919971f, { 1.701753e-05f, 4.180145e-05f, 3.174468e-05f }, { -0.1349972f, 0.00140195f, 0.0002958958f, 0.0f, 1.811314e-07f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_LeftAnkle", { 0.4379f, -0.019f, 0.02160108f, -0.6243028f, 0.3319788f, 0.6243364f, 0.3320245f }, 0.05250329f, { 0.0008343664f, 0.0004546733f, 0.0008985329f }, { 0.08062501f, -0.0645f, 5.124557e-16f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightAnkle", { -0.3666f, 0.1215f, 0.02133632f, 0.6977816f, -0.1144737f, -0.6977777f, -0.1144671f }, 0.05250329f, { 0.0008343664f, 0.0004546733f, 0.0008985329f }, { 0.08062501f, -0.0645f, 5.124557e-16f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_Spine2", { 0.0489f, 0.0488f, 1.230819f, 0.7442249f, -0.1230159f, 0.5698426f, 0.3259996f }, 0.1710529f, { 0.00548028f, 0.00548028f, 0.00548028f }, { 0.102125f, 0.0f, -1.451284e-15f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_03", { 0.1718f, 0.1162f, 0.3587866f, 0.6608726f, -0.2331595f, 0.6657495f, 0.2562454f }, 0.003648613f, { 1.978747e-05f, 3.52454e-05f, 2.11781e-05f }, { -0.1059253f, 0.0003951652f, 0.01292689f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_07", { -0.0073f, 0.2097f, 0.3597381f, 0.7118826f, -0.08180851f, 0.6906387f, 0.09771755f }, 0.003924793f, { 2.193094e-05f, 3.789419e-05f, 2.344594e-05f }, { -0.1059252f, -0.004979833f, -0.008573106f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_back_03", { -0.0558f, -0.294f, 0.3588525f, 0.7246486f, 0.009816485f, 0.6383656f, 0.259379f }, 0.004493207f, { 2.313951e-05f, 5.065925e-05f, 3.72753e-05f }, { -0.1349972f, 0.00140195f, 0.0164209f, 0.0f, 1.883052e-07f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_back_06", { -0.2135f, -0.2117f, 0.3596904f, 0.6893534f, -0.06521921f, 0.6349398f, 0.342622f }, 0.004424586f, { 2.149697e-05f, 4.836318e-05f, 3.693927e-05f }, { -0.1349972f, 0.00140195f, 0.0002958958f, 0.0f, 1.846564e-07f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_LeftClav", { 0.1633f, 0.0256f, 1.386784f, -0.1426554f, 0.07134574f, -0.2008569f, 0.9665484f }, 0.04536694f, { 0.0004467497f, 0.0004467497f, 0.0004467497f }, { 0.1292533f, -0.01927949f, -0.03161221f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_Head", { 0.1916f, 0.1445f, 1.55724f, 0.557025f, -0.3627837f, 0.5377758f, 0.5185639f }, 0.04252628f, { 0.0003148331f, 0.0005182916f, 0.0005182916f }, { 0.03996474f, -0.01675441f, -2.382082e-09f, 0.0f, 0.0f, 0.06104859f, 0.9981348f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightClav", { 0.0391f, 0.1267f, 1.4091f, 0.3105431f, 0.93f, -0.1361773f, -0.1418407f }, 0.04536694f, { 0.0004467497f, 0.0004467497f, 0.0004467497f }, { 0.1292533f, -0.01927949f, 0.03288779f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_04", { 0.1708f, 0.1094f, 0.151791f, 0.6442078f, -0.2758835f, 0.6810837f, 0.2121548f }, 0.003896946f, { 2.09999e-05f, 3.906015e-05f, 2.48809e-05f }, { -0.1381753f, 0.01114517f, -0.003198116f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_reaper_cloth_front_08", { -0.0141f, 0.2058f, 0.1527731f, 0.7050076f, -0.1281928f, 0.6955513f, 0.05233838f }, 0.003893259f, { 2.051911e-05f, 3.68965e-05f, 2.3972e-05f }, { -0.1328003f, 0.01114517f, 0.007551885f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.02f, 0.01f, 7.0f, 8, 0.2f },
	{ "b_LeftArm", { 0.3095f, -0.0401f, 1.373826f, 0.3190461f, 0.4409538f, -0.03201075f, 0.8382986f }, 0.03944213f, { 0.0002231474f, 0.0005804417f, 0.0005804417f }, { 0.1988751f, -6.883057e-10f, -6.471574e-08f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_LeftShoulderPad", { 0.3316f, -0.0715f, 1.411457f, 0.137834f, 0.2194057f, -0.1622871f, 0.9521165f }, 0.04822978f, { 0.0006175119f, 0.0004391781f, 0.0008261169f }, { 0.1219435f, -0.01073813f, -0.008666753f, 0.03708913f, 0.1222376f, 0.04144494f, 0.9909413f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightArm", { -0.0842f, 0.2258f, 1.437915f, 0.4797151f, 0.76894f, -0.3487417f, 0.2387136f }, 0.03400427f, { 0.0001923823f, 0.0003683477f, 0.0003683477f }, { 0.215f, -8.009376e-10f, -7.048249e-08f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightShoulderPad", { -0.0924f, 0.2287f, 1.489791f, 0.861811f, -0.4878509f, 0.05399311f, 0.1279379f }, 0.02422682f, { 0.0001189995f, 0.0001841963f, 0.0002453901f }, { -0.11825f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_LeftForeArm", { 0.4898f, 0.0273f, 1.148899f, 0.5007115f, 0.2133515f, 0.4047561f, 0.7348073f }, 0.04516921f, { 0.0002931858f, 0.0007322101f, 0.0007322101f }, { 0.166625f, -3.484078e-09f, 1.297519e-08f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightForeArm", { -0.2102f, 0.3949f, 1.230166f, 0.906306f, -0.002112255f, 0.01892464f, 0.4221928f }, 0.04516921f, { 0.0002931858f, 0.0007322101f, 0.0007322101f }, { 0.166625f, -3.484078e-09f, 1.297519e-08f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_LeftHand", { 0.663f, 0.2682f, 1.17624f, -0.5793309f, -0.4391245f, 0.3370972f, 0.5982565f }, 0.02016456f, { 9.658079e-05f, 9.658079e-05f, 9.658079e-05f }, { 0.07907286f, -0.004024566f, -2.695763e-05f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
	{ "b_RightHand", { 0.0875f, 0.3986f, 1.240915f, 0.007823023f, -0.0001397365f, 0.01344725f, 0.9998789f }, 0.02016455f, { 9.658074e-05f, 9.658074e-05f, 9.658074e-05f }, { 0.07907289f, -0.004017923f, 2.518916e-05f, 0.0f, 0.0f, 0.0f, 1.0f }, 0.01f, 2.0f, 7.0f, 8, 0.2f },
};
static const FRagShape GRagShapes[] =
{
	{ 0, NX_SHAPE_SPHERE, { 0.01112748f, -0.008662017f, -0.001236248f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.2523107f, 0.0f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 1, NX_SHAPE_CAPSULE, { 0.18275f, -0.016125f, -0.01075f, -0.5f, 0.5f, 0.5f, 0.5f }, { 0.1442495f, 0.3225f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 2, NX_SHAPE_CAPSULE, { 0.18275f, -0.016125f, 0.005375f, -0.5f, 0.5f, 0.5f, 0.5f }, { 0.1442495f, 0.3225f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 3, NX_SHAPE_CAPSULE, { 0.03408103f, -0.01985925f, -3.444707e-06f, -3.660469e-10f, 3.656999e-10f, -0.7067714f, 0.707442f }, { 0.2050045f, 0.07525007f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 4, NX_SHAPE_BOX, { -0.1328003f, -0.01035483f, 0.01830189f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05629113f, 0.1185274f, 0.1173508f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 5, NX_SHAPE_BOX, { -0.1328003f, -0.02110483f, -0.008573115f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05023102f, 0.1155893f, 0.1173509f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 6, NX_SHAPE_BOX, { -0.1134972f, 0.00140195f, 0.01104589f, 0.4999999f, -0.4999999f, -0.5000001f, 0.5000001f }, { 0.05213817f, 0.1116347f, 0.1165601f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 7, NX_SHAPE_BOX, { -0.1134972f, 0.00140195f, -0.01045411f, 0.4999999f, -0.4999999f, -0.5000001f, 0.5000001f }, { 0.05273432f, 0.09570549f, 0.1165601f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 8, NX_SHAPE_CAPSULE, { 0.2424776f, 0.007266483f, -0.01673901f, 9.200203e-09f, -9.200205e-09f, -0.7071068f, 0.7071067f }, { 0.1400989f, 0.2569807f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 9, NX_SHAPE_CAPSULE, { 0.2424776f, 0.007266483f, -0.01673901f, 9.200203e-09f, -9.200205e-09f, -0.7071068f, 0.7071067f }, { 0.1400989f, 0.2569807f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 10, NX_SHAPE_CAPSULE, { 0.02992711f, -0.002819454f, -3.42449e-06f, -3.807715e-09f, 3.803933e-09f, -0.7067553f, 0.707458f }, { 0.214957f, 0.06777859f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 11, NX_SHAPE_BOX, { -0.1059253f, 0.0003951672f, 0.007551895f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05882808f, 0.1126956f, 0.1227258f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 12, NX_SHAPE_BOX, { -0.1059253f, -0.004979833f, -0.008573105f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05784941f, 0.1182127f, 0.1227258f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 13, NX_SHAPE_BOX, { -0.1349972f, 0.00140195f, 0.0110459f, 0.4999999f, -0.4999999f, -0.5000001f, 0.5000001f }, { 0.05231967f, 0.1046766f, 0.1470748f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 14, NX_SHAPE_BOX, { -0.1349972f, 0.00140195f, 0.0002958958f, 0.4999999f, -0.4999999f, -0.5000001f, 0.5000001f }, { 0.05160984f, 0.1017848f, 0.1470748f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 15, NX_SHAPE_BOX, { 0.08062501f, -0.0645f, 5.124557e-16f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.12175f, 0.191098f, 0.105625f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 16, NX_SHAPE_BOX, { 0.08062501f, -0.0645f, 5.124557e-16f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.12175f, 0.191098f, 0.105625f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 17, NX_SHAPE_SPHERE, { 0.102125f, 0.0f, -1.451284e-15f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.2830129f, 0.0f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 18, NX_SHAPE_BOX, { -0.1059253f, 0.0003951652f, 0.01292689f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.04849378f, 0.1179755f, 0.1227258f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 19, NX_SHAPE_BOX, { -0.1059252f, -0.004979833f, -0.008573106f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05347687f, 0.1179136f, 0.1227258f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 20, NX_SHAPE_BOX, { -0.1349972f, 0.00140195f, 0.0164209f, 0.4999999f, -0.4999999f, -0.5000001f, 0.5000001f }, { 0.05706811f, 0.1104214f, 0.1470748f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 21, NX_SHAPE_BOX, { -0.1349972f, 0.00140195f, 0.0002958958f, 0.4999999f, -0.4999999f, -0.5000001f, 0.5000001f }, { 0.0584373f, 0.105644f, 0.1470748f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 22, NX_SHAPE_SPHERE, { 0.1292533f, -0.01927949f, -0.03161221f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.1569034f, 0.0f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 23, NX_SHAPE_CAPSULE, { 0.03996474f, -0.01675441f, -2.382082e-09f, -0.5295916f, 0.4685431f, 0.5295917f, 0.4685431f }, { 0.121682f, 0.07574587f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 24, NX_SHAPE_SPHERE, { 0.1292533f, -0.01927949f, 0.03288779f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.1569034f, 0.0f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 25, NX_SHAPE_BOX, { -0.1381753f, 0.01114517f, -0.003198116f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05123847f, 0.116366f, 0.1285643f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 26, NX_SHAPE_BOX, { -0.1328003f, 0.01114517f, 0.007551885f, -0.5000001f, 0.5000001f, 0.4999999f, -0.4999999f }, { 0.05409303f, 0.113513f, 0.1246831f }, { 0.1f, 0.1f, 0.3f }, 2, 3 },
	{ 27, NX_SHAPE_CAPSULE, { 0.1988751f, -6.883057e-10f, -6.471574e-08f, -0.5000001f, -0.5f, -0.5f, 0.5000001f }, { 0.1063728f, 0.1649445f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 28, NX_SHAPE_BOX, { 0.1159076f, 0.07013477f, -0.002592716f, -0.2321665f, 0.1030949f, -0.01725218f, 0.9670432f }, { 0.1386721f, 0.1269631f, 0.06050064f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 28, NX_SHAPE_BOX, { 0.1276368f, -0.08702078f, -0.01439604f, 0.3309511f, 0.1168124f, 0.05824053f, 0.934577f }, { 0.1455678f, 0.1247913f, 0.06216619f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 29, NX_SHAPE_CAPSULE, { 0.215f, -8.009376e-10f, -7.048249e-08f, -0.5000001f, -0.5f, -0.5f, 0.5000001f }, { 0.1063728f, 0.09716265f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 30, NX_SHAPE_BOX, { -0.11825f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.1386721f, 0.105625f, 0.05982502f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 31, NX_SHAPE_CAPSULE, { 0.166625f, -3.484078e-09f, 1.297519e-08f, 0.5f, 0.5f, 0.5f, -0.5f }, { 0.1139371f, 0.1665616f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 32, NX_SHAPE_CAPSULE, { 0.166625f, -3.484078e-09f, 1.297519e-08f, 0.5f, 0.5f, 0.5f, -0.5f }, { 0.1139371f, 0.1665616f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 33, NX_SHAPE_SPHERE, { 0.07907286f, -0.004024566f, -2.695763e-05f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.1094261f, 0.0f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
	{ 34, NX_SHAPE_SPHERE, { 0.07907289f, -0.004017923f, 2.518916e-05f, 0.0f, 0.0f, 0.0f, 1.0f }, { 0.1094261f, 0.0f, 0.0f }, { 1.2f, 1.2f, 0.3f }, 2, 3 },
};
static const FRagJoint GRagJoints[] =
{
	{ 0, 1, { 7.256418e-14f, -2.154236e-07f, 0.1141059f }, { -0.9161018f, -0.3789953f, 0.1308438f }, { -0.3844367f, 0.9229719f, -0.01819854f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.3490658f, 0.0f, 0.0f, 0.0f }, { 1.047198f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 1, 8, { 0.4668008f, 1.461774e-07f, -1.042855e-07f }, { 0.4718892f, 0.8816579f, -2.79055e-07f }, { -0.8816579f, 0.4718892f, 1.60875e-07f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 0, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.8726646f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 8, 15, { 0.4766209f, -8.21474e-08f, 1.240268e-08f }, { 0.9781666f, -0.1738506f, 0.1138682f }, { 0.1685965f, 0.9841869f, 0.05432649f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 0, 2, { 5.056578e-14f, 1.182903e-07f, -0.1141059f }, { -0.8947266f, -0.42678f, -0.1316185f }, { -0.4318548f, 0.901872f, 0.01132818f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.3490658f, 0.0f, 0.0f, 0.0f }, { 1.047198f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 2, 9, { 0.4668007f, 8.895423e-08f, 8.778992e-09f }, { 0.4564307f, 0.8897589f, -6.198076e-09f }, { -0.8897589f, 0.4564307f, 1.163004e-08f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 0, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.8726646f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 9, 16, { 0.476621f, 7.561341e-08f, 1.99007e-08f }, { 0.9781667f, -0.1738503f, -0.1138685f }, { 0.1685961f, 0.9841869f, -0.05432636f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 0, 3, { 0.101067f, 0.004593578f, 1.274057e-08f }, { 0.9999997f, -0.0007950504f, -2.81129e-09f }, { 0.0007950504f, 0.9999997f, 4.291542e-06f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f }, { -0.2617994f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f } },
	{ 3, 10, { 0.1191429f, 0.0001130015f, -1.232947e-10f }, { 0.9961947f, 0.08715572f, -2.369902e-07f }, { -0.08715572f, 0.9961947f, -4.447204e-08f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f }, { -0.2617994f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f } },
	{ 10, 17, { 0.1424716f, 0.000141589f, -1.533636e-09f }, { 0.9961947f, -0.08715571f, -2.064286e-08f }, { 0.08715571f, 0.9961947f, 2.1535e-12f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f }, { -0.2617994f, 0.0f, 0.0f, 0.0f }, { 0.2617994f, 0.0f, 0.0f, 0.0f } },
	{ 17, 22, { 0.1770714f, 0.007917784f, 0.08085251f }, { 0.0f, -1.744396e-06f, 1.0f }, { 0.0007962305f, -0.9999996f, -1.744396e-06f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.1745329f, 0.0f, 0.0f, 0.0f }, { 0.1745329f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 22, 27, { 0.1607553f, -7.244686e-07f, -5.777537e-08f }, { 0.7278731f, -0.01952505f, -0.6854339f }, { -0.01707906f, 0.9987682f, -0.04658711f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.6981317f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 27, 31, { 0.2960623f, 1.84331e-09f, 2.649217e-08f }, { 0.4798966f, 0.877325f, -2.575326e-08f }, { -0.877325f, 0.4798966f, 3.915914e-08f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 0, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.8726646f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 31, 33, { 0.2978754f, -2.533e-08f, -1.189829e-07f }, { 0.9230132f, -0.1200046f, -0.3655758f }, { 0.3626983f, -0.0457952f, 0.9307807f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.3490658f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 22, 28, { 0.1694159f, -0.01737273f, 0.04874565f }, { 0.8683472f, -0.01653152f, -0.4956811f }, { -0.02410927f, 0.9968557f, -0.07548151f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 17, 23, { 0.3695676f, -0.03397848f, -2.217945e-07f }, { 0.9913405f, 0.131317f, -7.345764e-07f }, { -0.131317f, 0.9913405f, 3.794633e-07f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -1.22173f, 0.0f, 0.0f, 0.0f }, { 1.22173f, 0.0f, 0.0f, 0.0f } },
	{ 17, 24, { 0.1770713f, 0.007917336f, -0.08085245f }, { 0.0f, -2.817338e-06f, -1.0f }, { 0.0007959921f, -0.9999996f, 2.817338e-06f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.1745329f, 0.0f, 0.0f, 0.0f }, { 0.1745329f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 24, 29, { 0.1607553f, -8.57004e-09f, -2.123735e-07f }, { 0.7513536f, -0.01791775f, 0.6596565f }, { -0.01708332f, 0.9987682f, 0.04658681f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.6981317f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 29, 32, { 0.2960624f, -5.473216e-09f, -1.111219e-07f }, { 0.4951349f, 0.8688161f, -1.468642e-07f }, { -0.8688161f, 0.4951349f, 5.836586e-08f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 0, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.8726646f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 32, 34, { 0.2978754f, -5.43757e-08f, 9.871575e-08f }, { 0.923013f, -0.1200048f, 0.3655759f }, { 0.3626984f, -0.04579496f, -0.9307806f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 0 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.3490658f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	{ 24, 30, { 0.1694077f, -0.0173723f, -0.04874494f }, { -0.8683459f, 0.01652704f, -0.4956834f }, { 0.02411296f, -0.9968557f, -0.07547855f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 0, 4, { -0.05523679f, -0.22407f, 0.09893794f }, { 0.9999999f, -1.403656e-06f, 1.541523e-06f }, { 1.714448e-06f, 0.9743701f, -0.2249508f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.7853982f, 0.0f, 0.0f, 0.0f }, { 0.7853982f, 0.0f, 0.0f, 0.0f } },
	{ 4, 11, { -0.2304371f, 0.0f, -7.688999e-08f }, { 0.9990483f, 0.0436196f, -9.493954e-08f }, { -0.04361961f, 0.9990482f, -3.400332e-06f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 11, 18, { -0.2110571f, 4.1008e-08f, -8.201599e-08f }, { 0.9996574f, 0.02617728f, -1.259423e-09f }, { -0.02617729f, 0.9996573f, -4.211229e-07f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 18, 25, { -0.2071108f, -6.1512e-08f, 1.5378e-08f }, { 0.9914449f, 0.1305264f, -9.048324e-07f }, { -0.1305264f, 0.9914448f, -1.593398e-08f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 0, 5, { -0.05523662f, -0.2240695f, -0.09894367f }, { 0.9999999f, -1.130863e-06f, -1.450841e-06f }, { 1.428246e-06f, 0.9743701f, 0.2249507f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.7853982f, 0.0f, 0.0f, 0.0f }, { 0.7853982f, 0.0f, 0.0f, 0.0f } },
	{ 5, 12, { -0.2304371f, -1.0252e-07f, -5.946159e-07f }, { 0.9990482f, 0.04362012f, 5.903786e-08f }, { -0.04362012f, 0.9990482f, -3.358553e-06f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 12, 19, { -0.211057f, 2.0504e-08f, -5.126e-08f }, { 0.9996572f, 0.02617723f, -8.62363e-08f }, { -0.02617723f, 0.9996574f, -5.49191e-07f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 19, 26, { -0.2071109f, -2.0504e-08f, -2.563e-08f }, { 0.991445f, 0.1305264f, -8.970433e-07f }, { -0.1305264f, 0.9914448f, -1.206261e-08f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 0, 6, { -0.05673834f, 0.1681148f, 0.08385066f }, { 0.9945217f, -0.1020521f, -0.02262262f }, { 0.1045295f, 0.9709476f, 0.2152542f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.7853982f, 0.0f, 0.0f, 0.0f }, { 0.7853982f, 0.0f, 0.0f, 0.0f } },
	{ 6, 13, { -0.2267329f, 0.0f, 8.201599e-08f }, { 0.9980211f, -0.05230415f, 0.03489927f }, { 0.0532304f, 0.9982394f, -0.02616099f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 13, 20, { -0.2643083f, 0.0f, -6.407499e-09f }, { 0.9899288f, -0.1391253f, 0.02617682f }, { 0.1406422f, 0.9876018f, -0.06973254f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 0, 7, { -0.05673801f, 0.1681152f, -0.08384954f }, { 0.9945217f, -0.1020521f, 0.02262259f }, { 0.1045295f, 0.9709476f, -0.2152542f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.7853982f, 0.0f, 0.0f, 0.0f }, { 0.7853982f, 0.0f, 0.0f, 0.0f } },
	{ 7, 14, { -0.2267328f, 2.173424e-06f, -9.334445e-06f }, { 0.9980212f, -0.05230357f, -0.03489945f }, { 0.05322982f, 0.9982394f, 0.02616084f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
	{ 14, 21, { -0.2643084f, -2.0504e-07f, 1.949161e-06f }, { 0.9899287f, -0.139126f, -0.02617687f }, { 0.1406428f, 0.9876018f, 0.06973264f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0, 0, 0, 1, 1, 1 }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f }, { 1.570796f, 0.0f, 0.0f, 0.0f }, { -0.5235988f, 0.0f, 0.0f, 0.0f }, { 0.5235988f, 0.0f, 0.0f, 0.0f } },
};
// the pairs of bodies that do not collide
static const unsigned char GRagApart[][2] =
{
	{ 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 4 }, { 0, 5 }, { 0, 6 }, { 0, 7 }, { 0, 10 }, { 0, 17 }, { 0, 28 }, { 0, 30 }, { 1, 2 },
	{ 1, 3 }, { 1, 8 }, { 1, 10 }, { 1, 28 }, { 1, 30 }, { 2, 3 }, { 2, 9 }, { 2, 10 }, { 2, 28 }, { 2, 30 }, { 3, 10 }, { 3, 17 },
	{ 3, 28 }, { 3, 30 }, { 4, 11 }, { 4, 28 }, { 4, 30 }, { 5, 12 }, { 5, 28 }, { 5, 30 }, { 6, 13 }, { 6, 28 }, { 6, 30 }, { 7, 14 },
	{ 7, 28 }, { 7, 30 }, { 8, 15 }, { 8, 28 }, { 8, 30 }, { 9, 16 }, { 9, 28 }, { 9, 30 }, { 10, 17 }, { 10, 22 }, { 10, 24 }, { 10, 28 },
	{ 10, 30 }, { 11, 18 }, { 11, 28 }, { 11, 30 }, { 12, 19 }, { 12, 28 }, { 12, 30 }, { 13, 20 }, { 13, 28 }, { 13, 30 }, { 14, 21 }, { 14, 28 },
	{ 14, 30 }, { 15, 28 }, { 15, 30 }, { 16, 28 }, { 16, 30 }, { 17, 22 }, { 17, 23 }, { 17, 24 }, { 17, 27 }, { 17, 28 }, { 17, 29 }, { 17, 30 },
	{ 18, 25 }, { 18, 28 }, { 18, 30 }, { 19, 26 }, { 19, 28 }, { 19, 30 }, { 20, 28 }, { 20, 30 }, { 21, 28 }, { 21, 30 }, { 22, 27 }, { 22, 28 },
	{ 22, 30 }, { 23, 28 }, { 23, 30 }, { 24, 28 }, { 24, 29 }, { 24, 30 }, { 25, 28 }, { 25, 30 }, { 26, 28 }, { 26, 30 }, { 27, 28 }, { 27, 30 },
	{ 27, 31 }, { 28, 29 }, { 28, 30 }, { 28, 31 }, { 28, 32 }, { 28, 33 }, { 28, 34 }, { 29, 30 }, { 29, 32 }, { 30, 31 }, { 30, 32 }, { 30, 33 },
	{ 30, 34 }, { 31, 33 }, { 32, 34 },
};

static NxMat34 RagPose( const NxReal* P )
{
	NxQuat Q;
	Q.setXYZW( P[3], P[4], P[5], P[6] );
	Q.normalize();
	return NxMat34( NxMat33( Q ), NxVec3( P[0], P[1], P[2] ) );
}

static void RagLimit( NxJointLimitSoftDesc& Out, const NxReal* L )
{
	Out.value = L[0];
	Out.restitution = L[1];
	Out.spring = L[2];
	Out.damping = L[3];
}

/**
 * How a death animation holds the ragdoll (UTPawn's PlayDying): the hips on a joint to the world whose linear and slerp
 * drives pull them to the animated bone (URB_BodyInstance::EnableBoneSpring: spring 10,000, damper 500, the world's side
 * of the joint moved every frame), the other joints' twist and swing drives pulling to the pose (50 and 1).
 */
enum ERagHold { RH_None, RH_Still, RH_Topple, RH_Turn, RH_Release };

/** Where the held hips are asked to be at a step: as they are (pushed there, or let go after 40 steps), toppled over the feet, or turned on the spot. */
static void RagHoldTarget( ERagHold Hold, int StepNumber, const NxMat34& Start, NxMat34& Out )
{
	const NxReal Share = NxMath::min( 1.0f, StepNumber / 60.0f );
	const NxReal Angle = Hold == RH_Topple ? 1.5f * Share * Share : Hold == RH_Turn ? 1.5f * Share : 0.0f;
	NxQuat Turn;
	Turn.fromAngleAxisFast( Angle, Hold == RH_Turn ? NxVec3( 0.0f, 0.0f, 1.0f ) : NxVec3( 1.0f, 0.0f, 0.0f ) );
	const NxMat33 R( Turn );
	Out.M.multiply( R, Start.M );
	Out.t = Hold == RH_Topple ? R * Start.t : Start.t;
	Out.t.z = NxMath::max( Out.t.z, 0.2f );
}

/** One rotation in the frame of another. */
static NxMat33 RagBetween( const NxMat33& From, const NxMat33& To )
{
	NxMat33 Rel;
	for( int c=0; c<3; c++ )
	{
		const NxVec3 V = To.getColumn( c );
		Rel.setColumn( c, NxVec3( From.getColumn( 0 ).dot( V ), From.getColumn( 1 ).dot( V ), From.getColumn( 2 ).dot( V ) ) );
	}
	return Rel;
}

/** The turn, in degrees, from one rotation to another. */
static NxReal RagTurn( const NxMat33& From, const NxMat33& To )
{
	const NxMat33 Rel = RagBetween( From, To );
	const NxReal Cos = 0.5f * ( Rel(0,0) + Rel(1,1) + Rel(2,2) - 1.0f );
	return NxMath::radToDeg( NxMath::acos( NxMath::max( -1.0f, NxMath::min( 1.0f, Cos ) ) ) );
}

static void RunRagdoll( const char* Name, const NxVec3& Push, int Ground = 0, bool bHipsOnly = false, ERagHold Hold = RH_None )
{
	const NxReal StepLength = 0.01833333f;
	NxScene* Scene = MakeScene( Ground == 3 ? NxVec3( 0.0f, 0.0f, 0.0f ) : NxVec3( 0.0f, 0.0f, -20.8f ), StepLength, 2 );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setStaticFriction( 0.7f );
	Default->setDynamicFriction( 0.7f );
	Default->setRestitution( 0.3f );
	if( Ground == 1 )
	{
		// (a plane)
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 0.0f, 1.0f );
		Plane.d = -0.04f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		Scene->createActor( Desc );
	}
	else if( Ground == 2 )
	{
		// (a triangle mesh, as a level's own geometry: two triangles)
		static NxTriangleMesh* Mesh = NULL;
		if( !Mesh )
		{
			COOKING(NxInitCooking)( NULL, &GOutput );
			static const NxVec3 Points[] = { NxVec3( -4.0f, -4.0f, -0.04f ), NxVec3( 4.0f, -4.0f, -0.04f ), NxVec3( 4.0f, 4.0f, -0.04f ), NxVec3( -4.0f, 4.0f, -0.04f ) };
			static const NxU32 Tris[] = { 0, 1, 2,  0, 2, 3 };
			NxTriangleMeshDesc MeshDesc;
			MeshDesc.numVertices = 4;
			MeshDesc.numTriangles = 2;
			MeshDesc.pointStrideBytes = sizeof(NxVec3);
			MeshDesc.triangleStrideBytes = 3 * sizeof(NxU32);
			MeshDesc.points = Points;
			MeshDesc.triangles = Tris;
			FMemoryStream MeshData;
			if( !COOKING(NxCookTriangleMesh)( MeshDesc, MeshData ) )
			{
				fprintf( stderr, "the ground did not cook\n" );
				exit( 2 );
			}
			Mesh = GSdk->createTriangleMesh( MeshData );
		}
		NxTriangleMeshShapeDesc Shape;
		Shape.meshData = Mesh;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Shape );
		Scene->createActor( Desc );
	}
	else if( Ground == 0 )
	{
		// (the level's terrain: a flat height field under the place, its height axis turned to the world's z)
		static NxHeightField* Field = NULL;
		if( !Field )
		{
			static NxHeightFieldSample Samples[17 * 17];
			memset( Samples, 0, sizeof(Samples) );
			for( int i=0; i<17*17; i++ )
			{
				Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
			}
			NxHeightFieldDesc Desc;
			Desc.nbColumns = 17;
			Desc.nbRows = 17;
			Desc.samples = Samples;
			Desc.sampleStride = sizeof(NxU32);
			Desc.flags = NX_HF_NO_BOUNDARY_EDGES;
			Field = GSdk->createHeightField( Desc );
		}
		NxHeightFieldShapeDesc Shape;
		Shape.heightField = Field;
		Shape.shapeFlags = NX_SF_FEATURE_INDICES | NX_SF_VISUALIZATION;
		Shape.heightScale = 0.01f;
		Shape.rowScale = 0.32f;
		Shape.columnScale = -0.32f;
		Shape.holeMaterial = 2;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Shape );
		NxMat33 Up;
		Up.setColumn( 0, NxVec3( 1.0f, 0.0f, 0.0f ) );
		Up.setColumn( 1, NxVec3( 0.0f, 0.0f, 1.0f ) );
		Up.setColumn( 2, NxVec3( 0.0f, -1.0f, 0.0f ) );
		Desc.globalPose = NxMat34( Up, NxVec3( -8.0f * 0.32f, -8.0f * 0.32f, -0.04f ) );
		Scene->createActor( Desc );
	}
	const int NumBodies = sizeof(GRagBodies) / sizeof(GRagBodies[0]);
	NxActor* Bodies[NumBodies];
	for( int b=0; b<NumBodies; b++ )
	{
		const FRagBody& R = GRagBodies[b];
		NxActorDesc Desc;
		NxBoxShapeDesc Boxes[2];
		NxSphereShapeDesc Spheres[2];
		NxCapsuleShapeDesc Capsules[2];
		int NumBoxes = 0, NumSpheres = 0, NumCapsules = 0;
		for( unsigned s=0; s<sizeof(GRagShapes)/sizeof(GRagShapes[0]); s++ )
		{
			const FRagShape& S = GRagShapes[s];
			if( S.Body != b )
			{
				continue;
			}
			NxMaterialDesc Mat;
			Mat.staticFriction = S.Material[0];
			Mat.dynamicFriction = S.Material[1];
			Mat.restitution = S.Material[2];
			Mat.frictionCombineMode = (NxCombineMode)S.FrictionCombine;
			Mat.restitutionCombineMode = (NxCombineMode)S.RestitutionCombine;
			const NxMaterialIndex Index = Scene->createMaterial( Mat )->getMaterialIndex();
			NxShapeDesc* Shape;
			if( S.Type == NX_SHAPE_BOX )
			{
				Boxes[NumBoxes].dimensions.set( S.Dims[0], S.Dims[1], S.Dims[2] );
				Shape = &Boxes[NumBoxes++];
			}
			else if( S.Type == NX_SHAPE_SPHERE )
			{
				Spheres[NumSpheres].radius = S.Dims[0];
				Shape = &Spheres[NumSpheres++];
			}
			else
			{
				Capsules[NumCapsules].radius = S.Dims[0];
				Capsules[NumCapsules].height = S.Dims[1];
				Shape = &Capsules[NumCapsules++];
			}
			Shape->localPose = RagPose( S.Local );
			Shape->materialIndex = Index;
			Desc.shapes.pushBack( Shape );
		}
		NxBodyDesc Body;
		Body.mass = R.Mass;
		Body.massSpaceInertia.set( R.Inertia[0], R.Inertia[1], R.Inertia[2] );
		Body.massLocalPose = RagPose( R.CMass );
		Body.linearDamping = R.LinDamp;
		Body.angularDamping = R.AngDamp;
		Body.maxAngularVelocity = R.MaxAng;
		Body.solverIterationCount = R.Iterations;
		Body.sleepDamping = R.SleepDamp;
		Body.flags |= NX_BF_ENERGY_SLEEP_TEST;
		Body.linearVelocity = ( b == 0 || !bHipsOnly ) ? Push : NxVec3( 0.0f, 0.0f, 0.0f );
		Desc.body = &Body;
		Desc.density = 0.0f;
		Desc.dominanceGroup = 20;
		Desc.globalPose = RagPose( R.Pose );
		Desc.globalPose.t.x += GShift;
		Bodies[b] = Scene->createActor( Desc );
		if( !Bodies[b] )
		{
			fprintf( stderr, "ragdoll: no body %s\n", R.Name );
			exit( 2 );
		}
	}
	for( unsigned p=0; p<sizeof(GRagApart)/sizeof(GRagApart[0]); p++ )
	{
		Scene->setActorPairFlags( *Bodies[GRagApart[p][0]], *Bodies[GRagApart[p][1]], NX_IGNORE_PAIR );
	}
	NxJoint* Joints[sizeof(GRagJoints)/sizeof(GRagJoints[0])];
	for( unsigned j=0; j<sizeof(GRagJoints)/sizeof(GRagJoints[0]); j++ )
	{
		const FRagJoint& R = GRagJoints[j];
		NxD6JointDesc D;
		D.actor[0] = Bodies[R.Actor0];
		D.actor[1] = Bodies[R.Actor1];
		D.localAnchor[0].set( R.Anchor0[0], R.Anchor0[1], R.Anchor0[2] );
		D.localAxis[0].set( R.Axis0[0], R.Axis0[1], R.Axis0[2] );
		D.localNormal[0].set( R.Normal0[0], R.Normal0[1], R.Normal0[2] );
		D.localAnchor[1].set( R.Anchor1[0], R.Anchor1[1], R.Anchor1[2] );
		D.localAxis[1].set( R.Axis1[0], R.Axis1[1], R.Axis1[2] );
		D.localNormal[1].set( R.Normal1[0], R.Normal1[1], R.Normal1[2] );
		D.xMotion = (NxD6JointMotion)R.Motion[0];
		D.yMotion = (NxD6JointMotion)R.Motion[1];
		D.zMotion = (NxD6JointMotion)R.Motion[2];
		D.swing1Motion = (NxD6JointMotion)R.Motion[3];
		D.swing2Motion = (NxD6JointMotion)R.Motion[4];
		D.twistMotion = (NxD6JointMotion)R.Motion[5];
		RagLimit( D.linearLimit, R.Linear );
		RagLimit( D.swing1Limit, R.Swing1 );
		RagLimit( D.swing2Limit, R.Swing2 );
		RagLimit( D.twistLimit.low, R.TwistLow );
		RagLimit( D.twistLimit.high, R.TwistHigh );
		D.jointFlags = NX_JF_COLLISION_ENABLED | NX_JF_VISUALIZATION;
		D.projectionDistance = 0.1f;
		D.projectionAngle = 0.0872f;
		if( Hold != RH_None )
		{
			D.swingDrive.driveType = D.twistDrive.driveType = D.slerpDrive.driveType = NX_D6JOINT_DRIVE_POSITION;
			D.swingDrive.spring = D.twistDrive.spring = D.slerpDrive.spring = 50.0f;
			D.swingDrive.damping = D.twistDrive.damping = D.slerpDrive.damping = 1.0f;
			D.swingDrive.forceLimit = D.twistDrive.forceLimit = D.slerpDrive.forceLimit = 0.0f;
			// (the pose the bodies are made in)
			NxMat33 Frame[2], World[2];
			for( int a=0; a<2; a++ )
			{
				Frame[a].setColumn( 0, D.localAxis[a] );
				Frame[a].setColumn( 1, D.localNormal[a] );
				Frame[a].setColumn( 2, D.localAxis[a].cross( D.localNormal[a] ) );
				World[a].multiply( D.actor[a]->getGlobalOrientation(), Frame[a] );
			}
			RagBetween( World[0], World[1] ).toQuat( D.driveOrientation );
		}
		Joints[j] = Scene->createJoint( D );
		if( !Joints[j] )
		{
			fprintf( stderr, "ragdoll: no joint %u\n", j );
			exit( 2 );
		}
	}
	NxD6Joint* HipSpring = NULL;
	const NxMat34 HipStart = Bodies[0]->getGlobalPose();
	if( Hold != RH_None )
	{
		NxD6JointDesc D;
		D.actor[0] = Bodies[0];
		D.flags = NX_D6JOINT_SLERP_DRIVE;
		D.localAxis[0].set( 1.0f, 0.0f, 0.0f );
		D.localNormal[0].set( 0.0f, 1.0f, 0.0f );
		D.xDrive.driveType = D.yDrive.driveType = D.zDrive.driveType = D.slerpDrive.driveType = NX_D6JOINT_DRIVE_POSITION;
		D.xDrive.spring = D.yDrive.spring = D.zDrive.spring = D.slerpDrive.spring = 10000.0f;
		D.xDrive.damping = D.yDrive.damping = D.zDrive.damping = D.slerpDrive.damping = 500.0f;
		HipSpring = Scene->createJoint( D )->isD6Joint();
	}
	static const char* Followed[] = { "b_Head", "b_Spine2", "b_LeftForeArm", "b_LeftHand", "b_RightForeArm", "b_RightHand", "b_LeftLeg", "b_LeftAnkle", "b_RightLeg", "b_RightAnkle" };
	for( int s=1; s<=(Hold == RH_None ? 330 : 120); s++ )
	{
		NxMat34 Target;
		if( Hold == RH_Release && s == 41 )
		{
			// (the animation is over: UTPawn's DoingDeathAnim)
			for( unsigned j=0; j<sizeof(Joints)/sizeof(Joints[0]); j++ )
			{
				NxD6JointDesc D;
				Joints[j]->isD6Joint()->saveToDesc( D );
				D.swingDrive.driveType = D.twistDrive.driveType = D.slerpDrive.driveType = 0;
				Joints[j]->isD6Joint()->loadFromDesc( D );
			}
			Scene->releaseJoint( *HipSpring );
			HipSpring = NULL;
		}
		if( HipSpring )
		{
			RagHoldTarget( Hold, s, HipStart, Target );
			NxD6JointDesc D;
			HipSpring->saveToDesc( D );
			D.localAnchor[1] = Target.t;
			D.localAxis[1] = Target.M.getColumn( 0 );
			D.localNormal[1] = Target.M.getColumn( 1 );
			HipSpring->loadFromDesc( D );
		}
		Step( Scene, StepLength );
		if( HipSpring && ( s <= 5 || s % 5 == 0 ) )
		{
			// how far the hips are from where they are asked to be, in length and in degrees
			const NxMat34 Pose = Bodies[0]->getGlobalPose();
			printf( "ragdoll.%s.hips %d %.4f %.3f\n", Name, s, ( Pose.t - Target.t ).magnitude(), RagTurn( Target.M, Pose.M ) );
		}
		if( s % 5 == 0 )
		{
			const NxVec3 Hips = Bodies[0]->getGlobalPosition();
			printf( "ragdoll.%s %d %.4f %d\n", Name, s, Hips.z, Bodies[0]->isSleeping() ? 1 : 0 );
			for( unsigned f=0; f<sizeof(Followed)/sizeof(Followed[0]); f++ )
			{
				for( int b=0; b<NumBodies; b++ )
				{
					if( !strcmp( GRagBodies[b].Name, Followed[f] ) )
					{
						const NxVec3 P = Bodies[b]->getGlobalPosition();
						printf( "ragdoll.%s.%s %d %.4f %.4f\n", Name, Followed[f] + 2, s, P.z, ( P - Hips ).magnitude() );
					}
				}
			}
		}
	}
	GSdk->releaseScene( *Scene );
}

/*-----------------------------------------------------------------------------
	A ragdoll's joint started out of its bounds, as the game's animated pose often leaves one when the bodies begin
	to move: an upper arm (in the world, or a body of its own) and a forearm of the game's masses joined as an elbow
	(the linear motions and two angular axes locked, one swing limited, as the character's physics asset has it) or
	by a cone, the forearm turned about a locked axis, past a limit, or moved off the anchor; no gravity. The
	forearm's turn against the upper arm each step: twist, and the swing about the joint's normal and third axis.
-----------------------------------------------------------------------------*/

static void RunLock( const char* Name, int Kind, const NxVec3& TurnAxis, NxReal TurnDeg, const NxVec3& Offset, bool bParentMoves, NxU32 Iterations = 8 )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 0.01833333f, 2 );
	NxBodyDesc Body;
	Body.angularDamping = 2.0f;
	Body.linearDamping = 0.01f;
	Body.solverIterationCount = Iterations;
	Body.maxAngularVelocity = 7.0f;
	// the upper arm along x from the origin, the forearm along x from the elbow at x = 0.3
	NxActor* Upper = bParentMoves ? MakeBody( Scene, NxVec3( 0.15f, 0.0f, 0.0f ), 0.034f, NxVec3( 0.00019f, 0.00037f, 0.00037f ), &Body, NxVec3( 0.15f, 0.05f, 0.05f ) ) : NULL;
	NxActor* Fore = MakeBody( Scene, NxVec3( 0.45f, 0.0f, 0.0f ), 0.045f, NxVec3( 0.00029f, 0.00073f, 0.00073f ), &Body, NxVec3( 0.15f, 0.05f, 0.05f ) );
	if( Upper )
	{
		Scene->setActorPairFlags( *Upper, *Fore, NX_IGNORE_PAIR );
	}
	// the forearm turned about the elbow and moved, as the animation left it
	NxQuat Turn;
	Turn.fromAngleAxis( TurnDeg, TurnAxis );
	NxMat34 Pose = Fore->getGlobalPose();
	const NxVec3 Elbow( 0.3f, 0.0f, 0.0f );
	Pose.M.fromQuat( Turn );
	Pose.t = Elbow + Turn.rot( NxVec3( 0.15f, 0.0f, 0.0f ) ) + Offset;
	Fore->setGlobalPose( Pose );
	NxD6JointDesc D;
	D.actor[0] = Upper;
	D.actor[1] = Fore;
	D.localAnchor[0] = Upper ? NxVec3( 0.15f, 0.0f, 0.0f ) : Elbow;
	D.localAnchor[1].set( -0.15f, 0.0f, 0.0f );
	D.localAxis[0].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[0].set( 0.0f, 1.0f, 0.0f );
	D.localAxis[1].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[1].set( 0.0f, 1.0f, 0.0f );
	D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	if( Kind == 0 )
	{
		// (an elbow: swing 2 within 50 degrees, swing 1 and twist locked)
		D.swing1Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
		D.swing2Motion = NX_D6JOINT_MOTION_LIMITED;
		D.swing2Limit.value = 0.8726646f;
	}
	else if( Kind == 1 )
	{
		// (a cone of 30 and 90 degrees, the twist within 30)
		D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LIMITED;
		D.swing1Limit.value = 0.5235988f;
		D.swing2Limit.value = 1.570796f;
		D.twistLimit.low.value = -0.5235988f;
		D.twistLimit.high.value = 0.5235988f;
	}
	else
	{
		// (every angular axis locked)
		D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
	}
	D.jointFlags = NX_JF_COLLISION_ENABLED;
	Scene->createJoint( D );
	for( int s=1; s<=40; s++ )
	{
		Step( Scene, 0.01833333f );
		if( s <= 10 || s % 5 == 0 )
		{
			// the forearm's frame against the upper arm's: its axis's tilt about y and z, and the twist about x
			const NxMat33 Parent = Upper ? Upper->getGlobalPose().M : NxMat33( NX_IDENTITY_MATRIX );
			NxMat33 ParentT, Rel;
			ParentT.setTransposed( Parent );
			Rel.multiply( ParentT, Fore->getGlobalPose().M );
			NxVec3 X, Y;
			Rel.getColumn( 0, X );
			Rel.getColumn( 1, Y );
			const NxReal Twist = SetupAtan2( Y.z - X.z * Y.x / ( 1.0f + X.x ), Y.y - X.y * Y.x / ( 1.0f + X.x ) ) * 180.0f / NxPi;
			const NxVec3 Gap = Fore->getGlobalPose() * NxVec3( -0.15f, 0.0f, 0.0f ) - ( Upper ? Upper->getGlobalPose() * NxVec3( 0.15f, 0.0f, 0.0f ) : Elbow );
			printf( "lock.%s %d %.4f %.4f %.4f %.5f\n", Name, s, SetupAtan2( -X.z, X.x ) * 180.0f / NxPi, SetupAtan2( X.y, X.x ) * 180.0f / NxPi, Twist, Gap.magnitude() );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseLock()
{
	//		name						kind	turned about				degrees	moved off the anchor				upper arm moves
	RunLock( "elbow.twist",				0,		NxVec3( 1.0f, 0.0f, 0.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.swing1",			0,		NxVec3( 0.0f, 1.0f, 0.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.beyond",			0,		NxVec3( 0.0f, 0.0f, 1.0f ),	70.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.inside",			0,		NxVec3( 0.0f, 0.0f, 1.0f ),	30.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.anchor",			0,		NxVec3( 0.0f, 0.0f, 1.0f ),	0.0f,	NxVec3( 0.0f, 0.02f, 0.0f ),	false );
	RunLock( "elbow.mixed",				0,		NxVec3( 0.6f, 0.3f, 0.74f ),	40.0f,	NxVec3( 0.01f, 0.01f, 0.0f ),	false );
	RunLock( "elbow.twist.pair",		0,		NxVec3( 1.0f, 0.0f, 0.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		true );
	RunLock( "elbow.swing1.pair",		0,		NxVec3( 0.0f, 1.0f, 0.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		true );
	RunLock( "elbow.beyond.pair",		0,		NxVec3( 0.0f, 0.0f, 1.0f ),	70.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		true );
	RunLock( "elbow.mixed.pair",		0,		NxVec3( 0.6f, 0.3f, 0.74f ),	40.0f,	NxVec3( 0.01f, 0.01f, 0.0f ),	true );
	RunLock( "cone.beyond",				1,		NxVec3( 0.0f, 1.0f, 0.0f ),	45.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "cone.twist.beyond",		1,		NxVec3( 1.0f, 0.0f, 0.0f ),	45.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "cone.mixed.pair",			1,		NxVec3( 0.6f, 0.6f, 0.53f ),	60.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		true );
	RunLock( "fixed.twist",				2,		NxVec3( 1.0f, 0.0f, 0.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "fixed.swing",				2,		NxVec3( 0.0f, 0.0f, 1.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "fixed.mixed.pair",		2,		NxVec3( 0.6f, 0.3f, 0.74f ),	30.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		true );
	RunLock( "elbow.twist.it4",			0,		NxVec3( 1.0f, 0.0f, 0.0f ),	20.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false,	4 );
	// (far from where it is held: the wrist of the game's pose, turned 109 degrees about its locked twist)
	RunLock( "elbow.twist.60",			0,		NxVec3( 1.0f, 0.0f, 0.0f ),	60.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.twist.110",			0,		NxVec3( 1.0f, 0.0f, 0.0f ),	110.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.twist.160",			0,		NxVec3( 1.0f, 0.0f, 0.0f ),	160.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "elbow.twist.110.pair",	0,		NxVec3( 1.0f, 0.0f, 0.0f ),	110.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		true );
	RunLock( "elbow.swing1.60",			0,		NxVec3( 0.0f, 1.0f, 0.0f ),	60.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
	RunLock( "fixed.mixed.110",			2,		NxVec3( 0.6f, 0.3f, 0.74f ),	110.0f,	NxVec3( 0.0f, 0.0f, 0.0f ),		false );
}

/*-----------------------------------------------------------------------------
	A joint's rows (probes/joint-rows.cpp): a light box and a heavy one on a D6 joint, the box moved off the anchor and
	both turned after the joint is made, no gravity, one solver iteration so that the order and the directions of the
	rows show: the linear axes locked (all three, or some), the angular ones free, locked or limited. Both bodies'
	place, speed and spin each step.
-----------------------------------------------------------------------------*/

struct FJointRowCase { const char* Name; NxReal Light, Heavy; NxVec3 Move, FootTurn; NxReal FootDeg; NxVec3 BallTurn; NxReal BallDeg, Spin; int LinFree, AngLock, AngLimit; };

static void RunJointRow( const FJointRowCase& C )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 0.018333f, 2 );
	NxBodyDesc Body;
	Body.linearDamping = 0.0f;
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 1;
	NxActor* Foot = MakeBody( Scene, NxVec3( 0.0f, 0.05f, 0.0f ), C.Light, NxVec3( C.Light * 0.02f, C.Light * 0.02f, C.Light * 0.01f ), &Body, NxVec3( 0.12f, 0.1f, 0.19f ) );
	NxActor* Ball = MakeBody( Scene, NxVec3( 0.0f, 0.85f, 0.0f ), C.Heavy, NxVec3( C.Heavy * 0.03f, C.Heavy * 0.03f, C.Heavy * 0.03f ), &Body, NxVec3( 0.2f, 0.2f, 0.2f ) );
	Scene->setActorPairFlags( *Foot, *Ball, NX_IGNORE_PAIR );
	NxD6JointDesc D;
	D.actor[0] = Ball;
	D.actor[1] = Foot;
	D.setGlobalAnchor( NxVec3( 0.0f, 0.25f, 0.0f ) );
	D.localAxis[0] = D.localAxis[1] = NxVec3( 0.0f, 1.0f, 0.0f );
	D.localNormal[0] = D.localNormal[1] = NxVec3( 1.0f, 0.0f, 0.0f );
	const NxD6JointMotion Free = NX_D6JOINT_MOTION_FREE, Locked = NX_D6JOINT_MOTION_LOCKED, Limited = NX_D6JOINT_MOTION_LIMITED;
	D.xMotion = (C.LinFree & 1) ? Free : Locked;
	D.yMotion = (C.LinFree & 2) ? Free : Locked;
	D.zMotion = (C.LinFree & 4) ? Free : Locked;
	D.twistMotion = (C.AngLock & 1) ? Locked : (C.AngLimit & 1) ? Limited : Free;
	D.swing1Motion = (C.AngLock & 2) ? Locked : (C.AngLimit & 2) ? Limited : Free;
	D.swing2Motion = (C.AngLock & 4) ? Locked : (C.AngLimit & 4) ? Limited : Free;
	D.twistLimit.low.value = -0.3f;
	D.twistLimit.high.value = 0.3f;
	D.swing1Limit.value = 0.3f;
	D.swing2Limit.value = 0.4f;
	Scene->createJoint( D );
	NxQuat Q;
	NxMat34 Pose = Foot->getGlobalPose();
	Q.fromAngleAxis( C.FootDeg, C.FootTurn );
	Pose.M.fromQuat( Q );
	Pose.t += C.Move;
	Foot->setGlobalPose( Pose );
	Pose = Ball->getGlobalPose();
	Q.fromAngleAxis( C.BallDeg, C.BallTurn );
	Pose.M.fromQuat( Q );
	Ball->setGlobalPose( Pose );
	Foot->setAngularVelocity( NxVec3( 4.0f, 3.0f, 2.0f ) * C.Spin );
	for( int s=1; s<=4; s++ )
	{
		Step( Scene, 0.018333f );
		printf( "jointrow.%s %d", C.Name, s );
		PrintVec( Foot->getGlobalPosition() );
		PrintVec( Foot->getLinearVelocity() );
		PrintVec( Foot->getAngularVelocity() );
		PrintVec( Ball->getGlobalPosition() );
		PrintVec( Ball->getLinearVelocity() );
		PrintVec( Ball->getAngularVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseJointRow()
{
	static const NxVec3 Off( 0.012f, -0.017f, 0.008f ), Axis1( 0.2673f, 0.5345f, 0.8018f ), Axis2( 0.8018f, -0.2673f, 0.5345f ), Up( 0.0f, 0.0f, 1.0f );
	static const FJointRowCase Cases[] =
	{
		//	name					light	heavy	moved							foot turned			ball turned		spin	linear free	locked	limited
		{ "point",					0.05f,	2.5f,	NxVec3(0.01f,-0.02f,0.005f),	Up, 0,				Up, 0,			0,		0,			0,		0 },
		{ "point.equal",			1.0f,	1.0f,	NxVec3(0.01f,-0.02f,0.005f),	Up, 0,				Up, 0,			0,		0,			0,		0 },
		{ "point.turned",			0.05f,	2.5f,	Off,							Axis1, 20,			Axis2, 15,		0,		0,			0,		0 },
		{ "point.up",				1.0f,	1.0f,	NxVec3(0.003f,-0.002f,0.01f),	Up, 0,				Up, 0,			1,		0,			0,		0 },
		{ "point.spin",				0.05f,	2.5f,	NxVec3(0,0,0),					Axis1, 20,			Axis2, 15,		0.1f,	0,			0,		0 },
		{ "point.near",				1.0f,	1.0f,	NxVec3(0.000243f,-0.000243f,0),	Up, 0,				Up, 0,			1,		0,			0,		0 },
		{ "point.beyond",			1.0f,	1.0f,	NxVec3(0.000246f,-0.000246f,0),	Up, 0,				Up, 0,			1,		0,			0,		0 },
		{ "line",					1.0f,	1.0f,	Off,							Axis1, 20,			Axis2, 15,		0,		1,			0,		0 },
		{ "plane",					1.0f,	1.0f,	Off,							Axis1, 20,			Axis2, 15,		0,		6,			0,		0 },
		{ "turn",					1.0f,	1.0f,	NxVec3(0,0,0),					Axis1, 40,			Up, 0,			0,		7,			7,		0 },
		{ "turn.two",				1.0f,	1.0f,	NxVec3(0,0,0),					Axis1, 20,			Axis2, 15,		0,		0,			6,		0 },
		{ "cone",					1.0f,	1.0f,	NxVec3(0,0,0),					Axis1, 30,			Up, 0,			0,		0,			0,		7 },
		{ "cone.moved",				1.0f,	1.0f,	Off,							Axis1, 30,			Up, 0,			0,		0,			0,		7 },
		{ "cone.twistlocked",		1.0f,	1.0f,	NxVec3(0,0,0),					Axis1, 30,			Up, 0,			0,		0,			1,		6 },
		{ "elbow",					1.0f,	1.0f,	Off,							Axis1, 30,			Up, 0,			0,		0,			3,		4 },
	};
	for( unsigned i=0; i<sizeof(Cases)/sizeof(Cases[0]); i++ )
	{
		RunJointRow( Cases[i] );
	}
}

/*-----------------------------------------------------------------------------
	The rows of a joint's drives beside its locks and limits: two bodies on one joint, moved off its anchor, turned
	and spinning, few solver iterations, so that each row's direction, arms and place in the order shows. Kind: 1
	linear drives, 2 swing, 4 twist, 8 slerp. Held to the world the first body alone is on the joint, as the engine's
	bone spring has it (URB_BodyInstance::EnableBoneSpring).
-----------------------------------------------------------------------------*/

struct FDriveRowCase { const char* Name; int Kind; bool bWorld; NxU32 Iterations; NxReal Spring, Damping, Limit; int LinLock, AngLock, AngLimit; NxReal Move, Deg, Spin; NxU32 DriveType; };

static void RunDriveRow( const FDriveRowCase& C )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 0.018333f, 2 );
	NxBodyDesc Body;
	Body.linearDamping = 0.0f;
	Body.angularDamping = 0.0f;
	Body.maxAngularVelocity = 100.0f;
	Body.solverIterationCount = C.Iterations;
	NxActor* First = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 0.5f, NxVec3( 0.02f, 0.015f, 0.01f ), &Body, NxVec3( 0.2f, 0.2f, 0.2f ) );
	NxActor* Second = C.bWorld ? NULL : MakeBody( Scene, NxVec3( 0.0f, 0.6f, 0.0f ), 0.3f, NxVec3( 0.006f, 0.008f, 0.01f ), &Body, NxVec3( 0.1f, 0.2f, 0.1f ) );
	if( Second )
	{
		Scene->setActorPairFlags( *First, *Second, NX_IGNORE_PAIR );
	}
	NxD6JointDesc D;
	D.actor[0] = First;
	D.actor[1] = Second;
	D.localAnchor[0].set( 0.05f, 0.3f, 0.0f );
	D.localAnchor[1] = Second ? NxVec3( 0.05f, -0.3f, 0.0f ) : NxVec3( 0.05f, 0.3f, 0.0f );
	D.localAxis[0] = D.localAxis[1] = NxVec3( 0.0f, 1.0f, 0.0f );
	D.localNormal[0] = D.localNormal[1] = NxVec3( 1.0f, 0.0f, 0.0f );
	const NxD6JointMotion Free = NX_D6JOINT_MOTION_FREE, Locked = NX_D6JOINT_MOTION_LOCKED, Limited = NX_D6JOINT_MOTION_LIMITED;
	D.xMotion = (C.LinLock & 1) ? Locked : Free;
	D.yMotion = (C.LinLock & 2) ? Locked : Free;
	D.zMotion = (C.LinLock & 4) ? Locked : Free;
	D.twistMotion = (C.AngLock & 1) ? Locked : (C.AngLimit & 1) ? Limited : Free;
	D.swing1Motion = (C.AngLock & 2) ? Locked : (C.AngLimit & 2) ? Limited : Free;
	D.swing2Motion = (C.AngLock & 4) ? Locked : (C.AngLimit & 4) ? Limited : Free;
	D.twistLimit.low.value = -0.2f;
	D.twistLimit.high.value = 0.2f;
	D.swing1Limit.value = 0.2f;
	D.swing2Limit.value = 0.25f;
	NxJointDriveDesc Drive;
	Drive.driveType = C.DriveType;
	Drive.spring = C.Spring;
	Drive.damping = C.Damping;
	Drive.forceLimit = C.Limit;
	if( C.Kind & 1 ) { D.xDrive = D.yDrive = D.zDrive = Drive; }
	if( C.Kind & 2 ) { D.swingDrive = Drive; }
	if( C.Kind & 4 ) { D.twistDrive = Drive; }
	if( C.Kind & 8 ) { D.slerpDrive = Drive; D.flags |= NX_D6JOINT_SLERP_DRIVE; }
	D.driveOrientation.fromAngleAxis( 10.0f, NxVec3( 0.0f, 0.6f, 0.8f ) );
	D.drivePosition.set( 0.01f, 0.02f, -0.01f );
	D.driveLinearVelocity.set( 0.1f, 0.2f, 0.3f );
	Scene->createJoint( D );
	NxQuat Q;
	NxMat34 Pose = First->getGlobalPose();
	Q.fromAngleAxis( C.Deg, NxVec3( 0.2672612f, 0.5345225f, 0.8017837f ) );
	Pose.M.fromQuat( Q );
	Pose.t += NxVec3( 0.5f, -0.3f, 0.2f ) * C.Move;
	First->setGlobalPose( Pose );
	First->setAngularVelocity( NxVec3( 4.0f, 3.0f, 2.0f ) * C.Spin );
	First->setLinearVelocity( NxVec3( -1.0f, 2.0f, 0.5f ) * C.Spin );
	for( int s=1; s<=6; s++ )
	{
		Step( Scene, 0.018333f );
		printf( "driverow.%s %d", C.Name, s );
		PrintVec( First->getGlobalPosition() );
		PrintVec( First->getLinearVelocity() );
		PrintVec( First->getAngularVelocity() );
		if( Second )
		{
			PrintVec( Second->getGlobalPosition() );
			PrintVec( Second->getLinearVelocity() );
			PrintVec( Second->getAngularVelocity() );
		}
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseDriveRow()
{
	const NxU32 Pos = NX_D6JOINT_DRIVE_POSITION, Vel = NX_D6JOINT_DRIVE_VELOCITY, Both = NX_D6JOINT_DRIVE_POSITION | NX_D6JOINT_DRIVE_VELOCITY;
	static const FDriveRowCase Cases[] =
	{
		//	name					kind	world	iter	spring		damping	limit	lock: lin, ang	limit	move	deg		spin	bits
		{ "world.linear",			1,		true,	1,		40.0f,		2.0f,	0.0f,	0,	0,		0,		0.2f,	0.0f,	0.0f,	Pos },
		{ "world.linear.turned",	1,		true,	1,		40.0f,		2.0f,	0.0f,	0,	0,		0,		0.2f,	40.0f,	1.0f,	Pos },
		{ "world.linear.i8",		1,		true,	8,		40.0f,		2.0f,	0.0f,	0,	0,		0,		0.2f,	40.0f,	1.0f,	Pos },
		{ "world.slerp",			8,		true,	1,		10.0f,		0.5f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Pos },
		{ "world.bone.i1",			9,		true,	1,		10000.0f,	500.0f,	0.0f,	0,	0,		0,		0.2f,	40.0f,	1.0f,	Pos },
		{ "world.bone.i8",			9,		true,	8,		10000.0f,	500.0f,	0.0f,	0,	0,		0,		0.2f,	40.0f,	1.0f,	Pos },
		{ "linear",					1,		false,	1,		40.0f,		2.0f,	0.0f,	0,	0,		0,		0.2f,	40.0f,	1.0f,	Pos },
		{ "linear.velocity",		1,		false,	1,		40.0f,		2.0f,	0.0f,	0,	0,		0,		0.2f,	40.0f,	1.0f,	Both },
		{ "slerp",					8,		false,	1,		10.0f,		0.5f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Pos },
		{ "swing",					2,		false,	1,		10.0f,		0.5f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Pos },
		{ "twist",					4,		false,	1,		10.0f,		0.5f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Pos },
		{ "swing.twist",			6,		false,	1,		10.0f,		0.5f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Pos },
		{ "slerp.locked",			8,		false,	1,		10.0f,		0.5f,	0.0f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Pos },
		{ "slerp.locked.i8",		8,		false,	8,		10.0f,		0.5f,	0.0f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Pos },
		{ "slerp.limited",			8,		false,	1,		10.0f,		0.5f,	0.0f,	7,	0,		7,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.locked",			6,		false,	1,		10.0f,		0.5f,	0.0f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.locked.i8",		6,		false,	8,		10.0f,		0.5f,	0.0f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.limited",			6,		false,	1,		10.0f,		0.5f,	0.0f,	7,	0,		7,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.hinge",			6,		false,	1,		10.0f,		0.5f,	0.0f,	7,	3,		4,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.hinge.i8",			6,		false,	8,		50.0f,		1.0f,	0.0f,	7,	3,		4,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.cone.i8",			6,		false,	8,		50.0f,		1.0f,	0.0f,	7,	0,		7,		0.05f,	40.0f,	1.0f,	Pos },
		{ "motor.weak",				6,		false,	8,		50.0f,		1.0f,	0.01f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Pos },
		{ "slerp.weak",				8,		false,	8,		50.0f,		1.0f,	0.01f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Pos },
		{ "linear.weak",			1,		false,	8,		400.0f,		10.0f,	0.01f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	Pos },
		{ "velocity.linear",		1,		false,	8,		0.0f,		0.0f,	0.0f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	NX_D6JOINT_DRIVE_VELOCITY },
		{ "velocity.linear.weak",	1,		false,	8,		0.0f,		0.0f,	1.0f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	NX_D6JOINT_DRIVE_VELOCITY },
		// (a rigid motor: of at most its limit, none at 0; a drive to a pose takes no limit)
		{ "velocity.linear",		1,		false,	8,		0.0f,		0.0f,	0.0f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	Vel },
		{ "velocity.linear.i1",		1,		false,	1,		0.0f,		0.0f,	0.1f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	Vel },
		{ "velocity.linear.i8",		1,		false,	8,		0.0f,		0.0f,	1.0f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	Vel },
		{ "velocity.motor",			6,		false,	8,		0.0f,		0.0f,	0.0f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Vel },
		{ "velocity.motor.i1",		6,		false,	1,		0.0f,		0.0f,	0.02f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Vel },
		{ "velocity.motor.i8",		6,		false,	8,		0.0f,		0.0f,	0.005f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Vel },
		{ "both.linear",			1,		false,	8,		400.0f,		10.0f,	0.01f,	0,	0,		0,		0.2f,	0.0f,	1.0f,	Both },
		{ "both.slerp",				8,		false,	8,		50.0f,		1.0f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Both },
		{ "both.motor.off",			6,		false,	1,		50.0f,		1.0f,	0.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Both },
		{ "both.motor.i1",			6,		false,	1,		50.0f,		1.0f,	1.0f,	0,	0,		0,		0.0f,	40.0f,	1.0f,	Both },
		{ "both.motor.i8",			6,		false,	8,		50.0f,		1.0f,	0.5f,	7,	0,		0,		0.05f,	40.0f,	1.0f,	Both },
	};
	for( unsigned c=0; c<sizeof(Cases)/sizeof(Cases[0]); c++ )
	{
		RunDriveRow( Cases[c] );
	}
}

/*-----------------------------------------------------------------------------
	The order a library solves the joints of an island in (probes/joint-order.cpp): four bodies on a chain of three
	point joints, each moved off its joints, no gravity, one solver iteration; the bodies made in one order, the joints
	in another. Each body's place, speed and spin each step.
-----------------------------------------------------------------------------*/

static void RunJointOrder( const char* Name, const char* Bodies, const char* Joints )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 0.018333f, 2 );
	NxBodyDesc Body;
	Body.solverIterationCount = 1;
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.0f;
	// a chain S-P-R-Q along y; Bodies names the order they are made in (0 P, 1 Q, 2 R, 3 S), Joints the order the joints
	// S-P (0), P-R (1) and R-Q (2) are
	static const NxReal Y[4] = { 0.5f, 1.5f, 1.0f, 0.0f }, Mass[4] = { 1.0f, 0.5f, 0.2f, 0.3f };
	static const NxVec3 Inertia[4] = { NxVec3( 0.02f, 0.03f, 0.04f ), NxVec3( 0.01f, 0.02f, 0.015f ), NxVec3( 0.005f, 0.004f, 0.006f ), NxVec3( 0.006f, 0.005f, 0.004f ) };
	NxActor* Made[4];
	for( int k=0; k<4; k++ )
	{
		const int b = Bodies[k] - '0';
		Made[b] = MakeBody( Scene, NxVec3( 0.0f, Y[b], 0.0f ), Mass[b], Inertia[b], &Body, NxVec3( 0.1f, 0.1f, 0.1f ) );
	}
	static const int Ends[3][2] = { { 3, 0 }, { 0, 2 }, { 2, 1 } };
	for( int k=0; k<3; k++ )
	{
		const int j = Joints[k] - '0';
		NxD6JointDesc D;
		D.actor[0] = Made[Ends[j][0]];
		D.actor[1] = Made[Ends[j][1]];
		D.setGlobalAnchor( NxVec3( 0.0f, 0.25f + 0.5f * (NxReal)j, 0.0f ) );
		D.setGlobalAxis( NxVec3( 0.0f, 1.0f, 0.0f ) );
		D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
		D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
		Scene->createJoint( D );
	}
	Made[3]->setGlobalPosition( NxVec3( 0.01f, -0.02f, 0.005f ) );
	Made[2]->setGlobalPosition( NxVec3( -0.012f, 1.015f, 0.007f ) );
	Made[1]->setGlobalPosition( NxVec3( 0.008f, 1.49f, -0.006f ) );
	for( int s=1; s<=3; s++ )
	{
		Step( Scene, 0.018333f );
		for( int b=0; b<4; b++ )
		{
			printf( "jointorder.%s.%c %d", Name, "PQRS"[b], s );
			PrintVec( Made[b]->getGlobalPosition() );
			PrintVec( Made[b]->getLinearVelocity() );
			PrintVec( Made[b]->getAngularVelocity() );
			printf( "\n" );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseJointOrder()
{
	//				name				bodies made		joints made
	RunJointOrder( "made",				"0123",			"012" );
	RunJointOrder( "joints.reversed",	"0123",			"210" );
	RunJointOrder( "middle.first",		"0123",			"102" );
	RunJointOrder( "ends.first",		"3102",			"012" );
	RunJointOrder( "bodies.mixed",		"2031",			"012" );
	RunJointOrder( "bodies.other",		"1302",			"210" );
}

static void CaseRagdoll()
{
	//			name				every body's velocity			ground: 0 height field, 1 plane, 2 mesh
	RunRagdoll( "fall",				NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunRagdoll( "pushed",			NxVec3( 3.0f, 0.0f, 1.0f ) );
	RunRagdoll( "fall.plane",		NxVec3( 0.0f, 0.0f, 0.0f ),		1 );
	RunRagdoll( "pushed.plane",		NxVec3( 3.0f, 0.0f, 1.0f ),		1 );
	RunRagdoll( "fall.mesh",		NxVec3( 0.0f, 0.0f, 0.0f ),		2 );
	RunRagdoll( "pushed.mesh",		NxVec3( 3.0f, 0.0f, 1.0f ),		2 );
	// (no gravity and no ground, 3: the joints alone, from the pose the game gave the bodies, and with the hips pushed)
	RunRagdoll( "float",			NxVec3( 0.0f, 0.0f, 0.0f ),		3 );
	RunRagdoll( "float.pushed",		NxVec3( 3.0f, 0.0f, 1.0f ),		3,	true );
	// (held as by a death animation: the hips asked to stay, to topple over the feet, to turn on the spot)
	RunRagdoll( "held.still",		NxVec3( 0.0f, 0.0f, 0.0f ),		1,	false,	RH_Still );
	RunRagdoll( "held.pushed",		NxVec3( 3.0f, 0.0f, 1.0f ),		1,	false,	RH_Still );
	RunRagdoll( "held.topple",		NxVec3( 0.0f, 0.0f, 0.0f ),		1,	false,	RH_Topple );
	RunRagdoll( "held.turn",		NxVec3( 0.0f, 0.0f, 0.0f ),		1,	false,	RH_Turn );
	RunRagdoll( "held.release",		NxVec3( 0.0f, 0.0f, 0.0f ),		1,	false,	RH_Release );
}

/*-----------------------------------------------------------------------------
	Two things of the game's kinds meeting: a vehicle (a Scorpion's mass on four clamped tires, parked braked; a
	heavy one of a Leviathan's mass on six, its springs soft, as a Goliath or a Leviathan; a hover vehicle of a
	Manta's mass on three hover wheels), a hoverboard (group 16 on two hover wheels), a vehicle's wreck debris (the
	Goliath's turret thrown off), a gib, a level's KActor and a ragdoll's body (group 20); each in the game's
	dominance group (15 unless said). The first is sent at the second along z after both have settled; the second
	stands. Where each is along z, its speed along z and up, its spin, and the gap between their boxes.
-----------------------------------------------------------------------------*/

enum EPairKind { PK_CAR, PK_HEAVY, PK_HOVER, PK_BOARD, PK_DEBRIS, PK_GIB, PK_KACTOR, PK_RAGBODY };

static NxActor* MakePairBody( NxScene* Scene, EPairKind Kind, NxReal Z, NxReal& OutHalfZ, NxReal& OutFront, NxReal& OutBack )
{
	NxActorDesc Desc;
	// (the engine's default group, PrimitiveComponent's RBDominanceGroup)
	Desc.dominanceGroup = 15;
	NxBodyDesc Body;
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.01f;
	Body.solverIterationCount = 8;
	Body.maxAngularVelocity = 7.1906f;
	NxBoxShapeDesc Box;
	NxSphereShapeDesc Ball;
	NxWheelShapeDesc Wheels[6];
	int NumWheels = 0;
	NxReal Height = 0.0f;
	if( Kind == PK_CAR || Kind == PK_HEAVY )
	{
		const bool bHeavy = Kind == PK_HEAVY;
		Box.dimensions = bHeavy ? NxVec3( 2.0f, 0.5f, 4.0f ) : NxVec3( 1.4f, 0.3f, 1.7f );
		Box.localPose.t.set( 0.0f, bHeavy ? 1.6f : 1.2f, 0.0f );
		NumWheels = bHeavy ? 6 : 4;
		for( int w=0; w<NumWheels; w++ )
		{
			NxWheelShapeDesc& W = Wheels[w];
			W.radius = bHeavy ? 1.0f : 0.54f;
			W.suspensionTravel = 0.8f;
			W.suspension.spring = bHeavy ? 200.0f : 100.0f;
			W.suspension.damper = bHeavy ? 20.0f : 3.0f;
			W.suspension.targetValue = 0.1f;
			W.inverseWheelMass = bHeavy ? 1.0f : 5.0f;
			W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | ( bHeavy ? 0 : NX_WF_CLAMPED_FRICTION );
			W.lateralTireForceFunction.extremumSlip = 0.35f;
			W.lateralTireForceFunction.extremumValue = bHeavy ? 0.85f : 6.8062f;
			W.lateralTireForceFunction.asymptoteSlip = 1.4f;
			W.lateralTireForceFunction.asymptoteValue = bHeavy ? 0.7f : 6.8062f;
			W.lateralTireForceFunction.stiffnessFactor = bHeavy ? 20000.0f : 1000000.0f;
			W.longitudalTireForceFunction.extremumSlip = 0.1f;
			W.longitudalTireForceFunction.extremumValue = bHeavy ? 1.0f : 2.0f;
			W.longitudalTireForceFunction.asymptoteSlip = 2.0f;
			W.longitudalTireForceFunction.asymptoteValue = bHeavy ? 0.6f : 1.2f;
			W.longitudalTireForceFunction.stiffnessFactor = bHeavy ? 250.0f : 1000000.0f;
			const int Row = bHeavy ? w / 2 : ( w & 2 ) / 2;
			W.localPose.t.set( ( w & 1 ) ? ( bHeavy ? -2.5f : -1.4386f ) : ( bHeavy ? 2.5f : 1.4386f ), bHeavy ? 0.2f : -0.22f, bHeavy ? -3.0f + 3.0f * (NxReal)Row : ( Row ? 1.2f : -1.2f ) );
		}
		Body.mass = bHeavy ? 208.77f : 26.0777f;
		Body.massSpaceInertia = bHeavy ? NxVec3( 1949.0f, 6557.0f, 5468.0f ) : NxVec3( 49.3326f, 76.5189f, 36.8273f );
		Body.massLocalPose.t.set( 0.0f, bHeavy ? 0.6f : 0.4f, 0.0f );
		Height = bHeavy ? 1.0f : 1.3f;
		OutHalfZ = Box.dimensions.z;
	}
	else if( Kind == PK_HOVER || Kind == PK_BOARD )
	{
		const bool bBoard = Kind == PK_BOARD;
		Box.dimensions = bBoard ? NxVec3( 0.3f, 0.1f, 0.9f ) : NxVec3( 1.0f, 0.2f, 1.5f );
		Box.localPose.t.set( 0.0f, 0.5f, 0.0f );
		NumWheels = bBoard ? 2 : 3;
		const NxVec3 Places[3] = { NxVec3( 1.0f, 0.0f, -0.9f ), NxVec3( -1.0f, 0.0f, -0.9f ), NxVec3( 0.0f, 0.0f, 1.2f ) };
		for( int w=0; w<NumWheels; w++ )
		{
			NxWheelShapeDesc& W = Wheels[w];
			W.radius = 0.2f;
			W.suspensionTravel = bBoard ? 1.0f : 2.9f;
			W.suspension.spring = bBoard ? 200.0f : 20.0f;
			W.suspension.damper = bBoard ? 20.0f : 1.0f;
			W.inverseWheelMass = 1.0f;
			W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
			W.lateralTireForceFunction.extremumValue = W.lateralTireForceFunction.asymptoteValue = 0.7f;
			W.lateralTireForceFunction.stiffnessFactor = 2000.0f;
			W.longitudalTireForceFunction.extremumValue = W.longitudalTireForceFunction.asymptoteValue = 0.1f;
			W.longitudalTireForceFunction.stiffnessFactor = 200.0f;
			W.localPose.t = bBoard ? NxVec3( 0.0f, 0.3f, w ? -0.5f : 0.5f ) : Places[w];
		}
		Body.mass = bBoard ? 12.8156f : 7.8019f;
		Body.massSpaceInertia = bBoard ? NxVec3( 6.9861f, 12.3972f, 9.8470f ) : NxVec3( 12.5796f, 25.7483f, 17.0408f );
		Height = bBoard ? 0.6f : 1.6f;
		OutHalfZ = Box.dimensions.z;
		Desc.dominanceGroup = bBoard ? 16 : 15;
	}
	else if( Kind == PK_RAGBODY )
	{
		Ball.radius = 0.25f;
		Body.mass = 0.1321f;
		Body.massSpaceInertia.set( 0.0034f, 0.0034f, 0.0034f );
		Body.angularDamping = 2.0f;
		Height = 0.25f;
		OutHalfZ = 0.25f;
		Desc.dominanceGroup = 20;
	}
	else
	{
		// (the Goliath's turret; a gib; a level's KActor)
		Box.dimensions = Kind == PK_DEBRIS ? NxVec3( 1.5f, 0.6f, 1.2f ) : Kind == PK_GIB ? NxVec3( 0.15f, 0.1f, 0.15f ) : NxVec3( 0.3f, 0.3f, 0.3f );
		Body.mass = Kind == PK_DEBRIS ? 13.599f : Kind == PK_GIB ? 0.0956f : 0.344f;
		Body.massSpaceInertia = Kind == PK_DEBRIS ? NxVec3( 65.5666f, 12.5441f, 73.3302f ) : Kind == PK_GIB ? NxVec3( 0.0024f, 0.002f, 0.0016f ) : NxVec3( 0.029f, 0.0318f, 0.0159f );
		Body.linearDamping = Kind == PK_GIB ? 0.03f : 0.01f;
		Height = Box.dimensions.y;
		OutHalfZ = Box.dimensions.z;
	}
	if( Kind == PK_RAGBODY )
	{
		Desc.shapes.pushBack( &Ball );
	}
	else
	{
		Desc.shapes.pushBack( &Box );
	}
	for( int w=0; w<NumWheels; w++ )
	{
		Desc.shapes.pushBack( &Wheels[w] );
	}
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Height, Z );
	NxActor* Actor = Scene->createActor( Desc );
	OutFront = Z + OutHalfZ;
	OutBack = Z - OutHalfZ;
	return Actor;
}

static void SetPairWheels( NxActor* Actor, NxReal Brake )
{
	for( NxU32 i=0; i<Actor->getNbShapes(); i++ )
	{
		if( Actor->getShapes()[i]->getType() == NX_SHAPE_WHEEL )
		{
			((NxWheelShape*)Actor->getShapes()[i])->setBrakeTorque( Brake );
		}
	}
}

static void RunPair( const char* Name, EPairKind KindA, EPairKind KindB, NxReal SpeedA, NxReal SpeedB = 0.0f, NxReal Offset = 0.0f )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxReal HalfA, HalfB, FrontA, BackA, FrontB, BackB;
	NxActor* B = MakePairBody( Scene, KindB, 0.0f, HalfB, FrontB, BackB );
	NxActor* A = MakePairBody( Scene, KindA, 0.0f, HalfA, FrontA, BackA );
	// (A behind B with two units between their boxes, B moved aside by Offset)
	A->setGlobalPosition( A->getGlobalPosition() - NxVec3( 0.0f, 0.0f, HalfA + HalfB + 2.0f ) );
	B->setGlobalPosition( B->getGlobalPosition() + NxVec3( Offset, 0.0f, 0.0f ) );
	const bool bParked = KindB == PK_CAR || KindB == PK_HEAVY;
	for( int s=1; s<=300; s++ )
	{
		A->wakeUp();
		B->wakeUp();
		SetPairWheels( B, bParked ? 5.0f : 0.0f );
		if( s == 60 )
		{
			A->setLinearVelocity( A->getLinearVelocity() + NxVec3( 0.0f, 0.0f, SpeedA ) );
			B->setLinearVelocity( B->getLinearVelocity() + NxVec3( 0.0f, 0.0f, SpeedB ) );
		}
		Step( Scene, StepLength );
		if( s >= 60 && s % 5 == 0 )
		{
			const NxVec3 PA = A->getGlobalPosition(), PB = B->getGlobalPosition();
			printf( "pair.%s %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, PA.z, A->getLinearVelocity().z, PB.z, B->getLinearVelocity().z,
				B->getLinearVelocity().y, B->getAngularVelocity().magnitude(), ( PB.z - HalfB ) - ( PA.z + HalfA ) );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CasePair()
{
	//		name						first		second		its speed	the second's	aside
	RunPair( "heavy.car",				PK_HEAVY,	PK_CAR,		10.0f );
	RunPair( "car.heavy",				PK_CAR,		PK_HEAVY,	15.0f );
	RunPair( "car.car",					PK_CAR,		PK_CAR,		10.0f,		-10.0f );
	RunPair( "car.car.aside",			PK_CAR,		PK_CAR,		15.0f,		0.0f,		1.5f );
	RunPair( "hover.heavy",				PK_HOVER,	PK_HEAVY,	20.0f );
	RunPair( "heavy.hover",				PK_HEAVY,	PK_HOVER,	10.0f );
	RunPair( "hover.car",				PK_HOVER,	PK_CAR,		20.0f );
	RunPair( "heavy.debris",			PK_HEAVY,	PK_DEBRIS,	8.0f );
	RunPair( "car.debris",				PK_CAR,		PK_DEBRIS,	15.0f );
	RunPair( "car.debris.aside",		PK_CAR,		PK_DEBRIS,	15.0f,		0.0f,		1.2f );
	RunPair( "hover.debris",			PK_HOVER,	PK_DEBRIS,	20.0f );
	RunPair( "car.gib",					PK_CAR,		PK_GIB,		15.0f );
	RunPair( "heavy.gib",				PK_HEAVY,	PK_GIB,		8.0f );
	RunPair( "car.kactor",				PK_CAR,		PK_KACTOR,	15.0f );
	RunPair( "car.ragbody",				PK_CAR,		PK_RAGBODY,	15.0f );
	RunPair( "board.car",				PK_BOARD,	PK_CAR,		15.0f );
	RunPair( "board.debris",			PK_BOARD,	PK_DEBRIS,	15.0f );
	RunPair( "board.ragbody",			PK_BOARD,	PK_RAGBODY,	15.0f );
	RunPair( "debris.debris",			PK_DEBRIS,	PK_DEBRIS,	8.0f );
	RunPair( "debris.ragbody",			PK_DEBRIS,	PK_RAGBODY,	8.0f );
	RunPair( "ragbody.debris",			PK_RAGBODY,	PK_DEBRIS,	10.0f );
	RunPair( "gib.gib",					PK_GIB,		PK_GIB,		8.0f );
	RunPair( "kactor.kactor",			PK_KACTOR,	PK_KACTOR,	8.0f );
}

/*-----------------------------------------------------------------------------
	A wheel standing on a body that can move, in the dominance groups the game gives its bodies: a light body on one
	hover wheel, its deck clear of a slab of the second body's mass that rests on the ground; let down onto the slab,
	then sent across it. Whether the wheel holds its own body up (its height), slows it across (its speed), and moves
	the slab (its speed down and across).
-----------------------------------------------------------------------------*/

static void RunWheelOn( const char* Name, NxDominanceGroup WheelGroup, NxDominanceGroup SlabGroup, NxReal SlabMass, bool bGhostDeck = false )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxBodyDesc SlabBody;
	SlabBody.angularDamping = 0.0f;
	SlabBody.solverIterationCount = 8;
	NxActor* Slab = MakeBody( Scene, NxVec3( 0.0f, 0.2f, 0.0f ), SlabMass, NxVec3( 1.0f, 1.0f, 1.0f ) * SlabMass, &SlabBody, NxVec3( 3.0f, 0.2f, 3.0f ), SlabGroup );
	NxBoxShapeDesc Deck;
	Deck.dimensions.set( 0.3f, 0.05f, 0.3f );
	Deck.localPose.t.set( 0.0f, 0.3f, 0.0f );
	if( bGhostDeck )
	{
		// (a deck that touches nothing: what the wheel alone does)
		Deck.shapeFlags |= NX_SF_DISABLE_COLLISION;
	}
	NxWheelShapeDesc Wheel;
	Wheel.radius = 0.2f;
	Wheel.suspensionTravel = 0.5f;
	Wheel.suspension.spring = 200.0f;
	Wheel.suspension.damper = 20.0f;
	Wheel.inverseWheelMass = 1.0f;
	Wheel.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
	Wheel.lateralTireForceFunction.extremumValue = Wheel.lateralTireForceFunction.asymptoteValue = 0.7f;
	Wheel.lateralTireForceFunction.stiffnessFactor = 2000.0f;
	Wheel.longitudalTireForceFunction.extremumValue = Wheel.longitudalTireForceFunction.asymptoteValue = 0.7f;
	Wheel.longitudalTireForceFunction.stiffnessFactor = 2000.0f;
	Wheel.localPose.M.rotY( 1.5707963f );
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Deck );
	Desc.shapes.pushBack( &Wheel );
	NxBodyDesc Body;
	Body.mass = 2.0f;
	Body.massSpaceInertia.set( 0.3f, 0.3f, 0.3f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.dominanceGroup = WheelGroup;
	Desc.globalPose.t.set( 0.0f, 0.4f + 0.2f + 0.4f, 0.0f );
	NxActor* Rider = Scene->createActor( Desc );
	for( int s=1; s<=150; s++ )
	{
		Rider->wakeUp();
		Slab->wakeUp();
		if( s == 60 )
		{
			Rider->setLinearVelocity( Rider->getLinearVelocity() + NxVec3( 4.0f, 0.0f, 0.0f ) );
		}
		Step( Scene, StepLength );
		if( s % 5 == 0 )
		{
			printf( "wheelon.%s %d %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, Rider->getGlobalPosition().y, Rider->getLinearVelocity().y, Rider->getLinearVelocity().x,
				Slab->getGlobalPosition().y, Slab->getLinearVelocity().y, Slab->getLinearVelocity().x );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseWheelOn()
{
	//			name				wheel's group	slab's group	slab's mass
	RunWheelOn( "equal",			15,				15,				26.0f );
	RunWheelOn( "equal.light",		15,				15,				0.5f );
	RunWheelOn( "dominated",		16,				15,				26.0f );
	RunWheelOn( "dominated.light",	16,				15,				0.5f );
	RunWheelOn( "dominating",		15,				16,				26.0f );
	RunWheelOn( "dominating.light",	15,				16,				0.5f );
	RunWheelOn( "board.ragdoll",	16,				20,				0.5f );
	// (the deck touching nothing)
	RunWheelOn( "ghost.equal.light",		15,		15,		0.5f,	true );
	RunWheelOn( "ghost.dominated.light",	16,		15,		0.5f,	true );
	RunWheelOn( "ghost.dominating.light",	15,		16,		0.5f,	true );
	RunWheelOn( "ghost.dominating",			15,		16,		26.0f,	true );
}

/*-----------------------------------------------------------------------------
	A wheel's rows with another body, without gravity: a body on one wheel (its hull far above), the wheel pressed
	into the top of another body (a box or a ball; fixed, kinematic or free with a given mass; in a given dominance
	group; met under the wheel or aside of its middle), the wheel's body still or sliding along z, the one or the
	other made first. Each body's velocity and spin after each of six steps: what the wheel gives its own body, and
	what the other takes and at what arm.
-----------------------------------------------------------------------------*/

enum EWheelRowShape { WR_BOX, WR_BALL };
enum EWheelRowMotion { WR_FIXED, WR_KINEMATIC, WR_FREE };

static void RunWheelRow( const char* Name, NxDominanceGroup WheelGroup, NxDominanceGroup OtherGroup, int Shape, int Motion, NxReal OtherMass,
	NxReal Speed, NxReal Aside, bool bOtherFirst )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	NxActor* Wheeled = NULL;
	NxActor* Other = NULL;
	// (a ball's top under the wheel aside of its middle is lower: the wheel's body is put as far above it)
	const NxReal Radius = 0.25f;
	const NxReal Top = Shape == WR_BALL ? ::sqrtf( NxMath::max( Radius * Radius - Aside * Aside, 0.0f ) ) - Radius : 0.0f;
	for( int Made=0; Made<2; Made++ )
	{
		if( ( Made == 0 ) == bOtherFirst )
		{
			NxActorDesc Desc;
			NxBoxShapeDesc Box;
			Box.dimensions.set( 1.0f, Radius, 1.0f );
			NxSphereShapeDesc Ball;
			Ball.radius = Radius;
			if( Shape == WR_BALL )
			{
				Desc.shapes.pushBack( &Ball );
			}
			else
			{
				Desc.shapes.pushBack( &Box );
			}
			NxBodyDesc Body;
			Body.angularDamping = 0.0f;
			Body.linearDamping = 0.0f;
			Body.solverIterationCount = 8;
			Body.maxAngularVelocity = 100.0f;
			Body.mass = OtherMass;
			Body.massSpaceInertia = Shape == WR_BALL ? NxVec3( 0.4f, 0.4f, 0.4f ) * ( OtherMass * Radius * Radius )
				: NxVec3( 1.0625f / 3.0f, 2.0f / 3.0f, 1.0625f / 3.0f ) * OtherMass;
			if( Motion == WR_KINEMATIC )
			{
				Body.flags |= NX_BF_KINEMATIC;
			}
			if( Motion != WR_FIXED )
			{
				Desc.body = &Body;
				Desc.density = 0.0f;
			}
			// (a fixed actor in group 0, as the engine leaves every one: the library's wheels stand on no fixed
			// actor of another group)
			Desc.dominanceGroup = Motion == WR_FIXED ? 0 : OtherGroup;
			Desc.globalPose.t.set( -Aside, -Radius, 0.0f );
			Other = Scene->createActor( Desc );
		}
		else
		{
			NxBoxShapeDesc Hull;
			Hull.dimensions.set( 0.3f, 0.05f, 0.3f );
			Hull.localPose.t.set( 0.0f, 2.0f, 0.0f );
			NxWheelShapeDesc Wheel;
			Wheel.radius = 0.2f;
			Wheel.suspensionTravel = 0.5f;
			Wheel.suspension.spring = 200.0f;
			Wheel.suspension.damper = 20.0f;
			Wheel.inverseWheelMass = 1.0f;
			Wheel.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
			Wheel.lateralTireForceFunction.extremumValue = Wheel.lateralTireForceFunction.asymptoteValue = 0.7f;
			Wheel.lateralTireForceFunction.stiffnessFactor = 2000.0f;
			Wheel.longitudalTireForceFunction.extremumValue = Wheel.longitudalTireForceFunction.asymptoteValue = 0.7f;
			Wheel.longitudalTireForceFunction.stiffnessFactor = 2000.0f;
			Wheel.localPose.M.rotY( 1.5707963f );
			NxActorDesc Desc;
			Desc.shapes.pushBack( &Hull );
			Desc.shapes.pushBack( &Wheel );
			NxBodyDesc Body;
			Body.mass = 2.0f;
			Body.massSpaceInertia.set( 0.3f, 0.3f, 0.3f );
			Body.angularDamping = 0.0f;
			Body.linearDamping = 0.0f;
			Body.solverIterationCount = 8;
			// (no spin limit to meet: where the two libraries apply it differs, that is not what is asked here)
			Body.maxAngularVelocity = 100.0f;
			Desc.body = &Body;
			Desc.density = 0.0f;
			Desc.dominanceGroup = WheelGroup;
			// (the ray, 0.7 long, meets the other 0.45 down: the spring pushed in by a quarter of its travel)
			Desc.globalPose.t.set( 0.0f, Top + 0.45f, Speed > 0.0f ? -0.3f : 0.0f );
			Wheeled = Scene->createActor( Desc );
			Wheeled->setLinearVelocity( NxVec3( 0.0f, 0.0f, Speed ) );
		}
	}
	for( int s=1; s<=6; s++ )
	{
		Step( Scene, StepLength );
		printf( "wheelrow.%s %d", Name, s );
		PrintVec( Wheeled->getLinearVelocity() );
		PrintVec( Wheeled->getAngularVelocity() );
		if( Motion == WR_FREE )
		{
			PrintVec( Other->getLinearVelocity() );
			PrintVec( Other->getAngularVelocity() );
		}
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseWheelRow()
{
	struct FGroups { const char* Name; NxDominanceGroup Wheel, Other; };
	// (the wheel's body against the other: equal, under it, over it; the board on a ragdoll; group 0 over and under)
	static const FGroups Groups[] = { { "eq", 15, 15 }, { "under", 16, 15 }, { "over", 15, 16 }, { "rag", 16, 20 }, { "zero", 0, 15 }, { "onzero", 15, 0 } };
	static const NxReal Masses[] = { 0.13f, 2.0f, 26.0f };
	static const char* MassNames[] = { "m013", "m2", "m26" };
	char Name[128];
	for( int g=0; g<6; g++ )
	{
		for( int Shape=WR_BOX; Shape<=WR_BALL; Shape++ )
		{
			for( int m=0; m<3; m++ )
			{
				for( int Rolling=0; Rolling<2; Rolling++ )
				{
					for( int Off=0; Off<2; Off++ )
					{
						for( int First=0; First<2; First++ )
						{
							sprintf( Name, "%s.%s.%s.%s.%s.%s", Groups[g].Name, Shape == WR_BALL ? "ball" : "box", MassNames[m],
								Rolling ? "roll" : "still", Off ? "aside" : "mid", First ? "otherfirst" : "wheelfirst" );
							RunWheelRow( Name, Groups[g].Wheel, Groups[g].Other, Shape, WR_FREE, Masses[m], Rolling ? 15.0f : 0.0f,
								Off ? ( Shape == WR_BALL ? 0.1f : 0.5f ) : 0.0f, First != 0 );
						}
					}
				}
			}
		}
	}
	for( int g=0; g<3; g++ )
	{
		for( int Shape=WR_BOX; Shape<=WR_BALL; Shape++ )
		{
			for( int Motion=WR_FIXED; Motion<=WR_KINEMATIC; Motion++ )
			{
				for( int Rolling=0; Rolling<2; Rolling++ )
				{
					for( int First=0; First<2; First++ )
					{
						sprintf( Name, "%s.%s.%s.%s.%s", Groups[g].Name, Shape == WR_BALL ? "ball" : "box", Motion == WR_FIXED ? "fixed" : "kinematic",
							Rolling ? "roll" : "still", First ? "otherfirst" : "wheelfirst" );
						RunWheelRow( Name, Groups[g].Wheel, Groups[g].Other, Shape, Motion, 2.0f, Rolling ? 15.0f : 0.0f, 0.0f, First != 0 );
					}
				}
			}
		}
	}
}

static void CaseRock()
{
	//		name				brake	dropped	flags						damper
	RunRock( "braked",			5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f );
	RunRock( "free",			0.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f );
	RunRock( "braked.gently",	5.0f,	0.05f,	NX_WF_CLAMPED_FRICTION,		3.0f );
	RunRock( "braked.damped",	5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		30.0f );
	RunRock( "braked.soft",		5.0f,	0.3f,	0,							3.0f );
	// (on ground that is not level: a twentieth and a fifth up ahead, a twentieth and a tenth up to one side, both)
	RunRock( "uphill",			5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.05f,	0.0f );
	RunRock( "uphill.steep",	5.0f,	0.4f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.2f,	0.0f );
	RunRock( "downhill",		5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	-0.05f,	0.0f );
	RunRock( "aslant",			5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.0f,	0.05f );
	RunRock( "aslant.more",		5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.0f,	0.1f );
	RunRock( "askew",			5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.03f,	0.04f );
	RunRock( "askew.free",		0.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.03f,	0.04f );
	// (twisted: one front wheel on a slab a tenth and a fifth high)
	RunRock( "twisted",			5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.0f,	0.0f,	0.1f );
	RunRock( "twisted.more",	5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.0f,	0.0f,	0.2f );
	RunRock( "twisted.askew",	5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.03f,	0.04f,	0.1f );
	// (with the joint that keeps a car upright: level, tilted short of its limit, at it and past it)
	RunRock( "upright",			5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.0f,	0.0f,	0.0f,	true );
	RunRock( "upright.askew",	5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.03f,	0.04f,	0.0f,	true );
	RunRock( "upright.at",		5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.06f,	0.06f,	0.0f,	true );
	RunRock( "upright.past",	5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.1f,	0.1f,	0.0f,	true );
	RunRock( "upright.twisted",	5.0f,	0.3f,	NX_WF_CLAMPED_FRICTION,		3.0f,	0.03f,	0.04f,	0.2f,	true );
}

static void CaseSkid()
{
	//			name					torque	flags						skid friction	mass	four wheels
	RunSkid( "clamped.smooth",			8.0f,	NX_WF_CLAMPED_FRICTION,		0.0f,			26.0f,	false );
	RunSkid( "clamped.rough",			8.0f,	NX_WF_CLAMPED_FRICTION,		0.5f,			26.0f,	false );
	RunSkid( "clamped.smooth.heavy",	80.0f,	NX_WF_CLAMPED_FRICTION,		0.0f,			400.0f,	false );
	RunSkid( "soft.smooth",				8.0f,	0,							0.0f,			26.0f,	false );
	RunSkid( "soft.rough",				8.0f,	0,							0.5f,			26.0f,	false );
	RunSkid( "clamped.four.wheels",		8.0f,	NX_WF_CLAMPED_FRICTION,		0.0f,			26.0f,	true );
	// (the rubbing skid with fewer and with more solver iterations for the body)
	RunSkid( "clamped.rough.few",		8.0f,	NX_WF_CLAMPED_FRICTION,		0.5f,			26.0f,	false,	4 );
	RunSkid( "clamped.rough.many",		8.0f,	NX_WF_CLAMPED_FRICTION,		0.5f,			26.0f,	false,	16 );
	RunSkid( "soft.rough.few",			8.0f,	0,							0.5f,			26.0f,	false,	4 );
	RunSkid( "soft.rough.many",			8.0f,	0,							0.5f,			26.0f,	false,	16 );
	RunSkid( "soft.smooth.few",			8.0f,	0,							0.0f,			26.0f,	false,	4 );
	RunSkid( "soft.smooth.many",		8.0f,	0,							0.0f,			26.0f,	false,	16 );
	RunSkid( "belly.clamped.smooth",	4.0f,	NX_WF_CLAMPED_FRICTION,		0.0f,			26.0f,	true,	8,	true );
	RunSkid( "belly.clamped.rough",		4.0f,	NX_WF_CLAMPED_FRICTION,		0.5f,			26.0f,	true,	8,	true );
	RunSkid( "belly.soft.smooth",		4.0f,	0,							0.0f,			26.0f,	true,	8,	true );
	RunSkid( "belly.soft.rough",		4.0f,	0,							0.5f,			26.0f,	true,	8,	true );
}

static void CaseStack()
{
	//			name				kind	light	heavy	iterations
	RunStack( "set.equal",			0,		0.05f,	0.05f,	8 );
	RunStack( "set.ten",			0,		0.05f,	0.5f,	8 );
	RunStack( "set.fifty",			0,		0.05f,	2.5f,	8 );
	RunStack( "set.fifty.i4",		0,		0.05f,	2.5f,	4 );
	RunStack( "dropped.ten",		1,		0.05f,	0.5f,	8 );
	RunStack( "dropped.fifty",		1,		0.05f,	2.5f,	8 );
	RunStack( "jointed.ten",		2,		0.05f,	0.5f,	8 );
	RunStack( "jointed.fifty",		2,		0.05f,	2.5f,	8 );
	// the same on a terrain's height field
	RunStack( "terrain.equal",		0,		0.05f,	0.05f,	8, true );
	RunStack( "terrain.fifty",		0,		0.05f,	2.5f,	8, true );
	RunStack( "terrain.dropped",	1,		0.05f,	2.5f,	8, true );
	RunStack( "terrain.jointed",	2,		0.05f,	2.5f,	8, true );
	RunStack( "terrain.ball",		3,		0.05f,	2.5f,	8, true );
	RunStack( "terrain.pressed",	4,		0.05f,	2.5f,	8, true );
	RunStack( "terrain.pressed.off",5,		0.05f,	2.5f,	8, true );
	RunStack( "plane.ball",			3,		0.05f,	2.5f,	8 );
	RunStack( "plane.pressed",		4,		0.05f,	2.5f,	8 );
	RunStack( "plane.pressed.off",	5,		0.05f,	2.5f,	8 );
}

static void CaseStand()
{
	RunStand( "one.slab",		0, 8 );
	RunStand( "front.slab",		1, 8 );
	RunStand( "left.slab",		2, 8 );
	RunStand( "front.two",		3, 8 );
	RunStand( "four.slabs",		4, 8 );
	RunStand( "front.shape",	5, 8 );
	RunStand( "front.slab.i4",	1, 4 );
	RunStand( "four.slabs.i4",	4, 4 );
}

static void CaseNear()
{
	//			name			kind	number	iterations
	RunNear( "none",			0,		0,		8 );
	RunNear( "actor.1",			0,		1,		8 );
	RunNear( "actor.2",			0,		2,		8 );
	RunNear( "actor.3",			0,		3,		8 );
	RunNear( "shapes.3",		1,		3,		8 );
	RunNear( "far.3",			2,		3,		8 );
	RunNear( "kinematic.2",		3,		2,		8 );
	RunNear( "beside.2",		4,		2,		8 );
	RunNear( "none.i4",			0,		0,		4 );
	RunNear( "actor.1.i4",		0,		1,		4 );
	RunNear( "none.i16",		0,		0,		16 );
}

static void CaseLedge()
{
	//			name				height	speed	along		across		spring		damper	slant
	RunLedge( "low.hover",			0.1f,	8.0f,	0.0f,		0.0f,		4000.0f,	300.0f,	0.0f );
	RunLedge( "low.car",			0.1f,	8.0f,	4000.0f,	20000.0f,	4000.0f,	300.0f,	0.0f );
	RunLedge( "mid.hover",			0.2f,	8.0f,	0.0f,		0.0f,		4000.0f,	300.0f,	0.0f );
	RunLedge( "mid.car",			0.2f,	8.0f,	4000.0f,	20000.0f,	4000.0f,	300.0f,	0.0f );
	RunLedge( "mid.hover.fast",		0.2f,	14.0f,	0.0f,		0.0f,		4000.0f,	300.0f,	0.0f );
	RunLedge( "mid.hover.slant",	0.2f,	8.0f,	0.0f,		0.0f,		4000.0f,	300.0f,	0.5f );
	RunLedge( "high.hover",			0.35f,	8.0f,	0.0f,		0.0f,		4000.0f,	300.0f,	0.0f );
	RunLedge( "high.hover.slant",	0.35f,	8.0f,	0.0f,		0.0f,		4000.0f,	300.0f,	0.5f );
	RunLedge( "high.car",			0.35f,	8.0f,	4000.0f,	20000.0f,	4000.0f,	300.0f,	0.0f );
	// (in high.hover.slant a wheel's ray grazes the ledge's edge in the step before it is over it: other slants)
	RunLedge( "high.hover.slant.less",	0.35f,	8.0f,	0.0f,	0.0f,		4000.0f,	300.0f,	0.3f );
	RunLedge( "high.hover.slant.other",	0.35f,	8.0f,	0.0f,	0.0f,		4000.0f,	300.0f,	-0.4f );
	RunLedge( "high.hover.slant.slow",	0.35f,	5.0f,	0.0f,	0.0f,		4000.0f,	300.0f,	0.5f );
	RunLedge( "high.soft",			0.35f,	8.0f,	0.0f,		0.0f,		200.0f,		20.0f,	0.0f );
	// (the body on soft springs is down on its stops, the tops of its suspensions level with a ledge of 0.35: a
	// wheel's ray starts in the ledge's top face there. These two are clear of that.)
	RunLedge( "lower.soft",			0.3f,	8.0f,	0.0f,		0.0f,		200.0f,		20.0f,	0.0f );
	RunLedge( "lower.soft.slow",	0.3f,	3.0f,	0.0f,		0.0f,		200.0f,		20.0f,	0.0f );
	RunLedge( "low.soft",			0.15f,	8.0f,	0.0f,		0.0f,		200.0f,		20.0f,	0.0f );
	RunLedge( "higher.soft",		0.45f,	8.0f,	0.0f,		0.0f,		200.0f,		20.0f,	0.0f );
	RunLedge( "higher.soft.slant",	0.45f,	8.0f,	0.0f,		0.0f,		200.0f,		20.0f,	0.5f );
}

/*-----------------------------------------------------------------------------
	What wakes a body that was put to sleep: the engine puts every new body to sleep and then goes on setting it up.
-----------------------------------------------------------------------------*/

enum ESleepOp
{
	SLEEP_None, SLEEP_CMass, SLEEP_Inertia, SLEEP_MaxAngVel, SLEEP_Mass, SLEEP_Damping, SLEEP_Group, SLEEP_Solver,
	SLEEP_BodyFlag, SLEEP_Pose, SLEEP_Joint, SLEEP_ShapeGroup, SLEEP_ShapeFlag, SLEEP_ShapePose, SLEEP_WheelRadius,
	SLEEP_WheelTravel, SLEEP_WheelSpring, SLEEP_WheelMass, SLEEP_WheelFlags, SLEEP_WheelTire, SLEEP_WheelMotor,
	SLEEP_WheelBrake, SLEEP_WheelSteer, SLEEP_NewShape, SLEEP_Force, SLEEP_Velocity, SLEEP_Neighbour, SLEEP_Max
};
static const char* GSleepNames[SLEEP_Max] =
{
	"none", "cmass", "inertia", "maxangvel", "mass", "damping", "group", "solver",
	"bodyflag", "pose", "joint", "shapegroup", "shapeflag", "shapepose", "wheelradius",
	"wheeltravel", "wheelspring", "wheelmass", "wheelflags", "wheeltire", "wheelmotor",
	"wheelbrake", "wheelsteer", "newshape", "force", "velocity", "neighbour"
};

/** A box with one wheel, asleep at the height given (its box is 0.25 high: below that it is in the ground), then one call. */
static void RunSleep( const char* Prefix, ESleepOp Op, NxReal Height )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	NxWheelShapeDesc WheelDesc;
	WheelDesc.radius = 0.4f;
	WheelDesc.suspensionTravel = 0.3f;
	WheelDesc.suspension.spring = 5000.0f;
	WheelDesc.suspension.damper = 300.0f;
	WheelDesc.inverseWheelMass = 0.1f;
	WheelDesc.localPose.t.set( 0.0f, -0.25f, 0.0f );
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.shapes.pushBack( &WheelDesc );
	NxBodyDesc Body;
	Body.mass = 100.0f;
	Body.massSpaceInertia.set( 140.0f, 170.0f, 35.0f );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Height, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	NxShape* BoxShape = Actor->getShapes()[0];
	NxWheelShape* Wheel = Actor->getShapes()[1]->isWheel() ? (NxWheelShape*)Actor->getShapes()[1] : (NxWheelShape*)Actor->getShapes()[0];
	if( BoxShape == (NxShape*)Wheel )
	{
		BoxShape = Actor->getShapes()[1];
	}
	Actor->putToSleep();
	switch( Op )
	{
	case SLEEP_CMass:		Actor->setCMassOffsetLocalPosition( NxVec3( 0.0f, -0.1f, 0.0f ) ); break;
	case SLEEP_Inertia:		Actor->setMassSpaceInertiaTensor( NxVec3( 150.0f, 180.0f, 40.0f ) ); break;
	case SLEEP_MaxAngVel:	Actor->setMaxAngularVelocity( 3.0f ); break;
	case SLEEP_Mass:		Actor->setMass( 120.0f ); break;
	case SLEEP_Damping:		Actor->setLinearDamping( 0.1f ); Actor->setAngularDamping( 0.1f ); break;
	case SLEEP_Group:		Actor->setGroup( 3 ); break;
	case SLEEP_Solver:		Actor->setSolverIterationCount( 8 ); break;
	case SLEEP_BodyFlag:	Actor->raiseBodyFlag( NX_BF_DISABLE_GRAVITY ); Actor->clearBodyFlag( NX_BF_DISABLE_GRAVITY ); break;
	case SLEEP_Pose:		Actor->setGlobalPosition( NxVec3( 0.0f, Height, 0.5f ) ); break;
	case SLEEP_Joint:
		{
			NxD6JointDesc Joint;
			Joint.actor[0] = Actor;
			Joint.actor[1] = NULL;
			Joint.setGlobalAnchor( NxVec3( 0.0f, Height, 0.0f ) );
			Joint.setGlobalAxis( NxVec3( 0.0f, 1.0f, 0.0f ) );
			Joint.swing1Motion = NX_D6JOINT_MOTION_LIMITED;
			Joint.swing2Motion = NX_D6JOINT_MOTION_LIMITED;
			Joint.swing1Limit.value = 0.5f;
			Joint.swing2Limit.value = 0.5f;
			Scene->createJoint( Joint );
		}
		break;
	case SLEEP_ShapeGroup:	BoxShape->setGroup( 5 ); break;
	case SLEEP_ShapeFlag:	BoxShape->setFlag( NX_SF_DISABLE_RAYCASTING, true ); break;
	case SLEEP_ShapePose:	BoxShape->setLocalPosition( NxVec3( 0.0f, 0.05f, 0.0f ) ); break;
	case SLEEP_WheelRadius:	Wheel->setRadius( 0.45f ); break;
	case SLEEP_WheelTravel:	Wheel->setSuspensionTravel( 0.35f ); break;
	case SLEEP_WheelSpring:
		{
			NxSpringDesc Spring;
			Spring.spring = 6000.0f;
			Spring.damper = 350.0f;
			Wheel->setSuspension( Spring );
		}
		break;
	case SLEEP_WheelMass:	Wheel->setInverseWheelMass( 0.2f ); break;
	case SLEEP_WheelFlags:	Wheel->setWheelFlags( NX_WF_CLAMPED_FRICTION ); break;
	case SLEEP_WheelTire:
		{
			NxTireFunctionDesc Tire;
			Tire.stiffnessFactor = 500000.0f;
			Wheel->setLongitudalTireForceFunction( Tire );
			Wheel->setLateralTireForceFunction( Tire );
		}
		break;
	case SLEEP_WheelMotor:	Wheel->setMotorTorque( 10.0f ); break;
	case SLEEP_WheelBrake:	Wheel->setBrakeTorque( 10.0f ); break;
	case SLEEP_WheelSteer:	Wheel->setSteerAngle( 0.2f ); break;
	case SLEEP_NewShape:
		{
			NxSphereShapeDesc Sphere;
			Sphere.radius = 0.2f;
			Sphere.localPose.t.set( 0.0f, 0.5f, 0.0f );
			Actor->createShape( Sphere );
		}
		break;
	case SLEEP_Force:		Actor->addForce( NxVec3( 0.0f, 0.0f, 1.0f ) ); break;
	case SLEEP_Velocity:	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) ); break;
	case SLEEP_Neighbour:
		{
			// a static box made where the sleeping body is
			NxBoxShapeDesc Other;
			Other.dimensions.set( 0.5f, 0.5f, 0.5f );
			NxActorDesc OtherDesc;
			OtherDesc.shapes.pushBack( &Other );
			OtherDesc.globalPose.t.set( 0.0f, Height, 1.0f );
			Scene->createActor( OtherDesc );
		}
		break;
	default: break;
	}
	// (asked before a step has passed, 2.7 calls a body that was put to sleep awake: not compared)
	for( int i=1; i<=3; i++ )
	{
		Step( Scene );
		printf( "sleep.%s.%s %i %i", Prefix, GSleepNames[Op], i, Actor->isSleeping() ? 1 : 0 );
		PrintVec( Actor->getLinearVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

/** A body made asleep with its lower part inside static ground of one kind: does the library wake it and push it out. */
static void RunSleepIn( const char* Ground, int GroundKind, bool bHullBody, bool bSleep )
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	static const NxVec3 Slab[] =
	{
		NxVec3( -10.0f, -2.0f, -10.0f ), NxVec3( 10.0f, -2.0f, -10.0f ), NxVec3( 10.0f, -2.0f, 10.0f ), NxVec3( -10.0f, -2.0f, 10.0f ),
		NxVec3( -10.0f, 0.0f, -10.0f ), NxVec3( 10.0f, 0.0f, -10.0f ), NxVec3( 10.0f, 0.0f, 10.0f ), NxVec3( -10.0f, 0.0f, 10.0f ),
	};
	NxBoxShapeDesc GroundBox;
	NxConvexShapeDesc GroundHull;
	NxTriangleMeshShapeDesc GroundMesh;
	NxActorDesc GroundDesc;
	if( GroundKind == 0 )
	{
		MakeGround( Scene );
	}
	else if( GroundKind == 1 )
	{
		GroundBox.dimensions.set( 10.0f, 1.0f, 10.0f );
		GroundDesc.shapes.pushBack( &GroundBox );
		GroundDesc.globalPose.t.set( 0.0f, -1.0f, 0.0f );
		Scene->createActor( GroundDesc );
	}
	else if( GroundKind == 2 )
	{
		GroundHull.meshData = CookHull( Slab, 8 );
		GroundDesc.shapes.pushBack( &GroundHull );
		Scene->createActor( GroundDesc );
	}
	else
	{
		static const NxU32 Tris[] = { 4, 6, 5,  4, 7, 6 };
		NxTriangleMeshDesc MeshDesc;
		MeshDesc.numVertices = 8;
		MeshDesc.numTriangles = 2;
		MeshDesc.pointStrideBytes = sizeof(NxVec3);
		MeshDesc.triangleStrideBytes = 3 * sizeof(NxU32);
		MeshDesc.points = Slab;
		MeshDesc.triangles = Tris;
		FMemoryStream MeshData;
		if( !COOKING(NxCookTriangleMesh)( MeshDesc, MeshData ) )
		{
			fprintf( stderr, "the ground did not cook\n" );
			exit( 2 );
		}
		GroundMesh.meshData = GSdk->createTriangleMesh( MeshData );
		GroundDesc.shapes.pushBack( &GroundMesh );
		Scene->createActor( GroundDesc );
	}

	static const NxVec3 Corners[] =
	{
		NxVec3( -1.0f, -0.5f, -2.0f ), NxVec3( 1.0f, -0.5f, -2.0f ), NxVec3( 1.0f, -0.5f, 2.0f ), NxVec3( -1.0f, -0.5f, 2.0f ),
		NxVec3( -1.0f, 0.5f, -2.0f ), NxVec3( 1.0f, 0.5f, -2.0f ), NxVec3( 1.0f, 0.5f, 2.0f ), NxVec3( -1.0f, 0.5f, 2.0f ),
	};
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.5f, 2.0f );
	NxConvexShapeDesc Hull;
	NxActorDesc Desc;
	if( bHullBody )
	{
		Hull.meshData = CookHull( Corners, 8 );
		Desc.shapes.pushBack( &Hull );
	}
	else
	{
		Desc.shapes.pushBack( &Box );
	}
	NxBodyDesc Body;
	Body.mass = 100.0f;
	Body.massSpaceInertia.set( 140.0f, 170.0f, 35.0f );
	Body.sleepEnergyThreshold = 0.5f;
	Body.sleepDamping = 0.2f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.3f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( bSleep )
	{
		Actor->putToSleep();
	}
	for( int i=1; i<=12; i++ )
	{
		Step( Scene );
		printf( "sleep.in.%s.%s%s %i %i", Ground, bHullBody ? "hull" : "box", bSleep ? "" : ".awake", i, Actor->isSleeping() ? 1 : 0 );
		PrintVec( Actor->getGlobalPosition() );
		PrintVec( Actor->getLinearVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

/** A body made where another one sleeps: who is awake afterwards. The first body sleeps properly (steps have passed)
	or was put to sleep in the same frame; the second is put to sleep as the engine does, or left awake. */
/**
 * What wakes a sleeping body: a box asleep in the air (made, put to sleep, never stepped; or left still until it fell
 * asleep on its own), then one push of the size and kind given, along z. Whether it sleeps and its velocities.
 */
static void RunWake( const char* Name, int Kind, NxReal Size, bool bWakeUp, bool bSettled = false, int AsleepSteps = 0, int AwakeSteps = 0 )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, bSettled ? 0.0f : -9.81f, 0.0f ) );
	NxBodyDesc Template;
	Template.sleepEnergyThreshold = 0.5f;
	Template.sleepDamping = 0.2f;
	NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 5.0f, 0.0f ), 100.0f, NxVec3( 140.0f, 170.0f, 35.0f ), &Template, NxVec3( 1.0f, 0.25f, 2.0f ) );
	if( bSettled )
	{
		// (no gravity: it lies still in the air until its counter runs out)
		for( int i=0; i<60 && !Actor->isSleeping(); i++ )
		{
			Step( Scene );
		}
		Scene->setGravity( NxVec3( 0.0f, -9.81f, 0.0f ) );
	}
	else
	{
		for( int i=0; i<AwakeSteps; i++ )
		{
			Step( Scene );
		}
		Actor->putToSleep();
		for( int i=0; i<AsleepSteps; i++ )
		{
			Step( Scene );
		}
	}
	const NxVec3 Push( 0.0f, 0.0f, Size );
	switch( Kind )
	{
	case 0:	Actor->addForce( Push, NX_FORCE, bWakeUp ); break;
	case 1:	Actor->addForce( Push, NX_IMPULSE, bWakeUp ); break;
	case 2:	Actor->addForce( Push, NX_VELOCITY_CHANGE, bWakeUp ); break;
	case 3:	Actor->addForce( Push, NX_ACCELERATION, bWakeUp ); break;
	case 4:	Actor->addTorque( Push, NX_FORCE, bWakeUp ); break;
	case 5:	Actor->addForceAtPos( Push, NxVec3( 0.5f, 5.0f, 0.0f ), NX_FORCE, bWakeUp ); break;
	case 6:	Actor->addLocalForce( Push, NX_FORCE, bWakeUp ); break;
	case 7:	Actor->addTorque( Push, NX_IMPULSE, bWakeUp ); break;
	case 9:	Actor->wakeUp(); break;
	case 10: Actor->setLinearVelocity( Push ); break;
	case 11: Actor->wakeUp(); Actor->addForce( Push, NX_FORCE, bWakeUp ); break;
	default: break;
	}
	for( int i=0; i<=3; i++ )
	{
		if( i > 0 )
		{
			Step( Scene );
		}
		printf( "wake.%s %i %i", Name, i, Actor->isSleeping() ? 1 : 0 );
		PrintVec( Actor->getLinearVelocity() );
		PrintVec( Actor->getAngularVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseWake()
{
	RunWake( "force.1",				0, 1.0f,		true );
	RunWake( "force.10",			0, 10.0f,		true );
	RunWake( "force.100",			0, 100.0f,		true );
	RunWake( "force.1000",			0, 1000.0f,		true );
	RunWake( "force.10000",			0, 10000.0f,	true );
	RunWake( "force.100000",		0, 100000.0f,	true );
	RunWake( "force.10000.nowake",	0, 10000.0f,	false );
	RunWake( "impulse.1",			1, 1.0f,		true );
	RunWake( "impulse.10",			1, 10.0f,		true );
	RunWake( "impulse.100",			1, 100.0f,		true );
	RunWake( "change.001",			2, 0.01f,		true );
	RunWake( "change.01",			2, 0.1f,		true );
	RunWake( "change.1",			2, 1.0f,		true );
	RunWake( "accel.1",				3, 1.0f,		true );
	RunWake( "accel.100",			3, 100.0f,		true );
	RunWake( "torque.1",			4, 1.0f,		true );
	RunWake( "torque.10000",		4, 10000.0f,	true );
	RunWake( "atpos.1",				5, 1.0f,		true );
	RunWake( "atpos.10000",			5, 10000.0f,	true );
	RunWake( "local.1",				6, 1.0f,		true );
	RunWake( "local.10000",			6, 10000.0f,	true );
	RunWake( "torque.impulse.1",	7, 1.0f,		true );
	RunWake( "settled.force.1",		0, 1.0f,		true, true );
	RunWake( "settled.force.10000",	0, 10000.0f,	true, true );
	RunWake( "settled.impulse.1",	1, 1.0f,		true, true );
	RunWake( "settled.none",		8, 0.0f,		true, true );
	RunWake( "wakeup",				9, 0.0f,		true );
	RunWake( "velocity.1",			10, 1.0f,		true );
	RunWake( "wakeup.force.10000",	11, 10000.0f,	true );
	RunWake( "stepped1.force.10000",	0, 10000.0f,	true, false, 1 );
	RunWake( "stepped5.force.10000",	0, 10000.0f,	true, false, 5 );
	RunWake( "stepped1.force.1",	0, 1.0f,		true, false, 1 );
	RunWake( "stepped1.wakeup",		9, 0.0f,		true, false, 1 );
	RunWake( "stepped1.velocity.1",	10, 1.0f,		true, false, 1 );
	RunWake( "stepped1.force.10000.nowake",	0, 10000.0f,	false, false, 1 );
	RunWake( "stepped1.impulse.10.nowake",	1, 10.0f,	false, false, 1 );
	RunWake( "stepped1.torque.10000.nowake",	4, 10000.0f,	false, false, 1 );
	RunWake( "awake3.force.10000.nowake",	0, 10000.0f,	false, false, 0, 3 );
	RunWake( "awake3.force.10000",	0, 10000.0f,	true, false, 0, 3 );
	RunWake( "awake3.velocity.1",	10, 1.0f,		true, false, 0, 3 );
	RunWake( "awake3.wakeup",		9, 0.0f,		true, false, 0, 3 );
	RunWake( "awake3.none",			8, 0.0f,		true, false, 0, 3 );
}

/**
 * What a body keeps of a push given to it before or while it is put to sleep (the Darkwalker's stay-light force:
 * tools/dev/physcall/probes/force-keep.cpp): a box in the air, awake; in step 2 the push and the variant's calls; it
 * sleeps until step 6, is woken there and steps on. Variant 0: pushed, then put to sleep; 1: put to sleep, then pushed
 * without waking; 2: pushed, put to sleep and woken in the same step; 3: as 0, pushed again in step 4 while asleep,
 * without waking; 4: as 3, put to sleep again in step 5.
 */
static void RunKeep( const char* Name, int Kind, int Variant )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 5.0f, 0.0f ), 100.0f, NxVec3( 140.0f, 170.0f, 35.0f ), 0, NxVec3( 1.0f, 0.25f, 2.0f ) );
	for( int i=1; i<=9; i++ )
	{
		const bool bPush = i == 2 || (i == 4 && Variant >= 3);
		if( i == 2 && Variant == 1 )
		{
			Actor->putToSleep();
		}
		if( bPush )
		{
			const bool bWakeUp = !(Variant == 1 || i == 4);
			const NxVec3 Up( 0.0f, 0.1f * 9.81f * 100.0f, 0.0f );
			switch( Kind )
			{
			case 0:	Actor->addForce( Up, NX_FORCE, bWakeUp ); break;
			case 1:	Actor->addForce( Up * 0.01f, NX_ACCELERATION, bWakeUp ); break;
			case 2:	Actor->addTorque( NxVec3( 0.0f, 50.0f, 0.0f ), NX_FORCE, bWakeUp ); break;
			case 3:	Actor->addForceAtPos( Up, Actor->getGlobalPosition() + NxVec3( 0.5f, 0.0f, 0.0f ), NX_FORCE, bWakeUp ); break;
			case 4:	Actor->addForce( Up * 0.01f, NX_IMPULSE, bWakeUp ); break;
			case 5:	Actor->addForce( Up * 0.0001f, NX_VELOCITY_CHANGE, bWakeUp ); break;
			}
		}
		if( i == 2 && Variant != 1 )
		{
			Actor->putToSleep();
		}
		if( i == 5 && Variant == 4 )
		{
			Actor->putToSleep();
		}
		if( i == 6 || (i == 2 && Variant == 2) )
		{
			Actor->wakeUp();
		}
		Step( Scene );
		printf( "keep.%s %i %i", Name, i, Actor->isSleeping() ? 1 : 0 );
		PrintVec( Actor->getGlobalPosition() );
		PrintVec( Actor->getLinearVelocity() );
		PrintVec( Actor->getAngularVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseKeep()
{
	RunKeep( "force",				0, 0 );
	RunKeep( "accel",				1, 0 );
	RunKeep( "torque",				2, 0 );
	RunKeep( "atpos",				3, 0 );
	RunKeep( "impulse",				4, 0 );
	RunKeep( "change",				5, 0 );
	RunKeep( "force.slept",			0, 1 );
	RunKeep( "torque.slept",		2, 1 );
	RunKeep( "force.rewoken",		0, 2 );
	RunKeep( "force.again",			0, 3 );
	RunKeep( "torque.again",		2, 3 );
	RunKeep( "impulse.again",		4, 3 );
	RunKeep( "change.again",		5, 3 );
	RunKeep( "impulse.again.slept",	4, 4 );
}

/**
 * What raises the energy a slow body may keep and still fall asleep (PhysX 3.4 multiplies the threshold by one and
 * the number of the body's shape pairs and joints): a free box moving slowly along z without gravity, alone or with
 * a plane far below it, static rails along its edges whose bounds overlap its own (they do not touch it), wheels of
 * its own touching nothing, a joint to the world. Its speed each step; when its counter is reset shows in when it is
 * damped.
 */
static void RunSleepCount( const char* Name, int Planes, int Rails, int Wheels, int Joints, NxReal Speed = 0.3f, NxReal Height = 5.0f,
	NxReal RailGap = -0.03f, int RailShapes = 1, bool bDynamicRails = false, int BodyShapes = 1, int Filter = 0 )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	for( int p=0; p<Planes; p++ )
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Plane.d = -10.0f * (NxReal)p;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		Scene->createActor( Desc );
	}
	NxActor* Rails_[4] = { NULL, NULL, NULL, NULL };
	if( Filter == 1 )
	{
		Scene->setGroupCollisionFlag( 3, 4, false );
	}
	for( int r=0; r<Rails; r++ )
	{
		// (a long bar turned 45 degrees about z, its bounds RailGap from the box's (less than 0: into them; -0.03:
		// its face 0.15 from the box's edge); the second of two bars of one actor is along the box's other upper
		// edge; a dynamic rail is a kinematic body)
		const NxReal Off = 0.5f + 0.2f * 1.41421356f + RailGap;
		NxBoxShapeDesc Bar[2];
		NxActorDesc Desc;
		for( int b=0; b<RailShapes; b++ )
		{
			Bar[b].dimensions.set( 0.2f, 0.2f, 20.0f );
			Bar[b].localPose.M.rotZ( 0.785398f );
			Bar[b].localPose.t.set( b ? -2.0f * ((r & 1) ? -Off : Off) : 0.0f, 0.0f, 0.0f );
			Desc.shapes.pushBack( &Bar[b] );
		}
		NxBodyDesc RailBody;
		if( bDynamicRails )
		{
			RailBody.mass = 10.0f;
			RailBody.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
			Desc.body = &RailBody;
			Desc.density = 0.0f;
		}
		Desc.globalPose.t.set( (r & 1) ? -Off : Off, Height + ((r & 2) ? -Off : Off), 0.0f );
		if( Filter == 1 )
		{
			// (a group that does not collide with the body's)
			Bar[0].group = 3;
		}
		else if( Filter == 3 )
		{
			Bar[0].shapeFlags |= NX_SF_DISABLE_COLLISION;
		}
		else if( Filter == 5 )
		{
			Desc.flags |= NX_AF_DISABLE_COLLISION;
		}
		NxActor* Rail = Scene->createActor( Desc );
		if( bDynamicRails && Filter != 7 )
		{
			Rail->raiseBodyFlag( NX_BF_KINEMATIC );
		}
		Rails_[r] = Rail;
	}
	NxBoxShapeDesc Box, Twin;
	Box.dimensions.set( 0.5f, 0.5f, 0.5f );
	NxWheelShapeDesc Wheel[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	if( BodyShapes > 1 )
	{
		// (the body's second box beside its first, both under the rail)
		Twin.dimensions.set( 0.5f, 0.5f, 0.5f );
		Twin.localPose.t.set( 0.0f, 0.0f, 1.0f );
		Desc.shapes.pushBack( &Twin );
	}
	for( int w=0; w<Wheels; w++ )
	{
		Wheel[w].radius = 0.2f;
		Wheel[w].suspensionTravel = 0.1f;
		Wheel[w].localPose.t.set( (w & 1) ? 0.3f : -0.3f, -0.5f, (w & 2) ? 0.3f : -0.3f );
		Desc.shapes.pushBack( &Wheel[w] );
	}
	NxBodyDesc Body;
	Body.mass = 50.0f;
	Body.massSpaceInertia.set( 10.0f, 10.0f, 10.0f );
	Body.sleepEnergyThreshold = 0.5f;
	Body.sleepDamping = 0.2f;
	Body.angularDamping = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Height, 0.0f );
	if( Filter == 1 )
	{
		Box.group = 4;
	}
	NxActor* Actor = Scene->createActor( Desc );
	if( Filter == 2 )
	{
		Scene->setActorPairFlags( *Actor, *Rails_[0], NX_IGNORE_PAIR );
	}
	for( int j=0; j<Joints; j++ )
	{
		// (a joint that holds nothing: every motion free)
		NxD6JointDesc Joint;
		Joint.actor[0] = Actor;
		Joint.actor[1] = (Filter == 4 || Filter == 6 || Filter == 7) ? Rails_[0] : NULL;
		if( Filter == 6 )
		{
			Joint.jointFlags |= NX_JF_COLLISION_ENABLED;
		}
		Joint.setGlobalAnchor( NxVec3( 0.0f, Height, 0.0f ) );
		Joint.setGlobalAxis( NxVec3( 0.0f, 1.0f, 0.0f ) );
		Joint.xMotion = Joint.yMotion = Joint.zMotion = NX_D6JOINT_MOTION_FREE;
		Joint.swing1Motion = Joint.swing2Motion = Joint.twistMotion = NX_D6JOINT_MOTION_FREE;
		Scene->createJoint( Joint );
	}
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, Speed ) );
	for( int i=1; i<=150; i++ )
	{
		Step( Scene );
		printf( "sleepcount.%s %i %i %.7f %.7f\n", Name, i, Actor->isSleeping() ? 1 : 0, Actor->getLinearVelocity().magnitude(), Actor->getAngularVelocity().magnitude() );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSleepCount()
{
	//					name			planes	rails	wheels	joints
	RunSleepCount( "alone",			0,		0,		0,		0 );
	RunSleepCount( "plane",			1,		0,		0,		0 );
	RunSleepCount( "planes2",		2,		0,		0,		0 );
	RunSleepCount( "rail1",			0,		1,		0,		0 );
	RunSleepCount( "rail2",			0,		2,		0,		0 );
	RunSleepCount( "rail4",			0,		4,		0,		0 );
	RunSleepCount( "wheel1",		0,		0,		1,		0 );
	RunSleepCount( "wheel4",		0,		0,		4,		0 );
	RunSleepCount( "wheel4.plane",	1,		0,		4,		0 );
	RunSleepCount( "joint1",		0,		0,		0,		1 );
	RunSleepCount( "joint2",		0,		0,		0,		2 );
	RunSleepCount( "plane.rail2",	1,		2,		0,		0 );
	RunSleepCount( "slow.plane",	1,		0,		0,		0,		0.15f );
	RunSleepCount( "slow.rail4",	0,		4,		0,		0,		0.15f );
	// (touching a plane without being pushed: the box within the skin above it, the wheels' rays reaching it, with
	// neither spring nor tire to push)
	RunSleepCount( "plane.touch",	1,		0,		0,		0,		0.3f,	0.51f );
	RunSleepCount( "plane.near",	1,		0,		0,		0,		0.3f,	0.6f );
	RunSleepCount( "wheel1.touch",	1,		0,		1,		0,		0.3f,	0.85f );
	RunSleepCount( "wheel2.touch",	1,		0,		2,		0,		0.3f,	0.85f );
	RunSleepCount( "wheel4.touch",	1,		0,		4,		0,		0.3f,	0.85f );
	RunSleepCount( "plane.touch.wheel4",	1,		0,		4,		0,		0.3f,	0.6f );
	RunSleepCount( "rail.shapes2",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	2 );
	RunSleepCount( "rail.kinematic",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	true );
	RunSleepCount( "rail.body.shapes2",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	false,	2 );
	RunSleepCount( "rail.shapes2.body.shapes2",	0,	1,	0,		0,		0.3f,	5.0f,	-0.03f,	2,	false,	2 );
	RunSleepCount( "rail.group.off",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	false,	1,	1 );
	RunSleepCount( "rail.pair.ignored",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	false,	1,	2 );
	RunSleepCount( "rail.shape.off",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	false,	1,	3 );
	RunSleepCount( "rail.jointed",		0,		1,		0,		1,		0.3f,	5.0f,	-0.03f,	1,	false,	1,	4 );
	RunSleepCount( "rail.far.jointed",	0,		1,		0,		1,		0.3f,	5.0f,	0.3f,	1,	false,	1,	4 );
	RunSleepCount( "rail.actor.off",	0,		1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	false,	1,	5 );
	RunSleepCount( "rail.far.jointed.colliding",	0,	1,	0,	1,		0.3f,	5.0f,	0.3f,	1,	false,	1,	6 );
	RunSleepCount( "rail.jointed.colliding",	0,	1,	0,	1,		0.3f,	5.0f,	-0.03f,	1,	false,	1,	6 );
	RunSleepCount( "kinematic.far.jointed",	0,	1,	0,	1,		0.3f,	5.0f,	0.3f,	1,	true,	1,	4 );
	RunSleepCount( "body.far.jointed",	0,	1,		0,		1,		0.3f,	5.0f,	0.3f,	1,	true,	1,	7 );
	RunSleepCount( "body.near.jointed",	0,	1,		0,		1,		0.3f,	5.0f,	-0.03f,	1,	true,	1,	7 );
	RunSleepCount( "body.near",			0,	1,		0,		0,		0.3f,	5.0f,	-0.03f,	1,	true,	1,	7 );
	{
		static const char* Names[] = { "rail.gap.0", "rail.gap.0.02", "rail.gap.0.05", "rail.gap.0.1", "rail.gap.0.15", "rail.gap.0.2", "rail.gap.0.3" };
		static const NxReal Gaps[] = { 0.0f, 0.02f, 0.05f, 0.1f, 0.15f, 0.2f, 0.3f };
		for( int g=0; g<7; g++ )
		{
			RunSleepCount( Names[g], 0, 1, 0, 0, 0.3f, 5.0f, Gaps[g] );
		}
	}
	{
		// (how near a plane must be to count: the box's lowest face this far above it)
		static const char* Names[] = { "plane.at.0.02", "plane.at.0.05", "plane.at.0.2", "plane.at.0.35", "plane.at.0.5", "plane.at.1", "plane.at.2", "plane.at.3.5",
			"plane.at.0.12", "plane.at.0.14", "plane.at.0.15", "plane.at.0.16", "plane.at.0.18" };
		static const NxReal Gaps[] = { 0.02f, 0.05f, 0.2f, 0.35f, 0.5f, 1.0f, 2.0f, 3.5f, 0.12f, 0.14f, 0.15f, 0.16f, 0.18f };
		for( int g=0; g<13; g++ )
		{
			RunSleepCount( Names[g], 1, 0, 0, 0, 0.3f, 0.5f + Gaps[g] );
		}
	}
}

/**
 * How near a ground must be for PhysX 2.7 to count it with a slow body's contacts (see RunSleepCount): the box of
 * RunSleepCount moving along z without gravity, its lowest face this far above a ground of each kind (0 plane,
 * 1 height field, 2 triangle mesh, 3 box, 4 hull), its skin as given (less than 0: the scene's 0.025).
 */
static void RunSleepGround( const char* Name, int Kind, NxReal Gap, NxReal Skin = -1.0f, NxReal Half = 0.5f )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	MakeRubGround( Scene, Kind, Scene->getMaterialFromIndex( 0 ), 0.5f );
	NxBoxShapeDesc Box;
	Box.dimensions.set( Half, Half, Half );
	if( Skin >= 0.0f )
	{
		Box.skinWidth = Skin;
	}
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	NxBodyDesc Body;
	Body.mass = 50.0f;
	Body.massSpaceInertia.set( 10.0f, 10.0f, 10.0f );
	Body.sleepEnergyThreshold = 0.5f;
	Body.sleepDamping = 0.2f;
	Body.angularDamping = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Half + Gap, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.3f ) );
	for( int i=1; i<=150; i++ )
	{
		Step( Scene );
		printf( "sleepground.%s %i %i %.7f %.7f\n", Name, i, Actor->isSleeping() ? 1 : 0, Actor->getLinearVelocity().magnitude(), Actor->getAngularVelocity().magnitude() );
	}
	GSdk->releaseScene( *Scene );
}

/**
 * How far below its place a wheel reaches for the count of RunSleepCount: the box held high above a plane, one wheel
 * of radius 0.2 and travel 0.1 hanging below it, its lowest point at full travel Gap above the plane (less than 0:
 * into it; the wheel has neither spring nor tire, so it pushes nothing).
 */
static void RunSleepWheelReach( const char* Name, NxReal Gap, int Kind = 0 )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	MakeRubGround( Scene, Kind, Scene->getMaterialFromIndex( 0 ), 0.5f );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 0.5f, 0.5f, 0.5f );
	NxWheelShapeDesc Wheel;
	Wheel.radius = 0.2f;
	Wheel.suspensionTravel = 0.1f;
	Wheel.localPose.t.set( 0.0f, -(3.0f - Gap - 0.3f), 0.0f );
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.shapes.pushBack( &Wheel );
	NxBodyDesc Body;
	Body.mass = 50.0f;
	Body.massSpaceInertia.set( 10.0f, 10.0f, 10.0f );
	Body.sleepEnergyThreshold = 0.5f;
	Body.sleepDamping = 0.2f;
	Body.angularDamping = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 3.0f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.3f ) );
	for( int i=1; i<=150; i++ )
	{
		Step( Scene );
		printf( "sleepground.%s %i %i %.7f %.7f\n", Name, i, Actor->isSleeping() ? 1 : 0, Actor->getLinearVelocity().magnitude(), Actor->getAngularVelocity().magnitude() );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSleepGround()
{
	static const char* Kinds[] = { "plane", "field", "mesh", "box", "hull" };
	static const char* GapNames[] = { "0.01", "0.05", "0.1", "0.12", "0.13", "0.14", "0.2", "0.5", "1", "3" };
	static const NxReal Gaps[] = { 0.01f, 0.05f, 0.1f, 0.12f, 0.13f, 0.14f, 0.2f, 0.5f, 1.0f, 3.0f };
	char Name[64];
	for( int k=0; k<5; k++ )
	{
		for( int g=0; g<10; g++ )
		{
			sprintf( Name, "%s.%s", Kinds[k], GapNames[g] );
			RunSleepGround( Name, k, Gaps[g] );
		}
	}
	// (the skin doubled and halved: whether the reach goes with it)
	static const char* SkinGapNames[] = { "0.05", "0.2", "0.24", "0.26", "0.3" };
	static const NxReal SkinGaps[] = { 0.05f, 0.2f, 0.24f, 0.26f, 0.3f };
	for( int g=0; g<5; g++ )
	{
		sprintf( Name, "plane.skin05.%s", SkinGapNames[g] );
		RunSleepGround( Name, 0, SkinGaps[g], 0.05f );
		sprintf( Name, "plane.skin0125.%s", SkinGapNames[g] );
		RunSleepGround( Name, 0, SkinGaps[g] * 0.25f, 0.0125f );
	}
	// (a box half as large and twice as large: whether the reach goes with its size)
	static const char* SizeGapNames[] = { "0.05", "0.06", "0.07", "0.1", "0.12", "0.13", "0.2", "0.24", "0.26", "0.3" };
	static const NxReal SizeGaps[] = { 0.05f, 0.06f, 0.07f, 0.1f, 0.12f, 0.13f, 0.2f, 0.24f, 0.26f, 0.3f };
	for( int g=0; g<10; g++ )
	{
		sprintf( Name, "plane.small.%s", SizeGapNames[g] );
		RunSleepGround( Name, 0, SizeGaps[g], -1.0f, 0.25f );
		sprintf( Name, "plane.large.%s", SizeGapNames[g] );
		RunSleepGround( Name, 0, SizeGaps[g], -1.0f, 1.0f );
	}
	static const char* ReachNames[] = { "-0.05", "0", "0.05", "0.1", "0.12", "0.13", "0.15", "0.2", "0.25", "0.3", "0.35", "0.5" };
	static const NxReal Reaches[] = { -0.05f, 0.0f, 0.05f, 0.1f, 0.12f, 0.13f, 0.15f, 0.2f, 0.25f, 0.3f, 0.35f, 0.5f };
	for( int g=0; g<12; g++ )
	{
		sprintf( Name, "wheel.plane.%s", ReachNames[g] );
		RunSleepWheelReach( Name, Reaches[g] );
		sprintf( Name, "wheel.mesh.%s", ReachNames[g] );
		RunSleepWheelReach( Name, Reaches[g], 2 );
		sprintf( Name, "wheel.box.%s", ReachNames[g] );
		RunSleepWheelReach( Name, Reaches[g], 3 );
	}
}

/**
 * How a body made sunk into the ground is pushed out: no gravity, the body made Depth into it and still, then three
 * steps: its height, its upward speed and its spin each step. A box (four contacts), a capsule lying down (two), a
 * ball (one); the solver's iterations as given; a plane, or (".field", ".mesh", ".box") a height field, a triangle
 * mesh or a static box, the ground kinds of MakeRubGround.
 */
static void RunDepen( const char* Name, int Kind, NxReal Depth, NxU32 Iterations, int Ground = 0 )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	MakeRubGround( Scene, Ground, Scene->getMaterialFromIndex( 0 ), 0.5f );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 0.5f, 0.1f, 0.5f );
	NxCapsuleShapeDesc Capsule;
	Capsule.radius = 0.1f;
	Capsule.height = 1.0f;
	// (lying along z; Kind 3 the other way round, Kind 4 along x)
	if( Kind == 4 )
	{
		Capsule.localPose.M.rotZ( 1.5707963f );
	}
	else
	{
		Capsule.localPose.M.rotX( Kind == 3 ? -1.5707963f : 1.5707963f );
	}
	NxSphereShapeDesc Ball;
	Ball.radius = 0.1f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( Kind == 0 ? (NxShapeDesc*)&Box : Kind == 2 ? (NxShapeDesc*)&Ball : (NxShapeDesc*)&Capsule );
	NxBodyDesc Body;
	Body.mass = 10.0f;
	Body.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.1f - Depth, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=1; s<=3; s++ )
	{
		Actor->wakeUp();
		Step( Scene );
		const NxVec3 W = Actor->getAngularVelocity();
		printf( "depen.%s %d %.5f %.5f %.5f %.5f %.5f\n", Name, s, Actor->getGlobalPosition().y - 0.1f, Actor->getLinearVelocity().y, W.x, W.y, W.z );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseDepen()
{
	static const char* Kinds[] = { "box", "capsule", "ball", "capsule.back", "capsule.across" };
	static const char* DepthNames[] = { "0.03", "0.06", "0.1", "0.2", "0.4" };
	static const NxReal Depths[] = { 0.03f, 0.06f, 0.1f, 0.2f, 0.4f };
	static const NxU32 Iterations[] = { 1, 2, 4, 8, 16 };
	char Name[64];
	for( int k=0; k<5; k++ )
	{
		for( int d=0; d<5; d++ )
		{
			for( int i=0; i<5; i++ )
			{
				sprintf( Name, "%s.%s.iter%u", Kinds[k], DepthNames[d], Iterations[i] );
				RunDepen( Name, k, Depths[d], Iterations[i] );
			}
			static const char* Grounds[] = { "", "field", "mesh", "box" };
			for( int g=1; g<4; g++ )
			{
				sprintf( Name, "%s.%s.%s", Kinds[k], DepthNames[d], Grounds[g] );
				RunDepen( Name, k, Depths[d], 8, g );
			}
		}
	}
}

/** Every contact point a pair reports in a step, in the library's order: where on the watched body (its own frame), the normal, the separation. */
struct FContactDump : public NxUserContactReport
{
	NxActor*	Watched;
	const char*	Name;
	int			Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		NxContactStreamIterator It( Pair.stream );
		int Index = 0;
		while( It.goNextPair() )
		{
			while( It.goNextPatch() )
			{
				const NxVec3 Normal = It.getPatchNormal() * ( Pair.actors[0] == Watched ? 1.0f : -1.0f );
				while( It.goNextPoint() )
				{
					NxVec3 Local;
					Watched->getGlobalPose().multiplyByInverseRT( It.getPoint(), Local );
					printf( "contacts.%s %d %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, Step, Index++, Local.x, Local.y, Local.z, Normal.x, Normal.y, Normal.z, It.getSeparation() );
				}
			}
		}
	}
};
static FContactDump GDump;

/**
 * The contacts of a body made sunk into the ground (see RunDepen), as the library reports them in the first two
 * steps: which points of the body, in which order, how deep.
 */
static void RunContacts( const char* Name, int Kind, NxReal Depth, int Ground )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	MakeRubGround( Scene, Ground, Scene->getMaterialFromIndex( 0 ), 0.5f );
	NxActor* GroundActor = Scene->getActors()[Scene->getNbActors() - 1];
	NxBoxShapeDesc Box;
	Box.dimensions.set( 0.5f, 0.1f, 0.5f );
	NxCapsuleShapeDesc Capsule;
	Capsule.radius = 0.1f;
	Capsule.height = 1.0f;
	Capsule.localPose.M.rotX( 1.5707963f );
	NxSphereShapeDesc Ball;
	Ball.radius = 0.1f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( Kind == 0 ? (NxShapeDesc*)&Box : Kind == 2 ? (NxShapeDesc*)&Ball : (NxShapeDesc*)&Capsule );
	NxBodyDesc Body;
	Body.mass = 10.0f;
	Body.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
	Body.sleepLinearVelocity = Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.1f - Depth, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	GDump.Watched = Actor;
	GDump.Name = Name;
	Scene->setUserContactReport( &GDump );
	Scene->setActorPairFlags( *Actor, *GroundActor, NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	for( int s=1; s<=2; s++ )
	{
		GDump.Step = s;
		Actor->wakeUp();
		Step( Scene );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseContacts()
{
	static const char* Kinds[] = { "box", "capsule", "ball" };
	static const char* Grounds[] = { "plane", "field", "mesh", "box", "hull" };
	char Name[64];
	for( int k=0; k<3; k++ )
	{
		for( int g=0; g<5; g++ )
		{
			sprintf( Name, "%s.%s.0.03", Kinds[k], Grounds[g] );
			RunContacts( Name, k, 0.03f, g );
			sprintf( Name, "%s.%s.0.1", Kinds[k], Grounds[g] );
			RunContacts( Name, k, 0.1f, g );
		}
	}
}

/*-----------------------------------------------------------------------------
	Cloth: a square sheet of 11 x 11 particles, a unit across, hung by its top row or dropped onto a box. Its
	centre, its size and the height of its lowest row, every five steps.
-----------------------------------------------------------------------------*/

static NxClothMesh* MakeSheet()
{
	static NxClothMesh* Mesh = NULL;
	if( Mesh )
	{
		return Mesh;
	}
	COOKING(NxInitCooking)( NULL, &GOutput );
	static NxVec3 Points[11 * 11];
	static NxU32 Tris[10 * 10 * 6];
	for( int r=0; r<11; r++ )
	{
		for( int c=0; c<11; c++ )
		{
			// (upright, in the plane x-y: row 0 at the top; each product rounded to a float before the sum, so that every
			// build, x87 or SSE, folded or not, gives the cooker the same points: its order turns on their last bits)
			volatile NxReal X = 0.1f * (NxReal)c, Y = 0.1f * (NxReal)r;
			Points[r * 11 + c].set( X - 0.5f, 1.0f - Y, 0.0f );
		}
	}
	int n = 0;
	for( int r=0; r<10; r++ )
	{
		for( int c=0; c<10; c++ )
		{
			const NxU32 a = r * 11 + c, b = a + 1, d = a + 11, e = d + 1;
			Tris[n++] = a; Tris[n++] = d; Tris[n++] = b;
			Tris[n++] = b; Tris[n++] = d; Tris[n++] = e;
		}
	}
	NxClothMeshDesc Desc;
	Desc.numVertices = 11 * 11;
	Desc.numTriangles = 10 * 10 * 2;
	Desc.pointStrideBytes = sizeof(NxVec3);
	Desc.triangleStrideBytes = 3 * sizeof(NxU32);
	Desc.points = Points;
	Desc.triangles = Tris;
	FMemoryStream Data;
	if( !COOKING(NxCookClothMesh)( Desc, Data ) )
	{
		fprintf( stderr, "the cloth mesh did not cook\n" );
		exit( 2 );
	}
	Mesh = GSdk->createClothMesh( Data );
	return Mesh;
}

static void RunCloth( const char* Name, int Kind, NxU32 Flags, NxReal Stretch, NxReal Bend, NxReal Damping, const NxVec3& Wind )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	if( Kind == 1 )
	{
		// a box under the sheet, which is laid flat above it and let fall
		NxBoxShapeDesc Box;
		Box.dimensions.set( 0.2f, 0.2f, 0.2f );
		NxActorDesc BoxDesc;
		BoxDesc.shapes.pushBack( &Box );
		BoxDesc.globalPose.t.set( 0.0f, 0.2f, 0.0f );
		Scene->createActor( BoxDesc );
	}
	static NxVec3 Pos[11 * 11], Normals[11 * 11];
	static NxU32 Indices[10 * 10 * 6];
	static NxU32 NumPos, NumIndices, Dirty;
	NxClothDesc Desc;
	Desc.clothMesh = MakeSheet();
	Desc.flags = NX_CLF_GRAVITY | Flags;
	Desc.thickness = 0.02f;
	Desc.stretchingStiffness = Stretch;
	Desc.bendingStiffness = Bend;
	Desc.dampingCoefficient = Damping;
	Desc.externalAcceleration = Wind;
	if( Kind == 1 )
	{
		// (flat: the plane x-z, half a unit above the box's top)
		Desc.globalPose.M.rotX( -1.5707963f );
		Desc.globalPose.t.set( 0.0f, 0.9f, 1.0f );
	}
	else
	{
		Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
	}
	Desc.meshData.verticesPosBegin = Pos;
	Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals;
	Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 11 * 11;
	Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices;
	Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 10 * 10 * 6;
	Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	if( !Cloth )
	{
		printf( "cloth.%s 0 -1\n", Name );
		GSdk->releaseScene( *Scene );
		return;
	}
	if( Kind == 0 )
	{
		// hung by its top row where it is
		NxVec3 At[11 * 11];
		Cloth->getPositions( At, sizeof(NxVec3) );
		for( int c=0; c<11; c++ )
		{
			Cloth->attachVertexToGlobalPosition( c, At[c] );
		}
	}
	for( int s=1; s<=120; s++ )
	{
		Step( Scene );
		if( s % 5 == 0 )
		{
			NxVec3 At[11 * 11];
			Cloth->getPositions( At, sizeof(NxVec3) );
			NxBounds3 B;
			B.setEmpty();
			NxVec3 Middle( 0.0f, 0.0f, 0.0f );
			NxReal Low = 0.0f;
			for( int i=0; i<11 * 11; i++ )
			{
				B.include( At[i] );
				Middle += At[i] * (1.0f / 121.0f);
			}
			for( int c=0; c<11; c++ )
			{
				Low += At[110 + c].y / 11.0f;
			}
			printf( "cloth.%s %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", Name, s, Middle.x, Middle.y, Middle.z,
				B.max.x - B.min.x, B.max.y - B.min.y, B.max.z - B.min.z, Low );
		}
	}
	Scene->releaseCloth( *Cloth );
	GSdk->releaseScene( *Scene );
}

static void CaseCloth()
{
	//				name					kind	flags							stretch	bend	damping	wind
	RunCloth( "hung",				0,		0,								1.0f,	1.0f,	0.5f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunCloth( "hung.bending",		0,		NX_CLF_BENDING,					1.0f,	1.0f,	0.5f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunCloth( "hung.soft",			0,		0,								0.5f,	1.0f,	0.5f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunCloth( "hung.damped",		0,		NX_CLF_DAMPING,					1.0f,	1.0f,	0.5f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunCloth( "hung.wind",			0,		0,								1.0f,	1.0f,	0.5f,	NxVec3( 0.0f, 0.0f, 3.0f ) );
	RunCloth( "dropped",			1,		0,								1.0f,	1.0f,	0.5f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
	RunCloth( "dropped.bending",	1,		NX_CLF_BENDING,					1.0f,	0.5f,	0.5f,	NxVec3( 0.0f, 0.0f, 0.0f ) );
}

static void RunSleepPair( const char* Name, bool bFirstSettled, bool bSecondSleeps, bool bApart )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	NxBodyDesc Template;
	Template.sleepEnergyThreshold = 0.5f;
	Template.sleepDamping = 0.2f;
	NxActor* First = MakeBody( Scene, NxVec3( 0.0f, 0.5f, 0.0f ), 50.0f, NxVec3( 10.0f, 10.0f, 10.0f ), &Template );
	First->putToSleep();
	if( bFirstSettled )
	{
		for( int i=0; i<5; i++ )
		{
			Step( Scene );
		}
	}
	NxActor* Second = MakeBody( Scene, NxVec3( bApart ? 3.0f : 0.3f, 1.0f, 0.0f ), 100.0f, NxVec3( 140.0f, 170.0f, 35.0f ), &Template, NxVec3( 1.0f, 0.5f, 2.0f ) );
	if( bSecondSleeps )
	{
		Second->putToSleep();
	}
	for( int i=1; i<=12; i++ )
	{
		Step( Scene );
		printf( "sleep.pair.%s %i %i %i", Name, i, First->isSleeping() ? 1 : 0, Second->isSleeping() ? 1 : 0 );
		PrintVec( First->getLinearVelocity() );
		PrintVec( Second->getLinearVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

/** When a slow body falls asleep: the engine's thresholds, a speed or a spin, with or without a small force every step
	(Push: 0 none, 1 a force that does not wake, 2 one that does, 3 and up other calls), free or lying on the ground. */
/**
 * Sleep damping alone: a free body moving or spinning slowly, with the engine's damping for bodies that are about to
 * sleep (0.2 for a physics asset's body) or another, and energy thresholds. Its speed each step to six digits.
 */
static void RunSleepDamp( const char* Name, NxReal Speed, NxReal Spin, NxReal Damping, NxReal Threshold, NxReal Mass )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxBodyDesc Template;
	Template.sleepEnergyThreshold = Threshold;
	Template.sleepDamping = Damping;
	Template.angularDamping = 0.0f;
	NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 5.0f, 0.0f ), Mass, NxVec3( 0.2f, 0.2f, 0.2f ) * Mass, &Template );
	Actor->setLinearVelocity( NxVec3( Speed, 0.0f, 0.0f ) );
	Actor->setAngularVelocity( NxVec3( 0.0f, Spin, 0.0f ) );
	for( int i=1; i<=150; i++ )
	{
		Step( Scene );
		printf( "sleepdamp.%s %i %i %.7f %.7f\n", Name, i, Actor->isSleeping() ? 1 : 0, Actor->getLinearVelocity().magnitude(), Actor->getAngularVelocity().magnitude() );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSleepDamp()
{
	//				name				speed	spin	damping	threshold	mass
	RunSleepDamp( "lin.03",			0.3f,	0.0f,	0.2f,	0.5f,		50.0f );
	RunSleepDamp( "lin.03.nodamp",	0.3f,	0.0f,	0.0f,	0.5f,		50.0f );
	RunSleepDamp( "lin.03.damp1",	0.3f,	0.0f,	1.0f,	0.5f,		50.0f );
	RunSleepDamp( "lin.03.light",	0.3f,	0.0f,	0.2f,	0.5f,		1.0f );
	RunSleepDamp( "lin.03.low",		0.3f,	0.0f,	0.2f,	0.01f,		50.0f );
	RunSleepDamp( "lin.03.high",	0.3f,	0.0f,	0.2f,	10.0f,		50.0f );
	RunSleepDamp( "lin.1",			1.0f,	0.0f,	0.2f,	0.5f,		50.0f );
	RunSleepDamp( "lin.01",			0.1f,	0.0f,	0.2f,	0.5f,		50.0f );
	RunSleepDamp( "ang.05",			0.0f,	0.5f,	0.2f,	0.5f,		50.0f );
	RunSleepDamp( "ang.2",			0.0f,	2.0f,	0.2f,	0.5f,		50.0f );
	RunSleepDamp( "both",			0.3f,	0.5f,	0.2f,	0.5f,		50.0f );
	RunSleepDamp( "lin.03.t2",		0.3f,	0.0f,	0.2f,	2.0f,		50.0f );
	RunSleepDamp( "lin.03.t01",		0.3f,	0.0f,	0.2f,	0.1f,		50.0f );
	RunSleepDamp( "lin.03.damp05",	0.3f,	0.0f,	0.5f,	0.5f,		50.0f );
	RunSleepDamp( "lin.06",			0.6f,	0.0f,	0.2f,	0.5f,		50.0f );
}

static void RunSleepTime( const char* Name, NxReal Speed, NxReal Spin, int Push, bool bOnGround, NxReal Threshold = 0.5f )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, bOnGround ? -9.81f : 0.0f, 0.0f ) );
	if( bOnGround )
	{
		MakeGround( Scene );
	}
	NxBodyDesc Template;
	Template.sleepEnergyThreshold = Threshold;
	Template.sleepDamping = 0.2f;
	Template.angularDamping = 0.0f;
	NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, bOnGround ? 0.5f : 5.0f, 0.0f ), 50.0f, NxVec3( 10.0f, 10.0f, 10.0f ), &Template );
	Actor->setLinearVelocity( NxVec3( Speed, 0.0f, 0.0f ) );
	Actor->setAngularVelocity( NxVec3( 0.0f, Spin, 0.0f ) );
	int SleptAt = -1;
	for( int i=1; i<=90; i++ )
	{
		if( Push && !Actor->isSleeping() )
		{
			switch( Push )
			{
			case 1:		Actor->addForce( NxVec3( 5.0f, 0.0f, 0.0f ), NX_FORCE, false ); break;
			case 2:		Actor->addForce( NxVec3( 5.0f, 0.0f, 0.0f ), NX_FORCE, true ); break;
			case 3:		Actor->setLinearVelocity( Actor->getLinearVelocity() ); break;
			case 4:		Actor->addTorque( NxVec3( 0.0f, 0.2f, 0.0f ) ); break;
			case 5:		Actor->setGlobalPosition( Actor->getGlobalPosition() ); break;
			case 6:		Actor->addForceAtPos( NxVec3( 5.0f, 0.0f, 0.0f ), Actor->getGlobalPosition() ); break;
			case 7:		Actor->setAngularVelocity( Actor->getAngularVelocity() ); break;
			case 8:		Actor->wakeUp(); break;
			case 9:		Actor->addForce( NxVec3( 0.0f, 0.0f, 0.0f ) ); break;
			default:	break;
			}
		}
		Step( Scene );
		if( SleptAt < 0 && Actor->isSleeping() )
		{
			SleptAt = i;
		}
		if( i % 10 == 0 )
		{
			printf( "sleep.time.%s %i %i %i %.4f %.4f\n", Name, i, Actor->isSleeping() ? 1 : 0, SleptAt, Actor->getLinearVelocity().magnitude(), Actor->getAngularVelocity().magnitude() );
		}
	}
	GSdk->releaseScene( *Scene );
}

/** A body that sleeps properly (steps have passed) is given a speed or a spin: is it awake then, and for how long. */
static void RunSleepSet( const char* Name, NxReal Speed, NxReal Spin, bool bSetSpeed, bool bSetSpin )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxBodyDesc Template;
	Template.sleepEnergyThreshold = 0.5f;
	Template.sleepDamping = 0.2f;
	Template.angularDamping = 0.0f;
	NxActor* Actor = MakeBody( Scene, NxVec3( 0.0f, 5.0f, 0.0f ), 50.0f, NxVec3( 10.0f, 10.0f, 10.0f ), &Template );
	Actor->putToSleep();
	for( int i=0; i<3; i++ )
	{
		Step( Scene );
	}
	if( bSetSpeed )
	{
		Actor->setLinearVelocity( NxVec3( Speed, 0.0f, 0.0f ) );
	}
	if( bSetSpin )
	{
		Actor->setAngularVelocity( NxVec3( 0.0f, Spin, 0.0f ) );
	}
	int SleptAt = -1;
	// (2.7 wakes it in the next step, not at the call, and keeps a velocity too small to wake it as a number: not compared)
	for( int i=1; i<=40; i++ )
	{
		Step( Scene );
		if( SleptAt < 0 && Actor->isSleeping() )
		{
			SleptAt = i;
		}
		if( i <= 2 || i % 10 == 0 )
		{
			const bool bAsleep = Actor->isSleeping();
			printf( "sleep.set.%s %i %i %i %.4f %.4f\n", Name, i, bAsleep ? 1 : 0, SleptAt, bAsleep ? 0.0f : Actor->getLinearVelocity().magnitude(), bAsleep ? 0.0f : Actor->getAngularVelocity().magnitude() );
		}
	}
	GSdk->releaseScene( *Scene );
}

/** A body on four wheels dropped a little and left alone: when it falls asleep on its suspension
	(PHYSCALL_EVERY in the environment prints every step instead of every 25th). */
static void RunSleepWheels( const char* Name, NxReal Spring, NxReal Damper, NxReal Mass, NxReal Brake, NxReal Threshold = 0.5f )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = Spring;
		Wheels[w].suspension.damper = Damper;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 4000.0f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 20000.0f;
		Wheels[w].brakeTorque = Brake;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * 1.4f, Mass * 1.7f, Mass * 0.35f );
	Body.sleepEnergyThreshold = Threshold;
	Body.sleepDamping = 0.2f;
	Body.solverIterationCount = 8;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 1.0f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	int SleptAt = -1;
	for( int i=1; i<=300; i++ )
	{
		Step( Scene );
		if( SleptAt < 0 && Actor->isSleeping() )
		{
			SleptAt = i;
		}
		if( i % 25 == 0 || getenv("PHYSCALL_EVERY") )
		{
			printf( "sleep.wheels.%s %i %i %i %.4f %.4f\n", Name, i, Actor->isSleeping() ? 1 : 0, SleptAt, Actor->getGlobalPosition().y, Actor->isSleeping() ? 0.0f : Actor->getLinearVelocity().y );
		}
	}
	GSdk->releaseScene( *Scene );
}

static void CaseSleep()
{
	for( int Op=0; Op<SLEEP_Max; Op++ )
	{
		RunSleep( "air", (ESleepOp)Op, 1.2f );
	}
	// resting on its wheel, and with its box in the ground
	RunSleep( "wheel", SLEEP_None, 0.8f );
	RunSleep( "ground", SLEEP_None, 0.1f );
	RunSleep( "ground", SLEEP_CMass, 0.1f );
	RunSleep( "ground", SLEEP_WheelSpring, 0.1f );
	RunSleepTime( "free.lin.005", 0.05f, 0.0f, 0, false );
	RunSleepTime( "free.lin.03", 0.3f, 0.0f, 0, false );
	RunSleepTime( "free.lin.09", 0.9f, 0.0f, 0, false );
	RunSleepTime( "free.lin.11", 1.1f, 0.0f, 0, false );
	RunSleepTime( "free.ang.005", 0.0f, 0.05f, 0, false );
	RunSleepTime( "free.ang.05", 0.0f, 0.5f, 0, false );
	RunSleepTime( "free.ang.15", 0.0f, 1.5f, 0, false );
	RunSleepTime( "free.ang.3", 0.0f, 3.0f, 0, false );
	RunSleepTime( "sensitive.lin.005", 0.05f, 0.0f, 0, false, 0.01f );
	RunSleepTime( "sensitive.lin.03", 0.3f, 0.0f, 0, false, 0.01f );
	RunSleepTime( "push.quiet", 0.02f, 0.0f, 1, false );
	RunSleepTime( "push.waking", 0.02f, 0.0f, 2, false );
	RunSleepTime( "set.velocity", 0.02f, 0.0f, 3, false );
	RunSleepTime( "push.torque", 0.02f, 0.0f, 4, false );
	RunSleepTime( "set.position", 0.02f, 0.0f, 5, false );
	RunSleepTime( "push.atpos", 0.02f, 0.0f, 6, false );
	RunSleepTime( "set.spin", 0.02f, 0.0f, 7, false );
	RunSleepTime( "wake", 0.02f, 0.0f, 8, false );
	RunSleepTime( "push.nothing", 0.02f, 0.0f, 9, false );
	RunSleepTime( "ground.still", 0.0f, 0.0f, 0, true );
	RunSleepTime( "ground.slide", 0.3f, 0.0f, 0, true );
	RunSleepTime( "ground.push.quiet", 0.0f, 0.0f, 1, true );
	RunSleepTime( "ground.push.waking", 0.0f, 0.0f, 2, true );
	RunSleepSet( "speed.zero", 0.0f, 0.0f, true, false );
	RunSleepSet( "speed.small", 0.02f, 0.0f, true, false );
	RunSleepSet( "speed.large", 2.0f, 0.0f, true, false );
	RunSleepSet( "speed.01", 0.1f, 0.0f, true, false );
	RunSleepSet( "speed.02", 0.2f, 0.0f, true, false );
	RunSleepSet( "speed.05", 0.5f, 0.0f, true, false );
	RunSleepSet( "speed.09", 0.9f, 0.0f, true, false );
	RunSleepSet( "speed.11", 1.1f, 0.0f, true, false );
	RunSleepSet( "spin.05", 0.0f, 0.5f, false, true );
	RunSleepSet( "spin.15", 0.0f, 1.5f, false, true );
	RunSleepSet( "spin.25", 0.0f, 2.5f, false, true );
	RunSleepSet( "spin.zero", 0.0f, 0.0f, false, true );
	RunSleepSet( "spin.small", 0.0f, 0.02f, false, true );
	RunSleepSet( "spin.large", 0.0f, 2.0f, false, true );
	RunSleepWheels( "car", 4000.0f, 300.0f, 400.0f, 0.0f );
	RunSleepWheels( "car.braked", 4000.0f, 300.0f, 400.0f, 8.0f );
	RunSleepWheels( "soft", 200.0f, 20.0f, 20.0f, 0.0f );
	RunSleepWheels( "undamped", 4000.0f, 30.0f, 400.0f, 8.0f );
	RunSleepWheels( "bottomed", 200.0f, 20.0f, 400.0f, 8.0f );
	// (the library's own threshold is 0.005, a "sensitive" body of the engine has 0.01, the others 0.5; one step of
	// gravity is 0.1635 here, and half its square 0.0134)
	RunSleepWheels( "threshold.default", 4000.0f, 300.0f, 400.0f, 8.0f, -1.0f );
	RunSleepWheels( "threshold.0010", 4000.0f, 300.0f, 400.0f, 8.0f, 0.010f );
	RunSleepWheels( "threshold.0013", 4000.0f, 300.0f, 400.0f, 8.0f, 0.013f );
	RunSleepWheels( "threshold.0014", 4000.0f, 300.0f, 400.0f, 8.0f, 0.014f );
	RunSleepWheels( "threshold.0020", 4000.0f, 300.0f, 400.0f, 8.0f, 0.020f );
	RunSleepWheels( "threshold.0050", 4000.0f, 300.0f, 400.0f, 8.0f, 0.050f );
	RunSleepPair( "settled.asleep", true, true, false );
	RunSleepPair( "settled.awake", true, false, false );
	RunSleepPair( "fresh.asleep", false, true, false );
	RunSleepPair( "fresh.awake", false, false, false );
	RunSleepPair( "apart.asleep", true, true, true );
	static const char* Grounds[] = { "plane", "box", "hull", "mesh" };
	for( int g=0; g<4; g++ )
	{
		RunSleepIn( Grounds[g], g, false, true );
		RunSleepIn( Grounds[g], g, true, true );
		RunSleepIn( Grounds[g], g, true, false );
	}
}

/*-----------------------------------------------------------------------------
	The hulls a map asks for, cooked again as the engine cooks them: PHYSCALL_HULLS=<file> as the layer writes it
	(NXCOMPAT_HULLS=<file> on a game run: one line per hull, its flags, skin width and points). Per hull, in the
	file's order: how many vertices and triangles the hull has, and how far it reaches along 168 directions (the
	six axes and 162 spread over the sphere), which hulls.py compares between two libraries and with the points
	themselves, and whether the engine would make a box shape of it. Without the variable the case prints nothing.
-----------------------------------------------------------------------------*/

// The engine's test for a hull it makes a box shape instead (RepresentConvexAsBox, UnNovodexGeomUtils.cpp): eight
// vertices, twelve triangles whose normals fall in three orthogonal pairs, to a thousandth of a radian.
static bool HullIsBox( NxConvexMesh* Mesh )
{
	const NxReal Eps = 0.001f, Same = 1.0f - 0.5f * Eps * Eps;
	if( Mesh->getCount( 0, NX_ARRAY_VERTICES ) != 8 || Mesh->getCount( 0, NX_ARRAY_TRIANGLES ) != 12 )
	{
		return false;
	}
	const NxU8* Verts = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES );
	const NxU8* Tris = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_TRIANGLES );
	const NxU32 VStride = Mesh->getStride( 0, NX_ARRAY_VERTICES ), TStride = Mesh->getStride( 0, NX_ARRAY_TRIANGLES );
	const bool Short = Mesh->getFormat( 0, NX_ARRAY_TRIANGLES ) == NX_FORMAT_SHORT;
	NxVec3 Normal[3];
	int Found = 0, Count[3] = { 0, 0, 0 }, Anti[3] = { 0, 0, 0 };
	for( int t=0; t<12; t++ )
	{
		NxU32 Index[3];
		for( int k=0; k<3; k++ )
		{
			Index[k] = Short ? ((const NxU16*)( Tris + t * TStride ))[k] : ((const NxU32*)( Tris + t * TStride ))[k];
		}
		const NxVec3& A = *(const NxVec3*)( Verts + Index[0] * VStride );
		const NxVec3& B = *(const NxVec3*)( Verts + Index[1] * VStride );
		const NxVec3& C = *(const NxVec3*)( Verts + Index[2] * VStride );
		NxVec3 N;
		N.cross( B - A, C - A );
		N.normalize();
		int j;
		for( j=0; j<Found; j++ )
		{
			const NxReal Proj = N.dot( Normal[j] );
			if( Proj > Same ) { Count[j]++; break; }
			if( Proj < -Same ) { Anti[j]++; break; }
		}
		if( j == Found )
		{
			if( Found >= 3 )
			{
				return false;
			}
			Normal[Found] = N;
			Count[Found++]++;
		}
	}
	return Found == 3 && Count[0] == 2 && Count[1] == 2 && Count[2] == 2 && Anti[0] == 2 && Anti[1] == 2 && Anti[2] == 2
		&& NxMath::abs( Normal[0].dot( Normal[1] ) ) <= Eps && NxMath::abs( Normal[1].dot( Normal[2] ) ) <= Eps && NxMath::abs( Normal[2].dot( Normal[0] ) ) <= Eps;
}

static void CaseHulls()
{
	const char* Path = getenv( "PHYSCALL_HULLS" );
	FILE* File = Path ? fopen( Path, "r" ) : NULL;
	if( !File )
	{
		return;
	}
	COOKING(NxInitCooking)( NULL, &GOutput );
	static const int NumDirs = 168;
	static NxVec3 Dirs[NumDirs];
	static const NxVec3 Axes[6] = { NxVec3( 1, 0, 0 ), NxVec3( -1, 0, 0 ), NxVec3( 0, 1, 0 ), NxVec3( 0, -1, 0 ), NxVec3( 0, 0, 1 ), NxVec3( 0, 0, -1 ) };
	for( int a=0; a<6; a++ )
	{
		Dirs[a] = Axes[a];
	}
	for( int i=0; i<NumDirs - 6; i++ )
	{
		const NxReal Z = 1.0f - ( 2.0f * i + 1.0f ) / ( NumDirs - 6 ), R = NxMath::sqrt( 1.0f - Z * Z ), Phi = 2.39996323f * i;
		Dirs[6 + i].set( R * SetupCos( Phi ), R * SetupSin( Phi ), Z );
	}
	unsigned Flags, NumPoints;
	float Skin;
	NxVec3* Points = NULL;
	for( int h=0; fscanf( File, "%u %f %u", &Flags, &Skin, &NumPoints ) == 3; h++ )
	{
		Points = (NxVec3*)realloc( Points, ( NumPoints + 1 ) * sizeof(NxVec3) );
		for( unsigned i=0; i<NumPoints; i++ )
		{
			if( fscanf( File, "%f %f %f", &Points[i].x, &Points[i].y, &Points[i].z ) != 3 )
			{
				NumPoints = 0;
			}
		}
		NxCookingParams Params = COOKING(NxGetCookingParams)();
		Params.skinWidth = Skin;
		COOKING(NxSetCookingParams)( Params );
		NxConvexMeshDesc Desc;
		Desc.numVertices = NumPoints;
		Desc.pointStrideBytes = sizeof(NxVec3);
		Desc.points = Points;
		Desc.flags = Flags;
		FMemoryStream Data;
		NxConvexMesh* Mesh = ( NumPoints && COOKING(NxCookConvexMesh)( Desc, Data ) ) ? GSdk->createConvexMesh( Data ) : NULL;
		if( !Mesh )
		{
			printf( "hulls.%d 0 -1 -1\n", h );
			continue;
		}
		const NxU32 NumVerts = Mesh->getCount( 0, NX_ARRAY_VERTICES ), NumTris = Mesh->getCount( 0, NX_ARRAY_TRIANGLES );
		const NxU8* Verts = (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES );
		const NxU32 Stride = Mesh->getStride( 0, NX_ARRAY_VERTICES );
		printf( "hulls.%d 0 %u %u\n", h, (unsigned)NumVerts, (unsigned)NumTris );
		printf( "hulls.%d.reach 0", h );
		for( int d=0; d<NumDirs; d++ )
		{
			NxReal Reach = -NX_MAX_REAL;
			for( NxU32 v=0; v<NumVerts; v++ )
			{
				Reach = NxMath::max( Reach, Dirs[d].dot( *(const NxVec3*)( Verts + v * Stride ) ) );
			}
			printf( " %.4f", Reach );
		}
		printf( "\n" );
		for( NxU32 v=0; getenv( "PHYSCALL_VERTS" ) && v<NumVerts; v++ )
		{
			const NxVec3& P = *(const NxVec3*)( Verts + v * Stride );
			printf( "hulls.%d.v%u 0 %.4f %.4f %.4f\n", h, (unsigned)v, P.x, P.y, P.z );
		}
		printf( "hulls.%d.box 0 %d\n", h, HullIsBox( Mesh ) ? 1 : 0 );
		GSdk->releaseConvexMesh( *Mesh );
	}
	free( Points );
	fclose( File );
}

/*-----------------------------------------------------------------------------
	A hull grown by the skin at a sharp edge: upright wedges ten long, two high, whose edge is ever sharper (its
	angle in tenths of a degree in the name), cooked as the engine cooks every hull. Printed: how many vertices the
	grown hull has, and how far it reaches past the edge along the wedge.
-----------------------------------------------------------------------------*/

static void CaseBevel()
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxCookingParams Params = COOKING(NxGetCookingParams)();
	Params.skinWidth = 0.025f;
	COOKING(NxSetCookingParams)( Params );
	const NxReal Angles[] = { 0.5f, 1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 10.0f, 15.0f, 20.0f, 25.0f, 30.0f, 35.0f, 40.0f, 45.0f, 50.0f, 55.0f, 60.0f, 70.0f, 80.0f, 90.0f, 120.0f };
	for( size_t a=0; a<sizeof(Angles)/sizeof(Angles[0]); a++ )
	{
		const NxReal L = 10.0f, W = L * SetupTan( Angles[a] * 0.5f * NxPi / 180.0f );
		const NxVec3 Points[6] = { NxVec3( L, 0.0f, -1.0f ), NxVec3( L, 0.0f, 1.0f ), NxVec3( 0.0f, W, -1.0f ), NxVec3( 0.0f, W, 1.0f ),
			NxVec3( 0.0f, -W, -1.0f ), NxVec3( 0.0f, -W, 1.0f ) };
		NxConvexMeshDesc Desc;
		Desc.numVertices = 6;
		Desc.pointStrideBytes = sizeof(NxVec3);
		Desc.points = Points;
		Desc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
		FMemoryStream Data;
		NxConvexMesh* Mesh = COOKING(NxCookConvexMesh)( Desc, Data ) ? GSdk->createConvexMesh( Data ) : NULL;
		const NxU32 NumVerts = Mesh ? Mesh->getCount( 0, NX_ARRAY_VERTICES ) : 0;
		NxReal Reach = -1.0f;
		for( NxU32 v=0; v<NumVerts; v++ )
		{
			Reach = NxMath::max( Reach, ( (const NxVec3*)( (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES ) + v * Mesh->getStride( 0, NX_ARRAY_VERTICES ) ) )->x - L );
		}
		printf( "bevel.a%d 0 %u %.4f\n", (int)( Angles[a] * 10.0f + 0.5f ), (unsigned)NumVerts, Reach );
		if( Mesh )
		{
			GSdk->releaseConvexMesh( *Mesh );
		}
	}
	// (square pyramids ten long pointing along x, their sides at so many tenths of a degree from it: a point whose
	// edges are blunt, reaching past the box the grower starts from unless a side of that box is moved out)
	const NxReal Sides[] = { 1.0f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 15.0f, 20.0f };
	for( size_t a=0; a<sizeof(Sides)/sizeof(Sides[0]); a++ )
	{
		const NxReal L = 10.0f, W = L * SetupTan( Sides[a] * NxPi / 180.0f );
		const NxVec3 Points[5] = { NxVec3( L, 0.0f, 0.0f ), NxVec3( 0.0f, W, W ), NxVec3( 0.0f, -W, W ), NxVec3( 0.0f, W, -W ), NxVec3( 0.0f, -W, -W ) };
		NxConvexMeshDesc Desc;
		Desc.numVertices = 5;
		Desc.pointStrideBytes = sizeof(NxVec3);
		Desc.points = Points;
		Desc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
		FMemoryStream Data;
		NxConvexMesh* Mesh = COOKING(NxCookConvexMesh)( Desc, Data ) ? GSdk->createConvexMesh( Data ) : NULL;
		const NxU32 NumVerts = Mesh ? Mesh->getCount( 0, NX_ARRAY_VERTICES ) : 0;
		NxReal Reach = -1.0f;
		for( NxU32 v=0; v<NumVerts; v++ )
		{
			Reach = NxMath::max( Reach, ( (const NxVec3*)( (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES ) + v * Mesh->getStride( 0, NX_ARRAY_VERTICES ) ) )->x - L );
		}
		printf( "bevel.p%d 0 %u %.4f\n", (int)( Sides[a] * 10.0f + 0.5f ), (unsigned)NumVerts, Reach );
		if( Mesh )
		{
			GSdk->releaseConvexMesh( *Mesh );
		}
	}
	// (wedges of other sizes and edges, and a wedge of 30 degrees turned about its edge by so many degrees: where the
	// bevel of an edge is made and used, and how near an axis it moves that side of the box out)
	struct FWedge { const char* Kind; NxReal Angle, Length, Turn; };
	const FWedge Wedges[] =
	{
		{ "s", 30, 0.2f, 0 }, { "s", 45, 0.2f, 0 }, { "s", 60, 0.2f, 0 }, { "s", 75, 0.2f, 0 }, { "s", 90, 0.2f, 0 }, { "s", 105, 0.2f, 0 },
		{ "s", 120, 0.2f, 0 }, { "s", 135, 0.2f, 0 }, { "s", 150, 0.2f, 0 },
		{ "e", 59.9f, 0.2f, 0 }, { "e", 59.99f, 0.2f, 0 }, { "e", 60.01f, 0.2f, 0 }, { "e", 60.1f, 0.2f, 0 }, { "e", 60.5f, 0.2f, 0 }, { "e", 61.0f, 0.2f, 0 },
		{ "m", 21, 10, 0 }, { "m", 22, 10, 0 }, { "m", 23, 10, 0 }, { "m", 24, 10, 0 }, { "m", 30, 5, 0 }, { "m", 35, 5, 0 }, { "m", 40, 5, 0 },
		{ "m", 30, 2, 0 }, { "m", 45, 2, 0 }, { "m", 60, 2, 0 },
		{ "r", 30, 10, 2 }, { "r", 30, 10, 4 }, { "r", 30, 10, 6 }, { "r", 30, 10, 8 }, { "r", 30, 10, 10 }, { "r", 30, 10, 12 },
		{ "r", 30, 10, 15 }, { "r", 30, 10, 20 }, { "r", 30, 10, 25 }, { "r", 30, 10, 30 }, { "r", 30, 10, 40 },
	};
	for( size_t w=0; w<sizeof(Wedges)/sizeof(Wedges[0]); w++ )
	{
		const FWedge& E = Wedges[w];
		const NxReal L = E.Length, W = L * SetupTan( E.Angle * 0.5f * NxPi / 180.0f ), H = 0.1f * L, C = SetupCos( E.Turn * NxPi / 180.0f ), S = SetupSin( E.Turn * NxPi / 180.0f );
		const NxVec3 Flat[3] = { NxVec3( L, 0.0f, 0.0f ), NxVec3( 0.0f, W, 0.0f ), NxVec3( 0.0f, -W, 0.0f ) };
		NxVec3 Points[6];
		for( int p=0; p<6; p++ )
		{
			const NxVec3& F = Flat[p % 3];
			Points[p].set( C * F.x - S * F.y, S * F.x + C * F.y, p < 3 ? -H : H );
		}
		NxConvexMeshDesc Desc;
		Desc.numVertices = 6;
		Desc.pointStrideBytes = sizeof(NxVec3);
		Desc.points = Points;
		Desc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
		FMemoryStream Data;
		NxConvexMesh* Mesh = COOKING(NxCookConvexMesh)( Desc, Data ) ? GSdk->createConvexMesh( Data ) : NULL;
		const NxU32 NumVerts = Mesh ? Mesh->getCount( 0, NX_ARRAY_VERTICES ) : 0;
		NxReal Reach = -1.0f;
		for( NxU32 v=0; v<NumVerts; v++ )
		{
			Reach = NxMath::max( Reach, ( (const NxVec3*)( (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES ) + v * Mesh->getStride( 0, NX_ARRAY_VERTICES ) ) )->x - C * L );
		}
		printf( "bevel.%s%d.%d.%d 0 %u %.4f\n", E.Kind, (int)( E.Kind[0] == 'e' ? E.Angle * 100.0f + 0.5f : E.Angle ), (int)( E.Length * 10.0f + 0.5f ), (int)E.Turn, (unsigned)NumVerts, Reach );
		if( Mesh )
		{
			GSdk->releaseConvexMesh( *Mesh );
		}
	}
	// (balls of ever more points, five across: how many vertices the grown hull keeps, and how far it reaches past the
	// ball along a diagonal, where the box the grower starts from is left if it stops cutting early)
	const int Counts[] = { 12, 16, 20, 24, 28, 32, 36, 40, 48, 64, 96, 128 };
	for( size_t c=0; c<sizeof(Counts)/sizeof(Counts[0]); c++ )
	{
		const int N = Counts[c];
		NxVec3 Points[128];
		for( int i=0; i<N; i++ )
		{
			const NxReal Z = 1.0f - ( 2.0f * i + 1.0f ) / N, R = NxMath::sqrt( 1.0f - Z * Z ), Phi = 2.39996323f * i;
			Points[i].set( 2.5f * R * SetupCos( Phi ), 2.5f * R * SetupSin( Phi ), 2.5f * Z );
		}
		NxConvexMeshDesc Desc;
		Desc.numVertices = N;
		Desc.pointStrideBytes = sizeof(NxVec3);
		Desc.points = Points;
		Desc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS | NX_CF_INFLATE_CONVEX;
		FMemoryStream Data;
		NxConvexMesh* Mesh = COOKING(NxCookConvexMesh)( Desc, Data ) ? GSdk->createConvexMesh( Data ) : NULL;
		const NxU32 NumVerts = Mesh ? Mesh->getCount( 0, NX_ARRAY_VERTICES ) : 0;
		NxReal Reach = -1.0f;
		for( NxU32 v=0; v<NumVerts; v++ )
		{
			const NxVec3& P = *(const NxVec3*)( (const NxU8*)Mesh->getBase( 0, NX_ARRAY_VERTICES ) + v * Mesh->getStride( 0, NX_ARRAY_VERTICES ) );
			Reach = NxMath::max( Reach, P.magnitude() - 2.5f );
		}
		printf( "bevel.ball%d 0 %u %.4f\n", N, (unsigned)NumVerts, Reach );
		if( Mesh )
		{
			GSdk->releaseConvexMesh( *Mesh );
		}
	}
}

struct FCase
{
	const char* Name;
	void (*Run)();
};
/*-----------------------------------------------------------------------------
	Aniso: a box whose material is anisotropic sliding on a plane or on a height field turned as UT3's terrain
	(probes/aniso-slide): its rows across and along the direction each held on its own; a field with a hole sample
	met as an ordinary shape, an anisotropic point on it with the field shape's own material.
-----------------------------------------------------------------------------*/

static void RunAniso( const char* Name, bool bAniso, bool bField, bool bHoles, NxReal FrictionV, const NxVec3& Dir, NxReal Angle, NxReal Yaw )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, -9.81f ) );
	NxMaterialDesc MA, MG, MZ;
	MA.staticFriction = MA.dynamicFriction = 0.7f;
	MG.staticFriction = MG.dynamicFriction = 0.7f;
	MZ.staticFriction = MZ.dynamicFriction = 0.0f;
	MA.frictionCombineMode = MG.frictionCombineMode = MZ.frictionCombineMode = NX_CM_MULTIPLY;
	MA.restitutionCombineMode = MG.restitutionCombineMode = MZ.restitutionCombineMode = NX_CM_MAX;
	if( bAniso )
	{
		MA.flags |= NX_MF_ANISOTROPIC;
		MA.staticFrictionV = MA.dynamicFrictionV = FrictionV;
		MA.dirOfAnisotropy = Dir;
	}
	NxMaterial* BoxMat = Scene->createMaterial( MA );
	NxMaterial* GroundMat = Scene->createMaterial( MG );
	NxMaterial* ShapeMat = Scene->createMaterial( MZ );
	NxActorDesc GD;
	NxPlaneShapeDesc Plane;
	Plane.normal.set( 0.0f, 0.0f, 1.0f );
	Plane.materialIndex = GroundMat->getMaterialIndex();
	static NxHeightFieldSample Samples[33 * 33];
	NxHeightFieldShapeDesc Field;
	if( bField )
	{
		memset( Samples, 0, sizeof(Samples) );
		for( int i=0; i<33*33; i++ )
		{
			Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
			// (the first row's samples holes when asked; the box rests far from them)
			Samples[i].materialIndex0 = Samples[i].materialIndex1 = ( bHoles && i < 33 ) ? 100 : GroundMat->getMaterialIndex();
		}
		NxHeightFieldDesc HDesc;
		HDesc.nbColumns = 33; HDesc.nbRows = 33; HDesc.samples = Samples; HDesc.sampleStride = sizeof(NxU32);
		HDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
		Field.heightField = GSdk->createHeightField( HDesc );
		Field.heightScale = 0.01f; Field.rowScale = 1.0f; Field.columnScale = -1.0f; Field.holeMaterial = 100;
		Field.materialIndex = ShapeMat->getMaterialIndex();
		GD.shapes.pushBack( &Field );
		NxMat33 Up;
		Up.setColumn( 0, NxVec3( 1.0f, 0.0f, 0.0f ) ); Up.setColumn( 1, NxVec3( 0.0f, 0.0f, 1.0f ) ); Up.setColumn( 2, NxVec3( 0.0f, -1.0f, 0.0f ) );
		GD.globalPose = NxMat34( Up, NxVec3( -16.0f, -16.0f, 0.0f ) );
	}
	else
	{
		GD.shapes.pushBack( &Plane );
	}
	Scene->createActor( GD );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.5f, 0.25f );
	Box.materialIndex = BoxMat->getMaterialIndex();
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	NxBodyDesc Body;
	Body.mass = 10.0f; Body.massSpaceInertia.set( 1.0f, 3.5f, 4.0f ); Body.angularDamping = 0.0f; Body.linearDamping = 0.0f;
	Desc.body = &Body; Desc.density = 0.0f;
	NxMat33 R;
	R.rotZ( Yaw * 3.14159265f / 180.0f );
	Desc.globalPose = NxMat34( R, NxVec3( 0.0f, 0.0f, 0.25f ) );
	NxActor* A = Scene->createActor( Desc );
	for( int s=1; s<=30; s++ )
	{
		Step( Scene );
	}
	const NxReal Rad = Angle * 3.14159265f / 180.0f;
	A->setLinearVelocity( NxVec3( 2.0f * SetupCos( Rad ), 2.0f * SetupSin( Rad ), 0.0f ) );
	A->setAngularVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
	for( int s=1; s<=12; s++ )
	{
		Step( Scene );
		printf( "aniso.%s %d", Name, s );
		PrintVec( A->getGlobalPosition() );
		PrintVec( A->getLinearVelocity() );
		PrintVec( A->getAngularVelocity() );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static void CaseAniso()
{
	const NxVec3 X( 1.0f, 0.0f, 0.0f ), Turned( 0.6f, 0.8f, 0.0f ), Up( 0.0f, 0.0f, 1.0f );
	RunAniso( "plane.0", true, false, false, 0.0f, X, 0.0f, 0.0f );
	RunAniso( "plane.45", true, false, false, 0.3f, Turned, 45.0f, 0.0f );
	RunAniso( "plane.turned", true, false, false, 0.3f, Turned, 45.0f, 30.0f );
	RunAniso( "field.45", true, true, false, 0.3f, Turned, 45.0f, 0.0f );
	RunAniso( "field.turned", true, true, false, 0.3f, Turned, 45.0f, 30.0f );
	RunAniso( "field.normal", true, true, false, 0.3f, Up, 45.0f, 0.0f );
	RunAniso( "field.iso", false, true, false, 0.0f, X, 45.0f, 0.0f );
	RunAniso( "hole.iso", false, true, true, 0.0f, X, 90.0f, 0.0f );
	RunAniso( "hole.aniso", true, true, true, 0.3f, X, 90.0f, 0.0f );
}

static const FCase GCases[] =
{
	{ "damping",	CaseDamping },
	{ "force",		CaseForce },
	{ "timing",		CaseTiming },
	{ "drive",		CaseDrive },
	{ "limit",		CaseLimit },
	{ "upright",	CaseUpright },
	{ "dominance",	CaseDominance },
	{ "wheel",		CaseWheel },
	{ "tire",		CaseTire },
	{ "contact",	CaseContact },
	{ "rub",		CaseRub },
	{ "report",		CaseReport },
	{ "masswheels",	CaseMassWheels },
	{ "sleepdamp",	CaseSleepDamp },
	{ "wake",	CaseWake },
	{ "keep",	CaseKeep },
	{ "sleepcount",	CaseSleepCount },
	{ "sleepground",	CaseSleepGround },
	{ "depen",	CaseDepen },
	{ "contacts",	CaseContacts },
	{ "cloth",	CaseCloth },
	{ "strike",		CaseStrike },
	{ "kick",		CaseKick },
	{ "hullbox",	CaseHullBox },
	{ "mass",		CaseMass },
	{ "sliver",		CaseSliver },
	{ "needle",		CaseNeedle },
	{ "bump",		CaseBump },
	{ "ride",		CaseRide },
	{ "tow",		CaseTow },
	{ "linlimit",	CaseLinLimit },
	{ "ragdoll",	CaseRagdoll },
	{ "lock",		CaseLock },
	{ "jointrow",	CaseJointRow },
	{ "driverow",	CaseDriveRow },
	{ "jointorder",	CaseJointOrder },
	{ "pair",		CasePair },
	{ "wheelon",	CaseWheelOn },
	{ "wheelrow",	CaseWheelRow },
	{ "flat",		CaseFlat },
	{ "inside",		CaseInside },
	{ "surface",	CaseSurface },
	{ "sleep",		CaseSleep },
	{ "heavy",		CaseHeavy },
	{ "ledge",		CaseLedge },
	{ "perch",		CasePerch },
	{ "near",		CaseNear },
	{ "stand",		CaseStand },
	{ "stack",		CaseStack },
	{ "skid",		CaseSkid },
	{ "steep",		CaseSteep },
	{ "rock",		CaseRock },
	{ "reach",		CaseReach },
	{ "release",	CaseRelease },
	{ "overlap",	CaseOverlap },
	{ "sunk",		CaseSunk },
	{ "hover",		CaseHover },
	{ "hulls",		CaseHulls },
	{ "bevel",		CaseBevel },
	{ "aniso",		CaseAniso },
};

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	if( !GSdk )
	{
		fprintf( stderr, "no PhysX SDK\n" );
		return 2;
	}
	// As the engine has it (UnPhysLevel.cpp). With the library's default a body that touches several static
	// actors takes only that share of gravity and of the forces given to it: a body on wheels that stand on the
	// ground and on a ledge rests higher and reports half the load.
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( unsigned c=0; c<sizeof(GCases)/sizeof(GCases[0]); c++ )
	{
		bool bRun = argc < 2;
		for( int a=1; a<argc; a++ )
		{
			bRun = bRun || strncmp( GCases[c].Name, argv[a], strlen(argv[a]) ) == 0;
		}
		if( bRun )
		{
			GCases[c].Run();
			fflush( stdout );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
