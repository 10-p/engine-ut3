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
	}
}

// The renderer's session is OpenGL ES 2.0 (WebGL 1 in a browser), where it draws everything with programs of its
// own. -gles3 gives it the session of the renderer it is built on: there the translated shaders draw what the
// mobile shaders do not cover.
FSimpleGLDynamicRHI::FSimpleGLDynamicRHI()
:	FOpenGLDynamicRHI( !ParseParam(appCmdLine(),TEXT("gles3")) )
{
	GSimpleGLRHI = this;
	GOpenGLKeepConstantNames = TRUE;
	SimpleMaterial = NULL;
	SimplePassFlags = 0;
	SimplePixelShader = NULL;
	bMobileSourcesLoaded = bMobileSourcesMissing = FALSE;
	NumSimpleDraws = NumSimplePrograms = NumOtherDraws = NumNamedDraws = 0;
	bSimpleCensus = ParseParam(appCmdLine(),TEXT("simplecensus"));
	appMemzero(NumDrawsByReason,sizeof(NumDrawsByReason));
	GRHISimpleMaterialHook = OpenGLSimpleMaterialHook;
	GRHINoLightPasses = GOpenGLES2;
	debugf(NAME_Init,GOpenGLES2
		? TEXT("SimpleGL renderer: an OpenGL ES 2 session; meshes are drawn with the engine's simple shaders (Engine/Shaders/Mobile), the rest with programs written for it")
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
};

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

/** The #define block Epic's generator writes, with the features' defines on. */
static void AppendMobileDefines(TArray<ANSICHAR>& Text,DWORD Features)
{
	for( INT Index=0; Index<ARRAY_COUNT(GMobileDefines); Index++ )
	{
		const ANSICHAR* Name = GMobileDefines[Index].Name;
		const ANSICHAR* Value = GMobileDefines[Index].Value;
		if( !strcmp(Name,"USE_LIGHTMAP") )					{ Value = (Features & SF_LightMap) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_DYNAMIC_SKY_LIGHT") )	{ Value = (Features & SF_SkyLight) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_ALPHAKILL") )			{ Value = (Features & SF_AlphaKill) ? "1" : "0"; }
		else if( !strcmp(Name,"ALPHA_VALUE_SOURCE") )		{ Value = (Features & SF_AlphaFromMask) ? MobileDefineDefault("ALPHA_VALUE_SOURCE_MASK_RED") : MobileDefineDefault("ALPHA_VALUE_SOURCE_DIFFUSE_ALPHA"); }
		else if( !strcmp(Name,"USE_BASE_TEX_COORD_XFORM") )	{ Value = (Features & SF_TexTransform) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_VERTEX_LIGHTMAP") )		{ Value = (Features & SF_VertexLightMap) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_EMISSIVE") )				{ Value = (Features & SF_Emissive) ? "1" : "0"; }
		else if( !strcmp(Name,"USE_GPU_SKINNING") )			{ Value = (Features & SF_Skinned) ? "1" : "0"; }
		AppendText(Text,"#define ");
		AppendText(Text,Name);
		AppendText(Text," ");
		AppendText(Text,Value);
		AppendText(Text,"\n");
	}
}

static GLuint CompileMobileShader(GLenum Kind,const TArray<ANSICHAR>& Text,DWORD Features)
{
	const GLuint Object = GL.CreateShader(Kind);
	const GLchar* Source = &Text(0);
	GL.ShaderSource(Object,1,&Source,NULL);
	GL.CompileShader(Object);
	GLint bCompiled = 0;
	GL.GetShaderiv(Object,GL_COMPILE_STATUS,&bCompiled);
	if( !bCompiled )
	{
		ANSICHAR Log[2048];
		Log[0] = 0;
		GL.GetShaderInfoLog(Object,sizeof(Log),NULL,Log);
		debugf(NAME_Warning,TEXT("Simple shader tier: the mobile %s shader for features %02x does not compile: %s"),
			Kind == GL_VERTEX_SHADER ? TEXT("vertex") : TEXT("pixel"),Features,ANSI_TO_TCHAR(Log));
		GL.DeleteShader(Object);
		return 0;
	}
	return Object;
}

