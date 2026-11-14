/*=============================================================================
	UT3GLBuffers.cpp: OpenGL vertex declaration, vertex buffer and index buffer RHI implementation.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

/** Direct3D's D3DDECLUSAGE numbers, which D3D9ToGLSL's attribute locations are given for. */
static UINT TranslateUsage(BYTE Usage)
{
	switch(Usage)
	{
	case VEU_Position:			return 0;
	case VEU_BlendWeight:		return 1;
	case VEU_BlendIndices:		return 2;
	case VEU_Normal:			return 3;
	case VEU_TextureCoordinate:	return 5;
	case VEU_Tangent:			return 6;
	case VEU_Binormal:			return 7;
	case VEU_Color:				return 10;
	default:					return 255;
	};
}

FVertexDeclarationRHIRef FOpenGLDynamicRHI::CreateVertexDeclaration(const FVertexDeclarationElementList& Elements)
{
	FOpenGLVertexDeclaration* VertexDeclaration = new FOpenGLVertexDeclaration;
	VertexDeclaration->SwapColor[0] = VertexDeclaration->SwapColor[1] = 0.0f;
	for(UINT ElementIndex = 0;ElementIndex < Elements.Num();ElementIndex++)
	{
		const FVertexElement& Element = Elements(ElementIndex);
		FOpenGLVertexElement GLElement;
		GLElement.StreamIndex = Element.StreamIndex;
		GLElement.Offset = Element.Offset;
		const INT Location = D3D9ToGLSL_AttribLocation(TranslateUsage(Element.Usage),Element.UsageIndex);
		if( Location < 0 )
		{
			// no shader of the game reads such an element
			continue;
		}
		GLElement.Location = Location;
		GLElement.bSwapRedBlue = FALSE;
		switch(Element.Type)
		{
		case VET_Float1:		GLElement.Type = GL_FLOAT;			GLElement.Size = 1;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Float2:		GLElement.Type = GL_FLOAT;			GLElement.Size = 2;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Float3:		GLElement.Type = GL_FLOAT;			GLElement.Size = 3;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Float4:		GLElement.Type = GL_FLOAT;			GLElement.Size = 4;	GLElement.bNormalized = GL_FALSE; break;
		// (a packed normal reaches the shader as bytes, as with Direct3D's UBYTE4: the shader scales it)
		case VET_PackedNormal:	GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = 4;	GLElement.bNormalized = GL_FALSE; break;
		case VET_UByte4:		GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = 4;	GLElement.bNormalized = GL_FALSE; break;
		case VET_UByte4N:		GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = 4;	GLElement.bNormalized = GL_TRUE; break;
		// a colour is stored blue first
		case VET_Color:			GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = GOpenGLES ? 4 : GL_BGRA; GLElement.bNormalized = GL_TRUE; GLElement.bSwapRedBlue = GOpenGLES; break;
		case VET_Short2:		GLElement.Type = GL_SHORT;			GLElement.Size = 2;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Short2N:		GLElement.Type = GL_SHORT;			GLElement.Size = 2;	GLElement.bNormalized = GL_TRUE; break;
		case VET_Half2:			GLElement.Type = GL_HALF_FLOAT;		GLElement.Size = 2;	GLElement.bNormalized = GL_FALSE; break;
		default: appErrorf(TEXT("Unknown RHI vertex element type %u"),Element.Type);
		};
		VertexDeclaration->Elements.AddItem(GLElement);
		if( GLElement.bSwapRedBlue && (Location == GLSL_ATTRIB_Color0 || Location == GLSL_ATTRIB_Color0 + 1) )
		{
			VertexDeclaration->SwapColor[Location - GLSL_ATTRIB_Color0] = 1.0f;
		}
	}
	return VertexDeclaration;
}

/*-----------------------------------------------------------------------------
	Buffers.
-----------------------------------------------------------------------------*/

