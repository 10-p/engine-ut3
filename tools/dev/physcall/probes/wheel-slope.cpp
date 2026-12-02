// A body on one wheel over a static slope (a box turned about x or z by Tilt), without gravity, put back every step
// at the same height over the slope with the same velocity: what the tire reports against value x load x step
// (L, along and across) and what it gives (J along the report's directions). With a flat tire function (exslip
// 0.001) L is the cosine of the slope on 2.7.3: the tire's load is the force times the normal's cosine to the
// wheel's axis. Also built over the layer (any probe here compiles against Source/NxCompat/Inc).
//   argv: tilt axis(0 x: normal leans along the axle, 2 z: along the wheel) vx vy vz depth exslip flags axleturn steps hold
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
	const float Tilt = argc > 1 ? atof( argv[1] ) : 0.3f;
	const int Axis = argc > 2 ? atoi( argv[2] ) : 0;
	const NxVec3 Vel( argc > 3 ? atof( argv[3] ) : 0.0f, argc > 4 ? atof( argv[4] ) : 0.0f, argc > 5 ? atof( argv[5] ) : 1.0f );
	const float Depth = argc > 6 ? atof( argv[6] ) : 0.45f;
	const float ExSlip = argc > 7 ? atof( argv[7] ) : 0.001f;
	const int Flags = argc > 8 ? atoi( argv[8] ) : 0;
	const float AxleTurn = argc > 9 ? atof( argv[9] ) : 1.5707963f;
	const int Steps = argc > 10 ? atoi( argv[10] ) : 6;
	const int Hold = argc > 11 ? atoi( argv[11] ) : 1;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	// the slope through the origin, its normal turned by Tilt about the axis
	NxMat33 M; if( Axis == 0 ) M.rotX( Tilt ); else M.rotZ( Tilt );
	const NxVec3 N = M * NxVec3( 0, 1, 0 );
	{
		NxActorDesc D; NxBoxShapeDesc Box; Box.dimensions.set( 20.0f, 1.0f, 20.0f );
		D.shapes.pushBack( &Box );
		D.globalPose.M = M; D.globalPose.t = N * -1.0f;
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
	NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8; Bd.maxAngularVelocity = 100;
	D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
	// (the ray straight down meets the slope Depth below the wheel)
	D.globalPose.t.set( 0, Depth, 0 );
	NxActor* W = S->createActor( D );
	NxWheelShape* Wheel = (NxWheelShape*)W->getShapes()[1];
	for( int s=1; s<=Steps; s++ )
	{
		if( Hold || s == 1 )
		{
			W->setGlobalPosition( NxVec3( 0, Depth, 0 ) );
			W->setGlobalOrientation( NxMat33( NX_IDENTITY_MATRIX ) );
			W->setLinearVelocity( Vel );
			W->setAngularVelocity( NxVec3( 0, 0, 0 ) );
		}
		const NxVec3 V0 = W->getLinearVelocity();
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = Wheel->getContact( C );
		const NxVec3 V = W->getLinearVelocity(), A = W->getAngularVelocity();
		const NxVec3 J = ( V - V0 ) * 2.0f;
		printf( "%2d dv %.5f %.5f %.5f dw %.5f %.5f %.5f | %s", s, V.x - V0.x, V.y - V0.y, V.z - V0.z, A.x, A.y, A.z, Hit ? "hit" : "-" );
		if( Hit )
		{
			const float VLH = 0.7f * C.contactForce * Dt;
			printf( " n %.4f %.4f %.4f f %.3f pos %.4f slip %.4f %.4f imp %.5f %.5f | J.lat %.5f J.lng %.5f J.n %.5f | L %.4f %.4f",
				C.contactNormal.x, C.contactNormal.y, C.contactNormal.z, C.contactForce, C.contactPosition, C.longitudalSlip, C.lateralSlip, C.longitudalImpulse, C.lateralImpulse,
				J.dot( C.lateralDirection ), J.dot( C.longitudalDirection ), J.dot( C.contactNormal ), VLH > 0 ? C.longitudalImpulse / VLH : 0.0f, VLH > 0 ? C.lateralImpulse / VLH : 0.0f );
		}
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
