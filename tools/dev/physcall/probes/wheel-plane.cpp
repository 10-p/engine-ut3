// A wheel that rolls from the ground (a plane, or a fixed box) onto a free box lying on it: whether the box takes the
// wheel's push. No gravity; the body on one wheel (its hull far above) slides along z at a held height and speed.
// argv: <wheel height over the ground> <box height> <speed> <bits>
//   bits: 1 the ground a fixed box (group 0) instead of a plane; 2 the box's mass 0.13 instead of 2; 4 the box in
//   group 20 (the body 16) instead of both 15; 8 gravity on (the box's off, the body held); 16 the box a ball
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;

int main( int argc, char** argv )
{
	const float H = atof( argv[1] ), BoxH = atof( argv[2] ), Speed = atof( argv[3] );
	const int V = argc > 4 ? atoi( argv[4] ) : 0;
	const float WheelRadius = argc > 5 ? atof( argv[5] ) : 0.2f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, ( V & 8 ) ? -20.8f : 0.0f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{
		NxActorDesc D; NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0;
		NxBoxShapeDesc G; G.dimensions.set( 10, 0.5f, 10 ); G.localPose.t.set( 0, -0.5f, 0 );
		if( V & 1 ) D.shapes.pushBack( &G ); else D.shapes.pushBack( &P );
		S->createActor( D );
	}
	NxActor* B;
	{
		NxActorDesc D; NxBodyDesc Bd; NxBoxShapeDesc Bx; Bx.dimensions.set( 1.0f, 0.5f * BoxH, 1.0f );
		NxSphereShapeDesc Ball; Ball.radius = 0.5f * BoxH;
		if( V & 16 ) D.shapes.pushBack( &Ball ); else D.shapes.pushBack( &Bx );
		Bd.flags |= NX_BF_DISABLE_GRAVITY; Bd.mass = ( V & 2 ) ? 0.13f : 2.0f; Bd.massSpaceInertia.set( Bd.mass, Bd.mass, Bd.mass );
		Bd.angularDamping = 0; Bd.linearDamping = 0;
		D.body = &Bd; D.density = 0; D.dominanceGroup = ( V & 4 ) ? 20 : 15; D.globalPose.t.set( 0, 0.5f * BoxH, 1.5f );
		B = S->createActor( D );
	}
	NxActor* W;
	{
		NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 3.0f, 0 );
		NxWheelShapeDesc Wh;
		Wh.radius = WheelRadius; Wh.suspensionTravel = 0.5f; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
		Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
		Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
		NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
		NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8;
		D.body = &Bd; D.density = 0; D.dominanceGroup = ( V & 4 ) ? 16 : 15;
		D.globalPose.t.set( 0, H, -0.5f );
		W = S->createActor( D );
	}
	for( int s=1; s<=60; s++ )
	{
		W->setLinearVelocity( NxVec3( 0, 0, Speed ) );
		W->setAngularVelocity( NxVec3( 0, 0, 0 ) );
		NxVec3 P = W->getGlobalPosition(); P.y = H; W->setGlobalPosition( P );
		const float Z = P.z;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = ((NxWheelShape*)W->getShapes()[1])->getContact( C );
		printf( "%2d z=%.3f on %s d=%.3f wheel vy=%.4f B vy=%.4f vz=%.4f\n", s, Z, !Hit ? "-" : &Hit->getActor() == B ? "B" : "g", Hit ? C.contactPosition : 0.0f,
			W->getLinearVelocity().y, B->getLinearVelocity().y, B->getLinearVelocity().z );
		if( Z > 2.0f ) break;
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
