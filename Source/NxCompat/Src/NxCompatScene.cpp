/*=============================================================================
	NxCompatScene.cpp: the scene: which shapes collide, contact reports, stepping, materials, ray queries.
=============================================================================*/

#include "NxCompatInternal.h"
#include <stdio.h>
#include <stdlib.h>
#include <chrono>

/*-----------------------------------------------------------------------------
	Filtering. Every pair goes to pairFound, which has the two shapes and decides as PhysX 2 did: shape and actor
	flags, collision groups, the groups-mask equation, the flags of the pair of actors and of their groups.
-----------------------------------------------------------------------------*/

static PxFilterFlags NpFilterShader( PxFilterObjectAttributes Attributes0, PxFilterData FilterData0, PxFilterObjectAttributes Attributes1, PxFilterData FilterData1,
	PxPairFlags& PairFlags, const void* ConstantBlock, PxU32 ConstantBlockSize )
{
	PairFlags = PxPairFlag::eCONTACT_DEFAULT;
	return PxFilterFlag::eCALLBACK;
}

static inline NxU32 FilterOp( NxFilterOp Op, NxU32 A, NxU32 B )
{
	switch( Op )
	{
		case NX_FILTEROP_AND:	return A & B;
		case NX_FILTEROP_OR:	return A | B;
		case NX_FILTEROP_XOR:	return A ^ B;
		case NX_FILTEROP_NAND:	return ~(A & B);
		case NX_FILTEROP_NOR:	return ~(A | B);
		case NX_FILTEROP_NXOR:	return ~(A ^ B);
		default:				return A & B;
	}
}

bool NpScene::MasksCollide( const NxGroupsMask& A, const NxGroupsMask& B ) const
{
	const NxU32 G0[4] = { FilterOp( FilterOp0, A.bits0, FilterK0.bits0 ), FilterOp( FilterOp0, A.bits1, FilterK0.bits1 ), FilterOp( FilterOp0, A.bits2, FilterK0.bits2 ), FilterOp( FilterOp0, A.bits3, FilterK0.bits3 ) };
	const NxU32 G1[4] = { FilterOp( FilterOp1, B.bits0, FilterK1.bits0 ), FilterOp( FilterOp1, B.bits1, FilterK1.bits1 ), FilterOp( FilterOp1, B.bits2, FilterK1.bits2 ), FilterOp( FilterOp1, B.bits3, FilterK1.bits3 ) };
	NxU32 Result;
	if( FilterOp2 == NX_FILTEROP_SWAP_AND )
	{
		// the halves of one mask against the other halves of the other
		Result = (G0[0] & G1[2]) | (G0[1] & G1[3]) | (G0[2] & G1[0]) | (G0[3] & G1[1]);
	}
	else
	{
		Result = FilterOp( FilterOp2, G0[0], G1[0] ) | FilterOp( FilterOp2, G0[1], G1[1] ) | FilterOp( FilterOp2, G0[2], G1[2] ) | FilterOp( FilterOp2, G0[3], G1[3] );
	}
	return (Result != 0) == bFilterBool;
}

NxU32 NpScene::PairFlags( NpActor* A, NpActor* B ) const
{
	NxU32 Flags = ActorGroupPairFlags[A->Group & 31][B->Group & 31];
	if( !ActorPairFlags.empty() )
	{
		const std::pair<NpActor*,NpActor*> Key = A < B ? std::make_pair(A,B) : std::make_pair(B,A);
		std::map<std::pair<NpActor*,NpActor*>,NxU32>::const_iterator It = ActorPairFlags.find(Key);
		if( It != ActorPairFlags.end() )
		{
			Flags |= It->second;
		}
	}
	return Flags;
}

PxFilterFlags NpScene::pairFound( PxU32 PairID, PxFilterObjectAttributes Attributes0, PxFilterData FilterData0, const PxActor* A0, const PxShape* S0,
	PxFilterObjectAttributes Attributes1, PxFilterData FilterData1, const PxActor* A1, const PxShape* S1, PxPairFlags& OutPairFlags )
{
	NpShape* ShapeA = S0 ? (NpShape*)S0->userData : 0;
	NpShape* ShapeB = S1 ? (NpShape*)S1->userData : 0;
	if( !ShapeA || !ShapeB )
	{
		// A cloth against a shape: their groups masks decide, as two shapes' do (the cloth's mask is in its filter data).
		const bool bCloth0 = PxGetFilterObjectType(Attributes0) == PxFilterObjectType::eCLOTH;
		const bool bCloth1 = PxGetFilterObjectType(Attributes1) == PxFilterObjectType::eCLOTH;
		const NpShape* Other = bCloth0 ? ShapeB : (bCloth1 ? ShapeA : 0);
		if( !Other || !Other->Actor )
		{
			return PxFilterFlag::eSUPPRESS;
		}
		const PxFilterData& Data = bCloth0 ? FilterData0 : FilterData1;
		NxGroupsMask ClothMask;
		ClothMask.bits0 = Data.word0;
		ClothMask.bits1 = Data.word1;
		ClothMask.bits2 = Data.word2;
		ClothMask.bits3 = Data.word3;
		if( (Other->Flags & NX_SF_DISABLE_COLLISION) || (Other->Actor->ActorFlags & NX_AF_DISABLE_COLLISION)
			|| !MasksCollide( bCloth0 ? ClothMask : Other->Mask, bCloth0 ? Other->Mask : ClothMask ) )
		{
			return PxFilterFlag::eSUPPRESS;
		}
		return PxFilterFlag::eDEFAULT;
	}
	NpActor* ActorA = ShapeA->Actor;
	NpActor* ActorB = ShapeB->Actor;
	if( (ActorA->ActorFlags | ActorB->ActorFlags) & NX_AF_DISABLE_COLLISION )
	{
		return PxFilterFlag::eSUPPRESS;
	}
	if( !GroupCollision[ShapeA->Group & 31][ShapeB->Group & 31] || !MasksCollide( ShapeA->Mask, ShapeB->Mask ) )
	{
		return PxFilterFlag::eSUPPRESS;
	}
	const NxU32 Flags = PairFlags( ActorA, ActorB );
	if( Flags & NX_IGNORE_PAIR )
	{
		return PxFilterFlag::eSUPPRESS;
	}
	if( ((ShapeA->Flags | ShapeB->Flags) & NX_SF_DISABLE_COLLISION) || ShapeA->Type == NX_SHAPE_WHEEL || ShapeB->Type == NX_SHAPE_WHEEL )
	{
		// A pair without contacts: PhysX 2.7 counts a shape that does not collide, and what a wheel reaches, among a
		// body's interactions, its threshold for sleep growing with them (physcall sleepcount, sleepground).
		OutPairFlags = PxPairFlags();
		return PxFilterFlag::eDEFAULT;
	}
	OutPairFlags = PxPairFlag::eDETECT_DISCRETE_CONTACT;
	// Every pair has its contacts shown before they are solved (onContactModify). What a body with wheels touches
	// with its hull is kept there for its wheels' rows; and PhysX 3.4 joins the contacts of all the shapes two
	// bodies touch with into one for the solver unless they are shown so, with one patch of friction for all of
	// them: a body standing on two balls rubbed twice as hard as on PhysX 2.7, which rubs shape by shape
	// (physcall rub).
	OutPairFlags |= PxPairFlag::eMODIFY_CONTACTS;
	const bool bResponse = !((ActorA->ActorFlags | ActorB->ActorFlags) & NX_AF_DISABLE_RESPONSE) && !((ShapeA->Flags | ShapeB->Flags) & NX_SF_DISABLE_RESPONSE);
	if( bResponse )
	{
		OutPairFlags |= PxPairFlag::eSOLVE_CONTACT;
	}
	if( Desc.userContactReport )
	{
		if( Flags & NX_NOTIFY_ON_START_TOUCH )
		{
			OutPairFlags |= PxPairFlag::eNOTIFY_TOUCH_FOUND | PxPairFlag::eNOTIFY_CONTACT_POINTS;
		}
		if( Flags & NX_NOTIFY_ON_TOUCH )
		{
			OutPairFlags |= PxPairFlag::eNOTIFY_TOUCH_PERSISTS | PxPairFlag::eNOTIFY_CONTACT_POINTS;
		}
		if( Flags & NX_NOTIFY_ON_END_TOUCH )
		{
			OutPairFlags |= PxPairFlag::eNOTIFY_TOUCH_LOST;
		}
	}
	if( (Flags & NX_NOTIFY_CONTACT_MODIFICATION) && Desc.userContactModify )
	{
		OutPairFlags |= PxPairFlag::eMODIFY_CONTACTS;
	}
	// (NXCOMPAT_NANCHECK looks at the contacts of every body with wheels)
	static const bool bWatchContacts = getenv("NXCOMPAT_NANCHECK") != 0;
	if( bWatchContacts && (ActorA->Wheels.size() || ActorB->Wheels.size()) )
	{
		OutPairFlags |= PxPairFlag::eMODIFY_CONTACTS;
	}
	return PxFilterFlag::eDEFAULT;
}

/*-----------------------------------------------------------------------------
	Reports.
-----------------------------------------------------------------------------*/

/**
 * The normal PhysX 2.7 reports for a contact's normal N: the first axis of its frame, the shortest turn taking x to N
 * with the angle from N's y and z parts alone (N's x comes back from N's length as rounded); near x or -x, that axis.
 */
static NxVec3 NpReportNormal27( const NxVec3& N )
{
	if( N.x > 0.9999f )
	{
		return NxVec3( 1.0f, 0.0f, 0.0f );
	}
	if( N.x < -0.9999f )
	{
		return NxVec3( -1.0f, 0.0f, 0.0f );
	}
	const double Y = N.y, Z = N.z;
	const double S = sqrt( Y*Y + Z*Z );
	const double Sine = S < 1.0 ? S : 1.0;
	const double Cosine = sqrt( 1.0 - Sine*Sine ) * (N.x < 0.0f ? -1.0 : 1.0);
	const double HalfSine = sqrt( (1.0 - Cosine) * 0.5 ), HalfCosine = sqrt( (1.0 + Cosine) * 0.5 );
	const float Qy = (float)(-Z * HalfSine / S), Qz = (float)(Y * HalfSine / S), Qw = (float)HalfCosine;
	return NxVec3( (float)(1.0 - 2.0*((double)Qy*Qy + (double)Qz*Qz)), (float)(2.0*(double)Qw*Qz), (float)(-2.0*(double)Qw*Qy) );
}

