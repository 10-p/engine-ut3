/*=============================================================================
	SimpleGLDrv.h: the simple OpenGL renderer.

	A renderer of its own beside UT3GLDrv, built on it: where UT3GLDrv draws every material with its own shaders
	translated to GLSL, this one draws the base pass of a mesh whose material fits with Epic's hand-built mobile
	shader pair (Engine/Shaders/Mobile), one small program per set of features. For weak graphics hardware.
=============================================================================*/

#ifndef _INC_SIMPLEGLDRV
#define _INC_SIMPLEGLDRV

#include "UT3GLDrv.h"

/**
 * A program of the simple shader tier: Epic's hand-built mobile shader pair (Engine/Shaders/Mobile) compiled for
 * one set of features, with the locations of what it is fed.
 */
struct FOpenGLSimpleProgram
{
	GLuint	Program;
	GLint	LocalToWorld, LocalToProjection, LocalToWorldRotation, ViewProjection;
	GLint	LightmapCoordinateScaleBias, LightMapScale, UpperSkyColor, LowerSkyColor, TextureTransform;
	GLint	AlphaTestRef, PosFix;
	GLint	TextureBase, TextureLightmap, TextureMask, TextureEmissive, ConstantEmissiveColor;
};

/** What the simple tier found for a bound shader state and a material: the program and where its inputs are. */
struct FOpenGLSimpleBinding
{
	/** What it was found for: the shaders' bytecode, the material's description and the pass. */
	QWORD	VertexHash, PixelHash;
	const struct FSimpleMaterialInfo* Material;
	DWORD	PassFlags;
	/** NULL: these shaders with this material are drawn by the translated program (Reason says why: ESimpleReason). */
	FOpenGLSimpleProgram* Program;
	BYTE	Reason;
	DWORD	Features;
	/** Registers and texture units, -1 for none. */
	SWORD	LocalToWorld, LightMapScale, LightMapCoordinateScaleBias, UpperSkyColor, LowerSkyColor;
	SWORD	BaseUnit, LightMapUnit, MaskUnit, EmissiveUnit;
};

class FSimpleGLDynamicRHI : public FOpenGLDynamicRHI
{
public:
	FSimpleGLDynamicRHI();

	// FOpenGLDynamicRHI's hooks.
	virtual UBOOL PrepareSubstituteProgram();
	virtual void EndFrameReport();

	/** The material and pass the engine last set pixel shader parameters for, and that pixel shader. */
	const struct FSimpleMaterialInfo* SimpleMaterial;
	DWORD SimplePassFlags;
	FOpenGLPixelShader* SimplePixelShader;
	TMap<DWORD,FOpenGLSimpleProgram*> SimplePrograms;
	TMap<QWORD,FOpenGLSimpleBinding> SimpleBindings;
	void ResolveSimpleBinding(FOpenGLSimpleBinding& Binding);
	TArray<ANSICHAR> MobileCommon, MobileVertexPrefix, MobilePixelPrefix, MobileVertexBody, MobilePixelBody;
	UBOOL bMobileSourcesLoaded, bMobileSourcesMissing;
	INT NumSimpleDraws, NumSimplePrograms, NumOtherDraws;
	/** -simplecensus: why draws were left to the translated shaders, counted per reason (ESimpleReason). */
	UBOOL bSimpleCensus;
	INT NumDrawsByReason[16];
	/** The simple program for the bound shaders and the current material, made current and fed; NULL: draw as usual. */
	FOpenGLSimpleProgram* PrepareSimpleProgram();
	FOpenGLSimpleProgram* FindOrBuildSimpleProgram(DWORD Features);
};

#endif
