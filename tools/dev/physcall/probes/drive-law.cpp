// The velocity a D6 linear drive leaves a body with after one step, from a position error and a velocity.
#include <cstdio>
#include <cstdlib>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static void Run( int Iter, float K, float C, float X0, float V0, float DriveVel )
{
	const float Dt = 1/60.f, Mass = 10;
	NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set(0.5f,0.5f,0.5f);
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set(1,1,1); B.angularDamping = 0; B.solverIterationCount = Iter;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0;
	NxActor* A = S->createActor(AD);
	NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A;
	D.xMotion = NX_D6JOINT_MOTION_FREE;
	D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
	D.xDrive.driveType = NX_D6JOINT_DRIVE_POSITION | ( DriveVel != 0 ? NX_D6JOINT_DRIVE_VELOCITY : 0 ); D.xDrive.spring = K; D.xDrive.damping = C;
	D.driveLinearVelocity.set( DriveVel, 0, 0 );
	S->createJoint(D);
	A->setGlobalPosition( NxVec3(0,0,X0) );
	A->setLinearVelocity( NxVec3(0,0,V0) );
	S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
	printf( "%d %g %g %g %g %g %.8f %.8f\n", Iter, K, C, X0, V0, DriveVel, A->getLinearVelocity().z, A->getGlobalPosition().z );
	GSdk->releaseScene(*S);
}
int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	static const float KC[][2] = { {100,0}, {100,10}, {0,10}, {1000,100}, {10,0.5f}, {0,100} };
	static const float XV[][2] = { {0,1}, {1,0}, {1,1}, {0.2f,-3} };
	for( int n=1; n<=8; n*=2 ) for( int k=0; k<6; k++ ) for( int x=0; x<4; x++ ) Run( n, KC[k][0], KC[k][1], XV[x][0], XV[x][1], 0 );
	Run( 4, 100, 10, 0, 0, 2 ); Run( 4, 0, 10, 0, 0, 2 ); Run( 4, 100, 10, 1, 0, 2 );
	return 0;
}
