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

/**
 * A drive as PhysX 2.7 runs it, given to PhysX 3.4 as the spring and damper that leave the same velocity after a step.
 *
 * Measured on the 2.7.3 library (tools/dev/physcall): a drive with the position bit is a soft row passed over once per
 * solver iteration, and once more after the positions are integrated. With s = h*spring + damping, a = h*K*s (K: what a
 * unit impulse on the row changes of its velocity) and q = 1/(1+a), each pass is v = q*v + (1-q)*target; the target is
 * the drive velocity (only with the velocity bit) less 0.7 of the position error per step, weighted h*spring/s, and
 * the pass after the integration has no position term. The damping acts whatever the velocity bit says. PhysX 3.4
 * solves a spring row once and exactly, so its spring and damper are chosen to give the N passes' result, and the
 * pass after the integration is the layer's (NpD6Joint::PostStep, with the share OutRelax of the way to the target).
 * A drive with the velocity bit alone is a rigid velocity motor, and so is an angular drive with it that is no slerp.
 */
static PxD6JointDrive NpDrive( const NxJointDriveDesc& Drive, bool bVelocityIsRigid, PxReal K, PxU32 Iterations, PxReal Dt, PxReal& OutRelax )
{
	OutRelax = 0.0f;
	const PxReal Limit = (Drive.forceLimit > 0.0f && Drive.forceLimit < PX_MAX_F32) ? Drive.forceLimit : PX_MAX_F32;
	if( (Drive.driveType & NX_D6JOINT_DRIVE_VELOCITY) && (bVelocityIsRigid || !(Drive.driveType & NX_D6JOINT_DRIVE_POSITION)) )
	{
		// held to the target velocity: a damper so strong that one step reaches it
		return PxD6JointDrive( 0.0f, 1.0e6f, Limit, true );
	}
	if( !(Drive.driveType & NX_D6JOINT_DRIVE_POSITION) )
	{
		return PxD6JointDrive( 0.0f, 0.0f, PX_MAX_F32, false );
	}
	const PxReal Spring = PxMax( Drive.spring, 0.0f );
	const PxReal Damping = PxMax( Drive.damping, 0.0f );
	const PxReal S = Dt * Spring + Damping;
	if( S <= 0.0f || K <= 0.0f || Dt <= 0.0f )
	{
		return PxD6JointDrive( 0.0f, 0.0f, PX_MAX_F32, false );
	}
	const PxReal q = 1.0f / (1.0f + Dt * K * S);
	const PxReal qN = PxPow( q, (PxReal)PxMax<PxU32>( Iterations, 1 ) );
	const PxReal ErpOut = 0.7f * Dt * Spring / S;
	const PxReal SOut = (qN > 1.0e-6f ? (1.0f / qN - 1.0f) : 1.0e6f) / (Dt * K);
	OutRelax = 1.0f - q;
	return PxD6JointDrive( ErpOut * SOut / Dt, SOut * (1.0f - ErpOut), Limit, false );
}

/** A body as a joint row sees it: its inverse mass and inverse inertia in the world, scaled by its share in the joint. */
struct NpRowBody
{
	PxRigidDynamic*	Dyn;
	bool			bMoves;
	PxReal			InvMass;
	PxMat33			InvInertia;
	PxVec3			Com;
	PxU32			Iterations;
	PxVec3			LinVel, AngVel;

