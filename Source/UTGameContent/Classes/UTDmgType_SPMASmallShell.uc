/**
 * Copyright 1998-2007 Epic Games, Inc. All Rights Reserved.
 */

class UTDmgType_SPMASmallShell extends UTDamageType;

defaultproperties
{
	KillStatsName=KILLS_SPMACANNON
	DeathStatsName=DEATHS_SPMACANNON
	SuicideStatsName=SUICIDES_SPMACANNON
	DamageWeaponClass=class'UTVWeap_SPMACannon_Content'
	DamageWeaponFireMode=0
	bKRadialImpulse=true
	bComplainFriendlyFire=false
}
