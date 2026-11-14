/*=============================================================================
	NxCompatWheel.cpp: the wheel shape. PhysX 3.4 has no such shape; this is a wheel as PhysX 2 describes it,
	stepped by the layer before every step of the scene.

	The shape's place is the top of the suspension. A ray goes down its y axis for the suspension travel plus the
	radius. Where it hits, the suspension spring pushes the body up, and the tire gives a force along the wheel
	(its z axis turned by the steer angle about y) and one across it (x): each tries to end the slip there, and
	is limited by the tire function of the slip (times the load, in the clamped model).
	The wheel has a spin of its own, driven by the motor and brake torques and by the tire's force.
=============================================================================*/

#include "NxCompatInternal.h"

NpWheelShape::NpWheelShape( NpActor* InActor, const NxWheelShapeDesc& InDesc )
:	NpShape( InActor, NX_SHAPE_WHEEL ), Desc(InDesc), AxleSpeed(0.0f), bContact(false), ContactShape(0), bRow(false), RowOther(0), RowShape(0), RowImpulse(0.0f), RowPasses(0)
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
		return PxQueryHitType::eBLOCK;
	}
};

/**
 * How much more a wheel's spring and tire stiffness numbers count than their plain product with a length or a
 * slip, in PhysX 2.7: fitted to the reference's records, the same at every frame and step length tried.
 */
static const PxReal NpWheelForceScale = 4.35f;

/** How many times the load counts in a tire's limit without the clamped friction model (fitted to the reference's record of a Goliath). */
static const PxReal NpUnclampedLoadScale = 1.6f;

/** The body's velocity at a point, with what the wheels stepped before this one have already changed of it. */
static PxVec3 NpVelocityAt( NpActor* Actor, const PxVec3& Point )
{
	PxRigidDynamic* Body = Actor->Dyn;
	const PxVec3 Com = Body->getGlobalPose().transform( Body->getCMassLocalPose().p );
	return Body->getLinearVelocity() + Actor->WheelLinVel + (Body->getAngularVelocity() + Actor->WheelAngVel).cross( Point - Com );
}

/** An impulse on the body at a point: given to PhysX for the coming step, and counted for the wheels still to step. */
static void NpWheelImpulse( NpActor* Actor, const PxVec3& Impulse, const PxVec3& Point )
{
	PxRigidDynamic* Body = Actor->Dyn;
	PxRigidBodyExt::addForceAtPos( *Body, Impulse, Point, PxForceMode::eIMPULSE, true );
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxVec3 Local = ComPose.q.rotateInv( (Point - ComPose.p).cross(Impulse) );
	Actor->WheelLinVel += Impulse * Body->getInvMass();
	Actor->WheelAngVel += ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) );
}

/**
 * What a tire function gives at a slip: a straight rise to the extremum's value, reached a little before the
 * extremum's slip (PhysX 2.7's record shows about 1.2 times the straight line through the extremum), then the fall
 * to the asymptote's value as the function's own curve has it.
 */
