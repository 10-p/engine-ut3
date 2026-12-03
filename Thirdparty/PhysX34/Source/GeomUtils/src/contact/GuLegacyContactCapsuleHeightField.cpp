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

#include "GuDistancePointSegment.h"
#include "GuDistanceSegmentSegment.h"
#include "GuGeometryUnion.h"
#include "GuHeightFieldData.h"
#include "GuHeightFieldUtil.h"
#include "GuContactMethodImpl.h"
#include "GuContactBuffer.h"
#include "GuContactMethodImpl.h"
#include "GuInternal.h"
#include "GuDistanceSegmentTriangle.h"
#include <math.h>

#define DO_EDGE_EDGE 1
#define DEBUG_HFNORMAL 0
#define DEBUG_HFNORMALV 0
#define DEBUG_RENDER_HFCONTACTS 0

#if DEBUG_RENDER_HFCONTACTS
#include "PxPhysics.h"
#include "PxScene.h"
#endif

using namespace physx;
using namespace Gu;

bool GuContactSphereHeightFieldShared(GU_CONTACT_METHOD_ARGS, bool isCapsule);

namespace physx
{
namespace Gu
{
bool legacyContactCapsuleHeightfield(GU_CONTACT_METHOD_ARGS)
{
	// Get actual shape data
	const PxCapsuleGeometry& shapeCapsule = shape0.get<const PxCapsuleGeometry>();
	const PxHeightFieldGeometryLL& hfGeom = shape1.get<const PxHeightFieldGeometryLL>();

	const HeightFieldUtil hfUtil(hfGeom);
	const Gu::HeightField& hf = hfUtil.getHeightField();

	const PxReal radius = shapeCapsule.radius;
	const PxReal inflatedRadius = shapeCapsule.radius + params.mContactDistance;
	const PxReal radiusSquared = inflatedRadius * inflatedRadius;
	const PxReal halfHeight = shapeCapsule.halfHeight;
	const PxReal eps = PxReal(0.1)*radius;
	const PxReal epsSqr = eps*eps;
	const PxReal oneOverRowScale = hfUtil.getOneOverRowScale();
	const PxReal oneOverColumnScale = hfUtil.getOneOverColumnScale();
	const PxReal radiusOverRowScale = inflatedRadius * PxAbs(oneOverRowScale);
	const PxReal radiusOverColumnScale = inflatedRadius * PxAbs(oneOverColumnScale);
	const PxTransform capsuleShapeToHfShape = transform1.transformInv(transform0);

	PxVec3 verticesInHfShape[2];
	verticesInHfShape[0] = capsuleShapeToHfShape.transform(PxVec3(-halfHeight, 0, 0));
	verticesInHfShape[1] = capsuleShapeToHfShape.transform(PxVec3(halfHeight, 0, 0));

	PX_ASSERT(contactBuffer.count==0);
	Gu::GeometryUnion u;
	u.set(PxSphereGeometry(radius));
	PxTransform ts0(transform1.transform(verticesInHfShape[0])), ts1(transform1.transform(verticesInHfShape[1]));
	GuContactSphereHeightFieldShared(u, shape1, ts0, transform1, params, cache, contactBuffer, renderOutput, true);
	GuContactSphereHeightFieldShared(u, shape1, ts1, transform1, params, cache, contactBuffer, renderOutput, true);

	Segment worldCapsule;
	worldCapsule.p0 = -getCapsuleHalfHeightVector(transform0, shapeCapsule);
	worldCapsule.p1 = -worldCapsule.p0;
	worldCapsule.p0 += transform0.p;
	worldCapsule.p1 += transform0.p;

	const Segment capsuleSegmentInHfShape(verticesInHfShape[0], verticesInHfShape[1]);

	const PxU32 numCapsuleVertexContacts = contactBuffer.count; // remember how many contacts were stored as capsule vertex vs hf

	// test capsule edges vs HF
	PxVec3 v0h = hfUtil.shape2hfp(verticesInHfShape[0]), v1h = hfUtil.shape2hfp(verticesInHfShape[1]);
	const PxU32 absMinRow = hf.getMinRow(PxMin(v0h.x - radiusOverRowScale, v1h.x - radiusOverRowScale));
	const PxU32 absMaxRow = hf.getMaxRow(PxMax(v0h.x + radiusOverRowScale, v1h.x + radiusOverRowScale));
	const PxU32 absMinCol = hf.getMinColumn(PxMin(v0h.z - radiusOverColumnScale, v1h.z - radiusOverColumnScale));
	const PxU32 absMaxCol = hf.getMaxColumn(PxMax(v0h.z + radiusOverColumnScale, v1h.z + radiusOverColumnScale));
	if (DO_EDGE_EDGE)
	for(PxU32 row = absMinRow; row <= absMaxRow; row++)
	{
		for(PxU32 column = absMinCol; column <= absMaxCol; column++)
		{
			//PxU32 vertexIndex = row * hfShape.getNbColumnsFast() + column;
			const PxU32 vertexIndex = row * hf.getNbColumnsFast() + column;
			const PxU32 firstEdge = 3 * vertexIndex;

			// omg I am sorry about this code but I can't find a simpler way:
			//  last column will only test edge 2
			//  last row will only test edge 0
			//  and most importantly last row and column will not go inside the for
			const PxU32 minEi = PxU32((column == absMaxCol) ? 2 : 0); 
			const PxU32 maxEi = PxU32((row    == absMaxRow) ? 1 : 3); 
			// perform capsule edge vs HF edge collision 
			for (PxU32 ei = minEi; ei < maxEi; ei++)
			{
				const PxU32 edgeIndex = firstEdge + ei;

				PX_ASSERT(vertexIndex == edgeIndex / 3);
				PX_ASSERT(row == vertexIndex / hf.getNbColumnsFast());
				PX_ASSERT(column == vertexIndex % hf.getNbColumnsFast());

				// look up the face indices adjacent to the current edge
				PxU32 adjFaceIndices[2];
				const PxU32 adjFaceCount = hf.getEdgeTriangleIndices(edgeIndex, adjFaceIndices);
				bool doCollision = false;
				if(adjFaceCount == 2)
				{
					doCollision =		hf.getMaterialIndex0(adjFaceIndices[0] >> 1) != PxHeightFieldMaterial::eHOLE
									||	hf.getMaterialIndex1(adjFaceIndices[1] >> 1) != PxHeightFieldMaterial::eHOLE;
				}
				else if(adjFaceCount == 1)
				{
					doCollision = (hf.getMaterialIndex0(adjFaceIndices[0] >> 1) != PxHeightFieldMaterial::eHOLE);
				}

				if(doCollision)
				{
					PxVec3 origin;
					PxVec3 direction;
					hfUtil.getEdge(edgeIndex, vertexIndex, row, column, origin, direction);

					PxReal s, t;
					const PxReal ll = distanceSegmentSegmentSquared(
						capsuleSegmentInHfShape.p0, capsuleSegmentInHfShape.computeDirection(), origin, direction, &s, &t);
					if ((ll < radiusSquared) && (t >= 0) && (t <= 1))
					{

						// We only want to test the vertices for either rows or columns.
						// In this case we have chosen rows (ei == 0).
						if (ei != 0 && (t == 0 || t == 1)) 
							continue;

						const PxVec3 pointOnCapsuleInHfShape = capsuleSegmentInHfShape.getPointAt(s);
						const PxVec3 pointOnEdge = origin + t * direction;
						const PxVec3 d = pointOnCapsuleInHfShape - pointOnEdge;
						//if (hfShape.isDeltaHeightOppositeExtent(d.y))
						if (hf.isDeltaHeightOppositeExtent(d.y))
						{

							// Check if the current edge's normal is within any of it's 2 adjacent faces' Voronoi regions
							// If it is, force the normal to that region's face normal
							PxReal l;
							PxVec3 n = hfUtil.computePointNormal(hfGeom.heightFieldFlags, d, transform1, ll, pointOnEdge.x, pointOnEdge.z, epsSqr, l);
							PxVec3 localN = transform1.rotateInv(n);
							for (PxU32 j = 0; j < adjFaceCount; j++)
							{
								const PxVec3 adjNormal = hfUtil.hf2shapen(hf.getTriangleNormalInternal(adjFaceIndices[j])).getNormalized();
								PxU32 triCell = adjFaceIndices[j] >> 1;
								PxU32 triRow = triCell/hf.getNbColumnsFast();
								PxU32 triCol = triCell%hf.getNbColumnsFast();
								PxVec3 tv0, tv1, tv2, tvc;
								hf.getTriangleVertices(adjFaceIndices[j], triRow, triCol, tv0, tv1, tv2);
								tvc = hfUtil.hf2shapep((tv0+tv1+tv2)/3.0f); // compute adjacent triangle center
								PxVec3 perp = adjNormal.cross(direction).getNormalized(); // adj face normal cross edge dir
								if (perp.dot(tvc-origin) < 0.0f) // make sure perp is pointing toward the center of the triangle
									perp = -perp;
								// perp is now a vector sticking out of the edge of the triangle (also the test edge) pointing toward the center
								// perpendicular to the normal (in triangle plane)
								if (perp.dot(localN) > 0.0f) // if the normal is in perp halfspace, clamp it to Voronoi region
								{
									n = transform1.rotate(adjNormal);
									break;
								}
							}

							const PxVec3 worldPoint = worldCapsule.getPointAt(s);
							const PxVec3 p = worldPoint - n * radius;
							PxU32 adjTri = adjFaceIndices[0];
							if(adjFaceCount == 2)
							{
								const PxU16 m0 = hf.getMaterialIndex0(adjFaceIndices[0] >> 1);
								if(m0 == PxHeightFieldMaterial::eHOLE)
									adjTri = adjFaceIndices[1];
							}
							contactBuffer.contact(p, n, l-radius, adjTri);
							#if DEBUG_HFNORMAL
								printf("n=%.5f %.5f %.5f; d=%.5f\n", n.x, n.y, n.z, l-radius);
								#if DEBUG_RENDER_HFCONTACTS
								PxScene *s; PxGetPhysics().getScenes(&s, 1, 0);
								Cm::RenderOutput((Cm::RenderBuffer&)s->getRenderBuffer()) << Cm::RenderOutput::LINES << PxDebugColor::eARGB_BLUE // red
									<< p << (p + n * 10.0f);
								#endif
							#endif
						}
					}
				}
			}

			// also perform capsule edge vs HF vertex collision 
			if (hfUtil.isCollisionVertex(vertexIndex, row, column))
			{
				PxVec3 vertex(row * hfGeom.rowScale, hfGeom.heightScale * hf.getHeight(vertexIndex), column * hfGeom.columnScale);
				PxReal s;
				const PxReal ll = distancePointSegmentSquared(capsuleSegmentInHfShape, vertex, &s);
				if (ll < radiusSquared)
				{
					const PxVec3 pointOnCapsuleInHfShape = capsuleSegmentInHfShape.getPointAt(s);
					const PxVec3 d = pointOnCapsuleInHfShape - vertex;
					//if (hfShape.isDeltaHeightOppositeExtent(d.y))
					if (hf.isDeltaHeightOppositeExtent(d.y))
					{
						// we look through all prior capsule vertex vs HF face contacts and see
						// if any of those share a face with hf_edge for the currently considered capsule_edge/hf_vertex contact
						bool normalFromFace = false;
						PxVec3 n;
						PxReal l = 1.0f;
						for (PxU32 iVertexContact = 0; iVertexContact < numCapsuleVertexContacts; iVertexContact++)
						{
							const ContactPoint& cp = contactBuffer.contacts[iVertexContact];
							PxU32 vi0, vi1, vi2;
							hf.getTriangleVertexIndices(cp.internalFaceIndex1, vi0, vi1, vi2);

							const PxU32 vi = vertexIndex;
							if ((cp.forInternalUse == 0) // if this is a face contact
								&& (vi == vi0 || vi == vi1 || vi == vi2)) // with one of the face's vertices matching this one
							{
								n = cp.normal; // then copy the normal from this contact
								l = PxAbs(d.dot(n));
								normalFromFace = true;
								break;
							}
						}
						
						if (!normalFromFace)
							n = hfUtil.computePointNormal(hfGeom.heightFieldFlags, d, transform1, ll, vertex.x, vertex.z, epsSqr, l);

						const PxVec3 worldPoint = worldCapsule.getPointAt(s);

						const PxU32 faceIndex = hfUtil.getVertexFaceIndex(vertexIndex, row, column);

						const PxVec3 p = worldPoint - n * radius;
						contactBuffer.contact(p,  n, l-radius, faceIndex);
							#if DEBUG_HFNORMAL
								printf("n=%.5f %.5f %.5f; d=%.5f\n", n.x, n.y, n.z, l-radius);
								#if DEBUG_RENDER_HFCONTACTS
								PxScene *s; PxGetPhysics().getScenes(&s, 1, 0);
								Cm::RenderOutput((Cm::RenderBuffer&)s->getRenderBuffer()) << Cm::RenderOutput::LINES << PxDebugColor::eARGB_BLUE // red
									<< p << (p + n * 10.0f);
								#endif
							#endif
					}
				} // if ll < radiusSquared
			} // if isCollisionVertex
		} // forEach HF column intersecting with capsule edge AABB
	} // forEach HF row intersecting with capsule edge AABB

	return contactBuffer.count>0;
}
}//Gu
}//physx