	NpRowBody( const NpActor* Actor, PxReal Scale )
	{
		Dyn = Actor ? Actor->Dyn : 0;
		bMoves = Actor && Actor->CanMove() && Scale > 0.0f;
		InvMass = 0.0f;
		InvInertia = PxMat33( PxZero );
		Com = PxVec3( 0.0f );
		Iterations = 0;
		LinVel = AngVel = PxVec3( 0.0f );
		if( Dyn )
		{
			const PxTransform Pose = Dyn->getGlobalPose() * Dyn->getCMassLocalPose();
			Com = Pose.p;
			LinVel = Dyn->getLinearVelocity();
			AngVel = Dyn->getAngularVelocity();
			if( Actor->CanMove() )
			{
				PxU32 Pos, Vel;
				Dyn->getSolverIterationCounts( Pos, Vel );
				Iterations = Pos;
			}
			if( bMoves )
			{
				const PxMat33 R( Pose.q );
				InvInertia = R * PxMat33::createDiagonal( Dyn->getMassSpaceInvInertiaTensor() * Scale ) * R.getTranspose();
				InvMass = Dyn->getInvMass() * Scale;
			}
		}
	}
	/** what a unit impulse along Axis at Point changes of the point's velocity along Axis */
	PxReal LinearResponse( const PxVec3& Axis, const PxVec3& Point ) const
	{
		const PxVec3 Arm = (Point - Com).cross( Axis );
		return InvMass + Arm.dot( InvInertia * Arm );
	}
	PxReal AngularResponse( const PxVec3& Axis ) const
	{
		return Axis.dot( InvInertia * Axis );
	}
	PxVec3 PointVelocity( const PxVec3& Point ) const
	{
		return LinVel + AngVel.cross( Point - Com );
	}
	void ApplyLinear( const PxVec3& Impulse, const PxVec3& Point )
	{
		LinVel += Impulse * InvMass;
		AngVel += InvInertia * (Point - Com).cross( Impulse );
	}
	void ApplyAngular( const PxVec3& Impulse )
	{
		AngVel += InvInertia * Impulse;
	}
};

