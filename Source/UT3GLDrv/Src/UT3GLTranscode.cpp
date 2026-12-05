/*=============================================================================
	UT3GLTranscode.cpp: S3TC (DXT) textures for a graphics card that reads none.

	The game's textures are DXT1, DXT3 and DXT5. A phone's graphics card reads ETC2 and ASTC and no S3TC: there a
	texture level is decoded and encoded again, as ASTC 4x4 or ETC2, when it is uploaded. The engine goes on seeing
	DXT (what it locks, how large a level is). The order of choice and the encoders are those of the gl4es fork the
	sibling engines draw through: S3TC as it is, else ASTC, else ETC2 (-gltranscode=astc or etc2 picks one, also
	where the card reads S3TC: for trying it on a desktop).
=============================================================================*/

#include "UT3GLDrvPrivate.h"

INT GOpenGLTranscode = 0;

#if UT3GL_TRANSCODE

#include "texencoders.h"

#define GL_COMPRESSED_RGBA_ASTC_4x4_KHR				0x93B0
#define GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR		0x93D0
#define GL_COMPRESSED_RGB8_ETC2						0x9274
#define GL_COMPRESSED_SRGB8_ETC2					0x9275
#define GL_COMPRESSED_RGBA8_ETC2_EAC				0x9278
#define GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC			0x9279

/** Sets the formats DXT textures are uploaded as; FALSE when the encoder is not there. */
UBOOL OpenGLInitTranscode(INT Target)
{
	if( Target == OPENGL_TRANSCODE_ASTC )
	{
		if( !ut3_astc_encoder_ready() )
		{
			return FALSE;
		}
		for( INT Format=PF_DXT1; Format<=PF_DXT5; Format++ )
		{
			if( Format == PF_DXT1 || Format == PF_DXT3 || Format == PF_DXT5 )
			{
				GOpenGLFormats[Format].InternalFormat = GL_COMPRESSED_RGBA_ASTC_4x4_KHR;
				GOpenGLFormats[Format].InternalFormatSRGB = GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR;
			}
		}
	}
	else
	{
		// (the engine's DXT1 textures have no alpha: one bit of it would cost them ETC2's eight bits)
		GOpenGLFormats[PF_DXT1].InternalFormat = GL_COMPRESSED_RGB8_ETC2;
		GOpenGLFormats[PF_DXT1].InternalFormatSRGB = GL_COMPRESSED_SRGB8_ETC2;
		GOpenGLFormats[PF_DXT3].InternalFormat = GOpenGLFormats[PF_DXT5].InternalFormat = GL_COMPRESSED_RGBA8_ETC2_EAC;
		GOpenGLFormats[PF_DXT3].InternalFormatSRGB = GOpenGLFormats[PF_DXT5].InternalFormatSRGB = GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC;
	}
	GOpenGLTranscode = Target;
	return TRUE;
}

UINT OpenGLTranscodedLevelSize(GLenum UploadFormat,UINT SizeX,UINT SizeY)
{
	const UINT NumBlocks = ((SizeX + 3) / 4) * ((SizeY + 3) / 4);
	return NumBlocks * ((UploadFormat == GL_COMPRESSED_RGB8_ETC2 || UploadFormat == GL_COMPRESSED_SRGB8_ETC2) ? 8 : 16);
}

