// Two bodies of physcall's ragdoll alone, as RunRagdoll makes them, no gravity, no ground, no joint: the contacts they
// report each step (on the first body: point in its frame, normal, separation, point force; "on2": the point on the
// second's first shape) and both bodies' motion.
//   argv[1], argv[2]: the bodies (default 1 b_LeftLegUpper, 4 b_reaper_cloth_front_01); argv[3]: steps (default 3);
//   argv[4]: the second moved that far along the first step's normal (0.4347 -0.8988 0.0557), out of the first;
//   argv[5]: 1 the first kinematic; argv[6]: every shape's restitution
#define main physcall_main
#include "../physcall.cpp"
#undef main

static NxActor* GFirst;
static NxActor* GSecond;
struct FPairDump : public NxUserContactReport
{
	int Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		NxContactStreamIterator It( Pair.stream );
		int Index = 0;
		while( It.goNextPair() )
		{
			while( It.goNextPatch() )
			{
				const NxVec3 Normal = It.getPatchNormal() * ( Pair.actors[0] == GFirst ? 1.0f : -1.0f );
				while( It.goNextPoint() )
				{
					NxVec3 Local;
					GFirst->getGlobalPose().multiplyByInverseRT( It.getPoint(), Local );
					NxVec3 OnSecond;
					GSecond->getShapes()[0]->getGlobalPose().multiplyByInverseRT( It.getPoint(), OnSecond );
					printf( "on2 %d %d %.5f %.5f %.5f\n", Step, Index, OnSecond.x, OnSecond.y, OnSecond.z );
					printf( "pt %d %d %.5f %.5f %.5f n %.4f %.4f %.4f sep %.5f f %.6f first=%d\n", Step, Index++, Local.x, Local.y, Local.z,
						Normal.x, Normal.y, Normal.z, It.getSeparation(), It.getPointNormalForce(), Pair.actors[0] == GFirst ? 1 : 0 );
				}
			}
		}
	}
};
static FPairDump GPair;

static NxActor* MakeRagBody( NxScene* Scene, int b )
{
	const FRagBody& R = GRagBodies[b];
	NxActorDesc Desc;
	NxBoxShapeDesc Boxes[2];
	NxSphereShapeDesc Spheres[2];
	NxCapsuleShapeDesc Capsules[2];
	int NumBoxes = 0, NumSpheres = 0, NumCapsules = 0;
	for( unsigned s=0; s<sizeof(GRagShapes)/sizeof(GRagShapes[0]); s++ )
	{
		const FRagShape& S = GRagShapes[s];
		if( S.Body != b )
		{
			continue;
		}
		NxMaterialDesc Mat;
		Mat.staticFriction = S.Material[0];
		Mat.dynamicFriction = S.Material[1];
		Mat.restitution = S.Material[2];
		Mat.frictionCombineMode = (NxCombineMode)S.FrictionCombine;
		Mat.restitutionCombineMode = (NxCombineMode)S.RestitutionCombine;
		const NxMaterialIndex Index = Scene->createMaterial( Mat )->getMaterialIndex();
		NxShapeDesc* Shape;
		if( S.Type == NX_SHAPE_BOX )
		{
			Boxes[NumBoxes].dimensions.set( S.Dims[0], S.Dims[1], S.Dims[2] );
			Shape = &Boxes[NumBoxes++];
		}
		else if( S.Type == NX_SHAPE_SPHERE )
		{
			Spheres[NumSpheres].radius = S.Dims[0];
			Shape = &Spheres[NumSpheres++];
		}
		else
		{
			Capsules[NumCapsules].radius = S.Dims[0];
			Capsules[NumCapsules].height = S.Dims[1];
			Shape = &Capsules[NumCapsules++];
		}
		Shape->localPose = RagPose( S.Local );
		Shape->materialIndex = Index;
		Shape->shapeFlags |= NX_SF_POINT_CONTACT_FORCE;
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
	return Scene->createActor( Desc );
}

int main( int argc, char** argv )
{
	const int A = argc > 1 ? atoi( argv[1] ) : 1, B = argc > 2 ? atoi( argv[2] ) : 4, Steps = argc > 3 ? atoi( argv[3] ) : 3;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const NxReal StepLength = 0.01833333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setStaticFriction( 0.7f );
	Default->setDynamicFriction( 0.7f );
	Default->setRestitution( 0.3f );
	NxActor* BodyA = MakeRagBody( Scene, A );
	NxActor* BodyB = MakeRagBody( Scene, B );
	const NxReal Shift = argc > 4 ? (NxReal)atof( argv[4] ) : 0.0f;
	BodyB->setGlobalPosition( BodyB->getGlobalPosition() - NxVec3( 0.4347f, -0.8988f, 0.0557f ) * Shift );
	GFirst = BodyA;
	GSecond = BodyB;
	if( argc > 6 )
	{
		NxActor* Both[2] = { BodyA, BodyB };
		for( int i=0; i<2; i++ )
		{
			for( NxU32 k=0; k<Both[i]->getNbShapes(); k++ )
			{
				Scene->getMaterialFromIndex( Both[i]->getShapes()[k]->getMaterial() )->setRestitution( (NxReal)atof( argv[6] ) );
			}
		}
	}
	if( argc > 5 && atoi( argv[5] ) )
	{
		BodyA->raiseBodyFlag( NX_BF_KINEMATIC );
	}
	Scene->setUserContactReport( &GPair );
	Scene->setActorPairFlags( *BodyA, *BodyB, NX_NOTIFY_FORCES | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	for( int s=1; s<=Steps; s++ )
	{
		GPair.Step = s;
		Step( Scene, StepLength );
		NxActor* Both[2] = { BodyA, BodyB };
		for( int i=0; i<2; i++ )
		{
			const NxVec3 P = Both[i]->getCMassGlobalPosition(), V = Both[i]->getLinearVelocity(), W = Both[i]->getAngularVelocity();
			printf( "body %d %d p %.6f %.6f %.6f v %.5f %.5f %.5f w %.4f %.4f %.4f\n", s, i, P.x, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z );
		}
	}
	return 0;
}
