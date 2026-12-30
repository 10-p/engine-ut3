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

UBOOL GOpenGLKeepConstantNames = FALSE;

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

FOpenGLShaderBase::FOpenGLShaderBase(const TArray<BYTE>& Code)
:	bTranslated(FALSE)
,	Shader(0)
,	CodeHash(0)
,	bFailureLogged(FALSE)
{
	CodeHash = ((QWORD)appMemCrc(&Code(0),Code.Num(),0) << 32) | appMemCrc(&Code(0),Code.Num(),0x9E3779B9);
	SimpleKind = 0;
	TypeName = GRHIShaderTypeBeingCreated;
	if( GOpenGLKeepConstantNames )
	{
		OpenGLParseConstantTable(Code,NamedConstants);
	}
	if( GOpenGLSimpleSession )
	{
		// The simple renderer's session has no translated shaders (its programs are GLSL ES 1.00, which cannot say
		// what they say): it draws with programs of its own, and takes from the bytecode the constants' names.
		Translation.bVertexShader = Code.Num() >= 4 && (*(const DWORD*)&Code(0) >> 16) == 0xFFFE;
		if( GOpenGLRHI )
		{
			GOpenGLRHI->OnSubstituteShaderCreated(this);
		}
		return;
	}
	// Direct3D's hardware shadow filtering is a property of the texture's format there; a GLSL shader has to
	// say it of the sampler. The shader types written for it (retail's "...HwPCF" ones) read the shadow depth
	// that way and nothing else.
	DWORD ShadowSamplerMask = 0;
	if( GSupportsHardwarePCF && GRHIShaderTypeBeingCreated && appStristr(GRHIShaderTypeBeingCreated,TEXT("HwPCF")) )
	{
		TArray<FOpenGLNamedConstant> Names;
		OpenGLParseConstantTable(Code,Names);
		for( INT Index=0; Index<Names.Num(); Index++ )
		{
			if( Names(Index).bSampler && Names(Index).Index < 16 && !strcmp(Names(Index).Name,"ShadowDepthTexture") )
			{
				ShadowSamplerMask |= 1u << Names(Index).Index;
			}
		}
	}
	bTranslated = D3D9ToGLSL_Translate((const unsigned int*)&Code(0),Code.Num() / 4,Translation,ShadowSamplerMask);
	if( !bTranslated )
	{
		debugf(NAME_Warning,TEXT("A shader cannot be translated to GLSL: %s"),ANSI_TO_TCHAR(Translation.Error));
		bFailureLogged = TRUE;
	}
	else if( GOpenGLRHI )
	{
		GOpenGLRHI->OnShaderCreated(this);
		GOpenGLRHI->OnSubstituteShaderCreated(this);
	}
	// -glsource=<hash as -gltrace prints it>: that shader's GLSL goes to a file in the log folder.
	static QWORD SourceWanted = 0;
	static UBOOL bSourceAsked = FALSE;
	if( !bSourceAsked )
	{
		FString Wanted;
		bSourceAsked = TRUE;
		if( Parse(appCmdLine(),TEXT("glsource="),Wanted) )
		{
			for( INT Index=0; Index<Wanted.Len(); Index++ )
			{
				const TCHAR Digit = appToUpper(Wanted[Index]);
				SourceWanted = (SourceWanted << 4) | (Digit >= 'A' ? Digit - 'A' + 10 : Digit - '0');
			}
		}
	}
	if( bTranslated && SourceWanted && SourceWanted == CodeHash )
	{
		FGLSLText Source;
		D3D9ToGLSL_Assemble(Translation,0xFFFFFFFF,GOpenGLES != 0,Source);
		appSaveStringToFile(FString(ANSI_TO_TCHAR(*Source)),*FString::Printf(TEXT("%sglsl-%016llX.txt"),*appGameLogDir(),CodeHash));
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

	if( OPENGL_TRACING && (!VertexShader || !VertexDeclaration) )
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
	LiveShaders.RemovePair(Shader->CodeHash,Shader);
	for( TMap<FOpenGLProgramKey,FOpenGLProgram*>::TIterator It(Programs); It; ++It )
	{
		if( It.Key().VertexShader == Shader || It.Key().PixelShader == Shader )
		{
			if( It.Value()->Program == CurrentProgram )
			{
				GL.UseProgram(0);
				CurrentProgram = 0;
			}
			// (deleted a few a frame: a level change deletes the last level's thousand programs at once)
			FDeadProgram Dead;
			Dead.Program = It.Value()->Program;
			Dead.VertexObject = 0;
			if( Dead.Program )
			{
				DeadPrograms.AddItem(Dead);
			}
			if( It.Value()->PendingProgram )
			{
				Dead.Program = It.Value()->PendingProgram;
				Dead.VertexObject = It.Value()->PendingVertexObject;
				DeadPrograms.AddItem(Dead);
				WantedPrograms.RemoveItem(It.Value());
			}
			AheadPrograms.RemoveItem(It.Value());
			delete It.Value();
			It.RemoveCurrent();
			// bound shader states look their program up again
			ProgramGeneration++;
		}
	}
}

/*-----------------------------------------------------------------------------
	Programs, and the program cache.

	Translating bytecode is cheap; the driver's compiling and linking of a pair is not, and done when a pair is
	first drawn with it stalls the frame. Two files in <game>/GLCache keep that out of play:
	- ProgramPairs.bin: which vertex shader was drawn with which pixel shader, by the hashes of their bytecode.
	  It holds for every machine. When a shader is created (as a level loads) and the other half of a known pair
	  exists, the pair is linked then.
	- ProgramBinaries.bin: the linked programs as the driver gives them back, for this driver only. Linking from
	  one takes a fraction of the time.
-----------------------------------------------------------------------------*/

/** Bumped when the GLSL written for a shader changes, so that stored programs are linked again. */
#define OPENGL_PROGRAM_CACHE_VERSION 6

#ifndef GL_PROGRAM_BINARY_RETRIEVABLE_HINT
#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT	0x8257
#define GL_PROGRAM_BINARY_LENGTH			0x8741
#endif

static FString ProgramCacheFile(const TCHAR* Name)
{
	return appGameDir() + TEXT("GLCache") PATH_SEPARATOR + Name;
}

/**
 * One line for the pairs compiled at their first draw since the last such line: what a page's host reports home
 * (each line is one report, and a session has few), so that the list that ships learns what players met.
 */
void FOpenGLDynamicRHI::ReportFirstDrawPairs()
{
	enum { MaxPairsPerLine = 24 };
	while( FirstDrawPairsToReport.Num() )
	{
		const INT NumPairs = Min<INT>(FirstDrawPairsToReport.Num(),MaxPairsPerLine);
		FString Pairs;
		for( INT PairIndex=0; PairIndex<NumPairs; PairIndex++ )
		{
			const FOpenGLProgramKeyHash& Pair = FirstDrawPairsToReport(PairIndex);
			Pairs += FString::Printf(TEXT("%s%08X%08X %08X%08X"),PairIndex ? TEXT("; ") : TEXT(""),
				(DWORD)(Pair.VertexShader >> 32),(DWORD)Pair.VertexShader,(DWORD)(Pair.PixelShader >> 32),(DWORD)Pair.PixelShader);
		}
		debugf(TEXT("OpenGL: shader pairs compiled at their first draw: %s"),*Pairs);
		FirstDrawPairsToReport.Remove(0,NumPairs);
	}
}

void FOpenGLDynamicRHI::RememberPair(QWORD VertexHash,QWORD PixelHash)
{
	PixelShadersOfVertexShader.AddUnique(VertexHash,PixelHash);
	VertexShadersOfPixelShader.AddUnique(PixelHash,VertexHash);
}

void FOpenGLDynamicRHI::LoadProgramCache()
{
	bProgramCacheEnabled = !ParseParam(appCmdLine(),TEXT("noglcache"));
	if( !bProgramCacheEnabled )
	{
		return;
	}

	// Binaries are good for the driver that made them.
	const FString DriverName = FString(ANSI_TO_TCHAR((const ANSICHAR*)GL.GetString(GL_VENDOR))) + TEXT("|") + ANSI_TO_TCHAR((const ANSICHAR*)GL.GetString(GL_RENDERER)) + TEXT("|") + ANSI_TO_TCHAR((const ANSICHAR*)GL.GetString(GL_VERSION));
	DriverHash = appStrCrc(*DriverName) ^ (OPENGL_PROGRAM_CACHE_VERSION * 0x01000193);

	// Two lists: ProgramPairs.bin, which this installation's own play grows (a page keeps it for its visitor), and
	// ShippedPairs.bin, which only ever comes with the game: a newer build's longer list reaches a player whose
	// own list is older.
	INT NumPairs = 0;
	static const TCHAR* PairFiles[] = { TEXT("ProgramPairs.bin"), TEXT("ShippedPairs.bin") };
	for( INT FileIndex=0; FileIndex<ARRAY_COUNT(PairFiles); FileIndex++ )
	{
		if( FArchive* Ar = GFileManager->CreateFileReader(*ProgramCacheFile(PairFiles[FileIndex])) )
		{
			DWORD Magic = 0, Count = 0;
			*Ar << Magic << Count;
			if( Magic == 0x50334C47 /* GL3P */ && Count < 0x100000 )
			{
				for( DWORD PairIndex=0; PairIndex<Count && !Ar->IsError(); PairIndex++ )
				{
					FOpenGLProgramKeyHash Pair;
					Pair.VertexShader = Pair.PixelShader = 0;
					*Ar << Pair.VertexShader << Pair.PixelShader;
					if( !KnownPairs.Contains(Pair) )
					{
						KnownPairs.Add(Pair);
						PixelShadersOfVertexShader.Add(Pair.VertexShader,Pair.PixelShader);
						VertexShadersOfPixelShader.Add(Pair.PixelShader,Pair.VertexShader);
						NumPairs++;
					}
				}
			}
			delete Ar;
		}
	}

	INT NumBinaries = 0;
	if( GL.GetProgramBinary && GL.ProgramBinary )
	{
		if( FArchive* Ar = GFileManager->CreateFileReader(*ProgramCacheFile(TEXT("ProgramBinaries.bin"))) )
		{
			DWORD Magic = 0, FileDriverHash = 0, Count = 0;
			*Ar << Magic << FileDriverHash << Count;
			if( Magic == 0x42334C47 /* GL3B */ && FileDriverHash == DriverHash && Count < 0x100000 )
			{
				for( DWORD BinaryIndex=0; BinaryIndex<Count && !Ar->IsError(); BinaryIndex++ )
				{
					FOpenGLProgramKeyHash Key;
					DWORD Format = 0;
					INT Size = 0;
					*Ar << Key.VertexShader << Key.PixelShader << Format << Size;
					if( Size <= 0 || Size > 16 * 1024 * 1024 || Ar->IsError() )
					{
						break;
					}
					FProgramBinary* Binary = new FProgramBinary;
					Binary->Format = Format;
					Binary->Data.Add(Size);
					Ar->Serialize(&Binary->Data(0),Size);
					ProgramBinaries.Set(Key,Binary);
					NumBinaries++;
				}
			}
			delete Ar;
		}
	}
	debugf(NAME_Init,TEXT("OpenGL program cache: %i known shader pairs, %i linked programs of this driver"),NumPairs,NumBinaries);
}

void FOpenGLDynamicRHI::SaveProgramCache(UBOOL bEvenIfRecent)
{
	// (the summary of first-draw pairs: when a line is full, five seconds after the first of them, and at the end)
	if( FirstDrawPairsToReport.Num() >= 24 || (FirstDrawPairsToReport.Num() && (bEvenIfRecent || appSeconds() - FirstDrawPairsSince >= 5.0)) )
	{
		ReportFirstDrawPairs();
	}

	if( !GLog )
	{
		return;
	}
	if( bEvenIfRecent )
	{
		// the end of the run: what linking cost
		debugf(TEXT("OpenGL programs of this run: %i compiled in %.0f ms, %i from the cache in %.0f ms; %i of them linked ahead of use (%i waits for the browser, %.0f ms; %i finished before their first draws); the longest stall for one at its first draw was %.1f ms."),
			NumProgramsCompiled,ProgramCompileSeconds * 1000.0,NumProgramsFromBinaries,ProgramBinarySeconds * 1000.0,NumProgramsLinkedAhead,NumAheadLinkWaits,AheadLinkWaitSeconds * 1000.0,NumProgramsFinishedAhead,LongestProgramSeconds * 1000.0);
	}
	if( !bProgramCacheDirty || !bProgramCacheEnabled )
	{
		return;
	}
	const DOUBLE Now = appSeconds();
	if( !bEvenIfRecent && Now - LastProgramCacheSaveTime < 20.0 )
	{
		return;
	}
	LastProgramCacheSaveTime = Now;
	bProgramCacheDirty = FALSE;

	GFileManager->MakeDirectory(*ProgramCacheFile(TEXT("")),TRUE);

	// Through temporary files: a run that is stopped in the middle leaves the old ones.
	const FString PairsFile = ProgramCacheFile(TEXT("ProgramPairs.bin"));
	if( FArchive* Ar = GFileManager->CreateFileWriter(*(PairsFile + TEXT(".tmp"))) )
	{
		DWORD Magic = 0x50334C47, Count = PixelShadersOfVertexShader.Num();
		*Ar << Magic << Count;
		for( TMultiMap<QWORD,QWORD>::TIterator It(PixelShadersOfVertexShader); It; ++It )
		{
			QWORD VertexHash = It.Key(), PixelHash = It.Value();
			*Ar << VertexHash << PixelHash;
		}
		delete Ar;
		GFileManager->Move(*PairsFile,*(PairsFile + TEXT(".tmp")),TRUE,TRUE);
	}

	const FString BinariesFile = ProgramCacheFile(TEXT("ProgramBinaries.bin"));
	if( ProgramBinaries.Num() )
	{
		if( FArchive* Ar = GFileManager->CreateFileWriter(*(BinariesFile + TEXT(".tmp"))) )
		{
			DWORD Magic = 0x42334C47, Count = ProgramBinaries.Num();
			*Ar << Magic << DriverHash << Count;
			for( TMap<FOpenGLProgramKeyHash,FProgramBinary*>::TIterator It(ProgramBinaries); It; ++It )
			{
				FOpenGLProgramKeyHash Key = It.Key();
				DWORD Format = It.Value()->Format;
				INT Size = It.Value()->Data.Num();
				*Ar << Key.VertexShader << Key.PixelShader << Format << Size;
				Ar->Serialize(&It.Value()->Data(0),Size);
			}
			delete Ar;
			GFileManager->Move(*BinariesFile,*(BinariesFile + TEXT(".tmp")),TRUE,TRUE);
		}
	}
	debugf(TEXT("OpenGL program cache saved: %i pairs, %i programs."),PixelShadersOfVertexShader.Num(),ProgramBinaries.Num());
}

void FOpenGLDynamicRHI::OnShaderCreated(FOpenGLShaderBase* Shader)
{
	LiveShaders.Add(Shader->CodeHash,Shader);
	if( !bProgramCacheEnabled || !Context )
	{
		return;
	}

	// Link what this shader is known to be drawn in, where the other half exists already.
	TArray<QWORD> PartnerHashes;
	if( Shader->Translation.bVertexShader )
	{
		PixelShadersOfVertexShader.MultiFind(Shader->CodeHash,PartnerHashes);
	}
	else
	{
		VertexShadersOfPixelShader.MultiFind(Shader->CodeHash,PartnerHashes);
	}
	for( INT HashIndex=0; HashIndex<PartnerHashes.Num(); HashIndex++ )
	{
		TArray<FOpenGLShaderBase*> Partners;
		LiveShaders.MultiFind(PartnerHashes(HashIndex),Partners);
		for( INT PartnerIndex=0; PartnerIndex<Partners.Num(); PartnerIndex++ )
		{
			FOpenGLShaderBase* Partner = Partners(PartnerIndex);
			if( Partner != Shader && Partner->Translation.bVertexShader != Shader->Translation.bVertexShader )
			{
				if( Shader->Translation.bVertexShader )
				{
					FindOrLinkProgram(Shader,Partner,TRUE);
				}
				else
				{
					FindOrLinkProgram(Partner,Shader,TRUE);
				}
			}
		}
	}
}

/** Compiles the GLSL of a translated shader; 0 when the driver refuses it. */
static GLuint CompileShader(FOpenGLShaderBase* Shader,DWORD LinkedVaryingMask,UBOOL bWait=TRUE)
{
	FGLSLText Source;
	D3D9ToGLSL_Assemble(Shader->Translation,LinkedVaryingMask,GOpenGLES != 0,Source);

	const GLuint Object = GL.CreateShader(Shader->Translation.bVertexShader ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
	const GLchar* Text = *Source;
	GL.ShaderSource(Object,1,&Text,NULL);
	GL.CompileShader(Object);
	if( !bWait )
	{
		// (asking for the result would wait for it; a shader that does not compile shows when its program is linked)
		return Object;
	}
	GLint bCompiled = 0;
	GL.GetShaderiv(Object,GL_COMPILE_STATUS,&bCompiled);
	if( !bCompiled )
	{
		if( !Shader->bFailureLogged && GLog )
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

void FOpenGLDynamicRHI::FinishWantedPrograms()
{
	// (before the frame's draws, the browser's GPU process has the fewest of the page's commands still to run, and
	// each question and each finishing waits for all of them)
	if( !WantedPrograms.Num() || WantedProgramsAskedFrame == NumEndedFrames )
	{
		return;
	}
	WantedProgramsAskedFrame = NumEndedFrames;
	if( NextWantedProgram >= WantedPrograms.Num() )
	{
		NextWantedProgram = 0;
	}
	FOpenGLPendingLink* Link = WantedPrograms(NextWantedProgram);
	const DOUBLE StartTime = appSeconds();
	GLint bComplete = 0;
	GL.GetProgramiv(Link->PendingProgram,0x91B1 /*GL_COMPLETION_STATUS_KHR*/,&bComplete);
	Link->PendingWaitSeconds += appSeconds() - StartTime;
	if( bComplete )
	{
		// (the next program is now at this index)
		Link->bPendingComplete = TRUE;
		Link->bPendingWanted = FALSE;
		WantedPrograms.Remove(NextWantedProgram);
		if( Link->SubstituteKind )
		{
			FinishSubstituteLink(Link);
		}
		else
		{
			FOpenGLProgram* Program = static_cast<FOpenGLProgram*>(Link);
			FindOrLinkProgram(Program->PendingVertexShader,Program->PendingPixelShader,FALSE);
		}
	}
	else
	{
		NextWantedProgram++;
	}
}

void FOpenGLDynamicRHI::WaitForLink(GLuint Object)
{
	if( !bParallelShaderCompile )
	{
		return;
	}
	// A program just asked for stands behind all that a level linked ahead of it, and a browser may end the context
	// when one question stays unanswered (Safari: 15 s). After a minute the caller's own question waits.
	const DOUBLE StartTime = appSeconds();
	while( appSeconds() - StartTime < 60.0 )
	{
		GLint bComplete = 0;
		GL.GetProgramiv(Object,0x91B1 /*GL_COMPLETION_STATUS_KHR*/,&bComplete);
		if( bComplete )
		{
			return;
		}
		appSleep(0.001f);
	}
}

void FOpenGLDynamicRHI::ReadProgramSettings()
{
	// the defaults, as a run with none of the keys has them
	NewProgramsPerFrame = NO_NEW_PROGRAMS_LIMIT;
	FinishAheadMsPerFrame = 0;
	FString DrawUnderLoadingMovie = TEXT("Auto");

	if( GConfig )
	{
		GConfig->GetInt(TEXT("ufront.OpenGL"),TEXT("NewProgramsPerFrame"),NewProgramsPerFrame,GEngineIni);
		GConfig->GetInt(TEXT("ufront.OpenGL"),TEXT("FinishAheadMsPerFrame"),FinishAheadMsPerFrame,GEngineIni);
		GConfig->GetString(TEXT("ufront.OpenGL"),TEXT("DrawUnderLoadingMovie"),DrawUnderLoadingMovie,GEngineIni);
	}
	NewProgramsPerFrame = Max(NewProgramsPerFrame,1);
	bLimitNewPrograms = !bParallelShaderCompile && NewProgramsPerFrame < NO_NEW_PROGRAMS_LIMIT;
	bFinishAhead = !bParallelShaderCompile && FinishAheadMsPerFrame > 0;
	// (Auto: where first draws finish the shaders, the frames that do it are hidden by the movie)
	GRHIDrawUnderPageMovie = DrawUnderLoadingMovie == TEXT("True") ? TRUE
		: DrawUnderLoadingMovie == TEXT("False") ? FALSE
		: !bParallelShaderCompile;
	debugf(NAME_Init,TEXT("OpenGL renderer: new programs a frame: %s; linked ahead, finished a frame: %s; the game under a page's loading movie: %s"),
		bLimitNewPrograms ? *appItoa(NewProgramsPerFrame) : TEXT("all"),
		bFinishAhead ? *FString::Printf(TEXT("%i ms"),FinishAheadMsPerFrame) : TEXT("none"),
		GRHIDrawUnderPageMovie ? TEXT("drawn") : TEXT("not drawn"));
}

void FOpenGLDynamicRHI::FinishAheadPrograms()
{
	// (each finishing waits for the driver; in a page, for the browser's GPU process, with the fewest of the page's
	// commands to run here)
	const DOUBLE StartTime = appSeconds();
	INT Count = 0;
	while( Count < AheadPrograms.Num() && (appSeconds() - StartTime) * 1000.0 < FinishAheadMsPerFrame )
	{
		FOpenGLProgram* Program = AheadPrograms(Count++);
		if( Program->PendingProgram && !Program->bPendingFromDraw )
		{
			bFinishingAhead = TRUE;
			FindOrLinkProgram(Program->PendingVertexShader,Program->PendingPixelShader,FALSE);
			bFinishingAhead = FALSE;
		}
	}
	AheadPrograms.Remove(0,Count);
}

void FOpenGLDynamicRHI::ReportHeldBackDraws()
{
	static const UBOOL bLog = ParseParam(appCmdLine(),TEXT("UFRONTLOG"));
	if( bHeldBackThisFrame )
	{
		HeldBackFrames++;
	}
	else if( HeldBackSince != 0.0 )
	{
		if( bLog )
		{
			debugf(TEXT("OpenGL: draws with programs new to them were held back over %i frames (%.0f ms)"),HeldBackFrames,(appSeconds() - HeldBackSince) * 1000.0);
		}
		HeldBackSince = 0.0;
		HeldBackFrames = 0;
	}
	bHeldBackThisFrame = FALSE;
}

void FOpenGLDynamicRHI::DeleteDeadPrograms()
{
	// (each deletion costs the browser's GPU thread up to half a millisecond)
	const INT Count = Min(DeadPrograms.Num(),16);
	for( INT Index=0; Index<Count; Index++ )
	{
		GL.DeleteProgram(DeadPrograms(Index).Program);
		if( DeadPrograms(Index).VertexObject )
		{
			GL.DeleteShader(DeadPrograms(Index).VertexObject);
		}
	}
	DeadPrograms.Remove(0,Count);
}

void FOpenGLDynamicRHI::PaceAheadLinks()
{
#if PLATFORM_WEB
	// The browser's GPU thread runs a page's commands in order, and the page's compositing waits behind them: a load
	// that links a thousand programs between two frames stills the whole page. A round trip before the next batch
	// lets that thread finish the last one (which it ran while the level went on loading); the batch doubles while
	// that takes under a frame from the batch's first link and halves while it takes over three.
	const DOUBLE Now = appSeconds();
	if( AheadLinksBehind == 0 )
	{
		AheadBatchStartTime = Now;
	}
	if( AheadLoadFrame != NumEndedFrames )
	{
		AheadLoadFrame = NumEndedFrames;
		AheadLoadStartTime = Now;
		AheadLoadStartCount = NumProgramsLinkedAhead;
	}
	if( AheadLinksBehind++ < AheadLinksAllowedBehind )
	{
		return;
	}
	// (answered once the GPU thread has run everything before it)
	const GLenum Status = GL.CheckFramebufferStatus(GL_FRAMEBUFFER);
	const DOUBLE EndTime = appSeconds();
	OpenGLCheckError(TEXT("linking ahead"));
	// (while this thread keeps the page waiting, that answer is the only word of a context the browser has ended)
	if( Status != GL_FRAMEBUFFER_COMPLETE && !bContextLossNoted )
	{
		GLint DrawFramebuffer = 0, ReadFramebuffer = 0;
		GL.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&DrawFramebuffer);
		GL.GetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&ReadFramebuffer);
		GL.BindFramebuffer(GL_FRAMEBUFFER,0);
		if( GL.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE )
		{
			bContextLossNoted = TRUE;
			debugf(NAME_Warning,TEXT("OpenGL: the context was lost by %.1f s after the load's first shader pair, at pair %i"),
				EndTime - AheadLoadStartTime,NumProgramsLinkedAhead - AheadLoadStartCount);
		}
		GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER,DrawFramebuffer);
		GL.BindFramebuffer(GL_READ_FRAMEBUFFER,ReadFramebuffer);
	}
	AheadLinkWaitSeconds += EndTime - Now;
	NumAheadLinkWaits++;
	if( EndTime - AheadBatchStartTime < 0.016 )
	{
		AheadLinksAllowedBehind = Min(AheadLinksAllowedBehind * 2,1024);
	}
	else if( EndTime - AheadBatchStartTime > 0.050 )
	{
		AheadLinksAllowedBehind = Max(AheadLinksAllowedBehind / 2,4);
	}
	AheadLinksBehind = 1;
	AheadBatchStartTime = EndTime;
#endif
}

FOpenGLProgram* FOpenGLDynamicRHI::FindOrLinkProgram(FOpenGLShaderBase* VertexShader,FOpenGLShaderBase* PixelShader,UBOOL bAhead)
{
	FOpenGLProgramKey Key;
	Key.VertexShader = VertexShader;
	Key.PixelShader = PixelShader;
	// A pair linked ahead of use (while a level loads) is only asked for: the driver, or the browser, compiles it
	// on threads of its own meanwhile, and what came of it is looked at once a draw wants the pair.
	FOpenGLProgram* Program = Programs.FindRef(Key);
	GLuint Object = 0;
	GLuint VertexObject = 0;
	UBOOL bFromBinary = FALSE;
	UBOOL bLinked = FALSE;
	UBOOL bWasLinkedAhead = FALSE;
	UBOOL bWasAskedByDraw = FALSE;
	DOUBLE WantedTime = 0.0;
	DOUBLE QuestionSeconds = 0.0;
	if( Program )
	{
		if( !Program->PendingProgram || bAhead )
		{
			return Program;
		}
		if( bParallelShaderCompile && !Program->bPendingComplete && !IsDrawnOnce() )
		{
			// The draws that want the pair are left out until the driver says it is complete; that is asked, and the
			// program finished, at the start of a frame (FinishWantedPrograms). A picture drawn once waits for it.
			if( !Program->bPendingWanted )
			{
				Program->bPendingWanted = TRUE;
				Program->PendingWantedTime = appSeconds();
				WantedPrograms.AddItem(Program);
			}
			return Program;
		}
		if( NewProgramsHeldBack() )
		{
			// (finished in a later frame: by FinishAheadPrograms, or by its draw)
			NoteHeldBack();
			return Program;
		}
		Object = Program->PendingProgram;
		VertexObject = Program->PendingVertexObject;
		Program->PendingProgram = Program->PendingVertexObject = 0;
		Program->PendingVertexShader = Program->PendingPixelShader = NULL;
		bLinked = TRUE;
		bWasLinkedAhead = !Program->bPendingFromDraw;
		bWasAskedByDraw = Program->bPendingFromDraw;
		WantedTime = Program->PendingWantedTime;
		QuestionSeconds = Program->PendingWaitSeconds;
		if( !Program->bPendingComplete )
		{
			const DOUBLE WaitTime = appSeconds();
			WaitForLink(Object);
			QuestionSeconds += appSeconds() - WaitTime;
		}
		if( Program->bPendingWanted )
		{
			WantedPrograms.RemoveItem(Program);
		}
		Program->bPendingWanted = Program->bPendingComplete = FALSE;
		Program->PendingWantedTime = Program->PendingWaitSeconds = 0.0;
	}
	else
	{
		Program = new FOpenGLProgram;
		appMemzero(Program,sizeof(FOpenGLProgram));
		Program->VertexConstantsLocation = Program->PixelConstantsLocation = Program->PosFixLocation = Program->AlphaTestLocation = -1;
		Programs.Set(Key,Program);
		if( !VertexShader->bTranslated || !PixelShader->bTranslated )
		{
			return Program;
		}
	}

	if( bAhead )
	{
		PaceAheadLinks();
	}
	const DOUBLE StartTime = appSeconds();
	FOpenGLProgramKeyHash HashKey;
	HashKey.VertexShader = VertexShader->CodeHash;
	HashKey.PixelShader = PixelShader->CodeHash;

	// The program as this driver linked it before.
	FProgramBinary* Binary = (bProgramCacheEnabled && !Object) ? ProgramBinaries.FindRef(HashKey) : NULL;
	if( Binary )
	{
		Object = GL.CreateProgram();
		GL.ProgramBinary(Object,Binary->Format,&Binary->Data(0),Binary->Data.Num());
		GLint bTaken = 0;
		GL.GetProgramiv(Object,GL_LINK_STATUS,&bTaken);
		if( bTaken )
		{
			bFromBinary = TRUE;
		}
		else
		{
			// the driver does not take it any more
			GL.DeleteProgram(Object);
			Object = 0;
			delete Binary;
			ProgramBinaries.Remove(HashKey);
		}
		// (a refused binary leaves an error behind)
		while( GL.GetError() != GL_NO_ERROR ) {}
	}

	if( !Object )
	{
		// The pixel shader is compiled once. The vertex shader declares the varyings its pixel shader reads, so
		// it is compiled for the pair.
		// A pair that is first met in a draw: where the driver says without waiting when a program is ready, the
		// draw asks for it like one linked ahead and goes without it until then (a frame held up is worse), unless
		// the picture is drawn once (IsDrawnOnce); where it cannot say, so does one met once the frame has
		// taken its new programs, finished by its draw in a later frame.
		const UBOOL bDrawLater = !bAhead && !IsDrawnOnce() && (bParallelShaderCompile || NewProgramsHeldBack());
		const UBOOL bWaitForShaders = !bAhead && !bParallelShaderCompile && !bDrawLater;
		if( !PixelShader->Shader )
		{
			PixelShader->Shader = CompileShader(PixelShader,0,bWaitForShaders);
		}
		VertexObject = CompileShader(VertexShader,PixelShader->Translation.VaryingMask,bWaitForShaders);
		if( PixelShader->Shader && VertexObject )
		{
			Object = GL.CreateProgram();
			if( GL.ProgramParameteri && GL.GetProgramBinary && bProgramCacheEnabled )
			{
				GL.ProgramParameteri(Object,GL_PROGRAM_BINARY_RETRIEVABLE_HINT,GL_TRUE);
			}
			GL.AttachShader(Object,VertexObject);
			GL.AttachShader(Object,PixelShader->Shader);
			GL.LinkProgram(Object);
			bLinked = TRUE;
			if( bAhead || bDrawLater )
			{
				Program->PendingProgram = Object;
				Program->PendingVertexObject = VertexObject;
				Program->PendingVertexShader = VertexShader;
				Program->PendingPixelShader = PixelShader;
				Program->bPendingFromDraw = !bAhead;
				Program->PendingStartTime = StartTime;
				if( bAhead )
				{
					NumProgramsLinkedAhead++;
					if( bFinishAhead )
					{
						AheadPrograms.AddItem(Program);
					}
				}
				else if( bParallelShaderCompile )
				{
					Program->bPendingWanted = TRUE;
					Program->PendingWantedTime = StartTime;
					WantedPrograms.AddItem(Program);
				}
				else
				{
					// (finished by its draw in a later frame)
					NoteHeldBack();
				}
				ProgramCompileSeconds += appSeconds() - StartTime;
				return Program;
			}
			WaitForLink(Object);
		}
	}

	if( bLinked && !bFromBinary )
	{
		if( Object )
		{
			GLint bLinkedWell = 0;
			GL.GetProgramiv(Object,GL_LINK_STATUS,&bLinkedWell);
			if( !bLinkedWell )
			{
				if( GLog )
				{
					ANSICHAR Log[1024];
					Log[0] = 0;
					GL.GetProgramInfoLog(Object,sizeof(Log),NULL,Log);
					debugf(NAME_Warning,TEXT("The OpenGL driver does not link a shader pair: %s"),ANSI_TO_TCHAR(Log));
				}
				GL.DeleteProgram(Object);
				Object = 0;
			}
			else if( GL.GetProgramBinary && GL.ProgramBinary && bProgramCacheEnabled )
			{
				// Keep what the driver made of it.
				GLint Length = 0;
				GL.GetProgramiv(Object,GL_PROGRAM_BINARY_LENGTH,&Length);
				if( Length > 0 )
				{
					FProgramBinary* NewBinary = new FProgramBinary;
					NewBinary->Data.Add(Length);
					GLsizei Written = 0;
					GL.GetProgramBinary(Object,Length,&Written,&NewBinary->Format,&NewBinary->Data(0));
					if( Written > 0 && GL.GetError() == GL_NO_ERROR )
					{
						NewBinary->Data.Remove(Written,Length - Written);
						ProgramBinaries.Set(HashKey,NewBinary);
					}
					else
					{
						delete NewBinary;
					}
				}
			}
		}
		if( VertexObject )
		{
			// (the program keeps what it was linked from)
			GL.DeleteShader(VertexObject);
		}
	}

	if( Object )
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

		// The pair is known from now on.
		if( bProgramCacheEnabled && (!bFromBinary || !bAhead) )
		{
			TArray<QWORD> Known;
			PixelShadersOfVertexShader.MultiFind(HashKey.VertexShader,Known);
			if( !Known.ContainsItem(HashKey.PixelShader) )
			{
				RememberPair(HashKey.VertexShader,HashKey.PixelShader);
				bProgramCacheDirty = TRUE;
			}
			if( !bFromBinary )
			{
				bProgramCacheDirty = TRUE;
			}
		}
	}

	// (what the engine waited: the questions about a pending program, and finishing it here)
	const DOUBLE Seconds = appSeconds() - StartTime + QuestionSeconds;
	if( bFromBinary )
	{
		NumProgramsFromBinaries++;
		ProgramBinarySeconds += Seconds;
	}
	else
	{
		NumProgramsCompiled++;
		ProgramCompileSeconds += Seconds;
	}
	if( bAhead )
	{
		NumProgramsLinkedAhead++;
	}
	else if( bFinishingAhead )
	{
		// (finished before any draw wanted it)
		NumProgramsFinishedAhead++;
	}
	else
	{
		LongestProgramSeconds = Max(LongestProgramSeconds,Seconds);
		// (how long the draws that wanted it went without it)
		const DOUBLE LateMs = WantedTime > 0.0 ? (appSeconds() - WantedTime) * 1000.0 : 0.0;
		// Said for each pair that held a frame up: one nobody knew would be drawn with (its line names it, for
		// tools/dev/glpairs.py to add to the list that ships), and one linked ahead that the draw had to wait for.
		if( bWasAskedByDraw || (!bWasLinkedAhead && !bFromBinary) )
		{
			if( !FirstDrawPairsToReport.Num() )
			{
				FirstDrawPairsSince = appSeconds();
			}
			FirstDrawPairsToReport.AddItem(HashKey);
		}
		if( bWasAskedByDraw )
		{
			// (the same words as below up to the bracket, for the tools that read these lines)
			debugf(TEXT("OpenGL: shader pair %08X%08X %08X%08X was compiled at its first draw (drawn %.1f ms late; frames waited %.1f ms for the driver)"),
				(DWORD)(HashKey.VertexShader >> 32),(DWORD)HashKey.VertexShader,(DWORD)(HashKey.PixelShader >> 32),(DWORD)HashKey.PixelShader,LateMs,Seconds * 1000.0);
		}
		else if( !bWasLinkedAhead && !bFromBinary )
		{
			debugf(TEXT("OpenGL: shader pair %08X%08X %08X%08X was compiled at its first draw (%.1f ms)"),
				(DWORD)(HashKey.VertexShader >> 32),(DWORD)HashKey.VertexShader,(DWORD)(HashKey.PixelShader >> 32),(DWORD)HashKey.PixelShader,Seconds * 1000.0);
		}
		else if( Seconds > 0.004 )
		{
			debugf(TEXT("OpenGL: shader pair %08X%08X %08X%08X, linked ahead, was waited for at its first draw (%.1f ms; drawn %.1f ms late)"),
				(DWORD)(HashKey.VertexShader >> 32),(DWORD)HashKey.VertexShader,(DWORD)(HashKey.PixelShader >> 32),(DWORD)HashKey.PixelShader,Seconds * 1000.0,LateMs);
		}
	}
	OpenGLCheckError(TEXT("program link"));
	return Program;
}

FOpenGLProgram* FOpenGLDynamicRHI::GetProgram(FOpenGLBoundShaderState* BoundShaderState)
{
	// (a program still being made by the driver is asked about again)
	if( !BoundShaderState->Program || BoundShaderState->ProgramGeneration != ProgramGeneration || BoundShaderState->Program->PendingProgram )
	{
		FindProgram(BoundShaderState);
	}
	FOpenGLProgram* Program = BoundShaderState->Program;
	if( bLimitNewPrograms && Program && Program->Program && !Program->bDrawn )
	{
		// (a program's first draw makes its pipeline: a frame takes a few)
		if( NewProgramsHeldBack() )
		{
			NoteHeldBack();
			return NULL;
		}
		Program->bDrawn = TRUE;
		NumNewProgramsThisFrame++;
	}
	return Program;
}

void FOpenGLDynamicRHI::FindProgram(FOpenGLBoundShaderState* BoundShaderState)
{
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
		BoundShaderState->Program = NULL;
		return;
	}

	BoundShaderState->Program = FindOrLinkProgram(VertexShader,PixelShader,FALSE);
	BoundShaderState->ProgramGeneration = ProgramGeneration;
}
