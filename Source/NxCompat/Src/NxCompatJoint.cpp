/*=============================================================================
	NxCompatJoint.cpp: the six-degree-of-freedom joint on PhysX 3.4's, and two things PhysX 3.4 has no object for,
	kept by forces of the layer's own: the pulley joint and the spring-and-damper effector.
=============================================================================*/

#include "NxCompatInternal.h"

/** A joint frame from PhysX 2's anchor, axis (the frame's x) and normal (its y). */
static PxTransform NpJointFrame( const NxVec3& Anchor, const NxVec3& Axis, const NxVec3& Normal )
{
	PxVec3 X = N2P(Axis);
	if( X.normalize() < 1.0e-6f )
	{
		X = PxVec3( 1.0f, 0.0f, 0.0f );
	}
	PxVec3 Y = N2P(Normal);
	Y -= X * Y.dot(X);
	if( Y.normalize() < 1.0e-6f )
	{
		Y = ::fabsf(X.x) < 0.7f ? PxVec3( 1.0f, 0.0f, 0.0f ) : PxVec3( 0.0f, 1.0f, 0.0f );
		Y -= X * Y.dot(X);
		Y.normalize();
	}
	const PxVec3 Z = X.cross(Y);
	PxQuat q( PxMat33( X, Y, Z ) );
	q.normalize();
	return PxTransform( N2P(Anchor), q );
}

static PxD6Motion::Enum NpMotion( NxD6JointMotion Motion )
{
	return Motion == NX_D6JOINT_MOTION_LOCKED ? PxD6Motion::eLOCKED : Motion == NX_D6JOINT_MOTION_LIMITED ? PxD6Motion::eLIMITED : PxD6Motion::eFREE;
}

/** A drive: PhysX 2's spring acts when its position bit is set, its damping when its velocity bit is. */
static PxD6JointDrive NpDrive( const NxJointDriveDesc& Drive )
{
	const PxReal Spring = (Drive.driveType & NX_D6JOINT_DRIVE_POSITION) ? PxMax( Drive.spring, 0.0f ) : 0.0f;
	const PxReal Damping = (Drive.driveType & NX_D6JOINT_DRIVE_VELOCITY) ? PxMax( Drive.damping, 0.0f ) : 0.0f;
	const PxReal Limit = (Drive.forceLimit > 0.0f && Drive.forceLimit < PX_MAX_F32) ? Drive.forceLimit : PX_MAX_F32;
	return PxD6JointDrive( Spring, Damping, Limit, false );
}

static inline PxReal NpClampAngle( PxReal Angle, PxReal Low, PxReal High )
{
	return Angle < Low ? Low : (Angle > High ? High : Angle);
}

