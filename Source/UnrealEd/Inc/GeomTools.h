/*=============================================================================
 Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 =============================================================================*/

/** An edge in 3D space, used by these utility functions. */
struct FUtilEdge3D
{
	/** Start of edge in 3D space. */
	FVector V0;
	/** End of edge in 3D space. */
	FVector V1;
};

/** An edge in 2D space, used by these utility functions. */
struct FUtilEdge2D
{
	/** Start of edge in 2D space. */
	FVector2D V0;
	/** End of edge in 2D space. */
	FVector2D V1;
};

/** A polygon in 2D space, used by utility function. */
struct FUtilPoly2D
{
	/** Set of verts, in order, for polygon. */
	TArray<FVector2D> Verts;
};

/** A set of 2D polygons, along with a transform for going into world space. */
struct FUtilPoly2DSet
{
	TArray<FUtilPoly2D>	Polys;
	FMatrix PolyToWorld;
};

/** A triangle vertex in 2D space, with UV information. */
struct FUtilVertex2D
{
	FVector2D Pos;
	FVector2D UV;

	FUtilVertex2D() {}
	FUtilVertex2D(const FVector2D& InPos) 
	: Pos(InPos), UV(0.f, 0.f)
	{}
};

/** Triangle in 2D space. */
struct FUtilTri2D
{
	FUtilVertex2D Verts[3];
};

/** Used as output from the CreateVoronoiRegions function. */
struct FVoronoiRegion
{
	/** Convex hull defining this region. */
	FKConvexElem	ConvexElem;
	/** Neighbours of this chunk - corresponds to planes in ConvexElem.FacePlaneData, and needs to match its size. INDEX_NONE indicates an exterior face or invalid neighbour. */
	TArray<INT>		Neighbours;
	/** Size of connection to neighbour. Also needs to be same size as Neighbours and ConvexElem.FacePlaneData. */
	TArray<FLOAT>	NeighbourDims;
};

/** Break StartBox into convex hulls representing spaces closes to the supplied points. */
void CreateVoronoiRegions( const FBox& StartBox, const TArray<FVector>& Points, const FVector& PlaneBias, TArray<FVoronoiRegion>& OutRegions );

/** Take the input mesh and cut it with supplied plane, creating new verts etc. Also outputs new edges created on the plane. */
void ClipMeshWithPlane( TArray<FStaticMeshTriangle>& OutTris, TArray<FUtilEdge3D>& OutClipEdges, const FStaticMeshTriangle* InTris, INT InNumTris, const FPlane& Plane );

/** Take a set of 3D Edges and project them onto the supplied plane. Also returns matrix use to convert them back into 3D edges. */
void ProjectEdges( TArray<FUtilEdge2D>& Out2DEdges, FMatrix& ToWorld, const TArray<FUtilEdge3D>& In3DEdges, const FPlane& InPlane );

/** Given a set of edges, find the set of closed polygons created by them. */
void Buid2DPolysFromEdges(TArray<FUtilPoly2D>& OutPolys, const TArray<FUtilEdge2D>& InEdges);

/** Given a 2D polygon, decompose into triangles and append to OutTris. Also generate UV co-ords. */
void Triangulate2DPoly(TArray<FUtilTri2D>& OutTris, const FUtilPoly2D& InPoly);

/** Transform triangle from 2D to 3D static-mesh triangle. */
FStaticMeshTriangle Transform2DTriToSMTri(const FUtilTri2D& InTri, const FMatrix& InMatrix);

/** Does a simple box map onto this 2D polygon. */
void GeneratePolyUVs(TArray<FUtilTri2D>& Tris);

/** Given a set of points, and current set of cluster centers, iterate to move clusters based on points. */
void GenerateClusterCenters(TArray<FVector>& Clusters, const TArray<FVector>& Points, INT NumIterations);

/** Given a set of triangles, remove those which share an edge and could be collapsed into one triangle. */
void RemoveRedundantTriangles(TArray<FStaticMeshTriangle>& Tris);

/** Split 2D polygons with a 3D plane. */
void Split2DPolysWithPlane(FUtilPoly2DSet& PolySet, const FPlane& Plane);

/** Given a set of triangles, calculate the average normal of them, weighted by triangle size. */
FVector CalcAverageTriNormal(TArray<FStaticMeshTriangle>& Tris);
