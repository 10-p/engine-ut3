/*=============================================================================
	WaveFormat.h: the wave format headers of Windows' mmreg.h, for platforms
	that have no such file. The layouts are those of the .wav file format.
=============================================================================*/

#ifndef WAVE_FORMAT_H
#define WAVE_FORMAT_H

#if _MSC_VER
#include <mmreg.h>
#else

#pragma pack(push,1)

struct WAVEFORMATEX
{
	WORD	wFormatTag;
	WORD	nChannels;
	DWORD	nSamplesPerSec;
	DWORD	nAvgBytesPerSec;
	WORD	nBlockAlign;
	WORD	wBitsPerSample;
	WORD	cbSize;
};

struct WAVEFORMATEXTENSIBLE
{
	WAVEFORMATEX	Format;
	union
	{
		WORD	wValidBitsPerSample;
		WORD	wSamplesPerBlock;
		WORD	wReserved;
	} Samples;
	DWORD	dwChannelMask;
	BYTE	SubFormat[16];
};

#pragma pack(pop)

#ifndef WAVE_FORMAT_PCM
#define WAVE_FORMAT_PCM 1
#endif

#endif

#endif