void NpScene::onContact( const PxContactPairHeader& Header, const PxContactPair* Pairs, PxU32 NbPairs )
{
	if( !Desc.userContactReport || (Header.flags & (PxContactPairHeaderFlag::eREMOVED_ACTOR_0 | PxContactPairHeaderFlag::eREMOVED_ACTOR_1)) )
	{
		return;
	}
	NpActor* ActorA = Header.actors[0] ? (NpActor*)Header.actors[0]->userData : 0;
	NpActor* ActorB = Header.actors[1] ? (NpActor*)Header.actors[1]->userData : 0;
	if( !ActorA || !ActorB )
	{
		return;
	}
	// PhysX 2.7 names the actor made first as the pair's first; the forces are those on it and the normals point
	// towards it (physcall report). PhysX 3.4's order is its own: the pair is turned round where it differs.
	const bool bSwap = ActorB->Serial < ActorA->Serial;
	if( bSwap )
	{
		std::swap( ActorA, ActorB );
	}
	const PxReal Sign = bSwap ? -1.0f : 1.0f;
	NxContactStreamData Stream;
	NxContactPair Pair;
	Pair.actors[0] = ActorA;
	Pair.actors[1] = ActorB;
	Pair.sumNormalForce.zero();
	Pair.sumFrictionForce.zero();
	NxU32 Events = 0;
	const NxReal InvDt = StepDt > 0.0f ? 1.0f / StepDt : 0.0f;
	std::vector<PxContactPairPoint> Points;
	std::vector<PxVec3> Normals;
	for( PxU32 i=0; i<NbPairs; i++ )
	{
		const PxContactPair& In = Pairs[i];
		if( In.flags & (PxContactPairFlag::eREMOVED_SHAPE_0 | PxContactPairFlag::eREMOVED_SHAPE_1) )
		{
			continue;
		}
		if( In.events & PxPairFlag::eNOTIFY_TOUCH_FOUND )
		{
			Events |= NX_NOTIFY_ON_START_TOUCH;
		}
		if( In.events & PxPairFlag::eNOTIFY_TOUCH_PERSISTS )
		{
			Events |= NX_NOTIFY_ON_TOUCH;
		}
		if( In.events & PxPairFlag::eNOTIFY_TOUCH_LOST )
		{
			Events |= NX_NOTIFY_ON_END_TOUCH;
		}
		NpContactShapePair Out;
		Out.Shapes[bSwap ? 1 : 0] = (NpShape*)In.shapes[0]->userData;
		Out.Shapes[bSwap ? 0 : 1] = (NpShape*)In.shapes[1]->userData;
		if( !Out.Shapes[0] || !Out.Shapes[1] )
		{
			continue;
		}
		Points.resize( In.contactCount );
		const PxU32 Count = In.contactCount ? In.extractContacts( &Points[0], In.contactCount ) : 0;
		// (PhysX 3.4 gives a report each patch's first normal; the contacts of a pair shown before they were solved
		// keep their own, and PhysX 2.7 reports each point's own)
		Normals.resize( Count );
		PxContactStreamIterator Iter( In.contactPatches, In.contactPoints, In.getInternalFaceIndices(), In.patchCount, In.contactCount );
		const bool bOwnNormals = Iter.mStreamFormat == PxContactStreamIterator::eMODIFIABLE_STREAM;
		for( PxU32 n=0; n<Count && Iter.hasNextPatch(); )
		{
			Iter.nextPatch();
			for( ; n<Count && Iter.hasNextContact(); n++ )
			{
				Iter.nextContact();
				Normals[n] = bOwnNormals ? reinterpret_cast<const PxModifiableContact*>( Iter.contact )->normal : Iter.getContactNormal();
			}
		}
		const bool bImpulses = In.flags.isSet( PxContactPairFlag::eINTERNAL_HAS_IMPULSES );
		for( PxU32 p=0; p<Count; p++ )
		{
			// a patch is a run of points with one normal, the normal as PhysX 2.7 reports it (to the bit)
			const NxVec3 Normal = NpReportNormal27( P2N( Normals[p] ) * Sign );
			if( Out.Patches.empty() || Out.Patches.back().Normal.x != Normal.x || Out.Patches.back().Normal.y != Normal.y || Out.Patches.back().Normal.z != Normal.z )
			{
				NpContactPatch Patch;
				Patch.Normal = Normal;
				Out.Patches.push_back(Patch);
			}
			NpContactPoint Point;
			Point.Point = P2N( Points[p].position );
			Point.Separation = Points[p].separation;
			// (PhysX 2.7 reports no force per point to a report the engine asks for)
			Point.Force = 0.0f;
			Point.Feature0 = Points[p].internalFaceIndex0;
			Point.Feature1 = Points[p].internalFaceIndex1;
			Out.Patches.back().Points.push_back(Point);
			// (each point's force along its reported normal)
			Pair.sumNormalForce += Normal * ((bImpulses ? In.contactImpulses[p] : 0.0f) * InvDt);
		}
		Stream.Pairs.push_back(Out);
	}
	if( Events )
	{
		NumContactReports++;
		Pair.stream = &Stream;
		Desc.userContactReport->onContactNotify( Pair, Events );
	}
}

/** One contact of a pair, all PhysX 3.4 lets be set of it, for putting a pair's contacts in another order. */
struct FNpContactCopy
{
	PxVec3	Point, Normal, Target;
	PxReal	Separation, MaxImpulse, StaticFriction, DynamicFriction, Restitution;
	PxReal	Key[3];
};

static bool NpContactBefore( const FNpContactCopy& A, const FNpContactCopy& B )
{
	for( int Axis=0; Axis<3; Axis++ )
	{
		if( A.Key[Axis] != B.Key[Axis] )
		{
			return A.Key[Axis] < B.Key[Axis];
		}
	}
	return false;
}

/**
 * A box against a height field touches it at its own corners, each once, as PhysX 2.7 has it (a box on flat
 * terrain moves exactly as on a plane there: physcall rubtip.terrain). PhysX 3.4 clips the box's face against each
 * triangle and gives thirty points for four: the others are left out. (A hull has PhysX 2.7's own points:
 * Gu::contactConvexHeightfield27.)
 */
static void NpCornersOnly( PxContactModifyPair& Pair )
{
	int Side = -1;
	for( int k=0; k<2; k++ )
	{
		const PxGeometryType::Enum Mine = Pair.shape[k]->getGeometryType(), Other = Pair.shape[1-k]->getGeometryType();
		if( Mine == PxGeometryType::eBOX && Other == PxGeometryType::eHEIGHTFIELD )
		{
			Side = k;
		}
	}
	if( Side < 0 || Pair.contacts.size() < 2 )
	{
		return;
	}
	// the shape's corners, in its own frame
	std::vector<PxVec3> Corners;
	PxReal Smallest = PX_MAX_F32;
	const PxGeometryHolder Geometry = Pair.shape[Side]->getGeometry();
	const PxVec3 H = Geometry.box().halfExtents;
	for( int c=0; c<8; c++ )
	{
		Corners.push_back( PxVec3( (c & 1) ? H.x : -H.x, (c & 2) ? H.y : -H.y, (c & 4) ? H.z : -H.z ) );
	}
	Smallest = PxMin( PxMin( H.x, H.y ), H.z );
	// (the corner a contact is at, measured across its normal; none if it is at none)
	const PxReal Near = 0.01f * Smallest;
	std::vector<int> At( Pair.contacts.size(), -1 );
	bool bAnyCorner = false;
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		const PxVec3 L = Pair.transform[Side].transformInv( Pair.contacts.getPoint(c) );
		const PxVec3 N = Pair.transform[Side].rotateInv( Pair.contacts.getNormal(c) );
		for( size_t v=0; v<Corners.size(); v++ )
		{
			PxVec3 D = L - Corners[v];
			D -= N * D.dot(N);
			if( D.magnitudeSquared() < Near * Near && (L - Corners[v]).magnitude() < Smallest )
			{
				At[c] = (int)v;
				bAnyCorner = true;
				break;
			}
		}
	}
	// (only a face that lies on the field with three corners or more: an edge or a corner on the field, or a shape
	// pushed into it, keeps all PhysX 3.4 found, which is what holds it up)
	std::vector<int> Distinct;
	for( size_t c=0; c<At.size(); c++ )
	{
		if( At[c] >= 0 && std::find( Distinct.begin(), Distinct.end(), At[c] ) == Distinct.end() )
		{
			Distinct.push_back( At[c] );
		}
	}
	// (each contact at the corner nearest it, a corner once: PhysX 2.7 touches at the corner itself, as the step finds
	// the box, where PhysX 3.4's point can stand millimetres off it; physcall stack.terrain.jointed)
	{
		std::vector<int> Taken;
		for( PxU32 c=0; c<Pair.contacts.size(); c++ )
		{
			const PxVec3 L = Pair.transform[Side].transformInv( Pair.contacts.getPoint(c) );
			size_t Best = 0;
			for( size_t v=1; v<Corners.size(); v++ )
			{
				if( (L - Corners[v]).magnitudeSquared() < (L - Corners[Best]).magnitudeSquared() )
				{
					Best = v;
				}
			}
			if( (L - Corners[Best]).magnitude() < 0.25f * Smallest )
			{
				if( std::find( Taken.begin(), Taken.end(), (int)Best ) != Taken.end() )
				{
					Pair.contacts.ignore(c);
					continue;
				}
				Taken.push_back( (int)Best );
				Pair.contacts.setPoint( c, Pair.transform[Side].transform( Corners[Best] ) );
			}
		}
	}
	if( !bAnyCorner || Distinct.size() < 3 )
	{
		return;
	}
	std::vector<int> Seen;
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		if( At[c] < 0 || std::find( Seen.begin(), Seen.end(), At[c] ) != Seen.end() )
		{
			Pair.contacts.ignore(c);
			continue;
		}
		Seen.push_back( At[c] );
	}
}

/**
 * PhysX 2.7's height field holds a shape only where the two overlap (physcall reach.terrain: a box let down from
 * 0.002 above the field, or exactly onto it, and driven into it in one step is not held; on a plane it is); PhysX
 * 3.4's height field contacts reach out to the contact offset. Those of a pair with a field that do not overlap are
 * left out. (One exactly on the surface still counts as a touch for the next step: PxcContact.cpp.)
 */
static void NpFieldOverlapOnly( PxContactModifyPair& Pair )
{
	if( Pair.shape[0]->getGeometryType() != PxGeometryType::eHEIGHTFIELD && Pair.shape[1]->getGeometryType() != PxGeometryType::eHEIGHTFIELD )
	{
		return;
	}
	// (a box's or a hull's contact exactly on the surface is left out too: 2.7.3 touches a field at their corners under
	// it, probes/field-box)
	const PxGeometryType::Enum T0 = Pair.shape[0]->getGeometryType(), T1 = Pair.shape[1]->getGeometryType();
	const bool bCorners = T0 == PxGeometryType::eBOX || T1 == PxGeometryType::eBOX || T0 == PxGeometryType::eCONVEXMESH || T1 == PxGeometryType::eCONVEXMESH;
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		if( Pair.contacts.getSeparation(c) > 0.0f || ( bCorners && Pair.contacts.getSeparation(c) >= 0.0f ) )
		{
			Pair.contacts.ignore(c);
		}
	}
}

