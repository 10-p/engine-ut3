/*=============================================================================
	NxCompatInternal.h: the objects behind the PhysX 2 interface: each Nx class has an Np class that holds the
	PhysX 3.4 object. Included by the layer's own sources only.
=============================================================================*/

#ifndef NX_COMPAT_INTERNAL_H
#define NX_COMPAT_INTERNAL_H

#include "NxCompat.h"

#include "PxPhysicsAPI.h"
#include "extensions/PxDefaultStreams.h"
#include "extensions/PxRigidBodyExt.h"
#include "extensions/PxRigidActorExt.h"
#include "extensions/PxD6Joint.h"
#include "extensions/PxDistanceJoint.h"
#include "extensions/PxDefaultCpuDispatcher.h"
#include "geometry/PxGeometryQuery.h"
#include "geometry/PxMeshQuery.h"

#include <vector>
#include <algorithm>
#include <map>
#include <utility>

using namespace physx;

/*-----------------------------------------------------------------------------
	Conversions.
-----------------------------------------------------------------------------*/

inline PxVec3 N2P( const NxVec3& v )				{ return PxVec3( v.x, v.y, v.z ); }
inline NxVec3 P2N( const PxVec3& v )				{ return NxVec3( v.x, v.y, v.z ); }
inline PxQuat N2P( const NxQuat& q )				{ return PxQuat( q.x, q.y, q.z, q.w ); }
inline NxQuat P2N( const PxQuat& q )				{ NxQuat r; r.setXYZW( q.x, q.y, q.z, q.w ); return r; }
/**
 * A pose's turn as PhysX 2.7's setGlobalPose stores it: the quaternion of the matrix's largest diagonal term (the trace
 * when it is not negative) worked in the x87's long arithmetic (double here) and rounded to floats, then made unit in
 * the long arithmetic and rounded again (probes/quat-conv: 2,000 turns bit for bit). PhysX 3.4 keeps it as given
 * (NpPhysics.cpp, NpShape.cpp). (2.7's createActor keeps the first rounding, one unit in the last place apart in 54
 * of the 2,000; the layer's joints are not given that: rag float step 1 2 % apart with it.)
 */
inline PxQuat N2PRot( const NxMat33& m )
{
	const double tr = ((double)m(0,0) + m(1,1)) + m(2,2);
	double q[4];
	if( tr >= 0.0 )
	{
		double s = sqrt( tr + 1.0 );
		q[3] = 0.5 * s;
		s = 0.5 / s;
		q[0] = ((double)m(2,1) - m(1,2)) * s;
		q[1] = ((double)m(0,2) - m(2,0)) * s;
		q[2] = ((double)m(1,0) - m(0,1)) * s;
	}
	else
	{
		int i = 0;
		if( m(1,1) > m(0,0) ) i = 1;
		if( m(2,2) > m(i,i) ) i = 2;
		const int j = (i + 1) % 3, k = (i + 2) % 3;
		double s = sqrt( ((double)m(i,i) - ((double)m(j,j) + m(k,k))) + 1.0 );
		q[i] = 0.5 * s;
		s = 0.5 / s;
		q[j] = ((double)m(j,i) + m(i,j)) * s;
		q[k] = ((double)m(k,i) + m(i,k)) * s;
		q[3] = ((double)m(k,j) - m(j,k)) * s;
	}
	const double x = (PxReal)q[0], y = (PxReal)q[1], z = (PxReal)q[2], w = (PxReal)q[3];
	const double l = sqrt( x*x + y*y + z*z + w*w );
	return PxQuat( (PxReal)(x / l), (PxReal)(y / l), (PxReal)(z / l), (PxReal)(w / l) );
}
inline PxTransform N2P( const NxMat34& m )
{
	return PxTransform( N2P(m.t), N2PRot(m.M) );
}
inline NxMat34 P2N( const PxTransform& t )
{
	NxMat34 m;
	m.M.fromQuat( P2N(t.q) );
	m.t = P2N(t.p);
	return m;
}
inline NxMat33 P2NRot( const PxQuat& q )			{ NxMat33 m; m.fromQuat( P2N(q) ); return m; }

/** PhysX 3's capsule lies along its x axis, PhysX 2's along y: the turn from one to the other. */
inline PxQuat CapsuleTurn()							{ return PxQuat( PxHalfPi, PxVec3( 0.0f, 0.0f, 1.0f ) ); }

/*-----------------------------------------------------------------------------
	The library.
-----------------------------------------------------------------------------*/

