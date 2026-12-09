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

FOpenGLVertexDeclarationKey::FOpenGLVertexDeclarationKey(const FVertexDeclarationElementList& Elements)
{
	Fields.Empty(Elements.Num() * 3);
	for(UINT ElementIndex = 0;ElementIndex < Elements.Num();ElementIndex++)
	{
		const FVertexElement& Element = Elements(ElementIndex);
		Fields.AddItem(Element.StreamIndex | (Element.Offset << 8) | (Element.Type << 16) | (Element.Usage << 24));
		Fields.AddItem(Element.UsageIndex | (Element.bUseInstanceIndex ? 0x100 : 0));
		Fields.AddItem(Element.NumVerticesPerInstance);
	}
	Hash = Fields.Num() ? appMemCrc(&Fields(0),Fields.Num() * sizeof(DWORD)) : 0;
}

UBOOL FOpenGLVertexDeclarationKey::operator==(const FOpenGLVertexDeclarationKey& Other) const
{
	if( Hash != Other.Hash || Fields.Num() != Other.Fields.Num() )
	{
		return FALSE;
	}
	for( INT Index=0; Index<Fields.Num(); Index++ )
	{
		if( Fields(Index) != Other.Fields(Index) )
		{
			return FALSE;
		}
	}
	return TRUE;
}

FVertexDeclarationRHIRef FOpenGLDynamicRHI::CreateVertexDeclaration(const FVertexDeclarationElementList& Elements)
{
	// (a declaration made again, as the terrain's is at each change of tessellation, keeps its vertex array objects)
	const FOpenGLVertexDeclarationKey Key(Elements);
	TRefCountPtr<FOpenGLVertexDeclaration>* Found = VertexDeclarations.Find(Key);
	if( Found )
	{
		return Found->GetReference();
	}

	FOpenGLVertexDeclaration* VertexDeclaration = new FOpenGLVertexDeclaration;
	VertexDeclaration->SwapRedBlueMask = 0;
	VertexDeclaration->StoredBits[0] = VertexDeclaration->StoredBits[1] = 0;
	VertexDeclaration->NumUsedStreams = 0;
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
		// Every format is one that graphics APIs read as it is (float, half float, normalized integers): integers the
		// shaders take as Direct3D's UBYTE4 and SHORT2 give them arrive normalized, and the vertex shader scales them back.
		DWORD Stored = GLSL_ATTRIB_STORED_AsRead;
		switch(Element.Type)
		{
		case VET_Float1:		GLElement.Type = GL_FLOAT;			GLElement.Size = 1;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Float2:		GLElement.Type = GL_FLOAT;			GLElement.Size = 2;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Float3:		GLElement.Type = GL_FLOAT;			GLElement.Size = 3;	GLElement.bNormalized = GL_FALSE; break;
		case VET_Float4:		GLElement.Type = GL_FLOAT;			GLElement.Size = 4;	GLElement.bNormalized = GL_FALSE; break;
		// (a packed normal reaches the shader as bytes, as with Direct3D's UBYTE4: the shader scales it)
		case VET_PackedNormal:	GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = 4;	GLElement.bNormalized = GL_TRUE; Stored = GLSL_ATTRIB_STORED_Bytes; break;
		case VET_UByte4:		GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = 4;	GLElement.bNormalized = GL_TRUE; Stored = GLSL_ATTRIB_STORED_Bytes; break;
		case VET_UByte4N:		GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = 4;	GLElement.bNormalized = GL_TRUE; break;
		// a colour is stored blue first
		case VET_Color:			GLElement.Type = GL_UNSIGNED_BYTE;	GLElement.Size = GOpenGLES ? 4 : GL_BGRA; GLElement.bNormalized = GL_TRUE; GLElement.bSwapRedBlue = GOpenGLES; break;
		// (signed 16-bit integers as unsigned ones: the same bits, and one conversion rule in every OpenGL)
		case VET_Short2:		GLElement.Type = GL_UNSIGNED_SHORT;	GLElement.Size = 2;	GLElement.bNormalized = GL_TRUE; Stored = GLSL_ATTRIB_STORED_Shorts; break;
		case VET_Short2N:		GLElement.Type = GL_SHORT;			GLElement.Size = 2;	GLElement.bNormalized = GL_TRUE; break;
		case VET_Half2:			GLElement.Type = GL_HALF_FLOAT;		GLElement.Size = 2;	GLElement.bNormalized = GL_FALSE; break;
		default: appErrorf(TEXT("Unknown RHI vertex element type %u"),Element.Type);
		};
		if( GLElement.bSwapRedBlue )
		{
			Stored = GLSL_ATTRIB_STORED_BlueFirst;
		}
		VertexDeclaration->StoredBits[0] |= (Stored & 1) << Location;
		VertexDeclaration->StoredBits[1] |= (Stored >> 1) << Location;
		VertexDeclaration->Elements.AddItem(GLElement);
		INT UsedIndex = 0;
		while( UsedIndex < VertexDeclaration->NumUsedStreams && VertexDeclaration->UsedStreams[UsedIndex] != GLElement.StreamIndex )
		{
			UsedIndex++;
		}
		if( UsedIndex == VertexDeclaration->NumUsedStreams && VertexDeclaration->NumUsedStreams >= 0 )
		{
			if( UsedIndex < FOpenGLVertexDeclaration::MAX_USED_STREAMS )
			{
				VertexDeclaration->UsedStreams[VertexDeclaration->NumUsedStreams++] = GLElement.StreamIndex;
			}
			else
			{
				VertexDeclaration->NumUsedStreams = -1;
			}
		}
		if( GLElement.bSwapRedBlue )
		{
			VertexDeclaration->SwapRedBlueMask |= 1 << Location;
		}
	}
	VertexDeclarations.Set(Key,VertexDeclaration);
	return VertexDeclaration;
}

