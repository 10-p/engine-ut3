// The tire across its rolling direction, one thing varied from the command line: a body on four wheels, settled,
// given a speed and left alone; every step the body's velocity and the first wheel's contact data.
//   wheel-lateral-vary [name=value ...]
//   dt=0.016667 g=9.81 mass=400 iter=8 stiff=200 extval=0.85 extslip=0.35 asyval=0.7 asyslip=1.4 radius=0.4
//   invwheelmass=1 travel=0.3 spring=4000 damper=300 vx=1 vz=0 wy=0 steps=6 flags=4 halftrack=0.8 halfbase=1.5
//   comy=-0.53 (the centre of mass against the body's origin; the default puts it at the ground) push=0 (a constant
//   force downwards: more load on the wheels with the same mass) vxat<step>=X (the sideways speed is set to X before
//   that step) lstiff=200 lextval=1.0 lextslip=1.0 lasyval=0.01 lasyslip=2.0 (the function along the wheel)
//   motor=0 brake=0 (torques on every wheel from the first measured step) axle=X (every wheel's spin when the
//   speeds are given) fx=0 fz=0 (a constant force on the body in the measured steps)
//   wx=0 wz=0 (the body's spin about its other axes when the speeds are given)
//   skin=0.025 (the SDK's skin width) pushfrom=N (the push starts at measured step N, not while settling)
// The columns: step, the body's velocity and spin, hit, the first wheel's slip and impulse across, its load and
// suspension length, then its spin, slip and impulse along.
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
	if( Arg(argc,argv,"skin",-1) >= 0 ) Sdk->setParameter( NX_SKIN_WIDTH, (float)Arg(argc,argv,"skin",0.025) );
	const float Dt = (float)Arg(argc,argv,"dt",1/60.0), G = (float)Arg(argc,argv,"g",9.81), Mass = (float)Arg(argc,argv,"mass",400);
	const int Iter = (int)Arg(argc,argv,"iter",8), Steps = (int)Arg(argc,argv,"steps",6);
	const float Radius = (float)Arg(argc,argv,"radius",0.4), Travel = (float)Arg(argc,argv,"travel",0.3);
	NxSceneDesc SD; SD.gravity.set(0,-G,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = Sdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set(0,1,0); P.d = 0; NxActorDesc AD; AD.shapes.pushBack(&P); S->createActor(AD); }
	NxBoxShapeDesc Box; Box.dimensions.set(1,0.25f,2); Box.localPose.t.set(0,1.0f,0);
	NxWheelShapeDesc W[4]; NxActorDesc AD; AD.shapes.pushBack(&Box);
	const float HalfTrack = (float)Arg(argc,argv,"halftrack",0.8), HalfBase = (float)Arg(argc,argv,"halfbase",1.5);
	for( int w=0; w<4; w++ )
	{
		W[w].radius = Radius; W[w].suspensionTravel = Travel;
		W[w].suspension.spring = (float)Arg(argc,argv,"spring",4000); W[w].suspension.damper = (float)Arg(argc,argv,"damper",300);
		W[w].inverseWheelMass = (float)Arg(argc,argv,"invwheelmass",1); W[w].wheelFlags = (NxU32)Arg(argc,argv,"flags",NX_WF_UNSCALED_SPRING_BEHAVIOR);
		W[w].lateralTireForceFunction.extremumSlip = (float)Arg(argc,argv,"extslip",0.35); W[w].lateralTireForceFunction.extremumValue = (float)Arg(argc,argv,"extval",0.85);
		W[w].lateralTireForceFunction.asymptoteSlip = (float)Arg(argc,argv,"asyslip",1.4); W[w].lateralTireForceFunction.asymptoteValue = (float)Arg(argc,argv,"asyval",0.7);
		W[w].lateralTireForceFunction.stiffnessFactor = (float)Arg(argc,argv,"stiff",200);
		W[w].longitudalTireForceFunction.extremumSlip = (float)Arg(argc,argv,"lextslip",1.0); W[w].longitudalTireForceFunction.extremumValue = (float)Arg(argc,argv,"lextval",1.0);
		W[w].longitudalTireForceFunction.asymptoteSlip = (float)Arg(argc,argv,"lasyslip",2.0); W[w].longitudalTireForceFunction.asymptoteValue = (float)Arg(argc,argv,"lasyval",0.01);
		W[w].longitudalTireForceFunction.stiffnessFactor = (float)Arg(argc,argv,"lstiff",200);
		W[w].localPose.t.set( (w&1) ? HalfTrack : -HalfTrack, 0, (w&2) ? HalfBase : -HalfBase );
		AD.shapes.pushBack(&W[w]);
	}
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set(Mass*1.4f,Mass*1.7f,Mass*0.35f); B.angularDamping = 0; B.solverIterationCount = Iter;
	B.massLocalPose.t.set(0,(float)Arg(argc,argv,"comy",-0.53),0); B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	AD.body = &B; AD.density = 0; AD.globalPose.t.set(0,0.57f,0);
	NxActor* A = S->createActor(AD);
	NxWheelShape* Wheel = 0; NxWheelShape* All[4]; int Count = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) { if( !Wheel ) Wheel = (NxWheelShape*)A->getShapes()[i]; if( Count < 4 ) All[Count++] = (NxWheelShape*)A->getShapes()[i]; }
	const float Push = (float)Arg(argc,argv,"push",0);	// a constant force downwards at the centre of mass: more load, the same mass
	const int PushFrom = (int)Arg(argc,argv,"pushfrom",0);
	for( int s=0; s<240; s++ ) { A->wakeUp(); A->addForce( NxVec3(0,PushFrom ? 0 : -Push,0) ); S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true); }
	A->setLinearVelocity( NxVec3((float)Arg(argc,argv,"vx",1),0,(float)Arg(argc,argv,"vz",0)) );
	A->setAngularVelocity( NxVec3((float)Arg(argc,argv,"wx",0),(float)Arg(argc,argv,"wy",0),(float)Arg(argc,argv,"wz",0)) );
	for( int w=0; w<Count; w++ )
	{
		All[w]->setMotorTorque( (float)Arg(argc,argv,"motor",0) ); All[w]->setBrakeTorque( (float)Arg(argc,argv,"brake",0) );
		if( Arg(argc,argv,"axle",1e30) < 1e29 ) All[w]->setAxleSpeed( (float)Arg(argc,argv,"axle",0) );
	}
	NxVec3 P0 = A->getGlobalPosition();
	printf( "settled y=%.5f\n", P0.y );
	for( int s=1; s<=Steps; s++ )
	{
		A->addForce( NxVec3((float)Arg(argc,argv,"fx",0),s >= PushFrom ? -Push : 0,(float)Arg(argc,argv,"fz",0)) );
		char At[32]; snprintf( At, sizeof(At), "vxat%d", s );
		const double SetX = Arg(argc,argv,At,1e30);
		if( SetX < 1e29 ) { NxVec3 V = A->getLinearVelocity(); V.x = (float)SetX; A->setLinearVelocity(V); }
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxWheelContactData CD; CD.lateralImpulse = CD.longitudalImpulse = CD.lateralSlip = CD.longitudalSlip = CD.contactForce = CD.contactPosition = 0;
		NxShape* Hit = Wheel->getContact(CD);
		NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
		printf( "%d %.9g %.9g %.9g %.9g %.9g %.9g %s %.6f %.6f %.3f %.5f %.9g %.6f %.6f\n", s, V.x, V.y, V.z, Wv.x, Wv.y, Wv.z, Hit ? "hit" : "---", CD.lateralSlip, CD.lateralImpulse, CD.contactForce, CD.contactPosition, Wheel->getAxleSpeed(), CD.longitudalSlip, CD.longitudalImpulse );
	}
	return 0;
}
