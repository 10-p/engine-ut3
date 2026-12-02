// A body of 2 on one wheel turned a quarter about y, its spring and damper given (0: the wheel has no load), its ray on a
// static plane, sliding across the wheel at 15 a second with no gravity, steps of 1/30: each step the body's velocity
// and spin and the wheel's contact. On 2.7.3, with no load, the body slows by 2.57e-5 and turns by 6.75e-5 a step; with
// a lateral stiffness factor of 0 neither; with the clamped model neither.
//   argv: spring damper steps clamped(0/1) lateral-stiffness inverse-wheel-mass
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
	const float Spring = argc > 1 ? atof( argv[1] ) : 0.0f, Damper = argc > 2 ? atof( argv[2] ) : 0.0f;
	const int Steps = argc > 3 ? atoi( argv[3] ) : 6, Clamp = argc > 4 ? atoi( argv[4] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 30.0f;
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2; SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 2.0f, 0 );
	NxWheelShapeDesc W; W.radius = 0.2f; W.suspensionTravel = 0.5f; W.suspension.spring = Spring; W.suspension.damper = Damper;
	W.inverseWheelMass = argc > 6 ? atof( argv[6] ) : 1.0f; W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | ( Clamp ? NX_WF_CLAMPED_FRICTION : 0 );
	W.lateralTireForceFunction.extremumValue = W.lateralTireForceFunction.asymptoteValue = 0.7f; W.lateralTireForceFunction.stiffnessFactor = argc > 5 ? atof( argv[5] ) : 2000.0f;
	W.longitudalTireForceFunction.extremumValue = W.longitudalTireForceFunction.asymptoteValue = 0.7f; W.longitudalTireForceFunction.stiffnessFactor = 2000.0f;
	W.localPose.M.rotY( 1.5707963f );
	NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &W );
	NxBodyDesc B; B.mass = 2.0f; B.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); B.angularDamping = 0; B.linearDamping = 0; B.solverIterationCount = 8; B.maxAngularVelocity = 100;
	B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, 0.45f, 0 );
	NxActor* A = S->createActor( D );
	A->setLinearVelocity( NxVec3( 0, 0, 15.0f ) );
	NxWheelShape* Wh = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Wh = (NxWheelShape*)A->getShapes()[i];
	for( int s=1; s<=Steps; s++ )
	{
		A->wakeUp(); S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; C.contactForce = 0; NxShape* H = Wh->getContact( C );
		const NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
		printf( "%d v %.7f %.7f %.7f w %.7f %.7f %.7f | %s f %.4f\n", s, V.x, V.y, V.z, Wv.x, Wv.y, Wv.z, H ? "on" : "-", C.contactForce );
	}
	return 0;
}
