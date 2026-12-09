/*=============================================================================
	UT3GLCommands.cpp: OpenGL RHI commands implementation.
=============================================================================*/

#include "UT3GLDrvPrivate.h"
#include "EngineParticleClasses.h"

// Vertex state.

void FOpenGLDynamicRHI::SetStreamSource(UINT StreamIndex,FVertexBufferRHIParamRef VertexBufferRHI,UINT Stride,UBOOL bUseInstanceIndex,UINT NumVerticesPerInstance,UINT NumInstances)
{
	DYNAMIC_CAST_OPENGLRESOURCE(VertexBuffer,VertexBuffer);
	check(StreamIndex < MAX_STREAMS);
	// As Direct3D's stream frequencies: a stream of instance data advances once per instance, and the stream of
	// vertices says how many instances the draw makes.
	Streams[StreamIndex].VertexBuffer = VertexBuffer;
	Streams[StreamIndex].Stride = Stride;
	Streams[StreamIndex].bInstanceData = bUseInstanceIndex;
	Streams[StreamIndex].NumInstances = bUseInstanceIndex ? 1 : Max<UINT>(NumInstances,1);
}

// Rasterizer state.

void FOpenGLDynamicRHI::SetViewport(UINT MinX,UINT MinY,FLOAT MinZ,UINT MaxX,UINT MaxY,FLOAT MaxZ)
{
	if( MaxX > MinX && MaxY > MinY )
	{
		// Render targets are addressed from their top row, as Direct3D does: the same numbers.
		ViewportX = MinX;
		ViewportY = MinY;
		ViewportSizeX = MaxX - MinX;
		ViewportSizeY = MaxY - MinY;
		GL.Viewport(ViewportX,ViewportY,ViewportSizeX,ViewportSizeY);
		if( GL.DepthRange )
		{
			GL.DepthRange(MinZ,MaxZ);
		}
		else
		{
			GL.DepthRangef(MinZ,MaxZ);
		}

		// Half a pixel of this viewport, for the vertex shaders (see D3D9ToGLSL).
		const FLOAT NewX = 1.0f / ViewportSizeX;
		const FLOAT NewY = 1.0f / ViewportSizeY;
		if( PosFix[0] != NewX || PosFix[1] != NewY )
		{
			PosFix[0] = NewX;
			PosFix[1] = NewY;
			PosFixSerial++;
		}
	}
}

void FOpenGLDynamicRHI::SetScissorRect(UBOOL bEnable,UINT MinX,UINT MinY,UINT MaxX,UINT MaxY)
{
	// Defined in UnPlayer.cpp. Used here to disable scissors when doing highres screenshots.
	extern UBOOL GIsTiledScreenshot;
	bEnable = GIsTiledScreenshot ? FALSE : bEnable;

	bScissorEnabled = bEnable;
	if(bEnable)
	{
		ScissorX = MinX;
		ScissorY = MinY;
		ScissorSizeX = MaxX > MinX ? MaxX - MinX : 0;
		ScissorSizeY = MaxY > MinY ? MaxY - MinY : 0;
		GL.Scissor(ScissorX,ScissorY,ScissorSizeX,ScissorSizeY);
		GL.Enable(GL_SCISSOR_TEST);
	}
	else
	{
		GL.Disable(GL_SCISSOR_TEST);
	}
}

/**
 * Set depth bounds test state.
 * An optimization: lights are right without it, so nothing is done.
 */
void FOpenGLDynamicRHI::SetDepthBoundsTest(UBOOL bEnable, const FVector4 &ClipSpaceNearPos, const FVector4 &ClipSpaceFarPos)
{
}

// Shader state.

/**
* Set bound shader state. This will set the vertex decl/shader, and pixel shader
* @param BoundShaderState - state resource
*/
void FOpenGLDynamicRHI::SetBoundShaderState(FBoundShaderStateRHIParamRef BoundShaderStateRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(BoundShaderState,BoundShaderState);
	CurrentBoundShaderState = BoundShaderState;
}

void FOpenGLDynamicRHI::SetSamplerState(FPixelShaderRHIParamRef PixelShaderRHI,UINT TextureIndex,UINT SamplerIndex,FSamplerStateRHIParamRef NewStateRHI,FTextureRHIParamRef NewTextureRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(SamplerState,NewState);
	DYNAMIC_CAST_OPENGLRESOURCE(Texture,NewTexture);
	check(TextureIndex < MAX_TEXTURE_UNITS);

	GL.ActiveTexture(GL_TEXTURE0 + TextureIndex);
	if( NewTexture )
	{
		GL.BindTexture(NewTexture->Target,NewTexture->Texture);
		TraceUnitTexture[TextureIndex] = NewTexture->Texture;
		TraceUnitSizeX[TextureIndex] = NewTexture->SizeX;
		TraceUnitSizeY[TextureIndex] = NewTexture->SizeY;
	}
	else
	{
		// (Direct3D samples nothing through a sampler set with no texture; OpenGL would sample what was bound last)
		GL.BindTexture(GL_TEXTURE_2D,0);
		GL.BindTexture(GL_TEXTURE_CUBE_MAP,0);
	}
	bTraceUnitNoTexture[TextureIndex] = (NewTexture == NULL);
	if( GL.BindSampler && NewTexture && NewTexture->Format == PF_FilteredShadowDepth )
	{
		// (a sampler object has a comparison mode of its own, none: the texture's own state is used)
		GL.BindSampler(TextureIndex,0);
		ApplySamplerToTexture(NewTexture,NewState);
	}
	else if( GL.BindSampler )
	{
		GL.BindSampler(TextureIndex,NewState ? NewState->Sampler : 0);
	}
	else if( NewTexture )
	{
		ApplySamplerToTexture(NewTexture,NewState);
	}
}

void FOpenGLDynamicRHI::SetVertexShaderParameter(FVertexShaderRHIParamRef VertexShaderRHI,UINT BufferIndex,UINT BaseIndex,UINT NumBytes,const void* NewValue)
{
	// Direct3D's registers belong to the device, not to a shader: they are kept here and given to the program that draws.
	const UINT FirstRegister = BaseIndex / NumBytesPerShaderRegister;
	const UINT NumRegisters = (NumBytes + NumBytesPerShaderRegister - 1) / NumBytesPerShaderRegister;
	if( FirstRegister + NumRegisters <= MAX_VERTEX_CONSTANTS )
	{
		// a value that does not fill its last register leaves zeros there
		VertexConstants[FirstRegister + NumRegisters - 1][0] = VertexConstants[FirstRegister + NumRegisters - 1][1] = 0.0f;
		VertexConstants[FirstRegister + NumRegisters - 1][2] = VertexConstants[FirstRegister + NumRegisters - 1][3] = 0.0f;
		appMemcpy(VertexConstants[FirstRegister],NewValue,NumBytes);
		VertexConstantsSerial++;
	}
}

void FOpenGLDynamicRHI::SetPixelShaderParameter(FPixelShaderRHIParamRef PixelShader,UINT BufferIndex,UINT BaseIndex,UINT NumBytes,const void* NewValue)
{
	const UINT FirstRegister = BaseIndex / NumBytesPerShaderRegister;
	const UINT NumRegisters = (NumBytes + NumBytesPerShaderRegister - 1) / NumBytesPerShaderRegister;
	if( FirstRegister + NumRegisters <= MAX_PIXEL_CONSTANTS )
	{
		PixelConstants[FirstRegister + NumRegisters - 1][0] = PixelConstants[FirstRegister + NumRegisters - 1][1] = 0.0f;
		PixelConstants[FirstRegister + NumRegisters - 1][2] = PixelConstants[FirstRegister + NumRegisters - 1][3] = 0.0f;
		appMemcpy(PixelConstants[FirstRegister],NewValue,NumBytes);
		PixelConstantsSerial++;
	}
}

