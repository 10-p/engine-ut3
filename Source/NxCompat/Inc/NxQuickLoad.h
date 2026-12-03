// NxQuickLoad's calls, as the engine makes them with USE_QUICKLOAD_CONVEX (its default, the retail game's): a hull
// cooked for it is three dwords (the memory the library's mesh takes, for its allocator) and then a cooked hull as
// NxCookConvexMesh writes it. The layer reads the hull behind the three dwords; its allocator passes every block on.
#ifndef NXQUICKLOAD_H
#define NXQUICKLOAD_H

#include "NxCompat.h"

class NxQuickLoadAllocator : public NxUserAllocator
{
public:
	NxQuickLoadAllocator( NxUserAllocator& Allocator, NxU32 Alignment = 4 ) : Wrapped(&Allocator) {}
	virtual void* mallocDEBUG( size_t Size, const char* Filename, int Line )	{ return Wrapped->mallocDEBUG( Size, Filename, Line ); }
	virtual void* malloc( size_t Size )											{ return Wrapped->malloc( Size ); }
	virtual void* realloc( void* Memory, size_t Size )							{ return Wrapped->realloc( Memory, Size ); }
	virtual void free( void* Memory )											{ Wrapped->free( Memory ); }
private:
	NxUserAllocator* Wrapped;
};

bool NxQuickLoadInit( NxPhysicsSDK* Sdk );
bool NxCookQLConvexMesh( const NxConvexMeshDesc& Desc, NxStream& Stream );
NxConvexMesh* NxCreateQLConvexMesh( NxStream& Stream );
void NxReleaseQLConvexMesh( NxConvexMesh& Mesh );

#endif
