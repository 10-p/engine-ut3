// cloth-drop: physcall's cloth.dropped (the 11 x 11 sheet laid flat 0.5 above a box of 0.4 and let fall), every
// particle's place and speed at the steps given: where 2.7.3's sheet and the layer's first part.
//   cloth-drop <first step> <last step> [flags]
#define main physcall_main
#include "../physcall.cpp"
#undef main
int main( int argc, char** argv )
{
	const int First = argc > 1 ? atoi( argv[1] ) : 15, Last = argc > 2 ? atoi( argv[2] ) : 25;
	const NxU32 Flags = argc > 3 ? (NxU32)atoi( argv[3] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.81f, 0.0f ) );
	NxBoxShapeDesc Box; Box.dimensions.set( 0.2f, 0.2f, 0.2f );
	NxActorDesc BoxDesc; BoxDesc.shapes.pushBack( &Box ); BoxDesc.globalPose.t.set( 0.0f, 0.2f, 0.0f );
	Scene->createActor( BoxDesc );
	static NxVec3 Pos[11 * 11], Normals[11 * 11];
	static NxU32 Indices[10 * 10 * 6];
	static NxU32 NumPos, NumIndices, Dirty;
	NxClothDesc Desc;
	Desc.clothMesh = MakeSheet();
	Desc.flags = NX_CLF_GRAVITY | Flags;
	Desc.thickness = 0.02f;
	Desc.stretchingStiffness = 1.0f;
	Desc.bendingStiffness = 1.0f;
	Desc.dampingCoefficient = 0.5f;
	Desc.globalPose.M.rotX( -1.5707963f );
	Desc.globalPose.t.set( 0.0f, 0.9f, 1.0f );
	Desc.meshData.verticesPosBegin = Pos; Desc.meshData.verticesPosByteStride = sizeof(NxVec3);
	Desc.meshData.verticesNormalBegin = Normals; Desc.meshData.verticesNormalByteStride = sizeof(NxVec3);
	Desc.meshData.maxVertices = 11 * 11; Desc.meshData.numVerticesPtr = &NumPos;
	Desc.meshData.indicesBegin = Indices; Desc.meshData.indicesByteStride = sizeof(NxU32);
	Desc.meshData.maxIndices = 10 * 10 * 6; Desc.meshData.numIndicesPtr = &NumIndices;
	Desc.meshData.dirtyBufferFlagsPtr = &Dirty;
	NxCloth* Cloth = Scene->createCloth( Desc );
	for( int s=1; s<=Last; s++ )
	{
		Step( Scene );
		if( s < First ) continue;
		NxVec3 X[121], V[121];
		Cloth->getPositions( X ); Cloth->getVelocities( V );
		for( int i=0; i<121; i++ )
			printf( "%d %d x %.6f %.6f %.6f v %.6f %.6f %.6f\n", s, i, X[i].x, X[i].y, X[i].z, V[i].x, V[i].y, V[i].z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