/**
 * PhysX 2.7 solves the contacts of a body with a plane or a height field in the order they stand on the body's
 * shape (the shape of the actor made later), by x, then z, then y (physcall rubtip: a box let down tipped or sunk
 * turns as on the library only so); a box on a height field by x, then y, then z, the order 2.7.3's box takes its
 * corners in there (physcall stack.terrain.pressed: a box sunk whole); a box with more than four corners under a plane
 * by x, then y, then z, as 2.7.3's generator makes them (physcall depen.box.0.2 and 0.4: a box sunk to its top, wholly).
 * A capsule's contacts start at the end its axis points to on a plane, where they lie on the ground (physcall depen: a
 * capsule pushed out of a plane spins as on the library only so, whichever way it lies). PhysX 3.4's order is its
 * generator's: the contacts are put in that one. (A capsule on a box or a height field comes from PhysX 2.7's own
 * generator, Gu::contactCapsuleBox27 and Gu::contactCapsuleHeightfield27, in its order.)
 */
static void NpOrderContacts( PxContactModifyPair& Pair )
{
	const PxGeometryType::Enum T0 = Pair.shape[0]->getGeometryType(), T1 = Pair.shape[1]->getGeometryType();
	const bool bPlane = T0 == PxGeometryType::ePLANE || T1 == PxGeometryType::ePLANE;
	const bool bGround = bPlane || T0 == PxGeometryType::eHEIGHTFIELD || T1 == PxGeometryType::eHEIGHTFIELD;
	const NpShape* S0 = (const NpShape*)Pair.shape[0]->userData;
	const NpShape* S1 = (const NpShape*)Pair.shape[1]->userData;
	if( !S0 || !S1 || Pair.contacts.size() < 2 )
	{
		return;
	}
	const int Side = S0->Actor->Serial <= S1->Actor->Serial ? 1 : 0;
	const bool bCapsule = Pair.shape[Side]->getGeometryType() == PxGeometryType::eCAPSULE;
	if( !bGround )
	{
		return;
	}
	// (a hull's contacts come in the order PhysX 2.7's cooker numbers its vertices, on a height field
	// (Gu::contactConvexHeightfield27) and on a plane (Gu::contactPlaneConvex); a capsule's on a height field in its
	// generator's (Gu::contactCapsuleHeightfield27))
	const bool bCapsuleOnField = (T0 == PxGeometryType::eCAPSULE && T1 == PxGeometryType::eHEIGHTFIELD) || (T1 == PxGeometryType::eCAPSULE && T0 == PxGeometryType::eHEIGHTFIELD);
	if( Pair.shape[Side]->getGeometryType() == PxGeometryType::eCONVEXMESH || bCapsuleOnField )
	{
		return;
	}
	static const int Axes[3] = { 0, 2, 1 }, BoxOnFieldAxes[3] = { 0, 1, 2 };
	// (a box with more than four corners under a plane: as 2.7.3's generator makes them, x, then y, then z)
	const bool bRuns = bPlane && Pair.shape[Side]->getGeometryType() == PxGeometryType::eBOX && Pair.contacts.size() > 4;
	const int* Order = ( !bPlane && Pair.shape[Side]->getGeometryType() == PxGeometryType::eBOX ) || bRuns ? BoxOnFieldAxes : Axes;
	std::vector<FNpContactCopy> All( Pair.contacts.size() );
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		FNpContactCopy& C = All[c];
		C.Point = Pair.contacts.getPoint(c);
		C.Normal = Pair.contacts.getNormal(c);
		C.Target = Pair.contacts.getTargetVelocity(c);
		C.Separation = Pair.contacts.getSeparation(c);
		C.MaxImpulse = Pair.contacts.getMaxImpulse(c);
		C.StaticFriction = Pair.contacts.getStaticFriction(c);
		C.DynamicFriction = Pair.contacts.getDynamicFriction(c);
		C.Restitution = Pair.contacts.getRestitution(c);
		const PxVec3 Local = Pair.transform[Side].transformInv( C.Point );
		for( int k=0; k<3; k++ )
		{
			// (rounded to a hundredth: points of one edge are one in that axis)
			C.Key[k] = ::floorf( Local[Order[k]] * 100.0f + 0.5f );
		}
		if( bCapsule && bGround )
		{
			// (a capsule's axis is PhysX 3.4's x: the end it points to first. The contact is on the ground, not at the
			// bottom of the capsule's sphere: the normal points from the capsule)
			C.Key[0] = -C.Key[0];
			if( C.Separation < 0.0f )
			{
				C.Point += C.Normal * C.Separation * (Side == 1 ? 1.0f : -1.0f);
			}
		}
	}
	std::stable_sort( All.begin(), All.end(), NpContactBefore );
	// (target speeds are set only where one is not zero: PhysX 3.4 drops the friction patches, and with them the
	// anchors kept from the step before, of a pair whose contacts have target speeds set)
	bool bAnyTarget = false;
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		bAnyTarget = bAnyTarget || !All[c].Target.isZero();
	}
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		const FNpContactCopy& C = All[c];
		Pair.contacts.setPoint( c, C.Point );
		Pair.contacts.setNormal( c, C.Normal );
		if( bAnyTarget )
		{
			Pair.contacts.setTargetVelocity( c, C.Target );
		}
		Pair.contacts.setSeparation( c, C.Separation );
		Pair.contacts.setMaxImpulse( c, C.MaxImpulse );
		Pair.contacts.setStaticFriction( c, C.StaticFriction );
		Pair.contacts.setDynamicFriction( c, C.DynamicFriction );
		Pair.contacts.setRestitution( c, C.Restitution );
	}
}

/** NXCOMPAT_TIMING=1: where a step's time goes, written every 600 steps (the solver, within it the contacts shown
	to the layer, the wheels' rows, the joints' rows, the rest of the layer's step), for frame time measurements. */
struct FNpTiming
{
	double Step, Solver, Contacts, Wheels, Joints;
	PxU32 Steps, Pairs;
	FNpTiming() : Step(0), Solver(0), Contacts(0), Wheels(0), Joints(0), Steps(0), Pairs(0) {}
};
static FNpTiming GNpTiming;
static const bool GNpTimingOn = getenv("NXCOMPAT_TIMING") != 0;
static inline double NpNow()
{
	return GNpTimingOn ? std::chrono::duration<double>( std::chrono::steady_clock::now().time_since_epoch() ).count() : 0.0;
}

/**
 * PhysX 2.7 makes contacts only where two shapes touch (probes/gap-touch: none for shapes 0.0005 apart); PhysX 3.4 out
 * to the pair's contact offset. A hull's contacts apart are let go (physcall kick: a disc resting against a wall with
 * no contact there, kicked into it, passes the first step freely on 2.7.3).
 */
static void NpHullTouchOnly( PxContactModifyPair& Pair )
{
	if( Pair.shape[0]->getGeometryType() != PxGeometryType::eCONVEXMESH && Pair.shape[1]->getGeometryType() != PxGeometryType::eCONVEXMESH )
	{
		return;
	}
	for( PxU32 c=0; c<Pair.contacts.size(); c++ )
	{
		if( Pair.contacts.getSeparation(c) > 0.0f )
		{
			Pair.contacts.ignore(c);
		}
	}
}

/**
 * PhysX 2.7 puts a ball's contact with a hull at the ball's deepest point, its centre less its radius along the
 * normal (physcall contacts.ball.hull); PhysX 3.4 at the hull's face.
 */
static void NpBallOnHull( PxContactModifyPair& Pair )
{
	for( int k=0; k<2; k++ )
	{
		if( Pair.shape[k]->getGeometryType() == PxGeometryType::eSPHERE && Pair.shape[1-k]->getGeometryType() == PxGeometryType::eCONVEXMESH )
		{
			// (the normal points from the second shape to the first)
			const PxReal Reach = Pair.shape[k]->getGeometry().sphere().radius * (k == 0 ? 1.0f : -1.0f);
			for( PxU32 c=0; c<Pair.contacts.size(); c++ )
			{
				Pair.contacts.setPoint( c, Pair.transform[k].p - Pair.contacts.getNormal(c) * Reach );
			}
		}
	}
}

