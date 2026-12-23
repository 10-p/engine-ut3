/*=============================================================================
	WxPortable.cpp: The Win32 calls UnrealEd makes directly, off Windows (WxPortable.h): keyboard and mouse
	state and the desktop's size from wxWidgets, a viewport's window through the SDL client.
=============================================================================*/

#include "UnrealEd.h"
#include "FFileManagerUnix.h"
#include <wx/strconv.h>
#include <locale.h>

// The SDL client's side (SDL2Drv, SDL2Client.cpp): a viewport's window is a child of a window of the toolkit.
extern void appSDL2MoveChildViewport( void* Window, INT X, INT Y, INT Width, INT Height );
extern void appSDL2FocusChildViewport( void* Window );
extern void* (*GSDL2NativeParentWindow)( void* ParentWindow, INT& OutOffsetX, INT& OutOffsetY );
extern void appSDL2ParentWindowChanged( void* ParentWindow, UBOOL bGone );
extern void appSDL2ToolkitClicked( void* TopLevelWindow );
extern void appSDL2HandPointerToToolkit();

#if defined(__WXGTK__)
// GTK 3 on X11, by name: what turns the toolkit's window handle (a GtkWidget) into an X window.
extern "C"
{
	struct _GtkWidget;
	struct _GdkWindow;
	struct GtkAllocationRect { int x, y, width, height; };
	void gtk_widget_realize( struct _GtkWidget* Widget );
	struct _GdkWindow* gtk_widget_get_window( struct _GtkWidget* Widget );
	int gtk_widget_get_has_window( struct _GtkWidget* Widget );
	void gtk_widget_get_allocation( struct _GtkWidget* Widget, struct GtkAllocationRect* OutAllocation );
	unsigned long gdk_x11_window_get_xid( struct _GdkWindow* Window );
	void gdk_window_ensure_native( struct _GdkWindow* Window );
	void gdk_flush();
	int gtk_widget_get_realized( struct _GtkWidget* Widget );
	unsigned long g_signal_connect_data( void* Instance, const char* Signal, void (*Handler)(void), void* Data, void* DestroyData, int Flags );
	void* g_object_get_data( void* Object, const char* Key );
	void g_object_set_data( void* Object, const char* Key, void* Data );
	struct _GtkStyleContext* gtk_widget_get_style_context( struct _GtkWidget* Widget );
	void gtk_style_context_add_class( struct _GtkStyleContext* Context, const char* ClassName );
	void* gtk_css_provider_new();
	int gtk_css_provider_load_from_data( void* Provider, const char* Data, long Length, void** Error );
	void* gdk_screen_get_default();
	void gtk_style_context_add_provider_for_screen( void* Screen, void* Provider, unsigned int Priority );
}

/**
 * The editor's style classes. Its bars are sized for Windows' thin frames: the mode bar's buttons are 36 pixels
 * square around a 32 pixel picture, the views' tool bars 28 pixels high around 16 pixel pictures. GTK's padding
 * would cut the pictures (the sides in the mode bar, the top and bottom in the views' bars).
 */
static const char GEditorStyle[] =
	".ut3-modebutton { padding: 0; min-width: 0; min-height: 0; }\n"
	".ut3-viewbar { padding: 0; min-height: 0; }\n"
	".ut3-viewbar button { padding: 1px 2px; min-width: 0; min-height: 0; }\n";

void appWxStyleClass( wxWindow* Window, const char* StyleClass )
{
	if( Window && Window->GetHandle() )
	{
		gtk_style_context_add_class( gtk_widget_get_style_context( (struct _GtkWidget*)Window->GetHandle() ), StyleClass );
	}
}

