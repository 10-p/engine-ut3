/*=============================================================================
	UT3GLDrv.h: the OpenGL renderer (OpenGL 3.3 core; written to what it shares with OpenGL ES 3.0).

	It implements the RHI method list of this engine as D3D9Drv does, method for method, and runs the game's
	Direct3D 9 shader bytecode by translating it to GLSL (D3D9ToGLSL.h). Direct3D's conventions are kept, not
	converted: render targets are addressed from their top row (every vertex shader turns y over, the finished
	frame is turned back once when it is shown), pixel centres lie on whole numbers, depth runs from 0 to 1.
	After Epic's later OpenGLDrv where OpenGL itself is concerned. The window and the context come from SDL 2.
=============================================================================*/

#ifndef _INC_UT3GLDRV
#define _INC_UT3GLDRV

#define SDL_MAIN_HANDLED
#include "SDL.h"
// types and constants only: every call goes through the function table below
#include "SDL_opengl.h"

#include "D3D9ToGLSL.h"
#include "UT3HDR.h"

#if UT3_WITH_HDR
/**
 * Shows an encoded HDR frame in a window by a way OpenGL has not (UT3GLPresent.cpp): the renderer draws the frame's
 * encoded image and hands its pixels over. A window it shows in is made with GetWindowFlags in place of
 * SDL_WINDOW_OPENGL.
 */
class FOpenGLHDRPresenter
{
public:
	virtual ~FOpenGLHDRPresenter() {}
	/** How the frame is to be encoded. */
	virtual EHDROutput GetOutput() const = 0;
	/** What it shows through, for the log. */
	virtual const TCHAR* GetDescription() const = 0;
	/** The SDL window flag of a window it shows in. */
	virtual DWORD GetWindowFlags() const = 0;
	/** The encoded image's OpenGL format, and the format and type its pixels are read back with. */
	virtual void GetImageFormat(GLenum& OutInternalFormat,GLenum& OutFormat,GLenum& OutType,INT& OutBytesPerPixel) const = 0;
	/**
	 * Before a frame is drawn for a window (rendering thread).
	 * @return FALSE when nothing can be shown now (a minimised window): the frame is dropped
	 */
	virtual UBOOL BeginFrame(SDL_Window* Window,UBOOL bVSync,INT& OutSizeX,INT& OutSizeY) = 0;
	/** Where the frame's pixels go: BeginFrame's size, the frame's top row first. */
	virtual void* GetPixelBuffer(SDL_Window* Window) = 0;
	/** Shows the pixels. */
	virtual void EndFrame(SDL_Window* Window) = 0;
	/** The window is about to go (game thread, the rendering thread stopped). */
	virtual void OnWindowClosing(SDL_Window* Window) = 0;
};

#if UT3_WITH_VULKAN_PRESENT && !PLATFORM_WEB
/** A Vulkan swap chain (UT3GLPresentVulkan.cpp), or NULL with the reason there is none for the output that is asked for. */
FOpenGLHDRPresenter* OpenGLCreateVulkanHDRPresenter(INT WantedOutput,FString& OutReason);
#endif
#endif

/*-----------------------------------------------------------------------------
	OpenGL functions, looked up when the context exists.
-----------------------------------------------------------------------------*/

