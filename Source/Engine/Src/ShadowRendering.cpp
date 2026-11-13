/*=============================================================================
	ShadowRendering.cpp: Shadow rendering implementation
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "UnTextureLayout.h"

// Globals
const UINT SHADOW_BORDER=5; 

/**
 * Returns the material which should be used to draw the shadow depth for the given material.
 * If the material is masked or opaque two-sided, it returns the given material; otherwise it returns GEngine->DefaultMaterial.
 */
static const FMaterialRenderProxy* GetShadowDepthMaterial(const FMaterialRenderProxy* MaterialRenderProxy)
{
	const FMaterial* Material = MaterialRenderProxy->GetMaterial();
	if (Material->IsMasked() || (Material->IsTwoSided() && !IsTranslucentBlendMode(Material->GetBlendMode())))
	{
		return MaterialRenderProxy;
	}
	else
	{
		return GEngine->DefaultMaterial->GetRenderProxy(FALSE);
	}
}

/**
 * A vertex shader for rendering the depth of a mesh.
 */
class FShadowDepthVertexShader : public FShader
{
	DECLARE_SHADER_TYPE(FShadowDepthVertexShader,MeshMaterial);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform,const FMaterial* Material,const FVertexFactoryType* VertexFactoryType)
	{
		// Only compile the shadow depth shaders for the default material, masked materials and opaque two-sided materials.
		return	Material->IsSpecialEngineMaterial() || Material->IsMasked() 
			|| (Material->IsTwoSided() && !IsTranslucentBlendMode(Material->GetBlendMode()));
	}

	FShadowDepthVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer),
		VertexFactoryParameters(Initializer.VertexFactoryType,Initializer.ParameterMap)
	{
		ShadowMatrixParameter.Bind(Initializer.ParameterMap,TEXT("ShadowMatrix"));
		ProjectionMatrixParameter.Bind(Initializer.ParameterMap,TEXT("ProjectionMatrix"));
	}
	FShadowDepthVertexShader() {}
	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		bShaderHasOutdatedParameters |= Ar << VertexFactoryParameters;
		Ar << ShadowMatrixParameter;
		Ar << ProjectionMatrixParameter;
		return bShaderHasOutdatedParameters;
	}
	void SetParameters(
		const FVertexFactory* VertexFactory,
		const FMaterialRenderProxy* MaterialRenderProxy,
		const FSceneView& View,
		const FProjectedShadowInfo* ShadowInfo
		)
	{
		VertexFactoryParameters.Set(this,VertexFactory,View);
		SetVertexShaderValue(GetVertexShader(),ShadowMatrixParameter,ShadowInfo->SubjectAndReceiverMatrix);
		SetVertexShaderValue(GetVertexShader(),ProjectionMatrixParameter,ShadowInfo->SubjectMatrix);
	}
	void SetMesh(const FMeshElement& Mesh,const FSceneView& View)
	{
		VertexFactoryParameters.SetMesh(this,Mesh,View);
	}

private:
	FVertexFactoryParameterRef VertexFactoryParameters;
	FShaderParameter ShadowMatrixParameter;
	FShaderParameter ProjectionMatrixParameter;
};

IMPLEMENT_MATERIAL_SHADER_TYPE(,FShadowDepthVertexShader,TEXT("ShadowDepthVertexShader"),TEXT("Main"),SF_Vertex,0,0);

/**
 * A pixel shader for rendering the depth of a mesh.
 */
class FShadowDepthPixelShader : public FShader
{
	DECLARE_SHADER_TYPE(FShadowDepthPixelShader,MeshMaterial);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform,const FMaterial* Material,const FVertexFactoryType* VertexFactoryType)
	{
		// Only compile the shadow depth shaders for the default material, masked materials and opaque two-sided materials.
		return	Material->IsSpecialEngineMaterial() || Material->IsMasked() 
			|| (Material->IsTwoSided() && !IsTranslucentBlendMode(Material->GetBlendMode()));
	}

	FShadowDepthPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer)
	{
		MaterialParameters.Bind(Initializer.Material,Initializer.ParameterMap);
		InvMaxSubjectDepthParameter.Bind(Initializer.ParameterMap,TEXT("InvMaxSubjectDepth"), TRUE);
		DepthBiasParameter.Bind(Initializer.ParameterMap,TEXT("DepthBias"),TRUE);
	}

	FShadowDepthPixelShader() {}

	void SetParameters(
		const FMaterialRenderProxy* MaterialRenderProxy,
		const FSceneView& View,
		const FProjectedShadowInfo* ShadowInfo
		)
	{
		FMaterialRenderContext MaterialRenderContext(MaterialRenderProxy, View.Family->CurrentWorldTime, View.Family->CurrentRealTime, &View);
		MaterialParameters.Set(this,MaterialRenderContext);

        SetPixelShaderValue(GetPixelShader(),InvMaxSubjectDepthParameter,1.0f / ShadowInfo->MaxSubjectDepth);
		FLOAT DepthBias = GEngine->DepthBias * 512.0f / ShadowInfo->Resolution;
#if SUPPORTS_VSM
		const UBOOL bEnableVSMShadows = ShadowInfo->LightSceneInfo->ShadowProjectionTechnique == ShadowProjTech_VSM || 
			(GEngine->bEnableVSMShadows && ShadowInfo->LightSceneInfo->ShadowProjectionTechnique == ShadowProjTech_Default);
		if (bEnableVSMShadows)
		{
			//no spatial bias for VSM shadows, they only need a statistical bias
			DepthBias = 0.0f;
		} 
		else 
#endif //#if SUPPORTS_VSM
		if (ShouldUseBranchingPCF(ShadowInfo->LightSceneInfo->ShadowProjectionTechnique))
		{
			//small tweakable to make the effect of the offset used with Branching PCF match up with the default PCF
			DepthBias += .001f;
		}
		SetPixelShaderValue(GetPixelShader(),DepthBiasParameter,DepthBias);
	}

	void SetMesh(const FMeshElement& Mesh,const FSceneView& View,UBOOL bBackFace)
	{
		MaterialParameters.SetMesh(this,Mesh,View,bBackFace);
	}

	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FShader::Serialize(Ar);
		Ar << MaterialParameters;
		Ar << InvMaxSubjectDepthParameter;
		Ar << DepthBiasParameter;
		return bShaderHasOutdatedParameters;
	}

private:
	FMaterialPixelShaderParameters MaterialParameters;
	FShaderParameter InvMaxSubjectDepthParameter;
	FShaderParameter DepthBiasParameter;
};

IMPLEMENT_MATERIAL_SHADER_TYPE(,FShadowDepthPixelShader,TEXT("ShadowDepthPixelShader"),TEXT("Main"),SF_Pixel,VER_CONTENT_RESAVE_AUGUST_2007_QA_BUILD,0);

/** The shadow frustum vertex declaration. */
TGlobalResource<FShadowFrustumVertexDeclaration> GShadowFrustumVertexDeclaration;

/*-----------------------------------------------------------------------------
	FShadowProjectionVertexShader
-----------------------------------------------------------------------------*/

UBOOL FShadowProjectionVertexShader::ShouldCache(EShaderPlatform Platform)
{
	return TRUE;
}

FShadowProjectionVertexShader::FShadowProjectionVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
	FGlobalShader(Initializer)
{
}

void FShadowProjectionVertexShader::SetParameters(
										const FSceneView& View,
										const FProjectedShadowInfo* ShadowInfo
										)
{
}

UBOOL FShadowProjectionVertexShader::Serialize(FArchive& Ar)
{
	return FShader::Serialize(Ar);
}

IMPLEMENT_SHADER_TYPE(,FShadowProjectionVertexShader,TEXT("ShadowProjectionVertexShader"),TEXT("Main"),SF_Vertex,0,0);


/*-----------------------------------------------------------------------------
	FModShadowProjectionVertexShader
-----------------------------------------------------------------------------*/

/**
 * Constructor - binds all shader params
 * @param Initializer - init data from shader compiler
 */
FModShadowProjectionVertexShader::FModShadowProjectionVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
:	FShadowProjectionVertexShader(Initializer)
{		
}

/**
 * Sets the current vertex shader
 * @param View - current view
 * @param ShadowInfo - projected shadow info for a single light
 */
void FModShadowProjectionVertexShader::SetParameters(	
													 const FSceneView& View,
													 const FProjectedShadowInfo* ShadowInfo
													 )
{
	FShadowProjectionVertexShader::SetParameters(View,ShadowInfo);
}

/**
 * Serialize the parameters for this shader
 * @param Ar - archive to serialize to
 */
UBOOL FModShadowProjectionVertexShader::Serialize(FArchive& Ar)
{
	return FShadowProjectionVertexShader::Serialize(Ar);
}

IMPLEMENT_SHADER_TYPE(,FModShadowProjectionVertexShader,TEXT("ModShadowProjectionVertexShader"),TEXT("Main"),SF_Vertex,0,0);

/**
 * Implementations for TShadowProjectionPixelShader.  
 */

//Shader Model 2 compatible version that uses Hardware PCF
IMPLEMENT_SHADER_TYPE(template<>,TShadowProjectionPixelShader<F4SampleHwPCF>,TEXT("ShadowProjectionPixelShader"),TEXT("HardwarePCFMain"),SF_Pixel,VER_CONTENT_RESAVE_AUGUST_2007_QA_BUILD,0);
//Shader Model 2 compatible version
IMPLEMENT_SHADER_TYPE(template<>,TShadowProjectionPixelShader<F4SampleManualPCF>,TEXT("ShadowProjectionPixelShader"),TEXT("Main"),SF_Pixel,VER_CONTENT_RESAVE_AUGUST_2007_QA_BUILD,0);
//Full version that uses Hardware PCF
IMPLEMENT_SHADER_TYPE(template<>,TShadowProjectionPixelShader<F16SampleHwPCF>,TEXT("ShadowProjectionPixelShader"),TEXT("HardwarePCFMain"),SF_Pixel,VER_CONTENT_RESAVE_AUGUST_2007_QA_BUILD,0);
//Full version that uses Fetch4
IMPLEMENT_SHADER_TYPE(template<>,TShadowProjectionPixelShader<F16SampleFetch4PCF>,TEXT("ShadowProjectionPixelShader"),TEXT("Fetch4Main"),SF_Pixel,0,0);
//Full version
IMPLEMENT_SHADER_TYPE(template<>,TShadowProjectionPixelShader<F16SampleManualPCF>,TEXT("ShadowProjectionPixelShader"),TEXT("Main"),SF_Pixel,VER_CONTENT_RESAVE_AUGUST_2007_QA_BUILD,0);

