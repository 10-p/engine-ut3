/*=============================================================================
	ParticleNxFluidEmitterInstance.cpp: NxFluid emitter instance implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "EngineParticleClasses.h"
#include "EngineMaterialClasses.h"
#include "LevelUtils.h"
#include "UnNovodexSupport.h"

IMPLEMENT_PARTICLEEMITTERINSTANCE_TYPE(FParticleMeshNxFluidEmitterInstance);
IMPLEMENT_PARTICLEEMITTERINSTANCE_TYPE(FParticleSpriteNxFluidEmitterInstance);

/*-----------------------------------------------------------------------------
	FPhysXEmitterInstance
-----------------------------------------------------------------------------*/

FPhysXEmitterInstance::FPhysXEmitterInstance(struct FPhysXFluidTypeData& Fluid, FParticleEmitterInstance& EmitterInstance) :
PhysXFluid(Fluid),
ParticleEmitterInstance(EmitterInstance)
{
	FluidEmitter        = 0;
	FluidEmitterActive  = FALSE;
	FluidNeedsToDisable = FALSE;
	FluidNeedsInit      = FALSE;
}

FPhysXEmitterInstance::~FPhysXEmitterInstance()
{
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
	if(FluidEmitter)
	{
		PhysXFluid.ReleaseEmitter(*FluidEmitter);
		FluidEmitter = 0;
	}
	if(GWorld && GWorld->RBPhysScene)
	{
		GWorld->RBPhysScene->PhysicalEmitters.RemoveItem(this);
	}
#endif
}

void FPhysXEmitterInstance::Tick(FParticleEmitterInstance & EmitterInstance, FLOAT DeltaTime, UBOOL bSuppressSpawning)
{
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)

	// queue up the emitter to be physical. will be initialized after the next fetchResults.
	if(!FluidEmitter && GWorld && GWorld->RBPhysScene && GIsGame)
	{
		FRBPhysScene *Scene = GWorld->RBPhysScene;
		if(!Scene->PhysicalEmitters.ContainsItem(this))
		{
			Scene->PhysicalEmitters.Add(1);
			INT N = Scene->PhysicalEmitters.Num();
			Scene->PhysicalEmitters(N - 1) = this;
		}
		FluidEmitterActive = TRUE;
	}
	else if(!FluidEmitter && (!GWorld || !GWorld->RBPhysScene) && !GIsGame)
	{
		FluidEmitter = PhysXFluid.CreateEmitter(*this);
		if(FluidEmitter)
		{
			FluidEmitterActive = TRUE;
			FluidNeedsInit     = TRUE;
			// make sure the actor doesn't die before the particles.
			// this seems like a hack so would be nice to figure out the
			// "correct" way to do this...
			AActor *Owner = 0;
			if(EmitterInstance.Component)
			{
				Owner = EmitterInstance.Component->GetOwner();
			}
			if(Owner && Owner->LifeSpan != 0.0f)
			{
				Owner->LifeSpan = ::Max(Owner->LifeSpan, EmitterInstance.EmitterDuration + PhysXFluid.FluidEmitterParticleLifetime);
			}
			// if the emitter doesn't actually emit particles and we have a "base" object
			// then fill the objects volume with particles.
			AActor *Base = Owner ? Owner->Base : 0;
			UBOOL bUseFillVolume = (PhysXFluid.FluidEmitterType == FET_FILL_OWNER_VOLUME) ? TRUE : FALSE;
			if(	Base && bUseFillVolume)
			{
				PhysXFluid.FillVolume(*Base);
			}
		}
	}
	// update the emitter...
	if(FluidEmitter)
	{
		if(EmitterInstance.EmitterDuration > 0.0f && EmitterInstance.SecondsSinceCreation > EmitterInstance.EmitterDuration)
		{
			FluidNeedsToDisable = TRUE;
		}
		else
		{
			UBOOL bCurrEnabled = FluidEmitter->getFlag(NX_FEF_ENABLED) ? TRUE : FALSE;
			if(bSuppressSpawning && bCurrEnabled)
			{
				FluidNeedsToDisable = TRUE;
				FluidNeedsInit      = FALSE;
			}
			else if(!bSuppressSpawning && !bCurrEnabled)
			{
				FluidNeedsToDisable = FALSE;
				FluidNeedsInit      = TRUE;
			}
		}
	}
#endif //WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
}

void FPhysXEmitterInstance::UpdateBoundingBox(FParticleEmitterInstance & EmitterInstance, FLOAT DeltaTime)
{
	if(FluidEmitter)
	{
	#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
		NxBounds3 nxbounds;
		NxFluid &fluid = FluidEmitter->getFluid();
		fluid.getWorldBounds(nxbounds);
		EmitterInstance.ParticleBoundingBox.Init();
		EmitterInstance.ParticleBoundingBox.Min = N2UPosition(nxbounds.min);
		EmitterInstance.ParticleBoundingBox.Max = N2UPosition(nxbounds.max);
		EmitterInstance.ParticleBoundingBox = EmitterInstance.ParticleBoundingBox.ExpandBy(1.0f);
		EmitterInstance.ParticleBoundingBox.IsValid = 1;
	#endif
	}
}

void FPhysXEmitterInstance::RemovedFromScene(void)
{
	if(FluidEmitter)
	{
		FluidEmitterActive  = FALSE;
		FluidNeedsInit      = FALSE;
		FluidNeedsToDisable = FALSE;
		
		// if we are in cascade, remove immediately...
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
		if(GIsEditor && !GIsGame)
		{
			if(GWorld && GWorld->RBPhysScene)
			{
				GWorld->RBPhysScene->PhysicalEmitters.RemoveItem(this);
			}
			PhysXFluid.ReleaseEmitter(*FluidEmitter);
			FluidEmitter = 0;
		}
#endif
	}
}

#ifndef NX_DISABLE_FLUIDS
static QSORT_RETURN
ComparePacketSizes( const NxFluidPacket* A, const NxFluidPacket* B )
{ 
	return A->numParticles>B->numParticles ? 1 : A->numParticles<B->numParticles? -1 : 0; 
}
#endif // NX_DISABLE_FLUIDS

