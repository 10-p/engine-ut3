/*=============================================================================
	SimpleGLDrv.cpp: the simple OpenGL renderer (-SIMPLEGLRENDERER).

	The base pass of a static mesh or a BSP surface whose material fits is drawn with Epic's hand-built mobile
	shader pair (Engine/Shaders/Mobile/DefaultVertexShader.msf and DefaultPixelShader.msf, the OpenGL ES 2 path of
	the later engine) instead of the material's own translated shaders: one small program per set of features in
	place of a program per material. The engine goes on as before: it binds the material's shaders and fills their
	registers and samplers. This file takes what the mobile program needs from there, by the names of the
	Direct3D constant tables, which are the names the mobile shader's uniforms have.

	What a material is to the mobile shader (its base texture, its mask, how alpha is made) comes from the
	engine (SimpleMaterial.h). Everything this renderer does not cover is drawn as UT3GLDrv draws it.
=============================================================================*/

#include "Engine.h"
#include "SimpleGLDrv.h"
#include "SimpleMaterial.h"

/** The simple renderer that exists. */
static FSimpleGLDynamicRHI* GSimpleGLRHI = NULL;

/** The sky light of a surface with no light in its base pass: none, as the full renderer's base pass draws it. */
static const FLOAT GSimpleNoSkyLight[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

FDynamicRHI* SimpleGLCreateRHI()
{
	return new FSimpleGLDynamicRHI();
}

/*-----------------------------------------------------------------------------
	What the engine says about the draws that follow.
-----------------------------------------------------------------------------*/

static void OpenGLSimpleMaterialHook(const FSimpleMaterialInfo* Info,DWORD PassFlags,FPixelShaderRHIParamRef PixelShaderRHI)
{
	if( GSimpleGLRHI )
	{
		DYNAMIC_CAST_OPENGLRESOURCE(PixelShader,PixelShader);
		GSimpleGLRHI->SimpleMaterial = Info;
		GSimpleGLRHI->SimplePassFlags = PassFlags;
		GSimpleGLRHI->SimplePixelShader = PixelShader;
		GSimpleGLRHI->bBaseLightHeard = FALSE;
	}
}

static void OpenGLSimpleLightHook(UBOOL bLightEnvironment,const FVector& Direction,const FLinearColor& Color)
{
	if( GSimpleGLRHI )
	{
		GSimpleGLRHI->bBaseLightHeard = TRUE;
		GSimpleGLRHI->bBaseLightEnvironment = bLightEnvironment;
		GSimpleGLRHI->BaseLightDirection[0] = Direction.X;
		GSimpleGLRHI->BaseLightDirection[1] = Direction.Y;
		GSimpleGLRHI->BaseLightDirection[2] = Direction.Z;
		GSimpleGLRHI->BaseLightDirection[3] = 1.0f;
		GSimpleGLRHI->BaseLightColor[0] = Color.R;
		GSimpleGLRHI->BaseLightColor[1] = Color.G;
		GSimpleGLRHI->BaseLightColor[2] = Color.B;
		GSimpleGLRHI->BaseLightColor[3] = 0.0f;
	}
}

/**
 * The feature level a run asks for: -SIMPLEGLES2 or -SIMPLEGLES3, else [SimpleGLDrv.SimpleGLDynamicRHI] GLESVersion
 * (2 or 3; 3 when absent). GLES3 falls back to GLES2 where the driver has no OpenGL ES 3.0 context.
 */
static INT SimpleRequestedLevel()
{
	if( ParseParam(appCmdLine(),TEXT("SIMPLEGLES2")) )
	{
		return 2;
	}
	if( ParseParam(appCmdLine(),TEXT("SIMPLEGLES3")) )
	{
		return 3;
	}
	INT Version = 3;
	GConfig->GetInt(TEXT("SimpleGLDrv.SimpleGLDynamicRHI"),TEXT("GLESVersion"),Version,GEngineIni);
	return Version == 2 ? 2 : 3;
}

// The renderer's session is OpenGL ES's, where it draws everything with programs of its own: OpenGL ES 2.0 at the
// GLES2 level, 3.0 at GLES3, WebGL 2 in a page at either. -SIMPLEGLTRANSLATED gives it the session of the renderer it
// is built on instead: there the translated shaders draw what the mobile shaders do not cover.
FSimpleGLDynamicRHI::FSimpleGLDynamicRHI()
:	FOpenGLDynamicRHI( !ParseParam(appCmdLine(),TEXT("SIMPLEGLTRANSLATED")), SimpleRequestedLevel() )
{
	GSimpleGLRHI = this;
	GOpenGLKeepConstantNames = TRUE;
	SimpleMaterial = NULL;
	SimplePassFlags = 0;
	SimplePixelShader = NULL;
	bBaseLightHeard = bBaseLightEnvironment = FALSE;
	appMemzero(BaseLightDirection,sizeof(BaseLightDirection));
	appMemzero(BaseLightColor,sizeof(BaseLightColor));
	bMobileSourcesLoaded = bMobileSourcesMissing = FALSE;
	WhiteTexture = 0;
	appMemzero(HeightFog,sizeof(HeightFog));
	HeightFogFrame = 0;
	bHeightFogOn = FALSE;
	bGradeOn = FALSE;
	bModulating = FALSE;
	bSimpleDrawPending = FALSE;
	bSimpleProgramListLoaded = bSimpleProgramListDirty = bBuildingAhead = FALSE;
	SimpleProgramListSaveTime = AheadSecondsSinceFrame = 0.0;
	NumAheadSinceFrame = 0;
	PostGradeTexture = 0;
	bPostGradePending = bPostGradeTaken = FALSE;
	GradeSerial = 0;
	appMemzero(Grade,sizeof(Grade));
	appMemzero(GradeNoted,sizeof(GradeNoted));
	BindingsGeneration = 0;
	NumSimpleDraws = NumSimplePrograms = NumOtherDraws = NumNamedDraws = 0;
	bSimpleCensus = ParseParam(appCmdLine(),TEXT("simplecensus"));
	appMemzero(NumDrawsByReason,sizeof(NumDrawsByReason));
	GRHISimpleMaterialHook = OpenGLSimpleMaterialHook;
	GRHINoLightPasses = GOpenGLSimpleSession;
	GRHISimpleLightHook = GOpenGLSimpleSession ? OpenGLSimpleLightHook : NULL;
	debugf(NAME_Init,GOpenGLSimpleSession
		? TEXT("SimpleGL renderer: an OpenGL ES session of its own; meshes are drawn with the engine's simple shaders (Engine/Shaders/Mobile), the rest with programs written for it")
		: TEXT("SimpleGL renderer: base passes of meshes are drawn with the engine's simple shaders (Engine/Shaders/Mobile)"));
}

/*-----------------------------------------------------------------------------
	The mobile shader's source for a set of features.
-----------------------------------------------------------------------------*/

enum ESimpleFeatures
{
	SF_LightMap			= 0x01,		// one light map texture, scaled
	SF_SkyLight			= 0x02,		// the hemisphere light of the base pass, per vertex
	SF_AlphaKill		= 0x04,		// a masked material
	SF_AlphaFromMask	= 0x08,		// its alpha from the mask texture's red, else from the base texture's alpha
	SF_TexTransform		= 0x10,		// the base texture's coordinates tiled
	SF_VertexLightMap	= 0x20,		// a light map in a vertex stream, scaled
	SF_Emissive			= 0x40,		// an emissive texture, added
	SF_Skinned			= 0x80,		// a skeletal mesh: four bones a vertex
	SF_UniformColor		= 0x100,	// a colour that is no texture's: a white base texture times a uniform colour
	SF_HeightFog		= 0x200,	// the level's height fog, per pixel from the fog pass's parameters
	SF_Decal			= 0x400,	// a decal on a static mesh or BSP: its coordinates from its projection
	// What a material's colour and alpha are beyond one texture (FSimpleMaterialReads): lines put into the pixel
	// shader where it reads them, only in the programs with these features.
	SF_BaseSelect		= 0x800,	// the base texture's colour as one of its channels, or one minus either
	SF_Blend			= 0x1000,	// the colour mixed with a second term's by a constant factor, each with its tint
	SF_BlendByTexture	= 0x2000,	// by a channel of a texture
	SF_BlendByVertex	= 0x4000,	// by a channel of the vertex colour (programs written by hand)
	SF_AlphaSelect		= 0x8000,	// alpha a channel of a texture, or one minus it, times a constant
	SF_AlphaConstant	= 0x10000,	// alpha a constant
	SF_VertexColor		= 0x20000,	// times the vertex colour
	SF_EmissiveConstant	= 0x40000,	// emissive a constant colour; with SF_Emissive, times a channel of the emissive texture
	SF_EmissiveChannel	= 0x80000,	// two bits: that channel
	SF_AlphaPremultiply	= 0x200000,	// the colour times alpha (an additive material's)
	SF_AlphaSecondUV	= 0x400000,	// with SF_AlphaFromMask: the mask texture on the second texture coordinates
	SF_EmissiveMask		= 0x800000,	// emissive times a channel of a texture
	SF_SecondOnUV1		= 0x1000000,	// with SF_Blend: the second term on the second texture coordinates
	SF_FactorOnUV1		= 0x2000000,	// with SF_BlendByTexture: the factor on the second texture coordinates
	SF_EnvironmentCube	= 0x4000000,	// the colour a cube map in the reflection: Epic's environment map, a cube read in tangent space
	SF_DirectionalLightMap = 0x8000000,	// with SF_LightMap: the light map's three directional textures, weighed as at the flat normal
	SF_EnvironmentLight	= 0x10000000,	// with SF_SkyLight: a light environment's representative light, per vertex (Epic's dynamic directional light)
	SF_AlphaShift		= 0x20000000,	// the alpha's read moved by an offset a live value gives (a reveal), from a uniform
};
enum { SF_EmissiveChannelShift = 19 };

/** A program's key on the lists of programs players met: a mobile program's features, or a hand-written one's source and variant (NamedPrograms' key) with this bit. */
#define SIMPLE_NAMED_KEY 0x80000000u
/** Bumped when what a key stands for changes, so that the lists players kept are dropped. */
#define SIMPLE_PROGRAM_LIST_VERSION 1

struct FMobileDefine
{
	const ANSICHAR* Name;
	const ANSICHAR* Value;
};
static const FMobileDefine GMobileDefines[] =
{
#define MOBILE_DEFINE(Name,Value) { #Name, Value },
#include "MobileDefines.inl"
#undef MOBILE_DEFINE
};

static const ANSICHAR* MobileDefineDefault(const ANSICHAR* Name)
{
	for( INT Index=0; Index<ARRAY_COUNT(GMobileDefines); Index++ )
	{
		if( !strcmp(GMobileDefines[Index].Name,Name) )
		{
			return GMobileDefines[Index].Value;
		}
	}
	return "0";
}

static void AppendText(TArray<ANSICHAR>& Text,const ANSICHAR* More)
{
	const INT Length = strlen(More);
	const INT At = Text.Add(Length);
	appMemcpy(&Text(At),More,Length);
}

static UBOOL LoadMobileSource(const TCHAR* Name,TArray<ANSICHAR>& Out)
{
	FString Text;
	if( !appLoadFileToString(Text,*(appEngineDir() + TEXT("Shaders") PATH_SEPARATOR TEXT("Mobile") PATH_SEPARATOR + Name)) )
	{
		return FALSE;
	}
	Out.Empty(Text.Len() + 1);
	for( INT Index=0; Index<Text.Len(); Index++ )
	{
		const TCHAR Char = Text[Index];
		if( Char != '\r' )
		{
			Out.AddItem(Char < 128 ? (ANSICHAR)Char : '?');
		}
	}
	Out.AddItem(0);
	return TRUE;
}

/** Every From in a NUL-terminated text, replaced by To. */
static void ReplaceInText(TArray<ANSICHAR>& Text,const ANSICHAR* From,const ANSICHAR* To)
{
	const INT FromLength = (INT)strlen(From), ToLength = (INT)strlen(To);
	for( ANSICHAR* At = strstr(&Text(0),From); At; At = strstr(&Text(0) + (At - &Text(0)) + ToLength,From) )
	{
		const INT Index = At - &Text(0);
		if( ToLength > FromLength )
		{
			Text.Insert(Index,ToLength - FromLength);
		}
		else if( ToLength < FromLength )
		{
			Text.Remove(Index,FromLength - ToLength);
		}
		appMemcpy(&Text(Index),To,ToLength);
		At = &Text(Index);
	}
}

/** The attributes of the mobile vertex shader that are fed, by location (GLSL_ATTRIB_*). */
static const ANSICHAR* GMobileAttributeNames[GLSL_NUM_ATTRIBS] =
{
	"Position", "BlendWeight", "BlendIndices", "TangentZ", "LightMapCoordinate", "VertexColor", "TangentX", NULL,
	"TexCoords0", "TexCoords1", "TexCoords2", "TexCoords3", NULL, "LightMapA", NULL, NULL
};

/** The attributes of the programs written for this renderer, by location. */
static const ANSICHAR* GNamedAttributeNames[GLSL_NUM_ATTRIBS] =
{
	"in_Position", "in_BlendWeight", "in_BlendIndices", "in_Normal", "in_Color0", "in_Color1", "in_Tangent", "in_Binormal",
	"in_TexCoord0", "in_TexCoord1", "in_TexCoord2", "in_TexCoord3", "in_TexCoord4", "in_TexCoord5", "in_TexCoord6", "in_TexCoord7"
};

/** Binds the attributes of Names to their locations, under the names AppendReadingIntegers declares them by. */
static void BindRawAttributes(GLuint Program,const ANSICHAR* const* Names)
{
	for( INT Location=0; Location<GLSL_NUM_ATTRIBS; Location++ )
	{
		if( Names[Location] )
		{
			ANSICHAR Raw[64];
			appSprintfANSI(Raw,"ut3raw_%s",Names[Location]);
			GL.BindAttribLocation(Program,Location,Raw);
		}
	}
}

/**
 * Text, with each of Names that a line declares ("attribute <type> <name>;", or Epic's "ATTRIBUTE(<type>, <name>,
 * <semantic>);") declared as ut3raw_<name> and read from then on through ut3_ints (D3D9ToGLSL_AttribText).
 */
static void AppendReadingIntegers(TArray<ANSICHAR>& Out,const ANSICHAR* Text,const ANSICHAR* const* Names)
{
	for( const ANSICHAR* Line = Text; *Line; )
	{
		const ANSICHAR* LineEnd = strchr(Line,'\n');
		LineEnd = LineEnd ? LineEnd + 1 : Line + strlen(Line);
		const ANSICHAR* Start = Line;
		while( *Start == ' ' || *Start == '\t' )
		{
			Start++;
		}
		const ANSICHAR* Name = NULL;
		if( !strncmp(Start,"attribute ",10) )
		{
			Name = strchr(Start + 10,' ');
		}
		else if( !strncmp(Start,"ATTRIBUTE(",10) )
		{
			Name = strchr(Start,',');
		}
		INT NameLength = 0;
		INT Location = -1;
		if( Name && Name < LineEnd )
		{
			Name++;
			while( *Name == ' ' )
			{
				Name++;
			}
			while( appIsAlnum(Name[NameLength]) || Name[NameLength] == '_' )
			{
				NameLength++;
			}
			for( INT Index=0; Index<GLSL_NUM_ATTRIBS; Index++ )
			{
				if( Names[Index] && (INT)strlen(Names[Index]) == NameLength && !strncmp(Names[Index],Name,NameLength) )
				{
					Location = Index;
				}
			}
		}
		if( Location < 0 )
		{
			const INT At = Out.Add(LineEnd - Line);
			appMemcpy(&Out(At),Line,LineEnd - Line);
			Line = LineEnd;
			continue;
		}
		ANSICHAR Bit[32];
		D3D9ToGLSL_AttribBit(Location,Bit,sizeof(Bit));
		ANSICHAR Define[160];
		appSprintfANSI(Define,"%s#define %s ut3_ints(ut3raw_%s, %s)\n",LineEnd[-1] == '\n' ? "" : "\n",Names[Location],Names[Location],(const ANSICHAR*)Bit);
		INT At = Out.Add(Name - Line);
		appMemcpy(&Out(At),Line,Name - Line);
		AppendText(Out,"ut3raw_");
		At = Out.Add(LineEnd - Name);
		appMemcpy(&Out(At),Name,LineEnd - Name);
		AppendText(Out,Define);
		Line = LineEnd;
	}
}

/** The #define block Epic's generator writes, with the features' defines on. */
static void AppendMobileDefines(TArray<ANSICHAR>& Text,DWORD Features)
{
	for( INT Index=0; Index<ARRAY_COUNT(GMobileDefines); Index++ )
	{
		const ANSICHAR* Name = GMobileDefines[Index].Name;
		const ANSICHAR* Value = GMobileDefines[Index].Value;
		if( !strcmp(Name,"USE_LIGHTMAP") )					{ Value = (Features & SF_LightMap) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_DYNAMIC_SKY_LIGHT") )	{ Value = (Features & SF_SkyLight) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_DYNAMIC_DIRECTIONAL_LIGHT") )	{ Value = (Features & SF_EnvironmentLight) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_ALPHAKILL") )			{ Value = (Features & SF_AlphaKill) ? "1" : "0"; }
		// (the colour's reads on the second coordinates take the mask texture's, which only a mask alpha has)
		else if( !strcmp(Name,"ALPHA_VALUE_SOURCE") )		{ Value = (Features & (SF_AlphaFromMask | SF_SecondOnUV1 | SF_FactorOnUV1)) ? MobileDefineDefault("ALPHA_VALUE_SOURCE_MASK_RED") : MobileDefineDefault("ALPHA_VALUE_SOURCE_DIFFUSE_ALPHA"); }
		else if( !strcmp(Name,"MASK_TEXTURE_TEXCOORDS_SOURCE") && (Features & (SF_AlphaSecondUV | SF_SecondOnUV1 | SF_FactorOnUV1)) )	{ Value = MobileDefineDefault("TEXCOORD_SOURCE_TEXCOORDS1"); }
		else if( !strcmp(Name,"USE_BASE_TEX_COORD_XFORM") )	{ Value = (Features & SF_TexTransform) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_VERTEX_LIGHTMAP") )		{ Value = (Features & SF_VertexLightMap) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_EMISSIVE") )				{ Value = (Features & (SF_Emissive | SF_EmissiveConstant)) ? "1" : "0"; }
		else if( !strcmp(Name,"EMISSIVE_COLOR_SOURCE") && (Features & SF_EmissiveConstant) )	{ Value = MobileDefineDefault("EMISSIVE_COLOR_SOURCE_CONSTANT"); }
		else if( !strcmp(Name,"EMISSIVE_MASK_SOURCE") && (Features & SF_EmissiveConstant) && (Features & SF_Emissive) )
		{
			static const ANSICHAR* Channels[4] = { "EMISSIVE_MASK_SOURCE_EMISSIVE_TEXTURE_RED", "EMISSIVE_MASK_SOURCE_EMISSIVE_TEXTURE_GREEN", "EMISSIVE_MASK_SOURCE_EMISSIVE_TEXTURE_BLUE", "EMISSIVE_MASK_SOURCE_EMISSIVE_TEXTURE_ALPHA" };
			Value = MobileDefineDefault(Channels[(Features >> SF_EmissiveChannelShift) & 3]);
		}
		else if( !strcmp(Name,"USE_VERTEX_COLOR_MULTIPLY") )	{ Value = (Features & SF_VertexColor) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_GPU_SKINNING") )			{ Value = (Features & SF_Skinned) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_UNIFORM_COLOR_MULTIPLY") )	{ Value = (Features & SF_UniformColor) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_HEIGHT_FOG") )			{ Value = (Features & SF_HeightFog) ? "1" : "0"; }
		else if( !strcmp(Name,"IS_DECAL") )					{ Value = (Features & SF_Decal) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_ENVIRONMENT_MAPPING") )	{ Value = (Features & SF_EnvironmentCube) ? "1" : "0"; }
		else if( !strcmp(Name,"ENVIRONMENT_BLEND_MODE") && (Features & SF_EnvironmentCube) )	{ Value = MobileDefineDefault("ENVIRONMENT_BLEND_LERP"); }
		AppendText(Text,"#define ");
		AppendText(Text,Name);
		AppendText(Text," ");
		AppendText(Text,Value);
		AppendText(Text,"\n");
	}
}

/*-----------------------------------------------------------------------------
	Compiling and linking: asked for without asking how it went, which waits for the driver (in a page, for the
	browser's GPU process, behind everything it has still to do). Where the driver compiles on threads of its own
	(KHR_parallel_shader_compile), a draw that wants a program not yet ready is left out, and a frame's start asks
	whether it is complete and finishes it (FOpenGLDynamicRHI::FinishWantedPrograms, one question a frame in all).
-----------------------------------------------------------------------------*/

GLuint FSimpleGLDynamicRHI::StartSimpleShader(GLenum Kind,const TArray<ANSICHAR>& Text)
{
	const GLuint Object = GL.CreateShader(Kind);
	const GLchar* Source = &Text(0);
	GL.ShaderSource(Object,1,&Source,NULL);
	GL.CompileShader(Object);
	return Object;
}

void FSimpleGLDynamicRHI::StartSimpleLink(FSimpleLink* Link,GLuint VertexObject,GLuint PixelObject,const ANSICHAR* const* Names)
{
	const GLuint Object = GL.CreateProgram();
	GL.AttachShader(Object,VertexObject);
	GL.AttachShader(Object,PixelObject);
	BindRawAttributes(Object,Names);
	GL.LinkProgram(Object);
	Link->PendingProgram = Object;
	Link->PendingVertexObject = VertexObject;
	Link->PendingPixelObject = PixelObject;
}

INT FSimpleGLDynamicRHI::EndSimpleLink(FSimpleLink* Link,ANSICHAR* Log,INT LogSize)
{
	const GLuint Object = Link->PendingProgram;
	GLint bLinked = 0;
	GL.GetProgramiv(Object,GL_LINK_STATUS,&bLinked);
	INT Result = SLR_Linked;
	Log[0] = 0;
	if( bLinked )
	{
		Link->Program = Object;
	}
	else
	{
		// (a stage that did not compile, else the link's own complaint)
		GLint bVertex = 0, bPixel = 0;
		GL.GetShaderiv(Link->PendingVertexObject,GL_COMPILE_STATUS,&bVertex);
		GL.GetShaderiv(Link->PendingPixelObject,GL_COMPILE_STATUS,&bPixel);
		if( !bVertex || !bPixel )
		{
			Result = !bVertex ? SLR_VertexFailed : SLR_PixelFailed;
			GL.GetShaderInfoLog(!bVertex ? Link->PendingVertexObject : Link->PendingPixelObject,LogSize,NULL,Log);
		}
		else
		{
			Result = SLR_LinkFailed;
			GL.GetProgramInfoLog(Object,LogSize,NULL,Log);
		}
		GL.DeleteProgram(Object);
		Link->bFailed = TRUE;
	}
	// (the program keeps what it was linked from)
	GL.DeleteShader(Link->PendingVertexObject);
	GL.DeleteShader(Link->PendingPixelObject);
	Link->PendingProgram = Link->PendingVertexObject = Link->PendingPixelObject = 0;
	Link->bPendingComplete = FALSE;
	if( Link->bPendingWanted )
	{
		WantedPrograms.RemoveItem(Link);
		Link->bPendingWanted = FALSE;
	}
	return Result;
}

void FSimpleGLDynamicRHI::WantSimpleLink(FSimpleLink* Link)
{
	if( bParallelShaderCompile && Link->PendingProgram && !Link->bPendingWanted )
	{
		Link->bPendingWanted = TRUE;
		Link->PendingWantedTime = appSeconds();
		WantedPrograms.AddItem(Link);
	}
}

UBOOL FSimpleGLDynamicRHI::SimpleLinkReady(FSimpleLink* Link)
{
	if( !Link->PendingProgram )
	{
		return Link->Program != 0;
	}
	if( bParallelShaderCompile && !GRHIDrawingOnce )
	{
		WantSimpleLink(Link);
		bSimpleDrawPending = TRUE;
		return FALSE;
	}
	// (the driver cannot tell without waiting, or the picture is drawn once: finished now)
	WaitForLink(Link->PendingProgram);
	FinishSubstituteLink(Link);
	return Link->Program != 0;
}

void FSimpleGLDynamicRHI::FinishSubstituteLink(FOpenGLPendingLink* Link)
{
	if( Link->SubstituteKind == SLK_Mobile )
	{
		FinishSimpleProgram(static_cast<FOpenGLSimpleProgram*>(Link));
	}
	else if( Link->SubstituteKind == SLK_Named )
	{
		FinishNamedProgram(static_cast<FSimpleNamedProgram*>(Link));
	}
}

/**
 * The lines a colour and alpha beyond one texture need (SF_BaseSelect to SF_AlphaConstant), put in where the mobile
 * pixel shader reads its base texture and alpha. Without those features the text does not change.
 */
static void AppendSimpleMaterialLines(TArray<ANSICHAR>& Prefix,TArray<ANSICHAR>& Body,DWORD Features)
{
	if( Features & SF_BaseSelect )
	{
		AppendText(Prefix,"\nuniform lowp vec4 SimpleBaseSelect;\nuniform lowp vec2 SimpleBaseMode;\n");
	}
	if( Features & SF_Blend )
	{
		AppendText(Prefix,"\nuniform sampler2D SimpleTextureSecond;\nuniform lowp vec4 SimpleSecondSelect;\nuniform lowp vec2 SimpleSecondMode;\nuniform highp vec2 SimpleSecondTiling;\n"
			"uniform mediump vec3 SimpleBaseTint;\nuniform mediump vec3 SimpleSecondTint;\nuniform mediump float SimpleFactorBias;\n");
	}
	if( Features & SF_BlendByTexture )
	{
		AppendText(Prefix,"uniform sampler2D SimpleTextureFactor;\nuniform mediump vec4 SimpleFactorSelect;\nuniform highp vec2 SimpleFactorTiling;\n");
	}
	if( Features & (SF_AlphaSelect | SF_AlphaConstant) )
	{
		AppendText(Prefix,"\nuniform mediump float SimpleAlphaBias;\n");
	}
	if( Features & SF_AlphaSelect )
	{
		// (on the second coordinates the mask texture's read is the alpha texture's)
		AppendText(Prefix,(Features & SF_AlphaSecondUV) ? "uniform mediump vec4 SimpleAlphaSelect;\n"
			: "uniform sampler2D SimpleTextureAlpha;\nuniform mediump vec4 SimpleAlphaSelect;\nuniform highp vec2 SimpleAlphaTiling;\n");
	}
	if( Features & SF_AlphaShift )
	{
		AppendText(Prefix,"\nuniform highp vec2 SimpleAlphaShift;\n");
	}
	if( Features & SF_EmissiveMask )
	{
		AppendText(Prefix,"\nuniform sampler2D SimpleTextureEmissiveMask;\nuniform mediump vec4 SimpleEmissiveMaskSelect;\nuniform mediump float SimpleEmissiveMaskBias;\nuniform highp vec2 SimpleEmissiveMaskTiling;\n");
	}
	static const ANSICHAR BaseRead[] = "lowp vec4 BaseColor = texture2DBias( TextureBase, BaseTextureCoord, DEFAULT_LOD_BIAS );";
	TArray<ANSICHAR> Colour;
	AppendText(Colour,BaseRead);
	if( Features & SF_BaseSelect )
	{
		AppendText(Colour,"\n\t\tBaseColor.rgb = BaseColor.rgb * SimpleBaseMode.x + vec3(dot(BaseColor, SimpleBaseSelect) + SimpleBaseMode.y);");
	}
	if( Features & SF_Blend )
	{
		AppendText(Colour,(Features & SF_SecondOnUV1) ? "\n\t\tlowp vec4 SimpleSecond = texture2D( SimpleTextureSecond, UVMask * SimpleSecondTiling );"
			: "\n\t\tlowp vec4 SimpleSecond = texture2D( SimpleTextureSecond, FinalBaseUV * SimpleSecondTiling );");
		AppendText(Colour,"\n\t\tSimpleSecond.rgb = SimpleSecond.rgb * SimpleSecondMode.x + vec3(dot(SimpleSecond, SimpleSecondSelect) + SimpleSecondMode.y);");
		AppendText(Colour,!(Features & SF_BlendByTexture) ? "\n\t\tmediump float SimpleFactor = SimpleFactorBias;"
			: (Features & SF_FactorOnUV1) ? "\n\t\tmediump float SimpleFactor = clamp(dot(texture2D( SimpleTextureFactor, UVMask * SimpleFactorTiling ), SimpleFactorSelect) + SimpleFactorBias, 0.0, 1.0);"
			: "\n\t\tmediump float SimpleFactor = clamp(dot(texture2D( SimpleTextureFactor, FinalBaseUV * SimpleFactorTiling ), SimpleFactorSelect) + SimpleFactorBias, 0.0, 1.0);");
		AppendText(Colour,"\n\t\tBaseColor.rgb = mix(BaseColor.rgb * SimpleBaseTint, SimpleSecond.rgb * SimpleSecondTint, SimpleFactor);");
	}
	if( Colour.Num() > (INT)strlen(BaseRead) )
	{
		Colour.AddItem(0);
		ReplaceInText(Body,BaseRead,&Colour(0));
	}
	if( Features & SF_AlphaPremultiply )
	{
		ReplaceInText(Body,"gl_FragColor = AlphaBlend(PolyColor);","PolyColor.rgb *= PolyColor.a;\n\t\tgl_FragColor = AlphaBlend(PolyColor);");
	}
	if( Features & SF_AlphaConstant )
	{
		ReplaceInText(Body,"ALPHAKILL( AlphaVal )","AlphaVal = SimpleAlphaBias;\n\t\t\tALPHAKILL( AlphaVal )");
	}
	else if( (Features & SF_AlphaSelect) && (Features & SF_AlphaSecondUV) )
	{
		ReplaceInText(Body,"ALPHAKILL( AlphaVal )","AlphaVal = dot(MaskTextureColor, SimpleAlphaSelect) + SimpleAlphaBias;\n\t\t\tALPHAKILL( AlphaVal )");
	}
	else if( Features & SF_AlphaSelect )
	{
		ReplaceInText(Body,"ALPHAKILL( AlphaVal )",(Features & SF_AlphaShift)
			? "AlphaVal = dot(texture2D( SimpleTextureAlpha, FinalBaseUV * SimpleAlphaTiling + SimpleAlphaShift ), SimpleAlphaSelect) + SimpleAlphaBias;\n\t\t\tALPHAKILL( AlphaVal )"
			: "AlphaVal = dot(texture2D( SimpleTextureAlpha, FinalBaseUV * SimpleAlphaTiling ), SimpleAlphaSelect) + SimpleAlphaBias;\n\t\t\tALPHAKILL( AlphaVal )");
	}
	if( (Features & SF_AlphaShift) && (Features & SF_AlphaFromMask) )
	{
		// (the mask texture's read is the alpha's)
		ReplaceInText(Body,"texture2D( TextureMask, UVMask )","texture2D( TextureMask, UVMask + SimpleAlphaShift )");
	}
	else if( (Features & (SF_SecondOnUV1 | SF_FactorOnUV1)) && !(Features & SF_AlphaFromMask) )
	{
		// (the mask texture is the colour's coordinates only: the alpha stays the base texture's)
		ReplaceInText(Body,"ALPHAKILL( AlphaVal )","AlphaVal = BaseColor.a;\n\t\t\tALPHAKILL( AlphaVal )");
	}
	if( Features & SF_EmissiveMask )
	{
		ReplaceInText(Body,"PolyColor.rgb += Emissive;","Emissive *= dot(texture2D( SimpleTextureEmissiveMask, FinalBaseUV * SimpleEmissiveMaskTiling ), SimpleEmissiveMaskSelect) + SimpleEmissiveMaskBias;\n\t\t\tPolyColor.rgb += Emissive;");
	}
}

FOpenGLSimpleProgram* FSimpleGLDynamicRHI::FindOrBuildSimpleProgram(DWORD Features)
{
	FOpenGLSimpleProgram* Program = SimplePrograms.FindRef(Features);
	if( Program )
	{
		return Program;
	}
	const DOUBLE StartTime = appSeconds();
	Program = new FOpenGLSimpleProgram;
	appMemzero(Program,sizeof(FOpenGLSimpleProgram));
	Program->SubstituteKind = SLK_Mobile;
	Program->Features = Features;
	SimplePrograms.Set(Features,Program);

	if( !bMobileSourcesLoaded && !bMobileSourcesMissing )
	{
		bMobileSourcesLoaded = LoadMobileSource(TEXT("Prefix_Common.msf"),MobileCommon)
			&& LoadMobileSource(TEXT("Prefix_VertexShader.msf"),MobileVertexPrefix)
			&& LoadMobileSource(TEXT("Prefix_PixelShader.msf"),MobilePixelPrefix)
			&& LoadMobileSource(TEXT("DefaultVertexShader.msf"),MobileVertexBody)
			&& LoadMobileSource(TEXT("DefaultPixelShader.msf"),MobilePixelBody);
		bMobileSourcesMissing = !bMobileSourcesLoaded;
		if( bMobileSourcesMissing )
		{
			debugf(NAME_Warning,TEXT("Simple shader tier: Engine/Shaders/Mobile is not there; everything is drawn by the translated shaders"));
		}
		else
		{
			// The vertex shader's main is called from one that ends as the translated vertex shaders end.
			ANSICHAR* Main = strstr(&MobileVertexBody(0),"void main()");
			if( Main )
			{
				// "void main()" -> "void Main()": the same length
				Main[5] = 'M';
			}
			// The vertex light map's colour is read through a macro of ours (same length: "LightMapA.zyx" -> "LIGHTMAPA_RGB").
			for( ANSICHAR* Use = strstr(&MobileVertexBody(0),"LightMapA.zyx"); Use; Use = strstr(Use,"LightMapA.zyx") )
			{
				appMemcpy(Use,"LIGHTMAPA_RGB",13);
			}
			// The streams' integers are read as the engine's own shaders read them.
			TArray<ANSICHAR> Reading;
			AppendReadingIntegers(Reading,&MobileVertexBody(0),GMobileAttributeNames);
			Reading.AddItem(0);
			MobileVertexBody = Reading;
			// The mobile height fog takes positions and heights from the camera; this engine's world positions are
			// the world's, so the fog is given the camera's (the fog's heights are made relative when they are set).
			// It works in the default precision, and a world position or a distance past 256 units does not fit a
			// 16-bit float, which is what mediump is on most phones' graphics: the position it is given and the
			// distances it works out are made highp.
			static const ANSICHAR* PixelEdits[][2] =
			{
				{ "CalculateHeightFog(VarWorldPosition)", "CalculateHeightFog(VarWorldPosition - FogCameraPosition)" },
				{ "IN_VARYING_MEDIUM( vec3, VarWorldPosition", "IN_VARYING_HIGH( vec3, VarWorldPosition" },
				{ "vec4 LinePlaneIntersection(vec3 RelativeB,vec4 RelativeZ)", "highp vec4 LinePlaneIntersection(highp vec3 RelativeB,highp vec4 RelativeZ)" },
				{ "mediump vec4 CalculateHeightFog(vec3 WorldPosition)", "mediump vec4 CalculateHeightFog(highp vec3 WorldPosition)" },
				{ "vec3  WorldVector = WorldPosition.xyz;", "highp vec3 WorldVector = WorldPosition.xyz;" },
				{ "float Distance = length(WorldVector);", "highp float Distance = length(WorldVector);" },
				{ "vec4         MinHeightPercent", "highp vec4   MinHeightPercent" },
				{ "vec4         MaxHeightPercent", "highp vec4   MaxHeightPercent" },
				{ "mediump vec4 LayerDistance", "highp vec4 LayerDistance" },
			};
			for( INT Edit=0; Edit<ARRAY_COUNT(PixelEdits); Edit++ )
			{
				ReplaceInText(MobilePixelBody,PixelEdits[Edit][0],PixelEdits[Edit][1]);
			}
			ReplaceInText(MobileVertexBody,"OUT_VARYING_MEDIUM( vec3, VarWorldPosition","OUT_VARYING_HIGH( vec3, VarWorldPosition");
		}
	}
	if( !bMobileSourcesLoaded )
	{
		Program->bFailed = TRUE;
		return Program;
	}

	// GLSL ES 1.00 text: as it was written in the renderer's own session, which every OpenGL ES context takes, else in
	// the dialect of the context (OpenGL ES 3.0, or OpenGL 3.3 core).
	const ANSICHAR* Version = GOpenGLSimpleSession ? "#version 100\n" : GOpenGLES ? "#version 300 es\n" : "#version 330 core\n";
	TArray<ANSICHAR> VertexText, PixelText;
	AppendText(VertexText,Version);
	if( !GOpenGLSimpleSession )
	{
		AppendText(VertexText,"#define attribute in\n#define varying out\n#define texture2D texture\n#define textureCube texture\n");
	}
	AppendMobileDefines(VertexText,Features);
	AppendText(VertexText,"#define DEFINE_DEFAULT_PRECISION 1\nprecision highp float;\n#line 1000\n");
	AppendText(VertexText,&MobileCommon(0));
	AppendText(VertexText,"\n#line 2000\n");
	AppendText(VertexText,&MobileVertexPrefix(0));
	AppendText(VertexText,"\nuniform vec4 u_posfix;\n");
	AppendText(VertexText,D3D9ToGLSL_AttribText);
	// (a vertex light map is a colour in gamma space, as the game's own shader reads it; without BGRA vertex
	// attributes it arrives blue first)
	AppendText(VertexText,GOpenGLES ? "#define LIGHTMAPA_RGB pow(LightMapA.zyx, vec3(2.2))\n" : "#define LIGHTMAPA_RGB pow(LightMapA.xyz, vec3(2.2))\n");
	TArray<ANSICHAR> VertexBody = MobileVertexBody;
	if( Features & SF_EnvironmentCube )
	{
		// (the material's reflection vector is in tangent space, about the vertex normal: the world's reflection turned
		// into the tangent basis, scaled as the material scales it)
		AppendText(VertexText,"uniform vec3 SimpleCubeAxes;\n");
		ReplaceInText(VertexBody,"#if NEED_TANGENT_TO_WORLD\n    #undef NEED_TANGENT_SPACE","#undef NEED_TANGENT_TO_WORLD\n#define NEED_TANGENT_TO_WORLD 1\n#if NEED_TANGENT_TO_WORLD\n    #undef NEED_TANGENT_SPACE");
		ReplaceInText(VertexBody,"PerVertexEnvironmentVector = reflect( EyeToVertexDirection, WorldNormal );",
			"PerVertexEnvironmentVector = MulMatrix( reflect( -EyeToVertexDirection, WorldNormal ), TangentToWorld ) * SimpleCubeAxes;");
	}
	if( Features & SF_VertexColor )
	{
		// (the vertex colour arrives blue first where the light map does)
		AppendText(VertexText,GOpenGLES ? "#define SIMPLE_VERTEX_COLOR VertexColor.bgra\n" : "#define SIMPLE_VERTEX_COLOR VertexColor\n");
		ReplaceInText(VertexBody,"VertexColor.bgra","SIMPLE_VERTEX_COLOR");
	}
	AppendText(VertexText,"#line 10000\n");
	AppendText(VertexText,&VertexBody(0));
	// Direct3D's clip space and pixel centres, as every translated vertex shader ends.
	AppendText(VertexText,"\nvoid main()\n{\n\tMain();\n\tgl_Position.y = -gl_Position.y;\n\tgl_Position.xy += u_posfix.xy * gl_Position.w;\n\tgl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n}\n");
	VertexText.AddItem(0);

	AppendText(PixelText,Version);
	if( !GOpenGLSimpleSession )
	{
		AppendText(PixelText,"#define varying in\n#define texture2D texture\n#define textureCube texture\nout highp vec4 UT3FragColor;\n#define gl_FragColor UT3FragColor\n");
	}
	AppendMobileDefines(PixelText,Features);
	AppendText(PixelText,"#define DEFINE_DEFAULT_PRECISION 1\nprecision mediump float;\n");
	AppendText(PixelText,"#line 1000\n");
	AppendText(PixelText,&MobileCommon(0));
	AppendText(PixelText,"\n#line 2000\n");
	AppendText(PixelText,&MobilePixelPrefix(0));
	if( Features & SF_HeightFog )
	{
		AppendText(PixelText,"\nuniform highp vec3 FogCameraPosition;\n");
	}
	TArray<ANSICHAR> PixelBody = MobilePixelBody;
	if( Features & SF_DirectionalLightMap )
	{
		AppendText(PixelText,"\nuniform sampler2D SimpleLightmap1;\nuniform sampler2D SimpleLightmap2;\nuniform mediump vec4 SimpleLightMapScales[2];\n");
		ReplaceInText(PixelBody,"\t\t\t\tmediump vec3 LightmapColor = texture2D( TextureLightmap, UVLightmap ).rgb;\n\t\t\t\tLightmapColor = HANDLE_SRGB_READ( LightmapColor );\n\t\t\t\tmediump vec3 TempColor = PolyColor.rgb * LightMapScale[0].rgb;",
			"\t\t\t\tmediump vec3 LightmapColor = (HANDLE_SRGB_READ( texture2D( TextureLightmap, UVLightmap ).rgb ) * LightMapScale[0].rgb"
			" + HANDLE_SRGB_READ( texture2D( SimpleLightmap1, UVLightmap ).rgb ) * SimpleLightMapScales[0].rgb"
			" + HANDLE_SRGB_READ( texture2D( SimpleLightmap2, UVLightmap ).rgb ) * SimpleLightMapScales[1].rgb) * (1.0 / 3.0);\n\t\t\t\tmediump vec3 TempColor = PolyColor.rgb;");
	}
	if( Features & SF_EnvironmentCube )
	{
		ReplaceInText(PixelBody,"UNIFORM_SAMPLER2D(TextureEnvironment, TEXUNIT4);","uniform lowp samplerCube TextureEnvironment;");
		ReplaceInText(PixelBody,"texture2D( TextureEnvironment, EnvironmentTexCoord )","textureCube( TextureEnvironment, EnvironmentVector )");
	}
	AppendSimpleMaterialLines(PixelText,PixelBody,Features);
	AppendText(PixelText,"\n#line 10000\n");
	AppendText(PixelText,&PixelBody(0));
	PixelText.AddItem(0);

	// The mobile shader's attributes are the local vertex factory's streams, by the same usages.
	StartSimpleLink(Program,StartSimpleShader(GL_VERTEX_SHADER,VertexText),StartSimpleShader(GL_FRAGMENT_SHADER,PixelText),GMobileAttributeNames);
	Program->PendingStartTime = StartTime;
	Program->AskSeconds = appSeconds() - StartTime;
	Program->bAskedAhead = bBuildingAhead;
	return Program;
}

void FSimpleGLDynamicRHI::FinishSimpleProgram(FOpenGLSimpleProgram* Program)
{
	const DOUBLE StartTime = appSeconds();
	const DWORD Features = Program->Features;
	ANSICHAR Log[2048];
	const INT Result = EndSimpleLink(Program,Log,sizeof(Log));
	if( Result == SLR_VertexFailed || Result == SLR_PixelFailed )
	{
		debugf(NAME_Warning,TEXT("Simple shader tier: the mobile %s shader for features %02x does not compile: %s"),
			Result == SLR_VertexFailed ? TEXT("vertex") : TEXT("pixel"),Features,ANSI_TO_TCHAR(Log));
		return;
	}
	if( Result == SLR_LinkFailed )
	{
		debugf(NAME_Warning,TEXT("Simple shader tier: the mobile program for features %02x does not link: %s"),Features,ANSI_TO_TCHAR(Log));
		return;
	}
	const GLuint Object = Program->Program;
	Program->LocalToWorld = GL.GetUniformLocation(Object,"LocalToWorld");
	Program->LocalToProjection = GL.GetUniformLocation(Object,"LocalToProjection");
	Program->LocalToWorldRotation = GL.GetUniformLocation(Object,"LocalToWorldRotation");
	Program->ViewProjection = GL.GetUniformLocation(Object,"ViewProjection");
	Program->LightmapCoordinateScaleBias = GL.GetUniformLocation(Object,"LightmapCoordinateScaleBias");
	Program->LightMapScale = GL.GetUniformLocation(Object,"LightMapScale");
	Program->UpperSkyColor = GL.GetUniformLocation(Object,"UpperSkyColor");
	Program->LowerSkyColor = GL.GetUniformLocation(Object,"LowerSkyColor");
	Program->TextureTransform = GL.GetUniformLocation(Object,"TextureTransform");
	Program->AlphaTestRef = GL.GetUniformLocation(Object,"AlphaTestRef");
	Program->PosFix = GL.GetUniformLocation(Object,"u_posfix");
	Program->TextureBase = GL.GetUniformLocation(Object,"TextureBase");
	Program->TextureLightmap = GL.GetUniformLocation(Object,"TextureLightmap");
	Program->TextureMask = GL.GetUniformLocation(Object,"TextureMask");
	Program->TextureEmissive = GL.GetUniformLocation(Object,"TextureEmissive");
	Program->ConstantEmissiveColor = GL.GetUniformLocation(Object,"ConstantEmissiveColor");
	Program->BoneMatrices = GL.GetUniformLocation(Object,"BoneMatrices");
	Program->UniformMultiplyColor = GL.GetUniformLocation(Object,"UniformMultiplyColor");
	Program->FogDistanceScale = GL.GetUniformLocation(Object,"FogDistanceScale");
	Program->FogExtinctionDistance = GL.GetUniformLocation(Object,"FogExtinctionDistance");
	Program->FogStartDistance = GL.GetUniformLocation(Object,"FogStartDistance");
	Program->FogMinHeight = GL.GetUniformLocation(Object,"FogMinHeight");
	Program->FogMaxHeight = GL.GetUniformLocation(Object,"FogMaxHeight");
	Program->FogInScattering = GL.GetUniformLocation(Object,"FogInScattering");
	Program->FogCameraPosition = GL.GetUniformLocation(Object,"FogCameraPosition");
	Program->DecalMatrix = GL.GetUniformLocation(Object,"DecalMatrix");
	Program->DecalLocation = GL.GetUniformLocation(Object,"DecalLocation");
	Program->DecalOffset = GL.GetUniformLocation(Object,"DecalOffset");
	Program->SimpleTextureSecond = GL.GetUniformLocation(Object,"SimpleTextureSecond");
	Program->SimpleTextureFactor = GL.GetUniformLocation(Object,"SimpleTextureFactor");
	Program->SimpleTextureAlpha = GL.GetUniformLocation(Object,"SimpleTextureAlpha");
	Program->SimpleBaseSelect = GL.GetUniformLocation(Object,"SimpleBaseSelect");
	Program->SimpleBaseMode = GL.GetUniformLocation(Object,"SimpleBaseMode");
	Program->SimpleSecondSelect = GL.GetUniformLocation(Object,"SimpleSecondSelect");
	Program->SimpleSecondMode = GL.GetUniformLocation(Object,"SimpleSecondMode");
	Program->SimpleSecondTiling = GL.GetUniformLocation(Object,"SimpleSecondTiling");
	Program->SimpleFactorTiling = GL.GetUniformLocation(Object,"SimpleFactorTiling");
	Program->SimpleAlphaTiling = GL.GetUniformLocation(Object,"SimpleAlphaTiling");
	Program->SimpleBaseTint = GL.GetUniformLocation(Object,"SimpleBaseTint");
	Program->SimpleSecondTint = GL.GetUniformLocation(Object,"SimpleSecondTint");
	Program->SimpleFactorSelect = GL.GetUniformLocation(Object,"SimpleFactorSelect");
	Program->SimpleFactorBias = GL.GetUniformLocation(Object,"SimpleFactorBias");
	Program->SimpleAlphaSelect = GL.GetUniformLocation(Object,"SimpleAlphaSelect");
	Program->SimpleAlphaBias = GL.GetUniformLocation(Object,"SimpleAlphaBias");
	Program->SimpleTextureEmissiveMask = GL.GetUniformLocation(Object,"SimpleTextureEmissiveMask");
	Program->SimpleEmissiveMaskSelect = GL.GetUniformLocation(Object,"SimpleEmissiveMaskSelect");
	Program->SimpleEmissiveMaskBias = GL.GetUniformLocation(Object,"SimpleEmissiveMaskBias");
	Program->SimpleEmissiveMaskTiling = GL.GetUniformLocation(Object,"SimpleEmissiveMaskTiling");
	Program->SimpleAlphaShift = GL.GetUniformLocation(Object,"SimpleAlphaShift");
	Program->TextureEnvironment = GL.GetUniformLocation(Object,"TextureEnvironment");
	Program->EnvironmentParameters = GL.GetUniformLocation(Object,"EnvironmentParameters");
	Program->EnvironmentColorScale = GL.GetUniformLocation(Object,"EnvironmentColorScale");
	Program->SimpleCubeAxes = GL.GetUniformLocation(Object,"SimpleCubeAxes");
	Program->SimpleLightmap1 = GL.GetUniformLocation(Object,"SimpleLightmap1");
	Program->SimpleLightmap2 = GL.GetUniformLocation(Object,"SimpleLightmap2");
	Program->SimpleLightMapScales = GL.GetUniformLocation(Object,"SimpleLightMapScales");
	Program->DirectionalLightColor = GL.GetUniformLocation(Object,"DirectionalLightColor");
	Program->LightDirectionAndbDirectional = GL.GetUniformLocation(Object,"LightDirectionAndbDirectional");
	NumSimplePrograms++;
	debugf(NAME_Init,TEXT("Simple shader tier: the mobile program for features %02x (%i programs)"),Features,NumSimplePrograms);
	NoteSimpleLinkFinished(Program,StartTime);
}

/*-----------------------------------------------------------------------------
	A draw.
-----------------------------------------------------------------------------*/

/**
 * What the simple programs can stand in for: a vertex shader of the local vertex factory's base pass (1), of the
 * skeletal mesh's (3) or of a decal's on a static mesh or BSP (4), which use nothing but these; anything else is 2.
 */
static BYTE SimpleVertexShaderKind(const FOpenGLShaderBase* Shader)
{
	// (a translucent draw inside a fog volume integrates the volume's density in its vertex shader: the same streams,
	// drawn without the volume's fog, as the height fog's own pass is left out)
	static const ANSICHAR* Known[] =
	{
		"LocalToWorld", "WorldToLocal", "ViewProjectionMatrix", "CameraPosition", "LightMapCoordinateScaleBias",
		"ShadowCoordinateScaleBias", "FogDistanceScale", "FogExtinctionDistance", "FogInScattering", "FogMaxHeight",
		"FogMinHeight", "FogStartDistance", "LightMapScale", "BoneMatrices", "BoneToDecal", "DecalLocation", "DecalOffset",
		"ApproxFogColor", "FirstDensityFunctionParameters", "SecondDensityFunctionParameters", "FogVolumeBoxMin", "FogVolumeBoxMax"
	};
	UBOOL bLocalToWorld = FALSE, bBones = FALSE, bDecal = FALSE;
	for( INT Index=0; Index<Shader->NamedConstants.Num(); Index++ )
	{
		const ANSICHAR* Name = Shader->NamedConstants(Index).Name;
		UBOOL bKnown = FALSE;
		for( INT KnownIndex=0; KnownIndex<ARRAY_COUNT(Known) && !bKnown; KnownIndex++ )
		{
			bKnown = !strcmp(Name,Known[KnownIndex]);
		}
		if( !bKnown )
		{
			return 2;
		}
		bLocalToWorld |= !strcmp(Name,"LocalToWorld");
		bBones |= !strcmp(Name,"BoneMatrices");
		bDecal |= !strcmp(Name,"BoneToDecal");
	}
	return !bLocalToWorld || (bBones && bDecal) ? 2 : bBones ? 3 : bDecal ? 4 : 1;
}

/** Why a draw is left to the translated shaders (-simplecensus counts them). */
enum ESimpleReason
{
	SR_Taken = 0,
	SR_NotAMaterial,		// no material's pixel shader: depth, shadow, post-process, canvas
	SR_AnotherPass,			// a material's shader of a pass that is not the base pass (a dynamic light's)
	SR_Blended,				// a translucent, additive or modulating material
	SR_NotDrawn,			// the rules say the material is not drawn: it shows the scene behind it and nothing of its own
	SR_ReadsScene,
	SR_DirectionalLightMap,
	SR_VertexFactory,		// not the local vertex factory: skinned meshes, particles, terrain, decals, trees
	SR_Inputs,				// a stream, register or sampler the mobile program needs is not there
	SR_Program,				// the mobile program did not compile
	SR_Count
};
const TCHAR* GSimpleReasonNames[SR_Count] =
{
	TEXT("taken"), TEXT("no material (depth, shadow, post-process, canvas)"), TEXT("another pass (dynamic light)"), TEXT("blended material"),
	TEXT("not drawn by the rules"), TEXT("reads the scene"), TEXT("directional light map"), TEXT("another vertex factory"),
	TEXT("inputs missing"), TEXT("program failed")
};

/** -simplecensus: which input a binding lacked, once per binding. */
#define SIMPLE_MISSING(What) if( bSimpleCensus ) { debugf(TEXT("simplecensus: a binding lacks %s (pass flags 0x%x): %s"),What,SimplePassFlags,Material.Name); }

/** The texture unit of one of the material's 2D textures in a pixel shader (-1: none, or the shader does not read it). */
static INT SimpleSamplerUnit(FOpenGLPixelShader* PixelShader,INT Texture)
{
	if( Texture == INDEX_NONE )
	{
		return -1;
	}
	ANSICHAR Name[24];
	appSprintfANSI(Name,"Texture2D_%d",Texture);
	const FOpenGLNamedConstant* Sampler = PixelShader->FindConstant(Name,TRUE);
	return Sampler ? Sampler->Index : -1;
}

/**
 * A unit no sampler of the pixel shader uses, for the white texture: one of the first eight, which every context has,
 * else one past them that the context has (up to the sixteen Direct3D's shaders sample).
 */
static INT SimpleFreeUnit(FOpenGLPixelShader* PixelShader,INT Skip = -1)
{
	static GLint NumUnits = 0;
	if( !NumUnits )
	{
		NumUnits = 8;
		GL.GetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&NumUnits);
		NumUnits = Clamp<GLint>(NumUnits,8,16);
	}
	DWORD Used = 0;
	for( INT Index=0; Index<PixelShader->NamedConstants.Num(); Index++ )
	{
		const FOpenGLNamedConstant& Constant = PixelShader->NamedConstants(Index);
		for( INT Unit=Constant.Index; Constant.bSampler && Unit<Constant.Index + Max<INT>(Constant.Count,1) && Unit<32; Unit++ )
		{
			Used |= 1u << Unit;
		}
	}
	for( INT Unit=0; Unit<NumUnits; Unit++ )
	{
		if( !(Used & (1u << Unit)) && Unit != Skip )
		{
			return Unit;
		}
	}
	return -1;
}