class NpScene;
class NpActor;
class NpShape;
class NpWheelShape;
class NpJoint;
class NpEffector;

struct NpGlobals
{
	NxUserAllocator*	Allocator;
	NxUserOutputStream*	Output;
	PxFoundation*		Foundation;
	PxPhysics*			Physics;
	PxCooking*			Cooking;
	NxCookingParams		CookingParams;
	NxReal				Params[NX_PARAMS_NUM_VALUES];
	std::vector<NpScene*> Scenes;
	NxU32				NumConvexMeshes, NumTriangleMeshes, NumClothMeshes;
};
extern NpGlobals GNp;

/** A message of the layer's own, through the application's output stream. */
void NpReport( NxErrorCode Code, const char* Message, const char* File, int Line );
#define NP_WARN(msg) NpReport( NXE_DB_WARNING, msg, __FILE__, __LINE__ )

/*-----------------------------------------------------------------------------
	Meshes.
-----------------------------------------------------------------------------*/

class NpConvexMesh : public NxConvexMesh
{
public:
	PxConvexMesh*		Px;
	NxU32				RefCount;
	/** the hull's vertices and its faces as triangles, made when first asked for (the triangles of a hull PhysX 2.7
		cooked are its own, kept when it is read) */
	std::vector<NxVec3>	Verts;
	std::vector<NxI32>	Tris;
	bool				bHaveArrays;

	NpConvexMesh( PxConvexMesh* InPx ) : Px(InPx), RefCount(0), bHaveArrays(false) {}
	void MakeArrays();
};

class NpTriangleMesh : public NxTriangleMesh
{
public:
	PxTriangleMesh*	Px;
	NxU32			RefCount;
	/** the highest material index its triangles name, 0 when they name none */
	NxU32			MaxMaterial;
	bool			bHasMaterials;

	NpTriangleMesh( PxTriangleMesh* InPx ) : Px(InPx), RefCount(0), MaxMaterial(0), bHasMaterials(false) {}
};

class NpHeightField : public NxHeightField
{
public:
	/** the samples as given: the PhysX object is made per hole material, when a shape needs it */
	std::vector<PxHeightFieldSample>	Samples;
	NxU32								Rows, Columns;
	NxReal								Thickness, ConvexEdgeThreshold;
	NxU32								Flags;
	NxU32								RefCount;
	std::map<NxU32,PxHeightField*>		ByHole;

	NpHeightField() : Rows(0), Columns(0), Thickness(0.0f), ConvexEdgeThreshold(0.0f), Flags(0), RefCount(0) {}
	/**
	 * The field whose samples with this material (its low seven bits) are holes, 0x100 for none; with its rows or
	 * columns in reverse order for a shape whose row or column scale is negative (PhysX 3 has no such scale); one for
	 * each own material of the shapes too (solver/PxMaterial27.h keeps whether a sample is a hole, and that material).
	 */
	PxHeightField* Get( NxU32 HoleMaterial, bool bFlipRows, bool bFlipColumns, PxMaterial* Own );
	void Release();
};

class NpCCDSkeleton : public NxCCDSkeleton
{
};

/*-----------------------------------------------------------------------------
	Materials, shapes, actors.
-----------------------------------------------------------------------------*/

class NpMaterial : public NxMaterial
{
public:
	PxMaterial*		Px;
	NpScene*		Scene;
	NxMaterialIndex	Index;
	NxMaterialDesc	Desc;

	NpMaterial( NpScene* InScene, NxMaterialIndex InIndex );
	void Apply();
};

class NpShape : public NxShape
{
public:
	NpActor*			Actor;
	/** NULL for a wheel */
	PxShape*			Px;
	NxShapeType			Type;
	NxCollisionGroup	Group;
	NxU32				Flags;
	NxGroupsMask		Mask;
	NxMaterialIndex		Material;
	NxCCDSkeleton*		CCD;
	NxReal				SkinWidth;
	const char*			Name;
	NpConvexMesh*		Convex;
	NpTriangleMesh*		TriMesh;
	NpHeightField*		HeightField;
	NxHeightFieldShapeDesc HFDesc;
	/** a plane's normal as it was given, made a unit (PhysX 3.4 keeps a plane as a turn, whose x axis is a little off it) */
	PxVec3				PlaneNormal;
	/** a plane's distance along its normal as it was given (its equation normal . x = d, in its actor's frame) */
	PxReal				PlaneD;
	/** the pose in the actor as PhysX 2 has it (for a capsule not the PhysX 3 shape's) */
	NxMat34				LocalPose;