void NpD6Joint::Apply()
{
	const PxTransform Frame0 = NpJointFrame( Desc.localAnchor[0], Desc.localAxis[0], Desc.localNormal[0] );
	const PxTransform Frame1 = NpJointFrame( Desc.localAnchor[1], Desc.localAxis[1], Desc.localNormal[1] );
	Actors[0] = Np( Desc.actor[0] );
	Actors[1] = Np( Desc.actor[1] );
	if( !D6 )
	{
		D6 = PxD6JointCreate( *GNp.Physics, Actors[0] ? Actors[0]->Px : 0, Frame0, Actors[1] ? Actors[1]->Px : 0, Frame1 );
		Px = D6;
		if( !D6 )
		{
			return;
		}
		D6->userData = this;
	}
	else
	{
		D6->setLocalPose( PxJointActorIndex::eACTOR0, Frame0 );
		D6->setLocalPose( PxJointActorIndex::eACTOR1, Frame1 );
	}

	NxD6JointMotion Linear[3] = { Desc.xMotion, Desc.yMotion, Desc.zMotion };
	const bool bLinearLimited = Desc.xMotion == NX_D6JOINT_MOTION_LIMITED || Desc.yMotion == NX_D6JOINT_MOTION_LIMITED || Desc.zMotion == NX_D6JOINT_MOTION_LIMITED;
	if( bLinearLimited && Desc.linearLimit.value < 1.0e-4f )
	{
		// a limit of no size is a lock
		for( int i=0; i<3; i++ )
		{
			if( Linear[i] == NX_D6JOINT_MOTION_LIMITED )
			{
				Linear[i] = NX_D6JOINT_MOTION_LOCKED;
			}
		}
	}
	else if( bLinearLimited )
	{
		if( Desc.linearLimit.spring > 0.0f )
		{
			D6->setLinearLimit( PxJointLinearLimit( Desc.linearLimit.value, PxSpring( Desc.linearLimit.spring, PxMax( Desc.linearLimit.damping, 0.0f ) ) ) );
		}
		else
		{
			PxJointLinearLimit Limit( GNp.Physics->getTolerancesScale(), Desc.linearLimit.value );
			Limit.restitution = NpClampAngle( Desc.linearLimit.restitution, 0.0f, 1.0f );
			D6->setLinearLimit(Limit);
		}
	}
	D6->setMotion( PxD6Axis::eX, NpMotion( Linear[0] ) );
	D6->setMotion( PxD6Axis::eY, NpMotion( Linear[1] ) );
	D6->setMotion( PxD6Axis::eZ, NpMotion( Linear[2] ) );

	const PxReal MaxAngle = PxPi - 0.02f;
	if( Desc.twistMotion == NX_D6JOINT_MOTION_LIMITED )
	{
		PxReal Low = NpClampAngle( Desc.twistLimit.low.value, -MaxAngle, MaxAngle );
		PxReal High = NpClampAngle( Desc.twistLimit.high.value, -MaxAngle, MaxAngle );
		if( High - Low < 0.002f )
		{
			const PxReal Mid = 0.5f * (High + Low);
			Low = Mid - 0.001f;
			High = Mid + 0.001f;
		}
		const NxReal Spring = PxMax( Desc.twistLimit.low.spring, Desc.twistLimit.high.spring );
		if( Spring > 0.0f )
		{
			D6->setTwistLimit( PxJointAngularLimitPair( Low, High, PxSpring( Spring, PxMax( PxMax( Desc.twistLimit.low.damping, Desc.twistLimit.high.damping ), 0.0f ) ) ) );
		}
		else
		{
			PxJointAngularLimitPair Limit( Low, High );
			Limit.restitution = NpClampAngle( Desc.twistLimit.high.restitution, 0.0f, 1.0f );
			D6->setTwistLimit(Limit);
		}
	}
	D6->setMotion( PxD6Axis::eTWIST, NpMotion( Desc.twistMotion ) );

	if( Desc.swing1Motion == NX_D6JOINT_MOTION_LIMITED || Desc.swing2Motion == NX_D6JOINT_MOTION_LIMITED )
	{
		// (a swing that is not limited has the widest angle a cone can have)
		const PxReal Y = Desc.swing1Motion == NX_D6JOINT_MOTION_LIMITED ? NpClampAngle( Desc.swing1Limit.value, 0.01f, MaxAngle ) : MaxAngle;
		const PxReal Z = Desc.swing2Motion == NX_D6JOINT_MOTION_LIMITED ? NpClampAngle( Desc.swing2Limit.value, 0.01f, MaxAngle ) : MaxAngle;
		const NxReal Spring = PxMax( Desc.swing1Limit.spring, Desc.swing2Limit.spring );
		if( Spring > 0.0f )
		{
			D6->setSwingLimit( PxJointLimitCone( Y, Z, PxSpring( Spring, PxMax( PxMax( Desc.swing1Limit.damping, Desc.swing2Limit.damping ), 0.0f ) ) ) );
		}
		else
		{
			PxJointLimitCone Limit( Y, Z );
			Limit.restitution = NpClampAngle( Desc.swing1Limit.restitution, 0.0f, 1.0f );
			D6->setSwingLimit(Limit);
		}
	}
	D6->setMotion( PxD6Axis::eSWING1, NpMotion( Desc.swing1Motion ) );
	D6->setMotion( PxD6Axis::eSWING2, NpMotion( Desc.swing2Motion ) );

	D6->setDrive( PxD6Drive::eX, NpDrive( Desc.xDrive ) );
	D6->setDrive( PxD6Drive::eY, NpDrive( Desc.yDrive ) );
	D6->setDrive( PxD6Drive::eZ, NpDrive( Desc.zDrive ) );
	const PxD6JointDrive None( 0.0f, 0.0f, PX_MAX_F32, false );
	if( Desc.flags & NX_D6JOINT_SLERP_DRIVE )
	{
		D6->setDrive( PxD6Drive::eSLERP, NpDrive( Desc.slerpDrive ) );
		D6->setDrive( PxD6Drive::eSWING, None );
		D6->setDrive( PxD6Drive::eTWIST, None );
	}
	else
	{
		D6->setDrive( PxD6Drive::eSLERP, None );
		D6->setDrive( PxD6Drive::eSWING, NpDrive( Desc.swingDrive ) );
		D6->setDrive( PxD6Drive::eTWIST, NpDrive( Desc.twistDrive ) );
	}
	NxQuat q = Desc.driveOrientation;
	q.normalize();
	D6->setDrivePosition( PxTransform( N2P( Desc.drivePosition ), N2P(q) ) );
	D6->setDriveVelocity( N2P( Desc.driveLinearVelocity ), N2P( Desc.driveAngularVelocity ) );

	D6->setConstraintFlag( PxConstraintFlag::eCOLLISION_ENABLED, (Desc.jointFlags & NX_JF_COLLISION_ENABLED) != 0 );
	if( Desc.projectionMode != NX_JPM_NONE )
	{
		D6->setProjectionLinearTolerance( PxMax( Desc.projectionDistance, 1.0e-3f ) );
		D6->setProjectionAngularTolerance( NpClampAngle( Desc.projectionAngle, 1.0e-3f, PxPi ) );
		D6->setConstraintFlag( PxConstraintFlag::ePROJECTION, true );
	}
	else
	{
		D6->setConstraintFlag( PxConstraintFlag::ePROJECTION, false );
	}
	D6->setBreakForce( Desc.maxForce > 0.0f && Desc.maxForce < PX_MAX_F32 ? Desc.maxForce : PX_MAX_F32, Desc.maxTorque > 0.0f && Desc.maxTorque < PX_MAX_F32 ? Desc.maxTorque : PX_MAX_F32 );
}

