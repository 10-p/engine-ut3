// A wheel shape's tire: what it reports and what it does to a free body sliding over a plane, over the slip and the settings.
#include <cstdio>
#include <cmath>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static const float Dt = 1/60.f;
struct FSet
{
	float Mass; int Iter; NxU32 Flags;
	float LatExtSlip, LatExtVal, LatAsySlip, LatAsyVal, LatStiff;
	float LngExtSlip, LngExtVal, LngAsySlip, LngAsyVal, LngStiff;
	float Motor, Brake, InvWheelMass, AxleSpeed;
};
static FSet Default()
{
	FSet S; S.Mass = 400; S.Iter = 8; S.Flags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
	S.LatExtSlip = 0.35f; S.LatExtVal = 0.85f; S.LatAsySlip = 1.4f; S.LatAsyVal = 0.7f; S.LatStiff = 20000;
	S.LngExtSlip = 0.1f; S.LngExtVal = 1.0f; S.LngAsySlip = 2.0f; S.LngAsyVal = 0.6f; S.LngStiff = 4000;
	S.Motor = 0; S.Brake = 0; S.InvWheelMass = 1.0f; S.AxleSpeed = 0;
	return S;
}
// a body on four wheels, settled, then given a velocity (vx across, vz along) and left alone: the velocities after each of three steps
static void Run( const char* Name, const FSet& Set, float Vx, float Vz )
{
	NxSceneDesc SD; SD.gravity.set(0,-9.81f,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set(0,1,0); P.d = 0; NxActorDesc AD; AD.shapes.pushBack(&P); S->createActor(AD); }
	NxBoxShapeDesc Box; Box.dimensions.set(1,0.25f,2); Box.localPose.t.set(0,1.0f,0);
	NxWheelShapeDesc W[4]; NxActorDesc AD; AD.shapes.pushBack(&Box);
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = 0.3f; W[w].suspension.spring = 4000; W[w].suspension.damper = 300;
		W[w].inverseWheelMass = Set.InvWheelMass; W[w].wheelFlags = Set.Flags; W[w].motorTorque = Set.Motor; W[w].brakeTorque = Set.Brake;
		W[w].lateralTireForceFunction.extremumSlip = Set.LatExtSlip; W[w].lateralTireForceFunction.extremumValue = Set.LatExtVal;
		W[w].lateralTireForceFunction.asymptoteSlip = Set.LatAsySlip; W[w].lateralTireForceFunction.asymptoteValue = Set.LatAsyVal; W[w].lateralTireForceFunction.stiffnessFactor = Set.LatStiff;
		W[w].longitudalTireForceFunction.extremumSlip = Set.LngExtSlip; W[w].longitudalTireForceFunction.extremumValue = Set.LngExtVal;
		W[w].longitudalTireForceFunction.asymptoteSlip = Set.LngAsySlip; W[w].longitudalTireForceFunction.asymptoteValue = Set.LngAsyVal; W[w].longitudalTireForceFunction.stiffnessFactor = Set.LngStiff;
		W[w].localPose.t.set( (w&1) ? 0.8f : -0.8f, 0, (w&2) ? 1.5f : -1.5f );
		AD.shapes.pushBack(&W[w]);
	}
	NxBodyDesc B; B.mass = Set.Mass; B.massSpaceInertia.set(Set.Mass*1.4f,Set.Mass*1.7f,Set.Mass*0.35f); B.angularDamping = 0; B.solverIterationCount = Set.Iter;
	AD.body = &B; AD.density = 0; AD.globalPose.t.set(0,0.57f,0);
	NxActor* A = S->createActor(AD);
	NxWheelShape* Wheel = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) { NxWheelShape* Ws = (NxWheelShape*)A->getShapes()[i]; if( !Wheel ) Wheel = Ws; if( Set.Flags & NX_WF_AXLE_SPEED_OVERRIDE ) Ws->setAxleSpeed( Set.AxleSpeed ); }
	for( int s=0; s<120; s++ ) { S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true); }
	A->setLinearVelocity( NxVec3(Vx,0,Vz) );
	A->setAngularVelocity( NxVec3(0,0,0) );
	printf( "%-22s vx=%-4g vz=%-4g :", Name, Vx, Vz );
	for( int s=0; s<3; s++ )
	{
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxWheelContactData CD; CD.lateralImpulse = CD.longitudalImpulse = CD.lateralSlip = CD.longitudalSlip = CD.contactForce = 0;
		NxShape* Hit = Wheel->getContact(CD);
		NxVec3 V = A->getLinearVelocity();
		if( s == 0 ) printf( " v1=(%.5f %.5f) slip=(%.4f %.4f) imp=(%.4f %.4f) load=%.1f axle=%.3f", V.x, V.z, CD.lateralSlip, CD.longitudalSlip, CD.lateralImpulse, CD.longitudalImpulse, CD.contactForce, Wheel->getAxleSpeed() );
		else printf( " v%d=(%.5f %.5f)", s+1, V.x, V.z );
	}
	printf( "\n" );
	GSdk->releaseScene(*S);
}
int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	FSet D = Default();
	static const float Vx[] = { 0.05f, 0.2f, 1, 3, 10 };
	for( int i=0; i<5; i++ ) Run( "sideways", D, Vx[i], 0 );
	for( int i=0; i<5; i++ ) Run( "sideways+forward5", D, Vx[i], 5 );
	for( int i=0; i<3; i++ ) Run( "forward only", D, 0, Vx[i+2] );
	{ FSet S = D; S.Flags |= NX_WF_CLAMPED_FRICTION; for( int i=0; i<5; i++ ) Run( "clamped sideways", S, Vx[i], 0 ); for( int i=0; i<5; i++ ) Run( "clamped side+fwd5", S, Vx[i], 5 ); }
	{ FSet S = D; S.LatStiff = 2000; for( int i=1; i<4; i++ ) Run( "latstiff 2000", S, Vx[i], 0 ); }
	{ FSet S = D; S.LatStiff = 200000; for( int i=1; i<4; i++ ) Run( "latstiff 200000", S, Vx[i], 0 ); }
	{ FSet S = D; S.LatExtVal = 0.425f; S.LatAsyVal = 0.35f; for( int i=1; i<4; i++ ) Run( "lat values halved", S, Vx[i], 0 ); }
	{ FSet S = D; S.Mass = 1600; for( int i=1; i<4; i++ ) Run( "mass 1600", S, Vx[i], 0 ); }
	{ FSet S = D; S.Iter = 4; for( int i=1; i<4; i++ ) Run( "iterations 4", S, Vx[i], 0 ); }
	{ FSet S = D; S.Iter = 16; for( int i=1; i<4; i++ ) Run( "iterations 16", S, Vx[i], 0 ); }
	{ FSet S = D; S.Brake = 100; for( int i=2; i<5; i++ ) Run( "brake 100", S, 0, Vx[i] ); }
	{ FSet S = D; S.Brake = 10000; for( int i=2; i<5; i++ ) Run( "brake 10000", S, 0, Vx[i] ); }
	{ FSet S = D; S.Motor = 100; Run( "motor 100", S, 0, 0 ); Run( "motor 100", S, 0, 5 ); S.Motor = 1000; Run( "motor 1000", S, 0, 0 ); Run( "motor 1000", S, 0, 5 ); }
	{ FSet S = D; S.Motor = 100; S.InvWheelMass = 0.1f; Run( "motor 100 wheel 10", S, 0, 0 ); Run( "motor 100 wheel 10", S, 0, 5 ); }
	{ FSet S = D; S.Flags |= NX_WF_AXLE_SPEED_OVERRIDE; S.AxleSpeed = 10; Run( "axle 10 override", S, 0, 0 ); Run( "axle 10 override", S, 0, 4 ); Run( "axle 10 override", S, 0, 8 ); S.AxleSpeed = 0; Run( "axle 0 override", S, 0, 4 ); }
	return 0;
}
