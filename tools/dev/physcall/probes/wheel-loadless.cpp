// physcall wheelrow's ball case: a body of 2 on one wheel turned a quarter about y, sliding across the wheel at 15 a second
// over a free ball of radius 0.25 (0.1 aside of its middle, no gravity). In the step its ray first meets the ball the
// wheel has no load; each step the ball's angular and linear momentum and the wheel's contact. On 2.7.3 the tire
// without a load still pushes the ball, by 1e-5 h of the speed across in every iteration (2, 3, 5, 9 and 17 times
// at 1, 2, 4, 8 and 16 iterations); with the clamped model it does not.
//   argv: iterations step-length clamped(0/1) lateral-stiffness ball-mass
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
	const int Iters = argc > 1 ? atoi( argv[1] ) : 8;
	const float Dt = argc > 2 ? atof( argv[2] ) : 0.0333333f;
	const int Clamped = argc > 3 ? atoi( argv[3] ) : 0;
	const float Lat = argc > 4 ? atof( argv[4] ) : 2000.0f;
	const float Mass = argc > 5 ? atof( argv[5] ) : 0.13f;
	const float R = 0.25f, Aside = 0.1f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	NxSceneDesc SD;
	SD.gravity.set( 0, 0, 0 );
	SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	SD.maxTimestep = Dt;
	SD.maxIter = 2;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD );
	S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	NxActor* Ball;
	{
		NxSphereShapeDesc Sp;
		Sp.radius = R;
		NxActorDesc D;
		D.shapes.pushBack( &Sp );
		NxBodyDesc B;
		B.angularDamping = 0;
		B.linearDamping = 0;
		B.solverIterationCount = Iters;
		B.maxAngularVelocity = 100;
		B.mass = Mass;
		B.massSpaceInertia = NxVec3( 0.4f, 0.4f, 0.4f ) * ( Mass * R * R );
		D.body = &B;
		D.density = 0;
		D.dominanceGroup = 15;
		D.globalPose.t.set( -Aside, -R, 0 );
		Ball = S->createActor( D );
	}
	NxWheelShape* Wh = 0;
	{
		NxBoxShapeDesc Hull;
		Hull.dimensions.set( 0.3f, 0.05f, 0.3f );
		Hull.localPose.t.set( 0, 2.0f, 0 );
		NxWheelShapeDesc W;
		W.radius = 0.2f;
		W.suspensionTravel = 0.5f;
		W.suspension.spring = 200.0f;
		W.suspension.damper = 20.0f;
		W.inverseWheelMass = 1.0f;
		W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | ( Clamped ? NX_WF_CLAMPED_FRICTION : 0 );
		W.lateralTireForceFunction.extremumValue = W.lateralTireForceFunction.asymptoteValue = 0.7f;
		W.lateralTireForceFunction.stiffnessFactor = Lat;
		W.longitudalTireForceFunction.extremumValue = W.longitudalTireForceFunction.asymptoteValue = 0.7f;
		W.longitudalTireForceFunction.stiffnessFactor = 2000.0f;
		W.localPose.M.rotY( 1.5707963f );
		NxActorDesc D;
		D.shapes.pushBack( &Hull );
		D.shapes.pushBack( &W );
		NxBodyDesc B;
		B.mass = 2.0f;
		B.massSpaceInertia.set( 0.3f, 0.3f, 0.3f );
		B.angularDamping = 0;
		B.linearDamping = 0;
		B.solverIterationCount = Iters;
		B.maxAngularVelocity = 100;
		D.body = &B;
		D.density = 0;
		D.dominanceGroup = 15;
		D.globalPose.t.set( 0, sqrtf( R * R - Aside * Aside ) - R + 0.45f, -0.3f );
		NxActor* Wheeled = S->createActor( D );
		Wheeled->setLinearVelocity( NxVec3( 0, 0, 15.0f ) );
		for( NxU32 i=0; i<Wheeled->getNbShapes(); i++ )
		{
			if( Wheeled->getShapes()[i]->getType() == NX_SHAPE_WHEEL )
			{
				Wh = (NxWheelShape*)Wheeled->getShapes()[i];
			}
		}
	}
	const float I = 0.4f * Mass * R * R;
	for( int s=1; s<=3; s++ )
	{
		S->simulate( Dt );
		S->flushStream();
		S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 L = Ball->getAngularVelocity() * I, P = Ball->getLinearVelocity() * Mass;
		NxWheelContactData C;
		C.contactForce = 0;
		NxShape* H = Wh->getContact( C );
		printf( "%d L %.4e %.4e %.4e P %.4e %.4e %.4e | %s load %.3f\n", s, L.x, L.y, L.z, P.x, P.y, P.z, H ? "on" : "-", C.contactForce );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