/**
* Get the version of TShadowProjectionPixelShader that should be used based on the hardware's capablities
* @return a pointer to the chosen shader
*/
FShadowProjectionPixelShaderInterface* GetProjPixelShaderRef(BYTE LightShadowQuality)
{
	FShadowProjectionPixelShaderInterface * PixelShader = NULL;

	//apply the system settings bias to the light's shadow quality
	BYTE EffectiveShadowFilterQuality = Max(LightShadowQuality + GSystemSettings.ShadowFilterQualityBias, 0);

	//force shader model 2 cards to the 4 sample path
	if (EffectiveShadowFilterQuality == SFQ_Low || GRHIShaderPlatform == SP_PCD3D_SM2)
	{
		if (GSupportsHardwarePCF)
		{
			TShaderMapRef<TShadowProjectionPixelShader<F4SampleHwPCF> > FourSamplePixelShader(GetGlobalShaderMap());
			PixelShader = *FourSamplePixelShader;
		}
		else
		{
			TShaderMapRef<TShadowProjectionPixelShader<F4SampleManualPCF> > FourSamplePixelShader(GetGlobalShaderMap());
			PixelShader = *FourSamplePixelShader;
		}
	}
	//todo - implement medium quality path, 9 samples?
	else
	{
		if (GSupportsHardwarePCF)
		{
			TShaderMapRef<TShadowProjectionPixelShader<F16SampleHwPCF> > SixteenSamplePixelShader(GetGlobalShaderMap());
			PixelShader = *SixteenSamplePixelShader;
		}
		else if (GSupportsFetch4)
		{
			TShaderMapRef<TShadowProjectionPixelShader<F16SampleFetch4PCF> > SixteenSamplePixelShader(GetGlobalShaderMap());
			PixelShader = *SixteenSamplePixelShader;
		}
		else
		{
			TShaderMapRef<TShadowProjectionPixelShader<F16SampleManualPCF> > SixteenSamplePixelShader(GetGlobalShaderMap());
			PixelShader = *SixteenSamplePixelShader;
		}
	}
	return PixelShader;
}

/*-----------------------------------------------------------------------------
	FShadowDepthDrawingPolicy
-----------------------------------------------------------------------------*/

FShadowDepthDrawingPolicy::FShadowDepthDrawingPolicy(
	const FVertexFactory* InVertexFactory,
	const FMaterialRenderProxy* InMaterialRenderProxy,
	const FProjectedShadowInfo* InShadowInfo
	):
	FMeshDrawingPolicy(InVertexFactory,InMaterialRenderProxy),
	ShadowInfo(InShadowInfo)
{
	const FMaterial* MaterialResource = InMaterialRenderProxy->GetMaterial();
	VertexShader = MaterialResource->GetShader<FShadowDepthVertexShader>(InVertexFactory->GetType());
	PixelShader = MaterialResource->GetShader<FShadowDepthPixelShader>(InVertexFactory->GetType());
}

void FShadowDepthDrawingPolicy::DrawShared(const FSceneView* View,FBoundShaderStateRHIParamRef BoundShaderState) const
{
	// Set the depth-only shader parameters for the material.
	VertexShader->SetParameters(VertexFactory,MaterialRenderProxy,*View,ShadowInfo);
	PixelShader->SetParameters(MaterialRenderProxy,*View,ShadowInfo);

	// Set the shared mesh resources.
	FMeshDrawingPolicy::DrawShared(View);

	// Set the actual shader & vertex declaration state
	RHISetBoundShaderState( BoundShaderState);
}

/** 
 * Create bound shader state using the vertex decl from the mesh draw policy
 * as well as the shaders needed to draw the mesh
 * @param DynamicStride - optional stride for dynamic vertex data
 * @return new bound shader state object
 */
FBoundShaderStateRHIRef FShadowDepthDrawingPolicy::CreateBoundShaderState(DWORD DynamicStride)
{
	FVertexDeclarationRHIParamRef VertexDeclaration;
	DWORD StreamStrides[MaxVertexElementCount];

	FMeshDrawingPolicy::GetVertexDeclarationInfo(VertexDeclaration, StreamStrides);
	if (DynamicStride)
	{
		StreamStrides[0] = DynamicStride;
	}

	return RHICreateBoundShaderState(VertexDeclaration, StreamStrides, VertexShader->GetVertexShader(), PixelShader->GetPixelShader());	
}

void FShadowDepthDrawingPolicy::SetMeshRenderState(
	const FSceneView& View,
	const FPrimitiveSceneInfo* PrimitiveSceneInfo,
	const FMeshElement& Mesh,
	UBOOL bBackFace,
	const ElementDataType& ElementData
	) const
{
	VertexShader->SetMesh(Mesh,View);
	PixelShader->SetMesh(Mesh,View,bBackFace);
	FMeshDrawingPolicy::SetMeshRenderState(View,PrimitiveSceneInfo,Mesh,bBackFace,ElementData);
}

INT Compare(const FShadowDepthDrawingPolicy& A,const FShadowDepthDrawingPolicy& B)
{
	COMPAREDRAWINGPOLICYMEMBERS(VertexShader);
	COMPAREDRAWINGPOLICYMEMBERS(PixelShader);
	COMPAREDRAWINGPOLICYMEMBERS(VertexFactory);
	COMPAREDRAWINGPOLICYMEMBERS(MaterialRenderProxy);
	return 0;
}

UBOOL FShadowDepthDrawingPolicyFactory::DrawDynamicMesh(
	const FSceneView& View,
	const FProjectedShadowInfo* ShadowInfo,
	const FMeshElement& Mesh,
	UBOOL bBackFace,
	UBOOL bPreFog,
	const FPrimitiveSceneInfo* PrimitiveSceneInfo,
	FHitProxyId HitProxyId
	)
{
	if ( !Mesh.CastShadow )
	{
		return FALSE;
	}
	FShadowDepthDrawingPolicy DrawingPolicy(Mesh.VertexFactory,GetShadowDepthMaterial(Mesh.MaterialRenderProxy),ShadowInfo);
	DrawingPolicy.DrawShared(&View,DrawingPolicy.CreateBoundShaderState(Mesh.GetDynamicVertexStride()));
	DrawingPolicy.SetMeshRenderState(View,PrimitiveSceneInfo,Mesh,bBackFace,FMeshDrawingPolicy::ElementDataType());
	DrawingPolicy.DrawMesh(Mesh);
	return TRUE;
}

/*-----------------------------------------------------------------------------
	FProjectedShadowInitializer
-----------------------------------------------------------------------------*/

void FProjectedShadowInitializer::CalcTransforms(
	const FMatrix& WorldToLight,
	const FVector& FaceDirection,
	const FSphere& SubjectBoundingSphere,
	const FVector4& WAxis,
	FLOAT MinLightW,
	FLOAT MaxLightW,
	UBOOL bInDirectionalLight
	)
{
	bDirectionalLight = bInDirectionalLight;

	struct FShadowProjectionMatrix: FMatrix
	{
		FShadowProjectionMatrix(FLOAT MinZ,FLOAT MaxZ,const FVector4& WAxis):
			FMatrix(
				FPlane(1,	0,	0,													WAxis.X),
				FPlane(0,	1,	0,													WAxis.Y),
				FPlane(0,	0,	(WAxis.Z * MaxZ + WAxis.W) / (MaxZ - MinZ),			WAxis.Z),
				FPlane(0,	0,	-MinZ * (WAxis.Z * MaxZ + WAxis.W) / (MaxZ - MinZ),	WAxis.W)
				)
		{}
	};

	FVector	XAxis,
			YAxis;
	FaceDirection.FindBestAxisVectors(XAxis,YAxis);
	FMatrix	WorldToFace = WorldToLight * FBasisVectorMatrix(-XAxis,YAxis,FaceDirection.SafeNormal(),FVector(0,0,0));

	FLOAT MaxSubjectZ = WorldToFace.TransformFVector(SubjectBoundingSphere).Z + SubjectBoundingSphere.W;
	FLOAT MinSubjectZ = Max(MaxSubjectZ - SubjectBoundingSphere.W * 2,MinLightW);

	PreSubjectMatrix = WorldToFace * FShadowProjectionMatrix(MinLightW,MaxSubjectZ,WAxis);
	SubjectMatrix = WorldToFace * FShadowProjectionMatrix(MinSubjectZ,MaxSubjectZ,WAxis);
	PostSubjectMatrix = WorldToFace * FShadowProjectionMatrix(MinSubjectZ,MaxLightW,WAxis);

	MaxSubjectDepth = SubjectMatrix.TransformFVector((FVector)SubjectBoundingSphere + WorldToLight.Inverse().TransformNormal(FaceDirection) * SubjectBoundingSphere.W).Z;
}

/*-----------------------------------------------------------------------------
	FProjectedShadowInfo
-----------------------------------------------------------------------------*/

FProjectedShadowInfo::FProjectedShadowInfo(
	const FLightSceneInfo* InLightSceneInfo,
	const FPrimitiveSceneInfo* InSubjectSceneInfo,
	const FProjectedShadowInitializer& Initializer,
	UBOOL bInPreShadow,
	UINT InResolution,
	FLOAT InFadeAlpha
	):
	LightSceneInfo(InLightSceneInfo),
	SubjectSceneInfo(InSubjectSceneInfo),
	SubjectAndReceiverMatrix(Initializer.SubjectMatrix),
	MaxSubjectDepth(Initializer.MaxSubjectDepth),
	Resolution(InResolution),
	FadeAlpha(InFadeAlpha),
	bAllocated(FALSE),
	bRendered(FALSE),
	bDirectionalLight(Initializer.bDirectionalLight),
	bPreShadow(bInPreShadow)
{
	if(bPreShadow)
	{
		SubjectMatrix = Initializer.PreSubjectMatrix;
		ReceiverMatrix = Initializer.SubjectMatrix;
	}
	else
	{
		SubjectMatrix = Initializer.SubjectMatrix;
		ReceiverMatrix = Initializer.PostSubjectMatrix;
	}

	InvReceiverMatrix = ReceiverMatrix.Inverse();
	GetViewFrustumBounds(SubjectFrustum,SubjectMatrix,TRUE);
	GetViewFrustumBounds(ReceiverFrustum,ReceiverMatrix,TRUE);
}

