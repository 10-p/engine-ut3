// Joint limits of a D6 joint, second part: from which distance a limit acts, and the swing limits: one alone, and
// both together (a cone), with a body tilted about one of the two swing axes or about a line between them.
#include <cstdio>
#include <cmath>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static const float Deg = 3.14159265f / 180.0f;
static const float Dt = 1/60.f;

// kind 0: twist limited; 1: swing1 limited, swing2 locked; 2: both swings limited, twist free
static void Run( const char* Name, int Kind, float Limit1Deg, float Limit2Deg, float Spring, float Damping, NxVec3 TiltAxis, float StartDeg, NxVec3 W0, int Steps )
{
	NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set(0.1f,0.1f,0.1f);
	NxBodyDesc B; B.mass = 10; B.massSpaceInertia.set(1,1,1); B.angularDamping = 0; B.maxAngularVelocity = 1000; B.solverIterationCount = 8;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0;
	NxActor* A = S->createActor(AD);
	NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A; D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
	if( Kind == 0 )
	{
		D.twistMotion = NX_D6JOINT_MOTION_LIMITED; D.twistLimit.low.value = -Limit1Deg * Deg; D.twistLimit.high.value = Limit1Deg * Deg;
		D.twistLimit.low.spring = D.twistLimit.high.spring = Spring; D.twistLimit.low.damping = D.twistLimit.high.damping = Damping;
	}
	else
	{
		D.swing1Motion = NX_D6JOINT_MOTION_LIMITED; D.swing1Limit.value = Limit1Deg * Deg; D.swing1Limit.spring = Spring; D.swing1Limit.damping = Damping;
		if( Kind == 2 )
		{
			D.swing2Motion = NX_D6JOINT_MOTION_LIMITED; D.swing2Limit.value = Limit2Deg * Deg; D.swing2Limit.spring = Spring; D.swing2Limit.damping = Damping;
			D.twistMotion = NX_D6JOINT_MOTION_FREE;
		}
	}
	S->createJoint(D);
	TiltAxis.normalize();
	if( StartDeg != 0 ) { NxQuat Q; Q.fromAngleAxis( StartDeg, TiltAxis ); A->setGlobalOrientationQuat(Q); }
	A->setAngularVelocity( W0 );
	printf( "%s: kind=%d limits=%g,%g k=%g c=%g axis=%.3f,%.3f,%.3f start=%g w0=%.3f,%.3f,%.3f\n", Name, Kind, Limit1Deg, Limit2Deg, Spring, Damping, TiltAxis.x, TiltAxis.y, TiltAxis.z, StartDeg, W0.x, W0.y, W0.z );
	for( int s=1; s<=Steps; s++ )
	{
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxQuat Q = A->getGlobalOrientationQuat(); if( Q.w < 0 ) { Q.x = -Q.x; Q.y = -Q.y; Q.z = -Q.z; Q.w = -Q.w; }
		const float Angle = 2 * acosf( Q.w > 1 ? 1 : Q.w ) / Deg; const float SinHalf = sqrtf( 1 - Q.w * Q.w );
		NxVec3 W = A->getAngularVelocity();
		printf( "  %2d angle=%10.6f axis=%8.5f %8.5f %8.5f  w=%10.6f %10.6f %10.6f\n", s, Angle, SinHalf > 1e-6f ? Q.x / SinHalf : 0, SinHalf > 1e-6f ? Q.y / SinHalf : 0, SinHalf > 1e-6f ? Q.z / SinHalf : 0, W.x, W.y, W.z );
	}
	GSdk->releaseScene(*S);
}

