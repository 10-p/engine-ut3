# Porting log

What each step established. Newest last.

## Windows build with Clang (plan step 4, first half)

**Toolchain.** Clang 23 in Visual C++ mode with the Microsoft CRT/SDK from xwin builds the tree as 32-bit Windows
binaries that run under wine. Class sizes match the ones Epic's own January 2008 binary logs (Object 60, Actor 448,
ActorComponent 88, PrimitiveComponent 448).

**What the 2005-era code needed from a modern compiler** (each is a setting in `CMakeLists.txt` or a small edit):

| Symptom | Cause | Remedy |
|---|---|---|
| Windows headers refuse to compile | Clang's `/Zp4` cannot be raised by `#pragma pack(push,8)` | force-include `#pragma pack(4)` instead |
| Crash in `free` soon after start | C++14 sized `operator delete` goes to the CRT, bypassing the engine's allocator | `/Zc:sizedDealloc-` |
| Crash in `UStruct::IsChildOf` and the like | the engine calls methods on null and tests `this` | `-fno-delete-null-pointer-checks` |
| Heap corruption when a package is loaded over classes in memory | `UArrayProperty::DestroyValue` calls `~FArray` in place and reads the nulled pointer again; Clang removes stores a destructor makes | `-fno-lifetime-dse` |
| Stack overflow in the script compiler | Epic links with a 3 MB stack | `/STACK:3145728,3145728` |
| Script compiler reads past a constant's text | latent bug: the tokenizer looks one character ahead of a named constant's terminator | bound the read (`UnScrCom.cpp`) |
| Inline assembly returning through `eax` | not valid for Clang | intrinsics beside it (`appTrunc`, `appRound`, `appFloor`, `appFloorLog2`, CPUID) |
| Friend declarations with default arguments, private `operator delete`, missing template forward declaration, leaked loop variables | accepted by Visual C++ 2005 only | local edits |

**Trimming.** The Windows executable no longer needs UnrealEd, wxWidgets, Collada, D3DX, nvDXT, PhysX, FaceFX, ATL.
The Editor package remains as commandlets (script compiler, cooker). One header of Epic's is missing from the drop
(`IpDrv/Inc/DebugServerDefs.h`) and was written anew.

**Shaders without a compiler.** A build with no shader compiler for its platform does not try to compile: global
shaders are not verified and a material keeps the shader map its cache holds (`ShaderCompilerAvailable`).

**Gates met (wine, headless, `windows-min`).**
- `UT3.com make`: all script packages compile against the retail content, 0 errors, 0 warnings. The packages equal
  the ones Epic's binary writes, apart from a few bytes of path strings.
- `ExampleGame.com make`, then `ExampleGame.com server ExampleEntry -nosound`: the map loads, the world comes up,
  the server runs on the null renderer.

**The reference build (`windows-ref`).** Direct3D 9 and PhysX, both binary-only, on the same toolchain.

| Finding | What it meant |
|---|---|
| No drop has the August 2007 D3DX headers the engine asks for (`d3dx9_35`) | October 2006 headers with the SDK version set to 35; import library made from a `.def`; the DLL comes from the retail game's DirectX redistributable |
| Shader caches are keyed on a CRC of the `.usf` text | the import had turned CRLF into LF and all 4,756 shaders of Epic's cache counted as stale (34 s of recompiling at start); `.usf` files are now byte for byte and the cache loads as it is (1.3 s) |
| A game client asked for the `UnrealEd` script package | the launcher's package lists now name only editor packages this build has |
| Run trees linked whole content folders | the engine saved a local shader cache through the link into the read-only drop (removed); content folders are now trees of per-file links |
| PhysX: the 2.7.2 SDK (2007 drop) does not fit the 2.7.3 core DLL (2008 drop, retail) | with the version number forced, `NxQuickLoad` crashes and `createHeightField` fails; the reference runs 2.7.2 throughout, with the stand-alone loader DLL of the 2008 drop, delay-loaded as in Epic's projects |
| `Nxd` (double-buffered scenes) exists only for PhysX 2.8 | switched off, the path the consoles use |
| A full script build put `UTUIDataStore_Content` in a header of its own | `native(inherit)` took the header name of an Engine parent compiled in the same run; a parent loaded from disk has none. The compiler now uses the package default when the parent is in another package, which is what Epic's executable writes |

**Null audio.** `NullAudio.NullAudioDevice` plays nothing and keeps time: a sound ends, loops and notifies when
it would on a real device, so script that waits for sounds behaves the same without audio output. The Windows
client asks `appCreateAudioDevice` for its device: the configured class, or the null device when that class is not
in the build or fails to start (logged). `-nosound` still means no device at all.

**A/B.** `tools/dev/mkrun.sh epic-ref epic` builds a run tree around Epic's prebuilt January 2008 executables;
`tools/dev/ab-client.sh` runs one command line on both sides and compares logs and frames.

**Gates met (wine, headless, `windows-ref`).**
- `ExampleGame.com make`: 0 errors. Every package has Epic's name, import and export tables and equal export sizes,
  apart from a few source-text buffers that differ by line ends.
- `ExampleEntry` through Direct3D 9 (wined3d): 0.04% of pixels differ from Epic's executable. The logs differ in
  what the trimming removed (FaceFX start-up, editor key bindings, UnrealEd's objects and its 3 shader types).
- `PhysTest`: the PhysX scene is created, convex hulls, per-triangle meshes and the terrain height field are cooked
  and the objects simulate; 0.9% of pixels differ, all on physics objects.
- `UT3.com make` from an empty tree on `windows-min`: 0 errors, 0 warnings. `UTGame.u` has Epic's 35,011 exports
  with equal sizes except 25 source-text buffers (line ends); `UTGameContent.u` is equal throughout.

## Retail 2.1 script and class layout (plan step 5, first half)

**What the UT3 branch is.** Retail was built from a branch that left Epic's main line between two drops we hold:
build 3127 (`ue3-2007-03-main-3127`) and build 3717 (this tree's origin). For each class the retail script equals
one of the two or lies between them; of 941 native Engine classes, 684 equal build 3717 and 122 are nearer to
build 3127. So both drops are donors, and what the main line added after the branch point has to go.

**Bytecode (5a).** `tools/dev/ucode.py` reads classes, states, functions and structs of a package without the
engine and walks their bytecode. With one-byte variable sizes every script decodes: 21,855 in retail packages
(maps included, saved by builds 3487 to 3809) and 8,207 in the mod corpus, 0 failures.

**The script compiler as the UT3 branch has it (5b).**

| Difference from this tree | Found by | Now |
|---|---|---|
| A variable size in bytecode is one byte (main: two) | retail scripts only decode that way | `VariableSizeType` is `BYTE` |
| Properties are grouped as in early 2007: transient and non-transient apart, arrays of bytes and bools placed with the bytes and bools, nothing moved past a noexport property (a native interface's table pointer included) | 18 retail classes whose property order no other rule gives | `GroupProperty` follows build 3127 |
| Function specifier `demorecording` (flag `0x02000000`): replicated into demo recordings only | six retail functions | parsed; recorded and played back by the demo driver, not run by the game that calls one |
| The macro character inside a string is text (`"`k"`, `Asc("`")`) | retail script | as the later main line does |
| A number literal is an int; 255 in a byte context stays an int that is cast | retail bytecode | as build 3127 |

`make -headersonly` writes every package's native headers in one run without touching defaults;
`make -dumplayout` logs the property chains. `tools/dev/layout-diff.py` compares them with the retail packages:
of about 15,700 classes, structs, states and functions, **none differs** in properties, their order, type, array
size or flags. `tools/dev/ucode.py diff` compares compiled bytecode function by function.

**The script tree (5c)** is Epic's published `UT3ScriptSource_1.5` with the `cpptext` blocks the release
stripped, put back from the drops by `tools/dev/merge-ut3-script.py` (1,261 blocks; the particle base classes
take theirs from build 3127). The include files (`.uci`) were never published: the three stat macros and 71
online constants retail adds were read out of retail `UTGame.u`. The merge is a one-time step; the blocks are
edited in the tree since.

**The C++ on the retail layout (5d).**

| Area | What was done |
|---|---|
| Containers | `TMap`, `TMultiMap` and `TLookupMap` have the 20 bytes retail script gives them (`Core/Inc/MapPairs.h`: pairs in an array in insertion order plus a hash, as the UT3 branch stores them, behind the main line's `TMap` code); `TDynamicMap` is build 3127's |
| Package version | the engine saves version 512, cooked version 57, as retail; main-line packages up to 530 still load |
| Main-line features retail lacks | removed: ambient occlusion, fluid surfaces, fractured static meshes, SH lights, path constraints and goal evaluators, mantle markers, spawn modules and per-module LOD flags of particles, material diffuse power, automated map testing, the refined modulated shadows (off) |
| State retail has no member for | kept outside the object: a material's editor parameter list, the connection of a player controller waiting to be swapped, the map GUID of a pending client travel |
| Particles, cover links | the logic of build 3127, whose script retail equals there; retail packages confirm the LOD model (24,287 retail emitters scanned) |
| `UIDynamicFieldProvider` | collection values are a multimap per field, the format in retail packages (the main line changed it without a version) |
| Natives only retail declares | `UT3CoreNatives.cpp`, `UT3EngineNatives.cpp`, `UT3GameNatives.cpp`: written from the script declarations and their use; `ScriptedTexture` is Epic's from the 2009 main line |
| Hand-declared classes | follow retail too (`USkeletalMesh::StartDisplayBoneName`, two component flags removed) |

`make` compiles all of retail's packages (and `OnlineSubsystemPC`, `UT3Gold`, `UWeb`, `UT3GoldGame`, `WebAdmin`)
with 0 errors. The bytecode of every function in the twelve packages equals retail's, except eight structs of
`UTGameContent` that retail compiled against older game code. The launcher checks every native class size
against the script at start (`CHECK_NATIVE_CLASS_SIZES`): no mismatch with retail's own `.u` files loaded.

## Retail packages, shader cache and rendering (plan step 5, second half)

**Loading the retail game unmodified (5e).** A run tree in retail mode (`mkrun.sh --retail`) is the game as
installed. What it took:

| Finding | Now |
|---|---|
| Retail maps embed `UTGameContent` objects (forced exports): the loose loader cannot open them | cooked games load seek-free; a game folder with `CookedPC/Core.u` does so without a switch |
| Retail's inis ask for `OnlineSubsystemGameSpy`, which no longer exists as a service or SDK | the engine falls back to `OnlineSubsystemPC` (local profiles, LAN), registered for UT3 when GameSpy is not built |
| `UWeb.InternetLink`, `TcpLink`, `WebRequest`, `WebResponse` are native in retail's `UWeb.u` | written after the 2011 main line's on this tree's sockets; layouts checked against retail's exe |
| Retail's `Base*.ini` (map lists, vote settings) | adopted |
| `new UFoo()` zeroes a UObject after the allocator filled it in (Clang, not Visual C++ 2005) when the class declares no constructor | no parentheses on such expressions; the async-loading reference holder had no class and stopped the first garbage collection in a client |

**The shader cache (5h).** Retail's `RefShaderCache-PC-D3D-SM3` holds 27,892 compiled shaders for 2,950
materials. A cached shader is used when the CRC of its source equals the stored one and its class reads back
exactly the bytes its class in retail's engine wrote.

| Finding | Now |
|---|---|
| The UT3 branch's source CRC is the xor of the CRCs of the shader file and each file it includes (the main line chains one CRC) | `GetShaderFileCRC` does that; with retail's `.usf` files every stored CRC matches |
| Material pixel shaders: one `WorldProjectionInvMatrix` parameter (main line: `InvViewProjectionMatrix` and `ViewProjectionMatrix`) | as retail |
| Fog volume shaders: no `StartDistance` parameter | as retail |
| Shader types retail's cache has none of that this engine would want for every lit material (mesh attenuation of the refined modulated shadows) | not cached, so cached material shader maps are complete |
| `GPixelFormats` had a row for the main line's `PF_G16R16F_FILTER`, shifting every later format | removed; size checked at compile time |

`tools/dev/shadercache.py sig` names the bindings each shader class stored, from the constant table in the
bytecode; that is how retail's parameter lists and their order were read. All 27,892 shaders load; no cached
material is incomplete.

**Running.** In retail mode, under wine:

- `windows-min`: a six-player bot match on DM-Deck in the client (null renderer); characters are built
  (custom character merge, portraits), bots fight; one script warning (`PhysicsAssetInstance`, no physics in this
  build).
- `windows-ref`: the same through Direct3D 9 with PhysX.
- Retail's own `UT3.exe` runs under the same wine as the A/B reference, from a link tree with Valve's original
  `steam_api.dll` (the install keeps it as `.bak`; with the replacement library the exe stops on a pure virtual
  call a few seconds in).
- Pinned, paused views (spectator, no bots, HUD off), ours against retail, at quality bucket 1 and bucket 5
  (multisampling off): DM-Deck 0.004% and 0.05% of pixels differ; the mod map DM-CBP3-Radiant 0.39% and 1.3%, all
  on animated items (light shafts, pickups, lava). Two frames of one exe differ by 0.8% there.
- With 4x multisampling retail's exe draws black under wine's software GL, so that setting is not compared yet.
- The front end comes up on the same screen in both (the CD key prompt over the menu scene).

**Script VM (5f).** The nine test commandlets of retail's `UnrealScriptTest.u` print the same under retail's exe
and ours (`tools/dev/script-vm-diff.sh`).

**Map census (5g).** `tools/dev/map-census.sh`: every one of the 66 retail maps (Titan Pack included) loads in the
client on the null renderer with no crash; the 62 gameplay maps start a six-player bot match. Script warnings are
few and the same on every map (no friends list without the online service; `PhysicsAssetInstance` in the build
without physics). The four others are the credits, entry, front-end and mission-selection maps.

**Mods (5i).** Installed as their readmes say into a user folder (`tools/dev/mod-install.sh`, `-USERDIR=`), from
the unmodified corpus:

| Mod | What it exercises | Result |
|---|---|---|
| WarfarePlus | script-only game mode, compiled by patch 1.2 | game class loads, match starts on WAR-Torlan |
| Excessive | mutator with 80 classes over the stock weapons, own content | match starts |
| DM-CBP3-Radiant | user-cooked map, 16 own materials, no shader cache | materials compile on load and are saved to a local shader cache; frames equal retail's |
| DM-CBP3-Suraj | map with an embedded custom pickup class | 26 materials compile, match starts |
| Domination (CBP3 vol. 3) | game type installed into the game folder, own UI package | game class loads, match starts on a CDOM map, 31 materials compile |
| Jailbreak | 128 classes, custom Kismet, loose maps, nine localizations | game class loads, match starts; ini and localization files merged as under retail |
| Spartan pack | custom characters with their own family classes | bots built from the pack's characters, as under retail |

What retail does for mods that this tree did not:

| Finding | Now |
|---|---|
| The material translator filled the main line's shader template: retail's has no diffuse power slot and no world position input | generated code fits retail's `MaterialTemplate.usf`; mod materials compile |
| On PC retail takes every ini and `.int` a mod ships under `Published/CookedPC`; the rule that rejected them is the consoles' | accepted |
| After merging a mod's ini retail's classes have the new values (the character roster) | classes and per-object-config objects named in the merged files read their config again |
| `UTCustomChar_Data.ModFamilies` (retail script): mod family classes join the list on the first lookup | implemented in `FindFamilyInfo` |
| Under wine, retail's exe needs the native `d3dx9_35.dll` beside it to compile mod materials | `mkrun.sh --retail-exe` puts it there |

**Test conveniences** (as in engine-uc2): `-ini:<File>:[<Section>]:<Key>=<Value>`, `TELEPORT`, `WHEREAMI`,
`-USERDIR=`; see `docs/CHEAT-COMMANDS.md`.

## Front end, HUD and campaign start against retail

`tools/dev/ui-walk.sh` plays the same scripted walk (keys, clicks, named screenshots) on retail's exe and on ours.

| Walk | Result |
|---|---|
| First screens of a fresh profile | retail: key prompt, low-spec warning, login screen; ours: low-spec warning, main menu (no key, no login: see below) |
| Main menu, Instant Action, game mode, map, settings, Start Game | the same screens, lists and previews; Titan Pack modes and maps listed on both |
| Loading screen, waiting HUD, playing HUD, mid-game scoreboard | the same: health, ammo, score, crosshair, weapon bar |
| Campaign, New Campaign, options, first mission briefing | the same, to "Begin Mission" on the Rising Sun briefing |

What it took:

| Finding | Now |
|---|---|
| Retail's main menu opens the key prompt until the account interface says the product key is valid; that interface is GameSpy's | `OnlineSubsystemPC` implements `OnlineAccountInterface`: no service, nothing to check, the key is valid. Retail's exe gets the real key typed once per tree by `walks/retail-key.walk` from a private file |
| Text inside a scroll frame (every message box) was not drawn: the canvas wrote its mask into the stencil buffer with the back buffer bound, which does not go with the scene depth buffer | the mask is drawn against the scene colour surface and the canvas target restored, as the later main line does |
| A message box laid itself out once, before its message label had a size | it is placed again while retail's script flag `bRepositionButtons` is set, until the labels' sizes settle |
| A scroll frame showed a scrollbar when content and frame were equal: the two sizes come out a few millionths of a pixel apart, either way (retail, built with Visual C++ 2005's x87 code, lands on "equal") | a scrollbar needs content larger by more than a hundredth of a pixel |
| No crosshair and no weapon bar: retail's script applies the profile's settings only when `UTPlayerController.IsEpicInternal()` says yes, and retail's exe applies them | the native answers yes |
| Retail-mode trees lacked `TitanPack.ini` and `DLC_MapInfo.ini` | `mkrun.sh --retail` copies every ini of the install |

Differences that remain, all from running without GameSpy: no login screen (the local subsystem always has a local
player, where retail starts signed out and offers "Play Offline"), the wording of the offline notice, the profile
name shown ("Player1" for "Player [Offline]").

**Frame-for-frame comparison.** `tools/dev/ab-frames.sh` runs both exes in Epic's benchmark mode with every frame
dumped (`-benchmark -dumpmovie -seconds=N`): a fixed time step and frames taken from the back buffer, so frame K is
the same moment on both sides, on the private X server or on the real GPU. DM-Deck, pinned view: 0.08% of pixels
differ at the lowest bucket (software renderer, from the second second on) and 0.08% at the highest bucket with 4x
multisampling on the machine's GPU (frames 30, 60 and 90). Under wine's software renderer retail's exe draws black
with multisampling; on the GPU it does not. Frame dumping is slow on the GPU (about a third of a frame per second
on either exe), which only costs time.

## Linux build (plan step 6)

**Toolchain.** The same Clang, as a 32-bit Linux compiler (`cmake --preset native`, `-m32`, the system's multilib
runtime). 32-bit keeps pointers, class layouts and bytecode assumptions those of the Windows build and of wasm32.
The whole tree compiles and links: `build-native/Binaries/UT3` and `ExampleGame`, with the editor commandlets.

**A 16-bit `TCHAR`.** Epic's Unix layer was written for `wchar_t`, which is 32-bit on Linux. The data is not: script
strings, names and package strings are UTF-16, compiled shaders are keyed on a CRC over the bytes of `TCHAR`
strings, and string serialization writes `TCHAR`s as they are. So `TCHAR` is `char16_t` (`TEXT("x")` is `u"x"`),
and the C library's wide functions, which take `wchar_t`, are replaced by the engine's own in
`Core/Inc/UnTChar16.h` (length, copy, compare, search, case, number conversion, printf, scanf), unit-tested apart
from the engine. The printf follows Microsoft's library, which the engine's format strings are written for: `%s`
is a `TCHAR` string, `%S` and `%hs` a `char` string, `%I64d` a 64-bit integer. Text for the system (paths, the
console) goes out as UTF-8.

**What the code needed.**

| Finding | Now |
|---|---|
| String literals passed as `TCHAR*` (a `char16_t` literal is const) | const-correct signatures (`GetOpCodeName`, `DescribeCommand`, native class names) |
| Templates calling members of a dependent base without `this->` | `this->` (`Array.h`, `UnArchive.h`) |
| Windows-only sources compiled everywhere | CMake picks the platform's files per package (Core, IpDrv sockets, the script debugger, the launcher's crash dump) |
| zlib is K&R C; the compiler's default is C23 | `Thirdparty/` builds as C99 |
| The launcher gave commandlets an editor engine, recognised `make` and loaded console support modules only when `_WINDOWS` | every desktop system |
| Generated headers carried the property alignment of the compiler (4 for Visual C++, 8 otherwise), so the Linux script compiler wanted to rewrite all 41 | 4 on every desktop build |
| A missing file hash was a fatal error on Unix | as on Windows: only where hashes are verified |
| `appSeconds` was the wall clock since 1970: stored in a `FLOAT`, as game code does, it is off by up to two minutes | the monotonic clock with the offset Windows adds |
| Compatibility levels (`AppCompatBucket1..5` in `UTCompat.ini`, `-CompatScale=`) existed on Windows only. The packages are cooked for them: the top mips of textures are stripped to the highest bucket's sizes, and without a bucket texture streaming asks for a mip that is not there | the compatibility ini and the level code are built on every desktop system; where there is no hardware database the level is 5, the one the cooker uses |
| The game's inis name `WinDrv.WindowsClient` | the engine takes the client class that is in the build (`SDL2Drv.SDL2Client`) and says so, as it does for the online subsystem and the audio device |

**The client: `SDL2Drv`.** Window, keyboard and mouse on SDL 2, written after Epic's SDL 1.2 `SDLDrv` and the
behaviour of `WinDrv`: key names follow the character a key produces, the mouse moves the UI cursor by position
and steers by relative movement while no cursor is shown, mouse capture and lock follow the same rules, focus
loss releases what is held and pauses. With no display it starts SDL's dummy video driver, which is how headless
runs and the null renderer go together. No game controllers yet. A renderer that needs its own kind of window
sets `GSDL2WindowFlags` (step 7).

**Gates met (no wine, no display).**

- `UT3 make -full` compiles the 13 script packages with 0 errors; every package is byte for byte the one the
  Windows build writes, apart from the package GUID.
- The native class size check passes at start with retail's script packages loaded: C++ layouts under Clang's
  Linux ABI equal the script's.
- A dedicated server and the client load retail's inis, script packages, shader cache (27,892 shaders) and maps.
- Map census (`tools/dev/map-census.sh ut3-retail-linux 60`): all 66 maps load in the client, the same 62 start a
  six-player bot match, none stops on an error. Per map the counts of warnings and errors equal the Windows
  census; the count of script warnings differs by a few on 13 maps (a bot dies inside the window or not: the
  `PhysicsAssetInstance` warning of the build without physics).
- Mods, the seven of the Windows check, from the same files (user folder with `-USERDIR=../User`, Jailbreak and
  Domination in the game folder): WarfarePlus, Excessive, Radiant, Suraj, Domination and Jailbreak load their
  classes and start their matches; bots are built from the Spartan pack's families. Mod materials take their
  shaders from the local shader cache the Windows reference wrote; nothing compiles shaders on Linux yet.

Two things only the Linux runs showed: `timeout` delivers its stop signal twice (to the process, then to its
group), which Epic's handler read as "the user insists" and aborted from whatever thread took the signal; a repeat
within five seconds is now the same request. And `-USERDIR=` with the `Published` mapping existed in the Windows
file manager only.

## Drivers on Linux (plan step 7)

**Audio.** `ALAudio` starts on OpenAL Soft (`libopenal.so.1`, loaded at run time as on Windows) with its EFX
effects; a bot match runs with the device active on OpenAL Soft's null backend. The configured device name
("Generic Software") is the Windows library's: when a library does not know it, the default device is opened.
What comes out of the speakers has not been compared with Windows yet.

**What the cached shaders are made of.** `tools/dev/sm3census.py` walks the Direct3D 9 bytecode of every shader
in a cache. Retail's 27,892 (1,108 vertex, 26,784 pixel) are all shader model 3.0 and use a small part of it:

| | Vertex shaders | Pixel shaders |
|---|---|---|
| Opcodes | 21: `mad mul dp3 mov add dp4 exp rcp nrm rsq max slt lrp frc mova sge log sincos min`, `dcl`, `def` | 34: those arithmetic ones plus `pow dp2add cmp abs dsx dsy`, `texld` (also projected), `texldl`, `texkill`, `rep`/`endrep` with integer constants (38 shaders), `ifc`/`else`/`endif` (39 shaders) |
| Longest | 203 instructions | 332 instructions |
| Constants | float registers up to c250; indexed by `a0` in 633 shaders (skinning) | float registers up to c43; no bool constants |
| Inputs | POSITION, NORMAL, TANGENT, BINORMAL, BLENDWEIGHT, BLENDINDICES, COLOR0-1, TEXCOORD0-7 | TEXCOORD0-7, COLOR0-1; `vFace` in 825 shaders; no `vPos` |
| Outputs | POSITION, TEXCOORD0-7, COLOR0-1, many written through partial masks | one colour target; depth in 124 shaders |
| Samplers | none | s0 to s15, 2D and cube only |
| Not used at all | `loop`, `call`, `label`, predicates, `texldd`, `texldb`, volume textures, multiple render targets | |

The local shader cache the Windows reference wrote for the mods (1,547 shaders) stays inside the same set. A
translator from this bytecode to GLSL has that much to cover, and no more.

**The translator (`UT3GLDrv/Src/D3D9ToGLSL.cpp`).** Epic's later `OpenGLDrv` has a bytecode converter, but it runs
offline in the shader compiler for a shader platform of its own, writes compatibility-profile GLSL 1.20 and leaves
Direct3D's conventions to changed shader sources and matrices. Here the retail bytecode has to run as it is, so
the translator is ours and runs when a shader is created: register for register (temporaries become locals, the
float registers one uniform array per stage, `a0` an integer vector, constants defined in the code stay local,
samplers keep their register numbers as texture units), GLSL 3.30 core or GLSL ES 3.00 from the same code. What
Direct3D does differently is put back in two places only: the end of every vertex shader (y turned over, half a
pixel of the viewport added, depth from 0..w to -w..w) and the end of every pixel shader (the alpha test, which
OpenGL's core profile has no state for). `tools/dev/glslcheck` translates, compiles and links all 29,439 shaders
of retail's cache and the mods' cache: no failure on NVIDIA and on Mesa, in either dialect.

**The renderer (`UT3GLDrv`).** The RHI method list on OpenGL 3.3 core, file for file after `D3D9Drv`. Decisions:

| | |
|---|---|
| Render targets keep Direct3D's row order | since vertex shaders turn y over, row 0 of every target is its top row: viewport, scissor, resolve rectangles, read-back and texture data take Direct3D's numbers unchanged, cube faces included. The finished frame is drawn into a texture and turned over once, in the blit that shows it. Front faces: what Direct3D calls clockwise |
| Shader registers are device state | kept in two arrays and given to the program that draws; a program is the pair of a vertex and a pixel shader, linked on first use (the vertex shader declares the varyings its pixel shader reads) |
| Samplers | sampler objects; a format's missing channels read 1 as in Direct3D (texture swizzle); sRGB is a property of the texture |
| The context | has a hidden window of its own; a viewport's window gets it when a frame is shown there. It belongs to the thread that renders: the rendering thread takes and gives it through two hooks |
| Not supported, and the engine told so | hardware PCF, Fetch4, depth textures, instancing: the engine uses its other variants, which retail's cache holds |

**What the first frames showed.**

| Finding | Now |
|---|---|
| Black frames, 299 of 372 draw calls skipped: global shaders had no RHI objects. A build without a shader compiler returned from `VerifyGlobalShaders` before the global shader map was initialized, which the null renderer never noticed | the map is initialized in either case |
| At the highest bucket lit floors came out blue or dark, differently on every run, on NVIDIA only | texture streaming builds a new texture by filling its small levels first and its large ones when their data arrives; the driver dropped levels given before their base level. Every level now gets its storage when the texture is created |
| Streamed levels of some textures stayed blurred | the Unix asynchronous reader opened file names with backslashes as they were |
| The context was made for the game's window, which goes before the renderer | a window of its own |

**Frames against Direct3D** (`tools/dev/gl-frames.sh`, the pinned view of DM-Deck, 1024x768):

| Driver, bucket | against our Direct3D build | against retail's exe |
|---|---|---|
| Mesa llvmpipe, 1 | 0.001% of pixels, mean 0.000 | 0.077% |
| NVIDIA, 1 | 1.29% (texture filtering at grazing angles) | 1.36% |
| NVIDIA, 5, after streaming (frame 240) | 0.13% | 0.18% |

The Direct3D frames were drawn by wine's software renderer; on the same kind of rasterizer the OpenGL renderer
gives the same pixels. A bot match with its HUD, the front end's main menu and the mod map DM-CBP3-Radiant (its
materials from the local shader cache the Windows build wrote) draw as they should, by eye.

**The drivers, second pass.** What the first pass left open, and what closing it found.

| Finding | Now |
|---|---|
| `appSleep(0)` slept 10 ms on Unix. It is what the engine's polling loops wait with (the rendering thread for commands, the frame limiter, a streaming flush); on Windows `Sleep(0)` comes straight back | the shortest real sleep (50 microseconds). The front end comes up in 5 to 7 s instead of 25; a viewport resize, which flushes texture streaming first, takes 0.3 s instead of 13 |
| A crash at exit, only when something was logged: the static destructor of `GSceneRenderTargets` calls into the renderer after the log is gone (the engine never calls `RHIExit`; the renderer lives through static destruction) | the renderer's tracing and checking look for the log first |
| The first draw of every shader pair stalled the frame (compile and link: 190 pairs in 4.4 s on NVIDIA, the longest 87 ms) | a program cache in `<game>/GLCache`: `ProgramPairs.bin` lists which vertex shader was drawn with which pixel shader (hashes of the bytecode: portable, and shipped), so pairs are linked when the second shader of a pair is created, at level load; `ProgramBinaries.bin` keeps the driver's linked programs (259 programs load in 0.11 s). With both, no stall is left for a known pair. `-noglcache` turns it off |
| Multisampling was ignored | surfaces made with `TargetSurfCreate_Multisample` are multisample renderbuffers (`MaxMultisamples`, capped by the driver), resolved by a blit when copied to their texture; `-nomsaa`. Against the single-sample reference the pinned view differs on edges only (2.2% of pixels at 4x) |
| `FFileManagerUnix::InternalMove` returned failure for success, so `Move` tried again and logged an error each time | fixed |

**One client and one renderer on every desktop system.** `SDL2Drv` and `UT3GLDrv` build into `windows-ref` and are
its default; the launcher picks them unless a switch asks otherwise:

| Switch | Client | Renderer | Use |
|---|---|---|---|
| (none) | SDL 2 | OpenGL | the default, as on Linux |
| `-d3d9` | SDL 2 | Direct3D 9, on the SDL window's `HWND` | Direct3D with the new client |
| `-windrv` | WinDrv | Direct3D 9 | the legacy stack: the reference of `ab-frames.sh` |

Frames of the pinned DM-Deck view under wine: `-d3d9` equals the legacy stack pixel for pixel, OpenGL on Mesa's
software renderer differs from it in 0.000% of pixels, and all three differ from retail's exe in 0.077%.

**Window handling** (`tools/dev/ui-walk.sh` on the real desktop: KDE, a Wayland session, the game on XWayland).

| Finding | Now |
|---|---|
| A Wayland session takes no input from `xdotool` (and KDE answers its attempt with a "Remote Control" permission prompt, which was left unanswered) | `tools/dev/uinject`: a virtual keyboard and mouse through `/dev/uinput`, driven by the walk only while the game's window has the keyboard; screenshots from the desktop's own tool |
| Fullscreen changed the display mode and stretched a 4:3 frame over the screen | fullscreen is borderless by default, as in `engine-uc2` and `engine-ut2004`: the window over its display at the display's resolution, the game at that size, the saved resolution (the window's) untouched. `[SDL2Drv.SDL2Client] BorderlessFullscreen=False` or `-exclusivefullscreen` gives a display mode of the game's own. The renderer is told "window" for a borderless one, so Direct3D 9 on the SDL window gets it too |
| The window came back from fullscreen lower by the height of its title, more each time | SDL 2 on X11 places it with the borders of a fullscreen window (none) in mind; it is told a place that allows for them |
| After Alt+Tab with nowhere to go, Alt stayed down: the switcher takes the keyboard and its key-ups are never reported | all keys are let go when the window manager hands the keyboard back |
| The window had one size | it can be sized; the viewport follows when the size has rested for a quarter of a second, and meanwhile (and whenever window and frame differ) the frame is fitted into the window in its own shape, the mouse mapped the same way |
| Holding the pointer in the window (`SDL_SetWindowGrab`) can wait seconds on X11 while a window changes state | only where it is wanted (exclusive fullscreen, or the game asks); relative mode holds the pointer by itself |

Walked and working: menu keys and clicks windowed and borderless, mouse look and walking in a match, focus lost
to another window and back, the window switcher, two fullscreen round trips (the window returns to its place), a
window sized to 1280x720, exclusive fullscreen; the same borderless walk with the Windows build under wine, with
OpenGL and with Direct3D 9.

**Audio against retail** (`tools/dev/audio-capture.sh`, `audio-compare.py`): every side plays into OpenAL Soft's
wave writer (retail's exe and our Windows build under wine with OpenAL Soft's DLL in place of Creative's router),
stereo, 44.1 kHz, and the recordings are slid against each other and compared.

| Scene | Sides | Loudness curve | Level | Octave bands | Waveform |
|---|---|---|---|---|---|
| Front end (music, ambience) | retail, Linux | 0.982 | +0.5 dB | within 1.5 dB | 0.47 |
| | retail, Windows | 0.986 | +1.2 dB | within 3.4 dB (17 s) | 0.32 |
| | retail, retail again | 0.968 | 0.0 dB | within 2.1 dB | 0.49 |
| | Linux, Linux again | 0.987 | -0.7 dB | within 1.8 dB | 0.98 |
| DM-Deck, a pinned spot | retail, Windows | 0.995 | +0.4 dB | within 2.3 dB | 0.53 |
| | retail, Linux | 0.989 | +0.2 dB | within 2.0 dB, 16 kHz +4.0 | 0.53 |
| | Windows, Linux | 0.991 | -0.4 dB | within 1.7 dB | 0.89 |

Retail does not repeat its own waveform (its layers start at slightly different moments from run to run), so
the first three measures are the ones that count, and ours sit inside retail's own spread. A walk with the sounds
a player makes (spawn, three shots at a pinned spot inside a reverb volume, steps, a jump, a shot) gives the same
events at the same moments and levels on Linux, on our Windows build and on retail, with one exception that is
not audio: through the Windows client under wine about half the clicks start the fire sound twice in one tick,
retail's exe and ours alike. `tools/dev/altrace` (an `OpenAL32.dll` that logs EFX calls and forwards to OpenAL
Soft) shows retail's exe setting the same reverb values as ours for that volume: density 1, diffusion 1, gain
0.5, decay 2.7 s, slot gain 0.2 (the volume's `Volume`).

**The rendering census** (`tools/dev/map-census.sh` with `CENSUS_RENDER=1`: a six-player bot match for 40 seconds
on every map, OpenGL on the NVIDIA GPU, `-glcheck`):

| Bucket | Maps loaded | Bot matches started | Crashes | OpenGL errors |
|---|---|---|---|---|
| 5 (highest) | 66 | 62 of the 62 gameplay maps | 0 | 0 |
| 1 (lowest) | 66 | 62 | 0 | 0 |

The four maps without a match are the front end, the entry map, the mission selection and the credits. Two maps
(WAR-Serenity, CTF-Nanoblack) get notes from `-glcheck` about a 512x512 DXT1 texture unlocked with a third of its
bytes never written (the engine fills part of it; what it leaves is zero here). The program pair list grew to
4,108 pairs over the two passes; that file ships.

**SpeedTree.** The engine's tree code was compiled out for want of the SDK; the runtime's source (4.1) is public in
a repository and builds on every target (`Thirdparty/SpeedTree`, whose README has the licence question). Two
things had to be found before Linux drew retail's trees: the library byte-swapped tree data because the C library
defines `BIG_ENDIAN` on every machine, and it grows trees with `rand()`, which must be Visual C++'s generator.
WAR-Serenity's forest, pinned view, bucket 5: our Direct3D build against retail 0.10% of pixels; OpenGL in the
Windows build against Direct3D 0.15%; OpenGL on Linux the same picture with speckle where the wind moves trunks
and canopy (14%: the wind's phase is not the same number on both systems).

**The web build, first milestone** (plan step 8; `analysis/web-build-survey.md` is the recipe taken from
engine-uc2). Every package compiles with Emscripten after a handful of changes, and runs under Node.

| Question | Answer |
|---|---|
| wasm32 aligns 8-byte scalars to 8, the script's layouts want 4 | the engine's own `QWORD`, `SQWORD` and `DOUBLE` are typedefs with 4-byte alignment on the web. Every struct made of them comes out as on i386 and under Visual C++ `/Zp4`, the C library's structs are not touched, and nothing is packed by pragma. The native class size check passes on wasm32 |
| Exceptions | WebAssembly's own (`-fwasm-exceptions`): this build has no Asyncify for them to clash with |
| The main loop | still the blocking loop under Node. In a browser the engine's thread must return to its event loop once a frame; the plan is a callback loop there, not Asyncify (the front end does not require Asyncify) |
| Threads | `main()` on a thread (`PROXY_TO_PTHREAD`), as in a browser; the log's master thread and the end of the process had to follow |
| Speed under Node | slow to load (every file call of the engine's thread is relayed to Node's first thread); it is a test host only |

Under Node: the class size check passes, `UnrealScriptTest.TestCommandlet` runs to success and exits 0, a
dedicated server loads DM-Deck, starts the match and builds the bots' characters.

**The web build in a browser** (plan step 8). The page build is the engine linked as the front end's artifact
(`build-wasm/web/SDLLaunch.js`, `.wasm`, `meta.json`; `tools/web/page-assemble.sh`, `page-boot.sh`), and the front
end is a working copy of `unreal-frontend-arch-private` with a `ut3` target (`../frontend`, branch
`feat/ut3-target`; `analysis/frontend-target-survey.md`).

| Decision | |
|---|---|
| The main loop | a callback from the engine thread's event loop (`emscripten_set_main_loop`), not Asyncify: the host only needs that thread back in its event loop once a frame, and without Asyncify the build can use WebAssembly's exceptions |
| One thread does the engine's work | no rendering thread; the async IO system fulfills each request as it is made (the host's file layer serves one reading thread); no debug or stats threads |
| The context | WebGL 2, made by the engine's thread for the canvas it owns; SDL keeps window and input |
| The renderer | the same `UT3GLDrv` under OpenGL ES 3.0 rules (`GOpenGLES`), which `-gles` runs on a desktop: there the pinned DM-Deck view equals desktop OpenGL's (0.001% from the Direct3D frame on Mesa) |

| Finding | Now |
|---|---|
| A Unix critical section could not be entered again by its holder; Windows' can, and the inline IO path does | recursive |
| Options without a map (`Name=Player`) were taken for a map | they go to the default map |
| Under OpenGL ES, tints were wrong: colours stored blue first sit on more vertex attributes than COLOR0 and COLOR1 | the vertex shader swaps any attribute the declaration marks (a bit per location in `u_posfix.z`) |
| `glDisable(GL_POLYGON_OFFSET_LINE)` is an error in OpenGL ES (found by the driver's own debug messages, now part of `-glcheck`) | not called there |

In headless Chromium (ANGLE on Vulkan, NVIDIA): the engine is initialised 7 seconds after Start, the front end's
main menu is on the canvas, and `DM-Deck?NumPlay=4?QuickStart=1` starts its match 22 seconds after Start, with
188 shader pairs linked and no OpenGL error. The browser's processes together reach 5 GB during that load (the
host keeps every package it has fetched whole, up to its budget; the renderer keeps every texture level it has
filled). Pictures: `../docs/shots/ut3-web-main-menu.png`, `ut3-web-dm-deck-bots.png`.

### The page: sound, input, the canvas's size, physics begun

| Part | State |
|---|---|
| Sound | OpenAL Soft's fork with a Web Audio backend (the one engine-uc2 links), fetched by CMake and linked in; ALAudio finds its functions by name in the linked library. The menu's music plays: level measured on the output node, no underrun |
| Input | keys and mouse arrive through SDL; `WHEREAMI` before and after shows a player walking on W and turning with the mouse. Pointer lock is refused in headless Chromium (the browser's rule) |
| Saved files | the inis and the profile are written into the host's file layer and restored at the next start (13 files) |
| Frame rate | `FPSLOG`, the sibling engines' log line: 60 fps in a four-bot DM-Deck at 1024x768 in headless Chromium |
| The canvas's size | below |
| Physics | `Source/NxCompat` over PhysX 3.4 in the page build (`build-wasm-px`, `UT3_WITH_PHYSX3=ON`): vCTF-Sandstorm with six bots comes up in headless Chromium, its 1,723 convex hulls cooked at load in 0.17 s, no fault; vehicles are not tuned (`analysis/physx-layer.md`) |

**The viewport is the canvas.** The game is drawn at the canvas's size in device pixels, whatever resolution the
inis ask for, and its own resolution setting is left alone. The page's main thread watches the canvas with a
`ResizeObserver` (which gives the exact count of device pixels; with a device pixel ratio set by the page, the
host's render scale, the CSS box times that ratio) and writes the size into the engine's memory; the engine's
thread reads it every frame and resizes at once, then again as the size goes on changing, leaving between two
resizes three times what a resize takes. Measured in headless Chromium: a resize takes 9 to 17 ms (35 to 100 ms
for the first one of a new shape), a window dragged by its corner in 30 steps over 1.5 s was followed by 27
resizes, and at every rest the engine drew exactly the canvas's device pixels, at ratios 1, 1.5 and 2 and at
sizes from 700x500 to 3840x1620.

The game is drawn in shapes up to 32:9 and not below 320x240, and while a menu is shown not narrower than 5:4: the
menus are cut off in a narrower picture (play fills a narrower canvas: "Play fills a canvas of any shape; the menus
keep 5:4" below). A canvas of another shape or a smaller one shows the frame as large as fits with black beside it
(the renderer's own fit, the one a desktop window being sized uses), and the mouse is mapped through the same fit: a
click on a menu entry lands in a 600x1000 window as in a 1280x720 one.

Open: with a render scale below 1 the mouse turns the view more slowly (SDL scales movement by the canvas's
pixels per CSS pixel), as in the sibling engines.

## Findings carried over from the analysis (see `../../../docs/decision-report.md`)

- The UT3 branch encodes bytecode sizes in one byte where this tree uses two (`VariableSizeType`, `Core/Inc/UnStack.h`).
- The UT3 branch groups bool and byte properties by the older, transient-aware rule and keeps the older 20-byte
  `TMap` layout; both are in the March 2007 tree.
- Retail 2.1 needs 104 native functions this tree does not have, 9 native UTGame classes, `Engine.ScriptedTexture`
  and the native `UWeb` package.

## UnrealEd on Windows

**What was built.** `windows-ed`: UnrealEd (167 files, the main line's of January 2008) and UTEditor in `UT3.exe`,
on wxWidgets 2.8.9 with Epic's changes (the 2011 drop's source, built as a static library by clang-cl: 453 files,
three small build settings, no source change). Epic's own DLLs of it could not be used: they run on another C
runtime and the engine replaces `operator new`, so a window made by the editor and deleted by the toolkit would
be freed by the wrong allocator.

| What stood in the way | What was done |
|---|---|
| `UnrealEdClasses.h` was still the main line's; the scripts are retail's | `-editorpackages` keeps UnrealEd and UTEditor in `make` for a build without their native code; the headers were made again from retail's scripts |
| Classes retail does not have: fractured static meshes (Engine), two generic browser types and a label renderer (UnrealEd) | stand-in classes without script (`EngineMeshClasses.h`, `UnrealEdStandIns.h`): abstract, never instanced, so every `Cast<>` is NULL and the main line's code stays as it is |
| Members retail's classes do not have: the material input `DiffusePower`, `OffsetTime`/`bOffsetFromEnd` of time-varying parameters, `FKismetKeyBind.bShift`, `SeqVar_Object.SupportedClasses` | the code that uses them is under `UT3_MAIN_LINE_MEMBERS` (0); the material editor's inputs are numbered without `DiffusePower` |
| Cascade edits the main line's particle model | left out (`UT3_WITH_CASCADE`), its three script classes implemented in `CascadeAbsent.cpp` |
| Clang against Visual C++ 2005 code | 36 handlers in event tables named with their class, 13 list-sort callbacks cast to wxWidgets' type, five one-line fixes |
| wxWidgets 2.8.9's hook for the engine is `wxUnrealCallbacks` with two crash callbacks | the launcher implements them as the 2011 engine does |
| FCollada and the ConvexDecomposition library file | `UnColladaAbsent.cpp` answers "not in this build"; ConvexDecomposition is built from `Thirdparty/` |

**What was checked** (wine, retail's packages, `tools/dev/walks/editor-map.walk`): the editor starts with its
frame, tool bars, four viewports and the generic browser listing retail's packages; `editor DM-Deck.ut3` runs
`MAP LOAD` to the end and shows the map in the three wireframe views and lit in the perspective view; a click
selects an actor and a right click opens the actor menu; holding the right button and moving turns the
perspective view, the left button flies it, the right button slides the top view (the pictures before and after
each drag differ in half of that view's pixels and in none of the others).

**Found on the way.**
- A viewport gave DirectInput its own (child) window as the cooperative window. Windows refuses a child and keeps
  the frame it had; wine accepts it and then never delivers the mouse, so no view could be dragged. The viewport
  now names its top-level window.
- A drag is read once a frame while the button is held. On the private X server (software rendering, a frame or
  two a second with a lit view) a quick scripted drag ends before a frame reads it: the walk drags slowly.
- `make` without `-nopause` waits at its end on Linux too (the launcher's pause before exit, an hour's sleep where Windows waits for a key): a commandlet run by a script needs `-nopause`, as `BUILD.md`'s lines have it.
- Tool bars cut their buttons' lower edge (a selected button lost the bottom of its frame), in the main tool bar and
  the views' bars. Epic's copy of wxWidgets 2.8.9 (from the 2011 drop) sizes a tool bar to its buttons plus 2
  pixels; wx's own code, and the wxWidgets 2.6.2 under retail's editor, add 6 (4 without a divider): the divider
  and the borders above and below the buttons. `Thirdparty/wxWidgets/src/msw/tbar95.cpp` adds wx's 6 again (Epic's
  other change there, no smaller rows for flat bars, stays). Under wine the main tool bar is now 27 pixels high as
  in retail's editor, and every button's frame is whole. The Linux editor had the same symptom from GTK's padding
  ("UnrealEd on Linux").
- On the walks' private X server a window that is shown and hidden again stays on the screen: wine 10 waits for a
  window manager to confirm a window's showing before it carries out its hiding, and there is none (wine's trace:
  the editor hides its "Please Wait..." after a map load, wine asks to unmap it, the X window stays viewable).
  `UT3_WINE_DESKTOP` runs the editor inside a wine desktop, where it is gone; that mode starts the program by its
  Windows path now, which wine 10's explorer needs. Under wine the main tool bar's background is the frame's grey:
  wx 2.8 paints it itself (the theme's rebar on Windows 6 and later, else the frame's colour) and under wine it
  comes out in the frame's colour; retail's wx 2.6.2 left it to the control. Not checked on Windows.

## UnrealEd on Linux

`native-ed`: the same UnrealEd sources on wxWidgets 3.1.5 for GTK 3, viewports as child windows of the SDL client
drawn by the OpenGL renderer. How it is put together is in `analysis/editor.md`; this is what stood in the way.

| What stood in the way | What was done |
|---|---|
| wxWidgets 2.8 has no port a current Linux can build (GTK 2, or X11 with Pango's X backend) | wxWidgets 3.1.5 on GTK 3, built outside the repository (`tools/dev/build-wx3.sh`): the release the WebAssembly port is made from |
| `TCHAR` is 16 bits, wx's character 32 | a patch to three wx headers (`Thirdparty/wxWidgets3`): `wxString` takes and gives `char16_t` text; `FString`, `FFilename` and `FName` take wx 3's `c_str()` object. 417 compile errors became 109 |
| wx 2.8 names and behaviour that 3 changed; Win32 called directly | `UnrealEd/Inc/WxPortable.h` and `Src/WxPortable.cpp`, and 122 lines in 28 files, valid for both toolkits |
| The editor's main loop is in Epic's patched wxWidgets 2.8 | `WxLaunchApp::OnRun` is that loop on wx 3; the launcher's editor branch is open to Unix |
| `USDL2Client::CreateWindowChildViewport` refused a parent | an X11 child window per viewport inside the panel's X window, known to SDL as a foreign window |
| The engine's `operator new` is inline-only on Unix | one program-wide definition in a build with UnrealEd (wx's inline code was compiled on both allocators: "free(): invalid pointer" at the first static constructor) |
| wxWidgets and the engine built with and without RTTI | wx built without (its event classes have another layout otherwise) |
| The system's libpng 1.6 met the engine's libpng 1.2 | wx's bundled, prefixed libpng and zlib; the engine's copies are not exported from the executable |
| The engine's `SIGCHLD` handler collected GTK's helper processes | the signal is the toolkit's in editor mode (GTK aborted at its first icon: "Loader process exited early") |
| GTK destroys a panel's X window when wx moves the panel | the viewport's window is parked at `unrealize` and put back at `realize` (before: `BadDrawable`, then no OpenGL context at all) |
| SDL re-places a window when told its size, and asks for input only in windows it made | the size comes to SDL with its events, taken in at once; input is asked for on SDL's connection |
| Events during creation and teardown that 2.8 on Windows did not send | the status bar's size handler waits for its controls; the docking container's page handler and the browser panes mind a notebook being destroyed; the main toolbar takes its member control out before wx destroys the toolbar's controls |
| A combo box one types in tells of Enter only when asked to, on wx 3 | Epic's `WxComboBox` asks (the command box in the status bar did nothing on Enter) |
| `mkdir(...) \|\| errno == EEXIST` in Epic's Unix file manager | a made directory counts as made: saving into a user folder (`-USERDIR`) stopped after the first new folder of `Unpublished/CookedPC/CustomMaps` |
| On Windows a clicked view keeps the keyboard; under X the keys went to the view under the pointer (a view's X window is inside the toolkit's, and the X server sends keys there to the window under the pointer) | a mouse button in a view gives its X window the X focus, as the Windows client's view takes the focus on a button (and the editor's own `SetFocus` on a view does the same); a mouse button in a window of the toolkit gives the focus back to that window's top level (`WxUnrealEdApp::FilterEvent`), so its text boxes have the keys again |
| GTK pads a button more than Windows frames it: the mode bar's 32 pixel pictures in 36 pixel buttons lost their sides, the views' 16 pixel pictures in 28 pixel tool bars their top and bottom | Epic's sizes stay; those two bars get a style class with thinner padding (`appWxStyleClass`, a style sheet at application priority) |
| The editor's windows had no double clicks (the generic browser opened nothing): the Windows client's window class asks for them outside the game, SDL's client never made one | outside the game the second press of a double click is `IE_DoubleClick`, decided as Windows does (500 ms, 4 pixels, not the press after one) on the X server's times, which SDL passes on as X events: SDL times a click when it reads it, a slow frame later |
| SDL drops a click it reads within 10 ms of the window's focus, and a click gives a view the focus | the editor lets the click through (`SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH`), as Windows passes on the click that activates a window |
| Making a view's window realizes the toolkit's widgets, and GTK lays them out at once: size handlers ran inside the panel's constructor, before it had its viewport (the material editor's preview crashed) | a size event while a view's window is being made is sent again from the event queue (`appWxDeferredSizeEvent`); Windows sends none then |
| The SDL client asked a view's client for its cursor while the view was being made (the UI editor's canvas crashed) | the cursor is asked once the view ticks, as Windows asks when the pointer is over the window |
| GTK tells of a tree's selection changed from code, while the UI editor is being made: its status bar did not exist yet | the selection handler checks for the status bar |

**What was checked** (`tools/dev/ui-walk.sh` on the private X server with Mesa's software renderer, and on the
desktop with the Quadro P620): the editor starts with its frame, menus, tool bars, mode bar, status bar and four
viewports; `editor DM-Deck.ut3` shows the map in the three wireframe views and lit in the perspective view (on
the desktop too, 1920x1006 under KDE); holding the right button turns the perspective view, the left button
flies it, the right button slides the top view (22%, 24% and 53% of that view's pixels change); commands typed
into the status bar's box run (`BRUSH ADD`, `ACTOR ADD CLASS=PlayerStart`, `MAP REBUILD ALLVISIBLE`); File > Save
As opens GTK's file dialog in the maps folder, the map is saved (with a user folder: under
`Unpublished/CookedPC/CustomMaps`), the Linux game loads it and the player spawns; File > Exit leaves with status
0. The hand-over folder's `UnrealEd.sh` and `play-map.sh` do the same (`tools/dev/mkdist.sh`). Then
(`tools/dev/walks/editor-*.walk`): a clicked view keeps the keyboard; the material editor opens from the generic
browser with its preview, graph, expression list and properties, a check box and a number change there; UnrealKismet
opens, adds a node from its canvas's menu and takes it back with Ctrl+Z; the UI editor opens MidGameMenu and a widget
is selected in its scene tree.

**Found on the way.**
- The desktop's screen cannot be captured from here (the desktop asks its user): `tools/dev/xgrab.py` reads a
  window's picture through X instead.
- On the private X server nothing gives a GTK window the keyboard (no window manager): the walk's `xfocus` step.
- GTK decodes icons in sandboxed helper processes. Here the sandbox tool is refused by the environment the tests
  run in and GTK runs the helpers plainly; whether the sandbox as the 32-bit library sets it up lets the system's
  64-bit helpers run was not seen. The hand-over script makes the tested case the one that runs.

## Crash reports, and AutoFOV

**Crash reports.** A crash on Linux left three lines on the terminal and module offsets in the log
(`./UT3(+0x4d1b3c)`); a failed assertion had an empty "Stack:" (the stack functions of `UnUnix.cpp` were stubs).

| Build | What a crash, a failed assertion or `appErrorf` gives now |
|---|---|
| Linux | "=== Crash report ===" on the terminal and in the log: the signal and the address touched, the thread, the engine version and command line, and the stack from the place the program stopped, each entry with its function, source file and line and the functions inlined there. The stack is the C library's (`backtrace`); names come from the executable's debug information through `addr2line`, run by the handler (module offsets without it). `appCaptureStackBackTrace`, `appStackWalkAndDump` and `appProgramCounterToHumanReadableString` are implemented |
| Windows | Epic's report already had functions, files and lines from the `.pdb` (wine's symbol library reads it too); the walk went on past `WinMain` with one address repeated dozens of times, and now ends there |
| Web | `appErrorf` and failed assertions log the JavaScript engine's stack (function names from the wasm); an error nobody catches (a trap) is reported whole from every thread by `tools/web/crash-report.js`. `debug gpf` traps there (address 0 is ordinary memory in WebAssembly) |

Checked with `debug gpf` and `debug assert` through `-exec=`: Linux and Windows (under wine) give the ten frames
from `USystem::Exec` to `main`/`WinMain` with files and lines.

**The crash the reports then showed.** A bot match on a vehicle map, played as from the desktop (sound on, the
player among ten bots), stopped within a minute or two: `Assertion failed: SquareSum > SMALL_NUMBER`
(`FQuat::Normalize`) from `USkeletalMeshComponent::ComposeSkeleton`. A vehicle's damage controller scales the bone
of a part that broke off to nothing; the controller blending then inverts a parent matrix that has no inverse and
makes a quaternion of the result, which is all zeros. The shipped game has no checks compiled in and went on; this
build asserted, on every platform. `FQuat::Normalize` gives the identity for such a quaternion, as the engine's
later versions do. The map censuses never met it: their view is a spectator's, and controllers are skipped on
meshes that are not drawn.

**The editor chose SDL's Wayland driver on a Wayland desktop** and stopped ("A viewport inside another window
needs SDL's x11 video driver"): the renderer starts SDL's video before the engine knows it is the editor, and
every test here ran with `WAYLAND_DISPLAY` unset. X11 is chosen in `main` now, from the command line's first word,
and by the hand-over script; checked with the desktop's own environment.

**AutoFOV** (`Engine/Inc/AutoFov.h`, as in `engine-uc2` and `engine-ut2004`: same section, keys, default and
console command). UT3's field of view is horizontal: 90 degrees show 73.7 degrees of height at 4:3 and 58.7 at
16:9. `ULocalPlayer::CalcSceneView` now draws with the field of view that keeps the height of the 4:3 picture
(106.3 at 16:9); script, the mouse and the cull distances keep the player's own value; a camera that constrains
its aspect (cinematics) is left alone; a split-screen strip gets the window's field of view. Pinned view of
DM-Deck: at 1024x768 the picture with and without it is the same (0.12% of pixels, what two runs differ by); at
1280x720 30% of the pixels change and the frame shows what the 4:3 frame shows plus the sides
(`../docs/shots/ut3-autofov-16x9-off-on.png`). The first-person weapon is drawn in the same view here, so there
is no separate weapon value.

## Shaders compiled without Direct3D, and what the mod census found on the way

**vkd3d's HLSL compiler in the Linux and web builds** (`analysis/hlsl-compiler.md`). A material no cache holds is
compiled as it loads and saved in the local shader cache, as the Direct3D build does with D3DX. DM-CBP3-Radiant
with all its materials compiled by vkd3d draws the frame D3DX's shaders draw (no pixel off by more than 1 of 255);
23 more mod maps compile 459 materials without a failure; in the browser the first load of Radiant takes 21.5 s
and the second 1.2 s, the cache being kept with the player's files.

What it took beyond calling the library:
- **`texkill` in the translator to GLSL.** Its operand is a destination and its write mask names the components
  tested; the translator read it as a source. D3DX writes all four components alike, vkd3d writes `texkill r0.x`:
  a masked ceiling was gone.
- **`x * 0`.** vkd3d keeps IEEE arithmetic unless told otherwise, and a material's unused terms then stay in the
  code; with them a character material needed a 33rd temporary register.
- **32 temporaries.** Even so vkd3d holds more values at once than D3DX (up to r36 for the same character
  material, D3DX 11). The limit is lifted for this build (the translator takes 256); such a shader is not valid
  for a Direct3D 9 device.
- **`clip()` of a constant** stopped vkd3d on an internal error: a masked material with a constant mask, and one
  made invisible with a negative one. Patched in the vendored copy.
- **A folder shared with the Direct3D build.** The Direct3D build stopped on the local shader cache the Linux
  build had written (`CreateVertexShader` refused a shader of vkd3d's). It now drops, on loading a local cache,
  the shaders whose constant table names vkd3d, and compiles them again with D3DX.

**Fog volumes freed the wrong object.** Two Jailbreak maps stopped with glibc's "corrupted size" and "double
free" a moment after loading, with or without the compiler. `FScene::RemoveFogVolume` looked a volume's entry up,
removed it from the map, and then deleted through the pointer it had looked up, which by then showed another
volume's entry (the removal moves the last pair into the gap) or nothing. Epic's later source deletes first; so
does this one now. A map with one fog volume never showed it.

**`-usehomedir` wrote beside the home folder.** The user's folder was `<home>.Unreal Tournament 3` (a slash
tested at the wrong end of the path): on a user's machine a folder in `/home` that cannot be made, and every
write then failed without a word. It is `<home>/.Unreal Tournament 3` now. The rest of the Unix file layer held:
a run tree with every folder and file name in lower case, and one in mixed case with the map named in lower
case, run a dedicated server match with no warning the normal tree does not give, and write into the folders
that exist.

**A second fault after a crash report on Windows.** After the report the launcher shut the engine down and
returned, and the C runtime then destroyed statics that log through a device already gone (a read of address 0
in `FOutputDevice::Logf`, exit status 5). The process ends after the report now; `debug assert` and `debug gpf`
under wine give one report and exit status 1.

## The pair census from play, and the faults it met

**The census** (`tools/dev/pairs-census.sh`: a ten-player bot match on each of the 62 gameplay maps at bucket 5,
the local player scripted to take every weapon and fire both modes). The shipped pair list went from 4,399 to
4,861 pairs: 462 pairs were compiled at their first draw, on 53 of the 62 maps (most on DM-OceanRelic, 52, and
DM-Darkmatch, 49). The runs made while the faults below were looked for added 28 more (4,889). Fifty-seven
runs ended as they should; five did not, from three causes.

| Maps | What was seen | Cause | Now |
|---|---|---|---|
| WAR-Downtown_Necris, WAR-OnyxCoast (one run in two or three) | the game hung with no report; once the C library's "double free or corruption"; under a debugger a crash in a different place every time (the canvas' draw data freed under it, a copy running off its buffer, the allocator's own lists) | Epic's code of January 2008: for a map with a scene capture the rendering thread appended the capture's view to the streaming manager's list of views while the game thread emptied that list at the end of its tick. Two threads reallocating one array free the same block twice | the scene keeps a game thread list of its captures and adds their views there, which is what Epic's 2009 source does. Twelve runs of the failed maps under the debugger with a double-free check, ten more through the census: all clean |
| DM-Morbias (one run in four) | a crash in PhysX (`ConvexHullV::hillClimbing`) while gibs lay on the floor | a level triangle with next to no area and a hull's support table (`analysis/physx-layer.md`, "Changes inside the library") | contact generation leaves such a triangle out; a physcall case holds it |
| WAR-Islander, WAR-PowerSurge | the run did not end (stopped by its time limit) | not the engine: the scripted player died at the end, the scoreboard menu opened and paused the game, and the script's clock is the game's | the scripted run ends after ten seconds of a standing clock |

How the first one was found, for the next fault of its kind: the crash moved between runs, so memory misuse.
`MALLOC_PERTURB_` (the C library fills freed memory with a byte) made the damage visible; the fault that said
most was the allocator crashing on its own free list of one thread, whose next pointer held the fill byte: a
block that thread had freed was freed again by another thread. A table in `FMallocAnsi::Free` of freed blocks
with the stack of each free (cleared when the block is handed out again) then named both frees at the second
one. 22 retail maps have a scene capture; that the shipped game is stable with the same code is a matter of
timing between the two threads, which differs here.

**A crash in a damaged heap gave no report.** The report allocates; with the allocator's lock held by the
crashed thread it waited for ever, which is why the faults above first showed as hangs. A report that has not
finished after a minute is replaced by a short one written without allocating (the signal, the place, the
address touched and the stack as module offsets), and the program ends; a shutdown that hangs after a full
report ends after thirty seconds. Checked under a debugger by holding the report, and the shutdown, at a
breakpoint.

## Where a frame went in the browser

**How it was measured.** `tools/web/page-boot.cjs` runs the page in Chromium and now takes: a profile step (the
browser's sampling profiler on every thread; the shipped module keeps its function names), a script to run on the
engine's thread (the front end's WebGL call census, `packages/e2e/tools/gl-census-inject.js`), another build's
engine in place of the root's, and a window on the display with ANGLE's OpenGL backend (the headless recipe's
Vulkan backend has no `KHR_parallel_shader_compile` and no ASTC or ETC2). `tools/web/profile-summary.py` reads a
profile by function, by slow frame (`-f WebFrame 30`) and by pattern. `tools/web/page-bench.sh` compares builds
with frames as fast as they come. The machine: Ryzen 7 1700X, Quadro P620; the scene: DM-Deck, eight bots,
1280x720, the highest quality bucket, no sound.

**Before:** 30 frames a second, 31.5 ms a frame on the engine's thread (a page has no rendering thread: the
thread that owns the canvas draws), with frames of 100 ms every few seconds.

| Share of the thread | What | Now |
|---|---|---|
| 23 % | asleep in the engine's own frame limiter (`appUpdateTimeAndHandleMaxTickRate`): the smoothed frame rate works out a cap from past frame times, which in a page include the wait for the display, and then waits inside the frame for it; the cap ratchets down | no smoothing in a page (the browser paces), and none by default anywhere: `bSmoothFrameRate=FALSE` in `BaseEngine.ini`, `[Engine.Engine] FrameRateCap` (0: none) as the sibling engines have |
| 40 % | inside WebGL calls: 31,000 a frame for 1,570 draws. `bindBuffer` 10,200 and `vertexAttribPointer` 8,100 (every draw set every attribute again), `enable`/`disable`/`cullFace` 3,500 (the rasterizer state set per mesh, mostly unchanged), 470 occlusion queries each uploading its box (`bufferData` 1,000) | a vertex array object per declaration and set of buffers (one bind a draw), the rasterizer state sent only when it changes, the boxes of a flush's queries in one upload: about 9,000 calls a frame |
| 12 % | the world's tick (script, physics, animation) | as it was |
| the rest | scene traversal and shader parameters in the engine | as it was |

**After:** the display's 60 frames a second with 8.7 ms of work a frame (57 % of the thread), about 100 a second
with the display's pacing off. The native build, which has a rendering thread, runs the same match at 120 to 150.
The slow frames of the first profile had the same shape as the others with more time inside WebGL calls: the
browser's graphics process could not keep up with 31,000 calls.

**The hitches,** one cause at a time (each found in the slow frames of a profile):

| What was felt | Cause | Now |
|---|---|---|
| "texture streaming destroys performance, textures blurry while the game chugs" | the page has no IO thread (the front end's file layer serves one reader, the engine's thread), so a texture's stream-in reads its file inside a frame; a file's first read brings the whole package over the network. Retail's cooked maps keep the larger mips in the textures' own packages: 20 packages of 3 to 14 MB each on DM-Deck, one after the other, mid-game | `appAsyncIOWillRead`: the file of every streamable texture is touched when the texture is created, behind the loading screen (8 s more loading on DM-Deck over localhost, no download during play in the owner's logs) |
| the same | a compressed read slept until a pool thread had uncompressed each chunk | the reading thread uncompresses where it fulfills its own requests |
| a second of stall when a match's first garbage collection ran | a map of every bulk data object (`TRACK_BULKDATA_USE`, a debugging aid of builds that are not Epic's shipping configuration); removal from this branch's `TMap` passes over the whole map | off unless asked for |
| a frame of 55 ms natively, 90 to 120 ms in a browser, every 30 seconds and at every forced collection, the same on every map | `VERIFY_DISREGARD_GC_ASSUMPTIONS`, also of non-shipping builds: every collection serialized each of the objects collections disregard (the script packages loaded at start, bytecode and all) | off unless asked for: the worst frame in 10 s natively went from 55 ms to 12-33 ms |
| a stall when firing a weapon for the first time, at a first impact | a shader pair linked when first drawn with (the browser blocks in `getProgramParameter`), and pairs linked ahead whose link had not finished | where the driver has `KHR_parallel_shader_compile` the draw is left out until the pair is ready (`-glwaitforshaders` keeps the wait); the log names the pair and how late it was drawn. The owner's browser has it: two pairs on DM-Deck, fifteen on WAR-Torlan, no frame held up |
| a stall at a first use of a render target combination | `checkFramebufferStatus` waits for the browser's graphics process | not asked in a page without `-glcheck` |

What remains at a match's start is loading: the players' character packages are loaded (and, in a page,
downloaded) when the match begins, as retail does it, and one garbage collection follows.

**Turning texture streaming off is not possible with retail's data.** `bUseTextureStreaming=False` draws DM-Deck
almost black: the mips above 64x64 are only reachable through the streaming path. Streaming in a page (and
wherever uploads are dear) only streams in (`GRHITextureStreamingOnlyStreamsIn`, the engine's own
`OnlyStreamInTextures` rule: a texture drawn in the last five minutes gets all its mips once and keeps them;
`-glstreamout` gives the stock behaviour for comparing).

**WebAssembly SIMD in the engine's own code: no gain.** A build with `-msimd128` everywhere against the shipped
one (which has it in PhysX, OpenAL Soft and the texture encoders, all of which have vector code written for it), a
spectator held at one place, three runs each with frames as fast as they come: 85.4, 85.6, 84.1 frames a second
without, 86.5, 83.4, 87.3 with. It stays out (`UT3_WEB_SIMD`, off). PhysX without its vector code does not
compile (its scalar path is broken in 3.4's GeomUtils), so `UT3_WEB_PHYSX_SIMD` stays on. A bot match is not a
benchmark (the same build gave 77 and 99 frames a second in two runs); a demo is: `tools/dev/demo-record.sh`
records one with the scripted player, the page carries it (`<work>/bench-demos`), and `demoplay <name>?timedemo`
ends with "N frames in S seconds". A demo checks the identity of every script package, so it plays only where
those are the same build as where it was recorded.

**Textures for a graphics card without S3TC** (phones): `UT3GLTranscode.cpp` decodes a DXT level and encodes it
again when it is uploaded, as ASTC 4x4, else as ETC2 (the order and the encoders of the sibling engines' gl4es
fork: ARM's astc-encoder and etcpak, vendored by `tools/dev/vendor-texencoders.sh`); `-gltranscode=astc|etc2`
does it on a card that reads S3TC. Before this the renderer refused to start without S3TC. DM-Deck with ETC2
natively: the picture differs from the S3TC one by a mean of 2.4 of 255 (0.14 % of pixels by more than 24), and
the level holds about 340 million texels: 8.8 s of encoding natively and 7.8 s in a browser as ETC2 (one
thread), 11.4 s in a browser as ASTC (its encoder's threads), which arrive inside frames as textures stream in
(checked in Chromium with ANGLE's OpenGL backend, which offers both formats beside S3TC). Open for phones:
encoding behind the loading screen, ETC2 on several threads too, and the result kept between visits.

**The owner's logs** (a Radeon 6900 XT at 5120x1992, an engine from before the garbage collection change):
DM-Deck a median of 111 frames a second (9.0 ms a frame, 99th percentile 20 ms), WAR-Torlan 88 (11.3 ms, 17 ms);
no download during play; 2 and 15 shader pairs first met in play, each drawn late and none holding a frame; a
single frame of 100 to 120 ms in every third interval of five seconds on both maps, which is the collection's
verification pass (its cost is the script packages', the same on every map). A page's log now says when its
engine was linked ("Engine built ..."): a browser can hold an older one.

**Threads that waited by asking again.** The rendering thread asked its command buffer again every fraction of a
millisecond when it had nothing to do, and the game thread asked the same way whether the rendering thread had
passed its fence. Both sleep on an event now (`RenderingThread.cpp`; whoever writes a command wakes the rendering
thread if it sleeps; `-renderpoll` keeps the asking). With the frame rate capped at 60 on Linux the main menu takes
34 % of a processor in all against 40 % (two runs each, within half a point); the timed demo runs as fast either
way. Most of what the rendering thread takes at the menu (27 %) is drawing its scene sixty times a second, not
waiting: the old note of "a third of a processor" for the waiting was wrong by that much.

**What a first visit downloaded.** With an empty cache, starting the page and a match on DM-Deck fetched 230 files
of 1,170 MB: 104 packages of 1,090 MB beside the 40 MB map. A cooked package (a map, a startup or script package,
a character) carries its textures up to 64x64; the larger levels stay in the package each texture came from, and
the page's file layer fetches a whole file at the first read of any part of it, one file after another as the
engine reaches them. DM-Deck's 247 streamed textures sit in 52 packages of 584 MB and are 69 MB of them; over the
game it is 4,292 textures and 1,337 MB in 240 packages of 1,928 MB, read by 93 cooked packages (65 maps: 137 MB in
396 textures at the median). Three things changed:
- The asset tree holds each texture's levels once more as a file of its own (`tools/web/split-mips.py`), and a
  texture reads from that file when it is there (`FindSplitMipFile` in `Texture2D.cpp`). The file is the package's
  bytes from the texture's first level stored there to its last, so a read moves by one subtraction. It is named
  by the package's name, the identity the reader recorded and the offset: what the engine has at hand. 4,285 of
  the 4,292 got one; the tool checks each against what the package's own textures say is at those offsets, which
  is how readers cooked against an earlier build of a patched character package (896 textures) are served, and why
  7 textures of three patched UI packages are not (their bytes moved; retail reads the wrong ones).
- The front end's dependency generator reads UT3's packages and lists those files as a map's dependencies, so the
  page fetches them in parallel from the moment the engine opens the map. Without that, 250 small files one by
  one would have been slower than 52 large ones.
- A page touched the file of every streamable texture when the texture was made, to keep that download out of
  play. A texture with no level stored elsewhere has nothing to read later: asking for its package fetched
  Pickups.upk (39 MB) and a dozen others for nothing. It is asked only for textures that have such levels.
The same start now fetches 1,238 files of 421 MB (254 MB of them texture levels: the script package's 79, the
map's 67, four characters), the memory of the browser's processes peaks at 3.9 GB against 5.6, and frames of the
Linux build with and without the folder are equal to the pixel. The files every start reads are the page's
precache list (133 files, 110 MB), fetched before Start.

**Zstandard in place of LZO, in the page's tree.** Once the tree was the port's own, its compression could be too.
On texture levels LZO leaves 78 % of the bytes and Zstandard 19 leaves 60 %; level 22 leaves the same (76.0 MB of
122 either way) and decodes at the same speed (540 MB/s on one busy core of the Ryzen 1700X; level 3: 831 MB/s
and 12 % more bytes), so 19 it is. A transfer compressed with Zstandard already got most of that out of the LZO
bytes (77 % of their size): what storing Zstandard inside adds is that the page's cache and memory hold the small
form, and that the bytes are decoded once, not twice.
- The engine reads compression 16 wherever it read LZO or zlib (`appUncompressMemory`), on every platform. A
  compressed chunk says its own block size, so a block can be the whole chunk (up to 1 MiB): 5 % smaller than
  blocks of 128 KiB.
- `tools/web/recompress-packages.py` rewrites the 455 packages stored as chunks: 3,993 MB become 2,987. Only the
  chunk table and the flag change; the tool reads each package back and compares before it replaces the file.
- The textures' files carry a table of their levels (each level's offset in its package, and where and how long
  it is in the file), so their levels are Zstandard too: 1,336 MB become 1,034.
The Linux build draws the pinned view of DM-Deck from that tree as from the install, to the pixel. In the page,
start to level on DM-Deck with an empty cache fetched 300 MB in 12.8 s (LZO: 367 MB, 13.3 s, from this machine's
own disk); from a filled cache 8.7 s against 8.4 s, which is what the stronger compression costs to decode here,
and the browser's cache for it is 819 MB against 1,016.

**A card with its memory full, and what 1920x1080 really costs.** The front end's fixed-view benchmark
(1920x1080, a player in the level) reported 12 frames a second on this machine, where the pinned view at 1280x720
gives 80 to 88. That was the machine, not the port: the card (a Quadro P620, 2 GB) had 1.7 GB of its memory in use
before the game started (by what is not known; it was free again half an hour later, 350 MB in use), and the top
quality level's four samples per pixel at that size did not fit in the rest. In that state the Linux build drew
the pinned view of DM-Deck at 13 to 25 frames a second, the page at 11 to 20, and the Linux build died five times
inside the driver (`glXMakeCurrent`, as the rendering thread gave the context back for the window's resize); with
the memory free it ran every time. `nvidia-smi` before a measurement says which state the card is in.
With the card's memory free, at the highest quality level, the same view, frames as fast as they come:

| | 1280x720 | 1920x1080 | 1920x1080, one sample per pixel |
|---|---|---|---|
| Linux build, UT3GL | 133 | 122 (the card fully busy) | 154 |
| Linux build, SimpleGL | 147 | 135 | |
| page (test browser), UT3GL | 80 | 57 (the card half busy) | 64 |
| page (test browser), SimpleGL | 119 | 47 | 52 |

The page is not limited by the card at either size: its frame takes 5 ms more at the larger size where the Linux
build's takes 0.7, which is the test browser's own handling of a larger picture and has not been looked into.
SimpleGL draws 2,200 times a frame with its simple shaders and still 2,500 times with translated ones (depth,
shadows, lights, translucency): faster in the page at the smaller size, slower at the larger, and not yet the
light renderer it is meant to be. A page always takes the top quality level, four samples per pixel included
(`appGetCompatibilityLevel` for Unix answers 5 for every machine).

**The Radeon 780M's logs, and frames held back for the card.** The owner's runs on DM-Deck and Torlan (a
Radeon 780M through ANGLE's Direct3D 11, a canvas of 3840x1958, `-nomsaa`, the page of this day with the
textures' files and Zstandard): 29 and 31 frames a second, a frame taking between 8 and 880 ms. The shortest
frames are the engine's own 8 to 16 ms, so its one thread is not what limits that machine: the card is, and the
swing is what a browser does with frames made faster than the card draws them, taking several and then stopping
the page for the card to catch up.
- A page now starts no frame while the card has more than one unfinished (`GRHIFramesAreWaiting`; the OpenGL
  renderer puts a fence behind each frame and looks at it without waiting; `-glframesahead=0` is the old way). With
  a canvas of 3840x1958 in the test browser, where this machine gets the 780M's 29 frames a second: the slowest
  hundredth of the frames takes 50 ms where it took 100, the longest 80 where it took 110, and a frame a second
  more comes out.
- That canvas in the test browser measures the browser, not the card: the engine's thread idles for 59 % of the
  time and the scene at a quarter of the size still takes 24.6 ms a frame. In a window on the display with a canvas
  of 3200x1720 the same view holds the display's 60 frames a second with the Quadro P620 at 84 % (top quality, one
  sample per pixel). The 780M's limit is therefore its own; the page's render scale is what answers it.
- Multisampling was off in those runs by the switch. It is off by default now, as on the other engines of the
  front end (its Antialiasing switch sets `MaxMultisamples`); the first start used to write the quality level's 4
  over what the command line asked.
- 12 pairs of shaders those runs compiled at their first draw are in the shipped list.
Found on the way: with `-CompatScale=N` the page died in the level (`Offset != INDEX_NONE`, a texture level asked
for that its cooker had taken out: the settings of the bare ini, read back after the level's, set no limit on
texture sizes). The level's settings stay now, and a level taken out is never asked for whatever the settings
(`FTextureLODSettings::CalculateLODBias`). The log has its time on Unix (`appTimestamp` was Windows' alone), names
the language it runs in, and a page's console has the log file's first line too: the front end's three known gaps
for this engine (`language`, `invite-autolaunch`, `log-parity`) are closed.

**Game pads and headphone audio, as the front end's other engines have them.** The SDL client had no game pad
(the front end's on-screen gamepad is one, the only way to play on a phone) and the audio device no HRTF switch.
- `SDL2Pads.cpp`: SDL's game controllers, doing what the Windows client's Xbox 360 path does with XInput (the
  XboxTypeS keys the game's bindings and menus already know, a trigger a button past 30 of 255, raw sticks, the
  client's repeat delays, the port as the controller id; port 0 is player one's with the keyboard and the mouse).
  `[SDL2Drv.SDL2Client] UseJoystick` switches them off. In a page a browser lists a pad only at its first press
  and SDL takes that press for the pad's rest: it is read from the page once and held until the button changes.
  The retail inis have pads off on Windows (`AllowJoystickInput=0`); here they are on, as on the sibling engines.
- `[ALAudio.ALAudioDevice] UseHRTF` (False): asked of OpenAL Soft on or off at the context's creation, with the
  stereo-HRTF output mode, and logged with what the library made of it.
The front end's pad test passes in the page (the stick walks the player 631 units), its on-screen gamepad tests
pass with the look stick at the game's own rate (166 degrees a second at full tilt), and its launcher-settings
tests are registered for this engine.

**A page's settings never lasted.** The front end's launcher-settings test sets the frame rate limit and HRTF at
one start and expects the engine to have them at the next, from its own ini: it had neither. The engine makes
`UTEngine.ini` and the others from the default inis and makes them again when a default ini changes, which it
tells by the default's time, kept in the generated file (`[IniVersion]`). In a page a file has the time of the
visit, so every start found its defaults "changed" and made every ini afresh: the quality level, key bindings,
anything set in the game's own menus were gone at each reload, behind a front end that put the launcher's own
settings back each time. A default ini is stamped by a checksum of its text in a page now (`appIniStamp`), so the
inis are made again exactly when a default's text changes: a new build of the site.
The game's own fullscreen (its video settings, `TOGGLEFULLSCREEN`, a command the earlier engines have and this one
lacked) did nothing in a page; it asks the page now, through SDL on the canvas as engine-uc2 does, which the front
end turns into the whole page with the on-screen gamepad in it. The viewport stays the canvas.

## The tire of PhysX 2.7, read from the library

The wheels of the game's vehicles are `NxWheelShape`s, which PhysX 3.4 does not have. The layer's wheel had a
suspension measured on the 2.7.3 library and a tire fitted to whole vehicles' records. The tire is now measured
too (`tools/dev/physcall/probes/wheel-lateral-vary.cpp`, one quantity varied per run; the law is in
`analysis/physx-layer.md`, "Tires") and physcall holds 169 tire cases beside the library.

| What was found | How it showed |
|---|---|
| The tire is two rows of the solver, soft by `h / (6.5545e-8 x stiffness factor x value x load)`, passed over once more than the body's iteration count | what is left of a sideways speed after one step, against stiffness, load, step, iterations |
| A tire holds to a place within the skin width (extremum value, 0.7 of the offset asked back per pass) and lets go beyond it (the function at the slip) | steps alternating between two losses at a creeping speed; the threshold follows `NX_SKIN_WIDTH` |
| After a step in which it let go, the offset is what one more pass as a holding tire would leave | the one case the first model missed, by 0.6 % of the speed; found by setting the speed at chosen steps |
| Along a turning wheel there is no holding: the row pulls to the rim's speed; a wheel that does not turn holds | locked, braked, driven and free wheels with an outside force |
| Slipping both ways the values are scaled into a circle of the extremum values | a wheel spun up at a standstill reported 0.8632 of both impulses |
| The load is the suspension's force of the step before, its last pass included | pressing a standing body down from a chosen step; the landing cases |
| The slip angle is against all the rest of the velocity | on a tilted plane a falling wheel reported 0.099 where the forward speed alone gave 1.1 |
| The clamped model is a row as well: no give, the sum within value x load x step | a slow sideways speed ends within one step, exactly, yaw included |
| Rows see every force of the step, not gravity alone | a body pressed down sank 60 % faster in the layer |

Faults of the layer's own met on the way: all four wheels of a car on the clamped model cancelled the same
sideways speed (a Scorpion shook at rest); a tire's place drifted during the wheel's first step on the ground,
when it has no load, and pulled a landing tank's nose down five times too far.

The vehicle scripts ran on a stale binary for a while: `run/ut3-px/Binaries/UT3` is a copy, not a link, and
building only `physcall` does not link the game. After a change to the layer: build the whole preset, copy the
binary, then run `tools/dev/phystest`.

Against the reference build (PhysX 2.7 under wine) the Goliath now turns on the spot to within 30 units of
heading in 8,800, its six wheels report the reference's spin, slips, loads and impulses to three digits while it
drives and turns, the SPMA stays within 9 units through its whole drive, and the Manta's roll and yaw kicks are
answered as on the reference. The scripts parted where a hull strikes the site at speed. That was the contact
generator: PhysX 2.7 answers a shallow strike with the corner that struck, as PhysX 3.4's older generator does;
3.4's default (PCM) spreads the answer over the face and leaves half the spin. The layer's scenes use the older
one now (`analysis/physx-layer.md`, "Contacts"), and the Goliath's whole script is within 8 units.

Three more things of the same kind followed, each found by a call-level case first and then seen in a vehicle:
a slerp drive is three rows whose reach shrinks with the cosine of half the angle (the layer gave it as twist and
swing, a third too weak at 30 degrees with a damper); a suspension's pass after the integration takes back what
the passes gave a body that is parting (a Manta engaging its hover rose a fifth too fast and jumped 13 units
higher); and PhysX 2 lets shapes into each other by their skin widths, which PhysX 3.4 takes as a rest offset
below zero (a Viper was caught by a rock the reference's only grazes). Scripts and reference records now exist
for every vehicle of the game.

## Two natives read from retail's exe

`UTVehicle.SetMaxRadius` and `UTVehicle.VehicleHudCoordsFixup` exist only as declarations in the 2.x script
source; no drop has their C++. Retail's `UT3.exe` names every native in a table of wide strings beside its entry
(`intAUTVehicleexecSetMaxRadius`); the entry is a thunk that calls a virtual slot (0x440 and 0x444 of the
vehicle classes' tables), and the eleven tables of the right length that share those two slots give the
functions. `SetMaxRadius` walks the attenuation node's table of largest radii and turns 3,500 into 9,500 and
3,000 or 3,100 into 15,000. `VehicleHudCoordsFixup` builds, once, a table of 24 class names with four numbers
(U, UL, V, VL in the HUD texture of the patches) and up to five pairs (the seats' marks), looks its own class up
in it and takes the values; a class it does not know gets no picture, and a Paladin gets its charge bar's place
(2.5, 4.0). Both are in `Source/UTGame/Src/UT3GameNatives.cpp` with the table as the exe has it.

## Force feedback on the SDL client

Retail's PC inis name no force feedback manager, so a PC player never had one and script's waveforms went
nowhere. The SDL client gives a local player without a manager its own (`SDL2Drv.SDL2ForceFeedbackManager`, the
levels worked out as WinDrv's Xbox 360 manager does) and sends them to `SDL_GameControllerRumble`, in a page to
the browser's `vibrationActuator` (dual-rumble). Script plays a waveform only while the player's last input came
from a pad (`bUsingGamepad`), so a keyboard player's pad stays still.

Testing it needs a pad whose motors can be read: `tools/dev/upad.c` is one (uinput, looks like a wired Xbox 360
pad, prints every effect the kernel passes on), and `tools/dev/pad-rumble-test.sh` fires an Enforcer with it.
Three things made the first runs show nothing, none of them the engine's: another pad on the machine was port 0
(SDL_GAMECONTROLLER_IGNORE_DEVICES names it away); a window on a display without a window manager never gets
the keyboard, and the client reads pads only for the viewport that has it (the test uses SDL's dummy video
driver, whose only window always has the input, and SDL then needs SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS); and
the lines are in the log category Input, which the inis suppress (`-EXEC=` with `unsuppress Input`).

## The clipboard on Unix and in a page

`appClipboardCopy` and `appClipboardPaste` were Epic's "write me" stubs on Unix, so the console's Ctrl+V, the edit
boxes and the editor's copy of actors had no clipboard. Core now has two hooks (`UnUnix.h`) that the SDL client
fills with SDL's clipboard. Two more things were missing around it. An edit box does not look at keys for its
select all, copy, paste and cut: it listens for the characters 1, 3, 22 and 24, which Windows types for Ctrl with
a letter (WM_CHAR) and SDL's text events leave out; the viewport now types them on such a key. And a page cannot
read the clipboard when asked: there the paste comes as the page's paste event (`SDL2Paste.js`, engine-uc2's
file under our name), whose text is typed into whatever takes typing, and `appClipboardPaste` answers nothing.
`tools/dev/clipboard-test.sh` checks both directions against another program's clipboard (`tools/dev/uclip.c`).

## A thread's Init and its creator (a crash at start on a busy machine)

`Assertion failed: SynchObject` in `FAsyncIOSystemBase::LoadData`, called from `LoadStartupPackages`, a few lines
into a dedicated server's log: the async IO system makes its lock in `Init`, which runs in its own thread, and
the main thread asked it for data before that thread had run. Epic's Unix thread creation returned as soon as
`pthread_create` did. With the machine busy (two censuses and a build beside them) 15 of 63 server starts died
this way; idle, none. `FRunnableThreadUnix::Create` now waits until the new thread has run the runnable's `Init`
(an event, as the main line's later `ThreadInitSyncEvent`). The warning census had counted those runs as clean:
its crash column looked for "Critical error" and the log says "Critical: appError called".

## Demo recording as the UT3 branch has it

Read from retail's exe (members by their offsets, functions found through the names of the two events):

- `UDemoRecDriver::InitListen`: after the welcome, `Connection->PackageMap->Compute()`; a network client then
  calls `StartClientDemoRec` on its own player controller and gets no spectator, everything else spawns the
  spectator, which gets `StartServerDemoRec`. Those two events are how script writes `DemoPlaybackNotify` into
  the recording, which sets `WorldInfo.bWithinDemoPlayback` on playback: nothing called them, so no playback
  ever knew it was one.
- Replicating one actor into a demo: `bNetDirty = 1` and `bClientDemoRecording` = "a client records" for the
  call; no actor whose class is static by default unless it is static itself; on a client the first local
  player's controller is recorded too (`NetPlayerIndex == 0`).
- `UActorChannel::ReplicateActor`: `bRepClientDemo` = owner whose controller has `bClientDemo`; and for a demo
  the actor always counts as changed (`bNetDirty = ActorDirty || bNetInitial || bDemoRecording`). Without that a
  client's demo never carried what only goes out "when changed" (the controller's `PlayerReplicationInfo`).
- `AActor::GetOptimizedRepList`: `RemoteRole` is not sent for a torn off actor in a client's demo.
- `AActor::ProcessDemoRecFunction`: on a client the controller's own calls are recorded; and while a recorded
  call runs, the calls it makes are not recorded again (a global holds the function; the three places script
  calls go through clear it when that call is over).

The main line's `CLIENT_DEMO` switch covers part of it and is now on (`UnBuild.h`). `tools/dev/demo-client-test.sh`
records on a client of a dedicated server and plays the demo back: the playback knows it is one and has the
recorded player's controller with its HUD and replication info.

## Bots that fail a move (FailMove, MoveFailureCount)

`Controller.FailedMoveTarget` and `MoveFailureCount` were members nothing set. Retail's exe uses them as Epic's
2009 main line does (the code at the same offsets: `MoveToward` counts a repeated failure toward the same
target, a bot that cannot get past a wall three times makes that path 500 units dearer and stops trying a
double jump there). Taken from the 2009 source: `AController::FailMove` (and `AUTBot::FailMove`, which also
asks for a new route) in place of the bare `MoveTimer = -1` at every site the 2009 code has it,
`FailedMoveTarget` set where a wall stops a move, the count in `MoveToward`, and `AUTBot::AdjustFromWall` whole
(with the 2.1 `SetAdjustLocation`, which has no flag). The warning census ran on it over all 63 maps without a
crash. WAR-Islander logs dozens of "outside the world bounds" lines with or without it (A/B, two runs each);
retail logs none there.

## The debug channel (Unreal Console) on Linux

`tools/dev/debug-channel-test.py` speaks the tool's side. Three faults kept it from hearing anything from a Linux
game, although the announce and the connect were answered. The Unix `appOutputDebugString` and
`appSendNotificationString` wrote to standard error only; Windows' and Epic's Mac port also hand the text to
`GDebugChannel`, and now so does ours. A dedicated server runs `UServerCommandlet::Main`, whose 2008 loop never
ticks the channel or runs `GEngine->DeferredCommands`, so a command sent to a server was never run: the loop now
does both, as Epic's 2011 server loop does (which also runs `DEFER` and `WorldInfo.DeferredExecs` on a server).
And `appComputerName` on Unix had its test turned round: it gave "unknown" whenever the host name was found.
Datagrams go to the client's address on the traffic port as Epic's consoles had it; only Windows streams over
TCP. A game and a dedicated server both send their log and answer a command (`getall WorldInfo TimeSeconds`).
A longer answer stopped after five lines: for datagrams Epic's code made the ring buffer exactly one packet
(64 KB) large, and `FMultiThreadedRingBuffer::BeginPush` then wraps to the start on the second line and refuses
any line longer than the first from there on. A datagram packet is now 32 KB (one UDP datagram holds it) in a
256 KB ring; the 26 lines of `getall InterpActor Base` on CTF-Searchlight all arrive.

## Maps retail patches in code (FUTPatchHelper)

Retail's exe patches fourteen maps in code as they come up for play. Epic's 2009 main line has the mechanism:
`GGamePatchHelper->FixupWorld(World)`, called by `UWorld::BeginPlay` before the actors start, with UT's
`FUTPatchHelper` in UTGame; retail calls it at the same place. The 2009 source has nine maps. Retail's table, read
from its exe, adds VCTF-Suspense's (and Suspense_Necris') two forced direction volumes, which no longer stop
weapon fire; DM-Deck's `StaticMeshActor_1753`, which blocks weapons and players but not rigid bodies;
CTF-Hydrosis's two meshes, which block players; VCTF-Rails' jump boots and invisibility, which ride the mover they
sit on; CTF-Reflection's two blocking cylinders; and CTF-Searchlight. There the two flag markers (wires the
searchlights follow) become tiny simulated proxies without collision or rigid body, the red one gets its group,
a move track looks at it, a Kismet variable points at it, and the two attach actions get the `___RedFlag` and
`___BlueFlag` comments that make `Actor.OnAttachToActor` attach to a flag (`GetUTFlag`) when a flag event fires.
A second piece of the same fix, `AUTCTFFlag::PostBeginPlay`, bases each marker on its flag on that map; it sits
in the flag class's own table slot in retail's exe. The markers' saved Physics is the name `PHYS_Unused`, which
our build ran and warned about ("unsupported physics mode 12"): that one warning, which only ours logged in the
census, led here. Field offsets and bits were named from our build's layouts (equal to retail's), the virtual
calls by table slot (`ForceUpdateComponents`, `setPhysics`, `SetBase`). Checked: on CTF-Searchlight 210 values
asked through `-exec` (`getall` of the movers' physics, roles, bases, groups, scales and places, every Kismet
object variable and move track) are those retail's exe gives; the census logs the same "Fixing up" lines as
retail's on the maps that log one, and no "Failed to find".

## Two builds in one match

A listen server (a game started with `?listen`, as Host Game starts one) takes a second Linux game that joins
it by address, and our Windows build under wine joins a Linux dedicated server and plays with its bots
(`tools/dev/listen-server-test.sh`, `windows-client-test.sh`). The Windows join was refused at first: "Package
'OnlineSubsystemPC' is not downloadable". OnlineSubsystemPC.u is the one script package that is ours and not
retail's, and the run trees had been given four different compiles of it over three days; a package is known by
its GUID, which every compile draws anew, so a client and a server with different copies refuse each other
before any download. Every tree now has the current compile, `mkrun.sh` and `mkdist.sh` take it from
`run/ut3-min-linux` (the page takes it from `run/ut3-retail-linux`, which has the same file).

## A commandlet that never ended on Linux

`UT3 make` (and any commandlet) without `-nopause` finished its work and then slept: Epic's "pause before exit"
holds a command window the tool opened itself, never one it inherited, and on Unix it is `sleep(0xFFFFFFFF)`.
No console device is made on Unix, so nothing said the console was inherited. A Unix program always writes to the
terminal it was started from: `SetShouldPauseBeforeExit` now counts it as inherited, and the pause never happens.

## Testing the reconstructed natives

`Source/UT3NativesTest` is a script package with one commandlet that calls UTProfileSettings' profile and
achievement natives with fixed arguments and logs each answer; `tools/dev/natives-test.sh` runs it under retail's
exe (wine) and ours and compares the answers and the warnings and errors the natives log: 1,862 lines, now the
same to the line. (The natives take an achievement's index, 1 to 60, not its profile setting id; a first version
of the test passed ids and compared nothing but failures.) What it took, read from retail's exe at the
`intUUTProfileSettingsexec*` entries (UTProfileSettings' table at 0x17cb800):
- A 64-bit setting's halves: Epic's 2008 `FSettingsData::SetData(QWORD)` put the high half in `Value1` while
  `GetData` and the profile file read `Value1` as the low half, so every write swapped them. Retail keeps the low
  half in `Value1`; so does ours now.
- The two map achievements (Around the World, Like the Back of My Hand) are 64-bit masks, one bit per map
  context: an update ORs the bit in and keeps only the criterion's bits (`0xFFFFEBFFFFBFFFFE`, or
  `0x0000400000000080` when the achievement's unlock criterion is 1), unlocked when all of them are set; a check
  tests the bit; the bit count masks the same bits out.
- `UpdateAchievementBitMask` keeps only the criterion's bits and unlocks when all are set (the 2008 code ORed in
  any bit and unlocked on any overlap); `UpdateAchievementByteCount(Id, N)` adds one to byte N (at most 255) and
  unlocks when every byte has reached the criterion's.
- Mix It Up takes game types 0 to 8 and goes through `UpdateAchievementBitMask`; Jack of All Trades and Spice of
  Life test bits 0 to 31 only.
- Get a Life keeps the month and day of the last match, that day's matches and the days on which they reached the
  criterion, from the system clock.
- `GetProfileSetting*ByName` take the first mapping of that name and its setting: Int and Float give a raw value's
  data, Id an id-mapped one's, String an id-mapped value's name or the data as text; any other case warns as
  retail does.
Retail's Get It On passes its profile id where an index belongs and always fails ("Internal badness in 'get it on'
achievement"); ours does the same. Not reproduced: retail's award lock (no achievement progress once a cheat is on
or a mod's package has loaded), which our build does not have.

## The top quality level everywhere, and the advanced video page

On its first start the game writes one of the five buckets of `UTCompat.ini` into `[SystemSettings]` and the level
into `[AppCompat]`. Linux and a page always took level 5; Windows asked WinDrv's table of graphics cards, which
knows no card made after 2008. `appGetCompatibilityLevel` now answers 5 on Windows too (`-CompatScale=` still
picks another). Motion blur is off at every level (`FSystemSettings::Initialize`, the owner's choice); the page
turns it on. The top bucket already has the one-frame thread lag off (a frame of latency), 4 samples per pixel
and 16x anisotropy. On the Quadro P620 at 1920x1080 the benchdeck timedemo runs at 75.5 fps at that level.

Read from retail's exe for the advanced video page (`UTUIFrontEnd_SettingsVideoAdvanced`: get at 0x69c3c0, set at
0x69c330 with the helper at 0x69c050, reset at 0x696ea0, the friendly-to-system conversion at 0xc7db40):
- The page's 23 single world-detail settings (decals, lights, shadows, bloom, the LOD biases ...) are written
  straight into the current settings, and the page then applies the friendly settings with a custom world
  detail. The 2008 source handled only the six friendly ones: every box of that list was dropped on Accept and
  read back as 0. Ours writes them into a copy of the current settings and applies the friendly settings with
  that copy as the source of a custom detail (`ApplyFriendlySettings`' third argument, as in Epic's later code):
  the same values, without writing what the rendering thread reads before the settings are applied.
- Values as the page shows them: composite lights, particle distortion dropping and the thread lag are "disable"
  boxes (inverted); the skeletal mesh and particle LOD biases are negated, a particle level of -3 standing for
  MAXINT; the Bloom box sets depth of field as well; fog volumes stay on whatever their box says; depth of field
  and floating point targets read 0.
- Motion blur is a friendly setting of its own, outside world detail: turning it on does not make the world
  detail custom, and a world detail level does not change it.
- Applying friendly settings with a custom world detail keeps the current values. The 2008 conversion started
  from default-constructed settings, so changing the resolution from the menu threw a custom world detail away.
  (Ours keeps a custom texture detail the same way, as Epic's later code does; retail's exe starts that one from
  default values.)
- Reset to Defaults takes world detail (motion blur with it) from `[AppCompat] CompatLevelComposite` and texture
  detail from `CompatLevelGPU`; v-sync, screen percentage, resolution and multisampling stay.
- Epic's 2008 `LoadFromIni` turned v-sync off unless `-novsync` was given (a missing `!`): the ini's value never
  held. Retail keeps it, and so does ours.

`tools/dev/natives-test.sh` gives the page two full sets of values as its Accept does, a world detail level
alone, motion blur alone and a reset, and reads all back after each: the same to the line as retail's exe.
`tools/dev/walks/video-advanced.walk` shows the page. The simple renderer (SimpleGL) is left as it was: with it
on, the page shows and saves the run's lowered world detail.

What the page cannot get without a script change: an antialiasing or anisotropy entry. Its entries are an enum
and a widget table in UTGame's script (`EPossibleVideoSettings`, `SettingWidgetMapping`), so a new one would make
our UTGame differ from retail's; not done. Multisampling is the front end's Antialiasing switch; anisotropy is 16
at the top level.

## The first-person weapon drawn white in a page

With motion blur off (the default since the top quality level became everyone's), a match in a page drew the
player's arms and weapon plain white; the desktop builds, OpenGL or OpenGL ES, drew them right, and so did the page
with motion blur on or in a browser on ANGLE's OpenGL backend. It took ANGLE's Vulkan backend, a headless Chromium's
default.

How it was found: `GLTRACE` (a console command now, for a page) showed the engine's own frame white at those
pixels, and a frame traced came out right, since the trace reads pixels back. A read of one pixel after each depth or
stencil clear was enough; waiting for the GPU (`glFinish`) was not. The first-person pass clears the depth-stencil
with the light attenuation target bound and draws nothing there, then draws to scene colour, which shares that
depth-stencil. ANGLE's Vulkan backend keeps a clear until its framebuffer is used; that one did not reach the shared
depth-stencil, so the weapon's lighting passes met the world's stencil and added light after light up to white. With
motion blur on, other passes used the framebuffer in between.

The first fix read one pixel back after every clear of a depth or stencil, in every page, whatever the browser's
backend. Now (`Clear`, `RepeatUnusedClear`, a page only): such a clear is remembered until a draw goes through its
depth-stencil, and a different framebuffer bound with the same depth-stencil before that gets the same clear again;
nothing drew in between, so it changes nothing, and a backend that clears at once pays one clear in that one case.
Measured on DM-Deck alone (the share of near-white pixels in the bottom-right quarter of the frame, where the weapon
is): ANGLE's Vulkan backend 18.8% with no fix, 0.40% with the readback, 0.38% now; ANGLE's OpenGL backend 0.41% with
no fix (it never had the fault) and 0.47% now. Frames a second with no fix, with the readback and now: a
spectator held at one place on DM-Deck at 1280x720, three runs each, 99.2, 93.6 and 101.0 on the Vulkan backend
(averages) and 134, 129 and 144 on the OpenGL one (medians: a desktop window, noisier); the benchdeck timedemo,
two runs each, 51.3 and 52.3, 47.8 and 51.4, 55.1 and 54.9 on Vulkan, 48.9 and 52.8, 51.0 and 53.6, 51.2 and 51.3
on OpenGL. The readback cost up to a tenth of the frame rate; the repeated clear costs nothing that shows. Not
checked: ANGLE's Direct3D 11 backend (Chrome and Firefox on Windows), which this machine cannot run, and Firefox,
which the page harness does not drive; the repeated clear does not depend on how a backend keeps its clears. The
desktop builds do not run this code.

## Multiplayer in a page (WebRTCDrv)

A page has no sockets. The front end carries a game's packets over WebRTC data channels (`@ufront/glue`, reached
through the `ue_net_*` imports of `vendor/glue/ue_abi.h`), as it does for the sibling engines, and `WebRTCDrv` is
their driver on UE3's net driver: one data channel per connection, opened reliable and ordered by the glue, with the
engine's own acknowledgements and resends on top. The design is the siblings' (`engine-uc2`, `engine-ut2004`): a
listen server registers `<room>/<server name>` and the glue builds the peer id `ut3-<room>_<serverSlug>-srv`; a
guest's invite reaches the engine as `<room>_<serverSlug>?connect`, which `UGameEngine::Browse` turns into a network
URL with that host; the client has one transport slot, and a server travel's new driver detaches the old one; a
pipe offered while the world answers "ignore" (a server travel) is parked and offered again. There is no proxy mode:
this engine differs too much from the original for one.

What differs from the siblings:
- The driver is chosen in the engine, not in an ini: `UNetDriver::GetDriverClass` takes `WebRTCDrv.WebRTCNetDriver`
  where it is built (the page only; the Node host keeps `[Engine.Engine] NetworkDevice`), whatever the install's
  inis name.
- UE3's `UNetDriver` reads its settings from the driver's own config section, which no ini has: every timeout and
  rate is then zero, and a connection timed out at once. Values not positive are taken from `[IpDrv.TcpNetDriver]`,
  the initial connect gets at least 300 seconds (a page may still be fetching the map's packages), and the line
  `[WebRTC] InitListen/InitConnect: net config ...` says where each came from.
- The game's ini suppresses `DevNet` (retail's `+Suppress=DevNet`), so UWorld's join lines never print. The
  driver's events are logged under `Log`: the pipe accepted or closed, a guest the engine drops itself, and the
  listen status when it changes (`[WebRTC] listen status: '<name>' on <map>, <players>/<max> players, <game
  class>`). A guest whose page is closed is timed out by the engine (`ConnectionTimeout`, 60 s) before the glue gives
  up the pipe (90 s, its window for a reconnect); the connection then closes its pipe itself
  (`UWebRTCConnection::CleanUp`), since a reconnect would reach a connection the engine no longer has.
- The retail `ServerName` is empty (the game then names its session after the player). The peer id needs a name:
  the driver takes `UT3 Server`, the target's `defaultServerName`, and the launcher seeds the ini with a name of the
  install's own.

The game's own Join LAN Game list: UT3 finds LAN games with `FLanBeacon` (IpDrv), a query broadcast on
`LanAnnouncePort` and an answer broadcast by every hosting game, with the searcher's nonce, the host's address and
its game settings. On the web `FLanBeacon` hands its packets to `GLanBeaconTransport`, which `WebRTCDrv` provides
(`WebRTCLan.cpp`), and Epic's packet code runs unchanged: a hosting page answers a query of its own about once a
second (`UOnlineGameInterfaceImpl::TickLanTasks`, a page only), the answer goes out with the listen status in the
game-type field (` lan:<base64>`, where the siblings carry their beacon text), and a searching page's query starts
the glue's discovery and gets every answer back with its own nonce and a synthetic address `10.199.0.N`, whose `N`
the driver turns back into the join key when the game travels to it. Every listen game registers a LAN session here
(`OnlineSubsystemPC` makes an internet session a LAN one), so a game hosted from the launcher is listed too.

How it was checked: the front end's `packages/e2e/ut3-wasm-net.spec.js` (two pages on the null renderer and a broker
of the run's own) hosts DM-Deck with bots in one page and joins it from an invite in the other: the guest loads the
host's map as itself and is given its player controller, the host's status counts two players, a discovery in the
room shows the host's row with its LAN answer, both pages run, and the host's driver reports the guest gone after its
page is closed. Its `lan-list` test walks the game's own menus in a guest page on the GPU (retail's first-visit
prompts, then Multiplayer > Join LAN Game): the list shows the host's game (name, map, players), and Join from it
travels to `10.199.0.1:7777`, reaches the host's match and is counted; by hand, the guest then spawns with its HUD.

## The award list and the award lock

The Awards page (Community, Awards) was empty. Its list asks `UTUIDataProvider_AvailableContent` for rows, and the
2008 code of that class still served Epic's content-package list. Retail's exe serves the achievement rows the
script builds (`SetupAchievementList`, then `ToggleCollapse` into `CurrentAchievementView`), read from its code
(the provider's vtable at 0x17f92f0, its list cell interface at object + 0x58):
- `GetElementCount` is `CurrentAchievementView.Num()`.
- The cell tags are `AchievementName` and `AchievementProgress` (labelled from `[Achievements]` in UTGameUI), then
  `AchievementHowTo`, `AchievementIcon` and `Expandable` (all three labelled as the progress column), then the three
  content tags as before.
- A row's name begins with a red `+ ` (expandable, collapsed) or `- ` (expanded) or two white spaces, in
  `UI_Fonts_Positec14`; the icon is the row's image markup followed by `U=%f,UL=%f,V=%f,VL=%f>` when its
  coordinates have a size; `Expandable` is `TRUE` or `FALSE`. The content rows still follow.
In a page: every award with its progress, the selected award's icon and how to get it, and the expandable ones
open and close.

The award lock: retail stops award progress once a cheat was turned on and while a package a user saved is loaded,
which Epic's 2008 base half had (the linker's user content flag, which nothing read). Read from retail's code:
- `CheatWasEnabled` counts up and says "A cheat was turned on, so award progress is now disabled" the first time;
  nothing counts it down (its counterpart has no caller), so it lasts the session.
- The linker marks a package whose summary's `PackageSource` is not the CRC of its file name ("Found a user created
  package (%s) has script %d has level %d", under `DevOnline`) and says "A mod has been loaded via file '%s', award
  progress has been disabled..." once; a list of files that would not count is never filled.
- `LoadMap` clears the mod flag first ("Award progress has now been fully reenabled!" when there was one or no
  cheat is on), and suspends the check while the front end's map (`UTFrontend`) is loaded.
- The eight natives that change progress (`SetAchievementValue`, `UpdateAchievementBitMask`, `UpdateAchievementCount`,
  `UpdateAchievementByteCount`, `UpdateAroundTheWorld`, `UpdateLikeTheBackOfMyHand`, `IncrementMixItUp`,
  `IncrementGetALife`) return FALSE at once while it holds; the getters and checks do not.
The natives test's last part (a cheat, then every achievement native on a fresh profile, before and after) gives
retail's answers and lines: 1,896 lines, none differ. A dedicated server on a community map (DM-CBP3-Radiant) says
the mod line.

## Cascade, the particle editor

The 2008 drop's Cascade edits the main line's particle model: a spawn module in every LOD level, modules shared
between LOD levels (`LODValidity`, `LODDuplicate`), module kinds and options retail's classes do not have. Retail's
particle classes are the March 2007 drop's (`ParticleLODLevel` and `ParticleModule` member for member;
`ParticleEmitter` less one deprecated array), less what that drop had already deprecated (the SubUV emitter and its
type data, the sprite emitter's own material and alignment, `PreviewLODSetting`); retail's three Cascade script
classes are that drop's too. So Cascade is the March 2007 drop's, on this editor:
- the code that converted the deprecated members of older content is gone (nothing in retail's content has them);
- docking is this editor's (`AddDockingWindow`, the window menu) instead of wxDockit's panes; the tickable
  interface's functions are `const`; the preview locks the mouse to the window while it has it, and previews the
  top LOD level, as the later Cascade does;
- the four LOD controls of that Cascade have their ids again (`ResourceIDs.h`), and wxWidgets 3 calls the end of a
  scroll `EVT_COMMAND_SCROLL_CHANGED` (`WxPortable.h`);
- localized formats go through `LocalizeSecure`, as this engine's localization asks (the captions showed `` `~ ``).
Checked in the Linux editor (`tools/dev/walks/editor-cascade.walk`): retail particle systems open from the generic
browser with their emitters and modules, properties and curves, the preview draws and restarts them, a click
selects a module and shows its properties, a right click opens the module's menu.

Found on the way, for every menu of the Linux editor that opens as a mouse button goes down in a viewport
(Cascade's do; the level viewport's open as it comes up): the menu did not open. While a button is held in a
window, X gives the pointer to the connection that asked for the press, which for a viewport is SDL's, and the
toolkit's menu could not take it. Before such a menu opens (`FTrackPopupMenu::Show`), the SDL client ends that grab
and sends SDL the release the menu will get instead, so the viewport does not keep the button down
(`appSDL2HandPointerToToolkit`, `SDL2X11HandPointerToToolkit`).

## COLLADA import and export

The editor's COLLADA code (`Editor/Src/UnCollada*.cpp`) is the March 2007 drop's nearly line for line and is written
for FCollada 1.14 (Feeling Software, MIT, with libxml2 2.6.19, MIT), which that drop carries
(`External/FCollada-1.14`). It is vendored in `Thirdparty/FCollada` (sources only; the tests and Sony's sample are
left out) and built for the editor builds; `WITH_COLLADA` follows `UT3_WITH_UNREALED`, since an import asks in
UnrealEd's dialog which resources to take (a build without UnrealEd keeps `UnColladaAbsent.cpp`).

The editor hands FCollada the engine's text as it is (`fchar` must be `TCHAR`). On Windows FCollada's characters are
`TCHAR` already; elsewhere `wchar_t` is 32-bit, so FCollada gets a third branch, `FCOLLADA_CHAR16`: `char16_t`
strings and their few functions, with a printf for its `FC("...")` formats (`FUtils/FUChar16.h`). Also: libxml2
gets a configuration for Linux and Emscripten (`config-unix.h`: the file system's headers, the C library's file
functions by their Windows names), `<stdint.h>` for its `intptr_t`, and C++ fixes clang asks for (the standard
headers before FCollada's `min`/`max` macros, members of dependent bases named through `this`, one conversion of a
tracked pointer for `delete`, a function declared `inline` but defined in its .cpp).

Checked in the Linux editor (`tools/dev/walks/editor-collada.walk`, `tools/dev/walks/data/TestCube.dae`, a cube
written for it): File > Import in the generic browser shows the COLLADA options, the COLLADA Resources dialog
lists the cube, and the import makes `MyPackage.TestCube_TestCube`, 12 triangles.

Found on the way: the editor stopped on an assertion (`!HasAnyFlags(RF_Unreachable)`, a component attached while a
garbage collection runs) right after an import. The collection serializes the generic browser, which updates its
list and invalidates its viewport, and the SDL client drew a viewport the moment it was invalidated: thumbnails
were drawn in the middle of the collection. On Windows an invalidation only asks for a paint, which comes later.
`FSDL2Viewport::InvalidateDisplay` now does the same: the client's tick draws it. Open: after that assertion the
editor did not end (twice, the process stayed); five tries at an error in a collection and in a draw ended as
they should (BLOCKERS.md).

## FaceFX

FaceFX is the facial animation SDK of OC3 Entertainment the engine's FaceFX code was written for. Retail UT3 runs
1.71, of which there is no source; the May 2011 drop has 1.74 (`External/FaceFX/FxSDK`), which is vendored in
`Thirdparty/FaceFX` unchanged and built for every preset (`UT3_WITH_FACEFX`, `Thirdparty/FaceFX/README.md`). The
engine's glue includes its headers by name. FaceFX Studio, the editor's FaceFX window, stays out (WORKLIST.md, 25):
UnrealEd's Studio code now sits under `WITH_FACEFX_STUDIO`, which is 0.

What retail does with it: nothing plays a FaceFX animation. A scan of the name tables of all 1,116 packages of the
install and of the mods (`SeqAct_PlayFaceFXAnim`, `InterpTrackFaceFX`, `AnimNotify_PlayFaceFxAnim`, `FaceFXAnimSet`,
`FaceFXAsset`; most retail packages are LZO-compressed, so a text search does not see inside them) finds FaceFX data
in `Characters/CH_TwinSouls_Cine.upk` alone: the faces of Bishop, Jester, Othello and Reaper with the 23 animation
sets of the campaign's cut-scenes, which retail shows as movies. Jester's face is also in UTFrontEnd, DM-HeatRay and
CTF-Strident (a cinematic mesh placed there), where it is loaded and never animated. No mod of the corpus has any.
So FaceFX shows in no retail scene; it has to load those assets and play what a mod or a new map asks of it.

The test (`tools/dev/facefx-test.sh`, the mutator `UT3NativesTest.FaceFXTest`): DM-Deck with the mutator, on
retail's exe under wine and on ours, both with `-BENCHMARK`, so that every frame is 1/30 s. Once the match has
begun, an actor plays Reaper's first line of the intro (`Reaper_Cine_Intro`, group `Reaper_Cine_Intro`, animation
`Bishop_Provide_Cover`) on his cinematic mesh and logs every frame whether FaceFX plays, its clock, and where eight
face bones are (head, jaw, lips, a lip corner each side, an eyelid, a brow, the tongue). Result: both play the line
for 290 frames and stop on the same frame; the clocks are equal; of 2,700 logged bone positions and rotations per
side, 2,692 agree to the last digit kept or within 2 of it (thousandths of a unit, ten-thousandths of a rotation),
the other 8 within 6. 1.74 plays retail's 1.71 data as retail does. Our Windows build (`windows-ref`, under wine,
drawing) gives the same numbers within 3 for the 54 frames it reached in the time allowed.

Found on the way:

- The face moved for one frame and then stood still. On the first frame FaceFX's material parameters give the mesh
  a material instance of its own (`FFaceFXMaterialParameterProxy`), which asks for a reattachment at the end of the
  tick; `UActorComponent::UpdateComponent` detached the component as for good, and a skeletal mesh deletes its
  FaceFX instance, with the animation it plays, when it is detached for good. Retail goes on playing. That detach
  now says it is followed by an attach at once, as Epic's 2011 code has it; only the skeletal mesh's FaceFX branch
  reads that flag.
- The match's start stops what is playing: the line, started at load, stops three frames before `START MATCH` on
  both executables, which is why the test starts it after.
- A dedicated server reads `-BENCHMARK` only after it has run (the server runs inside `PreInit`, the switch is read
  further on, in Epic's order and in retail's exe, whose only reference to the string is next to `DUMPMOVIE` and
  `NOINI` as in the source), so a server's frames follow the clock with either executable. Retail's server stepped
  33.3 ms every frame of the test; ours took 36 to 43 ms once in about every 30 frames, and its clock was 48 ms ahead
  after 240 (BLOCKERS.md). With servers the two faces drifted apart for that reason alone.
- The Windows build linked Epic's prebuilt library through a `#pragma comment(lib)` in the glue; with the library
  built from source the glue leaves those lines out (`UT3_FACEFX_FROM_SOURCE`, as SpeedTree's glue does).

## Titan Pack natives read from retail's exe

Retail's `UTSlowField` and `UTLinkGenerator` (Titan Pack, in `UTGame`) are native classes whose C++ is in no drop.
Their native parts were found by comparing vtables in retail's exe: a class's vtable comes from its internal
constructor, whose address the class's registration passes beside its name (`AUTSlowField` as UTF-16, referenced
from its second character); each vtable is compared with its parent's entry by entry, and Clang's vtable dump of
our Windows build names the entries (`-Xclang -fdump-vtable-layouts`; retail has one virtual more before
`TickSpecial`, which is entry 107 there and 106 here, a difference nothing outside the binary sees). Both classes
override `TickSpecial` alone.

`AUTSlowField::TickSpecial` (retail 0x5f4d50) runs the timed powerup's tick, then, while the field is on its owner,
moves each axis of the field mesh's `Scale3D` towards `DesiredScale` (up at 1.5 a second, down at 1.25, nothing within
0.0001), turns its yaw by `YawRotationRate * DeltaTime` and asks for its transform to be updated. It is in
`UTGame.cpp`. Checked with `tools/dev/world-ab.sh SlowFieldTest SF`: a game on each executable with `-BENCHMARK`,
where the mutator `UT3NativesTest.SlowFieldTest` gives the player a slow field with six seconds left and logs the
mesh's scale and yaw every frame; the 241 lines are retail's to the digit (grown, turned, faded, shrunk, gone on the
same frame).

`AUTLinkGenerator::TickSpecial` (retail 0x6b9530, vtable 0x1808458, with its helpers 0x6b4910, 0x6b49b0, 0x6b8c80
and 0x6b0a60) is in `UTGame.cpp`: for each of the five link slots a vehicle that is gone or out of `MaxEffectDistSq`
is unlinked (the script's `UnLink`), else its beam is pointed at where a line from 50 units above the generator
meets the vehicle's mesh and, on the authority, the vehicle is healed every `HealInterval` (`UpdateHealing`); with
none linked the generator loses a charge a second and is destroyed at none; on the authority, while a slot below
the fifth is free, vehicles that the collision hash finds within `MaxRange` and a line from the generator reaches
are linked into free slots (retail looks for the next free slot two places on); free slots' beams follow a point
that drifts over the surroundings, traced from the generator, and pick a new point at random now and then. Checked
with `tools/dev/world-ab.sh LinkGeneratorTest LG WAR-Torlan` (a deployed generator beside a Scorpion at half health
of its team, both made at 15 seconds of world time so that the generator's clock rules see the same times):
the 241 frames (link, charge spent on each heal, heal times, health) are retail's to the digit The wandering beams are random by design and not compared.

Read from retail's exe at the same time, and changed to match it: `UTBetrayalGRI.GetBetrayalPRIFor` asks the
actor's controller, then its pawn, then the actor itself (the reconstruction had an instigator fallback and another
order); `OnSameTeam` gives the game's general answer when either side has no Betrayal player info, and otherwise
"same alliance" only (the reconstruction answered no, and yes for one player with no alliance);
`UTVehicle_Eradicator`'s alternate target is the camera of seat 0's cannon, asked only with more than one seat (the
reconstruction searched every seat); a Betrayal pawn's team number is 1 while its shot is a team invitation, else
the pawn's usual answer (the reconstruction said 255), and on a client its native tick (0x6e58d0, which the
reconstruction lacked) gives every pawn in a local player's alliance a strong blue body colour each frame and the
others none; the Eradicator's turret follows the driver's cannon with its own `ApplyWeaponRotation` (0x6bfbf0, which
the reconstruction lacked: the SPMA's way on seat 0's cannon, without the SPMA's deploy states). Read but not
compared in a game: these four have no test of their own yet (a Betrayal match and an Eradicator's camera shot
are next). `UTPawn.HeroFits` is still the reconstruction.

**Compared in a game.** `UTPawn.HeroFits` read from retail's exe (its native table names `execHeroFits` beside
0x5e92f0, which calls 0x6e1a80): it grows the pawn the function is called on (the `P` argument is not read) into the
new size, crouched: a spot near the pawn where the new radius and half the new height fit (`AActor::FindSpot`), and
there `bIsCrouched`, the cylinder made that size (`SetCylinderSize`, then `UpdateBounds`) and the pawn moved
(`FarMoveActor`); FALSE and nothing changed when there is none. The reconstruction only asked whether the full size
fitted where the pawn stood. Half the hero's height is the hero's crouch height (88 and 44, 176 and 88 for the super
hero), and `ActivateHero` then crouches it again at that size. Three test mutators of `Source/UT3NativesTest`, each on
retail's exe and ours with `tools/dev/world-ab.sh`, the player moved first to a fixed player start (the lowest X,
then Y: the two executables pick a random start, their random numbers differ) and left to stand for 30 frames:
- `HeroFitsTest` (DM-Deck): the pawn against a wall, then `HeroFits` at the super hero's size, at a size that fits
  nowhere and at the hero's, then 55 frames of the pawn: 62 lines, the same to the last digit (one unit in a tenth).
- `BetrayalTest` (DM-Deck as Betrayal): three more player infos, two Betrayal pawns and two alliances;
  `GetBetrayalPRIFor` and `OnSameTeam` for every actor and pair of the set, `GetTeamNum` with and without a team
  invitation shot, and 60 frames of the pawns' ally colour (the native tick) while the alliances change: 204 lines,
  the same. Retail's `GetBetrayalPRIFor` does not check for None (it stopped the program there); ours answers None,
  and nothing in script relies on the stop.
- `EradicatorTest` (WAR-Torlan): an Eradicator beside the player, held still, the player in its seat turning a
  little each frame, the cannon's camera fired at frame 30 and deployed at frame 60; its weapon rotation, its turret
  controllers' rotations and `GetTargetLocation` with and without the alternate target, 120 frames: 123 lines, the
  same.

## Script packages that make did not rebuild on Linux

`UT3 make` takes a package's sources as missing when their age is 0 (`SourceAgeInSeconds > 0` in
`UMakeCommandlet.cpp`), and the Unix file manager gave ages in whole seconds: a class saved in the same second as
`make` started was not compiled ("No scripts need recompiling"). Windows gives ages to 100 ns. The Unix age is now
to the nanosecond (`st_mtim`, `clock_gettime`).

## Mods at play

The whole corpus (`../ut3-mods`) installed as each readme says (`tools/dev/mods-install-all.sh`) into a retail tree
and into a tree of ours, and every one of its 64 maps played as a dedicated server with eight bots for 100 seconds,
plus WarfarePlus on WAR-Torlan, Excessive Overkill on DM-Deck and MultiTeam on DM-CBP3-Rothem
(`tools/dev/mod-play.sh`): 67 runs on each side. The mutator `UT3NativesTest.PlayCensus` logs the play every ten
seconds (kills, suicides, objectives, pawns, vehicles, team scores); `tools/dev/mod-play-diff.py` sets the two
sides side by side and `tools/dev/warning-diff.py` their warnings. Jailbreak and Domination maps get their game
classes (`Jailbreak.Jailbreak`, `UTDom.Domination`), MultiTeam `UTMultiTeamContent.UTMultiTeamGame`.

Result: on ours all 67 start and play: kills in every map, captures in the CTF and vehicle CTF maps, jail captures
and releases in all eleven Jailbreak maps, Domination points scored, vehicles on the Warfare and vehicle maps, the
custom characters (Spartan pack, CBP3's) built for bots. Counts per run are in the same range as retail's (bots
decide them). The warnings are the same kinds; only retail logs GameSpy's "Can't start an online game", and the few
lines only one side logs are mod scripts' "Accessed None" on events that one match had and the other not.

Found:

- JB-Seven stopped the engine at every round's reset: a client-side matinee is active on a dedicated server but
  never set up there, the reset sets its position, and `AActor::FindInterpMoveTrack` checked for the actor's group
  (the same check is in retail's exe; retail's matinee ends when it is not playing before it reads its inputs,
  which keeps it out of that state). Fixed as Epic's later code has it: such a matinee is skipped. Retail's order
  in `UpdateOp` was tried first: it ended the stops but bots on JB-FacingWorlds then touched pawns that were gone
  (70 to 300 "Accessed None" a run, none on retail or before); retail must handle something else around it.
- VCTF-CBP3-InDust stops on the hoverboard's NaN force check (`UTHoverBoard.cpp`): a board's physics goes off near
  8585, 5781, 169 and its rider lands 280,000 units away with an endless speed (`UT3NativesTest.FallWatch` logs
  such falls). It is the open hoverboard problem of the physics layer (WORKLIST.md, 1); retail never falls there.
- A dedicated server compiles the materials it lacks shaders for, which it never draws: CDOM-CBP3-Enslaved took
  196 seconds to load the first time (55 materials), and a Jailbreak map stood for half a minute after its match
  began (the players' characters' materials). Retail's server plays at once (BLOCKERS.md).

## Unlock all content

The front end's "Unlock all content" button (owner, 17 Nov: in memory, as engine-uc2 does it) seeds
`[UTGame.UTProfileSettings] bUnlockAll=True` in UTGame.ini, the profile class's own section (`False` in
`BaseGame.ini`). UT3 records what a player has earned in the binary profile: ten characters (`UnlockedCharacters`,
from `UTCustomChar_Data.UnlockableChars`) and the campaign's chapters (`ChapterMask`). The key opens the menus'
gates and nothing else:

- The character list: `UTUIDataProvider_Character::IsFiltered` (C++) no longer hides a locked character. The Necris
  faction, all of whose characters are locked, appears with them.
- The campaign: retail's script asks `UTProfileSettings.IsChapterUnlocked` and `AreAnyChaptersUnlocked`, and only the
  chapter menu calls them; `UUTProfileSettings::ApplyUnlockAll` turns the two into natives that answer TRUE for the
  run (a script function marked native is called through its `Func` with the caller's own bytecode for its
  parameters, so retail's `UTGame.u` is untouched). It runs at the first menu scene and at a UT player controller's
  first tick (a level started without the menus), and logs `Unlock all: every character and every chapter of the
  campaign is offered (...)`.

What records an unlock (`UnlockChar`, `UnlockChapter`, the awards) reads the profile's own values, so the player's
wins are recorded as always and stay when the key is turned off. Checked from a fresh user folder (`-USERDIR`):
without the key the campaign menu offers New Campaign, Join Campaign and Join LAN Campaign and the factions are Iron
Guard, Ronin, Krall and Liandri; with it the campaign menu adds Replay Chapter and the factions add Necris.

## Movies on FFmpeg (Bink, Theora, VP9, AV1)

Retail plays 22 Bink movies (`UTGame/Movies`): seven startup movies (six logos and the first loading loop), eight
loading loops of 2.4 s, eight cinematics of the campaign (1280x720, 30 frames a second). The January 2008 drop has
no Bink glue, so every movie was skipped. Owner's decisions (16 and 17 Nov): decode Bink ourselves with libavcodec
(LGPL) on the desktops, VP9 for the web, and keep Theora, VP9, AV1, Vorbis, Opus, Ogg, Matroska and WebM all the same.

**Libraries.** FFmpeg 8.0.1 and dav1d 1.5.1 from their release tarballs (`../external`), static for each target
(`tools/dev/build-ffmpeg.sh native|windows|wasm`, `BUILD.md`, "Movies"): decoders only, no assembly files (nasm is
not used), inline assembly on Linux only (clang-cl runs out of 32-bit registers in libswscale's). dav1d is built from
a CMake description of its meson lists (`tools/dev/ffmpeg/dav1d`); FFmpeg by its own configure, clang-cl and
lld-link for Windows (it links "-ldav1d" as `dav1d.lib`), emcc for the page with pthreads.

**The player** (`Source/LibavMovie`, Epic's `FFullScreenMovieSupport`, chosen by the launcher when the package is
built): demuxing and decoding without a thread of its own (libavcodec's frame threads decode VP9 and AV1), the
pictures converted to BGRA by libswscale and drawn with the engine's canvas on the rendering thread, the sound mixed
to stereo and played through a stream the audio device opens (`UAudioDevice::OpenMovieAudio`, `FMovieAudioStream`,
the OpenAL device's in `ALAudioMovie.cpp`, after engine-uc2's), the pictures on the sound's clock (the frames the
device has played) or on real time when there is no sound or the movie loops. Epic's rules from their later Bink
player: the startup sequence plays `[FullScreenMovie] StartupMovies` in order, the last one looping; a stop asked
during it waits for the movies before the last; a key or a click ends a movie of `SkippableMovies`; the loading
movies loop until the game stops them (UT3 does that once the players' characters are built); the text overlays of
the loading screen are placed in the movie's picture. The cinematics' subtitles come from `Movies/<name>.txt`
(start, stop, key) and `Subtitles.int`, shown when subtitles are on.

**The sound, as retail mixed it.** Read from retail's exe (its calls to `BinkSetSoundTrack`, `BinkSetVolume` and
`BinkSetPan`): a movie of six tracks or more plays tracks 0 to 4 and the dialogue track 5 + the language's index
(FRA 1, ITA 2, DEU 3, ESN 4, ESM 5, JPN 6, else 0), panned left, right, left, right, centre and centre; the mix
tracks at the volume of the sound group `MovieEffects`, the dialogue at `MovieVoice` (0.7 without an audio device,
clamped to 0..1); a movie with fewer tracks plays them all in the centre at `MovieEffects`. The cinematics have ten
mono tracks: five of mix, then English, French, Italian, German and Spanish dialogue. Checked: the intro recorded
through OpenAL's wave writer (`UT3_MOVIES=1 tools/dev/audio-capture.sh ... -nostartupmovies -movietest=UTCin-Intro`)
against the same mix made by the host's ffmpeg from the file: loudness curves correlate 0.994, every octave band
within 0.1 dB (16 kHz 0.4), waveforms 1.000; the Windows build under wine 0.988, within 1 dB, 0.974.

**The page.** Its movies are VP9 and Opus in WebM, made once from retail's files by the host's ffmpeg
(`tools/web/transcode-movies.sh`: libvpx-vp9 at constant quality 32, every sound track a 32 kb/s Opus track of its
own, pictures wider than 1280 scaled down) and staged with the page's files: 556 MB for the 22 movies against
1.9 GB of Bink, the cinematics 26 to 154 MB. The same files natively: the intro's WebM plays as the Bink one (its
sound against the expected mix 0.980 and 0.983, the outer bands within 3 dB, as 32 kb/s Opus gives). In headless
Chromium (`page-boot.sh` with `-movietest=UTCin-Intro`): the WebM is fetched and opened (VP9 1280x720, ten tracks,
six mixed), Web Audio plays it (level 0.34 RMS), the pictures and the subtitle are where they are natively. The page
skips the startup logos (`-nostartupmovies` in the target's engine options, as the uc2 target): a page cannot wait
for movies, its frames show only between the engine's. It plays no loading movie either: the front end's loading
screen and then the precaching screen show instead, since a frame reaches the screen only when the engine's thread
returns to the browser, which it does not while a map loads.

**No rendering thread in the page.** Emscripten's threads would allow one: the engine's thread can hand the canvas
on to a rendering thread (as an `OffscreenCanvas`) before a context exists there, and that thread could show a frame
whenever it returns to its own event loop, while the game thread loads. It would need the rendering thread's loop
turned into a callback a frame, every GL call made from that thread, and a frame queued between the two threads.
The siblings have no rendering thread: UE2 is single-threaded; UT2004's page runs its engine on a thread of its own
that owns the canvas (that is what the `OffscreenCanvas` is for: the engine draws off the browser's main thread, not
on a second thread), and it shows frames during a load by giving the browser control in the middle of it (Asyncify,
with explicit swap control and an offscreen back buffer); this page has no Asyncify. Owner's choice (17 Nov): no
rendering thread and no loading movie in the page, for less latency and fewer ways to fail.

**Movie textures.** A `TextureMovie` (a movie stored in a package and played on a material) names Epic's
`UCodecMovieBink` as its decoder. Without Bink's SDK that class now hands the movie's bytes to a decoder the launcher
registers (`FMovieTextureDecoder`, `GCreateMovieTextureDecoder` in `UnCodecs.h`); LibavMovie's reads them from memory
(any container and codec it plays), draws each picture into the texture's render target on the rendering thread and
resolves it there. No retail or corpus package has one, so the console command `MOVIETEXTURE <movie>` builds one from
a movie file and `MOVIETEXTURE SHOT` saves it as a bitmap: `UT_loadmovie1.bik` on DM-Deck reads 1280x720, 30 frames
a second, 2.37 s, and the two shots match FFmpeg's own decode of the movie's frames 33 and 66 at 46.4 dB; the
Windows build under wine the same (frames 10 and 25, 46.4 dB). A map of the owner's with a movie texture is the check
still to come.

**Found on the way.**
- The OpenGL renderer asked about a program it is still linking once a frame by the game's frame counter, which
  stands still while the game thread waits for the startup movies: their draws were skipped for good (the screen
  black). It counts the frames it ends itself now.
- The canvas takes a texture's values as linear and writes them back with the display gamma (a colour texture is
  sampled as sRGB); the picture is drawn with a gamma of 1, the overlays with the display's. Against FFmpeg's own
  decode of the copyright screen: 0, 128 and 255 come out as 0, 126 and 253 (36 dB, the rest the mouse cursor).
- The walks run without movies (`-nomoviestartup`, and any switch with "nomovie" in it leaves the engine without a
  movie player); `UT3_MOVIES=1` runs them with movies, `UT3_GDB=1` runs a Linux build under gdb (an interrupt prints
  every thread's stack).
- FFmpeg's headers are now read with 8-byte packing: the Windows builds default to Epic's 4-byte packing, and the
  structures with 64-bit members came out with other offsets than the libraries' (every movie ended at its first
  picture there, the log read "0x1280" for 1280x720). Linux and the page align as FFmpeg does.
- A movie's texture deleted right after the frame that drew with it made the next scene's resolve
  (`glBlitFramebuffer` in `CopyToResolveTarget`) never return in Mesa's software renderer (llvmpipe 26.0.8, which
  serves the native build and wine alike): every time on the Windows build under wine (OpenGL, four samples), once in
  eighteen runs on Linux, never with `-gltrace` (whose read-backs wait for each target). The driver's own caches
  handle the deletion (framebuffers by GL name, no texture cache). The player keeps its texture now; a picture of
  another size replaces it and the old one goes a frame later. After it: Windows two runs and Linux three, all clean.

## The editor on a real Windows machine, and one Windows exe

The owner's first run of the hand-over folder's editor on Windows (`UT3Ed.exe editor`, as the README said) stopped
at once: "Failed to find file for package Core for async preloading". Reproduced under wine on a copy of the folder.
- The editor looked for the script packages where a development tree has them (`[Core.System] ScriptPaths`,
  `..\UTGame\Script`); only `-seekfreeloading` sends its package paths to `CookedPC`, and the walks and the wine
  script passed it while the README's Windows line did not. An editor started on a cooked game folder (`Core.u` in
  `CookedPC`, as retail installs it) now reads the cooked packages by itself, as the game already did;
  `-noseekfreeloading` refuses. Checked: the same command reaches "Editor engine initialized".
- The crash report had no function names although `UT3Ed.pdb` was beside the exe: the exe named its debug file
  `UT3.pdb` (with the build machine's folder), and Windows took the game's `UT3.pdb` of that name, which belongs to
  another build. Every Windows exe now names its file without a folder (`/PDBALTPATH`).
- With `-USERDIR=` naming a folder that is not there, nothing was written at all (no log, no inis): making a folder
  tree handed each partial path to `MakeDirectory`, which takes a folder of the install into the user's folder again,
  and `<user>\Binaries` cannot be made while `<user>` is not there. Where the user's folder existed, the same left a
  stray `Binaries` folder in it (run trees had them). Both file managers now make the path's folders as the system
  reads the path ("." and "folder\.." taken out), each as it is. On Linux the stray folder had been doing a job:
  Unix walks a ".." through the folders that are there, so `<user>/Binaries/../UTGame/Logs` needed `<user>/Binaries`.
  The part of a path under the user's folder is now read by name there, as Windows reads every path.
- The owner's choice: one Windows exe with the editor in it. `windows-ref` now builds UnrealEd into `UT3.exe` and
  `windows-ed` is gone; the editor on Windows takes the Windows client and Direct3D 9 for its child-window views,
  whatever the game uses (the renderer starts before `GIsEditor` is set, so the editor token is read there). Linux
  keeps two binaries: an editor in the game's binary would make the game need the system's 32-bit GTK 3 to start.
  The page keeps its own build (`wasm-ed`), which is 12 MB larger. The hand-over folder has `UnrealEd.bat` and
  `PlayMap.bat` for Windows, as it has scripts for Linux.

## The web editor makes a map and plays it in a tab of its own

- The owner's goal for the web editor: make a map, save it, and start it from the map list of another tab; the
  editor's Play opens the game in a new tab on the map, and a refresh of that tab plays it as last saved.
- One page for both: the browser's storage is per origin, so the editor is not a page of its own (it was assembled
  beside the game's on another port) but the game's page with the editor build beside the game's binary
  (`SDLLaunch-editor.*`, loaded on `?editor=1`, as `?debug=1` loads the debug build). The two tabs share the
  page's package cache and its user files.
- Where maps are kept: a page has no user folder, and the game finds a map anywhere under `UTGame/CookedPC`. The
  editor in a page saves in `UTGame/CookedPC/CustomMaps` (where an uploaded map goes too), whose `*.ut3` the
  front end keeps in IndexedDB (`userFiles`) and lists in its map list (`mapList.folders`). An uncooked map plays
  in the cooked game as on Linux (`-useunpublished` there; the page reads every folder under `CookedPC`).
- Play saved, then nothing: the Save As dialog opened from the tool bar took no click and no key. The page's input
  reaches the toolkit as calls queued to the engine's thread (the toolkit registers its callbacks from that
  thread), the tool bar's command runs inside the click's call, and Emscripten does not run a thread's queued calls
  inside one of them (a guard against recursion): the dialog's loop asked for the next ones and got none. Dialogs
  from menus worked because a menu's command is a pending event, run from the main loop. Each input callback now
  hands a copy of its event to the application's pending events (`tools/dev/build-wx3-wasm.sh`).
- A name typed without `.ut3` was saved without it (the page then refused to keep `DM-WebEd`): Windows' file dialog
  adds the filter's extension and GTK's and the toolkit's own do not. Save As adds the map extension to a name
  without one, which changes nothing where the dialog already added it.
- The front end's `?map=` link fills the launch and waits for the Start click; only an invite launched by itself.
  `&launch=1` makes a map link launch as an invite does, and the play tab is such a link, so its reload plays the map
  again without a click.
- The tab is opened while the click that pressed Play still allows a window to open (the save comes first and takes
  well under the browser's few seconds), then pointed at the map once the file is in IndexedDB; the store takes a
  file the editor names at once (`persistPath`), not after the scan's quiet second.
- Checked: `tools/web/page-boot.sh` with `UT3_BOOT_QUERY='?editor=1'` and its new `type`, `tabwait`, `tabshot` and
  `tabreload` steps (the brush, a player start and a rebuild by the editor's commands, Play, the name typed into
  Save As, the play tab brought up and reloaded), and the front end's `ut3-wasm-editor.spec.js` (the same, and the
  map in a new tab's list). The two engines in two tabs of one headless browser took 6.1 GB at their peak.

## The web editor's views on one canvas

- A page has one canvas for the engine (a WebGL context cannot draw into other canvases), and the editor has four
  views, the Generic Browser's thumbnail view and the views of other tools. Before, the canvas lay over one view
  at a time and the others drew nothing.
- Now every view keeps its own render target at its own size and the canvas lies over all of them; the renderer
  shows each view in its place (`GRHIPageViewRect`, answered by the SDL client from the toolkit's window places).
  The renderer already drew every viewport into one back buffer as large as the largest and copied it to the
  viewport's window, which is the model here too.
- The toolkit's floating windows (the browsers' container among them) lie above the page's main window, and a
  canvas under them could not show a view inside one. The canvas lies over all the toolkit's windows and the page
  clips it every frame to what of the views no toolkit window above them covers; the editor tells the page each
  view's place and the toolkit's page window it lies in. The clip also routes the pointer: where the canvas is
  clipped away the toolkit's own elements below take it.
- The views went black one after the other: during a drag in one view the others are not drawn, and a worker's
  canvas did not keep their pictures from one frame to the next (`preserveDrawingBuffer` asked for it). Each view
  now keeps its last frame in a texture of its own and every present shows all of them.
- The toolkit's "display" is its main window element's own size, and the editor fits its frame to that every
  frame: a frame restored at a desktop's size makes the page's layout that large. Screenshots taken while a map
  loads show the toolkit unpainted (the engine's thread is loading; nothing paints).
- Menus: wxUniversal sends a menu item's command and closes the menu after it, so the dialog a command opened ran
  under the open menu; the toolkit script closes the menu first. The port's `PopupMenu` returned at once and
  UnrealEd's context menus are its callers' locals: it now waits for the menu to close, as a dialog does.
- WebGL has no polygon mode, and wireframe drew filled (the top, front and side views were solid teal and olive).
  A wireframe draw of triangles is drawn as the triangles' edges, from a line list made once per range of an index
  buffer (the indices read back from the card) and kept until the buffer is written; the top view then matches the
  Linux editor's.
- The Generic Browser's trail of copies of itself, a step of (21, 83) each: wxUniversal scrolls a window by copying
  its pixels, and the port's blit read its source in the top-level canvas's own pixels, without the source window's
  place in it, so each scroll of the list copied the browser's corner into the list. With the read fixed, the copy
  still landed outside the list; in a page the scrolled window is drawn again instead.
- The Generic Browser's thumbnail view showed another view's picture: it presented once while the map loaded (its
  draw returns early without a world) and kept what the shared back buffer held, and its background tile draws
  nothing in a page, so the thumbnails it draws later lie over that picture. A view now draws over its own last
  frame, as over its own back buffer on Direct3D. On the way: a sampler set with no texture left the last texture
  bound (OpenGL samples it; Direct3D samples nothing); it is unbound now, and a game view drawn with and without the
  change differs only in what moves (the weapon's sway, blinking screens).
- Open: the Generic Browser's background texture draws nothing in a page (on Linux it is the dark grey behind the
  thumbnails).

## A flat brush that became a slab across the map

The stop on VCTF-CBP3-InDust (`check(!Force.ContainsNaN())` in the hoverboard's forces, every run within two
minutes) and WAR-Islander's "outside the world bounds" lines, retail none.

- Where the number came from: `NXCOMPAT_NANCHECK=<speed>` in the environment makes the physics layer look at every
  moving body after each part of a step and report the first whose numbers are not finite or whose speed is over
  the one given, with what it belongs to (the engine names a body through `GNxCompatDescribeBody`), the last
  steps of a body with wheels, and the deep contacts of such bodies with what they touch. The board's numbers
  stopped being numbers after its place had reached 10^14: the end of a runaway, not its start.
- The runaway began at once and was not the boards': every vehicle of the map had a speed of 1,000 to 5,000 units
  a second after the solver's first step, all along one axis, from contacts 470 to 510 units deep with one box,
  `BlockingVolume_73`.
- That volume's brush is one flat polygon (256 by 32 units, no thickness). `KModelToHulls` makes of its one plane
  the part of the world the plane cuts, four corners 524,288 units apart, and `HullFromPlanes` returns before it
  gives such a hull its box. The cooker makes a box about flat points, and the engine reads a hull of eight corners
  as a box shape: a slab 52,000 units thick across the whole map, with every vehicle inside it.
- What the real library does (`tools/dev/physcall`, new cases): `flat` cooks points without a volume. PhysX 2.7.3
  makes a box about them as far to each side of their middle as they are long, a twentieth of their shortest side
  thick where they have no size (for a sheet turned away from the axes it makes nothing); `inside` puts a body 440
  units inside such a slab: 2.7.3 throws it out at 1,454 units a second in the first step, and the layer does the
  same to three digits. So retail cannot have had the slab.
- It has not: the map's own data for the volume holds no hull and no cooked data, as the editor saved it. Epic's
  `AddConvexPrim` from 2009 on drops a hull that has no box (`!c->ElemBox.IsValid`); the January 2008 source lacks
  the check. It is in now.
- The layer's cooker follows 2.7.3 for flat points too (it had made hulls of any size from them, 10,000 units
  across in this case), gives a sheet thinner than two skins that thickness, and refuses a cooked hull that lies
  far outside its points.

Checked: VCTF-CBP3-InDust with eight bots three times for 200 s with the check at 200 units a second: no body
reported, no deep contact, no stop, no fall; WAR-Islander four times for 70 s and once for 110 s with the play
census (7 kills, 13 to 16 vehicles): no body reported and no "outside the world bounds" line (27 to 84 a run
before). physcall's other cases differ where they did before.

## Sleeping bodies, grown hulls, and a Leviathan that was tested in the wrong place

The Leviathan "resting 11 units low" (WORKLIST 11) was not a rest height. What the call-level comparison with the
PhysX 2.7.3 library (`tools/dev/physcall`) and the records of both builds showed, in the order it came up:

- The test made its Leviathan beside a vehicle factory of vCTF-Sandstorm, where every other vehicle fits. A
  Leviathan is some 1,100 units across: there it stood with its tail on the factory's own Viper and in the
  structures behind, in the ground when placed lower, and inside tall blocking volumes on the one stretch of flat
  terrain the map has. Both builds threw it (1,000 to 1,700 units a second on 2.7.3), and where it came down
  decided what the record called its rest. `leviathan.txt` now drives the Leviathan that stands on its own
  factory's pad in WAR-Torlan_Leviathan (a script names its map; `tag` records an actor the test did not make,
  `near` lists what stands around one, a record line says whether the body is awake). There both builds rest at
  -7015.
- Hulls: 2.7.3 grows every hull the engine cooks by the skin width. The layer's were 1.25 units thinner; its
  cooker now uses PhysX 3.4's inflating hull builder (physcall `surface`).
- A capsule weighs as a cylinder of its whole length (physcall `mass`: equal to seven digits now).
- Who is awake: on the reference the factory's Viper was still settling when the test's Leviathan landed on it
  and woke it; the layer's Viper had fallen asleep, lying tilted. 2.7.3 starts the time to sleep again for every
  force that may wake; the layer woke only bodies that slept, so a hover vehicle held up by its own forces dozed
  off 0.4 s after touching down. The other way round, the layer's wheels woke their body every step and no
  parked car ever slept (the reference's sleep 1.5 s after they are dropped): every parked vehicle of a map cost
  its rays and its solver rows every frame. A velocity given to a body is no reason to be awake on 2.7.3 either.
  All of it is in physcall's `sleep` cases (96) and in the layer.
- Asleep sooner showed the next thing: the layer let a body down onto the end of its suspension a twentieth of the
  way per step, the library seven tenths in the first step and three tenths after. A Leviathan (its springs carry
  a hundredth of it) took two seconds and stood high when it fell asleep first. And PhysX 3.4 lets a body sleep
  on the sum of its last velocities, which is nothing for a body bobbing on its springs: a Scorpion stopped 2
  units low, at the bottom of a swing. A body on wheels now stays awake while it moves more than 0.03 a second.

What is left of the Leviathan: on its pad it pulls away faster on the layer (243 against 190 units a second after
1.3 s of full throttle), tops out 5 % higher (414 against 394) and brakes later, 260 units apart after the test's
drive. The wheels report the same slips and impulses on both builds in those frames. At the level of single calls
a body built like it (physcall `heavy`: 208 units of mass, six wheels of 1.8, springs of 50, the engine's tire
curve) moves 24 % less on the layer than on the library when it stands on the ends of its suspension under the
game's gravity, and 3 to 5 % less with small wheels, half the gravity or springs that carry it. The two levels
do not agree yet, and the game's difference is not explained.

Checked: physcall, 512 cases, 89 differ (the 74 kinds known before, and the `heavy` ones); every vehicle script on
the new build against the reference's record: Scorpion 33 apart (31 before), Hellbender 36 (24), Goliath 37 (22),
SPMA 3 (3), Paladin 37 (54), Nemesis 21 (11), Scavenger 23 (24), Nightshade 156 (178), Darkwalker 179 (191); the
flying ones as before until they strike something.

## A wheel that meets a ledge

The Nightshade's and the Darkwalker's "headings that wander" (WORKLIST 11) begin at one place: both builds fly
level and equal to a unit for a second, then run onto the edge of a raised platform at 700 units a second.
physcall's new `ledge` cases put a body on four wheels (a hover vehicle's or a car's) onto a step in the ground:
- up to what the suspension takes the PhysX 2.7.3 library and the layer agreed already;
- a step higher than the travel left: the library moves the body back out, 0.7 of the way per step, and gives it
  no speed for that; the layer gave it the speed to get there, 1.2 to 1.8 a second upwards, the body flew, its
  hull struck the ledge and it was thrown back. The library's spring is pushed in no further than its travel;
  and its ray, when it starts inside a box, does not see the box: wheels whose rays start below the ledge's top
  stay on the ground under it. All three are in the layer now (`NpWheelShape::Finish`, the ray's filter); what
  moves the body counts as the wheel's load, without which the SPMA, whose outer wheels pass their travel in a
  turn, turned too far (16 units from the reference instead of 3).

Checked: physcall, 532 cases, 97 differ (the ones known, and the first steps of the ledge cases with stiff
springs); every vehicle script again: Goliath 11 apart (37), Nemesis 9 (21), Manta kicked 3 (9), Cicada 232
(561), Raptor 192 (405), Scorpion 32, Hellbender 35, SPMA 3, Paladin 37, Scavenger 23 as before; Nightshade 153
(156), Darkwalker 263 (179) and Leviathan 282 (252) are not better: for the first two what remains is the hull on
the platform's edge.

## Shadows on OpenGL: Direct3D's hardware filter, and that there were none before

WORKLIST 18's last gap. Direct3D 9 on a card that can samples the shadow depth as a depth texture with the
comparison and the filtering done by the hardware, and retail's shader cache holds the shaders written for that
(the "...HwPCF" types). The OpenGL renderer had said no to it and taken the engine's other path.

- A view to see it in: three vehicles the physics test drops on the paved ground beside a factory of
  vCTF-Sandstorm, seen by a spectator put there by an exec file (`tools/dev/phystest/view-vehicles.txt`; the frame
  tools take `-phystest=` as any switch). That is also WORKLIST 19's pinned view of vehicles.
- In that view the OpenGL renderer drew no shadow under any vehicle, where Direct3D draws them. Without hardware
  filtering the engine always takes its branching filter (`ShouldUseBranchingPCF`), with the comparison done by
  hand on a colour target, and that path leaves nothing on this renderer, on NVIDIA and on Mesa alike: the depth
  it samples is right (read back: 0.31 to 0.42 under the vehicles, 1 around), the translated shader reads as the
  HLSL does. The cause is not found (BLOCKERS). No OpenGL build, the page included, has had dynamic shadows.
- The hardware filter, now in: the shadow depth is a depth texture with `GL_COMPARE_REF_TO_TEXTURE`, drawn to as
  the frame buffer's depth attachment; the pixel shaders of the hardware-filter types get a `sampler2DShadow`
  where Direct3D's bytecode has a plain sampler (`textureProj`, `textureLod` and `texture` with the depth as
  third coordinate, the one number read as every component). The bytecode does not say which sampler that is:
  the engine names the shader type it creates a shader for (`GRHIShaderTypeBeingCreated`), and the translator is
  told the register the constant table calls `ShadowDepthTexture`. A sampler object would switch the comparison
  off (it has a mode of its own), so such a texture is bound with its own filtering. OpenGL 3.3 and OpenGL ES 3.0
  have all of it; `-NOHWPCF` gives the other path.
- With it the vehicles' shadows are there, uniform and branching filter alike, on NVIDIA and on Mesa's software
  renderer, with no OpenGL error under `-glcheck`. The Windows exe's OpenGL against its own Direct3D 9 in that
  view (`AB_OURS=sdl-gl tools/dev/ab-frames.sh`): 2.6 % of pixels differ by more than 2, edges only, the shadows
  the same.
- The shader pairs of the new shadow shaders are on the list the game ships: a census over six maps at two
  quality buckets took it from 4,946 to 4,953 pairs, the last eight runs found nothing new.
- In a page (Chromium, WebGL 2 on ANGLE) a vehicle called up in a match has its shadow on the floor with the
  hardware filter and none with `-NOHWPCF`; the browser's console has no WebGL error.

## Texture levels a page kept twice

OpenGL ES and WebGL give no texture level back, and streaming copies the levels a texture has into the larger
texture that replaces it (`RHICopyMipToMipAsync`): so the renderer kept every level it was given, of every
texture, in memory beside the card's copy. One more thing reads levels: a composite texture is put together from
its parts' levels (`RHICopyTexture2D`; the players' characters), and the character merge holds those parts
resident first (`bForceMiplevelsToBeResident`). In a page a texture only ever streams in, and one that has all
its levels is never replaced: the engine now says at creation whether a texture's levels may be read later
(`TexCreate_LevelsCopiedLater`: a streamed texture that can still change, and one held resident), and the
renderer keeps levels for those only; a level read that was not kept is black and the log says so. A spectator's
view of DM-Deck through OpenGL ES with the textures encoded again (`-gles -gltranscode=etc2`, the page's rules):
859 MB resident before, 749 MB now, the frames equal to the pixel. A bot match showed the composites (65 part
textures read with nothing kept, at first); with the rule for textures held resident it reads no level that was
not kept.

## A dedicated server compiles no shaders

A material no shader cache holds was compiled wherever it loaded, on a dedicated server too: CDOM-CBP3-Enslaved
took 196 s to load there the first time, a Jailbreak map stood half a minute after its start while the players'
character materials compiled. `FMaterial::Compile` now leaves such a material without shaders on a dedicated
server (`GIsServer && !GIsClient`): its shader map is there, empty, and is not written to the local cache, as on
a build without a compiler. With an empty local cache DM-CBP3-Radiant loads in 0.4 s and CDOM-CBP3-Enslaved, which
has terrain, in 0.7 s, JB-Makoy in 1.4 s, each without a warning about a material and without writing a cache. (Where the compile does happen, on a
client, it runs on every processor: "On several threads" in `analysis/hlsl-compiler.md`.)

The other open item about the dedicated server, frames of 36 to 43 ms once in about every thirty at its 30 Hz
tick, was the test's own logging (nine lines a frame, each flushed): the Linux server on DM-Deck with eight bots,
logging as usual, made 1,151 frames of 33.27 to 33.55 ms in a row (the physics test's record of every frame's
game time).

## The simple renderer in an OpenGL ES 2 session

SimpleGL was meant for a context with nothing newer than OpenGL ES 2 (WebGL 1), and until now it ran in UT3GL's
session and left more than a third of a frame to translated shaders. It now asks for that context and draws with
its own programs only (`analysis/gles-fallback.md`, "The OpenGL ES 2 session"): the mobile pair for static and
skeletal meshes and for translucent materials, and GLSL ES 1.00 written after the engine's HLSL for particles,
the canvas and the copy that ends a frame, fed by the names in the Direct3D shaders' constant tables.

What turned up on the way:

- The page never got WebGL 1: the web build linked with `-sMIN_WEBGL_VERSION=2`, and Emscripten then creates
  WebGL 2 whatever version the context attributes name. The log said "OpenGL ES 3.0 (WebGL 2.0 ...)" under an
  OpenGL ES 2 session, whose extension names do not exist there, and the scene was black.
- NVIDIA's and Mesa's drivers answer a request for OpenGL ES 2 with an OpenGL ES 3.2 context, so the desktop
  cannot show what WebGL 1 lacks. The first WebGL 1 frame had every texture smeared: static meshes carry their
  texture coordinates as half floats, which WebGL 1 does not have in a vertex stream. The engine has the answer
  (it converts at load when the renderer reports no `VET_Half2`).
- The weapon in hand was white. The simple programs unpacked normals as 0 to 1 where the stream gives 0 to 255;
  with the sky light a normal 500 times too long gives a weight some 65,000 times too large. Light-mapped geometry
  never used the normal, which is how it stayed hidden, and it is what made sky-lit pickups too bright before.
- With no pass per light, players and weapons were lit by a sky light that held only what the light environment
  had not given to its directional light. `GRHINoLightPasses` makes the environment keep everything in the sky
  light.

A bot match on DM-Deck and the front end's menu draw in headless Chromium's WebGL 1. Terrain, decals, foliage
and height fog have no program yet; the worklist's row 6 and BLOCKERS carry them.

## Textures that arrive while the game runs

A page used to fetch every file a level's textures stream from before the level started (`appAsyncIOWillRead`,
behind the loading screen), and to keep that small the tree held each texture's larger levels a second time as a
file of its own. Both are gone. The level starts with what the map carries (textures up to 64x64); the texture
packages arrive in the background and the streaming manager, which never needs a level at a given moment, reads
from a package once it is on the device.

- **Engine.** `appBackgroundFileState(file, priority)` (Core): the state of a file read during play, from memory;
  a file not here is asked for through `GBackgroundFileHook`, which the page build sets (`Launch.cpp`, the front
  end's `ue_bgfile_fetch`). The page is asked about a file on its way twice a second, one file every hundredth of
  a second at most. `UTexture2D::CreateResource` asks for the texture's file; `UpdateResourceStreaming` starts an
  increase only when `appTextureFileIsHere` says so, with the texture's priority (just drawn first, then by
  missing levels). Where nothing can be kept (a browser without storage for the site, `-nobackgroundfiles`, any
  platform without the hook) the earlier behaviour stands.
- **A share of the frame.** In a page the thread that asks for a level reads it too. The streaming manager times
  that work and, past `StreamInBudgetMs` (4), starts nothing more that frame and leaves textures in the middle of
  a change for their next turn.
- **Front end** (branch `feat/ut3-target`): the `bgfile` module (the engine's two questions, main's queue by
  priority, the cache worker's store), reads in parts, a kept read handle, and a `bulk` dependency rule that says
  `"prefetch": false`, so the page's prefetch does not pull a map's fifty texture packages beside the map.

What the measurements changed. The first run streamed 276 textures in five seconds with 264 ms of stream-in work
in one frame, although nothing waited for a download any more. The file layer of the page makes a file resident
in the engine thread's memory at its first read, whole: a texture's 700 KB cost the 100 MB package around it.
Reading only the bytes asked for removed that and was slower at first (25 ms a texture: every read opened the
stored file again, several trips to the browser's storage); with the file's handle kept open between reads a
texture costs 3 to 6 ms.

DM-Deck with four bots from an empty browser profile, the page served from this machine (uncompressed tree, so
the numbers are the engine's and the page's, not a network's), 1024x768, Quadro P620:

| | Level up after Start | The 15 s after |
|---|---|---|
| Every package fetched first (`-nobackgroundfiles`) | 16.7 s | 60 fps from the second window on |
| Textures in the background | 9.8 s | 55 to 60 fps while 290 textures stream in; frames up to 40 ms |
| The same before reads in parts | 10.2 s | 15 to 49 fps for 10 s, frames up to 117 ms |
| A returning visit (everything stored) | 6.8 s | 57 to 60 fps; no frame with more than 31 ms of stream-in work |

Open:
- One frame with some 250 ms of stream-in work in the first five seconds, in every first visit and in no
  returning one: a read that waits behind the page's cache thread while it writes the first downloads (it yields
  every 50 ms, and two downloads write at once). Served from the machine itself a gigabyte arrives in ten seconds, which a network does not do; what it
  is on a real connection is not measured.
- A published site serves the packages compressed, and the cache thread decodes each whole before it stores it:
  a read can wait for that too. Not measured (the test tree is uncompressed).
- A package the browser's cache evicts for room stays "here" for the engine, whose next read of it is then a
  download inside a frame.
- The reads are still on the engine's thread. An IO thread needs the page's file layer to serve a second reader.
- Textures encoded for phones (ASTC or ETC2 at load, on worker threads) are not built.

## The first seconds of a first visit

A profile of the first seven seconds after DM-Deck comes up on a first visit (every thread sampled; the frames
longer than 60 ms): 16 frames, 3.85 s in all, the longest 975 ms, and almost half of that in reads waiting for the
page, under `UWorld::FlushLevelStreaming`. Not texture streaming: the game's script blocks on the players'
character packages when a match starts ("During initial character creation, block on loading character
packages", `UTGameReplicationInfo`), which on a first visit meant downloading them with the game stopped.

- A package queued for async loading whose file is still on its way is not opened in a time slice
  (`FAsyncPackage::WaitsForFile`), and a block the script asks for is not taken while such packages wait
  (`UGameEngine::Tick`): the match runs, the packages are asked for ahead of every texture's, and they load in
  slices once they are here. A streaming level that has to block still does. A load that has to finish at once
  (`FlushAsyncLoading`) reads the file, and waits for it, as before.
- The page's file layer takes an async loader's reads in parts as well (large reads, from the first byte on), so
  such a load no longer brings a whole character package into memory in one frame.
- A package the browser's cache evicted is asked about again before it is read (every two seconds at most) and
  comes back through the background, not through a read that waits.
- No package is served compressed as a whole file (the owner's decision): nothing is decoded on the page's cache
  thread when a package arrives.

After: 10 frames longer than 60 ms in the first eight seconds, 1.6 s in all, the longest 287 ms. What is left in
them: shader programs linked at their first draw (30%; the pairs the shipped list does not know, and the ones
still linking when the level comes up), `UObject::LoadConfig` of what the match spawns (13%), reads waiting for
the page's cache thread (12%: it flushes each stored package, 30 to 195 ms a flush, and a read that arrives then
waits; measured). From the second five seconds on the page holds 52 to 60 fps while the textures stream in.

## Terrain, trees and grass in the simple renderer

The OpenGL ES 2 session drew no terrain: a hole wherever a map has one. Three kinds of geometry got programs
(`analysis/gles-fallback.md`):

- **Terrain.** A terrain's material is no single material: the engine compiles the sum of its layers, each layer's
  material mapped over the terrain's plane and multiplied by a channel of a weight map (`TWeightMap<n>`, a texture
  parameter; four layers a map, the first in blue). The engine now describes that for the simple shaders
  (`DescribeSimpleTerrain`: per layer the base texture its material would get from the heuristic, the weight map
  and channel, the mapping), and the program adds up to four layers and multiplies by the light map. A layer whose
  material is an instance names its textures by parameter; they are found through the material the instance is
  made of.
- **Trees.** SpeedTree's four vertex factories, each written after its HLSL with the wind, without the leaves'
  rocking. The lowest world detail, which a SimpleGL run takes, has leaves and fronds off; those stay as asked.
- **Grass.** The engine draws foliage only where the renderer has instanced draws, so the session takes them by
  extension (`ANGLE_instanced_arrays` in WebGL 1; the driver looked them up for OpenGL ES 3 only).

WAR-Torlan in headless Chromium's WebGL 1: terrain, trees and grass draw, no program fails to compile. Not
compared pixel for pixel with the full renderer (the simple one has no fog there, which changes the whole picture).

## How fast the simple renderer is, and why not faster

Measured in the page for the first time since it draws in WebGL 1 (`analysis/performance.md` has the table and
keeps every optimisation found, done or not). It was slower than the renderer it is meant to relieve: a pinned
view of DM-Deck at 68 fps against UT3GL's 113, the recorded demo at 34.5 against 68, and the same at 1920x1080 as
at 1280x720: limited by the engine's thread, not the card.

A profile named three things an OpenGL ES 2 session did on every draw that the other session does not: it bound
every vertex buffer and set every attribute again (no vertex array objects: 15% of the frame), asked the context
which states were on at every copy (7%), and set every uniform of the mobile program whether it had changed or
not. Vertex array objects are an extension in WebGL 1 as instanced draws are; the states are the driver's own to
know; a uniform is compared with what the program holds first. With a fourth, smaller one (the binding of the
draw before is tried before the map), the pinned view is at 108 fps and the demo at 49.4.

What is left is not the renderer's code. WebGL 1 has no occlusion queries, so the engine draws everything in the
view's frustum, 2,650 draws a frame where it draws a few hundred with queries, and still runs the depth-only pass
and the light passes whose draws are then dropped. The owner parked SimpleGL here.

## A first visit, in a browser that compiles shaders in parallel

The headless browser of the tests has no `KHR_parallel_shader_compile`, so there a program that is not ready
holds the frame; a browser window with ANGLE's OpenGL backend has it, as people's browsers do, and is the truer
picture of a first visit's first seconds. Its frames over 60 ms in the first eight seconds: 13, 2.08 s in all,
41% of it reads waiting for the page's cache thread, 27% a `SaveConfig` from script.

- The cache thread flushed every package after writing it, 30 to 195 ms with the thread held. A written file is
  now readable at once and forced to disk in a moment without reads; its index entry says so until then, and a
  session that ends first fetches the file again. Writes turn every 16 ms.
- The game saves its settings when a match starts (`UTGame`: "reset map cycle if we're just starting up").
  `UObject::SaveConfig` wrote the ini and loaded it back into the class and every child class each time, changed
  or not. A save that changes nothing in the file now does neither. (Checked with the `FOV` command: a new value
  is written, the same value again leaves the file's time alone.)

After: 8 frames, 1.22 s. On a first visit the ini is new and the first save still reloads (0.25 s); reads behind
the cache thread are 13% of what is left, programs asked about at their first draw 12%.

Two changes to occlusion queries were measured and not kept (`analysis/performance.md`): fewer queries do not
make UT3GL's frame shorter in the page.

## A first visit on a slow connection

`tools/web/page-boot.sh` can put a connection of a given speed between the page and its files (`UT3_BOOT_MBIT`:
a pacing proxy, all downloads together at that rate). DM-Deck with four bots, first visit, 50 Mbit/s, a browser
window:

| | Level up after Start | Playing | Then |
|---|---|---|---|
| Every package fetched first (`-nobackgroundfiles`) | 190 s | 190 s | a first frame of 2 s, then 58 to 60 fps |
| Textures in the background | 37.6 s | after 70 s and more: the game's "Precaching..." screen was still up 32 s after the level | 53 to 60 fps while packages arrive |
| With characters not waited for (below) | 37.3 s | 41 s | the same; all packages are down after two and a half minutes, and the textures sharpen as they come |

The second row was the surprise. The game makes the first players' custom characters before it lets anyone play
("Precaching..."), from each character family's packages, some 200 to 300 MB for five players; with the block
gone the wait had only moved to that screen. The script already has an answer for parts it cannot load: the
player gets the default character. `LoadFamilyAssets` now gives that answer for a family whose packages are not
on the device yet (and asks for them ahead of every texture's package, so the next match has them); the local
player's arms are still waited for. On a returning visit, or a connection that brings the packages before the
level is up, nothing changes.

## Textures for phones, encoded off the engine's thread

A card without S3TC gets every DXT level decoded and encoded again as ETC2 or ASTC when it is uploaded, and
since levels arrive during play that was 8 s of encoding inside frames on DM-Deck. A level of 128x128 and up now
goes to an encoder thread (three in a page, the processors but one elsewhere; one for ASTC, whose encoder has
threads of its own and a single context). The texture is drawn from its smaller levels until the encoded one is
there (`GL_TEXTURE_BASE_LEVEL`), and finished levels are uploaded at a frame's end, three milliseconds' worth a
frame. `-gltranscodeinline` gives the earlier way.

The Linux build through OpenGL ES with `-gltranscode=etc2`, DM-Deck: 227 million texels encoded on the other
threads, 0.4 s left on the engine's thread (7.6 s before), the last frame equal to the pixel. In the page on this
machine nothing can be said about smoothness: the Quadro has no ETC2, the browser's graphics process decodes each
upload in software, and the engine's calls queue behind it either way.

What the threads encode is now kept (`GLCache/Encoded`, a file per level named by a 64-bit hash of its DXT data,
its size and the two formats; 2 GB at most, `-glencodedcache=<MB>`) and read back on the thread the next time the
level comes: DM-Deck through OpenGL ES with `-gltranscode=etc2`, two runs of 75 s, the first encoded 626 levels
of 128x128 and up (22 came twice within it), the second read 560 of its 650 from disk (the rest are levels the
first did not reach); 36 MB in 1,060 files for that view. A precache cannot do this work: it runs before the
engine, and the encoder is the engine's; what the map carries is small and encoded where it is uploaded. In a
page it is off: the file layer would keep the files in memory, and a store of its own for them is still to come.

## Hand-filtered shadows on OpenGL, looked at again

The record said that without the hardware filter (`-NOHWPCF`: the engine's branching filter, the depth written to
an R32F colour target and compared in the pixel shader) no shadow is drawn on this renderer. That is not so, and
was not so from the change that brought the hardware filter: the hand-filtered frame kept from that work
(`.cache/ab/gl-5-veh-manual`) already has the vehicles' shadows, and is equal to today's to the pixel.

- The pinned vehicle view, hand-filtered against hardware-filtered: 4.4 % of pixels differ on NVIDIA and 4.3 %
  on Mesa's software renderer, all of it the shadows' edges (the two filters have different kernels) and a
  little self-shadowing on the hulls; the shadows on the floor are the same. An OpenGL ES 3 context on the same
  card gives the hand-filtered frame again (0.3 %).
- In a page (Chromium, WebGL 2 on ANGLE) a tank called up beside the camera has its shadow on the floor with
  both filters.
- The translated projection shader, read line by line against `BranchingPCFCommon.usf`
  (`-glsource=<hash>` writes a shader's GLSL to the log folder; the hash is the one `-gltrace` prints): the edge
  samples, the comparison, the refining branch and the modulated shadow's fade are what the HLSL says.
- What made the first finding ("the depth is right, the shader reads right, nothing drawn") true at the time was
  not looked for: it was true before the hardware filter's change and not after it.

What stays: an OpenGL ES 2 session (the simple renderer's) has no light passes, so no dynamic shadows there.

## Wheels again: the order of the rows, the stop as a row, and two faults of the test benches

Three leftovers of the vehicles were on the list: the Leviathan pulls away faster than the reference, a small
motor torque moves a body 13 to 25 % less than on the library, and hover and air vehicles part from the reference
on platforms. Function level first (physcall, the 2.7.3 library against the layer).

- **The order of the rows.** The layer solved each wheel's suspension and then that wheel's tire, wheel by wheel.
  Printed pass by pass, a tire's row saw the body moving at its patch while the suspensions of the pass were half
  done (the first wheel's push turns the body until the others answer): 0.003 of a rim speed of 0.013, and the
  tire pulled that much less. The library's numbers fit nine clean passes. With every suspension of a pass before
  any tire, 25 cases that differed are equal (every small motor case among them), three are a shade worse.
- **The stop at a suspension's end** was made once, after the passes. A body that stands on its stops (the
  Leviathan's springs carry next to nothing) was free to pitch while its tires' rows were solved, then set level
  again: a quarter less speed from the same torque, a third more load reported. As a row of the passes (after the
  wheel's spring) the body's speed is within 1.5 % of the library's. In the game the Leviathan went from 282
  units off the reference to 21.
- **A ledge higher than the travel.** The layer moved the body back by hand, after the passes. The library's
  first step on such a ledge has the pose the layer had, but its velocities say that the rear springs answered
  the move (a push up behind the centre of mass) and that the front gave no more than at rest. A row that asks
  for the way back as a speed, seen by the other rows, and a pass after the integration that takes it back gives
  that: the height through the run is within a millimetre (it gained its speed upwards twice as fast before),
  the same pass makes a landing wheel's reported load right (44,000 off, now 800), and the pass is one sweep,
  last wheel first (the library's body comes out turning about its length; so does the layer's now).

Two faults of the benches turned up on the way, and both had coloured earlier conclusions:

- **physcall did not set the library up as the engine does.** The engine turns "adaptive force" off; with the
  library's default a body that touches N static actors takes 1/N of gravity and of its forces. Every ledge case
  (the ground and the ledge: two actors) was measured that way: a body rested 0.018 higher there and its wheels
  reported half their load, which looked for a while like a rule about wheels. Found by making the reference rest
  on one, two, three and five slabs; fixed by the one parameter. Cases `stand`, `perch`, `near` stay.
- **The scripted test did not repeat.** A dedicated server ignores `-benchmark` (the flag is read on the game's
  own path), so frames followed the clock and the random numbers the time: the same build gave 1,555, 1,073 and
  1,115 for the Cicada in three runs, and the "Viper, 3,737 apart" of the table was one such draw. `run.sh` gives
  `-benchmarkfps=30 -fixedseed` to both builds now: three runs are equal to the byte, the two builds' frames fall
  on the same instants, and the references were recorded again. Several of the day's first in-game readings
  (Manta 115 to 2,979, Cicada 232 to 1,287) were this noise, not the change under test.

Where it stands (physcall, 649 cases, 104 differ: tires on landing, sleep, strikes, the stops' shares of a load,
the grazing ledge cases); the vehicles in the game: `docs/porting/analysis/physx-layer.md`, "Where the vehicles
stand". Open there: a hull on a platform's edge, glancing strikes, the Cicada's lift-off.

## A ragdoll against the reference, for the first time

`ragdoll.txt` (the player, `PHYSTEST_CLIENT=1`): feign death from standing, up again, feign death from a run.
The record has every body of the ragdoll (35) each frame and, once, the shapes the library holds for each (equal
on both sides: the same boxes, capsules and spheres, masses and dampings). From standing the two fall alike: hips
within 2 units and the bodies' fastest speeds 130 and 121 units/s in the first quarter second, lying with the
hips 6 units apart; the limbs lie otherwise, up to 65 apart. From a run the hips rest 43 apart after 115 units.
The plain difference: under the collapsing body the reference's ankles stand on the ground and the layer's sink
8 units into it for a quarter second (a body of 0.05 holding thirty-four others up). Not followed further.

## The graphics card's memory, and a fault in the kernel's log

The frame rates were taken again with the card clean (`performance.md`). What had held 1.2 GB of it was not any
process the driver lists (each was restarted or ended in turn: about 100 MiB together); it went with a restart
of the desktop session. The kernel's log has `Xid 31` (a fault of the graphics unit's memory mapping) from our
`UT3` on 15 Nov and once on 18 Nov at 05:49, minutes after runs with `-gles -gltranscode=etc2` while the change
to a texture's kept levels was being written. The same run on the present build, with `-glcheck`, gives no fault
and no OpenGL error; the one of the 18th is not explained beyond that.

## Asked to certify the physics: what a certificate would need, and five things that were not PhysX 2.7's

The request was to finish the open physics items and certify that all of it works as the original game. A
certificate needs a command that says pass or fail against stated tolerances, so there is one now
(`tools/dev/certify-physics.py`: every case of single calls, every vehicle driven by the player on both builds, the
ragdoll). It says **not certified**, and the day's work is what it took to make it say so truthfully.

**The test drove parked cars.** The scripted `drive` verb set the vehicle's driver without the engine ever giving
the wheels their driven tires: every vehicle ran on parked tires (stiffness 20,000 where a driven Manta has 0 and
a Scorpion the clamped model). The courses now put the player in the seat (`ride`, keys held and released, the
view turned), and the record carries what the game's own vehicle code works with (`V`: the speed ahead, the
throttle it has ramped to), each wheel's contact as the library reports it (`C`) and what the library was given
for each wheel (`D`, again when the tires change).

**The place was not empty.** The courses started beside a vehicle factory of vCTF-Sandstorm. The Goliath was made
inside a blocking volume, then, moved to the pad, it landed on the factory's own Viper and the Scorpion ran its
right wheels up that Viper's hull at 390 units a second. Every large difference of the first two rounds (up to
1,800 units) began at such a meeting. `near` lists every colliding actor of a map: the map has no clear circle of
more than 950 units at the level the game is played on, so the courses are short now and keep to terrain.

Then, at the level of single calls (physcall, the 2.7.3 library against the layer):

- **A body's hull and its wheels are one solve in PhysX 2.7.** A body on two driven wheels and a skid under its
  nose pulled away at half the library's speed: the layer ran the wheels' rows and left the hull to PhysX 3.4
  afterwards, so the suspension held the nose up against nothing and the tires did not know the skid rubbed. The
  hull's contacts of the last step are rows beside the wheels' rows now. They only hold and rub for the wheels to
  see; PhysX 3.4 still gives the push. Which wheel of a pair carries more (132 and 155 on the library, the other
  way round on the layer) turned out to follow the order of the hull's points: both libraries take them as they
  stand on the shape. Where the rubbing is seen took the longest: clamped tires behave as if they saw it in every
  pass, soft tires as if one wheel saw it once (a body on four soft tires and its belly stays where it is on the
  library, and drove off when the tires saw the friction in every pass). In the body's last pass, before the
  clamped tires and before the first wheel's tire, fits every case within 0.4 of the library's speed (1.9 to 3.4
  before); it is a fit to ten cases, not a reading of the library's order.
- **Friction is shape by shape in PhysX 2.7.** The probe's sliding case had no friction at all, so friction had
  never been compared. With materials as the engine makes them a box on its face slows twice as fast as a ball on
  both libraries (two points of a patch rub, each with the friction times all the patch is held with). A body on
  two or three balls slows as one ball on 2.7 and twice as fast on PhysX 3.4, which joins every pair of shapes
  between two bodies into one patch for its solver, unless the pair is one whose contacts are shown to the
  program first. All pairs are shown now; nothing else moved.
- **A turned box is a box.** The engine reads every cooked hull back and makes a box shape of one that has eight
  corners and twelve triangles on three axes. PhysX 2.7's cooker grows a turned box into just that; PhysX 3.4's
  cuts its edges off (twenty corners), so turned box brushes were hulls here and boxes in the reference, and a
  box in a box is parted gently where a hull is thrown. The layer moves the eight corners out itself. Beyond some
  25 across the 2.7 cooker's hull comes out a little out of true and stays a hull; that line is not one size
  (searched: turned boxes of 96 sizes), so the layer's line at 25.25 is right for all but two of them.
- **A braked car on a slope.** The comparison allowed 1 % of the range of all of a case's values together, and a
  line that holds loads of hundreds beside speeds of hundredths hid this: on ground that rises one in twenty a
  braked car stands on the library and crept down at a step's fall on the layer (let go, slid a step, caught).
  With the clamped model the library's slip along counts what the step's forces add, as the angle across already
  did. The comparison now gives every column its own range: 356 of 1,030 cases differ where the old measure said
  256 of 1,022. That is the same layer, measured properly.
- **A landing.** PhysX 3.4 holds two shapes from its contact offset out (0.02 a shape) and spread a landing over
  four steps more than 2.7, which holds them from where they touch.

**What the game does with a standing car.** On clean ground the Scorpion's whole course ends 25 units from the
reference's, and the first thing that differs is the pull away: the game's throttle code takes one branch when the
car's speed ahead is above zero and another when it is not, and a standing car's speed is never exactly zero. On
the reference it swings between -1.3 and +1.3 units a second for as long as the car stands on uneven ground (the
wheel loads go 144, 163, 144 with a period of 0.7 s and do not die away); on the layer the car comes to rest
within a second. So the reference's first frame of throttle is 0.037 and the layer's 0.007, the reference's car
yaws three degrees as it leaves and is 8 % slower after 0.7 s. On level ground both stand still and at the level
of single calls a Scorpion-like body comes to rest alike on both (physcall `rock`). Why the reference keeps
rocking on uneven ground is not found.

Two more from the cases that were written to look for the rocking:

- **A wheel whose top lies exactly in a surface.** A ray that starts inside a box does not meet it on PhysX 2.7
  (the layer had that), and one that starts in its surface does. The body's resting height on its stops put the
  wheels' tops at a ledge's height to the last digit: of the two front wheels one was held and one was not, and
  the body went over (8.0 a second kept on the library, 2.6 left). The ray starts a hair above the top now.
- **A ray that ends on a face looking sideways** (the Viper's hull under the Scorpion's wheel) pushes along that
  face's normal on both libraries, and a body sliding into such a face is slowed alike (`steep`): not a
  difference. The slanted ledge cases, which seemed to show one, had their ledge under the body from the start.

Where it stands (the certificate): 382 of 1,072 cases of single calls differ; ten of seventeen courses are within
25 units or 2 % of the way (the three cars with clamped tires end 42 to 49 units off after about a thousand: the
Scorpion is within a unit through its pull away and parts while it brakes; the three that fly hover at other
heights from the moment their driver is in); the ragdoll's hips are up to 60 units apart.
`docs/porting/analysis/physx-layer.md`, "The certificate" and "What is open".

## The launcher's dialog templates

The toolchain has no resource compiler, so `tools/dev/mkres.py` now writes the two `DIALOGEX` templates of
`PCLaunch.rc` (`IDD_YESNO2ALL`, `IDD_YESNO2ALLCANCEL`) into the exe's resource file beside the icons, in the binary
form a resource compiler gives them. The editor's and the game's "yes to all" prompts use them: with a default ini
newer than the one generated from it and no `-unattended`, the Windows game asks "Your ini (...) file is outdated"
with Yes, Yes to All, No and No to All under wine, where it showed a plain message box before.

## The web editor: a dragged dialog, the browsers' frame, and a lost context

The owner saw the web editor redraw every control, one after the other, at each step of a dialog dragged by its
title bar (Tip of the Day), and could neither move nor close the browsers' container, which lay over the editor's
menus with no title bar.

- **Why a drag was slow.** The WebAssembly toolkit drew a window again whole whenever it moved, a top-level one
  included, and also drew its owner (the editor's frame) again; and every drawing call waited for the page's main
  thread. Timed in the page (`tools/web/page-boot.cjs`, a script that drags the dialog 200 pixels in 20 steps 30 ms
  apart and counts the page's canvas calls): the first step moved the dialog, then it stood for 1.2 s while the
  editor's frame was drawn again (1,918 canvas calls), then jumped to the end 600 ms after the button was let go.
  Now drawing calls are queued without waiting, a window that only moves keeps its pixels and its owner is left
  alone, and each step costs no canvas call: the dialog follows every step a frame later
  (`Thirdparty/wxWidgets3/wasm-async-drawing.patch`, applied by `tools/dev/build-wx3-wasm.sh`).
- **The browsers' container.** The port gave no title bar to a frame kept off the task bar, which every floating
  frame of the editor is; and the launcher's page loop placed such a frame along the page's right side at every
  frame, so it could not have been moved anyway. A window with a caption now has the port's title bar
  (`wasm-title-bars.patch`), and the loop places a frame when it is first shown and afterwards only keeps some of
  its title bar in the page. The floating frames' size handlers replace the toolkit frame's own, which lays out
  the menu bar where the toolkit draws it, and put their child at the client area's origin a second time (the
  origin is not zero there): `WxFloatingFrame::ChildArea` does both as the editor's frame does. Still open: the
  container's own menu bar (File, View, Docking) keeps its room and is never drawn.
- **A lost WebGL context.** Measuring this, the old editor build lost its WebGL context about 2 s into the editor
  (as the Tip of the Day came up) in 18 boots of 22, headless on Vulkan and in a window on OpenGL alike, with 2D
  canvas acceleration off too; the page's own 2D canvases lost theirs at the same moment, so the whole page's
  channel to the GPU went. Ruled out: graphics memory (540 of 2048 MB at the loss), a GPU process crash (the same
  process before and after), resizing the canvas (held at one size, still lost), large allocations (none above
  16 MB or 4096 pixels). It went away when every WebGL call was slowed by a recorder. With the drawing queued, 17
  boots of 17 kept the context; the cause in the browser is not known, the change that removed it is this one.

## Unreal Console against a PC game: the remote console

Epic's Unreal Console finds PC games with a later protocol than the debug channel this engine has (the 2009 one:
"SA" to UDP 13500, "SR", "CC", the traffic in "ST" packets). The tool of the May 2011 drop (and of 2013, the same
protocol) sends "UE3PING" to UDP 13650; a game answers "UE3PONG" with lines naming the TCP port (DEBUGPORT), the
computer, the game, the game type and the platform, and the tool lists it when the platform is PC, PCServer or
PCConsole; over TCP the game's log goes out as text and each line that comes in is a console command (WindowsTools'
NetworkManager.cpp and WindowsTarget.cpp; the game's side, IpDrv's FDebugServer.cpp, in the same drop). The drop of
January 2008 has the tool without any PC platform, so no tool ever spoke the 2009 channel to a PC.

The debug server now also has this remote console, beside the 2009 channel, opened only when the command line asks
for it (`-remoteconsole`, or `-debugconsoleport=N` on another port): it runs whatever commands reach the port, so a
desktop game does not open it by itself. `tools/dev/debug-channel-test.py --remote-console` speaks the tool's side: a Linux dedicated server and the
Windows build's dedicated server under wine both answer the ping as PCServer, take the connection, run the command
and send its output.

Running the tool itself: it is .NET with a mixed-mode C++/CLI interface (ConsoleInterface.dll), which wine's Mono
cannot run, so it needs Microsoft's .NET Framework. The 2011 tool asks for 2.0 (Microsoft no longer offers its
installer; 3.5 SP1 carries it), and 2.0 and 3.5 install only in a 32-bit wine prefix, which this machine's wine 10
(wow64 mode) cannot make: in a 64-bit prefix the 3.5 installer leaves type libraries and no runtime. The 2013 tool
asks for 4.0, which installs in a 64-bit prefix.

## Lighting builds made no texture light-maps

The owner saw a lighting build finish quickly, with the BSP left without light-maps. DM-Deck in the Linux editor,
Build > Lighting with BSP and static meshes ticked: 658 lights, 6,414 mappings (1,592 of them BSP surfaces from 94
model components), the texture mappings computed in full (1.37 million texels, 17,800 light passes into light-maps),
and "0.00 seconds encoding lightmaps". `FLightMap2D::AllocateLightMap`, the pending light-map textures and
`FinishEncoding` were compiled only with nvDXT (`_MSC_VER && !CONSOLE && UT3_WITH_NVDXT`), NVIDIA's binary DXT
library, which no build of ours has: every texture light-map was dropped as it was made. The BSP has only texture
light-maps; static meshes are mostly vertex-lit, which is why they looked right. Texture import compressed nothing
either (`UTexture2D::Compress`, the same guard).

Both now run off consoles, as Epic had them, and where nvDXT is not built the blocks are encoded by rgbcx
(`Thirdparty/rgbcx`, `tools/dev/vendor-rgbcx.sh`: Richard Geldreich's BC1-5 encoder from bc7enc_rdo, MIT or public
domain), at its highest level (18). Chosen for quality: its author's benchmarks put its top level a little above
icbc's high-quality mode (the encoder NVIDIA Texture Tools uses), and above libsquish and AMD's Compressonator;
crunch, by the same author, is older and made for its own rate-distortion format. DXT1 allows three-colour blocks
without transparent black, DXT5 uses its high-quality alpha, DXT3 is rgbcx's four-colour block with four-bit alpha.
DM-Deck's lighting build now spends 24 s of its 36 encoding light-maps. The build logs what it gathered
("Static lighting: ... lights, ... mappings to build; BSP: ...").

After a build the editor checks the map and updated its progress window once an actor, each update with
`wxSafeYield`, which on GTK disables and enables every window and repaints them: minutes on DM-Deck on the private X
server, where the views draw with software OpenGL. The window is now brought up to date at most ten times a second.

## One cook for every build's game folder

The owner asked for a cooking tool that runs on any system, converts the movies and stores the packages with
Zstandard, one script, its jobs in parallel and each job on one processor, after UC2's cooker. `tools/cook.py` does
what the page's staging and two scripts did (recompress-packages.py, transcode-movies.sh) and what the run trees and
the hand-over folder copied from Epic's drop, for every build.

- LZO without a C library: Python has none, so the cook carries an LZO1X decoder of its own (the format as
  `lzo1x_decompress_safe` reads it). Against liblzo2 on every block of every retail package (7 GB once
  uncompressed) it gives the same bytes; it reads 22 MB/s to liblzo2's 560, which does not matter beside Zstandard
  at level 19 (5 to 10 MB/s a job). python-lzo or liblzo2 are used when present.
- Zstandard: Python 3.14 has it (`compression.zstd`); its frames are those of the zstandard module (the same
  libzstd 1.5.7, the same bytes at level 19).
- One job per file, `--jobs` at once in worker processes, never more than that many started; the longest first
  (movies by size times forty, then packages by size). ffmpeg with `-threads 1` encodes VP9 on one thread (98% of a
  processor); ffmpeg 8 still runs a thread per stream, which adds about a fifth of a processor for the ten Opus
  tracks of a cinematic. The campaign's intro alone takes 31 minutes on one processor; the whole cook 35 minutes
  with seven jobs.
- The first test run left 409 packages unwritten: the Zstandard writer opened its file before its folder existed
  (the plain copies made theirs). The record of finished files let the second run redo exactly those 409.
- The cooked tree equals the page's asset tree of the old scripts in all 2,136 files the two share, the 455
  recompressed packages among them; the movies, encoded on one thread instead of seven, have the same streams and
  sizes within 0.5%.

## Builds without our scripts; PhysX 3.4 on Windows

The owner, 20 Nov: builds are bare CMake, PhysX 3.4 is every build's physics (2.7.3 stays as a fallback and a
check), and the presets are those of UT2004 and UC2 but Android.

- FFmpeg and dav1d (`cmake/UT3Libav.cmake`): ExternalProjects of every tree with movies, dav1d by our CMake
  description put into its release archive, FFmpeg by its configure with the tree's compilers; `.downloads` keeps
  the archives for all trees.
- wxWidgets 3.1.5 off Windows (`cmake/UT3Wx.cmake`, `cmake/deps/wx`): a project the first configure of an editor
  tree builds, since the editor's CMake reads `wx-config` while it configures. The web port's edits, a sed and perl
  list in the old script, are `Thirdparty/wxWidgets3/wasm-port.patch`, taken from the tree the script made: the
  patched fork equals it but for the bundled libraries, which now come with the fork's own submodules. GTK 3's
  32-bit files are unpacked by `cmake/deps/wx/gtk3-i386-sysroot.cmake`, which gives the old script's sysroot.
- Windows: SDL 2.32.10 from source, linked in (it was a vendored DLL), and OpenAL Soft's own Windows release as
  `OpenAL32.dll` (the install's Creative router before), as the sibling engines take it.
- PhysX 3.4 for Windows (clang-cl): the foundation's Windows files in place of the Unix ones, and where Visual
  C++'s code would be taken the code the Linux and web builds run: PhysX's Windows vector code reads `__m128` as
  Visual C++'s union (Clang's is a vector type), cloth's `Simd4f` takes operators only as a struct there, and its
  hand-written assembly solver is Visual C++'s; the Unix code's constants are weak symbols, which the Windows linker
  does not merge, so the Windows header's (`selectany`, the same values) go with it; a static library exports nothing; the current SDK has no
  `typeinfo.h` and spells `winsock2.h` in lower case. None of the changes reaches the Linux or web builds.
- The working build trees moved onto what CMake builds. The 32-bit GTK toolkit and FFmpeg for Linux, Windows and
  the web have the same machine code as the old scripts' builds, object for object; only text naming their own
  folders differs (source file names in the toolkit's assertions, the configure line FFmpeg records in each
  library's `version.o`). The Linux editor's walk over DM-Deck (a Zstandard package) gives the same screenshots,
  pixel for pixel, on either toolkit.

## The 64-bit builds

`native64` (and `windows64`) run the same packages as the 32-bit builds. What 64 bits broke, and how each holds now:

- Linux's `unsigned long` is 8 bytes there: `DWORD` and `LONG` are 32-bit types on a 64-bit Unix build, so every
  serialized `DWORD` keeps its 4 bytes (the overloads that were distinct only because `DWORD` was not `UINT` go).
- Bytecode stores an object in 4 bytes. On a 64-bit build that slot holds the object's index in the object table
  plus one (`appScriptObjectToCode`), not Epic's 64-bit table of serialized pointers, which a full compile overran.
  The VM, the loader's `SerializeExpr` and the compiler all go through the pair.
- Sizes in bytecode (`VariableSizeType`, one byte) are a 32-bit build's: the compiler computes them with 32-bit
  layouts (`FPropertyBase::GetSize32`), so a 64-bit compile writes the 32-bit one's bytes; at run time `switch`
  compares an object reference whole, and `X = None.Y` clears the rest of a value wider than the recorded size.
- The compiler's property type kept half a pointer: `FPropertyBase` cleared its union through the 4-byte `BitMask`.
- PhysX 3.4 calls NVIDIA's GPU module on 64-bit Linux unless built without CUDA, as the 32-bit builds are.
- After a full compile the 64-bit program crashed at exit, destroying `EditPackages` at the wrong place: the C++
  `FEditorConstraints` (it has a vtable) is padded to 88 bytes at 64 bits, the script's flat copy of its members in
  EditorEngine to 84. The class is packed to 4 bytes there. The class size check had passed because a commandlet
  never loads the editor's script; `-checkclasssizes` now loads `Editor` (and `UnrealEd` where built) first.

Checks: a `make -full` at 64 bits writes the thirteen packages of a 32-bit one byte for byte (the GUID apart), both
from scratch, and exits cleanly; `-checkclasssizes` reports nothing on either; a DM-Deck match runs.

`windows64` (Visual C++'s 64-bit layout, through clang-cl), on top of that:

- Epic's Windows code of 2008 knew 32-bit x86 only: window and dialog procedures took 32-bit parameter types, the
  crash handler walked the stack from x86 registers (now `Rip`/`Rsp`/`Rbp` and the AMD64 machine type: a 64-bit
  crash prints its whole stack), the CPU probe pushed 32-bit registers (the intrinsic instead), the thread-name
  record handed to debuggers had the 4-byte packing.
- `FMallocWindows` finds a block's pool from the low 32 bits of its address: a 64-bit build takes `FMallocAnsi`, as
  every Unix build does (Epic's 2011 tree took Intel's TBB allocator, a binary).
- The 4-byte packing of Epic's Windows projects is a 32-bit setting: at 64 bits the script links 8-byte members on 8.
  The force-included `#pragma pack(4)` and the generated class headers' `pack(push,4)` (`SUPPORTS_PRAGMA_PACK`)
  apply to 32-bit builds only.
- Visual C++ never lays a derived class's members into its base's tail padding (Itanium's layout does, and so does
  `UStruct::Link`): Epic's rule for the Xbox 360's compiler, rounding a base's size to its alignment, applies to
  64-bit builds with Microsoft's layout.
- A commandlet started from `UT3.exe` with no console of its own waits for its window to be closed after it ends
  (Epic's design): runs pass `-nopause` or go through `UT3.com`.

Checks: under wine, `make -full` writes the thirteen packages of a 32-bit build byte for byte; `-checkclasssizes`
reports nothing with the editor's classes loaded; DM-Deck, VCTF-Suspense and WAR-Torlan start a bot match.

## Script patches

The first script change the port wanted (an entry in the Settings menu's Post Processing list) could not be a
change to the script the game runs: the engine runs the game folder's packages. What was found on the way to
`patches/` (`patches/README.md`):

- **Epic's script patcher is in the engine**, unused on the PC: `ULinkerLoad::IntegrateScriptPatches` replaces a
  function's bytecode, a class default object's properties and an enum's names as a package is loaded, and can
  append names, imports and exports. Epic compiled its patches into the program (`ScriptPatches.h`); here they are
  files (`UT3ScriptPatches.cpp`), checked against the package's GUID.
- **Epic's patch maker does not fit.** `PatchScript` (compiled with `SUPPORTS_SCRIPTPATCH_CREATION`, which builds
  here) loads an original and a current set of packages side by side and compares them whole. The game's packages
  are cooked and a compile is not: UTGame alone shows thousands of "added imports", the content cooked into the
  game's package. It also wants every native package in both folders (a lone UTGame fails on
  `Engine_OriginalVer`), and takes no absolute Unix path (a leading `/` is a switch).
- **A compile of the script tree reads as the game's package does.** All 8,819 functions, states and classes of
  UTGame have the same script, names and objects by name, in our compile and in the game's cooked package; with the
  compile's indices translated by name and path to the game's, every reference comes out as the game's own index.
  Only an assert's source line differs (three functions): the tree's files have other line numbers.
- **The tree's defaults were not all the game's**: fifteen gamepad value lists named `DBA_TriggerHero`, which the
  game's package does not. Corrected in the tree.
- **A cooked class default object holds the cooking language's localized text** (this game folder's is Polish),
  and, in an array of structs, the elements the localization file names. The game reads the text again at load.
- **Localization sets the length of a nested array**: `UArrayProperty::ImportText` with `PPF_LocalizedOnly` removes
  the elements after the last one the localization names. A fifth default entry of a list the localization names
  four of is gone after load; hence a set's own localized text (`ScriptPatches/Localization`).
- **A byte of an enum is saved as the value's name**, a bool in an array as one byte, a tagged bool in its tag.
- The patch of `postfx-menu` is 163 KB, nearly all of it `UTProfileSettings`' default object, which a defaults
  patch replaces whole.

## A black world under foxMod's split-screen mutator: the player's name

A page match on DM-Deck with `?Mutator=foxMod.UTMutator_foxSplitScreen` drew a black world: foxMod's controller
held FOVAngle, DesiredFOV and DefaultFOV at 0. It was not the script VM. foxMod sets its field of view through
`EFOV(float F, optional bool bClamp = bClampAspectRatioFOV)`, compiled as an `EX_EmptyParmValue` at the call and an
`EX_DefaultParmValue` at the head of the function, which `UObject::CallFunction` runs as retail's does; after the
match had started, the console's `RetrieveSettingsFromProfile` ran the same code and gave foxMod's value. On its own
the code never got there, and the player's name was why:

- The page starts the game under the launcher's name (`?Name=` and `[DefaultPlayer] Name`). The local online
  subsystem logged the player in as `Player1` (its class default) whatever that name was, where retail's menus start
  a game under the login's nick (`UTUIScene.GetPlayerName`).
- Loading the profile's settings renames the player to the nick (`SetName(OnlinePlayerData.PlayerNick)`, retail's
  `UTPlayerController` and foxMod's controller alike): every page player played as Player1, and the name went back
  to the ini.
- foxMod's `UpdateSplitscreenTweaks` sees the alias change, asks for the profile on the next tick and returns before
  its field of view; `UTPlayerController.PlayerTick` clears that request right after the call that set it (retail's
  bytecode: `RetrieveSettingsFromProfile`, then the flag to False). FOVAngle stays `OnFootDefaultFOV`, a globalconfig
  float without a default (0), which retail's `FixFOV` raises to 90 and foxMod's does not, every tick.

With the launcher's name set to Player1 the same build drew the world. The subsystem now logs the player in under
the name the game starts with (`[DefaultPlayer] Name`, or the `Name` of the command line's URL), so the rename
changes nothing and the launcher's name is the player's name in the game; the profile file keeps the class's login
name, so `SaveData/Player1.ue3profile` holds the settings and the campaign's progress whatever name is played under.
At 1440x540 foxMod's controller has 113.8 degrees, its Hor+ value for the profile's 75 at 4:3. The campaign's
missions were never black: the menus start them under the nick. The engine's AutoFOV, off in the served folder,
widens foxMod's value a second time when it is on (`AutoFOV=2`: 113.8 drawn at 143.9).

## AutoFOV and a player controller that widens its own field of view

foxMod's split-screen mutator replaces the player controller: `UTPlayerController` by `foxMod.foxPlayerController`,
`UTMissionPlayerController` (the campaign's lobby) by `foxMod.foxMissionPlayerController`, and in its CBP variant the
MultiTeam `UTMT_PlayerController` by `foxMod_CBP.foxMTPlayerController`. The first and the third set FOVAngle to the
Hor+ value of the profile's field of view at 4:3 for the viewport client's resolution (`UpdateSplitscreenTweaks`:
`EFOV(GetHorPlusFOV(ProfileFOV, 4/3))`). AutoFOV works on the value the controller gives
(`ULocalPlayer::CalcSceneView`: `Actor->eventGetFOVAngle()`, then `ufrontEffectiveFov`), so with both on the view was
widened twice. The value cannot tell a widened field of view from a player's wide choice; the controller's class
can, and `Actor` there is the local player's controller whatever the view target is (a vehicle, a spectated player,
the death camera). `[ufront.AutoFOV] OwnFovControllers` names such classes and CalcSceneView passes
`Actor->GetClass()`; the names are looked up among the loaded classes once per controller class (`IsChildOf`), so
the engine knows nothing of the mod and nothing is added to the name table.

The lobby's controller is compiled with foxMod's `MissionPlayerControllerClass` define, which leaves out the Hor+
block, the `FixFOV` tick and `SetFOVClamps` (the log's "Failed to find function SetFOVClamps for timer"): it keeps
the stock 90, so it is not one to name. foxMod's other classes are not loaded with the viewport client, so a boot
logs each name once as not loaded yet.

In the page with `AutoFOV=2` and `foxMod.foxPlayerController,foxMod_CBP.foxMTPlayerController`: DM-Deck under the
mutator at 1440x540 draws foxMod's 113.8 (the frame is the one `AUTOFOV 0` draws), without the mutator the stock 90
is drawn at 126.9; in the campaign at 1280x720 the front end map's 60 is drawn at 75.2, the lobby's 90 at 106.3, and
DM-RisingSun's 91.3 (foxMod's) as it is. The CBP variant was read in foxMod's source, not run.

## Demorecording functions ran in the game that called them

The Scavenger's ball mode and the hoverboard's tow cable did nothing. One press of alt fire put the Scavenger into
ball mode and straight out again (its legs folded and came back out), and the tow cable linked the board to the
vehicle and let go of it in the same moment (both sounds at once). Both act on the weapon's `BeginFire`, and every
press ran it twice: `Weapon.StartFire` calls `BeginFire` and then `DemoBeginFire`, a `demorecording` function whose
body is `BeginFire` again. Such a function is written into the demo being recorded and runs when a demo plays it
back. `AActor::ProcessRemoteFunction` gave it to the demo recorder and then let the caller run it too, in every net
mode: `EndFire` ran twice through `DemoEndFire`, a weapon switch twice through `DemoSetCurrentWeapon`, and at the
start of a recording `DemoPlaybackNotify` told the recording game that it was a playback. The functions came with
retail's 1.4 scripts; the 2008 main line has none. `ProcessRemoteFunction` now absorbs a demorecording call once the
recorder has had it; a demo being played back runs it as before.

## Main Menu and OK in a match went back into the match: retail's NativeDisconnect

In a page match, Esc's menu, Main Menu (the button retail's menu calls Forfeit or Leave Game) and OK in its box
closed the box and the match went on; the log ended with retail's lines and no travel:
`UTPlayerController::QuitToMainMenu() - Online cleanup failed, finishing quit.` (alone, with no online game to end,
as retail logs it) and `------ QUIT TO MAIN MENU --------`. Retail's script ends the quit with
`ConsoleCommand("NativeDisconnect")` (`UTPlayerController.FinishQuitToMainMenu`), and PlayerController's exec
`Disconnect` says the same. Build 3717's engine has the command as `DISCONNECT`; retail's exe has it as
`NATIVEDISCONNECT` (among its UTF-16 strings, between `SAY` and `Listen`, the only command of that form), so no one
answered the script's command. A typed `disconnect` worked: the engine's `DISCONNECT` took it before the player
controller's exec.

`UGameEngine::Exec` now takes `NATIVEDISCONNECT`, as retail's does. A typed `disconnect` reaches the player
controller's exec, which in UT3 quits through `QuitToMainMenu` (ending and destroying the online game first when
there is one), then `NativeDisconnect`. A server that quits tells its clients `FAILURE
Engine.Errors.ConnectionFailed`, retail's text, which a client localizes and shows as "Connection failed"
(`FAILURE FORCED` showed the word FORCED).

## The pointer in a page: the menus take the page's own, play locks it

In a page the game hid the page's pointer over the canvas wherever the UI drew its own cursor
(`UGameViewportClient::GetCursor` answers `MC_None` then), and made the mouse relative, which locks the page's
pointer, wherever no cursor was drawn. Whether one was drawn was read from the frame before (`bDisplayingUIMouseCursor`,
set while the UI draws, and only while the viewport has the focus), so a frame that drew no cursor (a focus that came
back, a scene being replaced) asked the page for the lock and the next frame gave it back. The UE1 and UE2 games in the
page use the page's pointer in their menus: UT2004's GUI takes the system's pointer on a windowed viewport
(`bShowWindowsMouse`) and draws none of its own, UT99's UWindow follows it. Their pointer moves with no frame of delay
and leaves the canvas freely; only play locks it.

The game's viewport in a page does the same now. `FSDL2Viewport::WebPointerLocked` decides, at the viewport's tick:
locked only in play, that is with the canvas focused, in a level other than the front end's
(`UUIInteraction::IsMenuLevel`), and with no scene on top that shows a cursor (the test the scene client makes for its
own cursor, `UpdateCursorRenderStatus`). Anywhere else SDL shows the page's arrow, and the UI draws no cursor of its
own (`FViewport::ShowsSystemCursorForUI`, which `UGameUISceneClient::Render` asks; it still tells the viewport client
that a UI cursor is up, so the UI keeps taking the mouse's axes). The scoreboard is a HUD scene without a cursor and
the console no scene of its own on top, so both keep the pointer locked; Esc's menu, its message boxes and the map
vote free it. With `-UFRONTLOG` each change is logged: `[webmouse] relative=1 (play)`, `relative=0 (a menu)`,
`(the front end)`, `(no focus)`. Native builds keep retail's behaviour.

Headless Chromium grants the lock to a page brought to the front (`page.bringToFront()`), keeps it on Esc and gives
the key to the page, so there Esc in play opens the menu and the menu ends the lock. Chrome with a window handles Esc
itself while a page holds the lock (its exclusive-access handling ends the lock and does not pass the key on): the
first Esc in play frees the pointer and the next one opens the menu, as in UT2004, whose page goes through the same
SDL calls.

## Unlock all content offers the campaign's characters

With the key on, the Liandri faction listed fourteen characters, among them Evolution, OSC and Mihr, which retail
never offers. `[UTGame.UTCustomChar_Data] Characters` (`DefaultCustomChar.ini`, byte-identical to retail's) has 76
characters: 17 open from the start and 59 with `bLocked="true"`. Of the locked ones only the ten of
`UTCustomChar_Data.UnlockableChars` (Lauren, Ariel, Scythe, Akasha, Alanna, Loque, Damian, Kragoth, Malakai, Matrix)
have a bit in the profile's `UnlockedCharacters`, set by the campaign, the two codes of the faction menu and Epic's
`UnlockAllChars` cheat ("unlocks all possible characters": it walks `UnlockableChars`); the other 49 are the bots'
(campaign and instant action), and `CharIsUnlocked` answers FALSE for a name not on that list whatever the mask. So
a retail player who has unlocked everything sees 27 characters (Iron Guard 6, Ronin 6, Krall 4, Necris 6, Liandri 5).
`UTUIDataProvider_Character::IsFiltered` now reads the mask with every bit set while the key is on, which offers
exactly those 27; the profile is not written.

## A character family's packages: the menu's model, the local player and the first answer

Three things, one cause each, on a page (`GBackgroundFileHook`):

- **The character menu stayed on "Loading...".** `LoadFamilyAssets` answered NULL for a family whose packages were
  still arriving (the rule that lets a match start without them), and the menu's script
  (`UTUIFrontEnd_CharacterCustomization.StartLoadingPackage`) waits for the store it was given and never asks again.
  The packages (`CH_Corrupt_Male_SF`, `CH_Corrupt_Male2_SF` for Liandri) arrived 50 ms later; the menu stayed on
  "Loading..." until Cancel, and a second visit loaded them. Every family's packages are in the game folder (the
  Liandri family is the Corrupt robots: `CH_Corrupt_Male`, and the Titan Pack's `UT3G/Characters/CH_Corrupt_Male2`).
  The rule now holds only while the game makes a match's first characters (`UTGameReplicationInfo`, initial
  characters not processed yet and some in progress); elsewhere the family is loaded as retail loads it, and the
  async loader waits for each file in its time slices.
- **A Krall player's arms with the default body.** The rule waited for the local player's arms (`bArms`) but not
  for the local player's body: when the family was still arriving, the script took the failure ("Error loading parts
  for: KRAM - Aborting"), loaded the family's arms and left `CharacterMesh` None, the default Iron Guard. A family a
  local player plays is now waited for, body and arms; other players of that family share the store, so the player's
  team, which a team game gives the player's faction (`ServerSetCharacterData`: `Team.Faction`), gets it too.
- **Every family was "still arriving" on a page's first match, cached or not.** The page answered a file's first
  question "fetching" until the cache worker had said it was stored, and `LoadFamilyAssets` asks once. A Krall
  loaded in the menu on one visit was "still arriving" at the next visit's first match, for the player and all three
  bots. The front end's bgfile record now asks the cache worker at start which files it holds (front end
  `packages/glue/src/fetchfs/background-files.js`), and those answer "stored" from the first question.

The two `ScriptWarning`s of the menu are retail's own: `UTUIFrontEnd.PostInitialize` calls `SetupButtonBar` before
the subclass has found its `LoadingPanel` (every opening), and `RestoreWorldSettings` reads `CurrentCameraActor`,
which is set when a character has loaded (a Cancel before that).

## Quick screenshots for custom maps' previews

The map tab of Instant Action and Host Game (`UTUITabPage_MapSelection`, `UTUIPanel_SingleMap`) draws the highlighted
map's `PreviewImageMarkup` through the images data store, `UUIDataStore_Images::GetFieldValue`, which loads the
`<Images:...>` path with `LoadObject<USurface>`. Retail's records and the Titan Pack's name the shared UI packages
(`UI_FrontEnd_Art`, `UI_FrontEnd_Art3`, `DLC1Frontend`), which the front end has loaded already. A custom map's record
often names a texture or a material inside the map, and loading it loads the whole map package; in the page that
is a download of the map and of its `_LOC_int` companion (the dependency manifest's rule). The served folder has
fourteen such maps, Domination's (`DLC_DomMapInfo.ini`). Highlighting the Domination game mode is enough: the map
tab behind it selects its first map, CDOM-Contrast, and loads its preview. A changed game mode keeps the map list's
index, so scrolling the game modes past Double Domination loads another map.

The redirect sits where the path is read: `QuickScreenshotPathName` turns `<Package>.Group.Object` into
`<Package>-Screenshot.Group.Object` when `GPackageFileCache` finds a package of that name in a folder named
QuickScreenshots, and leaves the path alone otherwise. The lookup is the package cache's map (filled at start from
the search path, recursively), so a highlight costs no listing. The quick package holds the preview's objects
under the same group and object names, so the rest of the path stays as it is; its name is not the map's, so the
map is never found as it, and a Play loads the real one. A copied material keeps its `FMaterial` Id, so it finds
the same shader map as the map's own (or compiles the one the map's would have compiled, with the same key).

In the page (headless Chromium on the GPU, a fresh profile; the published build, then this branch's with the
packages): highlighting the Domination game mode downloaded CDOM-Contrast.ut3 (18.2 MB) and its `_LOC_int`
(0.3 MB); DOM-AKI 39.3 + 0.4 MB, DOM-Apodos 31.3 + 0.3 MB, DOM-Beesting 53.7 + 0.6 MB, DOM-CarnageCathedral
40.9 + 0.5 MB (the last on the way past Double Domination). With the packages each highlight downloads its quick
package and nothing else: 35 KB (DOM-CarnageCathedral) to 2.6 MB (DOM-AKI, whose preview is a material panning a
4096x2048 atlas), 4.9 MB for the fourteen against 414 MB of maps and companions. Retail's maps download nothing in
either build. The three previews that are materials compile their shaders at load as before (no shader cache holds
them), under the quick package's path. Start Game on DOM-AKI after its preview came from the quick package
downloads the real map and brings up `DOM-AKI.TheWorld`.

An installed mod's custom maps take the same path. `FPCPlatformDownloadableContent::FindDownloadableContent` makes a
bundle of each folder of `UTGame/Published/CookedPC` (files directly in it belong to none); a bundle's packages go into
the package cache's downloaded lookup, which `FindPackageFile` reads before the search path's, and its inis, a custom
map's `<Map>.ini` beside it among them, are merged into the configuration (on a PC every section is taken), where
`GetAllResourceDataProviders` finds their map records. A bundle map without an ini gets one naming the DeathMatch
game type's picture. A quick package in `UTGame/CookedPC/QuickScreenshots` therefore serves a mod's map as well as the
game's: the redirect asks the package cache, which has both. With 83 mod maps cooked onto the web's folder (CBP3,
Jailbreak, the WAR maps, Snowreal, The Crucible, DM-Legacy02) 70 records name a picture inside their map; in the
page DM-CBP3-Alpu's highlight downloaded its map (28.4 MB) and companion (0.05 MB) and DM-CBP3-August's its map
(26.8 MB), and with their quick packages 194 KB and 54 KB.

## The textures' own files, fetched when the streaming wants them

A page stores whole files, and a cooked package's textures read their larger levels from the packages they came
from: a map's some sixty packages (668 MB at the median of 80 maps) hold 134 MB of the levels its textures read, and
the front end's map with the script and startup packages reads at most 224 MB out of 102 packages of 1,010 MB, of
which the meshes, sounds and the textures' other levels are the rest. With the packages fetched in the background
nothing waits for them, but a first visit downloads all of it before the textures in view are sharp.

- **The files.** `tools/cooksplitmips.py` (run on the cook's output) writes for every texture a cooked package reads
  from another package the bytes of that package from the texture's first level stored there to the end of its last:
  4,491 files of 1,472 MB from the game folder with its 22 mods; 41 readers are left to their packages (the
  Domination mod's readers, cooked against another build of `DOM_Content.upk`: its file has other bytes at their
  offsets). The levels keep their LZO; the front end's publish compresses the files as any other (about 14 % less).
  A run on the same input writes nothing.
- **The engine.** In a page, `FindSplitMipFile` (`Texture2D.cpp`) gives a texture its own file when the page lists it,
  and the texture reads its levels there at the offsets it recorded less the file's first. The page's `bgfile` module
  answers `BGFILE_Unknown` for a file it does not list or when it can keep nothing; the texture then reads its package
  as before. Other platforms read the packages.
- **Fetched when wanted.** With every texture's file asked for when the texture was made, the front end map came up
  24 s after Start against 13 s: 871 files asked for and stored at once during the load, and the map's reads waited
  behind the page's cache thread storing them. `appBackgroundFileState` now takes `bFetch`: a texture being made only
  asks whether the page has its file, and the streaming manager fetches it the first time it wants a larger level
  (`appTextureFileIsHere`). The map is up 14 s after Start, and the files of textures nothing draws near are not
  fetched.

A cold page at 50 Mbit/s (the publish's tree, the front end's fixed `bgfile` module; 180 s at the menu, 240 s in a
match with the player given every weapon):

| | Downloaded from Start | Up after Start | Textures waiting for their file |
|---|---|---|---|
| Menu, packages | 1,001 MB | 13 s | none 131 s after it was up |
| Menu, own files | 129 MB (360 files) | 14 s | none 41 s after |
| WAR-Torlan_Necris, packages | 1,064 MB | 47 s | |
| WAR-Torlan_Necris, own files | 244 MB (561 files, 167 MB) | 24 s | |
| VCTF-Suspense with 8 players, packages | 1,088 MB | 30 s | |
| VCTF-Suspense, own files | 273 MB (627 files, 212 MB) | 17 s | |

No file was downloaded twice, and outside the second of the AllWeapons cheat no frame took more than 200 ms in
either. The cheat is the one thing in these matches that read a file over the network after the level was up: a
weapon the map has no pickup for (the bio rifle) is a class whose content packages (`WP_BioRifle.upk`,
`A_Weapon_BioRifle.upk`, `Camera_FX.upk`) the game loads at once, as retail does from its disk.

## Mod character families on a page: nothing waits for their downloads

With the community mods in the game folder (CBP3's KaT, War Machine, Rankin and Hyora, The Crucible's six RuneStorm
families), a page match on `DM-CBP3-Radiant` read 17 files over the network once the level was up, between 2.5 and
3 s of frames. All came from the first `FindFamilyInfo`, which on a desktop adds every `ModFamilies` class
(`StaticLoadClass`), as retail's script describes. Loading a family class loads what its default properties name: its
mesh, sound and physics packages (`CH_Cx_Savior.upk`, 69 MB; `CH_Cx_Skeleton.upk`, 35 MB; ...), and through
Gargoyle's mesh package the stock `Engine_MI_Shaders.upk`. The first lookup was the local player's merge
(`StartCustomCharMerge`), whatever family the player had; bots of the mod families came after and got the default
character as their packages were still arriving. The play-reads check missed it: it counted reads from `START MATCH`,
and these all fall in the match's "Precaching" wait.

On a page now:

- `FindFamilyInfo` adds a mod family once its class is loaded, and loads none.
- `LoadFamilyAssets` loads a mod family's class package with the family's packages. The installed mods' inis say
  which: each `UTCustomChar.ini` names its family class (`ModFamilies`) beside the family IDs of its parts, noted as
  `FUTDownloadableContent::InstallDLCBundles` installs the mods.
- A family loads once every file its packages read is on the device. That is their own files and, for each object
  they import that is not in memory and not in the file itself (a seekfree file's forced exports), the package that
  object is in, the same way (`IsPackageClosureHere`, after the linkers' import maps; a load looks in memory first,
  so the packages a seekfree character file names are not counted when their objects are loaded). Counting every
  package an import map names is far too much: `CH_IronGuard_Male_SF`'s names environments, vehicles and effects,
  and a match waited for its local player past 15 minutes. Until a family's files are here they are fetched in the
  background; a family a match leaves for the next one is fetched that way. A family that is waited for (the local
  player's, the character menu's model) gets its store at once, and its loads start from a tickable object when its
  files are here, so the "Precaching" wait and the menu's "Loading..." go on drawing frames.

## ASTC from two threads at once: a context for each

A phone without S3TC (Chrome on Android, a Mali-G710) stopped at the menu's first textures, every time: the page's
debug build in astc-encoder's own check (`quant_level[i] >= QUANT_6 && quant_level[i] <= QUANT_256`, in
`compute_ideal_endpoint_formats`), the shipping build with "memory access out of bounds". Both came right after "texture
levels of 128x128 and up are encoded on 1 other thread(s)", and the stack was the renderer's thread encoding a small
level where it was uploaded. The encode thread was meanwhile encoding a large level through the same astc-encoder
context, and a context encodes one image at a time (`astcenc.h`): the image's block counter and the working buffers
are the context's. The second image took block numbers from the first one's counter, wrote those blocks past the
end of its own output, and both threads shared one set of working buffers.

Reproduced off the phone with the game's DXT levels (807 levels of `EngineResources`, `EngineFonts`, `Startup_int`,
`UI_FrontEnd_Art` and `UI_Fonts`, decoded as `UT3GLTranscode.cpp` decodes them) and the engine's encoder sources and
flags: one thread encoding the levels of 128x128 and up while another encodes the smaller ones, as a page does. Built
for the page with the checks on, it stops in the same check at the same line; built as the shipping page is, and
natively, levels come out different from the one-thread encoding, blocks are written past a level's output, and
within seconds both threads wait on each other for good. One thread alone encodes all 807 without a fault, and the
page's build gives the same bytes as the native one.

Each thread that encodes ASTC now has a context of its own (`Thirdparty/texencoders`), made at its first level: a
child of one root context that holds the configuration and the read-only tables (about 14 MB), so a thread costs
its working buffers only (about 230 KB for each of the encoder's threads). astc-encoder 5.7.0 turned a child's
error limit into a per-texel error a second time (its parent's was turned already), which made it 0: a child
encoded differently, and slower. Our copy keeps the parent's (`tools/dev/vendor-texencoders.sh` lists the change).
With both, the two-thread run gives the one-thread bytes for every level, natively and in the page's builds, and
each level is the same as before the change.

## The simple renderer on a card without S3TC

On the same phone `-SIMPLEGLRENDERER` refused to start: "The OpenGL driver reads no S3TC (DXT) textures, ... (ASTC
yes, ETC2 yes)". The transcoding UT3GL does was never offered to an OpenGL ES 2 session, though WebGL 1 has both
formats by extension (`WEBGL_compressed_texture_astc`, `WEBGL_compressed_texture_etc`) with their sRGB formats, and
takes them through `compressedTexImage2D` and `compressedTexSubImage2D` as WebGL 2 does: headless Chromium on
SwiftShader, which offers both, takes all six formats at every level size down to 1x1.

The OpenGL ES 2 session now encodes DXT levels again as UT3GL does (ASTC 4x4, else ETC2; `-gltranscode=` picks
one), with one difference: it has no base level to draw a texture's smaller levels from while a larger one is
encoded on another thread, so every level is encoded where it is uploaded, as `-gltranscodeinline` does in UT3GL.
With S3TC hidden from the page (SwiftShader, both formats offered) the simple renderer reaches the main menu and
draws it as with S3TC, as ASTC and with `-gltranscode=etc2` as ETC2, and no upload gives a WebGL error. A card that
reads S3TC is not touched.

## A texture's last level is not handed over

With the encoder fixed, the UT3GL page with S3TC hidden (headless Chromium on SwiftShader) reached the main menu as
an opaque magenta screen with ASTC, and without its logo, text and portrait with ETC2. A texture without mips (the
menus' are such) had its one level handed to the encode thread, and the base level cannot fall back below the last
level: the texture was drawn from its storage, which holds nothing a card can show (an ASTC block of zeros is the
format's error colour, magenta; an ETC2 block with EAC alpha of zeros is transparent). Encoded levels are uploaded at
a frame's end within 3 ms, one at the least, and on SwiftShader frames take seconds, so two minutes later most of
them were still waiting. A phone's frames are short, but the menu would show those colours until its levels came.
A texture's last level is now encoded where it is uploaded, as small levels are: the texture always has a level to
be drawn from. The same page then draws the menu as with S3TC, with ASTC and with ETC2.

## Mouse smoothing in a new profile: the profile's defaults from the game ini

A new player played with the game's mouse smoothing on, though the web's game folder says `[Engine.PlayerInput]
bEnableMouseSmoothing=false`. The profile decides it: `UTPlayerController.LoadSettingsFromProfile` sets the switch
from the profile's "Mouse Smoothing" at login, over the ini's value, and the profile class's default is Yes
(`UTProfileSettings`' defaultproperties, foxMod's `foxProfileSettings` likewise). With it on, `PlayerInput.SmoothMouse`
spreads a move over the mouse's sampling interval as the game estimates it, and `UPlayerInput::InputAxis` adds a
frame's length to that estimate whenever input arrives while the last sample is still smoothed: after a hitch with the
mouse moving, slow or sparse moves turned up to 1.9 times as far.

A profile's defaults are `OnlineProfileSettings.DefaultSettings`, script and no config variable, and the engine copies
them in three places: `SetToDefaults` (the local subsystem's read when there is no profile file, an unreadable one or
one of another version, and `UTPlayerController.ResetProfileToDefault`), `ReconcileProfileSettings` (a setting a saved
profile lacks) and `UTProfileSettings.ResetToDefault` (the menus' "reset to defaults", one setting at a time). A saved
profile is read as it is, so the value it holds stays. Each of the three now first gives the defaults list the values
`[ufront.ProfileDefaults]` of the game ini names (`ProfileDefaults.h`): a key is a setting's name as the class's
mappings have it, its value is read in the default's own type (`FSettingsData::FromString`), and the engine's
`BaseGame.ini` sets `MouseSmoothing=0`. No setting id is written into the engine; another default is one more line.

In the page (the frontend's `ut3 input` tests, the Null renderer, `DM-Deck` alone): a new profile logs `ufront: profile
defaults of foxProfileSettings from [ufront.ProfileDefaults]: MouseSmoothing=0` and `getall PlayerInput
bEnableMouseSmoothing` says False once the match has started; with `-ini:Game:[ufront.ProfileDefaults]:MouseSmoothing=1`
the line says 1 and the switch is True, so by then the profile has set the player's input from that default. The
render scale test's mouse turn, which set the switch off by a console command before, plays with the defaults now and
turns as far at a third of the canvas's pixels as at all of them (1.000), half the movement 0.499 as far.

Of the profile's other mouse settings none smooths or accelerates the mouse. `ReduceMouseLag` and `MouseAccelTreshold`
are read by `UTPlayerController.LoadSettingsFromProfile` and set nothing (Epic's "@todo: Hookup"); foxMod uses the
first for its quick-pick peek and the second as the pad's pitch scale. `TurningAccelerationFactor` scales the turn of
`UTConsolePlayerInput` (the consoles' input class; a PC match has `UTPlayerInput`), and foxMod uses it as the pad's
quick turn at full tilt. `MouseSmoothingStrength` is the crosshair's size in both.

## Play fills a canvas of any shape; the menus keep 5:4

The frame had a floor of 5:4 whatever was shown, so a phone held upright played in a band: in a canvas of 1082x2402
device pixels (412x915 at a ratio of 2.625) the game drew 1082x866 in the middle, a little over a third of the screen.
The frontend's other games fill such a canvas, in play and in their menus. The floor is there for UE3's menus: most of
their widgets take their width from their height (`UIASPECTRATIO_AdjustWidth`), and in a narrower picture they run off
the right edge. Without it, at 9:8 the main menu's logo is cut at the right edge, at 1:1 the list loses its last entry
(Exit), held upright the list shows three entries, cut off, and Esc's menu's lines overlap.

So the floor holds only while a menu is shown: the front end, or in a level a scene on top that shows a cursor, the test
the pointer's lock makes (`WebPointerLocked`): Esc's menu, its message boxes, the map vote, the menu at the end of a
match. The HUD's scenes (the scoreboard among them) show no cursor, so play keeps the whole canvas with them up.

When the shape changes matters. A key that opens Esc's menu is handled in the client's tick, and the new scene lays
itself out at the start of its own tick, in the UI's tick, for the viewport's size then. A resize there or later in the
frame would draw that frame's menu laid out for play's size. The change is made at the start of `FViewport::Draw`
(`GWebViewportBeforeDraw`, web only), the one point every frame passes after everything that can open or close a scene
and before anything is drawn, and the active scenes are then laid out again for the new size, as
`ForceImmediateSceneUpdate` does. A change of the canvas's own size is followed in the client's tick, so the
scenes lay themselves out in the same frame.

Held upright, play keeps the 90 degrees of horizontal field of view below 4:3 (AutoFOV's adaptive mode), so the view is
131.5 degrees tall, as in the frontend's other games; the HUD scales with the height (`UTHUD`'s `ResolutionScale` is
`ClipY / 768`) and is larger against the width than at 4:3.

Tried and dropped: a full-size viewport with the scenes in a 5:4 region of it (the split-screen path of
`UGameUISceneClient::GetViewportOrigin` and `GetViewportSize`). Widgets docked to the scene and the scene's own
position took the region differently, and the main menu came apart.

## HDR display output: what the platforms give an OpenGL renderer

`docs/porting/analysis/hdr.md` describes what was built. What was found on the way:

- OpenGL has no HDR window surface on Linux or Windows. Mesa's EGL on Wayland lists no BT.2020 or scRGB colour
  space, NVIDIA's lists none either; Vulkan's window system integration has them (Mesa from 25.1; NVIDIA from the
  595 drivers on Wayland, not in the 580 this machine runs). X11 has none. Hence a presenter beside the renderer.
- The frame after the uber pass is drawn on by retail shaders that cannot change (the HUD, the menus, movies), so
  the HDR back buffer keeps their convention, gamma encoded with 1.0 the paper white, and only the port's own
  passes write above it. The 8-bit "LDR scene colour" is avoided altogether: an HDR frame that another effect
  follows stays in the floating point scene colour, whose draw surface is a dedicated one.
- Without an HDR display the chain was still checked end to end: Mesa's software Vulkan driver offers HDR10 on
  KDE's Wayland session, KDE maps it to the SDR display, and with the peak and paper white at KDE's reference
  white (200 nits) the composited screen is the SDR picture (the centre pixel the same, under 1% of the pixels
  apart: the clipped highlights and one animated effect).
- SDL 2.32 starts on X11 here unless asked; SDL's splash picture starts its video before the inis are read, so
  with HDR output on the splash goes and video starts again on the Wayland driver.
- A page: Chromium 156 has `drawingBufferToneMapping` behind its experimental features switch, 148 has not.
  A WebGPU canvas, whose HDR Chrome ships, cannot be fed from WebGL: `copyExternalImageToTexture` throws for a
  canvas, an OffscreenCanvas or an ImageBitmap of a floating point drawing buffer, on the main thread and in a
  worker (148 and 156), and a `VideoFrame` of it copies right once and wrong after.

## A character's shadow fanned out as from a lamp a step away, in sunlight too

A light environment (`DynamicLightEnvironmentComponent.cpp`) sums the lights around its owner into spherical
harmonics, takes the brightest direction and casts the owner's shadow from a point light it puts there, at
`LightDistance` (1.5) bounds radii, whatever the lights were: the summary keeps the lights' directions and drops
their distances. Now it keeps them: beside the shadow environment a second set of harmonics sums each light's
brightness in its direction times one over its distance (nothing for a directional or a sky light), and the two
divided in the brightest direction give the mean closeness of the lights that make it up. The shadow light is put
that far, never closer than retail's distance and at most `MaxShadowLightDistance` (32) radii, which stands for
infinity. `[LightEnvironment] ShadowLightFollowsLights=False`, or `SHADOWLIGHT 0` on the console, is retail's.

A modulated shadow fades with the distance from its light as a part of the light's radius (`ModShadowCommon.usf`),
so from a far light it would be nearly gone where it begins. The light's fade exponent and shadow colour are set so
that the shadow is as dark at the owner's far side as retail's; it then ends as far past the owner as before, with a
shorter fade. On VCTF-Sandstorm and WAR-Torlan the player's shadow light is at 32 radii, on VCTF-Suspense's indoor
start near the lamps (`SHADOWLIGHT LOG <frames>` says where each is put). The light that lights the owner is where
it was.

## The UT3 demo: its script is another engine's, its content is not

The demo's folder (changelist 198460, 11 Oct 2007; packages 511 / engine 3464) was tried with this engine.
- **As installed:** the launcher's native package list asks for `UWeb`, which the demo has not. With that out of
  the way, the demo's `UTGame.u` binds to native classes this engine has not ("Can't bind to native class
  UTDataStore_GameSearchDM"). `tools/dev/ucode.py layout` on both builds puts the gap in numbers: 20 native Engine
  classes and 50 native UTGame classes are laid out otherwise (`Actor`, `Pawn`, `WorldInfo`, `UTPawn`...).
- **With retail's cooked script:** a check in `UTexture2D::CreateResource` stops the game on a retail-only texture
  whose package the demo has not.
- **With the engine's own compiled script:** the front end came up; maps needed seek-free loading. Every sound and
  much of the interface art the script refers to was missing: the demo has no file for those packages, and keeps
  them as forced exports in its own cooked `UTGame.u` (103 packages, 41,121 exports). Hence content donors. The
  first version hooked the import's exception, which the game never throws for a missing package
  (`GetPackageLinker` warns and returns none in the game), and so took effect only once it looked for the file first.
- **Characters:** the engine's script then asked the asynchronous loader for character packages the demo has not,
  which stops the game; a family with no file now gives the default character.

## Android: the emulator, its gaps, and a 64-bit overrun it found

The app (`Android/`, after engine-uc2's) builds with the NDK for the three ABIs and plays the demo's DM-HeatRay on
the x86_64 emulator (`analysis/android.md`). On the way:
- **A 64-bit build overran two buffers in every script load.** `UStruct::SerializeExpr`'s `XFERPTR` copied
  `sizeof(T)` bytes, a pointer's 8, into and out of a 4-byte object slot (`DWORD TempCode`, the bytecode's slot):
  4 bytes past the stack variable when reading, 4 bytes past the slot into the next token when writing, which the
  next token then wrote over. Android's `_FORTIFY_SOURCE` stopped the game on it ("memcpy: prevented 8-byte write
  into 4-byte buffer"); the desktop 64-bit builds ran on it unnoticed. It copies a `DWORD` now.
- **Shared storage is slow to ask.** From `/sdcard/UT3` the demo took minutes to reach its first frame: the game
  thread was in `ConvertToUnixPath`'s `access()` calls, a FUSE round trip each, for localization files that are not
  there. Copied to the app's internal storage, it brought the level up for play 51 s after its start (with the
  machine building at the same time).
- **A folder that gains a file at a time.** The front end stayed black: the texture encoders save each encoded
  level as a new file in `GLCache/Encoded`, and making a file whose exact name is not there yet listed the whole
  folder to look for another case of it, once per file. The Unix file manager now keeps folder listings while the
  folder's modification time stays the same, and adds the files it makes itself. On `/sdcard` that took the start
  from 2:40 to 2:00 to the same point; the rest is the config cache asking again for localization files that are not
  there (`analysis/android.md`, "Shared storage").
- **The emulator's OpenGL ES** lacks `EXT_texture_norm16` (the scene's `A16B16G16R16` targets were incomplete: half
  floats now) and refuses to resolve a multisampled buffer into a texture of the same format and size
  (`GL_INVALID_OPERATION`: through a renderbuffer now). Its picture was the HUD over a flat colour until both.
- **SDL's activity** wants one window: the renderer's context is made on the game's.
- **C++ library containers in engine code.** The folder listings were first kept in `std::unordered_map` and
  `std::string`: the desktop Linux builds then stopped at their first log line with "free(): invalid pointer",
  because `UnFile.h` puts `operator new` and `delete` on the engine's allocator inline while libstdc++'s prebuilt
  string code allocates with `malloc`. Android's libc++ did not show it. The listings are `TArray`s and `FString`s
  (`CLAUDE.md` has the rule).
- **A 64-bit Unix build's GUIDs were written 4 bytes long.** The OSF UUID code behind `appCreateGuid` off Windows
  took `unsigned long` for its 32-bit type: on 64-bit Linux and Android its struct was 24 bytes, and 20 of them
  went into the 16-byte `FGuid`. The arm64 build's stack protector stopped on it while a level's lights checked their
  GUIDs; x86_64 (desktop and Android) ran on it unnoticed. It is `uint32_t` now, and the struct's size is asserted.
- **Crash reports under the ARM translation.** A stack protector's abort there reaches the system's crash dumper,
  which shows the translator's own frames, and not the engine's handler: the engine's library has its own
  `__stack_chk_fail` (hidden, so the engine's code calls it), which reports as a crash does, with the ARM stack.
- **32-bit ARM** needed `__arm__` among the 32-bit platforms, its 8-byte types aligned to 4 as wasm32 has them (the
  script's layout), and a lane index in PhysX's NEON code that clang checks in the branch it does not take.

## The 64-bit builds checked against the 32-bit ones

With the two overruns Android found fixed (`XFERPTR`'s copies, the 20-byte GUIDs; "Android" above):
- **Frames:** the pinned DM-Deck view (`pin-deck2.txt`) at the lowest and highest quality: native64 equals native
  pixel for pixel, and both equal their frames from before the fixes.
- **Script:** UnrealScriptTest's commandlets give native64 the 32-bit build's lines, windows64 the lines it gave
  before (both differ from retail's exe only in its FaceFX and log lines); the natives commandlet
  (`UT3NativesTest`, 1,896 lines) gives native64 exactly the 32-bit build's lines.
- **Physics:** the whole certificate (`tools/dev/certify-physics.py` with `UT3_BUILD=build-native64`): CERTIFIED,
  with the 46 recorded exceptions.
- **Census** of 81 maps with bots, 45 s each: no crash on native64 or windows64; native64's script warnings and
  warnings as on 20 Nov (562 and 8 against 561 and 8), and every map whose match started in the window had started
  on 20 Nov too (45 against 63: the machine was loaded by other work; under wine 2 of 81 start in 45 s). The one
  map with more script warnings, UTM-MissionSelection, reached its game's end in the window: retail script's
  `ClientGameEnded` reads the player's missing pawn.
- **Network and demos:** a listen server either way, a win64 client on a linux64 server, a client demo (checked
  before the two fixes).

## Android: the movies, and what the emulator's build leaves out

The app plays the movies (`UT3_WITH_LIBAV` on): `cmake/UT3Libav.cmake` builds FFmpeg and dav1d for the NDK.
- **FFmpeg's configure for Android:** `--target-os=android` with the NDK's clang for the ABI (its target triple and
  sysroot), dav1d through the NDK's toolchain file. Android's C library has the threads, and the NDK has no
  `libpthread` to link.
- **ARM keeps FFmpeg's assembly.** It is in the compiler's own syntax (no nasm, which is why the x86 builds leave
  theirs out) and picks NEON at run time. The first device build did not link: that assembly reaches FFmpeg's FFT
  tables PC-relative, which a shared library may not do for a symbol it exports (lld: "relocation
  R_AARCH64_ADR_PREL_PG_HI21 cannot be used against symbol 'ff_tx_tab_32_float'; recompile with -fPIC"). FFmpeg is
  built with hidden symbols for Android, so `libUT3.so` no longer exports its names either.
- **The emulator's build is the only one that leaves anything out.** `-PnoAdvSimd` builds `arm64-v8a` without
  Advanced SIMD for the emulator's ARM translation, FFmpeg without its assembly; the default build, the phones', keeps
  NEON in the engine and every library. `armeabi-v7a` needs no exception: the translation runs 32-bit NEON, which the
  NDK's clang uses by default (99,000 NEON instructions in the engine's library, played on the emulator since the
  first ARM run).
- **A reconfigured FFmpeg tree keeps stale objects.** Its make rebuilds the files that include `config.h`; one that
  does not keeps the options it was compiled with (after the visibility change, the arm64 library still exported
  576 FFmpeg names). After a change to FFmpeg's configure options, remove the tree's `deps/ffmpeg`.
- **Checked** with the final APKs on the emulator: `x86_64` and `armeabi-v7a` from the device APK, `arm64-v8a` from
  the emulator's: the six startup movies play in turn at their own pace, 16:9 in the middle of the 2340x1080 screen,
  then the front end. Translated `arm64-v8a` without SIMD reaches them after four minutes and still keeps up.
- **Overwriting shared storage crawls.** Pushing the demo's folder again to `/sdcard` ran at about 70 KB/s
  (2.5 hours in, it was still in `CookedPC`), while new files arrive at megabytes a second: `android-emu.sh push`
  sends only the files missing there or with another size or time.
- **Found on the way:** after Home and back, the screen stays black while the engine runs on (`analysis/android.md`,
  "Open"): the rendering thread keeps the GL context bound to the surface Android destroyed; with `-ONETHREAD` the
  front end comes back.

## Android: playing on a phone, the background, shared storage, network and HDR

- **The black screen after Home and back.** Android takes the window's surface away in the background. SDL's event
  pump then holds the engine's thread, and on the way back makes the OpenGL context current on that thread with the
  new surface (`android_egl_context_backup`, `_restore`), which suits a game that draws on one thread; the rendering
  thread kept the context on the dead surface. The client now stops the rendering thread at
  `SDL_APP_WILLENTERBACKGROUND` (the context comes to the engine's thread, as `-ONETHREAD` had it) and starts it at
  `SDL_APP_DIDENTERFOREGROUND`. The startup movies go on meanwhile: their wait loop ticks the client and draws the
  movie itself when there is no rendering thread.
- **The icon over a running game** showed the launcher's countdown: the app had been opened by `am start` (adb, or
  an installer's Open), so the icon's intent did not match the task's first one, and Android started a second
  launcher over the game. Such a launcher now closes at once (`isTaskRoot`), Android's usual remedy.
- **The emulator's keyboard is a pad to SDL.** SDL lists every Android input device with a D-pad as a joystick; the
  emulator's `qwerty2` took port 0 and the on-screen pad had none. A device with neither a stick nor a hat is
  no pad now.
- **A tap in the menus did nothing.** SDL's touch-to-mouse events move the pointer, press and let go in one frame,
  and the UI finds the control under the pointer once a frame: the press went to whatever was under the pointer
  before. A touch's press now reaches the game a client tick after its move, its release a tick after the press.
  (Counted in client ticks: the movie wait loop ticks the client with the engine's frames stopped, and a tap skips a
  movie.)
- **The screen keyboard and hardware keyboards.** On Android SDL keeps text input off until asked (it shows the
  keyboard); turned off again, SDL drops typed text, a hardware keyboard's too. The keyboard comes for the console
  and for an edit box that is tapped, and SDL's text events stay on throughout.
- **Shared storage: 22,456 lookups of 31 missing files.** A trace of the demo's first four minutes from
  `/sdcard/UT3` (`strace -f -T`) had 66 s of `faccessat` and `newfstatat`, nearly all for localization files of
  packages that have none (`a_character_footsteps.int` 4,608 times): every localized property asks the config
  cache for its package's file in each localization folder, and a missing one was asked of the disk each time. A
  game now remembers them (`FConfigCacheIni::Find`); the front end comes up in 47 s instead of over four minutes
  (23 s from internal storage). The rest is FUSE's reading on Android 11.
- **Network play through the emulator.** The phone joins a server on this machine at `10.0.2.2`. The other way, the
  emulator's UDP forward (`adb emu redir`) answers from another port than the one it forwards (a test with a small
  UDP echo built with the NDK: sent to 127.0.0.1:7777, answered from 127.0.0.1:39109), and the joining game's
  connection drops answers from a stranger's port: "Pending connect ... failed". With a relay on the host that sends
  the answers back from the forwarded port, the Linux build joins the phone's listen server.
- **HDR on Android** goes through the window's own surface and its dataspace (`analysis/android.md`, "HDR output"):
  SDL 2 can give an EGL surface no colour space, but the window's buffers can be told theirs. The emulator has no ten
  bit or half float config, and Android refuses `ADATASPACE_BT2020_PQ` on a window whose display does not show HDR
  (`ANativeWindow_setBuffersDataSpace` checks it): there the frame falls back to the SDR encoding.
- **A load and the background.** Home during a map load: the load kept SDL's pump from running for longer than
  the half second Android waits, and Android took the surface away regardless. The engine's thread, taking the
  context over from the rendering thread, then had none at all (SDL makes no context current without a surface where
  EGL lacks `EGL_KHR_surfaceless_context`, as here; libEGL: "call to OpenGL ES API with no current context") for the
  rest of that frame, whose textures would have been lost. The client now pumps SDL's events right after
  `SDL_APP_DIDENTERBACKGROUND`, so SDL holds the thread there before anything more is drawn.
- **Retail's folder on Android** plays (`analysis/android.md`, "Checks"), once the window was made always
  fullscreen: its inis, from a windowed desktop run, had given a 4:3 window between the system bars.
- **Growing the AVD's data partition** (`disk.dataPartition.size` 8G to 20G) gave it a fresh one: the app and its
  game folders went with it. A 4 GB tar stream through `adb exec-in` stalled twice; `adb push` file by file moved
  the rest at about 30 MB/s, and `android-emu.sh push` now uses it.

## AutoFOV and the first-person weapon

The earlier AutoFOV note was wrong on one point: UT3 does not draw the first-person weapon with the world's field
of view. `UTSkeletalMeshComponent` has a `FOV` of its own (60 for the link gun, 55 to 75 for the others) and its
scene proxy re-projects the mesh from the view's projection to that field of view, absolutely. AutoFOV widens the
view's projection, so on a wide window the gun stayed at 60 degrees across the whole width: drawn far too big, with
its beam and its socket effects off the barrel (the link gun's alt fire started in mid-air beside it). Those effects
take one of two paths, and both hold the stock picture only while every field of view is widened by one factor:

- drawn at the world's field of view, on the socket's real place (the link beam, `UTBeamWeapon`'s emitter);
- warped on the game thread by the ratio of the player's field of view to the weapon's
  (`UTParticleSystemComponent::SetTransformedToWorld`, muzzle flashes), a ratio Hor+ does not change.

The view now carries the factor AutoFOV widened its tangent by (`FSceneView::AutoFovScale`, 1 for every other
view) and the proxy widens the weapon's field of view by the same. Pinned DM-Deck view (`AFTER`, a new test
command, gives the pawn its weapons once it exists), link gun's beam held and Stinger firing, lowest and highest
quality: at 1000x600 the middle 800 columns equal the 800x600 frame (mean difference 0.01 of 255; the beam's noise
included). At 1600x600 the world matches as well, and the gun differs only by UT3's own wide-screen placement:
above 1.7:1 `UTWeapon.SetPosition` moves and tilts the gun (`WideScreenOffsetScaling`, `WidescreenRotationOffset`),
as retail does at 16:9. Beam and flashes stay on the barrel there too.

The sibling engines agree with this. engine-ut2004 and engine-uc2 widen the gun with the world by default
(`WeaponScale=1`) and leave its placement to the script. engine-u2, whose weapon effects are drawn with the world's
field of view as UT3's are, keeps no `WeaponScale` at all: the blend left the muzzle flash where it was while the
gun grew. So this engine has no `WeaponScale` either, and the wide-screen placement stays the script's. With
`-UFRONTLOG` the first player's weapon has engine-uc2's line, `[AutoFOV] weapon viewport=WxH base=B drawFov=D`.

## The link beam off the gun "with foxMod on"

The report: with foxMod the link gun's beam started beside the gun again, although AutoFOV leaves foxMod alone.
foxMod in the served folder is its viewport client, profile and menus; its Hor+ comes with its mutator only
(`foxMod.UTMutator_foxSplitScreen`, "Splitscreen / Controller / FOV" in the game's mutator list), which puts
`foxMod.foxPlayerController` in the match. A match without it (every launcher match: the launcher does not list
foxMod's mutators; the game's own menus when it is not ticked) has `UTGame.UTPlayerController`, and AutoFOV widens
that view, as `OwnFovControllers` intends. Before the weapon was widened with the world (above) such a match drew
the gun at its 60 degrees across the widened view: DM-Deck at the `AFTER` spot (`TELEPORT 1408 1536 -752.8 37052
0`), link gun's alt fire held, at 1280x720 (106.3 degrees) and 1680x720 (120.5) the beam starts in mid-air beside
the barrel. With the weapon widened (60 drawn at 75.2 and 90.6) it starts at the muzzle, as at 960x720.

Under the mutator nothing of AutoFOV's is in the picture, with or without the weapon's widening: the view is
foxMod's (91.3 and 106.6 degrees, its Hor+ of a new profile's 75), and foxMod widens the gun itself
(`FixWeaponFOV`, on every weapon change: the mesh's `FOV` 60 becomes 75.2 and 90.6, the factor of the world), so
the beam is on the muzzle and the `[AutoFOV] weapon` line has `drawFov` equal to `base`.

## The script patches taken out

The owner decided that nothing with UnrealScript in it is merged into this engine (only engine-uc2 changes script):
the port's features are set through the console and the inis, and the game's script runs as it is. Taken out with
that: the patch sets (`patches/`, whose one set put Natural into the Post Processing list), the patch build
(`cmake/UT3Scripts.cmake`, `tools/scripts`), the engine's reader of patch files (`UT3ScriptPatches.cpp`, with its
calls in the linker and in `Localize`), the name-number fix only that reader needed, and the edit of
`UTProfileSettings.uc`'s gamepad lists. Epic's own script patcher is left as Epic had it.

What changes for a player: the tone mapper is chosen with `TONEMAP` (or `[PostFX] ToneMapper`); `TONEMAP` no longer
holds its choice against the list's script, since nothing in the game's script sets it. The demo takes its script
from a development tree (`run/ut3-min-linux/UTGame/Script`, compiled from `Source/*/Classes` as before) instead of
the patch build's unpatched compile.

## The menu: HDR detection and where the entries are

- **Detection.** The HDR entries of the Video page are greyed out when the display says it shows no HDR, unless HDR
  is on (`analysis/hdr.md`, "Whether the display shows HDR"): DXGI on Windows, the Wayland compositor's colour
  management on Linux, the browser on a page, `Display.getHdrCapabilities` on Android; no answer leaves them usable.
  KDE describes an SDR output with its brightness turned down as gamma 2.2 with a reference white below the peak
  (63 and 200 nits here), so headroom is no sign of HDR: only the PQ and HLG transfer functions count.
- **Placement.** The options pages list their entries in the order of the game ini's sections, with no way to put
  an entry after another; `PlaceAfter=<entry>` in a section of `BaseGame.ini` does it (`FindOptionProviders`). HDR's
  entries follow Brightness on the Video page; the post-processing's moved to the Advanced page, after Motion Blur
  and after "Enable High Quality Bloom".
- **Saving on the Advanced page.** Its script reads back only the entries it knows, so the port's check boxes and
  sliders write their value themselves as it changes (`PostFXPublishWidgetValue`, from
  `UUIObject::NotifyValueChanged`). Pages write every entry as they open; a write of an unchanged value is skipped, or
  opening the page would have pinned every default in the player's ini.
- **Greyed entries** are disabled widgets (Epic's own way, `UTUIOptionList.EnableItemAtIndex`), and the keyboard's
  focus chain passes them by: on the private X server, Down from Brightness goes to Post Processing.
- **`HDR PATTERN`** shows on the page (Chromium 156, `-HDR -HDRFORCE`): a grey field, white bars and the bright box.
  It now toggles when given no value.

## A program's first draw on Direct3D 11: integers in vertex streams; one completion query a frame

A trace of a match on a Surface laptop (Edge, ANGLE on Direct3D 11) showed the browser's GPU process busy for 160 to
700 ms within milliseconds of a program's first draw, not at its link, and the engine waiting for it in program
queries (`getProgramParameter`) or behind a full command buffer (`uniform4fv`).

- ANGLE's Direct3D 11 backend has no vertex format for integers read as floats (`formatutils11.cpp`:
  `R8G8B8A8_USCALED` and `R16G16_SSCALED` are `VERTEX_CONVERT_GPU`, fetched as `_UINT` and `_SINT`). A program
  drawn with such an attribute gets a vertex shader of its own for that input layout, compiled at that draw
  (`ProgramExecutableD3D::getVertexExecutableForCachedInputLayout`, called from
  `Context11::triggerDrawCallProgramRecompilation`); the link compiles the all-float layout only. Packed normals,
  UBYTE4 (bone indices, the terrain's positions and heights) and SHORT2 (the terrain's gradients) went to OpenGL
  that way. Normalized formats are read as they are there (`VERTEX_CONVERT_NONE`), and on Vulkan and Metal.
- They now go normalized: bytes as `GL_UNSIGNED_BYTE`, SHORT2 as `GL_UNSIGNED_SHORT` (the same bits; every OpenGL
  converts unsigned values by one rule, signed ones by two). The declaration says per attribute location how its
  data is stored (`u_posfix.zw`, two bits a location), and every vertex shader, translated or the simple
  renderer's, reads the integers back rounded: exact for every value even four units in the last place off, so
  bone indices and terrain heights are what Direct3D 9 gives. Still one program per shader pair, whatever the
  declaration. The GLSL changed, so stored program binaries are linked again.
- Checked: every shader of retail's and the shipped shader cache (49,662) translates, compiles and links in OpenGL
  3.3 core and OpenGL ES 3.0 on Mesa, as before. In the page, the same paused frame drawn with the old formats and
  with the new ones (a switch of a diagnostic build) is equal to the pixel: the front end with its Krall, DM-Deck,
  a player seen from behind, a Scorpion, WAR-Torlan's terrain, the simple renderer. Against the build before, a
  paused view of DM-Deck is equal to the pixel (the simple renderer: one edge pixel, the compiled shaders round
  differently), with 1,507 programs in both.
- A pending program was asked about once a frame each, and every question waits for the browser's GPU process: one
  frame of the trace held 43 of them, 3.6 s. Now one question a frame in all, in turn over the pending programs
  that draws want; a complete one is finished (its link status, its uniforms' locations) at its next draw. The
  first-draw lines count the questions' waits. The cost is latency: with parallel compiling in this machine's
  browser (ANGLE's `enableParallelCompileAndLink`), 118 programs linked ahead and first drawn together were drawn
  one a frame, the last 3.7 s later, their draws left out until then.
- The summary line of the first-draw pairs, which a page reports home, comes five seconds after the first of them
  (fifteen before), so fewer are lost when a tab closes.

Not settled: what the Surface does now (this machine's Vulkan has the scaled formats, so the stall never showed
here). ANGLE also compiles a pixel shader per output layout (`getPixelExecutableForCachedOutputLayout`), and the
renderer's depth-only framebuffers (`DrawBuffers(GL_NONE)`) are not the layout a program is linked for.

## A family check met a package the async loader was making

A net guest on a page stopped at `check(!Obj->HasAnyFlags(RF_Unreachable|RF_AsyncLoading))` in
`StaticAllocateObject`, from `CreatePackage` in `IsPackageClosureHere` (`ut3 net`, `two-instances`, now and then).

- The server sends a guest the packages it loads that are not `ServerSideOnly` (`USES`). Retail's characters are
  flagged; the mods' are not (the completion callback says so for each). The guest's `VerifyPackageInfo` loads such
  a package async once its own loader rests, which is when its game starts the next character family as well.
- The async loader marks what it makes `RF_AsyncLoading` until that package is done, and `FindObject` does not see
  such objects. A family check that came after the loader had made the package object found nothing and made the
  package again, and the allocator refused to replace an object being loaded. A diagnostic build logged the object:
  the package itself, `RF_AsyncLoading` and not unreachable. Garbage collection takes no part: `CollectGarbage`
  takes every unreachable object out of the hash as it marks it.
- The check now counts such a package, whose imports it has not read, as not here (`UObject::IsBeingAsyncLoaded`):
  the family waits as for a file still arriving, and the waiter asks again until that load is done, which clears
  the flag. During a match's first characters that family's players get the default character, as for a file
  still arriving.
- Only a page runs the check (`GBackgroundFileHook`). In a single-player game every family check comes before its
  packages' own loads and reads their imports first, so it never meets one of them being made.

## Material compiles in a page: the UTF-16 printf's retries

A trace of a match on a Surface laptop put most of the time of the material compiles in play (the RuneStorm mod's
gore and its characters' material instances, `UMaterial::CompileStaticPermutation`) in `tc16vsnprintf`, under the
material translator's `AddCodeChunk` and `FString::Printf`.

- `AddCodeChunk`, `FString::Printf`, `appSprintf` and the log format into a buffer and, while the result is -1, try
  again with one twice the size (from 256 or 1024 characters). Our UTF-16 printf counted every character of the
  result, past `Count` too, before it returned -1, so every attempt formatted the whole string. The translator writes
  the code of the chunks a chunk uses into it, so a large material's chunks run to tens of thousands of characters.
- It now stops once `Dest` is full (-1, the first `Count` characters, no terminator, as Visual C++'s `_vsnwprintf`)
  and reads a `%s` argument no further than fills `Dest` or the width. Bytes and results are the same: 26,848
  formats (every conversion, flag, width, precision and length the engine uses, `*` arguments, null strings, wide and
  narrow strings up to 20,000 characters, 4,000 random mixtures) at every `Count` from 0 to the length + 3, 2.8
  million calls, built for x86-64 and for wasm32, differ in no result and no character of the buffer or of a guard
  band behind it. The one difference: a `%n` after the point where the buffer is full is no longer stored; no format
  string of the engine has one.
- A retry loop like `AddCodeChunk`'s, on an argument of 3,000 / 30,000 / 300,000 characters: 2.1 / 4.0 / 4.5 times
  faster (wasm32 under Node). Stopping alone gives 1.4 to 1.7 times; reading `%s` only as far as needed the rest.
- In the page (this machine; `CH_Cx_Gore`, `CH_DHGargoyle_Male` and `CH_Cx_Zombie` loaded from the front end by a
  diagnostic command): the same 74 material compiles of 26 sources, each source with the same length and CRC, either
  way. The characters formatted fell from 265 to 77 million (35,749 calls, 11,240 of them retried), the translation
  of the materials the shader cache has from 473 to 232 ms, of the Zombie's main material (a source of 203,000
  characters, 22 compiles) from 17 to 7 ms a compile.
- The gore materials are small (sources of 11,000 to 13,000 characters): their translation is under a millisecond
  either way, and their compiles (0.2 to 3.2 s each here) are vkd3d's HLSL compiler on four threads. A third of the
  engine thread's time in them is waiting for those threads, most of it for the allocator's one lock
  (`emscripten_builtin_malloc` and `free` under vkd3d's arrays, copy propagation and instruction lists).
- In play (RR-Cx-CypressCoast, RoadRage with 8 bots, three runs each way, the families differing from run to run):
  every material compiled both ways had the same sources (31 materials, 47 sources). A compile of a character's
  material instance (`CompileStaticPermutation`) translated in 3.7 instead of 8.3 ms (`M_CH_Cx_Savior_MainBase`, 168
  and 87 compiles), 6.2 instead of 11.3 ms (`M_CH_Gargoyle_Global`); in the runs with the same families (230
  compiles) translation took 419 ms against 797 and 858, with 106 against 311 million characters formatted. The gore
  materials took what they took before (`M_Cx_Gore_VisceraBase` 2.6 to 3.0 s in one frame, four others about 0.5 s
  each): that is vkd3d.
- Not settled: Epic's doubling from 256 still formats a chunk two to three times over (2.3 million characters for
  the Zombie material's compile); formatting each chunk once would take about a third off a translation here.

## Programs linked ahead: asked about and finished at a frame's start

The Surface trace that followed the first-draw fixes still had frames of 0.9 to 1 s in which 18 or 19 programs linked
ahead were finished together; each finishing waits twice for the browser's GPU process (the completion question, and
the link status, which fetches the program's whole info), about 20 ms each while that process is busy, 1 ms idle.

- The one question a frame came at a draw, and a program it found complete was finished at its next draw: programs
  found complete while no draw wanted them (a menu's, an object out of view) were all finished in the frame that
  drew them again, and every wait came mid-frame, behind the commands the frame had issued so far.
- Now the question comes at the start of the frame's drawing (`BeginDrawingViewport`, `FinishWantedPrograms`), and a
  program it finds complete is finished there at once: at most one question and one finishing a frame, both before
  the frame's draws. A draw that wants a pending program only puts it on the list. The uniform locations come from
  the info the link status fetched; no wait is left to drop.
- One diagnostic build, four ways (a switch): A the code before (one question a frame at a draw, finished at the
  next draw), B one question per wanted program per frame at its draw, finished there (A without the one question a
  frame), C this, D C with questions and finishings at the frame's start until 3 ms are spent. RR-Cx-CypressCoast,
  RoadRage with 8 bots, headless Chromium on ANGLE's Vulkan with parallel linking (Quadro P620), a fresh browser
  profile and no driver shader cache each run, runs interleaved; the first 30 s of play (lateness over 65 s);
  median of the runs (range):

  | | A (3 runs) | B (3) | C (6) | D (3) |
  |---|---|---|---|---|
  | frames >= 100 ms / of them by finishing | 5 / 1 (3-5 / 0-2) | 5 / 2 (4-6 / 2-3) | 3.5 / 0 (3-10 / 0) | 3 / 0 (3-4 / 0) |
  | worst frame / worst by finishing, ms | 659 / 265 | 992 / 286 | 633 / none | 640 / none |
  | questions + finishings, ms in all | 427 (272-448) | 310 (265-378) | 255 (174-598) | 248 (205-269) |
  | the most waited in one frame, ms | 106 (33-123) | 137 (104-178) | 20 (4-36) | 38 (7-42) |
  | the most finishings in one frame | 41 (21-44) | 43 (27-50) | 1 | 6 (5-6) |
  | lateness p50 / p90 / max, s | 2.9 / 10.0 / 11.3 | 0.3 / 8.7 / 8.7 | 1.8 / 3.5 / 3.8 | 0.9 / 1.5 / 1.6 |

- Here every program linked while the level loaded was complete by the first frame (a probe asking all 2,517 of
  them every two seconds found none pending at the first frame, 9 s after the level was up), so every program drawn
  late was drawn after compiling had ended, in every arm: the lateness is the finishing queue's own. The worst
  frames that are not finishing (0.4 to 5 s) are a gore material compiled in play or the match's start, in every
  arm.
- C is kept: no frame of it waited more than one question and one finishing (the most finishings in a frame: 1,
  against 41 and 43), no frame of 100 ms or more came from finishing, less wait in all (255 ms against 427 and 310)
  and the latest program 3.8 s late against 11.3 and 8.7. B finishes the programs drawn every frame sooner (median 0.3 s) by
  asking each of them every frame: up to 50 questions and 50 finishings in a frame, which at the Surface's 20 ms is
  a second.
- Not settled: D, which needs more than one question a frame, halves C's lateness (0.9 / 1.5 s) for a frame cost of
  the 3 ms budget plus one question and finishing over it; the most waited in a frame here was 42 ms. A choice for
  the owner, who keeps one question a frame.

## Vertex declarations kept by their elements

A page's frame on RR-Cx-CypressCoast spent a tenth of the engine's thread in `~FOpenGLVertexDeclaration`, and the
Surface's traces of the same map had it among their largest leaves (2.6 and 4.0 s of 80 s of play).

- The terrain makes its vertex factory's resources again whenever a component's tessellation changes
  (`FTerrainObject::UpdateResources_RenderingThread`, called from its `DrawDynamicElements` in the depth and the
  base pass): the factory's declaration goes and a new one is made. 8 to 26 went a frame there, 0.6 on DM-Deck.
- A declaration that goes takes its vertex array objects along, and finding them walked every such object, about
  8,500 in that match: 68,000 to 228,000 steps a frame.
- `CreateVertexDeclaration` now keeps what it makes by the elements' fields, as D3D9Drv's
  `FD3D9VertexDeclarationCache` does: a declaration asked for again is the same object, so the terrain's vertex
  array objects stay, and no declaration goes before the renderer does.
- Measured in the page (headless Chromium, ANGLE on Vulkan, Quadro P620, 1280x720, frames as fast as they come),
  main against this, four pairs of sessions in turn, eight 4-s windows each, the machine's other load as a
  covariate: a pinned heavy view 26.7 ms a frame becomes 3.0 ms shorter (-11.4% +-1.7%), the engine's thread the
  same, the graphics process unchanged; a match with 12 bots -10.4% +-3.7% (-4.3 ms). Smoothing was off in both
  (`bSmoothFrameRate` False, no frame cap, standalone).
- A paused frame drawn after the terrain was tessellated anew (the view moved away and back) equals the one before
  it to the pixel, in both builds, outside the first-person weapon and the messages the move prints.

## Volumes set by boxes when a level begins play

A page's load of RR-Cx-CypressCoast spent 3.5 s of the engine's thread (5.6 s on a first visit) in
`AActor::SetVolumes`, which `ULevel::RouteBeginPlay` calls for each of 11,553 actors: it asks each of the level's
2,154 volumes whether it holds the actor's location (`AVolume::Encompasses`), and each answer walks the volume's BSP
with its matrix and every plane made in world space again.

- `RouteBeginPlay` makes a world box for each static volume, once a call (`UModel::GetPointCheckInsideBox`): the
  brush's BSP is walked down both children of every node, as a zero-extent `PointCheck` walks down one, and every
  cell `PointCheck` calls inside is cut, in double precision, from a square on each of its planes. Each plane is
  moved out first by 2.1 units, more than the float error of `PointCheck`'s plane test for a point within
  `HALF_WORLD_MAX` (0.6 at most), and the box gets one unit more. A volume with a cell that reaches that range, or
  with a plane its matrix does not make whole, gets no box.
- `SetVolumes` leaves out a volume whose box the actor's location is outside of (within `HALF_WORLD_MAX`); the rest,
  and every volume without a box, take Epic's test as before, in the same order. The boxes belong to that one call:
  a level streamed in later makes its own for its own volumes.
- Static volumes only: once play has begun `MoveActor`, `FarMoveActor` and `DestroyActor` refuse a static actor, and
  before that no script runs. Those that are not static keep Epic's test: the default physics volume, post-process
  volumes, `ForcedDirVolume`. `Encompasses` is not virtual, and no class has its own.
- A diagnostic build tested each pair it left out Epic's way too: `Encompasses` held for none (20.2 million on
  CypressCoast, 1.1 million on DM-Deck, 1.3 million on WAR-Torlan and as many on WAR-Torlan streamed into DM-Deck
  with `streammap`). What `SetVolumes` left on each actor (its physics volume and the volumes it touches, one CRC a
  level) is main's on all four.
- `SetVolumes` in all: CypressCoast 3.50 s becomes 0.13 s, with 13 ms for its 2,153 boxes; DM-Deck 92 ms becomes 17
  (2.4 for the boxes), WAR-Torlan 120 ms 37 (2.7).
- Loads in the page (headless Chromium, ANGLE on Vulkan, Quadro P620), main and this in turns, each from a copy of
  one warm profile, with the next section's change too: CypressCoast (RoadRage, eight bots), four pairs: "Finished
  loading level" 9.90 s becomes 7.32 s (each pair 2.37 to 2.64 s shorter), bringing the level up 4.03 s 1.58 s, the
  engine's thread 8.29 s of CPU 5.78. DM-Deck, two pairs: 3.00 s becomes 2.93 s. Smoothing was off in both
  (`bSmoothFrameRate` False).

## No sleep between two asks of an inline read

`FArchiveAsync::Serialize` asks `Precache` for the bytes it needs and sleeps between asks (`appSleep(0)`). In a page
reads are inline (`GAsyncIOInline`): the read is done inside the first ask, which still answers FALSE, so each miss
cost a sleep with the data already there: 707 in a load of RR-Cx-CypressCoast, none on the stock maps (their
packages are compressed and read whole).

- With inline reads the loop asks again at once; with an IO thread (the native builds) it sleeps as before.
- A diagnostic build: 707 sleeps a CypressCoast load in main's, none with this. A sleep is about 0.13 ms on this
  machine (0.09 s a load, within the loads of the section before); on Windows the browser's shortest wait is a
  millisecond (`SleepConditionVariableSRW` under absl's waiter), about 0.8 s a load (inferred from the Surface's
  trace: 0.82 s for 707).

## Textures streamed out in a page came back black

The page's log said, eight times a visit (its cap), `level N of a 256x256 DXT1 texture is read, and the texture was
not made to be read: black is given`. Every such read was the streaming's: a texture that has all its levels and
keeps none of them (above, "Texture levels a page kept twice") is still lowered, and the smaller texture that
replaces it copies its levels from it (`RHICopyMipToMipAsync`). Every level came back black, and so did the levels
later copied from those.

- Three things lower such a texture in a page. The `OnlyStreamInTextures` rule holds a texture at all its levels
  for five minutes after it was last drawn; then the distance handlers have it again and lower it where the view
  is far. A texture the distance handler streamed in while it was not drawn is lowered once the view moves away. A
  lower texture detail (the video page's Texture Detail, `SCALE LEVEL`) lowers every such texture at once. A
  seamless travel hands the textures the next map shares (pickups, effects) back the same way.
- A diagnostic build named the caller and the texture of every read. In twelve minutes of DM-Deck (six player
  starts looked at both ways, five minutes far away, the same views, Texture Detail 3), 2,618 levels came back black
  from 564 lowerings: 2 of textures never drawn, 355 five minutes after their last draw, 207 for the lower detail;
  1,401 more levels were copied from the black ones. RR-Cx-CypressCoast with eight bots, seven minutes: 154 levels
  of 22 textures, five minutes after their last draw (the first-person arms, explosion, smoke and fire effects, a
  vehicle's damage texture, two of the map's own). The composite textures' copies (the characters) read only kept
  levels: 300 regions on CypressCoast, 105 on DM-Deck with four bots, none black.
- Seen in the page: a texture drawn again after five minutes away is black where its smaller levels are sampled (a
  floor or a wall some way off), and after a lower texture detail whole floors and walls are black. The twelve
  views, shipped against a build that keeps every level: the same before any lowering (at most 0.7% of pixels
  differ by more than 8 of 255; two runs of one build 1.1%); after the five minutes up to 24.7% (in one view the
  near-black pixels 31.8% become 41.5%); after Texture Detail 3 up to 46.5% (18% near-black become 55%).
- A texture that streams in only and has all its levels now keeps every level but its largest
  (`TexCreate_SmallerLevelsCopiedLater`): a lower texture never takes the largest level, and a texture with all its
  levels is never raised. Others keep what they kept.
- With it: no such warning on either map; the twelve views equal the build that keeps every level (at most 0.75%)
  before and after the five minutes and after `SCALE LEVEL 3`, where the shipped build differs by up to 46.6%.
- Memory, the same twelve minutes of DM-Deck with the diagnostic build's counters: the peak of kept levels 82 to 86 MB
  in three runs of the shipped rule, 104 MB with this (about 20 MB more; keeping every level of every streamed
  texture would be 148 MB, of every texture 175 to 180 MB). The wasm heap stayed at its 512 MB start in every run;
  CypressCoast with eight bots 739.5 MB with the shipped rule, 739.4 MB with this. What reaches the graphics card is
  the same (texture levels peak 205 to 214 MB in runs of any build, as the player's random character varies).
- Frame time at one DM-Deck view (1920x1080, frames from timers, no frame cap, `bSmoothFrameRate` False at the start
  and the end), main and this in two alternating pairs: both held 60 frames a second (16.67 and 16.68 ms, then 17.02
  and 16.95 under the machine's other load); the page's cap at that view hides anything smaller. What this adds is a
  copy of a full texture's smaller levels as they are uploaded.

## Ragdolls that flew apart on CTF-CBP3-SacredArt: brush volumes a world high

On the Community Bonus Pack 3's CTF-CBP3-SacredArt every ragdoll's mesh burst into stretched triangles across the
level until the body went, and the player's death camera flew about the map. Reproduced in the page (headless
Chromium, the shipped build): at three player starts a standing suicide, and a death 300 units up in the air, threw
the dead pawn 700 to 1,800 units within the first half second, and it kept jumping; `PhysRigidBodyOutOfWorldCheck`
fired every frame (119 to 428 lines in eight seconds); the death camera (`UTPlayerController.CalcViewLocation`)
went up to 1,569 units from where the player died and ended under the floor; a feign death threw the body 2,654 units; a gibbing
death threw gibs 6,226 units. DM-Deck, CTF-Strident and DM-CBP3-Cydian: the bodies lie within 50 units.

- A diagnostic build reported every contact more than a fifth of a scene unit deep: from the ragdoll's first step
  each of its bodies lay 6.4 to 7.3 scene units (some 350 units) inside a box shape of one of the map's blocking
  volumes, the box's middle 127,000 units off on each axis.
- 34 of the map's blocking volumes are wedges whose planes do not close them: their hull (`BrushAggGeom`, made again
  from the brush at load by `BuildSimpleBrushCollision`, as retail does, since the package holds no cooked data for
  them) has three corners at the world's bottom (`-HALF_WORLD_MAX`) and one at its top, 32 by 36 units across.
- PhysX 2.7.3 (physcall's `hulls` case on the map's 315 brush hulls) cooks no hull of exactly those 34
  (`ConvexMesh::loadFromDesc: desc.isValid() failed`): in retail they block no rigid body. The layer's grower made an
  eight-cornered box of each, 262,000 units across and 786,000 high, and the engine a box shape of it
  (`RepresentConvexAsBox`): 34 boxes over the whole map, with every ragdoll, gib and rigid body inside them.
- Why: the grower grows its start box by half the points' length on each side a face of theirs looks along, and
  counts a corner within a thousandth of the box's diagonal (10 scene units here) as on a plane. The needle is 0.64
  scene units across, so its first plane has every corner on or over it. PhysX 3.4's crop gives nothing for such a plane and the
  grower kept the uncut box; 2.7's is left with no hull, and the cook fails.
- The grower now ends there with no hull and the layer cooks none (`InflationConvexHullLib`, `NxCookConvexMesh`);
  the engine leaves the element out, as with 2.7. A failed grown cook for any other reason still falls back to the
  plain cook (PhysX 3.4 rejects some grown hulls that 2.7 keeps; the plain hull is 2.7's there).
- The 107,454 different hulls the retail maps ask for (the census's `NXCOMPAT_HULLS` files), cooked by 2.7.3 and by
  the layer: 2.7.3 makes none of 3; the layer now makes none of 2 of those (a brush of VCTF-Containment and one of
  WAR-Serenity, whose boxes reached 5,400 and 3,600 units past their points) and every other hull exactly as before
  (corners, triangles and reach along the axes). The third, a hull cooked without growth that 2.7.3 calls
  non-manifold, the layer still makes, within its points. SacredArt's 315: the same 34 refused by both, the rest
  alike. physcall's other cases print what they printed; `needle` holds the map's hull and seven more needles, equal
  to 2.7.3 (two needles near the line where 2.7.3 starts to fail are not in it: there 2.7.3 makes a hull of four or
  five corners that lies along one plane, the layer none).
- In the page with the fix, on SacredArt: a standing death leaves the body within 52 units of where it died and the
  camera still after 1.8 s; a death in the air falls 280 units and lies still; a feign death moves the body 23
  units; gibs land within 450 units; no `PhysRigidBodyOutOfWorldCheck` line, and the diagnostic build reports three
  contacts deeper than a fifth of a scene unit (a landing, 0.24 deep), where it reported its cap of 400 before. DM-Deck,
  CTF-Strident and DM-CBP3-Cydian as before.

## Lens flares: every depth group is occlusion-tested, and a page counts their pixels in tiles

DM-Sanctuary's lens flares (`LF_Anamorphic_Neutral_Wide_01`, the orange streak at the tower's lit window) were
never drawn, and WAR-OnyxCoast's sun flare (`LF_SunFlare_Torlan_01`) was drawn through the rock and through the walls
of a bunker. The retail game draws the first, fading it as a column covers it, and hides the second behind the peaks.

- A flare's brightness is its template's `ScreenPercentageMap` of the share of the view's pixels its box's occlusion
  query passed (`LastPixelsPercentage`, read by `FLensFlareSceneProxy::UpdateAndRenderOcclusionData`). Sanctuary's
  map rises from 0 at none to 1.2 at 0.006% of the view (77 pixels at 1440x886); Onyx Coast's is 1 everywhere.
- The component takes its template's reflections depth group, the foreground group for every flare of the retail
  maps, and the 3717 source occlusion-tests the world group only (`UpdatePrimitiveOcclusion`): no query ran, the
  share stayed at its first 0, and Sanctuary's flare got 0, Onyx Coast's 1, on every platform.
- Retail's `UpdatePrimitiveOcclusion` (UT3.exe 2.1 at 0x117aec0, called at 0xf026d9 after the frustum test) has no
  group test: it reads and queues the query of a primitive in any group and divides its pixels by the view's
  (`SizeX * SizeY`); its `UpdateAndRenderOcclusionData` (0x116f170) and `GetPrimitiveCoveragePercentage`
  (0x1179710) are the source's. Every group is now occlusion-tested, as there; an occluded flare is not drawn.
- OpenGL ES and WebGL 2 queries only say whether any sample passed: with its query running, Sanctuary's flare got 1
  pixel, 0.016 of its brightness. Where the renderer says so (`GRHIOcclusionQueriesCountPixels`, cleared by the
  OpenGL renderer on ES), a primitive whose share is read gets a query per tile of the screen rectangle its box
  covers, each drawn inside its tile with a scissor, and its pixels are what the box's outline covers in the tiles
  that passed. The tiles are a coarse grid (up to 4 a side, at least 2 pixels wide) and, when the tiles that passed
  the frame before lay in a quarter of the box's rectangle or less, a grid of up to 8 a side as fine as a pixel over
  the coarse tiles around them. A coarse grid of 8 a side alone counted a 5-pixel peek past a column as 41 (0.66 of
  the flare where retail gives 0.08). The renderers that count keep the one query.
- In the page, against a reference of tiles one pixel wide: at the reported view the flare is drawn whole (1,511
  pixels counted, 1,478 in the reference). Around the source at the reported view's distance and height, every 2 degrees, the
  count is over the reference where the box shows hundreds of pixels (up to 1.8 times, the flare whole either way)
  and close to it at the column's edge (6.4 against 5.0 pixels, 0.10 of the flare against 0.08); behind the column
  the flare is not drawn; degree by degree past the column: whole, dimmer, none for four degrees, faint, brighter,
  whole. On Onyx Coast the bunker no longer shows the sun's ring; from a hangar start, stepping sideways 40 units at
  a time, the flare is drawn while the sun's box (6 pixels) shows past the door's frame and not past either edge.
- DM-Deck's two fixed views of the frame-comparison spec, the HUD and the weapon shown: the world is the same frame
  as before (what differs is the weapon's idle sway and one animated light). The weapon, in the foreground group,
  is drawn as before.
- Frame times at the reported view, the page at the display's 60 fps, main and the fix alternately on a shared
  machine, six intervals of 10 s each: main 16.67 to 16.81 ms a frame, p99 16.8 to 23.0 ms, the slowest frame 30.5
  ms; the fix 16.67 to 16.69 ms, p99 16.8 to 17.5 ms, the slowest 29.6 ms.

## Parked vehicles thrown by a hoverboard: a hull's rows and what they touch

On WAR-OnyxCoast a hoverboard ridden into the parked Leviathan made it spasm, threw the rider off, often killed
him and flung the Leviathan away; a Scorpion or a Hellbender bumped from behind jumped ahead or, more often, two
to four metres back; a vehicle that towed a board went wild when the board was pushed into it. Not so on the
retail game. Reproduced in the page (headless Chromium, the shipped build): at the owner's spot the board reaches
the parked Leviathan at about 630 units a second, and the Leviathan leaves at 2,840 (2,570 along, 1,060 up),
rises 750 units, comes down 3,500 units away, 313 higher than it stood; the rider dies.

- PhysX 2.7 solves a vehicle's wheels with its hull's contacts; PhysX 3.4 knows nothing of the wheels, so the
  layer gives the wheels' rows what the hull touched in the step before, as rows that hold and rub but give
  nothing ("A body's hull and its wheels", `analysis/physx-layer.md`). Those rows took every body the hull touched
  as a wall, and paid no heed to dominance. The game puts a hoverboard in dominance group 16 and a vehicle in 15:
  a contact between them moves the board and never the vehicle. Yet the vehicle's rows held it to the board's
  speed, its clamped tires saw that motion and stopped it with a real push the other way, and PhysX 3.4's
  contact, one way by dominance, gave nothing back: the vehicle went backwards, by as much as the board came on.
- physcall `bump` (new: the parked car of `rock`, a box driven into its back at a steady speed for a second, then
  let go). PhysX 2.7.3: a box in a higher group than the car does not move it, at 3 or 10 units a second, nor a car
  of a Leviathan's mass; one in the car's group pushes it 1.47 ahead; a car of the same mass at 6, 1.14 ahead. The
  layer: the car went back 7.9 to 9.0 (400 to 450 game units) in the three dominated cases and 0.34 back where
  2.7.3 has 1.47 ahead.
- The rows now hold a body against a contact only where the pair's dominance lets the contact move it (between
  two moving bodies, as PhysX 3.4's contacts and the layer's joints take dominance), and where the other body
  yields too, with both bodies' response, the other moving away by what the row gave it.
- physcall with it: `bump`'s dominated cases equal 2.7.3's (0.000), the car in its own group goes 1.50 ahead
  (1.47), the car pushed by a car 1.12 (1.14); every other case prints what it printed before (533 of those 1,856 cases
  differ from the Linux 2.7.3 library, before and after).
- In the page with it, the owner's spot: the board meets the Leviathan's side at the same speed and slides along
  it; the Leviathan does not move (one sample shows 12 units a second down, nothing else), the rider stays on.
- Ragdolls have no wheels and keep their physics: a standing death on DM-Deck lies within 34 units, on
  CTF-CBP3-SacredArt within 45, with no `PhysRigidBodyOutOfWorldCheck` line.
- Two and a half minutes of WAR-Serenity with twelve bots (Scorpions, Hellbenders, Goliaths, Mantas, boards, a
  Leviathan), every vehicle's velocity each half second: no ground vehicle's changed by more than 2,500 units a
  second between two samples, nor rose faster than 1,200, before or after the change.
- More in the page, main against the change. A Scorpion driven at the parked Leviathan at the owner's spot: on main
  it touches the Leviathan after a second and is thrown 7,200 units across the map, 430 up; with the change it
  stops against the Leviathan's wheels. A board towed by a Scorpion its bot holds still (WAR-Serenity, ten bots)
  and driven into it: on main the Scorpion leaves at 1,560 along and 1,545 up and flies 3,000 units, the board
  ending 72 units from its middle.
- With the rows' change alone, one tow in four still threw its Scorpion (1,077 a second up) when the board, at
  2,000, met it. A hoverboard pressed against a vehicle stands on it with its hover wheels, and a wheel's rows
  pushed the body under the wheel back whatever the dominance; on 2.7.3 they move the board and never the vehicle
  (physcall `ride`: a light body on driven wheels on a car's roof; the car stays in a lower group, goes back 0.85
  in the same group; the layer gave 0.90 back in both). A wheel now pushes back what it stands on only where the
  pair lets it. With both, three tows (two Scorpions, one with the board at 1,990 a second into it, and a
  Goliath): none is thrown; the towing vehicles rise at up to 370 a second as their bots drive over Serenity's
  ground (not told apart from the board's part); the owner's spot as above.
- physcall `bump`'s `tow` cases (the box on the tow cable the game makes, driven into the car): on 2.7.3 and with
  the change the car stays and the box rests two skins inside it; on main the car went back 9 units and the box
  ended 4.3 to 4.7 inside the car (the board "embedded in the tank"). In the page a board pressed into a Goliath by
  W sits at the tow's socket against the tread, as in the owner's picture, on main and with the change alike: the
  board's place there is the tow's (its length is the distance at the link), not compared with retail.
- Driving, unchanged: the same Scorpion from one place on vCTF-Sandstorm, three seconds of throttle, a turn, a second
  of reverse: two runs of main differ by up to 490 units at the end (3 to 220 before the reverse); two runs with
  both changes stay within 75 units of one of main's throughout and end 14 and 59 units from it. Contacts with the world and with bodies that
  cannot move are untouched by both changes: every physcall case but the new ones prints what it printed.

## Texture reads on an IO thread

In a page the async IO system had no thread: the page's file layer served one reader, so every request was read and
decompressed on the thread that made it, inside the engine's frames, and `[TextureStreaming] StreamInBudgetMs` (4 ms)
held the stream-in work to a share of each frame. A texture's level cost 3 to 6 ms from a stored file, so about one
texture a frame changed, on top of Epic's own pace (each streamable texture is looked at every tenth frame).

- **Front end.** A thread besides the engine's that performs a file operation reads on a pair of channels of its own,
  one to main for a file's path and URL, one to the cache worker for its bytes; the cache worker serves both pairs at
  once, and the supervisor holds and asks again every channel when it restarts the worker. A reader thread keeps no
  file: a large read goes from the cache worker straight into the engine's buffer, small reads go through a read-ahead
  of one file's next megabyte (a compressed chunk's header, its table and its blocks are one call). A read it cannot
  serve stops that thread with the report, as on the engine thread. The optional `fsreader` module says how many such
  threads the page serves: one, none in a browser that keeps no files for the site.
- **Engine.** `PreInit` starts the IO thread as natively where the page serves one and files arrive in the background
  (`GBackgroundFileHook`); otherwise the IO system stays inline (`-nobackgroundfiles`, a browser that keeps nothing, an
  older front end). The log says which: `Async IO: a thread of its own, ...`. Decompression goes to the thread pool as
  natively. The stream-in budget and its timing are gone, Epic's lines back; the five-second report keeps the changes
  started and the textures waiting for their file (the front end's render-consistency test waits for five quiet
  seconds of it).

Measured on DM-Deck with four bots and the player a spectator (`SpectatorOnly=1?NumPlay=4?QuickStart=1`: the view
stays where it starts), the launcher's engine options (`-log -nostartupmovies`), 1024x768, headless Chromium on
ANGLE's Vulkan backend on the Quadro P620, the page served from this machine, frames not paced to the display
(`--disable-gpu-vsync --disable-frame-rate-limit`). Each arm on a browser profile of its own: a first visit, one
returning visit not counted, then five returning visits per arm, the arms in turn. A log line once a second, for the
measurement only, gave the changes started, the textures wanting a larger level or in the middle of a change, and the
bytes of streamed levels resident. "Settled": the first of three seconds with no change started, none wanted and none
in flight.

Returning visits, mean of five (each run's value in brackets), the second series with all three arms:

| | inline, budget 4 ms | IO thread | IO thread and read-ahead |
|---|---|---|---|
| 90% of the view's levels in, after level-up | 13.9 s [14.7 14.4 13.7 15.6 11.3] | 9.3 s [9.8 10.4 9.4 8.2 8.7] | 6.9 s [6.0 5.2 6.5 9.2 7.6] |
| Settled | 18.4 s [20.8 16.4 16.7 17.6 20.4] | 11.3 s [14.8 10.4 9.4 10.4 11.7] | 9.5 s [6.0 11.2 10.6 9.2 10.6] |
| Levels resident 10 s after level-up (of 131 to 148 MB) | 76 MB | 133 MB | 138 MB |
| Frames 5 to 20 s after level-up | 72.6 fps | 93.6 fps | 106.7 fps |
| Median of the seconds' 99th percentile frame | 32.1 ms | 18.5 ms | 17.6 ms |
| Seconds with a frame over 50 ms (of 15) | 3.8 | 2.0 | 1.6 |
| Level up after Start | 12.2 s | 12.1 s | 12.1 s |
| "Finished loading level" | 3.9 s | 4.1 s | 4.0 s |

The first series, inline against the IO thread without the read-ahead, five returning visits each: 90% in 13.6 s
against 8.4 s, settled 19.7 s against 11.6 s, 76 MB against 142 MB resident at 10 s, 67.9 against 91.8 fps from 5 to
20 s, the map's load 3.6 s against 3.9 s. Every arm has frames of 0.6 to 1 s in the match's first seconds, when the
game builds the players' characters ("Precaching...") and links programs at their first draw: they are not the
streaming's. A first visit is bound by the background downloads (two files at a time): settled 29 to 38 s in every
arm, one visit per arm and series. Without the IO thread a page runs four pool threads here (six with a player
rather than a spectator); the IO thread is one more, in a pool of eight.

Not looked at: the waits of `FArchiveAsync::Serialize` and of the IO thread for the pool's decompression are
`appSleep(0)`, a millisecond in a Windows browser ("No sleep between two asks of an inline read", above): level
loads there may take longer than here; a phone that encodes textures on three more threads.

## The tow cable: a soft linear limit, and a limit of no size

The owner, on the Goliath: a board that touches it "magnets into the tank and spazzes into it", sometimes dies of
crushing; at the tow the board "teleports to the attach position" and sits almost inside the tank. The tow is a
D6 joint from the board's front to a kinematic stand-in for the towing vehicle (moved to the vehicle every tick),
its three linear motions limited softly (spring 30, damper 6) to their length; holding forward shortens it by 300
units a second to nothing (`UTHoverBoard.cpp`). A Goliath's tow points are at its treads, inside its hull.

- The layer gave a linear limit with a spring to PhysX 3.4 as its own sprung limit, a force; and a limit of no
  size it locked. On the 2.7.3 library (`probes/limit-linear.cpp`) the soft linear limit is the angular limits'
  row (`analysis/physx-layer.md`, "The linear limit of a D6 joint with a spring"), from 0.01 short of the limit,
  and a limit of no size is no different: the first step of a body 2 beyond a limit of 6 (mass 12.8, 8
  iterations) leaves it 0.461534 a second towards the limit before the pass after and 0.457245 after, the law's
  numbers to six digits.
- physcall `tow` (new: the game's joint, kinematic stand-in, the board's mass and inertia in group 16) before, the
  Windows library against the layer: the cable shortened to nothing took the board the last 4.46 units within
  five steps and held it there (2.7.3 still 2.73 away, arriving with its speed, swinging past and settling over
  three seconds); pulled behind a moving stand-in the board trailed by 6.66 (0.47); against a box of a vehicle's
  group that holds the stand-in's point half a unit inside its face, the board ended 0.86 to 0.90 inside the box
  (0.050); against a fixed box it slid along it at 2.4 to 4.1 a second (below 0.07).
- The layer now runs the soft linear limit as that row (`AddLinearLimitRow`, the pass after in `PostStep`),
  PhysX's linear axes free; a hard limit stays PhysX 3.4's. physcall after: the free `tow` cases within 0.004 of
  the library over 240 steps, the board 0.0500 inside the box where 2.7.3 has 0.0499 to 0.0502 (the sideways
  drift along the face differs by 0.01 to 0.02 a second, the contacts' solver); all 14 soft `linlimit` cases
  equal to five digits. The 1,872 cases that were there before print byte for byte what they printed.
- In the game, against the reference build (a phystest script: a Goliath standing as its own driver on the
  player's team at vCTF-Sandstorm's factory, the player on the board 700 units behind it, the cable fired, forward
  held for five seconds): on 2.7.3 the board meets the Goliath's side and slides along it to rest at -7869.4
  -5687.5 71.9, still from 12 s on. Before, the board was taken 31 units further in to -7838.5 -5719.4 78.0, turned
  37 degrees, and from 11.5 s shook there at 16 to 35 units a second, the sign changing every sample. With the
  change it rests at -7870.5 -5688.1 72.0, 1.2 units from the reference, still.

## Ragdolls that fell stiff: a joint's error, and hard limits inside the solver

The owner: ragdolls "have springiness, but they fall as if they had immediate rigor mortis". Against the
reference build (PhysX 2.7.3) on the same script (`phystest/ragdoll.txt`, a feign death standing on
vCTF-Sandstorm): at rest the layer's right forearm stood 20.6 units off the ground and its hand 22.6, the arm
folded at the elbow (15 units from the hips), where 2.7.3 has the arm lying straight (1.0 and 0.8 high, 40 and 52
from the hips).

- The ragdoll as the game makes it (35 bodies, 34 joints, the pairs that do not collide), read out of the layer,
  is physcall's `ragdoll` case; over the layer it follows the game's own frames. Its joints have hard limits only
  (cones, hinges with one swing limited and the other and the twist locked, twist ranges), and the animated pose
  the bodies start from leaves several outside their bounds: a wrist 109 degrees about its locked twist, an elbow
  at 56 degrees on a limit of 50, a shoulder pad's anchor 0.03 off.
- physcall `lock` (new: an elbow and a cone of the game's masses started out of bounds): 2.7.3 takes back 0.7 of
  a joint's error a step, PhysX 3.4 all of it, and 2.7.3's hard angular limit is a row in the tangent of a quarter
  of the angle, which the layer ran from outside PhysX's solver with PhysX's own limit behind it. Outside the
  solver the row gave way in a chain (a knee, the body falling onto it, went 30 degrees past its limit where 2.7.3
  goes 11); PhysX's limit behind it stopped the knee at the limit and threw it back 18 degrees: the stiff fall and
  the spring.
- PhysX 3.4 now takes 0.7 of a joint's error for its hard rows and the approach to a hard limit, and a D6 joint's
  hard angular limits are made as 2.7.3's (`analysis/physx-layer.md`, "A joint's error" and "Changes inside the
  library"); soft limits stay the layer's rows. physcall: `limit.*.hard`, `upright.cone.hard.*` and the one-axis
  `lock` cases equal the library to four or five digits; `linlimit.hard.beyond`, `.zero`, `.inside.*` now equal
  too. What still differs is listed under "Measured and not yet followed" (a body taken back from beyond a hard
  limit keeps a speed on 2.7.3).
- Every other physcall case prints what it printed but `stack.jointed.ten`, `.fifty` and `stack.terrain.jointed`
  (a heavy ball on a ball joint over a foot box): nearer the library while jointed (the ball's speed at the
  fifth step -0.4250 for 2.7.3's -0.4308, -0.3399 before), the moment the ball rolls off later on as before free.
- Against the reference build, how far each body is from the hips (the ragdoll's shape) averaged over a window,
  then over the bodies (`ragdoll.txt`; the reference from itself 0.0 and 1.4): the fall 1.6 and 5.5 units off
  before, 0.8 and 2.4 now; the fall from a run 0.8 and 1.7 before, 0.8 and 1.2 now. `deaths.txt` (a suicide
  standing, at a jump's top, a rocket death): 1.5, 2.9, 1.9, 2.4, 1.8, 3.4 before, 0.6, 2.6, 1.1, 1.2, 0.6, 1.2 now.
  At rest the right forearm and hand lie on the ground (4.6 and 0.4 high, 32 and 40 from the hips).
- Not changed here: a body sunk into a height field is pushed out with a speed on 2.7.3 and without one on the
  layer (`depen.*.field`, recorded B4): a ragdoll that falls standing on terrain has its feet popped up on 2.7.3
  and kept in the ground on the layer for the first frames.

## Bodies of the game's kinds meeting: a first pass against 2.7.3

Asked after the tow: do collisions between things follow the same rules as on retail, a tank against wreck
debris, a Manta against a Leviathan? physcall `pair` (new: 23 pairs of the game's kinds with the game's masses,
inertias and dominance groups), `wheelon` (new: a wheel on a body that can move, in each pairing of groups) and
`ride` (four more pairings), against the Windows 2.7.3 library:
- Equal: every pair of bodies without wheels (the Goliath's turret, gibs, KActors, a ragdoll's body), and a
  vehicle passing over a small body its hull clears.
- The blow between two vehicles is equal; what follows parts (2 to 9 units in four seconds). The hull's rows
  between two moving bodies are a part of it: switched off for a trial, the parked car's end speed comes 2.5
  nearer and the hover vehicles' goes farther, so that is not the rule either.
- A car's corner striking the turret's corner (`pair.car.debris.aside`) throws the turret at 9.1, 1.5 on 2.7.3.
- A wheel on a body its body dominates does not hold its body up on 2.7.3 (`wheelon.dominating`: free fall from
  the first step), the layer holds it. Made so for a trial (the wheel ignoring such a body), the board passed a
  ragdoll's body untouched as on 2.7.3, but `bump.under` (a car's wheel over a box of the board's group, which
  lifts the car on 2.7.3) went four times farther from the library: no one rule covers both, and the trial was
  not kept. The layer's tire rows throw a light body under a board's wheel (`pair.board.ragbody`: 240 units in
  four seconds; 0 on 2.7.3).
Nothing of this pass is changed in the layer: the cases record where it stands (`analysis/physx-layer.md`,
"Measured and not yet followed").

## A wheel and the body under it: whose rows they are

The pass on bodies meeting left the wheels' part open: a board's wheel threw a ragdoll's body 240 units where 2.7.3
leaves it, and where one vehicle met another what followed parted. physcall `wheelrow` (new: a body on one wheel
pressed into a box or a ball, free with 0.13, 2 or 26 of mass, kinematic or fixed, in each pairing of groups,
still or sliding at 15, under the wheel or aside of it, either made first; 336 cases) and probes that each vary one
thing (`probes/wheel-pairs`, `wheel-gap`, `wheel-plane`, `wheel-bounds`, `wheel-static`, `wheel-switch`,
`wheel-board-ball`, `wheel-pair-cases`) read 2.7.3's rule:
- A wheel's rows belong to the pair of its body with the body it first stood on. They stay with that body while
  the two bodies' bounds meet (and for the step after) and the wheel stands on something in every step; what the
  ray meets meanwhile gives only the place and the normal. A body's bounds are those of all its shapes, a
  wheel's being the segment of its ray (the library's `getWorldBounds` of a wheel is that segment): with a hull
  0.1, 0.3 or 0.6 across far above the wheel, the rows left a fixed box for the next one once the wheel was that
  far past the box's end, plus a step's travel. A step with nothing under the wheel ends the hold; which body was
  made first, and an older pair the ray never met, change nothing.
- So a wheel run from the ground onto a body lying there takes that body as ground: the board over a ragdoll's
  body is pushed back by its round top and the body does not move, whatever their groups; a car's wheel over the
  board's box is lifted and the box is not pushed (`pair.board.ragbody`, `bump.under`).
- The stop at the suspension's end acts on what the ray meets: a car's wheel come down on the Goliath's turret
  pushes it down (`pair.car.debris`).
- Each row moves the two bodies as the pair's dominance lets it, as a contact does: a wheel's body over the other's
  group is not held up by it and pushes it away with the whole row (`wheelrow.over`: the box takes 0.770, what the
  wheel's body takes from a fixed box); one under it is held and moves nothing; a kinematic body above the wheel's
  group neither holds nor is pushed.
- A fixed actor in any group but 0 holds no wheel at all (`probes/wheel-static`; the engine leaves fixed actors in
  0, and `wheelrow` makes its fixed ones so).

physcall `pair` had left the vehicles, the turret, gibs and KActors in group 0; the engine's default is 15
(PrimitiveComponent's `RBDominanceGroup`), which the cases now use.

The layer had the ray's body as the other, dominance on that body's side only, and the other's motion fixed for
the step: two equal bodies took 0.734 and 0.865 where 2.7.3 gives each 0.389. Now:
- `NpWheelShape::Owner`, and two sides (`FSide`): the spring and the tire against the owner, the stop against what
  the ray meets, each moving the two bodies as the pair's dominance lets it.
- The other body's motion is seen in the passes as the wheel's body's is where it has rows there (wheels, or a
  wheel moves it), with what gravity adds in the step, and what holds it is solved beside them: the contacts of
  every body whose bounds meet a body with wheels are gathered for the next step. Without that a car come down on
  the turret pushed it into the ground, PhysX 3.4 threw it out, and the case parted by 73.
- The pass after the integration takes the point as far from each centre of mass as before the step; it took it
  where the ray had met, on a body that had moved since: one sliding at 15 turned at -0.3 in the step it landed,
  0 on 2.7.3. Its stop moves the wheel's body alone (moving the other too, the car into the turret parted by 10.9
  and 7.5 aside).

Against the Windows 2.7.3 library, the largest difference in each case, before and after:

| case | before | after |
|---|---|---|
| `pair.board.ragbody` | 240.75 | 0.0004 (equal) |
| `pair.hover.debris` | 0.30 | 0.0006 (equal) |
| `pair.car.debris` | 1.25 | 0.68 |
| `pair.car.debris.aside` | 7.60 | 1.13 |
| `pair.heavy.car` | 5.06 | 2.72 |
| `pair.car.heavy` | 2.25 | 1.77 |
| `pair.car.car`, `.aside` | 0.74, 2.82 | 0.74, 2.82 |
| `pair.hover.heavy`, `heavy.hover` | 0.079, 0.34 | 0.077, 1.22 |
| `pair.hover.car` | 25.8 | 27.6 |
| `bump.under`, `.rise` | 0.22, 0.11 | 0.091, 0.006 |
| `bump.under.fast`, `.rise` | 0.017, 0.019 | equal |
| `ride.equal`, `.dominated` | 1.84, 0.89 | 0.079, 0.77 |
| `ride.over`, `.light` | 6.79, 1.48 | 44.5, 45.8 |
| `wheelon.equal.light` | 9.54 | 0.75 |
| `wheelon.dominating`, `board.ragdoll` | 18.5, 19.3 | 11.1, 9.3 |
| `wheelrow` | 268 of 336 differ | 120 |

Every case of a wheel pressed in still is equal now; what differs is a wheel sliding over a ball (a fixed ball
too: the ray on a sphere's side and the tire's directions there) and the third step on a box the wheel's body
dominates, moving at 12 (within 2 %). Of the other cases, the wheels' families come nearer (ledge 27 differing to
17, steep 11 to 6, hover 65 to 59, sleepcount 1 to none, the largest differences in `ledge`, `steep`, `bump` and
`pair` a tenth to a twentieth of what they were); two recorded bounds are passed by a little and raised:
tracks turning on the spot report their hold and slip a few steps apart (`tire.track.spin.wheel`, 2592 for 2292),
a hover body meeting a slanted ledge slowly parts by 3.29 for 3.14 (`ledge.high.hover.slant.slow.body`, 547 for
523). `sleepcount.plane.touch.wheel4` is equal now and its record struck.

What the change brings to light or leaves:
- A body in a lower group sinking into one of a higher (`ride.over`, `wheelon.dominating`): the lower one now falls
  through as on 2.7.3 (the rider's height equal to the third decimal); PhysX 3.4 then pushes the higher one out of
  the overlap faster (the car at 20 where 2.7.3 sends it at 2.5). The contacts' part, open.
- A wheel crossing from one free box onto another it touches while the first sinks away (`probes/wheel-switch`):
  on 2.7.3 there are steps without rows; the layer stands on the second at once. Two touching free bodies only.
- Wheels whose body has no other shape that collides (`wheelon.ghost.*`): 2.7.3's stand on nothing fixed. The
  game's vehicles all have a hull.
- Vehicles on wheels meeting: the blow is equal, what follows parts (above).

The jointed stacks that moved with the joints' 0.7 (`stack.jointed.ten` and `.fifty`, a light body jointed under a
heavy one, the heavy one toppling off): the topple follows 2.7.3 as closely as before or more (the heavy ball's
height at the 30th step 0.013 off, 0.010 before; the light one starts to tip with the library's, a few steps later
before), and the heavy one lands a step after the library's, which the largest difference counts (3.6 at that
step). Then the light body is thrown up harder (2.0 where 2.7.3 gives 0.8 on the fifty), as before. A ragdoll's
chains are of gentler masses than 1 to 50; its runs against the reference came nearer with the 0.7.

Where two vehicles meet, each one's hull rows had the contact as a row of its own, taking the other body as fixed
at its velocity of the step before. A contact between two bodies whose rows are both in the passes is now one
row, solved by the body with wheels (of two alike the one made first) for both, each seeing what it gives the
other: `pair.car.car` 0.74 to 0.54, `.aside` 2.82 to 1.37, `pair.car.heavy` 1.77 to 0.62, `pair.hover.car` 27.6
to 25.5; `pair.heavy.car` goes from 2.7 to 3.1 (equal within 0.03 for the first 1.8 seconds after the blow, then
a second knock between the two lands otherwise).

The certificate's courses and world scripts, run on the binary before the rule and on the one with it, judged
against the reference records of WorkUT3's cache (those of the flying vehicles, the Darkwalker and the Leviathan's
and Manta's short courses no longer match either binary there, both alike): every course and body is where it was
but for the Leviathan (81 to 64 units on the short course, 15.8 to 12.6 on WAR-Torlan), the hoverboard (68.9 to
67.4), and two recorded ones the pass after the step's arm moves: the Manta driven fast onto a platform parts from
the reference as before, nearer at first, and comes to rest 242 units from it where it was 208 (its record 322.8),
the Leviathan made into a Viper 26.1 for 25.8 (26.2). The world's debris, stranded props, deaths and swinging
props are as they were; the carbonfire record was set a hair under its measured 787.33 and is 787.4 now. The tow
onto a Goliath ends where it did. The ut3 E2E specs that move bodies (bots' deaths, the Scavenger's ball, a pawn's
fall and walk) pass on the web build.

## Waits for the IO system that a Windows browser rounds up

The owner's Chrome trace on Windows of a press of Instant Action on the main menu, from the live site with every file
stored: the game thread loaded the scene's packages for 4.75 s (`UUIDataStore_Images` through `StaticLoadObject`,
mostly `ULinkerLoad::CreateLoader` asking for a package's first 128 KB again and again), while the IO thread fulfilled
about 300 requests at about 15.5 ms each: the texture levels the menu was still streaming in (one stored file each,
`SplitMips`), queued before the scene's packages, then those packages. Of each request's 15.5 ms:
- about 6.5 ms was its file's read from the cache worker, which opened the file first (the front end's part: the
  cache worker now opens a session's files ahead of their reads, in the order the last session read them);
- about 8 ms was `FulfillCompressedRead` sleeping until the pool had decompressed the chunk (`appSleep(0)` between
  asks). `appSleep(0)` is `usleep(50)`, a timed wait, and a Windows browser ends a timed wait at the system's next
  timer tick: many lasted 15.76 ms, while the decompression was done 0.15 ms after the sleep began. The tick depends
  on the machine's timer resolution (other programs, mains or battery), so the same press took a moment one time and
  ten seconds another. Linux's timed waits are precise: this machine shows none of it.

Every wait for the IO system that a load reaches now ends when what it waits for ends:
- **The IO thread, for a chunk's decompression** (`FulfillCompressedRead`): `FAsyncWorkBase::WaitUntilDone` waits on
  the work's `DoneEvent` off consoles (consoles keep asking). Epic's STAT counter around the wait stays.
- **The game thread, for a package read** (`FArchiveAsync::Serialize`, `FlushCache`): the IO thread triggers an
  event (auto-reset) as it finishes each request, and `appAsyncIOWaitForRequest` waits on it, a millisecond at most
  (another waiter may have taken the trigger), then asks again.
- **The game thread, for a package of the startup precache** (`ULinkerLoad::CreateLoader`, the whole file
  `AsyncPreloadPackage` reads): the same.

A measurement build counted every short sleep (`appSleep` under 20 ms) and the rendering thread's two waits of a
millisecond, by the two functions above each, while `-POLLCOUNT` was on (stripped before the commits). In a boot to
the menu with Instant Action pressed as the main menu came up, and in a launch to VCTF-Suspense with eight players of
the RuneStorm faction (a cold run and a warm one each), the sleeps reached were the three loops above, and nothing
else:
`FArchiveAsync::Serialize` at least 1,849 times a warm boot, `CreateLoader` 74 times (the decompression wait was
counted from a trace, below); no rendering thread (a page draws on the game thread), no texture streaming flush, no
`BlockTillAllRequestsFinished`. With the three changes the same runs reach no sleep at all; the game thread waits 586
times on the event in a boot with Instant Action (371 ms in all, at most 1.2 ms each), 569 in a load of
VCTF-Suspense, and 14 times for a precached package (14.6 ms).

Not a sleep, and left as it is: `ULinkerLoad::Tick` asks `CreateLoader` again at once while a package's first
128 KB come (it costs a core, not a tick). The IO thread took requests in turn (`PlatformGetNextRequestIndex` was
first in, first out on every PC platform, whatever their priority), so a package a menu waits for came after every
texture level queued before it; the owner's freeze was mostly that queue (below, "The IO queue by priority").

Measured on this machine: headless Chromium on ANGLE's Vulkan backend on the Quadro P620, the page served from this
machine with main's front end, a fresh browser profile per run: a first visit (the store filled, Instant Action
pressed 20 s after the menu), then three returning visits on reloads, each pressing Instant Action as soon as the main
menu was on top (about 1.1 s after the menu's world came up, the menu's textures still streaming). The engine thread's
frames are its worker's animation frames; "the freeze" is the time from the key to the first frame after the longest
gap. The arms in turn, the order reversed every other round, while other sessions ran their own work on the machine.

| Returning visits | main (b9a65ccf) | the three changes |
|---|---|---|
| Instant Action: key to the first frame after the freeze | 382 ms mean, 358 median (27 visits) | 342 ms, 323 (24) |
| Instant Action: the longest frame | 254 ms mean, 233 median | 216 ms, 200 |
| Start to the menu's world up | 11.01 s mean, 11.17 median | 10.65 s, 10.08 |

Traced (Chrome's sampling profiler on every thread, the last returning visit, from Start through Instant Action, one
run each):

| | main | the decompression wait | all three |
|---|---|---|---|
| IO thread waiting for a decompression | 1,125 waits, 1,357 ms (sleeping) | 1,025, 1,185 ms (event) | 1,009, 1,288 ms (event) |
| IO thread reading from the cache worker | 509 reads, 1,038 ms | 505, 1,026 ms | 508, 1,103 ms |
| Game thread waiting for a read | 162 waits, 587 ms (sleeping) | 168, 571 ms (sleeping) | 164, 633 ms (event) |

On Windows each of those sleeps ended at the next timer tick instead: about 1,100 decompression waits and 165 waits
for reads a boot with Instant Action, each up to 15.6 ms late. Not measured: the owner's laptop on Windows.

## The IO queue by priority

`FAsyncIOSystemBase::PlatformGetNextRequestIndex` now takes the oldest request of the highest priority on every
platform (a console's ordering by disc layout stays its own): the game's package reads (`AIOP_Normal`: a linker's
precache, `AsyncPreloadPackage`) go before texture streaming's (`AIOP_Low`) queued earlier. A handle's destroy
request, which had no priority set, has the lowest. `SetMinPriority` (what `FlushAsyncLoading` asks for) is still
not honoured on the PC platforms.

Measured as in the section above, both of its fixes and the front end's open-ahead in both arms, Instant Action
pressed as the main menu comes up. A measurement build logged the queue every 250 ms (requests waiting by priority,
the oldest texture request's age, what was served and how long it had waited) and could hold each request 15 ms
(`-IODELAY=15`, the owner's per-request cost on Windows before the fixes: 6.5 ms reading, 8 ms sleeping); stripped.

| | first in, first out | by priority |
|---|---|---|
| This machine's reads: key to the first frame after the freeze (12 visits each) | 316 ms mean, 316 median | 310 ms, 309 |
| This machine's reads: the longest frame | 187 ms, 184 | 184 ms, 183 |
| This machine's reads: VCTF-Suspense, Browse to level up (4 visits each) | 3.92 s | 3.93 s |
| Each request held 15 ms: key to the first frame after the freeze (6 visits each) | 8,371 ms, 8,426 | 522 ms, 522 |
| Each request held 15 ms: the longest frame | 8,247 ms | 398 ms |
| Each request held 15 ms: the longest a package read waited after the press | 7.9 to 8.2 s | 48 to 53 ms |
| Each request held 15 ms: texture requests left under 20, after the press | 19.7 to 19.8 s | 19.7 to 19.8 s |

Here a request takes 1 to 2 ms, so at most 53 texture requests were ever queued at the press and the order hardly
matters. Held 15 ms, 512 to 532 were queued: first in, first out, Instant Action's packages waited for all of them;
by priority they went first, and the scene's own textures (up to 1,160 requests queued in all, 652 the other way) were
asked for 8 s sooner and waited longer (at most 18.7 s against 11 s), while the queue emptied at the same moment: the
same work in another order, no request left behind. A returning visit stayed 40 s after the press to watch it empty.

## A joint's rows, their order, and the order of the joints

The jointed stacks (physcall `stack.jointed.*`: a light foot on the ground under a heavy ball on a ball joint, 1 to
50) had come apart after the joint's error was made 2.7.3's 0.7 (1.2 to 3.6 and 0.6 to 3.05 times past the
tolerance), and the ragdoll still lay otherwise. Probes that vary one thing, each run on the 2.7.3 library and over
the layer (`tools/dev/physcall/probes/joint-rows.cpp`, `joint-order.cpp`):
- The stack taken apart: with a ball for a foot (one contact) the two libraries agree to the last digit; with the
  ground released after the first step (the joint alone, the foot moved off its anchor and turned) they part in
  the next step. So the joint.
- A light box and a heavy one on a joint, the box moved off the anchor and both turned, one solver iteration: a
  locked point is three rows, the first along the step from the first anchor to the second (it takes back 0.7 of
  that step), the other two square to it, the plane space of its direction; under a step whose square is within
  the float epsilon (1.19e-7: the switch lies between 1.19e-7 and 1.195e-7) the first body's frame's axes. Each
  body turns about its own anchor. A joint's angular rows come first, its locks and then its limits, its linear
  ones last. The rows are solved as they are: PhysX 3.4 makes its hard rows independent of each other first, so a
  body moved off two locked axes at once came to rest, where on 2.7.3 a third of the error goes in the step and
  the bodies keep closing. A model of these rows reproduces the probe's variants (`gen`, `zdir`, `eps*`, `sweep*`,
  `angonly.*`, `lim.*`, `gen.free.*`) to a few millionths in a step; the layer now equals the library on all of
  them to 1e-5 over four steps, but for a joint with all six axes locked.
- A chain of four bodies on three point joints, the bodies and the joints made in every order: the library takes
  the bodies in the order they were made and, for each, its joints the newest first, solving a joint where it is
  first met (all 21 orders tried agree with that to 1e-6; not a traversal from the first body). PhysX 3.4 sorted
  the joints newest first and partitioned them by the first partition both bodies leave free, which reorders a
  chain: the layer's PhysX 3.4 sorts them in 2.7.3's order and gives each joint the partition after every one its
  bodies used.
- The layer's own rows (drives, soft limits): their pass after the step is made with each row as it was before
  the bodies moved, as the library makes it (`upright.wide.inertia`, a body of very uneven inertia on the
  stay-upright joint, was 2 parts in 1,000 off from the second step).

- A hard linear limit (PhysX 3.4's own row) turns the first body about its own anchor too: a body limited along one
  axis, the others free, turned about the far anchor instead of moving back (`linlimit.hard.x`, 317 times what is
  allowed, now equal).

physcall against the retail game's 2.7.3 (Windows), before and after: 759 of 2,388 cases differed, 747 of 2,427 now
(the 39 new `jointrow` and `jointorder` cases all equal), none newly differing. Newly equal: `lock.cone.beyond`, `.cone.mixed.pair`,
`.elbow.beyond`, `.elbow.beyond.pair`, `.elbow.mixed`, `.elbow.mixed.pair`, `.elbow.swing1`, `.elbow.swing1.60`,
`.fixed.mixed.110`, `.fixed.swing` (a body taken back from beyond a limit now keeps 2.7.3's speed and turns on
through it), `upright.wide.inertia`. `stack.jointed.ten` 3.60 to 0.106 (77 to 2 times what is allowed),
`stack.jointed.fifty` 3.05 to 0.55 (65 to 21); the heavy ball lands on the library's step. What they keep is the
foot's four corners on the ground: at one iteration the box alone, turning, parts by 8e-5 a second in the step
after the first, which the toppling stack carries on (the contacts' solver). `tow.wall.inside` falls asleep 40
steps earlier than before and 2.7.3 (its sideways swing along the box was 0.012 off before and is the same).

The ragdoll as physcall makes it (`ragdoll.float`: no ground) now agrees with 2.7.3 to 0.003 over 60 steps with
the pairs of its bodies kept from colliding; with them its cloth chain parts in the first step
(`b_reaper_cloth_front_01`, a box of 0.004, against the left thigh's capsule: before either library reports a
contact between the two; in the second step both report the same two points, in the other order). In the game (`ragdoll.txt`
against the cached reference) the first frame already lies 6 units off at the ankles and legs, before and after,
from the feet on the height field (D1); with PhysX 3.4's legacy height fields (an experiment, not kept) the first
frame is 2.4 units off at the same cloth body. So what keeps the ragdoll apart from the reference is the contacts:
the height field under the feet, and the self-collision of the cloth chain and the limbs. The props of
DM-CarbonFire (`carbonfire.txt`: a KAsset each on a ball-and-socket joint, swung by the level's force and sliding
on the floor) now stay within 0.1 unit of the reference until 6.9, 9.6 and 14.2 s (1.5, 4.6 and 7.6 before), within
1 unit until 21.4, 14.8 and 31.9 s (3.1, 6.1, 10.1); two still part at 57 and 60 s (757 and 691 units at the most,
787 and 702 before).

The certificate's courses, ragdoll and world, on b9a65ccf and on these laws, both against the cached reference
records: the same nine courses fail on both (their references are stale), the ragdoll fails on both (hips 24.4
and 27.0, any body 72.9 and 82.5); the world passes on b9a65ccf and not here: a gib of the rocket death bounces to
1,147 units where its bound is 943 (365 before) and the Goliath's turret rolls to 229 where its bound is 211 (205
before), the Manta onto the platforms to 326.8 for its 322.8 (322.7). Each of these leaves the reference at the same
frame before and after (the gibs and the turret where they are thrown, 18 units off on both; the Manta at 2.1 s):
what differs comes after the run has already parted from 2.7.3. Carbonfire's props, the deaths' ragdolls (hips 48.4
for 47.7, any body 113.4 for 112.4) and the other gibs (173, 48 and 99 units for 199, 148 and 151) move by as much
either way.

Not followed: a joint with all six axes locked (its rows are neither PhysX 3.4's nor the ones above) and a linear
limit with a spring whose anchor is off a spinning body's centre (1.6e-4 in the first step). The order of the
joints is by when their bodies and they were made, counted as made: PhysX 3.4's node and constraint numbers are
places it hands out again, the last released first, so they followed what the scene released before.

## Islands: what a body far away did to a ragdoll

A branch that changed only wheels moved the certificate's ragdoll (any body 72.9 to 50.4 units from the
reference), the Goliath's turret (205 to 114) and the gibs, in scenes where no wheel touches them; the joints'
laws moved the same numbers. The game's random stream was not it: its state, written every frame, was the same on
both builds over the whole debris run. PhysX 3.4 was: it solves islands together, up to 128 bodies to a batch,
their joints and contacts sharing its partitions and its four-wide rows, and takes an island's bodies in the order
its island manager gathered them, which follows what the scene made and did before.

On the 2.7.3 library a chain of jointed boxes tumbling onto the ground moves to the last bit the same alone, with a
box falling far away and with a stack resting far away (`probes/islands.cpp`); over the layer the stack moved the
chain. In the game a Scorpion made 20,000 units above the map, falling alone, moved the player's ragdoll by 16
units at its second fall. With each island solved by itself (`solverBatchSize` 1) the chain no longer moves; the
ragdoll still did, by 9 units, until the island's bodies were also taken in the order they were made; then both are
the same to the last digit. physcall is the same but for the six `ride` cases (a body carried on another: nearer
2.7.3) and 69 ragdoll cases, which the order of the bodies moves after they first part from 2.7.3 at their
contacts, 36 nearer and 33 further: in what order 2.7.3 solves an island's contacts is not measured.

## A wheel's rows against PhysX 2.7.3 again: where they act, the tire's load, its last pass, the step after

The owner asked that the physics gaps be closed rather than recorded. Probes that each vary one thing
(`tools/dev/physcall/probes`, each built against the 2.7.3 library and, where it says so, over the layer too) gave
these laws; each is in the layer now.

- Where the ray meets another body than the one the wheel's rows belong to (the owner, "A wheel and the body under
  it" above), 2.7.3 pushes the owner at the point and along the normal the ray found, taken in the frame of what it
  met and put in the owner's frame: the pair keeps its contact in its second actor's frame. `probes/wheel-switch`
  (a wheel crossing from one free box A onto another B while A's pair still holds, A and B kept apart): in the step
  the wheel first stands on B, A was turned the other way on 2.7.3 than the push would turn it where the ray met B
  (its spin from 0.1767 to 0.1275, the layer to 0.2061), and the wheel's body rose at 0.6714 against the layer's
  0.4209. With the law 0.6637, A's spin 0.1266. The steps "with no rows" of that probe are the layer's too: the
  spring has nothing left to push against while A sinks away.
- A tire's load is the suspension's force times the cosine of the ground's normal to the wheel's axis
  (`probes/wheel-slope`: a wheel held over a slope turned by 0.3, 0.6 and 1.0 about either axis, a flat tire
  function so that its value is the same at any slip: what the tire reports is value x load x step times 0.9553,
  0.8253, 0.5403, the cosines, to four digits; it gives that much less too). On a ball's side the normal leans far
  (`wheelrow.*.ball.*.roll`: 0.3115 where the normal's cosine to the turned body's axis is 0.311). The force the
  wheel reports is the whole of it.
- The tire's rows have as many passes as the body's iterations before the positions move, each asking back its
  share of the patch's offset, and one pass after, which does not; the patch's offset grows by the velocity the
  positions move with. The layer had all its passes before the positions moved, the first without the share, and
  one more pass tried as a holding tire for the offset after a slide. `probes/wheel-land` (a body on one wheel
  coming down sideways at 0.3 and at 1 onto a box; a flat tire function): the tire held in the step after its
  first load and pulled the body back past nothing, to -0.0696 and -0.2320 on 2.7.3, the layer to +0.0628 and
  +0.2092 (-0.0951 and -0.3169 with the place of the patch set where the wheel first touched, below): the
  share of the overshoot is 0.838, and the passes' own decay, 0.839 a pass, is that order.
  physcall `wheelrow.over.box.*`: the light box under the wheel was moved by the whole step's tire before; on
  2.7.3 nine tenths of its speed moves it in the step.
- A tire's patch has its place from the wheel's first step on the ground, the step without a load and so without a
  tire; the layer gave it its place in the step after. With it the body come down sideways is pulled back to
  -0.06961 and -0.23202 (2.7.3: -0.06959, -0.23197), and a wheel run onto a ball's side at 15 (physcall
  `wheelrow.*.ball.*.roll`) has its tire let go in its first step with a load, as there.
- The patch's offset lies in the ground's plane and is not also taken off along the wheel's axis: where the ground
  leans against the wheel (a ball's side, a body tilted on soft springs) the layer shrank the offset and held a
  tire that slides on 2.7.3 (physcall `hover.rest.push.hard.speed` 0.226 to 0.047 apart, `hover.land.heavy.wheel2`
  3.09 to 1.00; 671 differing cases to 668 against the Linux library).
- The step after a wheel's ray last met something, the ray meeting nothing, 2.7.3 makes the wheel's rows once more
  from that contact as it was: the point and the normal where they were on the wheel's body (moved and turned with
  it), the spring's error, the tire's load, values and rim speed; `getContact` reports nothing. A wheel run off a
  ball's side at 15 (`probes/wheel-ball` in the physcall case `wheelrow`): the body rose by 0.3056 more in that step
  on 2.7.3 and not at all on the layer; a wheel come down onto a box and run off its edge at once, a spring pushed in
  by 0.2: 0.1316 more on 2.7.3, 0.1313 with the rule (the same error, a pass more). Kept for that step, the tire's
  rim speed: a board driven off a car's roof is not pushed on by its motor in it (`ride.equal`, `.dominated` 0.08 and
  0.07 apart to 0.009; with the rim taken from the ground they parted by 0.84). physcall against the Linux library:
  668 of 2,388 cases differ before, 628 after; `steep.slope30.come`, `tire.big.motor.strong` and the wheels run over a
  ball equal now. `hover.land.heavy` (a heavy hover body rolling over onto its side) parts more after its hull
  strikes the ground in the 21st step (0.25 to 0.49 a second in its turn), where the bodies' poses are still equal to
  four digits: the strike is PhysX 3.4's contact.
- In that step the other body takes its side of the contact where it was on that body, moved and turned with it, as
  the wheel's body takes its own (the pair's contact is kept in each actor's frame): a wheel run off a free ball
  pushes the ball at the point of the ball it last stood on. `wheelrow` 70 differing cases to 54, `ride.equal.light`
  0.34 to 0.22; 628 differing cases to 612 against the Linux library.
- The patch's place is a point of what the wheel stands on, moved and turned with it, and its offset is where the
  ray meets now less that point, in the ground's plane; the layer added up the patch's velocity in the ground's
  plane instead. On a ball's side the ray's point leaps a quarter of a unit in a step while the material under the
  wheel moves little, and 2.7.3 lets the tire go (`wheelrow.*.ball.*.roll.mid` against a free ball, 30 cases, equal
  now). A contact made once more keeps the offset and whether the tire let go in the step before. physcall against
  the Linux library: 612 of 2,388 cases differ before, 565 after: `pair.heavy.hover` 1.25 to 0.32 (0.34 before the
  rows took their owner), the hover body landing sideways (`hover.land.side`, `.side.slow`), pushed at rest
  (`hover.rest.push`, `.push.hard`) and the tires dropped sideways and on slopes (`tire.drop.sideways`,
  `tire.slope.drop.weak`) equal.
- With the tires' pass after the positions move, a body on four driven soft tires and its belly crept forward
  (physcall `skid.belly.soft.rough`: 1.88 a second at the 40th step, 2.7.3 0.005): the tires' last pass drove it
  and nothing held it, PhysX 3.4 having solved the belly's contact in its step. Every row of 2.7.3's solver has its
  pass after the positions move, the contacts' friction too: the hull's rubbing rows now have theirs after the
  tires' (0.70; the held force of the clamped cases 28.8 to 10.8 apart, 29.4 to 14.8). The belly case is not equal:
  its wheel's report and the belly's held force are 456 and 468 times what is allowed where the record allows 427
  (`physics-recorded.txt`, B8), and a car's skid without belly on few iterations (`skid.clamped.rough.few.pair`)
  parts by 1.56 where it was equal.
- The passes after the positions move (the spring's, the stop's, the tire's, the hull's rubbing) push along the rows
  as they stood before the step: their directions and the bodies' responses are those the passes before used, not
  turned with the bodies in the step. A light box pushed by a tire aside of its middle spins about z at -0.7522 after
  the step where 2.7.3 gives -0.7516 (it was -0.7301 with the response of the box as it stands after the step).
  physcall against the Windows library: 562 differing cases to 532; `wheelrow` 30 to 8, `hover.land.gently.wheel0`
  102 times what is allowed to equal. Two cases part a little more than before it and less than on `b9a65ccf`:
  `hover.land.side.slow.turn` (0.1 to 5.7 times, 15.6 on `b9a65ccf`), `pair.heavy.car` (62 to 68 times, 78).
- Where the courses first part from the reference, the same frame and size on `b9a65ccf` and on the laws:
  - The Hellbender and the Stealthbender, made 220 units up, land at frame 103 at -445 units a second: the reference
    ends the frame 9.4 units lower at +61, the layer at +128 to +135. The wheels' rays are 1.74 to 1.96 long there
    (radius 0.76: no stop); the springs alone change the speed by about 2.4 m/s a frame (`probes/wheel-drop`, equal on
    both libraries on a plane and a flat height field, a box hull struck too), the frame changes it by 10: the hull
    strikes the terrain, and 2.7.3 lets it in deeper (B4, the contacts' part).
  - The Manta and the Nightshade made over a factory lose their wheels' contact in frame 57; in that frame 2.7.3
    pushes the body up by 31 and 8 units a second more than the layer (gravity alone on the layer's Nightshade).
  - The Fury on the plain: the game's own impulses on it (the jostle, `I` lines) differ from the first one recorded
    (frame 86): the random stream, not the physics.
- A body on four soft tires resting on its belly without a motor (`probes/wheel-belly`, physcall's skid made step by
  step): 2.7.3 does not move; on the layer the velocity after each step is 0.00042 a second backwards of what the
  positions moved with, the same with every pass of the layer's after the step switched off: PhysX 3.4's own step.
- A contact made once more keeps the suspension it had: its travel and its spring, not what they were set to since.
  `probes/wheel-lift` (a hover body settled on three wheels, their travel cut so that the rays no longer reach the
  ground): in the step of the cut 2.7.3 holds the body as before (speed 0.00001) and reports no contact, and it falls
  from the next step; the layer took the new travel into the spring's error and let it fall at once (−0.378). The
  Manta and the Nightshade lose their wheels' contact this way when the game sets their travel on waking over the
  factory (frame 57 of `manta.txt`, `nightshade.txt`). No physcall case changes.

## A wheel's rows in PhysX 3.4's solver, with the contacts

The wheels' rows were passes of the layer's own before PhysX 3.4's step and one after it, with the hull's contacts
of the step before as rows that held and rubbed but gave nothing; PhysX 3.4 then solved the contacts with the
wheels' impulses fixed. On 2.7.3 they are rows of one solver (`probes/wheel-contact`: a box lying on the ground with
a wheel at its middle, spring 500 and damper 200, the damper's row seeing what the contacts do in the same
iterations): the wheel carries 191.141, 325.785, 567.440 and 1040.744 at 1, 2, 4 and 8 iterations; the layer had
193.2, 327.4, 562.2 and 1030.3, 1340 at 8 without the hull's rows, 961 with the contacts before the wheel in each
pass. With a spring and no damper both were equal at every count, and a stop at the contacts' resting height takes
the whole weight on both, at every count. Now each body's wheels are a constraint of PhysX 3.4's
(`NpWheelRows`, `PxConstraintFlag::eROW_FORCES` in `Thirdparty/PhysX34`): its rows are solved in PhysX 3.4's
position iterations with the contacts, before them, and once more in its velocity iteration, which is the pass after
the positions move that the layer made itself (the rows' directions and arms as before the step). The wheel and the
box give 191.140, 325.784, 567.440 and 1040.744, and the box rests where 2.7.3's does, 0.200141 high and moving at
-0.006714 a second after each step.

What the solver's rows are, read on 2.7.3:
- A stop takes 0.7 of what is left to its resting point in every step, the steps after the one it met too
  (`probes/wheel-stop`: a body on one wheel let down onto its stop comes to rest by 0.3 of the gap a step; the layer
  had 0.3 in the steps after the first, read from `wheel.bottom`, where the body was coming down slower than the
  stop allows and the stop did nothing).
- The springs come after the stops: a body down on its stop rests h^2 x spring x error / mass above the stop's point,
  the last spring push after the stop (5.21e-5 at spring 50, error 0.75, mass 200; twice at twice the spring, the
  error or half the mass; the same with any damper and any number of iterations).
- The stops are solved newest first: the one that met its stop in the latest step first, of two met in one step the
  wheel made last (`probes/wheel-share`, physcall's heavy body on six stops let down from 0.2, 0.5, 0.9 and 1.5 above
  them: 2.7.3 shares the weight 634.5/664.8/902.3/840.7/634.0/665.4, 645.7/827.1/753.0/643.2/772.2/700.6,
  694.8/691.4/712.2/857.0/763.8/622.4 and 678.1/562.2/903.7/957.3/589.0/651.3; the layer now gives each within 0.1,
  where it gave the first for all four). The pass after the positions move takes them in the same order
  (`probes/wheel-perch`, physcall `perch.high.soft`: in the step a rear wheel meets its stop 2.7.3 leaves that wheel
  coming down at 0.74 a second; taken in the order the wheels were made, the layer stopped it).

physcall against the Windows library: 532 of 2,388 cases differed, 467 now. By group, lines that differ before and
after: `skid` 59 to 36, `ledge` 17 to 0, `heavy` 13 to 7, `wheelon` 11 to 9 (every one nearer: `dominating` 11.1 to
0.93), `hover` 10 to 3, `pair` 9 to 7 (`hover.car` 25.2 to 1.79, `heavy.car` 1.57 to 0.22), `perch` 10 to 6, `steep`
4 to 3, `ride` 3 to 2, `sleep` 4 to 3, `wheel` 2 to 1; 70 lines became equal. The belly on soft tires no longer creeps
(`skid.belly.soft.rough` 457 and 468 times what is allowed to 41 and 24), six stops share the heavy body's weight
as on 2.7.3 (`heavy.small.loads` 20,620 times to 2), and `ledge` and `sleep.wheels.bottomed` are equal. Seventeen
lines part more than before: a standing car's tire reports on twisted ground (`rock.upright.*`, 29 to 31 up to 119
to 123 times), the skid's rest on rough ground (`skid.*.rough.rest`, `.pair`: equal to 2 to 4 times; the share of a
pair of front wheels when the skid rubs), `skid.soft.rough.few` (11 to 18), `pair.car.debris` (the blow of the car on
the wreck is equal now, 0.677 apart before, and what follows parts by 1.86), `bump.board.equal` (7 to 12) and
`steep.slope84.high.body` (equal to 2). A wheel's rows are no joint where a body's interactions are counted for sleep
(with them counted a parked body slept 14 steps early).

## A wheel switched off keeps its rows for a step

The Manta and the Nightshade made over a factory lose their wheels' contact in frame 57, where 2.7.3 pushed the
Manta up by 23 units a second and the layer gave it gravity alone. What the game does there is switch the hover
wheels' collision off (`NX_SF_DISABLE_COLLISION`, the flags a trace of the layer's wheels shows from that frame;
their travel stays 2.9), not set their travel. On 2.7.3 (`probes/wheel-disable`: the hover body of `wheel-lift`
settled on three wheels, their collision switched off at one step) the body is held in the step of the switch, as by
a wheel whose ray meets nothing, reports no contact, and falls from the next step (speed 0.00001, then -0.381); the
layer let it fall at once. A wheel switched off now makes its rows once more from what it stood on in the step
before, as a wheel whose ray meets nothing does. The Manta's frames 57 to 70 are the reference's to the hundredth of
a unit (28.48 units up at frame 70 on both, 20.25 before), the Nightshade's 57 to 60 too. No physcall case changes.

## Friction rows as PhysX 2.7's: all of the slip, the second direction first, anchors by the patch's shape

The closing round, contacts part: every physcall case against the Windows 2.7.3 library on `b9a65ccf`, 759 of 2,388
differ.

- A capsule made sunk into a plane, with friction (`probes/depen-point`: depths 0.03 to 0.4, friction 0 and 0.5,
  1 to 16 iterations): without friction the two libraries are equal to five digits; with it, 2.7.3's capsule comes
  out of the first step with its points on the plane held still (its speed along its length is exactly its spin
  times its height over the plane), the layer's slips a little. PhysX 3.4 gives a friction row 0.8 of the response
  that would stop the slip (`DyContactPrep`); with the whole of it the first step is equal at every depth and
  iteration count.
- A box sliding on its face (`probes/rub-mu`: 0.3 to 1.0 friction, 1 to 8 iterations, fresh or after resting,
  every direction, every size, turned): with the whole slip and the row along the normal's cross with the first
  direction solved before the one along it, a box longer along its way than across follows 2.7.3 to four or five
  digits for twelve steps, its sideways drift and turn included (it drifted the other way and turned at a sixth of
  the rate). A box longer across than along needed the other diagonal of corners as its two anchors: brute force
  over the six pairs, then a grid of sizes and turns, gives the rule. The second anchor is the next point at least
  as far from the first as the patch is across (half its squared diagonal, measured on the body, not in the world:
  a turned box keeps its pair); PhysX 3.4's own rule then goes on as before. For a square 2.7.3's choice changes
  with a degree of turn (its rounding); the layer takes it as longer along z, which the unturned squares of
  physcall have.
- Two feet on one body (`probes/rub-feet`): each foot is a box longer across than along, and with the rule both
  feet's drift and turn come within a few ten-thousandths of 2.7.3's.
- On a height field each point is a patch of its own (the layer's earlier law), and 2.7.3 rubs otherwise there
  again (a box sliding at 30 degrees to the rows is slowed four times as much along one axis as along the other,
  where PhysX 3.4's two rows each go to their limit). The whole slip and the order made the terrain cases worse
  (`rubtip.terrain.hull.tipped.rough` 101 to 120, past its recorded bound), so the field's rows stay PhysX 3.4's.

physcall against 2.7.3 with the law: 732 of 2,388 differ (759); 43 cases became equal, 164 came nearer, 85 went
further. Equal now: `rubpoint` whole (its recorded line struck), `rublaw` 28 differing to 9 (worst 85 to 29), `rub`
26 to 14 (87 to 12), `strike` 7 to 5 (73 to 8), `report` worst 146 to 73, the depen boxes of 0.06 and 0.1 (13 to
0 or 3), the capsules of 0.2 and 0.4 (28 and 102 to 13 or 20). Further: the capsules of 0.06 (just over the allowance
where they were just within it: their first step is now equal, their second as far off as before), `kick` (a light box landing on its edge at a
wall comes to rest 0.003 further from it, and the kick follows; the light boxes 58 to 147, the worst 433 to 382:
the landing's first step differs with friction only, frictionless it is equal; not found), the jointed and terrain ragdoll calls
(a few times the allowance either way), `skid.belly.soft.rough` (418 to 425).

## Contacts made anew every step

PhysX 3.4 keeps a pair's contacts from one step to the next while the two shapes have moved little relative to each
other, and hands the solver the kept points moved along, at the depths they had. PhysX 2.7 makes them anew:
`probes/slide-points` (a box sliding and turning on a plane, every point its report gives, in the box's frame) has
2.7.3's corners at the box's corners and its depths step by step; the layer's were 0.004 off the corners in the
first step and their depths those of the step before. With the cache off (`PxSceneFlag::eDISABLE_CONTACT_CACHE`,
`NxCompatScene.cpp`) every point and depth equals the library's.

physcall against 2.7.3: 731 of 2,388 differ (732). Nearer: `stack.set.ten` equal, `stack.jointed.ten` 77 to 21 times
the allowance, `stack.terrain.jointed` 221 to 144, `report.stack.first` 73 to 10, the hard kicks of the disc 382
to 354. Further: `report.wall` (a cube sliding into a turned wall leaves it at step 37 where 2.7.3 stays, 0 to 100),
`tow.wall.inside` (the board pressed along a box by the cable stops swaying and sleeps on 2.7.3 at step 215, the
layer's sways on: 8 to 24), `kick.disc.e0.hard` (258 to 323), `ragdoll.pushed.mesh` (the ragdoll at rest on a
mesh falls asleep at step 195, 2.7.3's goes on stirring by a ten-thousandth and never sleeps; with the cache's
rounding the layer's stirred too).

## A shape sunk into a height field: held while any of it reaches the surface

The ragdoll's feet (boxes of 0.05 mass) start 0.14 into the terrain in the game's pose. On 2.7.3 they are pushed out
at once and stand on the ground; on the layer they fell through it (physcall `ragdoll.fall`: the left ankle 0.127 high
after five steps on 2.7.3, -0.058 on the layer). The pair's contacts, step by step (a probe with the ragdoll and a
contact report on the foot): 2.7.3 reports the foot's four lower corners at 0.141 deep; PhysX 3.4's height field
contacts report nothing, its generator taking the field as triangles seen from above and a shape whose middle is
under them as behind them.

`probes/depen-point` with a field under a box, a capsule and a ball made sunk by 0.03 to 0.4: 2.7.3 pushes each out
while its top is at or above the surface (the box of 0.2 height at a depth of 0.2, not at 0.205; the ball the same),
the middle under the surface or not; one wholly under it is left there (and physcall `reach`: a box or ball driven
through in one step passes on). PhysX 3.4's older height field contacts (`PxRegisterLegacyHeightFields`, of the line
of PhysX 2's) hold such a shape; taken for every pair they changed the cars on terrain (`physics-closing.md`, D1). So
they are taken for one pair in one step only where the unified contacts found nothing, the shape's middle is under
the surface and its top at or above it (`PxcContact`, `Gu::sunkReachingHeightfieldSurface`): a car's hull on the
ground never meets that.

physcall against 2.7.3: 730 of 2,388 differ (731). `depen.ball.0.2.field` equal, `depen.box.0.2.field` 763 to 127
times the allowance, the capsules pushed out with the library's speed (the spin then mirrored: the next law); the
ragdoll on terrain stands on its feet (`ragdoll.fall.LeftAnkle` 93 to 51, `.RightAnkle` 111 to 40, `ragdoll.pushed`
ankles 125 and 98 to 50 and 34; the ragdoll calls as a whole 11 nearer, 10 further, the falls after the first steps
being the joints').

The capsules pushed out of the field then spun the other way round (+4.41 where 2.7.3 has -4.41), and a capsule
half sunk into the field already did with the unified contacts (`depen.capsule.back.0.1.field`, 1,469 times the
allowance): on a field 2.7.3 solves a capsule's points as on a plane, from the end its axis points to, on the
ground. With the plane's order and points for the field too: `depen.capsule.*.0.2.field` 4,408 to 83,
`depen.capsule.back.0.1.field` 1,469 to 11.

## The contacts part: what was measured and not made

- `ride.over`, `wheelon.dominating` (`probes/squeeze`, and `ride.over` printed every step with every column): the
  case prints the car's speed along z alone, and that is 2.5 on 2.7.3 and 20.7 on the layer; the whole speed is
  32 on both (2.7.3 32.2 along x, 2.5 along z; the layer 25.6, 20.7 and 6.3 up), the deck having gone through the
  car in both. Where they part is step 9, before the deck touches the car: the rider's wheels reach their stops on
  the car's roof and the stops push the car (2.7.3 0.34 along x, 0.13 up and a spin of 0.24, 0.02, 0.20; the
  layer 0.19 along x and no spin), the wheels' part. `wheelon.dominating` parts the same way: the layer's rider
  stands on its wheel's stop on the ground under the slab, 2.7.3's goes through to the ground and its deck throws
  the slab off at 11.3.
- A body pressed between the ground and something it cannot move (`probes/squeeze`: a ball or box on the ground,
  a kinematic or dominating ball or box driven into it from above): on 2.7.3 the contact with a static actor is
  solved after every other (the body stays on the ground, the pusher passes into it), and of two contacts with
  movers the one with the actor made later; PhysX 3.4 solves contacts with movers first and then those with static
  and kinematic actors alike, in the order the pairs were found, so a kinematic pusher wins there. Equal for a
  dominating free body. Not made: kinematic bodies pressing a body into static ground are rare in the game.
- The capsule pushed out of the ground, in its second step (`depen.capsule.*`, 4 to 29 times the allowance): 2.7.3
  rubs while the capsule leaves the ground, its normal impulse over the step none, as far as a fixed limit
  (with friction 1 or more the points held still, with 0.5 a share); PhysX 3.4's velocity pass takes the friction
  back with the normal impulse. Not found which impulse 2.7.3 limits it by.
- A box past its own height in a plane (`depen.box.0.2`, `0.4`): 2.7.3 reports six points (the four below and the
  two upper corners of the side at -x, in the order x, y, z), PhysX 3.4 eight; from a depth of 0.2 2.7.3's box
  turns the other way round about its length, and from 0.24 it leaves faster (2.72 against 2.37 at 0.25). Not
  found.
- A box on a triangle mesh (`contacts.box.mesh`): 2.7.3 makes, for each triangle under it, the box's corners over
  that triangle (six for a box over two); PhysX 3.4 two. Not made: a generator of the layer's own.
- A box landing on an edge while it turns (`probes/land-rub`, the landing of `kick`): equal without friction and
  without the turn; with both the first step of the landing parts (the speed down 0.753 against 0.728), whatever
  the friction (the points stick).
- Bodies of the game meeting (`pair.*`): the blow between two vehicles on wheels already parts in its first step
  (`pair.car.car`: the first car keeps 0.99 a second on 2.7.3, 1.30 on the layer). `probes/pair-nowheels`, the same
  bodies with their wheels taken off: the Manta into the parked car and the two cars head on are equal to four
  digits through the blow and after; with the wheels on, the Manta keeps 15.02 on 2.7.3 and 15.30 on the layer in
  the step after the blow. The part beyond PhysX 3.4's contacts there is the wheels' and the hull's rows.

## A height field touches only where it overlaps

physcall `reach.terrain.box.out2` (9,524 times the allowance, recorded under B4): a light box 0.002 above the field,
driven into it in one step, goes through on 2.7.3; the layer caught it in that step. PhysX 3.4's height field contacts
are made up to the contact offset (0.001 a shape here), so the box had a contact 0.002 away; 2.7.3's field makes none
until the shapes overlap. On a plane the two agree (`reach.plane.*`). The layer leaves out the contacts of a pair with a
field that are further apart than a ten-thousandth (`NpFieldOverlapOnly`, `NxCompatScene.cpp`). physcall against 2.7.3:
`reach.terrain.box.out2` equal, 729 cases differ; nothing else moves but the ragdoll's single calls, by their chance
(the sum of their sizes 3,444 times the allowance before, 3,524 after; on the page's build 2,965 and 2,952).
`reach.terrain.box.out0` (the box exactly on the field) stays apart: 2.7.3 lets it in in the first step and pushes it
out in the second, wholly under the surface; not found.

Tried and not kept here (physcall against 2.7.3 on the page's build, each against the laws above): PhysX 3.4's older
field contacts for every pair (the stacks on terrain equal, `contacts.ball.field` equal, but a capsule on the field
480 times the allowance where it was 11, a ball driven under the surface held, the ragdoll's calls further: 2,965 to
3,171); friction in every position pass, or in the last three (45 and 47 more cases differ); the friction's bias
kept in the velocity pass (two more differ, 27 further, 19 nearer); a box on a plane cut to 2.7.3's six points
(19 nearer, 5 further).

## A box made after a capsule: its contacts in the box's order

physcall's ragdoll with its bodies colliding parts from the library in its first step, where the joints alone
agree (found in the joints part): the cloth box `b_reaper_cloth_front_01` is made 0.137 deep in the left thigh's
capsule. `probes/rag-pair` (the two bodies alone, no gravity, no joint): both libraries make the same two points,
normal and depths; 2.7.3 gives them in the order they stand on the box (by x), the deeper first, PhysX 3.4 the other
way round, and 2.7.3 pushes the box out at 0.196 a second along the normal where the layer did 0.094. Moved along
the normal from 0.137 to 0.077 deep the ratio stays 2.07 (both push nothing from 0.05, the two skins); with the
thigh kinematic, or another restitution, the same. With the points in the box's order, x, then z, then y, as on a
plane (`NpOrderContacts`): 0.2233 against 2.7.3's 0.2231. In every pair of primitive shapes so ordered, 23 more
single calls differ; in every pair at all, 58: the order is the box's only against a capsule made before it.
physcall against 2.7.3: 729 differ, as before; nothing moves but the ragdoll's cases (the sum of their sizes 3,524
times the allowance before, 3,128 after; the largest 500 on both).

## Contacts under a wheel: the ground's alone are equal

Two gaps of the wheels part looked like the ground's contact (both found there on the main line):
- `wheelon.equal.light`: the light slab under the wheel is pressed into the plane to 0.1374 on 2.7.3 and 0.1484 on
  the layer in step 5. `probes/load-plane`: the same slab on the plane pushed down by a force at its middle or 1.5
  off it, or with a box dropped on it, is equal to five digits on both libraries every step. What presses the slab
  in harder on 2.7.3 is the wheel's row, not the plane's contacts.
- `hover.land.heavy`, the hull's strike: `probes/hover-strike` takes 2.7.3's state the step before (the case run
  with its wheels on the Linux library) and makes the hull alone in it on both: the strike, its two points, their
  depths and the speed and spin after are equal to four digits for three steps. With the wheels on, from the same
  state, the libraries part in the strike's first step (speed up 0.237 and 0.248) and in the next by 0.26 along x.
  The part beyond the contacts is the wheels' rows solved with them.

## The contacts part's certificate, and what it moved away

`certify-physics.py -keep` on the records of both builds (`b9a65ccf` and the contacts laws, each from its own tree):
- calls: 250 cases of motion and 4 of reports differ outside the recorded exceptions on both (all in `bump`, `ride`,
  `tow`, `linlimit`, `ragdoll`, `lock`, `pair`, `wheelon`, `wheelrow`); within them 505 before, 475 after.
- courses: `drive-leviathan` fails on both (64.0, 59.1). Past 2 % or a bound now: `drive-raptor` 46.2 (2.1 %),
  `torlan-cicada` 110.8 (2.0 %), `torlan-stealthbender` 84.0 (64.2 before; its first landing on Torlan's terrain,
  frame 103, is 2.95 units from the reference where it was 9.12, what follows parts further), `leviathan-viper`
  27.9 (26.1), the Cicada's factory script 1277 (723). On vCTF-Sandstorm the Hellbender's landing in frame 103 is
  as before, 9.8 units from the reference.
- ragdoll: the hips 24.4 before, 29.9 after (the reference from itself 16.4); any body 72.9, past D1's 66.3, before,
  41.6 after.
- world: `stranded.K4` 95.7, past E2's 86 (85.9 before; `stranded.K3` 74.1 to 47.2); `deaths.G0` 198.7 to 241.0,
  `deaths.G1` and `G3` within the tolerance now; `debris.T` 205.2 to 199.5.

What the single calls moved away, by law: the friction rows took `kick.*` further in 8 of 12 cases (the light box
kicked into its wall 58 to 147 times the allowance; the worst, 433, to 323), 15 `depen.capsule.*.0.06.*` from equal
to once the allowance, `rublaw.short` and `rublaw.hull.base.onplane` 4 to 12, nine `skid.*` by 1 to 11; contacts made
anew took `tow.wall.inside` 8 to 24 (the board no longer sleeps by step 240; 2.7.3's at 215) and the end of
`report.wall`'s touch a step early (the cached contact had held it; the box meets the wall 0.0021 deep where 2.7.3's
is 0.0114, from the slide before). `stranded.K4` and the kicks are one family (B2).

## The friction rows taken out again

The friction rows of "Friction rows as PhysX 2.7's" brought 48 single calls to equal and 145 nearer, but took 44
further (18 from equal), among them `kick.*` (8 of 12: the light box kicked into its wall 58 to 147 times the
allowance), 15 `depen.capsule.*.0.06.*` (equal to once), `rublaw.hull.base.onplane` 4 to 12, nine `skid.*`, and in
the game `stranded.K4` 85.9 to 95.7 units, past E2 (the same life ring with the rows out of the build again: 86.2).
Each of the three parts alone, against none of them (the other laws in): the second direction first 35 further and
71 nearer, all of the slip 82 and 77, the anchors 8 and 16. None moves nothing away; all three are out, as on main.

What a struck body does on 2.7.3 (`probes/kick-strike`, the kick's box made touching the wall in the air and given
the kick's speed): with one corner striking, both libraries are equal to four digits without friction, without
restitution, and with friction up to 0.5 at a restitution of 0.3; from 0.6 they part, 2.7.3's normal impulse being
the frictionless one up to 0.7 (its speed into the wall after 2.7484 at every friction from 0 to 0.7), the layer's
smaller (2.7619 at 0.7). Friction solved only in the velocity pass, after the normal, makes that corner equal to
three digits at 0.7, not at 1.0, and the face's four corners and the single calls much further (777 differ): not
2.7.3's order. The face's four points are the same, in the same order, on both.

## Contacts made anew every step taken out again

Without the friction rows, PhysX 3.4's contact cache off ("Contacts made anew every step") still takes 14 single
calls further from 2.7.3 than main: `tow.wall.inside` 8 to 24 (the board pressed into its wall no longer falls
asleep by step 240, where 2.7.3's does at 215; its sideways wobble is a little ahead in phase and does not pass
through rest), the discs of `kick.*` (`kick.disc.e0.hard` 433 to 500), `rublaw.terrain.hull.short` 0 to 2, five
`skid.*` by one. In the game it brings the Cicada's factory script apart from the reference at frame 58 (6.6 units)
where main stays within 5 until frame 139 (the same build with the cache on again: frame 139, 715 at most where it
was 1277). With the cache on and without the friction rows, nothing is further from 2.7.3 than on main (two cases
equal, 49 nearer, the ragdoll's single calls by their chance). It is out again; `report.wall` is as on main (its
touch ends before 2.7.3's there too: the box meets the wall 0.0204 deep where 2.7.3's is 0.0114, from the slide).

## A box made after a capsule: the order taken out again

With the friction rows and the uncached contacts out, the box's order against a capsule made before it ("A box made
after a capsule") still makes `probes/rag-pair` equal to 2.7.3, but takes physcall's ragdoll further: the sum of its
88 cases 3,023 times the allowance without it, 3,273 with it (main 3,141), the largest 121 and 500
(`ragdoll.fall.mesh`: the ragdoll on the mesh falls asleep at step 230, where none of the library's three runs
sleeps by step 330). Nothing else moves. It is out until the ragdoll's own laws are in and it can be judged again.

## A height field holds a shape under it that touched it at the start of the step

`probes/reach-gap` (physcall reach at any gap, a light box pressed down hard for one step): from 0.0001 to 0.002
above the field the box falls through on 2.7.3 for good, from 0.0001 to 0.001 inside it is held, as on the layer;
from exactly on the surface 2.7.3 lets it in (0.2495 under after the first step, wholly under the surface) and
pushes it out again in the next steps. The two end the first step 0.0002 apart: what 2.7.3 tells them by is whether
the box touched the field at the start of the step. The layer now (`PxcContact.cpp`) keeps in each field pair's
cache whether it had a contact within a ten-thousandth, and takes PhysX 3.4's older field contacts for a shape whose
middle is under the surface, however deep, when it had; a field's contact that does not overlap, exactly on the
surface too, no longer holds (`NpFieldOverlapOnly`). physcall against 2.7.3: `reach.terrain.box.out0` 98 to 5,
`stack.terrain.pressed` 103 to 5, `.off` 103 to 3, the heights equal for three steps; nothing else moves (757
differ). What is left is the speed 2.7.3 leaves the box (1.512 a second, the layer 0.554): B4's push-out law, and
B4's `reach.*` bound is 5. Tried and not kept: older field contacts for any shape under the surface, without the
touch (`out2` 0 to 9,894: caught where 2.7.3 lets it through); the threshold alone (the box falls through).

Sleep (`probes/sleep-law`, `probes/tow-sleep`), measured on both libraries: a body drifting at any speed never
sleeps; one slowed by damping, a pendulum at any length and swing, two pendulums joined into one island, with the
energy test and without, fall asleep at the same step on both. The tow board's energy stays under 0.0025 from step
150 on both and it sleeps at 215 on 2.7.3, 217 on the layer: what differs is the board's motion, not the law.

## A struck corner with friction and restitution, on PhysX 3.4's rows

`probes/kick-strike` with one corner striking the wall, now that the friction rows are PhysX 3.4's again: equal to
four digits on both libraries at every solver iteration count from 1 to 16, without restitution at any friction,
and with a restitution of 0.3 up to a friction of 0.5. From 0.6, with restitution, the layer's second friction row
takes more (at 0.7 the speed along it 0.6475 against 2.7.3's 0.6650, the normal impulse still equal); at 1.0 the
normal impulse parts too (the speed into the wall 2.7482 against 2.7398). Not found: friction in every position
pass, friction kept out of the velocity pass, a friction bound of the normal impulse without its bounce (all three
tried, none equal).

## A large shape on a fine height field: the older contacts when PhysX 3.4's are cut off

`probes/hull-slope` (a box or a hull of eight corners, the Hellbender's size and mass, let fall at 9 a second onto
a field of one-unit cells): on 2.7.3 a flat strike touches at the shape's four lower corners. PhysX 3.4 clips the
face against every triangle, fills its buffer of 64 points with one side's and loses the rest, the far corners among
them; the shape takes the blow on one edge and spins (6.2 a second about its length where 2.7.3's lands flat). When
a box's or a hull's field contacts fill the buffer, the layer now takes PhysX 3.4's older ones, which are its
corners: the box on the flat field equal to four digits; the hull equal but for the sign of a small spin (0.46 a
second, the corners' order). physcall unchanged (no case fills the buffer). On a slope (0.2 and 0.5 a unit) the
strike still parts: one corner meets the field first there, 2.7.3 lets the hull drop on (-6.87 a second down after
the first touch) where the layer stops it (-1.53). Older contacts for every box and hull on a field: the stacks on
terrain equal, but four cases further (`depen.box.0.2.field` 127 to 258; the touch rule's out0 and pressed back), not
kept.

## B4 on a height field: the speed a pushed-out box is left, measured

physcall's speed up after the first step, 2.7.3 against the layer: a box made 0.06 deep in the field 0.121 against
0 (on a box for ground 0.119 on both), 0.1 deep 0.604 against 0, 0.2 deep 1.813 against 1.837 (on a box 1.778 on
both); the box let in from exactly on the field (`reach.terrain.box.out0`) 1.512 against 0.554. The contacts are the
same four corners at the same depths on both (`contacts.box.field.*`). Not the field's points each a patch: one
patch for them, as for a box, leaves the shallow cases as they were and takes 24 others further (the stacks and
slides on terrain). Not found yet.

## The trees and the game's random numbers

On WAR-Torlan the Fury's hover jostle (three draws of `appFrand`, `AUTAirVehicle::TickSpecial`) was another on the
reference build than on ours from its first frame (frame 86: -121.2, -69.9, -142.9 there, +184.7, -76.6, +1.6
here). Both are Microsoft's `rand()`: ours had drawn 1,020 numbers from the seed by then; the reference's state
lies 2,056,178,518 draws from seed 0, and its next jostle 12 draws on (ours 11). On Windows the trees' SpeedTree
runtime calls the same `rand` and `srand` as the game, one stream for each thread: it seeds it again for every tree
it grows (`srand(m_nFlareSeed)`, `TreeEngine.cpp`) and draws from it. The port had given SpeedTree a generator of its
own (`msvcrand.c`); it now draws from the game's stream (`UT3SpeedTreeRand` in `UnUnix.cpp`). The Fury's jostles are
then the reference's, and the course stays within a unit of it until 10.2 s (it parted at the first frame). The
deaths and debris scenes of VCTF-Sandstorm do not change.

## The rows' pass after the step, taken out again

With each island solved by itself, the commits were measured one by one against b9a65ccf. The layer's rows' pass
after the step made with each row as it was before the bodies moved (2.7.3's, `upright.wide.inertia` equal) moved two
numbers away: `tow.wall.inside` from 8 to 29 times what is allowed, and the Manta onto the platforms from 321.5 to
326.8 units, past its bound (322.8). The board's comes from a row the layer solves before the step instead of with
the step's contacts: its soft cable limit against the box it is pulled into (the Manta's stay-upright limit is such
a row too; how it moves the Manta is not traced).
At the board's impact (step 81) 2.7.3's cable changes the outcome by -0.009 in speed and 0.022 in spin, the layer's by
-0.002 and 0.005 (without the cable the impact is equal to the last digit); the board's sideways swing is then 17 %
smaller from the start, and where its summed energy crosses the sleep threshold moves with any change of 1e-3 in its
spin. The pass is out; `upright.wide.inertia` is recorded again (B12).

## Cloth: the cooked order and the collisions

The grids 2.7.3's cloth law did not reproduce (3 by 2, 3 by 3) are reproduced once the edges are taken in the order
the cooked mesh lists them (`probes/clothcook.cpp` dumps the stream: vertices, triangles, the vertices' new numbers,
then each edge with its opposite vertices and rest lengths): all eight grids of 2 by 2 to 3 by 3, both ways cut, to
2e-7 over 12 steps, the retail game's DLLs under wine cooking the same stream and stepping the same. The order is
the cooker's: the input's triangle order does not change it, the way the cells are cut does; it is not derived yet.
On a plane, a box and a sphere (`probes/clothhit.cpp`) a particle rests half the thickness and 0.0001 off the shape
(the layer: the whole thickness), and the speed along the shape of a particle that touched it in the step before is
multiplied by one less the friction (the layer's slows less, by the friction times the push that holds it).

## The certificate after the island laws, the trees' stream and the pass taken out

Against the cached reference records, b9a65ccf and this branch (each island by itself, the joints' and bodies'
order by when they were made, the trees on the game's stream, the rows' pass after the step out): calls 251 motion
cases, 4 reports, 215 five times off, on 2,388 cases; now 242, 1, 202 on 2,427, none newly differing
(`tow.wall.inside` 8 again, `upright.wide.inertia` 1 again). Courses: the Fury on WAR-Torlan 1,327.8 to 1,291.1, the
Manta there 19.0 to 13.8, the Viper 1.4 to 0.0, the Cicada 1,653.6 to 1,640.7, the Raptor 1,092.2 to 1,104.3; the
Scorpion's brake on Sandstorm 50.4 to 51.3 (its bound 50.7, no joint in it); the older Manta onto the platforms 321.5
(322.7), the Darkwalker 151.7 (143.2). Ragdoll: hips 31.9, any body 104.4 (24.4 and 72.9; the layer from itself 14.4
and 63.6). World: the gibs 99.1, 120.5, 128.2 and 1,029.9 (198.7, 148.4, 150.6, 365.4), the deaths' hips 50.8 and
any body 113.2 (47.7, 112.4), the Goliath's turret 229.1 (205.2), Carbonfire's props 802.6 and 693.6 (787.3, 702.4).
With each island by itself alone on b9a65ccf the gib reached 851.1 and the prop 824.5: those numbers were what other
islands did to them. The ragdoll and the gibs part from the reference before the joints' laws act (the ragdoll at
its feet on the height field in its first frame, the gibs at their spawn); the floating ragdoll without its contacts
is 2.7.3's to 1e-4 over 120 steps with the laws (0.18 off without).

## Soft limits solved with the step's contacts

The layer had solved a joint's soft limits (the tow cable's linear limit, the stay-upright cone, soft twists and
swings) before PhysX 3.4's step, all their passes at once, and 2.7.3 solves them in each pass with the contacts. They
are PhysX's rows now, made by the D6 joint as the library's (the same measure as the hard limits, a soft linear limit
from 0.01 short), solved as the library's soft row: `Px1DConstraintFlag::eRELAXED`, each pass `delta = (1 - q) / K *
(target - v)`, `q = 1 / (1 + h K s)`, `s = h k + c`, the target `-0.7 x error x k / s`, the impulse never pulling
(`minImpulse` 0), and no part in PhysX's velocity passes (`DY_SC_FLAG_RELAXED`: `conclude1D` sets its multiplier and
constant to 0 there, as 2.7.3 makes no such pass). The pass after the step stays the layer's (`PostStep`).
- The tow cable's board striking the box it is pulled into: 2.7.3 leaves 0.1014 of its speed, 0.4110 and 0.2186 of
  its spin; the layer left 0.1088, 0.428 and 0.196, now 0.1034, 0.4165 and 0.2157. Its sideways swing along the box
  later: 0.0631 on 2.7.3, 0.0524 before, 0.0605 now. `tow.wall` and `tow.wall.dyn` are equal, `tow.wall.dyn.inside`
  7 to 1 times what is allowed. `tow.wall.inside` is 29 again: the board falls asleep at step 169 where 2.7.3's does at
  215, the energy summed over its last steps under the threshold a few steps earlier with the remaining spin.
- A body spinning on an off-centre soft limit (`probes/limit-linear-arm.cpp`): after the first step 2.7.3's speed is
  0.1408, the layer's was 0.2874 and is 0.1420; slower spin 0.2581, 0.2676 and 0.2594.
- `rock.upright.at` 2 to 5, `.past.tire` 36 to 38, `.twisted.tire` 130 to 132, `.askew.tire` 77 to 76: the stay-upright
  cone is solved with PhysX's contacts now, a vehicle's wheel rows are still the layer's own, made outside the solver.

What PhysX 3.4 does with rows, for any row put into its solver: each constraint's rows are sorted by their solve hint
(`eEQUALITY` 1024 before `eINEQUALITY` 1025 and after; the joint gives its angular locks 1024, its limits 1025 and its
linear rows 1026) and solved in that order in every pass; an island's constraints are solved partition by partition,
joints first (each in the partition after the last its bodies used, in 2.7's order) then contacts (each in the first
partition both bodies leave free); a pass is all partitions, the position passes take the error terms (`constant`),
then the velocity passes `unbiasedConstant`; a row's applied impulse accumulates over the step and is clamped to
`[minImpulse, maxImpulse]` as a whole (`appliedForce`); the setup folds the row's starting speed into its constant
(`velBias`), so the solver's speeds are the bodies' with the step's gravity and forces already in. Four constraints of
one kind in one partition are solved four wide, the same arithmetic lane by lane.

## Islands, one stream, one arithmetic: the judging ground

Three things made a body's motion depend on what it never touched, and a native build differ from the page.

- Islands. On the 2.7.3 library a chain of jointed boxes tumbling onto the ground moves to the last bit the same alone,
  with a box falling far away and with a stack resting far away (`probes/islands.cpp`); over the layer the stack moved
  the chain, and in the game a Scorpion made 20,000 units above the map, falling alone, moved the player's ragdoll by
  16 units. PhysX 3.4 solves islands together in batches of up to 128 bodies: it balanced the partitions over the
  batch, moving an island's constraints between partitions for what its other islands held, and took an island's
  bodies in the order its island manager gathered them, which follows what the scene did before; and it solved four
  rows of a partition at once wherever four of one kind stood together, from whichever islands, a row solved four-wide
  rounding otherwise than one solved alone. The partitions are no longer balanced, an island's bodies are taken in the
  order they were made (counted as made, `creationSerial`) and a four-wide block holds one island's rows: the chain is
  the same to the last bit in all four, every step, and the ragdoll the same with and without the Scorpion. The
  batches stay: one island to a batch also makes them independent, but cost 10 to 14 % of the physics step in the
  deaths and debris scenes and a fifth to a third with 32 islands (a many-island case run natively and in node);
  unbalanced batches cost 1 to 2 % natively and 4 % in node; one island to a block costs 8 % natively and 10 % in node
  with the 32 islands (no four-wide blocks at all: 20 %), and 1 % at most, within the noise, in the deaths, debris
  and Fury scenes.
- The game's random numbers. On Windows the trees' SpeedTree runtime draws from and seeds the C library's stream,
  which is the game's (`appRand`); the port had given it its own (above, "The trees and the game's random numbers").
- Arithmetic. glibc's float functions (`tanf`, `atan2f` ...) and the page's differ in their last bit for some
  arguments, and x86's `_mm_rcp_ps` and `_mm_rsqrt_ps` are 12-bit estimates where WebAssembly divides: about 190
  physcall cases printed differently natively and on the page, 58 of them beyond physcall's tolerance on b9a65ccf
  (the joints' swing measure, the cloth solver, a tire's slip angle, physcall's own scenes). PhysX's float functions
  compute in double and round once, the reciprocals divide exactly, the tire's slip angle goes through `PxAtan2`, and
  physcall builds its scenes' angles in double: all 2,390 cases print the same natively and on the page. The exact
  divides cost the native cloth solver about 13 % (the cloth cases 23.4 against 26.4 ms); the page divided already.

## The certificate on the merged tree

Against the cached reference records, b9a65ccf and this branch with the soft limits in the solver and the judging
ground merged (each island batched as if alone, the trees on the game's stream, one arithmetic): calls 251 motion
cases, 4 reports, 215 five times off, on 2,388 cases; now 241, 1, 204 on 2,427, none newly differing, and the page's
physcall prints the native build's every line. Courses: the older Manta onto the platforms 245.4 (322.7), the Cicada
697.7 (723.1), the Darkwalker 151.7 (143.2), the Nightshade 537.2 (512.0; its bound 512.5), the Scorpion's brake on
Sandstorm 51.25 (50.43; its bound 50.7). Ragdoll: hips 25.3, any body 82.8 (24.4 and 72.9); nudged 9.4 and 50.4 (7.9
and 36.6). World: the gibs 252.7, 54.0, 98.9 and 1,077.5 (198.7, 148.4, 150.6, 365.4), the deaths' hips 52.8 and any
body 116.8 (47.7, 112.4), the Goliath's turret 229.1 (205.2), Carbonfire's props 774.7 and 693.6 (787.3, 702.4).

Where each parts from the reference, on every build: the Scorpion at 3.74 s by 0.01 and 3.81 s by a unit, when its
driver gets in (the wheels); the Nightshade at 2.09 and 2.20 s; the ragdoll in its first frame (4.11 s), at its feet
and its cloth chain; the gibs at their spawn (31.20 s); the turret at its spawn (18.33 s) by 1.1 units, from the
Goliath's landing, which parts at 15.07 s and 15.25 s; Carbonfire's K0 at 3.12 s and 21.41 s (b9a65ccf: 1.54 s and
3.12 s), its props then meeting each other. What the merged laws move comes after that. The Scorpion, its island in
blocks of its own (one island to a batch, or to a four-wide block), stops 51.25 from the reference's stop; the 50.43
came of another island's rows in its blocks, from 6.16 s.

Two things stay open. 2.7.3's cloth: no cooked cloth comes with the game, which cooks a flag's cloth from its mesh
when it loads (`UnSkeletalTools.cpp`), so the cooker's edge order has to be made. The same grid with its vertices
given shuffled lists the same edges in another order; the triangles' order, sorts by the vertices' numbers (given or
cooked), insertion and hash orders, walks of the triangles and of each vertex's fan do not give it, and the cooked
numbers are not the order the vertices are first met (10 grids of 48 fit). The cloth law waits for it.
`lock.fixed.mixed.pair` stays once what is allowed in its first step: the linear rows in the joint's frame and the
linear rows first change nothing.

## Cloth: the cooker's order read from its code, and 2.7.3's law in the layer

The game cooks one cloth mesh, the CTF flag (`S_CTF_Flag_IronGuard`, 148 particles, 214 triangles; the only package
that names cloth bones), when a map with flags loads; the Reaper's skirt is a ragdoll chain (`b_reaper_cloth_*`
bodies), not cloth. The order 2.7.3 solves a mesh's edges in was read from `libNxCooking.so` (`NxCookClothMesh`: the
edges are made at 0x681e0, ordered at 0x6dbb8, scored at 0x6cb80, written at 0x66b40), with gdb on the probes'
grids:
- each triangle (a, b, c) gives three records, ab with c opposite, bc with a, ac with b, an edge's ends as its lower
  and higher vertex; a quicksort that splits at the middle record sorts them by their ends, and an edge's records
  become one edge, the first record's opposite vertex its first;
- the edges are gathered into groups of at most 960 bytes (8 an edge, 16 a vertex new to the pass): the next edge
  is, of those that touch the vertices the group took last (else of all that are left), the one with the most of
  its four vertices in the group or absent, then the one whose growth leaves the group's box nearest a cube (the
  box's extents A, B, C: |A-B| + |B-C| + |C-A|, the best kept as a float), the earliest on a tie; an edge that
  touches another group's vertex in the pass is not taken, and when no group of the pass can take one, a new pass
  begins with no vertex in any group;
- the library solves the last pass's groups first, then the pass before; within a pass the groups, and within a
  group the edges, in the order they were made. The cooked stream numbers the vertices by the first pass's groups.
`NpClothOrder` (`NxCompatCloth.cpp`) does this: it gives the cooker's order on 84 grids (2 by 2 to 8 by 8, both cuts,
the vertices shuffled), on physcall's sheet (320 edges, 8 groups, 3 passes) and on the flag (361 edges, 9 groups,
3 passes).

The layer now solves a cloth as 2.7.3 does instead of over PhysX 3.4's cloth: each step every free particle gets
gravity, the external acceleration and what was pushed and moves by its speed; as many times as the iterations the
held particles are put back, and each edge in the cooked order is made the share 1 - (1 - stiffness)^(1/iterations)
of the way to its length, with NX_CLF_BENDING its opposite vertices to theirs right after (on 2.7.3 the two are
solved together, edge by edge: 8 by 8 grids with bending to 5e-7 over 12 steps); a particle is put out of a box
through the nearest face of the box grown by half the thickness and 0.0001, out of other shapes along their
nearest point, within every iteration; the speed is the step's move. A cloth that sleeps does not step; holding a
free particle wakes it,
moving where a held one is held does not (the flag is put to sleep when it is made, its pole vertices freed and held
again in the frames after: on 2.7.3 it does not move until then).

Against 2.7.3: physcall's sheet hung, bent, softened and in the wind is equal now (16, 5, 105 and 27 times what is
allowed before), damped 6 (15), dropped onto a box 63 (59) and with bending 76 (99): E6's calls are 3 cases, the
worst 76, under its bound of 105. The flags of VCTF-Sandstorm recorded every frame on the reference and on the
layer (cloth.txt): the particle that strays most 32.5 and 20.1 units from the reference's (72.1 and 70.8 over PhysX
3.4's cloth), on average 2.8 and 2.3 (11 and 12). The blue flag is past the course bound of 25. What is left: on the
reference the first recorded frame is the flag where the engine put it while the layer's is the cooked points under
the flag's pose (1.2 units apart on average), the damped sheet's damping law, and a sheet dropped onto a box's
edges.

## A soft row's pass after the step, with the contacts'

A box resting on the ground, a soft linear limit of no size (spring 500, damper 5) from its top corner to a point
0.2 below it (`tools/dev/physcall/probes/joint-contact.cpp`), one step: the position is the same on both libraries at
any number of iterations (0.241063); the speed left was 2.7.3's -0.419357 with one iteration and -0.536250 (the speed
the positions moved with) with two to eight, the layer's -0.310610 at every count. The library read under gdb (the
solver body's speed after each row it solves, a watch on it in `libPhysXCore.so`): each pass solves the joint's row,
then the contacts; after the last the speed the positions move with is kept apart, and every row has one pass more,
in the same order, along the rows as they stood before the step. The soft row's last pass aims at no speed towards
the limit when the body is beyond it (at the speed of its target when short of it); the contacts' last pass then
takes that push back as far as the contacts' impulse of the step reaches: with one iteration that is about half of it
(+0.228571 by the row, -0.111678 by the contact, all it had pushed), with two all. The layer made the soft row's
last pass itself after PhysX 3.4's step, with the bodies' pose after it and no contact after it.

Now PhysX 3.4's velocity pass is that pass: a soft row takes part in it with its share of the way to the target
less the part that pushes back inside (`DySolverConstraint1D`), and the contacts follow it there as they do in the
position passes; the impulse the row applies over the step is never pulling. The box keeps -0.536249 and spin
1.863747 from two iterations, -0.419355 and 1.279274 with one; pulled 0.3 aside of the corner, pulled up instead,
and without the ground, both libraries leave the same speed and spin to five digits at one, two and four
iterations (aside with two: 0.863347 / -0.356385 for 0.863350 / -0.356385; without the ground the layer's own pass
had left -0.4534 for -0.4445, now -0.444516). physcall against the Windows library: 449 of 2,427 cases differ
before, 448 after; `upright.wide.inertia` is equal (its record, B12, is struck), the tow cable pulled and let slack
nearer (`tow.pull` 0.0011 to 0.0001), nothing further. `tow.wall.inside` stays apart (29 to 28 times what is
allowed): its board no longer falls asleep at step 169 but swings on past 240, where 2.7.3's sleeps at 215.

## Cloth: what is written into the mesh data, and when

What the engine draws and the record reads are the buffers it gives the cloth (`NxMeshData`). On the 2.7.3 library
(`tools/dev/physcall/probes/cloth-buffer.cpp`: a 3 by 3 sheet made with its buffers filled with a marker, put to sleep
at once as the game does with a flag, then stepped) making the cloth writes nothing into them, neither positions nor
counts nor flags; its first step writes positions, normals, indices and counts, asleep or not, and sets the dirty flags
to those three; every later step in which the cloth moves writes positions and normals and sets the flags to those
two; a step it sleeps through writes nothing. The layer wrote when the cloth was made and after every step, and added
its flags to what the buffer held. A flag the engine has just made therefore keeps the place the engine gave it until
the cloth's first step, as on the reference.

## Cloth: damping along the edges

NX_CLF_DAMPING on the 2.7.3 library (`tools/dev/physcall/probes/cloth-damp.cpp`: a 3 by 3 sheet without gravity
given a spin about its normal, a corner kicked, its middle pushed out of its plane): after the step's positions and
velocities, once a step whatever the iterations, each edge in the cooked order whose ends are both free moves their
velocities towards each other by half the coefficient of their difference, the same for both ends whatever their
masses (the routine is at 0x1210a6 in `libPhysXCore.so`; a watch on a particle's velocity found it). A spin is
damped too, unevenly by the order. The layer pulled every free particle towards the free particles' mean; the
probe's velocities now equal 2.7.3's to 5e-6. physcall `cloth.hung.damped` 6 to 1 times what is allowed.

## Cloth: a box entered from outside

A sheet falling flat onto a small box (physcall `cloth.dropped`) parted from 2.7.3's in the step it struck (19): the
particles over the box's edges were put out sideways where 2.7.3 sets them on its top. On the library
(`tools/dev/physcall/probes/cloth-box.cpp`: a particle of a triangle without stiffness placed beside a box of half size
1, 0.5, 1 and moved into it): a particle that was outside the box (grown by half the thickness and 0.0001) at the
start of the step is put out through the face its move crossed last, the latest of the faces it was outside of; one
that was inside at the start through the face nearest to where it was then; the nearest face of where it ends, which
the layer took, is neither (from 0.66 above a face's edge, moved 0.15 down: 2.7.3 sets it on the top where the side is
nearer). physcall `cloth.dropped` 63 to 33 times what is allowed, `cloth.dropped.bending` 76 to 29. The same probe
shows that a cloth finds the shapes it may touch from where it was at the end of the step before: a particle placed
into a box is not pushed out in the next step; the layer does not have that.

## Cloth: a collision pass before the first iteration

Read on the library with a watch on one particle of the dropped sheet in the step it strikes the box
(`tools/dev/physcall/probes/cloth-drop.cpp` under gdb): the particle is put out of the box right after it moves, before
any edge, and again after each iteration's edges. The layer had no pass before the first iteration; it has one now.
physcall `cloth.dropped` stays 33 times what is allowed, `cloth.dropped.bending` 29 to 26.
Measured and not in the layer: with friction, a particle put out of a shape in the step keeps none of its speed into
the shape and 1 - friction of its speed along it (`cloth-box.cpp` with friction 0.25 and 0.5, one and five iterations;
without friction its speed is the step's move), where the layer slows the speed along the shape at the start of the
next step. Equal on single particles, it moves `cloth.dropped` from 33 to 36 times what is allowed: the sheet still
parts in the strike's step by a millimetre. Why: the order the library solves the 11 by 11 sheet's edges in is not
the order its cooked mesh lists them. `tools/dev/physcall/probes/cloth-damp-sheet.cpp` (physcall's sheet without
gravity, spun, one iteration, no damping) parts from 2.7.3 by 6e-4 in its first step; the edge array the solver walks
(`libPhysXCore.so` 0x126108, 68-byte records from the cloth's +0x210, the same array the damping walks) read under gdb
and replayed in a float model gives 2.7.3's positions to 7e-7, the cooked listing 6e-4, and no order of the cooked
groups below 4.6e-4: the cloth orders its edges again when it is made, mixing the cooked groups (the 2 by 2 to 8 by 8
grids, one or two passes, come out in the listed order). That order is the next thing to read.

## Cloth: the mesh data, the box faces and the first collision pass taken out again

The CTF flags of VCTF-Sandstorm recorded with each of the cloth laws above (the particle that strays most from the
reference's, in units; 7229d576: blue 32.5, red 20.1, the course bound 25): the damping along the edges changes
nothing there (the flags have no NX_CLF_DAMPING); the mesh data written as 2.7.3 writes it gives 31.1 and 28.8 (the
engine holds the flag's pole vertices where the buffer says, its own pose until the first step, as on 2.7.3; the
first recorded frame is still 1.2 apart); the box faces on top of it 34.1 and 23.6, the first collision pass 35.0 and
23.8; the box faces and the pass without the mesh data 21.2 and 36.9, 18.8 and 37.6. The physcall sheets come nearer
with each (`cloth.dropped` 63 to 33), the flags go one way or the other: their edges, like the 11 by 11 sheet's, are
not solved in 2.7.3's order (above), so any change reshuffles where they swing. Each law moves a flag away, so the
three are out of the layer until the order is read; the damping stays.

## The certificate after the soft rows' pass, and what is left of three of its parts

On 0de09fd0 against the reference records (the wheels part's fresh ones where it made them): calls 122 motion
cases, 1 report, 100 five times off and 325 recorded on 2,427 cases (cc49049d: 122, 1, 100, 330; b9a65ccf: 308, 4,
268, 486); physcall against the Windows library 448 differ (449), the page printing the native build's 74,996 lines.
Courses: the Cicada 709.7 (724.1, back under its bound of 723.1), the older Manta 88.6 (87.9); past their bounds the
Stealthbender's two courses (23.3 and 86.6, parting at 3.74 s by 0.01 and 3.78 s by a unit, the wheels) and the
Darkwalker (248.9). Ragdoll: hips 17.2, any body 58.0, parting in the first frame at 4.11 s. World: the gib G3 1,255.9
past its bound (parting at its spawn, 31.20 s), the flags 32.5 (blue, past the bound of 25) and 20.1.

- `tow.wall.inside`: in the step its board's motion first parts (83, pushed out of the box it is pulled into), PhysX
  3.4's rows traced pass by pass against 2.7.3's (read under gdb): the cable's soft row gives the same change to the
  last digit in each pass, the box's contact 3.6e-4 more in its first; what follows is the contacts' depenetration.
  The board's sleep is 2.7.3's law (the motion velocities summed while the counter is under 0.2, the strict test
  against (1 + interactions) x 0.005, the counter reset to 0.2 x min(E / threshold, 2) + h x interactions; it gives
  2.7.3's every reset on 2.7.3's own motion), so the sleep follows the motion.
- The Darkwalker: its course parts at 3.08 s, in its first frame awake: 2.7.3 falls at 0.9 g in it, the layer at 1 g
  (-34.311 and -38.123 units a second); after the landing it rests 0.004 off and the drive grows that from 8.25 s. The
  game's sleep calls on the walker traced on both builds (`PhysTest` N lines: `AddForceNoWake`, `WakeRigidBody`,
  `PutRigidBodyToSleep`, `RigidBodyIsAwake`) are the same frame for frame: the stay-light force (CustomGravityScaling,
  a tenth of gravity up) is skipped in the frame the timer wakes it on both, and was last added in the frame after the
  script's push, to a body put to sleep in the same frame. 2.7.3 behaves as if that force were kept until the next
  wake; a probe that makes the same calls on the library (`sleep-walker.cpp` in the scratch, Linux and the retail
  Windows DLLs, with and without a thread of its own, the walker's mass, a joint and a wheel) does not keep it. Open.

  (the joints' swing measure, the cloth solver, a tire's slip angle, physcall's own scenes). PhysX's float functions compute in double and round once, the reciprocals
  divide exactly, the tire's slip angle goes through `PxAtan2`, and physcall builds its scenes' angles in double: all
  2,390 cases print the same natively and on the page. The exact divides cost the native cloth solver about 13 %
  (the cloth cases 23.4 against 26.4 ms); the page divided already.

## A tire without a load (measured, not taken)

In physcall `wheelrow` a wheel on a body of 2 slides across a free ball of 0.13 at 15 a second; in the step its ray
first meets the ball the wheel has no load, and on 2.7.3 the ball still turns (column 10, 0.00347 at step 3 where
the layer has nothing). `probes/wheel-loadless` reads what pushes it: 1e-5 h of the speed across the wheel in every
pass of the solver, 2, 3, 5, 9 and 17 times that at 1, 2, 4, 8 and 16 iterations (the passes before the positions
move and the one after), taken per second of the step (steps of 1/30 and 1/60), whatever the tire's stiffness (0.001
to 1e7, but not 0), its function's value, the masses, the inertias, the wheel's radius, travel and spring, and
gravity; with the clamped model nothing. A row across of give `1 / (1e-5 h)` made the eight
`wheelrow.*.ball.m013.roll.aside` lines equal and moved no other physcall case, but two courses parted: the Paladin's
on vCTF-Sandstorm from frame 200 (21.8 units from the reference at worst, 1.5 without the row) and the Manta's older
script past its record (403.5 units, 55.6 without). A wheel resting on a static plane with no spring, sliding across
at 15 a second, shows the row is not all of it: 2.7.3 slows the body by 2.57e-5 a step and turns it by 6.75e-5, the
row 2.29e-5 and the same turn (`probes/wheel-loadless-plane`: spring and damper 0; with a stiffness of 0 the body
neither slows nor turns). The row is not in the layer; the eight lines stay open.

## A wheel's top on a face

In physcall `steep.slope84.come.low` a body sliding sideways into a leaning slab was thrown up a step before the
reference's (step 41: rising at 0.99 against falling at 0.11; at step 43 the reference's left wheel carries 19,420,
the layer's nothing). Its front right wheel's top lay 0.0004 inside the slab's top: the ray started a hair (0.001)
above the top, met the slab's face and put the wheel on its stop, where on 2.7.3 the ray went through the slab to
the ground. `probes/wheel-inside` puts a wheel's top at a depth under a box's face: on 2.7.3 the ray meets the box
from 0.0001 and 6e-8 above the face, and not from on it or from 1e-7 to 0.01 inside; with the hair the layer met it
down to 0.0004 inside. What the ray meets within two hairs of its start now counts only when the wheel's top is
outside the shape (a box, a hull, a sphere or a capsule; `NpStartsOutside`), and the probe gives 2.7.3's answer at
every depth. Without the hair the case is equal too, but six tire and heavy cases move by the last digit (the
distances are taken from another start). `steep.slope84.come.low` is equal; physcall against the Windows library 467
differing cases to 465, nothing else moves.

## Clamped tires beside their stops, the order of the rows, a tire without a load: measured, not closed

**Clamped tires.** On a body that cannot turn (inertia 1e6), one or four wheels on stiff springs slid across at 1,
the clamped tire's bound is V x the suspension's force of the step before x h on 2.7.3 as on the layer, also when the
body is given a speed up or down in that step and this step's force is up to 2.4 times that (`probes/wheel-clamped`,
equal to six digits). With the body free to turn it is not: two wheels side by side
(x = +-1.1) on their stops (spring 2000, damper 200, one iteration), slid across at 0.01, the tire's value 0.85
(bound 1.665 a wheel): 2.7.3 keeps 0.00806 of the 0.01 and turns the body about its length at -0.0229, its stops
and springs pushing 1.18 apart (632.8 and 562.1 the step after); the layer keeps 0.00023 and turns it at -0.00065.
At a value of 1.5 (bound 2.94) and more the two agree to four digits, as they do without a damper; so on 2.7.3 a tire
row's sum passes 1.665 within the step and stays under 2.94, where on the layer it never passes 1.17 (the speed the
tires take out of the slide). The tire row ends the step at no speed on both (0.0080592 - 0.0229173 x 0.351664).
With dampers of 20, 50, 100 and 1000 2.7.3 gives -0.0029, -0.0027, -0.0041 and -0.0039, the turn's sign
flipping; slid at 0.001, 0.003, 0.03 and 0.1 it keeps 74, 76, 72 and 23 %.
A model of the layer's passes (`tools/dev/physcall/wheel-model.py`: gravity first, the passes with bias, the positions moved, the pass after;
the stops newest first, eNX27_SOFT springs, clamped tires) gives the layer's numbers to seven digits. No order of
the six rows of the two wheels in the passes (720, with four kinds of pass after: the same, the layer's, the tires
alone, none) reproduces 2.7.3 across those dampers and values, nor a bound taken from the slip at each pass, nor the
unclamped tire's give in the clamped rows (that gives 2.7.3's 0.0078 of the speed but none of the turn).
With stops alone (no spring, no damper) the two are near (2.7.3 0.00016 and -0.00047, the model 0.00019 and
-0.00055); with a damper of 200 and no spring 2.7.3 parts as before (-0.0041 and +0.0118): it is the suspension's
soft row beside the clamped tire. 2.7.3 crashes where one wheel's lateral function has a value of 0.
The rock lines (B9), `rock.upright.*` and `skid.clamped.rough.rest`/`.pair` stay as they are.

**The order of the stops and the springs.** physcall against the Windows library with the rows of a step in other
orders (465 differing cases with the present one): each wheel's stop and spring together, the newest wheel first,
then the tires, 488 (`heavy` 7 lines to 12, `ledge` 0 to 10, `perch` 6 to 10, `steep.slope84.high` equal); each
wheel's stop, spring and tires together 661; the springs with their tires 643; the tires first 632; the wheels in
the order they were made 692. The present order stays.

**A tire without a load.** Its push is a row across the wheel, nothing more: on a static plane
(`probes/wheel-loadless-sweep`: a body sliding across its unloaded wheel at 15, its mass 2 or 8, inertia 0.3, 3 or
1e6, height over the plane 0.3, 0.45 or 0.6, radius 0.2 or 0.4, skin width as given or 0.1, 1 or 8 iterations,
steps of 1/30 and 1/60) the impulse of its turn is (iterations + 1) x 1e-5 x h x 15 in every case, and the speed it
loses is that impulse over the mass, rounded pass by pass in single precision: at 15 a velocity moves in steps of
2^-20 x 8 (9.5e-7), so a pass taking 2.5e-6 off it takes three steps; mass 2, 8 iterations, 1/30: 9 passes of 3
steps, 2.5749e-5 (the 12 % more than the row's 2.25e-5 of the last round is this); mass 8: 9 of 1, 8.58e-6; mass
10,000: none. The layer, with that row, rounds the step's sum once (24 steps, 2.29e-5). The row of 1401c7ab is
therefore the whole law; it stays out because two courses part with it (the Paladin on vCTF-Sandstorm 1.5 to 21.8
units, the Manta's older script 55.6 to 403.5, past its record).

Where the two courses part with that row (the row behind a switch, the game built once; without it the records are
those of the head byte for byte):
- The Paladin on vCTF-Sandstorm stands still until frame 194, when the script gives it gas. Its speed ahead while it
  stands is noise of a few thousandths of a unit a second on both libraries, of other values and signs each frame
  (frame 186: reference +0.0037, layer -0.0056, with the row +0.0140). The game's throttle starts otherwise by the sign
  of that speed in frame 194 (reference -0.0017, layer -0.0044, with the row +0.0017: throttle 0.0367 then 0.0072 on
  the first two, 0.0073 rising on the third), and the course follows: 1.5 units at worst without the row, 21.8 with
  it. That the layer keeps to the reference here is the sign's chance; the standing vehicle's residual speed is the
  difference (the family of B9's standing car).
- The Manta's older script is 24 units from the reference at frame 200 and 51 at frame 224 without the row: its
  front wheel stands on a factory's hull at 0.345 where the reference's stands on the mesh at 0.16. The row's 0.05
  units part at frame 231 there (the body's speed down -12 against -74), after the course has already left the
  reference's ground: the contacts' part.

Two more forms of the clamped tire beside a soft spring, tried in the model against the probe's numbers (two wheels
side by side, eight dampers, values and speeds): each pass's increment clamped rather than the row's sum, and the
suspension's soft row giving way within the pass (its impulse fed back as a constraint force mixing, only pushing
per pass, or its damper as a row of its own before, between or after the others), each with every order of the rows:
none comes within a factor of two of 2.7.3's numbers; the layer is unchanged.

## A body's wheel rows, newest first

Read in the 2.7.3 core library for Linux (`libPhysXCore.so.1`, stripped; objdump, gdb on probes). A wheel's rows are
1-D rows of the library's own (a point and a direction on each body, an error, bounds on the row's summed impulse, a
spring and a damper), objects that live from step to step in a list of the body's: each is made at the list's end,
and the solver takes the list from its end, the row made last first. When they are made and dropped (the rows made
and dropped logged under gdb, step by step, for four wheels landing with one of short travel, and for the steps a
wheel lifts and lands again):
- at the start of a step, the rows of a wheel whose ray met nothing in the step before are dropped (the step after
  the ray last met something, the rows stand as they were: the contact made once more of "A wheel's rows against
  PhysX 2.7.3 again");
- the library goes over the wheels whose ray meets something, in the order the wheels were made. A wheel without a
  spring row (it stands anew) drops the spring and stop rows of every wheel of its body; then it makes its tire's
  rows if it has none, the one along the wheel before the one across (without the clamped model only a function
  with a stiffness has its row);
- then over them again: each makes its spring's row if it has none (a wheel without travel has none), and its
  stop's while the ground is within its radius, which is dropped once it is not.
So the stops come first as the wheels came down onto them, the springs after them in the reverse of the wheels'
order, the tires last; a wheel that lands while the others stand makes every spring and stop of its body again,
after its own tire rows, so that each wheel's stop is then solved just before its spring, the wheel made last
first. The layer had the stops newest first, then the springs and then the tires; it now keeps when each of a
wheel's rows was made and solves a body's rows newest first (`NpWheelRowsBuild`).

`probes/wheel-order` (four wheels, one of short travel landing after the others, the body rocking so that wheels
lift and land again): without the clamped model the body is equal to 2.7.3's through the 60 steps where it parted at
step 16 (the step the short wheel lands). physcall against the Windows library: 465 differing cases to 460;
`steep.slope84.high.body` and the tracks dropped onto a slope (`tire.slope.drop.tracks.body`, `.wheel`,
`.across.wheel`, `.along.wheel`) are equal. Four lines part a little more: `pair.car.debris` (275 to 291 times what
is allowed; the wreck tipping over its edge, the contacts' part), `rock.aslant.more.tire` (81 to 83),
`rock.twisted.askew.tire` (199 to 200), `rock.upright.at` (2 to 3).

## The clamped tire holds its patch

Read in the same library on the clamped probe of "Clamped tires beside their stops" (two wheels side by side on their
stops, slid across at 0.01; `probes/wheel-clamped`):
- The solver gives each row, in every pass before the positions move, m (target - v) - 0.7 m e / h: m the row's mass
  (1 / K), e its error, v its velocity; the sum it has given is kept within the row's bounds. A row with a spring and
  a damper has m / (1 + g m), g = 1 / (h (damper + h spring)), the damper no less than 1e-5, and its error's share
  scaled by h spring / (damper + h spring). The pass after the positions move takes the error away and goes on adding
  to the same sum within the same bounds. Fed the rows and velocities the library made in that step, this gives its
  velocities to the seventh digit.
- The tire's two rows take where the ray meets less the patch's place, along each row, as their error, in either
  friction model: the library measures that offset, and lets the patch go past the skin width, before it looks at the
  model. With the clamped model the row is then bounded by the function's value at the slip times the load times h;
  without it the row gets its give and no bound. So a clamped tire asks 0.7 of its patch's offset back in a step,
  within its bound, as the other tire does, and has its patch's place from the wheel's first step on the ground; the
  layer gave the clamped tire no patch.

In the probe the body has drifted 0.0028 aside of its patches while it settled; at the slide 2.7.3's rows ask that
back (0.17 a second, seventeen times the slide), meet their bound in the first pass, and the stops and springs take
the rest: 0.00806 kept and the turn of -0.0229. `tools/dev/physcall/wheel-model.py` with the patch gives 2.7.3's
numbers of 36 such lines (dampers 0 to 1,000, values 0.85 to 50, speeds 0.001 to 0.1, one to four iterations, one
wheel, two side by side and two in a line) within 3e-5, most within 3e-7 (`wheel-model.py check`). The layer now
gives them within 1.2e-4, four wheels at the corners too; it had them up to 0.008 apart.

physcall against the Windows library: 460 differing cases to 445; `rock.uphill.tire` (101 times what is allowed),
`.uphill`, `.uphill.steep`, `.downhill`, `.aslant`, `.askew`, `.askew.free`, `.free.tire`, `.braked.damped`,
`tire.clamp.side.body`, `.wheel`, `skid.clamped.smooth.heavy.wheel`, `.held`, `skid.clamped.rough.few.pair` and
`skid.belly.clamped.smooth.wheel` are equal; B9's lines 35 to 25 (worst 199 to 194 times), B7's 13 to 7 (52 to 3).
Lines that part more: the car standing on twisted ground (`rock.twisted`, `.twisted.more` 13 to 43, `.twisted.more.tire`
63 to 164, `.twisted.askew`, `rock.upright.twisted`), the standing car's tire reports as they change sign
(`rock.braked.tire`, `rock.upright.tire` 2 to 9), `bump.vehicle` (2 to 6), `bump.under` (29 to 39), `bump.under.rise`,
`pair.car.car.aside` (51 to 53), `skid.clamped.rough.few.wheel` (5 to 10), `.many.held`, `skid.belly.clamped.rough.wheel`
(20 to 26), `skid.clamped.four.wheels.wheel` (1). On twisted ground the first seven steps are now equal to the fourth
digit where the layer parted in the first (the wheel on the slab, below), and the body rocks on otherwise after the
eighth, where the tires' bounds turn with the slip's sign from step to step.

Read on the way and not taken: the library takes a wheel's contacts shape by shape, a plane before the other shapes,
each nearer one replacing the one before, and sets the patch's place again whenever the shape changes. A wheel on a
slab lying on a plane (`rock.twisted*`: the plane, then the slab, in every step) so has its place set again in every
step and holds nothing (its offset 0 in all 329 steps on 2.7.3), and two boxes one on the other do not (probes of the
two orders of making them). With that rule `rock.twisted.askew` is equal, but `ledge.high.car.turn` parts (10 times)
and `rock.twisted.tire` goes from 88 to 141: it is not in the layer.

## A box and a hull on a height field: the points 2.7.3 touches at, measured

On the determinism merge (`b9a65ccf` with the determinism branch as the baseline): physcall against 2.7.3, 759 of
2,388 cases differ there, 757 on the contacts laws; the page's build prints the same lines as the native one.

`probes/field-box` (a box or a hull of its eight corners made sunk into a field, no gravity; the contacts of each
step, the speed and spin after it; over a field vertex, mid-cell, on a ridge, on a slope, tilted):
- A box: 2.7.3 touches at each corner under the surface (the field's normal there, the depth along it) and at each
  peak of the field inside the box (a ridge under it: that one point), never where its edges cross the field's.
  Without friction it leaves the field as a plane (0.1 deep: 0.59259 a second up on both grounds). PhysX 3.4's
  unified contacts over a field vertex hold two corners and fourteen points between them, the middle among them
  (the corners rule then keeps all: the push-out's speed is 0, 2.7.3's 0.604); a flat box on a slope gets normals
  pointing down. PhysX 3.4's older contacts without their edge test are 2.7.3's points: every probe is then equal
  without friction, and a hull's or box's strike on a slope of 0.2 or 0.5 (`probes/hull-slope`) is equal through
  its first touch (the hull keeps falling, -6.87 a second) and, for the box, its landing.
- physcall with them for a box: `contacts.box.field.*` equal, `stack.terrain.dropped` and `.fifty` equal,
  `stack.terrain.jointed` 221 to 72 times the allowance, `depen.box.0.06.field` 181 to 17, `0.1` 365 to 86; but
  `depen.box.0.2.field` 127 to 258 (its spin about y in the second step: 0.176 on 2.7.3, -0.078 before, -0.339
  with them) and the ragdoll's single calls 3,852 to 3,950 in sum (eleven limbs further, seven nearer). Not made.
  What is left there is a field point's friction while a box is pushed out, on both libraries' same corners
  (friction 0.5, mid-cell: 2.7.3's speed -0.108, 0.604, -0.040, the layer's -0.105, 0.612, -0.075). Tried, none
  equal: friction at the end of the position passes, all of the slip, the second direction first, friction in every
  pass, a point's two rows solved together and limited as a disc, the points' friction after all their normal rows.
- A box exactly on the field is let in on 2.7.3 where a ball is held; the older contacts make one at a separation of
  exactly 0, so with them a box's field contact must overlap.
- A hull: 2.7.3 touches at its corners under the surface, in the order its cooker numbers the hull's vertices
  (`probes/hull-order`, the cooked hull read back: a face's vertices in a ring, the larger faces first), and where
  its edges cross a ridge of the field (two points under a flat hull on a ridge), not where they cross flat edges,
  never at the field's peaks. PhysX 3.4's cooker numbers them otherwise and the layer orders them by x, then z:
  without friction a hull 0.1 deep leaves at 1.0449 a second, 2.7.3's at 1.0559 (plane and field alike). The older
  contacts without their edge test change no physcall case; with it, flat crossings take the push-out (0.086).
  Not made: 2.7.3's order needs its cooker's numbering, and the ridge crossings an edge test of convex edges only.

A struck corner with friction 0.7 and restitution 0.3 (`probes/kick-strike`): friction bound by the normal impulse
before the pass's normal rows, friction rows before the normal rows, and friction rows aiming at the tangential
speed times the restitution leave the speed along the second row at 0.6475 or take it further (2.7.3 0.6650). Open.

## A hull on a height field: 2.7.3's points, in its cooker's order

`probes/hull-order` (hulls cooked from boxes of several shapes, the box's corners in another order, a wedge, an
octagonal prism, a tilted box, the kick's disc; the cooked vertices and triangles read back from both libraries):
2.7.3's cooker and the layer's grower make the same polygons, each the same ring of vertices from the same first
vertex in the same direction. 2.7.3 numbers the vertices in the order its polygons first use them, polygon after
polygon; the grower numbers them otherwise. Both take a box's polygons pair by pair, the thinnest pair first and a
face's opposite next; which face of a pair comes first can differ (the two cut alike, the order of the candidate
planes deciding), and the disc's sides come in another order.

`probes/field-box` with a hull: 2.7.3's hull touches a height field at its corners under the surface, in the order
of their numbers, and where its edges cross a ridge of the field (the point on the ridge, the normal between the
ridge's two faces, as deep as the edge lies under it); not where its edges cross the field's flat or hollow edges,
and not at the field's vertices (on a ridge under a hull: the two crossings only). PhysX 3.4's older field contacts
with those changes, the hull's vertices taken in the order its polygons first use them
(`Gu::contactConvexHeightfield27`), are taken for every hull on a field, the hull held as before when its middle
has sunk under the surface; their order is kept (`NpOrderContacts`). Without friction a hull on the field leaves as
on 2.7.3 at every turn tried, long or square, and on the ridge (0.1 deep: 1.05591 a second, the layer's was
1.04487); `probes/hull-slope`, the Hellbender-sized hull struck onto slopes of 0.2 and 0.5, straight and turned 30
degrees: equal to four digits through the strike and the landing (the layer stopped it at -1.53 where 2.7.3 lets it
fall on at -6.87).

physcall against 2.7.3: 755 of 2,388 differ (757); `rubtip.terrain.hull.level.deep` 111 times the allowance to
equal, `rubtip.terrain.hull.tipped` 80 to equal, `.tipped.rough` 101 to 57; nothing further.

Tried and not kept: the cooker numbering the vertices so (every pair of hulls then meets in that order): the world's
props and gibs part from before (`carbonfire.K0` 825 to 854 units, `deaths.G3` 798.6 to 800.7). A hull's contacts
on a plane in that order: `kick.disc.e0.hard` 433 to 507, `kick.disc.e3` 110 to 114 (the disc's polygons in
another order than 2.7.3's), `rublaw.hull.base.onplane` 4 to 22; with the friction rows of "Friction rows as PhysX
2.7's" that last case is equal (15 to 0): a hull's order and those rows go together.

## PhysX 2.7.3's contact solver, read from its core library

The owner allowed reading the retail PhysX 2.7.3 core library (`libPhysXCore.so.1` for Linux) by disassembly; the
records it builds were read under gdb at its solver's entry and exit in probes (a box, ball, capsule and hull on a
plane, a mesh, a box and the height field; physcall's `depen` cases one by one). What follows is the behaviour, in
our words.

The solver walks a stream of records. A pass over all of them is run the island's iteration count less one times,
then once more marked as the last; the bodies' velocities are then kept for moving them, and a final pass follows
with the push-out terms cut: a body moves with the velocities of the last pass and keeps those of the final one
(PhysX 3.4's position iterations, then one velocity iteration).

A pair with anything but a height field gives one record per friction patch:
- normal rows, one per point: the target is zero, or minus the restitution times the approach speed when that is
  faster than the bounce threshold at the step's start (then without push-out); the push-out is 0.8 of the depth
  beyond the two skins over the step; the impulse accumulates and stays at or above zero; in the final pass only the
  positive part of the push-out stays (a gap still lets the pair approach);
- then two friction rows for each of the patch's anchors, solved only in the last pass and the final pass, right
  after the record's normal rows. Their bound is the sum of the record's normal impulses at that moment; where that
  sum is exactly zero the rows are not touched in that pass. Each row on its own: within the static friction times
  the sum it keeps its impulse, else it is set to the dynamic friction times the sum, with its sign, and marks the
  patch as slipped. A row takes the whole response (one over its effective mass, not PhysX 3.4's 0.8). Its target is
  the drift of the anchor's two points along it over the step, dropped in the final pass;
- the directions come from the patch's normal: (0, -nz, ny) when the normal's z is above 1/sqrt 2 in size, else
  (-ny, nx, 0), normalised, then the normal crossed with it (PhysX 3.4 asks the same of x instead of z);
- the points come in chunks of up to four of one normal; consecutive chunks of a normal join a patch, found among
  the pair's patches by its normal (dot at least 0.999); a patch lists its chunks last first, which is the order of
  its normal rows;
- anchors: a patch keeps up to two points, each held on both bodies. A new patch, or one that slipped in the step
  before, takes them from its points: the first two in the order they came, then each further point replaces the
  second when it is further from the first than the pair is apart, else the first when it is further from the
  second. A patch with one anchor takes new ones only when its first chunk had more than one point and two were
  found; one with two keeps them. A patch is kept into the next step while its normal on the two bodies agrees
  (dot above 0.999) and each anchor's two points are closer along the normal than the two skins;
- in a pair with a static body, the static one is the record's first body.

A pair with a height field gives one record per point instead: a frame whose first axis is the normal (the
shortest turn from x), the normal impulse solved and then, in the same pass and from the velocities before it, both
friction directions at once with their own effective masses (the whole response); the friction is kept as a
vector bounded by the point's own normal impulse as a disc (past the static bound it is scaled to the dynamic
one), in every pass. A point keeps its anchor on both bodies from one step to the next when the pair has as many
points as before and each finds a kept one close on both bodies with the same normal; the anchor's drift is the
target of its friction rows, dropped in the final pass.

What PhysX 3.4's rows in the layer do otherwise, measured with each part behind a switch (physcall against the
Windows library, 755 of 2,388 cases differing on `cdfd17e1`):
- the directions, the whole response, the anchors and their keeping, the slip marked from both passes, the rows
  left alone at a zero sum, and the chunks of four (not the height field's pairs): 656 differ; 102 cases equal now,
  152 nearer, 31 further. With the box law of "A box and a hull on a height field" as well: 652.
- The layer never kept a patch's anchors from one step to the next on a plane or a height field: reordering a pair's
  contacts (`NpOrderContacts`) set their target speeds, and PhysX 3.4 drops the patches of a pair with target speeds
  (`PxContactPatch::eHAS_TARGET_VELOCITY`, the strong friction off). Left alone where they are zero: 624 differ with
  the box law; 132 equal, 171 nearer, 22 further. Equal now among others: `rublaw` all but two, `rub` all but
  `rub.balls` and the pushed or held faces, `strike.free.*`, `strike.ground.headon` and `.slow`,
  `stack.terrain.dropped` and `.fifty`, the depen capsules of 0.2 and 0.4, the depen boxes of 0.06 and 0.1 on the
  plane and of every depth on a box, `sleep.in.mesh.hull.awake`; B2's struck corner (`probes/kick-strike` 0.7 0.3:
  v_y 0.6650) from the whole response alone. Nearer: the depen box of 0.2 on the plane (518 to 2 at 8 iterations),
  of 0.4 (608 to 302), on the field (0.06: 181 to 17, 0.1: 365 to 86).
- Further: `rub.balls` 9 to 12 (2.7.3 solves the three balls' pairs in the reverse of the shapes' order),
  `rublaw.hull.base.onplane` 4 to 15 (a hull's points on a plane are in PhysX 3.4's order, not its cooker's; 3.4's
  own order is worse, 25), `depen.box.0.2.field` 127 to 258 (the height field's own law above, not in the layer),
  `kick.*` (a box or disc kicked against a wall from the ground: 124 to 169, the disc's hard kick 433 to 569),
  `strike.ground.rough` and `.bouncy` 6 to 9, `skid.*` by one to eleven.
None is in the layer: no part, nor the whole, moves nothing away.

## A point on a height field, a capsule's points there, and a pair's order: read from 2.7.3, measured on the layer

The height field's record of "PhysX 2.7.3's contact solver" read in full from the core library (its frame, its
pass, its final pass, the contact cache that keeps its anchors), and probed under gdb (our words):
- The frame is the shortest turn that takes x onto the normal, the normal pointing from the moving body into the
  field (no turn when the normal's x is above 0.9999, a half turn about y when it is below -0.9999). Its second and
  third axes are the friction directions; each axis has its own effective mass, the whole response.
- A pass takes the relative velocity at the point once. The normal impulse comes from it and stays at or above zero;
  both friction impulses come from the same velocity (not the one after the normal impulse) and are added to the
  point's friction, kept as one vector. Past the static friction times the point's own normal impulse of this pass
  it is scaled to the dynamic friction times that impulse; while that impulse is zero the friction is left as it is.
  Normal and friction act on the bodies together, in every pass. The final pass drops the friction's target and
  keeps only the positive part of the normal's push-out.
- The anchors are the cache's: per pair, each point on both bodies in their own frames, with its normal on both. A
  step keeps them only when the pair has as many contacts as the step before and each new contact, in order, finds a
  kept point not taken yet within 0.2 of the pair's two skins of it on both bodies (0.01 at the default skins; 0.04
  and 0.002 with skins of 0.2 and 0.01), its normal within 0.999 on both. The kept points then keep their anchors and
  their order and take the new point, normal and depth; the anchors' drift along the axes over the step is the
  friction's target. Else all the points are made afresh, in the contacts' order. Slipping never lets one go.
- A capsule's points on a field are the capsule's own (records of `depen.capsule.*.field` at depths 0.03 to 0.2):
  the lowest point of its sphere about the nearest point of its axis, or that axis point itself where it is under
  the surface. A ball's the same (its centre once the centre is under the surface). The layer puts a capsule's points
  on the ground, a rule measured with PhysX 3.4's friction rows.
- Pair order (`tools/dev/physcall/probes/pair-order` under gdb): the pairs of a body with one other actor are
  solved newest first; pairs made in the same step, the shape made last first (on a plane and on a slab, wherever
  the shapes stand); with two other actors, each one's pairs together. The layer gives that order on a slab, and
  ball 2, 0, 1 on a plane (`rub.balls`, 2.7.3: 2, 1, 0). Turning each actor pair's pairs round in the island puts the
  slab out of order: the layer would need the order the pairs and the shapes were made in.

All of it built behind switches over the friction law and the box law of the section above (physcall against the
Windows library, 755 of 2,388 cases differing on `cdfd17e1`):
- the friction law with the target speeds left alone and the box law: 624 differ;
- with the field's record as above (each field contact its own patch with one anchor, the two rows at the point,
  solved together, every iteration; out of the four-wide blocks): 619. Equal now: `depen.box.0.06/0.1/0.2.field`
  (181, 365, 127 on `cdfd17e1`), `rubtip.terrain.tipped.rough` (8) and `rubtip.terrain.hull.tipped.rough` (57).
  Further: the capsule sunk in a field (`depen.capsule.0.2.field` 83 to 878), its points being on the ground;
- with a capsule's field points on the capsule: those 59, 0, 2 and 59 (83, 11, 83, 83 on `cdfd17e1`), nothing further;
- with a hull's points on a plane in its cooker's order (as on a field): `rublaw.hull.base.onplane` and
  `sleep.in.plane.hull.awake` equal; `kick.disc.e3` 110 to 127. All together: 616 differ, 140 cases equal now, 180
  nearer, 21 further.
The 21 and where each first parts from 2.7.3 (step, column, 2.7.3, layer):
- `rub.balls` 9 to 12 and `.pose` 8 to 9: step 1 (after 60 at rest), the turn about x 0.0008 against 0.0076: the
  pair order above.
- `strike.ground.rough` and `.bouncy` 6 to 9: step 31, the speed across 0.031 against 0.0175.
- `kick.box.e0` 124 to 169 and `.e3` 58 to 68: step 2, the first step against the wall after the kick, x 0.0697
  against 0.0735 (box on box, the patch's friction).
- `kick.disc.*` (e0 57 to 61, e0.hard 433 to 474, e3 110 to 127, e3.hard 74 to 147, e7.hard 104 to 153, e10.hard
  49 to 164): step 0, the disc falls asleep against the wall after 25 steps where 2.7.3's takes 56. 2.7.3's cooker
  numbers the disc's +z ring first, the layer's its -z ring (the first two polygons swapped), so its points on the
  ground come in the other order.
- `skid.*` (nine cases by one to eleven): step 0 or 1, the wheels' loads (`skid.clamped.rough.rest` 129.3 against
  130.7) and the body's speed (`skid.belly.soft.rough.wheel` 0.113 against 0.120).
- `stack.terrain.pressed` (5, unchanged): the positions are equal; only the speed left at step 2, where the box is
  pushed out, differs (1.547 against 0.566): the final pass, not the friction.
None is in the layer.

## The friction law of 2.7.3 put into the layer

What "PhysX 2.7.3's contact solver, read from its core library" and "A point on a height field, a capsule's points
there, and a pair's order" found, in the layer one part at a time (physcall against the Windows library; 755 of
2,388 cases differing on `cdfd17e1`; "further" counts the cases that move away from 2.7.3, with the part of the
library still missing that each is traced to).

- Anchors kept from step to step on a plane or a height field (`NpOrderContacts`): putting a pair's contacts in
  2.7.3's order set their target speeds, zero or not, and PhysX 3.4 drops the friction patches of a pair with target
  speeds, so no anchor outlived its step. Target speeds are now set only where one is not zero: 754 differ, 9 nearer
  (2 equal), 14 further, all of a friction patch that now keeps its anchors while its rows are still PhysX 3.4's
  (the next part): `strike.ground.rough`/`.bouncy` 6 to 9, `rubtip.tipped.rough` 3 to 6, `rub.feet.pushed.pose`
  1 to 2, `kick.box.e0`/`.e7` and `kick.disc.e7.hard` by one, eight `skid.*` by one to 29.
- 2.7.3's friction for a patch (every pair but one with a height field; `DyContactPrep`, `DyContactPrep4`,
  `DyFrictionCorrelation`, `DySolverConstraints`, `DySolverConstraintsBlock`): the first direction by the normal's z,
  rows with their whole response, contacts taken in runs of at most four, anchors taken as 2.7.3 takes them
  (`growPatches27`), a patch kept while its anchors are closer than the two skins along its normal and kept for new
  anchors when it slipped, slipping counted from both passes its friction is solved in, its friction left alone in a
  pass while the patch holds with nothing: 628 differ, 161 nearer (126 equal), 15 further, traced: `rub.balls` 9 to 12
  and `.pose` 8 to 9 (the order of one body's pairs, below), `rublaw.hull.base.onplane` 3 to 15 (a hull's points on a
  plane in PhysX 3.4's order, below), `kick.disc.*` (e0 57 to 65, e0.hard 433 to 569, e3.hard 74 to 160, e7.hard 105
  to 160, e10.hard 49 to 167: the disc's cooked numbering, 2.7.3's cooker numbering its +z ring first), `kick.box.e0`
  125 to 169 and `.e3` 58 to 68 (step 2, against the wall: the box-on-box patch, not yet read), five `skid.*` by one
  to eleven (the wheels' loads at steps 0 and 1).
- A height field's points as 2.7.3's record (`Dy::correlatePoints27`, `frictionAxes27`, `solvePoint27`,
  `SolverContactHeader::ePOINT_27`; out of the four-wide blocks): each contact its own patch with one anchor, kept by
  the cache's rule within a fifth of the two skins, two rows at the point along the turn's axes with their whole
  response and the anchor's drift as target, normal and friction solved together in every pass: 626 differ, 3 nearer
  (2 equal: `rubtip.terrain.tipped.rough`, `rubtip.terrain.hull.tipped.rough`), 6 further, traced:
  `depen.box.0.06.field` 181 to 187 and `0.1.field` 365 to 381 (a box's points on a field are PhysX 3.4's, not 2.7.3's
  corners: the box law, below), `depen.capsule.0.2.field`, `.back.0.2.field`, `.across.0.2.field` 83 to 878 and
  `.back.0.1.field` 11 to 71 (a capsule's points on a field on the ground, not on the capsule: below).
- A capsule's points on a height field on the capsule, as 2.7.3's records have them (`NpOrderContacts`): 625
  differ, 4 nearer (1 equal: `depen.capsule.back.0.1.field`; `.0.2.field` and `.across.0.2.field` 878 to 59,
  `.back.0.2.field` to 2), nothing further.
- A box on a height field at 2.7.3's points (the law of "A box and a hull on a height field": corners under the
  surface and the field's peaks inside, no edge crossings, a contact exactly on the surface left out): 618 differ, 8
  nearer (7 equal: `depen.box.0.06/0.1/0.2.field`, `contacts.box.field.0.03/0.1`, `stack.terrain.dropped`, `.fifty`;
  `stack.terrain.jointed` 221 to 72), nothing further.
- A hull's points on a plane in its cooker's order, as on a field (`Gu::contactPlaneConvex`, not sorted in
  `NpOrderContacts`): 616 differ, 9 nearer (2 equal: `rublaw.hull.base.onplane`, `sleep.in.plane.hull.awake`), 1
  further, traced: `kick.disc.e3` 110 to 127 (the disc's cooked numbering: 2.7.3's cooker numbers its +z ring first,
  the layer's its -z ring).
All six together: 755 to 616 differ, 140 cases equal, 180 nearer, 21 further (each traced above; `kick.disc.e0.hard`
474 is past its recorded bound, 433, and fails until it is closed).

## Cloth: physcall's sheet made of the same points on every build

physcall's 11 by 11 sheet put its points at 0.1 c - 0.5: compiled for x87, or folded and contracted, one of them came
out 7.45e-9 from zero where SSE gives zero, and the cooker's edge order turns on such last bits ("Cloth: the cooker's
order read from its code"), so the Windows reference, the Linux spread and the layer each cooked a sheet solved in a
slightly different order (the 6e-4 of the spun sheet). Each product is now rounded to a float before the sum. With the
references made again, the hung, bent, softened, damped and windy sheets equal 2.7.3 (`cloth.hung.damped` was 1 times
what is allowed); the dropped sheets are 90 and 92 times what is allowed, where they were 63 and 76: the layer's
numbers are the same, the spread that allowed them is gone (the two Linux runs no longer differ in the order).
physcall against the Windows library: 273 of 2,427 cases differ before, 272 after.

## Cloth: a box meets a particle at one face a step

Read in `libPhysXCore.so` (2.7.3 for Linux) with gdb on `tools/dev/physcall/probes/flag-drop.cpp`, the CTF flag's
first frame awake made in a probe (its mesh from the cloth script's record; 2.7.3 gives the game's frame 1 to 2.5e-4
units), a watch on one particle of the flag's edge that starts inside the pole (a box). After the particles move, a
routine (0x12fa3c) gives each free particle at most one contact for the step, from its move: where it was against
where it went, tested against each shape the cloth may touch. With a box grown by half the thickness and 0.0001: a
particle that was strictly inside gets the face nearest to where it was; one that was outside gets the last face its
move crossed into the box, whether the move ends inside or passes through to the far side (a particle moved through
the whole box in one step is put back on the face it entered by, `probes/cloth-face.cpp`); one whose move does not
enter (it ends outside, or starts on a face and leaves) gets none. The contact is kept as that face's plane, and in
the first pass and after each iteration's edges (0x12181a) a particle behind its plane is put onto it, along the
plane's normal; nowhere else does the box act in the step. So a particle that the last step left on a face and that
moves out again is not put back when the edges pull it inside: on the flag the pole's particles are put out in one
substep and drawn 0.01 back in the next, on the Linux and the Windows library alike. The layer tested the box again in
every pass with where the particle was then.

The layer now finds the face once, in the first pass, from the particle's move, as the planes of the grown box
(inside means strictly behind all six), and puts the particle onto that plane in every pass; the other shapes are as
they were. physcall against the Windows library: `cloth.dropped` 90 to 27 times what is allowed, `.bending` 92 to 39;
the rest of physcall as it was. The flags (`cloth.txt`, the particle that strays most): blue 32.5 to 34.2, red 20.1 to
23.1 units, both further: their first frame is 1.2 units from the reference's because the layer's flag still sleeps
through it (the next section) and the layer writes the flag's normals before 2.7.3 does, so the wind starts a frame
early ("Cloth: what is written into the mesh data, and when"); both are 2.7.3's behaviour not in the layer at this
point.

## Cloth: every hold and every free wakes a cloth

The CTF flag's first recorded frame was 1.2 units from the reference's. The engine's calls on the flag traced on both
builds (temporary K lines in the record, the cloth's own state with each call) are the same, frame for frame: the
flag is made, its top row held and put to sleep; in frame 1 the base's change frees the top row
(`SetAttachClothVertsToBaseBody(FALSE)`), the wind sets the speeds, the scene steps, and the top row is held again
after the step. On 2.7.3 the flag is already awake when frame 1 begins and falls free through its step; on the layer
it slept through it and woke only with the holds after it. `tools/dev/physcall/probes/cloth-wake.cpp` (a 3 by 3 sheet
hung by its top row and put to sleep, then one call and a step) on the Linux and the Windows library: holding a
particle wakes the cloth whether it was free or held already, and where it is held already as well; holding it to a
shape the same; freeing a held particle wakes it, so does `addForceAtVertex` and `wakeUp`; setting speeds or places,
the flags or the external acceleration does not. The engine holds the top row again after every frame's step, which
on 2.7.3 wakes the flag before frame 1 (frame 0 is not in the record). The layer woke a cloth only when a free
particle was held.

Now every hold and every free wakes the cloth. The flags: blue 34.2 to 33.0 units, red 23.1 to 21.6; physcall as it
was.

## Cloth: the mesh data written when 2.7.3 writes it, again

The law of "Cloth: what is written into the mesh data, and when" (nothing when the cloth is made, positions, normals,
indices and counts at its first step, positions and normals after each step it moves in), taken out with the box
faces and the first collision pass because each moved a flag, is back in the layer now that the flag wakes as on
2.7.3. In frame 1 the engine's wind reads the flag's normals: zero on 2.7.3, so the wind adds nothing yet; the layer
had written them when the flag was made. The flags' first recorded frame is now 0.03 units from the reference's on
average (it was 1.2) and they first part in frame 2: blue 33.0 to 32.2 units, red 21.6 to 19.6 (on `b9a65ccf`'s merge
32.5 and 20.1); physcall as it was.

## A force given to a body put to sleep waits for its next frame awake

The Darkwalker's course parted at 3.08 s, in its first frame awake after the timer wakes it: 2.7.3 falls at 0.9 g in
it, the layer at 1 g. The game's calls on the walker, traced on both builds with the scene's simulate and fetch beside
them (temporary N and K lines in the record), are the same and all come after the frame's step: in the frame after the
script's push the stay-light force (a tenth of its weight up, `AddForceNoWake`) is given to the awake body and the
body is then put to sleep; it sleeps until the timer wakes it (after frame 83's step), and in frame 84 it is stepped
awake. `tools/dev/physcall/probes/force-keep.cpp` (a box in the air, pushed and put to sleep in one frame, woken four
frames later) and the scratch probe that makes the walker's calls, on the Linux and the Windows library: a force, an
acceleration or a torque given to a body stays with it through `putToSleep` and through the frames it sleeps, and
acts in the first frame it is stepped awake (all of that frame's substeps), then is spent; given to a body already
asleep without waking it, it is kept the same way and adds to what is kept. An impulse or a change of speed given
before `putToSleep` in the same frame is lost (the body's speed is zeroed). A watch on the body's accumulator in
`libPhysXCore.so` (it keeps the force times the inverse mass) shows it untouched by `putToSleep` and through the
frames the body sleeps, and zeroed (0x156f4) only in the frame the body is stepped awake again. The layer cleared the
frame's forces when it put a body to sleep and at the end of every frame, and dropped a force given to a sleeping body
without waking it.

Now a body that slept through every step of a frame keeps its forces for its next frame awake, `putToSleep` keeps
them, and a force or an acceleration given to a sleeping body without waking it is kept; impulses and changes of
speed are as before. physcall's `keep.*` cases (the probe's pushes as cases: a force, an acceleration, a torque, a
force at a point, an impulse, a change of speed; put to sleep after the push, before it, woken in the same frame,
pushed again while asleep) equal 2.7.3; the rest of physcall as it was. Measured, not in the layer: an impulse given to
a body asleep since an earlier frame without waking it is kept by 2.7.3 for the next frame awake as well (the layer
drops it). The Darkwalker's course is equal through its wake now and first parts at 8.25 s, where it lands
on a platform (vz -54.373 against -54.541 units a second); its furthest is 248.8 as before. The whole certificate
moves nowhere else but `deaths.G1`, 184.2 to 181.5 units.

## The ragdoll's first step, the Stealthbender's landing and the Darkwalker's platform: where they part (measured)

- The ragdoll (`ragdoll.txt` in the game, physcall's `ragdoll.*` with every body every step in a scratch probe) parts
  from 2.7.3 in its first step, on the joints' branch and on the merge alike (the game's frame 1: the cloth chain's
  `b_reaper_cloth_front_01` 3.1 units apart, the ankles 1.0 to 1.7). Made of fewer bodies, the floating ragdoll is
  equal while no two bodies that may touch overlap; what parts are two contact pairs with no joint in them, each made
  overlapping: the left upper leg's capsule and `cloth_front_01`'s box (12 and 14 cm deep), and an ankle's box made
  18 cm into the height field. Their contacts are the same on both libraries, point for point (the capsule and box:
  0.25456 0.01054 0.65377 at -0.136732 and 0.28090 0.03983 0.59630 at -0.118654, normal 0.43472 -0.89884 0.05574; the
  ankle: its four corners under the surface at -0.1408), in another order: 2.7.3 lists the capsule's deeper point
  first, with the capsule's body (made first) as the pair's first, the layer the other point first, with the box's
  body first; and the ankle's corners as the box's corner table (z the fastest, then y, then x), where the layer sorts
  them by x, z, y (`NpOrderContacts`). The push-out after them differs in the first step: the cloth box leaves with
  -0.100 0.172 0.036 (spin 0.43 0.16 0.17) on 2.7.3, with -0.041 0.085 -0.005 (0.09 0.19 -0.05) on the layer; the ankle
  with spin 2.09 -4.86 -4.60 on 2.7.3, -7.91 -5.13 -0.33 on the layer. Measured and not taken: the ankle's corners
  left in the box's table order make the ankle alone equal in its first step (spin within 0.014), and physcall's
  ragdoll cases 12 nearer and 9 further, but the game's ragdoll goes from 75.7 to 120.8 units at worst (its ankle on
  the level's terrain 1.7 units off in frame 1 where it was 1.0).
- The Stealthbender's short course: equal until it lands at 3.70 s; in frame 101, the first with all four wheels on
  the ground, wheel 2's longitudinal impulse is 6.0587 on 2.7.3 and 6.0723 on the layer while its load agrees
  (331.368 and 331.361), and the body's spin about x is -0.2272 against -0.2265; the bounce off the stops two frames
  later is 61.2 against 100.4 units a second upwards.
- The Darkwalker's course, equal through its wake now: it parts at 8.25 s, landing on a platform (vertical speed after
  the landing -54.373 on 2.7.3, -54.541 on the layer, everything else within 0.003).

## An impulse given to a sleeping body without waking it waits too

`tools/dev/physcall/probes/force-keep.cpp` with impulses and changes of speed (variants 3 and 7), on 2.7.3: given to a
body asleep since an earlier frame without waking it, an impulse or a change of speed is kept and acts once, in the
body's first step awake, also when the body is put to sleep again before it wakes; one given before `putToSleep` in the
same frame is lost, the body's speed being zeroed (as the layer had it). The layer dropped the first kind. It now keeps
the change of speed such a push makes (the linear one and the turn's, through the body's inverse inertia) and gives it
in the body's first step awake. physcall's `keep.impulse.again`, `keep.change.again` and `keep.impulse.again.slept`
equal 2.7.3; nothing else in physcall moves.

## A soft row's least damper: the tire without a load

Read in the 2.7.3 core library for Linux: where the solver prepares a 1-D row that has a spring or a damper, it takes
the damper as 1e-5 when it is less (the constant at 0x287c78 of `libPhysXCore.so.1`), before it makes the row's give
1 / (h (damper + h spring)) and its error's share h spring / (damper + h spring). A tire's row without the clamped
model is such a row, its spring made of the function's value and the load and its damper nothing: so the floor is
the whole of its damper, and a tire without a load is a row of give 1 / (1e-5 h) and no error, the push of "A tire
without a load". The suspension's row has the same floor (only a damper under 1e-5 sees it).

In the layer a soft row's damper is now no less than 1e-5: the spring's row always, and the tire's two rows, which a
tire now has in the step its load is nothing too (where its function has a stiffness, as before), with a give of
1 / (1e-5 h + h^2 k) and its offset asked back at the share h k / (1e-5 + h k). physcall against the Windows library:
445 differing cases to 437; the eight `wheelrow.*.ball.m013.roll.aside` lines are equal. Lines that part more, by the
count of what is allowed: `heavy.small.loads` and `.wheel` 2 to 5, `tire.drop.braked.wheel` and `.tracks.wheel` 1 to
4, `pair.heavy.car` 4 to 8. Each of the three parts of the rule alone (the floor on a loaded tire, the rows without a
load, the rows of a function at nothing) leaves them; together they move them in their last digits, where the tires'
rows are solved by PhysX 3.4's solver a little apart from 2.7.3's (in `rock.twisted` the inputs of step 2 are equal
to six digits and the body's yaw after it is 1.1e-3 apart: "A wheel's contacts, shape by shape").

## A wheel's contacts, shape by shape

Read in the 2.7.3 core library for Linux (gdb on probes and on physcall's `rock`, `ledge` and `tire` cases):
- A wheel's contact is taken shape by shape: for each shape its ray meets, the library measures how far down the
  wheel's axis the point lies and takes the contact only if it is nearer than every one taken before in the step. A
  contact taken on another shape than the last one taken puts the patch's place where the ray meets that shape: the
  point itself on a static shape, the point in its body's frame on another. The shape last taken is kept from step to
  step, through steps without a contact, a load or a waking body (only a new wheel has none).
- The shapes come kind by kind (plane, box, mesh, height field...), the kinds in the order their first pair with a
  wheel began in the scene, and within a kind in the order the wheel's pairs began, a pair beginning when the bounds
  first meet; pairs that begin together come those with static shapes first, wheel by wheel, then in the order the
  shapes were made. Probes of one wheel over a lower ground and a slab (both made before the body, in either order;
  a plane, a box, a mesh or a height field under a box, a mesh, a sphere, a hull, a capsule or a body): in the order
  they were made, a body's after the static shapes; a ground whose pair is older first though made after the slab;
  two wheels where the second's pairs are a box made first and a plane: the plane first, its kind's first pair being
  the first wheel's. A static capsule came after the others in either order: not followed by the layer.
- Before the solver the wheel's pass measures the offset of where the ray meets from the place in three dimensions,
  against the wheel's own skin width; past it the place is where the ray meets and nothing is held. A tire row's
  function value is the extremum where the offset along that row is something, and the value at the slip where it is
  nothing: after a slide, along a wheel that turns, and in the step a static shape's place is set (on a body the place
  comes back from the body's frame a rounding away, and the wheel at rest on 2.7.3 jitters by 1e-7, so the layer
  counts nothing only there).

So a wheel on a slab lying on a plane (`rock.twisted`: the plane made first) takes the plane, then the slab, in every
step, and has its place set again each time; a wheel climbing onto a ledge does so while the plane below is within
its ray (`ledge.high.car`: the library's records step by step match the layer's). The layer's ray now meets every
shape (PhysX 3.4's touches); PhysX 3.4's pairs of each wheel's reach (`NpScene::pairFound`, `pairLost`) give the
order (`NpWheelShape::TakeContacts`), a pair the ray meets before PhysX 3.4 has found it beginning then.

physcall against the Windows library: 437 differing cases to 435. Equal: `rock.twisted.askew`, `rock.aslant.more`;
nearer, by the count of what is allowed: `rock.twisted.askew.tire` 125 to 2, `rock.upright.twisted.tire` 124 to 71,
`rock.twisted.more` 43 to 8, `rock.aslant.more.tire` 34 to 2, `rock.upright.twisted` 16 to 5, `rock.twisted` 8 to 6,
`bump.under` 39 to 37, `bump.under.rise` 5 to 3, `heavy.small.*` 5 to 4. Further: `rock.twisted.tire` 88 to 141,
`rock.twisted.more.tire` 164 to 167, `bump.under.fast` 2 to 4. The car on twisted ground now follows 2.7.3 through its
first fifteen steps (it parted in the third): the loads, places and offsets of steps 1 and 2 are equal to six digits,
and after step 2's solve the body's yaw is 1.1e-3 apart (-0.0039953 against -0.0039908), its tires' bounds then 1e-3
apart; the standing car's reports, which flip sign from step to step, part from step 16 with that. The rows of the
tires are solved in PhysX 3.4's solver, a residual of the same size as the clamped probe's 1.2e-4 ("The clamped tire
holds its patch"): that is where these lines part.

Read and not taken: the tire row's spring is the function's value x the load x the cosine x h x (0.016 / h)^4, the
measured 6.5545e-8 standing for 0.016^4 = 6.5536e-8; with the library's constant physcall goes 432 to 435 (with the
friction circle of the next section; tire lines by one to five times what is allowed), so the measured constant stays.

## The friction circle in the clamped model too

The same pass of the 2.7.3 library brings the two values of a tire (along, at the slip along; across, at the angle)
inside the unit circle, each as a share of its function's extremum, before it looks at the friction model: the
clamped tire's bounds are the values so reduced, times the load, the cosine and h. The layer brought them inside
the circle only without the clamped model; now in both.

physcall against the Windows library: 435 differing cases to 432. Equal: `rock.twisted.more` (43 at the head before
these three laws), `rock.twisted.askew.tire`, `rock.askew.tire`, `rock.uphill.steep.tire`; `rock.twisted.more.tire` 167
to 2, `bump.vehicle` 6 to 5. Further: `rock.aslant.more.tire` 2 to 34 and `rock.aslant.more` 0 to 2, where a car
standing on a side slope rocks its rear tire's slip along between nothing and 0.0045 every other step from step 35:
with the circle the alternation runs a step later than 2.7.3's (it did before these laws too: 34 at the head);
`skid.belly.clamped.rough.held` 23 to 24, `bump.under.rise` 3 to 4. The standing car's alternation takes its phase
from the last digits the tires' rows are solved to (the 1e-3 of "A wheel's contacts, shape by shape").

The courses on these three laws (`certify-physics.py`'s scripts against the 2.7.3 references; worst units apart,
the head before them first): nearer, the Scorpion's short course 41.1 to 22.1 (it passes), on the plain of
WAR-Torlan the Scorpion 79.9 to 27.2, the SPMA 5.1 to 0.4, the Nemesis 1.5 to 0.1. Further: the Leviathan's short
course 15.5 to 32.8 (from the least damper: braked on a slope it creeps at 1.30 where 2.7.3 creeps at 0.86 by frame
130, not yet traced), and from the contacts shape by shape the Hellbender's short course 18.4 to 89.5, the Paladin's
1.8 to 22.3, the Paladin on the plain 7.0 to 162.5 and the Manta's older script 55.7 to 110.9 (its record 322.8). The
Hellbender and the Paladin on the plain follow the reference closer than before up to the frame the script gives
gas to the standing vehicle (Hellbender: 0.04 units apart at frame 190, 0.17 before; Paladin: 0.006 at frame 160,
0.74 before); there the game's throttle starts by the sign of the standing vehicle's speed (Hellbender frame 194:
the reference +0.029, the layer -0.062; Paladin frame 167: -0.011 against +0.018), as on vCTF-Sandstorm ("A tire
without a load"): the standing car's residual motion, which the tires' rows leave in PhysX 3.4's solve (B9).

## One body's pairs in 2.7.3's order, a pair that stops touching, a box sunk in a field, read and put in

What the core library and the probes showed, each part in the layer as its own commit (physcall against the Windows
library; 616 of 2,388 cases differing on `5327a458`; "further" counts the cases that move away from 2.7.3, ragdolls
counted apart, with the part of the library still missing each is traced to).

- The pairs of one body with one other actor are solved newest first, pairs made in the same step the one with the
  shape made last first ("A point on a height field, a capsule's points there, and a pair's order"): each shape now
  has the serial it was made with (`Sc::ShapeCore`), each pair the step it was made in (`Sc::ShapeInteraction`,
  handed to every contact manager it makes), and an island's contact managers of one pair of actors are put in
  that order in the places they had (`Dy::DynamicsContext`). The three balls of `rub.balls` are solved 2, 1, 0 as on
  2.7.3 (the layer's own order was 2, 0, 1); a slab under them, and a slab made after the body, kept their order.
  614 differ, `rub.balls` and `rub.balls.pose` equal, nothing further outside the ragdolls. Ragdolls whose bones
  have several shapes now solve those shapes' pairs in 2.7.3's order; their lines move both ways
  (`ragdoll.pushed.mesh` falls asleep at step 270 where no 2.7.3 run does: the waking below), and each parts from
  2.7.3 where it did (`ragdoll.fall.LeftHand` at step 5): the ragdoll's own laws.
- A pair of actors that stops touching wakes its bodies. The kick's disc (`kick.disc.*`) sleeps after 56 steps on
  2.7.3 and 25 on the layer, though both move alike to four digits all the while: its cooked hull numbers its
  vertices as 2.7.3's does (the earlier note on its rings came from a disc made with other sines), and 2.7.3's sleep
  is its energy test, as the layer's. Its body's sleep update read from the core library and traced under gdb
  (`probes/sleep-disc`): the counter is set back to 0.4 s, never lowered, by the code that handles a pair of actors
  losing its last touching pair (a body and a still actor: the body; two bodies: both) and again when that pair is
  let go. The disc rocks off the wall at steps 7, 21 and 33, 2.7.3 makes no contact there and the counter starts
  again each time; the layer makes contacts out to its contact offset, so its pair never stopped touching. 2.7.3
  makes contacts only where shapes touch (`probes/gap-touch`: a box, hull, ball or capsule 0.0005 above a plane,
  box, hull or height field has none on 2.7.3; the layer's within 0.002). After each step the layer now finds the
  pairs of actors that touched (a contact at or inside touching) the step before and not in this one, and gives
  their bodies 0.4 s again, waking a sleeping one; two bodies that fell asleep together have no lost pair. 614
  differ: the disc settles in 56 steps, as on 2.7.3, at the same place; `kick.disc.e0.hard` 474 to 473; nothing
  further outside the ragdolls (`ragdoll.pushed.mesh` sleeps no more, 500 to 17; the others move both ways and part
  where they did).
- A box sunk whole in a height field (`stack.terrain.pressed`: a light box pressed under the surface, then pushed out):
  2.7.3's records at the push-out step (`probes/pressed-one` under gdb) are eight points, all its corners, the top
  ones too, in the order of its corners by x, then y, then z; the layer's older box contacts left out every corner
  whose own normal points up, and took four. With all the corners under the surface (`Gu::legacyContactBoxHeightfield`)
  in that order (`NpOrderContacts`), the speed kept after the push-out step is 2.7.3's (1.547 against 0.566), and
  `reach.terrain.box.out0` (B4's 1.512 against 0.554) is equal too: one corner order, the final pass then the same.
  611 differ, `stack.terrain.pressed`, `.pressed.off` and `reach.terrain.box.out0` equal, nothing further outside the
  ragdolls (bones with a box on the field: they move both ways and part where they did, `ragdoll.fall.LeftHand` at
  step 5).
- The pairs of different actors: 2.7.3 solves the kicked box's pair with the wall before its pair with the ground,
  both made when the box was (`probes/kick-box` under gdb: the wall's record first, the wall's shape made after the
  ground's). Solving an island's pairs newest first throughout, those of one pair of actors kept together where its
  newest pair stands (`Dy::DynamicsContext`, in place of keeping each pair of actors' places): 606 differ,
  `kick.box.e3`, `.e7`, `.e10`, `strike.ground.rough` and `.bouncy` equal, `kick.box.e0` 169 to 19,
  `report.wall.patch` 3 to 1 and `.force` 2 to 1; nothing further, the ragdolls unmoved.
- A hull's points: the kicked disc, its settling now equal, still parted at the kick's first step (2.7.3 lets it
  move freely: it rests against the wall a hair apart and has no contact there; the layer's contacts within its
  contact offset held it) and at the strike (2.7.3's record is all sixteen corners of the disc's face pressed into
  the wall, in the face's order, in runs of four; PhysX 3.4's polygon clipper kept four or five of them). A hull's
  contacts apart are let go (`NpHullTouchOnly`; for pairs without a hull, letting them go took 23 to 40 cases further:
  those generators' contacts at touching are not 2.7.3's to the last digit) and the clipper keeps every point
  (`GuContactPolygonPolygon.cpp`, no reduction): 599 differ, `kick.disc.e0`, `.e0.hard`, `.e3.hard`, `.e7`,
  `.e7.hard`, `.e10` and `.e10.hard` equal, `kick.disc.e3` 127 to 27; nothing further, the ragdolls unmoved.
All five together: 616 to 599 of 2,388 differ. Against `cdfd17e1` only the nine `skid.*` lines are further (the
wheels' loads at steps 0 and 1); merged with the wheels branch (its head `5d440d0b`, in a branch that was not kept)
they are equal or within one time what is allowed, and nothing is further than on that branch alone (432 differ
there, 252 merged). Still parting: `kick.box.e0` (19) and `kick.disc.e3` (27) at step 3, the step after the strike,
where 2.7.3's patches hold three points and the layer's four (a corner 0.004 to 0.007 inside, left out by 2.7.3).
The certificate's calls part: 250 in motion, 4 in reports, 216 by five times, 345 recorded (361 on `5327a458`),
no recorded bound passed; `strike.*` and `rubpoint.*` cover nothing now and are struck from
`tools/dev/physics-recorded.txt`.

## A box on a plane, made afresh at its corners on or under it: read from 2.7.3, put in

- The kick's box (`kick.box.e0`) parted at step 3, the step after it struck the wall: 2.7.3's record with the ground
  holds three corners where the layer's held four. The fourth lay 0.0012 above the plane, inside the layer's contact
  distance (0.002). `probes/lift` (a box lying on a plane, no gravity or friction, tipped about one bottom edge so the
  other leaves the plane in one step, 2.7.3's records read under gdb): 2.7.3 has two contacts the next step, the
  edge left on the plane, for a lifted edge from a ten-millionth to 0.04 above, whether the box slid 0.05 in the step
  or not at all, and all four for a box set exactly on the plane. A box's contacts with a plane are made again every
  step at the corners on or under it. The layer's held the lifted edge two ways: its plane-box generator reaches out
  to the contact distance, and PhysX 3.4's contact cache handed the pair last step's four corners again when the box
  had moved less than a hundredth (their separations brought up to date, the lifted ones above the plane). A cooked
  hull of the same corners keeps its four on 2.7.3 up to 0.024 above: the cooker grows it by the skin (0.025), so its
  corners are still under the plane there; touching only, as `NpHullTouchOnly` has it.
- Put in (`Gu::contactPlaneBox`, `g_CanUseContactCache`): the corners on or under the plane, to a millionth, made
  every step without the cache. Exactly "on or under" left the layer's corners of a box set on the plane (and of the
  turned box of `strike.ground.*`) a few ten-millionths above in its arithmetic, and 29 cases further; a
  ten-millionth still 7. Without the cache alone 594 differ, with the touching rule alone 622 (40 further).
  590 of 2,388 differ (599 on `25dfa185`): `kick.box.e0`, `rub.face`, `.rough`, `.held`, `.held.pose`, `.pushed`,
  `.pushed.hard`, `report.wall.patch`, `.force` and `stack.set.ten` equal, five nearer; `pair.debris.debris` and
  `pair.gib.gib` unmoved. Further: `skid.clamped.smooth.rest` (0 to 1), `skid.soft.smooth.few.wheel` (14 to 15),
  `skid.belly.clamped.rough.body` (45 to 46), `skid.belly.soft.rough.held` (426 to 427): the cars' bodies on the plane,
  whose wheels' loads at steps 0 and 1 are the wheels branch's (equal on the merge, "One body's pairs in 2.7.3's
  order"); the plane ragdolls move both ways and part where they did (`ragdoll.fall.plane` at step 10, its bodies at
  5; it now sleeps at step 190 where 2.7.3 does not).
- Clipping a box's face against the other box's without the contact distance (2.7.3's clipped point at the wall's
  edge, the layer's 0.002 past it) on top of this: nothing further, three nearer (`kick.box.e3`, `.e7`, `.e10` to
  0.00001), `kick.box.e0` 0.0033 to 0.0037; not put in.

## A ragdoll's thigh made into its cloth's box: the order of the two points, read from 2.7.3, put in

- The integration branch found the game's ragdoll parting in its first step at two pairs made overlapping (its LOG,
  "where they part"); one of them, the left thigh's capsule and `cloth_front_01`'s box 0.137 and 0.119 deep.
  `probes/ragpair` makes those two bodies of physcall's ragdoll alone, without joints: the box leaves at
  (-0.100, 0.172, 0.036) on 2.7.3 and (-0.041, 0.085, -0.005) on the layer, whichever body is made first. 2.7.3's
  record of the step (under gdb): one patch of two points, the capsule's body first, each point's push-out
  0.8 of its depth beyond the two skins a step; the speed kept is what the final pass leaves of it, and two coupled
  points solved one after the other leave more or less of it by their order. 2.7.3 takes the deeper point first;
  the layer left the pair in PhysX 3.4's order, since its rule for a capsule on a box (the capsule's points from the
  other end of its axis, physcall `depen`) held only where the capsule's body was the newer.
- Put in (`NpOrderContacts`): a capsule whose body was made before the box's has its points along its axis from the
  end the axis points to. The pair alone is equal (box 0.17220 against 0.17220, spin to 0.00001). physcall: 590
  differ, nothing outside the ragdolls moves; the ragdolls 41 lines nearer, 34 further, 14 parting earlier
  (`ragdoll.float.*` from step 10 where they parted at 20 to 50, `ragdoll.pushed.mesh` 15 to 10): the floating
  ragdoll joins the pair to joints, and 2.7.3 makes the capsule's body (the older) the pair's first where the layer
  has the box's, still missing. The game's ragdoll (`ragdoll.txt`, against a reference made again under wine,
  equal to the cached one): the hips 25.2 to 20.1 units at worst, any body 61.5 to 46.6 (the reference from itself
  16.4 and 30.1).
- The other pair, an ankle's box made 0.18 into the height field: its corners in the box's table order (z fastest,
  then y, then x) are this branch's since "One body's pairs in 2.7.3's order" (a box on a field by x, then y, then
  z); the ankle alone is equal in its first step (spin 2.074 -4.869 -4.593 against 2.088 -4.856 -4.599).

## What the contact laws of 2.7.3 cost a step

The game built at `347f97fb` (before the friction, field-record, pair-order, waking and hull-point laws) and at
`25dfa185` (with them), each scene run three times on each, the two taking turns (`NXCOMPAT_TIMING=1`: the physics'
own time a step, the mean of each run's 600-step lines; head against base):
the Stealthbender's course on WAR-Torlan 0.159 against 0.170 ms (0.93); `debris.txt` 0.764 against 0.799 (0.96);
`deaths.txt` 0.809 against 0.841 (0.96); sixteen ragdolls (`speed-ragdolls.txt`) 1.096 against 1.127 (0.97); a
twelve-player bot match on WAR-Torlan (`census.txt`) 0.468 against 0.460 (1.02, the two matches going their own
ways). The contacts shown to the layer cost less than before in every scene (0.018 against 0.030 ms in `deaths`).
The page's build, physcall's 2,388 cases under node: 0.1151 against 0.1118 ms a step (1.03; three runs each, 0.0014
apart at most), the solver's part 0.1006 against 0.0973, not traced to one law. Nothing was made cheaper: no scene
of the game is slower by more than its own spread; the game itself on the page was not measured.

## A hull made inside a box, and the gib that 2.7.3 throws at its making (measured, not closed)

- The spawn-tagged deaths script (a reference made under wine with the gibs tagged at their making): the head gib
  (`UTGib_HumanHead_0`, a hull) leaves its first frame at -221 units a second with a spin of 28.6 on 2.7.3 and with
  nothing but its own throw on the layer. In the layer's first step it touches a chunk's box at 0.051 (the two
  skins) and a bone's hull at 0.012; its pair with the torso's box body is found and makes no contact.
- `probes/hullinbox` (a hull, or a box, made inside a dynamic box, no gravity): both libraries make contacts and push
  the inner body out by 0.8 of the depth beyond the two skins in a step, shared by the inverse masses (0.1167 of
  0.14 for a body a fifth of the other's mass), the kept speed nil after the final pass. They differ only where two
  axes are equally deep: 2.7.3 took the box's x where the layer took its z, and at the very middle +z where the layer
  took -z. A hull deep inside a box does get its contact on the layer; what keeps the head gib from the torso's box
  is still to be found.

## A body's step: PhysX 2.7 does not normalise a turn

Read in the 2.7.3 core library for Linux (`libPhysXCore.so.1`: the function at 0x1cda1a, found by a watchpoint on a
body's quaternion while the twisted car of `rock.twisted` steps). After the solver's passes before the positions move:
- the centre moves by h v, each component rounded once from the x87's extended precision;
- the body turns by the closed form of its angular velocity's step: with W = |w|, k = sin(hW/2) / W and c = cos(hW/2),
  the new quaternion is (k w, 0) x q + c q, worked in extended precision, with c and k w.x rounded to floats where the
  library stores them and the part c q.x + k w.x q.w of x rounded too;
- the result is stored as it comes: the library does not normalise a body's quaternion in a step. On `rock.twisted`
  its length squared is 1 + 1.4e-7 at step 10, 1 + 4.7e-7 at 40, 1 + 1.6e-6 at 330. (A body switch bounds the step's
  angle to 1.5705 instead; otherwise a speed is taken as no more than 1e18.)

PhysX 3.4 makes the same closed form in floats and then normalises it. A body that has turned by a few ten-thousandths
of a radian so gets w = 1 where 2.7.3 has 0.99999988, and a point turned by that quaternion lies 3.7e-7 of its
distance further from the centre. On the twisted ground of `rock.twisted` the wheels' points after the first step were
7e-7 off, 0.15 % of the tires' patch offsets in step 2: that was the whole of the 1.1e-3 apart in the yaw after step 2
("A wheel's contacts, shape by shape"). The tires' rows themselves are solved as 2.7.3 solves them: the library's own
rows of that step fed to its row solver (`disasm/rowmodel.py`) with the layer's offsets put in give the layer's
velocities to seven digits, and with the library's own the library's. With the library's quaternion the layer's ray
meets the ground at the library's points to the last digit.

The layer now steps a body as the library does (`DyBodyCoreIntegrator`, a marked change). The twisted car's points in
step 2 are the library's to the last digit or two, the yaw after it 2e-5 apart, and the car follows the library within
1e-6 for ten steps; from the eleventh a few units in the last place of the tires' offsets (the wheel ray's distance,
PhysX 3.4's float solver) decide, by 4 %, how far the tires' small bounds are used, and from step 15 the library's own
builds part there too (the Windows DLLs, the Linux library, the Linux library nudged).

physcall against the Windows library: 432 differing cases to 434. Nearer, by the count of what is allowed:
`rock.twisted.tire` 141 to 51, `rock.twisted` 6 to 3, `rock.braked.tire` and `rock.upright.tire` 9 to 1,
`rock.downhill.tire` 3 to 1, `pair.car.car.aside` 53 to 34, `ragdoll.pushed.mesh` 500 to 16 and twelve other ragdoll
lines. Further: `ragdoll.fall.plane` 9 to 100 (the moment the ragdoll falls asleep: step 225 against the library's
305, where it did not sleep at all before), nine more ragdoll lines by one to 33, `heavy.small.loads` and `.wheel`,
`tire.drop.braked.wheel`, `.tracks.wheel`, `pair.car.car` by one, `tire.side.strong.wheel` and
`rock.uphill.steep.tire` 0 to 1 (a load's fourth digit, a standing car's report); against the Linux library three
wheel lines go 0 to 5 by 0.01 in a load of 981 (the last digit printed). These are rounding where 2.7.3 and the layer
still compute apart: the joints' rows and the contacts in PhysX 3.4's float solver against 2.7.3's extended precision,
the wheel ray's distance (a hair above the top and back, a unit in the last place).

The courses (`certify-physics.py`, references as before): the Leviathan's short course 32.8 to 3.1 units and on the
plain 29.6 to 1.1; the Paladin on the plain 162.5 to 28.3 (it passes; it still starts from its stand a frame after the
reference, at frame 168); the Stealthbender's short course 21.7 to 13.1; the Manta's older script 110.9 to 86.9 (its
record 322.8), the Darkwalker's 92.9 to 89.4; the ragdoll started a tenth of a unit away now lies 1.4 units from
itself at the hips (10.9). Further: the Scorpion on the plain 27.2 to 82.3 (within 2 % of its way: it lands at frame
103 apart as before, the hull's strike, and starts from the stand a frame early), the gibs of `deaths.G1` 51.7 to
120.9 (within E5's record), a life ring of `stranded.K4` 85.9 to 86.1 (its record 86.0: the rebound off the wall, B2),
the swung props `carbonfire.K0` 825 to 900 and `K1` 931 to 715 (both past E3's 787 before). The Hellbender's short
course stays 89.5: it parts at its landing, frame 103, where the hull strikes the ground (the wheels' loads are equal
to four digits the frame before); the Stealthbender on the plain stays 82.9, its hull's strike at frame 103 too.

## The order PhysX 2.7 goes over a body's wheels in

Read in the 2.7.3 library for Linux (the order of the calls of the wheel's pass, 0x11a02a, under gdb on `perch`,
`steep`, `rock`): the library does not go over the wheels whose ray meets something in the order they were made, but
kind of shape by kind of shape, in the kinds' order of "A wheel's contacts, shape by shape", a wheel coming with the
first kind its ray meets, and within a kind in the order the wheels were made. A car whose front wheels stand on a
ledge higher than their reach to the ground below (`perch.high`, a box) and whose rear wheels then come down on the
ground (a plane, whose first pair with a wheel began later) has its front wheels gone over first: when the rear wheels
stand anew and make every spring of the body again ("A body's wheel rows, newest first"), the rear springs are made
last and solved first. Wheels on two kinds where each ray meets the first kind too (`steep`: the ground under a slab;
`rock.twisted`: the plane under the slab) and wheels that land one by one on one kind (`rock.askew`: steps 1, 2, 4
and 7) are gone over in the order they were made.

The layer goes over them so (`NpWheelRowsBuild`, the first kind of `TakeContacts`). physcall against the Windows
library: 434 differing cases to 428; equal: `perch.high.front.load`, `.axis.front.load`, `.stiff.front.load`,
`.axis.speed`, `.stiff.speed`, `perch.higher.front.load` (their landing step equal to the last digit printed),
`stand.left.slab.loads`. Further: `perch.mid.front.load` 0 to 2 times what is allowed: there the ledge is 0.2 high,
the front wheels' rays end 0.07 above the ground below it, and the library still goes over the rear wheels first,
as if the front wheels met the ground's kind too; how far below a ray's end the library counts a wheel's pair with a
plane is not read yet.

## Tiny numbers: the step without flush-to-zero

From "A body's step" on, two physcall lines printed otherwise natively than on the page: `upright.pair.hard` and
`.soft`, step 3, the first body's turning speed about z, -0.00000 on the page and 0.00000 natively. Printed in full
at every step of the integrator, both builds agree to the last bit until that body's first turn, whose speed about z
comes out of the solver as 0x1.871e76p-117 natively and 0x1.871e6ap-117 on the page: a body that has turned by a
hair keeps quaternion parts near 1e-37 now that the turn is no longer normalised, and the solver's products of them
fall below the smallest normal float. PhysX 3.4 runs its step and its scene queries with the SSE unit flushing such
numbers to zero (flush-to-zero and denormals-are-zero, `SIMDGuard`) on x86 only; WebAssembly has no such mode and
keeps them, as 2.7.3's x87 code does.

The guard now leaves both off on every system (`PsUnixFPU`, `PsWindowsFPU`; cooking's guard on Windows too, which
asked for denormals-are-zero). Every one of physcall's 2,388 cases prints the same natively and on the page, the
two upright lines as the page printed them; against the Windows library nothing else moves (428 cases differ, as
before). Natively the whole of physcall takes 10.70 s without the flush and 10.69 s with it.

## Cloth: the step's contacts, a held particle and the boxes near a particle, read from 2.7.3

Read in `libPhysXCore.so` (2.7.3 for Linux) with gdb on `tools/dev/physcall/probes/flag-drop.cpp` (the CTF flag made
from the cloth script's record, beside its pole, its top row held after each frame as the game holds it, the wind
from the normals the cloth writes), each part in the layer as its own commit.

- The step's order (breakpoints on the contact routine 0x12fa3c, the edges 0x126108 and the putting back onto the
  planes 0x12181a; the iterations run through 0x131ef8: the edges, 0x131896, the planes): the contacts are found
  once, then each iteration solves the edges and afterwards puts every particle behind its plane onto it; nothing is
  put out before the first iteration's edges. The layer put the particles out in the first pass too; now it only finds
  the contacts there, the other shapes pushing out from the second pass on. The flag's first substep in the probe
  equals 2.7.3 (mean 3e-6, worst 1e-5; 5.7e-4 and 8.4e-4 before); physcall `cloth.dropped` 27 to 23 times what is
  allowed, `.bending` 39 to 28; the flags in the game (`cloth.txt`, the particle furthest apart): blue 32.2 to 31.4
  units, red 19.6 to 19.9, further by 0.3 and still parting at frame 2 (the layer's flag keeps the pole for a substep
  2.7.3 leaves it out of, and holds its top row otherwise: the next two laws).
- A particle held to a global position (the flag's top row): 2.7.3 moves it in the step as a free particle, by its
  speed and the step's gravity, and the first iteration's edges see it there (`gdbjc` watch on particle 140: 3.097499
  at the first edges, its free place; 3.135127, its hold, from the second); after the step its speed is how far it
  moved ((hold - start) / dt: -0.266, 0, 1.381, where the layer gave 0). The layer put a held particle on its hold
  before the first edges and gave it no speed; now as 2.7.3. The probe's flag, frames 2 and 4: mean 6.9e-4 to
  1.4e-4 and 8.2e-4 to 1.9e-4; physcall's cloth cases as they were; the game's flags: blue 31.4 to 31.7, further by
  0.3 (still parting at frame 2: the pole that the next law leaves out of a substep), red 19.9 to 19.8.
- The shapes a cloth may touch: before each step it gathers them (0x1246aa, from 0x146f38 for every cloth) by the
  scene's bounds query with the union of its particles' bounds where they are and of where the last step left them
  bound to go (each place moved by its speed for a step, written at the step's end); a shape is gathered when its
  bounds come within 0.05 of that union, whatever the cloth's thickness and the skin widths (`probes/cloth-gap.cpp`
  under gdb: a still triangle beside a box is gathered at 0.05 and not at 0.0501 for thicknesses 0 to 0.2 and skin
  widths 0.001 to 0.05), and every pass of the step uses that list. Of the gathered shapes, one tests a particle when
  its move, grown by half the thickness and 0.01, meets the shape's bounds (0x13d892). A box then, in its frame and
  grown by half the thickness (0x13d180): a particle that was strictly inside gets the face nearest to where it was;
  otherwise one that was within 0.01 of the box gets the plane through the box's point nearest to where it was,
  facing it (none when it was on the box), the nearest box first (0x1394f6); and a move that enters the box (the
  latest entry of its three slabs no later than the earliest exit, from 0 to before 1) gets the face it enters by,
  which wins over a near box, the earliest entry of all boxes first (0x1393c4). Every plane lies 0.0001 further out.
  `probes/cloth-face.cpp` on 2.7.3: a particle 0.005 beyond a box's edge in both axes, moved past the corner without
  entering, is put onto the corner's 45-degree plane (1.025071, 0.575071), so at 0.0099 from the corner, not at
  0.0101. On the flag a particle left on the pole's face (0.0501 past its bounds) and moving out takes the pole out of
  the next substep's gather, where 2.7.3 lets the edges draw it 0.012 inside the pole. The layer now gathers, tests
  and takes the planes so (`NpCloth::Collide`, `Ahead`). The probe's flag over 8 frames: mean 1.7e-3 to 7.4e-5,
  worst 2.0e-2 to 6.6e-4; physcall `cloth.dropped` 23 to 11 times what is allowed, `.bending` 28 to 19; the game's
  flags first further apart than 0.001 at frames 9 and 13 (2 before), the blue flag 31.7 to 22.5 units (within 25).
  The red one 19.8 to 28.1: in frame 17 its particle 24 ends 0.0098 from the pole's grown face on the layer, 0.0111 on
  2.7.3, across the 0.01 a near box reaches, and in frame 18 the layer holds it on the face where 2.7.3's passes the
  corner. Without the wind the probe's flag stays within 4e-5 of 2.7.3 over 8 frames; with it, the normals the wind
  is taken along (area-weighted on both: rebuilt from 2.7.3's places they agree to 3.5e-5) amplify the cloth's last
  digits, which 2.7.3 computes in the x87's extended precision and the layer in floats (still missing).

## The merged tree: where the Stealthbender, the Darkwalker, the ragdoll and the wall's box part (measured)

The contacts (`3407d239`) and the wheels (`6f3b2d0f`) merged into the joints' branch; traced with a temporary
engine patch on both builds (every contact pair the library reports with the followed vehicle, each point's place,
depth and the pair's summed force; on the layer each wheel's rows and the body after every substep).
- The Stealthbender's short course (4.7 units at worst now): in frame 103, its second substep, the hull's box meets the
  height field at the same four points on both libraries, at the same depths (front 0.049 and 0.012, rear 0.207 and
  0.010); the summed normal forces agree at the front (2249 and 2262, 3914 and 3923) and part at the rear: 5453 on
  2.7.3, 6705 on the layer for the corner 0.207 deep (+23 %), 789 and 830 for the other. The extra push, 23 N s, is
  the frame's whole difference (vz 61.2 against 100.7 units a second after it). The wheels' loads agree to 0.4 % in
  frames 100 to 104 and no stop row acts on the layer in them: the deep corner's push-out on a height field
  (B4), not the wheels.
- The Darkwalker's older course (225.4 at worst) first parts at frame 94, standing on its hover wheel just landed:
  2.7.3 keeps the body exactly still and reports the tire's lateral impulse as its bound at a slip angle of pi/2
  (-19.786 = 0.7 x load x step); the layer's tire rows leave it 4e-4 a second of drift (slip angle -0.786, lateral
  +22.44, along 0.111). In frame 225 the walker meets the platforms' undersides alike (vz -54.373 on both, the
  forces 6685 and 20110 on both). In frame 226 it meets a blocking volume (a hull against its box): 2.7.3 makes one
  point, touching; the layer two, one 0.0026 apart, and the next substep's push is (1.52, -2.40) against 2.7.3's
  (7.50, -11.81).
- The ragdoll (any body 123.4, the hips 62.1): its first frame parts as on each branch: the cloth chain's first body
  2.97 units (the contacts' head 1.98, the joints' 3.06), the left ankle 1.70 (1.69 on the contacts' head). The worst
  after it is the ragdoll's own spread: runs of the contacts' head whose first frames agree to 0.03 end 59.3 to 84.0
  apart from the reference.
- `report.wall` (a box slid into a wall turned 30 degrees) parts in the merged tree only: the box sinks 0.06 into the
  plane before its first contact (both libraries), and in the step after, its first on the plane with four corners
  deep, the layer's speed across is 0.007 where 2.7.3's is 0.114; the contacts' head alone follows 2.7.3 there and
  the step before differs by 2e-6 only. The merged tree without the wheels' integrator (`b6eaf5aa` and `6f3b2d0f`
  taken out) follows 2.7.3 in that step to 1e-6, with the same contacts (four corners, the same places and depths on
  both libraries): the integrator's part, in a box landing 0.04 to 0.06 deep; what in it turns 2e-6 into 0.1 is not
  found yet.

## The ragdoll's first step, report.wall's step 7 and the locked pair: where they part (measured)

- physcall's ragdoll (`probes/rag.cpp` in the scratch, every body after step 1): with no two bodies colliding, the
  merged tree follows 2.7.3 in the first step to 1e-4 rad/s floating and 5e-3 falling onto the field; the contacts'
  head alone has the left forearm 13.6 rad/s apart there (made outside its elbow's limits, no contact on it), which the
  joints' laws close. With the bodies colliding, the first step parts by up to 5.8 rad/s on the cloth chain (the
  contacts' head 13.6): of the 30 pairs made overlapping, 19 get other points on the layer, nearly all two boxes of
  the cloth chain or a leg's capsule and a box. The deepest two points of each pair agree; the shallower ones differ,
  and the layer adds points apart (0.0002 to 0.002), which 2.7.3 never makes (the box-box generator's part).
- `report.wall`, step 7 (the box's second step on the plane): the integrator is 2.7.3's for a box too (0x1cda1a
  never normalises the turn; its other square root clamps a step's turn to 1.5705 rad when a flag of the body is set,
  1e18 rad/s otherwise). With the solver's rows traced in the merged tree, with and without the wheels' integrator,
  the first three passes of the box's contacts with the plane agree to 2e-7; the fourth, the patch friction at the
  end of the position passes, leaves the body's speed across -0.069 with it and +0.078 without (2.7.3 follows the
  latter): the friction pass turns the step before's 2e-7 into 0.15.
- `lock.fixed.mixed.pair` (two free bodies held by a joint with every axis locked, the forearm made turned 30
  degrees): on 2.7.3 (`gdb`, the solver bodies watched) the three angular rows come first, each moving the upper arm
  and then the forearm, then the three linear rows; after the first pass the upper arm's speed is (-0.2247, -0.1184,
  0.0454) on 2.7.3 and (-0.1692, -0.1823, 0.0765) on the layer, momentum kept on both. The layer's rows are not yet
  traced one by one (its trace prints after a joint's whole set of rows).

## A joint locked in every axis holds the second body's centre of mass (read in the 2.7.3 library)

`lock.fixed.mixed.pair` (an upper arm and a forearm on a D6 joint with all six axes locked, the forearm turned 30
degrees about the elbow, both free) was 1 time past what physcall allows. Its first step on 2.7.3, every solver row
dumped at the two row loops of the core library (the angular one at 0x1d3c52, the linear one at 0x1d2556):
- The three angular rows are PhysX 3.4's for a locked frame: their axes are the rows of the relative turn's
  derivative (`computeJacobianAxes`, twice as long) and their errors twice the relative quaternion's imaginary part;
  each row takes 0.7 of its error back over the step. They agree with the layer's.
- The three linear rows do not: their first is along (-0.207, 0.954, -0.219), 0.062 of error, where the layer's
  anchors coincide (no error). The rows act at the forearm's centre of mass (no arm on the forearm) and turn the upper
  arm about the place that centre would have if the forearm sat as the joint frames say.
- The high-level D6 joint does this (`libPhysXCore` 0x78edc, run whenever the joint's description changes): first an
  angular axis limited to nothing (the limit's value and spring both 0; for the twist both ends) becomes locked; then,
  when all six axes are locked and both actors are given, it keeps a second pair of anchors for the low-level joint:
  the second actor's at its centre of mass, the first's moved by the same step, carried from the second's joint frame
  into the first's (0x79779 sets the flag, 0x78a68 hands these anchors on instead of the given ones). The given
  anchors stay what the joint reports.

The layer makes the joint's frames so when it builds them (`NpD6Joint::Apply`). Both bodies' speed and spin after
the first step now equal 2.7.3's to 1e-6 with 1, 2 and 8 iterations; with the forearm's centre of mass moved off its
origin too (`tools/dev/physcall/probes/lock-fixed.cpp`), where the actor's origin taken instead parts by 0.03. physcall
`lock.fixed.mixed.pair` equal (0.0328 to 0.0065 at worst); no other case moves (205 to 204 of 2,441 differ).

The same routine makes such a zero angular limit a lock for the joint's rows too; the layer counts it so for the
anchors only. The game never asks for one: `UnPhysConstraint.cpp` locks an axis whose limit is under
`RB_MinAngleToLockDOF` itself, and no physcall case has one.

## The jointed stack on terrain and the wall's box: where their first steps part (measured)

- `stack.terrain.jointed` (a light box on the terrain's height field, a heavy ball on a limited joint above it) first
  parts in step 5, the box's first step resting 0.05 deep in the field (2.7.3's rows dumped at the core library's row
  loops; the layer's with a temporary print in each row). Both libraries solve, in every pass, the joint's three
  linear rows and then the box's four corners on the field, one point at a time, x before z. The joint rows agree to
  1e-6 (both bodies after them). The corners do not: the same points, depths (0.0495, 0.0524, 0.0455, 0.0484) and
  order, but the first pass's normal impulses are 0.028469, 0.028243, 0.028779, 0.028352 on 2.7.3 and 0.028291,
  0.027504, 0.029080, 0.028913 on the layer (0.6 to 2.6 %), from equal velocities: the row of a box corner sunk in a
  height field (its response or its push-out), the contacts' part. The library run with any part in float moves the
  case at most 2 times what is allowed at step 56; the layer is 10 times off there.
- `report.wall` (a box slid at 6 into a wall turned 30 degrees) first parts in step 6, its first on the plane, by
  rounding (the turn 1.2e-7 apart, the speed 3.5e-7 of itself). In step 7 the box's face on the plane has the same four
  corners on both libraries, at the same depths and in the same order, and the patch takes two of them as its
  friction anchors by 2.7.3's rule (the first two, then a point further from the first than the two are apart replaces
  the second): the face is a square, so the third corner's distance from the first and the second's are equal, and
  the rounding decides. On 2.7.3's points the squares are 0.99999988 against 0.99999994 (in floats; 0.99999992 against
  1.00000000 in extended precision): the anchors are the second and third corners. On the layer's points, 2e-7 off,
  they are 1.00000000 against 0.99999994: the first and the fourth, and the box's speed across after the step is 0.007
  where 2.7.3's is 0.114. The library itself moves the case so with its integrator in float (`report.wall.force` 55.3
  apart at step 26, as on the layer) or its dynamics in float (`.event` and `.patch` at step 38). Taken in double, the
  anchors' distances follow 2.7.3 here (`report.wall.event` and `.patch` equal) but five other cases move away
  (`depen.box.0.2.iter*`, `ragdoll.fall.LeftForeArm`, `report.slide.force`): not taken. The floor, amplified.
- The red flag (28.1 units at worst, the blue 22.5 within its 25): its first frame is 0.0011 units from the
  reference's at its worst particle (2.2e-5 in the library's units, a float step at 128), and it grows through the
  wind's normals to 0.16 in frame 17, where particle 24 ends either side of the 0.01 a near box reaches (above,
  "Cloth: the step's contacts"). `probes/flag-drop.cpp` (the game's flag mesh, its wind, pole and holds) is 7.4e-5
  apart on average, 6.6e-4 at worst after 8 frames; 2.7.3 itself, run with its cloth cooker in float
  (`NxCookClothMesh`, `libNxCooking` 0x44faa, the x87 at 24 bits; the step alone at 24 bits leaves the cloth as it
  is), moves 7.3e-4 and 3.7e-3 from its own: the cooked mesh's numbers carry the library's precision.

`report.wall`'s three cases and the red flag are the first lines of `tools/dev/physics-floor.txt`, the precision
floor, which the certificate prints in a section of its own with their numbers.

## Cloth: the friction of a particle that met a shape, read in the 2.7.3 library

2.7.3 reads a cloth's friction in one place of its step (gdb, a read watch on the low-level cloth's copy of it, the
`cloth-box` probe): the routine at `libPhysXCore` 0x1278a0, which the cloth's step calls once, after the move has
become the speed and after the damping (0x1210a6). For each particle not held and marked as having met a shape in
the step (flag 0x4 of the particle's record, the shape kept beside it), with the shape's speed at the particle taken
away first (static shapes: none): the speed into the shape along the contact's normal goes (what leaves it is kept),
and the speed along the shape keeps the share 1 - friction. A box's plane for the step marks the particle whether or
not a pass put it back onto it. The impulse it takes, times the particle's mass, is kept for the shape.

The layer had slowed a particle pushed out in the step before along that push's normal at the start of the next
step, keeping its speed into the shape; the held-back variant before acted after the push but before the damping and
on pushed particles only. Now the step does as the library: after the damping, on every free particle with a box's
plane for the step or a push out of another shape, along that normal. physcall `cloth.dropped` 11 times what is
allowed to equal, `.dropped.bending` 19 to equal; nothing else moves. The shape's own speed is not taken away yet: no
case has cloth on a moving shape.

## The jointed stacks on a plane: where they part (measured)

`stack.jointed.ten` (a light box on a plane, a ball of 0.5 on a limited joint above it; `.fifty` the same with 2.5)
first parts in step 4, the box's landing: its spin about z 0.48131487 on 2.7.3, 0.48132187 on the layer (1.5e-5 of
itself), from the same state after step 3 (`probes/tstack2.cpp` in the scratch, `TS_PLANE=1 TS_HEAVY=0.5`). Both
libraries solve, in each of the 8 passes and the pass after the move, the joint's three linear rows (along y, z, x:
its frame's axes, the anchors together) and then the four corners on the plane, x before z, friction none (the
material's is 0). The corners' coefficients agree to rounding (the effective mass 0.0117785642 on 2.7.3, 0.0117785614
and 0.0117785595 on the layer; the error 0.0138110444 against 0.0138110407), and each corner's impulse after each pass
agrees within 3.7e-7 of itself through all nine passes. The box's spin is what the four nearly equal impulses (0.083
to 0.086) leave over: a few float steps of each make the 1.5e-5. The box then tumbles, the two stay 6e-5 apart, and in
step 39 it lands on four corners on both libraries (two before, on both), which carries it to 2e-3. No rule differs
in these steps; the library's own float runs move the case by 1e-4 only, within what is allowed. `.fifty` parts in
the same landing (5.6e-6 after step 4), its rows traced the same way equal within 5.4e-7 of each impulse; it grows at
steps 18 and 64. Both are on the floor list: a row-by-row trace showing every row equal to rounding at the first
parting counts as the floor's evidence.

## A capsule on a box: PhysX 2.7's own contacts, read from its core library

- PhysX 2.7.3's generator for a capsule and a box (its contact table's entry, read from the core library): it touches
  only, a contact needing the capsule's segment to come within the radius of the box (no contact distance). Apart,
  the normal runs from the box's nearest point to the segment's; then each of the box's twelve edges in its own
  order (the corners numbered with z changing fastest, then y, then x), each lengthened by a hundredth at both
  ends, is met by the plane through it along the normal, and a meeting strictly inside the edge and nearer than the
  radius gives the point on the edge, apart by its distance less the radius; then each end of the segment is cast
  at the box against the normal and kept if nearer than the radius. Overlapping (the segment in the box), the axis
  of least depth among the box's faces and the segment across its edges, the first kept on equal depths, turned to
  point from the box to the segment's middle, is the normal, the edges are met as above against it, each point as
  deep as the radius plus its distance, and the ends again. It does not stop at two points, adds no point at the
  middle when it finds none, and repeats a point where two edges meet. Its segment starts at the end the capsule's
  axis points away from. PhysX 3.4's casts the ends first, stops at two, takes its edges and contacts its own way
  and reaches out to the contact distance; `Gu::contactCapsuleBox27` is 2.7's, and the layer's order rule for a
  capsule on a box (`NpOrderContacts`) is taken out: the generator's order is 2.7.3's.
- `probes/ragposes` (scratch: physcall's ragdoll made at 2.7.3's poses after its first step, still, each library's
  contacts of one step): the ten capsule-box pairs equal to five digits and in order, but one where 2.7.3 has one
  point and the layer the same point twice (an edge met at a shared corner; the x87's arithmetic).
- physcall: 590 differ as before; nothing outside the ragdolls moves (`depen.capsule.*.box` and
  `contacts.capsule.box.*` stay equal through the end the segment starts from). The ragdolls: 36 lines nearer, 43
  further, first partings 5 earlier and 7 later; `ragdoll.float.LeftLeg` still parts at step 10. The game's ragdoll
  (`ragdoll.txt` against its reference): the hips 20.1 to 22.8 units at worst, any body 46.6 to 59.6 (the reference
  from itself 16.4 and 30.1). Traced: in the floating ragdoll's first step at 2.7.3's poses every pair but eight of
  two boxes is now equal; its largest differences there are the left forearm's spin, 13.6 apart with no contact on
  that body (an elbow made out of its limits: the joints), and the cloth's boxes (two boxes, next). The game's
  ragdoll parts in its first frame before and after (the left ankle 1.69 units, its box made into the terrain; the
  cloth's boxes 1.7): what moves follows those.

## Two boxes: clipped without the contact distance, their depths in long arithmetic

- PhysX 2.7.3's box-box generator (read from its core library) is the one PhysX 3.4 grew from, but it clips one box
  against the other's face exactly: a corner counts only under the face's plane and inside its sides, an edge only
  where it crosses a side or the plane at or under it. PhysX 3.4 widens the face and its plane by the contact
  distance, which keeps corners just outside (contacts apart by a few thousandths) in place of the crossings 2.7.3
  makes. The layer now clips with none (`generateContacts` is given no contact distance; the separating test still
  reaches it).
- Its six face depths are summed in the x87's long arithmetic and rounded once, and the least taken with the first
  kept on equal ones: two depths equal there (a box in a box as deep along x as along z, probes/hullinbox) come out
  unequal by a last bit in PhysX 3.4's float sums, which took z. The layer takes the depths again in double
  (`overlap27`); hullinbox's box in a box is equal at both places tried (x at 0.15 from the middle, +z at the
  middle).
- At 2.7.3's poses after the floating ragdoll's first step (probes/ragposes) nine of its seventeen pairs of boxes
  are now equal to five digits; the other eight are cloth boxes lying nearly flat on each other, where the two
  faces are equally deep but for the last bits of each library's own arithmetic of the poses, and 2.7.3 clips
  against the other box's face: exchanging the two boxes makes exactly those eight equal and the nine unequal; the
  boxes' making order does not tell them apart (measured both ways). Not put in.
- physcall: 590 differ; `pair.car.car` 88 to 86 and `report.stack.first.force` 74 to 72 times what is allowed
  (its first parting step 18 to 19); `pair.hover.car` 297 to 298, after its parting at step 70, which stays. The
  ragdolls 36 lines nearer, 28 further, first partings 2 earlier and 2 later. The game's ragdoll: the hips 22.8 to
  19.2 units at worst, any body 59.6 as before.

## The head gib, two courses' first partings and B13's reports (measured, not closed)

- The head gib and the torso's box: both shapes' poses, sizes, masses and speeds at the gibs' first step, as the layer
  had them (a temporary diagnostic in its pair filter), made again on both libraries (a probe of two bodies): no
  contact on either, at that step or the next; the head's pair with a chunk's box gives the same contacts on both to
  five digits. The head's 221 units a second on 2.7.3 does not come from that pair as the layer made it: every gib's
  first record differs already (the torso 1185, 62, 13 against 1194, 49, 78), so the gibs start otherwise there.
- hullinbox's hull in a box: 2.7.3's box as a hull lists its faces as PhysX 3.4's does (-z, +x, +z, -x, +y, -y), skips
  the faces turned from the other's centre as PhysX 3.4 does, keeps the first of equal depths, and takes the hull's
  faces over the box's only when strictly less deep: the same rules. That it takes +x at 0.15 and +z at the middle
  where the layer takes -z comes from the last bits of its x87 projections (and at the middle from which faces the
  centre's offset leaves), as with two boxes. Not put in.
- The older Manta (`manta.txt`) parts at frame 57, not 88 (the course measure begins at 3.2 s): the upward speed after
  the woken Manta's first frame, 2.714 on the reference against -20.466; its hover wheels leave the ground in that
  frame on both, and no shape of it touches anything before frame 70: the wheels' last push, not a contact.
- The Cicada (`cicada.txt`) parts at frame 56, when it wakes: seven boxes of one body lie 0.59 deep in the terrain,
  across two of its components (two height fields), some on a slope (normals 0.07 off the vertical). It is pushed up
  as far on both (150.83 against 150.82) but not alike sideways (18.3, 15.4 against -9.8, -2.0 units a second); a
  probe needs the terrain's samples there.
- B13: `report.stack.force` parts at step 18 in the summed normal force's x part only (-0.196 on both 2.7.3 builds
  against -0.118; the z part -1.258 against -1.259): the box landed on the other turns about the vertical otherwise;
  the two boxes exchanged change nothing there. `report.slide.force` at step 8: -195.08 on 2.7.3 for Windows, -179.04
  on 2.7.3 for Linux, the layer -188.54 between them (once what is allowed).

## A box deep under a plane: six corners in 2.7.3's order (its kept speed measured, not closed)

- 2.7.3's plane-box generator (read from its core library) takes the corners with x, then y, then z, each from minus
  to plus, one on or under the plane touching, and stops at six. Its records (under gdb) for a box sunk to its top
  (0.2) or wholly (0.4) hold six rows: the four bottom corners and the two top ones at the lower x, solved in runs of
  four with the last run first (the two bottom corners at the higher x, then the first four). The layer made all
  eight and ordered them x, z, y; it now makes the six and orders them as that record.
- physcall: `depen.box.0.2.iter1` 4 to 1 times what is allowed, `.iter2` 10 to 1, `.iter4` 3 to 2, `.iter8` and
  `.iter16` 2 to 1 (equal to 2.7.3 for Linux to the fifth digit in both steps; the two 2.7.3 builds differ in the
  spin), `depen.box.0.4.iter4` 303 to 302; `depen.box.0.4.iter1` 331 to 906 and `.iter2` 301 to 350.
- The box sunk wholly keeps 4.148 upward on the layer, 4.753 on 2.7.3 (the same before): 2.7.3's last pass is one
  more pass over the same rows, from the impulses the main passes left, with every push-out target set to nothing
  (a corner apart beyond the two skins keeps its target) and the friction targets to nothing. With four equal rows
  both keep 0.247 of the push-out speed; with six rows of two depths 2.7.3 keeps 0.283, the layer 0.247: the main
  passes leave the impulses otherwise among rows of unequal targets. Open; the spin of `depen.box.0.4.*` follows it.

## A box deep under a plane: the generator's order is enough (the kept speed closed)

- Handed to the layer in 2.7.3's generator order (x, then y, then z) and not regrouped, the six corners give 2.7.3's
  first step exactly at both depths (the box sunk wholly: upward 4.75309, spin -0.79535, -0.53989, 8.41813 against
  8.41814; sunk to its top: 1.77778, -1.60090, -0.41087, 4.81041): the layer's runs of four (one patch for the first
  four, one for the other two) then solve as 2.7.3's record does. A sequential model of the normal rows alone
  (scratch `simdepen.py`: eight main passes with the push-out, one with it set to nothing, from the impulses left)
  gives 4.7531 in that order and 4.1481 with the two top corners solved first, the layer's value before.
- physcall: 590 to 582 differ; `depen.box.0.4.iter2`, `.iter8`, `.iter16`, `depen.box.0.2.iter8`, `.iter16` and
  `reach.plane.box.out2`, `.out10`, `.out30` equal; `depen.box.0.4.iter1` 906 to 6, `.iter4` 302 to 1,
  `depen.box.0.2.iter4` 2. `depen.box.0.2.iter1` 1 to 7 and `.iter2` 1 to 14 (4 and 10 before this round): equal to
  2.7.3 for Windows in the first step, apart in the second, where the box stands tipped on four corners and rubs at
  the anchors its first step left: 2.7.3 keeps one patch of six with two anchors, the layer two patches.

## Two boxes: the second box's faces clipped without the contact distance too

- The box-box generator clips one box against the face of least depth. The layer gave no contact distance only when
  that face was the first box's; on the second box's three faces it still widened the face and its plane, keeping
  corners just outside as contacts and making an edge's crossing of a side twice, a hair apart and at no depth.
  Under gdb at 2.7.3's choice of axis (scratch `gdb15/bbsel.gdb`), every one of the floating ragdoll's seventeen
  pairs of boxes comes in the other order there, so where the layer clipped against the second box's face 2.7.3
  clipped against its first, exactly. All six faces are clipped without it now.
- The floating ragdoll's first step (scratch `probes/ragfloat`, both libraries' reports): every pair of boxes has
  2.7.3's points, as many and in its order (the cloth's 13-14 eight on both, 20-21 five, 11-12 five, 18-19 five).
  In 13-14 four edge crossings stand 6e-5 to 8e-4 from 2.7.3's: the clipped box's corners in the face's frame differ
  by 2 to 10 units in the last place (2.7.3 turns them in the x87's long arithmetic, PhysX 3.4 in floats), and the
  crossing of an edge 9e-6 from parallel to the face's side magnifies that. Not put in.
- physcall: 582 differ as before; nearer `pair.hover.car` 298 to 284 times what is allowed, `kick.box.e3`, `.e7`,
  `.e10` (0.0027 to 1e-5) and `overlap.wall.deep.*` (to nothing), nothing else outside the ragdolls further. The
  ragdolls: 31 lines nearer, 46 further, their summed times allowed 3328 to 3068; first partings 4 later, 2 earlier.

## A ball on a hull: its contact at the ball's deepest point

- PhysX 2.7.3 reports a ball's contact with a hull at the ball's own deepest point, its centre less its radius along
  the normal, at every depth tried (`contacts.ball.hull.0.03`, `.0.1`, both steps); PhysX 3.4 puts it on the hull's
  face, 0.055 and 0.125 from there (and 0.002 off the face in the second step). The layer moves it onto the ball
  (`NpBallOnHull`); the normal and the depth are untouched, so a ball's push is as before and only its friction's
  lever and the report change.
- physcall: 582 to 580 differ (`contacts.ball.hull.0.03` and `.0.1` equal), nothing else moves.

## A square box's anchors, a capsule level in a field, the kicked disc, two game partings (measured, not closed)

- `depen.box.0.2.iter1`: the layer's first step is 2.7.3 for Windows' to the printed digit, and 2.7.3 for Linux made
  at that state (scratch `probes/depen-from`: the box made at a pose and speeds given in hex on both libraries) gives
  Windows' second step exactly (upward 2.00279; the layer 1.98292). From that state 2.7.3 anchors the patch at the
  corners (-x, -z) and (+x, +z), the layer at (+x, -z) and (-x, +z) (gdb on 2.7.3, a print on the layer): the anchors
  are the first two points, then whichever is farther, and the second point's distance from the first and the
  third's (the box's two edges) are both 1 in exact terms; from the layer's corners they come out 1.0000001201 and
  1.0000000455, from 2.7.3's the other way round. 2.7.3 measures them in the x87's long arithmetic against the kept
  one stored in a float (read from its core library); the layer doing the same in double follows 2.7.3 for Linux,
  not Windows, and moves seven cases away: not kept. A box 0.49 or 0.51 wide (no tie) is equal on both for three
  steps at one and two passes. `.iter2` and `.iter4` part at the same tie; 2.7.3 with its x87 at 24 bits gives
  `.iter2`'s line exactly as the layer does.
- `depen.capsule.0.2.field` and `.across.0.2.field` (59 times what is allowed): the first step is equal; in the
  second, the capsule lies level 0.08 deep along the field's grid lines and 2.7.3 makes four points (three at its
  middle, one at an end, two with normals 0.01 off the vertical) where the layer makes eleven (each end twice, the
  middle seven times). 2.7.3's records then give no impulse at all (every point already leaves faster than its
  target); the layer's points at the end that barely moves push it, and the turn about x goes from -4.404 to -4.305
  where 2.7.3 keeps it. 2.7.3's capsule-field generator (its contact table's entry for the pair) is not read yet.
- `kick.disc.e3` (27): resting against the wall before the kick, the disc stands 1e-5 elsewhere on the layer; in the
  kick's first step 2.7.3 has no contact with the wall, the layer seventeen 3e-5 to 1e-4 deep, and the step parts by
  0.015 across the wall. 2.7.3 cooked at 24 bits moves the case too.
- `tow.wall.inside` (8): the board's speed parts at step 15, before it reaches the wall (0.3353 against 0.3352, the
  tow's limit); its push-out at step 83 follows from a board 5e-4 elsewhere.
- Reports: leaving the points apart out of every pair's report (2.7.3 makes none) moves `report.slide.event` away
  (0 to 100 times what is allowed) and nothing nearer: not kept. The Darkwalker's second point against
  BlockingVolume_807 (a hull pair, 0.0026 apart) is in the layer's report only, its solver already lets it go; the
  next substep's push (1.52, -2.40 against 7.50, -11.81) comes from the same two points at the same depths on both.
- The Stealthbender's deep corner (frame 103: 6705 on the layer against 5453): a box landing on a flat field with one
  corner 0.207 deep (scratch `probes/deepcorner`, at 0, 2 and 8.9 a second, restitution 0 and 0.3) gets the same push
  on both libraries to five digits. In the game 2.7.3 reports that corner in one pair with the two rear wheels'
  contacts; what parts it there (the wheels, the slope) is not found.

## A box on a height field: its points at its corners themselves

- `stack.terrain.jointed`, step 5 (the foot box 0.05 deep at four corners, its joint's rows equal to 1e-6 on both
  libraries): 2.7.3's record for each corner holds the corner itself as the step finds the box (its lever from the
  centre is the turned corner to 1e-7), and its row's mass comes from that lever (0.0118506 for the first corner).
  The layer kept PhysX 3.4's four points, which stood 2 to 4 millimetres off the corners (-0.0021, 0.0038, 0.0010
  for the first), too far for the corner test to know them: the mass 0.0117643 (0.7 % less), the first pass's
  impulses 0.6 to 2.6 % apart. Each of a box's contacts on a field now stands at its nearest corner (within a quarter
  of the box's least half extent; a corner once): the four masses are 2.7.3's to seven digits and the first pass's
  impulses agree to 1e-4 (0.028472 against 0.028469).
- physcall: 580 differ as before; nearer `rubtip.terrain.tipped` and `.rough`, `depen.box.0.06.field`,
  `stack.terrain.fifty` (within what is allowed) and `stack.terrain.jointed` 72 to 71 times what is allowed: it now
  parts a step later, at step 6, in the ball's speed above the foot (-1.2752 against -1.2638). The ragdolls: 11
  lines nearer, 8 further, their summed times allowed 3068 to 3007, first partings unchanged.

## The ragdoll's first step on the tree with the contacts' box laws (measured)

With the contacts' head `128c524c` merged (two boxes clipped against either face, a ball on a hull at its deepest
point, a box on a field at its corners), physcall's ragdoll (`probes/rag.cpp` in the scratch) still parts in its first
step where bodies collide: up to 5.7 rad/s on bodies 4, 5, 11, 12, 18 and 19 floating, 7.3 falling. With collisions
off the same step equals 2.7.3 within 1e-3: the joints' rows agree, the colliding pairs do not. Not the floor: a rule
of the overlapping bodies' contacts is still missing.

## An island's joints and pairs in one list (read from 2.7.3, put in)

- PhysX 2.7.3 solves an island's constraints in one sequence (its solver's stream, traced record by record under
  gdb after each record of each pass): it goes over the island's bodies in the order they were made, and under
  each body puts first the joints of which it is the first made moving body (the newest first), then its contact
  pairs; a pair stands under the first made of its moving bodies, a pair with a static shape under its moving
  body. The island's walk takes two lists from each body (core library: the joints' list, then the contacts' list
  of the body's node), and a contact pair joins the head of its body's list when the broad phase reports it.
- What the broad phase reports first therefore comes last. Pairs found as shapes enter the broad phase (a shape's
  first step in it) come in the order of the other shape's highest point in z, the lowest highest point first in the
  body's list; pairs found between shapes already in it come the shape made last first, and before those of the same
  step found as a shape entered (`tools/dev/physcall/probes/pair-list.cpp`: a box with partners above, below and
  beside it, statics above and below, a plane along z and one along y, partners made late, moved in, or made in the
  step; a plane's bounds are a million units out except below its surface, so a plane along y stands last and one
  along z first). Equal highest points: the shape made last first in some scenes, first made in others (a scene with
  far bodies along z); not modelled.
- PhysX 3.4 solved joints and contacts in partitions: joints in their order, contacts in the first partition both
  bodies left free, and a body's static contacts after all its others. The layer now orders an island's
  constraints as that list (`orderAsOneList` in DyDynamics.cpp, from the step a pair was made, whether a shape
  entered the broad phase then, and both shapes' highest z then, kept from the pair's making) and places each
  constraint after every one its moving bodies had before it, however many partitions that takes
  (DyConstraintPartition.cpp).
- physcall's floating ragdoll (scratch `probes/rag.cpp`, 2.7.3 for Linux): every constraint of every pass of the
  first step equal on both libraries to 3e-5 (both bodies' speeds after each record; 5.7 rad/s apart after the
  step before). With gravity on a field or a plane the first seven passes are equal (1.4e-4) and the last,
  with friction, parts at the pair of the right thigh's capsule and a cloth box (bodies 2 and 5): the capsule's
  end is the nearest point to the box's edge, so the edge's plane passes through the end exactly and whether the
  edge meets the segment there is the sign of a rounding (-7e-18 in double): 2.7.3 makes one point, the layer the
  same point twice, and the friction of the two parts by 0.015 (0.18 rad/s on body 5 after the step).
- physcall: 192 to 185 differ; nearer `pair.car.heavy` (36 to 0 times what is allowed), `pair.heavy.car` (8 to 0),
  `bump.board.equal`, `bump.vehicle` (to 0), `pair.hover.car` (47 to 2), `pair.car.car` (16 to 1), `.aside` (12 to
  6), `bump.vehicle.slow` (12 to 7); nothing outside the ragdolls further. The ragdoll lines' first partings
  summed 1,865 to 4,335 steps (51 later, 9 earlier).

## A box's corners on a plane

- PhysX 2.7.3's plane-box generator gives a box's corners on or under a plane with x, then y, then z from minus to
  plus (z changing fastest), whichever face of the box lies on the plane. The layer kept that order for more than
  four corners only and sorted four or fewer by x, z, y, which is the same only for a box lying on a face of its y
  axis: the ragdoll's ankle boxes (lying on a face of x) had their second and third corners exchanged, 4.2 rad/s
  apart after the first step on a plane. The generator's order is kept now at any count.
- physcall: 185 to 180 differ; `stack.jointed.ten` and `.fifty` equal (they were on the floor list: their foot box
  lies on a face of x), `wheelon.dominated`, `.dominated.light`, `.equal` equal; nothing further.

## The floor's candidates on the merged tree (measured)

- On the tree with one list per island (`4664d0b6`), physcall printed to the bit against 2.7.3 for Linux (the wheels
  part's `hp` way): `pair.car.car`, `.aside` and `pair.hover.car` first differ at step 60 (a float step or two:
  -0.181299105 against -0.181298986), where each car still stands alone on the ground and its wheel rows are its only
  constraints on both libraries (2.7.3's records under gdb, the layer's list); with the library's own 24-bit runs
  moving them (the wheels part's lists) they go on the floor list. `report.slide.force`: the same four points, normal
  and depth on both through step 8, the force's first difference a float step at step 6, and at step 8 the two 2.7.3
  builds 16 apart with the layer between them: on the list.
- `depen.capsule.back.0.2.field` is not: in its second step 2.7.3 makes five points, two with normals 0.023 and 0.011
  off the vertical, the layer twelve, all vertical (scratch `r11/probes/depcap.cpp`): 2.7.3's capsule-field generator
  is still to be read.
- The wheels part's floor cases (its `hp/class-ok2.txt`): `bump.board.equal`, `bump.vehicle`, `rock.aslant`,
  `tire.big.roll.wheel` and `tire.side.fast.wheel` are equal on the merged tree; the other 28 first differ there by a
  float step or two at their step (the `rock.*` cases at step 5 now, step 1 on the wheels' head) and go on the list.

## A point on a height field pushes along its frame's first axis; a pose's turn from its matrix

Read in the 2.7.3 core library for Linux under gdb (a watch on the reported normal of a box on a turned field led to
the field record's builder, 0x220f2e, and its frame routine, 0x220e40; `tools/dev/physcall/probes/field-normal`,
`field-drift`, `quat-conv`; our words):
- A contact point on a height field is kept as a frame, four floats: the shortest turn taking x onto the normal (from
  the moving body into the field). Its angle is the arc sine of the length of the normal's y and z (that length
  taken no larger than 1; the float pi less it when the normal's x is negative); no turn above 0.9999 in x, a half
  turn about y below -0.9999. The solver pushes along the frame's first axis and rubs along the other two; the
  report gives the first axis as the patch normal. A normal a rounding short of unit length near the y-z plane so
  comes out tilted: the first axis is (sqrt(1 - y^2 - z^2), y, z). A field whose pose turns its height axis to z
  (the ragdoll's terrain) has the world normal (-0, -3.4e-8, -0.99999994): tilted 3.45e-4 along its rows, and a box
  resting on it without friction drifts that way (`field-drift`: 2.7.3 and the layer to six digits).
- An actor's pose matrix becomes its quaternion by the largest diagonal term (the trace when it is not negative) in
  the x87's long arithmetic, rounded once to floats; createActor keeps that, setGlobalPose makes it unit in the long
  arithmetic and rounds again (2,000 random turns bit for bit each, a shape's local pose as an actor's). PhysX 3.4
  normalised every given pose in floats: the turned field's quaternion came out one unit in the last place larger,
  its normal longer than one and untilted.

The layer now takes a pose's turn as setGlobalPose does (`N2PRot`; PhysX 3.4 keeps a given pose as it is, the layer
normalises the turns it composes itself, a capsule's, a plane's, a wheel's ray, as PhysX 3.4 did), and the field
point's frame in the solver and the report (`PxFieldFrame27.h`: double arithmetic, the half angle from square roots,
bit for bit with 2.7.3's frame over 200,000 normals in a model). createActor's own rounding (one unit in the last place
apart in 14 of the ragdoll's 35 bodies) is not taken: with it the floating ragdoll's first step parts by 2 %, a
difference in the layer's joints still to find.
- The turned field's reported normal is 2.7.3's to the bit in x and z (y -6.0e-8 against -3.4e-8: the field's
  normal is turned in floats); the frictionless box's drift 0.499734998 on both.
- physcall 180 to 180 differ; the rag probe's first step nearer: floating 2.5e-4 to 5e-5, pushed on the field
  0.0122 to under 1e-3 (pass 8 of fall and fallplane unchanged: the pair 2-5 edge tie). Further: six ragdoll lines
  part earlier (`pushed`, `.LeftHand`, `pushed.plane.Head`, `.LeftAnkle`, `.LeftLeg`, `.RightForeArm`; the plane
  ones by the bodies' starting turns alone), four later; `depen.capsule.across.0.1.field` 1 to 3 times what is
  allowed (its largest difference 0.326 to 0.006): its points come from the capsule-field generator still to be
  read (2.7.3 four points, the layer two pairs), its spin now from the capsule's turn by a rounding.

## The falling ragdoll's first step: the edge tie is what is left

- With the field's frame in, the falling ragdoll's first step on the field and on the plane, traced record by record
  on both libraries (each pair's points taken as one record), is equal through pass 7 to 9e-5. Pass 8, the friction
  pass, parts at the pair of bodies 2 and 5: the capsule's end is the nearest point to the box's edge 0 at d3 = -7e-18,
  whose sign rounding decides (2.7.3 one point, the layer two); body 5 then 0.54424, 2.35574 against 0.53603,
  2.36264. The library at 24 bits moves these cases, so the 21 differing `ragdoll.fall` and `ragdoll.fall.plane`
  lines go on the floor list.

## A box or a hull on a hull: only the points at or under the surface

- 2.7.3's generators for a box or a hull against a hull (a blocking volume) make points only where the one reaches
  the other's surface or under it (`tools/dev/physcall/probes/edge-wall`: a tall box's edge leaning on a wall, its top
  end 0.007 in and its bottom end out by 0.0002 to 0.00255: one point; in by 0.0002: two; both ends out by up to two
  thousandths: none; the same with the skin at 0.001, 0.025 and 0.05, for a box or a hull on a hull or a hull on a
  box). PhysX 3.4 keeps the points within its contact distance too: the Darkwalker's body against a blocking volume
  in frame 226 got its far corner, 0.00255 out, as a second point that 2.7.3 does not make.
- The layer now drops a box's or a hull's points on a hull that lie apart (`PxcContact.cpp`, `dropApart27`):
  `edge-wall` as 2.7.3 in every variant; physcall 180 to 179 differ, `kick.disc.e3` (a disc kicked into a hull
  wall) equal (27 times what is allowed before), nothing further.

## Still apart after the field's frame and the hull points (measured, open)

- A body landing on Torlan's terrain on its wheels and its box (the Stealthbender at frame 103, the Paladin at 102,
  the Scorpion at 103) still parts there. `tools/dev/physcall/probes/wheel-corner` (a box and four wheel shapes
  landing tail first on a turned field) is equal on both libraries: 2.7.3 lists the wheels' points (separation 0, no
  force) in the box's pair but in their own patch (their normal straight down, the box's tilted by the field's frame),
  and the corner's push is the same with the wheels (2070.75 against 2070.83) and without (2798.91 against 2798.90).
  The game's 5,453 against 6,708 needs the game's state at the landing (not made yet).
- `tow.wall.inside` at step 85, the board's rows traced on both (2.7.3 under gdb, the layer's row trace): its joint
  rows equal in the first pass (6e-7), its box contact with the wall pushes 0.0148071 in the layer against 0.0145045
  in the first pass, then 0.012957 against 0.012967 in each later pass (as at step 83): a difference in that contact's
  row (its target, depth or point), not rounding.
- The courses after both laws (certificate on `3c4ae8f8`): the ragdoll's hips 61.0 to 24.2 and any body 122.7 to
  91.8, `deaths.body` 75.9 to 45.8, `deaths.G0` 341.3 to 204.2, `carbonfire.K1` 740.2 to 551.0, the Darkwalker 253.0
  to 245.9; further, each after a first parting that did not move: `torlan-paladin` 28.3 to 162.5 (apart from its
  landing at frame 102 on both trees), the older Manta 45.5 to 343.7 (apart at frame 71, ten units at 162 on both),
  the Cicada 945.7 to 965.1 (frame 56), `drive-stealthbender` 4.7 to 21.3 (frame 103).

## An anisotropic material's contacts (read from 2.7.3, put in)

Found from the Stealthbender's landing (`drive-stealthbender` frame 103; the Paladin's 102 and the Scorpion's 103
alike): the game's state at the landing dumped on both builds (the body, its shapes and wheels, the terrain
components under it with their samples, the materials, every call on the body; a temporary dump in the phystest
record) and rebuilt in a program run on both libraries gives 2.7.3's frame 103 on the 2.7.3 library and the layer's
on the layer: the gap is the library's. Cut down, the hull's material decides it: `PhysMat_HellbenderDriving`
(friction 0.7, FrictionV 0, direction (1, 0, 0), anisotropic; the Hellbender's and the Stealthbender's). Read in
the 2.7.3 core library (0xa6544 and 0xa68be choose the material, 0xa5e06 its coefficients and direction, 0xde5f6
builds the record, 0x1d3eec solves it), in our words:

- A contact point where either material has the anisotropic flag is a record of its own, as a height field's point
  is: its normal row and two friction rows solved together in every pass, each friction row held within its own
  static bound (past it set to its own dynamic one), not within a disc. The rows rub across and along the
  material's direction: across is that direction (in the frame of the shape the material is on, turned into the
  world) crossed with the normal, made unit; along is the normal crossed with across. Across takes the two
  materials' frictions combined, along the anisotropic one's V frictions combined with the other's.
- The anisotropic one: the first material when the second's flags are clear, the second when the first's are, else
  the one whose dynamic frictions across and along differ more (the second on a tie). The other's frictions are the
  means of its two when it is anisotropic too. A dynamic friction below 0 is 0, a V dynamic friction is held within
  0 and 1, a static friction is at least its dynamic one; the combine modes as for any pair.
- A direction within 0.01 of the normal (their cross shorter): both rows take the means of the two frictions, along
  the axes of the normal's plane space, still each on its own.

`tools/dev/physcall/probes/aniso-slide` (a box sliding on a plane and on a flat field turned as UT3's terrain, at
0, 45 and 90 degrees, its direction turned with the box, V friction 0 and 0.3, the direction along the normal) gives
2.7.3's speeds on the layer within 1e-5 in every variant (2.7.3: across 0.49 of g, along 0.21, each row at its
bound). The layer (`solver/PxMaterial27.h`): each material's 2.7 values kept by PhysX 3.4's index of it; a pair
with an anisotropic material rubbed point by point (`DyDynamics`), the contacts' two materials carried with them
(`DyContactPrepShared`), the rows across and along (`DyContactPrep`), each held on its own (`DySolverConstraints`).
physcall's cases have no anisotropic material: none moves.

## A height field with a hole: its contacts an ordinary shape's (read from 2.7.3, put in)

- A height field any of whose samples carries its shape's hole material gives its contacts no triangle: 2.7.3 sets
  a pair's feature bit for a field only while the field has no hole (0xe4823 compares the field shape's hole
  material with a word that differs once a sample is a hole). Its contacts are then made as an ordinary shape's:
  patches, as on a plane (`aniso-slide` with holes in the field: equal to the box on a plane to 1e-6 on 2.7.3; the
  layer now within 4e-5 of it), and an anisotropic point on it takes the field shape's own material, its friction and its
  restitution, not the sample's (`aniso-slide` with the field shape's own material without friction: no friction).
- UT3's terrain shapes have material 0 (no friction, no restitution). The Stealthbender's rear corners land on two
  terrain components with holes: on 2.7.3 they push with the hull's restitution alone (0.1, not the ground's 0.3) and
  without friction; its front corners land on whole components and take the samples' material.
- The layer (`solver/PxMaterial27.h`): each PhysX 3.4 field made for a shape knows whether it has a hole and its
  shape's own material; such a field's pair is not rubbed point by point, and an anisotropic point on it combines
  with that material. The landing rebuilt: frame 103 up 61.024 and spin (0.1492, -0.1070, 0.0465) on the layer,
  61.057 and (0.1491, -0.1070, 0.0469) on the 2.7.3 library (61.217 and (0.1446, -0.1059, 0.0471) on the retail
  DLLs); before 100.62 and (0.4485, 0.4756, 0.0519).

## The tow board in the wall: its first parting is the limit's anchor (measured, floor)

- `tow.wall.inside` at step 85, the box's contact with the wall read in 2.7.3 (the patch record solved at 0x1d29e8,
  its rows' bias written at 0x202b97): four rows, the board's corners on the wall's face, each with the bias
  (inverse response) (1/h) 0.8 (depth + the two skins) and no target; three corners lie apart and give nothing, the
  fourth (0.0500575 deep: 5.75e-5 past the skins) pushes 0.18588 in the first pass. The layer has the same four
  rows in the same order by the same rule; its pushing corner is 6.55e-5 past the skins, from poses that have parted
  since, and pushes 0.18976 (the board's 0.0148071 against 0.0145045).
- Its first parting is step 11, the first step the tow's limit pulls: the board at rest and equal to the bit before
  it, one soft linear-limit row in eight passes, the board's speed after each pass equal to 1e-7 on both libraries,
  after the step 0.0251195394 on 2.7.3 against 0.0251194444: the limit's error is 0.11 of a 6-unit distance, and one
  float step of the anchor's place (5.5) is 4.3e-6 of it, the difference seen. 2.7.3 holds the anchor in the x87's
  long arithmetic. `tow.wall.dyn.inside` parts there with the same two speeds. Both go on the floor list.

## The courses after the anisotropic and hole laws (measured)

- The certificate on `d453f7a9` (records `.cache/px-an3` of the integration scratch): the landings of the
  Stealthbender, the Hellbender and the Scorpion as on 2.7.3 (`drive-stealthbender` 21.3 to 2.5, first a unit apart
  at frame 103 before, now at its pull-away), the older Cicada 965.1 to 108.7 (apart at its wake, frame 56, before;
  at frame 357 now), the older Manta 343.7 to 26.9 (frame 72 to 194: within what is allowed, C8's manta line struck),
  the Nightshade 495.7 to 70.8, the ragdoll's hips 24.2 to 18.0 and any body 91.8 to 54.2, the gibs of `deaths`
  and `debris.T` about halved. Moved within what is allowed: the SPMA 0.1 to 26.3 (its reference from itself 26.4;
  frame 103's landing as near as before, apart from its pull-away), two Sandstorm courses by 0.1 to 0.3 units.
- `torlan-paladin` (162.5) does not move: its landing (frame 102) rebuilt from the game's dump is 2.7.3's on the
  layer within 0.01 (the Paladin's hull is anisotropic too, but lands on its wheels); it parts at its pull-away,
  the gas at 6.0 s (frame 168): 2.7.3 takes 4.0 then 5.2 units a frame where the layer takes 0.1 then 11.4, twice
  2.7.3's acceleration from there (the wheels' part: the motor and the tire from a stand).

## A wheel's pairs begin before its pass

`perch.mid` (a car whose front wheels stand on a ledge 0.2 high, its rear wheels over the ground, every ray ending 0.07
above the ground): the 2.7.3 library goes over the rear wheels first when they land, as if the ground's kind had come
before the ledge's. The scene with the ledge's top at H, the wheel pass's calls read under gdb:
with the rays' ends 0.125 above the ground at the start the rear wheels come first, from 0.126 the front wheels. A
wheel's pair with a plane so begins from 0.125 above its ray's end, which is where the library takes a plane for near
any shape ("A plane near a shape from 0.125"), and it begins in the first step: the library finds a step's pairs in
its bounds pass before it goes over the wheels, and pairs found in one step are ordered static before moving, then by
the wheel, then by the other shape, the plane being made before the ledge.

PhysX 3.4 finds its pairs inside the step, after the layer's wheels have gone, and the layer began them at the next
step; a shape the ray met first was begun at once. At the first step the ledge, met by the front rays, so began
before the ground's pairs. Now each pair has the place of the step whose bounds pass found it (a pair PhysX 3.4 found
in the last step that step's, a shape the ray meets with no pair yet this step's), and a kind of shape has the place
of its first pair (`FWheelPairKey`). physcall against the Windows library: 428 differing cases to 427,
`perch.mid.front.load` equal; nothing else moves. The courses: the Manta's older script 86.9 to 103.5 (C8's record
322.8; the change first acts at frame 177, where the course is 11 units from the reference, parted since frame 73),
the Viper's short course 1.3 to 1.4 (it passes); every other course, the ragdoll and the world as before.

## PhysX 2.7.3's arithmetic: float, double and extended

The core library for Linux is x87 code only: it has no SSE instruction. Its step sets the x87 to extended precision
itself: simulate's step loop (0xcd926) saves the caller's control word, sets 64 bits (0x228644) for the substeps and
puts the word back after them. Outside the step (creating actors, joints and shapes, cooking, fetchResults) it computes
at the precision the process gives the x87; it stores floats. physcall's 2.7.3 build run with the x87's precision set
before `main` (a preloaded constructor, `tools/dev/physcall/probes/x87-precision.c`), which so sets the precision of
everything outside the step:
- at 53 bits (double) it prints byte for byte what it prints at 64 (extended, Linux's own);
- at 24 bits, every operation outside the step rounded to a float, 11,810 of its 74,787 lines change, and
  150 cases differ from the Windows library beyond what physcall allows (4 at its own precision): all 88 `ragdoll`
  lines (1 to 100 times what is allowed), `heavy.small.loads` and `.wheel` 3, `tire.drop.braked.wheel` and
  `.tracks.wheel` 4, twelve `rock` tire lines (`rock.aslant.more.tire` 34), `bump.vehicle`, `.vehicle.slow`, `.under`,
  `pair.car.car` and `.aside`, `hover.rest.turn.wheel2`, the `kick.disc` cases, six `depen`, five `cloth`, three
  `strike` and three `bevel` cases.
So nothing the library computes outside its step depends on more than double precision, and rounding each operation
there to a float moves these cases as far as the layer lies from the library in many of them: 136 of the 427 cases the
layer differs in are among them. Each part of the step run alone at 24 bits (the precision set on the part's entry and
put back on its return) moves many of the same 146 cases: contact generation 92, the solver 89, the free velocity 88,
the wheel pass 19. The ragdolls and most car cases move with any of 8 to 11 parts, and in a run with everything at 24
bits no single part put back to 64 brings one of them back. The joints' rows, the contacts and the wheels' rows are all solved in PhysX 3.4's float solver; making
them as the library computes them would take that solver's arithmetic in double, stored as floats. Not done: measured
and left for a decision.

What "A body's step" moved, by that measure:
- `ragdoll.fall.plane`: the ragdoll falls asleep at step 225, where the library's builds do at 305 (Windows), never
  and 235 (Linux, Linux nudged) and 330 (Linux in float precision); in float precision alone the library's
  `ragdoll.fall` falls asleep at 275 for 295, 100 times what is allowed. The ragdoll held by its joints alone
  (`ragdoll.float`, no ground) is 1 to 14 times what is allowed from the library in float precision and 4 to 125 on
  the layer: beyond the rounding, its joints' rows.
- `heavy.small.*`, `tire.drop.braked.wheel` and `.tracks.wheel`: both the layer and the library in float precision
  part from the reference at the same step (1 and 35), by the same size (a load's 0.06 in 695, a slip's 0.11 against
  0.116 and 0.104).
- `stranded.K4` (86.07 against E2's 86.0): a life ring at rest against a wall parts from the reference at frame 268,
  the rocket's blow, in its first frame of flight (146, -35, -25 against 202, 26, -11), the same before and after
  "A body's step"; the two layers come 0.01 apart only from frame 304, in the flight. The rebound off the wall (B2).
- `carbonfire.K0` (825 to 900, E3 787.4 past before): the swung prop stays within 1 to 3 units of the reference to
  frame 1568, both layers alike; at frame 1569 the reference and both layers throw it at about 1e5 units a second
  (the reference 44,977 and 83,873 along x and y, before 57,511 and 125,060, now 67,544 and 134,563), from places 0.6
  apart. The two layers part by 0.01 from frame 293 on, in the swing.

The upright cars on sloped ground (`rock.upright.askew`, `.at`, `.past`, `.twisted`, 2 to 71 times what is allowed)
part at step 5 where the same cars without the joint that keeps them upright (`rock.askew`) are equal: the joint's soft
swing limit, a row that acts from 0.025 before its limit (always, for the game's 5 degrees), which the layer runs
outside the solver ("The linear limit of a D6 joint with a spring": `NpD6Joint::StepLimits`) where 2.7.3 solves it with
the wheels' rows and the contacts.

## A body's free velocity: gravity, damping and the largest speed as PhysX 2.7 steps them

Read in the 2.7.3 core library for Linux (0x1cd870, called for every moving body before the solver's rows): the linear
velocity gets h times the body's acceleration and the angular velocity h times its angular one, each component summed
in the x87's extended precision and stored as a float; then each is multiplied by 1 - h d (d the linear or angular
damping, h d not rounded first; a velocity whose h d is 1 or more becomes 0), stored again; then a velocity whose
squared length passes the body's largest is scaled by the root of the largest over that length, the length, the
quotient and the root all in extended precision, and stored once more. Since the step runs at 64 bits ("PhysX 2.7.3's
arithmetic"), every stage is that precision whatever the program set. PhysX 3.4 computes h d, 1 - h d, h g and the
squared length in floats and stores the velocity once at the end.

The layer now steps the free velocity so (`DyBodyCoreIntegrator`, a marked change; double has every bit the extended
result keeps after the float store). `tools/dev/physcall/probes/free-velocity` (a free box, three gravities and three
dampings, turning faster than its largest angular speed of 7, 40 steps, the bits of its velocities and its centre):
the layer gave 80 of the 360 lines bit for bit, now all 360. The same box pushed by a force and a torque every step is
equal on 9 of the 360 lines: PhysX 3.4 adds the program's forces to the velocity before this step, in floats, and how
2.7.3 joins them to the acceleration is not read yet.

physcall against the Windows library: 427 differing cases to 423. Equal now: `rock.aslant.more.tire` (34 times what
is allowed), `rock.aslant.more`, `rock.twisted.more.tire`, `rock.downhill.tire`, `heavy.parked.loads` and `.wheel`,
`skid.clamped.four.wheels.wheel`; nearer: `ragdoll.fall.plane` 100 to 9, `rock.braked.damped.tire` and `.gently.tire`
2 to 1, thirteen more ragdoll lines. Further, each traced:
- twelve ragdoll lines by 1 to 27 (`ragdoll.pushed.Head` 18 to 45, `.Spine2` 13 to 19): every one parts from the library
  in its first step by far more than rounding (`ragdoll.pushed.LeftLeg` 0.544 against 0.496, the others 1e-5 to 9e-3 of
  the value): the joints' rows, a part still missing;
- `rock.aslant.tire` 2 to 79: the rear tire's stick-slip spike at step 40, where the library with only its wheel ray
  stage at 24 bits reaches the same 79; the first difference is at step 1, the lateral slip -0.0499583967 against
  -0.0499583818 (3e-7 of it);
- `tire.big.roll.wheel` 0 to 5: step 13, the load 981.455322 against 981.454895 (4e-7 of it), printed 981.46 and
  981.45; the library with any one of 16 parts at 24 bits gives the same 5;
- `tire.side.fast.wheel` 0 to 1, `.strong.wheel` 1 to 2: the slip angle of a body stopped across, 1e-5 a second left,
  at steps 7 and 8, where the library's own builds lie 0.019 apart; at step 1 the lateral impulse at its bound
  11.4450016 against 11.4449892 and the load 981.000183 against 980.998962 (1.2e-6 of each);
- `rock.aslant` 0 to 1: at step 1 the vertical speed -0.264549971 against -0.264550328 (1.3e-6 of it); the library
  with its integrator or its wheel ray stage alone at 24 bits gives the same 1;
- `pair.car.car.aside` 34 to 35: at step 1 the parked car's creep 1.79781e-6 against 1.79788e-6, its rocking at step
  19 6.63e-4 against 6.92e-4 a second, before the blow; the library with any of seven parts at 24 bits gives 51.
(The values against the 2.7.3 library for Linux, printed to the bit.) Natively the whole of physcall takes
10.64/10.82/10.67 s against 10.89/10.86/10.76, on the page 13.99/14.04/14.07 s against 14.15/14.07/14.21; the page
prints what the native build prints.

## Pushes kept while a body sleeps

The Darkwalker's older course (vCTF-Sandstorm's factory) parted from the reference at frame 84, long before its
landing: the walker, put to sleep in the air at frame 57, is woken at 84 and falls, by 0.9 of gravity on 2.7.3 and by
all of it on the layer (the custom gravity's lift of a tenth of its weight missing for one frame), and lands 1.2 units
lower and 3.8 units a second faster; from there its standing on the hover wheel differed. A log of the layer's calls
for the walker (scratch only): at frame 57 the engine gives the lift (`AddForceNoWake`, the walker seen awake) and then
puts the body to sleep; at 84 it wakes it, and the lift is not given in that frame (seen asleep).

Measured on the 2.7.3 library (`tools/dev/physcall/probes/wake-pushes`): a body keeps every push it is given until its
first step awake. A force, a torque, an acceleration or a force at a point given to a sleeping body without waking it,
or given before the body was put to sleep, acts in the first step after the body wakes, however many frames later;
three such forces in three sleeping frames act together. An impulse or a change of speed given to a sleeping body
without waking it is added in that step too; one given to an awake body changes its speed at once and is gone with
it when the body is put to sleep. The layer dropped all of these (a push not to wake a sleeping body was taken as
lost, and `putToSleep` cleared the frame's forces).

The layer now keeps them (`NpActor::AsleepLinVel`, `AsleepAngVel`; the frame's forces of a body asleep through the
frame stay for its first frame awake). The probe is equal in all its 72 lines (13 of its 18 variants differed). physcall prints the same
in every case. The Darkwalker's course now falls and lands as the reference does: equal to the printed digit from
frame 84 to the landing at 93.

## Forces and torques: accelerations summed call by call, and added to gravity's

Read in the 2.7.3 core library for Linux. A force given to a body (`addForce`, mode force; 0x1851e, the body's push
core) is turned at once into an acceleration, the force times the inverse mass, and added to the body's sum of
accelerations for the frame; the sum is stored as a float after each call, the product and the sum worked in
extended precision. An acceleration (mode acceleration) is added as it is. A torque is turned at once into an
angular acceleration with the world inverse inertia of the body's turn at the moment of the call: the library keeps
that matrix and makes it again when the body has moved since (a flag set by the step), as R diag(1/I) R^T with R
from the mass frame's quaternion (1 - 2y^2 - 2z^2 and 2xy -+ 2zw and their kin, with -2y^2 rounded to a float, the
rest from extended precision; 0x233dac makes the product, keeping some of its products as floats); each row of the
torque's product summed from the first column, added to the sum and stored. At the step (0x160b0, for every moving
body) the linear sum and gravity are added, component by component, and stored as floats: that is the acceleration
the free velocity (0x1cd870) takes, v + h a, as the angular sum is, w + h a. In that step the library keeps v's first
component in extended precision from the sum to the damping's product, and stores the other two between.

PhysX 3.4 sums the forces themselves (the layer summed a frame's forces, then gave the sum once per step), multiplies
by the inverse mass and the world inverse inertia of its own float arithmetic at each step, and adds h a to the
velocity before the step's gravity, in floats.

The layer now keeps the frame's accelerations as the library sums them (`NpActor::FrameLinAcc`, `FrameAngAcc`; the
world inverse inertia from the body's mass frame as PhysX 3.4 steps it, `PxGetBodyMassFrame`), gives them to PhysX
3.4 as accelerations, and PhysX 3.4's step adds them to gravity before its free velocity (a marked change:
`Sc::BodySim::updateForces` leaves them on the body, `bodyCoreComputeUnconstrainedVelocity` takes them). A wheel's
view of what the step adds (`NpStepGain`) takes the same sums.

`tools/dev/physcall/probes/force-accelerations` (free boxes pushed every step: a force and a torque; three forces and
two torques; accelerations; two substeps a frame; a force at a point; a turned mass frame; a local force and torque; a
heavy body turned; 40 steps each, the bits of v, w and the centre): 12 of 320 lines equal before. Now the velocities
are equal in every step of the first six kinds; the local force and torque (which the game never gives) part at step
23 by a float step; the heavy turned body parts at step 7, its mass frame already 8 float steps off the library's when
the actor is made (the creation's quaternion: `x` 0xbaf89780 against 0xbaf89788). The same box under three gravities
and dampings with one force and torque (the free velocity's probe pushed): 9 of 360 lines before, all 360 now.

physcall prints the same in every case (its few pushed bodies part first elsewhere). The courses, against the head
before: nearer the Scorpion (22.9 to 21.6), the Hellbender (89.0 to 88.9), on WAR-Torlan the Scorpion (28.1 to 27.4),
Hellbender (71.6 to 71.0), Paladin (5.6 to 5.5), Leviathan (1.4 to 1.3), the SPMA (0.3 to 0.2) and the hoverboard
(25.6 to 24.3). Further, each from a first parting the law leaves where it was (the first frame 0.01 apart, and its
size): the Leviathan's short course 17.4 to 33.0, past its 25: it lands at frame 100 falling at 532 a second, and that
landing gives -413 where the reference gives -450 (-415 before), 0.66 units apart at once (0.63 before), the landing's
blow on the hull (the step's hull strike, as the Hellbender's at 103); the Stealthbender 21.2 to 21.6 (the hull strike
at 103), the Viper 1.4 to 1.6 (frame 212), the older Manta 103.9 to 109.5 (frame 71, within its record), the older
Nightshade 62.0 to 373.1 (frame 66, within the reference's own spread of 602), the Cicada 722.8 to 723.0 (56), the
debris' tank 116.2 to 116.5 (frame 559).

## A shape's frame in the world: the wheel's axes as PhysX 2.7 makes them

Read in the 2.7.3 core library for Linux (0x9b54e: a shape's pose in the world, made again when its actor has moved
since; the wheel's ray and directions take it, 0x11553e). A shape's local turn is kept as a quaternion, made from the matrix it
was given by the trace method (the largest of the trace and the three diagonal entries picks the component found
first). Its turn in the world is the actor's quaternion times the local one, each component summed in extended
precision; the axes come from that quaternion as 1 - 2b^2 - 2c^2 and 2ab -+ 2cd, the first component of the
quaternion rounded to a float and the other three left in extended precision, the squares that stand alone
(-2y^2, -2z^2) rounded too; the place is the actor's place plus the local place turned by v (2w^2 - 1) + 2w (q x v) +
2q (q . v), each component one extended sum. A gdb record of the function's inputs and outputs (`disasm/w9/pose*.gdb`,
the probe `probes5/wpose`: a spinning body with a wheel turned 3-4-5 about x and one turned as the game turns its
wheels) fits that to the bit in every call (38 of 38, all nine axes and the place).

The layer made a wheel's frame with PhysX 3.4's quaternions: the local turn by PhysX 3.4's matrix-to-quaternion,
the product of the two in floats, the up axis as 2w^2 - 1 + 2y^2 and the others by PhysX 3.4's rotation. For a wheel
turned a quarter about x on a level body the layer's axle came out (1.00000012, -1.2e-10, -1.2e-7) and its up
(0, 1.2e-7, 1.00000012), where the library's are (1, 0, 0) and (0, 3.4e-8, 0.99999994): the Darkwalker-like walker
probe (`probes4/walker`, on a plane sloped 0.001) dropping at 6 a second sees a sideways speed of 7e-7 across its
wheel that the library never has, and two steps after it lands a lateral slip of 1.6e-4 and a sideways push of 0.195
where the library has none at all; the wheel's lengthwise pull then parts (step 3: v.y 3.02e-4 on the library,
1.66e-4 on the layer).

The layer now makes a wheel's frame so (`NpShape::WorldFrame`): its ray's start and direction, its up, axle and
forward, its bounds for the pairs. (`NxShape::getGlobalPose` is another computation in the library: the probe's
shapes as the application reads them differ from the frame the wheel uses in the last bits; it is left as it was.)
The walker probe's sideways speed is gone with the next law (a plane's normal).

physcall against the Windows library, cases nearer: `rock.aslant.tire` 79 times what is allowed to 2 (the stick-slip
spike at step 40 the free velocity's law brought, gone), `tire.big.roll.wheel` 5 to 0, `tire.brake.to.stop.wheel` 3 to
0, `tire.drop.forward.wheel` 2 to 0, `tire.side.strong.wheel` 2 to 0, `rock.aslant` 1 to 0, `tire.drop.braked.wheel`
and `.tracks.wheel` 5 to 2, `tire.drop.free.wheel` 2 to 1. Further, each traced: the cars on sloped planes
(`rock.aslant.more.tire` 0 to 34, `rock.twisted.tire` 51 to 145, `rock.braked.gently.tire` 1 to 3, `.damped.tire` 1 to
2, `rock.aslant.more` 0 to 2, `rock.downhill.tire` 0 to 2): with the axle exact the tire takes PhysX 3.4's plane normal
across, a part the next law closes (2, 0, 53, 1, 1, 0 and 1 with it); `heavy.parked.*` 0 to 1 after its 300 settling
steps, from a first parting in the settle that stays where it was (step 10, the turn about y 6.0e-10 against
6.2e-10); `heavy.small.*` 5 to 6 and `pair.car.car.aside` 35 to 53, cases the library itself moves with any one of 20
and 51 parts at float precision, their first difference unchanged (`pair.car.car.aside` at step 1, the parked car's
creep 1.79781e-6 against 1.79788e-6; its first difference past 1e-5 comes at step 36 now, 19 before). The six-wheeled
bodies' sideways creep as they land (the `heavy` settles, step 7: 1.4e-9 against the library's -2.6e-13) is gone: the
layer's is -2.6048e-13 too.

The courses (the game makes no planes, so these are this law's): nearer the Leviathan's short course 33.0 to 32.1,
the Goliath 0.5 to 0.3, on WAR-Torlan the Stealthbender 82.6 to 82.4, the Nemesis 0.1 to 0.0, the Leviathan 1.3 to 1.2.
Further, each traced: on WAR-Torlan the SPMA 0.2 to 46.4 (within its 57): it stands braked from its landing at frame
102 to the gas at 168, creeping a hundredth of a unit a second either way on both libraries, and the creep's sign at
the gas picks the game's branch: the reference +0.0012 at frame 164 and the layer -0.0095 (+0.039 before), after
which the layer's SPMA starts at 9.5 a second where the reference's starts at 0.6 (its first parting 0.01 units, at
frame 102 for 107 before, is that creep). The Scorpion 21.6 to 22.4, on WAR-Torlan the Scorpion 27.4 to 28.0, the
Hellbender 71.0 to 71.2 and the Paladin 5.5 to 5.7, the older Manta 109.5 to 112.5 and Nightshade 373.1 to 376.8 and
the debris' tank 116.5 to 116.7: each from a first parting the law leaves in place (frames 103, 103, 103, 102, 71, 66,
559).

## A plane's normal as it was given

PhysX 3.4 keeps a plane as a turn of its x axis onto the normal (`PxTransformFromPlaneEquation`), and what it reports
of a plane, a ray's hit among it, is that turn's x axis again: for the walker probe's plane sloped 0.001 the hit's
normal came out with 1.2e-7 across, where PhysX 2.7 keeps the normal it was given and reports that. With the wheel's
axle exact (the frame above), the tire's direction across the wheel took that 1.2e-7 and the falling body's speed of
6 a second gave the tire a sideways slip the library never has. A wheel that stands on a plane now takes the plane's
normal as it was given, made a unit (`NpShape::PlaneNormal`). The walker probe then has no sideways speed or turn at
all, as on the library (its x speed and its y and z turn exactly 0 in every step); it parts at step 3, open: the
lengthwise tire pull is equal (0.041239), the body's turn about x 2.08e-5 against 1.33e-4.

physcall against the Windows library: 423 differing cases to 420. Equal now: `hover.rest.slide.turn.wheel2` (5 times
what is allowed), `rock.aslant.more.tire` (34, from the frame's law above), `rock.aslant.more`; nearer:
`rock.twisted.tire` 145 to 53, `rock.braked.gently.tire` 3 to 1, `.damped.tire` 2 to 1, `rock.downhill.tire` 2 to 1,
`heavy.small.*` 6 to 5. Further, each traced: `tire.drop.free.wheel` 1 to 2 and `tire.side.fast.wheel` 1 to 2, cases the
library itself moves with one part at float precision (4 parts each), their first difference at rounding (step 18,
-0.194261581 against -0.19426167; step 1, a sideways speed of 8.7e-8 against 4.4e-8 on a column a hundred thousand
times larger); `wheelon.ghost.dominating` and `.light` 97 and 96 to 103, from the parting at step 16 that stays where
it was (the light body's height -0.1329 against -0.1193, as before: the wheels on a body with no other colliding shape,
open). The game makes no plane shapes: its courses do not move.

## A wheel's load rounded as PhysX 2.7 rounds it

Read in the 2.7.3 library for Linux (0x1144ba, the step's end for a wheel): the load is the spring row's impulse times
1 / h, where 1 / h is a float the step was given, rounded once to a float; a stop's impulse times 1 / h is then added
to it and the sum rounded once more. The layer divided the sum of the two impulses by h. It now rounds as the library
does (`NpWheelRowsRead`). It was taken once and reverted for a course it seemed to break (WAR-Torlan's Paladin, 5.6 to
162.5: the sign of its standing creep at the gas frame); on the free velocity's, the forces', the frame's and the
plane's laws that course does not move with it (5.7, first parting at frame 102 as before).

physcall against the Windows library: 420 differing cases to 422. Nearer: `rock.twisted.tire` 53 to 41 times what is
allowed, `heavy.no.target.loads` and `.wheel` 3 to 2. Further, each at the precision floor, their first difference at
rounding and where it was: `rock.aslant.more.tire` 0 to 34 and `rock.aslant.more` 0 to 2 (step 1, the slip -0.0996686444
against -0.0996686593 and the turn -0.213033333 against -0.213033378; the library with only its fetchResults' bounds
update at float precision gives the same 34 and 2), `rock.downhill.tire` 1 to 2 (step 2, -0.0275282897 against
-0.0275286343), `heavy.small.*` 5 to 6 and `pair.car.car.aside` 53 to 57 (20 and 51 float parts of the library move
them; first differences unchanged).

The courses it moves, each after a first parting it leaves in place (frame, units): nearer the older Manta 112.5 to
103.6 (71), the Scorpion 22.4 to 20.4 (103, 0.11), the Hellbender 88.9 to 88.8 (103), the older Nightshade 376.8 to
376.7 (66); further the Leviathan's short course 32.1 to 32.2 (100) and WAR-Torlan's Hellbender 71.2 to 71.5 (103).


## A step's wheel pairs, the shape they meet first

`stand.front.slab` (a car with its front wheels on a slab, its rear wheels on the ground plane; the slab, a static
actor, made before the plane) parted from the 2.7.3 library in its first step: the loads after it 1542.03, 1552.13,
1697.29, 1708.61 against the layer's 1560.91, 1570.62, 1680.17, 1691.85, the same four numbers in the other order. The
library's rows in that step, read where its solver starts (0x1d282c): the rear springs come first in the solve, so the
library made them last, and went over the front wheels (on the slab, made first) before the rear ones. With four
slabs, one under each wheel, made front left, front right, rear left, rear right, it goes over the wheels in that
order, and with one slab for both front wheels or the slab a shape of the plane's actor (made after the plane) as the
layer did. So pairs found in one step are ordered by the shape a wheel meets, in the order shapes were made, before
the wheels' own order (the layer had the wheel first: "A wheel's pairs begin before its pass"), and within the kind of
shape its ray meets first a wheel goes by its first pair of that kind, the wheels' made order deciding only between
pairs with one shape.

The layer orders them so (`FWheelPairKey`, `NpWheelShape::MeetKey`). It was taken once and reverted for the courses it
moved; on the laws since, the courses it moves part where they parted before. physcall against the Windows library:
422 differing cases to 417; equal: `stand.front.slab.loads`, `.i4.loads`, `stand.front.two.loads`,
`stand.four.slabs.loads`, `.i4.loads` (their loads equal to the printed digit); nearer: `pair.car.car.aside` 57 to 53
times what is allowed, `pair.car.debris` 292 to 291. Nothing further.

The courses: the Leviathan's short course 32.2 to 3.2, past its 25 no more, and the Scorpion 20.4 to 19.3. Further,
each traced: the Paladin's short course 1.9 to 22.1 (within its 25): it stands braked from its landing at frame 102 to
the gas at 194, creeping a few thousandths of a unit a second either way, and the creep's sign at the gas picks the
game's branch: the reference -0.00165, the layer +0.00167 (-0.00201 before), after which the layer's Paladin starts at
2.2 a second where the reference's starts at 6.2 (its first parting stays at frame 102). The Leviathan made into a
factory's Viper 25.2 to 32.3, past its record of 26.2: from its first parting at frame 29, 8.8 units at once (the
factory's push, B4), unchanged; the older Manta 103.6 to 283.1 (within its record of 322.8), from its first parting at
frame 71, unchanged; the Hellbender 88.8 to 89.5 (the hull strike at 103).
With the load's law before it, the whole set of courses moves further (the two laws' runs alone left these out):
nearer WAR-Torlan's Scorpion 28.0 to 27.5 and the debris' tank 116.7 to 116.5; further the Stealthbender 21.6 to
22.3 (the hull strike at 103), the Goliath 0.2 to 0.3 (frame 102), WAR-Torlan's Leviathan 1.2 to 1.4 (equal to the
millionth up to frame 112, then 0.0100 against 0.0094 units at frame 114: the first frame past a hundredth moves from
115 to 114 on that drift).

## The tire's patch: its place in the body's mass frame, its offset in extended precision

Read in the 2.7.3 library for Linux (0x11a02a, the wheel's pass before the solver, at 0x11d8cd and 0x11da8b): the
patch's place on a moving body is kept in the body's mass frame (the turn at 0x8c and the centre at 0x9c of the body,
not the actor's frame); when the tire lets go, the place is the contact point turned back into that frame in the x87's
precision, 2 (d (w² - 1/2) - (q x d) w + q (q . d)) with d the point less the centre, and stored as floats. In the
next pass the place is put back into the world the same way and the offset is the contact point less it, in the x87's
precision; the place's height is stored to a float on the way (the compiler keeps its other two in registers), so the
offset's height is taken from a rounded height and its two others from unrounded ones. The tire's two holds are the
offset along each of its directions, rounded once. The layer turned the place with the actor's pose and measured the
offset in floats; an offset of two millionths from a place 0.6 from the centre is a few per cent off in floats:
`ride.over`'s tires had their error 0.37 % apart in their second step. It now keeps and measures the patch as the
library does (`NpPatchPlace`, `NpPatchOffset`).

physcall against the Windows library: 417 differing cases to 418. Nearer: `rock.downhill.tire` 2 to 1 times what is
allowed, `tire.slope.stand.wheel` 1 to 0. Further, both equal after the soft rows' mass (next): `rock.twisted.more.tire`
0 to 2 and `hover.rest.slide.turn.wheel2` 0 to 5.

## A wheel's soft rows: their mass as 2.7.3 makes it

Read in the 2.7.3 library for Linux (0x1edd1a, the 1-D row's preparation, and 0x1d1660, where a row with a spring or
a damper is made soft): the row's mass is first 1 / K, stored as a float, and its bias 0.7 / K. With h k the spring
times the step and d the damper (no less than 1e-5), the share h k / (d + h k) and the give 1 / (h (d + h k)) are
handed on as floats; then q = 1 / (1 + give x mass), unrounded, multiplies the bias (after the share) and the mass,
each stored once. The layer made a suspension's mass as (1 - 1 / (1 + h K s)) / K, which is the same number, but the
difference of two numbers near 1 leaves three digits in floats: `ride.over`'s springs had 0.0250258 where the library
has 0.0250266, and its tires' loads were 3e-5 apart after a step. Both of a wheel's soft rows, the suspension and the
tire, now take their mass as the library makes it (`Thirdparty/PhysX34`, `DySolverConstraint1D.h`).

physcall against the Windows library: 418 differing cases to 416. Equal or nearer: `pair.car.car.aside` 53 to 4 times
what is allowed, `rock.aslant.more.tire` 34 to 0, `hover.rest.slide.turn.wheel2` 5 to 0, `rock.aslant.more` 2 to 0,
`rock.twisted.more.tire` 2 to 0, `heavy.small.*` 6 to 5, `rock.aslant.tire` 2 to 1, `tire.drop.free.wheel` 2 to 1.
Further by one, each traced: at the precision floor (cases the library itself moves with one part at float precision;
the first difference where it was and at rounding) `rock.braked.tire` and `rock.upright.tire` 1 to 2 (step 2,
0.00136449246 against 0.00136449165), `rock.braked.damped.tire` 1 to 2 (step 2, 0.00192086783 against 0.00192087307),
`rock.downhill.tire` 1 to 2 (step 2, -0.0275282897 against -0.0275283083), `rock.twisted.tire` 41 to 42 (step 2,
0.0197709017 against 0.0197708812), `tire.slope.stand.wheel` 0 to 1 (step 1, 11.3890886 against 11.3891449),
`tire.side.fast.wheel` 2 to 3 (step 1, a sideways speed of 8.7e-8 against -4.3e-8 on a column 1e5 larger); open,
their first parting where it was: `heavy.no.target.loads` and `.wheel` 2 to 3 (the loads after the 300 settling steps,
644.5975 against 644.4328, 644.4325 before) and `tire.drop.forward.wheel` 0 to 1 (step 18, as `tire.drop.tracks`).

## A wheel's stop acts where its spring does

`ride.over` (a small body on four wheels on a car's roof, its group over the car's) sinks its wheels into the roof by
its twelfth step, the rays then start inside the car and meet nothing, and each wheel's contact is made once more from
the step before, turned with the car since (the layer's lingering contact). The 2.7.3 library's rows in that step
(read where its solver starts, 0x1d282c): the four stops act on the car along the same turned direction and at the
same turned point as the springs (their car side's direction and arm equal to the bit), so their mass is the springs'
(22.0626, 1 / K with the springs' K). The layer gave the stop the wheel's direction and point on both bodies (mass
21.894). A stop now acts on what it stands on where that side has the contact and along its direction there, as the
spring does (`NpWheelRowsBuild`); where the contact is not made once more the two are the same as before.

physcall against the Windows library: 416 differing cases, as before. Nearer `ride.over` 795 to 782 times what is
allowed and `ride.over.light` 1000 to 984; further `pair.car.car.aside` 4 to 18, its first parting where it was (step 1
at rounding, 1.79781296e-06 against 1.7977984e-06 on a column a million times larger; the first difference past 1e-5
at step 19 as before), a case the library itself moves with one part at float precision.

## Where a wheel's ray meets a plane

`tire.drop.*` (a car dropped onto its wheels on the ground plane) parted from the 2.7.3 library in the step it landed:
the library's four springs had one error to the bit (2.96398854 / h on each side), the layer's left and right springs
two errors 5e-6 apart. PhysX 3.4 keeps a plane as a turn whose x axis is a little off the normal (the layer's plane's
normal was already the one given, "A plane's normal as it was given"), and its ray met the ground y = 0 at a height of
+1.2e-7 under the left wheels and -1.2e-7 under the right. A wheel's ray now meets a plane where the plane as it was
given is (its normal and distance; the point and the distance from the wheel's top along the ray in double precision,
`NpPlaneMeet`), and the patch's place on a plane is that point.

physcall against the Windows library: 416 differing cases to 413. Equal or nearer: `rock.twisted.tire` 42 to 13 times
what is allowed, `rock.twisted` 3 to 0, `rock.braked.damped.tire` 2 to 0, `heavy.parked.loads` and `.wheel` 1 to 0,
`tire.drop.forward.wheel` 1 to 0, `tire.side.fast.wheel` 3 to 1, `heavy.no.target.*` 3 to 2, `heavy.small.*` 5 to 4,
`rock.braked.tire` and `rock.upright.tire` 2 to 1. Further, each a case the library itself moves with one part at
float precision, its first difference where it was and at rounding: `rock.aslant.tire` 1 to 78 (step 1, -0.00583532453
against -0.00583532732; the stick-slip spike of its tire at step 40), `pair.car.car.aside` 18 to 35 (step 1),
`rock.aslant` 0 to 1 (step 1, -0.264549971 against -0.264549941), `rock.braked.gently.tire` 1 to 2 (step 2,
0.00331374235 against 0.00331373746), `rock.twisted.more.tire` 0 to 1 (step 2, 0.0382139608 against 0.0382139683).

## The sign of a wheel's sideways report

A wheel standing with no motion at all reports a sideways slip of a quarter turn and its function's value times the
load as its sideways impulse; the 2.7.3 library reports that impulse negative (to the wheel's left), the layer
reported it positive, the sign taken from the sideways speed, which is 0 (`probes/walker-slope`, from its step 10:
-19.785688 against 19.785694; physcall `rock.braked.soft.tire`). The sign is now the slip angle's, which is the
speed's wherever the speed is not 0.

physcall against the Windows library: 413 differing cases as before; `rock.braked.soft.tire` 194 to 3 times what is
allowed. Nothing further.

## A wheel's stop pushes along the ground's normal

`probes/walker-slope` (a Darkwalker-like body on one wheel whose spring acts along the wheel's axis,
NX_WF_WHEEL_AXIS_CONTACT_NORMAL, dropped onto a plane sloped 0.001) parted at step 3, the step its stop first holds:
the body's turn about x 2.08e-5 against the library's 1.33e-4. The library's rows in that step (read where its solver
starts, 0x1d282c): the spring along the wheel's axis (0, 1.858e-5, 1), the stop along the plane's normal (0, 0.001,
0.9999995), the tire's rows along the ground. The layer gave the stop the spring's direction. A wheel's stop now pushes
along the ground's normal whatever the spring's direction (`NpWheelShape::StopDir`). The probe's step 3 is then
1.32533e-4 against 1.32552e-4 (the tire's give, next sections), its sideways and vertical speeds equal to 3e-8.

physcall against the Windows library: 413 differing cases as before, every line as it was (no physcall case has a
stop and a spring along the wheel's axis on sloped ground).

## A tire row's spring as 2.7.3 makes it

Read in the 2.7.3 library for Linux (0x11a02a, the wheel's pass, from 0x11dee3): without the clamped model a tire's
row is given the spring k = (0.016 / h)^4 x stiffness factor x V x (cos x load x h), each factor rounded once to a
float as it is stored ((0.016 / h)^4 made as 1 over ((h / 0.016)^2)^2), where V is the function's extremum value if
the patch's offset along that row is not nothing and the function's value at the slip if it is; the 1-D row's
preparation then makes the give 1 / (h (1e-5 + h k)) and the offset's share h k / (1e-5 + h k). The layer had a
constant fitted to 6.5545e-8 where the library's is 0.016^4 = 6.5536e-8 (the tire's give 1.4e-4 off in
`probes/walker-slope`'s step 3), and took the extremum wherever the patch held, also across a wheel whose offset is
nothing that way (the walker's ground moves only along it: the library's row across is a tire without a load). The
layer now makes the spring, the give and the share as the library does (`NpWheelShape::TireSetup`).
`probes/walker-slope` then follows the library within 1e-6 of its turn to step 9 (1.32552115e-4 against
1.32552042e-4 at step 3), where it parted at step 3.

physcall against the Windows library: 413 differing cases to 409. Equal or nearer: `tire.drop.braked.wheel` and
`.tracks.wheel` 2 to 0 times what is allowed, `tire.side.fast.wheel` 1 to 0, `tire.slope.stand.wheel` 1 to 0,
`rock.braked.soft.tire` 3 to 2. Further: `tire.drop.free.wheel` 1 to 2, a case the library itself moves with one part
at float precision, its first difference at rounding (step 18, -0.194261581 against -0.194261551; the sideways slip
2.6e-9 against 0 in the same step: the library's left and right differ by its roundings, the layer's are alike).

## A capsule on a height field: PhysX 2.7's own generator, read from its core library

- PhysX 2.7.3's generator for a capsule and a height field (its contact table's capsule row, field column), read
  from the core library and traced under gdb (`probes/depen-cap` in the scratch): it touches only, no contact
  distance. It takes the capsule's segment from the end its axis points to. Each end first, as a ball: if its middle
  stands over the field and under the surface or within a tenth of the radius above it, one contact at the end's
  middle along the field's up, as deep as its height over the surface less the radius (none over a hole), and the
  end is done; else every cell within the radius around it gives its triangles' points under the end, strictly
  inside a triangle (a point on a triangle's edge is no one's), each within the radius a contact on the capsule
  along the way from the field to the end. Then the cells the two ends reach within the radius, row by row and
  column by column: each vertex's edge along the columns (not on the last column), its cell's diagonal and its edge
  along the rows (not on the last row) are met with the segment (2.7's own segment distance: parallel within 0.01 of
  its determinant, the meeting taken from the first segment's start or end); a meeting strictly within the radius,
  on the edge, and for the diagonal and the row edge not at either end, gives a contact on the capsule along the way
  from the edge's point, reported with the edge's first triangle that is not a hole (an edge on the field's border
  has one triangle and gives none); then the vertex itself, where the field turns there, against the segment the
  same way. A way shorter than a tenth of the radius takes the triangle's own normal instead.
- What 2.7.3 does not store it keeps in the x87's registers, at 64 bits through its step: which end of an edge a
  segment meets lying over a grid line, and whether an edge's meeting falls at its end, are decided at that
  precision. The generator keeps those values as doubles and stores floats where 2.7.3 stores them; 2.7's segment
  distance computed so is 2.7.3's own to the bit on 400 000 segments called in its library (`h16/segseg` in the
  scratch: at 53 and 64 bits none differ; in floats 21 % do, and run at 24 bits 2.7.3 itself makes 2 points for
  `contacts.capsule.field.0.03` where it makes 5).
- The field is taken in 2.7's numbering: a negative row or column scale, which the layer turns into PhysX 3.4's
  mirrored samples, is marked on the field (`PxHeightFieldFlag::eMIRRORED_ROWS_27`, `eMIRRORED_COLUMNS_27`) and the
  generator maps its cells, edges and triangles back. PhysX 3.4's own capsule contacts (a capsule against each
  triangle, out to the contact distance) and the layer's order rule for a capsule on a field are taken out.
- physcall: 580 to 578 differ. `depen.capsule.0.2.field` and `.across.0.2.field` (59 times what is allowed) are
  equal, their points, order and depths 2.7.3's; `contacts.capsule.field.0.03` equal within the library's spread.
  Moves away, traced: `depen.capsule.back.0.2.field` 2 to 11 and `depen.capsule.0.06.field` 0 to 2 times what is
  allowed: at their second step the points, depths and faces are 2.7.3's to 1e-5, but a way from an edge shorter
  than its length (the segment distance's own, which cancels: the normal 0.9997 long) turns the layer's friction
  frame against its normal row (the field point's frame, next section); `depen.capsule.across.0.1.field` 1 to 3:
  the floor (below).

## A point on a height field: its normal row along its frame's first axis

- 2.7.3's field record for a point holds a frame, the shortest turn from x to the normal into the field
  (`probes/depen-cap` in the scratch under gdb, the records at the solver: the quaternion at 0x40): the point's
  normal row runs along the frame's first axis and its two friction rows along the second and third. The turn is
  made taking the normal's length as one, and a capsule's normal from an edge is not quite one long (its way's
  length over the segment distance's, which cancels: 0.99974 for one of `depen.capsule.back.0.2.field`'s points),
  so the frame leans by a degree or so; 2.7.3's normal row leans with it (the reported normal (-0.0227, -0.9997, 0)
  is that first axis). The layer took the friction rows from the frame but the normal row along the normal itself:
  a friction row then has a share of the normal speed, and the capsule's pivoting end was given 0.044 sideways
  (`K_DBGP27` prints in the scratch). The normal row now runs along the frame's first axis.
- physcall: 578 to 577 differ; `depen.capsule.0.06.field` (2 times what is allowed) and `.0.2.field` equal,
  `depen.capsule.back.0.2.field` 11 to 2 times. The ragdolls on the field: 7 lines nearer, 7 further (their summed
  times allowed 3096 to 3104), every first parting at the step it was (the floor: all ragdolls part where 2.7.3
  itself moves at 24 bits).
- The floor: `depen.capsule.0.1.field` and `.across.0.1.field` lie with the capsule's axis exactly on the surface.
  Their first step's inputs are equal; each edge's way is zero to rounding there (2.7.3 for Linux keeps two edges
  with depths 0.09959 and 0.09996 out of the cancelling segment distance, where the edge is 0.1 deep), and which
  edges count and how deep decides the step: 2.7.3 for Linux leaves the capsule at 0.0044 up, for Windows 0.326;
  the layer now gives Linux's 0.00441 for `.0.1.field` and 0.735 for `.across.0.1.field`. Both are moved by 2.7.3 at
  24 bits in its creation (`cre24`, `cA24`). `depen.capsule.back.0.2.field` parts at its third step, where the
  capsule's sideways drift of the second (0.00018 against 2.7.3's below 0.000005, the frames' lean taken from the
  normals' lengths, rounding of the segment distance) makes its ends stand strictly inside a triangle on the layer
  and on a grid line on 2.7.3; it is moved by 2.7.3 at 24 bits throughout (`all24`).

## A box or a hull on a mesh: a triangle through the hull's centre gives no contact

- 2.7.3's generator for a box or a hull and a triangle mesh (its contact table's box and hull rows, mesh column:
  one generator, the box made a hull) skips a triangle when the hull's centre is not strictly in front of its
  plane: the hull's centre less the triangle's first corner, along the triangle's normal, at most zero (the path it
  takes under gdb for `depen.box.0.1.mesh`, the box made with its middle on the mesh: every triangle skipped, no
  contact, the box left where it is). PhysX 3.4's own generator keeps that test as a comment and skips only a
  centre strictly behind the plane; the layer now takes 2.7's.
- physcall: 577 to 576 differ; `depen.box.0.1.mesh` (666 times what is allowed) equal; nothing else moves.

## A capsule on a hull: PhysX 2.7's own generator, read from its core library

- PhysX 2.7.3's generator for a capsule and a hull (its contact table's capsule row, hull column), read from the core
  library and traced under gdb (`gdb17/caphull.gdb` in the scratch, `contacts.capsule.hull.*` alone): the cooked hull
  carries its polygons as triangles, each polygon a fan from its first vertex (the slab's twelve, two per face), and
  the capsule's segment, from the end its axis points to, is measured against every triangle by 2.7's
  segment-triangle distance (the one PhysX 3.4 kept as `Gu::distanceSegmentTriangleSquared`, a segment lying
  parallel to the triangle met first on its edges, then at its two ends). A triangle strictly nearer than the radius
  gives one contact, touching only: with the segment's nearest point in front of the triangle's plane, along the way
  from the triangle's nearest point, as deep as the distance less the radius; with it behind, only if the segment
  passes through the triangle, along the triangle's outward normal, as deep as the radius; each on the capsule, at
  the segment's point less the radius along the normal. A capsule lying across a face is so met by both of the
  face's triangles at the point over their shared diagonal (2.7.3 reports two contacts at the capsule's middle where
  PhysX 3.4's generator puts them at its ends); one whose axis is sunk under the face gets none (2.7.3 makes no
  contact for `contacts.capsule.hull.0.1`).
- Where a segment lies parallel to a triangle, its meeting with an edge is a cancelling sum (the slab's diagonal is
  28 long: 2.7.3's squared distance 0.0020224 where it is 0.0020250), and whether the edge or an end wins is decided
  by that rounding. The segments' distance inside it is 2.7's own (`segmentSegment27`, 2.7.3's to the bit, from the
  capsule on a field), through `Gu::distanceSegmentTriangleSquared27`: in floats an end won and the second contact
  sat at the capsule's end.
- The layer now makes a capsule's contacts with a hull this way (`Gu::contactCapsuleConvex27`; a hull with a scale,
  which PhysX 2.7 never has, keeps PhysX 3.4's). Not taken: 2.7.3 visits the triangles in its cooked tree's order
  (1, 2, 6, 7, 9, 10, 0, 3, 8, 4, 5, 11 for the slab), the layer in its polygons' order: only the order of two
  contacts made at once differs.
- physcall: 576 to 575 differ; `contacts.capsule.hull.0.03` (250 times what is allowed) equal; nothing else moves.

## A ball on a height field: PhysX 2.7's own generator, a capsule's end with the edges

- 2.7.3's generator for a ball and a height field (its contact table's sphere row, field column, read from the core
  library in the capsule's round) is its capsule generator's end, with the cells' edges and vertices tested too: the
  ball's middle over the field and under the surface, or within a tenth of the radius above it, gives one contact at
  the middle along the field's up; else every cell within the radius gives its nearest points to the middle, on a
  triangle strictly inside it, on an edge or at a vertex, each strictly within the radius a contact on the ball along
  the way from the field. PhysX 3.4's own ball contacts (and its older ones for a sunk ball) are taken out; a ball
  whose middle has sunk under the surface is held as before.
- physcall: 575 to 573 differ; `contacts.ball.field.0.03` (one point per triangle under it, 2.7.3's four where the
  layer had two) and `.0.1` equal. Moves away, traced: `stack.terrain.jointed` 71 to 84 times what is allowed. The
  case parts at its step 7 (the ball's speed -1.0949 against -1.0374) with and without this change, its lines
  identical through step 30; the ball first touches the field at step 31, on a run already apart (the step-7 parting
  is the case's open difference, LOG "A box on a height field: its points at its corners themselves"). The ragdolls
  on the field: 5 lines nearer, 6 further (summed times allowed 3104 to 3087), every first parting at the step it
  was.

## Two boxes: their contacts made afresh every step

- 2.7.3 runs its box-box generator for a pair every step (under gdb, `gdb15/bbsel.gdb` on `report.stack` in the
  scratch: the separating-axis choice at every step from the first touch on); PhysX 3.4 keeps a pair's contacts in
  its contact cache while the two bodies have hardly moved against each other and hands them on, turned with the
  bodies. In `report.stack` (a box dropped onto one resting on the ground) the third step after the touch then had
  the second step's normal on the layer, (0.00014, 1, 0.0015), where 2.7.3's is the upper box's face as it has
  turned since, (0.00023, 1, 0.0032) (2.7.3's normal sign the other way round), and the normal rows' masses were
  1.5443 against 2.7.3's 1.5460. The cache is off for two boxes, as it is for a box on a plane.
- physcall: 573 to 572 differ; `report.stack.first.patch` equal, `report.stack.first.force` 72 to 4 times what is
  allowed, `rublaw.box.short` 2 to 1, `tow.wall.dyn.inside` 7 to 6; `report.stack.force`'s lines after its third
  step are 2.7.3's to 0.004 (its first parting is still the second step's reported normal force across, -0.118
  against -0.196: how 2.7.3 sums a report's normal force is not read). Moves away, traced: `tow.wall.inside` 8 to 24
  and `pair.hover.car` 284 to 295 times what is allowed, both parting at the step they did (90 and 70), the moves
  after it. The ragdolls: 25 lines nearer, 21 further (summed times allowed 3087 to 2884), no first parting earlier
  (`ragdoll.float.pushed` later).

## A patch's anchors measured as 2.7.3 for Windows measures them

- Read from the retail `PhysXCore.dll` (its anchor walk, 0x1021696c to 0x10216a26) and traced inside it (a probe for
  Windows under wine that sets its own breakpoints in the DLL: scratch `h18/win`): each distance is measured in the
  x87 unit and the farthest so far stays in the unit's register; 2.7.3 for Linux (0x2013c8 to 0x2014e8) measures the
  same way but keeps the farthest in a float. The step runs the unit at 64 bits on both (control word 0x37f in the
  traced step). The layer measures and keeps the distances in double (`growPatches27`): the same choices but where two
  distances are equal to within 1e-16 of themselves.
- physcall: 572 to 574 differ. Nearer: `report.stack.first.force` 4 to 3, `depen.box.0.06.iter4` and
  `depen.box.0.2.iter4` 2 to 0. Further, each traced (2.7.3 for Windows in the tracer, 2.7.3 for Linux under gdb, the
  layer's own print):
  - `report.wall.patch` and `.force` 0 to 2: the anchors part at step 7, at a tie of the sliding box's two edges
    (both 1 long): on Windows the third corner is 3.2e-8 farther from the first than the second is, on the layer
    1.5e-7 nearer, its corners 1e-7 elsewhere (the box at step 6 is Windows' to 4e-7 of itself). 2.7.3 for Linux
    takes the layer's anchors at that tie.
  - `report.slide.force` 1 to 2: the same tie at step 8 (2.3e-7 on Windows); 2.7.3 for Linux takes the layer's
    anchors.
  - `depen.box.0.2.iter8` and `.iter16` 0 to 5: the square face's two edges at step 2. On Windows the third point
    is exactly 1 from the first against 1 + 5.5e-17 kept; on the layer 1 + 1.9e-15 against 1 + 2.2e-16, from corner
    heights 1.5e-8 to 4.3e-8 apart: the box's turn after step 1 (quaternion parts 3e-9 on Windows, 5e-8 on the
    layer, both under the quaternion's float step of 6e-8). Windows takes the other diagonal at four passes
    (`.iter4`, now equal); 2.7.3 for Linux parts from Windows at step 1 at another tie of the same face (1.04
    against its float, 1.04 less 4e-8).
  - `rublaw.box.short` 1 to 3: the anchors are Windows' through step 26 of the box's settling (without this law they
    part at step 1); at step 27 both 2.7.3 builds start the ground patch afresh (2.7.3 for Linux under gdb: a new
    patch; Windows: a new walk) and the layer keeps its patch. Why 2.7.3 renews it there is not found.
  - The ragdolls: 9 lines nearer, 2 further, no first parting earlier.

## A kept patch's friction: the older body's normal, the newer body's anchor

- 2.7.3's records of a box-box patch it keeps (round 17's dumps of its type-7 rows under gdb: `report.stack`,
  `report.stack.first`, `report.drop.first`): the friction directions come from the patch's normal as the body made
  first took it, turned as that body has turned since, not from the step's contacts; and both bodies' lever arms run
  to the anchor of the body made later. The layer: `CorrelationBuffer::frictionPatchNormal27` (the earlier body's
  stored normal turned by its pose; a patch made this step, its contacts' normal) for the directions, both levers at
  the later body's anchor (`DyContactPrep`, `DyContactPrep4`), the pair's making order from its shapes' serials
  (`PxsContactManager::mShape0Earlier`, `PxSolverContactDesc::body0Earlier27`).
- `report.stack`'s rows at step 18 are then 2.7.3's to 1e-5 (2 to 20 per cent off before), its bodies Windows' to
  rounding through step 19 (positions to 1e-7, turns to 4e-8).
- physcall (on the anchors law): 574 to 573 differ; `report.stack.first.force` 3 to 0. Nothing else further. The
  ragdolls: 30 lines nearer, 34 further (summed times allowed 2777 to 2888); one first parting earlier,
  `ragdoll.pushed.LeftAnkle` (step 10 to 5): its step-5 line was already 0.0039 off, now 0.0043, against an allowance
  of 0.0041; `ragdoll.float.pushed` parts later (80 to 85).

## A box on a mesh's diagonal, the reported normal, a capsule on a hull (measured, not closed)

- A box on the two-triangle mesh (`contacts.box.mesh.0.03`: 6 points on Windows, 2 on 2.7.3 for Linux and on the
  layer; `depen.box.0.06.mesh` and `rublaw.mesh.short`, where the layer is 2.7.3 for Linux's to five digits): both
  builds clip the box's face against each triangle by the same rules (read in both: the point-in-polygon test strict,
  an edge crossing kept only strictly between its edge's ends). Two of the box's corners lie on the triangles' shared
  diagonal; 2.7.3 for Linux computes those crossings exactly at the corners and drops them, Windows 1.6e-7 inside the
  edge at one end (kept) and 1.8e-7 outside at the other (dropped), from the side plane's normal stored as a float
  (traced in both). The two builds decide this tie apart; the layer takes Linux's side.
- `contacts.ball.mesh`: both builds report one point per touching triangle, on the triangle; the layer one, on the
  ball. 2.7.3's sphere-mesh generator (its contact table's entry, a sphere query of the mesh's tree and a
  point-triangle distance per triangle) is not read yet.
- `report.stack.force` (step 18, the normal force across, -0.118 against -0.196): the bodies are Windows' to rounding
  through step 19. 2.7.3 sums each point's force along a normal it rebuilds for the report: the contact's frame as
  kept relative to the body made first, turned by that body's pose after the step (read in its report code and under
  gdb). At the touch's first step that is the generator's normal; at the next two its across part differs from the
  generator's (-0.000237 against -0.000143 at step 18, -0.000180 against -0.000234 at step 19) while its other parts
  are the generator's to seven digits. How 2.7.3 updates the kept frame is not found.
- A capsule on a hull: 2.7.3 for Windows queries the hull's own triangle tree with the capsule (its collision
  library's capsule query) and tests the triangles it touches in the tree's order; the layer walks the hull's polygons.
  Not put in.

## A report's normals: each point's own, through the contact's frame

- 2.7.3 stores each step's generated normal with the patch (under gdb on `report.stack`, 2.7.3 for Linux: a watch
  on the patch's normal sees it rewritten every step with the step's box-box normal). What the report says is
  rebuilt from it (its report code, 0xe0e7e, and the frame getter, 0x1ff06c): the contact's frame is the shortest
  turn that takes x to the normal (0x220e40), expressed in the first body's frame and turned back; each point's force
  is summed along that frame's first axis, and a new patch starts in the report's stream whenever that axis differs
  to the bit. The turn's angle comes from the length of the normal's y and z parts alone (an arcsine of it, clamped
  at one), so the axis comes back with x = the square root of one less y and z squared, signed by the normal's x:
  a normal one rounding short of unit length gets an x part of its own. At step 18 the box-box normal is
  (-0.000143, -0.999998808, -0.001526); its y and z leave 5.6e-8 of one, and the report's x is -0.000237 (Windows
  and Linux alike). Within 0.9999 of x or -x the frame is that axis.
- PhysX 3.4 hands a report one normal per patch, its first contact's. The layer's pairs are all shown to the contact
  modifier, so each contact keeps its own normal in the stream; the report now reads it there (2.7.3 reports a
  field's points each with its own normal and frame).
- physcall: 573 to 575 differ. `report.stack.force` 32 to 12 times what is allowed: steps 18 and 19 equal; the steps
  where it still parts (20, 21, 26, 27, 29, 34) are exactly those where the layer's normal's y is one float step from
  2.7.3's (0.999994457 against 0.999994397 at step 20: 1 - y^2 - z^2 is -5.1e-8 on the layer, 7.0e-8 on 2.7.3, so x
  is 0 against -0.000263); the upper box's turn at the step before is 2.7.3's to 1e-7. The same at
  `report.stack.first.force` (0 to 1 time, step 28: y 1 against 0.99999994). `contacts.capsule.field.0.03` (0 to 1
  time): the capsule's five points now with their own normals as on 2.7.3; the first point's normal is 1.3e-5 short
  of unit length on the layer, 1.2e-5 on 2.7.3 for Linux and about none on Windows (x 0.0051, 0.0049 and 0.0000).
  All three are among the cases 2.7.3 itself moves when run in float.

## A ball on a mesh: PhysX 2.7's own generator, read from its core library

- 2.7.3's ball-mesh generator (0x1fae4e for Linux; a mesh shape without its smooth-sphere flag, as the game makes them,
  takes the per-triangle routine 0x1fa640) gives every triangle the ball reaches a contact of its own. A triangle the
  ball's middle lies behind is passed over. The closest point (2.7's point-triangle distance, 0x1fc6f4: the
  region-by-region solution in long arithmetic, some sums kept as floats) must be nearer than the radius. Where that
  point is inside the triangle, or on an edge or corner whose edges the mesh's cooking marked not convex (0x2132ca:
  the cooked triangle's bits 3 to 5, the same bits PhysX 3.4's cooking sets), the contact is where a ray from the
  middle along the triangle's normal meets it (2.7's ray-triangle test with the back side culled, 0x1fcca8; a share
  whose float is minus zero counts as below zero, so a ray exactly on the edge two triangles share hits one of them),
  with that normal and the ray's length less the radius as its depth. Else it is at the closest point, along the way
  from there to the middle (the face's normal under 1e-4), its depth the distance less the radius.
- The layer: `Gu::contactSphereMesh27` (the mesh's triangles near the ball, in the order the mesh was made with;
  `Gu::distancePointTriangleSquared27` for the distance). PhysX 3.4's gave one contact on the ball's surface.
- physcall: 575 to 573 differ; `contacts.ball.mesh.0.03` and `.0.1` equal (the middle exactly on the shared edge at
  the second's first step: one contact, as on 2.7.3). Nothing further. The ragdolls on the mesh: 6 lines nearer, 6
  further (summed times allowed 2888 to 2848), no first parting earlier or later.

## A capsule on a hull: 2.7's point-triangle distance, its contacts made afresh

- The capsule-hull generator's segment-triangle distance now takes 2.7's own point-triangle distance at the segment's
  ends (`Gu::distancePointTriangleSquared27`, the routine read for the ball on a mesh), and the pair's contacts are
  made every step: 2.7.3 runs its capsule-hull generator at each step of `contacts.capsule.hull.0.03` (under gdb,
  0x20f5c8). Before, the second step was right only through PhysX 3.4's contact cache handing on the first step's
  points; made afresh with PhysX 3.4's point-triangle distance, the tie between the middle of the capsule (the
  segments' distance to the face's diagonal) and its ends went to the ends.
- physcall: 573 differ, as before; `contacts.capsule.hull.0.03`'s largest difference 0.002 to 0.0001 (within the
  library's spread both times), its second step now made the way 2.7.3 makes it. Nothing else moved. 2.7.3 for Windows
  takes the hull's triangles in its triangle tree's order; no case needs that order now (the touched triangles' points
  coincide), so it is not emulated.

## A plane's frame as 2.7.3 makes it

- `rub.feet.pushed` (a body on two box feet, pushed along the ground below what its friction holds) parted at its second
  pushed step: 2.7.3 rocks in a two-step cycle one step out of phase with the layer's. The phase is set by whether the
  feet's patches keep the anchors they took when they first touched: 2.7.3 keeps a patch while each anchor's drift along
  the normal stays under the two skins (0.05), and a body resting 0.05 deep sits on that edge. 2.7.3 lands the body
  square to 1e-10 (its drift 0.0499999973 against the threshold 0.0500000007, kept for all 57 resting steps, renewed at
  the second push); the layer landed it 2e-7 out of square, so one corner's drift reached 0.0500000790 at the eleventh
  step and its anchors were renewed there. With the gravity nudged by a hundred- thousandth (`273n.txt`), 2.7.3 itself
  lands out of square and gives the layer's cycle.
- The tilt came from the plane. PhysX 3.4 turns the plane's x axis onto its normal with a quaternion of 0.70710677
  parts, whose rows are not exact: the layer's plane leaned 6e-8 about z, so a level box's corners at x = -0.5 and x =
  0.5 stood a few ten-millionths apart in depth and the landing's normal rows wanted a tilt.
- 2.7.3 makes a plane's pose itself (read from its core library: the plane shape's constructor 0xb0aec, the tangents
  0x236408, the pose 0xaf2fc; under gdb, the plane-box generator 0x1f6aa4's plane argument, `probes/plane-pose`):
  - the frame's first axis is the normal made unit in long arithmetic; for a normal exactly along an axis (bit for bit,
    either sign) the second and third axes are the next two axes, the normal's sign on the second (+y: z, x; -z: -x, y),
    else the tangent rule: (0, -nz, ny) when nz is above 1/sqrt 2 in size, else (-ny, nx, 0), each over the root of its
    two squares, the third the normal crossed with it, both then made unit;
  - the frame (rows: normal, second, third) becomes a quaternion by 2.7's matrix conversion (the diagonal's sum with the
    normal's x still in long arithmetic; otherwise its largest element), and the frame's turn is its conjugate;
  - the point is d times the normal as given.
  A plane along an axis is turned exactly: +y is (0.5, 0.5, 0.5, 0.5). The layer's rule in doubles gives 2.7.3's
  quaternion bit for bit for all 19 normals of the probe (axes, sloped, nearly level, unnormalised).
- physcall on this branch: 573 to 575 (`rub.feet.pushed`, `depen.box.0.2.iter8`, `.iter16`, `depen.box.0.4.iter4` equal;
  `depen.box.0.2.iter2` 14 to 3 times what is allowed, five wheel lines nearer). On the integration tree
  (`int/ut3-physics` with the frame, 2,441 cases): 179 to 173; equal there as well `report.wall.event`, `.patch` and
  `.force` (100, 100 and 2 times), `depen.box.0.06.iter4`, `depen.box.0.2.iter1`, `rock.twisted`,
  `rock.braked.damped.tire`, `heavy.parked.*`, `skid.clamped.four.wheels.wheel`; `rock.twisted.tire` 51 to 13.
- Further, each with its first parting: on this branch `report.stack.force` 12 to 20 (step 20 to 19),
  `report.wall.patch` and `.force` 2 to 3 (steps 25 and 26 as before), `depen.box.0.06.iter8` and `.iter16` 0 to 2 and
  `depen.box.0.1.iter4` 0 to 8 (step 3: a square face's two sides tie and the corners' last bits pick the anchors'
  diagonal; for `.0.1.iter4` the walk's second side squares to 0.999999950 on 2.7.3's corners and 1.000000071 on the
  layer's, against 0.999999985 for the first; 2.7.3's patch builder at 24 bits moves it), `pair.debris.debris` 0 to 1
  (step 230, the debris pair's impact at step 75 off by 0.004), `skid.clamped.rough.pair` 0 to 1 (step 0: the wheels'
  loads of the wheels part, equal on the integration tree), `wheelon.ghost.dominating` 103 to 104 (step 15 as before),
  `reach.plane.ball.out2` 0 to 104 (step 1: a ball 0.002 above the plane, now found inside the layer's contact distance,
  where 2.7.3 makes no contact at a gap). On the integration tree: `depen.box.0.1.iter4` (as above),
  `depen.box.0.2.iter4` 2 to 4 and `report.slide.force` 1 to 2 (steps 2 and 8 as before, both on the floor list), the
  wheel and car lines `tire.locked.slow.wheel` 0 to 1 (step 8, 0.032 against 0.029, the Linux library 0.030),
  `tire.drop.free.wheel` 2 to 3, `bump.vehicle` 0 to 1 (step 140), `pair.car.car` 1 to 2 (step 100 as before),
  `pair.car.car.aside` 6 to 51 (step 115 to 70), `skid.belly.clamped.rough.held` 0 to 2 (step 15 as before),
  `rock.braked.tire`, `.upright.tire` 1 to 2 and `.downhill.tire` 1 to 4 (steps 15 and 25 to 10 and 20),
  `wheelon.equal.light` 3 to 50 and `wheelon.ghost.*` 96/97 to 103 (steps 105 and 15 as before), `pair.debris.debris` 0
  to 1, `reach.plane.ball.out2` (as above). The wheel lines are each moved by 2.7.3's own runs at 24 bits (its whole
  step, dynamics, driver or wheel code; the precision lists), but for `wheelon.*`, which miss the wheels' rule for a
  body with no other colliding shape.

## A ball touches a plane only on or under it

- 2.7.3's sphere-plane generator (0x1fc3d4) makes a contact only when the ball's separation, worked out in long
  arithmetic, is at or under zero; the layer's reached out to the contact distance (0.002). With the plane's tilt
  gone, `reach.plane.ball.out2` (a ball set 0.002 above the plane) found a contact at 0.0019999966 that the tilt had
  pushed out of reach before. The ball's test is now on or under the plane, to a millionth for this arithmetic's
  rounding, as for a box (`contactPlaneBox`).
- physcall 575 to 574 (`reach.plane.ball.out2` equal); further `stack.jointed.ten` 21 to 77 times what is allowed
  (its first parting at step 24 as before; the joints part's case, unmoved on the integration tree). On the
  integration tree 173 to 172, nothing further.

## A box sunk 0.4, a car over debris, a bumped car, a pair's sleep (measured, not closed)

- `depen.box.0.4.iter1` parts at its second step (4.66421 against 4.67571) at the anchors of the box's six corners
  under the plane: the same corners in the same order on both (to two float steps; the poses after step 1 to two),
  and the walk's first side of the square face squares to 0.99999991 on 2.7.3 for Windows (its x87 register, under
  the h18 tracer) and 1.00000003 on the layer, against 1.00000002 for the second side, so the two take the other
  diagonal. 2.7.3's own runs at 24 bits (dynamics, islands, driver) move the case. Floor.
- `pair.car.debris.aside` (integration tree) parts at step 72, the car riding over the debris box: the bodies agree to
  5e-6 through step 71, then the car's speed across is -1.00464 against -1.00725 and its yaw rate 0.40468 against
  0.40195. 2.7.3's record of that pair has four points and no friction rows (normal impulses 1.989, 1.579, 0, 0.398);
  the layer solves the pair in PhysX 3.4's four-wide block, not read. No run of 2.7.3 at 24 bits moves it: open.
- `bump.vehicle.slow` parts at step 140 where the two 2.7.3 builds part themselves (0.492 for Windows, 0.369 for
  Linux, the layer 0.378); its largest difference (step 155, -0.301 on both builds, -0.239 on the layer) follows a
  sideways drift that grows from step 145. 2.7.3 at 24 bits moves it (all, dynamics). Not traced further.
- `sleep.pair.fresh.awake`: 2.7.3 leaves the lower box unsolved and unmoved at steps 4 and 5 (no solver call for its
  island; its position stays 0.450429976) while it reports it awake, and damps its speed by 0.99006 a step, the sleep
  damping at the lowest counter ((0.01 / 0.2)^(0.2 / 60)); at step 6 it moves on from where it was. The layer moves it
  on at step 4, so its speeds run two steps ahead (-0.02685 at step 4 against 2.7.3's at step 6). The rule that
  takes a body out of its step for two steps is not read.

## The parts' final heads merged

- Pushes kept while a body sleeps: the joints part (a force kept through putToSleep, an impulse given without waking)
  and the wheels part (every push, on the accelerations' sums) had each found the same law. The wheels' code stays,
  on the sums the step adds to gravity; on it `probes/force-keep.cpp` (48 variants), `probes/wake-pushes.cpp` (18)
  and the scratch's walker probe (30) print 2.7.3's lines. A slerp drive's pending turn now reads those sums too.
- On the tree with the wheels merged and the contacts not yet, `pair.gib.gib` parted at the gibs' impact (2.7.3
  lifts and pitches both, vy 0.00144, the layer none) from rest heights two float steps apart; with PhysX 3.4's float
  free velocity it lifted as 2.7.3 does, and with the contacts' box-box laws merged it is equal again.
- A report's normal on a height field is the contacts' per-point frame (the shortest turn from x), built from the
  normal into the field as the field's record builds it, then turned to the report's side.
- physcall 179 to 142 of 2,450 differing cases; the floating ragdoll's first step stays equal record by record
  through its nine passes (2.1e-5 at most) with the island's one list.

## A body touched awake is in the whole step

The Leviathan made onto a factory's Viper (`leviathan-viper`, C7) parted from the reference in its first step, by
8.8 units at once: the reference lifts it to 162.96 with its speed up 204 a second and throws the Viper off at
(138, -298, 764) a second; the layer had it at 155.43, up 150 a second, and threw the Viper at (48, -490, 661). The
engine puts every body it makes to sleep (`URB_BodyInstance::InitBody`), which takes effect at the next step, and
then sets its mass frame, its group and its wheels; the Viper, awake (its hover forces keep it so), overlaps the
new Leviathan. On the layer the Leviathan's seven wheels made no rows in that step (their loads all 0, where the
reference's are 37,768.7 on one and 2,157.9 on another): the layer goes over the wheels before PhysX 3.4's step,
the body was asleep then, and PhysX 3.4 woke it inside its own step, for its hull alone to take the push-out.

The game's state at that step, dumped on the layer's build (the bodies, their boxes, hulls and wheels, the static
actors near them, the fields, the materials, the calls) and rebuilt on both libraries, the Viper stepped once before
the Leviathan comes in as in the game, gives the reference's step on the 2.7.3 library (the loads 37,766.8 and
2,157.0) and the layer's game step on the layer. `probes/wake-touch` (a car asleep on a plane and a box made awake
overlapping its roof, falling onto it, or made as the car is made and put to sleep; a box asleep with a push kept,
touched by an awake box): on 2.7.3 a sleeping body that an awake one touches wakes where the step finds its pairs,
before the wheels and the forces, so its wheels make rows and the push it kept acts in that step; the layer did both
a step later (the car's speed up after the step 1.385886 on 2.7.3, -0.225992 on the layer; the kept push's 0.333333
and 0).

The layer now wakes, before the stages it runs ahead of PhysX 3.4's step, a sleeping body with a shape overlapping a
shape of an awake body the scene lets it collide with, and in turn the sleeping bodies those touch
(`NpScene::WakeTouched`). `probes/wake-touch` then prints 2.7.3's speeds of the woken step to six digits in every
variant (1.385885 and 0.333333), the wheels' loads in the step after alike (3952.65). physcall prints the same lines
as before (142 of 2,450 cases differ): no case has a sleeping body touched by an awake one.

The courses (records of `w/.cache/px-cvw1` in the vehicles agent's scratch): `leviathan-viper` 41.2 to 2.5 units
apart at the worst, past one unit first at frame 35 (29 before) and never past ten; C7, which covered it, is struck.
Elsewhere: `debris.W` 2.5 to 0.9; `debris.T` 94.2 to 101.3 (within E4's 211.1): the Goliath's turret, made asleep
and touched by the wreck's other debris, now wakes in its first step as on the reference, and its first parting at
frame 500 is nearer (0.06 units against 0.12; 3.3 against 3.8 at frame 556); its landing at frames 556 to 559 parts
on both trees (9.3 and 11.5 units there) and the roll after it, E4's own difference, then carries it further. Every
other course, the ragdoll and the world as they were.

## Contact modification only for the pairs that ask for it

`probes/modify-flags` (a box resting on a static box, a plane or a height field and a second box on it; one way of
asking for contact modification at a time; the callback counting its calls by the shapes' kinds and, in the 'drop'
variants, discarding every point): on 2.7.3, for Windows and for Linux alike, `onContactConstraint` is called for a
pair when either actor has `NX_AF_CONTACT_MODIFICATION`, or the actor pair's flags or the flags of the actors' two
groups (set in either order) have `NX_NOTIFY_CONTACT_MODIFICATION`, and for no other pair: a group pair with only the
notify flags (the engine's `UNX_GROUP_NOTIFYCOLLIDE` pairs) has no call, and none comes while the bodies sleep. A
height field's pair is called as any other, the field given first; a point the callback discards is gone (the
dropped boxes fall through). The layer called the callback for every pair with contacts once one was set: 24 calls in
three steps where 2.7.3 has none.

The game sets one (`FNxModifyContact`: a terrain contact whose other shape's bounds lie wholly under the triangle's
lowest corner is dropped), asked for by the terrains that let bodies under them (`bAllowRigidBodyUnderneath`, group
`UNX_GROUP_MODIFYCONTACT`); the courses' terrains do not. On `drive-hellbender` the layer called it 10,026 times for
pairs 2.7.3 does not call it for (a box on the field 8,910, on a mesh 692, on a hull 364, a ball on the field 60;
frames 1 to 372) and on `leviathan-viper` 2,958 times; it kept every point and changed none. The layer now calls it
only for the pairs that ask (`NpScene::onContactModify`). physcall prints the same lines (no case sets a callback
without asking); the courses, the ragdoll and the world are as they were.

## The SDK's parameters before they are set

`probes/sdk-parameters` (every `NxParameter` a new SDK answers before anything is set, then after a scene is made,
and the scene's default material): 2.7.3 answers 0.8 for `NX_PENALTY_FORCE`, 1 for `NX_DYN_FRICT_SCALING`,
`NX_STA_FRICT_SCALING`, `NX_ADAPTIVE_FORCE`, `NX_COLL_VETO_JOINTED` and `NX_TRIGGER_TRIGGER_CALLBACK`, 0.01 for
`NX_CCD_EPSILON`, 0.001 for `NX_BBOX_NOISE_LEVEL`, 5 for `NX_IMPLICIT_SWEEP_CACHE_SIZE`, 0.005 for
`NX_DEFAULT_SLEEP_ENERGY`, 924 and 4096 for the two fluid constants, where the layer answered 0; the skin width, the
bounce threshold, the largest spin, the sleep speeds and the other 60 (the visualisation scales among them) agree,
and the default material is 0, 0, 0 on both. The layer now answers 2.7.3's value for each of the 73 it names (the
other 24 of 2.7.3's 97 are not in its header); its step reads only the skin width, the bounce threshold, the largest
spin and the sleep speeds, so nothing it does changes.

The engine reads parameters in two places: the `NXVIS` console command (it turns a visualisation scale on when it
reads 0, off otherwise; those are 0 on both) and the fluids' packet count (compiled out: `NX_DISABLE_FLUIDS`). It
sets the skin width, the asynchronous mesh creation and the adaptive force (0); CCD only with `ENABLE_CCD`, which is
not defined. No reader changed the game on the layer. What did change is the game's state dumped for the probes: they
read the friction scalings as 0 and passed them to 2.7.3, which then rubbed without friction; with 1 the Hellbender's
landing rebuilt on the 2.7.3 library follows the reference build to frame 102 (next sections). physcall prints the
same lines.

## The Hellbender's landing rebuilt on both libraries (measured, open)

`drive-hellbender` parts from the reference at its landing, frame 103 (the speed 3.571, 2.820, 61.050 against
3.683, 2.747, 61.217; the reference from itself 0.005 off), and is then decided by the sign of its standing creep at
the gas, frame 194 (UTVehicle.cpp forces the throttle where the speed ahead is not above 0): the reference +0.0287,
and +0.0037 to +0.0338 from five starts a tenth of a unit away, all within 3.4 units of it; the layer -0.0036, and
-0.0036 to +0.0387 from the same five starts, two of them 88 to 90 units off, three 10.7 to 11.9.

At the landing the hull's box meets four terrain components at once (the four fields 118, 119, 123 and 124 meet under
it) and the wheels meet the fields; no hull or mesh is touched. The game's state dumped from frame 98 (the body, its
shapes and wheels, the fields and statics near it, the materials, the calls) and rebuilt on the 2.7.3 library for
Windows (the reference build's own DLLs) follows the reference build to the bit through frame 102 (8.638, 1.621,
-445.560 against 8.638, 1.621, -445.558) and the four wheels' loads at frame 103 to the fourth digit (482.318,
680.728, 441.132, 511.104 against 482.321, 680.725, 441.137, 511.103), but gives 3.607, 2.823, 61.058 at frame 103,
the layer's landing (the layer on the same dump: 3.589, 2.826, 61.049), not the reference's. Moving the body 0.01 to
0.1 units before the drop moves the library's frame 103 by less than 0.01; rebuilding from the body's making (frame
86) moves the first wheel's load at frame 101 (328.63 on both libraries against 331.36), the library's pairs being
found on other steps. So the reference build's landing differs from the library's on the dumped state by something
the dump does not hold (the order of the library's pairs among the whole level's is the next candidate); the layer's
landing is the library's on the same input.

## The older Darkwalker on the platforms: the order of pairs made in one step (measured, open)

- The course (245.9 at worst) first parts at frame 234, scene step 467 (0.01 at 234, 1 at 240, 10 at 243). The
  walker's two boxes press up under two static meshes (`StaticMeshActor_568`, three hulls; `_569`, one hull) and lean
  on a blocking volume; in step 467 its rear box first touches one of 568's hulls (three points). Both libraries make
  the same points, separations and normals in every pair; the summed forces differ only in how the weight is shared:
  568 1919 N and 569 920 N on the layer, 827 and 2009 on 2.7.3 (the sum equal).
- What differs is the order the step's pairs are solved in. The layer (newest first; of pairs made in one step the
  one with the later shape first) solves [rear box with 568's hull, front box with 569, front box with 568's two hulls,
  the volume]. The walker's pairs taken in another order in steps 467 and 468 only (a scratch patch): with 569's pair
  first and the new one second, frame 234 is 2.7.3's (v 227.853 67.525 -0.670 against 227.855 67.524 -0.663, the spin
  equal to the printed digits), and kept to step 478 the first parting moves to frame 237; the new pair third or
  last gives -0.745 to -0.827, the new pair and 568's first with 569's last +0.336. In steps 455 to 466 569's pair must
  stay before 568's (taken after them the course parts at frame 229).
- 2.7.3's order, read under gdb (scratch probes `dw/probes/step-order.cpp`, `bp-order.cpp`, `shape-join.cpp`): each
  step the scene goes over its list of pairs of actors (in the order the broad phase found them, 0xa92f0) and, in
  each, over the pairs of shapes whose bounds overlap and have no contact pair yet (0xa9700): each shape of the
  moving actor in its order, with each shape of the other in its order. A new contact pair joins the head of its
  body's list (0x1ed088), which is solved head first. A body rising into several static actors in one step finds
  them lowest first (along the axis it closes; equal heights by the broad phase's handles), whatever its speed, the
  threading or the size of the scene (up to 9,000 far actors).
- The scene rebuilt from the game (frames 218 to 236 dumped on both builds: the walker, its shapes and calls, every
  actor near it; the hulls cooked from the engine's points as the engine cooks them; the walker put at the game's pose
  each frame): 2.7.3 for Linux and for Windows both find 569 first (its hull reaches 1.6e-5 lower, 10.694983 against
  10.694999) and solve [new, 568, 568, 569], the order the game's own frames 229 to 234 rule out. The reports agree:
  the rebuilt scene lists 569 before 568, the game 568 before 569. So in the game 2.7.3 had the pair with 568 before
  the pair with 569 by something the rebuilt scene does not have; not found (not the hulls' cooking, the wheel's
  settings, the collision calls, the scene's flags, its size or reports by group).
- The pairs' history does not explain it. The walker's whole path replayed through 2.7.3 (the game's pose at every
  frame from frame 30, before either pair exists; the scene's list of pairs of actors read from the library's
  memory every frame, scratch `dw/probes/rawpairs.h`): no pair with 568 or 569 before frame 225; both are made in
  step 450, 569 first; both are let go in frame 226 and made again in one step in frame 227, 569 first again. 2.7.3's
  bounds in its broad phase and in its pairs of shapes are the shapes' own (a pair begins only when they overlap,
  to 1e-5; no skin width), and the layer (contact offset 0.001) makes the same pairs in the same steps here (450,
  455). The body's list is not rebuilt each step: a pair made later goes before the older pairs of every other
  actor (`shape-join`: [P2, Q1, P1] with P's pair of actors the older).
- Not the hulls either. The reference cooks every hull at run time (VCTF-Sandstorm's census: 0 hull sets from the
  package's cache, 1,294 cooked again, the cache being NxQuickLoad's), and the game's hulls for 568 and 569 are to
  the bit what the Windows cooker makes of the engine's points with the engine's flags (the Linux cooker and the
  layer within 1.6e-5, the hulls' lowest points within a float step). In the game 2.7.3's own bounds put 569's hull
  lower (10.6949835 against 10.6949997), the actors' poses are the probe's to the bit, and the walker's boxes rise
  past both in one step (tops 10.6194 before step 449, about 10.7033 at step 450, 10.6781 before 453, 10.7087
  before 455).
- Not put in: no rule found that gives the game's order from what the layer knows. Seen, not traced (the wheels'
  part, the body equal there): the hover wheel's sideways report at frames 95 to 102 (-19.7861 on 2.7.3, +19.7861),
  its load at 111 and 166 (1541.8 against 1713.1) and 215 (0 against 2064.1).

## The older Darkwalker on the platforms: the game's own list read from PhysXCore.dll (measured, open)

- Read in the reference game itself (scratch `dw/dwlist-patch.py`, the windows-ref build only, never committed): the
  call of retail `PhysXCore.dll`'s per-step pair walk is turned to a function of ours that calls the walk and then
  reads the library's memory in its Windows layout (read by disassembly): the scene's list of pairs of actors (core
  scene +0x514, count +0x578), each pair's shape pairs (+0x5c, 32 bytes each: the two shapes at +4 and +8, the contact
  pair's handle at +0x18), and the body's list of contact pairs (body +0xb4, a ring through +4, a new pair joining at
  the head). Handles become objects through the low-level context's own lookup. Steps are counted per scene as the
  layer counts them (step 440 is frame 220).
- At step 467 the walker's list, head first: 568's hulls with the rear box made at steps 460 and 458, then 569 with the
  front box, 568 with the rear box, 568's three hulls with the front box (all made at 455), the volume, the terrain and
  the level's box. Those with points in that step are 569, rear on 568, front on 568, front on 568: the order that,
  taken on the layer, gives 2.7.3's frame 234. The rear box's pair with 568 is not new at 467 on either library: it
  was made at 455, when the bounds first overlapped, and has its first points at 467.
- The law of the walk: each step the library goes over its list of pairs of actors in order and, in each, over its
  shape pairs (the moving actor's shapes outer); every contact pair made goes to the head of the body's list. Of pairs
  made in one step, those of the pair of actors later in the list come first; within one pair of actors, the moving
  actor's later shape first, then the other's later shape. The layer sorts pairs made in one step by the shapes'
  creation serials alone, so the rear box (made after the front one) goes before 569: that is its
  [rear on 568, 569, 568, 568].
- Why 568's pair of actors is listed before 569's is not found. The game's own sweep and prune (its z endpoints read
  from memory, encoded with the sign bit set) shows the walker's top pass 569's bottom (10.6949835) before 568's
  (10.6949997) in step 450, as 2.7.3 does on a fresh scene. Yet the game lists the pair with 568 first, at 450 and
  again at 455 (both appended in that step, nothing let go there). On fresh scenes (scratch probes
  `bp-order3`..`bp-order6`: bottoms set to the bit, compound and single statics, the order they are made in, pairs made
  and let go before, a rigid-body compartment as the game makes one, 3,000 more statics) 2.7.3 makes them lowest
  first to one float step, equal heights by its handles. So the order comes from state the game's scene has and a
  fresh one does not, between the sweep and the making of the pair; the layer cannot know it.
- Not put in: the walk's grouping by pair of actors with the sweep's order (lowest first) gives the layer 568's pairs
  first and 569's last, further from the game's frame 234 than the layer is now (as measured before: +0.336 against
  -0.663, the layer's own -0.244).

## Where the hulls on VCTF-Sandstorm come from, both builds and retail (measured)

All three open courses (darkwalker, drive-hellbender, leviathan-viper) run on VCTF-Sandstorm; their hulls are the same
1,721 (1,294 sets) in each. Every hull a build makes in `InstanceNovodexGeom` was printed (scratch `dw/dwhv-patch.py`).
- The layer's 750 "cached" sets are the level's volumes (812 hulls of `BlockingVolume`, `ForcedDirVolume` and the
  like). Their packages' data carry 2.7.3's version, so `UBrushComponent::InitComponentRBPhys` cooks them again from
  the package's own brush hulls with the layer's cooker before instancing them; they count as cached because the
  instancing is handed that data. They are what the layer's cooker makes now, to the bit. The other 544 sets (909
  hulls, the static meshes) the layer cooks from the meshes' points. Both take the reference's points and scales.
- Against the reference build's hulls (2.7.3's Windows cooker, same points): volumes 91 of 812 the same to the bit,
  733 within 1e-5, 7 between 1e-4 and 1e-3, one 0.050 (`BlockingVolume_246` element 4, 10 points against 12);
  static meshes 57 of 909 the same to the bit, 793 within 1e-5, 17 within 1e-3, 6 within 1e-2, 3 within 0.1, 6
  within 1, 2 over 1 (`S_NEC_Walls_SM_CAWall_STRcut2` at two scales: 6.3 and 6.0, 11 points against 10).
- Retail's own hulls: `NxCreateQLConvexMesh` (`Thirdparty/PhysX2/lib/win32/NxQuickLoad.lib`) reads three dwords (the
  memory the mesh will take, for its allocator) and hands the rest of the stream to the SDK's `createConvexMesh`; its
  cooker writes the same three dwords before `NxCookConvexMesh`'s stream. So a package's QuickLoad hull is a cooked
  hull behind a 12-byte header. On VCTF-Sandstorm all 1,721 are byte for byte what `NxCooking.dll` cooks from the
  engine's points: the reference build's hulls are retail's.

## The older Darkwalker on the platforms: the order comes from the broad phase's pair store (measured, open)

- Where 2.7.3 gets the order of the pairs it finds in one step, read in its code (Linux `libPhysXCore.so`, Windows
  retail `PhysXCore.dll`): the scene's dispatcher of the broad phase's events (Linux 0x230b0) asks the low-level broad
  phase for its new pairs (Linux 0x1c333a, kind 5 -> the object's method +8: Linux 0x1df108; Windows 0x101e4ba0, vtable
  0x1027895c) and makes the pairs of actors in the order it is given. That method does not sort: it walks a bit set
  of new pairs in bit order. Each bit is a slot of the broad phase's pair store.
- The pair store (Linux add 0x1e9812, Windows 0x10213bc0): pairs are kept in records of four, each record owned by
  one box of the broad phase (the owner, the next record of the owner's chain, and up to four other boxes); a pair's bit
  is its record's number times four plus its slot. A pair being added goes, in this order: into the last record of
  the first box's chain that has a free slot; else into the last such record of the second box's chain; else into a
  new record, owned by whichever box owns fewer records (the first on a tie), put at the head of that box's chain.
  New records come from the head of a list of free records, else from the end of the array. Records left empty are
  freed at the start of the next update, in rising record number, each to the head of the free list (Linux 0x1e951c,
  Windows 0x10213830); a box let go frees its whole chain the same way (Linux 0x1e92ee, Windows 0x102139e0). Pairs of
  two statics are not kept; a static and a kinematic actor's are.
- So the pairs of one step come out in the order of the records holding them, not in the order they were found. When
  a level is first stepped, its boxes go in at once and each box's pairs are added going down the boxes' tops (z),
  the box already met first.
- In the game (reference build, retail `PhysXCore.dll`; scratch `dw/r3/dwbp-patch.py` turns the new-pairs method's
  vtable entry to ours and reads the store; records `dw/r3/dwbp-dw2.txt`): `PostProcessVolume_0` is a kinematic actor
  over the whole level (its box spans every endpoint on all three axes). At the first step it gets a pair with each of
  the level's 2,366 statics; its own record fills with the four highest, and every other static gets a record of its
  own, numbered going down the statics' tops (all 2,366 in that order). `StaticMeshActor_568`'s top is 12.0250044,
  `_569`'s 12.0249996 (the engine's points: 1.28000247 and 1.28 times 4), so 568 holds record 1722 and 569 record 1769.
- The walker's box (2434) holds one record, full: the level's BSP mesh, a terrain component, the volume and
  `BlockingVolume_807` (the BSP's and the terrain component's own records were full already, with other moving
  objects). At step 450 its new pairs with 568 and 569 go to slot 1 of the statics' own records (bits 6889 and 7077),
  so 568's pair of actors is made first, whatever order the sweep found them in. At 451/452 both are let go (the
  statics' records keep the volume), and at 455 they go back into the same slots: 568 first again. This is the
  [569, rear on 568, front on 568, front on 568] at step 467 that gives 2.7.3's frame 234 on the layer.
- On 2.7.3 for Linux (scratch `dw/probes/bp-order8.cpp`): a body rising into two static slabs in one step lists the
  lower one first; with a kinematic box over both slabs' upper parts (its own record filled first by four higher
  statics) it lists the slab with the higher top first, even one float step higher (1.8050001 against 1.805), in
  either making order. The rebuilt Darkwalker scene (`dw/probes/dwrep.cpp`, game poses) lists 569 first as before;
  with the volume (`DW_KIN`), the body joining after the level's first step (`DW_LATE`) and three small kinematic boxes
  filling the terrain component's and BSP's records (`DW_FILL=3`) it lists 568 first at frame 225 and again at 227,
  as the game does. The volume or the late body alone does not.
- The scene's description is not it. The game's `NxSceneDesc` (`UnPhysLevel.cpp`) is the SDK default but for its
  gravity, timing and callbacks (flags `SIMULATE_SEPARATE_THREAD | DISABLE_SCENE_MUTEX`, no max bounds, no bounds
  planes, default pruning structures), plus a rigid-body compartment on Windows (CPU, cell 20, table power 8, settings
  inherited); physcall's `MakeScene` leaves out the separate thread and the compartment. The rebuilt scene with the
  game's flags and the compartment asked for (2.7.3 for Linux makes none) keeps 569 first.
- Not put in: the layer would have to keep 2.7.3's whole broad phase beside PhysX 3.4's, for every actor of the level
  from its first step: the sweep's order of adding and letting go (with which box comes first), the store's records,
  their chain and free list, and pairs PhysX 3.4 does not report (a kinematic volume with each static). Here it decides
  on a 4.8e-6 difference of two hulls' tops in 2.7.3's bounds, and on six other moving objects having filled two
  statics' records before the walker came.
- The Hellbender's landing (drive-hellbender) has the same source. In the game (`dw/r3/dwbp-hb2.txt`, `-hb3.txt`, a
  client as the certificate runs it) its hull box touches `TerrainComponent_615`, `_616`, `_620` and `_621` (scene
  actors 118, 119, 123, 124) in step 207, and its body's list there is, head first, 620 (made at step 183), 615, 616,
  621 (made when it joined: pairs of actors at step 170, contact pairs by 171). When its box joined, its six pairs went to two records of its own from the free
  list: the first popped (2716) took the BSP, 616, the volume and 615, the next (2647) took 621 and 620; listed by
  record number, the pairs of actors were made 621, 620, BSP, 616, 615, and the fields' contact pairs joined the
  head in that order. The layer (a temporary print of its final order, scratch `dw/r3/remap-patch.py`,
  `layer-final-base.txt`) makes the same pairs at its steps 183 and 169 and solves 620, 621, 615, 616: the three made
  when the body joined go lowest top first. With 2.7.3's order forced on those pairs (the same patch, a test only)
  frame 103 comes to the reference: v 3.676 2.731 61.215 against 3.683 2.747 61.217 (the layer 3.571 2.820 61.050),
  the spin equal to the printed digits, and the first parting over 0.01 moves from frame 104 to 119. The gas frame's
  creep stays negative (-0.0368 against the reference's +0.0287) and the course's furthest stays 90.6.
- What a shadow of 2.7.3's broad phase would follow (the hooked reference, `dw/r3/dwbp-{dw,hb}-ref{,n}.txt`, counts
  per step of the primary scene; `cntsum.py`). Darkwalker (server): 2,434 boxes and 2,717 pairs (2,431 records) from
  the first step, then 0.03 pairs made and 0.02 let go a step (peaks 6 and 2; 27 of 822 steps change anything).
  Hellbender (client): 2,564 boxes rising to 2,604, 3,310 pairs to 3,651, 2,605 records to 2,722; 1.51 made and 1.05
  let go a step (peaks 248 and 44). The walker's order needs six moving boxes in the BSP's and a terrain component's
  records before it came; the Hellbender's needs its two records off the free list in that order: 2716 freed in the
  step it joined and 2647, free since before step 161. The nudged references (the
  followed vehicle's start 0.1 further) keep every record and both orders.

## The hulls from the packages, as the retail game reads them

- The retail game is built with NxQuickLoad (`USE_QUICKLOAD_CONVEX`, the engine's default): a hull a package holds is
  three dwords for NxQuickLoad's allocator and then a hull as `NxCookConvexMesh` writes it, handed to the SDK's
  `createConvexMesh` behind the three dwords. The layer now has the same calls (`NxQuickLoad.h`; its allocator passes
  every block on, its cooker writes the three dwords as 0) and its `createConvexMesh` reads PhysX 2.7.3's cooked hull
  besides its own.
- The 2.7.3 hull, as libPhysXCore.so's loader reads it (cooked hulls of the library for Linux traced write by write
  against it): after "NXS" and the byte order, a "CVXM" chunk of version 3, a dword of flags and two chunks, "CLHL"
  and "CVHL" (version 5). Six counts (vertices, triangles, edges, polygons, ring entries, edge-polygon entries), the
  vertices, the triangles (each polygon a fan from its first vertex), a word that says the normals are floats, a
  normal per vertex and the hull's centre, then the polygons, 36 bytes each: the vertex count, where its ring and its
  edges start (as addresses, against two base addresses stored further on), its plane and its extent along the normal.
  Then the rings, each ring step's edge, the two base addresses, the edges as vertex pairs (sorted), their normals,
  flags, polygon counts and offsets, the two polygons of each edge, a "VALE" chunk (each vertex's neighbours over the
  triangles), the triangles' collision tree (its size first), the geometric epsilon, a bounding sphere, the bounds,
  the mass at unit density (or -1), then the inertia about the hull's origin and the centre of mass, and for a hull of
  more than 32 vertices a support map ("SUPM", "GAUS"). Index lists are bytes, words or dwords by their largest index,
  written first.
- Taken as they are into the PhysX 3.4 mesh: the vertices, the polygons (planes and rings, in their order: PhysX 3.4's
  own builder would move the largest polygon first), the bounds, the mass, inertia and centre (both libraries keep
  the inertia about the origin); the layer's read-back gives 2.7.3's triangles. Made by PhysX 3.4 from those: the
  edges and the polygons of each, each polygon's lowest vertex, the polygons of each vertex, the support map and its
  neighbour lists of a large hull, the inner sphere and box (`ConvexMeshBuilder::buildAsCooked27`). 3.4's rule for
  edges gives 2.7.3's stored edges and edge polygons for every hull of vCTF-Sandstorm.
- One of vCTF-Sandstorm's hulls (`S_NEC_Lights_SM_Walllight02` at scale 5) has a vertex on no polygon and two on an
  edge (on two polygons); PhysX 3.4's builder refused it ("does not have vertex-to-face info"), so the engine cooked
  it again. It is kept now: such a vertex takes the polygons it is on (only the newer contact generation reads them).
  Its first triangle is the only one of the map's 1,721 hulls that is not its polygon's fan: (0, 16, 1) where the fan
  is (0, 1, 16), three points on one line.
- The engine takes data of 2.7.3's version as current for hulls (`CachedHullDataUsable`: the brush volumes, the
  level's static-mesh hulls, a body setup's), as the retail game does; data the layer cooks keep its own version, so
  a package saved by this build's editor is cooked again by the retail game. The engine cooks an element again when
  the library cannot read its cached data, with NxQuickLoad as without it.
- Measured on vCTF-Sandstorm (the three open courses' map: 1,294 sets, 1,721 hulls), against the retail hulls as the
  reference build reads them (`createConvexMesh` of 2.7.3 for Windows behind the three dwords): before, no hull equal
  in vertex order and 148 as sets (volumes 91 of 812, static meshes 57 of 909, the largest 6.31 apart in the
  library's units); now all
  1,721 read from the package and equal to the bit in order. The package's bytes read by the layer and by the 2.7.3
  library for Linux (scratch probe `hullread`): vertices, triangles, polygon rings and planes, mass, inertia and
  centre the same for all 1,721; the bounds come back from PhysX 3.4's centre and extents (53 to the bit, the rest
  within 6e-5). A body of density 1 of each hull: the same mass; its centre within 3e-5 and its principal moments
  within 1e-6 relative for most, up to 1.3 % for volumes far from their origin (the layer moves the inertia to the
  centre in float, 2.7.3 in x87 extended precision: BlockingVolume_47, its centre 261 of the library's units up,
  9.625 against 9.75).
- The whole certificate against 385e9ffb (the same records as the integration's, reproduced to the byte): physcall over
  the layer the same to the byte (75,148 lines: its cases cook from points); calls 142 of 2,450 differing as before.
  The three open courses do not move: the Darkwalker 245.9 (its record the same to 0.01 until frame 312, its first
  parting at 240 unchanged), drive-hellbender 90.6 (the same record), leviathan-viper 41.2 (the same until frame 40,
  after its parting at 29). Thirteen records change: the life rings of `stranded` become equal (K3 37.7 to 0.2, K4
  50.2 to 24.9: E2 covers nothing and goes), carbonfire.K1 785.2 to 632.3, nightshade 70.8 to 70.3, debris.T 94.2 to
  92.1, carbonfire.K2 2.9 to 2.8. Away:
  - the older Cicada 92.2 to 112.7 (fails): its first strike on a structure at 11.18 s (z 1378) leaves it closer to
    the reference than before (its speed off by 0.004, 0.185, 0.023 against 0.021, 0.331, 0.038); left alone it falls
    onto the structure again at 12.88 s from 0.20 off (0.33 before) and bounces at vx 159 where the reference does 231
    (231.7 before). The Cicada's own shapes are boxes, balls and capsules (no vehicle has a hull: a run that makes
    all seventeen cooks none); on the structure's hull, now 2.7.3's, the layer makes their contacts with PhysX 3.4's
    generators but for a capsule's (B1, `contacts.*`).
  - the older Manta 27.1 to 50.6 (fails): its first parting, the landing on the platform at frames 169 to 174 (vz
    -200.4 against -205.2), is the same on both to 0.002; the head leaves the base at frame 175, 2.08 off.
  - deaths.G0 43.0 to 125.9 (fails), G1 94.5 to 94.9, G3 745.1 to 746.2: the gibs leave the dying body 21 units a
    second off the reference's on both (G0: -199.7 against -220.7), the same on both until their first bounce, 11.6
    units off.
  - carbonfire.K0 616.5 to 630.0 (E3, within 787.4): from the level's first push at frame 42 its speed differs from
    the base's in the sixth digit (on the level's hulls); it parts at frame 664 on both.

## The triangle meshes from the packages, as the retail game reads them

- A level holds its BSP's triangle mesh and those of the static meshes it collides with per triangle, cooked by
  PhysX 2.7.3, under the same version as its hulls; the retail game reads them with `createTriangleMesh`. The layer
  cooked them again at load from the engine's description (its cooker cleans and welds within 0.001). On
  vCTF-Sandstorm: the BSP (2,687 vertices, 4,925 triangles in the package) and one static mesh per triangle
  (`S_UN_Rock_SM_LongRock`, 1,755 and 3,362). The layer's BSP had 2,671 vertices (14 points welded that 2.7.3
  keeps apart), 12 of its 4,925 triangles not among 2.7.3's, and the convex edges of 180 triangles otherwise; the
  rock was the same.
- The 2.7.3 mesh, as libPhysXCore.so's loader reads it (cooked meshes of the library for Linux traced write by write
  against it): after "NXS" and the byte order, a "MESH" chunk of version 1, its flags (1 materials, 2 a face remap, 4 a
  hardware mesh, 8 and 16 the triangles' indices as bytes or words), the convex-edge tolerance, the height-field axis
  and extent, the counts, the vertices (renumbered in the order the triangles first use them) and the triangles
  (in the cooker's order), the materials, the face remap, the counts of convex parts and of flat parts (coplanar
  neighbours), each triangle's part numbers where there are parts, the triangles' collision tree, the geometric
  epsilon, a bounding sphere, the bounds, a mass with inertia and centre, and each triangle's edge flags, in PhysX
  3.4's bits (silhouette edges 0 to 2, convex edges 3 to 5); a hardware mesh's pages ("PAGE") follow.
- Taken as they are into the PhysX 3.4 mesh: the vertices and the triangles in their order, the materials, and each
  triangle's convex edges, followed through PhysX 3.4's reordering of the triangles for its tree
  (`PxCookTriangleMesh27`; the silhouette bits are 2.7's own and stay out). Measured from vCTF-Sandstorm's bytes
  (scratch probe `meshread`): the BSP and the rock come back with the stream's vertices in order, all their
  triangles and all their convex edges; 2.7.3 for Linux reads the same.
- The engine takes them as current under 2.7.3's version (`CachedPhysDataUsable`, now for hulls and triangle meshes)
  and cooks a BSP or a static mesh again when its cached data cannot be read.
- The whole certificate against the hulls' commit: calls the same (physcall over the layer, natively and on the page,
  the same to the byte); of every record only `stranded`'s changes, K4 from frame 286 (past its parting at 279):
  24.9 to 24.8. Nothing moves away. Seven maps loaded (vCTF-Sandstorm, DM-CarbonFire, WAR-Torlan, DM-Morbias,
  CTF-FacingWorlds, DM-Deck, DOM-Condemned) cook no hull, BSP or static mesh at load and read every one; vCTF-Sandstorm
  loads in 0.70 s (1.02 s before both commits, six runs each in turn).

## The export sorter walks a field chain without nesting

- Every `SavePackage` sorts its exports for seek-free loading with `FExportReferenceSorter`, whose constructor alone
  runs `ProcessStruct` over the core classes. It followed `UField::Next` by recursion: a struct's `Next` through
  `operator<<` and `ProcessStruct`, any other field's from inside its own `Serialize`, so each field of a chain nested
  one level deeper. Native, deepest levels of the sorter's functions and stack bytes below `SavePackage`: 598 and 40,588
  in any save (`Object`'s 309 fields), 887 and 71,852 for `UTGame.u` (`UTPlayerController`'s 592).
- A page saves its local shader cache at the first tick of a visit with no copy of its own: the shipped one has none of
  the post-processing global shaders (`UT3PostFX*.cpp`), which every start compiles then. On Safari that save ran the
  engine thread out of stack (`RangeError: Maximum call stack size exceeded`, `operator<<` and `ProcessStruct` over and
  over) before the file was written, so no visit got a copy of its own and every visit crashed. WebKit headless does the
  same from `JSC_maxPerThreadStackUsage=393216` down (it runs at 458752), with the same stack.
- Now a chain is processed in a loop (`ProcessFieldChain`). What each field does after its `Next` waits in a list and
  runs last first once the chain is done, the recursion's order: a struct's rest (`FinishStruct`), any other field's
  references after its `Next`, from a second `Serialize` in which `operator<<` hands on only those
  (`SerializeFieldPass`). Deepest now: 24 levels and 1,980 bytes in any save, at most 77 levels (`UTMT_Content.upk`) and
  5,212 bytes (`UTGameContent.u`); WebKit saves and runs on at 196608.
- The same exports in the same order: the local shader cache, `Core.u`, `Engine.u`, `UTGame.u`, `UTGameContent.u`,
  `NodeBuddies.upk`, `EditorMeshes.upk`, `UTMT_Content.upk` and the map `EnvyEntry.ut3`, saved by both builds from one
  seeded tree, are the same to the byte apart from each save's new GUID (LZO-compressed ones compared expanded: their
  compressed bytes differ between two runs of one build too), and Epic's recursion run beside the loop in one process
  gave the same order for each.

## The Video page: the resolution prompt, HDR Output, a test pattern

The report (a page in Chrome on Linux, a display at least 5120 wide, HDR on): HDR Output ticked and applied was unticked
again when the page opened, after a prompt that the resolution had changed, and the resolution entry said 4096 wide.
Reproduced in headless Chromium in a window of 4096x2304 CSS pixels at a device scale of 1.25, a 5120x2880 display
scaled by 125% (the canvas 5120x2880 device pixels), with the page's HDR answer given by an init script
(`(dynamic-range: high)`, `drawingBufferToneMapping`).

- **The prompt and the 4096.** SDL's Emscripten driver has one display mode, the screen in CSS pixels
  (`emscripten_get_screen_size`; `DUMPAVAILABLERESOLUTIONS` printed `4096 x 2304`), while the frame is the canvas in
  device pixels. The Video page sets its entry to the viewport's size, which the list lacked; the box showed the
  list's one entry, and Apply compared 4096x2304 with the 5120x2880 it had started from, asked whether to keep the new
  resolution, and on Accept wrote `ResX=4096`, `ResY=2304` to `[SystemSettings]`, which a page ignores. Chrome's own
  limit is not it: this Chromium gives a 5120 or a 6000 wide canvas the drawing buffer it asks for, and a larger one
  7680x4320 at most. On a page the RHI now lists the frame's size (`GetAvailableResolutions`): the entry shows
  5120x2880, Apply asks nothing and writes nothing. Native lists the display's modes as before.
- **HDR Output was never saved on.** A check box publishes the words of `GTrue` and `GFalse`
  (`UICheckbox::SaveSubscriberValue`), and the HDR fields were set with `appAtof`, which reads "True" as 0: ticking the
  box wrote `[HDR] Enabled=False` at once, and the page showed that when it was built again. The prompt had nothing to
  do with it. The post-processing's check boxes went through `PostFXSetValueString`, which knew the English words;
  both now read the words, localized ones too (`BooleanWord`). Ticked on the page: `[HDR] Enabled=True` at once, the
  console's `HDR` line says 1, the page opened again shows it ticked, and the next start's frame is HDR. The data
  store is the same code natively: the Linux build on a private X server, HDR on through `-ini:`, writes
  `Enabled=False` as the box is unticked and `Enabled=True` as it is ticked again.
- **The test pattern.** `HDR PATTERN` replaced the whole frame with boxes and bars that said nothing of what to do, and
  had no entry in the menu. Now it is a panel over the frame's left half with a line of text for each test, the two
  values and how to close it (`analysis/hdr.md`, "The test pattern"): a bar from paper white to Max Brightness in even
  steps of PQ's signal, the box test kept beside it, and, where the platform gives the desktop's white, two whites to
  match. Both Max Brightness tests point at one value from two sides: on a display of 650 nits with paper white at
  203, a setting of 3000 leaves the bar's last 57% flat (1000: 27%; 650: none), and the inner box is lost in the outer
  one from 650 on.
  - The Video page's options keep their sliders in the right half of the frame, so the panel goes left and the
    sliders stay in sight; arrow keys and the mouse move them under the pattern, which shows each step.
  - On a page the game's white is the page's white (the encode pass puts paper white at the page's 1.0), so a patch of
    one beside the other would always match: there Paper White only scales the headroom, and its line says to set it
    to the system's SDR white in nits, which makes Max Brightness read in the display's nits.
  - The entry is a check box bound to `<Registry:HDR_Pattern>`: the pattern shows while it is ticked and on screen.
    No script knows of it; a check once a frame turns the pattern off when no entry bound to it is shown (another
    page, Back, the menu closed), and makes the entries show the pattern's state after Esc or the console changed it.
  - Esc and Enter close it in `UGameViewportClient::InputKey`, before the interactions: the menus' scenes close on
    Esc's release, so the release of the key that closed the pattern is held back too.
  - HDR Max Brightness goes to 4000 (2000 before): displays of 3000 nits and more are sold, and a setting above
    a display's peak is what the pattern has to show.
  - A page keeps `HDR DUMP`'s files in memory: at 5120x2880 (177 MB each) the engine stopped while writing the
    fourth, so the pictures were taken at 1920x1080.
  - Checked on the page at 1920x1080 (`hdrcheck.py --pattern`, Max Brightness 650, 1000 and 3000): the bar's ends
    and middle and both boxes within 1% in HDR10 and scRGB, the rest of the frame the back buffer's within 0.1%. The
    entry ticked shows the pattern, the slider moves under it (1000 to 1050), Esc closes it and leaves the page open
    with the entry unticked, the Audio tab and Back close it, the console's pattern closes on Esc too, and `[HDR]`
    holds no trace of it.
  - The same natively (the Linux build on a private X server, `-HDR -HDROUTPUT=Preview`, the pattern from the
    console): the bar's ends and middle and both boxes within 1% at 1280x720, and Esc closes the pattern with the
    main menu left as it was. The rest of that frame differs from `-back.pfm` in 12% of its pixels: it was drawn
    with 4 samples a pixel, the page's with 1, whose frame matches within 0.1%.
- The front end's targeted units on the page built from this branch (its `BaseGame.ini` laid over the served one):
  `ut3 boot`, `ut3 config`, `ut3 input` and the new `ut3 hdr menu` (HDR Output saved with no prompt and the
  resolution the canvas's; the test pattern from the page, under the slider, closed by Esc and by Back), 18
  passed.

## Total conversions

Retail 2.1 runs a total conversion with `UT3.exe -mod=..\<folder> -solomod` (Renegade X beta 0.55's launcher and The
Haunted 3.0's readme give exactly that; both packages are of engine version 3809, so 2.1). The archives put the
folder beside `UTGame` in the user folder (`My Games\Unreal Tournament 3\Renegade`, `...\HauntedGame`), which the
relative `..\<folder>` reaches through the user folder's mapping of the install's paths. None of Epic's sources here
has the switch; what retail does was read from its `UT3.exe` (the code that reads `MOD=` and the 37 places that
call it):

| Retail | This tree |
|---|---|
| The folder: `MOD=`'s value, with a `\` at its end; one that starts with `..` or names a drive is taken as it is, any other lies under `..\UTGame\` | `appModDir()` (`UnMisc.cpp`); a leading separator counts as absolute too |
| `appInit`, once `GConfig` is made: the folder's `Config\*.ini` (else its `*.ini`); one named `Default<X>.ini` or `UT<X>.ini` for Editor, EditorUserSettings, Engine, Game, Input, UI, MapLists or Vote replaces both of the game's names of that pair (`----> Replacing %s with %s`), so the outdatedness check generates and keeps the ini in the conversion's folder; any other is registered under `..\UTGame\Config\<name>` and read from the conversion's file | the same; MapLists and Vote are matched and left alone, since this tree reads them by the game's names only (retail too: no class reads its own globals for them) |
| `FConfigFile` carries two more flags: such an ini is written back to the conversion's folder or its `Config` | `ModRoot`, `ModConfig` (`FConfigCacheIni.cpp`) |
| `FMapPackageFileCache::CachePaths`: the folder's `Published` (`Unpublished` for the editor, the cooker and `-useunpublished`), searched whole for packages | the same |
| `appInit`: `<folder>\Localization` appended to `LocalizationPaths` | the same |
| `FindDownloadableContent`: the game's `Published\CookedPC` and then the folder's `Published\`, each sub-folder a mod | the same |
| The local shader cache is `<folder>\Shaders\ModShaderCache-<platform>.upk` | `GetShaderCacheFilename` |
| A movie and its subtitle timings: the folder's `Movies\` first | `LibavLocateMovie`, `LoadSubtitles` |
| The splash: the folder's root, then its `Splash\` | `appGetSplashPath` |
| `UTProfileSettings::ResetKeysToDefault`: `<folder>Default<Name>.ini` (at the folder's root, not in `Config`) when there is one | the same |
| `UTUIDataStore_MenuItems` (the menus' game modes, maps and mutators; the merge in the function at `0x0068bc80`): an ini in memory is read by its own path, one from disk as `UTGame\Config\<name>` unless one in memory has that name; `-solomod` takes only those in memory | the same, those from disk listed first as in Epic's source (retail lists those in memory first) |
| The cooker, UnrealEd's mod publishing and the script compiler's mod paths | not ported (no build cooks mods) |

`-nomovieintro`, which Renegade X's launcher gives when it joins a server, holds `nomovie` and so turns every
full-screen movie off in retail as here (`appStrfind`).

Epic's source reads every ini in memory as `UTGame\Config\<its name>`, so a conversion's main `UTGame.ini`, which
lies in its folder, was read as the game's: Instant Action listed UT3's game types and started UT3's games, and where
the game's own `UTGame.ini` had not been made yet (a new profile) the list held no official mutator and failed its
check. With retail's merge
Renegade X's Instant Action lists `RenXGame.Renegade` and The Haunted's its own four types, each beside Jailbreak (a
mod in the game's `Published\CookedPC`, installed for a conversion as for the game).

Renegade X's front end level opens its own main menu (`RenX_UI.Scenes.RenX_Menu`) and not its title screen, the scene
whose script (`UTUIFrontEnd_TitleScreen.Initialized`) switches the menus to `UI_Skin_Derived.UTDerivedSkin`; the skin
stays the one `DefaultUI.ini` names, `UI_InGameHud.UTHUDSkin`, built on the engine's default skin, and the game's
scenes its menu opens (Instant Action, Settings) draw the default texture where their styles are missing. The
Haunted's front end opens its title screen and its menus draw as the game's. Not seen in retail's exe here (it reads
LZO packages only).

Both conversions run in the page (headless Chromium on the GPU, a new profile): The Haunted's menu over `THFrontEnd`
and `TH-Canyon` with `HauntedGame.TH_Game_Coop`, Renegade X's menu over `RenXFrontend` and `Renegade-Horologe` with
`RenXGame.Renegade`, each conversion's shader cache loaded as the local one (The Haunted's 11,478 shaders of 2,596 materials, Renegade
X's 14,150 of 2,061) and no material compiled at load.

Each conversion's `DefaultEngine.ini` is based on the game's (`BasedOn=..\UTGame\Config\DefaultEngine.ini`), so it
runs on the game folder's engine settings where it sets none. The game folder carries foxMod, so it stands for an
install where foxMod went in before the conversion, and a conversion takes foxMod's settings: Renegade X runs foxMod's
viewport client, and foxMod's game settings store holds the `UTGameSettings` tag before The Haunted's own asks for it
(`Failed to register data store (UTGameSettings)`; its Instant Action lists its own modes all the same). That is
deliberate: the conversions' inis and the folder's are left as they are.

## Stride 0 and one position for every pass: two Direct3D 9 rules the OpenGL renderer lacked

Safari (WebGL 2 on Metal) left whole surfaces and models undrawn and drew floors in flickering blocks. Both were
rules of Direct3D 9 the renderer did not keep.

- Stride 0. Direct3D 9 reads a stream bound with stride 0 at its first entry for every vertex and every instance.
  The local vertex factory binds the one-entry white `GNullColorVertexBuffer` that way for every mesh without
  colours (BSP, brushes, decals, CPU-skinned and dynamic meshes); no other stream of the engine has stride 0. OpenGL
  takes stride 0 as "tightly packed", and the draw read past the buffer: Safari refused it ("Vertex buffer is not big
  enough for the draw call"); in Chrome vertex 0 read the white and every other vertex (0,0,0,0) (a WebGL probe of
  eight vertices, ANGLE on Vulkan and on SwiftShader alike; Direct3D 11 defines such reads as 0).
- Such an attribute is now off, and its current value is the stream's first entry as OpenGL would convert it
  (`SetConstantAttribs`, `glVertexAttrib4fv` when the value changes): one value for every vertex and every instance,
  in both binding paths and in an OpenGL ES 2 session without instancing. Each buffer keeps its first 16 bytes as
  written for it.
- Two other ways were measured in a WebGL page (median of 7 samples, ms; 4,000 draws of two triangles / 300 draws
  of a 7,200-triangle grid / 4,000 small draws, the program switching at every draw): stride 0 as it was 3.5 / 8.3 /
  10.6; a divisor no instance count reaches (0x7FFFFFFF) 902 / 79 / 519, as ANGLE on Vulkan emulates it at every
  draw (in the game it made DM-Deck's frames up to 3.4 times as long); divisor 1 3.4 / 8.0 / 9.6, which an
  instanced draw would have to raise to its instance count; the current value 2.9 / 6.5 / 11.0; a stream of colours
  2.7 / 7.2 / 11.1. SwiftShader, 600 small draws: 22.2, 34.7, 70.1, 17.8, 20.3.
- The rest of the streams' arithmetic against Direct3D 9: the base vertex goes into each pointer as
  `BaseVertexIndex * Stride`, instance data starts at its first entry, and the user-pointer draws' declarations
  (particles, simple elements, tiles, filters) read stream 0 only, the one stream such a draw sets.
- One position for every pass. The passes after the depth-only pass test `CF_LessEqual` against its depth
  (SceneRendering.cpp). Direct3D 9 makes that safe by computing one position for one expression in every shader;
  GLSL promises it only for an invariant output, and Metal's compiler rounded the passes apart. Translated vertex
  shaders now declare `invariant gl_Position` (GLSL ES 3.00 and 3.30). No input or other output is declared
  invariant, so no stage has an invariance to match (ESSL 1.00's gl_FragCoord rule included). All 82,547 shaders of
  retail's two caches (RefShaderCache, ShippedShaderCache) translate, compile and link with a partner, as 3.30 core
  and as ES 3.00 (glslcheck on Mesa 26.2 llvmpipe).
- The program cache's version is 6: ProgramBinaries.bin held programs linked from the old text. The pair lists are by
  bytecode and stay; a page keeps no program binaries.
- Pictures, Chrome (ANGLE on Vulkan, Quadro P620), nine views (DM-Deck 5, WAR-Torlan 4, a spectator put there by
  TELEPORT, texture streaming settled, the game paused): each rule switched off and on again in one paused frame (a
  diagnosis build's `GLDIAG`). Stride 0 changes no pixel of the scene at any view, UT3GL's and SimpleGL's (WebGL 1,
  no vertex array objects) alike: their materials do not read the vertex colour. The invariant position changes 0 to
  238 pixels of 2,073,600, single pixels along edges. The Direct3D 9 reference (the windows-ref build under wine)
  draws the views as the page does, but for DM-Deck's pillar light strips, which the page draws dark with or without
  either rule (not chased here). `-glcheck`: no OpenGL error in a draw.
- Frame times, Chrome (ANGLE on Vulkan), the diagnosis build with each rule switched off and on in one session at each
  of the nine views (three 8-s stretches each, off on on off off on; this VM's other work moved frame times between
  runs by 10 to 140 %, so separate builds in separate runs could not show a few percent). The best stretch, which an
  outside burst can only lengthen: stride 0 -4.0 to +5.5 % (mean +0.4 %), the invariant position -8.4 to +5.5 % (mean
  -1.3 %); the median stretch -8.3 to +7.0 % and -4.9 to +12.5 %, but for DM-Deck's d-s2 with stride 0 (+39 %, a burst
  on two stretches). Neither rule costs a frame time this noise can tell from 0. Direct3D 11 (Windows) was not
  measured here.

## Portraits black or green where the driver compiles in parallel

- A character's portrait (the HUD shows it beside a teammate's report) is drawn once, when the character is built:
  `UUTCustomChar_Data::MakeCharPortraitTexture` draws the merged mesh before a background into a 256x256
  `PF_A8R8G8B8` render target (`bRenderOnce`), the scene renderer's last pass copies scene colour into it through
  the gamma correction shaders (the portrait has no post-process), and `ConstructTexture2D` reads the target back
  into a `UTexture2D`. The target is cleared to its `ClearColor` when it is made: green, `(0,1,0,1)`.
- Where the driver compiles in parallel (`KHR_parallel_shader_compile`), the OpenGL renderer leaves out a draw whose
  shader pair is not complete and draws it in a later frame. A pair linked ahead, as a family's package loads, counts
  as complete only once a frame's start has asked the driver (one question a frame), so the first draw of a pair is
  always left out. In a portrait nothing is drawn again: without the scene's draws (depth, shadow depth, base pass,
  the lights) scene colour stayed black and the portrait was black; without the last copy as well, the target kept
  its clear colour and the portrait was green. Measured with a diagnostic build that counted each portrait's draws
  and read its pixels back:
  - in a page (headless Chromium on ANGLE's OpenGL backend, which has the extension as a Linux desktop's Chrome does;
    the tests' Vulkan backend has not, and holds the frame instead): seven bot matches (WAR-Torlan, CTF-Coret,
    VCTF-Suspense; two of them opened from the front end), 23 portraits: 5 green, 8 black, 10 correct, and the first
    portrait of every match wrong; with the tests' backend 5 of 5 correct;
  - natively (NVIDIA's OpenGL through an EGL surface, on its first run, before the driver's programs are stored):
    all 24 portraits of three bot matches green, 24 of 25 draws left out of each; a run with the stored programs
    (linked from their binaries, at once) all 8 correct.
- The textures are not the cause: the composite skin textures wait until every source is fully streamed in, and the
  read-back is the target's own level 0 after the drawing (`FlushRenderingCommands`), uncompressed. The
  `FCompositeTexture2DUtil: Source texture format mismatch [CH_All.Materials.T_CH_All_Placeholder_E]` warning comes
  from a mod's family (The Crucible's `CH_DHGargoyle_Male`): its emissive textures are DXT5, the placeholder DXT1, so
  that region of the emissive composite is skipped (no glow there), a check in the package data (unverified in the
  retail game).
- Now `GRHIDrawingOnce`, set on the rendering thread around the portrait's drawing, makes the renderer finish such a
  pair at the draw: it waits for a pair still compiling and compiles one first met there. After: eight matches in the
  page, 19 portraits, all correct, no draw left out; natively all 32 portraits of four matches correct (three first
  runs, one with stored programs).
- What it costs: in the page nothing measurable: a match's first portrait took 7.1 to 11.5 ms to draw
  (7.3 to 10.8 before, its draws left out), the others about 1 ms either way (median 0.9 against 1.0 ms); the pairs
  a portrait needs were linked ahead with its family's packages and complete when asked. Natively, on a first run, the
  portraits wait for pairs the driver is still compiling, before the match starts: a match's portraits 560 ms in all
  (median of three; 181 ms before), the first of a family up to 269 ms; with stored programs 346 against 361 ms. A
  frame without a portrait goes the way it went before: the flag is set only around a portrait.

## The simple renderer at two feature levels: WebGL 2 and occlusion queries

SimpleGL drew everything in the view's frustum: WebGL 1 has no occlusion queries, and its OpenGL ES 2 session had
none either. It now has a feature level, `[SimpleGLDrv.SimpleGLDynamicRHI] GLESVersion` (3 when absent;
`-SIMPLEGLES2` / `-SIMPLEGLES3` for one run), and a page gives it WebGL 2 at both levels (`analysis/gles-fallback.md`,
"Feature levels").

- **GLES3**, the default: an OpenGL ES 3.0 context natively (SDL's attributes, ES profile, 3.0), WebGL 2 in a page
  (`emscripten_webgl_create_context` with `majorVersion` 2, which is `getContext("webgl2")` and nothing else), and
  OpenGL ES 3.0's occlusion queries (any sample passed), the frame fences of a page and the base level of a texture
  whose levels are encoded on other threads. A native driver that gives no OpenGL ES 3.0 context gets GLES2.
- **GLES2**: an OpenGL ES 2.0 context natively, its calls and formats only, and occlusion queries through
  `GL_EXT_occlusion_query_boolean` where the driver lists it (the same calls with `EXT`, the same enums). In a page
  it is a clamp inside WebGL 2: WebGL has no such extension, WebGL 1 no occlusion queries at all.
- A page without WebGL 2 has neither renderer: the engine stops with "The browser gave no WebGL 2 context".
- The run logs what it got: `SimpleGL renderer: the GLES3 level in WebGL 2; occlusion queries OpenGL ES 3.0's`.

What the change needed beyond the context:

- `GOpenGLES2` meant two things: the OpenGL ES 2.0 API, and the simple renderer's own session (no translated shader,
  a draw without a program of the session's left out, no HDR frame). They are `GOpenGLES2` and
  `GOpenGLSimpleSession` now, and `GOpenGLES3Features` says whether OpenGL ES 3.0's features are taken. For UT3GL
  the three are FALSE, FALSE and TRUE, which is what every condition they replace evaluated to before.
- An occlusion query draws its box with the engine's `FOcclusionQueryVertexShader` and no pixel shader. The session
  left that draw out (it has no program for it), which cost nothing while there were no queries; with queries a box
  that is not drawn passes no sample and its primitive is hidden. The session has a program for it now (the box
  through `ViewProjectionMatrix`, colour writes off as the engine set them), with the engine's null pixel shader
  standing in for the missing one as UT3GL does. Lens flares' tile queries go the same way.
- The simple programs stay GLSL ES 1.00 at both levels: every OpenGL ES 3 context and WebGL 2 take that text, and
  the picture is the same program's.
- Half floats in a vertex stream stay off at both levels: a native session that falls back to OpenGL ES 2.0 does so
  once the engine has loaded its first meshes, which must then already have float coordinates.
- `-sMIN_WEBGL_VERSION=2` was tried for the page and gave Emscripten's same JavaScript byte for byte: the context
  request decides, and the link flag stays.
- The switch that gives the simple renderer UT3GL's session (translated shaders where it has no program of its
  own), `-gles3` until now, is `-SIMPLEGLTRANSLATED`: the GLES3 level's switch would have read as it.

**Measuring in the page.** UT3's page starts its frames on the worker's animation frames, and headless Chromium
shows a worker's canvas on a 120 Hz tick: a frame that takes between 8.3 and 16.7 ms counts as a 60 fps frame
(`packages/e2e/lib/frame-cost.js` says the same of every engine). Many views here run at 56 to 60 fps in every arm,
so the frame rate says little; what a frame costs does: the CPU time of the page's process (the engine's thread and
the page's other threads) and of the browser's GPU process, and the GPU's busy time, each per frame
(`lib/frame-cost.js`), with the meshes a frame from SimpleGL's own report (its mobile programs' draws; the
hand-written programs' draws, the occlusion boxes among them, apart). Every arm ran with `-glframesahead=0`. The
frontend's fixed-view benchmark lost its teleport on ut3 to the match's start, which puts every player at a start
again; it now waits for the player to be in play. Arms: this build at GLES2 (WebGL 2, no queries) and at GLES3, the
build before (SimpleGL in WebGL 1), and UT3GL from both builds; 1920x1080, the Quadro P620 shared with other agents'
runs, headless Chromium (ANGLE on Vulkan); at each map the player's start (the view the first run stood at), the
same place turned round, and on DM-Deck two open places; 20 s at each, two or three runs an arm, the arms in turn.

| View | meshes drawn a frame, GLES2 to GLES3 | frames a second, GLES2, GLES3 | CPU ms a frame, page | CPU ms a frame, GPU process | GPU ms a frame |
|---|---|---|---|---|---|
| DM-Deck, the start | 567 to 268 | 59.9, 59.5 | 27.4, 28.3 | 7.2, 7.0 | 4.5, 4.8 |
| DM-Deck, the start turned round | 2,683 to 260 | 37.2, 44.8 | 56.8, 41.7 | 19.0, 10.8 | 10.5, 4.0 |
| DM-Deck, the open middle (1088 2848) | 4,025 to 604 | 33.9, 55.0 | 61.7, 38.3 | 22.4, 12.2 | 6.9, 5.4 |
| DM-Deck, the open side (144 1472) | 2,406 to 907 | 40.4, 53.1 | 50.9, 41.6 | 17.1, 12.9 | 7.1, 6.0 |
| VCTF-Suspense, the start | 529 to 312 | 49.1, 58.0 | 37.8, 33.3 | 9.7, 9.1 | 6.3, 4.1 |
| VCTF-Suspense, turned round | 1,521 to 114 | 56.5, 59.5 | 34.5, 26.0 | 10.9, 6.2 | 5.0, 3.6 |
| WAR-Torlan, the start | 1,029 to 312 | 48.0, 56.6 | 43.9, 37.8 | 11.9, 10.5 | 7.9, 6.9 |
| WAR-Torlan, turned round | 122 to 54 | 59.9, 60.0 | 26.1, 27.8 | 5.8, 6.0 | 8.2, 7.6 |

Where the view sees far (DM-Deck turned round and its open places, VCTF-Suspense turned round, WAR-Torlan's
start), the GLES3 frame draws 7 to 38% of the meshes and costs the page 6 to 23 ms of CPU time less, the GPU process
1.4 to 10 ms and the card 1 to 6.5 ms. Where it does not (DM-Deck's start, WAR-Torlan turned round) the two are the
same within the runs' spread (2 to 8 ms between runs of one arm): the queries cost about what the meshes they hide
cost. The build before draws as GLES2 does (the page's CPU ms a frame at DM-Deck's start, open middle and open side,
VCTF-Suspense's and WAR-Torlan's starts: 26.4, 63.1, 58.0, 33.9 and 42.2, against GLES2's 27.4, 61.7, 50.9, 37.8
and 43.9).

SimpleGL's report counts the draws it leaves out (no program of its own for them): at GLES2 245 to 547 a frame at
the starts, up to 2,116 in DM-Deck's open middle; at GLES3 1 to 19. At GLES2 they are draws without a material
(`-simplecensus` at DM-Deck's start: 282 a frame, beside 11 of a material without a base texture, 12 of another
vertex factory and the height fog's pass), which at GLES3, where the occlusion boxes draw with their program, are
gone: mostly the boxes of queries a page at GLES2 cannot ask. The engine sets them up all the same
(`analysis/performance.md`, leads).

**SwiftShader** (Chromium's software WebGL, `--use-angle=swiftshader`, 1024x768, the start views). The frame is the
GPU process's: 4 to 7 s of CPU time a frame across SwiftShader's threads, about two frames a second. One run an arm.

| View | arm | frames a second | frame ms | CPU ms a frame, GPU process | CPU ms a frame, page |
|---|---|---|---|---|---|
| DM-Deck | the build before (WebGL 1) | 2.2 | 450 | 5,009 | 42.7 |
| DM-Deck | GLES2 | 1.9 | 536 | 4,913 | 49.8 |
| DM-Deck | GLES3 | 2.1 | 487 | 4,335 | 48.7 |
| WAR-Torlan | the build before (WebGL 1) | 1.8 | 565 | 6,696 | 62.5 |
| WAR-Torlan | GLES2 | 1.3 | 834 | 7,014 | 78.9 |
| WAR-Torlan | GLES3 | 1.4 | 719 | 6,449 | 72.5 |

The build before, in WebGL 1, ran faster here than either level in WebGL 2, at WAR-Torlan clearly (its seconds 1.6
to 1.9 frames against 0.9 to 1.6), on the same view; one run an arm, the cause not looked for.

With the frame fences a page holds by default (`-glframesahead=1`; every other run here had them off), GLES3 at
DM-Deck's start ran 2.5 frames a second (404 ms a frame, 4,135 ms of the GPU process's CPU), its seconds 2.2 to 2.6
against 1.9 to 2.4 without: no difference that one run each can show.

**The picture.** At each view GLES3 against GLES2 and the build before differ where something moves (the weapon's
idle sway, the arms, a node's beam, particles), on edges where the player's height settled a fraction of a unit
apart, and at DM-Deck's open middle in texture sharpness: there GLES3 has the sharper levels on the pillars and walls
(7.2 to 7.7% of pixels by more than 8 of 255 against GLES2's, which matches the build before to 0.2 to 1.1%). No
mesh is missing in any GLES3 shot. A lime-green quad stands in a DM-Deck doorway in every SimpleGL arm, the build
before included (below).

**Popping.** A primitive's query result is read a frame or more later, as UT3GL's is, and one whose result has not
come is drawn (`UpdatePrimitiveOcclusion`); a primitive that comes out from behind a wall can be missing for that
one frame, as in UT3GL: it is the engine's code, not the renderer's.

**UT3GL unchanged.** The constants it reads have the values every replaced condition had. At the three starts, the
build before against this one (three runs each):

| UT3GL at the start | CPU ms a frame, page: before, this | GPU process | GPU ms a frame | frames a second |
|---|---|---|---|---|
| DM-Deck | 30.9, 31.3 | 9.2, 9.7 | 8.44, 9.23 | 58.6, 58.6 |
| VCTF-Suspense | 33.7, 34.3 | 11.1, 10.9 | 8.17, 8.18 | 57.4, 56.8 |
| WAR-Torlan | 33.5, 37.8 | 11.4, 12.4 | 11.09, 11.24 | 53.8, 50.8 |

The runs of one build spread wider than the two builds' means are apart (WAR-Torlan's page CPU 27.8 to 43.5 ms a
frame before, 29.7 to 43.7 with this; VCTF-Suspense's 26.2 to 37.7 and 28.2 to 37.4). At each start a run of
either build comes out at one of two brightnesses (the sky alike): shots at one brightness differ between the builds
by 1.9 to 8.0% of pixels by more than 8 of 255, shots at the two by 18 to 34%, whether the builds are one or two.
Each build has both at each of the three starts.

**Natively** (the Linux build, `build-native`; DM-Deck, a bot match from its start with the player standing where it
spawned, which can differ between runs; a 1024x768 window, 200 s, the engine's 5-second frame rates after the
first; NVIDIA's EGL off screen):

| Session | Context | Queries | frames a second | meshes drawn a frame |
|---|---|---|---|---|
| SimpleGL, GLES3 | OpenGL ES 3.2 for the 3.0 asked | OpenGL ES 3.0's | 127.4 (122 to 135) | 465 to 468 |
| SimpleGL, GLES2 | OpenGL ES 3.2 for the 2.0 asked | `GL_EXT_occlusion_query_boolean` | 104.6 (101 to 108) | 579 |
| SimpleGL, GLES2, `-glwithout=occlusion_query` | the same | none | 49.5 (47 to 52) | 2,156 to 2,160 |
| UT3GL, `-gles` | OpenGL ES 3.2 | OpenGL ES 3.0's | 93.6 (91 to 96) | |
| UT3GL | OpenGL 3.3 | OpenGL's | 94.4 (92 to 96) | |

The spawn can differ, so the two levels' rows compare loosely; what the queries give does not: without them the
GLES2 session draws 2,160 meshes a frame, four times as many, at half the frame rate.

Mesa's software renderer held to OpenGL ES 2.0 (`MESA_GLES_VERSION_OVERRIDE=2.0`, under Xvfb) refuses the GLES3
request, and the run says so and goes on at GLES2: `SimpleGL renderer: no OpenGL ES 3.0 context (Could not create GL
context: GLXBadFBConfig); OpenGL ES 2.0`, then `the GLES2 level in OpenGL ES 2.0; occlusion queries by
GL_EXT_occlusion_query_boolean`; 7.3 frames a second, 246 meshes a frame. That context has no
`GL_EXT_shader_texture_lod`, and the run warns that what needs it will not draw as it should. No program fails to
compile or link in any of the six.

**The fog sheet in DM-Deck's doorway** (`-192 -832 -687 32800 0`, open). The quad is
`HU_Deck.Fogsheet.Materials.M_UN_Volumetrics_TexturedFogSheet_01_Goo`, an instance of
`EngineVolumetrics.Fogsheet.Materials.M_EV_FogSheet_Master_01`: unlit, translucent, emissive `Color` times `Color`
(the instance's 0.426 0.774 0.104), and an opacity that is mostly distance: `Opacity` (0.65) times a falloff texture,
times the pixel's depth over 4,000 units (`PixelDepth` x 0.0005 / `Distance` 2, clamped), times the facing ratio
cubed, all through `DepthBiasedAlpha` with a fade of (1 - 0.8) x 5,000 = 1,000 units of scene behind it. At the
doorway that is a few hundredths: UT3GL's faint glow. The simple renderer draws every pixel of it at 173 227 91, the
instance's colour written as sRGB, at alpha one. `-simplelog` says why: `Simple material
EngineVolumetrics.Fogsheet.Materials.M_EV_FogSheet_Master_01: base - (-1), colour UniformVector_1, normal -, mask
T_EV_FogSheet_CloudTex_02 (-1), ...; blend 2 unlit scene, ... 1 textures dropped`. `UnSimpleMaterial.cpp` walks both
inputs of a static switch, so the opacity's first texture is the overlay's cloud texture behind `UseTextureOverlay`, a
switch that is off: the compiled shader samples only the falloff texture, and the material is left with no alpha
source (a white texture times the colour, whose alpha is 1). With the walk fixed, the alpha would be the falloff
texture's red: the sheet half to fully opaque where UT3GL's is a few hundredths, because the simple program has no
depth, neither the pixel's nor the scene's. Matching the glow takes the static switches followed (about 25 lines), the
opacity's constant factors as the mobile shader's opacity multiplier (about 40), the pixel's depth in the program
(about 50) and the scene's depth behind a translucent draw, which an OpenGL ES 2.0 session cannot read (a depth copy
before the translucency, at GLES3 only: a new pass). Not done.

## Safari's endQuery deadlock and the switch that turns occlusion queries off (measured)

- Safari 27 stops a page for good in `WebGL2RenderingContext::endQuery`. The call holds the context's object-graph
  lock while it queues a microtask; since WebKit 307966@main the microtask's dispatcher is a garbage-collected cell
  (`JSMicrotaskDispatcher`, about 32 bytes, its own allocator), so the allocation can start a collection right
  there, and the collection's DOM constraint marks the context and takes the same lock (`WTF::Lock`, not
  recursive). The stuck collection has suspended the process's JIT worklist, so the page's main thread stops at its
  next collection. Every endQuery queues the microtask; no call pattern avoids it. Safari 26 lacks the change.
- On the owner's Mac (Safari 27.2) the render worker stopped there in 5 of 5 level loads, 1 to 40 s after Start.
  With no queries under the game's "Precaching..." screen it stopped in 5 of 5 matches instead, 3 to 10 s after the
  match began; with the query calls stubbed out it never stopped.
- Why fewer queries are no cure: a collection starts at the next allocation slow path after its trigger. In a
  match the render worker queues 120 to 600 microtasks a frame (7,000 to 30,000 a second): 4 to 19 KB of dispatcher
  cells a frame against 1.3 to 3.7 KB of everything else its script allocates (Chromium's figure), so about three
  collections in four start inside endQuery. The hang rate goes as endQuery's own allocation divided by the
  collector's young-generation budget: cutting queries by a fraction x stretches the seconds to a hang by 1/(1-x),
  and cutting the rest of the allocation leaves it where it was. A match of an hour would need about a thousandth of
  today's queries. The local WebKit (Playwright's MiniBrowser, WebKit main of 2026-05-04, main thread) deadlocks the
  same way with a page of n queries a frame once collections come often (`JSC_slowPathAllocsBetweenGCs=50`): n =
  1,000, 300 and 100 in 3 of 3 runs within 1 to 11 s, n = 10 in 2 of 3, n = 0 in none of 5.
- Grouping more queries and skipping them under the loading screen were built and measured (they cut the queries
  under the screen to none and a camera cut's from 2,208 to about 830); neither changes the rate in play, and
  skipping the world under the screen moved first-draw costs to the first visible frame (DM-Deck: frames of 0.6 to
  1.1 s at the match's start in 4 of 5 runs, 0.12 to 0.22 s before). Not kept.
- Kept: `-NOOCCLUSIONQUERIES` sets `GIgnoreAllOcclusionQueries` for the run (the variable `TOGGLEOCCLUSION`
  switches): no query is asked of the GPU or read, every primitive in the view frustum is drawn, and the occluders'
  depth-only pass is left out (`RenderPrePass` runs it only while occlusion testing). Both renderers. A switch, not
  an ini key: a `-ini:` value is saved with the ini and would outlive the session. The page offers it as a launcher
  option for whoever plays in Safari; nothing detects the browser.
- What it costs (headless Chromium, Quadro P620, ANGLE on Vulkan, 1920x1080, bots; the same build with queries
  switched on and off every 8 s at one spot, two rounds; GPU time from a timer query around each frame; draws
  include the query boxes):

  | Spot | Draws a frame | Render thread ms | GPU process CPU ms | GPU ms | Frames a second |
  |---|---|---|---|---|---|
  | DM-Deck, indoors | 1,288 -> 2,767 | 15.6 -> 22.7 | 13.5 -> 19.3 | 14.9 -> 16.9 | 49 -> 38 |
  | DM-Deck, the open end | 885 -> 757 | 10.2 -> 8.0 | 9.0 -> 8.3 | 11.8 -> 10.1 | 58 -> 59 |
  | DM-Deck, indoors | 1,492 -> 3,436 | 13.9 -> 36.1 | 12.2 -> 22.5 | 16.2 -> 24.0 | 50 -> 26 |
  | VCTF-Suspense, facing out | 908 -> 668 | 11.7 -> 10.1 | 10.4 -> 9.4 | 12.3 -> 9.3 | 58 -> 59 |
  | VCTF-Suspense, turned round | 631 -> 1,658 | 9.9 -> 16.0 | 8.7 -> 14.6 | 11.2 -> 12.0 | 60 -> 47 |
  | WAR-Torlan, high | 2,113 -> 1,319 | 19.2 -> 18.1 | 14.8 -> 13.9 | 19.6 -> 14.5 | 42 -> 43 |
  | WAR-Torlan, on the ground | 1,404 -> 1,557 | 20.2 -> 22.3 | 15.5 -> 17.6 | 17.4 -> 14.5 | 41 -> 39 |

  Open views get a little cheaper (no queries, no depth pass); enclosed ones draw everything behind their walls.
  On Windows a draw costs more in the GPU process (ANGLE on Direct3D 11): not measured there.
- What else reads the results: the sun flare of WAR-Torlan and WAR-OnyxCoast (`LF_SunFlare_Torlan_01`, the only
  flare on the maps looked at; DM-Deck and VCTF-Suspense have none) maps any coverage to 1.0, so it is hidden only
  when its query sees nothing; with the switch it shows through roofs and rocks whenever the sun is in view. Dynamic
  shadows' frustum queries go too (every shadow in the frustum is drawn). Actors behind walls count as rendered
  (`LastRenderTime`): corpses stay longer, pawns behind walls get high-detail hit effects, weapon attachments keep
  animating; no game rule reads it.

## The page is WebGL 2 only

- Both renderers already asked for WebGL 2 alone (`majorVersion` 2 in `InitContext`; "The browser gave no WebGL 2
  context" when there is none), but the link still allowed WebGL 1 (`-sMIN_WEBGL_VERSION=1`, from the time SimpleGL
  drew in WebGL 1), so Emscripten's loader kept a `getContext("webgl")` branch no call reached. The page link
  (`Source/Launch`) and UT3GLDrv's options now take `-sMIN_WEBGL_VERSION=2`, as the other engines' pages do.
- wasm-perf, the same tree before and after: `SDLLaunch.js` 228,754 to 220,717 bytes (-8,037; brotli 43,577 to
  42,671), `getContext("webgl2")` its only context call; `SDLLaunch.wasm` byte-identical. The front end's ut3 target
  requires WebGL 2 in a worker (`offscreenWebgl2`), as every target does.

## foxMod's split screen and the pads' ports

- foxMod v0.9 makes the split screen: its profile's "Splitscreen Players" (Settings → Player, 0 to 3, stored in
  `MouseSensitivityMenus`) is read by `foxPlayerController.LoadSettingsFromProfile`, whose `UpdateNumSplitscreenPlayers`
  creates or removes local players with controller ids 1 to 3; only a host, and only in a match with
  `UTMutator_foxSplitScreen`. There is no Start to join (`GBA_AddSplit`'s `AddNextSplitScreenPlayer` has no function
  behind it; foxMod's `AddSSPlayer` console command makes a player that the profile's count removes at once). Its
  settings text: "Splitscreen requires an XBox 360 Controller set to Player 2, 3 or 4".
- A pad's port is its controller id, and port 0 is player one's with the keyboard and mouse, so without the new key a
  player at the keyboard and one at a pad cannot be two players. A pad on port 1 does nothing in the front end: its
  scenes are `INPUTMODE_Locked`, and `UUIScene::PreprocessInput` takes a controller id with no player only in
  `INPUTMODE_Free`. `PadsStartAtPlayerTwo` puts real pads on ports 1-3 and sends the input of a pad whose port has no
  player as player one's while a menu is up (`SDL2MenusUp`); player one's controller id never changes.
- No lost-controller page on PC: `PlayerController.OnControllerChanged` and UTPlayerController's toast act only in a
  console build, and `OnlineSubsystemPC.IsControllerConnected` answers for controller 0 alone.
- Fields of view (foxMod's `UpdateSplitscreenTweaks`: `FindAspectRatio` is the view's own shape with "Splitscreen
  Viewport FOV" on, then the Hor+ of the profile's Desired FOV, 75, from 4:3; `EFOV` saves it as `OnFootDefaultFOV`):
  every view keeps a 59.84 degree vertical angle.

  | Window | 2 players | 3 players (top, bottom two) | 4 players |
  |---|---|---|---|
  | 1280x720 | 127.91, 127.91 | 127.91, 91.31, 91.31 | 91.31 each |
  | 1024x768 | 113.82, 113.82 | 113.82, 75.00, 75.00 | 75.00 each |
  | 1680x720 | 139.15, 139.15 | 139.15, 106.65, 106.65 | 106.65 each |

  foxMod works them out only when it reads the profile (a match's start, Settings closed, a player added or
  removed): a canvas resized during a match keeps the old angles until then (4 players at 16:9 resized to 4:3: 91.31
  in a 4:3 view, a 75 degree vertical angle, until Settings is closed).

## foxMod's angles after a resize: OwnFovRefresh

- foxMod's `UpdateSplitscreenTweaks` (no parameters) works a controller's Hor+ out: `FindAspectRatio` (the view's
  shape, from the canvas size its viewport client's `PostRender` keeps), then `EFOV` of the profile's Desired FOV. It
  also sets the crosshair scale and the profile's player count from the players there are, and on player one sets a
  0.01 s timer for the same on the others. foxMod calls it only from its profile read and from `SSConnect` and
  `SSDisconnect`, so a resized window kept the old angles (one player too).
- `[ufront.AutoFOV] OwnFovRefresh` names that function; `UGameViewportClient::Tick` calls it on each player whose
  controller is an `OwnFovControllers` class a tick after the window's size changes. The tick before has drawn a frame
  at the new size, so `PostRender` has the new canvas size; that frame is the only one at the old angles. A window
  dragged through many sizes gets a call at each size it keeps for a tick.
- Measured on the web build (DM-Deck, foxMod's split-screen mutator): one player 1280x720 to 1024x768, 91.31 to 75.00;
  four players 1280x720 to 1024x768, 91.31 to 75.00 in each view, then to 1680x720, 106.65 in each; the vertical
  angle 59.84 throughout. A stock match (`UTPlayerController`) is not in `OwnFovControllers` and gets no call.

## A level's links and deletes held the whole page still

- A level's material shaders are made inside `LoadMap`, and each links every known pair it completes
  (`OnShaderCreated`): WAR-Torlan links 1,100 programs there and 117 after, DM-Deck 610 and up to 835 after (a
  character's package loaded after the level, with no frame between). The engine asks nothing about them, but
  Chromium's GPU process runs a page's WebGL commands on its main thread, in order, and the page's compositing, a
  `<video>` and a worker's canvas waited behind them: up to 1.5 s on a first visit. In it: translation and linking
  where the browser compiles serially; where it compiles in parallel (`KHR_parallel_shader_compile`), each link
  waiting for its shaders' compile, Chromium's own program-info fetch when a program completes, and the deletion of
  the menu's 972 programs, some still being linked (480 ms at once).
- `PaceAheadLinks`: past a batch of ahead links since the last frame, a round trip (`glGetError`) before the next
  lets that thread finish the batch; the batch starts at 32, doubles while one takes under 16 ms from its first link
  and halves past 50 ms. Programs of deleted shaders go 16 a frame (`DeleteDeadPrograms`).
- Measured on the page (Playwright Chromium, ANGLE on Vulkan, Quadro P620; `-UT3GLRENDERER`, a bot match from the
  menu; medians of 3; warm = the same profile, cold = a new one; "parallel" = ANGLE's
  `enableParallelCompileAndLink`, which Chrome on Windows has). Longest wait between two page frames, `open` to
  `START MATCH`, before and after; then `LoadMap` and `START MATCH` seconds:

  | | DM-Deck | DM-RisingSun | WAR-Torlan |
  |---|---|---|---|
  | warm | 62 / 28 ms; 1.1 / 1.1, 6.0 / 5.6 s | 108 / 34; 1.1 / 1.1, 6.1 / 4.9 | 55 / 38; 2.2 / 2.3, 7.0 / 7.1 |
  | cold | 1191 / 64; 2.5 / 2.2, 7.0 / 6.8 | 1510 / 86; 2.5 / 2.1, 7.1 / 7.0 | 1237 / 45; 3.3 / 4.5, 9.5 / 12.0 |
  | warm, parallel | 106 / 38; 1.1 / 1.1, 6.3 / 5.5 | 81 / 34; 1.1 / 1.1, 5.4 / 6.2 | 260 / 39; 2.3 / 2.6, 7.0 / 7.4 |
  | cold, parallel | 900 / 80; 2.2 / 1.6, 5.8 / 6.7 | 618 / 73; 2.2 / 1.5, 7.6 / 5.6 | 787 / 131; 2.9 / 3.0, 8.7 / 9.1 |

  A `<video>` over the page kept its frames through `LoadMap` (longest 34-46 ms serial, 55-170 ms parallel cold; was
  190-250 ms with 10-19 late frames). The first 20 s of play are unchanged. The price is WAR-Torlan's first visit
  where the browser compiles serially: its 1,100 links come in bursts the engine now waits for (+1.2 s `LoadMap`,
  +2.5 s to the match).
- Tried and dropped: pacing only after a quarter second without a frame (a character's package loaded right after a
  frame went unpaced: 230 ms); batches sized from the cost per link (no faster); deletes at once, paced like the
  links (the parallel `LoadMap` waits for programs still being linked: +1.2 s).

## Loading movies in the page

- Retail's flow, from the code (`UGameEngine::LoadMap` in `UnGame.cpp`, `UEngine::PlayLoadMapMovie` in
  `UnEngine.cpp`, the shipped script's `UTPlayerController.CharacterProcessingComplete`) and the game's
  `[FullScreenMovie]`: a load with a world up (every load but the first at boot) plays one of `LoadMapMovies`
  (`UT_loadmovie1`..`8`) at random, looping. The movie player stops the game drawing while it plays
  (`GameThreadPrepare`), so neither the loading screen nor the precaching screen shows: only the movie, with the
  overlays the script adds to it (the game type, the map's name, a hint). `bShouldStopMovieAtEndOfLoadMap=False` keeps
  it on after `LoadMap` returns; the script stops it once the players' characters are built (`StopMovie` when the last
  movie's name holds `UT_loadmovie`), the front end's player controller too. `-nomovie` starts no movie player, so no
  movie. `bForceNoMovies` is not read by this engine (not in the source, not among retail `UT3.exe`'s strings).
- The page could not show it: a frame reaches the screen only when the engine's thread returns to the browser, which
  it does not during `LoadMap`. In a page `PlayLoadMapMovie` now hands the movie it picked to the page
  (`GameThreadPlayPageMovie`), through the front end's `pagemovie` ABI module (`ue_pagemovie_prepare`, `_play`,
  `_stop`, proxied to the page's main thread). The page shows it in a `<video>` over the game: the whole window, its
  aspect kept on black, looping, muted, no pointer events. The engine's side is a native movie's: the game draws
  nothing while it plays (but see `DrawUnderLoadingMovie`, below), `IsMoviePlaying` is true, the script's stop ends
  it, and the page hides it one frame later, once the game's next frame is on the screen. `play` answers at once: a
  movie the page does not have yet is no movie, and the load goes on as with `-nomovie`.
- The bytes: when the engine has started (`GameThreadInitiateStartupSequence`, before the startup movies' switch) the
  player names the eight to the page, which reads them one at a time through the package cache (OPFS, or a download
  it keeps, outside the download overlay): 1.1 MB after the menu is up, nothing before Start. The movies have no sound
  track; the engine's own movies (the logos, the cinematics) keep theirs.
- Not drawn in the page: the script's overlays on the movie (the engine draws them, in its own font, on its frames).
- Measured on the page (Playwright Chromium, ANGLE on Vulkan, Quadro P620; `-UT3GLRENDERER`, a bot match opened from
  the menu once the page has the movies; medians of 3; cold = a new profile, warm = one profile primed once; the arms
  in turns). `LoadMap` seconds (the engine's line), then `open` to `START MATCH` seconds, with the movie / with
  `-nomovie`:

  | | DM-Deck | DM-RisingSun |
  |---|---|---|
  | cold | 2.33 / 2.33; 6.4 / 11.7 | 2.09 / 2.02; 6.1 / 6.7 |
  | warm | 1.45 / 1.39; 7.6 / 8.7 | 1.33 / 1.26; 8.0 / 9.6 |

  `START MATCH` varies by seconds from run to run (the bots' arrival) in both arms; the movie ends 0.5 s before it.
  A second warm round with a third arm, the movie handed over but its element given no source (the engine's side
  alone): DM-Deck 1.40 / 1.37 / 1.41, DM-RisingSun 1.34 / 1.28 / 1.28. The engine's side costs nothing; the video's
  decoding and drawing in the browser costs up to 0.06 s of a warm `LoadMap` on this machine (Chromium's GPU process
  runs the video's frames and the load's WebGL links on one thread). The engine names the eight 0.1 to 0.2 s after
  the menu is up and the page has them 0.2 s after it (served locally), so nothing before the menu changes.

## The loading movie's text in the page

- Retail's text over a loading movie is the script's: `UTGameViewportClient.DrawTransition` (`TT_Loading`, in the
  frame `UGameEngine::LoadMap` draws before `PlayLoadMapMovie`) clears the movie player's overlays and adds three
  (`GameThreadAddOverlay`): the game type's name (the `?Game=` class's `GameName`, "DeathMatch") at 0.1822, 0.435 of the
  movie's picture in `LoadingScreenGameTypeNameFont`; the map's name without its prefix at 0.1822, 0.46, twice as
  large; a hint wrapped at 0.7 of the width, in the medium font, at 0.1822, 0.585, none for the front end and the
  mission selection map. A native player draws them over every frame, placed in the movie's picture as it is fitted
  to the viewport, the fonts at the page and scale for the viewport's height (`LibavMovie.cpp`, `Draw`).
- In a page the movie is the page's, so the player draws the overlays once, when the page's movie starts
  (`GameThreadPlayPageMovie`): `DrawTransition` adds them only in `TT_Loading`, which `LoadMap` sets for the one frame
  it draws before `PlayLoadMapMovie`, so the text cannot change before the movie stops, even where the game draws on
  under it. The page reads each movie's picture size when its bytes arrive (a `<video>` element's metadata) and tells
  the engine (`ue_pagemovie_size`), so the overlays are placed at the movie's aspect as `Draw` places them. They are
  drawn offscreen with the engine's canvas and fonts, in a target the size of the box they are in (a line's height
  spare on every side; the target reports the viewport's size, which the fonts' pages and scales go by, and the canvas
  is moved by the box's corner), once on black and once on white, its draws finishing their shaders
  (`GRHIDrawingOnce`, as a portrait's: where the browser compiles in parallel a draw whose shaders are not ready is
  left out, and the picture was empty on every load). What a pixel lets through of the background is the difference of
  the two read-backs, so alpha is 255 less the smallest difference of the three channels and the colour is the
  read-back on black divided by alpha; the picture is cut to the pixels with alpha. It goes to the page as straight
  RGBA (`ue_pagemovie_overlay`; `putImageData` takes straight alpha) with its place in the movie's picture, and the
  page lays it on a canvas in a box of the movie's aspect fitted as the video is, so the text stays where it is on the
  movie whatever the window's shape. The page clears it when a movie starts and when it stops.
- The text sits in the band the movies leave for it (`load-movie`'s screenshot, DM-Deck at 1024x768: "DeathMatch",
  "Deck" twice as large, the hint below, as the native player draws them). A web font is not needed.
- First drawn into a target of the viewport's size, the picture cost 16 to 17 ms at 1024x768, 33 to 42 ms at
  1920x1080 and 264 ms at 3840x2160: the GPU finishing the loading frame before the first read-back (2, 4 and 54 ms),
  the two read-backs of the whole viewport (7, 13 and 145 ms), the alpha (3, 9 and 29 ms), creating and clearing the
  target. The box cuts the read-backs and the alpha to what the text covers.
- Measured (Playwright Chromium, ANGLE on Vulkan, Quadro P620; warm DM-Deck loads from the menu with `-log`; the hint
  is drawn at random, so the picture differs from load to load): the cost is the player's line
  `Movie: over it ..., in N ms`, inside `LoadMap`.

  | window | picture | cost | `LoadMap` |
  |---|---|---|---|
  | 1024x768 | 573x103, 670x103 | 9.2, 11.8 ms | 1.47, 1.46 s |
  | 1920x1080 | 806x186 | 16.0, 16.6 ms | 1.71, 1.46 s |
  | 3840x2160 | 2660x437 | 110 ms | 2.63 s |

  At 1920x1080, in turns five times, the same binary with no movie sizes (so no picture) and the engine without the
  text (medians of `LoadMap`, then of its part before the package load, where the picture is made): with the text
  1.49 s, 0.188 s; no picture 1.47 s, 0.176 s; without the text 1.51 s, 0.176 s. The picture shows at the start of
  the load and nowhere after it; the loads spread over 1.42 to 1.53 s on a quiet machine. An earlier
  A/B of the two engines alone (three turns) had the loads with the text 0.09 s longer, in the package load; the run
  in turns with the same binary did not repeat it.
- At 3840x2160 the picture costs 110 to 118 ms of a 2.6 to 4.3 s `LoadMap`. About half is the GPU finishing the
  loading frame (54 ms on this GPU at this size, measured with the viewport-sized target): the first read-back waits
  for it, where a load without one leaves the GPU to finish it alongside its own work. The rest is the read-backs and
  the alpha of the larger box.

## A level's first frame after a movie finished a few hundred programs

- Where the browser compiles serially (no `KHR_parallel_shader_compile`), a program linked ahead was finished at its
  first draw: the link status question has Chromium fetch the program's info, a round trip to its GPU process, which
  makes the program's pipeline at that draw too. While a fullscreen movie plays the game does not draw
  (`SetGameRenderingEnabled`), and a match opened under the startup movies (Intel's logo ends 7-9 s into it) drew its
  first frame with every material in view: 226 programs on WAR-Torlan (789 ms of round trips; the GPU process spent
  613 ms in 866 WebGL flushes, about 2 ms a program), 187 on DM-Deck, 198 on DM-RisingSun: a 0.73-0.85 s frame. The
  page went on drawing; the game's canvas stood still.
- Two keys of `[ufront.OpenGL]` in the engine ini, read when the renderer starts, can spread that over frames where
  the browser compiles serially (where it compiles in parallel a draw goes without its program until the driver has
  it, and they do nothing). `NewProgramsPerFrame` is the most programs a frame takes that its draws have not used: the
  other draws are left out until a later frame takes theirs. `FinishAheadMsPerFrame` finishes the programs linked
  ahead for that many milliseconds at the start of each frame, oldest first (`FinishAheadPrograms`). At 10000 and 0,
  the defaults, a level's first frame finishes every program it draws with: one long frame, and the level whole from
  it. At 8 and 4 the frames stay short, and the level's first view comes in over half a second (12-15 frames), what is
  not finished yet missing from it. A picture drawn once (a portrait, a page movie's text) finishes its programs at
  once at any setting.
- Measured as the links were (medians of 3; warm = the startup movies over the match start, cold = without), before /
  with 8 and 4: the longest engine frame in the first 20 s of play; then `LoadMap` and `START MATCH` seconds:

  | | DM-Deck | DM-RisingSun | WAR-Torlan |
  |---|---|---|---|
  | warm | 749 / 94 ms; 1.1 / 1.1, 6.2 / 5.6 s | 733 / 68; 1.1 / 1.0, 5.7 / 5.1 | 833 / 97; 2.3 / 2.3, 7.2 / 7.2 |
  | cold | 29 / 37; 2.2 / 1.7, 11 / 6 | 41 / 69; 2.1 / 1.6, 11 / 6.5 | 33 / 33; 4.7 / 3.4, 12 / 9.9 |
  | warm, parallel | 115 / 105; 1.1 / 1.1, 6.3 / 5.6 | 88 / 83; 1.1 / 1.1, 6.0 / 5.9 | 157 / 174 (of 6); 2.6 / 2.6, 7.3 / 7.2 |
  | cold, parallel | 79 / 74; 1.4 / 1.4, 5.9 / 5.9 | 63 / 33; 1.5 / 1.5, 5.7 / 8.9 | 57 / 33; 3.0 / 3.0, 9.1 / 9.3 |

  The page's longest wait in play was 31-39 ms and is 37-39 ms. Where the browser compiles in parallel nothing
  changes (its numbers move within their spread). A first visit's `LoadMap` is shorter: the menu's programs are
  finished during the menu, and in a traced pair the level's 1,650 shader compiles took Chromium's GPU thread 0.8 s
  instead of 1.9 s (half came back at once, as from a cache). The DM maps' `START MATCH` comes 4 s or 8 s after
  `LoadMap`, either way in every build.
- Tried and dropped: finishing first draws for up to 8 ms a frame and asking for the rest in later frames (the frame
  went, but the page waited 80-120 ms behind the pipelines); finishing the programs ahead alone (the round trips went,
  the pipelines stayed: a 0.5 s frame, and the page waited 150 ms).

- Under the page's loading movie the game draws nothing either: the movie stays up 0.4-0.6 s after the script's stop,
  while the first frame finishes the programs, and at 8 and 4 the level comes in after it, over 0.5-0.8 s.
  `DrawUnderLoadingMovie` (`[ufront.OpenGL]`, `GRHIDrawUnderPageMovie`) has the game draw on under the page's movie,
  which covers the window, so the level's first frames are behind it: `Auto`, the default, where the browser compiles
  serially; `True` everywhere; `False` never, as natively. Menu to map with the loading movies (startup movies off),
  medians of 3, serial: the movie gone after the stop; the longest engine frame in the 2 s after the stop; menu to the
  movie gone:

  | | DM-Deck | DM-RisingSun | WAR-Torlan |
  |---|---|---|---|
  | warm, `False` | 535 ms, 90 ms; 6.6 s | 493, 82; 6.2 | 622, 84; 7.2 |
  | warm, `Auto` | 29, 94; 5.4 | 17, 86; 5.0 | 38, 96; 7.0 |
  | warm, `Auto`, 8 and 4 | 32, 63; 6.5 | 31, 60; 5.6 | 41, 78; 7.0 |
  | cold, `False` | 512, 106; 10 | 402, 112; 10 | 591, 109; 11 |
  | cold, `Auto` | 17, 88; 7.2 | 16, 96; 8 | 16, 74; 12 |
  | cold, `Auto`, 8 and 4 | 18, 51; 7 | 18, 47; 6.4 | 15, 71; 9.9 |

  The draws held back after the movie are 0.48-0.80 s at `False` with 8 and 4, 27-75 ms at `Auto`. A game drawing
  under the movie loads longer, its frames pacing the ticks that make the characters' meshes a few at a time:
  WAR-Torlan cold, 12 s against 11 at 10000 and 0. The DM maps' `START MATCH` comes 4 s or 8 s after `LoadMap`, so
  their load times spread. Where the browser compiles in parallel the movie goes 40-80 ms after the stop anyway;
  `True` there made WAR-Torlan's load 0.3-0.4 s longer (7.2 / 6.9 s warm, 9.2 / 8.8 s cold) for a longest frame after
  the stop of 71 / 106 and 63 / 81 ms, and 1 / 50 pairs waited for at their first draw in the first 20 s of play
  (cold).

## The simple renderer's material rules

The simple renderer's describer walked every expression under a material's colour and emissive inputs, static
switches and masks unseen, and bound the texture that a score by role and name liked best: a mask, a normal map or
an input a static switch had turned off could be drawn as colour, a blend drew one side, tints were lost (a vector
parameter was read only where a material had no texture), and a translucent material's alpha was the mask
texture's red or the base texture's alpha. DM-Deck's goo fog sheets were opaque lime quads (their opacity is now
their falloff texture's red times their parameters, at a quarter for the camera angle). The describer is rules
now (`analysis/gles-fallback.md`, "The engine's part"): a reducer by expression class on the material as compiled,
texture classifiers that veto, an ordered table of named rules, and program features as `#define`s.

**Census** (`tools/dev/simplerules.py census`, the same rules on cooked packages): retail's 5,612 materials and
instances with permutations of their own, in 1,212 packages; the rule that fired per slot:

| Slot | Rule (the first that holds) | Retail |
|---|---|---|
| material | scene-powered: the scene raised to a power times its own colour (a factor read from the scene itself), not drawn | 4 |
| | scene-modulate: its own colour times the scene, drawn multiplied into what is behind it | 2 |
| | scene-opaque: an opaque or masked material that reads the scene (a post-process on a mesh), not drawn | 6 |
| | scene-only: reads the scene and has nothing of its own (distortion, a heat haze, a fog volume), not drawn | 54 |
| | scene+colour: its own colour in its blend mode, without the scene | 309 |
| | as-is | 5,237 |
| colour | blend: two terms mixed by a uniform, a texture's channel or the vertex colour | 905 |
| | cube-reflect: a cube map's mean colour | 109 |
| | texture: a texture's colour times a tint | 3,827 |
| | channel: a channel or the luminance as grey, times a tint | 293 |
| | tint-only: constants, parameters, the vertex colour | 383 |
| | flat-fallback: the tint, else a texture's mean colour, never black | 35 |
| emissive | none (or zero by default) / texture / channel times a colour / tint / dropped | 4,267 / 1,012 / 228 / 28 / 17 |
| opacity | opaque: none (a translucent scene reader's is the scene) | 3,550 |
| | view-faded: times the view's direction, a quarter (a rim's half) | 258 |
| | channel: a texture's channel times a tint | 1,384 |
| | tint / vertex: a constant, the vertex colour's alpha | 327 / 13 |
| | default: what cannot be read, half covering | 20 |

The three counters that must stay at zero (a normal map as colour, a mask as colour, a scene reader drawn covering
the scene) are 0, 0 and 0; 34 normal-map reads were vetoed as colour. The mods in the workspace (11 folders, 163
packages, retail read for what they refer to) have 2,459 materials and instances; 22 are not drawn, and the counters
are 0, 0 and 0. Expression classes without a rule, reduced to their dominant input (a direction among the inputs makes
them one): `DotProduct` 488, `Normalize` 230, `Transform` 203, the lens flare expressions 35, `Sine` 12.

**Program text.** A program's text is a function of its feature bits. Both drivers' generators were built on the
host (`git show` of the one before, the file of this one) and every text hashed: the 2,048 sets of the eleven bits
there were before, in the three dialects (the session's GLSL ES 1.00, GLSL ES 3.00, GLSL 3.30), give 6,144 vertex
and pixel texts that are byte for byte the same, and so do the 16 hand-written programs' texts with no variant bit.
A new bit adds its lines and nothing else. The texts with the new bits were compiled and linked by Mesa's llvmpipe
(`tools/dev/glslcheck/compile.cpp`, an OpenGL ES 3.2 context): 393 of 426 in the session's dialect (25 sets of the
new bits, each with 12 sets of the light-map, sky light, skinning, fog and decal bits; the sprite, beam, foliage and
tree programs with 16 variants each) and all 273 of a GLSL ES 3.00 sample. The 33 that fail are sets no draw gets:
both light maps at once (25, as the text before fails), and a blend by the vertex colour in a tree's program, which
has no vertex colour (8).

**Looks, before and after**, by the look class of what is drawn (plain texture, tinted, blend, emissive, env map,
vertex colour, alpha, masked, translucent, not drawn), the walk before mirrored in Python beside the rules:

| Before -> now | Materials |
|---|---|
| the same class | 2,222 (1,196 plain texture) |
| more terms (a blend, a tint, an emissive, the vertex colour, an alpha) | 3,126: plain texture -> blend 490, -> tinted 402; masked+emissive+alpha -> masked+blend+emissive+alpha 238; translucent -> translucent+tinted+alpha 234, -> translucent+tinted 179 |
| an emissive or an alpha less | 152: the emissive is zero by default (`M_Shader_WorldVectorBlend_*`: an emissive texture times a parameter that is 0) or the alpha is the base texture's own |
| not drawn any more | 48: fog volumes whose opacity is the scene's depth (22, flat-coloured boxes before), heat hazes and distortion, post-process meshes |
| drawn now | 64: materials without a texture (a tint, a cube map's mean colour, effects coloured by the vertex colour) |

In the same class with other features, 602 (what costs a little more or less for the same look): 212 emissives are
masked by another texture's channel (`EmissiveMask`); 216 take their alpha as a channel times a tint (`AlphaSelect`)
where the mask texture's red was (159 of them translucent effects whose opacity is a falloff texture times
parameters), 14 a constant; 131 emissives are a channel of the emissive texture times a colour; 58 differ in tiling
only.

A colour or an emissive times a rim or a camera angle carries constants that make up for the factor's smallness (a
health pickup's glow is its texture times (456, 365, 213) times a fresnel; an invulnerability sphere's, 42,200 at
its brightest): 53 blended materials' colours and 27 emissives on retail. Without the factor they draw white. Their
tint keeps its hue at most at full brightness, and as light it adds draws at a quarter (a rim's at half), per draw,
so a parameter's value is taken too (`ApplyViewFade`).

**Rules from the owner's items.** Each owner item (DM-Arsenal, WAR-Onyx Coast, VCTF-Suspense, the character menu,
the disc) was shot as UT3GL, the simple renderer before the rules, and with them, from the same `TELEPORT` view. Every
run has `-FIXEDSEED`, so the player is the same character in every renderer and build (the random one differed per
run, first-person arms and all), and every shot waits until neither the engine's streaming line nor the page's
loading or streaming notice has shown for 5.6 s. What the shots showed, as rules:

- Reads on the second texture coordinates. An opacity mask, a blend's second term or factor, and a colour's mask
  laid out on their own coordinate set were read on the first: Arsenal's shaded walls (`..._Shaded`, a wall texture
  times a mask's channel on the second set) came out black where the mask's texels at the first set's coordinates
  were dark, waterfalls and rain had the wrong holes. Such reads now take the mask texture's coordinates, which
  the mobile shaders carry (`MASK_TEXTURE_TEXCOORDS_SOURCE`); a read on a third set draws the blend's first term.
  Retail: 24 opacities, 78 factors, 40 second terms.
- An emissive masked by another texture's channel: the mask is read (Suspense's lamps are lit only in their glass).
- A sum of a blend and a term: the term is added in each branch; a blend of two alike branches is one term.
- A factor of the view's direction (a dot product with the camera or reflection vector) is no constant: it chose
  a branch by its value at a right angle, and an orb's glow drew a negative constant (black). The branch the score
  likes is drawn, marked as changing with the view; a flat term plus a direction follows the view; a constant
  between constant bounds is clamped (an arm's rim term `1 - clamp(1.75 + dot)` is 0, not -0.75).
- A term times a texture the programs do not draw keeps its hue at most at full brightness: its constants made up
  for that texture (Onyx Coast's orb, a sphere of caustics times 31.5 times (8, 3, 11), drew white). 330 retail
  colours have a constant above 1 there.
- Colours zero by default and clamped modulations: TileBreak floors (a texture times a variation texture clamped
  between 0.5 and 5, plus a colour parameter that is black by default) drew black. Of a sum, a term a parameter
  scales by zero by default is left out unless the parameter reads the time; a texture's term a colour clamps above
  zero draws no shape and is drawn as a modulation, within the bounds.
- Of two colour textures that score alike, the one laid out as the mesh's coordinates are is kept before one
  repeated, stretched or moved over it (a sky's panorama before its tiled sun, a pole's texture before a brick
  detail). 208 retail materials change.
- A look-up by the view's direction: a texture read at coordinates computed from the view's direction (a side light
  by the view-space normal, a falloff by the camera angle) follows the view, and of a sum, a term that follows the
  view gives way to one that does not. Characters drew their colour times a side light, 2.5 times over, where UT3GL
  shows their team glow (seen once the shots had one character); light beams and fog sheets read their falloff
  texture on the mesh's coordinates. 178 retail materials change rules: 91 opacities fade with the view, 40
  emissives are a glow channel times a colour.
- The white texture a flat colour reads went on the first unit the pixel shader did not sample among eight; a
  shader sampling all eight (Arsenal's and Suspense's river) found none and the draw was skipped (black water).
  Units past eight are taken where the context has them.
- Depth-faded particles (the programs have no scene depth, so a particle that fades where it nears a surface cuts
  into it hard): a polygon offset toward the eye was measured on Suspense's hoverboard trail and the disc's flare
  and changed nothing in the shots; not kept.

Against UT3GL, of the 28 owner items: 7 match (A1, A2, A6, G2, G3, O4, S7), 13 are close (the same look, a named
difference: a dynamic light, a lens or a glow's hue, flatter ground without normal maps), 8 differ. Of those 8, the
water of A4 and A5 is a grey sheet (its colour is the scene behind it plus a reflection), the red damage and death
views of G4 and G6 are not drawn (UT3GL modulates the screen), O3's water has no sunset in it, S3's flag base is a
green and red pattern, G7's charging glob is white; S6 is a BSP face whose material is the engine's default in
every renderer, which retail draws black because no light reaches it, and which a face without a light map draws
at full brightness here. The names' tie-break (a `_D` before an `_M`, and so on) now decides 166 retail materials
and 61 of the mods' (187 and 71 before the view look-up rule, 236 and 94 before the layout tie-break).

**Rule lines against the census.** The rule lines the engine logs (`-simplelog`) for the 430 materials of the shot
runs that the census also has match it for 424; 6 differ, where the census cannot read a static switch's or a scene
flag's value the engine has, or names a blend by the vertex colour differently.

**Frame cost** (`fixed-view-bench.spec.js`, `-TIMERFRAMES`, `-FIXEDSEED`, a warm-up per arm, then a census round and
four measured rounds alternating main and the rules; medians of the four):

| View | Draws a frame, mobile + by hand (not drawn): main -> rules | Page CPU ms | GPU-process CPU ms | GPU ms |
|---|---|---|---|---|
| DM-Deck V1 | 739 + 635 (21) -> 759 + 635 (1) | 23.05 -> 23.44 (+2%) | 8.66 -> 8.82 (+2%) | 4.26 -> 4.63 (+8%) |
| VCTF-Suspense V2 | 64 + 59 (3) -> 66 + 59 (1) | 17.36 -> 17.02 (-2%) | 4.46 -> 4.63 (+4%) | 3.78 -> 4.12 (+9%) |
| WAR-Torlan V1 | 271 + 414 (3) -> 273 + 414 (2) | 24.12 -> 23.11 (-4%) | 7.39 -> 7.16 (-3%) | 5.07 -> 4.63 (-9%) |
| A1 | 276 + 65 (2) -> 277 + 65 (1) | 19.23 -> 18.59 (-3%) | 5.26 -> 5.38 (+2%) | 3.74 -> 3.84 (+3%) |
| A5 | 186 + 69 (2) -> 187 + 69 (1) | 19.01 -> 18.02 (-5%) | 5.01 -> 5.05 (+1%) | 4.37 -> 4.30 (-2%) |
| S5 | 58 + 53 (3) -> 60 + 53 (1) | 17.91 -> 17.24 (-4%) | 4.45 -> 4.59 (+3%) | 4.52 -> 5.71 (+27%) |
| S7 | 367 + 227 (9) -> 370 + 226 (1) | 20.55 -> 20.48 (0%) | 6.54 -> 6.55 (0%) | 4.18 -> 4.31 (+3%) |
| O2 | 90 + 97 (1) -> 90 + 97 (1) | 19.48 -> 18.78 (-4%) | 5.03 -> 5.04 (0%) | 4.18 -> 4.34 (+4%) |

Every view runs at 60 frames a second in both. The rules use about twice as many mobile programs per view (38 to
52 on main, 89 to 110 with them: blends by a texture, emissive masks, alphas by a channel), at no measurable CPU cost:
the page's CPU is the same or lower everywhere but DM-Deck. The GPU costs more where the rules draw what main left out:
S5 (+1.2 ms, higher in three rounds of four) is the river, two light-mapped draws main skipped because the white
texture found no free unit, now a translucent sheet over a third of the screen; DM-Deck (+0.4 ms, and +0.4 ms of page
CPU) is 20 draws a frame of materials without a texture (effects coloured by a tint or the vertex colour) main could
not bind; Suspense V2's +0.3 ms is within its rounds' spread (3.5 to 4.0 ms on main, 3.8 to 4.8 with the rules). The
look classes that gained terms cost nothing measurable where nothing was added to the frame (A1, A5, S7, O2: within
4%).

**A second look against UT3GL.** Every triptych was looked at again, item by item, against UT3GL. What it showed:

- The map's colour grade. UT3GL grades the frame in its post-process (the view's Scene_Shadows, HighLights, MidTones
  and Desaturation); with the grade neutralised UT3GL draws as the simple renderer did: Arsenal's walls grey-tan, not
  blue-grey, Suspense's tarmac brown, not purple-grey, its grass green, Onyx Coast's vehicles bright. Each view with
  post-process settings notes its grade, and every simple program applies it while it is not the neutral one (Epic's
  `USE_MOBILE_COLOR_GRADING`; the hand-written programs by the same lines after their own; additive draws and light
  passes its scale alone, modulations none).
- A colour of its own times the scene (UT3GL's red damage and death views: a red mask times the scene on a mesh before
  the camera) is drawn multiplied into what is behind it, for that draw alone; it was left out. 6 retail materials.
- A mesh emitter's colour is a parameter the emitter sets per draw; read as the vertex colour it ignored the
  particle's colour and fade (the impact hammer's ring was a broad white band, the bio glob white). 293 materials.
- A blend whose factor is a texture's channel times constants that never reach a half draws its first term
  (Suspense's flag base glowed in green caustics its mask lets in at a quarter). 51 materials.
- Left as they are, for the owner: water that is the scene behind it plus a reflection (alternatives shot: as now, a
  sheet of its own colour at a quarter, not drawn; within 0.1 ms of GPU at S5; the reflection cube itself needs the
  mobile environment mapping). Onyx Coast's ocean is black because UT3GL lights it with the evening sun's light pass.
  The main menu's misty look is a post-process material (the scene to a power, scaled) no simple program draws. The
  Krall screen's pale ground is neither the fog sheets' fade (25 to 100% look alike) nor the height fog.
- Programs: on Linux (ANGLE on Vulkan) the rules link about twice as many programs at a map's load (Suspense 51 -> 107,
  Arsenal 46 -> 99; compile and link 254 -> 459 ms and 242 -> 420 ms), all of them in the load's longest frame (0.95-1.0
  s -> 1.28-1.36 s), none in 30 s of play. On Windows' D3D11 the load's hitch grows by about that ratio.

Against UT3GL the 28 items now: 8 match, 15 close, 5 differ (A4 and A5's water, O1's orb, O3's ocean, S6's face
without light, the main menu).

Frame cost with all of it (the same bench, medians of four rounds):

| View | GPU ms, main -> rules | Page CPU | GPU-process CPU |
|---|---|---|---|
| DM-Deck V1 | 4.28 -> 5.44 (+27%) | +2% | +2% |
| VCTF-Suspense V2 | 3.82 -> 4.12 (+8%) | 0% | +3% |
| WAR-Torlan V1 | 4.62 -> 4.78 (+4%) | -3% | -3% |
| A1 | 3.75 -> 4.14 (+11%) | 0% | +5% |
| A5 | 3.96 -> 5.65 (+42%) | +1% | +2% |
| S5 | 4.45 -> 5.48 (+23%) | +4% | +2% |
| S7 | 4.11 -> 4.72 (+15%) | -4% | +4% |
| O2 | 4.20 -> 4.64 (+11%) | -1% | 0% |

Main's numbers are those of the earlier bench within 0.4 ms, so the rise over the rules' earlier numbers is this
pass's: 0.15 to 0.4 ms where little is translucent (A1, O2, S7, Torlan), the grade every pixel pays; 0.8 ms on
DM-Deck and 1.35 ms on A5, where the fog sheets and the waterfalls' splash clouds lay many translucent layers that each
pay it. Every view still runs at 60 frames a second.

**The grade in the final copy.** The simple renderer copies the scene to the viewport before the HUD with a program of
its own (the gamma correction); the grade now lives there, as retail's post-process grades (pow(saturate(C - S) / H,
M), then desaturated), once a pixel after the layers are blended; a map without a grade gets the plain copy. GPU ms
a frame, medians of four alternated rounds, main / per draw / final copy: DM-Deck 4.28 / 5.23 / 4.42, WAR-Torlan
4.62 / 4.80 / 5.02, VCTF-Suspense V2 3.48 / 4.19 / 3.81, A1 3.72 / 4.24 / 3.87, A5 3.96 / 5.50 / 4.30, S5 4.39 / 5.46 /
4.82. The shots are alike either way (A1, S1, G2).

A post-process material that raises the scene to a power and scales it (scene^p * b, constants or the instance's
parameters) folds into the grade: before a grade without shadows it is the grade's highlights times b^(-1/p) and its
mid-tones times p. The main menu's (p 0.6, b 0.24) loses its teal cast but stays dark: UT3GL's menu scene goes well
above 1 before that scale, the simple renderer's stops at 1. The Krall screen's pale ground is soft sheets whose
opacity is depth-faded and follows the view (186 retail materials, the rivers among them), drawn without the fade
where they meet the ground; left out or at a quarter of their opacity the screen comes close to UT3GL's: for the
owner. The jump boots on Arsenal's powerup base stay pale: their reflection is a cube map the programs leave out of
a product whose texture they keep, with the constants (408, 265, 61) that made up for it.

**Four more views, the boots, the menu, the water and the soft sheets.** Each view was shot on the tip before any
change, lit, unlit and lighting only (`viewmode`), in both renderers, `-FIXEDSEED`, streaming settled.

- dm-TokyoTrainwreck_RC1, V5 (`379.0 2052.0 1525.0 29117 15073`): the chain-link fence (`M_HU_Deco_SM_Chainlink02`,
  rules as-is texture, opacity-channel) was black where UT3GL draws it silver. Its colour was right (unlit); its
  light was not: UT3GL with `DirectionalLightmaps=False` draws the same black fence, so the cause is the light maps'
  simple part, which the simple tier reads. The fence is lit from behind or at a graze: the simple part is the light
  at the flat normal, the directional parts catch what comes from the side (`LightMapBasis`), and at the flat normal
  they give their sum over the root of three. Decoded per texel, five of the map's fence light maps have a simple
  part at 0 to 1% of that, more under a third. A light map whose simple part's brightest channel (its scale vector)
  is under a quarter of the directional parts' is now drawn from those, weighed as the game's base pass weighs them
  at the flat normal (a third each): a vertex light map's simple samples are made again from its directional ones
  as it loads, a texture light map keeps its three directional textures (the base pass then takes the directional
  policy, which it chose by the system setting alone before) and the mobile program reads all three
  (`SF_DirectionalLightMap`). That is 107 of Tokyo's 4,534 light maps and 488 of retail's
  188,690 over 65 maps (117 at a tenth). One of V5's panels stays black: its light map's scale ratio is 0.31 while
  its texels' is 0.11 (a few bright texels), which the scale vectors, all there is when a light map loads, cannot
  tell; the owner leaves it so, open (no test by the texels). The first-person Enforcer is no material matter: a
  skinned mesh, drawn with its light environment's sky light and without its directional light, olive where UT3GL
  draws it backlit and nearly black.
- CTF-Coret, V3 (`2751.5 -2559.8 236.0 16345 4228`): the LED strip (`M_UN_Team_SM_LED_Base`) lies on its textures'
  bottom row: its colour is the diffuse texture's bars, white and black, its emissive the mask texture's few dots
  times a panning texture of bright bars, times 20 and the team colour. The panning texture was read at rest. A
  glow times a moving texture of the material's own now glows at that texture's mean as the shader reads it (an
  sRGB texture's in linear terms, 0.128 here), steady: 188 retail emissives; a mask that is a parameter's texture
  is the instance's, which the tier does not see, and is drawn as it is. The strip itself hardly changes (its band
  from (61, 74, 106) to (63, 77, 110), UT3GL's (86, 116, 152)): its dashes are the diffuse texture's bars, which
  UT3GL's frame shows as one bright band; why is open. Picking a blend's branch by its factor texture's mean was
  tried and taken out: a mean is the whole texture's, and the strip lies on the 2% of its mask that is lit.
- WAR-Dusk, V3 (`-866.0 13600.0 807.1 33461 7617`): the dark panel near the top is the wall behind a louvred
  structure the simple tier left out, as it took the lowest bucket's detail mode; UT3GL with `DetailMode=0` shows
  the same wall. The owner keeps the tier at the lowest detail mode, so Dusk stays as UT3GL draws it at
  `DetailMode=0`.
- WAR-OnyxCoast, O3: the ocean (`M_LT_Onyx_WaterPlane_DCR_Normal_01b`) is a cube map read by the reflection vector
  times (1, -1, 1). An opaque or masked colour that is a cube map read by the reflection vector is now drawn with the
  mobile pair's environment mapping (`USE_ENVIRONMENT_MAPPING`, lerp mode, amount one), its sphere map read made a
  cube read of the view reflected about the vertex normal, turned into the tangent basis and scaled as the material
  scales it: 32 retail materials. The ocean goes from (28, 27, 58) to (44, 38, 62) in a patch where UT3GL has
  (69, 55, 67); the rest is the evening sun's light pass and the water's normal map, which the programs have not.
- DM-Arsenal, A7: the jump boots (`EM.R x T_UN_CubeMaps_City01_Envmap x (408, 265, 61)`) kept their texture and
  lost the cube without a trace, with the constants that scale the reflection: pale white where UT3GL's are dark
  gold. A term times a cube it does not draw now takes the cube's mean colour (as a cube's colour without its
  reflection does); the boots draw gold. Shot beside it: capping the term's brightest channel at one, as for a
  dropped texture, drew them nearly black, and the mean then capped too. A cube not seen yet stands for a half (it
  stood for black).
- The main menu (G8): the three folds of its post-process material (scene^0.6 * 0.24: as now, the power alone,
  none) drew the same frame. The grade was noted whenever a view was made, the last one winning, and the final copy
  of the menu was graded on its first frame only. Each view now keeps its grade and notes it just before its own
  final copy; in game that changes nothing (a graded copy each frame), and in the menus the copy that reaches the
  screen is a view's without a grade, so the folds still draw the same frame: none can be judged there, and the
  menu's darkness is not the fold's.
- Water (A4, A5, S5), the owner's choice: a translucent material whose colour is a cube map's reflection (70 retail
  materials, the scene readers among them) is a sheet of the cube's mean colour times its tint at an opacity of
  0.5 (`opacity-water-sheet`), no reflection on it (shot at 0.75 and 0.5, the owner took the half). The soft sheets (186 retail materials,
  translucent, faded by depth and by the view: the Krall screen's mist, fog sheets) are drawn at a quarter of their
  opacity.

The cost (`fixed-view-bench.spec.js`, `-TIMERFRAMES`, `-FIXEDSEED`, alternated rounds after a warm-up, medians;
against the tip before these rules): with the environment map, the moving masks' means and the cube means, DM-Deck's
V1 GPU 4.44 / 4.41 ms, page CPU 23.5 / 22.6 ms, WAR-OnyxCoast's O3 GPU 3.91 / 3.88 ms (fastest rounds 3.45 both);
with the water and soft sheets and the dark light maps too (three rounds), V1 4.43 / 4.41 ms, O3 fastest rounds
3.48 / 3.44 ms: no change past the noise. Programs and load (a Chrome trace over the map's load, two boots each,
medians, main against this tip): VCTF-Suspense 51 / 105 programs (107 before), 274 / 438 ms compiling and linking (459), load
18.3 / 17.2 s; DM-Arsenal 46 / 93 programs (99), 232 / 397 ms (420), load 16.3 / 17.1 s.

**Evidence for each change, and the menus.** Each change of the round above was held against what it moves:

- The first-person Enforcer at Tokyo's V5 (dark olive before, white after in the sheets) is its light
  environment's state when the frame is taken, not a rule: the tip before these changes drew it white in three of
  four boots and olive in one, UT3GL near black in one boot and dark grey in another, and within one boot it holds
  for 40 s. Its material's description is the same before and after.
- The moving masks' mean (d6f23aa7) is reverted: shot with and without it on one probe build (Arsenal's A4, A5,
  A7, Coret's V3, Tokyo's V5, the menus), no surface came visibly closer to UT3GL; Coret's strip moved from
  (61, 74, 106) to (63, 77, 110) of UT3GL's (86, 116, 152), the powerup base's ring at A7 is alike either way.
- The fold of a post-process material into the grade (98d2eb87) is reverted: a census line on the same probe build
  listed every material a view folded, and only the main menu's (`MI_FX_MainMenu`, power 0.6, scale 0.24) was, on
  every map shot and the menus, where the final copy is not graded: it changed no frame.
- Each view's own grade at its final copy (092a476d) stays: on every map a 256x256 view (a scene capture into a
  texture, with no post-process settings of its own) has its final copy a few hundred frames in; with the grade
  noted when a view is made, that copy took the main view's grade (DM-Arsenal's highlights (0.6, 0.5, 0.3), Coret's
  (0.5, 0.4, 0.4), Suspense's, Onyx Coast's).
- The menus' backdrops (G8, G9) are dark because of the menu's post-process material: `MI_FX_MainMenu` (the scene
  to the power 0.6, times 0.24) is drawn by the scene-modulate rule, multiplying the frame by 0.24; UT3GL raises its
  HDR scene to that power first. Left out (a probe switch), the main menu's backdrop goes from 18 to 50 of UT3GL's
  84 and its right wall from 15 to 41 of 81; the menus' light passes (on the characters, skinned) are not the
  cause (`-SIMPLEDYNAMICLIGHTS` changes nothing there). The owner's choice: left out, by a general rule. A
  post-process material whose factor reads the scene itself (the scene raised to a power, `Power` or `SquareRoot`
  on a scene read, times a colour of its own) is not drawn (`scene-powered`, before `scene-modulate`): 4 retail
  materials (`M_FX_MainMenu` and its fallback, in two packages), none in the mods. Those that multiply the scene by
  a colour keep drawing (`M_FX_HitEffect`, the damage and death tints, 2). On the merged build the main menu's
  backdrop goes from 25 to 53 of UT3GL's 89 and its right wall from 19 to 48 of 89, the factions screens' mean
  from 30 to 34 (Iron Guard, UT3GL 46) and 25 to 28 (Krall, 41); Arsenal's damage and death views are unchanged
  (25 and 10 to 11, UT3GL 24 and 24).
- A light map's darkness by its texels rather than its scale vectors: decoding each texture light map's region in
  its four atlases (16 DXT1 blocks each) costs 4.6 ms natively for CTF-Coret's 1,783 texture light maps and 2.9 ms
  for Tokyo's 1,179; the atlases are 8 to 12 textures (3.5 to 6.3 MB) a map. The texels are not loaded when a
  light map chooses its parts (`FLightMap2D::Serialize`), so the choice would move to after its atlases load and
  before their upload frees them: not built, and the owner leaves it unbuilt (Tokyo's panel stays open).
- Water, the owner's choice of the two shot: the water sheet at half opacity.

## The simple renderer's surfaces without a light map

The simple renderer drew a lit static mesh or BSP surface whose base pass has no light (pass flags 0x1: no light
map, no vertex light map, no sky light) at its texture's brightness. UT3GL draws such a surface black, with its
emissive and the fog, unless a light's pass lights it. A console command written for the count (not kept) listed
every light in the scene and every primitive's light interactions under UT3GL, on 17 retail maps and two mod maps
(mesh elements):

| Map | elements | lights with a shadow map | no light map: unlit | sky light only | a light with a shadow map | dynamic lights only | light-mapped, and a light with a shadow map |
|---|---|---|---|---|---|---|---|
| VCTF-Suspense | 3083 | none | 140 | 155 | 0 | 0 | 0 |
| DM-Arsenal | 4959 | point 5 | 180 | 71 | 32 | 0 | 333 |
| WAR-OnyxCoast | 4283 | point 2 | 98 | 53 | 0 | 0 | 0 |
| DM-Deck | 5175 | none | 327 | 76 | 0 | 0 | 0 |
| WAR-Torlan | 5243 | none | 82 | 51 | 0 | 0 | 0 |
| VCTF-Kargo | 5599 | none | 200 | 82 | 0 | 0 | 0 |
| VCTF-Necropolis | 4400 | none | 209 | 134 | 0 | 0 | 0 |
| VCTF-Sandstorm | 3525 | none | 91 | 94 | 0 | 0 | 0 |
| WAR-Avalanche | 2593 | none | 88 | 76 | 0 | 0 | 0 |
| WAR-Dusk | 3719 | none | 169 | 154 | 0 | 0 | 0 |
| WAR-Islander | 5833 | none | 342 | 41 | 0 | 0 | 0 |
| WAR-Serenity | 3635 | none | 137 | 77 | 0 | 0 | 0 |
| CTF-Coret | 5397 | point 2 | 612 | 82 | 0 | 0 | 36 |
| DM-HeatRay | 3134 | point 4 | 108 | 84 | 0 | 0 | 493 |
| DM-ShangriLa | 4525 | none | 222 | 73 | 0 | 0 | 0 |
| DM-Sanctuary | 4578 | none | 120 | 69 | 0 | 0 | 0 |
| CTF-Strident | 3711 | none | 328 | 103 | 0 | 0 | 0 |
| war-Iscariot | 7207 | point 5 | 353 | 110 | 0 | 0 | 51 |
| dm-TokyoTrainwreck_RC1 | 5481 | point 9, spot 1 | 342 | 118 | 12 | 7 | 327 |

The nine directional lights on these maps are all in the light maps: no map has a sun with a shadow map. The lights
with a shadow map (a shadow texture, or a value per vertex) are point lights, on DM-Arsenal, DM-HeatRay, CTF-Coret,
WAR-OnyxCoast and the two mod maps (one of which has a spot light too). The simple tier drops them from the
scene (`bAllowDynamicLights` off, `FScene::AddLight`), so the surfaces they light without a light map were drawn at
full brightness, and the light-mapped ones they add a pass to without that light. A sky light reaches the base pass
and was drawn already.

Such a surface's base pass now takes the mobile pair's sky light (`SF_SkyLight`) at none: black but for its emissive
and the fog, as UT3GL's base pass draws it. The emissive is added after the light in the mobile pair, so it is never
darkened. Opaque and masked static meshes and BSP only: decals, skeletal meshes, blended and unlit materials draw as
before, and so does a colour no light pass would light (counts: the rules of `tools/dev/simplerules.py` over the
cooked retail game, 5,417 materials):

- a colour that is the material's emissive: the rules draw a lit material without a diffuse colour with its
  emissive as the colour (`bColourIsEmissive`), 74 opaque or masked ones, among them the sky of Suspense and Torlan
  (`M_UN_Sky_SM_Blue_Torlan_01`). Darkened, that sky showed the fog alone, a flat grey: the first build of this did;
- a colour whose emissive the rules dropped (7: ocean fallbacks, `Cube4_Mat`);
- a colour without a base texture, which the light pass programs cannot draw (49: 23 waters drawn as a cube map's
  mean colour, 26 flat colours).

A terrain section without a light map keeps its brightness too: no program draws a terrain's light pass (no map
here has such a section). The lights with static shadowing stay out of the tier's scene, so the passes they add under
UT3GL to surfaces without a light map (DM-Arsenal, CTF-Coret, the two mod maps) are not drawn.

No program of a light-mapped surface changes. A program's text is a function of its feature bits; with and without
this on VCTF-Suspense (the build before the material rules), every feature set drawn by both had the same vertex and
pixel text (CRC); only the first drew 0x0012, 0x0202 and 0x0212, only the second 0x0040 and 0x0240: unlit sets
with the sky light bit (0x02).

A player without a profile gets a random character each run (`MakeRandomCharData`), so two runs' first-person arms
differed for that alone. `-FIXEDSEED` (the engine's random streams from 0) gives one character per map in every run
under both renderers ("CustomChar - Load Assets" in the log).

What the frames show (11 views, `-FIXEDSEED`, each shot once the page has shown no loading or streaming notice for
5.6 s; pixels differing by more than 24 in a channel, the HUD's bands left out; the build with the material rules,
without this and with it, against UT3GL; the build with it also drew the static-shadowing passes below, which change
no pixel by more than 24 at these views):

| View | pixels changed | mean luma: without, with (UT3GL) | pixels differing from UT3GL: without, with |
|---|---|---|---|
| S1 | 1.9% | 76.2, 76.3 (52.1) | 74.9%, 75.3% |
| S3 | 3.4% | 57.0, 57.2 (49.3) | 47.3%, 46.8% |
| S4 | 3.0% | 67.8, 68.9 (40.7) | 71.4%, 73.3% |
| S6 | 10.1% | 74.9, 66.8 (57.8) | 36.6%, 31.4% |
| S7 | 4.0% | 56.1, 57.9 (48.4) | 26.0%, 29.2% |
| O1 | 2.4% | 43.6, 42.9 (57.3) | 76.0%, 76.3% |
| O5 | 3.0% | 67.6, 66.4 (62.6) | 60.5%, 60.8% |
| O6 | 4.2% | 71.4, 70.3 (63.9) | 44.0%, 44.2% |
| A1 | 0.5% | 22.4, 22.4 (20.2) | 4.0%, 3.7% |
| A3 | 0.5% | 25.1, 25.0 (29.5) | 13.8%, 13.5% |
| A6 | 0.3% | 26.2, 26.2 (21.0) | 5.3%, 5.3% |

Only S6 changes for the light: the underside of a static mesh with the engine's default material, a bright checker
without this, is dark as under UT3GL, and the sky stays as the rules draw it. Elsewhere the changed pixels are the
first-person weapon's sway, a turning pickup (S4), a flag's cloth (S3) and effects (O1, O6). The darkening costs
nothing to measure (`fixed-view-bench.spec.js`, `-TIMERFRAMES`, "SimpleGL, simple shaders", four alternated rounds of
20 s at Suspense's S6 and HeatRay's `787.6 3139.7 -938.4 32768 -1500`: the same draws, the rounds of each overlap).

**Static-shadowing passes: tried, dropped.** A build kept the lights with static shadowing in the tier's scene and drew
their passes (the shadow texture's red squared at the light map coordinate, or the vertex stream's value, times the
light). Beside DM-Arsenal's four shadow-mapped point lights (seen from 700 units) they add little that shows: at
`-8600.0 -6100.0 175.1 32768 -1000` (AP2, the most such passes found) 72 more passes change 0.02% of the pixels by more
than 8 levels. HeatRay's four such lights are toggled off in play. The cost against the darkening alone (medians of
four alternated rounds; page CPU, GPU-process CPU, GPU's fastest round, ms):

| View | passes drawn by hand: darkening alone, with the passes | page CPU | GPU-process CPU | GPU |
|---|---|---|---|---|
| Arsenal A1 | 65, 75 | 18.70, 19.12 | 5.37, 5.50 | 3.72, 3.72 |
| Arsenal AP2 | 160, 232 | 19.95, 20.45 | 6.08, 6.55 | 3.89, 3.81 |

At AP2 every round with them was above every round without in GPU-process CPU (6.45 to 6.71 ms against 5.88 to 6.17).
The owner dropped them (decision 8, 2026-12-15): what ships is the darkening alone.

**Sweep: no black where UT3GL is lit.** On the 17 retail maps and the two mod maps that load (CDOM-CBP3-Halcyon_v2 and
RR-Cx-CypressCoast give no pawn), a temporary console command listed every lit opaque or masked BSP element and static
mesh with no light map and no sky light, and the navigation point that sees each best (a line trace, the projected
area); up to six views a map, 86 in all (OnyxCoast, Serenity and Iscariot have none in sight). Each view was shot under
UT3GL, the rules alone, the darkening with those passes and the darkening alone (`-FIXEDSEED`, streaming settled), and
measured as the share of the frame that is black in SimpleGL (luma 10 or less) where UT3GL is lit (30 or more), the
HUD, minimap and weapon corner left out. Means: rules alone 0.302%, darkening with the passes 0.337%, darkening alone
0.339%; the darkening alone and with the passes gave the same picture in every view. One view exceeded the rules alone
by more than half a percent:

- WAR-Islander, `-3792.0 -1952.0 888.8 9057 11065`: 3.86% against 1.34%. No light is missed. The tier's detail mode
  (the lowest bucket's, 0, against UT3GL's 2) leaves out a girder's brackets, and the BSP behind them, which has no
  light map, shows: moss under the rules alone, black darkened. UT3GL draws that backdrop near black too ((6,6,30)
  with the meshes hidden). With the detail mode as asked the brackets come back (2.50%, all of it UT3GL's bloom around
  a strip lamp: 0.00% against UT3GL without its post-process), for 13 to 29 more draws a frame (Arsenal AP2: page and
  GPU-process CPU +6%). The owner keeps the lowest bucket's detail mode (decision 9, 2026-12-15).

Under the line: CTF-Coret's LED strip (`M_UN_Team_SM_UT99Logo_Blue01`, 0.38% more), whose panning emissive the rules
draw at rest about fifty times dimmer than UT3GL, darkens to black; a small panel on WAR-Dusk (0.32%). The darkest
view of all (dm-TokyoTrainwreck_RC1, 16.4%) is the same under the rules alone: a chain-link fence drawn black.
WAR-OnyxCoast's sea under the sunset is no darkened surface and stays as dark under every SimpleGL arm.

## The rules and the darkening together

The material rules merged with the darkening (no light passes, the lowest detail mode), `-FIXEDSEED`, streaming
settled, against UT3GL.

**The sweep's 86 views** (above), black where UT3GL is lit: rules alone 0.302%, darkening alone 0.339% (both without
the grade, which came to the rules after those shots), together 0.213% (Tokyo's fence, 16.4% -> 2.0%, is the dark
light maps drawn from their directional parts). Together is above both on 30 views, by more than half a percent on
four: DM-Arsenal V1 (0.85%), VCTF-Necropolis V4 and V6 (0.59%, 1.76%), WAR-Dusk V3 (1.96%). All of it is the grade
(Necropolis mid-tones (1.3, 1.3, 1.5), Dusk (1.25, 1.25, 1.3), Arsenal (1.3, 1.25, 1.3)) taking dark pixels to black:
the same build with the plain final copy is above neither arm on any view of the three maps.

**The 28 items** change only where the darkening changes them (S6's underside, above) or where the shot's
timing moves something (the Manta and the hoverboard, Arsenal's waterfall steam). Under `viewmode unlit` the darkened
surfaces stay black. The first-person Enforcer at Tokyo's V5 stays white in three boots (UT3GL: black, dark grey,
dark grey): the darkening does not reach skeletal meshes.

**At 3840x2160** (render scale 1, the Quadro P620 with nothing else of ours on it; its memory peaks at 1.1 of 2 GB,
the desktop's 0.2 included),
`fixed-view-bench.spec.js`, `-TIMERFRAMES`, a warm-up per arm and four alternated rounds of 20 s, medians in ms a
frame (main / together / together with the plain copy; every view is graded):

| View | GPU | Page CPU | GPU-process CPU |
|---|---|---|---|
| DM-Deck V1 | 15.2 / 15.9 / 17.6 | 32.3 / 32.5 / 34.0 | 26.4 / 26.7 / 27.7 |
| WAR-Torlan V1 | 14.9 / 16.4 / 16.5 | 32.5 / 33.6 / 37.1 | 22.5 / 22.8 / 24.2 |
| VCTF-Suspense V2 | 12.8 / 13.3 / 13.0 | 17.0 / 18.0 / 16.8 | 15.0 / 15.4 / 15.3 |
| DM-Arsenal A1 | 12.8 / 12.8 / 14.2 | 21.7 / 19.7 / 21.2 | 16.6 / 16.3 / 16.8 |
| DM-Arsenal A5 | 14.7 / 14.6 / 14.4 | 20.3 / 21.4 / 20.9 | 16.8 / 16.2 / 16.4 |
| DM-Arsenal AP2 | 13.4 / 14.8 / 14.7 | 21.9 / 23.3 / 24.0 | 18.0 / 18.0 / 18.1 |
| VCTF-Suspense S5 | 16.2 / 14.9 / 17.1 | 19.3 / 20.1 / 18.8 | 15.3 / 16.1 / 14.3 |
| WAR-OnyxCoast O3 | 12.3 / 11.7 / 12.6 | 18.0 / 16.4 / 16.9 | 15.9 / 15.4 / 15.2 |

The GPU figure (utilisation times time) swings by up to 3 ms between rounds with the GPU's clock. Paired by round,
over all views: together against main +0.37 ms of GPU (quartiles -0.05 / +1.21; fastest rounds +0.2 to +1.2 ms a
view), page CPU +0.43 ms and GPU-process CPU +0.14 ms (quartiles either side of zero); the grade alone -0.03 ms of GPU
(quartiles -0.24 / +0.21), page and GPU-process CPU within the rounds' spread: not measurable. The frames (33 to 54 a
second) wait on the page, not the GPU.

## The damage and death tints

The death screen on DM-Arsenal had gone dark (mean luma 10 at 1000 ms after `suicide`, UT3GL 23). The hit effect
(`FX_HitEffects.UTPostProcess`'s `MaterialEffect` "HitEffect", `M_FX_HitEffect`, shown by `UTHUD` with `HitColor`
(2, -1, -1) fading over twice the respawn delay) was the cause, not the grade: on one probe build, the frame
without the effect's draw was 23.4 and without the grade 11.1. Three things differed from UT3GL:

- The colour is `HitColor x vignette x scene + scene` (the vignette `T_FX_SceneModulate_01`, 0 at the centre, 1 at
  the corners); the reducer dropped the added scene, so the frame was multiplied by `HitColor x vignette` alone:
  black at the centre and everywhere as the tint fades. A term that reads the scene plus the scene itself is now
  that term plus the scene, and its draw blends as the scene times one more than its colour (in retail only
  `M_FX_HitEffect`'s description changes, in its two packages).
- The draw took the level's height fog (Arsenal has one), which mixed the factor towards the fog colour. A draw
  multiplied into the scene now takes none, as UT3GL's post-process tiles take none.
- UT3GL's chain runs the uber pass first, which grades the scene, gives it its gamma and writes the LDR frame; the
  hit effect then multiplies that frame. Multiplied before the grade and the gamma, a factor f showed as about
  f^(M/2.2) (M the mid-tones), so red's boost and green's and blue's cut were weaker. A material effect after its
  chain's uber pass is now applied by the final copy, after the grade and the gamma, clipped.

Mean luma and the colour at the top corners, Arsenal's death after 300, 1000 and 2500 ms (`look/p8-tint.png`):

| | 300 ms | 1000 ms | 2500 ms |
|---|---|---|---|
| UT3GL | 19.6 (52, 3, 3) | 23.0 (50, 10, 11) | 25.1 (26, 25, 27) |
| before | 10.6 (16, 6, 6) | 10.2 (19, 7, 7) | 11.3 (12, 11, 10) |
| plus the scene, no fog | 22.1 (31, 13, 13) | 21.7 (31, 18, 18) | 23.5 (23, 24, 25) |
| and after the grade | 18.6 (35, 2, 2) | 21.5 (49, 10, 11) | 23.5 (25, 24, 26) |

UT3GL's effect also offsets the scene's coordinates by a normal map (the smear at the edges), which the simple
renderer leaves out. The damage views (no hit effect in god mode), the menus, Arsenal's other views and Suspense's
(a fogged map) are unchanged. Cost while the effect shows (3840x2160, the death held 26 s with `MinRespawnDelay`
60, three alternated rounds): the final copy's modulation against the multiplied tile drawn into the scene, GPU
-1.2 ms a frame (every round -0.8 to -1.7), GPU-process CPU -1.0 ms, frame -1.5 ms: the full-screen tile is gone.

## A team colour laid by a mask

The first-person Enforcer's team-coloured parts (under UT3GL red, or blue on the blue team: the bar under the barrel
and the plate behind the rear sight) drew in the diffuse texture's own dark grey. Its material (`M_WP_Enforcers_01`)
is `D + lerp(Mask.R x Enforcer_Diffuse, D, Mask.R)`, the parameter black by default and set by
`UTWeap_Enforcer.SetSkin` to (1, 0, 0) or (0, 0.1, 2); its specular has the same shape with `Enforcer_Spec`, (7, 0, 0)
or (0, 0, 7). The reducer made the lerp a blend of `Mask.R x parameter` and D; the sum put D into both branches, and
of `Mask.R x parameter + D` kept D (the parameter is zero by default, and D scores higher anyway); a blend of D and D
is D. The mask's red is 0.32 (sRGB, 0.085 linear) on 5.7% of its texels and 0 elsewhere, and the diffuse under it is
dark (0.016 linear), so UT3GL's colour there is about 0.075 times the team colour plus D; its bright red glints are
the specular (about 0.075 x (7, 0, 0)), which no simple program draws.

A colour that is one texture's term now takes a team colour its reduction left out (`team-mask`, before `texture`):
a texture's channel (R, G, B or A, not a luminance) times a colour parameter (a live uniform of three or four
components), reached from the input through sums, blends' terms and static switches only, whose parameter the colour
does not carry, the channel's term neither a blend nor following the view. It is drawn as the colour blended toward
the parameter's colour (times the channel's constants) by that channel, the factor times the parameter's brightest
component up to one (`SCH_Brightest`, read per draw from its register): a parameter left black adds nothing, where a
blend toward black would darken what UT3GL draws unchanged. The programs are the blends by a texture there were.

**Census** (`tools/dev/simplerules.py`, retail's 5,612 materials and instances, and the mods' 6,965 in
`UTGame/Published/CookedPC`): 14 retail descriptions change, 7 materials in two packages each: the Enforcer's and the
Domination mod's six `DomPoint_*_Mat` (its texture plus its alpha times `LightColor`), which `UTGame/CookedPC` holds;
10 of the mods': the six `DomPoint_*_Mat` again, `DispersionPistol_DiffuseGlow_01_Mat` (two packages: its green
status light), `m_Metal_Panel_004` (CTF-Lime: 0.05 times its texture, plus `Color` times its dirt mask's red and a
reflection, now blended toward 1.66 times `Color` by the dirt) and `ContainerDoor01_Mat` (DM-SerenityBay: the door's
colour `CDoorInsideColor` by its red). The counters stay 0, 0 and 0. Left out on purpose: a channel times a constant
colour (`M_LT_Floors_BSP_DanceFloor`, the translocator's unlit team materials; a dim constant laid by a detail mask
would darken under a blend), emissives (the programs' emissive has no second term) and the specular.

**Shots** (`-FIXEDSEED`, streaming settled; the tip's page against this one, UT3GL on the tip's). The first-person
weapon's light differs between boots: two of the tip's four Coret boots and one of this build's four drew the whole
gun dark and tinted, the others white; the colours below are from boots in the same state. Mean colour of a box on the
part (the bar under the barrel, the plate behind the sight):

| View | Part | UT3GL | before | after |
|---|---|---|---|---|
| CTF-Coret V3, red | bar | (103, 69, 79) | (61, 68, 77), (66, 73, 80) | (116, 75, 83), (116, 75, 83) |
| CTF-Coret V3, red | plate | red at its sides | (70, 78, 89), (70, 78, 87) | (173, 99, 105), (166, 96, 103) |
| CTF-Coret V3, blue | bar | (68, 79, 156) | (22, 26, 48), dark boot | (69, 82, 155) |
| DM-Deck V1 | bar | (8, 5, 10) | (10, 9, 12) | (20, 11, 13) |
| DM-Deck V1 | plate | (16, 9, 14) | (13, 12, 15) | (29, 15, 17) |

The red and the blue now sit where UT3GL has them, at about its diffuse colour; UT3GL's plate is redder where its
specular catches it and darker elsewhere (its directional light). On DM-Legacy02 the held dispersion pistol's status
light is green as under UT3GL (it was not drawn). On CTF-Lime `m_Metal_Panel_004` is the high walls around the
middle (`0 0 450`, four headings): black before, the dirt now shows on them, and the share of the frame that is black
(luma 10 or less) where UT3GL is lit (30 or more), the weapon's corner and the HUD's bands left out, goes from 7.9,
10.6, 7.1 and 12.2% to 4.5, 7.0, 3.9 and 7.7% (mean luma 13.6 to 15.6 at the first, UT3GL 33.9); three views
elsewhere lose 0.9 to 1.3 points, and none of the map's 38 views gets darker. UT3GL's walls are
a dim reflection times the texture's alpha, which the programs do not draw. The Domination maps give no pawn on the
page, so the control points were not shot; `ContainerDoor01_Mat` is not in DM-SerenityBay's spawn view. The draws of
the changed materials take one more texture read and a mix.

## A constant plus a texture's channel

CTF-Lime (a mod map) drew its metal about half as bright as UT3GL, with a concrete speckle where UT3GL draws smooth
panels. 12 of its 28 materials are a texture times a colour times one half plus four times a dirt mask's red
(`m_Metal_Wall_001`: 2 D x Color x (0.5 + 4 Dirt.R); `m_Metal_Panel_004` has the same factor inside its reflection
product). The reducer's sum kept the dirt's term and dropped the half (a constant scores below a channel), and the
dirt's channel then masked the texture: 8 m x D x Color. The dirt mask is sRGB with a mean of 0.127 (about 0.02
linear): the surfaces drew about a seventh of UT3GL's diffuse, the mask's speckle showing. The lime is the panels'
`Color` (`mi_Metal_Panel_004_Lime`, (0.875, 1, 0)), not their light.

A constant plus a texture's channel times constants (no parameter, nothing that follows the view) is now that channel
read with the constant over the channel's constants as an offset (`FTexRead::Offset`, `FSimpleTextureRead::Offset`,
added after one minus; one minus of an offset read negates it); where the constant is the larger part, the sum is the
constant plus the channel at its mean, flat. The programs already add a constant to every channel read (the select's
mode and bias). CTF-Lime's walls draw 8 D x Color x (m + 0.125), which is UT3GL's diffuse.

**Census** (`tools/dev/simplerules.py`): 87 retail descriptions change (about 45 materials) and 124 of the mods'; the
counters stay 0, 0 and 0. Retail's: city signs whose blinking phase adds to one (`M_HU_Deco_SM_CitySign*`, now the
sign at the phase's mean, flat), lanterns (`M_HU_Deco_SM_ChineseLanterns_*`: one plus half the texture's luminance,
now a flat colour), broken glass (`M_HU_Deck_SM_Fwindow_Glassbroken2_Mat`, opacity +0.3), Onyx's unbreakable glass
(+0.5 on its window mask), a Necris infection arm (+0.3), a teleporter base's swirl and a torch, and TileBreak, cement
and moss floors (offsets of 0.004: nothing to see). On surfaces the owner has decided: the black liquid's masks
(`M_UN_Liquid_SM_NanoBlack_*`, +0.4; the large river is drawn, the others are scene readers left out) and the water
ripples (`M_Water_Ripple_Directional*`, +0.016, on a texture the engine vetoes as a normal map: not drawn either
way); no water sheet, waterfall, soft sheet or menu material changes.

**CTF-Lime** (16 views around the middle, `-FIXEDSEED`, against UT3GL; black is the share of the frame at luma 10 or
less where UT3GL is 30 or more, the HUD's bands, the minimap and the weapon's corner left out; the distance is the
mean absolute RGB difference there):

| View | black, before -> after (%) | distance |
|---|---|---|
| `0 0 200`, four headings (O0-O3) | 5.45 -> 0.54, 7.88 -> 1.80, 7.03 -> 1.34, 10.72 -> 1.11 | 32.9 -> 12.9, 41.0 -> 19.9, 52.9 -> 23.4, 39.6 -> 22.1 |
| `0 0 450` (P0-P3) | 2.66 -> 0.05, 4.02 -> 0.24, 2.33 -> 0.03, 4.39 -> 0.34 | 16.8 -> 8.1, 18.7 -> 8.9, 22.2 -> 10.5, 22.6 -> 11.3 |
| `0 1500 200` (Q0-Q3) | 3.55 -> 0.76, 8.43 -> 4.39, 8.65 -> 3.48, 5.10 -> 1.19 | 39.5 -> 27.2, 40.3 -> 33.5, 34.4 -> 22.4, 26.5 -> 14.0 |
| `0 -1500 200` (R0-R3) | 9.67 -> 4.32, 5.06 -> 1.77, 5.92 -> 1.78, 8.63 -> 5.40 | 34.7 -> 24.1, 36.5 -> 21.0, 40.5 -> 31.9, 43.8 -> 37.5 |
| mean | 6.22 -> 1.78 | 33.9 -> 20.6 |

Every view comes closer; the mean luma at `0 0 200` goes from 30.7 to 59.6 (UT3GL 64.5). The walls read as UT3GL's
smooth light panels and the floors' lime panels light up; what is left is the specular the programs do not draw.

**The sweep's 86 views** (`enforcer/sweep-compare.py`, the same black and distance, the team-mask build against this
one): mean black 0.215% -> 0.211%, mean distance 19.25 -> 19.24; no view
farther by more than 0.25 or blacker by more than 0.05 points. The one view past those marks (DM-Sanctuary V1, black
0.35 -> 0.01%) is a swinging blade caught in one run and not the other. None of the sweep's maps shows a changed
material in its views.

**Retail views.** Four headings at each sweep position of DM-HeatRay (city signs), DM-Deck (the broken glass)
and VCTF-Necropolis (the black liquid, the infection arm), 52 views on both builds: what differs is animation (a
billboard's frame, pickups turning); none of the changed retail materials is in sight, and none of them was found in a
view (`enforcer/heading-diff.py`). Onyx's glass was not looked for. On retail the rule's effect is in the census, not
yet on a screen.

**Blends the programs cannot draw: the branch first (tried, reverted).** RuneStorm's custom characters (`CH_Cx_Skeleton`,
`CH_Cx_Zombie`; `-FIXEDSEED` gives them on CTF-Coret, DM-Deck and VCTF-Kargo) lay two team colours by
`Char_SpecPower`'s red and green inside an outer blend by the team blend's luminance, a factor the programs cannot read.
Simplify collapsed both branches before taking one, so their first-person arms drew the diffuse alone. Taking the
branch first and simplifying it (with a tie-break for the branch that does not follow the view) kept the second team
layer: 81 of the mods' descriptions changed, and retail's two (the campaign globe, which the tier has no program for,
and the Redeemer's camera, not drawn) changed nothing on screen. On the arms that layer shows no colour, and the
tie-break dropped the rim's half: the arms drew brighter and farther from UT3GL (mean luma of the arm's corner at
Coret V3 75.9 -> 77.2, UT3GL 52.9; at Deck V1 47.4 -> 48.8, UT3GL 39.8). Reverted; the arms' team colours stay open.

**A lit material without a diffuse colour.** The Legacy maps' dispersion pistol (`DispersionPistol_DiffuseGlow_01_Mat`)
has no diffuse input: UT3GL lights it through its specular alone (dark grey) beside a red and a green glow. The
programs draw no specular, so its body is black: 1 retail material and 14 of the mods' are lit this way (skies and
lamps among them). Left as it is.

**`obj refs` traps the page.** `obj refs class=Material name=...` on CTF-Lime, after three `getall` commands, ends in a
WebAssembly trap in `FArchiveTraceRoute::FindShortestRootPath` (under `UObject::StaticExec`, from the console's exec):
"null function" on main (4d603337) and "table index is out of bounds" on this branch, so it is older than the branch;
on a fresh spawn the same command passes. The page's exec bridge (`installWorkerExec`) catches the trap and the engine
runs on. Open.

## The simple renderer's light environments

The simple renderer draws no light passes (`GRHINoLightPasses`), and a light environment then put all its light in
its sky light: a weapon in hand, the arms and the characters were lit by an upper and a lower colour alone, and a
skeletal mesh whose environment held no light at all (a base pass without the sky light) at its texture's
brightness, which the darkening of surfaces without light did not reach. UT3GL splits a representative light from
the environment (a point light towards its brightest direction, with what that direction holds) and draws it as a
light pass, the rest in the sky light, and adds a shadow-only light whose modulated shadow the owner casts.

A console command written for the count (not kept) listed the player's environment: the lights it takes, both
splits, the shadow light (`-FIXEDSEED`, a 1280x720 page, 14 s after the teleport):

| | Tokyo V5 (`379 2052 1525`, looking up through the fence) | Coret V3 (`2751.5 -2559.8 236`) |
|---|---|---|
| lights the environment takes | 14 point lights, mostly (2.6, 2.7, 4.1) from above and behind | a spot light overhead (4.0, 3.7, 2.1), the weapon base's light 28 units away (3.5, 3.3, 2.1), the level's sky light and three more; two directional lights hidden |
| UT3GL's representative light | (3.1, 3.2, 4.9) from (-0.32, 0.71, 0.62) | (3.3, 3.1, 2.0) from (0.04, -0.74, 0.67) |
| UT3GL's sky light, upper / lower | (0.23, 0.21, 0.34) / (0.12, 0.27, 0.55) | (1.97, 1.81, 1.03) / (0.54, 0.54, 0.56) |
| the simple renderer's sky light before (all of it) | (1.95, 2.00, 3.03) / (0, 0.07, 0.26) | (3.83, 3.58, 2.20) / (0.27, 0.28, 0.39) |
| UT3GL's shadow light | straight above (the pawn's ambient shadow source: no light there casts composite shadows), shadow colour black | straight above (the spot light), shadow colour black |

**A light environment after a teleport.** An environment recomputes what the static lights give it only on an
update tick in which its owner moved since the tick before (`FDynamicLightEnvironmentState::Tick`, Epic's); a teleport
moves the owner within one tick, which is rarely an update tick, so a player who teleports and stands still keeps
the light of where he was, under either renderer. That was most of the variation between boots: WAR-Torlan V3's
weapon was bright under UT3GL in one boot and dark in another, its environment holding the sun or not (0.20 against
1.11 at the luminance's constant term), and Tokyo V5's black, dark grey, dark grey. Play rarely meets it: a player
who moves updates it. Every capture below runs a console command written for it (`LEUPDATE`, not kept) after each
teleport, which updates every environment where it stands; the before arm is the same build with a switch (not
kept) that takes the light environment and the draws back to b9aa7feb's ways.

**UT3GL's dark weapon is mostly the shadow light's shadow.** With the environment current, Tokyo V5's weapon under
UT3GL measures 74 (mean luma of the first-person meshes' pixels) in each of three boots with dynamic shadows on, 137
to 139 with them off (`show dynamicshadows`, same boot): the player's hidden body casts the environment's modulated
shadow, black, over the first-person meshes.

The environment now splits off the representative light it would make (`ExtractBaseLight`: the direction and the
colour at the owner that `CreateRepresentativeLight` computes), keeps the rest in the sky light as UT3GL does, and
hands the light to the scene's record of the environment (`SetLightEnvironmentBaseLight`). Every base pass draw tells
the renderer whether its primitive is in a light environment and that light (`GRHISimpleLightHook`), and the simple
renderer draws such a primitive with the mobile pair's dynamic directional light beside the sky light
(`USE_DYNAMIC_DIRECTIONAL_LIGHT`: per vertex, the vertex normal, no specular), a second program per binding made at
the first such draw (`SF_EnvironmentLight`); the mobile shader's own comment has a light environment drive that
light's direction, and its sky colours are a light environment's too. A skeletal mesh in a light environment whose
base pass has no sky light takes it at none, as the darkened surfaces do. A primitive without a light environment
draws as before (a skeletal mesh at its sky light, or its texture's brightness). The modulated shadow is not drawn:
the tier draws no projected shadows. `-simplelog` names what each skeletal or light environment draw takes ("Simple
light"). Program texts without the new bit are unchanged (its define is the one Epic's generator writes as 0).

**What the frames show.** The sun sweep's 86 views (80 with first-person meshes in sight), each environment updated
after the teleport, `-FIXEDSEED`, streaming settled; the first-person meshes' pixels are those a run that draws every
light environment's draw magenta (a switch, not kept) gives, the HUD's bands left out, two pixels in from the edge;
mean luma (0 to 255) of those pixels:

| | UT3GL | UT3GL, no dynamic shadows | before (b9aa7feb) | A: the representative light (this) | B: A, and the shadow on the first-person meshes (not kept) |
|---|---|---|---|---|---|
| mean luma | 53.4 | 62.1 | 60.5 | 66.1 | 42.1 |
| mean distance from UT3GL | | 9.2 | 11.1 | 15.5 | 14.4 |
| correlation with UT3GL, pixel by pixel (where the light falls) | | | 0.605 | 0.677 | 0.664 |
| black (10 or less) where UT3GL is lit (30 or more): mean, worst view | | | 0.25%, 2.45% | 0.44%, 16.25% (Tokyo V3) | 1.59%, 38.8% (Tokyo V4) |
| Tokyo V5, three boots | 74, 75, 74 | 139, 139, 137 | 101, 101, 101 | 108, 108, 108 | 51, 50, 50 |

A lights the parts UT3GL lights (the correlation with UT3GL's pixels from 0.605 to 0.677) but at the representative
light's full strength, without the normal maps and the specular that break it up under UT3GL, and with the material
rules' dropped terms (the Enforcer's team colour blend leaves its masked parts white); it is brighter than before by
more than 3 levels on 37 views and darker on 21 (farther from UT3GL than before on 36, nearer on 18), and where an
environment holds one weak light the parts turned from it fall to the sky light's remainder, near black (Tokyo V3: the
sleeve). B is A with the environment's shadow light folded into the first-person meshes (the shadow colour, faded as
at the owner's far side, times all their light): darker than UT3GL on average, and dark where the shadow does not fall
under UT3GL (VCTF-Suspense S1, sunny). Before, the sky light alone, is the nearest in level, its losses (the
directional part spread over the hemisphere) about what UT3GL's shadow takes away. No one rule is nearest everywhere:
the owner picks.

**Cost** (`fixed-view-bench.spec.js`, `-TIMERFRAMES -FIXEDSEED`, a warm-up per arm and three rounds with the arms
alternated, 20 s each; the factions screen with its five Iron Guard characters by the capture tool's equivalent,
FPSLOG 5 over 30 s; medians in ms a frame, main / before (merged2) / A):

| View | GPU | Page CPU | GPU-process CPU |
|---|---|---|---|
| DM-Deck V1, 3840x2160 | 14.5 / 15.0 / 15.0 | 37.6 / 37.6 / 34.8 | 28.3 / 28.6 / 28.2 |
| DM-Arsenal A1, 3840x2160 | 11.5 / 12.0 / 12.0 | 22.3 / 23.3 / 23.0 | 15.8 / 16.8 / 16.5 |
| VCTF-Suspense V2, 3840x2160 | 11.3 / 12.5 / 12.3 | 20.5 / 20.9 / 19.6 | 15.8 / 15.7 / 15.7 |
| Factions (Iron Guard), 3840x2160 | 15.1 / 15.7 / 15.8 | 5.9 / 5.9 / 5.9 | 15.4 / 15.6 / 15.6 |
| DM-Deck V1, 1280x720 | 4.5 / 2.5 / 4.2 | 31.8 / 29.5 / 30.1 | 10.7 / 9.9 / 10.0 |
| DM-Arsenal A1, 1280x720 | 2.1 / 5.1 / 2.1 | 23.3 / 23.5 / 23.0 | 5.5 / 5.6 / 5.6 |
| VCTF-Suspense V2, 1280x720 | 4.9 / 5.4 / 2.1 | 21.8 / 21.7 / 20.9 | 4.4 / 4.5 / 4.7 |
| Factions (Iron Guard), 1280x720 | 2.9 / 3.0 / 3.1 | 5.3 / 5.5 / 5.5 | 3.5 / 3.5 / 3.7 |

Paired by round, A against before: GPU +0.02, -0.05, +0.04 and +0.02 ms at 3840x2160 (every round within 0.11), page
and GPU-process CPU within the rounds' spread at both sizes; at 1280x720 the frames hold at 60 a second and the GPU
figure jumps between about 2 and 5 ms with the card's clock. Not measurable. The work added: per light environment
update a few spherical harmonic operations and a render command; per base pass draw a call and, in a light
environment, a map look-up; per such draw two uniforms set when they change; per vertex a dot product.

Four variants were tried beside A: A plus the environment's shadow on first-person meshes, that shadow on the
directional part only, half the light directional and half in the sky light, and the last two together. The last was
nearest UT3GL by brightness and colour distance, but flat; A keeps UT3GL's shading (a weapon's side lit brighter
than its top, as on DM-TokyoTrainwreck), and the owner chose A. A light environment that keeps a teleport's old light
is Epic's behaviour under every renderer and stays as it is (owner). Captures that compare lighting refresh the
environments after each teleport.

## The census against the engine's own descriptions

`tools/dev/simplerules.py` describes every retail material without the engine; `-simplelog` prints what the engine
decided for each material it draws. Over the logs of 19 sweep maps, VCTF-Corruption and WAR-MarketDistrict (953
materials, 872 of them in the retail census) the two disagreed on the look or a rule for 6 materials, none now:

- The census did not veto a texture as a normal map by its content. A texture whose smallest stored level is nearly
  all unit vectors around (0.5, 0.5, 1) is a normal map whatever its settings (`NoteSimpleTextureContent`); the
  census read that content but never asked it. The water ripples (`M_Water_Ripple_Directional*`: not drawn) and
  splashes (`M_Water_Splash*`: the opacity is the vertex colour's alpha) read such textures, `TC_Default`, as colour
  or opacity. 48 normal-map vetoes instead of 34.
- A water sheet's opacity is half whatever the material's own, but the engine still multiplies it by the vertex
  colour's alpha; the census left the vertex colour out (`M_UN_Liquid_FX_Waterfall_MistFalls_01`).
- `M_UN_Liquid_BSP_DistortionRiver_Optimized` and `...OptimizedLIT` on VCTF-Suspense agreed already: `-simplelog` names
  an instance with a permutation of its own by its base material, and these two lines were the instances
  (`M_UN_Liquid_BSP_DistortionRiver_Suspense`, `..._OptimizedLIT_INST`), whose switches leave the distortion out.

The census changes in 14 descriptions (7 materials) and its counters stay 0, 0 and 0. The 81 materials not in the
retail census are mods' (DM-TokyoTrainwreck's packages, RuneStorm's skeleton and zombie) and decal materials, which
the census does not list.

## The lanterns: a sum's detail, a subtraction, an emissive's luminance

The owner on the flagged surfaces: the river stays, the city sign is fine, the ripples are normal maps; the switched-off
lanterns should keep their calligraphy ("the bands is just some normal maps"), and the blue lanterns drawn white are
a small issue.

**A constant plus a texture's channel** (`OffsetSum`) drew K + C x ch flat, K plus C at the channel's mean, where the
constant was the larger part: the switched-off lanterns (`M_HU_Deco_SM_ChineseLanterns_Off`, the luminance plus
(1, 0.8, 0.5)) lost their texture and the city signs their blinking phase. It is now (ch + b) x T with b = lum(K) /
lum(C) and T = (K + C x mean) / (mean + b): the sum's mean colour, K's hue included, and its contrast in luminance.
K in proportion to C gives b = k and T = C, the offset read as before (the black river, CTF-Lime's walls: unchanged).
Census: 20 retail descriptions (11 materials: the lanterns, the city signs' phase now a mask plus one, the ripples'
constants, which are not drawn) and 26 of the mods' (RuneStorm's gargoyles: the diffuse times one plus the emissive
texture's green, now a blend look; VCTF-RocketForst's `wallrock_bottom_green`: its factor the grass mask plus 0.78);
the counters stay 0, 0 and 0. At 3840x2160 against UT3GL and e3a10420: O2's switched-off lantern shows its
calligraphy (the sphere's luma 101 / 140 / 134, its spread 55 / 15 / 18, UT3GL's mostly the bands); L2's sign 149 /
70 / 73; R2's river 19.4 / 33.8 / 33.8; CTF-Lime's 16 views the same but for their camera; RocketForst's rocks no
blacker (black where UT3GL is lit 0.11% / 0.10% and 0.25% / 0.25%).

**The blue lanterns** (`M_HU_Deco_SM_ChineseLanterns_Blue`) lost their blue in three places:

- the diffuse, the luminance plus (-0.125, -0.125, 0.5): the old offset took only the constant's largest component,
  grey; the sum above keeps the hue (T = (0.733, 0.733, 3.16));
- the emissive, Clamp(a view-dependent blue glow - 0.75 x (1 - the texture's red)) + the diffuse x 0.4: a
  subtraction went through the sum's rule that lets a term following the view give way, so the subtracted term was
  drawn alone, positive, grey. A subtraction now keeps its first term there (3 retail descriptions, 2 of the mods',
  all blue lanterns); the emissive is then the blue diffuse x 0.4;
- that emissive reads a luminance, which the programs cannot read for the emissive: they drew the texture's colour,
  and the lantern texture is red (pink lanterns). Such an emissive is now the texture's colour with each channel's
  tint scaled by the read's mean over the channel's mean (at most 16), which keeps the mean colour (29 retail
  materials read their emissive so: the string lanterns, the Liandri tower tops, the mining bot, the scorpion podium).

L1's lantern (UT3GL's blue pixels): UT3GL (133, 145, 248), e3a10420 (247, 246, 247), the first two (183, 108, 182),
all three (128, 99, 176), at 77, 53 and 44 from UT3GL; violet rather than blue, as UT3GL's view-dependent glow is not
drawn. The tower top on WAR-PowerSurge and the podium on CTF-Coret change by a point or two, no blotches; the string
lanterns were not drawn from any view tried on CTF-Coret.

**Sweep** (86 views against e3a10420): black 0.234% -> 0.263%, distance 19.382 -> 19.390. The materials drawn changed
only on CTF-Coret and DM-HeatRay (the city signs; no view farther by more than 0.05); the views that moved, DM-Arsenal
V4 (black +2.15) and DM-Sanctuary V1 (+0.34, distance +0.79), draw the same materials in both runs: their sparks and
movers.

## A lit material without a diffuse colour: its specular as the colour

The Legacy maps' dispersion pistol (`DispersionPistol_DiffuseGlow_01_Mat`) has no diffuse input: its specular is
`DiffuseSpec.A` squared at power 5, its emissive a red and a green glow (`Glow.R x RedGlow + Glow.G x StatusLED`).
UT3GL lights its body through the specular alone, in the light passes, a dark grey with the texture's and the normal
map's detail; the simple renderer drew it black, 98% of the body exactly (0, 0, 0), the owner's "fully black".

A lit material without a diffuse colour whose emissive is at most a texture's channel's glow (none, or one channel)
and whose specular is a texture's term (no blend, cube, scene or view) now takes that term as its colour: a mask at
its mean, times 1 / (2 (power + 1)), the mean of a Phong lobe (R.L)^power over every light direction (Epic's
`PointLightPhong`; the power a uniform input's value, else Epic's 15). 2 / (power + 1), the lobe against a diffuse
surface under uniform light, drew the body six times too bright: the simple base is lit by the light environment's
sky light too, which never reaches a specular in UT3GL. The team colour the emissive's other glow lays is searched
beside the glow the emissive keeps, so the pistol is the team-mask blend of its specular texture toward StatusLED by
`Glow.G`, its emissive `Glow.R x RedGlow`: both glows stay. UT3GL's base pass reads no specular texture, so the
driver binds it itself on a free unit (`FSimpleMaterialInfo::OwnBase`), the base read as any other. The textures'
content now notes their alpha mean too (DXT3, DXT5, A8R8G8B8), which a read of `.A` takes as its mean.

Census: retail unchanged (its one such material, the `BabylonNight_Mat` sky, keeps its emissive colour); of the mods,
the pistol (two copies) and `1111blackmaterial` (Dm-1on1-Propyl: `propyl1 x 1/32`); skies and lamps (`lego_sky_mat`,
`Babylon_Mat`, `LEGO_SUN_MAT`, `C_lightglass_Mat`, the Sunset boat's flood lights) paint a full colour with their
emissive and are left as they were; the alpha means change no description (the mods' six `.A` offsets are sums in
proportion, where the mean cancels). The counters stay 0, 0 and 0. The pistol's body (1280x720, the pixels black
before; luma and spread, UT3GL / before / now / flat at its mean): at the spawn 12.8 and 11.4 / 0 / 15.1 and 7.7 /
13.4 and 2.7; G1 13.5 and 12.1 / 0 / 15.0 and 5.9 / 13.5 and 2.7; G1 turned round 8.8 and 11.9 / 0 / 15.6 and 4.9 /
15.2 and 8.9. Its highlights are not drawn.
Sweep (86 views against 484511d1): black 0.263% -> 0.215%, distance 19.390 -> 19.248, no view farther or blacker;
no retail material's description changes, so what moved is the sparks and movers of the last round's two views.

## The sniper rifle's lens: a blend's cube branch, and a blend times its own factor

The sniper rifle's lens and LEDs glowed white where UT3GL's are orange. Its colour (`M_WP_SniperRifle`) is its
diffuse texture blended by the mask's green toward twice a cube map read by the reflection vector
(`M_VH_Nemesis_EnvMap`, mean (0.22, 0.25, 0.25)); its emissive is that blend times the mask's green times a colour
parameter, (1.5, 0.2, 0) x 5. Two rules lost the orange:

- a blend's branch that is a cube's term has no texture of its own, and the blend programs read no cube: the driver
  bound the white texel there (`ResolveSimpleReads`), so where the mask picks the cube the lens and the LED strip drew
  2 x white, lit;
- the emissive's blend took the branch the score likes, the diffuse texture, which is dark where the mask is lit;
  UT3GL's emissive there is the cube's branch, (15, 2, 0) x the cube: orange.

The rules have drawn the lens so since they first drew blends (the first rules round: the lens pale, the strip
white); the renderer before them drew the diffuse texture and its emissive.

A blend's branch that is a cube's term is now the cube's mean colour times its constants (a cube not seen yet: a
half), as a term that keeps a texture of its own takes a cube's mean. A blend by a texture's channel times that same
channel is its second term times it (its first where one of the two is one minus the channel): where the channel is
lit, the blend is that term. The lens's colour is (0.43, 0.49, 0.50) lit, its emissive the mask's green times
(3.26, 0.49, 0).

Census: 53 retail descriptions change and 53 of the mods'; the counters stay 0, 0 and 0. The emissive's rule changes
the sniper rifle alone (two copies). The cube's mean takes the white texel's place in the others' blends: the armour
pickup's base ((1.25, 1.1, 0.5) x its cube, now (0.65, 0.53, 0.24)) and jump pad, the cave floors and walls
(`GoldCube1`, (0.41, 0.38, 0.25) for 2 x), the stop lights (35 x the robot cube, now (10.3, 10.7, 11)), the Necris
bulkheads (0.05 x, now 0.012), the corner supports, an urn, the turret's tracks, the opaque waterfalls
(`M_Liquid_SM_Waterfall_01` and its two-sided copy: 0.75 x their parameters x the river's cube, now 0.21 x), the
campaign globe's fallback (a cube not seen, at a half) and the Necris characters' reflection, whose default cube
(`T_CH_All_BaseCubeMap`) is black, as UT3GL draws it unless an instance sets another; of the mods, Tokyo Trainwreck's
station walls, trains, pillars and escalators (`StationCubemap`, (0.58, 0.59, 0.57)), a blood waterfall, a pool.

A/B at 1280x720 against UT3GL and c0fc02a9: the lens's lit pixels (luma 60 and over) are UT3GL (117, 87, 74), hue 19
degrees, saturation 0.37; c0fc02a9 (196, 200, 204), hue 215, 0.04; now (204, 165, 127), hue 30, 0.38. Orange as
UT3GL's, and brighter: UT3GL's weapon is darkened by the hidden body's shadow, which the simple renderer does not
draw. The LED strip and dot are orange.

## A sum's term drawn dark for what the programs cut of it

The bio rifle's charged glob drew black where UT3GL's is bright green, 88% of the frame when it fills the view; the
rifle's own lights were dark beside UT3GL's green dots; the four arms of the jump boots' base on DM-Arsenal stayed
dark where UT3GL's glow white with a yellow-green halo.

- The glob (`M_Bio_Blob_02`, unlit, its emissive the colour) is a blend at a half of nothing and a blend at 0.002
  whose first term the reducer takes: a green rim, `T_Web` x (30, 150, 1) x a fresnel; a second rim; and (80, 35, 15)
  x the sum of three products of `T_WP_Bio_Bugs` (mean 0.011) and a soft light texture. Since a sum's term that
  follows the view gives way to one that does not (b3c2ee2d), the bugs' term was kept: times a texture the programs
  do not draw, its constant is capped at full brightness, (1, 0.44, 0.19), over a texture whose mean is 0.011. The
  census mirror at the commit before gives the green rim, and the rules rounds' shots of the glob went black with the
  first run after it.
- The rifle (`M_WP_BioRifle_1P`) glows 128 x a moving pattern x its emissive texture squared, plus 4 x that texture:
  the first term was kept (the scores tie), its pattern a mask (mean 0.12) and its 128 capped, so the lights drew at
  an eighth of the texture where UT3GL's saturate.
- The powerup base (`M_Pickups_Base_Powerup`) glows its mask's red times the colour the pickup factory sets
  (`BaseEmissiveControl`), plus sparks, ten times a spark texture masked by a panning channel times the same: the
  sparks' term was kept by its score (a colour texture before a channel), so only the ring where the sparks run lit.

Of a colour's or an emissive's sum, a term the programs draw dark for their cap (its constant capped for a texture
they do not draw) now gives way to a texture's term that carries four times its light, before the view's rule and the
score. A term's light as drawn is its constant times its live values' defaults (one for those that read the time or
are zero by default: a value the game sets), its brightest component at most one where the programs cap it, times its
texture's mean colour or its channel's mean and its mask's mean, in luminance; a normal map's read has none, a blend
has its brighter branch's; dark is under a twentieth; both terms' textures must have been seen (a band whose content
is not noted, a reveal's edge, never takes a glow's place on an assumed half). A flat term never takes a texture's
place this way, an opacity's sums are as they were, and a constant plus a channel stays the offset sum. The glob is
its green rim (`T_Web` x (0.2, 1, 0.007)), the rifle's lights 4 x the texture, the base the mask's red times the
factory's colour. A first form of the rule (a tenth, a mask as a cut too, unseen textures at a half, opacities
included) changed 233 retail descriptions, among them vehicles' glows replaced by their spawn band and city signs:
too wide.

Census: 32 retail descriptions change (16 materials, most in two packages) and 13 of the mods'; the counters stay 0, 0
and 0. Every one is a glow that drew dark for the cap and now draws its other term: the glob and its two rims, the bio
rifle, the link gun (its emissive texture x 24 where 9,600 x a mask was capped), the shock rifle's fallback, the bio,
shock and medium health ammo, the powerup base, the storage towers (three), the tech cylinder, the bubble tubes,
Deimos' jump gate (a fire texture where the roiling flame's negative constant drew black); of the mods, the same and a
gas giant's ice ring, two light rays and a tower disc.

A/B at 1280x720 against UT3GL and c0fc02a9: with the glob filling the view the frame is black (luma 10 or under where
UT3GL is lit) on 86.5% before and 4.1% now, its mean (7, 8, 7) now (25, 43, 24) against UT3GL's (218, 236, 169):
green, darker than UT3GL, which saturates the rim to a pale green (here its constant is capped at full brightness); in
flight 1.1% black before, 0.2% now, and the black ball is gone. The rifle's green lights (hue 70 to 160 degrees,
saturated and bright, in the weapon's corner) cover 565 pixels in UT3GL, 10 before, 546 now. A7's base: 6,654 / 2,975
/ 5,160 pixels at luma 200 and over, its four arms lit; UT3GL's yellow-green halo is its bloom, which the simple
renderer does not draw.

## A sum in a read's coordinates: the side that reaches them

Arsenal's health vials showed their caps without the cyan tube between them. Every pickup's opacity is a reveal band,
`T_FX_VehicleSpawnBand3`'s red (white below v = 0.525), read at the second set of coordinates moved by a parameter:
`TexCoord1 + (0, -1) + (0, 1.8) x ResIn`, `ResIn` zero at rest (`UTPickupFactory`; it falls from one to zero over
1.5 s while an item respawns). The walk of a read's coordinates took the first side of a sum that looked like a
coordinate expression, a product among them: it followed `(0, 1.8) x ResIn` and read the band on the first set at a
tiling of (0, 1.8), which cut the vial's tube away at the masked test's third. On the armour, the helmet, the shield
belt, the berserk and the invisibility pickups the reveal's edge glow (`T_FX_VehicleSpawnBand_Exponent` x (5.5, 3.3,
1.1)) drew as lines across the first set's layout, and the teleporter's portal read its distortion texture at a
twentieth of its size.

Of a sum in a read's coordinates, the side that reaches a coordinate set (a coordinate expression, a panner or a
rotator, not through another texture's read) is now the read's and the other an offset the programs leave out; where
both or neither reach one, the walk is as it was. The band is read at the second set: the vial whole, its tube cyan.
The offset itself is not drawn: the band's textures clamp, so at rest UT3GL reads their edge over the whole item
(the reveal band white, its edge glow black), and the programs read them where the second set lies; an item whose
second set passes the band's edge is cut there and shows the edge glow's line (the jump boots at A7, less cut than
before).

Census: 76 retail descriptions change and 67 of the mods'; the counters stay 0, 0 and 0. The pickups' reveal and edge
glow, now on the second set (the ammo, health, armour, helmet, thigh pads, shield belt, jump boots, berserk,
invisibility, invulnerability, UDamage, the stasis field, the power node's spawn base); the teleporter portals, the
power core's flares and sphere, the Ocean Relic water walls and the vehicles' fallbacks, at their own tiling where a
product in the offset set it (the portals' distortion texture had been read at a twentieth of its size); ASC's tree
foliage, read at a thirtieth of its size, its alpha mask with it, now at its size; the ripples, which are not drawn.
Of the mods, 29 foliage materials (the masked foliage masters and their instances, CTF-CBP3-Krodan's ivy and tree
lines, ferns), flags and banners in the same way: their colour and alpha read at 2.5 to 5% of their size for a wind's
sway added to the coordinates.

A/B at 1280x720 against UT3GL and c0fc02a9: the vials show their cyan tubes (A1's distant vials: 26 / 5 / 11 saturated
green-cyan pixels); their lower parts, past the band's edge on the second set, are still cut, as the jump boots are at
A7.

Sweep of the three changes together (86 views on 16 maps; UT3GL, c0fc02a9 and the branch captured in one session with
-FIXEDSEED): black where UT3GL is lit 0.213% -> 0.216%, mean distance to UT3GL 19.419 -> 19.204. Closer by more than
0.25 in two views, Tokyo Trainwreck's V1 (72.4 -> 54.0: its floor's reflection branch, white, now the station cube's
mean) and V3 (7.6 -> 6.8); farther in two, DM-Arsenal V4 (+0.28) and DM-Sanctuary V1 (+0.70, black +0.33), whose
movers stand elsewhere in each run (both runs describe the same materials there but for the pickups, described as the
map loads). The decided surfaces keep their rules: the census's material and opacity counts are the same, no water
sheet, soft sheet or menu material changes (the ripples' description changes; they are not drawn); A4's water 36.7 ->
36.2 against UT3GL, S6's underside 13.9 -> 13.8, Tokyo's last panel (V5) 37.42 -> 37.43 and black on 2.05% both times,
the weapons lit by their light environment's light as before.

## A static permutation's textures: the instance's

The Necris characters' reflection branch drew black. `M_CH_Necris_Global`'s colour is a lerp by `Char_Emissive.G` from
the lit `Char_Diffuse` to `Char_ReflTex` (at the reflection vector) x `Char_Cubemap_Multiplier`; the cube's default,
`T_CH_All_BaseCubeMap`, is black on all six faces, and every Necris instance has `M_CH_Necris_EnvMap` (mean 0.217,
0.247, 0.251), set by `MI_CH_All_Necris_Base` or by itself, with a team colour for the multiplier. The blend programs
draw that branch at the cube's mean, but a static permutation's resource is compiled from the base material's
expressions and held nothing of its instance, so its description took every parameter's means from the default: black
times the team colour, where UT3GL draws the env map times it (red (0.17, 0.012, 0.013), blue (0.022, 0.037, 0.21)).

A static permutation's resource now knows its instance (`FMaterialResource::SetInstance`, from
`UMaterialInstance::AllocateStaticPermutations`), and a read's means are those of the texture its parameter has in
that permutation (`FTexRead::Value`): the instance's, else that of the nearest instance it is made from, else the
default. What a texture may be shown as is still decided by the default. The census mirror follows
(`instance_texture_values`; a texture imported from another package is looked up as that package's own objects are
read, without its name).

Census (it follows an instance's parents through other packages, "The census through other packages' instances"):
120 retail descriptions change and 7 of the mods'; the counters stay 0, 0 and 0, the rules' counts the same. The
Necris branch, (0, 0, 0) -> (0.217, 0.247, 0.251) x the multiplier, in all 116 Necris instances alike (bodies, heads,
helmets, add-ons, shoulder pads, face masks, the first-person arms, `MI_CH_All_Necris_Base` and its `BioDeath`
instance). `LT_Confrontation`'s liquids, whose emissive is times a cube at its mean: the instance's cube,
(0.273, 0.284, 0.275) -> (0.127, 0.141, 0.2) and (0.156, 0.138, 0.145), and the water sheet the same cube's mean; in
the mods the same liquid's copies (KaMi_XText's confrontation materials, `Water`, `confrontationwater_INST`).

A/B at 1280x720 against UT3GL and c0fc02a9 (a Necris bot on CTF-Coret, frozen in view by `PlayersOnly`; the bots join
the team the player is not on). Red Akasha, in the same pose in both builds: her armour, white in c0fc02a9, is the
env map's mean times the team's multiplier, a light blue-grey with its red lights; the body's distance to UT3GL
47.0 -> 39.3 (UT3GL's armour is darker still: its reflection shows the cube's dark parts). Blue Akasha alike (light
blue-grey; UT3GL navy). WAR-Confrontation's river: its sheet is darker and no bluer (37, 35, 34 -> 36, 33, 33 against
UT3GL's blue 43, 40, 45; distance 13.7 -> 14.8): the cube the instance sets is darker on average than the default,
and UT3GL reflects its bright part there. Seen from high above, neither build draws the river's sheet; UT3GL does.
The bio rifle's glob, the sniper rifle's lens, the ring at A7 and the health vials draw as at the round's other fixes
(glob 400 ms: black 4.1%, distance 177.2 -> 177.3). The held weapons' brightness differs by up to a tenth between
boots of one build (the sniper rifle 29.2 and 32.4 in two boots of this one): the light environment's state, not the
materials, whose descriptions are the same.

Sweep (86 views on 16 maps against the same UT3GL captures): against the round's other fixes, every view within 0.1
of its distance but three whose scene moved: DM-Arsenal V4 (+3.96, its movers stand elsewhere), DM-Sanctuary V1
(-0.17, likewise) and Tokyo Trainwreck's V5 (+5.19, a newspaper blowing past the camera; its last panel is black as
before). Without Arsenal V4 and Tokyo V5, black 0.193% -> 0.193%, distance 18.855 -> 18.855; against c0fc02a9
0.189% -> 0.193% and 19.080 -> 18.855. The decided surfaces keep their rules and descriptions (no description
changes on the sweep's maps): A4's water 36.2 -> 36.4 with the held weapon, S5 36.4, S6 13.8 -> 13.7.

## The census through other packages' instances

The census described an instance with a permutation of its own only when its chain of parents stayed in its package
or reached a material another package holds: an instance made from another package's instance was skipped. Most
characters' instances are such (every Necris instance is made from `CH_All`'s `MI_CH_All_Necris_Base`). The census
now indexes every package's instances as it does their materials and follows the chain through them, for the base
material and for the textures the chain sets; a name imported from another package is looked up as that package's own
objects are read, without the package's name.

613 more retail descriptions (6225) and 166 more of the mods' (7131); none of the others changes. Retail's are the
characters' instances of every family (Iron Guard, Ronin, Corrupt, Necris, Krall, Twin Souls; bodies, heads, helmets,
add-ons, first-person arms), the cinematic and crowd characters' and a few static meshes' (the Necris bases, rocks);
the mods', the CryA pack's (`MI_Cx_CryA_*`) and Cx's statues, vehicles and weapons, characters' team instances and
DOM_MTContent's. The counters stay 0, 0 and 0 over them (normal-map vetoes 48 -> 50 in retail). Against the engine's
`-simplelog` over this round's 20 runs (the sweep's 16 maps, Arsenal twice, Onyx Coast, Suspense: 958 descriptions of
942 materials, an instance's permutation logged under its base's name) the agreement is as before: 874 agree, one
disagrees on the look (the translocator's trail), 83 are not in the census.

## The census's look class of a blend a mesh program draws as one term

Against the engine's `-simplelog` the census disagreed on one material's look: the translocator's trail
(`M_Trans_Trail`), a blend by the vertex colour's alpha, "translucent+vertex colour+blend" in the engine and
"translucent+vertex colour" in the census. `GetSimpleLookClass` takes the look from the description, where any blend
has its factor (a blend by the vertex colour, by a read on coordinates past the second set, a colour times a mask);
the census took it from what a mesh program draws, which for those is one term. It now takes the blend from the
description, as the engine does; a blend is never "tinted". The mesh programs' features are as they were.

Census: the look class of 10 retail descriptions changes and of 79 of the mods' (vertex-painted terrain, rock and
wall blends, LC's foliage, ground and wall instances, the beams of the sniper rifle and the Hellbender); no rule, term
or counter changes. Against `-simplelog` over this round's 20 runs (958 descriptions of 942 materials): 875 agree,
none disagrees, 83 are not in the census. The three other lines that had looked like disagreements were instances'
permutations logged under their base's name and set against the base: `M_HU_Floors_BSP_Asphalt01` (the base plain,
`M_HU_Floors_BSP_Asphalt01_Color01`'s permutation tinted by its colour parameter) and Suspense's
`M_UN_Liquid_BSP_DistortionRiver_Optimized` and `..._OptimizedLIT` (the bases read the scene through their distortion;
`M_UN_Liquid_BSP_DistortionRiver_Suspense` and `..._OptimizedLIT_INST` switch it off and are drawn as they are, as
the census describes them).

## Three rules: a cube's +Z face, a normal map's alpha, translucency in fog volumes

The picks from the decision sheet: the Necris characters' armour, Arsenal's waterfall splash and
WAR-Confrontation's river seen from above.

**The Necris armour.** UT3GL's armour is navy where ours was a light blue-grey. Lighting is not the difference: the
lerp to the reflection branch sits inside the lit diffuse in both. The composed characters' material is
`MI_CH_All_Necris_Base`'s permutation, whose `Char_HasReflection` is off: its cube is read by the reflection vector
as the material computes it, in tangent space, which leaves the surface along its normal, where the cube's +Z face
lies (`M_CH_Necris_EnvMap`'s +Z face averages 0.14, 0.18, 0.22; its six faces 0.22, 0.25, 0.25). A blend's cube
branch read so now takes its +Z face's mean (`CubeFaceMean`); read by a transformed vector (the parts' own instances,
`Char_HasReflection` on) it keeps the six faces'.

**The splash.** `M_Water_Splash03` takes its opacity from `T_Water_Splash_Normal`'s alpha, a mask kept beside the
normal; the normal-map veto removed the read, leaving half the vertex alpha: large square sprites. A normal map's
alpha channel is no normal and is now read as one channel (`IsNormalMap`, `ReadsNormalMap`, the mirror's `classify`).

**The river.** WAR-Confrontation's water planes lie in three constant-density fog volumes. A translucent draw there
has a base-pass vertex shader that integrates the volume's density (`ApproxFogColor`, `FirstDensityFunctionParameters`,
`FogVolumeBoxMin`/`Max`); the binding took those constants for another vertex factory, and no program drew it
("no program ... on streams 2f79": the plane's simple vertex light map). Those constants are now known: the draw takes
the mobile programs on its own streams, without the volume's fog, as the height fog's own pass is left out. No new
program variant; on Confrontation's views 12 more draws a frame take the mobile programs.

Census (retail / mods): 64 / 64 descriptions change; the counters stay 0, 0 and 0; normal-map vetoes 50 -> 21 and
103 -> 77. The +Z face: the Necris base and its BioDeath instance and eight male part instances (helmets, add-ons,
shoulder pads) with the switch off, the cave rock floors and walls (B branch 0.41, 0.38, 0.25 -> 1.05, 0.85, 0.56), the Urn, the HU corner supports, Malcolm;
in the mods Tokyo Trainwreck's station props (0.58 -> 0.54) and the ivy and rock (about 2.5 times brighter). The
alpha: the water splashes (8 retail, 11 mods), the foliage's leaves and branches and the curtains (their opacity
read, was unknown), blend masks of snow, grass and rock (was unknown). The fog volumes are placement, not material:
the mirror cannot count them. In the sweep's 16 maps and Confrontation, 15 materials logged "no program" with only
the fog volume's constants and now draw (the river, light beams, camera flares, the power nodes' effects, the
teleporter swirl, waterfalls; on Sandstorm the sand walls, lightning, the Scavenger's shield link, the willow wisps,
the health and weapon bases' glows); 6 others stay without a program (terrain decals with the terrain's vertex
factory, characters' skinned base passes with a `LightDirection`).

A/B at 1280x720 against UT3GL and main (f8a9cf39), bots frozen in view with `PlayersOnly` (each run's bot stands
elsewhere): Akasha's armour, red team and blue, from silver-white to a navy grey, near UT3GL's navy. C1, the river
from above: its sheet now draws (the decided grey water sheet at half opacity; UT3GL's water blue), distance 28.5 ->
27.8; C3, outside the fog volumes, the same. The splash: its sprites take their soft mask (no straight cuts in the side
view, 22.8 -> 22.6); the bright cloud over it is `M_Water_Drip_2`, which this rule does not touch (A5 65.3 -> 66.9).
Tokyo Trainwreck V3 is farther (7.8 -> 9.7): the mod uses `M_Water_Splash03` as dust, and its sprites now show a haze
UT3GL keeps fainter (UT3GL's opacity is three reads of that alpha, mean 0.15; the programs draw two, the third left
out at most opaque). Tokyo V1 is closer (56.6 -> 54.9: the station props' reflection, +Z face).

Sweep (86 views, against main's captures): black 0.230% -> 0.211%, distance 19.310 -> 19.178; without three views whose
scene moves (DM-Arsenal V4 and DM-Sanctuary V1's movers, Tokyo V5's newspaper), 0.190% -> 0.190% and 18.942 -> 18.924.
Beyond 0.1: Tokyo V1 -2.53, Tokyo V3 +0.92. The decided surfaces are as they were: A4 36.45 -> 36.54 and S5, S6, O1,
O3 move only in the held weapon (S5 36.40 -> 36.30, S6 13.71 -> 13.99) and the orb's animation; Tokyo V5's last panel
black on 2.05% as before; the weapons lit by their light environment.

**An opacity's left-out read at its mean.** The splash's opacity is that alpha read three times (`T_Water_Splash_Normal.A`
at three sets of coordinates, mean 0.15 each); the programs draw two and took the third at one, its brightness capped.
An opacity's term now takes a read the programs do not draw at its mean (a colour read by its red channel), the cap
after it. The opacity has a role of its own (`SRO_Opacity`), so a blend's factor keeps the cap. Census: 245 retail and
180 mods descriptions change, opacities only (opacity-channel 123, opacity-view-faded 119 in retail: beams, water,
fog and mist sheets, fire, splashes); the rules' counts the same, counters 0, 0 and 0; against `-simplelog` over the
round's runs 871 agree, none disagrees, 83 are not in the census. Against main: the splash 65.3 -> 66.2 (Arsenal's
plan view; 76.6 -> 63.3 in a second capture of the same view, the sprites random), its side view 22.8 -> 22.0, Tokyo V3
7.8 -> 7.3 (the dust as faint as UT3GL's): together 95.8 -> 95.4. Sweep: black 0.230% -> 0.251% and distance 19.310 ->
19.190, all of the black in DM-Arsenal V4's movers; without the three moving views 0.190% -> 0.190% and 18.942 ->
18.907, no view farther by more than 0.1. S5's waterfalls are fainter (40.7 -> 39.0, nearer UT3GL's); its river
sheet, A4, S6, O1, O3, Tokyo V5 and the weapons' light are as before.

## `obj refs` and the expressions a material's texture dependency lengths outlive

`obj refs class=<Class> name=<Object>` (`UObject::OutputReferencers`, then `FArchiveTraceRoute::FindShortestRootPath`)
trapped in the page at a call through a bad function pointer: "null function", "table index is out of bounds", or
"memory access out of bounds" in `UClass::SerializeDefaultObject` under it. On CTF-Lime with `-FIXEDSEED`, whose player
is RuneStorm's custom character Cx_Savior, the first `obj refs` after the world came up trapped on 5 boots of 5, on the
shipping build and on the `wasm` one; without `-FIXEDSEED` 15 of 15 passed. On DM-Deck with five bots and `obj gc`
before each, the shipping build trapped on 2 boots of 2 (at the first `obj refs` and the third). The Linux build crashed
the same way (SIGSEGV in `GenerateObjectGraph`, in `SerializeDefaultObject`, or a jump to a heap address) on 4 runs of
4: DM-Deck, an exec file with `obj gc` and `obj refs`.

The trace route serializes every rooted object and every object it is handed: a pointer it has not met that reads as
tagged (`RF_TagExp`) is serialized in turn. The pointers that were no object came from one place, a material's native
serialization: `FMaterial::TextureDependencyLengthMap`, expression to texture dependency length, written by the material
compiler and read by the material editor alone. A package keeps the map of the material's last compile, so an expression
deleted after it is still named there and saved with the package, though the material's `Expressions` no longer lists
it. Loaded, the map is all that holds it, and the garbage collector does not see the map: the first collection frees the
expression and the map names freed memory. What that memory holds by then decides whether the trace route serializes it.

A diagnostic build counted it. Keys outside their material's `Expressions` at load: on CTF-Lime 7 of
`CH_Cx_Savior.M_CH_Cx_Savior_MainBase`'s 188; on DM-Deck with five bots 62 in 5 of 443 materials, the shock rifle's
three (their SM2 resource; a startup package, never collected), `LT_Floors.M_LT_Floors_BSP_Master` (2) and the custom
character `CH_Cx_Skeleton.M_CH_Skeleton_MainBase` (8). The trace route met 6 and 7 pointers that were no object on
CTF-Lime (two runs) and, after `obj gc`, 9 on DM-Deck, all of them those keys: freed expressions whose memory still held
their class, outer and name (`MaterialExpressionConstant_9`, flagged unreachable, begin- and finish-destroyed), or other
data by then. The Linux build met the same two of `M_LT_Floors_BSP_Master`.

`UMaterial::Serialize` now drops, when it loads, the lengths of expressions that are not in the material's `Expressions`
(`FMaterial::RemoveExpressionsNotIn`): the material editor reads the lengths of the expressions it shows, which are
those, and a compile writes the map anew. It runs at load only: 0.48 ms for the first 400 materials of DM-Deck's load on
the Linux build. With it, 180 `obj refs` over 6 boots of the CTF-Lime case (three on each build), 20 over 2 boots of the
DM-Deck one and 20 on the Linux build passed; its diagnostic build on Linux met no pointer that was no object.

## A cinematic after the page's loading movie: its text, and the game's sound under a movie

Reported in the page: a new campaign's intro played with "Mission Selection" over it and the mission selection's music
under it; when the page lost the focus the movie's own sound stopped and the music went on.

- The text. `UTGameViewportClient.DrawTransition` adds the loading screen's overlays to the movie player in the frame
  `LoadMap` draws before `PlayLoadMapMovie`, and the stop of an engine movie empties them (`StopCurrentAndPlayNext`).
  Retail's player does the same: the demo's `UT3Demo.exe` (11 October 2007, the only Epic binary of the game here)
  empties the overlays' array (44-byte entries at the player's 0xAC) in that function, at 0x490CB7. The page's
  loading movie ended in `GameThreadStopMovie`'s page branch, which left them, so the next movie the engine played
  itself drew the last load's text over every frame: the campaign's cinematics, which the mission selection map plays
  right after its load (`AUTMissionGRI::PlayBinkMovie` stops the page's movie and starts the cinematic), and any
  `MOVIETEST`. Only the first such movie: its own stop empties them. A load whose movie the page did not have yet
  kept them the same way. Both now drop them, and the player names the text it draws over a movie of its own when
  the movie starts (`Movie: <name> has the text "...", "..." over it`).
- Checked in the page (headless Chromium on the GPU, a new campaign opened from the menu): before, the intro's frames
  1.5 to 9 s in had "Mission Selection" over the movie; after, six frames 1.5 s apart show the movie alone and the
  player names no text over it. The page's loading movie still has the load's text through the load, and the text
  goes with it (`load-movie`).
- The sound. Retail's player silences the game while a movie plays: `UT3Demo.exe` sets `GGlobalAudioMultiplier`
  (UnAudio.cpp's global that every sound group's volume is multiplied by, `UAudioComponent::UpdateWaveInstances`;
  read there at 0x615056) to 0 when it opens a movie with its sound (0x491A6C) and back to 1 when the last movie
  ends and nothing follows (0x490D4B). Our player never set it. It does now, for its own movies and for the page's
  loading movies (the engine's movies too), with a line each way (`Movie: the game's sound is silent while it plays`,
  `... is heard again`). The game's sounds play on unheard and are heard again where they are.
- Focus. `SDL2Viewport` mutes the movie on a focus loss (`GFullScreenMovie->Mute`), as `WinViewport` does on
  `WM_KILLFOCUS` (retail logs "Mute bink movie"); the game's own sound has no focus rule: `OnLostFocusPause` pauses a
  match only with `[Engine.Engine] bPauseOnLossOfFocus`, False in `BaseEngine.ini`. Under retail's movie the game was
  silent already, so a focus loss silenced everything; ours went on playing the music. Retail's unmute also sets the
  multiplier back to 1 while the movie still plays (0x48CD1E): after a focus round trip the game is heard under the
  movie again. Not copied: the game stays silent until the movie ends.
- Checked in the same runs: before, the mission selection's music (`A_Music.Music.UT2007MissionBriefingCue`, on the
  mission player controller's audio component) had a volume multiplier of 0.081 under the intro, its playback time
  going from 21.2 to 29.1 s; after, 0 under the intro (5.3 to 18.3 s), the game heard again when the tutorial after it
  ends, and the next level's sounds playing at their volume. The startup logos, `-nomovie` and the audio unit pass.

## The sound off while the tab is hidden

- The UE2 pages (engine-ut2004, -ut2003, -uc2, -uc1, -u2, -xmp) silence the game while the tab is hidden: a
  `visibilitychange` callback registered on the engine's thread sets the OpenAL listener's gain to 0, and back to 1 when
  the tab shows (engine-uc2's notes that its device sets each source's gain, never the listener's). This page had
  nothing of the kind:
  the game, and a movie's sound, played on in a hidden tab (a blur only muted a movie, `SDL2Viewport`'s focus rule).
- `UALAudioDevice` sets no listener gain either (each source's, and the movie stream's, `AL_GAIN`), so it now does the
  same in the page: `Init` registers the callback once its context is current, and applies the state at once if the tab
  is hidden already; `Teardown` unregisters it. The game ticks on. Under `-UFRONTLOG` each change logs
  `ALAudio: the tab is hidden: sound off` / `... shown: sound on`.

## The four outliers: one minus a scaled read, a clamp at its mean, a blend branch's mask, the terrain's light

The sweep's four worst views after the three rules: ShangriLa V5 (yellow floor tiles), Sandstorm V1 (a black pool on a
white floor), ShangriLa V4 (a white wall) and Suspense V6 (grass about twice its texture where UT3GL draws half).

**One minus a scaled read.** The variation floors and walls (`M_LT_Floors_BSP_Organic05b_TileBreak_Yellow`,
`M_NEC_Base_BSP_Master`, `M_Shader_Complex` and their kin) compute `Color x clamp(1 - k(v + 0.004), 0, 1) +
clamp(k(v + 0.004), 0.5, 5)` of a variation mask v, k = `VariationMultiply` (100 by default). One minus k times a read
was one minus the read, times k: the colour times about 100, saturated. It is now k times one minus the read, less one
less 1/k (`OneMinus`; k the constants and live values at their defaults, `ScaleOf`).

**A clamp at its mean.** The programs cannot clamp a colour's read. The shader reads an sRGB texture decoded: a
texture's content notes its decoded mean beside its stored one (`FSimpleTextureContent::LinearMean`), and a clamp of a
read scaled at least four times the bounds' span is the clamped value at that mean (`ReadShaderMean`) where it is a
diffuse colour's down to zero, a colour's held above zero whose mean holds it at a bound, or any other whose mean lies a
span past a bound (an emissive's shape, a factor and an opacity, which the programs clamp themselves, stay). Inside its
bounds a modulation held above zero is one, as before. The read and its mask must have been seen (`ReadSeen`). Of a
colour's two terms of constants and live values alone, one of constants that carries at least the other's light is
their sum (the floors' clamp near one plus their colour times a quarter: the colour alone before). `T_ASC_Base_BSP_Plaster_S`
(the variation mask) reads 0.077 red as stored and 0.0050 decoded over its full 1024 texels, so at k = 100 the clamps sit
near their thresholds, not past them: at the stored mean the floors drew five times their texture. The smallest level
the engine notes reads 0.0035 decoded: a clamp's mean there runs about a quarter low.

**A blend branch's mask.** The blend programs read no mask in a branch; it was lost (`M_ASC_Walls_SM`'s brick red times
12 drew as 12). A branch's mask whose texture was seen goes into its constants at its stored mean (`MaskAtMean`): 4.65.

**The terrain's light.** A diag build (`diag/simplegl-terrain-light`, not to be merged) logged Suspense's terrain
bindings: the base pass with the simple light-map texture (pass flags 3), lit, scales about 4.2; the light alone drew
white at V6. The meshes' simple-part rule (`SimpleIsDark`) keeps those light maps simple: their simple part is not dark.
Kept directional on a switch and summed as at the flat normal, V6 fell from 67.3 to 38.9, Suspense V2 and V3 and all six
Avalanche views fell, Torlan, Dusk and Islander held. A terrain's light map now keeps its three directional textures in
the simple tier and the terrain program sums them (`u_lit` 2): two texture reads more on terrain.

Census (retail / mods): 103 / 182 descriptions change; the counters stay 0, 0 and 0. The census now names a
parameter's default texture imported from another package as that package knows it, so the variation masks are seen.
Engine against mirror over the final build's 86 views and its plans: 869 agree, none disagrees, 83 not in the census;
on the merged build (main's movie fixes in) 285 agree, none disagrees, 3 not in the census over ShangriLa, Sanctuary
and Suspense.

Sweep (86 views, against main's captures): black 0.251% -> 0.233%, distance 19.190 -> 16.151; without the three moving
views 0.190% -> 0.162% and 18.907 -> 15.759; 30 views closer by more than 0.25. The outliers: ShangriLa V5 101.6 ->
42.8 (no yellow tiles), V4 78.1 -> 42.4 (a grey wall, not white), Sandstorm V1 97.2 -> 72.8 (no black pool; the floor
is an instance, `MI_NEC_Base_BSP_Tiles_Red`, whose `VariationMultiply` 5.7 and `VariationPower` 0.48 the description,
made at the material's defaults, does not see: teal tiles where UT3GL draws them dark red-brown), Suspense V6 67.3 ->
38.9. Also Islander V3 10.2 -> 5.4, V4 34.5 -> 12.0, Sanctuary V6 18.2 -> 9.0, Avalanche V2 24.4 -> 16.4, HeatRay V2
20.9 -> 15.9. Farther by more than 0.1: Sanctuary V1 +0.99 (its movers), Islander V6 +0.19, Necropolis V2 +0.18.
Islander V6's ceiling panel beside the lamp is `M_LT_Floors_BSP_Dark_TileBreak_02` at its constants: main drew it
brighter than UT3GL (92, 94, 99 against 63, 60, 66), now darker (17, 17, 34); the lamp's own light, a per-light pass
the tier leaves out, lights it in UT3GL. Necropolis V2 is `M_NEC_Walls_SM_TURK182` at its clamp's low bound 0.7: the
wall's mean is UT3GL's (29, 25, 15 against 29, 26, 16; main 35, 30, 19), its contrast is not. An earlier rule set took a
modulation inside its bounds at its clamped mean too; it drew Torlan's bridge concrete, Dusk's and Arsenal's floors
darker (Torlan V4 +1.64); as one again they are as main draws them (Torlan V4 6.74 -> 6.73, Dusk V5 20.5 -> 18.6,
Arsenal V1 8.37 -> 8.37).

Decided surfaces: A4 36.50 -> 36.49; S6 12.67 -> 12.67; O1 and O3 move only in the held weapon and the orb; S5's
waterfalls and river sheet as before, its foreground terrain darker and nearer UT3GL (34.6 -> 25.8); Tokyo V5 37.43 ->
37.41. Arsenal's G4 and G6 (damage and death flashes) differ with the hit each run takes (in one run none landed).
Sheet: UT3GL | live | branch for the four outliers, Torlan V4, Dusk V5, Arsenal V1, Necropolis V2 and S5's terrain.

The terrain's two reads, A main's rules against B the branch side by side at once, 2560x1440, two rounds at a Suspense
terrain spot and at Torlan's (the sweep's V6 and V1 spots are views, not places a pawn stands), on a machine six agents
were loading: Suspense 8.3 / 8.5 and 34.9 / 57.7 fps, Torlan 20.2 / 20.0 and 6.5 / 5.8 fps (A / B). The load moves
each pair more than the reads could: no cost shows above it.

## SimpleGL's programs: compiled in parallel, asked for ahead

The owner: SimpleGL hitches when something appears for the first time (a weapon brought out or fired, a new area);
UT3GL is slower but smooth. SimpleGL built each program at its first draw and read its compile and link status at
once; each read waits for the driver, in a page for the browser's GPU process, which compiles the program then.

Measured with a scripted play: headless Chromium on ANGLE's Vulkan (Quadro P620) with `enableParallelCompileAndLink`,
as Chrome on Windows has it; a new profile and no driver shader cache each run; no bots, god mode; spawn, every weapon
brought out and fired in both modes, then six to eight new areas, each entered and walked into. A diagnostic build
(not committed) logs every frame of 50 ms or more, every program's build and every material's description. Per
map: before and with parallel compiling interleaved, then with programs also asked for ahead (the list of keys
below); one run each, beside one other job of the machine. Alone on the machine, before: DM-Deck 18 frames of 50 ms
or more (5447 ms), 10 of 100 ms or more, the longest 2242 ms; WAR-Torlan 14 (5688 ms), 6, 2676 ms (the rest of those
runs was stopped for a publish).

| | DM-Deck | WAR-Torlan | VCTF-Suspense | Tokyo Trainwreck |
|---|---|---|---|---|
| frames >= 50 ms, count / ms | 45 / 8010; 25 / 3492; 4 / 1114 | 25 / 10153; 14 / 3084; 5 / 1094 | 17 / 6573; 9 / 2638; 4 / 1683 | 22 / 7821; 11 / 2455; 17 / 2535 |
| frames >= 100 ms | 14 / 6015; 7 / 2469; 2 / 921 | 10 / 9219; 7 / 2599; 2 / 902 | 10 / 6089; 7 / 2482; 3 / 1616 | 13 / 7256; 5 / 2027; 4 / 1745 |
| the longest frame, ms | 2458; 805; 487 | 4480; 1107; 554 | 2566; 864; 627 | 3114; 878; 843 |
| after the level's start (weapons, areas): >= 50 ms | 36 / 2670; 12 / 714; 1 / 96 | 12 / 928; 0; 2 / 115 | 7 / 569; 1 / 57; 0 | 12 / 1204; 1 / 81; 6 / 405 |
| programs; ms of frames each (mean, max) | 185; 25.0, 72; 2.8, 55; 2.8, 13 | 216; 35.9, 133; 4.5, 133; 2.4, 13 | 194; 24.3, 86; 3.2, 52; 2.8, 19 | 254; 22.3, 74; 2.8, 49; 4.0, 33 |
| a draw without its program, p50 / p90, ms | -; 1009 / 1976; 76 / 579 | -; 2200 / 3223; 373 / 1252 | -; 1321 / 1995; 184 / 990 | -; 1642 / 3724; 161 / 1780 |
| load, command line to the level up, s | 9.3; 9.1; 9.4 | 9.7; 10.3; 10.3 | 8.2; 9.6; 11.1 | 7.4; 7.8; 12.6 |

- Before: every program held its frame up, 22 to 36 ms on average (the longest 133 ms). Most came in the level's
  first frames (DM-Deck's first frame 2.5 s, WAR-Torlan's 4.5 s), and half of those were never drawn again: the base
  pass comes before the fog pass, so the first frame asked for every program without the fog and the next asked for
  them all again with it (57 and 57 of 114 on DM-Deck). Then 2 to 11 programs for each weapon, frames of up to 197 ms.
- The frames of 50 ms or more left after the level's start are texture streaming where looked at (DM-Deck, Tokyo:
  a mip arriving in each such frame's lines); at the start, the level's first frame (the local shader cache saved,
  the first descriptions) and a character family's packages flushed, as before.
- Asked for ahead, the first frame waits for no compile, and a program's frames are a question and its finishing
  (0.8 and 0.4 ms on average). One question a frame, as UT3GL: the level's first view comes in over its first
  hundred frames or so.
- A material's description (`UnSimpleMaterial.cpp`): 0.2 to 0.35 ms on average, 200 to 300 a run in 40 to 85 ms,
  the longest 11 ms (WAR-Torlan's weapon locker, in the level's first frame), in play 3.3 ms at most (a weapon's).
  `TextureMean` reads no mip then: it looks up the mean taken when the texture was made, from one level of at most
  16x16. Not moved: no frame of 50 ms came from descriptions.
- SimpleGL's vertex streams are the native formats of "A program's first draw on Direct3D 11": every
  `vertexAttribPointer` of a DM-Deck play (a script added to the page's glue in the engine's thread) was a float or a
  normalized byte; no integer read as a float, no short, no `vertexAttribIPointer`.

Where the programs asked for ahead come from, measured:

- A list of the programs met (keys: features), all asked for as the first viewport is made: 503 programs from the
  sweep's 16 maps and the four plays. In the page that took 2.1 to 2.6 s before the first level loads (half of it
  waiting for the GPU process, `PaceAheadLinks`); context to the level up went from 1.7-3.5 s to 3.3-4.3 s. A map's
  programs are covered by the other maps' keys at 85 to 100% (Tokyo the lowest).
- Programs by the pixel shader they were drawn with, asked for as that shader is created (as UT3GL's pairs): the
  same 20 runs give 2,045 pairs of 1,050 shaders and 506 programs; a level asks for its own (185 to 254 in the plays)
  while it loads. Without the map's own runs in the list its programs are covered at 88, 92, 95 and 69% (Tokyo's
  materials are its own). This is what is committed (`SimplePrograms.inl`, `GLCache/SimplePrograms.bin`,
  `tools/dev/simpleprograms.py`).

The three side by side (bb0d2943 against f8a9cf39 and against the list of keys): each map's three runs started
together, twice, on a machine loaded far past its 14 cores by every other job (load average 75 to 110), so that every
run had hundreds of frames of 100 ms or more whatever it drew; what the programs did shows in the longest frames and in
what the frames spent on programs. Before / by shader / list of keys, the two rounds:

| | DM-Deck | WAR-Torlan | VCTF-Suspense (round 1) | Tokyo Trainwreck |
|---|---|---|---|---|
| the longest frame, s | 7.7, 8.6 / 1.5, 3.8 / 2.5, 3.2 | 12.8, 13.6 / 2.9, 2.6 / 3.0, 4.9 | 22.4 / 3.9 / 3.9 | 14.6, 11.5 / 7.5, 9.4 / 8.5, 5.8 |
| frames of 1 s or more | 4, 7 / 3, 2 / 2, 2 | 5, 8 / 2, 3 / 2, 3 | 19 / 9 / 15 | 17, 9 / 8, 4 / 8, 4 |
| ms of frames a program, mean | 83, 107 / 9, 16 / 10, 31 | 92, 118 / 6, 10 / 9, 17 | 232 / 59 / 77 | 116, 94 / 10, 8 / 15, 10 |
| a draw without its program, p50, s | - / 0.2, 0.7 / 0.2, 0.6 | - / 2.1, 2.0 / 2.2, 4.4 | - / 4.3 / 3.8 | - / 3.1, 3.7 / 3.5, 1.5 |
| the same, p90, s | - / 3.2, 4.0 / 3.6, 5.4 | - / 4.8, 5.8 / 6.1, 9.9 | - / 7.4 / 8.3 | - / 14.9, 11.2 / 18.6, 11.8 |
| load, command line to the level up, s | 22.8, 36.0 / 32.3, 45.2 / 36.1, 50.4 | 23.1, 39.9 / 30.9, 47.5 / 39.1, 55.6 | 36.9 / 58.3 / 76.8 | 39.0, 23.6 / 55.9, 36.2 / 64.9, 58.0 |
| of it, context to the level's load, s | 1.4, 3.0 / 9.0, 10.8 / 17.5, 27.2 | 1.7, 2.5 / 6.9, 10.5 / 18.6, 24.4 | 2.8 / 14.3 / 41.2 | 2.5, 1.9 / 13.2, 8.0 / 32.0, 32.2 |

(Suspense's second round is left out: the memory reservations `bin/capped` gained that night started its three runs
one after another.) Asked for ahead, a level's programs no longer stall it: the longest frames are a fifth to a half of
before's (Tokyo's a half to four fifths), what the frames spend on a program a tenth to a quarter. By shader and by
the list of keys do as well as each other there; by shader asks for 265 to 297 programs (the startup packages'
shaders' and the level's; 128 to 163 of them drawn in the play) where the list asks for all 503, and its load is
shorter by 4 to 22 s. On a machine this loaded, asking ahead by shader costs the load 8 to 21 s
against before (context to the level's load: the programs of the startup packages' shaders and the level's, and the
browser's GPU process compiling them beside the other pages); alone on the machine the list of keys cost 1.5 to
2.5 s.

The look, the SimpleGL sweep (86 views, 16 maps) of the build with the list of keys against f8a9cf39, parallel
compiling: every description made in both is the same (918 materials), three more were made after (a UDamage's
lightning, an ice shard, a wisp's cone: effects first drawn at another moment), and the census lines are the same plus
that cone's. On the 13 maps booted twice in the build before, 36 of 74 views are identical outside the HUD (the WAR
minimap masked) and 38 between the two boots of one build; two views differ only between before and after, by one and
two pixels (DM-ShangriLa V2, DM-Sanctuary V3). The rest move between boots as they did: movers (DM-Arsenal V4), the held
weapon's light environment, mips, Tokyo's moving lights. UT3GL (four maps, the same builds, booted twice before):
every view differs between two boots of one build, by as much as between before and after.

The sweep of bb0d2943 (the lists by shader) against f8a9cf39: every description made in both the same (918), the
census lines the same but for effects drawn in one boot only; on the 13 maps booted twice, 35 of 74 views identical
outside the HUD, and four differ only between before and after: CTF-Coret V1 (117 pixels at the minimap's lower edge),
CTF-Coret V5 (499, a translucent sheet among the rain under the HUD's top band), DM-Sanctuary V3 (9 pixels of one
column, by 1 to 4 levels) and DM-ShangriLa V2 (1). With the list of keys Coret's two were identical: not shown to be
the boots' own. UT3GL with bb0d2943 on DM-Deck beside f8a9cf39: the same 5,599 known pairs and the same two pairs
compiled at their first draw, by their hashes; 12 and 13 frames of 100 ms or more, load 13.6 and 15.1 s.

With the outliers merged (main 984ce521, the terrain's directional light maps among them), the list was made again
from the merged build's runs: 2,053 pairs, 53 new (25 of them the terrain's directional light maps). WAR-Torlan, its
terrain in view, against the outliers' own build of main's code, side by side: every view identical outside the HUD
(the WAR minimap masked), the 142 descriptions and the census lines the same; 278 programs asked for ahead, 98 of the
99 the play finished among them (the one other a variant of the final copy, asked for at the first copy), a program's
question and finishing 0.66 ms on average, 4.6 ms at most.

Open: the numbers alone on the machine; DM-Deck without parallel compiling (there a program is finished at its first
draw and none is asked for ahead, as before).

## A reveal's offset: the pickups cut half way

SimpleGL drew the pickups cut about half way, at rest as well as after a respawn, where UT3GL draws them whole once
their reveal is over. Every pickup's opacity mask is `T_FX_VehicleSpawnBand3`'s red (white for v under 0.53 of the
texture, black past it; the texture clamps) read at `TexCoord1 + (0, -1) + (0, 1.8) x ResIn`. `UTPickupFactory` sets
`ResIn` to one when the item is taken and, once it respawns, lowers it to zero over 1.5 s (it settles just under
zero, -dt/1.5); at rest the read lies past the texture's top edge, on its white top row, and the item is whole, and as
`ResIn` falls the band's edge sweeps the second set from its top. The rules left the offset out and read the band
where the second set lies, so an item was cut where its second set passes v = 0.53, whatever `ResIn` held. It was
not the opacity read at its mean (that is an opacity times a texture the programs do not draw; the band is the
opacity's own read). The edge glow (`T_FX_VehicleSpawnBand_Exponent`, bright rows from v 0.50 to 0.53, times (5.5,
3.3, 1.1)), the emissive of the armour, helmet, thigh pads, shield belt, jump boots and UDamage base, is read at the
same coordinates; the programs read an emissive on the first set, unmoved, and drew it as bright lines across them.

The census of the offsets added to reads' coordinates (a sum whose other side reaches no coordinate set), retail and
mods. The masks a parameter moves are this reveal (`ResIn`, on the second set; on a third for the ammo shader
`M_Pickups_Ammo_Shader_*`), the vehicles' spawn (`ResInAmount`, for 4 s from `UTVehicle`'s spawn materials: the band
read at `TexCoord0 + 0.5 (n.z + 1) + 0.6 - ResInAmount`, n the world normal) and their wrecks' burnout (`BurnTime`,
the same with the normal bent by a texture's read, on every wreck until it burns out), the power node's spawn base (a
mesh emitter's colour), the glass panes (`MaskOffsetX`, `MaskOffsetY`) and, in the mods, the masked foliage (a panned
texture times a parameter: a wind's sway).

The walk of a read's coordinates keeps the offsets it leaves: the constants of each sum's other side (times the tiling
outside the sum) and one product of live values (parameters, a mesh emitter's colour, each through its register),
through sums and differences; anything else in them (a texture's read, the geometry, the time, a second product, a set
past the second) makes the offset partial, and the first live value met is the read's mover. Where a live value moves
the alpha's read and the offset is not partial, the programs move the read by it (`SF_AlphaShift`: the constants plus
the product as the registers hold it for the draw, added to the mask's or the alpha texture's coordinates): the
pickups' reveal is drawn as UT3GL draws it, and whole at rest. A mask a live value moves and nothing moves by itself
(no time, panner or rotator) whose offset the programs cannot follow is left out, alpha one (`opacity-revealed`: the
vehicles' spawn and burnout, the ammo shader), and an emissive read moved by the same live value, the reveal's edge,
which the programs would read unmoved, is left out as it is at rest (`emissive-edge`). `-simplelog` writes the offset
of a read a live value moves after its coordinates (`+(constants)+(scale)*live <expression>`, `+?` where partial).

Census against main d970b0e2 (retail 6,225 descriptions): 245 change. 146 masks drawn whole (`opacity-revealed`:
70 vehicle spawn materials, 72 burnout materials and their two masters, the two ammo shaders), 10 of them with their
edge glow left out too (the Leviathan's and the turrets' spawn); 14 edge glows left out (armour, helmet, thigh pads,
shield belt, jump boots, UDamage base, the power node's spawn base, in their two packages); 25 alpha reads moved by
their offset beyond those (the ammo, health, keg, berserk, invisibility and invulnerability pickups, and the glass
panes' master); 50 descriptions change in their text only (an offset written, nothing drawn otherwise). Mods (7,131):
287 change, 77 masks drawn whole (the vehicles' copies, the Cx ammo base's reveal, moved through a blend by `ResIn`), 9
edge glows left out, 6 alpha reads moved, 200 in their text only (among them the masked foliage, whose sway moves by
itself and keeps its rules). The counters stay 0, 0 and 0. The engine's descriptions of a DM-Arsenal run against the
mirror: 186 agree, none disagree.

DM-Arsenal, the armour vest taken and its respawn slowed (`slomo 0.2`) and paused at `ResIn` 0.82, 0.69, 0.55, 0.42
and 0.29: UT3GL shows a top sliver with its glowing edge, then more of the vest to whole; before, every shot the same
cut vest with white lines across it; after, the sliver, then more to whole, as UT3GL, without the edge's glow. At
rest the vest, the jump boots, the ammo, the medium health and the vials are whole, as in UT3GL.

The cost: one bit, `SF_AlphaShift`, a `highp vec2` uniform and one add in the mask's or the alpha texture's read;
the uniform is set when its value changes. On DM-Arsenal 16 programs carry it (8 feature sets, each with its light
environment's variant), and the frame report's mobile programs in a frame 136 before, 140 after. The shipped list of
programs takes the new keys of the 160 pixel shaders the run drew with (36 keys, 10 added).

## The web editor's file dialog: double clicks, its first folder, Enter and OK on a folder

The owner's report from the page: no double-click did anything in the file dialog, File > Open opened the wrong
folder, and its folders could only be reached with the parent button and typed names.

- Double clicks: the port turns a press into a double click from the click count of the browser's event (the
  second press of a pair is `wxEVT_LEFT_DCLICK`, as Windows and GTK give it: down, up, double click, up), but
  Emscripten's mouse event has no click count, so the port counted every press as a first one (`HAS_MOUSE_DETAIL`
  off). Its `click` and `dblclick` callbacks were never registered, and would not do: the browser's `dblclick` comes
  after the second press and release, and the toolkit's controls would see a press too many (the generic tree
  toggles a node on each press of its button, the list starts a drag or a rename). A press within 500 ms and 4
  pixels of the one before, with the same button, is now the second of a double click (`wasm-port.patch`,
  `src/wasm/mouse.cpp`): Windows' rule, and the engine's views' (`FSDL2Viewport::IsDoubleClick`). The views took
  their double clicks from SDL's events before and still do: an actor double-clicked in a view opens its
  properties, an asset in the Generic Browser's view its editor.
- The first folder: on a fresh page the editor sets its map folder to `UTGame/CookedPC/CustomMaps` (the folder the
  page keeps), empty for a new player, and File > Open started there. It starts in `UTGame/CookedPC/Maps` now, and
  in the folder of the map once one is opened or saved (as on the desktop); Save As starts in `CustomMaps`, where
  the page keeps what is saved (`WebPlay.cpp`, `appWebEditorSaveFolder`).
- Enter on a folder's name entered it and then said "Please choose an existing file.": wxUniversal's text control
  sent `wxEVT_TEXT_ENTER` and passed the key on to the window's default button too, OK, which looked for the typed
  name inside the folder just entered. An Enter a `wxTE_PROCESS_ENTER` handler takes stops there, as on wxMSW and
  wxGTK. OK on a folder said the same (the generic dialog's OK accepts files only): it enters the folder (`..` its
  parent), as the native dialogs do, and a folder entered from the name box leaves the box empty.
- Checked in a headless page (1600x900): a fresh File > Open lists `../UTGame/CookedPC/Maps`; a double-click on
  `Cinematics` enters it, two on `..` go up to `CookedPC`; `UT3G` typed with Enter enters it with no error box and an
  empty name box; `Maps` selected and OK enters it; a double-click on DM-KBarge opens it (`MAP LOAD
  FILE="../UTGame/CookedPC/UT3G/Maps/DM-KBarge.ut3"`); File > Open then starts in `UT3G/Maps`, Save As in
  `CustomMaps`; a package double-clicked in the Generic Browser's tree expands (before: selected only); a bool double-
  clicked in a property window turns over once per double click.
- The toolkit is built by a tree's first configure, and a tree kept the toolkit it had: a patch change reached fresh
  trees only, the page build's existing tree would have linked the old toolkit. The tree records what its toolkit
  was built from and builds it again when that changes (`cmake/UT3Wx.cmake`; an older tree builds it once more).
- The front end's `ut3-wasm-editor.spec.js`, on the editor wasm `c60b95a25767b457` (this tree, its toolkit built
  again by that rule): `editor-map-link` (`?editor=1&map=DM-Deck` opens the editor on the map) and
  `editor-open-dclick` (Save As starts in `CustomMaps`; in File > Open `..` double-clicked goes up, the folder's
  name with Enter comes back with no error box, the map double-clicked opens), with `editor-button` and
  `editor-play`, twice over, 8 passed.

## Death animations: a joint's drives solved with its other rows

The owner's report: a character killed by a head shot, or mowed down by the Stinger, plays its death animation but
turns in place about its middle.

- What the script asks (`UTPawn.PlayDying`): for a damage type with a `DeathAnim` (the head shot and the Stinger, one
  death in two, on the ground) the bodies move freely, joint motors (twist and swing drives, 50 and 1) pull them to the
  animated pose, and a bone spring holds the hips to the animated bone: a D6 joint to the world with linear and slerp
  drives (10,000 and 500), its world side moved every frame. All are let go when the animation ends.
- The fault: a slerp drive's rows ran before the solver, from the inertia of the two bodies alone
  (`NpD6Joint::StepSlerp`). The hips have a hundredth of the ragdoll's inertia, so what hung on them took the turn back
  in the same step, while the linear drives, rows of the solver, held their place: the body turned about its hips. Twist,
  swing and linear drives were rows of the solver, but PhysX 3.4's exact spring with the strength of the library's
  passes, their last pass the layer's own. And drives switched off stayed on in PhysX's joint: the ragdoll kept its pose
  after the animation.
- The laws were read from the 2.7.3 SDK for Linux (physcall `driverow`: one step and one iteration fitted row by row,
  to 1e-5): `analysis/physx-layer.md`, "Joint drives". The drives are soft rows of PhysX 3.4's solver now
  (`PxD6JointDriveFlag::eNX27_SOFT`), with 2.7's errors, axes and arms.
- Single calls (Linux 2.7.3, all cases before and after): no case that was equal differs; of the 36 `driverow` cases 33
  differed before, one now. The game's ragdoll held as by a death animation (`ragdoll.held.*`), the hips off
  where they are asked to be after 120 steps: pushed 79 degrees before, 9.3 now, 9.2 on 2.7.3; asked to topple 4.8, 3.0,
  3.2 (at worst apart from 2.7.3 11.4 before, 0.24 now); asked to turn 56, 16.2, 16.8; let go (`held.release`) it falls and
  comes apart from 2.7.3 on the ground, as the other ragdolls do. `driverow.motor.hinge` is left:
  a hinge 40 degrees off its locked axes with one iteration, which parts without a drive too (its limit's row).
- In the game (`phystest/deathanim.txt`, `held.py`), the hips once settled: before up to 150 degrees off in a head shot
  and 175 under the Stinger, now 13 and 26, on 2.7.3 12 and 26; a head shot from the same start stays 0.03 units from
  2.7.3 at the hips over 54 frames. The reference here is this program linked with the 2.7.3 SDK for Linux, single-
  threaded, its locks left out. It prints the hoverboard's course 24.4 units from the layer before, as the Windows
  reference had it; now 9.2 (the rider's joints are driven).
- RuneStorm's skeleton, a third of the others' weight at the hips, wavers on 2.7.3 too: 49 and 58 degrees off, 44 and
  58 now, 72 and 179 before.
- In the page (the shipping build, the null renderer), whose player drew that skeleton: 44 and 58, as natively. The
  page's single calls (`driverow`, `drive`, `ragdoll`, under node) are the native build's.
- Unchanged to the last digit: a ragdoll of a feign death (232 frames) and of ordinary deaths (163 frames), the
  Darkwalker, Paladin, Scavenger and Manta courses, `carbonfire`, `stranded` and `debris`. The hoverboard the Goliath tows
  is 3.0 units from 2.7.3, 8.7 before.
- Sixteen ragdolls falling: the joints' part of a step 0.3 ms before, 0.02 now, the solver's as before (0.6).
- No package of the game (1,212 read) sets a velocity drive or a slerp drive on a joint: those laws are for mods.

## The end of a run on EGL

- With SDL on EGL (Wayland, the offscreen driver) a run ended in a SIGSEGV after the log had closed. Under gdb the stack is
  ours: `exit()` runs `~TGlobalResource<FMaterialTileVertexBuffer>`, whose buffer calls `glDeleteBuffers` through a pointer
  into a library that is no longer mapped. `USDL2Client::FinishDestroy` had ended SDL's video, which closes its windows
  and unloads libEGL and the dispatch library with them; the renderer still counted itself as there (`GOpenGLRHI`).
- On GLX the library stays loaded and the call does nothing, so an X11 run always ended with 0.
- The client now stops the rendering thread and tells the renderer (`GRHIWindowSystemClosing`) before it ends SDL's
  video: every resource already leaves OpenGL alone once `GOpenGLRHI` is gone. The renderer itself is not deleted, as in
  Epic's engine, where nothing calls `RHIExit`.

## A portrait's programs and a browser that ends a slow question

- Safari ended the page's context 15.0 s after a question of ours that waited: the log's last lines were `linked ahead, was
  waited for at its first draw (15005 ms; drawn 0.0 ms late)`, then link failures without a text. No time late means a
  picture drawn once: a character's portrait, whose draws finish their programs at once (`GRHIDrawingOnce`).
- `glGetProgramiv(GL_LINK_STATUS)` waits for the program, and a portrait's stands behind all that the level linked ahead a
  few seconds before. The load's own round trips (`PaceAheadLinks`) had come back at once, so the browser had taken the
  commands and was compiling them on threads of its own.
- Such a picture now asks for `GL_COMPLETION_STATUS_KHR` until the program is complete (`WaitForLink`), which is answered at
  once, and only then for the link's result. It waits as long as before, in short questions. Where the driver has no
  such question nothing changes.
- Reproduced with a page whose WebGL calls went through a model of that rule (20 s of links left when a portrait first asks,
  a question unanswered for 15 s ends the context), DM-Deck with two bots: the same lines, down to the shader pair. With
  the short questions the portrait waits the 20 s (17,105 questions) and the context stays.
