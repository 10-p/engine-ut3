/*=============================================================================
	NxCompatActor.cpp: actors and their shapes.
=============================================================================*/

#include "NxCompatInternal.h"

/*-----------------------------------------------------------------------------
	Shapes.
-----------------------------------------------------------------------------*/

NpShape::NpShape( NpActor* InActor, NxShapeType InType )
:	Actor(InActor), Px(0), Type(InType), Group(0), Flags(0), Material(0), CCD(0), SkinWidth(-1.0f), Name(0)
,	Convex(0), TriMesh(0), HeightField(0), PlaneNormal(0.0f), PlaneD(0.0f)
{
	LocalPose.id();
}

/**
 * A shape's frame in the world as PhysX 2.7 makes it each step from its actor's pose: the local turn as a quaternion
 * (the matrix's trace method), the turn in the world as the actor's quaternion times it, each component a sum in
 * extended precision; the axes from that quaternion as 1 - 2 b^2 - 2 c^2 and 2 a b +- 2 c d, with its first component
 * rounded to a float and the others not, and the squares that stand alone rounded; the place as the actor's place plus
 * the local place turned by v (2 w^2 - 1) + 2 w (q x v) + 2 q (q . v). Double holds what the x87 keeps.
 */
static void NpShapeFrame27( const PxTransform& Actor, const NxMat33& LocalTurn, const NxVec3& LocalPlace, PxVec3& Place, PxVec3 Axes[3] )
{
	double lx, ly, lz, lw;
	{
		const NxMat33& m = LocalTurn;
		const double Trace = (double(m(0,0)) + m(1,1)) + m(2,2);
		PxReal q[4];
		if( Trace >= 0.0 )
		{
			const double r = ::sqrt( Trace + 1.0 ), h = 0.5 / r;
			q[3] = PxReal(0.5 * r);
			q[0] = PxReal((double(m(2,1)) - m(1,2)) * h);
			q[1] = PxReal((double(m(0,2)) - m(2,0)) * h);
			q[2] = PxReal((double(m(1,0)) - m(0,1)) * h);
		}
		else
		{
			int i = m(1,1) > m(0,0) ? 1 : 0;
			i = m(2,2) > m(i,i) ? 2 : i;
			const int j = (i + 1) % 3, k = (i + 2) % 3;
			const double r = ::sqrt( (double(m(i,i)) - (double(m(j,j)) + m(k,k))) + 1.0 ), h = 0.5 / r;
			q[i] = PxReal(0.5 * r);
			q[j] = PxReal((double(m(i,j)) + m(j,i)) * h);
			q[k] = PxReal((double(m(k,i)) + m(i,k)) * h);
			q[3] = PxReal((double(m(k,j)) - m(j,k)) * h);
		}
		lx = q[0]; ly = q[1]; lz = q[2]; lw = q[3];
	}
	const double bx = Actor.q.x, by = Actor.q.y, bz = Actor.q.z, bw = Actor.q.w;
	const double x = PxReal(((bw * lx + bx * lw) + by * lz) - bz * ly);
	const double y = ((bw * ly + by * lw) + bz * lx) - bx * lz;
	const double z = ((bw * lz + bz * lw) + bx * ly) - by * lx;
	const double w = ((bw * lw - bx * lx) - by * ly) - bz * lz;
	const double Tyy = PxReal(-2.0 * y * y), Tzz = PxReal(-2.0 * z * z), Xx1 = 1.0 - 2.0 * x * x;
	Axes[0] = PxVec3( PxReal((1.0 + Tyy) + Tzz), PxReal(2.0 * x * y + 2.0 * z * w), PxReal(2.0 * x * z - 2.0 * w * y) );
	Axes[1] = PxVec3( PxReal(2.0 * x * y - 2.0 * z * w), PxReal(Xx1 + Tzz), PxReal(2.0 * y * z + 2.0 * w * x) );
	Axes[2] = PxVec3( PxReal(2.0 * x * z + 2.0 * w * y), PxReal(2.0 * y * z - 2.0 * w * x), PxReal(Xx1 + Tyy) );
	const double v[3] = { LocalPlace.x, LocalPlace.y, LocalPlace.z }, b[3] = { bx, by, bz }, p[3] = { Actor.p.x, Actor.p.y, Actor.p.z };
	const double w2 = bw * bw - 0.5, Dot = (bx * v[0] + by * v[1]) + bz * v[2];
	const double c[3] = { by * v[2] - bz * v[1], bz * v[0] - bx * v[2], bx * v[1] - by * v[0] };
	for( int i = 0; i < 3; i++ )
	{
		Place[i] = PxReal(2.0 * ((v[i] * w2 + c[i] * bw) + b[i] * Dot) + p[i]);
	}
}

void NpShape::WorldFrame( PxVec3& Place, PxVec3 Axes[3] ) const
{
	NpShapeFrame27( Actor->Px->getGlobalPose(), LocalPose.M, LocalPose.t, Place, Axes );
}

NpShape::~NpShape()
{
	if( Convex )
	{
		Convex->RefCount--;
	}
	if( TriMesh )
	{
		TriMesh->RefCount--;
	}
	if( HeightField )
	{
		HeightField->RefCount--;
	}
}

PxTransform NpShape::GlobalPose() const
{
	return Px ? Actor->Px->getGlobalPose() * Px->getLocalPose() : Actor->Px->getGlobalPose() * N2P(LocalPose);
}

void NpShape::ApplyMaterial()
{
	if( !Px )
	{
		return;
	}
	NpScene* S = Actor->Scene;
	if( TriMesh && TriMesh->bHasMaterials )
	{
		// the triangles name materials by the scene's indices
		std::vector<PxMaterial*> Table( TriMesh->MaxMaterial + 1 );
		for( size_t i=0; i<Table.size(); i++ )
		{
			Table[i] = S->PxMaterialOf( (NxMaterialIndex)i );
		}
		Px->setMaterials( &Table[0], (PxU16)Table.size() );
	}
	else if( HeightField )
	{
		// the samples name the low seven bits of a material index
		PxMaterial* Table[127];
		for( NxU32 i=0; i<127; i++ )
		{
			Table[i] = S->PxMaterialOf( (NxMaterialIndex)(HFDesc.materialIndexHighBits | i) );
		}
		Px->setMaterials( Table, 127 );
	}
	else
	{
		PxMaterial* One = S->PxMaterialOf(Material);
		Px->setMaterials( &One, 1 );
	}
}

void NpShape::ApplyFlags()
{
	if( Type == NX_SHAPE_WHEEL && static_cast<NpWheelShape*>(this)->Reach && Actor->Px->getScene() )
	{
		// (a wheel's reach is filtered as the wheel)
		const bool bAsleep = Actor->CanMove() && Actor->Dyn->isSleeping();
		PxShape* One = static_cast<NpWheelShape*>(this)->Reach;
		Actor->Px->getScene()->resetFiltering( *Actor->Px, &One, 1 );
		if( bAsleep )
		{
			Actor->Dyn->putToSleep();
		}
	}
	if( !Px )
	{
		return;
	}
	Px->setFlag( PxShapeFlag::eSCENE_QUERY_SHAPE, !(Flags & NX_SF_DISABLE_RAYCASTING) );
	// (whether it collides is decided pair by pair in the scene's filter: ask again)
	if( Actor->Px->getScene() )
	{
		const bool bAsleep = Actor->CanMove() && Actor->Dyn->isSleeping();
		PxShape* One = Px;
		Actor->Px->getScene()->resetFiltering( *Actor->Px, &One, 1 );
		if( bAsleep )
		{
			Actor->Dyn->putToSleep();
		}
	}
}

/** PhysX 2.7's second and third axes for a normal not along an axis, each made unit (doubles stand in for its x87). */
static void NpPlaneTangents27( const NxVec3& N, PxVec3& T1, PxVec3& T2 )
{
	const double nx = N.x, ny = N.y, nz = N.z;
	if( ::fabs( nz ) > 0.7071067811865476 )
	{
		const double a = ny * ny + nz * nz, k = 1.0 / ::sqrt( a ), nyk = ny * k;
		T1 = PxVec3( 0.0f, (PxReal)( -nz * k ), (PxReal)nyk );
		T2 = PxVec3( (PxReal)( k * (double)(PxReal)a ), (PxReal)( -nx * nyk ), (PxReal)( nx * (double)T1.y ) );
	}
	else
	{
		const double a = nx * nx + ny * ny, k = 1.0 / ::sqrt( a );
		T1 = PxVec3( (PxReal)( -ny * k ), (PxReal)( nx * k ), 0.0f );
		T2 = PxVec3( (PxReal)( -nz * (double)T1.y ), (PxReal)( nz * (double)T1.x ), (PxReal)( (double)(PxReal)a * k ) );
	}
	PxVec3* const Axes[2] = { &T1, &T2 };
	for( int i=0; i<2; i++ )
	{
		PxVec3& T = *Axes[i];
		const double Length = ::sqrt( ( (double)T.x * T.x + (double)T.y * T.y ) + (double)T.z * T.z );
		if( Length != 0.0 )
		{
			const double Inv = 1.0 / Length;
			T = PxVec3( (PxReal)( T.x * Inv ), (PxReal)( T.y * Inv ), (PxReal)( T.z * Inv ) );
		}
	}
}

/**
 * A plane's pose as PhysX 2.7 makes it: the frame's first axis is the normal made unit, the second and third the next
 * two axes for a normal along an axis (the normal's sign on the second), else its tangent rule's; the frame becomes a
 * quaternion by 2.7's matrix conversion, and the plane's point is d times the normal as given. A plane along an axis
 * is then turned exactly (PhysX 3.4's quarter turn is not: its normal leans by 6e-8).
 */
