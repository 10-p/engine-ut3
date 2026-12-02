// Whether a wheel stands on a fixed thing: a body on one wheel 0.45 above the top of a fixed box (or plane), no
// gravity; its speed up after each of three steps. argv: <box half size> <hull height above the body> <kind>
//   kind 0 box, 1 plane, 2 box with the hull's collision off, 3 dynamic box of mass 1e6, 4 box and the body made
//   first, 5 a fixed box and a plane far below (y -50), 6 a fixed box in group 15, 7 a fixed box in group 16,
//   8 a fixed box in group 14
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;

int main( int argc, char** argv )
{
	const float Half = argc > 1 ? atof( argv[1] ) : 1.0f;
	const float HullY = argc > 2 ? atof( argv[2] ) : 2.0f;
	const int Kind = argc > 3 ? atoi( argv[3] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	NxActor* W = NULL;
	for( int Made=0; Made<2; Made++ )
	{
		if( ( Made == 0 ) != ( Kind == 4 ) )
		{
			NxActorDesc D;
			NxBoxShapeDesc Bx; Bx.dimensions.set( Half, 0.25f, Half );
			NxPlaneShapeDesc Pl; Pl.normal.set( 0, 1, 0 ); Pl.d = 0;
			NxBodyDesc B; B.mass = 1e6f; B.massSpaceInertia.set( 1e6f, 1e6f, 1e6f );
			if( Kind == 1 ) D.shapes.pushBack( &Pl ); else D.shapes.pushBack( &Bx );
			if( Kind == 3 ) { D.body = &B; D.density = 0; }
			if( Kind != 1 ) D.globalPose.t.set( 0, -0.25f, 0 );
			if( Kind >= 6 ) D.dominanceGroup = Kind == 6 ? 15 : Kind == 7 ? 16 : 14;
			S->createActor( D );
			if( Kind == 5 )
			{
				NxPlaneShapeDesc P2; P2.normal.set( 0, 1, 0 ); P2.d = -50;
				NxActorDesc D2; D2.shapes.pushBack( &P2 ); S->createActor( D2 );
			}
		}
		else
		{
			NxBoxShapeDesc Hull; Hull.dimensions.set( 0.3f, 0.05f, 0.3f ); Hull.localPose.t.set( 0, HullY, 0 );
			if( Kind == 2 ) Hull.shapeFlags |= NX_SF_DISABLE_COLLISION;
			NxWheelShapeDesc Wh;
			Wh.radius = 0.2f; Wh.suspensionTravel = 0.5f; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
			Wh.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
			Wh.lateralTireForceFunction.extremumValue = Wh.lateralTireForceFunction.asymptoteValue = 0.7f; Wh.lateralTireForceFunction.stiffnessFactor = 2000;
			Wh.longitudalTireForceFunction.extremumValue = Wh.longitudalTireForceFunction.asymptoteValue = 0.7f; Wh.longitudalTireForceFunction.stiffnessFactor = 2000;
			Wh.localPose.M.rotY( 1.5707963f );
			NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
			NxBodyDesc Bd; Bd.mass = 2; Bd.massSpaceInertia.set( 0.3f, 0.3f, 0.3f ); Bd.angularDamping = 0; Bd.linearDamping = 0; Bd.solverIterationCount = 8;
			D.body = &Bd; D.density = 0; D.dominanceGroup = 15;
			D.globalPose.t.set( 0, 0.45f, 0 );
			W = S->createActor( D );
		}
	}
	printf( "half %.2f hull %.2f kind %d:", Half, HullY, Kind );
	for( int s=1; s<=3; s++ )
	{
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		printf( " %.4f", W->getLinearVelocity().y );
	}
	printf( "\n" );
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