// engine-ut3: PhysX 2.7's capsule and ball on a height field, by its own generators (2.7.3's core library read). The field
// is taken in 2.7's numbering: rows along x by rowScale, columns along z by columnScale, either negative; where one was,
// the layer gave PhysX 3.4 the samples mirrored (PxHeightFieldFlag::eMIRRORED_*_27). The cells' order, the edges'
// directions and their ties at the edges' ends follow that numbering. 2.7.3 runs its step with the x87 at 64 bits and
// keeps what it does not store in its registers: those values are doubles here, what it stores floats.
namespace
{
typedef double W;

struct Field27
{
	const Gu::HeightField&	hf;
	PxU32					rows, cols;
	bool					mirrorRows, mirrorCols;
	PxReal					rowScale, columnScale, heightScale, invRowScale, invColumnScale;
	PxVec3					offset;

	Field27(const PxHeightFieldGeometryLL& geom) : hf(*static_cast<const Gu::HeightField*>(geom.heightField))
	{
		rows = hf.getNbRowsFast();
		cols = hf.getNbColumnsFast();
		mirrorRows = (hf.getFlagsFast() & PxHeightFieldFlag::eMIRRORED_ROWS_27) != 0;
		mirrorCols = (hf.getFlagsFast() & PxHeightFieldFlag::eMIRRORED_COLUMNS_27) != 0;
		rowScale = mirrorRows ? -geom.rowScale : geom.rowScale;
		columnScale = mirrorCols ? -geom.columnScale : geom.columnScale;
		heightScale = geom.heightScale;
		invRowScale = 1.0f / rowScale;
		invColumnScale = 1.0f / columnScale;
		// (2.7's frame of the field in PhysX 3.4's: its first sample's corner)
		offset = PxVec3(mirrorRows ? geom.rowScale * PxReal(rows - 1) : 0.0f, 0.0f, mirrorCols ? geom.columnScale * PxReal(cols - 1) : 0.0f);
	}

