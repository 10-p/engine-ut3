// What a D6 linear drive's spring does to a body, over mass, inertia, solver iterations, step and spring.
#include <cstdio>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
static void Run( float Mass, float Inertia, int Iter, float Dt, float K, float C, float X0, int Locked, bool bWorld )
{
	NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set(0.5f,0.5f,0.5f);
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set(Inertia,Inertia,Inertia); B.angularDamping = 0; B.solverIterationCount = Iter;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0;
	NxActor* A = S->createActor(AD);
	NxActor* Other = NULL;
	if( !bWorld )
	{
		NxBodyDesc B2; B2.mass = 1000000.0f; B2.massSpaceInertia.set(1e6f,1e6f,1e6f); B2.angularDamping = 0; B2.solverIterationCount = Iter;
		NxActorDesc AD2; AD2.shapes.pushBack(&Box); AD2.body = &B2; AD2.density = 0; AD2.globalPose.t.set(50,0,0);
		Other = S->createActor(AD2);
	}
	NxD6JointDesc D; D.actor[0] = Other; D.actor[1] = A;
	if( !bWorld ) { D.localAnchor[0].set(-50,0,0); }
	D.xMotion = NX_D6JOINT_MOTION_FREE;
	D.yMotion = D.zMotion = Locked ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_FREE;
	D.swing1Motion = D.swing2Motion = D.twistMotion = Locked ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_FREE;
	D.xDrive.driveType = NX_D6JOINT_DRIVE_POSITION; D.xDrive.spring = K; D.xDrive.damping = C;
	S->createJoint(D);
	A->setGlobalPosition( NxVec3(0,0,X0) );
	float V[3];
	for( int s=0; s<3; s++ ) { S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true); V[s] = A->getLinearVelocity().z; }
	printf( "m=%-5g I=%-5g iter=%-2d dt=1/%-3.0f k=%-5g c=%-4g x0=%-3g locked=%d world=%d : dv1=%.5f dv2=%.5f dv3=%.5f   k*x*dt/m=%.5f ratio=%.4f\n", Mass, Inertia, Iter, 1/Dt, K, C, X0, Locked, (int)bWorld, V[0], V[1]-V[0], V[2]-V[1], -K*X0*Dt/Mass, V[0]/(-K*X0*Dt/Mass) );
	GSdk->releaseScene(*S);
}
int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	Run(10,1,4,1/60.f,100,0,1,1,true);
	Run(5,1,4,1/60.f,100,0,1,1,true);
	Run(20,1,4,1/60.f,100,0,1,1,true);
	Run(1,1,4,1/60.f,100,0,1,1,true);
	Run(10,10,4,1/60.f,100,0,1,1,true);
	Run(10,100,4,1/60.f,100,0,1,1,true);
	Run(10,1,8,1/60.f,100,0,1,1,true);
	Run(10,1,16,1/60.f,100,0,1,1,true);
	Run(10,1,1,1/60.f,100,0,1,1,true);
	Run(10,1,4,1/120.f,100,0,1,1,true);
	Run(10,1,4,1/30.f,100,0,1,1,true);
	Run(10,1,4,1/60.f,10,0,1,1,true);
	Run(10,1,4,1/60.f,1000,0,1,1,true);
	Run(10,1,4,1/60.f,100,0,0.1f,1,true);
	Run(10,1,4,1/60.f,100,0,3,1,true);
	Run(10,1,4,1/60.f,100,0,1,0,true);
	Run(10,1,4,1/60.f,100,0,1,1,false);
	Run(10,1,4,1/60.f,100,10,1,1,true);
	Run(10,1,4,1/60.f,100,100,1,1,true);
	Run(10,1,4,1/60.f,0,10,1,1,true);
	return 0;
}
