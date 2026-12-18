/*=============================================================================
	SimpleMaterial.h: what a material is to the simple shader tier.

	The tier draws materials with small fixed programs: Epic's hand-built mobile shaders (Engine/Shaders/Mobile, the
	OpenGL ES 2 path of the later engine) and programs written for the renderer. They take a fixed set of inputs:
	a colour that is one texture's (or a channel of it) times a tint, or two such blended, an emissive term, where
	alpha comes from. UnSimpleMaterial.cpp derives them from the material's expressions as the material compiled:
	each input is reduced to such a term, textures are classified (a normal map or a mask is never shown as
	colour), and an ordered table of rules says what is drawn (tools/dev/simplerules.py does the same on packages).
=============================================================================*/

#ifndef _INC_SIMPLEMATERIAL
#define _INC_SIMPLEMATERIAL

/** Which pass a material's pixel shader belongs to, for the renderer that substitutes shaders. */
enum ESimplePassFlags
{
	SPF_BasePass			= 0x01,		// TBasePassPixelShader
	SPF_LightMapTexture		= 0x02,		// its light map policy: one texture (the simple policy)
	SPF_DirectionalLightMap	= 0x04,		//                        three textures of the directional policy
	SPF_VertexLightMap		= 0x08,		//                        light maps in vertex streams
	SPF_SkyLight			= 0x10,		// the sky light variant of the base pass
	SPF_LightPass			= 0x20,		// TLightPixelShader: one pass of one dynamic light
};

/**
 * A channel a texture read takes: one of R, G, B, A (for all three colours), the colour, or its luminance. A tint's
 * vector may take SCH_Brightest: its brightest colour component, at most one.
 */
enum { SCH_Rgb = 4, SCH_Luminance = 5, SCH_Brightest = 6 };

/**
 * A tint: a constant times live values the material's pixel shader is given (its UniformVector_<n> and
 * UniformScalar_<n>, read per draw from the registers the engine sets).
 */
struct FSimpleTint
{
	FLOAT	Constant[4];
	/** The numbers n of UniformVector_<n>, INDEX_NONE when unused, and the component each gives (SCH_Rgb: its colour; SCH_Brightest). */
	SWORD	Vector[2];
	BYTE	VectorChannel[2];
	/** The numbers n of UniformScalar_<n>, INDEX_NONE when unused. */
	SWORD	Scalar[2];
	/** Above zero: the term is times a direction (a rim, a camera angle); its brightest channel at most 1, times this. */
	FLOAT	ViewFade;
};

/** A texture as a term reads it. */
struct FSimpleTextureRead
{
	/** Index into the material's uniform 2D textures (the pixel shader's Texture2D_<n>); INDEX_NONE: a white texel. */
	INT		Texture;
	/** SCH_Rgb: the texture's colour; 0-3: that channel as grey; SCH_Luminance: its luminance. */
	BYTE	Channel;
	/** The read is one minus the channel. */
	BITFIELD bOneMinus:1;
	/** Added to the read (after one minus). */
	FLOAT	Offset;
	/** The texture's coordinates: the first set, times this tiling. */
	FLOAT	TilingU, TilingV;
	/** 1: the second set instead (the alpha's; the other reads take the first). */
	BYTE	CoordinateIndex;
	/** Added to the coordinates after the tiling: Shift plus ShiftTint's first two components (live values per draw); set only where a live value moves the read. */
	FLOAT	Shift[2];
	FSimpleTint ShiftTint;
};

/** Where a blend of two colours takes its factor from. */
enum ESimpleBlendFactor
{
	SBF_None,
	SBF_Uniform,		// FactorTint's value
	SBF_Texture,		// a channel of Factor (times FactorTint)
	SBF_Vertex,			// a channel of the vertex colour (FactorVertexChannel); programs without one take FactorDefault
};

/** Where alpha comes from. */
enum ESimpleAlphaSource
{
	SAS_One,			// an opaque or modulating material, or one without an opacity: alpha is 1
	SAS_Texture,		// a channel of AlphaRead, times AlphaTint
	SAS_Constant,		// AlphaTint
};

