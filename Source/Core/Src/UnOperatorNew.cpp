/*=============================================================================
	UnOperatorNew.cpp: The program's operator new and delete on the engine's allocator, for a build in which
	they cannot be inline (UnFile.h: UT3_GLOBAL_OPERATOR_NEW).
=============================================================================*/

#include "CorePrivate.h"

#if UT3_GLOBAL_OPERATOR_NEW

void* operator new( size_t Size )
{
	return appMalloc( Size );
}
void* operator new[]( size_t Size )
{
	return appMalloc( Size );
}
void operator delete( void* Ptr ) noexcept
{
	appFree( Ptr );
}
void operator delete[]( void* Ptr ) noexcept
{
	appFree( Ptr );
}
// (what a library compiled with sized deallocation calls)
void operator delete( void* Ptr, size_t ) noexcept
{
	appFree( Ptr );
}
void operator delete[]( void* Ptr, size_t ) noexcept
{
	appFree( Ptr );
}

#endif
