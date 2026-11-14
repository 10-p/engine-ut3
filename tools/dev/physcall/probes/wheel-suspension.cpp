// A wheel shape's suspension: the contact force over the height of a body held in place, and over its vertical speed.
#include <cstdio>
#include <cmath>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* GSdk;
static const float Dt = 1/60.f;
static float GWheelSkin = -1; static float GGravity = -9.81f; static int GIter = 4; static float GDt = 1/60.f;
static void Run( const char* Name, float K, float C, float Target, float Travel, float Radius, NxU32 Flags, float Mass, float Height, float VelY, float InvWheelMass = 0.1f )
{
	NxSceneDesc SD; SD.gravity.set(0,GGravity,0); const float Dt = GDt; SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD; SD.maxTimestep = Dt; SD.maxIter = 8;
	NxScene* S = GSdk->createScene(SD); S->setTiming( Dt, 8, NX_TIMESTEP_FIXED );
	{ NxPlaneShapeDesc P; P.normal.set(0,1,0); P.d = 0; NxActorDesc AD; AD.shapes.pushBack(&P); S->createActor(AD); }
	NxBoxShapeDesc Box; Box.dimensions.set(1,0.1f,1); Box.localPose.t.set(0,2,0);
	NxWheelShapeDesc W; W.radius = Radius; W.suspensionTravel = Travel; W.suspension.spring = K; W.suspension.damper = C; W.suspension.targetValue = Target;
	W.inverseWheelMass = InvWheelMass; W.wheelFlags = Flags; W.skinWidth = GWheelSkin;
	NxBodyDesc B; B.solverIterationCount = GIter; B.mass = Mass; B.massSpaceInertia.set(Mass,Mass,Mass); 
	NxActorDesc AD; AD.shapes.pushBack(&Box); AD.shapes.pushBack(&W); AD.body = &B; AD.density = 0; AD.globalPose.t.set(0,Height,0);
	NxActor* A = S->createActor(AD);
	NxWheelShape* Wheel = 0;
	for( NxU32 i=0; i<A->getNbShapes(); i++ ) if( A->getShapes()[i]->getType() == NX_SHAPE_WHEEL ) Wheel = (NxWheelShape*)A->getShapes()[i];
	// held by a joint to the world: free along the world's y only, and moved there at a set speed by a rigid motor
	NxD6JointDesc D; D.actor[0] = 0; D.actor[1] = A;
	D.localAxis[0].set(0,1,0); D.localNormal[0].set(1,0,0); D.localAnchor[0].set(0,Height,0);
	D.localAxis[1].set(0,1,0); D.localNormal[1].set(1,0,0);
	D.xMotion = NX_D6JOINT_MOTION_FREE; D.yMotion = D.zMotion = NX_D6JOINT_MOTION_LOCKED;
	D.swing1Motion = D.swing2Motion = D.twistMotion = NX_D6JOINT_MOTION_LOCKED;
	D.xDrive.driveType = NX_D6JOINT_DRIVE_VELOCITY; D.xDrive.spring = 0; D.xDrive.damping = 0; D.driveLinearVelocity.set(VelY,0,0);
	S->createJoint(D);
	NxWheelContactData CD; NxShape* Hit = 0;
	for( int s=0; s<4; s++ )
	{
		S->simulate(Dt); S->flushStream(); S->fetchResults(NX_RIGID_BODY_FINISHED,true);
		CD.contactForce = 0; CD.contactPosition = 0;
		Hit = Wheel->getContact(CD);
	}
	const float Y = A->getGlobalPosition().y;
	printf( "%s k=%g c=%g target=%g travel=%g r=%g flags=%u m=%g h=%.3f vy=%g : hit=%d pos=%.5f force=%.4f\n", Name, K, C, Target, Travel, Radius, Flags, Mass, Y, VelY, Hit ? 1 : 0, Hit ? CD.contactPosition : 0, Hit ? CD.contactForce : 0 );
	GSdk->releaseScene(*S);
}
int main()
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	const NxU32 Eng = NX_WF_UNSCALED_SPRING_BEHAVIOR | NX_WF_WHEEL_AXIS_CONTACT_NORMAL;
	GGravity = 0;
	static const float Skins[] = { 0.025f, 0.01f, 0.1f };
	for( int i=0; i<3; i++ ) { GSdk->setParameter( NX_SKIN_WIDTH, Skins[i] ); printf("skin %g: ", Skins[i]); Run( "s", 4000, 0, 0, 0.3f, 0.4f, Eng, 400, 0.5f, 0 ); }
	GSdk->setParameter( NX_SKIN_WIDTH, 0.025f );
	GWheelSkin = 0.1f; printf("wheel skin 0.1: "); Run( "w", 4000, 0, 0, 0.3f, 0.4f, Eng, 400, 0.5f, 0 ); GWheelSkin = 0.0f; printf("wheel skin 0: "); Run( "w", 4000, 0, 0, 0.3f, 0.4f, Eng, 400, 0.5f, 0 ); GWheelSkin = -1;
	// the same with the wheel's own skin width set
	printf( "default skin parameter %g\n", GSdk->getParameter( NX_SKIN_WIDTH ) );
	return 0;
}