void NpD6Joint::Step( NxReal Dt )
{
	NumRows = 0;
	if( !D6 || bBroken )
	{
		return;
	}
	// Dominance: PhysX 2.7's groups act on joints as on contacts: the body of the lower group is not moved by the
	// other through the joint. PhysX 3.4's groups are for contacts only; a joint has a scale for each body's mass.
	Scale[0] = Scale[1] = 1.0f;
	if( Actors[0] && Actors[1] && Actors[0]->CanMove() && Actors[1]->CanMove() )
	{
		const PxDominanceGroup Group0 = Actors[0]->Px->getDominanceGroup();
		const PxDominanceGroup Group1 = Actors[1]->Px->getDominanceGroup();
		if( Group0 < Group1 )
		{
			Scale[0] = 0.0f;
		}
		else if( Group1 < Group0 )
		{
			Scale[1] = 0.0f;
		}
	}
	if( D6->getInvMassScale0() != Scale[0] || D6->getInvMassScale1() != Scale[1] )
	{
		D6->setInvMassScale0( Scale[0] );
		D6->setInvInertiaScale0( Scale[0] );
		D6->setInvMassScale1( Scale[1] );
		D6->setInvInertiaScale1( Scale[1] );
	}

	// (nothing to set for a joint whose bodies both rest)
	const bool bAwake0 = Actors[0] && Actors[0]->CanMove() && !Actors[0]->Dyn->isSleeping();
	const bool bAwake1 = Actors[1] && Actors[1]->CanMove() && !Actors[1]->Dyn->isSleeping();
	if( !bAwake0 && !bAwake1 )
	{
		return;
	}
	const NxJointDriveDesc* LinearDrives[3] = { &Desc.xDrive, &Desc.yDrive, &Desc.zDrive };
	const NxU32 LinearBits = Desc.xDrive.driveType | Desc.yDrive.driveType | Desc.zDrive.driveType;
	const bool bSlerp = (Desc.flags & NX_D6JOINT_SLERP_DRIVE) != 0;
	const NxU32 AngularBits = bSlerp ? Desc.slerpDrive.driveType : (Desc.swingDrive.driveType | Desc.twistDrive.driveType);
	if( !(LinearBits | AngularBits) )
	{
		return;
	}
	const NpRowBody Body0( Actors[0], Scale[0] );
	const NpRowBody Body1( Actors[1], Scale[1] );
	const PxU32 Iterations = PxMax( Body0.Iterations, Body1.Iterations );
	// the joint's frame on each body, in the world: the drives act along the first body's
	const PxTransform Frame0 = (Actors[0] ? Actors[0]->Px->getGlobalPose() : PxTransform( PxIdentity )) * D6->getLocalPose( PxJointActorIndex::eACTOR0 );
	const PxTransform Frame1 = (Actors[1] ? Actors[1]->Px->getGlobalPose() : PxTransform( PxIdentity )) * D6->getLocalPose( PxJointActorIndex::eACTOR1 );
	const PxMat33 Axes( Frame0.q );
	const PxVec3 LinearTarget = (LinearBits & NX_D6JOINT_DRIVE_VELOCITY) ? N2P( Desc.driveLinearVelocity ) : PxVec3( 0.0f );
	const PxVec3 AngularTarget = (AngularBits & NX_D6JOINT_DRIVE_VELOCITY) ? N2P( Desc.driveAngularVelocity ) : PxVec3( 0.0f );
	PxReal Angular[3];
	PxReal Relax;
	for( int i=0; i<3; i++ )
	{
		const PxReal K = Body0.LinearResponse( Axes[i], Frame0.p ) + Body1.LinearResponse( Axes[i], Frame1.p );
		D6->setDrive( (PxD6Drive::Enum)(PxD6Drive::eX + i), NpDrive( *LinearDrives[i], false, K, Iterations, Dt, Relax ) );
		if( Relax > 0.0f )
		{
			FDriveRow& Row = Rows[NumRows++];
			Row.Axis = Axes[i];
			Row.Relax = Relax;
			Row.Target = (LinearDrives[i]->driveType & NX_D6JOINT_DRIVE_VELOCITY) ? LinearTarget[i] : 0.0f;
			Row.bAngular = false;
			Row.bKept = false;
		}
		Angular[i] = Body0.AngularResponse( Axes[i] ) + Body1.AngularResponse( Axes[i] );
	}
	const PxD6JointDrive None( 0.0f, 0.0f, PX_MAX_F32, false );
	// (a slerp drive that pulls to a pose, with no speed asked for: its own rows)
	if( bSlerp && (Desc.slerpDrive.driveType & NX_D6JOINT_DRIVE_POSITION) && (!(Desc.slerpDrive.driveType & NX_D6JOINT_DRIVE_VELOCITY) || Desc.driveAngularVelocity.isZero()) )
	{
		D6->setDrive( PxD6Drive::eSLERP, None );
		D6->setDrive( PxD6Drive::eSWING, None );
		D6->setDrive( PxD6Drive::eTWIST, None );
		D6->setDriveVelocity( LinearTarget, PxVec3( 0.0f ) );
		StepSlerp( Dt );
		return;
	}
	// which of the three angular axes a drive covers: slerp all, twist the first, swing the other two
	const NxJointDriveDesc* AngularDrives[3] = { bSlerp ? &Desc.slerpDrive : &Desc.twistDrive, bSlerp ? &Desc.slerpDrive : &Desc.swingDrive, bSlerp ? &Desc.slerpDrive : &Desc.swingDrive };
	// A slerp drive with the velocity bit is given as a twist and a swing drive of the same spring (one with the
	// position bit alone has its own rows, StepSlerp).
	D6->setDrive( PxD6Drive::eSLERP, None );
	D6->setDrive( PxD6Drive::eSWING, NpDrive( *AngularDrives[1], !bSlerp, 0.5f * (Angular[1] + Angular[2]), Iterations, Dt, Relax ) );
	D6->setDrive( PxD6Drive::eTWIST, NpDrive( *AngularDrives[0], !bSlerp, Angular[0], Iterations, Dt, Relax ) );
	for( int i=0; i<3; i++ )
	{
		// (each axis's own response for the pass after the step)
		NpDrive( *AngularDrives[i], !bSlerp, Angular[i], Iterations, Dt, Relax );
		if( Relax > 0.0f )
		{
			FDriveRow& Row = Rows[NumRows++];
			Row.Axis = Axes[i];
			Row.Relax = Relax;
			Row.Target = (AngularDrives[i]->driveType & NX_D6JOINT_DRIVE_VELOCITY) ? AngularTarget[i] : 0.0f;
			Row.bAngular = true;
			Row.bKept = false;
		}
	}
	D6->setDriveVelocity( LinearTarget, AngularTarget );
}

