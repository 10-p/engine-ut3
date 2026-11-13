# Building engine-ut3

Everything is built on Linux. Windows binaries are cross-compiled and run under wine.

## Once per machine

```
source ../env.sh          # puts the tools on PATH, points every tool's state into the work folder
```

- **Compiler**: Clang and LLD in their Visual C++-compatible mode (`clang-cl`, `lld-link`, `llvm-lib`), which produce
  binaries with the Microsoft C++ ABI. `../toolchains/llvm/bin` holds those names as links to the LLVM that ships
  with the Emscripten SDK in `/home/ion/WorkUnreal/emsdk`.
- **Microsoft CRT and Windows SDK** headers and import libraries: `../toolchains/xwin`, unpacked by
  [xwin](https://github.com/Jake-Shadle/xwin) (`xwin --accept-license --arch x86 --arch x86_64 splat --output ../toolchains/xwin`).
- CMake 3.24 or later and Ninja.

## Presets

| Preset | Target | Contents |
|---|---|---|
| `windows-min` | Windows i686 | No binary middleware: null renderer, no physics. ALAudio is built (it loads OpenAL at run time). |
| `windows-ref` | Windows i686 | The reference for A/B comparison: Direct3D 9 (`d3dx9_35`) and PhysX 2.7.2, both binary-only (`Thirdparty/DirectX9`, `Thirdparty/PhysX2`; each has a README). |

```
cmake --preset windows-min
cmake --build build-windows-min -j 7           # -> build-windows-min/Binaries/{UT3,ExampleGame}.exe
```

Options (`-DUT3_WITH_...=ON`): `D3D9`, `D3D10`, `PHYSX2`, `NVDXT`, `EDITOR_COMMANDLETS` (on by default).
`UT3_USE_PCH=OFF` builds without precompiled headers.

What the settings in `CMakeLists.txt` are for: 4-byte struct packing as a force-included `#pragma` (Clang's `/Zp4`
cannot be raised again by `#pragma pack(push,8)` around system headers); no sized deallocation (the engine replaces
`operator delete(void*)` only); `-fno-delete-null-pointer-checks` and `-fno-lifetime-dse` (the engine tests `this`
for null and reads what a destructor stored); Epic's 3 MB stack.

## Running

A run tree is our binaries plus links to the game. Two kinds:

```
tools/dev/mkrun.sh --retail ut3-retail build-windows-min          # the retail game as installed -> ../run/ut3-retail
tools/dev/mkrun.sh ut3-min build-windows-min                      # development: compiles its own scripts -> ../run/ut3-min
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

- A run tree holds links to the content files, so nothing is copied and what the engine saves (logs, compiled
  script, local shader caches) stays in the tree. `mkrun.sh` rebuilds the tree from nothing: compile the scripts
  again afterwards (`<Game>.com make`). `UT3.com`/`ExampleGame.com` are Epic's console launchers (they relay the
  exe's output); the engine's own log is `<Game>/Logs/Launch.log`.
- `wine-run.sh` is for commandlets and servers (a throw-away X server). A client with a window runs through
  `../bin/wine-client.sh <tree> <seconds> <out-dir> <exe> [args]`, which uses a private X server whose screen is a
  file (`../bin/xvfb-up.sh`) and saves a screenshot every few seconds.
- Audio: without OpenAL32.dll beside the exe (wine has none) the OpenAL device fails to start and the null audio
  device takes over; `-nullaudio` selects it outright, `-nosound` runs with no audio device at all.
- Every run goes through `../bin/capped <memory> <seconds> -- ...`.
- `../bin/strays.sh` lists game, wine and X server processes left behind (`-k` stops them): check before a batch
  of tests and after an interrupted one.
- `-forcelogflush` keeps the log complete up to a crash. `-noexceptionhandler` leaves a crash to the system.
- Copy the `.pdb` beside the exe to get function names in the engine's crash report.

## A/B against retail

```
tools/dev/mkrun.sh --retail-exe retail-exe                        # the retail install around its own UT3.exe
tools/dev/mkrun.sh --retail ut3-retail-ref build-windows-ref
AB_EXEC=pin.txt tools/dev/ab-retail.sh 1 60 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
AB_EXEC=pin.txt AB_SET="MaxMultisamples=1" tools/dev/ab-retail.sh 5 80 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
```

`ab-retail.sh <quality> <seconds> <url> [switches]` runs retail's exe and ours on the same command line under the
same wine, both set to one of the game's five quality buckets (`tools/dev/set-quality.py`; without it the game
picks the lowest under wine's software renderer), and compares the last frames (`tools/dev/imgdiff.py`: exit
status 1 above 0.1% of pixels). Graphics work is checked at bucket 1 and bucket 5. A pinned view comes from an exec
file with a `BugItGo x y z pitch yaw roll` line, run as a spectator on a map without bots.

- Test switches (`-ini:`), the position commands (`TELEPORT`, `WHEREAMI`) and how to run with and without bots:
  `docs/CHEAT-COMMANDS.md`.
- Retail's exe runs `-nohomedir`, so its inis and logs stay in its tree.
- With 4x multisampling retail's exe draws black under wine's software GL; bucket 5 is compared with
  `MaxMultisamples=1` until a run on a real GPU.
- Two runs at once need two wine prefixes: `UT3_WINEPREFIX=<folder in the work folder>` for the second one (each run
  ends by stopping its prefix's wine server).
- `tools/dev/ab-client.sh` is the older harness against Epic's prebuilt January 2008 ExampleGame (`mkrun.sh epic-ref
  epic`); that exe cannot load retail content.

## Census and inspection tools

| Tool | What it does |
|---|---|
| `tools/dev/map-census.sh <tree> [seconds]` | starts a bot match on every map of a retail-mode tree (null renderer) and tabulates start, errors and warnings |
| `tools/dev/script-vm-diff.sh [tree]` | runs the test commandlets of retail's `UnrealScriptTest.u` under retail's exe and ours and compares what they print |
| `tools/dev/mod-install.sh <tree> <folder>` | links a mod from `../ut3-mods` into the tree's user folder (`<tree>/User`); run the game with `-USERDIR=..\User` |
| `tools/dev/shadercache.py` | reads a shader cache package: shader types, saved source CRCs, and each shader class's parameter bindings named through the bytecode's constant table |
| `tools/dev/ucode.py`, `tools/dev/layout-diff.py` | bytecode and property layout of script packages, and their comparison with retail's |
| `tools/dev/upk.py` | package summary, name, import and export tables |
| `tools/dev/minidump.py <dump> <exe>` | exception, registers and a symbolized stack scan of the engine's crash dumps (`UTGame/Logs/*.dmp`) |
| `UT3.exe ... -shadercachereport` | logs why shaders of a cache were not used and which shader types it holds none of |

## Third-party sources

`Thirdparty/` is built from source: zlib, libpng, lzopro, libogg, libvorbis, nvTriStrip, and the OpenAL 1.1 headers.
`tools/dev/vendor-thirdparty.py` records where each came from. Binary-only and used by `windows-ref` alone:
`Thirdparty/DirectX9` (D3DX headers, import library made from a `.def`) and `Thirdparty/PhysX2` (headers and
libraries).
