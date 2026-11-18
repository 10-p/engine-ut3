/*============================================================================
	Karma Integration Support
    
    - MeMemory/MeMessage glue
    - Debug line drawing
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 ===========================================================================*/

#include "EnginePrivate.h"

/* *********************************************************************** */
/* *********************************************************************** */
/* *********************** MODELTOHULLS  ********************************* */
/* *********************************************************************** */
/* *********************************************************************** */

#define LOCAL_EPS (0.01f)

static void AddVertexIfNotPresent(TArray<FVector> &vertices, const FVector& newVertex)
{
	UBOOL isPresent = 0;

	for(INT i=0; i<vertices.Num() && !isPresent; i++)
	{
		FLOAT diffSqr = (newVertex - vertices(i)).SizeSquared();
		if(diffSqr < LOCAL_EPS * LOCAL_EPS)
			isPresent = 1;
	}

	if(!isPresent)
		vertices.AddItem(newVertex);
}


/** Returns FALSE if ModelToHulls operation should halt because of vertex count overflow. */
static UBOOL AddConvexPrim(FKAggregateGeom* outGeom, TArray<FPlane> &planes, UModel* inModel)
{
	// Add Hull.
	const int ex = outGeom->ConvexElems.AddZeroed();
	FKConvexElem* c = &outGeom->ConvexElems(ex);

	// Because of precision, we use the original model verts as 'snap to' verts.
	TArray<FVector> SnapVerts;
	for(INT k=0; k<inModel->Verts.Num(); k++)
	{
		// Find vertex vector. Bit of  hack - sometimes FVerts are uninitialised.
		const INT pointIx = inModel->Verts(k).pVertex;
		if(pointIx < 0 || pointIx >= inModel->Points.Num())
		{
			continue;
		}

		SnapVerts.AddItem(inModel->Points(pointIx));
	}

	// Create a hull from a set of planes
	UBOOL bSuccess = c->HullFromPlanes(planes, SnapVerts);

	// If it failed for some reason, remove from the array
	// (or made a hull without a volume, which has no box: a brush that is one flat polygon gives the part of the
	// world its plane cuts, and the physics library makes a slab across the whole map of that. The main line has
	// this check from 2009 on, and retail's maps hold no hull for such a brush.)
	if(!bSuccess || !c->ElemBox.IsValid)
	{
		outGeom->ConvexElems.Remove(ex);
	}

	// Return if we succeeded or not
	return bSuccess;
}

// Worker function for traversing collision mode/blocking volumes BSP.
// At each node, we record, the plane at this node, and carry on traversing.
// We are interested in 'inside' ie solid leafs.
/** Returns FALSE if ModelToHulls operation should halt because of vertex count overflow. */
static UBOOL ModelToHullsWorker(FKAggregateGeom* outGeom,
								UModel* inModel, 
								INT nodeIx, 
								UBOOL bOutside, 
								TArray<FPlane> &planes)
{
	FBspNode* node = &inModel->Nodes(nodeIx);
	if(node)
	{
		// BACK
		if(node->iBack != INDEX_NONE) // If there is a child, recurse into it.
		{
			planes.AddItem(node->Plane);
			if ( !ModelToHullsWorker(outGeom, inModel, node->iBack, node->ChildOutside(0, bOutside), planes) )
			{
				return FALSE;
			}
			planes.Remove(planes.Num()-1);
		}
		else if(!node->ChildOutside(0, bOutside)) // If its a leaf, and solid (inside)
		{
			planes.AddItem(node->Plane);
			if ( !AddConvexPrim(outGeom, planes, inModel) )
			{
				return FALSE;
			}
			planes.Remove(planes.Num()-1);
		}

		// FRONT
		if(node->iFront != INDEX_NONE)
		{
			planes.AddItem(node->Plane.Flip());
			if ( !ModelToHullsWorker(outGeom, inModel, node->iFront, node->ChildOutside(1, bOutside), planes) )
			{
				return FALSE;
			}
			planes.Remove(planes.Num()-1);
		}
		else if(!node->ChildOutside(1, bOutside))
		{
			planes.AddItem(node->Plane.Flip());
			if ( !AddConvexPrim(outGeom, planes, inModel) )
			{
				return FALSE;
			}
			planes.Remove(planes.Num()-1);
		}
	}

	return TRUE;
}

// Converts a UModel to a set of convex hulls for.  If flag deleteContainedHull is set any convex elements already in
// outGeom will be destroyed.  WARNING: the input model can have no single polygon or
// set of coplanar polygons which merge to more than FPoly::MAX_VERTICES vertices.
// Creates it around the model origin, and applies the Unreal->Physics scaling.
UBOOL KModelToHulls(FKAggregateGeom* outGeom, UModel* inModel, UBOOL deleteContainedHulls/*=TRUE*/ )
{
	UBOOL bSuccess = TRUE;

	if ( deleteContainedHulls )
	{
		outGeom->ConvexElems.Empty();
	}

	const INT NumHullsAtStart = outGeom->ConvexElems.Num();
	
	if( inModel )
	{
		TArray<FPlane>	planes;
		bSuccess = ModelToHullsWorker(outGeom, inModel, 0, inModel->RootOutside, planes);
		if ( !bSuccess )
		{
			// ModelToHulls failed.  Clear out anything that may have been created.
			outGeom->ConvexElems.Remove( NumHullsAtStart, outGeom->ConvexElems.Num() - NumHullsAtStart );
		}
	}

	return bSuccess;
}

/** Set the status of a particular channel in the structure. */
void FRBCollisionChannelContainer::SetChannel(ERBCollisionChannel Channel, UBOOL bNewState)
{
	INT ChannelShift = (INT)Channel;

#if !__INTEL_BYTE_ORDER__
	DWORD ChannelBit = (1 << (31 - ChannelShift));
#else
	DWORD ChannelBit = (1 << ChannelShift);
#endif

	if(bNewState)
	{
		Bitfield = Bitfield | ChannelBit;
	}
	else
	{
		Bitfield = Bitfield & ~ChannelBit;
	}
}