/** Where emissive comes from (beside a lit material's colour). */
enum ESimpleEmissiveSource
{
	SES_None,
	SES_Texture,		// EmissiveRead (its colour or a channel) times EmissiveTint
	SES_Constant,		// EmissiveTint
};

/** The rule table's slots; Rules[] names the rule that fired in each. */
enum ESimpleRuleSlot
{
	SRS_Material,
	SRS_Colour,
	SRS_Emissive,
	SRS_Opacity,
	SRS_Count
};

/** -simplecensus: counts over the materials described, of which the first three must stay at zero. */
enum ESimpleMaterialCounter
{
	SMC_NormalAsColour,		// a normal map shown as colour
	SMC_MaskAsRgb,			// a texture read only through single channels shown as a colour
	SMC_SceneOpaque,		// a material that reads the scene drawn opaque
	SMC_Described,
	SMC_NotDrawn,
	SMC_VetoedNormal,		// reads of a normal map the rules took out of a colour
	SMC_VetoedMask,			// reads of a mask's colour the rules turned into one channel
	SMC_UniformsLost,		// live values whose register was not found (their defaults are taken)
	SMC_Count
};

struct FSimpleMaterialInfo
{
	BYTE	BlendMode;
	BITFIELD bUnlit:1;
	BITFIELD bTwoSided:1;
	/** The rules say: not drawn (a material that reads the scene and has nothing of its own to show). */
	BITFIELD bNotDrawn:1;
	/** The rules say: drawn multiplied into what is behind it (a colour of its own times the scene, on an opaque mesh). */
	BITFIELD bModulate:1;
	/** With bModulate: the colour times the scene, plus the scene (drawn as the scene times one more than the colour). */
	BITFIELD bModulatePlusScene:1;
	/** The material reads the scene behind it (distortion, scene colour or depth); what is drawn is without it. */
	BITFIELD bReadsScene:1;
	/** The colour is the material's emissive (it has no diffuse colour): its own light, never lit. */
	BITFIELD bColourIsEmissive:1;
	/** The vertex colour multiplies the colour, its alpha the colour, its alpha the opacity. */
	BITFIELD bVertexColor:1;
	BITFIELD bVertexAlphaInColor:1;
	BITFIELD bVertexAlpha:1;

	/** The colour: Base times BaseTint; with a blend factor, mixed with Second times SecondTint by it. */
	FSimpleTextureRead Base;
	/** Base's texture where the material's base pass reads none (the specular as the colour): the driver binds it itself. */
	class UTexture* OwnBase;
	FSimpleTint BaseTint;
	BYTE	BlendFactor;
	FSimpleTextureRead Second;
	FSimpleTint SecondTint;
	FSimpleTextureRead Factor;
	FSimpleTint FactorTint;
	BYTE	FactorVertexChannel;
	FLOAT	FactorDefault;
	/** The colour is a cube map's (CubeTexture: index into the uniform cube textures) seen in the reflection, times BaseTint. */
	INT		CubeTexture;
	/** The cube drawn as a reflection (CubeAxes scale the reflection vector in tangent space): its colour times ReflectTint; else BaseTint holds its mean. */
	BITFIELD bReflects:1;
	FLOAT	CubeAxes[3];
	FSimpleTint ReflectTint;

	BYTE	EmissiveSource;
	FSimpleTextureRead EmissiveRead;
	FSimpleTint EmissiveTint;
	/** A channel of a texture that masks emissive (Texture INDEX_NONE: none). */
	FSimpleTextureRead EmissiveMask;

	BYTE	AlphaSource;
	FSimpleTextureRead AlphaRead;
	FSimpleTint AlphaTint;

	/** The texture the light passes and the programs without a colour blend take as the surface's: Base's, else Second's. */
	INT		BaseTexture;
	/** The colour as one flat colour (its texture's mean times its tint's constant), for a shader that lacks the texture. */
	FLOAT	MeanColour[3];

