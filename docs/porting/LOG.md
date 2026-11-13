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

## Findings carried over from the analysis (see `../../../docs/decision-report.md`)

- The UT3 branch encodes bytecode sizes in one byte where this tree uses two (`VariableSizeType`, `Core/Inc/UnStack.h`).
- The UT3 branch groups bool and byte properties by the older, transient-aware rule and keeps the older 20-byte
  `TMap` layout; both are in the March 2007 tree.
- Retail 2.1 needs 104 native functions this tree does not have, 9 native UTGame classes, `Engine.ScriptedTexture`
  and the native `UWeb` package.
