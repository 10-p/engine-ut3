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
:	NpShape( InActor, NX_SHAPE_WHEEL ), Desc(InDesc), AxleSpeed(0.0f), bContact(false), ContactShape(0)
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
	if( !Actor->CanMove() || Dt <= 0.0f )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const NxReal InvWheelMass = Desc.inverseWheelMass > 0.0f ? Desc.inverseWheelMass : 1.0f;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;

	// the motor and the brake turn the wheel whether it stands on something or not
	if( !bSpeedOverride )
	{
		AxleSpeed += Desc.motorTorque * InvWheelMass * Dt;
		const NxReal Braking = ::fabsf(Desc.brakeTorque) * InvWheelMass * Dt;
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
	PxRigidDynamic* Other = (HitActor && HitActor->CanMove()) ? HitActor->Dyn : 0;
	const PxVec3 OtherVel = (HitActor && HitActor->Dyn) ? PxRigidBodyExt::getVelocityAtPos( *HitActor->Dyn, Point ) : PxVec3(0.0f);
	const PxVec3 RelVel = PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - OtherVel;

	// Suspension. Compression is how far the wheel is pushed up from hanging at the end of its travel.
	//
	// The law is fitted to what PhysX 2.7 gave back for a Scorpion at rest and while it settled (the record of
	// UT3PhysTest.cpp): its force is the spring and damper numbers times the square root of the body's mass per
	// wheel, and the spring is at rest a little past the end of the travel, by about two thirds of the target
	// value's share of it. See docs/porting/analysis/physx-layer.md.
	const PxReal Compression = Travel - PxMax( Buffer.block.distance - Radius, 0.0f );
	const PxVec3 SpringDir = (Desc.wheelFlags & NX_WF_WHEEL_AXIS_CONTACT_NORMAL) ? Normal : Up;
	const PxReal Closing = -RelVel.dot(SpringDir);
	const PxReal WheelCount = (PxReal)(Actor->Wheels.empty() ? 1 : Actor->Wheels.size());
	const PxReal Scale = (Desc.wheelFlags & NX_WF_UNSCALED_SPRING_BEHAVIOR) ? PxSqrt( Body->getMass() / WheelCount ) : Body->getMass() / WheelCount;
	PxReal Load = Scale * (Desc.suspension.spring * (Compression + 0.65f * Desc.suspension.targetValue * Travel) + Desc.suspension.damper * Closing);
	if( Load < 0.0f )
	{
		Load = 0.0f;
	}
	// a suspension pushed past its end holds like a stop: the body's approach is taken up within the step
	if( Buffer.block.distance < Radius && Closing > 0.0f )
	{
		const PxReal Stop = Closing * NpEffectiveMass( Body, Point, SpringDir ) / Dt;
		if( Stop > Load )
		{
			Load = Stop;
		}
	}
	if( Load > 0.0f )
	{
		PxRigidBodyExt::addForceAtPos( *Body, SpringDir * Load, Point, PxForceMode::eFORCE, true );
		if( Other )
		{
			PxRigidBodyExt::addForceAtPos( *Other, SpringDir * -Load, Point, PxForceMode::eFORCE, true );
		}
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
	const PxReal Rim = AxleSpeed * Radius;

	// Slip: along, the rim's speed against the ground's as a share of the faster; across, the angle of the motion.
	const PxReal Fastest = PxMax( PxMax( ::fabsf(SpeedAlong), ::fabsf(Rim) ), 0.01f );
	const PxReal SlipAlong = (Rim - SpeedAlong) / Fastest;
	const PxReal SlipAcross = ::atan2f( SpeedAcross, PxMax( ::fabsf(SpeedAlong), 0.01f ) );

	const bool bClamped = (Desc.wheelFlags & NX_WF_CLAMPED_FRICTION) != 0;
	const PxReal MaxAlong = ::fabsf( Desc.longitudalTireForceFunction.hermiteEval( (Desc.wheelFlags & NX_WF_INPUT_LNG_SLIPVELOCITY) ? (Rim - SpeedAlong) : SlipAlong ) )
		* (bClamped ? Load : Desc.longitudalTireForceFunction.stiffnessFactor) * Dt;
	const PxReal MaxAcross = ::fabsf( Desc.lateralTireForceFunction.hermiteEval( (Desc.wheelFlags & NX_WF_INPUT_LAT_SLIPVELOCITY) ? SpeedAcross : SlipAcross ) )
		* (bClamped ? Load : Desc.lateralTireForceFunction.stiffnessFactor) * Dt;

	// Across: the impulse that would stop the sideways motion, as far as the tire holds.
	PxReal ImpulseAcross = -SpeedAcross * NpEffectiveMass( Body, Point, AcrossGround );
	ImpulseAcross = PxClamp( ImpulseAcross, -MaxAcross, MaxAcross );

	// Along: the impulse that would bring rim and ground to one speed, shared between the wheel's spin and the body.
	PxReal ImpulseAlong = 0.0f;
	const PxReal BodyMass = NpEffectiveMass( Body, Point, AlongGround );
	if( bSpeedOverride )
	{
		ImpulseAlong = (Rim - SpeedAlong) * BodyMass;
		ImpulseAlong = PxClamp( ImpulseAlong, -MaxAlong, MaxAlong );
	}
	else
	{
		const PxReal Denominator = (BodyMass > 0.0f ? 1.0f / BodyMass : 0.0f) + Radius * Radius * InvWheelMass;
		ImpulseAlong = Denominator > 1.0e-12f ? (Rim - SpeedAlong) / Denominator : 0.0f;
		ImpulseAlong = PxClamp( ImpulseAlong, -MaxAlong, MaxAlong );
		AxleSpeed -= ImpulseAlong * Radius * InvWheelMass;
	}

	const PxVec3 Impulse = AlongGround * ImpulseAlong + AcrossGround * ImpulseAcross;
	if( !Impulse.isZero() )
	{
		PxRigidBodyExt::addForceAtPos( *Body, Impulse, Point, PxForceMode::eIMPULSE, true );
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
	Contact.contactPosition = Buffer.block.distance - Radius;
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
