// Which body a wheel's rows act on: a body on one wheel slides along z (no gravity, its speed held) from over a
// first box A (z -2..0, top at 0) onto a second box B (z 0..2, top at 0.1, gravity off). The first step at which B
// takes a push tells where the wheel's pair with A ended. argv: <radius> <travel> <speed> <bits>
//   bits: 1 A free (mass 26, group 15) instead of fixed in group 0; 2 B made before A; 4 the wheel's body made first;
//   8 the wheel turned 90 degrees about its suspension; 16 the wheel's body starts over B with A beside it;
//   32 A beside the way (x 1.2..3.2, z -2..6, never under the ray), B ahead (z 2..4), the body from z 0
//   64 every step printed; 128 the wheel's body low enough for B to be inside the wheel's radius (its stop)
//   argv[5]: the hull's half size (its bounds are the body's); argv[6]: where along z the body starts
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;

static NxActor* MakeBox( NxScene* S, float Z0, float Z1, float Top, bool bFixed, float Mass, int Group, float X = 0.0f )
{
	NxActorDesc D; NxBodyDesc B; NxBoxShapeDesc Bx;
	Bx.dimensions.set( 1.0f, 0.25f, 0.5f * ( Z1 - Z0 ) );
	D.shapes.pushBack( &Bx );
	B.flags |= NX_BF_DISABLE_GRAVITY;
	B.mass = Mass; B.massSpaceInertia.set( Mass, Mass, Mass ); B.angularDamping = 0; B.linearDamping = 0; B.solverIterationCount = 8;
	if( !bFixed ) { D.body = &B; D.density = 0; }
	D.dominanceGroup = bFixed ? 0 : Group;
	D.globalPose.t.set( X, Top - 0.25f, 0.5f * ( Z0 + Z1 ) );
	return S->createActor( D );
}

int main( int argc, char** argv )
{
	const float Radius = argc > 1 ? atof( argv[1] ) : 0.2f;
	const float Travel = argc > 2 ? atof( argv[2] ) : 0.5f;
	const float Speed = argc > 3 ? atof( argv[3] ) : 0.5f;
	const int V = argc > 4 ? atoi( argv[4] ) : 0;
	const float HullHalf = argc > 5 ? atof( argv[5] ) : 0.3f;
	const float StartZ = argc > 6 ? atof( argv[6] ) : -0.6f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	NxActor* A = NULL; NxActor* B = NULL; NxActor* W = NULL;
	const float Height = ( V & 128 ) ? 0.1f + Radius - 0.05f : 0.1f + Travel + Radius - 0.25f;
	int Order[3] = { 0, 1, 2 };
	if( V & 2 ) { Order[0] = 1; Order[1] = 0; }
	if( V & 4 ) { const int a = Order[0], b = Order[1]; Order[0] = 2; Order[1] = a; Order[2] = b; }
	for( int Made=0; Made<3; Made++ )
	{
		if( Order[Made] == 0 ) A = ( V & 32 ) ? MakeBox( S, -2.0f, 6.0f, 0.0f, !( V & 1 ), 26.0f, 15, 2.2f ) : MakeBox( S, -2.0f, 0.0f, 0.0f, !( V & 1 ), 26.0f, 15 );
		else if( Order[Made] == 1 ) B = ( V & 32 ) ? MakeBox( S, 2.0f, 4.0f, 0.1f, false, 2.0f, 15 ) : MakeBox( S, 0.0f, 2.0f, 0.1f, false, 2.0f, 15 );
		else
		{
			NxBoxShapeDesc Hull; Hull.dimensions.set( HullHalf, 0.05f, HullHalf ); Hull.localPose.t.set( 0, 3.0f, 0 );
			NxWheelShapeDesc Wh;
			Wh.radius = Radius; Wh.suspensionTravel = Travel; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
			Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
			Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
			Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
			if( V & 8 ) Wh.localPose.M.rotY( 1.5707963f );
			NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
			NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8;
			D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
			D.globalPose.t.set( 0, Height, ( V & 32 ) ? 0.0f : ( V & 16 ) ? 0.3f : StartZ );
			W = S->createActor( D );
		}
	}
	printf( "radius %.2f travel %.2f speed %.2f bits %d height %.3f\n", Radius, Travel, Speed, V, Height );
	float LastBvy = 0.0f;
	for( int s=1; s<=1000; s++ )
	{
		W->setLinearVelocity( NxVec3( 0, 0, Speed ) );
		W->setAngularVelocity( NxVec3( 0, 0, 0 ) );
		NxVec3 P = W->getGlobalPosition(); P.y = Height; W->setGlobalPosition( P );
		const float Z = P.z;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; NxShape* Hit = NULL;
		for( NxU32 i=0; i<W->getNbShapes(); i++ ) if( W->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Hit = ((NxWheelShape*)W->getShapes()[i])->getContact( C );
		const float Bvy = B->getLinearVelocity().y;
		const float Avy = ( V & 1 ) ? A->getLinearVelocity().y : 0.0f;
		if( ( V & 64 ) || ( ( V & 16 ) ? s <= 3 || Avy != 0.0f : ( Bvy != LastBvy || s <= 2 ) ) )
		{
			printf( "%3d z=%.4f on %s wheel vy=%.4f A vy=%.5f B vy=%.5f\n", s, Z, !Hit ? "-" : &Hit->getActor() == A ? "A" : &Hit->getActor() == B ? "B" : "?", W->getLinearVelocity().y, Avy, Bvy );
			if( !( V & ( 16 | 64 ) ) && s > 2 ) break;
		}
		LastBvy = Bvy;
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
