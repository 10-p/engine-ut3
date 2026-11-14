# The editor: where it runs, and the way to Linux and the web

## What exists

UnrealEd builds and runs on Windows (`windows-ed`, `BUILD.md`): the frame, the generic browser on retail's
packages, a map loaded from the command line, views dragged (`docs/porting/LOG.md`, "UnrealEd on Windows").
Its windows are wxWidgets 2.8.9 for Windows and its viewports are `WinDrv` child windows drawn by Direct3D 9.

## What the code needs from a platform

Counted in `Source/UnrealEd` (167 files, 218,000 lines):

| Dependency | Size | Note |
|---|---|---|
| wxWidgets 2.8 (frames, dialogs, XRC layouts, AUI docking, grid, tree, html) | everywhere | the toolkit decides where the editor runs |
| Viewports as child windows of wx windows | 35 `GetHandle()` calls, 65 uses of the viewport holders in 30 files | `CreateWindowChildViewport(Client, (HWND)GetHandle())`, then `::MoveWindow` |
| Win32 directly | `HWND` 85 times in 32 files, key state 10, registry 7 (one file), OLE/COM 19 in 9 files (source control, speech), cursor 2 | small; most of it is the viewport handle |
| Text | 1,600 lines hand `TEXT("...")` or a `TCHAR*` to wx | on Windows both are 16-bit `wchar_t` |

Two of these are the real work off Windows:

- **Text width.** The engine's `TCHAR` is 16 bits on every platform (retail's packages, script and shader cache
  keys depend on it). wxWidgets 2.8's `wxChar` is the C library's `wchar_t`: 32 bits on Linux and in Emscripten.
  Either wx is built with 16-bit characters (`-fshort-wchar` and its uses of the C library's wide functions sent
  to the engine's `UnTChar16.h`, as the engine itself does), or every one of the 1,600 boundaries converts. The
  first is one piece of work in the toolkit; the second touches Epic's code everywhere.
- **Viewports.** `USDL2Client::CreateWindowChildViewport` refuses a parent window today. The editor's views must
  be drawn by the OpenGL renderer into places the toolkit gives them.

## Linux: tried, not built

What the attempt found:

- The drops carry wxWidgets' sources for Windows only: `src/msw`, plus the port-independent `common`, `generic`
  and `univ` (wxUniversal, which draws every control itself). `src/x11` is an empty folder and there is no GTK
  port, and no headers for either.
- Upstream 2.8.12 has them (`../external/wxwidgets-2.8.12`, fetched for this survey; not in the repository).
  Its GTK port needs GTK 2 development files (not on this machine, and not a library the web has). Its X11 port
  (wxUniversal on Xlib, 32 files, 17,400 lines) refuses a Unicode build without Pango ("pangox library not
  found, library cannot be compiled in Unicode mode"), which this machine's 32-bit side does not have either;
  the editor is Unicode.
- So no Linux executable with UnrealEd was linked. Nothing in UnrealEd itself was the obstacle: the toolkit
  port, the text width and the viewports are.

## The web: explored

- wxWidgets has no WebAssembly port in its releases. The wx-dev list has a proposal from 2026 for an Emscripten
  port that renders controls as HTML and JavaScript, and an older thread (issue 18600) about building
  wxUniversal with Emscripten; both are for today's wxWidgets 3, whose API UnrealEd's 2008 code does not compile
  against without a port of its own.
- wxUniversal is what makes a port small: only the low-level classes are per platform. Upstream's DirectFB port
  of 2.8 shows the size: 20 files, 5,400 lines (application and event loop, top-level window, window, device
  contexts, bitmap, font and font manager, pen, brush, region, cursor, settings). DirectFB's model is SDL's:
  one surface per top-level window, child windows are regions wx paints itself.

## The way that serves both

One low-level wxUniversal port on SDL 2 and OpenGL, in the 2.8.9 tree the editor already compiles against,
gives Linux and the web the same editor:

1. **The editor on the portable client, on Windows first.** Build `windows-ed` with `SDL2Drv` and `UT3GLDrv`
   and give `USDL2Client::CreateWindowChildViewport` a parent (a child window, `SDL_CreateWindowFrom`), so the
   OpenGL renderer draws the editor's views while the toolkit is still wxMSW. This proves the renderer under the
   editor (several viewports, wireframe and lit modes, hit proxies) where everything else already works, and is
   compared with the Direct3D editor frame by frame.
2. **wxUniversal on Windows.** The drop's makefile builds wxMSW/Universal (`WXUNIV=1`): the editor with controls
   drawn by wx itself. What UnrealEd uses that wxUniversal lacks or draws badly (AUI docking, the grid, the tree,
   XRC handlers) shows here, with a working native build beside it.
3. **`wxSDL`: the low-level port** (the size of the DirectFB port): each top-level wx window is a surface drawn
   in software and shown as a texture in the one SDL window; events come from SDL; fonts from FreeType (or the
   C library has none on the web: a font file is served); the editor's viewports are rectangles of the same
   OpenGL frame. With 16-bit `wxChar`.
4. **Linux**, then **the web**: the same executable layout as the game's page build. The web adds the things the
   game's page already solved (files through the host, no blocking loops: modal dialogs and the progress window
   need the event loop to return to the browser, which wx 2.8's nested loops do not do without Asyncify).

Risks, in the order they would bite: modal loops on the web; the amount of wx that UnrealEd uses beyond
wxUniversal's well-kept controls; text rendering quality; memory (the editor loads uncooked-style data and keeps
editor-only objects; the page build is at 4 to 5 GB for a match already).

## Open in the Windows editor

- Cascade (`BLOCKERS.md`); COLLADA; FaceFX Studio; source control.
- Saving: retail's maps are cooked, and the editor refuses to save cooked packages, as retail's editor does. A
  new map saved and loaded again has not been tried.
- The progress window of a map load stays on the screen on the private X server (no window manager); on a
  desktop it closes.
- Only the UT3 game is built with the editor (ExampleGame needs its `ExampleEditor` package).
