/*=============================================================================
	EngineMeshClasses.h: stand-ins for the fractured static mesh classes of the main line's Engine.
	This engine (retail UT3 2.1) has no such classes and no content can hold one, but UnrealEd's sources are the
	main line's and name them. The stand-ins are abstract classes of the UnrealEd package that no object is ever
	an instance of: a Cast<> to one is always NULL and the editor's fracture paths are never entered.
=============================================================================*/

#ifndef UT3_ENGINEMESHCLASSES_STANDINS_H
#define UT3_ENGINEMESHCLASSES_STANDINS_H

struct FFragmentInfo
{
	FVector Center;
	FKConvexElem ConvexHull;
	FBoxSphereBounds Bounds;
	TArray<BYTE> Neighbours;
	TArray<FLOAT> NeighbourDims;
	BITFIELD bCanBeDestroyed:1;
	BITFIELD bRootFragment:1;
	BITFIELD bNeverSpawnPhysicsChunk:1;
	FVector AverageExteriorNormal;
};

struct FRawFragmentInfo
{
	FVector Center;
	FKConvexElem ConvexHull;
	TArray<FStaticMeshTriangle> RawTriangles;
	TArray<BYTE> Neighbours;
	TArray<FLOAT> NeighbourDims;
	UBOOL bCanBeDestroyed;
	UBOOL bRootFragment;
	FVector AverageExteriorNormal;

	FRawFragmentInfo( FVector InCenter, const FKConvexElem& InConvexHull, const TArray<INT>& InNeighbours, const TArray<FLOAT>& InNeighbourDims,
		UBOOL bInCanBeDestroyed, UBOOL bInRootFragment, const FVector& InAverageExteriorNormal, const TArray<FStaticMeshTriangle>& InRawTriangles )
	:	Center(InCenter), ConvexHull(InConvexHull), RawTriangles(InRawTriangles), NeighbourDims(InNeighbourDims)
	,	bCanBeDestroyed(bInCanBeDestroyed), bRootFragment(bInRootFragment), AverageExteriorNormal(InAverageExteriorNormal)
	{
		for( INT i=0; i<InNeighbours.Num(); i++ )
		{
			Neighbours.AddItem( InNeighbours(i) == INDEX_NONE ? 255 : (BYTE)InNeighbours(i) );
		}
	}
};

class UFracturedStaticMesh : public UStaticMesh
{
	DECLARE_ABSTRACT_CLASS(UFracturedStaticMesh,UStaticMesh,CLASS_Intrinsic,UnrealEd)
	NO_DEFAULT_CONSTRUCTOR(UFracturedStaticMesh)
public:
	UStaticMesh* SourceStaticMesh;
	UStaticMesh* SourceCoreMesh;
	FLOAT CoreMeshScale;
	FVector CoreMeshScale3D;
	FVector CoreMeshOffset;
	FRotator CoreMeshRotation;
	FVector PlaneBias;
	BITFIELD bSliceUsingCoreCollision:1;
	BITFIELD bCompositeChunksExplodeOnImpact:1;
	BITFIELD bFixIsolatedChunks:1;
	BITFIELD bAlwaysBreakOffIsolatedIslands:1;
	BITFIELD bSpawnPhysicsChunks:1;
	class UParticleSystem* FragmentDestroyEffect;
	FLOAT FragmentDestroyEffectScale;
	FLOAT FragmentHealthScale;
	FLOAT FragmentMinHealth;
	FLOAT FragmentMaxHealth;
	FLOAT ChunkLinVel;
	FLOAT ChunkAngVel;
	FLOAT ChunkLinHorizontalScale;
	FLOAT ExplosionVelScale;
	FLOAT MinConnectionSupportArea;
	FLOAT ChanceOfPhysicsChunk;
	FLOAT ExplosionChanceOfPhysicsChunk;
	FLOAT NormalPhysicsChunkScaleMin;
	FLOAT NormalPhysicsChunkScaleMax;
	FLOAT ExplosionPhysicsChunkScaleMin;
	FLOAT ExplosionPhysicsChunkScaleMax;

	INT GetNumFragments() const { return 0; }
	INT GetCoreFragmentIndex() const { return INDEX_NONE; }
	const TArray<FFragmentInfo>& GetFragments() const { static TArray<FFragmentInfo> None; return None; }
	FBox GetFragmentBox(INT FragmentIndex) const { return FBox(0); }
	FVector GetFragmentAverageExteriorNormal(INT FragmentIndex) const { return FVector(0,0,0); }
	UBOOL IsFragmentDestroyable(INT FragmentIndex) const { return FALSE; }
	void SetFragmentDestroyable(INT FragmentIndex, UBOOL bDestroyable) {}
	UBOOL IsRootFragment(INT FragmentIndex) const { return FALSE; }
	void SetIsRootFragment(INT FragmentIndex, UBOOL bRootFragment) {}
	UBOOL IsNoPhysFragment(INT FragmentIndex) const { return FALSE; }
	void SetIsNoPhysFragment(INT FragmentIndex, UBOOL bNoPhysFragment) {}
	static UFracturedStaticMesh* CreateFracturedStaticMesh(UObject* Outer, const TCHAR* Name, EObjectFlags Flags, TArray<FRawFragmentInfo>& RawFragments, const FStaticMeshLODInfo& BaseLODInfo, INT InteriorElementIndex, const TArray<FStaticMeshElement>& BaseElements) { return NULL; }
};

class UFracturedStaticMeshComponent : public UStaticMeshComponent
{
	DECLARE_ABSTRACT_CLASS(UFracturedStaticMeshComponent,UStaticMeshComponent,CLASS_Intrinsic,UnrealEd)
	NO_DEFAULT_CONSTRUCTOR(UFracturedStaticMeshComponent)
public:
	INT GetNumFragments() const { return 0; }
	INT GetNumVisibleFragments() const { return 0; }
	INT GetCoreFragmentIndex() const { return INDEX_NONE; }
	INT GetNumVisibleTriangles() const { return 0; }
	TArray<BYTE> GetVisibleFragments() const { return TArray<BYTE>(); }
	void SetVisibleFragments(const TArray<BYTE>& VisibilityFactors) {}
	UBOOL IsFragmentVisible(INT FragmentIndex) const { return FALSE; }
	UBOOL IsFragmentDestroyable(INT FragmentIndex) const { return FALSE; }
	UBOOL IsRootFragment(INT FragmentIndex) const { return FALSE; }
	UBOOL IsNoPhysFragment(INT FragmentIndex) const { return FALSE; }
	FBox GetFragmentBox(INT FragmentIndex) const { return FBox(0); }
	FVector GetFragmentAverageExteriorNormal(INT FragmentIndex) const { return FVector(0,0,0); }
};

class AFracturedStaticMeshActor : public AActor
{
	DECLARE_ABSTRACT_CLASS(AFracturedStaticMeshActor,AActor,CLASS_Intrinsic,UnrealEd)
	NO_DEFAULT_CONSTRUCTOR(AFracturedStaticMeshActor)
public:
	UFracturedStaticMeshComponent* FracturedStaticMeshComponent;
};

#endif