static PxTransform NpPlanePose27( const NxVec3& N, NxReal D )
{
	PxU32 Bits[3];
	::memcpy( Bits, &N.x, sizeof(Bits) );
	const PxU32 ax = Bits[0] & 0x7fffffff, ay = Bits[1] & 0x7fffffff, az = Bits[2] & 0x7fffffff;
	PxVec3 T1, T2;
	if( ax == 0x3f800000 && ay == 0 && az == 0 )
	{
		T1 = PxVec3( 0.0f, N.x < 0.0f ? -1.0f : 1.0f, 0.0f );
		T2 = PxVec3( 0.0f, 0.0f, 1.0f );
	}
	else if( ax == 0 && ay == 0x3f800000 && az == 0 )
	{
		T1 = PxVec3( 0.0f, 0.0f, N.y < 0.0f ? -1.0f : 1.0f );
		T2 = PxVec3( 1.0f, 0.0f, 0.0f );
	}
	else if( ax == 0 && ay == 0 && az == 0x3f800000 )
	{
		T1 = PxVec3( N.z < 0.0f ? -1.0f : 1.0f, 0.0f, 0.0f );
		T2 = PxVec3( 0.0f, 1.0f, 0.0f );
	}
	else
	{
		NpPlaneTangents27( N, T1, T2 );
	}
	double Unit[3] = { N.x, N.y, N.z };
	const double Length = ::sqrt( ( Unit[0] * Unit[0] + Unit[1] * Unit[1] ) + Unit[2] * Unit[2] );
	if( Length != 0.0 )
	{
		const double Inv = 1.0 / Length;
		Unit[0] *= Inv; Unit[1] *= Inv; Unit[2] *= Inv;
	}
	// (the frame's rows; the first axis's x stays in long arithmetic where 2.7 sums the diagonal)
	const double R[3][3] = { { (PxReal)Unit[0], (PxReal)Unit[1], (PxReal)Unit[2] }, { T1.x, T1.y, T1.z }, { T2.x, T2.y, T2.z } };
	const double Trace = ( Unit[0] + R[1][1] ) + R[2][2];
	double q[4];
	if( Trace >= 0.0 )
	{
		const double S = ::sqrt( Trace + 1.0 ), s = 0.5 / S;
		q[3] = 0.5 * S; q[0] = ( R[2][1] - R[1][2] ) * s; q[1] = ( R[0][2] - R[2][0] ) * s; q[2] = ( R[1][0] - R[0][1] ) * s;
	}
	else
	{
		int i = R[1][1] > Unit[0] ? 1 : 0;
		if( R[2][2] > R[i][i] )
		{
			i = 2;
		}
		if( i == 0 )
		{
			const double S = ::sqrt( ( Unit[0] - ( R[1][1] + R[2][2] ) ) + 1.0 ), s = 0.5 / S;
			q[0] = 0.5 * S; q[1] = ( R[0][1] + R[1][0] ) * s; q[2] = ( R[2][0] + R[0][2] ) * s; q[3] = ( R[2][1] - R[1][2] ) * s;
		}
		else if( i == 1 )
		{
			const double S = ::sqrt( ( R[1][1] - ( Unit[0] + R[2][2] ) ) + 1.0 ), s = 0.5 / S;
			q[1] = 0.5 * S; q[2] = ( R[1][2] + R[2][1] ) * s; q[0] = ( R[0][1] + R[1][0] ) * s; q[3] = ( R[0][2] - R[2][0] ) * s;
		}
		else
		{
			const double S = ::sqrt( ( R[2][2] - ( Unit[0] + R[1][1] ) ) + 1.0 ), s = 0.5 / S;
			q[2] = 0.5 * S; q[0] = ( R[2][0] + R[0][2] ) * s; q[1] = ( R[1][2] + R[2][1] ) * s; q[3] = ( R[1][0] - R[0][1] ) * s;
		}
	}
	// (the conversion gives the rows' turn; the frame's is its conjugate)
	return PxTransform( PxVec3( D * N.x, D * N.y, D * N.z ), PxQuat( -(PxReal)q[0], -(PxReal)q[1], -(PxReal)q[2], (PxReal)q[3] ) );
}

static NpShape* NpCreateShape( NpActor* Actor, const NxShapeDesc& Desc )
{
	NpScene* S = Actor->Scene;
	const NxShapeType Type = Desc.getType();
	if( Type == NX_SHAPE_WHEEL )
	{
		NpWheelShape* Wheel = new NpWheelShape( Actor, static_cast<const NxWheelShapeDesc&>(Desc) );
		Actor->Wheels.push_back(Wheel);
		S->Wheels.push_back(Wheel);
		Wheel->UpdateReach();
		return Wheel;
	}

	NpShape* Shape = new NpShape( Actor, Type );
	Shape->userData = Desc.userData;
	Shape->Group = Desc.group;
	Shape->Flags = Desc.shapeFlags;
	Shape->Mask = Desc.groupsMask;
	Shape->Material = Desc.materialIndex;
	Shape->CCD = Desc.ccdSkeleton;
	Shape->SkinWidth = Desc.skinWidth;
	Shape->Name = Desc.name;
	Shape->LocalPose = Desc.localPose;

	PxTransform Local = N2P( Desc.localPose );
	PxMaterial* Material = S->PxMaterialOf( Desc.materialIndex );
	const PxShapeFlags PxFlags = PxShapeFlag::eSIMULATION_SHAPE | PxShapeFlag::eSCENE_QUERY_SHAPE;
	PxShape* Px = 0;
	switch( Type )
	{
		case NX_SHAPE_BOX:
		{
			const NxBoxShapeDesc& Box = static_cast<const NxBoxShapeDesc&>(Desc);
			const PxReal Min = 1.0e-4f;
			Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxBoxGeometry( PxMax(Box.dimensions.x,Min), PxMax(Box.dimensions.y,Min), PxMax(Box.dimensions.z,Min) ), &Material, 1, PxFlags );
			break;
		}
		case NX_SHAPE_SPHERE:
		{
			const NxSphereShapeDesc& Sphere = static_cast<const NxSphereShapeDesc&>(Desc);
			Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxSphereGeometry( PxMax(Sphere.radius,1.0e-4f) ), &Material, 1, PxFlags );
			break;
		}
		case NX_SHAPE_CAPSULE:
		{
			const NxCapsuleShapeDesc& Capsule = static_cast<const NxCapsuleShapeDesc&>(Desc);
			Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxCapsuleGeometry( PxMax(Capsule.radius,1.0e-4f), PxMax(Capsule.height * 0.5f,1.0e-4f) ), &Material, 1, PxFlags );
			// (the layer's own turns are normalised, as PhysX 3.4 does; a pose given to PhysX is kept as it is)
			Local = (Local * PxTransform( CapsuleTurn() )).getNormalized();
			break;
		}
		case NX_SHAPE_PLANE:
		{
			const NxPlaneShapeDesc& Plane = static_cast<const NxPlaneShapeDesc&>(Desc);
			NxVec3 n = Plane.normal;
			n.normalize();
			Shape->PlaneNormal = N2P(n);
			Shape->PlaneD = Plane.d;
			Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxPlaneGeometry(), &Material, 1, PxFlags );
			Local = NpPlanePose27( Plane.normal, Plane.d );
			break;
		}
		case NX_SHAPE_CONVEX:
		{
			const NxConvexShapeDesc& Convex = static_cast<const NxConvexShapeDesc&>(Desc);
			NpConvexMesh* Mesh = Np( Convex.meshData );
			if( Mesh && Mesh->Px )
			{
				Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxConvexMeshGeometry( Mesh->Px ), &Material, 1, PxFlags );
				if( Px )
				{
					Shape->Convex = Mesh;
					Mesh->RefCount++;
				}
			}
			break;
		}
		case NX_SHAPE_MESH:
		{
			const NxTriangleMeshShapeDesc& TriMesh = static_cast<const NxTriangleMeshShapeDesc&>(Desc);
			NpTriangleMesh* Mesh = Np( TriMesh.meshData );
			if( Mesh && Mesh->Px )
			{
				Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxTriangleMeshGeometry( Mesh->Px ), &Material, 1, PxFlags );
				if( Px )
				{
					Shape->TriMesh = Mesh;
					Mesh->RefCount++;
				}
			}
			break;
		}
		case NX_SHAPE_HEIGHTFIELD:
		{
			const NxHeightFieldShapeDesc& HF = static_cast<const NxHeightFieldShapeDesc&>(Desc);
			NpHeightField* Field = Np( HF.heightField );
			// a negative row or column scale mirrors the field: PhysX 3 takes the samples in reverse order instead,
			// from where the mirrored field's far edge lies
			const bool bFlipRows = HF.rowScale < 0.0f, bFlipColumns = HF.columnScale < 0.0f;
			const PxReal RowScale = ::fabsf(HF.rowScale), ColumnScale = ::fabsf(HF.columnScale);
			PxHeightField* PxField = Field ? Field->Get( HF.holeMaterial & 0x7f, bFlipRows, bFlipColumns, Material ) : 0;
			if( PxField && HF.heightScale > 0.0f && RowScale > 0.0f && ColumnScale > 0.0f )
			{
				Px = PxRigidActorExt::createExclusiveShape( *Actor->Px, PxHeightFieldGeometry( PxField, PxMeshGeometryFlags(), HF.heightScale, RowScale, ColumnScale ), &Material, 1, PxFlags );
				if( Px )
				{
					Local = Local * PxTransform( PxVec3( bFlipRows ? -RowScale * (PxReal)(Field->Rows - 1) : 0.0f, 0.0f, bFlipColumns ? -ColumnScale * (PxReal)(Field->Columns - 1) : 0.0f ) );
					Shape->HeightField = Field;
					Shape->HFDesc = HF;
					Field->RefCount++;
				}
			}
			break;
		}
		default:
			break;
	}
	if( !Px )
	{
		NP_WARN( "NxCompat: a shape could not be made (its geometry, or a mesh on a body that moves freely)" );
		delete Shape;
		return 0;
	}
	Px->userData = Shape;
	Px->setLocalPose(Local);
	Shape->Px = Px;
	Shape->ApplySkin();
	Shape->ApplyMaterial();
	Px->setFlag( PxShapeFlag::eSCENE_QUERY_SHAPE, !(Shape->Flags & NX_SF_DISABLE_RAYCASTING) );
	return Shape;
}

/**
 * PhysX 2 lets two shapes into each other by their skin widths and holds them there (a box rests 0.05 inside a
 * plane at the default 0.025 each; the engine makes its shapes that much larger to make up for it). PhysX 3.4
 * says the same with a rest offset below zero.
 */
