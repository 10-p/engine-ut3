// joint-rows: a D6 joint's rows as the 2.7.3 library solves them. A light box and a heavy one on a joint, the box moved
// off the anchor and the bodies turned after the joint is made (or spun), no gravity, mostly one solver iteration:
// a locked point by a row along the step from the first anchor to the second and two square to it (the plane space
// of its direction) once that step's square is past the float epsilon (the eps and sweep variants), each body turned
// about its own anchor (line, plane: some axes free), the angular locks and limits before the linear rows, and no
// row made independent of the others. Built like physcall (it includes it): tools/dev/physcall/probes/run.sh
// joint-rows [variant...]; over the layer by building the same source against Source/NxCompat.
#define main physcall_main
#include "../physcall.cpp"
#undef main

static void PrintBody( NxActor* A )
{
	const NxVec3 P = A->getGlobalPosition(), V = A->getLinearVelocity(), W = A->getAngularVelocity();
	const NxQuat Q = A->getGlobalOrientationQuat();
	const NxReal Sign = Q.w < 0.0f ? -1.0f : 1.0f;
	printf( " %.7f %.7f %.7f  %.7f %.7f %.7f  %.7f %.7f %.7f  %.8f %.8f %.8f %.8f", P.x, P.y, P.z, V.x, V.y, V.z, W.x, W.y, W.z, Sign * Q.w, Sign * Q.x, Sign * Q.y, Sign * Q.z );
}

struct FE
{
	const char* Name;
	NxReal Light, Heavy;
	NxU32 Iterations;
	NxVec3 FootMove;		// the foot moved off the anchor after the joint is made
	NxVec3 FootTurnAxis; NxReal FootTurnDeg;
	NxVec3 BallTurnAxis; NxReal BallTurnDeg;
	int Angular;			// 0 free, 1 locked
	NxVec3 FootSpin;
	bool bFootFirst;		// the foot as actor 0
	int LinFree;			// linear axes left free: x 1, y 2, z 4
	int AngLock;			// angular axes locked: twist 1, swing1 2, swing2 4 (0: as Angular says)
	int AngLimit;			// angular axes limited: twist 1 (+-0.3), swing1 2 (0.3), swing2 4 (0.4)
};

