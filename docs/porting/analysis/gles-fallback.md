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

- **A renderer that draws with them**, `SimpleGLDrv`, `-SIMPLEGLRENDERER` (below).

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

## The renderer that draws with them: `SimpleGLDrv` (`-SIMPLEGLRENDERER`)

`SimpleGLDrv` is a renderer of its own beside `UT3GLDrv` and built on it (its class derives from the OpenGL
renderer's and takes three hooks: a program of its own for a draw, the frame's end, the shaders' constant names);
the launcher creates it when the run's renderer is SimpleGL (`-SIMPLEGLRENDERER`, or the choice an earlier run
kept). Its session is OpenGL ES's, WebGL 2 in a page, and there it draws everything with programs of its own:
"The simple renderer's own session" below. With `-SIMPLEGLTRANSLATED` it takes the session of `UT3GLDrv` (OpenGL
3.3 core, OpenGL ES 3.0, WebGL 2) and draws only the base pass of static meshes and BSP surfaces with Epic's hand-built pair, the
rest with the material's translated shaders (`Source/SimpleGLDrv/Src/SimpleGLDrv.cpp`): that is the renderer
this section measured. Nothing
else in the engine changes its ways: it still binds the material's own shaders and fills their registers and
samplers. The mobile shader's inputs are the ones UT3's shaders have, under the same names (its vertex streams
are the local vertex factory's by usage; `LocalToWorld`, the light-map scale and coordinate scale, the sky
colours), so the renderer takes each from the register the Direct3D constant table gives that name, and points
the mobile samplers at the texture units the engine bound.

- **The engine's part** (`Source/Engine/Src/UnSimpleMaterial.cpp`, `Inc/SimpleMaterial.h`): rules, once per
  material resource, on the material as it compiled: the static switches and component masks of its permutation,
  the channels its inputs take, and the subtrees the compiler made uniform, each matched to its
  `UniformVector_<n>` or `UniformScalar_<n>` (the subtree is evaluated with hashed parameter values against the
  compiler's expressions). Four layers:
  - a reducer with one rule per expression class turns each input into a small term: a texture's colour, channel,
    luminance or one minus it, times a tint (constants and live values), times the vertex colour; or two such
    terms blended by a constant, a texture's channel or the vertex colour. A blend by parameters that are 0 or 1
    by default takes that term; a class without a rule is reduced to its dominant input; a direction (a camera
    vector, a fresnel rim) marks the term as changing with the view, and a position's factor (a fade by distance)
    is dropped with what scales it. Of two colours that score alike, the one laid out as the mesh's coordinates
    are is kept (a repeated, stretched or moving one is a detail). A blend factor that follows the view's
    direction (a fresnel rim among them) is no constant: the branch the score likes is drawn, marked as changing
    with the view; so is a texture read at coordinates computed from the view's direction (a side light by the
    view-space normal, a falloff by the camera angle). A constant between constant bounds is clamped. A read
    scaled at least four times the bounds' span (its scale: the constants and live values at their defaults) is
    the clamped value at its mean, its mask's mean too, as the material's arithmetic sees them (textures seen, an
    sRGB texture's colour decoded), where it is a diffuse colour's down to zero (which the programs cannot clamp
    and would draw saturated), a colour's held above zero whose mean holds it at a bound, or any other whose mean
    lies a span past a bound (at that bound almost everywhere; an emissive's shape stays, and the programs clamp a
    factor or an opacity to zero and one themselves); a texture's term a colour clamps above zero otherwise is a
    modulation the programs cannot bound, drawn as one.
    One minus k times a read keeps k outside: k times one minus the read, less one less 1/k. Of a sum,
    a term a parameter scales by zero by default is left out (a colour the material adds only when it is set); of
    a colour's or an emissive's sum, a term the programs draw dark for their cap (its constant capped for a texture
    they do not draw) gives way to a texture's term that carries four times its light (its mean light as drawn:
    its constant and live values' defaults, at most full brightness where the programs cap it, times its
    texture's and its mask's means, a normal map's read none, both textures seen; dark is under a twentieth),
    so it is never drawn alone, black, where the sum glows; a term that follows the view gives way to one
    that does not (a character's team glow before its side light); and of two terms of constants and live values
    alone, one of constants alone that carries at least the other's light is the sum, the other's live values at
    their defaults.
    A blend by a texture's channel times constants that never reach a half draws its first term; a blend by a
    texture's channel times that same channel is its second term times it (its first where one of them is one
    minus the channel), as where the channel is lit the blend is that term. A mesh emitter's
    colour is a parameter the emitter sets per draw, not the vertex colour. A colour that is one texture's term, whose
    input adds or blends in a texture's channel times a colour parameter it left out (a team colour laid by a mask),
    is blended toward that colour by that channel, times the colour's brightest component up to one (`team-mask`). A
    constant K plus a texture's channel times C is that channel read with an offset b = lum(K) / lum(C), times
    (K + C x mean) / (mean + b): the sum's mean colour and its contrast in luminance. A subtraction keeps its first
    term where the other follows the view;
  - classifiers veto what a texture may be shown as: a normal map (by its settings, by being read into Normal,
    by its content) is never colour (its alpha channel, a mask kept beside the normal, is read as a channel), nor is a texture the material reads only through single channels. The
    content is one small level looked at when the texture is made (`NoteSimpleTextureContent`): its mean colour
    and whether nearly every texel is a unit normal. An instance's static permutation takes the means of the
    textures it sets for its parameters (else those the nearest instance it is made from sets, else the defaults);
    what a texture may be shown as is decided by the parameter's default;
  - an ordered table of named rules (`GSimpleRules`) says per slot (material, colour, emissive, opacity) what
    the programs draw; the first rule whose predicate holds fires, and the last of each slot is a fallback that
    never draws black or a normal map. No material, package or map name is in them, so unknown mods and maps
    take the same rules;
  - `-simplelog` logs per material its look class, the rules that fired, the terms and what was dropped;
    `-simplecensus` adds to the renderer's report the counts that must stay at zero (a normal map as colour, a
    mask as colour, a material that reads the scene drawn covering it). `tools/dev/simplerules.py` is the same
    rules on packages (`census`, `show`): every material, and every instance with a permutation of its own,
    through its chain of instances in any package read.

  Whenever a material's pixel shader parameters are set the renderer hears the material's description and the
  pass (base pass with its light-map policy, light pass).
