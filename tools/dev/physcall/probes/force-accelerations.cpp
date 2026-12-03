// Free boxes pushed every step, the bits of their velocities and centres each step: k0 a force and a torque, k1 three
// forces and two torques, k2 the mass frame turned, k3 accelerations, k4 two substeps a frame, k5 a force at a point,
// k6 a local force and torque, k7 a heavy body with its mass frame and its pose turned. On 2.7.3 each call becomes an
// acceleration at once, summed as a float, and the step adds the linear sum to gravity (docs/porting/LOG.md, "Forces
// and torques"); the layer gives the velocities of k0-k5 to the bit, k6 parts at step 23 (the local turn of the force),
// k7 at step 7 (the mass frame made at the actor's creation is already off).
#include <cstdio>
#include <cstring>
#include <cmath>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static unsigned B( float f ) { unsigned u; memcpy( &u, &f, 4 ); return u; }
int main()
{
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	if( !Sdk ) { fprintf( stderr, "no sdk\n" ); return 2; }
	Sdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( int k = 0; k < 8; k++ )
	{
		NxSceneDesc SD;
		SD.gravity = NxVec3( 0.0f, -9.81f, 0.0f );
		SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
		SD.maxTimestep = k == 4 ? 1.0f / 120.0f : 1.0f / 60.0f;
		SD.maxIter = 8;
		SD.timeStepMethod = NX_TIMESTEP_FIXED;
		NxScene* Scene = Sdk->createScene( SD );
		NxBoxShapeDesc Box;
		Box.dimensions = NxVec3( 0.5f, 0.7f, 0.3f );
		NxBodyDesc Body;
		Body.mass = k == 7 ? 937.3f : 10.0f;
		Body.massSpaceInertia = k == 7 ? NxVec3( 413.f, 712.f, 977.f ) : NxVec3( 1.3f, 1.7f, 2.1f );
		if( k == 2 || k == 7 )
		{
			NxQuat q; q.fromAngleAxis( 37.0f, NxVec3( 0.3f, 0.8f, -0.5f ) );
			Body.massLocalPose.M.fromQuat( q );
			Body.massLocalPose.t = NxVec3( 0.1f, -0.2f, 0.05f );
		}
		Body.linearDamping = 0.05f;
		Body.angularDamping = 0.05f;
		Body.linearVelocity = NxVec3( 1.1f, -2.3f, 0.7f );
		Body.angularVelocity = k == 7 ? NxVec3( 0.3f, -0.2f, 0.1f ) : NxVec3( 3.0f, 5.0f, 9.0f );
		NxActorDesc AD;
		AD.shapes.pushBack( &Box );
		AD.body = &Body;
		AD.density = 0.0f;
		AD.globalPose.t = NxVec3( 0.3f, 100.0f, -0.7f );
		if( k == 7 )
		{
			NxQuat q; q.fromAngleAxis( 23.0f, NxVec3( -0.2f, 0.4f, 0.9f ) );
			AD.globalPose.M.fromQuat( q );
		}
		NxActor* A = Scene->createActor( AD );
		for( int s = 1; s <= 40; s++ )
		{
			const NxVec3 F( 13.7f, 41.3f, -7.9f ), T( 1.3f, -2.9f, 0.7f );
			switch( k )
			{
			case 0: case 2: case 4: A->addForce( F ); A->addTorque( T ); break;
			case 1: A->addForce( F ); A->addForce( NxVec3( -3.1f, 0.77f, 5.3f ) ); A->addForce( NxVec3( 0.013f, 9.1f, -1.7f ) );
				A->addTorque( T ); A->addTorque( NxVec3( 0.31f, 0.17f, -4.1f ) ); break;
			case 3: A->addForce( F, NX_ACCELERATION ); A->addTorque( T, NX_ACCELERATION ); break;
			case 5: A->addForceAtPos( F, A->getCMassGlobalPosition() + NxVec3( 0.3f, -0.2f, 0.45f ) ); break;
			case 6: A->addLocalForce( F ); A->addLocalTorque( T ); break;
			case 7: A->addForce( F * 90.0f ); A->addTorque( T * 300.0f ); A->addTorque( NxVec3( 77.0f, 13.0f, -41.0f ) ); break;
			}
			Scene->simulate( 1.0f / 60.0f );
			Scene->flushStream();
			Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
			const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity(), P = A->getCMassGlobalPosition();
			printf( "k%d %d v %08x %08x %08x w %08x %08x %08x p %08x %08x %08x\n", k, s, B(V.x), B(V.y), B(V.z),
				B(W.x), B(W.y), B(W.z), B(P.x), B(P.y), B(P.z) );
		}
		Sdk->releaseScene( *Scene );
	}
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
