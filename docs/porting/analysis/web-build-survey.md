# How engine-uc2 runs on the web, as the recipe for plan step 8

Survey of November 2026 of `/home/ion/WorkUnreal/engine-uc2` (and where it differs, `engine-ut2004`). The engine
there emits a bare `SDLLaunch.{js,wasm,data}` and `meta.json`; the page, the file backend, the cache worker, the
saves and the browser tests live in the host, `/home/ion/WorkUnreal/unreal-frontend-arch-private`.

## Build

- Emscripten 5.0.7 from `/home/ion/WorkUnreal/emsdk`, found through `$EMSDK`; Emscripten's own toolchain file;
  presets `wasm` (-O2 -g), `wasm-debug`, `wasm-perf` (-O3 -g0, what ships). `EM_CACHE` is not set there: the
  ports (SDL 2) are built into the SDK's folder. Here it must point into the work folder.
- Every object: `-pthread`, `-fno-lifetime-dse`, `-fno-strict-aliasing`, `-fsigned-char`; no `-fexceptions`
  (catching off for engine code: a throw aborts), no LTO.
- Link of the browser client (`Source/SDLLaunch/cmake/Web.cmake`): `-sENVIRONMENT=web,worker -pthread
  -sPROXY_TO_PTHREAD -sPTHREAD_POOL_SIZE=4 -sASYNCIFY -sASYNCIFY_STACK_SIZE=262144
  -sASYNCIFY_IMPORTS=[emscripten_sleep,...] -sSTACK_SIZE=2097152 -sINITIAL_MEMORY=268435456
  -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=2147483648 -sOFFSCREENCANVAS_SUPPORT
  -sOFFSCREENCANVASES_TO_PTHREAD=#canvas -sOFFSCREEN_FRAMEBUFFER -sFORCE_FILESYSTEM -sWASMFS
  -sGL_ENABLE_GET_PROC_ADDRESS=1 -sMIN_WEBGL_VERSION=1 -sMAX_WEBGL_VERSION=2 -sUSE_SDL=2`, exports for the host
  (`_main,_malloc,_free,_ue_exec_command,_wasmfs_create_jsimpl_backend,_wasmfs_create_file,...`; runtime
  methods `callMain,PThread,FS,...`), `--js-library vendor/glue/{wasmfs-shim,webgl-shim,net-shim}.js`, two inis
  preloaded. Development links at `-O2 -g2 -sASSERTIONS=2`.
- A second target for Node, the commandlet host: `-sENVIRONMENT=node -sNODERAWFS=1 -pthread -sPROXY_TO_PTHREAD
  -sEXIT_RUNTIME=1`, no Asyncify, no WasmFS. The first thing brought up and the first line of testing.

## Run time

| | |
|---|---|
| Threads | `main()` and the whole engine on a pthread; the browser's main thread has the page, the input listeners and what only a window can do. The engine's own blocking loop, one Asyncify yield per frame (an `EM_ASYNC_JS` that awaits the worker's `requestAnimationFrame`, a timer when hidden). The pool covers every thread made at start |
| Graphics | their desktop GL driver through gl4es onto WebGL 2. The context is made on the engine thread with `emscripten_webgl_create_context("#canvas")` (`explicitSwapControl`, `renderViaOffscreenBackBuffer`), not by SDL (SDL's EGL path runs on the main thread, where the canvas no longer is); shown with `emscripten_webgl_commit_frame()`. The engine there has no rendering thread: here the thread that owns the canvas must be the one that draws |
| Window, input | SDL 2 (Emscripten's port) for window and input only; pointer lock through relative mouse mode; browser shortcuts and paste handled by the page |
| Audio | OpenAL Soft compiled to wasm from a fork with a Web Audio backend (`10-p/openal-soft-web`): the mixer on a pthread fills a ring in shared memory, an AudioWorklet plays it. Not Emscripten's own OpenAL |
| Files | the engine's POSIX file layer unchanged over WasmFS. The host makes one stub entry per file of a manifest before `main` (so directory listings work without a download); bytes stay in JS memory outside the wasm heap under an LRU budget; a read blocks on a `SharedArrayBuffer` and `Atomics.wait` channel to a cache worker (OPFS, else `fetch`). Writes go to WasmFS's memory backend and a daemon keeps them in IndexedDB |
| Command line | `Module.arguments`: `Map?Key=Val` and `-ini:File:[Section]:Key=Value` |
| Page | needs cross-origin isolation (`Cross-Origin-Opener-Policy: same-origin`, `Cross-Origin-Embedder-Policy: require-corp`), honoured on https or localhost only |

## What cost them time

1. Asyncify multiplies locals: an `-O0` build does not load in a browser (50,000 locals a function). Browser
   builds are `-O2` or more; debug info builds run under Node.
2. A browser test without a memory ceiling took the desktop down: everything runs under `bin/capped`.
3. wasm32 aligns 8-byte members to 8 where i386 aligns to 4: every class the script lays out must be under
   `#pragma pack(4)`; checked by tool (a class size check under Node, a record layout diff i386 against wasm32),
   not by eye. A global `-fpack-struct=4` breaks libc and SDL.
4. With catching off, every throw the loader uses as control flow has to be found (gdb `break __cxa_throw` on the
   native build) and made to fail softly. `-fwasm-exceptions` with Asyncify failed in wasm-opt on 5.0.7.
5. `-fno-lifetime-dse` is mandatory with Clang for Epic's explicit destructor calls.
6. "memory access out of bounds" means outside all memory; there is no guard page at address 0, so a null
   pointer read is silent. `-sSAFE_HEAP=1` builds find them.
7. `emscripten_webgl_commit_frame()` does nothing without `-sOFFSCREEN_FRAMEBUFFER`.
8. WebGL is stricter than desktop GLES (framebuffer completeness, depth-stencil attachments, extension names
   without `GL_`, a buffer keeps its first target, no client-side arrays).
9. A thread made when the pool is empty starts only after the main thread has spun a worker up.
10. Emscripten's headers go before the engine's (the engine defines `clock()` as a macro).

## Order of bring-up there

Preset and flags; Core alone; all packages as static libraries; the commandlet host under Node; the layout check
on wasm32; exceptions decided and the loaders made to fail softly; a map census under Node; the browser client on
the null renderer; then renderer, audio, saves, network. For engine-ut3 the same order, with two things of its
own: the rendering thread (one thread must own the canvas) and the OpenGL renderer's ES 3.0 gaps listed in
`../BLOCKERS.md`.
