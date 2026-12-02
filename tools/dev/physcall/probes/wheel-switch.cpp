// A wheel that rolls from one body onto another, without gravity: the body on one wheel (its hull far above) slides
// along z over a first box A (top at 0) and then a second box B (top at 0.1, so the ray meets B once over it). Each
// step: the wheel's body's speed up and along, A's and B's speeds, which shape the wheel stands on.
//   argv[1] bits: 1 A fixed (no body); 2 B fixed; 4 B made before A; 8 the wheel's body made first; 16 B in group 20
//   (the wheel's body 15), A 15; 32 the wheel's body slower (1 instead of 3); 64 the wheel's body put back at its
//   height every step; 128 gravity (the boxes' off, the wheel's body held); 256 both boxes held still every step;
//   512 A and B do not collide; 1024 a third box behind A; 2048 also A's spin and the wheel's contact point
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;

static NxActor* MakeBox( NxScene* S, float Z0, float Z1, float Top, bool bFixed, float Mass, int Group )
{
	NxActorDesc D; NxBodyDesc B; NxBoxShapeDesc Bx;
	Bx.dimensions.set( 1.0f, 0.25f, 0.5f * ( Z1 - Z0 ) );
	D.shapes.pushBack( &Bx );
	B.flags |= NX_BF_DISABLE_GRAVITY;
	B.mass = Mass; B.massSpaceInertia.set( Mass, Mass, Mass ); B.angularDamping = 0; B.linearDamping = 0; B.solverIterationCount = 8;
	if( !bFixed ) { D.body = &B; D.density = 0; }
	D.dominanceGroup = bFixed ? 0 : Group;
	D.globalPose.t.set( 0, Top - 0.25f, 0.5f * ( Z0 + Z1 ) );
	return S->createActor( D );
}

int main( int argc, char** argv )
{
	const int V = argc > 1 ? atoi( argv[1] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, ( V & 128 ) ? -20.8f : 0.0f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	NxActor* A = NULL; NxActor* B = NULL; NxActor* W = NULL;
	for( int Made=0; Made<3; Made++ )
	{
		const int Order[2][3] = { { 0, 1, 2 }, { 1, 0, 2 } };
		int Which = Order[( V & 4 ) ? 1 : 0][Made];
		if( V & 8 ) Which = Made == 0 ? 2 : Order[( V & 4 ) ? 1 : 0][Made - 1];
		if( Which == 0 ) A = MakeBox( S, -2.0f, 0.0f, 0.0f, ( V & 1 ) != 0, 26.0f, 15 );
		else if( Which == 1 ) B = MakeBox( S, 0.0f, 2.0f, 0.1f, ( V & 2 ) != 0, 2.0f, ( V & 16 ) ? 20 : 15 );
		else
		{
			NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 2.0f, 0 );
			NxWheelShapeDesc Wh;
			Wh.radius = 0.2f; Wh.suspensionTravel = 0.5f; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
			Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
			Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
			Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
			Wh.localPose.M.rotY( 1.5707963f );
			NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
			NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8;
			D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
			D.globalPose.t.set( 0, 0.45f, -0.6f );
			W = S->createActor( D );
		}
	}
	if( V & 512 ) S->setActorPairFlags( *A, *B, NX_IGNORE_PAIR );
	if( V & 1024 ) { NxActor* C = MakeBox( S, -4.0f, -2.0f, 0.0f, false, 2.0f, 15 ); (void)C; }
	const float Speed = ( V & 32 ) ? 1.0f : 3.0f;
	for( int s=1; s<=24; s++ )
	{
		// (the wheel's body held at its height and speed: only the rows' effect on the boxes is wanted)
		if( V & 256 ) { if( !( V & 1 ) ) { A->setLinearVelocity( NxVec3( 0, 0, 0 ) ); A->setAngularVelocity( NxVec3( 0, 0, 0 ) ); } if( !( V & 2 ) ) { B->setLinearVelocity( NxVec3( 0, 0, 0 ) ); B->setAngularVelocity( NxVec3( 0, 0, 0 ) ); } }
		W->setLinearVelocity( NxVec3( 0, 0, Speed ) );
		W->setAngularVelocity( NxVec3( 0, 0, 0 ) );
		if( V & 64 ) { NxVec3 P = W->getGlobalPosition(); P.y = 0.45f; W->setGlobalPosition( P ); }
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = NULL;
		for( NxU32 i=0; i<W->getNbShapes(); i++ ) if( W->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Hit = ((NxWheelShape*)W->getShapes()[i])->getContact( C );
		const NxVec3 Va = ( V & 1 ) ? NxVec3( 0, 0, 0 ) : A->getLinearVelocity(), Vb = ( V & 2 ) ? NxVec3( 0, 0, 0 ) : B->getLinearVelocity();
		// (what a ray down the wheel's travel and radius meets of each box now)
		float DistA = -1.0f, DistB = -1.0f;
		{
			const NxVec3 From = W->getGlobalPosition();
			NxRay Ray( From, NxVec3( 0, -1, 0 ) ); NxRaycastHit RH;
			if( A->getShapes()[0]->raycast( Ray, 0.7f, NX_RAYCAST_DISTANCE, RH, false ) ) DistA = RH.distance;
			if( B->getShapes()[0]->raycast( Ray, 0.7f, NX_RAYCAST_DISTANCE, RH, false ) ) DistB = RH.distance;
		}
		NxBounds3 BW, BA; W->getShapes()[1]->getWorldBounds( BW ); A->getShapes()[0]->getWorldBounds( BA );
		if( V & 2048 ) { const NxVec3 Wa = A->getAngularVelocity(); printf( "   [wA %.4f %.4f %.4f pos %.4f pt %.4f %.4f %.4f]", Wa.x, Wa.y, Wa.z, Hit ? C.contactPosition : 0.0f, C.contactPoint.x, C.contactPoint.y, C.contactPoint.z ); }
		printf( "%2d z=%.3f wheel vy=%.4f vz=%.4f | A vy=%.4f vz=%.4f | B vy=%.4f vz=%.4f | on %s f=%.2f | ray A %.3f B %.3f | A top %.3f front %.3f wheel low %.3f\n", s, W->getGlobalPosition().z, W->getLinearVelocity().y, W->getLinearVelocity().z,
			Va.y, Va.z, Vb.y, Vb.z, !Hit ? "-" : &Hit->getActor() == A ? "A" : &Hit->getActor() == B ? "B" : "?", Hit ? C.contactForce : 0.0f, DistA, DistB, BA.max.y, BA.max.z, BW.min.y );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
