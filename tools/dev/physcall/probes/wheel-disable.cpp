// A hover body (physcall hover's: three wheels, radius 0.2, travel 2.9, spring 20, damper 1) settled on a plane, then at
// step Cut its wheels' collision switched off (NX_SF_DISABLE_COLLISION), or their travel set to NewTravel when it is
// more than 0; the body woken first if Sleep. Each step after: height, vertical speed, pitch rate, wheel 0's contact.
// On 2.7.3 the body is held in the step of the switch, as by a wheel whose ray met nothing, and falls from the next.
//   argv: newtravel(0: collision off) cut sleep(0 awake, 1 put to sleep before, 2 sleep and wake at cut) spring damper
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
	const float NewTravel = argc > 1 ? atof( argv[1] ) : 0.5f;
	const int Cut = argc > 2 ? atoi( argv[2] ) : 300, Sleep = argc > 3 ? atoi( argv[3] ) : 0;
	const float Spring = argc > 4 ? atof( argv[4] ) : 20.0f, Damper = argc > 5 ? atof( argv[5] ) : 1.0f;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 0.018333f;
	NxSceneDesc SD; SD.gravity.set( 0, -20.8f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 1.0f, 0.2f, 1.5f ); Box.localPose.t.set( 0, 0.5f, 0 );
	NxWheelShapeDesc W[3];
	NxActorDesc D; D.shapes.pushBack( &Box );
	const NxVec3 Places[3] = { NxVec3( 2.0067f, -0.0902f, -0.9633f ), NxVec3( -1.9933f, -0.0902f, -0.9633f ), NxVec3( 0.0067f, -0.0902f, 1.6367f ) };
	for( int w=0; w<3; w++ )
	{
		W[w].radius = 0.2f; W[w].suspensionTravel = 2.9f; W[w].suspension.spring = Spring; W[w].suspension.damper = Damper;
		W[w].inverseWheelMass = 1.0f; W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR;
		W[w].lateralTireForceFunction.stiffnessFactor = 0; W[w].longitudalTireForceFunction.stiffnessFactor = 0;
		W[w].localPose.t = Places[w];
		D.shapes.pushBack( &W[w] );
	}
	NxBodyDesc B; B.mass = 7.8019f; B.massSpaceInertia.set( 12.5796f, 25.7483f, 17.0408f ); B.angularDamping = 0; B.linearDamping = 0.01f;
	B.solverIterationCount = 8;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, 2.0f, 0 );
	NxActor* A = S->createActor( D );
	NxWheelShape* Wh[3]; int n = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Wh[n++] = (NxWheelShape*)A->getShapes()[i];
	for( int s=1; s<=Cut+4; s++ )
	{
		if( s < Cut - 20 || Sleep == 0 ) A->wakeUp();
		if( Sleep && s == Cut - 20 ) A->putToSleep();
		if( s == Cut )
		{
			if( Sleep == 2 ) A->wakeUp();
			for( int w=0; w<n; w++ )
			{
				if( NewTravel > 0.0f ) Wh[w]->setSuspensionTravel( NewTravel );
				else Wh[w]->setFlag( NX_SF_DISABLE_COLLISION, true );
			}
		}
		const float Y0 = A->getGlobalPosition().y;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		if( s >= Cut - 2 )
		{
			NxWheelContactData C; C.contactForce = 0; NxShape* H = Wh[0]->getContact( C );
			printf( "%3d y %.5f pre %.5f vy %.5f wx %.5f sleep %d | %s f %.3f\n", s, A->getGlobalPosition().y, ( A->getGlobalPosition().y - Y0 ) / Dt, A->getLinearVelocity().y,
				A->getAngularVelocity().x, A->isSleeping() ? 1 : 0, H ? "on" : "-", C.contactForce );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
