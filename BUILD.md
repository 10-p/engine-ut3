# Building engine-ut3

Everything is built on Linux. Windows binaries are cross-compiled and run under wine; the Linux build runs as it is.

## Once per machine

```
source ../env.sh          # puts the tools on PATH, points every tool's state into the work folder
```

- **Compiler**: Clang and LLD in their Visual C++-compatible mode (`clang-cl`, `lld-link`, `llvm-lib`), which produce
  binaries with the Microsoft C++ ABI. `../toolchains/llvm/bin` holds those names as links to the LLVM that ships
  with the Emscripten SDK in `/home/ion/WorkUnreal/emsdk`.
- **Microsoft CRT and Windows SDK** headers and import libraries: `../toolchains/xwin`, unpacked by
  [xwin](https://github.com/Jake-Shadle/xwin) (`xwin --accept-license --arch x86 --arch x86_64 splat --output ../toolchains/xwin`).
- **Linux build**: the same Clang, 32-bit (`-m32`): the multilib C and C++ runtime (`libc6-dev-i386`,
  `lib32stdc++`) and the i386 SDL2 and OpenAL development packages; `native64` takes the x86-64 ones.
- CMake 3.26 or later and Ninja; and for the libraries a build makes for itself (below): git, make, patch, pkg-config
  and a POSIX shell (FFmpeg's and wxWidgets' own configure scripts), and for the Linux editor apt and dpkg-deb.

## Presets

| Preset | Target | Contents |
|---|---|---|
| `native` | Linux x86 | The game: window and input on SDL 2 (`SDL2Drv`), the OpenGL renderer (`UT3GLDrv`), physics on PhysX 3.4 from source (`Source/NxCompat`), vkd3d's HLSL compiler (`Thirdparty/vkd3d`) for materials no shader cache holds, movies on FFmpeg's decoders, sound on the system's OpenAL Soft (ALAudio). |
| `native-ed` | Linux x86 | `native` with UnrealEd: the editor, `UT3 editor [map]`, on wxWidgets 3.1.5 for GTK 3 (see "The editor"). |
| `wasm` | WebAssembly | The engine for a page (`build-wasm/web`) and for Node (`UT3.js`), at `-O2` with Emscripten's checks: what a page loads with `?debug=1`. |
| `wasm-debug` | WebAssembly | `wasm` at `-O0` with full debug information: the last resort for a fault the others hide. |
| `wasm-perf` | WebAssembly | `wasm` as it ships: `-O3`, no runtime checks. |
| `wasm-ed` | WebAssembly | The page build with UnrealEd, on the WebAssembly port of wxWidgets 3.1.5 (see "The editor"). Nothing of it is in the Windows or the Linux build. |
| `windows` | Windows x86 | The game and the editor in one `UT3.exe`: SDL 2 (built from source, linked in) and the OpenGL renderer by default, PhysX 3.4, movies on FFmpeg, `OpenAL32.dll` beside it OpenAL Soft's. Direct3D 9 (`d3dx9_35`, `Thirdparty/DirectX9`) and the Windows client are in it too: the editor (UnrealEd on wxWidgets 2.8.9, `Thirdparty/wxWidgets`) draws its views with them, `-d3d9` draws the game with Direct3D 9, `-windrv` runs the legacy stack the comparisons with retail's own `UT3.exe` use. |
| `windows-ref` | Windows x86 | The A/B arm: `windows` on PhysX 2.7, binary-only (`Thirdparty/PhysX2`, README there), in place of PhysX 3.4: the fallback and the check of the physics. |
| `native64` | Linux x86-64 | `native` as a 64-bit program (`cmake/toolchain-clang-linux64.cmake`). It reads the same packages: bytecode keeps 4-byte object slots (an object's index in the object table, `SERIAL_POINTER_INDEX`) and a 32-bit build's value sizes, and the script compiler writes exactly what the 32-bit one writes. |
| `windows64` | Windows x86-64 | `windows` as a 64-bit program: SDL 2, the OpenGL renderer, PhysX 3.4; without Direct3D 9, whose `d3dx9_35` is 32-bit only here, and so without the editor. |


```
cmake --preset native && cmake --build --preset native        # -> build-native/Binaries/UT3
cmake --workflow --preset windows                             # the same in one command -> build-windows/Binaries/UT3.exe
```

**What a build makes for itself.** Every library a preset needs is built by CMake from its source, in the build tree,
the first time it is needed; nothing is installed outside the tree. The archives are kept in `.downloads`
(`UT3_DOWNLOAD_DIR`), shared by the trees.
- FFmpeg 8.0.1 and dav1d 1.5.1 (`cmake/UT3Libav.cmake`), for the movies, every preset; FFmpeg by its own configure.
  `UT3_LIBAV_DIR` names libraries built elsewhere instead.
- wxWidgets 3.1.5 for the editor presets off Windows (`cmake/UT3Wx.cmake`, `cmake/deps/wx`): at the tree's first
  configure, about ten minutes, and again at the configure after a change to what it is built from (the patches in
  `Thirdparty/wxWidgets3`, `cmake/deps/wx`; the tree reconfigures by itself then). `UT3_WX_CONFIG` names a toolkit built elsewhere, `UT3_WX_SOURCE_DIR` a source tree
  to build from instead of fetching one, `UT3_GTK3_SYSROOT` GTK 3's 32-bit files unpacked before.
- Windows: SDL 2.32.10 from source, and OpenAL Soft 1.25.2's own Windows release (`cmake/UT3OpenALWindows.cmake`).
  `FETCHCONTENT_SOURCE_DIR_SDL2` and `FETCHCONTENT_SOURCE_DIR_OPENALWINDOWS` name local copies.
- The web: OpenAL Soft with a Web Audio backend (github.com/10-p/openal-soft-web), Emscripten's SDL 2.

Options (`-DUT3_WITH_...=ON`): `D3D9`, `D3D10`, `PHYSX2`, `PHYSX3`, `VKD3D`, `NVDXT`, `SDL2`, `GL`, `EDITOR_COMMANDLETS` (on by default).
`UT3_USE_PCH=OFF` builds without precompiled headers.

What the settings in `CMakeLists.txt` are for: 4-byte struct packing as a force-included `#pragma` (Clang's `/Zp4`
cannot be raised again by `#pragma pack(push,8)` around system headers); no sized deallocation (the engine replaces
`operator delete(void*)` only); `-fno-delete-null-pointer-checks` and `-fno-lifetime-dse` (the engine tests `this`
for null and reads what a destructor stored); Epic's 3 MB stack.

The Linux build keeps what the Windows one has wherever data depends on it: 32-bit, a 16-bit `TCHAR`
(`char16_t`, with the engine's own string functions in `Core/Inc/UnTChar16.h`: the C library's `wchar_t` is 32-bit
there), Microsoft's meaning of `%s` and `%S` in the engine's printf, and the native class layouts the script gives
(checked at every start). `-fms-extensions` and `-fdelayed-template-parsing` let Clang take the same 2005-era
templates.

**The page.** After the web builds, `tools/web/page-assemble.sh auto` assembles the page with the front end (its
game files are a cooked game folder: "Cooking the game folder"), and `tools/web/page-serve.sh` serves it over HTTPS
on every interface (port 8095): the way to try a build in a browser on another machine.

**What the page's asset tree is.** `tools/web/page-assemble.sh stage` makes `<work>/web-assets/ut3` a tree of links
to the cooked game folder (`<work>/ut3-assets`, `UT3_ASSETS`), with this repository's Engine and Content folders, the
inis and the page's extras as copies. In the cooked folder the packages the install has as LZO chunks (maps, script and startup packages,
characters: 455 files) are stored with Zstandard at level 19, 2,987 MB where there were 3,993. The package once
loaded is the same byte for byte; the summary names compression 16 (`COMPRESS_ZSTD`), which every build of the
engine reads (`appUncompressMemory`, the decoder in `Thirdparty/zstd`). Level 22 gives the same sizes and the same
decoding speed for more time spent compressing.

**Textures arrive while the game runs.** A cooked package carries its textures up to 64x64 and reads the larger
levels from the package each texture came from, some fifty packages a map, of which those levels are about a fifth.
The page's game folder also holds them as one file per texture (`UTGame/SplitMips`, `tools/cooksplitmips.py`): in a
page, a texture the folder has a file for reads its levels from that file at their recorded offsets less the file's
first (`FindSplitMipFile`, `Texture2D.cpp`), any other from its package; other platforms read the packages. In a
page a level starts without them: when the streaming manager first wants a larger level of a texture the engine
asks the page for its file (`appBackgroundFileState`, Core; the page's answer is the front end's `bgfile` module,
vendored in `vendor/glue`; a texture being made only asks whether the page has the file at all), the page fetches
the files in the background, two at a time, what was just drawn first, and the streaming manager reads a texture's
larger levels only once its file is on the device (`UnContentStreaming.cpp`). A level read then
takes its bytes out of the stored file, not the whole file into memory. The reads and their decompression run on the
async IO system's own thread, as natively: the page serves that thread on channels of its own (the front end's
`fsreader` module, vendored in `vendor/glue`, says it does), so the engine's thread only starts a change and finishes
it. The log says every five seconds that had any how many changes started and how many textures waited for their
file ("Texture streaming: ..."). A character family is loaded once every file its
packages read is on the device (the packages of the objects they import that are not in memory, and a mod family's
class package, included); until then those files are fetched in the background. A family that is not here when a match makes its first characters gives its
players the default character for that match (the game would hold the match behind "Precaching..." for them); a
local player's own family is waited for, body and arms, and the character menu's model waits for its family, both
without a frame waiting for a download. A mod's family class (`ModFamilies`) joins the families once it is loaded with
its family's packages, never all at the first lookup as on a desktop.
`-nobackgroundfiles` gives the earlier way,
which is also what a browser that keeps no files for the site gets: every package is fetched when its first
texture is made, behind the loading screen, and the IO system has no thread: each request is read and decompressed
on the thread that makes it, as in a page whose front end serves no second reader. The front end's dependency manifest (`generate-deps`, run by
`page-assemble.sh`) leaves those packages out (the target's `bulk` rule says `"prefetch": false`);
`targets/ut3/precache.json` lists what every start reads. Boot and a first match on DM-Deck with an empty cache
fetch 1,096 MB in 225 files of the tree as it is served for tests (uncompressed), and the level waits for none of
the texture packages among them: served from the machine itself the level is up 9.8 s after Start, against 16.7 s
with every package fetched first, and the textures are all in some fifteen seconds later at 55 to 60 frames a
second.

**What a page starts with.** The game's highest quality level, as on Linux and Windows (every machine is taken for
the best: `-CompatScale=N` picks another), motion blur off, with one sample per pixel: the front end's Antialiasing switch is off by default and sets
`[SystemSettings] MaxMultisamples` through `-ini:`, which holds on a first start too (the level's values are
written, then the command line's are put back). The player's name is `UTGame.ini [DefaultPlayer] Name`, and the game
keeps it ("Running"). Game pads are on (`[SDL2Drv.SDL2Client] UseJoystick`), the first one player one's with the
keyboard and mouse (`PadsStartAtPlayerTwo` gives the pads players two to four), headphone audio is off
(`[ALAudio.ALAudioDevice] UseHRTF`). A run with
SimpleGL takes the world detail of the lowest level and one sample per pixel whatever its level; its settings are
saved as they were asked.

**The pointer in a page.** The menus take the page's own pointer, as the UE1 and UE2 games' menus do there: the
browser shows its arrow, the menus follow it and draw no cursor of their own, and nothing is locked. Play locks it
(relative movement; SDL asks the page for the pointer lock, which the browser gives at the next click or key): a
level other than the front end's, the canvas focused, and no scene on top that shows a cursor. The scoreboard and
the console keep it locked; Esc's menu, its message boxes and the map vote free it. With `-UFRONTLOG` each change is
logged as `[webmouse] relative=<0|1> (<why>)`. Native builds keep retail's cursor, which the game draws.

**The picture in a page.** The frame is the canvas in device pixels, followed at once as the canvas changes size, up
to 32:9 (a wider canvas shows a 32:9 frame with black at the sides). Play fills a canvas of any shape, a phone held
upright included. While a menu is shown (the front end, or in a level a scene on top that shows a cursor: Esc's menu,
its message boxes, the map vote, the menu at the end of a match) a canvas narrower than 5:4 shows a 5:4 frame as wide
as the canvas, in the middle, with black above and below: the menus are laid out for 5:4 and wider and are cut off in
a narrower picture. A menu that opens or closes changes the shape with one resize at the start of `FViewport::Draw`
(`GWebViewportBeforeDraw`, `FSDL2Viewport::WebBeforeDraw`), and the scenes are laid out again for the new size before
anything is drawn, so no frame shows a menu in play's shape or play in the menus'. With `-UFRONTLOG` each change is
logged as `[webshape] menu=<0|1> frame=<W>x<H> canvas=<W>x<H>, <n> scene(s) laid out for it (<ms> ms)`. Native builds
draw at the window's size whatever is shown. The Video page's Screen Resolution lists the one size there is, the
frame's (`FOpenGLDynamicRHI::GetAvailableResolutions`; SDL's one display mode in a page is the screen in CSS pixels),
so Apply finds no change of resolution.

