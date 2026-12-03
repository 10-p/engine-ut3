// field-drift: a box resting on a flat height field (17 x 17 samples of 0), gravity along the height axis; prints the box's
// position and velocity each step. args: turn (1 = height axis to world z, 0 = y up) steps friction [sink]
#define main physcall_main
#include "physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int Turn = atoi( argv[1] ), Steps = atoi( argv[2] );
	const float Fr = atof( argv[3] ), Sink = argc > 4 ? atof( argv[4] ) : 0.0f;
	NxScene* Scene = MakeScene( Turn ? NxVec3( 0.0f, 0.0f, -9.81f ) : NxVec3( 0.0f, -9.81f, 0.0f ) );
	NxMaterial* M0 = Scene->getMaterialFromIndex( 0 );
	M0->setStaticFriction( Fr ); M0->setDynamicFriction( Fr ); M0->setRestitution( 0.0f );
	static NxHeightFieldSample Samples[17 * 17];
	memset( Samples, 0, sizeof(Samples) );
	for( int i=0; i<17*17; i++ ) Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
	NxHeightFieldDesc HDesc;
	HDesc.nbColumns = 17; HDesc.nbRows = 17; HDesc.samples = Samples; HDesc.sampleStride = sizeof(NxU32);
	HDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
	NxHeightField* Field = GSdk->createHeightField( HDesc );
	NxHeightFieldShapeDesc Shape;
	Shape.heightField = Field;
	Shape.heightScale = 0.01f; Shape.rowScale = 0.32f; Shape.columnScale = -0.32f;
	Shape.holeMaterial = 2;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Shape );
	NxMat33 Up;
	if( Turn ) { Up.setColumn( 0, NxVec3( 1, 0, 0 ) ); Up.setColumn( 1, NxVec3( 0, 0, 1 ) ); Up.setColumn( 2, NxVec3( 0, -1, 0 ) ); }
	else Up.id();
	Desc.globalPose = NxMat34( Up, Turn ? NxVec3( -8.0f * 0.32f, -8.0f * 0.32f, -0.04f ) : NxVec3( -8.0f * 0.32f, -0.04f, 8.0f * 0.32f ) );
	Scene->createActor( Desc );
	NxBoxShapeDesc Box; Box.dimensions.set( 0.2f, 0.1f, 0.1f );
	NxBodyDesc Body; Body.mass = 1.0f; Body.massSpaceInertia.set( 0.1f, 0.1f, 0.1f );
	NxActorDesc BDesc; BDesc.shapes.pushBack( &Box ); BDesc.body = &Body; BDesc.density = 0.0f;
	const float H = -0.04f + 0.1f - Sink;
	BDesc.globalPose.t = Turn ? NxVec3( 0.5f, 0.0f, H ) : NxVec3( 0.5f, H, 0.0f );
	NxActor* B = Scene->createActor( BDesc );
	for( int s=1; s<=Steps; s++ )
	{
		Step( Scene );
		const NxVec3 P = B->getGlobalPosition(), V = B->getLinearVelocity();
		// rows: along x, the height axis, the other axis
		if( Turn ) printf( "%d p %.9g %.9g %.9g v %.9g %.9g %.9g\n", s, P.x, P.z, P.y, V.x, V.z, V.y );
		else printf( "%d p %.9g %.9g %.9g v %.9g %.9g %.9g\n", s, P.x, P.y, P.z, V.x, V.y, V.z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
