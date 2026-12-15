/*=============================================================================
	SceneRendering.cpp: Scene rendering.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "SimpleMaterial.h"

/*-----------------------------------------------------------------------------
	Globals
-----------------------------------------------------------------------------*/

/**
	This debug variable is toggled by the 'toggleocclusion' console command.
	Turning it on will still issue all queries but ignore the results, which
	makes it possible to analyze those queries in NvPerfHUD. It will also
	stabilize the succession of draw calls in a paused game.
*/
UBOOL GIgnoreAllOcclusionQueries = FALSE;

/**
	This debug variable is set by the 'FullMotionBlur [N]' console command.
	Setting N to -1 or leaving it blank will make the Motion Blur effect use the
	default setting (whatever the game chooses).
	N = 0 forces FullMotionBlur off.
	N = 1 forces FullMotionBlur on.
 */
INT GMotionBlurFullMotionBlur = -1;

/*-----------------------------------------------------------------------------
	FViewInfo
-----------------------------------------------------------------------------*/

/** 
 * Initialization constructor. Passes all parameters to FSceneView constructor
 */
FViewInfo::FViewInfo(
	const FSceneViewFamily* InFamily,
	FSceneViewStateInterface* InState,
	INT InParentViewIndex,
	const FSceneViewFamily* InParentViewFamily,
	FSynchronizedActorVisibilityHistory* InActorVisibilityHistory,
	const AActor* InViewActor,
	const UPostProcessChain* InPostProcessChain,
	const FPostProcessSettings* InPostProcessSettings,
	FViewElementDrawer* InDrawer,
	FLOAT InX,
	FLOAT InY,
	FLOAT InSizeX,
	FLOAT InSizeY,
	const FMatrix& InViewMatrix,
	const FMatrix& InProjectionMatrix,
	const FLinearColor& InBackgroundColor,
	const FLinearColor& InOverlayColor,
	const FLinearColor& InColorScale,
	const TArray<FPrimitiveSceneInfo*>& InHiddenPrimitives,
	FLOAT InLODDistanceFactor
	)
	:	FSceneView(
			InFamily,
			InState,
			InParentViewIndex,
			InParentViewFamily,
			InActorVisibilityHistory,
			InViewActor,
			InPostProcessChain,
			InPostProcessSettings,
			InDrawer,
			InX,
			InY,
			InSizeX,
			InSizeY,
			InViewMatrix,
			InProjectionMatrix,
			InBackgroundColor,
			InOverlayColor,
			InColorScale,
			InHiddenPrimitives,
			InLODDistanceFactor
			)
	,	bRequiresVelocities( FALSE )
	,	bRequiresPrevTransforms( FALSE )
	,	bPrevTransformsReset( FALSE )
	,	bIgnoreExistingQueries( FALSE )
	,	bDisableQuerySubmissions( FALSE )
	,	NumVisibleStaticMeshElements(0)
	,	NumVisibleDynamicPrimitives(0)
	,	IndividualOcclusionQueries((FSceneViewState*)InState,1)
	,	GroupedOcclusionQueries((FSceneViewState*)InState,FOcclusionQueryBatcher::OccludedPrimitiveQueryBatchSize)
{
	PrevViewProjMatrix.SetIdentity();
	PrevViewRotationProjMatrix.SetIdentity();
	PrevViewOrigin = FVector(0,0,0);

	// Clear fog constants.
	for(INT LayerIndex = 0; LayerIndex < ARRAY_COUNT(FogDistanceScale); LayerIndex++)
	{
		FogMinHeight[LayerIndex] = FogMaxHeight[LayerIndex] = FogDistanceScale[LayerIndex] = 0.0f;
		FogStartDistance[LayerIndex] = 0.f;
		FogInScattering[LayerIndex] = FLinearColor::Black;
		FogExtinctionDistance[LayerIndex] = FLT_MAX;
	}
}

/** 
 * Initialization constructor. 
 * @param InView - copy to init with
 */
FViewInfo::FViewInfo(const FSceneView* InView)
	:	FSceneView(*InView)
	,	bHasTranslucentViewMeshElements( 0 )
	,	bHasDistortionViewMeshElements( 0 )
	,	bRequiresVelocities( FALSE )
	,	bRequiresPrevTransforms( FALSE )
	,	bPrevTransformsReset( FALSE )
	,	bIgnoreExistingQueries( FALSE )
	,	bDisableQuerySubmissions( FALSE )
	,	NumVisibleStaticMeshElements(0)
	,	NumVisibleDynamicPrimitives(0)
	,	IndividualOcclusionQueries((FSceneViewState*)InView->State,1)
	,	GroupedOcclusionQueries((FSceneViewState*)InView->State,FOcclusionQueryBatcher::OccludedPrimitiveQueryBatchSize)
{
	PrevViewProjMatrix.SetIdentity();
	PrevViewRotationProjMatrix.SetIdentity();
	PrevViewOrigin = FVector(0,0,0);

	// Clear fog constants.
	for(INT LayerIndex = 0; LayerIndex < ARRAY_COUNT(FogDistanceScale); LayerIndex++)
	{
		FogMinHeight[LayerIndex] = FogMaxHeight[LayerIndex] = FogDistanceScale[LayerIndex] = 0.0f;
		FogStartDistance[LayerIndex] = 0.f;
		FogInScattering[LayerIndex] = FLinearColor::Black;
		FogExtinctionDistance[LayerIndex] = FLT_MAX;
	}

	// The scene colour grade of a view with post-process settings, for a renderer that draws no post-process (SimpleMaterial.h):
	// noted before its final copy (FinishRenderViewTarget)
	SimpleSceneGrade[0] = FVector(0.f,0.f,0.f);
	SimpleSceneGrade[1] = SimpleSceneGrade[2] = FVector(1.f,1.f,1.f);
	SimpleSceneGrade[3] = FVector(0.f,0.f,0.f);
	if( PostProcessSettings || PostProcessChain )
	{
		const UBOOL bGrade = PostProcessSettings && PostProcessSettings->bEnableSceneEffect;
		SimpleSceneGrade[0] = bGrade ? PostProcessSettings->Scene_Shadows : FVector(0.f,0.f,0.f);
		SimpleSceneGrade[1] = bGrade ? PostProcessSettings->Scene_HighLights : FVector(1.f,1.f,1.f);
		SimpleSceneGrade[2] = bGrade ? PostProcessSettings->Scene_MidTones : FVector(1.f,1.f,1.f);
		SimpleSceneGrade[3] = FVector(bGrade ? PostProcessSettings->Scene_Desaturation : 0.f, 0.f, 0.f);
		// (a post-process material that is the scene raised to a power and scaled folds in: drawn before the grade,
		// pow(x * s^(1/p), p) graded is pow(x * s^(1/p) * h^(-1/p), p * m) while the grade has no shadows)
		for( INT EffectIdx=0; PostProcessChain && EffectIdx < PostProcessChain->Effects.Num(); EffectIdx++ )
		{
			UMaterialEffect* Effect = Cast<UMaterialEffect>(PostProcessChain->Effects(EffectIdx));
			FLOAT Power;
			FVector Scale;
			if( Effect && Effect->IsShown(InView) && GetSimpleSceneCurve( Effect->Material, Power, Scale ) && Scale.GetMin() > 0.f )
			{
				for( INT Channel=0; Channel<3; Channel++ )
				{
					SimpleSceneGrade[1][Channel] = appPow( SimpleSceneGrade[1][Channel] / Scale[Channel], 1.f / Power );
					SimpleSceneGrade[2][Channel] *= Power;
				}
			}
		}
	}

	if( PostProcessChain )
	{
		// create render proxies for any post process effects in this view
		for( INT EffectIdx=0; EffectIdx < PostProcessChain->Effects.Num(); EffectIdx++ )
		{
			UPostProcessEffect* Effect = PostProcessChain->Effects(EffectIdx);
			// only add a render proxy if the effect is enabled
			if( Effect && Effect->IsShown(InView) )
			{
				FPostProcessSceneProxy* PostProcessSceneProxy = Effect->CreateSceneProxy(
					PostProcessSettings && Effect->bUseWorldSettings ? PostProcessSettings : NULL
					);
				if( PostProcessSceneProxy )
				{
					PostProcessSceneProxies.AddRawItem(PostProcessSceneProxy);
					bRequiresVelocities = bRequiresVelocities || PostProcessSceneProxy->RequiresVelocities( MotionBlurParameters );
					bRequiresPrevTransforms = bRequiresPrevTransforms || PostProcessSceneProxy->RequiresPreviousTransforms();
				}
			}
		}

		if (bRequiresVelocities)
		{
			// Previous transforms are required for velocity calculations
			bRequiresPrevTransforms = TRUE;
		}

		// Mark the final post-processing effect so that we can render it directly to the view render target.
		UINT DPGIndex = SDPG_PostProcess;
		INT FinalIdx = -1;
		for( INT ProxyIdx=0; ProxyIdx < PostProcessSceneProxies.Num(); ProxyIdx++ )
		{
			if( PostProcessSceneProxies(ProxyIdx).GetDepthPriorityGroup() == DPGIndex
				&& !PostProcessSceneProxies(ProxyIdx).GetAffectsLightingOnly())
			{
				FinalIdx = ProxyIdx;
				PostProcessSceneProxies(FinalIdx).TerminatesPostProcessChain( FALSE );
			}
		}
		if (FinalIdx != -1)
		{
			PostProcessSceneProxies(FinalIdx).TerminatesPostProcessChain( TRUE );
		}
	}
}

/** 
 * Destructor. 
 */
FViewInfo::~FViewInfo()
{
	for(INT ResourceIndex = 0;ResourceIndex < DynamicResources.Num();ResourceIndex++)
	{
		DynamicResources(ResourceIndex)->ReleasePrimitiveResource();
	}
}

/** 
 * Initializes the dynamic resources used by this view's elements. 
 */
void FViewInfo::InitDynamicResources()
{
	for(INT ResourceIndex = 0;ResourceIndex < DynamicResources.Num();ResourceIndex++)
	{
		DynamicResources(ResourceIndex)->InitPrimitiveResource();
	}
}


/*-----------------------------------------------------------------------------
FSceneRenderer
-----------------------------------------------------------------------------*/

