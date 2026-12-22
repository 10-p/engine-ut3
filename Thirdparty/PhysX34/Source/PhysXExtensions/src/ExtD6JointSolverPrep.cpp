//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
//  * Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
//  * Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//  * Neither the name of NVIDIA CORPORATION nor the names of its
//    contributors may be used to endorse or promote products derived
//    from this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY
// EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
// CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
// PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
// PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
// OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//
// Copyright (c) 2008-2018 NVIDIA Corporation. All rights reserved.
// Copyright (c) 2004-2008 AGEIA Technologies, Inc. All rights reserved.
// Copyright (c) 2001-2004 NovodeX AG. All rights reserved.  


#include "ExtD6Joint.h"
#include "ExtConstraintHelper.h"
#include "CmConeLimitHelper.h"

namespace physx
{
namespace Ext
{
	PxU32 D6JointSolverPrep(Px1DConstraint* constraints,
		PxVec3& body0WorldOffset,
		PxU32 maxConstraints,
		PxConstraintInvMassScale& invMassScale,
		const void* constantBlock,
		const PxTransform& bA2w,
		const PxTransform& bB2w)
	{
		PX_UNUSED(maxConstraints);

		using namespace joint;

		PX_UNUSED(maxConstraints);
		const D6JointData& data = 
			*reinterpret_cast<const D6JointData*>(constantBlock);

		invMassScale = data.invMassScale;

		const PxU32 SWING1_FLAG = 1<<PxD6Axis::eSWING1, 
			SWING2_FLAG = 1<<PxD6Axis::eSWING2, 
			TWIST_FLAG  = 1<<PxD6Axis::eTWIST;

		const PxU32 ANGULAR_MASK = SWING1_FLAG | SWING2_FLAG | TWIST_FLAG;
		const PxU32 LINEAR_MASK = 1<<PxD6Axis::eX | 1<<PxD6Axis::eY | 1<<PxD6Axis::eZ;

		const PxD6JointDrive* drives = data.drive;
		PxU32 locked = data.locked, limited = data.limited, driving = data.driving;

		PxTransform cA2w = bA2w.transform(data.c2b[0]);
		PxTransform cB2w = bB2w.transform(data.c2b[1]);

		body0WorldOffset = cB2w.p-bA2w.p;
		ConstraintHelper g(constraints, cB2w.p-bA2w.p, cB2w.p-bB2w.p);

		if(cA2w.q.dot(cB2w.q)<0)	// minimum dist quat (equiv to flipping cB2bB.q, which we don't use anywhere)
			cB2w.q = -cB2w.q;

		PxTransform cB2cA = cA2w.transformInv(cB2w);	

		PX_ASSERT(data.c2b[0].isValid());
		PX_ASSERT(data.c2b[1].isValid());
		PX_ASSERT(cA2w.isValid());
		PX_ASSERT(cB2w.isValid());
		PX_ASSERT(cB2cA.isValid());

		PxMat33 cA2w_m(cA2w.q), cB2w_m(cB2w.q);

		// handy for swing computation
		PxVec3 bX = cB2w_m[0], aY = cA2w_m[1], aZ = cA2w_m[2];

		if(driving & ((1<<PxD6Drive::eX)|(1<<PxD6Drive::eY)|(1<<PxD6Drive::eZ)))
		{
			// TODO: make drive unilateral if we are outside the limit
			PxVec3 posErr = data.drivePosition.p - cB2cA.p;
			for(PxU32 i = 0; i < 3; i++)
			{
				// -driveVelocity because velTarget is child (body1) - parent (body0) and Jacobian is 1 for body0 and -1 for parent
				if(driving & (1<<(PxD6Drive::eX+i)))
					g.linear(cA2w_m[i], -data.driveLinearVelocity[i], posErr[i], drives[PxD6Drive::eX+i], cA2w.p - cB2w.p); 
			}
		}

		if(driving & ((1<<PxD6Drive::eSLERP)|(1<<PxD6Drive::eSWING)|(1<<PxD6Drive::eTWIST)))
		{
			PxQuat d2cA_q = cB2cA.q.dot(data.drivePosition.q)>0 ? data.drivePosition.q : -data.drivePosition.q; 

			const PxVec3& v = data.driveAngularVelocity;
			PxQuat delta = d2cA_q.getConjugate() * cB2cA.q;

			if((driving & (1<<PxD6Drive::eSLERP)) && (drives[PxD6Drive::eSLERP].flags & PxD6JointDriveFlag::eNX27_SOFT))
			{
				// engine-ut3: PhysX 2.7's slerp drive: a row for each axis e of the frame it pulls to, (v, w) the second
				// frame's quaternion in it: the error 2 v.e, turning about the rate of that error, w e + v x e
				const PxQuat target = cA2w.q * d2cA_q;
				const PxVec3 error = delta.getImaginaryPart();
				for(PxU32 i = 0; i < 3; i++)
				{
					PxVec3 unit(0.0f);
					unit[i] = 1.0f;
					g.angular(target.rotate(unit * delta.w + error.cross(unit)), 0.0f, -2.0f * error[i], drives[PxD6Drive::eSLERP]);
				}
			}
			else if(driving & (1<<PxD6Drive::eSLERP))
			{
				PxVec3 velTarget = -cA2w.rotate(data.driveAngularVelocity);

				PxVec3 axis[3] = { PxVec3(1.f,0,0), PxVec3(0,1.f,0), PxVec3(0,0,1.f) };
				
				if(drives[PxD6Drive::eSLERP].stiffness!=0)
					computeJacobianAxes(axis, cA2w.q * d2cA_q, cB2w.q);	// converges faster if there is only velocity drive

				for(PxU32 i = 0; i < 3; i++)
					g.angular(axis[i], axis[i].dot(velTarget), -delta.getImaginaryPart()[i], drives[PxD6Drive::eSLERP], PxConstraintSolveHint::eSLERP_SPRING);
			}
			else 
			{
				// engine-ut3: PhysX 2.7's errors, of the second frame in the one the drive pulls to: 2 sin of half the turn
				// about its axis, and for a swing how far its axes see the wanted axis off its own. A rigid velocity motor's
				// swing rows turn about the first frame's axes instead, a soft row's about the second's.
				const PxVec3 err = delta.rotateInv(PxVec3(1.f,0,0));
				const PxReal turn = PxSqrt(delta.x * delta.x + delta.w * delta.w);
				const PxVec3 error(turn > 1.0e-6f ? -2.0f * delta.x / turn : 0.0f, -err.z, err.y);
				for(PxU32 i = 0; i < 3; i++)
				{
					const PxD6Drive::Enum index = i ? PxD6Drive::eSWING : PxD6Drive::eTWIST;
					if(!(driving & (1<<index)) || (locked & (i==0 ? TWIST_FLAG : i==1 ? SWING1_FLAG : SWING2_FLAG)))
						continue;
					const PxD6JointDrive& drive = drives[index];
					const bool soft = drive.flags & PxD6JointDriveFlag::eNX27_SOFT;
					const bool motor = drive.flags & PxD6JointDriveFlag::eNX27_MOTOR;
					if(soft)
						g.angular(cB2w_m[i], motor ? 0.0f : v[i], error[i], drive);
					if(motor || !soft)
						g.angular(i ? cA2w_m[i] : bX, v[i], 0.0f, PxD6JointDrive(0.0f, motor ? 1.0e6f : drive.damping, drive.forceLimit, true));
				}
			}
		}

		if (limited & ANGULAR_MASK)
		{
			// engine-ut3: PhysX 2.7's angular limits (docs/porting/analysis/physx-layer.md, "Angular limits of a D6
			// joint"): each a row measured in the tangent of a quarter of the angle, acting from 0.025 of it before the
			// limit. Both swings limited are a cone about the line the axis is tilted around, its limit in that
			// direction 1 / (cos^2 / first + sin^2 / second) in that measure; one swing limited alone (the other
			// locked or free) is the angle about its own axis, to either side; the twist a pair about the axis.
			const PxReal pad = 0.025f;
			const PxVec3 aX = cA2w_m[0];
			const PxVec3 across = aX.cross(bX);
			const PxReal sine = across.magnitude();
			const PxReal cosine = aX.dot(bX);

			if(limited & SWING1_FLAG && limited & SWING2_FLAG)
			{
				if(sine > 1.0e-5f)
				{
					const PxVec3 axis = across * (1.0f / sine);
					const PxReal c1 = axis.dot(aY), s2 = axis.dot(aZ);
					const PxReal limit1 = PxTan(0.25f * PxMax(data.swingLimit.yAngle, 1.0e-4f));
					const PxReal limit2 = PxTan(0.25f * PxMax(data.swingLimit.zAngle, 1.0e-4f));
					const PxReal limit = 1.0f / (c1 * c1 / limit1 + s2 * s2 / limit2);
					const PxReal tq = PxTan(0.25f * PxAtan2(sine, cosine));
					if(tq > limit - pad)
						g.angularLimit(axis, limit - tq, data.swingLimit);
				}
			}
			else
			{
				for(PxU32 i = 0; i < 2; i++)
				{
					if(!(limited & (i ? SWING2_FLAG : SWING1_FLAG)))
						continue;
					const PxVec3& axis = i ? aZ : aY;
					const PxReal along = across.dot(axis);
					const PxReal limit = PxTan(0.25f * (i ? data.swingLimit.zAngle : data.swingLimit.yAngle));
					const PxReal tq = PxTan(0.25f * PxAtan2(PxAbs(along), cosine));
					if(tq > limit - pad)
						g.angularLimit(along >= 0.0f ? axis : -axis, limit - tq, data.swingLimit);
				}
			}

			if(limited & TWIST_FLAG)
			{
				PxQuat swing, twist;
				Ps::separateSwingTwist(cB2cA.q,swing,twist);
				const PxReal tq = Ps::tanHalf(twist.x, twist.w);
				if(tq < data.tqTwistLow + pad)
					g.angularLimit(-cB2w_m[0], tq - data.tqTwistLow, data.twistLimit);
				if(tq > data.tqTwistHigh - pad)
					g.angularLimit(cB2w_m[0], data.tqTwistHigh - tq, data.twistLimit);
			}
		}

		if(limited & LINEAR_MASK)
		{
			PxVec3 limitDir = PxVec3(0);

			for(PxU32 i = 0; i < 3; i++)
			{
				if(limited & (1<<(PxD6Axis::eX+i)))
					limitDir += cA2w_m[i] * cB2cA.p[i];
			}

			PxReal distance = limitDir.magnitude();
			if(distance > data.linearMinDist)
				g.linearLimit(limitDir * (1.0f/distance), distance, data.linearLimit.value, data.linearLimit, cA2w.p - cB2w.p);
		}

		// we handle specially the case of just one swing dof locked

		PxU32 angularLocked = locked & ANGULAR_MASK;

		if(angularLocked == SWING1_FLAG)
		{
			g.angularHard(bX.cross(aZ), -bX.dot(aZ));
			locked &= ~SWING1_FLAG;
		}
		else if(angularLocked == SWING2_FLAG)
		{
			locked &= ~SWING2_FLAG;
			g.angularHard(bX.cross(aY), -bX.dot(aY));
		}

		g.prepareLockedAxes(cA2w.q, cB2w.q, cB2cA.p,locked&7, locked>>3);

		return g.getCount();
	}
}//namespace

}
