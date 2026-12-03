/*=============================================================================
	NxCompat.h: the part of the PhysX 2 ("Nx") programming interface the engine uses, given by PhysX 3.4.

	The engine's physics code was written for AGEIA's PhysX 2.7, which exists as binaries for Windows only. This
	header declares the classes, descriptors and constants that code names; Source/NxCompat/Src implements them
	over NVIDIA's open PhysX 3.4 (Thirdparty/PhysX34). Nothing here is AGEIA's text: the names and signatures are
	what the engine's calls require, the values of the constants are this layer's own.

	The implementation is compiled apart from the engine (PhysX's own flags, none of the engine's headers), so
	every type declared here must have one layout under both: no 64-bit members.

	Left out: cloth and fluids (NX_DISABLE_CLOTH, NX_DISABLE_FLUIDS), hardware scenes, the remote debugger,
	visualization. See docs/porting/analysis/physx-layer.md.
=============================================================================*/

#ifndef NX_COMPAT_H
#define NX_COMPAT_H

#include <stddef.h>
#include <string.h>
#include <math.h>
#include <float.h>

// The version the engine stamps on physics data the layer cooks: no package has this one. The retail game's
// packages carry PhysX 2.7.3's, whose hulls the layer reads as they are; their other cooked data the engine cooks
// again when it loads.
#define NX_PHYSICS_SDK_VERSION		0x03040000
#define NX_PHYSICS_SDK_VERSION_27	0x02070300

#ifndef NX_DISABLE_FLUIDS
#define NX_DISABLE_FLUIDS 1
#endif
#ifndef NX_DISABLE_CLOTH
#define NX_DISABLE_CLOTH 0
#endif

typedef unsigned char	NxU8;
typedef unsigned short	NxU16;
typedef unsigned int	NxU32;
typedef signed char		NxI8;
typedef short			NxI16;
typedef int				NxI32;
typedef float			NxF32;
typedef double			NxF64;
typedef float			NxReal;
typedef NxU16			NxMaterialIndex;
typedef NxU16			NxCollisionGroup;
typedef NxU16			NxActorGroup;
typedef NxU16			NxDominanceGroup;
typedef NxU32			NxTriangleID;
typedef NxU32			NxSubmeshIndex;

static const NxReal NxPi		= 3.14159265358979323846f;
static const NxReal NxHalfPi	= 1.57079632679489661923f;
static const NxReal NxTwoPi		= 6.28318530717958647692f;
#define NX_MAX_REAL		FLT_MAX
#define NX_MAX_F32		FLT_MAX
#define NX_MAX_U32		0xffffffffu
#define NX_MAX_U16		0xffffu
#define NX_NULL			0
#define NX_INLINE		inline
#define NX_ASSERT(x)

class NxMath
{
public:
	static NxReal abs( NxReal a )					{ return ::fabsf(a); }
	static NxReal sqrt( NxReal a )					{ return ::sqrtf(a); }
	static NxReal recipSqrt( NxReal a )				{ return 1.0f / ::sqrtf(a); }
	static NxReal sin( NxReal a )					{ return ::sinf(a); }
	static NxReal cos( NxReal a )					{ return ::cosf(a); }
	static NxReal tan( NxReal a )					{ return ::tanf(a); }
	static NxReal asin( NxReal a )					{ return ::asinf(a); }
	static NxReal acos( NxReal a )					{ return ::acosf(a); }
	static NxReal atan( NxReal a )					{ return ::atanf(a); }
	static NxReal atan2( NxReal a, NxReal b )		{ return ::atan2f(a,b); }
	static NxReal pow( NxReal a, NxReal b )			{ return ::powf(a,b); }
	static NxReal exp( NxReal a )					{ return ::expf(a); }
	static NxReal floor( NxReal a )					{ return ::floorf(a); }
	static NxReal ceil( NxReal a )					{ return ::ceilf(a); }
	static NxReal sign( NxReal a )					{ return a >= 0.0f ? 1.0f : -1.0f; }
	static NxReal max( NxReal a, NxReal b )			{ return a > b ? a : b; }
	static NxReal min( NxReal a, NxReal b )			{ return a < b ? a : b; }
	static NxI32 max( NxI32 a, NxI32 b )			{ return a > b ? a : b; }
	static NxI32 min( NxI32 a, NxI32 b )			{ return a < b ? a : b; }
	static NxU32 max( NxU32 a, NxU32 b )			{ return a > b ? a : b; }
	static NxU32 min( NxU32 a, NxU32 b )			{ return a < b ? a : b; }
	static NxReal clamp( NxReal v, NxReal hi, NxReal low )	{ return v > hi ? hi : (v < low ? low : v); }
	static bool isFinite( NxReal a )				{ return a == a && a <= FLT_MAX && a >= -FLT_MAX; }
	static bool equals( NxReal a, NxReal b, NxReal eps )	{ return ::fabsf(a - b) < eps; }
	static NxReal degToRad( NxReal a )				{ return a * 0.01745329251994329547f; }
	static NxReal radToDeg( NxReal a )				{ return a * 57.29577951308232286465f; }
};

/*-----------------------------------------------------------------------------
	Vectors, quaternions, matrices.
-----------------------------------------------------------------------------*/

class NxVec3
{
public:
	NxReal x, y, z;

	NxVec3() {}
	explicit NxVec3( NxReal a ) : x(a), y(a), z(a) {}
	NxVec3( NxReal InX, NxReal InY, NxReal InZ ) : x(InX), y(InY), z(InZ) {}
	explicit NxVec3( const NxReal* v ) : x(v[0]), y(v[1]), z(v[2]) {}

	const NxReal* get() const						{ return &x; }
	NxReal* get()									{ return &x; }
	void get( NxF32* v ) const						{ v[0] = x; v[1] = y; v[2] = z; }
	// (indexing past x from x's own address lets an optimizer drop the reads of y and z: through the whole object)
	NxReal& operator[]( int i )						{ return reinterpret_cast<NxReal*>(this)[i]; }
	NxReal operator[]( int i ) const				{ return reinterpret_cast<const NxReal*>(this)[i]; }

	void set( NxReal InX, NxReal InY, NxReal InZ )	{ x = InX; y = InY; z = InZ; }
	void set( const NxVec3& v )						{ x = v.x; y = v.y; z = v.z; }
	void set( const NxReal* v )						{ x = v[0]; y = v[1]; z = v[2]; }
	void set( NxReal a )							{ x = y = z = a; }
	void zero()										{ x = y = z = 0.0f; }
	bool isZero() const								{ return x == 0.0f && y == 0.0f && z == 0.0f; }
	bool isFinite() const							{ return NxMath::isFinite(x) && NxMath::isFinite(y) && NxMath::isFinite(z); }
	void setNegative( const NxVec3& v )				{ x = -v.x; y = -v.y; z = -v.z; }
	void setNegative()								{ x = -x; y = -y; z = -z; }

	NxReal dot( const NxVec3& v ) const				{ return x * v.x + y * v.y + z * v.z; }
	NxVec3 cross( const NxVec3& v ) const			{ return NxVec3( y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x ); }
	void cross( const NxVec3& a, const NxVec3& b )	{ const NxVec3 r = a.cross(b); *this = r; }
	NxReal magnitudeSquared() const					{ return x * x + y * y + z * z; }
	NxReal magnitude() const						{ return ::sqrtf( x * x + y * y + z * z ); }
	NxReal distance( const NxVec3& v ) const		{ return (*this - v).magnitude(); }
	NxReal distanceSquared( const NxVec3& v ) const	{ return (*this - v).magnitudeSquared(); }
	NxReal normalize()
	{
		const NxReal m = magnitude();
		if( m != 0.0f )
		{
			const NxReal r = 1.0f / m;
			x *= r; y *= r; z *= r;
		}
		return m;
	}
	void setMagnitude( NxReal Length )
	{
		const NxReal m = magnitude();
		if( m != 0.0f )
		{
			const NxReal r = Length / m;
			x *= r; y *= r; z *= r;
		}
	}
	void multiply( NxReal s, const NxVec3& a )		{ x = a.x * s; y = a.y * s; z = a.z * s; }
	void arrayMultiply( const NxVec3& a, const NxVec3& b )	{ x = a.x * b.x; y = a.y * b.y; z = a.z * b.z; }
	void add( const NxVec3& a, const NxVec3& b )	{ x = a.x + b.x; y = a.y + b.y; z = a.z + b.z; }
	void subtract( const NxVec3& a, const NxVec3& b )	{ x = a.x - b.x; y = a.y - b.y; z = a.z - b.z; }
	void max( const NxVec3& v )						{ if( v.x > x ) x = v.x; if( v.y > y ) y = v.y; if( v.z > z ) z = v.z; }
	void min( const NxVec3& v )						{ if( v.x < x ) x = v.x; if( v.y < y ) y = v.y; if( v.z < z ) z = v.z; }
	bool equals( const NxVec3& v, NxReal eps ) const	{ return NxMath::equals(x,v.x,eps) && NxMath::equals(y,v.y,eps) && NxMath::equals(z,v.z,eps); }

	NxVec3 operator-() const						{ return NxVec3( -x, -y, -z ); }
	NxVec3 operator+( const NxVec3& v ) const		{ return NxVec3( x + v.x, y + v.y, z + v.z ); }
	NxVec3 operator-( const NxVec3& v ) const		{ return NxVec3( x - v.x, y - v.y, z - v.z ); }
	NxVec3 operator*( NxReal f ) const				{ return NxVec3( x * f, y * f, z * f ); }
	NxVec3 operator/( NxReal f ) const				{ const NxReal r = 1.0f / f; return NxVec3( x * r, y * r, z * r ); }
	NxVec3& operator+=( const NxVec3& v )			{ x += v.x; y += v.y; z += v.z; return *this; }
	NxVec3& operator-=( const NxVec3& v )			{ x -= v.x; y -= v.y; z -= v.z; return *this; }
	NxVec3& operator*=( NxReal f )					{ x *= f; y *= f; z *= f; return *this; }
	NxVec3& operator/=( NxReal f )					{ const NxReal r = 1.0f / f; x *= r; y *= r; z *= r; return *this; }
	bool operator==( const NxVec3& v ) const		{ return x == v.x && y == v.y && z == v.z; }
	bool operator!=( const NxVec3& v ) const		{ return x != v.x || y != v.y || z != v.z; }
	/** the dot product */
	NxReal operator|( const NxVec3& v ) const		{ return dot(v); }
	/** the cross product */
	NxVec3 operator^( const NxVec3& v ) const		{ return cross(v); }
};
inline NxVec3 operator*( NxReal f, const NxVec3& v )	{ return NxVec3( v.x * f, v.y * f, v.z * f ); }

class NxMat33;

class NxQuat
{
public:
	NxReal x, y, z, w;

	NxQuat() {}
	NxQuat( const NxVec3& v, NxReal InW ) : x(v.x), y(v.y), z(v.z), w(InW) {}
	/** from an angle in degrees about an axis */
	NxQuat( NxReal AngleDegrees, const NxVec3& Axis )	{ fromAngleAxis( AngleDegrees, Axis ); }
	inline explicit NxQuat( const NxMat33& m );

	void id()										{ x = y = z = 0.0f; w = 1.0f; }
	void zero()										{ x = y = z = w = 0.0f; }
	void setXYZW( NxReal InX, NxReal InY, NxReal InZ, NxReal InW )	{ x = InX; y = InY; z = InZ; w = InW; }
	void setWXYZ( NxReal InW, NxReal InX, NxReal InY, NxReal InZ )	{ x = InX; y = InY; z = InZ; w = InW; }
	void setx( NxReal d ) { x = d; }
	void sety( NxReal d ) { y = d; }
	void setz( NxReal d ) { z = d; }
	void setw( NxReal d ) { w = d; }
	void getXYZW( NxF32* v ) const					{ v[0] = x; v[1] = y; v[2] = z; v[3] = w; }
	bool isFinite() const							{ return NxMath::isFinite(x) && NxMath::isFinite(y) && NxMath::isFinite(z) && NxMath::isFinite(w); }
	void fromAngleAxis( NxReal AngleDegrees, const NxVec3& Axis )
	{
		NxVec3 a = Axis;
		a.normalize();
		const NxReal Half = NxMath::degToRad( AngleDegrees * 0.5f );
		const NxReal s = ::sinf(Half);
		x = a.x * s; y = a.y * s; z = a.z * s; w = ::cosf(Half);
	}
	/** from an angle in radians about an axis of unit length */
	void fromAngleAxisFast( NxReal AngleRadians, const NxVec3& Axis )
	{
		const NxReal s = ::sinf( AngleRadians * 0.5f );
		x = Axis.x * s; y = Axis.y * s; z = Axis.z * s; w = ::cosf( AngleRadians * 0.5f );
	}
	NxReal getAngle() const							{ return ::acosf(w) * 2.0f; }
	void getAngleAxis( NxReal& AngleDegrees, NxVec3& Axis ) const
	{
		AngleDegrees = NxMath::radToDeg( ::acosf(w) * 2.0f );
		const NxReal sa = ::sqrtf( 1.0f - w * w );
		if( sa != 0.0f )
		{
			Axis.set( x / sa, y / sa, z / sa );
		}
		else
		{
			Axis.set( 1.0f, 0.0f, 0.0f );
		}
	}
	NxReal magnitudeSquared() const					{ return x * x + y * y + z * z + w * w; }
	NxReal magnitude() const						{ return ::sqrtf( magnitudeSquared() ); }
	NxReal dot( const NxQuat& q ) const				{ return x * q.x + y * q.y + z * q.z + w * q.w; }
	void normalize()
	{
		const NxReal m = magnitude();
		if( m != 0.0f )
		{
			const NxReal r = 1.0f / m;
			x *= r; y *= r; z *= r; w *= r;
		}
	}
	void conjugate()								{ x = -x; y = -y; z = -z; }
	void invert()									{ conjugate(); }
	void negate()									{ x = -x; y = -y; z = -z; w = -w; }
	/** this = left * right */
	void multiply( const NxQuat& l, const NxQuat& r )
	{
		const NxReal a = l.w * r.w - l.x * r.x - l.y * r.y - l.z * r.z;
		const NxReal b = l.w * r.x + r.w * l.x + l.y * r.z - r.y * l.z;
		const NxReal c = l.w * r.y + r.w * l.y + l.z * r.x - r.z * l.x;
		const NxReal d = l.w * r.z + r.w * l.z + l.x * r.y - r.x * l.y;
		w = a; x = b; y = c; z = d;
	}
	NxQuat operator*( const NxQuat& r ) const		{ NxQuat q; q.multiply( *this, r ); return q; }
	NxQuat& operator*=( const NxQuat& r )			{ const NxQuat l = *this; multiply( l, r ); return *this; }
	void rotate( NxVec3& v ) const
	{
		const NxVec3 q( x, y, z );
		const NxVec3 t = q.cross(v) * 2.0f;
		v = v + t * w + q.cross(t);
	}
	const NxVec3 rot( const NxVec3& v ) const		{ NxVec3 r = v; rotate(r); return r; }
	const NxVec3 invRot( const NxVec3& v ) const	{ NxQuat c = *this; c.conjugate(); return c.rot(v); }
	void inverseRotate( NxVec3& v ) const			{ v = invRot(v); }
	const NxVec3 transform( const NxVec3& v, const NxVec3& p ) const	{ return rot(v) + p; }
	void slerp( NxReal t, const NxQuat& Left, const NxQuat& Right )
	{
		NxReal Cosine = Left.dot(Right);
		NxReal Sign = 1.0f;
		if( Cosine < 0.0f )
		{
			Cosine = -Cosine;
			Sign = -1.0f;
		}
		const NxReal Sine = 1.0f - Cosine * Cosine;
		if( Sine >= 1.0e-12f )
		{
			const NxReal s = ::sqrtf(Sine);
			const NxReal Angle = ::atan2f( s, Cosine );
			const NxReal r = 1.0f / s;
			const NxReal l = ::sinf( Angle * (1.0f - t) ) * r;
			const NxReal h = ::sinf( Angle * t ) * r * Sign;
			x = Left.x * l + Right.x * h; y = Left.y * l + Right.y * h; z = Left.z * l + Right.z * h; w = Left.w * l + Right.w * h;
		}
		else
		{
			*this = Left;
		}
	}
};

