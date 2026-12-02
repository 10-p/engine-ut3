// A body on one wheel (wheelrow's) sliding at Speed along z, across the wheel, over a fixed ball (or a box, or a
// capsule along x) without gravity: each step the body's velocities and the wheel's report (point, normal, force,
// directions, slips, impulses). The ray meets the ball's side: the tire's load times the normal's cosine to the
// wheel's axis, its patch let go, and the step after the last contact made once more. Also built over the layer.
//   argv: speed z0 radius shape(0 ball,1 box,2 capsule) steps iterations flags axleturn height exslip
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
	const float Speed = argc > 1 ? atof( argv[1] ) : 15.0f;
	const float Z0 = argc > 2 ? atof( argv[2] ) : -0.3f;
	const float R = argc > 3 ? atof( argv[3] ) : 0.25f;
	const int Shape = argc > 4 ? atoi( argv[4] ) : 0;
	const int Steps = argc > 5 ? atoi( argv[5] ) : 6;
	const int Iters = argc > 6 ? atoi( argv[6] ) : 8;
	const int Flags = argc > 7 ? atoi( argv[7] ) : 0;
	const float AxleTurn = argc > 8 ? atof( argv[8] ) : 1.5707963f;
	const float Hgt = argc > 9 ? atof( argv[9] ) : 0.45f; const float ExSlip = argc > 10 ? atof( argv[10] ) : 1.0f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{
		NxActorDesc D; NxSphereShapeDesc Ball; Ball.radius = R; NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, R, 1.0f );
		NxCapsuleShapeDesc Cap; Cap.radius = R; Cap.height = 2.0f; Cap.localPose.M.rotZ( 1.5707963f );
		if( Shape == 0 ) D.shapes.pushBack( &Ball ); else if( Shape == 1 ) D.shapes.pushBack( &Box ); else D.shapes.pushBack( &Cap );
		D.globalPose.t.set( 0, -R, 0 );
		S->createActor( D );
	}
	NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 2.0f, 0 );
	NxWheelShapeDesc Wh;
	Wh.radius = 0.2f; Wh.suspensionTravel = 0.5f; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
	Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
	Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
	Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
	Wh.lateralTireForceFunction.extremumSlip = Wh.longitudalTireForceFunction.extremumSlip = ExSlip; Wh.lateralTireForceFunction.asymptoteSlip = Wh.longitudalTireForceFunction.asymptoteSlip = 2.0f * ExSlip;
	Wh.localPose.M.rotY( AxleTurn );
	NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
	NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = Iters; Bd.maxAngularVelocity = 100;
	D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
	D.globalPose.t.set( 0, Hgt, Z0 );
	NxActor* W = S->createActor( D );
	W->setLinearVelocity( NxVec3( 0, 0, Speed ) );
	NxWheelShape* Wheel = (NxWheelShape*)W->getShapes()[1];
	for( int s=1; s<=Steps; s++ )
	{
		const NxVec3 P0 = W->getGlobalPosition();
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = Wheel->getContact( C );
		const NxVec3 V = W->getLinearVelocity(), A = W->getAngularVelocity();
		printf( "%2d from z=%.4f y=%.4f | v %.5f %.5f %.5f w %.5f %.5f %.5f | %s", s, P0.z, P0.y, V.x, V.y, V.z, A.x, A.y, A.z, Hit ? "hit" : "-" );
		if( Hit ) printf( " pt %.4f %.4f %.4f n %.4f %.4f %.4f f %.3f pos %.4f lng %.4f %.4f %.4f lat %.4f %.4f %.4f slip %.4f %.4f imp %.5f %.5f",
			C.contactPoint.x, C.contactPoint.y, C.contactPoint.z, C.contactNormal.x, C.contactNormal.y, C.contactNormal.z, C.contactForce, C.contactPosition,
			C.longitudalDirection.x, C.longitudalDirection.y, C.longitudalDirection.z, C.lateralDirection.x, C.lateralDirection.y, C.lateralDirection.z,
			C.longitudalSlip, C.lateralSlip, C.longitudalImpulse, C.lateralImpulse );
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
