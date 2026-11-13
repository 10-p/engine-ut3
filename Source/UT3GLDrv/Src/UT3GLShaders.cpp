/*=============================================================================
	UT3GLShaders.cpp: OpenGL shader RHI implementation: the game's Direct3D bytecode, run as GLSL.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

/** A place for a debugger's breakpoint: called where -gltrace finds something odd. */
void OpenGLTraceBreak()
{
	static volatile INT Count = 0;
	Count++;
}

FOpenGLShaderBase::FOpenGLShaderBase(const TArray<BYTE>& Code)
:	bTranslated(FALSE)
,	Shader(0)
,	bFailureLogged(FALSE)
{
	bTranslated = D3D9ToGLSL_Translate((const unsigned int*)&Code(0),Code.Num() / 4,Translation);
	if( !bTranslated )
	{
		debugf(NAME_Warning,TEXT("A shader cannot be translated to GLSL: %s"),ANSI_TO_TCHAR(Translation.Error));
		bFailureLogged = TRUE;
	}
}

FOpenGLShaderBase::~FOpenGLShaderBase()
{
	if( GOpenGLRHI )
	{
		GOpenGLRHI->OnShaderDeleted(this);
		if( Shader )
		{
			GL.DeleteShader(Shader);
		}
	}
}

FVertexShaderRHIRef FOpenGLDynamicRHI::CreateVertexShader(const TArray<BYTE>& Code)
{
	return new FOpenGLVertexShader(Code);
}

FPixelShaderRHIRef FOpenGLDynamicRHI::CreatePixelShader(const TArray<BYTE>& Code)
{
	return new FOpenGLPixelShader(Code);
}

/**
* Creates a bound shader state instance which encapsulates a decl, vertex shader, and pixel shader
* @param VertexDeclaration - existing vertex decl
* @param StreamStrides - optional stream strides
* @param VertexShader - existing vertex shader
* @param PixelShader - existing pixel shader
*/
FBoundShaderStateRHIRef FOpenGLDynamicRHI::CreateBoundShaderState(
	FVertexDeclarationRHIParamRef VertexDeclarationRHI, 
	DWORD* StreamStrides, 
	FVertexShaderRHIParamRef VertexShaderRHI, 
	FPixelShaderRHIParamRef PixelShaderRHI
	)
{
	DYNAMIC_CAST_OPENGLRESOURCE(VertexDeclaration,VertexDeclaration);
	DYNAMIC_CAST_OPENGLRESOURCE(VertexShader,VertexShader);
	DYNAMIC_CAST_OPENGLRESOURCE(PixelShader,PixelShader);

	if( GOpenGLTraceFrames > 0 && (!VertexShader || !VertexDeclaration) )
	{
		debugf(TEXT("gltrace: bound shader state created with declaration %p, vertex shader %p, pixel shader %p"),VertexDeclaration,VertexShader,PixelShader);
		OpenGLTraceBreak();
	}
	FOpenGLBoundShaderState* BoundShaderState = new FOpenGLBoundShaderState;
	BoundShaderState->VertexDeclaration = VertexDeclaration;
	BoundShaderState->VertexShader = VertexShader;
	BoundShaderState->PixelShader = PixelShader;
	return BoundShaderState;
}

void FOpenGLDynamicRHI::OnShaderDeleted(FOpenGLShaderBase* Shader)
{
	for( TMap<FOpenGLProgramKey,FOpenGLProgram*>::TIterator It(Programs); It; ++It )
	{
		if( It.Key().VertexShader == Shader || It.Key().PixelShader == Shader )
		{
			if( It.Value()->Program == CurrentProgram )
			{
				GL.UseProgram(0);
				CurrentProgram = 0;
			}
			GL.DeleteProgram(It.Value()->Program);
			delete It.Value();
			It.RemoveCurrent();
			// bound shader states look their program up again
			ProgramGeneration++;
		}
	}
}

