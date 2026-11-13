/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class UTDmgType_HellBenderPrimary extends UTDamageType
	abstract;

/** SpawnHitEffect()
 * Possibly spawn a custom hit effect
 */
static function SpawnHitEffect(Pawn P, float Damage, vector Momentum, name BoneName, vector HitLocation)
{
	local UTEmit_VehicleHit BF;

	if ( Vehicle(P) != None )
	{
		BF = P.spawn(class'UTEmit_VehicleHit',P,, HitLocation, rotator(Momentum));
		BF.AttachTo(P, BoneName);
	}
}

defaultproperties
{
	KillStatsName=KILLS_HELLBENDERPRIMARY
	DeathStatsName=DEATHS_HELLBENDERPRIMARY
	SuicideStatsName=SUICIDES_HELLBENDERPRIMARY
	DamageWeaponClass=class'UTVWeap_HellBenderPrimary'
	DamageWeaponFireMode=0
	VehicleDamageScaling=0.85
}
