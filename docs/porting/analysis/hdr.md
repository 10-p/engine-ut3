# HDR display output

Optional, and off unless a player turns it on (`[HDR] Enabled`, the Video page's HDR Output, or `-HDR` for one run).
`Source/Engine/Inc/UT3HDR.h`, `Source/Engine/Src/UT3HDR.cpp`, `UT3PostFXHDR.cpp`; in the OpenGL renderer
`Source/UT3GLDrv/Src/UT3GLPresent.cpp` and `UT3GLPresentVulkan.cpp`.

- **Off switches.** `-DUT3_WITH_HDR=OFF` builds none of it (it needs `UT3_WITH_POSTFX`);
  `-DUT3_WITH_VULKAN_PRESENT=OFF` builds it without the Vulkan presenter, for a platform that has no Vulkan. With
  `[HDR] Enabled=False`, the default, a frame takes the path it always took: an 8-bit back buffer, OpenGL's own
  window, no Vulkan library loaded, SDL's video driver as ever.
- **No retail shader is changed**, and no script. The values are ini values; the menu entries are ini sections.

## Settings

`[HDR]` in the engine ini:

| Key | Default | |
|---|---|---|
| `Enabled` | False | HDR output; takes effect at the next start (the kind of window depends on it) |
| `MaxBrightness` | 1000 | the display's peak in nits: highlights are rolled off to it and nothing leaves brighter |
| `PaperWhite` | 203 | nits of white in the menus and the HUD, and of a white wall in the scene |
| `Output` | Auto | `HDR10`, `scRGB`, or `Preview` (the HDR frame on an SDR window, cut off at paper white); Auto takes what the display's surface offers, HDR10 first |
| `RollOffStart`, `HighlightHue` | 1, 0.5 | tuning: where highlights begin to roll off to the peak, in multiples of paper white; how far a rolled off highlight keeps its hue (1) or goes towards white as a clipped one does (0) |

There is no separate brightness for the HUD (it shares the frame's buffer, below), no black level and no wider
gamut: the game's colours are BT.709's, carried in the HDR container.

Console: `HDR <on> <max nits> <paper white nits>` (`-` keeps a value); alone it prints the line, how the frame
leaves and, when that is not HDR, why. `HDR PATTERN [0|1]` (alone: on or off) shows the test pattern (below).
`HDR TUNE <roll-off start> <highlight hue>`; `HDR OUTPUT <name>`; `HDR DUMP [<frames from now>]` writes a frame's
floating point pictures (below). `-HDR`, `-NOHDR` and `-HDROUTPUT=<name>` set a run without saving.

Menu (Video page, after Brightness, `Engine/Config/BaseGame.ini`, Registry fields `HDR_Enabled`,
`HDR_MaxBrightness`, `HDR_PaperWhite`, `HDR_Pattern`): HDR Output, HDR Max Brightness (300 to 4000), HDR Paper White
(80 to 400), HDR Test Pattern. Each entry writes its value as it changes (`PostFXPublishWidgetValue`); a check box
writes the localized words of `GTrue` and `GFalse`, which the data store reads as 1 and 0.

**The test pattern** (`HDRSetPattern`, `HDRDrawPatternOverlay`; never saved). While the frame is HDR, a dim panel over
the frame's left half: the options page keeps its sliders in the right half, in sight and in reach of the arrow
keys and the mouse, and the pattern follows them as they move. The canvas draws the panel and its text (the engine's
`MediumFont`, a line 2.8% of the frame's height, narrowed to fit), the encode pass its light parts:

| Part | Shows | Text |
|---|---|---|
| A bar | paper white to `MaxBrightness`, left to right, in even steps of PQ's signal; a display whose peak is lower shows its end flat | Lower Max Brightness until the bar brightens all the way to its end. |
| Two boxes | the strongest signal (10000 nits), which a display shows at its own peak, and in it a box at `MaxBrightness`, lost in the outer one when the setting is at the display's peak or above | Raise Max Brightness until the inner box just disappears. |
| Two patches, where the platform gives the desktop's white (Linux: the compositor's reference white of its HDR output) | paper white beside the desktop's white | Set Paper White so the two whites match, or to taste. |
| | on a page, the game's white is the page's white (the encode pass puts paper white at 1.0), so Paper White sets nothing but the headroom; the picture's nits are true with Paper White at the browser's SDR white, which `chrome://gpu` gives as "SDR white level in nits" | Paper White: the SDR white level in chrome://gpu. |
| | elsewhere (Windows, Android: no desktop white is asked for) | Paper White: to taste. |

A line with both values and `Esc / Enter: close` end it. The menu's entry shows the pattern while it is ticked and on
screen: another page, Back or the menu closing turns it off (`PostFXTickMenuPattern`, once a frame). Esc and Enter
(a pad's A and B) close it from wherever it was opened, unless the console is open; that key and its release reach
neither the menus nor the game (`UGameViewportClient::InputKey`). The entry is greyed out unless the frame is HDR.

**Whether the display shows HDR.** The menu greys the three entries out when the display says it shows no HDR, unless
HDR is on (so that it can be turned off); `HDR` prints the answer as "the display: ...". The renderer asks
(`GHDRDisplayQuery`, `UT3GLPresent.cpp`), anew each time a page is built:

| Where | Asked of | HDR when |
|---|---|---|
| Windows | DXGI (`UT3GLHDRDisplayDXGI.cpp`): the output of the game window's monitor | `IDXGIOutput6::GetDesc1` gives the BT.2020 PQ colour space, which it does while Windows' "Use HDR" is on; the peak is DXGI's `MaxLuminance` |
| Linux | the Wayland compositor that `WAYLAND_DISPLAY` names (`UT3GLHDRDisplayWayland.cpp`), through libwayland-client opened at run time: `wp_color_manager_v1`, each output's image description | an output is described with the PQ or HLG transfer function, and the compositor takes parametric PQ or linear windows. Not a peak above the reference white: KDE gives an SDR display turned down that headroom too. An X11 session: never |
| a page | the browser | WebGL has `drawingBufferStorage` and `drawingBufferToneMapping`, and `(dynamic-range: high)` matches |
| Android | `Display.getHdrCapabilities` | HDR10 is among its types |
| elsewhere, or no answer | | the entries stay usable |

On this machine the KDE desktop answers "gamma 2.2, white 63, peak 200 nits": not HDR. No HDR output was available
to see a yes (KDE's virtual output is HDR-incapable).

## The frame while HDR is on

1. **The back buffer is a floating point one** (`GL_RGBA16F`) and holds what it holds otherwise: colours encoded
   with the display's gamma, 1.0 the paper white. Retail's passes after the post-processing (the HUD, the menus,
   subtitles, movies) draw on it with their own shaders, unchanged, and look as they do in SDR.
2. **Only the port's post-processing writes above 1.0.** Each tone mapper has an HDR function
   (`PostFXToneMapHDR`, `Engine/Shaders/PostFXToneMap*.usf`): the same picture up to paper white, what is brighter
   going on above it, rolled off to the peak. Legacy is retail's grading without its clamp; Natural's shoulder
   ends at the peak. The uber pass (`UT3PostFXBlend.cpp`) draws with it whenever the frame is an HDR one, whatever
   else `[PostFX]` says.
3. **HDR is per render target**: only a game viewport's back buffer (`HDRIsOutputTarget`). Scene captures,
   render-to-texture targets and the editor are drawn as ever.
4. **When another effect or an upscale follows the uber pass** (motion blur, a screen percentage below 100), the
   tone mapped frame stays in the floating point scene colour, linear; the copy to the view's target has a shader
   of its own (`PostFXHDRCopyPixelShader.usf`, `PostFXFinishHDRViewTarget`) in place of retail's, which cuts off
   at 1. That shader also rolls off a scene no uber pass drew (bloom and depth of field both off).
5. **The Gamma setting** changes the picture as it does on an SDR display (the buffer is decoded with 2.2,
   `HDR_DISPLAY_GAMMA`); the peak is corrected for it and stays at `MaxBrightness`.
6. **The encode pass** (`DrawHDREncodeQuad`, plain GLSL in the renderer) shows the buffer: decoded, paper white at
   its nits, nothing above the peak, then HDR10 (BT.2020 primaries, PQ, ten bits), scRGB (linear, 1.0 = 80 nits)
   or a page's extended sRGB (the colours as they were up to the page's white, sRGB's curve carried on above). It
   also fits the frame in the window and turns it over, once.
7. Screen shots and `-dumpmovie` frames of an HDR frame are cut off at paper white.

Known and not designed away: the HUD's additive elements no longer stop at 1.0 where they overlap, so two whites
on top of each other are brighter than paper white.

## How the frame reaches the display

| Where | How | Needs |
|---|---|---|
| Linux, Wayland | a Vulkan swap chain with the HDR10 or scRGB colour space (`UT3GLPresentVulkan.cpp`) | a compositor with `wp_color_management_v1` and HDR on (KDE Plasma 6, GNOME 50, Sway 1.12); Mesa 25.1 or newer, or NVIDIA 595 or newer (610 advised) |
| Linux, X11 | none, except where a Vulkan layer gives an X surface HDR (gamescope) | |
| Windows | the same swap chain | HDR switched on in Windows |
| a page | WebGL's `drawingBufferStorage(RGBA16F)` and `drawingBufferToneMapping({mode: "extended"})` | Chrome with "Experimental Web Platform features" on (156 has it so; no browser has it by default), and a display the browser calls HDR |
| Android | the window's own surface, ten bits (HDR10) or half floats (scRGB), told its dataspace and light levels (`ANativeWindow`; `android.md`, "HDR output") | a display Android calls HDR10, and EGL's `EGL_EXT_gl_colorspace_bt2020_pq` (or `_scrgb_linear` with `EGL_EXT_pixel_format_float`); Android 9 for the dataspace, 10 for the light levels |

**The presenter.** OpenGL has no HDR window surface on Linux or Windows. The renderer stays OpenGL; with HDR output
on, a probe before the first window (a hidden Vulkan window) looks for a device that shows the output on this
display. When there is one, the game's window is made a Vulkan window, the OpenGL context stays with the renderer's
hidden window, the encode pass draws into a texture, and the presenter copies its pixels to the swap chain's image
(a read-back a frame). When there is none (no library, no device, no HDR colour space) the reason is logged and
shown by `HDR`, and the run is on OpenGL's window and the video driver it would have had. The library is loaded
through SDL (`SDL_Vulkan_LoadLibrary`); nothing of Vulkan is linked, and the headers are vendored
(`Thirdparty/Vulkan-Headers`, `tools/dev/vendor-vulkan-headers.sh`).

- On a Wayland desktop the presenter needs SDL's Wayland driver: it is asked for first when HDR output is on,
  unless `SDL_VIDEODRIVER` names one.
- A software Vulkan device (lavapipe) is taken only by name: `-VKDEVICE=<part of its name>`.
- `-HDROUTPUT=Preview -VKPRESENT` runs the presenter on an SDR surface: everything but the HDR colour space, on
  any display.
- The swap chain follows the window's size and the vertical sync setting; with HDR10 it tells the display the
  peak and the frame's light levels (`VK_EXT_hdr_metadata`).

**A page.** The engine asks the page's main thread whether `WebGL2RenderingContext` has the two calls and whether
`(dynamic-range: high)` matches (`-HDRFORCE` skips the display's answer), makes its context with an alpha channel
(a browser gives a floating point drawing buffer to no other), and sets the drawing buffer when the context is made
and again when a resize took it away. A page cannot learn the display's nits: 1.0 is the browser's SDR white, and
`MaxBrightness / PaperWhite` is the headroom used. Every level the test pattern draws is shown at its nits times the
browser's SDR white over Paper White, and the browser shows nothing above its HDR relative maximum luminance (both in
`chrome://gpu`): with Paper White below that white, Max Brightness's lowest setting can already be past the display's
peak, and then no setting changes what the pattern shows. Presenting through a WebGPU canvas, which Chrome ships
with HDR, is not possible from WebGL: `copyExternalImageToTexture` refuses a floating point WebGL canvas (measured
in Chromium 148 and 156).

## Checks

- `HDR DUMP` writes `ScreenShots/HDRDump<n>-back.pfm` (the back buffer) and `-preview`, `-hdr10`, `-scrgb`,
  `-extsrgb.pfm` (what the encode pass makes of it for each output). `tools/dev/hdrcheck.py <base>` checks every
  encoding against the formulas, and with `--pattern` the test pattern's nits (`--desktop-white` where it shows the
  patches); `--view <png> --display-peak <nits>` writes the extended sRGB picture as a display of that peak would show
  it. A page keeps the files in its memory: a dump of a 5120x2880 frame (five files of 177 MB) stops the engine at
  its fourth; 1920x1080 (25 MB each) does not.
- With HDR off the pinned frame is the frame of a build without the feature; no Vulkan library is loaded.
- `Output=Preview` shows the HDR pipeline on any display: below paper white the frame is the SDR frame.
- On a desktop without an HDR display, `-HDR -VKDEVICE=llvmpipe` on a Wayland session with Mesa's software Vulkan
  driver gives an HDR10 swap chain that the compositor maps to the display: with the peak and paper white at the
  compositor's reference white the screen shows the SDR picture.
