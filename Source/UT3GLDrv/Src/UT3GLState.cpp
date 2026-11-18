/*=============================================================================
	UT3GLState.cpp: OpenGL state implementation.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

static GLenum TranslateAddressMode(ESamplerAddressMode AddressMode)
{
	switch(AddressMode)
	{
	case AM_Clamp: return GL_CLAMP_TO_EDGE;
	case AM_Mirror: return GL_MIRRORED_REPEAT;
	default: return GL_REPEAT;
	};
}

static GLenum TranslateCompareFunction(ECompareFunction CompareFunction)
{
	switch(CompareFunction)
	{
	case CF_Less: return GL_LESS;
	case CF_LessEqual: return GL_LEQUAL;
	case CF_Greater: return GL_GREATER;
	case CF_GreaterEqual: return GL_GEQUAL;
	case CF_Equal: return GL_EQUAL;
	case CF_NotEqual: return GL_NOTEQUAL;
	case CF_Never: return GL_NEVER;
	default: return GL_ALWAYS;
	};
}

static GLenum TranslateStencilOp(EStencilOp StencilOp)
{
	switch(StencilOp)
	{
	case SO_Zero: return GL_ZERO;
	case SO_Replace: return GL_REPLACE;
	case SO_SaturatedIncrement: return GL_INCR;
	case SO_SaturatedDecrement: return GL_DECR;
	case SO_Invert: return GL_INVERT;
	case SO_Increment: return GL_INCR_WRAP;
	case SO_Decrement: return GL_DECR_WRAP;
	default: return GL_KEEP;
	};
}

static GLenum TranslateBlendOp(EBlendOperation BlendOp)
{
	switch(BlendOp)
	{
	case BO_Subtract: return GL_FUNC_SUBTRACT;
	case BO_Min: return GL_MIN;
	case BO_Max: return GL_MAX;
	default: return GL_FUNC_ADD;
	};
}

static GLenum TranslateBlendFactor(EBlendFactor BlendFactor)
{
	switch(BlendFactor)
	{
	case BF_One: return GL_ONE;
	case BF_SourceColor: return GL_SRC_COLOR;
	case BF_InverseSourceColor: return GL_ONE_MINUS_SRC_COLOR;
	case BF_SourceAlpha: return GL_SRC_ALPHA;
	case BF_InverseSourceAlpha: return GL_ONE_MINUS_SRC_ALPHA;
	case BF_DestAlpha: return GL_DST_ALPHA;
	case BF_InverseDestAlpha: return GL_ONE_MINUS_DST_ALPHA;
	case BF_DestColor: return GL_DST_COLOR;
	case BF_InverseDestColor: return GL_ONE_MINUS_DST_COLOR;
	default: return GL_ZERO;
	};
}

FOpenGLSamplerState::~FOpenGLSamplerState()
{
	if( Sampler && GOpenGLRHI && GL.DeleteSamplers )
	{
		GL.DeleteSamplers(1,&Sampler);
	}
}

FSamplerStateRHIRef FOpenGLDynamicRHI::CreateSamplerState(const FSamplerStateInitializerRHI& Initializer)
{
	FOpenGLSamplerState* SamplerState = new FOpenGLSamplerState;
	SamplerState->WrapS = TranslateAddressMode(Initializer.AddressU);
	SamplerState->WrapT = TranslateAddressMode(Initializer.AddressV);
	switch(Initializer.Filter)
	{
	case SF_AnisotropicLinear:
		// Trilinear filtering isn't used with anisotropic filtering unless the settings ask for it, as in D3D9Drv.
		SamplerState->MagFilter = GL_LINEAR;
		SamplerState->MinFilter = GSystemSettings.bUseTrilinearFiltering ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST;
		if( GSystemSettings.MaxAnisotropy > 1 && MaxAnisotropy > 1.0f )
		{
			SamplerState->Anisotropy = Min<FLOAT>(Clamp(GSystemSettings.MaxAnisotropy,1,16),MaxAnisotropy);
		}
		break;
	case SF_Linear:
		SamplerState->MagFilter = GL_LINEAR;
		SamplerState->MinFilter = GL_LINEAR_MIPMAP_LINEAR;
		break;
	default:
		SamplerState->MagFilter = GL_NEAREST;
		SamplerState->MinFilter = GL_NEAREST_MIPMAP_NEAREST;
		break;
	}
	if( GL.GenSamplers )
	{
		GL.GenSamplers(1,&SamplerState->Sampler);
		const GLuint Sampler = SamplerState->Sampler;
		GL.SamplerParameteri(Sampler,GL_TEXTURE_WRAP_S,SamplerState->WrapS);
		GL.SamplerParameteri(Sampler,GL_TEXTURE_WRAP_T,SamplerState->WrapT);
		GL.SamplerParameteri(Sampler,GL_TEXTURE_WRAP_R,TranslateAddressMode(Initializer.AddressW));
		GL.SamplerParameteri(Sampler,GL_TEXTURE_MAG_FILTER,SamplerState->MagFilter);
		GL.SamplerParameteri(Sampler,GL_TEXTURE_MIN_FILTER,SamplerState->MinFilter);
		if( SamplerState->Anisotropy > 1.0f )
		{
			GL.SamplerParameterf(Sampler,GL_TEXTURE_MAX_ANISOTROPY_EXT,SamplerState->Anisotropy);
		}
	}
	return SamplerState;
}

/**
 * Without sampler objects a texture carries its own filtering and addressing. OpenGL ES 2.0 samples black from a
 * texture whose levels do not go down to one texel when the filter asks for levels, and from one whose size is not
 * a power of two unless it is clamped and read without levels: such textures get what they can have.
 */
