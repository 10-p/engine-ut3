/*=============================================================================
	NxCompatCloth.cpp: PhysX 2's cloth over PhysX 3.4's.

	A cloth mesh is the cooked points and triangles; the fabric PhysX 3.4 solves is made from them when a cloth
	is first made of the mesh. A cloth is a PxCloth whose particles stand in the world (its pose stays the
	identity, as PhysX 2's particles are the world's), each weighing the density times a third of the area of
	its triangles. What is attached is a particle without weight, put where it belongs before every step: a
	place in the world, or a place on a shape that it follows. After every step the particles and their normals
	are written into the application's mesh data, as PhysX 2 writes them.
=============================================================================*/

#include "NxCompatInternal.h"
#include "extensions/PxClothFabricCooker.h"
#include "extensions/PxClothMeshDesc.h"

class NpClothMesh : public NxClothMesh
{
public:
	std::vector<PxVec3>	Points;
	std::vector<PxU32>	Triangles;
	NxU32				Flags;
	/** made when the first cloth of the mesh is, with that scene's gravity (it orders the fabric's phases) */
	PxClothFabric*		Fabric;
	NxU32				Uses;

	NpClothMesh() : Flags(0), Fabric(0), Uses(0) {}
	~NpClothMesh()										{ if( Fabric ) Fabric->release(); }
};

/** What a particle is held to: nothing, a place in the world, or a place on a shape. */
struct FNpClothAttachment
{
	enum EKind { None, Global, Shape };
	EKind			Kind;
	const NpShape*	To;
	PxVec3			At;
	FNpClothAttachment() : Kind(None), To(0), At(0.0f) {}
};

class NpCloth : public NxCloth
{
public:
	NpScene*		Scene;
	PxCloth*		Px;
	NpClothMesh*	Mesh;
	/** the description's values, kept as they were set (some have nothing in PhysX 3.4 to go to) */
	NxClothDesc		Desc;
	std::vector<PxReal>	Weights;
	std::vector<FNpClothAttachment> Attached;
	bool			bAnyAttached;
	/** what addForceAtVertex gave in this frame, as accelerations */
	std::vector<PxVec4>	Pushes;
	bool			bAnyPushed;

	NpCloth() : Scene(0), Px(0), Mesh(0), bAnyAttached(false), bAnyPushed(false) {}

	void ApplyParameters();
	void ApplyFilter();
	void BeforeStep( NxReal Dt );
	void AfterStep();
	void EndFrame();
};

inline NpCloth*			Np( NxCloth* c )				{ return static_cast<NpCloth*>(c); }
inline const NpCloth*	Np( const NxCloth* c )			{ return static_cast<const NpCloth*>(c); }
inline NpClothMesh*		Np( NxClothMesh* m )			{ return static_cast<NpClothMesh*>(m); }
inline const NpClothMesh* Np( const NxClothMesh* m )	{ return static_cast<const NpClothMesh*>(m); }

/*-----------------------------------------------------------------------------
	Meshes.
-----------------------------------------------------------------------------*/

static const NxU32 NP_CLOTH_MESH_TAG = 0x4c43504e;	// "NPCL"

bool NxCookClothMesh( const NxClothMeshDesc& Desc, NxStream& Stream )
{
	if( !Desc.isValid() )
	{
		return false;
	}
	const bool b16 = (Desc.flags & NX_MF_16_BIT_INDICES) != 0;
	Stream.storeDword( NP_CLOTH_MESH_TAG );
	Stream.storeDword( Desc.flags );
	Stream.storeDword( Desc.numVertices );
	Stream.storeDword( Desc.numTriangles );
	for( NxU32 i=0; i<Desc.numVertices; i++ )
	{
		const NxReal* P = (const NxReal*)((const NxU8*)Desc.points + i * Desc.pointStrideBytes);
		Stream.storeFloat( P[0] ).storeFloat( P[1] ).storeFloat( P[2] );
	}
	for( NxU32 i=0; i<Desc.numTriangles; i++ )
	{
		const NxU8* T = (const NxU8*)Desc.triangles + i * Desc.triangleStrideBytes;
		for( int k=0; k<3; k++ )
		{
			Stream.storeDword( b16 ? (NxU32)((const NxU16*)T)[k] : ((const NxU32*)T)[k] );
		}
	}
	return true;
}