void NpScene::onContactModify( PxContactModifyPair* const Pairs, PxU32 Count )
{
	const double Start = NpNow();
	struct FDone { double Start; PxU32 Count; ~FDone() { if( GNpTimingOn ) { GNpTiming.Contacts += NpNow() - Start; GNpTiming.Pairs += Count; } } } Done = { Start, Count };
	for( PxU32 i=0; i<Count; i++ )
	{
		NpFieldOverlapOnly( Pairs[i] );
		NpCornersOnly( Pairs[i] );
		NpOrderContacts( Pairs[i] );
		NpHullTouchOnly( Pairs[i] );
		NpBallOnHull( Pairs[i] );
	}
	// (PhysX 2.7 makes contacts only where two shapes touch: a pair touches by its contacts at or inside touching)
	for( PxU32 i=0; i<Count; i++ )
	{
		const PxContactModifyPair& Pair = Pairs[i];
		const NpShape* S0 = (const NpShape*)Pair.shape[0]->userData;
		const NpShape* S1 = (const NpShape*)Pair.shape[1]->userData;
		if( !S0 || !S1 || S0->Actor == S1->Actor )
		{
			continue;
		}
		for( PxU32 c=0; c<Pair.contacts.size(); c++ )
		{
			if( Pair.contacts.getSeparation(c) <= 0.0f )
			{
				TouchNow.push_back( S0->Actor->Serial < S1->Actor->Serial ? std::make_pair( S0->Actor, S1->Actor ) : std::make_pair( S1->Actor, S0->Actor ) );
				break;
			}
		}
	}
	// What the hull of a body with wheels touches, or of a body wheels' rows move, for those rows in the next step.
	for( PxU32 i=0; i<Count; i++ )
	{
		PxContactModifyPair& Pair = Pairs[i];
		const NpShape* Shapes[2] = { (const NpShape*)Pair.shape[0]->userData, (const NpShape*)Pair.shape[1]->userData };
		if( !Shapes[0] || !Shapes[1] )
		{
			continue;
		}
		const PxReal Rest = Pair.shape[0]->getRestOffset() + Pair.shape[1]->getRestOffset();
		for( int Side=0; Side<2; Side++ )
		{
			NpActor* Actor = Shapes[Side]->Actor;
			NpActor* Other = Shapes[1 - Side]->Actor;
			if( (!Actor->Wheels.size() && !Actor->bWheelNear) || !Actor->CanMove() || Actor->HullContacts.size() >= 64 )
			{
				continue;
			}
			// Between two moving bodies the pair's dominance decides whom a contact moves: a lower group pushes a higher
			// one and is not pushed back (a hoverboard is 16 to a vehicle's 15). A body the contact does not move has no
			// row of it, and where the other yields a push is shared by the two (physcall bump: a board driven into a
			// parked car does not move it on PhysX 2.7; as an immovable wall it sent the car back through its tires).
			bool bOtherYields = false;
			if( Other->CanMove() )
			{
				const PxDominanceGroupPair Dominance = Px->getDominanceGroupPair( Actor->Px->getDominanceGroup(), Other->Px->getDominanceGroup() );
				if( Dominance.dominance0 == 0 )
				{
					continue;
				}
				bOtherYields = Dominance.dominance1 != 0;
			}
			PxReal OtherInvMass = 0.0f;
			PxMat33 OtherInvInertia( PxZero );
			PxVec3 OtherCom( 0.0f );
			if( bOtherYields )
			{
				const PxTransform OtherComPose = Other->Dyn->getGlobalPose() * Other->Dyn->getCMassLocalPose();
				const PxMat33 Turn( OtherComPose.q );
				OtherInvMass = Other->Dyn->getInvMass();
				OtherInvInertia = Turn * PxMat33::createDiagonal( Other->Dyn->getMassSpaceInvInertiaTensor() ) * Turn.getTranspose();
				OtherCom = OtherComPose.p;
			}
			const PxTransform Pose = Actor->Px->getGlobalPose();
			for( PxU32 c=0; c<Pair.contacts.size(); c++ )
			{
				NpActor::FHullContact Contact;
				const PxVec3 Point = Pair.contacts.getPoint(c);
				Contact.Local = Pose.transformInv( Point );
				Contact.ShapeLocal = Pair.transform[Side].transformInv( Point );
				// (PhysX 3.4's normal points from the second shape to the first)
				Contact.Normal = Side == 0 ? Pair.contacts.getNormal(c) : -Pair.contacts.getNormal(c);
				// (a patch: the points of one pair of shapes that share a normal)
				if( c == 0 || Contact.Normal.dot( Actor->HullContacts.back().Normal ) < 0.999f )
				{
					Actor->NumHullPatches++;
				}
				Contact.Patch = Actor->NumHullPatches;
				Contact.bAnchor = false;
				Contact.Gap = Pair.contacts.getSeparation(c) - Rest;
				Contact.OtherVel = Other->Dyn ? PxRigidBodyExt::getVelocityAtPos( *Other->Dyn, Point ) : PxVec3(0.0f);
				Contact.Point = Point;
				Contact.Response = Contact.Allowed = Contact.Gravity = Contact.Impulse = 0.0f;
				Contact.Friction = Pair.contacts.getDynamicFriction(c);
				Contact.Other = bOtherYields ? Other : 0;
				Contact.OtherInvMass = OtherInvMass;
				Contact.OtherInvInertia = OtherInvInertia;
				Contact.OtherArm = Point - OtherCom;
				Actor->HullContacts.push_back( Contact );
			}
		}
	}
	// NXCOMPAT_NANCHECK: the deep contacts of bodies with wheels, with what they touch (the first few dozen)
	static const bool bWatchContacts = getenv("NXCOMPAT_NANCHECK") != 0;
	static int NumDeepReported = 0;
	if( bWatchContacts && NumDeepReported < 60 )
	{
		for( PxU32 i=0; i<Count; i++ )
		{
			PxContactModifyPair& Pair = Pairs[i];
			const NpShape* ShapeA = (const NpShape*)Pair.shape[0]->userData;
			const NpShape* ShapeB = (const NpShape*)Pair.shape[1]->userData;
			if( !ShapeA || !ShapeB || (!ShapeA->Actor->Wheels.size() && !ShapeB->Actor->Wheels.size()) )
			{
				continue;
			}
			for( PxU32 c=0; c<Pair.contacts.size(); c++ )
			{
				if( Pair.contacts.getSeparation(c) < -1.0f && NumDeepReported < 60 )
				{
					NumDeepReported++;
					char OwnerA[256] = "?", OwnerB[256] = "?";
					if( GNxCompatDescribeBody )
					{
						if( ShapeA->Actor->userData ) GNxCompatDescribeBody( ShapeA->Actor->userData, OwnerA, sizeof(OwnerA) );
						if( ShapeB->Actor->userData ) GNxCompatDescribeBody( ShapeB->Actor->userData, OwnerB, sizeof(OwnerB) );
					}
					const PxVec3 Normal = Pair.contacts.getNormal(c), Point = Pair.contacts.getPoint(c);
					fprintf( stderr, "NxCompat deep contact: step %u, %g deep, normal %.2f %.2f %.2f at %.1f %.1f %.1f, face %u %u: [%s, shape kind %i] with [%s, shape kind %i]\n",
						(unsigned)NumSteps, -Pair.contacts.getSeparation(c), Normal.x, Normal.y, Normal.z, Point.x, Point.y, Point.z,
						(unsigned)Pair.contacts.getInternalFaceIndex0(c), (unsigned)Pair.contacts.getInternalFaceIndex1(c),
						OwnerA, (int)Pair.shape[0]->getGeometryType(), OwnerB, (int)Pair.shape[1]->getGeometryType() );
					for( int Side=0; Side<2; Side++ )
					{
						PxConvexMeshGeometry Convex;
						if( Pair.shape[Side]->getConvexMeshGeometry(Convex) && Convex.convexMesh )
						{
							const PxBounds3 Bounds = Convex.convexMesh->getLocalBounds();
							fprintf( stderr, "NxCompat deep contact:   side %i: a convex of %u vertices and %u polygons, %.1f %.1f %.1f to %.1f %.1f %.1f in its body, one of %u shapes; group %u, flags %x\n",
								Side, (unsigned)Convex.convexMesh->getNbVertices(), (unsigned)Convex.convexMesh->getNbPolygons(),
								Bounds.minimum.x, Bounds.minimum.y, Bounds.minimum.z, Bounds.maximum.x, Bounds.maximum.y, Bounds.maximum.z,
								(unsigned)Pair.actor[Side]->getNbShapes(), (unsigned)(Side ? ShapeB : ShapeA)->Group, (unsigned)(Side ? ShapeB : ShapeA)->Flags );
						}
					}
					break;
				}
			}
		}
	}
	if( !Desc.userContactModify )
	{
		return;
	}
	for( PxU32 i=0; i<Count; i++ )
	{
		PxContactModifyPair& Pair = Pairs[i];
		const NpShape* ShapeA = (const NpShape*)Pair.shape[0]->userData;
		const NpShape* ShapeB = (const NpShape*)Pair.shape[1]->userData;
		if( !ShapeA || !ShapeB )
		{
			continue;
		}
		for( PxU32 c=0; c<Pair.contacts.size(); c++ )
		{
			NxContactCallbackData Data;
			Data.minImpulse = 0.0f;
			Data.maxImpulse = Pair.contacts.getMaxImpulse(c);
			Data.error = P2N( Pair.contacts.getNormal(c) ) * Pair.contacts.getSeparation(c);
			Data.target = P2N( Pair.contacts.getTargetVelocity(c) );
			Data.localpos0 = P2N( Pair.transform[0].transformInv( Pair.contacts.getPoint(c) ) );
			Data.localpos1 = P2N( Pair.transform[1].transformInv( Pair.contacts.getPoint(c) ) );
			Data.localorientation0.id();
			Data.localorientation1.id();
			Data.staticFriction0 = Data.staticFriction1 = Pair.contacts.getStaticFriction(c);
			Data.dynamicFriction0 = Data.dynamicFriction1 = Pair.contacts.getDynamicFriction(c);
			Data.restitution = Pair.contacts.getRestitution(c);
			NxU32 Changed = 0;
			const bool bKeep = Desc.userContactModify->onContactConstraint( Changed, ShapeA, ShapeB, Pair.contacts.getInternalFaceIndex0(c), Pair.contacts.getInternalFaceIndex1(c), Data );
			if( !bKeep )
			{
				Pair.contacts.ignore(c);
				continue;
			}
			if( Changed & NX_CCC_MAXIMPULSE )
			{
				Pair.contacts.setMaxImpulse( c, Data.maxImpulse );
			}
			if( Changed & NX_CCC_TARGET )
			{
				Pair.contacts.setTargetVelocity( c, N2P(Data.target) );
			}
			if( Changed & (NX_CCC_STATICFRICTION0 | NX_CCC_STATICFRICTION1) )
			{
				Pair.contacts.setStaticFriction( c, 0.5f * (Data.staticFriction0 + Data.staticFriction1) );
			}
			if( Changed & (NX_CCC_DYNAMICFRICTION0 | NX_CCC_DYNAMICFRICTION1) )
			{
				Pair.contacts.setDynamicFriction( c, 0.5f * (Data.dynamicFriction0 + Data.dynamicFriction1) );
			}
			if( Changed & NX_CCC_RESTITUTION )
			{
				Pair.contacts.setRestitution( c, Data.restitution );
			}
		}
	}
}

void NpScene::onConstraintBreak( PxConstraintInfo* Constraints, PxU32 Count )
{
	for( PxU32 i=0; i<Count; i++ )
	{
		if( Constraints[i].type != PxConstraintExtIDs::eJOINT || !Constraints[i].externalReference )
		{
			continue;
		}
		PxJoint* Joint = (PxJoint*)Constraints[i].externalReference;
		NpJoint* Np = (NpJoint*)Joint->userData;
		if( Np && !Np->bBroken )
		{
			NumJointsBroken++;
			Np->bBroken = true;
			if( Desc.userNotify )
			{
				PxReal Force = 0.0f, Torque = 0.0f;
				Joint->getBreakForce( Force, Torque );
				Desc.userNotify->onJointBreak( Force, *Np );
			}
		}
	}
}

/*-----------------------------------------------------------------------------
	Construction.
-----------------------------------------------------------------------------*/

NpScene::NpScene( const NxSceneDesc& InDesc )
:	Px(0), Dispatcher(0), Desc(InDesc)
,	FilterOp0(NX_FILTEROP_AND), FilterOp1(NX_FILTEROP_AND), FilterOp2(NX_FILTEROP_AND), bFilterBool(false)
,	MaxTimestep(InDesc.maxTimestep), MaxIter(InDesc.maxIter), TimeStepMethod(InDesc.timeStepMethod)
,	TimeAccumulator(0.0f), PendingTime(0.0f), bSimulating(false), LastSubSteps(0), StepDt(InDesc.maxTimestep)
,	NumActorsMade(0), NumJointsMade(0), NumContactReports(0), NumJointsBroken(0), NumSteps(0), bNanFound(false)
{
	userData = InDesc.userData;
	for( int i=0; i<32; i++ )
	{
		for( int j=0; j<32; j++ )
		{
			ActorGroupPairFlags[i][j] = 0;
			GroupCollision[i][j] = true;
		}
	}
	if( !GNp.Physics )
	{
		return;
	}
	PxSceneDesc PxDesc( GNp.Physics->getTolerancesScale() );
	PxDesc.gravity = N2P( InDesc.gravity );
	// no threads of PhysX's own: a step runs on the thread that asks for it (there may be no other: a web page)
	Dispatcher = PxDefaultCpuDispatcherCreate(0);
	PxDesc.cpuDispatcher = Dispatcher;
	PxDesc.filterShader = NpFilterShader;
	PxDesc.filterCallback = this;
	PxDesc.simulationEventCallback = this;
	PxDesc.contactModifyCallback = this;
	// a body slower than this does not bounce (PhysX 2's parameter is the negative of the speed)
	// (shapes rest inside each other by their skin widths, NpShape::ApplySkin: a contact that far further out
	// still rubs, as one within PhysX 3.4's own threshold does without skins)
	PxDesc.frictionOffsetThreshold += 2.0f * PxMax( GNp.Params[NX_SKIN_WIDTH], 0.0f );
	// PhysX 2.7 makes contacts as PhysX 3.4's older generator does, not as its newer one (PCM): a hull that strikes
	// a wall at a shallow angle comes away with twice the spin. NXCOMPAT_PCM=1 keeps the newer one, to compare.
	if( !getenv("NXCOMPAT_PCM") )
	{
		PxDesc.flags &= ~PxSceneFlag::eENABLE_PCM;
	}
	if( GNp.Params[NX_BOUNCE_THRESHOLD] != 0.0f )
	{
		PxDesc.bounceThresholdVelocity = ::fabsf( GNp.Params[NX_BOUNCE_THRESHOLD] );
	}
	Px = GNp.Physics->createScene(PxDesc);
	if( !Px )
	{
		return;
	}
	// material 0 is the scene's default
	Materials.push_back( new NpMaterial( this, 0 ) );
}