void FOpenGLDynamicRHI::ApplySamplerToTexture(FOpenGLTextureBase* Texture,const FOpenGLSamplerState* State)
{
	GLenum WrapS = State ? State->WrapS : GL_CLAMP_TO_EDGE;
	GLenum WrapT = State ? State->WrapT : GL_CLAMP_TO_EDGE;
	GLenum MinFilter = State ? State->MinFilter : GL_NEAREST;
	GLenum MagFilter = State ? State->MagFilter : GL_NEAREST;
	const FLOAT Anisotropy = State ? State->Anisotropy : 1.0f;
	const UBOOL bPowerOfTwo = !(Texture->SizeX & (Texture->SizeX - 1)) && !(Texture->SizeY & (Texture->SizeY - 1));
	const UBOOL bAllLevels = Texture->NumMips > 1 && (Max(Texture->SizeX,Texture->SizeY) >> (Texture->NumMips - 1)) <= 1;
	if( !bPowerOfTwo )
	{
		WrapS = WrapT = GL_CLAMP_TO_EDGE;
	}
	if( !bPowerOfTwo || !bAllLevels )
	{
		MinFilter = (MinFilter == GL_NEAREST || MinFilter == GL_NEAREST_MIPMAP_NEAREST) ? GL_NEAREST : GL_LINEAR;
	}
	if( Texture->AppliedWrapS != WrapS )
	{
		GL.TexParameteri(Texture->Target,GL_TEXTURE_WRAP_S,WrapS);
		Texture->AppliedWrapS = WrapS;
	}
	if( Texture->AppliedWrapT != WrapT )
	{
		GL.TexParameteri(Texture->Target,GL_TEXTURE_WRAP_T,WrapT);
		Texture->AppliedWrapT = WrapT;
	}
	if( Texture->AppliedMinFilter != MinFilter )
	{
		GL.TexParameteri(Texture->Target,GL_TEXTURE_MIN_FILTER,MinFilter);
		Texture->AppliedMinFilter = MinFilter;
	}
	if( Texture->AppliedMagFilter != MagFilter )
	{
		GL.TexParameteri(Texture->Target,GL_TEXTURE_MAG_FILTER,MagFilter);
		Texture->AppliedMagFilter = MagFilter;
	}
	if( Texture->AppliedAnisotropy != Anisotropy && MaxAnisotropy > 1.0f )
	{
		GL.TexParameterf(Texture->Target,GL_TEXTURE_MAX_ANISOTROPY_EXT,Anisotropy);
		Texture->AppliedAnisotropy = Anisotropy;
	}
}

FRasterizerStateRHIRef FOpenGLDynamicRHI::CreateRasterizerState(const FRasterizerStateInitializerRHI& Initializer)
{
	FOpenGLRasterizerState* RasterizerState = new FOpenGLRasterizerState;
	RasterizerState->Initializer = Initializer;
	return RasterizerState;
}