FOpenGLVertexDeclaration::~FOpenGLVertexDeclaration()
{
	if( GOpenGLRHI )
	{
		GOpenGLRHI->OnVertexDeclarationDeleted(this);
	}
}

/*-----------------------------------------------------------------------------
	Vertex array objects.
-----------------------------------------------------------------------------*/

void FOpenGLDynamicRHI::BindDefaultVertexArray()
{
	if( CurrentVertexArray )
	{
		GL.BindVertexArray(VertexArray);
		CurrentVertexArray = NULL;
	}
}

/** The index buffer of the draw that follows, in the vertex array object that is bound. */
void FOpenGLDynamicRHI::BindIndexBuffer(GLuint Buffer)
{
	if( !CurrentVertexArray )
	{
		GL.BindBuffer(GL_ELEMENT_ARRAY_BUFFER,Buffer);
	}
	else if( CurrentVertexArray->ElementBuffer != Buffer || CurrentVertexArray->ElementBufferGeneration != IndexBufferGeneration )
	{
		GL.BindBuffer(GL_ELEMENT_ARRAY_BUFFER,Buffer);
		CurrentVertexArray->ElementBuffer = Buffer;
		CurrentVertexArray->ElementBufferGeneration = IndexBufferGeneration;
	}
}

void FOpenGLDynamicRHI::DeleteVertexArray(FOpenGLVertexArray* Array)
{
	if( CurrentVertexArray == Array )
	{
		BindDefaultVertexArray();
	}
	GL.DeleteVertexArrays(1,&Array->VertexArray);
	for( INT Index=0; Index<FOpenGLVertexDeclaration::MAX_USED_STREAMS; Index++ )
	{
		if( Array->Buffers[Index] )
		{
			Array->Buffers[Index]->VertexArrays.RemoveItem(Array);
		}
	}
	VertexArrays.RemoveKey(Array->Key);
	delete Array;
}

void FOpenGLDynamicRHI::OnVertexBufferDeleted(FOpenGLVertexBuffer* VertexBuffer)
{
	while( VertexBuffer->VertexArrays.Num() )
	{
		DeleteVertexArray(VertexBuffer->VertexArrays.Last());
	}
}

void FOpenGLDynamicRHI::OnIndexBufferDeleted()
{
	IndexBufferGeneration++;
}

void FOpenGLDynamicRHI::OnVertexDeclarationDeleted(const FOpenGLVertexDeclaration* Declaration)
{
	TArray<FOpenGLVertexArray*> Arrays;
	for( TSet<FOpenGLVertexArray*,FOpenGLVertexArrayKeyFuncs>::TIterator It(VertexArrays); It; ++It )
	{
		if( (*It)->Key.Declaration == Declaration )
		{
			Arrays.AddItem(*It);
		}
	}
	for( INT Index=0; Index<Arrays.Num(); Index++ )
	{
		DeleteVertexArray(Arrays(Index));
	}
}

FOpenGLVertexBuffer::~FOpenGLVertexBuffer()
{
	if( GOpenGLRHI )
	{
		GOpenGLRHI->OnVertexBufferDeleted(this);
	}
}

/*-----------------------------------------------------------------------------
	Buffers.
-----------------------------------------------------------------------------*/

/** An index buffer is bound in a vertex array object: the one for everything is where a buffer is filled. */
static void BindBufferToFill(GLenum Target,GLuint Buffer)
{
	if( Target == GL_ELEMENT_ARRAY_BUFFER && GOpenGLRHI )
	{
		GOpenGLRHI->BindDefaultVertexArray();
	}
	GL.BindBuffer(Target,Buffer);
}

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
	BindBufferToFill(Target,Buffer);
	GL.BufferData(Target,Size,InitialData,bDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
	appMemzero(FirstBytes,sizeof(FirstBytes));
	if( InitialData )
	{
		appMemcpy(FirstBytes,InitialData,Min<UINT>(Size,NUM_FIRST_BYTES));
	}
}

FOpenGLBufferBase::~FOpenGLBufferBase()
{
	if( Buffer && GOpenGLRHI )
	{
		if( Target == GL_ELEMENT_ARRAY_BUFFER )
		{
			GOpenGLRHI->OnIndexBufferDeleted();
		}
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
		BindBufferToFill(Target,Buffer);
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
		if( LockOffset < NUM_FIRST_BYTES )
		{
			appMemcpy(FirstBytes + LockOffset,&LockBuffer(0),Min<UINT>(LockSize,NUM_FIRST_BYTES - LockOffset));
		}
		BindBufferToFill(Target,Buffer);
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
	// (edges made from what the buffer held)
	IndexBuffer->WireLines.Empty();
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
