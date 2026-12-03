// A Darkwalker-like body (one wheel 3 below its centre of mass, its axis the body's z, the course's numbers) dropped at
// 6 a second onto a plane (argv[3]: the plane's slope in y), braked, a tenth of its weight pushed up each step (the
// game's gravity scale); argv[1] 0 no joint, 1 an upright D6 joint (swings limited 5 degrees by a spring), 2 swings
// locked. Per step: velocity, turn, wheel report. On a plane sloped 0.001 the library has no sideways speed or turn at
// all; the layer has none since a wheel's frame and a plane's normal are the library's (docs/porting/LOG.md, "A shape's
// frame in the world", "A plane's normal as it was given"), and follows the library within 1e-6 of its turn to step 9
// since the stop pushes along the ground's normal and the tire's spring is the library's (LOG, "A wheel's stop pushes
// along the ground's normal", "A tire row's spring as 2.7.3 makes it").
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
int GStep;
int main( int argc, char** argv )
{
	const int JointKind = argc > 1 ? atoi( argv[1] ) : 0;
	const float Tilt = argc > 2 ? (float)atof( argv[2] ) : 0.0f;
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	if( !Sdk ) return 2;
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity = NxVec3( 0.0f, 0.0f, -20.8f ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	SD.maxTimestep = Dt; SD.maxIter = 2; SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = Sdk->createScene( SD );
	const float Slope = argc > 3 ? (float)atof( argv[3] ) : 0.0f;
	const float Brake = argc > 4 ? (float)atof( argv[4] ) : 5.0f;
	const float ComZ = argc > 5 ? (float)atof( argv[5] ) : 3.0f;
	const int Steps = argc > 6 ? atoi( argv[6] ) : 60;
	{ NxPlaneShapeDesc P; P.normal.set( 0, Slope, 1 ); P.normal.normalize(); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxWheelShapeDesc W;
	W.radius = 1.4f; W.suspensionTravel = 0.2167f; W.suspension.spring = 100.0f; W.suspension.damper = 40.0f; W.suspension.targetValue = 0.0f;
	W.inverseWheelMass = 1.0f; W.wheelFlags = 9;
	W.lateralTireForceFunction.extremumSlip = 0.35f; W.lateralTireForceFunction.extremumValue = 0.85f;
	W.lateralTireForceFunction.asymptoteSlip = 1.4f; W.lateralTireForceFunction.asymptoteValue = 0.7f; W.lateralTireForceFunction.stiffnessFactor = 20000.0f;
	W.longitudalTireForceFunction.extremumSlip = 0.1f; W.longitudalTireForceFunction.extremumValue = 1.0f;
	W.longitudalTireForceFunction.asymptoteSlip = 2.0f; W.longitudalTireForceFunction.asymptoteValue = 0.6f; W.longitudalTireForceFunction.stiffnessFactor = 20000.0f;
	// (the wheel's axis is the body's z: a wheel shape's local pose turns its -y down onto the body's -z)
	W.localPose.M.rotX( NxPi / 2.0f );
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 1.0f, 0.5f ); Box.localPose.t.set( 0.0f, 0.0f, 4.0f );
	NxActorDesc D; D.shapes.pushBack( &W ); D.shapes.pushBack( &Box );
	NxBodyDesc B; B.mass = 82.3747f; B.massSpaceInertia.set( 441.1234f, 562.5876f, 606.2156f ); B.massLocalPose.t.set( 0.0f, 0.0f, ComZ );
	B.linearDamping = 0.01f; B.angularDamping = 0.0f; B.maxAngularVelocity = 7.1906f; B.solverIterationCount = 8;
	B.linearVelocity.set( 0.0f, 0.0f, -6.0f );
	D.body = &B; D.density = 0.0f; D.globalPose.t.set( 0.0f, 0.0f, 1.6f );
	if( Tilt != 0.0f ) D.globalPose.M.rotX( Tilt );
	NxActor* A = S->createActor( D );
	NxWheelShape* Wheel = (NxWheelShape*)A->getShapes()[0];
	if( JointKind )
	{
		NxD6JointDesc J; J.actor[0] = NULL; J.actor[1] = A;
		J.localAxis[0].set( 0, 0, 1 ); J.localNormal[0].set( 1, 0, 0 ); J.localAxis[1].set( 0, 0, 1 ); J.localNormal[1].set( 1, 0, 0 );
		J.localAnchor[1].set( 0, 0, 3 ); J.localAnchor[0] = A->getGlobalPose() * NxVec3( 0, 0, 3 );
		J.xMotion = J.yMotion = J.zMotion = NX_D6JOINT_MOTION_FREE; J.twistMotion = NX_D6JOINT_MOTION_FREE;
		J.swing1Motion = J.swing2Motion = JointKind == 2 ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_LIMITED;
		J.swing1Limit.value = J.swing2Limit.value = 5.0f * NxPi / 180.0f;
		J.swing1Limit.spring = J.swing2Limit.spring = 450.0f; J.swing1Limit.damping = J.swing2Limit.damping = 20.0f;
		S->createJoint( J );
	}
	for( int s = 1; s <= Steps; s++ )
	{
		Wheel->setBrakeTorque( Brake ); GStep = s;
		if( !A->isSleeping() ) A->addForce( NxVec3( 0.0f, 0.0f, 0.1f * 20.8f * 82.3747f ), NX_FORCE, false );
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 V = A->getLinearVelocity(), Om = A->getAngularVelocity();
		NxWheelContactData C; C.contactForce = C.lateralSlip = C.lateralImpulse = C.longitudalImpulse = C.longitudalSlip = 0.0f;
		NxShape* Hit = Wheel->getContact( C );
		printf( "j%d %d v %.9g %.9g %.9g w %.9g %.9g %.9g z %.6f wheel %d %.6f %.6f %.4f %.6f %.6f\n", JointKind, s, V.x, V.y, V.z, Om.x, Om.y, Om.z,
			A->getCMassGlobalPosition().z, Hit ? 1 : 0, C.lateralSlip, C.longitudalSlip, C.contactForce, C.lateralImpulse, C.longitudalImpulse );
	}
	Sdk->releaseScene( *S );
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
