/*=============================================================================
	USetMaterialUsageCommandlet.cpp - Commandlet which finds what types of geometry a material is used on.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EditorPrivate.h"
#include "EngineMaterialClasses.h"
#include "EngineParticleClasses.h"
#include "EngineSequenceClasses.h"
#include "EngineAnimClasses.h"
#include "UnTerrain.h"
#include "EngineFoliageClasses.h"
#include "SpeedTree.h"

#include "../../UnrealEd/Inc/SourceControlIntegration.h"

struct FPackageMaterialInfo
{
	TArray<FString> SkeletalMeshMaterials;
	TArray<FString> ParticleSpriteMaterials;
	TArray<FString> BeamTrailMaterials;
	TArray<FString> ParticleSubUVMaterials;
	TArray<FString> StaticLightingMaterials;
};

static void SetMaterialUsage(
	TMap<FName,FPackageMaterialInfo>& PackageInfoMap,
	UMaterialInterface* MaterialInterface,
	UBOOL bUsedWithSkeletalMesh,
	UBOOL bUsedWithParticleSprites,
	UBOOL bUsedWithBeamTrails,
	UBOOL bUsedWithParticleSubUV,
	UBOOL bUsedWithStaticLighting
	)
{
	//todo: handle fallback material usage
	UMaterial* Material = MaterialInterface->GetMaterial(MSP_SM3);
	if(Material)
	{
		FPackageMaterialInfo* PackageInfo = PackageInfoMap.Find(Material->GetOutermost()->GetFName());
		if(!PackageInfo)
		{
			PackageInfo = &PackageInfoMap.Set(Material->GetOutermost()->GetFName(),FPackageMaterialInfo());
		}
		if(bUsedWithSkeletalMesh && !Material->bUsedWithSkeletalMesh)
		{
			PackageInfo->SkeletalMeshMaterials.AddUniqueItem(Material->GetPathName());
		}
		if(bUsedWithParticleSprites)
		{
			PackageInfo->ParticleSpriteMaterials.AddUniqueItem(Material->GetPathName());
		}
		if(bUsedWithBeamTrails)
		{
			PackageInfo->BeamTrailMaterials.AddUniqueItem(Material->GetPathName());
		}
		if(bUsedWithParticleSubUV)
		{
			PackageInfo->ParticleSubUVMaterials.AddUniqueItem(Material->GetPathName());
		}
		if(bUsedWithStaticLighting && !Material->bUsedWithStaticLighting)
		{
			PackageInfo->StaticLightingMaterials.AddUniqueItem(Material->GetPathName());
		}
	}
}

INT USetMaterialUsageCommandlet::Main( const FString& Params )
{
	const TCHAR* Parms = *Params;

	// Retrieve list of all packages in .ini paths.
	TArray<FString> PackageList;

	FString PackageWildcard;
	FString PackagePrefix;
	if(ParseToken(Parms,PackageWildcard,FALSE))
	{
		GFileManager->FindFiles(PackageList,*PackageWildcard,TRUE,FALSE);
		PackagePrefix = FFilename(PackageWildcard).GetPath() * TEXT("");
	}
	else
	{
		PackageList = GPackageFileCache->GetPackageFileList();
	}
	if( !PackageList.Num() )
	{
		warnf( TEXT( "Found no packages to fun SetMaterialUsageCommandlet on!" ) );
		return 0;
	}

#if HAVE_SCC
	FSourceControlIntegration* SCC = new FSourceControlIntegration;
#endif

	// Iterate over all packages.
	TMap<FName,FPackageMaterialInfo> PackageInfoMap;
	for( INT PackageIndex = 0; PackageIndex < PackageList.Num(); PackageIndex++ )
	{
		FFilename Filename = PackagePrefix * PackageList(PackageIndex);

		warnf(NAME_Log, TEXT("Loading %s"), *Filename);

		UPackage* Package = UObject::LoadPackage( NULL, *Filename, 0 );
		if (Package != NULL)
		{
			// Iterate over all objects in the package.
			for(FObjectIterator ObjectIt;ObjectIt;++ObjectIt)
			{
				if(ObjectIt->IsIn(Package))
				{
					USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(*ObjectIt);
					USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(*ObjectIt);
					UParticleSpriteEmitter* SpriteEmitter = Cast<UParticleSpriteEmitter>(*ObjectIt);
					UModelComponent* ModelComponent = Cast<UModelComponent>(*ObjectIt);
					UStaticMeshComponent* StaticMeshComponent = Cast<UStaticMeshComponent>(*ObjectIt);
					UTerrainMaterial* TerrainMaterial = Cast<UTerrainMaterial>(*ObjectIt);
					UFoliageComponent* FoliageComponent = Cast<UFoliageComponent>(*ObjectIt);
					USpeedTreeComponent* SpeedTreeComponent = Cast<USpeedTreeComponent>(*ObjectIt);

					if(SkeletalMeshComponent)
					{
						// Mark all the materials referenced by the skeletal mesh component as being used with a skeletal mesh.
						for(INT MaterialIndex = 0;MaterialIndex < SkeletalMeshComponent->Materials.Num();MaterialIndex++)
						{
							UMaterialInterface* Material = SkeletalMeshComponent->Materials(MaterialIndex);
							if(Material)
							{
								SetMaterialUsage(PackageInfoMap,Material,TRUE,FALSE,FALSE,FALSE,FALSE);
							}
						}
					}
					else if(SkeletalMesh)
					{
						// Mark all the materials referenced by the skeletal mesh as being used with a skeletal mesh.
						for(INT MaterialIndex = 0;MaterialIndex < SkeletalMesh->Materials.Num();MaterialIndex++)
						{
							UMaterialInterface* Material = SkeletalMesh->Materials(MaterialIndex);
							if(Material)
							{
								SetMaterialUsage(PackageInfoMap,Material,TRUE,FALSE,FALSE,FALSE,FALSE);
							}
						}
					}
					else if(SpriteEmitter)
					{
						UBOOL bSpriteEmitter = FALSE;
						UBOOL bBeamTrailEmitter = FALSE;
						UBOOL bSubUVEmitter = FALSE;
						
						//check each LOD
						for (INT LODIndex = 0; LODIndex < SpriteEmitter->LODLevels.Num(); LODIndex++)
						{
							UParticleLODLevel* LODLevel = SpriteEmitter->LODLevels(LODIndex);
							if (LODLevel && LODLevel->RequiredModule && LODLevel->RequiredModule->Material)
							{
								if (LODLevel->TypeDataModule
									&& (LODLevel->TypeDataModule->IsA(UParticleModuleTypeDataBeam2::StaticClass())
									|| LODLevel->TypeDataModule->IsA(UParticleModuleTypeDataTrail2::StaticClass())))
								{
									//if the LOD has a data type module and it is a beam or trail module, then material is used with beams or trails
									//don't set anything for mesh emitters, the material is used by the mesh and not the emitter
									bBeamTrailEmitter = TRUE;
								}
								else if (LODLevel->RequiredModule->InterpolationMethod != PSUVIM_None)
								{
									//LODLevel->RequiredModule->InterpolationMethod being anything other than PSUVIM_None indicates that the material is used with the Sub UV vertex factory
									bSubUVEmitter = TRUE;
								}
								else 
								{
									//otherwise it must be a sprite emitter
									bSpriteEmitter = TRUE;
								}
								
								SetMaterialUsage(PackageInfoMap,LODLevel->RequiredModule->Material,FALSE,bSpriteEmitter,bBeamTrailEmitter,bSubUVEmitter,FALSE);
							}
						}
						//don't handle SpriteEmitter->Material, since it is deprecated
					}
					else if(ModelComponent)
					{
						// Check each of the model's elements for static lighting, and if present mark the element's material as being used with static lighting.
						for(INT ElementIndex = 0;ElementIndex < ModelComponent->GetElements().Num();ElementIndex++)
						{
							const FModelElement& Element = ModelComponent->GetElements()(ElementIndex);
							if(Element.Material)
							{
								const UBOOL bHasStaticLighting = Element.LightMap != NULL || Element.ShadowMaps.Num();
								SetMaterialUsage(PackageInfoMap,Element.Material,FALSE,FALSE,FALSE,FALSE,TRUE);
							}
						}
					}
					else if(StaticMeshComponent && StaticMeshComponent->IsValidComponent())
					{
						// Determine if the component has static lighting.
						UBOOL bHasStaticLighting = FALSE;
						for(INT LODIndex = 0;LODIndex < StaticMeshComponent->LODData.Num();LODIndex++)
						{
							const FStaticMeshComponentLODInfo& ComponentLODInfo = StaticMeshComponent->LODData(LODIndex);
							if(ComponentLODInfo.LightMap != NULL || ComponentLODInfo.ShadowMaps.Num() || ComponentLODInfo.ShadowVertexBuffers.Num())
							{
								bHasStaticLighting = TRUE;
								break;
							}
						}

						// Check each of the static mesh component's elements for static lighting, and if present mark the element's material as being used with static lighting.
						if(bHasStaticLighting)
						{
							for(INT ElementIndex = 0;ElementIndex < StaticMeshComponent->GetNumElements();ElementIndex++)
							{
								UMaterialInterface* Material = StaticMeshComponent->GetMaterial(ElementIndex);
								if(Material)
								{
									SetMaterialUsage(PackageInfoMap,Material,FALSE,FALSE,FALSE,FALSE,TRUE);
								}
							}
						}
					}
					else if(TerrainMaterial)
					{
						for(INT MeshIndex = 0;MeshIndex < TerrainMaterial->FoliageMeshes.Num();MeshIndex++)
						{
							const FTerrainFoliageMesh& FoliageMesh = TerrainMaterial->FoliageMeshes(MeshIndex);

							// Mark the foliage mesh's material as being used with static lighting.
							UMaterialInterface* Material = NULL;
							if(FoliageMesh.Material)
							{
								Material = FoliageMesh.Material;
							}
							else if(FoliageMesh.StaticMesh->LODModels(0).Elements.Num() && FoliageMesh.StaticMesh->LODModels(0).Elements(0).Material)
							{
								Material = FoliageMesh.StaticMesh->LODModels(0).Elements(0).Material;
							}

							if(Material)
							{
								SetMaterialUsage(PackageInfoMap,Material,FALSE,FALSE,FALSE,FALSE,TRUE);
							}
						}
					}
					else if(FoliageComponent && FoliageComponent->IsValidComponent())
					{
						// Mark the foliage component's material as being used with static lighting.
						UMaterialInterface* Material = NULL;
						if(FoliageComponent->Material)
						{
							Material = FoliageComponent->Material;
						}
						else if(FoliageComponent->InstanceStaticMesh && FoliageComponent->InstanceStaticMesh->LODModels(0).Elements.Num() && FoliageComponent->InstanceStaticMesh->LODModels(0).Elements(0).Material)
						{
							Material = FoliageComponent->InstanceStaticMesh->LODModels(0).Elements(0).Material;
						}

						if(Material)
						{
							SetMaterialUsage(PackageInfoMap,Material,FALSE,FALSE,FALSE,FALSE,TRUE);
						}	
					}
					else if(SpeedTreeComponent && SpeedTreeComponent->IsValidComponent())
					{
						UMaterialInterface* BranchMaterial = SpeedTreeComponent->BranchMaterial;
						UMaterialInterface* FrondMaterial = SpeedTreeComponent->FrondMaterial;
						UMaterialInterface* LeafMaterial = SpeedTreeComponent->LeafMaterial;
						UMaterialInterface* BillboardMaterial = SpeedTreeComponent->BillboardMaterial;

						if(SpeedTreeComponent->SpeedTree)
						{
							if(!BranchMaterial)
							{
								BranchMaterial = SpeedTreeComponent->SpeedTree->BranchMaterial;
							}
							if(!FrondMaterial)
							{
								FrondMaterial = SpeedTreeComponent->SpeedTree->FrondMaterial;
							}
							if(!LeafMaterial)
							{
								LeafMaterial = SpeedTreeComponent->SpeedTree->LeafMaterial;
							}
							if(!BillboardMaterial)
							{
								BillboardMaterial = SpeedTreeComponent->SpeedTree->BillboardMaterial;
							}
						}
					}
					else if(!appStricmp(*ObjectIt->GetClass()->GetName(),TEXT("SeqAct_SetMaterial")))
					{
						// Extract the value of the script NewMaterial property.
						UProperty* MaterialProperty = CastChecked<UProperty>(ObjectIt->FindObjectField(FName(TEXT("NewMaterial"))));
						UMaterialInterface* Material = *(UMaterialInterface**)((BYTE*)*ObjectIt + MaterialProperty->Offset);
						if(Material)
						{
							USequenceAction* SequenceAction = CastChecked<USequenceAction>(*ObjectIt);
							// If the SetMaterial targets include a skeletal mesh, mark the material as being used with a skeletal mesh.
							for(INT TargetIndex = 0;TargetIndex < SequenceAction->Targets.Num();TargetIndex++)
							{
								ASkeletalMeshActor* SkeletalMeshActor = Cast<ASkeletalMeshActor>(SequenceAction->Targets(TargetIndex));
								if(SkeletalMeshActor)
								{
									SetMaterialUsage(PackageInfoMap,Material,TRUE,FALSE,FALSE,FALSE,FALSE);
									break;
								}
							}
						}
					}
				}
			}
		}

		UObject::CollectGarbage(RF_Native);
		SaveLocalShaderCaches();
	}

	UINT NumStaticLightingMaterials = 0;
	UINT NumTotalMaterials = 0;

	for(TMap<FName,FPackageMaterialInfo>::TConstIterator PackageIt(PackageInfoMap);PackageIt;++PackageIt)
	{
		const FPackageMaterialInfo& PackageInfo = PackageIt.Value();
		// Only save dirty packages.
		if(PackageInfo.SkeletalMeshMaterials.Num() 
			|| PackageInfo.ParticleSpriteMaterials.Num() 
			|| PackageInfo.BeamTrailMaterials.Num() 
			|| PackageInfo.ParticleSubUVMaterials.Num() 
			|| PackageInfo.StaticLightingMaterials.Num())
		{
			warnf(
				TEXT("Package %s is dirty(%u,%u,%u,%u,%u)"),
				*PackageIt.Key().ToString(),
				PackageInfo.SkeletalMeshMaterials.Num(),
				PackageInfo.ParticleSpriteMaterials.Num(),
				PackageInfo.BeamTrailMaterials.Num(),
				PackageInfo.ParticleSubUVMaterials.Num(),
				PackageInfo.StaticLightingMaterials.Num()
				);

			FString Filename;
			if(GPackageFileCache->FindPackageFile(*PackageIt.Key().ToString(),NULL,Filename))
			{
				UPackage* Package = UObject::LoadPackage( NULL, *Filename, 0 );
				if(Package)
				{
					UObject::ResetLoaders(Package);

					// Count the materials in the package.
					for(TObjectIterator<UMaterial> MaterialIt;MaterialIt;++MaterialIt)
					{
						if (MaterialIt->IsIn(Package))
						{
							NumTotalMaterials++;

							UMaterial* CurrentMaterial = *MaterialIt;
							FString CurrentMaterialName = CurrentMaterial->GetPathName();
							if (CurrentMaterialName != TEXT("EngineMaterials.DefaultParticle"))
							{
								UBOOL bResetUsageFlags = FALSE;

								if (CurrentMaterial->bUsedWithParticleSprites
									&& !PackageInfo.ParticleSpriteMaterials.ContainsItem(CurrentMaterialName))
								{
									bResetUsageFlags = TRUE;
								}
								else if (CurrentMaterial->bUsedWithBeamTrails
									&& !PackageInfo.BeamTrailMaterials.ContainsItem(CurrentMaterialName))
								{
									bResetUsageFlags = TRUE;
								}
								else if (CurrentMaterial->bUsedWithParticleSubUV
									&& !PackageInfo.ParticleSubUVMaterials.ContainsItem(CurrentMaterialName))
								{
									bResetUsageFlags = TRUE;
								}

								if (bResetUsageFlags)
								{
									//set particle usage flags on existing materials to FALSE
									CurrentMaterial->bUsedWithParticleSprites = FALSE;
									CurrentMaterial->bUsedWithBeamTrails = FALSE;
									CurrentMaterial->bUsedWithParticleSubUV = FALSE;
									CurrentMaterial->MarkPackageDirty();
								}
							}
							else
							{
								warnf(TEXT("Skipped clearing flags on EngineMaterials.DefaultParticle"));
							}
						}
					}

					for(INT MaterialIndex = 0;MaterialIndex < PackageInfo.SkeletalMeshMaterials.Num();MaterialIndex++)
					{
						UMaterial* Material = FindObjectChecked<UMaterial>(NULL,*PackageInfo.SkeletalMeshMaterials(MaterialIndex));
						Material->CheckMaterialUsage(MATUSAGE_SkeletalMesh);
					}

					for(INT MaterialIndex = 0;MaterialIndex < PackageInfo.ParticleSpriteMaterials.Num();MaterialIndex++)
					{
						UMaterial* Material = FindObjectChecked<UMaterial>(NULL,*PackageInfo.ParticleSpriteMaterials(MaterialIndex));
						Material->CheckMaterialUsage(MATUSAGE_ParticleSprites);
					}

					for(INT MaterialIndex = 0;MaterialIndex < PackageInfo.BeamTrailMaterials.Num();MaterialIndex++)
					{
						UMaterial* Material = FindObjectChecked<UMaterial>(NULL,*PackageInfo.BeamTrailMaterials(MaterialIndex));
						Material->CheckMaterialUsage(MATUSAGE_BeamTrails);
					}

					for(INT MaterialIndex = 0;MaterialIndex < PackageInfo.ParticleSubUVMaterials.Num();MaterialIndex++)
					{
						UMaterial* Material = FindObjectChecked<UMaterial>(NULL,*PackageInfo.ParticleSubUVMaterials(MaterialIndex));
						Material->CheckMaterialUsage(MATUSAGE_ParticleSubUV);
					}

					for(INT MaterialIndex = 0;MaterialIndex < PackageInfo.StaticLightingMaterials.Num();MaterialIndex++)
					{
						UMaterial* Material = FindObjectChecked<UMaterial>(NULL,*PackageInfo.StaticLightingMaterials(MaterialIndex));
						Material->CheckMaterialUsage(MATUSAGE_StaticLighting);
						NumStaticLightingMaterials++;
					}

					if(Package->IsDirty())
					{
#if HAVE_SCC
						const UBOOL bAutoCheckOut = ParseParam(appCmdLine(),TEXT("AutoCheckOutPackages"));
						if( (GFileManager->IsReadOnly(*Filename)) && ( bAutoCheckOut == TRUE ) )
						{
							SCC->CheckOut(Package);
						}
#endif
						if (!GFileManager->IsReadOnly(*Filename))
						{
							// resave the package
							UWorld* World = FindObject<UWorld>( Package, TEXT("TheWorld") );
							if( World )
							{	
								UObject::SavePackage( Package, World, 0, *Filename, GWarn );
							}
							else
							{
								UObject::SavePackage( Package, NULL, RF_Standalone, *Filename, GWarn );
							}
						}
					}
				}
			}

			UObject::CollectGarbage(RF_Native);
			SaveLocalShaderCaches();
		}
	}

#if HAVE_SCC
	delete SCC; // clean up our allocated SCC
#endif

	warnf(TEXT("%u static lighting materials out of %u total materials."),NumStaticLightingMaterials,NumTotalMaterials); 

	return 0;
}

IMPLEMENT_CLASS(USetMaterialUsageCommandlet);

