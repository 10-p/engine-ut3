// force-keep: what becomes of a force given to a body that is put to sleep before it is stepped. A box in the air
// (gravity -20.8, two substeps of 1/54.5 a frame as the game's), awake; in frame 2 a push upwards of a tenth of its
// weight, then the calls of the variant; it sleeps until frame 6, is woken there and stepped; every frame's height
// and speed (and spin about z for the torque).
//   force-keep <kind> <variant>
//   kind: 0 addForce NX_FORCE, 1 NX_ACCELERATION, 2 addTorque about z (NX_FORCE), 3 addForceAtPos off the centre,
//         4 addForce NX_IMPULSE, 5 addForce NX_VELOCITY_CHANGE
//   variant: 0 push, put to sleep (the game's walker); 1 put to sleep, then push without waking; 2 push, put to
//            sleep, woken in the same frame; 3 push, put to sleep, pushed again without waking in frame 4;
//            4 push, put to sleep, pushed again waking in frame 4 (it is stepped then); 5 push, put to sleep, and in
//            frame 6 put to sleep again after the wake; 6 push without putting to sleep (the push acts in frame 2);
//            7 as 3, put to sleep again in frame 5
#include <cstdio>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
int main( int argc, char** argv )
{
	const int Kind = argc > 1 ? atoi( argv[1] ) : 0;
	const int Variant = argc > 2 ? atoi( argv[2] ) : 0;
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, 0, -20.8f );
	SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	NxScene* S = Sdk->createScene( SD ); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 1.0f, 1.0f );
	NxBodyDesc B; B.mass = 100.0f; B.massSpaceInertia.set( 10.0f, 10.0f, 10.0f );
	NxActorDesc D; D.shapes.pushBack( &Box ); D.body = &B; D.density = 0; D.globalPose.t.set( 0, 0, 10.0f );
	NxActor* A = S->createActor( D );
	const NxVec3 Up( 0, 0, 0.1f * 20.8f * 100.0f );
	for( int f=1; f<=9; f++ )
	{
		const bool Push = f == 2 || (f == 4 && (Variant == 3 || Variant == 4 || Variant == 7));
		const bool Wake = f == 6 || (f == 2 && Variant == 2) || (f == 4 && Variant == 4);
		if( f == 2 && Variant == 1 ) A->putToSleep();
		if( Push )
		{
			const bool WakeUp = !(Variant == 1 || (f == 4 && (Variant == 3 || Variant == 7)));
			switch( Kind )
			{
			case 0: A->addForce( Up, NX_FORCE, WakeUp ); break;
			case 1: A->addForce( Up * 0.01f, NX_ACCELERATION, WakeUp ); break;
			case 2: A->addTorque( NxVec3( 0, 0, 50.0f ), NX_FORCE, WakeUp ); break;
			case 3: A->addForceAtPos( Up, A->getGlobalPosition() + NxVec3( 0.5f, 0, 0 ), NX_FORCE, WakeUp ); break;
			case 4: A->addForce( Up * 0.01f, NX_IMPULSE, WakeUp ); break;
			case 5: A->addForce( Up * 0.0001f, NX_VELOCITY_CHANGE, WakeUp ); break;
			}
		}
		if( f == 2 && Variant != 1 && Variant != 6 ) A->putToSleep();
		if( Wake ) A->wakeUp();
		if( f == 6 && Variant == 5 ) A->putToSleep();
		if( f == 5 && Variant == 7 ) A->putToSleep();
		S->simulate( Dt * 2 ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		printf( "%d asleep %d z %.5f vz %.5f wy %.5f wz %.5f\n", f, A->isSleeping() ? 1 : 0, A->getGlobalPosition().z, A->getLinearVelocity().z,
			A->getAngularVelocity().y, A->getAngularVelocity().z );
	}
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
