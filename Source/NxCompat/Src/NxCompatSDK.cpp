/*=============================================================================
	NxCompatSDK.cpp: the library object, cooking and the mesh objects.
=============================================================================*/

#include "NxCompatInternal.h"
#include "NxQuickLoad.h"
#include "solver/PxMaterial27.h"
#include "cooking/PxConvexHull27.h"
#include "cooking/PxTriangleMesh27.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

NpGlobals GNp;

void NpReport( NxErrorCode Code, const char* Message, const char* File, int Line )
{
	// (the engine's own stream writes under a log category that is suppressed by default: with NXCOMPAT_LOG
	// set in the environment the messages of PhysX and of this layer also go to the standard error stream)
	static const bool bToStderr = getenv("NXCOMPAT_LOG") != 0;
	if( bToStderr )
	{
		fprintf( stderr, "NxCompat (%i): %s\n", (int)Code, Message );
	}
	if( GNp.Output )
	{
		GNp.Output->reportError( Code, Message, File, Line );
	}
}

/*-----------------------------------------------------------------------------
	Memory and messages of PhysX 3.4, through the application's objects.
-----------------------------------------------------------------------------*/

/** PhysX wants blocks aligned to 16 bytes; the application's allocator promises less. */
class FNpAllocator : public PxAllocatorCallback
{
public:
	virtual void* allocate( size_t Size, const char*, const char*, int )
	{
		if( !Size )
		{
			return 0;
		}
		const size_t Total = Size + 16 + sizeof(void*);
		void* Raw = GNp.Allocator ? GNp.Allocator->malloc(Total) : ::malloc(Total);
		if( !Raw )
		{
			return 0;
		}
		size_t Address = ((size_t)Raw + sizeof(void*) + 15) & ~(size_t)15;
		((void**)Address)[-1] = Raw;
		return (void*)Address;
	}
	virtual void deallocate( void* Ptr )
	{
		if( Ptr )
		{
			void* Raw = ((void**)Ptr)[-1];
			if( GNp.Allocator )
			{
				GNp.Allocator->free(Raw);
			}
			else
			{
				::free(Raw);
			}
		}
	}
};

class FNpErrorCallback : public PxErrorCallback
{
public:
	virtual void reportError( PxErrorCode::Enum Code, const char* Message, const char* File, int Line )
	{
		NxErrorCode NxCode = NXE_DB_WARNING;
		switch( Code )
		{
			case PxErrorCode::eDEBUG_INFO:			NxCode = NXE_DB_INFO; break;
			case PxErrorCode::eDEBUG_WARNING:
			case PxErrorCode::ePERF_WARNING:		NxCode = NXE_DB_WARNING; break;
			case PxErrorCode::eINVALID_PARAMETER:	NxCode = NXE_INVALID_PARAMETER; break;
			case PxErrorCode::eINVALID_OPERATION:	NxCode = NXE_INVALID_OPERATION; break;
			case PxErrorCode::eOUT_OF_MEMORY:		NxCode = NXE_OUT_OF_MEMORY; break;
			default:								NxCode = NXE_INTERNAL_ERROR; break;
		}
		NpReport( NxCode, Message, File, Line );
	}
};

static FNpAllocator		GNpAllocator;
static FNpErrorCallback	GNpErrorCallback;

/*-----------------------------------------------------------------------------
	The library object.
-----------------------------------------------------------------------------*/

class NpPhysicsSDK : public NxPhysicsSDK
{
};

static NpPhysicsSDK		GNpSdk;
static NxFoundationSDK	GNpFoundationSdk;
static NxRemoteDebugger	GNpRemoteDebugger;

class FNpDefaultAllocator : public NxUserAllocator
{
public:
	virtual void* mallocDEBUG( size_t Size, const char*, int )	{ return ::malloc(Size); }
	virtual void* malloc( size_t Size )							{ return ::malloc(Size); }
	virtual void* realloc( void* Memory, size_t Size )			{ return ::realloc( Memory, Size ); }
	virtual void free( void* Memory )							{ ::free(Memory); }
};
static FNpDefaultAllocator GNpDefaultAllocator;

NxUserAllocator& NxFoundationSDK::getAllocator()
{
	return GNp.Allocator ? *GNp.Allocator : GNpDefaultAllocator;
}

NxRemoteDebugger* NxFoundationSDK::getRemoteDebugger()
{
	return &GNpRemoteDebugger;
}

static PxCookingParams MakeCookingParams()
{
	PxCookingParams Params( GNp.Physics->getTolerancesScale() );
	// (meshes are cleaned and welded: the engine's are whatever a level designer made)
	Params.meshPreprocessParams = PxMeshPreprocessingFlag::eWELD_VERTICES;
	Params.meshWeldTolerance = 0.001f;
	return Params;
}

NxPhysicsSDK* NxCreatePhysicsSDK( NxU32 SdkVersion, NxUserAllocator* Allocator, NxUserOutputStream* OutputStream )
{
	if( GNp.Physics )
	{
		return &GNpSdk;
	}
	GNp.Allocator = Allocator;
	GNp.Output = OutputStream;
	for( int i=0; i<NX_PARAMS_NUM_VALUES; i++ )
	{
		GNp.Params[i] = 0.0f;
	}
	// (what a new PhysX 2.7.3 SDK answers for each parameter before it is set: probes/sdk-parameters; the layer's
	// step reads only the skin width, the bounce threshold, the largest spin and the sleep speeds)
	GNp.Params[NX_PENALTY_FORCE] = 0.8f;
	GNp.Params[NX_SKIN_WIDTH] = 0.025f;
	GNp.Params[NX_DEFAULT_SLEEP_LIN_VEL_SQUARED] = 0.15f * 0.15f;
	GNp.Params[NX_DEFAULT_SLEEP_ANG_VEL_SQUARED] = 0.14f * 0.14f;
	GNp.Params[NX_BOUNCE_THRESHOLD] = -2.0f;
	GNp.Params[NX_DYN_FRICT_SCALING] = 1.0f;
	GNp.Params[NX_STA_FRICT_SCALING] = 1.0f;
	GNp.Params[NX_MAX_ANGULAR_VELOCITY] = 7.0f;
	GNp.Params[NX_ADAPTIVE_FORCE] = 1.0f;
	GNp.Params[NX_COLL_VETO_JOINTED] = 1.0f;
	GNp.Params[NX_TRIGGER_TRIGGER_CALLBACK] = 1.0f;
	GNp.Params[NX_CCD_EPSILON] = 0.01f;
	GNp.Params[NX_BBOX_NOISE_LEVEL] = 0.001f;
	GNp.Params[NX_IMPLICIT_SWEEP_CACHE_SIZE] = 5.0f;
	GNp.Params[NX_DEFAULT_SLEEP_ENERGY] = 0.005f;
	GNp.Params[NX_CONSTANT_FLUID_MAX_PACKETS] = 924.0f;
	GNp.Params[NX_CONSTANT_FLUID_MAX_PARTICLES_PER_STEP] = 4096.0f;
	GNp.CookingParams.targetPlatform = PLATFORM_PC;
	GNp.CookingParams.skinWidth = 0.025f;
	GNp.CookingParams.hintCollisionSpeed = false;

	GNp.Foundation = PxCreateFoundation( PX_FOUNDATION_VERSION, GNpAllocator, GNpErrorCallback );
	if( !GNp.Foundation )
	{
		return 0;
	}
	// (the engine's lengths are scaled so that a unit is about a metre: PhysX's own default scale)
	PxTolerancesScale Scale;
	GNp.Physics = PxCreatePhysics( PX_PHYSICS_VERSION, *GNp.Foundation, Scale, false, 0 );
	if( !GNp.Physics )
	{
		GNp.Foundation->release();
		GNp.Foundation = 0;
		return 0;
	}
	PxInitExtensions( *GNp.Physics, 0 );
	PxRegisterHeightFields( *GNp.Physics );
	GNp.Cooking = PxCreateCooking( PX_PHYSICS_VERSION, *GNp.Foundation, MakeCookingParams() );
	return &GNpSdk;
}

