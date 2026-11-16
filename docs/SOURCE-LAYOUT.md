# Source layout

## What came from Epic

`tools/dev/import-epic-sources.py` made the first commit from the drop
`../epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3` (engine build 3717, changelist 208373):

| Here | From the drop | |
|---|---|---|
| `Source/` | `Development/Src` | every package folder, UnrealScript included (the native headers are generated from it) |
| `Engine/Config`, `Engine/Shaders`, `Engine/Localization` | `engine/` | |
| `Thirdparty/AgPerfMon`, `Thirdparty/ConvexDecomposition` | `Development/External` | |

Only text files were imported, with CRLF turned into LF. Left in the drop: icons, bitmaps and cursors of the
launcher and editor, three prebuilt `.lib` files, editor dialog projects. A change is ours when the repository
differs from that drop.

Epic's package folders are kept, except those of the sample game (`ExampleGame`, `ExampleEditor`): this is the
engine of one game. `CMakeLists.txt` decides which are built. Not built without the editor presets: `UnrealEd`,
`UTEditor` (they need wxWidgets); never built: `D3D10Drv`, `OnlineSubsystemLive`, `SDLDrv` (SDL 1.2, kept as
reference), `Windows` (console tools). Built for Windows only: `WinDrv`, `D3D9Drv` (the legacy client and renderer, kept for comparison). `SDL2Drv` and
`UT3GLDrv` are built everywhere a desktop is.

## What was replaced by retail's

The tree was then brought from the main line of January 2008 to what the retail game (patch 2.1) was built from:

| Here | Now | |
|---|---|---|
| `Source/*/Classes/*.uc` | Epic's published `UT3ScriptSource_1.5`, with the `cpptext` blocks that release stripped put back from the drops (`tools/dev/merge-ut3-script.py`, run once; the blocks are edited in the tree since) | adds the packages `UT3Gold`, `UT3GoldGame`, `UWeb`, `WebAdmin` |
| `Source/*/Inc/*Classes.h` | generated from that script (`UT3.com make -headersonly`); a `cpptext` edit is made in the `.uc` and the header alike | |
| `Engine/Shaders/*.usf` | the retail game's files, byte for byte (CRLF): compiled shaders are keyed on a CRC of the source text | files retail does not ship are gone, except the two of the main line's mesh shadow attenuation (kept with their code, not cached) |
| `Engine/Config/Base*.ini` | the retail game's | |

The C++ follows: main-line features the retail script has no members for were removed, and what only retail has
was added (see `porting/LOG.md`).

## What is not Epic's

| File | What it is |
|---|---|
| `Source/Core/Inc/UT3DefaultPack.h` | the 4-byte default packing, force-included |
| `Source/IpDrv/Inc/DebugServerDefs.h` | wire constants of the Unreal Console debug channel; Epic's file is not in the drop, the values are ours |
| `Source/Editor/Src/EditorHeadless.cpp` | what the Editor package takes from UnrealEd, without UnrealEd |
| `Source/WinDrv/Src/WinSplash.cpp` | the splash window, the same code as in `UnrealEd/Src/Utils.cpp` |
| `Source/SDL2Drv/Src/SDL2Splash.cpp` | the splash window where the client is SDL's and there is no toolkit: a borderless window with the retail bitmap (`UTGame/Splash/PC/Splash.bmp`) |
| `Source/SDL2Drv/Src/SDL2Paste.js` | the page's paste events for the client (linked with `--js-library`): the pasted text goes to the engine's thread and is typed there |
| `Source/SDL2Drv/Src/SDL2Icon.h` | the game's icon as pixels for the SDL window, made from `Source/Launch/Resources/Envy.ico` by `tools/dev/ico2c.py` |
| `Source/Launch/Resources/Envy.ico`, `EnvyEditor.ico` | Epic's icons (from the May 2009 drop). The Windows exes get them through a resource file that `tools/dev/mkres.py` writes at build time: the toolchain has no resource compiler |
| `Source/UT3GLDrv/` | the OpenGL renderer: this engine's RHI method list on OpenGL 3.3 core, file for file after `D3D9Drv`, with OpenGL specifics after Epic's later `OpenGLDrv` (2013 drop). `D3D9ToGLSL` translates the game's Direct3D 9 shader bytecode to GLSL and uses nothing of the engine |
| `Source/SimpleGLDrv/` | the simple OpenGL renderer (`-SIMPLEGLRENDERER`): a driver of its own built on `UT3GLDrv`'s device, drawing the base pass of meshes with Epic's hand-built mobile shaders (`Engine/Shaders/Mobile`) for weak graphics hardware; see `porting/analysis/gles-fallback.md` |
| `Source/SDL2Drv/` | window, keyboard and mouse on SDL 2 (`SDL2Drv.SDL2Client`), after Epic's `SDLDrv` and the behaviour of `WinDrv`; without a display it uses SDL's dummy video driver. The client of every desktop build, Windows included (`Thirdparty/SDL2` there) |
| `Source/Core/Inc/UnTChar16.h`, `Source/Core/Src/UnTChar16.cpp` | string functions and printf/scanf for the 16-bit `TCHAR` on systems whose `wchar_t` is 32-bit |
| `Source/Editor/Inc/WaveFormat.h` | the wave format structures Windows headers supply |
| `Source/NullAudio/` | audio device without output (`NullAudio.NullAudioDevice`) and the choice of audio device with its fallback (`appCreateAudioDevice`) |
| `Source/Core/Inc/MapPairs.h` | storage of `TMap` as retail's script lays it out: pairs in an array plus a hash (20 bytes) |
| `Source/Core/Src/UT3CoreNatives.cpp`, `Source/Engine/Src/UT3EngineNatives.cpp`, `Source/UTGame/Src/UT3GameNatives.cpp` | native functions and classes only retail's script declares; written from their declarations and use (`ScriptedTexture` is Epic's, from the 2009 main line) |
| `Source/Engine/Inc/EngineNonScriptTypes.h` | C++-only types the main line had in script |
| `Source/UWeb/Src`, `Source/UWeb/Inc/UWeb.h` | native side of the `UWeb` package (script sockets, web server classes), after the 2011 main line's on this tree's socket layer |
| `Source/*/CMakeLists.txt`, `CMakeLists.txt`, `cmake/`, `tools/` | the build and its tools |

## Third-party

`tools/dev/vendor-thirdparty.py` copied the sources in `Thirdparty/` from Epic's 2007 drop (zlib, libPNG, lzopro,
libogg, OpenAL headers, nvTriStrip) and 2011 drop (libvorbis: the 2007 drop holds only Epic's SSE variant).
nvTriStrip carries small edits for loop variables used outside their loop.

Binary-only, for the Windows reference build: `Thirdparty/DirectX9` (D3DX headers of October 2006 with the SDK
version set to the August 2007 runtime's) and `Thirdparty/PhysX2` (PhysX 2.7.2 headers and libraries). Their
READMEs say where each file came from and which DLLs the run tree takes from where.
