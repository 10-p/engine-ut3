/*=============================================================================
	SphericalHarmonicLightComponent.cpp: SphericalHarmonicLightComponent implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"
#include "LightRendering.h"

IMPLEMENT_CLASS(USphericalHarmonicLightComponent);

/** A set of cubemap textures containing the spherical harmonic basis function values. */
class FSHBasisCubeTextures : public FRenderResource
{
public:

	TArray<FTextureCubeRHIRef> Textures;

	// FRenderResource interface.
	virtual void InitRHI()
	{
		// A lookup table mapping face to the 3D coordinates of the face on a 2x2x2 cube at the origin.
		static const FVector FaceBases[6][3] =
		{
			{ FVector(+1,+1,+1), FVector(+0,+0,-2), FVector(+0,-2,+0) },
			{ FVector(-1,+1,-1), FVector(+0,+0,+2), FVector(+0,-2,+0) },
			{ FVector(-1,+1,-1), FVector(+2,+0,+0), FVector(+0,+0,+2) },
			{ FVector(-1,-1,+1), FVector(+2,+0,+0), FVector(+0,+0,-2) },
			{ FVector(-1,+1,+1), FVector(+2,+0,+0), FVector(+0,-2,+0) },
			{ FVector(+1,+1,-1), FVector(-2,+0,+0), FVector(+0,-2,+0) }
		};

		// The parameters used to create the textures.
		static const UINT Size = 64;
		static const UINT NumMips = appCeilLogTwo(Size);
		static const FLOAT Scale = 255.0f / 2.0f;
		static const FLOAT Bias = 1.0f;

		for(INT BasisIndex = 1;BasisIndex < MAX_SH_BASIS;BasisIndex += 4)
		{
			// Create the texture and add it to the array.
			FTextureCubeRHIRef TextureRHI = RHICreateTextureCube(Size,PF_A8R8G8B8,NumMips,TexCreate_Uncooked,NULL);
			Textures.AddItem(TextureRHI);

			for(UINT FaceIndex = 0;FaceIndex < 6;FaceIndex++)
			{
				for(UINT MipIndex = 0;MipIndex < NumMips;MipIndex++)
				{
					const UINT MipWidth = Max<UINT>(Size >> MipIndex,1);
					const UINT MipHeight = Max<UINT>(Size >> MipIndex,1);
					const FVector FaceTexelX = FaceBases[FaceIndex][1] / (MipWidth - 1);
					const FVector FaceTexelY = FaceBases[FaceIndex][2] / (MipHeight - 1);

					// Lock the cube-map face mip-map.
					UINT StrideY = 0;
					void* Data = RHILockTextureCubeFace(TextureRHI,FaceIndex,MipIndex,TRUE,StrideY,FALSE);

					for(UINT Y = 0;Y < MipHeight;Y++)
					{
						FColor*	DestColor = (FColor*) (((BYTE*)Data) + Y * StrideY);

						for(UINT X = 0;X < MipWidth;X++)
						{
							// Compute the SH basis value for the direction this texel represents.
							const FVector FaceTexelPosition = FaceBases[FaceIndex][0] + FaceTexelX * X + FaceTexelY * Y;
							const FSHVector SH = SHBasisFunction(FaceTexelPosition.SafeNormal());

							// Quantize and write the SH basis values to the texture data.
							*DestColor++ = FColor(
								(BasisIndex + 0) >= MAX_SH_BASIS ? 128 : Clamp<INT>(appTrunc((SH.V[BasisIndex + 0] + Bias) * Scale),0,255),
								(BasisIndex + 1) >= MAX_SH_BASIS ? 128 : Clamp<INT>(appTrunc((SH.V[BasisIndex + 1] + Bias) * Scale),0,255),
								(BasisIndex + 2) >= MAX_SH_BASIS ? 128 : Clamp<INT>(appTrunc((SH.V[BasisIndex + 2] + Bias) * Scale),0,255),
								(BasisIndex + 3) >= MAX_SH_BASIS ? 128 : Clamp<INT>(appTrunc((SH.V[BasisIndex + 3] + Bias) * Scale),0,255)
								);
						}
					}

					// Unlock the cube-map face mip-map.
					RHIUnlockTextureCubeFace(TextureRHI,FaceIndex,MipIndex,FALSE);
				}
			}
		}
	}
	virtual void ReleaseRHI()
	{
		Textures.Empty();
	}
};