void NpShape::ApplySkin()
{
	if( Px )
	{
		const PxReal Skin = SkinWidth >= 0.0f ? SkinWidth : GNp.Params[NX_SKIN_WIDTH];
		Px->setRestOffset( -PxMax( Skin, 0.0f ) );
		// PhysX 2.7 holds two shapes from the moment they touch and lets them come 0.8 of the rest of the way
		// together a step; until they touch a body falls freely (physcall reach, stack). PhysX 3.4 would hold them
		// from its contact offset out, 0.02 a shape: a landing was spread over four steps more.
		Px->setContactOffset( 0.001f );
	}
}

NxActor& NxShape::getActor() const					{ return *Np(this)->Actor; }
NxShapeType NxShape::getType() const				{ return Np(this)->Type; }
NxCollisionGroup NxShape::getGroup() const			{ return Np(this)->Group; }
void NxShape::setGroup( NxCollisionGroup Group )	{ Np(this)->Group = Group; Np(this)->ApplyFlags(); }
NxU32 NxShape::getFlag( NxShapeFlag Flag ) const	{ return Np(this)->Flags & Flag; }
const NxGroupsMask NxShape::getGroupsMask() const	{ return Np(this)->Mask; }
void NxShape::setGroupsMask( const NxGroupsMask& Mask )	{ Np(this)->Mask = Mask; Np(this)->ApplyFlags(); }
NxMaterialIndex NxShape::getMaterial() const		{ return Np(this)->Material; }
void NxShape::setMaterial( NxMaterialIndex Index )	{ Np(this)->Material = Index; Np(this)->ApplyMaterial(); }
// (a shape given no skin of its own reports the scene's, as PhysX 2.7's does)
NxReal NxShape::getSkinWidth() const				{ return Np(this)->SkinWidth >= 0.0f ? Np(this)->SkinWidth : GNp.Params[NX_SKIN_WIDTH]; }
void NxShape::setSkinWidth( NxReal Width )			{ Np(this)->SkinWidth = Width; Np(this)->ApplySkin(); }
NxCCDSkeleton* NxShape::getCCDSkeleton() const		{ return Np(this)->CCD; }
void NxShape::setCCDSkeleton( NxCCDSkeleton* Skeleton )	{ Np(this)->CCD = Skeleton; }
const char* NxShape::getName() const				{ return Np(this)->Name; }
void NxShape::setName( const char* Name )			{ Np(this)->Name = Name; }

void NxShape::setFlag( NxShapeFlag Flag, bool bValue )
{
	NpShape* S = Np(this);
	const NxU32 Old = S->Flags;
	S->Flags = bValue ? (S->Flags | Flag) : (S->Flags & ~(NxU32)Flag);
	if( S->Flags != Old )
	{
		S->ApplyFlags();
	}
}

void NxShape::getWorldBounds( NxBounds3& Dest ) const
{
	const NpShape* S = Np(this);
	if( S->Px )
	{
		const PxBounds3 Bounds = PxShapeExt::getWorldBounds( *S->Px, *S->Actor->Px, 1.0f );
		Dest.set( P2N(Bounds.minimum), P2N(Bounds.maximum) );
	}
	else
	{
		const NxVec3 p = P2N( S->GlobalPose().p );
		Dest.set( p, p );
	}
}

void NxShape::setLocalPose( const NxMat34& Pose )
{
	NpShape* S = Np(this);
	S->LocalPose = Pose;
	if( S->Px )
	{
		PxTransform Local = N2P(Pose);
		if( S->Type == NX_SHAPE_CAPSULE )
		{
			Local = (Local * PxTransform( CapsuleTurn() )).getNormalized();
		}
		else if( S->HeightField )
		{
			Local = Local * PxTransform( PxVec3( S->HFDesc.rowScale < 0.0f ? S->HFDesc.rowScale * (PxReal)(S->HeightField->Rows - 1) : 0.0f, 0.0f,
				S->HFDesc.columnScale < 0.0f ? S->HFDesc.columnScale * (PxReal)(S->HeightField->Columns - 1) : 0.0f ) );
		}
		S->Px->setLocalPose(Local);
	}
	else if( S->Type == NX_SHAPE_WHEEL )
	{
		static_cast<NpWheelShape*>(S)->UpdateReach();
	}
}

void NxShape::setLocalPosition( const NxVec3& Pos )	{ NxMat34 m = Np(this)->LocalPose; m.t = Pos; setLocalPose(m); }
void NxShape::setLocalOrientation( const NxMat33& Rot )	{ NxMat34 m = Np(this)->LocalPose; m.M = Rot; setLocalPose(m); }
NxMat34 NxShape::getLocalPose() const				{ return Np(this)->LocalPose; }
NxVec3 NxShape::getLocalPosition() const			{ return Np(this)->LocalPose.t; }
NxMat33 NxShape::getLocalOrientation() const		{ return Np(this)->LocalPose.M; }

NxMat34 NxShape::getGlobalPose() const
{
	const NpShape* S = Np(this);
	NxMat34 Result;
	Result.multiply( P2N( S->Actor->Px->getGlobalPose() ), S->LocalPose );
	return Result;
}

NxVec3 NxShape::getGlobalPosition() const			{ return getGlobalPose().t; }
NxMat33 NxShape::getGlobalOrientation() const		{ return getGlobalPose().M; }

void NxShape::setGlobalPose( const NxMat34& Pose )
{
	NpShape* S = Np(this);
	NxMat34 Local;
	Local.multiplyInverseRTLeft( P2N( S->Actor->Px->getGlobalPose() ), Pose );
	setLocalPose(Local);
}

void NxShape::setGlobalPosition( const NxVec3& Pos )
{
	NxMat34 Pose = getGlobalPose();
	Pose.t = Pos;
	setGlobalPose(Pose);
}

bool NxShape::raycast( const NxRay& WorldRay, NxReal MaxDist, NxU32 HintFlags, NxRaycastHit& Hit, bool bFirstHit ) const
{
	const NpShape* S = Np(this);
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
	PxRaycastHit PxHit;
	const PxU32 Count = PxGeometryQuery::raycast( N2P(WorldRay.orig), Dir, S->Px->getGeometry().any(), S->GlobalPose(), MaxDist,
		PxHitFlag::ePOSITION | PxHitFlag::eNORMAL | PxHitFlag::eDISTANCE, 1, &PxHit );
	if( !Count )
	{
		return false;
	}
	Hit.shape = const_cast<NxShape*>(this);
	Hit.worldImpact = P2N( PxHit.position );
	Hit.worldNormal = P2N( PxHit.normal );
	Hit.faceID = Hit.internalFaceID = PxHit.faceIndex;
	Hit.distance = PxHit.distance;
	Hit.u = PxHit.u;
	Hit.v = PxHit.v;
	Hit.materialIndex = S->Material;
	Hit.flags = NX_RAYCAST_SHAPE | NX_RAYCAST_IMPACT | NX_RAYCAST_NORMAL | NX_RAYCAST_DISTANCE | NX_RAYCAST_FACE_INDEX | NX_RAYCAST_MATERIAL;
	return true;
}

NxBoxShape* NxShape::isBox()							{ return Np(this)->Type == NX_SHAPE_BOX ? static_cast<NxBoxShape*>(this) : 0; }
NxSphereShape* NxShape::isSphere()						{ return Np(this)->Type == NX_SHAPE_SPHERE ? static_cast<NxSphereShape*>(this) : 0; }
NxCapsuleShape* NxShape::isCapsule()					{ return Np(this)->Type == NX_SHAPE_CAPSULE ? static_cast<NxCapsuleShape*>(this) : 0; }
NxConvexShape* NxShape::isConvexMesh()					{ return Np(this)->Type == NX_SHAPE_CONVEX ? static_cast<NxConvexShape*>(this) : 0; }
NxTriangleMeshShape* NxShape::isTriangleMesh()			{ return Np(this)->Type == NX_SHAPE_MESH ? static_cast<NxTriangleMeshShape*>(this) : 0; }
NxHeightFieldShape* NxShape::isHeightField()			{ return Np(this)->Type == NX_SHAPE_HEIGHTFIELD ? static_cast<NxHeightFieldShape*>(this) : 0; }
NxWheelShape* NxShape::isWheel()						{ return Np(this)->Type == NX_SHAPE_WHEEL ? static_cast<NxWheelShape*>(this) : 0; }
NxPlaneShape* NxShape::isPlane()						{ return Np(this)->Type == NX_SHAPE_PLANE ? static_cast<NxPlaneShape*>(this) : 0; }
const NxBoxShape* NxShape::isBox() const				{ return const_cast<NxShape*>(this)->isBox(); }
const NxSphereShape* NxShape::isSphere() const			{ return const_cast<NxShape*>(this)->isSphere(); }
const NxCapsuleShape* NxShape::isCapsule() const		{ return const_cast<NxShape*>(this)->isCapsule(); }
const NxConvexShape* NxShape::isConvexMesh() const		{ return const_cast<NxShape*>(this)->isConvexMesh(); }
const NxTriangleMeshShape* NxShape::isTriangleMesh() const	{ return const_cast<NxShape*>(this)->isTriangleMesh(); }
const NxHeightFieldShape* NxShape::isHeightField() const	{ return const_cast<NxShape*>(this)->isHeightField(); }
const NxWheelShape* NxShape::isWheel() const			{ return const_cast<NxShape*>(this)->isWheel(); }
const NxPlaneShape* NxShape::isPlane() const			{ return const_cast<NxShape*>(this)->isPlane(); }

void NxBoxShape::setDimensions( const NxVec3& HalfSides )
{
	Np(this)->Px->setGeometry( PxBoxGeometry( PxMax(HalfSides.x,1.0e-4f), PxMax(HalfSides.y,1.0e-4f), PxMax(HalfSides.z,1.0e-4f) ) );
}

NxVec3 NxBoxShape::getDimensions() const
{
	PxBoxGeometry Box;
	Np(this)->Px->getBoxGeometry(Box);
	return P2N( Box.halfExtents );
}