- **The renderer's part**: a program per set of features (the `#define` block of Epic's generator, table
  `MobileDefines.inl`, with lines of ours put in only for the features that need them: a second term and its
  factor, a channel select, an alpha from another texture, a premultiplied colour), GLSL ES 1.00 text compiled as
  GLSL ES 3.00 or GLSL 3.30, ending as every translated vertex shader ends (Direct3D's clip space). A material
  whose colour is one plain texture gets the program text it had before the rules, byte for byte. Tints are read
  per draw from the material's own registers, so each instance draws in its colours. What a bound pair of shaders
  and a material resolve to is found once and kept.

  Reads on the second texture coordinates (an opacity mask, a blend's second term or factor, a mask laid out on
  its own set) take the mask texture's coordinates, which the mobile shaders already carry; a read on a third set
  draws the blend's first term. Of a sum in a read's coordinates, the side that reaches a coordinate set (a
  coordinate expression, a panner or a rotator, not another texture's read) is the read's and the other an
  offset. An alpha's read that a live value moves (a parameter, a mesh emitter's colour) is moved by its offset
  where the offset is constants and one product of live values on a set the programs read (`SF_AlphaShift`: the
  constants plus the product as the registers hold it per draw, added to the read's coordinates): a pickup's
  reveal, `T_FX_VehicleSpawnBand3` at `TexCoord1 + (0, -1) + (0, 1.8) x ResIn`, whole at rest where the band
  clamps and revealed top to bottom as `ResIn` falls. A mask a live value moves and nothing moves by itself (no
  time, panner or rotator: a sway is no reveal) whose offset the programs cannot follow (the surface's direction in
  it: a vehicle's spawn and its wreck's burnout; a third set: the ammo shader) is left out, alpha one, the mesh
  whole (`opacity-revealed`), and an emissive read moved by the value that moves such a mask (the reveal's edge
  glow, which the programs would read unmoved) is left out as it is at rest (`emissive-edge`). The other offsets
  are left out. A term times a texture the programs do not draw keeps its hue at most at full
  brightness (its constants made up for that texture), as a term times a direction does; an opacity's term takes
  that texture's mean (a colour read's red channel) into its constants first. The white texture a flat
  colour reads goes on a unit the pixel shader does not sample, up to the sixteen Direct3D's shaders have.

  An opaque or masked material whose colour is its own times the scene (UT3GL's damage and death views) is drawn in
  that colour, multiplied into what is behind it: the driver sets the blend for that draw alone, without the height
  fog (a post-process tile takes none). A term that reads the scene plus the scene itself (the hit effect's
  `HitColor x vignette x scene + scene`) is the scene times one more than that term's factor. Such a material
  effect after its chain's uber pass (the hit effect, after the pass that grades the scene and gives the frame its
  gamma) is not drawn into the scene: the final copy multiplies the graded, gamma-corrected frame by it, as UT3GL
  multiplies that pass's LDR frame. One whose factor reads the scene itself (the scene raised to a power, the main
  menu's) is left out. The view's scene colour grade (its post-process settings' shadows, highlights, mid-tones and
  desaturation), which UT3GL applies in its post-process, is applied once a pixel in the copy of the scene to the
  viewport while it is not the neutral one, each view's copy with that view's own grade (a scene capture's is its
  own, not the main view's).

  An opaque or masked colour that is a cube map read by the reflection vector is drawn with the mobile pair's
  environment mapping (`USE_ENVIRONMENT_MAPPING`, lerp mode at amount one), its sphere map read made a cube read: the
  view reflected about the vertex normal, turned into the tangent basis (the material's reflection vector is in
  tangent space) and scaled as the material scales it, the tint after the light. A translucent one (water, often
  the scene behind it too) is a sheet of the cube's mean colour times its tint at an opacity of a half,
  whatever its own (`opacity-water-sheet`). A term times a cube it does not draw takes the cube's mean colour, and so
  does a blend's branch that is a cube's term (the blend programs read no cube); read by the reflection vector as the
  material computes it, in tangent space, that branch takes the mean of the cube's +Z face, where that vector points.
  A branch times a mask takes the mask's mean in its constants (a texture seen): the blend programs read no mask in a
  branch.

What it covers now: opaque and masked materials on the local vertex factory (static meshes, BSP), with a
light-map texture or a vertex light map of the simple policies, with the base pass's sky light, or unlit; a colour
that is a texture, a channel of one, a tint, a cube map in the reflection (its mean colour on water), or two terms
blended; an emissive texture,
channel or colour; alpha from a channel of any texture or a constant; tiled coordinates. A run
with the tier has directional light maps off whatever its quality bucket (the lowest two buckets have them off
anyway; the setting is the run's and is not saved), so the tier draws the same share of the frame at every
bucket. A light map whose simple part is dark where its directional parts are lit (its brightest channel under a
quarter of their sum over the root of three, by the scale vectors: a fence lit from behind) is drawn from its
directional parts at the flat normal: a vertex light map's simple samples are made again from its directional ones
as it loads, a texture light map keeps its three directional textures, which the mobile program reads and sums
(`SF_DirectionalLightMap`). A terrain's light map keeps them always, and the terrain program sums them the same way:
its simple part draws open ground brighter than the game's directional light (Suspense's grass under the cliff,
Avalanche's slopes). Everything else is drawn by the translated shaders as before: skinned meshes, terrain, particles,
decals, SpeedTree, translucent and distorting materials, materials without a base texture, depth, shadow, light,
fog and post-process passes.

`-simplecensus` logs, with the tier's report every 120 frames, why the other draws were left to the translated
shaders. DM-Deck with four players at the lowest bucket (1280x720, a player's view):

| Draws a frame | |
|---|---|
| 430 | through the tier, with 14 mobile programs |
| 390 | no material's shader: depth, shadow, canvas (the HUD), post-process |
| 17 | materials without a base texture |
| 8 | materials that read the scene |
| 8 | a dynamic light's pass |
| 8 | blended materials |
| 4 | another vertex factory (skinned meshes, particles) |
| 3 | an input the mobile program needs is missing |

So the tier takes nine of ten draws that run a material's shader there. (BSP surfaces were outside it at first,
300 draws a frame: their vertex shader names the light map's coordinate transform `ShadowCoordinateScaleBias`,
BSP having one coordinate set for shadow and light maps.)

**Measured** (DM-Deck, a spectator's pinned view, 1024x768):

| | Lowest bucket | Highest bucket |
|---|---|---|
| Draws through the tier, of the frame's | 289 of 718, with 14 mobile programs | 73 of 133 in a player's view |
| The picture against the translated shaders' | 6.0% of pixels differ by more than 8 levels, 0.5% by more than 32 | 6.9% and 1.0% (the tier lights with simple light maps there) |
| Frame rate where pixels are the cost (Mesa's software rasterizer) | 11.3 fps translated, 15.5 to 15.8 with the tier | 0.5 fps translated, 1.4 with the tier |

On the machine's GPU (Quadro P620, 1920x1080, the same view, lowest bucket) the tier made no difference when it
was measured (196 to 211 fps translated, 198 to 206 with the tier, before BSP went through it): that GPU is not
pixel-bound there. In the browser (headless Chromium, WebGL 2) the map draws and no program fails to compile.
The rates are the engine's own log of them (`-ini:Engine:[Engine.GameEngine]:FpsLogSeconds=5`).

What is open, in the order it would pay:

1. The passes the tier leaves alone are most of what is left at the higher buckets: one pass per dynamic light
   (the mobile shader lights with a light map or one directional light inside the base pass), shadow projection,
   the post-process chain (the highest bucket runs at a third of the lowest's rate with the tier on, for those).
   A run with the tier should switch them off as it switches directional light maps off.
2. Skinned meshes (the mobile vertex shader takes the same bone matrices), particles (Epic's particle shader
   pair is in the folder), translucent materials.
3. Normal mapping and specular, which the mobile shader has and the heuristic already finds textures for; fog
   (the mobile shader takes UT3's height fog parameters by name); panning and rotating coordinates.
4. (Done: sky-lit meshes were too bright because of how normals were unpacked; "The simple renderer's own session".)
5. The frame rate's worth in a browser on a weak GPU has not been measured.

## The simple renderer's own session

SimpleGL asks for an OpenGL ES context at its feature level, WebGL 2 in a page at either ("Feature levels" below).
In that session no Direct3D shader is translated (GLSL ES 1.00 cannot say what they say: no `textureLod` or derivatives without an
extension, no integer attributes, loops with fixed bounds only): `FOpenGLDynamicRHI::PrepareDraw` leaves out
a draw that has no program of the simple renderer's. The engine still makes and binds its Direct3D shaders;
the renderer reads their constant tables for names and the engine's name of each shader's type
(`GRHIShaderTypeBeingCreated`, kept on the shader).

What draws there:

| Draws | With |
|---|---|
| Base pass of static meshes and BSP, as before | Epic's mobile pair, text as written (`#version 100`); a surface with no light in its base pass (no light map, no sky light) takes the pair's sky light at none, black but for its emissive and the fog, as the full renderer's base pass draws it (`LOG.md`, "The simple renderer's surfaces without a light map") |
| Skeletal meshes (players, weapons in hand) | the same pair with `USE_GPU_SKINNING`: the engine's bone registers are the pair's `BoneMatrices`, three rows a bone; in a light environment lit as below ("Light"), without one by its sky light, or at its texture's brightness where it has none |
| Translucent, additive and modulating materials | the same pair in the blend state the engine set, with the rules' colour and alpha; an additive material's colour times its opacity, as the engine's base pass gives it |
| Particles: sprites, sprites with sub-images, beams and trails | three vertex shaders written after the engine's vertex factories (`ParticleSpriteVertexFactory.usf`, `ParticleBeamTrailVertexFactory.usf`), one pixel shader: the material's colour and alpha as the rules say (the mobile programs' lines, in variants by feature), times the particle's colour |
| Terrain | a vertex shader after `TerrainVertexFactory.usf` (without its morphing between tessellation levels) and a pixel shader that adds up to four layers: each layer's base texture mapped over the terrain's plane as the layer says, times its channel of a weight map, all times the light map (its three directional textures summed as at the flat normal, or its simple texture). The engine describes the layers (`FTerrainMaterialResource::DescribeSimpleTerrain`) |
| Trees (SpeedTree) | four vertex shaders after the branch, leaf card, leaf mesh and billboard factories: branches and fronds with the wind, a leaf card facing the camera, a leaf mesh at its place (both without the rocking and each leaf's own turn), a billboard cut by its fade value; lit by the light map in the vertex stream |
| Foliage (grass on terrain, foliage components) | a vertex shader after `FoliageVertexFactory.usf` (an instance's place and axes beside each vertex), instanced through `ANGLE_instanced_arrays`: the engine only draws foliage instanced |
| The canvas: HUD, menus, text | programs written after `SimpleElementVertexShader.usf` and the three pixel shaders of `SimpleElementPixelShader.usf` |
| The copy that ends a frame | a program written after `GammaCorrectionPixelShader.usf` |

The programs written by hand are GLSL ES 1.00 whose uniforms carry the names of the HLSL constants; the renderer
lists a linked program's uniforms and feeds each from the register the constant table of the bound Direct3D
shader gives that name (a `mat4` from four registers as its columns, so HLSL's `mul(M,v)` is `M * v`), samplers
from the units. A new one is a table entry and two strings (`GSimpleNamedSources`).

A run with SimpleGL takes the lowest level's world detail, which has the trees' leaves and fronds off; those two
stay as the settings ask, since they are textured meshes like any other.

Three things the session needed outside the shaders:

- **Light.** A renderer that draws no light pass says so (`GRHINoLightPasses`). A light environment then makes no
  light of its own for the representative light it splits off for the full renderer: that light's direction and
  its colour at the owner go to the scene's record of the environment (`SetLightEnvironmentBaseLight`), and the rest
  stays in its sky light, as under UT3GL. Every base pass draw tells the renderer whether its primitive is in a light
  environment and that light (`GRHISimpleLightHook`); such a primitive is drawn with the mobile pair's dynamic
  directional light (`USE_DYNAMIC_DIRECTIONAL_LIGHT`, per vertex, no normal map) beside the sky light, by a second
  program per binding made at the first such draw, and a skeletal mesh whose base pass has no sky light takes it at
  none, as the darkened surfaces do. A primitive without a light environment draws as before. The environment's
  modulated shadow, which UT3GL projects (on the player's own first-person meshes too), is not drawn (`LOG.md`,
  "The simple renderer's light environments").
- **Normals.** A packed normal reaches a shader as bytes 0 to 255 (as with Direct3D's UBYTE4); the simple
  programs unpacked it as 0 to 1, which nothing showed while light came from light maps. Sky-lit meshes were lit
  thousands of times too strongly and clamped to white: that was "a pickup lit only by the sky light is too bright".
- **Half floats.** OpenGL ES 2.0 has no half-float vertex attributes; the engine converts a mesh's texture
  coordinates to floats at load where the renderer says it has none (`GVertexElementTypeSupport`), and the
  session says so at both levels.

The rest of OpenGL ES 2.0's API was there from the groundwork (textures that carry their own filtering, copies
without a blit, level-by-level texture storage); a desktop driver's OpenGL ES 2 context has the float and
half-float targets, sRGB and S3TC by extension, and the GLES2 level uses them.

**Checked** on DM-Deck at the lowest bucket: the machine's GPU at both levels (NVIDIA gives an OpenGL ES 3.2
context for either request, which takes `#version 100` text, and lists `GL_EXT_occlusion_query_boolean`), Mesa's
software renderer held to OpenGL ES 2.0 (`MESA_GLES_VERSION_OVERRIDE=2.0`: the GLES3 request fails, and the session
takes GLES2 with the extension's queries), and headless Chromium's WebGL 2 at both levels (ANGLE on Vulkan and on
SwiftShader). No program fails to compile on any. Frame rates and draws a frame: `LOG.md`, "The simple renderer at
two feature levels".

**Not drawn there**, by `-simplecensus` (which lists them by the types of their shaders):

- lens flares (a vertex factory with no program yet). Decals draw: the simple tier keeps decals as the settings ask
  (the lowest bucket has them off), a decal on BSP comes with its coordinates in its vertex stream and draws as any
  mesh (a rocket's scorch on DM-Deck's walls), and one projected onto a static mesh takes the mobile pair's
  `IS_DECAL`, its projection from the vertex shader's `BoneToDecal`, `DecalLocation` and `DecalOffset` (not seen
  in a scene yet);
- the height fog pass itself (a pass over the screen that reads scene depth). The base pass is fogged instead, per
  pixel by the mobile pair's height fog, with the parameters the engine gives that pass (kept when its draw is left
  out; while it is seen, the bindings take the fog). The mobile fog works in mediump, which on most phones is a
  16-bit float, and a world position or distance past 256 units does not fit it: the position and the distances
  are made highp in its text, and a card without highp in pixel shaders draws without the fog. A translucent
  material inside a fog volume, whose vertex shader integrates the volume's density, draws as any other on its
  streams, without the volume's fog;
- the passes of dynamic lights by default: the tier takes the lowest bucket's world detail, which has them off
  (folded into the characters' light environments). With `-SIMPLEDYNAMICLIGHTS` they stay as the settings ask, and
  a point or spot light without static shadowing draws its pass on static meshes and BSP with a program of its own
  (the base texture as the diffuse colour, the mesh's normal, the light's radial falloff and a spot light's cone;
  `SMP_PointLight`, `SMP_SpotLight`), placed with the same transform as the base pass so that the pass's depth test
  meets it; a rocket's explosion lights DM-Deck's wall and pillars as the full renderer does, without its normal
  maps and specular. A material without a base texture, or whose colour is its emissive, draws no light pass;
  lights with static shadowing, and lights on skinned meshes and terrain, are left out;
- projected and modulated shadows, distortion, the post-process chain, the
  depth-only pass (1,400 draws a frame on DM-Deck: nothing is lost by it);
- materials the rules do not draw: an opaque or masked material that reads the scene (a post-process on a mesh),
  one whose colour is the scene raised to a power times its own (the main menu's) and one that shows only the scene
  behind it (distortion, a heat haze, a fog volume whose opacity is the scene's
  depth). Others that read the scene draw their own colour without it: a colour texture, an additive material's
  channel of a texture, a translucent material's colour with an opacity of its own (half covering without one);
- a terrain's fifth and further layers in one section, and its morphing between tessellation levels; a tree's
  near leaves are unlit where the pass has no vertex light map;
- what moves or blinks in a material draws still: panning and rotating coordinates are read as they are at rest
  (an emissive gated by a panning texture shows its frame at rest); a cube map's reflection on water is its mean
  colour;
- an opacity that changes with the view's direction (a rim, a camera angle) draws at a quarter of what it reads
  (a rim's at half), one that changes with distance draws without that, and a translucent material whose opacity
  fades with depth draws without the fade: the programs have neither the pixel's depth nor the scene's
  (`DepthBiasedAlpha`); one faded both by depth and by the view (a soft sheet: mist, fog sheets) is drawn at a quarter
  of the opacity it would otherwise get. A colour or an emissive times the view's direction draws its hue at most at full
  brightness (its constants, up to tens of thousands, make up for a rim's smallness), and as light it adds at a
  quarter (a rim's at half).

A context with fewer than 16 vertex attributes (OpenGL ES 2 guarantees 8) cannot take the engine's attribute
locations as they are; no such context was tried.

## Feature levels

`[SimpleGLDrv.SimpleGLDynamicRHI] GLESVersion` (2 or 3, 3 when absent; `-SIMPLEGLES2` and `-SIMPLEGLES3` for one
run) clamps the session to OpenGL ES 2.0's features or allows OpenGL ES 3.0's. The programs are the same GLSL ES
1.00 text at both levels, and every OpenGL ES 3 context and WebGL 2 take it.

| | GLES3 (the default) | GLES2 |
|---|---|---|
| Context, natively | OpenGL ES 3.0; a driver without it gets GLES2 | OpenGL ES 2.0 (a desktop driver answers with a later OpenGL ES, whose OpenGL ES 3 calls are not used) |
| Context, in a page | WebGL 2 | WebGL 2, its calls and formats; OpenGL ES 3.0's features below left off |
| Occlusion queries | OpenGL ES 3.0's, any sample passed, as UT3GL's (lens flares' tiles included) | `GL_EXT_occlusion_query_boolean` where the driver lists it; WebGL has no such extension (WebGL 1 has no occlusion queries at all) |
| Frames held while the card has more than one unfinished (a page) | yes, as UT3GL | no |
| DXT levels encoded for a card without S3TC | on other threads, drawn from the smaller levels meanwhile | where they are uploaded (no base level) |
| Vertex array objects, instanced draws (foliage) | the context's own | by extension (`OES_vertex_array_object`, `EXT`/`ANGLE_instanced_arrays`) |
| Texture formats, sampler objects, copies | the context's: sized formats, samplers, blits | OpenGL ES 2.0's: one format name, filtering set on the texture, copies drawn as quads |

What OpenGL ES 3.0 has and neither level takes:

- half floats in a vertex stream: the engine makes a mesh's half-float coordinates floats when it loads it, so that a
  session that falls back to OpenGL ES 2.0 after the first meshes are loaded can still draw them;
- GLSL ES 3.00 (`textureLod`, derivatives, integer attributes): nothing the simple programs say needs it;
- several colour targets at once, multisampled targets, shadow samplers and depth textures: the simple renderer draws
  one colour target, one sample per pixel, and no shadow projection;
- program binaries: the session's few hundred programs are linked again in each run, where the driver compiles in
  parallel as their shaders are created (`BUILD.md`, "The simple renderer's programs"); the binary cache is the
  translated shaders'.

In a page without WebGL 2 neither renderer starts (the engine says the browser gave no WebGL 2 context).