/** The four colours of a DXT colour block, as bytes red, green, blue; bFour: the block has no "black" entry. */
static void DecodeColors(const BYTE* Block,UBOOL bAlwaysFour,BYTE Colors[4][3])
{
	const WORD Color0 = Block[0] | (Block[1] << 8), Color1 = Block[2] | (Block[3] << 8);
	const WORD Both[2] = { Color0, Color1 };
	for( INT Index=0; Index<2; Index++ )
	{
		const INT Red = (Both[Index] >> 11) & 31, Green = (Both[Index] >> 5) & 63, Blue = Both[Index] & 31;
		Colors[Index][0] = (Red << 3) | (Red >> 2);
		Colors[Index][1] = (Green << 2) | (Green >> 4);
		Colors[Index][2] = (Blue << 3) | (Blue >> 2);
	}
	for( INT Channel=0; Channel<3; Channel++ )
	{
		if( bAlwaysFour || Color0 > Color1 )
		{
			Colors[2][Channel] = (2 * Colors[0][Channel] + Colors[1][Channel] + 1) / 3;
			Colors[3][Channel] = (Colors[0][Channel] + 2 * Colors[1][Channel] + 1) / 3;
		}
		else
		{
			Colors[2][Channel] = (Colors[0][Channel] + Colors[1][Channel]) / 2;
			Colors[3][Channel] = 0;
		}
	}
}

/** DXT data of SizeX by SizeY texels (whole blocks) as RGBA, red first. */
static void DecodeDXT(EPixelFormat Format,UINT SizeX,UINT SizeY,const BYTE* Data,BYTE* RGBA)
{
	const UINT BlockBytes = Format == PF_DXT1 ? 8 : 16;
	for( UINT BlockY=0; BlockY<SizeY/4; BlockY++ )
	{
		for( UINT BlockX=0; BlockX<SizeX/4; BlockX++ )
		{
			const BYTE* Block = Data + (BlockY * (SizeX / 4) + BlockX) * BlockBytes;
			const BYTE* ColorBlock = Format == PF_DXT1 ? Block : Block + 8;
			BYTE Colors[4][3];
			DecodeColors(ColorBlock,Format != PF_DXT1,Colors);
			BYTE Alphas[8];
			QWORD AlphaBits = 0;
			if( Format == PF_DXT5 )
			{
				Alphas[0] = Block[0];
				Alphas[1] = Block[1];
				for( INT Index=2; Index<8; Index++ )
				{
					if( Alphas[0] > Alphas[1] )
					{
						Alphas[Index] = ((8 - Index) * Alphas[0] + (Index - 1) * Alphas[1] + 3) / 7;
					}
					else
					{
						Alphas[Index] = Index < 6 ? ((6 - Index) * Alphas[0] + (Index - 1) * Alphas[1] + 2) / 5 : (Index == 6 ? 0 : 255);
					}
				}
				for( INT Byte=0; Byte<6; Byte++ )
				{
					AlphaBits |= (QWORD)Block[2 + Byte] << (8 * Byte);
				}
			}
			const DWORD ColorBits = ColorBlock[4] | (ColorBlock[5] << 8) | (ColorBlock[6] << 16) | ((DWORD)ColorBlock[7] << 24);
			for( UINT Y=0; Y<4; Y++ )
			{
				BYTE* Texel = RGBA + ((BlockY * 4 + Y) * SizeX + BlockX * 4) * 4;
				for( UINT X=0; X<4; X++, Texel+=4 )
				{
					const UINT TexelIndex = Y * 4 + X;
					const BYTE* Color = Colors[(ColorBits >> (2 * TexelIndex)) & 3];
					Texel[0] = Color[0];
					Texel[1] = Color[1];
					Texel[2] = Color[2];
					if( Format == PF_DXT5 )
					{
						Texel[3] = Alphas[(AlphaBits >> (3 * TexelIndex)) & 7];
					}
					else if( Format == PF_DXT3 )
					{
						const BYTE Nibble = (Block[TexelIndex / 2] >> (4 * (TexelIndex & 1))) & 15;
						Texel[3] = Nibble | (Nibble << 4);
					}
					else
					{
						Texel[3] = 255;
					}
				}
			}
		}
	}
}

