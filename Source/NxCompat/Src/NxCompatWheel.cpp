/*=============================================================================
	NxCompatWheel.cpp: the wheel shape. PhysX 3.4 has no such shape; this is a wheel as PhysX 2 describes it,
	stepped by the layer before every step of the scene.

	The shape's place is the top of the suspension. A ray goes down its y axis for the suspension travel plus the
	radius and the wheel takes a contact of every shape it meets, as PhysX 2.7 does (TakeContacts); where the one
	that stands hits, the suspension spring pushes the body up, and the tire gives a force along the wheel
	(its z axis turned by the steer angle about y) and one across it (x). The stop at the suspension's end, the
	spring and the tire are rows of PhysX 3.4's solver, solved in its iterations with the contacts as PhysX 2.7
	solves them (NpWheelRows; measured on the 2.7.3 library, tools/dev/physcall and its probes;
	docs/porting/analysis/physx-layer.md has the laws).
	The wheel's spin is the ground's speed plus what the motor adds and less what the brake takes in the step.
	The rows act against the body the wheel first stood on for as long as the two bodies' bounds meet (the stop
	against what the ray meets), each body moved as the pair's dominance lets it (NpWheelShape::Owner), at the
	point the ray found taken in the frame of what it met. The step after the ray last met something, its rows are
	made once more from that contact as it was.
=============================================================================*/

#include "NxCompatInternal.h"

static PxVec3 NpStepGain( NpActor* Actor, const PxVec3& Point, PxReal Dt );
NpWheelShape::NpWheelShape( NpActor* InActor, const NxWheelShapeDesc& InDesc )
:	NpShape( InActor, NX_SHAPE_WHEEL ), Desc(InDesc), Reach(0), AxleSpeed(0.0f), bContact(false), ContactShape(0), bRow(false), bLastHit(false), bLingering(false), LastShape(0), LastDistance(0.0f), LastLoad(0.0f), LastAxleSpeed(0.0f), LastTravel(0.0f), bStop(false), bStopResponds(false), StopPast(0.0f), StopImpulse(0.0f), bHitNow(false), MeetKind(0), Owner(0), bOwnerMet(false), RowShape(0), RowImpulse(0.0f), RowLoad(0.0f), bTire(false), bTireSlides(false), bTireLocked(false), bTireClamped(false), TireOffset(0.0f), TirePlaceShape(0), LastOffset(0.0f), bLastSlides(false)
{
	RowMade[0] = RowMade[1] = RowMade[2] = RowMade[3] = 0;
	userData = InDesc.userData;
	Group = InDesc.group;
	Flags = InDesc.shapeFlags;
	Mask = InDesc.groupsMask;
	Material = InDesc.materialIndex;
	Name = InDesc.name;
	LocalPose = InDesc.localPose;
	memset( &Contact, 0, sizeof(Contact) );
	RowSide = StopSide = FSide();
}

void NpWheelShape::MakeSide( FSide& Out, NpActor* Other, const PxVec3& InPoint, const PxTransform* Turn, NxReal Dt )
{
	Out.bTurned = Turn != 0;
	Out.Turn = Turn ? Turn->q : PxQuat(PxIdentity);
	Out.Point = Turn ? Turn->transform( InPoint ) : InPoint;
	const PxVec3 Point = Out.Point;
	// The two bodies' dominance decides which of them a row moves, as for a contact: a hoverboard's wheels on a
	// vehicle push the board and never the vehicle, and a wheel's body over the other's group is not held up by it
	// while it pushes the other away (physcall ride, wheelrow).
	Out.Actor = Other;
	Out.bWheelYields = true;
	bool bOtherYields = Other->CanMove();
	if( Other->Dyn )
	{
		const PxDominanceGroupPair Dominance = Actor->Scene->Px->getDominanceGroupPair( Actor->Px->getDominanceGroup(), Other->Px->getDominanceGroup() );
		Out.bWheelYields = Dominance.dominance0 != 0;
		bOtherYields = bOtherYields && Dominance.dominance1 != 0;
	}
	Out.Push = bOtherYields ? Other->Dyn : 0;
	Out.Vel = Other->Dyn ? Out.FromOther( PxRigidBodyExt::getVelocityAtPos( *Other->Dyn, Point ) ) : PxVec3(0.0f);
	// (what the step's gravity and forces add to a body the rows move, or one with wheels of its own)
	Out.Gain = (Other->CanMove() && (Out.Push || Other->Wheels.size())) ? Out.FromOther( NpStepGain( Other, Point, Dt ) ) : PxVec3(0.0f);
}

void NpWheelShape::UpdateReach()
{
	if( !Actor->Px )
	{
		return;
	}
	const PxReal Radius = PxMax( Desc.radius, 1.0e-3f ), Half = PxMax( 0.5f * Desc.suspensionTravel, 1.0e-4f );
	const PxCapsuleGeometry Geometry( Radius, Half );
	if( !Reach )
	{
		PxMaterial* Default = Actor->Scene->PxMaterialOf(0);
		Reach = PxRigidActorExt::createExclusiveShape( *Actor->Px, Geometry, &Default, 1, PxShapeFlag::eSIMULATION_SHAPE );
		if( !Reach )
		{
			return;
		}
		Reach->userData = this;
		Reach->setContactOffset( 0.001f );
		Reach->setRestOffset( 0.0f );
	}
	else
	{
		Reach->setGeometry( Geometry );
	}
	// (from the wheel's place down its suspension by the travel: a capsule's axis is x)
	Reach->setLocalPose( (N2P(LocalPose) * PxTransform( PxVec3( 0.0f, -Half, 0.0f ), CapsuleTurn() )).getNormalized() );
}

/** Whether a point lies outside a box, a hull, a sphere or a capsule, not in it nor on its face; any other shape has no inside. */
static bool NpStartsOutside( const PxShape* Shape, const PxRigidActor* Actor, const PxVec3& Point )
{
	const PxVec3 P = PxShapeExt::getGlobalPose( *Shape, *Actor ).transformInv( Point );
	switch( Shape->getGeometryType() )
	{
	case PxGeometryType::eBOX:
	{
		PxBoxGeometry Box;
		Shape->getBoxGeometry( Box );
		return PxAbs(P.x) > Box.halfExtents.x || PxAbs(P.y) > Box.halfExtents.y || PxAbs(P.z) > Box.halfExtents.z;
	}
	case PxGeometryType::eSPHERE:
	{
		PxSphereGeometry Sphere;
		Shape->getSphereGeometry( Sphere );
		return P.magnitudeSquared() > Sphere.radius * Sphere.radius;
	}
	case PxGeometryType::eCAPSULE:
	{
		PxCapsuleGeometry Capsule;
		Shape->getCapsuleGeometry( Capsule );
		const PxReal X = PxClamp( P.x, -Capsule.halfHeight, Capsule.halfHeight );
		return (P - PxVec3( X, 0.0f, 0.0f )).magnitudeSquared() > Capsule.radius * Capsule.radius;
	}
	case PxGeometryType::eCONVEXMESH:
	{
		PxConvexMeshGeometry Hull;
		Shape->getConvexMeshGeometry( Hull );
		if( !Hull.scale.isIdentity() )
		{
			return true;
		}
		for( PxU32 i=0; i<Hull.convexMesh->getNbPolygons(); i++ )
		{
			PxHullPolygon Face;
			Hull.convexMesh->getPolygonData( i, Face );
			if( Face.mPlane[0] * P.x + Face.mPlane[1] * P.y + Face.mPlane[2] * P.z + Face.mPlane[3] > 0.0f )
			{
				return true;
			}
		}
		return false;
	}
	default:
		return true;
	}
}

/** The wheel's ray: every shape the wheel's own filter settings let it stand on, never its own actor's. */
class FNpWheelRayFilter : public PxQueryFilterCallback
{
public:
	const NpWheelShape* Wheel;
	/** the wheel's top, and how far above it the ray starts */
	PxVec3 Top;
	PxReal Hair;

	virtual PxQueryHitType::Enum preFilter( const PxFilterData& FilterData, const PxShape* Shape, const PxRigidActor* Actor, PxHitFlags& QueryFlags )
	{
		const NpShape* S = (const NpShape*)Shape->userData;
		if( !S || S->Actor == Wheel->Actor || (S->Flags & (NX_SF_DISABLE_COLLISION | NX_SF_DISABLE_RAYCASTING)) )
		{
			return PxQueryHitType::eNONE;
		}
		if( (S->Actor->ActorFlags | Wheel->Actor->ActorFlags) & NX_AF_DISABLE_COLLISION )
		{
			return PxQueryHitType::eNONE;
		}
		const NpScene* Scene = Wheel->Actor->Scene;
		if( !Scene->GroupCollision[S->Group & 31][Wheel->Group & 31] || !Scene->MasksCollide( Wheel->Mask, S->Mask ) )
		{
			return PxQueryHitType::eNONE;
		}
		if( Scene->PairFlags( S->Actor, Wheel->Actor ) & NX_IGNORE_PAIR )
		{
			return PxQueryHitType::eNONE;
		}
		return PxQueryHitType::eTOUCH;
	}
	virtual PxQueryHitType::Enum postFilter( const PxFilterData& FilterData, const PxQueryHit& Hit )
	{
		// A ray that starts inside a box, a hull, a sphere or a capsule, or on its face, does not meet it on PhysX
		// 2.7 and goes on to what lies below; one that starts outside it by the least amount meets it
		// (probes/wheel-inside). PhysX 3.4 answers a ray from inside with that shape at no distance; what the ray
		// meets within two hairs of its start is taken only when the wheel's top is outside it.
		const PxReal Distance = static_cast<const PxRaycastHit&>(Hit).distance;
		if( Distance <= 0.0f || (Distance <= 2.0f * Hair && !NpStartsOutside( Hit.shape, Hit.actor, Top )) )
		{
			return PxQueryHitType::eNONE;
		}
		return PxQueryHitType::eTOUCH;
	}
};

