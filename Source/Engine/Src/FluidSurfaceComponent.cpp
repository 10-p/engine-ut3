/*=============================================================================
	FluidComponent.cpp: Fluid rendering.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "EngineFluidClasses.h"

IMPLEMENT_CLASS(UFluidSurfaceComponent);

#define FLUID_DEFAULT_SIZE			200.0f
#define SURFHEIGHT(Heightmap, X, Y)			( Heightmap( (Y)*(SizeX+1) + (X) ) )



struct FFluidSurfaceVertex
{
	FVector			Position;
	FPackedNormal	TangentX;
	FPackedNormal	TangentZ;
	FVector2D		UV;
};

class FFluidVertexBuffer : public FVertexBuffer
{
public:
	FFluidVertexBuffer( DWORD InMaxNumVertices )
	:	MaxNumVertices(InMaxNumVertices)
	{
	}

	FFluidSurfaceVertex*	Lock()
	{
		DWORD TotalSize = MaxNumVertices * sizeof(FFluidSurfaceVertex);
		FFluidSurfaceVertex* Vertices = (FFluidSurfaceVertex*)RHILockVertexBuffer( VertexBufferRHI, 0, TotalSize, FALSE );
		return Vertices;
	}

	void	Unlock()
	{
		RHIUnlockVertexBuffer(VertexBufferRHI);
	}

	DWORD	GetMaxNumVertices() const
	{
		return MaxNumVertices;
	}

	// FRenderResource interface.
	virtual void InitDynamicRHI()
	{
		// create a dynamic vertex buffer
		DWORD TotalSize = MaxNumVertices * sizeof(FFluidSurfaceVertex);
		VertexBufferRHI = RHICreateVertexBuffer( TotalSize, NULL, TRUE );
	}

	virtual void ReleaseDynamicRHI()
	{
		VertexBufferRHI.SafeRelease();
	}

protected:
	DWORD	MaxNumVertices;
};

// Manipulated on the renderthread.
class FFluidSurfaceInfo
{
public:
    FRenderCommandFence		ReleaseResourcesFence;
	FLocalVertexFactory		VertexFactory;
	FFluidVertexBuffer		VertexBuffer;
	FRawGPUIndexBuffer		IndexBuffer;
	TArray<FLOAT>			HeightMap[2];	// Heights for each vertex. History of two simulation steps.
	TArray<UBOOL>			ClampMap;		// TRUE for each clamped vertex
	INT						CurrentHeightMap;
	INT						SizeX;			// Number of grid cells along the X-axis
	INT						SizeY;			// Number of grid cells along the Y-axis
	INT						NumVertices;
	INT						NumIndices;
	FLOAT					CellWidth;		// Width of a grid cell (height is the same)
	FLOAT					GridWidth;		// Width of the grid, in localspace units
	FLOAT					GridHeight;		// Height of the grid, in localspace units
	FLOAT					UpdateRate;
	FLOAT					TimeRollover;
	TArray<FVector>			DebugPositions;
	TArray<FVector>			DebugNormals;
	UFluidSurfaceComponent* Component;

	FFluidSurfaceInfo( UFluidSurfaceComponent* InComponent, INT InSizeX, INT InSizeY, FLOAT InCellWidth )
	:	VertexBuffer( (InSizeX + 1) * (InSizeY + 1) )
	,	IndexBuffer( InSizeX * InSizeY * 6, TRUE )
	,	CurrentHeightMap( 0 )
	,	SizeX( InSizeX )
	,	SizeY( InSizeY )
	,	CellWidth( InCellWidth )
	,	UpdateRate( 30.0f )
	,	TimeRollover( 0.0f )
	,	Component(InComponent)
	{
		GridWidth  = (SizeX + 1) * CellWidth;
		GridHeight = (SizeY + 1) * CellWidth;

		NumVertices = appTrunc((SizeX + 1) * (SizeY + 1));
		NumIndices = appTrunc(InSizeX * InSizeY * 6);
		HeightMap[0].AddZeroed( NumVertices );
		HeightMap[1].AddZeroed( NumVertices );
		ClampMap.AddZeroed( NumVertices );

		if (Component->bDrawNormals)
		{
			DebugPositions.AddZeroed( NumVertices );
			DebugNormals.AddZeroed( NumVertices );
		}

		InitResources();
	}

	void InitResources()
	{
		BeginInitResource(&IndexBuffer);
		BeginInitResource(&VertexBuffer);

		// update vertex factory components and sync it
		TSetResourceDataContext<FLocalVertexFactory> VertexFactoryData( &VertexFactory );

		// Position
		VertexFactoryData->PositionComponent = FVertexStreamComponent(
			&VertexBuffer,STRUCT_OFFSET(FFluidSurfaceVertex,Position),sizeof(FFluidSurfaceVertex),VET_Float3);
		// Tangents
		VertexFactoryData->TangentBasisComponents[0] = FVertexStreamComponent(
			&VertexBuffer,STRUCT_OFFSET(FFluidSurfaceVertex,TangentX),sizeof(FFluidSurfaceVertex),VET_PackedNormal);
		VertexFactoryData->TangentBasisComponents[1] = FVertexStreamComponent(
			&VertexBuffer,STRUCT_OFFSET(FFluidSurfaceVertex,TangentZ),sizeof(FFluidSurfaceVertex),VET_PackedNormal);
		// UVs
		VertexFactoryData->TextureCoordinates.AddItem(FVertexStreamComponent(
			&VertexBuffer,STRUCT_OFFSET(FFluidSurfaceVertex,UV),sizeof(FFluidSurfaceVertex),VET_Float2));

		// Commit it
		VertexFactoryData.Commit();
		BeginInitResource(&VertexFactory);
	}

	void ReleaseResources( UBOOL bBlockOnRelease )
	{
		BeginReleaseResource(&IndexBuffer);
		BeginReleaseResource(&VertexBuffer);
		BeginReleaseResource(&VertexFactory);

		ReleaseResourcesFence.BeginFence();
		if ( bBlockOnRelease )
		{
			ReleaseResourcesFence.Wait();
		}
	}

	UBOOL IsReleased()
	{
		return ReleaseResourcesFence.GetNumPendingFences() == 0;
	}

	UBOOL IsClampedVertex( INT X, INT Y )
	{
		return ClampMap( Y*(SizeX + 1) + X );
	}

	void GetClosestVertex( const FVector& LocalPos, INT& X, INT& Y )
	{
		X = appRound( LocalPos.X / CellWidth ) + (SizeX + 1)/2;
		Y = appRound( LocalPos.Y / CellWidth ) + (SizeY + 1)/2;
	}

	FVector GetVertexPosition( INT X, INT Y )
	{
		FVector Pos( X*CellWidth - GridWidth*0.5f, Y*CellWidth - GridHeight*0.5f, 0.0f );
		return Pos;
	}

	void ApplyForce( INT X, INT Y, FLOAT Strength )
	{
		// If we are trying to apply a force outside the fluid surface - do nothing.
		if ( X < 1 || X > SizeX-1 )
			return;
		if ( Y < 1 || Y > SizeY-1 )
			return;

		// If we are trying to apply a force to a clamped vertex - do nothing.
		if ( IsClampedVertex(X, Y) )
			return;

		HeightMap[CurrentHeightMap](Y * (SizeX+1) + X) += Strength * (1/UpdateRate);
	}

	void ApplyForce( const FVector& WorldPos, FLOAT Strength, FLOAT WorldRadius )
	{
		INT HitX, HitY;
		FVector DrawScale3D = Component->GetOwner()->DrawScale3D;
		FLOAT AvgScale = (DrawScale3D.X + DrawScale3D.Y + DrawScale3D.Z) / 3.0f * Component->GetOwner()->DrawScale;
		FLOAT LocalRadius = WorldRadius / AvgScale;
		//@todo: Cache WorldToLocal
		FVector LocalPos = Component->GetOwner()->WorldToLocal().TransformFVector(WorldPos);
		GetClosestVertex( LocalPos, HitX, HitY );
		FVector LocalHitPos = GetVertexPosition( HitX, HitY );

		// Calculate square of verts that are affected by this force!
		INT RadX, MinX, MaxX, RadY, MinY, MaxY;

		RadX = appCeil(LocalRadius/CellWidth);
		RadY = appCeil(LocalRadius/CellWidth);

		MinX = HitX - RadX;
		MaxX = HitX + RadX;

		MinY = HitY - RadY;
		MaxY = HitY + RadY;

		for (INT Y = MinY; Y <= MaxY; ++Y)
		{
			for (INT X = MinX; X <= MaxX; ++X)
			{
				FVector LocalVertPos = GetVertexPosition(X, Y);
				FLOAT R2 = Square(LocalVertPos.X - LocalHitPos.X) + Square(LocalVertPos.Y - LocalHitPos.Y);
				
				if (R2 < (LocalRadius * LocalRadius))
				{
					FLOAT R = appSqrt((LocalRadius * LocalRadius) - R2);
					ApplyForce(X, Y, Strength * R / LocalRadius);
				}
			}
		}	
	}

	void Simulate( FLOAT DeltaTime )
	{
		// Apply Test Ripple force
		if(GIsEditor && Component->bTestRipple)
		{
			Component->TestRippleAngle += DeltaTime * Component->TestRippleSpeed;

			FVector WorldRipplePos, LocalRipplePos;

			FLOAT RippleRadius = 0.3f * (SizeX - 1) * CellWidth;
			RippleRadius = Max(RippleRadius, 0.3f * (SizeY - 1) * CellWidth);

			LocalRipplePos.X = (RippleRadius * appSin(Component->TestRippleAngle));
			LocalRipplePos.Y = (RippleRadius * appCos(Component->TestRippleAngle));
			LocalRipplePos.Z = 0;

			WorldRipplePos = Component->LocalToWorld.TransformFVector(LocalRipplePos);

			ApplyForce(WorldRipplePos, Component->TestRippleStrength, Component->TestRippleRadius);
		}

		CurrentHeightMap = 1 - CurrentHeightMap;
		TArray<FLOAT>& Height = HeightMap[ CurrentHeightMap ];
		TArray<FLOAT>& OldHeight = HeightMap[ 1 - CurrentHeightMap ];

		FLOAT Curve;
		const FLOAT DampFactor = 1.0f - (Component->FluidDamping * DeltaTime);
		const FLOAT C2T2 = (Component->FluidSpeed * DeltaTime) * (Component->FluidSpeed * DeltaTime);
		const FLOAT RecipH2 = 1.0f / (CellWidth * CellWidth);

		for (INT Y=1; Y < SizeY; ++Y)
		{
			for (INT X=1; X < SizeX; ++X)
			{
				// See if we are simulating this vertex.
				if ( !IsClampedVertex(X, Y) )
				{
					Curve = RecipH2 * (
						SURFHEIGHT(OldHeight, X-1 ,Y) + 
						SURFHEIGHT(OldHeight, X+1 ,Y) +
						SURFHEIGHT(OldHeight, X, Y-1) + 
						SURFHEIGHT(OldHeight, X, Y+1) -
						4 * SURFHEIGHT(OldHeight, X, Y));

					SURFHEIGHT(Height, X, Y) = C2T2 * Curve + (2 * SURFHEIGHT(OldHeight, X, Y)) - SURFHEIGHT(Height, X, Y);
					SURFHEIGHT(Height, X, Y) *= DampFactor;

//					VERTALPHA(X, Y) = GENALPHA(Curve, SURFHEIGHT(H, X, Y));
				}
			}
		}
	}

	void Tick( FLOAT DeltaTime )
	{
		FLOAT TimeStep = 1.0f / UpdateRate;
		TimeRollover += DeltaTime;
		while ( TimeRollover > TimeStep )
		{
			Simulate( TimeStep );
			TimeRollover -= TimeStep;
		}
	}

	void UpdateRenderData( FLOAT DeltaTime )
	{
		// Update the indices on the grid, iterating over the grid cells.
		WORD* Indices		= IndexBuffer.Lock();
		WORD* CurrentIndices = Indices;
		WORD IndexOrigin	= 0;
		WORD Pitch			= SizeY + 1;
		for ( INT Y=0; Y < SizeY; ++Y )
		{
			WORD Index = IndexOrigin;
			for ( INT X=0; X < SizeX; ++X )
			{
				CurrentIndices[0]	= Index + 0;
				CurrentIndices[1]	= Index + Pitch + 0;
				CurrentIndices[2]	= Index + 1;
				CurrentIndices[3]	= Index + Pitch + 0;
				CurrentIndices[4]	= Index + Pitch + 1;
				CurrentIndices[5]	= Index + 1;
				CurrentIndices		+= 6;
				Index++;
			}
			IndexOrigin		+= Pitch;
		}

		// Update the vertices on the grid, iterating over the grid vertices.
		FFluidSurfaceVertex* Vertices = VertexBuffer.Lock();
		INT NumVertices = (SizeX + 1) * (SizeY + 1);
		FVector Normal( 0.0f, 0.0f, 1.0f );
		FVector Tangent( 1.0f, 0.0f, 0.0f );
		FVector PosOrigin( -GridWidth*0.5f, -GridHeight*0.5f, 0.0f );
		FVector2D UVOrigin( 0.0f, 0.0f );
		FVector2D StepUV( 1.0f/(SizeX + 1), 1.0f/(SizeY + 1) );
		INT VertexIndex = 0;
		FFluidSurfaceVertex Vertex;
		Vertex.TangentX = Tangent;
		Vertex.TangentZ = Normal;
		Vertex.TangentZ.Vector.W = 255;
		TArray<FLOAT>& Height = HeightMap[CurrentHeightMap];
		for ( INT Y=0; Y <= SizeY; ++Y )
		{
			Vertex.Position	= PosOrigin;
			Vertex.UV		= UVOrigin;
			for ( INT X=0; X <= SizeX; ++X, ++VertexIndex )
			{
				Vertex.Position.Z		= Height( VertexIndex );
				Vertices[VertexIndex]	= Vertex;
				Vertex.Position.X		+= CellWidth;
				Vertex.UV.X				+= StepUV.X;
			}
			PosOrigin.Y	+= CellWidth;
			UVOrigin.Y	+= StepUV.Y;
		}

		if (Component->bDrawNormals)
		{
			VertexIndex = 0;
			for ( INT Y=0; Y <= SizeY; ++Y )
			{
				for ( INT X=0; X <= SizeX; ++X, ++VertexIndex )
				{
					DebugPositions(VertexIndex) = Component->LocalToWorld.TransformFVector(Vertices[VertexIndex].Position);
				}
			}
		}

		// Calculate surface normals
		for(INT i = 0; i< NumIndices; i += 3)
		{
			INT IndexA = Indices[i];
			FFluidSurfaceVertex &VertexA = Vertices[IndexA];
			INT IndexB = Indices[i + 1];
			FFluidSurfaceVertex &VertexB = Vertices[IndexB];
			INT IndexC = Indices[i + 2];
			FFluidSurfaceVertex &VertexC = Vertices[IndexC];
			FVector TangentY = FVector(0.0f, 1.0f, 0.0f);
			FVector Normal = ((VertexA.Position - VertexC.Position) ^ (VertexA.Position - VertexB.Position)).UnsafeNormal();
			VertexA.TangentZ = Normal;
			VertexB.TangentZ = Normal;
			VertexC.TangentZ = Normal;
			VertexA.TangentZ.Vector.W = 255;
			VertexB.TangentZ.Vector.W = 255;
			VertexC.TangentZ.Vector.W = 255;

			if (Component->bDrawNormals)
			{
				DebugNormals(IndexA) = Normal;
				DebugNormals(IndexB) = Normal;
				DebugNormals(IndexC) = Normal;
			}

			FVector TangentX = Normal ^ TangentY;
			VertexA.TangentX = TangentX;
			VertexB.TangentX = TangentX;
			VertexC.TangentX = TangentX;
		}

		//@todo: smooth normals

		IndexBuffer.Unlock();
		VertexBuffer.Unlock();
	}
};


/**
 * A fluid surface component scene proxy.
 */