/** Decodes a DXT level and encodes it as the upload format; from any thread, several at once. */
static UBOOL TranscodeLevelCore(EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const BYTE* Data,TArray<BYTE>& Out)
{
	// (whole blocks: a level smaller than a block is one block of data either way)
	const UINT PaddedX = (SizeX + 3) & ~3, PaddedY = (SizeY + 3) & ~3;
	TArray<BYTE> RGBA;
	RGBA.Add(PaddedX * PaddedY * 4);
	DecodeDXT(Format,PaddedX,PaddedY,Data,&RGBA(0));
	Out.Empty();
	Out.Add(OpenGLTranscodedLevelSize(UploadFormat,SizeX,SizeY));
	const UBOOL bASTC = UploadFormat == GL_COMPRESSED_RGBA_ASTC_4x4_KHR || UploadFormat == GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR;
	const INT Error = bASTC
		? ut3_encode_astc4x4(&RGBA(0),PaddedX,PaddedY,&Out(0),Out.Num())
		: ut3_encode_etc2(&RGBA(0),PaddedX,PaddedY,Format != PF_DXT1,&Out(0));
	return Error == 0;
}

UBOOL OpenGLTranscodeLevel(EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const BYTE* Data,TArray<BYTE>& Out)
{
	static DOUBLE TotalSeconds = 0.0, LastLogSeconds = 0.0;
	static INT NumLevels = 0;
	static QWORD NumTexels = 0;
	const DOUBLE StartSeconds = appSeconds();
	const UINT PaddedX = (SizeX + 3) & ~3, PaddedY = (SizeY + 3) & ~3;
	const UBOOL bASTC = UploadFormat == GL_COMPRESSED_RGBA_ASTC_4x4_KHR || UploadFormat == GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR;
	const INT Error = TranscodeLevelCore(Format,UploadFormat,SizeX,SizeY,Data,Out) ? 0 : 1;

	const DOUBLE Now = appSeconds();
	TotalSeconds += Now - StartSeconds;
	NumLevels++;
	NumTexels += PaddedX * PaddedY;
	if( Now - LastLogSeconds > 5.0 )
	{
		// (how much of loading, or of a frame, the encoder takes)
		LastLogSeconds = Now;
		debugf(TEXT("OpenGL: %i texture levels (%.1f million texels) encoded as %s where they were uploaded so far, in %.0f ms"),
			NumLevels,NumTexels / 1000000.0,bASTC ? TEXT("ASTC") : TEXT("ETC2"),TotalSeconds * 1000.0);
	}
	return Error == 0;
}

/*-----------------------------------------------------------------------------
	Large levels, encoded on other threads.

	Encoding a level takes its texels times the encoder's cost: a 1024x1024 level is tens of milliseconds, and
	levels arrive during play as textures stream in. A level of 128x128 and up is handed to an encoder thread,
	but for a texture's last level (the only one of a texture without mips, as the menus' are), which has none
	below it: the texture is drawn from its smaller levels meanwhile (its base level), and the encoded level is
	uploaded at a frame's end, within a share of the frame. ETC2's encoder is called from several threads; ASTC's
	has threads of its own, so one thread feeds it (while the smaller levels are encoded on the renderer's thread,
	each thread with an encoder context of its own: texencoders.cpp). An OpenGL ES 2 context hands nothing over.

	What the threads encode is kept on disk (GLCache/Encoded, a file per level named by a hash of its DXT data,
	its size and both formats) and read back the next time the level is uploaded, here or in a later run: encoding
	is the same work every time. -glencodedcache=<MB> caps it (2048 by default; 0: none); nothing is written past
	the cap. A page has no store for it yet (the file layer would keep the files in memory): there it is off.
-----------------------------------------------------------------------------*/

/** Bumped when an encoder's output changes, so that kept levels are encoded again. */
#define OPENGL_ENCODED_CACHE_VERSION 1

struct FOpenGLTranscodeJob
{
	FOpenGLTextureBase*	Texture;
	GLenum				FaceTarget, UploadFormat;
	UINT				MipIndex, SizeX, SizeY;
	EPixelFormat		Format;
	TArray<BYTE>		Data, Encoded;
	UBOOL				bEncoded;
	/** Read from the kept levels rather than encoded. */
	UBOOL				bFromCache;
};