NpScene::~NpScene()
{
	char Text[200];
	snprintf( Text, sizeof(Text), "scene released after %u steps: %u actors and %u joints made, %u joints broken, %u contact reports", NumSteps, NumActorsMade, NumJointsMade, NumJointsBroken, NumContactReports );
	NpReport( NXE_DB_INFO, Text, __FILE__, __LINE__ );
	for( size_t i=0; i<Queries.size(); i++ )
	{
		delete Queries[i];
	}
	while( !Joints.empty() )
	{
		releaseJoint( *Joints.back() );
	}
	while( !Effectors.empty() )
	{
		releaseEffector( *Effectors.back() );
	}
	while( !Actors.empty() )
	{
		releaseActor( *Actors.back() );
	}
	for( size_t i=0; i<Materials.size(); i++ )
	{
		if( Materials[i] )
		{
			if( Materials[i]->Px )
			{
				Materials[i]->Px->release();
			}
			delete Materials[i];
		}
	}
	if( Px )
	{
		Px->release();
	}
	if( Dispatcher )
	{
		Dispatcher->release();
	}
}

bool NxScene::saveToDesc( NxSceneDesc& OutDesc ) const
{
	OutDesc = Np(this)->Desc;
	return true;
}

NxU32 NxScene::getFlags() const						{ return Np(this)->Desc.flags; }
NxSimulationType NxScene::getSimType() const		{ return NX_SIMULATION_SW; }

void NxScene::setGravity( const NxVec3& Gravity )
{
	NpScene* S = Np(this);
	S->Desc.gravity = Gravity;
	S->Px->setGravity( N2P(Gravity) );
}

void NxScene::getGravity( NxVec3& Gravity )			{ Gravity = Np(this)->Desc.gravity; }

NxCompartment* NxScene::createCompartment( const NxCompartmentDesc& InDesc )
{
	return &Np(this)->Compartments[InDesc.type & 3];
}

NxU32 NxScene::getNbCompartments() const			{ return 0; }

void NxScene::setUserContactReport( NxUserContactReport* Report )	{ Np(this)->Desc.userContactReport = Report; }
NxUserContactReport* NxScene::getUserContactReport() const			{ return Np(this)->Desc.userContactReport; }
void NxScene::setUserNotify( NxUserNotify* Notify )					{ Np(this)->Desc.userNotify = Notify; }
NxUserNotify* NxScene::getUserNotify() const						{ return Np(this)->Desc.userNotify; }
void NxScene::setUserContactModify( NxUserContactModify* Modify )	{ Np(this)->Desc.userContactModify = Modify; }
NxUserContactModify* NxScene::getUserContactModify() const			{ return Np(this)->Desc.userContactModify; }

/*-----------------------------------------------------------------------------
	Pair flags and the filter equation.
-----------------------------------------------------------------------------*/

void NxScene::setActorPairFlags( NxActor& ActorA, NxActor& ActorB, NxU32 Flags )
{
	NpScene* S = Np(this);
	NpActor* A = Np(&ActorA);
	NpActor* B = Np(&ActorB);
	const std::pair<NpActor*,NpActor*> Key = A < B ? std::make_pair(A,B) : std::make_pair(B,A);
	if( Flags )
	{
		S->ActorPairFlags[Key] = Flags;
	}
	else
	{
		S->ActorPairFlags.erase(Key);
	}
	A->ResetFiltering();
	B->ResetFiltering();
}

NxU32 NxScene::getActorPairFlags( NxActor& ActorA, NxActor& ActorB ) const
{
	const NpScene* S = Np(this);
	NpActor* A = Np(&ActorA);
	NpActor* B = Np(&ActorB);
	const std::pair<NpActor*,NpActor*> Key = A < B ? std::make_pair(A,B) : std::make_pair(B,A);
	std::map<std::pair<NpActor*,NpActor*>,NxU32>::const_iterator It = S->ActorPairFlags.find(Key);
	return It != S->ActorPairFlags.end() ? It->second : 0;
}

void NxScene::setShapePairFlags( NxShape& ShapeA, NxShape& ShapeB, NxU32 Flags )
{
	// (pairs of shapes are not kept apart from their actors' pair)
	setActorPairFlags( ShapeA.getActor(), ShapeB.getActor(), Flags );
}

NxU32 NxScene::getShapePairFlags( NxShape& ShapeA, NxShape& ShapeB ) const
{
	return getActorPairFlags( ShapeA.getActor(), ShapeB.getActor() );
}

void NxScene::setGroupCollisionFlag( NxCollisionGroup Group1, NxCollisionGroup Group2, bool bEnable )
{
	NpScene* S = Np(this);
	S->GroupCollision[Group1 & 31][Group2 & 31] = bEnable;
	S->GroupCollision[Group2 & 31][Group1 & 31] = bEnable;
}

bool NxScene::getGroupCollisionFlag( NxCollisionGroup Group1, NxCollisionGroup Group2 ) const
{
	return Np(this)->GroupCollision[Group1 & 31][Group2 & 31];
}

void NxScene::setActorGroupPairFlags( NxActorGroup Group1, NxActorGroup Group2, NxU32 Flags )
{
	NpScene* S = Np(this);
	S->ActorGroupPairFlags[Group1 & 31][Group2 & 31] = Flags;
	S->ActorGroupPairFlags[Group2 & 31][Group1 & 31] = Flags;
}

NxU32 NxScene::getActorGroupPairFlags( NxActorGroup Group1, NxActorGroup Group2 ) const
{
	return Np(this)->ActorGroupPairFlags[Group1 & 31][Group2 & 31];
}

void NxScene::setDominanceGroupPair( NxDominanceGroup Group1, NxDominanceGroup Group2, NxReal Dominance0, NxReal Dominance1 )
{
	Np(this)->Px->setDominanceGroupPair( (PxDominanceGroup)Group1, (PxDominanceGroup)Group2, PxDominanceGroupPair( (PxU8)Dominance0, (PxU8)Dominance1 ) );
}

void NxScene::setFilterOps( NxFilterOp Op0, NxFilterOp Op1, NxFilterOp Op2 )
{
	NpScene* S = Np(this);
	S->FilterOp0 = Op0;
	S->FilterOp1 = Op1;
	S->FilterOp2 = Op2;
}

void NxScene::setFilterBool( bool bFlag )						{ Np(this)->bFilterBool = bFlag; }
void NxScene::setFilterConstant0( const NxGroupsMask& Mask )	{ Np(this)->FilterK0 = Mask; }
void NxScene::setFilterConstant1( const NxGroupsMask& Mask )	{ Np(this)->FilterK1 = Mask; }

/*-----------------------------------------------------------------------------
	Materials.
-----------------------------------------------------------------------------*/

NpMaterial::NpMaterial( NpScene* InScene, NxMaterialIndex InIndex )
:	Px(0), Scene(InScene), Index(InIndex)
{
	Px = GNp.Physics->createMaterial( 0.0f, 0.0f, 0.0f );
	Apply();
}

static PxCombineMode::Enum CombineMode( NxCombineMode Mode )
{
	switch( Mode )
	{
		case NX_CM_MIN:			return PxCombineMode::eMIN;
		case NX_CM_MULTIPLY:	return PxCombineMode::eMULTIPLY;
		case NX_CM_MAX:			return PxCombineMode::eMAX;
		default:				return PxCombineMode::eAVERAGE;
	}
}

void NpMaterial::Apply()
{
	if( !Px )
	{
		return;
	}
	Px->setStaticFriction( Desc.staticFriction > 0.0f ? Desc.staticFriction : 0.0f );
	Px->setDynamicFriction( Desc.dynamicFriction > 0.0f ? Desc.dynamicFriction : 0.0f );
	Px->setRestitution( Desc.restitution < 0.0f ? 0.0f : (Desc.restitution > 1.0f ? 1.0f : Desc.restitution) );
	Px->setFrictionCombineMode( CombineMode( Desc.frictionCombineMode ) );
	Px->setRestitutionCombineMode( CombineMode( Desc.restitutionCombineMode ) );
	Px->setFlag( PxMaterialFlag::eDISABLE_FRICTION, (Desc.flags & NX_MF_DISABLE_FRICTION) != 0 );
	Px->setFlag( PxMaterialFlag::eDISABLE_STRONG_FRICTION, (Desc.flags & NX_MF_DISABLE_STRONG_FRICTION) != 0 );
}

NxMaterial* NxScene::createMaterial( const NxMaterialDesc& InDesc )
{
	NpScene* S = Np(this);
	NpMaterial* Material = new NpMaterial( S, (NxMaterialIndex)S->Materials.size() );
	Material->Desc = InDesc;
	Material->Apply();
	S->Materials.push_back(Material);
	return Material;
}

void NxScene::releaseMaterial( NxMaterial& Material )
{
	// (the index stays taken: shapes may still name it)
}

NxU32 NxScene::getNbMaterials() const				{ return (NxU32)Np(this)->Materials.size(); }
NxMaterialIndex NxScene::getHighestMaterialIndex() const	{ return (NxMaterialIndex)(Np(this)->Materials.size() - 1); }

NxMaterial* NxScene::getMaterialFromIndex( NxMaterialIndex Index )
{
	NpScene* S = Np(this);
	return Index < S->Materials.size() ? S->Materials[Index] : 0;
}

PxMaterial* NpScene::PxMaterialOf( NxMaterialIndex Index )
{
	return (Index < Materials.size() && Materials[Index]) ? Materials[Index]->Px : Materials[0]->Px;
}