void NxSphereShape::setRadius( NxReal Radius )		{ Np(this)->Px->setGeometry( PxSphereGeometry( PxMax(Radius,1.0e-4f) ) ); }

NxReal NxSphereShape::getRadius() const
{
	PxSphereGeometry Sphere;
	Np(this)->Px->getSphereGeometry(Sphere);
	return Sphere.radius;
}

void NxCapsuleShape::setDimensions( NxReal Radius, NxReal Height )
{
	Np(this)->Px->setGeometry( PxCapsuleGeometry( PxMax(Radius,1.0e-4f), PxMax(Height * 0.5f,1.0e-4f) ) );
}

void NxCapsuleShape::setRadius( NxReal Radius )		{ setDimensions( Radius, getHeight() ); }
void NxCapsuleShape::setHeight( NxReal Height )		{ setDimensions( getRadius(), Height ); }

NxReal NxCapsuleShape::getRadius() const
{
	PxCapsuleGeometry Capsule;
	Np(this)->Px->getCapsuleGeometry(Capsule);
	return Capsule.radius;
}

NxReal NxCapsuleShape::getHeight() const
{
	PxCapsuleGeometry Capsule;
	Np(this)->Px->getCapsuleGeometry(Capsule);
	return Capsule.halfHeight * 2.0f;
}

NxConvexMesh& NxConvexShape::getConvexMesh()		{ return *Np(this)->Convex; }
NxTriangleMesh& NxTriangleMeshShape::getTriangleMesh()	{ return *Np(this)->TriMesh; }
NxHeightField& NxHeightFieldShape::getHeightField() const	{ return *Np(this)->HeightField; }
NxReal NxHeightFieldShape::getHeightScale() const	{ return Np(this)->HFDesc.heightScale; }
NxReal NxHeightFieldShape::getRowScale() const		{ return Np(this)->HFDesc.rowScale; }
NxReal NxHeightFieldShape::getColumnScale() const	{ return Np(this)->HFDesc.columnScale; }

bool NxHeightFieldShape::getTriangle( NxTriangle& WorldTri, NxTriangle* EdgeTri, NxU32* Flags, NxTriangleID TriangleIndex, bool bWorldSpaceTranslation, bool bWorldSpaceRotation ) const
{
	const NpShape* S = Np(this);
	if( Flags )
	{
		*Flags = 0;
	}
	PxHeightFieldGeometry Geometry;
	if( !S->Px || !S->Px->getHeightFieldGeometry(Geometry) || TriangleIndex >= Geometry.heightField->getNbRows() * Geometry.heightField->getNbColumns() * 2 )
	{
		WorldTri.verts[0].zero(); WorldTri.verts[1].zero(); WorldTri.verts[2].zero();
		return false;
	}
	PxTransform Pose = S->GlobalPose();
	if( !bWorldSpaceTranslation )
	{
		Pose.p = PxVec3(0.0f);
	}
	if( !bWorldSpaceRotation )
	{
		Pose.q = PxQuat(PxIdentity);
	}
	PxTriangle Triangle;
	PxMeshQuery::getTriangle( Geometry, Pose, TriangleIndex, Triangle );
	for( int i=0; i<3; i++ )
	{
		WorldTri.verts[i] = P2N( Triangle.verts[i] );
	}
	return true;
}

/*-----------------------------------------------------------------------------
	Actors.
-----------------------------------------------------------------------------*/

NpActor::NpActor( NpScene* InScene )
:	Scene(InScene), Px(0), Dyn(0), Group(0), ActorFlags(0), BodyFlags(0), Name(0), Compartment(0)
,	SleepLinVel(-1.0f), SleepAngVel(-1.0f), SleepDamping(0.0f), bSleepWanted(false), bSeenAsleep(false)
,	FrameForce(0.0f), FrameTorque(0.0f), FrameAccel(0.0f), FrameAngAccel(0.0f), FrameLinAcc(0.0f), FrameAngAcc(0.0f), AsleepLinVel(0.0f), AsleepAngVel(0.0f), bHasFrameForces(false), bFrameForcesTaken(false)
,	KinTarget(PxIdentity), bHasKinTarget(false)
,	Serial(InScene ? InScene->NumActorsMade : 0)
{
}

NpActor::~NpActor()
{
	for( size_t i=0; i<Shapes.size(); i++ )
	{
		delete Np( Shapes[i] );
	}
}

void NpActor::ApplyBodyFlags()
{
	if( !Dyn )
	{
		return;
	}
	Dyn->setRigidBodyFlag( PxRigidBodyFlag::eKINEMATIC, (BodyFlags & NX_BF_KINEMATIC) != 0 );
	Dyn->setActorFlag( PxActorFlag::eDISABLE_GRAVITY, (BodyFlags & NX_BF_DISABLE_GRAVITY) != 0 );
	PxRigidDynamicLockFlags Locks;
	if( BodyFlags & NX_BF_FROZEN_POS_X ) Locks |= PxRigidDynamicLockFlag::eLOCK_LINEAR_X;
	if( BodyFlags & NX_BF_FROZEN_POS_Y ) Locks |= PxRigidDynamicLockFlag::eLOCK_LINEAR_Y;
	if( BodyFlags & NX_BF_FROZEN_POS_Z ) Locks |= PxRigidDynamicLockFlag::eLOCK_LINEAR_Z;
	if( BodyFlags & NX_BF_FROZEN_ROT_X ) Locks |= PxRigidDynamicLockFlag::eLOCK_ANGULAR_X;
	if( BodyFlags & NX_BF_FROZEN_ROT_Y ) Locks |= PxRigidDynamicLockFlag::eLOCK_ANGULAR_Y;
	if( BodyFlags & NX_BF_FROZEN_ROT_Z ) Locks |= PxRigidDynamicLockFlag::eLOCK_ANGULAR_Z;
	Dyn->setRigidDynamicLockFlags(Locks);
}

void NpActor::ResetFiltering()
{
	if( Px && Px->getScene() && Px->getNbShapes() )
	{
		// (PhysX 3 wakes a body whose filtering is reset; PhysX 2 left a sleeping body asleep)
		const bool bAsleep = CanMove() && Dyn->isSleeping();
		Px->getScene()->resetFiltering(*Px);
		if( bAsleep )
		{
			Dyn->putToSleep();
		}
	}
}

/**
 * A body's world inverse inertia as PhysX 2.7 makes it when a torque is given: the turn's matrix from the mass frame's
 * quaternion, then R diag(1/I) R^T, with the products it keeps as floats rounded so and the rest from extended precision.
 */
static void NpWorldInvInertia27( const PxQuat& q, const PxVec3& InvI, double M[9] )
{
	const double x = q.x, y = q.y, z = q.z, w = q.w;
	const double Tyy = PxReal(-2.0 * y * y), Czz = -2.0 * z * z, Cxx1 = 1.0 + -2.0 * x * x;
	float R[9];
	R[0] = PxReal((1.0 + Tyy) + Czz);
	R[1] = PxReal(-2.0 * (z * w) + 2.0 * (x * y));
	R[2] = PxReal(2.0 * (w * y) + 2.0 * (x * z));
	R[3] = PxReal(2.0 * (x * y) + 2.0 * (z * w));
	R[4] = PxReal(Czz + Cxx1);
	R[5] = PxReal(-2.0 * (w * x) + 2.0 * (y * z));
	R[6] = PxReal(2.0 * (x * z) + -2.0 * (w * y));
	R[7] = PxReal(2.0 * (y * z) + 2.0 * (w * x));
	R[8] = PxReal(Cxx1 + Tyy);
	const double d0 = InvI.x, d1 = InvI.y, d2 = InvI.z;
	const double a0 = d0 * R[0], b0 = d0 * R[3], t14 = PxReal(d0 * R[6]);
	const double t10 = PxReal(d1 * R[1]), t0c = PxReal(d1 * R[4]), c1 = d1 * R[7];
	const double t08 = PxReal(d2 * R[2]), t04 = PxReal(d2 * R[5]), e2 = d2 * R[5], f2 = d2 * R[8];
	M[0] = PxReal((R[0] * a0 + R[1] * t10) + R[2] * t08);
	M[4] = PxReal((b0 * R[3] + t0c * R[4]) + e2 * R[5]);
	M[8] = PxReal((t14 * R[6] + c1 * R[7]) + f2 * R[8]);
	M[1] = M[3] = PxReal((a0 * R[3] + t10 * R[4]) + t08 * R[5]);
	M[2] = M[6] = PxReal((a0 * R[6] + t10 * R[7]) + t08 * R[8]);
	M[5] = M[7] = PxReal((b0 * R[6] + t0c * R[7]) + t04 * R[8]);
}

void NpActor::AddFrameForce( const PxVec3& Force, const PxVec3& Torque, NxForceMode Mode, bool bWakeUp )
{
	if( !CanMove() )
	{
		return;
	}
	// PhysX 2.7 turns each call into accelerations at once (the force times the inverse mass, the torque times the
	// world inverse inertia of the body's place now) and adds them to its sums, each stored as a float
	if( Mode == NX_ACCELERATION )
	{
		FrameAccel += Force;
		FrameAngAccel += Torque;
		for( int i = 0; i < 3; i++ )
		{
			FrameLinAcc[i] = PxReal(double(FrameLinAcc[i]) + double(Force[i]));
			FrameAngAcc[i] = PxReal(double(FrameAngAcc[i]) + double(Torque[i]));
		}
	}
	else
	{
		FrameForce += Force;
		FrameTorque += Torque;
		const double InvMass = Dyn->getInvMass();
		for( int i = 0; i < 3; i++ )
		{
			FrameLinAcc[i] = PxReal(double(FrameLinAcc[i]) + InvMass * double(Force[i]));
		}
		if( !Torque.isZero() )
		{
			double M[9];
			NpWorldInvInertia27( PxGetBodyMassFrame(*Dyn).q, Dyn->getMassSpaceInvInertiaTensor(), M );
			for( int i = 0; i < 3; i++ )
			{
				const double r = (double(Torque.x) * M[3 * i] + double(Torque.y) * M[3 * i + 1]) + double(Torque.z) * M[3 * i + 2];
				FrameAngAcc[i] = PxReal(double(FrameAngAcc[i]) + r);
			}
		}
	}
	if( !bHasFrameForces )
	{
		bHasFrameForces = true;
		Scene->ForceActors.push_back(this);
	}
	// (a waking force also starts the time to sleep again: a body pushed every step never falls asleep)
	if( bWakeUp )
	{
		Dyn->wakeUp();
	}
}

