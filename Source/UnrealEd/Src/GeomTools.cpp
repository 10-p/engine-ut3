/*=============================================================================
 Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 =============================================================================*/

#include "UnrealEd.h"
#include "GeomTools.h"

/** Util struct for storing a set of planes defining a convex region, with neighbour information. */
struct FHullPlanes
{
	TArray<FPlane>	Planes;
	TArray<INT>		PlaneNeighbour;
	TArray<FLOAT>	PlaneNeighbourArea;

	/** 
	 *	Util for removing redundany planes from the hull. 
	 *	Also calculates area of connection
	 */
	void RemoveRedundantPlanes()
	{
		check(Planes.Num() == PlaneNeighbour.Num());

		// For each plane
		for(INT i=Planes.Num()-1; i>=0; i--)
		{
			// Build big-ass polygon
			FPoly Polygon;
			Polygon.Normal = Planes(i);

			FVector AxisX, AxisY;
			Polygon.Normal.FindBestAxisVectors(AxisX,AxisY);

			const FVector Base = Planes(i) * Planes(i).W;

			new(Polygon.Vertices) FVector(Base + AxisX * HALF_WORLD_MAX + AxisY * HALF_WORLD_MAX);
			new(Polygon.Vertices) FVector(Base - AxisX * HALF_WORLD_MAX + AxisY * HALF_WORLD_MAX);
			new(Polygon.Vertices) FVector(Base - AxisX * HALF_WORLD_MAX - AxisY * HALF_WORLD_MAX);
			new(Polygon.Vertices) FVector(Base + AxisX * HALF_WORLD_MAX - AxisY * HALF_WORLD_MAX);

			// Clip away each plane
			for(INT j=0; j<Planes.Num(); j++)
			{
				if(i != j)
				{
					if(!Polygon.Split(-FVector(Planes(j)), Planes(j) * Planes(j).W))
					{
						// At this point we clipped away all the polygon - so this plane is redundant - remove!
						Polygon.Vertices.Empty();

						Planes.Remove(i);
						PlaneNeighbour.Remove(i);

						break;
					}
				}
			}

			// If we still have a polygon left - this is a neighbour - calculate area of connection.
			if(Polygon.Vertices.Num() > 0)
			{
				// Insert at front - we are walking planes from end to start.
				PlaneNeighbourArea.InsertItem(Polygon.Area(), 0);
			}
		}

		check(PlaneNeighbourArea.Num() == PlaneNeighbour.Num());
		check(Planes.Num() == PlaneNeighbour.Num());
	}
};
	