	NpShape( NpActor* InActor, NxShapeType InType );
	virtual ~NpShape();
	/** the shape's place and axes in the world as PhysX 2.7 makes them from its actor's pose (NpShapeFrame27) */
	void WorldFrame( PxVec3& Place, PxVec3 Axes[3] ) const;
	/** flags and filter words of the PhysX shape from this shape's and its actor's settings */
	void ApplyFlags();
	void ApplyMaterial();
	/** the skin width, to PhysX 3.4 as a rest offset */
	void ApplySkin();
	/** the pose of the PhysX 3 shape in the world */
	PxTransform GlobalPose() const;
};

class NpActor : public NxActor
{
public:
	NpScene*			Scene;
	PxRigidActor*		Px;
	/** NULL for a static actor */
	PxRigidDynamic*		Dyn;
	std::vector<NxShape*> Shapes;
	NxActorGroup		Group;
	NxU32				ActorFlags;
	NxU32				BodyFlags;
	const char*			Name;
	NxCompartment*		Compartment;
	NxReal				SleepLinVel, SleepAngVel;
	/** PhysX 2.7's damping of a body about to sleep (NxBodyDesc::sleepDamping); NpScene::SleepDamp applies it */
	NxReal				SleepDamping;
	/** putToSleep was called: PhysX 2.7 puts the body to sleep when the scene next steps, dropping the speed it was
		given meanwhile; until then it is awake, and only wakeUp takes the call back (NpScene::SleepWanted) */
	bool				bSleepWanted;
	/** whether the body slept after the scene's last step: PhysX 2.7's isSleeping tells that, not what a call since asked */
	bool				bSeenAsleep;
	/** forces and torques that act through every step of the frame being simulated; a body asleep through a frame
		keeps them for its first frame awake, as it keeps what pushes it was given while asleep without being woken */
	PxVec3				FrameForce, FrameTorque, FrameAccel, FrameAngAccel;
	/** the same as the accelerations PhysX 2.7 sums them into, call by call: the step adds the linear one to gravity */
	PxVec3				FrameLinAcc, FrameAngAcc;
	/** the changes of speed of impulses given to the body while asleep without waking it: its first step awake adds them */
	PxVec3				AsleepLinVel, AsleepAngVel;
	bool				bHasFrameForces;
	/** the body was awake in a step of the frame: its frame's forces are spent */
	bool				bFrameForcesTaken;
	/** a kinematic actor's place at the end of the frame, and whether one was asked for */
	PxTransform			KinTarget;
	bool				bHasKinTarget;
	std::vector<NpWheelShape*> Wheels;
	/** the order the scene made its actors in: PhysX 2.7 names the one made first as a contact pair's first actor */
	NxU32				Serial;

	NpActor( NpScene* InScene );
	~NpActor();
	bool IsKinematic() const						{ return Dyn && (BodyFlags & NX_BF_KINEMATIC); }
	bool CanMove() const							{ return Dyn && !(BodyFlags & NX_BF_KINEMATIC); }
	void ApplyBodyFlags();
	/** filtering is decided again for every shape of the actor */
	void ResetFiltering();
	void AddFrameForce( const PxVec3& Force, const PxVec3& Torque, NxForceMode Mode, bool bWakeUp );
};

/*-----------------------------------------------------------------------------
	Joints.
-----------------------------------------------------------------------------*/

/** Every joint the layer makes; the Nx joint classes add no members, so an NxJoint* of ours is one of these. */
class NpJoint : public NxJoint
{
public:
	NpScene*		Scene;
	NxJointType		Type;
	PxJoint*		Px;
	NpActor*		Actors[2];
	bool			bBroken;
	const char*		Name;

	NpJoint( NpScene* InScene, NxJointType InType ) : Scene(InScene), Type(InType), Px(0), bBroken(false), Name(0) { Actors[0] = Actors[1] = 0; }
	virtual ~NpJoint() {}
	/** before a step of the scene */
	virtual void Step( NxReal Dt ) {}
	/** after it */
	virtual void PostStep( NxReal Dt ) {}
};

class NpD6Joint : public NpJoint
{
public:
	NxD6JointDesc	Desc;
	PxD6Joint*		D6;

	NpD6Joint( NpScene* InScene ) : NpJoint( InScene, NX_JOINT_D6 ), D6(0), NumRows(0) { Scale[0] = Scale[1] = 1.0f; }
	/** make the PhysX joint from Desc, or bring it up to Desc */
	void Apply();
	/** the drives and the bodies' shares for the step to come: both depend on the bodies as they are now */
	virtual void Step( NxReal Dt );
	/** the drives' last pass over the velocities, after the positions have moved */
	virtual void PostStep( NxReal Dt );

