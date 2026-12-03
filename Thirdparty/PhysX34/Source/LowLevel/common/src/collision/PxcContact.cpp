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

#include "PxcContactMethodImpl.h"
namespace physx
{

// engine-ut3, a shape sunk into a height field: PhysX 3.4's height field contacts drop a shape whose middle has
// sunk under the surface, the field being triangles seen from above; PhysX 2.7's field is solid under its surface,
// and holds such a shape while any of it reaches the surface (Gu::sunkReachingHeightfieldSurface), and one wholly
// under it when the two touched at the start of the step (tools/dev/physcall/probes/reach-gap: a box pressed down
// from exactly on the field is let in and pushed out again, from a ten-thousandth above it falls through). Where the
// unified contacts find nothing for such a shape, PhysX 3.4's older ones, of the line of PhysX 2's, are taken.
namespace
{
	// (in Gu::Cache::mPairData, which only box against box uses: the pair had a contact within a ten-thousandth)
	const PxU8 FIELD_TOUCHED = 0x80;

	PX_FORCE_INLINE bool fieldHolds(GU_CONTACT_METHOD_ARGS)
	{
		PX_UNUSED(params); PX_UNUSED(contactBuffer); PX_UNUSED(renderOutput);
		return Gu::sunkReachingHeightfieldSurface(shape0, shape1, transform0, transform1)
			|| ((cache.mPairData & FIELD_TOUCHED) && Gu::sunkUnderHeightfieldSurface(shape0, shape1, transform0, transform1));
	}

	// engine-ut3: PhysX 2.7's points of a box or a hull on a hull are only those at or under the other's surface
	// (probes/edge-wall: a body's edge leaning on a blocking volume, its far end a thousandth out, any skin); PhysX 3.4
	// also keeps the ones within the contact distance
	PX_FORCE_INLINE void dropApart27(Gu::ContactBuffer& contactBuffer, PxU32 before)
	{
		PxU32 kept = before;
		for(PxU32 i=before; i<contactBuffer.count; i++)
			if(contactBuffer.contacts[i].separation <= 0.0f)
				contactBuffer.contacts[kept++] = contactBuffer.contacts[i];
		contactBuffer.count = kept;
	}