static void
IncrementPacketCulling( FPhysXFluidTypeData & PhysXFluid )
{
#ifndef NX_DISABLE_FLUIDS
	if( !PhysXFluid.NovodexFluid || (PhysXFluid.FluidPacketMaxCount <= 0 && PhysXFluid.FluidPacketMinParticleCount <= 0))
	{	// No fluid or culling turned off
		return;
	}

	NxFluidPacketData FluidPacketData = PhysXFluid.NovodexFluid->getFluidPacketData();

	INT NumParticlePackets = FluidPacketData.numFluidPacketsPtr ? *FluidPacketData.numFluidPacketsPtr : 0;

	if( !FluidPacketData.bufferFluidPackets || (NumParticlePackets <= PhysXFluid.FluidPacketMaxCount && PhysXFluid.FluidPacketMinParticleCount <= 0) )
	{	// No need to cull or packet data invalid
		return;
	}

	appQsort( FluidPacketData.bufferFluidPackets, NumParticlePackets, sizeof(NxFluidPacket), (QSORT_COMPARE)ComparePacketSizes );

	// Cull Min. size packets
	NxParticleUpdateData UpdateData;
	UpdateData.bufferFlagByteStride = sizeof( NxU32 );
	UpdateData.bufferFlag = (NxU32*)appAlloca( sizeof( NxU32 )* PhysXFluid.FluidNumParticles );
	appMemzero( UpdateData.bufferFlag, PhysXFluid.FluidNumParticles*sizeof( NxU32 ) );

	// Cull all packets with less than the minimum particle count
	INT i;
	for(i = 0; i < NumParticlePackets; ++i )
	{
		NxFluidPacket& FluidPacket = FluidPacketData.bufferFluidPackets[i];
		if ((INT)FluidPacket.numParticles >= PhysXFluid.FluidPacketMinParticleCount)
			break;

		NxU32 * Flag = UpdateData.bufferFlag + FluidPacket.firstParticleIndex;
		for( UINT j = 0; j < FluidPacket.numParticles; ++j )
		{
			*Flag++ = (NxU32)NX_FP_DELETE;
		}
	}

	// Cull remaining packets if necessary to reach target packet count
	if (PhysXFluid.FluidPacketMaxCount > 0)
	{
		while( i < NumParticlePackets-PhysXFluid.FluidPacketMaxCount )
		{
			NxFluidPacket& FluidPacket = FluidPacketData.bufferFluidPackets[i];
			NxU32 * Flag = UpdateData.bufferFlag + FluidPacket.firstParticleIndex;
			for( UINT j = 0; j < FluidPacket.numParticles; ++j )
			{
				*Flag++ = (NxU32)NX_FP_DELETE;
			}
			++i;
		}
	}

	PhysXFluid.NovodexFluid->updateParticles( UpdateData );
#endif // NX_DISABLE_FLUIDS
}

void FPhysXEmitterInstance::SyncPhysicsData(FParticleEmitterInstance & EmitterInstance, FPhysXFluidTypeData * LODLevelPhysXFluid)
{
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
	// initialize on the first tick if needed...
	if(!FluidEmitter && FluidEmitterActive)
	{
		FluidEmitter = PhysXFluid.CreateEmitter(*this);
		if(FluidEmitter)
		{
			FluidNeedsInit      = TRUE;
			FluidNeedsToDisable = FALSE;
			// make sure the actor doesn't die before the particles.
			// this seems like a hack so would be nice to figure out the
			// "correct" way to do this...
			AActor *Owner = 0;
			if(EmitterInstance.Component)
			{
				Owner = EmitterInstance.Component->GetOwner();
			}
			if(Owner && Owner->LifeSpan != 0.0f)
			{
				Owner->LifeSpan = ::Max(Owner->LifeSpan, EmitterInstance.EmitterDuration + PhysXFluid.FluidEmitterParticleLifetime);
			}
			// if the emitter doesn't actually emit particles and we have a "base" object
			// then fill the objects volume with particles.
			AActor *Base = Owner ? Owner->Base : 0;
			UBOOL bUseFillVolume = (PhysXFluid.FluidEmitterType == FET_FILL_OWNER_VOLUME) ? TRUE : FALSE;
			if(	Base && bUseFillVolume)
			{
				PhysXFluid.FillVolume(*Base);
			}
		}
	}
	// finish initialization...
	if(FluidEmitter)
	{
	#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
		if(FluidNeedsToDisable)
		{
			FluidEmitter->setFlag(NX_FEF_ENABLED, false);
			FluidNeedsToDisable = FALSE;
		}
		if(FluidEmitterActive && FluidNeedsInit)
		{
			FluidEmitter->setFlag(NX_FEF_ENABLED, true);
			FluidNeedsInit      = FALSE;
			FluidNeedsToDisable = FALSE;
		}
		else if(!FluidEmitterActive)
		{
			if(GWorld && GWorld->RBPhysScene)
			{
				GWorld->RBPhysScene->PhysicalEmitters.RemoveItem(this);
			}
			PhysXFluid.ReleaseEmitter(*FluidEmitter);
			FluidEmitter = 0;
		}
	#endif
	}
	if(FluidEmitter)
	{

		if(!FluidEmitter->getFrameShape() && EmitterInstance.Component)
		{
			const FMatrix & UM = EmitterInstance.Component->LocalToWorld;
			// mat[] permutes the x, y and z axes of UM
			NxReal mat[] =
			{
				UM.M[1][0],UM.M[1][1],UM.M[1][2],0,
				UM.M[2][0],UM.M[2][1],UM.M[2][2],0,
				UM.M[0][0],UM.M[0][1],UM.M[0][2],0,
				UM.M[3][0]*U2PScale,UM.M[3][1]*U2PScale,UM.M[3][2]*U2PScale,1
			};
			NxMat34 pose;
			pose.setColumnMajor44(mat);
			FluidEmitter->setGlobalPose(pose);
		}

		if( PhysXFluid.PrimaryEmitter == FluidEmitter )
		{
			IncrementPacketCulling( PhysXFluid );
		}
	}
	else if(GWorld && GWorld->RBPhysScene)
	{
		GWorld->RBPhysScene->PhysicalEmitters.RemoveItem(this);
	}
	// Cascade LOD support.
	if(FluidEmitter)
	{
		check(LODLevelPhysXFluid);
		if(LODLevelPhysXFluid)
		{
			// Random Position.
			NxVec3 CurrRandPos = FluidEmitter->getRandomPos();
			NxVec3 RandPos     = U2NPosition(LODLevelPhysXFluid->FluidEmitterRandomPos);
			if(CurrRandPos != RandPos)
			{
				FluidEmitter->setRandomPos(RandPos);
			}
			// Random Angle.
			NxReal CurrRandAng = FluidEmitter->getRandomAngle();
			NxReal RandAng     = (NxReal)::Max(LODLevelPhysXFluid->FluidEmitterRandomAngle, 0.0f);
			if(CurrRandAng != RandAng)
			{
				FluidEmitter->setRandomAngle(RandAng);
			}
			// Fluid Velocity Magnitude.
			NxReal CurrVelMag = FluidEmitter->getFluidVelocityMagnitude();
			NxReal VelMag     = U2PScale*(NxReal)::Max(LODLevelPhysXFluid->FluidEmitterFluidVelocityMagnitude, 0.0f);
			if(CurrVelMag != VelMag)
			{
				FluidEmitter->setFluidVelocityMagnitude(VelMag);
			}
			// Rate.
			UBOOL bIsFlow = PhysXFluid.FluidEmitterType == FET_CONSTANT_FLOW ? TRUE : FALSE;
			if(bIsFlow)
			{
				NxReal CurrRate = FluidEmitter->getRate();
				NxReal Rate     = (NxReal)::Max(LODLevelPhysXFluid->FluidEmitterRate, 0.0f);
				if(CurrRate != Rate)
				{
					FluidEmitter->setRate(Rate);
				}
			}
			// Particle Lifetime.
			NxReal CurrLifetime = FluidEmitter->getParticleLifetime();
			NxReal Lifetime     = (NxReal)::Max(LODLevelPhysXFluid->FluidEmitterParticleLifetime, 0.1f);
			if(CurrLifetime != Lifetime)
			{
				FluidEmitter->setParticleLifetime(Lifetime);
			}
			// Repulsion Coefficient.
			NxReal CurrRepCoef = FluidEmitter->getRepulsionCoefficient();
			NxReal RepCoef     = (NxReal)::Max(LODLevelPhysXFluid->FluidEmitterRepulsionCoefficient, 0.0f);
			if(CurrRepCoef != RepCoef)
			{
				FluidEmitter->setRepulsionCoefficient(RepCoef);
			}
		}
	}
#endif // WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
}