/**
 * Mass, inertia and centre of mass of a body from its shapes: by a density, or scaled to a total mass (the other
 * is 0). A capsule counts as PhysX 2 counted it, and so does a wheel: the recorded masses and inertias of the reference fit a
 * cylinder of the wheel's radius, as wide as that radius, where the shape is.
 */
static bool NpMassFromShapes( NpActor* Actor, NxReal Density, NxReal TotalMass )
{
	PxRigidDynamic* Dyn = Actor->Dyn;
	std::vector<PxMassProperties> Parts;
	std::vector<PxTransform> Poses;
	const PxU32 Count = Dyn->getNbShapes();
	if( Count )
	{
		std::vector<PxShape*> PxShapes(Count);
		Dyn->getShapes( &PxShapes[0], Count );
		for( PxU32 i=0; i<Count; i++ )
		{
			const NpShape* Owner = (const NpShape*)PxShapes[i]->userData;
			if( Owner && Owner->Type == NX_SHAPE_WHEEL )
			{
				// (a wheel's reach: the wheels are weighed below)
				continue;
			}
			const PxGeometryType::Enum Type = PxShapes[i]->getGeometryType();
			if( Type == PxGeometryType::eCAPSULE )
			{
				// PhysX 2.7 weighs a capsule as a cylinder of its whole length (tools/dev/physcall, "mass": mass,
				// centre and inertia of the library's answer fit that to five digits); the shape's axis is x here.
				const PxCapsuleGeometry& Capsule = PxShapes[i]->getGeometry().capsule();
				const PxReal r = Capsule.radius, Length = 2.0f * (Capsule.halfHeight + Capsule.radius);
				const PxReal m = PxPi * r * r * Length;
				const PxReal Across = m * (3.0f * r * r + Length * Length) / 12.0f;
				Parts.push_back( PxMassProperties( m, PxMat33::createDiagonal( PxVec3( 0.5f * m * r * r, Across, Across ) ), PxVec3(0.0f) ) );
				Poses.push_back( PxShapes[i]->getLocalPose() );
			}
			else if( Type == PxGeometryType::eSPHERE || Type == PxGeometryType::eBOX || Type == PxGeometryType::eCONVEXMESH )
			{
				Parts.push_back( PxMassProperties( PxShapes[i]->getGeometry().any() ) );
				Poses.push_back( PxShapes[i]->getLocalPose() );
			}
		}
	}
	for( size_t i=0; i<Actor->Wheels.size(); i++ )
	{
		// a cylinder about the suspension's axis (the shape's y), as long as the wheel's radius: PhysX 2.7 weighs a
		// wheel so whatever its travel or its steering (physcall masswheels: a wheel alone, beside a box, turned)
		const PxReal r = PxMax( Actor->Wheels[i]->Desc.radius, 1.0e-3f );
		const PxReal m = PxPi * r * r * r;
		Parts.push_back( PxMassProperties( m, PxMat33::createDiagonal( PxVec3( m * r * r / 3.0f, 0.5f * m * r * r, m * r * r / 3.0f ) ), PxVec3(0.0f) ) );
		Poses.push_back( N2P( Actor->Wheels[i]->LocalPose ) );
	}
	if( Parts.empty() )
	{
		return false;
	}
	PxMassProperties Total = PxMassProperties::sum( &Parts[0], &Poses[0], (PxU32)Parts.size() );
	if( !(Total.mass > 0.0f) )
	{
		return false;
	}
	const PxReal Scale = Density > 0.0f ? Density : (TotalMass > 0.0f ? TotalMass / Total.mass : 0.0f);
	if( !(Scale > 0.0f) )
	{
		return false;
	}
	Total = Total * Scale;
	PxQuat Orientation;
	const PxVec3 Inertia = PxMassProperties::getMassSpaceInertia( Total.inertiaTensor, Orientation );
	if( !(Inertia.x > 0.0f && Inertia.y > 0.0f && Inertia.z > 0.0f) )
	{
		return false;
	}
	Dyn->setMass( Total.mass );
	Dyn->setMassSpaceInertiaTensor( Inertia );
	Dyn->setCMassLocalPose( PxTransform( Total.centerOfMass, Orientation ) );
	return true;
}

NxActor* NxScene::createActor( const NxActorDescBase& InDesc )
{
	NpScene* S = Np(this);
	// (the engine gives the full descriptor)
	const NxActorDesc& Desc = static_cast<const NxActorDesc&>(InDesc);
	if( !S->Px || !Desc.isValid() )
	{
		return 0;
	}
	NpActor* Actor = new NpActor(S);
	const PxTransform Pose = N2P( Desc.globalPose );
	if( Desc.body )
	{
		Actor->Dyn = GNp.Physics->createRigidDynamic(Pose);
		Actor->Px = Actor->Dyn;
	}
	else
	{
		Actor->Px = GNp.Physics->createRigidStatic(Pose);
	}
	if( !Actor->Px )
	{
		delete Actor;
		return 0;
	}
	Actor->Px->userData = Actor;
	Actor->userData = Desc.userData;
	Actor->Name = Desc.name;
	Actor->Group = Desc.group;
	Actor->ActorFlags = Desc.flags;
	Actor->Compartment = Desc.compartment;
	if( Actor->Dyn )
	{
		// (before the shapes: a kinematic body may carry meshes, a free one may not)
		Actor->BodyFlags = Desc.body->flags;
		Actor->ApplyBodyFlags();
	}
	for( NxU32 i=0; i<Desc.shapes.size(); i++ )
	{
		NpShape* Shape = NpCreateShape( Actor, *Desc.shapes[i] );
		if( Shape )
		{
			Actor->Shapes.push_back(Shape);
		}
	}
	if( Actor->Dyn )
	{
		const NxBodyDesc& Body = *Desc.body;
		PxRigidDynamic* Dyn = Actor->Dyn;
		bool bMassSet = false;
		if( Body.mass > 0.0f && !Body.massSpaceInertia.isZero() )
		{
			Dyn->setMass( Body.mass );
			Dyn->setMassSpaceInertiaTensor( N2P( Body.massSpaceInertia ) );
			Dyn->setCMassLocalPose( N2P( Body.massLocalPose ) );
			bMassSet = true;
		}
		else if( Body.mass > 0.0f )
		{
			bMassSet = NpMassFromShapes( Actor, 0.0f, Body.mass );
		}
		else if( Desc.density > 0.0f )
		{
			bMassSet = NpMassFromShapes( Actor, Desc.density, 0.0f );
		}
		if( !bMassSet || !(Dyn->getMass() > 0.0f) )
		{
			Dyn->setMass( Body.mass > 0.0f ? Body.mass : 1.0f );
			Dyn->setMassSpaceInertiaTensor( PxVec3( 1.0f, 1.0f, 1.0f ) );
		}
		Dyn->setLinearDamping( Body.linearDamping > 0.0f ? Body.linearDamping : 0.0f );
		Dyn->setAngularDamping( Body.angularDamping > 0.0f ? Body.angularDamping : 0.0f );
		Dyn->setMaxAngularVelocity( Body.maxAngularVelocity > 0.0f ? Body.maxAngularVelocity : (GNp.Params[NX_MAX_ANGULAR_VELOCITY] > 0.0f ? GNp.Params[NX_MAX_ANGULAR_VELOCITY] : 7.0f) );
		Dyn->setSolverIterationCounts( Body.solverIterationCount ? Body.solverIterationCount : 4, 1 );
		if( Body.sleepEnergyThreshold >= 0.0f )
		{
			Dyn->setSleepThreshold( Body.sleepEnergyThreshold );
		}
		Actor->SleepLinVel = Body.sleepLinearVelocity;
		Actor->SleepAngVel = Body.sleepAngularVelocity;
		Actor->SleepDamping = Body.sleepDamping > 0.0f ? Body.sleepDamping : 0.0f;
		if( !(Actor->BodyFlags & NX_BF_KINEMATIC) )
		{
			Dyn->setLinearVelocity( N2P( Body.linearVelocity ) );
			Dyn->setAngularVelocity( N2P( Body.angularVelocity ) );
		}
	}
	if( Desc.dominanceGroup )
	{
		Actor->Px->setDominanceGroup( (PxDominanceGroup)(Desc.dominanceGroup & 31) );
	}
	S->Px->addActor( *Actor->Px );
	Actor->bSeenAsleep = Actor->Dyn && Actor->Dyn->isSleeping();
	S->Actors.push_back(Actor);
	S->NumActorsMade++;
	return Actor;
}

void NpScene::RemoveActorRefs( NpActor* Actor )
{
	for( size_t i=TouchBefore.size(); i-- > 0; )
	{
		if( TouchBefore[i].first == Actor || TouchBefore[i].second == Actor )
		{
			TouchBefore.erase( TouchBefore.begin() + i );
		}
	}
	for( size_t i=0; i<ForceActors.size(); i++ )
	{
		if( ForceActors[i] == Actor )
		{
			ForceActors.erase( ForceActors.begin() + i );
			break;
		}
	}
	for( size_t i=0; i<KinActors.size(); i++ )
	{
		if( KinActors[i] == Actor )
		{
			KinActors.erase( KinActors.begin() + i );
			break;
		}
	}
	WheelsForget( Actor );
	for( std::map<std::pair<NpActor*,NpActor*>,NxU32>::iterator It = ActorPairFlags.begin(); It != ActorPairFlags.end(); )
	{
		if( It->first.first == Actor || It->first.second == Actor )
		{
			ActorPairFlags.erase( It++ );
		}
		else
		{
			++It;
		}
	}
	for( size_t i=0; i<Joints.size(); i++ )
	{
		for( int a=0; a<2; a++ )
		{
			if( Joints[i]->Actors[a] == Actor )
			{
				Joints[i]->Actors[a] = 0;
			}
		}
	}
	for( size_t i=0; i<Effectors.size(); i++ )
	{
		if( Effectors[i]->Desc.body1 == Actor )
		{
			Effectors[i]->Desc.body1 = 0;
		}
		if( Effectors[i]->Desc.body2 == Actor )
		{
			Effectors[i]->Desc.body2 = 0;
		}
	}
}

