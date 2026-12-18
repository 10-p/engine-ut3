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
 * A program of this renderer's: where the driver compiles on threads of its own, a draw that wants it while it is
 * pending is left out until a frame's start found it complete (FOpenGLPendingLink); else it is finished at once.
 */
struct FSimpleLink : public FOpenGLPendingLink
{
	/** Ready to draw with (0: pending, or failed). */
	GLuint	Program;
	GLuint	PendingVertexObject, PendingPixelObject;
	/** When its compiling was asked for, how long asking took, and whether that was ahead of use (OnSubstituteShaderCreated). */
	DOUBLE	PendingStartTime, AskSeconds;
	UBOOL	bAskedAhead;
	/** It did not compile or link. */
	UBOOL	bFailed;
};
enum ESimpleLinkKind { SLK_Mobile = 1, SLK_Named = 2 };
enum ESimpleLinkResult { SLR_Linked, SLR_VertexFailed, SLR_PixelFailed, SLR_LinkFailed };

/**
 * A program of the simple shader tier: Epic's hand-built mobile shader pair (Engine/Shaders/Mobile) compiled for
 * one set of features, with the locations of what it is fed.
 */
struct FOpenGLSimpleProgram : public FSimpleLink
{
	DWORD	Features;
	GLint	LocalToWorld, LocalToProjection, LocalToWorldRotation, ViewProjection;
	GLint	LightmapCoordinateScaleBias, LightMapScale, UpperSkyColor, LowerSkyColor, TextureTransform;
	GLint	AlphaTestRef, PosFix;
	GLint	TextureBase, TextureLightmap, TextureMask, TextureEmissive, ConstantEmissiveColor;
	GLint	BoneMatrices, UniformMultiplyColor;
	GLint	FogDistanceScale, FogExtinctionDistance, FogStartDistance, FogMinHeight, FogMaxHeight, FogInScattering, FogCameraPosition;
	GLint	DecalMatrix, DecalLocation, DecalOffset;
	/** The material's colour and alpha beyond one texture (FSimpleMaterialReads), where the program's features have them. */
	GLint	SimpleTextureSecond, SimpleTextureFactor, SimpleTextureAlpha;
	GLint	SimpleBaseSelect, SimpleBaseMode, SimpleSecondSelect, SimpleSecondMode, SimpleSecondTiling, SimpleFactorTiling, SimpleAlphaTiling;
	GLint	SimpleBaseTint, SimpleSecondTint, SimpleFactorSelect, SimpleFactorBias, SimpleAlphaSelect, SimpleAlphaBias;
	GLint	SimpleTextureEmissiveMask, SimpleEmissiveMaskSelect, SimpleEmissiveMaskBias, SimpleEmissiveMaskTiling;
	/** The offset a live value moves the alpha's read by (SF_AlphaShift). */
	GLint	SimpleAlphaShift;
	/** A cube map in the reflection (SF_EnvironmentCube): Epic's environment map, sampled as a cube. */
	GLint	TextureEnvironment, EnvironmentParameters, EnvironmentColorScale, SimpleCubeAxes;
	/** A directional light map's second and third textures and their scales (SF_DirectionalLightMap). */
	GLint	SimpleLightmap1, SimpleLightmap2, SimpleLightMapScales;
	/** A light environment's representative light (SF_EnvironmentLight): Epic's dynamic directional light. */
	GLint	DirectionalLightColor, LightDirectionAndbDirectional;
	/** What the program's uniforms hold, so that a draw sets only what differs: the binding its per-binding ones are of, and the values of the others. */
	DWORD	UniformsOfBinding;
	FLOAT	HeldViewProjection[16], HeldPosFix[4], HeldLightMapScaleBias[4], HeldLightMapScale[4], HeldUpperSky[4], HeldLowerSky[4];
	FLOAT	HeldLightColor[4], HeldLightDirection[4];
	FLOAT	HeldTints[6][4], HeldAlphaShift[2];
};

/** The pixel shader registers of a tint's live values (FSimpleTint), -1 where there is none. */
struct FSimpleTintRegisters
{
	SWORD	Vector[2], Scalar[2];
};

/**
 * Where a program reads a material's colour and alpha beyond its base texture: the units of the second, factor and
 * alpha textures, how each read selects its channel, and the registers of the tints, evaluated per draw.
 */
