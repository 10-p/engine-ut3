/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#ifndef _INC_ALAUDIO
#define _INC_ALAUDIO

/*-----------------------------------------------------------------------------
	Dependencies.
-----------------------------------------------------------------------------*/

#include "Core.h"
#include "Engine.h"
#include "EngineAudioDeviceClasses.h"
#include "EngineSoundNodeClasses.h"
#include "UnAudioEffect.h"

#if _MSC_VER
	#pragma pack(push,8)
		#include <mmsystem.h>
	#pragma pack(pop)
	#undef PlaySound
#endif

/*-----------------------------------------------------------------------------
	Audio public includes.
-----------------------------------------------------------------------------*/

#include "ALAudioDevice.h"

// OpenAL function prototypes.
// (in the web build OpenAL Soft is linked in and has functions of these very names: the pointers get a namespace)
#if PLATFORM_WEB
namespace UT3AL {
#endif
#define AL_EXT( name, strname ) extern UBOOL SUPPORTS##name;
#define AL_PROC( name, strname, ret, func, parms ) extern ret ( CDECL * func ) parms;
#include "ALFuncs.h"
#undef AL_EXT
#undef AL_PROC
#if PLATFORM_WEB
}
using namespace UT3AL;
#endif



#endif

