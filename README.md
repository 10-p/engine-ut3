# engine-ut3

Unreal Engine 3 (Epic's main line, build 3717, January 2008) carrying Unreal Tournament 3, being ported to Linux and
the web. The goal is the retail game (patch 2.1 with the Titan Pack) running from portable source, with published
mods loading as they are.

The repository holds source only. The game's content, Epic's source drops and the toolchain live beside it in the
work folder: `../ut3-assets` (the cooked game folder, `tools/cook.py`'s output), `../ut3-retail-binaries` (the retail
install's programs), `../ut3-mods`, `../epic-sources`, `../toolchains`.

- `BUILD.md`: how to build and run. `docs/CHEAT-COMMANDS.md`: test switches and position commands.
- `docs/FEATURES.md`: what the port adds (bloom, motion blur, tone mappers, shadows, field of view, HDR) and the
  console commands that drive it; the page serves it as `FEATURES.txt`.
- `docs/SOURCE-LAYOUT.md`: what was imported from Epic's drop and what was added.
- `docs/porting/PLAN.md`: the plan (steps 4 to 8). `docs/porting/LOG.md`: what each step found.
  `docs/porting/BLOCKERS.md`: what is open. `docs/porting/analysis/`: surveys for the web build, physics and the
  front end.
- `CLAUDE.md`: working rules.

## State

The script, the native class layouts, the package format and the shader classes are those of retail 2.1. The
retail game's own script packages, cooked maps, inis and shader cache load unmodified. Total conversions run as retail
runs them, from their own folder beside `UTGame` with `-mod=../<folder> -solomod` (`docs/FEATURES.md`).

| Build | What works |
|---|---|
| `windows` (Windows x86: the game and the editor; SDL 2 and OpenGL by default; Direct3D 9 and the Windows client for the editor and for comparison; PhysX 3.4) | The game, the editor and the A/B reference in one `UT3.exe`, as `windows-ref` below but on PhysX 3.4 (built from source for Windows: under wine, in a retail-mode tree of the cooked folder, every vehicle CTF map starts a six-player bot match, and the editor opens and draws Zstandard-compressed maps). Earlier, on the build without middleware that this preset replaces: under wine, in a retail-mode run tree: all 66 retail maps load and the 62 gameplay maps start a six-player bot match in the client on the null renderer and the null audio device; a dedicated server. `make` compiles every script package (retail's twelve plus `OnlineSubsystemPC`) with no errors, and the compiled bytecode equals retail's. |
| `windows-ref` (the A/B arm: `windows` on PhysX 2.7.2, binary SDK) | The game, the editor and the A/B reference in one `UT3.exe`. By default it is what the Linux build is: the SDL 2 client and the OpenGL renderer. `-d3d9` draws with Direct3D 9 on the same window, `-windrv` is the legacy stack (the Windows client and Direct3D 9) that the comparisons with retail's own `UT3.exe` run on. Under wine, frame for frame on a pinned view of DM-Deck: 0.08% of pixels differ from retail at the lowest quality bucket and at the highest with 4x multisampling on the GPU, on all three stacks; on a mod map 0.4% and 1.3%, all on animated items; in WAR-Serenity's forest (SpeedTree) 0.10%. It runs published mods from a user folder (game types, mutators, user-cooked maps whose materials it compiles on load, custom characters). The front end (main menu, Instant Action into a match with its HUD, Campaign to the first briefing) shows the same screens as retail's. What it plays (music, ambience, a player's shots and steps) measures as retail's does. The editor, `UT3.exe editor [map]`, is on wxWidgets 2.8.9 built from source and draws with Direct3D 9 in the Windows client's child windows: under wine it starts on retail's packages, loads a map, its views are dragged, Cascade and COLLADA import and export work. |
| `native64` (Linux x86-64) | The `native` game as a 64-bit program, on the same packages: bytecode keeps its 4-byte object slots and a 32-bit build's value sizes, so retail's script runs as it is and `make -full` writes the thirteen packages of a 32-bit build byte for byte (the GUID apart). On the null renderer, in a retail-mode tree of the cooked folder (81 maps): no map stops on an error, and every map that starts a bot match on the 32-bit build starts one; native class layouts pass the size check, the editor's classes included. The OpenGL renderer on the desktop's GPU: DM-Deck and VCTF-Suspense play at the lowest and the highest bucket with no OpenGL error, and the pinned view of DM-Deck is the 32-bit build's frame pixel for pixel at the lowest bucket (2.2% of pixels from our Direct3D build at the highest, as the 32-bit build). Not yet: the editor (`native-ed` is 32-bit). |
| `windows64` (Windows x86-64: SDL 2, OpenGL, PhysX 3.4; no Direct3D 9, so no editor) | The same game as a 64-bit Windows program, on the same packages. Under wine: `make -full` writes the thirteen packages of a 32-bit build byte for byte; native class layouts pass the size check, the editor's classes included; DM-Deck, VCTF-Suspense and WAR-Torlan start a bot match on the null renderer; shaders the shader caches lack are compiled by vkd3d, as on Linux, and the OpenGL renderer draws DM-Deck on wine's software renderer. Not yet: a whole-map census, the OpenGL renderer on a GPU. |
| `native-ed` (the Linux build with UnrealEd) | The editor on Linux: `UT3 editor [map]` on wxWidgets 3.1.5 for GTK 3 (which the build tree builds itself, `cmake/UT3Wx.cmake`), its views drawn by the OpenGL renderer in child windows of the SDL client. On the private X server and on the desktop's GPU: retail's maps load, views are dragged, a map is built by command, saved through the file dialog and played by the Linux game, and the editor leaves cleanly. |
| `native` (Linux i686, SDL 2 window and input, OpenGL) | Runs the retail game without wine. The OpenGL renderer (`UT3GLDrv`, OpenGL 3.3 core) draws from retail's Direct3D shader cache, every shader translated to GLSL; a program cache links the shader pairs a level needs while it loads. Every one of the 66 retail maps loads and the 62 gameplay maps play a bot match at the lowest and at the highest quality bucket with no OpenGL error (`tools/dev/map-census.sh`, `CENSUS_RENDER=1`); multisampling; SpeedTree trees; FaceFX faces (the 1.74 SDK from source plays retail's 1.71 data as retail's exe does). Retail's Bink movies (the startup logos, the loading screens with their text, the campaign's cinematics with their subtitles) on FFmpeg's decoders, the sound mixed as retail's player mixed it and the game's own sound silent while one plays, and movie textures (`TextureMovie`) on the same decoders; the same on Windows. Frame for frame on the pinned view of DM-Deck: on Mesa's software renderer 0.001% of pixels differ from our Direct3D build and 0.08% from retail's exe (lowest bucket); on an NVIDIA GPU at the highest bucket 0.13% and 0.18% once textures have streamed in. Window handling walked on a real desktop (borderless fullscreen by default, a window that can be sized, mouse look, focus changes). Sound through OpenAL Soft, measured against retail's. On the null renderer, without a display: the same census as `windows-min`, a dedicated server, the seven mods of the Windows mod check. `make` writes script packages byte for byte equal to the Windows build's; native class layouts pass the size check against retail's script. Physics is PhysX 3.4 from source behind the engine's PhysX 2 calls (`Source/NxCompat`): wheeled vehicles drive within a few per cent of the Windows build's on a recorded test, ragdolls run (`docs/porting/analysis/physx-layer.md`). Not yet: cloth and fluids, game controllers, compiling a mod's materials (the Windows build's cache is read). |
| `wasm` (WebAssembly, Emscripten) | Runs in a browser. The page build (`build-wasm/web`), hosted by the front end that hosts the sibling engines (a working copy with a `ut3` target, `../frontend`), in headless Chromium on the GPU: the main menu draws through the OpenGL renderer on WebGL 2, and DM-Deck plays a bot match with its HUD; the game's files are fetched from the server as they are first read; the native class size check passes on wasm32. Two pages play a match together over the front end's WebRTC data channels (`WebRTCDrv`): one hosts, the other joins from an invite, and the game's Join LAN Game list shows the games of the room. The campaign's cinematics play, as VP9 and Opus made from retail's movies, and the startup logos unless skipped; the loading movies play in the page's own video element, silent (the engine's thread returns no frame while a map loads), with the loading screen's text the engine draws for them, which goes with the movie. The sound is off while the tab is hidden. `UT3.js` is the same engine for Node (commandlets, a server). Memory is high (the host keeps whole packages, and the texture levels streaming may still copy are kept for read locks). |

Physics on Linux and in the browser runs on PhysX 3.4 behind the engine's PhysX 2 calls (`Source/NxCompat`) and is
certified against the retail game's PhysX 2.7.3: `tools/dev/certify-physics.py` compares single calls, every vehicle
driven by the player, a ragdoll, deaths, debris and the levels' props, and passes, with what PhysX 3.4 does otherwise
recorded at its measured size (`docs/porting/analysis/physx-layer.md`).

Not there yet: the online service (GameSpy is gone; the local subsystem stands in), shader compiling
without Direct3D's D3DX, the editor in a browser, the rest of the simple renderer for weak GPUs (`-SIMPLEGLRENDERER`
draws with simple shaders in an OpenGL ES session, WebGL 2 in a page; lens flares, shadows and post-processing are
missing there). `docs/porting/BLOCKERS.md` has
the list.

## Trademarks

Unreal Engine, Unreal Tournament 3 and related trademarks or copyrights are owned by Epic Games. This repository is
not affiliated with or endorsed by Epic Games. Do not use for commercial purposes.