/** The share of a holding tire's offset a pass asks back, as for every row of PhysX 2.7's solver. */
static const PxReal NpTireBias = 0.7f;

/** The least damper of a soft row in PhysX 2.7's solver: a spring and a tire without a damper have this one. */
static const PxReal NpLeastDamper = 1.0e-5f;

/**
 * What gravity and the forces given for the frame add to the body's velocity at a point in a step: the solver of
 * PhysX 2.7 sees its rows with that already in the velocities.
 */
static PxVec3 NpStepGain( NpActor* Actor, const PxVec3& Point, PxReal Dt )
{
	const bool bGravity = !(Actor->BodyFlags & NX_BF_DISABLE_GRAVITY);
	const PxVec3 Gravity = bGravity ? Actor->Scene->Px->getGravity() : PxVec3(0.0f);
	if( !Actor->bHasFrameForces )
	{
		return Gravity * Dt;
	}
	// (the frame's forces as the accelerations the step adds to gravity's: NpActor::AddFrameForce)
	const PxVec3& Acc = Actor->FrameLinAcc;
	const PxVec3 Lin = bGravity ? PxVec3( PxReal(double(Acc.x) + double(Gravity.x)), PxReal(double(Acc.y) + double(Gravity.y)),
		PxReal(double(Acc.z) + double(Gravity.z)) ) : Acc;
	return (Lin + Actor->FrameAngAcc.cross( Point - PxGetBodyMassFrame(*Actor->Dyn).p )) * Dt;
}

/**
 * What a tire function gives at a slip, as PhysX 2.7 does: up to the extremum v (t + t^2 - t^3) with t the slip
 * over the extremum's, then the smooth step down to the asymptote's value, which it keeps.
 */
static PxReal NpTireValue( const NxTireFunctionDesc& Function, PxReal Slip )
{
	Slip = ::fabsf(Slip);
	if( Slip < Function.extremumSlip )
	{
		const PxReal t = Slip / Function.extremumSlip;
		return Function.extremumValue * (t + t * t - t * t * t);
	}
	return ::fabsf( Function.hermiteEval(Slip) );
}

/** The mass a push along Dir at Point meets. */
static PxReal NpEffectiveMass( PxRigidDynamic* Body, const PxVec3& Point, const PxVec3& Dir )
{
	const PxTransform ComPose = Body->getGlobalPose() * Body->getCMassLocalPose();
	const PxVec3 r = Point - ComPose.p;
	const PxVec3 rxd = ComPose.q.rotateInv( r.cross(Dir) );
	const PxVec3 InvI = Body->getMassSpaceInvInertiaTensor();
	const PxReal Denominator = Body->getInvMass() + rxd.x * rxd.x * InvI.x + rxd.y * rxd.y * InvI.y + rxd.z * rxd.z * InvI.z;
	return Denominator > 1.0e-12f ? 1.0f / Denominator : 0.0f;
}

/** A body's bounds as PhysX 2.7's pairs of bodies have them: its shapes' bounds, a wheel's being its ray down the travel and the radius. */
static PxBounds3 NpPairBounds( NpActor* Actor )
{
	PxBounds3 Bounds = PxBounds3::empty();
	for( size_t i=0; i<Actor->Shapes.size(); i++ )
	{
		const NpShape* Shape = (const NpShape*)Actor->Shapes[i];
		if( Shape->Type == NX_SHAPE_WHEEL )
		{
			const NpWheelShape* Wheel = (const NpWheelShape*)Shape;
			PxVec3 Top, Axes[3];
			Wheel->WorldFrame( Top, Axes );
			Bounds.include( Top );
			Bounds.include( Top - Axes[1] * (Wheel->Desc.suspensionTravel + Wheel->Desc.radius) );
		}
		else if( Shape->Px )
		{
			Bounds.include( PxShapeExt::getWorldBounds( *Shape->Px, *Actor->Px, 1.0f ) );
		}
	}
	return Bounds;
}

/*-----------------------------------------------------------------------------
	A wheel's pairs and the order its contacts are taken in.

	PhysX 2.7 takes a wheel's contact with each shape its ray meets, one after another, and keeps one that is nearer
	than all before it; a contact taken on another shape than the last one taken puts the tire's patch where it
	meets (libPhysXCore 2.7.3). They come kind of shape by kind of shape (plane, box, mesh...), the kinds in the
	order their first pair with a wheel began in the scene, and within a kind in the order the wheel's pairs with
	the shapes began, a pair beginning when the two bounds first meet; pairs that begin together come those with a
	static shape first, then wheel by wheel, then in the order the shapes were made (disasm probes dground, dgroup).
-----------------------------------------------------------------------------*/

/** A point as the patch's place on a shape: in the world on a static one, in its body's mass frame on another, turned
	back from the world in extended precision and rounded once (libPhysXCore 2.7.3, the wheel's pass). */
static inline PxVec3 NpPatchPlace( const NpShape* Shape, const PxVec3& Point )
{
	if( !Shape->Actor->Dyn )
	{
		return Point;
	}
	const PxTransform F = PxGetBodyMassFrame( *Shape->Actor->Dyn );
	const double dx = double(Point.x) - F.p.x, dy = double(Point.y) - F.p.y, dz = double(Point.z) - F.p.z;
	const double x = F.q.x, y = F.q.y, z = F.q.z, w = F.q.w;
	const double a = w * w - 0.5, d = (x * dx + y * dy) + z * dz;
	return PxVec3( PxReal( 2.0 * ((dx * a - (y * dz - z * dy) * w) + x * d) ), PxReal( 2.0 * ((dy * a - (z * dx - x * dz) * w) + y * d) ),
		PxReal( 2.0 * ((dz * a - (x * dy - y * dx) * w) + z * d) ) );
}
/** A point's offset from the patch's place as PhysX 2.7 measures it: the place put back in the world from the body's
	mass frame in extended precision, its height alone rounded to a float (libPhysXCore 2.7.3 keeps the other two in
	registers), and taken from the point in extended precision. An offset of a few millionths from places a unit away
	is otherwise a few per cent off (physcall ride.over: the tire's error 0.4 % apart at its second step). */
static inline void NpPatchOffset( const NpShape* Shape, const PxVec3& Place, const PxVec3& Point, double Out[3] )
{
	if( !Shape->Actor->Dyn )
	{
		Out[0] = double(Point.x) - Place.x;
		Out[1] = double(Point.y) - Place.y;
		Out[2] = double(Point.z) - Place.z;
		return;
	}
	const PxTransform F = PxGetBodyMassFrame( *Shape->Actor->Dyn );
	const double vx = Place.x, vy = Place.y, vz = Place.z, x = F.q.x, y = F.q.y, z = F.q.z, w = F.q.w;
	const double a = w * w - 0.5, d = (x * vx + y * vy) + z * vz;
	Out[0] = double(Point.x) - (2.0 * ((vx * a + (y * vz - z * vy) * w) + x * d) + F.p.x);
	Out[1] = double(Point.y) - (2.0 * ((vy * a + (z * vx - x * vz) * w) + y * d) + F.p.y);
	Out[2] = double(Point.z) - double( PxReal( 2.0 * ((vz * a + (x * vy - y * vx) * w) + z * d) + F.p.z ) );
}

/** The most shapes a wheel's ray meets at once that are taken as contacts. */
static const PxU32 NpWheelTouches = 16;

static PxU32 NpShapeIndex( const NpShape* Shape )
{
	const std::vector<NxShape*>& Shapes = Shape->Actor->Shapes;
	for( size_t i=0; i<Shapes.size(); i++ )
	{
		if( Shapes[i] == Shape )
		{
			return (PxU32)i;
		}
	}
	return (PxU32)Shapes.size();
}

bool FWheelPairKey::operator<( const FWheelPairKey& B ) const
{
	if( Step != B.Step )
	{
		return Step < B.Step;
	}
	if( bDynamic != B.bDynamic )
	{
		return bDynamic < B.bDynamic;
	}
	if( OtherSerial != B.OtherSerial )
	{
		return OtherSerial < B.OtherSerial;
	}
	if( OtherIndex != B.OtherIndex )
	{
		return OtherIndex < B.OtherIndex;
	}
	return WheelSerial != B.WheelSerial ? WheelSerial < B.WheelSerial : WheelIndex < B.WheelIndex;
}

const FWheelPairKey* NpWheelShape::PairKey( NpShape* Shape ) const
{
	for( size_t i=0; i<Pairs.size(); i++ )
	{
		if( Pairs[i].Shape == Shape )
		{
			return &Pairs[i].Key;
		}
	}
	return 0;
}

