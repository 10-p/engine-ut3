// physcall kick's settling: a light box (a life ring's mass) stood on edge on the ground with its face at a wall and
// leaning into it, each step until it sleeps: where it is, how it moves, and how it is turned.
//   argv[1]: 1 the disc of sixteen sides instead of the box; argv[2]: restitution (default 0); argv[3]: steps (default 60)
//   argv[4]: 1 the wall made before the ground; argv[5]: friction (default 0.7); argv[6]: 1 every contact point
//   reported (physcall's contacts dump)
// Built with physcall's own helpers (its main renamed).
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	const bool bDisc = argc > 1 && atoi( argv[1] ) != 0;
	const NxReal Restitution = argc > 2 ? (NxReal)atof( argv[2] ) : 0.0f;
	const int Steps = argc > 3 ? atoi( argv[3] ) : 60;
	const bool bWallFirst = argc > 4 && atoi( argv[4] ) != 0;
	const NxReal Friction = argc > 5 ? (NxReal)atof( argv[5] ) : 0.7f;
	const bool bDump = argc > 6 && atoi( argv[6] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ) );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setDynamicFriction( Friction );
	Default->setStaticFriction( Friction );
	Default->setRestitution( Restitution );
	if( !bWallFirst ) MakeGround( Scene );
	{
		NxBoxShapeDesc Wall;
		Wall.dimensions.set( 8.0f, 3.0f, 0.5f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Wall );
		Desc.globalPose.t.set( 0.0f, 3.0f, 0.5f );
		Scene->createActor( Desc );
	}
	if( bWallFirst ) MakeGround( Scene );
	const NxReal Radius = 0.66f, Half = 0.16f, Skin = 0.025f;
	NxBodyDesc Body;
	Body.mass = 0.53f;
	Body.massSpaceInertia.set( 0.0619f, 0.0619f, 0.115f );
	Body.angularDamping = 0.0f;
	NxActorDesc Desc;
	NxBoxShapeDesc Box;
	NxConvexShapeDesc Disc;
	if( bDisc )
	{
		NxVec3 Points[32];
		for( int i=0; i<16; i++ )
		{
			const NxReal A = 2.0f * NxPi * i / 16.0f;
			Points[i].set( Radius * NxMath::cos( A ), Radius * NxMath::sin( A ), -Half );
			Points[16 + i].set( Radius * NxMath::cos( A ), Radius * NxMath::sin( A ), Half );
		}
		Disc.meshData = CookHull( Points, 32 );
		Desc.shapes.pushBack( &Disc );
	}
	else
	{
		Box.dimensions.set( Radius, Radius, Half );
		Desc.shapes.pushBack( &Box );
	}
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Radius + Skin, -Half - Skin );
	NxActor* Actor = Scene->createActor( Desc );
	Actor->setAngularVelocity( NxVec3( 0.3f, 0.0f, 0.0f ) );
	if( bDump )
	{
		GDump.Watched = Actor;
		GDump.Name = "kick";
		Scene->setUserContactReport( &GDump );
		for( NxU32 a=0; a<Scene->getNbActors(); a++ )
		{
			if( Scene->getActors()[a] != Actor )
			{
				Scene->setActorPairFlags( *Actor, *Scene->getActors()[a], NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
			}
		}
	}
	for( int s=1; s<=Steps; s++ )
	{
		GDump.Step = s;
		Step( Scene );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		const NxVec3 Up = Actor->getGlobalOrientation().getColumn( 1 );
		printf( "%2d %d y %.4f z %.4f  v %7.4f %7.4f  w %7.4f  tilt %7.4f\n", s, Actor->isSleeping() ? 1 : 0, P.y, P.z, V.y, V.z, W.x, Up.z );
	}
	return 0;
}