/**
 * A slerp drive with the position bit, as the 2.7.3 library runs it (tools/dev/physcall/probes/drive-slerp.cpp):
 * three soft rows like any drive's (NpDrive), one per axis of the frame the drive pulls to. With (v, w) the
 * quaternion of the second body's joint frame in that frame (w not negative), the row of axis e has the error
 * 2 v.e and turns about w e + v x e: the rate of that error. So a row's reach shrinks with the cosine of half the
 * angle about its own axis, which is what tells a slerp drive from a swing drive at large angles.
 * The passes before the bodies move are made here; the pass after it is PostStep's, over the same rows.
 */
void NpD6Joint::StepSlerp( NxReal Dt )
{
	NpRowBody Body0( Actors[0], Scale[0] );
	NpRowBody Body1( Actors[1], Scale[1] );
	const PxU32 Iterations = PxMax<PxU32>( PxMax( Body0.Iterations, Body1.Iterations ), 1 );
	const PxReal Spring = PxMax( Desc.slerpDrive.spring, 0.0f );
	const PxReal Soft = Dt * Spring + PxMax( Desc.slerpDrive.damping, 0.0f );
	if( Soft <= 0.0f || Dt <= 0.0f || (!Body0.bMoves && !Body1.bMoves) )
	{
		return;
	}
	const PxQuat Frame0 = ((Actors[0] ? Actors[0]->Px->getGlobalPose() : PxTransform( PxIdentity )) * D6->getLocalPose( PxJointActorIndex::eACTOR0 )).q;
	const PxQuat Frame1 = ((Actors[1] ? Actors[1]->Px->getGlobalPose() : PxTransform( PxIdentity )) * D6->getLocalPose( PxJointActorIndex::eACTOR1 )).q;
	NxQuat Wanted = Desc.driveOrientation;
	Wanted.normalize();
	const PxQuat Target = Frame0 * N2P(Wanted);
	PxQuat Error = Target.getConjugate() * Frame1;
	if( Error.w < 0.0f )
	{
		Error = -Error;
	}
	const PxVec3 V( Error.x, Error.y, Error.z );
	// what the torques of this step will add to the second body's turning against the first's
	PxVec3 Pending( 0.0f );
	for( int i=0; i<2; i++ )
	{
		NpActor* Actor = Actors[i];
		if( Actor && Actor->CanMove() && !Actor->IsKinematic() && !(Actor->FrameTorque.isZero() && Actor->FrameAngAccel.isZero()) )
		{
			const PxMat33 R( Actor->Dyn->getGlobalPose().q * Actor->Dyn->getCMassLocalPose().q );
			const PxVec3 Change = (R * PxMat33::createDiagonal( Actor->Dyn->getMassSpaceInvInertiaTensor() ) * R.getTranspose() * Actor->FrameTorque + Actor->FrameAngAccel) * Dt;
			Pending += i ? Change : -Change;
		}
	}
	PxReal Response[3], Goal[3];
	const PxU32 First = NumRows;
	for( int i=0; i<3; i++ )
	{
		PxVec3 Unit( 0.0f );
		Unit[i] = 1.0f;
		const PxVec3 Axis = Target.rotate( Unit * Error.w + V.cross(Unit) );
		const PxReal K = Body0.AngularResponse( Axis ) + Body1.AngularResponse( Axis );
		if( K <= 0.0f )
		{
			continue;
		}
		Response[NumRows - First] = K;
		Goal[NumRows - First] = -0.7f * (Dt * Spring / Soft) * 2.0f * V[i] / Dt;
		FDriveRow& Row = Rows[NumRows++];
		Row.Axis = Axis;
		Row.Relax = 1.0f - 1.0f / (1.0f + Dt * K * Soft);
		Row.Target = 0.0f;
		Row.bAngular = true;
		Row.bKept = true;
		Row.Response = K;
		Row.Turn[0] = Body0.InvInertia * Axis;
		Row.Turn[1] = Body1.InvInertia * Axis;
	}
	const PxVec3 Before0 = Body0.AngVel, Before1 = Body1.AngVel;
	for( PxU32 Pass=0; Pass<Iterations; Pass++ )
	{
		for( PxU32 i=First; i<NumRows; i++ )
		{
			const FDriveRow& Row = Rows[i];
			const PxReal Velocity = (Body1.AngVel - Body0.AngVel + Pending).dot( Row.Axis );
			const PxVec3 Impulse = Row.Axis * (Row.Relax * (Goal[i - First] - Velocity) / Response[i - First]);
			Body1.ApplyAngular( Impulse );
			Body0.ApplyAngular( -Impulse );
		}
	}
	if( Body0.bMoves && Body0.AngVel != Before0 )
	{
		Body0.Dyn->setAngularVelocity( Body0.AngVel, true );
	}
	if( Body1.bMoves && Body1.AngVel != Before1 )
	{
		Body1.Dyn->setAngularVelocity( Body1.AngVel, true );
	}
}

