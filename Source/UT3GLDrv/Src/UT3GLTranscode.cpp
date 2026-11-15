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

UBOOL OpenGLTranscodeLevel(EPixelFormat Format,GLenum UploadFormat,UINT SizeX,UINT SizeY,const BYTE* Data,TArray<BYTE>& Out)
{
	static DOUBLE TotalSeconds = 0.0, DecodeSeconds = 0.0, LastLogSeconds = 0.0;
	static INT NumLevels = 0;
	static QWORD NumTexels = 0;
	const DOUBLE StartSeconds = appSeconds();

	// (whole blocks: a level smaller than a block is one block of data either way)
	const UINT PaddedX = (SizeX + 3) & ~3, PaddedY = (SizeY + 3) & ~3;
	TArray<BYTE> RGBA;
	RGBA.Add(PaddedX * PaddedY * 4);
	DecodeDXT(Format,PaddedX,PaddedY,Data,&RGBA(0));
	DecodeSeconds += appSeconds() - StartSeconds;
	Out.Empty();
	Out.Add(OpenGLTranscodedLevelSize(UploadFormat,SizeX,SizeY));
	const UBOOL bASTC = UploadFormat == GL_COMPRESSED_RGBA_ASTC_4x4_KHR || UploadFormat == GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR;
	const INT Error = bASTC
		? ut3_encode_astc4x4(&RGBA(0),PaddedX,PaddedY,&Out(0),Out.Num())
		: ut3_encode_etc2(&RGBA(0),PaddedX,PaddedY,Format != PF_DXT1,&Out(0));

	const DOUBLE Now = appSeconds();
	TotalSeconds += Now - StartSeconds;
	NumLevels++;
	NumTexels += PaddedX * PaddedY;
	if( Now - LastLogSeconds > 5.0 )
	{
		// (how much of loading, or of a frame, the encoder takes)
		LastLogSeconds = Now;
		debugf(TEXT("OpenGL: %i texture levels (%.1f million texels) encoded as %s so far, in %.0f ms (%.0f ms of it reading the S3TC)"),
			NumLevels,NumTexels / 1000000.0,bASTC ? TEXT("ASTC") : TEXT("ETC2"),TotalSeconds * 1000.0,DecodeSeconds * 1000.0);
	}
	return Error == 0;
}

#else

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