/**
 * Set engine shader parameters for the view.
 * @param View					The current view
 * @param ViewProjectionMatrix	Matrix that transforms from world space to projection space for the view
 * @param ViewOrigin			World space position of the view's origin
 */
void FOpenGLDynamicRHI::SetViewParameters( const FSceneView* View, const FMatrix& ViewProjectionMatrix, const FVector4& ViewOrigin )
{
	appMemcpy(VertexConstants[VSR_ViewProjMatrix],&ViewProjectionMatrix,sizeof(FLOAT) * 16);
	appMemcpy(VertexConstants[VSR_ViewOrigin],&ViewOrigin,sizeof(FLOAT) * 4);
	VertexConstantsSerial++;

	if (GSupportsDepthTextures)
	{
		appMemcpy(PixelConstants[PSR_MinZ_MaxZ_Ratio],&View->InvDeviceZToWorldZTransform,sizeof(FLOAT) * 4);
	}
	appMemcpy(PixelConstants[PSR_ScreenPositionScaleBias],&View->ScreenPositionScaleBias,sizeof(FLOAT) * 4);
	PixelConstantsSerial++;
}

/**
 * Not used on PC
 */
void FOpenGLDynamicRHI::SetViewPixelParameters(const FSceneView* View,FPixelShaderRHIParamRef PixelShader,const class FShaderParameter* SceneDepthCalcParameter,const class FShaderParameter* ScreenPositionScaleBiasParameter)
{
}
void FOpenGLDynamicRHI::SetRenderTargetBias( FLOAT ColorBias )
{
}
void FOpenGLDynamicRHI::SetShaderRegisterAllocation(UINT NumVertexShaderRegisters, UINT NumPixelShaderRegisters)
{
}
void FOpenGLDynamicRHI::ReduceTextureCachePenalty( FPixelShaderRHIParamRef PixelShader )
{
}

// Output state.

void FOpenGLDynamicRHI::SetColorWriteEnable(UBOOL bEnable)
{
	SetColorWriteMask(bEnable ? CW_RGBA : 0);
}

void FOpenGLDynamicRHI::SetColorWriteMask(UINT InColorWriteMask)
{
	ColorWriteMask = InColorWriteMask;
	GL.ColorMask(
		(ColorWriteMask & CW_RED) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_GREEN) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_BLUE) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_ALPHA) ? GL_TRUE : GL_FALSE);
}

// Not supported
void FOpenGLDynamicRHI::BeginHiStencilRecord() { }
void FOpenGLDynamicRHI::BeginHiStencilPlayback() { }
void FOpenGLDynamicRHI::EndHiStencil() { }

// Occlusion queries.

FOpenGLOcclusionQuery::FOpenGLOcclusionQuery()
:	Query(0)
,	Result(0)
,	bResultIsCached(FALSE)
,	bIssued(FALSE)
{
	// (no queries, as in OpenGL ES 2.0 without GL_EXT_occlusion_query_boolean: everything asked about counts as seen)
	if( GL.GenQueries )
	{
		GL.GenQueries(1,&Query);
	}
}

FOpenGLOcclusionQuery::~FOpenGLOcclusionQuery()
{
	if( Query && GOpenGLRHI )
	{
		GL.DeleteQueries(1,&Query);
	}
}

FOcclusionQueryRHIRef FOpenGLDynamicRHI::CreateOcclusionQuery()
{
	return new FOpenGLOcclusionQuery;
}

void FOpenGLDynamicRHI::ResetOcclusionQuery(FOcclusionQueryRHIParamRef OcclusionQueryRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(OcclusionQuery,OcclusionQuery);
	OcclusionQuery->bResultIsCached = FALSE;
}

UBOOL FOpenGLDynamicRHI::GetOcclusionQueryResult(FOcclusionQueryRHIParamRef OcclusionQueryRHI,DWORD& OutNumPixels,UBOOL bWait)
{
	DYNAMIC_CAST_OPENGLRESOURCE(OcclusionQuery,OcclusionQuery);

	UBOOL bSuccess = TRUE;
	if(!OcclusionQuery->bResultIsCached)
	{
		if( !OcclusionQuery->bIssued )
		{
			// nothing was asked
			bSuccess = FALSE;
		}
		else
		{
			if( !GL.GetQueryObjectuiv )
			{
				OcclusionQuery->Result = 1;
				OcclusionQuery->bResultIsCached = TRUE;
				OutNumPixels = OcclusionQuery->Result;
				return TRUE;
			}
			GLuint bAvailable = GL_TRUE;
			// (in a browser a result only arrives once this thread has been back in its event loop: never wait)
			if( !bWait || PLATFORM_WEB )
			{
				GL.GetQueryObjectuiv(OcclusionQuery->Query,GL_QUERY_RESULT_AVAILABLE,&bAvailable);
			}
			if( bAvailable )
			{
				GLuint NumSamples = 0;
				GL.GetQueryObjectuiv(OcclusionQuery->Query,GL_QUERY_RESULT,&NumSamples);
				OcclusionQuery->Result = NumSamples;
				OcclusionQuery->bResultIsCached = TRUE;
			}
			else
			{
				bSuccess = FALSE;
			}
		}
	}

	OutNumPixels = OcclusionQuery->Result;
	return bSuccess;
}

void FOpenGLDynamicRHI::BeginOcclusionQuery(FOcclusionQueryRHIParamRef OcclusionQueryRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(OcclusionQuery,OcclusionQuery);
	// (OpenGL ES counts no samples: it says whether any passed, and the result is 1 or 0)
	if( GL.BeginQuery )
	{
		GL.BeginQuery(GOpenGLES ? GL_ANY_SAMPLES_PASSED : GL_SAMPLES_PASSED,OcclusionQuery->Query);
	}
}

void FOpenGLDynamicRHI::EndOcclusionQuery(FOcclusionQueryRHIParamRef OcclusionQueryRHI)
{
	DYNAMIC_CAST_OPENGLRESOURCE(OcclusionQuery,OcclusionQuery);
	if( GL.EndQuery )
	{
		GL.EndQuery(GOpenGLES ? GL_ANY_SAMPLES_PASSED : GL_SAMPLES_PASSED);
	}
	OcclusionQuery->bIssued = TRUE;
}

// Primitive drawing.

static GLenum GetGLPrimitiveType(UINT PrimitiveType)
{
	switch(PrimitiveType)
	{
	case PT_TriangleList: return GL_TRIANGLES;
	case PT_TriangleStrip: return GL_TRIANGLE_STRIP;
	case PT_LineList: return GL_LINES;
	default: appErrorf(TEXT("Unknown primitive type: %u"),PrimitiveType);
	};
	return GL_TRIANGLES;
}

static UINT GetVertexCount(UINT PrimitiveType,UINT NumPrimitives)
{
	switch(PrimitiveType)
	{
	case PT_TriangleStrip: return NumPrimitives + 2;
	case PT_LineList: return NumPrimitives * 2;
	default: return NumPrimitives * 3;
	};
}

/*-----------------------------------------------------------------------------
	Wireframe without a polygon mode.

	OpenGL ES (WebGL) has no polygon mode: a draw of triangles in Direct3D's wireframe fill mode is drawn as the
	triangles' edges, a line list made once from the triangles' indices and kept (the editor's wireframe views draw
	the same meshes frame after frame).
-----------------------------------------------------------------------------*/