NxJoint* NxScene::createJoint( const NxJointDesc& InDesc )
{
	NpScene* S = Np(this);
	if( InDesc.getType() == NX_JOINT_D6 )
	{
		NpD6Joint* Joint = new NpD6Joint(S);
		Joint->Desc = static_cast<const NxD6JointDesc&>(InDesc);
		Joint->userData = InDesc.userData;
		Joint->Name = InDesc.name;
		Joint->Apply();
		if( !Joint->D6 )
		{
			delete Joint;
			return 0;
		}
		S->Joints.push_back(Joint);
		S->NumJointsMade++;
		return Joint;
	}
	if( InDesc.getType() == NX_JOINT_PULLEY )
	{
		NpPulleyJoint* Joint = new NpPulleyJoint(S);
		Joint->Desc = static_cast<const NxPulleyJointDesc&>(InDesc);
		Joint->userData = InDesc.userData;
		Joint->Name = InDesc.name;
		Joint->Actors[0] = Np( InDesc.actor[0] );
		Joint->Actors[1] = Np( InDesc.actor[1] );
		S->Joints.push_back(Joint);
		return Joint;
	}
	return 0;
}

void NxScene::releaseJoint( NxJoint& InJoint )
{
	NpScene* S = Np(this);
	NpJoint* Joint = Np(&InJoint);
	for( size_t i=0; i<S->Joints.size(); i++ )
	{
		if( S->Joints[i] == Joint )
		{
			S->Joints.erase( S->Joints.begin() + i );
			break;
		}
	}
	if( Joint->Px )
	{
		Joint->Px->userData = 0;
		Joint->Px->release();
	}
	delete Joint;
}

void NxJoint::getActors( NxActor** Actor0, NxActor** Actor1 )
{
	NpJoint* J = Np(this);
	*Actor0 = J->Actors[0];
	*Actor1 = J->Actors[1];
}

void NxJoint::setActors( NxActor* Actor0, NxActor* Actor1 )
{
	NpJoint* J = Np(this);
	J->Actors[0] = Np(Actor0);
	J->Actors[1] = Np(Actor1);
	if( J->Px )
	{
		J->Px->setActors( Actor0 ? J->Actors[0]->Px : 0, Actor1 ? J->Actors[1]->Px : 0 );
	}
}