static PxReal NpTireValue( const NxTireFunctionDesc& Function, PxReal Slip )
{
	Slip = ::fabsf(Slip);
	if( Slip < Function.extremumSlip )
	{
		return Function.extremumValue * PxMin( 1.0f, 1.2f * Slip / Function.extremumSlip );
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

void NpWheelShape::Step( NxReal Dt )
{
	bContact = false;
	ContactShape = 0;
	bRow = false;
	RowImpulse = 0.0f;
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
	FilterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER;
	PxRaycastBuffer Buffer;
	if( !Actor->Scene->Px->raycast( Pose.p, -Up, Travel + Radius, Buffer, PxHitFlag::ePOSITION | PxHitFlag::eNORMAL | PxHitFlag::eDISTANCE, FilterData, &Filter ) || !Buffer.hasBlock )
	{
		return;
	}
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
	// Suspension: a row of the solver as PhysX 2.7 runs it (measured on the 2.7.3 library, tools/dev/physcall).
	// The spring's error is how far the ground is inside the ray's length less the skin widths of the wheel and of
	// what it stands on, plus the target value as a length. With s = h*spring + damper, a = h*K*s and q = 1/(1+a),
	// each solver iteration takes the row's velocity the share (1-q) of the way to 0.7 of the error per step,
	// weighted h*spring/s; the row only pushes. So the force grows with the body's iteration count, and what it
	// is at rest is the body's weight whatever the numbers. It acts along the suspension when the wheel's flag
	// asks for its axis, else along the ground's normal.
	RowOther = (HitActor && HitActor->CanMove()) ? HitActor->Dyn : 0;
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
	const PxReal Error = Travel + Radius - Skins + Desc.suspension.targetValue - Buffer.block.distance;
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
	// (the solver sees the step's gravity in the velocities it starts from)
	RowGravity = (Actor->BodyFlags & NX_BF_DISABLE_GRAVITY) ? 0.0f : Actor->Scene->Px->getGravity().dot( RowDir ) * Dt;
	bRow = true;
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

void NpWheelShape::PostStep( NxReal Dt )
{
	// The pass after the positions have moved has no share of the error in it: it damps the approach.
	if( !bRow || RowRelax <= 0.0f || !Actor->CanMove() || Actor->Dyn->isSleeping() )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const PxReal Velocity = (PxRigidBodyExt::getVelocityAtPos( *Body, RowPoint ) - RowOtherVel).dot( RowDir );
	const PxReal Impulse = -RowRelax * Velocity / RowResponse;
	if( Impulse > 0.0f )
	{
		const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
		const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
		const PxVec3 Local = ComPose.q.rotateInv( (RowPoint - ComPose.p).cross( RowDir * Impulse ) );
		Body->setLinearVelocity( Body->getLinearVelocity() + RowDir * (Impulse * Body->getInvMass()), false );
		Body->setAngularVelocity( Body->getAngularVelocity() + ComPose.q.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) ), false );
	}
}

void NpWheelShape::Finish( NxReal Dt )
{
	if( !bRow )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	PxRigidDynamic* Other = RowOther;
	NpShape* HitShape = RowShape;
	const PxVec3 Point = RowPoint;
	const PxVec3 Normal = RowNormal;
	const PxVec3 Along = RowAlong;
	const PxVec3 Across = RowAcross;
	const PxReal Radius = Desc.radius;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;
	const PxVec3 RelVel = NpVelocityAt( Actor, Point ) - RowOtherVel;
	PxReal Load = RowImpulse / Dt;
	// a suspension pushed past its end holds like a stop: the body's approach is taken up within the step
	const PxReal Closing = -RelVel.dot( RowDir ) - RowGravity;
	if( RowDistance < Radius && Closing > 0.0f )
	{
		const PxReal Stop = Closing * NpEffectiveMass( Body, Point, RowDir );
		NpWheelImpulse( Actor, RowDir * Stop, Point );
		if( Other )
		{
			PxRigidBodyExt::addForceAtPos( *Other, RowDir * -Stop, Point, PxForceMode::eIMPULSE, true );
		}
		Load += Stop / Dt;
	}

	// The tire's two directions on the ground.
	PxVec3 AlongGround = Along - Normal * Along.dot(Normal);
	if( AlongGround.normalize() < 1.0e-4f )
	{
		AlongGround = Along;
	}
	PxVec3 AcrossGround = Across - Normal * Across.dot(Normal);
	if( AcrossGround.normalize() < 1.0e-4f )
	{
		AcrossGround = Across;
	}
	const PxReal SpeedAlong = RelVel.dot(AlongGround);
	const PxReal SpeedAcross = RelVel.dot(AcrossGround);
	// The wheel on the ground. PhysX 2.7's record (a Scorpion pulling away, turning, hitting a wall, reversing)
	// shows a wheel without a memory of its own: its rim runs at the ground's speed, plus what the motor adds and
	// less what the brake takes in the step, and the tire pushes the body towards that speed as far as it holds.
	// So the car pulls away at the rate the motor would spin a free wheel up, the slip reported is the step's
	// gain over the speed, and a wheel whose car is stopped by a wall stops with it.
	if( !bSpeedOverride && Radius > 0.0f )
	{
		PxReal Spin = SpeedAlong / Radius + MotorGain;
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

	// Slip: along, how much faster the rim runs than the ground as a share of the faster of the two (not less
	// than a walking pace: the record's slips at a standstill fit 1.5); across, the angle of the motion.
	const PxReal SlipSpeed = Rim - SpeedAlong;
	const PxReal SlipAlong = SlipSpeed / PxMax( PxMax( ::fabsf(SpeedAlong), ::fabsf(Rim) ), 1.5f );
	const PxReal SlipAcross = ::atan2f( SpeedAcross, PxMax( ::fabsf(SpeedAlong), 0.5f ) );

	// The most the tire holds, along and across: the tire function's value at the slip times the load. Without
	// the clamped model the load counts 1.6 times: a Goliath pulls away with that much in the reference's record
	// (the wheels' own report there is the value times the load; the body gains 1.5 to 1.7 times that), and its
	// tracks turn it and stop it with pushes in proportion to the loads. A function's stiffness does not show in
	// the record (the engine scales a function's values to change grip, a tank's steering wheels to 3% in a turn).
	const bool bClamped = (Desc.wheelFlags & NX_WF_CLAMPED_FRICTION) != 0;
	const PxReal LoadScale = bClamped ? 1.0f : NpUnclampedLoadScale;
	const PxReal MaxAlong = NpTireValue( Desc.longitudalTireForceFunction, (Desc.wheelFlags & NX_WF_INPUT_LNG_SLIPVELOCITY) ? SlipSpeed : SlipAlong ) * LoadScale * Load * Dt;
	const PxReal MaxAcross = NpTireValue( Desc.lateralTireForceFunction, (Desc.wheelFlags & NX_WF_INPUT_LAT_SLIPVELOCITY) ? SpeedAcross : SlipAcross ) * LoadScale * Load * Dt;

	// Across: the impulse that would stop the sideways motion, as far as the tire holds.
	PxReal ImpulseAcross = -SpeedAcross * NpEffectiveMass( Body, Point, AcrossGround );
	ImpulseAcross = PxClamp( ImpulseAcross, -MaxAcross, MaxAcross );

	// Along: the impulse that gives this wheel's share of the body the rim's speed, as far as the tire holds. The
	// share is the body's mass over its wheels: the record's cars gain, in a step, what the motor adds to one rim.
	PxReal ImpulseAlong = SlipSpeed * Body->getMass() / (PxReal)(Actor->Wheels.empty() ? 1 : Actor->Wheels.size());
	ImpulseAlong = PxClamp( ImpulseAlong, -MaxAlong, MaxAlong );

	const PxVec3 Impulse = AlongGround * ImpulseAlong + AcrossGround * ImpulseAcross;
	if( !Impulse.isZero() )
	{
		NpWheelImpulse( Actor, Impulse, Point );
		if( Other )
		{
			PxRigidBodyExt::addForceAtPos( *Other, -Impulse, Point, PxForceMode::eIMPULSE, true );
		}
	}

	bContact = true;
	ContactShape = HitShape;
	Contact.contactPoint = P2N(Point);
	Contact.contactNormal = P2N(Normal);
	Contact.longitudalDirection = P2N(AlongGround);
	Contact.lateralDirection = P2N(AcrossGround);
	Contact.contactForce = Load;
	Contact.longitudalSlip = SlipAlong;
	Contact.lateralSlip = SlipAcross;
	Contact.longitudalImpulse = ImpulseAlong;
	Contact.lateralImpulse = ImpulseAcross;
	Contact.otherShapeMaterialIndex = HitShape->Material;
	Contact.contactPosition = PxMax( RowDistance, Radius );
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

void NxWheelShape::setRadius( NxReal Radius )			{ NpWheel(this)->Desc.radius = Radius; }
NxReal NxWheelShape::getRadius() const					{ return NpWheel(this)->Desc.radius; }
void NxWheelShape::setSuspensionTravel( NxReal Travel )	{ NpWheel(this)->Desc.suspensionTravel = Travel; }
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
