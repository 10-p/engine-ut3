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
| `windows-ref` | Windows i686 | The reference for A/B comparison: Direct3D 9 and PhysX 2.7. |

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
../bin/capped 6G 900 -- ../bin/wine-run.sh "$UT3_WORK/run/ut3-min" 840 /tmp/make.log UT3.com make -unattended -nopause
../bin/capped 6G 120 -- ../bin/wine-run.sh "$UT3_WORK/run/ut3-min" 75 /tmp/server.log ExampleGame.com server ExampleEntry -unattended -nopause -nosound
```

- A run tree links to the content and never writes it. `UT3.com`/`ExampleGame.com` are Epic's console launchers
  (they relay the exe's output); the engine's own log is `<Game>/Logs/Launch.log`.
- Every run goes through `../bin/capped <memory> <seconds> -- ...`.
- `-forcelogflush` keeps the log complete up to a crash. `-noexceptionhandler` leaves a crash to the system.
- Copy the `.pdb` beside the exe to get function names in the engine's crash report.

## Third-party sources

`Thirdparty/` is built from source: zlib, libpng, lzopro, libogg, libvorbis, nvTriStrip, and the OpenAL 1.1 headers.
`tools/dev/vendor-thirdparty.py` records where each came from.
