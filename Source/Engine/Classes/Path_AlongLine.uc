/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class Path_AlongLine extends PathConstraint
	native(AI);

cpptext
{
	// Interface
	virtual UBOOL EvaluatePath( UReachSpec* Spec, APawn* Pawn, INT& out_Cost );
}

/** Direction to move in */
var Vector	Direction;

static function bool AlongLine( Pawn P, Vector Dir )
{
	local Path_AlongLine Con;

	if( P != None && !IsZero( Dir ) )
	{
		Con = new class'Path_AlongLine';
		if( Con != None )
		{
			Con.Direction = Dir;
			P.AddPathConstraint( Con );
			return TRUE;
		}
	}

	return FALSE;
}

defaultproperties
{
}