	/** A soft drive's row for PostStep: its axis in the world, the share of the way to the target one pass takes, the target. */
	struct FDriveRow
	{
		PxVec3	Axis;
		PxReal	Relax;
		PxReal	Target;
		bool	bAngular;
		/** a slerp drive's row keeps what it was made with for its last pass: its response, and what a unit impulse turns each body by */
		bool	bKept;
		PxReal	Response;
		PxVec3	Turn[2];
	};
	FDriveRow	Rows[6];
	PxU32		NumRows;

	/** a slerp drive's rows before a step */
	void StepSlerp( NxReal Dt );
	/** a linear limit with a spring: PhysX's soft row (Px1DConstraintFlag::eRELAXED), of any size */
	bool HasSoftLinearLimit() const;
	/** each body's share in the joint: 0 for the body of the lower dominance group */
	PxReal		Scale[2];
};

/** A rope over two pulleys, kept by forces of the layer's own: the sum of the two rope lengths is held. */
class NpPulleyJoint : public NpJoint
{
public:
	NxPulleyJointDesc Desc;

	NpPulleyJoint( NpScene* InScene ) : NpJoint( InScene, NX_JOINT_PULLEY ) {}
	virtual void Step( NxReal Dt );
};

inline NpJoint* Np( NxJoint* j )					{ return static_cast<NpJoint*>(j); }
inline const NpJoint* Np( const NxJoint* j )		{ return static_cast<const NpJoint*>(j); }

class NpEffector : public NxSpringAndDamperEffector
{
public:
	NpScene*						Scene;
	NxSpringAndDamperEffectorDesc	Desc;
	/** the two points, in their actors' frames (the world's for no actor) */
	PxVec3							Local1, Local2;

	NpEffector( NpScene* InScene ) : Scene(InScene), Local1(0.0f), Local2(0.0f) {}
	void Step();
};

/*-----------------------------------------------------------------------------
	Wheels.
-----------------------------------------------------------------------------*/

/**
 * A wheel's pair's place in the order PhysX 2.7 begins pairs: by the step whose bounds pass found it (0: none), then
 * a static shape's before a body's, then by the wheel's body and shape, then by the other's body and shape.
 */
struct FWheelPairKey
{
	PxU32	Step;
	PxU32	bDynamic;
	PxU32	WheelSerial, WheelIndex, OtherSerial, OtherIndex;
	bool operator<( const FWheelPairKey& B ) const;
};

class NpWheelShape : public NpShape
{
public:
	NxWheelShapeDesc	Desc;
	/**
	 * The wheel's sphere along its travel as a shape of PhysX 3.4's that touches nothing (its pairs have no
	 * contacts): PhysX 2.7 counts what a wheel's bounds meet among the body's interactions, and a body's threshold
	 * for sleep grows with them (physcall sleepground.wheel.*). UpdateReach makes it fit the wheel again.
	 */
	PxShape*			Reach;
	void				UpdateReach();
	NxReal				AxleSpeed;
	/** the last step's contact */
	bool				bContact;
	NxWheelContactData	Contact;
	NpShape*			ContactShape;

