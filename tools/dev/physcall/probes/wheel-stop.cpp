// A body on one wheel under its centre of mass, let down onto its stop (radius 0.4, travel 0.8): where it rests and how
// it comes to rest, by spring, damper, target, iterations, mass (the stop takes 0.7 of the gap a step, and the spring's
// push after it holds the body h^2 x spring x error / mass above the stop's point).
//   argv: spring damper target iters mass steps every gravity start
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
int main( int argc, char** argv )
{
	int a = 1;
	const float Spring = argc > a ? atof( argv[a] ) : 50.0f; a++;
	const float Damper = argc > a ? atof( argv[a] ) : 0.0f; a++;
	const float Target = argc > a ? atof( argv[a] ) : 0.0f; a++;
	const int Iters = argc > a ? atoi( argv[a] ) : 8; a++;
	const float Mass = argc > a ? atof( argv[a] ) : 200.0f; a++;
	const int Steps = argc > a ? atoi( argv[a] ) : 200; a++;
	const int Every = argc > a ? atoi( argv[a] ) : 0; a++;
	const float Gravity = argc > a ? atof( argv[a] ) : 20.8f; a++;
	const float StartY = argc > a ? atof( argv[a] ) : 0.36f; a++;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -Gravity, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 0.5f, 0.5f, 0.5f ); Box.localPose.t.set( 0, 2.0f, 0 );
	NxWheelShapeDesc W;
	NxActorDesc D; D.shapes.pushBack( &Box );
	W.radius = 0.4f; W.suspensionTravel = 0.8f; W.suspension.spring = Spring; W.suspension.damper = Damper; W.suspension.targetValue = Target;
	W.inverseWheelMass = 1.0f; W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
	W.lateralTireForceFunction.stiffnessFactor = 0; W.longitudalTireForceFunction.stiffnessFactor = 0;
	D.shapes.pushBack( &W );
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set( 1.0e6f, 1.0e6f, 1.0e6f ); B.angularDamping = 0; B.linearDamping = 0.0f;
	B.solverIterationCount = Iters; B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, StartY, 0 );
	NxActor* A = S->createActor( D );
	NxWheelShape* Wh = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Wh = (NxWheelShape*)A->getShapes()[i];
	for( int s=1; s<=Steps; s++ )
	{
		A->wakeUp();
		const float Y0 = A->getGlobalPosition().y;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( s == Steps || (Every && s % Every == 0) )
		{
			NxWheelContactData C; C.contactForce = 0; C.contactPosition = 0;
			NxShape* H = Wh->getContact( C );
			printf( "%4d y %.7f moved %.7f vy %.7f | %s f %.4f pos %.6f\n", s, A->getGlobalPosition().y, (A->getGlobalPosition().y - Y0) / Dt, A->getLinearVelocity().y, H ? "on" : "-", C.contactForce, C.contactPosition );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