bool NpScene::WheelKindBefore( PxU32 KindA, PxU32 KindB ) const
{
	const FWheelPairKey& A = WheelKindFirst[KindA & 15];
	const FWheelPairKey& B = WheelKindFirst[KindB & 15];
	return A.Step && (!B.Step || A < B);
}

/**
 * Pairs that begin, found by the bounds pass of the step given: each kind of shape has its place from its first pair.
 * PhysX 2.7 finds a step's pairs before it goes over its wheels; PhysX 3.4 finds them in the step, after the layer's
 * wheels, so those it found are begun at the next step with their own step's place.
 */
static void NpWheelPairsBegin( NpScene* Scene, std::vector<std::pair<NpWheelShape*,NpShape*> >& Begin, PxU32 Step )
{
	for( size_t i=0; i<Begin.size(); i++ )
	{
		NpWheelShape* Wheel = Begin[i].first;
		NpShape* Other = Begin[i].second;
		if( Wheel->PairKey( Other ) )
		{
			continue;
		}
		NpWheelShape::FPair Pair;
		Pair.Shape = Other;
		Pair.Key.Step = Step;
		Pair.Key.bDynamic = Other->Actor->Dyn != 0;
		Pair.Key.WheelSerial = Wheel->Actor->Serial;
		Pair.Key.WheelIndex = NpShapeIndex( Wheel );
		Pair.Key.OtherSerial = Other->Actor->Serial;
		Pair.Key.OtherIndex = NpShapeIndex( Other );
		Wheel->Pairs.push_back( Pair );
		FWheelPairKey& First = Scene->WheelKindFirst[Other->Type & 15];
		if( !First.Step || Pair.Key < First )
		{
			First = Pair.Key;
		}
	}
	Begin.clear();
}

void NpWheelPairFound( NpScene* Scene, PxU32 PairID, NpShape* A, NpShape* B )
{
	const std::pair<NpWheelShape*,NpShape*> Pair( static_cast<NpWheelShape*>( A->Type == NX_SHAPE_WHEEL ? A : B ), A->Type == NX_SHAPE_WHEEL ? B : A );
	Scene->WheelPairIds[PairID] = Pair;
	Scene->WheelPairsFound.push_back( Pair );
}

void NpWheelPairLost( NpScene* Scene, PxU32 PairID )
{
	std::map<PxU32,std::pair<NpWheelShape*,NpShape*> >::iterator It = Scene->WheelPairIds.find( PairID );
	if( It == Scene->WheelPairIds.end() )
	{
		return;
	}
	NpWheelShape* Wheel = It->second.first;
	NpShape* Other = It->second.second;
	Scene->WheelPairIds.erase( It );
	std::vector<std::pair<NpWheelShape*,NpShape*> >& Found = Scene->WheelPairsFound;
	for( size_t i=0; i<Found.size(); i++ )
	{
		if( Found[i].first == Wheel && Found[i].second == Other )
		{
			Found.erase( Found.begin() + i );
			break;
		}
	}
	for( size_t i=0; i<Wheel->Pairs.size(); i++ )
	{
		if( Wheel->Pairs[i].Shape == Other )
		{
			Wheel->Pairs.erase( Wheel->Pairs.begin() + i );
			break;
		}
	}
}

void NpWheelPairsForget( NpScene* Scene, NpShape* Shape )
{
	for( std::map<PxU32,std::pair<NpWheelShape*,NpShape*> >::iterator It = Scene->WheelPairIds.begin(); It != Scene->WheelPairIds.end(); )
	{
		if( It->second.first == Shape || It->second.second == Shape )
		{
			Scene->WheelPairIds.erase( It++ );
			continue;
		}
		++It;
	}
	std::vector<std::pair<NpWheelShape*,NpShape*> >& Found = Scene->WheelPairsFound;
	for( size_t i=0; i<Found.size(); )
	{
		if( Found[i].first == Shape || Found[i].second == Shape )
		{
			Found.erase( Found.begin() + i );
			continue;
		}
		i++;
	}
	for( size_t w=0; w<Scene->Wheels.size(); w++ )
	{
		std::vector<NpWheelShape::FPair>& Pairs = Scene->Wheels[w]->Pairs;
		for( size_t i=0; i<Pairs.size(); i++ )
		{
			if( Pairs[i].Shape == Shape )
			{
				Pairs.erase( Pairs.begin() + i );
				break;
			}
		}
	}
	if( Shape->Type == NX_SHAPE_WHEEL )
	{
		static_cast<NpWheelShape*>(Shape)->Pairs.clear();
	}
}

PxU32 NpWheelShape::TakeContacts( const PxRaycastHit* Touches, PxU32 NumTouches, const PxVec3& Up )
{
	struct FTake
	{
		PxU32	Index, Kind;
		const FWheelPairKey* Key;
	};
	FTake Takes[NpWheelTouches];
	PxU32 NumTakes = 0;
	// (a shape the ray meets whose pair PhysX 3.4 has not found yet: its pair begins in this step's bounds pass)
	NpScene* Scene = Actor->Scene;
	std::vector<std::pair<NpWheelShape*,NpShape*> > Begin;
	for( PxU32 i=0; i<NumTouches; i++ )
	{
		NpShape* Shape = (NpShape*)Touches[i].shape->userData;
		if( Shape && Touches[i].normal.dot(Up) > 0.0f && !PairKey( Shape ) )
		{
			Begin.push_back( std::make_pair( this, Shape ) );
		}
	}
	if( Begin.size() )
	{
		NpWheelPairsBegin( Scene, Begin, Scene->NumSteps + 1 );
	}
	for( PxU32 i=0; i<NumTouches; i++ )
	{
		NpShape* Shape = (NpShape*)Touches[i].shape->userData;
		if( Shape && Touches[i].normal.dot(Up) > 0.0f )
		{
			FTake& Take = Takes[NumTakes++];
			Take.Index = i;
			Take.Kind = Shape->Type & 15;
			Take.Key = PairKey( Shape );
		}
	}
	std::sort( Takes, Takes + NumTakes, [Scene]( const FTake& A, const FTake& B ) { return A.Kind != B.Kind ? Scene->WheelKindBefore( A.Kind, B.Kind ) : *A.Key < *B.Key; } );
	MeetKind = NumTakes ? Takes[0].Kind : 0;
	if( NumTakes )
	{
		MeetKey = *Takes[0].Key;
	}
	PxReal Best = PX_MAX_F32;
	PxU32 Taken = Takes[0].Index;
	for( PxU32 i=0; i<NumTakes; i++ )
	{
		const PxRaycastHit& Touch = Touches[Takes[i].Index];
		if( Touch.distance >= Best )
		{
			continue;
		}
		Best = Touch.distance;
		Taken = Takes[i].Index;
		NpShape* Shape = (NpShape*)Touch.shape->userData;
		if( Shape != TirePlaceShape )
		{
			TirePlaceShape = Shape;
			TirePlace = NpPatchPlace( Shape, Touch.position );
		}
	}
	return Taken;
}

/**
 * How far down from a wheel's top its ray meets a plane as the plane was given, as PhysX 2.7 keeps it: PhysX 3.4's
 * plane is a turn whose x axis is a little off the normal, and its ray met the ground y = 0 1.2e-7 higher under one
 * side of a body than under the other (physcall tire.drop: the springs' errors apart where the library's are equal).
 */
static double NpPlaneMeet( const NpShape* Plane, const PxVec3& Top, const PxVec3& Up )
{
	const PxTransform Pose = Plane->Actor->Px->getGlobalPose();
	const PxVec3 N = Pose.q.rotate( Plane->PlaneNormal );
	const double D = double(Plane->PlaneD) + ((double(N.x) * Pose.p.x + double(N.y) * Pose.p.y) + double(N.z) * Pose.p.z);
	const double Down = (double(N.x) * Up.x + double(N.y) * Up.y) + double(N.z) * Up.z;
	const double Height = ((double(N.x) * Top.x + double(N.y) * Top.y) + double(N.z) * Top.z) - D;
	return Down > 0.0 ? Height / Down : 0.0;
}

