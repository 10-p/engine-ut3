/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

/** special subclass of MatineeActor for UTSeqAct_TurretTrack that handles the special cases of the turret movement */
class UTTurretTrackActor extends MatineeActor
	native;


cpptext
{
	virtual void PreNetReceive();
	virtual void PostNetReceive();
}
