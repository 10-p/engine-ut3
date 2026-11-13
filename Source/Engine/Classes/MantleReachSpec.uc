/**
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */


class MantleReachSpec extends ForcedReachSpec
	native;


cpptext
{
	virtual INT CostFor(APawn* P);
	virtual FVector GetForcedPathSize( class ANavigationPoint* Start, class ANavigationPoint* End, AScout* Scout );
	void ReInitialize();
}

defaultproperties
{
	ForcedPathSizeName=Common
	bSkipPrune=TRUE
}