	PxU32	sample(PxU32 r, PxU32 c) const		{ return (mirrorRows ? rows - 1 - r : r) * cols + (mirrorCols ? cols - 1 - c : c); }
	PxU32	cell34(PxU32 r, PxU32 c) const		{ return (mirrorRows ? rows - 2 - r : r) * cols + (mirrorCols ? cols - 2 - c : c); }
	PxReal	height(PxU32 r, PxU32 c) const		{ return hf.getHeight(sample(r, c)); }
	PxI32	iheight(PxU32 r, PxU32 c) const		{ return hf.getSample(sample(r, c)).height; }
	// (the diagonal from the cell's first corner: one mirror turns it)
	bool	shared(PxU32 r, PxU32 c) const		{ return hf.isZerothVertexShared(cell34(r, c)) != (mirrorRows != mirrorCols); }
	// (a mirror along the columns swaps a cell's two triangles)
	PxU32	triangle(PxU32 r, PxU32 c, PxU32 t) const	{ return 2 * cell34(r, c) + (mirrorCols ? 1 - t : t); }
	bool	hole(PxU32 tri) const				{ return hf.getTriangleMaterial(tri) == PxHeightFieldMaterial::eHOLE; }
	PxVec3	vertex(PxU32 r, PxU32 c) const		{ return PxVec3(PxReal(r) * rowScale, height(r, c) * heightScale, PxReal(c) * columnScale); }
	PxReal	scaledDelta(PxU32 r0, PxU32 c0, PxU32 r1, PxU32 c1) const	{ return PxReal(W(height(r1, c1)) * heightScale - W(height(r0, c0)) * heightScale); }

	// (the field is solid all the way down from its surface, or up for a field turned over)
	bool	inside(W dy, PxReal eps) const		{ return hf.getThicknessFast() <= 0.0f ? dy <= eps : dy > -eps; }
	bool	opposite(W dy) const				{ return hf.getThicknessFast() <= 0.0f ? dy > 0.0 : dy < 0.0; }

	static PxU32 low(W x, PxU32 limit)			{ const W f = floor(x); return f > W(limit) ? limit : (f < 0.0 ? 0 : PxU32(f)); }
	static PxU32 high(W x, PxU32 limit)			{ const W f = ceil(x); return f > W(limit) ? limit : (f < 0.0 ? 0 : PxU32(f)); }

	void cell(W x, W z, PxU32& r, PxU32& c, W& fracX, W& fracZ) const
	{
		x = x < 0.0 ? 0.0 : x;
		z = z < 0.0 ? 0.0 : z;
		r = PxU32(x);
		if(r > rows - 2) { r = rows - 2; fracX = 1.0; } else fracX = x - W(r);
		c = PxU32(z);
		if(c > cols - 2) { c = cols - 2; fracZ = 1.0; } else fracZ = z - W(c);
	}

	// (in the samples' units)
	W heightAt(PxU32 r, PxU32 c, W fracX, W fracZ) const
	{
		if(shared(r, c))
		{
			const W h0 = height(r, c), h2 = height(r + 1, c + 1);
			if(fracZ > fracX)
			{
				const W h1 = height(r, c + 1);
				return h0 + fracZ*(h1 - h0) + fracX*(h2 - h1);
			}
			const W h1 = height(r + 1, c);
			return h0 + fracX*(h1 - h0) + fracZ*(h2 - h1);
		}
		const W h2 = height(r + 1, c), h1 = height(r, c + 1);
		if(fracX + fracZ < 1.0)
		{
			const W h0 = height(r, c);
			return h0 + fracZ*(h1 - h0) + fracX*(h2 - h0);
		}
		const W h0 = height(r + 1, c + 1);
		return h0 + (1.0 - fracZ)*(h2 - h0) + (1.0 - fracX)*(h1 - h0);
	}

