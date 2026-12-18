/*=============================================================================
	WxPortable.h: What UnrealEd's code expects of wxWidgets 2.8 and of Windows, for a build on wxWidgets 3 or
	off Windows. Included by XWindow.h after the toolkit's headers and before the engine's.
=============================================================================*/

#ifndef _WXPORTABLE_H_
#define _WXPORTABLE_H_

#if UT3_WX3

// Names of wxWidgets 2.8 that wxWidgets 3 dropped.
#define wxOPEN				wxFD_OPEN
#define wxSAVE				wxFD_SAVE
#define wxOVERWRITE_PROMPT	wxFD_OVERWRITE_PROMPT
#define wxFILE_MUST_EXIST	wxFD_FILE_MUST_EXIST
#define wxMULTIPLE			wxFD_MULTIPLE
#define wxCHANGE_DIR		wxFD_CHANGE_DIR
#define wxHIDE_READONLY		0
#define wxTB_3DBUTTONS		0
#define wxDIALOG_MODAL		0
#define wxSP_FULLSASH		0
#define wxTHICK_FRAME		wxRESIZE_BORDER
#define wxADJUST_MINSIZE	0
#define WXK_PRIOR			WXK_PAGEUP
#define WXK_NEXT			WXK_PAGEDOWN
#define EVT_GRID_CMD_RANGE_SELECT	EVT_GRID_CMD_RANGE_SELECTED
#define EVT_COMMAND_SCROLL_ENDSCROLL	EVT_COMMAND_SCROLL_CHANGED

// The engine's text for wxWidgets 3's c_str(), which is an object and not a pointer (Core's FString takes it).
#ifdef _WINDOWS
inline const wchar_t* appWxText( const wxCStrData& In )		{ return In.AsWChar(); }
#else
inline const char16_t* appWxText( const wxCStrData& In )	{ return In.AsChar16(); }
#endif

/** A combo box one can type in tells of the Enter key only when asked to, there; 2.8 on Windows always did. */
inline long appWxComboStyle( long Style )					{ return (Style & wxCB_READONLY) ? Style : (Style | wxTE_PROCESS_ENTER); }

/** Before a menu opens from a press in a viewport, which holds the pointer while the button is down (WxPortable.cpp). */
void appWxBeforePopupMenu();

/** A number that is the same for two bitmaps that share their picture (2.8's GetHandle on Windows). */
inline const void* appWxBitmapId( const wxBitmap& In )		{ return In.GetRefData(); }

/** A colour as the number Windows keeps (0x00bbggrr). */
inline int appWxColourRef( const wxColour& In )				{ return In.Red() | (In.Green()<<8) | (In.Blue()<<16); }

#else

inline long appWxComboStyle( long Style )					{ return Style; }
inline const void* appWxBitmapId( const wxBitmap& In )		{ return (const void*)In.GetHandle(); }
inline int appWxColourRef( const wxColour& In )				{ return (int)In.GetPixel(); }

#endif // UT3_WX3

/**
 * Puts a window of the toolkit in a style class of the editor's (WxPortable.cpp): GTK's room around a button's
 * picture is larger than Windows' frame, and bars sized for Windows cut their pictures.
 */
#ifdef _WINDOWS
inline void appWxStyleClass( wxWindow* Window, const char* StyleClass )	{}
#else
void appWxStyleClass( wxWindow* Window, const char* StyleClass );
/** A mouse button went down in a window of the toolkit: a viewport that has the keyboard gives it back. */
void appWxToolkitClicked( wxWindow* Window );
/** A size event while a viewport's window is being made is sent again later: returns TRUE for one put off. */
bool appWxDeferredSizeEvent( wxEvent& Event );
#endif

#ifdef __EMSCRIPTEN__
// (the compiler's name for a page: this header comes before Core's PLATFORM_WEB)
/** Play in a page (WebPlay.cpp): the map is saved and the page plays it from its file in a tab of its own. */
void appWebPlayLevel();
/** The editor's map folders in a page: Open starts in the game's maps, the folder the page keeps is made (WebPlay.cpp). */
void appWebEditorMapFolder();
/** Where Save As starts in a page: the folder whose maps the page keeps. */
wxString appWebEditorSaveFolder();
#endif