/** The global set of SH basis cubemaps. */
static TGlobalResource<FSHBasisCubeTextures> GSHBasisCubeTextures;

/**
 * The SH light policy for TMeshLightingDrawingPolicy.
 */
class FSphericalHarmonicLightPolicy
{
public:
	typedef class FSphericalHarmonicLightSceneInfo SceneInfoType;
	class VertexParametersType
	{
	public:
		void Bind(const FShaderParameterMap& ParameterMap)
		{
		}
		void SetLight(FShader* VertexShader,const SceneInfoType* Light) const
		{
		}
		void Serialize(FArchive& Ar)
		{
		}
	};
	class PixelParametersType
	{
	public:
		void Bind(const FShaderParameterMap& ParameterMap)
		{
			WorldIncidentLightingParameter.Bind(ParameterMap,TEXT("WorldIncidentLighting"),TRUE);
			SHBasisCubeTexturesParameter.Bind(ParameterMap,TEXT("SHBasisCubeTextures"),TRUE);
		}
		void SetLight(FShader* PixelShader,const SceneInfoType* Light) const;
		void Serialize(FArchive& Ar)
		{
			Ar << WorldIncidentLightingParameter;
			Ar << SHBasisCubeTexturesParameter;
		}

	private:
		FShaderParameter WorldIncidentLightingParameter;
		FShaderResourceParameter SHBasisCubeTexturesParameter;
	};

	static UBOOL ShouldCacheStaticLightingShaders()
	{
		return FALSE;
	}
};

IMPLEMENT_SHADOWLESS_LIGHT_SHADER_TYPE(FSphericalHarmonicLightPolicy,TEXT("SphericalHarmonicLightVertexShader"),TEXT("SphericalHarmonicLightPixelShader"),0,0)

/**
 * The scene info for a directional light.
 */
class FSphericalHarmonicLightSceneInfo : public FLightSceneInfo
{
public:

	/** Colored SH coefficients for the light intensity, parameterized by the world-space incident angle. */
	FSHVectorRGB WorldSpaceIncidentLighting;

	/** Initialization constructor. */
	FSphericalHarmonicLightSceneInfo(const USphericalHarmonicLightComponent* Component)
	:	FLightSceneInfo(Component)
	,	WorldSpaceIncidentLighting(Component->WorldSpaceIncidentLighting)
	{}

	// FLightSceneInfo interface.
	virtual UBOOL GetProjectedShadowInitializer(const FSphere& SubjectBoundingSphere,FProjectedShadowInitializer& OutInitializer) const
	{
		return FALSE;
	}
	virtual const FLightSceneDPGInfoInterface* GetDPGInfo(UINT DPGIndex) const
	{
		check(DPGIndex < SDPG_MAX_SceneRender);
		return &DPGInfos[DPGIndex];
	}
	virtual FLightSceneDPGInfoInterface* GetDPGInfo(UINT DPGIndex)
	{
		check(DPGIndex < SDPG_MAX_SceneRender);
		return &DPGInfos[DPGIndex];
	}

	virtual class FShadowProjectionPixelShaderInterface* GetModShadowProjPixelShader() const
	{
		return NULL;
	}
	virtual class FBranchingPCFProjectionPixelShaderInterface* GetBranchingPCFModProjPixelShader() const
	{
		return NULL;
	} 
	virtual class FModShadowVolumePixelShader* GetModShadowVolumeShader() const
	{
		return NULL;
	}
	virtual FGlobalBoundShaderState* GetModShadowProjBoundShaderState() const
	{
		return NULL;
	}
	virtual FGlobalBoundShaderState* GetBranchingPCFModProjBoundShaderState() const
	{
		return NULL;
	}
	virtual FBoundShaderStateRHIParamRef GetModShadowVolumeBoundShaderState() const
	{
		static FBoundShaderStateRHIRef NullBoundShaderState;
		return NullBoundShaderState;
	}
#if SUPPORTS_VSM
	virtual class FVSMModProjectionPixelShader* GetVSMModProjPixelShader() const
	{
		return NULL;
	}
	virtual FBoundShaderStateRHIParamRef GetVSMModProjBoundShaderState() const
	{
		static FBoundShaderStateRHIRef NullBoundShaderState;
		return NullBoundShaderState;
	}
#endif

private:

