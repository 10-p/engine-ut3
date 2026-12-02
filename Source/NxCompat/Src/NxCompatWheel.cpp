/*=============================================================================
	NxCompatWheel.cpp: the wheel shape. PhysX 3.4 has no such shape; this is a wheel as PhysX 2 describes it,
	stepped by the layer before every step of the scene.

	The shape's place is the top of the suspension. A ray goes down its y axis for the suspension travel plus the
	radius. Where it hits, the suspension spring pushes the body up, and the tire gives a force along the wheel
	(its z axis turned by the steer angle about y) and one across it (x). The suspension and the tire are rows of
	a solver run here as PhysX 2.7 runs it, pass by pass over all the wheels (measured on the 2.7.3 library,
	tools/dev/physcall and its probes; docs/porting/analysis/physx-layer.md has the laws).
	The wheel's spin is the ground's speed plus what the motor adds and less what the brake takes in the step.
	The rows act against the body the wheel first stood on for as long as the two bodies' bounds meet (the stop
	against what the ray meets), each body moved as the pair's dominance lets it (NpWheelShape::Owner), at the
	point the ray found taken in the frame of what it met. The step after the ray last met something, its rows are
	made once more from that contact as it was.
=============================================================================*/

#include "NxCompatInternal.h"

static PxVec3 NpStepGain( NpActor* Actor, const PxVec3& Point, PxReal Dt );
static void NpResponseVectors( PxRigidDynamic* Body, const PxVec3& Point, const PxVec3& Dir, PxVec3& OutLin, PxVec3& OutAng );

NpWheelShape::NpWheelShape( NpActor* InActor, const NxWheelShapeDesc& InDesc )
:	NpShape( InActor, NX_SHAPE_WHEEL ), Desc(InDesc), Reach(0), AxleSpeed(0.0f), bContact(false), ContactShape(0), bRow(false), bAtStop(false), bLastHit(false), bLingering(false), LastShape(0), LastDistance(0.0f), LastLoad(0.0f), LastAxleSpeed(0.0f), LastTravel(0.0f), bStop(false), StopWanted(0.0f), StopMass(0.0f), StopImpulse(0.0f), Owner(0), bOwnerMet(false), RowShape(0), RowImpulse(0.0f), RowLoad(0.0f), RowPasses(0), bTire(false), bTireSlides(false), bTireLocked(false), bTireClamped(false), TireOffset(0.0f), TirePlaceShape(0), LastOffset(0.0f), bLastSlides(false)
{
	userData = InDesc.userData;
	Group = InDesc.group;
	Flags = InDesc.shapeFlags;
	Mask = InDesc.groupsMask;
	Material = InDesc.materialIndex;
	Name = InDesc.name;
	LocalPose = InDesc.localPose;
	memset( &Contact, 0, sizeof(Contact) );
	RowSide = StopSide = FSide();
}

void NpWheelShape::MakeSide( FSide& Out, NpActor* Other, const PxVec3& InPoint, const PxTransform* Turn, NxReal Dt )
{
	Out.bTurned = Turn != 0;
	Out.Turn = Turn ? Turn->q : PxQuat(PxIdentity);
	Out.Point = Turn ? Turn->transform( InPoint ) : InPoint;
	const PxVec3 Point = Out.Point;
	// The two bodies' dominance decides which of them a row moves, as for a contact: a hoverboard's wheels on a
	// vehicle push the board and never the vehicle, and a wheel's body over the other's group is not held up by it
	// while it pushes the other away (physcall ride, wheelrow).
	Out.Actor = Other;
	Out.bWheelYields = true;
	bool bOtherYields = Other->CanMove();
	if( Other->Dyn )
	{
		const PxDominanceGroupPair Dominance = Actor->Scene->Px->getDominanceGroupPair( Actor->Px->getDominanceGroup(), Other->Px->getDominanceGroup() );
		Out.bWheelYields = Dominance.dominance0 != 0;
		bOtherYields = bOtherYields && Dominance.dominance1 != 0;
	}
	Out.Push = bOtherYields ? Other->Dyn : 0;
	Out.PushActor = bOtherYields ? Other : 0;
	Out.Vel = Other->Dyn ? Out.FromOther( PxRigidBodyExt::getVelocityAtPos( *Other->Dyn, Point ) ) : PxVec3(0.0f);
	Out.Arm = Other->Dyn ? Point - (Other->Dyn->getGlobalPose() * Other->Dyn->getCMassLocalPose()).p : PxVec3(0.0f);
	if( Out.PushActor )
	{
		// (the rows of the passes see what they gave it so far, as they see it of the wheel's body; what it touches is
		// solved beside them from the next step on)
		Out.PushActor->WheelLinVel = Out.PushActor->WheelAngVel = PxVec3(0.0f);
		if( !Out.PushActor->bWheelNear )
		{
			Out.PushActor->bWheelNear = true;
			Actor->Scene->WheelNear.push_back( Out.PushActor );
		}
	}
	// (one with rows of its own in the passes is seen as they move it, and with what gravity adds in the step; one
	// without is taken as it moves now)
	Out.Seen = (Other->CanMove() && (Out.PushActor || Other->Wheels.size())) ? Other : 0;
	Out.Gain = Out.Seen ? Out.FromOther( NpStepGain( Out.Seen, Point, Dt ) ) : PxVec3(0.0f);
}

void NpWheelShape::UpdateReach()
{
	if( !Actor->Px )
	{
		return;
	}
	const PxReal Radius = PxMax( Desc.radius, 1.0e-3f ), Half = PxMax( 0.5f * Desc.suspensionTravel, 1.0e-4f );
	const PxCapsuleGeometry Geometry( Radius, Half );
	if( !Reach )
	{
		PxMaterial* Default = Actor->Scene->PxMaterialOf(0);
		Reach = PxRigidActorExt::createExclusiveShape( *Actor->Px, Geometry, &Default, 1, PxShapeFlag::eSIMULATION_SHAPE );
		if( !Reach )
		{
			return;
		}
		Reach->userData = this;
		Reach->setContactOffset( 0.001f );
		Reach->setRestOffset( 0.0f );
	}
	else
	{
		Reach->setGeometry( Geometry );
	}
	// (from the wheel's place down its suspension by the travel: a capsule's axis is x)
	Reach->setLocalPose( N2P(LocalPose) * PxTransform( PxVec3( 0.0f, -Half, 0.0f ), CapsuleTurn() ) );
}

/** The wheel's ray: what the wheel's own filter settings let it stand on, never its own actor. */
class FNpWheelRayFilter : public PxQueryFilterCallback
{
public:
	const NpWheelShape* Wheel;

	virtual PxQueryHitType::Enum preFilter( const PxFilterData& FilterData, const PxShape* Shape, const PxRigidActor* Actor, PxHitFlags& QueryFlags )
	{
		const NpShape* S = (const NpShape*)Shape->userData;
		if( !S || S->Actor == Wheel->Actor || (S->Flags & (NX_SF_DISABLE_COLLISION | NX_SF_DISABLE_RAYCASTING)) )
		{
			return PxQueryHitType::eNONE;
		}
		if( (S->Actor->ActorFlags | Wheel->Actor->ActorFlags) & NX_AF_DISABLE_COLLISION )
		{
			return PxQueryHitType::eNONE;
		}
		const NpScene* Scene = Wheel->Actor->Scene;
		if( !Scene->GroupCollision[S->Group & 31][Wheel->Group & 31] || !Scene->MasksCollide( Wheel->Mask, S->Mask ) )
		{
			return PxQueryHitType::eNONE;
		}
		if( Scene->PairFlags( S->Actor, Wheel->Actor ) & NX_IGNORE_PAIR )
		{
			return PxQueryHitType::eNONE;
		}
		return PxQueryHitType::eBLOCK;
	}
	virtual PxQueryHitType::Enum postFilter( const PxFilterData& FilterData, const PxQueryHit& Hit )
	{
		// A ray that starts inside a box, a hull, a sphere or a capsule does not meet it on PhysX 2.7 and goes on
		// to what lies below; PhysX 3.4 answers with that shape at no distance.
		return static_cast<const PxRaycastHit&>(Hit).distance > 0.0f ? PxQueryHitType::eBLOCK : PxQueryHitType::eNONE;
	}
};

/** What a tire's stiffness factor, value and load make of the row's give: PhysX 2.7's number, in its units. */
static const PxReal NpTireGive = 6.5545e-8f;

/** The share of a holding tire's offset a pass asks back, as for every row of PhysX 2.7's solver. */
static const PxReal NpTireBias = 0.7f;

/** The body's velocity at a point, with what the wheels stepped before this one have already changed of it. */
static PxVec3 NpVelocityAt( NpActor* Actor, const PxVec3& Point )
{
	PxRigidDynamic* Body = Actor->Dyn;
	const PxVec3 Com = Body->getGlobalPose().transform( Body->getCMassLocalPose().p );
	return Body->getLinearVelocity() + Actor->WheelLinVel + (Body->getAngularVelocity() + Actor->WheelAngVel).cross( Point - Com );
}

/**
 * What gravity and the forces given for the frame add to the body's velocity at a point in a step: the solver of
 * PhysX 2.7 sees its rows with that already in the velocities.
 */
