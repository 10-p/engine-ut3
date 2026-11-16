// uclip: the clipboard of an X display from a command line (through SDL), for trying the client's copy and paste
// where no clipboard tool is installed.
//
//   cc -O1 -o uclip uclip.c $(sdl2-config --cflags --libs)
//   uclip set <text> [seconds]   own the clipboard with <text> for that long (default 60): a clipboard's text
//                                lives in the program that set it
//   uclip get                    print the clipboard's text
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv)
{
	if (argc < 2 || SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "usage: uclip set <text> [seconds] | uclip get (%s)\n", SDL_GetError()); return 2; }
	SDL_Window* Window = SDL_CreateWindow("uclip", 0, 0, 16, 16, SDL_WINDOW_HIDDEN);
	if (!strcmp(argv[1], "set") && argc >= 3)
	{
		SDL_SetClipboardText(argv[2]);
		const Uint32 End = SDL_GetTicks() + 1000 * (argc >= 4 ? atoi(argv[3]) : 60);
		// (answering the programs that ask for the text; over when another program takes the clipboard)
		int Quit = 0;
		while (!Quit && (Sint32)(End - SDL_GetTicks()) > 0)
		{
			SDL_Event Event;
			while (SDL_PollEvent(&Event)) Quit |= Event.type == SDL_QUIT;
			SDL_Delay(10);
		}
	}
	else if (!strcmp(argv[1], "get"))
	{
		for (int Try = 0; Try < 20; Try++) { SDL_PumpEvents(); SDL_Delay(10); }
		char* Text = SDL_GetClipboardText();
		printf("%s\n", Text ? Text : "");
		SDL_free(Text);
	}
	SDL_DestroyWindow(Window);
	SDL_Quit();
	return 0;
}