static UBOOL SimpleTintIsOne(const FSimpleTint& Tint)
{
	return Tint.Constant[0] == 1.0f && Tint.Constant[1] == 1.0f && Tint.Constant[2] == 1.0f && Tint.Vector[0] == INDEX_NONE && Tint.Scalar[0] == INDEX_NONE
		&& (Tint.ViewFade == 0.0f || Tint.ViewFade == 1.0f);
}

/** A colour read's select and mode: rgb' = rgb * Mode[0] + dot(texel, Select) + Mode[1]. */
static void SimpleColourSelect(const FSimpleTextureRead& Read,FLOAT* Select,FLOAT* Mode)
{
	Select[0] = Select[1] = Select[2] = Select[3] = 0.0f;
	const FLOAT Sign = Read.bOneMinus ? -1.0f : 1.0f;
	Mode[1] = (Read.bOneMinus ? 1.0f : 0.0f) + Read.Offset;
	if( Read.Channel == SCH_Rgb )
	{
		Mode[0] = Sign;
		return;
	}
	Mode[0] = 0.0f;
	if( Read.Channel == SCH_Luminance )
	{
		Select[0] = 0.3f * Sign; Select[1] = 0.59f * Sign; Select[2] = 0.11f * Sign;
	}
	else
	{
		Select[Read.Channel & 3] = Sign;
	}
}

