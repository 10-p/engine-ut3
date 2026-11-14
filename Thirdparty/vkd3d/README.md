# vkd3d-shader

The shader library of Wine's vkd3d (LGPL 2.1 or later: `COPYING`, `LICENSE`), taken for its HLSL compiler, which
writes Direct3D 9 bytecode: the engine compiles a material's shaders with it where there is no D3DX (Linux, the
web). `VERSION` names the commit. `tools/dev/vendor-vkd3d.sh` copies the sources and makes the files in
`generated/` (parser, scanner, two interface headers), then applies the patches in `ut3/patches`; `ut3/` holds
what is ours: the configuration header, a stub for the one function of the SPIR-V back end the library calls (the
back end itself is left out), and the patches:

- `0001-discard-on-a-constant`: `clip()` of a constant that is never negative writes no instruction, and of a
  negative one a `mov` to a temporary and the `texkill` (the compiler stopped on an internal error: `texkill`
  takes a temporary register).
- `0002-temporary-register-limit`: the number of temporary registers a shader model 3 shader may use is a
  definition, 32 as in Direct3D unless the build says otherwise; `ut3/config.h` says 256, because what is
  compiled here is read by the OpenGL renderer's translator and vkd3d needs more than 32 for large materials.

The engine links the library statically. To use another build of it, as the licence allows, replace the sources
here and rebuild.