void appWxToolkitClicked( wxWindow* Window )
{
	wxWindow* TopLevel = Window ? wxGetTopLevelParent( Window ) : NULL;
	struct _GtkWidget* Widget = TopLevel ? (struct _GtkWidget*)TopLevel->GetHandle() : NULL;
	struct _GdkWindow* GdkWindow = Widget ? gtk_widget_get_window( Widget ) : NULL;
	if( GdkWindow )
	{
		appSDL2ToolkitClicked( (void*)gdk_x11_window_get_xid( GdkWindow ) );
	}
}

// GTK destroys a widget's X window when the widget is taken out of its place (the toolkit moves a panel into a
// docking container, a notebook, a floating frame) and makes another when it is put somewhere: the viewports'
// windows inside are told before and after.
static void OnParentUnrealize( struct _GtkWidget* Widget, void* Data )
{
	appSDL2ParentWindowChanged( Widget, TRUE );
}
static void OnParentRealize( struct _GtkWidget* Widget, void* Data )
{
	appSDL2ParentWindowChanged( Widget, FALSE );
}

/** Whether a viewport's window is being made inside a window of the toolkit (appWxDeferredSizeEvent). */
static UBOOL GMakingChildViewport = FALSE;

bool appWxDeferredSizeEvent( wxEvent& Event )
{
	wxWindow* Window = wxDynamicCast( Event.GetEventObject(), wxWindow );
	if( GMakingChildViewport && Event.GetEventType() == wxEVT_SIZE && Window )
	{
		Window->PostSizeEvent();
		return true;
	}
	return false;
}

/** The X window of a wxWidgets window's handle, and where the widget is inside it. */
static void* NativeParentWindow( void* ParentWindow, INT& OutOffsetX, INT& OutOffsetY )
{
	struct _GtkWidget* Widget = (struct _GtkWidget*)ParentWindow;
	OutOffsetX = OutOffsetY = 0;
	if( Widget == NULL )
	{
		return NULL;
	}
	if( g_object_get_data( Widget, "ut3-child-viewports" ) == NULL )
	{
		g_object_set_data( Widget, "ut3-child-viewports", Widget );
		g_signal_connect_data( Widget, "unrealize", (void (*)(void))OnParentUnrealize, NULL, NULL, 0 );
		g_signal_connect_data( Widget, "realize", (void (*)(void))OnParentRealize, NULL, NULL, 0 );
	}
	// Realizing lays the widgets out, and their size handlers would run while the viewport is still being made:
	// Windows sends them nothing then. They run once the event queue is next seen.
	GMakingChildViewport = TRUE;
	gtk_widget_realize( Widget );
	GMakingChildViewport = FALSE;
	struct _GdkWindow* Window = gtk_widget_get_window( Widget );
	if( Window == NULL )
	{
		return NULL;
	}
	if( !gtk_widget_get_has_window( Widget ) )
	{
		// The widget draws in its parent's window, at its allocation.
		GtkAllocationRect Allocation;
		gtk_widget_get_allocation( Widget, &Allocation );
		OutOffsetX = Allocation.x;
		OutOffsetY = Allocation.y;
	}
	gdk_window_ensure_native( Window );
	const unsigned long XWindow = gdk_x11_window_get_xid( Window );
	// (the X server must know the window before another connection makes a child of it)
	gdk_flush();
	return (void*)XWindow;
}

#else

// The web toolkit (wxUniversal on a page's canvas) draws its controls itself and has no native windows: a window's
// handle is the window, and a viewport inside it is placed on the page by where the window is.
extern UBOOL (*GSDL2PageWindowOrigin)( void* ParentWindow, INT& OutX, INT& OutY, INT& OutLayer, INT& OutStack );
extern void (*GSDL2PageWindowPressed)( void* ParentWindow );
extern UBOOL (*GSDL2PageToolkitHasKeys)();