void NpWheelShape::Step( NxReal Dt )
{
	// (a sleeping body's wheel reports what it stood on when it fell asleep, as PhysX 2.7 does)
	if( !Actor->CanMove() || !Actor->Dyn->isSleeping() )
	{
		bContact = false;
		ContactShape = 0;
	}
	bRow = false;
	bTire = false;
	bTireClamped = false;
	RowImpulse = 0.0f;
	// (the tire works with the load the suspension gave in the step before, and so does the report)
	const PxReal Load = RowLoad;
	RowLoad = 0.0f;
	if( !Actor->CanMove() || Dt <= 0.0f )
	{
		return;
	}
	PxRigidDynamic* Body = Actor->Dyn;
	const NxReal InvWheelMass = Desc.inverseWheelMass > 0.0f ? Desc.inverseWheelMass : 1.0f;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;

	// What the motor and the brake change of the wheel's spin in this step. A wheel in the air keeps its spin
	// and takes them; a wheel on the ground turns with the ground (below).
	MotorGain = Desc.motorTorque * InvWheelMass * Dt;
	Braking = ::fabsf(Desc.brakeTorque) * InvWheelMass * Dt;
	if( !bSpeedOverride )
	{
		AxleSpeed += MotorGain;
		if( ::fabsf(AxleSpeed) <= Braking )
		{
			AxleSpeed = 0.0f;
		}
		else
		{
			AxleSpeed -= AxleSpeed > 0.0f ? Braking : -Braking;
		}
	}

	// (a wheel whose collision is switched off makes its rows once more from what it stood on in the step before, as
	// a wheel whose ray meets nothing does, and does nothing after: probes/wheel-disable; the game switches a parked
	// hover vehicle's wheels off as it wakes)
	const bool bOff = (Flags & NX_SF_DISABLE_COLLISION) != 0;
	// (the rows of a wheel whose ray met nothing in the step before are gone: NpWheelRowsBuild)
	bHitNow = false;
	if( !Body->isSleeping() && !bLastHit )
	{
		RowMade[0] = RowMade[1] = RowMade[2] = RowMade[3] = 0;
	}
	if( Body->isSleeping() || (bOff && !(bLastHit && LastShape)) )
	{
		if( !Body->isSleeping() )
		{
			Owner = 0;
		}
		return;
	}

	PxVec3 Top, Axes[3];
	WorldFrame( Top, Axes );
	const PxVec3 Up = Axes[1];
	const PxReal Radius = Desc.radius;
	const PxReal Travel = Desc.suspensionTravel;

	FNpWheelRayFilter Filter;
	Filter.Wheel = this;
	PxQueryFilterData FilterData;
	FilterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER | PxQueryFlag::ePOSTFILTER;
	PxRaycastHit Touches[NpWheelTouches];
	PxRaycastBuffer Buffer( Touches, NpWheelTouches );
	// (the ray starts a hair above the wheel's top, so that PhysX 3.4 meets what the top lies just above; whether
	// the top is outside it the filter decides. physcall ledge.high.soft: the body's resting height puts the wheels'
	// tops at the ledge's height to the last digit printed)
	const PxReal Hair = 0.001f;
	Filter.Top = Top;
	Filter.Hair = Hair;
	const PxU32 NumTouches = (!bOff && Actor->Scene->Px->raycast( Top + Up * Hair, -Up, Travel + Radius + Hair, Buffer, PxHitFlag::ePOSITION | PxHitFlag::eNORMAL | PxHitFlag::eDISTANCE, FilterData, &Filter )) ? Buffer.getNbTouches() : 0;
	PxU32 Nearest = 0;
	for( PxU32 i=1; i<NumTouches; i++ )
	{
		Nearest = Touches[i].distance < Touches[Nearest].distance ? i : Nearest;
	}
	// (the wheel under or inside the thing has nothing to stand on)
	if( !NumTouches || !Touches[Nearest].shape->userData || Touches[Nearest].normal.dot(Up) <= 0.0f )
	{
		const bool bLinger = bLastHit && LastShape;
		bLastHit = false;
		if( bLinger )
		{
			// The step after the ray last met something its rows are made again from that contact as it was, on
			// PhysX 2.7.3: the point and the normal where they were on the wheel's body (it has moved and turned with
			// it since), the spring's error, the tire's load, values, rim, offset and whether it slid; nothing is
			// reported (probes/wheel-edge, wheel-ball; physcall ride, steep.slope30.come)
			const PxTransform Now = Body->getGlobalPose();
			bLingering = true;
			NpActor* LastActor = LastShape->Actor;
			if( !Owner )
			{
				// (the actor the rows belonged to was released: the contact is the met actor's alone)
				Owner = LastActor;
				LastOwnerPose = LastHitPose;
				LastTurn = PxTransform(PxIdentity);
			}
			// (the other body takes its side of the contact where it was on that body: it has moved and turned with it)
			const PxTransform WheelMoved = Now * LastBodyPose.getInverse();
			const PxTransform OwnerTurn = (Owner->Px->getGlobalPose() * LastOwnerPose.getInverse()) * LastTurn * WheelMoved.getInverse();
			const PxTransform HitTurn = (LastActor->Px->getGlobalPose() * LastHitPose.getInverse()) * WheelMoved.getInverse();
			Rows( Dt, LastLoad, Now.transform( LastPoint ), Now.rotate( LastNormal ), LastDistance, LastShape, LastActor, &OwnerTurn, &HitTurn );
			bLingering = false;
			Owner = 0;
			return;
		}
		Owner = 0;
		return;
	}
	for( PxU32 i=0; i<NumTouches; i++ )
	{
		const NpShape* TouchShape = (const NpShape*)Touches[i].shape->userData;
		if( TouchShape && TouchShape->Type == NX_SHAPE_PLANE )
		{
			const double t = NpPlaneMeet( TouchShape, Top, Up );
			Touches[i].position = PxVec3( PxReal(Top.x - Up.x * t), PxReal(Top.y - Up.y * t), PxReal(Top.z - Up.z * t) );
		}
	}
	const PxRaycastHit& Hit = Touches[TakeContacts( Touches, NumTouches, Up )];
	NpShape* HitShape = (NpShape*)Hit.shape->userData;
	NpActor* HitActor = HitShape->Actor;
	PxReal HitDistance = PxMax( Hit.distance - Hair, 0.0f );
	const PxVec3 Point = Hit.position;
	if( HitShape->Type == NX_SHAPE_PLANE )
	{
		HitDistance = PxMax( PxReal( NpPlaneMeet( HitShape, Top, Up ) ), 0.0f );
	}
	// (a plane's normal is the one it was given, as PhysX 2.7 keeps it)
	PxVec3 Normal = HitShape->Type == NX_SHAPE_PLANE ? HitActor->Px->getGlobalPose().rotate( HitShape->PlaneNormal ) : Hit.normal;
	{
		const PxTransform Frame = Body->getGlobalPose();
		LastBodyPose = Frame;
		bLastHit = true;
		bHitNow = true;
		LastShape = HitShape;
		LastPoint = Frame.transformInv( Point );
		LastNormal = Frame.rotateInv( Normal );
		LastDistance = HitDistance;
		LastLoad = Load;
		LastTravel = Desc.suspensionTravel;
		LastSuspension = Desc.suspension;
	}
	// The owner (see its declaration): another actor's shape under the wheel acts as the owner's while the two
	// bodies' bounds meet, or met at the start of the step before; a step without anything under the wheel ends it.
	if( Owner && Owner != HitActor )
	{
		const bool bMeet = NpPairBounds( Actor ).intersects( NpPairBounds( Owner ) );
		if( !bMeet && !bOwnerMet )
		{
			Owner = 0;
		}
		bOwnerMet = bMeet;
	}
	if( !Owner || Owner == HitActor )
	{
		Owner = HitActor;
		bOwnerMet = true;
	}
	Rows( Dt, Load, Point, Normal, HitDistance, HitShape, HitActor, 0, 0 );
}