void CreateVoronoiRegions( const FBox& StartBox, const TArray<FVector>& Points, const FVector& PlaneBias, TArray<FVoronoiRegion>& OutRegions )
{
	OutRegions.Empty();

	// Return empty array if input was empty.
	if(Points.Num() == 0)
	{
		return;
	}

	// Initialise output array - one entry for each point. 
	OutRegions.AddZeroed(Points.Num());

	// Init temp storage for hull planes.
	TArray<FHullPlanes> RegionPlanes;
	RegionPlanes.AddZeroed(Points.Num());

	// Initialise first entry giving it entire region
	FKConvexElem& InitChunk = OutRegions(0).ConvexElem;

	FVector BoxExtent, BoxCenter;
	StartBox.GetCenterAndExtents(BoxCenter, BoxExtent);

	FLOAT	Signs[2] = { -1.0f, 1.0f };
	for(INT X = 0;X < 2;X++)
	{
		for(INT Y = 0;Y < 2;Y++)
		{
			for(INT Z = 0;Z < 2;Z++)
			{
				FVector	Corner(Signs[X] * BoxExtent.X, Signs[Y] * BoxExtent.Y, Signs[Z] * BoxExtent.Z);
				Corner += BoxCenter;

				InitChunk.VertexData.AddItem(Corner);
			}
		}
	}
	InitChunk.GenerateHullData();

	FMatrix PlaneBiasTM = FScaleMatrix(PlaneBias);

	// Remember the planes that make up the initial shape.
	TArray<FPlane> InitPlanes = InitChunk.FacePlaneData;
	// Init neighbours are all INDEX_NONE
	TArray<INT> InitNeighbours;
	InitNeighbours.Add(InitPlanes.Num());
	for(INT i=0; i<InitPlanes.Num(); i++)
	{
		InitNeighbours(i) = INDEX_NONE;
	}

	RegionPlanes(0).Planes = InitPlanes;
	RegionPlanes(0).PlaneNeighbour = InitNeighbours;

	// Then add each subsequent chunk - incrementally building the voronoi regions
	// We do this by looking at each existing chunk and seeing if the plane between the new point and their point affects their hull.
	for(INT PointIdx=1; PointIdx<Points.Num(); PointIdx++)
	{
		const FVector& Point = Points(PointIdx); 
		RegionPlanes(PointIdx).Planes = InitPlanes;
		RegionPlanes(PointIdx).PlaneNeighbour = InitNeighbours;

		TArray<FVector> DummySnap;

		// Iterate over each existing chunk
		for(INT TestIdx=0; TestIdx < PointIdx; TestIdx++)
		{
			const FVector& TestP = Points(TestIdx);
			// Find midpoint between points
			const FVector MidP = 0.5f * (Point + TestP);
			// Find normal - normalize vector between points
			FVector PNormal = (TestP - Point);
			// Apply scaling and renormalize
			PNormal = PlaneBiasTM.TransformNormal(PNormal).SafeNormal();
			
			// Splitting plane is then:
			const FPlane SplitPlane(MidP, PNormal);

			// See if the test chunk is completely on the other side of this split plane.
			// If it is, adding this point has no affect on it.
			if(!OutRegions(TestIdx).ConvexElem.IsOutsidePlane(SplitPlane))
			{
				// If this plane does affect the test chunk, add plane to both chunks
				RegionPlanes(TestIdx).Planes.AddItem(SplitPlane.Flip());
				RegionPlanes(TestIdx).PlaneNeighbour.AddItem(PointIdx);

				RegionPlanes(PointIdx).Planes.AddItem(SplitPlane);
				RegionPlanes(PointIdx).PlaneNeighbour.AddItem( TestIdx );

				// Rebuild test chunk - so verts are up to date for testing.
				OutRegions(TestIdx).ConvexElem.HullFromPlanes(RegionPlanes(TestIdx).Planes, DummySnap);
			}
		}

		// Now we finalise this chunk from all its planes.
		OutRegions(PointIdx).ConvexElem.HullFromPlanes(RegionPlanes(PointIdx).Planes, DummySnap);
	}

	// Remove redundant neighbours and copy info into output voronoi regions.
	check(OutRegions.Num() == RegionPlanes.Num());
	for(INT RegionIdx=0; RegionIdx<RegionPlanes.Num(); RegionIdx++)
	{
		// Remove redundant planes, calc neighbour connection info
		RegionPlanes(RegionIdx).RemoveRedundantPlanes();
		// Use plane info from voronoi, rather than after convex processing.
		OutRegions(RegionIdx).ConvexElem.FacePlaneData = RegionPlanes(RegionIdx).Planes;
		// Copy neighbour information
		OutRegions(RegionIdx).Neighbours = RegionPlanes(RegionIdx).PlaneNeighbour;
		OutRegions(RegionIdx).NeighbourDims = RegionPlanes(RegionIdx).PlaneNeighbourArea;
		check(OutRegions(RegionIdx).Neighbours.Num() == OutRegions(RegionIdx).ConvexElem.FacePlaneData.Num());
	}
}

/** Temp vertex struct for one vert of a static mesh triangle. */
struct FClipSMVertex
{
	FVector Pos;
	FVector2D UVs[8];
	FColor Color;
};

/** */
FClipSMVertex GetVert(const FStaticMeshTriangle* Tri, INT VertIndex)
{
	check(VertIndex>=0 && VertIndex<3);

	FClipSMVertex Result;
	Result.Pos = Tri->Vertices[VertIndex];
	for(INT i=0; i<8; i++)
	{
		Result.UVs[i] = Tri->UVs[VertIndex][i];
	}
	Result.Color = Tri->Colors[VertIndex];
	return Result;
}

/** */
void SetVert(FStaticMeshTriangle* Tri, INT VertIndex, const FClipSMVertex& Vert)
{
	check(VertIndex>=0 && VertIndex<3);

	Tri->Vertices[VertIndex] = Vert.Pos;
	for(INT i=0; i<8; i++)
	{
		Tri->UVs[VertIndex][i] = Vert.UVs[i];
	}
	Tri->Colors[VertIndex] = Vert.Color;
}

/** Take two static mesh verts and interpolate all values between them */
FClipSMVertex InterpolateVert(const FClipSMVertex& V0, const FClipSMVertex& V1, FLOAT Alpha)
{
	FClipSMVertex Result;

	// Handle dodgy alpha
	if(Alpha < 0.f || Alpha > 1.f || appIsNaN(Alpha) || !appIsFinite(Alpha))
	{
		Result = V1;
		return Result;
	}

	Result.Pos = Lerp(V0.Pos, V1.Pos, Alpha);
	for(INT i=0; i<8; i++)
	{
		Result.UVs[i] = Lerp(V0.UVs[i], V1.UVs[i], Alpha);
	}
	
	Result.Color.R = Clamp( appTrunc(Lerp(FLOAT(V0.Color.R), FLOAT(V1.Color.R), Alpha)), 0, 255 );
	Result.Color.G = Clamp( appTrunc(Lerp(FLOAT(V0.Color.G), FLOAT(V1.Color.G), Alpha)), 0, 255 );
	Result.Color.B = Clamp( appTrunc(Lerp(FLOAT(V0.Color.B), FLOAT(V1.Color.B), Alpha)), 0, 255 );
	Result.Color.A = Clamp( appTrunc(Lerp(FLOAT(V0.Color.A), FLOAT(V1.Color.A), Alpha)), 0, 255 );
	return Result;
}