void FPhysXEmitterInstance::OnLostFluidEmitter(void)
{
	FluidEmitter = PhysXFluid.CreateEmitter(*this);
	if(FluidEmitter)
	{
		FluidEmitterActive  = TRUE;
		FluidNeedsInit      = TRUE;
		FluidNeedsToDisable = FALSE;
	}
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
	if(!FluidEmitter && GWorld && GWorld->RBPhysScene)
	{
		GWorld->RBPhysScene->PhysicalEmitters.RemoveItem(this);
	}
#endif
}

void FPhysXEmitterInstance::AddForceField(FForceApplicator* Applicator, const FBox& FieldBoundingBox)
{
	if(FluidEmitter)
	{
		PhysXFluid.AddForceField(*FluidEmitter, Applicator, FieldBoundingBox);
	}
}

void FPhysXEmitterInstance::ApplyParticleForces()
{
	if(FluidEmitter)
	{
		PhysXFluid.ApplyParticleForces(*FluidEmitter);
	}
}

/*-----------------------------------------------------------------------------
	FParticleMeshNxFluidEmitterInstance
-----------------------------------------------------------------------------*/

FParticleMeshNxFluidEmitterInstance::FParticleMeshNxFluidEmitterInstance(class UParticleModuleTypeDataMeshNxFluid &TypeData) :
FParticleMeshEmitterInstance(),
FluidTypeData(TypeData),
PhysXEmitterInstance(TypeData.PhysXFluid,*this),
DynamicEmitter(NULL)

{
	InstBufDesc = new FDynamicMeshEmitterData::FInstanceBufferDesc;
	InstBufDesc->IncRefCount();
	BeginInitResource( InstBufDesc );
	bUseNxFluid = TRUE;
}

FParticleMeshNxFluidEmitterInstance::~FParticleMeshNxFluidEmitterInstance()
{
	InstBufDesc->DecRefCount();
}

void FParticleMeshNxFluidEmitterInstance::Init(void)
{
	FParticleMeshEmitterInstance::Init();
	ActiveParticles = 0;
}

void FParticleMeshNxFluidEmitterInstance::Tick(FLOAT DeltaTime, UBOOL bSuppressSpawning)
{
	PhysXEmitterInstance.Tick(*this, DeltaTime, bSuppressSpawning);

	if(PhysXEmitterInstance.FluidEmitter )
	{
		FluidTypeData.TickEmitter(*PhysXEmitterInstance.FluidEmitter, DeltaTime);
	}

	// Grab the current LOD level
	UParticleLODLevel* LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
	check(LODLevel);
	
	// Make sure we don't try and do any interpolation on the first frame we are attached (OldLocation is not valid in this circumstance)
	if(Component->bJustAttached)
	{
		Location	= Component->LocalToWorld.GetOrigin();
		OldLocation	= Location;
	}
	else
	{
		// Keep track of location for world- space interpolation and other effects.
		OldLocation	= Location;
		Location	= Component->LocalToWorld.GetOrigin();
	}
	
	SecondsSinceCreation += DeltaTime;
	
	// Update time within emitter loop.
	EmitterTime = SecondsSinceCreation;
	
	if (EmitterDuration > KINDA_SMALL_NUMBER)
	{
		EmitterTime = appFmod(SecondsSinceCreation, EmitterDuration);
	}
	
	// Determine if the emitter has looped
	if ((SecondsSinceCreation - (EmitterDuration * LoopCount)) >= EmitterDuration)
	{
		LoopCount++;
		if (LODLevel->RequiredModule->bDurationRecalcEachLoop == TRUE)
		{
			SetupEmitterDuration();
		}
	}
	
	// update the current material... just in case?
	CurrentMaterial = LODLevel->RequiredModule->Material;
	
	// Invalidate the contents of the vertex/index buffer.
	IsRenderDataDirty = 1;

	// update the bounding box...
	UpdateBoundingBox(DeltaTime);
}