static PxVec3 NpStepGain( NpActor* Actor, const PxVec3& Point, PxReal Dt )
{
	PxRigidDynamic* Body = Actor->Dyn;
	PxVec3 Lin = (Actor->BodyFlags & NX_BF_DISABLE_GRAVITY) ? PxVec3(0.0f) : Actor->Scene->Px->getGravity();
	if( !Actor->bHasFrameForces )
	{
		return Lin * Dt;
	}
	Lin += Actor->FrameAccel + Actor->FrameForce * Body->getInvMass();
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxVec3 Local = ComPose.q.rotateInv( Actor->FrameTorque );
	const PxVec3 Ang = Actor->FrameAngAccel + ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) );
	return (Lin + Ang.cross( Point - ComPose.p )) * Dt;
}

/** An impulse on the body at a point: given to PhysX for the coming step, and counted for the wheels still to step. */
static void NpWheelImpulse( NpActor* Actor, const PxVec3& Impulse, const PxVec3& Point )
{
	PxRigidDynamic* Body = Actor->Dyn;
	// (not a reason to stay awake: a body at rest on its wheels falls asleep, as on PhysX 2.7)
	PxRigidBodyExt::addForceAtPos( *Body, Impulse, Point, PxForceMode::eIMPULSE, false );
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxVec3 Local = ComPose.q.rotateInv( (Point - ComPose.p).cross(Impulse) );
	Actor->WheelLinVel += Impulse * Body->getInvMass();
	Actor->WheelAngVel += ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) );
}

/**
 * What a tire function gives at a slip, as PhysX 2.7 does: up to the extremum v (t + t^2 - t^3) with t the slip
 * over the extremum's, then the smooth step down to the asymptote's value, which it keeps.
 */
static PxReal NpTireValue( const NxTireFunctionDesc& Function, PxReal Slip )
{
	Slip = ::fabsf(Slip);
	if( Slip < Function.extremumSlip )
	{
		const PxReal t = Slip / Function.extremumSlip;
		return Function.extremumValue * (t + t * t - t * t * t);
	}
	return ::fabsf( Function.hermiteEval(Slip) );
}

/** The mass a push along Dir at Point meets. */
static PxReal NpEffectiveMass( PxRigidDynamic* Body, const PxVec3& Point, const PxVec3& Dir )
{
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 r = Point - ComPose.p;
	const PxVec3 rxd = ComPose.q.rotateInv( r.cross(Dir) );
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxReal Denominator = Body->getInvMass() + rxd.x * rxd.x * InvI.x + rxd.y * rxd.y * InvI.y + rxd.z * rxd.z * InvI.z;
	return Denominator > 1.0e-12f ? 1.0f / Denominator : 0.0f;
}

/** What a push along Dir at a hull contact changes of the other body's velocity there (0 where the contact does not move it). */
static PxReal NpOtherResponse( const NpActor::FHullContact& Row, const PxVec3& Dir )
{
	const PxVec3 rxd = Row.OtherArm.cross(Dir);
	return Row.OtherInvMass > 0.0f ? Row.OtherInvMass + rxd.dot( Row.OtherInvInertia * rxd ) : 0.0f;
}

/** A push on the body that only its wheels' rows see: PhysX 3.4 gives the push itself in its step. */
static void NpSeenImpulse( NpActor* Actor, const PxVec3& Impulse, const PxVec3& Point )
{
	PxRigidDynamic* Body = Actor->Dyn;
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxVec3 Local = ComPose.q.rotateInv( (Point - ComPose.p).cross(Impulse) );
	Actor->WheelLinVel += Impulse * Body->getInvMass();
	Actor->WheelAngVel += ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) );
}

/** A push on a body the wheel's rows move as the owner: given to PhysX for the coming step, and seen by the rows still to come. */
static void NpOtherImpulse( NpActor* Other, const PxVec3& Impulse, const PxVec3& Point )
{
	PxRigidBodyExt::addForceAtPos( *Other->Dyn, Impulse, Point, PxForceMode::eIMPULSE, true );
	NpSeenImpulse( Other, Impulse, Point );
}

/** A body's bounds as PhysX 2.7's pairs of bodies have them: its shapes' bounds, a wheel's being its ray down the travel and the radius. */
static PxBounds3 NpPairBounds( NpActor* Actor )
{
	PxBounds3 Bounds = PxBounds3::empty();
	const PxTransform Pose = Actor->Px->getGlobalPose();
	for( size_t i=0; i<Actor->Shapes.size(); i++ )
	{
		const NpShape* Shape = (const NpShape*)Actor->Shapes[i];
		if( Shape->Type == NX_SHAPE_WHEEL )
		{
			const NpWheelShape* Wheel = (const NpWheelShape*)Shape;
			const PxTransform WheelPose = Pose * N2P(Wheel->LocalPose);
			Bounds.include( WheelPose.p );
			Bounds.include( WheelPose.p - WheelPose.q.getBasisVector1() * (Wheel->Desc.suspensionTravel + Wheel->Desc.radius) );
		}
		else if( Shape->Px )
		{
			Bounds.include( PxShapeExt::getWorldBounds( *Shape->Px, *Actor->Px, 1.0f ) );
		}
	}
	return Bounds;
}

/** Every movable body whose shapes' bounds meet a box, marked near a wheel: the bounds alone decide, as for PhysX 2.7's pairs. */
class FNpNearFilter : public PxQueryFilterCallback
{
public:
	NpActor* Wheeled;
	virtual PxQueryHitType::Enum preFilter( const PxFilterData& FilterData, const PxShape* Shape, const PxRigidActor* PxActor, PxHitFlags& QueryFlags )
	{
		const NpShape* S = (const NpShape*)Shape->userData;
		NpActor* Other = S ? S->Actor : 0;
		if( Other && Other != Wheeled && Other->CanMove() && !Other->bWheelNear )
		{
			Other->bWheelNear = true;
			Wheeled->Scene->WheelNear.push_back( Other );
		}
		return PxQueryHitType::eNONE;
	}
	virtual PxQueryHitType::Enum postFilter( const PxFilterData& FilterData, const PxQueryHit& Hit )
	{
		return PxQueryHitType::eNONE;
	}
};

void NpMarkNearWheels( NpActor* Wheeled )
{
	const PxBounds3 Bounds = NpPairBounds( Wheeled );
	if( Bounds.isEmpty() )
	{
		return;
	}
	FNpNearFilter Filter;
	Filter.Wheeled = Wheeled;
	PxQueryFilterData Data;
	Data.flags = PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER;
	PxOverlapBuffer Buffer;
	Wheeled->Scene->Px->overlap( PxBoxGeometry( Bounds.getExtents() + PxVec3( 1.0e-3f ) ), PxTransform( Bounds.getCenter() ), Buffer, Data, &Filter );
}

/** Whether a contact of the hull comes before another: patch by patch, and in a patch by where it is on the shape (x, then y, then z). */
static bool NpHullBefore( const NpActor::FHullContact& A, const NpActor::FHullContact& B )
{
	if( A.Patch != B.Patch )
	{
		return A.Patch < B.Patch;
	}
	for( int Axis=0; Axis<3; Axis++ )
	{
		const int a = (int)::floorf( A.ShapeLocal[Axis] * 100.0f + 0.5f ), b = (int)::floorf( B.ShapeLocal[Axis] * 100.0f + 0.5f );
		if( a != b )
		{
			return a < b;
		}
	}
	return false;
}

/**
 * The rows of what the body's hull touched in the last step, for this step's passes. PhysX 2.7 solves a body's
 * contacts and its wheels together; PhysX 3.4 knows nothing of the wheels, so their rows are run here with the
 * hull's contacts beside them, as rows that hold and rub but give nothing: what they would give, PhysX 3.4 gives.
 * Both libraries take a patch's points in the order they stand on the shape (physcall skid: which wheel of a pair
 * carries more depends on it), and rub at no more than two points of a patch, at each with the friction times
 * all that the patch is held with (physcall rub: a face slows twice as fast as a ball).
 */
