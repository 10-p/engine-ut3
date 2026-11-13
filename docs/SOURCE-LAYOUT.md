# Source layout

## What came from Epic

`tools/dev/import-epic-sources.py` made the first commit from the drop
`../epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3` (engine build 3717, changelist 208373):

| Here | From the drop | |
|---|---|---|
| `Source/` | `Development/Src` | every package folder, UnrealScript included (the native headers are generated from it) |
| `Engine/Config`, `Engine/Shaders`, `Engine/Localization` | `engine/` | |
| `Thirdparty/AgPerfMon`, `Thirdparty/ConvexDecomposition` | `Development/External` | |

Only text files were imported, with CRLF turned into LF; shader sources (`Engine/Shaders/*.usf`) are byte for byte,
because the engine keys compiled shaders on a CRC of their text. Left in the drop: icons, bitmaps and cursors of the
launcher and editor, three prebuilt `.lib` files, editor dialog projects. A change is ours when the repository
differs from that drop.

Every package folder of Epic's is kept; `CMakeLists.txt` decides which are built. Not built: `UnrealEd`,
`UTEditor`, `ExampleEditor` (they need wxWidgets), `D3D10Drv`, `OnlineSubsystemLive`, `SDLDrv` (SDL 1.2, kept as
reference), `Windows` (console tools).

## What is not Epic's

| File | What it is |
|---|---|
| `Source/Core/Inc/UT3DefaultPack.h` | the 4-byte default packing, force-included |
| `Source/IpDrv/Inc/DebugServerDefs.h` | wire constants of the Unreal Console debug channel; Epic's file is not in the drop, the values are ours |
| `Source/Editor/Src/EditorHeadless.cpp` | what the Editor package takes from UnrealEd, without UnrealEd |
| `Source/WinDrv/Src/WinSplash.cpp` | the splash window, the same code as in `UnrealEd/Src/Utils.cpp` |
| `Source/NullAudio/` | audio device without output (`NullAudio.NullAudioDevice`) and the choice of audio device with its fallback (`appCreateAudioDevice`) |
| `Source/*/CMakeLists.txt`, `CMakeLists.txt`, `cmake/`, `tools/` | the build and its tools |

## Third-party

`tools/dev/vendor-thirdparty.py` copied the sources in `Thirdparty/` from Epic's 2007 drop (zlib, libPNG, lzopro,
libogg, OpenAL headers, nvTriStrip) and 2011 drop (libvorbis: the 2007 drop holds only Epic's SSE variant).
nvTriStrip carries small edits for loop variables used outside their loop.

Binary-only, for the Windows reference build: `Thirdparty/DirectX9` (D3DX headers of October 2006 with the SDK
version set to the August 2007 runtime's) and `Thirdparty/PhysX2` (PhysX 2.7.2 headers and libraries). Their
READMEs say where each file came from and which DLLs the run tree takes from where.
