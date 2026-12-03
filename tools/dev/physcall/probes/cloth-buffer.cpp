// cloth-buffer: what the library writes into a cloth's mesh data, and when: a 3 x 3 sheet made with its buffer filled
// with 999, put to sleep at once (as the game does with a flag) or not, then stepped; the buffer printed after each.
//   cloth-buffer <sleep at once 0/1> <steps> [wake before step] [put to sleep before step]
#define main physcall_main
#include "../physcall.cpp"
#undef main
int main( int argc, char** argv )
{
	const int Sleep = argc > 1 ? atoi( argv[1] ) : 1;
	const int Steps = argc > 2 ? atoi( argv[2] ) : 3;
	const int WakeAt = argc > 3 ? atoi( argv[3] ) : -1;
	const int SleepAt = argc > 4 ? atoi( argv[4] ) : -1;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	static NxVec3 Grid[9];
	static NxU32 GridI[24];
	for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) Grid[r*3+c].set( 0.5f * c, -0.5f * r, 0 );
	{ int n = 0; for( int r=0; r<2; r++ ) for( int c=0; c<2; c++ ) { const NxU32 a = r*3+c, b = a+1, d = a+3, e = d+1; GridI[n++] = a; GridI[n++] = d; GridI[n++] = b; GridI[n++] = b; GridI[n++] = d; GridI[n++] = e; } }
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc MD;
	MD.numVertices = 9; MD.numTriangles = 8; MD.pointStrideBytes = sizeof(NxVec3); MD.triangleStrideBytes = 3 * sizeof(NxU32);
	MD.points = Grid; MD.triangles = GridI;
	FMemoryStream Data;
	COOKING(NxCookClothMesh)( MD, Data );
	NxScene* Scene = MakeScene( NxVec3( 0, -9.81f, 0 ) );
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = NX_CLF_GRAVITY;
	Desc.thickness = 0.02f;
	Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
	static NxVec3 Pos[16], Normals[16];
	static NxU32 Indices[64], NumPos = 77, NumIndices = 77, Dirty = 77;
	for( int i=0; i<16; i++ ) { Pos[i].set( 999, 999, 999 ); Normals[i].set( 999, 999, 999 ); }
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 16; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 64; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	if( Sleep ) Cloth->putToSleep();
	for( int s=0; s<=Steps; s++ )
	{
		if( s > 0 )
		{
			if( s == WakeAt ) Cloth->wakeUp();
			if( s == SleepAt ) Cloth->putToSleep();
			Step( Scene );
		}
		printf( "step %d n %u ni %u dirty %u sleeping %d:", s, NumPos, NumIndices, Dirty, Cloth->isSleeping() ? 1 : 0 );
		for( int i=0; i<9; i++ ) printf( " (%.4f %.4f %.4f)", Pos[i].x, Pos[i].y, Pos[i].z );
		printf( "\n" );
		Dirty = 0; for( int i=0; i<16; i++ ) Pos[i].set( 555, 555, 555 );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