static FCriticalSection GTranscodeLock;
static TArray<FOpenGLTranscodeJob*> GTranscodeWaiting, GTranscodeDone;
static FEvent* GTranscodeWake = NULL;
/** -1: not started yet; 0: there are none (levels are encoded where they are uploaded). */
static INT GTranscodeNumThreads = -1;

/** Where the kept levels are; empty: none are kept. Set on the first hand-over, before any thread runs. */
static FString GEncodedCacheDir;
/** The kept levels' bytes, and the most there may be (under GTranscodeLock). */
static QWORD GEncodedCacheBytes = 0, GEncodedCacheCap = 0;

/** The file of a level's encoded data: a 64-bit hash of what decides it. */
static FString EncodedCacheFile(const FOpenGLTranscodeJob& Job)
{
	QWORD Hash = 14695981039346656037ULL;
	const DWORD Header[6] = { OPENGL_ENCODED_CACHE_VERSION, (DWORD)Job.Format, (DWORD)Job.UploadFormat, Job.SizeX, Job.SizeY, (DWORD)Job.Data.Num() };
	for( INT i = 0; i < 6; i++ )
	{
		Hash = (Hash ^ Header[i]) * 1099511628211ULL;
	}
	const BYTE* Bytes = (const BYTE*)Job.Data.GetData();
	const INT NumWords = Job.Data.Num() / 8;
	for( INT i = 0; i < NumWords; i++ )
	{
		QWORD Word;
		appMemcpy(&Word,Bytes + i * 8,8);
		Hash = (Hash ^ Word) * 1099511628211ULL;
	}
	for( INT i = NumWords * 8; i < Job.Data.Num(); i++ )
	{
		Hash = (Hash ^ Bytes[i]) * 1099511628211ULL;
	}
	return FString::Printf(TEXT("%s%08X%08X.bin"),*GEncodedCacheDir,(DWORD)(Hash >> 32),(DWORD)Hash);
}

/** Sets up the kept levels: their folder and what it holds already. */
static void InitEncodedCache()
{
	INT CapMB = 2048;
	Parse(appCmdLine(),TEXT("glencodedcache="),CapMB);
	if( PLATFORM_WEB || CapMB <= 0 )
	{
		return;
	}
	GEncodedCacheCap = (QWORD)CapMB * 1024 * 1024;
	GEncodedCacheDir = appGameDir() + TEXT("GLCache") PATH_SEPARATOR TEXT("Encoded") PATH_SEPARATOR
		+ (GOpenGLTranscode == OPENGL_TRANSCODE_ASTC ? TEXT("ASTC") : TEXT("ETC2")) + PATH_SEPARATOR;
	GFileManager->MakeDirectory(*GEncodedCacheDir,TRUE);
	TArray<FString> Files;
	GFileManager->FindFiles(Files,*(GEncodedCacheDir + TEXT("*.bin")),TRUE,FALSE);
	for( INT i = 0; i < Files.Num(); i++ )
	{
		const INT Size = GFileManager->FileSize(*(GEncodedCacheDir + Files(i)));
		GEncodedCacheBytes += Size > 0 ? Size : 0;
	}
	debugf(NAME_Init,TEXT("OpenGL: %i encoded texture levels kept (%.0f MB, at most %i MB)"),Files.Num(),GEncodedCacheBytes / 1048576.0,CapMB);
}

/** A level's encoded data from the kept levels; FALSE when it is not there or is not whole. */
static UBOOL ReadEncodedLevel(FOpenGLTranscodeJob& Job,const FString& File)
{
	TArray<BYTE> Kept;
	if( !(GFileManager->FileSize(*File) > 0 && appLoadFileToArray(Kept,*File,GFileManager)) || (UINT)Kept.Num() != OpenGLTranscodedLevelSize(Job.UploadFormat,Job.SizeX,Job.SizeY) )
	{
		return FALSE;
	}
	Job.Encoded = Kept;
	return TRUE;
}

