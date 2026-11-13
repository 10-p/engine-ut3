/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class UTVehicleSimTank extends SVehicleSimTank
	native(Vehicle);

/** When driving into something, reduce friction on the wheels. */
var()	float		FrontalCollisionGripFactor;

/** When no steering - How quickly to get tracks to same speed. */
var()	float		EqualiseTrackSpeed;


cpptext
{
	virtual void UpdateVehicle(ASVehicle* Vehicle, FLOAT DeltaTime);
	virtual FLOAT GetEngineOutput(ASVehicle* Vehicle);
}

DefaultProperties
{
	FrontalCollisionGripFactor=1.0
}