void FParticleMeshNxFluidEmitterInstance::UpdateBoundingBox(FLOAT DeltaTime)
{
	if(Component)
	{
		PhysXEmitterInstance.UpdateBoundingBox( *this, DeltaTime );
	}
}

void FParticleMeshNxFluidEmitterInstance::RemovedFromScene(void)
{
	 PhysXEmitterInstance.RemovedFromScene();
}

void FParticleMeshNxFluidEmitterInstance::SyncPhysicsData(void)
{
	FPhysXFluidTypeData * LODLevelPhysXFluid = 0;
	UParticleLODLevel *LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
	UParticleModuleTypeDataMeshNxFluid *TypeData = LODLevel ? Cast<UParticleModuleTypeDataMeshNxFluid>(LODLevel->TypeDataModule) : 0;
	if(TypeData)
	{
		LODLevelPhysXFluid = &TypeData->PhysXFluid;
	}

	PhysXEmitterInstance.SyncPhysicsData( *this, LODLevelPhysXFluid );
}

void FParticleMeshNxFluidEmitterInstance::InitPhysicsParticleData(DWORD NumParticles)
{
	if( NumParticles <= 0 )
	{
		return;
	}

#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
	FLOAT MaxLife    = PhysXEmitterInstance.PhysXFluid.FluidEmitterParticleLifetime;
	FLOAT InvMaxLife = MaxLife > 0.0f ? 1.0f / MaxLife : 1.0f;
	
	if(MaxActiveParticles < (INT)NumParticles)
	{
		Resize(PhysXEmitterInstance.PhysXFluid.FluidMaxParticles);
		for(INT i=0; i<MaxActiveParticles; i++)
		{
			ParticleIndices[i] = i;
		}
		appMemset(ParticleData, 0, ParticleStride*MaxActiveParticles);
		// initialize some constant values...
		for(INT i=0; i<MaxActiveParticles; i++)
		{
			DECLARE_PARTICLE(Particle, ParticleData + ParticleStride * i);
			Particle.OneOverMaxLifetime = InvMaxLife;
		}
	}
	ActiveParticles = 0;
	
	UParticleLODLevel *LODLevel = 0;
	if(SpriteTemplate)
	{
		LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
	}
	
	const FLOAT SpawnTime = 0;
	
	// initialize from spawn modules...
	if(LODLevel && NumParticles > 0)
	{
		DECLARE_PARTICLE(Particle, ParticleData + ParticleStride * 0);
		FMeshRotationPayloadData *PayloadData = 0;
		if(MeshRotationActive)
		{
			PayloadData = (FMeshRotationPayloadData*)((BYTE*)&Particle + MeshRotationOffset);
		}
		
		for(DWORD i=0; i<NumParticles; i++)
		{
			memset(&Particle, 0, sizeof(FBaseParticle));
			if(PayloadData) { memset(PayloadData, 0, sizeof(FMeshRotationPayloadData)); }
			
			INT NumSpawnModules = LODLevel->SpawnModules.Num();
			for(INT ModIndex=0; ModIndex<NumSpawnModules; ModIndex++)
			{
				UParticleModule *Module = LODLevel->SpawnModules(ModIndex);
				check(Module);
				if(Module && Module->bEnabled)
				{
					Module->Spawn(this, 0, SpawnTime);
				}
			}

			DWORD FluidParticleID = PhysXEmitterInstance.PhysXFluid.FluidIDCreationBuffer[i];
			NxFluidParticleEx &NParticleEx = PhysXEmitterInstance.PhysXFluid.FluidParticleBufferEx[FluidParticleID];
			NParticleEx.mSize = U2NVectorCopy(Particle.BaseSize);
			if(PayloadData)
			{
				const FRotator &Orientation = FRotator::MakeFromEuler(PayloadData->Rotation);
				Orientation.Quaternion();
				NParticleEx.mRot    = U2NQuaternion(Orientation.Quaternion());
				NParticleEx.mAngVel = U2NVectorCopy(PayloadData->RotationRateBase * (((FLOAT)PI) / 180.0f));
			}
		}
	}
#endif
}

