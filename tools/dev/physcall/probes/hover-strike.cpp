// physcall hover.land.heavy's hull striking the ground without its wheels, from one state on both libraries.
//   hover-strike dump <steps>: the case as physcall runs it, wheels on; prints the body's state after <steps>
//   hover-strike strike px py pz qx qy qz qw vx vy vz wx wy wz [steps]: the hull alone (its box, mass and inertia)
//   made in that state, stepped: its speed, spin and height each step, and the contacts of the first step;
//   hover-strike strikew ...: the same with its wheels on (their spin starts at none)
#define main physcall_main
#include "../physcall.cpp"
#undef main

struct FStrikeDump : public NxUserContactReport
{
	int Step;
	virtual void onContactNotify( NxContactPair& Pair, NxU32 InEvents )
	{
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
		{
			while( It.goNextPatch() )
			{
				while( It.goNextPoint() )
				{
					const NxVec3 P = It.getPoint();
					printf( "pt %d %.4f %.4f %.4f sep %.5f f %.3f\n", Step, P.x, P.y, P.z, It.getSeparation(), It.getPointNormalForce() );
				}
			}
		}
	}
};
static FStrikeDump GStrike;

static NxActor* MakeHull( NxScene* Scene, bool bWheels )
{
	const NxReal Mass = 78.019f;
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.2f, 1.5f );
	Box.localPose.t.set( 0.0f, 0.5f, 0.0f );
	Box.shapeFlags |= NX_SF_POINT_CONTACT_FORCE;
	NxWheelShapeDesc Wheels[3];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	const NxVec3 Places[3] = { NxVec3( 2.0067f, -0.0902f, -0.9633f ), NxVec3( -1.9933f, -0.0902f, -0.9633f ), NxVec3( 0.0067f, -0.0902f, 1.6367f ) };
	for( int w=0; w<3 && bWheels; w++ )
	{
		Wheels[w].radius = 0.2f;
		Wheels[w].suspensionTravel = 2.9f;
		Wheels[w].suspension.spring = 20.0f;
		Wheels[w].suspension.damper = 1.0f;
		Wheels[w].suspension.targetValue = 0.0f;
		Wheels[w].inverseWheelMass = 1.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = 20000.0f;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = 20000.0f;
		Wheels[w].localPose.t = Places[w];
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( 12.5796f * Mass / 7.8019f, 25.7483f * Mass / 7.8019f, 17.0408f * Mass / 7.8019f );
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.01f;
	Body.maxAngularVelocity = 7.1906f;
	Body.solverIterationCount = 8;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 3.45f, 0.0f );
	return Scene->createActor( Desc );
}

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	const bool bDump = argc > 1 && !strcmp( argv[1], "dump" );
	NxActor* Actor = MakeHull( Scene, bDump || ( argc > 1 && !strcmp( argv[1], "strikew" ) ) );
	if( bDump )
	{
		Actor->setLinearVelocity( NxVec3( 10.1f, -4.6f, 12.9f ) );
		const int Steps = argc > 2 ? atoi( argv[2] ) : 20;
		for( int s=1; s<=Steps; s++ )
		{
			Actor->wakeUp();
			Step( Scene, StepLength );
		}
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		NxQuat Q = Actor->getGlobalOrientationQuat();
		printf( "%.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", P.x, P.y, P.z, Q.x, Q.y, Q.z, Q.w, V.x, V.y, V.z, W.x, W.y, W.z );
		return 0;
	}
	NxReal A[13];
	for( int i=0; i<13; i++ )
	{
		A[i] = (NxReal)atof( argv[2 + i] );
	}
	NxQuat Q;
	Q.setXYZW( A[3], A[4], A[5], A[6] );
	Actor->setGlobalPosition( NxVec3( A[0], A[1], A[2] ) );
	Actor->setGlobalOrientationQuat( Q );
	Actor->setLinearVelocity( NxVec3( A[7], A[8], A[9] ) );
	Actor->setAngularVelocity( NxVec3( A[10], A[11], A[12] ) );
	Scene->setUserContactReport( &GStrike );
	Scene->setActorPairFlags( *Actor, *Scene->getActors()[0], NX_NOTIFY_FORCES | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	const int Steps = argc > 15 ? atoi( argv[15] ) : 4;
	for( int s=1; s<=Steps; s++ )
	{
		GStrike.Step = s;
		Actor->wakeUp();
		Step( Scene, StepLength );
		const NxVec3 P = Actor->getGlobalPosition(), V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		printf( "s %d y %.5f v %.4f %.4f %.4f w %.4f %.4f %.4f\n", s, P.y, V.x, V.y, V.z, W.x, W.y, W.z );
	}
	return 0;
}
