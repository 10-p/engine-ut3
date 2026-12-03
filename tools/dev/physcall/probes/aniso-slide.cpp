// aniso-slide: a box resting on a static plane or a flat height field (z up), its material anisotropic
// (NX_MF_ANISOTROPIC) or not, given a speed: each step's velocity, spin and the pair's forces.
//   args: flag fv mu dirx diry dirz angle speed [mug] [steps] [yaw] [onground]
//   (flag: anisotropic; fv: its V friction; mu, mug: the box's and the ground's friction; dir: the box's direction of
//   anisotropy; angle: of the speed from world x, degrees; yaw: the box's turn about z, degrees; onground 1: the
//   ground's material anisotropic instead)
//   environment: AB_FIELD a height field turned as UT3's terrain instead of the plane, AB_SCALE its cell size,
//   AB_X/AB_Y the box's place, AB_SHAPEMAT the field shape's own material without friction, AB_HOLES=<m> the first
//   row's samples of material m, AB_HOLEMAT the field's hole material (100)
#define main physcall_main
#include "../physcall.cpp"
#undef main

struct FABReport : public NxUserContactReport
{
	int Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 Events )
	{
		printf( "pair %d sum %.5f %.5f %.5f fr %.5f %.5f %.5f", Step, Pair.sumNormalForce.x, Pair.sumNormalForce.y, Pair.sumNormalForce.z,
			Pair.sumFrictionForce.x, Pair.sumFrictionForce.y, Pair.sumFrictionForce.z );
		NxContactStreamIterator It( Pair.stream );
		int n = 0;
		while( It.goNextPair() ) while( It.goNextPatch() ) { const NxVec3 N = It.getPatchNormal(); printf( " n %.4f %.4f %.4f", N.x, N.y, N.z ); while( It.goNextPoint() ) { n++; printf( " s %.5f f %.4f", It.getSeparation(), It.getPointNormalForce() ); } }
		printf( " points %d\n", n );
	}
};
static FABReport GAB;