static void RunE( const FE& C )
{
	const NxReal StepLength = 0.018333f;
	NxScene* Scene = MakeScene( NxVec3( 0.0f, 0.0f, 0.0f ), StepLength, 2 );
	NxBodyDesc FootBody;
	FootBody.mass = C.Light;
	FootBody.massSpaceInertia.set( C.Light * 0.02f, C.Light * 0.02f, C.Light * 0.01f );
	FootBody.linearDamping = 0.0f;
	FootBody.angularDamping = 0.0f;
	FootBody.solverIterationCount = C.Iterations;
	FootBody.sleepLinearVelocity = 0.0f;
	FootBody.sleepAngularVelocity = 0.0f;
	NxActor* Foot = MakeBody( Scene, NxVec3( 0.0f, 0.05f, 0.0f ), C.Light, NxVec3( C.Light * 0.02f, C.Light * 0.02f, C.Light * 0.01f ), &FootBody, NxVec3( 0.12f, 0.1f, 0.19f ) );
	NxBodyDesc HeavyBody = FootBody;
	HeavyBody.mass = C.Heavy;
	NxActor* Above = MakeBody( Scene, NxVec3( 0.0f, 0.85f, 0.0f ), C.Heavy, NxVec3( C.Heavy * 0.03f, C.Heavy * 0.03f, C.Heavy * 0.03f ), &HeavyBody, NxVec3( 0.2f, 0.2f, 0.2f ) );
	Scene->setActorPairFlags( *Foot, *Above, NX_IGNORE_PAIR );
	NxD6JointDesc Joint;
	Joint.actor[0] = C.bFootFirst ? Foot : Above;
	Joint.actor[1] = C.bFootFirst ? Above : Foot;
	Joint.setGlobalAnchor( NxVec3( 0.0f, 0.25f, 0.0f ) );
	Joint.setGlobalAxis( NxVec3( 0.0f, 1.0f, 0.0f ) );
	// (the frame given in full: x along the world's y, y along its x, z along -z; both bodies unturned yet)
	Joint.localAxis[0] = Joint.localAxis[1] = NxVec3( 0.0f, 1.0f, 0.0f );
	Joint.localNormal[0] = Joint.localNormal[1] = NxVec3( 1.0f, 0.0f, 0.0f );
	Joint.xMotion = (C.LinFree & 1) ? NX_D6JOINT_MOTION_FREE : NX_D6JOINT_MOTION_LOCKED;
	Joint.yMotion = (C.LinFree & 2) ? NX_D6JOINT_MOTION_FREE : NX_D6JOINT_MOTION_LOCKED;
	Joint.zMotion = (C.LinFree & 4) ? NX_D6JOINT_MOTION_FREE : NX_D6JOINT_MOTION_LOCKED;
	Joint.swing1Motion = Joint.swing2Motion = Joint.twistMotion = C.Angular ? NX_D6JOINT_MOTION_LOCKED : NX_D6JOINT_MOTION_FREE;
	if( C.AngLock || C.AngLimit )
	{
		Joint.twistMotion = (C.AngLock & 1) ? NX_D6JOINT_MOTION_LOCKED : (C.AngLimit & 1) ? NX_D6JOINT_MOTION_LIMITED : NX_D6JOINT_MOTION_FREE;
		Joint.swing1Motion = (C.AngLock & 2) ? NX_D6JOINT_MOTION_LOCKED : (C.AngLimit & 2) ? NX_D6JOINT_MOTION_LIMITED : NX_D6JOINT_MOTION_FREE;
		Joint.swing2Motion = (C.AngLock & 4) ? NX_D6JOINT_MOTION_LOCKED : (C.AngLimit & 4) ? NX_D6JOINT_MOTION_LIMITED : NX_D6JOINT_MOTION_FREE;
		Joint.twistLimit.low.value = -0.3f;
		Joint.twistLimit.high.value = 0.3f;
		Joint.swing1Limit.value = 0.3f;
		Joint.swing2Limit.value = 0.4f;
	}
	Scene->createJoint( Joint );
	NxMat34 FootPose = Foot->getGlobalPose();
	if( C.FootTurnDeg != 0.0f )
	{
		NxQuat Q; NxVec3 Axis = C.FootTurnAxis; Axis.normalize(); Q.fromAngleAxis( C.FootTurnDeg, Axis );
		FootPose.M.fromQuat( Q );
	}
	FootPose.t += C.FootMove;
	Foot->setGlobalPose( FootPose );
	if( C.BallTurnDeg != 0.0f )
	{
		NxMat34 BallPose = Above->getGlobalPose();
		NxQuat Q; NxVec3 Axis = C.BallTurnAxis; Axis.normalize(); Q.fromAngleAxis( C.BallTurnDeg, Axis );
		BallPose.M.fromQuat( Q );
		Above->setGlobalPose( BallPose );
	}
	Foot->setAngularVelocity( C.FootSpin );
	for( int s=1; s<=4; s++ )
	{
		Step( Scene, StepLength );
		printf( "%s %d", C.Name, s );
		PrintBody( Foot );
		PrintBody( Above );
		printf( "\n" );
	}
	GSdk->releaseScene( *Scene );
}

