// When a body falls asleep, no gravity, no contact: each step's speed and whether it sleeps.
//   argv[1] mode: 0 drifting at a constant speed; 1 on a spring to a fixed point (a D6 joint's linear drive), let go
//   from a displacement; 2 two bodies on one spring each, joined to each other (an island of two); 3 as 1, but a
//   second body sits apart, untouched
//   argv[2]: the speed (mode 0) or displacement (1-3); argv[3]: 1 the energy test (NX_BF_ENERGY_SLEEP_TEST);
//   argv[4]: the spring (100); argv[5]: the drive's damping (0); argv[6]: the body's linear damping (0);
//   argv[7]: 1 spin instead of move (the angular speed, mode 0); mode 4: a pendulum (argv[2] its angle, argv[4] its
//   length), mode 5: two pendulums joined by a free joint (an island),
//   argv[8] the second's angle
#define main physcall_main
#include "../physcall.cpp"
#undef main

static NxActor* MakeFree( NxScene* Scene, const NxVec3& At, bool bEnergy, NxReal LinDamp )
{
	NxBodyDesc Body;
	Body.mass = 1.0f;
	Body.massSpaceInertia.set( 0.1f, 0.1f, 0.1f );
	Body.linearDamping = LinDamp;
	Body.angularDamping = 0.0f;
	if( bEnergy )
	{
		Body.flags |= NX_BF_ENERGY_SLEEP_TEST;
	}
	NxSphereShapeDesc Ball;
	Ball.radius = 0.2f;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Ball );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t = At;
	return Scene->createActor( Desc );
}

static void Spring( NxScene* Scene, NxActor* A, NxActor* B, NxReal K, NxReal C )
{
	NxD6JointDesc D;
	D.actor[0] = A;
	D.actor[1] = B;
	D.localAnchor[0].zero();
	D.localAnchor[1] = B ? NxVec3( 0.0f, 0.0f, 0.0f ) : A->getGlobalPosition();
	D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_FREE;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
	D.xDrive.driveType = NX_D6JOINT_DRIVE_POSITION;
	D.xDrive.spring = K;
	D.xDrive.damping = C;
	D.xDrive.forceLimit = 1.0e30f;
	D.drivePosition.zero();
	if( !Scene->createJoint( D ) )
		fprintf( stderr, "no spring joint (valid %d)\n", D.isValid() ? 1 : 0 );
}

int main( int argc, char** argv )
{
	const int Mode = argc > 1 ? atoi( argv[1] ) : 0;
	const NxReal X = argc > 2 ? (NxReal)atof( argv[2] ) : 0.05f;
	const bool bEnergy = argc > 3 && atoi( argv[3] ) != 0;
	const NxReal K = argc > 4 ? (NxReal)atof( argv[4] ) : 100.0f, C = argc > 5 ? (NxReal)atof( argv[5] ) : 0.0f;
	const NxReal LinDamp = argc > 6 ? (NxReal)atof( argv[6] ) : 0.0f;
	const bool bSpin = argc > 7 && atoi( argv[7] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	NxScene* Scene = MakeScene( Mode >= 4 ? NxVec3( 0.0f, -9.81f, 0.0f ) : NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxActor* A = MakeFree( Scene, NxVec3( 0.0f, 1.0f, 0.0f ), bEnergy, LinDamp );
	NxActor* B = NULL;
	if( Mode >= 4 )
	{
		const NxReal L = K;
		A->setGlobalPosition( NxVec3( L * NxMath::sin( X ), -L * NxMath::cos( X ), 0.0f ) );
		NxD6JointDesc J;
		J.actor[0] = A;
		J.actor[1] = NULL;
		J.setGlobalAnchor( NxVec3( 0.0f, 0.0f, 0.0f ) );
		J.xMotion = J.yMotion = J.zMotion = NX_D6JOINT_MOTION_LOCKED;
		J.swing1Motion = J.swing2Motion = J.twistMotion = NX_D6JOINT_MOTION_FREE;
		Scene->createJoint( J );
		if( Mode == 5 )
		{
			const NxReal X2 = argc > 8 ? (NxReal)atof( argv[8] ) : X;
			B = MakeFree( Scene, NxVec3( 3.0f + L * NxMath::sin( X2 ), -L * NxMath::cos( X2 ), 0.0f ), bEnergy, LinDamp );
			NxD6JointDesc J2;
			J2.actor[0] = B;
			J2.actor[1] = NULL;
			J2.setGlobalAnchor( NxVec3( 3.0f, 0.0f, 0.0f ) );
			J2.xMotion = J2.yMotion = J2.zMotion = NX_D6JOINT_MOTION_LOCKED;
			J2.swing1Motion = J2.swing2Motion = J2.twistMotion = NX_D6JOINT_MOTION_FREE;
			Scene->createJoint( J2 );
			NxD6JointDesc F;
			F.actor[0] = A;
			F.actor[1] = B;
			F.setGlobalAnchor( A->getGlobalPosition() );
			F.xMotion = F.yMotion = F.zMotion = NX_D6JOINT_MOTION_FREE;
			F.swing1Motion = F.swing2Motion = F.twistMotion = NX_D6JOINT_MOTION_FREE;
			Scene->createJoint( F );
		}
	}
	else if( Mode == 0 )
	{
		if( bSpin )
			A->setAngularVelocity( NxVec3( 0.0f, X, 0.0f ) );
		else
			A->setLinearVelocity( NxVec3( X, 0.0f, 0.0f ) );
	}
	else
	{
		Spring( Scene, A, NULL, K, C );
		if( Mode == 2 || Mode == 3 )
		{
			B = MakeFree( Scene, NxVec3( 0.0f, 1.0f, 3.0f ), bEnergy, LinDamp );
			if( Mode == 2 )
			{
				Spring( Scene, B, NULL, K, C );
				NxD6JointDesc J;
				J.actor[0] = A;
				J.actor[1] = B;
				J.localAnchor[0].set( 0.0f, 0.0f, 1.5f );
				J.localAnchor[1].set( 0.0f, 0.0f, -1.5f );
				J.xMotion = J.yMotion = J.zMotion = NX_D6JOINT_MOTION_FREE;
				J.swing1Motion = J.swing2Motion = J.twistMotion = NX_D6JOINT_MOTION_FREE;
				Scene->createJoint( J );
			}
		}
		A->setGlobalPosition( A->getGlobalPosition() + NxVec3( X, 0.0f, 0.0f ) );
	}
	int Asleep = 0, BAsleep = 0;
	for( int s=1; s<=400; s++ )
	{
		Step( Scene );
		const NxReal V = bSpin && Mode == 0 ? A->getAngularVelocity().y : A->getLinearVelocity().x;
		if( s <= 3 || ( !Asleep && A->isSleeping() ) || s % 20 == 0 )
		{
			printf( "%d %.5f %d\n", s, V, A->isSleeping() ? 1 : 0 );
		}
		if( !Asleep && A->isSleeping() )
			Asleep = s;
		if( B && !BAsleep && B->isSleeping() )
			BAsleep = s;
	}
	printf( "asleep %d other %d\n", Asleep, BAsleep );
	return 0;
}