FSceneRenderer::FSceneRenderer(const FSceneViewFamily* InViewFamily,FHitProxyConsumer* HitProxyConsumer,const FMatrix& InCanvasTransform)
:	Scene(InViewFamily->Scene ? (FScene*)InViewFamily->Scene->GetRenderScene() : NULL)
,	ViewFamily(*InViewFamily)
,	CanvasTransform(InCanvasTransform)
,	PreviousFrameTime(0)
{
	// Collect dynamic shadow stats if the view family has the appropriate container object.
	if( InViewFamily->DynamicShadowStats )
	{
		bShouldGatherDynamicShadowStats = TRUE;
	}
	else
	{
		bShouldGatherDynamicShadowStats = FALSE;
	}

	// Copy the individual views.
	Views.Empty(InViewFamily->Views.Num());
	for(INT ViewIndex = 0;ViewIndex < InViewFamily->Views.Num();ViewIndex++)
	{
		// Construct a FViewInfo with the FSceneView properties.
		FViewInfo* ViewInfo = new(Views) FViewInfo(InViewFamily->Views(ViewIndex));
		ViewFamily.Views(ViewIndex) = ViewInfo;
		ViewInfo->Family = &ViewFamily;

		// Batch the view's elements for later rendering.
		if(ViewInfo->Drawer)
		{
			FViewElementPDI ViewElementPDI(ViewInfo,HitProxyConsumer);
			ViewInfo->Drawer->Draw(ViewInfo,&ViewElementPDI);
		}
	}
	
	if(HitProxyConsumer)
	{
		// Set the hit proxies show flag.
		ViewFamily.ShowFlags |= SHOW_HitProxies;
	}

	// Calculate the screen extents of the view family.
	UBOOL bInitializedExtents = FALSE;
	FLOAT MinFamilyX = 0;
	FLOAT MinFamilyY = 0;
	FLOAT MaxFamilyX = 0;
	FLOAT MaxFamilyY = 0;
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		const FSceneView* View = &Views(ViewIndex);
		if(!bInitializedExtents)
		{
			MinFamilyX = View->X;
			MinFamilyY = View->Y;
			MaxFamilyX = View->X + View->SizeX;
			MaxFamilyY = View->Y + View->SizeY;
			bInitializedExtents = TRUE;
		}
		else
		{
			MinFamilyX = Min(MinFamilyX,View->X);
			MinFamilyY = Min(MinFamilyY,View->Y);
			MaxFamilyX = Max(MaxFamilyX,View->X + View->SizeX);
			MaxFamilyY = Max(MaxFamilyY,View->Y + View->SizeY);
		}
	}
	FamilySizeX = appTrunc(MaxFamilyX - MinFamilyX);
	FamilySizeY = appTrunc(MaxFamilyY - MinFamilyY);

	// Allocate the render target space to 
	check(bInitializedExtents);
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		FViewInfo& View = Views(ViewIndex);
		View.RenderTargetX = appTrunc(View.X - MinFamilyX);
		View.RenderTargetY = appTrunc(View.Y - MinFamilyY);
		View.RenderTargetSizeX = Min<INT>(appTrunc(View.SizeX),ViewFamily.RenderTarget->GetSizeX());
		View.RenderTargetSizeY = Min<INT>(appTrunc(View.SizeY),ViewFamily.RenderTarget->GetSizeY());

		// Set the vector used by shaders to convert projection-space coordinates to texture space.
		View.ScreenPositionScaleBias =
			FVector4(
				View.SizeX / GSceneRenderTargets.GetBufferSizeX() / +2.0f,
				View.SizeY / GSceneRenderTargets.GetBufferSizeY() / -2.0f,
				(View.SizeY / 2.0f + GPixelCenterOffset + View.RenderTargetY) / GSceneRenderTargets.GetBufferSizeY(),
				(View.SizeX / 2.0f + GPixelCenterOffset + View.RenderTargetX) / GSceneRenderTargets.GetBufferSizeX()
				);
	}

#if !FINAL_RELEASE
	// copy off the requests
	// (I apologize for the const_cast, but didn't seem worth refactoring just for the freezerendering command)
	bHasRequestedToggleFreeze = const_cast<FRenderTarget*>(InViewFamily->RenderTarget)->HasToggleFreezeCommand();
#endif

#if CONSOLE
	bUseDepthOnlyPass = TRUE;
#else
	// Use a depth only pass if we are using full blown directional lightmaps
	// Otherwise base pass pixel shaders will be cheap and there will be little benefit to rendering a depth only pass
	bUseDepthOnlyPass = GSystemSettings.bAllowDirectionalLightMaps;
#endif
}

/**
 * Helper structure for sorted shadow stats.
 */
struct FSortedShadowStats
{
	/** Light/ primitive interaction.												*/
	FLightPrimitiveInteraction* Interaction;
	/** Shadow stat.																*/
	FCombinedShadowStats		ShadowStat;
};

/** Comparison operator used by sort. Sorts by light and then by pass number.	*/
IMPLEMENT_COMPARE_CONSTREF( FSortedShadowStats, SceneRendering,	{ if( B.Interaction->GetLightId() == A.Interaction->GetLightId() ) { return A.ShadowStat.ShadowPassNumber - B.ShadowStat.ShadowPassNumber; } else { return A.Interaction->GetLightId() - B.Interaction->GetLightId(); } } )

/**
 * Destructor, stringifying stats if stats gathering was enabled. 
 */
FSceneRenderer::~FSceneRenderer()
{
#if STATS
	// Stringify stats.
	if( bShouldGatherDynamicShadowStats )
	{
		check(ViewFamily.DynamicShadowStats);

		// Move from TMap to TArray and sort shadow stats.
		TArray<FSortedShadowStats> SortedShadowStats;
		for( TMap<FLightPrimitiveInteraction*,FCombinedShadowStats>::TIterator It(InteractionToDynamicShadowStatsMap); It; ++It )
		{
			FSortedShadowStats SortedStat;
			SortedStat.Interaction	= It.Key();
			SortedStat.ShadowStat	= It.Value();
			SortedShadowStats.AddItem( SortedStat );
		}

		// Only sort if there is something to sort.
		if( SortedShadowStats.Num() )
		{
			Sort<USE_COMPARE_CONSTREF(FSortedShadowStats,SceneRendering)>( SortedShadowStats.GetTypedData(), SortedShadowStats.Num() );
		}

		const ULightComponent* PreviousLightComponent = NULL;

		// Iterate over sorted list and stringify entries.
		for( INT StatIndex=0; StatIndex<SortedShadowStats.Num(); StatIndex++ )
		{
			const FSortedShadowStats&	SortedStat		= SortedShadowStats(StatIndex);
			FLightPrimitiveInteraction* Interaction		= SortedStat.Interaction;
			const FCombinedShadowStats&	ShadowStat		= SortedStat.ShadowStat;
			const ULightComponent*		LightComponent	= Interaction->GetLight()->LightComponent;
			
			// Only emit light row if the light has changed.
			if( PreviousLightComponent != LightComponent )
			{
				PreviousLightComponent = LightComponent;
				FDynamicShadowStatsRow StatsRow;
				
				// Figure out light name and add it.
				FString	LightName;
				if( LightComponent->GetOwner() )
				{
					LightName = LightComponent->GetOwner()->GetName();
				}
				else
				{
					LightName = FString(TEXT("Ownerless ")) + LightComponent->GetClass()->GetName();
				}
				new(StatsRow.Columns) FString(*LightName);
				
				// Add radius information for pointlight derived classes.
				FString Radius;
				if( LightComponent->IsA(UPointLightComponent::StaticClass()) )
				{
					Radius = FString::Printf(TEXT("Radius: %i"),appTrunc(((UPointLightComponent*)LightComponent)->Radius));
				}
				new(StatsRow.Columns) FString(*Radius);

				// Empty column.
				new(StatsRow.Columns) FString(TEXT(""));

				// Empty column.
				new(StatsRow.Columns) FString(TEXT(""));

				// Class name.
				new(StatsRow.Columns) FString(LightComponent->GetClass()->GetName());

				// Fully qualified name.
				new(StatsRow.Columns) FString(*LightComponent->GetPathName().Replace(PLAYWORLD_PACKAGE_PREFIX,TEXT("")));

				// Add row.
				INT Index = ViewFamily.DynamicShadowStats->AddZeroed();
				(*ViewFamily.DynamicShadowStats)(Index) = StatsRow;
			}

			// Subjects
			for( INT SubjectIndex=0; SubjectIndex<ShadowStat.SubjectPrimitives.Num(); SubjectIndex++ )
			{
				const FPrimitiveSceneInfo*	PrimitiveSceneInfo	= ShadowStat.SubjectPrimitives(SubjectIndex);
				UPrimitiveComponent*		PrimitiveComponent	= PrimitiveSceneInfo->Component;
				FDynamicShadowStatsRow		StatsRow;

				// Empty column.
				new(StatsRow.Columns) FString(TEXT(""));

				// Figure out actor name and add it.
				FString	PrimitiveName;
				if( PrimitiveComponent->GetOwner() )
				{
					PrimitiveName = PrimitiveComponent->GetOwner()->GetName();
				}
				else if( PrimitiveComponent->IsA(UModelComponent::StaticClass()) )
				{
					PrimitiveName = FString(TEXT("BSP"));
				}
				else
				{
					PrimitiveName = FString(TEXT("Ownerless"));
				}
				new(StatsRow.Columns) FString(*PrimitiveName);

				// Shadow type.
				FString ShadowType;
				if( ShadowStat.ShadowResolution != INDEX_NONE )
				{
					ShadowType = FString::Printf(TEXT("Projected (Res: %i)"), ShadowStat.ShadowResolution);
				}
				else
				{
					ShadowType = TEXT("Volume");
				}
				new(StatsRow.Columns) FString(*ShadowType);

				// Shadow pass number.
				FString ShadowPassNumber = TEXT("");
				if( ShadowStat.ShadowResolution != INDEX_NONE )
				{
					if( ShadowStat.ShadowPassNumber != INDEX_NONE )
					{
						ShadowPassNumber = FString::Printf(TEXT("%i"),ShadowStat.ShadowPassNumber);
					}
					else
					{
						ShadowPassNumber = TEXT("N/A");
					}
				}
				new(StatsRow.Columns) FString(*ShadowPassNumber);

				// Class name.
				new(StatsRow.Columns) FString(PrimitiveComponent->GetClass()->GetName());

				// Fully qualified name.
				new(StatsRow.Columns) FString(*PrimitiveComponent->GetPathName().Replace(PLAYWORLD_PACKAGE_PREFIX,TEXT("")));

				// Add row.
				INT Index = ViewFamily.DynamicShadowStats->AddZeroed();
				(*ViewFamily.DynamicShadowStats)(Index) = StatsRow;
			}

			// PreShadow
			for( INT PreShadowIndex=0; PreShadowIndex<ShadowStat.PreShadowPrimitives.Num(); PreShadowIndex++ )
			{
				const FPrimitiveSceneInfo*	PrimitiveSceneInfo	= ShadowStat.PreShadowPrimitives(PreShadowIndex);
				UPrimitiveComponent*		PrimitiveComponent	= PrimitiveSceneInfo->Component;
				FDynamicShadowStatsRow		StatsRow;

				// Empty column.
				new(StatsRow.Columns) FString(TEXT(""));

				// Empty column.
				new(StatsRow.Columns) FString(TEXT(""));

				// Figure out actor name and add it.
				FString	PrimitiveName;
				if( PrimitiveComponent->GetOwner() )
				{
					PrimitiveName = PrimitiveComponent->GetOwner()->GetName();
				}
				else if( PrimitiveComponent->IsA(UModelComponent::StaticClass()) )
				{
					PrimitiveName = FString(TEXT("BSP"));
				}
				else
				{
					PrimitiveName = FString(TEXT("Ownerless"));
				}
				new(StatsRow.Columns) FString(*PrimitiveName);

				// Empty column.
				new(StatsRow.Columns) FString(TEXT(""));

				// Class name.
				new(StatsRow.Columns) FString(PrimitiveComponent->GetClass()->GetName());

				// Fully qualified name.
				new(StatsRow.Columns) FString(*PrimitiveComponent->GetPathName().Replace(PLAYWORLD_PACKAGE_PREFIX,TEXT("")));

				// Add row.
				INT Index = ViewFamily.DynamicShadowStats->AddZeroed();
				(*ViewFamily.DynamicShadowStats)(Index) = StatsRow;
			}
		}
	}
#endif
}