void FParticleMeshNxFluidEmitterInstance::SetParticleData(DWORD NumParticles, FLOAT DeltaTime, BYTE FluidRotationMethod, FLOAT FluidRotationCoefficient)
{
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
	FPhysXFluidTypeData	&PhysXFluid = PhysXEmitterInstance.PhysXFluid;
	
	FLOAT MaxLife    = PhysXFluid.FluidEmitterParticleLifetime;
	FLOAT InvMaxLife = MaxLife > 0.0f ? 1.0f / MaxLife : 1.0f;

	if(MaxActiveParticles < (INT)NumParticles)
	{
		Resize(PhysXFluid.FluidMaxParticles);
		for(INT i=0; i<MaxActiveParticles; i++)
		{
			ParticleIndices[i] = i;
		}
		appMemset(ParticleData, 0, ParticleStride*MaxActiveParticles);
		// initialize some constant values...
		for(INT i=0; i<MaxActiveParticles; i++)
		{
			DECLARE_PARTICLE(Particle, ParticleData + ParticleStride * i);
			Particle.OneOverMaxLifetime = InvMaxLife;
		}
	}
	ActiveParticles = (INT)NumParticles;

	if (ActiveParticles == 0)
		return;

	AllocateDynamicEmitter();

	if (!DynamicEmitter)
		return;

	FDynamicMeshEmitterData::FParticleInstancedMeshInstance *InstanceWriteBuffer = NULL;

	if ((DynamicEmitter->EmitterRenderMode == ERM_Normal) &&
		InstBufDesc->GetNextBuffer(ActiveParticles,
			(FVertexBufferRHIRef **)&(DynamicEmitter->InstBuf),
			(void **)&InstanceWriteBuffer))
	{
		DynamicEmitter->bInstBufIsVB = TRUE;
	}
	else
	{
		DynamicEmitter->InstBuf = appMalloc(ActiveParticles * sizeof(FDynamicMeshEmitterData::FParticleInstancedMeshInstance));
		DynamicEmitter->bInstBufIsVB = FALSE;
		InstanceWriteBuffer = (FDynamicMeshEmitterData::FParticleInstancedMeshInstance *)DynamicEmitter->InstBuf;
	}
	DynamicEmitter->NumInst = ActiveParticles;

	UParticleModuleSizeMultiplyLife* SizeMultiplyLifeModule = NULL;

	UParticleLODLevel* LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
	for (INT ModuleIndex = 0; ModuleIndex < LODLevel->UpdateModules.Num(); ModuleIndex++)
	{
		UParticleModule* HighModule	= LODLevel->UpdateModules(ModuleIndex);
		if (HighModule && HighModule->bEnabled && HighModule->IsSizeMultiplyLife())
		{
			SizeMultiplyLifeModule = (UParticleModuleSizeMultiplyLife *)HighModule;
			break;
		}
	}

	if(MeshRotationActive)
	{
		const NxReal MaxRotPerStep = 2.5f;
		const NxReal Epsilon = 0.001f;
		
		// Use the rotation coefficient as the particle size variable.
		const NxReal InvParticleSize = FluidRotationCoefficient > Epsilon ? (1.0 / FluidRotationCoefficient) : 1.0f;
		
		// Retrieve global up axis.
		NxVec3 UpVector(0.0f, 0.0f, 1.0f);
		if(PhysXFluid.NovodexFluid)
		{
			PhysXFluid.NovodexFluid->getScene().getGravity(UpVector);
			UpVector = -UpVector;
			UpVector.normalize();
		}
	
		for (INT i=ActiveParticles-1; i>=0; i--)
		{
			const NxFluidParticle   &NParticle   = PhysXFluid.FluidParticleBuffer[i];
			NxFluidParticleEx &NParticleEx = PhysXFluid.FluidParticleBufferEx[NParticle.mID];

			FLOAT LifeRemaining = NParticle.mLife * InvMaxLife;

			if (LifeRemaining < 0.0f)
			{
				const INT	CurrentIndex	= ParticleIndices[i];
				ParticleIndices[i]	= ParticleIndices[ActiveParticles-1];
				ParticleIndices[ActiveParticles-1]	= CurrentIndex;
				ActiveParticles--;
				continue;
			}

			NxVec3	Size = NParticleEx.mSize;
			if (SizeMultiplyLifeModule)
			{
				FVector SizeScale = SizeMultiplyLifeModule->LifeMultiplier.GetValue(1.0f - LifeRemaining, Component);


				if (SizeMultiplyLifeModule->MultiplyX)
					Size.x *= SizeScale.X;

				if (SizeMultiplyLifeModule->MultiplyY)
					Size.y *= SizeScale.Y;

				if (SizeMultiplyLifeModule->MultiplyZ)
					Size.z *= SizeScale.Z;
			}

			FVector	Pos = N2UPosition(NParticle.mPos);

			switch(FluidRotationMethod)
			{
				case FMRM_SPHERICAL:
				{
					NxVec3             vel  = NParticle.mVel;
					NxU32              id   = NParticle.mID;
					vel.z = 0; // Project onto xy plane.
					NxReal velmag = vel.magnitude();
					if(velmag > Epsilon)
					{
						NxVec3 avel;
						avel.cross(vel, UpVector);
						NxReal avelm = avel.normalize();
						if(avelm > Epsilon)
						{
							// Set magnitude to magnitude of linear motion (later maybe clamp)
							avel *= -velmag;

							NxReal w = velmag;
							NxReal v = (NxReal)DeltaTime*w*FluidRotationCoefficient;
							NxReal q = NxMath::cos(v);
							NxReal s = NxMath::sin(v)/w;

							NxQuat &rot = NParticleEx.mRot;
							rot.multiply(NxQuat(avel*s,q), rot);
							rot.normalize();
						}
					}
				}
				break;

				case FMRM_BOX:
				case FMRM_LONG_BOX:
				case FMRM_FLAT_BOX:
				{
					const NxVec3 &Vel = *(NxVec3 *)&NParticle.mVel[0];
					NxQuat &Rot       = NParticleEx.mRot;
					NxVec3 &AngVel    = NParticleEx.mAngVel;
					const NxVec3 &Contact = PhysXFluid.FluidParticleContacts[NParticle.mID];

					NxReal VelMagSqr  = Vel.magnitudeSquared();
					NxReal LimitSqr   = VelMagSqr * InvParticleSize * InvParticleSize;

					NxVec3 PoseCorrection(0.0f);		// Rest pose correction.

					// Check bounce...
					if(Contact.magnitudeSquared() > Epsilon)
					{
						NxVec3 UpVector = Contact; // So we can rest on a ramp.
						UpVector.normalize();
						NxVec3 t = Vel - UpVector * UpVector.dot(Vel);
						AngVel = -t.cross(UpVector) * InvParticleSize;

						NxMat33 rot33;
						rot33.fromQuat(Rot);
						NxVec3  Up(0.0f);

						switch(FluidRotationMethod)
						{
							case FMRM_FLAT_BOX:
							{
								Up = rot33.getColumn(2);
								if(Up.z < 0)
								{
									Up = -Up;
								}
								break;
							}
							default:
							{
								NxReal Best = 0;
								for(int j = (FluidRotationMethod == FMRM_LONG_BOX ? 1 : 0); j < 3; j++)
								{
									NxVec3 tmp = rot33.getColumn(j);
									NxReal d   = tmp.dot(UpVector);
									if(d > Best)
									{
										Up   = tmp;
										Best = d;
									}
									if(-d > Best)
									{
										Up   = -tmp;
										Best = -d;
									}
								}
								break;
							}
						}

						PoseCorrection = Up.cross(UpVector);
						NxReal Mag = PoseCorrection.magnitude();
						NxReal MaxMag = 0.5f / (1.0f + NxMath::sqrt(LimitSqr));
						if(Mag > MaxMag)
						{
							PoseCorrection *= MaxMag / Mag;
						}
					}

					// Limit angular velocity.
					NxReal MagSqr = AngVel.magnitudeSquared();
					if(MagSqr > LimitSqr)
					{
						AngVel *= NxMath::sqrt(LimitSqr) / NxMath::sqrt(MagSqr);
					}
					
					// Integrate rotation.
					NxVec3 DeltaRot = AngVel * (NxReal)DeltaTime;
					
					// Apply combined rotation.
					NxVec3 Axis  = DeltaRot + PoseCorrection;
					NxReal Angle = Axis.normalize();
					if(Angle > Epsilon)
					{
						if(Angle > MaxRotPerStep)
						{
							Angle = MaxRotPerStep;
						}
						NxQuat TempRot;
						TempRot.fromAngleAxisFast(Angle, Axis);
						Rot = TempRot * Rot;
					}
				}
				break;
			}

			FRotationMatrix kRotMat(N2UQuaternion(NParticleEx.mRot));

			InstanceWriteBuffer[i].Location = Pos;
			InstanceWriteBuffer[i].XAxis = FVector(Size.x * kRotMat.M[0][0], Size.x * kRotMat.M[0][1], Size.x * kRotMat.M[0][2]);
			InstanceWriteBuffer[i].YAxis = FVector(Size.y * kRotMat.M[1][0], Size.y * kRotMat.M[1][1], Size.y * kRotMat.M[1][2]);
			InstanceWriteBuffer[i].ZAxis = FVector(Size.z * kRotMat.M[2][0], Size.z * kRotMat.M[2][1], Size.z * kRotMat.M[2][2]);
		}
	}
	else
	{
		for (INT i=ActiveParticles-1; i>=0; i--)
		{
			const NxFluidParticle   &NParticle   = PhysXFluid.FluidParticleBuffer[i];
			const NxFluidParticleEx &NParticleEx = PhysXFluid.FluidParticleBufferEx[NParticle.mID];

			FLOAT LifeRemaining = NParticle.mLife * InvMaxLife;

			if (LifeRemaining < 0.0f)
			{
				const INT	CurrentIndex	= ParticleIndices[i];
				ParticleIndices[i]	= ParticleIndices[ActiveParticles-1];
				ParticleIndices[ActiveParticles-1]	= CurrentIndex;
				ActiveParticles--;
				continue;
			}

			NxVec3	Size = NParticleEx.mSize;
			if (SizeMultiplyLifeModule)
			{
				FVector SizeScale = SizeMultiplyLifeModule->LifeMultiplier.GetValue(1.0f - LifeRemaining, Component);


				if (SizeMultiplyLifeModule->MultiplyX)
					Size.x *= SizeScale.X;

				if (SizeMultiplyLifeModule->MultiplyY)
					Size.y *= SizeScale.Y;

				if (SizeMultiplyLifeModule->MultiplyZ)
					Size.z *= SizeScale.Z;
			}

			InstanceWriteBuffer[i].Location = N2UPosition(NParticle.mPos);
			InstanceWriteBuffer[i].XAxis = FVector(Size.x, 0.0f, 0.0f);
			InstanceWriteBuffer[i].YAxis = FVector(0.0f, Size.y, 0.0f);
			InstanceWriteBuffer[i].ZAxis = FVector(0.0f, 0.0f, Size.z);
		}
	}
	
	// Hack to make sure we always have enough time to render our particles...
	// TODO: find out why LifeSpan seems to expire faster than the particles...
	if(ActiveParticles > 0)
	{
		AActor *Owner = Component ? Component->GetOwner() : 0;
		if(Owner && Owner->LifeSpan != 0 && Owner->LifeSpan < 1)
		{
			Owner->LifeSpan = 1;
		}
	}
#endif // WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
}