void NxReleasePhysicsSDK( NxPhysicsSDK* Sdk )
{
	if( GNp.Cooking )
	{
		GNp.Cooking->release();
		GNp.Cooking = 0;
	}
	if( GNp.Physics )
	{
		PxCloseExtensions();
		GNp.Physics->release();
		GNp.Physics = 0;
	}
	if( GNp.Foundation )
	{
		GNp.Foundation->release();
		GNp.Foundation = 0;
	}
}

bool NxPhysicsSDK::setParameter( NxParameter Param, NxReal Value )
{
	if( Param >= 0 && Param < NX_PARAMS_NUM_VALUES )
	{
		GNp.Params[Param] = Value;
		return true;
	}
	return false;
}

NxReal NxPhysicsSDK::getParameter( NxParameter Param ) const
{
	return (Param >= 0 && Param < NX_PARAMS_NUM_VALUES) ? GNp.Params[Param] : 0.0f;
}

NxScene* NxPhysicsSDK::createScene( const NxSceneDesc& Desc )
{
	NpScene* Scene = new NpScene(Desc);
	if( !Scene->Px )
	{
		delete Scene;
		return 0;
	}
	GNp.Scenes.push_back(Scene);
	return Scene;
}

void NxPhysicsSDK::releaseScene( NxScene& Scene )
{
	NpScene* S = Np(&Scene);
	for( size_t i=0; i<GNp.Scenes.size(); i++ )
	{
		if( GNp.Scenes[i] == S )
		{
			GNp.Scenes.erase( GNp.Scenes.begin() + i );
			break;
		}
	}
	delete S;
}

NxU32 NxPhysicsSDK::getNbScenes() const				{ return (NxU32)GNp.Scenes.size(); }
NxScene* NxPhysicsSDK::getScene( NxU32 Index )		{ return Index < GNp.Scenes.size() ? GNp.Scenes[Index] : 0; }
NxU32 NxPhysicsSDK::getNbTriangleMeshes() const		{ return GNp.NumTriangleMeshes; }
NxU32 NxPhysicsSDK::getNbConvexMeshes() const		{ return GNp.NumConvexMeshes; }
NxHWVersion NxPhysicsSDK::getHWVersion() const		{ return NX_HW_VERSION_NONE; }
NxU32 NxPhysicsSDK::getNbPPUs() const				{ return 0; }
NxFoundationSDK& NxPhysicsSDK::getFoundationSDK() const	{ return GNpFoundationSdk; }
NxU32 NxPhysicsSDK::getInternalVersion( NxU32& ApiRev, NxU32& DescRev, NxU32& BranchId ) const
{
	ApiRev = DescRev = BranchId = 0;
	return NX_PHYSICS_SDK_VERSION;
}

NxCCDSkeleton* NxPhysicsSDK::createCCDSkeleton( const NxSimpleTriangleMesh& Mesh )
{
	return new NpCCDSkeleton;
}

void NxPhysicsSDK::releaseCCDSkeleton( NxCCDSkeleton& Skeleton )
{
	delete static_cast<NpCCDSkeleton*>(&Skeleton);
}

/*-----------------------------------------------------------------------------
	Cooking. A cooked mesh in a stream is a tag, a length and PhysX 3.4's own bytes; a triangle mesh also says
	the highest material index its triangles name.
-----------------------------------------------------------------------------*/

static const NxU32 NP_COOKED_CONVEX	= 0x3443584e;	// "NXC4"
static const NxU32 NP_COOKED_MESH	= 0x344d584e;	// "NXM4"

bool NxInitCooking( NxUserAllocator* Allocator, NxUserOutputStream* OutputStream )
{
	return GNp.Cooking != 0;
}

void NxCloseCooking()
{
}

bool NxSetCookingParams( const NxCookingParams& Params )
{
	GNp.CookingParams = Params;
	return true;
}

const NxCookingParams& NxGetCookingParams()
{
	return GNp.CookingParams;
}

static void StoreCooked( NxStream& Stream, NxU32 Tag, NxU32 Extra, const PxDefaultMemoryOutputStream& Data )
{
	Stream.storeDword(Tag);
	Stream.storeDword(Extra);
	Stream.storeDword( Data.getSize() );
	if( Data.getSize() )
	{
		Stream.storeBuffer( Data.getData(), Data.getSize() );
	}
}

/** Whether a cooked hull lies where its points are: a cook of points that span no volume can give a hull of any size. */
static bool CookedHullFits( PxDefaultMemoryOutputStream& Data, const PxBounds3& PointBounds )
{
	PxDefaultMemoryInputData Input( Data.getData(), Data.getSize() );
	PxConvexMesh* Mesh = GNp.Physics ? GNp.Physics->createConvexMesh( Input ) : 0;
	if( !Mesh )
	{
		return false;
	}
	const PxBounds3 Bounds = Mesh->getLocalBounds();
	Mesh->release();
	const PxVec3 Margin = PointBounds.getDimensions() * 0.25f + PxVec3( 0.1f );
	return Bounds.minimum.x >= PointBounds.minimum.x - Margin.x && Bounds.maximum.x <= PointBounds.maximum.x + Margin.x
		&& Bounds.minimum.y >= PointBounds.minimum.y - Margin.y && Bounds.maximum.y <= PointBounds.maximum.y + Margin.y
		&& Bounds.minimum.z >= PointBounds.minimum.z - Margin.z && Bounds.maximum.z <= PointBounds.maximum.z + Margin.z;
}