void FProjectedShadowInfo::RenderDepth(const FSceneRenderer* SceneRenderer,BYTE DepthPriorityGroup)
{
	// Set the viewport for the shadow.
	RHISetViewport(
		X,
		Y,
		0.0f,
		X + SHADOW_BORDER*2 + Resolution,
		Y + SHADOW_BORDER*2 + Resolution,
		1.0f
		);

	if( GSupportsDepthTextures || GSupportsHardwarePCF || GSupportsFetch4)
	{
		// Clear depth only.
		RHIClear(FALSE,FColor(255,255,255),TRUE,1.0f,FALSE,0);
	}
	else
	{
		// Clear color and depth.
		RHIClear(TRUE,FColor(255,255,255),TRUE,1.0f,FALSE,0);
	}	

	// Set the viewport for the shadow.
	RHISetViewport(
		X + SHADOW_BORDER,
		Y + SHADOW_BORDER,
		0.0f,
		X + SHADOW_BORDER + Resolution,
		Y + SHADOW_BORDER + Resolution,
		1.0f
		);

	// Opaque blending, depth tests and writes, solid rasterization w/ back-face culling.
	RHISetBlendState(TStaticBlendState<>::GetRHI());	
	RHISetDepthState(TStaticDepthState<TRUE,CF_LessEqual>::GetRHI());
	RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_CW>::GetRHI());

	// Choose an arbitrary view where this shadow is in the right DPG to use for rendering the depth.
	const FViewInfo* View = NULL;
	for(INT ViewIndex = 0;ViewIndex < SceneRenderer->Views.Num();ViewIndex++)
	{
		const FViewInfo* CheckView = &SceneRenderer->Views(ViewIndex);
		FPrimitiveViewRelevance ViewRel = SubjectSceneInfo->Proxy->GetViewRelevance(CheckView);
		if (ViewRel.GetDPG(DepthPriorityGroup) == TRUE)
		{
			View = CheckView;
			break;
		}
	}
	check(View);

	// Draw the subject's static elements.
	SubjectMeshElements.DrawAll(*View);

	// Draw the subject's dynamic elements.
	TDynamicPrimitiveDrawer<FShadowDepthDrawingPolicyFactory> Drawer(View,DepthPriorityGroup,this,TRUE);
	for(INT PrimitiveIndex = 0;PrimitiveIndex < SubjectPrimitives.Num();PrimitiveIndex++)
	{
		Drawer.SetPrimitive(SubjectPrimitives(PrimitiveIndex));
		SubjectPrimitives(PrimitiveIndex)->Proxy->DrawDynamicElements(&Drawer,View,DepthPriorityGroup);
	}
}

FGlobalBoundShaderState FProjectedShadowInfo::MaskBoundShaderState;
FGlobalBoundShaderState FProjectedShadowInfo::ShadowProjectionBoundShaderState;
#if SUPPORTS_VSM
FGlobalBoundShaderState FProjectedShadowInfo::ShadowProjectionVSMBoundShaderState;
#endif //#if SUPPORTS_VSM
FGlobalBoundShaderState FProjectedShadowInfo::BranchingPCFLowQualityBoundShaderState;
FGlobalBoundShaderState FProjectedShadowInfo::BranchingPCFMediumQualityBoundShaderState;
FGlobalBoundShaderState FProjectedShadowInfo::BranchingPCFHighQualityBoundShaderState;

UBOOL GUseHiStencil = TRUE;

void FProjectedShadowInfo::RenderProjection(const FViewInfo* View, BYTE DepthPriorityGroup) const
{
	// Compute the primitive's view relevance.  Note that the view won't necessarily have it cached,
	// since the primitive might not be visible.
	FPrimitiveViewRelevance ViewRelevance = SubjectSceneInfo->Proxy->GetViewRelevance(View);

	// Don't render shadows for subjects which aren't view relevant.
	if (ViewRelevance.bShadowRelevance == FALSE)
	{
		return;
	}

	if (ViewRelevance.GetDPG(DepthPriorityGroup) == FALSE)
	{
		return;
	}

	FVector FrustumVertices[8];
	
	for(UINT Z = 0;Z < 2;Z++)
	{
		for(UINT Y = 0;Y < 2;Y++)
		{
			for(UINT X = 0;X < 2;X++)
			{
				FVector4 UnprojectedVertex = InvReceiverMatrix.TransformFVector4(
					FVector4(
						(X ? -1.0f : 1.0f),
						(Y ? -1.0f : 1.0f),
						(Z ?  0.0f : 1.0f),
						1.0f
						)
					);
				FrustumVertices[GetCubeVertexIndex(X,Y,Z)] = UnprojectedVertex / UnprojectedVertex.W;
			}
		}
	}

	// Find the projection shaders.
	TShaderMapRef<FShadowProjectionVertexShader> VertexShader(GetGlobalShaderMap());

#if 0 // XBOX
	if( DepthPriorityGroup == SDPG_Foreground &&
		(LightSceneInfo->LightShadowMode == LightShadow_Modulate || LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter) )
	{
		// hack for rendering shadows from foreground items onto the world. We're ignoring hte stencil mask 
		// since the world depth values are not in the depth buffer (we only have foreground depth values).
		RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
		RHISetColorWriteEnable(TRUE);
		RHISetRasterizerState(
			View->bReverseCulling ? TStaticRasterizerState<FM_Solid,CM_CCW>::GetRHI() : TStaticRasterizerState<FM_Solid,CM_CW>::GetRHI());
	}
	else
#endif
	{

	// Depth test wo/ writes, no color writing.
	RHISetDepthState(TStaticDepthState<FALSE,CF_LessEqual>::GetRHI());
	RHISetColorWriteEnable(FALSE);

	if (GUseHiStencil)
	{
		RHIBeginHiStencilRecord();
	}

	// If this is a preshadow, mask the projection by the receiver primitives.
	// Otherwise, mask the projection to any pixels inside the frustum.
	if(bPreShadow)
	{
		// mask based on backfaces,emissive areas wrt light's modulated shadow
		if( GEngine->bAllowBetterModulatedShadows &&
			LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter )
		{
			// clip using alpha ref test (> 0 are culled)
			RHISetBlendState(TStaticBlendState<BO_Add,BF_One,BF_Zero,BO_Add,BF_Zero,BF_One,CF_LessEqual,0>::GetRHI());
			// Set stencil to one.
			RHISetStencilState(TStaticStencilState<
				TRUE,CF_Always,SO_Keep,SO_Keep,SO_Replace,
				FALSE,CF_Always,SO_Keep,SO_Keep,SO_Keep,
				0xff,0xff,1
			>::GetRHI());
			// render the prims iot update stencil
			RenderModShadowPrimitives(View,DepthPriorityGroup,ReceiverPrimitives);
		}
		else
		{
			// Set stencil to one.
			RHISetStencilState(TStaticStencilState<
				TRUE,CF_Always,SO_Keep,SO_Keep,SO_Replace,
				FALSE,CF_Always,SO_Keep,SO_Keep,SO_Keep,
				0xff,0xff,1
			>::GetRHI());

			// Draw the receiver's dynamic elements.
			TDynamicPrimitiveDrawer<FDepthDrawingPolicyFactory> Drawer(View,DepthPriorityGroup,FDepthDrawingPolicyFactory::ContextType(),TRUE);
			for(INT PrimitiveIndex = 0;PrimitiveIndex < ReceiverPrimitives.Num();PrimitiveIndex++)
			{
				Drawer.SetPrimitive(ReceiverPrimitives(PrimitiveIndex));
				ReceiverPrimitives(PrimitiveIndex)->Proxy->DrawDynamicElements(&Drawer,View,DepthPriorityGroup);
			}
		}
	}
	else
	{
		// Solid rasterization wo/ backface culling.
		RHISetRasterizerState(TStaticRasterizerState<FM_Solid,CM_None>::GetRHI());

		// Increment stencil on front-facing zfail, decrement on back-facing zfail.
		RHISetStencilState(TStaticStencilState<
			TRUE,CF_Always,SO_Keep,SO_Increment,SO_Keep,
			TRUE,CF_Always,SO_Keep,SO_Decrement,SO_Keep,
			0xff,0xff
		>::GetRHI());

		// Set the projection vertex shader parameters
		VertexShader->SetParameters(*View,this);

		// Cache the bound shader state
		SetGlobalBoundShaderState(MaskBoundShaderState,GShadowFrustumVertexDeclaration.VertexDeclarationRHI,*VertexShader,NULL,sizeof(FVector));

		// Draw the frustum using the stencil buffer to mask just the pixels which are inside the shadow frustum.
		RHIDrawIndexedPrimitiveUP( PT_TriangleList, 0, 8, 12, GCubeIndices, sizeof(WORD), FrustumVertices, sizeof(FVector));
	}

	if (GUseHiStencil)
	{
		RHIBeginHiStencilPlayback();
	}

	// mask based on backfaces,emissive areas wrt light's modulated shadow
	if( GEngine->bAllowBetterModulatedShadows &&
		!bPreShadow && 
		LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter )
	{
		// clip using alpha ref test (<= 0 are culled)
		RHISetBlendState(TStaticBlendState<BO_Add,BF_One,BF_Zero,BO_Add,BF_Zero,BF_One,CF_Greater,0>::GetRHI());		
		// stencil test passes if != 0 and writes 0 to cull pixels for where we don't want shadow
		RHISetStencilState(TStaticStencilState<
			TRUE,CF_NotEqual,SO_Keep,SO_Keep,SO_Replace,
			FALSE,CF_Always,SO_Keep,SO_Keep,SO_Keep,
			0xff,0xff,0
		>::GetRHI());
		// render the prims iot update stencil
		RenderModShadowPrimitives(View,DepthPriorityGroup,ModShadowReceiverPrimitives);
	}

	// no depth test or writes, solid rasterization w/ back-face culling.
	RHISetDepthState(TStaticDepthState<FALSE,CF_Always>::GetRHI());
	RHISetColorWriteEnable(TRUE);
	RHISetRasterizerState(
		View->bReverseCulling ? TStaticRasterizerState<FM_Solid,CM_CCW>::GetRHI() : TStaticRasterizerState<FM_Solid,CM_CW>::GetRHI());

	// Test stencil for != 0.
	// Note: Writing stencil while testing disables stencil cull on all Nvidia cards! (including RSX) It's better to just clear instead.
	RHISetStencilState(TStaticStencilState<
		TRUE,CF_NotEqual,SO_Keep,SO_Keep,SO_Keep,
		FALSE,CF_Always,SO_Keep,SO_Keep,SO_Keep,
		0xff,0xff,0
		>::GetRHI());

	}	//DPGIndex != SDPG_Foreground

#if SUPPORTS_VSM
	const UBOOL bEnableVSMShadows = LightSceneInfo->ShadowProjectionTechnique == ShadowProjTech_VSM || 
		(GEngine->bEnableVSMShadows && LightSceneInfo->ShadowProjectionTechnique == ShadowProjTech_Default);
#endif //#if SUPPORTS_VSM

	if( LightSceneInfo->LightShadowMode == LightShadow_Modulate ||
		LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter )
	{
		// modulated blending, preserve alpha
		RHISetBlendState(TStaticBlendState<BO_Add,BF_DestColor,BF_Zero,BO_Add,BF_Zero,BF_One>::GetRHI());

#if SUPPORTS_VSM
		if( bEnableVSMShadows )
		{
			// Set the VSM modulated shadow projection shaders.
			TShaderMapRef<FModShadowProjectionVertexShader> ModShadowProjVertexShader(GetGlobalShaderMap());
			FVSMModProjectionPixelShader* VSMModShadowProjPixelShader = LightSceneInfo->GetVSMModProjPixelShader();
			checkSlow(VSMModShadowProjPixelShader);
			ModShadowProjVertexShader->SetParameters(*View,this);
			VSMModShadowProjPixelShader->SetParameters(*View,this);
			RHISetBoundShaderState( LightSceneInfo->GetVSMModProjBoundShaderState());
		}
		else 
#endif //#if SUPPORTS_VSM
		if(ShouldUseBranchingPCF(LightSceneInfo->ShadowProjectionTechnique))
		{

			// Set the Branching PCF modulated shadow projection shaders.
			TShaderMapRef<FModShadowProjectionVertexShader> ModShadowProjVertexShader(GetGlobalShaderMap());
			FBranchingPCFProjectionPixelShaderInterface* BranchingPCFModShadowProjPixelShader = LightSceneInfo->GetBranchingPCFModProjPixelShader();
			checkSlow(BranchingPCFModShadowProjPixelShader);
			
			ModShadowProjVertexShader->SetParameters(*View,this);
			BranchingPCFModShadowProjPixelShader->SetParameters(*View,this);

			SetGlobalBoundShaderState( *LightSceneInfo->GetBranchingPCFModProjBoundShaderState(), GShadowFrustumVertexDeclaration.VertexDeclarationRHI, 
				*ModShadowProjVertexShader, BranchingPCFModShadowProjPixelShader, sizeof(FVector));
		}
		else
		{
			// Set the modulated shadow projection shaders.
			TShaderMapRef<FModShadowProjectionVertexShader> ModShadowProjVertexShader(GetGlobalShaderMap());
			
			FShadowProjectionPixelShaderInterface* ModShadowProjPixelShader = LightSceneInfo->GetModShadowProjPixelShader();
			checkSlow(ModShadowProjPixelShader);

			ModShadowProjVertexShader->SetParameters(*View,this);
			ModShadowProjPixelShader->SetParameters(*View,this);

			SetGlobalBoundShaderState( *LightSceneInfo->GetModShadowProjBoundShaderState(), GShadowFrustumVertexDeclaration.VertexDeclarationRHI, 
				*ModShadowProjVertexShader, ModShadowProjPixelShader, sizeof(FVector));
		}
	}
	else
	{
		//modulated blending, shadows may overlap
		RHISetBlendState(TStaticBlendState<BO_Add,BF_DestColor,BF_Zero>::GetRHI());
	
		// Set the shadow projection vertex shader.
		VertexShader->SetParameters(*View,this);

#if SUPPORTS_VSM
		if( bEnableVSMShadows )
		{
			// VSM shadow projection pixel shader
			TShaderMapRef<FVSMProjectionPixelShader> PixelShaderVSM(GetGlobalShaderMap());
			PixelShaderVSM->SetParameters(*View,this);

			SetGlobalBoundShaderState( ShadowProjectionVSMBoundShaderState, GShadowFrustumVertexDeclaration.VertexDeclarationRHI, 
				*VertexShader, *PixelShaderVSM, sizeof(FVector));
		}
		else 
#endif //#if SUPPORTS_VSM
		if (ShouldUseBranchingPCF(LightSceneInfo->ShadowProjectionTechnique))
		{
			// Branching PCF shadow projection pixel shader
			FShader* BranchingPCFPixelShader = SetBranchingPCFParameters(*View,this,LightSceneInfo->ShadowFilterQuality);

			FGlobalBoundShaderState* CurrentBPCFBoundShaderState = ChooseBPCFBoundShaderState(LightSceneInfo->ShadowFilterQuality, &BranchingPCFLowQualityBoundShaderState, 
				&BranchingPCFMediumQualityBoundShaderState, &BranchingPCFHighQualityBoundShaderState);
			
			SetGlobalBoundShaderState( *CurrentBPCFBoundShaderState, GShadowFrustumVertexDeclaration.VertexDeclarationRHI, 
				*VertexShader, BranchingPCFPixelShader, sizeof(FVector));
		} 
		else
		{
			FShadowProjectionPixelShaderInterface * PixelShader = GetProjPixelShaderRef(LightSceneInfo->ShadowFilterQuality);
			PixelShader->SetParameters(*View,this);

			SetGlobalBoundShaderState( ShadowProjectionBoundShaderState, GShadowFrustumVertexDeclaration.VertexDeclarationRHI, 
				*VertexShader, PixelShader, sizeof(FVector));
		}
	}

	// Draw the frustum using the projection shader..
	RHIDrawIndexedPrimitiveUP( PT_TriangleList, 0, 8, 12, GCubeIndices, sizeof(WORD), FrustumVertices, sizeof(FVector));

	if (GUseHiStencil)
	{
		RHIEndHiStencil();
	}

	// Reset the stencil state.
	RHISetStencilState(TStaticStencilState<>::GetRHI());

	// Clear the stencil buffer to 0.
	RHIClear(FALSE,FColor(0,0,0),FALSE,0,TRUE,0);
}

