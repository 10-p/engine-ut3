# The front end (`unreal-frontend-arch-private`): how a target is defined, and what a `ut3` target needs

Survey of November 2026 (a read-only investigation by a research agent; its report follows as written, for plan
step 10). Paths with `$FE` are in `/home/ion/WorkUnreal/unreal-frontend-arch-private`, read-only for this work:
the UT3 entry is prepared inside the work folder.

`$FE` = `/home/ion/WorkUnreal/unreal-frontend-arch-private`. Line numbers are at `main` 04f6ca8. Anything I inferred rather than read is marked "inference" or "not verified".

## 0. Findings that change the plan

- **The descriptor cannot express everything UT3 needs without small edits to generic code and tests.** The hard-coded UE1/UE2 assumptions are:
  - `$FE/packages/glue/src/artifact/meta.js:13` — `ENGINE_FAMILIES = ['UE1','UE2']`; `yarn build` refuses a `meta.json` saying `UE3`.
  - `$FE/packages/frontend/src/config/maps.ts:26` — the launcher's map list only reads manifest keys starting with `maps/` (top level). UT3 maps are under `UTGame/CookedPC/**/Maps/`, so the list would be empty. I did not confirm the map field stays usable as free text.
  - `$FE/test/skeleton.test.mjs:111` — `configVersion.iniPath` must match `^System\/[^/]+\.ini$`.
  - `$FE/test/skeleton.test.mjs:230-236` — every travel class's `<Pkg>.u` must be served at `System/<Pkg>.u`.
  - `$FE/packages/frontend/src/shell/boot.ts:659-665` — the host does `FS.mkdir('/System'); FS.chdir('/System')` before `callMain`. Harmless: the engine can `chdir("/Binaries")` itself.
- **Asyncify is not required by the host.** No ABI call suspends (`$FE/docs/02-abi-contract.md:157-160`, `$FE/packages/glue/abi/README.md:145`). The host only needs the engine thread to return to its worker event loop about once per frame.
- **Files are fetched whole on first read; there are no HTTP ranges** (`$FE/docs/03-glue-package.md:132-138`; the static server has no 206 support). This is fine for this UT3 install:
  - the largest served package is 164 MB (`RefShaderCache-PC-D3D-SM4.upk`), the largest map 83 MB, and the only files over 300 MB are two `.bik` movies;
  - there are no `.tfc` files;
  - ut2004 already serves 24.5 GB with a 337 MB largest file.
- **The filesystem glue assumes one engine thread.** Each pthread that touches a served file builds its own backend and its own resident set, and the sync channel is single-caller. This is the main UE3 risk (render thread, async I/O thread); details in §3.9.
- **engine-ut3's current web link is far from the artifact contract.** It emits `build-wasm/Binaries/UT3.{js,wasm}` with `-sENVIRONMENT=node -sNODERAWFS=1 -sEXIT_RUNTIME=1`, has no `meta.json`, and has only a `wasm` preset (`/home/ion/WorkUT3/engine-ut3/Source/Launch/CMakeLists.txt:50`, `/home/ion/WorkUT3/engine-ut3/CMakePresets.json`).

## 1. Repository map and rules

Top level of `$FE`:

| Path | What it is |
|---|---|
| `packages/glue` | `@ufront/glue`: FetchFS on WasmFS, resident set, OPFS cache worker, IndexedDB stores, WebRTC and proxynet, telemetry, profile sync. Also the ABI source of truth (`abi/`, `engine-shim/`) and Node tools (`bin/`, `lib/`). |
| `packages/frontend` | Vite + Vue 3 host page and launcher. One target's descriptor is baked in per build via `UFRONT_TARGET`. |
| `packages/build` | Plain Node orchestrator: `ufront-build.mjs`, `ufront-serve.mjs`, `ufront-e2e.mjs`, `ufront-publish.mjs`, `ufront-verify-site.mjs`. |
| `packages/e2e` | Playwright specs that boot the real engines; parallel runner; memory and GPU guards. |
| `packages/portal` | Landing page and third-party notices page. |
| `targets/<id>/` | Per-game data: `hp2-proto`, `hp2-retail-exp`, `uc2`, `unreal1`, `ut2004`, `ut99`, `ut99-436-compat`. |
| `docs/` | Canonical design `README.md` and `01`–`16`, plus `ARCHITECTURE.md`, `BUILD.md`, `CONVENTIONS.md`, `WHERE-THINGS-GO.md`; `migration/` is a record only. |
| `test/` | Root `node --test` suite; `skeleton.test.mjs` is the descriptor schema and content test. |
| `.ufront/` | Gates, git hooks, hygiene scanner, gitignored `publish.local.json`, `e2e-stamp`, `symbols/`. |
| `serve-web/` | Gitignored assembled root (currently uc2). |
| `ufront.MD` | The original brief (a record). `AGENTS.md` only points to `CLAUDE.md`. |

Rules that matter (`$FE/CLAUDE.md`, `$FE/docs/CONVENTIONS.md`, `$FE/docs/WHERE-THINGS-GO.md`):

