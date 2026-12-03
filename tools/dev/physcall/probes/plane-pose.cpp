// A plane of each normal (argv: nx ny nz triples, else the list below; PLANEQ_D its d) with a box sunk 0.01 into it for
// one step. Under gdb, the plane-box generator's third argument is the plane's pose as the library makes it (the frame
// the layer's NpPlanePose27 gives); the line printed is getGlobalPose, which 2.7.3 answers with no turn for a plane.
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	static const float List[][3] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}, {0.6f,0.8f,0}, {0,0.6f,0.8f},
		{0.8f,0,0.6f}, {-0.6f,0.8f,0}, {0.48f,0.6f,0.64f}, {0.1f,0.99f,0.05f}, {0.3f,-0.9f,0.3f}, {0,0.8f,-0.6f}, {-0.6f,0,0.8f},
		{0.6f,0,-0.8f}, {0.01f,1,0}, {0,1,0.01f}, {0.707106781f,0.707106781f,0} };
	int Count = (int)( sizeof( List ) / sizeof( List[0] ) );
	if( argc >= 4 ) Count = ( argc - 1 ) / 3;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( int i=0; i<Count; i++ )
	{
		NxVec3 N = argc >= 4 ? NxVec3( (NxReal)atof( argv[1+3*i] ), (NxReal)atof( argv[2+3*i] ), (NxReal)atof( argv[3+3*i] ) ) : NxVec3( List[i][0], List[i][1], List[i][2] );
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		NxPlaneShapeDesc Plane;
		Plane.normal = N;
		Plane.d = getenv( "PLANEQ_D" ) ? (NxReal)atof( getenv( "PLANEQ_D" ) ) : 0.0f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		NxActor* Ground = Scene->createActor( Desc );
		NxVec3 U = N;
		U.normalize();
		MakeBody( Scene, U * ( 0.49f + Plane.d ), 1.0f, NxVec3( 1.0f, 1.0f, 1.0f ) );
		Step( Scene );
		const NxMat34 M = Ground->getShapes()[0]->getGlobalPose();
		printf( "PQ %d n %.9g %.9g %.9g c0 %.9g %.9g %.9g c1 %.9g %.9g %.9g c2 %.9g %.9g %.9g t %.9g %.9g %.9g\n", i, N.x, N.y, N.z,
			M.M.getColumn( 0 ).x, M.M.getColumn( 0 ).y, M.M.getColumn( 0 ).z, M.M.getColumn( 1 ).x, M.M.getColumn( 1 ).y, M.M.getColumn( 1 ).z,
			M.M.getColumn( 2 ).x, M.M.getColumn( 2 ).y, M.M.getColumn( 2 ).z, M.t.x, M.t.y, M.t.z );
		fflush( stdout );
		GSdk->releaseScene( *Scene );
	}
	return 0;
}