/**
 * Helper for InitViews to detect large camera movement.
 */
static bool IsLargeCameraMovement(FSceneView& View, const FMatrix& PrevViewMatrix, const FVector& PrevViewOrigin, FLOAT CameraRotationThreshold, FLOAT CameraTranslationThreshold)
{
	/** Disable motion blur if the camera has changed too much this frame. */
	FLOAT RotationThreshold = appCos( CameraRotationThreshold*PI/180.0f );
	FLOAT AngleAxis0 = View.ViewMatrix.GetAxis(0) | PrevViewMatrix.GetAxis(0);
	FLOAT AngleAxis1 = View.ViewMatrix.GetAxis(1) | PrevViewMatrix.GetAxis(1);
	FLOAT AngleAxis2 = View.ViewMatrix.GetAxis(2) | PrevViewMatrix.GetAxis(2);
	FVector Distance = FVector(View.ViewOrigin) - PrevViewOrigin;
	return 
		AngleAxis0 < RotationThreshold ||
		AngleAxis1 < RotationThreshold ||
		AngleAxis2 < RotationThreshold ||
		Distance.Size() > CameraTranslationThreshold;
}

/**
 * Initialize scene's views.
 * Check visibility, sort translucent items, etc.
 */
void FSceneRenderer::InitViews()
{
	SCOPE_CYCLE_COUNTER(STAT_InitViewsTime);

	// Setup motion blur parameters (also check for camera movement thresholds)
	PreviousFrameTime = ViewFamily.CurrentRealTime;
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		FViewInfo& View = Views(ViewIndex);
		FSceneViewState* ViewState = (FSceneViewState*) View.State;
		static UBOOL bEnableTimeScale = TRUE;

		// We can't use LatentOcclusionQueries when doing TiledScreenshot because in that case
		// 1-frame lag = 1-tile lag = clipped geometry, so we turn off occlusion queries
		// Occlusion culling is also disabled for hit proxy rendering.
		extern UBOOL GIsTiledScreenshot;
		const UBOOL bIsHitTesting = (ViewFamily.ShowFlags & SHOW_HitProxies) != 0;
		if (GIsTiledScreenshot || GIgnoreAllOcclusionQueries || bIsHitTesting)
		{
			View.bDisableQuerySubmissions = TRUE;
			View.bIgnoreExistingQueries = TRUE;
		}

		if ( ViewState )
		{
			// determine if we are initializing or we should reset the persistent state
			const FLOAT DeltaTime = View.Family->CurrentRealTime - ViewState->LastRenderTime;
			const UBOOL bFirstFrameOrTimeWasReset = DeltaTime < -0.0001f || ViewState->LastRenderTime < 0.0001f;

			// detect conditions where we should reset occlusion queries
			if (bFirstFrameOrTimeWasReset || 
				ViewState->LastRenderTime + GEngine->PrimitiveProbablyVisibleTime < View.Family->CurrentRealTime ||
				IsLargeCameraMovement(View, 
					ViewState->PrevViewMatrixForOcclusionQuery, 
					ViewState->PrevViewOriginForOcclusionQuery, 
					GEngine->CameraRotationThreshold, GEngine->CameraTranslationThreshold))
			{
				View.bIgnoreExistingQueries = TRUE;
			}
			ViewState->PrevViewMatrixForOcclusionQuery = View.ViewMatrix;
			ViewState->PrevViewOriginForOcclusionQuery = View.ViewOrigin;


			// detect conditions where we should reset motion blur 
			if (View.bRequiresPrevTransforms)
			{
				if (bFirstFrameOrTimeWasReset || 
					IsLargeCameraMovement(View, 
					ViewState->PrevViewMatrix, ViewState->PrevViewOrigin, 
					View.MotionBlurParameters.RotationThreshold, 
					View.MotionBlurParameters.TranslationThreshold))
				{
					ViewState->PrevProjMatrix				= View.ProjectionMatrix;
					ViewState->PendingPrevProjMatrix		= View.ProjectionMatrix;
					ViewState->PrevViewMatrix				= View.ViewMatrix;
					ViewState->PendingPrevViewMatrix		= View.ViewMatrix;
					ViewState->PrevViewOrigin				= View.ViewOrigin;
					ViewState->PendingPrevViewOrigin		= View.ViewOrigin;
					ViewState->MotionBlurTimeScale			= 1.0f;

					// PT: If the motion blur shader is the last shader in the post-processing chain then it is the one that is
					//     adjusting for the viewport offset.  So it is always required and we can't just disable the work the
					//     shader does.  The correct fix would be to disable the effect when we don't need it and to properly mark
					//     the uber-postprocessing effect as the last effect in the chain.

					//View.bRequiresVelocities				= FALSE;
					View.bPrevTransformsReset				= TRUE;
				}
				else
				{
					// New frame detected.
					ViewState->PrevViewMatrix				= ViewState->PendingPrevViewMatrix;
					ViewState->PrevViewOrigin				= ViewState->PendingPrevViewOrigin;
					ViewState->PrevProjMatrix				= ViewState->PendingPrevProjMatrix;
					ViewState->PendingPrevProjMatrix		= View.ProjectionMatrix;
					ViewState->PendingPrevViewMatrix		= View.ViewMatrix;
					ViewState->PendingPrevViewOrigin		= View.ViewOrigin;
					ViewState->MotionBlurTimeScale			= bEnableTimeScale ? (1.0f / (DeltaTime * 30.0f)) : 1.0f;
				}

				View.PrevViewProjMatrix = ViewState->PrevViewMatrix * ViewState->PrevProjMatrix;
				View.PrevViewRotationProjMatrix = ViewState->PrevViewMatrix.RemoveTranslation() * ViewState->PrevProjMatrix;
				View.PrevViewOrigin = ViewState->PrevViewOrigin;
			}
			
			PreviousFrameTime = ViewState->LastRenderTime;
			ViewState->LastRenderTime = View.Family->CurrentRealTime;
		}

		/** Each view starts out rendering to the HDR scene color */
		View.bUseLDRSceneColor = FALSE;
	}

	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		FViewInfo& View = Views(ViewIndex);

		// Initialize the view elements' dynamic resources.
		View.InitDynamicResources();

		// Allocate the view's visibility maps.
		View.PrimitiveVisibilityMap.Init(TRUE,Scene->Primitives.GetMaxIndex());
		View.StaticMeshVisibilityMap.Init(FALSE,Scene->StaticMeshes.GetMaxIndex());
		View.StaticMeshOccluderMap.Init(FALSE,Scene->StaticMeshes.GetMaxIndex());
		View.StaticMeshVelocityMap.Init(FALSE,Scene->StaticMeshes.GetMaxIndex());

		View.VisibleLightInfos.Empty(Scene->Lights.GetMaxIndex());
		for(INT LightIndex = 0;LightIndex < Scene->Lights.GetMaxIndex();LightIndex++)
		{
			new(View.VisibleLightInfos) FVisibleLightInfo();
		}

		View.PrimitiveViewRelevanceMap.Empty(Scene->Primitives.GetMaxIndex());
		View.PrimitiveViewRelevanceMap.AddZeroed(Scene->Primitives.GetMaxIndex());

		// Mark the primitives in the view's HiddenPrimitives array as not visible.
		for(INT PrimitiveIndex = 0;PrimitiveIndex < View.HiddenPrimitives.Num();PrimitiveIndex++)
		{
			View.PrimitiveVisibilityMap(View.HiddenPrimitives(PrimitiveIndex)->Id) = FALSE;
		}
	}

	// Cull the scene's primitives against the view frustum.
	INT NumOccludedPrimitives = 0;
	INT NumCulledPrimitives = 0;
	for(TSparseArray<FPrimitiveSceneInfoCompact>::TConstIterator PrimitiveIt(Scene->Primitives);PrimitiveIt;++PrimitiveIt)
	{
		const FPrimitiveSceneInfoCompact& CompactPrimitiveSceneInfo = *PrimitiveIt;

		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
		{		
			FViewInfo& View = Views(ViewIndex);
			FSceneViewState* ViewState = (FSceneViewState*)View.State;

#if !FINAL_RELEASE
			if( ViewState )
			{
#if !CONSOLE
				// For visibility child views, check if the primitive was visible in the parent view.
				const FSceneViewState* const ViewParent = (FSceneViewState*)ViewState->GetViewParent();
				if(ViewParent && !ViewParent->ParentPrimitives.Contains(CompactPrimitiveSceneInfo.Component) )
				{
					continue;
				}
#endif

				// For views with frozen visibility, check if the primitive is in the frozen visibility set.
				if(ViewState->bIsFrozen && !ViewState->FrozenPrimitives.Contains(CompactPrimitiveSceneInfo.Component) )
				{
					continue;
				}
			}
#endif

			// Distance to camera in perspective viewports.
			FLOAT DistanceSquared = 0.0f;

			// Cull primitives based on distance to camera in perspective viewports and calculate distance, also used later for static
			// mesh elements.
			if( View.ViewOrigin.W > 0.0f )
			{
				// Compute the distance between the view and the primitive.
				DistanceSquared = (CompactPrimitiveSceneInfo.Bounds.Origin - View.ViewOrigin).SizeSquared()* Square(View.LODDistanceFactor);
				// Cull the primitive if the view is farther than its cull distance.
				if( DistanceSquared > Square(CompactPrimitiveSceneInfo.CullDistance) )
				{
					NumCulledPrimitives++;
					continue;
				}
			}

			if(!View.PrimitiveVisibilityMap.AccessCorrespondingBit(PrimitiveIt))
			{
				// Skip primitives which were marked as not visible because they were in the view's HiddenPrimitives array.
				continue;
			}

			// Check the primitive's bounding box against the view frustum.
			UBOOL bPrimitiveIsVisible = FALSE;
			if(View.ViewFrustum.IntersectSphere(CompactPrimitiveSceneInfo.Bounds.Origin,CompactPrimitiveSceneInfo.Bounds.SphereRadius))
			{
				// Prefetch the full primitive scene info.
				PREFETCH(CompactPrimitiveSceneInfo.PrimitiveSceneInfo);
				PREFETCH(CompactPrimitiveSceneInfo.Proxy);

				// Check whether the primitive is occluded this frame.
				const UBOOL bIsOccluded =
					!(ViewFamily.ShowFlags & SHOW_Wireframe) &&
					ViewState &&
					ViewState->UpdatePrimitiveOcclusion(CompactPrimitiveSceneInfo,View,ViewFamily.CurrentRealTime);

				if(!bIsOccluded)
				{
					// Compute the primitive's view relevance.
					FPrimitiveViewRelevance& ViewRelevance = View.PrimitiveViewRelevanceMap(PrimitiveIt.GetIndex());
					ViewRelevance = CompactPrimitiveSceneInfo.Proxy->GetViewRelevance(&View);

					if(ViewRelevance.bNeedsPreRenderView)
					{
						// Allow the primitive to process the view.
						CompactPrimitiveSceneInfo.Proxy->PreRenderView(&View, GetGlobalSceneRenderState()->FrameNumber);
					}

					if(ViewRelevance.bStaticRelevance)
					{
						// Mark the primitive's static meshes as visible.
						for(INT MeshIndex = 0;MeshIndex < CompactPrimitiveSceneInfo.PrimitiveSceneInfo->StaticMeshes.Num();MeshIndex++)
						{
							const FStaticMesh& StaticMesh = CompactPrimitiveSceneInfo.PrimitiveSceneInfo->StaticMeshes(MeshIndex);
							if(DistanceSquared >= StaticMesh.MinDrawDistanceSquared && DistanceSquared < StaticMesh.MaxDrawDistanceSquared)
							{
								// Mark static mesh as visible for rendering
								View.StaticMeshVisibilityMap(StaticMesh.Id) = TRUE;
								View.NumVisibleStaticMeshElements++;
							}
						}
					}

					if(ViewRelevance.bDynamicRelevance)
					{
						// Keep track of visible dynamic primitives.
						View.VisibleDynamicPrimitives.AddItem(CompactPrimitiveSceneInfo.PrimitiveSceneInfo);

						View.NumVisibleDynamicPrimitives++;
					}

					if(ViewRelevance.bTranslucentRelevance || ViewRelevance.bDecalRelevance)
					{
						for (UINT CheckDPGIndex = 0; CheckDPGIndex < SDPG_MAX_SceneRender; CheckDPGIndex++)
						{
							if (ViewRelevance.GetDPG(CheckDPGIndex) == TRUE)
							{
								if ( ViewRelevance.bDecalRelevance )
								{
									// Add to the set of decal primitives.
									View.DecalPrimSet[CheckDPGIndex].AddScenePrimitive(CompactPrimitiveSceneInfo.PrimitiveSceneInfo);
								}

								if( ViewRelevance.bTranslucentRelevance	)
								{
									// Add to set of dynamic translucent primitives
									View.TranslucentPrimSet[CheckDPGIndex].AddScenePrimitive(CompactPrimitiveSceneInfo.PrimitiveSceneInfo,View,ViewRelevance.bUsesSceneColor);

									if( ViewRelevance.bDistortionRelevance )
									{
										// Add to set of dynamic distortion primitives
										View.DistortionPrimSet[CheckDPGIndex].AddScenePrimitive(CompactPrimitiveSceneInfo.PrimitiveSceneInfo,View);
									}
								}
							}
						}
					}

					if( ViewRelevance.IsRelevant() )
					{
						// This primitive is in the view frustum, view relevant, and unoccluded; it's visible.
						bPrimitiveIsVisible = TRUE;

						// If the primitive's static meshes need to be updated before they can be drawn, update them now.
						CompactPrimitiveSceneInfo.PrimitiveSceneInfo->ConditionalUpdateStaticMeshes();

						// Add to the scene's list of primitive which are visible and that have lit decals.
						const UBOOL bHasLitDecals = CompactPrimitiveSceneInfo.Proxy->HasLitDecals(&View);
						if ( bHasLitDecals )
						{
							View.VisibleLitDecalPrimitives.AddItem( CompactPrimitiveSceneInfo.PrimitiveSceneInfo );
						}

						// Iterate over the lights affecting the primitive.
						for(const FLightPrimitiveInteraction* Interaction = CompactPrimitiveSceneInfo.PrimitiveSceneInfo->LightList;
							Interaction;
							Interaction = Interaction->GetNextLight()
							)
						{
							// The light doesn't need to be rendered if it only affects light-maps or if it is a skylight.
							const UBOOL bForceLightDynamic = ViewRelevance.bForceDirectionalLightsDynamic && Interaction->GetLight()->LightType == LightType_Directional;
							const UBOOL bIsSkyLight = !Interaction->IsLightMapped() && Interaction->GetLight()->LightType != LightType_Sky;
							const UBOOL bRenderLight = bForceLightDynamic || bIsSkyLight;

							if ( bRenderLight )
							{
								FVisibleLightInfo& VisibleLightInfo = View.VisibleLightInfos(Interaction->GetLightId());
								for(UINT DPGIndex = 0;DPGIndex < SDPG_MAX_SceneRender;DPGIndex++)
								{
									if(ViewRelevance.GetDPG(DPGIndex))
									{
										// indicate that the light is affecting some static or dynamic lit primitives
										VisibleLightInfo.DPGInfo[DPGIndex].bHasVisibleLitPrimitives = TRUE;

										if( ViewRelevance.bDynamicRelevance )
										{
											// Add dynamic primitives to the light's list of visible dynamic affected primitives.
											VisibleLightInfo.DPGInfo[DPGIndex].VisibleDynamicLitPrimitives.AddItem(CompactPrimitiveSceneInfo.PrimitiveSceneInfo);
										}
										if ( bHasLitDecals )
										{
											// Add to the light's list of The primitives which are visible, affected by this light and receiving lit decals.
											VisibleLightInfo.DPGInfo[DPGIndex].VisibleLitDecalPrimitives.AddItem(CompactPrimitiveSceneInfo.PrimitiveSceneInfo);
											CompactPrimitiveSceneInfo.Proxy->InitLitDecalFlags(DPGIndex);
										}
									}
								}
							}
						}
					}
				}
				else
				{
					NumOccludedPrimitives++;
				}
			}

			// Update the primitive's visibility state.
			View.PrimitiveVisibilityMap.AccessCorrespondingBit(PrimitiveIt) = bPrimitiveIsVisible;
		}
	}
	INC_DWORD_STAT_BY(STAT_OccludedPrimitives,NumOccludedPrimitives);
	INC_DWORD_STAT_BY(STAT_CulledPrimitives,NumCulledPrimitives);

	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{		
		FViewInfo& View = Views(ViewIndex);

		// sort the translucent primitives
		for( INT DPGIndex=0; DPGIndex < SDPG_MAX_SceneRender; DPGIndex++ )
		{
			View.TranslucentPrimSet[DPGIndex].SortPrimitives();
		}
	}

	// determine visibility of each light
	for(TSparseArray<FLightSceneInfoCompact>::TConstIterator LightIt(Scene->Lights);LightIt;++LightIt)
	{
		const FLightSceneInfoCompact& LightSceneInfoCompact = *LightIt;
		const FLightSceneInfo* LightSceneInfo = LightSceneInfoCompact.LightSceneInfo;

		// view frustum cull lights in each view
		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
		{		
			FViewInfo& View = Views(ViewIndex);
			FVisibleLightInfo& VisibleLightInfo = View.VisibleLightInfos(LightIt.GetIndex());

			// check if the light has any visible lit primitives 
			// or uses modulated shadows since they are always rendered
			if( LightSceneInfo->LightShadowMode == LightShadow_Modulate || 
				LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter ||
				VisibleLightInfo.HasVisibleLitPrimitives() )
			{
				// dir lights are always visible, and point/spot only if in the frustum
				if (LightSceneInfo->LightType == LightType_Point || LightSceneInfo->LightType == LightType_Spot)
				{
					if (View.ViewFrustum.IntersectSphere(LightSceneInfo->GetOrigin(), LightSceneInfo->GetRadius()))
					{
						View.VisibleLightInfos(LightSceneInfo->Id).bInViewFrustum = TRUE;
					}
				}
				else
				{
					View.VisibleLightInfos(LightSceneInfo->Id).bInViewFrustum = TRUE;
				}
			}
		}
	}

	if( (ViewFamily.ShowFlags & SHOW_DynamicShadows) && GSystemSettings.RenderThreadSettings.bAllowDynamicShadows )
	{
		// Setup dynamic shadows.
		InitDynamicShadows();
	}

	// Initialize the fog constants.
	InitFogConstants();
}

