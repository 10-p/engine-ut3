// A hull cooked from a box's eight corners (input order: bit 0 x, bit 1 y, bit 2 z), its cooked vertices and triangles
// as the library gives them back: which order each cooker leaves them in.
//   argv[1..3]: half extents (0.5 0.1 0.5); argv[4]: 0 the box's corners, 1 the same in another input order, 2 a
//   wedge (the box's bottom face and its top face's +z edge), 3 an octagonal prism along y, 4 a tilted box (its
//   corners turned 20 degrees about z, then 35 about y), 5 a disc of 16 sides (radius x, half thickness z)
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const NxVec3 H( argc > 1 ? (float)atof( argv[1] ) : 0.5f, argc > 2 ? (float)atof( argv[2] ) : 0.1f, argc > 3 ? (float)atof( argv[3] ) : 0.5f );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	COOKING(NxInitCooking)( NULL, &GOutput );
	const int Kind = argc > 4 ? atoi( argv[4] ) : 0;
	NxVec3 P[32];
	int N = 8;
	for( int i=0; i<8; i++ ) P[i].set( ( i & 1 ) ? H.x : -H.x, ( i & 2 ) ? H.y : -H.y, ( i & 4 ) ? H.z : -H.z );
	if( Kind == 1 )
	{
		static const int Order[8] = { 5, 2, 7, 0, 3, 6, 1, 4 };
		NxVec3 Q[8];
		for( int i=0; i<8; i++ ) Q[i] = P[Order[i]];
		for( int i=0; i<8; i++ ) P[i] = Q[i];
	}
	else if( Kind == 2 )
	{
		const NxVec3 Q[6] = { NxVec3( -H.x, -H.y, -H.z ), NxVec3( H.x, -H.y, -H.z ), NxVec3( -H.x, -H.y, H.z ), NxVec3( H.x, -H.y, H.z ),
			NxVec3( -H.x, H.y, H.z ), NxVec3( H.x, H.y, H.z ) };
		for( int i=0; i<6; i++ ) P[i] = Q[i];
		N = 6;
	}
	else if( Kind == 3 )
	{
		for( int i=0; i<8; i++ )
		{
			const double A = 2.0 * 3.14159265358979 * ( i + 0.5 ) / 8.0;
			P[i].set( (NxReal)( H.x * cos( A ) ), -H.y, (NxReal)( H.z * sin( A ) ) );
			P[8 + i].set( P[i].x, H.y, P[i].z );
		}
		N = 16;
	}
	else if( Kind == 5 )
	{
		for( int i=0; i<16; i++ )
		{
			const double A = 2.0 * 3.14159265358979 * i / 16.0;
			P[i].set( (NxReal)( H.x * cos( A ) ), (NxReal)( H.x * sin( A ) ), -H.z );
			P[16 + i].set( P[i].x, P[i].y, H.z );
		}
		N = 32;
	}
	else if( Kind == 4 )
	{
		NxMat33 Rz, Ry; Rz.rotZ( 20.0f * NxPi / 180.0f ); Ry.rotY( 35.0f * NxPi / 180.0f );
		for( int i=0; i<8; i++ ) P[i] = Ry * ( Rz * P[i] );
	}
	for( int i=0; i<N; i++ ) printf( "in %d %7.4f %7.4f %7.4f\n", i, P[i].x, P[i].y, P[i].z );
	NxConvexMesh* M = CookHull( P, N );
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