/**
* Render modulated shadow receiver primitives using the FMeshModShadowDrawingPolicyFactory
*
* @param View - current view to render with
* @param DepthPriorityGroup - current DPG to cull mesh elements based on relevancy
* @param ModShadowPrims - list of primitives to render
* @return TRUE if anything was rendered
*/
UBOOL FProjectedShadowInfo::RenderModShadowPrimitives(const class FViewInfo* View, 
								BYTE DepthPriorityGroup, 
								const TArray<const FPrimitiveSceneInfo*>& ModShadowPrims ) const
{
	UBOOL bDirty=FALSE;

	if( ModShadowPrims.Num() )
	{
		SCOPED_DRAW_EVENT(EventModShadowPrims)(DEC_SCENE_ITEMS,TEXT("Mod Shadow Prims"));

		// For drawing scene prims with dynamic relevance.
		TDynamicPrimitiveDrawer<FMeshModShadowDrawingPolicyFactory> Drawer(View,DepthPriorityGroup,LightSceneInfo,TRUE);

		for(INT PrimitiveIndex = 0;PrimitiveIndex < ModShadowPrims.Num();PrimitiveIndex++)
		{
			const FPrimitiveSceneInfo* PrimitiveSceneInfo = ModShadowPrims(PrimitiveIndex);
			const FPrimitiveViewRelevance& ViewRelevance = View->PrimitiveViewRelevanceMap(PrimitiveSceneInfo->Id);

			// Render dynamic scene prim
			if( ViewRelevance.bDynamicRelevance )
			{	
				Drawer.SetPrimitive(PrimitiveSceneInfo);
				PrimitiveSceneInfo->Proxy->DrawDynamicElements(&Drawer,View,DepthPriorityGroup);
			}
			// Render static scene prim
			if( ViewRelevance.bStaticRelevance )
			{
				// Render static meshes from static scene prim
				for( INT StaticMeshIdx=0; StaticMeshIdx < PrimitiveSceneInfo->StaticMeshes.Num(); StaticMeshIdx++ )
				{
					const FStaticMesh& StaticMesh = PrimitiveSceneInfo->StaticMeshes(StaticMeshIdx);

					bDirty |= FMeshModShadowDrawingPolicyFactory::DrawStaticMesh(
						View,
						LightSceneInfo,
						StaticMesh,
						FALSE,
						TRUE,
						PrimitiveSceneInfo,
						StaticMesh.HitProxyId
						);
				}
			}
		}
		
		// Mark dirty if dynamic drawer rendered
		bDirty |= Drawer.IsDirty();
	}

	return bDirty;
}

void FProjectedShadowInfo::RenderFrustumWireframe(FPrimitiveDrawInterface* PDI) const
{
	// Find the ID of an arbitrary subject primitive to use to color the shadow frustum.
	INT SubjectPrimitiveId = 0;
	if(SubjectPrimitives.Num())
	{
		SubjectPrimitiveId = SubjectPrimitives(0)->Id;
	}

	// Render the wireframe for the frustum derived from ReceiverMatrix.
	DrawFrustumWireframe(
		PDI,
		ReceiverMatrix,
		FColor(FLinearColor::FGetHSV(((SubjectPrimitiveId + LightSceneInfo->Id) * 31) & 255,0,255)),
		SDPG_Foreground
		);
}

void FProjectedShadowInfo::AddSubjectPrimitive(FPrimitiveSceneInfo* PrimitiveSceneInfo)
{
	if(!PrimitiveSceneInfo->StaticMeshes.Num())
	{
		// Add the primitive to the subject primitive list.
		SubjectPrimitives.AddItem(PrimitiveSceneInfo);
	}
	else
	{
		// Add the primitive's static mesh elements to the draw lists.
		for(INT MeshIndex = 0;MeshIndex < PrimitiveSceneInfo->StaticMeshes.Num();MeshIndex++)
		{
			FStaticMesh* StaticMesh = &PrimitiveSceneInfo->StaticMeshes(MeshIndex);
			if ( StaticMesh->CastShadow )
			{
				// Add the static mesh to the shadow's subject draw list.
				SubjectMeshElements.AddMesh(
					StaticMesh,
					FShadowDepthDrawingPolicy::ElementDataType(),
					FShadowDepthDrawingPolicy(StaticMesh->VertexFactory,GetShadowDepthMaterial(StaticMesh->MaterialRenderProxy),this)
					);
			}
		}
	}
}

void FProjectedShadowInfo::AddReceiverPrimitive(FPrimitiveSceneInfo* PrimitiveSceneInfo)
{
	// Add the primitive to the receiver primitive list.
	ReceiverPrimitives.AddItem(PrimitiveSceneInfo);
}

/**
 * @return TRUE if this shadow info has any casting subject prims to render
 */
UBOOL FProjectedShadowInfo::HasSubjectPrims() const
{
	return( SubjectPrimitives.Num() > 0 || SubjectMeshElements.NumMeshes() > 0 );
}