/** How a matrix of nine numbers is laid out. */
enum NxMatrixType
{
	NX_ZERO_MATRIX,
	NX_IDENTITY_MATRIX
};

/** A rotation matrix; M(row,column). */
class NxMat33
{
public:
	NxReal m[3][3];

	NxMat33() {}
	NxMat33( NxMatrixType Type )					{ if( Type == NX_IDENTITY_MATRIX ) id(); else zero(); }
	NxMat33( const NxVec3& Row0, const NxVec3& Row1, const NxVec3& Row2 )	{ setRow(0,Row0); setRow(1,Row1); setRow(2,Row2); }
	explicit NxMat33( const NxQuat& q )				{ fromQuat(q); }

	NxReal& operator()( int Row, int Col )			{ return m[Row][Col]; }
	NxReal operator()( int Row, int Col ) const		{ return m[Row][Col]; }
	void id()										{ zero(); m[0][0] = m[1][1] = m[2][2] = 1.0f; }
	void zero()										{ memset( m, 0, sizeof(m) ); }
	void setRow( int Row, const NxVec3& v )			{ m[Row][0] = v.x; m[Row][1] = v.y; m[Row][2] = v.z; }
	void setColumn( int Col, const NxVec3& v )		{ m[0][Col] = v.x; m[1][Col] = v.y; m[2][Col] = v.z; }
	void getRow( int Row, NxVec3& v ) const			{ v.set( m[Row][0], m[Row][1], m[Row][2] ); }
	void getColumn( int Col, NxVec3& v ) const		{ v.set( m[0][Col], m[1][Col], m[2][Col] ); }
	NxVec3 getRow( int Row ) const					{ return NxVec3( m[Row][0], m[Row][1], m[Row][2] ); }
	NxVec3 getColumn( int Col ) const				{ return NxVec3( m[0][Col], m[1][Col], m[2][Col] ); }
	void setRowMajor( const NxF32* d )				{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) m[r][c] = d[r * 3 + c]; }
	void setColumnMajor( const NxF32* d )			{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) m[r][c] = d[c * 3 + r]; }
	void getRowMajor( NxF32* d ) const				{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) d[r * 3 + c] = m[r][c]; }
	void getColumnMajor( NxF32* d ) const			{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) d[c * 3 + r] = m[r][c]; }
	/** rows of a 4-wide array */
	void setRowMajorStride4( const NxF32* d )		{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) m[r][c] = d[r * 4 + c]; }
	void setColumnMajorStride4( const NxF32* d )	{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) m[r][c] = d[c * 4 + r]; }
	void getRowMajorStride4( NxF32* d ) const		{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) d[r * 4 + c] = m[r][c]; }
	void getColumnMajorStride4( NxF32* d ) const	{ for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) d[c * 4 + r] = m[r][c]; }
	bool isIdentity() const
	{
		for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) if( m[r][c] != (r == c ? 1.0f : 0.0f) ) return false;
		return true;
	}
	bool isFinite() const
	{
		for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) if( !NxMath::isFinite(m[r][c]) ) return false;
		return true;
	}
	void setTransposed( const NxMat33& o )
	{
		NxMat33 t;
		for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) t.m[r][c] = o.m[c][r];
		*this = t;
	}
	void setTransposed()							{ const NxMat33 o = *this; setTransposed(o); }
	NxReal determinant() const
	{
		return	m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
			-	m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
			+	m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	}
	bool getInverse( NxMat33& Dest ) const
	{
		const NxReal d = determinant();
		if( d == 0.0f )
		{
			return false;
		}
		const NxReal r = 1.0f / d;
		NxMat33 t;
		t.m[0][0] =  (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * r;
		t.m[0][1] = -(m[0][1] * m[2][2] - m[0][2] * m[2][1]) * r;
		t.m[0][2] =  (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * r;
		t.m[1][0] = -(m[1][0] * m[2][2] - m[1][2] * m[2][0]) * r;
		t.m[1][1] =  (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * r;
		t.m[1][2] = -(m[0][0] * m[1][2] - m[0][2] * m[1][0]) * r;
		t.m[2][0] =  (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * r;
		t.m[2][1] = -(m[0][0] * m[2][1] - m[0][1] * m[2][0]) * r;
		t.m[2][2] =  (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * r;
		Dest = t;
		return true;
	}
	void fromQuat( const NxQuat& q )
	{
		const NxReal x = q.x, y = q.y, z = q.z, w = q.w;
		m[0][0] = 1.0f - y * y * 2.0f - z * z * 2.0f;	m[0][1] = x * y * 2.0f - w * z * 2.0f;			m[0][2] = x * z * 2.0f + w * y * 2.0f;
		m[1][0] = x * y * 2.0f + w * z * 2.0f;			m[1][1] = 1.0f - x * x * 2.0f - z * z * 2.0f;	m[1][2] = y * z * 2.0f - w * x * 2.0f;
		m[2][0] = x * z * 2.0f - w * y * 2.0f;			m[2][1] = y * z * 2.0f + w * x * 2.0f;			m[2][2] = 1.0f - x * x * 2.0f - y * y * 2.0f;
	}
	void toQuat( NxQuat& q ) const
	{
		const NxReal tr = m[0][0] + m[1][1] + m[2][2];
		if( tr >= 0.0f )
		{
			NxReal s = ::sqrtf( tr + 1.0f );
			q.w = 0.5f * s;
			s = 0.5f / s;
			q.x = (m[2][1] - m[1][2]) * s; q.y = (m[0][2] - m[2][0]) * s; q.z = (m[1][0] - m[0][1]) * s;
		}
		else
		{
			int i = 0;
			if( m[1][1] > m[0][0] ) i = 1;
			if( m[2][2] > m[i][i] ) i = 2;
			const int j = (i + 1) % 3, k = (i + 2) % 3;
			NxReal s = ::sqrtf( m[i][i] - m[j][j] - m[k][k] + 1.0f );
			NxReal v[3];
			v[i] = 0.5f * s;
			s = 0.5f / s;
			v[j] = (m[j][i] + m[i][j]) * s;
			v[k] = (m[k][i] + m[i][k]) * s;
			q.w = (m[k][j] - m[j][k]) * s;
			q.x = v[0]; q.y = v[1]; q.z = v[2];
		}
	}
	void rotX( NxReal a )	{ const NxReal c = ::cosf(a), s = ::sinf(a); id(); m[1][1] = m[2][2] = c; m[1][2] = -s; m[2][1] = s; }
	void rotY( NxReal a )	{ const NxReal c = ::cosf(a), s = ::sinf(a); id(); m[0][0] = m[2][2] = c; m[0][2] = s; m[2][0] = -s; }
	void rotZ( NxReal a )	{ const NxReal c = ::cosf(a), s = ::sinf(a); id(); m[0][0] = m[1][1] = c; m[0][1] = -s; m[1][0] = s; }
	/** Dest = this * Src */
	void multiply( const NxVec3& Src, NxVec3& Dest ) const
	{
		const NxVec3 v = Src;
		Dest.set( m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z, m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z );
	}
	/** Dest = transpose(this) * Src */
	void multiplyByTranspose( const NxVec3& Src, NxVec3& Dest ) const
	{
		const NxVec3 v = Src;
		Dest.set( m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z, m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z, m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z );
	}
	/** this = Left * Right */
	void multiply( const NxMat33& Left, const NxMat33& Right )
	{
		NxMat33 t;
		for( int r=0; r<3; r++ ) for( int c=0; c<3; c++ ) t.m[r][c] = Left.m[r][0] * Right.m[0][c] + Left.m[r][1] * Right.m[1][c] + Left.m[r][2] * Right.m[2][c];
		*this = t;
	}
	NxVec3 operator*( const NxVec3& v ) const		{ NxVec3 r; multiply( v, r ); return r; }
	NxVec3 operator%( const NxVec3& v ) const		{ NxVec3 r; multiplyByTranspose( v, r ); return r; }
	NxMat33 operator*( const NxMat33& o ) const		{ NxMat33 r; r.multiply( *this, o ); return r; }
	NxMat33 operator*( NxReal s ) const				{ NxMat33 r = *this; for( int i=0; i<3; i++ ) for( int j=0; j<3; j++ ) r.m[i][j] *= s; return r; }
	NxMat33& operator*=( const NxMat33& o )			{ const NxMat33 l = *this; multiply( l, o ); return *this; }
};
inline NxQuat::NxQuat( const NxMat33& m )	{ m.toQuat(*this); }

/** A rotation and a translation. */
class NxMat34
{
public:
	NxMat33	M;
	NxVec3	t;

	NxMat34() {}
	explicit NxMat34( bool bInit )					{ if( bInit ) id(); }
	NxMat34( const NxMat33& Rot, const NxVec3& Trans ) : M(Rot), t(Trans) {}

	void id()										{ M.id(); t.zero(); }
	void zero()										{ M.zero(); t.zero(); }
	bool isIdentity() const							{ return M.isIdentity() && t.isZero(); }
	bool isFinite() const							{ return M.isFinite() && t.isFinite(); }
	/** Dest = this * Src */
	void multiply( const NxVec3& Src, NxVec3& Dest ) const	{ NxVec3 r; M.multiply( Src, r ); Dest = r + t; }
	/** Dest = inverse(this) * Src, for a matrix whose M is a rotation */
	void multiplyByInverseRT( const NxVec3& Src, NxVec3& Dest ) const	{ const NxVec3 d = Src - t; M.multiplyByTranspose( d, Dest ); }
	/** this = Left * Right */
	void multiply( const NxMat34& Left, const NxMat34& Right )
	{
		NxVec3 s;
		Left.M.multiply( Right.t, s );
		const NxVec3 NewT = s + Left.t;
		M.multiply( Left.M, Right.M );
		t = NewT;
	}
	/** this = inverse(Left) * Right, for a Left whose M is a rotation */
	void multiplyInverseRTLeft( const NxMat34& Left, const NxMat34& Right )
	{
		NxMat33 Inv;
		Inv.setTransposed( Left.M );
		NxVec3 s;
		Inv.multiply( Right.t - Left.t, s );
		M.multiply( Inv, Right.M );
		t = s;
	}
	bool getInverse( NxMat34& Dest ) const
	{
		NxMat33 Inv;
		if( !M.getInverse(Inv) )
		{
			return false;
		}
		NxVec3 s;
		Inv.multiply( t, s );
		Dest.M = Inv;
		Dest.t = -s;
		return true;
	}
	bool getInverseRT( NxMat34& Dest ) const
	{
		NxMat33 Inv;
		Inv.setTransposed(M);
		NxVec3 s;
		Inv.multiply( t, s );
		Dest.M = Inv;
		Dest.t = -s;
		return true;
	}
	/** sixteen numbers, a column after the other, as OpenGL has them */
	void getColumnMajor44( NxF32* d ) const
	{
		M.getColumnMajorStride4(d);
		d[3] = d[7] = d[11] = 0.0f;
		d[12] = t.x; d[13] = t.y; d[14] = t.z; d[15] = 1.0f;
	}
	void setColumnMajor44( const NxF32* d )
	{
		M.setColumnMajorStride4(d);
		t.set( d[12], d[13], d[14] );
	}
	void getRowMajor44( NxF32* d ) const
	{
		M.getRowMajorStride4(d);
		d[3] = t.x; d[7] = t.y; d[11] = t.z;
		d[12] = d[13] = d[14] = 0.0f; d[15] = 1.0f;
	}
	void setRowMajor44( const NxF32* d )
	{
		M.setRowMajorStride4(d);
		t.set( d[3], d[7], d[11] );
	}
	NxVec3 operator*( const NxVec3& v ) const		{ NxVec3 r; multiply( v, r ); return r; }
	NxVec3 operator%( const NxVec3& v ) const		{ NxVec3 r; multiplyByInverseRT( v, r ); return r; }
	NxMat34 operator*( const NxMat34& o ) const		{ NxMat34 r; r.multiply( *this, o ); return r; }
};

class NxBounds3
{
public:
	NxVec3 min, max;

	NxBounds3()										{ setEmpty(); }
	void setEmpty()									{ min.set( NX_MAX_REAL, NX_MAX_REAL, NX_MAX_REAL ); max.set( -NX_MAX_REAL, -NX_MAX_REAL, -NX_MAX_REAL ); }
	bool isEmpty() const							{ return min.x > max.x || min.y > max.y || min.z > max.z; }
	void set( const NxVec3& InMin, const NxVec3& InMax )	{ min = InMin; max = InMax; }
	void set( NxReal x0, NxReal y0, NxReal z0, NxReal x1, NxReal y1, NxReal z1 )	{ min.set(x0,y0,z0); max.set(x1,y1,z1); }
	void include( const NxVec3& v )					{ min.min(v); max.max(v); }
	void combine( const NxBounds3& b )				{ min.min(b.min); max.max(b.max); }
	void getCenter( NxVec3& c ) const				{ c = (min + max) * 0.5f; }
	void getDimensions( NxVec3& d ) const			{ d = max - min; }
	void getExtents( NxVec3& e ) const				{ e = (max - min) * 0.5f; }
	void setCenterExtents( const NxVec3& c, const NxVec3& e )	{ min = c - e; max = c + e; }
	bool intersects( const NxBounds3& b ) const
	{
		return !( b.min.x > max.x || min.x > b.max.x || b.min.y > max.y || min.y > b.max.y || b.min.z > max.z || min.z > b.max.z );
	}
	bool contain( const NxVec3& v ) const
	{
		return !( v.x < min.x || v.x > max.x || v.y < min.y || v.y > max.y || v.z < min.z || v.z > max.z );
	}
};

class NxRay
{
public:
	NxVec3 orig, dir;
	NxRay() {}
	NxRay( const NxVec3& InOrig, const NxVec3& InDir ) : orig(InOrig), dir(InDir) {}
};

class NxTriangle
{
public:
	NxVec3 verts[3];
};

/** A growable array, as the descriptors hold their shapes. */
template<class T> class NxArray
{
public:
	NxArray() : Data(0), Count(0), Capacity(0) {}
	NxArray( const NxArray& o ) : Data(0), Count(0), Capacity(0)	{ *this = o; }
	~NxArray()										{ ::operator delete(Data); }
	NxArray& operator=( const NxArray& o )
	{
		if( this != &o )
		{
			clear();
			reserve(o.Count);
			for( NxU32 i=0; i<o.Count; i++ )
			{
				Data[i] = o.Data[i];
			}
			Count = o.Count;
		}
		return *this;
	}
	void reserve( NxU32 n )
	{
		if( n > Capacity )
		{
			T* NewData = (T*)::operator new( sizeof(T) * n );
			if( Count )
			{
				memcpy( NewData, Data, sizeof(T) * Count );
			}
			::operator delete(Data);
			Data = NewData;
			Capacity = n;
		}
	}
	void pushBack( const T& v )
	{
		if( Count == Capacity )
		{
			reserve( Capacity ? Capacity * 2 : 8 );
		}
		Data[Count++] = v;
	}
	void push_back( const T& v )					{ pushBack(v); }
	void popBack()									{ if( Count ) Count--; }
	T& back()										{ return Data[Count - 1]; }
	const T& back() const							{ return Data[Count - 1]; }
	void clear()									{ Count = 0; }
	void resize( NxU32 n, const T& v = T() )		{ reserve(n); for( NxU32 i=Count; i<n; i++ ) Data[i] = v; Count = n; }
	NxU32 size() const								{ return Count; }
	bool isEmpty() const							{ return Count == 0; }
	bool empty() const								{ return Count == 0; }
	T& operator[]( NxU32 i )						{ return Data[i]; }
	const T& operator[]( NxU32 i ) const			{ return Data[i]; }
	T* begin()										{ return Data; }
	const T* begin() const							{ return Data; }
	T* end()										{ return Data + Count; }
	const T* end() const							{ return Data + Count; }
private:
	T*		Data;
	NxU32	Count, Capacity;
};

/*-----------------------------------------------------------------------------
	What the application gives the library: memory, messages, streams, tasks.
-----------------------------------------------------------------------------*/

enum NxErrorCode
{
	NXE_NO_ERROR = 0,
	NXE_INVALID_PARAMETER,
	NXE_INVALID_OPERATION,
	NXE_OUT_OF_MEMORY,
	NXE_INTERNAL_ERROR,
	NXE_ASSERTION,
	NXE_DB_INFO,
	NXE_DB_WARNING,
	NXE_DB_PRINT
};

enum NxAssertResponse
{
	NX_AR_CONTINUE,
	NX_AR_IGNORE,
	NX_AR_BREAKPOINT
};

class NxUserAllocator
{
public:
	virtual ~NxUserAllocator() {}
	virtual void* mallocDEBUG( size_t Size, const char* Filename, int Line ) = 0;
	virtual void* malloc( size_t Size ) = 0;
	virtual void* realloc( void* Memory, size_t Size ) = 0;
	virtual void free( void* Memory ) = 0;
};

class NxUserOutputStream
{
public:
	virtual ~NxUserOutputStream() {}
	virtual void reportError( NxErrorCode Code, const char* Message, const char* File, int Line ) = 0;
	virtual NxAssertResponse reportAssertViolation( const char* Message, const char* File, int Line ) = 0;
	virtual void print( const char* Message ) = 0;
};

class NxStream
{
public:
	virtual ~NxStream() {}
	virtual NxU8	readByte() const = 0;
	virtual NxU16	readWord() const = 0;
	virtual NxU32	readDword() const = 0;
	virtual NxF32	readFloat() const = 0;
	virtual NxF64	readDouble() const = 0;
	virtual void	readBuffer( void* Buffer, NxU32 Size ) const = 0;
	virtual NxStream& storeByte( NxU8 b ) = 0;
	virtual NxStream& storeWord( NxU16 w ) = 0;
	virtual NxStream& storeDword( NxU32 d ) = 0;
	virtual NxStream& storeFloat( NxF32 f ) = 0;
	virtual NxStream& storeDouble( NxF64 f ) = 0;
	virtual NxStream& storeBuffer( const void* Buffer, NxU32 Size ) = 0;
};

class NxTask
{
public:
	virtual ~NxTask() {}
	virtual void execute() = 0;
};

class NxUserScheduler
{
public:
	virtual ~NxUserScheduler() {}
	virtual void addTask( NxTask* Task ) = 0;
	virtual void addBackgroundTask( NxTask* Task ) = 0;
	virtual void waitTasksComplete() = 0;
};

class NxRemoteDebugger
{
public:
	void connect( const char* Host, unsigned int Port = 5425, NxU32 EventMask = 0xffffffff ) {}
	void disconnect() {}
	void flush() {}
	bool isConnected() { return false; }
};

class NxFoundationSDK
{
public:
	NxUserAllocator& getAllocator();
	NxRemoteDebugger* getRemoteDebugger();
};

/*-----------------------------------------------------------------------------
	Constants.
-----------------------------------------------------------------------------*/

enum NxParameter
{
	NX_PENALTY_FORCE,
	NX_SKIN_WIDTH,
	NX_DEFAULT_SLEEP_LIN_VEL_SQUARED,
	NX_DEFAULT_SLEEP_ANG_VEL_SQUARED,
	NX_BOUNCE_THRESHOLD,
	NX_DYN_FRICT_SCALING,
	NX_STA_FRICT_SCALING,
	NX_MAX_ANGULAR_VELOCITY,
	NX_CONTINUOUS_CD,
	NX_VISUALIZATION_SCALE,
	NX_VISUALIZE_WORLD_AXES,
	NX_VISUALIZE_BODY_AXES,
	NX_VISUALIZE_BODY_MASS_AXES,
	NX_VISUALIZE_BODY_LIN_VELOCITY,
	NX_VISUALIZE_BODY_ANG_VELOCITY,
	NX_VISUALIZE_BODY_JOINT_GROUPS,
	NX_VISUALIZE_JOINT_LOCAL_AXES,
	NX_VISUALIZE_JOINT_WORLD_AXES,
	NX_VISUALIZE_JOINT_LIMITS,
	NX_VISUALIZE_CONTACT_POINT,
	NX_VISUALIZE_CONTACT_NORMAL,
	NX_VISUALIZE_CONTACT_ERROR,
	NX_VISUALIZE_CONTACT_FORCE,
	NX_VISUALIZE_ACTOR_AXES,
	NX_VISUALIZE_COLLISION_AABBS,
	NX_VISUALIZE_COLLISION_SHAPES,
	NX_VISUALIZE_COLLISION_AXES,
	NX_VISUALIZE_COLLISION_COMPOUNDS,
	NX_VISUALIZE_COLLISION_VNORMALS,
	NX_VISUALIZE_COLLISION_FNORMALS,
	NX_VISUALIZE_COLLISION_EDGES,
	NX_VISUALIZE_COLLISION_SPHERES,
	NX_VISUALIZE_COLLISION_STATIC,
	NX_VISUALIZE_COLLISION_DYNAMIC,
	NX_VISUALIZE_COLLISION_FREE,
	NX_VISUALIZE_COLLISION_CCD,
	NX_VISUALIZE_COLLISION_SKELETONS,
	NX_VISUALIZE_FLUID_EMITTERS,
	NX_VISUALIZE_FLUID_POSITION,
	NX_VISUALIZE_FLUID_VELOCITY,
	NX_VISUALIZE_FLUID_KERNEL_RADIUS,
	NX_VISUALIZE_FLUID_BOUNDS,
	NX_VISUALIZE_FLUID_PACKETS,
	NX_VISUALIZE_FLUID_MOTION_LIMIT,
	NX_VISUALIZE_FLUID_DYN_COLLISION,
	NX_VISUALIZE_FLUID_STC_COLLISION,
	NX_VISUALIZE_FLUID_MESH_PACKETS,
	NX_VISUALIZE_FLUID_DRAINS,
	NX_VISUALIZE_FLUID_PACKET_DATA,
	NX_VISUALIZE_CLOTH_MESH,
	NX_VISUALIZE_CLOTH_COLLISIONS,
	NX_VISUALIZE_CLOTH_SELFCOLLISIONS,
	NX_VISUALIZE_CLOTH_WORKPACKETS,
	NX_VISUALIZE_CLOTH_SLEEP,
	NX_VISUALIZE_CLOTH_SLEEP_VERTEX,
	NX_VISUALIZE_CLOTH_TEARABLE_VERTICES,
	NX_VISUALIZE_CLOTH_TEARING,
	NX_VISUALIZE_CLOTH_ATTACHMENT,
	NX_VISUALIZE_CLOTH_VALIDBOUNDS,
	NX_VISUALIZE_FORCE_FIELDS,
	NX_ADAPTIVE_FORCE,
	NX_COLL_VETO_JOINTED,
	NX_TRIGGER_TRIGGER_CALLBACK,
	NX_SELECT_HW_ALGO,
	NX_VISUALIZE_ACTIVE_VERTICES,
	NX_CCD_EPSILON,
	NX_SOLVER_CONVERGENCE_THRESHOLD,
	NX_BBOX_NOISE_LEVEL,
	NX_IMPLICIT_SWEEP_CACHE_SIZE,
	NX_DEFAULT_SLEEP_ENERGY,
	NX_CONSTANT_FLUID_MAX_PACKETS,
	NX_CONSTANT_FLUID_MAX_PARTICLES_PER_STEP,
	NX_ASYNCHRONOUS_MESH_CREATION,
	NX_FORCE_FIELD_CUSTOM_KERNEL_EPSILON,
	NX_IMPROVED_SPRING_SOLVER,
	NX_PARAMS_NUM_VALUES
};

enum NxForceMode
{
	NX_FORCE,
	NX_IMPULSE,
	NX_VELOCITY_CHANGE,
	NX_SMOOTH_IMPULSE,
	NX_SMOOTH_VELOCITY_CHANGE,
	NX_ACCELERATION
};

enum NxBodyFlag
{
	NX_BF_DISABLE_GRAVITY	= (1<<0),
	NX_BF_FROZEN_POS_X		= (1<<1),
	NX_BF_FROZEN_POS_Y		= (1<<2),
	NX_BF_FROZEN_POS_Z		= (1<<3),
	NX_BF_FROZEN_ROT_X		= (1<<4),
	NX_BF_FROZEN_ROT_Y		= (1<<5),
	NX_BF_FROZEN_ROT_Z		= (1<<6),
	NX_BF_FROZEN_POS		= NX_BF_FROZEN_POS_X | NX_BF_FROZEN_POS_Y | NX_BF_FROZEN_POS_Z,
	NX_BF_FROZEN_ROT		= NX_BF_FROZEN_ROT_X | NX_BF_FROZEN_ROT_Y | NX_BF_FROZEN_ROT_Z,
	NX_BF_FROZEN			= NX_BF_FROZEN_POS | NX_BF_FROZEN_ROT,
	NX_BF_KINEMATIC			= (1<<7),
	NX_BF_VISUALIZATION		= (1<<8),
	NX_BF_POSE_SLEEP_TEST	= (1<<9),
	NX_BF_FILTER_SLEEP_VEL	= (1<<10),
	NX_BF_ENERGY_SLEEP_TEST	= (1<<11)
};

enum NxActorFlag
{
	NX_AF_DISABLE_COLLISION			= (1<<0),
	NX_AF_DISABLE_RESPONSE			= (1<<1),
	NX_AF_LOCK_COM					= (1<<2),
	NX_AF_FLUID_DISABLE_COLLISION	= (1<<3),
	NX_AF_CONTACT_MODIFICATION		= (1<<4),
	NX_AF_FORCE_CONE_FRICTION		= (1<<5),
	NX_AF_USER_ACTOR_PAIR_FILTERING	= (1<<6)
};

enum NxShapeFlag
{
	NX_TRIGGER_ON_ENTER				= (1<<0),
	NX_TRIGGER_ON_LEAVE				= (1<<1),
	NX_TRIGGER_ON_STAY				= (1<<2),
	NX_TRIGGER_ENABLE				= NX_TRIGGER_ON_ENTER | NX_TRIGGER_ON_LEAVE | NX_TRIGGER_ON_STAY,
	NX_SF_VISUALIZATION				= (1<<3),
	NX_SF_DISABLE_COLLISION			= (1<<4),
	NX_SF_FEATURE_INDICES			= (1<<5),
	NX_SF_DISABLE_RAYCASTING		= (1<<6),
	NX_SF_POINT_CONTACT_FORCE		= (1<<7),
	NX_SF_FLUID_DRAIN				= (1<<8),
	NX_SF_FLUID_DISABLE_COLLISION	= (1<<10),
	NX_SF_FLUID_TWOWAY				= (1<<11),
	NX_SF_DISABLE_RESPONSE			= (1<<12),
	NX_SF_DYNAMIC_DYNAMIC_CCD		= (1<<13),
	NX_SF_DISABLE_SCENE_QUERIES		= (1<<14),
	NX_SF_CLOTH_DRAIN				= (1<<15),
	NX_SF_CLOTH_DISABLE_COLLISION	= (1<<16),
	NX_SF_CLOTH_TWOWAY				= (1<<17)
};

enum NxShapeType
{
	NX_SHAPE_PLANE,
	NX_SHAPE_SPHERE,
	NX_SHAPE_BOX,
	NX_SHAPE_CAPSULE,
	NX_SHAPE_WHEEL,
	NX_SHAPE_CONVEX,
	NX_SHAPE_MESH,
	NX_SHAPE_HEIGHTFIELD,
	NX_SHAPE_RAW_MESH,
	NX_SHAPE_COMPOUND,
	NX_SHAPE_COUNT
};

enum NxShapesType
{
	NX_STATIC_SHAPES	= (1<<0),
	NX_DYNAMIC_SHAPES	= (1<<1),
	NX_ALL_SHAPES		= NX_STATIC_SHAPES | NX_DYNAMIC_SHAPES
};

enum NxSceneFlags
{
	NX_SF_DISABLE_SSE				= 0x1,
	NX_SF_DISABLE_COLLISIONS		= 0x2,
	NX_SF_SIMULATE_SEPARATE_THREAD	= 0x4,
	NX_SF_ENABLE_MULTITHREAD		= 0x8,
	NX_SF_ENABLE_ACTIVETRANSFORMS	= 0x10,
	NX_SF_RESTRICTED_SCENE			= 0x20,
	NX_SF_DISABLE_SCENE_MUTEX		= 0x40,
	NX_SF_FORCE_CONE_FRICTION		= 0x80,
	NX_SF_SEQUENTIAL_PRIMARY		= 0x100,
	NX_SF_FLUID_PERFORMANCE_HINT	= 0x200
};

enum NxTimeStepMethod
{
	NX_TIMESTEP_FIXED,
	NX_TIMESTEP_VARIABLE,
	NX_TIMESTEP_INHERIT,
	NX_NUM_TIMESTEP_METHODS
};

enum NxSimulationType
{
	NX_SIMULATION_SW,
	NX_SIMULATION_HW
};

enum NxSimulationStatus
{
	NX_RIGID_BODY_FINISHED	= (1<<0),
	NX_ALL_FINISHED			= NX_RIGID_BODY_FINISHED,
	NX_PRIMARY_FINISHED		= (1<<1)
};

enum NxContactPairFlag
{
	NX_IGNORE_PAIR						= (1<<0),
	NX_NOTIFY_ON_START_TOUCH			= (1<<1),
	NX_NOTIFY_ON_END_TOUCH				= (1<<2),
	NX_NOTIFY_ON_TOUCH					= (1<<3),
	NX_NOTIFY_ON_IMPACT					= (1<<4),
	NX_NOTIFY_ON_ROLL					= (1<<5),
	NX_NOTIFY_ON_SLIDE					= (1<<6),
	NX_NOTIFY_FORCES					= (1<<7),
	NX_NOTIFY_ON_START_TOUCH_FORCE_THRESHOLD	= (1<<8),
	NX_NOTIFY_ON_END_TOUCH_FORCE_THRESHOLD		= (1<<9),
	NX_NOTIFY_ON_TOUCH_FORCE_THRESHOLD			= (1<<10),
	NX_NOTIFY_CONTACT_MODIFICATION		= (1<<16),
	NX_NOTIFY_ALL						= NX_NOTIFY_ON_START_TOUCH | NX_NOTIFY_ON_END_TOUCH | NX_NOTIFY_ON_TOUCH | NX_NOTIFY_ON_IMPACT | NX_NOTIFY_ON_ROLL | NX_NOTIFY_ON_SLIDE | NX_NOTIFY_FORCES
};

enum NxFilterOp
{
	NX_FILTEROP_AND,
	NX_FILTEROP_OR,
	NX_FILTEROP_XOR,
	NX_FILTEROP_NAND,
	NX_FILTEROP_NOR,
	NX_FILTEROP_NXOR,
	NX_FILTEROP_SWAP_AND
};

enum NxCombineMode
{
	NX_CM_AVERAGE,
	NX_CM_MIN,
	NX_CM_MULTIPLY,
	NX_CM_MAX,
	NX_CM_N_VALUES,
	NX_CM_PAD_32 = 0xffffffff
};

enum NxMaterialFlag
{
	NX_MF_ANISOTROPIC				= (1<<0),
	NX_MF_DISABLE_FRICTION			= (1<<4),
	NX_MF_DISABLE_STRONG_FRICTION	= (1<<5)
};

enum NxMeshFlags
{
	NX_MF_FLIPNORMALS		= (1<<0),
	NX_MF_16_BIT_INDICES	= (1<<1),
	NX_MF_HARDWARE_MESH		= (1<<2)
};

enum NxConvexFlags
{
	NX_CF_FLIPNORMALS				= (1<<0),
	NX_CF_16_BIT_INDICES			= (1<<1),
	NX_CF_COMPUTE_CONVEX			= (1<<2),
	NX_CF_INFLATE_CONVEX			= (1<<3),
	NX_CF_USE_LEGACY_COOKER			= (1<<5),
	NX_CF_USE_UNCOMPRESSED_NORMALS	= (1<<6)
};

enum NxMeshPagingMode
{
	NX_MESH_PAGING_MANUAL,
	NX_MESH_PAGING_FALLBACK,
	NX_MESH_PAGING_AUTO
};

enum NxMeshShapeFlag
{
	NX_MESH_SMOOTH_SPHERE_COLLISIONS	= (1<<0),
	NX_MESH_DOUBLE_SIDED				= (1<<1)
};

enum NxCapsuleShapeFlag
{
	NX_SWEPT_SHAPE = (1<<0)
};

enum NxRaycastBit
{
	NX_RAYCAST_SHAPE		= (1<<0),
	NX_RAYCAST_IMPACT		= (1<<1),
	NX_RAYCAST_NORMAL		= (1<<2),
	NX_RAYCAST_FACE_INDEX	= (1<<3),
	NX_RAYCAST_DISTANCE		= (1<<4),
	NX_RAYCAST_UV			= (1<<5),
	NX_RAYCAST_FACE_NORMAL	= (1<<6),
	NX_RAYCAST_MATERIAL		= (1<<7)
};

enum NxJointType
{
	NX_JOINT_PRISMATIC,
	NX_JOINT_REVOLUTE,
	NX_JOINT_CYLINDRICAL,
	NX_JOINT_SPHERICAL,
	NX_JOINT_POINT_ON_LINE,
	NX_JOINT_POINT_IN_PLANE,
	NX_JOINT_DISTANCE,
	NX_JOINT_PULLEY,
	NX_JOINT_FIXED,
	NX_JOINT_D6,
	NX_JOINT_COUNT
};

enum NxJointState
{
	NX_JS_UNBOUND,
	NX_JS_SIMULATING,
	NX_JS_BROKEN
};

enum NxJointFlag
{
	NX_JF_COLLISION_ENABLED	= (1<<0),
	NX_JF_VISUALIZATION		= (1<<1)
};

enum NxJointProjectionMode
{
	NX_JPM_NONE,
	NX_JPM_POINT_MINDIST,
	NX_JPM_LINEAR_MINDIST
};

enum NxD6JointMotion
{
	NX_D6JOINT_MOTION_LOCKED,
	NX_D6JOINT_MOTION_LIMITED,
	NX_D6JOINT_MOTION_FREE
};

enum NxD6JointDriveType
{
	NX_D6JOINT_DRIVE_POSITION	= (1<<0),
	NX_D6JOINT_DRIVE_VELOCITY	= (1<<1)
};

enum NxD6JointFlag
{
	NX_D6JOINT_SLERP_DRIVE	= (1<<0),
	NX_D6JOINT_GEAR_ENABLED	= (1<<1)
};

enum NxPulleyJointFlag
{
	NX_PJF_IS_RIGID			= (1<<0),
	NX_PJF_MOTOR_ENABLED	= (1<<1)
};

enum NxWheelShapeFlags
{
	NX_WF_WHEEL_AXIS_CONTACT_NORMAL	= (1<<0),
	NX_WF_INPUT_LAT_SLIPVELOCITY	= (1<<1),
	NX_WF_INPUT_LNG_SLIPVELOCITY	= (1<<2),
	NX_WF_UNSCALED_SPRING_BEHAVIOR	= (1<<3),
	NX_WF_AXLE_SPEED_OVERRIDE		= (1<<4),
	NX_WF_EMULATE_LEGACY_WHEEL		= (1<<5),
	NX_WF_CLAMPED_FRICTION			= (1<<6)
};

enum NxHeightFieldFormat
{
	NX_HF_S16_TM = (1<<0)
};

enum NxHeightFieldFlags
{
	NX_HF_NO_BOUNDARY_EDGES = (1<<0)
};

enum NxHeightFieldTessFlag
{
	NX_HF_0TH_VERTEX_SHARED = (1<<0)
};

enum NxCompartmentType
{
	NX_SCT_RIGIDBODY,
	NX_SCT_FLUID,
	NX_SCT_CLOTH,
	NX_SCT_SOFTBODY
};

enum NxDeviceCode
{
	NX_DC_PPU_0				= 0,
	NX_DC_CPU				= 0xffff0000,
	NX_DC_PPU_AUTO_ASSIGN	= 0xffff0001
};

enum NxCompartmentFlag
{
	NX_CF_SLEEP_NOTIFICATION	= (1<<0),
	NX_CF_CONTINUOUS_CD			= (1<<1),
	NX_CF_RESTRICTED_SCENE		= (1<<2),
	NX_CF_INHERIT_SETTINGS		= (1<<3)
};

enum NxSceneQueryExecuteMode
{
	NX_SQE_SYNCHRONOUS,
	NX_SQE_ASYNCHRONOUS
};

enum NxQueryReportResult
{
	NX_SQR_CONTINUE,
	NX_SQR_ABORT_QUERY,
	NX_SQR_ABORT_ALL_QUERIES
};

enum NxHWVersion
{
	NX_HW_VERSION_NONE,
	NX_HW_VERSION_ATHENA_1_0
};

enum NxPlatform
{
	PLATFORM_PC,
	PLATFORM_XENON,
	PLATFORM_PLAYSTATION3
};

enum NxContactConstraintChange
{
	NX_CCC_NONE				= 0,
	NX_CCC_MINIMPULSE		= (1<<0),
	NX_CCC_MAXIMPULSE		= (1<<1),
	NX_CCC_ERROR			= (1<<2),
	NX_CCC_TARGET			= (1<<3),
	NX_CCC_LOCALPOSITION0	= (1<<4),
	NX_CCC_LOCALPOSITION1	= (1<<5),
	NX_CCC_LOCALORIENTATION0= (1<<6),
	NX_CCC_LOCALORIENTATION1= (1<<7),
	NX_CCC_STATICFRICTION0	= (1<<8),
	NX_CCC_STATICFRICTION1	= (1<<9),
	NX_CCC_DYNAMICFRICTION0	= (1<<10),
	NX_CCC_DYNAMICFRICTION1	= (1<<11),
	NX_CCC_RESTITUTION		= (1<<12)
};

/*-----------------------------------------------------------------------------
	Descriptors.
-----------------------------------------------------------------------------*/

class NxActor;
class NxScene;
class NxShape;
class NxJoint;
class NxD6Joint;
class NxMaterial;
class NxConvexMesh;
class NxTriangleMesh;
class NxHeightField;
class NxCCDSkeleton;
class NxCompartment;
class NxSceneQuery;
class NxPhysicsSDK;
class NxBoxShape;
class NxSphereShape;
class NxCapsuleShape;
class NxConvexShape;
class NxTriangleMeshShape;
class NxHeightFieldShape;
class NxWheelShape;
class NxPlaneShape;
class NxSpringAndDamperEffector;
class NxUserContactReport;
class NxUserContactModify;
class NxUserNotify;
class NxUserTriggerReport;
class NxSceneQueryReport;

class NxGroupsMask
{
public:
	NxU32 bits0, bits1, bits2, bits3;
	NxGroupsMask() : bits0(0), bits1(0), bits2(0), bits3(0) {}
};

class NxBodyDesc
{
public:
	NxMat34	massLocalPose;
	NxVec3	massSpaceInertia;
	NxReal	mass;
	NxVec3	linearVelocity;
	NxVec3	angularVelocity;
	NxReal	wakeUpCounter;
	NxReal	linearDamping;
	NxReal	angularDamping;
	NxReal	maxAngularVelocity;
	NxReal	CCDMotionThreshold;
	NxU32	flags;
	NxReal	sleepLinearVelocity;
	NxReal	sleepAngularVelocity;
	NxU32	solverIterationCount;
	NxReal	sleepEnergyThreshold;
	NxReal	sleepDamping;

	NxBodyDesc()									{ setToDefault(); }
	void setToDefault()
	{
		massLocalPose.id();
		massSpaceInertia.zero();
		mass = 0.0f;
		linearVelocity.zero();
		angularVelocity.zero();
		wakeUpCounter = 20.0f * 0.02f;
		linearDamping = 0.0f;
		angularDamping = 0.05f;
		maxAngularVelocity = -1.0f;
		CCDMotionThreshold = 0.0f;
		flags = NX_BF_VISUALIZATION | NX_BF_ENERGY_SLEEP_TEST;
		sleepLinearVelocity = -1.0f;
		sleepAngularVelocity = -1.0f;
		solverIterationCount = 4;
		sleepEnergyThreshold = -1.0f;
		sleepDamping = 0.0f;
	}
	bool isValid() const							{ return mass >= 0.0f; }
};

class NxShapeDesc
{
public:
	NxMat34			localPose;
	NxU32			shapeFlags;
	NxCollisionGroup group;
	NxMaterialIndex	materialIndex;
	NxCCDSkeleton*	ccdSkeleton;
	NxReal			density;
	NxReal			mass;
	NxReal			skinWidth;
	void*			userData;
	const char*		name;
	NxGroupsMask	groupsMask;

	virtual ~NxShapeDesc() {}
	virtual void setToDefault()
	{
		localPose.id();
		shapeFlags = NX_SF_VISUALIZATION;
		group = 0;
		materialIndex = 0;
		ccdSkeleton = 0;
		density = 1.0f;
		mass = -1.0f;
		skinWidth = -1.0f;
		userData = 0;
		name = 0;
		groupsMask = NxGroupsMask();
	}
	virtual bool isValid() const					{ return true; }
	NxShapeType getType() const						{ return type; }
protected:
	NxShapeDesc( NxShapeType InType ) : type(InType)	{ NxShapeDesc::setToDefault(); }
	NxShapeType type;
};

class NxPlaneShapeDesc : public NxShapeDesc
{
public:
	NxVec3	normal;
	NxReal	d;
	NxPlaneShapeDesc() : NxShapeDesc(NX_SHAPE_PLANE)	{ normal.set( 0.0f, 1.0f, 0.0f ); d = 0.0f; }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); normal.set( 0.0f, 1.0f, 0.0f ); d = 0.0f; }
};

class NxSphereShapeDesc : public NxShapeDesc
{
public:
	NxReal radius;
	NxSphereShapeDesc() : NxShapeDesc(NX_SHAPE_SPHERE)	{ radius = 1.0f; }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); radius = 1.0f; }
	virtual bool isValid() const					{ return radius > 0.0f; }
};

