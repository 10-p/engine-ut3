// A body made sunk into the ground (physcall depen), one line per setting: the first steps' speed up and spin, and the
// place after them, by depth and friction, to read where the library puts a contact's point and how deep it takes it.
//   argv[1]: 0 a capsule lying along z (radius 0.1, height 1), 1 a box 1 x 0.2 x 1, 2 a ball of 0.1
//   argv[2]: the ground as physcall's MakeRubGround: 0 a plane, 1 a height field, 2 a triangle mesh, 3 a box
//   argv[3]: iterations (default 8); argv[4]: steps (default 1); argv[5...]: depths instead of the seven given
//   DEPEN_MU in the environment: the friction of the second set (default 0.5)
// Built with physcall's own helpers (its main renamed).
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const int Kind = argc > 1 ? atoi( argv[1] ) : 0;
	const int Ground = argc > 2 ? atoi( argv[2] ) : 0;
	const int Iter = argc > 3 ? atoi( argv[3] ) : 8;
	const int Steps = argc > 4 ? atoi( argv[4] ) : 1;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	float Depths[16] = { 0.03f, 0.06f, 0.1f, 0.15f, 0.2f, 0.3f, 0.4f };
	int NumDepths = 7;
	if( argc > 5 )
	{
		for( NumDepths=0; NumDepths<16 && 5+NumDepths<argc; NumDepths++ )
		{
			Depths[NumDepths] = (float)atof( argv[5 + NumDepths] );
		}
	}
	const float Frictions[] = { 0.0f, getenv( "DEPEN_MU" ) ? (float)atof( getenv( "DEPEN_MU" ) ) : 0.5f };
	for( int f=0; f<2; f++ )
	for( int d=0; d<NumDepths; d++ )
	{
		NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
		MakeRubGround( Scene, Ground, Scene->getMaterialFromIndex( 0 ), Frictions[f] );
		NxBoxShapeDesc Box; Box.dimensions.set( 0.5f, 0.1f, 0.5f );
		NxCapsuleShapeDesc Cap; Cap.radius = 0.1f; Cap.height = 1.0f; Cap.localPose.M.rotX( 1.5707963f );
		NxSphereShapeDesc Ball; Ball.radius = 0.1f;
		NxActorDesc D; D.shapes.pushBack( Kind == 1 ? (NxShapeDesc*)&Box : Kind == 2 ? (NxShapeDesc*)&Ball : (NxShapeDesc*)&Cap );
		NxBodyDesc B; B.mass = 10; B.massSpaceInertia.set( 1, 1, 1 ); B.solverIterationCount = Iter; B.sleepLinearVelocity = B.sleepAngularVelocity = 0;
		D.body = &B; D.density = 0; D.globalPose.t.set( 0, 0.1f - Depths[d], 0 );
		NxActor* A = Scene->createActor( D );
		for( int s=0; s<Steps; s++ )
		{
			A->wakeUp();
			Step( Scene );
		}
		const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity();
		printf( "f%.1f d%.2f  y %8.5f  v %8.5f %8.5f %8.5f  w %8.5f %8.5f %8.5f\n", Frictions[f], Depths[d], A->getGlobalPosition().y - 0.1f, V.x, V.y, V.z, W.x, W.y, W.z );
		GSdk->releaseScene( *Scene );
	}
	return 0;
}
