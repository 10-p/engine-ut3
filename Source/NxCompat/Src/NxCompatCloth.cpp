/*=============================================================================
	NxCompatCloth.cpp: PhysX 2.7's cloth, solved by the layer as the library solves it.

	A cloth mesh keeps the cooked points and triangles, and its edges in the order PhysX 2.7's cooker gives them
	(NpClothOrder). A cloth's particles stand in the world, each weighing the density times a third of the area
	of its triangles; what is attached weighs nothing and is put where it belongs before every step: a place in
	the world, or a place on a shape that it follows. A step is PhysX 2.7's (NpCloth::Step); after it the
	particles and their normals are written into the application's mesh data, as PhysX 2 writes them.
=============================================================================*/

#include "NxCompatInternal.h"

/** An edge of a cloth mesh: its ends, the vertices opposite it (-1: none) and the two lengths kept. */
struct FNpClothEdge
{
	PxU32	A, B;
	PxI32	C, D;
	PxReal	Rest, BendRest;
};

class NpClothMesh : public NxClothMesh
{
public:
	std::vector<PxVec3>	Points;
	std::vector<PxU32>	Triangles;
	NxU32				Flags;
	/** the edges in the order the library solves them */
	std::vector<FNpClothEdge> Edges;
	NxU32				Uses;

	NpClothMesh() : Flags(0), Uses(0) {}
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
	NpClothMesh*	Mesh;
	/** the description's values, kept as they were set */
	NxClothDesc		Desc;
	/** each particle's inverse mass when it is free */
	std::vector<PxReal>	Weights;
	std::vector<FNpClothAttachment> Attached;
	bool			bAnyAttached;
	/** what addForceAtVertex gave in this frame, as accelerations */
	std::vector<PxVec3>	Pushes;
	bool			bAnyPushed;
	/** the particles: where they are, their speeds, and the normal of the shape each touched in the last step */
	std::vector<PxVec3>	X, V, Touch;
	/** each particle's contact with a box for the step: the face's plane (normal, distance), a zero normal for none */
	std::vector<PxVec3>	FaceNormal;
	std::vector<PxReal>	FaceDistance;
	/** the shapes the cloth may touch in the step, gathered in its first pass */
	std::vector< std::pair<PxShape*, PxRigidActor*> > Gathered;
	/** where the particles were bound to go at the end of the last step (each place moved by its speed for a step) */
	PxBounds3			Ahead;
	PxReal			WakeCounter;
	PxReal			LastDt;
	/** whether it moved in the step just made, and whether its mesh data was written yet */
	bool			bStepped;
	bool			bWritten;

	NpCloth() : Scene(0), Mesh(0), bAnyAttached(false), bAnyPushed(false), WakeCounter(0.4f), LastDt(0.0f), bStepped(false), bWritten(false) {}

	void ApplyParameters() {}
	void ApplyFilter() {}
	void Step( NxReal Dt );
	void Collide( std::vector<PxVec3>& P, const std::vector<PxReal>& W, bool bFirst );
	void AfterStep();
	void EndFrame();
	bool IsSleeping() const { return WakeCounter <= 0.0f; }
	void WakeUp() { WakeCounter = PxMax( WakeCounter, 0.4f ); }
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

/*-----------------------------------------------------------------------------
	The order of a mesh's edges.

	PhysX 2.7's cooker (docs/porting/LOG.md, "Cloth: the cooker's order read from its code"):
	- each triangle (a, b, c) gives three records, the edge ab with c opposite, bc with a, ac with b, an edge's
	  ends as its lower and its higher vertex; the records are sorted by their ends with a quicksort that splits
	  at the middle record's key, and the records of one edge become one edge, the first record's opposite
	  vertex its first, the second's its second;
	- the edges are then gathered into groups, one after the other: the next edge is, of those that touch the
	  vertices the group took last (else of all that are left), the one with the most of its four vertices
	  already in the group or absent, then the one that leaves the group's box nearest a cube (the extents A, B,
	  C of the box grown by its two ends, and by both opposite vertices when it has two: |A-B| + |B-C| + |C-A|
	  the least), the earliest on a tie; an edge that would touch another group's vertex is not taken. A group
	  holds 960 bytes, 8 an edge and 16 a vertex new to the pass; when no edge is left that a group of the pass
	  could take, the next pass begins with no vertex in any group;
	- the library solves the groups of the last pass first, then those of the pass before, each group's edges
	  in the order they were taken.
-----------------------------------------------------------------------------*/

namespace
{
	struct FNpEdgeRecord
	{
		PxU32	Lo, Hi, Opposite;
	};