NxClothMesh* NxPhysicsSDK::createClothMesh( NxStream& Stream )
{
	if( Stream.readDword() != NP_CLOTH_MESH_TAG )
	{
		NP_WARN( "createClothMesh: not a cloth mesh cooked by this layer" );
		return 0;
	}
	NpClothMesh* Mesh = new NpClothMesh;
	Mesh->Flags = Stream.readDword();
	const NxU32 NumVertices = Stream.readDword(), NumTriangles = Stream.readDword();
	Mesh->Points.resize( NumVertices );
	for( NxU32 i=0; i<NumVertices; i++ )
	{
		Mesh->Points[i].x = Stream.readFloat();
		Mesh->Points[i].y = Stream.readFloat();
		Mesh->Points[i].z = Stream.readFloat();
	}
	Mesh->Triangles.resize( NumTriangles * 3 );
	for( NxU32 i=0; i<NumTriangles * 3; i++ )
	{
		Mesh->Triangles[i] = Stream.readDword();
	}
	GNp.NumClothMeshes++;
	return Mesh;
}

void NxPhysicsSDK::releaseClothMesh( NxClothMesh& InMesh )
{
	NpClothMesh* Mesh = Np(&InMesh);
	if( Mesh->Uses )
	{
		NP_WARN( "releaseClothMesh: a cloth still uses the mesh" );
		return;
	}
	GNp.NumClothMeshes--;
	delete Mesh;
}

NxU32 NxPhysicsSDK::getNbClothMeshes() const			{ return GNp.NumClothMeshes; }
NxU32 NxClothMesh::getReferenceCount()					{ return Np(this)->Uses; }

bool NxClothMesh::saveToDesc( NxClothMeshDesc& Desc ) const
{
	const NpClothMesh* Mesh = Np(this);
	Desc.setToDefault();
	Desc.numVertices = (NxU32)Mesh->Points.size();
	Desc.numTriangles = (NxU32)Mesh->Triangles.size() / 3;
	Desc.pointStrideBytes = sizeof(PxVec3);
	Desc.triangleStrideBytes = 3 * sizeof(PxU32);
	Desc.points = Mesh->Points.empty() ? 0 : &Mesh->Points[0];
	Desc.triangles = Mesh->Triangles.empty() ? 0 : &Mesh->Triangles[0];
	Desc.flags = Mesh->Flags;
	return true;
}

/*-----------------------------------------------------------------------------
	Cloths.
-----------------------------------------------------------------------------*/

NxCloth* NxScene::createCloth( const NxClothDesc& InDesc )
{
	NpScene* S = Np(this);
	if( !InDesc.isValid() )
	{
		return 0;
	}
	NpClothMesh* Mesh = Np(InDesc.clothMesh);
	const PxU32 NumParticles = (PxU32)Mesh->Points.size();
	if( !Mesh->Fabric )
	{
		PxClothMeshDesc MeshDesc;
		MeshDesc.points.data = &Mesh->Points[0];
		MeshDesc.points.count = NumParticles;
		MeshDesc.points.stride = sizeof(PxVec3);
		MeshDesc.triangles.data = &Mesh->Triangles[0];
		MeshDesc.triangles.count = (PxU32)Mesh->Triangles.size() / 3;
		MeshDesc.triangles.stride = 3 * sizeof(PxU32);
		Mesh->Fabric = PxClothFabricCreate( *GNp.Physics, MeshDesc, S->Px->getGravity().getNormalized() );
		if( !Mesh->Fabric )
		{
			NP_WARN( "createCloth: the cloth's fabric could not be made" );
			return 0;
		}
	}

	// Each particle weighs the density times a third of the area of its triangles.
	std::vector<PxReal> Mass( NumParticles, 0.0f );
	for( size_t t=0; t+2<Mesh->Triangles.size(); t+=3 )
	{
		const PxU32 a = Mesh->Triangles[t], b = Mesh->Triangles[t+1], c = Mesh->Triangles[t+2];
		const PxReal Third = (Mesh->Points[b] - Mesh->Points[a]).cross( Mesh->Points[c] - Mesh->Points[a] ).magnitude() * 0.5f / 3.0f * InDesc.density;
		Mass[a] += Third;
		Mass[b] += Third;
		Mass[c] += Third;
	}
	NpCloth* Cloth = new NpCloth;
	Cloth->Scene = S;
	Cloth->Mesh = Mesh;
	Cloth->Desc = InDesc;
	Cloth->userData = InDesc.userData;
	Cloth->Weights.resize( NumParticles );
	Cloth->Attached.resize( NumParticles );
	Cloth->Pushes.assign( NumParticles, PxVec4(0.0f) );
	std::vector<PxClothParticle> Particles( NumParticles );
	const PxTransform Pose = N2P( InDesc.globalPose );
	for( PxU32 i=0; i<NumParticles; i++ )
	{
		Cloth->Weights[i] = Mass[i] > 0.0f ? 1.0f / Mass[i] : 0.0f;
		Particles[i] = PxClothParticle( Pose.transform( Mesh->Points[i] ), (InDesc.flags & NX_CLF_STATIC) ? 0.0f : Cloth->Weights[i] );
	}
	Cloth->Px = GNp.Physics->createCloth( PxTransform(PxIdentity), *Mesh->Fabric, &Particles[0], PxClothFlags() );
	if( !Cloth->Px )
	{
		delete Cloth;
		return 0;
	}
	Cloth->Px->userData = Cloth;
	Mesh->Uses++;
	Cloth->ApplyParameters();
	Cloth->ApplyFilter();
	S->Px->addActor( *Cloth->Px );
	S->Cloths.push_back( Cloth );
	Cloth->AfterStep();
	char Message[128];
	snprintf( Message, sizeof(Message), "cloth made: %u particles, %u triangles", NumParticles, (unsigned)Mesh->Triangles.size() / 3 );
	NpReport( NXE_DB_INFO, Message, __FILE__, __LINE__ );
	return Cloth;
}

