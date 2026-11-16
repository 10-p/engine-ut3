/*=============================================================================
	SDL2ChildWindowX11.cpp: A viewport's window as a child of another program part's X window (the editor's
	panels, which are the toolkit's). SDL makes no child windows itself: the window is made here and handed to
	SDL as a foreign window. No engine headers: Xlib's names and the engine's do not go together.
=============================================================================*/

#include <SDL.h>
#include <SDL_syswm.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

// A connection of this file's own, kept for the life of the program: the windows made on it live as long.
static Display*	GChildDisplay = NULL;
static Visual*	GChildVisual = NULL;
static int		GChildDepth = 0;
static Colormap	GChildColormap = 0;

/**
 * Makes a mapped child window of an X window, with the visual SDL gives its own windows of the given flags
 * (an OpenGL window's, so that the renderer's context can draw into it). Returns the X window, or 0.
 */
unsigned long SDL2X11CreateChildWindow( unsigned long Parent, int X, int Y, int Width, int Height, unsigned int SDLWindowFlags )
{
	if( GChildDisplay == NULL )
	{
		GChildDisplay = XOpenDisplay(NULL);
		if( GChildDisplay == NULL )
		{
			return 0;
		}
	}
	if( GChildVisual == NULL )
	{
		// The visual of a window SDL makes with these flags.
		SDL_Window* Probe = SDL_CreateWindow( "", 0, 0, 16, 16, SDLWindowFlags | SDL_WINDOW_HIDDEN );
		if( Probe == NULL )
		{
			return 0;
		}
		SDL_SysWMinfo Info;
		SDL_VERSION(&Info.version);
		if( !SDL_GetWindowWMInfo(Probe,&Info) || Info.subsystem != SDL_SYSWM_X11 )
		{
			SDL_DestroyWindow(Probe);
			return 0;
		}
		XSync( Info.info.x11.display, False );
		XWindowAttributes Attributes;
		if( XGetWindowAttributes( GChildDisplay, Info.info.x11.window, &Attributes ) )
		{
			GChildVisual = Attributes.visual;
			GChildDepth = Attributes.depth;
			GChildColormap = XCreateColormap( GChildDisplay, DefaultRootWindow(GChildDisplay), GChildVisual, AllocNone );
		}
		SDL_DestroyWindow(Probe);
		if( GChildVisual == NULL )
		{
			return 0;
		}
	}

	XSetWindowAttributes Set;
	Set.colormap = GChildColormap;
	Set.border_pixel = 0;
	Set.background_pixel = 0;
	const Window Child = XCreateWindow( GChildDisplay, (Window)Parent, X, Y, Width > 0 ? Width : 1, Height > 0 ? Height : 1, 0,
		GChildDepth, InputOutput, GChildVisual, CWColormap | CWBorderPixel | CWBackPixel, &Set );
	XMapWindow( GChildDisplay, Child );
	// (SDL's connection must find the window)
	XSync( GChildDisplay, False );
	return (unsigned long)Child;
}

void SDL2X11MoveChildWindow( unsigned long Window, int X, int Y, int Width, int Height )
{
	if( GChildDisplay && Window )
	{
		XMoveResizeWindow( GChildDisplay, (::Window)Window, X, Y, Width > 0 ? Width : 1, Height > 0 ? Height : 1 );
		XSync( GChildDisplay, False );
	}
}

/**
 * Gives a child window another parent, or none (Parent 0): a window of this file's that is never shown keeps it
 * while the place it lived in has no window. Destroying a parent would destroy the child with it.
 */
void SDL2X11ReparentChildWindow( unsigned long Window, unsigned long Parent, int X, int Y )
{
	static ::Window Parking = 0;
	if( GChildDisplay == NULL || Window == 0 )
	{
		return;
	}
	if( Parent == 0 )
	{
		if( Parking == 0 )
		{
			Parking = XCreateSimpleWindow( GChildDisplay, DefaultRootWindow(GChildDisplay), 0, 0, 16, 16, 0, 0, 0 );
		}
		XReparentWindow( GChildDisplay, (::Window)Window, Parking, 0, 0 );
	}
	else
	{
		XReparentWindow( GChildDisplay, (::Window)Window, (::Window)Parent, X, Y );
		XMapWindow( GChildDisplay, (::Window)Window );
	}
	XSync( GChildDisplay, False );
}

