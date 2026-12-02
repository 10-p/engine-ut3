// joint-order: the order the 2.7.3 library solves the joints of an island in. Bodies P, Q, R and S made in a given
// order, a chain S-P-R-Q on three point joints made in another, every body moved off its joints, no gravity, one
// iteration: the bodies are taken in the order they were made, each body's joints the newest first, a joint solved
// where it is first met. Built like physcall (it includes it): tools/dev/physcall/probes/run.sh joint-order
// <joints made, e.g. 012> <actors swapped, e.g. 000> <bodies made, e.g. 0123> [...].
#define main physcall_main
#include "../physcall.cpp"
#undef main

static void PrintBody( NxActor* A )
{
	const NxVec3 P = A->getGlobalPosition(), V = A->getLinearVelocity(), W = A->getAngularVelocity();
	printf( " %.7f %.7f %.7f  %.7f %.7f %.7f  %.7f %.7f %.7f", P.x, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z );
}

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( int a=1; a+2<argc; a+=3 )
	{
		const char* Order = argv[a];
		const char* Swap = argv[a+1];
		const char* Made = argv[a+2];
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), 0.018333f, 2 );
		NxBodyDesc Body;
		Body.solverIterationCount = 1;
		Body.angularDamping = 0.0f;
		Body.linearDamping = 0.0f;
		// along y: S at 0, P at 0.5, R at 1.0, Q at 1.5
		// (the bodies made in the order Made names: 0 P, 1 Q, 2 R, 3 S)
		NxActor* Made4[4] = { 0, 0, 0, 0 };
		for( int k=0; k<4; k++ )
		{
			const int b = Made[k] - '0';
			const NxReal Y[4] = { 0.5f, 1.5f, 1.0f, 0.0f };
			const NxReal M[4] = { 1.0f, 0.5f, 0.2f, 0.3f };
			const NxVec3 I[4] = { NxVec3( 0.02f, 0.03f, 0.04f ), NxVec3( 0.01f, 0.02f, 0.015f ), NxVec3( 0.005f, 0.004f, 0.006f ), NxVec3( 0.006f, 0.005f, 0.004f ) };
			Made4[b] = MakeBody( Scene, NxVec3( 0.0f, Y[b], 0.0f ), M[b], I[b], &Body, NxVec3( 0.1f, 0.1f, 0.1f ) );
		}
		NxActor* P = Made4[0];
		NxActor* Q = Made4[1];
		NxActor* R = Made4[2];
		NxActor* S = Made4[3];
		NxActor* Ends[3][2] = { { S, P }, { P, R }, { R, Q } };
		const NxReal At[3] = { 0.25f, 0.75f, 1.25f };
		for( int k=0; k<3; k++ )
		{
			const int j = Order[k] - '0';
			const bool bSwap = Swap[j] == '1';
			NxD6JointDesc D;
			D.actor[0] = Ends[j][bSwap ? 1 : 0];
			D.actor[1] = Ends[j][bSwap ? 0 : 1];
			D.setGlobalAnchor( NxVec3( 0.0f, At[j], 0.0f ) );
			D.setGlobalAxis( NxVec3( 0.0f, 1.0f, 0.0f ) );
			D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
			D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
			Scene->createJoint( D );
		}
		S->setGlobalPosition( NxVec3( 0.01f, -0.02f, 0.005f ) );
		R->setGlobalPosition( NxVec3( -0.012f, 1.015f, 0.007f ) );
		Q->setGlobalPosition( NxVec3( 0.008f, 1.49f, -0.006f ) );
		for( int s=1; s<=2; s++ )
		{
			Step( Scene, 0.018333f );
			printf( "o%s.s%s.b%s %d", Order, Swap, Made, s );
			PrintBody( P );
			PrintBody( Q );
			PrintBody( R );
			PrintBody( S );
			printf( "\n" );
		}
		GSdk->releaseScene( *Scene );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