/** A scalar read's select and bias: dot(texel, Select) + Bias, one channel (red for the colour) or one minus it, plus its offset. */
static void SimpleScalarSelect(const FSimpleTextureRead& Read,FLOAT* Select,FLOAT& Bias)
{
	const FLOAT Sign = Read.bOneMinus ? -1.0f : 1.0f;
	Select[0] = Select[1] = Select[2] = Select[3] = 0.0f;
	if( Read.Channel == SCH_Luminance )
	{
		Select[0] = 0.3f * Sign; Select[1] = 0.59f * Sign; Select[2] = 0.11f * Sign;
	}
	else
	{
		Select[Read.Channel < SCH_Rgb ? Read.Channel : 0] = Sign;
	}
	Bias = (Read.bOneMinus ? 1.0f : 0.0f) + Read.Offset;
}

/** The pixel registers of a tint's live values. */
static void ResolveSimpleTint(FOpenGLPixelShader* PixelShader,const FSimpleTint& Tint,INT NumRegisters,FSimpleTintRegisters& Out)
{
	for( INT Index=0; Index<2; Index++ )
	{
		ANSICHAR Name[32];
		Out.Vector[Index] = Out.Scalar[Index] = -1;
		if( Tint.Vector[Index] != INDEX_NONE )
		{
			appSprintfANSI(Name,"UniformVector_%d",Tint.Vector[Index]);
			const FOpenGLNamedConstant* Register = PixelShader->FindConstant(Name);
			Out.Vector[Index] = Register && Register->Index < NumRegisters ? Register->Index : -1;
		}
		if( Tint.Scalar[Index] != INDEX_NONE )
		{
			appSprintfANSI(Name,"UniformScalar_%d",Tint.Scalar[Index]);
			const FOpenGLNamedConstant* Register = PixelShader->FindConstant(Name);
			Out.Scalar[Index] = Register && Register->Index < NumRegisters ? Register->Index : -1;
		}
	}
}

/** A tint's value now, from the registers the engine set for this draw. */
static void SimpleTintValue(const FSimpleMaterialReads& Reads,INT Slot,const FLOAT (*PixelConstants)[4],FLOAT* Out)
{
	GetSimpleTintValue(*Reads.Tints[Slot],PixelConstants,Reads.TintRegisters[Slot].Vector,Reads.TintRegisters[Slot].Scalar,Out);
}

/**
 * Where a material's colour and alpha are in a pixel shader, and the features a program needs to read them; FALSE
 * when the shader lacks the base texture. bVertexFactor: the program can mix by the vertex colour. bSecondUV: it can
 * read the alpha on the second texture coordinates.
 */
static UBOOL ResolveSimpleReads(FOpenGLPixelShader* PixelShader,INT NumRegisters,const FSimpleMaterialInfo& Material,UBOOL bVertexFactor,UBOOL bSecondUV,UBOOL bReflection,FSimpleMaterialReads& Reads,DWORD& Features,INT& BaseUnit,INT& MaskUnit,INT& WhiteUnit,INT* OwnBaseUnit = NULL)
{
	appMemzero(&Reads,sizeof(Reads));
	Reads.SecondUnit = Reads.FactorUnit = Reads.AlphaUnit = Reads.EmissiveMaskUnit = Reads.EnvironmentUnit = -1;
	Features = 0;
	BaseUnit = MaskUnit = WhiteUnit = -1;

	// A cube map in the reflection, where the program reflects and the shader samples the cube: its colour times the
	// tint; else the tint holds the cube's mean.
	if( bReflection && Material.bReflects && Material.CubeTexture != INDEX_NONE )
	{
		ANSICHAR Name[24];
		appSprintfANSI(Name,"TextureCube_%d",Material.CubeTexture);
		const FOpenGLNamedConstant* Sampler = PixelShader->FindConstant(Name,TRUE);
		if( Sampler )
		{
			Reads.EnvironmentUnit = Sampler->Index;
			Features |= SF_EnvironmentCube;
		}
	}

	// The colour: one term, or two mixed. A blend by the vertex colour, in a program that has none, draws the term
	// the factor mostly picks.
	UBOOL bBlend = Material.BlendFactor == SBF_Uniform || Material.BlendFactor == SBF_Texture || (Material.BlendFactor == SBF_Vertex && bVertexFactor);
	const UBOOL bSecondOnly = Material.BlendFactor == SBF_Vertex && !bVertexFactor && Material.FactorDefault > 0.5f;
	const FSimpleTextureRead& Base = bSecondOnly ? Material.Second : Material.Base;
	Reads.Tints[STS_Base] = bSecondOnly ? &Material.SecondTint : (Features & SF_EnvironmentCube) ? &Material.ReflectTint : &Material.BaseTint;
	Reads.Tints[STS_Second] = &Material.SecondTint;
	Reads.Tints[STS_Factor] = &Material.FactorTint;
	Reads.Tints[STS_Alpha] = &Material.AlphaTint;
	Reads.Tints[STS_Emissive] = &Material.EmissiveTint;
	Reads.Tints[STS_AlphaShift] = &Material.AlphaRead.ShiftTint;
	for( INT Slot=0; Slot<STS_Count; Slot++ )
	{
		ResolveSimpleTint(PixelShader,*Reads.Tints[Slot],NumRegisters,Reads.TintRegisters[Slot]);
	}
	if( Base.Texture != INDEX_NONE )
	{
		BaseUnit = SimpleSamplerUnit(PixelShader,Base.Texture);
		if( BaseUnit < 0 && OwnBaseUnit && Material.OwnBase && !bSecondOnly )
		{
			// (a texture the material's base pass reads nowhere: bound by the driver on a unit of its own)
			BaseUnit = *OwnBaseUnit = SimpleFreeUnit(PixelShader);
		}
		if( BaseUnit < 0 )
		{
			return FALSE;
		}
	}
	if( bBlend )
	{
		Reads.SecondUnit = SimpleSamplerUnit(PixelShader,Material.Second.Texture);
		Reads.FactorUnit = Material.BlendFactor == SBF_Texture ? SimpleSamplerUnit(PixelShader,Material.Factor.Texture) : -1;
		// (a texture this shader does not read: the colour is the first term)
		bBlend = (Material.Second.Texture == INDEX_NONE || Reads.SecondUnit >= 0) && (Material.BlendFactor != SBF_Texture || Reads.FactorUnit >= 0);
		// (a read on the second coordinates where the stream has them, as the mask texture's; on others, the first term)
		const BYTE SecondSet = Material.Second.Texture != INDEX_NONE ? Material.Second.CoordinateIndex : 0;
		const BYTE FactorSet = Material.BlendFactor == SBF_Texture ? Material.Factor.CoordinateIndex : 0;
		bBlend = bBlend && SecondSet <= 1 && FactorSet <= 1 && (bSecondUV || (SecondSet == 0 && FactorSet == 0));
		Features |= (bBlend && SecondSet == 1) ? SF_SecondOnUV1 : 0;
		Features |= (bBlend && FactorSet == 1) ? SF_FactorOnUV1 : 0;
	}
	SimpleColourSelect(Base,Reads.BaseSelect,Reads.BaseMode);
	Reads.BaseTiling[0] = Base.TilingU;
	Reads.BaseTiling[1] = Base.TilingV;
	Features |= (Base.Channel != SCH_Rgb || Base.bOneMinus || Base.Offset != 0.0f) ? SF_BaseSelect : 0;
	Features |= (Base.TilingU != 1.0f || Base.TilingV != 1.0f) ? SF_TexTransform : 0;
	if( bBlend )
	{
		Features |= SF_Blend | (Material.BlendFactor == SBF_Texture ? SF_BlendByTexture : 0) | (Material.BlendFactor == SBF_Vertex ? SF_BlendByVertex : 0);
		SimpleColourSelect(Material.Second,Reads.SecondSelect,Reads.SecondMode);
		Reads.SecondTiling[0] = Material.Second.TilingU;
		Reads.SecondTiling[1] = Material.Second.TilingV;
		if( Material.BlendFactor == SBF_Texture )
		{
			SimpleScalarSelect(Material.Factor,Reads.FactorSelect,Reads.FactorBias);
			Reads.FactorTiling[0] = Material.Factor.TilingU;
			Reads.FactorTiling[1] = Material.Factor.TilingV;
		}
		else if( Material.BlendFactor == SBF_Vertex )
		{
			Reads.FactorSelect[Material.FactorVertexChannel & 3] = 1.0f;
		}
		else
		{
			Reads.FactorBias = 1.0f;
		}
	}
	else if( Base.Texture == INDEX_NONE || !SimpleTintIsOne(*Reads.Tints[STS_Base]) )
	{
		Features |= SF_UniformColor;
	}
	if( Base.Texture == INDEX_NONE || (bBlend && Reads.SecondUnit < 0) )
	{
		WhiteUnit = SimpleFreeUnit(PixelShader,OwnBaseUnit ? *OwnBaseUnit : -1);
		if( WhiteUnit < 0 )
		{
			return FALSE;
		}
		BaseUnit = BaseUnit < 0 ? WhiteUnit : BaseUnit;
		Reads.SecondUnit = (bBlend && Reads.SecondUnit < 0) ? WhiteUnit : Reads.SecondUnit;
	}

	// Alpha: the base texture's as the engine's shaders read it; a texture's red as before (on the second
	// coordinates, the mask texture's channel); else a channel of a texture, or a constant, times its tint. A read a
	// live value moves is moved by its offset (a reveal).
	if( Material.AlphaSource == SAS_Texture )
	{
		const FSimpleTextureRead& Alpha = Material.AlphaRead;
		const INT AlphaUnit = SimpleSamplerUnit(PixelShader,Alpha.Texture);
		const UBOOL bPlain = !Alpha.bOneMinus && Alpha.Offset == 0.0f && SimpleTintIsOne(Material.AlphaTint);
		const DWORD Shift = (Alpha.ShiftTint.Vector[0] != INDEX_NONE || Alpha.ShiftTint.Scalar[0] != INDEX_NONE || Alpha.Shift[0] != 0.0f || Alpha.Shift[1] != 0.0f
			|| Alpha.ShiftTint.Constant[0] != 0.0f || Alpha.ShiftTint.Constant[1] != 0.0f) ? SF_AlphaShift : 0;
		if( bPlain && !Shift && Alpha.Texture == Base.Texture && Alpha.Channel == 3 && Alpha.TilingU == Base.TilingU && Alpha.TilingV == Base.TilingV && Alpha.CoordinateIndex == Base.CoordinateIndex )
		{
		}
		else if( Alpha.CoordinateIndex == 1 && bSecondUV && AlphaUnit >= 0 && Alpha.TilingU == 1.0f && Alpha.TilingV == 1.0f )
		{
			MaskUnit = AlphaUnit;
			Features |= SF_AlphaFromMask | SF_AlphaSecondUV | Shift;
			if( !bPlain || Alpha.Channel != 0 )
			{
				SimpleScalarSelect(Alpha,Reads.AlphaSelect,Reads.AlphaBias);
				Features |= SF_AlphaSelect;
			}
		}
		else if( bPlain && AlphaUnit >= 0 && Alpha.Channel == 0 && Alpha.TilingU == 1.0f && Alpha.TilingV == 1.0f && !(Features & (SF_SecondOnUV1 | SF_FactorOnUV1)) )
		{
			MaskUnit = AlphaUnit;
			Features |= SF_AlphaFromMask | Shift;
		}
		else if( AlphaUnit >= 0 )
		{
			Reads.AlphaUnit = AlphaUnit;
			SimpleScalarSelect(Alpha,Reads.AlphaSelect,Reads.AlphaBias);
			Reads.AlphaTiling[0] = Alpha.TilingU;
			Reads.AlphaTiling[1] = Alpha.TilingV;
			Features |= SF_AlphaSelect | Shift;
		}
		else
		{
			// (a texture this shader does not read: the tint alone)
			Reads.AlphaBias = 1.0f;
			Features |= SF_AlphaConstant;
		}
	}
	else if( Material.AlphaSource == SAS_Constant )
	{
		Reads.AlphaBias = 1.0f;
		Features |= SF_AlphaConstant;
	}
	// (an additive material's colour is times its opacity)
	if( Material.BlendMode == BLEND_Additive && Material.AlphaSource != SAS_One )
	{
		Features |= SF_AlphaPremultiply;
	}
	if( (Features & (SF_SecondOnUV1 | SF_FactorOnUV1)) && MaskUnit < 0 )
	{
		// (the mask sampler, unread then, on a texture of the colour's)
		MaskUnit = (Features & SF_FactorOnUV1) ? Reads.FactorUnit : Reads.SecondUnit;
	}
	return TRUE;
}

/** Finds, once per bound shader state and material, whether the tier draws them and with what. */
void FSimpleGLDynamicRHI::ResolveSimpleBinding(FOpenGLSimpleBinding& Binding)
{
	FOpenGLBoundShaderState* State = CurrentBoundShaderState;
	FOpenGLVertexShader* VertexShader = State->VertexShader;
	FOpenGLPixelShader* PixelShader = State->PixelShader;
	const FSimpleMaterialInfo& Material = *SimpleMaterial;
	Binding.Program = NULL;
	Binding.Reason = SR_Inputs;
	Binding.Features = 0;
	Binding.LocalToWorld = Binding.LightMapScale = Binding.LightMapCoordinateScaleBias = Binding.UpperSkyColor = Binding.LowerSkyColor = -1;
	Binding.BaseUnit = Binding.LightMapUnit = Binding.MaskUnit = Binding.EmissiveUnit = -1;
	Binding.BoneMatrices = -1;
	Binding.NumBoneRegisters = 0;
	Binding.WhiteUnit = Binding.OwnBaseUnit = -1;
	Binding.CameraPosition = -1;
	Binding.BoneToDecal = Binding.DecalLocation = Binding.DecalOffset = -1;
	Binding.bFlat = FALSE;
	Binding.EnvironmentFeatures = 0;
	Binding.EnvironmentProgram = NULL;
	appMemzero(&Binding.Reads,sizeof(Binding.Reads));

	// (with nothing else to draw them, the renderer's own session takes blended materials too, in the blend state the
	// engine set, without what the material reads of the scene)
	const UBOOL bBlended = Material.BlendMode != BLEND_Opaque && Material.BlendMode != BLEND_Masked;
	if( Material.bNotDrawn )
	{
		Binding.Reason = SR_NotDrawn;
		return;
	}
	if( ((bBlended || Material.bReadsScene) && !GOpenGLSimpleSession) || ((SimplePassFlags & SPF_DirectionalLightMap) && (SimplePassFlags & SPF_VertexLightMap)) )
	{
		Binding.Reason = (Material.bReadsScene && !GOpenGLSimpleSession) ? SR_ReadsScene : (bBlended && !GOpenGLSimpleSession) ? SR_Blended : SR_DirectionalLightMap;
		return;
	}
	if( VertexShader->SimpleKind == 0 )
	{
		VertexShader->SimpleKind = SimpleVertexShaderKind(VertexShader);
	}
	if( VertexShader->SimpleKind == 2 )
	{
		Binding.Reason = SR_VertexFactory;
		return;
	}
	UBOOL bPosition = FALSE, bTexCoord = FALSE, bSecondTexCoord = FALSE, bLightMapCoordinate = FALSE, bVertexLightMap = FALSE, bBlendWeight = FALSE, bBlendIndices = FALSE, bVertexColor = FALSE;
	const TArray<FOpenGLVertexElement>& Elements = State->VertexDeclaration->Elements;
	for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
	{
		bPosition |= Elements(ElementIndex).Location == GLSL_ATTRIB_Position;
		bTexCoord |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0;
		bSecondTexCoord |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0 + 1;
		bLightMapCoordinate |= Elements(ElementIndex).Location == GLSL_ATTRIB_Color0;
		bVertexLightMap |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0 + 5;
		bBlendWeight |= Elements(ElementIndex).Location == GLSL_ATTRIB_BlendWeight;
		bBlendIndices |= Elements(ElementIndex).Location == GLSL_ATTRIB_BlendIndices;
		bVertexColor |= Elements(ElementIndex).Location == GLSL_ATTRIB_Color1;
	}
	// (a beam's or a trail's vertex shader uses what the local vertex factory's does; its streams are a particle's)
	const UBOOL bSkinned = VertexShader->SimpleKind == 3;
	if( bSkinned ? (!bBlendWeight || !bBlendIndices || !GOpenGLSimpleSession) : (bBlendWeight || bBlendIndices) )
	{
		Binding.Reason = SR_VertexFactory;
		return;
	}
	if( !bPosition || !bTexCoord )
	{
		SIMPLE_MISSING(TEXT("a position or texture coordinate stream"));
		return;
	}

	// Where the engine puts what the mobile program takes.
	const FOpenGLNamedConstant* LocalToWorld = VertexShader->FindConstant("LocalToWorld");
	DWORD Features = 0;
	INT BaseUnit = -1, MaskUnit = -1, WhiteUnit = -1, OwnBaseUnit = -1;
	if( !ResolveSimpleReads(PixelShader,MAX_PIXEL_CONSTANTS,Material,FALSE,bSecondTexCoord,TRUE,Binding.Reads,Features,BaseUnit,MaskUnit,WhiteUnit,&OwnBaseUnit) )
	{
		OwnBaseUnit = -1;
		// (a texture the compiler left out of this pass's shader: the colour's mean, flat)
		SIMPLE_MISSING(TEXT("the base texture's sampler; drawn in its mean colour"));
		WhiteUnit = BaseUnit = SimpleFreeUnit(PixelShader);
		MaskUnit = -1;
		Features = SF_UniformColor;
		Binding.bFlat = TRUE;
		if( BaseUnit < 0 )
		{
			return;
		}
	}
	Binding.WhiteUnit = WhiteUnit;
	Binding.OwnBaseUnit = OwnBaseUnit;
	Binding.MaskUnit = MaskUnit;
	if( Material.bVertexColor || Material.bVertexAlphaInColor || Material.bVertexAlpha )
	{
		Features |= bVertexColor ? SF_VertexColor : 0;
	}
	if( VertexShader->SimpleKind == 4 )
	{
		const FOpenGLNamedConstant* BoneToDecal = VertexShader->FindConstant("BoneToDecal");
		const FOpenGLNamedConstant* DecalLocation = VertexShader->FindConstant("DecalLocation");
		const FOpenGLNamedConstant* DecalOffset = VertexShader->FindConstant("DecalOffset");
		if( !BoneToDecal || !DecalLocation || !DecalOffset || BoneToDecal->Index + 4 > MAX_VERTEX_CONSTANTS )
		{
			SIMPLE_MISSING(TEXT("a decal's projection"));
			return;
		}
		Binding.BoneToDecal = BoneToDecal->Index;
		Binding.DecalLocation = DecalLocation->Index;
		Binding.DecalOffset = DecalOffset->Index;
		Features |= SF_Decal;
	}
	if( !LocalToWorld || LocalToWorld->Index + 4 > MAX_VERTEX_CONSTANTS )
	{
		SIMPLE_MISSING(TEXT("LocalToWorld"));
		return;
	}
	if( bSkinned )
	{
		const FOpenGLNamedConstant* BoneMatrices = VertexShader->FindConstant("BoneMatrices");
		if( !BoneMatrices || BoneMatrices->Index >= MAX_VERTEX_CONSTANTS )
		{
			SIMPLE_MISSING(TEXT("BoneMatrices"));
			return;
		}
		Binding.BoneMatrices = BoneMatrices->Index;
		Binding.NumBoneRegisters = Min<INT>(Min<INT>(BoneMatrices->Count,75 * 3),MAX_VERTEX_CONSTANTS - BoneMatrices->Index);
		Features |= SF_Skinned;
	}
	// (a lit draw of a primitive in a light environment takes the environment's representative light too)
	UBOOL bEnvironmentLit = FALSE;
	if( Material.bUnlit )
	{
		// (no light of any kind on an unlit material, whatever the pass)
	}
	else if( SimplePassFlags & SPF_DirectionalLightMap )
	{
		// (a light map kept directional because its simple part is dark: its three textures and scales, summed)
		const FOpenGLNamedConstant* LightMapSamplers = PixelShader->FindConstant("LightMapTextures",TRUE);
		const FOpenGLNamedConstant* LightMapScales = PixelShader->FindConstant("LightMapScale");
		const FOpenGLNamedConstant* ScaleBias = VertexShader->FindConstant("LightMapCoordinateScaleBias");
		if( !ScaleBias )
		{
			// (as for the simple policy: the shader may name the coordinates' transform after the shadow map's)
			ScaleBias = VertexShader->FindConstant("ShadowCoordinateScaleBias");
		}
		if( !LightMapSamplers || !LightMapScales || LightMapScales->Index + 3 > MAX_PIXEL_CONSTANTS || !ScaleBias || !bLightMapCoordinate )
		{
			SIMPLE_MISSING(!LightMapSamplers ? TEXT("the directional light map's samplers; drawn unlit") : !LightMapScales ? TEXT("the directional light map's scales; drawn unlit")
				: !ScaleBias ? TEXT("LightMapCoordinateScaleBias; drawn unlit") : !bLightMapCoordinate ? TEXT("the light map coordinate stream; drawn unlit") : TEXT("room for three light map scales; drawn unlit"));
		}
		else
		{
			Binding.LightMapUnit = LightMapSamplers->Index;
			Binding.LightMapScale = LightMapScales->Index;
			Binding.LightMapCoordinateScaleBias = ScaleBias->Index;
			Features |= SF_LightMap | SF_DirectionalLightMap;
		}
	}
	else if( SimplePassFlags & SPF_LightMapTexture )
	{
		const FOpenGLNamedConstant* LightMapSampler = PixelShader->FindConstant("LightMapTextures",TRUE);
		const FOpenGLNamedConstant* LightMapScale = PixelShader->FindConstant("LightMapScale");
		const FOpenGLNamedConstant* ScaleBias = VertexShader->FindConstant("LightMapCoordinateScaleBias");
		if( !ScaleBias )
		{
			// (BSP surfaces have one coordinate set for shadow maps and light maps, and the shader names its
			// transform after the former)
			ScaleBias = VertexShader->FindConstant("ShadowCoordinateScaleBias");
		}
		if( !LightMapSampler || !LightMapScale || !ScaleBias || !bLightMapCoordinate )
		{
			// (a lit material whose light the compiler left out, one with no diffuse colour: drawn unlit)
			SIMPLE_MISSING(!LightMapSampler ? TEXT("the light map's sampler; drawn unlit") : !LightMapScale ? TEXT("LightMapScale (pixel); drawn unlit")
				: !ScaleBias ? TEXT("LightMapCoordinateScaleBias; drawn unlit") : TEXT("the light map coordinate stream; drawn unlit"));
		}
		else
		{
			Binding.LightMapUnit = LightMapSampler->Index;
			Binding.LightMapScale = LightMapScale->Index;
			Binding.LightMapCoordinateScaleBias = ScaleBias->Index;
			Features |= SF_LightMap;
		}
	}
	else if( SimplePassFlags & SPF_VertexLightMap )
	{
		const FOpenGLNamedConstant* LightMapScale = VertexShader->FindConstant("LightMapScale");
		if( !LightMapScale || !bVertexLightMap )
		{
			SIMPLE_MISSING(!LightMapScale ? TEXT("LightMapScale (vertex); drawn unlit") : TEXT("the vertex light map stream; drawn unlit"));
		}
		else
		{
			Binding.LightMapScale = LightMapScale->Index;
			Features |= SF_VertexLightMap;
		}
	}
	else if( SimplePassFlags & SPF_SkyLight )
	{
		const FOpenGLNamedConstant* UpperSkyColor = PixelShader->FindConstant("UpperSkyColor");
		const FOpenGLNamedConstant* LowerSkyColor = PixelShader->FindConstant("LowerSkyColor");
		if( UpperSkyColor && LowerSkyColor )
		{
			Binding.UpperSkyColor = UpperSkyColor->Index;
			Binding.LowerSkyColor = LowerSkyColor->Index;
			Features |= SF_SkyLight;
			bEnvironmentLit = TRUE;
		}
	}
	else if( !bBlended && !(Features & SF_Decal) && Material.BaseTexture != INDEX_NONE && !Material.bColourIsEmissive
	&&	!(Material.Rules[SRS_Emissive] && appStrcmp(Material.Rules[SRS_Emissive],TEXT("emissive-dropped")) == 0) )
	{
		// (an opaque surface with no light in its base pass: unlit there, as in the full renderer, a skeletal mesh's only
		// in a light environment; a colour no light pass can draw, one that is the emissive or one whose emissive the
		// rules dropped keeps its light)
		Features |= (Features & SF_Skinned) ? 0 : SF_SkyLight;
		bEnvironmentLit = TRUE;
	}
	if( Material.BlendMode == BLEND_Masked )
	{
		Features |= SF_AlphaKill;
	}
	if( Material.BlendMode == BLEND_Opaque )
	{
		// (an opaque material's alpha is not seen)
		Features &= ~(SF_AlphaFromMask | SF_AlphaSelect | SF_AlphaConstant | SF_AlphaSecondUV | SF_AlphaShift);
	}
	if( Material.EmissiveSource == SES_Texture )
	{
		const INT EmissiveUnit = SimpleSamplerUnit(PixelShader,Material.EmissiveRead.Texture);
		if( EmissiveUnit >= 0 )
		{
			// (the emissive texture's colour times the tint, or one of its channels times the tint)
			Binding.EmissiveUnit = EmissiveUnit;
			Features |= SF_Emissive;
			if( Material.EmissiveRead.Channel < SCH_Rgb )
			{
				Features |= SF_EmissiveConstant | (Material.EmissiveRead.Channel << SF_EmissiveChannelShift);
			}
			// (a channel of another texture that masks it)
			const INT EmissiveMaskUnit = SimpleSamplerUnit(PixelShader,Material.EmissiveMask.Texture);
			if( EmissiveMaskUnit >= 0 )
			{
				FSimpleMaterialReads& Reads = Binding.Reads;
				Reads.EmissiveMaskUnit = EmissiveMaskUnit;
				SimpleScalarSelect(Material.EmissiveMask,Reads.EmissiveMaskSelect,Reads.EmissiveMaskBias);
				Reads.EmissiveMaskTiling[0] = Material.EmissiveMask.TilingU;
				Reads.EmissiveMaskTiling[1] = Material.EmissiveMask.TilingV;
				Features |= SF_EmissiveMask;
			}
		}
	}
	else if( Material.EmissiveSource == SES_Constant )
	{
		Features |= SF_EmissiveConstant;
	}
	// (a draw multiplied into the scene is a post-process tile, which takes no fog)
	if( bHeightFogOn && !Material.bModulate )
	{
		const FOpenGLNamedConstant* CameraPosition = VertexShader->FindConstant("CameraPosition");
		if( CameraPosition && CameraPosition->Index < MAX_VERTEX_CONSTANTS )
		{
			Binding.CameraPosition = CameraPosition->Index;
			Features |= SF_HeightFog;
		}
	}
	// (a program still pending is taken: its draws are left out until it is ready; one that failed is known once finished)
	FOpenGLSimpleProgram* Program = FindOrBuildSimpleProgram(Features);
	SimpleLinkReady(Program);
	if( Program->bFailed && (Features & SF_HeightFog) )
	{
		// (a graphics card without highp in pixel shaders: the draw without the fog)
		Features &= ~SF_HeightFog;
		Binding.CameraPosition = -1;
		Program = FindOrBuildSimpleProgram(Features);
		SimpleLinkReady(Program);
	}
	if( Program->bFailed )
	{
		Binding.Reason = SR_Program;
	}
	else
	{
		NoteSimpleProgramMet(PixelShader->CodeHash,Features);
		Binding.Program = Program;
		Binding.Features = Features;
		Binding.LocalToWorld = LocalToWorld->Index;
		Binding.BaseUnit = BaseUnit;
		Binding.EnvironmentFeatures = bEnvironmentLit ? (Features | SF_SkyLight | SF_EnvironmentLight) : 0;
	}
}

