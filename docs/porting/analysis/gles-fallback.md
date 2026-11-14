# The engine's OpenGL ES 2 fallback path, and matching UT3's shaders to its hand-built ones

## What the fallback path is

The 2013 engine has a second renderer for phones, `ES2Drv` (12,700 lines), beside the full one. It does not run
material shaders. It has **49 hand-built shader files** (`Engine/Shaders/Mobile/*.msf`, plus Scaleform's): one
default pair, `DefaultVertexShader.msf` / `DefaultPixelShader.msf` (1,378 and 1,366 lines), that about 170
`#define`s switch between a fixed set of features, and small pairs for particles, beams, lens flares, canvas
drawing, depth, shadow projection, blur, bloom and depth of field, light shafts, gamma and colour grading.
A material reaches it through "mobile" properties the content carries (a base texture, a normal, an emissive and
a mask texture, where specular and alpha come from, a texture transform, rim light, environment map): the engine
packs them into a program key, and `ES2ShaderSourceFromKeys` (Engine, `Mobile.cpp`) writes the `#define` block
for a key and puts it before the shader's text.

UT3's content has no mobile properties, and its engine has neither the key nor the generator. The path as Epic
wrote it therefore needs two things UT3 lacks: the properties, and a renderer that draws with them.

## What is in the repository now

- **A tier that draws with them**, `-simpleshaders` (below).

- **The hand-built shaders**: `Engine/Shaders/Mobile/` (the 49 files that are not Scaleform's, as they are in the
  2013 drop).
- **The heuristic** that gives a UT3 material the mobile properties: `tools/dev/mobilematch.py materials`.
  Epic's own fallback (the cooker, for a material without a base texture) takes the first texture of a diffuse
  texture group. The heuristic walks the material's graph instead, input by input: the first colour texture
  under Diffuse (under Emissive for an unlit material) is the base texture, the first normal map under Normal the
  normal texture, the textures under Specular, Emissive and Opacity the mask and emissive textures and the
  specular and alpha sources, panners and tiling the texture transform, a vertex colour node the vertex colour
  multiply, a cube map or reflection vector the environment map; blend mode, lighting model and two-sidedness
  are taken as they are. It reads retail's cooked packages directly (`tools/dev/uprops.py` reads their objects'
  properties), which keep every material's expressions.
- **The shader types' side**: `mobilematch.py shaders` maps each shader type of retail's Direct3D cache to the
  hand-built shader that does that job.
- **The generator's output**: `mobilematch.py glsl` writes the GLSL the 2013 generator would write for a set of
  the heuristic's defines (the `#define` names and their order are read from the drop's `Mobile.cpp`, the enum
  values from its `EngineClasses.h`), and `tools/dev/glslcheck/compile.sh` compiles and links the pairs in an
  OpenGL ES 3 context, which is what the web build's WebGL 2 is.

## Results on retail (UT3 2.1 with the Titan Pack)

**Materials** (938 packages, 4,041 materials, 3,731 material instances, 10,595 textures):

| Grade | Materials | Meaning |
|---|---|---|
| exact | 766 (19.0%) | every connected input is something the mobile shader has a slot for |
| close | 480 (11.9%) | the textures fit the slots; arithmetic between them (tints, powers, blends) is dropped |
| reduced | 1,993 (49.3%) | more textures than slots (809 materials lose one texture, 548 two, 319 three), or values animated by time |
| flat | 154 (3.8%) | no colour texture: a constant colour |
| screen | 648 (16.0%) | reads the scene behind it (distortion, depth-biased alpha); 585 of them are blended effects that can be drawn without it |

