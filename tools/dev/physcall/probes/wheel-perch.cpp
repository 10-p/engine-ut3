// physcall perch.high.soft: a car (400, four wheels of radius 0.4, travel 0.3) let down onto a ledge between its axles.
// Each step from First to Last: height, vy, wx, the velocity at the rear and front wheel points, each wheel's load and position.
//   argv: height spring damper first last iters
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
int main( int argc, char** argv )
{
	const float Height = argc > 1 ? atof( argv[1] ) : 0.37f;
	const float Spring = argc > 2 ? atof( argv[2] ) : 200.0f, Damper = argc > 3 ? atof( argv[3] ) : 20.0f;
	const int First = argc > 4 ? atoi( argv[4] ) : 17, Last = argc > 5 ? atoi( argv[5] ) : 22;
	const int Iters = argc > 6 ? atoi( argv[6] ) : 8;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -9.81f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	if( Height > 0.0f )
	{
		NxBoxShapeDesc Ledge; Ledge.dimensions.set( 30.0f, Height, 20.0f );
		NxActorDesc LD; LD.shapes.pushBack( &Ledge ); LD.globalPose.t.set( 0.0f, 0.0f, 20.75f ); S->createActor( LD );
	}
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.25f, 2.0f ); Box.localPose.t.set( 0.0f, 1.2f, 0.0f );
	NxWheelShapeDesc W[4];
	NxActorDesc D; D.shapes.pushBack( &Box );
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.4f; W[w].suspensionTravel = 0.3f; W[w].suspension.spring = Spring; W[w].suspension.damper = Damper;
		W[w].inverseWheelMass = 1.0f; W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		W[w].lateralTireForceFunction.stiffnessFactor = 0.0f; W[w].longitudalTireForceFunction.stiffnessFactor = 0.0f;
		W[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, -0.25f, ( w & 2 ) ? 1.5f : -1.5f );
		D.shapes.pushBack( &W[w] );
	}
	NxBodyDesc B; B.mass = 400.0f; B.massSpaceInertia.set( 560.0f, 680.0f, 140.0f ); B.angularDamping = 0.0f;
	B.solverIterationCount = Iters; B.sleepLinearVelocity = 0.0f; B.sleepAngularVelocity = 0.0f;
	D.body = &B; D.density = 0.0f; D.globalPose.t.set( 0.0f, 0.82f + Height, 0.0f );
	NxActor* A = S->createActor( D );
	NxWheelShape* Wh[4]; int n = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Wh[n++] = (NxWheelShape*)A->getShapes()[i];
	for( int s=1; s<=Last; s++ )
	{
		A->wakeUp();
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( s >= First )
		{
			const NxVec3 V = A->getLinearVelocity(), Wv = A->getAngularVelocity();
			const NxVec3 Rear = A->getPointVelocity( A->getGlobalPose() * NxVec3( -0.8f, -0.25f, -1.5f ) );
			const NxVec3 Front = A->getPointVelocity( A->getGlobalPose() * NxVec3( -0.8f, -0.25f, 1.5f ) );
			printf( "%3d y %.5f vy %.5f wx %.5f | rear %.5f front %.5f |", s, A->getGlobalPosition().y, V.y, Wv.x, Rear.y, Front.y );
			for( int w=0; w<n; w++ )
			{
				NxWheelContactData C; C.contactForce = 0; C.contactPosition = 0;
				printf( " %.1f@%.4f", Wh[w]->getContact( C ) ? C.contactForce : 0.0f, C.contactPosition );
			}
			printf( "\n" );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
