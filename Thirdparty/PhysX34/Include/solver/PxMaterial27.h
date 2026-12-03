// engine-ut3: PhysX 2.7's anisotropic friction (NX_MF_ANISOTROPIC) and its height fields with holes, shared by the
// layer, which keeps each material's and field's PhysX 2.7 facts here, and the solver's contact rows.

#ifndef PX_MATERIAL_27_H
#define PX_MATERIAL_27_H

#include "foundation/PxVec3.h"
#include "foundation/PxQuat.h"

#if !PX_DOXYGEN
namespace physx
{
#endif

class PxMaterial;

/** A material as PhysX 2.7 holds it: its flags word (bit 0 anisotropic), its frictions across and along (V) its
	direction, the direction in the frame of the shape it is on, its restitution and the combine modes (NxCombineMode). */
struct PxMaterial27
{
	PxU32	flags;
	PxReal	staticFriction, dynamicFriction, staticFrictionV, dynamicFrictionV;
	PxVec3	dir;
	PxU32	frictionCombine;
	PxReal	restitution;
	PxU32	restitutionCombine;
};

static const PxU32 PX_MATERIAL27_COUNT = 4096;

/** The table, by PhysX 3.4's own index of a material (the one contacts carry). */
PxMaterial27* PxMaterials27();

/** PhysX 3.4's own index of a material. */
PxU32 PxMaterialHandle27(const PxMaterial& material);

PX_INLINE const PxMaterial27* PxMaterial27Of(PxU32 index)
{
	return index < PX_MATERIAL27_COUNT ? PxMaterials27() + index : NULL;
}

class PxHeightField;

/** A height field as PhysX 2.7 makes contacts with it: whether any sample has the hole material (its contacts then
	carry no triangle: they are an ordinary shape's, and take the field shape's own material), and that material. */
struct PxHeightField27
{
	const PxHeightField*	field;
	bool					holes;
	PxU32					material;
};

void PxSetHeightField27(const PxHeightField* field, bool holes, PxU32 materialHandle);
const PxHeightField27* PxGetHeightField27(const PxHeightField* field);

/** Two coefficients combined as PhysX 2.7 combines them: average, minimum, product or maximum. */
PX_INLINE PxReal PxCombine27(PxReal a, PxReal b, PxU32 mode)
{
	return mode == 0 ? (a + b)*0.5f : mode == 1 ? (a < b ? a : b) : mode == 2 ? a*b : (a > b ? a : b);
}

/**
A contact point where either material is anisotropic, as PhysX 2.7 makes it. The anisotropic one decides (the first
when the second's flags are clear, the second when the first's are, else the one whose dynamic frictions along and
across differ more, the second on a tie). Across its direction the point rubs with the two materials' frictions
combined, along it with its V frictions combined with the other's (the other's mean of its two if it is anisotropic
too); a dynamic friction below 0 is 0, a V dynamic friction is kept within 0 and 1, a static friction is at least
its dynamic one. The axes: across, the shape's direction crossed with the normal (normal pointing from the first
shape into the second), made unit; along, the normal crossed with that. A direction within 0.01 of the normal
(that cross shorter) gives both axes the means of the two frictions, the axes those of the normal's plane space.
Returns false when neither material is anisotropic.
*/
struct PxAniso27
{
	PxVec3	across, along;
	PxReal	staticAcross, dynamicAcross, staticAlong, dynamicAlong;
};

PX_INLINE void PxPlaneSpace27(const PxVec3& n, PxVec3& p, PxVec3& q)
{
	if(PxAbs(n.z) > 0.70710678118654752440)
	{
		const PxReal a = n.y*n.y + n.z*n.z;
		const PxReal k = 1.0f/PxSqrt(a);
		p = PxVec3(0.0f, -n.z*k, n.y*k);
		q = PxVec3(a*k, -n.x*p.z, n.x*p.y);
	}
	else
	{
		const PxReal a = n.x*n.x + n.y*n.y;
		const PxReal k = 1.0f/PxSqrt(a);
		p = PxVec3(-n.y*k, n.x*k, 0.0f);
		q = PxVec3(-n.z*p.y, n.z*p.x, a*k);
	}
}

PX_INLINE bool PxAnisotropy27(PxU32 material0, PxU32 material1, const PxQuat& shapeRot0, const PxQuat& shapeRot1, const PxVec3& normal,
	PxReal staticScale, PxReal dynamicScale, PxAniso27& out)
{
	const PxMaterial27* m0 = PxMaterial27Of(material0);
	const PxMaterial27* m1 = PxMaterial27Of(material1);
	if(!m0 || !m1 || !((m0->flags | m1->flags) & 1))
		return false;
	bool first;
	if(m1->flags == 0)
		first = true;
	else if(m0->flags == 0)
		first = false;
	else
		first = PxAbs(m0->dynamicFriction - m0->dynamicFrictionV) > PxAbs(m1->dynamicFriction - m1->dynamicFrictionV);
	const PxMaterial27& a = first ? *m0 : *m1;
	const PxMaterial27& b = first ? *m1 : *m0;
	const PxReal bDynamic = (b.flags & 1) ? (b.dynamicFriction + b.dynamicFrictionV)*0.5f : b.dynamicFriction;
	const PxReal bStatic = (b.flags & 1) ? (b.staticFriction + b.staticFrictionV)*0.5f : b.staticFriction;
	const PxU32 mode = a.frictionCombine > b.frictionCombine ? a.frictionCombine : b.frictionCombine;
	PxReal dynamicAcross = PxCombine27(a.dynamicFriction, bDynamic, mode)*dynamicScale;
	PxReal dynamicAlong = PxCombine27(a.dynamicFrictionV, bDynamic, mode)*dynamicScale;
	if(0.0f > dynamicAcross)
		dynamicAcross = 0.0f;
	if(dynamicAlong > 1.0f)
		dynamicAlong = 1.0f;
	else if(0.0f > dynamicAlong)
		dynamicAlong = 0.0f;
	PxReal staticAcross = PxCombine27(a.staticFriction, bStatic, mode)*staticScale;
	PxReal staticAlong = PxCombine27(a.staticFrictionV, bStatic, mode)*staticScale;
	if(dynamicAcross > staticAcross)
		staticAcross = dynamicAcross;
	if(dynamicAlong > staticAlong)
		staticAlong = dynamicAlong;
	const PxVec3 dir = (first ? shapeRot0 : shapeRot1).rotate(a.dir);
	const PxVec3 cross = dir.cross(normal);
	const PxReal len = cross.magnitude();
	if(len > 0.01f)
	{
		out.across = cross*(1.0f/len);
		out.along = normal.cross(out.across);
	}
	else
	{
		PxPlaneSpace27(normal, out.across, out.along);
		dynamicAcross = dynamicAlong = (dynamicAcross + dynamicAlong)*0.5f;
		staticAcross = staticAlong = (staticAcross + staticAlong)*0.5f;
	}
	out.staticAcross = staticAcross;
	out.dynamicAcross = dynamicAcross;
	out.staticAlong = staticAlong;
	out.dynamicAlong = dynamicAlong;
	return true;
}

#if !PX_DOXYGEN
} // namespace physx
#endif

#endif