class FFluidSurfaceSceneProxy : public FPrimitiveSceneProxy
{
public:
	/** Initialization constructor. */
	FFluidSurfaceSceneProxy( const UFluidSurfaceComponent* Component )
	:	FPrimitiveSceneProxy(Component)
	,	FluidSurfaceComponent(Component)
	,	MaterialViewRelevance(Component->GetMaterialViewRelevance())
	,	bSelected(Component->IsOwnerSelected())
    ,	bAnimate(Component->bAnimate)
	,	FluidSurfaceInfo(Component->FluidSurfaceInfo)
	{
	}

	virtual ~FFluidSurfaceSceneProxy()
	{
	}

	/** 
	 * Draw the scene proxy as a dynamic element
	 *
	 * @param	PDI - draw interface to render to
	 * @param	View - current view
	 * @param	DPGIndex - current depth priority 
	 * @param	Flags - optional set of flags from EDrawDynamicElementFlags
	 */
	virtual void DrawDynamicElements( FPrimitiveDrawInterface* PDI, const FSceneView* View, UINT DPGIndex, DWORD Flags )
	{
		if ( FluidSurfaceInfo == NULL )
		{
			return;
		}

		if ( GetDepthPriorityGroup(View) == DPGIndex )
		{
			FMeshElement Mesh;
			Mesh.VertexFactory			= &FluidSurfaceInfo->VertexFactory;
			Mesh.MaterialRenderProxy	= FluidSurfaceComponent->GetMaterial()->GetRenderProxy(bSelected);
			Mesh.LocalToWorld			= LocalToWorld;
			Mesh.WorldToLocal			= LocalToWorld.Inverse();
			Mesh.FirstIndex				= 0;
			Mesh.MinVertexIndex			= 0;
			Mesh.MaxVertexIndex			= (FluidSurfaceInfo->SizeX + 1) * (FluidSurfaceInfo->SizeY + 1) - 1;
			Mesh.ReverseCulling			= LocalToWorldDeterminant < 0.0f ? TRUE : FALSE;
			Mesh.CastShadow				= FALSE;
			Mesh.Type					= PT_TriangleList;
			Mesh.bWireframe				= (View->Family->ShowFlags & SHOW_Wireframe) ? TRUE : FALSE;
			Mesh.DepthPriorityGroup		= (ESceneDepthPriorityGroup)DPGIndex;
			Mesh.IndexBuffer			= &FluidSurfaceInfo->IndexBuffer;
			Mesh.NumPrimitives			= FluidSurfaceInfo->SizeX * FluidSurfaceInfo->SizeY * 2;

			//@todo: Repack buffers in PreRenderView so it only happens once per frame
			FluidSurfaceInfo->UpdateRenderData( 30.0f/1000.0f );
			PDI->DrawMesh(Mesh);

			if (FluidSurfaceComponent->bDrawNormals)
			{
				FLOAT DebugNormalRadius = 30.0f;
				for ( INT Y = 0; Y < FluidSurfaceInfo->SizeY; Y++ )
				{
					for ( INT X = 0; X < FluidSurfaceInfo->SizeX; X++ )
					{
						INT CurrentIndex = Y * FluidSurfaceInfo->SizeX + X;
						PDI->DrawLine(FluidSurfaceInfo->DebugPositions(CurrentIndex), FluidSurfaceInfo->DebugPositions(CurrentIndex) + DebugNormalRadius * FluidSurfaceInfo->DebugNormals(CurrentIndex), FLinearColor::White, SDPG_World);
					}
				}
			}
		}

		if (DPGIndex == SDPG_Foreground && (View->Family->ShowFlags & SHOW_Bounds) && (GIsGame || bSelected) )
		{
			// Draw the static mesh's bounding box and sphere.
			DrawWireBox(PDI,PrimitiveSceneInfo->Bounds.GetBox(), FColor(72,72,255),SDPG_Foreground);
			DrawCircle(PDI,PrimitiveSceneInfo->Bounds.Origin,FVector(1,0,0),FVector(0,1,0),FColor(255,255,0),PrimitiveSceneInfo->Bounds.SphereRadius,32,SDPG_Foreground);
			DrawCircle(PDI,PrimitiveSceneInfo->Bounds.Origin,FVector(1,0,0),FVector(0,0,1),FColor(255,255,0),PrimitiveSceneInfo->Bounds.SphereRadius,32,SDPG_Foreground);
			DrawCircle(PDI,PrimitiveSceneInfo->Bounds.Origin,FVector(0,1,0),FVector(0,0,1),FColor(255,255,0),PrimitiveSceneInfo->Bounds.SphereRadius,32,SDPG_Foreground);
		}
	}