/** Take the input mesh and cut it with supplied plane, creating new verts etc. Also outputs new edges created on the plane. */
void ClipMeshWithPlane( TArray<FStaticMeshTriangle>& OutTris, TArray<FUtilEdge3D>& OutClipEdges, const FStaticMeshTriangle* InTris, INT InNumTris, const FPlane& Plane )
{
	// Iterate over each source triangle
	for(INT TriIdx=0; TriIdx<InNumTris; TriIdx++)
	{
		const FStaticMeshTriangle* SrcTri = &InTris[TriIdx];

		// Calculate which verts are beyond clipping plane
		FLOAT PlaneDist[3];
		for(INT i=0; i<3; i++)
		{
			PlaneDist[i] = Plane.PlaneDot(SrcTri->Vertices[i]);
		}

		TArray<FClipSMVertex> FinalVerts;
		FUtilEdge3D NewClipEdge;
		INT ClippedEdges = 0;

		for(INT EdgeIdx = 0; EdgeIdx < 3; EdgeIdx++)
		{
			INT ThisVert = EdgeIdx;

			// If start vert is inside, add it.
			if(PlaneDist[ThisVert] < 0.f)
			{
				FinalVerts.AddItem( GetVert(SrcTri, ThisVert) );
			}

			// If start and next vert are on opposite sides, add intersection
			INT NextVert = (EdgeIdx+1)%3;

			if(PlaneDist[EdgeIdx] * PlaneDist[NextVert] < 0.f)
			{
				// Find distance along edge that plane is
				FLOAT Alpha = -PlaneDist[ThisVert] / (PlaneDist[NextVert] - PlaneDist[ThisVert]);
				// Interpolate vertex params to that point
				FClipSMVertex InterpVert = InterpolateVert(GetVert(SrcTri, ThisVert), GetVert(SrcTri, NextVert), Alpha);
				// Save vert
				FinalVerts.AddItem(InterpVert);

				// When we make a new edge on the surface of the clip plane, save it off.
				if(ClippedEdges == 0)
				{
					NewClipEdge.V0 = InterpVert.Pos;
				}
				else
				{
					NewClipEdge.V1 = InterpVert.Pos;
				}
				ClippedEdges++;
			}
		}
		
		// JTODO: Handle other cases gracefully - might happen due to precision.
		if(FinalVerts.Num() == 3)
		{
			FStaticMeshTriangle NewTri = *SrcTri;
			SetVert(&NewTri, 0, FinalVerts(0));
			SetVert(&NewTri, 1, FinalVerts(1));
			SetVert(&NewTri, 2, FinalVerts(2));
			OutTris.AddItem(NewTri);
		}
		// With 4 verts, we create 2 new triangles. Take care with winding order.
		else if(FinalVerts.Num() == 4)
		{
			FStaticMeshTriangle NewTri = *SrcTri;
			SetVert(&NewTri, 0, FinalVerts(0));
			SetVert(&NewTri, 1, FinalVerts(1));
			SetVert(&NewTri, 2, FinalVerts(2));
			OutTris.AddItem(NewTri);

			SetVert(&NewTri, 0, FinalVerts(0));
			SetVert(&NewTri, 1, FinalVerts(2));
			SetVert(&NewTri, 2, FinalVerts(3));
			OutTris.AddItem(NewTri);
		}

		// If we created a new edge, save that off here as well
		if(ClippedEdges == 2)
		{
			OutClipEdges.AddItem(NewClipEdge);
		}
	}
}

/** Take a set of 3D Edges and project them onto the supplied plane. Also returns matrix use to convert them back into 3D edges. */
void ProjectEdges( TArray<FUtilEdge2D>& Out2DEdges, FMatrix& ToWorld, const TArray<FUtilEdge3D>& In3DEdges, const FPlane& InPlane )
{
	// Build matrix to transform verts into plane space
	FVector BasisX, BasisY, BasisZ;
	BasisZ = InPlane;
	BasisZ.FindBestAxisVectors(BasisX, BasisY);
	ToWorld = FMatrix( BasisX, BasisY, InPlane, BasisZ * InPlane.W );

	Out2DEdges.Add( In3DEdges.Num() );
	for(INT i=0; i<In3DEdges.Num(); i++)
	{
		FVector P = ToWorld.InverseTransformFVector(In3DEdges(i).V0);
		Out2DEdges(i).V0.X = P.X;
		Out2DEdges(i).V0.Y = P.Y;

		P = ToWorld.InverseTransformFVector(In3DEdges(i).V1);
		Out2DEdges(i).V1.X = P.X;
		Out2DEdges(i).V1.Y = P.Y;
	}
}

