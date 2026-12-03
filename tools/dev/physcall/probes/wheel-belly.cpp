#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
static int FromStep, ToStep;
static NxScene* MakeScene( const NxVec3& Gravity, NxReal MaxTimestep, NxU32 MaxIter )
{
	NxSceneDesc Desc; Desc.gravity = Gravity; Desc.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; Desc.maxTimestep = MaxTimestep; Desc.maxIter = MaxIter; Desc.timeStepMethod = NX_TIMESTEP_FIXED;
	NxScene* Scene = GSdk->createScene( Desc ); Scene->setTiming( MaxTimestep, MaxIter, NX_TIMESTEP_FIXED ); return Scene;
}
static void Step( NxScene* Scene, NxReal DeltaTime ) { Scene->simulate( DeltaTime ); Scene->flushStream(); Scene->fetchResults( NX_RIGID_BODY_FINISHED, true ); }
static NxActor* MakeBody( NxScene* Scene, const NxVec3& Pos, NxReal Mass, const NxVec3& Inertia, const NxBodyDesc* Template, const NxVec3& Half, NxDominanceGroup Dominance )
{
	NxBoxShapeDesc Box; Box.dimensions = Half; NxBodyDesc Body = *Template; Body.mass = Mass; Body.massSpaceInertia = Inertia;
	NxActorDesc Desc; Desc.shapes.pushBack( &Box ); Desc.body = &Body; Desc.density = 0.0f; Desc.globalPose.t = Pos; Desc.dominanceGroup = Dominance;
	return Scene->createActor( Desc );
}

static void MakeGround( NxScene* Scene ) { NxPlaneShapeDesc Plane; Plane.normal.set( 0, 1, 0 ); Plane.d = 0; NxActorDesc D; D.shapes.pushBack( &Plane ); Scene->createActor( D ); }
struct FSkidReport : public NxUserContactReport
{
	NxVec3	Force, Rub;
	int		NumPoints;
	NxVec3	Points[8];
	NxReal	Depths[8], Forces[8];
	virtual void onContactNotify( NxContactPair& Pair, NxU32 Events )
	{
		Force = Pair.sumNormalForce;
		Rub = Pair.sumFrictionForce;
		NumPoints = 0;
		NxContactStreamIterator It( Pair.stream );
		while( It.goNextPair() )
		{
			while( It.goNextPatch() )
			{
				while( It.goNextPoint() )
				{
					if( NumPoints < 8 )
					{
						Points[NumPoints] = It.getPoint();
						Depths[NumPoints] = It.getSeparation();
						Forces[NumPoints] = It.getPointNormalForce();
						NumPoints++;
					}
				}
			}
		}
	}
};
static FSkidReport GSkidReport;

