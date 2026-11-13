/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class PathConstraint extends Object
	native(AI);
	
cpptext
{
	// Interface
	virtual UBOOL EvaluatePath( UReachSpec* Spec, APawn* Pawn, INT& out_Cost );
}

/** Next constraint in the list */
var const PathConstraint NextConstraint;

defaultproperties
{
}