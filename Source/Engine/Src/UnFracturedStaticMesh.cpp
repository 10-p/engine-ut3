/*=============================================================================
	UnFracturedStaticMesh.cpp: Contains definitions for static meshes whose parts can be hidden.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "EngineMeshClasses.h"
#include "EngineParticleClasses.h"
#include "EnginePhysicsClasses.h"

#if WITH_NOVODEX
#include "UnNovodexSupport.h"
#endif // WITH_NOVODEX

IMPLEMENT_CLASS(UFracturedStaticMesh);
IMPLEMENT_CLASS(UFracturedStaticMeshComponent);
IMPLEMENT_CLASS(AFracturedStaticMeshActor);
IMPLEMENT_CLASS(AFracturedStaticMeshPart);

/*-----------------------------------------------------------------------------
	UFracturedStaticMesh
-----------------------------------------------------------------------------*/

/**
 * Initializes property values for intrinsic classes.  It is called immediately after the class default object
 * is initialized against its archetype, but before any objects of this class are created.
 */
void UFracturedStaticMesh::InitializeIntrinsicPropertyValues()
{
	CoreFragmentIndex = -1;
	InteriorElementIndex = -1;
	FragmentDestroyEffectScale = 1.f;
	FragmentHealthScale = 1.f;
	ChunkLinVel=150.f;
	ChunkAngVel=4.f;
	ChunkLinHorizontalScale=3.f;
	MinConnectionSupportArea=20.f;
	ExplosionVelScale=1.f;
}


void UFracturedStaticMesh::StaticConstructor()
{
	new(GetClass(),TEXT("FragmentDestroyEffect"),RF_Public)	UObjectProperty(CPP_PROPERTY(FragmentDestroyEffect),TEXT(""),CPF_Edit,UParticleSystem::StaticClass());
	new(GetClass(),TEXT("FragmentDestroyEffectScale"),RF_Public)UFloatProperty(CPP_PROPERTY(FragmentDestroyEffectScale), TEXT(""), CPF_Edit);
	new(GetClass(),TEXT("FragmentHealthScale"),RF_Public)UFloatProperty(CPP_PROPERTY(FragmentHealthScale), TEXT(""), CPF_Edit);

	new(GetClass(),TEXT("SourceCoreMesh"),RF_Public)UObjectProperty(CPP_PROPERTY(SourceCoreMesh),TEXT(""),CPF_Edit|CPF_EditConst|CPF_EditorOnly,UStaticMesh::StaticClass());
	new(GetClass(),TEXT("CoreMeshScale"),RF_Public)UFloatProperty(CPP_PROPERTY(CoreMeshScale), TEXT(""), CPF_Edit|CPF_EditConst);

	new(GetClass(),TEXT("ChunkLinVel"),RF_Public)UFloatProperty(CPP_PROPERTY(ChunkLinVel), TEXT(""), CPF_Edit);
	new(GetClass(),TEXT("ChunkAngVel"),RF_Public)UFloatProperty(CPP_PROPERTY(ChunkAngVel), TEXT(""), CPF_Edit);
	new(GetClass(),TEXT("ChunkLinHorizontalScale"),RF_Public)UFloatProperty(CPP_PROPERTY(ChunkLinHorizontalScale), TEXT(""), CPF_Edit);
	new(GetClass(),TEXT("ExplosionVelScale"),RF_Public)UFloatProperty(CPP_PROPERTY(ExplosionVelScale), TEXT(""), CPF_Edit);
	new(GetClass(),TEXT("bCompositeChunksExplodeOnImpact"),RF_Public)UBoolProperty(CPP_PROPERTY(bCompositeChunksExplodeOnImpact), TEXT(""),CPF_Edit);
	new(GetClass(),TEXT("bFixIsolatedChunks"),RF_Public)UBoolProperty(CPP_PROPERTY(bFixIsolatedChunks), TEXT(""),CPF_Edit);
	new(GetClass(),TEXT("MinConnectionSupportArea"),RF_Public)UFloatProperty(CPP_PROPERTY(MinConnectionSupportArea), TEXT(""), CPF_Edit);
}

void UFracturedStaticMesh::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	Ar << SourceStaticMesh;
	Ar << Fragments;
	Ar << CoreFragmentIndex;

	if (Ar.Ver() >= VER_FRAGMENT_INTERIOR_INDEX)
	{
		Ar << InteriorElementIndex;
	}
	else if(Ar.IsLoading())
	{
		InteriorElementIndex = -1;
	}

	if(Ar.Ver() >= VER_FRACTURE_CORE_SCALE_OFFSET)
	{
		Ar << CoreMeshScale3D;
		Ar << CoreMeshOffset;
	}
	else if(Ar.IsLoading())
	{
		CoreMeshScale3D = FVector(1,1,1);
		CoreMeshOffset = FVector(0,0,0);
	}

	if(Ar.Ver() >= VER_FRACTURE_SAVE_PLANEBIAS)
	{
		Ar << PlaneBias;
	}
	else if(Ar.IsLoading())
	{
		PlaneBias = FVector(1,1,1);
	}
}

void UFracturedStaticMesh::PostLoad()
{
	Super::PostLoad();

	if (!GIsEditor || GCookingTarget & UE3::PLATFORM_Console)
	{
		//release the reference to the source static mesh when in game or cooking for consoles
		SourceStaticMesh = NULL;
	}

	//ignore all triangles in the interior element for texture streaming, 
	//since they have very irregular texture density usages which break the texture streaming factor heuristic.
	ElementToIgnoreForTexFactor = InteriorElementIndex;
}

// Accessors

const TArray<FFragmentInfo>& UFracturedStaticMesh::GetFragments() const
{
	return Fragments;
}

INT UFracturedStaticMesh::GetNumFragments() const
{
	return Fragments.Num();
}

INT UFracturedStaticMesh::GetCoreFragmentIndex() const
{
	return CoreFragmentIndex;
}

/**
 * Checks if a given element-fragment combination is visible, taking into account neighbor information.
 * @param ElementIndex - element to check
 * @param FragmentIndex - fragment to check
 * @param VisibleFragments - array of bytes containing 0 if the fragment at that index is hidden
 * @return TRUE if the element-fragment combination is visible
 */
UBOOL UFracturedStaticMesh::IsElementFragmentVisible(INT ElementIndex, INT FragmentIndex, const TArray<BYTE>& VisibleFragments, UBOOL bAnyFragmentsHidden) const
{
	UBOOL bAnyNeighborsHidden = FALSE;
	const UBOOL bDependsOnNeighbors = ElementIndex == InteriorElementIndex;
	if (bDependsOnNeighbors)
	{
		//check if any of the current fragment's neighbors are hidden
		for (INT NeighborIndex = 0; NeighborIndex < Fragments(FragmentIndex).Neighbours.Num(); NeighborIndex++)
		{
			BYTE NeighborFragmentIndex = Fragments(FragmentIndex).Neighbours(NeighborIndex);
			if(NeighborFragmentIndex != 255)
			{
				check(NeighborFragmentIndex < Fragments.Num());
				if (VisibleFragments(NeighborFragmentIndex) == 0)
				{
					bAnyNeighborsHidden = TRUE;
					break;
				}
			}
		}
	}

	//the fragment-element combination is visible if it is marked visible in VisibleFragments
	const UBOOL bVisible = VisibleFragments(FragmentIndex) != 0;
	//and at least one of its neighbors are hidden, or it is not in the interior element,
	const UBOOL bVisibleBasedOnNeighbors = bAnyNeighborsHidden || !bDependsOnNeighbors;
	//and the fragment is not the core, unless at least one fragment is hidden.
	const UBOOL bVisibleBasedOnCore = FragmentIndex != CoreFragmentIndex || bAnyFragmentsHidden;
	return bVisible && bVisibleBasedOnNeighbors && bVisibleBasedOnCore;
}

