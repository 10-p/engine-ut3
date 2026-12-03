// cloth: tiny cloths (a triangle, two, a strip of four, a grid of 3 x 3) with a vertex or the top row held, every particle
// every step, from which 2.7.3's cloth solver was read (docs/porting/analysis/physics-closing.md, E6): its integration,
// the stretching and bending rows, their order and stiffness by iterations, the held particles, damping. CLOTH_MESH=1
// prints the cooked mesh. Built like physcall (it includes it): tools/dev/physcall/probes/run.sh cloth [variant...].
#define main physcall_main
#include "../physcall.cpp"
#undef main
static NxClothMesh* MakeMesh( const NxVec3* Points, int NumPoints, const NxU32* Tris, int NumTris )
{
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc Desc;
	Desc.numVertices = NumPoints;
	Desc.numTriangles = NumTris;
	Desc.pointStrideBytes = sizeof(NxVec3);
	Desc.triangleStrideBytes = 3 * sizeof(NxU32);
	Desc.points = Points;
	Desc.triangles = Tris;
	FMemoryStream Data;
	if( !COOKING(NxCookClothMesh)( Desc, Data ) )
	{
		fprintf( stderr, "the cloth mesh did not cook\n" );
		exit( 2 );
	}
	return GSdk->createClothMesh( Data );
}

struct FC
{
	const char* Name;
	int Mesh;			// 0 a triangle, 1 two triangles (a square), 2 a strip of four, 3 a square of 3 x 3
	NxU32 Flags;
	NxReal Stretch, Bend, Damping;
	NxU32 Iterations;
	int Held;			// 0 vertex 0, 1 the top row (vertices with y = 0), 2 none
	NxVec3 Gravity;
	NxVec3 Push;		// a velocity given to every particle at the start
	int Steps;
	NxReal Density;
};

static void RunC( const FC& C )
{
	static const NxVec3 Tri[] = { NxVec3( 0, 0, 0 ), NxVec3( 0.5f, 0, 0 ), NxVec3( 0, -0.5f, 0 ) };
	static const NxU32 TriI[] = { 0, 2, 1 };
	static const NxVec3 Sq[] = { NxVec3( 0, 0, 0 ), NxVec3( 0.5f, 0, 0 ), NxVec3( 0, -0.5f, 0 ), NxVec3( 0.5f, -0.5f, 0 ) };
	static const NxU32 SqI[] = { 0, 2, 1,  1, 2, 3 };
	static const NxVec3 Strip[] = { NxVec3( 0, 0, 0 ), NxVec3( 0.5f, 0, 0 ), NxVec3( 0, -0.5f, 0 ), NxVec3( 0.5f, -0.5f, 0 ), NxVec3( 0, -1, 0 ), NxVec3( 0.5f, -1, 0 ) };
	static const NxU32 StripI[] = { 0, 2, 1,  1, 2, 3,  2, 4, 3,  3, 4, 5 };
	static NxVec3 Grid[9];
	static NxU32 GridI[24];
	for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) Grid[r*3+c].set( 0.5f * c, -0.5f * r, 0 );
	{ int n = 0; for( int r=0; r<2; r++ ) for( int c=0; c<2; c++ ) { const NxU32 a = r*3+c, b = a+1, d = a+3, e = d+1; GridI[n++] = a; GridI[n++] = d; GridI[n++] = b; GridI[n++] = b; GridI[n++] = d; GridI[n++] = e; } }
	const NxVec3* Points = C.Mesh == 0 ? Tri : C.Mesh == 1 ? Sq : C.Mesh == 2 ? Strip : Grid;
	const NxU32* Tris = C.Mesh == 0 ? TriI : C.Mesh == 1 ? SqI : C.Mesh == 2 ? StripI : GridI;
	const int NumPoints = C.Mesh == 0 ? 3 : C.Mesh == 1 ? 4 : C.Mesh == 2 ? 6 : 9;
	const int NumTris = C.Mesh == 0 ? 1 : C.Mesh == 1 ? 2 : C.Mesh == 2 ? 4 : 8;
	NxScene* Scene = MakeScene( C.Gravity );
	NxClothDesc Desc;
	Desc.clothMesh = MakeMesh( Points, NumPoints, Tris, NumTris );
	Desc.flags = NX_CLF_GRAVITY | C.Flags;
	Desc.thickness = 0.02f;
	Desc.density = C.Density;
	Desc.stretchingStiffness = C.Stretch;
	Desc.bendingStiffness = C.Bend;
	Desc.dampingCoefficient = C.Damping;
	Desc.solverIterations = C.Iterations;
	Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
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
	if( getenv( "CLOTH_MESH" ) )
	{
		NxClothMeshDesc Saved;
		Desc.clothMesh->saveToDesc( Saved );
		printf( "mesh %s %u points %u triangles flags %u\n", C.Name, Saved.numVertices, Saved.numTriangles, Saved.flags );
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
	}
	NxCloth* Cloth = Scene->createCloth( Desc );
	if( !Cloth )
	{
		printf( "%s no cloth\n", C.Name );
		GSdk->releaseScene( *Scene );
		return;
	}
	NxVec3 At[16];
	Cloth->getPositions( At, sizeof(NxVec3) );
	for( int i=0; i<NumPoints; i++ )
	{
		if( (C.Held == 0 && i == 0) || (C.Held == 1 && Points[i].y == 0.0f) )
		{
			Cloth->attachVertexToGlobalPosition( i, At[i] );
		}
	}
	if( C.Push.magnitudeSquared() > 0.0f )
	{
		NxVec3 V[16];
		for( int i=0; i<NumPoints; i++ ) V[i] = C.Push;
		Cloth->setVelocities( V, sizeof(NxVec3) );
	}
	for( int s=1; s<=C.Steps; s++ )
	{
		Step( Scene );
		Cloth->getPositions( At, sizeof(NxVec3) );
		printf( "%s %d", C.Name, s );
		for( int i=0; i<NumPoints; i++ )
		{
			printf( "  %.7f %.7f %.7f", At[i].x, At[i].y, At[i].z );
		}
		printf( "\n" );
	}
	Scene->releaseCloth( *Cloth );
	GSdk->releaseScene( *Scene );
}