bool NpD6Joint::HasSoftLinearLimit() const
{
	const bool bLimited = Desc.xMotion == NX_D6JOINT_MOTION_LIMITED || Desc.yMotion == NX_D6JOINT_MOTION_LIMITED || Desc.zMotion == NX_D6JOINT_MOTION_LIMITED;
	return bLimited && Desc.linearLimit.spring > 0.0f;
}

void NpD6Joint::PostStep( NxReal Dt )
{
	if( !NumRows || !D6 || bBroken )
	{
		return;
	}
	NpRowBody Body0( Actors[0], Scale[0] );
	NpRowBody Body1( Actors[1], Scale[1] );
	const bool bAwake0 = Body0.bMoves && !Body0.Dyn->isSleeping();
	const bool bAwake1 = Body1.bMoves && !Body1.Dyn->isSleeping();
	if( !bAwake0 && !bAwake1 )
	{
		return;
	}
	const PxVec3 Anchor0 = ((Actors[0] ? Actors[0]->Px->getGlobalPose() : PxTransform( PxIdentity )) * D6->getLocalPose( PxJointActorIndex::eACTOR0 )).p;
	const PxVec3 Anchor1 = ((Actors[1] ? Actors[1]->Px->getGlobalPose() : PxTransform( PxIdentity )) * D6->getLocalPose( PxJointActorIndex::eACTOR1 )).p;
	bool bChanged = false;
	for( PxU32 i=0; i<NumRows; i++ )
	{
		const FDriveRow& Row = Rows[i];
		if( Row.bKept )
		{
			// (the library makes this row's last pass with the row as it was before the bodies moved)
			const PxReal Change = Row.Relax * (Row.Target - (Body1.AngVel - Body0.AngVel).dot( Row.Axis )) / Row.Response;
			Body1.AngVel += Row.Turn[1] * Change;
			Body0.AngVel -= Row.Turn[0] * Change;
			bChanged = true;
			continue;
		}
		const PxReal K = Row.bAngular
			? Body0.AngularResponse( Row.Axis ) + Body1.AngularResponse( Row.Axis )
			: Body0.LinearResponse( Row.Axis, Anchor0 ) + Body1.LinearResponse( Row.Axis, Anchor1 );
		if( K <= 0.0f )
		{
			continue;
		}
		// the second body's velocity against the first's along the row
		const PxReal Velocity = Row.bAngular
			? (Body1.AngVel - Body0.AngVel).dot( Row.Axis )
			: (Body1.PointVelocity( Anchor1 ) - Body0.PointVelocity( Anchor0 )).dot( Row.Axis );
		const PxVec3 Impulse = Row.Axis * (Row.Relax * (Row.Target - Velocity) / K);
		if( Row.bAngular )
		{
			Body1.ApplyAngular( Impulse );
			Body0.ApplyAngular( -Impulse );
		}
		else
		{
			Body1.ApplyLinear( Impulse, Anchor1 );
			Body0.ApplyLinear( -Impulse, Anchor0 );
		}
		bChanged = true;
	}
	if( bChanged )
	{
		if( bAwake0 )
		{
			Body0.Dyn->setLinearVelocity( Body0.LinVel, false );
			Body0.Dyn->setAngularVelocity( Body0.AngVel, false );
		}
		if( bAwake1 )
		{
			Body1.Dyn->setLinearVelocity( Body1.LinVel, false );
			Body1.Dyn->setAngularVelocity( Body1.AngVel, false );
		}
	}
}

