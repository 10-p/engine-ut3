// islands: a chain of boxes on joints tumbling onto the ground, alone or with other islands in the scene (boxes
// falling far away, a second stack resting there): whether a body's motion depends on islands it never touches.
// PhysX 2.7.3 gives the chain the same motion to the last bit with or without the others (docs/porting/analysis/physx-layer.md).
// Built like physcall (it includes it): tools/dev/physcall/probes/run.sh islands [others].
//   islands <others: 0 none, 1 a box falling far away, 2 a stack of five far away, 3 both> [steps]
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int Others = argc > 1 ? atoi( argv[1] ) : 0;
	const int Steps = argc > 2 ? atoi( argv[2] ) : 120;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	MakeGround( Scene );
	if( Others & 2 )
	{
		for( int i=0; i<5; i++ )
		{
			MakeBody( Scene, NxVec3( 50.0f, 0.5f + 1.0f * i, 0.0f ), 1.0f, NxVec3( 0.17f, 0.17f, 0.17f ) );
		}
	}
	NxActor* Chain[6];
	NxBodyDesc Body;
	Body.angularDamping = 0.05f;
	Body.solverIterationCount = 8;
	for( int i=0; i<6; i++ )
	{
		Chain[i] = MakeBody( Scene, NxVec3( 0.45f * i, 2.0f + 0.3f * i, 0.1f * i ), 1.0f + 0.3f * i, NxVec3( 0.03f, 0.04f, 0.05f ), &Body,
			NxVec3( 0.2f, 0.1f, 0.15f ) );
		Chain[i]->setAngularVelocity( NxVec3( 0.5f * i, 1.0f, -0.3f * i ) );
	}
	for( int i=0; i<5; i++ )
	{
		NxD6JointDesc D;
		D.actor[0] = Chain[i];
		D.actor[1] = Chain[i+1];
		D.localAnchor[0].set( 0.225f, 0.15f, 0.05f );
		D.localAnchor[1].set( -0.225f, -0.15f, -0.05f );
		D.localAxis[0].set( 1.0f, 0.0f, 0.0f );
		D.localNormal[0].set( 0.0f, 1.0f, 0.0f );
		D.localAxis[1].set( 1.0f, 0.0f, 0.0f );
		D.localNormal[1].set( 0.0f, 1.0f, 0.0f );
		D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
		D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LIMITED;
		D.swing1Limit.value = 0.5f;
		D.swing2Limit.value = 0.7f;
		D.twistLimit.low.value = -0.4f;
		D.twistLimit.high.value = 0.4f;
		Scene->createJoint( D );
	}
	if( Others & 1 )
	{
		NxActor* Far = MakeBody( Scene, NxVec3( -80.0f, 200.0f, 30.0f ), 3.0f, NxVec3( 0.5f, 0.5f, 0.5f ) );
		Far->setAngularVelocity( NxVec3( 1.0f, 2.0f, 3.0f ) );
	}
	for( int s=1; s<=Steps; s++ )
	{
		Step( Scene );
		if( s % 10 == 0 )
		{
			printf( "islands %d", s );
			for( int i=0; i<6; i++ )
			{
				const NxVec3 P = Chain[i]->getGlobalPosition();
				printf( " %.6f %.6f %.6f", P.x, P.y, P.z );
			}
			printf( "\n" );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