void NxScene::releaseActor( NxActor& InActor )
{
	NpScene* S = Np(this);
	NpActor* Actor = Np(&InActor);
	S->RemoveActorRefs(Actor);
	for( size_t i=0; i<S->Actors.size(); i++ )
	{
		if( S->Actors[i] == Actor )
		{
			S->Actors.erase( S->Actors.begin() + i );
			break;
		}
	}
	if( Actor->Px )
	{
		Actor->Px->userData = 0;
		const PxU32 Count = Actor->Px->getNbShapes();
		if( Count )
		{
			std::vector<PxShape*> PxShapes(Count);
			Actor->Px->getShapes( &PxShapes[0], Count );
			for( PxU32 i=0; i<Count; i++ )
			{
				PxShapes[i]->userData = 0;
			}
		}
		Actor->Px->release();
	}
	delete Actor;
}

NxScene& NxActor::getScene() const					{ return *Np(this)->Scene; }
const char* NxActor::getName() const				{ return Np(this)->Name; }
void NxActor::setName( const char* Name )			{ Np(this)->Name = Name; }
NxActorGroup NxActor::getGroup() const				{ return Np(this)->Group; }
bool NxActor::isDynamic() const						{ return Np(this)->Dyn != 0; }
NxCompartment* NxActor::getCompartment() const		{ return Np(this)->Compartment; }
bool NxActor::readActorFlag( NxActorFlag Flag ) const	{ return (Np(this)->ActorFlags & Flag) != 0; }
bool NxActor::readBodyFlag( NxBodyFlag Flag ) const	{ return (Np(this)->BodyFlags & Flag) != 0; }
NxU32 NxActor::getNbShapes() const					{ return (NxU32)Np(this)->Shapes.size(); }
NxShape* const* NxActor::getShapes() const			{ const NpActor* A = Np(this); return A->Shapes.empty() ? 0 : &A->Shapes[0]; }

void NxActor::setGroup( NxActorGroup Group )
{
	NpActor* A = Np(this);
	if( A->Group != Group )
	{
		A->Group = Group;
		A->ResetFiltering();
	}
}

void NxActor::setDominanceGroup( NxDominanceGroup Group )	{ Np(this)->Px->setDominanceGroup( (PxDominanceGroup)(Group & 31) ); }
NxDominanceGroup NxActor::getDominanceGroup() const	{ return Np(this)->Px->getDominanceGroup(); }

void NxActor::raiseActorFlag( NxActorFlag Flag )
{
	NpActor* A = Np(this);
	if( !(A->ActorFlags & Flag) )
	{
		A->ActorFlags |= Flag;
		A->ResetFiltering();
	}
}

void NxActor::clearActorFlag( NxActorFlag Flag )
{
	NpActor* A = Np(this);
	if( A->ActorFlags & Flag )
	{
		A->ActorFlags &= ~(NxU32)Flag;
		A->ResetFiltering();
	}
}

void NxActor::raiseBodyFlag( NxBodyFlag Flag )
{
	NpActor* A = Np(this);
	if( A->Dyn && !(A->BodyFlags & Flag) )
	{
		A->BodyFlags |= Flag;
		A->ApplyBodyFlags();
	}
}

void NxActor::clearBodyFlag( NxBodyFlag Flag )
{
	NpActor* A = Np(this);
	if( A->Dyn && (A->BodyFlags & Flag) )
	{
		A->BodyFlags &= ~(NxU32)Flag;
		A->bHasKinTarget = false;
		A->ApplyBodyFlags();
		if( (Flag & NX_BF_KINEMATIC) && A->Px->getScene() )
		{
			A->Dyn->wakeUp();
		}
	}
}

void NxActor::saveToDesc( NxActorDescBase& Desc )
{
	NpActor* A = Np(this);
	Desc.globalPose = getGlobalPose();
	Desc.body = 0;
	Desc.density = 0.0f;
	Desc.flags = A->ActorFlags;
	Desc.group = A->Group;
	Desc.dominanceGroup = getDominanceGroup();
	Desc.userData = userData;
	Desc.name = A->Name;
	Desc.compartment = A->Compartment;
}

bool NxActor::saveBodyToDesc( NxBodyDesc& Desc )
{
	NpActor* A = Np(this);
	if( !A->Dyn )
	{
		return false;
	}
	Desc.massLocalPose = P2N( A->Dyn->getCMassLocalPose() );
	Desc.massSpaceInertia = P2N( A->Dyn->getMassSpaceInertiaTensor() );
	Desc.mass = A->Dyn->getMass();
	Desc.linearVelocity = P2N( A->Dyn->getLinearVelocity() );
	Desc.angularVelocity = P2N( A->Dyn->getAngularVelocity() );
	Desc.linearDamping = A->Dyn->getLinearDamping();
	Desc.angularDamping = A->Dyn->getAngularDamping();
	Desc.maxAngularVelocity = A->Dyn->getMaxAngularVelocity();
	Desc.flags = A->BodyFlags;
	Desc.sleepLinearVelocity = A->SleepLinVel;
	Desc.sleepAngularVelocity = A->SleepAngVel;
	Desc.sleepEnergyThreshold = A->Dyn->getSleepThreshold();
	Desc.sleepDamping = A->SleepDamping;
	PxU32 Pos = 4, Vel = 1;
	A->Dyn->getSolverIterationCounts( Pos, Vel );
	Desc.solverIterationCount = Pos;
	return true;
}

// Poses. Placing a sleeping body leaves it asleep, as PhysX 2 did.

static void NpSetPose( NpActor* A, const PxTransform& Pose )
{
	A->Px->setGlobalPose( Pose, false );
}

void NxActor::setGlobalPose( const NxMat34& Pose )	{ NpSetPose( Np(this), N2P(Pose) ); }
NxMat34 NxActor::getGlobalPose() const				{ return P2N( Np(this)->Px->getGlobalPose() ); }
NxVec3 NxActor::getGlobalPosition() const			{ return P2N( Np(this)->Px->getGlobalPose().p ); }
NxMat33 NxActor::getGlobalOrientation() const		{ return P2NRot( Np(this)->Px->getGlobalPose().q ); }
NxQuat NxActor::getGlobalOrientationQuat() const	{ return P2N( Np(this)->Px->getGlobalPose().q ); }

void NxActor::setGlobalPosition( const NxVec3& Pos )
{
	PxTransform Pose = Np(this)->Px->getGlobalPose();
	Pose.p = N2P(Pos);
	NpSetPose( Np(this), Pose );
}

void NxActor::setGlobalOrientation( const NxMat33& Rot )
{
	PxTransform Pose = Np(this)->Px->getGlobalPose();
	Pose.q = N2PRot(Rot);
	NpSetPose( Np(this), Pose );
}

void NxActor::setGlobalOrientationQuat( const NxQuat& Rot )
{
	PxTransform Pose = Np(this)->Px->getGlobalPose();
	NxQuat q = Rot;
	q.normalize();
	Pose.q = N2P(q);
	NpSetPose( Np(this), Pose );
}

static void NpMoveTo( NpActor* A, const PxTransform& Target )
{
	if( !A->IsKinematic() )
	{
		return;
	}
	A->KinTarget = Target;
	if( !A->bHasKinTarget )
	{
		A->bHasKinTarget = true;
		A->Scene->KinActors.push_back(A);
	}
}

static PxTransform NpMoveBase( NpActor* A )
{
	return A->bHasKinTarget ? A->KinTarget : A->Px->getGlobalPose();
}

void NxActor::moveGlobalPose( const NxMat34& Pose )	{ NpMoveTo( Np(this), N2P(Pose) ); }

void NxActor::moveGlobalPosition( const NxVec3& Pos )
{
	PxTransform Target = NpMoveBase( Np(this) );
	Target.p = N2P(Pos);
	NpMoveTo( Np(this), Target );
}

void NxActor::moveGlobalOrientation( const NxMat33& Rot )
{
	PxTransform Target = NpMoveBase( Np(this) );
	Target.q = N2PRot(Rot);
	NpMoveTo( Np(this), Target );
}

void NxActor::moveGlobalOrientationQuat( const NxQuat& Rot )
{
	PxTransform Target = NpMoveBase( Np(this) );
	NxQuat q = Rot;
	q.normalize();
	Target.q = N2P(q);
	NpMoveTo( Np(this), Target );
}

// Shapes after the actor was made.

NxShape* NxActor::createShape( const NxShapeDesc& Desc )
{
	NpActor* A = Np(this);
	NpShape* Shape = NpCreateShape( A, Desc );
	if( Shape )
	{
		A->Shapes.push_back(Shape);
	}
	return Shape;
}