class NxBoxShapeDesc : public NxShapeDesc
{
public:
	/** half the lengths of the box's sides */
	NxVec3 dimensions;
	NxBoxShapeDesc() : NxShapeDesc(NX_SHAPE_BOX)	{ dimensions.set( 1.0f, 1.0f, 1.0f ); }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); dimensions.set( 1.0f, 1.0f, 1.0f ); }
	virtual bool isValid() const					{ return dimensions.x >= 0.0f && dimensions.y >= 0.0f && dimensions.z >= 0.0f; }
};

class NxCapsuleShapeDesc : public NxShapeDesc
{
public:
	NxReal	radius;
	/** the distance between the centres of the two end spheres, along the shape's y axis */
	NxReal	height;
	NxU32	flags;
	NxCapsuleShapeDesc() : NxShapeDesc(NX_SHAPE_CAPSULE)	{ radius = 1.0f; height = 1.0f; flags = 0; }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); radius = 1.0f; height = 1.0f; flags = 0; }
	virtual bool isValid() const					{ return radius > 0.0f && height > 0.0f; }
};

class NxConvexShapeDesc : public NxShapeDesc
{
public:
	NxConvexMesh*	meshData;
	NxU32			meshFlags;
	NxConvexShapeDesc() : NxShapeDesc(NX_SHAPE_CONVEX)	{ meshData = 0; meshFlags = 0; }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); meshData = 0; meshFlags = 0; }
	virtual bool isValid() const					{ return meshData != 0; }
};