UBOOL FOpenGLDynamicRHI::DrawsWireLines(UINT PrimitiveType) const
{
	return !GL.PolygonMode && bRasterizerStateKnown && RasterizerFillMode == FM_Wireframe
		&& (PrimitiveType == PT_TriangleList || PrimitiveType == PT_TriangleStrip);
}

/** Each triangle's three edges, from the triangles' indices (a list, or a strip's triangles in turn). */
template<typename IndexType>
static void MakeWireLines(const IndexType* Triangles,UINT PrimitiveType,UINT NumPrimitives,TArray<BYTE>& OutLines)
{
	OutLines.Empty(NumPrimitives * 6 * sizeof(IndexType));
	OutLines.Add(NumPrimitives * 6 * sizeof(IndexType));
	IndexType* Lines = (IndexType*)&OutLines(0);
	for( UINT Primitive = 0; Primitive < NumPrimitives; Primitive++ )
	{
		const IndexType* Triangle = PrimitiveType == PT_TriangleStrip ? Triangles + Primitive : Triangles + Primitive * 3;
		*Lines++ = Triangle[0];
		*Lines++ = Triangle[1];
		*Lines++ = Triangle[1];
		*Lines++ = Triangle[2];
		*Lines++ = Triangle[2];
		*Lines++ = Triangle[0];
	}
}

/** Each triangle's edges for a draw that takes the vertices in order: the indices are the triangles' own. */
template<typename IndexType>
static void MakeWirePattern(UINT PrimitiveType,UINT NumPrimitives,TArray<BYTE>& OutLines)
{
	const UINT NumIndices = PrimitiveType == PT_TriangleStrip ? NumPrimitives + 2 : NumPrimitives * 3;
	TArray<IndexType> Triangles;
	Triangles.Add(NumIndices);
	for( UINT Index = 0; Index < NumIndices; Index++ )
	{
		Triangles(Index) = (IndexType)Index;
	}
	MakeWireLines<IndexType>(&Triangles(0),PrimitiveType,NumPrimitives,OutLines);
}

const FOpenGLWireLines* FOpenGLDynamicRHI::GetWireLines(FOpenGLIndexBuffer* IndexBuffer,UINT PrimitiveType,UINT StartIndex,UINT NumPrimitives)
{
	const QWORD Key = ((QWORD)StartIndex << 32) | ((QWORD)NumPrimitives << 1) | (PrimitiveType == PT_TriangleStrip ? 1 : 0);
	FOpenGLWireLines* Lines = IndexBuffer->WireLines.Find(Key);
	if( Lines )
	{
		return Lines;
	}
	const UINT NumIndices = GetVertexCount(PrimitiveType,NumPrimitives);
	const UINT Stride = IndexBuffer->Stride;
	if( !NumPrimitives || (StartIndex + NumIndices) * Stride > IndexBuffer->Size )
	{
		return NULL;
	}
	// (the triangles' indices, read back from the card once)
	const void* Triangles = IndexBuffer->Lock(StartIndex * Stride,NumIndices * Stride,TRUE);
	TArray<BYTE> LineData;
	if( Stride == sizeof(WORD) )
	{
		MakeWireLines<WORD>((const WORD*)Triangles,PrimitiveType,NumPrimitives,LineData);
	}
	else
	{
		MakeWireLines<DWORD>((const DWORD*)Triangles,PrimitiveType,NumPrimitives,LineData);
	}
	IndexBuffer->Unlock();
	FOpenGLWireLines NewLines;
	NewLines.Buffer = new FOpenGLBufferBase(GL_ELEMENT_ARRAY_BUFFER,LineData.Num(),FALSE,Stride,&LineData(0));
	NewLines.NumIndices = LineData.Num() / Stride;
	return &IndexBuffer->WireLines.Set(Key,NewLines);
}

const FOpenGLWireLines* FOpenGLDynamicRHI::GetWirePattern(UINT PrimitiveType,UINT NumPrimitives)
{
	const QWORD Key = ((QWORD)NumPrimitives << 1) | (PrimitiveType == PT_TriangleStrip ? 1 : 0);
	FOpenGLWireLines* Lines = WirePatterns.Find(Key);
	if( Lines )
	{
		return Lines;
	}
	if( !NumPrimitives )
	{
		return NULL;
	}
	const UINT Stride = GetVertexCount(PrimitiveType,NumPrimitives) <= 0x10000 ? sizeof(WORD) : sizeof(DWORD);
	TArray<BYTE> LineData;
	if( Stride == sizeof(WORD) )
	{
		MakeWirePattern<WORD>(PrimitiveType,NumPrimitives,LineData);
	}
	else
	{
		MakeWirePattern<DWORD>(PrimitiveType,NumPrimitives,LineData);
	}
	FOpenGLWireLines NewLines;
	NewLines.Buffer = new FOpenGLBufferBase(GL_ELEMENT_ARRAY_BUFFER,LineData.Num(),FALSE,Stride,&LineData(0));
	NewLines.NumIndices = LineData.Num() / Stride;
	return &WirePatterns.Set(Key,NewLines);
}

/** What the vertex shader reads for this element from these bytes: OpenGL's conversion of one entry, (0,0,0,1) filled. */
static void GetAttribValue(const FOpenGLVertexElement& Element,const BYTE* Data,FLOAT* Out)
{
	Out[0] = Out[1] = Out[2] = 0.0f;
	Out[3] = 1.0f;
	// (a colour stored blue first, GL_BGRA, is turned to red first as OpenGL turns it)
	const INT NumComponents = Element.Size == GL_BGRA ? 4 : Element.Size;
	for( INT Index=0; Index<NumComponents; Index++ )
	{
		switch( Element.Type )
		{
		case GL_FLOAT:			{ FLOAT V; appMemcpy(&V,Data + Index * 4,4); Out[Index] = V; break; }
		case GL_HALF_FLOAT:		{ WORD V; appMemcpy(&V,Data + Index * 2,2); Out[Index] = FFloat16(V); break; }
		case GL_UNSIGNED_BYTE:	{ const BYTE V = Data[Element.Size == GL_BGRA && Index < 3 ? 2 - Index : Index]; Out[Index] = Element.bNormalized ? V / 255.0f : V; break; }
		case GL_UNSIGNED_SHORT:	{ WORD V; appMemcpy(&V,Data + Index * 2,2); Out[Index] = Element.bNormalized ? V / 65535.0f : V; break; }
		case GL_SHORT:			{ SWORD V; appMemcpy(&V,Data + Index * 2,2); Out[Index] = Element.bNormalized ? Max(V / 32767.0f,-1.0f) : V; break; }
		}
	}
}

/** The bytes OpenGL reads for one entry of this element. */
static INT GetAttribBytes(const FOpenGLVertexElement& Element)
{
	const INT NumComponents = Element.Size == GL_BGRA ? 4 : Element.Size;
	return NumComponents * (Element.Type == GL_FLOAT ? 4 : Element.Type == GL_UNSIGNED_BYTE ? 1 : 2);
}