struct FSimpleMaterialReads
{
	SWORD	SecondUnit, FactorUnit, AlphaUnit;
	/** rgb' = rgb * Mode[0] + dot(texel, Select) + Mode[1]: the colour, one channel as grey, or one minus either. */
	FLOAT	BaseSelect[4], BaseMode[2], SecondSelect[4], SecondMode[2];
	/** A factor or alpha is dot(texel, Select) + Bias, times its tint: a channel, or one minus it; a constant has Select 0 and Bias 1. */
	FLOAT	FactorSelect[4], FactorBias, AlphaSelect[4], AlphaBias;
	FLOAT	BaseTiling[2], SecondTiling[2], FactorTiling[2], AlphaTiling[2];
	/** Emissive is times dot(texel, EmissiveMaskSelect) + EmissiveMaskBias of the texture on EmissiveMaskUnit (SF_EmissiveMask). */
	SWORD	EmissiveMaskUnit;
	FLOAT	EmissiveMaskSelect[4], EmissiveMaskBias, EmissiveMaskTiling[2];
	/** The cube map the colour reflects (SF_EnvironmentCube), -1 for none. */
	SWORD	EnvironmentUnit;
	/** The tints the colour, its two terms, the factor, alpha and emissive are multiplied by, and the live part of the alpha read's offset. */
	const struct FSimpleTint* Tints[6];
	FSimpleTintRegisters TintRegisters[6];
};
enum ESimpleTintSlot { STS_Base, STS_Second, STS_Factor, STS_Alpha, STS_Emissive, STS_AlphaShift, STS_Count };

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
	/** The unit the white texture goes on, for a colour or a second term without a texture (-1: none). */
	SWORD	WhiteUnit;
	/** The unit the material's own base texture goes on, one its base pass reads nowhere (-1: none). */
	SWORD	OwnBaseUnit;
	FSimpleMaterialReads Reads;
	/** The shader lacks the base texture: the material's mean colour (FSimpleMaterialInfo::MeanColour), flat. */
	UBOOL	bFlat;
	/** The vertex shader's CameraPosition register, for height fog (-1: no fog). */
	SWORD	CameraPosition;
	/** A decal's: its vertex shader's BoneToDecal, DecalLocation and DecalOffset registers. */
	SWORD	BoneToDecal, DecalLocation, DecalOffset;
	/**
	 * A draw of a primitive in a light environment: the features (the environment's light, and its sky light, none
	 * where the pass has none) and the program, made at the first such draw; 0: drawn as any other.
	 */
	DWORD	EnvironmentFeatures;
	FOpenGLSimpleProgram* EnvironmentProgram;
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
struct FSimpleNamedProgram : public FSimpleLink
{
	/** The source it was made of (an index into the table) and the features (ESimpleFeatures) of a material's variant. */
	INT		SourceIndex;
	DWORD	Variant;
	GLint	PosFix, Bgra, AlphaRef, MaskAlpha;
	/** A material's colour and alpha beyond its base texture, as the variant reads them. */
	GLint	BaseTiling, BaseSelect, BaseMode, BaseTint, SecondSelect, SecondMode, SecondTint, SecondTiling, FactorSelect, FactorBias, FactorTiling;
	GLint	AlphaSelect, AlphaBias, AlphaTiling;
	/** A material's program: whether a light map lights it, and a terrain's layers. */
	GLint	Lit, WeightMask, LayerMap, LayerPan;
	/** The final copy's scene colour grade (SNV_ColorGrade: GradeScale is the highlights' inverse), and the grade's serial last set. */
	GLint	GradeDesaturation, GradeScale, GradeMidTones, GradeShadows;
	DWORD	GradeSet;
	/** The final copy's modulation after its gamma (SNV_PostGrade): the texture, tint, read and the view's rectangle. */
	GLint	PostGradeTexture, PostGradeTint, PostGradeSelect, PostGradeMode, PostGradeRect;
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
	/** Found while the program was pending: its feeds are found once it is ready. */
	UBOOL	bProgramPending;
	/** A material's program: below which alpha a pixel is dropped (masked materials), and whether alpha is the mask texture's red. */
	FLOAT	AlphaRef, MaskAlpha;
	/** 1 where the pass has a light map the program reads, else 0; 2 for a terrain's directional light map. */
	FLOAT	Lit;
	/** A material's colour and alpha beyond its base texture, where the program's variant reads them. */
	FSimpleMaterialReads Reads;
	/** The unit the white texture goes on, for a colour or a second term without a texture (-1: none). */
	SWORD	WhiteUnit;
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
	/**
	 * What the engine said of the base pass draw that follows (GRHISimpleLightHook): heard since the material was set,
	 * whether the primitive is in a light environment, and that environment's representative light.
	 */
	UBOOL bBaseLightHeard, bBaseLightEnvironment;
	FLOAT BaseLightDirection[4], BaseLightColor[4];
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
	/** The view's scene colour grade (GSimpleSceneGrade) while it is not the neutral one, as the final copy takes it:
	    shadows, the highlights' inverse, mid-tones, and the desaturation in [3][0]; changed with GradeSerial. */
	FLOAT Grade[4][4];
	FVector GradeNoted[4];
	DWORD GradeSerial;
	UBOOL bGradeOn;
	/** The last draw was a modulation (FSimpleMaterialInfo::bModulate): its blend is set back before the next. */
	UBOOL bModulating;
	/** A modulation drawn after the grade (GSimplePostGradeDraw), taken from its draw for the next final copy: the texture
	    it reads, the read's select and mode as the base read's, its tint (alpha one when it adds the scene). */
	GLuint PostGradeTexture;
	FLOAT PostGradeTint[4], PostGradeSelect[4], PostGradeMode[2];
	/** Taken and not yet applied by a final copy; the draw being prepared was taken. */
	UBOOL bPostGradePending, bPostGradeTaken;
	void SetPostGrade(struct FSimpleNamedProgram* Program);
	void NoteGrade();
	void SetGrade(struct FSimpleNamedProgram* Program);
	/** Bumped when the bindings are all found again. */
	DWORD BindingsGeneration;
	/** The simple program for the bound shaders and the current material, made current and fed; NULL: draw as usual. */
	FOpenGLSimpleProgram* PrepareSimpleProgram();
	void PrepareSimpleMaterial(FOpenGLSimpleProgram* Program,const FOpenGLSimpleBinding& Binding,UBOOL bNewBinding);
	void PrepareNamedMaterial(FSimpleNamedProgram* Program,const FSimpleNamedBinding& Binding,UBOOL bNewBinding);
	void BindSimpleWhite(INT Unit);
	void BindSimpleOwnBase(INT Unit);
	/** The program for a set of features, its compiling and linking asked for where it is new (SimpleLinkReady says whether it is ready). */
	FOpenGLSimpleProgram* FindOrBuildSimpleProgram(DWORD Features);
	void FinishSimpleProgram(FOpenGLSimpleProgram* Program);