FOpenGLSimpleProgram* FSimpleGLDynamicRHI::FindOrBuildSimpleProgram(DWORD Features)
{
	FOpenGLSimpleProgram* Program = SimplePrograms.FindRef(Features);
	if( Program )
	{
		return Program;
	}
	Program = new FOpenGLSimpleProgram;
	appMemzero(Program,sizeof(FOpenGLSimpleProgram));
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
		}
	}
	if( !bMobileSourcesLoaded )
	{
		return Program;
	}

	// GLSL ES 1.00 text in the dialect of the context (OpenGL ES 3.0, or OpenGL 3.3 core).
	// (an OpenGL ES 2 session takes the text as it was written)
	const ANSICHAR* Version = GOpenGLES2 ? "#version 100\n" : GOpenGLES ? "#version 300 es\n" : "#version 330 core\n";
	TArray<ANSICHAR> VertexText, PixelText;
	AppendText(VertexText,Version);
	if( !GOpenGLES2 )
	{
		AppendText(VertexText,"#define attribute in\n#define varying out\n#define texture2D texture\n#define textureCube texture\n");
	}
	AppendMobileDefines(VertexText,Features);
	AppendText(VertexText,"#define DEFINE_DEFAULT_PRECISION 1\nprecision highp float;\n#line 1000\n");
	AppendText(VertexText,&MobileCommon(0));
	AppendText(VertexText,"\n#line 2000\n");
	AppendText(VertexText,&MobileVertexPrefix(0));
	// (a vertex light map is a colour in gamma space, as the game's own shader reads it; without BGRA vertex
	// attributes it arrives blue first)
	AppendText(VertexText,GOpenGLES ? "#define LIGHTMAPA_RGB pow(LightMapA.zyx, vec3(2.2))\n" : "#define LIGHTMAPA_RGB pow(LightMapA.xyz, vec3(2.2))\n");
	AppendText(VertexText,"#line 10000\n");
	AppendText(VertexText,&MobileVertexBody(0));
	// Direct3D's clip space and pixel centres, as every translated vertex shader ends.
	AppendText(VertexText,"\nuniform vec4 u_posfix;\nvoid main()\n{\n\tMain();\n\tgl_Position.y = -gl_Position.y;\n\tgl_Position.xy += u_posfix.xy * gl_Position.w;\n\tgl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n}\n");
	VertexText.AddItem(0);

	AppendText(PixelText,Version);
	if( !GOpenGLES2 )
	{
		AppendText(PixelText,"#define varying in\n#define texture2D texture\n#define textureCube texture\nout highp vec4 UT3FragColor;\n#define gl_FragColor UT3FragColor\n");
	}
	AppendMobileDefines(PixelText,Features);
	AppendText(PixelText,"#define DEFINE_DEFAULT_PRECISION 1\nprecision mediump float;\n");
	AppendText(PixelText,"#line 1000\n");
	AppendText(PixelText,&MobileCommon(0));
	AppendText(PixelText,"\n#line 2000\n");
	AppendText(PixelText,&MobilePixelPrefix(0));
	AppendText(PixelText,"\n#line 10000\n");
	AppendText(PixelText,&MobilePixelBody(0));
	PixelText.AddItem(0);

	const GLuint VertexObject = CompileMobileShader(GL_VERTEX_SHADER,VertexText,Features);
	const GLuint PixelObject = VertexObject ? CompileMobileShader(GL_FRAGMENT_SHADER,PixelText,Features) : 0;
	if( VertexObject && PixelObject )
	{
		const GLuint Object = GL.CreateProgram();
		GL.AttachShader(Object,VertexObject);
		GL.AttachShader(Object,PixelObject);
		// The mobile shader's attributes are the local vertex factory's streams, by the same usages.
		GL.BindAttribLocation(Object,GLSL_ATTRIB_Position,"Position");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_BlendWeight,"BlendWeight");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_BlendIndices,"BlendIndices");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_Normal,"TangentZ");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_Tangent,"TangentX");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_Color0,"LightMapCoordinate");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_Color1,"VertexColor");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_TexCoord0,"TexCoords0");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_TexCoord0 + 1,"TexCoords1");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_TexCoord0 + 2,"TexCoords2");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_TexCoord0 + 3,"TexCoords3");
		GL.BindAttribLocation(Object,GLSL_ATTRIB_TexCoord0 + 5,"LightMapA");
		GL.LinkProgram(Object);
		GLint bLinked = 0;
		GL.GetProgramiv(Object,GL_LINK_STATUS,&bLinked);
		if( bLinked )
		{
			Program->Program = Object;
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
			NumSimplePrograms++;
			debugf(NAME_Init,TEXT("Simple shader tier: the mobile program for features %02x (%i programs)"),Features,NumSimplePrograms);
		}
		else
		{
			ANSICHAR Log[1024];
			Log[0] = 0;
			GL.GetProgramInfoLog(Object,sizeof(Log),NULL,Log);
			debugf(NAME_Warning,TEXT("Simple shader tier: the mobile program for features %02x does not link: %s"),Features,ANSI_TO_TCHAR(Log));
			GL.DeleteProgram(Object);
		}
	}
	if( VertexObject ) { GL.DeleteShader(VertexObject); }
	if( PixelObject ) { GL.DeleteShader(PixelObject); }
	while( GL.GetError() != GL_NO_ERROR ) {}
	return Program;
}

