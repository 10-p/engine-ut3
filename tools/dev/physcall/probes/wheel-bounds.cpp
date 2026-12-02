// A wheel shape's world bounds as the library gives them (NxShape::getWorldBounds), and the actor's: for some radii
// and travels, the wheel at the origin of a body at the origin, its pose turned or not.
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	NxSceneDesc SD; SD.gravity.set( 0, 0, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	NxScene* S = GSdk->createScene( SD );
	const float Radii[] = { 0.2f, 0.4f, 0.2f, 0.54f, 1.0f };
	const float Travels[] = { 0.5f, 0.5f, 1.0f, 0.8f, 0.8f };
	for( int c=0; c<5; c++ )
	{
		for( int Turn=0; Turn<3; Turn++ )
		{
			NxWheelShapeDesc Wh;
			Wh.radius = Radii[c]; Wh.suspensionTravel = Travels[c]; Wh.suspension.spring = 200; Wh.suspension.damper = 20; Wh.inverseWheelMass = 1;
			if( Turn == 1 ) Wh.localPose.M.rotY( 1.5707963f );
			if( Turn == 2 ) Wh.localPose.t.set( 0.5f, 0.3f, -0.2f );
			NxBoxShapeDesc Hull; Hull.dimensions.set( 0.01f, 0.01f, 0.01f ); Hull.localPose.t.set( 0, 5.0f, 0 );
			NxActorDesc D; D.shapes.pushBack( &Hull ); D.shapes.pushBack( &Wh );
			NxBodyDesc Bd; Bd.mass = 1; Bd.massSpaceInertia.set( 1, 1, 1 );
			D.body = &Bd; D.density = 0;
			NxActor* A = S->createActor( D );
			for( NxU32 i=0; i<A->getNbShapes(); i++ )
			{
				NxShape* Sh = A->getShapes()[i];
				if( Sh->getType() != NX_SHAPE_WHEEL ) continue;
				NxBounds3 B; Sh->getWorldBounds( B );
				printf( "r %.2f t %.2f %s: min %.4f %.4f %.4f max %.4f %.4f %.4f\n", Radii[c], Travels[c], Turn == 1 ? "turned" : Turn == 2 ? "moved " : "plain ",
					B.min.x, B.min.y, B.min.z, B.max.x, B.max.y, B.max.z );
			}
			S->releaseActor( *A );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