NxJointState NxJoint::getState()
{
	NpJoint* J = Np(this);
	if( J->bBroken || (J->Px && (J->Px->getConstraintFlags() & PxConstraintFlag::eBROKEN)) )
	{
		return NX_JS_BROKEN;
	}
	return NX_JS_SIMULATING;
}

void NxJoint::setBreakable( NxReal MaxForce, NxReal MaxTorque )
{
	NpJoint* J = Np(this);
	if( J->Px )
	{
		J->Px->setBreakForce( MaxForce > 0.0f && MaxForce < PX_MAX_F32 ? MaxForce : PX_MAX_F32, MaxTorque > 0.0f && MaxTorque < PX_MAX_F32 ? MaxTorque : PX_MAX_F32 );
	}
}

void NxJoint::getBreakable( NxReal& MaxForce, NxReal& MaxTorque )
{
	NpJoint* J = Np(this);
	MaxForce = MaxTorque = NX_MAX_REAL;
	if( J->Px )
	{
		J->Px->getBreakForce( MaxForce, MaxTorque );
	}
}

NxJointType NxJoint::getType() const				{ return Np(this)->Type; }
const char* NxJoint::getName() const				{ return Np(this)->Name; }
void NxJoint::setName( const char* Name )			{ Np(this)->Name = Name; }
NxScene& NxJoint::getScene() const					{ return *Np(this)->Scene; }
NxD6Joint* NxJoint::isD6Joint()						{ return Np(this)->Type == NX_JOINT_D6 ? static_cast<NxD6Joint*>(this) : 0; }
NxPulleyJoint* NxJoint::isPulleyJoint()				{ return Np(this)->Type == NX_JOINT_PULLEY ? static_cast<NxPulleyJoint*>(this) : 0; }

/** The joint's descriptor base: where its anchors and axes are kept. */
static NxJointDesc& NpDescOf( NpJoint* J )
{
	if( J->Type == NX_JOINT_D6 )
	{
		return static_cast<NpD6Joint*>(J)->Desc;
	}
	return static_cast<NpPulleyJoint*>(J)->Desc;
}

NxVec3 NxJoint::getGlobalAnchor() const
{
	NpJoint* J = const_cast<NpJoint*>( Np(this) );
	const NxJointDesc& Desc = NpDescOf(J);
	// (the second actor's anchor: the two coincide while the joint holds)
	if( J->Actors[1] )
	{
		return J->Actors[1]->getGlobalPose() * Desc.localAnchor[1];
	}
	return Desc.localAnchor[1];
}

NxVec3 NxJoint::getGlobalAxis() const
{
	NpJoint* J = const_cast<NpJoint*>( Np(this) );
	const NxJointDesc& Desc = NpDescOf(J);
	if( J->Actors[1] )
	{
		return J->Actors[1]->getGlobalPose().M * Desc.localAxis[1];
	}
	return Desc.localAxis[1];
}

void NxJoint::setGlobalAnchor( const NxVec3& Anchor )
{
	NpJoint* J = Np(this);
	NxJointDesc& Desc = NpDescOf(J);
	Desc.actor[0] = J->Actors[0];
	Desc.actor[1] = J->Actors[1];
	Desc.setGlobalAnchor(Anchor);
	if( J->Type == NX_JOINT_D6 )
	{
		static_cast<NpD6Joint*>(J)->Apply();
	}
}

void NxJoint::setGlobalAxis( const NxVec3& Axis )
{
	NpJoint* J = Np(this);
	NxJointDesc& Desc = NpDescOf(J);
	Desc.actor[0] = J->Actors[0];
	Desc.actor[1] = J->Actors[1];
	Desc.setGlobalAxis(Axis);
	if( J->Type == NX_JOINT_D6 )
	{
		static_cast<NpD6Joint*>(J)->Apply();
	}
}

static inline NpD6Joint* NpD6( NxD6Joint* Joint )
{
	return static_cast<NpD6Joint*>( Np( static_cast<NxJoint*>(Joint) ) );
}

void NxD6Joint::saveToDesc( NxD6JointDesc& OutDesc )
{
	NpD6Joint* J = NpD6(this);
	OutDesc = J->Desc;
	OutDesc.actor[0] = J->Actors[0];
	OutDesc.actor[1] = J->Actors[1];
	OutDesc.userData = userData;
}