bool NxCookConvexMesh( const NxConvexMeshDesc& Desc, NxStream& Stream )
{
	if( !GNp.Cooking || !Desc.isValid() )
	{
		NpReport( NXE_DB_WARNING, "no convex hull of an invalid description", __FILE__, __LINE__ );
		return false;
	}
	// (NXCOMPAT_HULLS=<file>: every hull asked for, one line each: flags, skin width, points; tools/dev/physcall's
	// "hulls" cooks them again on PhysX 2.7 and on the layer)
	static FILE* HullFile = getenv( "NXCOMPAT_HULLS" ) ? fopen( getenv( "NXCOMPAT_HULLS" ), "w" ) : 0;
	if( HullFile )
	{
		fprintf( HullFile, "%u %.9g %u", (unsigned)Desc.flags, GNp.CookingParams.skinWidth, (unsigned)Desc.numVertices );
		for( NxU32 i=0; i<Desc.numVertices; i++ )
		{
			const NxVec3& P = *(const NxVec3*)((const NxU8*)Desc.points + i * Desc.pointStrideBytes);
			fprintf( HullFile, " %.9g %.9g %.9g", P.x, P.y, P.z );
		}
		fprintf( HullFile, "\n" );
		fflush( HullFile );
	}
	PxConvexMeshDesc PxDesc;
	PxDesc.points.count = Desc.numVertices;
	PxDesc.points.stride = Desc.pointStrideBytes;
	PxDesc.points.data = Desc.points;
	// (the hull is always computed from the points: the faces a caller gives are not needed for that)
	PxDesc.flags = PxConvexFlag::eCOMPUTE_CONVEX;
	PxDesc.vertexLimit = 255;

	// Points that span no volume along an axis (a brush that is a flat sheet, or a line): PhysX 2.7 makes a box
	// about them, as far to each side of their middle as they are long, and a twentieth of their shortest side
	// thick where they have no size (tools/dev/physcall, "flat"). Points that are only thin are cooked as they are,
	// as 2.7 does ("flat", the plain slabs).
	PxBounds3 PointBounds = PxBounds3::empty();
	for( NxU32 i=0; i<Desc.numVertices; i++ )
	{
		PointBounds.include( *(const PxVec3*)((const NxU8*)Desc.points + i * Desc.pointStrideBytes) );
	}
	const PxVec3 Size = PointBounds.getDimensions();
	const PxReal Flat = 1.0e-6f;
	const int NumFlat = (Size.x <= Flat ? 1 : 0) + (Size.y <= Flat ? 1 : 0) + (Size.z <= Flat ? 1 : 0);
	PxVec3 BoxCorners[8];
	if( NumFlat == 3 )
	{
		NpReport( NXE_DB_WARNING, "no convex hull of points that are one point", __FILE__, __LINE__ );
		return false;
	}
	if( NumFlat > 0 )
	{
		PxReal Shortest = PX_MAX_F32;
		for( int Axis=0; Axis<3; Axis++ )
		{
			if( Size[Axis] > Flat && Size[Axis] < Shortest )
			{
				Shortest = Size[Axis];
			}
		}
		const PxVec3 Middle = PointBounds.getCenter();
		PxVec3 Half;
		for( int Axis=0; Axis<3; Axis++ )
		{
			Half[Axis] = Size[Axis] > Flat ? Size[Axis] : 0.05f * Shortest;
		}
		for( int Corner=0; Corner<8; Corner++ )
		{
			BoxCorners[Corner] = Middle + PxVec3( (Corner & 1) ? Half.x : -Half.x, (Corner & 2) ? Half.y : -Half.y, (Corner & 4) ? Half.z : -Half.z );
		}
		PxDesc.points.count = 8;
		PxDesc.points.stride = sizeof(PxVec3);
		PxDesc.points.data = BoxCorners;
		PointBounds = PxBounds3( Middle - Half, Middle + Half );
	}

	// The 2.7 cooker grows a hull by its skin width when asked to (NX_CF_INFLATE_CONVEX, which the engine asks of
	// every hull): each face lies that much further out, so a ray meets the hull and a body rests on it that much
	// earlier (tools/dev/physcall, "surface"). PhysX 3.4 keeps that cooker beside its newer one, and with 2.7's
	// rules restored in it (its starting box, the bevels of sharp edges, 35 planes) it makes 2.7's hulls, boxes that
	// stay boxes among them (physcall "bevel", "hullbox", "flat"; "hulls" for a map's own).
	if( (Desc.flags & NX_CF_INFLATE_CONVEX) && GNp.CookingParams.skinWidth > 0.0f )
	{
		PxCookingParams Inflating = MakeCookingParams();
		Inflating.convexMeshCookingType = PxConvexMeshCookingType::eINFLATION_INCREMENTAL_HULL;
		Inflating.skinWidth = GNp.CookingParams.skinWidth;
		GNp.Cooking->setParams( Inflating );
		PxConvexMeshDesc GrownDesc = PxDesc;
		GrownDesc.flags |= PxConvexFlag::eINFLATE_CONVEX;
		PxDefaultMemoryOutputStream Grown;
		PxConvexMeshCookingResult::Enum GrownResult = PxConvexMeshCookingResult::eFAILURE;
		const bool bGrown = GNp.Cooking->cookConvexMesh( GrownDesc, Grown, &GrownResult );
		GNp.Cooking->setParams( MakeCookingParams() );
		if( bGrown )
		{
			StoreCooked( Stream, NP_COOKED_CONVEX, 0, Grown );
			return true;
		}
		// The grower cut all of the hull away (points far thinner across than they are long): PhysX 2.7 cooks no
		// hull of them and the engine leaves the element out (tools/dev/physcall, "needle")
		if( GrownResult == PxConvexMeshCookingResult::eZERO_AREA_TEST_FAILED )
		{
			char Message[160];
			snprintf( Message, sizeof(Message), "no grown convex hull of %u points, %g x %g x %g", Desc.numVertices, Size.x, Size.y, Size.z );
			NpReport( NXE_DB_WARNING, Message, __FILE__, __LINE__ );
			return false;
		}
	}

	PxDefaultMemoryOutputStream Data;
	PxConvexMeshCookingResult::Enum Result;
	if( !GNp.Cooking->cookConvexMesh( PxDesc, Data, &Result ) || !CookedHullFits( Data, PointBounds ) )
	{
		// thin or tiny hulls: let the cooker move and quantize the points
		PxDesc.flags = PxConvexFlag::eCOMPUTE_CONVEX | PxConvexFlag::eSHIFT_VERTICES | PxConvexFlag::eQUANTIZE_INPUT;
		PxDefaultMemoryOutputStream Second;
		if( !GNp.Cooking->cookConvexMesh( PxDesc, Second, &Result ) || !CookedHullFits( Second, PointBounds ) )
		{
			// (points in one plane that is not along the axes, among others: PhysX 2.7 makes no hull of them either)
			char Message[160];
			snprintf( Message, sizeof(Message), "no convex hull of %u points, %g x %g x %g", Desc.numVertices, Size.x, Size.y, Size.z );
			NpReport( NXE_DB_WARNING, Message, __FILE__, __LINE__ );
			return false;
		}
		StoreCooked( Stream, NP_COOKED_CONVEX, 0, Second );
		return true;
	}
	StoreCooked( Stream, NP_COOKED_CONVEX, 0, Data );
	return true;
}