void NpWheelShape::Rows( NxReal Dt, PxReal Load, const PxVec3& Point, const PxVec3& Normal, PxReal Distance, NpShape* HitShape, NpActor* HitActor,
	const PxTransform* OwnerTurn, const PxTransform* HitTurn )
{
	PxRigidDynamic* Body = Actor->Dyn;
	PxVec3 Top, Axes[3];
	WorldFrame( Top, Axes );
	const PxVec3 Up = Axes[1];
	// (the steering turns the axle and the wheel's forward about its up)
	const PxReal SteerCos = ::cosf(Desc.steerAngle), SteerSin = ::sinf(Desc.steerAngle);
	const PxVec3 Across = Desc.steerAngle == 0.0f ? Axes[0] : Axes[0] * SteerCos - Axes[2] * SteerSin;
	const PxVec3 Along = Desc.steerAngle == 0.0f ? Axes[2] : Axes[0] * SteerSin + Axes[2] * SteerCos;
	const PxReal Radius = Desc.radius;
	// (a contact made once more keeps the suspension it had: a travel shortened since does not end its push)
	const PxReal Travel = bLingering ? LastTravel : Desc.suspensionTravel;
	const NxSpringDesc& Suspension = bLingering ? LastSuspension : Desc.suspension;
	// Suspension: a row of the solver as PhysX 2.7 runs it (measured on the 2.7.3 library, tools/dev/physcall).
	// The spring's error is how far the ground is inside the ray's length less the skin widths of the wheel and of
	// what it stands on, plus the target value as a length. With s = h*spring + damper (no less than 1e-5), a = h*K*s and q = 1/(1+a),
	// each solver iteration takes the row's velocity the share (1-q) of the way to 0.7 of the error per step,
	// weighted h*spring/s, and the iteration after the positions move the share (1-q) of the way to 0; the row only
	// pushes. So the force grows with the body's iteration count, and what it is at rest is the body's weight
	// whatever the numbers. It acts along the suspension when the wheel's flag asks for its axis, else along the
	// ground's normal (NpWheelRows: Px1DConstraintFlag::eNX27_SOFT).
	if( OwnerTurn )
	{
		MakeSide( RowSide, Owner, Point, OwnerTurn, Dt );
		MakeSide( StopSide, HitActor, Point, HitTurn, Dt );
		LastTurn = PxTransform(PxIdentity);
	}
	else if( HitActor == Owner )
	{
		MakeSide( RowSide, Owner, Point, 0, Dt );
		StopSide = RowSide;
		LastTurn = PxTransform(PxIdentity);
	}
	else
	{
		// (the point and the normal as the ray found them on what it met, put in the owner's frame)
		const PxTransform Turn = Owner->Px->getGlobalPose() * HitActor->Px->getGlobalPose().getInverse();
		MakeSide( RowSide, Owner, Point, &Turn, Dt );
		MakeSide( StopSide, HitActor, Point, 0, Dt );
		LastTurn = Turn;
	}
	LastOwnerPose = Owner->Px->getGlobalPose();
	LastHitPose = HitActor->Px->getGlobalPose();
	RowShape = HitShape;
	RowPoint = Point;
	RowNormal = Normal;
	RowAlong = Along;
	RowAcross = Across;
	RowDistance = Distance;
	RowDir = (Desc.wheelFlags & NX_WF_WHEEL_AXIS_CONTACT_NORMAL) ? Up : Normal;
	// (the stop pushes along the ground's normal even where the spring acts along the wheel's axis: libPhysXCore
	// 2.7.3's rows, probes/walker-slope)
	StopDir = Normal;
	const PxReal Mass = NpEffectiveMass( Body, Point, RowDir );
	const PxReal StopMass = NpEffectiveMass( Body, Point, StopDir );
	RowResponse = (RowSide.bWheelYields && Mass > 0.0f ? 1.0f / Mass : 0.0f) + (RowSide.Push ? 1.0f / PxMax( NpEffectiveMass( RowSide.Push, RowSide.Point, RowSide.ToOther(RowDir) ), 1.0e-6f ) : 0.0f);
	const PxReal StopResponse = (StopSide.bWheelYields && StopMass > 0.0f ? 1.0f / StopMass : 0.0f) + (StopSide.Push ? 1.0f / PxMax( NpEffectiveMass( StopSide.Push, StopSide.Point, StopSide.ToOther(StopDir) ), 1.0e-6f ) : 0.0f);
	const PxReal DefaultSkin = GNp.Params[NX_SKIN_WIDTH];
	const PxReal Skins = (SkinWidth >= 0.0f ? SkinWidth : DefaultSkin) + (HitShape->SkinWidth >= 0.0f ? HitShape->SkinWidth : DefaultSkin);
	RowSkins = Skins;
	// (a spring is pushed in no further than its travel: past that the stop works)
	const PxReal Error = Travel + Radius - Skins + Suspension.targetValue - PxMax( Distance, Radius );
	// (a damper under 1e-5 counts as 1e-5)
	const PxReal Spring = PxMax( Suspension.spring, 0.0f );
	const PxReal S = Dt * Spring + PxMax( Suspension.damper, NpLeastDamper );
	RowSoft = S;
	RowTarget = 0.7f * (Dt * Spring / S) * Error / Dt;
	// (the slips see the step's gravity and forces in the velocities, as the solver starts from them)
	TireGravity = NpStepGain( Actor, Point, Dt );
	bRow = true;
	RowImpulse = 0.0f;
	// A suspension pushed in to its end is a stop, as PhysX 2.7 has it: a hard row that only pushes, solved before
	// every wheel's spring (NpWheelRows). Once the ground is nearer than the wheel's radius the approach is taken up
	// within the step but for 0.7 of what is left to the radius less the skin widths, where the body comes to rest;
	// a wheel past that point (the ground rose under it: a ledge) is sent back 0.7 of the way in the step. The
	// spring's push after the stops leaves a body down on them that much higher: h^2 x spring x error / mass for a
	// body on one wheel (probes/wheel-stop). The iteration after the positions move ends the approach that is left.
	// A body down on its stops does not pitch under its tires' pull, and the stops together carry what the springs
	// do not (physcall heavy, ledge.high).
	bStop = RowDistance < Desc.radius;
	StopPast = Desc.radius - RowSkins - RowDistance;
	bStopResponds = StopResponse > 0.0f;
	StopImpulse = 0.0f;
	TireSetup( Dt, Load );
}

