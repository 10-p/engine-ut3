# Compiling shaders without Direct3D: vkd3d-shader

A material that has no compiled shader in any cache (three mods of the test set; any material edited in the
editor) needs its HLSL compiled to Direct3D 9 bytecode, which the OpenGL renderer then translates. Only D3DX did
that, on Windows. vkd3d-shader (the shader library of Wine's vkd3d, C, LGPL 2.1 or later) has an HLSL compiler
that writes that bytecode with its constant table.

## What was tried

The source is `../external/vkd3d` (a clone of gitlab.winehq.org/wine/vkd3d). Its compiler program was built by
hand: the parser and scanner with bison and flex, two interface headers with Wine's `widl`, every C file of
`libs/vkd3d-shader` but `spirv.c` (its SPIR-V back end, which the bytecode target does not need; one stub function
stands in), `libs/vkd3d-common` but `blob.c`, and `programs/vkd3d-compiler/main.c`.

`tools/dev/hlsl-eval/try-global.py` compiles every global shader (file, entry point and frequency read from the
`IMPLEMENT_SHADER_TYPE` lines); `try-material.py` writes a small textured material into `MaterialTemplate.usf`
and compiles every mesh shader's entry points over a list of vertex factories. Both pass the target `d3dbc`,
the profiles `vs_3_0` and `ps_3_0`, and `--allow-half-globals`.

| Set | Compiled | Not compiled |
|---|---|---|
| Global shaders | 34 of 44 | 10: a define the engine passes for that shader type was not passed by the test (`NUM_SAMPLES`, `NUM_SAMPLE_CHUNKS`, `NUM_COMPLEXITY_COLORS`) |
| Material shaders over 9 vertex factories | 251 of 270 | 10: pairs the engine does not compile either (position-only depth on a factory without that input; a function a factory does not have); 9: the compiler stops on an internal error in `DistortAccumulatePixelShader` when the material's distortion is a constant (a `clip()` of a constant) |

Two things the sources need on the way in, without touching the `.usf` files:
- `[isolate]` before a block (`GpuSkinVertexFactory.usf`, `DOFAndBloomGatherPixelShader.usf`): vkd3d takes an
  attribute before a loop only. Removed from the text handed to the compiler.
- `COMPILER_SUPPORTS_ATTRIBUTES` is 0, as for the old Direct3D compiler: `[branch]` and its kin are not parsed
  before an `if`.

## In the engine

`Thirdparty/vkd3d` holds the library (`tools/dev/vendor-vkd3d.sh` takes it from a source tree, makes the parser
files, and applies our patches in `Thirdparty/vkd3d/ut3/patches`). `UT3_WITH_VKD3D` builds it and
`Source/Engine/Src/HlslCompilerVkd3d.cpp`, the compile function for the Direct3D shader platform beside D3DX's:
on in the Linux and WebAssembly presets, where `ShaderCompilerAvailable` now answers yes for shader model 3. A
material without cached shaders is compiled as it loads, as on Windows, and the result goes into the local
shader cache (`LocalShaderCache-PC-D3D-SM3.upk`), which is saved in the tick after the compile.

The function hands over the file's text and answers `#include` from the compile's environment (`Material.usf`,
`VertexFactory.usf`) or `Engine/Shaders`, passes the environment's definitions, and reads the bytecode's constant
table into the parameter map as the D3DX path reads D3DX's table object. Three settings:
- half-precision globals allowed (Epic's shaders declare them);
- arithmetic folded as D3DX folds it (`x * 0` is 0): vkd3d's default keeps IEEE behaviour and the terms a
  material multiplies by zero then stay in the code;
- more than Direct3D's 32 temporary registers allowed (`VKD3D_SM3_TEMP_REGISTER_LIMIT` in
  `Thirdparty/vkd3d/ut3/config.h`, our patch 0002; the translator to GLSL takes 256). vkd3d's code is about three
  times as long as D3DX's (no `mad`, `nrm` or `pow`; matrix products as `mul`/`add`) and holds more values at
  once: D3DX's largest base pass pixel shader of the test map has 148 instructions in 11 registers, vkd3d's 449
  and, for two character materials, up to r36. The OpenGL driver compiles the GLSL made from it again, so the
  length does not reach the GPU.

**What vkd3d compiles is for the OpenGL renderer only.** A Direct3D 9 device refuses a shader with more than 32
temporaries, and it refused one of vkd3d's vertex shaders that had fewer (wined3d, `CreateVertexShader`:
`D3DERR_INVALIDCALL`; the reason was not looked for). A game folder shared by a Linux and a Windows build shares
the local shader cache, so a build with Direct3D (`UT3_WITH_D3D9`) drops, as it loads a local cache, every shader
whose constant table names vkd3d as its compiler, and compiles those materials again with D3DX; what D3DX writes
both renderers take. Checked: the Direct3D build stopped on the cache the Linux build had written for the mod
maps; with the rule it drops 5,135 of its 5,262 shaders, compiles DM-CBP3-Radiant's materials itself and runs.

