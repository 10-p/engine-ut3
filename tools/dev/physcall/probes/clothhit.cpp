// clothhit: a triangle (or a 2x2 square) of cloth lying flat (in x-z), dropped from a height onto a plane or a box,
// every particle every step: how 2.7.3 keeps cloth out of a shape (thickness, the velocity left, friction).
//   clothhit <shape: plane|box|sphere> <height> <steps> [square] [push-x] [thickness] [friction]
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const char* Shape = argc > 1 ? argv[1] : "plane";
	const NxReal Height = argc > 2 ? (NxReal)atof( argv[2] ) : 0.1f;
	const int Steps = argc > 3 ? atoi( argv[3] ) : 20;
	const bool bSquare = argc > 4 && atoi( argv[4] ) != 0;
	const NxReal PushX = argc > 5 ? (NxReal)atof( argv[5] ) : 0.0f;
	const NxReal Thickness = argc > 6 ? (NxReal)atof( argv[6] ) : 0.02f;
	const NxReal Friction = argc > 7 ? (NxReal)atof( argv[7] ) : 0.5f;
	NxScene* Scene = MakeScene( NxVec3( 0, -9.81f, 0 ) );
	if( !strcmp( Shape, "plane" ) )
	{
		MakeGround( Scene );
	}
	else if( !strcmp( Shape, "box" ) )
	{
		NxBoxShapeDesc Box;
		Box.dimensions.set( 2.0f, 0.5f, 2.0f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Box );
		Desc.globalPose.t.set( 0.0f, -0.5f, 0.0f );
		Scene->createActor( Desc );
	}
	else
	{
		NxSphereShapeDesc Sphere;
		Sphere.radius = 1.0f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Sphere );
		Desc.globalPose.t.set( 0.2f, -1.0f, 0.1f );
		Scene->createActor( Desc );
	}
	static const NxVec3 Tri[] = { NxVec3( 0, 0, 0 ), NxVec3( 0.5f, 0, 0 ), NxVec3( 0, 0, 0.5f ) };
	static const NxU32 TriI[] = { 0, 2, 1 };
	static const NxVec3 Sq[] = { NxVec3( 0, 0, 0 ), NxVec3( 0.5f, 0, 0 ), NxVec3( 0, 0, 0.5f ), NxVec3( 0.5f, 0, 0.5f ) };
	static const NxU32 SqI[] = { 0, 2, 1,  1, 2, 3 };
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc MeshDesc;
	MeshDesc.numVertices = bSquare ? 4 : 3;
	MeshDesc.numTriangles = bSquare ? 2 : 1;
	MeshDesc.pointStrideBytes = sizeof(NxVec3);
	MeshDesc.triangleStrideBytes = 3 * sizeof(NxU32);
	MeshDesc.points = bSquare ? Sq : Tri;
	MeshDesc.triangles = bSquare ? SqI : TriI;
	FMemoryStream Data;
	if( !COOKING(NxCookClothMesh)( MeshDesc, Data ) )
	{
		fprintf( stderr, "the cloth mesh did not cook\n" );
		return 2;
	}
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = NX_CLF_GRAVITY;
	Desc.thickness = Thickness;
	Desc.density = 1.0f;
	Desc.friction = Friction;
	Desc.stretchingStiffness = 1.0f;
	Desc.bendingStiffness = 1.0f;
	Desc.dampingCoefficient = 0.5f;
	Desc.solverIterations = 1;
	Desc.globalPose.t.set( 0.0f, Height, 0.0f );
	static NxVec3 Pos[16], Normals[16];
	static NxU32 Indices[64], NumPos, NumIndices, Dirty;
	Desc.meshData.verticesPosBegin = Pos;
	Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals;
	Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 16;
	Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices;
	Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 64;
	Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	if( !Cloth )
	{
		printf( "no cloth\n" );
		return 2;
	}
	const int N = bSquare ? 4 : 3;
	if( PushX != 0.0f )
	{
		NxVec3 V[16];
		for( int i=0; i<N; i++ ) V[i].set( PushX, 0.0f, 0.0f );
		Cloth->setVelocities( V, sizeof(NxVec3) );
	}
	NxVec3 At[16];
	for( int s=1; s<=Steps; s++ )
	{
		Step( Scene );
		Cloth->getPositions( At, sizeof(NxVec3) );
		printf( "h %d", s );
		for( int i=0; i<N; i++ )
		{
			printf( "  %.7f %.7f %.7f", At[i].x, At[i].y, At[i].z );
		}
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