bool NxCookTriangleMesh( const NxTriangleMeshDesc& Desc, NxStream& Stream )
{
	if( !GNp.Cooking || !Desc.isValid() || !Desc.triangles || !Desc.numTriangles )
	{
		return false;
	}
	PxTriangleMeshDesc PxDesc;
	PxDesc.points.count = Desc.numVertices;
	PxDesc.points.stride = Desc.pointStrideBytes;
	PxDesc.points.data = Desc.points;
	PxDesc.triangles.count = Desc.numTriangles;
	PxDesc.triangles.stride = Desc.triangleStrideBytes;
	PxDesc.triangles.data = Desc.triangles;
	if( Desc.flags & NX_MF_16_BIT_INDICES )
	{
		PxDesc.flags |= PxMeshFlag::e16_BIT_INDICES;
	}
	if( Desc.flags & NX_MF_FLIPNORMALS )
	{
		PxDesc.flags |= PxMeshFlag::eFLIPNORMALS;
	}
	NxU32 Extra = 0;
	if( Desc.materialIndices && Desc.materialIndexStride >= sizeof(NxMaterialIndex) )
	{
		PxDesc.materialIndices.stride = Desc.materialIndexStride;
		PxDesc.materialIndices.data = (const PxMaterialTableIndex*)Desc.materialIndices;
		NxU32 MaxMaterial = 0;
		for( NxU32 i=0; i<Desc.numTriangles; i++ )
		{
			const NxMaterialIndex Index = *(const NxMaterialIndex*)((const NxU8*)Desc.materialIndices + i * Desc.materialIndexStride);
			if( Index > MaxMaterial )
			{
				MaxMaterial = Index;
			}
		}
		Extra = 0x80000000u | MaxMaterial;
	}
	PxDefaultMemoryOutputStream Data;
	if( !GNp.Cooking->cookTriangleMesh( PxDesc, Data ) )
	{
		return false;
	}
	StoreCooked( Stream, NP_COOKED_MESH, Extra, Data );
	return true;
}

/*-----------------------------------------------------------------------------
	PhysX 2.7.3's cooked hulls (the retail game's packages), read as the library's loader reads them: "NXS" and the
	byte order, then chunks ("ICE", the byte order, four letters, a version). Index lists are stored as bytes, words or
	dwords by their largest index, which comes first.
-----------------------------------------------------------------------------*/

static const NxU32 NP_COOKED_27 = 0x0153584e;	// "NXS" 1: a little-endian PhysX 2 stream

static bool ReadChunk27( const NxStream& Stream, const char* Name, NxU32& Version )
{
	NxU8 Head[8];
	Stream.readBuffer( Head, 8 );
	if( Head[0] != 'I' || Head[1] != 'C' || Head[2] != 'E' || Head[3] != 1 || memcmp( Head + 4, Name, 4 ) != 0 )
	{
		return false;
	}
	Version = Stream.readDword();
	return true;
}

static void ReadIndices27( const NxStream& Stream, NxU32 Count, std::vector<NxU32>* Out )
{
	const NxU32 Largest = Stream.readDword();
	if( Out )
	{
		Out->resize( Count );
	}
	for( NxU32 i=0; i<Count; i++ )
	{
		const NxU32 Index = Largest <= 0xff ? Stream.readByte() : Largest <= 0xffff ? Stream.readWord() : Stream.readDword();
		if( Out )
		{
			(*Out)[i] = Index;
		}
	}
}

static void SkipBytes27( const NxStream& Stream, NxU32 Count )
{
	NxU8 Buffer[256];
	while( Count )
	{
		const NxU32 Part = Count < sizeof(Buffer) ? Count : (NxU32)sizeof(Buffer);
		Stream.readBuffer( Buffer, Part );
		Count -= Part;
	}
}

/**
 * A hull as PhysX 2.7.3's cooker wrote it (the stream after its first dword): the vertices; the triangles, the
 * vertices' normals and the hull's centre (not kept); the polygons (36 bytes each: the vertex count, where its ring
 * starts among the rings, where its edges start among the polygons' edges, the plane, its extent along the normal);
 * the rings; the polygons' edges, the edges and their normals, flags, counts and offsets, the polygons of each edge;
 * the vertices' neighbours; the triangles' collision tree; the geometric epsilon, a bounding sphere, the bounds and
 * the mass (-1 for none), then the inertia about the hull's origin and the centre of mass; the support map of a hull
 * of more than 32 vertices. Taken as they are: the vertices, the polygons' planes and rings in their order, the
 * bounds and the mass properties, and the triangles (for the layer's own read-back).
 */
