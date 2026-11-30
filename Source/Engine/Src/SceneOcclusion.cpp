/*=============================================================================
	SceneRendering.cpp: Scene rendering.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"

/**
* A vertex shader for rendering a texture on a simple element.
*/
class FOcclusionQueryVertexShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FOcclusionQueryVertexShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform) { return TRUE; }

	FOcclusionQueryVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FGlobalShader(Initializer)
	{
	}
	FOcclusionQueryVertexShader() {}

	void SetParameters(const FMatrix& ViewProjectionMatrix)
	{
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
#if PS3
		//@hack - compiler bug? optimized version crashes during FShader::Serialize call
		static INT RemoveMe=0;	RemoveMe=1;
#endif
		return FShader::Serialize(Ar);
	}
};

// Shader implementations.
IMPLEMENT_SHADER_TYPE(,FOcclusionQueryVertexShader,TEXT("OcclusionQueryVertexShader"),TEXT("Main"),SF_Vertex,0,0);

/**
* The occlusion query vertex declaration resource type.
*/
class FOcclusionQueryVertexDeclaration : public FRenderResource
{
public:

	FVertexDeclarationRHIRef VertexDeclarationRHI;

	/** Destructor. */
	virtual ~FOcclusionQueryVertexDeclaration() {}

	virtual void InitRHI()
	{
		FVertexDeclarationElementList Elements;
		Elements.AddItem(FVertexElement(0,0,VET_Float3,VEU_Position,0));
		VertexDeclarationRHI = RHICreateVertexDeclaration(Elements);
	}

	virtual void ReleaseRHI()
	{
		VertexDeclarationRHI.SafeRelease();
	}
};

/** The occlusion query vertex declaration. */
TGlobalResource<FOcclusionQueryVertexDeclaration> GOcclusionQueryVertexDeclaration;



FOcclusionQueryPool::~FOcclusionQueryPool()
{
	Release();
}

void FOcclusionQueryPool::Release()
{
	OcclusionQueries.Empty();
}

INT GNumQueriesAllocated = 0;
INT GNumQueriesInPools = 0;
INT GNumQueriesOutstanding = 0;
FOcclusionQueryRHIRef FOcclusionQueryPool::AllocateQuery()
{
	GNumQueriesOutstanding++;

	// Are we out of available occlusion queries?
	if ( OcclusionQueries.Num() == 0 )
	{
		++GNumQueriesAllocated;
		// Create a new occlusion query.
		return RHICreateOcclusionQuery();
	}

	GNumQueriesInPools--;
	return OcclusionQueries.Pop();
}

void FOcclusionQueryPool::ReleaseQuery( FOcclusionQueryRHIRef &Query )
{
	if ( IsValidRef(Query) )
	{
		// Is no one else keeping a refcount to the query?
		if ( Query.GetRefCount() == 1 )
		{
			// Return it to the pool.
			OcclusionQueries.AddItem( Query );
			GNumQueriesInPools++;
			GNumQueriesOutstanding--;

			// Tell RHI we don't need the result anymore.
			RHIResetOcclusionQuery( Query );
		}

		// De-ref without deleting.
		Query = NULL;
	}
}


/**
* Expands a primitive bounds slightly to prevent the primitive from occluding it.
* @param Bounds - The base bounds of the primitive.
* @return The expanded bounds.
*/
static FBoxSphereBounds GetOcclusionBounds(const FBoxSphereBounds& Bounds)
{
	// Scale the box proportional to it's size. This is to prevent false occlusion reports.
	static const FLOAT BoundsOffset = 1.0f;
	static const FLOAT BoundsScale = 1.1f;
	static const FLOAT BoundsScaledOffset = BoundsOffset * BoundsScale;
	static const FVector BoundsScaledOffsetVector = FVector(1,1,1) * BoundsScaledOffset;
	return FBoxSphereBounds(
		Bounds.Origin,
		Bounds.BoxExtent * BoundsScale + BoundsScaledOffsetVector,
		Bounds.SphereRadius * BoundsScale + BoundsScaledOffset
		);
}

// The frames an occlusion query is asked again while its result has not arrived (a page's renderer cannot wait for one:
// it comes once the frame is back in the browser's event loop and the card has done it); after that it has failed.
static const INT MaxFramesToWaitForOcclusionQuery = 8;

// The tiles a primitive's visible pixels are counted in where a query only says whether any passed: the coarse grid
// over its box at most this many a side and no narrower than this many pixels, the fine grid at most this many a side.
static const INT MaxCoarseTilesPerSide = 4;
static const INT MinPixelTileSize = 2;
static const INT MaxFineTilesPerSide = 8;

/** The part of a convex polygon on one side of an axis-aligned line (Value on Axis 0: x, 1: y); returns its corners. */
static INT ClipPolygon(const FVector2D* In,INT NumIn,FVector2D* Out,INT Axis,FLOAT Value,UBOOL bKeepAbove)
{
	INT NumOut = 0;
	for(INT Index = 0;Index < NumIn;Index++)
	{
		const FVector2D& A = In[Index];
		const FVector2D& B = In[(Index + 1) % NumIn];
		const FLOAT DA = ((Axis == 0) ? A.X : A.Y) - Value;
		const FLOAT DB = ((Axis == 0) ? B.X : B.Y) - Value;
		const UBOOL bInA = bKeepAbove ? DA >= 0.0f : DA <= 0.0f;
		const UBOOL bInB = bKeepAbove ? DB >= 0.0f : DB <= 0.0f;
		if(bInA)
		{
			Out[NumOut++] = A;
		}
		if(bInA != bInB)
		{
			Out[NumOut++] = A + (B - A) * (DA / (DA - DB));
		}
	}
	return NumOut;
}