void FOpenGLDynamicRHI::SetRasterizerStateInternal(const FRasterizerStateInitializerRHI& State)
{
	// (a state is set for every mesh drawn, mostly the one that is set already)
	extern FLOAT GDepthBiasOffset;
	if( bRasterizerStateKnown && RasterizerFillMode == State.FillMode && RasterizerCullMode == State.CullMode
		&& RasterizerDepthBias == State.DepthBias + GDepthBiasOffset && RasterizerSlopeScaleDepthBias == State.SlopeScaleDepthBias )
	{
		return;
	}
	bRasterizerStateKnown = TRUE;
	RasterizerFillMode = State.FillMode;
	RasterizerCullMode = State.CullMode;
	RasterizerDepthBias = State.DepthBias + GDepthBiasOffset;
	RasterizerSlopeScaleDepthBias = State.SlopeScaleDepthBias;

	if( GL.PolygonMode )
	{
		GL.PolygonMode(GL_FRONT_AND_BACK,State.FillMode == FM_Point ? GL_POINT : State.FillMode == FM_Wireframe ? GL_LINE : GL_FILL);
	}

	// Direct3D culls by winding. What it calls clockwise is OpenGL's front here (see InitContext).
	bCullEnabled = State.CullMode != CM_None;
	if( State.CullMode == CM_None )
	{
		GL.Disable(GL_CULL_FACE);
	}
	else
	{
		GL.Enable(GL_CULL_FACE);
		GL.CullFace(State.CullMode == CM_CW ? GL_FRONT : GL_BACK);
	}

	// Direct3D's depth bias is in units of the depth range; OpenGL's in units of the smallest step of a 24-bit buffer.
	const FLOAT DepthBias = State.DepthBias + GDepthBiasOffset;
	if( DepthBias != 0.0f || State.SlopeScaleDepthBias != 0.0f )
	{
		GL.Enable(GL_POLYGON_OFFSET_FILL);
		if( !GOpenGLES )
		{
			GL.Enable(GL_POLYGON_OFFSET_LINE);
		}
		GL.PolygonOffset(State.SlopeScaleDepthBias,DepthBias * 16777216.0f);
	}
	else
	{
		GL.Disable(GL_POLYGON_OFFSET_FILL);
		if( !GOpenGLES )
		{
			GL.Disable(GL_POLYGON_OFFSET_LINE);
		}
	}
}

void FOpenGLDynamicRHI::SetRasterizerState(FRasterizerStateRHIParamRef NewStateRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(RasterizerState,NewState);
	SetRasterizerStateInternal(NewState->Initializer);
}

void FOpenGLDynamicRHI::SetRasterizerStateImmediate(const FRasterizerStateInitializerRHI &ImmediateState)
{
	SetRasterizerStateInternal(ImmediateState);
}

FDepthStateRHIRef FOpenGLDynamicRHI::CreateDepthState(const FDepthStateInitializerRHI& Initializer)
{
	FOpenGLDepthState* DepthState = new FOpenGLDepthState;
	DepthState->bZEnable = Initializer.DepthTest != CF_Always || Initializer.bEnableDepthWrite;
	DepthState->bZWriteEnable = Initializer.bEnableDepthWrite;
	DepthState->ZFunc = TranslateCompareFunction(Initializer.DepthTest);
	return DepthState;
}

void FOpenGLDynamicRHI::SetDepthState(FDepthStateRHIParamRef NewStateRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(DepthState,NewState);
	bDepthTestEnabled = NewState->bZEnable;
	if( NewState->bZEnable )
	{
		GL.Enable(GL_DEPTH_TEST);
	}
	else
	{
		GL.Disable(GL_DEPTH_TEST);
	}
	bDepthWriteEnabled = NewState->bZWriteEnable;
	GL.DepthMask(NewState->bZWriteEnable ? GL_TRUE : GL_FALSE);
	GL.DepthFunc(NewState->ZFunc);
}

FStencilStateRHIRef FOpenGLDynamicRHI::CreateStencilState(const FStencilStateInitializerRHI& Initializer)
{
	FOpenGLStencilState* StencilState = new FOpenGLStencilState;
	StencilState->bStencilEnable = Initializer.bEnableFrontFaceStencil || Initializer.bEnableBackFaceStencil;
	StencilState->bTwoSidedStencilMode = Initializer.bEnableBackFaceStencil;
	StencilState->StencilFunc = TranslateCompareFunction(Initializer.FrontFaceStencilTest);
	StencilState->StencilFail = TranslateStencilOp(Initializer.FrontFaceStencilFailStencilOp);
	StencilState->StencilZFail = TranslateStencilOp(Initializer.FrontFaceDepthFailStencilOp);
	StencilState->StencilPass = TranslateStencilOp(Initializer.FrontFacePassStencilOp);
	StencilState->CCWStencilFunc = TranslateCompareFunction(Initializer.BackFaceStencilTest);
	StencilState->CCWStencilFail = TranslateStencilOp(Initializer.BackFaceStencilFailStencilOp);
	StencilState->CCWStencilZFail = TranslateStencilOp(Initializer.BackFaceDepthFailStencilOp);
	StencilState->CCWStencilPass = TranslateStencilOp(Initializer.BackFacePassStencilOp);
	StencilState->StencilReadMask = Initializer.StencilReadMask;
	StencilState->StencilWriteMask = Initializer.StencilWriteMask;
	StencilState->StencilRef = Initializer.StencilRef;
	return StencilState;
}