/** End of one edge and start of next must be less than this to connect them. */
static FLOAT EdgeMatchTolerance = 0.01f;

/** Util to look for best next edge start from Start. Returns FALSE if no good next edge found. Edge is removed from InEdgeSet when found. */
static UBOOL FindNextEdge(FUtilEdge2D& OutNextEdge, const FVector2D& Start, TArray<FUtilEdge2D>& InEdgeSet)
{
	FLOAT ClosestDist = BIG_NUMBER;
	FUtilEdge2D OutEdge;
	INT OutEdgeIndex = INDEX_NONE;
	// Search set of edges for one that starts closest to Start
	for(INT i=0; i<InEdgeSet.Num(); i++)
	{
		FLOAT Dist = (InEdgeSet(i).V0 - Start).Size();
		if(Dist < ClosestDist)
		{
			ClosestDist = Dist;
			OutNextEdge = InEdgeSet(i);
			OutEdgeIndex = i;
		}

		Dist = (InEdgeSet(i).V1 - Start).Size();
		if(Dist < ClosestDist)
		{
			ClosestDist = Dist;
			OutNextEdge = InEdgeSet(i);
			Swap(OutNextEdge.V0, OutNextEdge.V1);
			OutEdgeIndex = i;
		}
	}

	// If next edge starts close enough return it
	if(ClosestDist < EdgeMatchTolerance)
	{
		check(OutEdgeIndex != INDEX_NONE);
		InEdgeSet.Remove(OutEdgeIndex);
		return TRUE;
	}
	// No next edge found.
	else
	{
		return FALSE;
	}
}

/** 
 *	Make sure that polygon winding is always consistent - cross product between successive edges is positive. 
 *	This function also remove co-linear edges.
 */
static void FixPolyWinding(FUtilPoly2D& Poly)
{
	FLOAT TotalAngle = 0.f;
	for(INT i=Poly.Verts.Num()-1; i>=0; i--)
	{
		// Triangle is 'this' vert plus the one before and after it
		INT AIndex = (i==0) ? Poly.Verts.Num()-1 : i-1;
		INT BIndex = i;
		INT CIndex = (i+1)%Poly.Verts.Num();

		FLOAT ABDist = (Poly.Verts(BIndex) - Poly.Verts(AIndex)).Size();
		FVector2D ABEdge = (Poly.Verts(BIndex) - Poly.Verts(AIndex)).SafeNormal();

		FLOAT BCDist = (Poly.Verts(CIndex) - Poly.Verts(BIndex)).Size();
		FVector2D BCEdge = (Poly.Verts(CIndex) - Poly.Verts(BIndex)).SafeNormal();

		// See if points are co-incident or edges are co-linear - if so, remove.
		if(ABDist < 0.01f || BCDist < 0.01f || ABEdge.Equals(BCEdge, 0.01f))
		{
			Poly.Verts.Remove(i);
		}
		else
		{
			TotalAngle += appAsin(ABEdge ^ BCEdge);
		}
	}

	// If total angle is negative, reverse order.
	if(TotalAngle < 0.f)
	{
		INT NumVerts = Poly.Verts.Num();

		TArray<FVector2D> NewVerts;
		NewVerts.Add(NumVerts);

		for(INT i=0; i<NumVerts; i++)
		{
			NewVerts(i) = Poly.Verts(NumVerts-(1+i));
		}
		Poly.Verts = NewVerts;
	}
}

/** Given a set of edges, find the set of closed polygons created by them. */
void Buid2DPolysFromEdges(TArray<FUtilPoly2D>& OutPolys, const TArray<FUtilEdge2D>& InEdges)
{
	TArray<FUtilEdge2D> EdgeSet = InEdges;

	// While there are still edges to process..
	while(EdgeSet.Num() > 0)
	{
		// Initialise new polygon with the first edge in the set
		FUtilPoly2D NewPoly;
		FUtilEdge2D FirstEdge = EdgeSet.Pop();

		NewPoly.Verts.AddItem(FirstEdge.V0);
		NewPoly.Verts.AddItem(FirstEdge.V1);

		// Now we keep adding edges until we can't find any more
		FVector2D PolyEnd = NewPoly.Verts( NewPoly.Verts.Num()-1 );
		FUtilEdge2D NextEdge;
		while( FindNextEdge(NextEdge, PolyEnd, EdgeSet) )
		{
			NewPoly.Verts.AddItem(NextEdge.V1);
			PolyEnd = NewPoly.Verts( NewPoly.Verts.Num()-1 );
		}

		// After walking edges see if we have a closed polygon.
		FLOAT CloseDist = (NewPoly.Verts(0) - NewPoly.Verts( NewPoly.Verts.Num()-1 )).Size();
		if(NewPoly.Verts.Num() >= 4 && CloseDist < EdgeMatchTolerance)
		{
			// Remove last vert - its basically a duplicate of the first.
			NewPoly.Verts.Remove( NewPoly.Verts.Num()-1 );

			// Make sure winding is correct.
			FixPolyWinding(NewPoly);

			// Add to set of output polys.
			OutPolys.AddItem(NewPoly);
		}
	}
}

