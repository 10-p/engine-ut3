// engine-ut3: a hull as PhysX 2.7's cooker left it in its cooked data (the retail game's packages, read by NxCompat),
// made into a PhysX 3.4 convex mesh as it is.

#ifndef PX_CONVEX_HULL_27_H
#define PX_CONVEX_HULL_27_H

#include "cooking/PxCooking.h"
#include "foundation/PxBounds3.h"
#include "foundation/PxMat33.h"

#if !PX_DOXYGEN
namespace physx
{
#endif

/**
\brief A hull as PhysX 2.7 cooked it: its vertices and polygons (each a plane and a ring of vertex indices, in the
order the cooker left them), its bounds, and its mass, inertia about its origin and centre of mass at unit density.
*/
struct PxConvexHull27
{
	PxU32					nbVerts;
	const PxVec3*			verts;
	PxU32					nbPolygons;
	const PxHullPolygon*	polygons;
	PxU32					nbIndices;
	const PxU8*				indices;
	PxBounds3				bounds;
	PxReal					mass;
	PxMat33					inertia;
	PxVec3					centerOfMass;
};

/**
\brief Cooks a hull as it is: the vertices, polygons, bounds and mass properties are taken unchanged; the edges, the
polygons of each vertex and edge, the support map of a hull of more vertices than the cooking's gaussMapLimit and the
inner sphere and box are made from them as for any hull. False when the hull cannot be held (more than 255 vertices
or polygons, a polygon of fewer than three vertices, an edge not shared by two polygons).
*/
bool PxCookConvexHull27(const PxCooking& cooking, const PxConvexHull27& hull, PxOutputStream& stream);

#if !PX_DOXYGEN
} // namespace physx
#endif

#endif