/*-----------------------------------------------------------------------------
	A draw.
-----------------------------------------------------------------------------*/

/**
 * What the simple programs can stand in for: a vertex shader of the local vertex factory's base pass (1) or of the
 * skeletal mesh's (3), which use nothing but these; anything else is 2.
 */
static BYTE SimpleVertexShaderKind(const FOpenGLShaderBase* Shader)
{
	static const ANSICHAR* Known[] =
	{
		"LocalToWorld", "WorldToLocal", "ViewProjectionMatrix", "CameraPosition", "LightMapCoordinateScaleBias",
		"ShadowCoordinateScaleBias", "FogDistanceScale", "FogExtinctionDistance", "FogInScattering", "FogMaxHeight",
		"FogMinHeight", "FogStartDistance", "LightMapScale", "BoneMatrices"
	};
	UBOOL bLocalToWorld = FALSE, bBones = FALSE;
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
	}
	return !bLocalToWorld ? 2 : bBones ? 3 : 1;
}

/** Why a draw is left to the translated shaders (-simplecensus counts them). */
enum ESimpleReason
{
	SR_Taken = 0,
	SR_NotAMaterial,		// no material's pixel shader: depth, shadow, post-process, canvas
	SR_AnotherPass,			// a material's shader of a pass that is not the base pass (a dynamic light's)
	SR_Blended,				// a translucent, additive or modulating material
	SR_NoBaseTexture,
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
	TEXT("no base texture"), TEXT("reads the scene"), TEXT("directional light map"), TEXT("another vertex factory"),
	TEXT("inputs missing"), TEXT("program failed")
};