/** Given three direction vectors, indicates if A and B are on the same 'side' of Vec. */
static UBOOL VectorsOnSameSide(const FVector2D& Vec, const FVector2D& A, const FVector2D& B)
{
	FLOAT CrossA = Vec ^ A;
	FLOAT CrossB = Vec ^ B;
	return (CrossA * CrossB) > 0.f;
}

/** Util to see if P lies within triangle created by A, B and C. */
static UBOOL PointInTriangle(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& P)
{
	// Cross product indicates which 'side' of the vector the point is on
	// If its on the same side as the remaining vert for all edges, then its inside.	
	if( VectorsOnSameSide(B-A, P-A, C-A) &&
		VectorsOnSameSide(C-B, P-B, A-B) &&
		VectorsOnSameSide(A-C, P-C, B-C) )
	{
		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

/** Given a 2D polygon, decompose into triangles and append to OutTris. Also generate UV co-ords. */
void Triangulate2DPoly(TArray<FUtilTri2D>& OutTris, const FUtilPoly2D& InPoly)
{
	// Can't work if not enough verts for 1 triangle
	if(InPoly.Verts.Num() < 3)
	{
		return;
	}

	// Vertices of polygon in order - make a copy we are going to modify.
	TArray<FVector2D> PolyVerts = InPoly.Verts;

	// Keep iterating while there are still vertices
	while(PolyVerts.Num() > 3)
	{
		// Look for an 'ear' triangle
		UBOOL bFoundEar = FALSE;
		for(INT VertIdx=0; VertIdx<PolyVerts.Num(); VertIdx++)
		{
			// Triangle is 'this' vert plus the one before and after it
			INT AIndex = (VertIdx==0) ? PolyVerts.Num()-1 : VertIdx-1;
			INT BIndex = VertIdx;
			INT CIndex = (VertIdx+1)%PolyVerts.Num();

			// Check that this vertex is convex (cross product must be positive)
			FVector2D ABEdge = PolyVerts(BIndex) - PolyVerts(AIndex);
			FVector2D BCEdge = PolyVerts(CIndex) - PolyVerts(BIndex);
			if((ABEdge ^ BCEdge) < 0.f)
			{
				continue;
			}

			UBOOL bFoundVertInside = FALSE;
			// Look through all verts before this in array to see if any are inside triangle
			for(INT i=0; i<AIndex && !bFoundVertInside; i++)
			{
				if( PointInTriangle(PolyVerts(AIndex), PolyVerts(BIndex), PolyVerts(CIndex), PolyVerts(i)) )
				{
					bFoundVertInside = TRUE;
				}
			}

			// Look through all verts after this in array to see if any are inside triangle
			for(INT i=CIndex+1; i<PolyVerts.Num() && !bFoundVertInside; i++)
			{
				if( PointInTriangle(PolyVerts(AIndex), PolyVerts(BIndex), PolyVerts(CIndex), PolyVerts(i)) )
				{
					bFoundVertInside = TRUE;
				}
			}

			// Triangle with no verts inside - its an 'ear'! 
			if(!bFoundVertInside)
			{
				// Add to output list..
				FUtilTri2D NewTri;
				NewTri.Verts[0] = FUtilVertex2D(PolyVerts(AIndex));
				NewTri.Verts[1] = FUtilVertex2D(PolyVerts(BIndex));
				NewTri.Verts[2] = FUtilVertex2D(PolyVerts(CIndex));
				OutTris.AddItem(NewTri);

				// And remove vertex from polygon
				PolyVerts.Remove(VertIdx);

				bFoundEar = TRUE;
				break;
			}
		}

		// If we couldn't find an 'ear' it indicates something is bad with this polygon - discard triangles and return.
		if(!bFoundEar)
		{
			debugf(TEXT("Triangulation of poly failed."));
			OutTris.Empty();
			return;
		}
	}

	// Once we are down to 3 verts, last triangle is just those.
	// Add to output list..
	FUtilTri2D NewTri;
	NewTri.Verts[0] = FUtilVertex2D(PolyVerts(0));
	NewTri.Verts[1] = FUtilVertex2D(PolyVerts(1));
	NewTri.Verts[2] = FUtilVertex2D(PolyVerts(2));
	OutTris.AddItem(NewTri);
}


/** Transform triangle from 2D to 3D static-mesh triangle. */
FStaticMeshTriangle Transform2DTriToSMTri(const FUtilTri2D& InTri, const FMatrix& InMatrix)
{
	FStaticMeshTriangle Result;
	appMemzero(&Result, sizeof(FStaticMeshTriangle));

	Result.Vertices[0] = InMatrix.TransformFVector( FVector(InTri.Verts[0].Pos.X, InTri.Verts[0].Pos.Y, 0.f) );
	Result.UVs[0][0] = InTri.Verts[0].UV;

	Result.Vertices[1] = InMatrix.TransformFVector( FVector(InTri.Verts[1].Pos.X, InTri.Verts[1].Pos.Y, 0.f) );
	Result.UVs[1][0] = InTri.Verts[1].UV;

	Result.Vertices[2] = InMatrix.TransformFVector( FVector(InTri.Verts[2].Pos.X, InTri.Verts[2].Pos.Y, 0.f) );
	Result.UVs[2][0] = InTri.Verts[2].UV;

	return Result;
}

/** Does a simple box map onto this 2D polygon. */
void GeneratePolyUVs(TArray<FUtilTri2D>& Tris)
{
	// First work out 2D bounding box for tris.
	FVector2D Min(BIG_NUMBER, BIG_NUMBER);
	FVector2D Max(-BIG_NUMBER, -BIG_NUMBER);

	for(INT i=0; i<Tris.Num(); i++)
	{
		const FUtilTri2D& Tri = Tris(i);
		for(INT j=0; j<3; j++)
		{
			Min.X = ::Min(Tri.Verts[j].Pos.X, Min.X);
			Min.Y = ::Min(Tri.Verts[j].Pos.Y, Min.Y);

			Max.X = ::Max(Tri.Verts[j].Pos.X, Max.X);
			Max.Y = ::Max(Tri.Verts[j].Pos.Y, Max.Y);
		}
	}

	FVector2D Extent = Max - Min;

	// Then use this to generate UVs
	for(INT i=0; i<Tris.Num(); i++)
	{
		FUtilTri2D& Tri = Tris(i);
		for(INT j=0; j<3; j++)
		{
			Tri.Verts[j].UV.X = (Tri.Verts[j].Pos.X - Min.X)/Extent.X;
			Tri.Verts[j].UV.Y = (Tri.Verts[j].Pos.Y - Min.Y)/Extent.Y;
		}
	}
}

/** Util to generate a random number in a range. */
static FLOAT RandRange( FLOAT InMin, FLOAT InMax )
{
	return InMin + (InMax - InMin) * appFrand();
}

struct FCluster
{
	FVector ClusterPosAccum;
	INT ClusterSize;
};

/** Given a set of points, and current set of cluster centers, iterate to move clusters based on points. */
void GenerateClusterCenters(TArray<FVector>& Clusters, const TArray<FVector>& Points, INT NumIterations)
{
	// Check we have >0 points and clusters
	if(Points.Num() == 0 || Clusters.Num() == 0)
	{
		return;
	}

	// Then iterate
	for(INT ItCount=0; ItCount<NumIterations; ItCount++)
	{
		// Temp storage for each cluster
		TArray<FCluster> ClusterData;
		ClusterData.AddZeroed( Clusters.Num() );

		// Classify each point - find closest cluster center
		for(INT i=0; i<Points.Num(); i++)
		{
			const FVector& Pos = Points(i);

			// Iterate over all clusters to find closes one
			INT NearestClusterIndex = INDEX_NONE;
			FLOAT NearestClusterDist = BIG_NUMBER;
			for(INT j=0; j<Clusters.Num() ; j++)
			{
				FLOAT Dist = (Pos - Clusters(j)).Size();
				if(Dist < NearestClusterDist)
				{
					NearestClusterDist = Dist;
					NearestClusterIndex = j;
				}
			}
			// Update its info with this point
			check(NearestClusterIndex != INDEX_NONE);
			ClusterData(NearestClusterIndex).ClusterPosAccum += Pos;
			ClusterData(NearestClusterIndex).ClusterSize++;
		}

		// All points classified - update cluster center as average of membership
		for(INT i=0; i<Clusters.Num(); i++)
		{
			if(ClusterData(i).ClusterSize > 0)
			{
				Clusters(i) = ClusterData(i).ClusterPosAccum / (FLOAT)ClusterData(i).ClusterSize;
			}
		}
	}
}

/** Rotate verts in triangle by one space (1->2, 0->1, 2->0) */
static void RotateVerts(FStaticMeshTriangle& Tri)
{
	FVector TempV = Tri.Vertices[2];
	Tri.Vertices[2] = Tri.Vertices[1];
	Tri.Vertices[1] = Tri.Vertices[0];
	Tri.Vertices[0] = TempV;

	FColor TempC = Tri.Colors[2];
	Tri.Colors[2] = Tri.Colors[1];
	Tri.Colors[1] = Tri.Colors[0];
	Tri.Colors[0] = TempC;

	for(INT i=0; i<8; i++)
	{
		FVector2D TempUV = Tri.UVs[2][i];
		Tri.UVs[2][i] = Tri.UVs[1][i];
		Tri.UVs[1][i] = Tri.UVs[0][i];
		Tri.UVs[0][i] = TempUV;
	}
}

/** Compare all aspects of two verts of two triangles to see if they are the same. */
static UBOOL VertsAreEqual(FStaticMeshTriangle& TriA, INT IndexA, FStaticMeshTriangle& TriB, INT IndexB)
{
	if( !TriA.Vertices[IndexA].Equals(TriB.Vertices[IndexB], THRESH_POINTS_ARE_SAME) )
	{
		return FALSE;
	}

	if( TriA.Colors[IndexA] != TriB.Colors[IndexB] )
	{
		return FALSE;
	}

	for(INT i=0; i<8; i++)
	{
		if( !TriA.UVs[IndexA][i].Equals(TriB.UVs[IndexB][i], THRESH_POINTS_ARE_SAME) )
		{
			return FALSE;
		}
	}

	return TRUE;
}

/** 
 *	Util that rotates triangle vert order to try and get edge 0-1 on one tri to be the same as edge 1-0 on the other.
 *	Returns TRUE when that is made so, FALSE if it fails.
 */
static UBOOL MatchTriEdges(FStaticMeshTriangle& TriA, FStaticMeshTriangle& TriB)
{
	for(INT i=0; i<3; i++)
	{
		for(INT j=0; j<3; j++)
		{
			if( VertsAreEqual(TriA, 0, TriB, 1) && VertsAreEqual(TriA, 1, TriB, 0) )
			{
				return TRUE;
			}

			RotateVerts(TriB);
		}

		RotateVerts(TriA);
	}

	return FALSE;
}

/** Util that tries to combine two triangles if possible. */
static UBOOL MergeTriangles(FStaticMeshTriangle& TriA, FStaticMeshTriangle& TriB)
{
	// Materials must match
	if(TriA.MaterialIndex != TriB.MaterialIndex)
	{
		return FALSE;
	}

	// First try and find a matching edge.
	if(MatchTriEdges(TriA, TriB))
	{
		// Edge 0-1 of tri A is now aligned to 1-0 of tri B

		FVector EdgeDir_2A_0A = (TriA.Vertices[2] - TriA.Vertices[0]).SafeNormal();
		FVector EdgeDir_1A_2A = (TriA.Vertices[1] - TriA.Vertices[2]).SafeNormal();

		FVector EdgeDir_2B_0B = (TriB.Vertices[2] - TriB.Vertices[0]).SafeNormal();
		FVector EdgeDir_1B_2B = (TriB.Vertices[1] - TriB.Vertices[2]).SafeNormal();

		// If 2-0 edge on A is same dir as 1-2 edge on B, vert 0 on A (aka 1 on B) is redundant
		if(EdgeDir_2A_0A.Equals(EdgeDir_1B_2B, 0.01f))
		{
			FClipSMVertex NewVert0 = GetVert(&TriA, 1); // same as 0 on B
			FClipSMVertex NewVert1 = GetVert(&TriA, 2);
			FClipSMVertex NewVert2 = GetVert(&TriB, 2);

			SetVert(&TriA, 0, NewVert0);
			SetVert(&TriA, 1, NewVert1);
			SetVert(&TriA, 2, NewVert2);

			return TRUE;
		}
		// If 1-2 edge on A is same dir as 2-0 edge on B, vert 1 on A (aka 0 on B) is redundant
		else if(EdgeDir_1A_2A.Equals(EdgeDir_2B_0B, 0.01f))
		{
			FClipSMVertex NewVert0 = GetVert(&TriA, 0); // same as 1 on B
			FClipSMVertex NewVert1 = GetVert(&TriB, 2);
			FClipSMVertex NewVert2 = GetVert(&TriA, 2);

			SetVert(&TriA, 0, NewVert0);
			SetVert(&TriA, 1, NewVert1);
			SetVert(&TriA, 2, NewVert2);

			return TRUE;
		}
	}

	// Could not merge triangles.
	return FALSE;
}

/** Given a set of triangles, remove those which share an edge and could be collapsed into one triangle. */
void RemoveRedundantTriangles(TArray<FStaticMeshTriangle>& Tris)
{
	// For each triangles..
	for(INT i=0; i<Tris.Num(); i++)
	{
		FStaticMeshTriangle& TriA = Tris(i);

		// Check each other triangles, and see if it can be merged.
		INT j=0;
		while(j<Tris.Num())
		{
			if(i != j)
			{
				FStaticMeshTriangle& TriB = Tris(j);
				// If it can, Tri A is updated to be the new, merged triangles and TriB is removed from set
				if(MergeTriangles(TriA, TriB))
				{
					Tris.Remove(j);
					j=0; // Start again
				}
				// If it can't, try next triangle.
				else
				{
					j++;
				}
			}
			else
			{
				j++;
			}
		}
	}
}

/** Util class for clipping polygon to a half space in 2D */
class FSplitLine2D
{
private:
	FLOAT X, Y, W;

public:
	FSplitLine2D() 
	{}

	FSplitLine2D( const FVector2D& InBase, const FVector2D &InNormal )
	{
		X = InNormal.X;
		Y = InNormal.Y;
		W = (InBase | InNormal);
	}


	FLOAT PlaneDot( const FVector2D &P ) const
	{
		return X*P.X + Y*P.Y - W;
	}
};

/** Split 2D polygons with a 3D plane. */
void Split2DPolysWithPlane(FUtilPoly2DSet& PolySet, const FPlane& Plane)
{
	// Break down world-space plane into normal and base
	FVector WNormal =  FVector(Plane.X, Plane.Y, Plane.Z);
	FVector WBase = WNormal * Plane.W;

	// Convert other plane into local space
	FVector LNormal = PolySet.PolyToWorld.InverseTransformNormal(WNormal);

	// If planes are parallel, see if it clips away everything
	if(Abs(LNormal.Z) > (1.f - 0.001f))
	{
		// Check distance of this plane from the other
		FLOAT Dist = Plane.PlaneDot(PolySet.PolyToWorld.GetOrigin());
		// Its in front - remove all polys
		if(Dist > 0.f)
		{
			PolySet.Polys.Empty();
		}

		return;
	}

	FVector LBase = PolySet.PolyToWorld.InverseTransformFVector(WBase);

	// Project 0-plane normal into other plane - we will trace along this line to find intersection of two planes.
	FVector NormInOtherPlane = FVector(0,0,1) - (LNormal * (FVector(0,0,1) | LNormal));

	// Find direction of plane-plane intersect line
	//FVector LineDir = LNormal ^ FVector(0,0,1);
	// Cross this with other plane normal to find vector in other plane which will intersect this plane (0-plane)
	//FVector V = LineDir ^ LNormal;

	// Find second point along vector
	FVector VEnd = LBase - (10.f * NormInOtherPlane);
	// Find intersection
	FVector Intersect = FLinePlaneIntersection(LBase, VEnd, FVector(0,0,0), FVector(0,0,1));
	check(!Intersect.ContainsNaN());

	// Make 2D line.
	FVector2D Normal2D = FVector2D(LNormal.X, LNormal.Y).SafeNormal();
	FVector2D Base2D = FVector2D(Intersect.X, Intersect.Y);
	FSplitLine2D Plane2D(Base2D, Normal2D);

	for(INT PolyIndex=PolySet.Polys.Num()-1; PolyIndex>=0; PolyIndex--)
	{
		FUtilPoly2D& Poly = PolySet.Polys(PolyIndex);
		INT NumPVerts = Poly.Verts.Num();

		// Calculate distance of verts from clipping line
		TArray<FLOAT> PlaneDist;
		PlaneDist.AddZeroed(NumPVerts);
		for(INT i=0; i<NumPVerts; i++)
		{
			PlaneDist(i) = Plane2D.PlaneDot(Poly.Verts(i));
		}

		TArray<FVector2D> FinalVerts;
		for(INT ThisVert=0; ThisVert<NumPVerts; ThisVert++)
		{
			// If start vert is inside, add it.
			if(PlaneDist(ThisVert) < 0.f)
			{
				FinalVerts.AddItem( Poly.Verts(ThisVert) );
			}

			// If start and next vert are on opposite sides, add intersection
			INT NextVert = (ThisVert+1)%NumPVerts;

			if(PlaneDist(ThisVert) * PlaneDist(NextVert) < 0.f)
			{
				// Find distance along edge that plane is
				FLOAT Alpha = -PlaneDist(ThisVert) / (PlaneDist(NextVert) - PlaneDist(ThisVert));
				FVector2D NewVert = Lerp(Poly.Verts(ThisVert), Poly.Verts(NextVert), Alpha);

				// Save vert
				FinalVerts.AddItem(NewVert);
			}
		}

		// If we have no verts left, all clipped away, remove from set of polys
		if(FinalVerts.Num() == 0)
		{
			PolySet.Polys.Remove(PolyIndex);
		}
		// Copy new set of verts back to poly.
		else
		{
			Poly.Verts = FinalVerts;
		}
	}
}

/** Given a set of triangles, calculate the average normal of them, weighted by triangle size. */
FVector CalcAverageTriNormal(TArray<FStaticMeshTriangle>& Tris)
{
	// Init accumulator
	FVector AverageNormal(0,0,0);

	// This cross product weights normals based on triangle area - we defer normalizing until the end.
	for(INT i=0; i<Tris.Num(); i++)
	{
		FVector Edge0 = Tris(i).Vertices[1] - Tris(i).Vertices[0];
		FVector Edge1 = Tris(i).Vertices[2] - Tris(i).Vertices[0];
		AverageNormal += (Edge1 ^ Edge0);
	}

	return AverageNormal.SafeNormal();
}

