/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class PathGoalEvaluator extends Object
	native(AI);

cpptext
{
	// Interface
	virtual UBOOL InitialAbortCheck( ANavigationPoint* Start, APawn* Pawn );
	virtual UBOOL EvaluateGoal(ANavigationPoint*& PossibleGoal, APawn* Pawn);
	virtual UBOOL DetermineFinalGoal( ANavigationPoint*& out_GoalNav );
}

/** Next goal evaluator */
var const PathGoalEvaluator NextEvaluator;

/** Goal that was reached */
var const NavigationPoint GeneratedGoal;

/** maximum number of NavigationPoints to test before giving up */
var const int MaxPathVisits;

defaultproperties
{
	MaxPathVisits=768
}
