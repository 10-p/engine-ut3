/*=============================================================================
	LaunchPrivate.h: Unreal launcher.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#define WARGAME		1
#define UTGAME		2
#define EXAMPLEGAME 3
#define GEARGAME	4

//@warning: this needs to be the very first include
#if _WINDOWS && UT3_WITH_UNREALED
#include "UnrealEd.h"
#elif UT3_WITH_EDITOR_COMMANDLETS
#include "Editor.h"
#endif

#include "Engine.h"
#include "UnIpDrv.h"
#if GAMENAME == UTGAME
#include "UWeb.h"
#endif

#if _WINDOWS
#include "WinDrv.h"
#endif

#if PLATFORM_UNIX && UT3_WITH_SDLDRV
#include "SDLDrv.h"
#endif

#if UT3_WITH_SDL2
#include "SDL2Drv.h"
#endif

// Includes for CIS.
#if CHECK_NATIVE_CLASS_SIZES
#include "EngineMaterialClasses.h"
#include "EnginePhysicsClasses.h"
#include "EngineSequenceClasses.h"
#include "EngineUserInterfaceClasses.h"
#include "EngineUIPrivateClasses.h"
#include "EngineUISequenceClasses.h"
#include "EngineSoundClasses.h"
#include "EngineInterpolationClasses.h"
#include "EngineParticleClasses.h"
#include "EngineAIClasses.h"
#include "EngineAnimClasses.h"
#include "EngineDecalClasses.h"
#include "EngineFogVolumeClasses.h"
#include "EnginePrefabClasses.h"
//#include "EngineTerrainClasses.h" // included by UnTerrain.h below
#include "EngineFoliageClasses.h"
#include "EngineSpeedTreeClasses.h"
#include "UnTerrain.h"
#include "UnCodecs.h"
#include "GameFrameworkClasses.h"
#include "GameFrameworkAnimClasses.h"
#include "UnrealScriptTestClasses.h"
#if UT3_WITH_UNREALED
#include "UnrealEdPrivateClasses.h"
#endif
#if GAMENAME == WARGAME
#include "WarfareGameClasses.h"
#include "WarfareGameCameraClasses.h"
#include "WarfareGameSequenceClasses.h"
#include "WarfareGameSpecialMovesClasses.h"
#include "WarfareGameVehicleClasses.h"
#include "WarfareGameSoundClasses.h"
#include "WarfareGameAIClasses.h"
#include "WarfareEditorClasses.h"
#elif GAMENAME == GEARGAME
#include "GearGameClasses.h"
#include "GearGameCameraClasses.h"
#include "GearGameSequenceClasses.h"
#include "GearGameSpecialMovesClasses.h"
#include "GearGameVehicleClasses.h"
#include "GearGameSoundClasses.h"
#include "GearGameAIClasses.h"
#include "GearEditorClasses.h"
#include "GearGameWeaponClasses.h"
#include "GearGameUIClasses.h"
#elif GAMENAME == UTGAME
#include "UTGameClasses.h"
#include "UTGameAnimationClasses.h"
#include "UTGameSequenceClasses.h"
#include "UTGameUIClasses.h"
#include "UTGamevehicleClasses.h"
#include "UTGameAIClasses.h"
#include "UTGameOnslaughtClasses.h"
#include "UTGameUIFrontEndClasses.h"
#if UT3_WITH_UNREALED
#include "UTEditorClasses.h"
#endif
#elif GAMENAME == EXAMPLEGAME
#include "ExampleGameClasses.h"
#if UT3_WITH_UNREALED
#include "ExampleEditorClasses.h"
#endif
#else
#error Hook up your game name here
#endif
#if UT3_WITH_EDITOR_COMMANDLETS
#include "Editor.h"
#endif
#endif

#include "FMallocAnsi.h"
#include "FMallocDebug.h"
#include "FMallocProfiler.h"
#include "FMallocProxySimpleTrack.h"
#include "FMallocProxySimpleTag.h"
#include "FMallocThreadSafeProxy.h"
#include "FFeedbackContextAnsi.h"
#include "FCallbackDevice.h"
#include "FConfigCacheIni.h"
#include "LaunchEngineLoop.h"

#if _WINDOWS
#include "FMallocWindows.h"
#include "FFeedbackContextWindows.h"
#include "FFileManagerWindows.h"
#include "UnThreadingWindows.h"
#elif PLATFORM_UNIX
#include "FFileManagerUnix.h"
#include "UnThreadingUnix.h"
#else
#error Please define your platform.
#endif

