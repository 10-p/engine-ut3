/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

class FluidSurfaceActor extends Actor
	native(Fluid)
	placeable;

var() editconst const FluidSurfaceComponent Fluid;

cpptext
{
	// UObject interface.
	virtual void PostEditChange(UProperty* PropertyThatChanged);

	// AActor interface.
	virtual void PostEditImport();
	virtual void PostEditMove(UBOOL bFinished);
	virtual void EditorApplyScale(const FVector& DeltaScale, const FMatrix& ScaleMatrix, const FVector* PivotLocation, UBOOL bAltDown, UBOOL bShiftDown, UBOOL bCtrlDown);

	// AActor interface.
	/**
	 * Function that gets called from within Map_Check to allow this actor to check itself
	 * for any potential errors and register them with map check dialog.
	 */
	virtual void CheckForErrors();
}

defaultproperties
{
	Begin Object Class=FluidSurfaceComponent Name=NewFluidComponent
	End Object
	Fluid=NewFluidComponent
	Components.Add(NewFluidComponent)

	bStatic=false
	bMovable=false
}
