// The order 2.7.3 solves the contacts of several shapes of one body against one ground shape (for gdb): a body on
// balls resting on the ground, a few steps.
//   argv[1] ground: 0 the plane, 1 a static box slab (top at 0), 2 a slab made after the body, 3 two slabs (two static
//   actors, x below and above 0), 4 the same in one static actor
//   argv[2] steps; then per ball "x z" (local position; radius 0.25), in the order the shapes are made. With LATE=<step>
//   in the environment the first ball starts half a unit up and is let down to the others at that step.
#define main physcall_main
#include "../physcall.cpp"
#undef main

static void Ground( NxScene* Scene, int Kind )
{
	NxActorDesc Desc;
	NxPlaneShapeDesc Plane;
	NxBoxShapeDesc Slab;
	if( Kind == 0 )
	{
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Desc.shapes.pushBack( &Plane );
	}
	else if( Kind == 3 || Kind == 4 )
	{
		NxBoxShapeDesc Half[2];
		for( int h=0; h<2; h++ )
		{
			Half[h].dimensions.set( 2.45f, 0.5f, 5.0f );
			Half[h].localPose.t.set( h ? 2.5f : -2.5f, -0.5f, 0.0f );
		}
		if( Kind == 4 )
		{
			Desc.shapes.pushBack( &Half[0] );
			Desc.shapes.pushBack( &Half[1] );
			Scene->createActor( Desc );
		}
		else
		{
			for( int h=0; h<2; h++ )
			{
				NxActorDesc One;
				One.shapes.pushBack( &Half[h] );
				Scene->createActor( One );
			}
		}
		return;
	}
	else
	{
		Slab.dimensions.set( 5.0f, 0.5f, 5.0f );
		Slab.localPose.t.set( 0.0f, -0.5f, 0.0f );
		Desc.shapes.pushBack( &Slab );
	}
	Scene->createActor( Desc );
}

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -9.8f, 0.0f ) );
	const int Kind = atoi( argv[1] );
	const int Steps = atoi( argv[2] );
	if( Kind != 2 )
	{
		Ground( Scene, Kind );
	}
	NxSphereShapeDesc Balls[8];
	NxActorDesc Desc;
	int n = 0;
	for( int a=3; a+1<argc && n<8; a+=2, n++ )
	{
		Balls[n].radius = 0.25f;
		Balls[n].localPose.t.set( (NxReal)atof( argv[a] ), ( n == 0 && getenv( "LATE" ) ) ? 0.5f : 0.0f, (NxReal)atof( argv[a+1] ) );
		Desc.shapes.pushBack( &Balls[n] );
	}
	NxBodyDesc Body;
	Body.mass = 10.0f;
	Body.massSpaceInertia.set( 1.0e6f, 1.0e6f, 1.0e6f );
	Body.solverIterationCount = 4;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.249f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( Kind == 2 )
	{
		Ground( Scene, 1 );
	}
	const int Late = getenv( "LATE" ) ? atoi( getenv( "LATE" ) ) : 0;
	for( int s=1; s<=Steps; s++ )
	{
		if( s == Late )
		{
			NxShape* First = Actor->getShapes()[0];
			First->setLocalPosition( NxVec3( First->getLocalPosition().x, 0.0f, First->getLocalPosition().z ) );
		}
		Actor->wakeUp();
		Step( Scene );
		printf( "step %d y %.6f\n", s, Actor->getGlobalPosition().y );
	}
	return 0;
}
