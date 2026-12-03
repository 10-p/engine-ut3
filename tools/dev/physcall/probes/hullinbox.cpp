// A small cooked hull (a box's corners, half sizes argv[2..4]) made inside a larger dynamic box (half 0.3 0.2 0.15), its
// middle argv[1] along x from the box's middle (0 = the very middle), no gravity: does a contact push them apart?
// argv[5] 1: the inner shape is a box instead of a hull. CONTACTS=1 prints what the contact-modify callback is
// handed. Each step: both bodies' velocities. An addForce of nothing marks the first step for the gdb scripts.
#define main physcall_main
#include "../physcall.cpp"
#undef main

class FHDump : public NxUserContactModify
{
public:
	virtual bool onContactConstraint( NxU32& changeFlags, const NxShape* shape0, const NxShape* shape1, const NxU32 f0,
		const NxU32 f1, NxContactCallbackData& data )
	{
		printf( "C local0 %.5f %.5f %.5f err %.6f %.6f %.6f\n", data.localpos0.x, data.localpos0.y, data.localpos0.z, data.error.x, data.error.y, data.error.z );
		changeFlags = 0;
		return true;
	}
};

int main( int argc, char** argv )
{
	const NxReal Off = argc > 1 ? (NxReal)atof( argv[1] ) : 0.0f;
	const NxVec3 H( argc > 2 ? (NxReal)atof( argv[2] ) : 0.05f, argc > 3 ? (NxReal)atof( argv[3] ) : 0.05f, argc > 4 ? (NxReal)atof( argv[4] ) : 0.05f );
	const bool bBoxInner = argc > 5 && atoi( argv[5] ) != 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	COOKING(NxInitCooking)( NULL, &GOutput );
	static FHDump Dump;
	const bool bDump = getenv( "CONTACTS" ) != 0;
	NxScene* Scene = MakeScene( NxVec3( 0.0f ) );
	if( bDump ) Scene->setUserContactModify( &Dump );
	NxActor* Bodies[2];
	for( int b=0; b<2; b++ )
	{
		NxActorDesc Desc;
		NxBoxShapeDesc Box;
		NxConvexShapeDesc Hull;
		if( b == 0 )
		{
			Box.dimensions.set( 0.3f, 0.2f, 0.15f );
			Desc.shapes.pushBack( &Box );
		}
		else if( bBoxInner )
		{
			Box.dimensions = H;
			Desc.shapes.pushBack( &Box );
		}
		else
		{
			NxVec3 P[8];
			for( int i=0; i<8; i++ ) P[i].set( (i & 1) ? H.x : -H.x, (i & 2) ? H.y : -H.y, (i & 4) ? H.z : -H.z );
			Hull.meshData = CookHull( P, 8 );
			Desc.shapes.pushBack( &Hull );
		}
		NxBodyDesc Body;
		Body.mass = b == 0 ? 0.5f : 0.1f;
		Body.massSpaceInertia = b == 0 ? NxVec3( 0.01f, 0.02f, 0.02f ) : NxVec3( 0.0005f, 0.0005f, 0.0005f );
		Desc.body = &Body;
		Desc.density = 0.0f;
		Desc.globalPose.t.set( b == 0 ? 0.0f : Off, 1.0f, 0.0f );
		Bodies[b] = Scene->createActor( Desc );
		if( bDump ) Bodies[b]->raiseActorFlag( NX_AF_CONTACT_MODIFICATION );
	}
	Bodies[0]->addForce( NxVec3( 0.0f ), NX_IMPULSE );
	for( int s=1; s<=3; s++ )
	{
		Step( Scene );
		for( int i=0; i<2; i++ )
		{
			const NxVec3 P = Bodies[i]->getGlobalPosition(), V = Bodies[i]->getLinearVelocity(), W = Bodies[i]->getAngularVelocity();
			printf( "%d %d p %.5f %.5f %.5f v %.5f %.5f %.5f w %.5f %.5f %.5f\n", s, i, P.x, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z );
		}
	}
	return 0;
}
