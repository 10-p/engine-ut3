// Angular drives with a target velocity: which bits make a soft drive, which a rigid motor.
#include <cstdio>
#include <cmath>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static const float Dt = 1/60.f;
int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	static const char* Names[] = { "twist", "swing", "slerp" };
	for( int Kind=0; Kind<3; Kind++ ) for( int Bits=1; Bits<4; Bits++ ) for( int Case=0; Case<3; Case++ )
	{
		NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
		NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
		NxBoxShapeDesc Box; Box.dimensions.set(0.1f,0.1f,0.1f);
		NxBodyDesc B; B.mass = 10; B.massSpaceInertia.set(2,2,2); B.angularDamping = 0; B.maxAngularVelocity = 1000;
		NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0;
		NxActor* A = S->createActor(AD);
		NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A; D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
		NxJointDriveDesc Dr; Dr.driveType = Bits; Dr.spring = 100; Dr.damping = 10;
		if( Kind == 0 ) D.twistDrive = Dr; else if( Kind == 1 ) D.swingDrive = Dr; else { D.slerpDrive = Dr; D.flags |= NX_D6JOINT_SLERP_DRIVE; }
		NxVec3 Axis = Kind == 0 ? NxVec3(0,0,1) : NxVec3(0,1,0);
		// case 0: an angle of 30 degrees, target velocity 0; case 1: no angle, target velocity 2 about the axis; case 2: spinning at 1, target 0
		if( Case == 1 ) D.driveAngularVelocity = Kind == 0 ? NxVec3(2,0,0) : NxVec3(0,0,2);
		S->createJoint(D);
		if( Case == 0 ) { NxQuat Q; Q.fromAngleAxis( 30, Axis ); A->setGlobalOrientationQuat(Q); }
		if( Case == 2 ) A->setAngularVelocity( Axis );
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxVec3 W = A->getAngularVelocity();
		printf( "%s bits=%d case=%d : w=%.6f %.6f %.6f\n", Names[Kind], Bits, Case, W.x, W.y, W.z );
		GSdk->releaseScene(*S);
	}
	return 0;
}
