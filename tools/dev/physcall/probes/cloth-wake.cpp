// cloth-wake: what wakes a sleeping cloth. A 3 x 3 sheet hanging in the x-y plane, its top row held where it is, put
// to sleep (as the game puts a flag to sleep when it makes it); then one call, one step, and whether it slept and moved.
//   cloth-wake <call> [steps before the call]
//   calls: 0 none, 1 hold a held vertex where it is held, 2 hold it 0.02 higher, 3 free a held vertex, 4 setVelocities
//          (all zero), 5 setFlags (the same flags), 6 setFlags with NX_CLF_STATIC cleared (it was never set),
//          7 setPositions (the same), 8 hold a free vertex, 9 free a held vertex and hold it again where it was,
//          10 getVelocities then setVelocities with the same, 11 addForceAtVertex (zero), 12 setExternalAcceleration
//          (zero), 13 every top vertex freed (as SetAttachClothVertsToBaseBody(FALSE)), 14 free them all and hold them
//          again 0.02 higher, 15 wakeUp
#define main physcall_main
#include "physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const int Call = argc > 1 ? atoi( argv[1] ) : 0;
	const int Before = argc > 2 ? atoi( argv[2] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	COOKING(NxInitCooking)( NULL, &GOutput );
	static NxVec3 Points[9];
	static NxU32 Tris[24];
	for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) Points[r*3+c].set( 0.5f * c, -0.5f * r, 0 );
	{ int n = 0; for( int r=0; r<2; r++ ) for( int c=0; c<2; c++ ) { const NxU32 a = r*3+c, b = a+1, d = a+3, e = d+1; Tris[n++] = a; Tris[n++] = d; Tris[n++] = b; Tris[n++] = b; Tris[n++] = d; Tris[n++] = e; } }
	NxClothMeshDesc MD;
	MD.numVertices = 9; MD.numTriangles = 8; MD.pointStrideBytes = sizeof(NxVec3); MD.triangleStrideBytes = 3 * sizeof(NxU32);
	MD.points = Points; MD.triangles = Tris;
	FMemoryStream Data;
	if( !COOKING(NxCookClothMesh)( MD, Data ) )
	{
		fprintf( stderr, "the cloth mesh did not cook\n" );
		return 2;
	}
	static NxVec3 Pos[9], Normals[9];
	static NxU32 Indices[24], NumPos, NumIndices, Dirty;
	NxClothDesc Desc;
	Desc.clothMesh = GSdk->createClothMesh( Data );
	Desc.flags = NX_CLF_GRAVITY;
	Desc.globalPose.t.set( 0.0f, 2.0f, 0.0f );
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 9; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 24; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	NxVec3 P[9], V[9];
	Cloth->getPositions( P, sizeof(NxVec3) );
	// (the top row held where it is, as the engine holds the flag's pole vertices, then the cloth put to sleep)
	for( int i=0; i<9; i++ )
	{
		if( P[i].y > 1.99f )
		{
			Cloth->attachVertexToGlobalPosition( i, P[i] );
		}
	}
	const int Asleep0 = Cloth->isSleeping() ? 1 : 0;
	Cloth->putToSleep();
	const int Asleep1 = Cloth->isSleeping() ? 1 : 0;
	for( int s=0; s<Before; s++ )
	{
		Scene->simulate( 1.0f / 60.0f ); Scene->flushStream(); Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
	}
	const int Asleep2 = Cloth->isSleeping() ? 1 : 0;
	int Top = -1, Free = -1;
	for( int i=0; i<9; i++ )
	{
		if( P[i].y > 1.99f && Top < 0 ) Top = i;
		if( P[i].y < 1.99f && Free < 0 ) Free = i;
	}
	NxVec3 Zero[9];
	for( int i=0; i<9; i++ ) Zero[i].zero();
	switch( Call )
	{
	case 1: Cloth->attachVertexToGlobalPosition( Top, P[Top] ); break;
	case 2: Cloth->attachVertexToGlobalPosition( Top, P[Top] + NxVec3( 0, 0.02f, 0 ) ); break;
	case 3: Cloth->freeVertex( Top ); break;
	case 4: Cloth->setVelocities( Zero, sizeof(NxVec3) ); break;
	case 5: Cloth->setFlags( Cloth->getFlags() ); break;
	case 6: Cloth->setFlags( Cloth->getFlags() & ~NX_CLF_STATIC ); break;
	case 7: { NxVec3 Q[9]; Cloth->getPositions( Q, sizeof(NxVec3) ); Cloth->setPositions( Q, sizeof(NxVec3) ); } break;
	case 8: Cloth->attachVertexToGlobalPosition( Free, P[Free] ); break;
	case 9: Cloth->freeVertex( Top ); Cloth->attachVertexToGlobalPosition( Top, P[Top] ); break;
	case 10: Cloth->getVelocities( V, sizeof(NxVec3) ); Cloth->setVelocities( V, sizeof(NxVec3) ); break;
	case 11: Cloth->addForceAtVertex( NxVec3( 0, 0, 0 ), Free, NX_FORCE ); break;
	case 12: Cloth->setExternalAcceleration( NxVec3( 0, 0, 0 ) ); break;
	case 13: for( int i=0; i<9; i++ ) if( P[i].y > 1.99f ) Cloth->freeVertex( i ); break;
	case 14: for( int i=0; i<9; i++ ) if( P[i].y > 1.99f ) Cloth->freeVertex( i );
		for( int i=0; i<9; i++ ) if( P[i].y > 1.99f ) Cloth->attachVertexToGlobalPosition( i, P[i] + NxVec3( 0, 0.02f, 0 ) ); break;
	case 15: Cloth->wakeUp(); break;
	case 16: case 17: case 18:
	{
		// (a dynamic box far away, held still: attach a held vertex (16) or a free one (17) to it where the vertex is;
		// 18 detaches the box after 16)
		NxBoxShapeDesc Box; Box.dimensions.set( 0.1f, 0.1f, 0.1f );
		NxBodyDesc Body; Body.flags |= NX_BF_KINEMATIC;
		NxActorDesc AD; AD.shapes.pushBack( &Box ); AD.body = &Body; AD.density = 1.0f; AD.globalPose.t.set( 5.0f, 5.0f, 0.0f );
		NxActor* A = Scene->createActor( AD );
		const int i = Call == 17 ? Free : Top;
		Cloth->attachVertexToShape( i, A->getShapes()[0], P[i] - AD.globalPose.t, 0 );
		break;
	}
	}
	const int Asleep3 = Cloth->isSleeping() ? 1 : 0;
	Scene->simulate( 1.0f / 60.0f ); Scene->flushStream(); Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
	const int Asleep4 = Cloth->isSleeping() ? 1 : 0;
	NxVec3 Q[9];
	Cloth->getPositions( Q, sizeof(NxVec3) );
	float Moved = 0;
	for( int i=0; i<9; i++ ) Moved = Moved > (Q[i] - P[i]).magnitude() ? Moved : (Q[i] - P[i]).magnitude();
	printf( "call %2d before %d: asleep made %d put %d stepped %d called %d after %d  moved %.5f  top %.5f %.5f free %.5f %.5f\n", Call, Before,
		Asleep0, Asleep1, Asleep2, Asleep3, Asleep4, Moved, Q[Top].x, Q[Top].y, Q[Free].x, Q[Free].y );
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
