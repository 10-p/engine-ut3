// A body on two box feet sliding on the ground (physcall rub.feet), the feet made in one order or the other: whether
// the library solves the pairs of a body's shapes in the order the shapes were made. Each step: speed along, sideways,
// pitch and yaw rates.
//   argv[1]: 0 the foot behind made first, 1 the foot ahead first; argv[2]: the ground as MakeRubGround (default 0)
//   argv[3]: a third shape, a ball between the feet, made 0 not at all, 1 first, 2 between, 3 last
// Built with physcall's own helpers (its main renamed).
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const int Order = argc > 1 ? atoi( argv[1] ) : 0;
	const int Ground = argc > 2 ? atoi( argv[2] ) : 0;
	const int Third = argc > 3 ? atoi( argv[3] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	NxMaterialDesc MatDesc;
	MatDesc.dynamicFriction = MatDesc.staticFriction = 0.7f;
	MatDesc.restitution = 0.0f;
	MatDesc.frictionCombineMode = NX_CM_MULTIPLY;
	MatDesc.restitutionCombineMode = NX_CM_MAX;
	NxMaterial* Material = Scene->createMaterial( MatDesc );
	MakeRubGround( Scene, Ground, Material, 0.7f );
	NxBoxShapeDesc Foot[2];
	NxSphereShapeDesc Ball;
	Ball.radius = 0.25f;
	Ball.materialIndex = Material->getMaterialIndex();
	NxActorDesc Desc;
	if( Third == 1 ) Desc.shapes.pushBack( &Ball );
	for( int f=0; f<2; f++ )
	{
		const int Which = Order ? 1 - f : f;
		Foot[f].dimensions.set( 0.5f, 0.25f, 0.2f );
		Foot[f].localPose.t.set( 0.0f, 0.0f, Which ? 0.8f : -0.8f );
		Foot[f].materialIndex = Material->getMaterialIndex();
		Desc.shapes.pushBack( &Foot[f] );
		if( Third == 2 && f == 0 ) Desc.shapes.pushBack( &Ball );
	}
	if( Third == 3 ) Desc.shapes.pushBack( &Ball );
	NxBodyDesc Body;
	Body.mass = 10.0f;
	Body.massSpaceInertia = NxVec3( 4.0f, 4.5f, 1.2f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.25f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=0; s<60; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, 5.0f ) );
	for( int s=1; s<=6; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "%d %.4f %.4f %.4f %.4f\n", s, V.z, V.x, W.x, W.y );
	}
	return 0;
}