/** The corners of a convex polygon inside a rectangle; returns their count. Corners holds room for NumCorners + 4. */
static INT ClipPolygonToRect(FVector2D* Corners,INT NumCorners,FLOAT X0,FLOAT Y0,FLOAT X1,FLOAT Y1)
{
	FVector2D Temp[16];
	NumCorners = ClipPolygon(Corners,NumCorners,Temp,0,X0,TRUE);
	NumCorners = ClipPolygon(Temp,NumCorners,Corners,0,X1,FALSE);
	NumCorners = ClipPolygon(Corners,NumCorners,Temp,1,Y0,TRUE);
	return ClipPolygon(Temp,NumCorners,Corners,1,Y1,FALSE);
}

static FLOAT PolygonArea(const FVector2D* Corners,INT NumCorners)
{
	FLOAT Area = 0.0f;
	for(INT Index = 0;Index < NumCorners;Index++)
	{
		const FVector2D& A = Corners[Index];
		const FVector2D& B = Corners[(Index + 1) % NumCorners];
		Area += A.X * B.Y - B.X * A.Y;
	}
	return Abs(Area) * 0.5f;
}

/**
 * The pixels the box covers in the tiles whose query passed any sample, and the rectangle around those tiles
 * (LastPassedTileRect). FALSE while a result has not arrived.
 */
static UBOOL GetTilePixels(FPrimitiveOcclusionHistory& History,FLOAT& OutPixels)
{
	UBOOL bArrived = TRUE;
	FIntRect Passed(MAXINT,MAXINT,0,0);
	OutPixels = 0.0f;
	for(INT TileIndex = 0;TileIndex < History.PendingTileQueries.Num();TileIndex++)
	{
		DWORD NumPixels = 0;
		if(!RHIGetOcclusionQueryResult(History.PendingTileQueries(TileIndex),NumPixels,TRUE))
		{
			bArrived = FALSE;
		}
		else if(NumPixels > 0)
		{
			const FIntRect& Tile = History.PendingTileRects(TileIndex);
			OutPixels += History.PendingTilePixels(TileIndex);
			Passed = FIntRect(Min(Passed.Min.X,Tile.Min.X),Min(Passed.Min.Y,Tile.Min.Y),Max(Passed.Max.X,Tile.Max.X),Max(Passed.Max.Y,Tile.Max.Y));
		}
	}
	if(bArrived)
	{
		History.LastPassedTileRect = Passed.Max.X > 0 ? Passed : FIntRect(0,0,0,0);
	}
	return bArrived;
}

/** Gives the tiles' queries back to the pool. */
static void ReleaseTileQueries(FOcclusionQueryPool& Pool,FPrimitiveOcclusionHistory& History)
{
	for(INT TileIndex = 0;TileIndex < History.PendingTileQueries.Num();TileIndex++)
	{
		Pool.ReleaseQuery(History.PendingTileQueries(TileIndex));
	}
	History.PendingTileQueries.Empty();
	History.PendingTileRects.Empty();
	History.PendingTilePixels.Empty();
}

/** A tile's query, when the box's outline (Hull) covers any of it. */
static void AddPixelTile(FPrimitiveOcclusionHistory& History,const FBoxSphereBounds& Bounds,FViewInfo& View,const FVector2D* Hull,INT NumHull,const FIntRect& Tile)
{
	FVector2D Corners[20];
	appMemcpy(Corners,Hull,NumHull * sizeof(FVector2D));
	const INT NumCorners = ClipPolygonToRect(Corners,NumHull,Tile.Min.X,Tile.Min.Y,Tile.Max.X,Tile.Max.Y);
	const FLOAT Pixels = NumCorners >= 3 ? PolygonArea(Corners,NumCorners) : 0.0f;
	if(Pixels > 0.0f)
	{
		History.PendingTileQueries.AddItem(View.IndividualOcclusionQueries.BatchScissoredPrimitive(Bounds,Tile));
		History.PendingTileRects.AddItem(Tile);
		History.PendingTilePixels.AddItem(Pixels);
	}
}

/**
 * The box's occlusion query as tiles of the screen rectangle it covers, each a query of its own drawn inside its tile,
 * with the pixels the box's outline covers there. None when the box is not on the screen.
 */