	/** The suspension as a row of the step being made (NpWheelRows): where and along what it pushes, and what it gave. */
	bool				bRow;
	/** the stop at the suspension's end as a row of this step: whether there is one and anything moves for it, how
		far the ground is past the point the wheel rests at (less than nothing: short of it), what it gave */
	bool				bStop, bStopResponds;
	PxReal				StopPast, StopImpulse;
	/** the ray met something in this step (not a contact made once more) */
	bool				bHitNow;
	/** the first of the kinds of shape the wheel's ray meets in this step, in the kinds' order, and the first of its
		pairs of that kind (TakeContacts) */
	PxU32				MeetKind;
	FWheelPairKey		MeetKey;
	/**
	 * PhysX 2.7's row objects of the wheel, as the scene's count of rows made when each was made (0: none): the
	 * spring, the stop, the tire across and along (NpWheelRowsBuild).
	 */
	PxU32				RowMade[4];
	PxVec3				RowPoint, RowDir, RowNormal, RowAlong, RowAcross;
	/** the stop's direction: the ground's normal, whatever the spring's */
	PxVec3				StopDir;
	/**
	 * The actor the wheel's rows act against: the one it first stood on, kept while the two bodies' bounds meet and
	 * the wheel stands on something in every step, whatever its ray then meets (PhysX 2.7's pair of the two bodies;
	 * physcall wheelrow). A wheel run from the ground onto a body lying there treats that body as ground.
	 */
	NpActor*			Owner;
	/** the two bodies' bounds met at the start of the step before: their pair lives a step longer */
	bool				bOwnerMet;
	/**
	 * What a row of the wheel acts against: the actor; whether the row moves the wheel's own body (not where that
	 * dominates the actor); the body where the row moves it; its velocity at the point; what the step's gravity and
	 * forces add to it there, where it moves with the rows. Where the ray met another actor than this one, the row
	 * acts on this one at the point and along the directions the ray found, taken in the frame of what it met and
	 * put in this actor's frame (Turn, bTurned; Point): PhysX 2.7 keeps the pair's contact in its second actor's
	 * frame (probes/wheel-switch). Vel and Gain are in the wheel's frame of things.
	 */
	struct FSide
	{
		NpActor*		Actor;
		bool			bWheelYields;
		PxRigidDynamic*	Push;
		PxVec3			Vel, Gain;
		bool			bTurned;
		PxQuat			Turn;
		PxVec3			Point;
		/** a direction of the wheel's rows as this actor takes it, and a velocity of this actor's as the wheel's rows see it */
		PxVec3 ToOther( const PxVec3& V ) const { return bTurned ? Turn.rotate(V) : V; }
		PxVec3 FromOther( const PxVec3& V ) const { return bTurned ? Turn.rotateInv(V) : V; }
	};
	/**
	 * The spring's and the tire's rows act against the owner; the stop at the suspension's end against what the
	 * ray meets (PhysX 2.7: a body run onto from the ground takes no spring, but takes a wheel come down to its
	 * stop on it; physcall wheelrow, pair).
	 */
	FSide				RowSide, StopSide;
	void MakeSide( FSide& Out, NpActor* Other, const PxVec3& Point, const PxTransform* Turn, NxReal Dt );
	NpShape*			RowShape;
	PxReal				RowDistance;
	/** the skin widths of the wheel and of what it stands on */
	PxReal				RowSkins;
	/** what a unit impulse changes of the row's velocity (where it is 0 the row is not made), h spring + damper, the target */
	PxReal				RowResponse, RowSoft, RowTarget;
	/** the impulse the spring gave in the step */
	PxReal				RowImpulse;
	/** the force the suspension gave in the last step it worked: the load of the tire in the next */
	PxReal				RowLoad;
	NxReal				MotorGain, Braking;

	/**
	 * The tire as two rows of the step being made, across the wheel (0) and along it (1): the direction on the
	 * ground, what the tire's give adds to a row's response, the speed asked back of the patch's offset in the
	 * iterations before the positions move, and the impulse given.
	 */
	bool				bTire, bTireSlides, bTireLocked;
	/** the clamped friction model instead: rows without give, each within TireLimit in the step */
	bool				bTireClamped;
	PxReal				TireLimit[2];
	PxVec3				TireDir[2];
	PxReal				TireGive[2], TireBias[2], TireImpulse[2];
	/** the patch's offset along each row while it holds (0 once it let go) */
	PxReal				TireHold[2];
	/** what the forces of the step add to the patch's velocity */
	PxVec3				TireGravity;
	/** the rim's speed the row along the wheel pulls to */
	PxReal				TireRim;
	/** where the ray meets against the patch's place */
	PxVec3				TireOffset;
	/**
	 * The shape of the last contact taken (kept through steps without one) and the patch's place: a point of that
	 * shape's actor, in its frame. A contact taken on another shape puts the place where it meets.
	 */
	NpShape*			TirePlaceShape;
	PxVec3				TirePlace;
	/**
	 * PhysX 2.7's pairs of the wheel and the shapes its bounds meet (PhysX 3.4's pairs of the Reach shape), each with
	 * its place in the order pairs begin: the wheel's contacts are taken in that order, shape kind by shape kind
	 * (NpWheelShape::Step).
	 */
	struct FPair
	{
		NpShape*		Shape;
		FWheelPairKey	Key;
	};
	std::vector<FPair>	Pairs;
	/** the pair's place, or none */
	const FWheelPairKey* PairKey( NpShape* Shape ) const;
	/** the contacts of the ray's touches taken as PhysX 2.7 takes them, the patch's place set; the one that stands */
	PxU32 TakeContacts( const PxRaycastHit* Touches, PxU32 NumTouches, const PxVec3& Up );
	/** the offset and whether the tire let go in the last step, for a contact made once more */
	PxVec3				LastOffset;
	bool				bLastSlides;