static UBOOL PageWindowOrigin( void* ParentWindow, INT& OutX, INT& OutY, INT& OutLayer, INT& OutStack )
{
	const wxPoint Origin = ParentWindow ? ((wxWindow*)ParentWindow)->ClientToScreen( wxPoint( 0, 0 ) ) : wxPoint( 0, 0 );
	OutX = Origin.x;
	OutY = Origin.y;
	// (the page window of its top-level window: the main frame's is 0, a floating frame's or a dialog's its own)
	wxWindow* TopLevel = ParentWindow ? wxGetTopLevelParent( (wxWindow*)ParentWindow ) : NULL;
	OutLayer = TopLevel && !static_cast<wxNonOwnedWindow*>(TopLevel)->IsMainFrame() ? static_cast<wxNonOwnedWindow*>(TopLevel)->GetCSSId() : 0;
	// (the toolkit keeps its list of top-level windows in the order they lie in, the main frame first)
	OutStack = TopLevel ? wxTopLevelWindows.IndexOf( TopLevel ) : 0;
	return ParentWindow == NULL || ((wxWindow*)ParentWindow)->IsShownOnScreen();
}

/** A press on a view brings its window up and takes the focus, as the toolkit does for a press on its own controls. */
static void PageWindowPressed( void* ParentWindow )
{
	wxWindow* TopLevel = ParentWindow ? wxGetTopLevelParent( (wxWindow*)ParentWindow ) : NULL;
	if( TopLevel && TopLevel->IsEnabled() )
	{
		TopLevel->Raise();
		((wxWindow*)ParentWindow)->SetFocus();
	}
}

/** The toolkit has the keys while a control has the focus: a text box, a list, a tree, a property's edit box. */
static UBOOL PageToolkitHasKeys()
{
	return wxDynamicCast( wxWindow::FindFocus(), wxControl ) != NULL;
}

void appWxStyleClass( wxWindow* Window, const char* StyleClass )
{
}

void appWxToolkitClicked( wxWindow* Window )
{
}

bool appWxDeferredSizeEvent( wxEvent& Event )
{
	return false;
}

#endif

/**
 * The file names the toolkit hands to the system. UnrealEd names its files the Windows way (backslashes, any
 * case: "wxres\\New.bmp" for wxRes/New.bmp); every name goes through the file manager's lookup here, as the
 * engine's own file access does.
 */
class FWxFileNameConv : public wxMBConv
{
public:
	virtual size_t ToWChar( wchar_t* Dest, size_t DestLen, const char* Src, size_t SrcLen = wxNO_LEN ) const
	{
		return wxConvUTF8.ToWChar( Dest, DestLen, Src, SrcLen );
	}
	virtual size_t FromWChar( char* Dest, size_t DestLen, const wchar_t* Src, size_t SrcLen = wxNO_LEN ) const
	{
		const wxString Given = SrcLen == wxNO_LEN ? wxString(Src) : wxString(Src,SrcLen);
		const FString UnixPath = FFileManagerUnix::ConvertToUnixPath( Given.AsChar16() );
		const wxString Found( *UnixPath );
		return wxConvUTF8.FromWChar( Dest, DestLen, Found.wc_str(), SrcLen == wxNO_LEN ? wxNO_LEN : Found.length() );
	}
	virtual wxMBConv* Clone() const
	{
		return new FWxFileNameConv;
	}
};
static FWxFileNameConv GWxFileNameConv;

/** Registers the toolkit's part of child viewports with the SDL client, and the file name lookup with the toolkit. */
void appInitWxPortable()
{
	wxConvFileName = &GWxFileNameConv;
#if !defined(__WXGTK__)
	GSDL2PageWindowOrigin = PageWindowOrigin;
	GSDL2PageWindowPressed = PageWindowPressed;
	GSDL2PageToolkitHasKeys = PageToolkitHasKeys;
#endif
#if defined(__WXGTK__)
	GSDL2NativeParentWindow = NativeParentWindow;
	// (application priority: above the theme's)
	void* StyleProvider = gtk_css_provider_new();
	gtk_css_provider_load_from_data( StyleProvider, GEditorStyle, -1, NULL );
	gtk_style_context_add_provider_for_screen( gdk_screen_get_default(), StyleProvider, 600 );
#endif
	// (the toolkit took the user's locale; numbers in the engine's files are written with a point)
	setlocale( LC_NUMERIC, "C" );
}

