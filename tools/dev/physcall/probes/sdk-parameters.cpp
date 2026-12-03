// Every NxParameter as a new SDK answers getParameter before anything is set, by its number (the names in Nxp.h's
// NxParameter): what the layer must answer for a parameter never set (docs/porting/LOG.md, "The SDK's parameters
// before they are set"). Then the same after a scene is made, and that scene's default material.
#include <cstdio>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
int main()
{
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	for( int i=0; i<(int)NX_PARAMS_NUM_VALUES; i++ )
	{
		printf( "param.new %d %.9g\n", i, Sdk->getParameter( (NxParameter)i ) );
	}
	NxSceneDesc SD; SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	NxScene* S = Sdk->createScene( SD );
	for( int i=0; i<(int)NX_PARAMS_NUM_VALUES; i++ )
	{
		printf( "param.scene %d %.9g\n", i, Sdk->getParameter( (NxParameter)i ) );
	}
	// (and the scene's default material, index 0, which a new scene makes: never set by the engine either)
	NxMaterial* M = S->getMaterialFromIndex( 0 );
	printf( "material0 sf %.9g df %.9g rest %.9g flags %u\n", M->getStaticFriction(), M->getDynamicFriction(), M->getRestitution(), (unsigned)M->getFlags() );
	Sdk->releaseScene( *S );
	printf( "param.count %d\n", (int)NX_PARAMS_NUM_VALUES );
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