void NxScene::releaseCloth( NxCloth& InCloth )
{
	NpScene* S = Np(this);
	NpCloth* Cloth = Np(&InCloth);
	for( size_t i=0; i<S->Cloths.size(); i++ )
	{
		if( S->Cloths[i] == Cloth )
		{
			S->Cloths.erase( S->Cloths.begin() + i );
			break;
		}
	}
	if( Cloth->Px )
	{
		Cloth->Px->release();
	}
	Cloth->Mesh->Uses--;
	delete Cloth;
}

NxU32 NxScene::getNbCloths() const						{ return (NxU32)Np(this)->Cloths.size(); }
NxCloth** NxScene::getCloths()							{ NpScene* S = Np(this); return S->Cloths.empty() ? 0 : &S->Cloths[0]; }

/** PhysX 2's values as PhysX 3.4's: the iterations a step as the solver's frequency. */
void NpCloth::ApplyParameters()
{
	const NxReal StepDt = Scene->StepDt > 0.0f ? Scene->StepDt : 1.0f / 60.0f;
	const NxReal Frequency = PxMax( 1u, Desc.solverIterations ) / StepDt;
	Px->setSolverFrequency( Frequency );
	// (PhysX 2.7's stiffnesses are a step's: they act at the step's rate, whatever the iterations)
	Px->setStiffnessFrequency( 1.0f / StepDt );
	const PxClothStretchConfig Stretch( PxClamp( Desc.stretchingStiffness, 0.0f, 1.0f ) );
	Px->setStretchConfig( PxClothFabricPhaseType::eVERTICAL, Stretch );
	Px->setStretchConfig( PxClothFabricPhaseType::eHORIZONTAL, Stretch );
	Px->setStretchConfig( PxClothFabricPhaseType::eSHEARING, Stretch );
	Px->setStretchConfig( PxClothFabricPhaseType::eBENDING, PxClothStretchConfig( (Desc.flags & NX_CLF_BENDING) ? PxClamp( Desc.bendingStiffness, 0.0f, 1.0f ) : 0.0f ) );
	Px->setDampingCoefficient( PxVec3( (Desc.flags & NX_CLF_DAMPING) ? PxClamp( Desc.dampingCoefficient, 0.0f, 1.0f ) : 0.0f ) );
	Px->setFrictionCoefficient( PxClamp( Desc.friction, 0.0f, 1.0f ) );
	Px->setExternalAcceleration( N2P( Desc.externalAcceleration ) );
	Px->setActorFlag( PxActorFlag::eDISABLE_GRAVITY, !(Desc.flags & NX_CLF_GRAVITY) );
	Px->setClothFlag( PxClothFlag::eSCENE_COLLISION, !(Desc.flags & NX_CLF_DISABLE_COLLISION) );
	const PxReal Thickness = PxMax( Desc.thickness, 0.0f );
	Px->setContactOffset( Thickness + 0.01f );
	Px->setRestOffset( Thickness );
	Px->setSelfCollisionDistance( (Desc.flags & NX_CLF_SELFCOLLISION) ? 2.0f * Thickness : 0.0f );
	if( Desc.sleepLinearVelocity >= 0.0f )
	{
		Px->setSleepLinearVelocity( Desc.sleepLinearVelocity );
	}
	// (a static cloth is not moved: all its particles without weight; its attachments stay as they are)
	PxClothParticleData* Data = Px->lockParticleData( PxDataAccessFlag::eWRITABLE );
	if( Data )
	{
		for( size_t i=0; i<Weights.size(); i++ )
		{
			Data->particles[i].invWeight = ((Desc.flags & NX_CLF_STATIC) || Attached[i].Kind != FNpClothAttachment::None) ? 0.0f : Weights[i];
			Data->previousParticles[i].invWeight = Data->particles[i].invWeight;
		}
		Data->unlock();
	}
}