/** 
* @return text description for each DPG 
*/
const TCHAR* GetSceneDPGName( ESceneDepthPriorityGroup DPG )
{
	switch(DPG)
	{
	case SDPG_UnrealEdBackground:
		return TEXT("UnrealEd Background");
	case SDPG_World:
		return TEXT("World");
	case SDPG_Foreground:
		return TEXT("Foreground");
	case SDPG_UnrealEdForeground:
		return TEXT("UnrealEd Foreground");
	case SDPG_PostProcess:
		return TEXT("PostProcess");
	default:
		return TEXT("Unknown");
	};
}

/** 
* Renders the view family. 
*/
void FSceneRenderer::Render()
{
	// Allocate the maximum scene render target space for the current view family.
	GSceneRenderTargets.Allocate( ViewFamily.RenderTarget->GetSizeX(), ViewFamily.RenderTarget->GetSizeY() );

	// Find the visible primitives.
	InitViews();

	const UBOOL bIsWireframe = (ViewFamily.ShowFlags & SHOW_Wireframe) != 0;

	// Whether to clear the scene color buffer before rendering color for the first DPG. When using tiling, this 
	// gets cleared later automatically.
	UBOOL bRequiresClear = !GUseTilingCode && (ViewFamily.bClearScene || bIsWireframe);

	// Determines whether to resolve scene color once right before post processing, or at the end of each DPG.
	// Used as an optimization on PC.
	UBOOL bDeferPrePostProcessResolve = !CONSOLE;

	// Disable the optimization if any post process effects run before SDPG_PostProcess,
	// Since they might need to read from scene color at the end of a DPG.
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		FViewInfo& View = Views(ViewIndex);
		for( INT EffectIdx=0; EffectIdx < View.PostProcessSceneProxies.Num(); EffectIdx++ )
		{
			const FPostProcessSceneProxy* PPEffectProxy = &View.PostProcessSceneProxies(EffectIdx);
			if( PPEffectProxy
				&& PPEffectProxy->GetDepthPriorityGroup() != SDPG_PostProcess
				// Post process effects that affect lighting only are expected to not require a scene color resolve (ie by using alpha blending)
				&& !PPEffectProxy->GetAffectsLightingOnly())
			{
				bDeferPrePostProcessResolve = FALSE;
				break;
			}
		}
	}

	for(UINT DPGIndex = 0;DPGIndex < SDPG_MAX_SceneRender;DPGIndex++)
	{
		// WARNING: if any Xbox360 rendering uses SDPG_UnrealEdBackground, it will not show up with tiling enabled
		// unless you go out of your way to Resolve the scene color and Restore it at the beginning of the tiling pass.
		// SDPG_World and SDPG_Foreground work just fine, however.
		UBOOL bWorldDpg = (DPGIndex == SDPG_World);

		// Skip Editor-only DPGs for game rendering.
		if( GIsGame && (DPGIndex == SDPG_UnrealEdBackground || DPGIndex == SDPG_UnrealEdForeground) )
		{
			continue;
		}

		SCOPED_DRAW_EVENT(EventDPG)(DEC_SCENE_ITEMS,TEXT("DPG %s"),GetSceneDPGName((ESceneDepthPriorityGroup)DPGIndex));

		// force using occ queries for wireframe if rendering is parented or frozen in the first view
		check(Views.Num());
		UBOOL bIsOcclusionAllowed = (DPGIndex == SDPG_World) && !GIgnoreAllOcclusionQueries;
#if FINAL_RELEASE
		const UBOOL bIsViewFrozen = FALSE;
		const UBOOL bHasViewParent = FALSE;
#else
		const UBOOL bIsViewFrozen = Views(0).State && ((FSceneViewState*)Views(0).State)->bIsFrozen;
		const UBOOL bHasViewParent = Views(0).State && ((FSceneViewState*)Views(0).State)->HasViewParent();
#endif
		const UBOOL bIsOcclusionTesting = bIsOcclusionAllowed && (!bIsWireframe || bIsViewFrozen || bHasViewParent);

		if( GUseTilingCode && bWorldDpg )
		{
			RHIMSAAInitPrepass();
		}

		// Draw the scene pre-pass
		RenderPrePass(DPGIndex,bIsOcclusionTesting);

		// Render the velocities of movable objects for the motion blur effect.
		if( !GUseTilingCode && bWorldDpg 
			&& GSystemSettings.RenderThreadSettings.bAllowMotionBlur )
		{
			RenderVelocities(DPGIndex);
		}

		if( GUseTilingCode && bWorldDpg )
		{
			RHIMSAABeginRendering();
		}
		else
		{
			if ( CanBlendWithFPRenderTarget(GRHIShaderPlatform) || !bWorldDpg )
			{
				// Begin rendering to scene color
				GSceneRenderTargets.BeginRenderingSceneColor();
			}
			else
			{
				// Begin rendering to the HDR scene color scratch pad for the world DPG in SM2
				GSceneRenderTargets.BeginRenderingSceneColorScratch();
				// Force a clear of the scratch pad for this DPG in the editor for SM2
				// @todo - support the background DPG in the editor for SM2 by copying scene color to the scratch pad
				bRequiresClear |= GIsEditor;
			}
		}

		UBOOL bBasePassDirtiedColor = FALSE;

		// Clear scene color buffer if necessary.
		if( bRequiresClear )
		{
			SCOPED_DRAW_EVENT( EventClear )( DEC_SCENE_ITEMS, TEXT( "ClearView" ) );

			// Clear the entire viewport to make sure no post process filters in any data from an invalid region
			RHISetViewport( 0, 0, 0.0f, ViewFamily.RenderTarget->GetSizeX(), ViewFamily.RenderTarget->GetSizeY(), 1.0f );
			RHIClear( TRUE, FLinearColor::Black, FALSE, 0, FALSE, 0 );

			// Clear the viewports to their background color
			if( GIsEditor )
			{
				// Clear each viewport to its own background color
				for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
				{
					SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("ClearView%d"),ViewIndex);

					FViewInfo& View = Views(ViewIndex);

					// Set the device viewport for the view.
					RHISetViewport(View.RenderTargetX,View.RenderTargetY,0.0f,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY,1.0f);

					// Clear the scene color surface when rendering the first DPG.
					RHIClear(TRUE,View.BackgroundColor,FALSE,0,FALSE,0);
				}

				// Clear the depths to max depth so that depth bias blend materials always show up
				ClearSceneColorDepth();
			}
			// Only clear once.
			bRequiresClear = FALSE;
		}

		if ( ViewFamily.ShowFlags & SHOW_TextureDensity )
		{
			// Override the base pass with the texture density pass if the viewmode is enabled.
			bBasePassDirtiedColor |= RenderTextureDensities(DPGIndex);
		}
		else
		{
			// Draw the base pass pass for all visible primitives in this DPG.
			// First base pass is for the Begin/End tiling block
			bBasePassDirtiedColor |= RenderBasePass(DPGIndex,TRUE);
		}

		if ( bWorldDpg )
		{
			// Extract LDR scene color from the HDR scratch pad that the world DPG base pass was rendered to in SM2
			ExtractLDRSceneColor(DPGIndex);
		}

		if( GUseTilingCode && bWorldDpg )
		{
			RHISetBlendState( TStaticBlendState<>::GetRHI());
			RHIMSAAEndRendering(GSceneRenderTargets.GetSceneDepthTexture(), GSceneRenderTargets.GetSceneColorTexture());
		}
		else if (CanBlendWithFPRenderTarget(GRHIShaderPlatform))
		{
			// Finish rendering the base pass scene color for this DPG.
			// Always force a resolve for SDPG_World even if nothing was rendered as we may need to restore the scene color during lighting passes
			// In SM3, this resolve is needed so shadow passes can read scene depth, which is stored in scene color alpha.
			GSceneRenderTargets.FinishRenderingSceneColor(bBasePassDirtiedColor||bWorldDpg, FResolveParams(0, 0, FamilySizeX, FamilySizeY));
		}

		UBOOL bSceneColorDirty = FALSE;

		if( bWorldDpg )
		{
			if( GUseTilingCode )
			{
				// Need to set the render targets before we try resolving, so call in twice
				GSceneRenderTargets.BeginRenderingSceneColor(FALSE);
				RHIMSAARestoreDepth(GSceneRenderTargets.GetSceneDepthTexture());
				// render velocities for motion blur
				RenderVelocities(DPGIndex);
				// restore the scene color from texture
				GSceneRenderTargets.BeginRenderingSceneColor(TRUE);

				// render a second pass for base pass items which should not use MSAA predicated tiling
				// this will include anything which uses dynamic data that needs to allocate space on the command buffer
				// since that could easily cause the static buffer used for tiling to run out of space
				UBOOL bBasePassDirtiedColorUntiled = RenderBasePass(DPGIndex,FALSE);
				bBasePassDirtiedColor |= bBasePassDirtiedColorUntiled;
				bSceneColorDirty |= bBasePassDirtiedColorUntiled;

				if( bBasePassDirtiedColorUntiled )
				{
					// @note sz - this resolve not needed since light rendering will save/restore the scene color buffer 
					// if it needs to use the light attenuation buffer
					
					// resolve scene color if anything was rendered from the 2nd base pass
					//GSceneRenderTargets.FinishRenderingSceneColor(TRUE);
					
					// also resolve depth buffer
					GSceneRenderTargets.ResolveSceneDepthTexture();
				}				
			}
			else
			{
				// Scene depth values resolved to scene depth texture
				// only resolve depth values from world dpg
				GSceneRenderTargets.ResolveSceneDepthTexture();
			}
		}

		if ( bIsOcclusionTesting )
		{
			// Issue occlusion tests if they were not already done before the base pass
			ConditionalBeginOcclusionTests();
		}
		
		if(ViewFamily.ShowFlags & SHOW_Lighting)
		{
			// Render the scene lighting.
			bSceneColorDirty |= RenderLights(DPGIndex);

			if( !(ViewFamily.ShowFlags & SHOW_ShaderComplexity) 
			&& ViewFamily.ShowFlags & SHOW_DynamicShadows
			&& GSystemSettings.RenderThreadSettings.bAllowDynamicShadows )
			{
				// Render the modulated shadows.
				bSceneColorDirty |= RenderModulatedShadows(DPGIndex);
			}

			// Render post process effects that affect lighting only
			bSceneColorDirty |= RenderPostProcessEffects(DPGIndex, TRUE);
		}

		// If any opaque elements were drawn, render pre-fog decals for opaque receivers.
		if( (bBasePassDirtiedColor || bSceneColorDirty) && 
			(ViewFamily.ShowFlags & SHOW_Decals) )
		{
			GSceneRenderTargets.BeginRenderingSceneColor(FALSE);
			const UBOOL bDecalsRendered = RenderDecals( DPGIndex, FALSE, TRUE );
			GSceneRenderTargets.FinishRenderingSceneColor(FALSE);

			bSceneColorDirty |= bDecalsRendered;
		}

		if(ViewFamily.ShowFlags & SHOW_Fog)
		{
			// Render the scene fog.
			bSceneColorDirty |= RenderFog(DPGIndex);
		}

		if( ViewFamily.ShowFlags & SHOW_UnlitTranslucency )
		{
			// Distortion pass
			bSceneColorDirty |= RenderDistortion(DPGIndex);
		}

		// Only resolve here if scene color is dirty and we don't need to resolve at the end of each DPG
		if(bSceneColorDirty && !bDeferPrePostProcessResolve)
		{
			// Save the color buffer if any uncommitted changes have occurred
			GSceneRenderTargets.ResolveSceneColor(FResolveParams(0, 0, FamilySizeX, FamilySizeY));
			bSceneColorDirty = FALSE;
		}

		if( ViewFamily.ShowFlags & SHOW_UnlitTranslucency )
		{
			SCOPE_CYCLE_COUNTER(STAT_TranslucencyDrawTime);
			// Translucent pass.
			const UBOOL bTranslucencyDirtiedColor = RenderTranslucency( DPGIndex );

			// If any translucent elements were drawn, render post-fog decals for translucent receivers.
			if( bTranslucencyDirtiedColor )
			{
				if (ViewFamily.ShowFlags & SHOW_Decals)
				{
					RenderDecals( DPGIndex, TRUE, FALSE );	
				}

				// Only need to resolve if a PP effect might need to read from scene color at the end of the DPG.
				if ( !bDeferPrePostProcessResolve )
				{
					// Finish rendering scene color after rendering translucency for this DPG.
					GSceneRenderTargets.FinishRenderingSceneColor( TRUE, FResolveParams(0, 0, FamilySizeX, FamilySizeY) );
				}
			}
		}

		// post process effects pass for scene DPGs
		RenderPostProcessEffects(DPGIndex);
	}

	// If all post process effects are in SDPG_PostProcess, then only one resolve is necessary after the scene is rendered.
	if( bDeferPrePostProcessResolve )
	{
		GSceneRenderTargets.ResolveSceneColor(FResolveParams(0, 0, FamilySizeX, FamilySizeY));
	}

	// post process effects pass for post process DPGs
	RenderPostProcessEffects(SDPG_PostProcess);

	// Finish rendering for each view.
	{
		SCOPED_DRAW_EVENT(EventFinish)(DEC_SCENE_ITEMS,TEXT("FinishRendering"));
		
		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
		{	
			SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);

			FinishRenderViewTarget(&Views(ViewIndex));
		}
	}

