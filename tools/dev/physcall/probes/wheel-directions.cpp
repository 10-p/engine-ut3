// The directions a wheel reports on ground that is not level: a body on four wheels held over a tilted plane, one
// step; the first wheel's contact normal and its tire's directions across and along, with the wheel steered or not.
//   wheel-directions [nx=0.1] [nz=0.05] [steer=0] [flags=8] [roll=0] [pitch=0] [vx=0] [vy=-1] [steps=2]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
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
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	NxSceneDesc SD; SD.gravity.set(0,-9.81f,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	NxScene* S = Sdk->createScene(SD); S->setTiming( 1/60.0f, 8, NX_TIMESTEP_FIXED );
	NxVec3 N( (float)Arg(argc,argv,"nx",0.1), 1, (float)Arg(argc,argv,"nz",0.05) ); N.normalize();
	{ NxPlaneShapeDesc P; P.normal = N; P.d = 0; NxActorDesc AD; AD.shapes.pushBack(&P); S->createActor(AD); }
	NxBoxShapeDesc Box; Box.dimensions.set(1,0.25f,2); Box.localPose.t.set(0,1.0f,0);
	NxWheelShapeDesc W[4]; NxActorDesc AD; AD.shapes.pushBack(&Box);
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = 0.3f; W[w].suspension.spring = 4000; W[w].suspension.damper = 300;
		W[w].wheelFlags = (NxU32)Arg(argc,argv,"flags",NX_WF_UNSCALED_SPRING_BEHAVIOR);
		W[w].steerAngle = (float)Arg(argc,argv,"steer",0);
		W[w].localPose.t.set( (w&1) ? 0.8f : -0.8f, 0, (w&2) ? 1.5f : -1.5f );
		AD.shapes.pushBack(&W[w]);
	}
	NxBodyDesc B; B.mass = 400; B.massSpaceInertia.set(560,680,140);
	AD.body = &B; AD.density = 0; AD.globalPose.t.set(0,0.75f,0);
	NxMat33 Rx, Rz; Rx.rotX( (float)Arg(argc,argv,"pitch",0) ); Rz.rotZ( (float)Arg(argc,argv,"roll",0) ); AD.globalPose.M = Rz * Rx;
	NxActor* A = S->createActor(AD);
	A->setLinearVelocity( NxVec3((float)Arg(argc,argv,"vx",0),(float)Arg(argc,argv,"vy",-1),0) );
	for( int s=1; s<=(int)Arg(argc,argv,"steps",2); s++ )
	{
		S->simulate(1/60.0f); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		for( NxU32 i=0; i<A->getNbShapes(); i++ )
		{
			if( A->getShapes()[i]->getType() != NX_SHAPE_WHEEL ) continue;
			NxWheelShape* Wheel = (NxWheelShape*)A->getShapes()[i];
			NxWheelContactData CD; memset( &CD, 0, sizeof(CD) );
			NxShape* Hit = Wheel->getContact(CD);
			const NxVec3 X = Wheel->getGlobalOrientation().getColumn(0), Z = Wheel->getGlobalOrientation().getColumn(2);
			const NxVec3 BV = A->getLinearVelocity();
			printf( "step %d body v %.4f %.4f %.4f | wheel at x %.1f z %.1f %s normal %.4f %.4f %.4f across %.4f %.4f %.4f along %.4f %.4f %.4f | wheel x %.4f %.4f %.4f z %.4f %.4f %.4f | slips %.5f %.5f force %.1f\n", s, BV.x, BV.y, BV.z, Wheel->getLocalPosition().x, Wheel->getLocalPosition().z, Hit ? "hit" : "---",
				CD.contactNormal.x, CD.contactNormal.y, CD.contactNormal.z, CD.lateralDirection.x, CD.lateralDirection.y, CD.lateralDirection.z, CD.longitudalDirection.x, CD.longitudalDirection.y, CD.longitudalDirection.z, X.x, X.y, X.z, Z.x, Z.y, Z.z, CD.lateralSlip, CD.longitudalSlip, CD.contactForce );
			break;
		}
	}
	return 0;
}