static const FE GVariants[] =
{
	//  name			light	heavy	it	move						foot turn					ball turn					ang	spin				foot first
	{ "y",				0.05f,	2.5f,	1,	NxVec3(0,-0.01f,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "x",				0.05f,	2.5f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xyz",			0.05f,	2.5f,	1,	NxVec3(0.01f,-0.02f,0.005f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xyz.equal",		1.0f,	1.0f,	1,	NxVec3(0.01f,-0.02f,0.005f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "x.footturn",		0.05f,	2.5f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 10,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "x.ballturn",		0.05f,	2.5f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 10,			0,	NxVec3(0,0,0),		false },
	{ "x.footturn.ff",	0.05f,	2.5f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 10,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		true },
	{ "x.equal.ff",		1.0f,	1.0f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		true },
	{ "x.equal",		1.0f,	1.0f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "x.it4",			0.05f,	2.5f,	4,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "x.lock",			0.05f,	2.5f,	1,	NxVec3(0.01f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			1,	NxVec3(0,0,0),		false },
	{ "x.big",			0.05f,	2.5f,	1,	NxVec3(0.1f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "x.big.equal",	1.0f,	1.0f,	1,	NxVec3(0.1f,0,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "y.equal",		1.0f,	1.0f,	1,	NxVec3(0,-0.02f,0),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "z.equal",		1.0f,	1.0f,	1,	NxVec3(0,0,0.005f),		NxVec3(0,0,1), 0,			NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xz.equal",		1.0f,	1.0f,	1,	NxVec3(0.01f,0,0.005f),		NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xy.equal",		1.0f,	1.0f,	1,	NxVec3(0.01f,-0.02f,0),		NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "yz.equal",		1.0f,	1.0f,	1,	NxVec3(0,-0.02f,0.005f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xy.equal.it2",	1.0f,	1.0f,	2,	NxVec3(0.01f,-0.02f,0),		NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xy.equal.it4",	1.0f,	1.0f,	4,	NxVec3(0.01f,-0.02f,0),		NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false },
	{ "xy.equal.ff",	1.0f,	1.0f,	1,	NxVec3(0.01f,-0.02f,0),		NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		true },
	{ "gen",			0.05f,	2.5f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false },
	{ "gen.equal",		1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false },
	{ "gen.it4",		0.05f,	2.5f,	4,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false },
	{ "zero.spin",		0.05f,	2.5f,	1,	NxVec3(0,0,0),		NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0.4f,0.3f,0.9f),		false },
	{ "zero.spin.equal",	1.0f,	1.0f,	1,	NxVec3(0,0,0),		NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(4.0f,3.0f,9.0f),		false },
	{ "gen.lockang",	0.05f,	2.5f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			1,	NxVec3(0,0,0),		false },
	{ "gen.lockang.equal",	1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			1,	NxVec3(0,0,0),		false },
	{ "ang.only.equal",	1.0f,	1.0f,	1,	NxVec3(0,0,0),		NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			1,	NxVec3(0,0,0),		false },
	{ "ang.two.equal",	1.0f,	1.0f,	1,	NxVec3(0,0,0),		NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false,	0,	6 },
	{ "gen.free.x",		1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false,	1 },
	{ "gen.free.yz",	1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false,	6 },
	{ "gen.free.y",		1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(0,0,0),		false,	2 },
	{ "tiny7",		1.0f,	1.0f,	1,	NxVec3(1e-07f,-2e-07f,5e-08f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "tiny6",		1.0f,	1.0f,	1,	NxVec3(1e-06f,-2e-06f,5e-07f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "tiny5",		1.0f,	1.0f,	1,	NxVec3(1e-05f,-2e-05f,5e-06f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "tiny4",		1.0f,	1.0f,	1,	NxVec3(0.0001f,-0.0002f,5e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "tiny0",		1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.0003",		1.0f,	1.0f,	1,	NxVec3(0.0003f,-0.0006f,0.00015f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.0006",		1.0f,	1.0f,	1,	NxVec3(0.0006f,-0.0012f,0.0003f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.001",		1.0f,	1.0f,	1,	NxVec3(0.001f,-0.002f,0.0005f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.0015",		1.0f,	1.0f,	1,	NxVec3(0.0015f,-0.003f,0.00075f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.002",		1.0f,	1.0f,	1,	NxVec3(0.002f,-0.004f,0.001f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.003",		1.0f,	1.0f,	1,	NxVec3(0.003f,-0.006f,0.0015f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.005",		1.0f,	1.0f,	1,	NxVec3(0.005f,-0.01f,0.0025f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.01",		1.0f,	1.0f,	1,	NxVec3(0.01f,-0.02f,0.005f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00011",		1.0f,	1.0f,	1,	NxVec3(0.00011f,-0.00022f,5.5e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00013",		1.0f,	1.0f,	1,	NxVec3(0.00013f,-0.00026f,6.5e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.000135",		1.0f,	1.0f,	1,	NxVec3(0.000135f,-0.00027f,6.75e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00014",		1.0f,	1.0f,	1,	NxVec3(0.00014f,-0.00028f,7e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.000145",		1.0f,	1.0f,	1,	NxVec3(0.000145f,-0.00029f,7.25e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00015",		1.0f,	1.0f,	1,	NxVec3(0.00015f,-0.0003f,7.5e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.000175",		1.0f,	1.0f,	1,	NxVec3(0.000175f,-0.00035f,8.75e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.0002",		1.0f,	1.0f,	1,	NxVec3(0.0002f,-0.0004f,0.0001f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00022",		1.0f,	1.0f,	1,	NxVec3(0.00022f,-0.00044f,0.00011f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00025",		1.0f,	1.0f,	1,	NxVec3(0.00025f,-0.0005f,0.000125f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.000155",		1.0f,	1.0f,	1,	NxVec3(0.000155f,-0.00031f,7.75e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00016",		1.0f,	1.0f,	1,	NxVec3(0.00016f,-0.00032f,8e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.000165",		1.0f,	1.0f,	1,	NxVec3(0.000165f,-0.00033f,8.25e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "sweep0.00017",		1.0f,	1.0f,	1,	NxVec3(0.00017f,-0.00034f,8.5e-05f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "diag0.0002",		1.0f,	1.0f,	1,	NxVec3(0.0002f,-0.0002f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "diag0.00022",		1.0f,	1.0f,	1,	NxVec3(0.00022f,-0.00022f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "diag0.00024",		1.0f,	1.0f,	1,	NxVec3(0.00024f,-0.00024f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "diag0.00026",		1.0f,	1.0f,	1,	NxVec3(0.00026f,-0.00026f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "diag0.00028",		1.0f,	1.0f,	1,	NxVec3(0.00028f,-0.00028f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "diag0.0003",		1.0f,	1.0f,	1,	NxVec3(0.0003f,-0.0003f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "eps1.18e-07",		1.0f,	1.0f,	1,	NxVec3(0.000242899156f,-0.000242899156f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "eps1.19e-07",		1.0f,	1.0f,	1,	NxVec3(0.000243926218f,-0.000243926218f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "eps1.195e-07",		1.0f,	1.0f,	1,	NxVec3(0.000244438131f,-0.000244438131f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "eps1.2e-07",		1.0f,	1.0f,	1,	NxVec3(0.000244948974f,-0.000244948974f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "eps1.21e-07",		1.0f,	1.0f,	1,	NxVec3(0.000245967478f,-0.000245967478f,0),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "angonly.small",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 5,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	7,	7 },
	{ "angonly.big",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 40,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	7,	7 },
	{ "angonly.big.spin",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 40,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false,	7,	7 },
	{ "angonly.x",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,0,0), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	7,	7 },
	{ "angonly.y",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(0,1,0), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	7,	7 },
	{ "angonly.xz",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,0,1), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	7,	7 },
	{ "angonly.huge",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 110,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	7,	7 },
	{ "angonly.spin",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,0,0), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false,	7,	7 },
	{ "zdir",		1.0f,	1.0f,	1,	NxVec3(0.003f,-0.002f,0.01f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "zdir.neg",	1.0f,	1.0f,	1,	NxVec3(0.003f,0.004f,-0.01f),	NxVec3(0,0,1), 0,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "zdir.turned",	1.0f,	1.0f,	1,	NxVec3(0.003f,-0.002f,0.01f),	NxVec3(1,2,3), 20,		NxVec3(3,-1,2), 15,			0,	NxVec3(4.0f,3.0f,2.0f),		false },
	{ "lim.cone",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	0,	0,	6 },
	{ "lim.cone.twist",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	0,	0,	7 },
	{ "lim.cone.twist.lin",	1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	0,	0,	7 },
	{ "lim.elbow",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	0,	3,	4 },
	{ "lim.elbow.lin",	1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	0,	3,	4 },
	{ "lim.swinglock",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,2,3), 30,		NxVec3(0,0,1), 0,			0,	NxVec3(0,0,0),		false,	0,	1,	6 },
	{ "lim.inside.spin",	1.0f,	1.0f,	1,	NxVec3(0,0,0),	NxVec3(1,0,0), 5,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false,	0,	0,	7 },
	{ "lim.elbow.spin",	1.0f,	1.0f,	1,	NxVec3(0.012f,-0.017f,0.008f),	NxVec3(1,2,3), 10,		NxVec3(0,0,1), 0,			0,	NxVec3(4.0f,3.0f,2.0f),		false,	0,	3,	4 },
};

int main( int argc, char** argv )
{
	GSdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION, NULL, &GOutput );
	GSdk->setParameter( NX_ADAPTIVE_FORCE, 0 );
	for( unsigned v=0; v<sizeof(GVariants)/sizeof(GVariants[0]); v++ )
	{
		bool bRun = argc < 2;
		for( int a=1; a<argc; a++ )
		{
			bRun = bRun || !strcmp( argv[a], GVariants[v].Name );
		}
		if( bRun )
		{
			RunE( GVariants[v] );
		}
	}
	NxReleasePhysicsSDK( GSdk );
	return 0;
}