/** Keeps a level's encoded data, while there is room (under a name of its own until it is whole). */
static void KeepEncodedLevel(const FOpenGLTranscodeJob& Job,const FString& File)
{
	{
		FScopeLock Lock(&GTranscodeLock);
		if( GEncodedCacheBytes + Job.Encoded.Num() > GEncodedCacheCap )
		{
			return;
		}
		GEncodedCacheBytes += Job.Encoded.Num();
	}
	const FString Partial = File + FString::Printf(TEXT(".%u"),appGetCurrentThreadId());
	if( !appSaveArrayToFile(Job.Encoded,*Partial,GFileManager) || !GFileManager->Move(*File,*Partial,TRUE,TRUE,FALSE) )
	{
		GFileManager->Delete(*Partial);
	}
}

class FOpenGLTranscodeRunnable : public FRunnable
{
public:
	virtual UBOOL Init() { return TRUE; }
	virtual DWORD Run()
	{
		for( ;; )
		{
			FOpenGLTranscodeJob* Job = NULL;
			{
				FScopeLock Lock(&GTranscodeLock);
				if( GTranscodeWaiting.Num() )
				{
					Job = GTranscodeWaiting(0);
					GTranscodeWaiting.Remove(0);
				}
			}
			if( !Job )
			{
				GTranscodeWake->Wait();
				continue;
			}
			const FString File = GEncodedCacheDir.Len() ? EncodedCacheFile(*Job) : FString();
			Job->bFromCache = File.Len() && ReadEncodedLevel(*Job,File);
			Job->bEncoded = Job->bFromCache || TranscodeLevelCore(Job->Format,Job->UploadFormat,Job->SizeX,Job->SizeY,&Job->Data(0),Job->Encoded);
			if( Job->bEncoded && !Job->bFromCache && File.Len() )
			{
				KeepEncodedLevel(*Job,File);
			}
			Job->Data.Empty();
			FScopeLock Lock(&GTranscodeLock);
			GTranscodeDone.AddItem(Job);
		}
		return 0;
	}
	virtual void Stop() {}
	virtual void Exit() {}
};

UBOOL OpenGLTranscodeLevelLater(FOpenGLTextureBase* Texture,GLenum FaceTarget,UINT MipIndex,EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const TArray<BYTE>& Data)
{
	// (a cube's faces and small levels are not worth a hand-over; a level beyond the mask's bits does not exist; the
	// last level has no smaller one to be drawn from meanwhile, and its storage holds nothing a card can show, ASTC's
	// error colour; OpenGL ES 2, and the simple renderer at its GLES2 level, have no base level to draw the smaller
	// levels from)
	if( !GOpenGLES3Features || Texture->Target != GL_TEXTURE_2D || SizeX * SizeY < 128 * 128 || MipIndex >= 32 || MipIndex + 1 >= Texture->NumMips )
	{
		return FALSE;
	}
	if( GTranscodeNumThreads < 0 )
	{
		GTranscodeNumThreads = 0;
		if( GThreadFactory && GSynchronizeFactory && !ParseParam(appCmdLine(),TEXT("gltranscodeinline")) )
		{
			GTranscodeWake = GSynchronizeFactory->CreateSynchEvent();
			InitEncodedCache();
			static FOpenGLTranscodeRunnable Runnable;
			const INT NumWanted = GOpenGLTranscode == OPENGL_TRANSCODE_ASTC ? 1 : PLATFORM_WEB ? 3 : Clamp<INT>((INT)GNumHardwareThreads - 1,1,7);
			for( INT ThreadIndex=0; ThreadIndex<NumWanted && GTranscodeWake; ThreadIndex++ )
			{
				if( GThreadFactory->CreateThread(&Runnable,TEXT("TextureEncode"),FALSE,FALSE,1024 * 1024) )
				{
					GTranscodeNumThreads++;
				}
			}
			debugf(NAME_Init,TEXT("OpenGL: texture levels of 128x128 and up are encoded on %i other thread(s)"),GTranscodeNumThreads);
		}
	}
	if( GTranscodeNumThreads == 0 )
	{
		return FALSE;
	}
	FOpenGLTranscodeJob* Job = new FOpenGLTranscodeJob;
	Job->Texture = Texture;
	Job->FaceTarget = FaceTarget;
	Job->UploadFormat = UploadFormat;
	Job->MipIndex = MipIndex;
	Job->SizeX = SizeX;
	Job->SizeY = SizeY;
	Job->Format = Format;
	Job->Data = Data;
	Job->bEncoded = FALSE;
	Job->bFromCache = FALSE;
	// (the texture lives until its level is in, whatever the engine does with it meanwhile)
	Texture->AddRef();
	Texture->PendingLevels |= 1u << MipIndex;
	{
		FScopeLock Lock(&GTranscodeLock);
		GTranscodeWaiting.AddItem(Job);
	}
	GTranscodeWake->Trigger();
	return TRUE;
}