	NpWheelShape( NpActor* InActor, const NxWheelShapeDesc& InDesc );
	/** before a step of the scene: the ray, and the suspension's row from what it hits */
	void Step( NxReal Dt );
	/**
	 * What the ray met in the last step, the point and the normal in the wheel's body's frame, and what the tire had
	 * (load, values, spin): the step after, if the ray meets nothing, the rows are made from it once more
	 * (bLingering while they are; nothing is reported).
	 */
	bool				bLastHit, bLingering;
	NpShape*			LastShape;
	PxVec3				LastPoint, LastNormal;
	PxReal				LastDistance, LastLoad, LastValues[2], LastAxleSpeed, LastTravel;
	NxSpringDesc		LastSuspension;
	/** the poses of the wheel's body, the owner and what the ray met in the step of that contact, and the owner's turn then */
	PxTransform			LastBodyPose, LastOwnerPose, LastHitPose, LastTurn;
	/** the rows of the step from what the ray met */
	void Rows( NxReal Dt, PxReal Load, const PxVec3& Point, const PxVec3& Normal, PxReal Distance, NpShape* HitShape, NpActor* HitActor,
		const PxTransform* OwnerTurn, const PxTransform* HitTurn );
	/** the tire's rows for a load, and the report */
	void TireSetup( NxReal Dt, PxReal Load );
};

/**
 * The rows of a body's wheels against one other actor (or the world, Other 0), solved by PhysX 3.4 in its iterations
 * with the contacts, as PhysX 2.7 solves a body's wheels and contacts together: a constraint of
 * PxConstraintFlag::eROW_FORCES whose rows are the stops of every wheel, then their springs, then their tires, each
 * in the order the wheels were made, last first. After the step each row's impulse is in Forces.
 */
class NpWheelRows : public PxConstraintConnector
{
public:
	struct FRow
	{
		PxVec3			Lin0, Ang0, Lin1, Ang1;
		PxReal			Error, Target, Min, Max, Soft, Bias;
		PxU16			Flags;
		/** the wheel and which of its rows: 0 the stop, 1 the spring, 2 the tire across, 3 the tire along */
		NpWheelShape*	Wheel;
		PxU32			Kind;
	};
	/** the constant block PhysX copies: first the address the rows' impulses go to (PxConstraintFlag::eROW_FORCES) */
	struct FBlock
	{
		PxReal*			Forces;
		NpWheelRows*	Set;
	};
	static const PxU32 MaxRows = 64;
	NpActor*			Body;
	NpActor*			Other;
	PxConstraint*		Px;
	FBlock				Block;
	PxConstraintInvMassScale Scale;
	std::vector<FRow>	Rows;
	PxReal				Forces[MaxRows];

	NpWheelRows( NpActor* InBody, NpActor* InOther );
	void				Release();
	virtual void*		prepareData()								{ return &Block; }
	virtual bool		updatePvdProperties( physx::pvdsdk::PvdDataStream&, const PxConstraint*, PxPvdUpdateType::Enum ) const { return true; }
	virtual void		onConstraintRelease()						{ Px = 0; }
	virtual void		onComShift( PxU32 )							{}
	virtual void		onOriginShift( const PxVec3& )				{}
	virtual void*		getExternalReference( PxU32& TypeId )		{ TypeId = 0; return this; }
	virtual PxBase*		getSerializable()							{ return 0; }
	virtual PxConstraintSolverPrep getPrep() const;
	virtual const void*	getConstantBlock() const					{ return &Block; }
};

/*-----------------------------------------------------------------------------
	Scene.
-----------------------------------------------------------------------------*/

struct NpContactPoint
{
	NxVec3	Point;
	NxReal	Separation;
	NxReal	Force;
	NxU32	Feature0, Feature1;
};

struct NpContactPatch
{
	NxVec3						Normal;
	std::vector<NpContactPoint>	Points;
};

struct NpContactShapePair
{
	NxShape*					Shapes[2];
	std::vector<NpContactPatch>	Patches;
};

/** What NxContactPair::stream points at. */
struct NxContactStreamData
{
	std::vector<NpContactShapePair> Pairs;
};

struct NpQueuedRay
{
	NxRay			Ray;
	NxShapesType	ShapesType;
	NxU32			Groups;
	NxReal			MaxDist;
	bool			bHasMask;
	NxGroupsMask	Mask;
	void*			UserData;
};