static void RunSkid( const char* Name, NxReal Torque, NxU32 Flags, NxReal SkidFriction, NxReal Mass, bool bFourWheels, NxU32 Iterations = 8, bool bBelly = false )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, -20.8f, 0.0f ), StepLength, 2 );
	MakeGround( Scene );
	NxMaterialDesc Smooth;
	Smooth.dynamicFriction = Smooth.staticFriction = SkidFriction;
	Smooth.restitution = 0.0f;
	NxMaterial* SkidMaterial = Scene->createMaterial( Smooth );
	NxBoxShapeDesc Box;
	Box.dimensions.set( 1.0f, 0.25f, 2.0f );
	Box.localPose.t.set( 0.0f, 1.0f, 0.0f );
	NxBoxShapeDesc Skid;
	Skid.dimensions.set( 0.5f, 0.2f, 0.3f );
	// (its underside a little above where the wheels would hold the nose: it carries the front)
	Skid.localPose.t.set( 0.0f, bFourWheels ? -0.25f : -0.05f, 1.6f );
	if( bBelly )
	{
		// (a body on four driven wheels whose belly rests on the ground between them and carries a part of it)
		Skid.localPose.t.set( 0.0f, -0.494f, 0.0f );
	}
	Skid.materialIndex = SkidMaterial->getMaterialIndex();
	NxWheelShapeDesc Wheels[4];
	NxActorDesc Desc;
	Desc.shapes.pushBack( &Box );
	Desc.shapes.pushBack( &Skid );
	const int NumWheels = bFourWheels ? 4 : 2;
	for( int w=0; w<NumWheels; w++ )
	{
		Wheels[w].radius = 0.4f;
		Wheels[w].suspensionTravel = 0.3f;
		Wheels[w].suspension.spring = 1000.0f;
		Wheels[w].suspension.damper = 60.0f;
		Wheels[w].inverseWheelMass = 5.0f;
		Wheels[w].wheelFlags = NX_WF_UNSCALED_SPRING_BEHAVIOR | Flags;
		Wheels[w].lateralTireForceFunction.extremumSlip = 0.35f;
		Wheels[w].lateralTireForceFunction.extremumValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 6.8f : 0.85f;
		Wheels[w].lateralTireForceFunction.asymptoteSlip = 1.4f;
		Wheels[w].lateralTireForceFunction.asymptoteValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 6.8f : 0.7f;
		Wheels[w].lateralTireForceFunction.stiffnessFactor = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 1000000.0f : 20000.0f;
		Wheels[w].longitudalTireForceFunction.extremumSlip = 0.1f;
		Wheels[w].longitudalTireForceFunction.extremumValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 2.0f : 1.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteSlip = 2.0f;
		Wheels[w].longitudalTireForceFunction.asymptoteValue = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 1.2f : 0.6f;
		Wheels[w].longitudalTireForceFunction.stiffnessFactor = ( Flags & NX_WF_CLAMPED_FRICTION ) ? 1000000.0f : 12000.0f;
		Wheels[w].localPose.t.set( ( w & 1 ) ? 0.8f : -0.8f, 0.0f, ( w & 2 ) ? 1.5f : -1.5f );
		Desc.shapes.pushBack( &Wheels[w] );
	}
	NxBodyDesc Body;
	Body.mass = Mass;
	Body.massSpaceInertia.set( Mass * 1.4f, Mass * 1.7f, Mass * 0.35f );
	Body.massLocalPose.t.set( 0.0f, 0.3f, 0.0f );
	Body.angularDamping = 0.0f;
	Body.solverIterationCount = Iterations;
	Body.sleepLinearVelocity = 0.0f;
	Body.sleepAngularVelocity = 0.0f;
	Desc.body = &Body;
	Desc.density = 0.0f;
	Desc.globalPose.t.set( 0.0f, 0.75f, 0.0f );
	NxActor* Actor = Scene->createActor( Desc );
	GSkidReport.Force.zero();
	GSkidReport.Rub.zero();
	GSkidReport.NumPoints = 0;
	Scene->setUserContactReport( &GSkidReport );
	Scene->setActorPairFlags( *Actor, *Scene->getActors()[0], NX_NOTIFY_ON_TOUCH | NX_NOTIFY_FORCES );
	NxWheelShape* All[4];
	int Count = 0;
	for( NxU32 i=0; i<Actor->getNbShapes() && Count<4; i++ )
	{
		NxShape* Shape = Actor->getShapes()[i];
		if( Shape->getType() == NX_SHAPE_WHEEL )
		{
			All[Count++] = (NxWheelShape*)Shape;
		}
	}
	for( int s=0; s<300; s++ )
	{
		Actor->wakeUp();
		Step( Scene, StepLength );
	}
	{
		NxWheelContactData Contact;
		Contact.contactForce = 0.0f;
		All[0]->getContact( Contact );
		printf( "skid.%s.rest 0 %.4f %.4f %.2f\n", Name, Actor->getGlobalPosition().y, Actor->getGlobalOrientation().getColumn(2).y, Contact.contactForce );
		// (where the wheel stands on its travel, and how low the skid's two lower edges are)
		const NxVec3 Front = Actor->getGlobalPose() * NxVec3( 0.0f, bBelly ? -0.694f : ( bFourWheels ? -0.45f : -0.25f ), bBelly ? 0.3f : 1.9f );
		const NxVec3 Back = Actor->getGlobalPose() * NxVec3( 0.0f, bBelly ? -0.694f : ( bFourWheels ? -0.45f : -0.25f ), bBelly ? -0.3f : 1.3f );
		printf( "skid.%s.stand 0 %.4f %.4f %.4f\n", Name, Contact.contactPosition, Front.y, Back.y );
		// (what the other wheel of the pair carries, and whether the body turns as it stands)
		NxWheelContactData Other;
		Other.contactForce = 0.0f;
		All[1]->getContact( Other );
		printf( "skid.%s.pair 0 %.2f %.4f %.4f\n", Name, Other.contactForce, Actor->getAngularVelocity().y, Actor->getLinearVelocity().x );
		// (what the hull carries)
		printf( "skid.%s.hull 0 %.2f\n", Name, GSkidReport.Force.magnitude() );
		// (PHYSCALL_TOUCH=1 lists the points: the 2.7 library reports the wheels' among them, and its hull's in the shape's own order)
		for( int p=0; getenv( "PHYSCALL_TOUCH" ) && p<GSkidReport.NumPoints; p++ )
		{
			fprintf( stderr, "TOUCH skid.%s %d at %.4f %.4f depth %.4f force %.2f\n", Name, p, GSkidReport.Points[p].x, GSkidReport.Points[p].z, GSkidReport.Depths[p], GSkidReport.Forces[p] );
		}
	}
	for( int s=1; s<=40; s++ )
	{
		for( int w=0; w<Count; w++ )
		{
			if( bBelly || All[w]->getLocalPosition().z < 0.0f )
			{
				All[w]->setMotorTorque( Torque * ( s < 10 ? 0.1f * (NxReal)s : 1.0f ) );
			}
		}
		Actor->wakeUp();
		const NxVec3 P0 = Actor->getCMassGlobalPosition();
		Step( Scene, StepLength );
		const NxVec3 V = Actor->getLinearVelocity(), W = Actor->getAngularVelocity();
		const NxVec3 Pre = ( Actor->getCMassGlobalPosition() - P0 ) * ( 1.0f / StepLength );
		printf( "skid.%s.pre %d %.5f %.5f %.5f | after %.5f %.5f %.5f\n", Name, s, Pre.x, Pre.y, Pre.z, V.x, V.y, V.z );
		NxWheelContactData Contact;
		Contact.contactForce = Contact.longitudalSlip = Contact.longitudalImpulse = 0.0f;
		NxShape* Hit = All[0]->getContact( Contact );
		printf( "skid.%s.body %d %.4f %.4f %.4f %.4f\n", Name, s, V.z, V.y, W.x, Actor->getGlobalPosition().y );
		printf( "skid.%s.wheel %d %.4f %.4f %.3f %.2f\n", Name, s, All[0]->getAxleSpeed(), Hit ? Contact.longitudalSlip : 0.0f, Hit ? Contact.longitudalImpulse : 0.0f, Hit ? Contact.contactForce : 0.0f );
		// (what the hull is held up with, as a size: the two libraries sign it differently)
		printf( "skid.%s.held %d %.2f\n", Name, s, GSkidReport.Force.magnitude() );
	}
	GSdk->releaseScene( *Scene );
}


int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	const int Kind = argc > 1 ? atoi( argv[1] ) : 0;
	if( Kind == 0 ) RunSkid( "belly.soft.rough", 4.0f, 0, 0.5f, 26.0f, true, 8, true );
	if( Kind == 1 ) RunSkid( "belly.soft.rough.notorque", 0.0f, 0, 0.5f, 26.0f, true, 8, true );
	if( Kind == 2 ) RunSkid( "clamped.rough.few", 8.0f, NX_WF_CLAMPED_FRICTION, 0.5f, 26.0f, false, 4 );
	if( Kind == 3 ) RunSkid( "soft.rough.few", 8.0f, 0, 0.5f, 26.0f, false, 4 );
	if( Kind == 4 ) RunSkid( "belly.soft.smooth", 4.0f, 0, 0.0f, 26.0f, true, 8, true );
	if( Kind == 5 ) RunSkid( "soft.smooth.few", 8.0f, 0, 0.0f, 26.0f, false, 4 );
	if( Kind == 6 ) RunSkid( "soft.smooth", 8.0f, 0, 0.0f, 26.0f, false, 8 );
	return 0;
}