void NpHullRowsSetup( NpActor* Actor, NxReal Dt )
{
	Actor->HullRows.clear();
	Actor->NumHullPatches = 0;
	if( !Actor->CanMove() || Dt <= 0.0f || Actor->Dyn->isSleeping() )
	{
		Actor->HullContacts.clear();
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const PxTransform Pose = Body->getGlobalPose();
	std::stable_sort( Actor->HullContacts.begin(), Actor->HullContacts.end(), NpHullBefore );
	for( size_t i=0; i<Actor->HullContacts.size(); i++ )
	{
		NpActor::FHullContact Row = Actor->HullContacts[i];
		// (a contact between two bodies that both have rows in the passes is one row, as in PhysX 2.7's solver: the
		// body with wheels solves it for both, of two alike the one made first, and each sees what it gives the other)
		Row.OtherSeen = (Row.Other && (Row.Other->Wheels.size() || Row.Other->bWheelNear)) ? Row.Other : 0;
		if( Row.OtherSeen )
		{
			const bool bWheels = Actor->Wheels.size() != 0, bOtherWheels = Row.OtherSeen->Wheels.size() != 0;
			if( (bOtherWheels && !bWheels) || (bOtherWheels == bWheels && Row.OtherSeen->Serial < Actor->Serial) )
			{
				continue;
			}
		}
		Row.Point = Pose.transform( Row.Local );
		Row.Arm = Row.Point - (Pose * Body->getCMassLocalPose()).p;
		Row.OtherGain = Row.OtherSeen ? NpStepGain( Row.OtherSeen, Row.Point, Dt ) : PxVec3(0.0f);
		if( Row.OtherSeen )
		{
			// (the other body's velocity now, not as it was when the contact was made)
			Row.OtherVel = PxRigidBodyExt::getVelocityAtPos( *Row.OtherSeen->Dyn, Row.Point );
			Row.OtherArm = Row.Point - (Row.OtherSeen->Dyn->getGlobalPose() * Row.OtherSeen->Dyn->getCMassLocalPose()).p;
		}
		const PxReal Mass = NpEffectiveMass( Body, Row.Point, Row.Normal );
		if( Mass <= 0.0f )
		{
			continue;
		}
		// (a push here moves both bodies where the other yields: PhysX 2.7 solves the two in the same rows)
		Row.OtherResponse = NpOtherResponse( Row, Row.Normal );
		Row.Response = 1.0f / Mass + Row.OtherResponse;
		// (held from where the shapes touch: 0.8 of the rest of the way to the resting depth a step)
		Row.Allowed = Row.Gap > 0.0f ? -0.8f * Row.Gap / Dt : 0.0f;
		const PxVec3 Gain = NpStepGain( Actor, Row.Point, Dt ) - Row.OtherGain;
		Row.Gravity = Gain.dot( Row.Normal );
		Row.Impulse = 0.0f;
		// (two directions along the surface, for the rubbing)
		const PxVec3 Any = ::fabsf(Row.Normal.x) < 0.7f ? PxVec3( 1.0f, 0.0f, 0.0f ) : PxVec3( 0.0f, 1.0f, 0.0f );
		Row.Along[0] = Row.Normal.cross(Any).getNormalized();
		Row.Along[1] = Row.Normal.cross(Row.Along[0]);
		for( int t=0; t<2; t++ )
		{
			const PxReal AlongMass = NpEffectiveMass( Body, Row.Point, Row.Along[t] );
			Row.OtherAlongResponse[t] = NpOtherResponse( Row, Row.Along[t] );
			Row.AlongResponse[t] = AlongMass > 0.0f ? 1.0f / AlongMass + Row.OtherAlongResponse[t] : 0.0f;
			Row.AlongGravity[t] = Gain.dot( Row.Along[t] );
			Row.AlongImpulse[t] = 0.0f;
			NpResponseVectors( Body, Row.Point, Row.Along[t], Row.AlongLin[t], Row.AlongAng[t] );
		}
		Actor->HullRows.push_back( Row );
	}
	Actor->HullContacts.clear();
	// (where each patch rubs: at its two points furthest apart)
	std::vector<NpActor::FHullContact>& Rows = Actor->HullRows;
	for( size_t First=0; First<Rows.size(); )
	{
		size_t End = First + 1;
		while( End < Rows.size() && Rows[End].Patch == Rows[First].Patch )
		{
			End++;
		}
		size_t A = First, B = First;
		PxReal Furthest = -1.0f;
		for( size_t i=First; i<End; i++ )
		{
			for( size_t j=i+1; j<End; j++ )
			{
				const PxReal Apart = (Rows[i].Point - Rows[j].Point).magnitudeSquared();
				if( Apart > Furthest )
				{
					Furthest = Apart;
					A = i;
					B = j;
				}
			}
		}
		Rows[A].bAnchor = Rows[B].bAnchor = true;
		First = End;
	}
}

/** One pass over them, patch by patch: what holds the two apart at each point, then the rubbing. */
void NpHullRowsPass( NpActor* Actor, bool bHold, bool bRub )
{
	std::vector<NpActor::FHullContact>& Rows = Actor->HullRows;
	for( size_t First=0; First<Rows.size(); )
	{
		size_t End = First + 1;
		while( End < Rows.size() && Rows[End].Patch == Rows[First].Patch )
		{
			End++;
		}
		PxReal Held = 0.0f;
		for( size_t i=First; i<End; i++ )
		{
			NpActor::FHullContact& Row = Rows[i];
			if( !bHold )
			{
				Held += Row.Impulse;
				continue;
			}
			// (the other body moves away by what the row gave it so far: seen as it moves where its rows are in the
			// passes too, else counted here)
			const PxReal Speed = Row.OtherSeen ? (NpVelocityAt( Actor, Row.Point ) - NpVelocityAt( Row.OtherSeen, Row.Point )).dot( Row.Normal ) + Row.Gravity
				: (NpVelocityAt( Actor, Row.Point ) - Row.OtherVel).dot( Row.Normal ) + Row.Gravity + Row.Impulse * Row.OtherResponse;
			PxReal Impulse = (Row.Allowed - Speed) / Row.Response;
			if( Row.Impulse + Impulse < 0.0f )
			{
				Impulse = -Row.Impulse;
			}
			if( Impulse != 0.0f )
			{
				Row.Impulse += Impulse;
				NpSeenImpulse( Actor, Row.Normal * Impulse, Row.Point );
				if( Row.OtherSeen )
				{
					NpSeenImpulse( Row.OtherSeen, Row.Normal * -Impulse, Row.Point );
				}
			}
			Held += Row.Impulse;
		}
		for( size_t i=First; i<End; i++ )
		{
			NpActor::FHullContact& Row = Rows[i];
			for( int t=0; t<2 && bRub && Row.bAnchor && Row.Friction > 0.0f; t++ )
			{
				if( Row.AlongResponse[t] <= 0.0f )
				{
					continue;
				}
				const PxReal Slide = Row.OtherSeen ? (NpVelocityAt( Actor, Row.Point ) - NpVelocityAt( Row.OtherSeen, Row.Point )).dot( Row.Along[t] ) + Row.AlongGravity[t]
					: (NpVelocityAt( Actor, Row.Point ) - Row.OtherVel).dot( Row.Along[t] ) + Row.AlongGravity[t] + Row.AlongImpulse[t] * Row.OtherAlongResponse[t];
				const PxReal Most = Row.Friction * Held;
				const PxReal Wanted = PxClamp( Row.AlongImpulse[t] - Slide / Row.AlongResponse[t], -Most, Most );
				const PxReal Rub = Wanted - Row.AlongImpulse[t];
				if( Rub != 0.0f )
				{
					Row.AlongImpulse[t] = Wanted;
					NpSeenImpulse( Actor, Row.Along[t] * Rub, Row.Point );
					if( Row.OtherSeen )
					{
						NpSeenImpulse( Row.OtherSeen, Row.Along[t] * -Rub, Row.Point );
					}
				}
			}
		}
		First = End;
	}
}

/** A push straight into a body's velocities, after the scene's step. */
static void NpPostImpulse( PxRigidDynamic* Body, const PxVec3& Impulse, const PxVec3& Point, bool bWake );

/** What a unit push along Dir at Point changes of a body's velocities, as the body stands now. */
static void NpResponseVectors( PxRigidDynamic* Body, const PxVec3& Point, const PxVec3& Dir, PxVec3& OutLin, PxVec3& OutAng )
{
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxVec3 Local = ComPose.q.rotateInv( (Point - ComPose.p).cross( Dir ) );
	OutLin = Dir * Body->getInvMass();
	OutAng = ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) );
}

/** A push after the scene's step along a row's fixed response vectors (the row's directions and arms do not turn with the bodies in the step). */
static void NpPostPush( PxRigidDynamic* Body, const PxVec3& Lin, const PxVec3& Ang, PxReal Impulse, bool bWake )
{
	Body->setLinearVelocity( Body->getLinearVelocity() + Lin * Impulse, bWake );
	Body->setAngularVelocity( Body->getAngularVelocity() + Ang * Impulse, bWake );
}

/**
 * The rubbing of the hull's patches once more after the positions have moved, as every row of PhysX 2.7's solver
 * has a pass then: what the tires' pass after the step drives is held by the patches' friction, within what is left
 * of each one's limit (physcall skid: a body on soft tires and its belly crept on the tires' pass alone).
 */
void NpHullRowsPostRub( NpActor* Actor )
{
	std::vector<NpActor::FHullContact>& Rows = Actor->HullRows;
	if( Rows.empty() || !Actor->CanMove() || Actor->Dyn->isSleeping() )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const PxVec3 Com = (Body->getGlobalPose() * Body->getCMassLocalPose()).p;
	for( size_t First=0; First<Rows.size(); )
	{
		size_t End = First + 1;
		while( End < Rows.size() && Rows[End].Patch == Rows[First].Patch )
		{
			End++;
		}
		PxReal Held = 0.0f;
		for( size_t i=First; i<End; i++ )
		{
			Held += Rows[i].Impulse;
		}
		for( size_t i=First; i<End; i++ )
		{
			NpActor::FHullContact& Row = Rows[i];
			if( !Row.bAnchor || Row.Friction <= 0.0f || Row.OtherSeen )
			{
				continue;
			}
			const PxVec3 Point = Com + Row.Arm;
			for( int t=0; t<2; t++ )
			{
				if( Row.AlongResponse[t] <= 0.0f )
				{
					continue;
				}
				const PxReal Slide = (PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - Row.OtherVel).dot( Row.Along[t] );
				const PxReal Most = Row.Friction * Held;
				const PxReal Wanted = PxClamp( Row.AlongImpulse[t] - Slide / Row.AlongResponse[t], -Most, Most );
				const PxReal Rub = Wanted - Row.AlongImpulse[t];
				if( Rub != 0.0f )
				{
					Row.AlongImpulse[t] = Wanted;
					NpPostPush( Body, Row.AlongLin[t], Row.AlongAng[t], Rub, false );
				}
			}
		}
		First = End;
	}
}

