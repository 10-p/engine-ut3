// glslcheck: translates every Direct3D 9 shader of a dump (dump-shaders.py) to GLSL with the renderer's translator
// and compiles each with the OpenGL driver of the current display.
//
//   glslcheck <shaders.bin> core|es [-link] [-save <folder>] [-max <n>]
//
// Prints the shaders that fail to translate or to compile (first lines of the driver's log) and the totals.
// -link also links each vertex shader with one pixel shader and each pixel shader with one vertex shader (the
// varyings of the two are declared to fit, as the renderer does it). -save writes the GLSL of failing shaders.
// Build and run: see run.sh beside this file.
#include "D3D9ToGLSL.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

typedef unsigned int GLuint; typedef int GLint; typedef unsigned int GLenum; typedef int GLsizei; typedef char GLchar;
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
static GLuint (*glCreateShader)(GLenum); static void (*glShaderSource)(GLuint, GLsizei, const GLchar**, const GLint*);
static void (*glCompileShader)(GLuint); static void (*glGetShaderiv)(GLuint, GLenum, GLint*);
static void (*glGetShaderInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*); static void (*glDeleteShader)(GLuint);
static GLuint (*glCreateProgram)(); static void (*glAttachShader)(GLuint, GLuint); static void (*glLinkProgram)(GLuint);
static void (*glGetProgramiv)(GLuint, GLenum, GLint*); static void (*glGetProgramInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*);
static void (*glDeleteProgram)(GLuint); static const unsigned char* (*glGetString)(GLenum);
#define LOAD(n) n = (decltype(n))SDL_GL_GetProcAddress(#n)

struct FShader { std::string Name; std::vector<unsigned int> Code; FD3D9ToGLSLShader* T; };

