// Which pairs the contact modification callback is called for. A box resting on the ground (a static box, a plane or
// a height field) and a second box resting on it, with one way of asking for contact modification at a time: the
// actor flag on the lower box or on the ground, the actor pair flag on the pair box-ground, the actor group pair flag
// for the groups of the box and the ground (either order), a group pair's flags without the modification bit (the
// engine's notify groups), the box asleep. Printed for each variant: how many times onContactConstraint was called in
// three steps, for which shape kinds, and the boxes' heights after them; the callback drops every contact in the
// 'drop' variants, and the 'fall' ones drop the boxes from 0.3 above for 30 steps. docs/porting/LOG.md, "Contact modification only for the pairs that ask for it".
#include <cstdio>
#include <cstring>
#include "NxPhysics.h"
#ifdef PHYSCALL_REAL
#include "PhysXLoader.h"
#endif
static NxPhysicsSDK* Sdk;
struct FModify : public NxUserContactModify
{
	int Calls[8][8];
	bool bDrop;
	virtual bool onContactConstraint( NxU32& Changed, const NxShape* S0, const NxShape* S1, const NxU32, const NxU32, NxContactCallbackData& )
	{
		Changed = 0;
		Calls[S0->getType() & 7][S1->getType() & 7]++;
		return !bDrop;
	}
};
static FModify Modify;
enum { GROUND_BOX, GROUND_PLANE, GROUND_FIELD };
static NxReal GLift = 0.0f;
static int GSteps = 3;
static void Run( const char* Name, int Ground, int Ask, bool bDrop, bool bSleep )
{
	NxSceneDesc SD; SD.gravity = NxVec3( 0.0f, -9.81f, 0.0f ); SD.flags &= ~NX_SF_SIMULATE_SEPARATE_THREAD;
	SD.maxTimestep = 1.0f / 60.0f; SD.maxIter = 8; SD.timeStepMethod = NX_TIMESTEP_FIXED;
	SD.userContactModify = &Modify;
	NxScene* S = Sdk->createScene( SD );
	memset( Modify.Calls, 0, sizeof(Modify.Calls) );
	Modify.bDrop = bDrop;
	NxActorDesc GD;
	NxBoxShapeDesc GB; GB.dimensions = NxVec3( 5.0f, 0.5f, 5.0f ); GB.localPose.t = NxVec3( 0.0f, -0.5f, 0.0f );
	NxPlaneShapeDesc GP; GP.normal = NxVec3( 0.0f, 1.0f, 0.0f );
	NxHeightFieldDesc HD; NxU32 Samples[9]; memset( Samples, 0, sizeof(Samples) );
	HD.nbRows = 3; HD.nbColumns = 3; HD.samples = Samples; HD.sampleStride = 4;
	NxHeightFieldShapeDesc GF;
	if( Ground == GROUND_FIELD )
	{
		GF.heightField = Sdk->createHeightField( HD ); GF.heightScale = 1.0f; GF.rowScale = 5.0f; GF.columnScale = 5.0f; GF.holeMaterial = 100;
		GD.globalPose.t = NxVec3( -5.0f, 0.0f, -5.0f );
	}
	if( Ground == GROUND_BOX ) GD.shapes.pushBack( &GB ); else if( Ground == GROUND_PLANE ) GD.shapes.pushBack( &GP ); else GD.shapes.pushBack( &GF );
	NxActor* G = S->createActor( GD );
	NxBoxShapeDesc B; B.dimensions = NxVec3( 0.5f, 0.5f, 0.5f );
	NxBodyDesc Body; Body.mass = 1.0f; Body.massSpaceInertia = NxVec3( 0.2f, 0.2f, 0.2f );
	NxActorDesc BD; BD.shapes.pushBack( &B ); BD.body = &Body; BD.density = 0.0f;
	BD.globalPose.t = NxVec3( 0.0f, 0.49f + GLift, 0.0f );
	NxActor* A = S->createActor( BD );
	BD.globalPose.t = NxVec3( 0.0f, 1.48f + 2.0f * GLift, 0.0f );
	NxActor* C = S->createActor( BD );
	A->setGroup( 2 ); C->setGroup( 2 ); G->setGroup( 3 );
	switch( Ask )
	{
	case 0: break;
	case 1: A->raiseActorFlag( NX_AF_CONTACT_MODIFICATION ); break;
	case 2: G->raiseActorFlag( NX_AF_CONTACT_MODIFICATION ); break;
	case 3: S->setActorPairFlags( *A, *G, NX_NOTIFY_CONTACT_MODIFICATION ); break;
	case 4: S->setActorGroupPairFlags( 2, 3, NX_NOTIFY_CONTACT_MODIFICATION ); break;
	case 5: S->setActorGroupPairFlags( 3, 2, NX_NOTIFY_CONTACT_MODIFICATION ); break;
	case 6: S->setActorGroupPairFlags( 2, 3, NX_NOTIFY_ON_START_TOUCH | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_FORCES ); break;
	case 7: S->setActorGroupPairFlags( 2, 2, NX_NOTIFY_CONTACT_MODIFICATION ); break;
	case 8: S->setActorPairFlags( *A, *C, NX_NOTIFY_CONTACT_MODIFICATION ); break;
	}
	if( bSleep ) { A->putToSleep(); C->putToSleep(); }
	for( int k=0; k<GSteps; k++ ) { S->simulate( 1.0f / 60.0f ); S->flushStream(); S->fetchResults( NX_RIGID_BODY_FINISHED, true ); }
	printf( "modify.%s calls", Name );
	for( int i=0; i<8; i++ ) for( int j=0; j<8; j++ ) if( Modify.Calls[i][j] ) printf( " %d-%d:%d", i, j, Modify.Calls[i][j] );
	printf( " y %.6f %.6f\n", A->getGlobalPosition().y, C->getGlobalPosition().y );
	Sdk->releaseScene( *S );
}
int main()
{
	Sdk = NxCreatePhysicsSDK( NX_PHYSICS_SDK_VERSION );
	const char* Grounds[3] = { "box", "plane", "field" };
	const char* Asks[9] = { "none", "actor.lower", "actor.ground", "pair.lower.ground", "group.2.3", "group.3.2", "group.notify", "group.2.2", "pair.lower.upper" };
	char Name[128];
	for( int g=0; g<3; g++ )
	{
		for( int a=0; a<9; a++ )
		{
			for( int d=0; d<2; d++ )
			{
				snprintf( Name, sizeof(Name), "%s.%s%s", Grounds[g], Asks[a], d ? ".drop" : "" );
				Run( Name, g, a, d == 1, false );
			}
		}
		snprintf( Name, sizeof(Name), "%s.actor.lower.asleep", Grounds[g] );
		Run( Name, g, 1, false, true );
		// (dropped from 0.3 above for 30 steps: whether the callback's false discards the contact)
		GLift = 0.3f; GSteps = 30;
		for( int d=0; d<2; d++ )
		{
			snprintf( Name, sizeof(Name), "%s.actor.lower.fall%s", Grounds[g], d ? ".drop" : "" );
			Run( Name, g, 1, d == 1, false );
		}
		GLift = 0.0f; GSteps = 3;
	}
	NxReleasePhysicsSDK( Sdk );
	return 0;
}