/** Compiles the GLSL of a translated shader; 0 when the driver refuses it. */
static GLuint CompileShader(FOpenGLShaderBase* Shader,DWORD LinkedVaryingMask)
{
	FGLSLText Source;
	D3D9ToGLSL_Assemble(Shader->Translation,LinkedVaryingMask,FALSE,Source);

	const GLuint Object = GL.CreateShader(Shader->Translation.bVertexShader ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
	const GLchar* Text = *Source;
	GL.ShaderSource(Object,1,&Text,NULL);
	GL.CompileShader(Object);
	GLint bCompiled = 0;
	GL.GetShaderiv(Object,GL_COMPILE_STATUS,&bCompiled);
	if( !bCompiled )
	{
		if( !Shader->bFailureLogged )
		{
			ANSICHAR Log[1024];
			Log[0] = 0;
			GL.GetShaderInfoLog(Object,sizeof(Log),NULL,Log);
			debugf(NAME_Warning,TEXT("The OpenGL driver does not compile a translated shader: %s"),ANSI_TO_TCHAR(Log));
			Shader->bFailureLogged = TRUE;
		}
		GL.DeleteShader(Object);
		return 0;
	}
	return Object;
}

FOpenGLProgram* FOpenGLDynamicRHI::GetProgram(FOpenGLBoundShaderState* BoundShaderState)
{
	if( BoundShaderState->Program && BoundShaderState->ProgramGeneration == ProgramGeneration )
	{
		return BoundShaderState->Program;
	}

	FOpenGLShaderBase* VertexShader = BoundShaderState->VertexShader;
	FOpenGLShaderBase* PixelShader = BoundShaderState->PixelShader;
	if( !PixelShader )
	{
		// use special null pixel shader when PixelShader was set to NULL
		FPixelShaderRHIParamRef NullPixelShaderRHI = TShaderMapRef<FNULLPixelShader>(GetGlobalShaderMap())->GetPixelShader();
		DYNAMIC_CAST_OPENGLRESOURCE(PixelShader,NullPixelShader);
		PixelShader = NullPixelShader;
	}
	if( !VertexShader || !PixelShader )
	{
		return NULL;
	}

	FOpenGLProgramKey Key;
	Key.VertexShader = VertexShader;
	Key.PixelShader = PixelShader;
	FOpenGLProgram* Program = Programs.FindRef(Key);
	if( !Program )
	{
		Program = new FOpenGLProgram;
		appMemzero(Program,sizeof(FOpenGLProgram));
		Program->VertexConstantsLocation = Program->PixelConstantsLocation = Program->PosFixLocation = Program->AlphaTestLocation = -1;
		Programs.Set(Key,Program);

		if( VertexShader->bTranslated && PixelShader->bTranslated )
		{
			// The pixel shader is compiled once. The vertex shader declares the varyings its pixel shader reads,
			// so it is compiled for the pair.
			if( !PixelShader->Shader )
			{
				PixelShader->Shader = CompileShader(PixelShader,0);
			}
			const GLuint VertexObject = CompileShader(VertexShader,PixelShader->Translation.VaryingMask);
			if( PixelShader->Shader && VertexObject )
			{
				const GLuint Object = GL.CreateProgram();
				GL.AttachShader(Object,VertexObject);
				GL.AttachShader(Object,PixelShader->Shader);
				GL.LinkProgram(Object);
				GLint bLinked = 0;
				GL.GetProgramiv(Object,GL_LINK_STATUS,&bLinked);
				if( bLinked )
				{
					Program->Program = Object;
					Program->VertexConstantsLocation = GL.GetUniformLocation(Object,"vc");
					Program->PixelConstantsLocation = GL.GetUniformLocation(Object,"pc");
					Program->PosFixLocation = GL.GetUniformLocation(Object,"u_posfix");
					Program->AlphaTestLocation = GL.GetUniformLocation(Object,"u_alphatest");
					Program->NumVertexConstants = Min<INT>(VertexShader->Translation.NumConstants,MAX_VERTEX_CONSTANTS);
					Program->NumPixelConstants = Min<INT>(PixelShader->Translation.NumConstants,MAX_PIXEL_CONSTANTS);

					// Sampler register n reads texture unit n.
					GL.UseProgram(Object);
					CurrentProgram = Object;
					for( INT SamplerIndex=0; SamplerIndex<16; SamplerIndex++ )
					{
						if( PixelShader->Translation.SamplerMask & (1 << SamplerIndex) )
						{
							ANSICHAR Name[16];
							appSprintfANSI(Name,"ps%d",SamplerIndex);
							const GLint Location = GL.GetUniformLocation(Object,Name);
							if( Location >= 0 )
							{
								GL.Uniform1i(Location,SamplerIndex);
							}
						}
					}
				}
				else
				{
					ANSICHAR Log[1024];
					Log[0] = 0;
					GL.GetProgramInfoLog(Object,sizeof(Log),NULL,Log);
					debugf(NAME_Warning,TEXT("The OpenGL driver does not link a shader pair: %s"),ANSI_TO_TCHAR(Log));
					GL.DeleteProgram(Object);
				}
			}
			if( VertexObject )
			{
				// (the program keeps what it was linked from)
				GL.DeleteShader(VertexObject);
			}
		}
		OpenGLCheckError(TEXT("program link"));
	}

	BoundShaderState->Program = Program;
	BoundShaderState->ProgramGeneration = ProgramGeneration;
	return Program;
}
