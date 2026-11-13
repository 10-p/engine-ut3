/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class FracturedStaticMeshComponent extends StaticMeshComponent
	native(Mesh);

/** 
 * An array of component resources, corresponding to FracturedStaticMesh's LODModels. 
 * Each element in the array is an index buffer containing only the indices marked visible by VisibleFragments.
 */
var private{private} native const IndirectArray_Mirror LODResources{TIndirectArray<FRawIndexBuffer>};

/** An array of Fragments that are visible in this component. */
var private{private} const array<byte> VisibleFragments;

struct native FracturedElementRanges
{
	var int		BaseIndex;
	var int		NumPrimitives;
};

/** Ranges in the component's index buffer that each element uses for rendering. */
var private{private} const array<FracturedElementRanges> ElementRanges;

/** A fence used to track when the rendering thread has released the component's resources. */
var private{private} native const transient RenderCommandFence_Mirror ReleaseResourcesFence{FRenderCommandFence};

/** 
 *	If true, the only thing considered when calculating the bounds of this component are the graphics verts current visible.
 *	Using this and having simplified collision will cause unpredictable results. 
 */
var bool	bUseVisibleVertsForBounds;

/**  */
struct native FragmentGroup
{
	var array<int>	FragmentIndices;
	var bool		bGroupIsRooted;
};

cpptext
{
public:
	//UObject

	/** 
	 * Blocks until the component's render resources have been released so that they can safely be modified
	 */
	virtual void PreEditChange(UProperty* PropertyAboutToChange);
	virtual void PostEditChange(UProperty* PropertyThatChanged);
	virtual void Serialize(FArchive& Ar);

	/** 
	 * Initializes the component's resources on load
	 */
	virtual void PostLoad();

	/** 
	 * Signals to the object to begin asynchronously releasing resources
	 */
	virtual void BeginDestroy();

	/**
	 * Check for asynchronous resource cleanup completion
	 * @return	TRUE if the rendering resources have been released
	 */
	virtual UBOOL IsReadyForFinishDestroy();

	//UPrimitiveComponent
	virtual void UpdateBounds();
	virtual FPrimitiveSceneProxy* CreateSceneProxy();
	virtual UBOOL LineCheck(FCheckResult& Result, const FVector& End, const FVector& Start, const FVector& Extent, DWORD TraceFlags);
	virtual UBOOL PointCheck(FCheckResult& Result,const FVector& Location,const FVector& Extent,DWORD TraceFlags);
	virtual void CookPhysConvexDataForScale(const FVector& TotalScale3D, ULevel* Level, INT& HullByteCount, INT& HullCount);

	//Accessors
	const FRawIndexBuffer& GetIndexBuffer(UINT LODIndex) const;
	const TArray<FFracturedElementRanges>& GetElementRanges() const;
	INT GetNumVisibleTriangles() const;

	/** Allocates an implementation of FStaticLightingMesh that will handle static lighting for this component */
	virtual class FStaticMeshStaticLightingMesh* AllocateStaticLightingMesh(INT LODIndex, const TArray<ULightComponent*>& InRelevantLights);

protected:
	/**
	 * Attaches the component to the scene, and initializes the component's resources if they have not been yet.
	 */
	virtual void Attach();

private:
	/** 
	 * Updates the fragments of this component that are visible.  This modifies the component's resources so the component must not be attached.
	 * @param VisibilityFactors - visibility factors for this component, corresponding to FracturedStaticMesh's Fragments array
	 * @param bForceUpdate - whether to update this component's resources even if no fragments have changed visibility
	 */
	void UpdateVisibleFragments(const TArray<BYTE>& NewVisibleFragments, UBOOL bForceUpdate);

	void InitResources();
	void ReleaseResources();
}

/** 
 * Change the StaticMesh used by this instance, and resets VisibleFragments to all be visible if NewMesh is valid.
 * @param NewMesh - StaticMesh to set.  If this is not also a UFracturedStaticMesh, assignment will fail.
 * @return bool - TRUE if assignment succeeded.
 */
simulated native function bool SetStaticMesh( StaticMesh NewMesh );

/** Change the set of visible fragments. */
simulated native function SetVisibleFragments(array<byte> VisibilityFactors);

/** Returns array of currently visible fragments. */
simulated native function array<byte> GetVisibleFragments() const;

/** Returns whether the specified fragment is currently visible or not. */
simulated native function bool IsFragmentVisible(INT FragmentIndex) const;

/** Returns if this fragment is destroyable. */
simulated native function bool IsFragmentDestroyable(INT FragmentIndex) const;

/** Returns if this is a supporting 'root' fragment.  */
simulated native function bool IsRootFragment(INT FragmentIndex) const;

/** Get the bounding box of a specific chunk, in world space. */
native function box GetFragmentBox(int FragmentIndex) const;

/** Returns average exterior normal of a particular chunk. */
native function vector GetFragmentAverageExteriorNormal(int FragmentIndex) const;

/** Get the number of chunks in the assigned fractured mesh. */
native function int GetNumFragments() const;

/** Gets the index that is the 'core' of this mesh. */
native function int GetCoreFragmentIndex() const;

/** 
 *	Based on the hidden state of chunks, groups which are connected.  
 *	@param IgnoreFragments	Additional fragments to ignore when finding islands. These will not end up in any groups.
 */
simulated native function array<FragmentGroup> GetFragmentGroups(array<int> IgnoreFragments, float MinConnectionArea) const;

defaultproperties
{
}
