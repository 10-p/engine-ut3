# Experimental post-processing: soft bloom, motion blur settings, tone mappers

Three additions to retail's post-processing, all experimental and all in one place so that they can be tuned or
taken out without touching the rest (`Source/Engine/Inc/UT3PostFX.h`, `Source/Engine/Src/UT3PostFX*.cpp`,
`Engine/Shaders/PostFX*.usf`).

- **Off switches.** `-DUT3_WITH_POSTFX=OFF` builds without it. `[PostFX] Enabled=False` in the engine ini, or
  `postfx enable 0` on the console, turns it off at run time. Off, or with everything at retail's setting (soft
  bloom off, tone mapper Legacy), a frame is drawn by retail's code and retail's shaders.
- **No retail shader is changed.** Every shader of the feature is a new file and a new shader class; retail's
  `.usf` files keep their bytes and retail's cached shaders stay valid. The blurs are drawn with retail's filter
  shaders.
- **No script is changed.** Everything is an ini value. The menu entries are ini sections bound to a data source
  in C++.
- Every preset compiles the new shaders itself (D3DX on `windows`, vkd3d elsewhere, `windows64` included). A build
  without a shader compiler whose shader cache lacks them would draw retail's post-processing: `postfx` on the
  console says "shaders missing".

## What is drawn

Retail's chain is the uber pass (depth of field, bloom, colour grading and gamma in one pixel shader, HDR in, LDR
out) followed by motion blur. With the feature in use `UUberPostProcessEffect::CreateSceneProxy` hands the pass to
`FPostFXUberSceneProxy` (`UT3PostFXBlend.cpp`), which is retail's pass with a pixel shader of ours
(`PostFXBlendPixelShader.usf`):

1. retail's gather and blur of the filter buffer for the depth of field (skipped when neither it nor retail's bloom
   has anything to gather);
2. the soft bloom's passes (`UT3PostFXBloom.cpp`);
3. the blend: depth of field as retail blends it, the bloom's five levels added to the unclamped colour, the tone
   mapper, the view's overlay and colour scale, the display's gamma.

### Soft bloom

After three.js's `UnrealBloomPass`. Retail takes every pixel with a channel above 1 at full value, blurs once and
adds it: bright surfaces whiten. Here:

- a half-size copy of the scene keeps, per pixel, the brightness above `BloomThreshold` in the pixel's own colour,
  with a soft knee of `BloomKnee` below the threshold (`PostFXBloomBrightPixelShader.usf`). three.js passes the
  whole colour of a pixel above its threshold; on an HDR scene that veils a bright map, so only the excess is taken;
- five levels, each half the size of the one before, blurred across and down with Gaussians of 3, 5, 7, 9 and 11
  texels (`BloomKernelScale` scales them), each level read from the one before;
- the blend adds `BloomStrength x lerp(f, 1.2 - f, BloomRadius) x level` for the five, `f` = `BloomFactor0..4`
  (1, 0.8, 0.6, 0.4, 0.2): radius 0 favours the tight levels, 1 the wide ones.

A map's own bloom scale scales the strength in proportion to the world default of 0.2
(`BloomMapScaleInfluence`: 1 fully, 0 not at all), and a map that turns bloom off has none. The render targets
(eleven, fixed point, about 11 MB at 1920x1080) exist only while the soft bloom is on.

### Motion blur

- `MotionBlurStrength`, 0 to 10, 5 is retail's: the blur amount (how far a pixel is smeared for a movement) is
  scaled by `2^((s - 5) / 2)`, so a higher strength blurs slower movement; the longest smear allowed grows at half
  that rate; 0 blurs nothing.
- `MotionBlurSamples`, 4, 8, 12 or 16: pixel shaders compiled from `PostFXMotionBlurShader.usf`, retail's two with
  the samples spread evenly for any count, drawn in place of retail's five-sample ones.

