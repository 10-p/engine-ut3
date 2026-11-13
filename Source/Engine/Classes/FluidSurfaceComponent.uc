/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

/**
 *	Utility component for drawing an interactive body of fluid.
 *  Origin is at the component location.
 */
class FluidSurfaceComponent extends PrimitiveComponent
	native(Fluid)
	AutoExpandCategories(Fluid,Test)
	hidecategories(Object)
	editinlinenew;

/** Surface material */
var(Fluid) 	materialinterface	FluidMaterial;

/** Speed of waves in the fluid */
var(Fluid) 	float			FluidSpeed;

/** How much to dampen the amplitude of waves in the fluid each timestep */
var(Fluid) 	float			FluidDamping;

/** Wave height scale - higher value produces higher waves */
var(Fluid) 	float			HeightScale;

/** How far apart the vertices are (also affected by scale) */
var(Fluid)	float			GridSpacing;

/** Whether to animate the fluid */
var(Fluid)	bool			bAnimate;

/** Whether to render lines for normals */
var(Test)	transient bool	bDrawNormals;

/** Whether to enable a force for debugging */
var(Test)	transient bool	bTestRipple;

/** Angular speed of the test ripple */
var(Test)	transient float	TestRippleSpeed;

/** Force strength of the test ripple */
var(Test)	transient float	TestRippleStrength;

/** Radius of the test ripple, in world space */
var(Test)	transient float	TestRippleRadius;

var			transient float	TestRippleAngle;

/** All transient member variables are contained inside the FFluidSurfaceInfo object. */
var private native transient const pointer FluidSurfaceInfo{class FFluidSurfaceInfo};

cpptext
{
public:
	UFluidSurfaceComponent();

	UMaterialInterface*		GetMaterial() const;
	FMaterialViewRelevance	GetMaterialViewRelevance() const;
	void					InitResources();
	void					ReleaseResources( UBOOL bBlockOnRelease );

	// Base class interfaces.
	virtual FPrimitiveSceneProxy* CreateSceneProxy();
	virtual void			UpdateBounds();
	virtual void			Attach();
	virtual void			PreEditChange(UProperty* PropertyAboutToChange);
	virtual void			PostEditChange(UProperty* PropertyThatChanged);
	virtual void			BeginDestroy();
	virtual UBOOL			IsReadyForFinishDestroy();
	virtual void			FinishDestroy();
	virtual void			Tick(FLOAT DeltaTime);
}

defaultproperties
{
	FluidSpeed=100
	FluidDamping=.1
	HeightScale=1.0
	GridSpacing=6.0
	bAnimate=true
	bTickInEditor=true
	CollideActors=false
	bTestRipple=false
	TestRippleSpeed=1
	TestRippleStrength=10
	TestRippleRadius=400
	bDrawNormals=false;
}
