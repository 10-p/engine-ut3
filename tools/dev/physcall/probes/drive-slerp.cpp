// The angular velocity a D6 angular drive leaves a body with after one step: slerp, swing or twist, from a
// turn away from the pose it pulls to and a spin, one thing varied from the command line.
//   drive-slerp [kind=slerp|swing|twist] [iter=4] [k=100] [c=10] [angle=30] [ax=0 ay=1 az=0] [wx= wy= wz=]
//               [ix=1 iy=1 iz=1] [steps=1] [dt=0.016667] [vel=1 dvx= dvy= dvz=] (the velocity bit and the drive's
//               angular velocity, in the joint's frame: x its axis)
// The joint's axis is the world's z (twist); swing1 is about x, swing2 about y.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static double Arg( int argc, char** argv, const char* Name, double Default )
{
	size_t n = strlen(Name);
	for( int i=1; i<argc; i++ ) if( !strncmp(argv[i],Name,n) && argv[i][n] == '=' ) return atof(argv[i]+n+1);
	return Default;
}
int main( int argc, char** argv )
{
	const char* Kind = "slerp";
	for( int i=1; i<argc; i++ ) if( !strncmp(argv[i],"kind=",5) ) Kind = argv[i] + 5;
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	const float Dt = (float)Arg(argc,argv,"dt",1/60.0);
	NxSceneDesc SD; SD.gravity.set(0,0,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = Sdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	NxBoxShapeDesc Box; Box.dimensions.set(0.5f,0.5f,0.5f);
	NxBodyDesc B; B.mass = 10; B.massSpaceInertia.set((float)Arg(argc,argv,"ix",1),(float)Arg(argc,argv,"iy",1),(float)Arg(argc,argv,"iz",1));
	B.angularDamping = 0; B.solverIterationCount = (NxU32)Arg(argc,argv,"iter",4); B.maxAngularVelocity = 1000;
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.body = &B; AD.density = 0;
	NxActor* A = S->createActor(AD);
	NxD6JointDesc D; D.actor[0] = NULL; D.actor[1] = A;
	D.xMotion = D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_FREE;
	NxJointDriveDesc Drive; Drive.driveType = NX_D6JOINT_DRIVE_POSITION | ( Arg(argc,argv,"vel",0) != 0 ? NX_D6JOINT_DRIVE_VELOCITY : 0 ); Drive.spring = (float)Arg(argc,argv,"k",100); Drive.damping = (float)Arg(argc,argv,"c",10);
	if( !strcmp(Kind,"swing") ) D.swingDrive = Drive;
	else if( !strcmp(Kind,"twist") ) D.twistDrive = Drive;
	else if( !strcmp(Kind,"both") ) { D.swingDrive = Drive; D.twistDrive = Drive; }
	else { D.slerpDrive = Drive; D.flags |= NX_D6JOINT_SLERP_DRIVE; }
	D.driveOrientation.id(); D.driveAngularVelocity.set( (float)Arg(argc,argv,"dvx",0), (float)Arg(argc,argv,"dvy",0), (float)Arg(argc,argv,"dvz",0) );
	S->createJoint(D);
	NxQuat Start; Start.fromAngleAxis( (float)Arg(argc,argv,"angle",30), NxVec3((float)Arg(argc,argv,"ax",0),(float)Arg(argc,argv,"ay",1),(float)Arg(argc,argv,"az",0)) );
	A->setGlobalOrientationQuat( Start );
	A->setAngularVelocity( NxVec3((float)Arg(argc,argv,"wx",0),(float)Arg(argc,argv,"wy",0),(float)Arg(argc,argv,"wz",0)) );
	for( int s=1; s<=(int)Arg(argc,argv,"steps",1); s++ )
	{
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		const NxVec3 W = A->getAngularVelocity(); const NxQuat Q = A->getGlobalOrientationQuat();
		printf( "%d w %.7f %.7f %.7f q %.6f %.6f %.6f %.6f\n", s, W.x, W.y, W.z, Q.x, Q.y, Q.z, Q.w );
	}
	return 0;
}
