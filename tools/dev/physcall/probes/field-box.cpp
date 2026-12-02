// A box (or a hull of its corners) made sunk into physcall's height field, no gravity: the contacts each step (in the
// body's frame, the normal, the separation) and the speed and spin after it.
//   argv[1]: 0 box, 1 hull; argv[2]: depth (0.06); argv[3], argv[4]: x, z of the middle (0, 0); argv[5]: turn about z
//   (degrees); argv[6]: turn about y (degrees); argv[7]: steps (2); argv[8]: mass (10); argv[9]: ground (1 field,
//   0 plane, 3 box, 5 a ridge, 6 a slope: FB_K a unit); argv[10]: half extents x y z as "0.5,0.1,0.5"
//   FB_MU: friction (0.5); FB_DT: the step (1/60); FB_ITER: iterations (8); FB_QUIET: no contacts printed
#define main physcall_main
#include "../physcall.cpp"
#undef main

static int GQuiet = 0;
struct FFieldDump : public NxUserContactReport
{
	NxActor* Watched; int Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		if( GQuiet ) return;
		NxContactStreamIterator It( Pair.stream );
		int Index = 0;
		while( It.goNextPair() )
			while( It.goNextPatch() )
			{
				const NxVec3 N = It.getPatchNormal() * ( Pair.actors[0] == Watched ? 1.0f : -1.0f );
				while( It.goNextPoint() )
				{
					NxVec3 L; Watched->getGlobalPose().multiplyByInverseRT( It.getPoint(), L );
					printf( "  c%d %d %8.4f %8.4f %8.4f  n %7.4f %7.4f %7.4f  sep %8.5f\n", Step, Index++, L.x, L.y, L.z, N.x, N.y, N.z, It.getSeparation() );
				}
			}
	}
};
static FFieldDump GFD;

int main( int argc, char** argv )
{
	const int Kind = argc > 1 ? atoi( argv[1] ) : 0;
	const float Depth = argc > 2 ? (float)atof( argv[2] ) : 0.06f;
	const float X = argc > 3 ? (float)atof( argv[3] ) : 0.0f, Z = argc > 4 ? (float)atof( argv[4] ) : 0.0f;
	const float TurnZ = argc > 5 ? (float)atof( argv[5] ) : 0.0f, TurnY = argc > 6 ? (float)atof( argv[6] ) : 0.0f;
	const int Steps = argc > 7 ? atoi( argv[7] ) : 2;
	const float Mass = argc > 8 ? (float)atof( argv[8] ) : 10.0f;
	const int Ground = argc > 9 ? atoi( argv[9] ) : 1;
	NxVec3 H( 0.5f, 0.1f, 0.5f );
	if( argc > 10 ) sscanf( argv[10], "%f,%f,%f", &H.x, &H.y, &H.z );
	const float Mu = getenv( "FB_MU" ) ? (float)atof( getenv( "FB_MU" ) ) : 0.5f;
	const float Dt = getenv( "FB_DT" ) ? (float)atof( getenv( "FB_DT" ) ) : 1.0f / 60.0f;
	const int Iter = getenv( "FB_ITER" ) ? atoi( getenv( "FB_ITER" ) ) : 8;
	GQuiet = getenv( "FB_QUIET" ) ? 1 : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), Dt, 2 );
	float Top = 0.0f;
	if( Ground >= 5 )
	{
		// (5: a ridge along z at x = 0, falling FB_K a unit to both sides; 6: a slope rising FB_K a unit along x; cells
		// a unit, the field's sample under the origin at height 0 for both)
		MakeRubGround( Scene, 0, Scene->getMaterialFromIndex( 0 ), Mu );
		Scene->releaseActor( *Scene->getActors()[Scene->getNbActors() - 1] );
		const float K = getenv( "FB_K" ) ? (float)atof( getenv( "FB_K" ) ) : 0.2f;
		static NxHeightFieldSample Samples[17 * 17];
		memset( Samples, 0, sizeof(Samples) );
		for( int r=0; r<17; r++ )
			for( int c=0; c<17; c++ )
			{
				const float Hgt = Ground == 5 ? -K * fabsf( (float)( r - 8 ) ) : K * (float)( r - 8 );
				Samples[r * 17 + c].height = (NxI16)floorf( Hgt / 0.01f + 0.5f );
				Samples[r * 17 + c].tessFlag = NX_HF_0TH_VERTEX_SHARED;
			}
		NxHeightFieldDesc FD; FD.nbColumns = 17; FD.nbRows = 17; FD.samples = Samples; FD.sampleStride = sizeof(NxU32);
		FD.flags = NX_HF_NO_BOUNDARY_EDGES;
		NxHeightFieldShapeDesc FS; FS.heightField = GSdk->createHeightField( FD ); FS.heightScale = 0.01f;
		FS.rowScale = 1.0f; FS.columnScale = 1.0f; FS.holeMaterial = 2;
		NxActorDesc GD; GD.shapes.pushBack( &FS ); GD.globalPose.t.set( -8.0f, 0.0f, -8.0f );
		Scene->createActor( GD );
		if( Ground == 6 ) Top = K * X;
	}
	else
	{
		MakeRubGround( Scene, Ground, Scene->getMaterialFromIndex( 0 ), Mu );
	}
	NxActor* GroundActor = Scene->getActors()[Scene->getNbActors() - 1];
	NxBoxShapeDesc Box; Box.dimensions = H;
	NxVec3 P[8];
	for( int i=0; i<8; i++ ) P[i].set( ( i & 1 ) ? H.x : -H.x, ( i & 2 ) ? H.y : -H.y, ( i & 4 ) ? H.z : -H.z );
	NxConvexShapeDesc Hull;
	if( Kind == 1 ) Hull.meshData = CookHull( P, 8 );
	NxActorDesc D; D.shapes.pushBack( Kind == 1 ? (NxShapeDesc*)&Hull : (NxShapeDesc*)&Box );
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set( Mass * 0.1f, Mass * 0.1f, Mass * 0.1f );
	B.solverIterationCount = Iter; B.sleepLinearVelocity = B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0;
	NxMat33 Rz, Ry; Rz.rotZ( TurnZ * NxPi / 180.0f ); Ry.rotY( TurnY * NxPi / 180.0f );
	D.globalPose.M = Ry * Rz;
	D.globalPose.t.set( X, Top + H.y - Depth, Z );
	NxActor* A = Scene->createActor( D );
	GFD.Watched = A;
	Scene->setUserContactReport( &GFD );
	Scene->setActorPairFlags( *A, *GroundActor, NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	for( int s=1; s<=Steps; s++ )
	{
		GFD.Step = s;
		A->wakeUp();
		Step( Scene, Dt );
		const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity();
		printf( "%d y %8.5f v %8.5f %8.5f %8.5f w %8.5f %8.5f %8.5f\n", s, A->getGlobalPosition().y - H.y, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	return 0;
}