static void BatchPixelTiles(FPrimitiveOcclusionHistory& History,const FBoxSphereBounds& Bounds,FViewInfo& View)
{
	// The box's corners in render target pixels (the query does not run for a box that reaches the near plane).
	FVector2D Points[8];
	for(INT Corner = 0;Corner < 8;Corner++)
	{
		const FVector Position = Bounds.Origin + Bounds.BoxExtent * FVector((Corner & 1) ? 1 : -1,(Corner & 2) ? 1 : -1,(Corner & 4) ? 1 : -1);
		const FVector4 Clip = View.ViewProjectionMatrix.TransformFVector4(FVector4(Position,1.0f));
		if(Clip.W <= 0.0f)
		{
			return;
		}
		Points[Corner] = FVector2D(
			View.RenderTargetX + (Clip.X / Clip.W * 0.5f + 0.5f) * View.RenderTargetSizeX,
			View.RenderTargetY + (0.5f - Clip.Y / Clip.W * 0.5f) * View.RenderTargetSizeY
			);
	}

	// Their convex hull, the box's outline (Andrew's monotone chain).
	for(INT I = 1;I < 8;I++)
	{
		for(INT J = I;J > 0 && (Points[J].X < Points[J - 1].X || (Points[J].X == Points[J - 1].X && Points[J].Y < Points[J - 1].Y));J--)
		{
			Exchange(Points[J],Points[J - 1]);
		}
	}
	FVector2D Hull[20];
	INT NumHull = 0;
	for(INT Pass = 0;Pass < 2;Pass++)
	{
		const INT Start = NumHull;
		for(INT Index = 0;Index < 8;Index++)
		{
			const FVector2D& P = Points[Pass == 0 ? Index : 7 - Index];
			while(NumHull >= Start + 2 &&
				(Hull[NumHull - 1].X - Hull[NumHull - 2].X) * (P.Y - Hull[NumHull - 2].Y) - (Hull[NumHull - 1].Y - Hull[NumHull - 2].Y) * (P.X - Hull[NumHull - 2].X) <= 0.0f)
			{
				NumHull--;
			}
			Hull[NumHull++] = P;
		}
		NumHull--;
	}

	// The part on the screen, and the whole pixels around it.
	NumHull = ClipPolygonToRect(Hull,NumHull,View.RenderTargetX,View.RenderTargetY,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY);
	if(NumHull < 3)
	{
		return;
	}
	FLOAT MinX = Hull[0].X, MinY = Hull[0].Y, MaxX = Hull[0].X, MaxY = Hull[0].Y;
	for(INT Index = 1;Index < NumHull;Index++)
	{
		MinX = Min(MinX,Hull[Index].X);
		MinY = Min(MinY,Hull[Index].Y);
		MaxX = Max(MaxX,Hull[Index].X);
		MaxY = Max(MaxY,Hull[Index].Y);
	}
	const INT X0 = appFloor(MinX), Y0 = appFloor(MinY), X1 = appCeil(MaxX), Y1 = appCeil(MaxY);
	const INT NumX = Clamp((X1 - X0) / MinPixelTileSize,1,MaxCoarseTilesPerSide);
	const INT NumY = Clamp((Y1 - Y0) / MinPixelTileSize,1,MaxCoarseTilesPerSide);
	#define COARSE_X(Index) (X0 + (X1 - X0) * (Index) / NumX)
	#define COARSE_Y(Index) (Y0 + (Y1 - Y0) * (Index) / NumY)

	// When the tiles that passed last time lay in a quarter of the box's rectangle or less, the coarse tiles that touch
	// them get a grid of their own, as fine as a pixel: a box that shows a few pixels is counted in pixels from the
	// next frame on.
	const FIntRect& Passed = History.LastPassedTileRect;
	const UBOOL bRefine = (Passed.Max.X - Passed.Min.X) * (Passed.Max.Y - Passed.Min.Y) * 4 <= (X1 - X0) * (Y1 - Y0);
	INT FineX0 = NumX, FineX1 = -1, FineY0 = NumY, FineY1 = -1;
	for(INT TileX = 0;TileX < NumX && bRefine;TileX++)
	{
		if(COARSE_X(TileX + 1) > Passed.Min.X && COARSE_X(TileX) < Passed.Max.X)
		{
			FineX0 = Min(FineX0,TileX);
			FineX1 = Max(FineX1,TileX);
		}
	}
	for(INT TileY = 0;TileY < NumY && bRefine;TileY++)
	{
		if(COARSE_Y(TileY + 1) > Passed.Min.Y && COARSE_Y(TileY) < Passed.Max.Y)
		{
			FineY0 = Min(FineY0,TileY);
			FineY1 = Max(FineY1,TileY);
		}
	}

	for(INT TileY = 0;TileY < NumY;TileY++)
	{
		for(INT TileX = 0;TileX < NumX;TileX++)
		{
			if(TileX < FineX0 || TileX > FineX1 || TileY < FineY0 || TileY > FineY1)
			{
				AddPixelTile(History,Bounds,View,Hull,NumHull,FIntRect(COARSE_X(TileX),COARSE_Y(TileY),COARSE_X(TileX + 1),COARSE_Y(TileY + 1)));
			}
		}
	}
	if(FineX0 <= FineX1 && FineY0 <= FineY1)
	{
		const INT FX0 = COARSE_X(FineX0), FY0 = COARSE_Y(FineY0), FX1 = COARSE_X(FineX1 + 1), FY1 = COARSE_Y(FineY1 + 1);
		const INT NumFineX = Clamp(FX1 - FX0,1,MaxFineTilesPerSide);
		const INT NumFineY = Clamp(FY1 - FY0,1,MaxFineTilesPerSide);
		for(INT TileY = 0;TileY < NumFineY;TileY++)
		{
			for(INT TileX = 0;TileX < NumFineX;TileX++)
			{
				AddPixelTile(History,Bounds,View,Hull,NumHull,FIntRect(
					FX0 + (FX1 - FX0) * TileX / NumFineX,FY0 + (FY1 - FY0) * TileY / NumFineY,
					FX0 + (FX1 - FX0) * (TileX + 1) / NumFineX,FY0 + (FY1 - FY0) * (TileY + 1) / NumFineY
					));
			}
		}
	}
	#undef COARSE_X
	#undef COARSE_Y
}

FGlobalBoundShaderState FSceneRenderer::OcclusionTestBoundShaderState;

UBOOL FSceneViewState::WasPrimitivePreviouslyOccluded(const UPrimitiveComponent* Primitive,FLOAT MinTime) const
{
	const FPrimitiveOcclusionHistory* PrimitiveOcclusionHistory = PrimitiveOcclusionHistorySet.Find(Primitive);

	// If the primitive hasn't been in the view frustum recently, or it hasn't been unoccluded since before MinTime, return TRUE.
	return
		!PrimitiveOcclusionHistory ||
		PrimitiveOcclusionHistory->LastVisibleTime < MinTime;
}