/**
 * The mesh's transform to the screen, as the mobile programs take it (they compute Position * LocalToProjection):
 * one computation for every program that draws a mesh, so that a pass drawn after the base pass meets its depth.
 */
static void SimpleLocalToProjection(const FLOAT* World,const FLOAT* ViewProjection,FLOAT* Product)
{
	for( INT Row=0; Row<4; Row++ )
	{
		for( INT Column=0; Column<4; Column++ )
		{
			FLOAT Sum = 0.0f;
			for( INT Index=0; Index<4; Index++ )
			{
				Sum += World[Row * 4 + Index] * ViewProjection[Index * 4 + Column];
			}
			// (transposed: the shader computes Position * LocalToProjection)
			Product[Column * 4 + Row] = Sum;
		}
	}
}

/** Whether a uniform's value differs from what the program holds; the held copy is brought up to date. */
static inline UBOOL SimpleUniformDiffers(FLOAT* Held,const FLOAT* Value,INT NumFloats)
{
	if( appMemcmp(Held,Value,NumFloats * sizeof(FLOAT)) == 0 )
	{
		return FALSE;
	}
	appMemcpy(Held,Value,NumFloats * sizeof(FLOAT));
	return TRUE;
}

/** Puts the material's own base texture (FSimpleMaterialInfo::OwnBase) on a unit, wrapped and filtered; -1: none. */
void FSimpleGLDynamicRHI::BindSimpleOwnBase(INT Unit)
{
	UTexture* Texture = (Unit >= 0 && SimpleMaterial) ? SimpleMaterial->OwnBase : NULL;
	FTextureResource* Resource = Texture ? Texture->Resource : NULL;
	if( !Resource || !IsValidRef(Resource->TextureRHI) )
	{
		if( Unit >= 0 )
		{
			BindSimpleWhite(Unit);
		}
		return;
	}
	SetSamplerState(NULL,Unit,Unit,TStaticSamplerState<SF_Linear,AM_Wrap,AM_Wrap,AM_Wrap>::GetRHI(),Resource->TextureRHI);
}

/** Puts the white texture (a colour or a second term that is no texture's) on a unit; -1: none. */
void FSimpleGLDynamicRHI::BindSimpleWhite(INT Unit)
{
	if( Unit < 0 )
	{
		return;
	}
	if( !WhiteTexture )
	{
		static const BYTE White[4] = { 255, 255, 255, 255 };
		GL.GenTextures(1,&WhiteTexture);
		BindScratchTexture(GL_TEXTURE_2D,WhiteTexture);
		GL.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,White);
		GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
		GL.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
	}
	GL.ActiveTexture(GL_TEXTURE0 + Unit);
	GL.BindTexture(GL_TEXTURE_2D,WhiteTexture);
	if( GL.BindSampler )
	{
		GL.BindSampler(Unit,0);
	}
}

/** Sets a uniform whose value is held in the program: on a new binding, else when the value changed. */
static void SimpleUniform(GLint Location,FLOAT* Held,const FLOAT* Value,INT NumFloats,UBOOL bForce)
{
	if( Location < 0 || (!SimpleUniformDiffers(Held,Value,NumFloats) && !bForce) )
	{
		return;
	}
	switch( NumFloats )
	{
	case 1: GL.Uniform1f(Location,Value[0]); break;
	case 2: GL.Uniform2fv(Location,1,Value); break;
	case 3: GL.Uniform3fv(Location,1,Value); break;
	default: GL.Uniform4fv(Location,1,Value); break;
	}
}

/**
 * The material's reads beyond the base texture (ResolveSimpleReads): units, selects and tilings once per binding,
 * tints every draw from the registers the engine set (a parameter can change between draws of one material).
 */