#if !FINAL_RELEASE
	// display a message saying we're frozen
	{
		SCOPED_DRAW_EVENT(EventFrozenText)(DEC_SCENE_ITEMS,TEXT("FrozenText"));

		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
		{	
			SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);

			FSceneViewState* ViewState = (FSceneViewState*)Views(ViewIndex).State;
			if (ViewState && (ViewState->HasViewParent()
				|| ViewState->bIsFrozen
				))
			{
				// this is a helper class for FCanvas to be able to get screen size
				class FRenderTargetFreeze : public FRenderTarget
				{
				public:
					UINT SizeX, SizeY;
					FRenderTargetFreeze(UINT InSizeX, UINT InSizeY)
						: SizeX(InSizeX), SizeY(InSizeY)
					{}
					UINT GetSizeX() const
					{
						return SizeX;
					};
					UINT GetSizeY() const
					{
						return SizeY;
					};
				} TempRenderTarget(Views(ViewIndex).RenderTargetSizeX, Views(ViewIndex).RenderTargetSizeY);

				// create a temporary FCanvas object with the temp render target
				// so it can get the screen size
				FCanvas Canvas(&TempRenderTarget, NULL);
				const FString StateText =
					ViewState->bIsFrozen ?
					Localize(TEXT("ViewportStatus"),TEXT("RenderingFrozenE"),TEXT("Engine"))
					:
				Localize(TEXT("ViewportStatus"),TEXT("OcclusionChild"),TEXT("Engine"));
				DrawShadowedString(&Canvas, 10, 130, *StateText, GEngine->GetSmallFont(), FLinearColor(0.8,1.0,0.2,1.0));
			}
		}
	}
#endif //!FINAL_RELEASE

	// Save the actor and primitive visibility states for the game thread.
	SaveVisibilityState();

	// Save the post-occlusion visibility stats for the frame and freezing info
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		const FViewInfo& View = Views(ViewIndex);
		INC_DWORD_STAT_BY(STAT_VisibleStaticMeshElements,View.NumVisibleStaticMeshElements);
		INC_DWORD_STAT_BY(STAT_VisibleDynamicPrimitives,View.NumVisibleDynamicPrimitives);