static PxConvexMesh* ReadHull27( const NxStream& Stream, std::vector<NxI32>& Tris )
{
	NxU8 Name[4];
	Stream.readBuffer( Name, 4 );
	NxU32 Version = Stream.readDword(), ChunkVersion = 0;
	if( memcmp( Name, "CVXM", 4 ) != 0 || Version != 3 )
	{
		return 0;
	}
	Stream.readDword();
	if( !ReadChunk27( Stream, "CLHL", ChunkVersion ) || !ReadChunk27( Stream, "CVHL", ChunkVersion ) || ChunkVersion != 5 )
	{
		return 0;
	}
	const NxU32 NumVerts = Stream.readDword(), NumTris = Stream.readDword(), NumEdges = Stream.readDword();
	const NxU32 NumPolygons = Stream.readDword(), NumRefs = Stream.readDword(), NumEdgeFaces = Stream.readDword();
	if( !NumVerts || NumVerts > 255 || !NumPolygons || NumPolygons > 255 || !NumRefs || NumRefs > 0xffff || !NumEdges
		|| NumEdges > 0xffff || NumTris > 0xffff || NumEdgeFaces > 0x1ffff )
	{
		return 0;
	}
	std::vector<PxVec3> Verts( NumVerts );
	Stream.readBuffer( &Verts[0], NumVerts * sizeof(PxVec3) );
	std::vector<NxU32> TriIndices;
	ReadIndices27( Stream, 3 * NumTris, &TriIndices );
	for( size_t i=0; i<TriIndices.size(); i++ )
	{
		if( TriIndices[i] >= NumVerts )
		{
			return 0;
		}
	}
	// (the normals stored as floats, as the engine always cooks them: NX_CF_USE_UNCOMPRESSED_NORMALS)
	if( Stream.readWord() != 1 )
	{
		return 0;
	}
	SkipBytes27( Stream, NumVerts * 12 + 12 );
	std::vector<NxU8> PolygonData( NumPolygons * 36 );
	Stream.readBuffer( &PolygonData[0], NumPolygons * 36 );
	std::vector<PxU8> Rings( NumRefs );
	Stream.readBuffer( &Rings[0], NumRefs );
	ReadIndices27( Stream, NumRefs, 0 );
	const NxU32 RingBase = Stream.readDword();
	Stream.readDword();
	SkipBytes27( Stream, 2 * NumEdges + 12 * NumEdges );
	ReadIndices27( Stream, NumEdges, 0 );
	ReadIndices27( Stream, NumEdges, 0 );
	ReadIndices27( Stream, NumEdges, 0 );
	SkipBytes27( Stream, NumEdgeFaces );
	if( !ReadChunk27( Stream, "VALE", ChunkVersion ) )
	{
		return 0;
	}
	const NxU32 NumValencies = Stream.readDword(), NumAdjacent = Stream.readDword();
	if( NumValencies > 0xffff || NumAdjacent > 0x1ffff )
	{
		return 0;
	}
	ReadIndices27( Stream, NumValencies, 0 );
	SkipBytes27( Stream, NumAdjacent );
	const NxU32 TreeSize = Stream.readDword();
	if( TreeSize > 0x1000000 )
	{
		return 0;
	}
	SkipBytes27( Stream, TreeSize );
	NxF32 Figures[12];
	Stream.readBuffer( Figures, sizeof(Figures) );
	if( Figures[11] == -1.0f )
	{
		return 0;
	}
	NxF32 Inertia[9], Centre[3];
	Stream.readBuffer( Inertia, sizeof(Inertia) );
	Stream.readBuffer( Centre, sizeof(Centre) );

	std::vector<PxHullPolygon> Polygons( NumPolygons );
	for( NxU32 p=0; p<NumPolygons; p++ )
	{
		const NxU8* Raw = &PolygonData[36 * p];
		NxU32 Count, RingStart;
		memcpy( &Count, Raw, 4 );
		memcpy( &RingStart, Raw + 4, 4 );
		RingStart -= RingBase;
		if( Count < 3 || RingStart >= NumRefs || Count > NumRefs - RingStart )
		{
			return 0;
		}
		memcpy( Polygons[p].mPlane, Raw + 12, 16 );
		Polygons[p].mNbVerts = (PxU16)Count;
		Polygons[p].mIndexBase = (PxU16)RingStart;
	}
	PxConvexHull27 Hull;
	Hull.nbVerts = NumVerts;
	Hull.verts = &Verts[0];
	Hull.nbPolygons = NumPolygons;
	Hull.polygons = &Polygons[0];
	Hull.nbIndices = NumRefs;
	Hull.indices = &Rings[0];
	Hull.bounds = PxBounds3( PxVec3( Figures[5], Figures[6], Figures[7] ), PxVec3( Figures[8], Figures[9], Figures[10] ) );
	Hull.mass = Figures[11];
	memcpy( &Hull.inertia, Inertia, sizeof(Inertia) );
	Hull.centerOfMass = PxVec3( Centre[0], Centre[1], Centre[2] );
	PxDefaultMemoryOutputStream Data;
	if( !GNp.Cooking || !PxCookConvexHull27( *GNp.Cooking, Hull, Data ) )
	{
		NP_WARN( "a PhysX 2.7 hull that PhysX 3.4 cannot hold" );
		return 0;
	}
	PxDefaultMemoryInputData Input( Data.getData(), Data.getSize() );
	PxConvexMesh* Mesh = GNp.Physics->createConvexMesh( Input );
	if( Mesh )
	{
		Tris.assign( TriIndices.begin(), TriIndices.end() );
	}
	return Mesh;
}

NxConvexMesh* NxPhysicsSDK::createConvexMesh( const NxStream& Stream )
{
	if( !GNp.Physics )
	{
		return 0;
	}
	// (the layer's own cooked hull, or one PhysX 2.7.3 cooked)
	const NxU32 Tag = Stream.readDword();
	PxConvexMesh* Mesh = 0;
	std::vector<NxI32> Tris27;
	if( Tag == NP_COOKED_CONVEX )
	{
		Stream.readDword();
		const NxU32 Size = Stream.readDword();
		if( !Size )
		{
			return 0;
		}
		std::vector<PxU8> Data( Size );
		Stream.readBuffer( &Data[0], Size );
		PxDefaultMemoryInputData Input( &Data[0], Size );
		Mesh = GNp.Physics->createConvexMesh(Input);
	}
	else if( Tag == NP_COOKED_27 )
	{
		Mesh = ReadHull27( Stream, Tris27 );
	}
	if( !Mesh )
	{
		return 0;
	}
	GNp.NumConvexMeshes++;
	NpConvexMesh* Result = new NpConvexMesh(Mesh);
	Result->Tris.swap( Tris27 );
	return Result;
}

void NxPhysicsSDK::releaseConvexMesh( NxConvexMesh& Mesh )
{
	NpConvexMesh* M = Np(&Mesh);
	if( M->Px )
	{
		M->Px->release();
	}
	GNp.NumConvexMeshes--;
	delete M;
}

/*-----------------------------------------------------------------------------
	NxQuickLoad (NxQuickLoad.h): its three dwords, the memory sizes its allocator takes, are written as 0 and skipped.
-----------------------------------------------------------------------------*/

bool NxQuickLoadInit( NxPhysicsSDK* Sdk )
{
	return Sdk != 0;
}

bool NxCookQLConvexMesh( const NxConvexMeshDesc& Desc, NxStream& Stream )
{
	Stream.storeDword(0);
	Stream.storeDword(0);
	Stream.storeDword(0);
	return NxCookConvexMesh( Desc, Stream );
}

NxConvexMesh* NxCreateQLConvexMesh( NxStream& Stream )
{
	Stream.readDword();
	Stream.readDword();
	Stream.readDword();
	return GNpSdk.createConvexMesh( Stream );
}

void NxReleaseQLConvexMesh( NxConvexMesh& Mesh )
{
	GNpSdk.releaseConvexMesh( Mesh );
}

/**
 * A triangle mesh as PhysX 2.7.3's cooker wrote it (the stream after its first dword): a "MESH" chunk of version 1,
 * its flags (1 materials, 2 a face remap, 4 a hardware mesh, 8 and 16 the triangles' indices as bytes or words), the
 * convex-edge tolerance and the height-field axis and extent, the vertices, the triangles, the materials, the face
 * remap, the counts of the triangles' convex parts and flat parts and each triangle's part numbers where there are
 * parts, the collision tree (its size first), the geometric epsilon, a bounding sphere, the bounds, the mass (-1 for
 * none) with the inertia and centre after it, then each triangle's edge flags (a count first); a hardware mesh's
 * pages follow. Taken as they are: the vertices, the triangles in their order, the materials and each triangle's
 * convex edges.
 */