class NxTriangleMeshShapeDesc : public NxShapeDesc
{
public:
	NxTriangleMesh*		meshData;
	NxU32				meshFlags;
	NxMeshPagingMode	meshPagingMode;
	NxTriangleMeshShapeDesc() : NxShapeDesc(NX_SHAPE_MESH)	{ meshData = 0; meshFlags = 0; meshPagingMode = NX_MESH_PAGING_MANUAL; }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); meshData = 0; meshFlags = 0; meshPagingMode = NX_MESH_PAGING_MANUAL; }
	virtual bool isValid() const					{ return meshData != 0; }
};

class NxHeightFieldShapeDesc : public NxShapeDesc
{
public:
	NxHeightField*	heightField;
	NxReal			heightScale;
	NxReal			rowScale;
	NxReal			columnScale;
	NxMaterialIndex	materialIndexHighBits;
	NxMaterialIndex	holeMaterial;
	NxU32			meshFlags;
	NxHeightFieldShapeDesc() : NxShapeDesc(NX_SHAPE_HEIGHTFIELD)	{ Defaults(); }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); Defaults(); }
	virtual bool isValid() const					{ return heightField != 0; }
private:
	void Defaults()									{ heightField = 0; heightScale = 1.0f; rowScale = 1.0f; columnScale = 1.0f; materialIndexHighBits = 0; holeMaterial = 0; meshFlags = 0; }
};

class NxSpringDesc
{
public:
	NxReal spring, damper, targetValue;
	NxSpringDesc()									{ setToDefault(); }
	NxSpringDesc( NxReal InSpring, NxReal InDamper = 0.0f, NxReal InTarget = 0.0f ) : spring(InSpring), damper(InDamper), targetValue(InTarget) {}
	void setToDefault()								{ spring = 0.0f; damper = 0.0f; targetValue = 0.0f; }
	bool isValid() const							{ return spring >= 0.0f && damper >= 0.0f; }
};

