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
	GLint	BoneMatrices, UniformMultiplyColor;
	GLint	FogDistanceScale, FogExtinctionDistance, FogStartDistance, FogMinHeight, FogMaxHeight, FogInScattering, FogCameraPosition;
	GLint	DecalMatrix, DecalLocation, DecalOffset;
	/** What the program's uniforms hold, so that a draw sets only what differs: the binding its per-binding ones are of, and the values of the others. */
	DWORD	UniformsOfBinding;
	FLOAT	HeldViewProjection[16], HeldPosFix[4], HeldLightMapScaleBias[4], HeldLightMapScale[4], HeldUpperSky[4], HeldLowerSky[4];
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
	SWORD	BoneMatrices, NumBoneRegisters;
	/** A material whose colour is no texture's: the pixel register of its colour (-1: its constant colour). */
	SWORD	ColorVector;
	/** The vertex shader's CameraPosition register, for height fog (-1: no fog). */
	SWORD	CameraPosition;
	/** A decal's: its vertex shader's BoneToDecal, DecalLocation and DecalOffset registers. */
	SWORD	BoneToDecal, DecalLocation, DecalOffset;
	/** Names the binding among all that were ever made (never 0). */
	DWORD	Serial;
};

/** A uniform of a hand-written program, as the linked program lists it. */
struct FSimpleNamedUniform
{
	ANSICHAR	Name[48];
	GLint		Location;
	GLenum		Type;
	INT			Size;
};

/**
 * A program written by hand for shaders of the engine's that are no material's (the canvas, the copy that ends a
 * frame): GLSL ES 1.00 whose uniforms have the names of the Direct3D shaders' constants.
 */
struct FSimpleNamedProgram
{
	GLuint	Program;
	GLint	PosFix, Bgra, AlphaRef, MaskAlpha;
	/** A material's program: whether a light map lights it, and a terrain's layers. */
	GLint	Lit, WeightMask, LayerMap, LayerPan;
	/** A light pass's: the transform the mobile programs draw the base pass with, so that its depth is theirs. */
	GLint	LocalToProjection;
	TArray<FSimpleNamedUniform> Uniforms;
	/** The binding whose sampler units the program's sampler uniforms hold. */
	const struct FSimpleNamedBinding* SamplersOf;
};

/** Where a uniform of a hand-written program is fed from: a register of either stage, or a texture unit. */
struct FSimpleNamedFeed
{
	GLint	Location;
	GLenum	Type;
	SWORD	Register;
	SWORD	Count;
	UBOOL	bPixel;
};

/** What a bound shader state resolves to among the hand-written programs. */
struct FSimpleNamedBinding
{
	QWORD	VertexHash, PixelHash;
	/** The material it was found for, where the program is one that draws a material (particles); else NULL. */
	const struct FSimpleMaterialInfo* Material;
	/** NULL: none is written for shaders of these types. */
	FSimpleNamedProgram* Program;
	/** A material's program: below which alpha a pixel is dropped (masked materials), and whether alpha is the mask texture's red. */
	FLOAT	AlphaRef, MaskAlpha;
	/** 1 where the pass has a light map the program reads, else 0. */
	FLOAT	Lit;
	/** A terrain's layers: each one's weight map channels, its mapping (u's and v's two factors) and its pan, plane and constant weight. */
	FLOAT	WeightMask[16], LayerMap[16], LayerPan[16];
	/** The vertex shader's LocalToWorld register, for a program that takes the base pass's transform (-1: none). */
	SWORD	LocalToWorld;
	TArray<FSimpleNamedFeed> Feeds;
	TArray<FSimpleNamedFeed> Samplers;
};

class FSimpleGLDynamicRHI : public FOpenGLDynamicRHI
{
public:
	FSimpleGLDynamicRHI();

	// FOpenGLDynamicRHI's hooks.
	virtual UBOOL PrepareSubstituteProgram();
	void NoteHeightFogPass();
	virtual void EndFrameReport();

	/** The material and pass the engine last set pixel shader parameters for, and that pixel shader. */
	const struct FSimpleMaterialInfo* SimpleMaterial;
	DWORD SimplePassFlags;
	FOpenGLPixelShader* SimplePixelShader;
	TMap<DWORD,FOpenGLSimpleProgram*> SimplePrograms;
	/** One white texel: the base texture of a material whose colour is no texture's. */
	GLuint WhiteTexture;
	TMap<QWORD,FOpenGLSimpleBinding> SimpleBindings;
	void ResolveSimpleBinding(FOpenGLSimpleBinding& Binding);
	TArray<ANSICHAR> MobileCommon, MobileVertexPrefix, MobilePixelPrefix, MobileVertexBody, MobilePixelBody;
	UBOOL bMobileSourcesLoaded, bMobileSourcesMissing;
	INT NumSimpleDraws, NumSimplePrograms, NumOtherDraws, NumNamedDraws;
	/** -simplecensus: why draws were left to the translated shaders, counted per reason (ESimpleReason). */
	UBOOL bSimpleCensus;
	INT NumDrawsByReason[16];
	/**
	 * The level's height fog, as the engine's fog pass (a pass over the screen the session does not draw) was given
	 * it: distance scale, extinction, start, lowest and highest heights, then four in-scattering colours. The base
	 * pass fogs per vertex with it while that pass is seen.
	 */
	FLOAT HeightFog[9][4];
	DWORD HeightFogFrame;
	UBOOL bHeightFogOn;
	/** Bumped when the bindings are all found again. */
	DWORD BindingsGeneration;
	/**
	 * -SIMPLELIGHTING=passes|dark (a temporary switch): how an opaque lit surface with no light in its base pass is
	 * drawn. Off: at its texture's brightness. Passes: dark, lit by its light passes, those of lights with static
	 * shadowing among them (GRHIStaticShadowingPasses). Dark: at -SIMPLEAMBIENT's level (0 by default).
	 */
	BYTE LightingMode;
	/** The upper and lower colours the base pass of such a surface is lit by, as a sky light. */
	FLOAT AmbientUpper[4], AmbientLower[4];
	/** The simple program for the bound shaders and the current material, made current and fed; NULL: draw as usual. */
	FOpenGLSimpleProgram* PrepareSimpleProgram();
	FOpenGLSimpleProgram* FindOrBuildSimpleProgram(DWORD Features);

	/** The hand-written programs, by their index in the table of sources, and what bound shader states resolve to. */
	TMap<INT,FSimpleNamedProgram*> NamedPrograms;
	TMap<QWORD,FSimpleNamedBinding> NamedBindings;
	FSimpleNamedProgram* FindOrBuildNamedProgram(INT SourceIndex);
	void ResolveNamedBinding(FSimpleNamedBinding& Binding,FOpenGLPixelShader* PixelShader);
	UBOOL PrepareNamedProgram();
	/** -simplecensus in the renderer's own session: the draws nothing drew, by the types of their shaders. */
	TMap<FString,INT> UndrawnByType;
};

#endif