void NxActor::releaseShape( NxShape& InShape )
{
	NpActor* A = Np(this);
	NpShape* Shape = Np(&InShape);
	for( size_t i=0; i<A->Shapes.size(); i++ )
	{
		if( A->Shapes[i] == Shape )
		{
			A->Shapes.erase( A->Shapes.begin() + i );
			break;
		}
	}
	NpWheelPairsForget( A->Scene, Shape );
	if( Shape->Type == NX_SHAPE_WHEEL )
	{
		NpWheelShape* Wheel = static_cast<NpWheelShape*>(Shape);
		for( size_t i=0; i<A->Wheels.size(); i++ )
		{
			if( A->Wheels[i] == Wheel )
			{
				A->Wheels.erase( A->Wheels.begin() + i );
				break;
			}
		}
		for( size_t i=0; i<A->Scene->Wheels.size(); i++ )
		{
			if( A->Scene->Wheels[i] == Wheel )
			{
				A->Scene->Wheels.erase( A->Scene->Wheels.begin() + i );
				break;
			}
		}
		if( Wheel->Reach )
		{
			Wheel->Reach->userData = 0;
			A->Px->detachShape( *Wheel->Reach );
			Wheel->Reach = 0;
		}
	}
	for( size_t i=0; i<A->Scene->Wheels.size(); i++ )
	{
		if( A->Scene->Wheels[i]->ContactShape == Shape )
		{
			A->Scene->Wheels[i]->ContactShape = 0;
			A->Scene->Wheels[i]->bContact = false;
		}
		if( A->Scene->Wheels[i]->LastShape == Shape )
		{
			A->Scene->Wheels[i]->LastShape = 0;
		}
		if( A->Scene->Wheels[i]->TirePlaceShape == Shape )
		{
			A->Scene->Wheels[i]->TirePlaceShape = 0;
		}
	}
	if( Shape->Px )
	{
		Shape->Px->userData = 0;
		A->Px->detachShape( *Shape->Px );
	}
	delete Shape;
}

// Mass.

NxMat34 NxActor::getCMassLocalPose() const
{
	const NpActor* A = Np(this);
	return A->Dyn ? P2N( A->Dyn->getCMassLocalPose() ) : NxMat34(true);
}

NxVec3 NxActor::getCMassLocalPosition() const		{ return getCMassLocalPose().t; }
NxMat33 NxActor::getCMassLocalOrientation() const	{ return getCMassLocalPose().M; }

NxMat34 NxActor::getCMassGlobalPose() const
{
	const NpActor* A = Np(this);
	return A->Dyn ? P2N( A->Dyn->getGlobalPose() * A->Dyn->getCMassLocalPose() ) : getGlobalPose();
}

NxVec3 NxActor::getCMassGlobalPosition() const		{ return getCMassGlobalPose().t; }
NxMat33 NxActor::getCMassGlobalOrientation() const	{ return getCMassGlobalPose().M; }

void NxActor::setCMassOffsetLocalPose( const NxMat34& Pose )
{
	NpActor* A = Np(this);
	if( A->Dyn )
	{
		A->Dyn->setCMassLocalPose( N2P(Pose) );
	}
}

void NxActor::setCMassOffsetLocalPosition( const NxVec3& Pos )
{
	NpActor* A = Np(this);
	if( A->Dyn )
	{
		PxTransform Pose = A->Dyn->getCMassLocalPose();
		Pose.p = N2P(Pos);
		A->Dyn->setCMassLocalPose(Pose);
	}
}

void NxActor::setCMassOffsetLocalOrientation( const NxMat33& Rot )
{
	NpActor* A = Np(this);
	if( A->Dyn )
	{
		PxTransform Pose = A->Dyn->getCMassLocalPose();
		Pose.q = N2PRot(Rot);
		A->Dyn->setCMassLocalPose(Pose);
	}
}

void NxActor::setCMassOffsetGlobalPosition( const NxVec3& Pos )
{
	NpActor* A = Np(this);
	if( A->Dyn )
	{
		setCMassOffsetLocalPosition( P2N( A->Dyn->getGlobalPose().transformInv( N2P(Pos) ) ) );
	}
}

void NxActor::setCMassGlobalPose( const NxMat34& Pose )
{
	// the actor is moved so that its centre of mass comes to the pose
	NpActor* A = Np(this);
	if( A->Dyn )
	{
		A->Dyn->setGlobalPose( (N2P(Pose) * A->Dyn->getCMassLocalPose().getInverse()).getNormalized() );
	}
}

void NxActor::setCMassGlobalPosition( const NxVec3& Pos )
{
	NpActor* A = Np(this);
	if( A->Dyn )
	{
		PxTransform Pose = A->Dyn->getGlobalPose();
		Pose.p += N2P(Pos) - Pose.transform( A->Dyn->getCMassLocalPose().p );
		A->Dyn->setGlobalPose(Pose);
	}
}

void NxActor::setMass( NxReal Mass )
{
	NpActor* A = Np(this);
	if( A->Dyn && Mass > 0.0f )
	{
		A->Dyn->setMass(Mass);
	}
}

NxReal NxActor::getMass() const						{ const NpActor* A = Np(this); return A->Dyn ? A->Dyn->getMass() : 0.0f; }

void NxActor::setMassSpaceInertiaTensor( const NxVec3& Inertia )
{
	NpActor* A = Np(this);
	if( A->Dyn && Inertia.x > 0.0f && Inertia.y > 0.0f && Inertia.z > 0.0f )
	{
		A->Dyn->setMassSpaceInertiaTensor( N2P(Inertia) );
	}
}

NxVec3 NxActor::getMassSpaceInertiaTensor() const
{
	const NpActor* A = Np(this);
	return A->Dyn ? P2N( A->Dyn->getMassSpaceInertiaTensor() ) : NxVec3( 0.0f, 0.0f, 0.0f );
}

static NxMat33 NpWorldInertia( const NpActor* A, bool bInverse )
{
	NxMat33 Result( NX_ZERO_MATRIX );
	if( A->Dyn )
	{
		const PxVec3 I = A->Dyn->getMassSpaceInertiaTensor();
		const NxMat33 R = P2NRot( (A->Dyn->getGlobalPose() * A->Dyn->getCMassLocalPose()).q );
		NxMat33 D( NX_ZERO_MATRIX );
		D(0,0) = bInverse ? (I.x > 0.0f ? 1.0f / I.x : 0.0f) : I.x;
		D(1,1) = bInverse ? (I.y > 0.0f ? 1.0f / I.y : 0.0f) : I.y;
		D(2,2) = bInverse ? (I.z > 0.0f ? 1.0f / I.z : 0.0f) : I.z;
		NxMat33 Rt;
		Rt.setTransposed(R);
		Result = R * D * Rt;
	}
	return Result;
}

NxMat33 NxActor::getGlobalInertiaTensor() const		{ return NpWorldInertia( Np(this), false ); }
NxMat33 NxActor::getGlobalInertiaTensorInverse() const	{ return NpWorldInertia( Np(this), true ); }

bool NxActor::updateMassFromShapes( NxReal Density, NxReal TotalMass )
{
	NpActor* A = Np(this);
	if( !A->Dyn )
	{
		return false;
	}
	return NpMassFromShapes( A, Density, TotalMass );
}

// Motion.

void NxActor::setLinearDamping( NxReal Damping )	{ NpActor* A = Np(this); if( A->Dyn ) A->Dyn->setLinearDamping( Damping > 0.0f ? Damping : 0.0f ); }
NxReal NxActor::getLinearDamping() const			{ const NpActor* A = Np(this); return A->Dyn ? A->Dyn->getLinearDamping() : 0.0f; }
void NxActor::setAngularDamping( NxReal Damping )	{ NpActor* A = Np(this); if( A->Dyn ) A->Dyn->setAngularDamping( Damping > 0.0f ? Damping : 0.0f ); }
NxReal NxActor::getAngularDamping() const			{ const NpActor* A = Np(this); return A->Dyn ? A->Dyn->getAngularDamping() : 0.0f; }
void NxActor::setMaxAngularVelocity( NxReal MaxVel )	{ NpActor* A = Np(this); if( A->Dyn && MaxVel > 0.0f ) A->Dyn->setMaxAngularVelocity(MaxVel); }
NxReal NxActor::getMaxAngularVelocity() const		{ const NpActor* A = Np(this); return A->Dyn ? A->Dyn->getMaxAngularVelocity() : 0.0f; }
void NxActor::setCCDMotionThreshold( NxReal Threshold )	{}
NxReal NxActor::getCCDMotionThreshold() const		{ return 0.0f; }

/** PhysX 2 does not count a velocity given to a body as a reason to stay awake: only one above the speed below
	which bodies sleep wakes a sleeping body, and a slower one leaves the time to sleep running. PhysX 3 wakes a
	sleeping body for any velocity but zero. True when the body is to take the velocity. */
static bool NpWakeForVelocity( NpActor* A, NxReal SpeedSquared, NxReal Threshold, NxParameter Default )
{
	if( !A->Px->getScene() )
	{
		return true;
	}
	const NxReal LimitSquared = Threshold >= 0.0f ? Threshold * Threshold : GNp.Params[Default];
	if( SpeedSquared > LimitSquared )
	{
		A->Dyn->wakeUp();
		return true;
	}
	return !A->Dyn->isSleeping();
}

void NxActor::setLinearVelocity( const NxVec3& Vel )
{
	NpActor* A = Np(this);
	if( A->CanMove() && NpWakeForVelocity( A, Vel.magnitudeSquared(), A->SleepLinVel, NX_DEFAULT_SLEEP_LIN_VEL_SQUARED ) )
	{
		A->Dyn->setLinearVelocity( N2P(Vel), false );
	}
}

void NxActor::setAngularVelocity( const NxVec3& Vel )
{
	NpActor* A = Np(this);
	if( A->CanMove() && NpWakeForVelocity( A, Vel.magnitudeSquared(), A->SleepAngVel, NX_DEFAULT_SLEEP_ANG_VEL_SQUARED ) )
	{
		A->Dyn->setAngularVelocity( N2P(Vel), false );
	}
}

NxVec3 NxActor::getLinearVelocity() const			{ const NpActor* A = Np(this); return A->Dyn ? P2N( A->Dyn->getLinearVelocity() ) : NxVec3( 0.0f, 0.0f, 0.0f ); }
NxVec3 NxActor::getAngularVelocity() const			{ const NpActor* A = Np(this); return A->Dyn ? P2N( A->Dyn->getAngularVelocity() ) : NxVec3( 0.0f, 0.0f, 0.0f ); }

void NxActor::setLinearMomentum( const NxVec3& Momentum )
{
	const NxReal Mass = getMass();
	if( Mass > 0.0f )
	{
		setLinearVelocity( Momentum / Mass );
	}
}

void NxActor::setAngularMomentum( const NxVec3& Momentum )
{
	setAngularVelocity( getGlobalInertiaTensorInverse() * Momentum );
}