/** The cloth's groups mask in its filter data, for the scene's filter to read (NpScene::pairFound). */
void NpCloth::ApplyFilter()
{
	PxFilterData Data;
	Data.word0 = Desc.groupsMask.bits0;
	Data.word1 = Desc.groupsMask.bits1;
	Data.word2 = Desc.groupsMask.bits2;
	Data.word3 = Desc.groupsMask.bits3;
	Px->setSimulationFilterData( Data );
}

static PxVec3 NpAttachedAt( const FNpClothAttachment& A )
{
	if( A.Kind == FNpClothAttachment::Shape && A.To && A.To->Px && A.To->Actor && A.To->Actor->Px )
	{
		return PxShapeExt::getGlobalPose( *A.To->Px, *A.To->Actor->Px ).transform( A.At );
	}
	return A.At;
}

/** Before a step: what is attached is put where it belongs, what was pushed in the frame is given as accelerations. */
void NpCloth::BeforeStep( NxReal Dt )
{
	if( bAnyAttached )
	{
		PxClothParticleData* Data = Px->lockParticleData( PxDataAccessFlag::eWRITABLE );
		if( Data )
		{
			for( size_t i=0; i<Attached.size(); i++ )
			{
				if( Attached[i].Kind != FNpClothAttachment::None )
				{
					Data->previousParticles[i].pos = Data->particles[i].pos;
					Data->particles[i].pos = NpAttachedAt( Attached[i] );
					Data->particles[i].invWeight = Data->previousParticles[i].invWeight = 0.0f;
				}
			}
			Data->unlock();
		}
	}
	if( bAnyPushed )
	{
		Px->setParticleAccelerations( &Pushes[0] );
	}
}

/** After a step: the particles and their normals into the application's mesh data. */
void NpCloth::AfterStep()
{
	const NxMeshData& Out = Desc.meshData;
	PxClothParticleData* Data = Px->lockParticleData( PxDataAccessFlag::eREADABLE );
	if( !Data )
	{
		return;
	}
	const PxU32 NumParticles = Px->getNbParticles();
	const PxU32 NumVerts = PxMin( NumParticles, Out.maxVertices );
	std::vector<PxVec3> Normals( NumParticles, PxVec3(0.0f) );
	const std::vector<PxU32>& Tris = Mesh->Triangles;
	for( size_t t=0; t+2<Tris.size(); t+=3 )
	{
		const PxVec3 N = (Data->particles[Tris[t+1]].pos - Data->particles[Tris[t]].pos).cross( Data->particles[Tris[t+2]].pos - Data->particles[Tris[t]].pos );
		Normals[Tris[t]] += N;
		Normals[Tris[t+1]] += N;
		Normals[Tris[t+2]] += N;
	}
	for( PxU32 i=0; i<NumVerts; i++ )
	{
		if( Out.verticesPosBegin )
		{
			*(NxVec3*)((NxU8*)Out.verticesPosBegin + i * Out.verticesPosByteStride) = P2N( Data->particles[i].pos );
		}
		if( Out.verticesNormalBegin )
		{
			PxVec3 N = Normals[i];
			N.normalizeSafe();
			*(NxVec3*)((NxU8*)Out.verticesNormalBegin + i * Out.verticesNormalByteStride) = P2N(N);
		}
	}
	Data->unlock();
	const NxU32 NumIndices = (NxU32)PxMin( (PxU32)Tris.size(), Out.maxIndices );
	if( Out.indicesBegin )
	{
		const bool b16 = (Out.flags & NX_MDF_16_BIT_INDICES) != 0;
		for( NxU32 i=0; i<NumIndices; i++ )
		{
			NxU8* At = (NxU8*)Out.indicesBegin + i * Out.indicesByteStride;
			if( b16 )
			{
				*(NxU16*)At = (NxU16)Tris[i];
			}
			else
			{
				*(NxU32*)At = Tris[i];
			}
		}
	}
	if( Out.numVerticesPtr )
	{
		*Out.numVerticesPtr = NumVerts;
	}
	if( Out.numIndicesPtr )
	{
		*Out.numIndicesPtr = NumIndices;
	}
	if( Out.numParentIndicesPtr )
	{
		*Out.numParentIndicesPtr = 0;
	}
	if( Out.dirtyBufferFlagsPtr )
	{
		*Out.dirtyBufferFlagsPtr |= NX_MDF_VERTICES_POS_DIRTY | NX_MDF_VERTICES_NORMAL_DIRTY | NX_MDF_INDICES_DIRTY;
	}
}

