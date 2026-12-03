// edge-wall: a tall box (the Darkwalker's body) leaning on a hull wall (a blocking volume) with one vertical edge: the
// edge's top end Depth into the wall, its bottom end Gap out of it. Two steps without gravity, the body moving into the
// wall: the reported points and the push. args: depth gap [turn about z, degrees] [skin] [speed] [1: a hull] [1: a box wall]
#define main physcall_main
#include "physcall.cpp"
#undef main

struct FEWDump : public NxUserContactReport
{
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		printf( "pair events %u sum %.5f %.5f %.5f\n", InEvents, Pair.sumNormalForce.x, Pair.sumNormalForce.y, Pair.sumNormalForce.z );
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
			while( It.goNextPatch() )
			{
				const NxVec3 N = It.getPatchNormal();
				while( It.goNextPoint() )
				{
					const NxVec3 P = It.getPoint();
					printf( "  pt n %.5f %.5f %.5f p %.5f %.5f %.5f s %.6f\n", N.x, N.y, N.z, P.x, P.y, P.z, It.getSeparation() );
				}
			}
	}
};
static FEWDump GEW;

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	if( argc > 4 ) GSdk->setParameter( NX_SKIN_WIDTH, atof( argv[4] ) );
	const float D = atof( argv[1] ), G = atof( argv[2] ), Phi = ( argc > 3 ? atof( argv[3] ) : 45.0f ) * 3.14159265f / 180.0f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxVec3 Corners[8];
	for( int i=0; i<8; i++ ) Corners[i].set( ( i & 1 ) ? 1.0f : -1.0f, ( i & 2 ) ? 3.0f : -3.0f, ( i & 4 ) ? 6.0f : -6.0f );
	NxConvexMeshDesc CDesc; CDesc.numVertices = 8; CDesc.pointStrideBytes = sizeof(NxVec3); CDesc.points = Corners;
	CDesc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS;
	FMemoryStream CData;
	if( !COOKING(NxCookConvexMesh)( CDesc, CData ) ) { fprintf( stderr, "no hull\n" ); return 2; }
	NxConvexShapeDesc WallHull; WallHull.meshData = GSdk->createConvexMesh( CData );
	NxBoxShapeDesc WallBox; WallBox.dimensions.set( 1.0f, 3.0f, 6.0f );
	NxActorDesc WDesc; WDesc.shapes.pushBack( argc > 7 && atoi( argv[7] ) ? (NxShapeDesc*)&WallBox : (NxShapeDesc*)&WallHull ); WDesc.globalPose.t.set( -1.0f, 0.0f, 8.0f );
	NxActor* Wall = Scene->createActor( WDesc );
	const float H = 0.5f, HZ = 2.675f;
	NxBoxShapeDesc Box; Box.dimensions.set( H, H, HZ );
	NxBodyDesc Body; Body.mass = 80.0f; Body.linearVelocity.set( -atof( argc > 5 ? argv[5] : "0.5" ), 0.0f, 0.0f ); Body.massSpaceInertia.set( 200.0f, 200.0f, 20.0f );
	NxVec3 BC[8];
	for( int i=0; i<8; i++ ) BC[i].set( ( i & 1 ) ? H : -H, ( i & 2 ) ? H : -H, ( i & 4 ) ? HZ : -HZ );
	NxConvexMeshDesc BDesc; BDesc.numVertices = 8; BDesc.pointStrideBytes = sizeof(NxVec3); BDesc.points = BC;
	BDesc.flags = NX_CF_COMPUTE_CONVEX | NX_CF_USE_UNCOMPRESSED_NORMALS;
	FMemoryStream BData;
	NxConvexShapeDesc BodyHull;
	const bool bHullBody = argc > 6 && atoi( argv[6] );
	if( bHullBody ) { COOKING(NxCookConvexMesh)( BDesc, BData ); BodyHull.meshData = GSdk->createConvexMesh( BData ); }
	NxActorDesc Desc; Desc.shapes.pushBack( bHullBody ? (NxShapeDesc*)&BodyHull : (NxShapeDesc*)&Box ); Desc.body = &Body; Desc.density = 0.0f;
	// the leading vertical edge: local x extent of the turned box's corners
	const float Lead = H * ( cosf( Phi ) + sinf( Phi ) );
	const float S = -( D + G ) / ( 2.0f * HZ ), C = sqrtf( 1.0f - S * S );
	NxMat33 Rz; Rz.rotZ( Phi ); NxMat33 Ry; Ry.rotY( asinf( S ) );
	Desc.globalPose.M = Ry * Rz;
	Desc.globalPose.t.set( ( G - D ) * 0.5f + Lead * C, 0.0f, 8.0f );
	NxActor* A = Scene->createActor( Desc );
	Scene->setUserContactReport( &GEW );
	Scene->setActorPairFlags( *A, *Wall, NX_NOTIFY_ON_START_TOUCH | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_FORCES );
	for( int s=1; s<=2; s++ )
	{
		printf( "step %d\n", s );
		Step( Scene );
		const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity();
		printf( "body v %.5f %.5f %.5f w %.5f %.5f %.5f\n", V.x, V.y, V.z, W.x, W.y, W.z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