Motion blur itself stays off by default (the Advanced page's check box, `[SystemSettings] MotionBlur`).

### Tone mappers

A tone mapper is a shader file with one function, `half3 PostFXToneMap(half3 SceneColor)`: linear scene colour
after depth of field and bloom in, unclamped; linear colour to show out, 0 to 1. It is given the frame's grading
values (`PostFXGradeShadows`, `PostFXGradeInvHighLights`, `PostFXGradeMidTones`: what the map's post-process
volumes, camera overrides and the preset list produce, blended as the player moves) and up to sixteen numbers of
its own (`PostFXToneMapValues`). `PostFXToneMapCommon.usf` documents the contract.

| Tone mapper | What it does |
|---|---|
| `Legacy` (default) | Retail's grading: clamp at 1, then shadows, highlights, midtones, desaturation. |
| `Natural` | No clamp: the colour stays as lit up to `ShoulderStart` and rolls off towards `WhitePoint`, by brightness (keeps a bright colour's hue) mixed with by channel (`HueKeep`); the map's grading applied in part (`GradeAmount`, `DesaturationAmount`); the darkest tones lifted (`Toe`); nearly grey colours given some colour back (`Vibrance`); `Exposure`. |

**Adding one:** `Engine/Shaders/PostFXToneMap_<Name>.usf`; its `#elif` in `PostFXBlendPixelShader.usf`; a row in
`GPostFXToneMappers` and its shader type (`IMPLEMENT_SHADER_TYPE`, `GPostFXBlendShaderTypes`) in
`UT3PostFXBlend.cpp`. The row names its values with default, minimum and maximum. After editing a tone mapper file
`RecompileShaders Changed` on the console reloads it on a build with a shader compiler.

## Settings

`[PostFX]` of the engine ini (`UTEngine.ini`); a tone mapper's own values in `[PostFX.ToneMap.<Name>]`. A key that
is absent has its default. `-ini:Engine:[PostFX]:<Key>=<Value>` sets one for a run.

| Key | Default | Range |
|---|---|---|
| `Enabled` | True | |
| `SoftBloom` | False | the game's own bloom until it is turned on |
| `BloomStrength` | 0.3 | 0 to 4 |
| `BloomThreshold` | 0.7 | 0 to 4 |
| `BloomKnee` | 0.4 | 0.01 to 4 |
| `BloomRadius` | 0.9 | 0 to 1 |
| `BloomMapScaleInfluence` | 1.0 | 0 to 1 |
| `BloomKernelScale` | 1.0 | 0.25 to 1.36 |
| `BloomFactor0` .. `BloomFactor4` | 1, 0.8, 0.6, 0.4, 0.2 | 0 to 2 |
| `MotionBlurStrength` | 7 | 0 to 10 |
| `MotionBlurSamples` | 16 | 4 to 16 |
| `ToneMapper` | Legacy | a name of the table above |
| `AlwaysBlend` | False | draws the uber pass with our shader even at retail's settings (to compare the two) |
| `[PostFX.ToneMap.Natural]` `Exposure`, `WhitePoint`, `ShoulderStart`, `Toe`, `GradeAmount`, `DesaturationAmount`, `Vibrance`, `HueKeep` | 1.05, 2.5, 0.75, 0.1, 0.8, 0.5, 0.25, 0.5 | see `GPostFXToneMappers` |

Console: `postfx` lists every setting; `postfx set <name> <value>` changes one (a tone mapper's own:
`postfx set Natural.Exposure 1.2`), applied to the next frame and saved; `postfx reset`; `postfx enable 0|1`.

**One line per feature**, for comparing by eye in a match. Each command takes its feature's values in order; `-`
keeps a value and values left out are kept; the values are saved as `postfx set` saves them. Each prints the line
that gives what is now set (copy it to come back to it); alone, a command also lists what each value is and its
default; `<command> DEFAULT` puts the values after the first back to their defaults (`MOTIONBLUR 1 DEFAULT`: on,
the rest at their defaults).

| Command | Values |
|---|---|
| `HQBLOOM <on> <strength> <threshold> <radius> <knee> <map influence>` | 1 the soft bloom, 0 the game's own; strength a factor (0.3); threshold, radius, knee and map influence in percent (70, 90, 40, 100). The soft bloom is off by default; `HQBLOOM 1` turns it on with these. `HQBLOOM 1 0.5 200 50`: half the glow, from twice white, a little wider |
| `MOTIONBLUR <on> <strength> <samples>` | 1/0 is the Settings menu's Motion Blur (applied as the menu applies it); strength 0-10 (7); samples 4, 8, 12 or 16 (16) |
| `TONEMAP <name or number> <values>` | the tone mapper and its own values in the table's order, in their own units: `TONEMAP Natural 1.2 - 0.7`. `TONEMAP` alone lists the tone mappers and their values |

`TONEMAP` holds its choice: the Post Processing list's script (`postfx set ToneMapper`, at every map and when the
Settings are applied) leaves it until `TONEMAP MENU`. The hold lasts until the game ends; the choice itself is saved.

**Tuning aid:** `postfx play <file> [<frames>]` shows each line of a text file (`<name>=<value> <name>=<value> ...`,
an empty line changes nothing) for `<frames>` frames (30) and takes a screen shot of each line's last frame
(`ScreenShots/PostFXPlay<line>-*.bmp`); nothing a line sets is saved. With `-benchmark` a line lasts a game second,
so one run gives a picture of every variant.

## The menu

Settings, Video page: Soft Bloom, Bloom Strength, Bloom Threshold, Bloom Radius (in percent), Motion Blur
Strength, Motion Blur Samples. The entries are sections of `Engine/Config/BaseGame.ini`
(`[PostFX... UTUIDataProvider_MenuOption]`, which a mod's own `DefaultGame.ini` does not replace) bound to
`<Registry:PostFX_<Setting>>` (`<Registry:PostFX_<Setting>_Pct>` for the setting in hundredths); the Registry data
store answers those from the settings (`UT3PostFXDataStore.cpp`), so a value applies and is saved as it is moved.
They are on the Video page because that page publishes a widget's value when it changes; the Advanced page reads
only the entries its script knows.

The tone mapper is in the Post Processing list, after the game's four looks: the entry **Natural**, which the
script patch set `postfx-menu` adds (`patches/README.md`). Choosing it sets `ToneMapper=Natural` and takes the
preset multipliers off; choosing one of the game's four sets `Legacy`. Without the patch file the list has the
game's four entries and the tone mapper is chosen with the ini or the console.

## Checks

- The page: DM-Deck in headless Chromium with the feature on, off (`postfx enable 0`) and on Natural draws each;
  the new shaders compile at the page's first start (vkd3d) and stay in the player's shader cache. Their shader
  pairs are in the pair list the page is assembled with (`run/ut3-retail-linux2/UTGame/GLCache/ProgramPairs.bin`,
  `tools/dev/glpairs.py add`), so they are linked while a map loads.
- Windows (`windows`, under wine): D3DX compiles the new shaders and WAR-Torlan draws with the soft bloom.
- Windows 64-bit (`windows64`, under wine): vkd3d compiles the new shaders ("PostFX: shaders available") and DM-Deck
  draws off, with the soft bloom and on Natural.
- The list: `postfx-menu`'s patch in a retail tree shows Natural as the fifth entry; choosing it and leaving the
  page logs `PostFX: ToneMapper = Natural` and writes it to the engine ini.

`tools/dev/walks/video-postfx.walk` walks the menu to the entries and moves a slider. With the feature off, and
with `AlwaysBlend` on at retail's settings, the pinned view of DM-Deck differs from a build without the feature by
no more than two frames of one run do (an animated pickup).
