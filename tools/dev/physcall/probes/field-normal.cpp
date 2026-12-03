// field-normal: a box sunk 0.05 into a flat height field (the ragdoll probe's: 17 x 17 samples of 0, its height axis turned to
// z), the reported contacts of step 1 (point, normal, separation). args: rowScale colScale heightScale x y [turn: 1 = the
// ragdoll's turn of the height axis to z, 0 = none (y up)] [box yaw degrees]
#define main physcall_main
#include "physcall.cpp"
#undef main

struct FFieldNDump : public NxUserContactReport
{
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
			while( It.goNextPatch() )
			{
				const NxVec3 N = It.getPatchNormal();
				while( It.goNextPoint() )
				{
					const NxVec3 P = It.getPoint();
					printf( "c %.5f %.5f %.5f  n %.9g %.9g %.9g  sep %.6f\n", P.x, P.y, P.z, N.x, N.y, N.z, It.getSeparation() );
				}
			}
	}
};
static FFieldNDump GFieldDump;

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float RowS = atof( argv[1] ), ColS = atof( argv[2] ), HS = atof( argv[3] ), X = atof( argv[4] ), Y = atof( argv[5] );
	const int Turn = argc > 6 ? atoi( argv[6] ) : 1;
	const float Yaw = argc > 7 ? atof( argv[7] ) * 3.14159265f / 180.0f : 0.0f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	static NxHeightFieldSample Samples[17 * 17];
	memset( Samples, 0, sizeof(Samples) );
	for( int i=0; i<17*17; i++ ) Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
	NxHeightFieldDesc HDesc;
	HDesc.nbColumns = 17; HDesc.nbRows = 17; HDesc.samples = Samples; HDesc.sampleStride = sizeof(NxU32);
	HDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
	NxHeightField* Field = GSdk->createHeightField( HDesc );
	NxHeightFieldShapeDesc Shape;
	Shape.heightField = Field;
	Shape.heightScale = HS; Shape.rowScale = RowS; Shape.columnScale = ColS;
	Shape.holeMaterial = 2;
	Shape.shapeFlags = NX_SF_FEATURE_INDICES | NX_SF_VISUALIZATION;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Shape );
	NxMat33 Up;
	if( Turn ) { Up.setColumn( 0, NxVec3( 1, 0, 0 ) ); Up.setColumn( 1, NxVec3( 0, 0, 1 ) ); Up.setColumn( 2, NxVec3( 0, -1, 0 ) ); }
	else Up.id();
	Desc.globalPose = NxMat34( Up, Turn ? NxVec3( -8.0f * RowS, -8.0f * fabsf( ColS ), -0.04f ) : NxVec3( -8.0f * RowS, -0.04f, 8.0f * fabsf( ColS ) ) );
	NxActor* Ground = Scene->createActor( Desc );
	{
		const NxQuat Q = Ground->getGlobalOrientationQuat(); const NxMat33 M = Ground->getGlobalOrientation();
		printf( "q %.9g %.9g %.9g %.9g\n", Q.x, Q.y, Q.z, Q.w );
		for( int r=0; r<3; r++ ) printf( "m %.9g %.9g %.9g\n", M(r,0), M(r,1), M(r,2) );
		NxMat34 SP = Ground->getShapes()[0]->getGlobalPose();
		for( int r=0; r<3; r++ ) printf( "s %.9g %.9g %.9g\n", SP.M(r,0), SP.M(r,1), SP.M(r,2) );
	}
	NxBoxShapeDesc Box; Box.dimensions.set( 0.2f, 0.1f, 0.1f );
	NxBodyDesc Body; Body.mass = 1.0f; Body.massSpaceInertia.set( 0.1f, 0.1f, 0.1f );
	NxActorDesc BDesc; BDesc.shapes.pushBack( &Box ); BDesc.body = &Body; BDesc.density = 0.0f;
	NxMat33 R; R.rotZ( Yaw );
	if( !Turn ) R.rotY( Yaw );
	BDesc.globalPose.M = R;
	BDesc.globalPose.t = Turn ? NxVec3( X, Y, -0.04f + 0.1f - 0.05f ) : NxVec3( X, -0.04f + 0.1f - 0.05f, Y );
	NxActor* B = Scene->createActor( BDesc );
	Scene->setUserContactReport( &GFieldDump );
	Scene->setActorPairFlags( *B, *Ground, NX_NOTIFY_ON_START_TOUCH | NX_NOTIFY_ON_TOUCH );
	Step( Scene );
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