NxMaterialIndex NxMaterial::getMaterialIndex()		{ return Np(this)->Index; }
NxScene& NxMaterial::getScene() const				{ return *Np(this)->Scene; }
void NxMaterial::loadFromDesc( const NxMaterialDesc& InDesc )	{ Np(this)->Desc = InDesc; Np(this)->Apply(); }
void NxMaterial::saveToDesc( NxMaterialDesc& OutDesc ) const	{ OutDesc = Np(this)->Desc; }
void NxMaterial::setDynamicFriction( NxReal v )		{ Np(this)->Desc.dynamicFriction = v; Np(this)->Apply(); }
NxReal NxMaterial::getDynamicFriction() const		{ return Np(this)->Desc.dynamicFriction; }
void NxMaterial::setStaticFriction( NxReal v )		{ Np(this)->Desc.staticFriction = v; Np(this)->Apply(); }
NxReal NxMaterial::getStaticFriction() const		{ return Np(this)->Desc.staticFriction; }
void NxMaterial::setRestitution( NxReal v )			{ Np(this)->Desc.restitution = v; Np(this)->Apply(); }
NxReal NxMaterial::getRestitution() const			{ return Np(this)->Desc.restitution; }
void NxMaterial::setDynamicFrictionV( NxReal v )	{ Np(this)->Desc.dynamicFrictionV = v; }
void NxMaterial::setStaticFrictionV( NxReal v )		{ Np(this)->Desc.staticFrictionV = v; }
void NxMaterial::setDirOfAnisotropy( const NxVec3& v )	{ Np(this)->Desc.dirOfAnisotropy = v; }
void NxMaterial::setFlags( NxU32 Flags )			{ Np(this)->Desc.flags = Flags; Np(this)->Apply(); }
NxU32 NxMaterial::getFlags() const					{ return Np(this)->Desc.flags; }
void NxMaterial::setFrictionCombineMode( NxCombineMode Mode )		{ Np(this)->Desc.frictionCombineMode = Mode; Np(this)->Apply(); }
void NxMaterial::setRestitutionCombineMode( NxCombineMode Mode )	{ Np(this)->Desc.restitutionCombineMode = Mode; Np(this)->Apply(); }

/*-----------------------------------------------------------------------------
	Lists, statistics.
-----------------------------------------------------------------------------*/

NxU32 NxScene::getNbActors() const					{ return (NxU32)Np(this)->Actors.size(); }
NxActor** NxScene::getActors()						{ NpScene* S = Np(this); return S->Actors.empty() ? 0 : &S->Actors[0]; }
NxU32 NxScene::getNbJoints() const					{ return (NxU32)Np(this)->Joints.size(); }

NxU32 NxScene::getNbStaticShapes() const
{
	const NpScene* S = Np(this);
	NxU32 Count = 0;
	for( size_t i=0; i<S->Actors.size(); i++ )
	{
		if( !S->Actors[i]->isDynamic() )
		{
			Count += S->Actors[i]->getNbShapes();
		}
	}
	return Count;
}

NxU32 NxScene::getNbDynamicShapes() const
{
	const NpScene* S = Np(this);
	NxU32 Count = 0;
	for( size_t i=0; i<S->Actors.size(); i++ )
	{
		if( S->Actors[i]->isDynamic() )
		{
			Count += S->Actors[i]->getNbShapes();
		}
	}
	return Count;
}

const NxDebugRenderable* NxScene::getDebugRenderable()
{
	static NxDebugRenderable Empty;
	return &Empty;
}

void NxScene::getStats( NxSceneStats& Stats ) const
{
	const NpScene* S = Np(this);
	Stats = NxSceneStats();
	Stats.numActors = (NxU32)S->Actors.size();
	Stats.numJoints = (NxU32)S->Joints.size();
	if( S->Px )
	{
		PxSimulationStatistics PxStats;
		S->Px->getSimulationStatistics(PxStats);
		Stats.numDynamicActors = PxStats.nbDynamicBodies;
		Stats.numDynamicActorsInAwakeGroups = PxStats.nbActiveDynamicBodies;
		Stats.numAxisConstraints = PxStats.nbAxisSolverConstraints;
		Stats.numSolverBodies = PxStats.nbActiveDynamicBodies;
	}
}

const NxSceneStats2* NxScene::getStats2() const
{
	static NxSceneStats2 Empty = { 0, 0 };
	return &Empty;
}

const NxProfileData* NxScene::readProfileData( bool bClearData )
{
	static NxProfileData Empty = { 0, 0 };
	return &Empty;
}

/*-----------------------------------------------------------------------------
	Stepping. simulate() says how much time to advance; the steps run in fetchResults(), on its caller's thread,
	in steps of the timing's fixed length as PhysX 2 took them. Forces given for the frame act in every step.
-----------------------------------------------------------------------------*/

void NxScene::setTiming( NxReal InMaxTimestep, NxU32 InMaxIter, NxTimeStepMethod Method )
{
	NpScene* S = Np(this);
	S->MaxTimestep = InMaxTimestep;
	S->MaxIter = InMaxIter;
	S->TimeStepMethod = Method;
}

void NxScene::getTiming( NxReal& OutMaxTimestep, NxU32& OutMaxIter, NxTimeStepMethod& Method, NxU32* NumSubSteps ) const
{
	const NpScene* S = Np(this);
	OutMaxTimestep = S->MaxTimestep;
	OutMaxIter = S->MaxIter;
	Method = S->TimeStepMethod;
	if( NumSubSteps )
	{
		*NumSubSteps = S->LastSubSteps;
	}
}

void NxScene::simulate( NxReal ElapsedTime )
{
	NpScene* S = Np(this);
	S->PendingTime += ElapsedTime;
	S->bSimulating = true;
}

bool NxScene::checkResults( NxSimulationStatus Status, bool bBlock )
{
	return true;
}

bool NxScene::isWritable()
{
	return true;
}

void NxScene::flushStream()
{
}

void NxScene::flushCaches()
{
	Np(this)->Px->flushSimulation();
}

void (*GNxCompatDescribeBody)( void* UserData, char* Out, int OutSize ) = 0;

static bool NpFinite( const PxVec3& V )
{
	return PxIsFinite(V.x) && PxIsFinite(V.y) && PxIsFinite(V.z);
}

/** NXCOMPAT_NANCHECK: what a wheeled body was after the last parts of the steps, to see where a runaway began. */
struct NpTrail
{
	enum { NUM = 96 };
	struct FEntry { const char* Stage; PxU32 Step; PxVec3 Pos, Lin, Ang, Force, Wheel; };
	FEntry Entries[NUM];
	PxU32 Count;
	NpTrail() : Count(0) {}
};
static std::map<NpActor*,NpTrail> GNpTrails;

void NpScene::SleepWanted()
{
	for( size_t i=0; i<Actors.size(); i++ )
	{
		NpActor* Actor = Np(Actors[i]);
		if( Actor->bSleepWanted )
		{
			Actor->bSleepWanted = false;
			if( Actor->CanMove() && Actor->Px->getScene() )
			{
				Actor->Dyn->putToSleep();
				Actor->FrameForce = Actor->FrameTorque = Actor->FrameAccel = Actor->FrameAngAccel = PxVec3(0.0f);
			}
		}
	}
}

void NpScene::SleepDamp( NxReal Dt )
{
	// PhysX 2.7 damps a body whose wake counter has run below half of its 0.4 s by (counter / 0.2)^(damping * dt)
	// each step, the counter taken as no less than 0.01 (physcall's sleepdamp cases); a body whose energy reset the
	// counter in the step is not damped, its counter being above 0.2 then
	for( size_t i=0; i<Actors.size(); i++ )
	{
		NpActor* Actor = Np(Actors[i]);
		if( Actor->SleepDamping <= 0.0f || !Actor->CanMove() || Actor->Dyn->isSleeping() )
		{
			continue;
		}
		const PxReal Counter = Actor->Dyn->getWakeCounter();
		if( Counter < 0.2f )
		{
			const PxReal Scale = PxPow( PxMax( Counter, 0.01f ) / 0.2f, Actor->SleepDamping * Dt );
			Actor->Dyn->setLinearVelocity( Actor->Dyn->getLinearVelocity() * Scale, false );
			Actor->Dyn->setAngularVelocity( Actor->Dyn->getAngularVelocity() * Scale, false );
		}
	}
}

void NpScene::CheckFinite( const char* Stage )
{
	// NXCOMPAT_NANCHECK=<speed>: also a body faster than that (in the scene's units a second; 0 or nothing: 600)
	static const char* Setting = getenv("NXCOMPAT_NANCHECK");
	if( !Setting )
	{
		return;
	}
	// (each body once, and no more than a dozen bodies)
	static std::map<NpActor*,bool> Reported;
	if( Reported.size() >= 12 )
	{
		return;
	}
	static const float MaxSpeed = atof(Setting) > 0.0 ? (float)atof(Setting) : 600.0f;
	for( size_t i=0; i<Actors.size(); i++ )
	{
		NpActor* Actor = Np(Actors[i]);
		if( !Actor->Dyn )
		{
			continue;
		}
		const PxTransform Pose = Actor->Px->getGlobalPose();
		const PxVec3 Lin = Actor->Dyn->getLinearVelocity(), Ang = Actor->Dyn->getAngularVelocity();
		if( Actor->Wheels.size() )
		{
			NpTrail& Trail = GNpTrails[Actor];
			NpTrail::FEntry& Entry = Trail.Entries[Trail.Count++ % NpTrail::NUM];
			Entry.Stage = Stage;
			Entry.Step = NumSteps;
			Entry.Pos = Pose.p;
			Entry.Lin = Lin;
			Entry.Ang = Ang;
			Entry.Force = Actor->FrameForce;
			Entry.Wheel = Actor->WheelLinVel;
		}
		const char* What =
			!NpFinite(Pose.p) ? "its place" :
			!(PxIsFinite(Pose.q.x) && PxIsFinite(Pose.q.y) && PxIsFinite(Pose.q.z) && PxIsFinite(Pose.q.w)) ? "its rotation" :
			!NpFinite(Lin) ? "its velocity" :
			!NpFinite(Ang) ? "its angular velocity" :
			!NpFinite(Actor->FrameForce) ? "the frame's force" :
			!NpFinite(Actor->FrameTorque) ? "the frame's torque" :
			!NpFinite(Actor->FrameAccel) ? "the frame's acceleration" :
			!NpFinite(Actor->FrameAngAccel) ? "the frame's angular acceleration" :
			!NpFinite(Actor->WheelLinVel) || !NpFinite(Actor->WheelAngVel) ? "its wheels' push" :
			(Actor->bHasKinTarget && !NpFinite(Actor->KinTarget.p)) ? "its kinematic target" :
			(!Actor->IsKinematic() && Lin.magnitude() > MaxSpeed) ? "its speed (over the limit asked for)" : 0;
		if( What && Reported.find(Actor) == Reported.end() )
		{
			Reported[Actor] = true;
			bNanFound = true;
			char Owner[256] = "?";
			if( GNxCompatDescribeBody && Actor->userData )
			{
				GNxCompatDescribeBody( Actor->userData, Owner, sizeof(Owner) );
			}
			char Text[900];
			snprintf( Text, sizeof(Text), "not finite: %s of %s (%s, mass %g, %u wheels, flags %x) %s, step %u (dt %g): place %g %g %g, velocity %g %g %g, angular %g %g %g, force %g %g %g, accel %g %g %g",
				What, Owner, Actor->IsKinematic() ? "kinematic" : "dynamic", Actor->Dyn->getMass(), (unsigned)Actor->Wheels.size(), (unsigned)Actor->BodyFlags,
				Stage, (unsigned)NumSteps, StepDt, Pose.p.x, Pose.p.y, Pose.p.z, Lin.x, Lin.y, Lin.z, Ang.x, Ang.y, Ang.z,
				Actor->FrameForce.x, Actor->FrameForce.y, Actor->FrameForce.z, Actor->FrameAccel.x, Actor->FrameAccel.y, Actor->FrameAccel.z );
			fprintf( stderr, "NxCompat: %s\n", Text );
			NP_WARN( Text );
			std::map<NpActor*,NpTrail>::iterator Found = GNpTrails.find(Actor);
			if( Found != GNpTrails.end() )
			{
				const NpTrail& Trail = Found->second;
				const PxU32 First = Trail.Count > NpTrail::NUM ? Trail.Count - NpTrail::NUM : 0;
				for( PxU32 Index=First; Index<Trail.Count; Index++ )
				{
					const NpTrail::FEntry& E = Trail.Entries[Index % NpTrail::NUM];
					fprintf( stderr, "NxCompat trail: step %u %-28s place %.2f %.2f %.2f  vel %.3f %.3f %.3f  ang %.3f %.3f %.3f  force %.1f %.1f %.1f  wheels %.3f %.3f %.3f\n",
						(unsigned)E.Step, E.Stage, E.Pos.x, E.Pos.y, E.Pos.z, E.Lin.x, E.Lin.y, E.Lin.z, E.Ang.x, E.Ang.y, E.Ang.z,
						E.Force.x, E.Force.y, E.Force.z, E.Wheel.x, E.Wheel.y, E.Wheel.z );
				}
			}
		}
	}
}