void FParticleMeshNxFluidEmitterInstance::AllocateDynamicEmitter()
{
	// (JPB) The value of bSelected (selected in the editor) was provided by GetDynamicData(),
	// but since we are allocating the emitter earlier, we don't have this information.
	// For now, just set to FALSE.
	UBOOL bSelected = FALSE;

	DynamicEmitter = NULL;

	// Make sure the template is valid
	if (!SpriteTemplate)
	{
		return;
	}

	// If the template is disabled, don't return data.
	UParticleLODLevel* LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
	if ((LODLevel == NULL) ||
		(LODLevel->bEnabled == FALSE))
	{
		return;
	}
	CurrentMaterial = LODLevel->RequiredModule->Material;

	if ((MeshComponentIndex == -1) || (MeshComponentIndex >= Component->SMComponents.Num()))
	{
		// Not initialized?
		return;
	}

	UStaticMeshComponent* MeshComponent = Component->SMComponents(MeshComponentIndex);
	if (MeshComponent == NULL)
	{
		// The mesh component has been GC'd?
		return;
	}

	// Allocate it for now, but we will want to change this to do some form
	// of caching
	if (ActiveParticles > 0)
	{
		// Get the material isntance. If none is present, use the DefaultMaterial
		// Allocate the dynamic data
		FMaterialRenderProxy* MatResource = NULL;
		if (LODLevel->TypeDataModule)
		{
			UParticleModuleTypeDataMesh* MeshTD = CastChecked<UParticleModuleTypeDataMesh>(LODLevel->TypeDataModule);
			if (MeshTD->bOverrideMaterial == TRUE)
			{
				if (CurrentMaterial)
				{
					MatResource = CurrentMaterial->GetRenderProxy(bSelected);
				}
			}
		}
		FDynamicMeshEmitterData* NewEmitterData = ::new FDynamicMeshEmitterData(
			this, 
			MaxActiveParticles, ParticleStride, bRequiresSorting,
			MatResource, 
			LODLevel->RequiredModule->InterpolationMethod, 
			SubUVDataOffset, MeshTypeData->Mesh, MeshComponent,
			(LODLevel->RequiredModule->bUseMaxDrawCount == TRUE) ? LODLevel->RequiredModule->MaxDrawCount : -1
			, TRUE
			);
		check(NewEmitterData);

		// Take scale into account
		NewEmitterData->Scale = FVector(1.0f, 1.0f, 1.0f);
		if (Component)
		{
			check(SpriteTemplate);
			UParticleLODLevel* LODLevel2 = SpriteTemplate->GetCurrentLODLevel(this);
			check(LODLevel2);
			check(LODLevel2->RequiredModule);
			// Take scale into account
			if (LODLevel2->RequiredModule->bUseLocalSpace == FALSE)
			{
				NewEmitterData->Scale *= Component->Scale * Component->Scale3D;
				AActor* Actor = Component->GetOwner();
				if (Actor && !Component->AbsoluteScale)
				{
					NewEmitterData->Scale *= Actor->DrawScale * Actor->DrawScale3D;
				}
			}
		}

		// Fill it in...
		INT		ParticleCount	= ActiveParticles;
		UBOOL	bSorted			= FALSE;

		NewEmitterData->ActiveParticleCount = ActiveParticles;
		NewEmitterData->bSelected = bSelected;
		NewEmitterData->ScreenAlignment = LODLevel->RequiredModule->ScreenAlignment;
		NewEmitterData->bUseLocalSpace = LODLevel->RequiredModule->bUseLocalSpace;
		NewEmitterData->MeshAlignment = MeshTypeData->MeshAlignment;
		NewEmitterData->bMeshRotationActive = MeshRotationActive;
		NewEmitterData->MeshRotationOffset = MeshRotationOffset;
		NewEmitterData->bScaleUV = LODLevel->RequiredModule->bScaleUV;
		NewEmitterData->SubImages_Horizontal = LODLevel->RequiredModule->SubImages_Horizontal;
		NewEmitterData->SubImages_Vertical = LODLevel->RequiredModule->SubImages_Vertical;
		NewEmitterData->SubUVOffset = FVector(0.0f);
		NewEmitterData->EmitterRenderMode = LODLevel->RequiredModule->EmitterRenderMode;
		NewEmitterData->bSelected = bSelected;

		NewEmitterData->InstBufDesc = InstBufDesc;
		InstBufDesc->IncRefCount();

		if (Module_AxisLock && (Module_AxisLock->bEnabled == TRUE))
		{
			NewEmitterData->LockAxisFlag = Module_AxisLock->LockAxisFlags;
			if (Module_AxisLock->LockAxisFlags != EPAL_NONE)
			{
				NewEmitterData->bLockAxis = TRUE;
			}
		}

		// If there are orbit modules, add the orbit module data
		if (LODLevel->OrbitModules.Num() > 0)
		{
			UParticleLODLevel* HighestLODLevel = SpriteTemplate->LODLevels(0);
			UParticleModuleOrbit* LastOrbit = HighestLODLevel->OrbitModules(LODLevel->OrbitModules.Num() - 1);
			check(LastOrbit);

			UINT* LastOrbitOffset = ModuleOffsetMap.Find(LastOrbit);
			NewEmitterData->OrbitModuleOffset = *LastOrbitOffset;
		}

		DynamicEmitter = NewEmitterData;
	}
}