static PxTriangleMesh* ReadMesh27( const NxStream& Stream, NxU32& MaxMaterial, bool& bHasMaterials )
{
	NxU8 Name[4];
	Stream.readBuffer( Name, 4 );
	const NxU32 Version = Stream.readDword();
	if( memcmp( Name, "MESH", 4 ) != 0 || Version != 1 )
	{
		return 0;
	}
	const NxU32 Flags = Stream.readDword();
	Stream.readFloat();
	Stream.readDword();
	Stream.readFloat();
	const NxU32 NumVerts = Stream.readDword(), NumTris = Stream.readDword();
	if( !NumVerts || NumVerts > 0x1000000 || !NumTris || NumTris > 0x1000000 )
	{
		return 0;
	}
	std::vector<PxVec3> Verts( NumVerts );
	Stream.readBuffer( &Verts[0], NumVerts * sizeof(PxVec3) );
	std::vector<PxU32> Tris( 3 * NumTris );
	for( NxU32 i=0; i<3*NumTris; i++ )
	{
		Tris[i] = ( Flags & 8 ) ? Stream.readByte() : ( Flags & 16 ) ? Stream.readWord() : Stream.readDword();
		if( Tris[i] >= NumVerts )
		{
			return 0;
		}
	}
	std::vector<PxU16> Materials;
	if( Flags & 1 )
	{
		Materials.resize( NumTris );
		Stream.readBuffer( &Materials[0], NumTris * sizeof(PxU16) );
	}
	if( Flags & 2 )
	{
		ReadIndices27( Stream, NumTris, 0 );
	}
	const NxU32 NumConvex = Stream.readDword(), NumFlat = Stream.readDword();
	if( NumConvex )
	{
		SkipBytes27( Stream, 2 * NumTris );
	}
	if( NumFlat )
	{
		SkipBytes27( Stream, NumFlat <= 0xff ? NumTris : 2 * NumTris );
	}
	const NxU32 TreeSize = Stream.readDword();
	if( TreeSize > 0x10000000 )
	{
		return 0;
	}
	SkipBytes27( Stream, TreeSize );
	NxF32 Figures[12];
	Stream.readBuffer( Figures, sizeof(Figures) );
	if( Figures[11] != -1.0f )
	{
		SkipBytes27( Stream, 12 * 4 );
	}
	if( Stream.readDword() != NumTris )
	{
		return 0;
	}
	std::vector<PxU8> EdgeFlags( NumTris );
	Stream.readBuffer( &EdgeFlags[0], NumTris );

	PxTriangleMeshDesc Desc;
	Desc.points.count = NumVerts;
	Desc.points.stride = sizeof(PxVec3);
	Desc.points.data = &Verts[0];
	Desc.triangles.count = NumTris;
	Desc.triangles.stride = 3 * sizeof(PxU32);
	Desc.triangles.data = &Tris[0];
	MaxMaterial = 0;
	bHasMaterials = !Materials.empty();
	if( bHasMaterials )
	{
		Desc.materialIndices.stride = sizeof(PxU16);
		Desc.materialIndices.data = &Materials[0];
		for( NxU32 i=0; i<NumTris; i++ )
		{
			MaxMaterial = Materials[i] > MaxMaterial ? Materials[i] : MaxMaterial;
		}
	}
	PxDefaultMemoryOutputStream Data;
	if( !GNp.Cooking || !PxCookTriangleMesh27( *GNp.Cooking, Desc, &EdgeFlags[0], Data ) )
	{
		NP_WARN( "a PhysX 2.7 triangle mesh that PhysX 3.4 cannot hold" );
		return 0;
	}
	PxDefaultMemoryInputData Input( Data.getData(), Data.getSize() );
	return GNp.Physics->createTriangleMesh( Input );
}

NxTriangleMesh* NxPhysicsSDK::createTriangleMesh( const NxStream& Stream )
{
	if( !GNp.Physics )
	{
		return 0;
	}
	// (the layer's own cooked mesh, or one PhysX 2.7.3 cooked)
	const NxU32 Tag = Stream.readDword();
	PxTriangleMesh* Mesh = 0;
	NxU32 MaxMaterial = 0;
	bool bHasMaterials = false;
	if( Tag == NP_COOKED_MESH )
	{
		const NxU32 Extra = Stream.readDword(), Size = Stream.readDword();
		if( !Size )
		{
			return 0;
		}
		std::vector<PxU8> Data( Size );
		Stream.readBuffer( &Data[0], Size );
		PxDefaultMemoryInputData Input( &Data[0], Size );
		Mesh = GNp.Physics->createTriangleMesh(Input);
		bHasMaterials = (Extra & 0x80000000u) != 0;
		MaxMaterial = Extra & 0xffff;
	}
	else if( Tag == NP_COOKED_27 )
	{
		Mesh = ReadMesh27( Stream, MaxMaterial, bHasMaterials );
	}
	if( !Mesh )
	{
		return 0;
	}
	GNp.NumTriangleMeshes++;
	NpTriangleMesh* Result = new NpTriangleMesh(Mesh);
	Result->bHasMaterials = bHasMaterials;
	Result->MaxMaterial = MaxMaterial;
	return Result;
}

void NxPhysicsSDK::releaseTriangleMesh( NxTriangleMesh& Mesh )
{
	NpTriangleMesh* M = Np(&Mesh);
	if( M->Px )
	{
		M->Px->release();
	}
	GNp.NumTriangleMeshes--;
	delete M;
}

NxHeightField* NxPhysicsSDK::createHeightField( const NxHeightFieldDesc& Desc )
{
	if( !Desc.isValid() )
	{
		return 0;
	}
	NpHeightField* Field = new NpHeightField;
	Field->Rows = Desc.nbRows;
	Field->Columns = Desc.nbColumns;
	Field->Thickness = Desc.thickness;
	Field->ConvexEdgeThreshold = Desc.convexEdgeThreshold;
	Field->Flags = Desc.flags;
	Field->Samples.resize( Desc.nbRows * Desc.nbColumns );
	for( NxU32 i=0; i<Desc.nbRows * Desc.nbColumns; i++ )
	{
		// (PhysX 3's sample has the same four bytes: height, material 0 with the tessellation bit, material 1)
		const NxHeightFieldSample* In = (const NxHeightFieldSample*)((const NxU8*)Desc.samples + i * Desc.sampleStride);
		PxHeightFieldSample& Out = Field->Samples[i];
		Out.height = In->height;
		Out.materialIndex0 = (PxU8)In->materialIndex0;
		Out.materialIndex1 = (PxU8)In->materialIndex1;
		if( In->tessFlag )
		{
			Out.setTessFlag();
		}
		else
		{
			Out.clearTessFlag();
		}
	}
	return Field;
}

