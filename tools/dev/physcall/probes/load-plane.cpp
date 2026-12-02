// A light slab on the ground plane pushed down by a force at a point each step (as physcall wheelon's slab under its
// wheel): its height and vertical speed each step.
//   argv[1]: the force (default 50); argv[2]: the slab's mass (default 0.5); argv[3]: where along x it pushes (0);
//   argv[4]: 1 the force as a box resting on the slab instead, of that weight
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const NxReal Force = argc > 1 ? (NxReal)atof( argv[1] ) : 50.0f, Mass = argc > 2 ? (NxReal)atof( argv[2] ) : 0.5f;
	const NxReal At = argc > 3 ? (NxReal)atof( argv[3] ) : 0.0f;
	const bool bBox = argc > 4 && atoi( argv[4] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxBodyDesc SlabBody;
	SlabBody.angularDamping = 0.0f;
	SlabBody.solverIterationCount = 8;
	NxActor* Slab = MakeBody( Scene, NxVec3( 0.0f, 0.2f, 0.0f ), Mass, NxVec3( 1.0f, 1.0f, 1.0f ) * Mass, &SlabBody, NxVec3( 3.0f, 0.2f, 3.0f ), 15 );
	if( bBox )
	{
		NxBodyDesc TopBody;
		TopBody.solverIterationCount = 8;
		MakeBody( Scene, NxVec3( At, 0.5f, 0.0f ), Force / 20.8f, NxVec3( 1.0f, 1.0f, 1.0f ) * ( Force / 20.8f ), &TopBody, NxVec3( 0.3f, 0.1f, 0.3f ), 15 );
	}
	for( int s=1; s<=40; s++ )
	{
		if( !bBox )
		{
			Slab->addForceAtPos( NxVec3( 0.0f, -Force, 0.0f ), NxVec3( At, 0.4f, 0.0f ) );
		}
		Step( Scene, StepLength );
		if( s <= 8 || s % 8 == 0 )
		{
			printf( "%d %.5f %.4f\n", s, Slab->getGlobalPosition().y, Slab->getLinearVelocity().y );
		}
	}
	return 0;
}