void NpWheelShape::Step( NxReal Dt )
{
	// (a sleeping body's wheel reports what it stood on when it fell asleep, as PhysX 2.7 does)
	if( !Actor->CanMove() || !Actor->Dyn->isSleeping() )
	{
		bContact = false;
		ContactShape = 0;
	}
	bRow = false;
	bTire = false;
	bTireClamped = false;
	RowImpulse = 0.0f;
	// (the tire works with the load the suspension gave in the step before, and so does the report)
	const PxReal Load = RowLoad;
	RowLoad = 0.0f;
	if( !Actor->CanMove() || Dt <= 0.0f )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const NxReal InvWheelMass = Desc.inverseWheelMass > 0.0f ? Desc.inverseWheelMass : 1.0f;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;

	// What the motor and the brake change of the wheel's spin in this step. A wheel in the air keeps its spin
	// and takes them; a wheel on the ground turns with the ground (below).
	MotorGain = Desc.motorTorque * InvWheelMass * Dt;
	Braking = ::fabsf(Desc.brakeTorque) * InvWheelMass * Dt;
	if( !bSpeedOverride )
	{
		AxleSpeed += MotorGain;
		if( ::fabsf(AxleSpeed) <= Braking )
		{
			AxleSpeed = 0.0f;
		}
		else
		{
			AxleSpeed -= AxleSpeed > 0.0f ? Braking : -Braking;
		}
	}

	if( (Flags & NX_SF_DISABLE_COLLISION) || Body->isSleeping() )
	{
		// (a body that wakes has a step without a load on its tires, as in PhysX 2.7)
		if( !Body->isSleeping() )
		{
			TirePlaceShape = 0;
			Owner = 0;
		}
		return;
	}

	const PxTransform Pose = Body->getGlobalPose() * N2P(LocalPose);
	const PxVec3 Up = Pose.q.getBasisVector1();
	const PxReal Radius = Desc.radius;
	const PxReal Travel = Desc.suspensionTravel;

	FNpWheelRayFilter Filter;
	Filter.Wheel = this;
	PxQueryFilterData FilterData;
	FilterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER | PxQueryFlag::ePOSTFILTER;
	PxRaycastBuffer Buffer;
	// (the ray starts a hair above the wheel's top: a wheel whose top lies exactly in a surface stands on it, as on
	// PhysX 2.7, and is not counted as inside the thing; physcall ledge.high.soft, where the body's resting height
	// puts the wheels' tops at the ledge's height to the last digit and one front wheel was in and one out)
	const PxReal Hair = 0.001f;
	const bool bHit = Actor->Scene->Px->raycast( Pose.p + Up * Hair, -Up, Travel + Radius + Hair, Buffer, PxHitFlag::ePOSITION | PxHitFlag::eNORMAL | PxHitFlag::eDISTANCE, FilterData, &Filter ) && Buffer.hasBlock;
	NpShape* HitShape = bHit ? (NpShape*)Buffer.block.shape->userData : 0;
	NpActor* HitActor = HitShape ? HitShape->Actor : 0;
	// (the wheel under or inside the thing has nothing to stand on)
	if( !HitShape || Buffer.block.normal.dot(Up) <= 0.0f )
	{
		const bool bLinger = bLastHit && LastShape;
		bLastHit = false;
		if( bLinger )
		{
			// The step after the ray last met something its rows are made again from that contact as it was, on
			// PhysX 2.7.3: the point and the normal where they were on the wheel's body (it has moved and turned with
			// it since), the spring's error, the tire's load, values, rim, offset and whether it slid; nothing is
			// reported (probes/wheel-edge, wheel-ball; physcall ride, steep.slope30.come)
			const PxTransform Now = Body->getGlobalPose();
			bLingering = true;
			NpActor* LastActor = LastShape->Actor;
			if( !Owner )
			{
				// (the actor the rows belonged to was released: the contact is the met actor's alone)
				Owner = LastActor;
				LastOwnerPose = LastHitPose;
				LastTurn = PxTransform(PxIdentity);
			}
			// (the other body takes its side of the contact where it was on that body: it has moved and turned with it)
			const PxTransform WheelMoved = Now * LastBodyPose.getInverse();
			const PxTransform OwnerTurn = (Owner->Px->getGlobalPose() * LastOwnerPose.getInverse()) * LastTurn * WheelMoved.getInverse();
			const PxTransform HitTurn = (LastActor->Px->getGlobalPose() * LastHitPose.getInverse()) * WheelMoved.getInverse();
			Rows( Dt, LastLoad, Now.transform( LastPoint ), Now.rotate( LastNormal ), LastDistance, LastShape, LastActor, &OwnerTurn, &HitTurn );
			bLingering = false;
			Owner = 0;
			return;
		}
		TirePlaceShape = 0;
		Owner = 0;
		return;
	}
	Buffer.block.distance = PxMax( Buffer.block.distance - Hair, 0.0f );
	const PxVec3 Point = Buffer.block.position;
	PxVec3 Normal = Buffer.block.normal;
	{
		const PxTransform Frame = Body->getGlobalPose();
		LastBodyPose = Frame;
		bLastHit = true;
		LastShape = HitShape;
		LastPoint = Frame.transformInv( Point );
		LastNormal = Frame.rotateInv( Normal );
		LastDistance = Buffer.block.distance;
		LastLoad = Load;
		LastTravel = Desc.suspensionTravel;
		LastSuspension = Desc.suspension;
	}
	// The owner (see its declaration): another actor's shape under the wheel acts as the owner's while the two
	// bodies' bounds meet, or met at the start of the step before; a step without anything under the wheel ends it.
	if( Owner && Owner != HitActor )
	{
		const bool bMeet = NpPairBounds( Actor ).intersects( NpPairBounds( Owner ) );
		if( !bMeet && !bOwnerMet )
		{
			Owner = 0;
		}
		bOwnerMet = bMeet;
	}
	if( !Owner || Owner == HitActor )
	{
		Owner = HitActor;
		bOwnerMet = true;
	}
	Rows( Dt, Load, Point, Normal, Buffer.block.distance, HitShape, HitActor, 0, 0 );
}

void NpWheelShape::Rows( NxReal Dt, PxReal Load, const PxVec3& Point, const PxVec3& Normal, PxReal Distance, NpShape* HitShape, NpActor* HitActor,
	const PxTransform* OwnerTurn, const PxTransform* HitTurn )
{
	PxRigidDynamic* Body = Actor->Dyn;
	const PxTransform Pose = Body->getGlobalPose() * N2P(LocalPose);
	const PxVec3 Up = Pose.q.getBasisVector1();
	const PxQuat Steer( Desc.steerAngle, PxVec3( 0.0f, 1.0f, 0.0f ) );
	const PxVec3 Across = Pose.q.rotate( Steer.rotate( PxVec3( 1.0f, 0.0f, 0.0f ) ) );
	const PxVec3 Along = Pose.q.rotate( Steer.rotate( PxVec3( 0.0f, 0.0f, 1.0f ) ) );
	const PxReal Radius = Desc.radius;
	// (a contact made once more keeps the suspension it had: a travel shortened since does not end its push)
	const PxReal Travel = bLingering ? LastTravel : Desc.suspensionTravel;
	const NxSpringDesc& Suspension = bLingering ? LastSuspension : Desc.suspension;
	// Suspension: a row of the solver as PhysX 2.7 runs it (measured on the 2.7.3 library, tools/dev/physcall).
	// The spring's error is how far the ground is inside the ray's length less the skin widths of the wheel and of
	// what it stands on, plus the target value as a length. With s = h*spring + damper, a = h*K*s and q = 1/(1+a),
	// each solver iteration takes the row's velocity the share (1-q) of the way to 0.7 of the error per step,
	// weighted h*spring/s; the row only pushes. So the force grows with the body's iteration count, and what it
	// is at rest is the body's weight whatever the numbers. It acts along the suspension when the wheel's flag
	// asks for its axis, else along the ground's normal.
	if( OwnerTurn )
	{
		MakeSide( RowSide, Owner, Point, OwnerTurn, Dt );
		MakeSide( StopSide, HitActor, Point, HitTurn, Dt );
		LastTurn = PxTransform(PxIdentity);
	}
	else if( HitActor == Owner )
	{
		MakeSide( RowSide, Owner, Point, 0, Dt );
		StopSide = RowSide;
		LastTurn = PxTransform(PxIdentity);
	}
	else
	{
		// (the point and the normal as the ray found them on what it met, put in the owner's frame)
		const PxTransform Turn = Owner->Px->getGlobalPose() * HitActor->Px->getGlobalPose().getInverse();
		MakeSide( RowSide, Owner, Point, &Turn, Dt );
		MakeSide( StopSide, HitActor, Point, 0, Dt );
		LastTurn = Turn;
	}
	LastOwnerPose = Owner->Px->getGlobalPose();
	LastHitPose = HitActor->Px->getGlobalPose();
	RowShape = HitShape;
	RowPoint = Point;
	RowArm = Point - (Body->getGlobalPose() * Body->getCMassLocalPose()).p;
	RowNormal = Normal;
	RowAlong = Along;
	RowAcross = Across;
	RowDistance = Distance;
	RowDir = (Desc.wheelFlags & NX_WF_WHEEL_AXIS_CONTACT_NORMAL) ? Up : Normal;
	const PxReal Mass = NpEffectiveMass( Body, Point, RowDir );
	NpResponseVectors( Body, Point, RowDir, RowLin, RowAng );
	RowOtherLin = RowOtherAng = PxVec3(0.0f);
	if( RowSide.Push )
	{
		NpResponseVectors( RowSide.Push, RowSide.Point, RowSide.ToOther(RowDir), RowOtherLin, RowOtherAng );
	}
	RowResponse = (RowSide.bWheelYields && Mass > 0.0f ? 1.0f / Mass : 0.0f) + (RowSide.Push ? 1.0f / PxMax( NpEffectiveMass( RowSide.Push, RowSide.Point, RowSide.ToOther(RowDir) ), 1.0e-6f ) : 0.0f);
	const PxReal StopResponse = (StopSide.bWheelYields && Mass > 0.0f ? 1.0f / Mass : 0.0f) + (StopSide.Push ? 1.0f / PxMax( NpEffectiveMass( StopSide.Push, Point, RowDir ), 1.0e-6f ) : 0.0f);
	const PxReal DefaultSkin = GNp.Params[NX_SKIN_WIDTH];
	const PxReal Skins = (SkinWidth >= 0.0f ? SkinWidth : DefaultSkin) + (HitShape->SkinWidth >= 0.0f ? HitShape->SkinWidth : DefaultSkin);
	RowSkins = Skins;
	// (a spring is pushed in no further than its travel: past that the stop works, in Finish)
	const PxReal Error = Travel + Radius - Skins + Suspension.targetValue - PxMax( Distance, Radius );
	const PxReal Spring = PxMax( Suspension.spring, 0.0f );
	const PxReal S = Dt * Spring + PxMax( Suspension.damper, 0.0f );
	RowRelax = 0.0f;
	RowTarget = 0.0f;
	if( S > 0.0f && RowResponse > 0.0f )
	{
		RowRelax = 1.0f - 1.0f / (1.0f + Dt * RowResponse * S);
		RowTarget = 0.7f * (Dt * Spring / S) * Error / Dt;
	}
	PxU32 Pos, Vel;
	Body->getSolverIterationCounts( Pos, Vel );
	RowPasses = PxMax<PxU32>( Pos, 1 );
	// (the solver sees the step's gravity and forces in the velocities it starts from)
	TireGravity = NpStepGain( Actor, Point, Dt );
	RowGravity = (TireGravity - RowSide.Gain).dot( RowDir );
	bRow = true;
	// A suspension pushed in to its end is a stop, as PhysX 2.7 has it: a row of the passes like the others, after
	// the wheel's spring, that only pushes. Once the ground is nearer than the wheel's radius the approach is taken
	// up within the step, but for a share of what is left to the radius less the skin widths, where the body comes
	// to rest: 0.7 of it in the step that meets the stop, 0.3 in those after (physcall wheel.bottom). A wheel that
	// is past that point (the ground rose under it: a ledge) is sent back 0.7 of the way in the step: the row asks
	// for that speed, the other rows of the body see it, the body moves with it, and the pass after the positions
	// have moved takes it back (StopPostStep). A body down on its stops does not pitch under its tires' pull, and
	// the stops together carry what the springs do not (physcall heavy, ledge.high).
	{
		const PxReal Past = Desc.radius - RowSkins - RowDistance;
		bStop = RowDistance < Desc.radius;
		StopWanted = Past > 0.0f ? 0.7f * Past / Dt : Past / Dt * (bAtStop ? 0.3f : 0.7f);
		StopMass = StopResponse > 0.0f ? 1.0f / StopResponse : 0.0f;
		StopImpulse = 0.0f;
	}
	TireSetup( Dt, Load );
}

