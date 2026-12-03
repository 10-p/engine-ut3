// clothcook: grids of cols x rows cooked as cloth meshes (built like physcall: tools/dev/physcall/probes/run.sh clothcook), the cooked stream dumped as words, the saved mesh, and the
// grid hung by its top row and stepped (every particle every step).
//   clothcook <cols> <rows> [flip] [steps] [iterations] [bending]
#define main physcall_main
#include "../physcall.cpp"
#undef main
#include <ctype.h>

class FDump : public NxStream
{
public:
	NxU8 Data[1 << 16];
	NxU32 Size;
	mutable NxU32 Pos;
	FDump() : Size(0), Pos(0) {}
	virtual NxU8	readByte() const	{ NxU8 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxU16	readWord() const	{ NxU16 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxU32	readDword() const	{ NxU32 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxF32	readFloat() const	{ NxF32 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual NxF64	readDouble() const	{ NxF64 V; readBuffer( &V, sizeof(V) ); return V; }
	virtual void	readBuffer( void* Buffer, NxU32 Count ) const { memcpy( Buffer, Data + Pos, Count ); Pos += Count; }
	virtual NxStream& storeByte( NxU8 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeWord( NxU16 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeDword( NxU32 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeFloat( NxF32 V )		{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeDouble( NxF64 V )	{ return storeBuffer( &V, sizeof(V) ); }
	virtual NxStream& storeBuffer( const void* Buffer, NxU32 Count ) { memcpy( Data + Size, Buffer, Count ); Size += Count; return *this; }
};

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int Cols = argc > 1 ? atoi( argv[1] ) : 3, Rows = argc > 2 ? atoi( argv[2] ) : 3;
	const bool bFlip = argc > 3 && atoi( argv[3] ) != 0;
	const int Steps = argc > 4 ? atoi( argv[4] ) : 4;
	const int Iterations = argc > 5 ? atoi( argv[5] ) : 1;
	const bool bBending = argc > 6 && atoi( argv[6] ) != 0;
	static NxVec3 Points[64];
	static NxU32 Tris[384];
	int NumPoints = 0, NumTris = 0;
	for( int r=0; r<Rows; r++ ) for( int c=0; c<Cols; c++ ) Points[NumPoints++].set( 0.5f * c, -0.5f * r, 0 );
	for( int r=0; r<Rows-1; r++ ) for( int c=0; c<Cols-1; c++ )
	{
		const NxU32 a = r*Cols+c, b = a+1, d = a+Cols, e = d+1;
		const NxU32 T[6] = { a, d, b, b, d, e };
		const NxU32 F[6] = { a, d, e, a, e, b };
		for( int i=0; i<6; i++ ) Tris[NumTris*3+i] = bFlip ? F[i] : T[i];
		NumTris += 2;
	}
	if( argc > 7 )
	{
		// (the triangles in the order given: digits of the cells' triangles)
		NxU32 Copy[384];
		memcpy( Copy, Tris, sizeof(Copy) );
		const char* Order = argv[7];
		for( int i=0; Order[i]; i++ )
		{
			const int t = Order[i] - '0';
			for( int k=0; k<3; k++ ) Tris[i*3+k] = Copy[t*3+k];
		}
	}
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc MeshDesc;
	MeshDesc.numVertices = NumPoints;
	MeshDesc.numTriangles = NumTris;
	MeshDesc.pointStrideBytes = sizeof(NxVec3);
	MeshDesc.triangleStrideBytes = 3 * sizeof(NxU32);
	MeshDesc.points = Points;
	MeshDesc.triangles = Tris;
	static FDump Data;
	if( !COOKING(NxCookClothMesh)( MeshDesc, Data ) )
	{
		fprintf( stderr, "the cloth mesh did not cook\n" );
		return 2;
	}
	const NxU32 Size = Data.Size;
	printf( "stream %u bytes\n", Size );
	for( NxU32 o=0; o<Size; o+=4 )
	{
		NxU32 U;
		NxF32 F;
		memcpy( &U, Data.Data + o, 4 );
		memcpy( &F, Data.Data + o, 4 );
		printf( "  w %4u %08x %10u %c%c%c%c %g\n", o, U, U,
			isprint( Data.Data[o] ) ? Data.Data[o] : '.', isprint( Data.Data[o+1] ) ? Data.Data[o+1] : '.',
			isprint( Data.Data[o+2] ) ? Data.Data[o+2] : '.', isprint( Data.Data[o+3] ) ? Data.Data[o+3] : '.', F );
	}
	NxClothMesh* Mesh = GSdk->createClothMesh( Data );
	NxClothMeshDesc Saved;
	Mesh->saveToDesc( Saved );
	printf( "mesh %u points %u triangles\n", Saved.numVertices, Saved.numTriangles );
	for( NxU32 i=0; i<Saved.numVertices; i++ )
	{
		const NxVec3& P = *(const NxVec3*)((const NxU8*)Saved.points + i * Saved.pointStrideBytes);
		printf( "  p %u %.3f %.3f %.3f\n", i, P.x, P.y, P.z );
	}
	for( NxU32 i=0; i<Saved.numTriangles; i++ )
	{
		const NxU32* T = (const NxU32*)((const NxU8*)Saved.triangles + i * Saved.triangleStrideBytes);
		printf( "  t %u %u %u %u\n", i, T[0], T[1], T[2] );
	}
	NxScene* Scene = MakeScene( NxVec3( 0, -9.81f, 0 ) );
	NxClothDesc Desc;
	Desc.clothMesh = Mesh;
	Desc.flags = NX_CLF_GRAVITY | (bBending ? NX_CLF_BENDING : 0);
	Desc.thickness = 0.02f;
	Desc.density = 1.0f;
	Desc.stretchingStiffness = 1.0f;
	Desc.bendingStiffness = 1.0f;
	Desc.dampingCoefficient = 0.5f;
	Desc.solverIterations = Iterations;
	Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
	static NxVec3 Pos[64], Normals[64];
	static NxU32 Indices[512], NumPos, NumIndices, Dirty;
	Desc.meshData.verticesPosBegin = Pos;
	Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals;
	Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 64;
	Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices;
	Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 512;
	Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	if( !Cloth )
	{
		printf( "no cloth\n" );
		return 2;
	}
	NxVec3 At[64];
	Cloth->getPositions( At, sizeof(NxVec3) );
	for( int i=0; i<NumPoints; i++ )
	{
		if( Points[i].y == 0.0f )
		{
			Cloth->attachVertexToGlobalPosition( i, At[i] );
		}
	}
	for( int s=1; s<=Steps; s++ )
	{
		Step( Scene );
		Cloth->getPositions( At, sizeof(NxVec3) );
		printf( "g %d", s );
		for( int i=0; i<NumPoints; i++ )
		{
			printf( "  %.7f %.7f %.7f", At[i].x, At[i].y, At[i].z );
		}
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