void SDL2X11DestroyChildWindow( unsigned long Window )
{
	if( GChildDisplay && Window )
	{
		XDestroyWindow( GChildDisplay, (::Window)Window );
		XSync( GChildDisplay, False );
	}
}

/**
 * Gives a window the keyboard: a child viewport when it is clicked (Windows gives a clicked window the focus), or a
 * top-level window of the toolkit when one of its windows is clicked. Only a window that is shown can take it.
 * Returns whether it was given.
 */
int SDL2X11SetInputFocus( unsigned long Window )
{
	XWindowAttributes Attributes;
	if( GChildDisplay == NULL || Window == 0 || !XGetWindowAttributes( GChildDisplay, (::Window)Window, &Attributes )
		|| Attributes.map_state != IsViewable )
	{
		return 0;
	}
	XSetInputFocus( GChildDisplay, (::Window)Window, RevertToParent, CurrentTime );
	XFlush( GChildDisplay );
	return 1;
}

/**
 * The X server's time of a mouse button press (an SDL_SYSWMEVENT's X event), in milliseconds: SDL times a click when
 * it reads it, a frame later or more on a slow frame. Returns 0 for any other event.
 */
int SDL2X11ButtonPressTime( const SDL_SysWMmsg* Message, unsigned int* OutTime )
{
	if( Message && Message->subsystem == SDL_SYSWM_X11 && Message->msg.x11.event.type == ButtonPress )
	{
		*OutTime = (unsigned int)Message->msg.x11.event.xbutton.time;
		return 1;
	}
	return 0;
}

/**
 * SDL asks the X server for input only in windows it made itself: asks for the same events in a foreign one, on
 * SDL's own connection, which is where they must arrive.
 */
void SDL2X11SelectChildInput( SDL_Window* Window )
{
	SDL_SysWMinfo Info;
	SDL_VERSION(&Info.version);
	if( Window && SDL_GetWindowWMInfo(Window,&Info) && Info.subsystem == SDL_SYSWM_X11 )
	{
		XSelectInput( Info.info.x11.display, Info.info.x11.window,
			FocusChangeMask | EnterWindowMask | LeaveWindowMask | ExposureMask | ButtonPressMask | ButtonReleaseMask |
			PointerMotionMask | KeyPressMask | KeyReleaseMask | PropertyChangeMask | StructureNotifyMask | KeymapStateMask );
		XFlush( Info.info.x11.display );
	}
}

/**
 * A mouse button held in a viewport's window gives SDL's connection the pointer (X's grab for a press), and a
 * toolkit menu opened from that press cannot take it: the grab is ended. The release then goes to the menu, so SDL
 * is sent one for each held button (ButtonMask is SDL's: bit 0 the left button), as X would have sent it; SDL
 * reads it when it next asks for events and lets the buttons up. Returns how many were sent.
 */
int SDL2X11HandPointerToToolkit( SDL_Window* Window, unsigned int ButtonMask )
{
	SDL_SysWMinfo Info;
	SDL_VERSION(&Info.version);
	if( Window == NULL || !SDL_GetWindowWMInfo(Window,&Info) || Info.subsystem != SDL_SYSWM_X11 )
	{
		return 0;
	}
	Display* XDisplay = Info.info.x11.display;
	XUngrabPointer( XDisplay, CurrentTime );
	int Sent = 0;
	for( unsigned int Button = 1; Button <= 5; Button++ )
	{
		if( ButtonMask & (1u << (Button - 1)) )
		{
			XEvent Event = {};
			Event.xbutton.type = ButtonRelease;
			Event.xbutton.display = XDisplay;
			Event.xbutton.window = Info.info.x11.window;
			Event.xbutton.root = DefaultRootWindow( XDisplay );
			Event.xbutton.time = CurrentTime;
			Event.xbutton.button = Button;
			Event.xbutton.same_screen = True;
			XSendEvent( XDisplay, Info.info.x11.window, False, ButtonReleaseMask, &Event );
			Sent++;
		}
	}
	XFlush( XDisplay );
	return Sent;
}
