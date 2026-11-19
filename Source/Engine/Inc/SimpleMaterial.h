/*=============================================================================
	SimpleMaterial.h: what a material is to the simple shader tier.

	The tier draws base passes with Epic's hand-built mobile shaders (Engine/Shaders/Mobile, the OpenGL ES 2 path
	of the later engine) instead of the material's own compiled shaders. Those shaders take a fixed set of
	inputs that mobile content carries as properties: a base texture, a normal, a mask and an emissive texture,
	where alpha comes from. UT3's materials have no such properties; they are derived here from the material's
	expressions, input by input (tools/dev/mobilematch.py does the same on packages and grades the result).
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

struct FSimpleMaterialInfo
{
	/** Indices into the material's uniform 2D textures (the pixel shader's Texture2D_<n>), INDEX_NONE when there is none. */
	INT		BaseTexture;
	INT		NormalTexture;
	INT		MaskTexture;
	INT		EmissiveTexture;
	BYTE	BlendMode;
	BITFIELD bUnlit:1;
	BITFIELD bTwoSided:1;
	/** The colour input multiplies by the vertex colour. */
	BITFIELD bVertexColor:1;
	/** The base texture's coordinates are panned, rotated or tiled. */
	BITFIELD bBaseTransformed:1;
	/** Alpha (opacity or the mask) comes from the base texture, else from the mask texture or a constant. */
	BITFIELD bAlphaFromBase:1;
	/** The texture alpha comes from has no alpha channel: its red is what the material takes. */
	BITFIELD bAlphaIsRed:1;
	/** Emissive is connected beside diffuse. */
	BITFIELD bEmissive:1;
	/** The material reads the scene behind it (distortion, scene colour or depth). */
	BITFIELD bReadsScene:1;
	/** Tiling of the base texture's coordinates when it is a constant one. */
	FLOAT	BaseTilingU, BaseTilingV;
	/**
	 * A material whose colour samples no texture: the colour, which the simple shader multiplies a white texture by.
	 * ColorVector is the material's uniform vector that is it (the pixel shader's UniformVector_<n>, a vector
	 * parameter's value), INDEX_NONE when none; else ConstantColor, when bConstantColor.
	 */
	INT		ColorVector;
	FLOAT	ConstantColor[4];
	BITFIELD bConstantColor:1;
	/** Textures the material samples that the simple shader has no slot for. */
	INT		NumDroppedTextures;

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

/** The texture the simple shaders take for a material's surface colour, as GetSimpleMaterialInfo finds it. */
class UTexture* GetSimpleBaseTexture( class UMaterial* Material );

/** The simple description of a material, made when first asked for (rendering thread). NULL: not a material with expressions. */
const FSimpleMaterialInfo* GetSimpleMaterialInfo( const class FMaterial* Material );

/**
 * Set by a renderer that substitutes shaders: called whenever a material's pixel shader parameters are set, with
 * the material's description, the pass of the shader (ESimplePassFlags) and the shader.
 */
extern void (*GRHISimpleMaterialHook)( const FSimpleMaterialInfo* Info, DWORD PassFlags, FPixelShaderRHIParamRef PixelShader );

#endif
