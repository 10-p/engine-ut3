/**
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */


class CoverSlotMarker extends NavigationPoint
	native;

cpptext
{
	FVector GetMarkerLocation( AScout* Scout );
	virtual void addReachSpecs(AScout* Scout, UBOOL bOnlyChanged);
	virtual void AddForcedSpecs( AScout *Scout );
	virtual UBOOL CanConnectTo(ANavigationPoint* Nav, UBOOL bCheckDistance);
	virtual UBOOL ShouldBeBased()
	{
		// don't base since we're set directly to the slot location
		return FALSE;
	}

	UBOOL PlaceScout(AScout *Scout);
	virtual UBOOL CanPrunePath(INT index);
	virtual UClass* GetReachSpecClass( ANavigationPoint* Nav, UClass* ReachSpecClass );


}

var() editconst CoverInfo	OwningSlot;

event PostBeginPlay()
{
	super.PostBeginPlay();

	if (OwningSlot.Link != None)
	{
		bBlocked = OwningSlot.Link.bBlocked;
	}
}

simulated native function Vector  GetSlotLocation();
simulated native function Rotator GetSlotRotation();

/** Returns true if the specified controller is able to claim this slot. */
final native function bool IsValidClaim( Controller ChkClaim, optional bool bSkipTeamCheck, optional bool bSkipOverlapCheck );

defaultproperties
{
	bCollideWhenPlacing=FALSE
	bSpecialMove=TRUE

	// Jump up cost so AI tends to pathfind through open areas
	// instead of along walls
	Cost=300

	Components.Remove(Sprite)
	Components.Remove(Sprite2)
	Components.Remove(Arrow)

	Begin Object Name=CollisionCylinder
		CollisionRadius=40.f
		CollisionHeight=40.f
	End Object

	Abbrev="CSM"
}