/**
 * Adds current subject primitives to out array.
 *
 * @param OutSubjectPrimitives [out]	Array to add current subject primitives to.
 */
void FProjectedShadowInfo::GetSubjectPrimitives( TArray<const FPrimitiveSceneInfo*>& OutSubjectPrimitives )
{
	OutSubjectPrimitives += SubjectPrimitives;
}

/**
* Adds a primitive to the modulated shadow's receiver list. 
* These are rendered to mask out emissive and backface areas which shouldn't have shadows
* 
* @param PrimitiveSceneInfo - the primitive to add to the list
*/
void FProjectedShadowInfo::AddModShadowReceiverPrimitive(const FPrimitiveSceneInfo* PrimitiveSceneInfo)
{
	ModShadowReceiverPrimitives.AddItem(PrimitiveSceneInfo);
}

/*-----------------------------------------------------------------------------
FSceneRenderer
-----------------------------------------------------------------------------*/

static void DrawWireSphere(FPrimitiveDrawInterface* PDI,FSphere Sphere,const FLinearColor& SphereColor)
{
	DrawCircle( PDI, Sphere, FVector(1,0,0), FVector(0,1,0), SphereColor, Sphere.W, 64, SDPG_World );
	DrawCircle( PDI, Sphere, FVector(1,0,0), FVector(0,0,1), SphereColor, Sphere.W, 64, SDPG_World );
	DrawCircle( PDI, Sphere, FVector(0,1,0), FVector(0,0,1), SphereColor, Sphere.W, 64, SDPG_World );
}

FProjectedShadowInfo* FSceneRenderer::CreateProjectedShadow(FLightPrimitiveInteraction* Interaction,TArray<FProjectedShadowInfo*>& OutPreShadows)
{
	const FPrimitiveSceneInfo* PrimitiveSceneInfo = Interaction->GetPrimitiveSceneInfo();
	const FLightSceneInfo* LightSceneInfo = Interaction->GetLight();
	FProjectedShadowInfo* ProjectedShadowInfo = NULL;

	if(Interaction->GetDynamicShadowType() == DST_Projected && !PrimitiveSceneInfo->ShadowParent)
	{
		// Check if the shadow is visible in any of the views.
		UBOOL bShadowIsPotentiallyVisibleNextFrame = FALSE;
		UBOOL bShadowIsVisibleThisFrame = FALSE;
		UBOOL bSubjectIsVisible = FALSE;
		for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
		{
			const FViewInfo& View = Views(ViewIndex);

			// Compute the subject primitive's view relevance.  Note that the view won't necessarily have it cached,
			// since the primitive might not be visible.
			const FPrimitiveViewRelevance ViewRelevance = PrimitiveSceneInfo->Proxy->GetViewRelevance(&View);

			// Check if the subject primitive's shadow is view relevant.
			const UBOOL bShadowIsViewRelevant = (ViewRelevance.IsRelevant() || ViewRelevance.bShadowRelevance);

			// Check if the shadow and preshadow are occluded.
			const UBOOL bShadowIsOccluded =
				!View.bIgnoreExistingQueries &&
				View.State &&
				((FSceneViewState*)View.State)->IsShadowOccluded(PrimitiveSceneInfo->Component,LightSceneInfo->LightComponent);

			// The shadow is visible if it is view relevant and unoccluded.
			bShadowIsVisibleThisFrame |= (bShadowIsViewRelevant && !bShadowIsOccluded);
			bShadowIsPotentiallyVisibleNextFrame |= bShadowIsViewRelevant;
			
			// Check if the subject is visible this frame.
			const UBOOL bSubjectIsVisibleInThisView = View.PrimitiveVisibilityMap(PrimitiveSceneInfo->Id);
		    bSubjectIsVisible |= bSubjectIsVisibleInThisView;
		}

		if(!bShadowIsVisibleThisFrame && !bShadowIsPotentiallyVisibleNextFrame)
		{
			// Don't setup the shadow info for shadows which don't need to be rendered or occlusion tested.
			return ProjectedShadowInfo;
		}

		// Compute the composite bounds of this group of shadow primitives.
		FBoxSphereBounds Bounds(PrimitiveSceneInfo->Bounds);
		for(FPrimitiveSceneInfo* ShadowChild = PrimitiveSceneInfo->FirstShadowChild;
			ShadowChild;
			ShadowChild = ShadowChild->NextShadowChild
			)
		{
			Bounds = Bounds + ShadowChild->Bounds;
		}

		// Compute the projected shadow initializer for this primitive-light pair.
		FProjectedShadowInitializer ShadowInitializer;
		if(LightSceneInfo->GetProjectedShadowInitializer(Bounds.GetSphere(),ShadowInitializer))
		{
			// Shadowing constants.
			const UINT MinShadowResolution = (LightSceneInfo->MinShadowResolution > 0) ? LightSceneInfo->MinShadowResolution : GSystemSettings.RenderThreadSettings.MinShadowResolution;
			const UINT MaxShadowResolution = (LightSceneInfo->MaxShadowResolution > 0) ? LightSceneInfo->MaxShadowResolution : GSystemSettings.RenderThreadSettings.MaxShadowResolution;

			// Compute the maximum resolution required for the shadow by any view.
			UINT MaxDesiredResolution = 0;
			FLOAT MinElapsedVisibleTime = LightSceneInfo->ModShadowFadeoutTime;
			FLOAT MinElapsedVisChangeTime = LightSceneInfo->ModShadowFadeoutTime;

			for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
			{
				FViewInfo& View = Views(ViewIndex);

				// Determine the amount of shadow buffer resolution to use for the view.
				FVector4 ScreenPosition = View.WorldToScreen(Bounds.Origin);
				FLOAT ScreenRadius = Max(
					View.SizeX / 2.0f * View.ProjectionMatrix.M[0][0],
					View.SizeY / 2.0f * View.ProjectionMatrix.M[1][1]
					) *
					Bounds.SphereRadius /
					Max(ScreenPosition.W,1.0f);

				const UINT ShadowBufferResolution = GSceneRenderTargets.GetShadowDepthTextureResolution();
				MaxDesiredResolution = Max(
					MaxDesiredResolution,
					Clamp<UINT>(
						appTrunc(ScreenRadius * GSystemSettings.ShadowTexelsPerPixel),
						Min(MinShadowResolution,ShadowBufferResolution - SHADOW_BORDER*2),
						Min(MaxShadowResolution - SHADOW_BORDER*2,ShadowBufferResolution - SHADOW_BORDER*2)
						)
					);
				
				// Find the minimum elapsed time in any view since the subject was visible
				MinElapsedVisibleTime = Min(MinElapsedVisibleTime, View.Family->CurrentWorldTime - PrimitiveSceneInfo->LastRenderTime);
				// Find the minimum elapsed time in any view since the subject's visibility changed to true
				MinElapsedVisChangeTime = Min(MinElapsedVisChangeTime, View.Family->CurrentWorldTime - PrimitiveSceneInfo->LastVisibilityChangeTime);
			}

			FLOAT ElapsedTimeFadeFraction = 1.0f;

			// If the light has a positive value set for fade time, then fade the shadow based on the subject's visibility
			if (LightSceneInfo->ModShadowFadeoutTime > KINDA_SMALL_NUMBER)
			{
				if (bSubjectIsVisible)
				{
					// Fade the shadow in the longer the subject is visible
					// Invert the exponent for fading in
					const FLOAT FadeInExponent = 1.0f / Max(0.01f, LightSceneInfo->ModShadowFadeoutExponent);
					// Calculate a fade percent between 0 (completely faded out) and 1 (completely faded in) based on the light's fade time and exponent
					const FLOAT NormalizedFadePercent = appPow(MinElapsedVisChangeTime / LightSceneInfo->ModShadowFadeoutTime, FadeInExponent);
					// Convert the percent to the range [ModShadowStartFadeInPercent, 1]
					const FLOAT CurrentFade = NormalizedFadePercent * (1.0f - Interaction->ModShadowStartFadeInPercent) + Interaction->ModShadowStartFadeInPercent;
					ElapsedTimeFadeFraction = Clamp(CurrentFade, 0.0f, 1.0f);

					// Todo - fix the one-frame glitch when the subject first becomes visible, because LastVisibilityChangeTime hasn't been updated yet

					// Set the percent that fading out will start at as the current fade percent
					// This allows visibility transitions when fading hasn't completed to start from the current fade percent
					Interaction->ModShadowStartFadeOutPercent = ElapsedTimeFadeFraction;
				}
				else
				{
					// Fade the shadow out the longer the subject is not visible
					const FLOAT FadeOutExponent = Max(0.01f, LightSceneInfo->ModShadowFadeoutExponent);
					// Calculate a fade percent between 0 (completely faded in) and 1 (completely faded out) based on the light's fade time and exponent
					const FLOAT NormalizedFadePercent = appPow(MinElapsedVisibleTime / LightSceneInfo->ModShadowFadeoutTime, FadeOutExponent);
					// Convert the percent to the range [0, ModShadowStartFadeOutPercent]
					const FLOAT CurrentFade = Interaction->ModShadowStartFadeOutPercent - Interaction->ModShadowStartFadeOutPercent * NormalizedFadePercent;
					ElapsedTimeFadeFraction = Clamp(CurrentFade, 0.0f, 1.0f);

					// Set the percent that fading in will start at as the current fade percent
					// This allows visibility transitions when fading hasn't completed to start from the current fade percent
					Interaction->ModShadowStartFadeInPercent = ElapsedTimeFadeFraction;
				}
			}

			// Fade the shadow out as it approaches the minimum resolution.
			const FLOAT ShadowResolutionFraction =
				(FLOAT)(Max<UINT>(MaxDesiredResolution - MinShadowResolution,0)) / (FLOAT)(Max<UINT>(MaxShadowResolution - MinShadowResolution,1));

			// Combine fading based on resolution and visibility time
			const FLOAT FadeAlpha = appPow(ShadowResolutionFraction, GEngine->ModShadowFadeDistanceExponent) * ElapsedTimeFadeFraction;

			// Only continue processing the shadow if it hasn't entirely faded away.
			if(FadeAlpha > KINDA_SMALL_NUMBER)
			{
				// Create a projected shadow for this interaction's shadow.
				ProjectedShadowInfo = new FProjectedShadowInfo(
					LightSceneInfo,
					PrimitiveSceneInfo,
					ShadowInitializer,
					FALSE,
					MaxDesiredResolution,
					FadeAlpha
					);
				ProjectedShadows.AddRawItem(ProjectedShadowInfo);

			    // If the subject is visible in at least one view, create a preshadow for static primitives shadowing the subject.
			    FProjectedShadowInfo* ProjectedPreShadowInfo = NULL;
			    if(bSubjectIsVisible)
			    {
				    // Create a projected shadow for this interaction's preshadow.
				    ProjectedPreShadowInfo = new FProjectedShadowInfo(
					    LightSceneInfo,
					    PrimitiveSceneInfo,
					    ShadowInitializer,
						TRUE,
						MaxDesiredResolution / 2,
						FadeAlpha
					    );
				    ProjectedShadows.AddRawItem(ProjectedPreShadowInfo);
				    OutPreShadows.AddItem(ProjectedPreShadowInfo);
			    }
    
			    for(FPrimitiveSceneInfo* ShadowChild = PrimitiveSceneInfo->FirstShadowChild;
				    ShadowChild;
				    ShadowChild = ShadowChild->NextShadowChild
				    )
			    {
				    // Add the subject primitive to the projected shadow.
				    ProjectedShadowInfo->AddSubjectPrimitive(ShadowChild);
    
				    if(ProjectedPreShadowInfo)
				    {
					    // Add the subject primitive to the projected shadow as the receiver.
					    ProjectedPreShadowInfo->AddReceiverPrimitive(ShadowChild);
				    }
			    }
    
			    // Add the subject primitive to the projected shadow.
			    ProjectedShadowInfo->AddSubjectPrimitive(Interaction->GetPrimitiveSceneInfo());
    
			    if(ProjectedPreShadowInfo)
			    {
				    // Add the subject primitive to the projected shadow as the receiver.
				    ProjectedPreShadowInfo->AddReceiverPrimitive(Interaction->GetPrimitiveSceneInfo());
			    }
    
#if STATS
			    // Gather dynamic shadow stats.
			    if( bShouldGatherDynamicShadowStats )
			    {
				    FCombinedShadowStats ShadowStat;
				    ShadowStat.ShadowResolution = ProjectedShadowInfo->Resolution;
				    ProjectedShadowInfo->GetSubjectPrimitives( ShadowStat.SubjectPrimitives );
				    InteractionToDynamicShadowStatsMap.Set( const_cast<FLightPrimitiveInteraction*>(Interaction), ShadowStat );
			    }
#endif
			}
		}
	}
	return ProjectedShadowInfo;
}