#if !FINAL_RELEASE
		// update freezing info
		FSceneViewState* ViewState = (FSceneViewState*)View.State;
		if (ViewState)
		{
			// if we're finished freezing, now we are frozen
			if (ViewState->bIsFreezing)
			{
				ViewState->bIsFreezing = FALSE;
				ViewState->bIsFrozen = TRUE;
			}

			// handle freeze toggle request
			if (bHasRequestedToggleFreeze)
			{
				// do we want to start freezing?
				if (!ViewState->bIsFrozen)
				{
					ViewState->bIsFrozen = FALSE;
					ViewState->bIsFreezing = TRUE;
					ViewState->FrozenPrimitives.Empty();
				}
				// or stop?
				else
				{
					ViewState->bIsFrozen = FALSE;
					ViewState->bIsFreezing = FALSE;
					ViewState->FrozenPrimitives.Empty();
				}
			}
		}
#endif
	}

	// clear the motion blur information for the scene
	if (ViewFamily.Scene)
	{
		ViewFamily.Scene->ClearMotionBlurInfo();
	}

#if !FINAL_RELEASE
	// clear the commands
	bHasRequestedToggleFreeze = FALSE;
#endif
}

/** Renders only the final post processing for the view */
void FSceneRenderer::RenderPostProcessOnly() 
{
	// post process effects passes
	for(UINT DPGIndex = 0;DPGIndex < SDPG_MAX_SceneRender;DPGIndex++)
	{
		RenderPostProcessEffects(DPGIndex);
	}	
	RenderPostProcessEffects(SDPG_PostProcess);

	// Finish rendering for each view.
	{
		SCOPED_DRAW_EVENT(EventFinish)(DEC_SCENE_ITEMS,TEXT("FinishRendering"));
		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)		
		{	
			SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);
			FinishRenderViewTarget(&Views(ViewIndex));
		}
	}
}

/** Renders the scene's prepass and occlusion queries */
UBOOL FSceneRenderer::RenderPrePass(UINT DPGIndex,UBOOL bIsOcclusionTesting)
{
	SCOPED_DRAW_EVENT(EventPrePass)(DEC_SCENE_ITEMS,TEXT("PrePass"));

	UBOOL bWorldDpg = (DPGIndex == SDPG_World);
	UBOOL bDirty=0;

	if( !GUseTilingCode || !bWorldDpg )
	{
		GSceneRenderTargets.BeginRenderingPrePass();
	}
 
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);

		FViewInfo& View = Views(ViewIndex);

		RHISetViewParameters(  &View, View.ViewProjectionMatrix, View.ViewOrigin );

		//@GEMINI_TODO: the Editor currently relies on the prepass clearing the depth.
		if( GIsEditor || bIsOcclusionTesting || (DPGIndex == SDPG_World) || (DPGIndex == SDPG_Foreground) )
		{
			// Clear the depth buffer as required
			RHIClear(FALSE,FLinearColor::Black,TRUE,1.0f,TRUE,0);
		}

		// Opaque blending, depth tests and writes.
		RHISetBlendState(TStaticBlendState<>::GetRHI());
		RHISetDepthState(TStaticDepthState<TRUE,CF_LessEqual>::GetRHI());

		// Draw a depth pass to avoid overdraw in the other passes.
		if(bIsOcclusionTesting && bUseDepthOnlyPass)
		{
			// Write the depths of primitives which were unoccluded the previous frame.
			{
				SCOPE_CYCLE_COUNTER(STAT_DepthDrawTime);

				// Build a map from static mesh ID to whether it should be used as an occluder.
				// This TConstSubsetIterator only iterates over the static-meshes which have their bit set in the static-mesh visibility map.
				for(TSparseArray<FStaticMesh*>::TConstSubsetIterator StaticMeshIt(Scene->StaticMeshes,View.StaticMeshVisibilityMap);
					StaticMeshIt;
					++StaticMeshIt
					)
				{
					const FStaticMesh* StaticMesh = *StaticMeshIt;
					if(StaticMesh->PrimitiveSceneInfo->bUseAsOccluder)
					{
						View.StaticMeshOccluderMap.AccessCorrespondingBit(StaticMeshIt) = TRUE;
					}
				}
			
				// Draw foreground occluders in the world DPG to maximize ZCull efficiency during the world BasePass
				if (bWorldDpg)
				{
					// Set the device viewport for the view.  Set the z range so that the foreground primitives will be in front of everything in the world.
					RHISetViewport(View.RenderTargetX,View.RenderTargetY,0.0f,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY,0.0001f);
					if( GUseTilingCode )
					{
						RHIMSAAFixViewport();
					}

					SCOPED_DRAW_EVENT(EventForegroundInWorldPrePass)(DEC_SCENE_ITEMS,TEXT("ForegroundOccluders"));
					bDirty |= RenderDPGPrePass(SDPG_Foreground, View);
				}

				// Set the device viewport for the view.
				RHISetViewport(View.RenderTargetX,View.RenderTargetY,0.0f,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY,1.0f);
				if( GUseTilingCode && bWorldDpg )
				{
					RHIMSAAFixViewport();
				}
				// Draw this DPG's occluders
				bDirty |= RenderDPGPrePass(DPGIndex, View);
			}

			// Perform occlusion queries for the world DPG.
			{
				SCOPED_DRAW_EVENT(EventBeginOcclude)(DEC_SCENE_ITEMS,TEXT("BeginOcclusionTests"));
				BeginOcclusionTests(View);
			}
		}
	}
	if( !GUseTilingCode || !bWorldDpg )
	{
		GSceneRenderTargets.FinishRenderingPrePass();
	}

	return bDirty;
}

/**
 * Renders the prepass for the given DPG and View.
 */
UBOOL FSceneRenderer::RenderDPGPrePass(UINT DPGIndex, FViewInfo& View)
{
	UBOOL bDirty = FALSE;
	// Draw the static occluder primitives using a depth drawing policy.
	{
		// Draw opaque occluders which support a separate position-only vertex buffer to minimize vertex fetch bandwidth,
		// which is often the bottleneck during the depth only pass.
		SCOPED_DRAW_EVENT(EventPosOnly)(DEC_SCENE_ITEMS,TEXT("PosOnly Opaque"));
		bDirty |= Scene->DPGs[DPGIndex].PositionOnlyDepthDrawList.DrawVisible(View,View.StaticMeshOccluderMap);
	}
	{
		// Draw opaque occluders, using double speed z where supported
		SCOPED_DRAW_EVENT(EventOpaque)(DEC_SCENE_ITEMS,TEXT("Opaque"));
		bDirty |= Scene->DPGs[DPGIndex].DepthDrawList.DrawVisible(View,View.StaticMeshOccluderMap);
	}
	{
		// Draw masked occluders
		SCOPED_DRAW_EVENT(EventMasked)(DEC_SCENE_ITEMS,TEXT("Masked"));
		bDirty |= Scene->DPGs[DPGIndex].MaskedDepthDrawList.DrawVisible(View,View.StaticMeshOccluderMap);
	}

	// Draw the dynamic occluder primitives using a depth drawing policy.
	TDynamicPrimitiveDrawer<FDepthDrawingPolicyFactory> Drawer(&View,DPGIndex,FDepthDrawingPolicyFactory::ContextType(),TRUE);
	{
		SCOPED_DRAW_EVENT(EventDynamic)(DEC_SCENE_ITEMS,TEXT("Dynamic"));
		for(INT PrimitiveIndex = 0;PrimitiveIndex < View.VisibleDynamicPrimitives.Num();PrimitiveIndex++)
		{
			const FPrimitiveSceneInfo* PrimitiveSceneInfo = View.VisibleDynamicPrimitives(PrimitiveIndex);
			const FPrimitiveViewRelevance& PrimitiveViewRelevance = View.PrimitiveViewRelevanceMap(PrimitiveSceneInfo->Id);

			// Don't draw dynamic primitives with depth-only if we're going to render their velocities anyway.
			if(	!FVelocityDrawingPolicy::HasVelocity(View, PrimitiveSceneInfo) &&
				PrimitiveViewRelevance.GetDPG(DPGIndex) && 
				PrimitiveSceneInfo->bUseAsOccluder &&
				// only draw opaque primitives if wireframe is disabled
				(PrimitiveViewRelevance.bOpaqueRelevance || ViewFamily.ShowFlags & SHOW_Wireframe)
				)
			{
				Drawer.SetPrimitive(PrimitiveSceneInfo);
				PrimitiveSceneInfo->Proxy->DrawDynamicElements(
					&Drawer,
					&View,
					DPGIndex
					);
			}
		}
	}
	bDirty |= Drawer.IsDirty();
	return bDirty;
}

/**
 * Renders the scene's base pass 
 *
 * @param DPGIndex - current depth priority group index
 * @param bIsTiledRendering - TRUE if currently within a Begin/End tiled rendering block
 * @return TRUE if anything was rendered
 */
