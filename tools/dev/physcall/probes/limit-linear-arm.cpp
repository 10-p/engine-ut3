// limit-linear-arm: the linear limit with a spring, its anchor off the body's centre, the body spinning, to the world
// and to another body, one and more iterations: the layer's row differs from 2.7.3's in the first step (not followed).
// Built like physcall (it includes it): tools/dev/physcall/probes/run.sh limit-linear-arm.
#define main physcall_main
#include "../physcall.cpp"
#undef main
static void RunL( const char* Name, NxReal Spin, NxReal Start, bool bPair, NxU32 Iterations )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 0.018333f, 2 );
	NxBodyDesc Body;
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	NxActor* A = MakeBody( Scene, NxVec3( -Start, 0.0f, 0.0f ), 12.8f, NxVec3( 1.0f, 2.0f, 3.0f ), &Body, NxVec3( 0.1f, 0.1f, 0.1f ) );
	NxActor* B = bPair ? MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 30.0f, NxVec3( 3.0f, 2.0f, 4.0f ), &Body, NxVec3( 0.1f, 0.1f, 0.1f ) ) : NULL;
	if( B )
	{
		Scene->setActorPairFlags( *A, *B, NX_IGNORE_PAIR );
	}
	NxD6JointDesc D;
	D.actor[0] = A;
	D.actor[1] = B;
	D.localAnchor[0].set( 0.5f, 0.3f, 0.0f );
	D.localAnchor[1].set( 0.0f, 0.2f, 0.1f );
	D.localAxis[0].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[0].set( 0.0f, 1.0f, 0.0f );
	D.localAxis[1].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[1].set( 0.0f, 1.0f, 0.0f );
	D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LIMITED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
	D.linearLimit.value = 2.0f;
	D.linearLimit.spring = 30.0f;
	D.linearLimit.damping = 6.0f;
	Scene->createJoint( D );
	A->setAngularVelocity( NxVec3( 1.0f, 2.0f, 3.0f ) * Spin );
	for( int s=1; s<=30; s++ )
	{
		Step( Scene, 0.018333f );
		printf( "%s %d", Name, s );
		PrintVec( A->getGlobalPosition() );
		PrintVec( A->getLinearVelocity() );
		PrintVec( A->getAngularVelocity() );
		if( B )
		{
			PrintVec( B->getLinearVelocity() );
			PrintVec( B->getAngularVelocity() );
		}
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	RunL( "world.spin", 2.0f, 3.0f, false, 8 );
	RunL( "world.spin.it1", 2.0f, 3.0f, false, 1 );
	RunL( "pair.spin", 2.0f, 3.0f, true, 8 );
	RunL( "pair.spin.it1", 2.0f, 3.0f, true, 1 );
	RunL( "world.fast", 6.0f, 3.0f, false, 4 );
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
