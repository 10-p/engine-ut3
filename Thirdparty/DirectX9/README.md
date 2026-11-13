# D3DX 9 (Windows reference build only)

Used by `D3D9Drv` when `UT3_WITH_D3D9=ON`. Binary-only Microsoft component; not part of the portable build.

- `Include/` — D3DX headers of the October 2006 DirectX SDK, taken from Epic's March 2007 source drop
  (`Development/External/DirectX9/Include`). The engine requires the August 2007 runtime (`d3dx9_35.dll`), whose
  headers are in none of the drops, so `D3DX_SDK_VERSION` in `d3dx9core.h` is set to 35 by hand. The functions the
  engine calls have the same signatures in both releases. `D3DXSHADER_USE_LEGACY_D3DX9_31_DLL`, which the
  October 2006 headers lack, is defined in `Source/D3D9Drv/Src/D3D9ShaderCompiler.cpp`.
- `d3dx9_35.def` — export list of `d3dx9_35.dll`; the build turns it into an import library with `llvm-lib`.
- The DLL itself comes from the retail game's DirectX redistributable (`AUG2007_d3dx9_35_x86.cab`);
  `tools/dev/mkrun.sh` extracts it into the run tree.
