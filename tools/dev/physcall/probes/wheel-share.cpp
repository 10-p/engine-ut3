// physcall heavy's body (box 2 x 0.5 x 4 at y 2, mass 208.77) on N wheels down on their stops, let down from a height and
// settled with the brake on: how the stops share its weight, by spring, damper, iterations, the order the wheels are
// made in, and the height it comes down from (the share follows the steps the wheels met their stops in).
//   argv: spring damper target iters order(0 back left first, 1 reversed) radius nwheels steps gravity mass travel0 every
//         start tires(1, 0 none)
// Prints each `every` steps and the last: y, the quaternion's x and z, velocities, each wheel's load and contact position.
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
	int a = 1;
	const float Spring = argc > a ? atof( argv[a] ) : 50.0f; a++;
	const float Damper = argc > a ? atof( argv[a] ) : 75.0f; a++;
	const float Target = argc > a ? atof( argv[a] ) : 0.7f; a++;
	const int Iters = argc > a ? atoi( argv[a] ) : 8; a++;
	const int Order = argc > a ? atoi( argv[a] ) : 0; a++;
	const float Radius = argc > a ? atof( argv[a] ) : 0.4f; a++;
	const int NumWheels = argc > a ? atoi( argv[a] ) : 6; a++;
	const int Steps = argc > a ? atoi( argv[a] ) : 300; a++;
	const float Gravity = argc > a ? atof( argv[a] ) : 20.8f; a++;
	const float Mass = argc > a ? atof( argv[a] ) : 208.77f; a++;
	const float Travel0 = argc > a ? atof( argv[a] ) : 0.8f; a++;
	const int Every = argc > a ? atoi( argv[a] ) : 0; a++;
	const float StartY = argc > a ? atof( argv[a] ) : 0.9f; a++;
	const int Tires = argc > a ? atoi( argv[a] ) : 1; a++;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -Gravity, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	SD.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 2.0f, 0.5f, 4.0f ); Box.localPose.t.set( 0, 2.0f, 0 );
	NxWheelShapeDesc W[6];
	NxActorDesc D; D.shapes.pushBack( &Box );
	for( int k=0; k<NumWheels; k++ )
	{
		const int w = Order ? NumWheels - 1 - k : k;
		W[k].radius = Radius; W[k].suspensionTravel = w == 0 ? Travel0 : 0.8f; W[k].suspension.spring = Spring; W[k].suspension.damper = Damper;
		W[k].suspension.targetValue = Target;
		W[k].inverseWheelMass = 1.0f; W[k].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		W[k].lateralTireForceFunction.extremumSlip = 0.35f; W[k].lateralTireForceFunction.extremumValue = 0.85f;
		W[k].lateralTireForceFunction.asymptoteSlip = 1.4f; W[k].lateralTireForceFunction.asymptoteValue = 0.7f;
		W[k].lateralTireForceFunction.stiffnessFactor = 20000.0f;
		W[k].longitudalTireForceFunction.extremumSlip = 0.1f; W[k].longitudalTireForceFunction.extremumValue = 1.0f;
		W[k].longitudalTireForceFunction.asymptoteSlip = 2.0f; W[k].longitudalTireForceFunction.asymptoteValue = 0.6f;
		W[k].longitudalTireForceFunction.stiffnessFactor = 12000.0f;
		if( !Tires ) { W[k].lateralTireForceFunction.stiffnessFactor = 0; W[k].longitudalTireForceFunction.stiffnessFactor = 0; }
		const int Row = NumWheels == 6 ? w / 2 : w / 2 * 2;
		W[k].localPose.t.set( ( w & 1 ) ? 2.5f : -2.5f, 0.0f, -3.0f + 3.0f * (float)Row );
		W[k].userData = (void*)(size_t)w;
		D.shapes.pushBack( &W[k] );
	}
	NxBodyDesc B; B.mass = Mass; B.massSpaceInertia.set( 1949.0f, 6557.0f, 5468.0f ); B.angularDamping = 0; B.linearDamping = 0.01f;
	B.solverIterationCount = Iters; B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, Radius + StartY, 0 );
	NxActor* A = S->createActor( D );
	NxWheelShape* Wh[6]; int n = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) { NxWheelShape* X = (NxWheelShape*)A->getShapes()[i]; Wh[(size_t)X->userData] = X; n++; X->setBrakeTorque( 8.0f ); }
	for( int s=1; s<=Steps; s++ )
	{
		A->wakeUp();
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( s == Steps || (Every && s % Every == 0) )
		{
			const NxQuat q = A->getGlobalOrientationQuat();
			printf( "%4d y %.5f qx %.6f qz %.6f vy %.6f wx %.6f wz %.6f |", s, A->getGlobalPosition().y, q.x, q.z, A->getLinearVelocity().y, A->getAngularVelocity().x, A->getAngularVelocity().z );
			for( int w=0; w<n; w++ )
			{
				NxWheelContactData C; C.contactForce = 0; C.contactPosition = 0;
				printf( " %.2f", Wh[w]->getContact( C ) ? C.contactForce : 0.0f );
			}
			printf( " | pos" );
			for( int w=0; w<n; w++ )
			{
				NxWheelContactData C; C.contactForce = 0; C.contactPosition = 0;
				printf( " %.5f", Wh[w]->getContact( C ) ? C.contactPosition : 0.0f );
			}
			printf( "\n" );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
