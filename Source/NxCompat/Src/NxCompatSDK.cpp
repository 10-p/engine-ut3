/*=============================================================================
	NxCompatSDK.cpp: the library object, cooking and the mesh objects.
=============================================================================*/

#include "NxCompatInternal.h"
#include <stdio.h>
#include <stdlib.h>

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
	GNp.Params[NX_SKIN_WIDTH] = 0.025f;
	GNp.Params[NX_BOUNCE_THRESHOLD] = -2.0f;
	GNp.Params[NX_MAX_ANGULAR_VELOCITY] = 7.0f;
	GNp.Params[NX_DEFAULT_SLEEP_LIN_VEL_SQUARED] = 0.15f * 0.15f;
	GNp.Params[NX_DEFAULT_SLEEP_ANG_VEL_SQUARED] = 0.14f * 0.14f;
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

/** The bytes of a cooked mesh from a stream; false when the stream holds something else. */
static bool LoadCooked( const NxStream& Stream, NxU32 Tag, NxU32& Extra, std::vector<PxU8>& Data )
{
	if( Stream.readDword() != Tag )
	{
		return false;
	}
	Extra = Stream.readDword();
	const NxU32 Size = Stream.readDword();
	Data.resize(Size);
	if( Size )
	{
		Stream.readBuffer( &Data[0], Size );
	}
	return true;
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

/** Whether the points are all corners of their bounds (an upright box) and the box is thinner than Thin along an axis. */
static bool ThinUprightBox( const PxConvexMeshDesc& Desc, const PxBounds3& Bounds, PxReal Thin )
{
	const PxVec3 Size = Bounds.getDimensions();
	if( !(Size.x < Thin || Size.y < Thin || Size.z < Thin) || Size.minElement() <= 0.0f )
	{
		return false;
	}
	for( PxU32 i=0; i<Desc.points.count; i++ )
	{
		const PxVec3& P = *(const PxVec3*)((const PxU8*)Desc.points.data + i * Desc.points.stride);
		for( int Axis=0; Axis<3; Axis++ )
		{
			if( P[Axis] != Bounds.minimum[Axis] && P[Axis] != Bounds.maximum[Axis] )
			{
				return false;
			}
		}
	}
	return true;
}

/**
 * Whether the points are the corners of a box, however it is turned, and then the corners of that box with every
 * face Skin further out. PhysX 2.7's cooker grows such a hull into just that (the engine then reads the eight
 * corners back and makes a box shape of them: RepresentConvexAsBox); PhysX 3.4's growing cooker cuts the edges of
 * a turned box off as well, and the hull stayed a hull of twenty corners (physcall hullbox). A turned box more than
 * some 25 across comes out of the 2.7 cooker a little out of true and the engine keeps it as a hull: such a one
 * is left to the growing cooker here too (where exactly 2.7 draws that line was not found: it is not one size).
 */
static bool GrownBox( const PxConvexMeshDesc& PointsDesc, PxReal Skin, PxVec3* OutCorners )
{
	PxDefaultMemoryOutputStream Plain;
	PxConvexMeshCookingResult::Enum Result;
	if( !GNp.Cooking->cookConvexMesh( PointsDesc, Plain, &Result ) )
	{
		return false;
	}
	PxDefaultMemoryInputData Input( Plain.getData(), Plain.getSize() );
	PxConvexMesh* Mesh = GNp.Physics ? GNp.Physics->createConvexMesh( Input ) : 0;
	if( !Mesh )
	{
		return false;
	}
	bool bBox = Mesh->getNbVertices() == 8 && Mesh->getNbPolygons() == 6;
	PxVec3 Axes[3];
	int NumAxes = 0, PerAxis[3] = { 0, 0, 0 };
	for( PxU32 p=0; bBox && p<6; p++ )
	{
		PxHullPolygon Poly;
		if( !Mesh->getPolygonData( p, Poly ) || Poly.mNbVerts != 4 )
		{
			bBox = false;
			break;
		}
		const PxVec3 Normal( Poly.mPlane[0], Poly.mPlane[1], Poly.mPlane[2] );
		int a = 0;
		for( ; a<NumAxes; a++ )
		{
			if( PxAbs( Normal.dot( Axes[a] ) ) > 1.0f - 0.5e-6f )
			{
				break;
			}
		}
		if( a == NumAxes )
		{
			if( NumAxes == 3 )
			{
				bBox = false;
				break;
			}
			Axes[NumAxes++] = Normal;
		}
		PerAxis[a]++;
	}
	bBox = bBox && NumAxes == 3 && PerAxis[0] == 2 && PerAxis[1] == 2 && PerAxis[2] == 2
		&& PxAbs( Axes[0].dot(Axes[1]) ) < 0.001f && PxAbs( Axes[1].dot(Axes[2]) ) < 0.001f && PxAbs( Axes[2].dot(Axes[0]) ) < 0.001f;
	if( bBox )
	{
		const PxReal Upright = 0.9999f, LargestTurned = 25.25f;
		const bool bTurned = PxMax( PxMax( PxAbs(Axes[0].x), PxAbs(Axes[0].y) ), PxAbs(Axes[0].z) ) < Upright
			|| PxMax( PxMax( PxAbs(Axes[1].x), PxAbs(Axes[1].y) ), PxAbs(Axes[1].z) ) < Upright;
		const PxVec3 Size = Mesh->getLocalBounds().getDimensions();
		// (a box along the axes the growing cooker grows into a box already, with its corners in the order the
		// rest of the comparison was made with: physcall sunk)
		if( !bTurned || PxMax( PxMax( Size.x, Size.y ), Size.z ) > LargestTurned )
		{
			bBox = false;
		}
	}
	if( bBox )
	{
		const PxVec3* Verts = Mesh->getVertices();
		PxVec3 Middle( 0.0f );
		for( int v=0; v<8; v++ )
		{
			Middle += Verts[v];
		}
		Middle *= 0.125f;
		for( int v=0; v<8; v++ )
		{
			OutCorners[v] = Verts[v];
			for( int a=0; a<3; a++ )
			{
				OutCorners[v] += Axes[a] * ( (Verts[v] - Middle).dot( Axes[a] ) > 0.0f ? Skin : -Skin );
			}
		}
	}
	Mesh->release();
	return bBox;
}

bool NxCookConvexMesh( const NxConvexMeshDesc& Desc, NxStream& Stream )
{
	if( !GNp.Cooking || !Desc.isValid() )
	{
		NpReport( NXE_DB_WARNING, "no convex hull of an invalid description", __FILE__, __LINE__ );
		return false;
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
	// thick where they have no size (tools/dev/physcall, "flat"). A sheet thinner than two skins that is not to be
	// grown by the skin (below) is given that thickness.
	PxBounds3 PointBounds = PxBounds3::empty();
	for( NxU32 i=0; i<Desc.numVertices; i++ )
	{
		PointBounds.include( *(const PxVec3*)((const NxU8*)Desc.points + i * Desc.pointStrideBytes) );
	}
	const PxVec3 Size = PointBounds.getDimensions();
	const PxReal Flat = 1.0e-6f, Thin = 2.0f * 0.025f;
	const int NumFlat = (Size.x <= Flat ? 1 : 0) + (Size.y <= Flat ? 1 : 0) + (Size.z <= Flat ? 1 : 0);
	PxVec3 BoxCorners[8];
	std::vector<PxVec3> Widened;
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
	else if( !((Desc.flags & NX_CF_INFLATE_CONVEX) && GNp.CookingParams.skinWidth > 0.0f) && (Size.x < Thin || Size.y < Thin || Size.z < Thin) )
	{
		const PxVec3 Middle = PointBounds.getCenter();
		PxVec3 Scale( 1.0f );
		for( int Axis=0; Axis<3; Axis++ )
		{
			if( Size[Axis] < Thin )
			{
				Scale[Axis] = Thin / Size[Axis];
			}
		}
		Widened.resize( Desc.numVertices );
		for( NxU32 i=0; i<Desc.numVertices; i++ )
		{
			const PxVec3& Point = *(const PxVec3*)((const NxU8*)Desc.points + i * Desc.pointStrideBytes);
			Widened[i] = Middle + (Point - Middle).multiply( Scale );
		}
		PxDesc.points.stride = sizeof(PxVec3);
		PxDesc.points.data = &Widened[0];
		PointBounds = PxBounds3( Middle - Size.multiply(Scale) * 0.5f, Middle + Size.multiply(Scale) * 0.5f );
	}

	// The 2.7 cooker grows a hull by its skin width when asked to (NX_CF_INFLATE_CONVEX, which the engine asks of
	// every hull): each face lies that much further out, so a ray meets the hull and a body rests on it that much
	// earlier (tools/dev/physcall, "surface"). PhysX 3.4 keeps that cooker beside its newer one.
	if( (Desc.flags & NX_CF_INFLATE_CONVEX) && GNp.CookingParams.skinWidth > 0.0f )
	{
		// (a box, turned any way, grows into a box; an upright one thinner than two skins too, which PhysX 3.4's
		// growing cooker does not make a box of: physcall flat.thin)
		PxVec3 Corners[8];
		if( ThinUprightBox( PxDesc, PointBounds, Thin ) )
		{
			const PxReal Skin = GNp.CookingParams.skinWidth;
			for( int Corner=0; Corner<8; Corner++ )
			{
				Corners[Corner] = PxVec3( (Corner & 1) ? PointBounds.maximum.x + Skin : PointBounds.minimum.x - Skin,
					(Corner & 2) ? PointBounds.maximum.y + Skin : PointBounds.minimum.y - Skin,
					(Corner & 4) ? PointBounds.maximum.z + Skin : PointBounds.minimum.z - Skin );
			}
		}
		if( ThinUprightBox( PxDesc, PointBounds, Thin ) || GrownBox( PxDesc, GNp.CookingParams.skinWidth, Corners ) )
		{
			PxConvexMeshDesc BoxDesc = PxDesc;
			BoxDesc.points.count = 8;
			BoxDesc.points.stride = sizeof(PxVec3);
			BoxDesc.points.data = Corners;
			PxDefaultMemoryOutputStream Box;
			PxConvexMeshCookingResult::Enum BoxResult;
			if( GNp.Cooking->cookConvexMesh( BoxDesc, Box, &BoxResult ) )
			{
				StoreCooked( Stream, NP_COOKED_CONVEX, 0, Box );
				return true;
			}
		}
		PxCookingParams Inflating = MakeCookingParams();
		Inflating.convexMeshCookingType = PxConvexMeshCookingType::eINFLATION_INCREMENTAL_HULL;
		Inflating.skinWidth = GNp.CookingParams.skinWidth;
		GNp.Cooking->setParams( Inflating );
		PxConvexMeshDesc GrownDesc = PxDesc;
		GrownDesc.flags |= PxConvexFlag::eINFLATE_CONVEX;
		PxDefaultMemoryOutputStream Grown;
		PxConvexMeshCookingResult::Enum GrownResult;
		PxBounds3 GrownBounds = PointBounds;
		GrownBounds.fattenFast( 4.0f * GNp.CookingParams.skinWidth );
		const bool bGrown = GNp.Cooking->cookConvexMesh( GrownDesc, Grown, &GrownResult ) && CookedHullFits( Grown, GrownBounds );
		GNp.Cooking->setParams( MakeCookingParams() );
		if( bGrown )
		{
			StoreCooked( Stream, NP_COOKED_CONVEX, 0, Grown );
			return true;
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

NxConvexMesh* NxPhysicsSDK::createConvexMesh( const NxStream& Stream )
{
	std::vector<PxU8> Data;
	NxU32 Extra = 0;
	if( !GNp.Physics || !LoadCooked( Stream, NP_COOKED_CONVEX, Extra, Data ) || Data.empty() )
	{
		return 0;
	}
	PxDefaultMemoryInputData Input( &Data[0], (PxU32)Data.size() );
	PxConvexMesh* Mesh = GNp.Physics->createConvexMesh(Input);
	if( !Mesh )
	{
		return 0;
	}
	GNp.NumConvexMeshes++;
	return new NpConvexMesh(Mesh);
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

NxTriangleMesh* NxPhysicsSDK::createTriangleMesh( const NxStream& Stream )
{
	std::vector<PxU8> Data;
	NxU32 Extra = 0;
	if( !GNp.Physics || !LoadCooked( Stream, NP_COOKED_MESH, Extra, Data ) || Data.empty() )
	{
		return 0;
	}
	PxDefaultMemoryInputData Input( &Data[0], (PxU32)Data.size() );
	PxTriangleMesh* Mesh = GNp.Physics->createTriangleMesh(Input);
	if( !Mesh )
	{
		return 0;
	}
	GNp.NumTriangleMeshes++;
	NpTriangleMesh* Result = new NpTriangleMesh(Mesh);
	Result->bHasMaterials = (Extra & 0x80000000u) != 0;
	Result->MaxMaterial = Extra & 0xffff;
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

PxHeightField* NpHeightField::Get( NxU32 HoleMaterial, bool bFlipRows, bool bFlipColumns )
{
	const NxU32 Key = (HoleMaterial & 0x1ff) | (bFlipRows ? 0x1000 : 0) | (bFlipColumns ? 0x2000 : 0);
	std::map<NxU32,PxHeightField*>::iterator It = ByHole.find(Key);
	if( It != ByHole.end() )
	{
		return It->second;
	}
	std::vector<PxHeightFieldSample> Copy( Samples.size() );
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
	PxHeightField* Field = GNp.Cooking ? GNp.Cooking->createHeightField( PxDesc, GNp.Physics->getPhysicsInsertionCallback() ) : 0;
	ByHole[Key] = Field;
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
	A convex mesh read back: its vertices, and its faces as fans of triangles.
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
