# FaceFX SDK 1.74 (source)

The facial animation runtime the engine's FaceFX code (`Engine/Src/UnFaceFX*.cpp`, `Engine/FaceFX`, the FaceFX parts
of `UnSkeletalComponent.cpp`) is written for: it reads the FaceFX actors and animation sets in packages
(`FaceFXAsset`, `FaceFXAnimSet`), evaluates their face graphs and gives bone transforms, morph target weights and
material parameters. `FxSDK/Inc` and `FxSDK/Src` are the SDK as it sits in `Development/External/FaceFX/FxSDK` of
the May 2011 Unreal Engine 3 drop (the July 2013 drop has the same files).

**Origin and licence.** OC3 Entertainment's proprietary SDK, shipped to Unreal Engine 3 licensees; the files carry
"Copyright (c) 2002-2010 OC3 Entertainment, Inc.". Not open source. It is here on the project owner's instruction,
for this local repository; whether it may go into anything published is for the owner to settle before that
happens. `UT3_WITH_FACEFX=OFF` builds without it (faces then keep their reference pose).

**Version.** Retail UT3 and Epic's January 2008 build use 1.71, of which no source exists here. 1.74 reads the 1.71
data retail ships and plays it as retail's exe does (`tools/dev/facefx-test.sh`, `docs/porting/LOG.md`, "FaceFX").
FaceFX Studio, the editor's FaceFX window, is not here (`WITH_FACEFX_STUDIO=0`).

**Build.** `UT3_WITH_FACEFX` (on by default, every preset) builds the static library `facefx` from `FxSDK/Src`
(`Thirdparty/CMakeLists.txt`) and defines `WITH_FACEFX=1` for the engine; `Engine` links it, and the glue leaves
out Epic's `#pragma comment(lib)` lines for the prebuilt libraries (`UT3_FACEFX_FROM_SOURCE`).

**Changed against the origin:** nothing but the line ends (CRLF to LF).