The materials need **332 different sets of defines**; the two most used (lit, normal map, specular from the
base texture's luminance or from a mask texture) cover 769 materials. What the mobile shader has no place for,
by the number of materials using it: Add 1,869, LinearInterpolate 1,131, Power 615, Desaturation 605,
ReflectionVector 492, Clamp 471, Rotator 335, OneMinus 329, BumpOffset 314 (the shader has a bump offset, the
heuristic does not fill its numbers yet), CameraVector 274, Fresnel 162, Time 146.

**Shader types** (27,892 cached shaders of 199 types): 15,121 map to a hand-built shader (the base pass's 14,286
to the default pair, depth, shadow depth and hit proxies to its depth variants, shadow projection, blur, bloom
and depth of field, gamma, canvas); 12,770 belong to passes the mobile path does not have: the 12,225 shaders of
the per-light passes (the mobile shader lights with one directional light and a light map inside the base pass),
fog volumes and fog passes (it fogs in the base shader), distortion, editor view modes, motion blur.

**The hand-built shader compiles for all of them**: the default pair generated for each of the 332 sets, and
again with a light map for the 188 lit ones: 520 programs, all compiled and linked, on Mesa (OpenGL ES 3.2,
llvmpipe) and on the machine's NVIDIA driver (OpenGL ES 3.2).

```
tools/dev/mobilematch.py materials ../ut3-assets/UTGame/CookedPC > materials.txt       # about three minutes
tools/dev/mobilematch.py shaders ../ut3-assets/UTGame/CookedPC/RefShaderCache-PC-D3D-SM3.upk
E=../epic-sources/ue3-2013-07-main-10897-full/Development/Src/Engine
tools/dev/mobilematch.py glsl $E/Src/Mobile.cpp $E/Inc/EngineClasses.h ../.cache/mobileglsl "USE_LIGHTING USE_NORMAL_MAPPING USE_SPECULAR SPECMASK_LUMINANCE"
tools/dev/glslcheck/compile.sh :97 ../.cache/mobileglsl
```

## The tier that draws with them: `-simpleshaders`

With `-simpleshaders` the OpenGL renderer draws the base pass of static meshes and BSP surfaces with Epic's
hand-built pair instead of the material's translated shaders (`Source/UT3GLDrv/Src/UT3GLSimple.cpp`). Nothing
else in the engine changes its ways: it still binds the material's own shaders and fills their registers and
samplers. The mobile shader's inputs are the ones UT3's shaders have, under the same names (its vertex streams
are the local vertex factory's by usage; `LocalToWorld`, the light-map scale and coordinate scale, the sky
colours), so the renderer takes each from the register the Direct3D constant table gives that name, and points
the mobile samplers at the texture units the engine bound.

- **The engine's part** (`Source/Engine/Src/UnSimpleMaterial.cpp`, `Inc/SimpleMaterial.h`): the heuristic in
  C++, on `UMaterial`'s inputs, once per material: which of the material's textures is the base, the normal, the
  mask and the emissive one, by walking each input, by texture group (Epic's cooker rule) and by the content's
  naming (`_D`, `_S`, `_E`); blend mode, lighting model, tiling. Whenever a material's pixel shader parameters
  are set the renderer hears the material's description and the pass (base pass with its light-map policy, light
  pass). `-simplelog` logs what each material became.
- **The renderer's part**: a program per set of features (the `#define` block of Epic's generator, table
  `MobileDefines.inl`), GLSL ES 1.00 text compiled as GLSL ES 3.00 or GLSL 3.30, ending as every translated
  vertex shader ends (Direct3D's clip space). What a bound pair of shaders and a material resolve to is found
  once and kept.

What it covers now: opaque and masked materials with a base texture, on the local vertex factory (static meshes,
BSP), with a light-map texture or a vertex light map of the simple policies (the lowest two quality buckets,
`-CompatScale=1` and `2`, use them), with the base pass's sky light, or unlit; an emissive texture; masks from
the base texture's alpha or a mask texture; tiled base coordinates. Everything else is drawn by the translated
shaders as before: skinned meshes, terrain, particles, decals, SpeedTree, translucent and distorting materials,
materials without a base texture, directional light maps (the higher buckets), depth, shadow, light, fog and
post-process passes.

**Measured** (DM-Deck, lowest bucket, a spectator's view):

| | |
|---|---|
| Draws through the tier | 145 a frame with 11 mobile programs on Linux (176 in the browser), 280 (447) by translated shaders |
| The picture against the translated shaders' | 7.0% of pixels differ by more than 8 levels, 1.1% by more than 32 (OpenGL 3.3 and OpenGL ES 3.2 alike) |
| Frame rate where pixels are the cost (Mesa's software rasterizer, 1024x768) | 11.3 to 11.8 fps translated, 13.0 to 13.1 with the tier |
| Frame rate on the machine's GPU (Quadro P620, 1920x1080, one pinned view) | 196 to 211 fps translated, 198 to 206 with the tier: no difference, that GPU is not pixel-bound there |
| In the browser (headless Chromium, WebGL 2) | the map draws; no program fails to compile |

What is open, in the order it would pay:

1. The passes the tier leaves alone are most of the frame's cost on a weak GPU: one pass per dynamic light
   (the mobile shader lights with a light map or one directional light inside the base pass), shadow projection,
   the post-process chain. A tier that is worth its name drops or replaces those too.
2. Skinned meshes (the mobile vertex shader takes the same bone matrices), particles (Epic's particle shader
   pair is in the folder), translucent materials.
3. Normal mapping and specular, which the mobile shader has and the heuristic already finds textures for; fog
   (the mobile shader takes UT3's height fog parameters by name); panning and rotating coordinates.
4. Materials without lighting information look flat: a pickup lit only by the sky light is too bright.
5. The frame rate's worth in a browser on a weak GPU has not been measured.
