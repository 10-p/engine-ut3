// A sleeping body that an awake one touches: is it in the whole step it is woken in? A car (a box on four wheels)
// asleep on the ground, and a box made awake overlapping its roof (0), falling onto it (1), or made overlapping it as the
// car is made and put to sleep in the same frame, as the game makes a vehicle (2); a box asleep on the ground with a
// push kept while it sleeps, touched by an awake box (3). Printed each step: the car's or the box's velocities, the
// wheels' loads and whether it sleeps. On 2.7.3 the woken car's wheels load in the step it is woken, and the kept push
// acts in it; the layer did both a step later (docs/porting/LOG.md, "A body touched awake is in the whole step").
#include <cstdio>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* Sdk;
static void Step( NxScene* S ) { S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true ); }
static NxActor* Car( NxScene* S, NxReal Height )
{
	NxBoxShapeDesc Hull; Hull.dimensions = NxVec3( 1.5f, 0.4f, 0.8f );
	NxWheelShapeDesc W[4];
	NxActorDesc AD; AD.shapes.pushBack( &Hull );
	for( int i=0; i<4; i++ )
	{
		W[i].localPose.t = NxVec3( (i & 1) ? -1.2f : 1.2f, -0.3f, (i & 2) ? -0.7f : 0.7f );
		W[i].radius = 0.35f; W[i].suspensionTravel = 0.4f;
		W[i].suspension.spring = 3000.0f; W[i].suspension.damper = 300.0f;
		W[i].brakeTorque = 100.0f;
		AD.shapes.pushBack( &W[i] );
	}
	NxBodyDesc Body; Body.mass = 100.0f; Body.massSpaceInertia = NxVec3( 30.0f, 60.0f, 40.0f );
	AD.body = &Body; AD.density = 0.0f; AD.globalPose.t = NxVec3( 0.0f, Height, 0.0f );
	return S->createActor( AD );
}
static NxActor* Box( NxScene* S, const NxVec3& At, NxReal Mass )
{
	NxBoxShapeDesc B; B.dimensions = NxVec3( 0.5f, 0.3f, 0.5f );
	NxBodyDesc Body; Body.mass = Mass; Body.massSpaceInertia = NxVec3( 1.0f, 1.0f, 1.0f ) * Mass * 0.2f;
	NxActorDesc AD; AD.shapes.pushBack( &B ); AD.body = &Body; AD.density = 0.0f; AD.globalPose.t = At;
	return S->createActor( AD );
}
static void Print( int Variant, int k, NxActor* A )
{
	const NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
	printf( "wake.touch.%d.%d %.6f %.6f %.6f %.6f %.6f %.6f %d", Variant, k, V.x, V.y, V.z, Wv.x, Wv.y, Wv.z, A->isSleeping() ? 1 : 0 );
	for( NxU32 s=0; s<A->getNbShapes(); s++ )
	{
		NxWheelShape* W = A->getShapes()[s]->isWheel();
		NxWheelContactData C;
		if( W ) printf( " %.4f", W->getContact( C ) ? C.contactForce : 0.0f );
	}
	printf( "\n" );
}
static void Run( int Variant )
{
	NxSceneDesc SD; SD.gravity = NxVec3( 0.0f, -9.81f, 0.0f ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	SD.maxTimestep = 1.0f / 60.0f; SD.maxIter = 8; SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = Sdk->createScene( SD );
	NxPlaneShapeDesc Plane; Plane.normal = NxVec3( 0.0f, 1.0f, 0.0f );
	NxActorDesc PD; PD.shapes.pushBack( &Plane ); S->createActor( PD );
	NxActor* Watched = 0;
	if( Variant <= 1 )
	{
		NxActor* C = Car( S, 0.75f );
		for( int k=0; k<300 && !C->isSleeping(); k++ ) Step( S );
		if( !C->isSleeping() ) { C->putToSleep(); Step( S ); }
		Print( Variant, -1, C );
		Box( S, NxVec3( 0.3f, Variant == 0 ? 1.25f : 1.6f, 0.1f ), 20.0f );
		Watched = C;
	}
	else if( Variant == 2 )
	{
		Box( S, NxVec3( 0.3f, 1.3f, 0.1f ), 20.0f );
		Step( S );
		NxActor* C = Car( S, 0.8f );
		C->putToSleep();
		Watched = C;
	}
	else
	{
		NxActor* B = Box( S, NxVec3( 0.0f, 0.3f, 0.0f ), 10.0f );
		for( int k=0; k<300 && !B->isSleeping(); k++ ) Step( S );
		if( !B->isSleeping() ) { B->putToSleep(); Step( S ); }
		B->addForce( NxVec3( 200.0f, 0.0f, 0.0f ), NX_FORCE, false );
		Box( S, NxVec3( 0.0f, 0.85f, 0.0f ), 5.0f );
		Watched = B;
	}
	for( int k=0; k<8; k++ )
	{
		Step( S );
		Print( Variant, k, Watched );
	}
	Sdk->releaseScene( *S );
}
int main()
{
	Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	for( int v=0; v<4; v++ ) Run( v );
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
