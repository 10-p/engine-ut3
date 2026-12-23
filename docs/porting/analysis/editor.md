# The editor: where it runs, and the way to the web

## What exists

UnrealEd builds and runs on **Windows** (in `windows-ref`'s `UT3.exe`: wxWidgets 2.8.9 from `Thirdparty/wxWidgets`, viewports are
`WinDrv` child windows drawn by Direct3D 9) and on **Linux** (`native-ed`: wxWidgets 3.1.5 on GTK 3, viewports
are child windows of the SDL client drawn by the OpenGL renderer). Both from the same UnrealEd sources
(`BUILD.md`; `docs/porting/LOG.md`, "UnrealEd on Windows" and "UnrealEd on Linux").

## What the code needs from a platform

Counted in `Source/UnrealEd` (167 files, 218,000 lines):

| Dependency | Size | Note |
|---|---|---|
| wxWidgets (frames, dialogs, XRC layouts, AUI docking, grid, tree, html) | everywhere | written for 2.8; the toolkit decides where the editor runs |
| Viewports as child windows of wx windows | 35 `GetHandle()` calls, 65 uses of the viewport holders in 30 files | `CreateWindowChildViewport(Client, (HWND)GetHandle())`, then `::MoveWindow` |
| Win32 directly | `HWND` 85 times in 32 files, key state 10, registry 7 (one file), OLE/COM 19 in 9 files (source control, speech), cursor 2 | small; most of it is the viewport handle |
| Text | 1,600 lines hand `TEXT("...")` or a `TCHAR*` to wx | on Windows both are 16-bit `wchar_t` |

## Linux: how it is built

**The toolkit is wxWidgets 3.1.5 (GTK 3), not 2.8.** The drops carry wxWidgets 2.8's sources for Windows only;
upstream 2.8's GTK port needs GTK 2 and its X11 port needs Pango's X backend, neither of which a current system
has. 3.1.5 is also the version the WebAssembly port of wxWidgets is made from (below), so the work of moving
UnrealEd's code to the 3.x API is done once for both. The build tree builds it at its first configure
(`cmake/UT3Wx.cmake`, `cmake/deps/wx`): static, 32-bit, without RTTI (as the engine is compiled: wx lays out its event classes
differently with and without), with its own prefixed copies of libpng and zlib (the engine has its own
libpng 1.2: the two must not meet), and with the patch `Thirdparty/wxWidgets3/char16-text.patch`.

**Text.** The engine's `TCHAR` is 16 bits on every platform; wxWidgets 3's character is `wchar_t`, 32 bits on
Linux and in a browser. The patch gives `wxString` (three headers, no library code) a constructor and an
assignment from `const char16_t*`, a conversion to it, comparisons and `+` with it, and a format constructor;
`c_str()`'s object converts to it too, and its conversions to narrow text can be switched off
(`wxNO_NARROW_CSTRDATA_CONV`), so that an expression such as `FString(Dialog.GetPath().c_str())` has one meaning.
On the engine's side `FString`, `FFilename` and `FName` take wx 3's `c_str()` object (`UT3_WX3`, `UnString.h`).
With that, all but about twenty of the 1,600 boundary lines compile as Epic wrote them.

**The rest of UnrealEd's code**: 122 lines added and 47 removed in 28 files of UnrealEd and Editor, each valid
for both toolkits (events sent
through `GetEventHandler()`, `IsOk()` on a tree item, an empty `wxArrayString` where 2.8 took `0`, console
support text through `WCHAR_TO_TCHAR`), and one header, `Inc/WxPortable.h`, with
- the 2.8 names that 3 dropped (`wxOPEN`, `wxSAVE`, `wxTB_3DBUTTONS`, `WXK_PRIOR` ...),
- off Windows, the few Win32 names UnrealEd uses directly (`HWND`, `POINT`, virtual key codes) and the calls,
  implemented in `Src/WxPortable.cpp` on wxWidgets and the SDL client: `GetAsyncKeyState`, `GetCursorPos`,
  `MessageBox`, and `MoveWindow`/`SetWindowPos`/`SetFocus` for a viewport's window.

The toolkit's file names go through the engine's Unix path lookup (a `wxMBConv` installed as `wxConvFileName`):
UnrealEd names its pictures `wxres\\New.bmp`, and the folder is `wxRes`.