void NxPhysicsSDK::releaseHeightField( NxHeightField& HeightField )
{
	NpHeightField* Field = Np(&HeightField);
	Field->Release();
	delete Field;
}

PxHeightField* NpHeightField::Get( NxU32 HoleMaterial, bool bFlipRows, bool bFlipColumns, PxMaterial* Own )
{
	const NxU32 OwnHandle = Own ? PxMaterialHandle27( *Own ) : 0;
	const NxU32 Key = (HoleMaterial & 0x1ff) | (bFlipRows ? 0x1000 : 0) | (bFlipColumns ? 0x2000 : 0) | (OwnHandle << 16);
	std::map<NxU32,PxHeightField*>::iterator It = ByHole.find(Key);
	if( It != ByHole.end() )
	{
		return It->second;
	}
	std::vector<PxHeightFieldSample> Copy( Samples.size() );
	bool bHoles = false;
	for( NxU32 r=0; r<Rows; r++ )
	{
		for( NxU32 c=0; c<Columns; c++ )
		{
			// the height is the corner's; the materials and the diagonal are those of the cell that starts here,
			// which in a reversed order is the cell that ended here, its diagonal the other one
			const NxU32 SrcR = bFlipRows ? Rows - 1 - r : r;
			const NxU32 SrcC = bFlipColumns ? Columns - 1 - c : c;
			const NxU32 CellR = bFlipRows ? (SrcR > 0 ? SrcR - 1 : 0) : SrcR;
			const NxU32 CellC = bFlipColumns ? (SrcC > 0 ? SrcC - 1 : 0) : SrcC;
			const PxHeightFieldSample& Corner = Samples[SrcR * Columns + SrcC];
			const PxHeightFieldSample& Cell = Samples[CellR * Columns + CellC];
			PxU8 M0 = Cell.materialIndex0 & 0x7f, M1 = Cell.materialIndex1 & 0x7f;
			bool bTess = Cell.tessFlag() != 0;
			if( bFlipRows != bFlipColumns )
			{
				bTess = !bTess;
			}
			// a material named 127 that is not the hole material would be read as a hole: it becomes 126
			if( HoleMaterial < 0x80 )
			{
				bHoles = bHoles || (Corner.materialIndex0 & 0x7f) == HoleMaterial || (Corner.materialIndex1 & 0x7f) == HoleMaterial;
				M0 = (M0 == HoleMaterial) ? (PxU8)PxHeightFieldMaterial::eHOLE : (M0 == 127 ? 126 : M0);
				M1 = (M1 == HoleMaterial) ? (PxU8)PxHeightFieldMaterial::eHOLE : (M1 == 127 ? 126 : M1);
			}
			else
			{
				M0 = (M0 == 127 ? 126 : M0);
				M1 = (M1 == 127 ? 126 : M1);
			}
			PxHeightFieldSample& Out = Copy[r * Columns + c];
			Out.height = Corner.height;
			Out.materialIndex0 = M0;
			Out.materialIndex1 = M1;
			if( bTess )
			{
				Out.setTessFlag();
			}
			else
			{
				Out.clearTessFlag();
			}
		}
	}
	PxHeightFieldDesc PxDesc;
	PxDesc.nbRows = Rows;
	PxDesc.nbColumns = Columns;
	PxDesc.format = PxHeightFieldFormat::eS16_TM;
	PxDesc.samples.data = &Copy[0];
	PxDesc.samples.stride = sizeof(PxHeightFieldSample);
	PxDesc.thickness = Thickness < 0.0f ? Thickness : -1.0f;
	PxDesc.convexEdgeThreshold = ConvexEdgeThreshold;
	if( Flags & NX_HF_NO_BOUNDARY_EDGES )
	{
		PxDesc.flags |= PxHeightFieldFlag::eNO_BOUNDARY_EDGES;
	}
	// (the capsule's contacts are made in PhysX 2.7's numbering of the samples)
	if( bFlipRows )
	{
		PxDesc.flags |= PxHeightFieldFlag::eMIRRORED_ROWS_27;
	}
	if( bFlipColumns )
	{
		PxDesc.flags |= PxHeightFieldFlag::eMIRRORED_COLUMNS_27;
	}
	PxHeightField* Field = GNp.Cooking ? GNp.Cooking->createHeightField( PxDesc, GNp.Physics->getPhysicsInsertionCallback() ) : 0;
	ByHole[Key] = Field;
	if( Field )
	{
		PxSetHeightField27( Field, bHoles, OwnHandle );
	}
	return Field;
}

void NpHeightField::Release()
{
	for( std::map<NxU32,PxHeightField*>::iterator It = ByHole.begin(); It != ByHole.end(); ++It )
	{
		if( It->second )
		{
			It->second->release();
		}
	}
	ByHole.clear();
}

NxU32 NxHeightField::getNbRows() const				{ return Np(this)->Rows; }
NxU32 NxHeightField::getNbColumns() const			{ return Np(this)->Columns; }
NxU32 NxHeightField::getReferenceCount()			{ return Np(this)->RefCount; }
NxU32 NxTriangleMesh::getReferenceCount()			{ return Np(this)->RefCount; }
NxU32 NxTriangleMesh::getCount( NxSubmeshIndex, NxInternalArray Array ) const
{
	const PxTriangleMesh* Mesh = static_cast<const NpTriangleMesh*>(this)->Px;
	return Array == NX_ARRAY_TRIANGLES ? Mesh->getNbTriangles() : Array == NX_ARRAY_VERTICES ? Mesh->getNbVertices() : 0;
}

void NxCompatSetReferenceCount( NxTriangleMesh* Mesh, NxU32 Count )	{ Np(Mesh)->RefCount = Count; }
void NxCompatSetReferenceCount( NxConvexMesh* Mesh, NxU32 Count )		{ Np(Mesh)->RefCount = Count; }

/*-----------------------------------------------------------------------------
	A convex mesh read back: its vertices, and its faces as triangles: PhysX 2.7's own for a hull read from its cooked
	data (each polygon a fan from its first vertex, where the cooker did not turn one over), else each polygon a fan.
-----------------------------------------------------------------------------*/