	PX_FORCE_INLINE void rememberFieldTouch(Gu::Cache& cache, const Gu::ContactBuffer& contactBuffer, PxU32 before)
	{
		bool touched = false;
		for(PxU32 i=before; i<contactBuffer.count; i++)
			touched = touched || contactBuffer.contacts[i].separation <= 1.0e-4f;
		cache.mPairData = PxU8(touched ? FIELD_TOUCHED : 0);
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////////
//non-pcm sphere function
bool PxcContactSphereSphere(GU_CONTACT_METHOD_ARGS)
{
	return contactSphereSphere(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactSphereCapsule(GU_CONTACT_METHOD_ARGS)
{
	return contactSphereCapsule(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactSphereBox(GU_CONTACT_METHOD_ARGS)
{
	return contactSphereBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactSpherePlane(GU_CONTACT_METHOD_ARGS)
{
	return contactSpherePlane(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactSphereConvex(GU_CONTACT_METHOD_ARGS)
{
	return contactCapsuleConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactSphereHeightField(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: PhysX 2.7's own ball on a height field (Gu::contactSphereHeightfield27); a ball whose middle has sunk
	// under the surface is held as in "a shape sunk into a height field" above
	const PxU32 before = contactBuffer.count;
	bool hit = false;
	if(!Gu::sunkUnderHeightfieldSurface(shape0, shape1, transform0, transform1) || fieldHolds(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput))
		hit = Gu::contactSphereHeightfield27(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
	rememberFieldTouch(cache, contactBuffer, before);
	return hit;
}

bool PxcContactSphereMesh(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: PhysX 2.7's own ball on a mesh (Gu::contactSphereMesh27)
	return Gu::contactSphereMesh27(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//non-pcm plane functions
bool PxcContactPlaneBox(GU_CONTACT_METHOD_ARGS)
{
	return contactPlaneBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactPlaneCapsule(GU_CONTACT_METHOD_ARGS)
{
	return contactPlaneCapsule(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactPlaneConvex(GU_CONTACT_METHOD_ARGS)
{
	return contactPlaneConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//non-pcm capsule funtions
bool PxcContactCapsuleCapsule(GU_CONTACT_METHOD_ARGS)
{
	return contactCapsuleCapsule(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactCapsuleBox(GU_CONTACT_METHOD_ARGS)
{
	return contactCapsuleBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactCapsuleConvex(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: PhysX 2.7's own capsule on a hull (Gu::contactCapsuleConvex27)
	return Gu::contactCapsuleConvex27(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactCapsuleHeightField(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: PhysX 2.7's own capsule on a height field (Gu::contactCapsuleHeightfield27); a capsule whose middle
	// has sunk under the surface is held as in "a shape sunk into a height field" above
	const PxU32 before = contactBuffer.count;
	bool hit = false;
	if(!Gu::sunkUnderHeightfieldSurface(shape0, shape1, transform0, transform1) || fieldHolds(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput))
		hit = Gu::contactCapsuleHeightfield27(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
	rememberFieldTouch(cache, contactBuffer, before);
	return hit;
}

bool PxcContactCapsuleMesh(GU_CONTACT_METHOD_ARGS)
{
	return contactCapsuleMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//non-pcm box functions
bool PxcContactBoxBox(GU_CONTACT_METHOD_ARGS)
{
	return contactBoxBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcContactBoxConvex(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: see dropApart27 above
	const PxU32 before = contactBuffer.count;
	contactBoxConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
	dropApart27(contactBuffer, before);
	return contactBuffer.count > before;
}

bool PxcContactBoxHeightField(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: see "a shape sunk into a height field" above
	// engine-ut3: PhysX 2.7's box touches a field at its corners under the surface and at the field's peaks inside it,
	// not where its edges cross the field's (probes/field-box): PhysX 3.4's older contacts without their edge tests
	// (GuLegacyContactBoxHeightField.cpp), for a box whose middle has sunk under the surface only while it is held
	const PxU32 before = contactBuffer.count;
	bool hit = false;
	if(!Gu::sunkUnderHeightfieldSurface(shape0, shape1, transform0, transform1) || fieldHolds(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput))
		hit = legacyContactBoxHeightfield(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
	rememberFieldTouch(cache, contactBuffer, before);
	return hit;
}

bool PxcContactBoxMesh(GU_CONTACT_METHOD_ARGS)
{
	return contactBoxMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//non-pcm convex functions
bool PxcContactConvexConvex(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: see dropApart27 above
	const PxU32 before = contactBuffer.count;
	contactConvexConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
	dropApart27(contactBuffer, before);
	return contactBuffer.count > before;
}

bool PxcContactConvexHeightField(GU_CONTACT_METHOD_ARGS)
{
	// engine-ut3: PhysX 2.7's points for a hull on a height field (Gu::contactConvexHeightfield27); a hull whose middle
	// has sunk under the surface is held as in "a shape sunk into a height field" above
	const PxU32 before = contactBuffer.count;
	bool hit = false;
	if(!Gu::sunkUnderHeightfieldSurface(shape0, shape1, transform0, transform1) || fieldHolds(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput))
		hit = Gu::contactConvexHeightfield27(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
	rememberFieldTouch(cache, contactBuffer, before);
	return hit;
}

bool PxcContactConvexMesh(GU_CONTACT_METHOD_ARGS)
{
	return contactConvexMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

//legacy height field functions
bool PxcLegacyContactSphereHeightField(GU_CONTACT_METHOD_ARGS)
{
	return legacyContactSphereHeightfield(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcLegacyContactCapsuleHeightField(GU_CONTACT_METHOD_ARGS)
{
	return legacyContactCapsuleHeightfield(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcLegacyContactBoxHeightField(GU_CONTACT_METHOD_ARGS)
{
	return legacyContactBoxHeightfield(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcLegacyContactConvexHeightField(GU_CONTACT_METHOD_ARGS)
{
	return legacyContactConvexHeightfield(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

//pcm sphere functions
bool PxcPCMContactSphereSphere(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSphereSphere(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactSpherePlane(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSpherePlane(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactSphereCapsule(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSphereCapsule(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactSphereBox(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSphereBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactSphereConvex(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSphereConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactSphereHeightField(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSphereHeightField(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactSphereMesh(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactSphereMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//pcm plane functions
bool PxcPCMContactPlaneBox(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactPlaneBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactPlaneCapsule(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactPlaneCapsule(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactPlaneConvex(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactPlaneConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//pcm capsule functions
bool PxcPCMContactCapsuleCapsule(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactCapsuleCapsule(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactCapsuleBox(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactCapsuleBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactCapsuleConvex(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactCapsuleConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactCapsuleHeightField(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactCapsuleHeightField(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactCapsuleMesh(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactCapsuleMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//pcm box functions
bool PxcPCMContactBoxBox(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactBoxBox(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactBoxConvex(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactBoxConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactBoxHeightField(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactBoxHeightField(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactBoxMesh(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactBoxMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

//pcm convex functions
bool PxcPCMContactConvexConvex(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactConvexConvex(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactConvexHeightField(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactConvexHeightField(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

bool PxcPCMContactConvexMesh(GU_CONTACT_METHOD_ARGS)
{
	return pcmContactConvexMesh(shape0, shape1, transform0, transform1, params, cache, contactBuffer, renderOutput);
}

}