/**
 *	Retrieves the dynamic data for the emitter
 *	
 *	@param	bSelected					Whether the emitter is selected in the editor
 *
 *	@return	FDynamicEmitterDataBase*	The dynamic data, or NULL if it shouldn't be rendered
 */
FDynamicEmitterDataBase* FParticleMeshNxFluidEmitterInstance::GetDynamicData(UBOOL bSelected)
{
	FDynamicMeshEmitterData* NewEmitterData = DynamicEmitter;
	DynamicEmitter = NULL;

	return NewEmitterData;
}

/*-----------------------------------------------------------------------------
	ParticleSpriteNxFluidEmitterInstance.
-----------------------------------------------------------------------------*/

FParticleSpriteNxFluidEmitterInstance::FParticleSpriteNxFluidEmitterInstance(class UParticleModuleTypeDataNxFluid &TypeData) :
FParticleSpriteSubUVEmitterInstance(),
FluidTypeData(TypeData),
PhysXEmitterInstance(TypeData.PhysXFluid,*this)
{
}

void FParticleSpriteNxFluidEmitterInstance::Init(void)
{
	FParticleSpriteSubUVEmitterInstance::Init();
	ActiveParticles = 0;
}

void FParticleSpriteNxFluidEmitterInstance::Tick(FLOAT DeltaTime, UBOOL bSuppressSpawning)
{
	PhysXEmitterInstance.Tick(*this, DeltaTime, bSuppressSpawning);

	if(PhysXEmitterInstance.FluidEmitter )
	{
		FluidTypeData.TickEmitter(*PhysXEmitterInstance.FluidEmitter, DeltaTime);
	}

	// do standard tick...
	INT OldActiveParticles = ActiveParticles;
	// pass in 0 delta time, so the lifetime calculation doesn't get confused
	FParticleEmitterInstance::Tick(0.0f, bSuppressSpawning);
	// so now we need to increment this ourselves:
	SecondsSinceCreation += DeltaTime;
	// after the standard tick function, make sure no more particles got emitted...
	check(ActiveParticles >= OldActiveParticles);
	ActiveParticles = OldActiveParticles;
	// update the bounding box...
	UpdateBoundingBox(DeltaTime);
}

void FParticleSpriteNxFluidEmitterInstance::UpdateBoundingBox(FLOAT DeltaTime)
{
	if(Component)
	{
		if( DeltaTime > 0.0f )
		{
			FParticleSpriteSubUVEmitterInstance::UpdateBoundingBox( DeltaTime );
		}
		else
		{
			PhysXEmitterInstance.UpdateBoundingBox( *this, DeltaTime );
		}
	}
}

void FParticleSpriteNxFluidEmitterInstance::RemovedFromScene(void)
{
	if( PhysXEmitterInstance.FluidEmitter &&
		PhysXEmitterInstance.FluidEmitter == PhysXEmitterInstance.PhysXFluid.PrimaryEmitter )
	{	// This is the primary emitter; need to save off the particle data
		PhysXEmitterInstance.PhysXFluid.CaptureParticleData( this );
	}
	PhysXEmitterInstance.RemovedFromScene();
}