	/** The rule that fired in each slot (ESimpleRuleSlot). */
	const TCHAR* Rules[SRS_Count];
	/** The material's name as far as it fits, for -simplecensus. */
	TCHAR	Name[96];

	/**
	 * A terrain's material: the layers it adds up, each a base texture times a weight. 0: not a terrain's (then
	 * the fields above describe it; for a terrain's they are empty).
	 */
	INT		NumTerrainLayers;
	struct FTerrainLayer
	{
		/** Indices into the material's uniform 2D textures; the weight map's is INDEX_NONE for a weight of one. */
		INT		BaseTexture;
		INT		WeightTexture;
		/** Which of the weight map's channels (0 red to 3 alpha) is the weight. */
		INT		WeightChannel;
		/** The base texture's coordinates: u = dot(P, MapU) + Pan[0], v = dot(P, MapV) + Pan[1], P the terrain's position in the plane. */
		FLOAT	MapU[2], MapV[2], Pan[2];
		/** The plane: 0 xy, 1 xz, 2 yz. */
		INT		Plane;
	};
	enum { MAX_TERRAIN_LAYERS = 4 };
	FTerrainLayer TerrainLayers[MAX_TERRAIN_LAYERS];
};

/** An empty description: nothing drawn from textures, white, opaque. */
void InitSimpleMaterialInfo( FSimpleMaterialInfo& Info );

/** The texture the simple shaders take for a material's surface colour, as the rules find it (a terrain layer's). */
class UTexture* GetSimpleBaseTexture( class UMaterial* Material );

/** The simple description of a material, made when first asked for (rendering thread). NULL: not a material with expressions. */
const FSimpleMaterialInfo* GetSimpleMaterialInfo( const class FMaterial* Material );

/** -simplelog: how a description looks, as tags (translucent, masked, tinted, vertex colour, blend, emissive, env map, alpha), "plain texture" or "not drawn". */
FString GetSimpleLookClass( const FSimpleMaterialInfo& Info );

/** A tint's value with the pixel shader's registers as they are now (PixelConstants: the registers, four floats each). */
void GetSimpleTintValue( const FSimpleTint& Tint, const FLOAT (*PixelConstants)[4], const SWORD* VectorRegisters, const SWORD* ScalarRegisters, FLOAT* OutValue );

/** -simplecensus: the counts over the materials described so far (ESimpleMaterialCounter). */
extern INT GSimpleMaterialCounters[SMC_Count];

/** The scene colour grade of the view whose final copy comes next, for a renderer that draws no post-process: shadows,
    highlights and mid-tones, then the desaturation in [3].X; GSimpleSceneGradeFrame is the frame it was noted in. */
extern FVector GSimpleSceneGrade[4];
extern QWORD GSimpleSceneGradeFrame;

/** TRUE while a post-process material that follows its chain's uber pass (the pass that grades the scene) draws: a
    renderer that grades in its final copy applies that material after the grade, as the uber pass would have. */
extern UBOOL GSimplePostGradeDraw;

/** The texture's content seen in one of its smallest levels as it is made (rendering thread), while a renderer substitutes shaders. */
void NoteSimpleTextureContent( const class UTexture2D* Texture, INT MipIndex, const void* Data );

/**
 * Set by a renderer that substitutes shaders: called whenever a material's pixel shader parameters are set, with
 * the material's description, the pass of the shader (ESimplePassFlags) and the shader.
 */
extern void (*GRHISimpleMaterialHook)( const FSimpleMaterialInfo* Info, DWORD PassFlags, FPixelShaderRHIParamRef PixelShader );

/**
 * Set by a renderer that draws no light passes: called before each base pass draw with whether its primitive is in a
 * light environment, and that environment's representative light (towards it, its colour; black for none).
 */
extern void (*GRHISimpleLightHook)( UBOOL bLightEnvironment, const FVector& Direction, const FLinearColor& Color );

#endif