/** Returns if this fragment is destroyable. */
UBOOL UFracturedStaticMesh::IsFragmentDestroyable(INT FragmentIndex) const
{
	if(FragmentIndex < 0 || FragmentIndex >= Fragments.Num())
	{
		return FALSE;
	}

	return Fragments(FragmentIndex).bCanBeDestroyed;
}

/** Changes if a fragmen is destroyable. */
void UFracturedStaticMesh::SetFragmentDestroyable(INT FragmentIndex, UBOOL bDestroyable)
{
	if(FragmentIndex < 0 || FragmentIndex >= Fragments.Num())
	{
		return;
	}

	Fragments(FragmentIndex).bCanBeDestroyed = bDestroyable;
	MarkPackageDirty(TRUE);
}

/** Returns if this is a supporting 'root' fragment.  */
UBOOL UFracturedStaticMesh::IsRootFragment(INT FragmentIndex) const
{
	if(FragmentIndex < 0 || FragmentIndex >= Fragments.Num())
	{
		return FALSE;
	}

	return Fragments(FragmentIndex).bRootFragment;
}

/** Changes if a fragment is a 'root' fragment. */
void UFracturedStaticMesh::SetIsRootFragment(INT FragmentIndex, UBOOL bRootFragment)
{
	if(FragmentIndex < 0 || FragmentIndex >= Fragments.Num())
	{
		return;
	}

	Fragments(FragmentIndex).bRootFragment = bRootFragment;
	MarkPackageDirty(TRUE);
}

/** Returns bounding box of a particular chunk (graphics verts) in local (component) space. */
FBox UFracturedStaticMesh::GetFragmentBox(INT FragmentIndex) const
{
	if(FragmentIndex >= 0 && FragmentIndex < Fragments.Num())
	{
		return Fragments(FragmentIndex).Bounds.GetBox();
	}

	return FBox(FVector(0,0,0), FVector(0,0,0));
}

/** Returns average exterior normal of a particular chunk. */
FVector UFracturedStaticMesh::GetFragmentAverageExteriorNormal(INT FragmentIndex) const
{
	if(FragmentIndex >= 0 && FragmentIndex < Fragments.Num())
	{
		return Fragments(FragmentIndex).AverageExteriorNormal;
	}

	return FVector(0,0,0);
}


static void AddTriangleToBox(FBox& Box, const FStaticMeshTriangle& Tri)
{
	Box += Tri.Vertices[0];
	Box += Tri.Vertices[1];
	Box += Tri.Vertices[2];
}

/**
 * Creates a fractured static mesh from raw triangle data.
 * @param Outer - the new object's outer
 * @param Name - name of the object to be created
 * @param Flags - object creation flags
 * @param RawFragments - raw triangles associated with a specific fragment
 * @param BaseLODInfo - the LOD info to use for the new UFracturedStaticMesh's base LOD
 * @param BaseElements - the Elements to use for the new UFracturedStaticMesh's base LOD
 */
UFracturedStaticMesh* UFracturedStaticMesh::CreateFracturedStaticMesh(
	UObject* Outer,
	const TCHAR* Name, 
	EObjectFlags Flags, 
	TArray<FRawFragmentInfo>& RawFragments, 
	const FStaticMeshLODInfo& BaseLODInfo,
	INT NewInteriorElementIndex,
	const TArray<FStaticMeshElement>& BaseElements)
{
	check(Outer);
	UFracturedStaticMesh* NewFracturedStaticMesh = CastChecked<UFracturedStaticMesh>(StaticConstructObject(UFracturedStaticMesh::StaticClass(), Outer, Name, Flags));

	//create the base LOD
	FStaticMeshRenderData* NewRenderData = new FStaticMeshRenderData();

	//init fragment information array
	NewFracturedStaticMesh->Fragments.AddZeroed(RawFragments.Num());

	TArray<FStaticMeshTriangle> AccumulatedTriangles;
	//accumulate triangles and assign fragment indices
	for (INT FragmentIndex = 0; FragmentIndex < RawFragments.Num(); FragmentIndex++ )
	{	
		FRawFragmentInfo& Frag = RawFragments(FragmentIndex);
		FBox FragmentBox(0);
		for (INT TriangleIndex = 0; TriangleIndex < Frag.RawTriangles.Num(); TriangleIndex++ )
		{	
			//this will ensure that fragments remain contiguous index ranges after the static mesh is built
			Frag.RawTriangles(TriangleIndex).FragmentIndex = FragmentIndex;

			// Update bounding box
			AddTriangleToBox(FragmentBox, Frag.RawTriangles(TriangleIndex));
		}
		AccumulatedTriangles.Append(Frag.RawTriangles);

		// Update fragment info
		NewFracturedStaticMesh->Fragments(FragmentIndex) = FFragmentInfo(Frag.Center, Frag.ConvexHull, Frag.Neighbours, Frag.NeighbourDims, Frag.bCanBeDestroyed, Frag.bRootFragment, Frag.AverageExteriorNormal);
		NewFracturedStaticMesh->Fragments(FragmentIndex).Bounds = FBoxSphereBounds(FragmentBox);
	}

	//copy accumulated triangles into the base LOD's raw triangles
	NewRenderData->RawTriangles.Lock(LOCK_READ_WRITE);
	void* NewTriangleData = NewRenderData->RawTriangles.Realloc(AccumulatedTriangles.Num());
	check(NewRenderData->RawTriangles.GetBulkDataSize() == AccumulatedTriangles.Num() * AccumulatedTriangles.GetTypeSize());
	appMemcpy( NewTriangleData, AccumulatedTriangles.GetData(), NewRenderData->RawTriangles.GetBulkDataSize() );
	NewRenderData->RawTriangles.Unlock();

	//add a base LOD
	NewFracturedStaticMesh->LODModels.AddRawItem(NewRenderData);
	NewFracturedStaticMesh->LODInfo.AddZeroed();
	NewFracturedStaticMesh->LODInfo(0) = BaseLODInfo;

	//copy over elements and set the number of fragments
	for (INT ElementIndex = 0; ElementIndex < BaseElements.Num(); ElementIndex++)
	{
		NewRenderData->Elements.AddItem(FStaticMeshElement(BaseElements(ElementIndex).Material, ElementIndex));
		NewRenderData->Elements(ElementIndex).Fragments.AddZeroed(RawFragments.Num());
	}

	//build the static mesh, generating render resources and collision data
	NewFracturedStaticMesh->Build();

	//verify that the build was successful
	check(NewFracturedStaticMesh->LODModels.Num() > 0);
	check(NewFracturedStaticMesh->LODModels(0).Elements.Num() > 0);
	for (INT ElementIndex = 0; ElementIndex < NewFracturedStaticMesh->LODModels(0).Elements.Num(); ElementIndex++)
	{
		check(NewFracturedStaticMesh->Fragments.Num() == NewFracturedStaticMesh->LODModels(0).Elements(ElementIndex).Fragments.Num());
	}

	NewFracturedStaticMesh->InteriorElementIndex = NewInteriorElementIndex;
	NewFracturedStaticMesh->ElementToIgnoreForTexFactor = NewInteriorElementIndex;

	NewFracturedStaticMesh->MarkPackageDirty();

	return NewFracturedStaticMesh;
}