	PxU32 triangleAt(PxU32 r, PxU32 c, W fracX, W fracZ) const
	{
		const bool second = shared(r, c) ? fracZ > fracX : fracX + fracZ > 1.0;
		return triangle(r, c, second ? 1 : 0);
	}

	// The field's own normal of the triangle under a point of the field's frame, unit length.
	PxVec3 normalAt(W x, W z) const
	{
		PxU32 r, c;
		W fracX, fracZ;
		cell(x * invRowScale, z * invColumnScale, r, c, fracX, fracZ);
		const PxI32 h0 = iheight(r, c);
		W nx, nz;
		if(shared(r, c))
		{
			const PxI32 h2 = iheight(r + 1, c + 1);
			if(fracZ >= fracX)
			{
				const PxI32 h1 = iheight(r, c + 1);
				nx = W(h1 - h2); nz = W(h0 - h1);
			}
			else
			{
				const PxI32 h1 = iheight(r + 1, c);
				nx = W(h0 - h1); nz = W(h1 - h2);
			}
		}
		else
		{
			const PxI32 h1 = iheight(r, c + 1), h2 = iheight(r + 1, c);
			if(fracX + fracZ <= 1.0) { nx = W(h0 - h2); nz = W(h0 - h1); }
			else { const PxI32 h3 = iheight(r + 1, c + 1); nx = W(h1 - h3); nz = W(h2 - h3); }
		}
		nx *= W(heightScale) * invRowScale;
		nz *= W(heightScale) * invColumnScale;
		const W len = sqrt(nx*nx + 1.0 + nz*nz);
		return PxVec3(PxReal(nx / len), PxReal(1.0 / len), PxReal(nz / len));
	}

	// The point's projection on a triangle along its normal, strictly inside it.
	bool project(PxU32 r, PxU32 c, PxU32 t, const PxVec3& point, PxVec3& projection) const
	{
		const PxReal y0 = heightScale * height(r, c), y1 = heightScale * height(r, c + 1);
		const PxReal y2 = heightScale * height(r + 1, c), y3 = heightScale * height(r + 1, c + 1);
		PxVec3 origin;
		PxReal h0, h1, h2, uInv, vInv;
		if(shared(r, c))
		{
			if(t == 0)
			{
				origin = PxVec3(PxReal(r + 1) * rowScale, y2, PxReal(c) * columnScale);
				h0 = y2; h1 = y3; h2 = y0; uInv = invColumnScale; vInv = -invRowScale;
			}
			else
			{
				origin = PxVec3(PxReal(r) * rowScale, y1, PxReal(c + 1) * columnScale);
				h0 = y1; h1 = y0; h2 = y3; uInv = -invColumnScale; vInv = invRowScale;
			}
		}
		else
		{
			if(t == 0)
			{
				origin = PxVec3(PxReal(r) * rowScale, y0, PxReal(c) * columnScale);
				h0 = y0; h1 = y1; h2 = y2; uInv = invColumnScale; vInv = invRowScale;
			}
			else
			{
				origin = PxVec3(PxReal(r + 1) * rowScale, y3, PxReal(c + 1) * columnScale);
				h0 = y3; h1 = y2; h2 = y1; uInv = -invColumnScale; vInv = -invRowScale;
			}
		}
		const W rx = W(point.x) - origin.x, ry = W(point.y) - origin.y, rz = W(point.z) - origin.z;
		const W nu = -(W(h1) - h0) * uInv, nv = -(W(h2) - h0) * vInv;
		const W k = (nv*rx + ry + nu*rz) * (1.0 / (nu*nu + nv*nv + 1.0));
		const W px = rx - k*nv, py = ry - k, pz = rz - k*nu;
		const W x = px * vInv, z = pz * uInv;
		if(!(x > 0.0 && z > 0.0 && x + z < 1.0))
			return false;
		projection = PxVec3(PxReal(px + origin.x), PxReal(py + origin.y), PxReal(pz + origin.z));
		return true;
	}

	// A vertex's edges: 0 along the columns, 1 the cell's diagonal, 2 along the rows; the face it is reported with, the
	// first of its two triangles not a hole (an edge with one triangle has none)
	PxU32 edgeFace(PxU32 r, PxU32 c, PxU32 e) const
	{
		PxU32 tri[2], n = 0;
		if(e == 0)
		{
			if(c >= cols - 1)
				return 0xffffffff;
			if(r > 0)
				tri[n++] = triangle(r - 1, c, shared(r - 1, c) ? 0 : 1);
			if(r < rows - 1)
				tri[n++] = triangle(r, c, shared(r, c) ? 1 : 0);
		}
		else if(e == 1)
		{
			if(r >= rows - 1 || c >= cols - 1)
				return 0xffffffff;
			tri[n++] = triangle(r, c, 0);
			tri[n++] = triangle(r, c, 1);
		}
		else
		{
			if(r >= rows - 1)
				return 0xffffffff;
			if(c > 0)
				tri[n++] = triangle(r, c - 1, 1);
			if(c < cols - 1)
				tri[n++] = triangle(r, c, 0);
		}
		if(n < 2)
			return 0xffffffff;
		return !hole(tri[0]) ? tri[0] : (!hole(tri[1]) ? tri[1] : 0xffffffff);
	}

	void edge(PxU32 r, PxU32 c, PxU32 e, PxVec3& origin, PxVec3& dir) const
	{
		if(e == 0)
		{
			origin = vertex(r, c);
			dir = PxVec3(0.0f, scaledDelta(r, c, r, c + 1), columnScale);
		}
		else if(e == 1 && shared(r, c))
		{
			origin = vertex(r, c);
			dir = PxVec3(rowScale, scaledDelta(r, c, r + 1, c + 1), columnScale);
		}
		else if(e == 1)
		{
			origin = vertex(r, c + 1);
			dir = PxVec3(rowScale, scaledDelta(r, c + 1, r + 1, c), -columnScale);
		}
		else
		{
			origin = vertex(r, c);
			dir = PxVec3(rowScale, scaledDelta(r, c, r + 1, c), 0.0f);
		}
	}