void NxD6Joint::loadFromDesc( const NxD6JointDesc& InDesc )
{
	NpD6Joint* J = NpD6(this);
	NpActor* Old0 = J->Actors[0];
	NpActor* Old1 = J->Actors[1];
	J->Desc = InDesc;
	// (a joint keeps its actors)
	J->Desc.actor[0] = Old0;
	J->Desc.actor[1] = Old1;
	J->Apply();
}

void NxD6Joint::setDrivePosition( const NxVec3& Position )
{
	NpD6Joint* J = NpD6(this);
	J->Desc.drivePosition = Position;
	NxQuat q = J->Desc.driveOrientation;
	q.normalize();
	J->D6->setDrivePosition( PxTransform( N2P(Position), N2P(q) ) );
}

void NxD6Joint::setDriveOrientation( const NxQuat& Orientation )
{
	NpD6Joint* J = NpD6(this);
	J->Desc.driveOrientation = Orientation;
	NxQuat q = Orientation;
	q.normalize();
	J->D6->setDrivePosition( PxTransform( N2P( J->Desc.drivePosition ), N2P(q) ) );
}

void NxD6Joint::setDriveLinearVelocity( const NxVec3& LinVel )
{
	NpD6Joint* J = NpD6(this);
	J->Desc.driveLinearVelocity = LinVel;
	J->D6->setDriveVelocity( N2P(LinVel), N2P( J->Desc.driveAngularVelocity ) );
}

void NxD6Joint::setDriveAngularVelocity( const NxVec3& AngVel )
{
	NpD6Joint* J = NpD6(this);
	J->Desc.driveAngularVelocity = AngVel;
	J->D6->setDriveVelocity( N2P( J->Desc.driveLinearVelocity ), N2P(AngVel) );
}

/*-----------------------------------------------------------------------------
	The pulley joint: a rope from one body over two fixed pulleys to the other. The rope's length (the first
	part plus the second times the ratio) is held by a stiff spring that only pulls, unless the joint is rigid.
-----------------------------------------------------------------------------*/

static inline NpPulleyJoint* NpPulley( NxPulleyJoint* Joint )
{
	return static_cast<NpPulleyJoint*>( Np( static_cast<NxJoint*>(Joint) ) );
}

void NxPulleyJoint::loadFromDesc( const NxPulleyJointDesc& InDesc )
{
	NpPulleyJoint* J = NpPulley(this);
	NpActor* Old0 = J->Actors[0];
	NpActor* Old1 = J->Actors[1];
	J->Desc = InDesc;
	J->Desc.actor[0] = Old0;
	J->Desc.actor[1] = Old1;
}

void NxPulleyJoint::saveToDesc( NxPulleyJointDesc& OutDesc )
{
	NpPulleyJoint* J = NpPulley(this);
	OutDesc = J->Desc;
	OutDesc.actor[0] = J->Actors[0];
	OutDesc.actor[1] = J->Actors[1];
}

void NpPulleyJoint::Step( NxReal Dt )
{
	if( Dt <= 0.0f )
	{
		return;
	}
	PxVec3 Anchor[2], Dir[2], Vel[2];
	PxReal Length[2];
	for( int i=0; i<2; i++ )
	{
		Anchor[i] = Actors[i] ? Actors[i]->Px->getGlobalPose().transform( N2P( Desc.localAnchor[i] ) ) : N2P( Desc.localAnchor[i] );
		Dir[i] = N2P( Desc.pulley[i] ) - Anchor[i];
		Length[i] = Dir[i].normalize();
		Vel[i] = (Actors[i] && Actors[i]->Dyn) ? PxRigidBodyExt::getVelocityAtPos( *Actors[i]->Dyn, Anchor[i] ) : PxVec3(0.0f);
	}
	const PxReal Ratio = Desc.ratio > 0.0f ? Desc.ratio : 1.0f;
	const PxReal Stretch = Length[0] + Length[1] * Ratio - Desc.distance;
	const bool bRigid = (Desc.flags & NX_PJF_IS_RIGID) != 0;
	if( Stretch <= 0.0f && !bRigid )
	{
		return;
	}
	// the rate at which the rope lengthens, and the mass the rope pulls on
	const PxReal Rate = -(Vel[0].dot(Dir[0]) + Vel[1].dot(Dir[1]) * Ratio);
	PxReal InvMass = 0.0f;
	for( int i=0; i<2; i++ )
	{
		if( Actors[i] && Actors[i]->CanMove() )
		{
			InvMass += Actors[i]->Dyn->getInvMass() * (i ? Ratio * Ratio : 1.0f);
		}
	}
	if( InvMass <= 0.0f )
	{
		return;
	}
	// critically damped towards the rope's length over a few steps, softened by the joint's stiffness
	const PxReal Stiffness = Desc.stiffness > 0.0f ? PxMin( Desc.stiffness, 1.0f ) : 1.0f;
	PxReal Tension = Stiffness * (Stretch * 0.2f / Dt + Rate) / (InvMass * Dt);
	if( Tension < 0.0f && !bRigid )
	{
		return;
	}
	for( int i=0; i<2; i++ )
	{
		if( Actors[i] && Actors[i]->CanMove() )
		{
			PxRigidBodyExt::addForceAtPos( *Actors[i]->Dyn, Dir[i] * Tension * (i ? Ratio : 1.0f), Anchor[i], PxForceMode::eFORCE, true );
		}
	}
}

