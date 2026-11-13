/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class Goal_AtActor extends PathGoalEvaluator
	native(AI);

cpptext
{
	// Interface
	virtual UBOOL InitialAbortCheck( ANavigationPoint* Start, APawn* Pawn );
	virtual UBOOL EvaluateGoal(ANavigationPoint*& PossibleGoal, APawn* Pawn);
	virtual UBOOL DetermineFinalGoal( ANavigationPoint*& out_GoalNav );
}

/** Actor to reach */
var Actor GoalActor;
/** Within this acceptable distance */
var float GoalDist;
/** Should keep track of cheapest path even if don't reach goal */
var bool  bKeepPartial;

static function bool AtActor( Pawn P, Actor Goal, optional float Dist, optional bool bReturnPartial )
{
	local Goal_AtActor	Eval;
	local Pawn			GoalPawn;
	local Controller	GoalController;
	local float			AnchorDist;

	if( P != None )
	{
		GoalPawn = Pawn(Goal);
		GoalController = Controller(Goal);
		if( GoalController != None )
		{
			if( GoalController.Pawn != None )
			{
				GoalPawn = GoalController.Pawn;
			}
			else
			{
				Goal = None;
			}
		}
		if( GoalPawn != None )
		{
			Goal = GoalPawn.GetBestAnchor( GoalPawn, GoalPawn.Location, FALSE, FALSE, AnchorDist );
		}

		if( Goal != None )
		{
			Eval = new class'Goal_AtActor';
			if( Eval != None )
			{
				Eval.GoalActor		= Goal;
				Eval.GoalDist		= Dist;
				Eval.bKeepPartial	= bReturnPartial;
				P.AddGoalEvaluator( Eval );
				return TRUE;
			}
		}
	}

	return FALSE;
}

defaultproperties
{
}
