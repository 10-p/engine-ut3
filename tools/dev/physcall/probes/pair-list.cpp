// pair-list (body 0 of mass 2, body i of mass 0.4 + 0.1 i, so that a solver body is known by its mass): the order 2.7.3 solves one body's pairs with other bodies in (read under gdb on 2.7.3: core 0x1d28b3 follows each record of a pass, %esi the record: type byte, solver bodies at +4 and +8): body 0 a box (half 0.5)
// at the origin, made first; then per argument "x,y,z" a box of half 0.3 there, in that order; no gravity, one step.
// PAIRLIST_STEPS=<n> steps; PAIRLIST_LATE=<k>: the k-th partner (1-based) starts 5 units up and is put at its place after
// step 1.
#define main physcall_main
#include "../physcall.cpp"
#undef main

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	// PAIRLIST_GRAV="x,y,z": gravity (none)
	NxVec3 Grav( 0.0f, 0.0f, 0.0f );
	if( getenv( "PAIRLIST_GRAV" ) ) sscanf( getenv( "PAIRLIST_GRAV" ), "%f,%f,%f", &Grav.x, &Grav.y, &Grav.z );
	NxScene* Scene = MakeScene( Grav );
	// PAIRLIST_GROUND=1: a plane under body 0 (normal z, 0.05 into it); 2: a static box slab there instead; 4: a slab on
	// body 0 (0.05 into it); bits add
	const int Ground = getenv( "PAIRLIST_GROUND" ) ? atoi( getenv( "PAIRLIST_GROUND" ) ) : 0;
	if( Ground & 1 )
	{
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 0.0f, 1.0f );
		Plane.d = -0.45f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		Scene->createActor( Desc );
	}
	if( Ground & 8 )
	{
		// (a plane under body 0 along y: normal y, 0.05 into it)
		NxPlaneShapeDesc Plane;
		Plane.normal.set( 0.0f, 1.0f, 0.0f );
		Plane.d = -0.45f;
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Plane );
		Scene->createActor( Desc );
	}
	if( Ground & 2 )
	{
		NxBoxShapeDesc Slab;
		Slab.dimensions.set( 3.0f, 3.0f, 0.5f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Slab );
		Desc.globalPose.t.set( 0.0f, 0.0f, -0.95f );
		Scene->createActor( Desc );
	}
	if( getenv( "PAIRLIST_PRESTEP" ) ) Step( Scene );
	if( Ground & 4 )
	{
		NxBoxShapeDesc Slab;
		Slab.dimensions.set( 3.0f, 3.0f, 0.5f );
		NxActorDesc Desc;
		Desc.shapes.pushBack( &Slab );
		Desc.globalPose.t.set( 0.0f, 0.0f, 0.95f );
		Scene->createActor( Desc );
	}
	NxActor* Bodies[16];
	Bodies[0] = MakeBody( Scene, NxVec3( 0.0f, 0.0f, 0.0f ), 2.0f, NxVec3( 0.4f, 0.4f, 0.4f ) );
	bool IsLate[16] = { false };
	for( const char* L = getenv( "PAIRLIST_LATE" ); L && *L; ) { IsLate[atoi( L )] = true; while( *L && *L != ',' ) L++; if( *L ) L++; }
	const NxVec3 Away = getenv( "PAIRLIST_AWAY" ) ? NxVec3( 0.0f, 0.0f, (NxReal)atof( getenv( "PAIRLIST_AWAY" ) ) ) : NxVec3( 0.0f, 0.0f, 5.0f );
	const bool Fly = getenv( "PAIRLIST_FLY" ) != NULL;
	NxVec3 At[16];
	// PAIRLIST_NEW=<k,...>: those partners are made after step 1 (at their places)
	bool IsNew[16] = { false };
	for( const char* L = getenv( "PAIRLIST_NEW" ); L && *L; ) { IsNew[atoi( L )] = true; while( *L && *L != ',' ) L++; if( *L ) L++; }
	for( int i=1; i<argc && i<16; i++ )
	{
		sscanf( argv[i], "%f,%f,%f", &At[i].x, &At[i].y, &At[i].z );
		Bodies[i] = IsNew[i] ? NULL : MakeBody( Scene, IsLate[i] ? At[i] + Away : At[i], 0.4f + 0.1f * i, NxVec3( 0.03f, 0.03f, 0.03f ), NULL, NxVec3( 0.3f, 0.3f, 0.3f ) );
	}
	const int Steps = getenv( "PAIRLIST_STEPS" ) ? atoi( getenv( "PAIRLIST_STEPS" ) ) : 1;
	for( int s=1; s<=Steps; s++ )
	{
		Step( Scene );
		if( s == 1 ) for( int i=1; i<argc && i<16; i++ ) if( IsLate[i] ) { if( Fly ) Bodies[i]->setLinearVelocity( -Away * 60.0f ); else { Bodies[i]->setGlobalPosition( At[i] ); Bodies[i]->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) ); } }
		if( s == 1 ) for( int i=1; i<argc && i<16; i++ ) if( IsNew[i] ) Bodies[i] = MakeBody( Scene, At[i], 0.4f + 0.1f * i, NxVec3( 0.03f, 0.03f, 0.03f ), NULL, NxVec3( 0.3f, 0.3f, 0.3f ) );
		if( Fly && s == 2 ) for( int i=1; i<argc && i<16; i++ ) if( IsLate[i] ) Bodies[i]->setLinearVelocity( NxVec3( 0.0f, 0.0f, 0.0f ) );
		for( int i=0; i<argc && i<16; i++ )
		{
			if( !Bodies[i] ) continue;
			const NxVec3 V = Bodies[i]->getLinearVelocity(), W = Bodies[i]->getAngularVelocity();
			printf( "s %d b %d v %.6f %.6f %.6f w %.6f %.6f %.6f\n", s, i, V.x, V.y, V.z, W.x, W.y, W.z );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
