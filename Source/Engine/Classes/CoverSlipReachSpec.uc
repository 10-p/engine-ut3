/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class CoverSlipReachSpec extends ForcedReachSpec
	native;

cpptext
{
	virtual INT CostFor(APawn* P);
}

// Value CoverLink.ECoverDirection for movement direction along this spec
var() editconst Byte SpecDirection;

defaultproperties
{
	ForcedPathSizeName=Common
	bSkipPrune=TRUE
}