	void NpSortEdgeRecords( std::vector<FNpEdgeRecord>& R, PxI32 Lo, PxI32 Hi )
	{
		const PxI32 Mid = (Lo + Hi) / 2;
		const PxU32 KeyLo = R[Mid].Lo, KeyHi = R[Mid].Hi;
		PxI32 i = Lo, j = Hi;
		if( Lo <= Hi )
		{
			for(;;)
			{
				while( R[i].Lo < KeyLo || (R[i].Lo == KeyLo && R[i].Hi < KeyHi) )
				{
					i++;
				}
				while( R[j].Lo > KeyLo || (R[j].Lo == KeyLo && R[j].Hi > KeyHi) )
				{
					j--;
				}
				if( i > j )
				{
					break;
				}
				std::swap( R[i], R[j] );
				i++;
				j--;
				if( i > j )
				{
					break;
				}
			}
		}
		if( Lo < j )
		{
			NpSortEdgeRecords( R, Lo, j );
		}
		if( i < Hi )
		{
			NpSortEdgeRecords( R, i, Hi );
		}
	}
}

static void NpClothOrder( const std::vector<PxVec3>& Points, const std::vector<PxU32>& Tris, std::vector<FNpClothEdge>& Out )
{
	Out.clear();
	const PxU32 NumPoints = (PxU32)Points.size();
	std::vector<FNpEdgeRecord> Records;
	for( size_t t=0; t+2<Tris.size(); t+=3 )
	{
		const PxU32 a = Tris[t], b = Tris[t+1], c = Tris[t+2];
		const FNpEdgeRecord Ab = { PxMin(a, b), PxMax(a, b), c }, Bc = { PxMin(b, c), PxMax(b, c), a }, Ac = { PxMin(a, c), PxMax(a, c), b };
		Records.push_back( Ab );
		Records.push_back( Bc );
		Records.push_back( Ac );
	}
	if( Records.empty() )
	{
		return;
	}
	NpSortEdgeRecords( Records, 0, (PxI32)Records.size() - 1 );

	// (an edge's four vertices: its ends, then the vertices opposite it)
	struct FElement { PxI32 V[4]; };
	std::vector<FElement> Elements;
	for( size_t r=0; r<Records.size(); r++ )
	{
		const FNpEdgeRecord& R = Records[r];
		if( !Elements.empty() && Elements.back().V[0] == (PxI32)R.Lo && Elements.back().V[1] == (PxI32)R.Hi )
		{
			if( Elements.back().V[3] < 0 )
			{
				Elements.back().V[3] = (PxI32)R.Opposite;
			}
			continue;
		}
		const FElement E = { { (PxI32)R.Lo, (PxI32)R.Hi, (PxI32)R.Opposite, -1 } };
		Elements.push_back( E );
	}
	const PxU32 NumElements = (PxU32)Elements.size();
	std::vector< std::vector<PxU32> > Touching( NumPoints );
	for( PxU32 e=0; e<NumElements; e++ )
	{
		for( int k=0; k<4; k++ )
		{
			if( Elements[e].V[k] >= 0 && (PxU32)Elements[e].V[k] < NumPoints )
			{
				Touching[Elements[e].V[k]].push_back( e );
			}
		}
	}

	const PxI32 Budget = 960;
	std::vector<PxI32> Placed( NumElements, -1 ), Group( NumPoints, -1 );
	std::vector<PxU32> Frontier;
	struct FGroup { PxU32 Pass; std::vector<PxU32> Edges; };
	std::vector<FGroup> Groups;
	FGroup Current;
	Current.Pass = 0;
	PxI32 GroupIndex = 0, Used = 0;
	PxU32 Pass = 0;
	bool bAnyVertex = false;
	PxVec3 BoxMin( PX_MAX_F32 ), BoxMax( -PX_MAX_F32 );
	for(;;)
	{
		PxI32 Best = -1, BestCount = -1;
		PxReal BestCost = PX_MAX_F32;
		bool bScored = false;
		struct FScore
		{
			static void Run( PxU32 e, const std::vector<FElement>& Elements, const std::vector<PxI32>& Group, PxI32 GroupIndex, const std::vector<PxVec3>& Points,
				const PxVec3& BoxMin, const PxVec3& BoxMax, PxI32& Best, PxI32& BestCount, PxReal& BestCost )
			{
				const FElement& E = Elements[e];
				PxI32 Count = 0;
				for( int k=0; k<4; k++ )
				{
					if( E.V[k] < 0 || Group[E.V[k]] == GroupIndex )
					{
						Count++;
					}
					else if( Group[E.V[k]] >= 0 )
					{
						Count = -10;
					}
				}
				// (measured only for an edge that gains something; else the best one's measure stands)
				double Cost = BestCost;
				if( Count > 0 )
				{
					PxVec3 Lo = BoxMin, Hi = BoxMax;
					const int Corners = E.V[3] >= 0 ? 4 : 2;
					for( int k=0; k<Corners; k++ )
					{
						Lo = Lo.minimum( Points[E.V[k]] );
						Hi = Hi.maximum( Points[E.V[k]] );
					}
					const double A = (double)Hi.x - Lo.x, B = (double)Hi.y - Lo.y, C = (double)Hi.z - Lo.z;
					Cost = PxAbs( A - B ) + PxAbs( B - C ) + PxAbs( A - C );
				}
				if( Count > BestCount || (Count == BestCount && (double)BestCost > Cost) )
				{
					Best = (PxI32)e;
					BestCount = Count;
					BestCost = (PxReal)Cost;
				}
			}
		};
		for( size_t f=0; f<Frontier.size(); f++ )
		{
			if( Placed[Frontier[f]] < 0 )
			{
				FScore::Run( Frontier[f], Elements, Group, GroupIndex, Points, BoxMin, BoxMax, Best, BestCount, BestCost );
				bScored = true;
			}
		}
		if( Best < 0 )
		{
			for( PxU32 e=0; e<NumElements; e++ )
			{
				if( Placed[e] < 0 )
				{
					FScore::Run( e, Elements, Group, GroupIndex, Points, BoxMin, BoxMax, Best, BestCount, BestCost );
					bScored = true;
				}
			}
		}
		if( !bScored || Best < 0 )
		{
			// (nothing left, or nothing a group of this pass can take: the pass ends)
			if( Used > 0 || bAnyVertex )
			{
				Groups.push_back( Current );
			}
			if( !bScored )
			{
				break;
			}
			Pass++;
			Current = FGroup();
			Current.Pass = Pass;
			Used = 0;
			bAnyVertex = false;
			std::fill( Group.begin(), Group.end(), -1 );
			GroupIndex++;
			BoxMin = PxVec3( PX_MAX_F32 );
			BoxMax = PxVec3( -PX_MAX_F32 );
			Frontier.clear();
			continue;
		}
		const FElement& E = Elements[Best];
		PxI32 Size = 8;
		for( int k=0; k<4; k++ )
		{
			Size += (E.V[k] >= 0 && Group[E.V[k]] == -1) ? 16 : 0;
		}
		if( Used + Size > Budget && Used > 0 )
		{
			Groups.push_back( Current );
			Current = FGroup();
			Current.Pass = Pass;
			Used = 0;
			bAnyVertex = false;
			GroupIndex++;
			BoxMin = PxVec3( PX_MAX_F32 );
			BoxMax = PxVec3( -PX_MAX_F32 );
			Frontier.clear();
			continue;
		}
		for( int k=0; k<4; k++ )
		{
			const PxI32 v = E.V[k];
			if( v < 0 || Group[v] != -1 )
			{
				continue;
			}
			Group[v] = GroupIndex;
			bAnyVertex = true;
			Used += 16;
			BoxMin = BoxMin.minimum( Points[v] );
			BoxMax = BoxMax.maximum( Points[v] );
			for( size_t t=0; t<Touching[v].size(); t++ )
			{
				if( Placed[Touching[v][t]] < 0 )
				{
					Frontier.push_back( Touching[v][t] );
				}
			}
		}
		Placed[Best] = GroupIndex;
		Current.Edges.push_back( (PxU32)Best );
		Used += 8;
	}
	for( PxI32 p=(PxI32)Pass; p>=0; p-- )
	{
		for( size_t g=0; g<Groups.size(); g++ )
		{
			if( Groups[g].Pass != (PxU32)p )
			{
				continue;
			}
			for( size_t i=0; i<Groups[g].Edges.size(); i++ )
			{
				const FElement& E = Elements[Groups[g].Edges[i]];
				FNpClothEdge Edge;
				Edge.A = (PxU32)E.V[0];
				Edge.B = (PxU32)E.V[1];
				Edge.C = E.V[2];
				Edge.D = E.V[3];
				Edge.Rest = (Points[Edge.A] - Points[Edge.B]).magnitude();
				Edge.BendRest = Edge.D >= 0 ? (Points[Edge.C] - Points[Edge.D]).magnitude() : 0.0f;
				Out.push_back( Edge );
			}
		}
	}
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
	NpClothOrder( Mesh->Points, Mesh->Triangles, Mesh->Edges );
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
	Cloth->Pushes.assign( NumParticles, PxVec3(0.0f) );
	Cloth->X.resize( NumParticles );
	Cloth->V.assign( NumParticles, PxVec3(0.0f) );
	Cloth->Touch.assign( NumParticles, PxVec3(0.0f) );
	Cloth->FaceNormal.assign( NumParticles, PxVec3(0.0f) );
	Cloth->FaceDistance.assign( NumParticles, 0.0f );
	const PxTransform Pose = N2P( InDesc.globalPose );
	for( PxU32 i=0; i<NumParticles; i++ )
	{
		Cloth->Weights[i] = Mass[i] > 0.0f ? 1.0f / Mass[i] : 0.0f;
		Cloth->X[i] = Pose.transform( Mesh->Points[i] );
	}
	Cloth->Ahead = PxBounds3::empty();
	for( PxU32 i=0; i<NumParticles; i++ )
	{
		Cloth->Ahead.include( Cloth->X[i] );
	}
	Cloth->WakeCounter = PxMax( InDesc.wakeUpCounter, 0.0f );
	Mesh->Uses++;
	S->Cloths.push_back( Cloth );
	char Message[128];
	snprintf( Message, sizeof(Message), "cloth made: %u particles, %u triangles, %u edges", NumParticles, (unsigned)Mesh->Triangles.size() / 3, (unsigned)Mesh->Edges.size() );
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
	Cloth->Mesh->Uses--;
	delete Cloth;
}

NxU32 NxScene::getNbCloths() const						{ return (NxU32)Np(this)->Cloths.size(); }
NxCloth** NxScene::getCloths()							{ NpScene* S = Np(this); return S->Cloths.empty() ? 0 : &S->Cloths[0]; }

static PxVec3 NpAttachedAt( const FNpClothAttachment& A )
{
	if( A.Kind == FNpClothAttachment::Shape && A.To && A.To->Px && A.To->Actor && A.To->Actor->Px )
	{
		return PxShapeExt::getGlobalPose( *A.To->Px, *A.To->Actor->Px ).transform( A.At );
	}
	return A.At;
}

/** One edge's two vertices made a share of the way to their length, each moved by its inverse mass. */
static PX_FORCE_INLINE void NpClothLength( std::vector<PxVec3>& P, const std::vector<PxReal>& W, PxU32 a, PxU32 b, PxReal Rest, PxReal Share )
{
	const PxReal Wa = W[a], Wb = W[b];
	if( Wa + Wb <= 0.0f )
	{
		return;
	}
	const PxVec3 D = P[a] - P[b];
	const PxReal L = D.magnitude();
	if( L <= 0.0f )
	{
		return;
	}
	const PxVec3 Move = D * (Share * (L - Rest) / (L * (Wa + Wb)));
	P[a] -= Move * Wa;
	P[b] += Move * Wb;
}

/**
 * PhysX 2.7's step of a cloth (docs/porting/LOG.md, "Cloth: the cooker's order read from its code"): every free
 * particle, and every held one, gets gravity, the external acceleration and what was pushed in the frame, and moves by
 * its speed; the contacts with the shapes are found; then, as many times as the iterations, each edge in the cooked
 * order is made a share of the way to its length, and with NX_CLF_BENDING its two opposite vertices to theirs, the
 * share 1 - (1 - stiffness)^(1/iterations), the held particles go where they belong, and what collides is put out of
 * the shapes; the speed is the step's move, and with NX_CLF_DAMPING each edge in the same order brings its ends'
 * speeds together; then friction acts on the particles that met a shape.
 */
void NpCloth::Step( NxReal Dt )
{
	if( Dt <= 0.0f || IsSleeping() )
	{
		return;
	}
	bStepped = true;
	LastDt = Dt;
	const PxU32 Num = (PxU32)X.size();
	std::vector<PxReal> W( Num );
	for( PxU32 i=0; i<Num; i++ )
	{
		W[i] = ((Desc.flags & NX_CLF_STATIC) || Attached[i].Kind != FNpClothAttachment::None) ? 0.0f : Weights[i];
	}
	NxVec3 Gravity( 0.0f );
	if( Desc.flags & NX_CLF_GRAVITY )
	{
		Scene->getGravity( Gravity );
	}
	const PxVec3 Accel = N2P(Gravity) + N2P(Desc.externalAcceleration);
	const PxReal Friction = PxClamp( Desc.friction, 0.0f, 1.0f );
	std::vector<PxVec3> P( Num );
	for( PxU32 i=0; i<Num; i++ )
	{
		if( W[i] > 0.0f )
		{
			V[i] += (Accel + Pushes[i]) * Dt;
			P[i] = X[i] + V[i] * Dt;
		}
		else if( Attached[i].Kind != FNpClothAttachment::None )
		{
			// (a held particle goes as a free one would until the first iteration's edges have seen it there; then
			// onto its hold)
			V[i] += (Accel + Pushes[i]) * Dt;
			P[i] = X[i] + V[i] * Dt;
		}
		else
		{
			P[i] = X[i];
		}
		Touch[i] = PxVec3(0.0f);
	}
	const PxU32 Iterations = PxMax( 1u, Desc.solverIterations );
	const PxReal Stretch = 1.0f - PxPow( 1.0f - PxClamp( Desc.stretchingStiffness, 0.0f, 1.0f ), 1.0f / Iterations );
	const PxReal Bend = (Desc.flags & NX_CLF_BENDING) ? 1.0f - PxPow( 1.0f - PxClamp( Desc.bendingStiffness, 0.0f, 1.0f ), 1.0f / Iterations ) : 0.0f;
	const std::vector<FNpClothEdge>& Edges = Mesh->Edges;
	// (the contacts are found before the first iteration, where nothing is put out; what collides is put out of the
	// shapes after each iteration's edges)
	if( !(Desc.flags & NX_CLF_DISABLE_COLLISION) )
	{
		Collide( P, W, true );
	}
	for( PxU32 it=0; it<Iterations; it++ )
	{
		for( size_t e=0; e<Edges.size(); e++ )
		{
			const FNpClothEdge& E = Edges[e];
			NpClothLength( P, W, E.A, E.B, E.Rest, Stretch );
			if( Bend > 0.0f && E.D >= 0 )
			{
				NpClothLength( P, W, (PxU32)E.C, (PxU32)E.D, E.BendRest, Bend );
			}
		}
		if( bAnyAttached )
		{
			for( PxU32 i=0; i<Num; i++ )
			{
				if( Attached[i].Kind != FNpClothAttachment::None )
				{
					P[i] = NpAttachedAt( Attached[i] );
				}
			}
		}
		if( !(Desc.flags & NX_CLF_DISABLE_COLLISION) )
		{
			Collide( P, W, false );
		}
	}
	const PxReal InvDt = 1.0f / Dt;
	for( PxU32 i=0; i<Num; i++ )
	{
		// (a held particle's speed is how far it moved in the step)
		V[i] = (W[i] > 0.0f || Attached[i].Kind != FNpClothAttachment::None) ? (P[i] - X[i]) * InvDt : PxVec3(0.0f);
		X[i] = P[i];
	}
	if( (Desc.flags & NX_CLF_DAMPING) && Desc.dampingCoefficient > 0.0f )
	{
		// each edge in the cooked order brings its ends' speeds together by half the coefficient of their difference,
		// whatever their masses; an edge with a held end is left alone
		const PxReal Half = 0.5f * PxClamp( Desc.dampingCoefficient, 0.0f, 1.0f );
		for( size_t e=0; e<Edges.size(); e++ )
		{
			const FNpClothEdge& E = Edges[e];
			if( W[E.A] > 0.0f && W[E.B] > 0.0f )
			{
				const PxVec3 Change = (V[E.B] - V[E.A]) * Half;
				V[E.A] += Change;
				V[E.B] -= Change;
			}
		}
	}
	// with friction, a free particle that met a shape in the step keeps, after the damping, none of its speed into the
	// shape and the share 1 - friction of its speed along it; a box's plane for the step counts as met
	if( Friction > 0.0f && !(Desc.flags & NX_CLF_DISABLE_COLLISION) )
	{
		for( PxU32 i=0; i<Num; i++ )
		{
			const PxVec3& Normal = FaceNormal[i].isZero() ? Touch[i] : FaceNormal[i];
			if( W[i] > 0.0f && !Normal.isZero() )
			{
				const PxReal Into = V[i].dot( Normal );
				V[i] = (V[i] - Normal * Into) * (1.0f - Friction) + Normal * PxMax( Into, 0.0f );
			}
		}
	}
	// (asleep once every particle has been slower than the threshold for the wake counter's time)
	const PxReal Sleep = Desc.sleepLinearVelocity >= 0.0f ? Desc.sleepLinearVelocity : 0.15f;
	PxReal Fastest = 0.0f;
	for( PxU32 i=0; i<Num; i++ )
	{
		Fastest = PxMax( Fastest, V[i].magnitudeSquared() );
	}
	if( Fastest < Sleep * Sleep )
	{
		WakeCounter -= Dt;
		if( WakeCounter <= 0.0f )
		{
			WakeCounter = 0.0f;
			std::fill( V.begin(), V.end(), PxVec3(0.0f) );
		}
	}
	else
	{
		WakeCounter = 0.4f;
	}
	Ahead = PxBounds3::empty();
	for( PxU32 i=0; i<Num; i++ )
	{
		Ahead.include( X[i] + V[i] * Dt );
	}
}

/**
 * Every free particle put out of the shapes it is in, half the thickness and 0.0001 off their faces, as PhysX 2.7 does
 * it. The shapes are gathered in the first pass of the step: those whose bounds come within 0.05 of the bounds of the
 * particles where they are and of where the last step left them bound to go (each place moved by its speed for a
 * step). A box tests a particle whose move (from where it was to where it went), grown by half the thickness and
 * 0.01, meets the box's bounds, and gives it at most one plane for the step, found in the first pass, the box grown by
 * half the thickness: a particle that was strictly inside gets the face nearest to where it was; one whose move enters
 * the box gets the face it enters by, the earliest entry of all boxes; one that does not enter but was within 0.01 of
 * the box gets the plane through the box's point nearest to where it was, facing it (none at all when it was on the
 * box), the nearest such box; an entry wins over a near box and being inside over both. The first pass, before the
 * first iteration's edges, puts nothing out; in every pass after it the particle is put back onto its plane when it is
 * behind it, and the other shapes push out what is in them.
 */
void NpCloth::Collide( std::vector<PxVec3>& P, const std::vector<PxReal>& W, bool bFirst )
{
	const PxReal Radius = PxMax( Desc.thickness, 0.0f ) * 0.5f + 1.0e-4f;
	// (how near a box a particle that does not enter it is given the box's plane)
	const PxReal Near = 0.01f;
	if( bFirst )
	{
		std::fill( FaceNormal.begin(), FaceNormal.end(), PxVec3(0.0f) );
	}
	// (each particle's contact with the boxes so far, as PhysX 2.7 orders them: -1 none, from -1 to 0 near a box
	// by how near, from 0 to 1 entering a box by when, 1 inside one)
	std::vector<PxReal> FaceAt;
	if( bFirst )
	{
		// (the shapes of the step: those whose bounds come within 0.05 of the bounds of the particles where they are
		// and where the last step left them bound to go, whatever the cloth's thickness; gathered once, for every pass)
		struct FGather : public PxQueryFilterCallback
		{
			std::vector< std::pair<PxShape*, PxRigidActor*> >* Out;
			virtual PxQueryHitType::Enum preFilter( const PxFilterData&, const PxShape* Shape, const PxRigidActor* Actor, PxHitFlags& )
			{
				Out->push_back( std::make_pair( (PxShape*)Shape, (PxRigidActor*)Actor ) );
				return PxQueryHitType::eNONE;
			}
			virtual PxQueryHitType::Enum postFilter( const PxFilterData&, const PxQueryHit& )
			{
				return PxQueryHitType::eNONE;
			}
		};
		const PxReal Gather = 0.05f;
		PxBounds3 Bounds = Ahead;
		for( size_t i=0; i<X.size(); i++ )
		{
			Bounds.include( X[i] );
		}
		const PxBounds3 Reach( Bounds.minimum - PxVec3( Gather ), Bounds.maximum + PxVec3( Gather ) );
		std::vector< std::pair<PxShape*, PxRigidActor*> > Found;
		FGather Callback;
		Callback.Out = &Found;
		PxOverlapBuffer Buffer;
		Scene->Px->overlap( PxBoxGeometry( Reach.getExtents() ), PxTransform( Reach.getCenter() ), Buffer,
			PxQueryFilterData( PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER ), &Callback );
		Gathered.clear();
		for( size_t n=0; n<Found.size(); n++ )
		{
			const NpShape* Shape = (const NpShape*)Found[n].first->userData;
			if( !Shape || Shape->Type == NX_SHAPE_WHEEL || !Shape->Actor || !Shape->Actor->Px || (Shape->Flags & NX_SF_DISABLE_COLLISION)
				|| (Shape->Actor->ActorFlags & NX_AF_DISABLE_COLLISION) || !Scene->MasksCollide( Desc.groupsMask, Shape->Mask ) )
			{
				continue;
			}
			if( Reach.intersects( PxShapeExt::getWorldBounds( *Found[n].first, *Found[n].second, 1.0f ) ) )
			{
				Gathered.push_back( Found[n] );
			}
		}
	}
	{
		for( size_t h=0; h<Gathered.size(); h++ )
		{
			PxShape* const HitShape = Gathered[h].first;
			PxRigidActor* const HitActor = Gathered[h].second;
			const PxTransform Pose = PxShapeExt::getGlobalPose( *HitShape, *HitActor );
			const PxGeometryHolder Geometry = HitShape->getGeometry();
			if( Geometry.getType() == PxGeometryType::eBOX )
			{
				if( !bFirst )
				{
					continue;
				}
				// (in the box's frame, the box grown by half the thickness; a plane is put 0.0001 further out)
				const PxVec3 Ext = Geometry.box().halfExtents + PxVec3( Radius - 1.0e-4f );
				const PxBounds3 BoxBounds = PxShapeExt::getWorldBounds( *HitShape, *HitActor, 1.0f );
				if( FaceAt.empty() )
				{
					FaceAt.assign( P.size(), -1.0f );
				}
				for( size_t i=0; i<P.size(); i++ )
				{
					if( W[i] <= 0.0f )
					{
						continue;
					}
					// (a particle whose move, grown by half the thickness and the margin, misses the box's bounds is not tested)
					const PxBounds3 Move( X[i].minimum( P[i] ) - PxVec3( Radius - 1.0e-4f + Near ), X[i].maximum( P[i] ) + PxVec3( Radius - 1.0e-4f + Near ) );
					if( !Move.intersects( BoxBounds ) )
					{
						continue;
					}
					const PxVec3 S = Pose.transformInv( X[i] ), E = Pose.transformInv( P[i] );
					PxReal& T = FaceAt[i];
					PxVec3 Normal( 0.0f ), At( 0.0f );
					bool bTaken = false;
					if( PxAbs( S.x ) < Ext.x && PxAbs( S.y ) < Ext.y && PxAbs( S.z ) < Ext.z )
					{
						// (inside: the face nearest to where it was)
						PxU32 Axis = 0;
						PxReal Depth = Ext.x - PxAbs( S.x );
						for( PxU32 k=1; k<3; k++ )
						{
							if( Ext[k] - PxAbs( S[k] ) < Depth )
							{
								Axis = k;
								Depth = Ext[k] - PxAbs( S[k] );
							}
						}
						if( T < 1.0f )
						{
							Normal[Axis] = S[Axis] < 0.0f ? -1.0f : 1.0f;
							At = S;
							At[Axis] = Normal[Axis] * Ext[Axis];
							T = 1.0f;
							bTaken = true;
						}
					}
					else if( T < 1.0f )
					{
						// (near: within 0.01 of the box, the nearer box first)
						const PxVec3 Closest( PxClamp( S.x, -Ext.x, Ext.x ), PxClamp( S.y, -Ext.y, Ext.y ), PxClamp( S.z, -Ext.z, Ext.z ) );
						const PxVec3 Off = S - Closest;
						const PxReal Off2 = Off.magnitudeSquared();
						if( Off2 < 1.0e-4f && T < 0.0f )
						{
							const PxReal Dist = PxSqrt( Off2 );
							const PxReal Was = Dist / -Near;
							if( Dist <= Near && T < Was )
							{
								T = Was < 0.0f ? Was : -1.0e-4f;
								Normal = Dist != 0.0f ? Off * (1.0f / Dist) : PxVec3(0.0f);
								At = Closest;
								bTaken = true;
							}
						}
						// (entering: the slabs of the three axes, the entry the latest of them, the exit the earliest)
						const PxVec3 Move = E - S;
						PxReal Enter = -PX_MAX_F32, Leave = PX_MAX_F32;
						PxVec3 EnterNormal( 0.0f );
						bool bMiss = false;
						for( PxU32 k=0; k<3 && !bMiss; k++ )
						{
							if( Move[k] == 0.0f )
							{
								bMiss = S[k] < -Ext[k] || S[k] > Ext[k];
								continue;
							}
							const PxReal Side = Move[k] > 0.0f ? -1.0f : 1.0f;
							const PxReal In = (Side * Ext[k] - S[k]) / Move[k], Out = (-Side * Ext[k] - S[k]) / Move[k];
							if( In > Enter )
							{
								Enter = In;
								EnterNormal = PxVec3( 0.0f );
								EnterNormal[k] = Side;
							}
							Leave = PxMin( Leave, Out );
						}
						if( !bMiss && Enter <= Leave && Enter < 1.0f && Leave >= 0.0f && Enter >= 0.0f && (T < 0.0f || Enter < T) )
						{
							T = Enter;
							Normal = EnterNormal;
							At = S * (1.0f - Enter) + E * Enter;
							bTaken = true;
						}
					}
					if( bTaken )
					{
						FaceNormal[i] = Pose.rotate( Normal );
						FaceDistance[i] = FaceNormal[i].dot( Pose.transform( At + Normal * 1.0e-4f ) );
					}
				}
				continue;
			}
			for( size_t i=0; i<P.size() && !bFirst; i++ )
			{
				if( W[i] <= 0.0f )
				{
					continue;
				}
				PxVec3 Direction;
				PxF32 Depth;
				if( PxGeometryQuery::computePenetration( Direction, Depth, PxSphereGeometry(Radius), PxTransform(P[i]), Geometry.any(), Pose ) && Depth > 0.0f )
				{
					P[i] += Direction * Depth;
					Touch[i] = Direction;
				}
			}
		}
	}
	for( size_t i=0; i<P.size() && !bFirst; i++ )
	{
		if( W[i] > 0.0f && !FaceNormal[i].isZero() )
		{
			const PxReal Behind = FaceNormal[i].dot( P[i] ) - FaceDistance[i];
			if( Behind < 0.0f )
			{
				P[i] -= FaceNormal[i] * Behind;
				Touch[i] = FaceNormal[i];
			}
		}
	}
}

/**
 * After a step the cloth moved in, and after its first step whatever it did: the particles and their normals into the
 * application's mesh data, the indices with the first. Nothing is written when the cloth is made, nor in a step it
 * sleeps through.
 */
void NpCloth::AfterStep()
{
	const NxMeshData& Out = Desc.meshData;
	const PxU32 NumParticles = (PxU32)X.size();
	const PxU32 NumVerts = PxMin( NumParticles, Out.maxVertices );
	std::vector<PxVec3> Normals( NumParticles, PxVec3(0.0f) );
	const std::vector<PxU32>& Tris = Mesh->Triangles;
	for( size_t t=0; t+2<Tris.size(); t+=3 )
	{
		const PxVec3 N = (X[Tris[t+1]] - X[Tris[t]]).cross( X[Tris[t+2]] - X[Tris[t]] );
		Normals[Tris[t]] += N;
		Normals[Tris[t+1]] += N;
		Normals[Tris[t+2]] += N;
	}
	for( PxU32 i=0; i<NumVerts; i++ )
	{
		if( Out.verticesPosBegin )
		{
			*(NxVec3*)((NxU8*)Out.verticesPosBegin + i * Out.verticesPosByteStride) = P2N( X[i] );
		}
		if( Out.verticesNormalBegin )
		{
			PxVec3 N = Normals[i];
			N.normalizeSafe();
			*(NxVec3*)((NxU8*)Out.verticesNormalBegin + i * Out.verticesNormalByteStride) = P2N(N);
		}
	}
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
		*Out.dirtyBufferFlagsPtr = NX_MDF_VERTICES_POS_DIRTY | NX_MDF_VERTICES_NORMAL_DIRTY | (bWritten ? 0 : NX_MDF_INDICES_DIRTY);
	}
	bWritten = true;
}

