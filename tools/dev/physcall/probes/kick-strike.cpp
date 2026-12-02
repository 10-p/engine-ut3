// physcall kick's box without its settling: made touching the wall (face at z = 0), on the ground or in the air, and
// given the kick's speed at once; its speed and spin after each of three steps.
//   argv[1]: friction (0.7); argv[2]: restitution (0.3); argv[3]: 1 on the ground (1); argv[4]: gap to the wall (0)
//   argv[5], argv[6], argv[7]: the speed (2.976 1.285 3.264); argv[8], argv[9]: the box turned about x, then y (degrees);
//   argv[10]: the box's solver iterations
#define main physcall_main
#include "../physcall.cpp"
#undef main

static NxActor* GBox;
struct FKickDump : public NxUserContactReport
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
				while( It.goNextPoint() )
				{
					NxVec3 Local;
					GBox->getGlobalPose().multiplyByInverseRT( It.getPoint(), Local );
					printf( "pt %d %d %.4f %.4f %.4f sep %.4f\n", Step, Index++, Local.x, Local.y, Local.z, It.getSeparation() );
				}
			}
		}
	}
};
static FKickDump GKick;

int main( int argc, char** argv )
{
	const NxReal Mu = argc > 1 ? (NxReal)atof( argv[1] ) : 0.7f, E = argc > 2 ? (NxReal)atof( argv[2] ) : 0.3f;
	const bool bGround = argc > 3 ? atoi( argv[3] ) != 0 : true;
	const NxReal Gap = argc > 4 ? (NxReal)atof( argv[4] ) : 0.0f;
	const NxVec3 V( argc > 5 ? (NxReal)atof( argv[5] ) : 2.976f, argc > 6 ? (NxReal)atof( argv[6] ) : 1.285f, argc > 7 ? (NxReal)atof( argv[7] ) : 3.264f );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ) );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setDynamicFriction( Mu );
	Default->setStaticFriction( Mu );
	Default->setRestitution( E );
	if( bGround )
	{
		MakeGround( Scene );
	}
	{
		NxBoxShapeDesc Wall;
		Wall.dimensions.set( 8.0f, 3.0f, 0.5f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Wall );
		Desc.globalPose.t.set( 0.0f, 3.0f, 0.5f );
		Scene->createActor( Desc );
	}
	const NxReal Radius = 0.66f, Half = 0.16f;
	NxBodyDesc Body;
	Body.mass = 0.53f;
	Body.massSpaceInertia.set( 0.0619f, 0.0619f, 0.115f );
	Body.angularDamping = 0.0f;
	if( argc > 10 )
	{
		Body.solverIterationCount = atoi( argv[10] );
	}
	NxBoxShapeDesc Box;
	Box.dimensions.set( Radius, Radius, Half );
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, bGround ? Radius : 2.0f, -Half - Gap );
	if( argc > 9 )
	{
		NxMat33 Rx, Ry;
		Rx.rotX( (NxReal)atof( argv[8] ) * NxPi / 180.0f );
		Ry.rotY( (NxReal)atof( argv[9] ) * NxPi / 180.0f );
		Desc.globalPose.M = Ry * Rx;
	}
	NxActor* Actor = Scene->createActor( Desc );
	Actor->setLinearVelocity( V );
	GBox = Actor;
	Scene->setUserContactReport( &GKick );
	Scene->setActorPairFlags( *Actor, *Scene->getActors()[bGround ? 1 : 0], NX_NOTIFY_FORCES | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	for( int s=1; s<=3; s++ )
	{
		GKick.Step = s;
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), L = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "%d p %.4f %.4f %.4f v %.4f %.4f %.4f w %.4f %.4f %.4f\n", s, P.x, P.y, P.z, L.x, L.y, L.z, W.x, W.y, W.z );
	}
	return 0;
}
