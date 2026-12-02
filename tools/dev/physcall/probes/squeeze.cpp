// A body pressed into another that it cannot move (physcall ride.over: a board's deck of dominance group 16 falling
// into a car of group 20 that rests on the ground). Each step: the lower body's place and velocities, the deck's
// height and speed up.
//   argv[1] bits: 1 no ground (and no gravity on the lower body); 2 the deck kinematic, moved down at the speed given
//   (argv[3]) instead of falling under its dominance; 4 both in one group; 8 the deck a sphere of radius 0.3;
//   16 the deck turned 90 degrees about y; 32 the lower body a sphere of radius 0.6; 64 the ground made last;
//   128 the deck made before the lower body; 256 the ground a kinematic box; 512 the ground a static box; 1024 the
//   ground a free slab of group 16 (no gravity, held still); 2048 the deck free of gravity and given the kinematic
//   speed every step
//   argv[2] the deck's start height above the lower body's top (default 0.35); argv[3] the kinematic speed (default
//   4); argv[4] the lower body's mass (default 26)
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
	const int V = argc > 1 ? atoi( argv[1] ) : 0;
	const float Above = argc > 2 ? (float)atof( argv[2] ) : 0.35f;
	const float KinSpeed = argc > 3 ? (float)atof( argv[3] ) : 4.0f;
	const float CarMass = argc > 4 ? (float)atof( argv[4] ) : 26.0f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, -20.8f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	NxActor* Car = NULL;
	NxActor* Deck = NULL;
	NxActor* Ground = NULL;
	const float CarTop = ( V & 1 ) ? 0.6f : 1.15f;
	for( int Made=0; Made<3; Made++ )
	{
	const int Which = ( V & 64 ) ? ( ( V & 128 ) ? (int[]){ 2, 1, 0 }[Made] : (int[]){ 1, 2, 0 }[Made] ) : ( ( V & 128 ) ? (int[]){ 0, 2, 1 }[Made] : Made );
	if( Which == 0 && !( V & 1 ) )
	{
		NxPlaneShapeDesc Plane; Plane.normal.set( 0, 1, 0 ); Plane.d = 0;
		NxBoxShapeDesc Slab; Slab.dimensions.set( 10.0f, 0.5f, 10.0f );
		NxBodyDesc KB; KB.mass = 1; KB.massSpaceInertia.set( 1, 1, 1 ); KB.flags |= NX_BF_KINEMATIC;
		NxActorDesc G;
		G.name = "ground";
		NxBodyDesc FB; FB.mass = 100; FB.massSpaceInertia.set( 100, 100, 100 ); FB.flags |= NX_BF_DISABLE_GRAVITY;
		if( V & 1024 ) { G.shapes.pushBack( &Slab ); G.globalPose.t.set( 0, -0.5f, 0 ); G.body = &FB; G.density = 0; G.dominanceGroup = 16; }
		else if( V & ( 256 | 512 ) ) { G.shapes.pushBack( &Slab ); G.globalPose.t.set( 0, -0.5f, 0 ); if( V & 256 ) { G.body = &KB; G.density = 0; } }
		else G.shapes.pushBack( &Plane );
		NxActor* GA = S->createActor( G );
		if( V & 1024 ) Ground = GA;
	}
	if( Which == 1 )
	{
		NxBoxShapeDesc Box; Box.dimensions.set( 1.4f, 0.6f, 1.7f );
		NxSphereShapeDesc Ball; Ball.radius = 0.6f;
		NxBodyDesc B; B.mass = CarMass; B.massSpaceInertia = NxVec3( 49.0f, 76.0f, 37.0f ) * ( CarMass / 26.0f ); B.angularDamping = 0;
		if( V & 1 ) B.flags |= NX_BF_DISABLE_GRAVITY;
		NxActorDesc D; D.shapes.pushBack( ( V & 32 ) ? (NxShapeDesc*)&Ball : (NxShapeDesc*)&Box ); D.body = &B; D.density = 0;
		D.dominanceGroup = ( V & 4 ) ? 16 : 20;
		D.globalPose.t.set( 0, ( V & 1 ) ? 0.0f : 0.55f, 0 );
		Car = S->createActor( D );
	}
	if( Which == 2 )
	{
		NxBoxShapeDesc Box; Box.dimensions.set( 0.3f, 0.05f, 0.6f );
		if( V & 16 ) Box.localPose.M.rotY( 1.5707963f );
		NxSphereShapeDesc Ball; Ball.radius = 0.3f;
		NxBodyDesc B; B.mass = 2; B.massSpaceInertia.set( 0.3f, 0.3f, 0.1f ); B.angularDamping = 0; B.solverIterationCount = 8;
		if( V & 2 ) B.flags |= NX_BF_KINEMATIC;
		if( V & 2048 ) B.flags |= NX_BF_DISABLE_GRAVITY;
		NxActorDesc D; D.shapes.pushBack( ( V & 8 ) ? (NxShapeDesc*)&Ball : (NxShapeDesc*)&Box ); D.body = &B; D.density = 0;
		D.dominanceGroup = 16;
		D.globalPose.t.set( 0, CarTop + Above + ( ( V & 8 ) ? 0.3f : 0.05f ), 0 );
		Deck = S->createActor( D );
	}
	}
	for( int s=1; s<=60; s++ )
	{
		if( V & 2 )
		{
			Deck->moveGlobalPosition( Deck->getGlobalPosition() - NxVec3( 0, KinSpeed * Dt, 0 ) );
		}
		if( Ground ) { Ground->setLinearVelocity( NxVec3( 0, 0, 0 ) ); Ground->setAngularVelocity( NxVec3( 0, 0, 0 ) ); Ground->wakeUp(); }
		if( V & 2048 ) { Deck->setLinearVelocity( NxVec3( 0, -KinSpeed, 0 ) ); Deck->setAngularVelocity( NxVec3( 0, 0, 0 ) ); }
		Car->wakeUp();
		if( !( V & 2 ) ) Deck->wakeUp();
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 P = Car->getGlobalPosition(), L = Car->getLinearVelocity(), A = Car->getAngularVelocity();
		const NxVec3 DP = Deck->getGlobalPosition(), DL = Deck->getLinearVelocity();
		printf( "%2d %8.4f %8.4f %8.4f  %8.4f %8.4f %8.4f  %7.3f %7.3f %7.3f  %8.4f %8.4f\n", s, P.x, P.y, P.z, L.x, L.y, L.z, A.x, A.y, A.z, DP.y, DL.y );
	}
	GSdk->releaseScene( *S );
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