	virtual FPrimitiveViewRelevance GetViewRelevance( const FSceneView* View )
	{
		FPrimitiveViewRelevance Result;
		Result.SetDPG(GetDepthPriorityGroup(View),TRUE);
		Result.bDynamicRelevance = TRUE;
		MaterialViewRelevance.SetPrimitiveViewRelevance(Result);

#if !FINAL_RELEASE
		// Only add to foreground DPG for debug rendering
		if (View->Family->ShowFlags & SHOW_Bounds)
		{
			Result.SetDPG(SDPG_Foreground,TRUE);
		}
#endif

		return Result;
	}

	virtual EMemoryStats	GetMemoryStatType( ) const		{ return STAT_StaticMeshVertexMemory; }
	virtual DWORD			GetMemoryFootprint( ) const		{ return 0; }

protected:
	const UFluidSurfaceComponent*	FluidSurfaceComponent;
	FMaterialViewRelevance			MaterialViewRelevance;
	UBOOL					bSelected;
	BITFIELD				bDrawWireFrame:1;
    BITFIELD				bAnimate:1;
	FFluidSurfaceInfo*		FluidSurfaceInfo;
};


/*=============================================================================
	UFluidSurfaceComponent implementation
=============================================================================*/

UFluidSurfaceComponent::UFluidSurfaceComponent()
{
	FluidSurfaceInfo = NULL;
}