FOpenGLBufferBase::FOpenGLBufferBase(GLenum InTarget,UINT InSize,UBOOL bInDynamic,UINT InStride,const void* InitialData)
:	Buffer(0)
,	Target(InTarget)
,	Size(InSize)
,	bDynamic(bInDynamic)
,	Stride(InStride)
,	LockOffset(0)
,	LockSize(0)
,	bLockedReadOnly(FALSE)
{
	GL.GenBuffers(1,&Buffer);
	GL.BindBuffer(Target,Buffer);
	GL.BufferData(Target,Size,InitialData,bDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
}

FOpenGLBufferBase::~FOpenGLBufferBase()
{
	if( Buffer && GOpenGLRHI )
	{
		GL.DeleteBuffers(1,&Buffer);
	}
}

void* FOpenGLBufferBase::Lock(UINT Offset,UINT InSize,UBOOL bReadOnly)
{
	check(Offset + InSize <= Size);
	LockOffset = Offset;
	LockSize = InSize;
	bLockedReadOnly = bReadOnly;
	LockBuffer.Empty(InSize);
	LockBuffer.Add(InSize);
	if( bReadOnly && InSize )
	{
		GL.BindBuffer(Target,Buffer);
		if( GL.GetBufferSubData )
		{
			GL.GetBufferSubData(Target,Offset,InSize,&LockBuffer(0));
		}
		else if( GL.MapBufferRange && GL.UnmapBuffer )
		{
			// (OpenGL ES 3.0 reads a buffer by mapping it)
			const void* Mapped = GL.MapBufferRange(Target,Offset,InSize,GL_MAP_READ_BIT);
			if( Mapped )
			{
				appMemcpy(&LockBuffer(0),Mapped,InSize);
			}
			GL.UnmapBuffer(Target);
		}
	}
	return InSize ? &LockBuffer(0) : NULL;
}

void FOpenGLBufferBase::Unlock()
{
	if( !bLockedReadOnly && LockSize )
	{
		GL.BindBuffer(Target,Buffer);
		if( LockOffset == 0 && LockSize == Size )
		{
			// the whole buffer: a new store, so nothing waits for draws that use the old one
			GL.BufferData(Target,Size,&LockBuffer(0),bDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
		}
		else
		{
			GL.BufferSubData(Target,LockOffset,LockSize,&LockBuffer(0));
		}
	}
	LockBuffer.Empty();
	LockSize = 0;
}

FIndexBufferRHIRef FOpenGLDynamicRHI::CreateIndexBuffer(UINT Stride,UINT Size,FResourceArrayInterface* ResourceArray,UBOOL bIsDynamic)
{
	const void* InitialData = NULL;
	if( ResourceArray )
	{
		check(Size == ResourceArray->GetResourceDataSize());
		InitialData = ResourceArray->GetResourceData();
	}
	FOpenGLIndexBuffer* IndexBuffer = new FOpenGLIndexBuffer(Stride,Size,bIsDynamic,InitialData);
	if( ResourceArray )
	{
		// Discard the resource array's contents.
		ResourceArray->Discard();
	}
	return IndexBuffer;
}

void* FOpenGLDynamicRHI::LockIndexBuffer(FIndexBufferRHIParamRef IndexBufferRHI,UINT Offset,UINT Size)
{
	DYNAMIC_CAST_OPENGLRESOURCE(IndexBuffer,IndexBuffer);
	return IndexBuffer->Lock(Offset,Size,FALSE);
}

void FOpenGLDynamicRHI::UnlockIndexBuffer(FIndexBufferRHIParamRef IndexBufferRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(IndexBuffer,IndexBuffer);
	IndexBuffer->Unlock();
}

FVertexBufferRHIRef FOpenGLDynamicRHI::CreateVertexBuffer(UINT Size,FResourceArrayInterface* ResourceArray,UBOOL bIsDynamic)
{
	const void* InitialData = NULL;
	if( ResourceArray )
	{
		check(Size == ResourceArray->GetResourceDataSize());
		InitialData = ResourceArray->GetResourceData();
	}
	FOpenGLVertexBuffer* VertexBuffer = new FOpenGLVertexBuffer(Size,bIsDynamic,InitialData);
	if( ResourceArray )
	{
		// Discard the resource array's contents.
		ResourceArray->Discard();
	}
	return VertexBuffer;
}

void* FOpenGLDynamicRHI::LockVertexBuffer(FVertexBufferRHIParamRef VertexBufferRHI,UINT Offset,UINT Size,UBOOL bReadOnlyInsteadOfWriteOnly)
{
	DYNAMIC_CAST_OPENGLRESOURCE(VertexBuffer,VertexBuffer);
	return VertexBuffer->Lock(Offset,Size,bReadOnlyInsteadOfWriteOnly);
}

void FOpenGLDynamicRHI::UnlockVertexBuffer(FVertexBufferRHIParamRef VertexBufferRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(VertexBuffer,VertexBuffer);
	VertexBuffer->Unlock();
}
