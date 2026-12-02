// A body on one wheel (wheelrow's, its centre of mass low) coming down onto a fixed box at vy=-Down, moving across
// the wheel at Side and along it at Ahead, gravity G: each step the velocities and the wheel's report. The step
// after the first with a load shows how a tire that holds takes back its patch's offset: on 2.7.3 the passes
// before the positions move all ask for it and one more pass after does not. Also built over the layer.
//   argv: side ahead down gravity steps exslip flags height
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
	const float Side = argc > 1 ? atof( argv[1] ) : 0.3f, Ahead = argc > 2 ? atof( argv[2] ) : 0.0f, Down = argc > 3 ? atof( argv[3] ) : 1.0f;
	const float G = argc > 4 ? atof( argv[4] ) : 0.0f;
	const int Steps = argc > 5 ? atoi( argv[5] ) : 6;
	const float ExSlip = argc > 6 ? atof( argv[6] ) : 1.0f;
	const int Flags = argc > 7 ? atoi( argv[7] ) : 0;
	const float Height = argc > 8 ? atof( argv[8] ) : 0.72f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, -G, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{
		NxActorDesc D; NxBoxShapeDesc Box; Box.dimensions.set( 20.0f, 0.25f, 20.0f );
		D.shapes.pushBack( &Box ); D.globalPose.t.set( 0, -0.25f, 0 );
		S->createActor( D );
	}
	NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 2.0f, 0 );
	NxWheelShapeDesc Wh;
	Wh.radius = 0.2f; Wh.suspensionTravel = 0.5f; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
	Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
	Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
	Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
	Wh.lateralTireForceFunction.extremumSlip = Wh.longitudalTireForceFunction.extremumSlip = ExSlip; Wh.lateralTireForceFunction.asymptoteSlip = Wh.longitudalTireForceFunction.asymptoteSlip = 2.0f * ExSlip;
	NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
	NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8; Bd.maxAngularVelocity = 100;
	// (the centre of mass at the ground: the tire's pull turns nothing)
	Bd.massLocalPose.t.set( 0, -0.65f, 0 );
	D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
	D.globalPose.t.set( 0, Height, 0 );
	NxActor* W = S->createActor( D );
	W->setLinearVelocity( NxVec3( Side, -Down, Ahead ) );
	NxWheelShape* Wheel = (NxWheelShape*)W->getShapes()[1];
	for( int s=1; s<=Steps; s++ )
	{
		const float Y0 = W->getGlobalPosition().y;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = Wheel->getContact( C );
		const NxVec3 V = W->getLinearVelocity(), A = W->getAngularVelocity();
		printf( "%2d y0 %.4f | v %.5f %.5f %.5f w %.5f %.5f %.5f |", s, Y0, V.x, V.y, V.z, A.x, A.y, A.z );
		if( Hit ) printf( " f %.3f pos %.4f slip %.4f %.4f imp %.5f %.5f", C.contactForce, C.contactPosition, C.longitudalSlip, C.lateralSlip, C.longitudalImpulse, C.lateralImpulse );
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