void FSimpleGLDynamicRHI::PrepareSimpleMaterial(FOpenGLSimpleProgram* Program,const FOpenGLSimpleBinding& Binding,UBOOL bNewBinding)
{
	const FSimpleMaterialReads& Reads = Binding.Reads;
	const FSimpleMaterialInfo& Material = *SimpleMaterial;
	const DWORD Features = Binding.Features;
	if( bNewBinding )
	{
		if( Program->SimpleBaseSelect >= 0 )	{ GL.Uniform4fv(Program->SimpleBaseSelect,1,Reads.BaseSelect); }
		if( Program->SimpleBaseMode >= 0 )		{ GL.Uniform2fv(Program->SimpleBaseMode,1,Reads.BaseMode); }
		if( Program->SimpleTextureSecond >= 0 )	{ GL.Uniform1i(Program->SimpleTextureSecond,Reads.SecondUnit); }
		if( Program->SimpleSecondSelect >= 0 )	{ GL.Uniform4fv(Program->SimpleSecondSelect,1,Reads.SecondSelect); }
		if( Program->SimpleSecondMode >= 0 )	{ GL.Uniform2fv(Program->SimpleSecondMode,1,Reads.SecondMode); }
		if( Program->SimpleSecondTiling >= 0 )	{ GL.Uniform2fv(Program->SimpleSecondTiling,1,Reads.SecondTiling); }
		if( Program->SimpleTextureFactor >= 0 )	{ GL.Uniform1i(Program->SimpleTextureFactor,Reads.FactorUnit); }
		if( Program->SimpleFactorTiling >= 0 )	{ GL.Uniform2fv(Program->SimpleFactorTiling,1,Reads.FactorTiling); }
		if( Program->SimpleTextureAlpha >= 0 )	{ GL.Uniform1i(Program->SimpleTextureAlpha,Reads.AlphaUnit); }
		if( Program->SimpleAlphaTiling >= 0 )	{ GL.Uniform2fv(Program->SimpleAlphaTiling,1,Reads.AlphaTiling); }
		if( Program->SimpleTextureEmissiveMask >= 0 )	{ GL.Uniform1i(Program->SimpleTextureEmissiveMask,Reads.EmissiveMaskUnit); }
		if( Program->SimpleEmissiveMaskSelect >= 0 )	{ GL.Uniform4fv(Program->SimpleEmissiveMaskSelect,1,Reads.EmissiveMaskSelect); }
		if( Program->SimpleEmissiveMaskBias >= 0 )		{ GL.Uniform1f(Program->SimpleEmissiveMaskBias,Reads.EmissiveMaskBias); }
		if( Program->SimpleEmissiveMaskTiling >= 0 )	{ GL.Uniform2fv(Program->SimpleEmissiveMaskTiling,1,Reads.EmissiveMaskTiling); }
		if( Features & SF_EnvironmentCube )
		{
			// (all of the colour is the reflection's: amount one, no fresnel, the tint after the light)
			static const FLOAT Parameters[3] = { 1.0f, 0.0f, 1.0f }, One[3] = { 1.0f, 1.0f, 1.0f };
			if( Program->TextureEnvironment >= 0 )		{ GL.Uniform1i(Program->TextureEnvironment,Reads.EnvironmentUnit); }
			if( Program->EnvironmentParameters >= 0 )	{ GL.Uniform3fv(Program->EnvironmentParameters,1,Parameters); }
			if( Program->EnvironmentColorScale >= 0 )	{ GL.Uniform3fv(Program->EnvironmentColorScale,1,One); }
			if( Program->SimpleCubeAxes >= 0 )			{ GL.Uniform3fv(Program->SimpleCubeAxes,1,Material.CubeAxes); }
		}
	}

	// The colour's tint: after the light (the mobile shaders' colour multiply), or in the blend.
	FLOAT BaseTint[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	if( Binding.bFlat )
	{
		BaseTint[0] = Material.MeanColour[0]; BaseTint[1] = Material.MeanColour[1]; BaseTint[2] = Material.MeanColour[2];
	}
	else if( Features & (SF_UniformColor | SF_Blend) )
	{
		SimpleTintValue(Reads,STS_Base,PixelConstants,BaseTint);
		BaseTint[3] = 1.0f;
	}
	if( Features & SF_UniformColor )
	{
		SimpleUniform(Program->UniformMultiplyColor,Program->HeldTints[0],BaseTint,4,bNewBinding);
	}
	if( Material.bModulate && GSimplePostGradeDraw && !(Features & ~(SF_UniformColor | SF_BaseSelect)) )
	{
		// (a modulation after the grade is the final copy's to apply, to the graded frame; the texture is the one the
		// engine set on the base read's unit)
		const UBOOL bTexture = !Binding.bFlat && Material.Base.Texture != INDEX_NONE && Binding.BaseUnit >= 0;
		static const FLOAT Colour[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, ColourMode[2] = { 1.0f, 0.0f }, OneMode[2] = { 0.0f, 1.0f };
		PostGradeTexture = bTexture ? TraceUnitTexture[Binding.BaseUnit] : 0;
		appMemcpy(PostGradeSelect,(bTexture && (Features & SF_BaseSelect)) ? Reads.BaseSelect : Colour,sizeof(PostGradeSelect));
		appMemcpy(PostGradeMode,!bTexture ? OneMode : (Features & SF_BaseSelect) ? Reads.BaseMode : ColourMode,sizeof(PostGradeMode));
		appMemcpy(PostGradeTint,BaseTint,sizeof(PostGradeTint));
		PostGradeTint[3] = Material.bModulatePlusScene ? 1.0f : 0.0f;
		bPostGradePending = bPostGradeTaken = TRUE;
	}
	if( Features & SF_Blend )
	{
		FLOAT SecondTint[4], FactorTint[4];
		SimpleTintValue(Reads,STS_Second,PixelConstants,SecondTint);
		SimpleTintValue(Reads,STS_Factor,PixelConstants,FactorTint);
		SimpleUniform(Program->SimpleBaseTint,Program->HeldTints[1],BaseTint,3,bNewBinding);
		SimpleUniform(Program->SimpleSecondTint,Program->HeldTints[2],SecondTint,3,bNewBinding);
		// (the factor's tint scales its read: select and bias)
		if( SimpleUniformDiffers(Program->HeldTints[3],FactorTint,1) || bNewBinding )
		{
			const FLOAT Select[4] = { Reads.FactorSelect[0] * FactorTint[0], Reads.FactorSelect[1] * FactorTint[0], Reads.FactorSelect[2] * FactorTint[0], Reads.FactorSelect[3] * FactorTint[0] };
			if( Program->SimpleFactorSelect >= 0 )	{ GL.Uniform4fv(Program->SimpleFactorSelect,1,Select); }
			if( Program->SimpleFactorBias >= 0 )	{ GL.Uniform1f(Program->SimpleFactorBias,Reads.FactorBias * FactorTint[0]); }
		}
	}
	if( Features & (SF_AlphaSelect | SF_AlphaConstant) )
	{
		FLOAT AlphaTint[4];
		SimpleTintValue(Reads,STS_Alpha,PixelConstants,AlphaTint);
		if( SimpleUniformDiffers(Program->HeldTints[4],AlphaTint,1) || bNewBinding )
		{
			const FLOAT Select[4] = { Reads.AlphaSelect[0] * AlphaTint[0], Reads.AlphaSelect[1] * AlphaTint[0], Reads.AlphaSelect[2] * AlphaTint[0], Reads.AlphaSelect[3] * AlphaTint[0] };
			if( Program->SimpleAlphaSelect >= 0 )	{ GL.Uniform4fv(Program->SimpleAlphaSelect,1,Select); }
			if( Program->SimpleAlphaBias >= 0 )		{ GL.Uniform1f(Program->SimpleAlphaBias,Reads.AlphaBias * AlphaTint[0]); }
		}
	}
	if( Features & SF_AlphaShift )
	{
		// (the alpha read's offset: its constants and its live values' product, as the engine set them for this draw)
		FLOAT Shift[4];
		SimpleTintValue(Reads,STS_AlphaShift,PixelConstants,Shift);
		Shift[0] += Material.AlphaRead.Shift[0];
		Shift[1] += Material.AlphaRead.Shift[1];
		SimpleUniform(Program->SimpleAlphaShift,Program->HeldAlphaShift,Shift,2,bNewBinding);
	}
	if( Features & (SF_Emissive | SF_EmissiveConstant) )
	{
		// (the colour multiply comes after the emissive colour is added: the emissive tint is divided by it)
		FLOAT Emissive[4];
		SimpleTintValue(Reads,STS_Emissive,PixelConstants,Emissive);
		Emissive[3] = 1.0f;
		for( INT Channel=0; Channel<3 && (Features & SF_UniformColor); Channel++ )
		{
			Emissive[Channel] = Min(Emissive[Channel] / Max(BaseTint[Channel],1.0f / 16.0f),16.0f);
		}
		SimpleUniform(Program->ConstantEmissiveColor,Program->HeldTints[5],Emissive,4,bNewBinding);
	}
}

FOpenGLSimpleProgram* FSimpleGLDynamicRHI::PrepareSimpleProgram()
{
	FOpenGLBoundShaderState* State = CurrentBoundShaderState;
	FOpenGLVertexShader* VertexShader = State->VertexShader;
	FOpenGLPixelShader* PixelShader = State->PixelShader;
	if( !SimpleMaterial || !PixelShader || !VertexShader || PixelShader != SimplePixelShader || !(SimplePassFlags & SPF_BasePass) )
	{
		NumDrawsByReason[(SimpleMaterial && PixelShader && PixelShader == SimplePixelShader) ? SR_AnotherPass : SR_NotAMaterial]++;
		return NULL;
	}

	// What these shaders and this material resolve to is found once; the bytecode's hashes say that an address
	// still is the bound state it was.
	const QWORD Key = ((QWORD)(PTRINT)State << 32) ^ (QWORD)(PTRINT)SimpleMaterial;
	// (draws come sorted by their shaders: the binding of the draw before is the likeliest, and saves the look-up)
	static QWORD LastKey = 0;
	static FOpenGLSimpleBinding* LastBinding = NULL;
	static DWORD LastGeneration = 0;
	if( LastGeneration != BindingsGeneration )
	{
		// (the bindings were found again: the one of the draw before is gone)
		LastGeneration = BindingsGeneration;
		LastBinding = NULL;
	}
	FOpenGLSimpleBinding* Binding = (LastBinding && Key == LastKey) ? LastBinding : SimpleBindings.Find(Key);
	// (a binding whose program failed once finished is found again: without the fog, or left to the others)
	if( !Binding || Binding->VertexHash != VertexShader->CodeHash || Binding->PixelHash != PixelShader->CodeHash
	||	Binding->Material != SimpleMaterial || Binding->PassFlags != SimplePassFlags || (Binding->Program && Binding->Program->bFailed) )
	{
		FOpenGLSimpleBinding NewBinding;
		NewBinding.VertexHash = VertexShader->CodeHash;
		NewBinding.PixelHash = PixelShader->CodeHash;
		NewBinding.Material = SimpleMaterial;
		NewBinding.PassFlags = SimplePassFlags;
		static DWORD NextSerial = 0;
		NewBinding.Serial = ++NextSerial;
		ResolveSimpleBinding(NewBinding);
		Binding = &SimpleBindings.Set(Key,NewBinding);
	}
	LastKey = Key;
	LastBinding = Binding;
	FOpenGLSimpleProgram* Program = Binding->Program;
	if( !Program )
	{
		NumDrawsByReason[Binding->Reason < SR_Count ? Binding->Reason : SR_Inputs]++;
		return NULL;
	}
	const FSimpleMaterialInfo& Material = *SimpleMaterial;
	DWORD Features = Binding->Features;
	// A primitive in a light environment: the environment's representative light and its sky light (the base pass's,
	// none where it has none); the program is made at the first such draw, and one that fails leaves the draw as before.
	const UBOOL bEnvironment = bBaseLightHeard && bBaseLightEnvironment && Binding->EnvironmentFeatures;
	if( bEnvironment )
	{
		if( !Binding->EnvironmentProgram )
		{
			Binding->EnvironmentProgram = FindOrBuildSimpleProgram(Binding->EnvironmentFeatures);
			NoteSimpleProgramMet(PixelShader->CodeHash,Binding->EnvironmentFeatures);
		}
		if( SimpleLinkReady(Binding->EnvironmentProgram) )
		{
			Program = Binding->EnvironmentProgram;
			Features = Binding->EnvironmentFeatures;
		}
		else if( !Binding->EnvironmentProgram->bFailed )
		{
			return NULL;
		}
	}
	// (a program still pending: the draw is left out, bSimpleDrawPending; one that failed just now: found again at the next draw)
	if( !SimpleLinkReady(Program) )
	{
		return NULL;
	}
	if( CurrentProgram != Program->Program )
	{
		GL.UseProgram(Program->Program);
		CurrentProgram = Program->Program;
	}

	// The transforms. A register holds a row of the engine's matrix: as a column of an OpenGL matrix that is the
	// matrix the mobile shader multiplies a column vector with (LocalToWorld); LocalToProjection it multiplies
	// from the other side.
	const FLOAT* World = VertexConstants[Binding->LocalToWorld];
	const FLOAT* ViewProjection = VertexConstants[VSR_ViewProjMatrix];
	if( Program->LocalToWorld >= 0 )
	{
		GL.UniformMatrix4fv(Program->LocalToWorld,1,GL_FALSE,World);
	}
	// (a call into the context costs more than comparing sixteen floats, in a browser many times more: what a
	// program already holds is not set again)
	const UBOOL bNewBinding = Program->UniformsOfBinding != Binding->Serial;
	Program->UniformsOfBinding = Binding->Serial;
	if( Program->ViewProjection >= 0 && SimpleUniformDiffers(Program->HeldViewProjection,ViewProjection,16) )
	{
		GL.UniformMatrix4fv(Program->ViewProjection,1,GL_FALSE,ViewProjection);
	}
	if( Program->LocalToProjection >= 0 )
	{
		FLOAT Product[16];
		SimpleLocalToProjection(World,ViewProjection,Product);
		GL.UniformMatrix4fv(Program->LocalToProjection,1,GL_FALSE,Product);
	}
	if( Program->LocalToWorldRotation >= 0 )
	{
		const FLOAT Rotation[9] = { World[0], World[1], World[2], World[4], World[5], World[6], World[8], World[9], World[10] };
		GL.UniformMatrix3fv(Program->LocalToWorldRotation,1,GL_FALSE,Rotation);
	}
	const FSimpleMaterialReads& Reads = Binding->Reads;
	if( Program->TextureTransform >= 0 && bNewBinding )
	{
		const FLOAT Transform[9] = { Reads.BaseTiling[0], 0.0f, 0.0f, 0.0f, Reads.BaseTiling[1], 0.0f, 0.0f, 0.0f, 1.0f };
		GL.UniformMatrix3fv(Program->TextureTransform,1,GL_FALSE,Transform);
	}
	if( Program->PosFix >= 0 && SimpleUniformDiffers(Program->HeldPosFix,PosFix,4) )
	{
		GL.Uniform4fv(Program->PosFix,1,PosFix);
	}
	if( Program->AlphaTestRef >= 0 && bNewBinding )
	{
		GL.Uniform1f(Program->AlphaTestRef,1.0f / 3.0f);
	}
	if( (Features & SF_Skinned) && Program->BoneMatrices >= 0 )
	{
		GL.Uniform4fv(Program->BoneMatrices,Binding->NumBoneRegisters,VertexConstants[Binding->BoneMatrices]);
	}

	// Lighting.
	if( Features & SF_LightMap )
	{
		if( Program->LightmapCoordinateScaleBias >= 0 && SimpleUniformDiffers(Program->HeldLightMapScaleBias,VertexConstants[Binding->LightMapCoordinateScaleBias],4) )
		{
			GL.Uniform4fv(Program->LightmapCoordinateScaleBias,1,VertexConstants[Binding->LightMapCoordinateScaleBias]);
		}
		if( Program->LightMapScale >= 0 && SimpleUniformDiffers(Program->HeldLightMapScale,PixelConstants[Binding->LightMapScale],4) )
		{
			GL.Uniform4fv(Program->LightMapScale,1,PixelConstants[Binding->LightMapScale]);
		}
		if( Program->TextureLightmap >= 0 && bNewBinding )
		{
			GL.Uniform1i(Program->TextureLightmap,Binding->LightMapUnit);
		}
		if( Features & SF_DirectionalLightMap )
		{
			// (the second and third textures on the units after the first, their scales in the registers after its)
			if( bNewBinding )
			{
				if( Program->SimpleLightmap1 >= 0 )	{ GL.Uniform1i(Program->SimpleLightmap1,Binding->LightMapUnit + 1); }
				if( Program->SimpleLightmap2 >= 0 )	{ GL.Uniform1i(Program->SimpleLightmap2,Binding->LightMapUnit + 2); }
			}
			if( Program->SimpleLightMapScales >= 0 )
			{
				GL.Uniform4fv(Program->SimpleLightMapScales,2,PixelConstants[Binding->LightMapScale + 1]);
			}
		}
	}
	else if( (Features & SF_VertexLightMap) && Program->LightMapScale >= 0 )
	{
		if( SimpleUniformDiffers(Program->HeldLightMapScale,VertexConstants[Binding->LightMapScale],4) )
		{
			GL.Uniform4fv(Program->LightMapScale,1,VertexConstants[Binding->LightMapScale]);
		}
	}
	else if( Features & SF_SkyLight )
	{
		// (-1: no sky light of the pass's own)
		const FLOAT* Upper = Binding->UpperSkyColor >= 0 ? PixelConstants[Binding->UpperSkyColor] : GSimpleNoSkyLight;
		const FLOAT* Lower = Binding->LowerSkyColor >= 0 ? PixelConstants[Binding->LowerSkyColor] : GSimpleNoSkyLight;
		if( Program->UpperSkyColor >= 0 && SimpleUniformDiffers(Program->HeldUpperSky,Upper,4) )
		{
			GL.Uniform4fv(Program->UpperSkyColor,1,Upper);
		}
		if( Program->LowerSkyColor >= 0 && SimpleUniformDiffers(Program->HeldLowerSky,Lower,4) )
		{
			GL.Uniform4fv(Program->LowerSkyColor,1,Lower);
		}
		if( Features & SF_EnvironmentLight )
		{
			if( Program->DirectionalLightColor >= 0 && SimpleUniformDiffers(Program->HeldLightColor,BaseLightColor,4) )
			{
				GL.Uniform4fv(Program->DirectionalLightColor,1,BaseLightColor);
			}
			if( Program->LightDirectionAndbDirectional >= 0 && SimpleUniformDiffers(Program->HeldLightDirection,BaseLightDirection,4) )
			{
				GL.Uniform4fv(Program->LightDirectionAndbDirectional,1,BaseLightDirection);
			}
		}
	}

	// -simplelog: the light a skeletal mesh's or a light environment's draw takes, at its material's first such draw and
	// then at most every half a minute (a dynamic mesh's draw makes a bound shader state, and a binding, anew).
	static const UBOOL bLogLight = ParseParam(appCmdLine(),TEXT("simplelog"));
	static TMap<QWORD,DOUBLE> LightLogged;
	const QWORD LightLogKey = (QWORD)(PTRINT)SimpleMaterial * 2 + ((Features & SF_EnvironmentLight) ? 1 : 0);
	const DOUBLE* LastLogged = bLogLight && (Features & (SF_Skinned | SF_EnvironmentLight)) ? LightLogged.Find(LightLogKey) : NULL;
	if( bLogLight && (Features & (SF_Skinned | SF_EnvironmentLight)) && (!LastLogged || appSeconds() - *LastLogged > 30.0) )
	{
		LightLogged.Set(LightLogKey,appSeconds());
		const FLOAT* Upper = (Features & SF_SkyLight) && Binding->UpperSkyColor >= 0 ? PixelConstants[Binding->UpperSkyColor] : GSimpleNoSkyLight;
		const FLOAT* Lower = (Features & SF_SkyLight) && Binding->LowerSkyColor >= 0 ? PixelConstants[Binding->LowerSkyColor] : GSimpleNoSkyLight;
		if( Features & SF_EnvironmentLight )
		{
			debugf(TEXT("Simple light %s%s: its light environment's light %.3f %.3f %.3f from %.2f %.2f %.2f, sky %.3f %.3f %.3f over %.3f %.3f %.3f"),Material.Name,
				(Features & SF_Skinned) ? TEXT(" (skeletal)") : TEXT(""),BaseLightColor[0],BaseLightColor[1],BaseLightColor[2],BaseLightDirection[0],BaseLightDirection[1],BaseLightDirection[2],
				Upper[0],Upper[1],Upper[2],Lower[0],Lower[1],Lower[2]);
		}
		else
		{
			const TCHAR* Environment = (bBaseLightHeard && bBaseLightEnvironment) ? TEXT("in a light environment whose light it does not take") : TEXT("no light environment");
			debugf(TEXT("Simple light %s (skeletal): %s"),Material.Name,Material.bUnlit ? TEXT("an unlit material")
				: (Features & SF_SkyLight) ? *FString::Printf(TEXT("%s, sky %.3f %.3f %.3f over %.3f %.3f %.3f"),Environment,Upper[0],Upper[1],Upper[2],Lower[0],Lower[1],Lower[2])
				: (Features & (SF_LightMap | SF_VertexLightMap)) ? TEXT("a light map") : *FString::Printf(TEXT("%s, no light: its texture's brightness"),Environment));
		}
	}

	// A colour or a second term that is no texture's: the white texture on the unit found for it; a base texture the
	// material's base pass reads nowhere, on its own unit.
	BindSimpleWhite(Binding->WhiteUnit);
	BindSimpleOwnBase(Binding->OwnBaseUnit);
	PrepareSimpleMaterial(Program,*Binding,bNewBinding);

	// A decal's projection: HLSL's mul(M,v) with M's registers as the matrix's columns.
	if( Features & SF_Decal )
	{
		if( Program->DecalMatrix >= 0 )		{ GL.UniformMatrix4fv(Program->DecalMatrix,1,GL_FALSE,VertexConstants[Binding->BoneToDecal]); }
		if( Program->DecalLocation >= 0 )	{ GL.Uniform3fv(Program->DecalLocation,1,VertexConstants[Binding->DecalLocation]); }
		if( Program->DecalOffset >= 0 )		{ GL.Uniform2fv(Program->DecalOffset,1,VertexConstants[Binding->DecalOffset]); }
	}

	// The level's height fog, its heights from the camera.
	if( Features & SF_HeightFog )
	{
		const FLOAT* Camera = VertexConstants[Binding->CameraPosition];
		FLOAT MinHeight[4], MaxHeight[4];
		for( INT Layer=0; Layer<4; Layer++ )
		{
			MinHeight[Layer] = HeightFog[3][Layer] - Camera[2];
			MaxHeight[Layer] = HeightFog[4][Layer] - Camera[2];
		}
		if( Program->FogDistanceScale >= 0 )		{ GL.Uniform4fv(Program->FogDistanceScale,1,HeightFog[0]); }
		if( Program->FogExtinctionDistance >= 0 )	{ GL.Uniform4fv(Program->FogExtinctionDistance,1,HeightFog[1]); }
		if( Program->FogStartDistance >= 0 )		{ GL.Uniform4fv(Program->FogStartDistance,1,HeightFog[2]); }
		if( Program->FogMinHeight >= 0 )			{ GL.Uniform4fv(Program->FogMinHeight,1,MinHeight); }
		if( Program->FogMaxHeight >= 0 )			{ GL.Uniform4fv(Program->FogMaxHeight,1,MaxHeight); }
		if( Program->FogInScattering >= 0 )			{ GL.Uniform4fv(Program->FogInScattering,4,HeightFog[5]); }
		if( Program->FogCameraPosition >= 0 )		{ GL.Uniform3fv(Program->FogCameraPosition,1,Camera); }
	}

	// The textures stay on the units the engine bound them to: the mobile samplers read those units.
	if( Program->TextureBase >= 0 && bNewBinding )
	{
		GL.Uniform1i(Program->TextureBase,Binding->BaseUnit);
	}
	if( (Features & (SF_AlphaFromMask | SF_SecondOnUV1 | SF_FactorOnUV1)) && Program->TextureMask >= 0 && bNewBinding )
	{
		GL.Uniform1i(Program->TextureMask,Binding->MaskUnit);
	}
	if( (Features & SF_Emissive) && Program->TextureEmissive >= 0 && bNewBinding )
	{
		GL.Uniform1i(Program->TextureEmissive,Binding->EmissiveUnit);
	}
	NumSimpleDraws++;
	return Program;
}

/*-----------------------------------------------------------------------------
	Programs written by hand, for the engine's shaders that are no material's.

	The renderer's own session has no translated shaders, so what is not a mesh's base pass needs a program too. Each
	is GLSL ES 1.00 that says what the engine's HLSL says, with uniforms named as the HLSL's constants: they are
	fed from the registers the Direct3D constant tables give those names (a mat4 from four registers, its columns:
	HLSL's mul(M,v) is M * v here), samplers from the units. "vs_" or "ps_" before a name asks for that stage's
	constant where both shaders have one. Attributes are named by usage (in_Position, in_Color0, in_TexCoord0...).
-----------------------------------------------------------------------------*/

struct FSimpleNamedSource
{
	const TCHAR* VertexType;
	const TCHAR* PixelType;
	const ANSICHAR* VertexText;
	const ANSICHAR* PixelText;
};

// The canvas: tiles, text, lines.
static const ANSICHAR GSimpleElementVertexText[] =
	"attribute vec4 in_Position;\nattribute vec2 in_TexCoord0;\nattribute vec4 in_Color0;\n"
	"uniform mat4 Transform;\nvarying vec2 v_TexCoord;\nvarying vec4 v_Color;\n"
	"void Main()\n{\n\tgl_Position = Transform * in_Position;\n\tv_TexCoord = in_TexCoord0;\n\tv_Color = in_Color0;\n}\n";
static const ANSICHAR GSimpleElementPixelText[] =
	"uniform sampler2D Texture;\nvarying vec2 v_TexCoord;\nvarying vec4 v_Color;\n"
	"void main()\n{\n\tgl_FragColor = texture2D(Texture, v_TexCoord) * v_Color;\n}\n";
static const ANSICHAR GSimpleElementGammaPixelText[] =
	"uniform sampler2D Texture;\nuniform float Gamma;\nvarying vec2 v_TexCoord;\nvarying vec4 v_Color;\n"
	"void main()\n{\n\tvec4 Color = texture2D(Texture, v_TexCoord) * v_Color;\n"
	"\tif( Gamma != 1.0 ) { Color.rgb = pow(clamp(Color.rgb, 0.0, 1.0), vec3(Gamma)); }\n\tgl_FragColor = Color;\n}\n";
static const ANSICHAR GSimpleElementMaskedGammaPixelText[] =
	"uniform sampler2D Texture;\nuniform float Gamma;\nuniform float ClipRef;\nvarying vec2 v_TexCoord;\nvarying vec4 v_Color;\n"
	"void main()\n{\n\tvec4 Base = texture2D(Texture, v_TexCoord);\n\tif( Base.a - ClipRef < 0.0 ) { discard; }\n\tvec4 Color = Base * v_Color;\n"
	"\tif( Gamma != 1.0 ) { Color.rgb = pow(clamp(Color.rgb, 0.0, 1.0), vec3(Gamma)); }\n\tgl_FragColor = Color;\n}\n";

// The copy that ends a frame: the scene's colour, scaled, under the overlay colour, to the display's gamma.
static const ANSICHAR GGammaCorrectionVertexText[] =
	"attribute vec4 in_Position;\nattribute vec2 in_TexCoord0;\nvarying vec2 v_TexCoord;\n"
	"void Main()\n{\n\tgl_Position = in_Position;\n\tv_TexCoord = in_TexCoord0;\n}\n";
static const ANSICHAR GGammaCorrectionPixelText[] =
	"uniform sampler2D SceneColorTexture;\nuniform vec3 ColorScale;\nuniform vec4 OverlayColor;\nuniform float InverseGamma;\nvarying vec2 v_TexCoord;\n"
	"void main()\n{\n\tvec3 Linear = mix(texture2D(SceneColorTexture, v_TexCoord).rgb * ColorScale, OverlayColor.rgb, OverlayColor.a);\n"
	"\tgl_FragColor = vec4(pow(clamp(Linear, 0.0, 1.0), vec3(InverseGamma)), 1.0);\n}\n";
/** The final copy with the view's scene colour grade, as retail's post-process grades: pow(saturate(C - Shadows) / HighLights, MidTones), then desaturated. */
static const ANSICHAR GGammaGradePixelText[] =
	"uniform sampler2D SceneColorTexture;\nuniform vec3 ColorScale;\nuniform vec4 OverlayColor;\nuniform float InverseGamma;\nvarying vec2 v_TexCoord;\n"
	"uniform vec4 GradeShadows;\nuniform vec4 GradeInverseHighLights;\nuniform vec4 GradeMidTones;\nuniform float GradeDesaturation;\n"
	"void main()\n{\n\tvec3 Linear = mix(texture2D(SceneColorTexture, v_TexCoord).rgb * ColorScale, OverlayColor.rgb, OverlayColor.a);\n"
	"\tLinear = pow(clamp(Linear - GradeShadows.rgb, 0.0, 1.0) * GradeInverseHighLights.rgb, GradeMidTones.rgb);\n"
	"\tLinear = mix(Linear, vec3(dot(Linear, vec3(0.3, 0.59, 0.11))), GradeDesaturation);\n"
	"\tgl_FragColor = vec4(pow(clamp(Linear, 0.0, 1.0), vec3(InverseGamma)), 1.0);\n}\n";

// Particles: the engine's sprite, sprite with sub-images and beam or trail vertex factories, with a material's
// base texture times the particle's colour. Alpha is the base texture's, or the mask texture's red.
#define SIMPLE_PARTICLE_COMMON \
	"attribute vec4 in_Position;\nattribute vec4 in_Normal;\nattribute vec3 in_Tangent;\nattribute vec2 in_TexCoord0;\nattribute float in_BlendWeight;\n" \
	"uniform mat4 ViewProjectionMatrix;\nuniform mat4 LocalToWorld;\nvarying vec4 v_TexCoord;\nvarying vec4 v_Color;\nvarying float v_Blend;\n"
#define SIMPLE_SPRITE_TANGENTS \
	"uniform vec4 CameraWorldPosition;\nuniform vec4 CameraRight;\nuniform vec4 CameraUp;\nuniform float AxisRotationVectorSourceIndex;\n" \
	"uniform vec4 AxisRotationVectors[2];\nuniform vec3 ParticleUpRightResultScalars;\n" \
	"vec3 SafeNormalize(vec3 V) { return V / sqrt(max(dot(V, V), 0.01)); }\n" \
	"vec4 SpritePosition(vec2 Corner)\n{\n" \
	"\tvec4 Position = LocalToWorld * in_Position;\n\tvec4 OldPosition = LocalToWorld * in_Normal;\n" \
	"\tvec3 CameraDirection = SafeNormalize(CameraWorldPosition.xyz - Position.xyz);\n\tvec3 ParticleDirection = SafeNormalize(Position.xyz - OldPosition.xyz);\n" \
	"\tfloat S = sin(in_BlendWeight);\n\tfloat C = cos(in_BlendWeight);\n" \
	"\tvec4 RightRotated = (-1.0 * C * CameraUp) + (S * CameraRight);\n\tvec4 UpRotated = (S * CameraUp) + (C * CameraRight);\n" \
	"\tvec4 RightVelocity = vec4(SafeNormalize(cross(CameraDirection, ParticleDirection)), 0.0);\n\tvec4 UpVelocity = vec4(-ParticleDirection, 0.0);\n" \
	"\tbool bSecond = AxisRotationVectorSourceIndex > 0.5;\n\tvec4 AxisSource = bSecond ? AxisRotationVectors[1] : AxisRotationVectors[0];\n" \
	"\tvec4 AxisCalculation = vec4(SafeNormalize(cross(CameraDirection, AxisSource.xyz)), 0.0) * AxisSource.w;\n" \
	"\tvec4 Axis0 = bSecond ? AxisCalculation : AxisSource;\n\tvec4 Axis1 = bSecond ? AxisSource : AxisCalculation;\n\tAxis0.w = 0.0;\n\tAxis1.w = 0.0;\n" \
	"\tvec4 Right = RightRotated * ParticleUpRightResultScalars.x + RightVelocity * ParticleUpRightResultScalars.y + Axis0 * ParticleUpRightResultScalars.z;\n" \
	"\tvec4 Up = UpRotated * ParticleUpRightResultScalars.x + UpVelocity * ParticleUpRightResultScalars.y + Axis1 * ParticleUpRightResultScalars.z;\n" \
	"\treturn Position + in_Tangent.x * (Corner.x - 0.5) * Right + in_Tangent.y * (Corner.y - 0.5) * Up;\n}\n"
static const ANSICHAR GSpriteVertexText[] =
	SIMPLE_PARTICLE_COMMON "attribute vec4 in_TexCoord1;\n" SIMPLE_SPRITE_TANGENTS
	"void Main()\n{\n\tgl_Position = ViewProjectionMatrix * SpritePosition(in_TexCoord0);\n\tv_TexCoord = in_TexCoord0.xyxy;\n\tv_Color = in_TexCoord1;\n\tv_Blend = 0.0;\n}\n";
static const ANSICHAR GSubUVSpriteVertexText[] =
	SIMPLE_PARTICLE_COMMON "attribute vec2 in_TexCoord1;\nattribute vec4 in_TexCoord2;\nattribute vec4 in_TexCoord3;\n" SIMPLE_SPRITE_TANGENTS
	"void Main()\n{\n\tgl_Position = ViewProjectionMatrix * SpritePosition(in_TexCoord2.zw);\n\tv_TexCoord = vec4(in_TexCoord0, in_TexCoord1);\n\tv_Color = in_TexCoord3;\n\tv_Blend = in_TexCoord2.x;\n}\n";
static const ANSICHAR GBeamTrailVertexText[] =
	SIMPLE_PARTICLE_COMMON "attribute vec4 in_TexCoord1;\n"
	"void Main()\n{\n\tgl_Position = ViewProjectionMatrix * (LocalToWorld * in_Position);\n\tv_TexCoord = in_TexCoord0.xyxy;\n\tv_Color = in_TexCoord1;\n\tv_Blend = 0.0;\n}\n";
static const ANSICHAR GParticlePixelText[] =
	"uniform sampler2D TextureBase;\nuniform sampler2D TextureMask;\nuniform float u_alpharef;\nuniform float u_maskalpha;\n"
	"varying vec4 v_TexCoord;\nvarying vec4 v_Color;\nvarying float v_Blend;\n"
	"void main()\n{\n\tvec4 Base = mix(texture2D(TextureBase, v_TexCoord.xy), texture2D(TextureBase, v_TexCoord.zw), v_Blend);\n"
	"\tBase.a = mix(Base.a, texture2D(TextureMask, v_TexCoord.xy).r, u_maskalpha);\n"
	"\tvec4 Color = Base * v_Color;\n\tif( Color.a < u_alpharef ) { discard; }\n\tgl_FragColor = Color;\n}\n";

// Terrain: the engine's terrain vertex factory (TerrainVertexFactory.usf, without its morphing between tessellation
// levels), and the layers its material adds up: each a base texture mapped over the terrain's plane, times a
// channel of a weight map, all of it times the light map: its simple texture, or its three directional ones
// weighed as at the flat normal (u_lit 2).
static const ANSICHAR GTerrainVertexText[] =
	"attribute vec4 in_Position;\n"
	"uniform mat4 ViewProjectionMatrix;\nuniform mat4 LocalToWorld;\nuniform vec4 InvMaxTesselationLevel_ZScale;\nuniform vec4 InvTerrainSize_SectionBase;\n"
	"uniform vec4 LightMapCoordinateScaleBias;\nuniform vec4 ShadowCoordinateScaleBias;\n"
	"varying vec3 v_Local;\nvarying vec2 v_Weight;\nvarying vec2 v_LightMap;\n"
	"void Main()\n{\n"
	"\tvec3 Local = vec3(in_Position.xy * InvMaxTesselationLevel_ZScale.x, (-32768.0 + in_Position.z + 256.0 * in_Position.w) * InvMaxTesselationLevel_ZScale.y);\n"
	"\tv_Local = vec3(InvTerrainSize_SectionBase.zw, 0.0) + Local;\n"
	"\tv_Weight = (v_Local.xy + 0.5) * InvTerrainSize_SectionBase.xy;\n"
	"\tv_LightMap = (Local.xy * LightMapCoordinateScaleBias.xy + LightMapCoordinateScaleBias.wz) * ShadowCoordinateScaleBias.xy + ShadowCoordinateScaleBias.wz;\n"
	"\tgl_Position = ViewProjectionMatrix * (LocalToWorld * vec4(Local, 1.0));\n}\n";
static const ANSICHAR GTerrainPixelText[] =
	"uniform sampler2D TextureBase0;\nuniform sampler2D TextureBase1;\nuniform sampler2D TextureBase2;\nuniform sampler2D TextureBase3;\n"
	"uniform sampler2D TextureWeight0;\nuniform sampler2D TextureWeight1;\nuniform sampler2D TextureWeight2;\nuniform sampler2D TextureWeight3;\n"
	"uniform sampler2D LightMapTextures;\nuniform sampler2D TextureLightMap1;\nuniform sampler2D TextureLightMap2;\nuniform vec4 LightMapScale[3];\nuniform float u_lit;\n"
	"uniform vec4 u_weightmask[4];\nuniform vec4 u_layermap[4];\nuniform vec4 u_layerpan[4];\n"
	"varying vec3 v_Local;\nvarying vec2 v_Weight;\nvarying vec2 v_LightMap;\n"
	"vec3 Layer(sampler2D Base, sampler2D Weight, vec4 Mask, vec4 Map, vec4 Pan)\n{\n"
	"\tvec2 P = Pan.z < 0.5 ? v_Local.xy : (Pan.z < 1.5 ? v_Local.xz : v_Local.yz);\n"
	"\tvec2 UV = vec2(dot(P, Map.xy), dot(P, Map.zw)) + Pan.xy;\n"
	"\treturn texture2D(Base, UV).rgb * (Pan.w + dot(texture2D(Weight, v_Weight), Mask));\n}\n"
	"void main()\n{\n"
	"\tvec3 Color = Layer(TextureBase0, TextureWeight0, u_weightmask[0], u_layermap[0], u_layerpan[0])\n"
	"\t\t+ Layer(TextureBase1, TextureWeight1, u_weightmask[1], u_layermap[1], u_layerpan[1])\n"
	"\t\t+ Layer(TextureBase2, TextureWeight2, u_weightmask[2], u_layermap[2], u_layerpan[2])\n"
	"\t\t+ Layer(TextureBase3, TextureWeight3, u_weightmask[3], u_layermap[3], u_layerpan[3]);\n"
	"\tvec3 Light = texture2D(LightMapTextures, v_LightMap).rgb * LightMapScale[0].rgb;\n"
	"\tif( u_lit > 1.5 ) { Light = (Light + texture2D(TextureLightMap1, v_LightMap).rgb * LightMapScale[1].rgb + texture2D(TextureLightMap2, v_LightMap).rgb * LightMapScale[2].rgb) * (1.0 / 3.0); }\n"
	"\tgl_FragColor = vec4(Color * mix(vec3(1.0), Light, min(u_lit, 1.0)), 1.0);\n}\n";

// Foliage: a mesh's vertices with their instance's place and axes beside them (FoliageVertexFactory.usf), lit by
// the light map in its vertex stream; the pixel shader is the particles' (base texture times a colour).
static const ANSICHAR GFoliageVertexText[] =
	"attribute vec4 in_Position;\nattribute vec2 in_TexCoord0;\nattribute vec3 in_TexCoord1;\nattribute vec3 in_TexCoord2;\nattribute vec3 in_TexCoord3;\n"
	"attribute vec3 in_TexCoord4;\nattribute vec4 in_TexCoord5;\n"
	"uniform mat4 ViewProjectionMatrix;\nuniform vec4 LightMapScale;\nuniform float u_lit;\n"
	"varying vec4 v_TexCoord;\nvarying vec4 v_Color;\nvarying float v_Blend;\n"
	"void Main()\n{\n"
	"\tvec3 World = in_TexCoord1 + in_TexCoord2 * in_Position.x + in_TexCoord3 * in_Position.y + in_TexCoord4 * in_Position.z;\n"
	"\tgl_Position = ViewProjectionMatrix * vec4(World, 1.0);\n\tv_TexCoord = in_TexCoord0.xyxy;\n"
	"\tvec3 Stored = mix(in_TexCoord5.rgb, in_TexCoord5.bgr, u_bgra.z);\n"
	"\tv_Color = vec4(mix(vec3(1.0), pow(Stored, vec3(2.2)) * LightMapScale.rgb, u_lit), 1.0);\n\tv_Blend = 0.0;\n}\n";

// Trees: the engine's SpeedTree vertex factories (SpeedTree*VertexFactory.usf). Branches and fronds move with the
// wind as there; a leaf card faces the camera and a leaf mesh sits at its place, both without the rocking and
// the turn each leaf has there; a billboard is the far tree's picture, cut by its fade value. All lit by the
// light map in the vertex stream.
#define SIMPLE_TREE_COMMON \
	"attribute vec4 in_Position;\nattribute vec4 in_BlendIndices;\nattribute vec4 in_TexCoord5;\n" \
	"uniform mat4 ViewProjectionMatrix;\nuniform mat4 LocalToWorld;\nuniform mat4 RotationOnlyMatrix;\nuniform mat4 WindMatrices[3];\nuniform float WindMatrixOffset;\n" \
	"uniform vec4 LightMapScale;\nuniform float u_lit;\nuniform float u_alpharef;\n" \
	"varying vec2 v_TexCoord;\nvarying vec3 v_Light;\nvarying float v_Clip;\n" \
	"float Modulate(float X, float Y) { return X - float(int(X / Y)) * Y; }\n" \
	"vec4 WindEffect(vec4 Position, vec4 WindInfo)\n{\n" \
	"\tint First = int(Modulate(WindInfo.x + WindMatrixOffset, 3.0));\n\tint Second = int(Modulate(WindInfo.z + WindMatrixOffset, 3.0));\n" \
	"\tvec4 Rotated = Position * RotationOnlyMatrix;\n" \
	"\tvec4 Blown = mix(Rotated, Rotated * WindMatrices[First], WindInfo.y);\n" \
	"\treturn mix(Blown, Blown * WindMatrices[Second], WindInfo.w);\n}\n" \
	"void Light()\n{\n\tvec3 Stored = mix(in_TexCoord5.rgb, in_TexCoord5.bgr, u_bgra.z);\n" \
	"\tv_Light = mix(vec3(1.0), pow(Stored, vec3(2.2)) * LightMapScale.rgb, u_lit);\n\tv_Clip = u_alpharef;\n}\n"
static const ANSICHAR GTreeBranchVertexText[] =
	SIMPLE_TREE_COMMON "attribute vec2 in_TexCoord0;\n"
	"void Main()\n{\n\tgl_Position = ViewProjectionMatrix * (LocalToWorld * WindEffect(in_Position, in_BlendIndices));\n\tv_TexCoord = in_TexCoord0;\n\tLight();\n}\n";
static const ANSICHAR GTreeLeafCardVertexText[] =
	SIMPLE_TREE_COMMON "attribute vec4 in_TexCoord0;\nattribute vec4 in_TexCoord1;\nattribute vec2 in_TexCoord2;\nuniform mat4 CameraAlignMatrix;\n"
	"void Main()\n{\n\tvec4 Origin = WindEffect(in_Position, in_BlendIndices);\n"
	"\tvec3 Unit = vec3((in_TexCoord1.w < 0.5 || in_TexCoord1.w > 2.5) ? 0.5 : -0.5, in_TexCoord1.w < 1.5 ? 0.5 : -0.5, 0.0);\n"
	"\tvec3 Corner = (Unit + vec3(0.0, in_TexCoord0.zw)) * in_TexCoord0.xxy;\n"
	"\tCorner = mat3(CameraAlignMatrix[0].xyz, CameraAlignMatrix[1].xyz, CameraAlignMatrix[2].xyz) * Corner;\n"
	"\tgl_Position = ViewProjectionMatrix * (LocalToWorld * vec4(Origin.xyz + Corner, 1.0));\n\tv_TexCoord = in_TexCoord2;\n\tLight();\n}\n";
static const ANSICHAR GTreeLeafMeshVertexText[] =
	SIMPLE_TREE_COMMON "attribute vec4 in_TexCoord0;\nattribute vec2 in_TexCoord3;\n"
	"void Main()\n{\n\tvec4 Origin = WindEffect(in_Position, in_BlendIndices);\n"
	"\tgl_Position = ViewProjectionMatrix * (LocalToWorld * vec4(Origin.xyz + in_TexCoord0.xyz, 1.0));\n\tv_TexCoord = in_TexCoord3;\n\tLight();\n}\n";
static const ANSICHAR GTreeBillboardVertexText[] =
	"attribute vec4 in_Position;\nattribute vec2 in_TexCoord0;\nattribute float in_TexCoord1;\nattribute float in_TexCoord2;\nattribute vec4 in_TexCoord5;\n"
	"uniform mat4 ViewProjectionMatrix;\nuniform mat4 LocalToWorld;\nuniform mat4 RotationOnlyMatrix;\nuniform mat4 ViewToLocal;\n"
	"uniform vec4 TextureCoordinateScaleBias[3];\nuniform vec4 BillboardMaskClipValues[3];\nuniform vec4 LightMapScale;\nuniform float u_lit;\nuniform float u_alpharef;\n"
	"varying vec2 v_TexCoord;\nvarying vec3 v_Light;\nvarying float v_Clip;\n"
	"void Main()\n{\n\tvec3 Position = in_Position.xyz;\n"
	"\tif( in_TexCoord1 > 0.0 )\n\t{\n\t\tvec3 CameraZ = (ViewToLocal * vec4(0.0, 0.0, 1.0, 0.0)).xyz;\n\t\tvec3 Up = vec3(0.0, 0.0, 1.0);\n"
	"\t\tvec3 Right = normalize(cross(Up, CameraZ));\n\t\tPosition = Right * in_Position.y + Up * in_Position.z + CameraZ * in_Position.x;\n\t}\n"
	"\tgl_Position = ViewProjectionMatrix * (LocalToWorld * (vec4(Position, 1.0) * RotationOnlyMatrix));\n"
	"\tint Index = int(min(floor(in_TexCoord2), 2.0));\n"
	"\tv_TexCoord = TextureCoordinateScaleBias[Index].wz + TextureCoordinateScaleBias[Index].xy * in_TexCoord0;\n"
	"\tvec3 Stored = mix(in_TexCoord5.rgb, in_TexCoord5.bgr, u_bgra.z);\n"
	"\tv_Light = mix(vec3(1.0), pow(Stored, vec3(2.2)) * LightMapScale.rgb, u_lit);\n"
	"\tv_Clip = max(u_alpharef, BillboardMaskClipValues[Index].x);\n}\n";
static const ANSICHAR GTreePixelText[] =
	"uniform sampler2D TextureBase;\nvarying vec2 v_TexCoord;\nvarying vec3 v_Light;\nvarying float v_Clip;\n"
	"void main()\n{\n\tvec4 Base = texture2D(TextureBase, v_TexCoord);\n\tif( Base.a < v_Clip ) { discard; }\n\tgl_FragColor = vec4(Base.rgb * v_Light, 1.0);\n}\n";

// A dynamic light's pass on a mesh of the local vertex factory, for a light without static shadowing: what
// PointLightPixelShader.usf and SpotLightPixelShader.usf say for the simplest of materials (its base texture as the
// diffuse colour, the mesh's own normal): the light's colour times the angle to it and its radial falloff, and a
// spot light's cone. Added to what the base pass drew, in the blend state the engine set.
static const ANSICHAR GLightVertexText[] =
	"attribute vec4 in_Position;\nattribute vec4 in_Normal;\nattribute vec2 in_TexCoord0;\n"
	"uniform mat4 LocalToWorld;\nuniform mat4 u_localtoprojection;\nuniform vec4 LightPositionAndInvRadius;\n"
	"varying vec2 v_TexCoord;\nvarying vec3 v_Normal;\nvarying vec3 v_LightVector;\n"
	"void Main()\n{\n\tvec4 World = LocalToWorld * in_Position;\n\tgl_Position = in_Position * u_localtoprojection;\n\tv_TexCoord = in_TexCoord0;\n"
	"\tv_Normal = (LocalToWorld * vec4(in_Normal.xyz / 127.5 - 1.0, 0.0)).xyz;\n"
	"\tv_LightVector = (LightPositionAndInvRadius.xyz - World.xyz) * LightPositionAndInvRadius.w;\n}\n";
#define SIMPLE_LIGHT_PIXEL(Uniforms,Cone) \
	"uniform sampler2D TextureBase;\nuniform sampler2D TextureMask;\nuniform float u_alpharef;\nuniform float u_maskalpha;\n" \
	"uniform vec4 LightColorAndFalloffExponent;\n" Uniforms \
	"varying vec2 v_TexCoord;\nvarying vec3 v_Normal;\nvarying vec3 v_LightVector;\n" \
	"void main()\n{\n\tfloat Distance = dot(v_LightVector, v_LightVector);\n\tif( Distance >= 1.0 ) { discard; }\n" \
	"\tvec4 Base = texture2D(TextureBase, v_TexCoord);\n\tBase.a = mix(Base.a, texture2D(TextureMask, v_TexCoord).r, u_maskalpha);\n" \
	"\tif( Base.a < u_alpharef ) { discard; }\n\tvec3 L = normalize(v_LightVector);\n" Cone \
	"\tfloat Lit = max(dot(normalize(v_Normal), L), 0.0) * pow(1.0 - Distance, LightColorAndFalloffExponent.w) * Cone;\n" \
	"\tgl_FragColor = vec4(Base.rgb * LightColorAndFalloffExponent.rgb * Lit, 0.0);\n}\n"
static const ANSICHAR GPointLightPixelText[] = SIMPLE_LIGHT_PIXEL("", "\tfloat Cone = 1.0;\n");
static const ANSICHAR GSpotLightPixelText[] = SIMPLE_LIGHT_PIXEL("uniform vec3 SpotDirection;\nuniform vec2 SpotAngles;\n",
	"\tfloat Cone = clamp((dot(L, -SpotDirection) - SpotAngles.x) * SpotAngles.y, 0.0, 1.0);\n\tCone *= Cone;\n");

// The box of an occlusion query (OcclusionQueryVertexShader.usf), drawn with colour writes off; its pixel shader is
// the engine's null one.
static const ANSICHAR GOcclusionQueryVertexText[] =
	"attribute vec4 in_Position;\nuniform mat4 ViewProjectionMatrix;\n"
	"void Main()\n{\n\tgl_Position = ViewProjectionMatrix * in_Position;\n}\n";
static const ANSICHAR GNullPixelText[] =
	"void main()\n{\n\tgl_FragColor = vec4(0.0);\n}\n";

/** The programs that draw a material on a vertex factory the mobile shaders have no like of; the first entries of the table. */
enum ESimpleMaterialProgram
{
	SMP_Sprite,
	SMP_SubUVSprite,
	SMP_BeamTrail,
	SMP_Terrain,
	SMP_Foliage,
	SMP_TreeBranch,
	SMP_TreeLeafCard,
	SMP_TreeLeafMesh,
	SMP_TreeBillboard,
	SMP_PointLight,
	SMP_SpotLight,
	SMP_Count
};

static const FSimpleNamedSource GSimpleNamedSources[] =
{
	{ TEXT("a sprite's vertex factory"),				TEXT("a material"),		GSpriteVertexText,			GParticlePixelText },
	{ TEXT("a sprite with sub-images' vertex factory"),	TEXT("a material"),		GSubUVSpriteVertexText,		GParticlePixelText },
	{ TEXT("a beam's or trail's vertex factory"),		TEXT("a material"),		GBeamTrailVertexText,		GParticlePixelText },
	{ TEXT("the terrain's vertex factory"),				TEXT("a terrain's material"),	GTerrainVertexText,	GTerrainPixelText },
	{ TEXT("the foliage's vertex factory"),				TEXT("a material"),		GFoliageVertexText,			GParticlePixelText },
	{ TEXT("a tree's branch vertex factory"),			TEXT("a material"),		GTreeBranchVertexText,		GTreePixelText },
	{ TEXT("a tree's leaf card vertex factory"),		TEXT("a material"),		GTreeLeafCardVertexText,	GTreePixelText },
	{ TEXT("a tree's leaf mesh vertex factory"),		TEXT("a material"),		GTreeLeafMeshVertexText,	GTreePixelText },
	{ TEXT("a tree's billboard vertex factory"),		TEXT("a material"),		GTreeBillboardVertexText,	GTreePixelText },
	{ TEXT("a point light's pass"),					TEXT("a material"),		GLightVertexText,			GPointLightPixelText },
	{ TEXT("a spot light's pass"),						TEXT("a material"),		GLightVertexText,			GSpotLightPixelText },
	{ TEXT("FSimpleElementVertexShader"),	TEXT("FSimpleElementPixelShader"),				GSimpleElementVertexText,	GSimpleElementPixelText },
	{ TEXT("FSimpleElementVertexShader"),	TEXT("FSimpleElementGammaPixelShader"),			GSimpleElementVertexText,	GSimpleElementGammaPixelText },
	{ TEXT("FSimpleElementVertexShader"),	TEXT("FSimpleElementMaskedGammaPixelShader"),	GSimpleElementVertexText,	GSimpleElementMaskedGammaPixelText },
	{ TEXT("FGammaCorrectionVertexShader"),	TEXT("FGammaCorrectionPixelShader"),			GGammaCorrectionVertexText,	GGammaCorrectionPixelText },
	{ TEXT("FOcclusionQueryVertexShader"),	TEXT("FNULLPixelShader"),						GOcclusionQueryVertexText,	GNullPixelText },
};

/** A hand-written shader's text: the stage's preamble, then the body. */
static void AppendNamedShaderText(TArray<ANSICHAR>& Text,GLenum Kind,const ANSICHAR* Body)
{
	AppendText(Text,"#version 100\n");
	if( Kind == GL_VERTEX_SHADER )
	{
		AppendText(Text,"precision highp float;\nuniform vec4 u_posfix;\nuniform vec4 u_bgra;\n");
		AppendText(Text,D3D9ToGLSL_AttribText);
		AppendText(Text,"#line 1\n");
		AppendReadingIntegers(Text,Body,GNamedAttributeNames);
		// Direct3D's clip space and pixel centres, as every translated vertex shader ends.
		AppendText(Text,"\nvoid main()\n{\n\tMain();\n\tgl_Position.y = -gl_Position.y;\n\tgl_Position.xy += u_posfix.xy * gl_Position.w;\n\tgl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n}\n");
	}
	else
	{
		AppendText(Text,"#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#line 1\n");
		AppendText(Text,Body);
	}
	Text.AddItem(0);
}

/** The features (ESimpleFeatures) a material's program written by hand has variants for. */
static const DWORD SimpleNamedVariantMask = SF_BaseSelect | SF_UniformColor | SF_Blend | SF_BlendByTexture | SF_BlendByVertex | SF_AlphaSelect | SF_AlphaConstant | SF_TexTransform | SF_AlphaPremultiply;
/** The final copy's variant that grades the scene before its gamma (a bit no material variant uses). */
static const DWORD SNV_ColorGrade = 0x80;
/** The final copy's variant that multiplies the frame after its gamma by a modulation taken from its draw (another such bit). */
static const DWORD SNV_PostGrade = 0x40;

/**
 * The final copy's text with a modulation after its gamma (SNV_PostGrade): the frame times the factor its draw would
 * have multiplied the graded frame by, clipped as a frame of eight bits a channel clips it.
 */
static void AppendPostGradeCopy(TArray<ANSICHAR>& Text,const ANSICHAR* CopyText)
{
	static const ANSICHAR Output[] = "\tgl_FragColor = vec4(pow(clamp(Linear, 0.0, 1.0), vec3(InverseGamma)), 1.0);\n";
	const ANSICHAR* Main = strstr(CopyText,"void main()");
	const ANSICHAR* Last = strstr(CopyText,Output);
	check(Main && Last && Main < Last);
	INT At = Text.Add(Main - CopyText);
	appMemcpy(&Text(At),CopyText,Main - CopyText);
	AppendText(Text,"uniform sampler2D PostGradeTexture;\nuniform vec4 PostGradeTint;\nuniform vec4 PostGradeSelect;\nuniform vec2 PostGradeMode;\nuniform vec4 PostGradeRect;\n");
	At = Text.Add(Last - Main);
	appMemcpy(&Text(At),Main,Last - Main);
	AppendText(Text,
		"\tvec4 PostGradeRead = texture2D(PostGradeTexture, (gl_FragCoord.xy - PostGradeRect.xy) * PostGradeRect.zw);\n"
		"\tvec3 PostGradeFactor = PostGradeTint.rgb * (PostGradeRead.rgb * PostGradeMode.x + vec3(dot(PostGradeRead, PostGradeSelect) + PostGradeMode.y)) + PostGradeTint.a;\n"
		"\tgl_FragColor = vec4(clamp(pow(clamp(Linear, 0.0, 1.0), vec3(InverseGamma)) * PostGradeFactor, 0.0, 1.0), 1.0);\n}\n");
}

/**
 * The particles' and the trees' pixel text for a variant: the mobile programs' lines (AppendSimpleMaterialLines)
 * after their base read. Variant 0 is the text as it stands.
 */
static void AppendNamedMaterialLines(TArray<ANSICHAR>& Text,const ANSICHAR* PixelText,DWORD Variant)
{
	const UBOOL bParticle = PixelText == GParticlePixelText;
	const ANSICHAR* UV = bParticle ? "v_TexCoord.xy" : "v_TexCoord";
	ANSICHAR Line[512];
	if( Variant & SF_TexTransform )			{ AppendText(Text,"uniform vec2 u_basetiling;\n"); }
	if( Variant & SF_BaseSelect )			{ AppendText(Text,"uniform vec4 u_baseselect;\nuniform vec2 u_basemode;\n"); }
	if( Variant & (SF_UniformColor | SF_Blend) )	{ AppendText(Text,"uniform vec3 u_basetint;\n"); }
	if( Variant & SF_Blend )				{ AppendText(Text,"uniform sampler2D TextureSecond;\nuniform vec4 u_secondselect;\nuniform vec2 u_secondmode;\nuniform vec2 u_secondtiling;\nuniform vec3 u_secondtint;\nuniform vec4 u_factorselect;\nuniform float u_factorbias;\n"); }
	if( Variant & SF_BlendByTexture )		{ AppendText(Text,"uniform sampler2D TextureFactor;\nuniform vec2 u_factortiling;\n"); }
	if( Variant & (SF_AlphaSelect | SF_AlphaConstant) )	{ AppendText(Text,"uniform float u_alphabias;\n"); }
	if( Variant & SF_AlphaSelect )			{ AppendText(Text,"uniform sampler2D TextureAlpha;\nuniform vec4 u_alphaselect;\nuniform vec2 u_alphatiling;\n"); }
	AppendText(Text,PixelText);
	Text.AddItem(0);
	const ANSICHAR* BaseRead = bParticle ? "\tvec4 Base = mix(texture2D(TextureBase, v_TexCoord.xy), texture2D(TextureBase, v_TexCoord.zw), v_Blend);\n"
		: "\tvec4 Base = texture2D(TextureBase, v_TexCoord);\n";
	TArray<ANSICHAR> Colour;
	AppendText(Colour,(Variant & SF_TexTransform) ? (bParticle ? "\tvec4 Base = mix(texture2D(TextureBase, v_TexCoord.xy * u_basetiling), texture2D(TextureBase, v_TexCoord.zw * u_basetiling), v_Blend);\n"
		: "\tvec4 Base = texture2D(TextureBase, v_TexCoord * u_basetiling);\n") : BaseRead);
	if( Variant & SF_BaseSelect )
	{
		AppendText(Colour,"\tBase.rgb = Base.rgb * u_basemode.x + vec3(dot(Base, u_baseselect) + u_basemode.y);\n");
	}
	if( Variant & SF_Blend )
	{
		appSprintfANSI(Line,"\tvec4 Second = texture2D(TextureSecond, %s * u_secondtiling);\n\tSecond.rgb = Second.rgb * u_secondmode.x + vec3(dot(Second, u_secondselect) + u_secondmode.y);\n",UV);
		AppendText(Colour,Line);
		if( Variant & SF_BlendByTexture )
		{
			appSprintfANSI(Line,"\tfloat Factor = clamp(dot(texture2D(TextureFactor, %s * u_factortiling), u_factorselect) + u_factorbias, 0.0, 1.0);\n",UV);
			AppendText(Colour,Line);
		}
		else
		{
			AppendText(Colour,(Variant & SF_BlendByVertex) ? "\tfloat Factor = clamp(dot(v_Color, u_factorselect) + u_factorbias, 0.0, 1.0);\n" : "\tfloat Factor = u_factorbias;\n");
		}
		AppendText(Colour,"\tBase.rgb = mix(Base.rgb * u_basetint, Second.rgb * u_secondtint, Factor);\n");
	}
	else if( Variant & SF_UniformColor )
	{
		AppendText(Colour,"\tBase.rgb *= u_basetint;\n");
	}
	// (alpha after the mask texture's, where the text has one)
	const ANSICHAR* MaskRead = "\tBase.a = mix(Base.a, texture2D(TextureMask, v_TexCoord.xy).r, u_maskalpha);\n";
	TArray<ANSICHAR> Alpha;
	if( Variant & SF_AlphaConstant )
	{
		AppendText(Alpha,"\tBase.a = u_alphabias;\n");
	}
	else if( Variant & SF_AlphaSelect )
	{
		appSprintfANSI(Line,"\tBase.a = dot(texture2D(TextureAlpha, %s * u_alphatiling), u_alphaselect) + u_alphabias;\n",UV);
		AppendText(Alpha,Line);
	}
	if( !bParticle )
	{
		Colour += Alpha;
		Alpha.Empty();
	}
	Colour.AddItem(0);
	ReplaceInText(Text,BaseRead,&Colour(0));
	if( Alpha.Num() )
	{
		TArray<ANSICHAR> Mask;
		AppendText(Mask,MaskRead);
		Mask += Alpha;
		Mask.AddItem(0);
		ReplaceInText(Text,MaskRead,&Mask(0));
	}
	if( bParticle && (Variant & SF_BlendByVertex) )
	{
		// (the particle's colour is the factor: only its alpha multiplies)
		ReplaceInText(Text,"\tvec4 Color = Base * v_Color;\n","\tvec4 Color = vec4(Base.rgb, Base.a * v_Color.a);\n");
	}
	if( bParticle && (Variant & SF_AlphaPremultiply) )
	{
		ReplaceInText(Text,"\tgl_FragColor = Color;\n","\tColor.rgb *= Color.a;\n\tgl_FragColor = Color;\n");
	}
}

FSimpleNamedProgram* FSimpleGLDynamicRHI::FindOrBuildNamedProgram(INT SourceIndex,DWORD Variant)
{
	const DWORD Key = SourceIndex | (Variant << 8);
	FSimpleNamedProgram* Program = NamedPrograms.FindRef(Key);
	if( Program )
	{
		return Program;
	}
	const DOUBLE StartTime = appSeconds();
	Program = new FSimpleNamedProgram;
	appMemzero((FSimpleLink*)Program,sizeof(FSimpleLink));
	Program->SubstituteKind = SLK_Named;
	Program->SourceIndex = SourceIndex;
	Program->Variant = Variant;
	Program->PosFix = Program->Bgra = Program->AlphaRef = Program->MaskAlpha = -1;
	Program->Lit = Program->WeightMask = Program->LayerMap = Program->LayerPan = -1;
	Program->GradeDesaturation = Program->GradeScale = Program->GradeMidTones = Program->GradeShadows = -1;
	Program->GradeSet = ~0u;
	Program->PostGradeTexture = Program->PostGradeTint = Program->PostGradeSelect = Program->PostGradeMode = Program->PostGradeRect = -1;
	Program->SamplersOf = NULL;
	NamedPrograms.Set(Key,Program);

	const FSimpleNamedSource& Source = GSimpleNamedSources[SourceIndex];
	TArray<ANSICHAR> PixelText;
	if( Variant & (SNV_ColorGrade | SNV_PostGrade) )
	{
		// (the final copy with the view's grade before its gamma, a modulation after it)
		const ANSICHAR* CopyText = (Variant & SNV_ColorGrade) ? GGammaGradePixelText : GGammaCorrectionPixelText;
		if( Variant & SNV_PostGrade )
		{
			AppendPostGradeCopy(PixelText,CopyText);
		}
		else
		{
			AppendText(PixelText,CopyText);
		}
		PixelText.AddItem(0);
	}
	else if( Variant )
	{
		AppendNamedMaterialLines(PixelText,Source.PixelText,Variant);
	}
	TArray<ANSICHAR> VertexText, PixelSource;
	AppendNamedShaderText(VertexText,GL_VERTEX_SHADER,Source.VertexText);
	AppendNamedShaderText(PixelSource,GL_FRAGMENT_SHADER,Variant ? &PixelText(0) : Source.PixelText);
	StartSimpleLink(Program,StartSimpleShader(GL_VERTEX_SHADER,VertexText),StartSimpleShader(GL_FRAGMENT_SHADER,PixelSource),GNamedAttributeNames);
	Program->PendingStartTime = StartTime;
	Program->AskSeconds = appSeconds() - StartTime;
	Program->bAskedAhead = bBuildingAhead;
	return Program;
}

void FSimpleGLDynamicRHI::FinishNamedProgram(FSimpleNamedProgram* Program)
{
	const DOUBLE StartTime = appSeconds();
	const FSimpleNamedSource& Source = GSimpleNamedSources[Program->SourceIndex];
	ANSICHAR Log[2048];
	const INT Result = EndSimpleLink(Program,Log,sizeof(Log));
	if( Result == SLR_VertexFailed || Result == SLR_PixelFailed )
	{
		debugf(NAME_Warning,TEXT("SimpleGL: the %s shader written for %s does not compile: %s"),Result == SLR_VertexFailed ? TEXT("vertex") : TEXT("pixel"),
			Result == SLR_VertexFailed ? Source.VertexType : Source.PixelType,ANSI_TO_TCHAR(Log));
		return;
	}
	if( Result == SLR_LinkFailed )
	{
		debugf(NAME_Warning,TEXT("SimpleGL: the program written for %s and %s does not link: %s"),Source.VertexType,Source.PixelType,ANSI_TO_TCHAR(Log));
		return;
	}
	const GLuint Object = Program->Program;
	Program->PosFix = GL.GetUniformLocation(Object,"u_posfix");
	Program->LocalToProjection = GL.GetUniformLocation(Object,"u_localtoprojection");
	Program->Bgra = GL.GetUniformLocation(Object,"u_bgra");
	Program->AlphaRef = GL.GetUniformLocation(Object,"u_alpharef");
	Program->MaskAlpha = GL.GetUniformLocation(Object,"u_maskalpha");
	Program->Lit = GL.GetUniformLocation(Object,"u_lit");
	Program->WeightMask = GL.GetUniformLocation(Object,"u_weightmask");
	Program->LayerMap = GL.GetUniformLocation(Object,"u_layermap");
	Program->LayerPan = GL.GetUniformLocation(Object,"u_layerpan");
	Program->GradeDesaturation = GL.GetUniformLocation(Object,"GradeDesaturation");
	Program->GradeScale = GL.GetUniformLocation(Object,"GradeInverseHighLights");
	Program->GradeMidTones = GL.GetUniformLocation(Object,"GradeMidTones");
	Program->GradeShadows = GL.GetUniformLocation(Object,"GradeShadows");
	Program->PostGradeTexture = GL.GetUniformLocation(Object,"PostGradeTexture");
	Program->PostGradeTint = GL.GetUniformLocation(Object,"PostGradeTint");
	Program->PostGradeSelect = GL.GetUniformLocation(Object,"PostGradeSelect");
	Program->PostGradeMode = GL.GetUniformLocation(Object,"PostGradeMode");
	Program->PostGradeRect = GL.GetUniformLocation(Object,"PostGradeRect");
	Program->BaseTiling = GL.GetUniformLocation(Object,"u_basetiling");
	Program->BaseSelect = GL.GetUniformLocation(Object,"u_baseselect");
	Program->BaseMode = GL.GetUniformLocation(Object,"u_basemode");
	Program->BaseTint = GL.GetUniformLocation(Object,"u_basetint");
	Program->SecondSelect = GL.GetUniformLocation(Object,"u_secondselect");
	Program->SecondMode = GL.GetUniformLocation(Object,"u_secondmode");
	Program->SecondTint = GL.GetUniformLocation(Object,"u_secondtint");
	Program->SecondTiling = GL.GetUniformLocation(Object,"u_secondtiling");
	Program->FactorSelect = GL.GetUniformLocation(Object,"u_factorselect");
	Program->FactorBias = GL.GetUniformLocation(Object,"u_factorbias");
	Program->FactorTiling = GL.GetUniformLocation(Object,"u_factortiling");
	Program->AlphaSelect = GL.GetUniformLocation(Object,"u_alphaselect");
	Program->AlphaBias = GL.GetUniformLocation(Object,"u_alphabias");
	Program->AlphaTiling = GL.GetUniformLocation(Object,"u_alphatiling");
	GLint NumUniforms = 0;
	GL.GetProgramiv(Object,GL_ACTIVE_UNIFORMS,&NumUniforms);
	for( INT Index=0; Index<NumUniforms; Index++ )
	{
		FSimpleNamedUniform Uniform;
		GLsizei Length = 0;
		Uniform.Name[0] = 0;
		GL.GetActiveUniform(Object,Index,sizeof(Uniform.Name),&Length,&Uniform.Size,&Uniform.Type,Uniform.Name);
		Uniform.Location = GL.GetUniformLocation(Object,Uniform.Name);
		// (an array is listed as "name[0]")
		ANSICHAR* Bracket = strchr(Uniform.Name,'[');
		if( Bracket )
		{
			*Bracket = 0;
		}
		// (the program's own, "u_", the grade's and the modulation's after it, are not the engine's shaders' constants)
		if( Uniform.Location >= 0 && strncmp(Uniform.Name,"u_",2) != 0 && strncmp(Uniform.Name,"Grade",5) != 0
		&&	strncmp(Uniform.Name,"PostGrade",9) != 0 )
		{
			Program->Uniforms.AddItem(Uniform);
		}
	}
	debugf(NAME_Init,TEXT("SimpleGL: the program written for %s and %s (features %x, %i uniforms)"),Source.VertexType,Source.PixelType,Program->Variant,Program->Uniforms.Num());
	NoteSimpleLinkFinished(Program,StartTime);
}

void FSimpleGLDynamicRHI::NoteSimpleLinkFinished(FSimpleLink* Link,DOUBLE Start)
{
	// -UFRONTLOG: when it was ready, and what it cost the frames (asking for it, the questions, finishing it)
	static const UBOOL bLog = ParseParam(appCmdLine(),TEXT("UFRONTLOG"));
	if( bLog )
	{
		const DOUBLE Now = appSeconds();
		const FString What = Link->SubstituteKind == SLK_Mobile
			? FString::Printf(TEXT("the mobile program for features %x"),static_cast<FOpenGLSimpleProgram*>(Link)->Features)
			: FString::Printf(TEXT("the program written for %s and %s (features %x)"),GSimpleNamedSources[static_cast<FSimpleNamedProgram*>(Link)->SourceIndex].VertexType,
				GSimpleNamedSources[static_cast<FSimpleNamedProgram*>(Link)->SourceIndex].PixelType,static_cast<FSimpleNamedProgram*>(Link)->Variant);
		debugf(TEXT("SimpleGL: %s ready %.1f ms after it was asked for, %.1f ms after a draw wanted it; asking took %.2f ms%s, the questions %.2f ms, finishing %.2f ms"),*What,
			(Now - Link->PendingStartTime) * 1000.0,Link->PendingWantedTime > 0.0 ? (Now - Link->PendingWantedTime) * 1000.0 : 0.0,
			Link->AskSeconds * 1000.0,Link->bAskedAhead ? TEXT(" (ahead)") : TEXT(""),Link->PendingWaitSeconds * 1000.0,(Now - Start) * 1000.0);
	}
	Link->PendingWantedTime = Link->PendingWaitSeconds = 0.0;
}

/** Finds, once per bound shader state, the program written for its shaders' types and where its uniforms come from. */
void FSimpleGLDynamicRHI::ResolveNamedBinding(FSimpleNamedBinding& Binding,FOpenGLPixelShader* PixelShader)
{
	FOpenGLVertexShader* VertexShader = CurrentBoundShaderState->VertexShader;
	Binding.Program = NULL;
	Binding.bProgramPending = FALSE;
	Binding.Feeds.Empty();
	Binding.Samplers.Empty();
	Binding.AlphaRef = -1.0f;
	Binding.MaskAlpha = 0.0f;
	if( !VertexShader->TypeName || !PixelShader->TypeName )
	{
		return;
	}
	// The material's textures a program's samplers stand for, by the samplers' names, and the units they are on.
	struct FMaterialSampler { const ANSICHAR* Name; INT Unit; };
	FMaterialSampler MaterialSamplers[16];
	INT NumMaterialSamplers = 0;
	Binding.Lit = 0.0f;
	Binding.LocalToWorld = -1;
	Binding.WhiteUnit = -1;
	appMemzero( &Binding.Reads, sizeof(Binding.Reads) );
	appMemzero( Binding.WeightMask, sizeof(Binding.WeightMask) );
	appMemzero( Binding.LayerMap, sizeof(Binding.LayerMap) );
	appMemzero( Binding.LayerPan, sizeof(Binding.LayerPan) );
	if( Binding.Material && Binding.Material->bNotDrawn )
	{
		return;
	}
	if( Binding.Material )
	{
		const FSimpleMaterialInfo& Material = *Binding.Material;
		DWORD Locations = 0;
		const TArray<FOpenGLVertexElement>& Elements = CurrentBoundShaderState->VertexDeclaration->Elements;
		for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
		{
			Locations |= 1 << Elements(ElementIndex).Location;
		}
		// A particle's streams: a rotation in the blend weight's place and no bone indices, the colour in a texture
		// coordinate. The foliage's: an instance's place and axes in four texture coordinates, no blend weight.
		const DWORD Particle = (1 << GLSL_ATTRIB_Position) | (1 << GLSL_ATTRIB_BlendWeight) | (1 << GLSL_ATTRIB_TexCoord0) | (1 << (GLSL_ATTRIB_TexCoord0 + 1));
		const DWORD Foliage = (1 << GLSL_ATTRIB_Position) | (1 << GLSL_ATTRIB_TexCoord0) | (0xF << (GLSL_ATTRIB_TexCoord0 + 1));
		ANSICHAR SamplerName[24];
		appSprintfANSI(SamplerName,"Texture2D_%d",Material.BaseTexture);
		const FOpenGLNamedConstant* BaseSampler = Material.BaseTexture != INDEX_NONE ? PixelShader->FindConstant(SamplerName,TRUE) : NULL;
		// (a particle's, a tree's or the foliage's material: its reads as the mobile programs take them, a particle's
		// colour standing for the vertex colour)
		const UBOOL bParticleStreams = (Locations & Particle) == Particle && !(Locations & (1 << GLSL_ATTRIB_BlendIndices));
		DWORD Features = 0;
		INT BaseUnit = -1, MaskUnit = -1, WhiteUnit = -1;
		const UBOOL bReads = !(SimplePassFlags & SPF_LightPass) && Material.NumTerrainLayers == 0
			&& ResolveSimpleReads(PixelShader,MAX_PIXEL_CONSTANTS,Material,bParticleStreams,FALSE,FALSE,Binding.Reads,Features,BaseUnit,MaskUnit,WhiteUnit);
		static const ANSICHAR* BaseNames[4] = { "TextureBase0", "TextureBase1", "TextureBase2", "TextureBase3" };
		static const ANSICHAR* WeightNames[4] = { "TextureWeight0", "TextureWeight1", "TextureWeight2", "TextureWeight3" };
		INT ProgramIndex = INDEX_NONE;
		if( SimplePassFlags & SPF_LightPass )
		{
			// (a point or spot light without static shadowing, on a static mesh or BSP: the light passes of other
			// meshes and lights are left out; a colour that is the emissive is no diffuse colour to light)
			if( BaseSampler && !Material.bColourIsEmissive && (Locations & (1 << GLSL_ATTRIB_Normal)) && VertexShader->FindConstant("LightPositionAndInvRadius")
			&&	VertexShader->FindConstant("LocalToWorld") && !VertexShader->FindConstant("BoneMatrices")
			&&	PixelShader->FindConstant("LightColorAndFalloffExponent") && appStrstr(PixelShader->TypeName,TEXT("FNoStaticShadowingPolicy")) )
			{
				ProgramIndex = PixelShader->FindConstant("SpotAngles") ? SMP_SpotLight : SMP_PointLight;
				Binding.LocalToWorld = VertexShader->FindConstant("LocalToWorld")->Index;
			}
		}
		else if( Material.NumTerrainLayers > 0 )
		{
			if( !VertexShader->FindConstant("InvMaxTesselationLevel_ZScale") )
			{
				if( bSimpleCensus )
				{
					FString Names;
					for( INT Index=0; Index<VertexShader->NamedConstants.Num(); Index++ ) { Names += FString(TEXT(" ")) + ANSI_TO_TCHAR(VertexShader->NamedConstants(Index).Name); }
					debugf(TEXT("simplecensus: a terrain's material on a vertex shader that is not the terrain's:%s"),*Names);
				}
				return;
			}
			INT FirstUnit = -1;
			for( INT LayerIndex=0; LayerIndex<Material.NumTerrainLayers && LayerIndex<4; LayerIndex++ )
			{
				const FSimpleMaterialInfo::FTerrainLayer& Layer = Material.TerrainLayers[LayerIndex];
				appSprintfANSI(SamplerName,"Texture2D_%d",Layer.BaseTexture);
				const FOpenGLNamedConstant* LayerBase = PixelShader->FindConstant(SamplerName,TRUE);
				appSprintfANSI(SamplerName,"Texture2D_%d",Layer.WeightTexture);
				const FOpenGLNamedConstant* LayerWeight = Layer.WeightTexture != INDEX_NONE ? PixelShader->FindConstant(SamplerName,TRUE) : NULL;
				if( !LayerBase || (Layer.WeightTexture != INDEX_NONE && !LayerWeight) )
				{
					// (the compiler dropped a layer's texture from this pass's shader: the layer adds nothing)
					continue;
				}
				FirstUnit = FirstUnit < 0 ? LayerBase->Index : FirstUnit;
				MaterialSamplers[NumMaterialSamplers].Name = BaseNames[LayerIndex];
				MaterialSamplers[NumMaterialSamplers++].Unit = LayerBase->Index;
				MaterialSamplers[NumMaterialSamplers].Name = WeightNames[LayerIndex];
				MaterialSamplers[NumMaterialSamplers++].Unit = LayerWeight ? LayerWeight->Index : LayerBase->Index;
				if( LayerWeight )
				{
					Binding.WeightMask[LayerIndex * 4 + Layer.WeightChannel] = 1.0f;
				}
				Binding.LayerMap[LayerIndex * 4 + 0] = Layer.MapU[0];
				Binding.LayerMap[LayerIndex * 4 + 1] = Layer.MapU[1];
				Binding.LayerMap[LayerIndex * 4 + 2] = Layer.MapV[0];
				Binding.LayerMap[LayerIndex * 4 + 3] = Layer.MapV[1];
				Binding.LayerPan[LayerIndex * 4 + 0] = Layer.Pan[0];
				Binding.LayerPan[LayerIndex * 4 + 1] = Layer.Pan[1];
				Binding.LayerPan[LayerIndex * 4 + 2] = (FLOAT)Layer.Plane;
				Binding.LayerPan[LayerIndex * 4 + 3] = LayerWeight ? 0.0f : 1.0f;
			}
			if( FirstUnit < 0 )
			{
				if( bSimpleCensus )
				{
					FString Names;
					for( INT Index=0; Index<PixelShader->NamedConstants.Num(); Index++ ) { Names += FString(TEXT(" ")) + ANSI_TO_TCHAR(PixelShader->NamedConstants(Index).Name); }
					debugf(TEXT("simplecensus: a terrain's pixel shader has none of its %i layers' textures:%s"),Material.NumTerrainLayers,*Names);
				}
				return;
			}
			// (a layer that is not there still has samplers: they read a texture that is, with a weight of none)
			for( INT LayerIndex=0; LayerIndex<4; LayerIndex++ )
			{
				UBOOL bNamed = FALSE;
				for( INT SamplerIndex=0; SamplerIndex<NumMaterialSamplers; SamplerIndex++ )
				{
					bNamed = bNamed || MaterialSamplers[SamplerIndex].Name == BaseNames[LayerIndex];
				}
				if( !bNamed )
				{
					MaterialSamplers[NumMaterialSamplers].Name = BaseNames[LayerIndex];
					MaterialSamplers[NumMaterialSamplers++].Unit = FirstUnit;
					MaterialSamplers[NumMaterialSamplers].Name = WeightNames[LayerIndex];
					MaterialSamplers[NumMaterialSamplers++].Unit = FirstUnit;
				}
			}
			// (a light map kept directional because its simple part is dark: its second and third textures on the
			// units after the first, their scales in the registers after its)
			const FOpenGLNamedConstant* LightMapSamplers = PixelShader->FindConstant("LightMapTextures",TRUE);
			const FOpenGLNamedConstant* LightMapScales = PixelShader->FindConstant("LightMapScale");
			const UBOOL bDirectional = (SimplePassFlags & SPF_DirectionalLightMap) && LightMapSamplers && LightMapScales && LightMapScales->Count >= 3;
			Binding.Lit = (SimplePassFlags & SPF_LightMapTexture) && LightMapSamplers ? 1.0f : bDirectional ? 2.0f : 0.0f;
			MaterialSamplers[NumMaterialSamplers].Name = "TextureLightMap1";
			MaterialSamplers[NumMaterialSamplers++].Unit = bDirectional ? LightMapSamplers->Index + 1 : FirstUnit;
			MaterialSamplers[NumMaterialSamplers].Name = "TextureLightMap2";
			MaterialSamplers[NumMaterialSamplers++].Unit = bDirectional ? LightMapSamplers->Index + 2 : FirstUnit;
			ProgramIndex = SMP_Terrain;
		}
		else if( bParticleStreams && bReads )
		{
			const UBOOL bSprite = VertexShader->FindConstant("ParticleUpRightResultScalars") != NULL;
			const UBOOL bSubImages = (Locations & (1 << (GLSL_ATTRIB_TexCoord0 + 3))) != 0;
			ProgramIndex = !bSprite ? SMP_BeamTrail : bSubImages ? SMP_SubUVSprite : SMP_Sprite;
		}
		else if( bReads && (VertexShader->FindConstant("RotationOnlyMatrix") || VertexShader->FindConstant("WindMatrices")) )
		{
			// A tree's part, by what only its vertex factory has.
			Binding.Lit = (SimplePassFlags & SPF_VertexLightMap) && (Locations & (1 << (GLSL_ATTRIB_TexCoord0 + 5))) && VertexShader->FindConstant("LightMapScale") ? 1.0f : 0.0f;
			ProgramIndex = (VertexShader->FindConstant("TextureCoordinateScaleBias") || VertexShader->FindConstant("BillboardMaskClipValues")) ? SMP_TreeBillboard
				: VertexShader->FindConstant("CameraAlignMatrix") ? SMP_TreeLeafCard
				: (VertexShader->FindConstant("LeafRockAngles") || VertexShader->FindConstant("LeafAngleScalars")) ? SMP_TreeLeafMesh : SMP_TreeBranch;
		}
		else if( (Locations & Foliage) == Foliage && !(Locations & (1 << GLSL_ATTRIB_BlendWeight)) && bReads && !VertexShader->FindConstant("LocalToWorld") )
		{
			Binding.Lit = (SimplePassFlags & SPF_VertexLightMap) && (Locations & (1 << (GLSL_ATTRIB_TexCoord0 + 5))) && VertexShader->FindConstant("LightMapScale") ? 1.0f : 0.0f;
			ProgramIndex = SMP_Foliage;
		}
		if( ProgramIndex == INDEX_NONE )
		{
			if( bSimpleCensus )
			{
				FString Names;
				for( INT Index=0; Index<VertexShader->NamedConstants.Num(); Index++ ) { Names += FString(TEXT(" ")) + ANSI_TO_TCHAR(VertexShader->NamedConstants(Index).Name); }
				debugf(TEXT("simplecensus: no program for %s on streams %04x (%s), vertex constants:%s"),Material.Name,Locations,BaseSampler ? TEXT("has a base texture") : TEXT("no base texture"),*Names);
			}
			return;
		}
		if( Material.BlendMode == BLEND_Opaque )
		{
			// (an opaque material's alpha is not seen)
			Features &= ~(SF_AlphaFromMask | SF_AlphaSelect | SF_AlphaConstant);
			MaskUnit = -1;
		}
		const UBOOL bLightPass = ProgramIndex == SMP_PointLight || ProgramIndex == SMP_SpotLight;
		FSimpleNamedProgram* Program = FindOrBuildNamedProgram(ProgramIndex,((ProgramIndex == SMP_Terrain || bLightPass) ? 0 : (Features & SimpleNamedVariantMask)));
		NoteSimpleProgramMet(PixelShader->CodeHash,SIMPLE_NAMED_KEY | ProgramIndex | (Program->Variant << 8));
		if( !SimpleLinkReady(Program) )
		{
			// (pending: found again once it is ready, for its uniforms)
			Binding.Program = Program->bFailed ? NULL : Program;
			Binding.bProgramPending = !Program->bFailed;
			return;
		}
		Binding.Program = Program;
		if( bLightPass )
		{
			// (a light pass lights the base texture; alpha is its own, or a texture's red)
			const FSimpleTextureRead& Alpha = Material.AlphaRead;
			appSprintfANSI(SamplerName,"Texture2D_%d",Alpha.Texture);
			const FOpenGLNamedConstant* MaskSampler = (Material.AlphaSource == SAS_Texture && Alpha.Channel == 0 && !Alpha.bOneMinus && Material.BlendMode != BLEND_Opaque)
				? PixelShader->FindConstant(SamplerName,TRUE) : NULL;
			BaseUnit = MaskUnit = BaseSampler->Index;
			if( MaskSampler )
			{
				MaskUnit = MaskSampler->Index;
				Binding.MaskAlpha = 1.0f;
			}
		}
		if( ProgramIndex != SMP_Terrain )
		{
			if( Material.BlendMode == BLEND_Masked )
			{
				Binding.AlphaRef = 1.0f / 3.0f;
			}
			if( !bLightPass && MaskUnit >= 0 )
			{
				Binding.MaskAlpha = 1.0f;
			}
			Binding.WhiteUnit = bLightPass ? -1 : WhiteUnit;
			const struct { const ANSICHAR* Name; INT Unit; } Units[5] =
			{
				{ "TextureBase", BaseUnit }, { "TextureMask", MaskUnit >= 0 ? MaskUnit : BaseUnit }, { "TextureSecond", Binding.Reads.SecondUnit },
				{ "TextureFactor", Binding.Reads.FactorUnit }, { "TextureAlpha", Binding.Reads.AlphaUnit }
			};
			for( INT Index=0; Index<5; Index++ )
			{
				if( Units[Index].Unit >= 0 && (Index < 2 || !bLightPass) )
				{
					MaterialSamplers[NumMaterialSamplers].Name = Units[Index].Name;
					MaterialSamplers[NumMaterialSamplers++].Unit = Units[Index].Unit;
				}
			}
		}
	}
	for( INT SourceIndex=SMP_Count; SourceIndex<ARRAY_COUNT(GSimpleNamedSources) && !Binding.Program; SourceIndex++ )
	{
		const FSimpleNamedSource& Source = GSimpleNamedSources[SourceIndex];
		if( appStrcmp(Source.VertexType,VertexShader->TypeName) == 0 && appStrcmp(Source.PixelType,PixelShader->TypeName) == 0 )
		{
			const DWORD CopyVariant = (bGradeOn ? SNV_ColorGrade : 0) | (bPostGradePending ? SNV_PostGrade : 0);
			const UBOOL bCopy = Source.PixelText == GGammaCorrectionPixelText;
			FSimpleNamedProgram* Program = FindOrBuildNamedProgram(SourceIndex,bCopy ? CopyVariant : 0);
			for( DWORD Other=0; bCopy && Other<4; Other++ )
			{
				// (the final copy's variants are made with the first and finished in the frames after it: one still
				// pending when the grade or a modulation first comes would leave the frame without the scene)
				WantSimpleLink(FindOrBuildNamedProgram(SourceIndex,(Other & 1 ? SNV_ColorGrade : 0) | (Other & 2 ? SNV_PostGrade : 0)));
			}
			NoteSimpleProgramMet(PixelShader->CodeHash,SIMPLE_NAMED_KEY | SourceIndex | (Program->Variant << 8));
			if( !SimpleLinkReady(Program) )
			{
				Binding.Program = Program->bFailed ? NULL : Program;
				Binding.bProgramPending = !Program->bFailed;
				return;
			}
			Binding.Program = Program;
		}
	}
	if( !Binding.Program )
	{
		return;
	}
	for( INT UniformIndex=0; UniformIndex<Binding.Program->Uniforms.Num(); UniformIndex++ )
	{
		const FSimpleNamedUniform& Uniform = Binding.Program->Uniforms(UniformIndex);
		const UBOOL bSampler = Uniform.Type == GL_SAMPLER_2D || Uniform.Type == GL_SAMPLER_CUBE;
		const ANSICHAR* Name = Uniform.Name;
		INT MaterialUnit = -1;
		for( INT SamplerIndex=0; SamplerIndex<NumMaterialSamplers && bSampler; SamplerIndex++ )
		{
			if( !strcmp(Name,MaterialSamplers[SamplerIndex].Name) )
			{
				MaterialUnit = MaterialSamplers[SamplerIndex].Unit;
			}
		}
		if( MaterialUnit >= 0 )
		{
			// (the material's textures, on the units the engine bound them to)
			FSimpleNamedFeed Feed;
			Feed.Location = Uniform.Location;
			Feed.Type = Uniform.Type;
			Feed.Register = MaterialUnit;
			Feed.Count = 1;
			Feed.bPixel = TRUE;
			Binding.Samplers.AddItem(Feed);
			continue;
		}
		const UBOOL bOnlyVertex = strncmp(Name,"vs_",3) == 0;
		const UBOOL bOnlyPixel = strncmp(Name,"ps_",3) == 0;
		if( bOnlyVertex || bOnlyPixel )
		{
			Name += 3;
		}
		// (a sampler is the pixel shader's; anything else is looked for in the vertex shader first)
		const FOpenGLNamedConstant* Constant = (bOnlyPixel || bSampler) ? NULL : VertexShader->FindConstant(Name,FALSE);
		UBOOL bPixel = FALSE;
		if( !Constant && !bOnlyVertex )
		{
			Constant = PixelShader->FindConstant(Name,bSampler);
			bPixel = TRUE;
		}
		if( !Constant )
		{
			// The compiler dropped it from the Direct3D shader: nothing sets it there either.
			if( bSimpleCensus )
			{
				debugf(TEXT("simplecensus: %s and %s have no constant %s"),VertexShader->TypeName,PixelShader->TypeName,ANSI_TO_TCHAR(Uniform.Name));
			}
			continue;
		}
		FSimpleNamedFeed Feed;
		Feed.Location = Uniform.Location;
		Feed.Type = Uniform.Type;
		Feed.Register = Constant->Index;
		Feed.Count = Uniform.Size;
		Feed.bPixel = bPixel;
		if( bSampler )
		{
			Binding.Samplers.AddItem(Feed);
		}
		else
		{
			const INT Registers = Feed.Count * (Feed.Type == GL_FLOAT_MAT4 ? 4 : Feed.Type == GL_FLOAT_MAT3 ? 3 : 1);
			if( Feed.Register + Registers <= (bPixel ? MAX_PIXEL_CONSTANTS : MAX_VERTEX_CONSTANTS) && (Feed.Count == 1 || Feed.Type == GL_FLOAT_VEC4 || Feed.Type == GL_FLOAT_MAT4) )
			{
				Binding.Feeds.AddItem(Feed);
			}
		}
	}
}

/** A material variant's uniforms (AppendNamedMaterialLines): selects and tilings per binding, tints every draw. */
void FSimpleGLDynamicRHI::PrepareNamedMaterial(FSimpleNamedProgram* Program,const FSimpleNamedBinding& Binding,UBOOL bNewBinding)
{
	const FSimpleMaterialReads& Reads = Binding.Reads;
	if( bNewBinding )
	{
		if( Program->BaseTiling >= 0 )		{ GL.Uniform2fv(Program->BaseTiling,1,Reads.BaseTiling); }
		if( Program->BaseSelect >= 0 )		{ GL.Uniform4fv(Program->BaseSelect,1,Reads.BaseSelect); }
		if( Program->BaseMode >= 0 )		{ GL.Uniform2fv(Program->BaseMode,1,Reads.BaseMode); }
		if( Program->SecondSelect >= 0 )	{ GL.Uniform4fv(Program->SecondSelect,1,Reads.SecondSelect); }
		if( Program->SecondMode >= 0 )		{ GL.Uniform2fv(Program->SecondMode,1,Reads.SecondMode); }
		if( Program->SecondTiling >= 0 )	{ GL.Uniform2fv(Program->SecondTiling,1,Reads.SecondTiling); }
		if( Program->FactorTiling >= 0 )	{ GL.Uniform2fv(Program->FactorTiling,1,Reads.FactorTiling); }
		if( Program->AlphaTiling >= 0 )		{ GL.Uniform2fv(Program->AlphaTiling,1,Reads.AlphaTiling); }
	}
	FLOAT Tint[4];
	if( Program->BaseTint >= 0 )
	{
		SimpleTintValue(Reads,STS_Base,PixelConstants,Tint);
		GL.Uniform3fv(Program->BaseTint,1,Tint);
	}
	if( Program->SecondTint >= 0 )
	{
		SimpleTintValue(Reads,STS_Second,PixelConstants,Tint);
		GL.Uniform3fv(Program->SecondTint,1,Tint);
	}
	if( Program->FactorBias >= 0 )
	{
		SimpleTintValue(Reads,STS_Factor,PixelConstants,Tint);
		const FLOAT Select[4] = { Reads.FactorSelect[0] * Tint[0], Reads.FactorSelect[1] * Tint[0], Reads.FactorSelect[2] * Tint[0], Reads.FactorSelect[3] * Tint[0] };
		if( Program->FactorSelect >= 0 ) { GL.Uniform4fv(Program->FactorSelect,1,Select); }
		GL.Uniform1f(Program->FactorBias,Reads.FactorBias * Tint[0]);
	}
	if( Program->AlphaBias >= 0 )
	{
		SimpleTintValue(Reads,STS_Alpha,PixelConstants,Tint);
		const FLOAT Select[4] = { Reads.AlphaSelect[0] * Tint[0], Reads.AlphaSelect[1] * Tint[0], Reads.AlphaSelect[2] * Tint[0], Reads.AlphaSelect[3] * Tint[0] };
		if( Program->AlphaSelect >= 0 ) { GL.Uniform4fv(Program->AlphaSelect,1,Select); }
		GL.Uniform1f(Program->AlphaBias,Reads.AlphaBias * Tint[0]);
	}
}

UBOOL FSimpleGLDynamicRHI::PrepareNamedProgram()
{
	FOpenGLBoundShaderState* State = CurrentBoundShaderState;
	FOpenGLVertexShader* VertexShader = State->VertexShader;
	FOpenGLPixelShader* PixelShader = State->PixelShader;
	if( !PixelShader && VertexShader && GL.BeginQuery )
	{
		// (a draw without a pixel shader, an occlusion query's box, takes the engine's null one as the driver below
		// does; without queries the boxes are left out, as they count for nothing)
		FPixelShaderRHIParamRef NullPixelShaderRHI = TShaderMapRef<FNULLPixelShader>(GetGlobalShaderMap())->GetPixelShader();
		DYNAMIC_CAST_OPENGLRESOURCE(PixelShader,NullPixelShader);
		PixelShader = NullPixelShader;
	}
	if( !VertexShader || !PixelShader )
	{
		return FALSE;
	}
	// (a material's base pass and its light passes are found per material: which of its textures is the base one)
	const FSimpleMaterialInfo* Material = (SimpleMaterial && PixelShader == SimplePixelShader && (SimplePassFlags & (SPF_BasePass | SPF_LightPass))) ? SimpleMaterial : NULL;
	// (while a modulation waits for the final copy, the copy's binding is another: its variant applies it)
	const QWORD Key = (((QWORD)(PTRINT)State << 32) ^ (QWORD)(PTRINT)Material) ^ (bPostGradePending ? 1 : 0);
	FSimpleNamedBinding* Binding = NamedBindings.Find(Key);
	UBOOL bResolve = !Binding || Binding->VertexHash != VertexShader->CodeHash || Binding->PixelHash != PixelShader->CodeHash || Binding->Material != Material;
	if( !bResolve && Binding->bProgramPending )
	{
		// (found while its program was pending: left out until the program is ready, then found again for its uniforms)
		if( !SimpleLinkReady(Binding->Program) && !Binding->Program->bFailed )
		{
			return FALSE;
		}
		bResolve = TRUE;
	}
	if( bResolve )
	{
		FSimpleNamedBinding NewBinding;
		NewBinding.VertexHash = VertexShader->CodeHash;
		NewBinding.PixelHash = PixelShader->CodeHash;
		NewBinding.Material = Material;
		ResolveNamedBinding(NewBinding,PixelShader);
		Binding = &NamedBindings.Set(Key,NewBinding);
		// (the map's elements may have moved)
		for( TMap<DWORD,FSimpleNamedProgram*>::TIterator It(NamedPrograms); It; ++It )
		{
			It.Value()->SamplersOf = NULL;
		}
	}
	FSimpleNamedProgram* Program = Binding->Program;
	if( !Program || Binding->bProgramPending )
	{
		return FALSE;
	}
	if( CurrentProgram != Program->Program )
	{
		GL.UseProgram(Program->Program);
		CurrentProgram = Program->Program;
	}
	if( Program->PosFix >= 0 )
	{
		GL.Uniform4fv(Program->PosFix,1,PosFix);
	}
	if( Program->Bgra >= 0 )
	{
		// which of the two colour streams arrive blue first
		const DWORD SwapMask = (GOpenGLES && State->VertexDeclaration) ? State->VertexDeclaration->SwapRedBlueMask : 0;
		// (the third: the light map in a vertex stream)
		const FLOAT Bgra[4] = { (SwapMask & (1 << GLSL_ATTRIB_Color0)) ? 1.0f : 0.0f, (SwapMask & (1 << GLSL_ATTRIB_Color1)) ? 1.0f : 0.0f,
			(SwapMask & (1 << (GLSL_ATTRIB_TexCoord0 + 5))) ? 1.0f : 0.0f, 0.0f };
		GL.Uniform4fv(Program->Bgra,1,Bgra);
	}
	if( Program->AlphaRef >= 0 )
	{
		GL.Uniform1f(Program->AlphaRef,Binding->AlphaRef);
	}
	if( Program->MaskAlpha >= 0 )
	{
		GL.Uniform1f(Program->MaskAlpha,Binding->MaskAlpha);
	}
	if( Program->Lit >= 0 )
	{
		GL.Uniform1f(Program->Lit,Binding->Lit);
	}
	if( Program->WeightMask >= 0 )
	{
		GL.Uniform4fv(Program->WeightMask,4,Binding->WeightMask);
	}
	if( Program->LayerMap >= 0 )
	{
		GL.Uniform4fv(Program->LayerMap,4,Binding->LayerMap);
	}
	if( Program->LayerPan >= 0 )
	{
		GL.Uniform4fv(Program->LayerPan,4,Binding->LayerPan);
	}
	if( Program->LocalToProjection >= 0 && Binding->LocalToWorld >= 0 && Binding->LocalToWorld + 4 <= MAX_VERTEX_CONSTANTS )
	{
		FLOAT Product[16];
		SimpleLocalToProjection(VertexConstants[Binding->LocalToWorld],VertexConstants[VSR_ViewProjMatrix],Product);
		GL.UniformMatrix4fv(Program->LocalToProjection,1,GL_FALSE,Product);
	}
	for( INT FeedIndex=0; FeedIndex<Binding->Feeds.Num(); FeedIndex++ )
	{
		const FSimpleNamedFeed& Feed = Binding->Feeds(FeedIndex);
		const FLOAT* Registers = Feed.bPixel ? PixelConstants[Feed.Register] : VertexConstants[Feed.Register];
		switch( Feed.Type )
		{
		case GL_FLOAT:			GL.Uniform1f(Feed.Location,Registers[0]); break;
		case GL_FLOAT_VEC2:		GL.Uniform2fv(Feed.Location,1,Registers); break;
		case GL_FLOAT_VEC3:		GL.Uniform3fv(Feed.Location,1,Registers); break;
		case GL_FLOAT_VEC4:		GL.Uniform4fv(Feed.Location,Feed.Count,Registers); break;
		case GL_FLOAT_MAT4:		GL.UniformMatrix4fv(Feed.Location,Feed.Count,GL_FALSE,Registers); break;
		case GL_FLOAT_MAT3:
			{
				const FLOAT Columns[9] = { Registers[0], Registers[1], Registers[2], Registers[4], Registers[5], Registers[6], Registers[8], Registers[9], Registers[10] };
				GL.UniformMatrix3fv(Feed.Location,1,GL_FALSE,Columns);
			}
			break;
		}
	}
	if( Program->Variant )
	{
		PrepareNamedMaterial(Program,*Binding,Program->SamplersOf != Binding);
	}
	if( Program->GradeScale >= 0 )
	{
		SetGrade(Program);
	}
	if( Program->PostGradeTint >= 0 )
	{
		SetPostGrade(Program);
	}
	BindSimpleWhite(Binding->WhiteUnit);
	if( Program->SamplersOf != Binding )
	{
		for( INT SamplerIndex=0; SamplerIndex<Binding->Samplers.Num(); SamplerIndex++ )
		{
			GL.Uniform1i(Binding->Samplers(SamplerIndex).Location,Binding->Samplers(SamplerIndex).Register);
		}
		Program->SamplersOf = Binding;
	}
	return TRUE;
}

/*-----------------------------------------------------------------------------
	The hooks of the OpenGL driver this one is built on.
-----------------------------------------------------------------------------*/

/** Keeps the height fog the engine gives its fog pass, which the session does not draw: the base pass fogs with it. */
void FSimpleGLDynamicRHI::NoteHeightFogPass()
{
	FOpenGLPixelShader* PixelShader = CurrentBoundShaderState ? CurrentBoundShaderState->PixelShader : NULL;
	if( !PixelShader || !PixelShader->TypeName || appStrncmp(PixelShader->TypeName,TEXT("THeightFogPixelShader"),21) != 0 )
	{
		return;
	}
	// (the heights are the vertex shader's, the rest the pixel shader's)
	FOpenGLVertexShader* VertexShader = CurrentBoundShaderState->VertexShader;
	static const ANSICHAR* Names[6] = { "FogDistanceScale", "FogExtinctionDistance", "FogStartDistance", "FogMinHeight", "FogMaxHeight", "FogInScattering" };
	for( INT Index=0; Index<6; Index++ )
	{
		const UBOOL bVertex = Index == 3 || Index == 4;
		const FOpenGLNamedConstant* Constant = bVertex ? (VertexShader ? VertexShader->FindConstant(Names[Index]) : NULL) : PixelShader->FindConstant(Names[Index]);
		const INT Rows = Index == 5 ? 4 : 1;
		if( !Constant || Constant->Index + Rows > (bVertex ? MAX_VERTEX_CONSTANTS : MAX_PIXEL_CONSTANTS) )
		{
			return;
		}
		appMemcpy(HeightFog[Index],bVertex ? VertexConstants[Constant->Index] : PixelConstants[Constant->Index],Rows * 4 * sizeof(FLOAT));
	}
	HeightFogFrame = GFrameCounter;
}

/** The view's scene grade as the final copy takes it: its shadows, its highlights' inverse, its mid-tones and its desaturation. */
void FSimpleGLDynamicRHI::NoteGrade()
{
	appMemcpy(GradeNoted,GSimpleSceneGrade,sizeof(GradeNoted));
	appMemzero(Grade,sizeof(Grade));
	for( INT Channel=0; Channel<3; Channel++ )
	{
		Grade[0][Channel] = GSimpleSceneGrade[0][Channel];
		Grade[1][Channel] = 1.0f / Max(GSimpleSceneGrade[1][Channel], 0.001f);
		Grade[2][Channel] = GSimpleSceneGrade[2][Channel];
	}
	Grade[3][0] = Clamp(GSimpleSceneGrade[3].X, 0.0f, 1.0f);
	GradeSerial++;
	if( bSimpleCensus )
	{
		debugf(TEXT("simplecensus: the view's grade: shadows %s, highlights %s, mid-tones %s, desaturation %.2f"),
			*GSimpleSceneGrade[0].ToString(),*GSimpleSceneGrade[1].ToString(),*GSimpleSceneGrade[2].ToString(),GSimpleSceneGrade[3].X);
	}
}

/** Sets the final copy's grade uniforms when it last had another grade. */
void FSimpleGLDynamicRHI::SetGrade(FSimpleNamedProgram* Program)
{
	if( Program->GradeSet == GradeSerial )
	{
		return;
	}
	Program->GradeSet = GradeSerial;
	if( Program->GradeShadows >= 0 )		{ GL.Uniform4fv(Program->GradeShadows,1,Grade[0]); }
	if( Program->GradeScale >= 0 )			{ GL.Uniform4fv(Program->GradeScale,1,Grade[1]); }
	if( Program->GradeMidTones >= 0 )		{ GL.Uniform4fv(Program->GradeMidTones,1,Grade[2]); }
	if( Program->GradeDesaturation >= 0 )	{ GL.Uniform1f(Program->GradeDesaturation,Grade[3][0]); }
}

/** Sets the final copy's modulation after its gamma (SNV_PostGrade), its texture on a unit the copy does not read, and lets it go. */
void FSimpleGLDynamicRHI::SetPostGrade(FSimpleNamedProgram* Program)
{
	const INT Unit = SimpleFreeUnit(CurrentBoundShaderState->PixelShader);
	if( Unit >= 0 && Program->PostGradeTexture >= 0 )
	{
		GL.ActiveTexture(GL_TEXTURE0 + Unit);
		GL.BindTexture(GL_TEXTURE_2D,PostGradeTexture);
		if( GL.BindSampler )
		{
			GL.BindSampler(Unit,0);
		}
		TraceUnitTexture[Unit] = PostGradeTexture;
		GL.Uniform1i(Program->PostGradeTexture,Unit);
	}
	const FLOAT Rect[4] = { (FLOAT)ViewportX, (FLOAT)ViewportY, 1.0f / Max(ViewportSizeX,1), 1.0f / Max(ViewportSizeY,1) };
	if( Program->PostGradeRect >= 0 )	{ GL.Uniform4fv(Program->PostGradeRect,1,Rect); }
	GL.Uniform4fv(Program->PostGradeTint,1,PostGradeTint);
	if( Program->PostGradeSelect >= 0 )	{ GL.Uniform4fv(Program->PostGradeSelect,1,PostGradeSelect); }
	if( Program->PostGradeMode >= 0 )	{ GL.Uniform2fv(Program->PostGradeMode,1,PostGradeMode); }
	bPostGradePending = FALSE;
}

UBOOL FSimpleGLDynamicRHI::PrepareSubstituteProgram()
{
	// (a modulation's blend is this driver's, for that draw alone: the opaque state the engine set comes back)
	if( bModulating )
	{
		if( !bBlendEnabled )
		{
			GL.Disable(GL_BLEND);
		}
		bModulating = FALSE;
	}
	// (whether the level has height fog: the fog pass was seen in the last frames; when that changes, every binding
	// is found again, with the fog or without it)
	const UBOOL bFogNow = HeightFogFrame != 0 && GFrameCounter - HeightFogFrame <= 2;
	if( bFogNow != bHeightFogOn )
	{
		bHeightFogOn = bFogNow;
		SimpleBindings.Empty();
		BindingsGeneration++;
		// (the programs the draws wanted with or without the fog are asked about again only where draws still want them)
		UnwantSimpleLinks();
	}
	// (whether the final copy grades: the view's scene colour grade is not the neutral one; when that changes, the
	// hand-written programs' bindings are found again, and the final copy's takes the graded copy or the plain one)
	const UBOOL bGradeNow = GFrameCounter - GSimpleSceneGradeFrame <= 2
		&& (!GSimpleSceneGrade[0].IsZero() || GSimpleSceneGrade[1] != FVector(1.f,1.f,1.f) || GSimpleSceneGrade[2] != FVector(1.f,1.f,1.f) || GSimpleSceneGrade[3].X != 0.f);
	if( bGradeNow && appMemcmp(GradeNoted,GSimpleSceneGrade,sizeof(GradeNoted)) != 0 )
	{
		NoteGrade();
	}
	if( bGradeNow != bGradeOn )
	{
		bGradeOn = bGradeNow;
		NamedBindings.Empty();
	}
	bPostGradeTaken = FALSE;
	bSimpleDrawPending = FALSE;
	if( PrepareSimpleProgram() != NULL )
	{
		if( bPostGradeTaken )
		{
			// (the final copy applies it, to the graded frame)
			return FALSE;
		}
		if( SimpleMaterial->bModulate && !bBlendEnabled )
		{
			// (its colour times what is behind it, as UT3GL's scene read does; plus what is behind it when the material adds the scene)
			GL.Enable(GL_BLEND);
			GL.BlendEquationSeparate(GL_FUNC_ADD,GL_FUNC_ADD);
			GL.BlendFuncSeparate(GL_DST_COLOR,SimpleMaterial->bModulatePlusScene ? GL_ONE : GL_ZERO,GL_ZERO,GL_ONE);
			bModulating = TRUE;
		}
		return TRUE;
	}
	if( bSimpleDrawPending )
	{
		// (left out until its program is ready; in the translated shaders' session they draw it meanwhile)
		return FALSE;
	}
	if( GOpenGLSimpleSession )
	{
		NoteHeightFogPass();
		if( PrepareNamedProgram() )
		{
			NumNamedDraws++;
			return TRUE;
		}
		if( bSimpleDrawPending )
		{
			return FALSE;
		}
		if( bSimpleCensus && CurrentBoundShaderState->VertexShader && CurrentBoundShaderState->PixelShader )
		{
			const TCHAR* VertexType = CurrentBoundShaderState->VertexShader->TypeName;
			const TCHAR* PixelType = CurrentBoundShaderState->PixelShader->TypeName;
			const FString Types = FString(VertexType ? VertexType : TEXT("?")) + TEXT(" + ") + (PixelType ? PixelType : TEXT("?"));
			INT* Count = UndrawnByType.Find(Types);
			if( Count ) { (*Count)++; } else { UndrawnByType.Set(*Types,1); }
		}
	}
	NumOtherDraws++;
	return FALSE;
}

/** Keeps the programs this player met, and says now and then how much the simple shaders drew. */
void FSimpleGLDynamicRHI::EndFrameReport()
{
	// (the programs this player met, kept twenty seconds after the last save at most)
	if( bSimpleProgramListDirty && appSeconds() - SimpleProgramListSaveTime >= 20.0 )
	{
		SaveSimpleProgramList();
	}
	BuildDeferredAhead();
	static const UBOOL bLogAhead = ParseParam(appCmdLine(),TEXT("UFRONTLOG"));
	if( NumAheadSinceFrame && bLogAhead )
	{
		debugf(TEXT("SimpleGL: %i programs asked for ahead of use since the last frame, in %.0f ms"),NumAheadSinceFrame,AheadSecondsSinceFrame * 1000.0);
	}
	NumAheadSinceFrame = 0;
	AheadSecondsSinceFrame = 0.0;
	// (-simplecensus only: every 120 frames, the draws by program kind and why the others were not taken)
	static INT Frames = 0;
	static INT DrawsAtLastReport = 0;
	static INT OtherDrawsAtLastReport = 0;
	if( bSimpleCensus && ++Frames % 120 == 0 )
	{
		static INT NamedDrawsAtLastReport = 0;
		if( GOpenGLSimpleSession )
		{
			debugf(TEXT("SimpleGL: %i draws a frame with %i mobile programs, %i with %i programs written by hand, %i not drawn"),
				(NumSimpleDraws - DrawsAtLastReport) / 120,NumSimplePrograms,(NumNamedDraws - NamedDrawsAtLastReport) / 120,NamedPrograms.Num(),(NumOtherDraws - OtherDrawsAtLastReport) / 120);
			for( TMap<FString,INT>::TIterator It(UndrawnByType); It; ++It )
			{
				debugf(TEXT("simplecensus: %6.1f draws a frame not drawn: %s"),It.Value() / 120.0f,*It.Key());
			}
			UndrawnByType.Empty();
		}
		else
		{
			debugf(TEXT("Simple shader tier: %i draws a frame with %i mobile programs, %i draws a frame by translated shaders"),
				(NumSimpleDraws - DrawsAtLastReport) / 120,NumSimplePrograms,(NumOtherDraws - OtherDrawsAtLastReport) / 120);
		}
		NamedDrawsAtLastReport = NumNamedDraws;
		DrawsAtLastReport = NumSimpleDraws;
		OtherDrawsAtLastReport = NumOtherDraws;
		for( INT Reason=1; Reason<ARRAY_COUNT(NumDrawsByReason); Reason++ )
		{
			if( NumDrawsByReason[Reason] )
			{
				debugf(TEXT("simplecensus: %5.1f draws a frame left to the translated shaders: %s"),NumDrawsByReason[Reason] / 120.0f,GSimpleReasonNames[Reason]);
				NumDrawsByReason[Reason] = 0;
			}
		}
		// (the describer's: the first three must stay at zero)
		debugf(TEXT("simplecensus: materials: %i normal maps as colour, %i masks as colour, %i scene readers opaque; %i described, %i not drawn, %i normal maps and %i masks vetoed, %i with tints lost"),
			GSimpleMaterialCounters[SMC_NormalAsColour],GSimpleMaterialCounters[SMC_MaskAsRgb],GSimpleMaterialCounters[SMC_SceneOpaque],GSimpleMaterialCounters[SMC_Described],
			GSimpleMaterialCounters[SMC_NotDrawn],GSimpleMaterialCounters[SMC_VetoedNormal],GSimpleMaterialCounters[SMC_VetoedMask],GSimpleMaterialCounters[SMC_UniformsLost]);
	}
}

/*-----------------------------------------------------------------------------
	The programs players met, made ahead of use.
-----------------------------------------------------------------------------*/

static FString SimpleProgramListFile()
{
	return appGameDir() + TEXT("GLCache") PATH_SEPARATOR TEXT("SimplePrograms.bin");
}

/** A program the game's list says a pixel shader was drawn with. */
struct FSimpleShippedProgram
{
	QWORD	PixelHash;
	DWORD	Key;
};

void FSimpleGLDynamicRHI::LoadSimpleProgramList()
{
	bSimpleProgramListLoaded = TRUE;
	// (the last entry ends a list that may be empty: no shader's hash is 0)
	static const FSimpleShippedProgram Shipped[] =
	{
#include "SimplePrograms.inl"
		{ 0, 0 }
	};
	for( INT Index=0; Index<ARRAY_COUNT(Shipped) - 1; Index++ )
	{
		SimpleProgramsOfShader.AddUnique(Shipped[Index].PixelHash,Shipped[Index].Key);
	}
	if( !bProgramCacheEnabled )
	{
		return;
	}
	if( FArchive* Ar = GFileManager->CreateFileReader(*SimpleProgramListFile()) )
	{
		DWORD Magic = 0, Version = 0, Count = 0;
		*Ar << Magic << Version << Count;
		if( Magic == 0x50534C47 /* GLSP */ && Version == SIMPLE_PROGRAM_LIST_VERSION && Count < 0x100000 )
		{
			for( DWORD Index=0; Index<Count && !Ar->IsError(); Index++ )
			{
				QWORD PixelHash = 0;
				DWORD Key = 0;
				*Ar << PixelHash << Key;
				if( !Ar->IsError() && !SimpleProgramsOfShader.FindPair(PixelHash,Key) )
				{
					SimpleProgramsOfShader.Add(PixelHash,Key);
					MetShaders.AddItem(PixelHash);
					MetKeys.AddItem(Key);
				}
			}
		}
		delete Ar;
	}
}

void FSimpleGLDynamicRHI::SaveSimpleProgramList()
{
	SimpleProgramListSaveTime = appSeconds();
	bSimpleProgramListDirty = FALSE;
	if( !bProgramCacheEnabled )
	{
		return;
	}
	// (this player's additions alone, through a temporary file: a run stopped in the middle leaves the old one)
	const FString File = SimpleProgramListFile();
	GFileManager->MakeDirectory(*(appGameDir() + TEXT("GLCache")),TRUE);
	if( FArchive* Ar = GFileManager->CreateFileWriter(*(File + TEXT(".tmp"))) )
	{
		DWORD Magic = 0x50534C47, Version = SIMPLE_PROGRAM_LIST_VERSION, Count = MetShaders.Num();
		*Ar << Magic << Version << Count;
		for( INT Index=0; Index<MetShaders.Num(); Index++ )
		{
			*Ar << MetShaders(Index) << MetKeys(Index);
		}
		delete Ar;
		GFileManager->Move(*File,*(File + TEXT(".tmp")),TRUE,TRUE);
	}
}

void FSimpleGLDynamicRHI::NoteSimpleProgramMet(QWORD PixelHash,DWORD Key)
{
	if( !bSimpleProgramListLoaded )
	{
		LoadSimpleProgramList();
	}
	// -simplelog: each pixel shader and program a run drew with, once (tools/dev/simpleprograms.py makes the game's list of them)
	static const UBOOL bLog = ParseParam(appCmdLine(),TEXT("simplelog"));
	static TSet<FGuid> Logged;
	const FGuid Pair((DWORD)(PixelHash >> 32),(DWORD)PixelHash,Key,0);
	if( bLog && !Logged.Contains(Pair) )
	{
		Logged.Add(Pair);
		debugf(TEXT("SimpleGL: pixel shader %016llX draws with program %08X"),PixelHash,Key);
	}
	if( !SimpleProgramsOfShader.FindPair(PixelHash,Key) )
	{
		SimpleProgramsOfShader.Add(PixelHash,Key);
		MetShaders.AddItem(PixelHash);
		MetKeys.AddItem(Key);
		bSimpleProgramListDirty = TRUE;
	}
}

void FSimpleGLDynamicRHI::BuildSimpleProgramAhead(DWORD Key)
{
	const INT SourceIndex = Key & 0xFF;
	if( (Key & SIMPLE_NAMED_KEY) ? (!GOpenGLSimpleSession || SourceIndex >= ARRAY_COUNT(GSimpleNamedSources) || NamedPrograms.HasKey(Key & ~SIMPLE_NAMED_KEY))
		: SimplePrograms.HasKey(Key) )
	{
		return;
	}
	const DOUBLE StartTime = appSeconds();
	// (in a page, the browser's GPU thread catches up now and then: PaceAheadLinks)
	PaceAheadLinks();
	bBuildingAhead = TRUE;
	if( Key & SIMPLE_NAMED_KEY )
	{
		FindOrBuildNamedProgram(SourceIndex,(Key & ~SIMPLE_NAMED_KEY) >> 8);
	}
	else
	{
		FindOrBuildSimpleProgram(Key);
	}
	bBuildingAhead = FALSE;
	NumAheadSinceFrame++;
	AheadSecondsSinceFrame += appSeconds() - StartTime;
}

void FSimpleGLDynamicRHI::OnSubstituteShaderCreated(FOpenGLShaderBase* Shader)
{
	// (where the driver cannot tell when a program is ready, a program is finished at its first draw: one asked for
	// ahead would hold that draw up as long, and a level's worth asked for as it loads the page)
	if( Shader->Translation.bVertexShader || !bParallelShaderCompile )
	{
		return;
	}
	if( !bSimpleProgramListLoaded )
	{
		LoadSimpleProgramList();
	}
	TArray<DWORD> Keys;
	SimpleProgramsOfShader.MultiFind(Shader->CodeHash,Keys);
	// (natively the thread that draws creates shaders; one created where the context is not current waits for a frame's end)
	const UBOOL bHere = Context && (!GIsThreadedRendering || IsInRenderingThread());
	for( INT Index=0; Index<Keys.Num(); Index++ )
	{
		if( bHere )
		{
			BuildSimpleProgramAhead(Keys(Index));
		}
		else
		{
			DeferredAheadKeys.AddUniqueItem(Keys(Index));
		}
	}
}

void FSimpleGLDynamicRHI::BuildDeferredAhead()
{
	for( INT Index=0; Index<DeferredAheadKeys.Num(); Index++ )
	{
		BuildSimpleProgramAhead(DeferredAheadKeys(Index));
	}
	DeferredAheadKeys.Empty();
}

void FSimpleGLDynamicRHI::UnwantSimpleLinks()
{
	for( INT Index=WantedPrograms.Num() - 1; Index>=0; Index-- )
	{
		FOpenGLPendingLink* Link = WantedPrograms(Index);
		if( Link->SubstituteKind == SLK_Mobile )
		{
			Link->bPendingWanted = FALSE;
			Link->PendingWantedTime = 0.0;
			WantedPrograms.Remove(Index);
		}
	}
}
