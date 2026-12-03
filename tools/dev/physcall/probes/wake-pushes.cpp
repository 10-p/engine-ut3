// A box asleep in the air (or awake and then put to sleep) given a push that is not to wake it, then woken in the same
// frame, a frame or three later; each variant's velocities for three steps after the wake. On 2.7.3 every push waits:
// a force, a torque, an acceleration, a force at a point (0, 2-5, 9, 12, 13) given while the body sleeps, or before it
// was put to sleep, acts in its first step awake, three pushes in three sleeping frames all at once (9); an impulse or a
// change of speed given asleep (6, 15-17) is added in that step too, one given awake before putToSleep (14) is gone with
// the speed. The engine's custom gravity, given while a vehicle is seen awake, so lifts a Darkwalker put to sleep in the
// same frame when it is woken 27 frames later (docs/porting/LOG.md, "Pushes kept while a body sleeps").
#include <cstdio>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* Sdk;
static void Run( int Variant )
{
	NxSceneDesc SD; SD.gravity = NxVec3( 0.0f, -9.81f, 0.0f ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	SD.maxTimestep = 1.0f / 60.0f; SD.maxIter = 2; SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = Sdk->createScene( SD );
	NxBoxShapeDesc Box; Box.dimensions = NxVec3( 0.5f, 0.5f, 0.5f );
	NxBodyDesc Body; Body.mass = 10.0f; Body.massSpaceInertia = NxVec3( 1.0f, 1.0f, 1.0f );
	NxActorDesc AD; AD.shapes.pushBack( &Box ); AD.body = &Body; AD.density = 0.0f; AD.globalPose.t = NxVec3( 0, 10, 0 );
	NxActor* A = S->createActor( AD );
	A->putToSleep();
	S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
	const NxVec3 F( 100.0f, 0.0f, 0.0f );
	switch( Variant )
	{
	case 0: A->addForce( F, NX_FORCE, false ); A->wakeUp(); break;
	case 1: A->wakeUp(); A->addForce( F, NX_FORCE, false ); break;
	case 2: A->addForce( F, NX_FORCE, false ); break;
	case 3: A->addTorque( F, NX_FORCE, false ); A->wakeUp(); break;
	case 4: A->addForce( F, NX_ACCELERATION, false ); A->wakeUp(); break;
	case 5: A->addForceAtPos( F, NxVec3( 0.0f, 10.5f, 0.0f ), NX_FORCE, false ); A->wakeUp(); break;
	case 6: A->addForce( F, NX_IMPULSE, false ); A->wakeUp(); break;
	case 7: A->addForce( F, NX_FORCE, false ); A->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) ); break;
	case 8: A->addForce( F, NX_FORCE, false ); A->addForce( NxVec3( 0.0f, 0.0f, 50.0f ), NX_FORCE, true ); break;
	case 9:
		for( int k = 0; k < 3; k++ ) { A->addForce( F, NX_FORCE, false ); S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true ); }
		A->wakeUp(); break;
	case 10: printf( "v10 asleep before wake %d\n", A->isSleeping() ? 1 : 0 ); A->wakeUp(); printf( "v10 asleep after wake %d\n", A->isSleeping() ? 1 : 0 ); A->addForce( F, NX_FORCE, false ); break;
	case 11: A->wakeUp(); S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		A->putToSleep(); printf( "v11 asleep after putToSleep %d\n", A->isSleeping() ? 1 : 0 ); A->addForce( F, NX_FORCE, false ); A->wakeUp(); break;
	case 12: case 13: case 14:
		A->wakeUp(); S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( Variant == 14 ) A->addForce( F, NX_IMPULSE, false ); else A->addForce( F, NX_FORCE, Variant == 13 );
		A->putToSleep();
		for( int k = 0; k < 3; k++ ) { S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true ); printf( "v%d sleep %d %d v %.6f %.6f\n", Variant, k, A->isSleeping() ? 1 : 0, A->getLinearVelocity().x, A->getLinearVelocity().y ); }
		A->wakeUp(); break;
	case 15: case 16: case 17:
		if( Variant == 15 ) A->addForce( F, NX_IMPULSE, false ); else if( Variant == 16 ) A->addForce( F, NX_VELOCITY_CHANGE, false ); else A->addTorque( F, NX_IMPULSE, false );
		printf( "v%d now %d v %.6f w %.6f\n", Variant, A->isSleeping() ? 1 : 0, A->getLinearVelocity().x, A->getAngularVelocity().x );
		S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		printf( "v%d slept %d v %.6f w %.6f\n", Variant, A->isSleeping() ? 1 : 0, A->getLinearVelocity().x, A->getAngularVelocity().x );
		A->wakeUp(); break;
	}
	for( int s = 1; s <= 3; s++ )
	{
		if( Variant == 2 && s == 2 ) A->wakeUp();
		S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity();
		printf( "v%d %d %d v %.6f %.6f %.6f w %.6f %.6f %.6f\n", Variant, s, A->isSleeping() ? 1 : 0, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	Sdk->releaseScene( *S );
}
int main()
{
	Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	if( !Sdk ) return 2;
	for( int v = 0; v <= 17; v++ ) Run( v );
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