/*-----------------------------------------------------------------------------
UFracturedStaticMeshComponent
-----------------------------------------------------------------------------*/

/** Change the set of visible fragments. */
void UFracturedStaticMeshComponent::SetVisibleFragments(const TArray<BYTE>& VisibleFragments)
{
	FComponentReattachContext ReattachContext(this);
	UpdateVisibleFragments(VisibleFragments, FALSE);
}

/** 
 * Updates the fragments of this component that are visible.  This modifies the component's resources so the component must not be attached.
 * @param VisibilityFactors - visibility factors for this component, corresponding to FracturedStaticMesh's Fragments array
 * @param bForceUpdate - whether to update this component's resources even if no fragments have changed visibility
 */
void UFracturedStaticMeshComponent::UpdateVisibleFragments(const TArray<BYTE>& NewVisibleFragments, UBOOL bForceUpdate)
{
	static UBOOL bReentryGuard = FALSE;
	//check for re-entry, which can happen if called from a message handler
	check(!bReentryGuard);
	bReentryGuard = TRUE;

	if (StaticMesh)
	{
		UFracturedStaticMesh* FracturedStaticMesh = CastChecked<UFracturedStaticMesh>(StaticMesh);
		//only update resources if visibility has changed or an update is being forced
		if (VisibleFragments != NewVisibleFragments || bForceUpdate)
		{
			//verify assumptions
			check(!IsAttached());
			check(VisibleFragments.Num() == NewVisibleFragments.Num());
			check(VisibleFragments.Num() == FracturedStaticMesh->GetNumFragments());
			check(FracturedStaticMesh->LODModels.Num() > 0);
			//only handling LOD0 for now
			const FStaticMeshRenderData& RenderData = FracturedStaticMesh->LODModels(0);
			check(RenderData.Elements.Num() > 0);
			
			//release resources and block until they are no longer referenced
			//@todo: double buffer so blocking is not necessary
			ReleaseResources();
			ReleaseResourcesFence.Wait();

			//check if any fragments are hidden
			UBOOL bAnyFragmentsHidden = FALSE;
			for (INT FragmentIndex = 0; FragmentIndex < NewVisibleFragments.Num(); FragmentIndex++)
			{
				if (NewVisibleFragments(FragmentIndex) == 0)
				{
					bAnyFragmentsHidden = TRUE;
					break;
				}
			}

			INT NewNumInstanceIndices = 0;
			//determine how many indices will be in the index buffer with the new visibility
			for (INT ElementIndex = 0; ElementIndex < RenderData.Elements.Num(); ElementIndex++)
			{
				const FStaticMeshElement& CurrentElement = RenderData.Elements(ElementIndex);
				check(VisibleFragments.Num() == CurrentElement.Fragments.Num());
				for (INT FragmentIndex = 0; FragmentIndex < CurrentElement.Fragments.Num(); FragmentIndex++)
				{
					if (FracturedStaticMesh->IsElementFragmentVisible(ElementIndex, FragmentIndex, NewVisibleFragments, bAnyFragmentsHidden))
					{
						FFragmentRange CurrentFragment = CurrentElement.Fragments(FragmentIndex);
						NewNumInstanceIndices += CurrentFragment.NumPrimitives * 3;
					}
				}
			}

			//@todo: handle multiple LOD's
			const FRawStaticIndexBuffer& ResourceIndexBuffer = FracturedStaticMesh->LODModels(0).IndexBuffer;
			//make sure the index buffer is setup for triangle lists
			check(ResourceIndexBuffer.Indices.Num() % 3 == 0);
			//make sure that the index buffer can be accessed by the CPU
			check(ResourceIndexBuffer.Indices.GetAllowCPUAccess());
			//create a new index buffer matching the base LOD if one does not already exist
			if (LODResources.Num() == 0)
			{
				LODResources.AddRawItem(new FRawIndexBuffer());
			}
			FRawIndexBuffer& InstanceIndexBuffer = LODResources(0);
			InstanceIndexBuffer.Indices.Empty(NewNumInstanceIndices);
			InstanceIndexBuffer.Indices.Add(NewNumInstanceIndices);

			ElementRanges.Empty(RenderData.Elements.Num());
			ElementRanges.AddZeroed(RenderData.Elements.Num());

			WORD* SourceIndices = (WORD*)ResourceIndexBuffer.Indices.GetResourceData();
			WORD* DestIndices = (WORD*)InstanceIndexBuffer.Indices.GetData();
			INT SourceIndex = 0;
			INT DestIndex = 0;

			//update ElementRanges, which store index ranges for each element taking into account hidden fragments
			for (INT ElementIndex = 0; ElementIndex < RenderData.Elements.Num(); ElementIndex++)
			{
				FFracturedElementRanges& ComponentElement = ElementRanges(ElementIndex);
				ComponentElement.BaseIndex = ResourceIndexBuffer.Indices.Num();
				ComponentElement.NumPrimitives = 0;
				const FStaticMeshElement& CurrentElement = RenderData.Elements(ElementIndex);
				for (INT FragmentIndex = 0; FragmentIndex < CurrentElement.Fragments.Num(); FragmentIndex++)
				{
					if (FracturedStaticMesh->IsElementFragmentVisible(ElementIndex, FragmentIndex, NewVisibleFragments, bAnyFragmentsHidden))
					{
						//copy only the indices from visible fragments
						FFragmentRange CurrentFragment = CurrentElement.Fragments(FragmentIndex);
						SourceIndex = CurrentFragment.BaseIndex;
						appMemcpy(DestIndices + DestIndex, SourceIndices + SourceIndex, CurrentFragment.NumPrimitives * 3 * sizeof(WORD));
						ComponentElement.BaseIndex = Min(ComponentElement.BaseIndex, DestIndex);
						ComponentElement.NumPrimitives += CurrentFragment.NumPrimitives;
						DestIndex += CurrentFragment.NumPrimitives * 3;
					}
				}
			}

			//update the internal list of visible fragments
			VisibleFragments = NewVisibleFragments;
			//re-initialize resources
			InitResources();
		}
	}
	else
	{
		check(!IsAttached());

		//release all component resources if no StaticMesh is set
		ReleaseResources();
		ReleaseResourcesFence.Wait();

		LODResources.Empty();
		VisibleFragments.Empty();
	}
	bReentryGuard = FALSE;
}

/** 
 * Blocks until the component's render resources have been released so that they can safely be modified
 */
void UFracturedStaticMeshComponent::PreEditChange(UProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	ReleaseResources();

	ReleaseResourcesFence.Wait();
}