	// The programs of either kind, compiled and linked by the driver (FSimpleLink).
	/** Compiles a shader, without asking how that went. */
	static GLuint StartSimpleShader(GLenum Kind,const TArray<ANSICHAR>& Text);
	/** Links a program of two compiled shaders, the attributes bound by Names, without asking how that went. */
	void StartSimpleLink(FSimpleLink* Link,GLuint VertexObject,GLuint PixelObject,const ANSICHAR* const* Names);
	/** Finishes a pending program (waits for the driver): ESimpleLinkResult, and the driver's complaint in Log; its shaders deleted. */
	INT EndSimpleLink(FSimpleLink* Link,ANSICHAR* Log,INT LogSize);
	/** Puts a pending program on the list a frame's start asks about, where the driver can tell without waiting. */
	void WantSimpleLink(FSimpleLink* Link);
	/**
	 * Whether a draw can use the program now: a pending one is finished here where the driver cannot tell without
	 * waiting or the picture is drawn once, else it is wanted and the draw left out (bSimpleDrawPending).
	 */
	UBOOL SimpleLinkReady(FSimpleLink* Link);
	virtual void FinishSubstituteLink(FOpenGLPendingLink* Link);
	/** -UFRONTLOG: a program's line, once it is finished (Start: when its finishing began). */
	void NoteSimpleLinkFinished(FSimpleLink* Link,DOUBLE Start);
	/** The draw being prepared wants a program that is pending: it is left out. */
	UBOOL bSimpleDrawPending;
	/** Takes the pending mobile programs off the wanted list (their bindings were found again: the draws may want others). */
	void UnwantSimpleLinks();

	/**
	 * The programs players met, by the pixel shader they were drawn with (the hash of its bytecode) and the program's
	 * key (SIMPLE_NAMED_KEY): the list the game comes with (SimplePrograms.inl) and this player's own additions
	 * (GLCache/SimplePrograms.bin). Where the driver compiles on threads of its own, a shader's programs are asked for
	 * as the shader is created, while its level or package loads (OnSubstituteShaderCreated).
	 */
	TMultiMap<QWORD,DWORD> SimpleProgramsOfShader;
	/** This player's additions, in the order met: shaders and keys. */
	TArray<QWORD> MetShaders;
	TArray<DWORD> MetKeys;
	UBOOL bSimpleProgramListLoaded, bSimpleProgramListDirty, bBuildingAhead;
	DOUBLE SimpleProgramListSaveTime;
	/** Programs whose shader came before the context or on a thread without it: asked for at the next frame's end. */
	TArray<DWORD> DeferredAheadKeys;
	/** -UFRONTLOG: programs asked for ahead since the last frame, and the time that took. */
	INT NumAheadSinceFrame;
	DOUBLE AheadSecondsSinceFrame;
	void LoadSimpleProgramList();
	void SaveSimpleProgramList();
	/** A binding drew with the program: on the list from now on. */
	void NoteSimpleProgramMet(QWORD PixelHash,DWORD Key);
	void BuildSimpleProgramAhead(DWORD Key);
	void BuildDeferredAhead();
	virtual void OnSubstituteShaderCreated(FOpenGLShaderBase* Shader);

	/** The hand-written programs, by their index in the table of sources and their variant, and what bound shader states resolve to. */
	TMap<DWORD,FSimpleNamedProgram*> NamedPrograms;
	TMap<QWORD,FSimpleNamedBinding> NamedBindings;
	FSimpleNamedProgram* FindOrBuildNamedProgram(INT SourceIndex,DWORD Variant);
	void FinishNamedProgram(FSimpleNamedProgram* Program);
	void ResolveNamedBinding(FSimpleNamedBinding& Binding,FOpenGLPixelShader* PixelShader);
	UBOOL PrepareNamedProgram();
	/** -simplecensus in the renderer's own session: the draws nothing drew, by the types of their shaders. */
	TMap<FString,INT> UndrawnByType;
};

#endif