void FSceneViewState::TrimOcclusionHistory(FLOAT MinHistoryTime,FLOAT MinQueryTime)
{
	for(TSet<FPrimitiveOcclusionHistory,FPrimitiveOcclusionHistoryKeyFuncs,1>::TIterator PrimitiveIt(PrimitiveOcclusionHistorySet);
		PrimitiveIt;
		++PrimitiveIt
		)
	{
		// If the primitive has an old pending occlusion query, release it.
		if(PrimitiveIt->LastConsideredTime < MinQueryTime)
		{
			OcclusionQueryPool.ReleaseQuery( PrimitiveIt->PendingOcclusionQuery );
			ReleaseTileQueries( OcclusionQueryPool, *PrimitiveIt );
			PrimitiveIt->NumFramesQueryWaited = 0;
		}

		// If the primitive hasn't been considered for visibility recently, remove its history from the set.
		if(PrimitiveIt->LastConsideredTime < MinHistoryTime)
		{
			PrimitiveIt.RemoveCurrent();
		}
	}
}

UBOOL FSceneViewState::UpdatePrimitiveOcclusion(const FPrimitiveSceneInfoCompact& CompactPrimitiveSceneInfo,FViewInfo& View,FLOAT CurrentRealTime)
{
	// Every depth priority group is occluded, as in the retail game's build: a lens flare is drawn in the foreground
	// group and fades by its query (LensFlareRendering.cpp).
	const UBOOL bIsOccludable = TRUE;

	// Find the primitive's occlusion history.
	FPrimitiveOcclusionHistory* PrimitiveOcclusionHistory = PrimitiveOcclusionHistorySet.Find(CompactPrimitiveSceneInfo.Component);
	UBOOL bIsOccluded = FALSE;
	UBOOL bOcclusionStateIsDefinite = FALSE;
	UBOOL bKeepPendingOcclusionQuery = FALSE;
	if(!PrimitiveOcclusionHistory)
	{
		// If the primitive doesn't have an occlusion history yet, create it.
		PrimitiveOcclusionHistory = &PrimitiveOcclusionHistorySet(
			PrimitiveOcclusionHistorySet.Add(FPrimitiveOcclusionHistory(CompactPrimitiveSceneInfo.Component))
			);

		// If the primitive hasn't been visible recently enough to have a history, treat it as unoccluded this frame so it will be rendered as an occluder and its true occlusion state can be determined.
		bIsOccluded = FALSE;

		// Flag the primitive's occlusion state as indefinite, which will force it to be queried this frame.
		// The exception is if the primitive isn't occludable, in which case we know that it's definitely unoccluded.
		bOcclusionStateIsDefinite = bIsOccludable ? FALSE : TRUE;
	}
	else
	{
		if(View.bIgnoreExistingQueries)
		{
			// If the view is ignoring occlusion queries, the primitive is definitely unoccluded.
			bIsOccluded = FALSE;
			bOcclusionStateIsDefinite = View.bDisableQuerySubmissions;
		}
		else if(bIsOccludable)
		{
			// Read the occlusion query results.
			DWORD NumPixels = 0;
			const UBOOL bHasTileQueries = PrimitiveOcclusionHistory->PendingTileQueries.Num() > 0;
			if(	IsValidRef(PrimitiveOcclusionHistory->PendingOcclusionQuery) || bHasTileQueries )
			{
				// NOTE: RHIGetOcclusionQueryResult should never fail when using a blocking call, rendering artifacts may show up.
				FLOAT TilePixels = 0.0f;
				if ( bHasTileQueries ? GetTilePixels(*PrimitiveOcclusionHistory,TilePixels) : RHIGetOcclusionQueryResult(PrimitiveOcclusionHistory->PendingOcclusionQuery,NumPixels,TRUE) )
				{
					const FLOAT Pixels = bHasTileQueries ? TilePixels : (FLOAT)NumPixels;

					// The primitive is occluded if non of its bounding box's pixels were visible in the previous frame's occlusion query.
					bIsOccluded = (Pixels == 0.0f);

					PrimitiveOcclusionHistory->LastPixelsPercentage = Pixels / (View.SizeX * View.SizeY);

					// Flag the primitive's occlusion state as definite, since we have query results for it.
					bOcclusionStateIsDefinite = TRUE;
				}
				else if( PrimitiveOcclusionHistory->NumFramesQueryWaited < MaxFramesToWaitForOcclusionQuery )
				{
					// The result has not arrived yet: the query is asked again next frame. Until then the primitive is
					// drawn, and the game sees it as it saw it the last frame it was considered.
					PrimitiveOcclusionHistory->NumFramesQueryWaited++;
					bKeepPendingOcclusionQuery = TRUE;
					bIsOccluded = FALSE;
					bOcclusionStateIsDefinite = PrimitiveOcclusionHistory->LastVisibleTime == PrimitiveOcclusionHistory->LastConsideredTime;
				}
				else
				{
					// If the occlusion query failed, treat the primitive as visible.  
					bIsOccluded = FALSE;
				}
			}
			else
			{
				// If there's no occlusion query for the primitive, set it's visibility state to whether it has been unoccluded recently.
				bIsOccluded = (PrimitiveOcclusionHistory->LastVisibleTime + GEngine->PrimitiveProbablyVisibleTime < CurrentRealTime);
				if (bIsOccluded)
				{
					PrimitiveOcclusionHistory->LastPixelsPercentage = 0.0f;
				}
				else
				{
					PrimitiveOcclusionHistory->LastPixelsPercentage = 1.0f;
				}
			}
		}
		else
		{
			// Primitives that aren't occludable are considered definitely unoccluded.
			bIsOccluded = FALSE;
			bOcclusionStateIsDefinite = TRUE;
		}

		// Clear the primitive's pending occlusion query.
		if( !bKeepPendingOcclusionQuery )
		{
			OcclusionQueryPool.ReleaseQuery( PrimitiveOcclusionHistory->PendingOcclusionQuery );
			ReleaseTileQueries( OcclusionQueryPool, *PrimitiveOcclusionHistory );
			PrimitiveOcclusionHistory->NumFramesQueryWaited = 0;
		}
	}

	// Set the primitive's considered time to keep its occlusion history from being trimmed.
	PrimitiveOcclusionHistory->LastConsideredTime = CurrentRealTime;

	// Enqueue the next frame's occlusion query for the primitive.
	if (!View.bDisableQuerySubmissions
		&& bIsOccludable
#if !FINAL_RELEASE
		&& !HasViewParent() && !bIsFrozen
#endif
		)
	{
		const FBoxSphereBounds OcclusionBounds = GetOcclusionBounds(CompactPrimitiveSceneInfo.Bounds);

		// Don't query primitives whose bounding boxes possibly intersect the viewer's near clipping plane.
		const FLOAT BoundsPushOut = FBoxPushOut(View.NearClippingPlane,OcclusionBounds.BoxExtent);
		const FLOAT ClipDistance = View.NearClippingPlane.PlaneDot(OcclusionBounds.Origin);
		if((View.bHasNearClippingPlane && ClipDistance < -BoundsPushOut) ||
			(!View.bHasNearClippingPlane && OcclusionBounds.SphereRadius < HALF_WORLD_MAX))
		{
			// Decide whether to use an individual or grouped occlusion query.
			UBOOL bIndividualOcclusionQuery = FALSE;
			UBOOL bGroupedOcclusionQuery = FALSE;
			if(CompactPrimitiveSceneInfo.bAllowApproximateOcclusion)
			{
				if(bIsOccluded)
				{
					// Primitives that were occluded the previous frame use grouped queries.
					bGroupedOcclusionQuery = TRUE;
				}
				else
				{
					// If the primitive's is definitely unoccluded, only requery it occasionally.
					static FRandomStream UnoccludedQueryRandomStream(0);
					bIndividualOcclusionQuery = !bOcclusionStateIsDefinite || (UnoccludedQueryRandomStream.GetFraction() < GEngine->PercentUnoccludedRequeries);
				}
			}
			else
			{
				// Primitives that need precise occlusion results use individual queries.
				bIndividualOcclusionQuery = TRUE;
			}

			// A query still waiting for its result stays the primitive's query.
			if(bKeepPendingOcclusionQuery)
			{
				bIndividualOcclusionQuery = FALSE;
				bGroupedOcclusionQuery = FALSE;
			}

			// Create the primitive's occlusion query in the appropriate batch.
			if(bIndividualOcclusionQuery)
			{
				if( PrimitiveOcclusionHistory->bPixelsAreRead && !GRHIOcclusionQueriesCountPixels )
				{
					BatchPixelTiles(*PrimitiveOcclusionHistory,OcclusionBounds,View);
				}
				if( !PrimitiveOcclusionHistory->PendingTileQueries.Num() )
				{
					PrimitiveOcclusionHistory->PendingOcclusionQuery = View.IndividualOcclusionQueries.BatchPrimitive(OcclusionBounds);
				}
			}
			else if(bGroupedOcclusionQuery)
			{
				PrimitiveOcclusionHistory->PendingOcclusionQuery = View.GroupedOcclusionQueries.BatchPrimitive(OcclusionBounds);	
			}
		}
		else
		{
			// If the primitive's bounding box intersects the near clipping plane, treat it as definitely unoccluded.
			bIsOccluded = FALSE;
			bOcclusionStateIsDefinite = TRUE;
		}
	}

	if((bOcclusionStateIsDefinite 
#if !FINAL_RELEASE
		|| bIsFrozen
#endif
		) && !bIsOccluded)
	{
		// Update the primitive's visibility time in the occlusion history.
		// This is only done when we have definite occlusion results for the primitive.
		PrimitiveOcclusionHistory->LastVisibleTime = CurrentRealTime;
	}

	return bIsOccluded;
}

