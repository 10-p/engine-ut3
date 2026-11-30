/*=============================================================================
	NxCompatWheel.cpp: the wheel shape. PhysX 3.4 has no such shape; this is a wheel as PhysX 2 describes it,
	stepped by the layer before every step of the scene.

	The shape's place is the top of the suspension. A ray goes down its y axis for the suspension travel plus the
	radius. Where it hits, the suspension spring pushes the body up, and the tire gives a force along the wheel
	(its z axis turned by the steer angle about y) and one across it (x). The suspension and the tire are rows of
	a solver run here as PhysX 2.7 runs it, pass by pass over all the wheels (measured on the 2.7.3 library,
	tools/dev/physcall and its probes; docs/porting/analysis/physx-layer.md has the laws).
	The wheel's spin is the ground's speed plus what the motor adds and less what the brake takes in the step.
=============================================================================*/

#include "NxCompatInternal.h"

NpWheelShape::NpWheelShape( NpActor* InActor, const NxWheelShapeDesc& InDesc )
:	NpShape( InActor, NX_SHAPE_WHEEL ), Desc(InDesc), Reach(0), AxleSpeed(0.0f), bContact(false), ContactShape(0), bRow(false), bAtStop(false), bStop(false), StopWanted(0.0f), StopMass(0.0f), StopImpulse(0.0f), RowOther(0), RowShape(0), RowImpulse(0.0f), RowLoad(0.0f), RowPasses(0), bTire(false), bTireSlides(false), bTireLocked(false), bTireClamped(false), TireOffset(0.0f)
{
	userData = InDesc.userData;
	Group = InDesc.group;
	Flags = InDesc.shapeFlags;
	Mask = InDesc.groupsMask;
	Material = InDesc.materialIndex;
	Name = InDesc.name;
	LocalPose = InDesc.localPose;
	memset( &Contact, 0, sizeof(Contact) );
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
		Row.Point = Pose.transform( Row.Local );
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
		const PxVec3 Gain = NpStepGain( Actor, Row.Point, Dt );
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
			// (the other body moves away by what the row gave it so far)
			const PxReal Speed = (NpVelocityAt( Actor, Row.Point ) - Row.OtherVel).dot( Row.Normal ) + Row.Gravity + Row.Impulse * Row.OtherResponse;
			PxReal Impulse = (Row.Allowed - Speed) / Row.Response;
			if( Row.Impulse + Impulse < 0.0f )
			{
				Impulse = -Row.Impulse;
			}
			if( Impulse != 0.0f )
			{
				Row.Impulse += Impulse;
				NpSeenImpulse( Actor, Row.Normal * Impulse, Row.Point );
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
				const PxReal Slide = (NpVelocityAt( Actor, Row.Point ) - Row.OtherVel).dot( Row.Along[t] ) + Row.AlongGravity[t] + Row.AlongImpulse[t] * Row.OtherAlongResponse[t];
				const PxReal Most = Row.Friction * Held;
				const PxReal Wanted = PxClamp( Row.AlongImpulse[t] - Slide / Row.AlongResponse[t], -Most, Most );
				const PxReal Rub = Wanted - Row.AlongImpulse[t];
				if( Rub != 0.0f )
				{
					Row.AlongImpulse[t] = Wanted;
					NpSeenImpulse( Actor, Row.Along[t] * Rub, Row.Point );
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
			TireOffset = PxVec3(0.0f);
		}
		return;
	}

	const PxTransform Pose = Body->getGlobalPose() * N2P(LocalPose);
	const PxVec3 Up = Pose.q.getBasisVector1();
	const PxQuat Steer( Desc.steerAngle, PxVec3( 0.0f, 1.0f, 0.0f ) );
	const PxVec3 Across = Pose.q.rotate( Steer.rotate( PxVec3( 1.0f, 0.0f, 0.0f ) ) );
	const PxVec3 Along = Pose.q.rotate( Steer.rotate( PxVec3( 0.0f, 0.0f, 1.0f ) ) );
	const PxReal Radius = Desc.radius;
	const PxReal Travel = Desc.suspensionTravel;

	FNpWheelRayFilter Filter;
	Filter.Wheel = this;
	PxQueryFilterData FilterData;
	FilterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER | PxQueryFlag::ePOSTFILTER;
	PxRaycastBuffer Buffer;
	// (a wheel in the air: the tire holds to nothing)
	TireOffset -= Up * TireOffset.dot(Up);
	const PxVec3 Offset = TireOffset;
	TireOffset = PxVec3(0.0f);
	// (the ray starts a hair above the wheel's top: a wheel whose top lies exactly in a surface stands on it, as on
	// PhysX 2.7, and is not counted as inside the thing; physcall ledge.high.soft, where the body's resting height
	// puts the wheels' tops at the ledge's height to the last digit and one front wheel was in and one out)
	const PxReal Hair = 0.001f;
	if( !Actor->Scene->Px->raycast( Pose.p + Up * Hair, -Up, Travel + Radius + Hair, Buffer, PxHitFlag::ePOSITION | PxHitFlag::eNORMAL | PxHitFlag::eDISTANCE, FilterData, &Filter ) || !Buffer.hasBlock )
	{
		return;
	}
	Buffer.block.distance = PxMax( Buffer.block.distance - Hair, 0.0f );
	NpShape* HitShape = (NpShape*)Buffer.block.shape->userData;
	NpActor* HitActor = HitShape ? HitShape->Actor : 0;
	if( !HitShape )
	{
		return;
	}
	const PxVec3 Point = Buffer.block.position;
	PxVec3 Normal = Buffer.block.normal;
	if( Normal.dot(Up) <= 0.0f )
	{
		// (the wheel is under or inside the thing: nothing to stand on)
		return;
	}
	TireOffset = Offset;
	// Suspension: a row of the solver as PhysX 2.7 runs it (measured on the 2.7.3 library, tools/dev/physcall).
	// The spring's error is how far the ground is inside the ray's length less the skin widths of the wheel and of
	// what it stands on, plus the target value as a length. With s = h*spring + damper, a = h*K*s and q = 1/(1+a),
	// each solver iteration takes the row's velocity the share (1-q) of the way to 0.7 of the error per step,
	// weighted h*spring/s; the row only pushes. So the force grows with the body's iteration count, and what it
	// is at rest is the body's weight whatever the numbers. It acts along the suspension when the wheel's flag
	// asks for its axis, else along the ground's normal.
	// (a body the wheel stands on takes the wheel's push only where the pair's dominance lets this body move it: a
	// hoverboard's wheels on a vehicle push the board and never the vehicle, physcall ride)
	bool bOtherYields = HitActor && HitActor->CanMove();
	if( bOtherYields )
	{
		bOtherYields = Actor->Scene->Px->getDominanceGroupPair( Actor->Px->getDominanceGroup(), HitActor->Px->getDominanceGroup() ).dominance1 != 0;
	}
	RowOther = bOtherYields ? HitActor->Dyn : 0;
	RowOtherVel = (HitActor && HitActor->Dyn) ? PxRigidBodyExt::getVelocityAtPos( *HitActor->Dyn, Point ) : PxVec3(0.0f);
	RowShape = HitShape;
	RowPoint = Point;
	RowNormal = Normal;
	RowAlong = Along;
	RowAcross = Across;
	RowDistance = Buffer.block.distance;
	RowDir = (Desc.wheelFlags & NX_WF_WHEEL_AXIS_CONTACT_NORMAL) ? Up : Normal;
	const PxReal Mass = NpEffectiveMass( Body, Point, RowDir );
	RowResponse = (Mass > 0.0f ? 1.0f / Mass : 0.0f) + (RowOther ? 1.0f / PxMax( NpEffectiveMass( RowOther, Point, RowDir ), 1.0e-6f ) : 0.0f);
	const PxReal DefaultSkin = GNp.Params[NX_SKIN_WIDTH];
	const PxReal Skins = (SkinWidth >= 0.0f ? SkinWidth : DefaultSkin) + (HitShape->SkinWidth >= 0.0f ? HitShape->SkinWidth : DefaultSkin);
	RowSkins = Skins;
	// (a spring is pushed in no further than its travel: past that the stop works, in Finish)
	const PxReal Error = Travel + Radius - Skins + Desc.suspension.targetValue - PxMax( Buffer.block.distance, Radius );
	const PxReal Spring = PxMax( Desc.suspension.spring, 0.0f );
	const PxReal S = Dt * Spring + PxMax( Desc.suspension.damper, 0.0f );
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
	RowGravity = TireGravity.dot( RowDir );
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
		StopMass = Mass;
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
	const PxReal Velocity = (NpVelocityAt( Actor, RowPoint ) - RowOtherVel).dot( RowDir ) + RowGravity;
	PxReal Impulse = RowRelax * (RowTarget - Velocity) / RowResponse;
	if( RowImpulse + Impulse < 0.0f )
	{
		Impulse = -RowImpulse;
	}
	if( Impulse != 0.0f )
	{
		RowImpulse += Impulse;
		NpWheelImpulse( Actor, RowDir * Impulse, RowPoint );
		if( RowOther )
		{
			PxRigidBodyExt::addForceAtPos( *RowOther, RowDir * -Impulse, RowPoint, PxForceMode::eIMPULSE, true );
		}
	}
}

