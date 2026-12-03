// engine-ut3: a triangle mesh as PhysX 2.7's cooker left it in its cooked data (the retail game's packages, read by
// NxCompat), made into a PhysX 3.4 triangle mesh as it is.

#ifndef PX_TRIANGLE_MESH_27_H
#define PX_TRIANGLE_MESH_27_H

#include "cooking/PxCooking.h"

#if !PX_DOXYGEN
namespace physx
{
#endif

/**
\brief Cooks a triangle mesh as PhysX 2.7 cooked it: the description's vertices and triangles (and materials) are taken
as they are, neither cleaned nor welded, and each triangle's convex edges are the given flags' (PhysX 2.7 keeps them in
PhysX 3.4's bits, 3 to 5 for the edges 01, 12 and 20; one byte per triangle of the description), not computed again.
*/
bool PxCookTriangleMesh27(const PxCooking& cooking, const PxTriangleMeshDesc& desc, const PxU8* edgeFlags, PxOutputStream& stream);

#if !PX_DOXYGEN
} // namespace physx
#endif

#endif