UBOOL FSceneRenderer::RenderBasePass(UINT DPGIndex, UBOOL bIsTiledRendering)
{
	SCOPED_DRAW_EVENT(EventBasePass)(DEC_SCENE_ITEMS,TEXT("BasePass"));

	UBOOL bWorldDpg = (DPGIndex == SDPG_World);
	UBOOL bDirty=0;

	// only allow rendering of mesh elements with dynamic data if not rendering in a Begin/End tiling block (only applies to world dpg and if tiling is enabled)
	UBOOL bRenderDynamicData = !bIsTiledRendering || !bWorldDpg || !GUseTilingCode;
	// only allow rendering of mesh elements with static data if within the Begin/End tiling block (only applies to world dpg and if tiling is enabled)
	UBOOL bRenderStaticData = bIsTiledRendering || !bWorldDpg || !GUseTilingCode;

	// Opaque blending, depth tests and writes.
	RHISetBlendState(TStaticBlendState<>::GetRHI());
	RHISetDepthState(TStaticDepthState<TRUE,CF_LessEqual>::GetRHI());

	if (!CanBlendWithFPRenderTarget(GRHIShaderPlatform) && !bWorldDpg)
	{
		// Only allow alpha writes during the World DPG in SM2, since they will overwrite the luminance scale in other DPG's
		RHISetColorWriteMask(CW_RED|CW_GREEN|CW_BLUE);
	}

	// Draw the scene's emissive and light-map color.
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);
		SCOPE_CYCLE_COUNTER(STAT_BasePassDrawTime);

		FViewInfo& View = Views(ViewIndex);

		// Set the device viewport for the view.
		RHISetViewport(View.RenderTargetX,View.RenderTargetY,0.0f,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY,1.0f);
		RHISetViewParameters(  &View, View.ViewProjectionMatrix, View.ViewOrigin );

		if( bIsTiledRendering && GUseTilingCode && bWorldDpg )
		{
			RHIMSAAFixViewport();
		}

		if( bRenderStaticData )
		{
			SCOPED_DRAW_EVENT(EventStatic)(DEC_SCENE_ITEMS,TEXT("Static"));

			// Draw the scene's base pass draw lists.
			bDirty |= Scene->DPGs[DPGIndex].BasePassNoLightMapDrawList.DrawVisible(View,View.StaticMeshVisibilityMap);
			bDirty |= Scene->DPGs[DPGIndex].BasePassDirectionalVertexLightMapDrawList.DrawVisible(View,View.StaticMeshVisibilityMap);
			bDirty |= Scene->DPGs[DPGIndex].BasePassSimpleVertexLightMapDrawList.DrawVisible(View,View.StaticMeshVisibilityMap);
			bDirty |= Scene->DPGs[DPGIndex].BasePassDirectionalLightMapTextureDrawList.DrawVisible(View,View.StaticMeshVisibilityMap);
			bDirty |= Scene->DPGs[DPGIndex].BasePassSimpleLightMapTextureDrawList.DrawVisible(View,View.StaticMeshVisibilityMap);
		}

		// Draw the dynamic non-occluded primitives using a base pass drawing policy.
		TDynamicPrimitiveDrawer<FBasePassOpaqueDrawingPolicyFactory> Drawer(&View,DPGIndex,FBasePassOpaqueDrawingPolicyFactory::ContextType(),TRUE);
		{
			SCOPED_DRAW_EVENT(EventDynamic)(DEC_SCENE_ITEMS,TEXT("Dynamic"));
			for(INT PrimitiveIndex = 0;PrimitiveIndex < View.VisibleDynamicPrimitives.Num();PrimitiveIndex++)
			{
				const FPrimitiveSceneInfo* PrimitiveSceneInfo = View.VisibleDynamicPrimitives(PrimitiveIndex);
				const FPrimitiveViewRelevance& PrimitiveViewRelevance = View.PrimitiveViewRelevanceMap(PrimitiveSceneInfo->Id);

				const UBOOL bVisible = View.PrimitiveVisibilityMap(PrimitiveSceneInfo->Id);
				const UBOOL bRelevantDPG = PrimitiveViewRelevance.GetDPG(DPGIndex) != 0;

				// Only draw the primitive if it's visible and relevant in the current DPG
				if( bVisible && bRelevantDPG && 
					// only draw opaque and masked primitives if wireframe is disabled
					(PrimitiveViewRelevance.bOpaqueRelevance || ViewFamily.ShowFlags & SHOW_Wireframe)
					// only draw static prims or dynamic prims based on tiled block (see above)
					&& (bRenderStaticData || bRenderDynamicData && PrimitiveViewRelevance.bUsesDynamicMeshElementData) )
				{
					DWORD Flags = bRenderStaticData ? 0 : FPrimitiveSceneProxy::DontAllowStaticMeshElementData;
					Flags |= bRenderDynamicData ? 0 : FPrimitiveSceneProxy::DontAllowDynamicMeshElementData;

					Drawer.SetPrimitive(PrimitiveSceneInfo);
					PrimitiveSceneInfo->Proxy->DrawDynamicElements(
						&Drawer,
						&View,
						DPGIndex,
						Flags					
						);
				}
			}
		}

		// only render decals after both the static and dynamic pass have rendered. Assumes that dynamic pass comes after static pass
		if( bRenderDynamicData )
		{
			SCOPED_DRAW_EVENT(EventLitDecals)(DEC_SCENE_ITEMS,TEXT("LitDecals"));
			// Draw decals for non-occluded primitives using a base pass drawing policy.
			for(INT PrimitiveIndex = 0;PrimitiveIndex < View.VisibleLitDecalPrimitives.Num();PrimitiveIndex++)
			{
				const FPrimitiveSceneInfo* PrimitiveSceneInfo = View.VisibleLitDecalPrimitives(PrimitiveIndex);
				const FPrimitiveViewRelevance& PrimitiveViewRelevance = View.PrimitiveViewRelevanceMap(PrimitiveSceneInfo->Id);

				const UBOOL bVisible = View.PrimitiveVisibilityMap(PrimitiveSceneInfo->Id);
				const UBOOL bRelevantDPG = PrimitiveViewRelevance.GetDPG(DPGIndex) != 0;

				// Only draw decals if the primitive is visible and relevant in the current DPG.
				if(bVisible && bRelevantDPG)
				{
					Drawer.SetPrimitive(PrimitiveSceneInfo);
					PrimitiveSceneInfo->Proxy->DrawLitDecalElements(
						&Drawer,
						&View,
						DPGIndex,
						FALSE
						);
				}
			}
		}		

		bDirty |= Drawer.IsDirty(); 

		if( bRenderDynamicData )
		{
			// Draw the base pass for the view's batched mesh elements.
			bDirty |= DrawViewElements<FBasePassOpaqueDrawingPolicyFactory>(View,FBasePassOpaqueDrawingPolicyFactory::ContextType(),DPGIndex,TRUE);

			// Draw the view's batched simple elements(lines, sprites, etc).
			bDirty |= View.BatchedViewElements[DPGIndex].Draw(View.ViewProjectionMatrix,appTrunc(View.SizeX),appTrunc(View.SizeY),FALSE);
		}

#if 0 // XBOX
		if( DPGIndex == SDPG_World &&
			bIsTiledRendering )
		{
			// Hack to render foreground shadows onto the world when using modulated shadows.
			// We're rendering a depth-only pass for dynamic foreground prims. Then, during the shadow projection
			// pass, we have both world and resolved foreground depth values so that shadows will be projected on the
			// foreground prims as well as the world.

			SCOPED_DRAW_EVENT(EventForegroundHack)(DEC_SCENE_ITEMS,TEXT("Foreground Depths"));

			RHISetColorWriteEnable(FALSE);

			bDirty |= Scene->DPGs[SDPG_Foreground].BasePassNoLightMapDrawList.DrawVisible(&View,View.StaticMeshVisibilityMap);

			// using FBasePassDrawingPolicy here instead of FDepthOnlyDrawingPolicy since masked materials are not handled by the depth only policy
			TDynamicPrimitiveDrawer<FBasePassOpaqueDrawingPolicyFactory> ForegroundDrawer(&View,SDPG_Foreground,FBasePassOpaqueDrawingPolicyFactory::ContextType(),TRUE);
			for(INT PrimitiveIndex = 0;PrimitiveIndex < View.VisibleDynamicPrimitives.Num();PrimitiveIndex++)
			{
				const FPrimitiveSceneInfo* PrimitiveSceneInfo = View.VisibleDynamicPrimitives(PrimitiveIndex);
				const FPrimitiveViewRelevance& PrimitiveViewRelevance = View.PrimitiveViewRelevanceMap(PrimitiveSceneInfo->Id);
				const UBOOL bVisible = View.PrimitiveVisibilityMap(PrimitiveSceneInfo->Id);

				if(	bVisible && 
					PrimitiveViewRelevance.GetDPG(SDPG_Foreground) )
				{
					ForegroundDrawer.SetPrimitive(PrimitiveSceneInfo);
					PrimitiveSceneInfo->Proxy->DrawDynamicElements(
						&ForegroundDrawer,
						&View,
						SDPG_Foreground
						);
				}
			}

			RHISetColorWriteEnable(TRUE);

			bDirty |= ForegroundDrawer.IsDirty();
		}
#endif

	}

	// restore color write mask
	RHISetColorWriteMask(CW_RED|CW_GREEN|CW_BLUE|CW_ALPHA);

	return bDirty;
}

/** 
* Issues occlusion tests if a depth only pass was not rendered.
*/
void FSceneRenderer::ConditionalBeginOcclusionTests()
{
	// Only issue occlusion queries here if we didn't after the depth only pass
	if ( !bUseDepthOnlyPass )
	{
		// Perform occlusion queries for each view
		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
		{
			SCOPED_DRAW_EVENT(EventBeginOcclude)(DEC_SCENE_ITEMS,TEXT("BeginOcclusionTests"));
			FViewInfo& View = Views(ViewIndex);

			RHISetViewParameters( &View, View.ViewProjectionMatrix, View.ViewOrigin );

			RHISetViewport(View.RenderTargetX,View.RenderTargetY,0.0f,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY,1.0f);

			BeginOcclusionTests(View);
		}
	}
}

/** 
* Renders the post process effects for a view. 
* @param DPGIndex - current depth priority group (DPG)
*/
UBOOL FSceneRenderer::RenderPostProcessEffects(UINT DPGIndex, UBOOL bAffectLightingOnly)
{
	SCOPED_DRAW_EVENT(EventPP)(DEC_SCENE_ITEMS,TEXT("PostProcessEffects_WithLighting%u"), bAffectLightingOnly);

	UBOOL bSetAllocations = FALSE;
	UBOOL bSceneColorDirty = FALSE;
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);

		FViewInfo& View = Views(ViewIndex);
		RHISetViewParameters( &View, View.ViewProjectionMatrix, View.ViewOrigin );

		// render any custom post process effects
		for( INT EffectIdx=0; EffectIdx < View.PostProcessSceneProxies.Num(); EffectIdx++ )
		{
			FPostProcessSceneProxy* PPEffectProxy = &View.PostProcessSceneProxies(EffectIdx);
			if( PPEffectProxy
				&& PPEffectProxy->GetDepthPriorityGroup() == DPGIndex 
				&& PPEffectProxy->GetAffectsLightingOnly() == bAffectLightingOnly)
			{
				if (!bSetAllocations)
				{
					// allocate more GPRs for pixel shaders
					RHISetShaderRegisterAllocation(32, 96);
					bSetAllocations = TRUE;
				}

				// render the effect
				bSceneColorDirty |= PPEffectProxy->Render( DPGIndex,View,CanvasTransform);
			}
		}
	}

	if (bSetAllocations)
	{
		// restore default GPR allocation
		RHISetShaderRegisterAllocation(64, 64);
	}
	return bSceneColorDirty;
}

/**
* Clears the scene color depth (stored in alpha channel) to max depth
* This is needed for depth bias blend materials to show up correctly
*/
void FSceneRenderer::ClearSceneColorDepth()
{
	//@todo: setup scene color depth for platforms that don't support floating point blending, and therefore color write mask.
	if (CanBlendWithFPRenderTarget(GRHIShaderPlatform))
	{
		SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("Clear Depth"));

		const FLinearColor ClearDepthColor(0,0,0,65530);
		
		FBatchedElements BatchedElements;
		INT V00 = BatchedElements.AddVertex(FVector4(-1,-1,0,1),FVector2D(0,0),ClearDepthColor,FHitProxyId());
		INT V10 = BatchedElements.AddVertex(FVector4(1,-1,0,1),FVector2D(1,0),ClearDepthColor,FHitProxyId());
		INT V01 = BatchedElements.AddVertex(FVector4(-1,1,0,1),FVector2D(0,1),ClearDepthColor,FHitProxyId());
		INT V11 = BatchedElements.AddVertex(FVector4(1,1,0,1),FVector2D(1,1),ClearDepthColor,FHitProxyId());

		// No alpha blending, no depth tests or writes, no backface culling.
		RHISetBlendState(TStaticBlendState<>::GetRHI());
		RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
		RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());
		RHISetColorWriteMask(CW_ALPHA);

		// Draw a quad using the generated vertices.
		BatchedElements.AddTriangle(V00,V10,V11,GWhiteTexture,BLEND_Opaque);
		BatchedElements.AddTriangle(V00,V11,V01,GWhiteTexture,BLEND_Opaque);
		BatchedElements.Draw(
			FMatrix::Identity,
			ViewFamily.RenderTarget->GetSizeX(),
			ViewFamily.RenderTarget->GetSizeY(),
			FALSE
			);

		RHISetColorWriteMask(CW_RGBA);
	}
}