void NpWheelShape::StopPass()
{
	if( !bRow || !bStop )
	{
		return;
	}
	const PxReal Speed = (NpVelocityAt( Actor, RowPoint ) - RowOtherVel).dot( RowDir ) + RowGravity;
	PxReal Impulse = (StopWanted - Speed) * StopMass;
	if( StopImpulse + Impulse < 0.0f )
	{
		Impulse = -StopImpulse;
	}
	if( Impulse != 0.0f )
	{
		StopImpulse += Impulse;
		NpWheelImpulse( Actor, RowDir * Impulse, RowPoint );
	}
}

void NpWheelShape::StopPostStep( NxReal Dt )
{
	// The stop's pass after the positions have moved: it ends the approach that is left and takes back of a parting
	// what its passes before gave, the speed it sent a wheel past its stop back with first of all (the row's sum
	// over the step never pulls).
	if( !bRow || !bStop || !Actor->CanMove() || Actor->Dyn->isSleeping() )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const PxReal Velocity = (PxRigidBodyExt::getVelocityAtPos( *Body, RowPoint ) - RowOtherVel).dot( RowDir );
	PxReal Impulse = -Velocity * StopMass;
	if( StopImpulse + Impulse < 0.0f )
	{
		Impulse = -StopImpulse;
	}
	if( Impulse != 0.0f )
	{
		const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
		const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
		const PxVec3 Local = ComPose.q.rotateInv( (RowPoint - ComPose.p).cross( RowDir * Impulse ) );
		Body->setLinearVelocity( Body->getLinearVelocity() + RowDir * (Impulse * Body->getInvMass()), false );
		Body->setAngularVelocity( Body->getAngularVelocity() + ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) ), false );
		if( RowOther )
		{
			PxRigidBodyExt::addForceAtPos( *RowOther, RowDir * -Impulse, RowPoint, PxForceMode::eIMPULSE, true );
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
	const PxReal Velocity = (PxRigidBodyExt::getVelocityAtPos( *Body, RowPoint ) - RowOtherVel).dot( RowDir );
	PxReal Impulse = -RowRelax * Velocity / RowResponse;
	if( RowImpulse + Impulse < 0.0f )
	{
		Impulse = -RowImpulse;
	}
	if( Impulse != 0.0f )
	{
		const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
		const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
		const PxVec3 Local = ComPose.q.rotateInv( (RowPoint - ComPose.p).cross( RowDir * Impulse ) );
		Body->setLinearVelocity( Body->getLinearVelocity() + RowDir * (Impulse * Body->getInvMass()), false );
		Body->setAngularVelocity( Body->getAngularVelocity() + ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) ), false );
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
		if( RowOther && StopImpulse != 0.0f )
		{
			PxRigidBodyExt::addForceAtPos( *RowOther, RowDir * -StopImpulse, RowPoint, PxForceMode::eIMPULSE, true );
		}
		RowLoad += StopImpulse / Dt;
	}
	bAtStop = bStop;
}

