/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class Path_TowardGoal extends PathConstraint
	native(AI);

cpptext
{
	// Interface
	virtual UBOOL EvaluatePath( UReachSpec* Spec, APawn* Pawn, INT& out_Cost );
}

/** Goal trying to find path toward */
var Actor	GoalActor;

static function bool TowardGoal( Pawn P, Actor Goal )
{
	local Path_TowardGoal Con;

	if( P != None && Goal != None )
	{
		Con = new class'Path_TowardGoal';
		if( Con != None )
		{
			Con.GoalActor = Goal;
			P.AddPathConstraint( Con );
			return TRUE;
		}
	}

	return FALSE;
}

defaultproperties
{
}
