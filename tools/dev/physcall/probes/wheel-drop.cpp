// A Hellbender-like body on four wheels (radius 0.76, travel 2, spring 90, damper 1, clamped tires) falling at
// Speed onto a plane: each step the height, the velocity its position moved with, the velocity after, and the first
// wheel's contact (position, force).  argv: speed spring damper travel iterations flags height hull(0/1)
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
#include <cstring>
static void MakeTerrain( NxScene* Scene )
{
	static NxHeightField* Field = NULL;
	if( !Field )
	{
		static NxHeightFieldSample Samples[17 * 17];
		memset( Samples, 0, sizeof(Samples) );
		for( int i=0; i<17*17; i++ )
		{
			Samples[i].height = 0;
			Samples[i].materialIndex0 = Samples[i].materialIndex1 = 0;
			Samples[i].tessFlag = NX_HF_0TH_VERTEX_SHARED;
		}
		NxHeightFieldDesc Desc;
		Desc.nbColumns = 17;
		Desc.nbRows = 17;
		Desc.samples = Samples;
		Desc.sampleStride = sizeof(NxU32);
		Desc.flags = NX_HF_NO_BOUNDARY_EDGES;
		Field = GSdk->createHeightField( Desc );
	}
	NxHeightFieldShapeDesc Shape;
	Shape.heightField = Field;
	Shape.shapeFlags = NX_SF_FEATURE_INDICES | NX_SF_VISUALIZATION;
	Shape.heightScale = 0.01f;
	Shape.rowScale = 1.28f;
	Shape.columnScale = -1.28f;
	Shape.meshFlags = 0;
	Shape.materialIndexHighBits = 0;
	Shape.holeMaterial = 2;
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Shape );
	// (the field's middle under the scene's origin: rows run along x, columns along -z)
	Desc.globalPose.t.set( -8.0f * 1.28f, 0.0f, 8.0f * 1.28f );
	Scene->createActor( Desc );
}
int main( int argc, char** argv )
{
	const float Speed = argc > 1 ? atof( argv[1] ) : 11.2f, Spring = argc > 2 ? atof( argv[2] ) : 90.0f, Damper = argc > 3 ? atof( argv[3] ) : 1.0f;
	const float Travel = argc > 4 ? atof( argv[4] ) : 2.0f;
	const int Iters = argc > 5 ? atoi( argv[5] ) : 8, Flags = argc > 6 ? atoi( argv[6] ) : 64;
	const float Height = argc > 7 ? atof( argv[7] ) : 3.2f;
	const int Hull = argc > 8 ? atoi( argv[8] ) : 1;
	const float HullY = argc > 9 ? atof( argv[9] ) : 0.5f;
	const int Field = argc > 10 ? atoi( argv[10] ) : 0;
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const float Dt = 1.0f / 60.0f;
	NxSceneDesc SD; SD.gravity.set( 0, -20.8f, 0 ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 2;
	NxScene* S = GSdk->createScene( SD ); S->setTiming( Dt, 2, NX_TIMESTEP_FIXED );
	if( Field ) MakeTerrain( S ); else { NxPlaneShapeDesc P; P.normal.set( 0, 1, 0 ); P.d = 0; NxActorDesc D; D.shapes.pushBack( &P ); S->createActor( D ); }
	NxBoxShapeDesc Box; Box.dimensions.set( 1.2f, 0.3f, 2.0f ); Box.localPose.t.set( 0, HullY, 0 );
	NxWheelShapeDesc W[4];
	NxActorDesc D; if( Hull ) D.shapes.pushBack( &Box ); else { Box.shapeFlags |= NX_SF_DISABLE_COLLISION; D.shapes.pushBack( &Box ); }
	for( int w=0; w<4; w++ )
	{
		W[w].radius = 0.76f; W[w].suspensionTravel = Travel; W[w].suspension.spring = Spring; W[w].suspension.damper = Damper;
		W[w].inverseWheelMass = 5.0f; W[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
		W[w].lateralTireForceFunction.extremumValue = W[w].lateralTireForceFunction.asymptoteValue = 6.8f; W[w].lateralTireForceFunction.stiffnessFactor = 1000000;
		W[w].longitudalTireForceFunction.extremumValue = 2.0f; W[w].longitudalTireForceFunction.asymptoteValue = 1.2f; W[w].longitudalTireForceFunction.stiffnessFactor = 1000000;
		W[w].localPose.t.set( ( w & 1 ) ? 1.44f : -1.44f, 0.0f, ( w & 2 ) ? 1.2f : -1.2f );
		D.shapes.pushBack( &W[w] );
	}
	NxBodyDesc B; B.mass = 27.0f; B.massSpaceInertia.set( 61.7f, 136.4f, 106.3f ); B.angularDamping = 0; B.linearDamping = 0.01f; B.solverIterationCount = Iters;
	B.sleepLinearVelocity = 0; B.sleepAngularVelocity = 0;
	D.body = &B; D.density = 0; D.globalPose.t.set( 0, Height, 0 );
	NxActor* A = S->createActor( D );
	A->setLinearVelocity( NxVec3( 0, -Speed, 0 ) );
	NxWheelShape* W0 = (NxWheelShape*)A->getShapes()[1];
	for( int s=1; s<=24; s++ )
	{
		const float Y0 = A->getGlobalPosition().y;
		S->simulate( Dt ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true );
		NxWheelContactData C; C.contactForce = C.contactPosition = 0; NxShape* H = W0->getContact( C );
		printf( "%2d y %.4f pre %.4f after %.4f | %s pos %.4f f %.2f\n", s, A->getGlobalPosition().y, ( A->getGlobalPosition().y - Y0 ) / Dt, A->getLinearVelocity().y, H ? "on" : "-", C.contactPosition, C.contactForce );
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
