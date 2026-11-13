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
cmake --build build-windows-min -j 12          # -> build-windows-min/Binaries/{UT3,ExampleGame}.exe
```

Options (`-DUT3_WITH_...=ON`): `D3D9`, `D3D10`, `PHYSX2`, `NVDXT`, `EDITOR_COMMANDLETS` (on by default).
`UT3_USE_PCH=OFF` builds without precompiled headers.

What the settings in `CMakeLists.txt` are for: 4-byte struct packing as a force-included `#pragma` (Clang's `/Zp4`
cannot be raised again by `#pragma pack(push,8)` around system headers); no sized deallocation (the engine replaces
`operator delete(void*)` only); `-fno-delete-null-pointer-checks` and `-fno-lifetime-dse` (the engine tests `this`
for null and reads what a destructor stored); Epic's 3 MB stack.

## Running

```
tools/dev/mkrun.sh ut3-min build-windows-min                      # -> ../run/ut3-min
R=$UT3_WORK/run/ut3-min
../bin/capped 6G 900 -- ../bin/wine-run.sh $R 840 $R/make.log UT3.com make -unattended -nopause
../bin/capped 6G 120 -- ../bin/wine-run.sh $R 75 $R/server.log ExampleGame.com server ExampleEntry -unattended -nopause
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
- `-forcelogflush` keeps the log complete up to a crash. `-noexceptionhandler` leaves a crash to the system.
- Copy the `.pdb` beside the exe to get function names in the engine's crash report.

## A/B against Epic's binaries

```
tools/dev/mkrun.sh epic-ref epic                                  # Epic's prebuilt exes, Epic's Engine/ and source
tools/dev/mkrun.sh ut3-ref build-windows-ref
# compile the scripts in both trees (ExampleGame.com make), then:
tools/dev/ab-client.sh ut3-ref ExampleGame 45 ExampleEntry        # -> ../.cache/ab/ut3-ref-ExampleGame-ExampleEntry/
```

`ab-client.sh` runs the same command line on both executables, then prints the difference between the two engine
logs and between the last frames (`tools/dev/imgdiff.py`: mean difference, share of pixels that differ; exit
status 1 above 0.1%). `AB_SKIP_EPIC=1` reuses the reference side of the previous run. Both sides run under the same
wine with the same native `d3dx9_35.dll`. Maps with moving physics objects do not compare pixel for pixel: the
simulation is driven by real frame times, and Epic's binary carries PhysX 2.7.3.

## Third-party sources

`Thirdparty/` is built from source: zlib, libpng, lzopro, libogg, libvorbis, nvTriStrip, and the OpenAL 1.1 headers.
`tools/dev/vendor-thirdparty.py` records where each came from. Binary-only and used by `windows-ref` alone:
`Thirdparty/DirectX9` (D3DX headers, import library made from a `.def`) and `Thirdparty/PhysX2` (headers and
libraries).