UBOOL FSceneViewState::IsShadowOccluded(const UPrimitiveComponent* Primitive,const ULightComponent* Light) const
{
	// Find the shadow's occlusion query from the previous frame.
	const FSceneViewState::FProjectedShadowKey Key(Primitive,Light);
	const FOcclusionQueryRHIRef* Query = ShadowOcclusionQueryMap.Find(Key);

	// Read the occlusion query results.
	DWORD NumPixels = 0;
	if(Query && RHIGetOcclusionQueryResult(*Query,NumPixels,TRUE))
	{
		// If the shadow's occlusion query didn't have any pixels visible the previous frame, it's occluded.
		return NumPixels == 0;
	}
	else
	{
		// If the shadow wasn't queried the previous frame, it isn't occluded.
		return FALSE;
	}
}

/**
 *	Retrieves the percentage of the views render target the primitive touched last time it was rendered.
 *
 *	@param	Primitive				The primitive of interest.
 *	@param	OutCoveragePercentage	REFERENCE: The screen coverate percentage. (OUTPUT)
 *	@return	UBOOL					TRUE if the primitive was found and the results are valid, FALSE is not
 */
UBOOL FSceneViewState::GetPrimitiveCoveragePercentage(const UPrimitiveComponent* Primitive, FLOAT& OutCoveragePercentage)
{
	FPrimitiveOcclusionHistory* PrimitiveOcclusionHistory = PrimitiveOcclusionHistorySet.Find(Primitive);
	if (PrimitiveOcclusionHistory)
	{
		OutCoveragePercentage = PrimitiveOcclusionHistory->LastPixelsPercentage;
		PrimitiveOcclusionHistory->bPixelsAreRead = TRUE;
		return TRUE;
	}

	return FALSE;
}