#define UT3GL_FUNCTIONS(F) \
	F(void, Enable, (GLenum)) \
	F(void, Disable, (GLenum)) \
	F(void, CullFace, (GLenum)) \
	F(void, FrontFace, (GLenum)) \
	F(void, PolygonMode, (GLenum, GLenum)) \
	F(void, PolygonOffset, (GLfloat, GLfloat)) \
	F(void, DepthFunc, (GLenum)) \
	F(void, DepthMask, (GLboolean)) \
	F(void, DepthRange, (GLdouble, GLdouble)) \
	F(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
	F(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) \
	F(void, BlendEquationSeparate, (GLenum, GLenum)) \
	F(void, StencilFuncSeparate, (GLenum, GLenum, GLint, GLuint)) \
	F(void, StencilOpSeparate, (GLenum, GLenum, GLenum, GLenum)) \
	F(void, StencilMask, (GLuint)) \
	F(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) \
	F(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) \
	F(void, Clear, (GLbitfield)) \
	F(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(void, ClearDepth, (GLdouble)) \
	F(void, ClearStencil, (GLint)) \
	F(void, GenBuffers, (GLsizei, GLuint*)) \
	F(void, DeleteBuffers, (GLsizei, const GLuint*)) \
	F(void, BindBuffer, (GLenum, GLuint)) \
	F(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
	F(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*)) \
	F(void, GetBufferSubData, (GLenum, GLintptr, GLsizeiptr, void*)) \
	F(void, GenVertexArrays, (GLsizei, GLuint*)) \
	F(void, BindVertexArray, (GLuint)) \
	F(void, DeleteVertexArrays, (GLsizei, const GLuint*)) \
	F(void, EnableVertexAttribArray, (GLuint)) \
	F(void, DisableVertexAttribArray, (GLuint)) \
	F(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
	F(void, VertexAttrib4fv, (GLuint, const GLfloat*)) \
	F(void, DrawArrays, (GLenum, GLint, GLsizei)) \
	F(void, DrawElements, (GLenum, GLsizei, GLenum, const void*)) \
	F(void, DrawElementsInstanced, (GLenum, GLsizei, GLenum, const void*, GLsizei)) \
	F(void, VertexAttribDivisor, (GLuint, GLuint)) \
	F(void, GenTextures, (GLsizei, GLuint*)) \
	F(void, DeleteTextures, (GLsizei, const GLuint*)) \
	F(void, BindTexture, (GLenum, GLuint)) \
	F(void, ActiveTexture, (GLenum)) \
	F(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
	F(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
	F(void, CompressedTexImage2D, (GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void*)) \
	F(void, CompressedTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLsizei, const void*)) \
	F(void, TexParameteri, (GLenum, GLenum, GLint)) \
	F(void, TexParameterf, (GLenum, GLenum, GLfloat)) \
	F(void, GetTexImage, (GLenum, GLint, GLenum, GLenum, void*)) \
	F(void, GetCompressedTexImage, (GLenum, GLint, void*)) \
	F(void, PixelStorei, (GLenum, GLint)) \
	F(void, GenSamplers, (GLsizei, GLuint*)) \
	F(void, DeleteSamplers, (GLsizei, const GLuint*)) \
	F(void, BindSampler, (GLuint, GLuint)) \
	F(void, SamplerParameteri, (GLuint, GLenum, GLint)) \
	F(void, SamplerParameterf, (GLuint, GLenum, GLfloat)) \
	F(void, GenFramebuffers, (GLsizei, GLuint*)) \
	F(void, DeleteFramebuffers, (GLsizei, const GLuint*)) \
	F(void, BindFramebuffer, (GLenum, GLuint)) \
	F(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
	F(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
	F(GLenum, CheckFramebufferStatus, (GLenum)) \
	F(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
	F(void, GenRenderbuffers, (GLsizei, GLuint*)) \
	F(void, DeleteRenderbuffers, (GLsizei, const GLuint*)) \
	F(void, BindRenderbuffer, (GLenum, GLuint)) \
	F(void, RenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) \
	F(void, RenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei)) \
	F(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
	F(void, ReadBuffer, (GLenum)) \
	F(void, DrawBuffers, (GLsizei, const GLenum*)) \
	F(GLuint, CreateShader, (GLenum)) \
	F(void, ShaderSource, (GLuint, GLsizei, const GLchar**, const GLint*)) \
	F(void, CompileShader, (GLuint)) \
	F(void, GetShaderiv, (GLuint, GLenum, GLint*)) \
	F(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
	F(void, DeleteShader, (GLuint)) \
	F(GLuint, CreateProgram, (void)) \
	F(void, AttachShader, (GLuint, GLuint)) \
	F(void, LinkProgram, (GLuint)) \
	F(void, GetProgramiv, (GLuint, GLenum, GLint*)) \
	F(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
	F(void, DeleteProgram, (GLuint)) \
	F(void, UseProgram, (GLuint)) \
	F(GLint, GetUniformLocation, (GLuint, const GLchar*)) \
	F(void, Uniform1i, (GLint, GLint)) \
	F(void, Uniform4fv, (GLint, GLsizei, const GLfloat*)) \
	F(void, Uniform1f, (GLint, GLfloat)) \
	F(void, Uniform2fv, (GLint, GLsizei, const GLfloat*)) \
	F(void, Uniform3fv, (GLint, GLsizei, const GLfloat*)) \
	F(void, GetActiveUniform, (GLuint, GLuint, GLsizei, GLsizei*, GLint*, GLenum*, GLchar*)) \
	F(void, UniformMatrix3fv, (GLint, GLsizei, GLboolean, const GLfloat*)) \
	F(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*)) \
	F(void, BindAttribLocation, (GLuint, GLuint, const GLchar*)) \
	F(void, GenQueries, (GLsizei, GLuint*)) \
	F(void, DeleteQueries, (GLsizei, const GLuint*)) \
	F(void, BeginQuery, (GLenum, GLuint)) \
	F(void, EndQuery, (GLenum)) \
	F(void, GetQueryObjectuiv, (GLuint, GLenum, GLuint*)) \
	F(const GLubyte*, GetString, (GLenum)) \
	F(void, GetIntegerv, (GLenum, GLint*)) \
	F(GLenum, GetError, (void)) \
	F(void, Finish, (void)) \
	F(void, Flush, (void))

/** The OpenGL functions the renderer calls. */
struct FOpenGLFunctions
{
#define UT3GL_DECLARE(Result, Name, Parameters) Result (APIENTRY *Name) Parameters;
	UT3GL_FUNCTIONS(UT3GL_DECLARE)
#undef UT3GL_DECLARE

	/** Not in OpenGL 3.3 itself (OpenGL 4.2, OpenGL ES 3.0, or the texture storage extension): NULL without it. */
	void (APIENTRY *TexStorage2D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);

	/** OpenGL ES's spellings of glDepthRange and glClearDepth (also in OpenGL 4.1): NULL without them. */
	void (APIENTRY *DepthRangef)(GLfloat, GLfloat);
	void (APIENTRY *ClearDepthf)(GLfloat);

	/** Reading a buffer in OpenGL ES 3.0, which has no glGetBufferSubData: NULL without them (WebGL 2 has
	 *  neither; the editor's page build reads with glGetBufferSubData, the game's reads none). */
	void* (APIENTRY *MapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
	GLboolean (APIENTRY *UnmapBuffer)(GLenum);

	/** Program binaries (OpenGL 4.1, OpenGL ES 3.0, or the extension): NULL without them. */
	void (APIENTRY *GetProgramBinary)(GLuint, GLsizei, GLsizei*, GLenum*, void*);
	void (APIENTRY *ProgramBinary)(GLuint, GLenum, const void*, GLsizei);
	void (APIENTRY *ProgramParameteri)(GLuint, GLenum, GLint);

	/** Sync objects (OpenGL 3.2, OpenGL ES 3.0): NULL without them. */
	GLsync (APIENTRY *FenceSync)(GLenum, GLbitfield);
	GLenum (APIENTRY *ClientWaitSync)(GLsync, GLbitfield, GLuint64);
	void (APIENTRY *DeleteSync)(GLsync);
};
extern FOpenGLFunctions GL;

/**
 * S3TC (DXT) textures where the graphics card reads none (UT3GLTranscode.cpp): 0, or what a DXT level is encoded
 * as when it is uploaded.
 */
enum { OPENGL_TRANSCODE_NONE = 0, OPENGL_TRANSCODE_ASTC = 1, OPENGL_TRANSCODE_ETC2 = 2 };
extern INT GOpenGLTranscode;
extern UBOOL OpenGLInitTranscode(INT Target);
extern UINT OpenGLTranscodedLevelSize(GLenum UploadFormat,UINT SizeX,UINT SizeY);
extern UBOOL OpenGLTranscodeLevel(EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const BYTE* Data,TArray<BYTE>& Out);
/**
 * Has a level of a 2D texture encoded on another thread and uploaded when it is done (OpenGLTranscodeFinishSome);
 * the texture is drawn with its smaller levels until then. FALSE: not taken (a small level, no threads): the
 * caller encodes it now.
 */
extern UBOOL OpenGLTranscodeLevelLater(class FOpenGLTextureBase* Texture,GLenum FaceTarget,UINT MipIndex,EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const TArray<BYTE>& Data);
/** Uploads levels that were encoded on other threads, for as long as the time allows; once a frame. */
extern void OpenGLTranscodeFinishSome(DOUBLE BudgetSeconds);

/**
 * The renderer runs by the rules of OpenGL ES 3.0 and WebGL 2 (always in a browser; -gles elsewhere, to see the
 * web's renderer on a desktop). What that takes away, and what stands in:
 * - no reading of textures back: every level that is filled is also kept in memory, for read locks;
 * - no BGRA: 8-bit colour textures are uploaded with red and blue swapped, vertex colours are swapped by the vertex
 *   shader (u_posfix.zw says which attributes), read-back swaps after reading;
 * - no polygon mode (wireframe), no sample counts from occlusion queries (any sample, or none);
 * - glDepthRangef and glClearDepthf.
 */
extern UBOOL GOpenGLES;

/**
 * The context is OpenGL ES 2.0: the simple renderer's at its GLES2 level, natively (a page's context is WebGL 2).
 * On top of GOpenGLES:
 * - GLSL ES 1.00 shader text;
 * - no sampler objects (filtering and addressing are set on each texture as it is bound), no texture storage
 *   call, no program binaries; vertex array objects, instanced draws and occlusion queries by extension;
 * - one framebuffer binding point and no blit: copies are a quad drawn with a small program;
 * - formats without sized names; float colour targets by extension;
 * - no base level: a DXT level encoded again for a card without S3TC is encoded where it is uploaded.
 */
extern UBOOL GOpenGLES2;

/**
 * The simple renderer's session: every draw is a program of the driver built on this one, GLSL ES 1.00 in an
 * OpenGL ES context; no shader is translated, and a draw without such a program is left out.
 */
extern UBOOL GOpenGLSimpleSession;

/**
 * OpenGL ES 3.0's features beyond its calls are used: core occlusion queries, frames held for the card in a page,
 * texture levels encoded on other threads. Off in an OpenGL ES 2.0 context and in the simple renderer's GLES2 level.
 */
extern UBOOL GOpenGLES3Features;

// Constants of extensions that are everywhere but not in every header.
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT		0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT		0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT		0x83F3
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT	0x8C4D
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT	0x8C4E
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT	0x8C4F
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT			0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT		0x84FF
#endif

/** This is a macro that casts a dynamically bound RHI reference to the appropriate OpenGL type. */
#define DYNAMIC_CAST_OPENGLRESOURCE(Type,Name) \
	FOpenGL##Type* Name = (FOpenGL##Type*)Name##RHI;

class FOpenGLDynamicRHI;

/*-----------------------------------------------------------------------------
	States.
-----------------------------------------------------------------------------*/

class FOpenGLSamplerState : public FRefCountedObject, public TDynamicRHIResource<RRT_SamplerState>
{
public:
	/** The sampler object (none in an OpenGL ES 2 context). */
	GLuint Sampler;
	/** What the state asks for, for a context without sampler objects. */
	GLenum WrapS, WrapT, MinFilter, MagFilter;
	FLOAT Anisotropy;

	FOpenGLSamplerState() : Sampler(0), WrapS(0), WrapT(0), MinFilter(0), MagFilter(0), Anisotropy(1.0f) {}
	~FOpenGLSamplerState();
};

class FOpenGLRasterizerState : public FRefCountedObject, public TDynamicRHIResource<RRT_RasterizerState>
{
public:
	FRasterizerStateInitializerRHI Initializer;
};

class FOpenGLDepthState : public FRefCountedObject, public TDynamicRHIResource<RRT_DepthState>
{
public:
	UBOOL bZEnable;
	UBOOL bZWriteEnable;
	GLenum ZFunc;
};

class FOpenGLStencilState : public FRefCountedObject, public TDynamicRHIResource<RRT_StencilState>
{
public:
	UBOOL bStencilEnable;
	UBOOL bTwoSidedStencilMode;
	GLenum StencilFunc;
	GLenum StencilFail;
	GLenum StencilZFail;
	GLenum StencilPass;
	GLenum CCWStencilFunc;
	GLenum CCWStencilFail;
	GLenum CCWStencilZFail;
	GLenum CCWStencilPass;
	DWORD StencilReadMask;
	DWORD StencilWriteMask;
	DWORD StencilRef;
};

class FOpenGLBlendState : public FRefCountedObject, public TDynamicRHIResource<RRT_BlendState>
{
public:
	UBOOL bAlphaBlendEnable;
	GLenum ColorBlendOperation;
	GLenum ColorSourceBlendFactor;
	GLenum ColorDestBlendFactor;
	GLenum AlphaBlendOperation;
	GLenum AlphaSourceBlendFactor;
	GLenum AlphaDestBlendFactor;
	/** The alpha test, which pixel shaders do themselves: 0 for none, else the comparison (ECompareFunction + 1). */
	FLOAT AlphaTestFunc;
	FLOAT AlphaRef;
};

/*-----------------------------------------------------------------------------
	Vertex declarations, buffers.
-----------------------------------------------------------------------------*/

/** One vertex element as OpenGL takes it. */
struct FOpenGLVertexElement
{
	BYTE	StreamIndex;
	BYTE	Offset;
	/** Attribute location (GLSL_ATTRIB_*). */
	BYTE	Location;
	/** Number of components, or GL_BGRA for a colour. */
	GLint	Size;
	/** A colour stored blue first where the driver has no GL_BGRA: the vertex shader swaps it. */
	UBOOL	bSwapRedBlue;
	GLenum	Type;
	GLboolean bNormalized;
};

class FOpenGLVertexDeclaration : public FRefCountedObject, public TDynamicRHIResource<RRT_VertexDeclaration>
{
public:
	enum { MAX_USED_STREAMS = 8 };

	TArray<FOpenGLVertexElement> Elements;
	/** GOpenGLES: the attribute locations whose data is stored blue first, one bit each, for the vertex shader to swap. */
	DWORD SwapRedBlueMask;
	/** How each attribute location's data is stored (GLSL_ATTRIB_STORED_*): its bit 0 in [0], its bit 1 in [1], for u_posfix.zw. */
	DWORD StoredBits[2];
	/** The streams the elements read, in the order they first appear (more than MAX_USED_STREAMS: NumUsedStreams is -1). */
	INT NumUsedStreams;
	BYTE UsedStreams[MAX_USED_STREAMS];

	~FOpenGLVertexDeclaration();
};

/** What a vertex array object describes: a declaration read from these buffers, the vertices counted from a base. */
struct FOpenGLVertexArrayKey
{
	const FOpenGLVertexDeclaration* Declaration;
	INT BaseVertexIndex;
	/** Per stream the declaration reads (its order): the buffer, and its stride with bit 31 set for instance data. */
	GLuint Buffers[FOpenGLVertexDeclaration::MAX_USED_STREAMS];
	DWORD Strides[FOpenGLVertexDeclaration::MAX_USED_STREAMS];

	UBOOL operator==(const FOpenGLVertexArrayKey& Other) const
	{
		return appMemcmp(this,&Other,sizeof(*this)) == 0;
	}
	friend DWORD GetTypeHash(const FOpenGLVertexArrayKey& Key)
	{
		DWORD Hash = PointerHash(Key.Declaration,(DWORD)Key.BaseVertexIndex);
		for( INT Index=0; Index<FOpenGLVertexDeclaration::MAX_USED_STREAMS && Key.Buffers[Index]; Index++ )
		{
			Hash = (Hash ^ Key.Buffers[Index]) * 0x01000193u;
			Hash = (Hash ^ Key.Strides[Index]) * 0x01000193u;
		}
		return Hash;
	}
};

/** A vertex array object, and the index buffer bound in it. */
struct FOpenGLVertexArray
{
	FOpenGLVertexArrayKey Key;
	GLuint VertexArray;
	GLuint ElementBuffer;
	DWORD ElementBufferGeneration;
	/** The attributes of streams of stride 0: off in the object, their current values set at each draw. */
	DWORD ConstantAttribMask;
	/** The vertex buffers of the key; each lists this object, and takes it along when it goes. */
	class FOpenGLVertexBuffer* Buffers[FOpenGLVertexDeclaration::MAX_USED_STREAMS];
};

/** Vertex array objects in a set, found by what they describe. */
struct FOpenGLVertexArrayKeyFuncs : BaseKeyFuncs<FOpenGLVertexArray*,FOpenGLVertexArrayKey,FALSE>
{
	static const FOpenGLVertexArrayKey& GetSetKey(FOpenGLVertexArray* Element)
	{
		return Element->Key;
	}
	static UBOOL Matches(const FOpenGLVertexArrayKey& A,const FOpenGLVertexArrayKey& B)
	{
		return A == B;
	}
	static DWORD GetKeyHash(const FOpenGLVertexArrayKey& Key)
	{
		return GetTypeHash(Key);
	}
};

/** What a vertex declaration is made from: each element's fields, three words an element. */
struct FOpenGLVertexDeclarationKey
{
	TArray<DWORD> Fields;
	DWORD Hash;

	FOpenGLVertexDeclarationKey() : Hash(0) {}
	explicit FOpenGLVertexDeclarationKey(const FVertexDeclarationElementList& Elements);
	UBOOL operator==(const FOpenGLVertexDeclarationKey& Other) const;
	friend DWORD GetTypeHash(const FOpenGLVertexDeclarationKey& Key)
	{
		return Key.Hash;
	}
};

/** A vertex or index buffer. */
class FOpenGLBufferBase : public FRefCountedObject
{
public:
	GLuint	Buffer;
	GLenum	Target;
	UINT	Size;
	UBOOL	bDynamic;
	/** Index buffers: bytes per index. */
	UINT	Stride;

	/** The first bytes as last written: a stream of stride 0 gives every vertex its entry from here. */
	enum { NUM_FIRST_BYTES = 16 };
	BYTE	FirstBytes[NUM_FIRST_BYTES];

	/** The memory handed out by a lock, and what it covers. */
	TArray<BYTE> LockBuffer;
	UINT	LockOffset;
	UINT	LockSize;
	UBOOL	bLockedReadOnly;

	FOpenGLBufferBase(GLenum InTarget,UINT InSize,UBOOL bInDynamic,UINT InStride,const void* InitialData);
	~FOpenGLBufferBase();
	void* Lock(UINT Offset,UINT InSize,UBOOL bReadOnly);
	void Unlock();
};

class FOpenGLVertexBuffer : public FOpenGLBufferBase, public TDynamicRHIResource<RRT_VertexBuffer>
{
public:
	/** The vertex array objects that read this buffer. */
	TArray<FOpenGLVertexArray*> VertexArrays;

	FOpenGLVertexBuffer(UINT InSize,UBOOL bInDynamic,const void* InitialData)
	:	FOpenGLBufferBase(GL_ARRAY_BUFFER,InSize,bInDynamic,0,InitialData)
	{}
	~FOpenGLVertexBuffer();
};

/** Without a polygon mode (OpenGL ES): the edges of triangles a wireframe draw takes, as a line list. */
struct FOpenGLWireLines
{
	TRefCountPtr<FOpenGLBufferBase> Buffer;
	UINT NumIndices;
};

class FOpenGLIndexBuffer : public FOpenGLBufferBase, public TDynamicRHIResource<RRT_IndexBuffer>
{
public:
	FOpenGLIndexBuffer(UINT InStride,UINT InSize,UBOOL bInDynamic,const void* InitialData)
	:	FOpenGLBufferBase(GL_ELEMENT_ARRAY_BUFFER,InSize,bInDynamic,InStride,InitialData)
	{}

	/** The edges of the ranges of triangles wireframe draws took (by range and kind), until the buffer is written. */
	TMap<QWORD,FOpenGLWireLines> WireLines;
};

/*-----------------------------------------------------------------------------
	Textures and surfaces.
-----------------------------------------------------------------------------*/

/** How a pixel format goes to OpenGL. */
struct FOpenGLFormat
{
	GLenum	InternalFormat;
	GLenum	InternalFormatSRGB;
	GLenum	Format;
	GLenum	Type;
	UBOOL	bCompressed;
	UBOOL	bDepth;
	/** What a sampler reads for green, blue and alpha when the format does not hold them, as Direct3D has it. */
	GLint	Swizzle[4];
	/** The data is blue, green, red, alpha and the driver only takes red first: swapped when uploaded. */
	UBOOL	bSwapRedBlue;
};
extern FOpenGLFormat GOpenGLFormats[PF_MAX];

/** A texture: 2D, or a cube map. */
class FOpenGLTextureBase : public FRefCountedObject
{
public:
	GLuint	Texture;
	/** GL_TEXTURE_2D or GL_TEXTURE_CUBE_MAP. */
	GLenum	Target;
	UINT	SizeX;
	UINT	SizeY;
	BYTE	Format;
	UINT	NumMips;
	UBOOL	bSRGB;
	UBOOL	bDynamic;
	/** GOpenGLES2: the filtering and addressing last set on the texture itself (0: none yet). */
	GLenum	AppliedWrapS, AppliedWrapT, AppliedMinFilter, AppliedMagFilter;
	FLOAT	AppliedAnisotropy;

	/** The memory handed out by a lock of one mip of one face; several mips can be locked at a time. */
	struct FLock
	{
		GLenum	FaceTarget;
		UINT	MipIndex;
		UBOOL	bWrite;
		TArray<BYTE> Data;
	};
	TArray<FLock*> Locks;

	/** With -glcheck: a checksum of what each level was last filled with (key: face and level), to check reads. */
	TMap<DWORD,DWORD> UploadedCrcs;
	/** The levels still being encoded on another thread (a bit per level), and the level the texture is drawn from meanwhile. */
	DWORD	PendingLevels;
	GLint	AppliedBaseLevel;
	/** Draws the texture from its largest level whose every smaller level is there; the texture is bound. */
	void ApplyBaseLevel();
	/**
	 * The first of its levels that may be read again, and so are kept: 0 (TexCreate_LevelsCopiedLater, a dynamic
	 * texture), 1 (TexCreate_SmallerLevelsCopiedLater), else NumMips.
	 */
	UINT	FirstKeptLevel;
	/** GOpenGLES: what each level was last filled with, by (face target << 8) | level; read locks are served from it. */
	TMap<DWORD,TArray<BYTE>*> FilledLevels;

	FOpenGLTextureBase(GLenum InTarget,UINT InSizeX,UINT InSizeY,BYTE InFormat,UINT InNumMips,DWORD Flags);
	~FOpenGLTextureBase();

	UBOOL IsSRGB() const { return bSRGB; }
	UBOOL IsDynamic() const { return bDynamic; }

	/** Bytes of one mip level, and of one of its rows. */
	UINT GetMipSize(UINT MipIndex,UINT& OutStride) const;
	void* Lock(GLenum FaceTarget,UINT MipIndex,UBOOL bIsDataBeingWrittenTo,UINT& DestStride);
	void Unlock(GLenum FaceTarget,UINT MipIndex);
};

template<ERHIResourceTypes ResourceTypeEnum>
class TOpenGLTexture : public FOpenGLTextureBase, public TDynamicRHIResource<ResourceTypeEnum>
{
public:
	TOpenGLTexture(GLenum InTarget,UINT InSizeX,UINT InSizeY,BYTE InFormat,UINT InNumMips,DWORD Flags)
	:	FOpenGLTextureBase(InTarget,InSizeX,InSizeY,InFormat,InNumMips,Flags)
	{}
};

typedef TOpenGLTexture<RRT_Texture>			FOpenGLTexture;
typedef TOpenGLTexture<RRT_Texture2D>		FOpenGLTexture2D;
typedef TOpenGLTexture<RRT_TextureCube>		FOpenGLTextureCube;
typedef TOpenGLTexture<RRT_SharedTexture2D>	FOpenGLSharedTexture2D;

class FOpenGLSharedMemoryResource : public FRefCountedObject, public TDynamicRHIResource<RRT_SharedMemoryResource> {};

/** Something that can be drawn to: a level of a texture, or a render buffer. */
class FOpenGLSurface : public FRefCountedObject, public TDynamicRHIResource<RRT_Surface>
{
public:
	/** The texture that reads of the surface go to. */
	TRefCountPtr<FOpenGLTexture2D> ResolveTargetTexture2D;
	TRefCountPtr<FOpenGLTextureCube> ResolveTargetTextureCube;

	/** The texture that is drawn to; the resolve target itself when the surface is not dedicated. */
	TRefCountPtr<FOpenGLTexture2D> Texture2D;
	TRefCountPtr<FOpenGLTextureCube> TextureCube;

	/** What is attached to a framebuffer: a texture image (with its target: 2D or a cube face), or a render buffer. */
	GLuint	AttachTexture;
	GLenum	AttachTarget;
	GLuint	Renderbuffer;

	UINT	SizeX;
	UINT	SizeY;
	BYTE	Format;
	/** The back buffer of the viewport. */
	UBOOL	bBackBuffer;

	/** Samples per pixel of a multisampled surface (a render buffer), else 1. */
	UINT	NumSamples;
	/**
	 * A multisampled depth buffer's copy with one sample per pixel, for drawing to a colour target that is not
	 * multisampled (the frame's user interface): made, and brought up to date, when such a pair is set. A colour
	 * buffer's, where the driver resolves into a renderbuffer only (CopyToResolveTarget).
	 */
	GLuint	SingleSampleRenderbuffer;

	FOpenGLSurface(UINT InSizeX,UINT InSizeY,BYTE InFormat)
	:	AttachTexture(0), AttachTarget(GL_TEXTURE_2D), Renderbuffer(0), SizeX(InSizeX), SizeY(InSizeY), Format(InFormat), bBackBuffer(FALSE)
	,	NumSamples(1), SingleSampleRenderbuffer(0)
	{}
	~FOpenGLSurface();
};

/*-----------------------------------------------------------------------------
	Shaders.
-----------------------------------------------------------------------------*/

/** A constant of a Direct3D shader, as its constant table names it. */
struct FOpenGLNamedConstant
{
	ANSICHAR	Name[40];
	/** Float registers, else sampler registers. */
	UBOOL		bSampler;
	WORD		Index;
	WORD		Count;
};

/** A shader of either stage: the translation of its Direct3D bytecode. */
class FOpenGLShaderBase : public FRefCountedObject
{
public:
	FD3D9ToGLSLShader Translation;
	/** The bytecode's constant table, kept for a driver that feeds programs of its own by name (GOpenGLKeepConstantNames). */
	TArray<FOpenGLNamedConstant> NamedConstants;
	const FOpenGLNamedConstant* FindConstant(const ANSICHAR* Name,UBOOL bSampler=FALSE) const;
	/** For the simple driver: a vertex shader it can stand in for (1), or not (2); 0 until it has been looked at. */
	BYTE SimpleKind;
	/** The engine's name of the shader's type (a literal of the engine's), NULL where it gave none. */
	const TCHAR* TypeName;
	UBOOL bTranslated;
	/** Pixel shaders are compiled once; a vertex shader is compiled for the pixel shader it is linked with. */
	GLuint Shader;
	/** Names the bytecode in the program cache. */
	QWORD CodeHash;
	/** Said once when the shader cannot be used. */
	UBOOL bFailureLogged;

	FOpenGLShaderBase(const TArray<BYTE>& Code);
	~FOpenGLShaderBase();
};

class FOpenGLVertexShader : public FOpenGLShaderBase, public TDynamicRHIResource<RRT_VertexShader>
{
public:
	FOpenGLVertexShader(const TArray<BYTE>& Code) : FOpenGLShaderBase(Code) {}
};

class FOpenGLPixelShader : public FOpenGLShaderBase, public TDynamicRHIResource<RRT_PixelShader>
{
public:
	FOpenGLPixelShader(const TArray<BYTE>& Code) : FOpenGLShaderBase(Code) {}
};

/**
 * A program whose compiling and linking were asked for and not looked at since: where the driver compiles on threads
 * of its own, a draw that wants it goes on the list a frame's start asks about (FinishWantedPrograms).
 */
struct FOpenGLPendingLink
{
	GLuint	PendingProgram;
	/** A draw wants the pending program (it is in WantedPrograms), since then; the driver said it is complete. */
	UBOOL	bPendingWanted;
	DOUBLE	PendingWantedTime;
	UBOOL	bPendingComplete;
	/** How long the questions about the pending program waited for the driver. */
	DOUBLE	PendingWaitSeconds;
	/** 0: an FOpenGLProgram; else a program of a driver built on this one, which finishes it (FinishSubstituteLink). */
	BYTE	SubstituteKind;
};

/** A vertex and a pixel shader linked. */
struct FOpenGLProgram : public FOpenGLPendingLink
{
	GLuint	Program;
	/** The vertex shader object the pending program was made from. */
	GLuint	PendingVertexObject;
	/** The shaders the pending program is linked from (the program goes when either of them does). */
	FOpenGLShaderBase*	PendingVertexShader;
	FOpenGLShaderBase*	PendingPixelShader;
	/** The pending program was asked for by a draw (not ahead of use), then. */
	UBOOL	bPendingFromDraw;
	DOUBLE	PendingStartTime;
	/** A draw has used the program. */
	UBOOL	bDrawn;
	GLint	VertexConstantsLocation;
	GLint	PixelConstantsLocation;
	GLint	PosFixLocation;
	GLint	AlphaTestLocation;
	INT		NumVertexConstants;
	INT		NumPixelConstants;
	/** Which state of the constant registers, the viewport and the alpha test the program's uniforms hold. */
	DWORD	VertexConstantsSerial;
	DWORD	PixelConstantsSerial;
	DWORD	PosFixSerial;
	DWORD	AlphaTestSerial;
};

class FOpenGLBoundShaderState : public FRefCountedObject, public TDynamicRHIResource<RRT_BoundShaderState>
{
public:
	TRefCountPtr<FOpenGLVertexDeclaration> VertexDeclaration;
	TRefCountPtr<FOpenGLVertexShader> VertexShader;
	TRefCountPtr<FOpenGLPixelShader> PixelShader;
	/** Linked when first drawn with; owned by the renderer's program cache, which says when it changed. */
	FOpenGLProgram* Program;
	DWORD ProgramGeneration;

	FOpenGLBoundShaderState() : Program(NULL), ProgramGeneration(0) {}
};

/*-----------------------------------------------------------------------------
	Queries, viewports.
-----------------------------------------------------------------------------*/

class FOpenGLOcclusionQuery : public FRefCountedObject, public TDynamicRHIResource<RRT_OcclusionQuery>
{
public:
	GLuint	Query;
	DWORD	Result;
	UBOOL	bResultIsCached;
	UBOOL	bIssued;

	FOpenGLOcclusionQuery();
	~FOpenGLOcclusionQuery();
};

class FOpenGLViewport : public FRefCountedObject, public TDynamicRHIResource<RRT_Viewport>
{
public:
	FOpenGLViewport(FOpenGLDynamicRHI* InRHI,void* InWindowHandle,UINT InSizeX,UINT InSizeY,UBOOL bInIsFullscreen);
	~FOpenGLViewport();

	void Resize(UINT InSizeX,UINT InSizeY,UBOOL bInIsFullscreen);

	SDL_Window* GetWindow() const { return (SDL_Window*)WindowHandle; }
	UINT GetSizeX() const { return SizeX; }
	UINT GetSizeY() const { return SizeY; }
	UBOOL IsFullscreen() const { return bIsFullscreen; }

	/** In a page, a view that shares the canvas with others: its last frame, which the canvas does not keep. */
	GLuint KeptTexture;
	GLuint KeptFramebuffer;
	UINT KeptSizeX;
	UINT KeptSizeY;

protected:
	FOpenGLDynamicRHI* RHI;
	void* WindowHandle;
	UINT SizeX;
	UINT SizeY;
	UBOOL bIsFullscreen;
};

/*-----------------------------------------------------------------------------
	The renderer.
-----------------------------------------------------------------------------*/

/** Key of the program cache. */
struct FOpenGLProgramKey
{
	FOpenGLShaderBase* VertexShader;
	FOpenGLShaderBase* PixelShader;

	UBOOL operator==(const FOpenGLProgramKey& Other) const
	{
		return VertexShader == Other.VertexShader && PixelShader == Other.PixelShader;
	}
	friend DWORD GetTypeHash(const FOpenGLProgramKey& Key)
	{
		return PointerHash(Key.VertexShader,PointerHash(Key.PixelShader));
	}
};

/** A pair of shaders by the hashes of their bytecode. */
struct FOpenGLProgramKeyHash
{
	QWORD VertexShader;
	QWORD PixelShader;

	UBOOL operator==(const FOpenGLProgramKeyHash& Other) const
	{
		return VertexShader == Other.VertexShader && PixelShader == Other.PixelShader;
	}
	friend DWORD GetTypeHash(const FOpenGLProgramKeyHash& Key)
	{
		return GetTypeHash(Key.VertexShader) ^ (GetTypeHash(Key.PixelShader) * 31);
	}
};

/** A framebuffer object for a pair of attachments. */
struct FOpenGLFramebuffer
{
	GLuint	ColorTexture;
	GLenum	ColorTarget;
	GLuint	ColorRenderbuffer;
	GLuint	DepthTexture;
	GLuint	DepthRenderbuffer;
	UBOOL	bDepthHasStencil;
	GLuint	Framebuffer;
};

/** The interface which is implemented by the dynamically bound RHI. */
class FOpenGLDynamicRHI : public FDynamicRHI
{
public:

	friend class FOpenGLViewport;

	/** Initialization constructor; the simple renderer's session at its level (2: OpenGL ES 2, 3: OpenGL ES 3). */
	FOpenGLDynamicRHI(UBOOL bSimpleSession = FALSE,INT SimpleLevel = 3);

	/** Destructor. */
	~FOpenGLDynamicRHI();

	// The RHI methods are defined as virtual functions in URenderHardwareInterface.
	#define DEFINE_RHIMETHOD(Type,Name,ParameterTypesAndNames,ParameterNames,ReturnStatement,NullImplementation) virtual Type Name ParameterTypesAndNames
	#include "RHIMethods.h"
	#undef DEFINE_RHIMETHOD

	// Reference counting API for the different resource types.
	#define IMPLEMENT_DYNAMICRHI_REFCOUNTING_FORTYPE(Type,ParentType) \
		virtual void AddResourceRef(TDynamicRHIResource<RRT_##Type>* ReferenceRHI) \
		{ \
			DYNAMIC_CAST_OPENGLRESOURCE(Type,Reference); \
			Reference->AddRef(); \
		} \
		virtual void RemoveResourceRef(TDynamicRHIResource<RRT_##Type>* ReferenceRHI) \
		{ \
			DYNAMIC_CAST_OPENGLRESOURCE(Type,Reference); \
			Reference->Release(); \
		} \
		virtual DWORD GetRefCount(TDynamicRHIResource<RRT_##Type>* ReferenceRHI) \
		{ \
			DYNAMIC_CAST_OPENGLRESOURCE(Type,Reference); \
			Reference->AddRef(); \
			return Reference->Release(); \
		}
	ENUM_RHI_RESOURCE_TYPES(IMPLEMENT_DYNAMICRHI_REFCOUNTING_FORTYPE);
	#undef IMPLEMENT_DYNAMICRHI_REFCOUNTING_FORTYPE

	/** Makes the context current on the calling thread, or gives it up: it belongs to the thread that renders. */
	void AcquireThreadOwnership();
	void ReleaseThreadOwnership();

	/** Forgets the framebuffer objects that hold a texture or render buffer which is going away. */
	void OnTextureDeleted(GLuint Texture);
	void OnRenderbufferDeleted(GLuint Renderbuffer);

	/** Forgets the programs linked from a shader which is going away. */
	void OnShaderDeleted(FOpenGLShaderBase* Shader);

	/** A shader exists now: the pairs it is known to be drawn in are linked, before anything is drawn with them. */
	void OnShaderCreated(FOpenGLShaderBase* Shader);

	/** Writes the program cache when it has grown. */
	void SaveProgramCache(UBOOL bEvenIfRecent);

	/** Binds a texture to the unit kept for creating and filling textures. */
	void BindScratchTexture(GLenum Target,GLuint Texture);

	/** The framebuffer object for a colour and a depth attachment (either may be NULL). */
	GLuint GetFramebuffer(FOpenGLSurface* Color,FOpenGLSurface* Depth);

	/** Rebinds the framebuffer of the current render targets, after a detour. */
	void RestoreFramebuffer();
	/**
	 * GOpenGLES2: draws a part of a 2D texture (in texture coordinates) over a rectangle of the framebuffer that is
	 * bound, with nothing but the copy enabled, and puts the states it changed back.
	 */
	void DrawCopyQuad(FOpenGLTextureBase* Source,FLOAT U0,FLOAT V0,FLOAT U1,FLOAT V1,INT X,INT Y,INT SizeX,INT SizeY,UBOOL bLinear);

#if UT3_WITH_HDR
	/** HDR output (UT3GLPresent.cpp): settles how the frame leaves, before the first window. */
	void InitHDROutput();
	/**
	 * The encode pass: draws a part of the HDR frame (as DrawCopyQuad draws a texture) to the framebuffer that is
	 * bound for drawing, as the output's colours: paper white at its nits, in that output's encoding.
	 */
	void DrawHDREncodeQuad(FOpenGLTextureBase* Source,FLOAT U0,FLOAT V0,FLOAT U1,FLOAT V1,INT X,INT Y,INT SizeX,INT SizeY,UBOOL bLinear,EHDROutput Output);
	/** Writes the frame's floating point pictures when HDR DUMP asked for them: as it is, and encoded. */
	void DumpHDRFrame(UINT SourceSizeX,UINT SourceSizeY);
	/** Draws the viewport's frame encoded and gives it to the presenter. */
	void PresentHDRFrame(FOpenGLViewport* Viewport,UINT SourceSizeX,UINT SourceSizeY);
#if PLATFORM_WEB
	/**
	 * A page: gives the canvas WebGL's HDR drawing buffer (floating point, values above 1 shown brighter than the
	 * page's white) when it has not got it already.
	 * @return whether the canvas has it
	 */
	UBOOL SetPageHDRDrawingBuffer();
#endif
#if PLATFORM_ANDROID
	/**
	 * Android: the window's dataspace (BT.2020 with PQ, or scRGB) and the light levels it is told, set again when
	 * Android gives the window a new surface or the peak changes; before a frame is shown (rendering thread).
	 */
	void UpdateAndroidHDRWindow(SDL_Window* Window);
	/** The surface (ANativeWindow) and the peak they were last set for. */
	void* HDRAndroidSurface;
	FLOAT HDRAndroidPeak;
	/** Bits of each colour of the window's surface for the HDR output: 10, 16 (half floats), or 8 (-HDRFORCE only). */
	INT HDRAndroidSurfaceBits;
#endif

	/** What shows the frame when OpenGL's own window cannot; NULL: OpenGL's window does. */
	FOpenGLHDRPresenter* HDRPresenter;
	/** The encoded image drawn for the presenter. */
	GLuint HDRImageTexture;
	GLuint HDRImageFramebuffer;
	INT HDRImageSizeX, HDRImageSizeY;

	/** The encode pass's program and its uniforms. */
	GLuint HDRProgram;
	GLint HDRProgramUV;
	GLint HDRProgramValues;
	GLint HDRProgramPattern;
#endif
	/** GOpenGLES2: filtering and addressing of a sampler state set on the texture bound to the active unit. */
	void ApplySamplerToTexture(FOpenGLTextureBase* Texture,const FOpenGLSamplerState* State);

protected:

	/** The number of bytes in each shader register. */
	static const UINT NumBytesPerShaderRegister = sizeof(FLOAT) * 4;
	enum { MAX_VERTEX_CONSTANTS = 256, MAX_PIXEL_CONSTANTS = 224, MAX_STREAMS = 16, MAX_TEXTURE_UNITS = 16 };

	/**
	 * The context, with a hidden window of its own that it is made for (viewports' windows come and go), and the
	 * window it currently draws to: a viewport's once a frame was shown there, else its own.
	 */
	SDL_GLContext Context;
	SDL_Window* DeviceWindow;
	SDL_Window* DrawWindow;

	/** A list of all viewport RHIs that have been created. */
	TArray<FOpenGLViewport*> Viewports;

	/** The viewport which is currently being drawn. */
	TRefCountPtr<FOpenGLViewport> DrawingViewport;

	/** The frame as the game draws it: a texture, shown turned over. */
	TRefCountPtr<FOpenGLSurface> BackBuffer;
	UINT DeviceSizeX;
	UINT DeviceSizeY;

	/**
	 * The vertex array object of everything but draws from vertex streams (and of all draws where there are no
	 * such objects); those draws have one object per declaration and set of buffers, so that a draw binds one
	 * object where it set every attribute's buffer and pointer (calls are what a browser is slow at).
	 */
	GLuint VertexArray;
	TSet<FOpenGLVertexArray*,FOpenGLVertexArrayKeyFuncs> VertexArrays;
	/** The vertex declarations made, by their elements: one asked for again is the same, as in D3D9Drv's cache. */
	TMap<FOpenGLVertexDeclarationKey,TRefCountPtr<FOpenGLVertexDeclaration> > VertexDeclarations;
	/** The object of VertexArrays that is bound (NULL: VertexArray is). */
	FOpenGLVertexArray* CurrentVertexArray;
	/** Changes when an index buffer is deleted: what an object remembers as bound may be another buffer by then. */
	DWORD IndexBufferGeneration;
	void BindIndexBuffer(GLuint Buffer);
	/** Without a polygon mode: whether a draw of triangles is to be drawn as their edges (a wireframe draw). */
	UBOOL DrawsWireLines(UINT PrimitiveType) const;
	/** The edges of a range of an index buffer's triangles (read back once, kept with the buffer). */
	const FOpenGLWireLines* GetWireLines(FOpenGLIndexBuffer* IndexBuffer,UINT PrimitiveType,UINT StartIndex,UINT NumPrimitives);
	/** The edges of a count of triangles that take the vertices in order, with no index buffer. */
	const FOpenGLWireLines* GetWirePattern(UINT PrimitiveType,UINT NumPrimitives);
	TMap<QWORD,FOpenGLWireLines> WirePatterns;
	void DeleteVertexArray(FOpenGLVertexArray* Array);
public:
	void BindDefaultVertexArray();
	void OnVertexBufferDeleted(FOpenGLVertexBuffer* VertexBuffer);
	void OnIndexBufferDeleted();
	void OnVertexDeclarationDeleted(const FOpenGLVertexDeclaration* Declaration);
protected:

	/** The rasterizer state as OpenGL has it (bRasterizerStateKnown), to leave a state that is set again alone. */
	UBOOL bRasterizerStateKnown;
	BYTE RasterizerFillMode, RasterizerCullMode;
	FLOAT RasterizerDepthBias, RasterizerSlopeScaleDepthBias;
	/** Buffers that take the vertices and indices of the "user pointer" draw calls. */
	GLuint UPVertexBuffer;
	GLuint UPIndexBuffer;

	/** Framebuffer objects made so far. */
	TArray<FOpenGLFramebuffer> Framebuffers;
	GLuint CurrentFramebuffer;
	TRefCountPtr<FOpenGLSurface> CurrentRenderTarget;
	TRefCountPtr<FOpenGLSurface> CurrentDepthTarget;

	/** Framebuffer objects for copying from one texture to another. */
	GLuint ScratchReadFramebuffer;
	GLuint ScratchDrawFramebuffer;
	/** GOpenGLES2: the program and the quad of DrawCopyQuad. */
	GLuint CopyProgram;
	GLint CopyProgramUV;
	GLuint CopyVertexBuffer;
	/** A page: the last clear of a depth-stencil, until a draw goes through that depth-stencil (Clear, SetRenderTarget). */
	TRefCountPtr<FOpenGLSurface> UnusedClearDepthTarget;
	GLuint UnusedClearFramebuffer;
	GLbitfield UnusedClearFlags;
	FLOAT UnusedClearDepth;
	DWORD UnusedClearStencil;
	INT UnusedClearX, UnusedClearY, UnusedClearSizeX, UnusedClearSizeY;

	/** Programs linked so far; the generation changes when one is deleted. */
	TMap<FOpenGLProgramKey,FOpenGLProgram*> Programs;
	DWORD ProgramGeneration;
	GLuint CurrentProgram;

	/** For the trace (-gltrace=, GLTRACE): each unit's texture, its size, and whether the last sampler set there had none. */
	GLuint TraceUnitTexture[MAX_TEXTURE_UNITS];
	UINT TraceUnitSizeX[MAX_TEXTURE_UNITS], TraceUnitSizeY[MAX_TEXTURE_UNITS];
	UBOOL bTraceUnitNoTexture[MAX_TEXTURE_UNITS];
	/** For the trace: the indexed draw being prepared. */
	UINT TracePrimitives, TraceIndexBuffer;

	// The program cache (see UT3GLShaders.cpp).
	struct FProgramBinary
	{
		GLenum Format;
		TArray<BYTE> Data;
	};
	/** Shaders that exist, by the hash of their bytecode. */
	TMultiMap<QWORD,FOpenGLShaderBase*> LiveShaders;
	/** Pairs that were drawn with, in this run or an earlier one: pixel shaders of a vertex shader, and the reverse. */
	TMultiMap<QWORD,QWORD> PixelShadersOfVertexShader;
	TMultiMap<QWORD,QWORD> VertexShadersOfPixelShader;
	/** The pairs read from the lists at start (two lists may name the same pair). */
	TSet<FOpenGLProgramKeyHash> KnownPairs;
	/** Linked programs as this driver gave them back, by pair. */
	TMap<FOpenGLProgramKeyHash,FProgramBinary*> ProgramBinaries;
	UBOOL bProgramCacheDirty;
	/** The driver compiles and links on threads of its own and says without waiting whether a program is ready. */
	UBOOL bParallelShaderCompile;
	/**
	 * The pending programs draws want, asked about in turn, one question a frame in all: in a page each question waits
	 * for the browser's GPU process, which may be busy compiling.
	 */
	TArray<FOpenGLPendingLink*> WantedPrograms;
	INT NextWantedProgram;
	UINT WantedProgramsAskedFrame;
	/**
	 * Where the driver cannot say whether a program is ready, finishing one waits for it, and a page's browser makes a
	 * program's pipeline at its first draw: a level's first frame finishes and draws with a few hundred. Two settings
	 * of [ufront.OpenGL] in the engine ini, read at start (ReadProgramSettings), can spread them over frames: a frame
	 * takes at most NewProgramsPerFrame programs its draws have not used before, the rest of those draws waiting for
	 * later frames (bLimitNewPrograms: under NO_NEW_PROGRAMS_LIMIT), and FinishAheadMsPerFrame milliseconds at the
	 * start of each frame finish the programs linked ahead, oldest first (bFinishAhead: over 0; FinishAheadPrograms).
	 */
	INT NewProgramsPerFrame;
	INT FinishAheadMsPerFrame;
	UBOOL bLimitNewPrograms;
	UBOOL bFinishAhead;
	enum { NO_NEW_PROGRAMS_LIMIT = 10000 };
	void ReadProgramSettings();
	TArray<FOpenGLProgram*> AheadPrograms;
	UBOOL bFinishingAhead;
	INT NumProgramsFinishedAhead;
	INT NumNewProgramsThisFrame;
	void FinishAheadPrograms();
	/**
	 * The picture is drawn once: its draws finish their shaders rather than being left out until a later frame
	 * (GRHIDrawingOnce, and an editor's views, which draw only when something changed).
	 */
	static UBOOL IsDrawnOnce()
	{
#if UT3_WITH_UNREALED
		return GRHIDrawingOnce || GIsEditor;
#else
		return GRHIDrawingOnce;
#endif
	}
	/** This frame takes no more new programs: a draw that wants one is left out, and the program not finished. */
	UBOOL NewProgramsHeldBack() const
	{
		return bLimitNewPrograms && !IsDrawnOnce() && !bFinishingAhead && NumNewProgramsThisFrame >= NewProgramsPerFrame;
	}
	/** Draws held back: since when, over how many frames, and whether this frame did (a -UFRONTLOG line). */
	DOUBLE HeldBackSince;
	INT HeldBackFrames;
	UBOOL bHeldBackThisFrame;
	void NoteHeldBack()
	{
		if( HeldBackSince == 0.0 )
		{
			HeldBackSince = appSeconds();
		}
		bHeldBackThisFrame = TRUE;
	}
	/** At the start of a frame: the held-back draws' line, once a frame has held none back. */
	void ReportHeldBackDraws();
	/** Programs of deleted shaders (and a pending one's vertex shader), deleted a few at the start of each frame. */
	struct FDeadProgram
	{
		GLuint Program;
		GLuint VertexObject;
	};
	TArray<FDeadProgram> DeadPrograms;
	void DeleteDeadPrograms();
	/** At the start of a frame's drawing: one question about a wanted program, which is finished there if complete. */
	void FinishWantedPrograms();
	/** Before a question that waits for a program: waits in short questions, where the driver can be asked. */
	void WaitForLink(GLuint Object);
	/** In a page: programs linked ahead since the last frame or since the browser caught up, and how many it may lag. */
	INT AheadLinksBehind;
	INT AheadLinksAllowedBehind;
	DOUBLE AheadBatchStartTime;
	/** The frame after which the present run of links began, when, and how many there had been; whether a context the
	 *  browser ended meanwhile was logged. */
	UINT AheadLoadFrame;
	DOUBLE AheadLoadStartTime;
	INT AheadLoadStartCount;
	UBOOL bContextLossNoted;
	DOUBLE AheadLinkWaitSeconds;
	INT NumAheadLinkWaits;
	/** Before a program is linked ahead: lets the browser's GPU thread catch up when a batch of them is behind (a load). */
	void PaceAheadLinks();
	/**
	 * In a page: a fence behind each of the last frames handed over, oldest first, and how many of them the card may
	 * still be working on when the next frame starts (0: frames are not held back).
	 */
	enum { MAX_FRAME_FENCES = 4 };
	GLsync FrameFences[MAX_FRAME_FENCES];
	INT NumFrameFences;
	INT MaxFramesWaiting;
	DOUBLE FramesHeldSince;
	void AddFrameFence();
	/** In a page: keeps a shared-canvas view's frame and shows every such view's last frame in its place. */
	void ShowPageViews(FOpenGLViewport* Viewport,UINT SourceSizeX,UINT SourceSizeY,INT CanvasSizeX,INT CanvasSizeY);
public:
	/** Whether a new frame should wait for the card (GRHIFramesAreWaiting). */
	UBOOL FramesAreWaiting();
protected:
	/** Pairs compiled at their first draw that the log's summary line has not named yet. */
	TArray<FOpenGLProgramKeyHash> FirstDrawPairsToReport;
	DOUBLE FirstDrawPairsSince;
	void ReportFirstDrawPairs();
	UBOOL bProgramCacheEnabled;
	DOUBLE LastProgramCacheSaveTime;
	DWORD DriverHash;
	// What linking cost in this run.
	INT NumProgramsCompiled;
	INT NumProgramsFromBinaries;
	INT NumProgramsLinkedAhead;
	/** Frames ended (EndDrawingViewport): one program still being linked is asked about in each. Not the game's
	    frame count, which stands still while the game thread waits (a movie plays meanwhile). */
	UINT NumEndedFrames;
	DOUBLE ProgramCompileSeconds;
	DOUBLE ProgramBinarySeconds;
	DOUBLE LongestProgramSeconds;

	// The Direct3D-style device state that OpenGL keeps per program or needs at draw time.
	FLOAT VertexConstants[MAX_VERTEX_CONSTANTS][4];
	FLOAT PixelConstants[MAX_PIXEL_CONSTANTS][4];
	DWORD VertexConstantsSerial;
	DWORD PixelConstantsSerial;
	FLOAT PosFix[4];
	DWORD PosFixSerial;
	FLOAT AlphaTest[4];
	DWORD AlphaTestSerial;

	TRefCountPtr<FOpenGLBoundShaderState> CurrentBoundShaderState;
	struct FStream
	{
		TRefCountPtr<FOpenGLVertexBuffer> VertexBuffer;
		UINT Stride;
		/** the stream holds one entry per instance, not per vertex */
		UBOOL bInstanceData;
		/** how many instances a draw from this stream of vertices makes (1: no instancing) */
		UINT NumInstances;
	};
	FStream Streams[MAX_STREAMS];
	DWORD EnabledAttribMask;
	/** the attributes that advance once per instance, as the vertex array object has them */
	DWORD InstancedAttribMask;
	/** each attribute's current value as last set (its bit in AttribValuesSet) */
	FLOAT AttribValues[GLSL_NUM_ATTRIBS][4];
	DWORD AttribValuesSet;
	/** The attributes of the bound declaration in Mask take the first entry of their stream, as Direct3D 9's stride 0. */
	void SetConstantAttribs(DWORD Mask);
	/** how many instances the draw being prepared makes */
	UINT PendingInstances;

	// Viewport and scissor as set, for Clear.
	INT ViewportX, ViewportY, ViewportSizeX, ViewportSizeY;
	UBOOL bScissorEnabled;
	/** Whether the depth test, blending, culling and the stencil test are on, as the engine's states last set them. */
	UBOOL bDepthTestEnabled, bBlendEnabled, bCullEnabled, bStencilTestEnabled;
	INT ScissorX, ScissorY, ScissorSizeX, ScissorSizeY;
	DWORD ColorWriteMask;
	UBOOL bDepthWriteEnabled;
	DWORD StencilWriteMask;

	/** Largest anisotropy the hardware filters with, and most samples per pixel of a render buffer. */
	FLOAT MaxAnisotropy;
	INT MaxSamples;

	// Information about pending BeginDraw[Indexed]PrimitiveUP calls.
	UBOOL PendingBegunDrawPrimitiveUP;
	TArray<BYTE> PendingDrawPrimitiveUPVertexData;
	UINT PendingNumVertices;
	UINT PendingVertexDataStride;
	TArray<BYTE> PendingDrawPrimitiveUPIndexData;
	UINT PendingPrimitiveType;
	UINT PendingNumPrimitives;
	UINT PendingMinVertexIndex;
	UINT PendingIndexDataStride;
	UINT PendingNumIndices;

	/** Creates the context and everything that needs one. */
	void InitContext();
	/** A viewport's window is going away. */
	void OnWindowClosing(SDL_Window* Window);
	/** Makes the back buffer fit the viewports. */
	void UpdateDeviceFromViewports();
	void SetRasterizerStateInternal(const FRasterizerStateInitializerRHI& State);
	/** The program a draw uses (NULL: the draw is left out this frame). */
	FOpenGLProgram* GetProgram(FOpenGLBoundShaderState* BoundShaderState);
	/** Links (or finds) the program of a bound shader state. */
	void FindProgram(FOpenGLBoundShaderState* BoundShaderState);

public:
	// A driver built on this one that draws some draws with programs of its own (SimpleGLDrv).
	/** TRUE: the program for the draw being prepared is current and fed; FALSE: the bound shaders' program draws it. */
	virtual UBOOL PrepareSubstituteProgram() { return FALSE; }
	/** Called as a frame ends. */
	virtual void EndFrameReport() {}
	/** Finishes one of its programs a draw wanted, which the driver said is complete (FinishWantedPrograms). */
	virtual void FinishSubstituteLink(FOpenGLPendingLink* Link) {}
	/** A shader was created (as a level or a package loads): the driver's own programs drawn with it can be asked for. */
	virtual void OnSubstituteShaderCreated(FOpenGLShaderBase* Shader) {}
protected:
	/** Links (or finds) the program of a pair of shaders. */
	FOpenGLProgram* FindOrLinkProgram(FOpenGLShaderBase* VertexShader,FOpenGLShaderBase* PixelShader,UBOOL bAhead);
	void LoadProgramCache();
	void RememberPair(QWORD VertexHash,QWORD PixelHash);
	/** Everything a draw call needs set: program, uniforms, vertex arrays. */
	UBOOL PrepareDraw(INT BaseVertexIndex,GLuint OverrideVertexBuffer,UINT OverrideStride);
	/** A page: gives the framebuffer just bound the depth-stencil clear its depth-stencil has not drawn since (Clear). */
	void RepeatUnusedClear();
	/** Attaches a level of a texture to one of the scratch framebuffer objects. */
	void AttachToScratch(GLenum FramebufferTarget,FOpenGLTextureBase* Texture,GLenum FaceTarget);
	/** Attaches a render buffer to one of the scratch framebuffer objects. */
	void AttachRenderbufferToScratch(GLenum FramebufferTarget,GLuint Renderbuffer,BYTE Format);
	/** The render buffer to use as depth with a colour target: a multisampled one's single-sample copy where the colour target has one sample. */
	GLuint GetDepthRenderbufferFor(FOpenGLSurface* Color,FOpenGLSurface* Depth);
	/** Samples per pixel a surface created with these flags gets. */
	UINT GetNumSamples(DWORD Flags,BYTE Format);
};

/** Set by a driver that feeds programs of its own by name (SimpleGLDrv), before the first shader is made: shaders keep the names of their constants. */
extern UBOOL GOpenGLKeepConstantNames;
/** The names of a Direct3D shader's constants, from its constant table. */
void OpenGLParseConstantTable(const TArray<BYTE>& Code,TArray<FOpenGLNamedConstant>& OutConstants);

/** Reports OpenGL errors raised since the last check (debug aid; -glcheck). */
extern UBOOL GOpenGLCheckErrors;
/**
 * Debug aid (-gltrace=N): for the first N frames, logs every change of render target with the pixel in the middle
 * of the target that is left, and the frame's draw calls: made, and skipped for want of a program.
 */
extern INT GOpenGLTraceFrames;
extern INT GOpenGLTracePixelX, GOpenGLTracePixelY;
extern INT GOpenGLTraceDraws;
extern INT GOpenGLTraceSkippedDraws;

// At exit the engine's global render resources are released after the log is gone: nothing is said then.
#define OPENGL_TRACING	(GOpenGLTraceFrames > 0 && GLog != NULL)
#define OPENGL_CHECKING	(GOpenGLCheckErrors && GLog != NULL)
void OpenGLCheckError(const TCHAR* Where);

#endif
