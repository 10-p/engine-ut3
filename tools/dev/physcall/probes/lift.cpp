// A box lying on a plane (no gravity, no friction) is tipped about one bottom edge so that the other edge leaves the
// plane by a little in one step, while it slides along x: does the next step still hold the lifted corners?
//   argv[1] start depth of the bottom face (0.001); argv[2] tip angle in one step (0.003 rad); argv[3] slide in one step
//   (0); argv[4] steps resting before the tip (5); argv[5] 1: the box is a cooked hull of its corners; argv[6] 1: contacts printed
// The tip step and the two after are printed; an addForce of nothing marks the tip for the gdb stream scripts.
#define main physcall_main
#include "../physcall.cpp"
#undef main

static void P9( const NxVec3& V ) { printf( " %.9f %.9f %.9f", V.x, V.y, V.z ); }
static int GStepNo = -1;
class FDump : public NxUserContactModify
{
public:
	virtual bool onContactConstraint( NxU32& changeFlags, const NxShape* shape0, const NxShape* shape1, const NxU32 featureIndex0,
		const NxU32 featureIndex1, NxContactCallbackData& data )
	{
		printf( "C %d local %.6f %.6f %.6f err %.6f %.6f %.6f\n", GStepNo, data.localpos1.x, data.localpos1.y, data.localpos1.z, data.error.x, data.error.y, data.error.z );
		changeFlags = 0;
		return true;
	}
};

int main( int argc, char** argv )
{
	const NxReal Depth = argc > 1 ? (NxReal)atof( argv[1] ) : 0.001f;
	const NxReal Tip = argc > 2 ? (NxReal)atof( argv[2] ) : 0.003f;
	const NxReal Slide = argc > 3 ? (NxReal)atof( argv[3] ) : 0.0f;
	const int Rest = argc > 4 ? atoi( argv[4] ) : 5;
	const bool bHull = argc > 5 && atoi( argv[5] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	COOKING(NxInitCooking)( NULL, &GOutput );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ) );
	static FDump Dump;
	const bool bDump = argc > 6 && atoi( argv[6] ) != 0;
	if( bDump ) Scene->setUserContactModify( &Dump );
	NxMaterial* Default = Scene->getMaterialFromIndex( 0 );
	Default->setDynamicFriction( 0.0f );
	Default->setStaticFriction( 0.0f );
	Default->setRestitution( 0.0f );
	MakeGround( Scene );
	const NxVec3 Half( 0.66f, 0.16f, 0.66f );
	NxBodyDesc Body;
	Body.mass = 0.53f;
	Body.massSpaceInertia.set( 0.0619f, 0.115f, 0.0619f );
	Body.angularDamping = 0.0f;
	Body.linearDamping = 0.0f;
	NxActorDesc Desc;
	NxBoxShapeDesc Box;
	NxConvexShapeDesc Hull;
	if( bHull )
	{
		NxVec3 Points[8];
		for( int i=0; i<8; i++ )
		{
			Points[i].set( (i & 1) ? Half.x : -Half.x, (i & 2) ? Half.y : -Half.y, (i & 4) ? Half.z : -Half.z );
		}
		Hull.meshData = CookHull( Points, 8 );
		Desc.shapes.pushBack( &Hull );
	}
	else
	{
		Box.dimensions = Half;
		Desc.shapes.pushBack( &Box );
	}
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, Half.y - Depth, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	if( bDump ) Actor->raiseActorFlag( NX_AF_CONTACT_MODIFICATION );
	Actor->setSleepLinearVelocity( 0.0f );
	Actor->setSleepAngularVelocity( 0.0f );
	for( int s=0; s<Rest; s++ )
	{
		Actor->setLinearVelocity( NxVec3( 0.001f, 0.0f, 0.0f ) );
		Actor->setAngularVelocity( NxVec3( 0.0f ) );
		Actor->wakeUp( 10.0f );
		Step( Scene );
	}
	// (turning about the bottom edge at z = -Half.z: the edge at +z rises by 2 Half.z Tip in the step)
	const NxReal Dt = 1.0f / 60.0f;
	const NxVec3 W( Tip / Dt, 0.0f, 0.0f );
	const NxVec3 Pivot = Actor->getGlobalPose() * NxVec3( 0.0f, -Half.y, -Half.z );
	const NxVec3 V = W.cross( Actor->getCMassGlobalPosition() - Pivot ) * -1.0f;
	Actor->addForce( NxVec3( 0.0f ), NX_IMPULSE );
	Actor->setAngularVelocity( W * -1.0f );
	Actor->setLinearVelocity( V + NxVec3( Slide / Dt, 0.0f, 0.0f ) );
	for( int s=1; s<=3; s++ )
	{
		GStepNo = s;
		Actor->wakeUp( 10.0f );
		Step( Scene );
		const NxQuat Q = Actor->getGlobalOrientationQuat();
		printf( "%d", s );
		P9( Actor->getGlobalPosition() );
		printf( " q %.9f %.9f %.9f %.9f", Q.x, Q.y, Q.z, Q.w );
		P9( Actor->getLinearVelocity() );
		P9( Actor->getAngularVelocity() );
		// (the lowest point of each bottom edge)
		const NxVec3 Lo = Actor->getGlobalPose() * NxVec3( 0.0f, -Half.y, -Half.z );
		const NxVec3 Hi = Actor->getGlobalPose() * NxVec3( 0.0f, -Half.y, Half.z );
		printf( " edges %.6f %.6f\n", Lo.y, Hi.y );
	}
	return 0;
}