static const FC GVariants[] =
{
	//	name				mesh	flags				stretch	bend	damp	it	held	gravity						push						steps	density
	{ "fall",				0,		0,					1.0f,	1.0f,	0.5f,	1,	2,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			4,		1.0f },
	{ "tri.k1.i1",			0,		0,					1.0f,	1.0f,	0.5f,	1,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "tri.k1.i2",			0,		0,					1.0f,	1.0f,	0.5f,	2,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "tri.k1.i5",			0,		0,					1.0f,	1.0f,	0.5f,	5,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "tri.k05.i1",			0,		0,					0.5f,	1.0f,	0.5f,	1,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "tri.k05.i5",			0,		0,					0.5f,	1.0f,	0.5f,	5,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "tri.k1.i1.d3",		0,		0,					1.0f,	1.0f,	0.5f,	1,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		3.0f },
	{ "tri.push",			0,		0,					1.0f,	1.0f,	0.5f,	1,	2,		NxVec3( 0, 0, 0 ),			NxVec3( 1, 0, 0 ),			6,		1.0f },
	{ "tri.damp",			0,		NX_CLF_DAMPING,		1.0f,	1.0f,	0.5f,	1,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "tri.damp.free",		0,		NX_CLF_DAMPING,		1.0f,	1.0f,	0.5f,	1,	2,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 1, 0, 0 ),			6,		1.0f },
	{ "sq.k1.i1",			1,		0,					1.0f,	1.0f,	0.5f,	1,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "sq.bend.i1",			1,		NX_CLF_BENDING,		1.0f,	1.0f,	0.5f,	1,	0,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "strip.k1.i1",		2,		0,					1.0f,	1.0f,	0.5f,	1,	1,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
	{ "strip.bend.i1",		2,		NX_CLF_BENDING,		1.0f,	1.0f,	0.5f,	1,	1,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 1 ),			12,		1.0f },
	{ "grid.k1.i1",			3,		0,					1.0f,	1.0f,	0.5f,	1,	1,		NxVec3( 0, -9.81f, 0 ),		NxVec3( 0, 0, 0 ),			12,		1.0f },
};

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( unsigned v=0; v<sizeof(GVariants)/sizeof(GVariants[0]); v++ )
	{
		bool bRun = argc < 2;
		for( int a=1; a<argc; a++ )
		{
			bRun = bRun || !strcmp( argv[a], GVariants[v].Name );
		}
		if( bRun )
		{
			RunC( GVariants[v] );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