/** At the end of the frame's steps: the frame's pushes are spent. */
void NpCloth::EndFrame()
{
	if( bAnyPushed )
	{
		std::fill( Pushes.begin(), Pushes.end(), PxVec4(0.0f) );
		Px->setParticleAccelerations( &Pushes[0] );
		bAnyPushed = false;
	}
}

void NpScene::ClothsBeforeStep( NxReal Dt )
{
	for( size_t i=0; i<Cloths.size(); i++ )
	{
		static_cast<NpCloth*>(Cloths[i])->BeforeStep(Dt);
	}
}

void NpScene::ClothsAfterStep()
{
	// (NXCOMPAT_LOG: every sixtieth step each cloth's middle, size and whether it sleeps)
	static const bool bLog = getenv("NXCOMPAT_LOG") != 0;
	for( size_t i=0; i<Cloths.size(); i++ )
	{
		NpCloth* Cloth = static_cast<NpCloth*>(Cloths[i]);
		Cloth->AfterStep();
		if( bLog && NumSteps % 60 == 0 )
		{
			const PxBounds3 B = Cloth->Px->getWorldBounds();
			char Message[192];
			snprintf( Message, sizeof(Message), "cloth %u at step %u: middle %.3f %.3f %.3f size %.3f %.3f %.3f%s", (unsigned)i, (unsigned)NumSteps,
				B.getCenter().x, B.getCenter().y, B.getCenter().z, B.getDimensions().x, B.getDimensions().y, B.getDimensions().z, Cloth->Px->isSleeping() ? " asleep" : "" );
			NpReport( NXE_DB_INFO, Message, __FILE__, __LINE__ );
		}
	}
}

void NpScene::ClothsEndFrame()
{
	for( size_t i=0; i<Cloths.size(); i++ )
	{
		static_cast<NpCloth*>(Cloths[i])->EndFrame();
	}
}

/*-----------------------------------------------------------------------------
	The cloth's calls.
-----------------------------------------------------------------------------*/

NxScene& NxCloth::getScene() const						{ return *Np(this)->Scene; }
NxClothMesh* NxCloth::getClothMesh() const				{ return Np(this)->Mesh; }
NxU32 NxCloth::getNumberOfParticles()					{ return Np(this)->Px->getNbParticles(); }
NxMeshData NxCloth::getMeshData()						{ return Np(this)->Desc.meshData; }
void NxCloth::getWorldBounds( NxBounds3& Bounds ) const	{ const PxBounds3 B = Np(this)->Px->getWorldBounds(); Bounds.set( P2N(B.minimum), P2N(B.maximum) ); }

void NxCloth::setGlobalPose( const NxMat34& InPose )
{
	// (the whole sheet moved from where its pose was to the new one: PhysX 2 places every particle so)
	NpCloth* C = Np(this);
	const PxTransform From = N2P( C->Desc.globalPose ), To = N2P( InPose );
	const PxTransform Move = To * From.getInverse();
	PxClothParticleData* Data = C->Px->lockParticleData( PxDataAccessFlag::eWRITABLE );
	if( Data )
	{
		for( PxU32 i=0; i<C->Px->getNbParticles(); i++ )
		{
			Data->particles[i].pos = Move.transform( Data->particles[i].pos );
			Data->previousParticles[i].pos = Move.transform( Data->previousParticles[i].pos );
		}
		Data->unlock();
	}
	C->Desc.globalPose = InPose;
}

void NxCloth::getPositions( void* Buffer, NxU32 ByteStride )
{
	NpCloth* C = Np(this);
	PxClothParticleData* Data = C->Px->lockParticleData( PxDataAccessFlag::eREADABLE );
	if( Data )
	{
		for( PxU32 i=0; i<C->Px->getNbParticles(); i++ )
		{
			*(NxVec3*)((NxU8*)Buffer + i * ByteStride) = P2N( Data->particles[i].pos );
		}
		Data->unlock();
	}
}

void NxCloth::setPositions( void* Buffer, NxU32 ByteStride )
{
	NpCloth* C = Np(this);
	PxClothParticleData* Data = C->Px->lockParticleData( PxDataAccessFlag::eWRITABLE );
	if( Data )
	{
		for( PxU32 i=0; i<C->Px->getNbParticles(); i++ )
		{
			// (moved, not set going: the step before is moved with it)
			const PxVec3 To = N2P( *(const NxVec3*)((const NxU8*)Buffer + i * ByteStride) );
			Data->previousParticles[i].pos += To - Data->particles[i].pos;
			Data->particles[i].pos = To;
		}
		Data->unlock();
	}
}

