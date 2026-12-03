// cloth-damp-sheet: cloth-damp on physcall's 11 x 11 sheet (several groups and passes of edges): which order the damping
// takes the edges in.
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
	NxScene* Scene = MakeScene( NxVec3( 0, 0, 0 ) );
	NxClothDesc Desc;
	Desc.clothMesh = MakeSheet();
	Desc.flags = Flags;
	Desc.thickness = 0.02f;
	Desc.dampingCoefficient = Damp;
	Desc.solverIterations = Iter;
	Desc.stretchingStiffness = Stretch;
	Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
	static NxVec3 Pos[121], Normals[121];
	static NxU32 Indices[600], NumPos, NumIndices, Dirty;
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 121; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 600; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	const int N = Cloth->getNumberOfParticles();
	NxVec3 X[121], V[121];
	Cloth->getPositions( X );
	const NxVec3 Mid = X[60];
	for( int i=0; i<N; i++ )
	{
		const NxVec3 R = X[i] - Mid;
		switch( Field )
		{
			case 0: V[i].set( 0.3f, 0.1f, 0.2f ); break;
			case 1: V[i] = NxVec3( 0, 0, 1.0f ).cross( R ) + NxVec3( 0, 0, (i * 37 % 11) * 0.1f ); break;
			case 2: V[i].set( i == 0 ? 1.0f : 0.0f, 0, 0 ); break;
			case 3: V[i].set( i == 0 ? -0.5f : i == 1 ? 0.5f : 0.0f, 0, 0 ); break;
			default: V[i].set( 0, 0, i == 60 ? 1.0f : 0.0f ); break;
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