NxVec3 NxActor::getLinearMomentum() const			{ return getLinearVelocity() * getMass(); }
NxVec3 NxActor::getAngularMomentum() const			{ return getGlobalInertiaTensor() * getAngularVelocity(); }

NxVec3 NxActor::getPointVelocity( const NxVec3& Point ) const
{
	const NpActor* A = Np(this);
	if( !A->Dyn )
	{
		return NxVec3( 0.0f, 0.0f, 0.0f );
	}
	return P2N( PxRigidBodyExt::getVelocityAtPos( *A->Dyn, N2P(Point) ) );
}

NxVec3 NxActor::getLocalPointVelocity( const NxVec3& Point ) const
{
	const NpActor* A = Np(this);
	return getPointVelocity( P2N( A->Px->getGlobalPose().transform( N2P(Point) ) ) );
}

// Forces. A force acts through the frame's steps; an impulse or a change of velocity acts once.

static bool NpDropsPush( const NpActor* A )
{
	return !A->CanMove();
}

/** PhysX 2.7 keeps an impulse given to a sleeping body without waking it, and adds it in the body's first step awake
	(PhysX 3.4 would drop it): the change of speed and of turning, the latter from an angular impulse or as it is */
static bool NpKeepsImpulse( NpActor* A, const PxVec3& LinVel, const PxVec3& AngImpulse, const PxVec3& AngVel, bool bWakeUp )
{
	if( bWakeUp || !A->Px->getScene() || !A->Dyn->isSleeping() )
	{
		return false;
	}
	const PxQuat R = A->Dyn->getGlobalPose().q * A->Dyn->getCMassLocalPose().q;
	const PxVec3 Local = R.rotateInv( AngImpulse ), InvI = A->Dyn->getMassSpaceInvInertiaTensor();
	A->AsleepLinVel += LinVel;
	A->AsleepAngVel += R.rotate( PxVec3( Local.x * InvI.x, Local.y * InvI.y, Local.z * InvI.z ) ) + AngVel;
	if( !A->bHasFrameForces )
	{
		A->bHasFrameForces = true;
		A->Scene->ForceActors.push_back(A);
	}
	return true;
}

static void NpAddForce( NpActor* A, const PxVec3& Force, const PxVec3* WorldPos, NxForceMode Mode, bool bWakeUp )
{
	if( NpDropsPush( A ) )
	{
		return;
	}
	PxVec3 Torque(0.0f);
	if( WorldPos )
	{
		const PxVec3 Com = A->Dyn->getGlobalPose().transform( A->Dyn->getCMassLocalPose().p );
		Torque = (*WorldPos - Com).cross(Force);
	}
	if( Mode != NX_FORCE && Mode != NX_ACCELERATION )
	{
		// (a change of speed is the impulse of the body's mass)
		const PxReal Mass = Mode == NX_IMPULSE || Mode == NX_SMOOTH_IMPULSE ? 1.0f : A->Dyn->getMass();
		if( NpKeepsImpulse( A, Force * (A->Dyn->getInvMass() * Mass), Torque * Mass, PxVec3(0.0f), bWakeUp ) )
		{
			return;
		}
	}
	switch( Mode )
	{
		case NX_FORCE:
			A->AddFrameForce( Force, Torque, NX_FORCE, bWakeUp );
			break;
		case NX_ACCELERATION:
			if( WorldPos )
			{
				// at a point: the force that gives the centre this acceleration
				A->AddFrameForce( Force * A->Dyn->getMass(), Torque * A->Dyn->getMass(), NX_FORCE, bWakeUp );
			}
			else
			{
				A->AddFrameForce( Force, Torque, NX_ACCELERATION, bWakeUp );
			}
			break;
		case NX_IMPULSE:
		case NX_SMOOTH_IMPULSE:
			if( WorldPos )
			{
				PxRigidBodyExt::addForceAtPos( *A->Dyn, Force, *WorldPos, PxForceMode::eIMPULSE, bWakeUp );
			}
			else
			{
				A->Dyn->addForce( Force, PxForceMode::eIMPULSE, bWakeUp );
			}
			break;
		default:
			if( WorldPos )
			{
				PxRigidBodyExt::addForceAtPos( *A->Dyn, Force * A->Dyn->getMass(), *WorldPos, PxForceMode::eIMPULSE, bWakeUp );
			}
			else
			{
				A->Dyn->addForce( Force, PxForceMode::eVELOCITY_CHANGE, bWakeUp );
			}
			break;
	}
}

void NxActor::addForce( const NxVec3& Force, NxForceMode Mode, bool bWakeUp )
{
	NpAddForce( Np(this), N2P(Force), 0, Mode, bWakeUp );
}

void NxActor::addLocalForce( const NxVec3& Force, NxForceMode Mode, bool bWakeUp )
{
	NpActor* A = Np(this);
	NpAddForce( A, A->Px->getGlobalPose().q.rotate( N2P(Force) ), 0, Mode, bWakeUp );
}

void NxActor::addForceAtPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode, bool bWakeUp )
{
	const PxVec3 WorldPos = N2P(Pos);
	NpAddForce( Np(this), N2P(Force), &WorldPos, Mode, bWakeUp );
}

void NxActor::addForceAtLocalPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode, bool bWakeUp )
{
	NpActor* A = Np(this);
	const PxVec3 WorldPos = A->Px->getGlobalPose().transform( N2P(Pos) );
	NpAddForce( A, N2P(Force), &WorldPos, Mode, bWakeUp );
}

void NxActor::addLocalForceAtPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode, bool bWakeUp )
{
	NpActor* A = Np(this);
	const PxVec3 WorldPos = N2P(Pos);
	NpAddForce( A, A->Px->getGlobalPose().q.rotate( N2P(Force) ), &WorldPos, Mode, bWakeUp );
}

void NxActor::addLocalForceAtLocalPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode, bool bWakeUp )
{
	NpActor* A = Np(this);
	const PxTransform Pose = A->Px->getGlobalPose();
	const PxVec3 WorldPos = Pose.transform( N2P(Pos) );
	NpAddForce( A, Pose.q.rotate( N2P(Force) ), &WorldPos, Mode, bWakeUp );
}

static void NpAddTorque( NpActor* A, const PxVec3& Torque, NxForceMode Mode, bool bWakeUp )
{
	if( NpDropsPush( A ) )
	{
		return;
	}
	if( Mode != NX_FORCE && Mode != NX_ACCELERATION )
	{
		const bool bImpulse = Mode == NX_IMPULSE || Mode == NX_SMOOTH_IMPULSE;
		if( NpKeepsImpulse( A, PxVec3(0.0f), bImpulse ? Torque : PxVec3(0.0f), bImpulse ? PxVec3(0.0f) : Torque, bWakeUp ) )
		{
			return;
		}
	}
	switch( Mode )
	{
		case NX_FORCE:
			A->AddFrameForce( PxVec3(0.0f), Torque, NX_FORCE, bWakeUp );
			break;
		case NX_ACCELERATION:
			A->AddFrameForce( PxVec3(0.0f), Torque, NX_ACCELERATION, bWakeUp );
			break;
		case NX_IMPULSE:
		case NX_SMOOTH_IMPULSE:
			A->Dyn->addTorque( Torque, PxForceMode::eIMPULSE, bWakeUp );
			break;
		default:
			A->Dyn->addTorque( Torque, PxForceMode::eVELOCITY_CHANGE, bWakeUp );
			break;
	}
}

void NxActor::addTorque( const NxVec3& Torque, NxForceMode Mode, bool bWakeUp )
{
	NpAddTorque( Np(this), N2P(Torque), Mode, bWakeUp );
}

void NxActor::addLocalTorque( const NxVec3& Torque, NxForceMode Mode, bool bWakeUp )
{
	NpActor* A = Np(this);
	NpAddTorque( A, A->Px->getGlobalPose().q.rotate( N2P(Torque) ), Mode, bWakeUp );
}

// Sleep.

bool NxActor::isSleeping() const
{
	const NpActor* A = Np(this);
	return A->Dyn ? (A->Px->getScene() ? A->bSeenAsleep : true) : true;
}

bool NxActor::isGroupSleeping() const				{ return isSleeping(); }
NxReal NxActor::getSleepLinearVelocity() const		{ return Np(this)->SleepLinVel; }
void NxActor::setSleepLinearVelocity( NxReal Threshold )	{ Np(this)->SleepLinVel = Threshold; }
NxReal NxActor::getSleepAngularVelocity() const		{ return Np(this)->SleepAngVel; }
void NxActor::setSleepAngularVelocity( NxReal Threshold )	{ Np(this)->SleepAngVel = Threshold; }
NxReal NxActor::getSleepEnergyThreshold() const		{ const NpActor* A = Np(this); return A->Dyn ? A->Dyn->getSleepThreshold() : 0.0f; }

void NxActor::setSleepEnergyThreshold( NxReal Threshold )
{
	NpActor* A = Np(this);
	if( A->Dyn && Threshold >= 0.0f )
	{
		A->Dyn->setSleepThreshold(Threshold);
	}
}

void NxActor::wakeUp( NxReal WakeCounterValue )
{
	NpActor* A = Np(this);
	A->bSleepWanted = false;
	if( A->CanMove() && A->Px->getScene() )
	{
		A->Dyn->wakeUp();
		if( WakeCounterValue > 0.0f )
		{
			A->Dyn->setWakeCounter(WakeCounterValue);
		}
	}
}

void NxActor::putToSleep()
{
	NpActor* A = Np(this);
	if( A->CanMove() && A->Px->getScene() && !A->Dyn->isSleeping() )
	{
		A->bSleepWanted = true;
	}
}

void NxActor::setSolverIterationCount( NxU32 Count )
{
	NpActor* A = Np(this);
	if( A->Dyn && Count )
	{
		A->Dyn->setSolverIterationCounts( Count, 1 );
	}
}

NxU32 NxActor::getSolverIterationCount() const
{
	const NpActor* A = Np(this);
	PxU32 Pos = 4, Vel = 1;
	if( A->Dyn )
	{
		A->Dyn->getSolverIterationCounts( Pos, Vel );
	}
	return Pos;
}

void NxActor::recomputeAdaptiveForceCounters()
{
}
