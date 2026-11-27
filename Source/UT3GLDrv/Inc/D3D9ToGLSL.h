/*=============================================================================
	D3D9ToGLSL.h: translates Direct3D 9 shader model 3 bytecode to GLSL.

	The game's compiled shaders (the shipped shader cache, and what a mod's materials compile to) are Direct3D 9
	bytecode. The OpenGL renderer runs them as they are: the bytecode is walked once and written out as GLSL for
	OpenGL 3.3 core or OpenGL ES 3.0, register for register, so the register bindings the engine holds for a
	shader stay valid. tools/dev/sm3census.py lists what the bytecode of a cache uses; that set is what is
	covered here.

	This file and its .cpp use nothing of the engine, so a test program can build them alone.
=============================================================================*/

#ifndef _INC_D3D9TOGLSL
#define _INC_D3D9TOGLSL

/** A growing ANSI text. */
struct FGLSLText
{
	char*	Data;
	int		Len;
	int		Cap;

	FGLSLText() : Data(0), Len(0), Cap(0) {}
	~FGLSLText();
	void Appendf( const char* Format, ... );
	void Append( const char* Text );
	void Empty() { Len = 0; if( Data ) { Data[0] = 0; } }
	const char* operator*() const { return Data ? Data : ""; }

private:
	FGLSLText( const FGLSLText& );
	FGLSLText& operator=( const FGLSLText& );
};

/** Slots of what a vertex shader hands to a pixel shader: TEXCOORD0-7, then COLOR0-1. */
enum { GLSL_NUM_VARYINGS = 10 };

/** Vertex attribute locations, one per vertex element usage the game's shaders declare. */
enum
{
	GLSL_ATTRIB_Position		= 0,
	GLSL_ATTRIB_BlendWeight		= 1,
	GLSL_ATTRIB_BlendIndices	= 2,
	GLSL_ATTRIB_Normal			= 3,
	GLSL_ATTRIB_Color0			= 4,
	GLSL_ATTRIB_Color1			= 5,
	GLSL_ATTRIB_Tangent			= 6,
	GLSL_ATTRIB_Binormal		= 7,
	GLSL_ATTRIB_TexCoord0		= 8,	// to 15
	GLSL_NUM_ATTRIBS			= 16
};

/**
 * The attribute location of a Direct3D vertex element usage (D3DDECLUSAGE) and usage index, or -1 when the
 * game's shaders have no such input.
 */
int D3D9ToGLSL_AttribLocation( unsigned int Usage, unsigned int UsageIndex );

/** One shader, translated: its text in pieces, and what it reads and writes. */
struct FD3D9ToGLSLShader
{
	/** Vertex shader (else pixel shader). */
	bool			bVertexShader;

	/** Constants defined in the code and helper functions: goes before main(). */
	FGLSLText		Globals;
	/** The whole main() function. */
	FGLSLText		Main;

	/** Vertex shader: attribute locations read (bit per GLSL_ATTRIB_*). */
	unsigned int	AttribMask;
	/** Varying slots written (vertex shader) or read (pixel shader). */
	unsigned int	VaryingMask;
	/** Number of float constant registers the shader can address: the size of its uniform array. */
	int				NumConstants;
	/** Samplers used, and which of them are cube maps (bit per sampler register). */
	unsigned int	SamplerMask;
	unsigned int	CubeSamplerMask;
	/** Samplers that compare with a depth texture (sampler2DShadow). */
	unsigned int	ShadowSamplerMask;
	/** Pixel shader: writes depth. */
	bool			bWritesDepth;
	/** Number of instructions translated. */
	int				NumInstructions;

	/** Why the translation failed; empty when it did not. */
	char			Error[256];

	FD3D9ToGLSLShader()
	:	bVertexShader(false), AttribMask(0), VaryingMask(0), NumConstants(0), SamplerMask(0), CubeSamplerMask(0), ShadowSamplerMask(0)
	,	bWritesDepth(false), NumInstructions(0)
	{
		Error[0] = 0;
	}
};

/**
 * Translates one shader.
 *
 * @param	Tokens		the bytecode, from its version token
 * @param	NumTokens	number of 32-bit tokens
 * @param	Out			the translation
 * @param	ShadowSamplerMask	2D samplers of the shader that read a depth texture with Direct3D's hardware
 *						shadow filtering (bit per sampler register): the third coordinate is compared with the
 *						texture's depth and the answer is the share of the texels around that are not nearer.
 *						The bytecode does not say so; in GLSL such a sampler is a sampler2DShadow
 * @return	false when the bytecode holds something that is not covered; Out.Error says what
 */
bool D3D9ToGLSL_Translate( const unsigned int* Tokens, int NumTokens, FD3D9ToGLSLShader& Out, unsigned int ShadowSamplerMask = 0 );

/**
 * Writes the complete source of a translated shader.
 *
 * Names shared by the two stages of a program: uniform arrays "vc" and "pc" (the float constant registers of the
 * vertex and the pixel shader), samplers "ps0" to "ps15", varyings "vTC0" to "vTC7", "vCol0", "vCol1", vertex
 * attributes "in_<location>", the vertex shader's "u_posfix" (xy: half a pixel of the viewport in clip units,
 * which puts pixel centres where Direct3D 9 has them; zw: how each attribute is stored, D3D9ToGLSL_AttribText),
 * and the pixel shader's "u_alphatest" (x: reference alpha, y: 0 for no alpha test, else 1 less, 2 less or equal,
 * 3 greater, 4 greater or equal, 5 equal, 6 not equal, 7 never: the pixel is dropped unless its alpha compares so
 * with the reference).
 *
 * @param	Shader				the translated shader
 * @param	LinkedVaryingMask	a vertex shader declares these varying slots too (the ones its pixel shader reads)
 * @param	bES					OpenGL ES 3.0 text, else OpenGL 3.3 core
 * @param	OutSource			the source
 */
void D3D9ToGLSL_Assemble( const FD3D9ToGLSLShader& Shader, unsigned int LinkedVaryingMask, bool bES, FGLSLText& OutSource );

/**
 * How a vertex attribute is stored, two bits per attribute location: bit 0 in u_posfix.z, bit 1 in u_posfix.w (bit n
 * of each for location n). Integer data reaches the shader normalized, a format every graphics API reads as it is,
 * and the shader turns it back into the integers Direct3D 9 gives.
 */
enum
{
	GLSL_ATTRIB_STORED_AsRead		= 0,
	GLSL_ATTRIB_STORED_Bytes		= 1,	// four 8-bit integers, normalized
	GLSL_ATTRIB_STORED_Shorts		= 2,	// two signed 16-bit integers, normalized as unsigned
	GLSL_ATTRIB_STORED_BlueFirst	= 3,	// a colour stored blue first (OpenGL ES)
};

/**
 * GLSL (every dialect) that reads an attribute as Direct3D 9 gives it, after u_posfix is declared: ut3_attrib(raw,
 * bit) for every kind, ut3_ints(raw, bit) for the integers alone (float, vec2, vec3 and vec4); bit is 2^-location,
 * written by D3D9ToGLSL_AttribBit.
 */
extern const char D3D9ToGLSL_AttribText[];
void D3D9ToGLSL_AttribBit( int Location, char* Buffer, int Size );

#endif
