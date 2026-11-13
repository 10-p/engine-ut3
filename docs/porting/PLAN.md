# engine-ut3: plan for Steps 4–8 (Windows MVP → retail game → Linux → drivers → WASM)

## Context

Steps 1–3 ended in a GO: Epic's main-line UE3 source of January 2008 (build 3717,
`epic-sources/ue3-2008-01-main-3717-utgame`) contains the whole UT3 game and reads retail packages. The goal is
UT3 (retail 2.1 + Titan Pack) on the web from portable source, with **published mods loading as-is** (recook only
what the web port itself needs). This plan turns that source into `engine-ut3`, laid out like
`/home/ion/WorkUnreal/engine-uc2`, in the order you gave: a Windows MVP with null drivers and an A/B reference,
then the retail game and mods running on Windows, then Linux, then real video/audio drivers, then a simple
Emscripten build. Everything stays inside `/home/ion/WorkUT3`.

Decisions already taken with you: Windows reference built with **Clang in MSVC-ABI mode** (links PhysX/Bink/D3DX
binaries); **32-bit first** (matches the 2008 code, retail bytecode and wasm32); **local git commits, no push**;
**physics replacement and the SpeedTree alternative come after Step 8**.

### What planning research established (drives the design)

| Finding | Consequence |
|---|---|
| The base already has a runtime-selected renderer interface (`Engine/Inc/RHIMethods.h`, 93 methods, X-macro; `DynamicRHI.cpp`) with a complete Null implementation (`-nullrhi`, automatic for commandlets). Audio has a `-nosound` path but no null device class. | "Null video" exists; add a small `NullAudioDevice` and UC2-style driver selection/fallback. |
| The Windows exe always links Editor + UnrealEd + wxWidgets, even in shipping. No define removes them. | Trimming = cut UnrealEd/wx/Collada; keep `Editor` as commandlets only (script compiler, cooker). |
| Epic's `CMakeLists.txt` is a stale 2007 draft (missing files, expects SDKs that exist nowhere). | Write CMake fresh on the UC2 pattern; use Epic's file only as a hint. |
| **The UT3 branch's bytecode differs from 2008 main by one typedef**: `VariableSizeType` is `BYTE`, not `WORD` (`Core/Inc/UnStack.h:23`). With that, all 13,653 retail, 1,343 mod and 14,616 map-embedded scripts decode with 0 failures; native function indices match. | The `Bad expr token` blocker is a one-line VM/compiler change (to be re-verified as the first Step-5 gate). |
| Two more branch differences visible in retail `.u`: the compiler's bool/byte **property grouping rule** (older, transient-aware) and **`TMap` has the older 20-byte layout**. Both exist in the 2007-03 tree. | Restore both from `ue3-2007-03-main-3127` so native class layouts equal retail. |
| Gap to retail 2.1 is larger than first measured: **104 native functions** (Core 5, Engine 24, UTGame 31, GameSpy 9, UWeb 35), 9 new *native* UTGame classes, `Engine.ScriptedTexture`, and `UWeb` is a native package. | More reconstruction in Step 5; donors exist for UWeb/TcpLink (2011) and ScriptedTexture (2009). |
| Native class layout comes from the loaded `.u` (`UStruct::Link`), and `CHECK_NATIVE_CLASS_SIZES` (`Launch/Src/LaunchEngineLoop.cpp:952`) compares it with C++ `sizeof/offsetof`. | That is the retail-vs-our-C++ check: load retail `.u`, demand zero mismatches. |
| The engine's GLES2 driver (`ES2Drv`, 2013) is a separate mobile path with ~48 fixed shaders; it cannot run UT3 materials. The 2013 desktop `OpenGLDrv` can: it turns D3D9 SM3 bytecode into GLSL (`OpenGLD3DBytecodeConverter.cpp`). | Full renderer = new GL driver from the 2013 `OpenGLDrv`, written against the GLES 3.0 / GL 3.3-core common subset. ES2 path kept as an optional low-end tier later. GL4ES not used (reference only). |
| No SDK anywhere for SpeedTree, GameSpy; no Linux PhysX; Bink engine glue only in the 2013 tree; FaceFX source in 2007 (1.61) and 2011 (1.74), retail uses 1.71. | Compile-switches off by default; Bink/FaceFX/PhysX are Windows-reference options. |
| UC2 template: one static lib per package, drivers added by CMake lists not `#ifdef`s, our packages beside Epic's, run-time driver choice by ini + switches with logged fallbacks, `capped` runs, wine smoke scripts, screenshot diff tools. | Mirror all of it. |

## Layout and conventions (mirrors engine-uc2)

