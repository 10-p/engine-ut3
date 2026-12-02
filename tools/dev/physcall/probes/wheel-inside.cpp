// A wheel whose ray starts a little inside a box's top face (the wheel's middle Depth below it; less than nothing: above
// it), over a ground plane 1 below the box's top: what the wheel stands on after one step (1 the box, 2 the ground) and
// at what contact position. On 2.7.3 a ray that starts inside the box does not meet it.
//   argv: depth...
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
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( int a=1; a<argc; a++ )
	{
		const float Depth = atof( argv[a] );
		NxSceneDesc SD;
		SD.gravity.set( 0, 0, 0 );
		SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
		NxScene* S = GSdk->createScene( SD );
		NxActor* Ground;
		NxActor* Block;
		{
			NxPlaneShapeDesc P;
			P.normal.set( 0, 1, 0 );
			P.d = -1.0f;
			NxActorDesc D;
			D.shapes.pushBack( &P );
			Ground = S->createActor( D );
		}
		{
			NxBoxShapeDesc B;
			B.dimensions.set( 1.0f, 0.25f, 1.0f );
			NxActorDesc D;
			D.shapes.pushBack( &B );
			D.globalPose.t.set( 0.0f, 0.6f - 0.25f, 0.0f );
			Block = S->createActor( D );
		}
		NxBoxShapeDesc Hull;
		Hull.dimensions.set( 0.2f, 0.05f, 0.2f );
		Hull.localPose.t.set( 0.0f, 3.0f, 0.0f );
		NxWheelShapeDesc W;
		W.radius = 0.4f;
		W.suspensionTravel = 1.0f;
		W.suspension.spring = 100.0f;
		W.suspension.damper = 10.0f;
		W.wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		NxActorDesc D;
		D.shapes.pushBack( &Hull );
		D.shapes.pushBack( &W );
		NxBodyDesc Body;
		Body.mass = 1.0f;
		Body.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
		D.body = &Body;
		D.density = 0.0f;
		D.globalPose.t.set( 0.0f, 0.6f - Depth, 0.0f );
		NxActor* A = S->createActor( D );
		NxWheelShape* Wh = 0;
		for( NxU32 i=0; i<A->getNbShapes(); i++ )
		{
			if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL )
			{
				Wh = (NxWheelShape*)A->getShapes()[i];
			}
		}
		S->simulate( 1.0f / 60.0f );
		S->flushStream();
		S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C;
		C.contactPosition = 0.0f;
		NxShape* H = Wh->getContact( C );
		printf( "depth %.7f on %d position %.6f\n", Depth, H ? ( &H->getActor() == Block ? 1 : 2 ) : 0, H ? C.contactPosition : 0.0f );
		GSdk->releaseScene( *S );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
