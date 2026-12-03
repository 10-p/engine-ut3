// cloth-damp: what NX_CLF_DAMPING does to a cloth's velocities: a 3 x 3 sheet (0.5 apart) without gravity, nothing
// held, given a velocity field, stepped; every particle's velocity before and after each step.
//   cloth-damp <field: 0 translation, 1 spin about the sheet's normal, 2 one corner kicked, 3 one edge's ends apart,
//               4 a bend (middle out of the plane)> <damping> <iterations> <steps> [stretch stiffness] [flags]
#define main physcall_main
#include "../physcall.cpp"
#undef main
int main( int argc, char** argv )
{
	const int Field = argc > 1 ? atoi( argv[1] ) : 1;
	const float Damp = argc > 2 ? atof( argv[2] ) : 0.5f;
	const int Iter = argc > 3 ? atoi( argv[3] ) : 1;
	const int Steps = argc > 4 ? atoi( argv[4] ) : 1;
	const float Stretch = argc > 5 ? atof( argv[5] ) : 1.0f;
	const NxU32 Flags = argc > 6 ? (NxU32)atoi( argv[6] ) : NX_CLF_DAMPING;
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
	NxScene* Scene = MakeScene( NxVec3( 0, 0, 0 ) );
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = Flags;
	Desc.thickness = 0.02f;
	Desc.dampingCoefficient = Damp;
	Desc.solverIterations = Iter;
	Desc.stretchingStiffness = Stretch;
	Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
	static NxVec3 Pos[16], Normals[16];
	static NxU32 Indices[64], NumPos, NumIndices, Dirty;
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 16; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 64; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	const int N = Cloth->getNumberOfParticles();
	NxVec3 X[16], V[16];
	Cloth->getPositions( X );
	const NxVec3 Mid = X[4];
	for( int i=0; i<N; i++ )
	{
		const NxVec3 R = X[i] - Mid;
		switch( Field )
		{
			case 0: V[i].set( 0.3f, 0.1f, 0.2f ); break;
			case 1: V[i] = NxVec3( 0, 0, 1.0f ).cross( R ); break;
			case 2: V[i].set( i == 0 ? 1.0f : 0.0f, 0, 0 ); break;
			case 3: V[i].set( i == 0 ? -0.5f : i == 1 ? 0.5f : 0.0f, 0, 0 ); break;
			default: V[i].set( 0, 0, i == 4 ? 1.0f : 0.0f ); break;
		}
	}
	Cloth->setVelocities( V );
	for( int s=0; s<=Steps; s++ )
	{
		if( s > 0 ) Step( Scene );
		Cloth->getVelocities( V );
		Cloth->getPositions( X );
		printf( "step %d", s );
		for( int i=0; i<N; i++ ) printf( " | %d x %.6f %.6f %.6f v %.6f %.6f %.6f", i, X[i].x, X[i].y, X[i].z, V[i].x, V[i].y, V[i].z );
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
