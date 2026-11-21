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
	// Only allow primitives that are in the world DPG to be occluded.
	const UINT DepthPriorityGroup = CompactPrimitiveSceneInfo.bHasViewDependentDPG ?
		CompactPrimitiveSceneInfo.Proxy->GetDepthPriorityGroup(&View) :
		CompactPrimitiveSceneInfo.StaticDepthPriorityGroup;
	const UBOOL bIsOccludable = DepthPriorityGroup == SDPG_World;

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
			if(	IsValidRef(PrimitiveOcclusionHistory->PendingOcclusionQuery) )
			{
				// NOTE: RHIGetOcclusionQueryResult should never fail when using a blocking call, rendering artifacts may show up.
				if ( RHIGetOcclusionQueryResult(PrimitiveOcclusionHistory->PendingOcclusionQuery,NumPixels,TRUE) )
				{
					// The primitive is occluded if non of its bounding box's pixels were visible in the previous frame's occlusion query.
					bIsOccluded = (NumPixels == 0);

					PrimitiveOcclusionHistory->LastPixelsPercentage = NumPixels / (View.SizeX * View.SizeY);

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
				PrimitiveOcclusionHistory->PendingOcclusionQuery = View.IndividualOcclusionQueries.BatchPrimitive(OcclusionBounds);	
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

				RHIBeginOcclusionQuery(BatchOcclusionQuery);
				if( NumPrimitivesInBatch > 0 )
				{
					RHIDrawIndexedPrimitive(GOcclusionQueryBoxBuffers.IndexBufferRHI,PT_TriangleList,0,
						FirstPrimitiveInBatch * 8,NumPrimitivesInBatch * 8,FirstPrimitiveInBatch * 12 * 3,NumPrimitivesInBatch * 12);
				}
				RHIEndOcclusionQuery(BatchOcclusionQuery);
			}
		}

		INC_DWORD_STAT_BY(STAT_OcclusionQueries,BatchOcclusionQueries.Num());

		// Reset the batch state.
		BatchOcclusionQueries.Empty();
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