/** -simplecensus: which input a binding lacked, once per binding. */
#define SIMPLE_MISSING(What) if( bSimpleCensus ) { debugf(TEXT("simplecensus: a binding lacks %s (pass flags 0x%x)"),What,SimplePassFlags); }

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

	// (with nothing else to draw them, an OpenGL ES 2 session takes blended materials too, in the blend state the
	// engine set: the base texture and its alpha, without what the material reads of the scene)
	const UBOOL bBlended = Material.BlendMode != BLEND_Opaque && Material.BlendMode != BLEND_Masked;
	if( ((bBlended || Material.bReadsScene) && !GOpenGLES2) || Material.BaseTexture == INDEX_NONE || (SimplePassFlags & SPF_DirectionalLightMap) )
	{
		Binding.Reason = Material.BaseTexture == INDEX_NONE ? SR_NoBaseTexture : (Material.bReadsScene && !GOpenGLES2) ? SR_ReadsScene
			: (bBlended && !GOpenGLES2) ? SR_Blended : SR_DirectionalLightMap;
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
	UBOOL bPosition = FALSE, bTexCoord = FALSE, bLightMapCoordinate = FALSE, bVertexLightMap = FALSE, bBlendWeight = FALSE, bBlendIndices = FALSE;
	const TArray<FOpenGLVertexElement>& Elements = State->VertexDeclaration->Elements;
	for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
	{
		bPosition |= Elements(ElementIndex).Location == GLSL_ATTRIB_Position;
		bTexCoord |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0;
		bLightMapCoordinate |= Elements(ElementIndex).Location == GLSL_ATTRIB_Color0;
		bVertexLightMap |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0 + 5;
		bBlendWeight |= Elements(ElementIndex).Location == GLSL_ATTRIB_BlendWeight;
		bBlendIndices |= Elements(ElementIndex).Location == GLSL_ATTRIB_BlendIndices;
	}
	// (a beam's or a trail's vertex shader uses what the local vertex factory's does; its streams are a particle's)
	const UBOOL bSkinned = VertexShader->SimpleKind == 3;
	if( bSkinned ? (!bBlendWeight || !bBlendIndices || !GOpenGLES2) : (bBlendWeight || bBlendIndices) )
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
	ANSICHAR SamplerName[24];
	appSprintfANSI(SamplerName,"Texture2D_%d",Material.BaseTexture);
	const FOpenGLNamedConstant* BaseSampler = PixelShader->FindConstant(SamplerName,TRUE);
	const FOpenGLNamedConstant* LocalToWorld = VertexShader->FindConstant("LocalToWorld");
	if( !BaseSampler || !LocalToWorld || LocalToWorld->Index + 4 > MAX_VERTEX_CONSTANTS )
	{
		SIMPLE_MISSING(!BaseSampler ? TEXT("the base texture's sampler") : TEXT("LocalToWorld"));
		return;
	}
	DWORD Features = 0;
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
	if( Material.bUnlit )
	{
		// (no light of any kind on an unlit material, whatever the pass)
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
			SIMPLE_MISSING(!LightMapSampler ? TEXT("the light map's sampler") : !LightMapScale ? TEXT("LightMapScale (pixel)") : !ScaleBias ? TEXT("LightMapCoordinateScaleBias") : TEXT("the light map coordinate stream"));
			return;
		}
		Binding.LightMapUnit = LightMapSampler->Index;
		Binding.LightMapScale = LightMapScale->Index;
		Binding.LightMapCoordinateScaleBias = ScaleBias->Index;
		Features |= SF_LightMap;
	}
	else if( SimplePassFlags & SPF_VertexLightMap )
	{
		const FOpenGLNamedConstant* LightMapScale = VertexShader->FindConstant("LightMapScale");
		if( !LightMapScale || !bVertexLightMap )
		{
			SIMPLE_MISSING(!LightMapScale ? TEXT("LightMapScale (vertex)") : TEXT("the vertex light map stream"));
			return;
		}
		Binding.LightMapScale = LightMapScale->Index;
		Features |= SF_VertexLightMap;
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
		}
	}
	if( Material.BlendMode == BLEND_Masked )
	{
		Features |= SF_AlphaKill;
	}
	if( Material.BlendMode == BLEND_Masked || (bBlended && Material.BlendMode != BLEND_Additive) )
	{
		if( Material.bAlphaIsRed )
		{
			// (the base texture again, as the mask whose red is alpha)
			Binding.MaskUnit = BaseSampler->Index;
			Features |= SF_AlphaFromMask;
		}
		else if( !Material.bAlphaFromBase && Material.MaskTexture != INDEX_NONE )
		{
			appSprintfANSI(SamplerName,"Texture2D_%d",Material.MaskTexture);
			const FOpenGLNamedConstant* MaskSampler = PixelShader->FindConstant(SamplerName,TRUE);
			if( MaskSampler )
			{
				Binding.MaskUnit = MaskSampler->Index;
				Features |= SF_AlphaFromMask;
			}
		}
	}
	if( Material.bEmissive && Material.EmissiveTexture != INDEX_NONE )
	{
		appSprintfANSI(SamplerName,"Texture2D_%d",Material.EmissiveTexture);
		const FOpenGLNamedConstant* EmissiveSampler = PixelShader->FindConstant(SamplerName,TRUE);
		if( EmissiveSampler )
		{
			Binding.EmissiveUnit = EmissiveSampler->Index;
			Features |= SF_Emissive;
		}
	}
	if( Material.BaseTilingU != 1.0f || Material.BaseTilingV != 1.0f )
	{
		Features |= SF_TexTransform;
	}
	FOpenGLSimpleProgram* Program = FindOrBuildSimpleProgram(Features);
	if( !Program->Program )
	{
		Binding.Reason = SR_Program;
	}
	if( Program->Program )
	{
		Binding.Program = Program;
		Binding.Features = Features;
		Binding.LocalToWorld = LocalToWorld->Index;
		Binding.BaseUnit = BaseSampler->Index;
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
	FOpenGLSimpleBinding* Binding = SimpleBindings.Find(Key);
	if( !Binding || Binding->VertexHash != VertexShader->CodeHash || Binding->PixelHash != PixelShader->CodeHash
	||	Binding->Material != SimpleMaterial || Binding->PassFlags != SimplePassFlags )
	{
		FOpenGLSimpleBinding NewBinding;
		NewBinding.VertexHash = VertexShader->CodeHash;
		NewBinding.PixelHash = PixelShader->CodeHash;
		NewBinding.Material = SimpleMaterial;
		NewBinding.PassFlags = SimplePassFlags;
		ResolveSimpleBinding(NewBinding);
		Binding = &SimpleBindings.Set(Key,NewBinding);
	}
	FOpenGLSimpleProgram* Program = Binding->Program;
	if( !Program )
	{
		NumDrawsByReason[Binding->Reason < SR_Count ? Binding->Reason : SR_Inputs]++;
		return NULL;
	}
	const FSimpleMaterialInfo& Material = *SimpleMaterial;
	const DWORD Features = Binding->Features;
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
	if( Program->ViewProjection >= 0 )
	{
		GL.UniformMatrix4fv(Program->ViewProjection,1,GL_FALSE,ViewProjection);
	}
	if( Program->LocalToProjection >= 0 )
	{
		FLOAT Product[16];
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
		GL.UniformMatrix4fv(Program->LocalToProjection,1,GL_FALSE,Product);
	}
	if( Program->LocalToWorldRotation >= 0 )
	{
		const FLOAT Rotation[9] = { World[0], World[1], World[2], World[4], World[5], World[6], World[8], World[9], World[10] };
		GL.UniformMatrix3fv(Program->LocalToWorldRotation,1,GL_FALSE,Rotation);
	}
	if( Program->TextureTransform >= 0 )
	{
		const FLOAT Transform[9] = { Material.BaseTilingU, 0.0f, 0.0f, 0.0f, Material.BaseTilingV, 0.0f, 0.0f, 0.0f, 1.0f };
		GL.UniformMatrix3fv(Program->TextureTransform,1,GL_FALSE,Transform);
	}
	if( Program->PosFix >= 0 )
	{
		GL.Uniform4fv(Program->PosFix,1,PosFix);
	}
	if( Program->AlphaTestRef >= 0 )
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
		if( Program->LightmapCoordinateScaleBias >= 0 )
		{
			GL.Uniform4fv(Program->LightmapCoordinateScaleBias,1,VertexConstants[Binding->LightMapCoordinateScaleBias]);
		}
		if( Program->LightMapScale >= 0 )
		{
			GL.Uniform4fv(Program->LightMapScale,1,PixelConstants[Binding->LightMapScale]);
		}
		if( Program->TextureLightmap >= 0 )
		{
			GL.Uniform1i(Program->TextureLightmap,Binding->LightMapUnit);
		}
	}
	else if( (Features & SF_VertexLightMap) && Program->LightMapScale >= 0 )
	{
		GL.Uniform4fv(Program->LightMapScale,1,VertexConstants[Binding->LightMapScale]);
	}
	else if( Features & SF_SkyLight )
	{
		if( Program->UpperSkyColor >= 0 )
		{
			GL.Uniform4fv(Program->UpperSkyColor,1,PixelConstants[Binding->UpperSkyColor]);
		}
		if( Program->LowerSkyColor >= 0 )
		{
			GL.Uniform4fv(Program->LowerSkyColor,1,PixelConstants[Binding->LowerSkyColor]);
		}
	}

	// The textures stay on the units the engine bound them to: the mobile samplers read those units.
	if( Program->TextureBase >= 0 )
	{
		GL.Uniform1i(Program->TextureBase,Binding->BaseUnit);
	}
	if( (Features & SF_AlphaFromMask) && Program->TextureMask >= 0 )
	{
		GL.Uniform1i(Program->TextureMask,Binding->MaskUnit);
	}
	if( Features & SF_Emissive )
	{
		if( Program->TextureEmissive >= 0 )
		{
			GL.Uniform1i(Program->TextureEmissive,Binding->EmissiveUnit);
		}
		if( Program->ConstantEmissiveColor >= 0 )
		{
			const FLOAT One[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			GL.Uniform4fv(Program->ConstantEmissiveColor,1,One);
		}
	}
	NumSimpleDraws++;
	return Program;
}