void FOpenGLDynamicRHI::SetConstantAttribs(DWORD Mask)
{
	const TArray<FOpenGLVertexElement>& Elements = CurrentBoundShaderState->VertexDeclaration->Elements;
	for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
	{
		const FOpenGLVertexElement& Element = Elements(ElementIndex);
		const FOpenGLVertexBuffer* VertexBuffer = Streams[Element.StreamIndex].VertexBuffer;
		if( !(Mask & (1 << Element.Location)) || !VertexBuffer )
		{
			continue;
		}
		FLOAT Value[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		if( Element.Offset + GetAttribBytes(Element) <= FOpenGLBufferBase::NUM_FIRST_BYTES )
		{
			GetAttribValue(Element,VertexBuffer->FirstBytes + Element.Offset,Value);
		}
		else
		{
			static UBOOL bWarned = FALSE;
			if( !bWarned )
			{
				bWarned = TRUE;
				debugf(NAME_Warning,TEXT("OpenGL renderer: an element of a stride-0 stream lies past the bytes kept of its buffer (offset %u): (0,0,0,1)"),Element.Offset);
			}
		}
		if( !(AttribValuesSet & (1 << Element.Location)) || appMemcmp(AttribValues[Element.Location],Value,sizeof(Value)) != 0 )
		{
			GL.VertexAttrib4fv(Element.Location,Value);
			appMemcpy(AttribValues[Element.Location],Value,sizeof(Value));
			AttribValuesSet |= 1 << Element.Location;
		}
	}
}

UBOOL FOpenGLDynamicRHI::PrepareDraw(INT BaseVertexIndex,GLuint OverrideVertexBuffer,UINT OverrideStride)
{
	if( !CurrentBoundShaderState )
	{
		return FALSE;
	}
	if( CurrentBoundShaderState->VertexDeclaration )
	{
		// how the attributes are stored, for whichever program draws
		const FLOAT StoredLow = (FLOAT)CurrentBoundShaderState->VertexDeclaration->StoredBits[0];
		const FLOAT StoredHigh = (FLOAT)CurrentBoundShaderState->VertexDeclaration->StoredBits[1];
		if( PosFix[2] != StoredLow || PosFix[3] != StoredHigh )
		{
			PosFix[2] = StoredLow;
			PosFix[3] = StoredHigh;
			PosFixSerial++;
		}
	}
	// A driver built on this one draws what it covers with a program of its own; the rest follows.
	const UBOOL bSimple = PrepareSubstituteProgram();
	if( !bSimple && GOpenGLSimpleSession )
	{
		// (the simple renderer's session draws with such programs only)
		return FALSE;
	}
	FOpenGLProgram* Program = bSimple ? NULL : GetProgram(CurrentBoundShaderState);
	if( !bSimple && (!Program || !Program->Program) )
	{
		if( OPENGL_TRACING && GOpenGLTraceSkippedDraws < 8 )
		{
			FOpenGLShaderBase* VS = CurrentBoundShaderState->VertexShader;
			FOpenGLShaderBase* PS = CurrentBoundShaderState->PixelShader;
			debugf(TEXT("gltrace: draw skipped: program %s, vertex shader %s (%s), pixel shader %s (%s)"),
				!Program ? TEXT("none") : TEXT("not linked"),
				!VS ? TEXT("none") : VS->bTranslated ? TEXT("translated") : TEXT("not translated"),VS ? ANSI_TO_TCHAR(VS->Translation.Error) : TEXT(""),
				!PS ? TEXT("none") : PS->bTranslated ? TEXT("translated") : TEXT("not translated"),PS ? ANSI_TO_TCHAR(PS->Translation.Error) : TEXT(""));
		}
		GOpenGLTraceSkippedDraws++;
		return FALSE;
	}
#if PLATFORM_WEB
	if( UnusedClearDepthTarget && UnusedClearDepthTarget == CurrentDepthTarget )
	{
		UnusedClearDepthTarget = NULL;
	}
#endif
	GOpenGLTraceDraws++;
	if( OPENGL_TRACING && !bSimple )
	{
		// the program's two shaders, then each unit's texture (GL name and size; "kept" where the engine set no
		// texture and the one before stays bound)
		FString Units;
		for( INT Unit = 0; Unit < 8; Unit++ )
		{
			if( TraceUnitTexture[Unit] || bTraceUnitNoTexture[Unit] )
			{
				Units += FString::Printf(TEXT(" %i:%u(%ux%u)%s"),Unit,TraceUnitTexture[Unit],TraceUnitSizeX[Unit],TraceUnitSizeY[Unit],bTraceUnitNoTexture[Unit] ? TEXT("kept") : TEXT(""));
			}
		}
		if( CurrentRenderTarget && CurrentRenderTarget->bBackBuffer && CurrentRenderTarget->NumSamples <= 1 && GOpenGLTracePixelX >= 0 )
		{
			// the back buffer at the traced pixel before this draw
			BYTE Bytes[4] = { 0, 0, 0, 0 };
			GL.BindFramebuffer(GOpenGLES2 ? GL_FRAMEBUFFER : GL_READ_FRAMEBUFFER,CurrentFramebuffer);
			GL.ReadPixels(Min<INT>(GOpenGLTracePixelX,CurrentRenderTarget->SizeX - 1),Min<INT>(GOpenGLTracePixelY,CurrentRenderTarget->SizeY - 1),1,1,GL_RGBA,GL_UNSIGNED_BYTE,Bytes);
			Units += FString::Printf(TEXT(", back buffer before: %u %u %u %u"),Bytes[0],Bytes[1],Bytes[2],Bytes[3]);
		}
		FOpenGLShaderBase* VS = CurrentBoundShaderState->VertexShader;
		FOpenGLShaderBase* PS = CurrentBoundShaderState->PixelShader;
		debugf(TEXT("gltrace: draw: %016llX %016llX, %u primitives of index buffer %u, declaration %08X%s"),VS ? VS->CodeHash : 0,PS ? PS->CodeHash : 0,
			TracePrimitives,TraceIndexBuffer,(UINT)(PTRINT)CurrentBoundShaderState->VertexDeclaration.GetReference(),*Units);
		TracePrimitives = TraceIndexBuffer = 0;
	}

	if( !bSimple )
	{
		if( CurrentProgram != Program->Program )
		{
			GL.UseProgram(Program->Program);
			CurrentProgram = Program->Program;
		}

		// The registers and the states that live in uniforms, where the program does not have their current values.
		if( Program->VertexConstantsLocation >= 0 && Program->VertexConstantsSerial != VertexConstantsSerial )
		{
			GL.Uniform4fv(Program->VertexConstantsLocation,Program->NumVertexConstants,VertexConstants[0]);
			Program->VertexConstantsSerial = VertexConstantsSerial;
		}
		if( Program->PixelConstantsLocation >= 0 && Program->PixelConstantsSerial != PixelConstantsSerial )
		{
			GL.Uniform4fv(Program->PixelConstantsLocation,Program->NumPixelConstants,PixelConstants[0]);
			Program->PixelConstantsSerial = PixelConstantsSerial;
		}
		if( Program->PosFixLocation >= 0 && Program->PosFixSerial != PosFixSerial )
		{
			GL.Uniform4fv(Program->PosFixLocation,1,PosFix);
			Program->PosFixSerial = PosFixSerial;
		}
		if( Program->AlphaTestLocation >= 0 && Program->AlphaTestSerial != AlphaTestSerial )
		{
			GL.Uniform4fv(Program->AlphaTestLocation,1,AlphaTest);
			Program->AlphaTestSerial = AlphaTestSerial;
		}
	}

	PendingInstances = 1;
	const FOpenGLVertexDeclaration* Declaration = CurrentBoundShaderState->VertexDeclaration;
	const TArray<FOpenGLVertexElement>& Elements = Declaration->Elements;

	// A draw from the vertex streams: the vertex array object that has these buffers, made at its first draw.
	if( !OverrideVertexBuffer && GL.DeleteVertexArrays && Declaration->NumUsedStreams >= 0 )
	{
		FOpenGLVertexArrayKey Key;
		appMemzero(&Key,sizeof(Key));
		Key.Declaration = Declaration;
		Key.BaseVertexIndex = BaseVertexIndex;
		for( INT UsedIndex=0; UsedIndex<Declaration->NumUsedStreams; UsedIndex++ )
		{
			const FStream& Stream = Streams[Declaration->UsedStreams[UsedIndex]];
			if( Stream.VertexBuffer )
			{
				Key.Buffers[UsedIndex] = Stream.VertexBuffer->Buffer;
				Key.Strides[UsedIndex] = Stream.Stride | (Stream.bInstanceData ? 0x80000000u : 0);
				PendingInstances = Max(PendingInstances,Stream.NumInstances);
			}
		}
		if( CurrentVertexArray && CurrentVertexArray->Key == Key )
		{
			if( CurrentVertexArray->ConstantAttribMask )
			{
				SetConstantAttribs(CurrentVertexArray->ConstantAttribMask);
			}
			return TRUE;
		}
		FOpenGLVertexArray** Found = VertexArrays.Find(Key);
		if( Found )
		{
			GL.BindVertexArray((*Found)->VertexArray);
			CurrentVertexArray = *Found;
			if( CurrentVertexArray->ConstantAttribMask )
			{
				SetConstantAttribs(CurrentVertexArray->ConstantAttribMask);
			}
			return TRUE;
		}
		FOpenGLVertexArray* Array = new FOpenGLVertexArray;
		appMemzero(Array,sizeof(*Array));
		Array->Key = Key;
		Array->ElementBufferGeneration = IndexBufferGeneration;
		GL.GenVertexArrays(1,&Array->VertexArray);
		GL.BindVertexArray(Array->VertexArray);
		CurrentVertexArray = Array;
		VertexArrays.Add(Array);
		for( INT UsedIndex=0; UsedIndex<Declaration->NumUsedStreams; UsedIndex++ )
		{
			FOpenGLVertexBuffer* VertexBuffer = Streams[Declaration->UsedStreams[UsedIndex]].VertexBuffer;
			if( VertexBuffer )
			{
				Array->Buffers[UsedIndex] = VertexBuffer;
				VertexBuffer->VertexArrays.AddUniqueItem(Array);
			}
		}
		for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
		{
			const FOpenGLVertexElement& Element = Elements(ElementIndex);
			const FStream& Stream = Streams[Element.StreamIndex];
			if( !Stream.VertexBuffer )
			{
				continue;
			}
			// Direct3D 9's stride 0 gives every vertex and every instance the stream's first entry (OpenGL's stride 0
			// means "tightly packed"): the attribute stays off and takes that entry as its current value.
			if( Stream.Stride == 0 )
			{
				Array->ConstantAttribMask |= 1 << Element.Location;
				continue;
			}
			GL.BindBuffer(GL_ARRAY_BUFFER,Stream.VertexBuffer->Buffer);
			// (the base vertex is for the vertices; instance data starts at its first entry)
			GL.VertexAttribPointer(Element.Location,Element.Size,Element.Type,Element.bNormalized,Stream.Stride,
				(const void*)(PTRINT)(Element.Offset + (Stream.bInstanceData ? 0 : BaseVertexIndex * (INT)Stream.Stride)));
			GL.EnableVertexAttribArray(Element.Location);
			if( Stream.bInstanceData && GL.VertexAttribDivisor )
			{
				GL.VertexAttribDivisor(Element.Location,1);
			}
		}
		if( Array->ConstantAttribMask )
		{
			SetConstantAttribs(Array->ConstantAttribMask);
		}
		return TRUE;
	}

	// The vertex elements, from the streams that are set (or from the buffer of a "user pointer" draw call).
	BindDefaultVertexArray();
	DWORD AttribMask = 0;
	DWORD InstancedMask = 0;
	DWORD ConstantMask = 0;
	for( INT ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++ )
	{
		const FOpenGLVertexElement& Element = Elements(ElementIndex);
		GLuint Buffer = 0;
		UINT Stride = 0;
		if( OverrideVertexBuffer )
		{
			if( Element.StreamIndex != 0 )
			{
				continue;
			}
			Buffer = OverrideVertexBuffer;
			Stride = OverrideStride;
		}
		else if( Streams[Element.StreamIndex].VertexBuffer )
		{
			Buffer = Streams[Element.StreamIndex].VertexBuffer->Buffer;
			Stride = Streams[Element.StreamIndex].Stride;
		}
		else
		{
			continue;
		}
		const UBOOL bInstanceData = !OverrideVertexBuffer && Streams[Element.StreamIndex].bInstanceData;
		if( !OverrideVertexBuffer && Streams[Element.StreamIndex].NumInstances > PendingInstances )
		{
			PendingInstances = Streams[Element.StreamIndex].NumInstances;
		}
		// (stride 0: off, with the stream's first entry as the current value, as in a vertex array object)
		if( !OverrideVertexBuffer && Stride == 0 )
		{
			ConstantMask |= 1 << Element.Location;
			continue;
		}
		GL.BindBuffer(GL_ARRAY_BUFFER,Buffer);
		// (the base vertex is for the vertices; instance data starts at its first entry)
		GL.VertexAttribPointer(Element.Location,Element.Size,Element.Type,Element.bNormalized,Stride,
			(const void*)(PTRINT)(Element.Offset + (bInstanceData ? 0 : BaseVertexIndex * (INT)Stride)));
		AttribMask |= 1 << Element.Location;
		if( bInstanceData )
		{
			InstancedMask |= 1 << Element.Location;
		}
	}
	const DWORD DivisorChanged = (InstancedMask ^ InstancedAttribMask) & AttribMask;
	for( INT Location=0; DivisorChanged >> Location; Location++ )
	{
		if( (DivisorChanged & (1 << Location)) && GL.VertexAttribDivisor )
		{
			GL.VertexAttribDivisor(Location,(InstancedMask >> Location) & 1);
		}
	}
	InstancedAttribMask = (InstancedAttribMask & ~AttribMask) | InstancedMask;
	if( ConstantMask )
	{
		SetConstantAttribs(ConstantMask);
	}
	const DWORD Changed = AttribMask ^ EnabledAttribMask;
	for( INT Location=0; Changed >> Location; Location++ )
	{
		if( Changed & (1 << Location) )
		{
			if( AttribMask & (1 << Location) )
			{
				GL.EnableVertexAttribArray(Location);
			}
			else
			{
				GL.DisableVertexAttribArray(Location);
			}
		}
	}
	EnabledAttribMask = AttribMask;
	return TRUE;
}

void FOpenGLDynamicRHI::DrawPrimitive(UINT PrimitiveType,UINT BaseVertexIndex,UINT NumPrimitives)
{
	if( DrawsWireLines(PrimitiveType) )
	{
		// (the base vertex goes into where the arrays start)
		const FOpenGLWireLines* Lines = GetWirePattern(PrimitiveType,NumPrimitives);
		if( Lines && PrepareDraw(BaseVertexIndex,0,0) )
		{
			BindIndexBuffer(Lines->Buffer->Buffer);
			GL.DrawElements(GL_LINES,Lines->NumIndices,Lines->Buffer->Stride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,NULL);
			OpenGLCheckError(TEXT("DrawPrimitive"));
		}
		return;
	}
	if( PrepareDraw(0,0,0) )
	{
		GL.DrawArrays(GetGLPrimitiveType(PrimitiveType),BaseVertexIndex,GetVertexCount(PrimitiveType,NumPrimitives));
		OpenGLCheckError(TEXT("DrawPrimitive"));
	}
}

void FOpenGLDynamicRHI::DrawIndexedPrimitive(FIndexBufferRHIParamRef IndexBufferRHI,UINT PrimitiveType,INT BaseVertexIndex,UINT MinIndex,UINT NumVertices,UINT StartIndex,UINT NumPrimitives)
{
	DYNAMIC_CAST_OPENGLRESOURCE(IndexBuffer,IndexBuffer);

	// The base vertex goes into where the arrays start (OpenGL ES has no draw call that takes one).
	TracePrimitives = NumPrimitives;
	TraceIndexBuffer = IndexBuffer->Buffer;
	if( DrawsWireLines(PrimitiveType) )
	{
		// (the edges are made before the draw's vertex arrays are set up: making them binds buffers)
		const FOpenGLWireLines* Lines = GetWireLines(IndexBuffer,PrimitiveType,StartIndex,NumPrimitives);
		if( Lines && PrepareDraw(BaseVertexIndex,0,0) )
		{
			BindIndexBuffer(Lines->Buffer->Buffer);
			const GLenum IndexType = Lines->Buffer->Stride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
			if( PendingInstances > 1 && GL.DrawElementsInstanced )
			{
				GL.DrawElementsInstanced(GL_LINES,Lines->NumIndices,IndexType,NULL,PendingInstances);
			}
			else
			{
				GL.DrawElements(GL_LINES,Lines->NumIndices,IndexType,NULL);
			}
			OpenGLCheckError(TEXT("DrawIndexedPrimitive"));
		}
		return;
	}
	if( PrepareDraw(BaseVertexIndex,0,0) )
	{
		BindIndexBuffer(IndexBuffer->Buffer);
		if( PendingInstances > 1 && GL.DrawElementsInstanced )
		{
			static UBOOL bLogged = FALSE;
			if( !bLogged )
			{
				bLogged = TRUE;
				debugf(NAME_Init,TEXT("OpenGL renderer: the first instanced draw (%u instances of %u triangles)"),PendingInstances,NumPrimitives);
			}
			GL.DrawElementsInstanced(GetGLPrimitiveType(PrimitiveType),GetVertexCount(PrimitiveType,NumPrimitives),
				IndexBuffer->Stride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,
				(const void*)(PTRINT)(StartIndex * IndexBuffer->Stride),PendingInstances);
		}
		else
		{
			GL.DrawElements(GetGLPrimitiveType(PrimitiveType),GetVertexCount(PrimitiveType,NumPrimitives),
				IndexBuffer->Stride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,
				(const void*)(PTRINT)(StartIndex * IndexBuffer->Stride));
		}
		OpenGLCheckError(TEXT("DrawIndexedPrimitive"));
	}
}

void FOpenGLDynamicRHI::DrawIndexedPrimitive_PreVertexShaderCulling(FIndexBufferRHIParamRef IndexBuffer,UINT PrimitiveType,INT BaseVertexIndex,UINT MinIndex,UINT NumVertices,UINT StartIndex,UINT NumPrimitives,const FMatrix& LocalToWorld)
{
	// On PC, don't use pre-vertex-shader culling.
	DrawIndexedPrimitive(IndexBuffer,PrimitiveType,BaseVertexIndex,MinIndex,NumVertices,StartIndex,NumPrimitives);
}

/**
 * Preallocate memory or get a direct command stream pointer to fill up for immediate rendering . This avoids memcpys below in DrawPrimitiveUP
 * @param PrimitiveType The type (triangles, lineloop, etc) of primitive to draw
 * @param NumPrimitives The number of primitives in the VertexData buffer
 * @param NumVertices The number of vertices to be written
 * @param VertexDataStride Size of each vertex
 * @param OutVertexData Reference to the allocated vertex memory
 */
void FOpenGLDynamicRHI::BeginDrawPrimitiveUP(UINT PrimitiveType, UINT NumPrimitives, UINT NumVertices, UINT VertexDataStride, void*& OutVertexData)
{
	check(!PendingBegunDrawPrimitiveUP);

	if((UINT)PendingDrawPrimitiveUPVertexData.Num() < NumVertices * VertexDataStride)
	{
		PendingDrawPrimitiveUPVertexData.Empty(NumVertices * VertexDataStride);
		PendingDrawPrimitiveUPVertexData.Add(NumVertices * VertexDataStride - PendingDrawPrimitiveUPVertexData.Num());
	}
	OutVertexData = &PendingDrawPrimitiveUPVertexData(0);

	PendingPrimitiveType = PrimitiveType;
	PendingNumPrimitives = NumPrimitives;
	PendingNumVertices = NumVertices;
	PendingVertexDataStride = VertexDataStride;
	PendingBegunDrawPrimitiveUP = TRUE;
}

/**
 * Draw a primitive using the vertex data populated since RHIBeginDrawPrimitiveUP and clean up any memory as needed
 */
void FOpenGLDynamicRHI::EndDrawPrimitiveUP()
{
	check(PendingBegunDrawPrimitiveUP);
	PendingBegunDrawPrimitiveUP = FALSE;

	// for now (while RHIDrawPrimitiveUP still exists), just call it because it does the same work we need here
	RHIDrawPrimitiveUP(PendingPrimitiveType, PendingNumPrimitives, &PendingDrawPrimitiveUPVertexData(0), PendingVertexDataStride);
}

/**
 * Draw a primitive using the vertices passed in
 * VertexData is NOT created by BeginDrawPrimitveUP
 * @param PrimitiveType The type (triangles, lineloop, etc) of primitive to draw
 * @param NumPrimitives The number of primitives in the VertexData buffer
 * @param VertexData A reference to memory preallocate in RHIBeginDrawPrimitiveUP
 * @param VertexDataStride The size of one vertex
 */
void FOpenGLDynamicRHI::DrawPrimitiveUP(UINT PrimitiveType, UINT NumPrimitives, const void* VertexData,UINT VertexDataStride)
{
	// The vertices go through a buffer: the core profile draws from nothing else.
	const UINT NumVertices = GetVertexCount(PrimitiveType,NumPrimitives);
	GL.BindBuffer(GL_ARRAY_BUFFER,UPVertexBuffer);
	GL.BufferData(GL_ARRAY_BUFFER,NumVertices * VertexDataStride,VertexData,GL_STREAM_DRAW);
	if( DrawsWireLines(PrimitiveType) )
	{
		const FOpenGLWireLines* Lines = GetWirePattern(PrimitiveType,NumPrimitives);
		GL.BindBuffer(GL_ARRAY_BUFFER,UPVertexBuffer);
		if( Lines && PrepareDraw(0,UPVertexBuffer,VertexDataStride) )
		{
			BindIndexBuffer(Lines->Buffer->Buffer);
			GL.DrawElements(GL_LINES,Lines->NumIndices,Lines->Buffer->Stride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,NULL);
			OpenGLCheckError(TEXT("DrawPrimitiveUP"));
		}
		return;
	}
	if( PrepareDraw(0,UPVertexBuffer,VertexDataStride) )
	{
		GL.DrawArrays(GetGLPrimitiveType(PrimitiveType),0,NumVertices);
		OpenGLCheckError(TEXT("DrawPrimitiveUP"));
	}
}

/**
 * Preallocate memory or get a direct command stream pointer to fill up for immediate rendering . This avoids memcpys below in DrawIndexedPrimitiveUP
 * @param PrimitiveType The type (triangles, lineloop, etc) of primitive to draw
 * @param NumPrimitives The number of primitives in the VertexData buffer
 * @param NumVertices The number of vertices to be written
 * @param VertexDataStride Size of each vertex
 * @param OutVertexData Reference to the allocated vertex memory
 * @param MinVertexIndex The lowest vertex index used by the index buffer
 * @param NumIndices Number of indices to be written
 * @param IndexDataStride Size of each index (either 2 or 4 bytes)
 * @param OutIndexData Reference to the allocated index memory
 */
void FOpenGLDynamicRHI::BeginDrawIndexedPrimitiveUP(UINT PrimitiveType, UINT NumPrimitives, UINT NumVertices, UINT VertexDataStride, void*& OutVertexData, UINT MinVertexIndex, UINT NumIndices, UINT IndexDataStride, void*& OutIndexData)
{
	check(!PendingBegunDrawPrimitiveUP);

	if((UINT)PendingDrawPrimitiveUPVertexData.Num() < NumVertices * VertexDataStride)
	{
		PendingDrawPrimitiveUPVertexData.Empty(NumVertices * VertexDataStride);
		PendingDrawPrimitiveUPVertexData.Add(NumVertices * VertexDataStride - PendingDrawPrimitiveUPVertexData.Num());
	}
	OutVertexData = &PendingDrawPrimitiveUPVertexData(0);

	if((UINT)PendingDrawPrimitiveUPIndexData.Num() < NumIndices * IndexDataStride)
	{
		PendingDrawPrimitiveUPIndexData.Empty(NumIndices * IndexDataStride);
		PendingDrawPrimitiveUPIndexData.Add(NumIndices * IndexDataStride - PendingDrawPrimitiveUPIndexData.Num());
	}
	OutIndexData = &PendingDrawPrimitiveUPIndexData(0);

	check((sizeof(WORD) == IndexDataStride) || (sizeof(DWORD) == IndexDataStride));

	PendingPrimitiveType = PrimitiveType;
	PendingNumPrimitives = NumPrimitives;
	PendingMinVertexIndex = MinVertexIndex;
	PendingIndexDataStride = IndexDataStride;

	PendingNumVertices = NumVertices;
	PendingVertexDataStride = VertexDataStride;

	PendingBegunDrawPrimitiveUP = TRUE;
}

/**
 * Draw a primitive using the vertex and index data populated since RHIBeginDrawIndexedPrimitiveUP and clean up any memory as needed
 */
void FOpenGLDynamicRHI::EndDrawIndexedPrimitiveUP()
{
	check(PendingBegunDrawPrimitiveUP);
	PendingBegunDrawPrimitiveUP = FALSE;

	// for now (while RHIDrawPrimitiveUP still exists), just call it because it does the same work we need here
	RHIDrawIndexedPrimitiveUP(PendingPrimitiveType, PendingMinVertexIndex, PendingNumVertices, PendingNumPrimitives, &PendingDrawPrimitiveUPIndexData(0), PendingIndexDataStride, &PendingDrawPrimitiveUPVertexData(0), PendingVertexDataStride);
}

/**
 * Draw a primitive using the vertices passed in as described the passed in indices.
 * IndexData and VertexData are NOT created by BeginDrawIndexedPrimitveUP
 * @param PrimitiveType The type (triangles, lineloop, etc) of primitive to draw
 * @param MinVertexIndex The lowest vertex index used by the index buffer
 * @param NumVertices The number of vertices in the vertex buffer
 * @param NumPrimitives THe number of primitives described by the index buffer
 * @param IndexData The memory preallocated in RHIBeginDrawIndexedPrimitiveUP
 * @param IndexDataStride The size of one index
 * @param VertexData The memory preallocate in RHIBeginDrawIndexedPrimitiveUP
 * @param VertexDataStride The size of one vertex
 */
void FOpenGLDynamicRHI::DrawIndexedPrimitiveUP(UINT PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT NumPrimitives, const void* IndexData, UINT IndexDataStride, const void* VertexData, UINT VertexDataStride)
{
	const UINT NumIndices = GetVertexCount(PrimitiveType,NumPrimitives);
	GL.BindBuffer(GL_ARRAY_BUFFER,UPVertexBuffer);
	GL.BufferData(GL_ARRAY_BUFFER,(MinVertexIndex + NumVertices) * VertexDataStride,VertexData,GL_STREAM_DRAW);
	if( PrepareDraw(0,UPVertexBuffer,VertexDataStride) )
	{
		GL.BindBuffer(GL_ELEMENT_ARRAY_BUFFER,UPIndexBuffer);
		if( DrawsWireLines(PrimitiveType) )
		{
			TArray<BYTE> LineData;
			if( IndexDataStride == sizeof(WORD) )
			{
				MakeWireLines<WORD>((const WORD*)IndexData,PrimitiveType,NumPrimitives,LineData);
			}
			else
			{
				MakeWireLines<DWORD>((const DWORD*)IndexData,PrimitiveType,NumPrimitives,LineData);
			}
			GL.BufferData(GL_ELEMENT_ARRAY_BUFFER,LineData.Num(),LineData.Num() ? &LineData(0) : NULL,GL_STREAM_DRAW);
			GL.DrawElements(GL_LINES,LineData.Num() / IndexDataStride,IndexDataStride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,NULL);
		}
		else
		{
			GL.BufferData(GL_ELEMENT_ARRAY_BUFFER,NumIndices * IndexDataStride,IndexData,GL_STREAM_DRAW);
			GL.DrawElements(GetGLPrimitiveType(PrimitiveType),NumIndices,IndexDataStride == sizeof(WORD) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,NULL);
		}
		OpenGLCheckError(TEXT("DrawIndexedPrimitiveUP"));
	}
}

/**
 * Draw a sprite particle emitter.
 *
 * @param Mesh The mesh element containing the data for rendering the sprite particles
 */
void FOpenGLDynamicRHI::DrawSpriteParticles(const FMeshElement& Mesh)
{
	check(Mesh.DynamicVertexData);
	FDynamicSpriteEmitterData* SpriteData = (FDynamicSpriteEmitterData*)(Mesh.DynamicVertexData);

	// Sort the particles if required
	INT ParticleCount = SpriteData->ActiveParticleCount;

	// 'clamp' the number of particles actually drawn
	if ((SpriteData->MaxDrawCount >= 0) && (ParticleCount > SpriteData->MaxDrawCount))
	{
		ParticleCount = SpriteData->MaxDrawCount;
	}

	TArray<FParticleOrder>* ParticleOrder = (TArray<FParticleOrder>*)(Mesh.DynamicIndexData);

	// Render the particles are indexed tri-lists
	void* OutVertexData = NULL;
	void* OutIndexData = NULL;

	// Get the memory from the device for copying the particle vertex/index data to
	RHIBeginDrawIndexedPrimitiveUP(PT_TriangleList,
		ParticleCount * 2, ParticleCount * 4, sizeof(FParticleSpriteVertex), OutVertexData,
		0, ParticleCount * 6, sizeof(WORD), OutIndexData);

	if (OutVertexData && OutIndexData)
	{
		// Pack the data
		FParticleSpriteVertex* Vertices = (FParticleSpriteVertex*)OutVertexData;
		SpriteData->GetVertexAndIndexData(Vertices, OutIndexData, ParticleOrder);
		// End the UP drawing, submitting it to the device
		RHIEndDrawIndexedPrimitiveUP();
	}
}

/**
 * Draw a sprite subuv particle emitter.
 *
 * @param Mesh The mesh element containing the data for rendering the sprite subuv particles
 */
void FOpenGLDynamicRHI::DrawSubUVParticles(const FMeshElement& Mesh)
{
	check(Mesh.DynamicVertexData);
	FDynamicSubUVEmitterData* SubUVData = (FDynamicSubUVEmitterData*)(Mesh.DynamicVertexData);

	// Sort the particles if required
	INT ParticleCount = SubUVData->ActiveParticleCount;

	// 'clamp' the number of particles actually drawn
	if ((SubUVData->MaxDrawCount >= 0) && (ParticleCount > SubUVData->MaxDrawCount))
	{
		ParticleCount = SubUVData->MaxDrawCount;
	}

	TArray<FParticleOrder>* ParticleOrder = (TArray<FParticleOrder>*)(Mesh.DynamicIndexData);

	// Render the particles are indexed tri-lists
	void* OutVertexData = NULL;
	void* OutIndexData = NULL;

	// Get the memory from the device for copying the particle vertex/index data to
	RHIBeginDrawIndexedPrimitiveUP(PT_TriangleList,
		ParticleCount * 2, ParticleCount * 4, sizeof(FParticleSpriteSubUVVertex), OutVertexData,
		0, ParticleCount * 6, sizeof(WORD), OutIndexData);

	if (OutVertexData && OutIndexData)
	{
		// Pack the data
		FParticleSpriteSubUVVertex* Vertices = (FParticleSpriteSubUVVertex*)OutVertexData;
		SubUVData->GetVertexAndIndexData(Vertices, OutIndexData, ParticleOrder);
		// End the UP drawing, submitting it to the device
		RHIEndDrawIndexedPrimitiveUP();
	}
}

// Raster operations.

void FOpenGLDynamicRHI::Clear(UBOOL bClearColor,const FLinearColor& Color,UBOOL bClearDepth,FLOAT Depth,UBOOL bClearStencil,DWORD Stencil)
{
	GLbitfield Flags = 0;
	if(bClearColor)
	{
		Flags |= GL_COLOR_BUFFER_BIT;
	}
	if(bClearDepth)
	{
		Flags |= GL_DEPTH_BUFFER_BIT;
	}
	if(bClearStencil)
	{
		Flags |= GL_STENCIL_BUFFER_BIT;
	}
	if( !Flags )
	{
		return;
	}
	if( OPENGL_TRACING )
	{
		debugf(TEXT("gltrace: clear%s%s%s to %g %g %g %g, depth %g, viewport %i %i %ix%i, scissor %i"),bClearColor ? TEXT(" colour") : TEXT(""),bClearDepth ? TEXT(" depth") : TEXT(""),bClearStencil ? TEXT(" stencil") : TEXT(""),
			Color.R,Color.G,Color.B,Color.A,Depth,ViewportX,ViewportY,ViewportSizeX,ViewportSizeY,bScissorEnabled);
	}

	// Direct3D's Clear fills the viewport and does not care about write masks; OpenGL's fills the scissor
	// rectangle and obeys them. So: scissor to the viewport, masks open, and back afterwards.
	// The colour is the 8-bit one D3D9Drv gives to Direct3D.
	FColor QuantizedColor(Color.Quantize());
	GL.ClearColor(QuantizedColor.R / 255.0f,QuantizedColor.G / 255.0f,QuantizedColor.B / 255.0f,QuantizedColor.A / 255.0f);
	if( GL.ClearDepth )
	{
		GL.ClearDepth(Depth);
	}
	else
	{
		GL.ClearDepthf(Depth);
	}
	GL.ClearStencil(Stencil);

	INT X = ViewportX, Y = ViewportY, X2 = ViewportX + ViewportSizeX, Y2 = ViewportY + ViewportSizeY;
	if( bScissorEnabled )
	{
		X = Max(X,ScissorX);
		Y = Max(Y,ScissorY);
		X2 = Min(X2,ScissorX + ScissorSizeX);
		Y2 = Min(Y2,ScissorY + ScissorSizeY);
	}
	GL.Enable(GL_SCISSOR_TEST);
	GL.Scissor(X,Y,Max(X2 - X,0),Max(Y2 - Y,0));
	GL.ColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
	GL.DepthMask(GL_TRUE);
	GL.StencilMask(0xFFFFFFFF);

	GL.Clear(Flags);
#if PLATFORM_WEB
	// ANGLE's Vulkan backend keeps a clear until its framebuffer draws, and a clear of a depth-stencil kept on a
	// framebuffer that then draws nothing is lost when another framebuffer draws through the same depth-stencil (the
	// first-person pass clears with the light attenuation target bound, then draws to scene colour: its lighting
	// passes met the world's stencil and added up to white). Such a clear is given again to the framebuffer that
	// draws (RepeatUnusedClear); nothing drew in between, so that changes nothing, and other backends pay one clear.
	if( (Flags & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)) && CurrentDepthTarget )
	{
		UnusedClearDepthTarget = CurrentDepthTarget;
		UnusedClearFramebuffer = CurrentFramebuffer;
		UnusedClearFlags = Flags & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		UnusedClearDepth = Depth;
		UnusedClearStencil = Stencil;
		UnusedClearX = X;
		UnusedClearY = Y;
		UnusedClearSizeX = Max(X2 - X,0);
		UnusedClearSizeY = Max(Y2 - Y,0);
	}
#endif

	GL.ColorMask(
		(ColorWriteMask & CW_RED) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_GREEN) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_BLUE) ? GL_TRUE : GL_FALSE,
		(ColorWriteMask & CW_ALPHA) ? GL_TRUE : GL_FALSE);
	GL.DepthMask(bDepthWriteEnabled ? GL_TRUE : GL_FALSE);
	GL.StencilMask(StencilWriteMask);
	if( bScissorEnabled )
	{
		GL.Enable(GL_SCISSOR_TEST);
		GL.Scissor(ScissorX,ScissorY,ScissorSizeX,ScissorSizeY);
	}
	else
	{
		GL.Disable(GL_SCISSOR_TEST);
	}
	OpenGLCheckError(TEXT("Clear"));
}