/** A tire's force over its slip: rising to an extremum, falling to an asymptote. */
class NxTireFunctionDesc
{
public:
	NxReal extremumSlip, extremumValue, asymptoteSlip, asymptoteValue, stiffnessFactor;
	NxTireFunctionDesc()							{ setToDefault(); }
	void setToDefault()								{ extremumSlip = 1.0f; extremumValue = 0.02f; asymptoteSlip = 2.0f; asymptoteValue = 0.01f; stiffnessFactor = 1000000.0f; }
	bool isValid() const							{ return extremumSlip > 0.0f && extremumValue > 0.0f && asymptoteSlip > extremumSlip && asymptoteValue > 0.0f && stiffnessFactor >= 0.0f; }
	/** the force factor at a slip */
	NxReal hermiteEval( NxReal t ) const
	{
		NxReal Sign = 1.0f;
		if( t < 0.0f )
		{
			t = -t;
			Sign = -1.0f;
		}
		if( t < extremumSlip )
		{
			// from nothing at no slip up to the extremum, flat there
			const NxReal s = t / extremumSlip;
			return Sign * extremumValue * (3.0f * s * s - 2.0f * s * s * s);
		}
		if( t > asymptoteSlip )
		{
			return Sign * asymptoteValue;
		}
		// from the extremum down to the asymptote, flat at both ends
		const NxReal s = (t - extremumSlip) / (asymptoteSlip - extremumSlip);
		const NxReal h = 3.0f * s * s - 2.0f * s * s * s;
		return Sign * (extremumValue + (asymptoteValue - extremumValue) * h);
	}
};

class NxWheelShapeDesc : public NxShapeDesc
{
public:
	NxReal				radius;
	NxReal				suspensionTravel;
	NxSpringDesc		suspension;
	NxTireFunctionDesc	longitudalTireForceFunction;
	NxTireFunctionDesc	lateralTireForceFunction;
	NxReal				inverseWheelMass;
	NxU32				wheelFlags;
	NxReal				motorTorque;
	NxReal				brakeTorque;
	NxReal				steerAngle;
	NxWheelShapeDesc() : NxShapeDesc(NX_SHAPE_WHEEL)	{ Defaults(); }
	virtual void setToDefault()						{ NxShapeDesc::setToDefault(); Defaults(); }
	virtual bool isValid() const					{ return radius > 0.0f && suspensionTravel >= 0.0f && inverseWheelMass > 0.0f; }
private:
	void Defaults()
	{
		radius = 1.0f;
		suspensionTravel = 1.0f;
		suspension.setToDefault();
		longitudalTireForceFunction.setToDefault();
		lateralTireForceFunction.setToDefault();
		inverseWheelMass = 1.0f;
		wheelFlags = 0;
		motorTorque = 0.0f;
		brakeTorque = 0.0f;
		steerAngle = 0.0f;
	}
};

class NxActorDescBase
{
public:
	NxMat34				globalPose;
	const NxBodyDesc*	body;
	NxReal				density;
	NxU32				flags;
	NxActorGroup		group;
	NxDominanceGroup	dominanceGroup;
	void*				userData;
	const char*			name;
	NxCompartment*		compartment;

	NxActorDescBase()								{ setToDefault(); }
	void setToDefault()
	{
		globalPose.id();
		body = 0;
		density = 0.0f;
		flags = 0;
		group = 0;
		dominanceGroup = 0;
		userData = 0;
		name = 0;
		compartment = 0;
	}
};

class NxActorDesc : public NxActorDescBase
{
public:
	NxArray<NxShapeDesc*> shapes;

	void setToDefault()								{ NxActorDescBase::setToDefault(); shapes.clear(); }
	bool isValid() const
	{
		if( !globalPose.isFinite() )
		{
			return false;
		}
		// (a dynamic actor needs a mass: its own, or a density for its shapes to give one)
		if( body && !body->isValid() )
		{
			return false;
		}
		if( !body && shapes.size() == 0 )
		{
			return false;
		}
		for( NxU32 i=0; i<shapes.size(); i++ )
		{
			if( !shapes[i] || !shapes[i]->isValid() )
			{
				return false;
			}
		}
		return true;
	}
};

class NxMaterialDesc
{
public:
	NxReal			dynamicFriction;
	NxReal			staticFriction;
	NxReal			restitution;
	NxReal			dynamicFrictionV;
	NxReal			staticFrictionV;
	NxVec3			dirOfAnisotropy;
	NxU32			flags;
	NxCombineMode	frictionCombineMode;
	NxCombineMode	restitutionCombineMode;
	NxSpringDesc*	spring;

	NxMaterialDesc()								{ setToDefault(); }
	void setToDefault()
	{
		dynamicFriction = 0.0f;
		staticFriction = 0.0f;
		restitution = 0.0f;
		dynamicFrictionV = 0.0f;
		staticFrictionV = 0.0f;
		dirOfAnisotropy.set( 1.0f, 0.0f, 0.0f );
		flags = 0;
		frictionCombineMode = NX_CM_AVERAGE;
		restitutionCombineMode = NX_CM_AVERAGE;
		spring = 0;
	}
	bool isValid() const							{ return dynamicFriction >= 0.0f && staticFriction >= 0.0f && restitution >= 0.0f && restitution <= 1.0f; }
};

class NxSceneDesc
{
public:
	NxVec3					gravity;
	NxUserNotify*			userNotify;
	NxUserTriggerReport*	userTriggerReport;
	NxUserContactReport*	userContactReport;
	NxUserContactModify*	userContactModify;
	NxReal					maxTimestep;
	NxU32					maxIter;
	NxTimeStepMethod		timeStepMethod;
	NxBounds3*				maxBounds;
	NxSimulationType		simType;
	bool					groundPlane;
	bool					boundsPlanes;
	NxU32					flags;
	NxUserScheduler*		customScheduler;
	NxU32					simThreadStackSize;
	NxU32					simThreadPriority;
	NxU32					simThreadMask;
	NxU32					internalThreadCount;
	NxU32					workerThreadStackSize;
	NxU32					workerThreadPriority;
	NxU32					threadMask;
	NxU32					backgroundThreadCount;
	NxU32					backgroundThreadMask;
	NxU32					upAxis;
	NxU32					subdivisionLevel;
	void*					userData;

	NxSceneDesc()									{ setToDefault(); }
	void setToDefault()
	{
		gravity.zero();
		userNotify = 0;
		userTriggerReport = 0;
		userContactReport = 0;
		userContactModify = 0;
		maxTimestep = 1.0f / 60.0f;
		maxIter = 8;
		timeStepMethod = NX_TIMESTEP_FIXED;
		maxBounds = 0;
		simType = NX_SIMULATION_SW;
		groundPlane = false;
		boundsPlanes = false;
		flags = NX_SF_SIMULATE_SEPARATE_THREAD;
		customScheduler = 0;
		simThreadStackSize = 0;
		simThreadPriority = 0;
		simThreadMask = 0;
		internalThreadCount = 0;
		workerThreadStackSize = 0;
		workerThreadPriority = 0;
		threadMask = 0;
		backgroundThreadCount = 0;
		backgroundThreadMask = 0;
		upAxis = 0;
		subdivisionLevel = 5;
		userData = 0;
	}
	bool isValid() const							{ return maxTimestep > 0.0f && maxIter >= 1; }
};

class NxCompartmentDesc
{
public:
	NxCompartmentType	type;
	NxU32				deviceCode;
	NxReal				gridHashCellSize;
	NxU32				gridHashTablePower;
	NxU32				flags;
	NxU32				threadMask;
	NxReal				timeScale;

	NxCompartmentDesc()								{ setToDefault(); }
	void setToDefault()								{ type = NX_SCT_RIGIDBODY; deviceCode = NX_DC_CPU; gridHashCellSize = 100.0f; gridHashTablePower = 8; flags = 0; threadMask = 0; timeScale = 1.0f; }
	bool isValid() const							{ return gridHashCellSize > 0.0f; }
};

class NxSceneQueryDesc
{
public:
	NxSceneQueryReport*		report;
	NxSceneQueryExecuteMode	executeMode;
	NxSceneQueryDesc()								{ setToDefault(); }
	void setToDefault()								{ report = 0; executeMode = NX_SQE_SYNCHRONOUS; }
	bool isValid() const							{ return true; }
};

class NxRaycastHit
{
public:
	NxShape*		shape;
	NxVec3			worldImpact;
	NxVec3			worldNormal;
	NxTriangleID	faceID;
	NxTriangleID	internalFaceID;
	NxReal			distance;
	NxReal			u, v;
	NxMaterialIndex	materialIndex;
	NxU32			flags;
};

class NxSweepQueryHit
{
public:
	NxReal		t;
	NxShape*	hitShape;
	NxShape*	sweepShape;
	void*		userData;
	NxU32		internalFaceID;
	NxU32		faceID;
	NxVec3		point;
	NxVec3		normal;
};

class NxSimpleTriangleMesh
{
public:
	NxU32		numVertices;
	NxU32		numTriangles;
	NxU32		pointStrideBytes;
	NxU32		triangleStrideBytes;
	const void*	points;
	const void*	triangles;
	NxU32		flags;

	NxSimpleTriangleMesh()							{ setToDefault(); }
	void setToDefault()								{ numVertices = 0; numTriangles = 0; pointStrideBytes = 0; triangleStrideBytes = 0; points = 0; triangles = 0; flags = 0; }
	bool isValid() const							{ return numVertices <= 0xffff || !(flags & NX_MF_16_BIT_INDICES); }
};

class NxTriangleMeshDesc : public NxSimpleTriangleMesh
{
public:
	NxU32		materialIndexStride;
	const void*	materialIndices;
	NxU32		heightFieldVerticalAxis;
	NxReal		heightFieldVerticalExtent;
	void*		pmap;
	NxReal		convexEdgeThreshold;

	NxTriangleMeshDesc()							{ Defaults(); }
	void setToDefault()								{ NxSimpleTriangleMesh::setToDefault(); Defaults(); }
	bool isValid() const							{ return numVertices >= 3 && points && pointStrideBytes >= 12 && NxSimpleTriangleMesh::isValid(); }
private:
	void Defaults()									{ materialIndexStride = 0; materialIndices = 0; heightFieldVerticalAxis = 0; heightFieldVerticalExtent = 0.0f; pmap = 0; convexEdgeThreshold = 0.001f; }
};

class NxConvexMeshDesc
{
public:
	NxU32		numVertices;
	NxU32		numTriangles;
	NxU32		pointStrideBytes;
	NxU32		triangleStrideBytes;
	const void*	points;
	const void*	triangles;
	NxU32		flags;

	NxConvexMeshDesc()								{ setToDefault(); }
	void setToDefault()								{ numVertices = 0; numTriangles = 0; pointStrideBytes = 0; triangleStrideBytes = 0; points = 0; triangles = 0; flags = 0; }
	bool isValid() const							{ return numVertices >= 3 && points && pointStrideBytes >= 12; }
};

/** One sample of a height field, four bytes. */
struct NxHeightFieldSample
{
	NxI16	height			: 16;
	NxU8	materialIndex0	: 7;
	NxU8	tessFlag		: 1;
	NxU8	materialIndex1	: 7;
	NxU8	unused			: 1;
};

class NxHeightFieldDesc
{
public:
	NxU32				nbRows;
	NxU32				nbColumns;
	NxHeightFieldFormat	format;
	NxU32				sampleStride;
	void*				samples;
	NxReal				verticalExtent;
	NxReal				thickness;
	NxReal				convexEdgeThreshold;
	NxU32				flags;

	NxHeightFieldDesc()								{ setToDefault(); }
	void setToDefault()								{ nbRows = 0; nbColumns = 0; format = NX_HF_S16_TM; sampleStride = 0; samples = 0; verticalExtent = 0.0f; thickness = 0.0f; convexEdgeThreshold = 0.0f; flags = 0; }
	bool isValid() const							{ return nbRows >= 2 && nbColumns >= 2 && samples && sampleStride >= 4; }
};

class NxCookingParams
{
public:
	NxPlatform	targetPlatform;
	NxReal		skinWidth;
	bool		hintCollisionSpeed;
};

/*-----------------------------------------------------------------------------
	Joints.
-----------------------------------------------------------------------------*/

class NxJointDesc
{
public:
	NxActor*	actor[2];
	NxVec3		localNormal[2];
	NxVec3		localAxis[2];
	NxVec3		localAnchor[2];
	NxReal		maxForce;
	NxReal		maxTorque;
	void*		userData;
	const char*	name;
	NxU32		jointFlags;

	virtual ~NxJointDesc() {}
	virtual void setToDefault()
	{
		for( int i=0; i<2; i++ )
		{
			actor[i] = 0;
			localAxis[i].set( 0.0f, 0.0f, 1.0f );
			localNormal[i].set( 1.0f, 0.0f, 0.0f );
			localAnchor[i].zero();
		}
		maxForce = NX_MAX_REAL;
		maxTorque = NX_MAX_REAL;
		userData = 0;
		name = 0;
		jointFlags = NX_JF_VISUALIZATION;
	}
	virtual bool isValid() const;
	/** set the anchors from a point given in the world */
	void setGlobalAnchor( const NxVec3& Anchor );
	/** set the axes from a direction given in the world; the normals are made up */
	void setGlobalAxis( const NxVec3& Axis );
	NxJointType getType() const						{ return type; }
protected:
	NxJointDesc( NxJointType InType ) : type(InType)	{ NxJointDesc::setToDefault(); }
	NxJointType type;
};

class NxJointLimitSoftDesc
{
public:
	NxReal value, restitution, spring, damping;
	NxJointLimitSoftDesc()							{ setToDefault(); }
	void setToDefault()								{ value = 0.0f; restitution = 0.0f; spring = 0.0f; damping = 0.0f; }
	bool isValid() const							{ return value >= 0.0f && spring >= 0.0f && damping >= 0.0f; }
};

class NxJointLimitSoftPairDesc
{
public:
	NxJointLimitSoftDesc low, high;
	void setToDefault()								{ low.setToDefault(); high.setToDefault(); }
	bool isValid() const							{ return low.value <= high.value; }
};

class NxJointDriveDesc
{
public:
	/** NxD6JointDriveType bits */
	NxU32	driveType;
	NxReal	spring;
	NxReal	damping;
	NxReal	forceLimit;
	NxJointDriveDesc()								{ setToDefault(); }
	void setToDefault()								{ driveType = 0; spring = 0.0f; damping = 0.0f; forceLimit = NX_MAX_REAL; }
	bool isValid() const							{ return spring >= 0.0f && damping >= 0.0f; }
};

class NxD6JointDesc : public NxJointDesc
{
public:
	NxD6JointMotion				xMotion, yMotion, zMotion;
	NxD6JointMotion				swing1Motion, swing2Motion, twistMotion;
	NxJointLimitSoftDesc		linearLimit;
	NxJointLimitSoftDesc		swing1Limit;
	NxJointLimitSoftDesc		swing2Limit;
	NxJointLimitSoftPairDesc	twistLimit;
	NxJointDriveDesc			xDrive, yDrive, zDrive;
	NxJointDriveDesc			swingDrive, twistDrive;
	NxJointDriveDesc			slerpDrive;
	NxVec3						drivePosition;
	NxQuat						driveOrientation;
	NxVec3						driveLinearVelocity;
	NxVec3						driveAngularVelocity;
	NxJointProjectionMode		projectionMode;
	NxReal						projectionDistance;
	NxReal						projectionAngle;
	NxReal						gearRatio;
	/** NxD6JointFlag bits */
	NxU32						flags;