void NxCloth::getVelocities( void* Buffer, NxU32 ByteStride )
{
	NpCloth* C = Np(this);
	const PxReal Dt = C->Px->getPreviousTimeStep() > 0.0f ? C->Px->getPreviousTimeStep() : (C->Scene->StepDt > 0.0f ? C->Scene->StepDt : 1.0f / 60.0f);
	PxClothParticleData* Data = C->Px->lockParticleData( PxDataAccessFlag::eREADABLE );
	if( Data )
	{
		for( PxU32 i=0; i<C->Px->getNbParticles(); i++ )
		{
			*(NxVec3*)((NxU8*)Buffer + i * ByteStride) = P2N( (Data->particles[i].pos - Data->previousParticles[i].pos) / Dt );
		}
		Data->unlock();
	}
}

void NxCloth::setVelocities( void* Buffer, NxU32 ByteStride )
{
	NpCloth* C = Np(this);
	const PxReal Dt = C->Px->getPreviousTimeStep() > 0.0f ? C->Px->getPreviousTimeStep() : (C->Scene->StepDt > 0.0f ? C->Scene->StepDt : 1.0f / 60.0f);
	PxClothParticleData* Data = C->Px->lockParticleData( PxDataAccessFlag::eWRITABLE );
	if( Data )
	{
		for( PxU32 i=0; i<C->Px->getNbParticles(); i++ )
		{
			Data->previousParticles[i].pos = Data->particles[i].pos - N2P( *(const NxVec3*)((const NxU8*)Buffer + i * ByteStride) ) * Dt;
		}
		Data->unlock();
	}
}

/*-----------------------------------------------------------------------------
	Attachments.
-----------------------------------------------------------------------------*/

static void NpAttach( NpCloth* C, PxU32 i, FNpClothAttachment::EKind Kind, const NpShape* To, const PxVec3& At )
{
	C->Attached[i].Kind = Kind;
	C->Attached[i].To = To;
	C->Attached[i].At = At;
	C->bAnyAttached = true;
}

/** Every particle inside or within the cloth's thickness of a shape is held to it where it is. */
static void NpAttachTouching( NpCloth* C, const NpShape* Only )
{
	const PxReal Radius = PxMax( C->Desc.thickness, 1.0e-3f );
	std::vector<PxVec3> At( C->Px->getNbParticles() );
	C->getPositions( &At[0], sizeof(PxVec3) );
	for( PxU32 i=0; i<(PxU32)At.size(); i++ )
	{
		PxOverlapBuffer Hit;
		PxQueryFilterData Filter( PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::eANY_HIT );
		if( Only )
		{
			if( Only->Px && Only->Actor && Only->Actor->Px )
			{
				const PxTransform Pose = PxShapeExt::getGlobalPose( *Only->Px, *Only->Actor->Px );
				if( PxGeometryQuery::overlap( PxSphereGeometry(Radius), PxTransform(At[i]), Only->Px->getGeometry().any(), Pose ) )
				{
					NpAttach( C, i, FNpClothAttachment::Shape, Only, Pose.transformInv( At[i] ) );
				}
			}
			continue;
		}
		if( C->Scene->Px->overlap( PxSphereGeometry(Radius), PxTransform(At[i]), Hit, Filter ) && Hit.hasBlock )
		{
			const NpShape* To = (const NpShape*)Hit.block.shape->userData;
			if( To && To->Type != NX_SHAPE_WHEEL && To->Actor && To->Actor->Px )
			{
				const PxTransform Pose = PxShapeExt::getGlobalPose( *Hit.block.shape, *Hit.block.actor );
				NpAttach( C, i, FNpClothAttachment::Shape, To, Pose.transformInv( At[i] ) );
			}
		}
	}
	C->ApplyParameters();
}

void NxCloth::attachToShape( const NxShape* Shape, NxU32 AttachmentFlags )		{ if( Shape ) NpAttachTouching( Np(this), Np(Shape) ); }
void NxCloth::attachToCollidingShapes( NxU32 AttachmentFlags )					{ NpAttachTouching( Np(this), 0 ); }

void NxCloth::attachToCore( NxActor* Actor, NxReal ImpulseThreshold, NxReal PenetrationDepth, NxReal MaxDeformationDistance )
{
	NpActor* A = Actor ? Np(Actor) : 0;
	for( size_t s=0; A && s<A->Shapes.size(); s++ )
	{
		attachToShape( A->Shapes[s], 0 );
	}
}

void NxCloth::detachFromShape( const NxShape* Shape )
{
	NpCloth* C = Np(this);
	for( size_t i=0; i<C->Attached.size(); i++ )
	{
		if( C->Attached[i].Kind == FNpClothAttachment::Shape && C->Attached[i].To == Np(Shape) )
		{
			C->Attached[i] = FNpClothAttachment();
		}
	}
	C->ApplyParameters();
}