void NpWheelShape::TireSetup( NxReal Dt, PxReal Load )
{
	PxRigidDynamic* Body = Actor->Dyn;
	PxRigidDynamic* Other = RowSide.Push;
	NpShape* HitShape = RowShape;
	const PxVec3 Point = RowPoint;
	const PxVec3 Normal = RowNormal;
	const PxVec3 Along = RowAlong;
	const PxVec3 Across = RowAcross;
	const PxReal Radius = Desc.radius;
	const bool bSpeedOverride = (Desc.wheelFlags & NX_WF_AXLE_SPEED_OVERRIDE) != 0;
	const PxVec3 RelVel = PxRigidBodyExt::getVelocityAtPos( *Body, Point ) - RowSide.Vel;

	// The tire's two directions on the ground: along is square to the axle and to the ground's normal, across is
	// square to that and to the normal.
	PxVec3 AlongGround = Across.cross(Normal);
	if( AlongGround.normalize() < 1.0e-4f )
	{
		AlongGround = Along;
	}
	const PxVec3 AcrossGround = Normal.cross(AlongGround);
	const PxReal SpeedAlong = RelVel.dot(AlongGround);
	const PxReal SpeedAcross = RelVel.dot(AcrossGround);
	// The wheel on the ground has no memory of its own: its rim runs at the ground's speed, plus what the motor
	// adds and less what the brake takes in the step (a brake stops it and no more), and the tire pulls the body
	// towards that speed. A wheel that does not turn holds along itself as it does across. With the clamped model
	// the ground's speed counts what the step's forces add (as the angle across does, below): a braked car on a
	// slope has gravity's part as its slip and is held; with the motion alone it had no slip, was let go, slid a
	// step and was caught, and crept down the slope at a step's fall (physcall rock.uphill).
	const bool bClamped = (Desc.wheelFlags & NX_WF_CLAMPED_FRICTION) != 0;
	const PxVec3 SlipVel = bClamped ? RelVel + TireGravity - RowSide.Gain : RelVel;
	const PxReal SpeedAlongSeen = SlipVel.dot(AlongGround);
	// (a tire without grip along itself does not tie the rim to the ground: it keeps its own spin, with what the
	// motor and the brake gave above; physcall tire.hover.*)
	if( !bSpeedOverride && Radius > 0.0f && Desc.longitudalTireForceFunction.stiffnessFactor > 0.0f )
	{
		PxReal Spin = SpeedAlongSeen / Radius + MotorGain;
		if( ::fabsf(Spin) <= Braking )
		{
			Spin = 0.0f;
		}
		else
		{
			Spin -= Spin > 0.0f ? Braking : -Braking;
		}
		AxleSpeed = Spin;
	}
	// (a contact made once more keeps the rim's speed it had: a driven wheel run off an edge does not push again)
	if( bLingering )
	{
		AxleSpeed = LastAxleSpeed;
	}
	LastAxleSpeed = AxleSpeed;
	const PxReal Rim = AxleSpeed * Radius;

	// Slip: along, how much faster the ground runs than the rim as a share of the rim's speed (of 1 when the rim
	// is slower than that); across, the angle of the motion.
	const PxReal SlipSpeed = SpeedAlongSeen - Rim;
	const PxReal SlipAlong = SlipSpeed / PxMax( ::fabsf(Rim), 1.0f );
	// (the angle is taken against all the rest of the motion, a fall too. Without the clamped model a wheel that
	// stands is across its motion, a quarter turn; with it the motion counts what the step's forces add, so a
	// wheel that stands has gravity's part and no angle.)
	const PxReal SlipVelAcross = SlipVel.dot(AcrossGround);
	const PxReal SpeedRest = (SlipVel - AcrossGround * SlipVelAcross).magnitude();
	const PxReal SlipAcross = (::fabsf(SlipVelAcross) < 1.0e-5f && SpeedRest < 1.0e-5f) ? (bClamped ? 0.0f : PxHalfPi) : PxAtan2( SlipVelAcross, SpeedRest );
	PxReal ValueAlong = NpTireValue( Desc.longitudalTireForceFunction, (Desc.wheelFlags & NX_WF_INPUT_LNG_SLIPVELOCITY) ? SlipSpeed : SlipAlong );
	PxReal ValueAcross = NpTireValue( Desc.lateralTireForceFunction, (Desc.wheelFlags & NX_WF_INPUT_LAT_SLIPVELOCITY) ? SpeedAcross : SlipAcross );
	// (and the values it had)
	if( bLingering )
	{
		ValueAcross = LastValues[0];
		ValueAlong = LastValues[1];
	}
	// A tire that slips both ways at once gives less each way, in either model: the two values, each as a share of
	// its function's extremum, stay inside the unit circle (libPhysXCore 2.7.3).
	if( Desc.lateralTireForceFunction.extremumValue > 0.0f && Desc.longitudalTireForceFunction.extremumValue > 0.0f )
	{
		const PxReal Both = PxVec2( ValueAcross / Desc.lateralTireForceFunction.extremumValue, ValueAlong / Desc.longitudalTireForceFunction.extremumValue ).magnitude();
		if( Both > 1.0f )
		{
			ValueAcross /= Both;
			ValueAlong /= Both;
		}
	}

	if( !bLingering )
	{
		bContact = true;
		ContactShape = HitShape;
	}
	// (a wheel pushed in to its end reports the ground at its rim, wherever the ground is)
	PxVec3 WheelTop, WheelAxes[3];
	WorldFrame( WheelTop, WheelAxes );
	const PxVec3 WheelUp = WheelAxes[1];
	// The tire's load is the suspension's force times the cosine of the ground's normal to the wheel's axis: on a
	// slope, a ball's side or a body turned over the tire grips with less (probes/wheel-slope).
	const PxReal TireCos = PxMax( Normal.dot(WheelUp), 0.0f );
	const PxReal TireLoad = Load * TireCos;
	Contact.contactPoint = P2N( RowDistance < Radius ? Point - WheelUp * (Radius - RowDistance) : Point );
	Contact.contactNormal = P2N(Normal);
	Contact.longitudalDirection = P2N(AlongGround);
	Contact.lateralDirection = P2N(AcrossGround);
	Contact.contactForce = Load;
	Contact.longitudalSlip = SlipAlong;
	Contact.lateralSlip = SlipAcross;
	// (what the wheel reports is the function's value times the load, whatever the rows then give)
	Contact.longitudalImpulse = (SlipSpeed > 0.0f ? -1.0f : 1.0f) * ValueAlong * TireLoad * Dt;
	// (the sideways report takes its sign from the angle: a wheel with no motion at all, its angle a quarter turn,
	// reports a push to its left, as PhysX 2.7 does; probes/walker-slope)
	Contact.lateralImpulse = (SlipAcross > 0.0f ? -1.0f : 1.0f) * ValueAcross * TireLoad * Dt;
	Contact.otherShapeMaterialIndex = HitShape->Material;
	Contact.contactPosition = PxMax( RowDistance, Radius );

	// The tire is two rows of PhysX 2.7's solver, across the wheel and along it (measured on the 2.7.3 library),
	// solved after every wheel's stop and spring (NpWheelRows). K is what a unit impulse changes of a row's velocity v.
	TireDir[0] = AcrossGround;
	TireDir[1] = AlongGround;
	TireRim = Rim;
	bTireLocked = AxleSpeed == 0.0f;
	TireImpulse[0] = TireImpulse[1] = 0.0f;
	bTire = true;
	bTireClamped = bClamped;
	const PxReal Values[2] = { ValueAcross, ValueAlong };
	LastValues[0] = ValueAcross;
	LastValues[1] = ValueAlong;

	// The patch holds to a place on what the wheel stands on (a point of the shape of the last contact taken, moved
	// and turned with it: TakeContacts) until where the ray meets is more than the wheel's skin width from it. While
	// it holds, every iteration before the positions move asks 0.7 of that offset back in the step; the one after
	// asks nothing. Once it is further the tire lets go for the step: the place is where the ray meets and nothing is
	// asked back (probes/wheel-ball: on a ball's side the ray's point leaps, where the patch's own motion is small).
	// Along a wheel that turns there is no holding. The place stays through steps without a contact, a load or a
	// waking body; a contact made once more keeps its offset and whether it slid. The clamped model holds the same
	// patch (libPhysXCore 2.7.3: the wheel's pass before the solver measures the offset before it looks at the
	// model, and hands it to the row across as its error either way).
	double Offset[3] = { 0.0, 0.0, 0.0 };
	if( TirePlaceShape )
	{
		NpPatchOffset( TirePlaceShape, TirePlace, Point, Offset );
	}
	TireOffset = PxVec3( PxReal(Offset[0]), PxReal(Offset[1]), PxReal(Offset[2]) );
	const PxReal Skin = SkinWidth >= 0.0f ? SkinWidth : GNp.Params[NX_SKIN_WIDTH];
	bTireSlides = (Offset[0] * Offset[0] + Offset[1] * Offset[1]) + Offset[2] * Offset[2] > double(Skin) * double(Skin);
	if( bLingering )
	{
		TireOffset = LastOffset;
		bTireSlides = bLastSlides;
		Offset[0] = TireOffset.x;
		Offset[1] = TireOffset.y;
		Offset[2] = TireOffset.z;
	}
	LastOffset = TireOffset;
	bLastSlides = bTireSlides;
	if( !bLingering && bTireSlides && TirePlaceShape )
	{
		TirePlace = NpPatchPlace( TirePlaceShape, Point );
	}
	if( bTireSlides )
	{
		TireOffset = PxVec3(0.0f);
	}
	bool bHolds[2];
	for( int i=0; i<2; i++ )
	{
		// (the offset along each of the tire's directions, from the offset unrounded)
		bHolds[i] = !bTireSlides && (i == 0 || bTireLocked);
		TireHold[i] = bHolds[i] ? PxReal( (Offset[0] * TireDir[i].x + Offset[1] * TireDir[i].y) + Offset[2] * TireDir[i].z ) : 0.0f;
	}
	if( bClamped )
	{
		// The clamped model: a hard row, an iteration giving it what ends its velocity (along: its difference to the
		// rim's speed) less 0.7 of the held offset in the step, the row's sum within the function's value at the slip
		// times the load times the step (NpWheelRowsBuild: the offset is the row's error).
		TireLimit[0] = ValueAcross * TireLoad * Dt;
		TireLimit[1] = ValueAlong * TireLoad * Dt;
		return;
	}

	// Without the clamped model an iteration gives a row the impulse -(v + b) / (K + g): a soft row whose spring is
	// k = (0.016 / h)^4 x stiffness factor x V x (cos x load x h) and whose damper is the solver's least, 1e-5, so that
	// g = 1 / (h (1e-5 + h k)) is the tire's give, V the function's extremum value where the patch holds an offset
	// along the row and the function at the slip where the offset along it is nothing (it let go, its place on a
	// static shape was just set, the ground moves only across it, or along a wheel that turns), and b = 0.7 held
	// offset / h x h k / (1e-5 + h k) in the iterations before the positions move (Px1DConstraintFlag::eNX27_GIVE).
	// Each stage is rounded as libPhysXCore 2.7.3 rounds it (the wheel's pass, 0x11dee3 and on; the 1-D row's
	// preparation). Along a wheel that turns the row pulls to the rim's speed. A tire without a load is such a row
	// too, of give 1 / (1e-5 h) (probes/wheel-loadless).
	const double h = Dt;
	const double Scale = h / double(0.016f);
	const PxReal Factor = PxReal( 1.0 / ((Scale * Scale) * (Scale * Scale)) );
	const PxReal LoadStep = PxReal( (double(TireCos) * double(Load)) * h );
	const NxTireFunctionDesc* Functions[2] = { &Desc.lateralTireForceFunction, &Desc.longitudalTireForceFunction };
	for( int i=0; i<2; i++ )
	{
		const PxReal Value = TireHold[i] != 0.0f ? Functions[i]->extremumValue : Values[i];
		const PxReal Spring = PxReal( double(Factor) * double( PxReal( (double(Functions[i]->stiffnessFactor) * double(Value)) * double(LoadStep) ) ) );
		const double hk = double(Spring) * h;
		TireGive[i] = Functions[i]->stiffnessFactor != 0.0f ? PxReal( 1.0 / (h * (NpLeastDamper + hk)) ) : 0.0f;
		TireBias[i] = bHolds[i] ? NpTireBias * TireHold[i] / Dt * PxReal( hk / (NpLeastDamper + hk) ) : 0.0f;
	}
}

static inline NpWheelShape* NpWheel( NxWheelShape* Shape )
{
	return static_cast<NpWheelShape*>( Np( static_cast<NxShape*>(Shape) ) );
}
static inline const NpWheelShape* NpWheel( const NxWheelShape* Shape )
{
	return static_cast<const NpWheelShape*>( Np( static_cast<const NxShape*>(Shape) ) );
}

void NxWheelShape::saveToDesc( NxWheelShapeDesc& OutDesc ) const
{
	const NpWheelShape* W = NpWheel(this);
	OutDesc = W->Desc;
	OutDesc.localPose = W->LocalPose;
	OutDesc.shapeFlags = W->Flags;
	OutDesc.group = W->Group;
	OutDesc.groupsMask = W->Mask;
	OutDesc.materialIndex = W->Material;
	OutDesc.userData = userData;
}