static bool NpTouchBefore( const std::pair<NpActor*,NpActor*>& A, const std::pair<NpActor*,NpActor*>& B )
{
	return A.first->Serial != B.first->Serial ? A.first->Serial < B.first->Serial : A.second->Serial < B.second->Serial;
}

/** A body that stops touching another is given a full time to sleep, or woken with it. */
static void NpWakeForLostTouch( NpActor* Actor )
{
	if( Actor->CanMove() && ( Actor->Dyn->isSleeping() || Actor->Dyn->getWakeCounter() < 0.4f ) )
	{
		Actor->Dyn->setWakeCounter( 0.4f );
	}
}

void NpScene::WakeOnLostTouch()
{
	std::sort( TouchNow.begin(), TouchNow.end(), NpTouchBefore );
	TouchNow.erase( std::unique( TouchNow.begin(), TouchNow.end() ), TouchNow.end() );
	for( size_t i=0; i<TouchBefore.size(); i++ )
	{
		if( std::binary_search( TouchNow.begin(), TouchNow.end(), TouchBefore[i], NpTouchBefore ) )
		{
			continue;
		}
		// (two bodies that fell asleep have no contacts made: their pair is not lost)
		NpActor* A = TouchBefore[i].first;
		NpActor* B = TouchBefore[i].second;
		const bool bAwake = (A->CanMove() && !A->Dyn->isSleeping()) || (B->CanMove() && !B->Dyn->isSleeping());
		if( bAwake )
		{
			NpWakeForLostTouch( A );
			NpWakeForLostTouch( B );
		}
	}
	TouchBefore.swap( TouchNow );
	TouchNow.clear();
}

void NpScene::StepOnce( NxReal Dt, NxReal FrameFraction )
{
	const double StepStart = NpNow();
	double Mark = StepStart;
	StepDt = Dt;
	CheckFinite( "as the application left it" );
	// kinematic actors move towards where they are to be at the end of the frame
	for( size_t i=0; i<KinActors.size(); i++ )
	{
		NpActor* Actor = KinActors[i];
		if( Actor->bHasKinTarget && Actor->IsKinematic() )
		{
			const PxTransform Now = Actor->Px->getGlobalPose();
			PxTransform Target;
			if( FrameFraction >= 1.0f )
			{
				Target = Actor->KinTarget;
			}
			else
			{
				Target.p = Now.p + (Actor->KinTarget.p - Now.p) * FrameFraction;
				NxQuat q;
				q.slerp( FrameFraction, P2N(Now.q), P2N(Actor->KinTarget.q) );
				q.normalize();
				Target.q = N2P(q);
			}
			Actor->Dyn->setKinematicTarget(Target);
		}
	}
	for( size_t i=0; i<ForceActors.size(); i++ )
	{
		// (a body that fell asleep in an earlier step of the frame takes none of the frame's forces in the steps
		// left: PhysX 2.7 steps no sleeping body, and PhysX 3.4 would wake it for any force given)
		NpActor* Actor = ForceActors[i];
		if( Actor->CanMove() && !Actor->Dyn->isSleeping() )
		{
			if( !Actor->FrameForce.isZero() )
			{
				Actor->Dyn->addForce( Actor->FrameForce, PxForceMode::eFORCE, false );
			}
			if( !Actor->FrameTorque.isZero() )
			{
				Actor->Dyn->addTorque( Actor->FrameTorque, PxForceMode::eFORCE, false );
			}
			if( !Actor->FrameAccel.isZero() )
			{
				Actor->Dyn->addForce( Actor->FrameAccel, PxForceMode::eACCELERATION, false );
			}
			if( !Actor->FrameAngAccel.isZero() )
			{
				Actor->Dyn->addTorque( Actor->FrameAngAccel, PxForceMode::eACCELERATION, false );
			}
		}
	}
	for( size_t i=0; i<Effectors.size(); i++ )
	{
		Effectors[i]->Step();
	}
	CheckFinite( "after the spring effectors" );
	Mark = NpNow();
	for( size_t i=0; i<Joints.size(); i++ )
	{
		Joints[i]->Step(Dt);
	}
	CheckFinite( "after the joints' step" );
	if( GNpTimingOn ) { const double Now = NpNow(); GNpTiming.Joints += Now - Mark; Mark = Now; }
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Actor->WheelLinVel = Wheels[i]->Actor->WheelAngVel = PxVec3(0.0f);
	}
	// (the bodies wheels' rows moved or that were near wheels in the last step: the wheels' steps below name this step's)
	std::vector<NpActor*> LastNear;
	LastNear.swap( WheelNear );
	for( size_t i=0; i<LastNear.size(); i++ )
	{
		LastNear[i]->bWheelNear = false;
	}
	// The wheels: the rows of every suspension, stop and tire first, then the solver's passes over all of them in
	// turn (a wheel's push changes what the next wheel of the same body sees; the tires get one pass more).
	PxU32 WheelPasses = 0;
	bool bTires = false;
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Step(Dt);
		if( Wheels[i]->bRow && Wheels[i]->RowPasses > WheelPasses )
		{
			WheelPasses = Wheels[i]->RowPasses;
		}
		bTires = bTires || Wheels[i]->bTire;
	}
	// (the bodies that have wheels, each once, with what their hulls touched in the last step)
	WheelActors.clear();
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		NpActor* Actor = Wheels[i]->Actor;
		if( std::find( WheelActors.begin(), WheelActors.end(), Actor ) == WheelActors.end() )
		{
			WheelActors.push_back( Actor );
			NpHullRowsSetup( Actor, Dt );
			Actor->HullRubPass = 0;
		}
		// (a body's last pass: the last its tires have)
		if( Wheels[i]->bTire && Wheels[i]->TirePasses > Actor->HullRubPass + 1 )
		{
			Actor->HullRubPass = Wheels[i]->TirePasses - 1;
		}
	}
	// (and the bodies the wheels' rows move, with what they touched in the last step: a body no wheel moves any
	// more drops it; one moved rubs in the last pass)
	for( size_t i=0; i<LastNear.size(); i++ )
	{
		if( !LastNear[i]->bWheelNear && !LastNear[i]->Wheels.size() )
		{
			LastNear[i]->HullContacts.clear();
		}
	}
	for( size_t i=0; i<WheelNear.size(); i++ )
	{
		NpActor* Actor = WheelNear[i];
		if( std::find( WheelActors.begin(), WheelActors.end(), Actor ) == WheelActors.end() )
		{
			WheelActors.push_back( Actor );
			NpHullRowsSetup( Actor, Dt );
			Actor->HullRubPass = WheelPasses;
		}
	}
	// (what the bodies near a body with wheels touch in this step is gathered, for the rows that may move them in the next)
	for( size_t i=0; i<WheelActors.size(); i++ )
	{
		if( WheelActors[i]->Wheels.size() )
		{
			NpMarkNearWheels( WheelActors[i] );
		}
	}
	for( PxU32 Pass=0; Pass<WheelPasses+1; Pass++ )
	{
		// (PhysX 2.7 takes the wheels last made first, and in a pass every suspension, with the stop at its end,
		// before any tire: a tire's row sees the body as the suspensions of the pass leave it, not half way)
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			Wheels[i]->SuspensionPass( Pass );
			Wheels[i]->StopPass();
		}
		// What the hull rubs with is seen in the last pass alone, and there by the tires that end a velocity
		// outright (the clamped model); the other tires have had their pass by then (physcall skid: a body whose
		// hull rubs pulls away as on PhysX 2.7 with clamped tires, and one on soft tires is held as there).
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			if( Pass != Wheels[i]->Actor->HullRubPass || !Wheels[i]->bTireClamped )
			{
				Wheels[i]->TirePass( Pass, false );
			}
		}
		for( size_t i=0; i<WheelActors.size(); i++ )
		{
			if( Pass == WheelActors[i]->HullRubPass )
			{
				NpHullRowsPass( WheelActors[i], false, true );
			}
		}
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			if( Pass == Wheels[i]->Actor->HullRubPass && Wheels[i]->bTireClamped )
			{
				Wheels[i]->TirePass( Pass, false );
			}
		}
		// (what holds the hull up, after the tires in every pass)
		for( size_t i=0; i<WheelActors.size(); i++ )
		{
			NpHullRowsPass( WheelActors[i], true, false );
		}
	}
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Finish(Dt);
	}
	if( bTires )
	{
		// One more pass, as holding tires and tried only: where a tire that let go has its patch after the step.
		WheelKept.resize( Wheels.size() );
		for( size_t i=0; i<Wheels.size(); i++ )
		{
			WheelKept[i] = Wheels[i]->bTire ? Wheels[i]->TireVelocity() : PxVec3(0.0f);
		}
		for( size_t i=Wheels.size(); i-- > 0; )
		{
			Wheels[i]->TirePass( 0, true );
		}
		for( size_t i=0; i<Wheels.size(); i++ )
		{
			Wheels[i]->TireFinish( Dt, WheelKept[i] );
		}
	}
	CheckFinite( "after the wheels" );
	if( GNpTimingOn ) { const double Now = NpNow(); GNpTiming.Wheels += Now - Mark; Mark = Now; }
	NumSteps++;
	ClothsBeforeStep(Dt);
	Mark = NpNow();
	Px->simulate(Dt);
	Px->fetchResults(true);
	WakeOnLostTouch();
	if( GNpTimingOn ) { const double Now = NpNow(); GNpTiming.Solver += Now - Mark; Mark = Now; }
	ClothsAfterStep();
	SleepDamp(Dt);
	CheckFinite( "after the solver" );
	for( size_t i=0; i<Joints.size(); i++ )
	{
		Joints[i]->PostStep(Dt);
	}
	CheckFinite( "after the joints' own rows" );
	if( GNpTimingOn ) { const double Now = NpNow(); GNpTiming.Joints += Now - Mark; Mark = Now; }
	// (one pass over the wheels, the last made first as before the step: a wheel's spring, then its stop)
	for( size_t i=Wheels.size(); i-- > 0; )
	{
		Wheels[i]->PostStep(Dt);
		Wheels[i]->StopPostStep(Dt);
	}
	CheckFinite( "after the wheels' last part" );
	if( GNpTimingOn )
	{
		const double Now = NpNow();
		GNpTiming.Wheels += Now - Mark;
		GNpTiming.Step += Now - StepStart;
		static double LastReport = Now;
		if( ++GNpTiming.Steps == 600 )
		{
			const double Ms = 1000.0 / GNpTiming.Steps;
			fprintf( stderr, "NXCOMPAT timing: %u steps in %.3f s of the program's time (%.3f ms a step); in the physics a step %.3f ms: solver %.3f (of it contacts shown to the layer %.3f, %.0f pairs), wheels %.3f, joints %.3f, the rest %.3f\n",
				GNpTiming.Steps, Now - LastReport, (Now - LastReport) * Ms, GNpTiming.Step * Ms, GNpTiming.Solver * Ms, GNpTiming.Contacts * Ms, GNpTiming.Pairs / (double)GNpTiming.Steps, GNpTiming.Wheels * Ms, GNpTiming.Joints * Ms,
				(GNpTiming.Step - GNpTiming.Solver - GNpTiming.Wheels - GNpTiming.Joints) * Ms );
			GNpTiming = FNpTiming();
			LastReport = Now;
		}
	}
}