/*-----------------------------------------------------------------------------
	Programs written by hand, for the engine's shaders that are no material's.

	An OpenGL ES 2 session has no translated shaders, so what is not a mesh's base pass needs a program too. Each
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

/** The programs that draw a material on a vertex factory the mobile shaders have no like of; the first entries of the table. */
enum ESimpleMaterialProgram
{
	SMP_Sprite,
	SMP_SubUVSprite,
	SMP_BeamTrail,
	SMP_Count
};

static const FSimpleNamedSource GSimpleNamedSources[] =
{
	{ TEXT("a sprite's vertex factory"),				TEXT("a material"),		GSpriteVertexText,			GParticlePixelText },
	{ TEXT("a sprite with sub-images' vertex factory"),	TEXT("a material"),		GSubUVSpriteVertexText,		GParticlePixelText },
	{ TEXT("a beam's or trail's vertex factory"),		TEXT("a material"),		GBeamTrailVertexText,		GParticlePixelText },
	{ TEXT("FSimpleElementVertexShader"),	TEXT("FSimpleElementPixelShader"),				GSimpleElementVertexText,	GSimpleElementPixelText },
	{ TEXT("FSimpleElementVertexShader"),	TEXT("FSimpleElementGammaPixelShader"),			GSimpleElementVertexText,	GSimpleElementGammaPixelText },
	{ TEXT("FSimpleElementVertexShader"),	TEXT("FSimpleElementMaskedGammaPixelShader"),	GSimpleElementVertexText,	GSimpleElementMaskedGammaPixelText },
	{ TEXT("FGammaCorrectionVertexShader"),	TEXT("FGammaCorrectionPixelShader"),			GGammaCorrectionVertexText,	GGammaCorrectionPixelText },
};

