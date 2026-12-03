// joint-contact: a box resting on the ground held by a joint to the world whose anchor pulls it down into the
// ground (or up, or aside), one step at a time: the speed and spin the box is left with show how the joint's rows
// and the contacts' are solved together, before the positions move and after.
//   joint-contact <joint: 0 spherical, 1 six-axis locked, 2 six-axis soft linear limit> <pull: y offset of the world anchor>
//                 <iters> <steps> [aside x offset] [second body: 0 none, 1 a box on top] [ground: 1, 0 none]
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
	int a = 1;
	const int Kind = argc > a ? atoi( argv[a] ) : 0; a++;
	const float Pull = argc > a ? atof( argv[a] ) : -0.05f; a++;
	const int Iters = argc > a ? atoi( argv[a] ) : 1; a++;
	const int Steps = argc > a ? atoi( argv[a] ) : 4; a++;
	const float Aside = argc > a ? atof( argv[a] ) : 0.0f; a++;
	const int Top = argc > a ? atoi( argv[a] ) : 0; a++;
	const int Ground = argc > a ? atoi( argv[a] ) : 1; a++;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -9.81f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	if( Ground ) { NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 0.5f, 0.25f, 0.5f );
	NxBodyDesc B; B.mass = 1.0f; B.massSpaceInertia.set( 0.1f, 0.15f, 0.1f ); B.solverIterationCount = Iters;
	B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	NxActorDesc D; D.shapes.pushBack( &Box ); D.body = &B; D.density = 0; D.globalPose.t.set( 0, 0.25f, 0 );
	NxActor* A = S->createActor( D );
	NxActor* T = 0;
	if( Top )
	{
		NxActorDesc D2; D2.shapes.pushBack( &Box ); D2.body = &B; D2.density = 0; D2.globalPose.t.set( 0.1f, 0.75f, 0 );
		T = S->createActor( D2 );
	}
	const NxVec3 Corner( 0.5f, 0.25f, 0.5f );
#ifdef PHYSCALL_REAL
	if( Kind == 0 )
	{
		NxSphericalJointDesc J; J.actor[0] = A; J.actor[1] = 0;
		J.localAnchor[0] = Corner; J.localAnchor[1] = NxVec3( 0.5f + Aside, 0.5f + Pull, 0.5f );
		S->createJoint( J );
	}
	else
#endif
	{
		NxD6JointDesc J; J.actor[0] = A; J.actor[1] = 0;
		J.localAnchor[0] = Corner; J.localAnchor[1] = NxVec3( 0.5f + Aside, 0.5f + Pull, 0.5f );
		J.xMotion = J.yMotion = J.zMotion = Kind == 2 ? NX_D6JOINT_MOTION_LIMITED : NX_D6JOINT_MOTION_LOCKED;
		J.swing1Motion = J.swing2Motion = J.twistMotion = NX_D6JOINT_MOTION_FREE;
		J.linearLimit.value = 0.0f; J.linearLimit.spring = 500.0f; J.linearLimit.damping = 5.0f;
		S->createJoint( J );
	}
	for( int s=1; s<=Steps; s++ )
	{
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 P = A->getGlobalPosition(), V = A->getLinearVelocity(), W = A->getAngularVelocity();
		printf( "%3d p %.6f %.6f %.6f v %.6f %.6f %.6f w %.6f %.6f %.6f", s, P.x, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z );
		if( T ) printf( " | top %.6f %.6f", T->getGlobalPosition().y, T->getLinearVelocity().y );
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