void NpWheelShape::SuspensionPass( PxU32 Pass )
{
	if( !bRow || Pass >= RowPasses || RowRelax <= 0.0f )
	{
		return;
	}
	const PxVec3 OtherVel = RowSide.Seen ? RowSide.FromOther( NpVelocityAt( RowSide.Seen, RowSide.Point ) ) : RowSide.Vel;
	const PxReal Velocity = (NpVelocityAt( Actor, RowPoint ) - OtherVel).dot( RowDir ) + RowGravity;
	PxReal Impulse = RowRelax * (RowTarget - Velocity) / RowResponse;
	if( RowImpulse + Impulse < 0.0f )
	{
		Impulse = -RowImpulse;
	}
	if( Impulse != 0.0f )
	{
		RowImpulse += Impulse;
		if( RowSide.bWheelYields )
		{
			NpWheelImpulse( Actor, RowDir * Impulse, RowPoint );
		}
		if( RowSide.PushActor )
		{
			NpOtherImpulse( RowSide.PushActor, RowSide.ToOther(RowDir) * -Impulse, RowSide.Point );
		}
	}
}

void NpWheelShape::StopPass()
{
	if( !bRow || !bStop )
	{
		return;
	}
	const PxVec3 OtherVel = StopSide.Seen ? NpVelocityAt( StopSide.Seen, RowPoint ) : StopSide.Vel;
	const PxReal Speed = (NpVelocityAt( Actor, RowPoint ) - OtherVel).dot( RowDir ) + (TireGravity - StopSide.Gain).dot( RowDir );
	PxReal Impulse = (StopWanted - Speed) * StopMass;
	if( StopImpulse + Impulse < 0.0f )
	{
		Impulse = -StopImpulse;
	}
	if( Impulse != 0.0f )
	{
		StopImpulse += Impulse;
		if( StopSide.bWheelYields )
		{
			NpWheelImpulse( Actor, RowDir * Impulse, RowPoint );
		}
		if( StopSide.PushActor )
		{
			NpOtherImpulse( StopSide.PushActor, RowDir * -Impulse, RowPoint );
		}
	}
}

/** A push straight into a body's velocities, after the scene's step. */
static void NpPostImpulse( PxRigidDynamic* Body, const PxVec3& Impulse, const PxVec3& Point, bool bWake )
{
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxVec3 Local = ComPose.q.rotateInv( (Point - ComPose.p).cross( Impulse ) );
	Body->setLinearVelocity( Body->getLinearVelocity() + Impulse * Body->getInvMass(), bWake );
	Body->setAngularVelocity( Body->getAngularVelocity() + ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) ), bWake );
}

void NpWheelShape::StopPostStep( NxReal Dt )
{
	// The stop's pass after the positions have moved: it ends the approach that is left and takes back of a parting
	// what its passes before gave, the speed it sent a wheel past its stop back with first of all (the row's sum
	// over the step never pulls). It moves the wheel's body alone: a body the stop came down on keeps what it was
	// given (physcall pair.car.debris: a car run onto a wreck's turret).
	if( !bRow || !bStop || !Actor->CanMove() || Actor->Dyn->isSleeping() )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	// (the point as far from each body's centre of mass as before the step: the bodies have moved in it)
	const PxVec3 Point = (Body->getGlobalPose() * Body->getCMassLocalPose()).p + RowArm;
	const PxVec3 OtherPoint = StopSide.Push ? (StopSide.Push->getGlobalPose() * StopSide.Push->getCMassLocalPose()).p + StopSide.Arm : RowPoint;
	const PxVec3 OtherVel = StopSide.Push ? PxRigidBodyExt::getVelocityAtPos( *StopSide.Push, OtherPoint ) : StopSide.Vel;
	const PxReal Velocity = (PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - OtherVel).dot( RowDir );
	PxReal Impulse = -Velocity * StopMass;
	if( StopImpulse + Impulse < 0.0f )
	{
		Impulse = -StopImpulse;
	}
	if( Impulse != 0.0f )
	{
		if( StopSide.bWheelYields )
		{
			NpPostPush( Body, RowLin, RowAng, Impulse, false );
		}
		StopImpulse += Impulse;
		RowLoad += Impulse / Dt;
	}
}

void NpWheelShape::PostStep( NxReal Dt )
{
	// The pass after the positions have moved has no share of the error in it: it damps the approach, and takes
	// back of a parting what the passes before it gave (the row's sum over the step never pulls).
	if( !bRow || RowRelax <= 0.0f || !Actor->CanMove() || Actor->Dyn->isSleeping() )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	// (the point as far from each body's centre of mass as before the step: the bodies have moved in it)
	const PxVec3 Point = (Body->getGlobalPose() * Body->getCMassLocalPose()).p + RowArm;
	const PxVec3 OtherPoint = RowSide.Push ? (RowSide.Push->getGlobalPose() * RowSide.Push->getCMassLocalPose()).p + RowSide.Arm : RowSide.Point;
	const PxVec3 OtherVel = RowSide.Push ? RowSide.FromOther( PxRigidBodyExt::getVelocityAtPos( *RowSide.Push, OtherPoint ) ) : RowSide.Vel;
	const PxReal Velocity = (PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - OtherVel).dot( RowDir );
	PxReal Impulse = -RowRelax * Velocity / RowResponse;
	if( RowImpulse + Impulse < 0.0f )
	{
		Impulse = -RowImpulse;
	}
	if( Impulse != 0.0f )
	{
		if( RowSide.bWheelYields )
		{
			NpPostPush( Body, RowLin, RowAng, Impulse, false );
		}
		if( RowSide.Push )
		{
			NpPostPush( RowSide.Push, RowOtherLin, RowOtherAng, -Impulse, true );
		}
		// (the load of the step is all the suspension gave in it, this pass too)
		RowImpulse += Impulse;
		RowLoad += Impulse / Dt;
	}
}

void NpWheelShape::Finish( NxReal Dt )
{
	if( !bRow )
	{
		return;
	}
	RowLoad = RowImpulse / Dt;
	// (what the stop gave is part of what the wheel carries: its tire works with it)
	if( bStop )
	{
		RowLoad += StopImpulse / Dt;
	}
	bAtStop = bStop;
}

