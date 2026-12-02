// A hull cooked from a box's eight corners (input order: bit 0 x, bit 1 y, bit 2 z), its cooked vertices and triangles
// as the library gives them back: which order each cooker leaves them in.
//   argv[1..3]: half extents (0.5 0.1 0.5)
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const NxVec3 H( argc > 1 ? (float)atof( argv[1] ) : 0.5f, argc > 2 ? (float)atof( argv[2] ) : 0.1f, argc > 3 ? (float)atof( argv[3] ) : 0.5f );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxVec3 P[8];
	for( int i=0; i<8; i++ ) P[i].set( ( i & 1 ) ? H.x : -H.x, ( i & 2 ) ? H.y : -H.y, ( i & 4 ) ? H.z : -H.z );
	NxConvexMesh* M = CookHull( P, 8 );
	const NxU32 NV = M->getCount( 0, NX_ARRAY_VERTICES ), NT = M->getCount( 0, NX_ARRAY_TRIANGLES );
	const NxVec3* V = (const NxVec3*)M->getBase( 0, NX_ARRAY_VERTICES );
	for( NxU32 i=0; i<NV; i++ ) printf( "v %u %7.4f %7.4f %7.4f\n", i, V[i].x, V[i].y, V[i].z );
	const NxU32* T = (const NxU32*)M->getBase( 0, NX_ARRAY_TRIANGLES );
	const NxU32 Stride = M->getStride( 0, NX_ARRAY_TRIANGLES );
	for( NxU32 t=0; t<NT; t++ )
	{
		if( Stride == 6 ) { const NxU16* S = (const NxU16*)M->getBase( 0, NX_ARRAY_TRIANGLES ) + 3 * t; printf( "t %u %u %u %u\n", t, S[0], S[1], S[2] ); }
		else printf( "t %u %u %u %u\n", t, T[3 * t], T[3 * t + 1], T[3 * t + 2] );
	}
	return 0;
}
