/*=============================================================================
	UT3GLSimple.cpp: the simple shader tier.

	With -simpleshaders the base pass of a static mesh or a BSP surface whose material fits is drawn with Epic's
	hand-built mobile shader pair (Engine/Shaders/Mobile/DefaultVertexShader.msf and DefaultPixelShader.msf, the
	OpenGL ES 2 path of the later engine) instead of the material's own translated shaders: one small program per
	set of features in place of a program per material. The engine goes on as before: it binds the material's
	shaders and fills their registers and samplers. This file takes what the mobile program needs from there,
	by the names of the Direct3D constant tables, which are the names the mobile shader's uniforms have.

	What a material is to the mobile shader (its base texture, its mask, how alpha is made) comes from the
	engine (SimpleMaterial.h). Everything the tier does not cover is drawn by the translated shaders.
=============================================================================*/

#include "UT3GLDrvPrivate.h"
#include "SimpleMaterial.h"

/** -simpleshaders: set before the first shader is made. */
UBOOL GOpenGLSimpleShaders = FALSE;

/*-----------------------------------------------------------------------------
	The names of a Direct3D shader's constants.
-----------------------------------------------------------------------------*/

void OpenGLParseConstantTable(const TArray<BYTE>& Code,TArray<FOpenGLNamedConstant>& OutConstants)
{
	const DWORD* Tokens = (const DWORD*)&Code(0);
	const INT NumTokens = Code.Num() / 4;
	for( INT TokenIndex=1; TokenIndex<NumTokens; )
	{
		const DWORD Token = Tokens[TokenIndex];
		if( (Token & 0xFFFF) != 0xFFFE )
		{
			break;
		}
		const INT Length = Token >> 16;
		const BYTE* Body = (const BYTE*)&Tokens[TokenIndex + 1];
		if( Length >= 8 && Body[0] == 'C' && Body[1] == 'T' && Body[2] == 'A' && Body[3] == 'B' )
		{
			// D3DXSHADER_CONSTANTTABLE, then one D3DXSHADER_CONSTANTINFO of 20 bytes per constant; offsets from the table.
			const BYTE* Table = Body + 4;
			const INT TableBytes = Length * 4 - 4;
			const DWORD* Header = (const DWORD*)Table;
			const DWORD Count = Header[3], InfoOffset = Header[4];
			for( DWORD Index=0; Index<Count && (INT)(InfoOffset + (Index + 1) * 20) <= TableBytes; Index++ )
			{
				const BYTE* Info = Table + InfoOffset + Index * 20;
				const DWORD NameOffset = *(const DWORD*)Info;
				const WORD RegisterSet = *(const WORD*)(Info + 4);
				if( (INT)NameOffset >= TableBytes || (RegisterSet != 2 && RegisterSet != 3) )
				{
					continue;
				}
				FOpenGLNamedConstant Constant;
				appStrncpyANSI(Constant.Name,(const ANSICHAR*)Table + NameOffset,ARRAY_COUNT(Constant.Name));
				Constant.bSampler = RegisterSet == 3;
				Constant.Index = *(const WORD*)(Info + 6);
				Constant.Count = *(const WORD*)(Info + 8);
				OutConstants.AddItem(Constant);
			}
		}
		TokenIndex += 1 + Length;
	}
}

const FOpenGLNamedConstant* FOpenGLShaderBase::FindConstant(const ANSICHAR* Name,UBOOL bSampler) const
{
	for( INT Index=0; Index<NamedConstants.Num(); Index++ )
	{
		if( NamedConstants(Index).bSampler == bSampler && !strcmp(NamedConstants(Index).Name,Name) )
		{
			return &NamedConstants(Index);
		}
	}
	return NULL;
}

/*-----------------------------------------------------------------------------
	What the engine says about the draws that follow.
-----------------------------------------------------------------------------*/

static void OpenGLSimpleMaterialHook(const FSimpleMaterialInfo* Info,DWORD PassFlags,FPixelShaderRHIParamRef PixelShaderRHI)
{
	if( GOpenGLRHI )
	{
		DYNAMIC_CAST_OPENGLRESOURCE(PixelShader,PixelShader);
		GOpenGLRHI->SimpleMaterial = Info;
		GOpenGLRHI->SimplePassFlags = PassFlags;
		GOpenGLRHI->SimplePixelShader = PixelShader;
	}
}