void FSceneRenderer::InitDynamicShadows()
{
	SCOPE_CYCLE_COUNTER(STAT_DynamicShadowSetupTime);

	// Pre-allocate for worst case.
	VisibleShadowCastingLightInfos.Empty(Scene->Lights.GetMaxIndex());

	for(TSparseArray<FLightSceneInfoCompact>::TConstIterator LightIt(Scene->Lights);LightIt;++LightIt)
	{
		const FLightSceneInfoCompact& LightSceneInfoCompact = *LightIt;
		const FLightSceneInfo* LightSceneInfo = LightSceneInfoCompact.LightSceneInfo;

		if( LightSceneInfoCompact.bCastDynamicShadow && LightSceneInfoCompact.bProjectedShadows )
		{	
			// see if the light is visible in any view
			UBOOL bIsVisibleInAnyView = FALSE;

			for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
			{
				// View frustums are only checked when lights have visible primitives or have modulated shadows,
				// so we don't need to check for that again here
				bIsVisibleInAnyView = Views(ViewIndex).VisibleLightInfos(LightSceneInfo->Id).bInViewFrustum;
				if (bIsVisibleInAnyView) 
				{
					break;
				}
			}

			if( bIsVisibleInAnyView )
			{
				// Add to array of visible shadow casting lights if there is a view/ DPG that is affected.
				VisibleShadowCastingLightInfos.AddItem( LightSceneInfo );
#if STATS
				// Purely for stats gathering purposes.
				TMap<FProjectedShadowInfo*,const FLightPrimitiveInteraction*> PreShadowToInteractionMap;
#endif
				// Find dynamic primitives which cast a projected shadow.
				TArray<FProjectedShadowInfo*> PreShadows;
				TArray<FProjectedShadowInfo*> SubjectShadows;
				for(FLightPrimitiveInteraction* Interaction = LightSceneInfo->DynamicPrimitiveList;
					Interaction;
					Interaction = Interaction->GetNextPrimitive()
					)
				{
					INT OldPreShadowsNum = PreShadows.Num();
					// Create projected shadow infos and add the one created for the preshadow (if used) to the PreShadows array.
					FProjectedShadowInfo* ProjShadowInfo = CreateProjectedShadow(Interaction,PreShadows);
					// Keep track of the shadows created for each of the dynamic prims
					SubjectShadows.AddItem(ProjShadowInfo);
#if STATS
					// New PreShadow, keep track of mapping to interaction so we can find it again below.
					if( bShouldGatherDynamicShadowStats && OldPreShadowsNum != PreShadows.Num() )
					{
						check( PreShadows.Num() - OldPreShadowsNum == 1 );
						PreShadowToInteractionMap.Set( PreShadows(PreShadows.Num()-1), Interaction );
					}
#endif
				}

				if(PreShadows.Num())
				{
					// Find static primitives which are part of a preshadow.
					for(const FLightPrimitiveInteraction* Interaction = LightSceneInfo->StaticPrimitiveList;
						Interaction;
						Interaction = Interaction->GetNextPrimitive()
						)
					{
						FPrimitiveSceneInfo* PrimitiveSceneInfo = Interaction->GetPrimitiveSceneInfo();
						const FBoxSphereBounds& PrimitiveBounds = PrimitiveSceneInfo->Bounds;

						if(PrimitiveSceneInfo->bCastDynamicShadow)
						{
							for(INT ShadowIndex = 0;ShadowIndex < PreShadows.Num();ShadowIndex++)
							{
								FProjectedShadowInfo* ProjectedShadowInfo = PreShadows(ShadowIndex);

								// Check if this primitive is in the shadow's frustum.
								if(ProjectedShadowInfo->SubjectFrustum.IntersectBox(PrimitiveBounds.Origin,PrimitiveBounds.BoxExtent))
								{
									// Add this primitive to the shadow.
									ProjectedShadowInfo->AddSubjectPrimitive(PrimitiveSceneInfo);

#if STATS
									// Add preshadow primitives to shadow stats if we're gathering.
									if( bShouldGatherDynamicShadowStats )
									{
										const FLightPrimitiveInteraction* OriginalInteraction = PreShadowToInteractionMap.FindRef( ProjectedShadowInfo );
										check( OriginalInteraction );
										FCombinedShadowStats* ShadowStats = InteractionToDynamicShadowStatsMap.Find( const_cast<FLightPrimitiveInteraction*>(OriginalInteraction) );
										check( ShadowStats );
										ShadowStats->PreShadowPrimitives.AddItem( PrimitiveSceneInfo );
									}
#endif
								}
							}
						}
					}
				}

				// Find the set of visible primitives which intersect the shadow frustum. 
				// These prims are used to cull emissive,backface areas for modulated shadows
				if( SubjectShadows.Num() &&
					LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter &&
					GEngine->bAllowBetterModulatedShadows )
				{
					// Iterate over primitives that this light's modulated shadow might affect
					for(const FModShadowPrimitiveInteraction* Interaction = LightSceneInfo->ModShadowPrimitiveList;
						Interaction;
						Interaction = Interaction->GetNextPrimitive()
						)
					{
						FPrimitiveSceneInfo* PrimitiveSceneInfo = Interaction->GetPrimitiveSceneInfo();
						const FBoxSphereBounds& PrimitiveBounds = PrimitiveSceneInfo->Bounds;

						// See if it is visible (ie. not occluded) in any view
						UBOOL bIsPrimitiveVisible = FALSE;
						for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
						{
							const FViewInfo& View = Views(ViewIndex);
							if( View.PrimitiveVisibilityMap(PrimitiveSceneInfo->Id) )
							{
								bIsPrimitiveVisible = TRUE;
								break;
							}
						}
						if( bIsPrimitiveVisible )
						{
							// Iterate over current shadow subjects and see if the primitive intersects 
							// any of their receiver frustums. Add to list of modulated shadow receivers 
							// for the projected shadow if it does
							for(INT ShadowIndex = 0;ShadowIndex < SubjectShadows.Num();ShadowIndex++)
							{
								FProjectedShadowInfo* ProjectedShadowInfo = SubjectShadows(ShadowIndex);
								if( ProjectedShadowInfo && 
									ProjectedShadowInfo->ReceiverFrustum.IntersectBox(PrimitiveBounds.Origin,PrimitiveBounds.BoxExtent))
								{								
									ProjectedShadowInfo->AddModShadowReceiverPrimitive(PrimitiveSceneInfo);
								}
							}
						}
					}
				}

			}
		}
	}

	// Initialize the views' ShadowVisibilityMaps and remove shadows without subjects.
	for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
	{
		FViewInfo& View = Views(ViewIndex);

		View.ShadowVisibilityMap = FBitArray(FALSE,ProjectedShadows.Num());
		for( INT ShadowIndex=0; ShadowIndex<ProjectedShadows.Num(); ShadowIndex++ )
		{
			const FProjectedShadowInfo& ProjectedShadowInfo = ProjectedShadows(ShadowIndex);
			
			// Only operate on shadows with subjects.
			if( ProjectedShadowInfo.HasSubjectPrims() )
			{
				// Compute the subject primitive's view relevance.  Note that the view won't necessarily have it cached,
				// since the primitive might not be visible.
				const FPrimitiveViewRelevance ViewRelevance = ProjectedShadowInfo.SubjectSceneInfo->Proxy->GetViewRelevance(&View);

				// Check if the subject primitive's shadow is view relevant.
				const UBOOL bShadowIsViewRelevant = (ViewRelevance.IsRelevant() || ViewRelevance.bShadowRelevance);

				// Check if the shadow and preshadow are occluded.
				const UBOOL bShadowIsOccluded =
					!View.bIgnoreExistingQueries &&
					View.State &&
					((FSceneViewState*)View.State)->IsShadowOccluded(ProjectedShadowInfo.SubjectSceneInfo->Component,ProjectedShadowInfo.LightSceneInfo->LightComponent);

				// The shadow is visible if it is view relevant and unoccluded.
				View.ShadowVisibilityMap(ShadowIndex) = bShadowIsViewRelevant && !bShadowIsOccluded;

				// Draw the shadow frustum.
				if((ViewFamily.ShowFlags & SHOW_ShadowFrustums) && bShadowIsViewRelevant && !bShadowIsOccluded && !ProjectedShadowInfo.bPreShadow)
				{
					FViewElementPDI ShadowFrustumPDI(&Views(ViewIndex),NULL);
					ProjectedShadowInfo.RenderFrustumWireframe(&ShadowFrustumPDI);
				}
			}
			// Remove shadow if it has no subjects.
			else
			{
				// Decrement shadow index as we're removing current. We can't iterate in reverse as shadow
				// visibility map uses indices.
				ProjectedShadows.Remove( ShadowIndex-- );
			}
		}
	}
}
	 