```
/home/ion/WorkUT3/
  engine-ut3/                 git repo (local only)
    CMakeLists.txt  CMakePresets.json  cmake/
    Source/                   Epic's Development/Src imported once (text files, CRLF→LF), then edited in place;
                              our packages beside Epic's: NullAudio, SDL2Drv, UT3GLDrv, UT3Launch, ...
    Engine/                   Config, Shaders, Localization (from the drop's engine/)
    Thirdparty/               vendored libs with source (zlib, ogg/vorbis, libPNG, lzo) and, in clearly marked
                              subfolders, binary-only SDKs for the Windows reference (PhysX 2.7, Bink, D3DX import libs)
    tools/  tools/dev/        build/run/census/A-B scripts (each header says what it does and how to run it)
    docs/                     SOURCE-LAYOUT.md, porting/{PLAN,LOG,BLOCKERS}.md, porting/analysis/*.md
    README.md BUILD.md CLAUDE.md AGENTS.md
  toolchains/                 LLVM (clang-cl, lld-link, llvm-rc, llvm-lib, llvm-dlltool), xwin-splatted MSVC CRT + Windows SDK
  env.sh  bin/                points every tool's state into WorkUT3; capped runner; wine runner (from tools/wine-run.sh)
  run/                        run trees (hard links/symlinks to ut3-assets, never edited originals)
```

- Import script modelled on `engine-uc2/tools/dev/import-epic-sources.py`; one import commit, then one commit per
  coherent step (Conventional Commits). Docs change with the code they describe. Epic's comments stay untouched.