void NpWheelShape::TireSetup( NxReal Dt, PxReal Load )
{
	PxRigidDynamic* Body = Actor->Dyn;
	PxRigidDynamic* Other = RowOther;
	NpShape* HitShape = RowShape;
	const PxVec3 Point = RowPoint;
	const PxVec3 Normal = RowNormal;
	const PxVec3 Along = RowAlong;
	const PxVec3 Across = RowAcross;
	const PxReal Radius = Desc.radius;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;
	const PxVec3 RelVel = PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - RowOtherVel;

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
	const PxVec3 SlipVel = bClamped ? RelVel + TireGravity : RelVel;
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

	bContact = true;
	ContactShape = HitShape;
	// (a wheel pushed in to its end reports the ground at its rim, wherever the ground is)
	const PxVec3 WheelUp = (Body->getGlobalPose() * N2P(LocalPose)).q.getBasisVector1();
	Contact.contactPoint = P2N( RowDistance < Radius ? Point - WheelUp * (Radius - RowDistance) : Point );
	Contact.contactNormal = P2N(Normal);
	Contact.longitudalDirection = P2N(AlongGround);
	Contact.lateralDirection = P2N(AcrossGround);
	Contact.contactForce = Load;
	Contact.longitudalSlip = SlipAlong;
	Contact.lateralSlip = SlipAcross;
	// (what the wheel reports is the function's value times the load, whatever the rows then give)
	Contact.longitudalImpulse = (SlipSpeed > 0.0f ? -1.0f : 1.0f) * ValueAlong * Load * Dt;
	Contact.lateralImpulse = (SlipVelAcross > 0.0f ? -1.0f : 1.0f) * ValueAcross * Load * Dt;
	Contact.otherShapeMaterialIndex = HitShape->Material;
	Contact.contactPosition = PxMax( RowDistance, Radius );

	if( Load <= 0.0f )
	{
		// (a tire without a load yet does nothing, and holds to where it first has one)
		TireOffset = PxVec3(0.0f);
		return;
	}
	// The tire is two rows of PhysX 2.7's solver, across the wheel and along it (measured on the 2.7.3 library).
	// K is what a unit impulse changes of a row's velocity v.
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	TireArm = Point - ComPose.p;
	TireBaseVel = Body->getLinearVelocity() + Body->getAngularVelocity().cross( TireArm ) - RowOtherVel;
	TireDir[0] = AcrossGround;
	TireDir[1] = AlongGround;
	TireRim = Rim;
	bTireLocked = AxleSpeed == 0.0f;
	for( int i=0; i<2; i++ )
	{
		const PxVec3 Local = ComPose.q.rotateInv( TireArm.cross( TireDir[i] ) );
		TireLin[i] = TireDir[i] * Body->getInvMass();
		TireAng[i] = ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) );
		TireResponse[i] = TireDir[i].dot( TireLin[i] + TireAng[i].cross( TireArm ) ) + (Other ? 1.0f / PxMax( NpEffectiveMass( Other, Point, TireDir[i] ), 1.0e-6f ) : 0.0f);
		TireImpulse[i] = 0.0f;
	}
	PxU32 Pos, Vel;
	Body->getSolverIterationCounts( Pos, Vel );
	TirePasses = PxMax<PxU32>( Pos, 1 ) + 1;
	bTire = true;
	bTireClamped = bClamped;
	const PxReal Values[2] = { ValueAcross, ValueAlong };
	if( bClamped )
	{
		// The clamped model: a pass gives a row what ends its velocity (along: its difference to the rim's speed),
		// and the row's sum stays within the function's value times the load times the step. Nothing is held.
		TireLimit[0] = ValueAcross * Load * Dt;
		TireLimit[1] = ValueAlong * Load * Dt;
		TireOffset = PxVec3(0.0f);
		return;
	}

	// Without the clamped model a pass gives a row the impulse -(v + b) / (K + g), with
	// g = h / (6.5545e-8 x stiffness factor x V x load) the tire's give and V a value of the tire function.
	// The patch holds to a place on the ground until it is more than the skin width from it. While it holds,
	// V is the function's extremum value and every pass but the first asks 0.7 of the offset back in the step
	// (b = 0.7 offset / h). Once it is further the tire lets go for the step: the place is the patch again, V is
	// the function at the slip and nothing is asked back. Along a wheel that turns there is no holding: the row
	// pulls to the rim's speed with the function at the slip.
	TireOffset -= Normal * TireOffset.dot(Normal);
	bTireSlides = TireOffset.magnitude() > GNp.Params[NX_SKIN_WIDTH];
	if( bTireSlides )
	{
		TireOffset = PxVec3(0.0f);
	}
	const NxTireFunctionDesc* Functions[2] = { &Desc.lateralTireForceFunction, &Desc.longitudalTireForceFunction };
	for( int i=0; i<2; i++ )
	{
		const bool bHolds = !bTireSlides && (i == 0 || bTireLocked);
		const PxReal Grip = NpTireGive * Functions[i]->stiffnessFactor * Load;
		const PxReal Value = bHolds ? Functions[i]->extremumValue : Values[i];
		TireGive[i] = Grip * Value > 0.0f ? Dt / (Grip * Value) : 0.0f;
		TireHoldGive[i] = (i == 0 || bTireLocked) ? (Grip * Functions[i]->extremumValue > 0.0f ? Dt / (Grip * Functions[i]->extremumValue) : 0.0f) : TireGive[i];
		TireBias[i] = bHolds ? NpTireBias * TireOffset.dot( TireDir[i] ) / Dt : 0.0f;
	}
}

