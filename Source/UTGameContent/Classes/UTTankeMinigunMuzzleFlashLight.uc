/**
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */


class UTTankeMinigunMuzzleFlashLight extends UTExplosionLight;

defaultproperties
{
	HighDetailFrameTime=+0.02
	Brightness=8
	Radius=192
	LightColor=(R=255,G=255,B=255,A=255)

	TimeShift=((StartTime=0.0,Radius=192,Brightness=15,LightColor=(R=255,G=255,B=255,A=255)),(StartTime=0.1,Radius=96,Brightness=6,LightColor=(R=255,G=255,B=128,A=255)),(StartTime=0.15,Radius=64,Brightness=0,LightColor=(R=255,G=255,B=64,A=255)))
}