UMaterialInterface* UFluidSurfaceComponent::GetMaterial() const
{
	if ( FluidMaterial )
	{
		return FluidMaterial;
	}
	else
	{
		return GEngine->DefaultMaterial;
	}
}

FMaterialViewRelevance UFluidSurfaceComponent::GetMaterialViewRelevance() const
{
	return GetMaterial()->GetViewRelevance();
}

// UPrimitiveComponent interface.

void UFluidSurfaceComponent::Attach()
{
	if ( FluidSurfaceInfo == NULL )
	{
		InitResources();
	}

	Super::Attach();
}

void UFluidSurfaceComponent::PreEditChange(UProperty* PropertyThatChanged)
{
	Super::PreEditChange(PropertyThatChanged);

	//@todo: Don't always restart the simulation on edit
	ReleaseResources(TRUE);
}

void UFluidSurfaceComponent::PostEditChange(UProperty* PropertyThatChanged)
{
	Super::PostEditChange(PropertyThatChanged);

	InitResources();

	FComponentReattachContext(this);	
} 

/** 
 * Signals to the object to begin asynchronously releasing resources
 */
void UFluidSurfaceComponent::BeginDestroy()
{
	Super::BeginDestroy();
	ReleaseResources(FALSE);
}

/**
 * Check for asynchronous resource cleanup completion
 * @return	TRUE if the rendering resources have been released
 */