void NxCloth::attachVertexToShape( NxU32 VertexId, const NxShape* Shape, const NxVec3& LocalPos, NxU32 AttachmentFlags )
{
	NpCloth* C = Np(this);
	if( VertexId < C->Attached.size() && Shape )
	{
		NpAttach( C, VertexId, FNpClothAttachment::Shape, Np(Shape), N2P(LocalPos) );
		C->ApplyParameters();
	}
}

void NxCloth::attachVertexToGlobalPosition( NxU32 VertexId, const NxVec3& Pos )
{
	NpCloth* C = Np(this);
	if( VertexId < C->Attached.size() )
	{
		const bool bWas = C->Attached[VertexId].Kind != FNpClothAttachment::None;
		NpAttach( C, VertexId, FNpClothAttachment::Global, 0, N2P(Pos) );
		if( !bWas )
		{
			C->ApplyParameters();
		}
	}
}

void NxCloth::freeVertex( NxU32 VertexId )
{
	NpCloth* C = Np(this);
	if( VertexId < C->Attached.size() )
	{
		C->Attached[VertexId] = FNpClothAttachment();
		C->ApplyParameters();
	}
}

/*-----------------------------------------------------------------------------
	Forces, the ray, and the values.
-----------------------------------------------------------------------------*/

void NxCloth::addForceAtVertex( const NxVec3& Force, NxU32 VertexId, NxForceMode Mode )
{
	NpCloth* C = Np(this);
	if( VertexId >= C->Weights.size() )
	{
		return;
	}
	const PxReal Dt = C->Scene->StepDt > 0.0f ? C->Scene->StepDt : 1.0f / 60.0f;
	PxVec3 Accel = N2P(Force);
	switch( Mode )
	{
		case NX_FORCE:				Accel *= C->Weights[VertexId]; break;
		case NX_IMPULSE:
		case NX_SMOOTH_IMPULSE:		Accel *= C->Weights[VertexId] / Dt; break;
		case NX_VELOCITY_CHANGE:
		case NX_SMOOTH_VELOCITY_CHANGE:	Accel *= 1.0f / Dt; break;
		default:					break;
	}
	C->Pushes[VertexId] += PxVec4( Accel, 0.0f );
	C->bAnyPushed = true;
}

void NxCloth::setExternalAcceleration( NxVec3 Acceleration )	{ NpCloth* C = Np(this); C->Desc.externalAcceleration = Acceleration; C->Px->setExternalAcceleration( N2P(Acceleration) ); }
NxVec3 NxCloth::getExternalAcceleration() const				{ return Np(this)->Desc.externalAcceleration; }

bool NxCloth::raycast( const NxRay& WorldRay, NxVec3& Hit, NxU32& VertexId )
{
	NpCloth* C = Np(this);
	std::vector<PxVec3> At( C->Px->getNbParticles() );
	if( At.empty() )
	{
		return false;
	}
	getPositions( &At[0], sizeof(PxVec3) );
	const PxVec3 Orig = N2P(WorldRay.orig), Dir = N2P(WorldRay.dir);
	PxReal Best = PX_MAX_F32;
	const std::vector<PxU32>& Tris = C->Mesh->Triangles;
	for( size_t t=0; t+2<Tris.size(); t+=3 )
	{
		// (Moeller and Trumbore, both faces)
		const PxVec3 &A = At[Tris[t]], &B = At[Tris[t+1]], &D = At[Tris[t+2]];
		const PxVec3 E1 = B - A, E2 = D - A, P = Dir.cross(E2);
		const PxReal Det = E1.dot(P);
		if( PxAbs(Det) < 1.0e-12f )
		{
			continue;
		}
		const PxVec3 T = Orig - A;
		const PxReal u = T.dot(P) / Det;
		const PxVec3 Q = T.cross(E1);
		const PxReal v = Dir.dot(Q) / Det, Dist = E2.dot(Q) / Det;
		if( u < 0.0f || v < 0.0f || u + v > 1.0f || Dist < 0.0f || Dist >= Best )
		{
			continue;
		}
		Best = Dist;
		Hit = P2N( Orig + Dir * Dist );
		VertexId = u > v ? (u > 1.0f - u - v ? Tris[t+1] : Tris[t]) : (v > 1.0f - u - v ? Tris[t+2] : Tris[t]);
	}
	return Best < PX_MAX_F32;
}