/**
 * A viewport's window for a size handler; none while the viewport is still being made (a toolkit may send a size
 * event from inside the call that makes it, before the caller has the viewport).
 */
#define appWxViewportWindow(Viewport)	((Viewport) ? (HWND)(Viewport)->GetWindow() : (HWND)NULL)

// Text of the console support libraries' interface, which is wchar_t on every platform, as the engine's text and
// back; valid inside the expression it is used in.
#ifdef _WINDOWS
#define WCHAR_TO_TCHAR(Text)	(Text)
#define TCHAR_TO_WCHAR(Text)	(Text)
#else
#define WCHAR_TO_TCHAR(Text)	((const char16_t*)wxString(Text))
#define TCHAR_TO_WCHAR(Text)	((const wchar_t*)wxString(Text).wc_str())
#endif

#ifndef _WINDOWS

// Global hot keys are a Windows window's.
#undef EVT_HOTKEY
#define EVT_HOTKEY(id,fn)
#define RegisterHotKey(Id,Modifiers,Key)	(0)
#define UnregisterHotKey(Id)				(0)

/*-----------------------------------------------------------------------------
	The Win32 calls UnrealEd makes directly: the handle of a viewport's window, the keyboard and mouse state,
	the desktop's size, a message box. WxPortable.cpp has them.
-----------------------------------------------------------------------------*/

typedef void*	HWND;
typedef void*	HDC;
typedef long	LRESULT;
struct POINT	{ long x, y; };
struct RECT		{ long left, top, right, bottom; };

#define HWND_TOP		((HWND)0)
#define HWND_TOPMOST	((HWND)-1)
#define HWND_NOTOPMOST	((HWND)-2)

enum
{
	SWP_NOSIZE = 0x0001, SWP_NOMOVE = 0x0002, SWP_SHOWWINDOW = 0x0040,
	MB_OK = 0, MB_YESNO = 4, MB_ICONWARNING = 0x30, IDOK = 1, IDYES = 6, IDNO = 7,
	WM_APP = 0x8000,
	SM_XVIRTUALSCREEN = 76, SM_YVIRTUALSCREEN = 77, SM_CXVIRTUALSCREEN = 78, SM_CYVIRTUALSCREEN = 79,
	VK_LBUTTON = 0x01, VK_RBUTTON = 0x02, VK_MBUTTON = 0x04,
	VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12, VK_SPACE = 0x20,
	VK_OEM_1 = 0xBA, VK_OEM_PLUS = 0xBB, VK_OEM_COMMA = 0xBC, VK_OEM_MINUS = 0xBD, VK_OEM_PERIOD = 0xBE,
	VK_OEM_2 = 0xBF, VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD, VK_OEM_7 = 0xDE,
};

/** 0x8000 while the key or mouse button is down. */
short GetAsyncKeyState( int VirtualKey );
int GetCursorPos( POINT* OutPoint );
int GetSystemMetrics( int Index );
int MessageBox( HWND Parent, const char16_t* Text, const char16_t* Caption, unsigned Type );
int MessageBoxA( HWND Parent, const char* Text, const char* Caption, unsigned Type );

// A viewport's window (FViewport::GetWindow) inside the panel that holds it.
int MoveWindow( HWND Window, int X, int Y, int Width, int Height, int bRepaint );
int SetWindowPos( HWND Window, HWND InsertAfter, int X, int Y, int Width, int Height, unsigned Flags );
HWND SetFocus( HWND Window );
int SetWindowText( HWND Window, const char16_t* Text );
int IsWindow( HWND Window );
int GetWindowRect( HWND Window, RECT* OutRect );
int SetForegroundWindow( HWND Window );
HWND SetActiveWindow( HWND Window );

#endif // !_WINDOWS

#endif