int main( int argc, char** argv )
{
	setvbuf( stdout, NULL, _IONBF, 0 );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int Flag = atoi( argv[1] );
	const float Fv = atof( argv[2] ), Mu = atof( argv[3] );
	const NxVec3 Dir( atof( argv[4] ), atof( argv[5] ), atof( argv[6] ) );
	const float Angle = atof( argv[7] ) * 3.14159265f / 180.0f, Speed = atof( argv[8] );
	const float MuG = argc > 9 ? atof( argv[9] ) : 0.7f;
	const int Steps = argc > 10 ? atoi( argv[10] ) : 10;
	const float Yaw = argc > 11 ? atof( argv[11] ) * 3.14159265f / 180.0f : 0.0f;
	const int OnGround = argc > 12 ? atoi( argv[12] ) : 0;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, -9.81f ) );
	NxMaterialDesc MA, MG;
	MA.staticFriction = MA.dynamicFriction = Mu;
	MA.frictionCombineMode = NX_CM_MULTIPLY; MA.restitutionCombineMode = NX_CM_MAX;
	MG.staticFriction = MG.dynamicFriction = MuG;
	MG.frictionCombineMode = NX_CM_MULTIPLY; MG.restitutionCombineMode = NX_CM_MAX;
	NxMaterialDesc& An = OnGround ? MG : MA;
	if( Flag )
	{
		An.flags |= NX_MF_ANISOTROPIC;
		An.staticFrictionV = An.dynamicFrictionV = Fv;
		An.dirOfAnisotropy = Dir;
	}
	NxMaterial* BoxMat = Scene->createMaterial( MA );
	NxMaterial* GroundMat = Scene->createMaterial( MG );
	NxPlaneShapeDesc Plane;
	Plane.normal.set( 0.0f, 0.0f, 1.0f );
	Plane.materialIndex = GroundMat->getMaterialIndex();
	NxActorDesc GD;
	static NxHeightFieldSample Samples[33 * 33];
	NxHeightFieldShapeDesc FShape;
	if( getenv( "AB_FIELD" ) )
	{
		memset( Samples, 0, sizeof(Samples) );
		for( int i=0; i<33*33; i++ ) { Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED; Samples[i].materialIndex0 = Samples[i].materialIndex1 = GroundMat->getMaterialIndex(); }
		// AB_HOLES=<m>: the first row's samples take material m (a hole when m is the hole material, 100)
		for( int i=0; getenv( "AB_HOLES" ) && i<33; i++ ) Samples[i].materialIndex0 = Samples[i].materialIndex1 = atoi( getenv( "AB_HOLES" ) );
		NxHeightFieldDesc HDesc;
		HDesc.nbColumns = 33; HDesc.nbRows = 33; HDesc.samples = Samples; HDesc.sampleStride = sizeof(NxU32);
		HDesc.flags = NX_HF_NO_BOUNDARY_EDGES;
		FShape.heightField = GSdk->createHeightField( HDesc );
		const float L = getenv( "AB_SCALE" ) ? atof( getenv( "AB_SCALE" ) ) : 1.0f;
		FShape.heightScale = 0.01f; FShape.rowScale = L; FShape.columnScale = -L; FShape.holeMaterial = getenv( "AB_HOLEMAT" ) ? atoi( getenv( "AB_HOLEMAT" ) ) : 100;
		FShape.materialIndex = GroundMat->getMaterialIndex();
		if( getenv( "AB_SHAPEMAT" ) )
		{
			NxMaterialDesc MZ; MZ.staticFriction = MZ.dynamicFriction = 0.0f; MZ.frictionCombineMode = NX_CM_MULTIPLY; MZ.restitutionCombineMode = NX_CM_MAX;
			FShape.materialIndex = Scene->createMaterial( MZ )->getMaterialIndex();
		}
		GD.shapes.pushBack( &FShape );
		NxMat33 Up; Up.setColumn( 0, NxVec3( 1, 0, 0 ) ); Up.setColumn( 1, NxVec3( 0, 0, 1 ) ); Up.setColumn( 2, NxVec3( 0, -1, 0 ) );
		GD.globalPose = NxMat34( Up, NxVec3( -16.0f * L, -16.0f * L, 0.0f ) );
	}
	else GD.shapes.pushBack( &Plane );
	NxActor* Ground = Scene->createActor( GD );
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.5f, 0.25f ); Box.materialIndex = BoxMat->getMaterialIndex();
	NxActorDesc Desc; Desc.shapes.pushBack( &Box );
	NxBodyDesc Body; Body.mass = 10.0f; Body.massSpaceInertia.set( 1.0f, 3.5f, 4.0f ); Body.angularDamping = 0.0f; Body.linearDamping = 0.0f;
	Desc.body = &Body; Desc.density = 0.0f;
	NxMat33 R; R.rotZ( Yaw );
	Desc.globalPose = NxMat34( R, NxVec3( getenv( "AB_X" ) ? (float)atof( getenv( "AB_X" ) ) : 0.0f, getenv( "AB_Y" ) ? (float)atof( getenv( "AB_Y" ) ) : 0.0f, 0.25f ) );
	NxActor* A = Scene->createActor( Desc );
	Scene->setUserContactReport( &GAB );
	Scene->setActorPairFlags( *A, *Ground, NX_NOTIFY_ON_TOUCH | NX_NOTIFY_FORCES );
	for( int s=1; s<=30; s++ ) Step( Scene );
	A->setLinearVelocity( NxVec3( Speed * SetupCos( Angle ), Speed * SetupSin( Angle ), 0.0f ) );
	A->setAngularVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
	for( int s=1; s<=Steps; s++ )
	{
		GAB.Step = s;
		Step( Scene );
		const NxVec3 V = A->getLinearVelocity(), W = A->getAngularVelocity(), X = A->getGlobalPosition();
		printf( "body %d x %.6f %.6f %.6f v %.6f %.6f %.6f w %.6f %.6f %.6f\n", s, X.x, X.y, X.z, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
