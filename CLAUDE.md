# Working rules for engine-ut3

Read `README.md`, `BUILD.md` and `docs/porting/PLAN.md` first.

## The work folder

- Nothing is written outside `/home/ion/WorkUT3`: not builds, not scratch files, not wine prefixes
  (`../bin/wine-run.sh` keeps wine's prefix and HOME inside). Scratch files go in `../.cache/scratch`.
- `../ut3-assets`, `../ut3-retail-binaries`, `../ut3-mods` and `../epic-sources` are read-only. `../ut3-assets` is a link
  to the cooked game folder (`/home/ion/WorkUnreal/assets/ut3-assets`, `tools/cook.py`'s output: an overlay on a
  read-only image, so links into it are symbolic); `../ut3-retail-binaries` holds what the cooked folder has not, the
  retail install's programs and redistributables (Epic's `UT3.com`, the DirectX cab, AGEIA's PhysX 2.7.3 DLLs). Retail's
  own `UT3.exe` reads LZO packages and Bink movies only: A/B runs of it need the game as installed
  (`UT3_RETAIL_INSTALL`). Run trees link to their big files, one link per file; a tree never holds a link to a whole folder of theirs, and files a game writes beside (Engine/Shaders,
  localization, inis) are copies. A write through a link lands in the original: that is how retail's exe once
  overwrote temporary files in the install and a mod install put links there.
- Commits are local until the user asks for a push (`origin`: the private GitHub repository).

## Commits and documents

- One coherent step per commit, Conventional Commits (`feat:`, `fix:`, `build:`, `docs:`, `chore:`), no step numbers
  or dates in the subject.
- `README.md`, `BUILD.md` and this file describe the present state. `docs/porting/LOG.md` is the record of what was
  found; `docs/porting/BLOCKERS.md` lists what is open and is edited as items close.

## Code

- Be gentle with Epic's code. Change what the port needs, keep the other branch of a conditional alive, leave
  Epic's comments alone.
- Our comments are one or two lines describing the code as it is: no history, no work ids, no dates.
- What a build contains is decided in CMake (`UT3_WITH_*`), and the launcher registers the packages that were
  built. Do not make "Windows" mean "has the editor" or "has Direct3D".
- Published mods must load as they are. A change that makes retail-compiled script or v512 packages unreadable is
  wrong, whatever else it fixes.
- The source files are Latin-1 with LF line ends. Search them with `grep -a`.
- A UObject is created with `new UFoo` or `new(Outer) UFoo`, never `new UFoo()`: the object allocator fills in the
  class and index before the constructor runs, and with "()" a class that declares no constructor is zeroed again
  (Visual C++ 2005 did not do that; Clang does).
- A shader class serializes exactly the parameters retail's class did, in retail's order: `tools/dev/shadercache.py
  sig` lists them from retail's shader cache. A cached shader whose size does not fit is dropped.
- `Engine/Shaders/*.usf` keep their original bytes (CRLF). Compiled shaders are keyed on a CRC of the source text,
  so any edit there, even whitespace, makes a shipped shader cache stale for the shaders that include the file.
- `TCHAR` is 16 bits on every platform (`char16_t` on Unix, `TEXT("x")` is `u"x"`): script strings, names and
  packages are UTF-16 and the shader cache's keys are computed from the bytes of such strings. On Unix the `_tcs*`
  names and the engine's printf go to `Core/Inc/UnTChar16.h`, never to the C library's `wchar_t` functions; `%s` is
  a `TCHAR` string and `%S`/`%hs` a `char` string, as with Microsoft's library. A system call that takes text gets
  `TCHAR_TO_UTF8(...)`.
- Code for one platform goes in that platform's files (`UnVcWin32`, `UnUnix`, the drivers) and the CMake lists
  choose the files. In shared code prefer "not a console" (`!CONSOLE`) to "Windows" when the thing is true of every
  desktop system: the compatibility levels, the editor commandlets and the client fallback were all Windows-only
  by accident.
- The OpenGL renderer keeps Direct3D's conventions instead of converting to OpenGL's: every vertex shader turns
  y over (D3D9ToGLSL's epilogue), so a render target's row 0 is its top row, and the frame is turned back once,
  when it is shown. Viewport, scissor, read-back and texture rows therefore take the numbers Direct3D takes, and
  what Direct3D calls a clockwise triangle is OpenGL's front face. Do not flip anything anywhere else.
- A texture's levels all get their storage when the texture is created, the base level first. Levels given to
  a driver before their base level can be lost (NVIDIA).
- Client and driver behaviour follows `engine-uc2` and `engine-ut2004` where they have it (same ini key, same
  default): look there first. Fullscreen is borderless by default; the renderer hears "fullscreen" only for an
  exclusive mode.
- In a page the viewport is the canvas: its size comes from the page (SDL2Viewport.cpp's watch), never from the
  inis or a resolution command, and it is followed at once. Do not add a delay or a poll there.
- C++ leaves the order of a call's arguments open, and Visual C++ evaluated them last to first, Clang on Unix
  first to last. Where two arguments of one call each draw a random number (`FVector(appFrand(), appFrand(),
  appFrand())`) or have other side effects whose order matters, draw them into locals first, last to first, so
  every platform gets what the retail game got.
- `appSleep(0)` is for loops that ask again and again; it must stay short on every platform (it was 10 ms on
  Unix once, and everything that waits that way crawled).
- UnrealEd's sources serve two toolkits: wxWidgets 2.8.9 on Windows (`Thirdparty/wxWidgets`) and 3.1.5 on Linux
  (built by the build tree itself, `cmake/UT3Wx.cmake`). A change there compiles for both: 2.8's names that 3
  dropped and the Win32 calls UnrealEd makes are in `UnrealEd/Inc/WxPortable.h`; engine text goes to wx as it is
  (`TEXT("...")`, `*FString`), and comes back with `FString(X.c_str())`. What a toolkit sends while a window is
  made or destroyed differs: a handler checks that what it uses exists.
- A Unix build with UnrealEd has one program-wide `operator new` (`Core/Src/UnOperatorNew.cpp`) and leaves
  `SIGCHLD` to the toolkit in editor mode; the toolkit is built without RTTI and with its own libpng and zlib.
  Do not undo any of the four: each was a crash (`docs/porting/LOG.md`, "UnrealEd on Linux").
- No C++ library containers or strings (`std::string`, `std::vector`, `std::unordered_map`) in code that includes
  the engine's headers: `UnFile.h` puts `operator new` and `delete` on the engine's allocator inline, while the
  library's prebuilt string code allocates with its own, and one frees the other's memory ("free(): invalid
  pointer"). `TArray`, `FString` and `TMap` do it. (NxCompat, which includes no engine header, may.)
- A build is `cmake --preset <p>` and `cmake --build --preset <p>`, nothing else: a library a preset needs is built by
  CMake from its source (`cmake/UT3Libav.cmake`, `cmake/UT3Wx.cmake`, FetchContent), never by a script of ours.
  PhysX 3.4 is every build's physics; PhysX 2.7 and Direct3D 9 live in the `windows-ref` A/B arm only.
- Game content, binaries and build trees are never committed. Vendored libraries go in `Thirdparty/`. The one
  exception is `Content/`, the files every cooked game folder adds to the install (`Content/README.md`).

## Running

- Every game, commandlet or wine run goes through `../bin/capped` (`../bin/wine-run.sh` for Windows binaries,
  `../bin/native-run.sh` for Linux ones).
- On the real display (`:0`, a Wayland session) input goes through `tools/dev/uinject` (`UT3_INPUT=uinput`),
  never `xdotool`: its synthetic input does not arrive there and makes the desktop ask the user for permission.
- Every tree, the page and the hand-over folder carry one and the same `OnlineSubsystemPC.u` (our script package,
  compiled in `run/ut3-min-linux`): each compile has its own GUID, and a server refuses a client whose copy differs.
- No stray processes: `../bin/strays.sh` before a batch of runs and after an interrupted one. A leftover `UT3.exe`
  burns a core and skews the next test.
- Builds run in parallel (`-j 7`: the machine has 8 cores, 7 for this work). Drop to one job only to read a failure
  that cannot be understood otherwise.
- A script in `tools/dev` or `../bin` is not edited while a run started from it is still going: bash reads a script
  as it runs, and the run ends on whatever now stands at its old position.
- Three failed attempts at one step without a new diagnosis: stop and report.
- When a crash moves between runs, suspect memory misuse first: the engine's `FMallocDebug` (swap it in
  `GCreateMalloc`) finds the first bad free.
