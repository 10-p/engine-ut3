// physcall pair's bodies with their wheels taken off (each body sliding on its box): whether the blow between two
// of the game's kinds follows the library without the wheels' rows. Every fifth step after the push: as pair prints.
//   argv[1], argv[2]: the kinds as physcall's EPairKind (0 car, 1 heavy, 2 hover, 3 board, 4 debris, 5 gib, 6 kactor,
//   7 ragdoll body); argv[3]: the first's speed (default 20); argv[4]: 1 keep the wheels
// Built with physcall's own helpers (its main renamed).
#define main physcall_main
#include "../physcall.cpp"
#undef main

static void TakeWheelsOff( NxActor* A )
{
	for( NxU32 i=A->getNbShapes(); i-- > 0; )
	{
		if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL )
		{
			A->releaseShape( *A->getShapes()[i] );
		}
	}
}

int main( int argc, char** argv )
{
	const EPairKind KindA = (EPairKind)( argc > 1 ? atoi( argv[1] ) : 2 ), KindB = (EPairKind)( argc > 2 ? atoi( argv[2] ) : 0 );
	const NxReal SpeedA = argc > 3 ? (NxReal)atof( argv[3] ) : 20.0f;
	const bool bKeep = argc > 4 && atoi( argv[4] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxReal HalfA, HalfB, FrontA, BackA, FrontB, BackB;
	NxActor* B = MakePairBody( Scene, KindB, 0.0f, HalfB, FrontB, BackB );
	NxActor* A = MakePairBody( Scene, KindA, 0.0f, HalfA, FrontA, BackA );
	if( !bKeep )
	{
		TakeWheelsOff( A );
		TakeWheelsOff( B );
	}
	A->setGlobalPosition( A->getGlobalPosition() - NxVec3( 0.0f, 0.0f, HalfA + HalfB + 2.0f ) );
	for( int s=1; s<=150; s++ )
	{
		A->wakeUp();
		B->wakeUp();
		if( s == 60 )
		{
			A->setLinearVelocity( A->getLinearVelocity() + NxVec3( 0.0f, 0.0f, SpeedA ) );
		}
		Step( Scene, StepLength );
		if( s >= 60 && s % 5 == 0 )
		{
			const NxVec3 PA = A->getGlobalPosition(), PB = B->getGlobalPosition();
			printf( "%d %.4f %.4f %.4f %.4f %.4f %.4f\n", s, PA.z, A->getLinearVelocity().z, PB.z, B->getLinearVelocity().z,
				B->getLinearVelocity().y, B->getAngularVelocity().magnitude() );
		}
	}
	return 0;
}
