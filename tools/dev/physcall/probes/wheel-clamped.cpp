// A body on two or four clamped tires (springs, stops) settled on a plane, then slid across; the step after: its
// velocity, turn and each wheel's load, slip and lateral report. On two wheels side by side, on their stops, with a
// damper, the bound is reached on 2.7.3 within the step and not on the layer (docs/porting/LOG.md, "Clamped tires
// beside their stops"; tools/dev/physcall/wheel-model.py has the layer's passes).
//   argv: layout(0 four, 2 two side by side) iterations damper speed-across value [spring] [tires: 1 first, 2 second,
//   3 both; 2.7.3 crashes with a value of 0 on one wheel]
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
static float GSpring = 2000.0f, GTravel = 0.3f; static int GTireMask = 3;
static void Run( int Layout, int Iters, float Damper, float VAcross, float VAlong, int Flags, float Value )
{
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -9.81f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.3f, 2.0f ); Box.localPose.t.set( 0, 0.8f, 0 );
	NxWheelShapeDesc W[4]; NxActorDesc D; D.shapes.pushBack( &Box );
	int NW = Layout == 0 ? 4 : Layout == 1 ? 1 : 2;
	for( int w=0; w<NW; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = GTravel; W[w].suspension.spring = GSpring; W[w].suspension.damper = Damper;
		W[w].inverseWheelMass = 1.0f; W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
		W[w].lateralTireForceFunction.extremumSlip = 0.35f; W[w].lateralTireForceFunction.extremumValue = ( GTireMask >> w & 1 ) ? Value : 0.0f;
		W[w].lateralTireForceFunction.asymptoteSlip = 1.4f; W[w].lateralTireForceFunction.asymptoteValue = ( GTireMask >> w & 1 ) ? Value : 0.0f;
		W[w].lateralTireForceFunction.stiffnessFactor = 20000.0f;
		W[w].longitudalTireForceFunction.extremumSlip = 0.1f; W[w].longitudalTireForceFunction.extremumValue = 1.0f;
		W[w].longitudalTireForceFunction.asymptoteSlip = 2.0f; W[w].longitudalTireForceFunction.asymptoteValue = 0.6f;
		W[w].longitudalTireForceFunction.stiffnessFactor = 12000.0f;
		W[w].brakeTorque = 1000.0f;
		if( Layout == 0 ) W[w].localPose.t.set( ( w & 1 ) ? 1.1f : -1.1f, 0.0f, ( w & 2 ) ? 1.5f : -1.5f );
		if( Layout == 1 ) W[w].localPose.t.set( 0, 0, 0 );
		if( Layout == 2 ) W[w].localPose.t.set( w ? 1.1f : -1.1f, 0.0f, 0.0f );
		if( Layout == 3 ) W[w].localPose.t.set( 0.0f, 0.0f, w ? 1.5f : -1.5f );
		D.shapes.pushBack( &W[w] );
	}
	NxBodyDesc B; B.mass = 120.0f; B.massSpaceInertia.set( 160.0f, 200.0f, 60.0f ); B.angularDamping = 0; B.linearDamping = 0;
	B.solverIterationCount = Iters; B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, 0.75f, 0 );
	NxActor* A = S->createActor( D );
	for( int s=0; s<200; s++ ) { A->wakeUp(); S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true ); }
	A->setLinearVelocity( NxVec3( VAcross, A->getLinearVelocity().y, VAlong ) );
	for( int s=1; s<=2; s++ )
	{
		A->wakeUp(); S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		const NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
		printf( "m%d k%g t%g L%d i%d c%.0f f%d va%.3f vl%.3f V%.2f y %.6f s%d v %.7f %.7f %.7f w %.7f %.7f %.7f |", GTireMask, GSpring, GTravel, Layout, Iters, Damper, Flags, VAcross, VAlong, Value, A->getGlobalPosition().y, s, V.x, V.y, V.z, Wv.x, Wv.y, Wv.z );
		for( NxU32 i=0; i<A->getNbShapes(); i++ )
		{
			NxShape* Sh = A->getShapes()[i]; if( Sh->getType() != NX_SHAPE_WHEEL ) continue;
			NxWheelContactData C; C.contactForce = 0; C.lateralSlip = 0; C.lateralImpulse = 0;
			((NxWheelShape*)Sh)->getContact( C );
			printf( " %.3f/%.6f/%.6f", C.contactForce, C.lateralSlip, C.lateralImpulse );
		}
		printf( "\n" );
	}
	GSdk->releaseScene( *S );
}
int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int Layout = argc > 1 ? atoi( argv[1] ) : 2, Iters = argc > 2 ? atoi( argv[2] ) : 1;
	const float Damper = argc > 3 ? atof( argv[3] ) : 200.0f, VAcross = argc > 4 ? atof( argv[4] ) : 0.01f, Value = argc > 5 ? atof( argv[5] ) : 0.85f;
	GSpring = argc > 6 ? atof( argv[6] ) : 2000.0f;
	GTireMask = argc > 7 ? atoi( argv[7] ) : 3;
	Run( Layout, Iters, Damper, VAcross, 0.0f, NX_WF_CLAMPED_FRICTION, Value );
	return 0;
}