	NxD6JointDesc() : NxJointDesc(NX_JOINT_D6)		{ Defaults(); }
	virtual void setToDefault()						{ NxJointDesc::setToDefault(); Defaults(); }
private:
	void Defaults()
	{
		xMotion = yMotion = zMotion = NX_D6JOINT_MOTION_FREE;
		swing1Motion = swing2Motion = twistMotion = NX_D6JOINT_MOTION_FREE;
		linearLimit.setToDefault();
		swing1Limit.setToDefault();
		swing2Limit.setToDefault();
		twistLimit.setToDefault();
		xDrive.setToDefault(); yDrive.setToDefault(); zDrive.setToDefault();
		swingDrive.setToDefault(); twistDrive.setToDefault(); slerpDrive.setToDefault();
		drivePosition.zero();
		driveOrientation.id();
		driveLinearVelocity.zero();
		driveAngularVelocity.zero();
		projectionMode = NX_JPM_NONE;
		projectionDistance = 0.1f;
		projectionAngle = 0.0872f;
		gearRatio = 1.0f;
		flags = 0;
	}
};

class NxMotorDesc
{
public:
	NxReal	velTarget;
	NxReal	maxForce;
	bool	freeSpin;
	NxMotorDesc()									{ velTarget = NX_MAX_REAL; maxForce = 0.0f; freeSpin = false; }
};

class NxPulleyJointDesc : public NxJointDesc
{
public:
	/** the two pulleys, points in the world */
	NxVec3		pulley[2];
	/** the length of the rope */
	NxReal		distance;
	NxReal		stiffness;
	NxReal		ratio;
	/** NxPulleyJointFlag bits */
	NxU32		flags;
	NxMotorDesc	motor;

	NxPulleyJointDesc() : NxJointDesc(NX_JOINT_PULLEY)	{ Defaults(); }
	virtual void setToDefault()						{ NxJointDesc::setToDefault(); Defaults(); }
private:
	void Defaults()									{ pulley[0].zero(); pulley[1].zero(); distance = 0.0f; stiffness = 1.0f; ratio = 1.0f; flags = 0; }
};

class NxSpringAndDamperEffectorDesc
{
public:
	NxActor*	body1;
	NxActor*	body2;
	NxVec3		pos1, pos2;
	NxReal		springDistCompressSaturate, springDistRelaxed, springDistStretchSaturate;
	NxReal		springMaxCompressForce, springMaxStretchForce;
	NxReal		damperVelCompressSaturate, damperVelStretchSaturate;
	NxReal		damperMaxCompressForce, damperMaxStretchForce;
	void*		userData;
	const char*	name;

	NxSpringAndDamperEffectorDesc()					{ setToDefault(); }
	void setToDefault()
	{
		body1 = body2 = 0;
		pos1.zero(); pos2.zero();
		springDistCompressSaturate = springDistRelaxed = springDistStretchSaturate = 0.0f;
		springMaxCompressForce = springMaxStretchForce = 0.0f;
		damperVelCompressSaturate = damperVelStretchSaturate = 0.0f;
		damperMaxCompressForce = damperMaxStretchForce = 0.0f;
		userData = 0;
		name = 0;
	}
	bool isValid() const							{ return true; }
};

/*-----------------------------------------------------------------------------
	Reports the application receives.
-----------------------------------------------------------------------------*/

/** The contacts of a pair of actors, as NxContactStreamIterator reads them. */
typedef const struct NxContactStreamData* NxConstContactStream;

class NxContactPair
{
public:
	NxActor*				actors[2];
	NxConstContactStream	stream;
	NxVec3					sumNormalForce;
	NxVec3					sumFrictionForce;
};

/** Walks the contacts of a pair: the pairs of shapes, their patches (one normal each), their points. */
class NxContactStreamIterator
{
public:
	NxContactStreamIterator( NxConstContactStream Stream );
	bool	goNextPair();
	bool	goNextPatch();
	bool	goNextPoint();
	NxU32	getNumPairs();
	NxShape* getShape( NxU32 ShapeIndex );
	NxU16	getShapeFlags();
	NxU32	getNumPatches();
	NxU32	getNumPatchesRemaining();
	const NxVec3& getPatchNormal();
	NxU32	getNumPoints();
	NxU32	getNumPointsRemaining();
	const NxVec3& getPoint();
	NxReal	getSeparation();
	NxU32	getFeatureIndex0();
	NxU32	getFeatureIndex1();
	NxReal	getPointNormalForce();
private:
	NxConstContactStream	Stream;
	NxI32					Pair, Patch, Point;
};

class NxUserContactReport
{
public:
	virtual ~NxUserContactReport() {}
	virtual void onContactNotify( NxContactPair& Pair, NxU32 Events ) = 0;
};

class NxUserNotify
{
public:
	virtual ~NxUserNotify() {}
	virtual bool onJointBreak( NxReal BreakingForce, NxJoint& BrokenJoint ) = 0;
	virtual void onWake( NxActor** Actors, NxU32 Count ) = 0;
	virtual void onSleep( NxActor** Actors, NxU32 Count ) = 0;
};

class NxUserTriggerReport
{
public:
	virtual ~NxUserTriggerReport() {}
	virtual void onTrigger( NxShape& TriggerShape, NxShape& OtherShape, NxU32 Status ) = 0;
};

/** One contact as the solver is about to see it; onContactConstraint may change it. */
class NxContactCallbackData
{
public:
	NxReal	minImpulse;
	NxReal	maxImpulse;
	NxVec3	error;
	NxVec3	target;
	NxVec3	localpos0;
	NxVec3	localpos1;
	NxQuat	localorientation0;
	NxQuat	localorientation1;
	NxReal	staticFriction0;
	NxReal	staticFriction1;
	NxReal	dynamicFriction0;
	NxReal	dynamicFriction1;
	NxReal	restitution;
};

class NxUserContactModify
{
public:
	virtual ~NxUserContactModify() {}
	/** ChangeFlags: NxContactConstraintChange bits for what was changed. False drops the contact. */
	virtual bool onContactConstraint( NxU32& ChangeFlags, const NxShape* Shape0, const NxShape* Shape1, const NxU32 FeatureIndex0, const NxU32 FeatureIndex1, NxContactCallbackData& Data ) = 0;
};

class NxSceneQueryReport
{
public:
	virtual ~NxSceneQueryReport() {}
	virtual NxQueryReportResult onBooleanQuery( void* UserData, bool Result ) = 0;
	virtual NxQueryReportResult onRaycastQuery( void* UserData, NxU32 NbHits, const NxRaycastHit* Hits ) = 0;
	virtual NxQueryReportResult onShapeQuery( void* UserData, NxU32 NbHits, NxShape** Hits ) = 0;
	virtual NxQueryReportResult onSweepQuery( void* UserData, NxU32 NbHits, NxSweepQueryHit* Hits ) = 0;
};

/*-----------------------------------------------------------------------------
	Statistics and debug drawing: present, empty.
-----------------------------------------------------------------------------*/

class NxSceneStats
{
public:
	NxU32 numContacts, maxContacts;
	NxU32 numPairs, maxPairs;
	NxU32 numDynamicActorsInAwakeGroups, maxDynamicActorsInAwakeGroups;
	NxU32 numAxisConstraints, maxAxisConstraints;
	NxU32 numSolverBodies, maxSolverBodies;
	NxU32 numActors, maxActors;
	NxU32 numDynamicActors, maxDynamicActors;
	NxU32 numStaticShapes, maxStaticShapes;
	NxU32 numDynamicShapes, maxDynamicShapes;
	NxU32 numJoints, maxJoints;
	NxSceneStats()									{ memset( this, 0, sizeof(*this) ); }
};

struct NxSceneStatistic
{
	NxI32		curValue;
	NxI32		maxValue;
	const char*	name;
	NxU32		parent;
};

class NxSceneStats2
{
public:
	NxU32				numStats;
	NxSceneStatistic*	stats;
};

struct NxProfileZone
{
	const char*	name;
	NxU32		callCount;
	NxU32		hierTime;
	NxU32		selfTime;
	NxU32		recursionLevel;
	NxReal		percent;
};

struct NxProfileData
{
	NxU32			numZones;
	NxProfileZone*	profileZones;
};

struct NxDebugPoint		{ NxVec3 p; NxU32 color; };
struct NxDebugLine		{ NxVec3 p0, p1; NxU32 color; };
struct NxDebugTriangle	{ NxVec3 p0, p1, p2; NxU32 color; };

class NxDebugRenderable
{
public:
	NxU32 getNbPoints() const						{ return 0; }
	const NxDebugPoint* getPoints() const			{ return 0; }
	NxU32 getNbLines() const						{ return 0; }
	const NxDebugLine* getLines() const				{ return 0; }
	NxU32 getNbTriangles() const					{ return 0; }
	const NxDebugTriangle* getTriangles() const		{ return 0; }
};

/*-----------------------------------------------------------------------------
	Meshes.
-----------------------------------------------------------------------------*/

/** What NxConvexMesh::getCount and getBase name. */
enum NxInternalArray
{
	NX_ARRAY_TRIANGLES,
	NX_ARRAY_VERTICES,
	NX_ARRAY_NORMALS,
	NX_ARRAY_HULL_VERTICES,
	NX_ARRAY_HULL_POLYGONS,
	NX_ARRAY_TRIANGLES_REMAP
};

enum NxInternalFormat
{
	NX_FORMAT_NODATA,
	NX_FORMAT_FLOAT,
	NX_FORMAT_BYTE,
	NX_FORMAT_SHORT,
	NX_FORMAT_INT
};

/** A convex hull. Its vertices (three floats each) and its faces as triangles (three ints each) can be read. */
class NxConvexMesh
{
public:
	NxU32 getReferenceCount();
	NxU32 getCount( NxSubmeshIndex Submesh, NxInternalArray Array ) const;
	NxInternalFormat getFormat( NxSubmeshIndex Submesh, NxInternalArray Array ) const;
	const void* getBase( NxSubmeshIndex Submesh, NxInternalArray Array ) const;
	NxU32 getStride( NxSubmeshIndex Submesh, NxInternalArray Array ) const;
protected:
	NxConvexMesh() {}
	~NxConvexMesh() {}
};

class NxTriangleMesh
{
public:
	NxU32 getReferenceCount();
	NxU32 getCount( NxSubmeshIndex Submesh, NxInternalArray Array ) const;
protected:
	NxTriangleMesh() {}
	~NxTriangleMesh() {}
};

class NxHeightField
{
public:
	NxU32 getNbRows() const;
	NxU32 getNbColumns() const;
	NxU32 getReferenceCount();
protected:
	NxHeightField() {}
	~NxHeightField() {}
};

class NxCCDSkeleton
{
protected:
	NxCCDSkeleton() {}
	~NxCCDSkeleton() {}
};

/*-----------------------------------------------------------------------------
	Materials, shapes, actors.
-----------------------------------------------------------------------------*/

class NxMaterial
{
public:
	void* userData;

	NxMaterialIndex getMaterialIndex();
	void	loadFromDesc( const NxMaterialDesc& Desc );
	void	saveToDesc( NxMaterialDesc& Desc ) const;
	NxScene& getScene() const;
	void	setDynamicFriction( NxReal v );
	NxReal	getDynamicFriction() const;
	void	setStaticFriction( NxReal v );
	NxReal	getStaticFriction() const;
	void	setRestitution( NxReal v );
	NxReal	getRestitution() const;
	void	setDynamicFrictionV( NxReal v );
	void	setStaticFrictionV( NxReal v );
	void	setDirOfAnisotropy( const NxVec3& v );
	void	setFlags( NxU32 Flags );
	NxU32	getFlags() const;
	void	setFrictionCombineMode( NxCombineMode Mode );
	void	setRestitutionCombineMode( NxCombineMode Mode );
protected:
	NxMaterial() : userData(0) {}
	~NxMaterial() {}
};

class NxShape
{
public:
	void*		userData;
	/** for the application's use: the engine keeps a flag here */
	void*		appData;

	NxActor&	getActor() const;
	NxShapeType	getType() const;
	void		setGroup( NxCollisionGroup Group );
	NxCollisionGroup getGroup() const;
	void		getWorldBounds( NxBounds3& Dest ) const;
	void		setFlag( NxShapeFlag Flag, bool bValue );
	NxU32		getFlag( NxShapeFlag Flag ) const;
	void		setLocalPose( const NxMat34& Pose );
	void		setLocalPosition( const NxVec3& Pos );
	void		setLocalOrientation( const NxMat33& Rot );
	NxMat34		getLocalPose() const;
	NxVec3		getLocalPosition() const;
	NxMat33		getLocalOrientation() const;
	void		setGlobalPose( const NxMat34& Pose );
	void		setGlobalPosition( const NxVec3& Pos );
	NxMat34		getGlobalPose() const;
	NxVec3		getGlobalPosition() const;
	NxMat33		getGlobalOrientation() const;
	void		setMaterial( NxMaterialIndex Index );
	NxMaterialIndex getMaterial() const;
	void		setSkinWidth( NxReal Width );
	NxReal		getSkinWidth() const;
	void		setCCDSkeleton( NxCCDSkeleton* Skeleton );
	NxCCDSkeleton* getCCDSkeleton() const;
	void		setGroupsMask( const NxGroupsMask& Mask );
	const NxGroupsMask getGroupsMask() const;
	void		setName( const char* Name );
	const char*	getName() const;
	/** the ray against this shape alone; true and Hit filled when it hits within MaxDist */
	bool		raycast( const NxRay& WorldRay, NxReal MaxDist, NxU32 HintFlags, NxRaycastHit& Hit, bool bFirstHit ) const;

	NxBoxShape*				isBox();
	NxSphereShape*			isSphere();
	NxCapsuleShape*			isCapsule();
	NxConvexShape*			isConvexMesh();
	NxTriangleMeshShape*	isTriangleMesh();
	NxHeightFieldShape*		isHeightField();
	NxWheelShape*			isWheel();
	NxPlaneShape*			isPlane();
	const NxBoxShape*		isBox() const;
	const NxSphereShape*	isSphere() const;
	const NxCapsuleShape*	isCapsule() const;
	const NxConvexShape*	isConvexMesh() const;
	const NxTriangleMeshShape* isTriangleMesh() const;
	const NxHeightFieldShape* isHeightField() const;
	const NxWheelShape*		isWheel() const;
	const NxPlaneShape*		isPlane() const;
protected:
	NxShape() : userData(0), appData(0) {}
	~NxShape() {}
};

class NxBoxShape : public NxShape
{
public:
	void	setDimensions( const NxVec3& HalfSides );
	NxVec3	getDimensions() const;
};

class NxSphereShape : public NxShape
{
public:
	void	setRadius( NxReal Radius );
	NxReal	getRadius() const;
};

class NxCapsuleShape : public NxShape
{
public:
	void	setDimensions( NxReal Radius, NxReal Height );
	void	setRadius( NxReal Radius );
	NxReal	getRadius() const;
	void	setHeight( NxReal Height );
	NxReal	getHeight() const;
};

class NxPlaneShape : public NxShape
{
};

class NxConvexShape : public NxShape
{
public:
	NxConvexMesh& getConvexMesh();
};

class NxTriangleMeshShape : public NxShape
{
public:
	NxTriangleMesh& getTriangleMesh();
};

class NxHeightFieldShape : public NxShape
{
public:
	NxHeightField& getHeightField() const;
	NxReal	getHeightScale() const;
	NxReal	getRowScale() const;
	NxReal	getColumnScale() const;
	/** a triangle of the field in the world, by the index contacts and ray hits give; false for a hole or no such triangle */
	bool	getTriangle( NxTriangle& WorldTri, NxTriangle* EdgeTri, NxU32* Flags, NxTriangleID TriangleIndex, bool bWorldSpaceTranslation = true, bool bWorldSpaceRotation = true ) const;
};