void NxWheelShape::setRadius( NxReal Radius )			{ NpWheel(this)->Desc.radius = Radius; NpWheel(this)->UpdateReach(); }
NxReal NxWheelShape::getRadius() const					{ return NpWheel(this)->Desc.radius; }
void NxWheelShape::setSuspensionTravel( NxReal Travel )	{ NpWheel(this)->Desc.suspensionTravel = Travel; NpWheel(this)->UpdateReach(); }
NxReal NxWheelShape::getSuspensionTravel() const		{ return NpWheel(this)->Desc.suspensionTravel; }
void NxWheelShape::setSuspension( NxSpringDesc Spring )	{ NpWheel(this)->Desc.suspension = Spring; }
NxSpringDesc NxWheelShape::getSuspension() const		{ return NpWheel(this)->Desc.suspension; }
void NxWheelShape::setLongitudalTireForceFunction( NxTireFunctionDesc Function )	{ NpWheel(this)->Desc.longitudalTireForceFunction = Function; }
NxTireFunctionDesc NxWheelShape::getLongitudalTireForceFunction() const			{ return NpWheel(this)->Desc.longitudalTireForceFunction; }
void NxWheelShape::setLateralTireForceFunction( NxTireFunctionDesc Function )		{ NpWheel(this)->Desc.lateralTireForceFunction = Function; }
NxTireFunctionDesc NxWheelShape::getLateralTireForceFunction() const				{ return NpWheel(this)->Desc.lateralTireForceFunction; }
void NxWheelShape::setInverseWheelMass( NxReal InvMass )	{ NpWheel(this)->Desc.inverseWheelMass = InvMass; }
NxReal NxWheelShape::getInverseWheelMass() const		{ return NpWheel(this)->Desc.inverseWheelMass; }
void NxWheelShape::setWheelFlags( NxU32 InFlags )		{ NpWheel(this)->Desc.wheelFlags = InFlags; }
NxU32 NxWheelShape::getWheelFlags() const				{ return NpWheel(this)->Desc.wheelFlags; }
void NxWheelShape::setMotorTorque( NxReal Torque )		{ NpWheel(this)->Desc.motorTorque = Torque; }
NxReal NxWheelShape::getMotorTorque() const				{ return NpWheel(this)->Desc.motorTorque; }
void NxWheelShape::setBrakeTorque( NxReal Torque )		{ NpWheel(this)->Desc.brakeTorque = Torque; }
NxReal NxWheelShape::getBrakeTorque() const				{ return NpWheel(this)->Desc.brakeTorque; }
void NxWheelShape::setSteerAngle( NxReal Angle )		{ NpWheel(this)->Desc.steerAngle = Angle; }
NxReal NxWheelShape::getSteerAngle() const				{ return NpWheel(this)->Desc.steerAngle; }
void NxWheelShape::setAxleSpeed( NxReal Speed )			{ NpWheel(this)->AxleSpeed = Speed; }
NxReal NxWheelShape::getAxleSpeed() const				{ return NpWheel(this)->AxleSpeed; }

NxShape* NxWheelShape::getContact( NxWheelContactData& Dest ) const
{
	const NpWheelShape* W = NpWheel(this);
	if( !W->bContact || !W->ContactShape )
	{
		return 0;
	}
	Dest = W->Contact;
	return W->ContactShape;
}

/*-----------------------------------------------------------------------------
	The wheels' rows in PhysX 3.4's solver.
-----------------------------------------------------------------------------*/

static PxU32 NpWheelRowsPrep( Px1DConstraint* Out, PxVec3& Body0WorldOffset, PxU32 MaxRows, PxConstraintInvMassScale& Scale, const void* Block,
	const PxTransform& Pose0, const PxTransform& Pose1 )
{
	const NpWheelRows* Set = ((const NpWheelRows::FBlock*)Block)->Set;
	Scale = Set->Scale;
	Body0WorldOffset = PxVec3(0.0f);
	const PxU32 Count = PxMin<PxU32>( (PxU32)Set->Rows.size(), MaxRows );
	for( PxU32 i=0; i<Count; i++ )
	{
		const NpWheelRows::FRow& R = Set->Rows[i];
		Px1DConstraint& c = Out[i];
		c.linear0 = R.Lin0;
		c.angular0 = R.Ang0;
		c.linear1 = R.Lin1;
		c.angular1 = R.Ang1;
		c.geometricError = R.Error;
		c.velocityTarget = R.Target;
		c.minImpulse = R.Min;
		c.maxImpulse = R.Max;
		c.mods.spring.stiffness = R.Soft;
		c.mods.spring.damping = R.Bias;
		c.flags = R.Flags;
		c.solveHint = 0;
	}
	return Count;
}

static void NpWheelRowsProject( const void*, PxTransform&, PxTransform&, bool )
{
}

static void NpWheelRowsVisualize( PxConstraintVisualizer&, const void*, const PxTransform&, const PxTransform&, PxU32 )
{
}

PxConstraintSolverPrep NpWheelRows::getPrep() const
{
	return NpWheelRowsPrep;
}

NpWheelRows::NpWheelRows( NpActor* InBody, NpActor* InOther )
:	Body(InBody), Other(InOther), Px(0), Scale( 1.0f, 1.0f, 1.0f, 1.0f )
{
	Block.Forces = Forces;
	Block.Set = this;
	memset( Forces, 0, sizeof(Forces) );
	// (the two bodies' shapes touch as before: the rows are the wheels' alone)
	static const PxConstraintShaderTable Shaders = { NpWheelRowsPrep, NpWheelRowsProject, NpWheelRowsVisualize,
		PxConstraintFlag::Enum( (int)PxConstraintFlag::eROW_FORCES | (int)PxConstraintFlag::eCOLLISION_ENABLED ) };
	Px = GNp.Physics->createConstraint( Body->Px, Other ? Other->Px : 0, *this, Shaders, sizeof(FBlock) );
}

void NpWheelRows::Release()
{
	if( Px )
	{
		PxConstraint* Constraint = Px;
		Px = 0;
		Constraint->release();
	}
}

/** The set of a body's rows against an actor, made the first time it is asked for. */
static NpWheelRows* NpRowSet( NpScene* Scene, NpActor* Body, NpActor* Other )
{
	for( size_t i=0; i<Scene->WheelRowSets.size(); i++ )
	{
		NpWheelRows* Set = Scene->WheelRowSets[i];
		if( Set->Body == Body && Set->Other == Other )
		{
			return Set;
		}
	}
	NpWheelRows* Set = new NpWheelRows( Body, Other );
	Scene->WheelRowSets.push_back( Set );
	return Set;
}

/** A row along Dir of the wheel's body at Point against a side's actor at its point along its direction. */
static void NpAddRow( NpScene* Scene, NpWheelShape* Wheel, const NpWheelShape::FSide& Side, const PxVec3& Point, const PxVec3& Dir,
	const PxVec3& OtherPoint, const PxVec3& OtherDir, NpWheelRows::FRow Row )
{
	NpActor* Other = (Side.Actor && Side.Actor->Dyn) ? Side.Actor : 0;
	NpWheelRows* Set = NpRowSet( Scene, Wheel->Actor, Other );
	if( Set->Rows.size() >= NpWheelRows::MaxRows )
	{
		return;
	}
	PxRigidDynamic* Body = Wheel->Actor->Dyn;
	Row.Lin0 = Dir;
	Row.Ang0 = (Point - (Body->getGlobalPose() * Body->getCMassLocalPose()).p).cross( Dir );
	Row.Lin1 = Row.Ang1 = PxVec3(0.0f);
	if( Other )
	{
		Row.Lin1 = OtherDir;
		Row.Ang1 = (OtherPoint - (Other->Dyn->getGlobalPose() * Other->Dyn->getCMassLocalPose()).p).cross( OtherDir );
	}
	Row.Wheel = Wheel;
	// (each body moved as the pair's dominance lets it)
	Set->Scale.linear0 = Set->Scale.angular0 = Side.bWheelYields ? 1.0f : 0.0f;
	Set->Scale.linear1 = Set->Scale.angular1 = Side.Push ? 1.0f : 0.0f;
	Set->Rows.push_back( Row );
}

