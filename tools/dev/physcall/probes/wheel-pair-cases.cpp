// physcall's pair case with each wheel's contact printed step by step: wheel-pair-cases <first kind> <second kind> <speed> <aside> <from> <to>
// (kinds as EPairKind: 0 car, 1 heavy, 2 hover, 3 board, 4 debris, 5 gib, 6 kactor, 7 ragbody)
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const EPairKind KindA = (EPairKind)atoi( argv[1] ), KindB = (EPairKind)atoi( argv[2] );
	const NxReal SpeedA = atof( argv[3] ), Offset = atof( argv[4] );
	const int From = atoi( argv[5] ), To = atoi( argv[6] );
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxReal HalfA, HalfB, FrontA, BackA, FrontB, BackB;
	// (argv[7]: a debris box of this half height instead of the kind's second body; argv[8]: its group)
	NxActor* B;
	if( argc > 7 )
	{
		const NxReal HalfY = atof( argv[7] );
		NxBodyDesc DB; DB.angularDamping = 0.0f; DB.linearDamping = 0.01f; DB.solverIterationCount = 8; DB.maxAngularVelocity = 7.1906f;
		B = MakeBody( Scene, NxVec3( 0.0f, HalfY, 0.0f ), 13.599f, NxVec3( 65.5666f, 12.5441f, 73.3302f ), &DB, NxVec3( 1.5f, HalfY, 1.2f ), argc > 8 ? atoi( argv[8] ) : 15 );
		HalfB = 1.2f;
	}
	else
	{
		B = MakePairBody( Scene, KindB, 0.0f, HalfB, FrontB, BackB );
	}
	NxActor* A = MakePairBody( Scene, KindA, 0.0f, HalfA, FrontA, BackA );
	A->setGlobalPosition( A->getGlobalPosition() - NxVec3( 0.0f, 0.0f, HalfA + HalfB + 2.0f ) );
	B->setGlobalPosition( B->getGlobalPosition() + NxVec3( Offset, 0.0f, 0.0f ) );
	const bool bParked = KindB == PK_CAR || KindB == PK_HEAVY;
	for( int s=1; s<=To; s++ )
	{
		A->wakeUp();
		B->wakeUp();
		SetPairWheels( B, bParked ? 5.0f : 0.0f );
		if( s == 60 )
		{
			A->setLinearVelocity( A->getLinearVelocity() + NxVec3( 0.0f, 0.0f, SpeedA ) );
		}
		Step( Scene, StepLength );
		if( s < From ) continue;
		const NxVec3 PA = A->getGlobalPosition(), PB = B->getGlobalPosition();
		printf( "%3d A y=%.3f z=%.3f vy=%.3f vz=%.3f | B y=%.3f vy=%.3f vz=%.3f w=%.3f |", s, PA.y, PA.z, A->getLinearVelocity().y, A->getLinearVelocity().z, PB.y, B->getLinearVelocity().y, B->getLinearVelocity().z, B->getAngularVelocity().magnitude() );
		for( NxU32 i=0; i<A->getNbShapes(); i++ )
		{
			NxShape* Sh = A->getShapes()[i];
			if( Sh->getType() != NX_SHAPE_WHEEL ) continue;
			NxWheelContactData C; NxShape* Hit = ((NxWheelShape*)Sh)->getContact( C );
			printf( " %s%.0f", !Hit ? "-" : &Hit->getActor() == B ? "B" : "g", Hit ? C.contactForce : 0.0f );
		}
		printf( "\n" );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
