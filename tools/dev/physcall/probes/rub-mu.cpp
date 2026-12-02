// A box sliding on its face (physcall rublaw), by friction: each step the speed lost, the speed up, the pitch rate
// and the yaw rate, to read how the library limits friction at a patch's points.
//   argv[1]: friction (default 0.7); argv[2]: iterations (default 8); argv[3]: the ground as MakeRubGround (default 0)
//   argv[4]: the box's half length (default 1); argv[5]: half height (default 0.25); argv[6]: the slide's direction in
//   degrees from +z towards +x (default 0); argv[7]: the steps it rests first (default 60; 0: made at its resting depth)
//   argv[8]: the box turned about the vertical by so many degrees (default 0)
// Built with physcall's own helpers (its main renamed).
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const NxReal Friction = argc > 1 ? (NxReal)atof( argv[1] ) : 0.7f;
	const NxU32 Iterations = argc > 2 ? atoi( argv[2] ) : 8;
	const int Ground = argc > 3 ? atoi( argv[3] ) : 0;
	const NxReal Length = argc > 4 ? (NxReal)atof( argv[4] ) : 1.0f;
	const NxReal Half = argc > 5 ? (NxReal)atof( argv[5] ) : 0.25f;
	const NxReal Angle = argc > 6 ? (NxReal)atof( argv[6] ) * NxPi / 180.0f : 0.0f;
	const int Rest = argc > 7 ? atoi( argv[7] ) : 60;
	const NxReal Yaw = argc > 8 ? (NxReal)atof( argv[8] ) * NxPi / 180.0f : 0.0f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const NxReal StepLength = 1.0f / 60.0f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 1 );
	NxMaterialDesc MatDesc;
	MatDesc.dynamicFriction = MatDesc.staticFriction = Friction;
	MatDesc.restitution = 0.0f;
	MatDesc.frictionCombineMode = NX_CM_MULTIPLY;
	NxMaterial* Material = Scene->createMaterial( MatDesc );
	MakeRubGround( Scene, Ground, Material, Friction );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 0.5f, Half, Length );
	Box.materialIndex = Material->getMaterialIndex();
	const NxReal Mass = 10.0f;
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * ( Half * Half + Length * Length ) / 3.0f, Mass * ( 0.25f + Length * Length ) / 3.0f, Mass * ( 0.25f + Half * Half ) / 3.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = Body.sleepAngularVelocity = 0.0f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Rest ? Half : Half - 0.05f, 0.0f );
	Desc.globalPose.M.rotY( Yaw );
	NxActor* Actor = Scene->createActor( Desc );
	for( int s=0; s<Rest; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	const NxVec3 Dir( NxMath::sin( Angle ), 0.0f, NxMath::cos( Angle ) );
	Actor->setLinearVelocity( Dir * 5.0f );
	for( int s=1; s<=12; s++ )
	{
		const NxReal Before = Actor->getLinearVelocity().dot( Dir );
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "%2d lost %8.5f  vy %8.5f vx %8.5f  wx %8.5f wy %8.5f wz %8.5f  y %8.5f\n", s, Before - V.dot( Dir ), V.y, V.x, W.x, W.y, W.z, Actor->getGlobalPosition().y - Half );
	}
	return 0;
}
