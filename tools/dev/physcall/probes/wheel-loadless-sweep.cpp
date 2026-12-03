// A tire without a load on a static plane (no gravity, no spring): a body sliding across its wheel at 15, its mass,
// inertia, height, iterations, step, radius and skin width varied; prints the first two steps' loss of speed and turn,
// and the impulses they make: the turn's is (iterations + 1) x 1e-5 x h x 15 in every line; the speed's is rounded in
// single precision pass by pass (steps of 2^-20 x 8 at 15). docs/porting/LOG.md, "A tire without a load".
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
static void Run( float Mass, float Inertia, float Y, int Iters, float Dt, float Radius, float Skin )
{
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2; SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 2.0f, 0 );
	NxWheelShapeDesc W; W.radius = Radius; W.suspensionTravel = 0.5f; W.suspension.spring = 0.0f; W.suspension.damper = 0.0f;
	if( Skin > 0.0f ) W.skinWidth = Skin;
	W.inverseWheelMass = 1.0f; W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
	W.lateralTireForceFunction.extremumValue = W.lateralTireForceFunction.asymptoteValue = 0.7f; W.lateralTireForceFunction.stiffnessFactor = 2000.0f;
	W.longitudalTireForceFunction.extremumValue = W.longitudalTireForceFunction.asymptoteValue = 0.7f; W.longitudalTireForceFunction.stiffnessFactor = 2000.0f;
	W.localPose.M.rotY( 1.5707963f );
	NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &W );
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set( Inertia, Inertia, Inertia ); B.angularDamping = 0; B.linearDamping = 0; B.solverIterationCount = Iters; B.maxAngularVelocity = 100;
	B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, Y, 0 );
	NxActor* A = S->createActor( D );
	A->setLinearVelocity( NxVec3( 0, 0, 15.0f ) );
	for( int s=1; s<=2; s++ )
	{
		A->wakeUp(); S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
		printf( "m%g I%g y%g i%d h%.4f r%g sk%g s%d dv %.4e %.4e dw %.4e %.4e %.4e  lin %.4e ang/arm %.4e\n", Mass, Inertia, Y, Iters, Dt, Radius, Skin, s,
			15.0f - V.z, V.y, Wv.x, Wv.y, Wv.z, (15.0f - V.z) * Mass, Wv.x * Inertia / Y );
	}
	GSdk->releaseScene( *S );
}
int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	Run( 2.0f, 0.3f, 0.45f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 8.0f, 0.3f, 0.45f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 2.0f, 3.0f, 0.45f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 2.0f, 0.3f, 0.3f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 2.0f, 0.3f, 0.6f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 2.0f, 0.3f, 0.45f, 1, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 2.0f, 0.3f, 0.45f, 8, 1.0f / 60.0f, 0.2f, 0.0f );
	Run( 2.0f, 0.3f, 0.45f, 8, 1.0f / 30.0f, 0.4f, 0.0f );
	Run( 2.0f, 0.3f, 0.45f, 8, 1.0f / 30.0f, 0.2f, 0.1f );
	Run( 2.0f, 1.0e6f, 0.45f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	Run( 1.0e4f, 0.3f, 0.45f, 8, 1.0f / 30.0f, 0.2f, 0.0f );
	return 0;
}