FOcclusionQueryBatcher::FOcclusionQueryBatcher(class FSceneViewState* ViewState,UINT InMaxBatchedPrimitives)
:	CurrentBatchOcclusionQuery(FOcclusionQueryRHIRef())
,	MaxBatchedPrimitives(InMaxBatchedPrimitives)
,	NumBatchedPrimitives(0)
,	OcclusionQueryPool(ViewState ? &ViewState->OcclusionQueryPool : NULL)
{}

FOcclusionQueryBatcher::~FOcclusionQueryBatcher()
{
	check(!Primitives.Num());
}

/**
 * The boxes the occlusion queries of one flush draw: their corners in one vertex buffer, filled once per flush, and
 * the indices of as many boxes as 16-bit indices reach in a buffer that never changes. Each query then draws its
 * range. (One upload per query, as the queries were drawn before, is what a browser is slow at.)
 */
class FOcclusionQueryBoxBuffers : public FRenderResource
{
public:
	enum { MaxPrimitives = 8191 };

	FVertexBufferRHIRef VertexBufferRHI;
	FIndexBufferRHIRef IndexBufferRHI;
	UINT NumVertexBufferBytes;

	FOcclusionQueryBoxBuffers()
	:	NumVertexBufferBytes(0)
	{}

	virtual void InitRHI()
	{
		const UINT NumIndexBytes = MaxPrimitives * 12 * 3 * sizeof(WORD);
		IndexBufferRHI = RHICreateIndexBuffer(sizeof(WORD),NumIndexBytes,NULL,FALSE);
		WORD* Indices = (WORD*)RHILockIndexBuffer(IndexBufferRHI,0,NumIndexBytes);
		for(UINT PrimitiveIndex = 0;PrimitiveIndex < MaxPrimitives;PrimitiveIndex++)
		{
			for(INT Index = 0;Index < 12*3;Index++)
			{
				Indices[PrimitiveIndex * 12 * 3 + Index] = PrimitiveIndex * 8 + GCubeIndices[Index];
			}
		}
		RHIUnlockIndexBuffer(IndexBufferRHI);
	}
	virtual void ReleaseRHI()
	{
		IndexBufferRHI.SafeRelease();
	}
	virtual void ReleaseDynamicRHI()
	{
		VertexBufferRHI.SafeRelease();
		NumVertexBufferBytes = 0;
	}

	/** The memory for the corners of NumPrimitives boxes (24 floats each); UnlockVertices when it is filled. */
	FLOAT* LockVertices(UINT NumPrimitives)
	{
		const UINT NumBytes = NumPrimitives * 8 * sizeof(FVector);
		if( NumBytes > NumVertexBufferBytes )
		{
			NumVertexBufferBytes = Align<UINT>(NumBytes,64 * 8 * sizeof(FVector));
			VertexBufferRHI = RHICreateVertexBuffer(NumVertexBufferBytes,NULL,TRUE);
		}
		return (FLOAT*)RHILockVertexBuffer(VertexBufferRHI,0,NumVertexBufferBytes,FALSE);
	}
	void UnlockVertices()
	{
		RHIUnlockVertexBuffer(VertexBufferRHI);
	}
};
static TGlobalResource<FOcclusionQueryBoxBuffers> GOcclusionQueryBoxBuffers;

