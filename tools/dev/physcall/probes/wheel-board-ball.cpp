// pair.board.ragbody with every step printed: the board's height and speeds, each wheel's contact (whose shape,
// the load, the place), the ball's speed. Variants by argv[1]: a bitmask
//   1 no gravity and no ground (the board's wheels pushed into the ball from the start)
//   2 the ball without its damping (angular 2, linear 0.01)
//   4 the ball in group 15 (the board's under it) instead of 20
//   8 the ball made after the board
//  16 the ball as a box of its size
//  32 the board's speed 3 instead of 15
//  64 the ball 0.25 lower (its top at the ground: only the ray's end reaches it)
// 128 no calls of wakeUp
// 1024 the board sent at step 3 (its place 1.5 nearer)
// 256 (with 1) the ground kept; 512 (with 1) gravity kept
// 2048 the ball in the board's group, 16
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;

int main( int argc, char** argv )
{
	const int V = argc > 1 ? atoi( argv[1] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, ( ( V & 1 ) && !( V & 512 ) ) ? 0.0f : -20.8f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	if( !( V & 1 ) || ( V & 256 ) )
	{
		NxPlaneShapeDesc Plane; Plane.normal.set( 0, 1, 0 ); Plane.d = 0;
		NxActorDesc GD; GD.shapes.pushBack( &Plane ); S->createActor( GD );
	}
	NxActor* Ball = NULL;
	NxActor* Board = NULL;
	for( int Made=0; Made<2; Made++ )
	{
		if( ( Made == 0 ) != ( ( V & 8 ) != 0 ) )
		{
			NxActorDesc D; NxBodyDesc B;
			B.angularDamping = ( V & 2 ) ? 0.0f : 2.0f; B.linearDamping = ( V & 2 ) ? 0.0f : 0.01f; B.solverIterationCount = 8; B.maxAngularVelocity = 7.1906f;
			NxSphereShapeDesc Sp; Sp.radius = 0.25f;
			NxBoxShapeDesc Bx; Bx.dimensions.set( 0.25f, 0.25f, 0.25f );
			if( V & 16 ) D.shapes.pushBack( &Bx ); else D.shapes.pushBack( &Sp );
			B.mass = 0.1321f; B.massSpaceInertia.set( 0.0034f, 0.0034f, 0.0034f );
			D.body = &B; D.density = 0; D.dominanceGroup = ( V & 4 ) ? 15 : ( V & 2048 ) ? 16 : 20;
			D.globalPose.t.set( 0, ( V & 64 ) ? 0.0f : 0.25f, 0 );
			Ball = S->createActor( D );
		}
		else
		{
			NxActorDesc D; NxBodyDesc B;
			B.angularDamping = 0; B.linearDamping = 0.01f; B.solverIterationCount = 8; B.maxAngularVelocity = 7.1906f;
			NxBoxShapeDesc Box; Box.dimensions.set( 0.3f, 0.1f, 0.9f ); Box.localPose.t.set( 0, 0.5f, 0 );
			D.shapes.pushBack( &Box );
			NxWheelShapeDesc W[2];
			for( int w=0; w<2; w++ )
			{
				W[w].radius = 0.2f; W[w].suspensionTravel = 1.0f; W[w].suspension.spring = 200; W[w].suspension.damper = 20; W[w].inverseWheelMass = 1;
				W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
				W[w].lateralTireForceFunction.extremumValue = W[w].lateralTireForceFunction.asymptoteValue = 0.7f; W[w].lateralTireForceFunction.stiffnessFactor = 2000;
				W[w].longitudalTireForceFunction.extremumValue = W[w].longitudalTireForceFunction.asymptoteValue = 0.1f; W[w].longitudalTireForceFunction.stiffnessFactor = 200;
				W[w].localPose.t.set( 0, 0.3f, w ? -0.5f : 0.5f );
				D.shapes.pushBack( &W[w] );
			}
			B.mass = 12.8156f; B.massSpaceInertia.set( 6.9861f, 12.3972f, 9.8470f );
			D.body = &B; D.density = 0; D.dominanceGroup = 16;
			D.globalPose.t.set( 0, ( V & 1 ) ? 0.25f : 0.6f, ( V & 1 ) ? -0.6f : ( V & 1024 ) ? -1.65f : -0.9f - 0.25f - 2.0f );
			Board = S->createActor( D );
		}
	}
	const float Speed = ( V & 32 ) ? 3.0f : 15.0f;
	for( int s=1; s<=110; s++ )
	{
		if( !( V & 128 ) ) { Board->wakeUp(); Ball->wakeUp(); }
		if( s == ( ( V & 1 ) ? 1 : ( V & 1024 ) ? 3 : 60 ) ) Board->setLinearVelocity( Board->getLinearVelocity() + NxVec3( 0, 0, Speed ) );
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( s < ( ( V & ( 1 | 1024 ) ) ? 1 : 55 ) ) continue;
		const NxVec3 P = Board->getGlobalPosition(), Vb = Board->getLinearVelocity(), Pb = Ball->getGlobalPosition(), Vball = Ball->getLinearVelocity();
		printf( "%3d board y=%.4f z=%.4f vy=%.4f vz=%.4f | ball y=%.4f z=%.4f vy=%.4f vz=%.4f w=%.4f |", s, P.y, P.z, Vb.y, Vb.z, Pb.y, Pb.z, Vball.y, Vball.z, Ball->getAngularVelocity().magnitude() );
		for( NxU32 i=0; i<Board->getNbShapes(); i++ )
		{
			NxShape* Sh = Board->getShapes()[i];
			if( Sh->getType() != NX_SHAPE_WHEEL ) continue;
			NxWheelContactData C; NxShape* Hit = ((NxWheelShape*)Sh)->getContact( C );
			printf( " %s f=%.2f pos=%.3f n=(%.2f %.2f %.2f)", !Hit ? "-" : &Hit->getActor() == Ball ? "BALL" : "gnd", Hit ? C.contactForce : 0.0f, Hit ? C.contactPosition : 0.0f, C.contactNormal.x, C.contactNormal.y, C.contactNormal.z );
		}
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
