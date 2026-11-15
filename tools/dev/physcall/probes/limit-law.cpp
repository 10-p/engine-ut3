// Joint limits of a D6 joint: how the library slows a body that turns towards a twist limit, hard and soft, what it
// does with one that starts beyond the limit, and where a constant torque holds it.
#include <cstdio>
#include <cmath>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static const float Deg = 3.14159265f / 180.0f;

struct FCase { const char* Name; float Dt; int Iter; float Inertia, Spring, Damping, Restitution, LimitDeg, StartDeg, W0, Torque; int Steps; };

static void Run( const FCase& C )
{
	NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = C.Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( C.Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set(0.1f,0.1f,0.1f);
	NxBodyDesc B; B.mass = 10; B.massSpaceInertia.set(C.Inertia,C.Inertia,C.Inertia); B.angularDamping = 0; B.maxAngularVelocity = 1000; B.solverIterationCount = C.Iter;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0;
	NxActor* A = S->createActor(AD);
	NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A; D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	D.swing1Motion = D.swing2Motion = NX_D6JOINT_MOTION_LOCKED; D.twistMotion = NX_D6JOINT_MOTION_LIMITED;
	D.twistLimit.low.value = -C.LimitDeg * Deg; D.twistLimit.high.value = C.LimitDeg * Deg;
	D.twistLimit.low.spring = D.twistLimit.high.spring = C.Spring; D.twistLimit.low.damping = D.twistLimit.high.damping = C.Damping;
	D.twistLimit.low.restitution = D.twistLimit.high.restitution = C.Restitution;
	S->createJoint(D);
	if( C.StartDeg != 0 ) { NxQuat Q; Q.fromAngleAxis( C.StartDeg, NxVec3(0,0,1) ); A->setGlobalOrientationQuat(Q); }
	A->setAngularVelocity( NxVec3(0,0,C.W0) );
	printf( "%s: dt=1/%g iter=%d I=%g k=%g c=%g e=%g limit=%g start=%g w0=%g torque=%g\n", C.Name, 1/C.Dt, C.Iter, C.Inertia, C.Spring, C.Damping, C.Restitution, C.LimitDeg, C.StartDeg, C.W0, C.Torque );
	for( int s=1; s<=C.Steps; s++ )
	{
		if( C.Torque != 0 ) A->addTorque( NxVec3(0,0,C.Torque) );
		S->simulate(C.Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxQuat Q = A->getGlobalOrientationQuat(); const float Angle = 2 * atan2f( Q.z, Q.w ) / Deg;
		printf( "  %2d angle=%10.6f to-limit=%10.6f w=%10.6f\n", s, Angle, C.LimitDeg - Angle, A->getAngularVelocity().z );
	}
	GSdk->releaseScene(*S);
}

int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	static const FCase Cases[] =
	{
		//  name                 dt      it  I    k     c    e   lim start w0  torque steps
		{ "hard",              1/60.f,  8,  1,   0,    0,   0,  20,  0,   3,  0,  16 },
		{ "hard-slow",         1/60.f,  8,  1,   0,    0,   0,  20,  0,   1,  0,  30 },
		{ "hard-iter4",        1/60.f,  4,  1,   0,    0,   0,  20,  0,   3,  0,  12 },
		{ "hard-iter16",       1/60.f, 16,  1,   0,    0,   0,  20,  0,   3,  0,  12 },
		{ "hard-dt120",        1/120.f, 8,  1,   0,    0,   0,  20,  0,   3,  0,  24 },
		{ "hard-inertia10",    1/60.f,  8, 10,   0,    0,   0,  20,  0,   3,  0,  12 },
		{ "hard-limit5",       1/60.f,  8,  1,   0,    0,   0,   5,  0,   3,  0,  10 },
		{ "hard-beyond",       1/60.f,  8,  1,   0,    0,   0,  20, 25,   0,  0,  10 },
		{ "hard-torque",       1/60.f,  8,  1,   0,    0,   0,  20, 19,   0, 50,  12 },
		{ "hard-restitution",  1/60.f,  8,  1,   0,    0,   1,  20,  0,   3,  0,  16 },
		{ "soft-k450-c20",     1/60.f,  8,  1, 450,   20,   0,  20,  0,   3,  0,  16 },
		{ "soft-k450-c0",      1/60.f,  8,  1, 450,    0,   0,  20,  0,   3,  0,  16 },
		{ "soft-k4500-c20",    1/60.f,  8,  1, 4500,  20,   0,  20,  0,   3,  0,  16 },
		{ "soft-k50-c5",       1/60.f,  8,  1,  50,    5,   0,  20,  0,   3,  0,  16 },
		{ "soft-k450-c20-I10", 1/60.f,  8, 10, 450,   20,   0,  20,  0,   3,  0,  16 },
		{ "soft-beyond",       1/60.f,  8,  1, 450,   20,   0,  20, 25,   0,  0,  12 },
		{ "soft-beyond-c0",    1/60.f,  8,  1, 450,    0,   0,  20, 25,   0,  0,  12 },
		{ "soft-torque",       1/60.f,  8,  1, 450,   20,   0,  20, 19,   0, 50,  40 },
		{ "soft-torque-big",   1/60.f,  8,  1, 450,   20,   0,  20, 19,   0, 200, 40 },
		{ "soft-iter4",        1/60.f,  4,  1, 450,   20,   0,  20,  0,   3,  0,  12 },
	};
	for( unsigned i=0; i<sizeof(Cases)/sizeof(Cases[0]); i++ ) Run( Cases[i] );
	return 0;
}
