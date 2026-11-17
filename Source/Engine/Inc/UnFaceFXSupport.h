/*=============================================================================
	UnFaceFXSupport.h: FaceFX support.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#if WITH_FACEFX

#include "FxSDK.h"
#include "FxMemory.h"
#include "FxActor.h"
#include "FxActorInstance.h"
#include "FxArchiveStoreFile.h"
#include "FxArchiveStoreMemory.h"

// Set this to 1 to log FaceFX performance timing data to the log.
#define LOG_FACEFX_PERF 0

// Initialize FaceFX.
void UnInitFaceFX( void );
// Shut down FaceFX.
void UnShutdownFaceFX( void );


#endif // WITH_FACEFX