- Presets: `windows-ref` (i686-pc-windows-msvc, D3D9 + WinDrv + OpenAL + PhysX2 [+ Bink, FaceFX when wired]),
  `windows-min` (same toolchain, **no** binary middleware: Null RHI, Null audio, no PhysX), later `native` (i686
  Linux), `wasm`. CMake options `UT3_WITH_{D3D9,D3D10,PHYSX2,FACEFX,BINK,SPEEDTREE,GAMESPY,EDITOR_COMMANDLETS,GL}`
  map onto the existing `UnBuild.h` switches. Two game targets from one tree: `UT3` and `ExampleGame`
  (ExampleGame's uncooked content in the drop matches this engine exactly: it is the renderer/physics smoke game).
- Emscripten: reuse `/home/ion/WorkUnreal/emsdk` read-only with `EM_CACHE` redirected into `WorkUT3/.cache`.
- Every run goes through a memory-capped runner; three failed attempts at one step without a new diagnosis = stop
  and report (UC2 rule).

## Step 4 — Windows MVP: null drivers, trimmed tree, A/B reference

1. **Workspace + toolchain.** `env.sh`, `toolchains/` (LLVM release; `xwin` to fetch the MSVC CRT/Windows SDK —
   this is the Microsoft-licence download you approved), `cmake/toolchain-clang-msvc.cmake`. Import the source,
   write the docs skeleton.
2. **CMake from scratch**, one static library per package, monolithic exe, flags for 2005-era MSVC C++
   (`-fms-compatibility`, delayed template parsing, 4-byte packing as the vcproj had). Source lists generated from
   the tree, not from Epic's stale list.
3. **Trim.** Not built: UnrealEd, wxWidgets, Collada import, TTS, speech, script debugger, Panorama/Live, console
   tools, D3D10 (kept in tree, option off). `Editor` builds as commandlets only: remove its four wx uses
   (`Editor.h`→`XWindow.h`, `UnGeom`, `UnEdModes`, `UnEdFact`, `UnScrCom`) and the UnrealEd includes
   (`UMakeCommandlet.cpp`, `UnEngine.cpp` `FDebugToolExec`, `RemoteControl`). Launch registers packages by what was
   built (`if(TARGET X)` → `UT3_WITH_X`), replacing the `_WINDOWS`-means-editor assumption
   (`LaunchEngineLoop.cpp:2612-2655`).
4. **Null drivers.** Null RHI as is; add `NullAudio.NullAudioDevice`; add UC2-style selection
   (`-nullrhi`/`-nosound`, ini `Client`/`AudioDeviceClass`) and a logged `ReplaceMissingDrivers` fallback so Windows
   inis work in a build without D3D/OpenAL.
5. **`windows-min`** first: compiles and links with zero third-party binaries. Then **`windows-ref`**: add D3D9Drv
   (d3dx9_35 import lib generated from the retail redist DLL, headers from the 2007 drop), WinDrv, ALAudio, lzo,
   PhysX 2.7 (2.7.2 headers from the 2007 drop + the 2.7.x DLLs shipped in the 2008 `Binaries`; double-buffering
   made switchable because `Nxd` is absent; SDK/DLL version match to be confirmed).
6. **A/B harness v1** (ported from UC2's `imgdiff.py` / `pinned-compare.py` / wine smoke scripts): same content,
   our exe vs Epic's prebuilt Jan-2008 exe → log diff and pinned-view screenshot diff.

**Exit gates (all under wine, headless):**
- `windows-min`: `UT3.exe make` compiles the tree's own scripts against retail content with 0 errors (the earlier
  probe, now with our binary); `ExampleGame.exe server <map> -nullrhi -nosound` ticks; log matches the prebuilt exe
  apart from timestamps.
- `windows-ref`: `ExampleGame.exe` renders the drop's ExampleGame map through D3D9 (DXVK or wined3d); screenshots
  match the prebuilt `ExampleGame.exe` within threshold; a PhysX scene simulates.

## Step 5 — Start the game: retail 2.1 scripts, maps, single player, mods (Windows)

Output: a Windows build you can drop next to your retail install and play.

| # | Milestone | Gate |
|---|---|---|
| 5a | **Offline bytecode census tool**: extend `tools/upk.py` with UStruct/UFunction/UState layouts and a disassembler parameterised by size width; lockstep diff against our own compile. | 0 decode failures on every retail `.u`, the `.u` files inside `patch1…5.exe`, all 21 mod script packages and all map-embedded script, with 1-byte sizes. |
| 5b | **VM + compiler parity**: `VariableSizeType`→`BYTE` (+ `EmitSize` cap), transient-aware property grouping, both taken from the 2007-03 tree (`Editor/Src/UnScrCom.cpp`). | `WarfarePlus.u` loads in-engine; our compile of unchanged classes is byte-identical to retail where the source is identical. |
| 5c | **Merged script tree**: script source 1.5 (BOM stripped) + `cpptext`/`structcpptext` carried over from the 2008 `.uc` per class/struct; hand-written `cpptext` for the 9 new native classes, UWeb, ScriptedTexture; report of identifiers that no longer resolve. | Property-chain census (name, type, dim, flags, order) of every class/struct in our compiled `.u` equals retail. |
| 5d | **C++ to 2.1 layouts**: legacy 20-byte `TMap`/`TDynamicMap` from the 2007-03 `UnTemplate.h`; regenerate native headers with `make -full -auto`; fix C++ (back out or isolate main-only members; stub then implement the 104 natives; UWeb/TcpLink from the 2011 tree, ScriptedTexture from 2009). | Links; `CHECK_NATIVE_CLASS_SIZES=1` with **retail** `.u` loaded reports zero mismatches (extended to every property offset); no native has a NULL binding. |
| 5e | **Retail loading model as default**: seek-free cooked loading, `SeekFreePCPaths`, user-dir `Published/Unpublished` overlay, without `SHIPPING_PC_GAME`; decide same-name package resolution (GUID). | Retail `.u` + `Startup` packages load unmodified to `UEngine initialized`. |
| 5f | **Script VM differential**: retail `UnrealScriptTest.u` under retail `UT3.exe` vs ours. | Logs equal. |
| 5g | **Map census**: dedicated server, every retail map (49 + Titan Pack) for N seconds with bots, null renderer. | No crash; warning/"Accessed None" counts compared with a retail dedicated server on the same map. |
| 5h | **Rendering with retail content**: adopt the retail `.usf` files (66 of 89 already equal) and match their parameters in C++ so the retail `RefShaderCache` is used as-is; front end, HUD, a DM match, the single-player campaign flow. Bink glue back-ported from the 2013 tree for the Windows reference (movies otherwise skipped by the existing fallback player). FaceFX from source if it aligns, else off. | Pinned screenshots vs retail `UT3.exe` under wine; shader cache reports no outdated shaders for retail materials. |
| 5i | **Mod census** in the README order (WarfarePlus, Excessive, Radiant, Suraj, Spartan pack, Domination, Jailbreak). | Each loads and runs; behaviours spot-checked against retail. |

**Step 5.1 — sidesteps, used only where needed:** (a) a load-time **mod recooker**: mods are handed to the game and
processed before loading (shader compilation for unseen materials is the first user; format conversions later);
originals are never modified; (b) **SpeedTree** stays compiled out (trees absent on 15 corpus maps and a few
retail ones) until the post-Step-8 alternative.

## Step 6 — Linux build process

- Same CMake, preset `native` (i686; `gcc-15-multilib`, i386 SDL2/OpenAL dev packages are installed). Clang is the
  primary front end on every target so one set of diagnostics applies; a GCC build is kept compiling as a check.
- Finish Epic's Unix layer (`UnUnix.cpp` 21 stubs, `FFileManagerUnix.cpp` + case-insensitive lookup + the
  Published overlay, `UnThreadingUnix`, `UnAsyncLoadingUnix`, BSD sockets); decide TCHAR width per Epic's Unix
  design after auditing string serialisation.
- Layout equality with Windows: `GCC_BITFIELD_MAGIC`, 4-byte packing, `CHECK_NATIVE_CLASS_SIZES` with retail `.u`.
- Windows-only packages (D3D9Drv, WinDrv, PhysX2, Bink) stay in the Windows presets and stay functional.