void OpenGLTranscodeFinishSome(DOUBLE BudgetSeconds)
{
	if( GTranscodeNumThreads <= 0 )
	{
		return;
	}
	static INT NumLevels = 0, NumKept = 0;
	static QWORD NumTexels = 0;
	static DOUBLE LastLogSeconds = 0.0;
	const DOUBLE StartSeconds = appSeconds();
	for( ;; )
	{
		FOpenGLTranscodeJob* Job = NULL;
		INT NumWaiting = 0;
		{
			FScopeLock Lock(&GTranscodeLock);
			if( GTranscodeDone.Num() )
			{
				Job = GTranscodeDone(0);
				GTranscodeDone.Remove(0);
			}
			NumWaiting = GTranscodeWaiting.Num();
		}
		if( !Job )
		{
			break;
		}
		FOpenGLTextureBase* Texture = Job->Texture;
		GOpenGLRHI->BindScratchTexture(Texture->Target,Texture->Texture);
		if( Job->bEncoded )
		{
			GL.CompressedTexSubImage2D(Job->FaceTarget,Job->MipIndex,0,0,Job->SizeX,Job->SizeY,Job->UploadFormat,Job->Encoded.Num(),&Job->Encoded(0));
		}
		Texture->PendingLevels &= ~(1u << Job->MipIndex);
		Texture->ApplyBaseLevel();
		NumLevels++;
		NumKept += Job->bFromCache ? 1 : 0;
		NumTexels += Job->SizeX * Job->SizeY;
		Texture->Release();
		delete Job;
		const DOUBLE Now = appSeconds();
		if( Now - LastLogSeconds > 5.0 )
		{
			LastLogSeconds = Now;
			debugf(TEXT("OpenGL: %i texture levels (%.1f million texels) encoded on other threads so far, %i of them read from the kept ones; %i wait"),NumLevels,NumTexels / 1000000.0,NumKept,NumWaiting);
		}
		if( Now - StartSeconds > BudgetSeconds )
		{
			break;
		}
	}
}

#else

UBOOL OpenGLTranscodeLevelLater(FOpenGLTextureBase* Texture,GLenum FaceTarget,UINT MipIndex,EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const TArray<BYTE>& Data)
{
	return FALSE;
}
void OpenGLTranscodeFinishSome(DOUBLE BudgetSeconds)
{
}

UBOOL OpenGLInitTranscode(INT Target)
{
	return FALSE;
}
UINT OpenGLTranscodedLevelSize(GLenum UploadFormat,UINT SizeX,UINT SizeY)
{
	return 0;
}
UBOOL OpenGLTranscodeLevel(EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const BYTE* Data,TArray<BYTE>& Out)
{
	return FALSE;
}

#endif