void NpWheelShape::TireSetup( NxReal Dt, PxReal Load )
{
	PxRigidDynamic* Body = Actor->Dyn;
	PxRigidDynamic* Other = RowSide.Push;
	NpShape* HitShape = RowShape;
	const PxVec3 Point = RowPoint;
	const PxVec3 Normal = RowNormal;
	const PxVec3 Along = RowAlong;
	const PxVec3 Across = RowAcross;
	const PxReal Radius = Desc.radius;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;
	const PxVec3 RelVel = PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - RowSide.Vel;

	// The tire's two directions on the ground: along is square to the axle and to the ground's normal, across is
	// square to that and to the normal.
	PxVec3 AlongGround = Across.cross(Normal);
	if( AlongGround.normalize() < 1.0e-4f )
	{
		AlongGround = Along;
	}
	const PxVec3 AcrossGround = Normal.cross(AlongGround);
	const PxReal SpeedAlong = RelVel.dot(AlongGround);
	const PxReal SpeedAcross = RelVel.dot(AcrossGround);
	// The wheel on the ground has no memory of its own: its rim runs at the ground's speed, plus what the motor
	// adds and less what the brake takes in the step (a brake stops it and no more), and the tire pulls the body
	// towards that speed. A wheel that does not turn holds along itself as it does across. With the clamped model
	// the ground's speed counts what the step's forces add (as the angle across does, below): a braked car on a
	// slope has gravity's part as its slip and is held; with the motion alone it had no slip, was let go, slid a
	// step and was caught, and crept down the slope at a step's fall (physcall rock.uphill).
	const bool bClamped = (Desc.wheelFlags & NX_WF_CLAMPED_FRICTION) != 0;
	const PxVec3 SlipVel = bClamped ? RelVel + TireGravity - RowSide.Gain : RelVel;
	const PxReal SpeedAlongSeen = SlipVel.dot(AlongGround);
	// (a tire without grip along itself does not tie the rim to the ground: it keeps its own spin, with what the
	// motor and the brake gave above; physcall tire.hover.*)
	if( !bSpeedOverride && Radius > 0.0f && Desc.longitudalTireForceFunction.stiffnessFactor > 0.0f )
	{
		PxReal Spin = SpeedAlongSeen / Radius + MotorGain;
		if( ::fabsf(Spin) <= Braking )
		{
			Spin = 0.0f;
		}
		else
		{
			Spin -= Spin > 0.0f ? Braking : -Braking;
		}
		AxleSpeed = Spin;
	}
	// (a contact made once more keeps the rim's speed it had: a driven wheel run off an edge does not push again)
	if( bLingering )
	{
		AxleSpeed = LastAxleSpeed;
	}
	LastAxleSpeed = AxleSpeed;
	const PxReal Rim = AxleSpeed * Radius;

	// Slip: along, how much faster the ground runs than the rim as a share of the rim's speed (of 1 when the rim
	// is slower than that); across, the angle of the motion.
	const PxReal SlipSpeed = SpeedAlongSeen - Rim;
	const PxReal SlipAlong = SlipSpeed / PxMax( ::fabsf(Rim), 1.0f );
	// (the angle is taken against all the rest of the motion, a fall too. Without the clamped model a wheel that
	// stands is across its motion, a quarter turn; with it the motion counts what the step's forces add, so a
	// wheel that stands has gravity's part and no angle.)
	const PxReal SlipVelAcross = SlipVel.dot(AcrossGround);
	const PxReal SpeedRest = (SlipVel - AcrossGround * SlipVelAcross).magnitude();
	const PxReal SlipAcross = (::fabsf(SlipVelAcross) < 1.0e-5f && SpeedRest < 1.0e-5f) ? (bClamped ? 0.0f : PxHalfPi) : ::atan2f( SlipVelAcross, SpeedRest );
	PxReal ValueAlong = NpTireValue( Desc.longitudalTireForceFunction, (Desc.wheelFlags & NX_WF_INPUT_LNG_SLIPVELOCITY) ? SlipSpeed : SlipAlong );
	PxReal ValueAcross = NpTireValue( Desc.lateralTireForceFunction, (Desc.wheelFlags & NX_WF_INPUT_LAT_SLIPVELOCITY) ? SpeedAcross : SlipAcross );
	// (and the values it had)
	if( bLingering )
	{
		ValueAcross = LastValues[0];
		ValueAlong = LastValues[1];
	}
	// Without the clamped model a tire that slips both ways at once gives less each way: the two values, each as
	// a share of its function's extremum, stay inside the unit circle.
	if( !bClamped && Desc.lateralTireForceFunction.extremumValue > 0.0f && Desc.longitudalTireForceFunction.extremumValue > 0.0f )
	{
		const PxReal Both = PxVec2( ValueAcross / Desc.lateralTireForceFunction.extremumValue, ValueAlong / Desc.longitudalTireForceFunction.extremumValue ).magnitude();
		if( Both > 1.0f )
		{
			ValueAcross /= Both;
			ValueAlong /= Both;
		}
	}

	if( !bLingering )
	{
		bContact = true;
		ContactShape = HitShape;
	}
	// (a wheel pushed in to its end reports the ground at its rim, wherever the ground is)
	const PxVec3 WheelUp = (Body->getGlobalPose() * N2P(LocalPose)).q.getBasisVector1();
	// The tire's load is the suspension's force times the cosine of the ground's normal to the wheel's axis: on a
	// slope, a ball's side or a body turned over the tire grips with less (probes/wheel-slope).
	const PxReal TireLoad = Load * PxMax( Normal.dot(WheelUp), 0.0f );
	Contact.contactPoint = P2N( RowDistance < Radius ? Point - WheelUp * (Radius - RowDistance) : Point );
	Contact.contactNormal = P2N(Normal);
	Contact.longitudalDirection = P2N(AlongGround);
	Contact.lateralDirection = P2N(AcrossGround);
	Contact.contactForce = Load;
	Contact.longitudalSlip = SlipAlong;
	Contact.lateralSlip = SlipAcross;
	// (what the wheel reports is the function's value times the load, whatever the rows then give)
	Contact.longitudalImpulse = (SlipSpeed > 0.0f ? -1.0f : 1.0f) * ValueAlong * TireLoad * Dt;
	Contact.lateralImpulse = (SlipVelAcross > 0.0f ? -1.0f : 1.0f) * ValueAcross * TireLoad * Dt;
	Contact.otherShapeMaterialIndex = HitShape->Material;
	Contact.contactPosition = PxMax( RowDistance, Radius );

	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	TireArm = Point - ComPose.p;
	TireBaseVel = Body->getLinearVelocity() + Body->getAngularVelocity().cross( TireArm ) - RowSide.Vel;
	if( Load <= 0.0f )
	{
		// (a tire without a load yet does nothing, but its patch has its place where the wheel first stands: a body
		// that came down sliding finds its tire let go in the next step; probes/wheel-land)
		TirePlaceShape = bClamped ? 0 : HitShape;
		TirePlace = HitShape->Actor->Px->getGlobalPose().transformInv( Point );
		return;
	}
	// The tire is two rows of PhysX 2.7's solver, across the wheel and along it (measured on the 2.7.3 library).
	// K is what a unit impulse changes of a row's velocity v.
	TireDir[0] = AcrossGround;
	TireDir[1] = AlongGround;
	TireRim = Rim;
	bTireLocked = AxleSpeed == 0.0f;
	for( int i=0; i<2; i++ )
	{
		const PxVec3 Local = ComPose.q.rotateInv( TireArm.cross( TireDir[i] ) );
		// (a body that dominates the owner is not moved by its tire)
		TireLin[i] = RowSide.bWheelYields ? TireDir[i] * Body->getInvMass() : PxVec3(0.0f);
		TireAng[i] = RowSide.bWheelYields ? ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) ) : PxVec3(0.0f);
		TireResponse[i] = TireDir[i].dot( TireLin[i] + TireAng[i].cross( TireArm ) ) + (Other ? 1.0f / PxMax( NpEffectiveMass( Other, RowSide.Point, RowSide.ToOther(TireDir[i]) ), 1.0e-6f ) : 0.0f);
		TireImpulse[i] = 0.0f;
		// (what a push along the row changes of the other body's velocities, as it stands before the step)
		TireOtherLin[i] = TireOtherAng[i] = PxVec3(0.0f);
		if( Other )
		{
			const PxTransform OtherCom = Other->getGlobalPose() * Other->getCMassLocalPose();
			const PxVec3 OtherInvI = Other->getMassSpaceInvInertiaTensor();
			const PxVec3 OtherDir = RowSide.ToOther( TireDir[i] );
			const PxVec3 OtherLocal = OtherCom.q.rotateInv( (RowSide.Point - OtherCom.p).cross( OtherDir ) );
			TireOtherLin[i] = OtherDir * Other->getInvMass();
			TireOtherAng[i] = OtherCom.q.rotate( PxVec3( OtherLocal.x * OtherInvI.x, OtherLocal.y * OtherInvI.y, OtherLocal.z * OtherInvI.z ) );
		}
	}
	PxU32 Pos, Vel;
	Body->getSolverIterationCounts( Pos, Vel );
	TirePasses = PxMax<PxU32>( Pos, 1 );
	bTire = true;
	bTireClamped = bClamped;
	const PxReal Values[2] = { ValueAcross, ValueAlong };
	LastValues[0] = ValueAcross;
	LastValues[1] = ValueAlong;
	if( bClamped )
	{
		// The clamped model: a pass gives a row what ends its velocity (along: its difference to the rim's speed),
		// and the row's sum stays within the function's value times the load times the step. Nothing is held.
		TireLimit[0] = ValueAcross * TireLoad * Dt;
		TireLimit[1] = ValueAlong * TireLoad * Dt;
		TirePlaceShape = 0;
		return;
	}

	// Without the clamped model a pass gives a row the impulse -(v + b) / (K + g), with
	// g = h / (6.5545e-8 x stiffness factor x V x load) the tire's give and V a value of the tire function.
	// The patch holds to a place on what the wheel stands on (a point of it, moved and turned with it) until where
	// the ray meets is more than the skin width from it in the ground's plane. While it holds, V is the function's
	// extremum value and every pass before the positions move asks 0.7 of that offset back in the step
	// (b = 0.7 offset / h). Once it is further the tire lets go for the step: the place is where the ray meets, V
	// is the function at the slip and nothing is asked back (probes/wheel-ball: on a ball's side the ray's point
	// leaps, where the patch's own motion is small). Along a wheel that turns there is no holding: the row pulls to
	// the rim's speed with the function at the slip. A contact made once more keeps its offset and whether it slid.
	TireOffset = TirePlaceShape ? Point - TirePlaceShape->Actor->Px->getGlobalPose().transform( TirePlace ) : PxVec3(0.0f);
	TireOffset -= Normal * TireOffset.dot(Normal);
	bTireSlides = TireOffset.magnitude() > GNp.Params[NX_SKIN_WIDTH];
	if( bLingering )
	{
		TireOffset = LastOffset;
		bTireSlides = bLastSlides;
	}
	LastOffset = TireOffset;
	bLastSlides = bTireSlides;
	if( !bLingering && (bTireSlides || !TirePlaceShape) )
	{
		TirePlaceShape = HitShape;
		TirePlace = HitShape->Actor->Px->getGlobalPose().transformInv( Point );
	}
	if( bTireSlides )
	{
		TireOffset = PxVec3(0.0f);
	}
	const NxTireFunctionDesc* Functions[2] = { &Desc.lateralTireForceFunction, &Desc.longitudalTireForceFunction };
	for( int i=0; i<2; i++ )
	{
		const bool bHolds = !bTireSlides && (i == 0 || bTireLocked);
		const PxReal Grip = NpTireGive * Functions[i]->stiffnessFactor * TireLoad;
		const PxReal Value = bHolds ? Functions[i]->extremumValue : Values[i];
		TireGive[i] = Grip * Value > 0.0f ? Dt / (Grip * Value) : 0.0f;
		TireBias[i] = bHolds ? NpTireBias * TireOffset.dot( TireDir[i] ) / Dt : 0.0f;
	}
}