**The launcher.** Epic's main loop for the editor lives in its patched wxWidgets 2.8 (`wxEventLoop::MainRun`:
a frame of the engine and the toolkit's idle work while no event waits, then the events). wxWidgets 3 has no such
hook: `WxLaunchApp::OnRun` (`LaunchMisc.cpp`, `UT3_WX3`) is that loop. `LaunchEngineLoop.cpp`'s editor branch was
fenced to Windows ("FIXME: get editor working on Unix"); it is open to every build with UnrealEd.

**Viewports.** `USDL2Client::CreateWindowChildViewport` makes an X11 child window inside the X window of the wx
panel (`SDL2ChildWindowX11.cpp`), with the visual SDL gives OpenGL windows, and hands it to SDL as a foreign
window; the renderer already drew to one window per viewport. The toolkit's side (which X window a wx handle is)
comes through a hook UnrealEd registers (`GSDL2NativeParentWindow`). Three things had to be learnt:
- SDL asks the X server for input only in windows it made: the events are asked for on SDL's connection.
- GTK destroys a widget's X window whenever wx moves the widget (into the docking container, a notebook, a
  floating frame), and a child window dies with its parent: the viewport's window is parked under a hidden window
  at the widget's `unrealize` and put back at its `realize`.
- A child viewport never has the window system's keyboard focus (the toolkit's top window keeps it): it takes
  keys while the pointer is over it or while it holds the mouse.
- A view holds the mouse from its first button down to its last one up, as `WinViewport` does: the linked-object
  graphs (materials, Kismet, Cascade) pan only then (`HasMouseCapture`).
- wxWidgets 3 takes a window's size at creation for its least size, which 2.8 did not: the main views' splitters give
  it up (`NewSplitter`), or the middle sash stays where it is and a maximised view covers half the frame. In a page
  the views keep their shares of the frame at every size of the page.

On a Wayland desktop both the toolkit and SDL go through the X server (`GDK_BACKEND=x11`, `SDL_VIDEODRIVER=x11`,
set by the launcher in editor mode).

**Three things in the engine's Unix layer that only showed with a C++ toolkit in the same program:**
- `operator new` and `delete` were inline-only on Unix (Epic: so that system libraries never get the engine's
  allocator). wxWidgets' inline functions are then compiled twice, once on each allocator, and the linker keeps
  one copy of each: memory allocated on one side was freed on the other. A build with UnrealEd has one
  program-wide definition instead (`Core/Src/UnOperatorNew.cpp`).
- The engine's `SIGCHLD` handler collects every child process. GTK starts helper processes (its image loaders)
  and then never learns how they ended, which ended in an abort at the first icon. In editor mode the signal is
  left to the toolkit.
- wxWidgets was first configured with the system's libpng 1.6, and the engine's PNG code (built for the vendored
  libpng 1.2) was linked to it: hence wx's bundled, prefixed copies, and the engine's own copies are not exported
  from the executable (`--exclude-libs`).

## The web: explored, and the route

- A WebAssembly port of wxWidgets exists: **ahilss/wxWidgets-wasm** (the port Wavacity, Audacity in a browser,
  runs on). It is wxWidgets 3.1.5 with a `wasm` port on wxUniversal (`src/wasm`, 7,600 lines: every control is
  drawn by wx itself on a 2D canvas through `EM_ASM`, the loop is `emscripten_set_main_loop`, no Asyncify in the
  port). Looked at here (`../external/wxwidgets-wasm`): it is the same release the Linux editor is built on, so
  UnrealEd's code as it now stands is what that port would compile.