short GetAsyncKeyState( int VirtualKey )
{
	UBOOL bDown = FALSE;
	switch( VirtualKey )
	{
		case VK_LBUTTON:	bDown = wxGetMouseState().LeftIsDown(); break;
		case VK_RBUTTON:	bDown = wxGetMouseState().RightIsDown(); break;
		case VK_MBUTTON:	bDown = wxGetMouseState().MiddleIsDown(); break;
		case VK_SHIFT:		bDown = wxGetKeyState(WXK_SHIFT); break;
		case VK_CONTROL:	bDown = wxGetKeyState(WXK_CONTROL); break;
		case VK_MENU:		bDown = wxGetKeyState(WXK_ALT); break;
		case VK_SPACE:		bDown = wxGetKeyState(WXK_SPACE); break;
		default:			bDown = wxGetKeyState((wxKeyCode)VirtualKey); break;
	}
	return bDown ? (short)0x8000 : 0;
}

int GetCursorPos( POINT* OutPoint )
{
	const wxPoint Position = wxGetMousePosition();
	OutPoint->x = Position.x;
	OutPoint->y = Position.y;
	return 1;
}

int GetSystemMetrics( int Index )
{
	switch( Index )
	{
		case SM_CXVIRTUALSCREEN:	return wxGetDisplaySize().GetWidth();
		case SM_CYVIRTUALSCREEN:	return wxGetDisplaySize().GetHeight();
		default:					return 0;
	}
}

int MessageBox( HWND Parent, const char16_t* Text, const char16_t* Caption, unsigned Type )
{
	const int Answer = wxMessageBox( wxString(Text), wxString(Caption), (Type & 0xF) == MB_YESNO ? wxYES_NO : wxOK );
	return Answer == wxYES ? IDYES : Answer == wxNO ? IDNO : IDOK;
}

int MessageBoxA( HWND Parent, const char* Text, const char* Caption, unsigned Type )
{
	const int Answer = wxMessageBox( wxString(Text), wxString(Caption), (Type & 0xF) == MB_YESNO ? wxYES_NO : wxOK );
	return Answer == wxYES ? IDYES : Answer == wxNO ? IDNO : IDOK;
}

int MoveWindow( HWND Window, int X, int Y, int Width, int Height, int bRepaint )
{
	appSDL2MoveChildViewport( Window, X, Y, Width, Height );
	return 1;
}

int SetWindowPos( HWND Window, HWND InsertAfter, int X, int Y, int Width, int Height, unsigned Flags )
{
	// (only a viewport's window is placed this way; the stacking of a toolkit window is left alone)
	if( !(Flags & (SWP_NOMOVE|SWP_NOSIZE)) )
	{
		appSDL2MoveChildViewport( Window, X, Y, Width, Height );
	}
	return 1;
}

HWND SetFocus( HWND Window )
{
	appSDL2FocusChildViewport( Window );
	return NULL;
}

int SetWindowText( HWND Window, const char16_t* Text )
{
	return 1;
}

int IsWindow( HWND Window )
{
	return Window != NULL;
}

int GetWindowRect( HWND Window, RECT* OutRect )
{
	// (asked of the game's window by the remote control, to stand beside it: not known here)
	OutRect->left = OutRect->top = OutRect->right = OutRect->bottom = 0;
	return 0;
}

int SetForegroundWindow( HWND Window )
{
	return 1;
}

HWND SetActiveWindow( HWND Window )
{
	return NULL;
}

/** Before a menu opens from a press in a viewport: the toolkit's menu needs the pointer the viewport holds. */
void appWxBeforePopupMenu()
{
	appSDL2HandPointerToToolkit();
}