	// The point's nearest on an edge: its parameter along it, the point clamped to the edge's ends.
	W closestOnEdge(PxU32 r, PxU32 c, PxU32 e, const PxVec3& point, PxVec3& closest) const
	{
		PxVec3 o, d;
		edge(r, c, e, o, d);
		const W t = ((W(point.x) - o.x)*d.x + (W(point.y) - o.y)*d.y + (W(point.z) - o.z)*d.z) / (W(d.x)*d.x + W(d.y)*d.y + W(d.z)*d.z);
		const W k = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
		closest = PxVec3(PxReal(o.x + k*d.x), PxReal(o.y + k*d.y), PxReal(o.z + k*d.z));
		return t;
	}

	PxU32 vertexFace(PxU32 r, PxU32 c, const Gu::HeightFieldUtil& util) const
	{
		const PxU32 v = sample(r, c);
		return util.getVertexFaceIndex(v, v / cols, v % cols);
	}

	// A cell's points nearest the given one: each triangle it lies over; with the edges, else the cell's first
	// vertex, its edges along the columns and the rows, the next row's and column's on the field's last cells, and the
	// diagonal where no triangle took it. Each with the face it is reported with.
	PxU32 closestOnCell(PxU32 r, PxU32 c, const PxVec3& point, bool testEdges, const Gu::HeightFieldUtil& util, PxVec3* points, PxU32* faces) const
	{
		const bool lastRow = r == rows - 2, lastCol = c == cols - 2;
		bool vertex0 = false, rowEdge0 = false, diagonal = false;
		bool vertex1 = lastCol && testEdges, vertex2 = lastRow && testEdges, rowEdge1 = lastCol && testEdges;
		const bool columnEdge1 = lastRow && testEdges;
		bool vertex3 = lastRow && lastCol && testEdges;
		PxU32 n = 0;
		PxVec3 p;
		const PxU32 tri0 = triangle(r, c, 0), tri1 = triangle(r, c, 1);
		if(!hole(tri0) && project(r, c, 0, point, p))
		{
			points[n] = p; faces[n++] = tri0;
			vertex2 = false;
		}
		else
		{
			vertex0 = rowEdge0 = diagonal = testEdges;
		}
		if(!hole(tri1) && project(r, c, 1, point, p))
		{
			points[n] = p; faces[n++] = tri1;
			diagonal = vertex1 = rowEdge1 = vertex3 = false;
		}
		PxU32 f;
		if(vertex0 || testEdges || vertex1)
		{
			const W t = closestOnEdge(r, c, 0, point, p);
			if(t <= 0.0)
			{
				if(vertex0 && (f = vertexFace(r, c, util)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
				vertex0 = false;
			}
			else if(t < 1.0)
			{
				if(testEdges && (f = edgeFace(r, c, 0)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
			}
			else if(vertex1 && (f = vertexFace(r, c + 1, util)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
		}
		if(vertex0 || rowEdge0 || vertex2)
		{
			const W t = closestOnEdge(r, c, 2, point, p);
			if(t <= 0.0)
			{
				if(vertex0 && (f = vertexFace(r, c, util)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
			}
			else if(t < 1.0)
			{
				if(rowEdge0 && (f = edgeFace(r, c, 2)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
			}
			else if(vertex2 && (f = vertexFace(r + 1, c, util)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
		}
		if(columnEdge1)
		{
			const W t = closestOnEdge(r + 1, c, 0, point, p);
			if(t > 0.0 && t < 1.0 && (f = edgeFace(r + 1, c, 0)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
		}
		if(rowEdge1)
		{
			const W t = closestOnEdge(r, c + 1, 2, point, p);
			if(t > 0.0 && t < 1.0 && (f = edgeFace(r, c + 1, 2)) != 0xffffffff) { points[n] = p; faces[n++] = f; }
		}
		if(vertex3 && (f = vertexFace(r + 1, c + 1, util)) != 0xffffffff)
		{
			points[n] = vertex(r + 1, c + 1); faces[n++] = f;
		}
		if(diagonal && (f = edgeFace(r, c, 1)) != 0xffffffff)
		{
			const W t = closestOnEdge(r, c, 1, point, p);
			if(t > 0.0 && t < 1.0) { points[n] = p; faces[n++] = f; }
		}
		return n;
	}
};

// PhysX 2.7's squared distance of two segments given by a start and a direction, their parameters in [0, 1]; segments
// within 0.01 of parallel (|a00 a11 - a01^2|) are met from the first one's start or end. Its arithmetic: the squared
// lengths, the start's squared distance and the directions' product kept as floats, the rest wide, each parameter
// rounded once.
W segmentSegment27(const PxVec3& o0, const PxVec3& d0, const PxVec3& o1, const PxVec3& d1, PxReal& sOut, PxReal& tOut)
{
	const PxVec3 diff = o0 - o1;
	const PxReal a00 = PxReal(W(d0.x)*d0.x + W(d0.y)*d0.y + W(d0.z)*d0.z);
	const W dotW = W(d0.x)*d1.x + W(d0.y)*d1.y + W(d0.z)*d1.z;
	const PxReal dot = PxReal(dotW);
	const W a01 = -dotW;
	const PxReal a11 = PxReal(W(d1.x)*d1.x + W(d1.y)*d1.y + W(d1.z)*d1.z);
	const W b0 = W(d0.x)*diff.x + W(d0.y)*diff.y + W(d0.z)*diff.z;
	const PxReal c = PxReal(W(diff.x)*diff.x + W(diff.y)*diff.y + W(diff.z)*diff.z);
	const W det = PxAbs(W(a00)*a11 - a01*a01);
	W s, t, d, tmp;
	if(det >= W(0.01f))
	{
		const W b1 = -(W(d1.x)*diff.x + W(d1.y)*diff.y + W(diff.z)*d1.z);
		const W S = a01*b1 - a11*b0;
		const W T = a01*b0 - a00*b1;
		if(S >= 0.0)
		{
			if(S <= det)
			{
				if(T >= 0.0)
				{
					if(T <= det)	// (inside both)
					{
						const W inv = 1.0 / det;
						s = S * inv;
						t = T * inv;
						d = s*(a00*s + 2.0*b0 + a01*t) + (t*(a11*t + (a01*s + 2.0*b1)) + c);
					}
					else	// (beyond the second's end)
					{
						t = 1.0;
						tmp = a01 + b0;
						if(tmp >= 0.0) { s = 0.0; d = 2.0*b1 + (W(a11) + c); }
						else if(-tmp >= a00) { s = 1.0; d = a00 + a11 + c + 2.0*(b1 + tmp); }
						else { s = -tmp/a00; d = tmp*s + a11 + 2.0*b1 + c; }
					}
				}
				else	// (before the second's start)
				{
					t = 0.0;
					if(b0 >= 0.0) { s = 0.0; d = c; }
					else if(-b0 >= a00) { s = 1.0; d = a00 + 2.0*b0 + c; }
					else { s = -b0/a00; d = b0*s + c; }
				}
			}
			else
			{
				if(T >= 0.0)
				{
					if(T <= det)	// (beyond the first's end)
					{
						s = 1.0;
						tmp = a01 + b1;
						if(tmp >= 0.0) { t = 0.0; d = a00 + 2.0*b0 + c; }
						else if(-tmp >= a11) { t = 1.0; d = a00 + a11 + c + 2.0*(b0 + tmp); }
						else { t = -tmp/a11; d = tmp*t + a00 + 2.0*b0 + c; }
					}
					else	// (beyond both ends)
					{
						tmp = a01 + b0;
						if(-tmp <= a00)
						{
							t = 1.0;
							if(tmp >= 0.0) { s = 0.0; d = a11 + 2.0*b1 + c; }
							else { s = -tmp/a00; d = tmp*s + a11 + 2.0*b1 + c; }
						}
						else
						{
							s = 1.0;
							tmp = a01 + b1;
							if(tmp >= 0.0) { t = 0.0; d = a00 + 2.0*b0 + c; }
							else if(-tmp >= a11) { t = 1.0; d = a00 + a11 + c + 2.0*(b0 + tmp); }
							else { t = -tmp/a11; d = tmp*t + a00 + 2.0*b0 + c; }
						}
					}
				}
				else	// (beyond the first's end, before the second's start)
				{
					if(-b0 < a00)
					{
						t = 0.0;
						if(b0 >= 0.0) { s = 0.0; d = c; }
						else { s = -b0/a00; d = b0*s + c; }
					}
					else
					{
						s = 1.0;
						tmp = a01 + b1;
						if(tmp >= 0.0) { t = 0.0; d = a00 + 2.0*b0 + c; }
						else if(-tmp >= a11) { t = 1.0; d = a00 + a11 + c + 2.0*(b0 + tmp); }
						else { t = -tmp/a11; d = tmp*t + a00 + 2.0*b0 + c; }
					}
				}
			}
		}
		else
		{
			if(T >= 0.0)
			{
				if(T <= det)	// (before the first's start)
				{
					s = 0.0;
					if(b1 >= 0.0) { t = 0.0; d = c; }
					else if(-b1 >= a11) { t = 1.0; d = a11 + 2.0*b1 + c; }
					else { t = -b1/a11; d = b1*t + c; }
				}
				else	// (before the first's start, beyond the second's end)
				{
					tmp = a01 + b0;
					if(tmp < 0.0)
					{
						t = 1.0;
						if(-tmp >= a00) { s = 1.0; d = a00 + a11 + c + 2.0*(b1 + tmp); }
						else { s = -tmp/a00; d = tmp*s + a11 + 2.0*b1 + c; }
					}
					else
					{
						s = 0.0;
						if(b1 >= 0.0) { t = 0.0; d = c; }
						else if(-b1 >= a11) { t = 1.0; d = a11 + 2.0*b1 + c; }
						else { t = -b1/a11; d = b1*t + c; }
					}
				}
			}
			else	// (before both starts)
			{
				if(b0 < 0.0)
				{
					t = 0.0;
					if(-b0 >= a00) { s = 1.0; d = a00 + 2.0*b0 + c; }
					else { s = -b0/a00; d = b0*s + c; }
				}
				else
				{
					s = 0.0;
					if(b1 >= 0.0) { t = 0.0; d = c; }
					else if(-b1 >= a11) { t = 1.0; d = a11 + 2.0*b1 + c; }
					else { t = -b1/a11; d = b1*t + c; }
				}
			}
		}
	}
	else if(a01 > 0.0)	// (parallel, pointing apart)
	{
		if(b0 >= 0.0) { s = 0.0; t = 0.0; d = c; }
		else if(-b0 <= a00) { s = -b0/a00; t = 0.0; d = b0*s + c; }
		else
		{
			const W b1 = -(W(d1.x)*diff.x + W(d1.y)*diff.y + W(diff.z)*d1.z);
			s = 1.0;
			tmp = a00 + b0;
			if(-tmp >= a01) { t = 1.0; d = a00 + a11 + c + 2.0*(a01 + b0 + b1); }
			else { t = -tmp/a01; d = a00 + 2.0*b0 + c + t*(a11*t + 2.0*(a01 + b1)); }
		}
	}
	else	// (parallel, pointing the same way)
	{
		if(-b0 >= a00) { s = 1.0; t = 0.0; d = a00 + 2.0*b0 + c; }
		else if(b0 <= 0.0) { s = -b0/a00; t = 0.0; d = b0*s + c; }
		else
		{
			const W b1 = -(W(d1.x)*diff.x + W(d1.y)*diff.y + W(diff.z)*d1.z);
			s = 0.0;
			if(b0 >= dot) { t = 1.0; d = a11 + 2.0*b1 + c; }
			else { t = b0/dotW; d = c + t*(2.0*b1 + a11*t); }
		}
	}
	sOut = PxReal(s);
	tOut = PxReal(t);
	return PxAbs(d);
}

// PhysX 2.7's squared distance of a point from a segment given by a start and a direction, its parameter in [0, 1].
W pointSegment27(const PxVec3& o, const PxVec3& dir, const PxVec3& point, PxReal& sOut)
{
	W dx = W(point.x) - o.x, dy = W(point.y) - o.y, dz = W(point.z) - o.z;
	W t = dx*dir.x + dy*dir.y + dz*dir.z;
	if(t <= 0.0)
		t = 0.0;
	else
	{
		const W len = W(dir.x)*dir.x + W(dir.y)*dir.y + W(dir.z)*dir.z;
		if(t >= len) { t = 1.0; dx -= dir.x; dy -= dir.y; dz -= dir.z; }
		else { t /= len; dx -= t*dir.x; dy -= t*dir.y; dz -= t*dir.z; }
	}
	sOut = PxReal(t);
	return dx*dx + dy*dy + dz*dz;
}

// A contact's normal from the field (in the world): along the way from the field's point to the shape's (d, l long), or
// where that is within a tenth of the radius the field's own.
PxVec3 normal27(const Field27& field, const PxTransform& fieldPose, const W d[3], W l, PxReal eps, W x, W z)
{
	if(eps >= l)
		return fieldPose.q.rotate(field.normalAt(x, z));
	const PxQuat& q = fieldPose.q;
	// (2.7.3's rotation: v (2w^2 - 1) + 2w (q x v) + 2 (q.v) q)
	const W w2 = 2.0*W(q.w)*q.w - 1.0;
	const W cx = W(q.y)*d[2] - W(q.z)*d[1], cy = W(q.z)*d[0] - W(q.x)*d[2], cz = W(q.x)*d[1] - W(q.y)*d[0];
	const W dq = W(q.x)*d[0] + W(q.y)*d[1] + W(q.z)*d[2];
	const W inv = 1.0 / l;
	return PxVec3(PxReal((d[0]*w2 + 2.0*q.w*cx + 2.0*dq*q.x) * inv), PxReal((d[1]*w2 + 2.0*q.w*cy + 2.0*dq*q.y) * inv),
		PxReal((d[2]*w2 + 2.0*q.w*cz + 2.0*dq*q.z) * inv));
}

// A contact on the shape: its point (on the world segment at s, or at a ball's middle), less the radius along the normal.
PX_FORCE_INLINE PxVec3 onShape27(const PxVec3& start, const PxVec3& dir, PxReal s, const PxVec3& n, PxReal radius)
{
	return PxVec3(PxReal(W(s)*dir.x + start.x - W(radius)*n.x), PxReal(W(s)*dir.y + start.y - W(radius)*n.y), PxReal(W(s)*dir.z + start.z - W(radius)*n.z));
}

// A point in the field's frame, wide, kept as a float
PxVec3 inFieldFrame27(const PxTransform& fieldPose, const PxVec3& world)
{
	const W v[3] = { W(world.x) - fieldPose.p.x, W(world.y) - fieldPose.p.y, W(world.z) - fieldPose.p.z };
	const PxQuat& q = fieldPose.q;
	const W w2 = 2.0*W(q.w)*q.w - 1.0;
	const W cx = W(q.y)*v[2] - W(q.z)*v[1], cy = W(q.z)*v[0] - W(q.x)*v[2], cz = W(q.x)*v[1] - W(q.y)*v[0];
	const W dq = W(q.x)*v[0] + W(q.y)*v[1] + W(q.z)*v[2];
	return PxVec3(PxReal(v[0]*w2 - 2.0*q.w*cx + 2.0*dq*q.x), PxReal(v[1]*w2 - 2.0*q.w*cy + 2.0*dq*q.y), PxReal(v[2]*w2 - 2.0*q.w*cz + 2.0*dq*q.z));
}

// A ball on the field (a capsule's end), touching only: its middle over the field and under the surface, or within a
// tenth of the radius above it, at its middle with the field's up (none over a hole). Else the nearest points of the
// cells within the radius around it (testEdges: edges and vertices too, else the triangles only), within the radius.
// The cells' range is given back.
void ball27(const Field27& field, const Gu::HeightFieldUtil& util, const PxTransform& fieldPose, const PxVec3& p, const PxVec3& world,
	PxReal radius, bool testEdges, ContactBuffer& contactBuffer, PxU32& minRow, PxU32& maxRow, PxU32& minCol, PxU32& maxCol)
{
	const PxReal eps = radius * 0.1f;
	const PxReal radiusSquared = radius * radius;
	const W fx = W(p.x) * field.invRowScale, fz = W(p.z) * field.invColumnScale;
	const PxReal radiusRows = PxAbs(field.invRowScale) * radius, radiusCols = PxAbs(field.invColumnScale) * radius;
	minRow = Field27::low(fx - radiusRows, field.rows - 2);
	maxRow = Field27::high(fx + radiusRows, field.rows - 1);
	minCol = Field27::low(fz - radiusCols, field.cols - 2);
	maxCol = Field27::high(fz + radiusCols, field.cols - 1);
	if(fx >= 0.0 && fz >= 0.0 && fx < W(field.rows - 1) && fz < W(field.cols - 1))
	{
		PxU32 r, c;
		W fracX, fracZ;
		field.cell(fx, fz, r, c, fracX, fracZ);
		const W delta = W(p.y) - field.heightAt(r, c, fracX, fracZ) * field.heightScale;
		if(field.inside(delta, eps))
		{
			const PxU32 tri = field.triangleAt(r, c, fracX, fracZ);
			const bool upright = field.hf.getThicknessFast() <= 0.0f;
			const PxVec3 up = fieldPose.q.getBasisVector1();
			if(!field.hole(tri))
				contactBuffer.contact(world, upright ? up : -up, PxReal(upright ? delta - radius : -delta - radius), tri);
			return;
		}
	}
	for(PxU32 r = minRow; r < maxRow; r++)
	{
		for(PxU32 c = minCol; c < maxCol; c++)
		{
			PxVec3 points[11];
			PxU32 faces[11];
			const PxU32 n = field.closestOnCell(r, c, p, testEdges, util, points, faces);
			for(PxU32 k=0;k<n;k++)
			{
				const W d[3] = { W(p.x) - points[k].x, W(p.y) - points[k].y, W(p.z) - points[k].z };
				if(!field.opposite(d[1]))
					continue;
				const W ll = d[0]*d[0] + d[1]*d[1] + d[2]*d[2];
				if(ll > radiusSquared)
					continue;
				const W l = sqrt(ll);
				const PxVec3 normal = normal27(field, fieldPose, d, l, eps, points[k].x, points[k].z);
				contactBuffer.contact(onShape27(world, PxVec3(0.0f), 0.0f, normal, radius), normal, PxReal(l - radius), faces[k]);
			}
		}
	}
}
}

namespace physx
{
namespace Gu
{
// Touching only, the capsule's segment from the end its axis points to. Each end as a ball on the field (ball27) over the
// triangles only. Then over the cells the segment's ends reach within the radius, row by row: each vertex's edges (along
// the columns but on the last column, the diagonal, along the rows but on the last row) met within the radius, not at
// their ends but for those along the columns, and the vertex itself if the field turns there
// (Gu::HeightField::isCollisionVertex).
bool contactCapsuleHeightfield27(GU_CONTACT_METHOD_ARGS)
{
	PX_UNUSED(cache);
	PX_UNUSED(params);
	PX_UNUSED(renderOutput);

	const PxCapsuleGeometry& shapeCapsule = shape0.get<const PxCapsuleGeometry>();
	const PxHeightFieldGeometryLL& hfGeom = shape1.get<const PxHeightFieldGeometryLL>();
	const Field27 field(hfGeom);
	if(field.rows < 2 || field.cols < 2)
		return false;
	const PxReal radius = shapeCapsule.radius;
	const PxReal radiusSquared = radius * radius;
	const PxReal eps = radius * 0.1f;
	const PxTransform fieldPose = transform1 * PxTransform(field.offset);
	const PxVec3 axis = transform0.q.getBasisVector0() * shapeCapsule.halfHeight;
	const PxVec3 worldEnds[2] = { transform0.p + axis, transform0.p - axis };
	const PxVec3 worldDir = worldEnds[1] - worldEnds[0];
	const PxVec3 ends[2] = { inFieldFrame27(fieldPose, worldEnds[0]), inFieldFrame27(fieldPose, worldEnds[1]) };
	const PxVec3 dir = ends[1] - ends[0];
	const Gu::HeightFieldUtil hfUtil(hfGeom);
	PxU32 minRowAll = 0xffffffff, maxRowAll = 0, minColAll = 0xffffffff, maxColAll = 0;
	for(PxU32 i=0;i<2;i++)
	{
		PxU32 minRow, maxRow, minCol, maxCol;
		ball27(field, hfUtil, fieldPose, ends[i], worldEnds[i], radius, false, contactBuffer, minRow, maxRow, minCol, maxCol);
		minRowAll = PxMin(minRowAll, minRow);
		maxRowAll = PxMax(maxRowAll, maxRow);
		minColAll = PxMin(minColAll, minCol);
		maxColAll = PxMax(maxColAll, maxCol);
	}

	for(PxU32 r = minRowAll; r <= maxRowAll; r++)
	{
		for(PxU32 c = minColAll; c <= maxColAll; c++)
		{
			const PxU32 first = c == maxColAll ? 2 : 0, last = r != maxRowAll ? 3 : 1;
			for(PxU32 e = first; e < last; e++)
			{
				const PxU32 face = field.edgeFace(r, c, e);
				if(face == 0xffffffff)
					continue;
				PxVec3 origin, edgeDir;
				field.edge(r, c, e, origin, edgeDir);
				PxReal s, t;
				const W ll = segmentSegment27(ends[0], dir, origin, edgeDir, s, t);
				if(!(ll < radiusSquared) || t < 0.0f || t > 1.0f || (e != 0 && (t == 0.0f || t == 1.0f)))
					continue;
				const W d[3] = { (W(dir.x)*s + ends[0].x) - (W(t)*edgeDir.x + origin.x), (W(dir.y)*s + ends[0].y) - (W(t)*edgeDir.y + origin.y),
					(W(dir.z)*s + ends[0].z) - (W(t)*edgeDir.z + origin.z) };
				if(!field.opposite(d[1]))
					continue;
				const W l = sqrt(ll);
				const PxVec3 n = normal27(field, fieldPose, d, l, eps, W(t)*edgeDir.x + origin.x, W(t)*edgeDir.z + origin.z);
				contactBuffer.contact(onShape27(worldEnds[0], worldDir, s, n, radius), n, PxReal(l - radius), face);
			}
			const PxU32 v = field.sample(r, c);
			if(!hfUtil.isCollisionVertex(v, v / field.cols, v % field.cols))
				continue;
			const PxVec3 vertex = field.vertex(r, c);
			PxReal s;
			const W ll = pointSegment27(ends[0], dir, vertex, s);
			if(!(ll < radiusSquared))
				continue;
			const W d[3] = { (W(dir.x)*s + ends[0].x) - vertex.x, (W(dir.y)*s + ends[0].y) - vertex.y, (W(dir.z)*s + ends[0].z) - vertex.z };
			if(!field.opposite(d[1]))
				continue;
			const W l = sqrt(ll);
			const PxVec3 n = normal27(field, fieldPose, d, l, eps, vertex.x, vertex.z);
			contactBuffer.contact(onShape27(worldEnds[0], worldDir, s, n, radius), n, PxReal(l - radius), field.vertexFace(r, c, hfUtil));
		}
	}
	return contactBuffer.count > 0;
}


// Touching only, a ball as one of the capsule's ends (ball27), its cells' edges and vertices tested too (2.7.3's own
// ball generator)
bool contactSphereHeightfield27(GU_CONTACT_METHOD_ARGS)
{
	PX_UNUSED(cache);
	PX_UNUSED(params);
	PX_UNUSED(renderOutput);

	const PxSphereGeometry& shapeSphere = shape0.get<const PxSphereGeometry>();
	const PxHeightFieldGeometryLL& hfGeom = shape1.get<const PxHeightFieldGeometryLL>();
	const Field27 field(hfGeom);
	if(field.rows < 2 || field.cols < 2)
		return false;
	const PxTransform fieldPose = transform1 * PxTransform(field.offset);
	const Gu::HeightFieldUtil hfUtil(hfGeom);
	PxU32 minRow, maxRow, minCol, maxCol;
	ball27(field, hfUtil, fieldPose, inFieldFrame27(fieldPose, transform0.p), transform0.p, shapeSphere.radius, true, contactBuffer,
		minRow, maxRow, minCol, maxCol);
	return contactBuffer.count > 0;
}

// PhysX 2.7's distance of two segments (segmentSegment27), for its segment-triangle distance (GuDistanceSegmentTriangle.cpp)
PxReal distanceSegmentSegmentSquared27(const PxVec3& origin0, const PxVec3& dir0, const PxVec3& origin1, const PxVec3& dir1, PxReal* s, PxReal* t)
{
	PxReal sOut, tOut;
	const W d = segmentSegment27(origin0, dir0, origin1, dir1, sOut, tOut);
	if(s)
		*s = sOut;
	if(t)
		*t = tOut;
	return PxReal(d);
}
}//Gu
}//physx