void NxCloth::setFlags( NxU32 Flags )						{ NpCloth* C = Np(this); C->Desc.flags = Flags; C->ApplyParameters(); }
NxU32 NxCloth::getFlags() const								{ return Np(this)->Desc.flags; }
void NxCloth::setThickness( NxReal Thickness )				{ NpCloth* C = Np(this); C->Desc.thickness = Thickness; C->ApplyParameters(); }
NxReal NxCloth::getThickness() const						{ return Np(this)->Desc.thickness; }
NxReal NxCloth::getDensity() const							{ return Np(this)->Desc.density; }
void NxCloth::setBendingStiffness( NxReal Stiffness )		{ NpCloth* C = Np(this); C->Desc.bendingStiffness = Stiffness; C->ApplyParameters(); }
NxReal NxCloth::getBendingStiffness() const					{ return Np(this)->Desc.bendingStiffness; }
void NxCloth::setStretchingStiffness( NxReal Stiffness )	{ NpCloth* C = Np(this); C->Desc.stretchingStiffness = Stiffness; C->ApplyParameters(); }
NxReal NxCloth::getStretchingStiffness() const				{ return Np(this)->Desc.stretchingStiffness; }
void NxCloth::setDampingCoefficient( NxReal Damping )		{ NpCloth* C = Np(this); C->Desc.dampingCoefficient = Damping; C->ApplyParameters(); }
NxReal NxCloth::getDampingCoefficient() const				{ return Np(this)->Desc.dampingCoefficient; }
void NxCloth::setFriction( NxReal Friction )				{ NpCloth* C = Np(this); C->Desc.friction = Friction; C->ApplyParameters(); }
NxReal NxCloth::getFriction() const							{ return Np(this)->Desc.friction; }
void NxCloth::setPressure( NxReal Pressure )				{ Np(this)->Desc.pressure = Pressure; }
NxReal NxCloth::getPressure() const							{ return Np(this)->Desc.pressure; }
void NxCloth::setTearFactor( NxReal Factor )				{ Np(this)->Desc.tearFactor = Factor; }
NxReal NxCloth::getTearFactor() const						{ return Np(this)->Desc.tearFactor; }
void NxCloth::setAttachmentTearFactor( NxReal Factor )		{ Np(this)->Desc.attachmentTearFactor = Factor; }
NxReal NxCloth::getAttachmentTearFactor() const				{ return Np(this)->Desc.attachmentTearFactor; }
void NxCloth::setCollisionResponseCoefficient( NxReal Coefficient )	{ Np(this)->Desc.collisionResponseCoefficient = Coefficient; }
NxReal NxCloth::getCollisionResponseCoefficient() const		{ return Np(this)->Desc.collisionResponseCoefficient; }
void NxCloth::setAttachmentResponseCoefficient( NxReal Coefficient )	{ Np(this)->Desc.attachmentResponseCoefficient = Coefficient; }
NxReal NxCloth::getAttachmentResponseCoefficient() const	{ return Np(this)->Desc.attachmentResponseCoefficient; }
void NxCloth::setSolverIterations( NxU32 Iterations )		{ NpCloth* C = Np(this); C->Desc.solverIterations = Iterations; C->ApplyParameters(); }
NxU32 NxCloth::getSolverIterations() const					{ return Np(this)->Desc.solverIterations; }
void NxCloth::setSleepLinearVelocity( NxReal Threshold )	{ NpCloth* C = Np(this); C->Desc.sleepLinearVelocity = Threshold; C->ApplyParameters(); }
NxReal NxCloth::getSleepLinearVelocity() const				{ const NpCloth* C = Np(this); return C->Desc.sleepLinearVelocity >= 0.0f ? C->Desc.sleepLinearVelocity : C->Px->getSleepLinearVelocity(); }
void NxCloth::setGroup( NxCollisionGroup Group )			{ Np(this)->Desc.collisionGroup = Group; }
NxCollisionGroup NxCloth::getGroup() const					{ return Np(this)->Desc.collisionGroup; }
void NxCloth::setGroupsMask( const NxGroupsMask& Mask )		{ NpCloth* C = Np(this); C->Desc.groupsMask = Mask; C->ApplyFilter(); }
const NxGroupsMask NxCloth::getGroupsMask() const			{ return Np(this)->Desc.groupsMask; }
void NxCloth::setValidBounds( const NxBounds3& Bounds )		{ Np(this)->Desc.validBounds = Bounds; }
void NxCloth::getValidBounds( NxBounds3& Bounds ) const		{ Bounds = Np(this)->Desc.validBounds; }

bool NxCloth::isSleeping() const							{ return Np(this)->Px->isSleeping(); }
void NxCloth::putToSleep()									{ Np(this)->Px->putToSleep(); }

void NxCloth::wakeUp( NxReal WakeCounterValue )
{
	NpCloth* C = Np(this);
	C->Px->wakeUp();
	if( WakeCounterValue > 0.0f )
	{
		C->Px->setWakeCounter( WakeCounterValue );
	}
}