PxVec3 NpWheelShape::TireVelocity() const
{
	const PxVec3 Own = TireBaseVel + TireGravity + Actor->WheelLinVel + Actor->WheelAngVel.cross( TireArm );
	if( !RowSide.Seen )
	{
		return Own;
	}
	return RowSide.bTurned ? Own - RowSide.Gain - RowSide.FromOther( RowSide.Seen->WheelLinVel + RowSide.Seen->WheelAngVel.cross( RowSide.Arm ) )
		: Own - RowSide.Gain - RowSide.Seen->WheelLinVel - RowSide.Seen->WheelAngVel.cross( RowSide.Arm );
}

void NpWheelShape::TirePass( PxU32 Pass )
{
	if( !bTire || Pass >= TirePasses )
	{
		return;
	}
	for( int i=0; i<2; i++ )
	{
		PxReal Velocity = TireVelocity().dot( TireDir[i] );
		if( i == 1 && !bTireLocked )
		{
			Velocity -= TireRim;
		}
		PxReal Impulse;
		if( bTireClamped )
		{
			if( TireLimit[i] <= 0.0f || TireResponse[i] <= 0.0f )
			{
				continue;
			}
			Impulse = PxClamp( TireImpulse[i] - Velocity / TireResponse[i], -TireLimit[i], TireLimit[i] ) - TireImpulse[i];
		}
		else
		{
			if( TireGive[i] <= 0.0f )
			{
				continue;
			}
			Impulse = -(Velocity + TireBias[i]) / (TireResponse[i] + TireGive[i]);
		}
		Actor->WheelLinVel += TireLin[i] * Impulse;
		Actor->WheelAngVel += TireAng[i] * Impulse;
		if( RowSide.PushActor )
		{
			NpSeenImpulse( RowSide.PushActor, RowSide.ToOther(TireDir[i]) * -Impulse, RowSide.Point );
		}
		TireImpulse[i] += Impulse;
	}
}

void NpWheelShape::TireFinish( NxReal Dt )
{
	if( !bTire )
	{
		return;
	}
	const PxVec3 Impulse = TireDir[0] * TireImpulse[0] + TireDir[1] * TireImpulse[1];
	if( !Impulse.isZero() )
	{
		if( RowSide.bWheelYields )
		{
			PxRigidBodyExt::addForceAtPos( *Actor->Dyn, Impulse, RowPoint, PxForceMode::eIMPULSE, false );
		}
		if( RowSide.Push )
		{
			PxRigidBodyExt::addForceAtPos( *RowSide.Push, RowSide.ToOther(-Impulse), RowSide.Point, PxForceMode::eIMPULSE, true );
		}
	}
}

void NpWheelShape::TirePostStep( NxReal Dt )
{
	// The tire's pass after the positions have moved, as the suspension's: without the share of the patch's
	// offset, at the point as far from each centre of mass as before the step (physcall wheelrow, tire.drop: what
	// the passes before give is what the positions move with, this pass changes the velocities alone).
	if( !bTire || !Actor->CanMove() || Actor->Dyn->isSleeping() )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const PxVec3 Point = (Body->getGlobalPose() * Body->getCMassLocalPose()).p + TireArm;
	const PxVec3 OtherPoint = RowSide.Push ? (RowSide.Push->getGlobalPose() * RowSide.Push->getCMassLocalPose()).p + RowSide.Arm : RowSide.Point;
	for( int i=0; i<2; i++ )
	{
		const PxVec3 Other = RowSide.Push ? RowSide.FromOther( PxRigidBodyExt::getVelocityAtPos( *RowSide.Push, OtherPoint ) ) : RowSide.Vel;
		PxReal Velocity = (PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - Other).dot( TireDir[i] );
		if( i == 1 && !bTireLocked )
		{
			Velocity -= TireRim;
		}
		PxReal Impulse;
		if( bTireClamped )
		{
			if( TireLimit[i] <= 0.0f || TireResponse[i] <= 0.0f )
			{
				continue;
			}
			Impulse = PxClamp( TireImpulse[i] - Velocity / TireResponse[i], -TireLimit[i], TireLimit[i] ) - TireImpulse[i];
		}
		else
		{
			if( TireGive[i] <= 0.0f )
			{
				continue;
			}
			Impulse = -Velocity / (TireResponse[i] + TireGive[i]);
		}
		if( Impulse != 0.0f )
		{
			// (along the row as it stood before the step: the bodies' turns in the step do not change it)
			if( RowSide.bWheelYields )
			{
				NpPostPush( Body, TireLin[i], TireAng[i], Impulse, false );
			}
			if( RowSide.Push )
			{
				NpPostPush( RowSide.Push, TireOtherLin[i], TireOtherAng[i], -Impulse, true );
			}
			TireImpulse[i] += Impulse;
		}
	}
}

static inline NpWheelShape* NpWheel( NxWheelShape* Shape )
{
	return static_cast<NpWheelShape*>( Np( static_cast<NxShape*>(Shape) ) );
}
static inline const NpWheelShape* NpWheel( const NxWheelShape* Shape )
{
	return static_cast<const NpWheelShape*>( Np( static_cast<const NxShape*>(Shape) ) );
}

void NxWheelShape::saveToDesc( NxWheelShapeDesc& OutDesc ) const
{
	const NpWheelShape* W = NpWheel(this);
	OutDesc = W->Desc;
	OutDesc.localPose = W->LocalPose;
	OutDesc.shapeFlags = W->Flags;
	OutDesc.group = W->Group;
	OutDesc.groupsMask = W->Mask;
	OutDesc.materialIndex = W->Material;
	OutDesc.userData = userData;
}

