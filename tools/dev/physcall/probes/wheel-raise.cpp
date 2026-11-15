// A suspension whose travel is changed while the body stands on it: a body on four wheels, settled, then every
// wheel's travel set to another length once (or grown by a step every step); the body's height and speed and the
// first wheel's report per step.
//   wheel-raise [k=200] [c=20] [mass=20] [travel=0.3] [to=0.6] [grow=0] [iter=4] [steps=8] [g=9.81] [vy=0]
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
	NxPhysicsSDK* Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	const float Dt = 1/60.0f, Mass = (float)Arg(argc,argv,"mass",20), Travel = (float)Arg(argc,argv,"travel",0.3);
	NxSceneDesc SD; SD.gravity.set(0,-(float)Arg(argc,argv,"g",9.81),0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	NxScene* S = Sdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set(0,1,0); P.d = 0; NxActorDesc AD; AD.shapes.pushBack(&P); S->createActor(AD); }
	NxBoxShapeDesc Box; Box.dimensions.set(1,0.25f,2); Box.localPose.t.set(0,1.0f,0);
	NxWheelShapeDesc W[4]; NxActorDesc AD; AD.shapes.pushBack(&Box);
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = Travel; W[w].suspension.spring = (float)Arg(argc,argv,"k",200); W[w].suspension.damper = (float)Arg(argc,argv,"c",20);
		W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL;
		W[w].lateralTireForceFunction.stiffnessFactor = 0; W[w].longitudalTireForceFunction.stiffnessFactor = 0;
		W[w].localPose.t.set( (w&1) ? 0.8f : -0.8f, 0, (w&2) ? 1.5f : -1.5f );
		AD.shapes.pushBack(&W[w]);
	}
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set(Mass*1.4f,Mass*1.7f,Mass*0.35f); B.solverIterationCount = (NxU32)Arg(argc,argv,"iter",4);
	B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	AD.body = &B; AD.density = 0; AD.globalPose.t.set(0,0.6f,0);
	NxActor* A = S->createActor(AD);
	NxWheelShape* All[4]; int Count = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL && Count < 4 ) All[Count++] = (NxWheelShape*)A->getShapes()[i];
	for( int s=0; s<300; s++ ) { A->wakeUp(); S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true); }
	printf( "settled y=%.5f\n", A->getGlobalPosition().y );
	const float To = (float)Arg(argc,argv,"to",0.6), Grow = (float)Arg(argc,argv,"grow",0);
	if( Arg(argc,argv,"vy",0) != 0 ) A->setLinearVelocity( NxVec3(0,(float)Arg(argc,argv,"vy",0),0) );
	for( int s=1; s<=(int)Arg(argc,argv,"steps",8); s++ )
	{
		for( int w=0; w<Count; w++ ) All[w]->setSuspensionTravel( Grow != 0 ? Travel + Grow * s : To );
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxWheelContactData CD; memset( &CD, 0, sizeof(CD) );
		NxShape* Hit = All[0]->getContact(CD);
		printf( "%d y %.6f vy %.6f %s force %.3f length %.5f\n", s, A->getGlobalPosition().y, A->getLinearVelocity().y, Hit ? "hit" : "---", CD.contactForce, CD.contactPosition );
	}
	return 0;
}