void UFracturedStaticMeshComponent::PostEditChange(UProperty* PropertyThatChanged)
{	
	if( PropertyThatChanged )
	{
		if(PropertyThatChanged->GetName()==TEXT("StaticMesh"))
		{
			if (StaticMesh)
			{
				UFracturedStaticMesh* FracturedStaticMesh = Cast<UFracturedStaticMesh>(StaticMesh);
				if (FracturedStaticMesh)
				{
					//the StaticMesh changed, so reset fragment visibility
					const UINT NumSourceFragments = FracturedStaticMesh->GetNumFragments();
					VisibleFragments.Empty(NumSourceFragments);
					VisibleFragments.AddZeroed(NumSourceFragments);
					for (INT i = 0; i < VisibleFragments.Num(); i++)
					{
						VisibleFragments(i) = 1;
					}
				}
				else
				{
					//the user tried to set an object that was not a UFracturedStaticMesh
					const FString ErrorMsg = FString::Printf(*LocalizeUnrealEd("Error_FracturedStaticMeshInvalidStaticMesh"));
					appMsgf(AMT_OK, *ErrorMsg);
					StaticMesh = NULL;
				}
			}

			{
				//update component resources
				FComponentReattachContext ReattachContext(this);
				UpdateVisibleFragments(VisibleFragments, TRUE);
			}
		}
	}

	InitResources();
	BeginDeferredReattach();

	Super::PostEditChange(PropertyThatChanged);
}

void UFracturedStaticMeshComponent::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	//no need to serialize the component index buffers, these will be regenerated on postload
	if (Ar.Ver() < VER_FRAGMENT_INTERIOR_INDEX)
	{
		Ar << LODResources;
	}
}

/** 
 * Initializes the component's resources on load
 */
void UFracturedStaticMeshComponent::PostLoad()
{
	Super::PostLoad();
	UpdateVisibleFragments(VisibleFragments, FALSE);
	InitResources();
}

/** 
 * Signals to the object to begin asynchronously releasing resources
 */
void UFracturedStaticMeshComponent::BeginDestroy()
{
	Super::BeginDestroy();
	ReleaseResources();
}

/**
 * Check for asynchronous resource cleanup completion
 * @return	TRUE if the rendering resources have been released
 */
UBOOL UFracturedStaticMeshComponent::IsReadyForFinishDestroy()
{
	return ReleaseResourcesFence.GetNumPendingFences() == 0;
}

FPrimitiveSceneProxy* UFracturedStaticMeshComponent::CreateSceneProxy()
{
	if (StaticMesh && StaticMesh->IsA(UFracturedStaticMesh::StaticClass()))
	{
		return new FFracturedMeshSceneProxy(this);
	}
	else
	{
		return NULL;
	}
}

/** Returns array of currently visible fragments. */
TArray<BYTE> UFracturedStaticMeshComponent::GetVisibleFragments() const
{
	return VisibleFragments;
}

/** Returns whether the specified fragment is currently visible or not. */
UBOOL UFracturedStaticMeshComponent::IsFragmentVisible(INT FragmentIndex) const
{
	if(FragmentIndex < 0 || FragmentIndex >= VisibleFragments.Num())
	{
		return FALSE;
	}

	return VisibleFragments(FragmentIndex) != 0;
}

const FRawIndexBuffer& UFracturedStaticMeshComponent::GetIndexBuffer(UINT LODIndex) const
{
	check(LODIndex == 0 && LODResources.Num() > 0);
	return LODResources(LODIndex);
}

const TArray<FFracturedElementRanges>& UFracturedStaticMeshComponent::GetElementRanges() const
{
	return ElementRanges;
}

INT UFracturedStaticMeshComponent::GetNumVisibleTriangles() const
{
	INT NumVisibleTriangles = 0;
	
	if (StaticMesh)
	{
		//only handling LOD0 for now
		NumVisibleTriangles = GetIndexBuffer(0).Indices.Num() / 3;
	}
	
	return NumVisibleTriangles;
}

/**
 * Attaches the component to the scene, and initializes the component's resources if they have not been yet.
 */
void UFracturedStaticMeshComponent::Attach()
{
	if (StaticMesh)
	{
		UFracturedStaticMesh* FracturedStaticMesh = Cast<UFracturedStaticMesh>(StaticMesh);
		check(FracturedStaticMesh); 
		const UINT NumSourceFragments = FracturedStaticMesh->GetNumFragments();
		UBOOL bUpdateResources = FALSE;

		//This can happen if the fragments in the resource changed since the component was last attached
		//Reset all fragments to visible since there's no way to carry over the previous visibility
		//@todo: need to detect the resource changing and num fragments does not
		if (VisibleFragments.Num() != NumSourceFragments)
		{
			VisibleFragments.Empty(NumSourceFragments);
			VisibleFragments.AddZeroed(NumSourceFragments);
			for (INT i = 0; i < VisibleFragments.Num(); i++)
			{
				VisibleFragments(i) = 1;
			}
			bUpdateResources = TRUE;
		}

		//This can happen if the component has been duplicated
		if (LODResources.Num() == 0)
		{
			bUpdateResources = TRUE;
		}

		if (bUpdateResources)
		{
			UpdateVisibleFragments(VisibleFragments, TRUE);
		}
		check(LODResources.Num() > 0);
	}
	else
	{
		//check for invalid state or leaked resources
		check(VisibleFragments.Num() == 0 && LODResources.Num() == 0);
	}

	Super::Attach();
}

void UFracturedStaticMeshComponent::InitResources()
{
	for (INT i = 0; i < LODResources.Num(); i++)
	{
		FRawIndexBuffer& CurrentIndexBuffer = LODResources(i);
		BeginInitResource(&CurrentIndexBuffer);
	}
}

void UFracturedStaticMeshComponent::ReleaseResources()
{
	for (INT i = 0; i < LODResources.Num(); i++)
	{
		FRawIndexBuffer& CurrentIndexBuffer = LODResources(i);
		BeginReleaseResource(&CurrentIndexBuffer);
	}

	ReleaseResourcesFence.BeginFence();
}

/** 
 * Change the StaticMesh used by this instance, and resets VisibleFragments to all be visible if NewMesh is valid.
 * @param NewMesh - StaticMesh to set.  If this is not also a UFracturedStaticMesh, assignment will fail.
 * @return bool - TRUE if assignment succeeded.
 */
UBOOL UFracturedStaticMeshComponent::SetStaticMesh(UStaticMesh* NewMesh)
{
	if (NewMesh != StaticMesh)
	{
		UFracturedStaticMesh* FracturedStaticMesh = NewMesh ? Cast<UFracturedStaticMesh>(NewMesh) : NULL;
		//only allow changing static mesh if NewMesh is NULL or non-NULL and also a UFracturedStaticMesh
		if (!NewMesh && !FracturedStaticMesh || NewMesh && FracturedStaticMesh)
		{
			if (UStaticMeshComponent::SetStaticMesh(NewMesh))
			{
				//if NewMesh is valid, reset all fragments to be visible
				if (NewMesh && FracturedStaticMesh)
				{
					const UINT NumSourceFragments = FracturedStaticMesh->GetNumFragments();
					VisibleFragments.Empty(NumSourceFragments);
					VisibleFragments.AddZeroed(NumSourceFragments);
					for (INT i = 0; i < VisibleFragments.Num(); i++)
					{
						VisibleFragments(i) = 1;
					}
				}

				{
					FComponentReattachContext ReattachContext(this);
					UpdateVisibleFragments(VisibleFragments, TRUE);
				}
				return TRUE;
			}
		}
	}
	return FALSE;
}

