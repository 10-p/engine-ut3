/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "UT3ScriptPatches.h"

// The patches are files of the game folder, read here (UT3ScriptPatches.h): none is compiled in.
void BuildPatchList( TArray<FLinkerPatchData*>& PackagePatches )
{
	UT3BuildScriptPatchList( PackagePatches );
}
