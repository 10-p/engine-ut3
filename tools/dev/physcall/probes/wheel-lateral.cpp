// A wheel shape's tire across its rolling direction: a body on four wheels, settled, given a sideways speed and
// left alone. Every step: the body's speed, and the first wheel's slip, tire impulse and load.
#include <cstdio>
#include <cmath>
#include "NxPhysics.h"
#include "PhysXLoader.h"
static NxPhysicsSDK* GSdk;
static const float Dt = 1/60.f;
struct FSet { float Mass; int Iter; NxU32 Flags; float ExtSlip, ExtVal, AsySlip, AsyVal, Stiff; float Spring, Damper; };
static FSet Default()
{
	FSet S; S.Mass = 400; S.Iter = 8; S.Flags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
	S.ExtSlip = 0.35f; S.ExtVal = 0.85f; S.AsySlip = 1.4f; S.AsyVal = 0.7f; S.Stiff = 20000; S.Spring = 4000; S.Damper = 300;
	return S;
}
static void Run( const char* Name, const FSet& Set, float Vx, float Vz, float Wy, int Steps )
{
	NxSceneDesc SD; SD.gravity.set(0,-9.81f,0); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set(0,1,0); P.d = 0; NxActorDesc AD; AD.shapes.pushBack(&P); S->createActor(AD); }
	NxBoxShapeDesc Box; Box.dimensions.set(1,0.25f,2); Box.localPose.t.set(0,1.0f,0);
	NxWheelShapeDesc W[4]; NxActorDesc AD; AD.shapes.pushBack(&Box);
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = 0.3f; W[w].suspension.spring = Set.Spring; W[w].suspension.damper = Set.Damper;
		W[w].inverseWheelMass = 1.0f; W[w].wheelFlags = Set.Flags;
		W[w].lateralTireForceFunction.extremumSlip = Set.ExtSlip; W[w].lateralTireForceFunction.extremumValue = Set.ExtVal;
		W[w].lateralTireForceFunction.asymptoteSlip = Set.AsySlip; W[w].lateralTireForceFunction.asymptoteValue = Set.AsyVal; W[w].lateralTireForceFunction.stiffnessFactor = Set.Stiff;
		W[w].localPose.t.set( (w&1) ? 0.8f : -0.8f, 0, (w&2) ? 1.5f : -1.5f );
		AD.shapes.pushBack(&W[w]);
	}
	// (the centre of mass at the wheels' contact height would keep the body from rolling; it is where a vehicle's is)
	// The centre of mass at the height of the ground: a sideways push at the wheels then turns nothing, and the
	// body's speed alone shows what the tires did.
	NxBodyDesc B; B.mass = Set.Mass; B.massSpaceInertia.set(Set.Mass*1.4f,Set.Mass*1.7f,Set.Mass*0.35f); B.angularDamping = 0; B.solverIterationCount = Set.Iter;
	B.massLocalPose.t.set(0,-0.53f,0); B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	AD.body = &B; AD.density = 0; AD.globalPose.t.set(0,0.57f,0);
	NxActor* A = S->createActor(AD);
	NxWheelShape* Wheel = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL && !Wheel ) Wheel = (NxWheelShape*)A->getShapes()[i];
	for( int s=0; s<120; s++ ) { A->wakeUp(); S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true); }
	{ NxVec3 P = A->getGlobalPosition(), C = A->getCMassGlobalPosition(); printf( "(settled: origin y=%.4f, centre of mass y=%.4f)\n", P.y, C.y ); }
	A->setLinearVelocity( NxVec3(Vx,0,Vz) );
	A->setAngularVelocity( NxVec3(0,Wy,0) );
	printf( "%s: vx=%g vz=%g wy=%g mass=%g iter=%d flags=%u curve=%g,%g,%g,%g stiff=%g\n", Name, Vx, Vz, Wy, Set.Mass, Set.Iter, Set.Flags, Set.ExtSlip, Set.ExtVal, Set.AsySlip, Set.AsyVal, Set.Stiff );
	for( int s=1; s<=Steps; s++ )
	{
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		NxWheelContactData CD; CD.lateralImpulse = CD.longitudalImpulse = CD.lateralSlip = CD.longitudalSlip = CD.contactForce = 0;
		NxShape* Hit = Wheel->getContact(CD);
		NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
		printf( "  %2d v=%9.5f %8.5f %9.5f w=%8.5f %8.5f %8.5f | %s slip=%8.4f imp=%9.4f load=%7.1f\n", s, V.x, V.y, V.z, Wv.x, Wv.y, Wv.z, Hit ? "hit" : "---", CD.lateralSlip, CD.lateralImpulse, CD.contactForce );
	}
	GSdk->releaseScene(*S);
}
int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	FSet D = Default();
	if( argc > 1 )
	{
		// the second set: a weak tire (stiffness 200), one thing changed at a time
		D.Stiff = 200;
		if( argv[1][0] == 'l' )
		{
			// the third: the same tire over more steps
			Run( "long-side1", D, 1, 0, 0, 12 );
			{ FSet S = D; S.Iter = 1; Run( "long-side1-iter1", S, 1, 0, 0, 12 ); }
			{ FSet S = D; S.Stiff = 2000; Run( "long-stiff2000", S, 1, 0, 0, 8 ); }
			Run( "long-side1-fwd5", D, 1, 5, 0, 8 );
			return 0;
		}
		char Name[64];
		static const int Iters[] = { 1, 2, 4, 8, 16 };
		for( int i=0; i<5; i++ ) { FSet S = D; S.Iter = Iters[i]; sprintf( Name, "weak-iter%d", Iters[i] ); Run( Name, S, 1, 0, 0, 3 ); }
		{ FSet S = D; S.ExtVal = 0.425f; Run( "weak-extval-half", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.ExtSlip = 0.175f; Run( "weak-extslip-half", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.AsyVal = 0.35f; Run( "weak-asyval-half", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.AsySlip = 0.7f; Run( "weak-asyslip-half", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.Mass = 800; Run( "weak-mass800", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.Mass = 1600; Run( "weak-mass1600", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.Stiff = 100; Run( "weak-stiff100", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.Stiff = 400; Run( "weak-stiff400", S, 1, 0, 0, 2 ); }
		{ FSet S = D; S.Spring = 8000; S.Damper = 600; Run( "weak-spring-double", S, 1, 0, 0, 2 ); }
		{ FSet S = D; Run( "weak-fwd5", S, 1, 5, 0, 2 ); Run( "weak-fwd0.5", S, 1, 0.5f, 0, 2 ); Run( "weak-side10", S, 10, 0, 0, 2 ); Run( "weak-spin3", S, 0, 0, 3, 3 ); }
		{ FSet S = D; S.Flags = 0; Run( "weak-scaled-spring", S, 1, 0, 0, 2 ); }
		return 0;
	}
	Run( "rest", D, 0, 0, 0, 2 );
	Run( "side0.05", D, 0.05f, 0, 0, 6 );
	Run( "side0.2", D, 0.2f, 0, 0, 6 );
	Run( "side1", D, 1, 0, 0, 6 );
	Run( "side3", D, 3, 0, 0, 6 );
	Run( "side10", D, 10, 0, 0, 6 );
	Run( "side1+fwd5", D, 1, 5, 0, 6 );
	Run( "side3+fwd5", D, 3, 5, 0, 6 );
	Run( "side3+fwd20", D, 3, 20, 0, 6 );
	Run( "spin1", D, 0, 0, 1, 6 );
	Run( "spin3", D, 0, 0, 3, 6 );
	{ FSet S = D; S.Flags |= NX_WF_CLAMPED_FRICTION; Run( "clamped-side1", S, 1, 0, 0, 5 ); Run( "clamped-side3", S, 3, 0, 0, 5 ); Run( "clamped-spin3", S, 0, 0, 3, 5 ); }
	{ FSet S = D; S.Stiff = 2000; Run( "stiff2000-side1", S, 1, 0, 0, 4 ); Run( "stiff2000-side10", S, 10, 0, 0, 4 ); }
	{ FSet S = D; S.Stiff = 200; Run( "stiff200-side1", S, 1, 0, 0, 4 ); Run( "stiff200-side10", S, 10, 0, 0, 4 ); }
	{ FSet S = D; S.ExtVal = 0.425f; S.AsyVal = 0.35f; Run( "halfvalues-side1", S, 1, 0, 0, 4 ); Run( "halfvalues-side10", S, 10, 0, 0, 4 ); }
	{ FSet S = D; S.Mass = 1600; Run( "mass1600-side1", S, 1, 0, 0, 4 ); Run( "mass1600-side10", S, 10, 0, 0, 4 ); }
	{ FSet S = D; S.Iter = 4; Run( "iter4-side1", S, 1, 0, 0, 4 ); Run( "iter4-side10", S, 10, 0, 0, 4 ); }
	{ FSet S = D; S.Iter = 1; Run( "iter1-side1", S, 1, 0, 0, 4 ); Run( "iter1-side10", S, 10, 0, 0, 4 ); }
	return 0;
}