typedef TkDOPTree<class FFracturedStaticMeshCollisionDataProvider,WORD> kDOPTreeTypeFractured;


/** 
 * This struct provides the interface into the fractured static mesh collision data 
 * NB. The MaterialIndex property of the FkDOPCollisionTriangle for a FracturedStaticMesh actually encodes the chunk and material index!
 */
class FFracturedStaticMeshCollisionDataProvider
{
	/** The component this mesh is attached to */
	const UFracturedStaticMeshComponent* Component;
	/** The fractured mesh that is being collided against */
	UFracturedStaticMesh* FracMesh;

	/** Number of fragments */
	INT NumFragments;

	/** Pointer to vertex buffer containing position data. */
	FPositionVertexBuffer* PositionVertexBuffer;

	/** Hide default ctor */
	FFracturedStaticMeshCollisionDataProvider(void)
	{
	}

public:
	/** Sets the component and mesh members */
	FORCEINLINE FFracturedStaticMeshCollisionDataProvider(const UFracturedStaticMeshComponent* InComponent) 
		: Component(InComponent)
		, PositionVertexBuffer(&InComponent->StaticMesh->LODModels(0).PositionVertexBuffer)
	{
		FracMesh = CastChecked<UFracturedStaticMesh>(InComponent->StaticMesh);
		NumFragments = FracMesh->GetNumFragments();
	}

	/** Given an index, returns the position of the vertex */
	FORCEINLINE const FVector& GetVertex(WORD Index) const
	{
		return PositionVertexBuffer->VertexPosition(Index);
	}

	/** Returns the material for a triangle based upon material index */
	FORCEINLINE UMaterialInterface* GetMaterial(WORD MaterialIndex) const
	{
		return Component->GetMaterial( MaterialIndex/NumFragments );
	}

	/** Returns additional information. */
	FORCEINLINE INT GetItemIndex(WORD MaterialIndex) const
	{
		return MaterialIndex % NumFragments;
	}

	/** If we should test against this material. */ 
	FORCEINLINE UBOOL ShouldCheckMaterial(INT MaterialIndex) const
	{
		INT ChunkIndex = MaterialIndex % NumFragments;
		return Component->IsFragmentVisible(ChunkIndex);
	}

	/** Returns the kDOPTree for this mesh */
	FORCEINLINE const kDOPTreeTypeFractured& GetkDOPTree(void) const
	{
		return (kDOPTreeTypeFractured&)FracMesh->kDOPTree;
	}

	/** Returns the local to world for the component */
	FORCEINLINE const FMatrix& GetLocalToWorld(void) const
	{
		return Component->LocalToWorld;
	}

	/** Returns the world to local for the component */
	FORCEINLINE const FMatrix GetWorldToLocal(void) const
	{
		return Component->LocalToWorld.Inverse();
	}

	/** Returns the local to world transpose adjoint for the component */
	FORCEINLINE FMatrix GetLocalToWorldTransposeAdjoint(void) const
	{
		return Component->LocalToWorld.TransposeAdjoint();
	}

	/** Returns the determinant for the component */
	FORCEINLINE FLOAT GetDeterminant(void) const
	{
		return Component->LocalToWorldDeterminant;
	}
};


/** Need our own line check to ignore hidden fragments and set Item. */
UBOOL UFracturedStaticMeshComponent::LineCheck(FCheckResult& Result,const FVector& End,const FVector& Start,const FVector& Extent,DWORD TraceFlags)
{
	if(!StaticMesh)
	{
		return Super::LineCheck(Result, End, Start, Extent, TraceFlags);
	}

	UBOOL bHit = FALSE;
	UBOOL bZeroExtent = Extent.IsZero();
	UBOOL bWantSimpleCheck = (StaticMesh->UseSimpleBoxCollision && !bZeroExtent) || (StaticMesh->UseSimpleLineCollision && bZeroExtent);

	// For simplified collision, use StaticMeshComponent code.
	if( Owner && 
		bWantSimpleCheck && 
		!(TraceFlags & TRACE_ShadowCast) &&
		!(TraceFlags & TRACE_ComplexCollision) )
	{
		return Super::LineCheck(Result, End, Start, Extent, TraceFlags);
	}
	else if (StaticMesh->kDOPTree.Nodes.Num())
	{
		// Create the object that knows how to extract information from the fractured static mesh info
		FFracturedStaticMeshCollisionDataProvider Provider(this);

		const kDOPTreeTypeFractured* FracTree = (kDOPTreeTypeFractured*)&(StaticMesh->kDOPTree);

		if (bZeroExtent)
		{
			// Create the check structure with all the local space fun
			TkDOPLineCollisionCheck<FFracturedStaticMeshCollisionDataProvider,WORD> kDOPCheck(Start,End,TraceFlags,Provider,&Result);
			// Do the line check
			bHit = FracTree->LineCheck(kDOPCheck);
			if (bHit)
			{
				Result.Normal = kDOPCheck.GetHitNormal();
			}
		}
		else
		{
			// Create the check structure with all the local space fun
			TkDOPBoxCollisionCheck<FFracturedStaticMeshCollisionDataProvider,WORD> kDOPCheck(Start,End,Extent,TraceFlags,Provider,&Result);
			// And collide against it
			bHit = FracTree->BoxCheck(kDOPCheck);
			if(bHit)
			{
				Result.Normal = kDOPCheck.GetHitNormal();
			}
		}
		// We hit this mesh, so update the common out values
		if (bHit == TRUE)
		{
			Result.Actor = Owner;
			Result.Component = this;
			Result.Time = Clamp(Result.Time - Clamp(0.1f,0.1f / (End - Start).Size(),4.0f / (End - Start).Size()),0.0f,1.0f);
			Result.Location = Start + (End - Start) * Result.Time;		
		}
	}
	return !bHit;
}

/** Need special version of PointCheck to ignore hidden chunks and set Item on result. */
UBOOL UFracturedStaticMeshComponent::PointCheck(FCheckResult& Result,const FVector& Location,const FVector& Extent,DWORD TraceFlags)
{
	if(!StaticMesh)
	{
		return Super::PointCheck(Result,Location,Extent,TraceFlags);
	}

	SCOPE_CYCLE_COUNTER(STAT_StaticMeshPointTime);

	UBOOL bHit = FALSE;
	UBOOL bZeroExtent = Extent.IsZero();
	if (!(TraceFlags & TRACE_ComplexCollision) && ((StaticMesh->UseSimpleBoxCollision && !bZeroExtent) || (StaticMesh->UseSimpleLineCollision && bZeroExtent)))
	{
		return Super::PointCheck(Result,Location,Extent,TraceFlags);
	}
	else if(StaticMesh->kDOPTree.Nodes.Num())
	{ 
		// Create the object that knows how to extract information from the component/mesh
		FFracturedStaticMeshCollisionDataProvider Provider(this);

		const kDOPTreeTypeFractured* FracTree = (kDOPTreeTypeFractured*)&(StaticMesh->kDOPTree);

		// Create the check structure with all the local space fun
		TkDOPPointCollisionCheck<FFracturedStaticMeshCollisionDataProvider,WORD> kDOPCheck(Location,Extent,Provider,&Result);
		bHit = FracTree->PointCheck(kDOPCheck);
		if (bHit)
		{
			Result.Normal = kDOPCheck.GetHitNormal();
			Result.Location = kDOPCheck.GetHitLocation();
		}

		if(bHit)
		{
			Result.Normal.Normalize();
			// Now calculate the location of the hit in world space
			Result.Actor = Owner;
			Result.Component = this;
		}
	}

	return !bHit;
}

