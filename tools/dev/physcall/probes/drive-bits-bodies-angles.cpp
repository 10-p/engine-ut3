// More of the D6 drive: the drive bits, two bodies of different iteration counts, angular drives.
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static const float Dt = 1/60.f;
static NxScene* Scene() { NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8; NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED ); return S; }
static NxActor* Body( NxScene* S, float Mass, float I, int Iter, NxVec3 Pos = NxVec3(0,0,0) )
{
	NxBoxShapeDesc Box; Box.dimensions.set(0.1f,0.1f,0.1f);
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set(I,I,I); B.angularDamping = 0; B.solverIterationCount = Iter; B.maxAngularVelocity = 1000;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0; AD.globalPose.t = Pos;
	return S->createActor(AD);
}
static void StepIt( NxScene* S ) { S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true); }
int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	// (a) the bits
	for( int Bits=0; Bits<4; Bits++ )
	{
		NxScene* S = Scene(); NxActor* A = Body( S, 10, 1, 4 );
		NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A; D.xMotion = NX_D6JOINT_MOTION_FREE; D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
		D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
		D.xDrive.driveType = Bits; D.xDrive.spring = 100; D.xDrive.damping = 10; D.driveLinearVelocity.set(2,0,0);
		S->createJoint(D); A->setGlobalPosition( NxVec3(0,0,1) ); A->setLinearVelocity( NxVec3(0,0,1) );
		StepIt(S);
		printf( "bits %d : v=%.6f x=%.6f\n", Bits, A->getLinearVelocity().z, A->getGlobalPosition().z );
		GSdk->releaseScene(*S);
	}
	// (b) two bodies, iteration counts NA and NB, a drive between them
	static const int Iters[][2] = { {4,4}, {4,8}, {8,4}, {8,8}, {1,8}, {16,4} };
	for( int i=0; i<6; i++ )
	{
		NxScene* S = Scene(); NxActor* A = Body( S, 10, 1, Iters[i][0] ); NxActor* B = Body( S, 10, 1, Iters[i][1], NxVec3(0,0,3) );
		NxD6JointDesc D; D.actor[0] = A; D.actor[1] = B; D.localAnchor[0].set(0,0,3);
		D.xMotion = NX_D6JOINT_MOTION_FREE; D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
		D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
		D.xDrive.driveType = NX_D6JOINT_DRIVE_POSITION; D.xDrive.spring = 100; D.xDrive.damping = 0;
		S->createJoint(D); B->setGlobalPosition( NxVec3(0,0,4) );
		StepIt(S);
		printf( "two N=%d,%d : vA=%.6f vB=%.6f\n", Iters[i][0], Iters[i][1], A->getLinearVelocity().z, B->getLinearVelocity().z );
		GSdk->releaseScene(*S);
	}
	// (c) angular: twist (about z), swing (about y), slerp; from an angle and from a spin
	static const char* Names[] = { "twist", "swing", "slerp" };
	static const float Angles[] = { 10, 30, 90, 150 };
	for( int Kind=0; Kind<3; Kind++ )
	{
		for( int a=0; a<5; a++ )
		{
			for( int c=0; c<2; c++ )
			{
				NxScene* S = Scene(); NxActor* A = Body( S, 10, 2, 4 );
				NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A; D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
				NxJointDriveDesc Dr; Dr.driveType = NX_D6JOINT_DRIVE_POSITION; Dr.spring = 100; Dr.damping = c ? 10 : 0;
				if( Kind == 0 ) D.twistDrive = Dr; else if( Kind == 1 ) D.swingDrive = Dr; else { D.slerpDrive = Dr; D.flags |= NX_D6JOINT_SLERP_DRIVE; }
				S->createJoint(D);
				NxVec3 Axis = Kind == 0 ? NxVec3(0,0,1) : NxVec3(0,1,0);
				if( a < 4 ) { NxQuat Q; Q.fromAngleAxis( Angles[a], Axis ); A->setGlobalOrientationQuat(Q); }
				else A->setAngularVelocity( Axis );
				StepIt(S);
				NxVec3 W = A->getAngularVelocity();
				printf( "%s c=%d %s%g : w=%.6f %.6f %.6f\n", Names[Kind], c ? 10 : 0, a < 4 ? "angle " : "spin ", a < 4 ? Angles[a] : 1.0f, W.x, W.y, W.z );
				GSdk->releaseScene(*S);
			}
		}
	}
	return 0;
}
