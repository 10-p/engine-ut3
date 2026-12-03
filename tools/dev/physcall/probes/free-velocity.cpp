// A free box (no contacts) under three gravities and three dampings, turning faster than the largest angular speed;
// each of 40 steps the bits of its linear and angular velocity and of its centre. The free velocity's step of 2.7.3
// (v + h g, then v (1 - h d), then the clamp, each stage rounded once from extended precision) gives these bits to the
// last one; built over the layer (as tools/dev/physcall builds physcall) it prints the same 360 lines.
#include <cstdio>
#include <cstring>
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
	const float G[3] = { -9.81f, -20.8f, -981.0f };
	const float Damp[3][2] = { { 0.0f, 0.0f }, { 0.3f, 0.7f }, { 0.05f, 0.05f } };
	for( int g = 0; g < 3; g++ )
	for( int d = 0; d < 3; d++ )
	{
		NxSceneDesc SD;
		SD.gravity = NxVec3( 0.0f, G[g], 0.0f );
		SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
		SD.maxTimestep = 1.0f / 60.0f;
		SD.maxIter = 8;
		SD.timeStepMethod = NX_TIMESTEP_FIXED;
		NxScene* Scene = Sdk->createScene( SD );
		NxBoxShapeDesc Box;
		Box.dimensions = NxVec3( 0.5f, 0.5f, 0.5f );
		NxBodyDesc Body;
		Body.mass = 10.0f;
		Body.massSpaceInertia = NxVec3( 1.3f, 1.7f, 2.1f );
		Body.linearDamping = Damp[d][0];
		Body.angularDamping = Damp[d][1];
		Body.linearVelocity = NxVec3( 1.1f, -2.3f, 0.7f );
		Body.angularVelocity = NxVec3( 3.0f, 5.0f, 9.0f );
		NxActorDesc AD;
		AD.shapes.pushBack( &Box );
		AD.body = &Body;
		AD.density = 0.0f;
		AD.globalPose.t = NxVec3( 0.3f, 100.0f, -0.7f );
		NxActor* A = Scene->createActor( AD );
		for( int s = 1; s <= 40; s++ )
		{
			Scene->simulate( 1.0f / 60.0f );
			Scene->flushStream();
			Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
			const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity(), P = A->getCMassGlobalPosition();
			printf( "g%d.d%d %d v %08x %08x %08x w %08x %08x %08x p %08x %08x %08x\n", g, d, s, B(V.x), B(V.y), B(V.z),
				B(W.x), B(W.y), B(W.z), B(P.x), B(P.y), B(P.z) );
		}
		Sdk->releaseScene( *Scene );
	}
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