void UFracturedStaticMeshComponent::CookPhysConvexDataForScale(const FVector& TotalScale3D, ULevel* Level, INT& HullByteCount, INT& HullCount)
{
#if 1
	Super::CookPhysConvexDataForScale(TotalScale3D, Level, HullByteCount, HullCount);
#else
	check(StaticMesh);
	check(StaticMesh->BodySetup);
	UFracturedStaticMesh* FracMesh = CastChecked<UFracturedStaticMesh>(StaticMesh);

	// First see if its already in the cache
	FKCachedConvexData* TestData = Level->FindPhysStaticMeshCachedData(StaticMesh, TotalScale3D);

	// If not, cook it and add it.
	if(!TestData)
	{
		TArray<FKConvexElem> ChunkElems;
		const TArray<FFragmentInfo>& FragInfo = FracMesh->GetFragments();
		ChunkElems.AddZeroed(FragInfo.Num());
		for(INT i=0; i<FragInfo.Num(); i++)
		{
			ChunkElems(i) = FragInfo(i).ConvexHull;
		}

		// Create new struct for the cache
		INT NewConvexDataIndex = Level->CachedPhysSMDataStore.AddZeroed();
		FKCachedConvexData* NewConvexData = &Level->CachedPhysSMDataStore(NewConvexDataIndex);

		FCachedPhysSMData NewCachedData;
		NewCachedData.Scale3D = TotalScale3D;
		NewCachedData.CachedDataIndex = NewConvexDataIndex;

		// Cook the collision geometry at the scale its used at in-level.
		FString DebugName = FString::Printf(TEXT("FRAC %s %s"), *GetOwner()->GetName(), *StaticMesh->GetName() );
		MakeCachedConvexDataForAggGeom( NewConvexData, ChunkElems, TotalScale3D, *DebugName );

		// Add to memory used total.
		for(INT HullIdx = 0; HullIdx < NewConvexData->CachedConvexElements.Num(); HullIdx++)
		{
			FKCachedConvexDataElement& Hull = NewConvexData->CachedConvexElements(HullIdx);
			HullByteCount += Hull.ConvexElementData.Num();
			HullCount++;
		}

		// And add to the cache.
		Level->CachedPhysSMDataMap.Add( StaticMesh, NewCachedData );

		//debugf( TEXT("Added FRAC: %d - %s @ [%f %f %f]"), NewConvexDataIndex, *SMComp->StaticMesh->GetName(), TotalScale3D.X, TotalScale3D.Y, TotalScale3D.Z );
	}
#endif
}

/** Allocates an implementation of FStaticLightingMesh that will handle static lighting for this component */
FStaticMeshStaticLightingMesh* UFracturedStaticMeshComponent::AllocateStaticLightingMesh(INT LODIndex, const TArray<ULightComponent*>& InRelevantLights)
{
	return new FFracturedStaticLightingMesh(this,LODIndex,InRelevantLights);
}

/** If desired, calculate bounds based only on visible graphics geometry. */
void UFracturedStaticMeshComponent::UpdateBounds()
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh && bUseVisibleVertsForBounds)
	{
		const TArray<FFragmentInfo>& Fragments = FracMesh->GetFragments();
		FBox VisBox(0);
		check(VisibleFragments.Num() == Fragments.Num());
		// Iterate over all fragments..
		for(INT i=0; i<VisibleFragments.Num(); i++)
		{
			// ..if visible, add it to total box
			if(VisibleFragments(i) != 0)
			{
				VisBox += Fragments(i).Bounds.GetBox();
			}
		}
	
		// Convert to FBoxSphereBounds and assign.
		Bounds = FBoxSphereBounds(VisBox.TransformBy(LocalToWorld));
	}
	else
	{
		Super::UpdateBounds();
	}
}

/** Returns if this fragment is destroyable. */
UBOOL UFracturedStaticMeshComponent::IsFragmentDestroyable(INT FragmentIndex) const
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh)
	{
		return FracMesh->IsFragmentDestroyable(FragmentIndex);
	}

	return FALSE;
}

/** Returns if this is a supporting 'root' fragment.  */
UBOOL UFracturedStaticMeshComponent::IsRootFragment(INT FragmentIndex) const
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh)
	{
		return FracMesh->IsRootFragment(FragmentIndex);
	}

	return FALSE;
}

/** Get the bounding box of a specific chunk, in world space. */
FBox UFracturedStaticMeshComponent::GetFragmentBox(INT ChunkIndex) const
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh)
	{
		return FracMesh->GetFragmentBox(ChunkIndex).TransformBy(LocalToWorld);
	}

	return 	FBox(LocalToWorld.GetOrigin(), LocalToWorld.GetOrigin());
}

/** Returns average exterior normal of a particular chunk. */
FVector UFracturedStaticMeshComponent::GetFragmentAverageExteriorNormal(INT ChunkIndex) const
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh)
	{
		FVector LocalNormal = FracMesh->GetFragmentAverageExteriorNormal(ChunkIndex);
		FVector WorldNormal = LocalToWorld.TransposeAdjoint().TransformNormal(LocalNormal);
		// Flip direction if negative scaling
		if(LocalToWorldDeterminant < 0.f)
		{
			WorldNormal *= -1.f;
		}
		return WorldNormal.SafeNormal();
	}

	return FVector(0,0,0);
}

/** Get the number of chunks in the assigned fractured mesh. */
INT UFracturedStaticMeshComponent::GetNumFragments() const
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh)
	{
		return FracMesh->GetNumFragments();
	}

	return 0;
}

/** Gets the index that is the 'core' of this mesh. */
INT UFracturedStaticMeshComponent::GetCoreFragmentIndex() const
{
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(FracMesh)
	{
		return FracMesh->GetCoreFragmentIndex();
	}

	return INDEX_NONE;
}