/**
 * Used by RenderLights to figure out if projected shadows need to be rendered to the attenuation buffer.
 *
 * @param LightSceneInfo Represents the current light
 * @return TRUE if anything needs to be rendered
 */
UBOOL FSceneRenderer::CheckForProjectedShadows( const FLightSceneInfo* LightSceneInfo, UINT DPGIndex )
{
	// Find the projected shadows cast by this light.
	for(INT ShadowIndex = 0;ShadowIndex < ProjectedShadows.Num();ShadowIndex++)
	{
		FProjectedShadowInfo* ProjectedShadowInfo = &ProjectedShadows(ShadowIndex);
		if(ProjectedShadowInfo->LightSceneInfo == LightSceneInfo)
		{
			// Check that the shadow is visible in at least one view before rendering it.
			UBOOL bShadowIsVisible = FALSE;
			for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
			{
				const FViewInfo& View = Views(ViewIndex);
				FPrimitiveViewRelevance ViewRel = ProjectedShadowInfo->SubjectSceneInfo->Proxy->GetViewRelevance(&View);
				bShadowIsVisible |= (ViewRel.GetDPG(DPGIndex) && View.ShadowVisibilityMap(ShadowIndex));
			}

			if(bShadowIsVisible)
			{
				return TRUE;
			}
		}
	}
	return FALSE;
}
	 
/**
 * Used by RenderLights to render shadows to the attenuation buffer.
 *
 * @param LightSceneInfo Represents the current light
 * @return TRUE if anything got rendered
 */
UBOOL FSceneRenderer::RenderProjectedShadows( const FLightSceneInfo* LightSceneInfo, UINT DPGIndex )
{
	SCOPE_CYCLE_COUNTER(STAT_ProjectedShadowDrawTime);

	UBOOL bAttenuationBufferDirty = FALSE;

	// Find the projected shadows cast by this light.
	TArray<FProjectedShadowInfo*> Shadows;
	for(INT ShadowIndex = 0;ShadowIndex < ProjectedShadows.Num();ShadowIndex++)
	{
		FProjectedShadowInfo* ProjectedShadowInfo = &ProjectedShadows(ShadowIndex);
		if(ProjectedShadowInfo->LightSceneInfo == LightSceneInfo)
		{
			// Check that the shadow is visible in at least one view before rendering it.
			UBOOL bShadowIsVisible = FALSE;
			for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
			{
				const FViewInfo& View = Views(ViewIndex);
				FPrimitiveViewRelevance ViewRel = ProjectedShadowInfo->SubjectSceneInfo->Proxy->GetViewRelevance(&View);
				bShadowIsVisible |= (ViewRel.GetDPG(DPGIndex) && View.ShadowVisibilityMap(ShadowIndex));
			}

			if(bShadowIsVisible)
			{
				// Add the shadow to the list of visible shadows cast by this light.
				INC_DWORD_STAT(STAT_ProjectedShadows);
				Shadows.AddItem(ProjectedShadowInfo);
			}
		}
	}

	// Sort the projected shadows by resolution.
	Sort<USE_COMPARE_POINTER(FProjectedShadowInfo,ShadowRendering)>(&Shadows(0),Shadows.Num());

	INT PassNumber			= 0;
	INT NumShadowsRendered	= 0;
	while(NumShadowsRendered < Shadows.Num())
	{
		INT NumAllocatedShadows = 0;

		// Allocate shadow texture space to the shadows.
		const UINT ShadowBufferResolution = GSceneRenderTargets.GetShadowDepthTextureResolution();
		FTextureLayout ShadowLayout(1,1,ShadowBufferResolution,ShadowBufferResolution);
		for(INT ShadowIndex = 0;ShadowIndex < Shadows.Num();ShadowIndex++)
		{
			FProjectedShadowInfo* ProjectedShadowInfo = Shadows(ShadowIndex);
			if(!ProjectedShadowInfo->bRendered)
			{
				if(ShadowLayout.AddElement(
					&ProjectedShadowInfo->X,
					&ProjectedShadowInfo->Y,
					ProjectedShadowInfo->Resolution + SHADOW_BORDER*2,
					ProjectedShadowInfo->Resolution + SHADOW_BORDER*2
					))
				{
					ProjectedShadowInfo->bAllocated = TRUE;
					NumAllocatedShadows++;
#if STATS
					// Keep track of pass number.
					if( bShouldGatherDynamicShadowStats )
					{
						// Disregard passes used to render preshadow as those are taken into account by shadow subject rendering and we wouldn't
						// be able to find the interaction.
						if( !ProjectedShadowInfo->bPreShadow )
						{
							// Brute force find the matching interaction. This is SLOW but fast enough.
							FCombinedShadowStats* ShadowStats = NULL;
							for( TMap<FLightPrimitiveInteraction*,FCombinedShadowStats>::TIterator It(InteractionToDynamicShadowStatsMap); It; ++It )
							{
								FLightPrimitiveInteraction* Interaction = It.Key();
								if( Interaction->GetLight() == LightSceneInfo 
								&&	Interaction->GetPrimitiveSceneInfo() == ProjectedShadowInfo->SubjectSceneInfo )
								{
									// Found a match, keep track of address. This is only safe as we are not modifying the TMap below.
									ShadowStats = &It.Value();
								}
							}
							check( ShadowStats );
							// Keep track of pass number.
							ShadowStats->ShadowPassNumber = PassNumber;
						}
					}
#endif
				}
			}
		}

		// Abort if we encounter a shadow that doesn't fit in the render target.
		if(!NumAllocatedShadows)
		{
			break;
		}

#if SUPPORTS_VSM
		const UBOOL bEnableVSMShadows = LightSceneInfo->ShadowProjectionTechnique == ShadowProjTech_VSM || 
			(GEngine->bEnableVSMShadows && LightSceneInfo->ShadowProjectionTechnique == ShadowProjTech_Default);
#else
		const UBOOL bEnableVSMShadows = FALSE;
#endif //#if SUPPORTS_VSM

		// Render the shadow depths.
		{
			SCOPED_DRAW_EVENT(EventShadowDepths)(DEC_SCENE_ITEMS,TEXT("Shadow Depths"));
			
			GSceneRenderTargets.BeginRenderingShadowDepth();			

#if 0 // XBOX
			if( DPGIndex == SDPG_Foreground &&
				!bEnableVSMShadows )
			{
				// Hack for rendering shadows from foreground objects onto the world.
				// Clear entire contents of depth texture since we may need to sample from outside of shadow info bounds
				RHIClear(FALSE,FLinearColor::White,TRUE,1.0f,FALSE,0);                
			}
#endif

			// keep track of the max RECT needed for resolving the variance surface	
			FResolveParams ResolveParams;
			ResolveParams.X1 = 0;
			ResolveParams.Y1 = 0;
			UBOOL bResolveParamsInit=FALSE;
			// render depth for each shadow
			for(INT ShadowIndex = 0;ShadowIndex < Shadows.Num();ShadowIndex++)
			{
				FProjectedShadowInfo* ProjectedShadowInfo = Shadows(ShadowIndex);
				if(ProjectedShadowInfo->bAllocated)
				{
					ProjectedShadowInfo->RenderDepth( this, DPGIndex);

					// init values
					if( !bResolveParamsInit )
					{
						ResolveParams.X2 = ProjectedShadowInfo->X + ProjectedShadowInfo->Resolution + SHADOW_BORDER*2;
						ResolveParams.Y2 = ProjectedShadowInfo->Y + ProjectedShadowInfo->Resolution + SHADOW_BORDER*2;
						bResolveParamsInit=TRUE;
					}
					// keep track of max extents
					else 
					{
						ResolveParams.X2 = Max<UINT>(ProjectedShadowInfo->X + ProjectedShadowInfo->Resolution + SHADOW_BORDER*2,ResolveParams.X2);
						ResolveParams.Y2 = Max<UINT>(ProjectedShadowInfo->Y + ProjectedShadowInfo->Resolution + SHADOW_BORDER*2,ResolveParams.Y2);
					}
				}
			}
			if( DPGIndex == SDPG_Foreground )
			{
				// for the foreground case we need the entire buffer to always be resolved
				GSceneRenderTargets.FinishRenderingShadowDepth(FResolveParams());
			}
			else
			{
				// only resolve the portion of the shadow buffer that we rendered to
				GSceneRenderTargets.FinishRenderingShadowDepth(ResolveParams);
			}
		}

#if SUPPORTS_VSM
		// Render shadow variance 
		if( bEnableVSMShadows )
		{	
			SCOPED_DRAW_EVENT(EventShadowVariance)(DEC_SCENE_ITEMS,TEXT("Shadow Variance"));

			RenderShadowVariance(this,Shadows,DPGIndex);
		}
#endif //#if SUPPORTS_VSM

		// Render the shadow projections.
		{
			SCOPED_DRAW_EVENT(EventShadowProj)(DEC_SCENE_ITEMS,TEXT("Shadow Projection"));

			if( LightSceneInfo->LightShadowMode == LightShadow_Modulate ||
				LightSceneInfo->LightShadowMode == LightShadow_ModulateBetter )
			{
				GSceneRenderTargets.BeginRenderingSceneColor(FALSE);
			}
			else
			{
				GSceneRenderTargets.BeginRenderingLightAttenuation();
			}

			for(INT ViewIndex = 0;ViewIndex < Views.Num();ViewIndex++)
			{
				SCOPED_DRAW_EVENT(EventView)(DEC_SCENE_ITEMS,TEXT("View%d"),ViewIndex);

				const FViewInfo& View = Views(ViewIndex);

				// Set the device viewport for the view.
				RHISetViewport(View.RenderTargetX,View.RenderTargetY,0.0f,View.RenderTargetX + View.RenderTargetSizeX,View.RenderTargetY + View.RenderTargetSizeY,1.0f);
				RHISetViewParameters( &View, View.ViewProjectionMatrix, View.ViewOrigin );

				// Set the light's scissor rectangle.
				LightSceneInfo->SetScissorRect(&View);

				// Project the shadow depth buffers onto the scene.
				for(INT ShadowIndex = 0;ShadowIndex < Shadows.Num();ShadowIndex++)
				{
					FProjectedShadowInfo* ProjectedShadowInfo = Shadows(ShadowIndex);
					if(ProjectedShadowInfo->bAllocated)
					{
						// Only project the shadow in its subject's DPG.
						ProjectedShadowInfo->RenderProjection( &View, DPGIndex);
					}
				}

				// Reset the scissor rectangle.
				RHISetScissorRect(FALSE,0,0,0,0);
			}

			// Mark and count the rendered shadows.
			for(INT ShadowIndex = 0;ShadowIndex < Shadows.Num();ShadowIndex++)
			{
				FProjectedShadowInfo* ProjectedShadowInfo = Shadows(ShadowIndex);
				if(ProjectedShadowInfo->bAllocated)
				{
					ProjectedShadowInfo->bAllocated = FALSE;
					ProjectedShadowInfo->bRendered = TRUE;
					NumShadowsRendered++;
				}
			}

			// Mark the attenuation buffer as dirty.
			bAttenuationBufferDirty = TRUE;
		}

		// Increment pass number used by stats.
		PassNumber++;
	}
	return bAttenuationBufferDirty;
}

