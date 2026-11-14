// altrace: an OpenAL32.dll that passes everything on to OpenAL Soft (soft_oal.dll beside it) and writes down the
// effect calls a game makes: which reverb, equaliser and filter values it sets and which sources it sends where.
// For reading what retail's exe does with EFX. Built and used by run.sh; the log is altrace.log in the game's
// working folder. A value is logged when it differs from the last one set for the same object and parameter.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static HMODULE Real;
static FILE* Log;
static void* (__cdecl *RealGetProc)(const char*);

static void (__cdecl *R_alEffectf)(unsigned, int, float);
static void (__cdecl *R_alEffecti)(unsigned, int, int);
static void (__cdecl *R_alFilterf)(unsigned, int, float);
static void (__cdecl *R_alFilteri)(unsigned, int, int);
static void (__cdecl *R_alAuxiliaryEffectSlotf)(unsigned, int, float);
static void (__cdecl *R_alAuxiliaryEffectSloti)(unsigned, int, int);
static void (__cdecl *R_alSource3i)(unsigned, int, int, int, int);
static void (__cdecl *R_alSourcei)(unsigned, int, int);
static void (__cdecl *R_alSourcef)(unsigned, int, float);

// the last value per (kind, object, parameter): a small table, linear search
#define SLOTS 4096
static struct { int Kind; unsigned Object; int Param; float F; int I[3]; } Last[SLOTS];
static int NumLast;
static int Changed(int Kind, unsigned Object, int Param, float F, int A, int B, int C)
{
	for (int i = 0; i < NumLast; i++)
	{
		if (Last[i].Kind == Kind && Last[i].Object == Object && Last[i].Param == Param)
		{
			if (Last[i].F == F && Last[i].I[0] == A && Last[i].I[1] == B && Last[i].I[2] == C) { return 0; }
			Last[i].F = F; Last[i].I[0] = A; Last[i].I[1] = B; Last[i].I[2] = C;
			return 1;
		}
	}
	if (NumLast < SLOTS) { Last[NumLast].Kind = Kind; Last[NumLast].Object = Object; Last[NumLast].Param = Param; Last[NumLast].F = F; Last[NumLast].I[0] = A; Last[NumLast].I[1] = B; Last[NumLast].I[2] = C; NumLast++; }
	return 1;
}
static void Line(const char* Format, ...)
{
	if (!Log) { return; }
	va_list Args; va_start(Args, Format);
	fprintf(Log, "%8.2f ", GetTickCount() / 1000.0);
	vfprintf(Log, Format, Args); fputc('\n', Log); fflush(Log);
	va_end(Args);
}

__declspec(dllexport) void __cdecl alEffectf(unsigned e, int p, float v) { if (Changed(1, e, p, v, 0, 0, 0)) { Line("alEffectf effect %u param 0x%04x = %g", e, p, v); } R_alEffectf(e, p, v); }
__declspec(dllexport) void __cdecl alEffecti(unsigned e, int p, int v) { if (Changed(2, e, p, 0, v, 0, 0)) { Line("alEffecti effect %u param 0x%04x = %d (0x%x)", e, p, v, v); } R_alEffecti(e, p, v); }
__declspec(dllexport) void __cdecl alFilterf(unsigned f, int p, float v) { if (Changed(3, f, p, v, 0, 0, 0)) { Line("alFilterf filter %u param 0x%04x = %g", f, p, v); } R_alFilterf(f, p, v); }
__declspec(dllexport) void __cdecl alFilteri(unsigned f, int p, int v) { if (Changed(4, f, p, 0, v, 0, 0)) { Line("alFilteri filter %u param 0x%04x = %d (0x%x)", f, p, v, v); } R_alFilteri(f, p, v); }
__declspec(dllexport) void __cdecl alAuxiliaryEffectSlotf(unsigned s, int p, float v) { if (Changed(5, s, p, v, 0, 0, 0)) { Line("alAuxiliaryEffectSlotf slot %u param 0x%04x = %g", s, p, v); } R_alAuxiliaryEffectSlotf(s, p, v); }
__declspec(dllexport) void __cdecl alAuxiliaryEffectSloti(unsigned s, int p, int v) { if (Changed(6, s, p, 0, v, 0, 0)) { Line("alAuxiliaryEffectSloti slot %u param 0x%04x = %d", s, p, v); } R_alAuxiliaryEffectSloti(s, p, v); }
__declspec(dllexport) void __cdecl alSource3i(unsigned s, int p, int a, int b, int c) { if (Changed(7, s, p * 16 + b, 0, a, b, c)) { Line("alSource3i source %u param 0x%04x = slot %d, send %d, filter %d", s, p, a, b, c); } R_alSource3i(s, p, a, b, c); }

__declspec(dllexport) void __cdecl alSourcei(unsigned s, int p, int v)
{
	// AL_DIRECT_FILTER 0x20005, AL_SOURCE_RELATIVE 0x202
	if ((p == 0x20005 || p == 0x202) && Changed(8, s, p, 0, v, 0, 0)) { Line("alSourcei source %u param 0x%05x = %d", s, p, v); }
	R_alSourcei(s, p, v);
}
__declspec(dllexport) void __cdecl alSourcef(unsigned s, int p, float v)
{
	// AL_GAIN 0x100A, AL_PITCH 0x1003: only gain is of interest here
	if (p == 0x100A && Changed(9, s, p, v, 0, 0, 0)) { Line("alSourcef source %u gain = %g", s, v); }
	R_alSourcef(s, p, v);
}

__declspec(dllexport) void* __cdecl alGetProcAddress(const char* Name)
{
	void* Address = RealGetProc(Name);
	static const struct { const char* Name; void** Real; void* Traced; } Hooks[] =
	{
		{ "alEffectf", (void**)&R_alEffectf, alEffectf }, { "alEffecti", (void**)&R_alEffecti, alEffecti },
		{ "alFilterf", (void**)&R_alFilterf, alFilterf }, { "alFilteri", (void**)&R_alFilteri, alFilteri },
		{ "alAuxiliaryEffectSlotf", (void**)&R_alAuxiliaryEffectSlotf, alAuxiliaryEffectSlotf },
		{ "alAuxiliaryEffectSloti", (void**)&R_alAuxiliaryEffectSloti, alAuxiliaryEffectSloti },
		{ "alSource3i", (void**)&R_alSource3i, alSource3i },
		{ "alSourcei", (void**)&R_alSourcei, alSourcei }, { "alSourcef", (void**)&R_alSourcef, alSourcef },
	};
	for (unsigned i = 0; i < sizeof(Hooks) / sizeof(Hooks[0]); i++)
	{
		if (Address && !strcmp(Name, Hooks[i].Name)) { return Hooks[i].Traced; }
	}
	if (!Address) { Line("the game asks for %s: not there", Name); }
	return Address;
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
	if (Reason == DLL_PROCESS_ATTACH)
	{
		Real = LoadLibraryA("soft_oal.dll");
		if (!Real) { return FALSE; }
		RealGetProc = (void* (__cdecl *)(const char*))GetProcAddress(Real, "alGetProcAddress");
#define REAL(Name) *(void**)&R_##Name = (void*)GetProcAddress(Real, #Name)
		REAL(alEffectf); REAL(alEffecti); REAL(alFilterf); REAL(alFilteri); REAL(alAuxiliaryEffectSlotf); REAL(alAuxiliaryEffectSloti);
		REAL(alSource3i); REAL(alSourcei); REAL(alSourcef);
		Log = fopen("altrace.log", "w");
	}
	return TRUE;
}
