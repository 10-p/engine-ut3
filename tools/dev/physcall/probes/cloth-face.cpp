// cloth-face: cloth-box with the triangle of cloth (no stretching stiffness, gravity or damping) made beside the box
// of half size (1, 0.5, 1) at the origin, its first vertex at (0.9, 0, 0) in it, so that the box is among the shapes it may
// touch; after the steps made before, its first particle placed at (x, y, z) with the given speed, then stepped.
//   cloth-face <x> <y> <z> [vx vy vz] [thickness] [steps] [steps made before the particle is placed]
//                 [friction] [iterations]
#define main physcall_main
#include "physcall.cpp"
#undef main
int main( int argc, char** argv )
{
	const NxVec3 At( atof( argv[1] ), atof( argv[2] ), atof( argv[3] ) );
	const NxVec3 Vel( argc > 6 ? atof( argv[4] ) : 0.0f, argc > 6 ? atof( argv[5] ) : 0.0f, argc > 6 ? atof( argv[6] ) : 0.0f );
	const float Thick = argc > 7 ? atof( argv[7] ) : 0.1f;
	const int Steps = argc > 8 ? atoi( argv[8] ) : 1;
	const int Pre = argc > 9 ? atoi( argv[9] ) : 0;
	const float Friction = argc > 10 ? atof( argv[10] ) : 0.0f;
	const int Iterations = argc > 11 ? atoi( argv[11] ) : 1;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	static const NxVec3 Tri[] = { NxVec3( 0, 0, 0 ), NxVec3( 0.5f, 0, 0 ), NxVec3( 0, -0.5f, 0 ) };
	static const NxU32 TriI[] = { 0, 2, 1 };
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc MD;
	MD.numVertices = 3; MD.numTriangles = 1; MD.pointStrideBytes = sizeof(NxVec3); MD.triangleStrideBytes = 3 * sizeof(NxU32);
	MD.points = Tri; MD.triangles = TriI;
	FMemoryStream Data;
	COOKING(NxCookClothMesh)( MD, Data );
	NxScene* Scene = MakeScene( NxVec3( 0, 0, 0 ) );
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.5f, 1.0f );
	NxActorDesc AD; AD.shapes.pushBack( &Box ); Scene->createActor( AD );
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = 0;
	Desc.thickness = Thick;
	Desc.stretchingStiffness = 1.0e-6f;
	Desc.bendingStiffness = 1.0f;
	Desc.friction = Friction;
	Desc.solverIterations = Iterations;
	Desc.globalPose.t.set( 0.9f, 0.0f, 0.0f );
	static NxVec3 Pos[16], Normals[16];
	static NxU32 Indices[64], NumPos, NumIndices, Dirty;
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 16; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 64; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	NxVec3 X[16], V[16];
	for( int s=0; s<Pre; s++ ) Step( Scene );
	Cloth->getPositions( X );
	X[0] = At;
	Cloth->setPositions( X );
	for( int i=0; i<16; i++ ) V[i].zero(); V[0] = Vel; printf( "particles %d\n", (int)Cloth->getNumberOfParticles() );
	Cloth->setVelocities( V );
	for( int s=1; s<=Steps; s++ )
	{
		Step( Scene );
		Cloth->getPositions( X ); Cloth->getVelocities( V );
		printf( "%d x %.6f %.6f %.6f v %.6f %.6f %.6f\n", s, X[0].x, X[0].y, X[0].z, V[0].x, V[0].y, V[0].z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