class NpSceneQuery : public NxSceneQuery
{
public:
	NpScene*					Scene;
	NxSceneQueryDesc			Desc;
	mutable std::vector<NpQueuedRay> Rays;

	NpSceneQuery( NpScene* InScene, const NxSceneQueryDesc& InDesc ) : Scene(InScene), Desc(InDesc) {}
};

class NpScene : public NxScene, public PxSimulationEventCallback, public PxContactModifyCallback, public PxSimulationFilterCallback
{
public:
	PxScene*				Px;
	PxDefaultCpuDispatcher*	Dispatcher;
	NxSceneDesc				Desc;
	std::vector<NpMaterial*> Materials;
	std::vector<NxActor*>	Actors;
	std::vector<NpJoint*>	Joints;
	std::vector<NpEffector*> Effectors;
	/** the scene's cloths (NxCompatCloth.cpp: put where they hang before a step, written out after it) */
	std::vector<NxCloth*>	Cloths;
	void ClothsBeforeStep( NxReal Dt );
	/** the wheels' part of a step: before PhysX 3.4's step and after it; and of an actor's release (NxCompatWheel.cpp) */
	void WheelsBeforeStep( NxReal Dt );
	void WheelsAfterStep( NxReal Dt );
	void WheelsForget( NpActor* Actor );
	void ClothsAfterStep();
	void ClothsEndFrame();
	std::vector<NpWheelShape*> Wheels;
	/** the wheels' rows of the bodies with wheels, for PhysX 3.4's solver */
	std::vector<NpWheelRows*> WheelRowSets;
	std::vector<NpActor*>	ForceActors;
	std::vector<NpActor*>	KinActors;
	std::vector<NpSceneQuery*> Queries;
	NxCompartment			Compartments[4];

	NxFilterOp				FilterOp0, FilterOp1, FilterOp2;
	bool					bFilterBool;
	NxGroupsMask			FilterK0, FilterK1;
	NxU32					ActorGroupPairFlags[32][32];
	bool					GroupCollision[32][32];
	std::map<std::pair<NpActor*,NpActor*>,NxU32> ActorPairFlags;

	NxReal					MaxTimestep;
	NxU32					MaxIter;
	NxTimeStepMethod		TimeStepMethod;
	NxReal					TimeAccumulator;
	NxReal					PendingTime;
	bool					bSimulating;
	NxU32					LastSubSteps;
	NxReal					StepDt;
	/** counts for the line the scene leaves when it is released (NXCOMPAT_LOG) */
	NxU32					NumActorsMade, NumJointsMade, NumContactReports, NumJointsBroken, NumSteps;
	/** the wheels' row objects made so far (NpWheelShape::RowMade) */
	PxU32					WheelRowsMade;
	/**
	 * The wheels' pairs (NpWheelShape::Pairs): those PhysX 3.4 found in the last step, all of them by its pair id, and
	 * each shape kind's first pair, whose place is the kind's in the order a wheel's contacts are taken.
	 */
	std::vector<std::pair<NpWheelShape*,NpShape*> > WheelPairsFound;
	std::map<PxU32,std::pair<NpWheelShape*,NpShape*> > WheelPairIds;
	FWheelPairKey			WheelKindFirst[16];
	/** whether the first kind's first pair began before the second's (a kind none of whose pairs began: last) */
	bool WheelKindBefore( PxU32 KindA, PxU32 KindB ) const;

	NpScene( const NxSceneDesc& InDesc );
	~NpScene();

	/** whether two shapes with these masks collide by the scene's filter equation */
	bool MasksCollide( const NxGroupsMask& A, const NxGroupsMask& B ) const;
	NxU32 PairFlags( NpActor* A, NpActor* B ) const;
	PxMaterial* PxMaterialOf( NxMaterialIndex Index );
	void StepOnce( NxReal Dt, NxReal FrameFraction );
	/** PhysX 2.7's sleep damping, after each step: see NpActor::SleepDamping */
	void SleepDamp( NxReal Dt );
	/** puts to sleep the bodies whose putToSleep waited for the frame's steps */
	void SleepWanted();
	/**
	 * PhysX 2.7 wakes the bodies of two actors that stop touching, with a full time to sleep (0.4 s), PhysX 3.4 only
	 * where a body loses its last contact with a still one: the pairs of actors that touch (a contact at or inside
	 * touching) this step and the step before, and the waking after each step
	 */
	std::vector<std::pair<NpActor*,NpActor*> > TouchNow, TouchBefore;
	void WakeOnLostTouch();
	/**
	 * PhysX 2.7 finds a step's touching pairs first, and a sleeping body that an awake one touches wakes there: it is
	 * in the whole step, its wheels and the pushes it kept included. PhysX 3.4 wakes it inside its own step, after the
	 * layer's stages before it; so before them a sleeping body with a shape overlapping a shape of an awake body it
	 * collides with is woken
	 */
	void WakeTouched();
	/**
	 * NXCOMPAT_NANCHECK in the environment: after each part of a step, the first moving body with a number that is
	 * not finite (its place, its velocities, the frame's forces on it) is reported once, with the part's name.
	 */
	void CheckFinite( const char* Stage );
	bool					bNanFound;
	void RemoveActorRefs( NpActor* Actor );