/*-----------------------------------------------------------------------------
	The spring-and-damper effector: a force along the line between a point of one actor and a point of another,
	from how far apart they are and how fast they part.
-----------------------------------------------------------------------------*/

NxSpringAndDamperEffector* NxScene::createSpringAndDamperEffector( const NxSpringAndDamperEffectorDesc& InDesc )
{
	NpScene* S = Np(this);
	NpEffector* Effector = new NpEffector(S);
	Effector->Desc = InDesc;
	Effector->userData = InDesc.userData;
	Effector->setBodies( InDesc.body1, InDesc.pos1, InDesc.body2, InDesc.pos2 );
	S->Effectors.push_back(Effector);
	return Effector;
}

void NxScene::releaseEffector( NxSpringAndDamperEffector& InEffector )
{
	NpScene* S = Np(this);
	NpEffector* Effector = static_cast<NpEffector*>(&InEffector);
	for( size_t i=0; i<S->Effectors.size(); i++ )
	{
		if( S->Effectors[i] == Effector )
		{
			S->Effectors.erase( S->Effectors.begin() + i );
			break;
		}
	}
	delete Effector;
}

NxScene& NxSpringAndDamperEffector::getScene() const	{ return *static_cast<const NpEffector*>(this)->Scene; }

void NxSpringAndDamperEffector::saveToDesc( NxSpringAndDamperEffectorDesc& OutDesc )
{
	OutDesc = static_cast<NpEffector*>(this)->Desc;
}

void NxSpringAndDamperEffector::setBodies( NxActor* Body1, const NxVec3& Global1, NxActor* Body2, const NxVec3& Global2 )
{
	NpEffector* E = static_cast<NpEffector*>(this);
	E->Desc.body1 = Body1;
	E->Desc.body2 = Body2;
	E->Desc.pos1 = Global1;
	E->Desc.pos2 = Global2;
	E->Local1 = Body1 ? Np(Body1)->Px->getGlobalPose().transformInv( N2P(Global1) ) : N2P(Global1);
	E->Local2 = Body2 ? Np(Body2)->Px->getGlobalPose().transformInv( N2P(Global2) ) : N2P(Global2);
}

void NxSpringAndDamperEffector::setLinearSpring( NxReal DistCompressSaturate, NxReal DistRelaxed, NxReal DistStretchSaturate, NxReal MaxCompressForce, NxReal MaxStretchForce )
{
	NxSpringAndDamperEffectorDesc& D = static_cast<NpEffector*>(this)->Desc;
	D.springDistCompressSaturate = DistCompressSaturate;
	D.springDistRelaxed = DistRelaxed;
	D.springDistStretchSaturate = DistStretchSaturate;
	D.springMaxCompressForce = MaxCompressForce;
	D.springMaxStretchForce = MaxStretchForce;
}