static GLuint Compile(const FD3D9ToGLSLShader& T, unsigned int Linked, bool bES, std::string& Log, std::string& Source)
{
	FGLSLText Text;
	D3D9ToGLSL_Assemble(T, Linked, bES, Text);
	Source = *Text;
	GLuint S = glCreateShader(T.bVertexShader ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
	const char* P = *Text;
	glShaderSource(S, 1, &P, 0);
	glCompileShader(S);
	GLint Ok = 0;
	glGetShaderiv(S, GL_COMPILE_STATUS, &Ok);
	if (!Ok)
	{
		char Buf[2048]; Buf[0] = 0;
		glGetShaderInfoLog(S, sizeof(Buf), 0, Buf);
		Log = Buf;
		glDeleteShader(S);
		return 0;
	}
	return S;
}

int main(int argc, char** argv)
{
	if (argc < 3) { printf("usage: glslcheck <shaders.bin> core|es [-link] [-save <folder>] [-max <n>]\n"); return 2; }
	const bool bES = !strcmp(argv[2], "es");
	bool bLink = false; const char* SaveDir = 0; int Max = 0x7fffffff;
	for (int i = 3; i < argc; i++)
	{
		if (!strcmp(argv[i], "-link")) bLink = true;
		else if (!strcmp(argv[i], "-save") && i + 1 < argc) SaveDir = argv[++i];
		else if (!strcmp(argv[i], "-max") && i + 1 < argc) Max = atoi(argv[++i]);
	}

	FILE* F = fopen(argv[1], "rb");
	if (!F) { printf("cannot open %s\n", argv[1]); return 2; }
	char Magic[4]; unsigned int Count = 0;
	if (fread(Magic, 1, 4, F) != 4 || memcmp(Magic, "SM3D", 4) || fread(&Count, 4, 1, F) != 1) { printf("not a shader dump\n"); return 2; }
	std::vector<FShader> Shaders(Count);
	for (unsigned int i = 0; i < Count; i++)
	{
		unsigned int Len = 0;
		if (fread(&Len, 4, 1, F) != 1) return 2;
		Shaders[i].Name.resize(Len);
		if (Len && fread(&Shaders[i].Name[0], 1, Len, F) != Len) return 2;
		if (fread(&Len, 4, 1, F) != 1) return 2;
		Shaders[i].Code.resize(Len / 4);
		if (Len && fread(Shaders[i].Code.data(), 1, Len, F) != Len) return 2;
	}
	fclose(F);

	if (SDL_Init(SDL_INIT_VIDEO)) { printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, bES ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, bES ? 0 : 3);
	SDL_Window* W = SDL_CreateWindow("glslcheck", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	SDL_GLContext C = W ? SDL_GL_CreateContext(W) : 0;
	if (!C) { printf("no OpenGL context: %s\n", SDL_GetError()); return 1; }
	LOAD(glCreateShader); LOAD(glShaderSource); LOAD(glCompileShader); LOAD(glGetShaderiv); LOAD(glGetShaderInfoLog);
	LOAD(glDeleteShader); LOAD(glCreateProgram); LOAD(glAttachShader); LOAD(glLinkProgram); LOAD(glGetProgramiv);
	LOAD(glGetProgramInfoLog); LOAD(glDeleteProgram); LOAD(glGetString);
	printf("%s | %s | %s\n", glGetString(0x1F01), glGetString(0x1F02), glGetString(0x8B8C));

	int NumTranslated = 0, NumTranslateFail = 0, NumCompiled = 0, NumCompileFail = 0, NumLinked = 0, NumLinkFail = 0, Shown = 0;
	int FirstVS = -1, FirstPS = -1;
	const int N = (int)Count < Max ? (int)Count : Max;
	for (int i = 0; i < N; i++)
	{
		FShader& S = Shaders[i];
		S.T = new FD3D9ToGLSLShader;
		if (!D3D9ToGLSL_Translate(S.Code.data(), (int)S.Code.size(), *S.T))
		{
			NumTranslateFail++;
			if (Shown++ < 40) printf("TRANSLATE %d %s: %s\n", i, S.Name.c_str(), S.T->Error);
			delete S.T; S.T = 0;
			continue;
		}
		NumTranslated++;
		if (S.T->bVertexShader && FirstVS < 0) FirstVS = i;
		if (!S.T->bVertexShader && FirstPS < 0) FirstPS = i;
	}
	for (int i = 0; i < N; i++)
	{
		FShader& S = Shaders[i];
		if (!S.T) continue;
		std::string Log, Source;
		// the partner of a link: the first shader of the other stage
		const FD3D9ToGLSLShader* Partner = bLink ? Shaders[S.T->bVertexShader ? FirstPS : FirstVS].T : 0;
		const unsigned int Linked = (S.T->bVertexShader && Partner) ? Partner->VaryingMask : 0;
		GLuint Obj = Compile(*S.T, Linked, bES, Log, Source);
		if (!Obj)
		{
			NumCompileFail++;
			if (Shown++ < 40) printf("COMPILE %d %s (%s): %.400s\n", i, S.Name.c_str(), S.T->bVertexShader ? "vs" : "ps", Log.c_str());
			if (SaveDir)
			{
				char Path[512]; snprintf(Path, sizeof(Path), "%s/%d-%s.glsl", SaveDir, i, S.Name.c_str());
				if (FILE* O = fopen(Path, "w")) { fputs(Source.c_str(), O); fclose(O); }
			}
			continue;
		}
		NumCompiled++;
		if (bLink && Partner)
		{
			std::string Log2, Source2;
			GLuint Other = Compile(*Partner, Partner->bVertexShader ? S.T->VaryingMask : 0, bES, Log2, Source2);
			GLuint P = glCreateProgram();
			glAttachShader(P, Obj); glAttachShader(P, Other);
			glLinkProgram(P);
			GLint Ok = 0;
			glGetProgramiv(P, GL_LINK_STATUS, &Ok);
			if (!Ok)
			{
				char Buf[1024]; Buf[0] = 0;
				glGetProgramInfoLog(P, sizeof(Buf), 0, Buf);
				NumLinkFail++;
				if (Shown++ < 40) printf("LINK %d %s: %.300s\n", i, S.Name.c_str(), Buf);
			}
			else NumLinked++;
			glDeleteProgram(P);
			if (Other) glDeleteShader(Other);
		}
		glDeleteShader(Obj);
		if ((i + 1) % 5000 == 0) { printf("... %d\n", i + 1); fflush(stdout); }
	}
	printf("shaders %d: translated %d (failed %d), compiled %d (failed %d)", N, NumTranslated, NumTranslateFail, NumCompiled, NumCompileFail);
	if (bLink) printf(", linked %d (failed %d)", NumLinked, NumLinkFail);
	printf("\n");
	return (NumTranslateFail || NumCompileFail || NumLinkFail) ? 1 : 0;
}