static inline PxReal NpClampAngle( PxReal Angle, PxReal Low, PxReal High )
{
	return Angle < Low ? Low : (Angle > High ? High : Angle);
}

/** Every axis of a D6 joint locked, as PhysX 2.7 counts them: an angular axis limited to nothing without a spring is locked. */
static bool NpAllLocked( const NxD6JointDesc& Desc )
{
	const NxD6JointMotion Locked = NX_D6JOINT_MOTION_LOCKED, Limited = NX_D6JOINT_MOTION_LIMITED;
	const bool bTwist = Desc.twistMotion == Locked || ( Desc.twistMotion == Limited && Desc.twistLimit.low.value == 0.0f && Desc.twistLimit.high.value == 0.0f
		&& Desc.twistLimit.low.spring == 0.0f && Desc.twistLimit.high.spring == 0.0f );
	const bool bSwing1 = Desc.swing1Motion == Locked || ( Desc.swing1Motion == Limited && Desc.swing1Limit.value == 0.0f && Desc.swing1Limit.spring == 0.0f );
	const bool bSwing2 = Desc.swing2Motion == Locked || ( Desc.swing2Motion == Limited && Desc.swing2Limit.value == 0.0f && Desc.swing2Limit.spring == 0.0f );
	return Desc.xMotion == Locked && Desc.yMotion == Locked && Desc.zMotion == Locked && bTwist && bSwing1 && bSwing2;
}