int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	char Name[64];
	// from which gap the twist limit of 20 degrees acts on a body turning at 3 towards it (one step each)
	static const float Gaps[] = { 5.6f, 5.7f, 5.72f, 5.74f, 5.8f, 6.0f, 6.5f, 7.0f, 8.0f };
	for( unsigned i=0; i<sizeof(Gaps)/sizeof(Gaps[0]); i++ ) { sprintf( Name, "twist-gap-%.2f", Gaps[i] ); Run( Name, 0, 20, 0, 0, 0, NxVec3(0,0,1), 20 - Gaps[i], NxVec3(0,0,3), 1 ); }
	// the same with a limit of 60 degrees and of 5 (is the distance a part of the limit?)
	static const float Gaps60[] = { 5.6f, 5.8f, 7.0f, 10.0f, 15.0f, 20.0f };
	for( unsigned i=0; i<sizeof(Gaps60)/sizeof(Gaps60[0]); i++ ) { sprintf( Name, "twist60-gap-%.2f", Gaps60[i] ); Run( Name, 0, 60, 0, 0, 0, NxVec3(0,0,1), 60 - Gaps60[i], NxVec3(0,0,6), 1 ); }
	// a soft limit: the same distance?
	for( unsigned i=0; i<sizeof(Gaps)/sizeof(Gaps[0]); i++ ) { sprintf( Name, "twist-soft-gap-%.2f", Gaps[i] ); Run( Name, 0, 20, 0, 450, 20, NxVec3(0,0,1), 20 - Gaps[i], NxVec3(0,0,3), 1 ); }
	// swing1 alone (swing2 locked): about the joint's normal, the world's x
	Run( "swing1-hard-20", 1, 20, 0, 0, 0, NxVec3(1,0,0), 0, NxVec3(3,0,0), 12 );
	Run( "swing1-hard-5", 1, 5, 0, 0, 0, NxVec3(1,0,0), 0, NxVec3(3,0,0), 6 );
	Run( "swing1-hard-60", 1, 60, 0, 0, 0, NxVec3(1,0,0), 40, NxVec3(6,0,0), 10 );
	Run( "swing1-hard-beyond", 1, 20, 0, 0, 0, NxVec3(1,0,0), 25, NxVec3(0,0,0), 5 );
	Run( "swing1-soft", 1, 20, 0, 450, 20, NxVec3(1,0,0), 0, NxVec3(3,0,0), 12 );
	Run( "swing1-soft-beyond", 1, 20, 0, 450, 20, NxVec3(1,0,0), 25, NxVec3(0,0,0), 5 );
	// both swings, the stay-upright joint's limits: 5 and 5, soft; tilting about x, about y, about the line between
	Run( "cone5-soft-x", 2, 5, 5, 450, 20, NxVec3(1,0,0), 0, NxVec3(3,0,0), 10 );
	Run( "cone5-soft-y", 2, 5, 5, 450, 20, NxVec3(0,1,0), 0, NxVec3(0,3,0), 10 );
	Run( "cone5-soft-xy", 2, 5, 5, 450, 20, NxVec3(1,1,0), 0, NxVec3(2.1213f,2.1213f,0), 10 );
	Run( "cone5-soft-beyond-x", 2, 5, 5, 450, 20, NxVec3(1,0,0), 15, NxVec3(0,0,0), 6 );
	Run( "cone5-soft-beyond-xy", 2, 5, 5, 450, 20, NxVec3(1,1,0), 15, NxVec3(0,0,0), 6 );
	Run( "cone5-soft-spin", 2, 5, 5, 450, 20, NxVec3(1,0,0), 15, NxVec3(0,0,2), 6 );
	// a cone that is not round: 10 and 30, hard
	Run( "cone10-30-hard-x", 2, 10, 30, 0, 0, NxVec3(1,0,0), 0, NxVec3(3,0,0), 12 );
	Run( "cone10-30-hard-y", 2, 10, 30, 0, 0, NxVec3(0,1,0), 0, NxVec3(0,3,0), 14 );
	Run( "cone10-30-hard-xy", 2, 10, 30, 0, 0, NxVec3(1,1,0), 0, NxVec3(2.1213f,2.1213f,0), 12 );
	return 0;
}
