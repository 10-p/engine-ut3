// lock-fixed: physcall's lock.fixed.mixed.pair, an upper arm and a forearm on a D6 joint with all six axes locked, the
// forearm made turned 30 degrees about (0.6, 0.3, 0.74) at the elbow, both free, no gravity; both bodies' speed and
// spin after the steps. Where the joint's linear rows act shows here: 2.7.3 holds the forearm's centre of mass.
//   lock-fixed <iterations> <steps> <centre>
//   centre: 0 the forearm's centre of mass at its origin, 1 moved off it by (0.04, 0.015, -0.01)
#include <cstdio>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxActor* Arm( NxScene* Scene, const NxVec3& Pos, NxReal Mass, const NxVec3& Inertia, NxU32 Iterations, const NxVec3& Centre )
{
	NxBoxShapeDesc Box;
	Box.dimensions.set( 0.15f, 0.05f, 0.05f );
	NxBodyDesc Body;
	Body.angularDamping = 2.0f;
	Body.linearDamping = 0.01f;
	Body.solverIterationCount = Iterations;
	Body.maxAngularVelocity = 7.0f;
	Body.mass = Mass;
	Body.massSpaceInertia = Inertia;
	Body.massLocalPose.t = Centre;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t = Pos;
	return Scene->createActor( Desc );
}
int main( int argc, char** argv )
{
	const NxU32 Iterations = argc > 1 ? atoi( argv[1] ) : 8;
	const int Steps = argc > 2 ? atoi( argv[2] ) : 1;
	const NxVec3 Centre = ( argc > 3 && atoi( argv[3] ) ) ? NxVec3( 0.04f, 0.015f, -0.01f ) : NxVec3( 0.0f, 0.0f, 0.0f );
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	NxSceneDesc SD;
	SD.gravity.set( 0.0f, 0.0f, 0.0f );
	SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	SD.maxTimestep = 0.01833333f;
	SD.maxIter = 2;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* Scene = Sdk->createScene( SD );
	NxActor* Upper = Arm( Scene, NxVec3( 0.15f, 0.0f, 0.0f ), 0.034f, NxVec3( 0.00019f, 0.00037f, 0.00037f ), Iterations, NxVec3( 0.0f, 0.0f, 0.0f ) );
	NxActor* Fore = Arm( Scene, NxVec3( 0.45f, 0.0f, 0.0f ), 0.045f, NxVec3( 0.00029f, 0.00073f, 0.00073f ), Iterations, Centre );
	Scene->setActorPairFlags( *Upper, *Fore, NX_IGNORE_PAIR );
	NxQuat Turn;
	Turn.fromAngleAxis( 30.0f, NxVec3( 0.6f, 0.3f, 0.74f ) );
	NxMat34 Pose = Fore->getGlobalPose();
	Pose.M.fromQuat( Turn );
	Pose.t = NxVec3( 0.3f, 0.0f, 0.0f ) + Turn.rot( NxVec3( 0.15f, 0.0f, 0.0f ) );
	Fore->setGlobalPose( Pose );
	NxD6JointDesc D;
	D.actor[0] = Upper;
	D.actor[1] = Fore;
	D.localAnchor[0].set( 0.15f, 0.0f, 0.0f );
	D.localAnchor[1].set( -0.15f, 0.0f, 0.0f );
	D.localAxis[0].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[0].set( 0.0f, 1.0f, 0.0f );
	D.localAxis[1].set( 1.0f, 0.0f, 0.0f );
	D.localNormal[1].set( 0.0f, 1.0f, 0.0f );
	D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
	D.jointFlags = NX_JF_COLLISION_ENABLED;
	Scene->createJoint( D );
	for( int s=0; s<Steps; s++ )
	{
		Scene->simulate( 0.01833333f );
		Scene->flushStream();
		Scene->fetchResults( NX_RIGID_BODY_FINISHED, true );
	}
	const NxVec3 Vu = Upper->getLinearVelocity(), Wu = Upper->getAngularVelocity(), Vf = Fore->getLinearVelocity(), Wf = Fore->getAngularVelocity();
	printf( "upper v %.7f %.7f %.7f w %.7f %.7f %.7f\n", Vu.x, Vu.y, Vu.z, Wu.x, Wu.y, Wu.z );
	printf( "fore  v %.7f %.7f %.7f w %.7f %.7f %.7f\n", Vf.x, Vf.y, Vf.z, Wf.x, Wf.y, Wf.z );
	Sdk->releaseScene( *Scene );
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
