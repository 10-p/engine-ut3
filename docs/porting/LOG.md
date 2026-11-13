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

## Findings carried over from the analysis (see `../../../docs/decision-report.md`)

- The UT3 branch encodes bytecode sizes in one byte where this tree uses two (`VariableSizeType`, `Core/Inc/UnStack.h`).
- The UT3 branch groups bool and byte properties by the older, transient-aware rule and keeps the older 20-byte
  `TMap` layout; both are in the March 2007 tree.
- Retail 2.1 needs 104 native functions this tree does not have, 9 native UTGame classes, `Engine.ScriptedTexture`
  and the native `UWeb` package.
