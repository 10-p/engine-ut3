// A body on four wheels, one of them of short travel, let down onto a plane: the short wheel stands some steps after
// the others, while they are on their springs or their stops. PhysX 2.7 makes every spring and stop row of the body
// again in that step, after the new wheel's tire rows, and solves a body's rows newest first (docs/porting/LOG.md,
// "A body's wheel rows, newest first").
//   argv: short wheel (0-3) iterations spring damper mass clamped(0/1) short travel
// Prints each step from the first contact: height, velocity, turn and each wheel's load.
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
int main( int argc, char** argv )
{
	int a = 1;
	const int Short = argc > a ? atoi( argv[a] ) : 2; a++;
	const int Iters = argc > a ? atoi( argv[a] ) : 4; a++;
	const float Spring = argc > a ? atof( argv[a] ) : 2000.0f; a++;
	const float Damper = argc > a ? atof( argv[a] ) : 200.0f; a++;
	const float Mass = argc > a ? atof( argv[a] ) : 120.0f; a++;
	const int Clamped = argc > a ? atoi( argv[a] ) : 1; a++;
	const float ShortTravel = argc > a ? atof( argv[a] ) : 0.05f; a++;
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	Sdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -9.81f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = Sdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.3f, 2.0f ); Box.localPose.t.set( 0, 0.8f, 0 );
	NxWheelShapeDesc W[4]; NxActorDesc D; D.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = w == Short ? ShortTravel : 0.3f;
		W[w].suspension.spring = Spring; W[w].suspension.damper = Damper;
		W[w].inverseWheelMass = 1.0f; W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | ( Clamped ? NX_WF_CLAMPED_FRICTION : 0 );
		W[w].lateralTireForceFunction.extremumSlip = 0.35f; W[w].lateralTireForceFunction.extremumValue = 0.85f;
		W[w].lateralTireForceFunction.asymptoteSlip = 1.4f; W[w].lateralTireForceFunction.asymptoteValue = 0.85f;
		W[w].lateralTireForceFunction.stiffnessFactor = 20000.0f;
		W[w].longitudalTireForceFunction.extremumSlip = 0.1f; W[w].longitudalTireForceFunction.extremumValue = 1.0f;
		W[w].longitudalTireForceFunction.asymptoteSlip = 2.0f; W[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		W[w].longitudalTireForceFunction.stiffnessFactor = 12000.0f;
		W[w].brakeTorque = 1000.0f;
		W[w].localPose.t.set( ( w & 1 ) ? 1.1f : -1.1f, 0.0f, ( w & 2 ) ? 1.5f : -1.5f );
		D.shapes.pushBack( &W[w] );
	}
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set( 160.0f, 200.0f, 60.0f ); B.angularDamping = 0; B.linearDamping = 0;
	B.solverIterationCount = Iters; B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0.03f, 0.75f, 0.02f );
	NxActor* A = S->createActor( D );
	A->setLinearVelocity( NxVec3( 0.2f, 0.0f, 0.1f ) );
	bool bAny = false;
	for( int s=0; s<60; s++ )
	{
		A->wakeUp(); S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		char Loads[256]; int n = 0; bool bTouch = false;
		for( NxU32 i=0; i<A->getNbShapes(); i++ )
		{
			NxShape* Sh = A->getShapes()[i]; if( Sh->getType() != NX_SHAPE_WHEEL ) continue;
			NxWheelContactData C; C.contactForce = 0;
			const bool bHit = ((NxWheelShape*)Sh)->getContact( C ) != 0;
			bTouch |= bHit;
			n += snprintf( Loads + n, sizeof(Loads) - n, " %.3f", bHit ? C.contactForce : -1.0f );
		}
		bAny |= bTouch;
		if( !bAny ) continue;
		const NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
		printf( "w%d i%d k%g c%g m%g f%d s%d y %.6f v %.6f %.6f %.6f w %.6f %.6f %.6f |%s\n", Short, Iters, Spring, Damper, Mass, Clamped, s,
			A->getGlobalPosition().y, V.x, V.y, V.z, Wv.x, Wv.y, Wv.z, Loads );
	}
	Sdk->releaseScene( *S );
	return 0;
}