void FOcclusionQueryBatcher::Flush()
{
	if(BatchOcclusionQueries.Num())
	{
		// As many batches at a time as the index buffer has boxes for.
		const INT MaxBatchesAtOnce = Max<INT>( FOcclusionQueryBoxBuffers::MaxPrimitives / MaxBatchedPrimitives, 1 );
		for(INT FirstBatchIndex = 0;FirstBatchIndex < BatchOcclusionQueries.Num();FirstBatchIndex += MaxBatchesAtOnce)
		{
			const INT NumBatches = Min<INT>( BatchOcclusionQueries.Num() - FirstBatchIndex, MaxBatchesAtOnce );
			const INT FirstPrimitiveIndex = FirstBatchIndex * MaxBatchedPrimitives;
			const INT NumPrimitives = Clamp<INT>( Primitives.Num() - FirstPrimitiveIndex, 0, NumBatches * MaxBatchedPrimitives );

			if( NumPrimitives > 0 )
			{
				FLOAT* RESTRICT Vertices = GOcclusionQueryBoxBuffers.LockVertices(NumPrimitives);
				for(INT PrimitiveIndex = 0;PrimitiveIndex < NumPrimitives;PrimitiveIndex++)
				{
					const FPrimitive& Primitive = Primitives(FirstPrimitiveIndex + PrimitiveIndex);
					const FVector PrimitiveBoxMin = Primitive.Origin - Primitive.Extent;
					const FVector PrimitiveBoxMax = Primitive.Origin + Primitive.Extent;

					Vertices[ 0] = PrimitiveBoxMin.X; Vertices[ 1] = PrimitiveBoxMin.Y; Vertices[ 2] = PrimitiveBoxMin.Z;
					Vertices[ 3] = PrimitiveBoxMin.X; Vertices[ 4] = PrimitiveBoxMin.Y; Vertices[ 5] = PrimitiveBoxMax.Z;
					Vertices[ 6] = PrimitiveBoxMin.X; Vertices[ 7] = PrimitiveBoxMax.Y; Vertices[ 8] = PrimitiveBoxMin.Z;
					Vertices[ 9] = PrimitiveBoxMin.X; Vertices[10] = PrimitiveBoxMax.Y; Vertices[11] = PrimitiveBoxMax.Z;
					Vertices[12] = PrimitiveBoxMax.X; Vertices[13] = PrimitiveBoxMin.Y; Vertices[14] = PrimitiveBoxMin.Z;
					Vertices[15] = PrimitiveBoxMax.X; Vertices[16] = PrimitiveBoxMin.Y; Vertices[17] = PrimitiveBoxMax.Z;
					Vertices[18] = PrimitiveBoxMax.X; Vertices[19] = PrimitiveBoxMax.Y; Vertices[20] = PrimitiveBoxMin.Z;
					Vertices[21] = PrimitiveBoxMax.X; Vertices[22] = PrimitiveBoxMax.Y; Vertices[23] = PrimitiveBoxMax.Z;

					Vertices += 24;
				}
				GOcclusionQueryBoxBuffers.UnlockVertices();
				RHISetStreamSource(0,GOcclusionQueryBoxBuffers.VertexBufferRHI,sizeof(FVector),FALSE,0,1);
			}

			// Draw the batches.
			for(INT BatchIndex = 0;BatchIndex < NumBatches;BatchIndex++)
			{
				FOcclusionQueryRHIParamRef BatchOcclusionQuery = BatchOcclusionQueries(FirstBatchIndex + BatchIndex);
				const INT FirstPrimitiveInBatch = BatchIndex * MaxBatchedPrimitives;
				const INT NumPrimitivesInBatch = Clamp<INT>( NumPrimitives - FirstPrimitiveInBatch, 0, MaxBatchedPrimitives );

				const FIntRect& Scissor = BatchScissorRects(FirstBatchIndex + BatchIndex);
				if( Scissor.Max.X > 0 )
				{
					RHISetScissorRect(TRUE,Scissor.Min.X,Scissor.Min.Y,Scissor.Max.X,Scissor.Max.Y);
				}
				RHIBeginOcclusionQuery(BatchOcclusionQuery);
				if( NumPrimitivesInBatch > 0 )
				{
					RHIDrawIndexedPrimitive(GOcclusionQueryBoxBuffers.IndexBufferRHI,PT_TriangleList,0,
						FirstPrimitiveInBatch * 8,NumPrimitivesInBatch * 8,FirstPrimitiveInBatch * 12 * 3,NumPrimitivesInBatch * 12);
				}
				RHIEndOcclusionQuery(BatchOcclusionQuery);
				if( Scissor.Max.X > 0 )
				{
					RHISetScissorRect(FALSE,0,0,0,0);
				}
			}
		}

		INC_DWORD_STAT_BY(STAT_OcclusionQueries,BatchOcclusionQueries.Num());

		// Reset the batch state.
		BatchOcclusionQueries.Empty();
		BatchScissorRects.Empty();
		Primitives.Empty();
		CurrentBatchOcclusionQuery = FOcclusionQueryRHIRef();
	}
}

FOcclusionQueryRHIParamRef FOcclusionQueryBatcher::BatchPrimitive(const FBoxSphereBounds& Bounds)
{
	// Check if the current batch is full.
	if(!IsValidRef(FOcclusionQueryRHIRef(CurrentBatchOcclusionQuery)) || NumBatchedPrimitives >= MaxBatchedPrimitives)
	{
		check(OcclusionQueryPool);
		INT Index = BatchOcclusionQueries.AddItem( OcclusionQueryPool->AllocateQuery() );
		BatchScissorRects.AddItem( FIntRect(0,0,0,0) );
		CurrentBatchOcclusionQuery = BatchOcclusionQueries( Index );
		NumBatchedPrimitives = 0;
	}

	// Add the primitive to the current batch.
	FPrimitive* const Primitive = new(Primitives) FPrimitive;
	Primitive->Origin = Bounds.Origin;
	Primitive->Extent = Bounds.BoxExtent;
	NumBatchedPrimitives++;

	return CurrentBatchOcclusionQuery;
}

FOcclusionQueryRHIParamRef FOcclusionQueryBatcher::BatchScissoredPrimitive(const FBoxSphereBounds& Bounds,const FIntRect& Scissor)
{
	// A batch of its own. A batch's boxes are its share of the vertex buffer and only the last batch may be short, so
	// the batch before it and this one are filled up with empty boxes.
	for( INT Pass = 0;Pass < 2;Pass++ )
	{
		if( IsValidRef(FOcclusionQueryRHIRef(CurrentBatchOcclusionQuery)) )
		{
			for( ;NumBatchedPrimitives < MaxBatchedPrimitives;NumBatchedPrimitives++ )
			{
				FPrimitive* const Filler = new(Primitives) FPrimitive;
				Filler->Origin = Bounds.Origin;
				Filler->Extent = FVector(0,0,0);
			}
		}
		if( Pass == 0 )
		{
			BatchPrimitive(Bounds);
			BatchScissorRects.Last() = Scissor;
		}
	}
	return BatchOcclusionQueries.Last();
}