- What is between this and an editor in a page, in the order it would be done:
  1. Build the fork's library for wasm32 with the text patch (its headers are 3.1.5's; one slip in its `defs.h`
     needs a fix) and compile UnrealEd against it: what wxUniversal lacks or draws badly of what UnrealEd uses
     (AUI docking, the grid, XRC handlers) shows here.
  2. Viewports: a WebGL canvas placed over the toolkit's canvas where a child window would be (the same
     `CreateWindowChildViewport` contract, a third implementation beside Win32 and X11).
  3. Modal dialogs and the progress window: wx's nested event loops cannot block in a page. The fork's
     applications use Asyncify or callbacks for them; UnrealEd has several hundred `ShowModal` calls.
  4. Memory: the editor keeps editor-only objects and loads more than a match does; the page build is at 4 to
     5 GB for a match already (wasm32's limit is 4 GB).
- Step 1 is done: `wasm-ed` compiles UnrealEd against the port and links (`build-wasm-ed/web`, a 40 MB module
  beside the game's 28 MB). The toolkit is a dependency of its own (built by the tree's first configure, `cmake/deps/wx`,
  with `Thirdparty/wxWidgets3/wasm-port.patch`), built as the engine's web build is: threads, WebAssembly exceptions (for its
  bundled C libraries too: libpng's setjmp and longjmp must be WebAssembly's), no RTTI, the same text patch. What
  the port needed: wxUniversal switched on explicitly and its own `--with-wasm` left out, the system libpng and zlib
  taken out of its configure, a newer `config.sub` for the bundled expat, the rich text library off; its install
  leaves out the `wxrc` helper (which does not link) and the generic headers its library is built with (the colour
  dialog's), and names the libraries with the host where `wx-config` names them without; its `wxFont` declares
  `SetWeight` again and so hides the overloads for the 2.8 constants (`wxBOLD`); it declares the 2.8 brush and pen
  constructors with an int style without defining them, and has no `wxFindWindowAtPointer`. The script patches
  each of these in the clone.
- What UnrealEd's code needed, each valid for every toolkit: the `wxMenuItem` constructor with `wxITEM_NORMAL` (the
  2.8 one with a bool for "checkable" is GTK's and Windows' only); `WxLevelViewportWindow` names the viewport
  client's `Invalidate` (the port's `wxWindow` has one too); `WxPortable.cpp`'s GTK parts (style classes, the X
  window of a toolkit widget for child viewports) are for `__WXGTK__` only. The toolkit's `-fno-exceptions` is not
  passed on (the editor keeps the engine's setting); FCollada's libxml2 had three functions whose definitions said
  `int` where the declarations said `intptr_t`, the same type on 32-bit Windows and Linux and not in wasm32; the
  page build brings the UTEditor package with the editor, as the desktop build does.
- It runs in the game's page (`?editor=1`: the page ships the editor build as `SDLLaunch-editor.*` beside the game's
  binary, with Epic's layouts and pictures under `Binaries`): the editor's frame fills the page with its menus, tool bars and mode bar, the Generic Browser
  lies along the page's right side, a map opens (DM-Deck) and the perspective view draws it and takes the mouse
  (an actor is selected, a drag moves the camera), menus open, modal dialogs run (File > Open starts in
  `UTGame/CookedPC/Maps`, and in the folder of the map once one is opened or saved). How:
  - The port's calls to the page (`EM_ASM`, its JavaScript `wx.js`) run on the page's main thread
    (`MAIN_THREAD_EM_ASM`): the engine's thread is a worker. Its elements have names of their own beside the
    engine's `#canvas` (`#wx-canvas`, the main window, which takes the pointer; `#wx-window-container`, the other
    windows, each a canvas that lets the pointer through), made by `tools/web/editor-shell.js` and shown once the
    toolkit makes its main window; a pointer event over the engine's canvas inside one of those windows (a menu, a
    dialog) goes to `#wx-canvas`. Both scripts are `--pre-js` of the editor's page build.
  - The engine's thread goes back to the browser after every frame: the launcher starts the toolkit and the editor
    by hand (`wxEntryStart`, `CallOnInit`) and the page's event loop runs one turn of the editor's main loop a frame
    (`WxLaunchApp::WebFrame`: a frame of the engine, the toolkit's events, its painting and its idle work). The
    editor's frame is the toolkit's top window, fitted to the page; windows saved at places of a desktop are brought
    into the page when they are first shown, a floating frame (the browsers' container) along its right side when it
    is wide, else below the main frame's menu and tool bars. A frame or dialog has the port's title bar (the port
    gave none to a frame kept off the task bar, as the floating frames are: the toolkit script adds it), is moved and
    closed by it, and from then on is only kept where some of its title bar can be taken. The floating frames lay
    their bars out in their own size handlers, as the editor's frame does (`WxFloatingFrame::ChildArea`).
  - Modal dialogs: the port's `ShowModal` returned at once (a browser's main thread cannot wait); on the worker the
    toolkit script makes it a loop that takes the page's input, paints and idles until `EndModal`.
  - Drawing: the port asks the page's main thread for each drawing call. Calls that return nothing are queued
    without waiting (the queue keeps their order, and a call that waits runs after everything queued before it; text
    and point lists go as copies the page frees), a window context's number is chosen by the program so that making
    one does not wait, and a text's width is measured once per font. A top-level window that only moves keeps its
    canvas and its pixels, and its owner is not drawn again: a dialog dragged by its title bar costs no drawing
    (LOG.md, "The web editor: a dragged dialog").
  - The page's input reaches the toolkit as calls queued to the engine's thread, and a thread does not take its
    queued calls inside one of them: a dialog opened from a click (the tool bar's Play, whose command runs inside
    the click) never had its input. The toolkit script makes each input callback hand its event to the
    application's pending events, which the main loop and a modal loop both run (a menu's command was already one).
  - Double clicks: the port takes a press's click count from the browser's event, which Emscripten's mouse event
    does not carry, so every press was a first one. A press within 500 ms and 4 pixels of the one before, with the
    same button, is the second of a double click (Windows' rule, and the engine's views'), and the toolkit gets it as
    Windows and GTK give it: down, up, double click, up. The views take theirs from SDL's events, as before.
  - The file dialog (the toolkit's own): an Enter its name box takes does not press OK as well (wxUniversal's text
    control passed every Enter on to the default button, as the native ports do only with one nobody took); OK on a
    folder enters it, as the native dialogs do, and a folder entered from the name box leaves the box empty. In every
    text box Ctrl+A takes all of the text and Ctrl+Y redoes (Ctrl+A was wxUniversal's redo).
  - The page's launcher gives its URL first and the editor's switch after it (the target's `editor`
    engine options); the editor's page build puts "editor" first again, with the URL's map.
  - The views: a window's handle is the window itself in the port (it was NULL), so a view keeps its parent. The
    page has one canvas for the engine and the views share it: it lies over all of them and over the toolkit's
    windows, each view draws at its own size and is shown in its own place in it (`GRHIPageViewRect`), and the page
    clips the canvas to what of the views no toolkit window above them covers (`tools/web/editor-shell.js`: the
    editor tells it each view's place and the toolkit's page window the view lies in). The canvas keeps nothing from
    one frame to the next, so each view keeps its last frame in a texture of its own and every present shows them
    all, in the order their windows lie in (`GRHIPageViewStack`): a floating window's view covers the main frame's.
    A window that is moved or brought up costs one view's drawing, not every view's; a view that is gone is taken off
    the page at once. The pointer: the clip leaves the
    toolkit's bars and windows the pointer; a press on a view (the topmost one there) gives that view the canvas's
    SDL window, which has the pointer and the keys, brings its window up and takes the toolkit's focus, and a press
    keeps the pointer on the canvas it began on, the engine's or the toolkit's, until it is let go: a window's edge or
    a sash is dragged across the views. The wheel is the view's under the pointer. Every key reaches
    both the toolkit and SDL: a view leaves the keys to the toolkit while one of its controls has the focus.
  - The order the toolkit's windows lie in is its list `wxTopLevelWindows`, the main frame first and the topmost last:
    raising a window, showing one and pressing one move it (with the windows it owns) to the end; the page's
    z-indices are given in that order, and the search for the window under the pointer and the views' stacking read
    the list. A frame or dialog with `wxRESIZE_BORDER` is sized by its left, right and bottom edges and its lower
    corners, once a frame, and keeps its pixels until it is drawn again. While a modal dialog is open the views take
    no pointer.
  - A control on a tool bar is moved to its place when the bar is laid out: wxUniversal moved it while drawing the
    bar, after skipping every tool without a bitmap, so controls stayed in the bar's corner, one over the other. The
    toolkit places a frame's menu, tool and status bars at every size, whatever size handler the frame has (UnrealEd's
    frames have their own, which kept wxUniversal's from placing them). A menu bar attached again to the frame it was in
    is its child again (the browsers' container changes menus with its pages), and Escape in a menu lets the bar go
    of the mouse.
  - Painting: the toolkit paints between events; a long task (a map load) paints through `wxWindow::Update()`, at most
    every 50 ms, which the progress dialog calls when its text or its bar changes. A window draws inside its own
    visible part, and the captions of docked panes at their panes.
  - What the port lacked or did otherwise, patched by the toolkit script: `wxBitmap::LoadFile` (GTK's, through
    `wxImage`), the installed headers and library names. UnrealEd's side for wxUniversal: the file dialog gets the
    system's folder (the engine's `..\UTGame\...` through the Unix path lookup), the view windows' size handler waits
    for their viewport.
- The maps it opens: the first word after `editor` on the command line, with or without `.ut3`, or File > Open. A
  package is looked up by name in the cooked game's folders and, as in the game, in the mods' and map packs'
  (`UTGame/Published/CookedPC`, a conversion's `Published`): the editor's Init scans them
  (`FPCPlatformDownloadableContent::FindDownloadableContent`) and takes their packages alone, since their inis are the
  game's settings.
- Making and playing a map: the editor's map folder in a page is `UTGame/CookedPC/CustomMaps` (made at start, where
  Save As starts), the folder whose maps the page keeps in the browser's storage and lists in its map list. The tool bar's Play
  (`Source/UnrealEd/Src/WebPlay.cpp`; Play from here too) saves the map when it has changes or no file yet (Save As
  for a new one: a name typed without an extension gets the map's, as Windows' file dialog gives it) and hands the
  file to the page (`Module.ufrontEditorPlay`), which stores it and points one tab of its own at the game on that map
  (`?map=<map>&launch=1`, a map link that launches without the Start click). Play again, or a reload of that tab,
  plays the map as last saved. A map saved in a folder the page does not keep is refused with a message saying where
  to save it. Made with the editor's commands (`BRUSH ADD`, `ACTOR ADD CLASS=PlayerStart`, `MAP REBUILD`), saved
  from Play's Save As and played in the second tab, again after a reload: the front end's
  `packages/e2e/ut3-wasm-editor.spec.js`.
- Menus: wxUniversal sent a menu item's command and closed the menu after it, so a dialog the command opened ran
  its loop under the open menu; the toolkit script makes the menu close first, as native menus do. The port's
  `PopupMenu` returned at once, while UnrealEd's context menus are its callers' locals: it now waits for the menu
  to close, as a modal dialog waits.
- Wireframe: OpenGL ES (WebGL) has no polygon mode, and a wireframe draw of triangles came out filled (the top,
  front and side views). The renderer draws such a draw as the triangles' edges: a line list made once from the
  triangles' indices (read back from the card) and kept with the index buffer until it is written again; draws with
  no index buffer use a line list of the vertices in order. The read-back is WebGL 2's `getBufferSubData`, linked by
  name: Emscripten's table of function names, where the renderer finds the rest, does not have it.
- Shaders: the editor loads the shipped shader cache at its start, as the game does once a player's package is there
  (`LoadShippedShaderCache`), and compiles only what neither it nor retail's cache has. Its draws wait for the
  driver's programs, on Linux too: the game leaves out a draw whose program is not ready and has it a frame later,
  and a view that is not realtime has no later frame (black views and thumbnails).
- Scrolling: wxUniversal scrolls a window by copying its pixels, and the port's copy read from the top-level
  window's corner instead of the window's place (the Generic Browser's trail of copies of itself); the copy is
  corrected, and in a page a scrolled window is drawn again rather than copied.
- A view that shares the canvas draws over its own last frame (black before its first), as a viewport draws over
  its own back buffer on Direct3D: the renderer's one back buffer holds whichever view drew last, and a view that
  draws only part of its area (the Generic Browser between its thumbnails) showed another view's picture there.
- Left as it stands (the owner, 18 Nov: an experiment, not a way to work), with these open: memory is not tried; Play
  from here starts at the map's own start.

## Open in the editor

- Cascade (`BLOCKERS.md`); COLLADA; FaceFX Studio; source control.
- Saving: retail's maps are cooked, and the editor refuses to save cooked packages, as retail's editor does. A
  new map is built, saved and played, on Windows and on Linux.
- On Linux: only the main frame, the generic browser and the dialogs of the test were used (`BLOCKERS.md`); a
  viewport takes keys while the pointer is over it, not after a click elsewhere; the command box keeps its text
  after Enter.
- The progress window of a map load stays on the screen on the private X server (no window manager); on a
  desktop it closes.