**Multiplayer in a page.** The page's network driver is `WebRTCDrv` (the page build only: its `ue_net_*` imports
are the front end's, `vendor/glue/net-shim.js`); the engine takes it whatever `[Engine.Engine] NetworkDevice` says.
A listen game registers with the front end's broker as `ut3-<room>_<server name slug>-srv` (the server name is
`UTGame.ini [Engine.GameReplicationInfo] ServerName`, `UT3 Server` when empty); a guest's invite starts the engine
on `<room>_<serverSlug>?connect`. The game's Join LAN Game list shows the room's games that host a LAN session.
The driver logs under `Log` (the game's ini suppresses `DevNet`): `[WebRTC] ...` for its connections and its
listen status, `[WebRTC-LAN] ...` for the LAN search. The front end's `packages/e2e/ut3-wasm-net.spec.js` joins one
page to another's game.

**Measuring the page.** Before any measurement that depends on the graphics card: `nvidia-smi
--query-gpu=memory.used --format=csv` (350 MB in use is this machine at rest; with 1.7 GB of its 2 GB in use,
everything measured was the card running out). The test browser has no display, and with a canvas of several
million pixels it is the browser that limits the frames (the engine's thread idles): for a large picture use
`UT3_BOOT_BROWSER=headed-gl` with `UT3_BOOT_DPR=2`, a real window whose canvas has twice the window's pixels each
way. `tools/web/page-boot.sh` (variables in `page-boot.cjs`) boots the assembled page in
Chromium, runs steps and keeps the log. For performance: the engine logs its frame rate every N seconds with
`-ini:Engine:[Engine.GameEngine]:FpsLogSeconds=5` or the console command `FPSLOG 5`; the step `profile <seconds>
<name>` records the browser's sampling profile of every thread, which `tools/web/profile-summary.py` reads (by
function; `-f WebFrame 30` the frames longer than 30 ms only; `-g <pattern>`); for memory, `tools/web/page-memory.sh <file>`
beside a run samples each browser process (the step `memdump <name>` has the browser's own accounting, which the
page's process does not give while its workers wait); `UT3_BOOT_INJECT=<script>` runs a
script on the engine's thread (the front end's `packages/e2e/tools/gl-census-inject.js` counts WebGL calls);
`UT3_BOOT_BROWSER=headed-gl` uses a window on the display with ANGLE's OpenGL backend, which has what the
headless Vulkan one lacks (`KHR_parallel_shader_compile`, ASTC, ETC2); `UT3_BOOT_ENGINE=<folder>` runs another
build tree's engine in the same page. `tools/web/page-bench.sh name=<web folder>...` compares builds on a held
view and a bot match with the display's pacing off; a repeatable load is a demo: `tools/dev/demo-record.sh <map>
<name>` records one (the page carries those in `<work>/bench-demos`), and the console command `demoplay
<name>?timedemo` plays it as fast as frames come and logs "Demo ... ended: N frames in S seconds". A line "Engine
built <time>" in a page's log, where the engine has started, says which engine a browser really ran.

## Cooking the game folder

Every build runs from one game folder, cooked from an installed UT3 patched to 2.1 (Steam, the DVD, the Black edition;
with or without the Titan Pack) by `tools/cook.py`, on any system with Python 3.8 or newer:

```
python3 tools/cook.py --check --in <UT3 folder>       # the tools and the install, nothing written
python3 tools/cook.py --in <UT3 folder> --out <game folder>
tools\cook.cmd                                         # Windows: asks for both folders
```

It needs Zstandard for Python (Python 3.14 and newer have it, else `pip install zstandard`) and, for the movies,
ffmpeg and ffprobe with Bink decoding and the libvpx-vp9 and libopus encoders; `--check` says what is missing and how
to get it. The packages stored as LZO chunks are stored again with Zstandard (level 19; the package once loaded is
the same byte for byte), the Bink movies become VP9 and Opus in WebM, every other file is copied (`--link`: hard
links), and the repository's `Engine/` folders and `Content/` (`Content/README.md`) are added. The work runs
`--jobs` at a time (default: the processors less one), each job on one processor, the longest first: with seven
jobs about 35 minutes (the campaign's intro alone is half an hour of encoding) and 6.7 GB. A re-cook redoes only what changed; an interrupted one goes on where it stopped.
`--skip movies` or `--skip packages` leaves a step out. `COOK.txt` in the game folder says what it was cooked from
and with what, `MANIFEST.sha256` lists every file.

## Running

A run tree is our binaries plus links to the game. Two kinds:

```
tools/dev/mkrun.sh --retail ut3-retail build-windows              # the retail game as installed -> ../run/ut3-retail
tools/dev/mkrun.sh ut3-min build-windows                          # development: compiles its own scripts -> ../run/ut3-min
tools/dev/mkrun.sh --retail ut3-ed build-windows                  # the editor on retail's packages (wxRC, wxRes, EditorRes from Content/)
```

- **Retail mode** takes retail's script packages, inis and cooked content as they are. A game folder with cooked
  script packages (`CookedPC/Core.u`) loads seek-free without a switch, as the shipped game does. The one package
  of ours in it is `OnlineSubsystemPC.u`, copied from a development tree whose scripts are compiled.
- **Development mode** holds retail's content without its script packages and compiles the tree's scripts into
  `UTGame/Script` (`UT3.com make`).

```
R=$UT3_WORK/run/ut3-retail
../bin/capped 4G 150 -- ../bin/wine-run.sh $R 120 $R/client.out UT3.exe "DM-Deck?NumPlay=6?QuickStart=1" -nullrhi -nosound -unattended
../bin/capped 4G 150 -- ../bin/wine-run.sh $R 120 $R/server.out UT3.com server DM-Deck -unattended
R=$UT3_WORK/run/ut3-min
../bin/capped 6G 900 -- ../bin/wine-run.sh $R 840 $R/make.log UT3.com make -unattended -nopause
```

The Linux build runs the same trees without wine (`mkrun.sh` takes the build folder's kind from its binaries):

```
tools/dev/mkrun.sh --retail ut3-retail-linux build-native
R=$UT3_WORK/run/ut3-retail-linux
../bin/capped 4G 100 -- ../bin/native-run.sh $R 60 $R/client.out UT3 "DM-Deck?NumPlay=6?QuickStart=1" -nullrhi -nosound -unattended
../bin/capped 4G 100 -- ../bin/native-run.sh $R 60 $R/server.out UT3 server DM-Deck -unattended
```

`native-run.sh` runs without a display: SDL's dummy video driver, which goes with `-nullrhi`. `UT3_DISPLAY=:0`
gives the run a screen, and then the OpenGL renderer draws (`:0` is the machine's GPU, `:97` the private X server
with Mesa's software renderer). The game ends cleanly on the time limit's signal.

```
UT3_DISPLAY=:0 ../bin/capped 6G 100 -- ../bin/native-run.sh $R 60 $R/gl.out UT3 "DM-Deck?NumPlay=6?QuickStart=1" -windowed -unattended
AB_EXEC=pin.txt tools/dev/gl-frames.sh :0 5 8 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt    # frames, compared with ab-frames.sh's
```

Renderer switches: `-glcheck` reports OpenGL errors and verifies what textures read back, `-gltrace=N` logs the
render targets and draw calls of the first N frames (each draw's two shaders, primitive count and textures, each render
target left read at one pixel); the console command `GLTRACE <frames> [<x> <y>]` does the same from the next frame on
at that pixel, in a page too. `-onethread` runs without the rendering thread, `-nomsaa`
draws without multisampling whatever `MaxMultisamples` says, `-noglcache` runs without the program cache.
`-glframesahead=N` sets how many frames a page lets the graphics card have unfinished before it starts another
(1; 0 hands frames over as fast as they are made). `-glwaitforshaders` makes a draw wait for a shader pair that is not ready (the default where the driver cannot say
whether one is, and always in a picture drawn once, a player's portrait: otherwise the draw is left out until it is), `-gltranscode=astc|etc2` encodes S3TC textures again
as on a graphics card that reads none, `-glstreamout` lets textures stream out where they would only stream in (a
page, a transcoding card), `-gles` runs the desktop build in an OpenGL ES 3 context (what a page has), and
`-glwithout=<part of a name>[+<part>]` makes extensions count as absent (`-gles -glwithout=norm16`).
The renderer is chosen as in the sibling engines: `-UT3GLRENDERER` (`UT3GLDrv`, the default: every material's own
shaders translated to GLSL), `-SIMPLEGLRENDERER` (`SimpleGLDrv`, a driver of its own built on the first, for weak graphics
hardware: an OpenGL ES session in which meshes are drawn with Epic's hand-built mobile shaders,
`Engine/Shaders/Mobile`, and particles, the HUD and the frame's last copy with programs written for it; no
translated shader runs there, a card without S3TC gets its DXT textures encoded again as UT3GL encodes them, and
`-SIMPLEGLTRANSLATED` gives it UT3GL's session, where translated shaders draw what the mobile ones do not cover) and
`-NULLRENDERER` (Epic's `-nullrhi`); a choice made by a switch is kept for the next start
(`[Engine.Engine] ufrontUserRenderDevice`), except in an `-unattended` run. `-simplelog` logs what each material
became for the simple renderer (its look class and the rules that fired) and `-simplecensus`, every 120 frames, its
draws, what it left out and the material counters that must stay at zero (`docs/porting/analysis/gles-fallback.md`).
`-NOOCCLUSIONQUERIES` asks the GPU no occlusion query for the run (the
`TOGGLEOCCLUSION` command switches the same while it runs): every primitive in the view is drawn and the occluders'
depth pass is left out; Safari 27 can hang in a query's end (`docs/porting/LOG.md`, "Safari's endQuery deadlock").

The simple renderer's feature level is `[SimpleGLDrv.SimpleGLDynamicRHI] GLESVersion` in the engine ini, 3 when
absent, or `-SIMPLEGLES2` / `-SIMPLEGLES3` for one run. GLES3 takes an OpenGL ES 3.0 context and its features:
occlusion queries, frames held for the card in a page, texture levels encoded on other threads. GLES2 takes OpenGL
ES 2.0 and what it has by extension, occlusion queries by `GL_EXT_occlusion_query_boolean` among them; a driver
without OpenGL ES 3.0 gets GLES2. A page is WebGL 2 at both levels (GLES2 is a clamp there, without queries); a
browser without WebGL 2 has neither renderer. The log says which level a run got (`SimpleGL renderer: the GLES3
level in WebGL 2; occlusion queries OpenGL ES 3.0's`).

**Client and renderer.** Every desktop build that has them uses the SDL 2 client and the OpenGL renderer. In the
Windows reference build the older ones stay for comparison:

| Switch | Client | Renderer |
|---|---|---|
| (none) | SDL 2 (`SDL2Drv`) | OpenGL (`UT3GLDrv`) |
| `-d3d9` | SDL 2 | Direct3D 9, on the SDL window |
| `-windrv` | the Windows client (`WinDrv`) | Direct3D 9: the legacy stack, the reference of `ab-frames.sh` |

**The program cache** (`<game>/GLCache`). `ProgramPairs.bin` lists the shader pairs that have been drawn, by the
hashes of their Direct3D bytecode; it works with any driver, grows as the game is played and is the file to ship.
`ProgramBinaries.bin` holds the driver's linked programs and is thrown away when the driver changes. Pairs on the
list are linked while a level loads; the log's last lines say how many programs a run compiled, loaded and linked
ahead of use, and the longest stall at a first draw. In a page, past one batch of links between two frames, the
browser's GPU thread finishes each batch before the next is sent (the line counts those waits): the page keeps
drawing while a level loads. Where the driver cannot say whether a program is ready (no
`KHR_parallel_shader_compile`), a level's first frame finishes every program it draws with; two keys of
`[ufront.OpenGL]` in the engine ini, read when the renderer starts, can spread that over frames
(`-ini:Engine:[ufront.OpenGL]:NewProgramsPerFrame=8` for one run). `NewProgramsPerFrame` (default 10000: no limit) is
the most programs a frame takes that its draws have not used before, the rest of those draws left out until a later
frame (with `-UFRONTLOG`: `OpenGL: draws with programs new to them were held back over <n> frames (<ms>)`);
`FinishAheadMsPerFrame` (default 0: none) is the milliseconds at the start of each frame that finish programs linked
ahead, oldest first. At the defaults the first frame after a load is long and draws the level whole; at low values (8
and 4) the frames stay short and what is not finished yet is missing for a few of them. A pair that is not on the
list holds the frame of its first draw up, and the log names it (`OpenGL: shader pair <vertex> <pixel> was compiled
at its first draw (<ms>)`). `ShippedPairs.bin` beside it is the list as the game came with it, read too: a page's
visitor keeps their own `ProgramPairs.bin`, and a newer build's longer list reaches them through the other file.
`tools/dev/pairs-census.sh <map>...` grows the list that ships from play (a bot match per map and quality bucket with
a scripted player who fires every weapon); `tools/dev/glpairs.py add <list> <log>...` adds the pairs that logs name,
a browser's console log among them. The pairs of one stretch of play are also summed up in one line (`OpenGL: shader
pairs compiled at their first draw: <vs> <ps>; ...`, up to 24 pairs): the front end's UT3 target reports that line
home as telemetry (`gpu` / `shader-pairs`, the list as the event's data), and `glpairs.py add` takes a text export of
those events as it takes a log. In the relay's Log Analytics table the rows are those with category `gpu` and id
`shader-pairs`; their data column, saved as text, is the export.

**The simple renderer's programs** (one per set of features, not per shader pair). Where the driver compiles in
parallel, a draw whose program is not ready is left out until a frame's start finds it complete, as with UT3GL's
pairs, and the programs a pixel shader was drawn with are asked for as the shader is created, while its level or
package loads. Two lists name them, by the hash of the shader's bytecode: `Source/SimpleGLDrv/Src/SimplePrograms.inl`,
the list the game comes with (`tools/dev/simpleprograms.py <log>...` writes it from `-simplelog` logs, which name each
shader and program a run drew with), and `GLCache/SimplePrograms.bin`, what this player met that it lacks. Where the
driver cannot say whether a program is ready, a program is finished at its first draw and none is asked for ahead.
With `-UFRONTLOG` the log says how many programs were asked for ahead since the last frame and, for each program, when
it was ready and what it cost the frames.

**The window** (SDL 2 client). Fullscreen (Alt+Enter, the settings menu, `Fullscreen=True`) is borderless: the
window over its display at the display's resolution and the game at that size; the saved resolution stays the
window's. `[SDL2Drv.SDL2Client] BorderlessFullscreen=False` in the engine's ini, or `-exclusivefullscreen`, gives
exclusive fullscreen instead: a display mode of the game's own (`-borderless` overrides the ini the other way).
The window can be sized by its frame. `-inputtrace` logs every window, key and mouse event with its time.

- A run tree holds links to the content files, so nothing is copied and what the engine saves (logs, compiled
  script, local shader caches) stays in the tree. `mkrun.sh` rebuilds the tree from nothing: compile the scripts
  again afterwards (`UT3.com make`). `UT3.com` is Epic's console launcher (it relays the exe's output); the
  engine's own log is `UTGame/Logs/Launch.log`.
- `wine-run.sh` is for commandlets and servers (a throw-away X server). A client with a window runs through
  `../bin/wine-client.sh <tree> <seconds> <out-dir> <exe> [args]`, which uses a private X server whose screen is a
  file (`../bin/xvfb-up.sh`) and saves a screenshot every few seconds.
- Audio: without OpenAL32.dll beside the exe (wine has none) the OpenAL device fails to start and the null audio
  device takes over; `-nullaudio` selects it outright, `-nosound` runs with no audio device at all. On Linux the
  device is OpenAL Soft; runs under `../bin/capped` get its null backend unless `ALSOFT_DRIVERS` is set. What a
  build plays is recorded with `tools/dev/audio-capture.sh` (below).
- Every run goes through `../bin/capped <memory> <seconds> -- ...`.
- `../bin/strays.sh` lists game, wine and X server processes left behind (`-k` stops them): check before a batch
  of tests and after an interrupted one.
- `-forcelogflush` keeps the log complete up to a crash. `-noexceptionhandler` leaves a crash to the system.
- A crash, a failed assertion or an engine error gives a full report in every build (Linux: on the terminal and in
  the log, names through `addr2line`; Windows: the log's "History", names from the `.pdb` beside the exe; web:
  the console). On Linux a report that cannot finish (a crash in a damaged heap) is replaced after a minute by
  a short one: the signal, the place and the stack as module offsets, for `addr2line -f -C -i -e`. To see one on
  purpose: a file in `Binaries` holding `debug gpf` (or `debug assert`, `debug crash`), run with `-exec=<file>`.
- The field of view follows the window's aspect (AutoFOV, `Engine/Inc/AutoFov.h`):
  `-ini:Engine:[ufront.AutoFOV]:AutoFOV=0` gives the stock one, for a comparison with retail's frame on a wide
  window. A mod whose player controller widens its own field of view is named in `[ufront.AutoFOV]
  OwnFovControllers`, comma-separated `Package.Class` names (foxMod:
  `foxMod.foxPlayerController,foxMod_CBP.foxMTPlayerController`; its campaign lobby's
  `foxMissionPlayerController` keeps the stock field of view, so AutoFOV widens that one); views of those
  controllers and their subclasses are left as the mod draws them. With `-UFRONTLOG` the `[AutoFOV]` line of such a
  view says so. `OwnFovRefresh` names the function, without parameters, that such a controller works its field of
  view out with (foxMod: `UpdateSplitscreenTweaks`); a tick after the window changes size the engine calls it on
  each of them, and with `-UFRONTLOG` says `[AutoFOV] window WxH from frame N: <function> on K player controller(s)
  at frame M`. A first-person weapon, drawn at a field of view of its own, is widened by the same factor as the
  world, so its beams and muzzle effects stay on it and it looks as at 4:3 (above 1.7:1 UT3's script moves and
  tilts it for a wide screen, as retail does); with `-UFRONTLOG` its line is `[AutoFOV] weapon viewport=WxH
  base=B drawFov=D`, engine-uc2's. As in engine-u2 there is no `WeaponScale`: a gun widened less than the world
  would leave its effects behind.
- The player plays under the name the game starts with: `UTGame.ini [DefaultPlayer] Name`, or the `Name` option of
  the command line's URL. The local online subsystem (`OnlineSubsystemPC`, in GameSpy's place) gives that name as
  the player's nick, as retail's menus start a game under the login's nick, so the profile's settings keep it
  (they rename the player to the nick). The profile is `UTGame/SaveData/Player1.ue3profile` whatever the name.
- A profile's defaults are its class's script (`DefaultSettings`), with the values `[ufront.ProfileDefaults]` of the
  game ini names on top (`Engine/Inc/ProfileDefaults.h`): a key per setting, as the class's mappings and the menus'
  markup name it, and its value (an id-mapped switch takes its value's id, 0 No and 1 Yes). `BaseGame.ini` sets
  `MouseSmoothing=0`, so a new profile plays without the game's mouse smoothing, which a profile applies at login over
  `[Engine.PlayerInput] bEnableMouseSmoothing`; `-ini:Game:[ufront.ProfileDefaults]:MouseSmoothing=1` gives retail's
  Yes. They count wherever a profile takes its defaults (a new, unreadable or other-version profile, a setting a saved
  profile lacks, the menus' reset to defaults); what a saved profile holds stays. The first profile to take them logs
  `ufront: profile defaults of <class> from [ufront.ProfileDefaults]: ...`, a key its class has no default for
  marked ignored.
- A map list's preview (`<Images:Package.Group.Object>`, `UUIDataStore_Images`) is read from
  `<Package>-Screenshot.Group.Object` when the package search path finds `<Package>-Screenshot` in a folder named
  QuickScreenshots: a custom map whose record names a picture inside the map then shows it without loading the map.
  The web's game folder has such packages in `UTGame/CookedPC/QuickScreenshots`, made by the frontend's
  `packages/glue/bin/generate-quickshots.cjs`; a folder without them reads every preview where its record says.
- Copy the `.pdb` beside the exe to get function names in the engine's crash report.

**On a network.**

- **What comes in is checked.** A length, count or index in a packet, a LAN answer or a package is compared with what
  holds it before memory is taken or written. A server closes the connection that sent a bad one; a client drops it. A
  package whose tables do not fit its file is refused with the normal load error.
  A number that is none, or past 2^63, comes in as 0, and a script's array grows to 64 MB at most, anywhere.
- **Joining.** A server takes JOIN after a login it accepted, one login and one file request per channel, four split
  players per connection, and voice from players in the game only.
- **New connections.** A server on UDP takes 60 new connections per address and minute, then ignores that address until
  the minute is over: `[IpDrv.TcpNetDriver] MaxConnPerIPPerMinute` (0 or no key is 60, a negative value no limit). The
  page's driver does not count: its guests come through the front end's broker, without an address.
- **A server's script** (`appIsServerScript`) starts no programs and no commandlets and chooses no folders: a
  `FileWriter` writes a plain file name of the type's own extension in the type's own folder, a class's settings go to a
  plain ini name, a map is travelled to by name, `StartDedicatedServer` is refused, the profile stays where the game
  started with it, and the settings that name folders (`appIsFolderSetting`) are neither saved nor cleared. This holds
  while the level comes from a remote server (`GIsNetClient`), and from the first package opened that a server sent (a
  `.uxx` or `.tmp` file, or anything in the download cache, by any path) until the game exits, since what such a package
  made can act after the player has left. Installed packages, community maps and mods among them, do not count.
  Dedicated servers and other local games are not limited.
- **Always.** The `set` command changes none of the settings that name folders: those are edited in the ini. Only `http`
  and `https` addresses are opened in a browser. A line break in a section's or a setting's name is written as `_`; one
  in a value is written as `\n`, and read back.
- **Unreal Console and the editor's live link.** The debug channel (UDP 13500), the remote console (13650), the editor's
  object propagator (UDP 9989) and the statistics channel (UDP 13000) open only with `-remoteconsole` (or
  `-debugconsoleport=N`): the first three run the commands of anyone who reaches them.

## The editor

`windows-ref`'s `UT3.exe` has UnrealEd in it: `UT3.exe editor` starts it, `UT3.exe editor DM-Deck.ut3` with a map
(the map's name must be the first word after `editor`). On a cooked game folder, as retail installs it, the editor
reads the cooked packages by itself, as `-seekfreeloading` asks (`-noseekfreeloading` refuses). Its views are child
windows of the Windows client drawn by Direct3D 9: on Windows the editor takes those whatever the game uses.

```
cmake --preset windows-ref && cmake --build build-windows-ref -j 7
tools/dev/mkrun.sh --retail ut3-ed build-windows-ref
tools/dev/ui-walk.sh ut3-ed ../.cache/ed/walk tools/dev/walks/editor-map.walk editor DM-Deck.ut3 -seekfreeloading
```

- The walk loads a map and drags in the perspective and the top view; its header says what the tree's
  `UTEditorUserSettings.ini` must hold on the private X server (no window manager there: the frame at 0,0, the
  browser window aside, no tip of the day).
### On Linux

`native-ed` builds UnrealEd into `UT3` for Linux. Its toolkit, wxWidgets 3.1.5 on GTK 3 (32-bit, static, without
RTTI, with `Thirdparty/wxWidgets3/char16-text.patch`), is built by the tree's first configure (`cmake/deps/wx`), on
GTK 3's 32-bit development files, which apt downloads and the build unpacks into the tree (nothing is installed).

```
cmake --workflow --preset native-ed           # the first configure builds the toolkit: about ten minutes more
tools/dev/mkrun.sh --retail ut3-ed-linux build-native-ed
UT3_DISPLAY=:0 ../bin/capped 6G 3600 -- ../bin/native-run.sh $PWD/../run/ut3-ed-linux 3600 /dev/stdout UT3 editor DM-Deck.ut3 -seekfreeloading -nohomedir
tools/dev/ui-walk.sh ut3-ed-linux ../.cache/ed-linux/map <walk> editor DM-Deck.ut3 -seekfreeloading -nohomedir
```

- Needs at run time the system's 32-bit GTK 3 and SDL 2 libraries. The windows are X11 windows: on a Wayland
  desktop the editor goes through its X server (the launcher sets `GDK_BACKEND` and `SDL_VIDEODRIVER`).
- The walk for it is `tools/dev/walks/editor-map.walk` with the places of this layout (the frame is not at 0,0
  without a window manager: the perspective view is around 550,820, the top view around 550,350).
- How the pieces fit (the toolkit's version, 16-bit text, the main loop, viewports as child windows) is in
  `docs/porting/analysis/editor.md`.

### In a browser

`wasm-ed` is the editor for a page. Its toolkit is the WebAssembly port of wxWidgets 3.1.5 (ahilss/wxWidgets-wasm at
the commit the patches are made for), built by the tree's first configure (`cmake/deps/wx`) with
`Thirdparty/wxWidgets3`'s patches: what the port lacks for a program on a worker (`wasm-port.patch`), drawing that
does not wait on the page (`wasm-async-drawing.patch`), title bars (`wasm-title-bars.patch`), and the order windows lie
in, their sizing, their bars and painting in long tasks (`wasm-windows.patch`):

```
cmake --workflow --preset wasm-ed             # -> build-wasm-ed/web/SDLLaunch.{js,wasm}
```

The game's page ships it beside the game's binary: `tools/web/page-assemble.sh` passes `build-wasm-ed/web` to the
front end's build (`SDLLaunch-editor.*`); the cooked game folder has Epic's layouts and pictures under `Binaries`. The launcher's "launch the editor" link (`?editor=1`) starts it; its toolbar's Play
saves the map in `UTGame/CookedPC/CustomMaps`, which the page keeps, and opens the game in a tab of its own on it:

```
UT3_BOOT_QUERY='?editor=1' UT3_BOOT_OPTS='-log' UT3_BOOT_READY='OpenGL program cache:' UT3_BOOT_VIEWPORT=1600x900 \
  UT3_BOOT_STEPS='shot ui' tools/web/page-boot.sh
```

The front end's `packages/e2e/ut3-wasm-editor.spec.js` makes a map, plays it from Play, reloads the play tab and
finds the map in a new tab's map list.

What works and what is open is in `docs/porting/analysis/editor.md`, "The web".
After a change to UnrealEd's sources,
`native-ed` and `windows-ref` are rebuilt and walked as well: the web editor must never cost those two anything.

### Both

- UnrealEd's and UTEditor's generated headers (`UnrealEdClasses.h`, `UTEditorClasses.h`) come from retail's
  scripts like every other package's. A build without UnrealEd leaves those two script packages out; any build
  makes their headers with `UT3 make -full -auto -editorpackages -unattended -nopause` in a development tree.
- Cascade, the particle editor, is the March 2007 drop's (retail's particle model): `tools/dev/walks/editor-cascade.walk`
  opens a retail particle system in it. COLLADA import and export are FCollada 1.14's (`Thirdparty/FCollada`):
  `tools/dev/walks/editor-collada.walk` imports a cube. Not in it: FaceFX Studio, source control.

## A folder to hand over

```
tools/dev/mkdist.sh                               # -> ../dist/UT3-engine-ut3 (9 GB, a full copy)
```

Our `UT3.exe` (the reference build) with its DLLs, the Linux binary beside it, and the retail game's content,
self-contained: copy it to a Windows machine and start `Binaries\UT3.exe`, or run `Binaries/UT3` on Linux. It
carries the OpenGL renderer's shader pair list the rendering census grew. Its `README.txt` (from `tools/dev/dist-readme.txt`) says what works
and which switches help when checking. The game writes only inside that folder (`docs/CHEAT-COMMANDS.md`).

## Release archives

A release's archives go over an installed game folder and hold only what the port adds to it. They are made by the
front end's release packer, vendored as `vendor/release/package.py` (written by the front end's
`packages/build/bin/vendor-release.mjs`, never edited here), from `release/release.json`: per desktop platform the
program in `Binaries/` (`OpenAL32.dll` beside it on Windows), `Engine/Config`, `Engine/Shaders` and
`Engine/Localization`, our `OnlineSubsystemPC.u`, and the shader pair list as `UTGame/GLCache/ShippedPairs.bin`
(`release/game-files.txt`). The 32-bit archives carry the editor: on Linux `native-ed`'s program as `Binaries/UT3Ed`
(`release/editor-linux.txt`), on Windows `UT3.exe` itself (`release/editor-windows.txt`); both with Epic's layouts and
pictures from `Content/Binaries` and the scripts that start the editor and play a saved map (`tools/dev/dist-*`). Each
archive's `README.txt` is the packer's notes for its platform. The work folder's `bin/package-release.sh ut3 <version>`
packs them from this checkout's `build-native`, `build-native-ed`, `build-native64`, `build-windows` and
`build-windows64`, and `android` the APK of Gradle's `assembleRelease`.

## A/B against retail

```
UT3_RETAIL_INSTALL=<the game as installed> tools/dev/mkrun.sh --retail-exe retail-exe   # retail's own UT3.exe on its own LZO packages
tools/dev/mkrun.sh --retail ut3-retail-ref build-windows-ref
# start each tree once (the first start writes UTEngine.ini), then:
AB_EXEC=pin.txt tools/dev/ab-frames.sh 1 5 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
AB_EXEC=pin.txt tools/dev/ab-frames.sh 5 5 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
```

- **`ab-frames.sh <quality> <game seconds> <url> [switches]`** is the frame-for-frame comparison. Both exes run
  Epic's benchmark mode (`-benchmark -dumpmovie -seconds=N`): a fixed time step, every frame saved from the back
  buffer, so frame K is the same moment on both sides. One frame per second is kept and compared
  (`tools/dev/imgdiff.py`). `UT3_DISPLAY=:0` runs both on the real display and GPU; `AB_SET="Key=Value ..."`
  overrides single settings. With multisampling retail's exe draws black under wine's software renderer: compare
  bucket 5 with `AB_SET="MaxMultisamples=1"` there, or with multisampling on the GPU.
- Both sides are set to one of the game's five quality buckets (`tools/dev/set-quality.py`; left alone the game
  picks the lowest under wine's software renderer). Graphics work is checked at bucket 1 and bucket 5.
- A pinned view comes from an exec file: `ToggleHUD`, then `BugItGo x y z pitch yaw roll`, run as a spectator on a
  map without bots (`WHEREAMI` on our build gives a position inside a map).
- `AB_OURS=sdl-gl` and `AB_OURS=sdl-d3d9` run our side with the exe's default (SDL 2, OpenGL) or with `-d3d9`
  instead of the legacy stack; the frames go to folders of their own and are compared with retail's and with the
  legacy stack's.
- **`ui-walk.sh <tree> <out-dir> <steps-file>`** plays a scripted walk through the menus (keys, clicks, text,
  named screenshots) on one exe; the same walk on both gives the screens to compare. A Linux tree is walked like
  a Windows one. `UT3_DISPLAY=:0 UT3_INPUT=uinput` walks on the real desktop, under its window manager: the keys
  and the mouse come from a virtual keyboard and mouse (`tools/dev/uinject`, through `/dev/uinput`; a Wayland
  session takes nothing from `xdotool`), only while the game's window has the keyboard, and the pictures from
  the desktop's screenshot tool. Walks are in `tools/dev/walks`. Retail needs its product key once per tree: `walks/retail-key.walk` types it from the work
  folder's private file (`../.ut3-cdkey`, never in the repository, a log or a screenshot); our build asks for none.
- **`audio-capture.sh <tree> <seconds> <out.wav> [url] [switches]`** records what a build plays (OpenAL Soft's
  wave writer as the device; retail's exe and our Windows build get OpenAL Soft's DLL for the run), and
  **`audio-compare.py a.wav b.wav`** compares two recordings: loudness curve, octave bands, waveform. With
  `AUDIO_WALK=<walk>` the capture plays a walk with the sound on. `tools/dev/altrace/run.sh` records the same way
  through an `OpenAL32.dll` that logs the EFX calls the game makes (reverb, filters, sends, source gains).
- `ab-retail.sh` is the older comparison from screenshots of the X screen (needs `Pause` in the exec file).
- Retail's exe runs `-nohomedir`, so its inis and logs stay in its tree; it needs the install's original
  `steam_api.dll` and the native `d3dx9_35.dll` beside it (`mkrun.sh --retail-exe` arranges both).
- Test switches (`-ini:`), the position commands (`TELEPORT`, `WHEREAMI`) and how to run with and without bots:
  `docs/CHEAT-COMMANDS.md`.
- Two runs at once need two wine prefixes: `UT3_WINEPREFIX=<folder in the work folder>` for the second one (each run
  ends by stopping its prefix's wine server).

## Census and inspection tools

| Tool | What it does |
|---|---|
| `tools/dev/map-census.sh <tree> [seconds] [pattern]` | starts a bot match on every map of a retail-mode tree (null renderer; a Linux tree runs natively) and tabulates start, errors and warnings. `CENSUS_RENDER=1` draws the maps with the tree's renderer on a display, counts OpenGL errors and grows the tree's program pair list |
| `tools/dev/world-ab.sh <mutator> <prefix> [map]` | a test mutator of `Source/UT3NativesTest` in a game on retail's exe and ours with a fixed time step, its log lines compared number by number (`SlowFieldTest SF`) |
| `tools/dev/facefx-test.sh [tree]` | plays a line of FaceFX on retail's exe and ours with a fixed time step (the mutator `UT3NativesTest.FaceFXTest`) and compares the face bones frame by frame |
| `tools/dev/script-vm-diff.sh [tree]` | runs the test commandlets of retail's `UnrealScriptTest.u` under retail's exe and ours and compares what they print |
| `tools/dev/mods-install-all.sh <tree>` | installs the whole mod corpus into a tree as each readme says, into the game's own folder (retail's exe with `-nohomedir`, ours as it is) |
| `tools/dev/mod-play.sh <tree> [seconds] [pattern]` | every mod map (and the game-mode and mutator mods on stock maps) as a server with eight bots and the mutator `UT3NativesTest.PlayCensus` logging kills, objectives and scores; `tools/dev/mod-play-diff.py` sets retail's and ours side by side |
| `tools/dev/shader-pass.sh [tree] [seconds]` | the shipped shader cache: every map and mod of the corpus played as a game on the Windows build (`MODPLAY_AS=game` of `mod-play.sh`), whose D3DX compiles what no cache has; writes `<work>/web-shaders/ShippedShaderCache-PC-D3D-SM3.upk` and the list of materials (`docs/porting/analysis/hlsl-compiler.md`, "The cache that ships") |
| `tools/dev/mod-install.sh <tree> <folder>` | links a mod from `../ut3-mods` into the tree's user folder (`<tree>/User`); run the game with `-USERDIR=..\User` |
| `tools/dev/gl-frames.sh <display> <quality> <seconds> <url>` | frames of the OpenGL renderer from the engine's frame dump, compared with the Direct3D frames `ab-frames.sh` made for the same view |
| `tools/dev/glslcheck/run.sh <display> core\|es [-link] -- <cache.upk>...` | translates every Direct3D shader of shader caches to GLSL with the renderer's translator and compiles (and links) each with the display's OpenGL driver |
| `tools/dev/sm3census.py <cache.upk>...` | census of the Direct3D 9 bytecode in shader caches: opcodes, registers, semantics, samplers, modifiers (what a translator to GLSL must cover) |
| `tools/dev/shadercache.py` | reads a shader cache package: shader types, saved source CRCs, and each shader class's parameter bindings named through the bytecode's constant table |
| `tools/dev/ucode.py`, `tools/dev/layout-diff.py` | bytecode and property layout of script packages, and their comparison with retail's |
| `tools/dev/upk.py` | package summary, name, import and export tables |
| `tools/dev/uprops.py <package> [Class] [name]` | the properties of objects in retail's packages (materials, expressions, textures) |
| `tools/dev/mobilematch.py materials\|shaders\|glsl ...` | matches retail's materials and cached shader types to Epic's hand-built mobile shaders (`Engine/Shaders/Mobile`), and writes the GLSL of the hand-built default shader for a set of features; `tools/dev/glslcheck/compile.sh <display> <folder>` compiles such pairs (`docs/porting/analysis/gles-fallback.md`) |
| `tools/dev/simplerules.py census\|show ...` | the simple renderer's material rules (`UnSimpleMaterial.cpp`) on cooked packages: the rules that fire per material, the counters that must stay at zero, the look classes and the mesh programs' features |
| `tools/dev/physcall/run.sh [case...]` | single PhysX 2 calls on the retail game's 2.7.3 DLLs (under wine: the reference), on the 2.7.3 library for Linux and on the layer over PhysX 3.4 (`Source/NxCompat`), the same program on all, compared case by case (`compare.py`: 1 % of each column's range, or the library's own spread). `UT3_BUILD=build-wasm` runs the page's build of the layer under node. The SDK is not in the repository; the script's header says where it is unpacked |
| `tools/dev/phystest/run.sh px\|ref\|refn\|pxn <script> [map]` | a script of timed commands in a game on the PhysX 3.4 build (`px`) or the Windows reference under wine (`ref`; `refn`/`pxn` start a tenth of a unit away), with a record of every body and wheel each frame (`-benchmarkfps=30 -fixedseed`: a run repeats to the byte). `PHYSTEST_CLIENT=1` for scripts that put the player in a seat (`drive-<vehicle>.txt`, `ragdoll.txt`); `verdict.py`, `compare.py`, `compare-bodies.py` line the two records up. `census.sh` takes the physics census of every map on both builds (`census-detail.txt` for one map in detail) |
| `tools/dev/certify-physics.py [-keep] [calls] [courses] [ragdoll] [world]` | the single calls, the vehicles driven by the player, a ragdoll, and deaths, debris and the levels' props, against stated tolerances and the recorded exceptions (`tools/dev/physics-recorded.txt`), with one verdict (`docs/porting/analysis/physx-layer.md`, "The certificate") |
| `tools/dev/minidump.py <dump> <exe>` | exception, registers and a symbolized stack scan of the engine's crash dumps (`UTGame/Logs/*.dmp`) |
| `UT3.exe ... -shadercachereport` | logs why shaders of a cache were not used and which shader types it holds none of |

## Movies

The movie player (`Source/LibavMovie`, CMake switch `UT3_WITH_LIBAV`) decodes with FFmpeg's libraries and dav1d,
which every build makes for its target (`cmake/UT3Libav.cmake`): dav1d by a CMake description of ours
(`cmake/deps/dav1d`, its meson lists without assembly), FFmpeg by its own configure, decoders only (Bink, Theora,
VP8, VP9, AV1 through dav1d, Vorbis, Opus, FLAC, PCM; Bink, Ogg, Matroska and WebM, WAV), LGPL (no `--enable-gpl`,
nothing non-free; dav1d is BSD). The page plays the movies as VP9 and Opus in WebM, which the cook makes from
retail's Bink files (see "Cooking the game folder"); the native builds play either. FFmpeg's x86 assembly files are left
out (they need nasm), its x86 inline assembly is kept on Linux and Android; on ARM (Android) FFmpeg keeps its
assembly (NEON, chosen at run time) except in the emulator's `-PnoAdvSimd` build. dav1d is its C code everywhere.

A page's engine returns no frame to the browser while a map loads, so the page plays the loading movies itself: the
page build links the front end's `pagemovie` module (`vendor/glue/pagemovie-shim.js`, `ue_pagemovie_abi.h`), and the
movie player hands it the movie `UEngine::PlayLoadMapMovie` picks (`GameThreadPlayPageMovie`) and its stop. The page
shows it over the game, silent. `[ufront.OpenGL] DrawUnderLoadingMovie` says whether the game draws on behind it, the
level's first frames, and the programs they finish, hidden: `Auto` (the default) where the driver cannot say whether
a program is ready, `True` everywhere, `False` never (as natively). The script's overlays for the movie (the loading
screen's game type, map name and hint) are drawn by the player as over a movie of its own, placed at the movie's
aspect (`ue_pagemovie_size`, which the page reads from the movie), once, offscreen in a target the size of their box,
on black and on white, their shaders finished first; the two read-backs give each pixel's alpha, and the page lays
the picture over its movie (`ue_pagemovie_overlay`) until it stops. The player names the loading movies to the page
when the engine has started, and the page fetches them in the background; a load whose movie the page does not have
yet goes on without one. `-nomovie` plays and fetches none.

## Experimental post-processing

`UT3_WITH_POSTFX` (ON by default) builds the port's soft bloom, motion blur strength and samples and tone mappers
(`docs/porting/analysis/postfx.md`: what they are, every `[PostFX]` setting, the `postfx` console command and the
one-line `HQBLOOM`, `MOTIONBLUR` and `TONEMAP` commands). OFF
builds retail's post-processing only; at run time `[PostFX] Enabled=False` does the same.

## The UT3 demo

The demo of October 2007 runs with the engine's own script beside the demo's maps, content, menus, inis and text
(`docs/porting/analysis/demo.md`): `tools/dev/mkrun.sh --demo <name> build-native` makes the tree, from the demo
folder (`UT3_DEMO_ASSETS`) and the script a development tree compiles (`UT3_DEMO_SCRIPT`, default
`<work>/run/ut3-min-linux/UTGame/Script`). The content the demo keeps inside its own cooked
`UTGame.u` is taken from it as a content donor (`[ContentDonors]` in the engine ini; `Core/Inc/UT3ContentDonors.h`),
which a game without that line never uses.

## HDR display output

`UT3_WITH_HDR` (ON by default, needs `UT3_WITH_POSTFX`) builds HDR output, which is off until `[HDR] Enabled` is
set: a floating point back buffer, tone mappers that draw to the display's peak, and an encode pass for HDR10,
scRGB and a page's extended sRGB (`docs/porting/analysis/hdr.md`: the settings, the `HDR` console command, what
each platform needs). `UT3_WITH_VULKAN_PRESENT` (ON; Linux and Windows) builds the presenter that shows the frame
through a Vulkan swap chain, the only HDR window surface there: OFF for a platform without Vulkan. Nothing of
Vulkan is linked; its library is loaded only when HDR output is on.

## Android

`Android/` is a Gradle project (after engine-uc2's) whose native build is the root `CMakeLists.txt` with the NDK:
`./gradlew --offline assembleRelease -Pabis=x86_64` in `Android/`, with `GRADLE_USER_HOME` and `ANDROID_USER_HOME`
inside the work folder (`Android/README.md`). It makes one APK for `x86_64`, `armeabi-v7a` and `arm64-v8a`, or the
ABIs `-Pabis` names; `-PnoAdvSimd` builds `arm64-v8a` for the emulator's ARM translation. The game folder stays on
the device. `tools/dev/android-emu.sh` runs it on the emulator with the demo's folder (`docs/porting/analysis/android.md`:
what Android needed, the emulator's gaps, the checks).

## Third-party sources

`Thirdparty/` is built from source: zlib, libpng, lzopro, libogg, libvorbis, nvTriStrip, Zstandard's decoder, and
the OpenAL 1.1 headers. `tools/dev/vendor-thirdparty.py` records where each came from (`tools/dev/vendor-zstd.sh`
for Zstandard 1.5.7, `tools/dev/vendor-texencoders.sh` for the two texture encoders). Khronos' Vulkan headers
(`Thirdparty/Vulkan-Headers`, `tools/dev/vendor-vulkan-headers.sh`) are headers only, for the HDR presenter. FCollada 1.14 with its libxml2,
for the editor builds, is the March 2007 drop's `External/FCollada-1.14` without its tests and samples, with the
changes `docs/porting/LOG.md` lists ("COLLADA import and export"). The FaceFX SDK 1.74 (`Thirdparty/FaceFX`, every
preset) and SpeedTreeRT 4.1 (`Thirdparty/SpeedTree`) are proprietary sources; each folder's README says where it
came from. Binary-only and used by the `windows-ref` A/B arm alone: `Thirdparty/DirectX9` (D3DX headers, import
library made from a `.def`) and `Thirdparty/PhysX2` (headers and libraries). FFmpeg, dav1d, wxWidgets 3.1.5 and the
Windows builds' SDL 2 are not vendored: CMake fetches and builds them (see "Presets").