	/** The DPG info for the SH light. */
	TLightSceneDPGInfo<FSphericalHarmonicLightPolicy> DPGInfos[SDPG_MAX_SceneRender];
};

void FSphericalHarmonicLightPolicy::PixelParametersType::SetLight(FShader* PixelShader,const SceneInfoType* Light) const
{
	// Apply windowing to incident lighting to reduce the Gibbs phenomena "ringing".
	static const FLOAT WindowSize = 3.0f;
	FSHVectorRGB WindowedWorldSpaceIncidentLightingSH = Light->WorldSpaceIncidentLighting;
	for(INT L = 1;L < MAX_SH_ORDER;L++)
	{
		const FLOAT BandScale = Square(appCos(PI / 2.0f * ((FLOAT)L / WindowSize)));
		for(INT M = -L;M <= +L;M++)
		{
			WindowedWorldSpaceIncidentLightingSH.R.V[L * (L + 1) + M] *= BandScale;
			WindowedWorldSpaceIncidentLightingSH.G.V[L * (L + 1) + M] *= BandScale;
			WindowedWorldSpaceIncidentLightingSH.B.V[L * (L + 1) + M] *= BandScale;
		}
	}

	// Pack the incident lighting SH coefficients into an array in the format expected by the shader:
	// The first float4 contains the RGB constant term.
	// The next NUM_SH_VECTORS float4s contain the coefficients for the red component of the incident lighting.
	// The next NUM_SH_VECTORS float4s contain the coefficients for the green component of the incident lighting.
	// The next NUM_SH_VECTORS float4s contain the coefficients for the blue component of the incident lighting.
	enum { NUM_SH_VECTORS = (MAX_SH_BASIS - 1 + 3) / 4 };
	FLOAT PackedWorldSpaceIncidentLightingSH[4 + NUM_SH_VECTORS * 4 * 3];
	PackedWorldSpaceIncidentLightingSH[0] = WindowedWorldSpaceIncidentLightingSH.R.V[0];
	PackedWorldSpaceIncidentLightingSH[1] = WindowedWorldSpaceIncidentLightingSH.G.V[0];
	PackedWorldSpaceIncidentLightingSH[2] = WindowedWorldSpaceIncidentLightingSH.B.V[0];
	PackedWorldSpaceIncidentLightingSH[3] = 0.0f;
	for(INT BasisIndex = 1;BasisIndex < MAX_SH_BASIS;BasisIndex++)
	{
		PackedWorldSpaceIncidentLightingSH[4 + 0 * NUM_SH_VECTORS * 4 + BasisIndex - 1] = WindowedWorldSpaceIncidentLightingSH.R.V[BasisIndex];
		PackedWorldSpaceIncidentLightingSH[4 + 1 * NUM_SH_VECTORS * 4 + BasisIndex - 1] = WindowedWorldSpaceIncidentLightingSH.G.V[BasisIndex];
		PackedWorldSpaceIncidentLightingSH[4 + 2 * NUM_SH_VECTORS * 4 + BasisIndex - 1] = WindowedWorldSpaceIncidentLightingSH.B.V[BasisIndex];
	}

	SetPixelShaderValues(
		PixelShader->GetPixelShader(),
		WorldIncidentLightingParameter,
		PackedWorldSpaceIncidentLightingSH,
		ARRAY_COUNT(PackedWorldSpaceIncidentLightingSH)
		);

	for(INT TextureIndex = 0;
		TextureIndex < GSHBasisCubeTextures.Textures.Num() &&
			TextureIndex < (INT)SHBasisCubeTexturesParameter.GetNumResources();
		TextureIndex++)
	{
		SetTextureParameter(
			PixelShader->GetPixelShader(),
			SHBasisCubeTexturesParameter,
			TStaticSamplerState<SF_Linear>::GetRHI(),
			GSHBasisCubeTextures.Textures(TextureIndex),
			TextureIndex
			);
	}
}

FLightSceneInfo* USphericalHarmonicLightComponent::CreateSceneInfo() const
{
	return new FSphericalHarmonicLightSceneInfo(this);
}

FVector4 USphericalHarmonicLightComponent::GetPosition() const
{
	return FVector4(0,0,1,0);
}

ELightComponentType USphericalHarmonicLightComponent::GetLightType() const
{
	return LightType_SphericalHarmonic;
}
