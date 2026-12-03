// A convex hull (a box's eight corners, the Hellbender's size and mass) let fall onto a sloped height field and
// striking it fast: its height, speed and spin each step from the strike, and the contacts of the first two.
//   argv[1]: the slope (the field's rise along x per unit, 0.2); argv[2]: the speed down (9); argv[3]: the hull
//   turned about z (degrees, 0); argv[4]: 1 a box shape instead of the hull
#define main physcall_main
#include "../physcall.cpp"
#undef main

struct FSlopeDump : public NxUserContactReport
{
	int Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
			while( It.goNextPatch() )
				while( It.goNextPoint() )
				{
					const NxVec3 P = It.getPoint();
					printf( "pt %d %.4f %.4f %.4f sep %.4f\n", Step, P.x, P.y, P.z, It.getSeparation() );
				}
	}
};
static FSlopeDump GSlope;

int main( int argc, char** argv )
{
	const NxReal Slope = argc > 1 ? (NxReal)atof( argv[1] ) : 0.2f, Speed = argc > 2 ? (NxReal)atof( argv[2] ) : 9.0f;
	const NxReal Turn = argc > 3 ? (NxReal)atof( argv[3] ) : 0.0f;
	const bool bBox = argc > 4 && atoi( argv[4] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	COOKING(NxInitCooking)( NULL, &GOutput );
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	// (the field: 33 by 33 samples a unit apart, rising along x)
	static NxHeightFieldSample Samples[33 * 33];
	memset( Samples, 0, sizeof(Samples) );
	const NxReal HeightScale = 0.01f;
	for( int r=0; r<33; r++ )
		for( int c=0; c<33; c++ )
		{
			Samples[r * 33 + c].height = (NxI16)( r * Slope / HeightScale );
			Samples[r * 33 + c].tessFlag = NX_HF_0TH_VERTEX_SHARED;
		}
	NxHeightFieldDesc FieldDesc;
	FieldDesc.nbColumns = 33;
	FieldDesc.nbRows = 33;
	FieldDesc.samples = Samples;
	FieldDesc.sampleStride = sizeof(NxU32);
	FieldDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
	NxHeightField* Field = GSdk->createHeightField( FieldDesc );
	NxHeightFieldShapeDesc FieldShape;
	FieldShape.heightField = Field;
	FieldShape.heightScale = HeightScale;
	FieldShape.rowScale = 1.0f;
	FieldShape.columnScale = 1.0f;
	FieldShape.holeMaterial = 2;
	NxActorDesc GroundDesc;
	GroundDesc.shapes.pushBack( &FieldShape );
	GroundDesc.globalPose.t.set( -16.0f, -16.0f * Slope, -16.0f );
	NxActor* Ground = Scene->createActor( GroundDesc );
	const NxVec3 Half( 1.2f, 0.5f, 2.0f );
	NxVec3 Points[8];
	for( int i=0; i<8; i++ )
		Points[i].set( ( i & 1 ) ? Half.x : -Half.x, ( i & 2 ) ? Half.y : -Half.y, ( i & 4 ) ? Half.z : -Half.z );
	NxConvexShapeDesc Hull;
	NxBoxShapeDesc Box;
	if( bBox )
	{
		Box.dimensions = Half;
	}
	else
	{
		Hull.meshData = CookHull( Points, 8 );
	}
	NxBodyDesc Body;
	Body.mass = 80.0f;
	Body.massSpaceInertia.set( 80.0f * 1.4f, 80.0f * 2.0f, 80.0f * 0.9f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	NxActorDesc Desc;
	Desc.shapes.pushBack( bBox ? (NxShapeDesc*)&Box : (NxShapeDesc*)&Hull );
	Desc.body = &Body;
	Desc.density = 0.0f;
	NxMat33 R;
	R.rotZ( Turn * NxPi / 180.0f );
	Desc.globalPose.M = R;
	Desc.globalPose.t.set( 0.0f, 1.5f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	Actor->setLinearVelocity( NxVec3( 0.0f, -Speed, 0.0f ) );
	Scene->setUserContactReport( &GSlope );
	Scene->setActorPairFlags( *Actor, *Ground, NX_NOTIFY_FORCES | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	int Struck = 0;
	for( int s=1; s<=40; s++ )
	{
		GSlope.Step = ( Struck && s - Struck < 2 ) || !Struck ? s : -1;
		Step( Scene, StepLength );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		if( !Struck && V.y > -Speed - 20.8f * StepLength * s + 0.5f )
			Struck = s;
		if( Struck && s - Struck < 6 )
			printf( "%d y %.4f v %.4f %.4f %.4f w %.4f %.4f %.4f\n", s, P.y, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	return 0;
}