void FParticleSpriteNxFluidEmitterInstance::SyncPhysicsData(void)
{
	FPhysXFluidTypeData * LODLevelPhysXFluid = 0;
	UParticleLODLevel *LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
	UParticleModuleTypeDataNxFluid *TypeData = LODLevel ? Cast<UParticleModuleTypeDataNxFluid>(LODLevel->TypeDataModule) : 0;
	if(TypeData)
	{
		LODLevelPhysXFluid = &TypeData->PhysXFluid;
	}

	PhysXEmitterInstance.SyncPhysicsData( *this, LODLevelPhysXFluid );
}

void FParticleSpriteNxFluidEmitterInstance::InitPhysicsParticleData(DWORD NumParticles)
{
}

void FParticleSpriteNxFluidEmitterInstance::SetParticleData(DWORD NumParticles)
{
#if WITH_NOVODEX && !defined(NX_DISABLE_FLUIDS)
	FPhysXFluidTypeData & FluidData = PhysXEmitterInstance.PhysXFluid;
	NxFluidParticle * ParticleBuffer = FluidData.FluidParticleBuffer;

	if( MaxActiveParticles < (INT)FluidData.FluidMaxParticles )
	{
		INT OldMaxActiveParticles = MaxActiveParticles;
		Resize( FluidData.FluidMaxParticles );
		check( MaxActiveParticles == FluidData.FluidMaxParticles );
		for( INT i = 0; i < MaxActiveParticles; ++i )
		{
			ParticleIndices[FluidData.ParticleRanks[i]] = i;
		}
	}

	check( (INT)FluidData.FluidNumParticles <= MaxActiveParticles );

	UParticleLODLevel *LODLevel = 0;
	INT NumSpawnModules = 0;
	if(SpriteTemplate)
	{
		LODLevel = SpriteTemplate->GetCurrentLODLevel(this);
		if( LODLevel )
		{
			NumSpawnModules = LODLevel->SpawnModules.Num();
		}
	}
	
	// Active particle ID map
	UINT NumBytes = (FluidData.FluidMaxParticles+7)>>3;
	NumBytes = (NumBytes+15)&~15;	// Round up to multiple of 16 bytes, to potentially make memset's job easier
	BYTE * ActiveMap = (BYTE*)appAlloca( NumBytes );
	appMemzero( ActiveMap, NumBytes );

	// Run through fluid buffer and update active particles
	const FLOAT InvMaxLife = FluidData.FluidEmitterParticleLifetime > 0.0f ? 1.0f / FluidData.FluidEmitterParticleLifetime : 1.0f;
	for( INT i = 0; i < FluidData.FluidNumParticles; ++i )
	{
		const NxFluidParticle & NParticle = ParticleBuffer[i];
		const WORD ID = NParticle.mID;

		// Generate inverse map
		ActiveMap[ID>>3] |= 1<<(ID&7);

		DECLARE_PARTICLE(Particle, ParticleData + ParticleStride * ID);
		const FLOAT RelativeTime = 1.0f - (NParticle.mLife * InvMaxLife);

		const WORD Rank = FluidData.ParticleRanks[ID];
		if( Rank >= ActiveParticles )
		{	// Need to activate this ID
			const WORD NextID = ParticleIndices[ActiveParticles];
			ParticleIndices[Rank] = NextID;
			ParticleIndices[ActiveParticles] = ID;
			FluidData.ParticleRanks[NextID] = Rank;
			FluidData.ParticleRanks[ID] = ActiveParticles;
			Particle.RelativeTime = BIG_NUMBER;	// So that the particle will get initialized
			++ActiveParticles;
		}

		// This ID is now in use, if it wasn't already
		if( RelativeTime < Particle.RelativeTime )
		{	// This particle needs to be initialized
			INT SaveActiveParticles = ActiveParticles;	// Module->Spawn uses ActiveParticles to determine which particle to spawn
			ActiveParticles = FluidData.ParticleRanks[ID];
			appMemset( &Particle, 0, ParticleStride );
			for( INT ModIndex = 0; ModIndex < NumSpawnModules; ++ModIndex )
			{
				UParticleModule *Module = LODLevel->SpawnModules(ModIndex);
				check(Module);
				if(Module && Module->bEnabled)
				{
					Module->Spawn(this, 0, 0);
				}
			}
			ActiveParticles = SaveActiveParticles;
		}

		// Set particle data
		Particle.RelativeTime			= RelativeTime;
		Particle.OldLocation			= Particle.Location;
		Particle.Location				= N2UPosition(NParticle.mPos);
		Particle.Velocity				= N2UPosition(NParticle.mVel);
		Particle.OneOverMaxLifetime		= InvMaxLife;
	}

	// Run through current particle data and kill particles that are no longer active
	for( INT i = 0; i < ActiveParticles; )
	{
		const WORD ID = ParticleIndices[i];
		if( ((ActiveMap[ID>>3]>>(ID&7))&1) == 0 )
		{	// No longer active, kill this particle
			--ActiveParticles;
			const WORD LastID = ParticleIndices[ActiveParticles];
			ParticleIndices[i] = LastID;
			ParticleIndices[ActiveParticles] = ID;
			FluidData.ParticleRanks[LastID] = i;
			FluidData.ParticleRanks[ID] = ActiveParticles;
		}
		else
		{
			++i;
		}
	}

	if( ActiveParticles != FluidData.FluidNumParticles )
	{
		debugf(TEXT("Sync error: ActiveParticles = %d, FluidData.FluidNumParticles = %d"), ActiveParticles, FluidData.FluidNumParticles );
		check( ActiveParticles == FluidData.FluidNumParticles );
	}
	ActiveParticles = FluidData.FluidNumParticles;

	// Hack to make sure we always have enough time to render our particles...
	// TODO: find out why LifeSpan seems to expire faster than the particles...
	if(ActiveParticles > 0)
	{
		AActor *Owner = Component ? Component->GetOwner() : 0;
		if(Owner && Owner->LifeSpan != 0 && Owner->LifeSpan < 1)
		{
			Owner->LifeSpan = 1;
		}
	}
#endif
}