	// PxSimulationEventCallback
	virtual void onConstraintBreak( PxConstraintInfo* Constraints, PxU32 Count );
	virtual void onWake( PxActor** InActors, PxU32 Count ) {}
	virtual void onSleep( PxActor** InActors, PxU32 Count ) {}
	virtual void onContact( const PxContactPairHeader& Header, const PxContactPair* Pairs, PxU32 NbPairs );
	virtual void onTrigger( PxTriggerPair* Pairs, PxU32 Count ) {}
	virtual void onAdvance( const PxRigidBody* const* Bodies, const PxTransform* Poses, const PxU32 Count ) {}
	// PxContactModifyCallback
	virtual void onContactModify( PxContactModifyPair* const Pairs, PxU32 Count );
	// PxSimulationFilterCallback
	virtual PxFilterFlags pairFound( PxU32 PairID, PxFilterObjectAttributes Attributes0, PxFilterData FilterData0, const PxActor* A0, const PxShape* S0,
		PxFilterObjectAttributes Attributes1, PxFilterData FilterData1, const PxActor* A1, const PxShape* S1, PxPairFlags& PairFlags );
	virtual void pairLost( PxU32 PairID, PxFilterObjectAttributes Attributes0, PxFilterData FilterData0, PxFilterObjectAttributes Attributes1, PxFilterData FilterData1, bool bObjectRemoved );
	virtual bool statusChange( PxU32& PairID, PxPairFlags& PairFlags, PxFilterFlags& FilterFlags )	{ return false; }
};

inline NpScene*		Np( NxScene* s )				{ return static_cast<NpScene*>(s); }
inline const NpScene* Np( const NxScene* s )		{ return static_cast<const NpScene*>(s); }
inline NpActor*		Np( NxActor* a )				{ return static_cast<NpActor*>(a); }
inline const NpActor* Np( const NxActor* a )		{ return static_cast<const NpActor*>(a); }
inline NpShape*		Np( NxShape* s )				{ return static_cast<NpShape*>(s); }
inline const NpShape* Np( const NxShape* s )		{ return static_cast<const NpShape*>(s); }
inline NpMaterial*	Np( NxMaterial* m )				{ return static_cast<NpMaterial*>(m); }
inline const NpMaterial* Np( const NxMaterial* m )	{ return static_cast<const NpMaterial*>(m); }
inline NpConvexMesh* Np( NxConvexMesh* m )			{ return static_cast<NpConvexMesh*>(m); }
inline const NpConvexMesh* Np( const NxConvexMesh* m )	{ return static_cast<const NpConvexMesh*>(m); }
inline NpTriangleMesh* Np( NxTriangleMesh* m )		{ return static_cast<NpTriangleMesh*>(m); }
inline NpHeightField* Np( NxHeightField* m )		{ return static_cast<NpHeightField*>(m); }
inline const NpHeightField* Np( const NxHeightField* m )	{ return static_cast<const NpHeightField*>(m); }


/** The wheels' rows of a step for PhysX 3.4's solver (after every wheel's Step), what they gave (after the step), and
	the rows that name an actor ending with it (NxCompatWheel.cpp). */
void NpWheelRowsBuild( NpScene* Scene, NxReal Dt );
void NpWheelRowsRead( NpScene* Scene, NxReal Dt );
void NpWheelRowsForget( NpScene* Scene, NpActor* Actor );
/** a wheel's pair with another shape found or lost by PhysX 3.4's broad phase; a shape released */
void NpWheelPairFound( NpScene* Scene, PxU32 PairID, NpShape* A, NpShape* B );
void NpWheelPairLost( NpScene* Scene, PxU32 PairID );
void NpWheelPairsForget( NpScene* Scene, NpShape* Shape );

#endif
