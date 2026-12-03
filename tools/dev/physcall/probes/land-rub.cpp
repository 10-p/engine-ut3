// A box landing on a plane while it slides, with friction (the landing of physcall kick, without the wall): the step
// it lands and the two after, by its tilt about the way it slides and its spin.
//   argv[1]: tilt in radians about x (default 0.02); argv[2]: spin about x (default 0.3); argv[3]: speed along z
//   (default 0); argv[4]: friction (default 0.7); argv[5]: half sizes x y z (default 0.66 0.66 0.16, three numbers)
// Built with physcall's own helpers (its main renamed).
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const NxReal Tilt = argc > 1 ? (NxReal)atof( argv[1] ) : 0.02f;
	const NxReal Spin = argc > 2 ? (NxReal)atof( argv[2] ) : 0.3f;
	const NxReal Speed = argc > 3 ? (NxReal)atof( argv[3] ) : 0.0f;
	const NxReal Friction = argc > 4 ? (NxReal)atof( argv[4] ) : 0.7f;
	const NxVec3 Half = argc > 7 ? NxVec3( (NxReal)atof( argv[5] ), (NxReal)atof( argv[6] ), (NxReal)atof( argv[7] ) ) : NxVec3( 0.66f, 0.66f, 0.16f );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ) );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setDynamicFriction( Friction );
	Default->setStaticFriction( Friction );
	MakeGround( Scene );
	NxBodyDesc Body;
	Body.mass = 0.53f;
	Body.massSpaceInertia.set( 0.0619f, 0.0619f, 0.115f );
	Body.angularDamping = 0.0f;
	NxBoxShapeDesc Box;
	Box.dimensions = Half;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Half.y + 0.025f, 0.0f );
	Desc.globalPose.M.rotX( Tilt );
	NxActor* Actor = Scene->createActor( Desc );
	Actor->setAngularVelocity( NxVec3( Spin, 0.0f, 0.0f ) );
	Actor->setLinearVelocity( NxVec3( 0.0f, 0.0f, Speed ) );
	for( int s=1; s<=8; s++ )
	{
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "%d y %.4f z %.4f  v %7.4f %7.4f %7.4f  w %7.4f %7.4f %7.4f\n", s, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	return 0;
}