/** 
* Renders the scene to capture target textures 
*/
void FSceneRenderer::RenderSceneCaptures()
{
	SCOPED_DRAW_EVENT(Event)(DEC_SCENE_ITEMS,TEXT("Scene Captures"));

	// disable tiling for rendering captures
	TGuardValue<UBOOL> GuardUseTilingCode(GUseTilingCode, FALSE);

	for( TSparseArray<FCaptureSceneInfo*>::TConstIterator CaptureIt(Scene->SceneCaptures); CaptureIt; ++CaptureIt )
	{
		SCOPE_CYCLE_COUNTER(STAT_SceneCaptureRenderingTime);
		FCaptureSceneInfo* CaptureInfo = *CaptureIt;
        CaptureInfo->CaptureScene(this);
	}
}

/** Updates the game-thread actor and primitive visibility states. */
void FSceneRenderer::SaveVisibilityState()
{
	class FActorVisibilitySet : public FActorVisibilityHistoryInterface
	{
	public:

		/**
		 * Adds an actor to the visibility set.  Ensures that duplicates are not added.
		 * @param VisibleActor - The actor which is visible.
		 */
		void AddActor(const AActor* VisibleActor)
		{
			if(!VisibleActors.Find(VisibleActor))
			{
				VisibleActors.Set(VisibleActor,TRUE);
			}
		}

		// FActorVisibilityHistoryInterface
		virtual UBOOL GetActorVisibility(const AActor* TestActor) const
		{
			return VisibleActors.Find(TestActor) != NULL;
		}

	private:

		// The set of visible actors.
		TMap<const AActor*,UBOOL> VisibleActors;
	};

	// Update LastRenderTime for the primitives which were visible.
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		const FViewInfo& View = Views(ViewIndex);

		// Allocate an actor visibility set for the actor.
		FActorVisibilitySet* ActorVisibilitySet = new FActorVisibilitySet;

		// check if we are freezing the frame
		FSceneViewState* ViewState = (FSceneViewState*)View.State;
		const UBOOL bIsParent = ViewState && ViewState->IsViewParent();
		if ( bIsParent )
		{
			ViewState->ParentPrimitives.Empty();
		}
#if !FINAL_RELEASE
		const UBOOL bIsFreezing = ViewState && ViewState->bIsFreezing;
#endif

		// Iterate over the visible primitives.
		for(TSparseArray<FPrimitiveSceneInfoCompact>::TConstSubsetIterator PrimitiveIt(Scene->Primitives,View.PrimitiveVisibilityMap);
			PrimitiveIt;
			++PrimitiveIt
			)
		{
			FPrimitiveSceneInfo* PrimitiveSceneInfo = PrimitiveIt->PrimitiveSceneInfo;

			// If the primitive's last render time is older than last frame, consider it newly visible and update its visibility change time
			if (PrimitiveSceneInfo->LastRenderTime < ViewFamily.CurrentWorldTime - ViewFamily.DeltaWorldTime - DELTA)
			{
				PrimitiveSceneInfo->LastVisibilityChangeTime = ViewFamily.CurrentWorldTime;
			}
			PrimitiveSceneInfo->LastRenderTime = ViewFamily.CurrentWorldTime;

			// When using latent occlusion culling, this check will indicate the primitive is occluded unless it has been unoccluded the past two frames.
			// This ignores the first frame a primitive becomes visible without occlusion information and waits until the occlusion query results are available
			// the next frame before signaling to the game systems that the primitive is visible.
			const UBOOL bWasOccluded = ViewState && ViewState->WasPrimitivePreviouslyOccluded(PrimitiveIt->Component,ViewFamily.CurrentRealTime);
			if(!bWasOccluded)
			{
				PrimitiveIt->Component->LastRenderTime = ViewFamily.CurrentWorldTime;
				if(PrimitiveSceneInfo->Owner)
				{
					ActorVisibilitySet->AddActor(PrimitiveSceneInfo->Owner);
					PrimitiveSceneInfo->Owner->LastRenderTime = ViewFamily.CurrentWorldTime;
				}
				if(PrimitiveSceneInfo->LightEnvironment)
				{
					PrimitiveSceneInfo->LightEnvironment->LastRenderTime = ViewFamily.CurrentWorldTime;
				}
				// Store the primitive for parent occlusion rendering.
				if ( bIsParent )
				{
					ViewState->ParentPrimitives.Add(PrimitiveIt->Component);
				}
			}
#if !FINAL_RELEASE
			// if we are freezing the scene, then remember the primitive was rendered
			if (bIsFreezing)
			{
				ViewState->FrozenPrimitives.Add(PrimitiveIt->Component);
			}
#endif
		}
		
		// Update the view's actor visibility history with the new visibility set.
		if(View.ActorVisibilityHistory)
		{
			View.ActorVisibilityHistory->SetStates(ActorVisibilitySet);
		}
		else
		{
			delete ActorVisibilitySet;
		}
	}
}

/** 
* Global state shared by all FSceneRender instances 
* @return global state
*/
FGlobalSceneRenderState* FSceneRenderer::GetGlobalSceneRenderState()
{
	static FGlobalSceneRenderState GlobalSceneRenderState;
	return &GlobalSceneRenderState;
}


/*-----------------------------------------------------------------------------
BeginRenderingViewFamily
-----------------------------------------------------------------------------*/

/**
 * Helper function performing actual work in render thread.
 *
 * @param SceneRenderer	Scene renderer to use for rendering.
 */
static void RenderViewFamily_RenderThread( FSceneRenderer* SceneRenderer )
{
	{
		SCOPE_CYCLE_COUNTER(STAT_TotalSceneRenderingTime);

		// keep track of global frame number
		SceneRenderer->GetGlobalSceneRenderState()->FrameNumber++;

		if(SceneRenderer->ViewFamily.ShowFlags & SHOW_HitProxies)
		{
			// Render the scene's hit proxies.
			SceneRenderer->RenderHitProxies();
		}
		else
		{
			if(SceneRenderer->ViewFamily.ShowFlags & SHOW_SceneCaptureUpdates)
			{
				// Render the scene for each capture
				SceneRenderer->RenderSceneCaptures();
			}

			// Render the scene.
			SceneRenderer->Render();
		}

		// Delete the scene renderer.
		delete SceneRenderer;
	}

	INC_DWORD_STAT_BY(STAT_DrawEvents,FDrawEvent::Counter);
	STAT(FDrawEvent::Counter=0);

#if STATS && CONSOLE
	/** Update STATS with the total GPU time taken to render the last frame. */
	SET_CYCLE_COUNTER(STAT_TotalGPUFrameTime, RHIGetGPUFrameCycles(), 1);
#endif
}

void BeginRenderingViewFamily(FCanvas* Canvas,const FSceneViewFamily* ViewFamily)
{
	// Enforce the editor only show flags restrictions.
	check(GIsEditor || !(ViewFamily->ShowFlags & SHOW_EditorOnly_Mask));

	// Flush the canvas first.
	Canvas->Flush();

	if( ViewFamily->Scene )
	{
		// Set the world's "needs full lighting rebuild" flag if the scene has any uncached static lighting interactions.
		FScene* const Scene = (FScene*)ViewFamily->Scene->GetRenderScene();
		UWorld* const World = Scene->GetWorld();
		if(World && Scene->NumUncachedStaticLightingInteractions)
		{
			World->GetWorldInfo()->SetMapNeedsLightingFullyRebuilt(TRUE);
		}

#if GEMINI_TODO
		// We need to pass the scene's hit proxies through to the hit proxy consumer!
		// Otherwise its possible the hit proxy consumer will cache a hit proxy ID it doesn't have a reference for.
		// Note that the effects of not doing this correctly are minor: clicking on a primitive that moved without invalidating the viewport's
		// cached hit proxies won't work.  Is this worth the pain?
#endif

		// Construct the scene renderer.  This copies the view family attributes into its own structures.
		FSceneRenderer* SceneRenderer = ::new FSceneRenderer(ViewFamily,Canvas->GetHitProxyConsumer(),Canvas->GetFullTransform());

		ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
			FDrawSceneCommand,
			FSceneRenderer*,SceneRenderer,SceneRenderer,
		{
			RenderViewFamily_RenderThread(SceneRenderer);
		});
	}
	else
	{
		// Construct the scene renderer.  This copies the view family attributes into its own structures.
		FSceneRenderer* SceneRenderer = ::new FSceneRenderer(ViewFamily,Canvas->GetHitProxyConsumer(),Canvas->GetFullTransform());

		ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
			FDrawSceneCommandPP,
			FSceneRenderer*,SceneRenderer,SceneRenderer,
		{
			SceneRenderer->RenderPostProcessOnly();
			delete SceneRenderer;
		});
	}

	// We need to flush rendering commands if stats gathering is enabled to ensure that the stats are valid/ captured
	// before this function returns.
	if( ViewFamily->DynamicShadowStats )
	{
		FlushRenderingCommands();
	}
}

/*-----------------------------------------------------------------------------
	Stat declarations.
-----------------------------------------------------------------------------*/

DECLARE_STATS_GROUP(TEXT("SceneRendering"),STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("BeginOcclusionTests time"),STAT_BeginOcclusionTestsTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("InitViews time"),STAT_InitViewsTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Dynamic shadow setup time"),STAT_DynamicShadowSetupTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Translucency setup time"),STAT_TranslucencySetupTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Scene capture rendering time"),STAT_SceneCaptureRenderingTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Total CPU rendering time"),STAT_TotalSceneRenderingTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Total GPU rendering time"),STAT_TotalGPUFrameTime,STATGROUP_SceneRendering);

DECLARE_CYCLE_STAT(TEXT("Depth drawing time"),STAT_DepthDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Base pass drawing time"),STAT_BasePassDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Shadow volume drawing time"),STAT_ShadowVolumeDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Light function drawing time"),STAT_LightFunctionDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Lighting drawing time"),STAT_LightingDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Proj Shadow drawing time"),STAT_ProjectedShadowDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Mod Shadow drawing time"),STAT_ModulatedShadowDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Translucency drawing time"),STAT_TranslucencyDrawTime,STATGROUP_SceneRendering);
DECLARE_CYCLE_STAT(TEXT("Velocity drawing time"),STAT_VelocityDrawTime,STATGROUP_SceneRendering);

DECLARE_DWORD_COUNTER_STAT(TEXT("Culled primitives"),STAT_CulledPrimitives,STATGROUP_SceneRendering);
DECLARE_DWORD_COUNTER_STAT(TEXT("Occluded primitives"),STAT_OccludedPrimitives,STATGROUP_SceneRendering);
DECLARE_DWORD_COUNTER_STAT(TEXT("Occlusion queries"),STAT_OcclusionQueries,STATGROUP_SceneRendering);
DECLARE_DWORD_COUNTER_STAT(TEXT("Projected shadows"),STAT_ProjectedShadows,STATGROUP_SceneRendering);
DECLARE_DWORD_COUNTER_STAT(TEXT("Visible static mesh elements"),STAT_VisibleStaticMeshElements,STATGROUP_SceneRendering);
DECLARE_DWORD_COUNTER_STAT(TEXT("Visible dynamic primitives"),STAT_VisibleDynamicPrimitives,STATGROUP_SceneRendering);
DECLARE_DWORD_COUNTER_STAT(TEXT("Draw events"),STAT_DrawEvents,STATGROUP_SceneRendering);

DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Lights"),STAT_SceneLights,STATGROUP_SceneRendering);