PxVec3 NpWheelShape::TireVelocity() const
{
	return TireBaseVel + TireGravity + Actor->WheelLinVel + Actor->WheelAngVel.cross( TireArm );
}

void NpWheelShape::TirePass( PxU32 Pass, bool bTrial )
{
	if( !bTire || (!bTrial && Pass >= TirePasses) )
	{
		return;
	}
	if( bTireClamped && bTrial )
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
			const PxReal Give = bTrial ? TireHoldGive[i] : TireGive[i];
			if( Give <= 0.0f )
			{
				continue;
			}
			Impulse = -(Velocity + ((bTrial || Pass == 0) ? 0.0f : TireBias[i])) / (TireResponse[i] + Give);
		}
		Actor->WheelLinVel += TireLin[i] * Impulse;
		Actor->WheelAngVel += TireAng[i] * Impulse;
		if( !bTrial )
		{
			TireImpulse[i] += Impulse;
		}
	}
}

void NpWheelShape::TireFinish( NxReal Dt, const PxVec3& Kept )
{
	if( !bTire )
	{
		return;
	}
	const PxVec3 Impulse = TireDir[0] * TireImpulse[0] + TireDir[1] * TireImpulse[1];
	if( !Impulse.isZero() )
	{
		PxRigidBodyExt::addForceAtPos( *Actor->Dyn, Impulse, RowPoint, PxForceMode::eIMPULSE, false );
		if( RowOther )
		{
			PxRigidBodyExt::addForceAtPos( *RowOther, -Impulse, RowPoint, PxForceMode::eIMPULSE, true );
		}
	}
	// Where the patch is against its place after the step. A tire that holds has moved with the body. One that
	// let go starts again from what one more pass as a holding tire would leave of the motion (Kept is the
	// velocity before that pass, the wheel's velocities now are after it); along a turning wheel it is the motion.
	if( bTireClamped )
	{
		return;
	}
	PxVec3 Moved = Kept;
	if( bTireSlides )
	{
		const PxVec3 Tried = TireVelocity();
		Moved = TireDir[0] * Tried.dot( TireDir[0] ) + TireDir[1] * (bTireLocked ? Tried : Kept).dot( TireDir[1] );
	}
	TireOffset += (Moved - RowNormal * Moved.dot(RowNormal)) * Dt;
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