bool NxScene::fetchResults( NxSimulationStatus Status, bool bBlock, NxU32* ErrorState )
{
	NpScene* S = Np(this);
	if( ErrorState )
	{
		*ErrorState = 0;
	}
	if( !S->bSimulating )
	{
		return true;
	}
	S->bSimulating = false;
	NxU32 Steps = 0;
	NxReal Dt = S->MaxTimestep;
	if( S->TimeStepMethod == NX_TIMESTEP_VARIABLE )
	{
		Steps = S->PendingTime > 0.0f ? 1 : 0;
		Dt = S->PendingTime;
		S->PendingTime = 0.0f;
	}
	else
	{
		S->TimeAccumulator += S->PendingTime;
		S->PendingTime = 0.0f;
		if( S->MaxTimestep > 0.0f )
		{
			Steps = (NxU32)((S->TimeAccumulator + S->MaxTimestep * 0.001f) / S->MaxTimestep);
		}
		if( Steps > S->MaxIter )
		{
			// more time than the steps allowed can take: PhysX 2.7 keeps one step of the rest and drops the others
			// (physcall timing.maxiter*)
			Steps = S->MaxIter;
			S->TimeAccumulator = S->MaxTimestep;
		}
		else
		{
			S->TimeAccumulator -= Steps * S->MaxTimestep;
			if( S->TimeAccumulator < 0.0f )
			{
				S->TimeAccumulator = 0.0f;
			}
		}
	}
	S->LastSubSteps = Steps;
	if( Steps )
	{
		S->SleepWanted();
	}
	for( NxU32 i=0; i<Steps; i++ )
	{
		S->StepOnce( Dt, 1.0f / (NxReal)(Steps - i) );
	}
	if( Steps )
	{
		S->ClothsEndFrame();
		for( size_t i=0; i<S->Actors.size(); i++ )
		{
			NpActor* Actor = Np(S->Actors[i]);
			Actor->bSeenAsleep = Actor->Dyn && Actor->Dyn->isSleeping();
		}
		for( size_t i=0; i<S->ForceActors.size(); i++ )
		{
			NpActor* Actor = S->ForceActors[i];
			Actor->FrameForce = Actor->FrameTorque = Actor->FrameAccel = Actor->FrameAngAccel = PxVec3(0.0f);
			Actor->bHasFrameForces = false;
		}
		S->ForceActors.clear();
		for( size_t i=0; i<S->KinActors.size(); i++ )
		{
			S->KinActors[i]->bHasKinTarget = false;
		}
		S->KinActors.clear();
	}
	return true;
}

/*-----------------------------------------------------------------------------
	Rays.
-----------------------------------------------------------------------------*/

class FNpRayFilter : public PxQueryFilterCallback
{
public:
	const NpScene*		Scene;
	NxU32				Groups;
	const NxGroupsMask*	Mask;

	virtual PxQueryHitType::Enum preFilter( const PxFilterData& FilterData, const PxShape* Shape, const PxRigidActor* Actor, PxHitFlags& QueryFlags )
	{
		const NpShape* S = (const NpShape*)Shape->userData;
		if( !S || (S->Flags & NX_SF_DISABLE_RAYCASTING) )
		{
			return PxQueryHitType::eNONE;
		}
		if( !(Groups & (1u << (S->Group & 31))) )
		{
			return PxQueryHitType::eNONE;
		}
		if( Mask && !Scene->MasksCollide( *Mask, S->Mask ) )
		{
			return PxQueryHitType::eNONE;
		}
		return PxQueryHitType::eBLOCK;
	}
	virtual PxQueryHitType::Enum postFilter( const PxFilterData& FilterData, const PxQueryHit& Hit )
	{
		return PxQueryHitType::eBLOCK;
	}
};

static bool NpRaycast( const NpScene* S, const NxRay& WorldRay, NxShapesType ShapesType, NxU32 Groups, NxReal MaxDist, const NxGroupsMask* Mask, bool bAny, PxRaycastBuffer& Buffer )
{
	PxVec3 Dir = N2P( WorldRay.dir );
	const PxReal Length = Dir.magnitude();
	if( !S->Px || Length < 1.0e-6f || !(MaxDist > 0.0f) )
	{
		return false;
	}
	Dir *= 1.0f / Length;
	if( MaxDist > 1.0e7f )
	{
		MaxDist = 1.0e7f;
	}
	FNpRayFilter Filter;
	Filter.Scene = S;
	Filter.Groups = Groups;
	Filter.Mask = Mask;
	PxQueryFilterData FilterData;
	FilterData.flags = PxQueryFlag::ePREFILTER;
	if( ShapesType & NX_STATIC_SHAPES )
	{
		FilterData.flags |= PxQueryFlag::eSTATIC;
	}
	if( ShapesType & NX_DYNAMIC_SHAPES )
	{
		FilterData.flags |= PxQueryFlag::eDYNAMIC;
	}
	if( bAny )
	{
		FilterData.flags |= PxQueryFlag::eANY_HIT;
	}
	return S->Px->raycast( N2P(WorldRay.orig), Dir, MaxDist, Buffer, PxHitFlag::ePOSITION | PxHitFlag::eNORMAL | PxHitFlag::eDISTANCE, FilterData, &Filter ) && Buffer.hasBlock;
}

bool NxScene::raycastAnyShape( const NxRay& WorldRay, NxShapesType ShapesType, NxU32 Groups, NxReal MaxDist, const NxGroupsMask* GroupsMask, NxShape** Cache ) const
{
	PxRaycastBuffer Buffer;
	return NpRaycast( Np(this), WorldRay, ShapesType, Groups, MaxDist, GroupsMask, true, Buffer );
}

NxShape* NxScene::raycastClosestShape( const NxRay& WorldRay, NxShapesType ShapesType, NxRaycastHit& Hit, NxU32 Groups, NxReal MaxDist, NxU32 HintFlags, const NxGroupsMask* GroupsMask, NxShape** Cache ) const
{
	PxRaycastBuffer Buffer;
	if( !NpRaycast( Np(this), WorldRay, ShapesType, Groups, MaxDist, GroupsMask, false, Buffer ) )
	{
		return 0;
	}
	NpShape* Shape = (NpShape*)Buffer.block.shape->userData;
	Hit.shape = Shape;
	Hit.worldImpact = P2N( Buffer.block.position );
	Hit.worldNormal = P2N( Buffer.block.normal );
	Hit.faceID = Hit.internalFaceID = Buffer.block.faceIndex;
	Hit.distance = Buffer.block.distance;
	Hit.u = Buffer.block.u;
	Hit.v = Buffer.block.v;
	Hit.materialIndex = Shape ? Shape->Material : 0;
	Hit.flags = NX_RAYCAST_SHAPE | NX_RAYCAST_IMPACT | NX_RAYCAST_NORMAL | NX_RAYCAST_DISTANCE | NX_RAYCAST_FACE_INDEX | NX_RAYCAST_MATERIAL;
	return Shape;
}

NxSceneQuery* NxScene::createSceneQuery( const NxSceneQueryDesc& InDesc )
{
	NpScene* S = Np(this);
	NpSceneQuery* Query = new NpSceneQuery( S, InDesc );
	S->Queries.push_back(Query);
	return Query;
}

bool NxScene::releaseSceneQuery( NxSceneQuery& Query )
{
	NpScene* S = Np(this);
	NpSceneQuery* Q = static_cast<NpSceneQuery*>(&Query);
	for( size_t i=0; i<S->Queries.size(); i++ )
	{
		if( S->Queries[i] == Q )
		{
			S->Queries.erase( S->Queries.begin() + i );
			delete Q;
			return true;
		}
	}
	return false;
}

NxSceneQueryReport* NxSceneQuery::getReport()			{ return static_cast<NpSceneQuery*>(this)->Desc.report; }
NxSceneQueryExecuteMode NxSceneQuery::getExecuteMode()	{ return static_cast<NpSceneQuery*>(this)->Desc.executeMode; }

bool NxSceneQuery::raycastAnyShape( const NxRay& WorldRay, NxShapesType ShapesType, NxU32 Groups, NxReal MaxDist, const NxGroupsMask* GroupsMask, NxShape** Cache, void* UserData ) const
{
	const NpSceneQuery* Q = static_cast<const NpSceneQuery*>(this);
	NpQueuedRay Ray;
	Ray.Ray = WorldRay;
	Ray.ShapesType = ShapesType;
	Ray.Groups = Groups;
	Ray.MaxDist = MaxDist;
	Ray.bHasMask = GroupsMask != 0;
	if( GroupsMask )
	{
		Ray.Mask = *GroupsMask;
	}
	Ray.UserData = UserData;
	Q->Rays.push_back(Ray);
	return false;
}

void NxSceneQuery::execute()
{
	NpSceneQuery* Q = static_cast<NpSceneQuery*>(this);
	std::vector<NpQueuedRay> Rays;
	Rays.swap( Q->Rays );
	for( size_t i=0; i<Rays.size(); i++ )
	{
		const NpQueuedRay& Ray = Rays[i];
		PxRaycastBuffer Buffer;
		const bool bHit = NpRaycast( Q->Scene, Ray.Ray, Ray.ShapesType, Ray.Groups, Ray.MaxDist, Ray.bHasMask ? &Ray.Mask : 0, true, Buffer );
		if( Q->Desc.report && Q->Desc.report->onBooleanQuery( Ray.UserData, bHit ) == NX_SQR_ABORT_ALL_QUERIES )
		{
			break;
		}
	}
}

bool NxSceneQuery::finish( bool bBlock )
{
	return true;
}