void NpWheelRowsBuild( NpScene* Scene, NxReal Dt )
{
	for( size_t i=0; i<Scene->WheelRowSets.size(); i++ )
	{
		Scene->WheelRowSets[i]->Rows.clear();
	}
	const std::vector<NpWheelShape*>& Wheels = Scene->Wheels;
	NpWheelRows::FRow Row;
	memset( (void*)&Row, 0, sizeof(Row) );
	// PhysX 2.7 keeps a wheel's rows from step to step (dropped at the start of a step after one in which its ray met
	// nothing) and solves a body's rows newest first (libPhysXCore 2.7.3). Over the wheels whose ray met something:
	// one without a spring row drops the spring and stop rows of every wheel of its body, then makes its tire's rows
	// if it has none (along, then across; without the clamped model only where the function has a stiffness); then
	// each makes its spring's row if it has none (none without travel), and its stop's while the ground is within its
	// radius (dropped once it is not). So a body's stops come before its springs as they came down, and a wheel that
	// stands anew puts every wheel's spring and stop before the tires again, each wheel's stop before its spring, the
	// wheel made last first (physcall steep, perch).
	// (the wheels whose ray meets something kind by kind of the shapes it meets, a wheel with the first kind it meets
	// in the kinds' order of TakeContacts, and within a kind by its first pair of that kind: the pair's step, the shape
	// met in the order shapes were made, then the wheels' made order. PhysX 2.7 goes over its wheels' pairs so;
	// physcall perch, steep, stand)
	std::vector<NpWheelShape*> Meeting;
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		if( Wheels[i]->bHitNow )
		{
			Meeting.push_back( Wheels[i] );
		}
	}
	std::stable_sort( Meeting.begin(), Meeting.end(), [Scene]( const NpWheelShape* A, const NpWheelShape* B )
		{ return A->MeetKind != B->MeetKind ? Scene->WheelKindBefore( A->MeetKind, B->MeetKind ) : A->MeetKey < B->MeetKey; } );
	for( size_t i=0; i<Meeting.size(); i++ )
	{
		NpWheelShape* W = Meeting[i];
		if( !W->RowMade[0] )
		{
			for( size_t j=0; j<W->Actor->Wheels.size(); j++ )
			{
				W->Actor->Wheels[j]->RowMade[0] = W->Actor->Wheels[j]->RowMade[1] = 0;
			}
		}
		const bool bClamped = (W->Desc.wheelFlags & NX_WF_CLAMPED_FRICTION) != 0;
		const PxReal Stiffness[2] = { W->Desc.lateralTireForceFunction.stiffnessFactor, W->Desc.longitudalTireForceFunction.stiffnessFactor };
		for( int t=1; t>=0; t-- )
		{
			PxU32& Made = W->RowMade[2 + t];
			Made = (bClamped || Stiffness[t] != 0.0f) ? (Made ? Made : ++Scene->WheelRowsMade) : 0;
		}
	}
	for( size_t i=0; i<Meeting.size(); i++ )
	{
		NpWheelShape* W = Meeting[i];
		W->RowMade[0] = W->Desc.suspensionTravel > 0.0f ? (W->RowMade[0] ? W->RowMade[0] : ++Scene->WheelRowsMade) : 0;
		W->RowMade[1] = W->bStop ? (W->RowMade[1] ? W->RowMade[1] : ++Scene->WheelRowsMade) : 0;
	}
	struct FMade
	{
		PxU32			Made;
		NpWheelShape*	Wheel;
		PxU32			Kind;
	};
	std::vector<FMade> Order;
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		NpWheelShape* W = Wheels[i];
		if( !W->bRow )
		{
			continue;
		}
		if( W->RowMade[1] && W->bStop && W->bStopResponds )
		{
			Order.push_back( FMade{ W->RowMade[1], W, 0 } );
		}
		if( W->RowMade[0] && W->RowSoft > 0.0f && W->RowResponse > 0.0f )
		{
			Order.push_back( FMade{ W->RowMade[0], W, 1 } );
		}
		for( PxU32 t=0; t<2 && W->bTire; t++ )
		{
			if( W->RowMade[2 + t] && (W->bTireClamped ? W->TireLimit[t] : W->TireGive[t]) > 0.0f )
			{
				Order.push_back( FMade{ W->RowMade[2 + t], W, 2 + t } );
			}
		}
	}
	std::stable_sort( Order.begin(), Order.end(), []( const FMade& A, const FMade& B ) { return A.Made > B.Made; } );
	for( size_t i=0; i<Order.size(); i++ )
	{
		NpWheelShape* W = Order[i].Wheel;
		NpWheelRows::FRow R = Row;
		R.Kind = Order[i].Kind;
		if( R.Kind == 0 )
		{
			// (a hard row: PhysX 3.4's solver takes back 0.7 of its error in the step, or lets it approach at that share of its gap;
			// on what it stands on it acts where that side has the contact and along its direction there, as the spring
			// does: a contact made once more has them turned with that body. libPhysXCore 2.7.3's rows, physcall ride.over)
			R.Error = -W->StopPast;
			R.Min = 0.0f;
			R.Max = PX_MAX_F32;
			NpAddRow( Scene, W, W->StopSide, W->RowPoint, W->StopDir, W->StopSide.Point, W->StopSide.ToOther( W->StopDir ), R );
		}
		else if( R.Kind == 1 )
		{
			R.Flags = Px1DConstraintFlag::eNX27_SOFT;
			R.Soft = W->RowSoft;
			R.Target = W->RowTarget;
			R.Min = 0.0f;
			R.Max = PX_MAX_F32;
			NpAddRow( Scene, W, W->RowSide, W->RowPoint, W->RowDir, W->RowSide.Point, W->RowSide.ToOther( W->RowDir ), R );
		}
		else
		{
			const int t = R.Kind - 2;
			R.Target = (t == 1 && !W->bTireLocked) ? W->TireRim : 0.0f;
			if( W->bTireClamped )
			{
				// (a hard row: PhysX 3.4's solver asks 0.7 of its error back in the iterations before the positions move)
				R.Error = W->TireHold[t];
				R.Min = -W->TireLimit[t];
				R.Max = W->TireLimit[t];
			}
			else
			{
				R.Flags = Px1DConstraintFlag::eNX27_GIVE;
				R.Soft = W->TireGive[t];
				R.Bias = W->TireBias[t];
				R.Min = -PX_MAX_F32;
				R.Max = PX_MAX_F32;
			}
			NpAddRow( Scene, W, W->RowSide, W->RowPoint, W->TireDir[t], W->RowSide.Point, W->RowSide.ToOther( W->TireDir[t] ), R );
		}
	}
	// (a set with no rows against a body ends, so that the two bodies are not tied in the solver's islands)
	for( size_t i=0; i<Scene->WheelRowSets.size(); )
	{
		NpWheelRows* Set = Scene->WheelRowSets[i];
		memset( Set->Forces, 0, sizeof(Set->Forces) );
		if( Set->Rows.empty() && Set->Other )
		{
			Set->Release();
			delete Set;
			Scene->WheelRowSets.erase( Scene->WheelRowSets.begin() + i );
			continue;
		}
		if( Set->Px )
		{
			Set->Px->markDirty();
		}
		i++;
	}
}

void NpWheelRowsRead( NpScene* Scene, NxReal Dt )
{
	for( size_t s=0; s<Scene->WheelRowSets.size(); s++ )
	{
		NpWheelRows* Set = Scene->WheelRowSets[s];
		for( size_t i=0; i<Set->Rows.size(); i++ )
		{
			NpWheelShape* W = Set->Rows[i].Wheel;
			switch( Set->Rows[i].Kind )
			{
			case 0: W->StopImpulse = Set->Forces[i]; break;
			case 1: W->RowImpulse = Set->Forces[i]; break;
			default: W->TireImpulse[Set->Rows[i].Kind - 2] = Set->Forces[i]; break;
			}
		}
	}
	for( size_t i=0; i<Scene->Wheels.size(); i++ )
	{
		NpWheelShape* W = Scene->Wheels[i];
		if( !W->bRow )
		{
			continue;
		}
		// (the spring's impulse times 1 / h as a float, then the stop's added, each sum rounded once as PhysX 2.7 rounds it)
		const double InvDt = PxReal( 1.0f / Dt );
		W->RowLoad = PxReal( double(W->RowImpulse) * InvDt );
		if( W->bStop )
		{
			W->RowLoad = PxReal( double(W->StopImpulse) * InvDt + double(W->RowLoad) );
		}
	}
}

void NpWheelRowsForget( NpScene* Scene, NpActor* Actor )
{
	for( size_t i=0; i<Scene->WheelRowSets.size(); )
	{
		NpWheelRows* Set = Scene->WheelRowSets[i];
		if( Set->Body == Actor || Set->Other == Actor )
		{
			Set->Release();
			delete Set;
			Scene->WheelRowSets.erase( Scene->WheelRowSets.begin() + i );
			continue;
		}
		for( size_t r=0; r<Set->Rows.size(); r++ )
		{
			if( Set->Rows[r].Wheel->Actor == Actor )
			{
				Set->Rows.clear();
				break;
			}
		}
		i++;
	}
}

void NpScene::WheelsBeforeStep( NxReal Dt )
{
	// (the pairs PhysX 3.4 found in the last step, NumSteps)
	if( WheelPairsFound.size() )
	{
		NpWheelPairsBegin( this, WheelPairsFound, NumSteps );
	}
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		Wheels[i]->Step(Dt);
	}
	NpWheelRowsBuild( this, Dt );
}

void NpScene::WheelsAfterStep( NxReal Dt )
{
	NpWheelRowsRead( this, Dt );
}

void NpScene::WheelsForget( NpActor* Actor )
{
	for( size_t i=0; i<Actor->Shapes.size(); i++ )
	{
		NpWheelPairsForget( this, (NpShape*)Actor->Shapes[i] );
	}
	NpWheelRowsForget( this, Actor );
	for( size_t w=0; w<Actor->Wheels.size(); w++ )
	{
		for( size_t i=0; i<Wheels.size(); i++ )
		{
			if( Wheels[i] == Actor->Wheels[w] )
			{
				Wheels.erase( Wheels.begin() + i );
				break;
			}
		}
	}
	for( size_t i=0; i<Wheels.size(); i++ )
	{
		if( Wheels[i]->ContactShape && Wheels[i]->ContactShape->Actor == Actor )
		{
			Wheels[i]->ContactShape = 0;
			Wheels[i]->bContact = false;
		}
		if( Wheels[i]->LastShape && Wheels[i]->LastShape->Actor == Actor )
		{
			Wheels[i]->LastShape = 0;
		}
		if( Wheels[i]->TirePlaceShape && Wheels[i]->TirePlaceShape->Actor == Actor )
		{
			Wheels[i]->TirePlaceShape = 0;
		}
		if( Wheels[i]->Owner == Actor )
		{
			Wheels[i]->Owner = 0;
		}
		// (a row against it ends: the scene steps no wheel's row between a release and the wheel's next step)
		if( Wheels[i]->RowSide.Actor == Actor || Wheels[i]->StopSide.Actor == Actor )
		{
			Wheels[i]->bRow = false;
			Wheels[i]->bTire = false;
			Wheels[i]->RowSide = Wheels[i]->StopSide = NpWheelShape::FSide();
		}
	}
}
