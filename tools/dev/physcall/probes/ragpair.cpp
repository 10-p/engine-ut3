// Bodies of physcall's ragdoll made alone, as RunRagdoll makes them, without joints: the overlap of two at creation
// and how they are pushed apart. argv[1] steps; argv[2] gravity 0/1; argv[3] ground (as RunRagdoll's: 0 field, 1
// plane, 3 none); then the body indices in the order they are made. CONTACTS=1 prints what the contact-modify
// callback is handed (2.7.3 changes with it on). Each step: every body's velocity and spin.
#define main physcall_main
#include "../physcall.cpp"
#undef main

class FRagDump : public NxUserContactModify
{
public:
	virtual bool onContactConstraint( NxU32& changeFlags, const NxShape* shape0, const NxShape* shape1, const NxU32 f0,
		const NxU32 f1, NxContactCallbackData& data )
	{
		printf( "C %p %p local0 %.5f %.5f %.5f err %.6f %.6f %.6f\n", (void*)&shape0->getActor(), (void*)&shape1->getActor(),
			data.localpos0.x, data.localpos0.y, data.localpos0.z, data.error.x, data.error.y, data.error.z );
		changeFlags = 0;
		return true;
	}
};

int main( int argc, char** argv )
{
	const int Steps = argc > 1 ? atoi( argv[1] ) : 2;
	const bool bGravity = argc > 2 && atoi( argv[2] ) != 0;
	const int Ground = argc > 3 ? atoi( argv[3] ) : 3;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	static FRagDump Dump;
	const bool bDump = getenv( "CONTACTS" ) != 0;
	const NxReal StepLength = 0.01833333f;
	NxScene* Scene = MakeScene( bGravity ? NxVec3( 0.0f, 0.0f, -20.8f ) : NxVec3( 0.0f ), StepLength, 2 );
	if( bDump ) Scene->setUserContactModify( &Dump );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setStaticFriction( 0.7f );
	Default->setDynamicFriction( 0.7f );
	Default->setRestitution( 0.3f );
	if( Ground == 1 )
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 0.0f, 1.0f );
		Plane.d = -0.04f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		Scene->createActor( Desc );
	}
	if( Ground == 0 )
	{
		// (RunRagdoll's flat height field)
		static NxHeightFieldSample Samples[17 * 17];
		memset( Samples, 0, sizeof(Samples) );
		for( int i=0; i<17*17; i++ ) Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
		NxHeightFieldDesc FDesc;
		FDesc.nbColumns = 17; FDesc.nbRows = 17; FDesc.samples = Samples; FDesc.sampleStride = sizeof(NxU32); FDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
		NxHeightField* Field = GSdk->createHeightField( FDesc );
		NxHeightFieldShapeDesc Shape;
		Shape.heightField = Field;
		Shape.shapeFlags = NX_SF_FEATURE_INDICES | NX_SF_VISUALIZATION;
		Shape.heightScale = 0.01f; Shape.rowScale = 0.32f; Shape.columnScale = -0.32f; Shape.holeMaterial = 2;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Shape );
		NxMat33 Up;
		Up.setColumn( 0, NxVec3( 1.0f, 0.0f, 0.0f ) ); Up.setColumn( 1, NxVec3( 0.0f, 0.0f, 1.0f ) ); Up.setColumn( 2, NxVec3( 0.0f, -1.0f, 0.0f ) );
		Desc.globalPose = NxMat34( Up, NxVec3( -8.0f * 0.32f, -8.0f * 0.32f, -0.04f ) );
		Scene->createActor( Desc );
	}
	NxActor* Made[16];
	int NumMade = 0;
	for( int a=4; a<argc && NumMade<16; a++ )
	{
		const int b = atoi( argv[a] );
		const FRagBody& R = GRagBodies[b];
		NxActorDesc Desc;
		NxBoxShapeDesc Boxes[2];
		NxSphereShapeDesc Spheres[2];
		NxCapsuleShapeDesc Capsules[2];
		int NumBoxes = 0, NumSpheres = 0, NumCapsules = 0;
		for( unsigned s=0; s<sizeof(GRagShapes)/sizeof(GRagShapes[0]); s++ )
		{
			const FRagShape& S = GRagShapes[s];
			if( S.Body != b ) continue;
			NxMaterialDesc Mat;
			Mat.staticFriction = S.Material[0];
			Mat.dynamicFriction = S.Material[1];
			Mat.restitution = S.Material[2];
			Mat.frictionCombineMode = (NxCombineMode)S.FrictionCombine;
			Mat.restitutionCombineMode = (NxCombineMode)S.RestitutionCombine;
			const NxMaterialIndex Index = Scene->createMaterial( Mat )->getMaterialIndex();
			NxShapeDesc* Shape;
			if( S.Type == NX_SHAPE_BOX ) { Boxes[NumBoxes].dimensions.set( S.Dims[0], S.Dims[1], S.Dims[2] ); Shape = &Boxes[NumBoxes++]; }
			else if( S.Type == NX_SHAPE_SPHERE ) { Spheres[NumSpheres].radius = S.Dims[0]; Shape = &Spheres[NumSpheres++]; }
			else { Capsules[NumCapsules].radius = S.Dims[0]; Capsules[NumCapsules].height = S.Dims[1]; Shape = &Capsules[NumCapsules++]; }
			Shape->localPose = RagPose( S.Local );
			Shape->materialIndex = Index;
			Desc.shapes.pushBack( Shape );
		}
		NxBodyDesc Body;
		Body.mass = R.Mass;
		Body.massSpaceInertia.set( R.Inertia[0], R.Inertia[1], R.Inertia[2] );
		Body.massLocalPose = RagPose( R.CMass );
		Body.linearDamping = R.LinDamp;
		Body.angularDamping = R.AngDamp;
		Body.maxAngularVelocity = R.MaxAng;
		Body.solverIterationCount = R.Iterations;
		Body.sleepDamping = R.SleepDamp;
		Body.flags |= NX_BF_ENERGY_SLEEP_TEST;
		Desc.body = &Body;
		Desc.density = 0.0f;
		Desc.dominanceGroup = 20;
		Desc.globalPose = RagPose( R.Pose );
		Made[NumMade] = Scene->createActor( Desc );
		if( bDump ) Made[NumMade]->raiseActorFlag( NX_AF_CONTACT_MODIFICATION );
		printf( "body %d = %p\n", b, (void*)Made[NumMade] );
		NumMade++;
	}
	for( int s=1; s<=Steps; s++ )
	{
		Scene->simulate( StepLength );
		Scene->flushStream();
		Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
		for( int i=0; i<NumMade; i++ )
		{
			const NxVec3 V = Made[i]->getLinearVelocity(), W = Made[i]->getAngularVelocity();
			printf( "%d %d v %.5f %.5f %.5f w %.5f %.5f %.5f\n", s, i, V.x, V.y, V.z, W.x, W.y, W.z );
		}
	}
	return 0;
}
