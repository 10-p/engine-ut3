// flag-drop: the CTF flag's first frames awake, as the game has it on VCTF-Sandstorm: its cooked mesh (read from a file
// of "v x y z" and "t a b c" lines in the engine's order, made from the cloth script's record of the layer (2.7.3 lists
// its points in its own numbering):
//   awk '$1=="QV"&&$2=="UTCTFBlueFlag_0"{print "v",$4,$5,$6} $1=="QT"&&$2=="UTCTFBlueFlag_0"{print "t",$4,$5,$6}'),
// made at the flag's pose, every particle free, the pole a kinematic box beside it; frames of two substeps; every
// particle's place after them ("p i x y z").
//   flag-drop <mesh file> [pole: 0 none, 1 kinematic box, 2 static box] [frames] [pole rise per frame]
//             [single: 1 one substep a call] [watched particle, printed after every call] [inset out place: the
//             watched particle put inset inside the pole's face with the speed out before call number place]
//             [game: 1 the wind and the top row's holds of the game's later frames]
// NOWIND=1 leaves the wind out; NORMALS=1 prints the normals written for the wind too ("n i x y z").
#define main physcall_main
#include "physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const int Pole = argc > 2 ? atoi( argv[2] ) : 1;
	const int Frames = argc > 3 ? atoi( argv[3] ) : 1;
	const float Rise = argc > 4 ? (float)atof( argv[4] ) : 0.0f;
	// (one substep a simulate call instead of two: each call then a substep, "frames" counting substeps; and a particle
	// printed after every call)
	const int Single = argc > 5 ? atoi( argv[5] ) : 0;
	const int Watch = argc > 6 ? atoi( argv[6] ) : -1;
	// (before the simulate call numbered Place, the watched particle is put Inset inside the pole box's +x face grown by
	// half the thickness and 0.0001, with the speed Out along x)
	const float Inset = argc > 7 ? (float)atof( argv[7] ) : 0.0f;
	const float Out = argc > 8 ? (float)atof( argv[8] ) : 0.0f;
	const int Place = argc > 9 ? atoi( argv[9] ) : -1;
	// (as the game goes on after its first frame: the wind added from the mesh data's normals before each frame, the
	// flag's top row, vertices 138 to 147, held 0.02 above where it was made after each, the pole raised to 2.03539)
	const int Game = argc > 10 ? atoi( argv[10] ) : 0;
	static NxVec3 Points[4096];
	static NxU32 Tris[3 * 8192];
	int NumPoints = 0, NumTris = 0;
	FILE* F = fopen( argv[1], "r" );
	char Kind[8];
	while( F && fscanf( F, "%7s", Kind ) == 1 )
	{
		if( Kind[0] == 'v' ) { float x, y, z; if( fscanf( F, "%f %f %f", &x, &y, &z ) == 3 ) Points[NumPoints++].set( x, y, z ); }
		else { unsigned a, b, c; if( fscanf( F, "%u %u %u", &a, &b, &c ) == 3 ) { Tris[3*NumTris] = a; Tris[3*NumTris+1] = b; Tris[3*NumTris+2] = c; NumTris++; } }
	}
	if( F ) fclose( F );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	NxSceneDesc SD; SD.gravity.set( 0, 0, -20.8f );
	SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	NxScene* Scene = GSdk->createScene( SD );
	Scene->setTiming( 0.018333f, Single ? 1 : 2, NX_TIMESTEP_FIXED );
	NxActor* PoleActor = 0;
	if( Pole )
	{
		NxBoxShapeDesc Box; Box.dimensions.set( 0.05847f, 0.05437f, 2.16378f );
		NxBodyDesc Body; Body.flags |= NX_BF_KINEMATIC;
		NxActorDesc AD; AD.shapes.pushBack( &Box ); AD.body = Pole == 1 ? &Body : 0; AD.density = 1.0f; AD.globalPose.t.set( -128.0f, 128.0f, 2.02539f );
		PoleActor = Scene->createActor( AD );
	}
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxClothMeshDesc MD;
	MD.numVertices = NumPoints; MD.numTriangles = NumTris; MD.pointStrideBytes = sizeof(NxVec3); MD.triangleStrideBytes = 3 * sizeof(NxU32);
	MD.points = Points; MD.triangles = Tris;
	FMemoryStream Data;
	if( !COOKING(NxCookClothMesh)( MD, Data ) )
	{
		fprintf( stderr, "the cloth mesh did not cook\n" );
		return 2;
	}
	static NxVec3 Pos[4096], Normals[4096];
	static NxU32 Indices[3 * 8192], NumPos, NumIndices, Dirty;
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = NX_CLF_GRAVITY | NX_CLF_VISUALIZATION;
	Desc.thickness = 0.1f;
	Desc.stretchingStiffness = 1.0f;
	Desc.bendingStiffness = 1.0f;
	Desc.dampingCoefficient = 1.0f;
	Desc.solverIterations = 10;
	Desc.friction = 0.0f;
	Desc.density = 1.0f;
	Desc.globalPose.t.set( -128.0f, 128.0f, 1.2f );
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = NumPoints; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 3 * NumTris; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	for( int f=0; f<Frames; f++ )
	{
		if( PoleActor && Pole == 1 && Rise != 0.0f )
		{
			PoleActor->moveGlobalPosition( PoleActor->getGlobalPosition() + NxVec3( 0, 0, Rise ) );
		}
		if( Game )
		{
			static NxVec3 V[4096];
			Cloth->getVelocities( V, sizeof(NxVec3) );
			for( int i=0; i<NumPoints; i++ )
			{
				const float Dot = getenv( "NOWIND" ) ? 0.0f : 20.0f * Normals[i].x + 10.0f * Normals[i].y;
				V[i] += Normals[i] * (Dot * 0.01f);
			}
			Cloth->setVelocities( V, sizeof(NxVec3) );
		}
		if( f == Place && Watch >= 0 )
		{
			static NxVec3 Q[4096], V[4096];
			Cloth->getPositions( Q, sizeof(NxVec3) );
			Cloth->getVelocities( V, sizeof(NxVec3) );
			Q[Watch].x = -128.0f + 0.05847f + 0.0501f - Inset;
			V[Watch].x = Out;
			Cloth->setPositions( Q, sizeof(NxVec3) );
			Cloth->setVelocities( V, sizeof(NxVec3) );
		}
		Scene->simulate( Single ? 0.018333f : 0.036667f ); Scene->flushStream(); Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( Watch >= 0 )
		{
			static NxVec3 Q[4096], V[4096];
			Cloth->getPositions( Q, sizeof(NxVec3) );
			Cloth->getVelocities( V, sizeof(NxVec3) );
			printf( "w %d %d %.6f %.6f %.6f v %.6f %.6f %.6f\n", f, Watch, Q[Watch].x, Q[Watch].y, Q[Watch].z, V[Watch].x, V[Watch].y, V[Watch].z );
		}
		if( Game )
		{
			for( int i=138; i<148 && i<NumPoints; i++ )
			{
				Cloth->attachVertexToGlobalPosition( i, Points[i] + NxVec3( -128.0f, 128.0f, 1.2f + 0.02f ) );
			}
			if( PoleActor && Pole == 1 )
			{
				PoleActor->moveGlobalPosition( NxVec3( -128.0f, 128.0f, 2.03539f ) );
			}
		}
	}
	static NxVec3 P[4096];
	Cloth->getPositions( P, sizeof(NxVec3) );
	for( int i=0; i<NumPoints; i++ )
	{
		printf( "p %d %.5f %.5f %.5f\n", i, P[i].x, P[i].y, P[i].z );
		if( getenv( "NORMALS" ) ) printf( "n %d %.6f %.6f %.6f\n", i, Normals[i].x, Normals[i].y, Normals[i].z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
