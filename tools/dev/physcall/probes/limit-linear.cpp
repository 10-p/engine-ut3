// The linear limit of a D6 joint: how the library holds a body on a limit of a distance, hard and soft, from inside
// it and from beyond it, a limit of no size, a body on one or two limited axes; each step's distance, speed along x
// and speed across.
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;

struct FCase { const char* Name; float Dt; int Iter; float Mass, Spring, Damping, Restitution, Limit, Start, V0, Force; int Axes; int Steps; float Side; };

static void Run( const FCase& C )
{
	NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = C.Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( C.Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set(0.1f,0.1f,0.1f);
	NxBodyDesc B; B.mass = C.Mass; B.massSpaceInertia.set(1,1,1); B.angularDamping = 0; B.linearDamping = 0; B.solverIterationCount = C.Iter;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0; AD.globalPose.t.set( -C.Start, C.Side, 0 );
	NxActor* A = S->createActor(AD);
	NxD6JointDesc D; D.actor[0] = A; D.actor[1] = NULL;
	D.localAnchor[0].set( 0, 0, 0 ); D.localAnchor[1].set( 0, 0, 0 );
	D.localAxis[0].set(1,0,0); D.localNormal[0].set(0,1,0); D.localAxis[1].set(1,0,0); D.localNormal[1].set(0,1,0);
	// Axes: 3 all limited (a sphere), 1 x alone (the others free), 2 x and y (z free), 4 x limited and the others locked
	D.xMotion = NX_D6JOINT_MOTION_LIMITED;
	D.yMotion = C.Axes == 1 ? NX_D6JOINT_MOTION_FREE : C.Axes == 4 ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_LIMITED;
	D.zMotion = ( C.Axes == 1 || C.Axes == 2 ) ? NX_D6JOINT_MOTION_FREE : C.Axes == 4 ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_LIMITED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
	D.linearLimit.value = C.Limit; D.linearLimit.spring = C.Spring; D.linearLimit.damping = C.Damping; D.linearLimit.restitution = C.Restitution;
	if( !S->createJoint(D) ) { printf( "%s: no joint\n", C.Name ); GSdk->releaseScene(*S); return; }
	A->setLinearVelocity( NxVec3( -C.V0, 0, 0 ) );
	printf( "%s: dt=1/%g iter=%d m=%g k=%g c=%g e=%g limit=%g start=%g v0=%g force=%g axes=%d side=%g\n", C.Name, 1/C.Dt, C.Iter, C.Mass, C.Spring, C.Damping, C.Restitution, C.Limit, C.Start, C.V0, C.Force, C.Axes, C.Side );
	for( int s=1; s<=C.Steps; s++ )
	{
		if( C.Force != 0 ) A->addForce( NxVec3( -C.Force, 0, 0 ) );
		S->simulate(C.Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		const NxVec3 P = A->getGlobalPosition(), V = A->getLinearVelocity();
		printf( "  %2d dist=%10.6f x=%10.6f y=%10.6f vx=%10.6f vy=%10.6f\n", s, P.magnitude(), P.x, P.y, V.x, V.y );
	}
	GSdk->releaseScene(*S);
}

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float H = 0.018333f;
	static const FCase Cases[] =
	{
		//  name				dt		iter	m		k		c		e		limit	start	v0		force	axes	steps	side
		{ "soft.beyond",		H,		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.k0c6",	H,		8,		12.8f,	0.001f,	6,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.k30c0",	H,		8,		12.8f,	30,		0,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.it1",	H,		1,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.it4",	H,		4,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.m1",		H,		8,		1,		30,		6,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.60",		1/60.f,	8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.beyond.k300",	H,		8,		12.8f,	300,	60,		0,		6,		8,		0,		0,		3,		12,		0 },
		{ "soft.inside.fast",	H,		8,		12.8f,	30,		6,		0,		6,		5,		5,		0,		3,		16,		0 },
		{ "soft.inside.slow",	H,		8,		12.8f,	30,		6,		0,		6,		5.9f,	0.5f,	0,		3,		16,		0 },
		{ "soft.zero",			H,		8,		12.8f,	30,		6,		0,		0,		2,		0,		0,		3,		12,		0 },
		{ "soft.zero.at",		H,		8,		12.8f,	30,		6,		0,		0,		0.0001f, 3,		0,		3,		12,		0 },
		{ "soft.force",			H,		8,		12.8f,	30,		6,		0,		6,		6,		0,		100,	3,		40,		0 },
		{ "hard.beyond",		H,		8,		12.8f,	0,		0,		0,		6,		7,		0,		0,		3,		12,		0 },
		{ "hard.inside.fast",	H,		8,		12.8f,	0,		0,		0,		6,		5,		5,		0,		3,		16,		0 },
		{ "hard.inside.fast.e",	H,		8,		12.8f,	0,		0,		0.5f,	6,		5,		5,		0,		3,		16,		0 },
		{ "hard.zero",			H,		8,		12.8f,	0,		0,		0,		0,		2,		0,		0,		3,		12,		0 },
		{ "hard.force",			H,		8,		12.8f,	0,		0,		0,		6,		6,		0,		100,	3,		12,		0 },
		{ "soft.x.beyond",		H,		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		1,		12,		1 },
		{ "hard.x.beyond",		H,		8,		12.8f,	0,		0,		0,		6,		7,		0,		0,		1,		12,		1 },
		{ "soft.xy.beyond",		H,		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		2,		12,		1 },
		{ "soft.xlock.beyond",	H,		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		4,		12,		0 },
		{ "soft.beyond.side",	H,		8,		12.8f,	30,		6,		0,		6,		8,		0,		0,		3,		12,		3 },
	};
	if( argc >= 2 && !strcmp( argv[1], "gap" ) )
	{
		// from how far short of the limit the row acts: a body moving out at 0.3 a second from gaps around 0.01,
		// soft and hard, with limits of 6 and 1 (the speed: the second argument)
		static const float Gaps[] = { 0.002f, 0.005f, 0.006f, 0.007f, 0.008f, 0.0095f, 0.0105f, 0.012f, 0.015f, 0.02f, 0.03f };
		const float Speed = argc >= 3 ? (float)atof( argv[2] ) : 0.3f;
		for( int Hard=0; Hard<2; Hard++ )
		{
			for( int l=0; l<1; l++ )
			{
				for( unsigned g=0; g<sizeof(Gaps)/sizeof(Gaps[0]); g++ )
				{
					const float Limit = l ? 1.0f : 6.0f;
					FCase C = { Hard ? "gap.hard" : "gap.soft", H, 8, 12.8f, Hard ? 0.0f : 30.0f, Hard ? 0.0f : 6.0f, 0, Limit, Limit - Gaps[g], Speed, 0, 3, 2, 0 };
					Run( C );
				}
			}
		}
	}
	for( unsigned i=0; i<sizeof(Cases)/sizeof(Cases[0]); i++ )
	{
		if( argc < 2 || strncmp( Cases[i].Name, argv[1], strlen(argv[1]) ) == 0 ) Run( Cases[i] );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
