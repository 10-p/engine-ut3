// cloth-gap: a cloth triangle standing still in the plane x = 1 + gap beside a box of half size (1, 0.5, 1) at the origin
// (its +x face at x = 1), no gravity; one step. Under gdb, a breakpoint on the contact routine (libPhysXCore.so
// 0x12fa3c, its first argument the cloth) shows the count of shapes the cloth gathered at cloth+0x1bc.
//   cloth-gap <gap> [thickness] [skin width of the box, -1 the scene's] [kinematic box] [the SDK's skin width]
#define main physcall_main
#include "physcall.cpp"
#undef main
int main( int argc, char** argv )
{
	const float Gap = (float)atof( argv[1] );
	const float Thick = argc > 2 ? (float)atof( argv[2] ) : 0.1f;
	const float Skin = argc > 3 ? (float)atof( argv[3] ) : -1.0f;
	const int Kin = argc > 4 ? atoi( argv[4] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	if( argc > 5 ) GSdk->setParameter( NX_SKIN_WIDTH, (float)atof( argv[5] ) );
	static const NxVec3 Tri[] = { NxVec3( 0, 0, 0 ), NxVec3( 0, 0.5f, 0 ), NxVec3( 0, 0, 0.5f ) };
	static const NxU32 TriI[] = { 0, 1, 2 };
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc MD;
	MD.numVertices = 3; MD.numTriangles = 1; MD.pointStrideBytes = sizeof(NxVec3); MD.triangleStrideBytes = 3 * sizeof(NxU32);
	MD.points = Tri; MD.triangles = TriI;
	FMemoryStream Data;
	COOKING(NxCookClothMesh)( MD, Data );
	NxScene* Scene = MakeScene( NxVec3( 0, 0, 0 ) );
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.5f, 1.0f ); Box.skinWidth = Skin;
	NxBodyDesc Body; Body.flags |= NX_BF_KINEMATIC;
	NxActorDesc AD; AD.shapes.pushBack( &Box ); AD.body = Kin ? &Body : 0; AD.density = 1.0f; Scene->createActor( AD );
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = 0;
	Desc.thickness = Thick;
	Desc.globalPose.t.set( 1.0f + Gap, 0.0f, 0.0f );
	NxCloth* Cloth = Scene->createCloth( Desc );
	Step( Scene );
	NxVec3 X[4];
	Cloth->getPositions( X );
	printf( "gap %.4f x %.5f\n", Gap, X[0].x );
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
