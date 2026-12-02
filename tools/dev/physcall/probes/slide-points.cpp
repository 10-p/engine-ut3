// A box sliding and turning on a plane, the contact points each step as reported (in the box's frame, physcall's
// contacts dump): whether the library makes them anew every step or carries the last step's along.
#define main physcall_main
#include "../physcall.cpp"
#undef main
int main( int argc, char** argv )
{
	setvbuf( stdout, NULL, _IONBF, 0 );
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), 0.018333f, 2 );
	NxMaterial* M = Scene->getMaterialFromIndex( 0 );
	M->setDynamicFriction( 0.7f ); M->setStaticFriction( 0.7f );
	MakeGround( Scene );
	NxBodyDesc Body; Body.angularDamping = 0.0f; Body.solverIterationCount = 8;
	NxActor* Box = MakeBody( Scene, NxVec3( 0.0f, 0.25f, 0.0f ), 10.0f, NxVec3( 4.0f, 4.5f, 1.2f ), &Body, NxVec3( 0.5f, 0.25f, 1.0f ) );
	GDump.Watched = Box; GDump.Name = "slide";
	Scene->setUserContactReport( &GDump );
	Scene->setActorPairFlags( *Box, *Scene->getActors()[0], NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_START_TOUCH );
	for( int s=0; s<30; s++ ) { GDump.Step = -1; Box->wakeUp(); Step( Scene, 0.018333f ); }
	Box->setLinearVelocity( NxVec3( 0.3f, 0.0f, 5.0f ) );
	Box->setAngularVelocity( NxVec3( 0.0f, 0.5f, 0.0f ) );
	for( int s=1; s<=6; s++ ) { GDump.Step = s; Box->wakeUp(); Step( Scene, 0.018333f ); }
	return 0;
}
