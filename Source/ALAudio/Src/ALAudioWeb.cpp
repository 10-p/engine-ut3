/*=============================================================================
	ALAudioWeb.cpp: the OpenAL functions of the library that is linked into the web build.

	Elsewhere the audio device loads OpenAL as a library at run time and looks its functions up by name. In a
	browser OpenAL Soft is part of the program: this file gives the device the same lookup over the linked
	functions. It sees OpenAL's real declarations and nothing of the engine (the device's own function pointers
	carry the same names).
=============================================================================*/

#include <string.h>
// (the EFX functions are declared only on request)
#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/efx.h>

struct FLinkedALFunction
{
	const char* Name;
	void* Address;
};

// The device's list: the core and EFX functions are in the library; Creative's EAX ones are not.
#define UT3AL_ENTRY_AL(func)		{ #func, (void*)&::func },
#define UT3AL_ENTRY_EFX(func)		{ #func, (void*)&::func },
#define UT3AL_ENTRY_EAX4(func)
#define UT3AL_ENTRY_EAXRAM(func)
#define AL_EXT( name, strname )
#define AL_PROC( name, strname, ret, func, parms ) UT3AL_ENTRY##name(func)

static const FLinkedALFunction GLinkedALFunctions[] =
{
#include "ALFuncs.h"
	{ 0, 0 }
};

/** The linked OpenAL function of that name, or NULL. */
void* UT3ALFindLinkedFunction( const char* Name )
{
	for( const FLinkedALFunction* Function = GLinkedALFunctions; Function->Name; Function++ )
	{
		if( strcmp(Function->Name,Name) == 0 )
		{
			return Function->Address;
		}
	}
	return 0;
}
