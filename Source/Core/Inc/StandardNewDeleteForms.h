/*=============================================================================
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef __STANDARDNEWDELETEFORMS_H_
#define __STANDARDNEWDELETEFORMS_H_


#include <new>

/**
 * This base supplies a standard implementation of all forms of
 * new/delete. This allows a class to inherit from this class
 * and use a using declaration to promote forms that it would
 * otherwise hide by overloading only a subset of the forms.
 *
 * This class was taken directly from Effective C++, 3rd Ed.
 * Item 52 (???).
 */
class StandardNewDeleteForms
{
public: 

	// normal new & delete
	static void *operator new(std::size_t size) 
	{	
		return ::operator new (size);	
	}
	static void operator delete(void *memory) throw()
	{	
		::operator delete(memory);
	}

	// placement new/delete
	static void *operator new(std::size_t size, void *ptr) throw()
	{	
		return ::operator new (size, ptr);	
	}
	static void operator delete(void *p1, void *p2) throw()				
	{	
		::operator delete(p1, p2);
	}

	// no throw new delete
	static void *operator new(std::size_t size, const std::nothrow_t&nt) throw()
	{
		return ::operator new(size, nt);
	}
	static void operator delete(void *p, const std::nothrow_t&nt) throw()
	{	
		::operator delete(p);
	}
};

// Example usage: Actually, this would be a useful class...
/*
template <class GlobalStaticAllocator>
class GlobalStaticAllocatableClass : public StandardNewDeleteForms
{
public:
	// don't hide forms of new/delete unncessarily
	using StandardNewDeleteForms::operator new;
	using StandardNewDeleteForms::operator delete;

	void* __cdecl operator new(size_t size )			{ return GlobalStaticAllocator::Allocate(size);	}  
	void* __cdecl operator new[](size_t size)			{ return GlobalStaticAllocator::Allocate(size);	}  
	void __cdecl operator delete(void *rawMemory )			{ GlobalStaticAllocator::Deallocate(rawMemory); }  
	void __cdecl operator delete[](void *rawMemory )		{ GlobalStaticAllocator::Deallocate(rawMemory); } 
};
*/

#endif //__STANDARDNEWDELETEFORMS_H_