/** Worker function that will recursively add fragments reachable from the supplied one. */
static void AddFragmentAndChildrenToGroup(const TArray<FFragmentInfo>& Fragments, TArray<UBOOL>& FragAdded, const TArray<BYTE>& VisibleFragments, FLOAT MinConnectionArea, INT FragIndex, FFragmentGroup& Group)
{
	check(Fragments.Num() == FragAdded.Num());
	check(FragAdded.Num() == VisibleFragments.Num());

	if( VisibleFragments(FragIndex) && !FragAdded(FragIndex) )
	{
		Group.FragmentIndices.AddItem(FragIndex);
		FragAdded(FragIndex) = TRUE;
		
		// Update flag as to whether this group contains a fragment that is a 'root' part
		Group.bGroupIsRooted |= Fragments(FragIndex).bRootFragment;

		// Now try and add any neighbours.
		for(INT i=0; i<Fragments(FragIndex).Neighbours.Num(); i++)
		{
			BYTE NIndex = Fragments(FragIndex).Neighbours(i);
			FLOAT NArea = Fragments(FragIndex).NeighbourDims(i);
			if(NIndex != 255 && NArea >= MinConnectionArea)
			{
				AddFragmentAndChildrenToGroup(Fragments, FragAdded, VisibleFragments, MinConnectionArea, NIndex, Group);
			}
		}
	}
}

/** Based on the hidden state of chunks, groups which are connected.  */
TArray<FFragmentGroup> UFracturedStaticMeshComponent::GetFragmentGroups(const TArray<INT>& IgnoreFragments, FLOAT MinConnectionArea) const
{
	TArray<FFragmentGroup> OutGroups;

	// Check we have a FSM
	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(StaticMesh);
	if(!FracMesh)
	{
		return OutGroups;
	}

	// Init array indicating which fragments have already been added to a group
	TArray<UBOOL> FragAdded;
	FragAdded.AddZeroed(FracMesh->GetNumFragments());

	// Grab fragment data from FSM
	const TArray<FFragmentInfo>& Fragments = FracMesh->GetFragments();
	check(Fragments.Num() == FragAdded.Num());

	// Combine in extra set of fragments to ignore.
	TArray<BYTE> UseVis = VisibleFragments;
	for(INT i=0; i<IgnoreFragments.Num(); i++)
	{
		INT IgnoreFrag = IgnoreFragments(i);
		if(IgnoreFrag >= 0 && IgnoreFrag < UseVis.Num())
		{
			UseVis(IgnoreFrag) = 0;
		}
	}

	// Walk through array looking for chunks that have not been added yet
	for(INT i=0; i<Fragments.Num(); i++)
	{
		// Found one not added - create a new group and add everything reachable
		if( UseVis(i) && !FragAdded(i) )
		{
			INT NewGroupIndex = OutGroups.AddZeroed();
			FFragmentGroup& NewGroup = OutGroups(NewGroupIndex);
			AddFragmentAndChildrenToGroup(Fragments, FragAdded, UseVis, MinConnectionArea, i, NewGroup);
		}
	}

	return OutGroups;
}


/*-----------------------------------------------------------------------------
	FFracturedStaticLightingMesh
-----------------------------------------------------------------------------*/


/** Initialization constructor. */
FFracturedStaticLightingMesh::FFracturedStaticLightingMesh(const UFracturedStaticMeshComponent* InPrimitive,INT InLODIndex,const TArray<ULightComponent*>& InRelevantLights):
	FStaticMeshStaticLightingMesh(InPrimitive, InLODIndex, InRelevantLights),
	FracturedMesh(CastChecked<UFracturedStaticMesh>(InPrimitive->StaticMesh)),
	FracturedComponent(InPrimitive)
{
}

UBOOL FFracturedStaticLightingMesh::ShouldCastShadow(ULightComponent* Light,const FStaticLightingMapping* Receiver) const
{
	if (Receiver->Mesh == this)
	{
		// Disable self-shadowing on fractured static meshes.
		// This will reduce the artifacts when a fragment is hidden dynamically.
		return FALSE;
	}
	else
	{
		return FStaticMeshStaticLightingMesh::ShouldCastShadow(Light, Receiver);
	}
}

UBOOL FFracturedStaticLightingMesh::IsUniformShadowCaster() const
{
	return FALSE;
}

FLightRayIntersection FFracturedStaticLightingMesh::IntersectLightRay(const FVector& Start,const FVector& End,UBOOL bFindNearestIntersection) const
{
	// Create the object that knows how to extract information from the component/mesh
	FFracturedStaticMeshCollisionDataProvider Provider(FracturedComponent);

	// Create the check structure with all the local space fun
	FCheckResult Result(1.0f);
	TkDOPLineCollisionCheck<FFracturedStaticMeshCollisionDataProvider,WORD> kDOPCheck(Start,End,!bFindNearestIntersection ? TRACE_StopAtAnyHit : 0,Provider,&Result);

	const kDOPTreeTypeFractured* FracTree = (kDOPTreeTypeFractured*)&(FracturedMesh->kDOPTree);

	// Do the line check
	const UBOOL bIntersects = FracTree->LineCheck(kDOPCheck);

	// Setup a vertex to represent the intersection.
	FStaticLightingVertex IntersectionVertex;
	if(bIntersects)
	{
		IntersectionVertex.WorldPosition = Start + (End - Start) * Result.Time;
		IntersectionVertex.WorldTangentZ = kDOPCheck.GetHitNormal();
	}
	return FLightRayIntersection(bIntersects,IntersectionVertex);
}

/*-----------------------------------------------------------------------------
	FFracturedStaticMeshSceneProxy
-----------------------------------------------------------------------------*/

FFracturedMeshSceneProxy::FFracturedMeshSceneProxy(const UFracturedStaticMeshComponent* Component):
	FStaticMeshSceneProxy(Component),
	FracturedStaticMesh(CastChecked<UFracturedStaticMesh>(Component->StaticMesh)),
	FracturedStaticMeshComponent(Component)
{

}

/**
 * Sets IndexBuffer, FirstIndex and NumPrimitives of OutMeshElement.
 */
void FFracturedMeshSceneProxy::SetIndexSource(INT LODIndex, INT ElementIndex, FMeshElement& OutMeshElement) const
{
	const FStaticMeshRenderData& LODModel = FracturedStaticMesh->LODModels(LODIndex);
	const FStaticMeshElement& Element = LODModel.Elements(ElementIndex);

	//override the resource's index buffer with the fractured mesh component's index buffer
	if (LODIndex == 0)
	{
		const FRawIndexBuffer& FracturedIndexBuffer = FracturedStaticMeshComponent->GetIndexBuffer(LODIndex);
		OutMeshElement.IndexBuffer = &FracturedIndexBuffer;
		const TArray<FFracturedElementRanges>& ElementRanges = FracturedStaticMeshComponent->GetElementRanges();
		FFracturedElementRanges ElementRange = ElementRanges(ElementIndex);
		check(ElementRange.BaseIndex >= 0);
		//check(ElementRange.NumPrimitives <= FracturedIndexBuffer.Indices.Num() / 3);
		OutMeshElement.FirstIndex = ElementRange.BaseIndex;
		OutMeshElement.NumPrimitives = ElementRange.NumPrimitives;
	}
	else
	{
		OutMeshElement.IndexBuffer = &LODModel.IndexBuffer;
		OutMeshElement.FirstIndex = Element.FirstIndex;
		OutMeshElement.NumPrimitives = Element.NumTriangles;
	}
}


/*-----------------------------------------------------------------------------
	AFracturedStaticMeshActor
-----------------------------------------------------------------------------*/