void NpD6Joint::Apply()
{
	PxTransform Frame0 = NpJointFrame( Desc.localAnchor[0], Desc.localAxis[0], Desc.localNormal[0] );
	PxTransform Frame1 = NpJointFrame( Desc.localAnchor[1], Desc.localAxis[1], Desc.localNormal[1] );
	Actors[0] = Np( Desc.actor[0] );
	Actors[1] = Np( Desc.actor[1] );
	// PhysX 2.7 holds a joint locked in all six axes between two actors at the second body's centre of mass: its anchor
	// is put there and the first's moved by the same step, carried from the second's joint frame into the first's. The
	// linear rows then turn the first body alone (the given anchors are kept for the getters).
	if( Actors[0] && Actors[1] && NpAllLocked( Desc ) )
	{
		const PxVec3 Middle = Actors[1]->Dyn ? Actors[1]->Dyn->getCMassLocalPose().p : PxVec3( 0.0f );
		Frame0.p += Frame0.q.rotate( Frame1.q.rotateInv( Middle - Frame1.p ) );
		Frame1.p = Middle;
	}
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
	// A limit with a spring, of any size, is PhysX's row solved as 2.7.3's soft row (Px1DConstraintFlag::eRELAXED): the
	// library pulls a body towards such a limit softly, a limit of no size too, in each pass with the step's contacts,
	// the pass after the positions move too (PhysX's velocity pass). A hard limit of no size is a lock.
	const bool bSoftLinear = HasSoftLinearLimit();
	for( int i=0; i<3; i++ )
	{
		if( Linear[i] == NX_D6JOINT_MOTION_LIMITED && !bSoftLinear && Desc.linearLimit.value < 1.0e-4f )
		{
			Linear[i] = NX_D6JOINT_MOTION_LOCKED;
		}
	}
	if( bSoftLinear )
	{
		PxJointLinearLimit Limit( PxMax( Desc.linearLimit.value, 1.0e-6f ), PxSpring( Desc.linearLimit.spring, PxMax( Desc.linearLimit.damping, 0.0f ) ) );
		D6->setLinearLimit(Limit);
	}
	else if( bLinearLimited && !bSoftLinear && Desc.linearLimit.value >= 1.0e-4f )
	{
		PxJointLinearLimit Limit( GNp.Physics->getTolerancesScale(), Desc.linearLimit.value );
		Limit.restitution = NpClampAngle( Desc.linearLimit.restitution, 0.0f, 1.0f );
		D6->setLinearLimit(Limit);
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
		const PxReal TwistSpring = PxMax( Desc.twistLimit.low.spring, Desc.twistLimit.high.spring );
		PxJointAngularLimitPair Limit = TwistSpring > 0.0f ? PxJointAngularLimitPair( Low, High, PxSpring( TwistSpring, PxMax( PxMax( Desc.twistLimit.low.damping, Desc.twistLimit.high.damping ), 0.0f ) ) ) : PxJointAngularLimitPair( Low, High );
		Limit.restitution = NpClampAngle( Desc.twistLimit.high.restitution, 0.0f, 1.0f );
		D6->setTwistLimit(Limit);
	}
	// A limit, hard or with a spring, is PhysX's own row made as the library's (engine-ut3 in ExtD6JointSolverPrep.cpp),
	// solved with every other; one with a spring as the library's soft row, which holds a body back before the limit
	// and lets it be pushed past (Px1DConstraintFlag::eRELAXED).
	D6->setMotion( PxD6Axis::eTWIST, NpMotion( Desc.twistMotion ) );

	if( Desc.swing1Motion == NX_D6JOINT_MOTION_LIMITED || Desc.swing2Motion == NX_D6JOINT_MOTION_LIMITED )
	{
		// (a swing that is not limited has the widest angle a cone can have)
		const PxReal Y = Desc.swing1Motion == NX_D6JOINT_MOTION_LIMITED ? NpClampAngle( Desc.swing1Limit.value, 0.01f, MaxAngle ) : MaxAngle;
		const PxReal Z = Desc.swing2Motion == NX_D6JOINT_MOTION_LIMITED ? NpClampAngle( Desc.swing2Limit.value, 0.01f, MaxAngle ) : MaxAngle;
		const PxReal SwingSpring = PxMax( Desc.swing1Limit.spring, Desc.swing2Limit.spring );
		PxJointLimitCone Limit = SwingSpring > 0.0f ? PxJointLimitCone( Y, Z, PxSpring( SwingSpring, PxMax( PxMax( Desc.swing1Limit.damping, Desc.swing2Limit.damping ), 0.0f ) ) ) : PxJointLimitCone( Y, Z );
		Limit.restitution = NpClampAngle( Desc.swing1Limit.restitution, 0.0f, 1.0f );
		D6->setSwingLimit(Limit);
	}
	D6->setMotion( PxD6Axis::eSWING1, NpMotion( Desc.swing1Motion ) );
	D6->setMotion( PxD6Axis::eSWING2, NpMotion( Desc.swing2Motion ) );

	// (the drives' springs are set before every step, from the bodies as they then are: Step)
	NxQuat q = Desc.driveOrientation;
	q.normalize();
	D6->setDrivePosition( PxTransform( N2P( Desc.drivePosition ), N2P(q) ) );

	D6->setConstraintFlag( PxConstraintFlag::eCOLLISION_ENABLED, (Desc.jointFlags & NX_JF_COLLISION_ENABLED) != 0 );
	// PhysX 2.7 solves a joint's rows as they are, one after the other; PhysX 3.4 makes its hard rows independent of
	// each other first (probes/joint-rows.cpp: a body turned or moved off about several axes keeps a speed on 2.7.3)
	D6->setConstraintFlag( PxConstraintFlag::eDISABLE_PREPROCESSING, true );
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