/** What a wheel touches. */
class NxWheelContactData
{
public:
	NxVec3	contactPoint;
	NxVec3	contactNormal;
	NxVec3	longitudalDirection;
	NxVec3	lateralDirection;
	NxReal	contactForce;
	NxReal	longitudalSlip;
	NxReal	lateralSlip;
	NxReal	longitudalImpulse;
	NxReal	lateralImpulse;
	NxMaterialIndex otherShapeMaterialIndex;
	NxReal	contactPosition;
};

/**
 * A wheel as a ray: cast from the shape's place down its y axis by suspension travel plus radius, with a spring
 * for the suspension, a spin of its own and tire forces from the slip.
 */
class NxWheelShape : public NxShape
{
public:
	void	saveToDesc( NxWheelShapeDesc& Desc ) const;
	void	setRadius( NxReal Radius );
	NxReal	getRadius() const;
	void	setSuspensionTravel( NxReal Travel );
	NxReal	getSuspensionTravel() const;
	void	setSuspension( NxSpringDesc Spring );
	NxSpringDesc getSuspension() const;
	void	setLongitudalTireForceFunction( NxTireFunctionDesc Function );
	NxTireFunctionDesc getLongitudalTireForceFunction() const;
	void	setLateralTireForceFunction( NxTireFunctionDesc Function );
	NxTireFunctionDesc getLateralTireForceFunction() const;
	void	setInverseWheelMass( NxReal InvMass );
	NxReal	getInverseWheelMass() const;
	void	setWheelFlags( NxU32 Flags );
	NxU32	getWheelFlags() const;
	void	setMotorTorque( NxReal Torque );
	NxReal	getMotorTorque() const;
	void	setBrakeTorque( NxReal Torque );
	NxReal	getBrakeTorque() const;
	void	setSteerAngle( NxReal Angle );
	NxReal	getSteerAngle() const;
	void	setAxleSpeed( NxReal Speed );
	NxReal	getAxleSpeed() const;
	/** the shape the wheel stands on, or NULL; Dest is filled when there is one */
	NxShape* getContact( NxWheelContactData& Dest ) const;
};

class NxActor
{
public:
	void* userData;

	NxScene&	getScene() const;
	void		saveToDesc( NxActorDescBase& Desc );
	void		setName( const char* Name );
	const char*	getName() const;
	void		setGroup( NxActorGroup Group );
	NxActorGroup getGroup() const;
	void		setDominanceGroup( NxDominanceGroup Group );
	NxDominanceGroup getDominanceGroup() const;
	void		raiseActorFlag( NxActorFlag Flag );
	void		clearActorFlag( NxActorFlag Flag );
	bool		readActorFlag( NxActorFlag Flag ) const;
	bool		isDynamic() const;
	NxCompartment* getCompartment() const;

	void		setGlobalPose( const NxMat34& Pose );
	void		setGlobalPosition( const NxVec3& Pos );
	void		setGlobalOrientation( const NxMat33& Rot );
	void		setGlobalOrientationQuat( const NxQuat& Rot );
	NxMat34		getGlobalPose() const;
	NxVec3		getGlobalPosition() const;
	NxMat33		getGlobalOrientation() const;
	NxQuat		getGlobalOrientationQuat() const;
	/** where a kinematic actor is to be at the end of the next step */
	void		moveGlobalPose( const NxMat34& Pose );
	void		moveGlobalPosition( const NxVec3& Pos );
	void		moveGlobalOrientation( const NxMat33& Rot );
	void		moveGlobalOrientationQuat( const NxQuat& Rot );

	NxShape*	createShape( const NxShapeDesc& Desc );
	void		releaseShape( NxShape& Shape );
	NxU32		getNbShapes() const;
	NxShape* const* getShapes() const;

	void		setCMassOffsetLocalPose( const NxMat34& Pose );
	void		setCMassOffsetLocalPosition( const NxVec3& Pos );
	void		setCMassOffsetLocalOrientation( const NxMat33& Rot );
	void		setCMassOffsetGlobalPosition( const NxVec3& Pos );
	void		setCMassGlobalPose( const NxMat34& Pose );
	void		setCMassGlobalPosition( const NxVec3& Pos );
	NxMat34		getCMassLocalPose() const;
	NxVec3		getCMassLocalPosition() const;
	NxMat33		getCMassLocalOrientation() const;
	NxMat34		getCMassGlobalPose() const;
	NxVec3		getCMassGlobalPosition() const;
	NxMat33		getCMassGlobalOrientation() const;
	void		setMass( NxReal Mass );
	NxReal		getMass() const;
	void		setMassSpaceInertiaTensor( const NxVec3& Inertia );
	NxVec3		getMassSpaceInertiaTensor() const;
	NxMat33		getGlobalInertiaTensor() const;
	NxMat33		getGlobalInertiaTensorInverse() const;
	/** mass and inertia from the shapes: by a density, or scaled to a total mass (the other is 0) */
	bool		updateMassFromShapes( NxReal Density, NxReal TotalMass );

	void		setLinearDamping( NxReal Damping );
	NxReal		getLinearDamping() const;
	void		setAngularDamping( NxReal Damping );
	NxReal		getAngularDamping() const;
	void		setLinearVelocity( const NxVec3& Vel );
	void		setAngularVelocity( const NxVec3& Vel );
	NxVec3		getLinearVelocity() const;
	NxVec3		getAngularVelocity() const;
	void		setMaxAngularVelocity( NxReal MaxVel );
	NxReal		getMaxAngularVelocity() const;
	void		setCCDMotionThreshold( NxReal Threshold );
	NxReal		getCCDMotionThreshold() const;
	void		setLinearMomentum( const NxVec3& Momentum );
	void		setAngularMomentum( const NxVec3& Momentum );
	NxVec3		getLinearMomentum() const;
	NxVec3		getAngularMomentum() const;
	/** the velocity of a point of the actor given in the world */
	NxVec3		getPointVelocity( const NxVec3& Point ) const;
	NxVec3		getLocalPointVelocity( const NxVec3& Point ) const;