/*-----------------------------------------------------------------------------
	FMeshModShadowDrawingPolicy
-----------------------------------------------------------------------------*/

//** modulated shadow mesh attenuation shader implementations */
IMPLEMENT_MATERIAL_SHADER_TYPE(,FModShadowMeshVertexShader,TEXT("ModShadowMeshAttenuationVS"),TEXT("Main"),SF_Vertex,0,0);
IMPLEMENT_MATERIAL_SHADER_TYPE(,FModShadowMeshPixelShader,TEXT("ModShadowMeshAttenuationPS"),TEXT("Main"),SF_Pixel,0,0);

/**
* Constructor
* @param InIndexBuffer - index buffer for rendering
* @param InVertexFactory - vertex factory for rendering
* @param InMaterialRenderProxy - material instance for rendering
* @param InLight - info about light casting a shadow on this mesh
*/
FMeshModShadowDrawingPolicy::FMeshModShadowDrawingPolicy(
	const FVertexFactory* InVertexFactory,
	const FMaterialRenderProxy* InMaterialRenderProxy,
	const FLightSceneInfo* InLight )
	:	FMeshDrawingPolicy(InVertexFactory,InMaterialRenderProxy)
	,	Light(InLight)
{
	const FMaterial* MaterialResource = InMaterialRenderProxy->GetMaterial();
	VertexShader = MaterialResource->GetShader<FModShadowMeshVertexShader>(InVertexFactory->GetType());
	PixelShader = MaterialResource->GetShader<FModShadowMeshPixelShader>(InVertexFactory->GetType());
}

/**
* Match two draw policies
* @param Other - draw policy to compare
* @return TRUE if the draw policies are a match
*/
UBOOL FMeshModShadowDrawingPolicy::Matches(const FMeshModShadowDrawingPolicy& Other) const
{
	return	VertexShader == Other.VertexShader &&
			PixelShader == Other.PixelShader &&
			Light == Other.Light &&
			FMeshDrawingPolicy::Matches(Other);
}

/**
* Executes the draw commands which can be shared between any meshes using this drawer.
* @param CI - The command interface to execute the draw commands on.
* @param View - The view of the scene being drawn.
*/
void FMeshModShadowDrawingPolicy::DrawShared(const FSceneView* View,FBoundShaderStateRHIParamRef BoundShaderState) const
{
	// Set the material shader parameters for the material instance
	VertexShader->SetParameters(VertexFactory,MaterialRenderProxy,View);
	PixelShader->SetParameters(VertexFactory,MaterialRenderProxy,View);

	// Set shared mesh resources
	FMeshDrawingPolicy::DrawShared(View);

	// Set the actual shader & vertex declaration state
	RHISetBoundShaderState( BoundShaderState);
}

/** 
* Create bound shader state using the vertex decl from the mesh draw policy
* as well as the shaders needed to draw the mesh
* @param DynamicStride - optional stride for dynamic vertex data
* @return new bound shader state object
*/
FBoundShaderStateRHIRef FMeshModShadowDrawingPolicy::CreateBoundShaderState(DWORD DynamicStride)
{
	FVertexDeclarationRHIParamRef VertexDeclaration;
	DWORD StreamStrides[MaxVertexElementCount];

	FMeshDrawingPolicy::GetVertexDeclarationInfo(VertexDeclaration, StreamStrides);
	if (DynamicStride)
	{
		StreamStrides[0] = DynamicStride;
	}

	return RHICreateBoundShaderState(VertexDeclaration, StreamStrides, VertexShader->GetVertexShader(), PixelShader->GetPixelShader());

}

INT Compare(const FMeshModShadowDrawingPolicy& A,const FMeshModShadowDrawingPolicy& B)
{
	COMPAREDRAWINGPOLICYMEMBERS(VertexShader);
	COMPAREDRAWINGPOLICYMEMBERS(PixelShader);
	COMPAREDRAWINGPOLICYMEMBERS(VertexFactory);
	COMPAREDRAWINGPOLICYMEMBERS(MaterialRenderProxy);
	return 0;
}

/** A logical exclusive or function. */
static UBOOL XOR(UBOOL A,UBOOL B)
{
	return (A && !B) || (!A && B);
}

/**
* Sets the render states for drawing a mesh.
* @param PrimitiveSceneInfo - The primitive drawing the dynamic mesh.  If this is a view element, this will be NULL.
* @param Mesh - mesh element with data needed for rendering
* @param ElementData - context specific data for mesh rendering
*/
void FMeshModShadowDrawingPolicy::SetMeshRenderState(
	const FSceneView& View,
	const FPrimitiveSceneInfo* PrimitiveSceneInfo,
	const FMeshElement& Mesh,
	UBOOL bBackFace,
	const ElementDataType& ElementData
	) const
{
	// set light position
	if( Light->LightType == LightType_Directional )
	{
		const FLOAT BigNumber = 10000.f;
		FVector LightPosition = Light->GetDirection().SafeNormal() * (-BigNumber) + Mesh.LocalToWorld.GetOrigin();
		VertexShader->SetLightPosition(VertexShader,FVector4(LightPosition,1.0f));
	}
	else
	{
		VertexShader->SetLightPosition(VertexShader,FVector4(Light->GetOrigin(),1.0f));
	}

	// Set transforms
	VertexShader->SetMesh(Mesh,View);
	PixelShader->SetMesh(Mesh,View,bBackFace);

	// Set rasterizer state.
	const FRasterizerStateInitializerRHI Initializer = {
		FM_Solid,
		IsTwoSided() ? CM_None : (XOR( XOR(View.bReverseCulling,bBackFace), Mesh.ReverseCulling) ? CM_CCW : CM_CW),
		Mesh.DepthBias,
		Mesh.SlopeScaleDepthBias
	};
	RHISetRasterizerStateImmediate( Initializer);
}

/*-----------------------------------------------------------------------------
	FMeshModShadowDrawingPolicyFactory
-----------------------------------------------------------------------------*/

/**
* Render a dynamic mesh using the mod shadow mesh mesh draw policy 
*
* @return TRUE if the mesh rendered
*/
UBOOL FMeshModShadowDrawingPolicyFactory::DrawDynamicMesh(
	const FSceneView& View,
	const FLightSceneInfo* Light,
	const FMeshElement& Mesh,
	UBOOL bBackFace,
	UBOOL bPreFog,
	const FPrimitiveSceneInfo* PrimitiveSceneInfo,
	FHitProxyId HitProxyId
	)
{
	UBOOL bDirty=FALSE;
	if( !bBackFace && 
		!Mesh.IsTranslucent() &&  
		Mesh.MaterialRenderProxy && 
		Mesh.MaterialRenderProxy->GetMaterial() && 
		Mesh.MaterialRenderProxy->GetMaterial()->GetLightingModel() != MLM_Unlit )
	{
		FMeshModShadowDrawingPolicy DrawingPolicy(Mesh.VertexFactory, Mesh.MaterialRenderProxy,Light);
		DrawingPolicy.DrawShared(&View, DrawingPolicy.CreateBoundShaderState(Mesh.GetDynamicVertexStride()));
		DrawingPolicy.SetMeshRenderState(View, PrimitiveSceneInfo, Mesh, bBackFace, FMeshDrawingPolicy::ElementDataType());
		DrawingPolicy.DrawMesh(Mesh);
		bDirty = TRUE;
	}
	return bDirty;
}

/**
* Render a static mesh using the mod shadow mesh mesh draw policy 
*
* @return TRUE if the mesh rendered
*/
UBOOL FMeshModShadowDrawingPolicyFactory::DrawStaticMesh(
	const FSceneView* View,
	const FLightSceneInfo* Light,
	const FStaticMesh& Mesh,
	UBOOL bBackFace,
	UBOOL bPreFog,
	const FPrimitiveSceneInfo* PrimitiveSceneInfo,
	FHitProxyId HitProxyId
	)
{
	UBOOL bDirty=FALSE;
	if( !bBackFace && 
		!Mesh.IsTranslucent() &&  
		Mesh.MaterialRenderProxy && 
		Mesh.MaterialRenderProxy->GetMaterial() && 
		Mesh.MaterialRenderProxy->GetMaterial()->GetLightingModel() != MLM_Unlit )
	{
		FMeshModShadowDrawingPolicy DrawingPolicy(Mesh.VertexFactory, Mesh.MaterialRenderProxy,Light);
		DrawingPolicy.DrawShared(View, DrawingPolicy.CreateBoundShaderState());
		DrawingPolicy.SetMeshRenderState(*View, PrimitiveSceneInfo, Mesh, bBackFace, FMeshDrawingPolicy::ElementDataType());
		DrawingPolicy.DrawMesh(Mesh);
		bDirty = TRUE;
	}
	return bDirty;
}

/**
* Skip materials which are not lit or don't use opaque/masked blending 
* since these shouldn't be affected by the shadow
*
* @param MaterialRenderProxy - current material proxy being rendered for a mesh element
* @return TRUE if the material should be ignored
*/
UBOOL FMeshModShadowDrawingPolicyFactory::IsMaterialIgnored(const FMaterialRenderProxy* MaterialRenderProxy)
{
	return	MaterialRenderProxy && 
			(IsTranslucentBlendMode(MaterialRenderProxy->GetMaterial()->GetBlendMode()) ||
			MaterialRenderProxy->GetMaterial()->GetLightingModel() == MLM_Unlit);

}


