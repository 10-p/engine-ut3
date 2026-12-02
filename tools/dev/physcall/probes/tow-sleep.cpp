// physcall tow.wall's board, each step from 150: its squared speed and spin, its mass-normalized energy, whether it sleeps.
//   argv[1]: 1 the wall a heavy body (tow.wall.dyn)
#define main physcall_main
#include "../physcall.cpp"
#undef main

static void TowProbe( const char* Name, int Mode, bool bDynamicWall = false, NxU32 Iterations = 8, NxReal StepLength = 0.018333f )
{
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	const NxReal Speed = 6.0f;
	// the towing vehicle's hull, the cable's far end half a unit inside its face (x = 0)
	NxActor* Wall = NULL;
	if( Mode == 3 )
	{
		NxBoxShapeDesc Box;
		Box.dimensions.set( 2.0f, 1.0f, 2.0f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Box );
		Desc.globalPose.t.set( 2.0f, 0.0f, 0.0f );
		NxBodyDesc Body;
		if( bDynamicWall )
		{
			Body.mass = 400.0f;
			Body.massSpaceInertia.set( 500.0f, 700.0f, 500.0f );
			Body.angularDamping = 0.0f;
			Body.solverIterationCount = 8;
			Desc.body = &Body;
			Desc.density = 0.0f;
			Desc.dominanceGroup = 15;
		}
		Wall = Scene->createActor( Desc );
	}
	// the stand-in: a kinematic body without collision at the towing vehicle's place
	NxActor* Truck;
	{
		NxSphereShapeDesc Sphere;
		Sphere.radius = 1.0f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Sphere );
		Desc.flags |= NX_AF_DISABLE_COLLISION;
		NxBodyDesc Body;
		Body.flags |= NX_BF_KINEMATIC;
		Desc.body = &Body;
		Desc.density = 1.0f;
		Desc.globalPose.t.set( Mode == 3 ? 2.0f : 0.0f, 0.0f, 0.0f );
		Truck = Scene->createActor( Desc );
	}
	const NxVec3 TruckAnchor = Mode == 3 ? NxVec3( -1.5f, 0.0f, 0.0f ) : NxVec3( 0.0f, 0.0f, 0.0f );
	// the board: the game's mass and inertia, the cable at its front
	NxBodyDesc BoardBody;
	BoardBody.angularDamping = 0.0f;
	BoardBody.linearDamping = 0.01f;
	BoardBody.solverIterationCount = Iterations;
	const NxVec3 BoardAnchor( 0.6f, 0.0f, 0.0f );
	const NxReal Length = Mode == 2 ? 8.0f : 6.0f;
	NxActor* Board = MakeBody( Scene, NxVec3( ( Mode == 3 ? 0.5f : 0.0f ) - Length - BoardAnchor.x, 0.0f, 0.0f ), 12.8156f, NxVec3( 6.9861f, 12.3972f, 9.8470f ), &BoardBody,
		NxVec3( 0.6f, 0.1f, 0.3f ), 16 );
	NxD6JointDesc Tow;
	Tow.actor[0] = Board;
	Tow.actor[1] = Truck;
	Tow.localAnchor[0] = BoardAnchor;
	Tow.localAnchor[1] = TruckAnchor;
	Tow.localAxis[0].set( 1.0f, 0.0f, 0.0f );
	Tow.localNormal[0].set( 0.0f, 1.0f, 0.0f );
	Tow.localAxis[1].set( 1.0f, 0.0f, 0.0f );
	Tow.localNormal[1].set( 0.0f, 1.0f, 0.0f );
	Tow.xMotion = Tow.yMotion = Tow.zMotion = NX_D6JOINT_MOTION_LIMITED;
	Tow.twistMotion = Tow.swing1Motion = Tow.swing2Motion = NX_D6JOINT_MOTION_FREE;
	Tow.linearLimit.value = 6.0f;
	Tow.linearLimit.spring = 30.0f;
	Tow.linearLimit.damping = 6.0f;
	Tow.jointFlags = NX_JF_COLLISION_ENABLED;
	NxD6Joint* Joint = (NxD6Joint*)Scene->createJoint( Tow );
	NxReal Limit = 6.0f;
	NxReal TruckX = Truck->getGlobalPosition().x;
	for( int s=1; s<=240; s++ )
	{
		if( ( Mode == 0 || Mode == 3 ) && s > 10 && Limit > 0.0f )
		{
			// (the engine: CurrentTowDistance less the change speed times the frame, SetLinearLimitSize)
			Limit = NxMath::max( Limit - Speed * StepLength, 0.0f );
			NxD6JointDesc Desc;
			Joint->saveToDesc( Desc );
			Desc.linearLimit.value = Limit;
			Joint->loadFromDesc( Desc );
		}
		if( Mode == 1 && s > 10 )
		{
			TruckX += 10.0f * StepLength;
			NxMat34 Pose = Truck->getGlobalPose();
			Pose.t.x = TruckX;
			Truck->moveGlobalPose( Pose );
		}
		if( Mode == 3 && bDynamicWall )
		{
			// (the stand-in follows the vehicle, as MoveKinActorTransform puts it at the vehicle's place each tick)
			Truck->moveGlobalPose( Wall->getGlobalPose() );
		}
		Step( Scene, StepLength );
		if( s >= 150 )
		{
			const NxVec3 A = Board->getGlobalPose() * BoardAnchor;
			const NxVec3 B = Truck->getGlobalPose() * TruckAnchor;
			{ const NxVec3 V = Board->getLinearVelocity(), Wl = Board->getAngularVelocity(); const NxVec3 I = Board->getMassSpaceInertiaTensor(); const NxVec3 Wb = Board->getGlobalOrientation() % Wl; const NxReal E = 0.5f * V.magnitudeSquared() + 0.5f * ( I.x*Wb.x*Wb.x + I.y*Wb.y*Wb.y + I.z*Wb.z*Wb.z ) / Board->getMass(); printf( "%d v2 %.3e w2 %.3e e %.3e sleep %d\n", s, V.magnitudeSquared(), Wl.magnitudeSquared(), E, Board->isSleeping() ? 1 : 0 ); }
		}
	}
	GSdk->releaseScene( *Scene );
}

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	TowProbe( "wall", 3, argc > 1 && atoi( argv[1] ) != 0 );
	return 0;
}