void NpConvexMesh::MakeArrays()
{
	if( bHaveArrays )
	{
		return;
	}
	bHaveArrays = true;
	const PxVec3* PxVerts = Px->getVertices();
	Verts.resize( Px->getNbVertices() );
	for( size_t i=0; i<Verts.size(); i++ )
	{
		Verts[i] = P2N( PxVerts[i] );
	}
	if( !Tris.empty() )
	{
		return;
	}
	const PxU8* Indices = Px->getIndexBuffer();
	for( PxU32 p=0; p<Px->getNbPolygons(); p++ )
	{
		PxHullPolygon Poly;
		if( !Px->getPolygonData( p, Poly ) )
		{
			continue;
		}
		for( PxU32 v=2; v<Poly.mNbVerts; v++ )
		{
			Tris.push_back( Indices[Poly.mIndexBase] );
			Tris.push_back( Indices[Poly.mIndexBase + v - 1] );
			Tris.push_back( Indices[Poly.mIndexBase + v] );
		}
	}
}

NxU32 NxConvexMesh::getReferenceCount()				{ return Np(this)->RefCount; }

NxU32 NxConvexMesh::getCount( NxSubmeshIndex, NxInternalArray Array ) const
{
	NpConvexMesh* M = const_cast<NpConvexMesh*>( Np(this) );
	M->MakeArrays();
	return Array == NX_ARRAY_TRIANGLES ? (NxU32)(M->Tris.size() / 3) : Array == NX_ARRAY_VERTICES ? (NxU32)M->Verts.size() : 0;
}

NxInternalFormat NxConvexMesh::getFormat( NxSubmeshIndex, NxInternalArray Array ) const
{
	return Array == NX_ARRAY_TRIANGLES ? NX_FORMAT_INT : Array == NX_ARRAY_VERTICES ? NX_FORMAT_FLOAT : NX_FORMAT_NODATA;
}

const void* NxConvexMesh::getBase( NxSubmeshIndex, NxInternalArray Array ) const
{
	NpConvexMesh* M = const_cast<NpConvexMesh*>( Np(this) );
	M->MakeArrays();
	if( Array == NX_ARRAY_TRIANGLES )
	{
		return M->Tris.empty() ? 0 : &M->Tris[0];
	}
	if( Array == NX_ARRAY_VERTICES )
	{
		return M->Verts.empty() ? 0 : &M->Verts[0];
	}
	return 0;
}

NxU32 NxConvexMesh::getStride( NxSubmeshIndex, NxInternalArray Array ) const
{
	return Array == NX_ARRAY_TRIANGLES ? 3 * sizeof(NxI32) : Array == NX_ARRAY_VERTICES ? sizeof(NxVec3) : 0;
}

/*-----------------------------------------------------------------------------
	Joint descriptors: frames from points and directions in the world.
-----------------------------------------------------------------------------*/

bool NxJointDesc::isValid() const
{
	if( actor[0] == actor[1] )
	{
		return false;
	}
	if( !(actor[0] && actor[0]->isDynamic()) && !(actor[1] && actor[1]->isDynamic()) )
	{
		return false;
	}
	return true;
}

void NxJointDesc::setGlobalAnchor( const NxVec3& Anchor )
{
	for( int i=0; i<2; i++ )
	{
		if( actor[i] )
		{
			actor[i]->getGlobalPose().multiplyByInverseRT( Anchor, localAnchor[i] );
		}
		else
		{
			localAnchor[i] = Anchor;
		}
	}
}

void NxJointDesc::setGlobalAxis( const NxVec3& Axis )
{
	// a normal: any direction at a right angle to the axis
	NxVec3 A = Axis;
	A.normalize();
	NxVec3 Other = ::fabsf(A.x) < 0.7f ? NxVec3( 1.0f, 0.0f, 0.0f ) : NxVec3( 0.0f, 1.0f, 0.0f );
	NxVec3 Normal = A.cross(Other);
	Normal.normalize();
	for( int i=0; i<2; i++ )
	{
		if( actor[i] )
		{
			const NxMat34 Pose = actor[i]->getGlobalPose();
			Pose.M.multiplyByTranspose( A, localAxis[i] );
			Pose.M.multiplyByTranspose( Normal, localNormal[i] );
		}
		else
		{
			localAxis[i] = A;
			localNormal[i] = Normal;
		}
	}
}

/*-----------------------------------------------------------------------------
	The contacts of a pair, walked.
-----------------------------------------------------------------------------*/

NxContactStreamIterator::NxContactStreamIterator( NxConstContactStream InStream )
:	Stream(InStream), Pair(-1), Patch(-1), Point(-1)
{
}

bool NxContactStreamIterator::goNextPair()
{
	Pair++;
	Patch = -1;
	Point = -1;
	return Stream && Pair < (NxI32)Stream->Pairs.size();
}

bool NxContactStreamIterator::goNextPatch()
{
	Patch++;
	Point = -1;
	return Patch < (NxI32)Stream->Pairs[Pair].Patches.size();
}

bool NxContactStreamIterator::goNextPoint()
{
	Point++;
	return Point < (NxI32)Stream->Pairs[Pair].Patches[Patch].Points.size();
}

NxU32 NxContactStreamIterator::getNumPairs()			{ return Stream ? (NxU32)Stream->Pairs.size() : 0; }
NxShape* NxContactStreamIterator::getShape( NxU32 i )	{ return Stream->Pairs[Pair].Shapes[i]; }
NxU16 NxContactStreamIterator::getShapeFlags()			{ return 0; }
NxU32 NxContactStreamIterator::getNumPatches()			{ return (NxU32)Stream->Pairs[Pair].Patches.size(); }
NxU32 NxContactStreamIterator::getNumPatchesRemaining()	{ return (NxU32)Stream->Pairs[Pair].Patches.size() - (NxU32)(Patch + 1); }
const NxVec3& NxContactStreamIterator::getPatchNormal()	{ return Stream->Pairs[Pair].Patches[Patch].Normal; }
NxU32 NxContactStreamIterator::getNumPoints()			{ return (NxU32)Stream->Pairs[Pair].Patches[Patch].Points.size(); }
NxU32 NxContactStreamIterator::getNumPointsRemaining()	{ return (NxU32)Stream->Pairs[Pair].Patches[Patch].Points.size() - (NxU32)(Point + 1); }
const NxVec3& NxContactStreamIterator::getPoint()		{ return Stream->Pairs[Pair].Patches[Patch].Points[Point].Point; }
NxReal NxContactStreamIterator::getSeparation()			{ return Stream->Pairs[Pair].Patches[Patch].Points[Point].Separation; }
NxU32 NxContactStreamIterator::getFeatureIndex0()		{ return Stream->Pairs[Pair].Patches[Patch].Points[Point].Feature0; }
NxU32 NxContactStreamIterator::getFeatureIndex1()		{ return Stream->Pairs[Pair].Patches[Patch].Points[Point].Feature1; }
NxReal NxContactStreamIterator::getPointNormalForce()	{ return Stream->Pairs[Pair].Patches[Patch].Points[Point].Force; }