**Gate:** native `UT3 make`, the 5g map census and 5i mod census pass on Linux with null drivers; logs match the
Windows runs.

## Step 7 — Bring the drivers (Linux playable)

- **Window/input:** `SDL2Drv` (new package; Epic's SDL 1.2 `SDLDrv` kept as reference).
- **Audio:** the base `ALAudio` on OpenAL Soft (EFX optional), Ogg Vorbis as today.
- **Renderer `UT3GLDrv`:** resource/state/draw code from the 2013 `OpenGLDrv` cut down to the 2008 method list,
  written against GLES 3.0 ∩ GL 3.3 core, context via SDL2. It consumes the **same D3D9 SM3 bytecode and register
  bindings** the D3D9 path uses (no new shader platform, retail cache reused), translating to GLSL at shader
  creation with an on-disk cache. Converter work: GLSL ES 3.00 output, remove Windows-only bits, add opcodes the
  retail cache actually uses (decided by an **opcode census of all ~28k cached shaders** done first), and handle
  D3D↔GL conventions (clip-space Z, Y flip, half-pixel, `vFace`) in the translator since the bytecode was not
  compiled for GL.
- **Shaders not in any cache** (mod materials): compiled to bytecode by the Windows reference under wine in the
  mod-recook step; an in-process HLSL compiler (candidate: vkd3d-shader) is evaluated here because the browser
  will need one for load-time mod support.
- **A/B:** the GL driver also builds into `windows-ref` (`-opengl`), so D3D9 vs GL is compared in one process on
  one machine; the Windows reference stays the truth until parity, as you described.

**Gate:** Linux build plays an on-foot DM match with bots, menus and HUD; pinned screenshots GL vs D3D9 within
threshold on the retail maps; audio capture compared. (Vehicles, ragdolls, cloth and SpeedTree are inert.)

## Step 8 — WASM

- Preset `wasm` (Emscripten 5.0.7): pthreads, WebGL2, OffscreenCanvas on the engine thread, explicit maximum
  memory, exceptions and Asyncify used as UC2 does. The 2013 tree's `#if FLASH` sites are the checklist for
  single-thread/sandbox differences; add the wasm32 alignment case in `UStruct::Link`.
- **Assets:** nothing preloaded except inis. A JS-backed WasmFS (UC2's `vendor/glue` shims) fetches each package
  on first open from a static server and keeps bytes outside the wasm heap under an LRU budget; a generated
  manifest provides the directory tree.
- **Deliverable:** a minimal `web/` folder (one HTML page, loader, a small static server script with the required
  headers) — no frontend integration.

**Gate:** in headless Chromium on the real GPU and in your browser: boots to the front end, starts a DM map with
bots, stays within the memory cap.

## After Step 8 (outline only)

Physics on open PhysX 3.4/4.1 with UE 4.0's `PhysicsEngine/` as the worked example, A/B against the Windows
reference; SpeedTree alternative; movies for the web; the optional ES2 "simple rendering" tier; 64-bit and MinGW
presets; frontend integration.

## Risks I expect to hit

- Clang compiling 2005-era MSVC C++ and old SDK headers (PhysX 2.7, D3DX): volume of small fixes; PhysX header/DLL
  version match unconfirmed.
- Branch differences that are invisible in `.u` files (native `Serialize` code, replication); they surface in the
  map census and A/B.
- Backing main-only members out of Engine classes may cascade into renderer code.
- 104 natives, 9 native classes and UWeb have no UT3-branch source: behaviour is reconstruction, checked against
  retail.
- Shader parity with retail and bytecode→GLSL coverage; in-browser compilation of unseen mod materials.
- Memory and load time in the browser with 7 GB of packages.

## Verification summary

Each step ends in a runnable gate (tables above). Tools to reuse: `tools/upk.py`, `tools/mod_survey.py`,
`tools/mod_api_use.py`, `tools/uc_native_diff.py`, `tools/uc_natives.py`, `tools/wine-run.sh`,
`run/probe-jan2008` (the working recipe for running Epic's exe against retail content), and from engine-uc2:
`tools/dev/{imgdiff.py,pinned-compare.py,m12-wine.sh,m12-wine-smoke.sh,map-census.sh,layout-check.py}` and
`bin/{capped,mkruntree.sh,smoke-runtree.sh}` as patterns to port. Reference binaries for A/B: retail `UT3.exe`
and Epic's prebuilt Jan-2008 `UTGame.exe`/`ExampleGame.exe`, all under wine (Proton/DXVK available).

## First actions on approval

Create `env.sh`/`toolchains/`, fetch LLVM + the Windows SDK, create and import `engine-ut3`, write CMake until
`windows-min` links, then run the Step 4 gates. I will report at each step's gate.