static GLuint CompileNamedShader(GLenum Kind,const ANSICHAR* Body,const FSimpleNamedSource& Source)
{
	TArray<ANSICHAR> Text;
	AppendText(Text,"#version 100\n");
	if( Kind == GL_VERTEX_SHADER )
	{
		AppendText(Text,"precision highp float;\nuniform vec4 u_posfix;\nuniform vec2 u_bgra;\n#line 1\n");
		AppendText(Text,Body);
		// Direct3D's clip space and pixel centres, as every translated vertex shader ends.
		AppendText(Text,"\nvoid main()\n{\n\tMain();\n\tgl_Position.y = -gl_Position.y;\n\tgl_Position.xy += u_posfix.xy * gl_Position.w;\n\tgl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n}\n");
	}
	else
	{
		AppendText(Text,"#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#line 1\n");
		AppendText(Text,Body);
	}
	Text.AddItem(0);
	const GLuint Object = GL.CreateShader(Kind);
	const GLchar* Pointer = &Text(0);
	GL.ShaderSource(Object,1,&Pointer,NULL);
	GL.CompileShader(Object);
	GLint bCompiled = 0;
	GL.GetShaderiv(Object,GL_COMPILE_STATUS,&bCompiled);
	if( !bCompiled )
	{
		ANSICHAR Log[2048];
		Log[0] = 0;
		GL.GetShaderInfoLog(Object,sizeof(Log),NULL,Log);
		debugf(NAME_Warning,TEXT("SimpleGL: the %s shader written for %s does not compile: %s"),Kind == GL_VERTEX_SHADER ? TEXT("vertex") : TEXT("pixel"),
			Kind == GL_VERTEX_SHADER ? Source.VertexType : Source.PixelType,ANSI_TO_TCHAR(Log));
		GL.DeleteShader(Object);
		return 0;
	}
	return Object;
}

FSimpleNamedProgram* FSimpleGLDynamicRHI::FindOrBuildNamedProgram(INT SourceIndex)
{
	FSimpleNamedProgram* Program = NamedPrograms.FindRef(SourceIndex);
	if( Program )
	{
		return Program;
	}
	Program = new FSimpleNamedProgram;
	Program->Program = 0;
	Program->PosFix = Program->Bgra = Program->AlphaRef = Program->MaskAlpha = -1;
	Program->SamplersOf = NULL;
	NamedPrograms.Set(SourceIndex,Program);

	const FSimpleNamedSource& Source = GSimpleNamedSources[SourceIndex];
	const GLuint VertexObject = CompileNamedShader(GL_VERTEX_SHADER,Source.VertexText,Source);
	const GLuint PixelObject = VertexObject ? CompileNamedShader(GL_FRAGMENT_SHADER,Source.PixelText,Source) : 0;
	if( VertexObject && PixelObject )
	{
		const GLuint Object = GL.CreateProgram();
		GL.AttachShader(Object,VertexObject);
		GL.AttachShader(Object,PixelObject);
		static const ANSICHAR* AttributeNames[16] =
		{
			"in_Position", "in_BlendWeight", "in_BlendIndices", "in_Normal", "in_Color0", "in_Color1", "in_Tangent", "in_Binormal",
			"in_TexCoord0", "in_TexCoord1", "in_TexCoord2", "in_TexCoord3", "in_TexCoord4", "in_TexCoord5", "in_TexCoord6", "in_TexCoord7"
		};
		for( INT Location=0; Location<16; Location++ )
		{
			GL.BindAttribLocation(Object,Location,AttributeNames[Location]);
		}
		GL.LinkProgram(Object);
		GLint bLinked = 0;
		GL.GetProgramiv(Object,GL_LINK_STATUS,&bLinked);
		if( bLinked )
		{
			Program->Program = Object;
			Program->PosFix = GL.GetUniformLocation(Object,"u_posfix");
			Program->Bgra = GL.GetUniformLocation(Object,"u_bgra");
			Program->AlphaRef = GL.GetUniformLocation(Object,"u_alpharef");
			Program->MaskAlpha = GL.GetUniformLocation(Object,"u_maskalpha");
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
				if( Uniform.Location >= 0 && strncmp(Uniform.Name,"u_",2) != 0 )
				{
					Program->Uniforms.AddItem(Uniform);
				}
			}
			debugf(NAME_Init,TEXT("SimpleGL: the program written for %s and %s (%i uniforms)"),Source.VertexType,Source.PixelType,Program->Uniforms.Num());
		}
		else
		{
			ANSICHAR Log[1024];
			Log[0] = 0;
			GL.GetProgramInfoLog(Object,sizeof(Log),NULL,Log);
			debugf(NAME_Warning,TEXT("SimpleGL: the program written for %s and %s does not link: %s"),Source.VertexType,Source.PixelType,ANSI_TO_TCHAR(Log));
			GL.DeleteProgram(Object);
		}
	}
	if( VertexObject ) { GL.DeleteShader(VertexObject); }
	if( PixelObject ) { GL.DeleteShader(PixelObject); }
	while( GL.GetError() != GL_NO_ERROR ) {}
	return Program;
}