- **Engine differences are target data.** No game name or branch in `packages/glue/src` or `packages/frontend/src`; the `no-engine-specifics` gate enforces it. A difference that needs code becomes a new descriptor block with a reader and a shape test (`$FE/docs/06-targets-and-branding.md:372-373`).
- **No engine source, assets or artifacts in the repo.**
- **Code and docs change in the same commit** (`doc-sync` gate). A new feature adds one line to `$FE/docs/14-change-inventory.md`.
- **Comment hygiene.** Comments and `_…Comment` JSON values describe the code as it is: no dates, stage markers, measurements or history.
- **Checks are local; there is no CI.** `yarn test`, `yarn lint`, `yarn gates`, and the E2E before a push (the pre-push hook needs `.ufront/e2e-stamp` to name HEAD).
- **Vendored shims are never edited in the engine repo**; `vendor/glue/` must be byte-identical to the glue sources.
- **Ini config version.** Every shipped default ini opens with `[ConfigVersion] Version=<n>`, and the engine adds `Version=0` to a live ini that lacks it (`$FE/docs/CONVENTIONS.md:66-99`).
- **Memory caps.** The E2E runs under `packages/e2e/tools/e2e-mem-guard.mjs`. The 32 GB profile warns at 24 GB and kills at 28 GB of machine-wide in-use memory (`$FE/packages/e2e/parallel.config.json`). This machine also has `/home/ion/WorkUnreal/bin/capped <mem> <secs> -- cmd` (a systemd scope with `MemoryMax`); `/home/ion/WorkUT3/bin/capped` exists too.
- **Toolchain.** Node ≥ 20 (system node is v22.22.1), yarn 4.17.0 through corepack, Emscripten 5.0.7 (from uc2's `meta.json`).

## 2. How a target is defined

The documented guide is `$FE/docs/06-targets-and-branding.md` §6 (lines 362-373):

1. The engine repo builds the `wasm-perf` and `wasm` presets into a bare loader with `meta.json`, vendoring `vendor/glue/`.
2. Add `targets/<id>/`: `target.json`, `README.md`, `branding/` (with `theme.css`), and the generated `file-manifest.json`, `dependency-manifest.json`, `precache.json`.
3. Add the id and its peer prefix to the patterns of `$FE/.ufront/gates/no-engine-specifics.sh` (lines 27 and 39), and the id to `TARGETS` in `$FE/test/skeleton.test.mjs:71`.
4. `yarn build --target <id>`, then the E2E. "No frontend or glue code changes."

Files in `$FE/targets/uc2/` (ut2004 is the same plus eight `precache-<conversion>.json` lists and `precache-experiments/`):

| File | Role |
|---|---|
| `target.json` (38 KB) | The descriptor. |
| `README.md` | Game, engine repo, asset tree, how the data files were generated. |
| `branding/theme.css` | `--ufront-bg`, `--ufront-panel-track`, three text tokens, `--ufront-accent`, `--ufront-accent-contrast`, `--ufront-success`. The build dies without it. |
| `branding/help.md` | Help dialog text. |
| `branding/logo.svg` | Text wordmark. |
| `branding/portal-notes.json` | `{blurb, notes[]}`; optional. |
| `branding/icons/` | Five PNGs: `icon-192`, `icon-512`, `icon-maskable-512`, `apple-touch-icon`, `favicon-32`. The Vite build throws if one is missing; `packages/build/bin/placeholder-icons.py` generates placeholders. |
| `file-manifest.json` | Flat map: lower-cased path → `{path, size, mtime, guid?}`. |
| `dependency-manifest.json` | Lower-cased key → array of lower-cased keys it imports; optional. |
| `precache.json` | Flat JSON array of logical paths. |

`target.json` blocks (schema in `$FE/docs/06-targets-and-branding.md` §3; uc2 line numbers in `$FE/targets/uc2/target.json`):

- **Identity** (1-3, 99): `id`, `engineFamily`, `engineArtifactSubpath` (default `SDLLaunch`; uc2 and ut2004 use `Source/SDLLaunch`).
- **`branding`** (5-10): `displayName`, `logo`, `theme`, `helpDoc`.
- **`publish`** (12-22): `folder`, `name`, `short`, `mark`, `chip`, `order`, optional `listed`, and `engine: {repo, branch, presetDir, abiModules}`.
- **`assetMarkers`** (24-32): `fingerprint {path, sha256, note}`, `require[]`, `forbid[]`.
- **`storage`** (33): `dbPrefix`, `keyPrefix`, `cacheBudgetMb` (OPFS), `residentBudgetMb` (engine-thread memory). uc2 uses 2048/2048; ut2004 8192/2048.
- **`network`** (34-75): `publicRoom`, `peerPrefix`, `defaultServerName`, `serverName {iniPath, iniToken, section, key, stock}`, `modes[]`, `networkDevice`, `playerName {…, prefix, ownedBy?}`. `multiplayer: false` hides the section (hp2).
- **`mods.extToFolder`** (77-96) and **`fetchStubs`** (98).
- **`manifest`, `precache`** (100-101).
- **`dependencyRules`** (103-118), optional.
- **`manifestExclude`** (120-147). Its literal `.ini` paths double as the engine-owned inis the daemon persists and the ini editor lists (`$FE/packages/frontend/vite.config.ts:29-31`).
- **`userFiles`** (149): saves, as `dir/glob`. One directory segment may be exactly `*`, never the first.
- **`defaults`** (150-156): `map`, `game`, `travelOptions`, `engineOptions`. uc2's default command line is `-log -ini:System:[UC2Movie]:StartupMovies=False`.
- **`videoDrivers`** (158-161), **`conversions`** (162), **`travel`** (164-262: `modes`, `toggles`, `choices`, `presets`, `mutators`).
- **`capabilities`** (264-279): `required` and `recommended` probe ids.
- **`configVersion`** (280), **`frameRateCap`** (281), **`audioBuffer`** (283), **`language`** (285), **`unlockAll`** (287), **`audioHrtf`** (289), **`antialiasing`** (291-296), **`gamepadPorts`** (298), **`touchGamepad`** (300).
- **`notices`** (302-307) and **`telemetry`** (309-312): regexes over the engine log.

Who enforces what:

- **Glue runtime** (`assertTargetConfig`, `$FE/packages/glue/src/target/config.js:93-159`) throws without `storage.{dbPrefix,keyPrefix}`, `storage.residentBudgetMb > 0`, `network.{peerPrefix,defaultServerName}`, `mods.extToFolder` (object) or `fetchStubs` (object). `network.proxy` and `userFiles` are validated if present.
- **`engineAbiModules`** (same file, 63-91): `publish.engine.abiModules` must be an array (`[]` is fine).
- **Vite build** (`$FE/packages/frontend/vite.config.ts`): requires `frameRateCap {iniPath, iniToken, section, key, default:number}` (58-66), `branding`, `branding/theme.css` and the five icons. Everything else falls back to null or empty, and the control disappears.
- **`yarn build`**: `targets/<id>/target.json` must exist; `assetMarkers` is optional (a warning if absent); `file-manifest.json` and `theme.css` are required; `dependency-manifest.json` and `precache.json` are optional.
- **`$FE/test/skeleton.test.mjs`**, for every id in `TARGETS`:
  - no `abiVersion`; `frameRateCap` present;
  - `configVersion.iniPath` matching `^System/…ini$` and listed in `manifestExclude`;
  - `travel.{modes,toggles,presets,mutators}` are arrays, with `modes` and `toggles` non-empty, `modes[].game` as `Package.Class`, `modes[].tip` a string, and no spaces in `set`;
  - every travel class served at `System/<Pkg>.u`;
  - `telemetry` has `browse` and `crash` patterns, each with a capture group, and no crash pattern matches the healthy-boot lines;
  - `videoDrivers` non-empty, each `args` matching `^-\w+$`, and `null: true` if and only if `args === '-NULLRENDERER'`;
  - `defaults.engineOptions` within `[a-zA-Z0-9._,=?/:[\] -]`;
  - `language {iniPath, iniToken, section, key, default, options}`, with the menu packages' `<pkg>.<lang>` files in the manifest (needs a `MENU_PACKAGES[<id>]` entry, line 545);
  - conversions' folders served.

Other places that enumerate targets:

- `$FE/packages/e2e/tools/e2e-parallel.mjs:41` (`TARGET_ORDER`).
- `$FE/packages/e2e/parallel.config.json` (UE1/UE2 buckets).
- `$FE/packages/e2e/tools/lib/local-paths.cjs`.
- `$FE/packages/e2e/lib/engines/<id>.profile.js`.
- `$FE/packages/frontend/test/capabilities.test.ts:36` and other frontend tests.
- `$FE/README.md`, `$FE/CLAUDE.md`, `$FE/docs/{02,05,06}`.

## 3. The engine-side contract

### 3.1 Artifact files
`yarn build` wants exactly these names in the artifact folder (`$FE/packages/build/bin/ufront-build.mjs:175,199-212,269`): `SDLLaunch.js`, `SDLLaunch.wasm`, optional `SDLLaunch.data`, `meta.json`, optional `SDLLaunch.js.symbols` (archived to `.ufront/symbols/`, never served), and optional overlay files listed in `meta.json` `scripts`. The page loads `SDLLaunch.js` or, with `?debug=1`, `SDLLaunch-debug.js` (`$FE/packages/frontend/src/shell/boot.ts:102-106`).

The loader must be a classic non-MODULARIZE Emscripten script that reads the page's global `Module`. The host sets `Module.instantiateWasm` and `Module.getPreloadedPackage` (`$FE/packages/glue/src/artifact/engine-load.js`).

### 3.2 `meta.json`
Written by the engine's own POST_BUILD script; the model to copy is `/home/ion/WorkUnreal/engine-uc2/Source/SDLLaunch/cmake/emit-artifact-meta.mjs` (Node stdlib only). Read by `validateArtifactMeta` (`$FE/packages/glue/src/artifact/meta.js`). Format:

```json
{ "targetId": "uc2", "engineFamily": "UE2", "buildConfig": "wasm-integrated", "abiVersion": 2,
  "loaderStyle": "global-module",
  "provenance": { "repo": "engine-uc2", "gitSha": "33aeac8", "builtAt": "2026-11-10T16:41:43Z" },
  "toolchain": { "emscripten": "5.0.7", "gl4es": "10-p/gl4es@ufront", "openal-soft": "10-p/openal-soft-web@ufront/web" },
  "buildFlags": ["-sASYNCIFY", "-sWASMFS", "-pthread", "-sPROXY_TO_PTHREAD", "..."],
  "exports": { "symbolContract": 1 },
  "checksums": { "wasm": "sha256-…", "js": "sha256-…", "data": "sha256-…" },
  "scripts": [ { "path": "scripts/GUI.u", "assetPath": "System/GUI.u", "size": 1772432, "sha256": "sha256-…" } ] }
```

- Required: `targetId`, `engineFamily` (`UE1|UE2`), `buildConfig` (`wasm-integrated|wasm-basic|native-legacy|native-gl4es|android`), `abiVersion` (must equal `$FE/packages/glue/abi/ABI_VERSION`, which is 2), `loaderStyle` (only `global-module` boots), `checksums` (re-hashed against the files).
- Informational: `buildFlags`, `toolchain`, `provenance` for `yarn build`. `publish-all` checks `provenance`.

### 3.3 ABI header and shims
- Source of truth: `$FE/packages/glue/abi/ue_abi.h` (`#define UE_ABI_VERSION 2`), `abi.ts`, `ABI_VERSION`, and `$FE/packages/glue/engine-shim/{net-shim.js,wasmfs-shim.js,webgl-shim.js}` (plus optional `proxynet` and `pkgguid`).
- Vendoring tool: `$FE/packages/glue/bin/vendor-engine.mjs`. `--engine <repo>` finds the target by `publish.engine.repo`; `--check` exits 1 on any byte difference; `--out <dir> --modules ''` writes the base set anywhere.
- The base set is four files: `ue_abi.h`, `net-shim.js`, `wasmfs-shim.js`, `webgl-shim.js`. `$FE/docs/02-abi-contract.md` omits `webgl-shim.js`, but `BASE_FILES` (vendor-engine.mjs:53-58) and engine-uc2's `vendor/glue/` include it.
- Version is checked three times: at build (`meta.json` `abiVersion`, read by the engine's CMake from the vendored header), at publish (`vendor-engine --check`), and at boot (each shim throws if `Module.UE.abiVersion !== 2`).
- `ue_abi.h` declares 18 `ue_net_*` imports and one export: `char* ue_exec_command(const char* cmd)`.
- `net-shim.js` is linked only when a net driver calls the imports (uc2 `Web.cmake:155-158`). A UT3 build with no WebRTC driver can skip linking it, but the file must still sit in `vendor/glue/`.

### 3.4 Link flags
Copy from `/home/ion/WorkUnreal/engine-uc2/Source/SDLLaunch/cmake/Web.cmake:26-72`:

```
-sENVIRONMENT=web,worker -pthread -sPROXY_TO_PTHREAD -sPTHREAD_POOL_SIZE=4
-sOFFSCREENCANVAS_SUPPORT "-sOFFSCREENCANVASES_TO_PTHREAD=#canvas"
-sFORCE_FILESYSTEM -sWASMFS -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=2147483648
"-sEXPORTED_FUNCTIONS=['_main','_malloc','_free','_close','_ue_exec_command','_wasmfs_create_jsimpl_backend','_wasmfs_create_file','_ufront_wasmfs_register','_ufront_wasmfs_set_pending']"
"-sEXPORTED_RUNTIME_METHODS=['callMain','stringToUTF8','UTF8ToString','HEAPU8','stackSave','stackAlloc','stackRestore','lengthBytesUTF8','PThread']"
"-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=['$ueWorkerBoot']"
--js-library vendor/glue/wasmfs-shim.js  --js-library vendor/glue/webgl-shim.js  [--js-library vendor/glue/net-shim.js]
--preload-file <web ini>@/<path>      (this produces SDLLaunch.data)
```

Why each matters to the host:

- `-sFORCE_FILESYSTEM`: the host calls the JS `FS.*` API on main (mkdir, chdir, readdir, read and write of inis). The global `FS` must be a top-level var of the loader.
- `PThread` exported: without it the host cannot hand over the FS channel (`boot.ts:711-717`).
- `HEAPU8` must be a SharedArrayBuffer view; that is the host's "threaded" test (`boot.ts:706-710`).
- `callMain` exported and no auto-run: the host sets `noInitialRun: true` and calls `Module.callMain(args)` on Start (`boot.ts:523,1404`).
- Do not use `-sEXIT_RUNTIME=1` or `NODERAWFS`.
- `$ueWorkerBoot` must be force-included or the worker bootstrap is silently dead-stripped.

uc2 additionally links `-sASYNCIFY`, `-sNO_DISABLE_EXCEPTION_CATCHING`, `-sEXCEPTION_STACK_TRACES`, `-sOFFSCREEN_FRAMEBUFFER`, `-sMIN/MAX_WEBGL_VERSION`, `-sFULL_ES2` and `-sGL_ENABLE_GET_PROC_ADDRESS`. Those are the engine's own business.

### 3.5 Asyncify, main loop, wasm exceptions
- **Not required by the host.** Nothing in glue, frontend or build inspects `buildFlags`. The existing engines use Asyncify only to yield their own `while` loop once per frame (`$FE/docs/10-porting-lessons.md:48-59`; uc2 `SDLLaunchWeb.cpp:72-87` is an `EM_ASYNC_JS` wait on the worker's `requestAnimationFrame`).
- **What the host does need** is the engine thread returning to its JS event loop regularly:
  - the host delivers `{ufrontExec}`, `{ufrontExecCmd}` (used by `ueExecResult`, including `flushconfig` before every user-data flush) and `{ufrontResidentBudget}` by `postMessage` to that worker;
  - SDL input events and proxied calls are dispatched between tasks.
- **`emscripten_set_main_loop`** or any other frame pacing satisfies that. The existing engines avoid it only because "its unwind would cross `main()`'s exception handling" (docs/10 §3), which is a JS-exceptions concern.
- **`-fwasm-exceptions`** is compatible with the host: there is no check on the exception model. Two consequences:
  - there is no capability probe for wasm exception handling (`$FE/packages/frontend/src/shell/capabilities.ts:23-41`), so a browser without it fails at module compile with no dialog; a probe would be a generic addition;
  - an uncaught C++ exception surfaces as an uncaught worker error, not a `RuntimeError`. I believe the engine-thread error watcher reports it as a crash, but did not trace that path end to end.
- Whether Asyncify and `-fwasm-exceptions` combine in Emscripten 5.0.7 was not verified; it is moot if engine-ut3 does not use Asyncify.
- `yarn build` refuses a wasm with any function over 50,000 locals (`$FE/packages/build/src/wasm-limits.mjs`).

### 3.6 `Module.UE` and how the host calls in
- Set in `Module.preRun` (`boot.ts:583-635`): `{abiVersion, idb, net, fs, profile}`. `fs.backend` is the WasmFS hook table; the shims read `Module['UE']`.
- At `onRuntimeInitialized` the host (`boot.ts:638-930`):
  1. chdirs to `/System`;
  2. restores user data and mods into the FS;
  3. loads `file-manifest.json`;
  4. runs `FetchFS.init`, which calls `_wasmfs_create_jsimpl_backend`, `_ufront_wasmfs_register`, then per manifest file `_ufront_wasmfs_set_pending(path)` + `_wasmfs_create_file` + `_close`, creating parent directories with `FS.mkdir`;
  5. spawns `ufront-cache-worker.js`;
  6. posts the bootstrap `{ufrontChannel, ufrontResidentBudget, ufrontCacheChannel, ufrontNetChannel}` to every pthread worker that exists at that moment (`$FE/packages/glue/src/fetchfs/worker-host.js:346-359`).
- On the pthread, the first WasmFS hook does `importScripts('ufront-glue.js')` and `ufrontGlue.createWorkerFs({Module, boot})` (`$FE/packages/glue/engine-shim/wasmfs-shim.js:117-138`). A hook on a worker that never got the bootstrap throws "WasmFS hook fired on the worker before the host handed over the sync channel".
- **`ue_exec_command`** runs on the engine thread only. `window.ueExec(cmd)` is fire-and-forget; `window.ueExecResult(cmd, ms)` returns the captured output. Expected behaviour (uc2 `SDLLaunchWeb.cpp:126-140`):
  - run the engine's `Exec(cmd, FOutputDevice&)` with a string-capturing device;
  - fall back to the first viewport or player for commands the engine does not take;
  - return engine-owned NUL-terminated text, valid until the next call, never NULL.
- **Which thread is "the engine thread"**: the one whose `Module.canvas` is an `OffscreenCanvas` at its first file hook; it posts `ufrontEngineThread` (`$FE/packages/glue/src/fetchfs/worker-fs.js:108-121`). `postToPthreads(…, {engineOnly:true})` delivers nothing until that happens.
- **Commands the host or E2E send**:
  - `flushconfig` — generic host code (`boot.ts:923-925`); the engine should write its dirty inis;
  - `WHEREAMI`, `TELEPORT`, `FPSLOG`, `GETALL`, `SET` — shared E2E tests.
- **`-UFRONTLOG`** is appended by the E2E; the engine must tolerate it.
- **Command line**: argv is `[<map?opts>] <defaults.engineOptions…> <-ini:… seeds>`. The launcher seeds settings as `-ini:<iniToken>:[<Section>]:<Key>=<Value>`, with a value containing spaces as one quoted token. The reference implementation is `appApplyIniOverrides` in `/home/ion/WorkUnreal/engine-uc2/Source/Core/Src/UnMisc.cpp:2043`: applied right after the config cache starts, the token names an ini (`System`, `User`), and the value is persisted. engine-ut3 must implement this for every token its descriptor uses.

### 3.7 Exit, crash, progress
- **Normal exit**: print exactly `[SHELL] Engine exit requested…` via `console.log` on the main thread, then navigate the page to the launcher. Regex at `$FE/packages/frontend/src/shell/telemetry.ts:148`; the reference is uc2 `UnUnix.cpp:1443-1458`:
  ```c
  MAIN_THREAD_EM_ASM({ if (typeof window !== 'undefined') {
      console.log('[SHELL] Engine exit requested, returning to menu');
      setTimeout(function() { window.location.href = window.location.pathname; }, 0); } });
  ```
- **Crash**: detected generically from `window.onerror` / `unhandledrejection` matching `RuntimeError|Aborted\(|memory access out of bounds|unreachable|table index is out of bounds` (`boot.ts:97`), from pthread worker `error` events, and from `Module.onAbort`.
- **Crash reason** comes from the engine log through target data (`telemetry.crash`); uc2 uses `^Critical: (?!appError called)(.*)$` and `^(\[appThrowf\] .+)$`. So print a recognisable fatal line to stdout/stderr before aborting.
- **Log**: stdout and stderr reach the console through `Module.print` / `printErr`. The log must be echoed to stdout (uc2 needs `-log`). Milestones, notices, telemetry and renderer-in-use are regexes in target data or E2E profiles.
- **One generic regex** in `boot.ts:561`, `/Bringing .* up for play/`, triggers a network-cache flush.
- **Progress**: Emscripten `setStatus` "(x/y)" covers 0-50%, the precache 50-100%, and the cache worker posts `ufrontProgress`. There is no engine API for progress.

### 3.8 Canvas, input, audio
- **Canvas**: `<canvas id="canvas" tabindex="0">` (`$FE/packages/frontend/index.html`), `Module.canvas`, transferred by `OFFSCREENCANVASES_TO_PTHREAD=#canvas`. The GL context is created on the engine pthread, and the engine presents itself. The glue watches that canvas for context loss.
- **Render scale**: the host overrides `window.devicePixelRatio` before `callMain`; the engine sizes its backing store as CSS box × device pixel ratio.
- **Keyboard**: the engine's own listeners via Emscripten/SDL. The host only cancels browser defaults for F1-F10 and Tab on main and swallows F11 (`$FE/packages/frontend/src/shell/keyGuard.ts`). Ctrl+V and Shift+Insert are left so an engine can listen to `paste`.
- **Pointer lock**: the engine requests it itself on an in-game click; the host never does. The host wraps `canvas.requestPointerLock` to add `unadjustedMovement` (`rawPointerLock.ts`).
- **Gamepads**: sampled through `navigator.getGamepads()` on main.
- **Audio**: the openal-soft web fork is assumed only if the descriptor declares `audioBuffer`; then the host sets `Module.alsoftConfig = "[general]\nperiods=N\n\n[web]\nperiod-ms=M\n"` before `callMain` (`boot.ts:495-499`). Omit `audioBuffer` and `audioHrtf` and nothing audio-specific is assumed. `callMain` runs inside the Start click gesture when possible.

### 3.9 UE1/UE2 conventions versus UE3

| Convention | Where | UE3 handling |
|---|---|---|
| cwd `/System` | `boot.ts:659-665` | Engine chdirs to `/Binaries` itself; `/Binaries` is not in the manifest, so the engine must create it. |
| VFS root = asset tree root | manifest keys | Fine: `/UTGame/CookedPC/...`, `/Engine/Config/...` appear as on disk. |
| Case-insensitive lookup | engine side, not glue | WasmFS entries are created with the tree's real case. engine-ut3's file manager must resolve case-insensitively and fold `\` to `/`. |
| Ini names and locations | descriptor (`iniPath` relative to VFS root, `iniToken` for `-ini:`) | Expressible, e.g. `UTGame/Config/UTEngine.ini`. Only the skeleton-test regex objects. |
| Ini encoding | `readIniValue` splits text lines; I found no UTF-16 handling | engine-ut3 must write 8-bit inis on the web. |
| Web boot config preloaded at `/System/Default.ini` | engine repo, `--preload-file` | Preload web `Default*.ini` wherever the engine wants; exclude the install's generated `UT*.ini` and list the engine-written ones literally in `manifestExclude`. |
| Package extensions | `mods.extToFolder`, `fetchStubs.Maps` | Expressible, but the map list is tied to top-level `maps/`. |
| Travel classes at `System/<Pkg>.u`, `.int` registrations, `generate-travel.cjs`, `generate-precache --system-files` | tests and tools | Not applicable; hand-curate, and generalise the test. |
| Package reader (`$FE/packages/glue/lib/unreal/reader.cjs`, layouts up to version 151) | `generate-deps.cjs` | Cannot parse UE3 packages; ship no `dependency-manifest.json` at first (prefetch off). |
| Manifest `guid` (read at offset 36 for version ≥ 68, `generate-manifest.cjs:332-360`) | manifest tool | UE3 shares the tag, so each entry gets a meaningless `guid`. Harmless unless the `pkgguid` module is used. |
| Single engine thread for file I/O | glue | See below. |

Threading details, the important ones for UE3:

- **Pool size.** Only pthread workers that exist at runtime init get the bootstrap and the host's listeners. Every thread that may touch a served file must come from the pre-created pool, so `PTHREAD_POOL_SIZE` must be at least the peak thread count.
- **Per-thread resident sets.** Each thread that reads builds its own backend, with its own copy of each file it reads and its own budget. uc2 already has a second reading thread (its file-streaming thread), so this works mechanically, but a UE3 game thread plus async I/O thread reading the same packages would double memory.
- **Single-caller sync channel.** The SharedArrayBuffer channel is documented as "One outstanding call per channel" (`$FE/packages/glue/src/fetchfs/sync-channel.js:22`) and has no lock. Inference: two threads doing first-reads concurrently can clobber each other. Serialise served-file reads in engine-ut3, or do them all on one thread.
- **Render thread.** If the GL context lives on a render thread, the canvas, the engine-thread announcement and `ue_exec_command` no longer sit on the same thread. The simplest fit is rendering on the game thread on the web. Transferring the OffscreenCanvas onward to a render thread was not verified.

## 4. Assets

- **Manifest**: `node packages/glue/bin/generate-manifest.cjs <asset-dir> <out.json> --exclude-from targets/<id>/target.json`. Options: `--compress zstd|gzip|none`, `--level`, `--output-dir`, `--subfolder`, `--store`, `--reuse-existing`, `--jobs`.
  - Output is a flat map: lower-cased key → `{path (real case), size, mtime (s), compressedSize?, guid?}`.
  - Exclude globs are case-insensitive, matched on path and basename; `*` stops at `/`, `**` crosses it.
  - The generator does not descend into symlinked folders (per `$FE/targets/uc2/README.md`), so the asset tree must be real directories (hard links are fine).
  - Without `--compress` it writes only the JSON.
- **Asset root** is given per build (`--assets`, or `assets.<id>` in `.ufront/publish.local.json`). `yarn build` symlinks each top-level folder the manifest names into the served root (`ufront-build.mjs:407-416`). For UT3 that means `UTGame` and `Engine` symlinks into the read-only `ut3-assets`. The server only reads, and `rmSync` of the root removes links without following them, but given your no-folder-symlink rule a hard-linked staging tree inside WorkUT3 is safer.
- **Deps**: `generate-deps.cjs <asset-dir> <manifest> <out> [--rules-from target.json] [--allow-unresolved]`. Optional; UE1/UE2 layouts only.
- **Precache**: a flat JSON array of logical paths, written by hand or captured (`packages/e2e/tools/precache-capture.cjs`), or `generate-precache.cjs --append-list <file> -o <out>`. It is downloaded before Start into OPFS.
- **Limits**:
  - no file-count limit found (ut2004 has 6,911 entries; UT3 would have about 1-2k);
  - file size is coerced with `| 0` (`$FE/packages/glue/src/fetchfs/worker-backend.js:141`, `cache/whole-file-read.js:21`), so a file of 2 GiB or more breaks; nothing in this UT3 tree is near that;
  - each resident file is one `Uint8Array` of the manifest size, allocated at once.
- **Byte path**: network → OPFS cache (`pkg/<dbPrefix>/…`, LRU under `cacheBudgetMb`) → resident set on the engine thread (JS memory outside the wasm heap, LRU under `residentBudgetMb`; the file being read is never evicted; an evicted file keeps its entry and is re-read from OPFS).
  - The ~4 MB "windows" are only the transport between the cache worker and the engine thread, not partial residency.
  - `getSize`, existence checks and directory listing cost no download.
  - Both budgets are user-overridable in the Storage panel.
- **User-writable files**: engine-owned inis are the literal `.ini` entries of `manifestExclude`; saves are `userFiles`. The daemon polls and hashes them (every 3 s for `userFiles` directories), stores them in IndexedDB `<dbPrefix>-user-data`, and restores them before `callMain`. A served file named in `userFiles` is kept off the streaming backend. An engine write into any other served file lives only in that thread's memory and is lost.

## 5. Build, serve, test

Normal workflow (from `$FE`, after `source /home/ion/WorkUnreal/env.sh`):

```
yarn build --target uc2 --assets <game dir> --engine-artifact <engine>/build-wasm-perf/Source/SDLLaunch [--debug-engine-artifact <dir>] [--out serve-web-uc2]
yarn serve [--root <dir>] [--port 8080]        # COOP/COEP headers; open http://localhost:8080
yarn e2e --target uc2 uc2-wasm-boot.spec.js -g first-light
node packages/e2e/tools/e2e-mem-guard.mjs [--max-gb=N] [--log=<file>] -- --target uc2 uc2-wasm-boot.spec.js
```

- There are no default paths. `--engine-artifact` names the folder directly; otherwise it is `<enginesRoot>/<publish.engine.repo>/build-wasm-perf/<engineArtifactSubpath>`.
- Output is `serve-web/` or `--out`: the Vite app, `SDLLaunch.*`, `meta.json`, `ufront-glue.js`, `ufront-cache-worker.js`, `ufront-service-worker.js`, `theme.css`, `file-manifest.json`, optional `dependency-manifest.json`, `precache-list.json`, `ufront-target.json`, and one symlink per top-level asset folder.
- The page must be opened from `localhost` or HTTPS.

Environment (`/home/ion/WorkUnreal/env.sh`): `EMSDK`, `PATH` (with `/home/ion/WorkUnreal/bin`, which holds the corepack `yarn` shim), `COREPACK_HOME`, `YARN_GLOBAL_FOLDER`, `PLAYWRIGHT_BROWSERS_PATH` (chromium-1223, for Playwright 1.60.0). All point into `/home/ion/WorkUnreal/.cache`.

Running a copy offline:

- `$FE/node_modules` is present (224 MB, node-modules linker). The `@ufront/*` workspace links and `.bin` links are relative, so a `cp -a` copy placed elsewhere runs offline.
- A `git clone` or worktree would lack `node_modules` and `.yarn/install-state.gz`.
- Heavy optional folders: `.gate-logs` 621 MB, `.ufront/symbols` ~195 MB, `.git` 95 MB, `serve-web` 39 MB.

Where a copy writes (all inside the copy unless noted):

- `packages/glue/dist/`, `packages/frontend/dist/`, `packages/frontend/.ufront-dist-target`.
- `.ufront/symbols/` (only when `SDLLaunch.js.symbols` exists).
- The `--out` root.
- E2E: `.gate-logs/e2e-profiles/run-*`, `.gate-logs/ocr-failures`, `packages/e2e/test-results` (redirect with `UFRONT_E2E_OUTPUT_DIR`).
- **Outside the copy**:
  - the mem-guard log defaults to `/tmp/e2e-mem-guard-<ts>.log`; pass `--log=`;
  - Chromium uses the temp dir (`--disable-dev-shm-usage`); your `TMPDIR` in `/home/ion/WorkUT3/env.sh` should cover it (not verified);
  - the corepack `yarn` shim may write under `COREPACK_HOME` (not verified);
  - `yarn install` would write the yarn cache and set `core.hooksPath`. Do not run it.

A yarn-free sequence, derived from the scripts and not run:

```
cd <copy>/packages/glue && node ../../node_modules/esbuild/bin/esbuild src/index.js --bundle --format=iife --global-name=ufrontGlue --outfile=dist/ufront-glue.js
   (same for src/cache-worker-entry.js -> dist/ufront-cache-worker.js and src/offline/service-worker.js -> dist/ufront-service-worker.js; exact flags in packages/glue/package.json)
cd <copy>/packages/frontend && UFRONT_TARGET=ut3 node ../../node_modules/vite/bin/vite.js build
printf ut3 > <copy>/packages/frontend/.ufront-dist-target          # currently says "uc2"; --skip-build refuses a mismatch
node <copy>/packages/build/bin/ufront-build.mjs --target ut3 --assets <tree> --engine-artifact <dir> --skip-build --out <copy>/serve-web-ut3
node <copy>/packages/build/bin/ufront-serve.mjs --root <copy>/serve-web-ut3 --port 8080
cd <copy>/packages/e2e && UFRONT_E2E_TARGET=ut3 UFRONT_E2E_SERVE_ROOT=<copy>/serve-web-ut3 node ../../node_modules/@playwright/test/cli.js test ut3-wasm-boot.spec.js
```

`ufront-e2e.mjs` and `e2e-mem-guard.mjs` both spawn `yarn`, so the guard needs yarn on PATH; alternatively wrap the Playwright command in `/home/ion/WorkUT3/bin/capped`.

E2E layout:

- Specs are `packages/e2e/<id>-wasm-<kind>.spec.js`, selected by `UFRONT_E2E_TARGET` (`$FE/packages/e2e/playwright.config.js`).
- Chrome flags: `--headless=new --use-gl=angle --use-angle=vulkan --disable-software-rasterizer … --js-flags=--max-old-space-size=4096`. `lib/gpu.js` deletes `DISPLAY` / `WAYLAND_DISPLAY`, and its canary `assertHardwareRenderer` fails on SwiftShader.
- The static server runs on port 24080; one worker, 600 s timeout, no retries.
- Structure of `$FE/packages/e2e/uc2-wasm-boot.spec.js`:
  - imports `test, expect` from `./lib/fixtures` (a fresh on-disk profile per test) and the profile `./lib/engines/uc2.profile` (milestone regex tables, `shared` data);
  - `setupTracking(page, {milestones, surface})` matches console lines;
  - helper `bootAndCapture`: `page.goto(BASE_URL)`, open Advanced, fill `#map-input`, `#travel-options`, `#engine-options`, click `#start-btn`, wait for a level log line (300 s) and a frame-count line, screenshot `#canvas`, assert it is not blank, sample memory from `/proc` and the cgroup;
  - `test.describe.serial(`${profile.id} boot`)` with `first-light` (no arguments → menu level) and `map-form`; then shared registrars for config, launcher, identity and so on.

## 6. Git state

- `$FE` is on `main` at `04f6ca8` ("test(e2e): the UT99 render-consistency view sets the floating eye height at once", 2026-11-10), with a clean working tree, level with `origin/main`. `.ufront/e2e-stamp` names this commit as a green full E2E run.
- Sibling worktrees of the same repo (both clean):
  - `/home/ion/WorkUnreal/wt-botvariants-unreal-frontend-arch-private`: `feat/uc2-bot-variants` at `0c37d18`, one commit ahead of main;
  - `/home/ion/WorkUnreal/wt-touchpad-unreal-frontend-arch-private`: `feat/touch-gamepad` at `58c9297`, seven commits behind main.
- The other `wt-*` folders belong to engine-uc2, utglr and scratch.
- **Base the copy on `main` 04f6ca8.**

## 7. Checklist for `ut3`

### A. New files under `targets/ut3/`

1. **`target.json`** — minimal outline modelled on uc2 and hp2-proto (values marked "?" are engine-ut3's to decide):

```jsonc
{ "id": "ut3", "engineFamily": "UE3",            // docs say UE1|UE2; only meta.json is validated
  "branding": { "displayName": "Unreal Tournament 3", "logo": "branding/logo.svg", "theme": "branding/theme.css", "helpDoc": "branding/help.md" },
  "publish": { "folder": "ut3", "name": "Unreal Tournament 3", "short": "UT3", "mark": "UT3", "markSmall": true, "chip": "v2.1", "chipWarn": true, "order": 70, "listed": false,
               "engine": { "repo": "engine-ut3", "branch": "main", "presetDir": ".", "abiModules": [] } },
  "engineArtifactSubpath": "<where SDLLaunch.js lands under build-wasm-perf/>",
  "assetMarkers": { "fingerprint": { "path": "UTGame/CookedPC/Core.u", "sha256": "1384474da4bed048b1b3df3bdad0d2b9e0a1aa4d6eeadca2dde894b9f9171993", "note": "UT3 Core.u, 70,595 bytes" },
                    "require": ["UTGame/CookedPC/UTGame.u", "UTGame/CookedPC/Maps/UTFrontEnd.ut3"], "forbid": ["System/Core.u"] },
  "storage": { "dbPrefix": "ut3", "keyPrefix": "ut3", "cacheBudgetMb": 8192, "residentBudgetMb": 2048 },
  "network": { "multiplayer": false, "publicRoom": "default-public-room", "peerPrefix": "ut3", "defaultServerName": "UT3 Server" },
  "mods": { "extToFolder": { ".ut3": "?", ".upk": "?", ".u": "?", ".ini": "UTGame/Config" } },
  "fetchStubs": { "Maps": [".ut3"] },
  "manifest": "file-manifest.json", "precache": "precache.json",
  "manifestExclude": ["Binaries/**", "directx9c/**", "OpenAL/**", "PhysX/**", "VCRedist/**", "installscript.vdf", "*.exe", "*.dll", "*.log",
                      "UTGame/Movies/*.bik",                       // 1.9 GB of Bink, unless the port plays them
                      "UTGame/CookedPC/RefShaderCache-PC-D3D-*.upk",   // 243 MB, if the GL renderer does not read them
                      "UTGame/Config/UTEngine.ini", "UTGame/Config/UTGame.ini", "UTGame/Config/UTInput.ini" /* every ini the engine writes */],
  "userFiles": ["<save/profile dir>/*.<ext>"],
  "defaults": { "map": "DM-Deck", "game": "UTGame.UTDeathmatch", "travelOptions": "", "engineOptions": "-log" },
  "videoDrivers": [ { "label": "OpenGL (WebGL 2, default)", "args": "-<switch>" } ],   // a Null entry must use -NULLRENDERER and "null": true
  "conversions": [],
  "travel": { "modes": [ { "label": "Deathmatch", "game": "UTGame.UTDeathmatch", "mapPrefix": "DM", "tip": "…" } ],
              "toggles": [ { "label": "4 bots", "set": "NumPlay=5", "tip": "…" } ], "presets": [], "mutators": [] },
  "capabilities": { "required": ["secureContext","crossOriginIsolated","sharedArrayBuffer","webAssembly","wasmThreads","wasmFeatures","wasmSimd","workers","atomicsWait","offscreenCanvas","offscreenWebgl"],
                    "recommended": ["gpuAcceleration","opfsSyncAccess","offscreenWebgl2","indexedDb","webAudio","pointerLock"] },
  "configVersion": { "iniPath": "UTGame/Config/UTEngine.ini" },
  "frameRateCap": { "iniPath": "UTGame/Config/UTEngine.ini", "iniToken": "?", "section": "?", "key": "?", "default": 0 },   // required by the Vite build
  "language": { "iniPath": "UTGame/Config/UTEngine.ini", "iniToken": "?", "section": "Engine.Engine", "key": "Language", "default": "int", "options": { "English": "int" } },
  "notices": [],
  "telemetry": [ { "browse": { "load": ["^(?:Log: )?LoadMap: (.*)$"] } }, { "crash": ["^Critical: (.*)$"] } ] }
```

   Add `audioBuffer` only if the build links the openal-soft web fork. `wasmSimd` belongs in `required` only if the module contains SIMD. The telemetry patterns must match real captured lines.

2. `README.md`, modelled on `$FE/targets/uc2/README.md`.
3. `branding/theme.css`, `help.md`, `logo.svg`, `portal-notes.json`, and the five icons (`python3 packages/build/bin/placeholder-icons.py`).
4. `file-manifest.json`, generated with `generate-manifest.cjs … --exclude-from targets/ut3/target.json`.
5. `precache.json`: start with `[]` or a hand list of the startup packages.
6. No `dependency-manifest.json` at first.

### B. Edits to existing files in `$FE` (prepare as a patch for the owner)

1. `.ufront/gates/no-engine-specifics.sh`: add `ut3` to both patterns (lines 27, 39).
2. `test/skeleton.test.mjs`:
   - add `'ut3'` to `TARGETS` (71);
   - relax the `configVersion` regex (111);
   - make "served where the engine looks" data-driven (230-236);
   - add `MENU_PACKAGES.ut3` (545);
   - add captured lines for ut3 to `CAPTURED`.
3. `packages/glue/src/artifact/meta.js:13`: add `'UE3'` (plus its test `packages/glue/test/artifact-meta.test.cjs` and docs 02 §4, 05 §4, 06 §3.1) — or have engine-ut3's `meta.json` say `UE2`.
4. `packages/frontend/src/config/maps.ts` and `stores/play.ts:195`: let the map directories come from target data, with a test, so the map list works.
5. Optional: a wasm-exceptions capability probe in `packages/frontend/src/shell/capabilities.ts`.
6. E2E:
   - `packages/e2e/ut3-wasm-boot.spec.js` and `packages/e2e/lib/engines/ut3.profile.js` (boot milestones, `shared.level`, `engineOptions`);
   - `TARGET_ORDER` in `tools/e2e-parallel.mjs:41`, a bucket in `parallel.config.json`, `tools/lib/local-paths.cjs`.
7. Docs and lists: `README.md` table, `CLAUDE.md`, `docs/02` §6, `docs/05` §2, `docs/06` §1, one line in `docs/14-change-inventory.md`; frontend test target lists such as `packages/frontend/test/capabilities.test.ts:36`.
8. On the owner's machine only: `assets.ut3` (and `engines.ut3` if needed) in `.ufront/publish.local.json`.

### C. What engine-ut3's wasm build must implement

1. Web presets `wasm-perf` (shipping) and `wasm` (debug sibling), each emitting `SDLLaunch.js`, `.wasm`, `.data` and `meta.json` via a POST_BUILD script; `--emit-symbol-map` for `SDLLaunch.js.symbols`.
2. `vendor/glue/` with the four base files, byte-identical. `--js-library` for `wasmfs-shim.js` and `webgl-shim.js`, plus `net-shim.js` if a net driver exists.
3. The link flags of §3.4, replacing today's node / NODERAWFS / EXIT_RUNTIME link.
4. `PTHREAD_POOL_SIZE` at least the peak thread count.
5. `extern "C" EMSCRIPTEN_KEEPALIVE char* ue_exec_command(const char*)` with captured output, plus `flushconfig`, `WHEREAMI`, `TELEPORT` and `FPSLOG`.
6. Per-frame return to the worker event loop, by any means.
7. The engine thread owns the OffscreenCanvas `#canvas`, creates WebGL there and presents.
8. All served-file reads through POSIX on WasmFS, case-insensitive resolution in the file manager, serialised or single-threaded.
9. `-ini:<Token>:[Section]:Key=Value` overrides, persisted to the ini.
10. 8-bit inis, with `[ConfigVersion] Version=<n>` in the shipped web defaults.
11. A tracked web config folder, preloaded with `--preload-file`.
12. The log on stdout, with a recognisable fatal line before abort.
13. The exit line and page navigation of §3.7; no `exit()` teardown that kills the page runtime.
14. Web drivers chosen by ini, with fallbacks when a configured driver is missing.
15. Soft failure on a missing or bad package where possible.
16. Tolerate unknown switches (`-UFRONTLOG`).
17. Device-pixel-ratio sizing; the engine's own pointer-lock requests.

### D. Open questions and risks

1. **Threads**: per-thread resident sets, the single-caller channel, bootstrap only to pre-pooled workers, and the engine-thread definition (§3.9). The lowest-risk first cut is game-thread rendering and one reading thread on the web.
2. **No dependency prefetch** until someone writes a UE3 summary and import reader in `packages/glue/lib/unreal/`. Until then every package is fetched serially on first touch, so map loads over a real network will be slow; the precache list is the only lever.
3. **Memory**:
   - the resident set is up to `residentBudgetMb` of JS memory per reading thread, on top of the wasm heap;
   - uc2 caps the heap at 2 GB (`Web.cmake:51`); a heap above 2 GB is an untested path for the glue's pointer handling (not verified);
   - the full 7.3 GB of `CookedPC` only fits OPFS with a budget of about 8 GB;
   - the E2E guard kills at 28 GB machine-wide.
4. **Content the web cannot use as shipped**: the Bink movies (1.9 GB) and the D3D ref shader caches (243 MB). Exclude or recook them; the publish compressor stores listed media as-is (`publish.compressIgnore`).
5. **Mods** ("must keep working"): the Mods panel sorts uploads by extension into one folder each (`mods.extToFolder`) and stores them in IndexedDB, and `FS.readdir` on main is wrapped to list them. The engine must enumerate and open them from wherever the table puts them; the user-directory layout for mods needs a decision.
6. **`publish-all`** additionally requires: a clean engine git repo named `engine-ut3` on the declared branch, the `wasm-perf` and `wasm` presets, a `vendor-engine --check` pass, zero comment-hygiene findings in the engine clone, and an E2E stamp line for `ut3`. None of this is needed for a local `yarn build` and serve.
7. **Two more generic lines to be aware of**: the `/System` chdir and the `/Bringing .* up for play/` hook (§0, §3.7).

