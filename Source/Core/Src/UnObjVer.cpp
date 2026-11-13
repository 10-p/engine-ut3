/*=============================================================================
	UnObjVer.cpp: Unreal version definitions.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "CorePrivate.h"

// Used by the build system to set the Windows version number - it is defined as MAJOR.MINOR.ENGINE.PRIVATE
#define MAJOR_VERSION			1
#define MINOR_VERSION			0
#define PRIVATE_VERSION			131

// Defined separately so the build script can get to it easily (DO NOT CHANGE THIS MANUALLY)
// the engine build retail UT3 2.1 reports; packages it saved must not count as newer than the engine
#define	ENGINE_VERSION	3809

#define	BUILT_FROM_CHANGELIST	208373


INT	GEngineVersion				= ENGINE_VERSION;
INT	GBuiltFromChangeList		= BUILT_FROM_CHANGELIST;

INT	GEngineMinNetVersion		= 3077;
INT	GEngineNegotiationVersion	= 3077;

// @see UnObjVer.h for the list of changes/defines
INT	GPackageFileVersion			= VER_LATEST_ENGINE;
INT	GPackageFileMinVersion		= 491;
INT	GPackageFileLicenseeVersion = VER_LATEST_ENGINE_LICENSEE;
INT GPackageFileCookedContentVersion = VER_LATEST_COOKED_PACKAGE;