void NxSpringAndDamperEffector::getLinearSpring( NxReal& DistCompressSaturate, NxReal& DistRelaxed, NxReal& DistStretchSaturate, NxReal& MaxCompressForce, NxReal& MaxStretchForce )
{
	const NxSpringAndDamperEffectorDesc& D = static_cast<NpEffector*>(this)->Desc;
	DistCompressSaturate = D.springDistCompressSaturate;
	DistRelaxed = D.springDistRelaxed;
	DistStretchSaturate = D.springDistStretchSaturate;
	MaxCompressForce = D.springMaxCompressForce;
	MaxStretchForce = D.springMaxStretchForce;
}

void NxSpringAndDamperEffector::setLinearDamper( NxReal VelCompressSaturate, NxReal VelStretchSaturate, NxReal MaxCompressForce, NxReal MaxStretchForce )
{
	NxSpringAndDamperEffectorDesc& D = static_cast<NpEffector*>(this)->Desc;
	D.damperVelCompressSaturate = VelCompressSaturate;
	D.damperVelStretchSaturate = VelStretchSaturate;
	D.damperMaxCompressForce = MaxCompressForce;
	D.damperMaxStretchForce = MaxStretchForce;
}

void NxSpringAndDamperEffector::getLinearDamper( NxReal& VelCompressSaturate, NxReal& VelStretchSaturate, NxReal& MaxCompressForce, NxReal& MaxStretchForce )
{
	const NxSpringAndDamperEffectorDesc& D = static_cast<NpEffector*>(this)->Desc;
	VelCompressSaturate = D.damperVelCompressSaturate;
	VelStretchSaturate = D.damperVelStretchSaturate;
	MaxCompressForce = D.damperMaxCompressForce;
	MaxStretchForce = D.damperMaxStretchForce;
}

void NpEffector::Step()
{
	NpActor* A = Np( Desc.body1 );
	NpActor* B = Np( Desc.body2 );
	const PxVec3 P1 = A ? A->Px->getGlobalPose().transform(Local1) : Local1;
	const PxVec3 P2 = B ? B->Px->getGlobalPose().transform(Local2) : Local2;
	PxVec3 Dir = P2 - P1;
	const PxReal Distance = Dir.normalize();
	if( Distance < 1.0e-6f )
	{
		return;
	}
	// the spring: nothing at the relaxed distance, rising in a line to its most at the saturation distances
	PxReal Force = 0.0f;
	if( Distance > Desc.springDistRelaxed )
	{
		const PxReal Range = Desc.springDistStretchSaturate - Desc.springDistRelaxed;
		const PxReal t = Range > 1.0e-6f ? PxMin( (Distance - Desc.springDistRelaxed) / Range, 1.0f ) : 1.0f;
		Force = t * Desc.springMaxStretchForce;
	}
	else
	{
		const PxReal Range = Desc.springDistRelaxed - Desc.springDistCompressSaturate;
		const PxReal t = Range > 1.0e-6f ? PxMin( (Desc.springDistRelaxed - Distance) / Range, 1.0f ) : 1.0f;
		Force = -t * Desc.springMaxCompressForce;
	}
	// the damper: against the speed at which the points part or close
	const PxVec3 V1 = (A && A->Dyn) ? PxRigidBodyExt::getVelocityAtPos( *A->Dyn, P1 ) : PxVec3(0.0f);
	const PxVec3 V2 = (B && B->Dyn) ? PxRigidBodyExt::getVelocityAtPos( *B->Dyn, P2 ) : PxVec3(0.0f);
	const PxReal Speed = (V2 - V1).dot(Dir);
	if( Speed > 0.0f && Desc.damperVelStretchSaturate > 1.0e-6f )
	{
		Force += PxMin( Speed / Desc.damperVelStretchSaturate, 1.0f ) * Desc.damperMaxStretchForce;
	}
	else if( Speed < 0.0f && Desc.damperVelCompressSaturate > 1.0e-6f )
	{
		Force -= PxMin( -Speed / Desc.damperVelCompressSaturate, 1.0f ) * Desc.damperMaxCompressForce;
	}
	// a positive force pulls the points together
	if( A && A->CanMove() )
	{
		PxRigidBodyExt::addForceAtPos( *A->Dyn, Dir * Force, P1, PxForceMode::eFORCE, true );
	}
	if( B && B->CanMove() )
	{
		PxRigidBodyExt::addForceAtPos( *B->Dyn, Dir * -Force, P2, PxForceMode::eFORCE, true );
	}
}