void NxWheelShape::setRadius( NxReal Radius )			{ NpWheel(this)->Desc.radius = Radius; NpWheel(this)->UpdateReach(); }
NxReal NxWheelShape::getRadius() const					{ return NpWheel(this)->Desc.radius; }
void NxWheelShape::setSuspensionTravel( NxReal Travel )	{ NpWheel(this)->Desc.suspensionTravel = Travel; NpWheel(this)->UpdateReach(); }
NxReal NxWheelShape::getSuspensionTravel() const		{ return NpWheel(this)->Desc.suspensionTravel; }
void NxWheelShape::setSuspension( NxSpringDesc Spring )	{ NpWheel(this)->Desc.suspension = Spring; }
NxSpringDesc NxWheelShape::getSuspension() const		{ return NpWheel(this)->Desc.suspension; }
void NxWheelShape::setLongitudalTireForceFunction( NxTireFunctionDesc Function )	{ NpWheel(this)->Desc.longitudalTireForceFunction = Function; }
NxTireFunctionDesc NxWheelShape::getLongitudalTireForceFunction() const			{ return NpWheel(this)->Desc.longitudalTireForceFunction; }
void NxWheelShape::setLateralTireForceFunction( NxTireFunctionDesc Function )		{ NpWheel(this)->Desc.lateralTireForceFunction = Function; }
NxTireFunctionDesc NxWheelShape::getLateralTireForceFunction() const				{ return NpWheel(this)->Desc.lateralTireForceFunction; }
void NxWheelShape::setInverseWheelMass( NxReal InvMass )	{ NpWheel(this)->Desc.inverseWheelMass = InvMass; }
NxReal NxWheelShape::getInverseWheelMass() const		{ return NpWheel(this)->Desc.inverseWheelMass; }
void NxWheelShape::setWheelFlags( NxU32 InFlags )		{ NpWheel(this)->Desc.wheelFlags = InFlags; }
NxU32 NxWheelShape::getWheelFlags() const				{ return NpWheel(this)->Desc.wheelFlags; }
void NxWheelShape::setMotorTorque( NxReal Torque )		{ NpWheel(this)->Desc.motorTorque = Torque; }
NxReal NxWheelShape::getMotorTorque() const				{ return NpWheel(this)->Desc.motorTorque; }
void NxWheelShape::setBrakeTorque( NxReal Torque )		{ NpWheel(this)->Desc.brakeTorque = Torque; }
NxReal NxWheelShape::getBrakeTorque() const				{ return NpWheel(this)->Desc.brakeTorque; }
void NxWheelShape::setSteerAngle( NxReal Angle )		{ NpWheel(this)->Desc.steerAngle = Angle; }
NxReal NxWheelShape::getSteerAngle() const				{ return NpWheel(this)->Desc.steerAngle; }
void NxWheelShape::setAxleSpeed( NxReal Speed )			{ NpWheel(this)->AxleSpeed = Speed; }
NxReal NxWheelShape::getAxleSpeed() const				{ return NpWheel(this)->AxleSpeed; }

NxShape* NxWheelShape::getContact( NxWheelContactData& Dest ) const
{
	const NpWheelShape* W = NpWheel(this);
	if( !W->bContact || !W->ContactShape )
	{
		return 0;
	}
	Dest = W->Contact;
	return W->ContactShape;
}

void NpScene::WheelsBeforeStep( NxReal Dt )
{
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Actor->WheelLinVel = Wheels[i]->Actor->WheelAngVel = PxVec3(0.0f);
	}
	// (the bodies wheels' rows moved or that were near wheels in the last step: the wheels' steps below name this step's)
	std::vector<NpActor*> LastNear;
	LastNear.swap( WheelNear );
	for( size_t i=0; i<LastNear.size(); i++ )
	{
		LastNear[i]->bWheelNear = false;
	}
	// The wheels: the rows of every suspension, stop and tire first, then the solver's passes over all of them in
	// turn (a wheel's push changes what the next wheel of the same body sees); each has one pass more after the
	// positions have moved.
	PxU32 WheelPasses = 0;
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Step(Dt);
		if( Wheels[i]->bRow && Wheels[i]->RowPasses > WheelPasses )
		{
			WheelPasses = Wheels[i]->RowPasses;
		}
	}
	// (the bodies that have wheels, each once, with what their hulls touched in the last step)
	WheelActors.clear();
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		NpActor* Actor = Wheels[i]->Actor;
		if( std::find( WheelActors.begin(), WheelActors.end(), Actor ) == WheelActors.end() )
		{
			WheelActors.push_back( Actor );
			NpHullRowsSetup( Actor, Dt );
			Actor->HullRubPass = 0;
		}
		// (a body's last pass: the last its tires have)
		if( Wheels[i]->bTire && Wheels[i]->TirePasses > Actor->HullRubPass + 1 )
		{
			Actor->HullRubPass = Wheels[i]->TirePasses - 1;
		}
	}
	// (and the bodies the wheels' rows move, with what they touched in the last step: a body no wheel moves any
	// more drops it; one moved rubs in the last pass)
	for( size_t i=0; i<LastNear.size(); i++ )
	{
		if( !LastNear[i]->bWheelNear && !LastNear[i]->Wheels.size() )
		{
			LastNear[i]->HullContacts.clear();
		}
	}
	for( size_t i=0; i<WheelNear.size(); i++ )
	{
		NpActor* Actor = WheelNear[i];
		if( std::find( WheelActors.begin(), WheelActors.end(), Actor ) == WheelActors.end() )
		{
			WheelActors.push_back( Actor );
			NpHullRowsSetup( Actor, Dt );
			Actor->HullRubPass = WheelPasses;
		}
	}
	// (what the bodies near a body with wheels touch in this step is gathered, for the rows that may move them in the next)
	for( size_t i=0; i<WheelActors.size(); i++ )
	{
		if( WheelActors[i]->Wheels.size() )
		{
			NpMarkNearWheels( WheelActors[i] );
		}
	}
	for( PxU32 Pass=0; Pass<WheelPasses+1; Pass++ )
	{
		// (PhysX 2.7 takes the wheels last made first, and in a pass every suspension, with the stop at its end,
		// before any tire: a tire's row sees the body as the suspensions of the pass leave it, not half way)
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			Wheels[i]->SuspensionPass( Pass );
			Wheels[i]->StopPass();
		}
		// What the hull rubs with is seen in the last pass alone, and there by the tires that end a velocity
		// outright (the clamped model); the other tires have had their pass by then (physcall skid: a body whose
		// hull rubs pulls away as on PhysX 2.7 with clamped tires, and one on soft tires is held as there).
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			if( Pass != Wheels[i]->Actor->HullRubPass || !Wheels[i]->bTireClamped )
			{
				Wheels[i]->TirePass( Pass );
			}
		}
		for( size_t i=0; i<WheelActors.size(); i++ )
		{
			if( Pass == WheelActors[i]->HullRubPass )
			{
				NpHullRowsPass( WheelActors[i], false, true );
			}
		}
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			if( Pass == Wheels[i]->Actor->HullRubPass && Wheels[i]->bTireClamped )
			{
				Wheels[i]->TirePass( Pass );
			}
		}
		// (what holds the hull up, after the tires in every pass)
		for( size_t i=0; i<WheelActors.size(); i++ )
		{
			NpHullRowsPass( WheelActors[i], true, false );
		}
	}
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Finish(Dt);
	}
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->TireFinish(Dt);
	}
}

void NpScene::WheelsAfterStep( NxReal Dt )
{
	// (one pass over the wheels, the last made first as before the step: a wheel's spring, then its stop)
	for( size_t i=Wheels.size(); i-- > 0; )
	{
		Wheels[i]->PostStep(Dt);
		Wheels[i]->StopPostStep(Dt);
	}
	// (then every tire's, as in the passes before, and the hull's rubbing, which holds what the tires' pass drives)
	for( size_t i=Wheels.size(); i-- > 0; )
	{
		Wheels[i]->TirePostStep(Dt);
	}
	for( size_t i=0; i<WheelActors.size(); i++ )
	{
		NpHullRowsPostRub( WheelActors[i] );
	}
}

void NpScene::WheelsForget( NpActor* Actor )
{
	for( size_t w=0; w<Actor->Wheels.size(); w++ )
	{
		for( size_t i=0; i<Wheels.size(); i++ )
		{
			if( Wheels[i] == Actor->Wheels[w] )
			{
				Wheels.erase( Wheels.begin() + i );
				break;
			}
		}
	}
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		if( Wheels[i]->ContactShape && Wheels[i]->ContactShape->Actor == Actor )
		{
			Wheels[i]->ContactShape = 0;
			Wheels[i]->bContact = false;
		}
		if( Wheels[i]->LastShape && Wheels[i]->LastShape->Actor == Actor )
		{
			Wheels[i]->LastShape = 0;
		}
		if( Wheels[i]->TirePlaceShape && Wheels[i]->TirePlaceShape->Actor == Actor )
		{
			Wheels[i]->TirePlaceShape = 0;
		}
		if( Wheels[i]->Owner == Actor )
		{
			Wheels[i]->Owner = 0;
		}
		// (a row against it ends: the scene steps no wheel's row between a release and the wheel's next step)
		if( Wheels[i]->RowSide.Actor == Actor || Wheels[i]->StopSide.Actor == Actor )
		{
			Wheels[i]->bRow = false;
			Wheels[i]->bTire = false;
			Wheels[i]->RowSide = Wheels[i]->StopSide = NpWheelShape::FSide();
		}
	}
	for( size_t i=0; i<WheelNear.size(); i++ )
	{
		if( WheelNear[i] == Actor )
		{
			WheelNear.erase( WheelNear.begin() + i );
			break;
		}
	}
	// (the contacts other bodies keep for the wheels' rows name it no more)
	for( size_t i=0; i<Actors.size(); i++ )
	{
		NpActor* Other = Np(Actors[i]);
		if( Other == Actor || (!Other->Wheels.size() && !Other->bWheelNear && Other->HullContacts.empty() && Other->HullRows.empty()) )
		{
			continue;
		}
		for( int List=0; List<2; List++ )
		{
			std::vector<NpActor::FHullContact>& Contacts = List ? Other->HullRows : Other->HullContacts;
			for( size_t c=0; c<Contacts.size(); c++ )
			{
				if( Contacts[c].Other == Actor )
				{
					Contacts[c].Other = 0;
				}
				if( Contacts[c].OtherSeen == Actor )
				{
					Contacts[c].OtherSeen = 0;
				}
			}
		}
	}
}