UBOOL UFluidSurfaceComponent::IsReadyForFinishDestroy()
{
	UBOOL bReady = Super::IsReadyForFinishDestroy();
	return bReady && (FluidSurfaceInfo == NULL || FluidSurfaceInfo->IsReleased());
}

void UFluidSurfaceComponent::FinishDestroy()
{
	if ( FluidSurfaceInfo )
	{
		delete FluidSurfaceInfo;
		FluidSurfaceInfo = NULL;
	}

	Super::FinishDestroy();
}

FPrimitiveSceneProxy* UFluidSurfaceComponent::CreateSceneProxy()
{
	return new FFluidSurfaceSceneProxy( this );
}

void UFluidSurfaceComponent::UpdateBounds()
{
	FVector Corners[8];
	FLOAT HalfWidth = FluidSurfaceInfo->GridWidth * 0.5f;
	FLOAT HalfHeight = FluidSurfaceInfo->GridHeight * 0.5f;
	Corners[0] = LocalToWorld.TransformFVector( FVector(-HalfWidth, -HalfHeight, -10.0f) );
	Corners[1] = LocalToWorld.TransformFVector( FVector( HalfWidth, -HalfHeight, -10.0f) );
	Corners[2] = LocalToWorld.TransformFVector( FVector(-HalfWidth,  HalfHeight, -10.0f) );
	Corners[3] = LocalToWorld.TransformFVector( FVector( HalfWidth,  HalfHeight, -10.0f) );
	Corners[4] = LocalToWorld.TransformFVector( FVector(-HalfWidth, -HalfHeight,  10.0f) );
	Corners[5] = LocalToWorld.TransformFVector( FVector( HalfWidth, -HalfHeight,  10.0f) );
	Corners[6] = LocalToWorld.TransformFVector( FVector(-HalfWidth,  HalfHeight,  10.0f) );
	Corners[7] = LocalToWorld.TransformFVector( FVector( HalfWidth,  HalfHeight,  10.0f) );
	FBox BoundingBox( Corners, 8 );
	Bounds = FBoxSphereBounds(BoundingBox);
}

void UFluidSurfaceComponent::InitResources()
{
	if ( FluidSurfaceInfo )
	{
		ReleaseResources(TRUE);
	}
	INT SizeX = appTrunc(FLUID_DEFAULT_SIZE / GridSpacing);
	FLOAT CellSize = FLUID_DEFAULT_SIZE / FLOAT(SizeX);
	FluidSurfaceInfo = new FFluidSurfaceInfo( this, SizeX, SizeX, CellSize );
}

void UFluidSurfaceComponent::ReleaseResources( UBOOL bBlockOnRelease )
{
	if ( FluidSurfaceInfo )
	{
		FluidSurfaceInfo->ReleaseResources( bBlockOnRelease );
		if ( bBlockOnRelease )
		{
			delete FluidSurfaceInfo;
			FluidSurfaceInfo = NULL;
		}
	}
}

void UFluidSurfaceComponent::Tick(FLOAT DeltaTime)
{
	Super::Tick(DeltaTime);
	if ( FluidSurfaceInfo )
	{
		FluidSurfaceInfo->Tick( DeltaTime );
	}
}