/** Finds, once per bound shader state, the program written for its shaders' types and where its uniforms come from. */
void FSimpleGLDynamicRHI::ResolveNamedBinding(FSimpleNamedBinding& Binding)
{
	FOpenGLVertexShader* VertexShader = CurrentBoundShaderState->VertexShader;
	FOpenGLPixelShader* PixelShader = CurrentBoundShaderState->PixelShader;
	Binding.Program = NULL;
	Binding.Feeds.Empty();
	Binding.Samplers.Empty();
	Binding.AlphaRef = -1.0f;
	Binding.MaskAlpha = 0.0f;
	if( !VertexShader->TypeName || !PixelShader->TypeName )
	{
		return;
	}
	INT BaseUnit = -1, MaskUnit = -1;
	if( Binding.Material )
	{
		// A material's base pass on a particle's streams: a rotation in the blend weight's place and no bone indices,
		// the colour in a texture coordinate.
		const FSimpleMaterialInfo& Material = *Binding.Material;
		DWORD Locations = 0;
		const TArray<FOpenGLVertexElement>& Elements = CurrentBoundShaderState->VertexDeclaration->Elements;
		for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
		{
			Locations |= 1 << Elements(ElementIndex).Location;
		}
		const DWORD Particle = (1 << GLSL_ATTRIB_Position) | (1 << GLSL_ATTRIB_BlendWeight) | (1 << GLSL_ATTRIB_TexCoord0) | (1 << (GLSL_ATTRIB_TexCoord0 + 1));
		ANSICHAR SamplerName[24];
		appSprintfANSI(SamplerName,"Texture2D_%d",Material.BaseTexture);
		const FOpenGLNamedConstant* BaseSampler = Material.BaseTexture != INDEX_NONE ? PixelShader->FindConstant(SamplerName,TRUE) : NULL;
		if( (Locations & Particle) != Particle || (Locations & (1 << GLSL_ATTRIB_BlendIndices)) || !BaseSampler )
		{
			return;
		}
		const UBOOL bSprite = VertexShader->FindConstant("ParticleUpRightResultScalars") != NULL;
		const UBOOL bSubImages = (Locations & (1 << (GLSL_ATTRIB_TexCoord0 + 3))) != 0;
		FSimpleNamedProgram* Program = FindOrBuildNamedProgram(!bSprite ? SMP_BeamTrail : bSubImages ? SMP_SubUVSprite : SMP_Sprite);
		if( !Program->Program )
		{
			return;
		}
		Binding.Program = Program;
		BaseUnit = MaskUnit = BaseSampler->Index;
		if( Material.BlendMode == BLEND_Masked )
		{
			Binding.AlphaRef = 1.0f / 3.0f;
		}
		if( Material.bAlphaIsRed && Material.BlendMode != BLEND_Opaque && Material.BlendMode != BLEND_Additive )
		{
			Binding.MaskAlpha = 1.0f;
		}
		else if( !Material.bAlphaFromBase && Material.MaskTexture != INDEX_NONE && Material.BlendMode != BLEND_Opaque && Material.BlendMode != BLEND_Additive )
		{
			appSprintfANSI(SamplerName,"Texture2D_%d",Material.MaskTexture);
			const FOpenGLNamedConstant* MaskSampler = PixelShader->FindConstant(SamplerName,TRUE);
			if( MaskSampler )
			{
				MaskUnit = MaskSampler->Index;
				Binding.MaskAlpha = 1.0f;
			}
		}
	}
	for( INT SourceIndex=SMP_Count; SourceIndex<ARRAY_COUNT(GSimpleNamedSources) && !Binding.Program; SourceIndex++ )
	{
		const FSimpleNamedSource& Source = GSimpleNamedSources[SourceIndex];
		if( appStrcmp(Source.VertexType,VertexShader->TypeName) == 0 && appStrcmp(Source.PixelType,PixelShader->TypeName) == 0 )
		{
			FSimpleNamedProgram* Program = FindOrBuildNamedProgram(SourceIndex);
			if( !Program->Program )
			{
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
		if( bSampler && BaseUnit >= 0 && (!strcmp(Name,"TextureBase") || !strcmp(Name,"TextureMask")) )
		{
			// (the material's textures, on the units the engine bound them to)
			FSimpleNamedFeed Feed;
			Feed.Location = Uniform.Location;
			Feed.Type = Uniform.Type;
			Feed.Register = !strcmp(Name,"TextureBase") ? BaseUnit : MaskUnit;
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

UBOOL FSimpleGLDynamicRHI::PrepareNamedProgram()
{
	FOpenGLBoundShaderState* State = CurrentBoundShaderState;
	FOpenGLVertexShader* VertexShader = State->VertexShader;
	FOpenGLPixelShader* PixelShader = State->PixelShader;
	if( !VertexShader || !PixelShader )
	{
		return FALSE;
	}
	// (a material's base pass is found per material: which of its textures is the base one)
	const FSimpleMaterialInfo* Material = (SimpleMaterial && PixelShader == SimplePixelShader && (SimplePassFlags & SPF_BasePass)) ? SimpleMaterial : NULL;
	const QWORD Key = ((QWORD)(PTRINT)State << 32) ^ (QWORD)(PTRINT)Material;
	FSimpleNamedBinding* Binding = NamedBindings.Find(Key);
	if( !Binding || Binding->VertexHash != VertexShader->CodeHash || Binding->PixelHash != PixelShader->CodeHash || Binding->Material != Material )
	{
		FSimpleNamedBinding NewBinding;
		NewBinding.VertexHash = VertexShader->CodeHash;
		NewBinding.PixelHash = PixelShader->CodeHash;
		NewBinding.Material = Material;
		ResolveNamedBinding(NewBinding);
		Binding = &NamedBindings.Set(Key,NewBinding);
		// (the map's elements may have moved)
		for( TMap<INT,FSimpleNamedProgram*>::TIterator It(NamedPrograms); It; ++It )
		{
			It.Value()->SamplersOf = NULL;
		}
	}
	FSimpleNamedProgram* Program = Binding->Program;
	if( !Program )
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
		const FLOAT Bgra[2] = { (SwapMask & (1 << GLSL_ATTRIB_Color0)) ? 1.0f : 0.0f, (SwapMask & (1 << GLSL_ATTRIB_Color1)) ? 1.0f : 0.0f };
		GL.Uniform2fv(Program->Bgra,1,Bgra);
	}
	if( Program->AlphaRef >= 0 )
	{
		GL.Uniform1f(Program->AlphaRef,Binding->AlphaRef);
	}
	if( Program->MaskAlpha >= 0 )
	{
		GL.Uniform1f(Program->MaskAlpha,Binding->MaskAlpha);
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

UBOOL FSimpleGLDynamicRHI::PrepareSubstituteProgram()
{
	if( PrepareSimpleProgram() != NULL )
	{
		return TRUE;
	}
	if( GOpenGLES2 )
	{
		if( PrepareNamedProgram() )
		{
			NumNamedDraws++;
			return TRUE;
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

/** Says now and then how much the simple shaders drew. */
void FSimpleGLDynamicRHI::EndFrameReport()
{
	static INT Frames = 0;
	static INT DrawsAtLastReport = 0;
	static INT OtherDrawsAtLastReport = 0;
	if( ++Frames % 120 == 0 )
	{
		static INT NamedDrawsAtLastReport = 0;
		if( GOpenGLES2 )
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
		if( bSimpleCensus )
		{
			for( INT Reason=1; Reason<ARRAY_COUNT(NumDrawsByReason); Reason++ )
			{
				if( NumDrawsByReason[Reason] )
				{
					debugf(TEXT("simplecensus: %5.1f draws a frame left to the translated shaders: %s"),NumDrawsByReason[Reason] / 120.0f,GSimpleReasonNames[Reason]);
					NumDrawsByReason[Reason] = 0;
				}
			}
		}
	}
}
