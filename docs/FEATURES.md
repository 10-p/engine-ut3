# The port's features and how to try them

A short guide to what this engine adds to Unreal Tournament 3 and the commands that drive it. Every feature is in
every build (Linux, Windows, the page, Android); nothing here needs a special build. The longer documents are named
at each heading.

## The page

`tools/web/page-assemble.sh auto` after the web builds, then `tools/web/page-serve.sh` (HTTPS, every interface,
port 8095): `https://<this machine's address>:8095/`. The certificate is a development one, so a browser asks once.
The page carries this guide as `https://<address>:8095/FEATURES.txt`.

In the launcher:

| Field | Use |
|---|---|
| Map | a map name (`DM-Deck`); empty is the game's own menu |
| Travel options | the URL's options, no spaces: `NumPlay=1?QuickStart=1` (alone, the match starts at once) |
| Advanced, Engine launch options | command-line switches: `-UFRONTLOG -ini:Engine:[PostFX]:SoftBloom=False` |
| Advanced, Video renderer | UT3GL (the full renderer), SimpleGL (weak graphics), Null |

The log is the browser's console (F12). "Engine built <time>" there says which build the browser really ran.

## The console

`~` opens the console, `Tab` a one-line prompt. Every command below is typed there.

- A command alone prints its current line and what each value means.
- `-` keeps a value; values left out are kept.
- `<command> DEFAULT` puts the values back.
- **The values are saved** (in the page: in the browser's storage), so a setting stays until it is changed back.

## Bloom, motion blur, tone mappers (`docs/porting/analysis/postfx.md`)

| Command | What it sets |
|---|---|
| `HQBLOOM <on> <strength> <threshold%> <radius%> <knee%> <map%>` | 1 the port's soft bloom, 0 the game's own. Off by default: `HQBLOOM 0 0.3 70 90 40 100`, so `HQBLOOM 1` turns it on at those values |
| `MOTIONBLUR <on> <strength> <samples>` | off by default; `MOTIONBLUR 1` turns it on at strength 7 with 16 samples. Strength 0-10 (5 is the game's: higher blurs slower movement); samples 4, 8, 12 or 16 |
| `TONEMAP <name> <values>` | `Legacy` (the game's grading, the default) or `Natural` (no clipping, softer contrast). `TONEMAP` alone lists Natural's eight values |
| `postfx` | lists every setting; `postfx set <name> <value>`, `postfx reset`, `postfx enable 0` (retail's post-processing only) |

Examples:

```
HQBLOOM 1 0.5 200 50        half the glow, only from twice white, a little wider
HQBLOOM 1 2.5 40 90         a strong, wide glow
HQBLOOM 0                   the game's own bloom, to compare
MOTIONBLUR 1 7 12           on, stronger than the game's, 12 samples
TONEMAP Natural 1.2 - 0.7   Natural with exposure 1.2 and the shoulder starting at 0.7
TONEMAP Legacy
```

Menu: Settings, Video, Advanced. Motion Blur Strength and Samples follow the game's Motion Blur check box; Soft Bloom
and its Strength, Threshold and Radius follow "Enable High Quality Bloom" (the game's own option of that name, not
this one). They apply as they are moved; the page's Accept and Back do not change them. The tone mapper is chosen
only with `TONEMAP`: the default is `Legacy`, the game's own grading, and the Post Processing list keeps the game's
four looks.

## Character shadows (`docs/porting/LOG.md`, "A character's shadow fanned out...")

The game casts a character's shadow from a light one step away, so a sun's shadow fans out. Here the shadow light
is as far as the lights it stands for.

```
SHADOWLIGHT 0               the game's own
SHADOWLIGHT 1 32            the lights' own distance, at most 32 radii away (the default)
SHADOWLIGHT LOG 60          logs every shadow light made in the next 60 frames
```

Best seen outdoors (VCTF-Sandstorm, WAR-Torlan) with the shadow on the ground, switching between 0 and 1.

## Field of view on wide windows (`Source/Engine/Inc/AutoFov.h`)

A window wider than 4:3 keeps the height a 4:3 view shows and gains width; the gun is widened with the world, so
its beams and flashes stay on it. Resize the window or the browser to see it follow.

```
AUTOFOV 0                   the game's own (zoomed in on a wide window)
AUTOFOV 2                   Adaptive, the default (1 is Hor+ on narrow windows too)
```

`AUTOFOV` is for the session; `-ini:Engine:[ufront.AutoFOV]:AutoFOV=0` sets it for a run. With `-UFRONTLOG` the log
has `[AutoFOV] viewport=...` and `[AutoFOV] weapon ...` lines with the angles drawn.

foxMod's controllers draw their own Hor+ (`OwnFovControllers`); `OwnFovRefresh=UpdateSplitscreenTweaks` has them work
it out again when the window changes size, split screen included.

## Split screen and pads (`Source/SDL2Drv/Src/SDL2Pads.cpp`)

foxMod's split screen: a match with its "Splitscreen / Controller / FOV" mutator, then Settings → Player →
"Splitscreen Players" (1 to 3). Player N is pad port N − 1; port 0 is player one's with the keyboard and mouse.

```
-ini:Engine:[SDL2Drv.SDL2Client]:PadsStartAtPlayerTwo=True    pads take ports 1-3: the keyboard and mouse alone are player one
```

With it, a pad whose port has no player drives the menus as player one's input.

## HDR output (`docs/porting/analysis/hdr.md`)

Off by default. It needs an HDR display with HDR switched on; in a browser also Chrome with "Experimental Web
Platform features" on (`chrome://flags`).

Menu: Settings, Video: HDR Output, HDR Max Brightness and HDR Paper White, after Brightness. They are greyed out
when the display says it shows no HDR (unless HDR is already on, so that it can be turned off). The game asks:

| Where | What it asks |
|---|---|
| Windows | DXGI: whether Windows has "Use HDR" on for the monitor of the game's window |
| Linux | the Wayland compositor's colour management: whether an output is in HDR mode (PQ or HLG). An X11 session has none |
| a page | the browser: WebGL's HDR drawing buffer, and `dynamic-range: high` for the display |
| Android | the display's HDR capabilities (HDR10) |
| elsewhere, or when it cannot tell | nothing: the entries stay usable |

HDR Output applies at the next start: close the game (in a browser, reload the page) and start it again.

```
HDR 1 1000 203              on from the next start, display peak 1000 nits, paper white 203 nits
HDR                         prints the state, why the frame is not HDR, and what the display says ("the display: ...",
                            with its peak where the platform gives one)
HDR PATTERN                 shows or hides a calibration picture (only while the frame is HDR): a grey field,
                            white bars, a bright box. Raise the peak (HDR - <nits>) until the inner box stops getting
                            brighter than the ring around it
HDR 0
```

`-HDR` and `-NOHDR` in the launch options set one run without saving.

## Performance

```
FPSLOG 5                    a frame-rate line in the log every 5 seconds (0 stops it)
demoplay benchdeck?timedemo plays the recorded DM-Deck demo as fast as frames come and logs the result
stat fps                    the game's own counter
```

Quality: the launch option `-CompatScale=<1..5>` picks one of the game's five levels (5, the best, is the default).

## Test commands (`docs/CHEAT-COMMANDS.md`)

```
WHEREAMI                              prints position and view
TELEPORT 1408 1536 -752.8 37052 0     puts the player exactly there
AFTER 1.5 TELEPORT ...                runs a command after that many seconds of game time (for -exec files)
```

`-ini:<File>:[<Section>]:<Key>=<Value>` sets any ini value for a run. `Map?NumPlay=1` is a match without bots,
`Map?SpectatorOnly=1?NumPlay=0` a free camera.

## Total conversions (`docs/porting/LOG.md`, "Total conversions")

`-mod=../<folder> -solomod` runs the total conversion in that folder beside `UTGame`, as retail 2.1 does
(`UT3.exe -mod=..\<folder> -solomod`): its inis, text, packages, movies, local shader cache and splash come from its
folder, and `-solomod` keeps the menus to what its inis register. The game folder carries two, cooked by
`tools/cook.py` (`tools/README.md`, "Total conversions"):

| Conversion | Switches |
|---|---|
| Renegade X beta 0.55 | `-mod=../Renegade -solomod` |
| The Haunted 3.0 | `-mod=../HauntedGame -solomod` |

A conversion's `DefaultEngine.ini` is based on the game's, so it runs on the folder's settings where it sets none,
foxMod's included: the folder stands for an install where foxMod went in before the conversion, and that is kept on
purpose.

## Other switches

| Switch | Effect |
|---|---|
| `-nobackgroundfiles` | the page waits for a map's textures instead of streaming them in while playing |
| `-UFRONTLOG` | the port's extra log lines |
| `-NOOCCLUSIONQUERIES` | no occlusion queries: everything in view is drawn (Safari 27 can hang in them) |
| `-ini:Engine:[PostFX]:Enabled=False` | retail's post-processing only |
| `-ini:Engine:[ufront.OpenGL]:NewProgramsPerFrame=8` | where the browser compiles shaders serially, a frame finishes at most 8 programs new to its draws: short frames after a load, things missing for a few of them (default 10000: no limit) |
| `-ini:Engine:[ufront.OpenGL]:FinishAheadMsPerFrame=4` | there, the programs linked during a load are finished 4 ms at the start of each frame (default 0: at their first draw) |
| `-ini:Engine:[ufront.OpenGL]:DrawUnderLoadingMovie=False` | the game draws nothing under the page's loading movie (default `Auto`: it draws under it where the browser compiles serially; `True`: everywhere) |