AFracturedStaticMeshPart* AFracturedStaticMeshActor::SpawnPartMulti(const TArray<INT>& ChunkIndices, FVector InitialVel, FVector InitialAngVel)
{
	if(!FracturedStaticMeshComponent)
	{
		return NULL;
	}

	UFracturedStaticMesh* FracMesh = Cast<UFracturedStaticMesh>(FracturedStaticMeshComponent->StaticMesh);
	if(!FracMesh)
	{
		return NULL;
	}

	// Check all ChunkIndices are in range
	for(INT i=0; i<ChunkIndices.Num(); i++)
	{
		INT ChunkIndex = ChunkIndices(i);
		if(ChunkIndex < 0 || ChunkIndex >= FracMesh->GetNumFragments())
		{
			debugf(TEXT("SpawnPartMulti ERROR: ChunkIndex '%d' is out of range ('%s' - '%s')"), ChunkIndex, *GetName(), *FracMesh->GetName());
			return NULL;
		}
	}

	// Spawn new actor
	AFracturedStaticMeshPart* NewPart = CastChecked<AFracturedStaticMeshPart>( GWorld->SpawnActor(AFracturedStaticMeshPart::StaticClass(), NAME_None, Location, Rotation) );
	if(!NewPart)
	{
		return NULL;
	}

	check(NewPart->FracturedStaticMeshComponent);
	NewPart->SetOwner(this);
	NewPart->FracturedStaticMeshComponent->bDisableAllRigidBody = TRUE;
	NewPart->SetDrawScale3D(DrawScale * DrawScale3D);
	NewPart->FracturedStaticMeshComponent->SetStaticMesh(FracMesh);
	NewPart->FracturedStaticMeshComponent->bDisableAllRigidBody = FALSE;

	// Set all desired parts to be visible.
	TArray<BYTE> VisChunks;
	VisChunks.AddZeroed( FracMesh->GetNumFragments() );
	for(INT i=0; i<ChunkIndices.Num(); i++)
	{
		INT ChunkIndex = ChunkIndices(i);
		VisChunks(ChunkIndex) = 1;
	}
	NewPart->FracturedStaticMeshComponent->SetVisibleFragments(VisChunks);

	NewPart->FracturedStaticMeshComponent->ConditionalUpdateTransform(NewPart->LocalToWorld());
	NewPart->FracturedStaticMeshComponent->InitComponentRBPhys(FALSE);

	NewPart->FracturedStaticMeshComponent->WakeRigidBody();
	NewPart->FracturedStaticMeshComponent->SetRBLinearVelocity(InitialVel);
	NewPart->FracturedStaticMeshComponent->SetRBAngularVelocity(InitialAngVel);

	// Init health for this new part.
	NewPart->eventResetHealth();

	return NewPart;
}

/** Spawn one chunk of this mesh as its own Actor, with the supplied velocities. */
AFracturedStaticMeshPart* AFracturedStaticMeshActor::SpawnPart(INT ChunkIndex, FVector InitialVel, FVector InitialAngVel)
{
	// Just call multi version
	TArray<INT> DummyChunks;
	DummyChunks.AddItem(ChunkIndex);
	return SpawnPartMulti(DummyChunks, InitialVel, InitialAngVel);
}

/** Re-create physics state - needed if hiding parts would change physics collision of the object. */
void AFracturedStaticMeshActor::RecreatePhysState()
{
	check(FracturedStaticMeshComponent);

	FVector AngVel(0,0,0);
	if(FracturedStaticMeshComponent->BodyInstance)
	{
		// Backup angular vel
		AngVel = FracturedStaticMeshComponent->BodyInstance->GetUnrealWorldAngularVelocity();
		// Shutdown existing physics
		FracturedStaticMeshComponent->TermComponentRBPhys(NULL);
	}

	// Recreate physics (should call ModifyNxActorDesc again to create new geom)
	FracturedStaticMeshComponent->InitComponentRBPhys(Physics != PHYS_RigidBody);
	// Restore ang vel
	FracturedStaticMeshComponent->SetRBAngularVelocity(AngVel, FALSE);
	// Wake up
	FracturedStaticMeshComponent->WakeRigidBody();
}

/*-----------------------------------------------------------------------------
	AFracturedStaticMeshPart
-----------------------------------------------------------------------------*/

#if WITH_NOVODEX

/** Used to create physics collision based on bounding box of un-hidden pieces. */
void AFracturedStaticMeshPart::ModifyNxActorDesc(NxActorDesc& ActorDesc,UPrimitiveComponent* PrimComp)
{
	check(FracturedStaticMeshComponent);
	check(FracturedStaticMeshComponent == CollisionComponent);
	UFracturedStaticMesh* FracMesh = CastChecked<UFracturedStaticMesh>(FracturedStaticMeshComponent->StaticMesh);

	// Save off collision mask and material from existing shape
	NxGroupsMask GroupsMask;
	appMemzero(&GroupsMask, sizeof(NxGroupsMask));

	NxMaterialIndex MatIndex = 0;
	if(ActorDesc.shapes.size() > 0 && ActorDesc.shapes[0])
	{
		GroupsMask = ActorDesc.shapes[0]->groupsMask;
		MatIndex = ActorDesc.shapes[0]->materialIndex;
	}

	// Clear existing shapes
	ActorDesc.shapes.clear();

	// Get bounding box for all visible parts.
	FBox ChunkBox(0);
	TArray<BYTE> VisFragments = FracturedStaticMeshComponent->GetVisibleFragments();
	for(INT i=0; i<VisFragments.Num(); i++)
	{
		if(VisFragments(i))
		{
			ChunkBox += FracMesh->GetFragmentBox(i);
		}
	}

	// Make physics shape based on this box.
	FMatrix BoxTM = FTranslationMatrix(ChunkBox.GetCenter() * DrawScale * DrawScale3D);
	FVector BoxDim = ChunkBox.GetExtent() * DrawScale * DrawScale3D;
	BoxDim.X = Abs(BoxDim.X);
	BoxDim.Y = Abs(BoxDim.Y);
	BoxDim.Z = Abs(BoxDim.Z);

	NxBoxShapeDesc* BoxDesc = new NxBoxShapeDesc;
	BoxDesc->dimensions = U2NPosition(BoxDim) + NxVec3(PhysSkinWidth, PhysSkinWidth, PhysSkinWidth);
	BoxDesc->localPose = U2NTransform(BoxTM);

	// Use desired collision mask and material
	BoxDesc->groupsMask = GroupsMask;
	BoxDesc->materialIndex = MatIndex;

	ActorDesc.shapes.push_back(BoxDesc);
}

/** Used to clean up box shape we added in ModifyNxActorDesc. */
void AFracturedStaticMeshPart::PostInitRigidBody(NxActor* nActor, NxActorDesc& ActorDesc, UPrimitiveComponent* PrimComp)
{
	check(FracturedStaticMeshComponent);
	check(FracturedStaticMeshComponent == CollisionComponent);

	// Clean up the box shape we added in ModifyNxActorDesc
	INT NumShapes = ActorDesc.shapes.size();
	check(NumShapes == 1);

	for(INT i=0; i<NumShapes; i++)
	{
		check(ActorDesc.shapes[i]->getType() == NX_SHAPE_BOX);
		delete ActorDesc.shapes[i];
		ActorDesc.shapes[i] = NULL;
	}
}
#endif // WITH_NOVODEX