void FOpenGLDynamicRHI::SetStencilState(FStencilStateRHIParamRef NewStateRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(StencilState,NewState);
	bStencilTestEnabled = NewState->bStencilEnable;
	if( NewState->bStencilEnable )
	{
		GL.Enable(GL_STENCIL_TEST);
	}
	else
	{
		GL.Disable(GL_STENCIL_TEST);
	}
	// Direct3D's clockwise side is OpenGL's front here; without the two-sided mode both sides take the first set.
	GL.StencilFuncSeparate(GL_FRONT,NewState->StencilFunc,NewState->StencilRef,NewState->StencilReadMask);
	GL.StencilOpSeparate(GL_FRONT,NewState->StencilFail,NewState->StencilZFail,NewState->StencilPass);
	if( NewState->bTwoSidedStencilMode )
	{
		GL.StencilFuncSeparate(GL_BACK,NewState->CCWStencilFunc,NewState->StencilRef,NewState->StencilReadMask);
		GL.StencilOpSeparate(GL_BACK,NewState->CCWStencilFail,NewState->CCWStencilZFail,NewState->CCWStencilPass);
	}
	else
	{
		GL.StencilFuncSeparate(GL_BACK,NewState->StencilFunc,NewState->StencilRef,NewState->StencilReadMask);
		GL.StencilOpSeparate(GL_BACK,NewState->StencilFail,NewState->StencilZFail,NewState->StencilPass);
	}
	StencilWriteMask = NewState->StencilWriteMask;
	GL.StencilMask(NewState->StencilWriteMask);
}

FBlendStateRHIRef FOpenGLDynamicRHI::CreateBlendState(const FBlendStateInitializerRHI& Initializer)
{
	FOpenGLBlendState* BlendState = new FOpenGLBlendState;
	BlendState->bAlphaBlendEnable = 
		Initializer.ColorBlendOperation != BO_Add || Initializer.ColorDestBlendFactor != BF_Zero || Initializer.ColorSourceBlendFactor != BF_One ||
		Initializer.AlphaBlendOperation != BO_Add || Initializer.AlphaDestBlendFactor != BF_Zero || Initializer.AlphaSourceBlendFactor != BF_One;
	BlendState->ColorBlendOperation = TranslateBlendOp(Initializer.ColorBlendOperation);
	BlendState->ColorSourceBlendFactor = TranslateBlendFactor(Initializer.ColorSourceBlendFactor);
	BlendState->ColorDestBlendFactor = TranslateBlendFactor(Initializer.ColorDestBlendFactor);
	BlendState->AlphaBlendOperation = TranslateBlendOp(Initializer.AlphaBlendOperation);
	BlendState->AlphaSourceBlendFactor = TranslateBlendFactor(Initializer.AlphaSourceBlendFactor);
	BlendState->AlphaDestBlendFactor = TranslateBlendFactor(Initializer.AlphaDestBlendFactor);
	// (the codes of D3D9ToGLSL's u_alphatest follow ECompareFunction, one up)
	BlendState->AlphaTestFunc = Initializer.AlphaTest != CF_Always ? (FLOAT)(Initializer.AlphaTest + 1) : 0.0f;
	BlendState->AlphaRef = Initializer.AlphaRef / 255.0f;
	return BlendState;
}

void FOpenGLDynamicRHI::SetBlendState(FBlendStateRHIParamRef NewStateRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(BlendState,NewState);
	bBlendEnabled = NewState->bAlphaBlendEnable;
	if( NewState->bAlphaBlendEnable )
	{
		GL.Enable(GL_BLEND);
		GL.BlendEquationSeparate(NewState->ColorBlendOperation,NewState->AlphaBlendOperation);
		GL.BlendFuncSeparate(NewState->ColorSourceBlendFactor,NewState->ColorDestBlendFactor,NewState->AlphaSourceBlendFactor,NewState->AlphaDestBlendFactor);
	}
	else
	{
		GL.Disable(GL_BLEND);
	}

	// The alpha test is done by the pixel shaders.
	if( AlphaTest[0] != NewState->AlphaRef || AlphaTest[1] != NewState->AlphaTestFunc )
	{
		AlphaTest[0] = NewState->AlphaRef;
		AlphaTest[1] = NewState->AlphaTestFunc;
		AlphaTestSerial++;
	}
}