Our patch 0001: `clip()` of a constant. One that is not negative writes nothing (a masked material whose mask
is a constant); a negative one (a material made to be invisible) is moved to a temporary and tested, any
temporary, since every pixel goes. vkd3d stopped on an internal error there, the one of the trial above.

A shader that fails is written whole (includes and definitions resolved) to
`<game>/Logs/FailedShader-<n>-<file>-<function>-<profile>.hlsl`; `tools/dev/hlsl-eval/build-compiler.sh` builds
vkd3d's command line compiler from the vendored library to try such a text outside the game.

## Checked

DM-CBP3-Radiant (a user-cooked map, none of its materials in any cache), pinned view, highest quality, on the
OpenGL renderer: once with the local shader cache the Windows build wrote with D3DX, once with that cache removed
and everything compiled by vkd3d (21 materials, 650 shaders, about 12 s on the test machine). The two frames are
equal: no pixel differs by more than 1 of 255. The same view on a build without a compiler has no materials.

That comparison found a fault of the translator, not of the compiler: `texkill`'s operand is a destination (a
write mask names the components tested) and was read as a source. D3DX always writes all four components and
fills them alike, so it never showed; vkd3d writes `texkill r0.x`.

Every other mod map of the test set, loaded without a renderer on the Linux build with an empty local shader
cache (23 maps: the twelve other CBP3 maps and the eleven Jailbreak maps): 459 materials compiled, none failed.
A terrain layer without a material (DM-CBP3-Rothem) is refused, as D3DX refuses it (a constant division by zero
is an error for shader model 3 in both). A map of 58 materials takes about a minute.

In the browser (the shipping build, headless Chromium, the test page of `tools/web/page-assemble.sh` with
`UT3_STAGE_MAPS`): DM-CBP3-Radiant's first load compiles its materials and takes 21.5 s; the page keeps the
local shader cache with the player's files (`userFiles` of the front end's target), and the second load takes
1.2 s and compiles nothing. The picture is the Linux build's.

## On several threads

A material is some thirty shaders, each a compile of its own, and the engine asks for them one after the other.
`FMaterial::Compile` now runs its shader map's compile twice: a first pass with `GShaderCompileGathering` set,
in which `CompileShader` only notes what it is asked for (`Vkd3dGatherShader` copies the source, the
definitions and the texts given for includes into arrays of its own) and returns FALSE, which the loops then do
not take for a failure; `CompileGatheredShaders` compiles what was noted on every processor but one (three
threads beside the game's in a page, whose threads come from a pool of a fixed size), with the files of the
shader folder read once beforehand, since the engine's cache of them is not for threads; the second pass is the
compile as it always was, and each call finds its code made. A compile that fails on a thread is left to the call
itself, which compiles it again and says what is wrong. `-NOSHADERTHREADS` gives the one pass.

DM-CBP3-Radiant with an empty local shader cache, on the Linux build (eight cores): 12.3 s to load before, 2.9 s
now; the cache written holds the same 650 shaders, each with the same bytecode.

## The cache that ships, and what players compile

What no cache has is compiled as the game loads it, and that is meant to be rare: retail's maps compile nothing
(the reference cache has them all), a player's mod or map compiles its own materials once and keeps them in the
local cache. Two things keep it rare for the mods that are known:
- Every material compiled at load is named in one log line per tick, `Shaders: materials compiled at load:
  <object path>; ...` (up to 16 a line, `ReportMaterialsCompiledAtLoad`); the page's host reports those lines
  home (the front end's ut3 target, telemetry `gpu` / `shader-materials`), as it does the OpenGL renderer's shader
  pairs, so what players meet can be added.
- A third cache, `ShippedShaderCache-PC-D3D-SM3.upk` beside the reference cache, holds the shaders of the known
  mods' materials. It is read as the reference cache is and never saved, and only once the content scan has found
  a package of a player's (one under a `Published` folder, an installed mod, or under `CustomMaps`, a map a page's
  player uploaded or saved): a game without one never reads it, and a page never fetches it
  (`LoadShippedShaderCache`, called at the end of the content scan, which runs before the first map and again
  after a mod is imported in the front end). `tools/dev/shader-pass.sh` makes it: every map and mod of the corpus
  played as a game with bots on the Windows build under wine (`tools/dev/mod-play.sh` with `MODPLAY_AS=game`),
  whose D3DX compiles what no cache has; D3DX's code is the one both renderers take, and a third the length of
  vkd3d's. `tools/web/page-assemble.sh` stages it from `<work>/web-shaders`.

The pass over the corpus (64 maps and the three game-mode and mutator runs, 90 s each with eight bots): 1,439
materials compiled, a 25.6 MB cache, and a second pass over the same runs compiled none. On the Linux build with
that cache and an empty local one, DM-CBP3-Radiant (19 materials compiled before) and JB-OfMiceandMen compile
nothing at their load.

## Open

- The compile still holds the first load of a map with materials of its own that is not in the shipped cache, on
  every processor (above): a quarter of what it was on a machine of eight cores.
- vkd3d's code size: a `mad`/`nrm`/`pow` pass would shorten what the GLSL compiler has to read.
- The Windows builds compile with D3DX only (the build without Direct3D has no compiler).
