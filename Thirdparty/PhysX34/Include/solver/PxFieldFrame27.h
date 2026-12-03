// engine-ut3: PhysX 2.7's frame at a contact point on a height field, shared by the solver's rows and the layer's
// contact report.

#ifndef PX_FIELD_FRAME_27_H
#define PX_FIELD_FRAME_27_H

#include "foundation/PxVec3.h"
#include <math.h>

#if !PX_DOXYGEN
namespace physx
{
#endif

/**
PhysX 2.7 keeps a point on a height field as a frame: the shortest turn taking x onto the normal n (pointing from the
moving body into the field), stored as four floats (x y z w). No turn when n.x is above 0.9999, a half turn about y
when it is below -0.9999; else the turn about (0, -n.z, n.y) by the arc sine of |(n.y, n.z)| (the float pi less it
when n.x is negative), worked in the x87's long arithmetic (double here; its half angle's sine and cosine from square
roots, so that every platform gets the same bits).
*/
PX_INLINE void PxFieldFrame27(const PxVec3& n, PxReal q[4])
{
	q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
	if(n.x > 0.9999f)
		return;
	if(n.x < -0.9999f)
	{
		q[1] = 1.0f;
		q[3] = 0.0f;
		return;
	}
	const double s = sqrt(double(n.z)*double(n.z) + double(n.y)*double(n.y));
	if(!(s > 0.0))
		return;
	const double m = s < 1.0 ? s : 1.0;
	const double c = sqrt(1.0 - m*m);
	double halfCos = sqrt((1.0 + c)*0.5);
	double halfSin = m/(2.0*halfCos);
	if(!(n.x >= 0.0f))
	{
		// half of (3.14159274f - the angle): the half angle's turn by half the float pi's excess over pi
		const double e = 4.371139006309477e-08, cosE = 0.999999999999999;
		const double sine = halfCos*cosE + halfSin*e;
		halfCos = halfSin*cosE - halfCos*e;
		halfSin = sine;
	}
	const double invS = 1.0/s;
	q[1] = PxReal((-double(n.z)*halfSin)*invS);
	q[2] = PxReal((double(n.y)*halfSin)*invS);
	q[3] = PxReal(halfCos);
}

/**
The frame's first axis, the normal the solver and the report take (from the moving body into the field), as PhysX 2.7
turns x by the stored quaternion; the arc sine above makes it (sqrt(1 - n.y^2 - n.z^2), n.y, n.z) for a normal a
rounding short of unit length.
*/
PX_INLINE PxVec3 PxFieldFrameNormal27(const PxReal q[4])
{
	const double x = q[0], y = q[1], z = q[2], w = q[3];
	const double t = w*w - 0.5;
	return PxVec3(PxReal(2.0*(t + x*x)), PxReal(2.0*(w*z + y*x)), PxReal(2.0*(z*x - w*y)));
}

/** The frame's second and third axes, the friction directions. */
PX_INLINE void PxFieldFrameAxes27(const PxReal q[4], PxVec3& t0, PxVec3& t1)
{
	const double x = q[0], y = q[1], z = q[2], w = q[3];
	t0 = PxVec3(PxReal(2.0*(x*y - w*z)), PxReal(1.0 - 2.0*(x*x + z*z)), PxReal(2.0*(y*z + w*x)));
	t1 = PxVec3(PxReal(2.0*(x*z + w*y)), PxReal(2.0*(y*z - w*x)), PxReal(1.0 - 2.0*(x*x + y*y)));
}

#if !PX_DOXYGEN
} // namespace physx
#endif

#endif
