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
| exact | 764 (18.9%) | every connected input is something the mobile shader has a slot for |
| close | 468 (11.6%) | the textures fit the slots; arithmetic between them (tints, powers, blends) is dropped |
| reduced | 2,007 (49.7%) | more textures than slots (765 materials lose one texture, 550 two, 343 three), or values animated by time |
| flat | 154 (3.8%) | no colour texture: a constant colour |
| screen | 648 (16.0%) | reads the scene behind it (distortion, depth-biased alpha); 585 of them are blended effects that can be drawn without it |

The materials need **336 different sets of defines**; the two most used (lit, normal map, specular from the
base texture's luminance or from a mask texture) cover 769 materials. What the mobile shader has no place for,
by the number of materials using it: Add 1,869, LinearInterpolate 1,131, Power 615, Desaturation 605,
ReflectionVector 492, Clamp 471, Rotator 335, OneMinus 329, BumpOffset 314 (the shader has a bump offset, the
heuristic does not fill its numbers yet), CameraVector 274, Fresnel 162, Time 146.

**Shader types** (27,892 cached shaders of 199 types): 15,121 map to a hand-built shader (the base pass's 14,286
to the default pair, depth, shadow depth and hit proxies to its depth variants, shadow projection, blur, bloom
and depth of field, gamma, canvas); 12,770 belong to passes the mobile path does not have: the 12,225 shaders of
the per-light passes (the mobile shader lights with one directional light and a light map inside the base pass),
fog volumes and fog passes (it fogs in the base shader), distortion, editor view modes, motion blur.

**The hand-built shader compiles for all of them**: the default pair generated for each of the 336 sets, and
again with a light map for the 194 lit ones: 530 programs, all compiled and linked, on Mesa (OpenGL ES 3.2,
llvmpipe) and on the machine's NVIDIA driver (OpenGL ES 3.2).

```
tools/dev/mobilematch.py materials ../ut3-assets/UTGame/CookedPC > materials.txt       # about three minutes
tools/dev/mobilematch.py shaders ../ut3-assets/UTGame/CookedPC/RefShaderCache-PC-D3D-SM3.upk
E=../epic-sources/ue3-2013-07-main-10897-full/Development/Src/Engine
tools/dev/mobilematch.py glsl $E/Src/Mobile.cpp $E/Inc/EngineClasses.h ../.cache/mobileglsl "USE_LIGHTING USE_NORMAL_MAPPING USE_SPECULAR SPECMASK_LUMINANCE"
tools/dev/glslcheck/compile.sh :97 ../.cache/mobileglsl
```

## What is not there: drawing with it

No frame is drawn through the hand-built shaders yet. The renderer of this engine (`UT3GLDrv`) is given
Direct3D bytecode and registers, never a material; to draw with the mobile shader it needs what `ES2Drv` has:

1. The material's mobile properties at draw time. In the engine: the heuristic in C++ (the same rules, on
   `UMaterial`'s inputs), computed once per material and handed to the renderer with each mesh, as the 2013
   engine's draw policies do (`RHISetMobileMaterialVertexParams` / `PixelParams`).
2. The generator (`ES2ShaderSourceFromKeys` with the program key, 1,400 lines of `Mobile.cpp` / `Mobile.h`) in
   the engine instead of in the tool.
3. A tier in `UT3GLDrv`: for a base pass draw, the program of the key instead of the translated pair; its
   uniforms by name (transforms, camera, the one light, light map scale, fog, texture transforms, colours) from
   the engine's view and mesh state; its attributes by name from the vertex declaration; the light map policy
   from the shader type. Depth, shadow, canvas and post-process passes keep their translated shaders at first:
   they are small.
4. A switch (`-mobileshaders`, a compatibility level below 1) and frames compared with the full renderer, at the
   lowest and highest settings.

The grades say what to expect: a third of the materials would look as they do now, half would lose detail
layers and tints, the effects that bend or read the scene would lose that. The gain is one shader family
compiled at start instead of 15,000 base pass shaders translated on demand, no per-light passes, and pixel
shaders a tenth of the size: what a low-end phone or an integrated GPU in a browser needs.
