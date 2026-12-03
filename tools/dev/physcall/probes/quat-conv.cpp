// quat-conv: how a pose matrix becomes the library's quaternion. N actors with one box each; the turn in a static
// actor's pose (mode 0), in the shape's local pose (1), set on a body by setGlobalPose (2), in a body's pose (4).
// Prints the matrix, the actor's quaternion and matrix, the shape's global matrix, as float bits. args: mode count seed
#define main physcall_main
#include "physcall.cpp"
#undef main

static unsigned GSeed = 1;
static double Rnd() { GSeed = GSeed * 1103515245u + 12345u; return ( ( GSeed >> 8 ) & 0xffffff ) / 16777216.0; }
static unsigned Bits( float f ) { unsigned u; memcpy( &u, &f, 4 ); return u; }

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	const int Mode = atoi( argv[1] ), Count = atoi( argv[2] );
	GSeed = atoi( argv[3] );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, -9.81f ) );
	for( int i=0; i<Count; i++ )
	{
		NxMat33 M;
		if( i == 0 ) { M.setColumn( 0, NxVec3( 1, 0, 0 ) ); M.setColumn( 1, NxVec3( 0, 0, 1 ) ); M.setColumn( 2, NxVec3( 0, -1, 0 ) ); }
		else if( i < 24 )
		{
			// the 24 axis-aligned turns
			static const int P[6][3] = { {0,1,2}, {0,2,1}, {1,0,2}, {1,2,0}, {2,0,1}, {2,1,0} };
			const int p = ( i / 4 ) % 6, sgn = i % 4;
			NxReal C[3][3] = { {0,0,0}, {0,0,0}, {0,0,0} };
			const float s0 = ( sgn & 1 ) ? -1.0f : 1.0f, s1 = ( sgn & 2 ) ? -1.0f : 1.0f;
			C[P[p][0]][0] = s0; C[P[p][1]][1] = s1;
			NxVec3 a( C[0][0], C[1][0], C[2][0] ), b( C[0][1], C[1][1], C[2][1] ), c = a.cross( b );
			M.setColumn( 0, a ); M.setColumn( 1, b ); M.setColumn( 2, c );
		}
		else
		{
			double ax = Rnd() * 2 - 1, ay = Rnd() * 2 - 1, az = Rnd() * 2 - 1, an = Rnd() * 6.283185307;
			const double l = sqrt( ax*ax + ay*ay + az*az ); ax /= l; ay /= l; az /= l;
			const double c = cos( an ), s = sin( an ), t = 1 - c;
			double R[3][3] = { { t*ax*ax + c, t*ax*ay - s*az, t*ax*az + s*ay }, { t*ax*ay + s*az, t*ay*ay + c, t*ay*az - s*ax }, { t*ax*az - s*ay, t*ay*az + s*ax, t*az*az + c } };
			for( int r=0; r<3; r++ ) for( int k=0; k<3; k++ ) M(r,k) = (float)R[r][k];
		}
		NxBoxShapeDesc Box; Box.dimensions.set( 0.1f, 0.1f, 0.1f );
		NxActorDesc Desc;
		if( Mode == 1 ) Box.localPose.M = M;
		Desc.shapes.pushBack( &Box );
		if( Mode == 0 || Mode == 4 ) Desc.globalPose.M = M;
		Desc.globalPose.t.set( 10.0f * i, 0.0f, 0.0f );
		NxBodyDesc Body; Body.mass = 1.0f; Body.massSpaceInertia.set( 1.0f, 1.0f, 1.0f );
		if( Mode >= 2 && Mode != 5 ) { Desc.body = &Body; Desc.density = 0.0f; if( Mode == 3 ) Body.flags |= NX_BF_KINEMATIC; }
		NxActor* A = Scene->createActor( Desc );
		if( Mode == 2 ) A->setGlobalPose( NxMat34( M, NxVec3( 10.0f * i, 0.0f, 0.0f ) ) );
		if( Mode == 3 ) { A->moveGlobalPose( NxMat34( M, NxVec3( 10.0f * i, 0.0f, 0.0f ) ) ); }
		const NxQuat Q = A->getGlobalOrientationQuat();
		const NxMat33 AM = A->getGlobalOrientation();
		const NxMat34 SP = A->getShapes()[0]->getGlobalPose();
		printf( "%d M", i ); for( int r=0; r<3; r++ ) for( int k=0; k<3; k++ ) printf( " %08x", Bits( M(r,k) ) );
		printf( " Q %08x %08x %08x %08x", Bits( Q.x ), Bits( Q.y ), Bits( Q.z ), Bits( Q.w ) );
		printf( " A" ); for( int r=0; r<3; r++ ) for( int k=0; k<3; k++ ) printf( " %08x", Bits( AM(r,k) ) );
		printf( " S" ); for( int r=0; r<3; r++ ) for( int k=0; k<3; k++ ) printf( " %08x", Bits( SP.M(r,k) ) );
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