	void		addForceAtPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addForceAtLocalPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addLocalForceAtPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addLocalForceAtLocalPos( const NxVec3& Force, const NxVec3& Pos, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addForce( const NxVec3& Force, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addLocalForce( const NxVec3& Force, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addTorque( const NxVec3& Torque, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );
	void		addLocalTorque( const NxVec3& Torque, NxForceMode Mode = NX_FORCE, bool bWakeUp = true );

	bool		isGroupSleeping() const;
	bool		isSleeping() const;
	NxReal		getSleepLinearVelocity() const;
	void		setSleepLinearVelocity( NxReal Threshold );
	NxReal		getSleepAngularVelocity() const;
	void		setSleepAngularVelocity( NxReal Threshold );
	NxReal		getSleepEnergyThreshold() const;
	void		setSleepEnergyThreshold( NxReal Threshold );
	void		wakeUp( NxReal WakeCounterValue = 20.0f * 0.02f );
	void		putToSleep();
	void		raiseBodyFlag( NxBodyFlag Flag );
	void		clearBodyFlag( NxBodyFlag Flag );
	bool		readBodyFlag( NxBodyFlag Flag ) const;
	bool		saveBodyToDesc( NxBodyDesc& Desc );
	void		setSolverIterationCount( NxU32 Count );
	NxU32		getSolverIterationCount() const;
	void		recomputeAdaptiveForceCounters();
protected:
	NxActor() : userData(0) {}
	~NxActor() {}
};

/*-----------------------------------------------------------------------------
	Joints and effectors.
-----------------------------------------------------------------------------*/

class NxPulleyJoint;

class NxJoint
{
public:
	void* userData;

	void		setActors( NxActor* Actor0, NxActor* Actor1 );
	void		getActors( NxActor** Actor0, NxActor** Actor1 );
	void		setGlobalAnchor( const NxVec3& Anchor );
	void		setGlobalAxis( const NxVec3& Axis );
	NxVec3		getGlobalAnchor() const;
	NxVec3		getGlobalAxis() const;
	NxJointState getState();
	void		setBreakable( NxReal MaxForce, NxReal MaxTorque );
	void		getBreakable( NxReal& MaxForce, NxReal& MaxTorque );
	NxJointType	getType() const;
	void		setName( const char* Name );
	const char*	getName() const;
	NxScene&	getScene() const;
	NxD6Joint*	isD6Joint();
	NxPulleyJoint* isPulleyJoint();
protected:
	NxJoint() : userData(0) {}
	~NxJoint() {}
};

class NxD6Joint : public NxJoint
{
public:
	void loadFromDesc( const NxD6JointDesc& Desc );
	void saveToDesc( NxD6JointDesc& Desc );
	void setDrivePosition( const NxVec3& Position );
	void setDriveOrientation( const NxQuat& Orientation );
	void setDriveLinearVelocity( const NxVec3& LinVel );
	void setDriveAngularVelocity( const NxVec3& AngVel );
};

class NxPulleyJoint : public NxJoint
{
public:
	void loadFromDesc( const NxPulleyJointDesc& Desc );
	void saveToDesc( NxPulleyJointDesc& Desc );
};

/** A spring and a damper between a point of one actor and a point of another. */
class NxSpringAndDamperEffector
{
public:
	void* userData;

	void saveToDesc( NxSpringAndDamperEffectorDesc& Desc );
	/** the points are given in the world */
	void setBodies( NxActor* Body1, const NxVec3& Global1, NxActor* Body2, const NxVec3& Global2 );
	void setLinearSpring( NxReal DistCompressSaturate, NxReal DistRelaxed, NxReal DistStretchSaturate, NxReal MaxCompressForce, NxReal MaxStretchForce );
	void getLinearSpring( NxReal& DistCompressSaturate, NxReal& DistRelaxed, NxReal& DistStretchSaturate, NxReal& MaxCompressForce, NxReal& MaxStretchForce );
	void setLinearDamper( NxReal VelCompressSaturate, NxReal VelStretchSaturate, NxReal MaxCompressForce, NxReal MaxStretchForce );
	void getLinearDamper( NxReal& VelCompressSaturate, NxReal& VelStretchSaturate, NxReal& MaxCompressForce, NxReal& MaxStretchForce );
	NxScene& getScene() const;
protected:
	NxSpringAndDamperEffector() : userData(0) {}
	~NxSpringAndDamperEffector() {}
};

/*-----------------------------------------------------------------------------
	Cloth: a sheet of particles PhysX 3.4's cloth solver moves (NxCompatCloth.cpp). The calls are PhysX 2.7's,
	their defaults too; what 3.4's cloth has no counterpart for (pressure, tearing, two-way collision and
	attachment, the response coefficients) is kept as a value and read back, and does nothing.
-----------------------------------------------------------------------------*/

enum NxClothFlag
{
	NX_CLF_PRESSURE				= (1<<0),
	NX_CLF_STATIC				= (1<<1),
	NX_CLF_DISABLE_COLLISION	= (1<<2),
	NX_CLF_SELFCOLLISION		= (1<<3),
	NX_CLF_VISUALIZATION		= (1<<4),
	NX_CLF_GRAVITY				= (1<<5),
	NX_CLF_BENDING				= (1<<6),
	NX_CLF_BENDING_ORTHO		= (1<<7),
	NX_CLF_DAMPING				= (1<<8),
	NX_CLF_COLLISION_TWOWAY		= (1<<9),
	NX_CLF_TRIANGLE_COLLISION	= (1<<11),
	NX_CLF_TEARABLE				= (1<<12),
	NX_CLF_HARDWARE				= (1<<13),
	NX_CLF_COMDAMPING			= (1<<14),
	NX_CLF_VALIDBOUNDS			= (1<<15),
	NX_CLF_FLUID_COLLISION		= (1<<16)
};

enum NxClothAttachmentFlag
{
	NX_CLOTH_ATTACHMENT_TWOWAY		= (1<<0),
	NX_CLOTH_ATTACHMENT_TEARABLE	= (1<<1)
};

enum NxClothMeshFlags
{
	NX_CLOTH_MESH_TEARABLE	= (1<<8)
};

enum NxClothVertexFlags
{
	NX_CLOTH_VERTEX_ATTACHED	= (1<<0),
	NX_CLOTH_VERTEX_TEARABLE	= (1<<7)
};

enum NxMeshDataFlags
{
	NX_MDF_16_BIT_INDICES	= (1<<0)
};

enum NxMeshDataDirtyBufferFlags
{
	NX_MDF_VERTICES_POS_DIRTY		= (1<<0),
	NX_MDF_VERTICES_NORMAL_DIRTY	= (1<<1),
	NX_MDF_INDICES_DIRTY			= (1<<2),
	NX_MDF_PARENT_INDICES_DIRTY		= (1<<3)
};

/** Where a cloth writes its vertices, normals and triangles after each step: the application's own buffers. */
class NxMeshData
{
public:
	void*		verticesPosBegin;
	void*		verticesNormalBegin;
	NxI32		verticesPosByteStride;
	NxI32		verticesNormalByteStride;
	NxU32		maxVertices;
	NxU32*		numVerticesPtr;
	void*		indicesBegin;
	NxI32		indicesByteStride;
	NxU32		maxIndices;
	NxU32*		numIndicesPtr;
	void*		parentIndicesBegin;
	NxI32		parentIndicesByteStride;
	NxU32		maxParentIndices;
	NxU32*		numParentIndicesPtr;
	NxU32*		dirtyBufferFlagsPtr;
	NxU32		flags;
	const char*	name;

	NxMeshData()									{ setToDefault(); }
	void setToDefault()
	{
		verticesPosBegin = verticesNormalBegin = 0; verticesPosByteStride = verticesNormalByteStride = 0; maxVertices = 0; numVerticesPtr = 0;
		indicesBegin = 0; indicesByteStride = 0; maxIndices = 0; numIndicesPtr = 0;
		parentIndicesBegin = 0; parentIndicesByteStride = 0; maxParentIndices = 0; numParentIndicesPtr = 0;
		dirtyBufferFlagsPtr = 0; flags = 0; name = 0;
	}
	bool isValid() const							{ return true; }
};

class NxClothMeshDesc : public NxSimpleTriangleMesh
{
public:
	NxU32		vertexMassStrideBytes;
	NxU32		vertexFlagStrideBytes;
	const void*	vertexMasses;
	const void*	vertexFlags;

	NxClothMeshDesc()								{ Defaults(); }
	void setToDefault()								{ NxSimpleTriangleMesh::setToDefault(); Defaults(); }
	bool isValid() const							{ return numVertices >= 3 && numTriangles >= 1 && points && triangles && NxSimpleTriangleMesh::isValid(); }
private:
	void Defaults()									{ vertexMassStrideBytes = vertexFlagStrideBytes = 0; vertexMasses = vertexFlags = 0; }
};

class NxClothMesh
{
public:
	NxU32		getReferenceCount();
	bool		saveToDesc( NxClothMeshDesc& Desc ) const;
protected:
	NxClothMesh() {}
	~NxClothMesh() {}
};

class NxClothDesc
{
public:
	NxClothMesh*	clothMesh;
	NxMat34			globalPose;
	NxReal			thickness;
	NxReal			density;
	NxReal			bendingStiffness;
	NxReal			stretchingStiffness;
	NxReal			dampingCoefficient;
	NxReal			friction;
	NxReal			pressure;
	NxReal			tearFactor;
	NxReal			collisionResponseCoefficient;
	NxReal			attachmentResponseCoefficient;
	NxReal			attachmentTearFactor;
	NxReal			toFluidResponseCoefficient;
	NxReal			fromFluidResponseCoefficient;
	NxU32			solverIterations;
	NxVec3			externalAcceleration;
	NxReal			wakeUpCounter;
	NxReal			sleepLinearVelocity;
	NxMeshData		meshData;
	NxCollisionGroup collisionGroup;
	NxGroupsMask	groupsMask;
	NxBounds3		validBounds;
	NxReal			relativeGridSpacing;
	NxU32			flags;
	void*			userData;
	const char*		name;
	NxCompartment*	compartment;

	NxClothDesc()									{ setToDefault(); }
	void setToDefault()
	{
		clothMesh = 0; globalPose.id(); thickness = 0.01f; density = 1.0f; bendingStiffness = 1.0f; stretchingStiffness = 1.0f;
		dampingCoefficient = 0.5f; friction = 0.5f; pressure = 1.0f; tearFactor = 1.5f; collisionResponseCoefficient = 0.2f;
		attachmentResponseCoefficient = 0.2f; attachmentTearFactor = 1.5f; toFluidResponseCoefficient = fromFluidResponseCoefficient = 1.0f;
		solverIterations = 5; externalAcceleration.zero(); wakeUpCounter = 0.4f; sleepLinearVelocity = -1.0f; meshData.setToDefault();
		collisionGroup = 0; groupsMask.bits0 = groupsMask.bits1 = groupsMask.bits2 = groupsMask.bits3 = 0; validBounds.setEmpty();
		relativeGridSpacing = 0.25f; flags = NX_CLF_GRAVITY; userData = 0; name = 0; compartment = 0;
	}
	bool isValid() const							{ return clothMesh != 0 && thickness >= 0.0f && density > 0.0f; }
};

class NxCloth
{
public:
	void*		userData;

	NxScene&	getScene() const;
	NxClothMesh* getClothMesh() const;
	void		setGlobalPose( const NxMat34& Pose );
	NxU32		getNumberOfParticles();
	void		getPositions( void* Buffer, NxU32 ByteStride = sizeof(NxVec3) );
	void		setPositions( void* Buffer, NxU32 ByteStride = sizeof(NxVec3) );
	void		getVelocities( void* Buffer, NxU32 ByteStride = sizeof(NxVec3) );
	void		setVelocities( void* Buffer, NxU32 ByteStride = sizeof(NxVec3) );
	NxMeshData	getMeshData();
	void		getWorldBounds( NxBounds3& Bounds ) const;

	void		attachToShape( const NxShape* Shape, NxU32 AttachmentFlags );
	void		attachToCollidingShapes( NxU32 AttachmentFlags );
	void		detachFromShape( const NxShape* Shape );
	void		attachVertexToShape( NxU32 VertexId, const NxShape* Shape, const NxVec3& LocalPos, NxU32 AttachmentFlags );
	void		attachVertexToGlobalPosition( NxU32 VertexId, const NxVec3& Pos );
	void		freeVertex( NxU32 VertexId );
	void		attachToCore( NxActor* Actor, NxReal ImpulseThreshold, NxReal PenetrationDepth = 0.0f, NxReal MaxDeformationDistance = 0.0f );

	void		addForceAtVertex( const NxVec3& Force, NxU32 VertexId, NxForceMode Mode = NX_FORCE );
	void		setExternalAcceleration( NxVec3 Acceleration );
	NxVec3		getExternalAcceleration() const;
	bool		raycast( const NxRay& WorldRay, NxVec3& Hit, NxU32& VertexId );

	void		setFlags( NxU32 Flags );
	NxU32		getFlags() const;
	void		setThickness( NxReal Thickness );
	NxReal		getThickness() const;
	NxReal		getDensity() const;
	void		setBendingStiffness( NxReal Stiffness );
	NxReal		getBendingStiffness() const;
	void		setStretchingStiffness( NxReal Stiffness );
	NxReal		getStretchingStiffness() const;
	void		setDampingCoefficient( NxReal Damping );
	NxReal		getDampingCoefficient() const;
	void		setFriction( NxReal Friction );
	NxReal		getFriction() const;
	void		setPressure( NxReal Pressure );
	NxReal		getPressure() const;
	void		setTearFactor( NxReal Factor );
	NxReal		getTearFactor() const;
	void		setAttachmentTearFactor( NxReal Factor );
	NxReal		getAttachmentTearFactor() const;
	void		setCollisionResponseCoefficient( NxReal Coefficient );
	NxReal		getCollisionResponseCoefficient() const;
	void		setAttachmentResponseCoefficient( NxReal Coefficient );
	NxReal		getAttachmentResponseCoefficient() const;
	void		setSolverIterations( NxU32 Iterations );
	NxU32		getSolverIterations() const;
	void		setSleepLinearVelocity( NxReal Threshold );
	NxReal		getSleepLinearVelocity() const;
	void		setGroup( NxCollisionGroup Group );
	NxCollisionGroup getGroup() const;
	void		setGroupsMask( const NxGroupsMask& Mask );
	const NxGroupsMask getGroupsMask() const;
	void		setValidBounds( const NxBounds3& Bounds );
	void		getValidBounds( NxBounds3& Bounds ) const;

	bool		isSleeping() const;
	void		wakeUp( NxReal WakeCounterValue = 0.4f );
	void		putToSleep();
protected:
	NxCloth() : userData(0) {}
	~NxCloth() {}
};
/*-----------------------------------------------------------------------------
	Scene.
-----------------------------------------------------------------------------*/

class NxCompartment
{
public:
	NxCompartmentType	getType() const				{ return NX_SCT_RIGIDBODY; }
	NxU32				getDeviceCode() const		{ return NX_DC_CPU; }
	void				setTiming( NxReal MaxTimestep = 1.0f / 60.0f, NxU32 MaxIter = 8, NxTimeStepMethod Method = NX_TIMESTEP_FIXED ) {}
	void				getTiming( NxReal& MaxTimestep, NxU32& MaxIter, NxTimeStepMethod& Method, NxU32* NumSubSteps = 0 ) const	{ MaxTimestep = 1.0f / 60.0f; MaxIter = 8; Method = NX_TIMESTEP_FIXED; if( NumSubSteps ) *NumSubSteps = 0; }
	bool				checkResults( bool bBlock = false )		{ return true; }
	bool				fetchResults( bool bBlock = false )		{ return true; }
};

/** Ray queries asked now and answered at execute(), through the report given when the object was made. */
class NxSceneQuery
{
public:
	NxSceneQueryReport* getReport();
	NxSceneQueryExecuteMode getExecuteMode();
	void execute();
	bool finish( bool bBlock = false );
	bool raycastAnyShape( const NxRay& WorldRay, NxShapesType ShapesType = NX_ALL_SHAPES, NxU32 Groups = 0xffffffff, NxReal MaxDist = NX_MAX_F32, const NxGroupsMask* GroupsMask = 0, NxShape** Cache = 0, void* UserData = 0 ) const;
protected:
	NxSceneQuery() {}
	~NxSceneQuery() {}
};

class NxScene
{
public:
	void* userData;

	bool		saveToDesc( NxSceneDesc& Desc ) const;
	NxU32		getFlags() const;
	NxSimulationType getSimType() const;
	void		setGravity( const NxVec3& Gravity );
	void		getGravity( NxVec3& Gravity );

	NxActor*	createActor( const NxActorDescBase& Desc );
	void		releaseActor( NxActor& Actor );
	NxJoint*	createJoint( const NxJointDesc& Desc );
	void		releaseJoint( NxJoint& Joint );
	NxSpringAndDamperEffector* createSpringAndDamperEffector( const NxSpringAndDamperEffectorDesc& Desc );
	void		releaseEffector( NxSpringAndDamperEffector& Effector );
	NxMaterial*	createMaterial( const NxMaterialDesc& Desc );
	void		releaseMaterial( NxMaterial& Material );
	NxCompartment* createCompartment( const NxCompartmentDesc& Desc );
	NxU32		getNbCompartments() const;
	NxSceneQuery* createSceneQuery( const NxSceneQueryDesc& Desc );
	bool		releaseSceneQuery( NxSceneQuery& Query );

	void		setActorPairFlags( NxActor& ActorA, NxActor& ActorB, NxU32 Flags );
	NxU32		getActorPairFlags( NxActor& ActorA, NxActor& ActorB ) const;
	void		setShapePairFlags( NxShape& ShapeA, NxShape& ShapeB, NxU32 Flags );
	NxU32		getShapePairFlags( NxShape& ShapeA, NxShape& ShapeB ) const;
	void		setGroupCollisionFlag( NxCollisionGroup Group1, NxCollisionGroup Group2, bool bEnable );
	bool		getGroupCollisionFlag( NxCollisionGroup Group1, NxCollisionGroup Group2 ) const;
	void		setActorGroupPairFlags( NxActorGroup Group1, NxActorGroup Group2, NxU32 Flags );
	NxU32		getActorGroupPairFlags( NxActorGroup Group1, NxActorGroup Group2 ) const;
	void		setDominanceGroupPair( NxDominanceGroup Group1, NxDominanceGroup Group2, NxReal Dominance0, NxReal Dominance1 );
	/** two shapes collide when ((Mask0 Op0 Constant0) Op2 (Mask1 Op1 Constant1)) is non-zero the way FilterBool says */
	void		setFilterOps( NxFilterOp Op0, NxFilterOp Op1, NxFilterOp Op2 );
	void		setFilterBool( bool bFlag );
	void		setFilterConstant0( const NxGroupsMask& Mask );
	void		setFilterConstant1( const NxGroupsMask& Mask );

	NxU32		getNbActors() const;
	NxActor**	getActors();
	NxU32		getNbStaticShapes() const;
	NxU32		getNbDynamicShapes() const;
	NxU32		getNbJoints() const;
	NxCloth*	createCloth( const NxClothDesc& Desc );
	void		releaseCloth( NxCloth& Cloth );
	NxU32		getNbCloths() const;
	NxCloth**	getCloths();
	NxU32		getNbMaterials() const;
	NxMaterial*	getMaterialFromIndex( NxMaterialIndex Index );
	NxMaterialIndex getHighestMaterialIndex() const;

	void		setTiming( NxReal MaxTimestep = 1.0f / 60.0f, NxU32 MaxIter = 8, NxTimeStepMethod Method = NX_TIMESTEP_FIXED );
	void		getTiming( NxReal& MaxTimestep, NxU32& MaxIter, NxTimeStepMethod& Method, NxU32* NumSubSteps = 0 ) const;
	const NxDebugRenderable* getDebugRenderable();
	void		getStats( NxSceneStats& Stats ) const;
	const NxSceneStats2* getStats2() const;
	const NxProfileData* readProfileData( bool bClearData );

	/** advance by ElapsedTime, in steps of the timing's length; the results are there after fetchResults */
	void		simulate( NxReal ElapsedTime );
	bool		checkResults( NxSimulationStatus Status, bool bBlock = false );
	bool		fetchResults( NxSimulationStatus Status, bool bBlock = false, NxU32* ErrorState = 0 );
	void		flushStream();
	void		flushCaches();
	bool		isWritable();

	bool		raycastAnyShape( const NxRay& WorldRay, NxShapesType ShapesType, NxU32 Groups = 0xffffffff, NxReal MaxDist = NX_MAX_F32, const NxGroupsMask* GroupsMask = 0, NxShape** Cache = 0 ) const;
	NxShape*	raycastClosestShape( const NxRay& WorldRay, NxShapesType ShapesType, NxRaycastHit& Hit, NxU32 Groups = 0xffffffff, NxReal MaxDist = NX_MAX_F32, NxU32 HintFlags = 0xffffffff, const NxGroupsMask* GroupsMask = 0, NxShape** Cache = 0 ) const;

	void		setUserContactReport( NxUserContactReport* Report );
	NxUserContactReport* getUserContactReport() const;
	void		setUserNotify( NxUserNotify* Notify );
	NxUserNotify* getUserNotify() const;
	void		setUserContactModify( NxUserContactModify* Modify );
	NxUserContactModify* getUserContactModify() const;
protected:
	NxScene() : userData(0) {}
	~NxScene() {}
};

/*-----------------------------------------------------------------------------
	The library object.
-----------------------------------------------------------------------------*/

class NxPhysicsSDK
{
public:
	bool		setParameter( NxParameter Param, NxReal Value );
	NxReal		getParameter( NxParameter Param ) const;
	NxScene*	createScene( const NxSceneDesc& Desc );
	void		releaseScene( NxScene& Scene );
	NxU32		getNbScenes() const;
	NxScene*	getScene( NxU32 Index );
	NxTriangleMesh* createTriangleMesh( const NxStream& Stream );
	void		releaseTriangleMesh( NxTriangleMesh& Mesh );
	NxU32		getNbTriangleMeshes() const;
	NxHeightField* createHeightField( const NxHeightFieldDesc& Desc );
	void		releaseHeightField( NxHeightField& HeightField );
	NxCCDSkeleton* createCCDSkeleton( const NxSimpleTriangleMesh& Mesh );
	void		releaseCCDSkeleton( NxCCDSkeleton& Skeleton );
	NxConvexMesh* createConvexMesh( const NxStream& Stream );
	void		releaseConvexMesh( NxConvexMesh& Mesh );
	NxU32		getNbConvexMeshes() const;
	NxClothMesh* createClothMesh( NxStream& Stream );
	void		releaseClothMesh( NxClothMesh& Mesh );
	NxU32		getNbClothMeshes() const;
	NxU32		getInternalVersion( NxU32& ApiRev, NxU32& DescRev, NxU32& BranchId ) const;
	NxHWVersion	getHWVersion() const;
	NxU32		getNbPPUs() const;
	NxFoundationSDK& getFoundationSDK() const;
protected:
	NxPhysicsSDK() {}
	~NxPhysicsSDK() {}
};

NxPhysicsSDK* NxCreatePhysicsSDK( NxU32 SdkVersion, NxUserAllocator* Allocator = 0, NxUserOutputStream* OutputStream = 0 );
void NxReleasePhysicsSDK( NxPhysicsSDK* Sdk );

/*-----------------------------------------------------------------------------
	Cooking: geometry into the form the library loads.
-----------------------------------------------------------------------------*/

bool NxInitCooking( NxUserAllocator* Allocator = 0, NxUserOutputStream* OutputStream = 0 );
void NxCloseCooking();
bool NxSetCookingParams( const NxCookingParams& Params );
const NxCookingParams& NxGetCookingParams();
bool NxCookTriangleMesh( const NxTriangleMeshDesc& Desc, NxStream& Stream );
bool NxCookConvexMesh( const NxConvexMeshDesc& Desc, NxStream& Stream );
bool NxCookClothMesh( const NxClothMeshDesc& Desc, NxStream& Stream );

/**
 * The engine keeps a mesh that nothing uses alive for a few frames by writing its reference count: with PhysX 2
 * into the object's memory, here through these.
 */
void NxCompatSetReferenceCount( NxTriangleMesh* Mesh, NxU32 Count );
void NxCompatSetReferenceCount( NxConvexMesh* Mesh, NxU32 Count );

/**
 * Set by the application: says what a body belongs to from its userData. With NXCOMPAT_NANCHECK in the
 * environment the layer reports the first body whose numbers are not finite, and names it through this.
 */
extern void (*GNxCompatDescribeBody)( void* UserData, char* Out, int OutSize );

/** The velocity of a point of an actor given in the world; zero for no actor. */
inline NxVec3 NxGetPointVelocity( NxActor* Actor, const NxVec3& Point )
{
	return Actor ? Actor->getPointVelocity(Point) : NxVec3( 0.0f, 0.0f, 0.0f );
}

#endif