void FSceneRenderer::BeginOcclusionTests(FViewInfo& View)
{
	FSceneViewState* ViewState = (FSceneViewState*)View.State;

	if(ViewState && !View.bDisableQuerySubmissions)
	{
		SCOPE_CYCLE_COUNTER(STAT_BeginOcclusionTestsTime);

		// Lookup the vertex shader.
		TShaderMapRef<FOcclusionQueryVertexShader> VertexShader(GetGlobalShaderMap());

		// Issue this frame's occlusion queries (occlusion queries from last frame may still be in flight)
		typedef TMap<FSceneViewState::FProjectedShadowKey, FOcclusionQueryRHIRef> TShadowOcclusionQueryMap;
		TShadowOcclusionQueryMap& ShadowOcclusionQueryMap = ViewState->ShadowOcclusionQueryMap;

		// Clear primitives which haven't been visible recently out of the occlusion history, and reset old pending occlusion queries.
		ViewState->TrimOcclusionHistory(ViewFamily.CurrentRealTime - GEngine->PrimitiveProbablyVisibleTime,ViewFamily.CurrentRealTime);

		// Depth tests, no depth writes, no color writes, opaque, solid rasterization wo/ backface culling.
		RHISetDepthState(TStaticDepthState<FALSE,CF_LessEqual>::GetRHI());
		RHISetColorWriteEnable(FALSE);
		// We only need to render the front-faces of the culling geometry (this halves the amount of pixels we touch)
		RHISetRasterizerState(
			View.bReverseCulling ? TStaticRasterizerState<FM_Solid,CM_CCW>::GetRHI() : TStaticRasterizerState<FM_Solid,CM_CW>::GetRHI()); 
		RHISetBlendState(TStaticBlendState<>::GetRHI());

		// Set the occlusion query shaders.
		VertexShader->SetParameters(View.ViewProjectionMatrix);

		SetGlobalBoundShaderState(OcclusionTestBoundShaderState,GOcclusionQueryVertexDeclaration.VertexDeclarationRHI,*VertexShader,NULL,sizeof(FVector));

		// Give back all these occlusion queries to the pool.
		for ( TShadowOcclusionQueryMap::TIterator QueryIt(ShadowOcclusionQueryMap); QueryIt; ++QueryIt )
		{
			//FOcclusionQueryRHIParamRef Query = QueryIt.Value();
			//check( Query.GetRefCount() == 1 );
			ViewState->OcclusionQueryPool.ReleaseQuery( QueryIt.Value() );
		}
		ShadowOcclusionQueryMap.Reset();

		for(INT ShadowIndex = 0;ShadowIndex < ProjectedShadows.Num();ShadowIndex++)
		{
			const FProjectedShadowInfo& ProjectedShadowInfo = ProjectedShadows(ShadowIndex);

			// Don't query preshadows, since they are culled if their subject is occluded.
			if(!ProjectedShadowInfo.bPreShadow)
			{
				// If the shadow frustum is farther from the view origin than the near clipping plane,
				// it can't intersect the near clipping plane.
				UBOOL bIntersectsNearClippingPlane = ProjectedShadowInfo.ReceiverFrustum.IntersectSphere(View.ViewOrigin,View.NearClippingDistance * appSqrt(3.0f));
				if( !bIntersectsNearClippingPlane )
				{
					// Allocate an occlusion query for the primitive from the occlusion query pool.
					FOcclusionQueryRHIRef ShadowOcclusionQuery = ViewState->OcclusionQueryPool.AllocateQuery();

					// Draw the primitive's bounding box, using the occlusion query.
					RHIBeginOcclusionQuery(ShadowOcclusionQuery);

					void* VerticesPtr;
					void* IndicesPtr;
					// preallocate memory to fill out with vertices and indices
					RHIBeginDrawIndexedPrimitiveUP( PT_TriangleList, 12, 8, sizeof(FVector), VerticesPtr, 0, 36, sizeof(WORD), IndicesPtr);
					FVector* Vertices = (FVector*)VerticesPtr;
					WORD* Indices = (WORD*)IndicesPtr;

					// Generate vertices for the shadow's frustum.
					for(UINT Z = 0;Z < 2;Z++)
					{
						for(UINT Y = 0;Y < 2;Y++)
						{
							for(UINT X = 0;X < 2;X++)
							{
								const FVector4 UnprojectedVertex = ProjectedShadowInfo.InvReceiverMatrix.TransformFVector4(
									FVector4(
										(X ? -1.0f : 1.0f),
										(Y ? -1.0f : 1.0f),
										(Z ?  1.0f : 0.0f),
										1.0f
										)
									);
								const FVector ProjectedVertex = UnprojectedVertex / UnprojectedVertex.W;
								Vertices[GetCubeVertexIndex(X,Y,Z)] = ProjectedVertex;
							}
						}
					}

					// we just copy the indices right in
					appMemcpy(Indices, GCubeIndices, sizeof(GCubeIndices));

					FSceneViewState::FProjectedShadowKey Key(ProjectedShadowInfo.SubjectSceneInfo->Component,ProjectedShadowInfo.LightSceneInfo->LightComponent);
					checkSlow(ShadowOcclusionQueryMap.Find(Key) == NULL);
					ShadowOcclusionQueryMap.Set(Key, ShadowOcclusionQuery);

					RHIEndDrawIndexedPrimitiveUP();
					RHIEndOcclusionQuery(ShadowOcclusionQuery);
				}
			}
		}

		// Don't do primitive occlusion if we have a view parent or are frozen.
#if !FINAL_RELEASE
		if ( !ViewState->HasViewParent() && !ViewState->bIsFrozen )
#endif
		{
			View.IndividualOcclusionQueries.Flush();
			View.GroupedOcclusionQueries.Flush();
		}
		
		// Reenable color writes.
		RHISetColorWriteEnable(TRUE);

		// Kick the commands.
		RHIKickCommandBuffer();
	}
}
