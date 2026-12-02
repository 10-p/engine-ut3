// physcall reach at any gap: a light box (or ball) put that far above (or, negative, in) a plane or a terrain's
// height field and pressed down hard for one step; its height and speed each step (RunReach's own print).
//   argv[1]: 1 the terrain (1); argv[2]: 1 a ball (0); argv[3...]: the gaps
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const bool bTerrain = argc > 1 ? atoi( argv[1] ) != 0 : true, bBall = argc > 2 && atoi( argv[2] ) != 0;
	for( int i=3; i<argc; i++ )
	{
		char Name[64];
		snprintf( Name, sizeof(Name), "gap%s", argv[i] );
		RunReach( Name, bTerrain, bBall, (NxReal)atof( argv[i] ) );
	}
	return 0;
}