/** At the end of the frame's steps: the frame's pushes are spent. */
void NpCloth::EndFrame()
{
	if( bAnyPushed )
	{
		std::fill( Pushes.begin(), Pushes.end(), PxVec3(0.0f) );
		bAnyPushed = false;
	}
}

void NpScene::ClothsBeforeStep( NxReal Dt )
{
	for( size_t i=0; i<Cloths.size(); i++ )
	{
		static_cast<NpCloth*>(Cloths[i])->Step(Dt);
	}
}

void NpScene::ClothsAfterStep()
{
	// (NXCOMPAT_LOG: every sixtieth step each cloth's middle, size and whether it sleeps)
	static const bool bLog = getenv("NXCOMPAT_LOG") != 0;
	for( size_t i=0; i<Cloths.size(); i++ )
	{
		NpCloth* Cloth = static_cast<NpCloth*>(Cloths[i]);
		if( Cloth->bStepped || !Cloth->bWritten )
		{
			Cloth->AfterStep();
		}
		Cloth->bStepped = false;
		if( bLog && NumSteps % 60 == 0 )
		{
			PxBounds3 B = PxBounds3::empty();
			for( size_t p=0; p<Cloth->X.size(); p++ )
			{
				B.include( Cloth->X[p] );
			}
			char Message[192];
			snprintf( Message, sizeof(Message), "cloth %u at step %u: middle %.3f %.3f %.3f size %.3f %.3f %.3f%s", (unsigned)i, (unsigned)NumSteps,
				B.getCenter().x, B.getCenter().y, B.getCenter().z, B.getDimensions().x, B.getDimensions().y, B.getDimensions().z, Cloth->IsSleeping() ? " asleep" : "" );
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
NxU32 NxCloth::getNumberOfParticles()					{ return (NxU32)Np(this)->X.size(); }
NxMeshData NxCloth::getMeshData()						{ return Np(this)->Desc.meshData; }

void NxCloth::getWorldBounds( NxBounds3& Bounds ) const
{
	const NpCloth* C = Np(this);
	PxBounds3 B = PxBounds3::empty();
	for( size_t i=0; i<C->X.size(); i++ )
	{
		B.include( C->X[i] );
	}
	Bounds.set( P2N(B.minimum), P2N(B.maximum) );
}

void NxCloth::setGlobalPose( const NxMat34& InPose )
{
	// (the whole sheet moved from where its pose was to the new one: PhysX 2 places every particle so)
	NpCloth* C = Np(this);
	const PxTransform From = N2P( C->Desc.globalPose ), To = N2P( InPose );
	const PxTransform Move = To * From.getInverse();
	for( size_t i=0; i<C->X.size(); i++ )
	{
		C->X[i] = Move.transform( C->X[i] );
	}
	C->Desc.globalPose = InPose;
	C->WakeUp();
}

void NxCloth::getPositions( void* Buffer, NxU32 ByteStride )
{
	const NpCloth* C = Np(this);
	for( size_t i=0; i<C->X.size(); i++ )
	{
		*(NxVec3*)((NxU8*)Buffer + i * ByteStride) = P2N( C->X[i] );
	}
}

void NxCloth::setPositions( void* Buffer, NxU32 ByteStride )
{
	NpCloth* C = Np(this);
	for( size_t i=0; i<C->X.size(); i++ )
	{
		C->X[i] = N2P( *(const NxVec3*)((const NxU8*)Buffer + i * ByteStride) );
	}
}

void NxCloth::getVelocities( void* Buffer, NxU32 ByteStride )
{
	const NpCloth* C = Np(this);
	for( size_t i=0; i<C->V.size(); i++ )
	{
		*(NxVec3*)((NxU8*)Buffer + i * ByteStride) = P2N( C->V[i] );
	}
}

void NxCloth::setVelocities( void* Buffer, NxU32 ByteStride )
{
	NpCloth* C = Np(this);
	for( size_t i=0; i<C->V.size(); i++ )
	{
		C->V[i] = N2P( *(const NxVec3*)((const NxU8*)Buffer + i * ByteStride) );
	}
}

/*-----------------------------------------------------------------------------
	Attachments.
-----------------------------------------------------------------------------*/

/** A particle held to a place or a shape; every hold wakes the cloth, a particle held already as well. */
static void NpAttach( NpCloth* C, PxU32 i, FNpClothAttachment::EKind Kind, const NpShape* To, const PxVec3& At )
{
	C->Attached[i].Kind = Kind;
	C->Attached[i].To = To;
	C->Attached[i].At = At;
	C->bAnyAttached = true;
	C->WakeUp();
}

/** Every particle inside or within the cloth's thickness of a shape is held to it where it is. */
static void NpAttachTouching( NpCloth* C, const NpShape* Only )
{
	const PxReal Radius = PxMax( C->Desc.thickness, 1.0e-3f );
	const std::vector<PxVec3> At = C->X;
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

/** A particle let go; this wakes the cloth too. */
void NxCloth::freeVertex( NxU32 VertexId )
{
	NpCloth* C = Np(this);
	if( VertexId < C->Attached.size() )
	{
		C->Attached[VertexId] = FNpClothAttachment();
		C->WakeUp();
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
	C->Pushes[VertexId] += Accel;
	C->bAnyPushed = true;
	C->WakeUp();
}

void NxCloth::setExternalAcceleration( NxVec3 Acceleration )	{ Np(this)->Desc.externalAcceleration = Acceleration; }
NxVec3 NxCloth::getExternalAcceleration() const				{ return Np(this)->Desc.externalAcceleration; }

bool NxCloth::raycast( const NxRay& WorldRay, NxVec3& Hit, NxU32& VertexId )
{
	NpCloth* C = Np(this);
	const std::vector<PxVec3>& At = C->X;
	if( At.empty() )
	{
		return false;
	}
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
NxReal NxCloth::getSleepLinearVelocity() const				{ const NpCloth* C = Np(this); return C->Desc.sleepLinearVelocity >= 0.0f ? C->Desc.sleepLinearVelocity : 0.15f; }
void NxCloth::setGroup( NxCollisionGroup Group )			{ Np(this)->Desc.collisionGroup = Group; }
NxCollisionGroup NxCloth::getGroup() const					{ return Np(this)->Desc.collisionGroup; }
void NxCloth::setGroupsMask( const NxGroupsMask& Mask )		{ NpCloth* C = Np(this); C->Desc.groupsMask = Mask; C->ApplyFilter(); }
const NxGroupsMask NxCloth::getGroupsMask() const			{ return Np(this)->Desc.groupsMask; }
void NxCloth::setValidBounds( const NxBounds3& Bounds )		{ Np(this)->Desc.validBounds = Bounds; }
void NxCloth::getValidBounds( NxBounds3& Bounds ) const		{ Bounds = Np(this)->Desc.validBounds; }

bool NxCloth::isSleeping() const							{ return Np(this)->IsSleeping(); }
void NxCloth::putToSleep()									{ NpCloth* C = Np(this); C->WakeCounter = 0.0f; std::fill( C->V.begin(), C->V.end(), PxVec3(0.0f) ); }

void NxCloth::wakeUp( NxReal WakeCounterValue )
{
	NpCloth* C = Np(this);
	C->WakeCounter = WakeCounterValue > 0.0f ? WakeCounterValue : 0.4f;
}
