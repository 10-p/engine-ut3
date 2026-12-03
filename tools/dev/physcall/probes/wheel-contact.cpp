// A box (half 1 x 0.25 x 1) lying on the ground plane with one wheel at its middle (or at x = wheelx): the wheel's
// row and the box's contacts hold it together. Its rest and the wheel's load, by spring, damper, radius, iterations.
//   argv: spring damper radius travel iters mass steps every starty wheelx boxes(1 box, 0 none: the wheel alone)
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
	const float Spring = argc > a ? atof( argv[a] ) : 2000.0f; a++;
	const float Damper = argc > a ? atof( argv[a] ) : 0.0f; a++;
	const float Radius = argc > a ? atof( argv[a] ) : 0.2f; a++;
	const float Travel = argc > a ? atof( argv[a] ) : 0.3f; a++;
	const int Iters = argc > a ? atoi( argv[a] ) : 8; a++;
	const float Mass = argc > a ? atof( argv[a] ) : 100.0f; a++;
	const int Steps = argc > a ? atoi( argv[a] ) : 200; a++;
	const int Every = argc > a ? atoi( argv[a] ) : 0; a++;
	const float StartY = argc > a ? atof( argv[a] ) : 0.25f; a++;
	const float WheelX = argc > a ? atof( argv[a] ) : 0.0f; a++;
	const int Boxes = argc > a ? atoi( argv[a] ) : 1; a++;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -20.8f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.25f, 1.0f );
	if( !Boxes ) Box.localPose.t.set( 0, 3.0f, 0 );
	NxWheelShapeDesc W;
	NxActorDesc D; D.shapes.pushBack( &Box );
	W.radius = Radius; W.suspensionTravel = Travel; W.suspension.spring = Spring; W.suspension.damper = Damper;
	W.inverseWheelMass = 1.0f; W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
	W.lateralTireForceFunction.stiffnessFactor = 0; W.longitudalTireForceFunction.stiffnessFactor = 0;
	W.localPose.t.set( WheelX, 0, 0 );
	D.shapes.pushBack( &W );
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set( Mass * 0.35f, Mass * 0.67f, Mass * 0.35f ); B.angularDamping = 0; B.linearDamping = 0.0f;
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
		if( s == Steps || (Every && (s % Every == 0 || s <= 6)) )
		{
			NxWheelContactData C; C.contactForce = 0; C.contactPosition = 0;
			NxShape* H = Wh->getContact( C );
			printf( "%4d y %.6f moved %.6f vy %.6f wz %.6f | %s f %.3f pos %.5f\n", s, A->getGlobalPosition().y, (A->getGlobalPosition().y - Y0) / Dt, A->getLinearVelocity().y,
				A->getAngularVelocity().z, H ? "on" : "-", C.contactForce, C.contactPosition );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
