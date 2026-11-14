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

## What is not known yet

- Whether the bytecode draws the same picture as D3DX's: the instructions vkd3d writes have to be among those
  the translator to GLSL handles, and its register allocation and constant table have to carry the parameters
  the engine binds by name.
- Compile times, in a browser above all.

## The route

The library goes into `Thirdparty/` with its generated parser files, built for Linux and WebAssembly; a compile
function for the Direct3D shader platform beside D3DX's feeds it the engine's includes and defines and reads the
constant table into the parameter map. The check is a mod map whose materials have no cache, drawn on Linux and
compared with the frames of the Windows build, which compiles them with D3DX.
