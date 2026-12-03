// wheel-corner: a body with a box and four wheel shapes falls tail first onto a flat height field turned as UT3's terrain
// (z up); the box's rear corner lands while the rear wheels touch. Prints each step's reported pairs (shape kinds,
// separation, normal force per point, the pair's summed force) and the body's velocity. args: wheels (0/1) pitch
// (radians, tail down) speed (down) steps
#define main physcall_main
#include "physcall.cpp"
#undef main

struct FWCDump : public NxUserContactReport
{
	int Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		printf( "pair %d events %u sum %.4f %.4f %.4f fr %.4f %.4f %.4f\n", Step, InEvents, Pair.sumNormalForce.x, Pair.sumNormalForce.y, Pair.sumNormalForce.z,
			Pair.sumFrictionForce.x, Pair.sumFrictionForce.y, Pair.sumFrictionForce.z );
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
		{
			const int K0 = It.getShape( 0 )->getType(), K1 = It.getShape( 1 )->getType();
			while( It.goNextPatch() )
			{
				const NxVec3 N = It.getPatchNormal();
				while( It.goNextPoint() )
				{
					const NxVec3 P = It.getPoint();
					printf( "  pt %d %d n %.5f %.5f %.5f p %.4f %.4f %.4f s %.5f f %.4f\n", K0, K1, N.x, N.y, N.z, P.x, P.y, P.z, It.getSeparation(), It.getPointNormalForce() );
				}
			}
		}
	}
};
static FWCDump GWC;

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int bWheels = atoi( argv[1] );
	const float Pitch = atof( argv[2] ), Speed = atof( argv[3] );
	const int Steps = atoi( argv[4] );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, -9.81f ) );
	static NxHeightFieldSample Samples[33 * 33];
	memset( Samples, 0, sizeof(Samples) );
	for( int i=0; i<33*33; i++ ) Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
	NxHeightFieldDesc HDesc;
	HDesc.nbColumns = 33; HDesc.nbRows = 33; HDesc.samples = Samples; HDesc.sampleStride = sizeof(NxU32);
	HDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
	NxHeightField* Field = GSdk->createHeightField( HDesc );
	NxHeightFieldShapeDesc Shape;
	Shape.heightField = Field; Shape.heightScale = 0.01f; Shape.rowScale = 1.0f; Shape.columnScale = -1.0f; Shape.holeMaterial = 2;
	NxActorDesc GDesc; GDesc.shapes.pushBack( &Shape );
	NxMat33 Up; Up.setColumn( 0, NxVec3( 1, 0, 0 ) ); Up.setColumn( 1, NxVec3( 0, 0, 1 ) ); Up.setColumn( 2, NxVec3( 0, -1, 0 ) );
	GDesc.globalPose = NxMat34( Up, NxVec3( -16.0f, -16.0f, 0.0f ) );
	NxActor* Ground = Scene->createActor( GDesc );
	NxBoxShapeDesc Box; Box.dimensions.set( 2.0f, 1.0f, 0.4f );
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc; Desc.shapes.pushBack( &Box );
	for( int w=0; w<4 && bWheels; w++ )
	{
		Wheels[w].radius = 0.5f; Wheels[w].suspensionTravel = 0.1f;
		Wheels[w].suspension.spring = 2000.0f; Wheels[w].suspension.damper = 100.0f; Wheels[w].suspension.targetValue = 0.0f;
		Wheels[w].inverseWheelMass = 0.1f;
		NxMat33 R; R.setColumn( 0, NxVec3( 1, 0, 0 ) ); R.setColumn( 1, NxVec3( 0, 0, 1 ) ); R.setColumn( 2, NxVec3( 0, -1, 0 ) );
		Wheels[w].localPose = NxMat34( R, NxVec3( ( w & 1 ) ? 1.5f : -1.5f, ( w & 2 ) ? 1.0f : -1.0f, 0.2f ) );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body; Body.mass = 27.0f; Body.massSpaceInertia.set( 15.0f, 40.0f, 45.0f ); Body.angularDamping = 0.0f;
	Body.linearVelocity.set( 0.0f, 0.0f, -Speed );
	Desc.body = &Body; Desc.density = 0.0f;
	NxMat33 P; P.rotY( -Pitch );
	Desc.globalPose = NxMat34( P, NxVec3( 0.0f, 0.0f, 0.4f + 2.0f * sinf( Pitch ) + 0.02f ) );
	NxActor* A = Scene->createActor( Desc );
	Scene->setUserContactReport( &GWC );
	Scene->setActorPairFlags( *A, *Ground, NX_NOTIFY_ON_START_TOUCH | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_FORCES );
	for( int s=1; s<=Steps; s++ )
	{
		GWC.Step = s;
		Step( Scene );
		const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity(), X = A->getGlobalPosition();
		printf( "body %d x %.5f %.5f %.5f v %.5f %.5f %.5f w %.5f %.5f %.5f\n", s, X.x, X.y, X.z, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
