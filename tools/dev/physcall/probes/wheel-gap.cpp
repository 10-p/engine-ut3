// Whether a wheel's rows stay with the thing it first stood on across a gap: a fixed actor A of two boxes (one under
// the start, z -2..0, one far aside, x 4..6, z -2..8, so that A's bounds cover the whole way), a gap z 0..1 with
// nothing under the wheel, then a free box B (z 1..3, top at 0.1, gravity off). The body on one wheel slides along z
// at a held height and speed, no gravity. argv[1] bits: 1 A free (a big mass) instead of fixed; 2 no aside box (A's
// bounds end at z 0); 4 the gap 0.05 long only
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
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	const float Gap = ( V & 4 ) ? 0.05f : 1.0f;
	NxActor* A;
	{
		NxActorDesc D; NxBodyDesc Bd;
		NxBoxShapeDesc B1; B1.dimensions.set( 1.0f, 0.25f, 1.0f ); B1.localPose.t.set( 0, -0.25f, -1.0f );
		NxBoxShapeDesc B2; B2.dimensions.set( 1.0f, 0.25f, 5.0f ); B2.localPose.t.set( 5.0f, -0.25f, 3.0f );
		D.shapes.pushBack( &B1 );
		if( !( V & 2 ) ) D.shapes.pushBack( &B2 );
		Bd.flags |= NX_BF_DISABLE_GRAVITY; Bd.mass = 1000; Bd.massSpaceInertia.set( 1e5f, 1e5f, 1e5f );
		if( V & 1 ) { D.body = &Bd; D.density = 0; D.dominanceGroup = 15; }
		A = S->createActor( D );
	}
	NxActor* B;
	{
		NxActorDesc D; NxBodyDesc Bd; NxBoxShapeDesc Bx; Bx.dimensions.set( 1.0f, 0.25f, 1.0f );
		D.shapes.pushBack( &Bx ); Bd.flags |= NX_BF_DISABLE_GRAVITY; Bd.mass = 2; Bd.massSpaceInertia.set( 2, 2, 2 );
		D.body = &Bd; D.density = 0; D.dominanceGroup = 15; D.globalPose.t.set( 0, 0.1f - 0.25f, Gap + 1.0f );
		B = S->createActor( D );
	}
	NxActor* W;
	{
		NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, 3.0f, 0 );
		NxWheelShapeDesc Wh;
		Wh.radius = 0.2f; Wh.suspensionTravel = 0.5f; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
		Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
		Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
		NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
		NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8;
		D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
		D.globalPose.t.set( 0, 0.55f, -0.5f );
		W = S->createActor( D );
	}
	for( int s=1; s<=150; s++ )
	{
		W->setLinearVelocity( NxVec3( 0, 0, 2.0f ) );
		W->setAngularVelocity( NxVec3( 0, 0, 0 ) );
		NxVec3 P = W->getGlobalPosition(); P.y = 0.55f; W->setGlobalPosition( P );
		const float Z = P.z;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = W->getShapes()[1]->getType() == NX_SHAPE_WHEEL ? ((NxWheelShape*)W->getShapes()[1])->getContact( C ) : NULL;
		printf( "%3d z=%.3f on %s wheel vy=%.4f A vy=%.4f B vy=%.4f\n", s, Z, !Hit ? "-" : &Hit->getActor() == A ? "A" : &Hit->getActor() == B ? "B" : "?", W->getLinearVelocity().y,
			( V & 1 ) ? A->getLinearVelocity().y : 0.0f, B->getLinearVelocity().y );
		if( Z > Gap + 1.6f ) break;
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