void FOpenGLDynamicRHI::InitSimpleShaders()
{
	bSimpleShaders = GOpenGLSimpleShaders;
	SimpleMaterial = NULL;
	SimplePassFlags = 0;
	SimplePixelShader = NULL;
	bMobileSourcesLoaded = bMobileSourcesMissing = FALSE;
	NumSimpleDraws = NumSimplePrograms = NumOtherDraws = 0;
	bSimpleCensus = ParseParam(appCmdLine(),TEXT("simplecensus"));
	appMemzero(NumDrawsByReason,sizeof(NumDrawsByReason));
	if( bSimpleShaders )
	{
		GRHISimpleMaterialHook = OpenGLSimpleMaterialHook;
		debugf(NAME_Init,TEXT("OpenGL renderer: the simple shader tier is on (base passes of meshes through Engine/Shaders/Mobile)"));
	}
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

FOpenGLSimpleProgram* FOpenGLDynamicRHI::FindOrBuildSimpleProgram(DWORD Features)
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
	const ANSICHAR* Version = GOpenGLES ? "#version 300 es\n" : "#version 330 core\n";
	TArray<ANSICHAR> VertexText, PixelText;
	AppendText(VertexText,Version);
	AppendText(VertexText,"#define attribute in\n#define varying out\n#define texture2D texture\n#define textureCube texture\n");
	AppendMobileDefines(VertexText,Features);
	AppendText(VertexText,"#define DEFINE_DEFAULT_PRECISION 1\nprecision highp float;\n#line 1000\n");
	AppendText(VertexText,&MobileCommon(0));
	AppendText(VertexText,"\n#line 2000\n");
	AppendText(VertexText,&MobileVertexPrefix(0));
	// (the vertex streams hold tangents as normalized bytes: 0 to 1, where the mobile renderer gave 0 to 255)
	AppendText(VertexText,"\n#undef TangentBias1\n#undef TangentBias3\n#define TangentBias1( Val ) ( ( Val * 2.0 ) - 1.0 )\n#define TangentBias3( Vec ) ( ( Vec * vec3( 2.0 ) ) - vec3( 1.0 ) )\n");
	// (a vertex light map is a colour in gamma space, as the game's own shader reads it; without BGRA vertex
	// attributes it arrives blue first)
	AppendText(VertexText,GOpenGLES ? "#define LIGHTMAPA_RGB pow(LightMapA.zyx, vec3(2.2))\n" : "#define LIGHTMAPA_RGB pow(LightMapA.xyz, vec3(2.2))\n");
	AppendText(VertexText,"#line 10000\n");
	AppendText(VertexText,&MobileVertexBody(0));
	// Direct3D's clip space and pixel centres, as every translated vertex shader ends.
	AppendText(VertexText,"\nuniform vec4 u_posfix;\nvoid main()\n{\n\tMain();\n\tgl_Position.y = -gl_Position.y;\n\tgl_Position.xy += u_posfix.xy * gl_Position.w;\n\tgl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n}\n");
	VertexText.AddItem(0);

	AppendText(PixelText,Version);
	AppendText(PixelText,"#define varying in\n#define texture2D texture\n#define textureCube texture\nout highp vec4 UT3FragColor;\n#define gl_FragColor UT3FragColor\n");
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

/** A vertex shader of the local vertex factory's base pass: it uses nothing but these. */
static UBOOL IsLocalVertexFactoryShader(const FOpenGLShaderBase* Shader)
{
	static const ANSICHAR* Known[] =
	{
		"LocalToWorld", "WorldToLocal", "ViewProjectionMatrix", "CameraPosition", "LightMapCoordinateScaleBias",
		"ShadowCoordinateScaleBias", "FogDistanceScale", "FogExtinctionDistance", "FogInScattering", "FogMaxHeight",
		"FogMinHeight", "FogStartDistance", "LightMapScale"
	};
	UBOOL bLocalToWorld = FALSE;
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
			return FALSE;
		}
		bLocalToWorld |= !strcmp(Name,"LocalToWorld");
	}
	return bLocalToWorld;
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
void FOpenGLDynamicRHI::ResolveSimpleBinding(FOpenGLSimpleBinding& Binding)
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

	if( (Material.BlendMode != BLEND_Opaque && Material.BlendMode != BLEND_Masked) || Material.BaseTexture == INDEX_NONE || Material.bReadsScene
	||	(SimplePassFlags & SPF_DirectionalLightMap) )
	{
		Binding.Reason = Material.bReadsScene ? SR_ReadsScene
			: (Material.BlendMode != BLEND_Opaque && Material.BlendMode != BLEND_Masked) ? SR_Blended
			: Material.BaseTexture == INDEX_NONE ? SR_NoBaseTexture : SR_DirectionalLightMap;
		return;
	}
	if( VertexShader->SimpleKind == 0 )
	{
		VertexShader->SimpleKind = IsLocalVertexFactoryShader(VertexShader) ? 1 : 2;
	}
	if( VertexShader->SimpleKind != 1 )
	{
		Binding.Reason = SR_VertexFactory;
		return;
	}
	UBOOL bPosition = FALSE, bTexCoord = FALSE, bLightMapCoordinate = FALSE, bVertexLightMap = FALSE;
	const TArray<FOpenGLVertexElement>& Elements = State->VertexDeclaration->Elements;
	for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
	{
		bPosition |= Elements(ElementIndex).Location == GLSL_ATTRIB_Position;
		bTexCoord |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0;
		bLightMapCoordinate |= Elements(ElementIndex).Location == GLSL_ATTRIB_Color0;
		bVertexLightMap |= Elements(ElementIndex).Location == GLSL_ATTRIB_TexCoord0 + 5;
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
		if( !Material.bAlphaFromBase && Material.MaskTexture != INDEX_NONE )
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

FOpenGLSimpleProgram* FOpenGLDynamicRHI::PrepareSimpleProgram()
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