void FOpenGLDynamicRHI::RepeatUnusedClear()
{
#if PLATFORM_WEB
	if( !UnusedClearDepthTarget || UnusedClearDepthTarget != CurrentDepthTarget || UnusedClearFramebuffer == CurrentFramebuffer )
	{
		return;
	}
	if( GL.ClearDepth )
	{
		GL.ClearDepth(UnusedClearDepth);
	}
	else
	{
		GL.ClearDepthf(UnusedClearDepth);
	}
	GL.ClearStencil(UnusedClearStencil);
	GL.Enable(GL_SCISSOR_TEST);
	GL.Scissor(UnusedClearX,UnusedClearY,UnusedClearSizeX,UnusedClearSizeY);
	GL.DepthMask(GL_TRUE);
	GL.StencilMask(0xFFFFFFFF);
	GL.Clear(UnusedClearFlags);
	GL.DepthMask(bDepthWriteEnabled ? GL_TRUE : GL_FALSE);
	GL.StencilMask(StencilWriteMask);
	if( bScissorEnabled )
	{
		GL.Scissor(ScissorX,ScissorY,ScissorSizeX,ScissorSizeY);
	}
	else
	{
		GL.Disable(GL_SCISSOR_TEST);
	}
	UnusedClearFramebuffer = CurrentFramebuffer;
	OpenGLCheckError(TEXT("RepeatUnusedClear"));
#endif
}

// Functions to yield and regain rendering control from the device

void FOpenGLDynamicRHI::SuspendRendering()
{
	// Not supported
}

void FOpenGLDynamicRHI::ResumeRendering()
{
	// Not supported
}

// Kick the rendering commands that are currently queued up in the GPU command buffer.
void FOpenGLDynamicRHI::KickCommandBuffer()
{
	// Not really supported
}

// MSAA-specific functions
void FOpenGLDynamicRHI::MSAAInitPrepass()
{
}
void FOpenGLDynamicRHI::MSAAFixViewport()
{
}
void FOpenGLDynamicRHI::MSAABeginRendering()
{
}
void FOpenGLDynamicRHI::MSAAEndRendering(FTexture2DRHIParamRef DepthTexture, FTexture2DRHIParamRef ColorTexture)
{
}
void FOpenGLDynamicRHI::MSAARestoreDepth(FTexture2DRHIParamRef DepthTexture)
{
}
