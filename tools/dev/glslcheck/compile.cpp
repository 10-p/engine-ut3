// compile: compiles and links pairs of GLSL files (<name>.vert, <name>.frag) with the OpenGL driver of the display,
// in an OpenGL ES 3.0 context (what the web build's WebGL 2 is). For shader text that does not come from the
// Direct3D translator: the hand-built mobile shaders (tools/dev/mobilematch.py glsl).
//   compile <name without extension>...     prints one line per pair, and the driver's log of a failure
#include <SDL.h>
#include <SDL_opengl.h>
#include <stdio.h>
#include <string>
#include <vector>

#define GLFN(Ret, Name, Args) typedef Ret (APIENTRY *PF##Name) Args; static PF##Name Name;
GLFN(GLuint, glCreateShader_, (GLenum)) GLFN(void, glShaderSource_, (GLuint, GLsizei, const char**, const GLint*))
GLFN(void, glCompileShader_, (GLuint)) GLFN(void, glGetShaderiv_, (GLuint, GLenum, GLint*))
GLFN(void, glGetShaderInfoLog_, (GLuint, GLsizei, GLsizei*, char*)) GLFN(GLuint, glCreateProgram_, (void))
GLFN(void, glAttachShader_, (GLuint, GLuint)) GLFN(void, glLinkProgram_, (GLuint)) GLFN(void, glGetProgramiv_, (GLuint, GLenum, GLint*))
GLFN(void, glGetProgramInfoLog_, (GLuint, GLsizei, GLsizei*, char*)) GLFN(const GLubyte*, glGetString_, (GLenum))

static std::string Read(const std::string& Path)
{
	std::string S; FILE* F = fopen(Path.c_str(), "rb");
	if (F) { char B[4096]; size_t N; while ((N = fread(B, 1, sizeof(B), F)) > 0) S.append(B, N); fclose(F); }
	return S;
}

static GLuint Compile(GLenum Kind, const std::string& Text, std::string& Log)
{
	GLuint S = glCreateShader_(Kind); const char* P = Text.c_str();
	glShaderSource_(S, 1, &P, 0); glCompileShader_(S);
	GLint Ok = 0; glGetShaderiv_(S, GL_COMPILE_STATUS, &Ok);
	if (!Ok) { char B[4096] = ""; glGetShaderInfoLog_(S, sizeof(B), 0, B); Log = B; return 0; }
	return S;
}

int main(int argc, char** argv)
{
	SDL_Init(SDL_INIT_VIDEO);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
	SDL_Window* W = SDL_CreateWindow("compile", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	SDL_GLContext C = W ? SDL_GL_CreateContext(W) : 0;
	if (!C) { printf("no OpenGL ES 3.0 context: %s\n", SDL_GetError()); return 2; }
#define LOAD(Name, GLName) Name = (PF##Name)SDL_GL_GetProcAddress(GLName);
	LOAD(glCreateShader_, "glCreateShader") LOAD(glShaderSource_, "glShaderSource") LOAD(glCompileShader_, "glCompileShader")
	LOAD(glGetShaderiv_, "glGetShaderiv") LOAD(glGetShaderInfoLog_, "glGetShaderInfoLog") LOAD(glCreateProgram_, "glCreateProgram")
	LOAD(glAttachShader_, "glAttachShader") LOAD(glLinkProgram_, "glLinkProgram") LOAD(glGetProgramiv_, "glGetProgramiv")
	LOAD(glGetProgramInfoLog_, "glGetProgramInfoLog") LOAD(glGetString_, "glGetString")
	printf("%s, %s\n", (const char*)glGetString_(GL_VERSION), (const char*)glGetString_(GL_RENDERER));
	int Failed = 0;
	for (int i = 1; i < argc; i++)
	{
		std::string Name = argv[i], Log;
		std::string VSText = Read(Name + ".vert"), PSText = Read(Name + ".frag");
		std::string First = VSText.substr(0, VSText.find('\n'));
		GLuint VS = Compile(GL_VERTEX_SHADER, VSText, Log);
		if (!VS) { printf("%s: vertex shader FAILED  %s\n%s\n", argv[i], First.c_str(), Log.c_str()); Failed++; continue; }
		GLuint PS = Compile(GL_FRAGMENT_SHADER, PSText, Log);
		if (!PS) { printf("%s: pixel shader FAILED  %s\n%s\n", argv[i], First.c_str(), Log.c_str()); Failed++; continue; }
		GLuint P = glCreateProgram_(); glAttachShader_(P, VS); glAttachShader_(P, PS); glLinkProgram_(P);
		GLint Ok = 0; glGetProgramiv_(P, GL_LINK_STATUS, &Ok);
		if (!Ok) { char B[4096] = ""; glGetProgramInfoLog_(P, sizeof(B), 0, B); printf("%s: link FAILED  %s\n%s\n", argv[i], First.c_str(), B); Failed++; continue; }
		printf("%s: compiled and linked  %s\n", argv[i], First.c_str());
	}
	printf("%d of %d failed\n", Failed, argc - 1);
	return Failed ? 1 : 0;
}
