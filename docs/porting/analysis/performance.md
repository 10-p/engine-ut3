# Performance: what was measured, what was done, what is still to be had

One list for every optimisation found, on any renderer or in the page, so that none is lost between rounds of
work. A row moves from "Leads" to "Done" with the number it gave, or to "Tried, not kept" with the number that
decided it (an optimisation is kept only when a measurement shows a gain). The measurements are the page's unless
a row says otherwise: headless Chromium (ANGLE on Vulkan), Quadro P620, 1280x720, frames as fast as they come
(`tools/web/page-bench.sh`, or the recorded demo `demoplay benchdeck?timedemo`, which plays the same 1,390 frames
every time; a live bot match is no measure: the same build gave 63 and 214 fps in two runs).

## Where the two web renderers stand

| Scene (DM-Deck) | UT3GL (WebGL 2, highest level) | SimpleGL in WebGL 1, before its tuning | SimpleGL in WebGL 1, tuned |
|---|---|---|---|
| A spectator's pinned view, nobody playing | 112 fps | 68 fps | 105 fps |
| The same view at 1920x1080 | 66 fps | 67 fps | not measured again |
| The recorded demo (eight players, every weapon fired) | 75 to 76 fps | 34.5 fps | 53 fps |

SimpleGL's columns are its WebGL 1 session, which had no occlusion queries. It runs in WebGL 2 with them now (its
GLES3 level, the default; "Done", first row, for what they give at fixed views).

The UT3GL column and the tuned SimpleGL one were taken again on a clean card (233 MiB of its 2 GB in use). When they
were first taken the card had 1.3 GB in use with nothing of ours running: the pinned view was the same then (113,
68 and 108 fps), the demo lower (68 to 70 and 49.4 fps). What held that memory was looked for process by process
(the desktop shell, the idle X server, the Claude app's graphics helper, the streaming and remote desktop servers,
the crash helpers: about 100 MiB together); 1.2 GB belonged to no process the driver lists and went with a restart
of the desktop session. `nvidia-smi --query-gpu=memory.used --format=csv` before any measurement here.

SimpleGL does not change with the picture's size: it is limited by the engine's thread, not by the graphics card.
Without occlusion queries it was slower than UT3GL in a busy scene although it draws with far simpler shaders. With
them, at the player's start on DM-Deck, VCTF-Suspense and WAR-Torlan (1920x1080), its frame costs the page's CPU
what UT3GL's does (28 to 38 ms of CPU time a frame against 31 to 38) and the graphics card half (4 to 7 ms
against 8 to 11).

## Done

| What | Where it applies | Gain |
|---|---|---|
| Occlusion queries in the simple renderer: its GLES3 level (the default) takes OpenGL ES 3.0's, and a page gives it WebGL 2 (`analysis/gles-fallback.md`, "Feature levels"; WebGL 1 had none) | SimpleGL | at 1920x1080, against its GLES2 level (no queries in a page), where the view sees far: the meshes drawn a frame fall from 4,025 to 604 in an open part of DM-Deck, 1,521 to 114 at VCTF-Suspense's start turned round, 1,029 to 312 at WAR-Torlan's start; the page's CPU time a frame from 61.7 to 38.3 ms, 34.5 to 26.0, 43.9 to 37.8, and the frame rate from 34 to 55 fps in DM-Deck's open view. Enclosed starts: no difference beyond the noise (`LOG.md`, "The simple renderer at two feature levels") |
| Vertex array objects by extension in an OpenGL ES 2 session (`OES_vertex_array_object`): without them every draw bound every buffer and set every attribute again (15% of the frame in `bindBuffer` and `vertexAttribPointer`). `-glnovao` turns them off | SimpleGL (UT3GL has them in its own session) | with the next row: pinned view 68 to 100 fps |
| No questions to the context during a copy: the copy quad of a session without a blit asked which of four states were on, each time (`getParameter`, 7% of the frame); the driver knows them | SimpleGL (the copy quad is that session's) | measured with the row above |
| A simple program's uniforms are set only when they differ from what it holds (the view's matrix, the light map's scale, the sky colours; the samplers and what belongs to a material once per change of binding) | SimpleGL's mobile programs | pinned view 100 to 108 fps; with the rows above the demo 34.5 to 46.2 fps |
| The binding of the draw before is tried first, saving a map look-up a draw | SimpleGL | demo 46.2 to 49.4 fps |
| Texture levels for a card without S3TC (ETC2, ASTC) of 128x128 and up are encoded on other threads and uploaded at a frame's end; the texture is drawn from its smaller levels meanwhile | UT3GL where it encodes (phones; `-gltranscode=etc2` elsewhere) | the Linux build through OpenGL ES, DM-Deck: 7.6 s of encoding on the engine's thread become 0.4 s (the small levels), the picture the same to the pixel. In the page on this machine the frame rate does not move: its card has no ETC2, the browser's graphics process decodes every upload in software and the engine's calls wait for it (`uniform4fv` 26% of the frame) |
| A page's file layer reads a streamed package in parts, with the file's handle kept open (earlier: the whole package into memory at its first read) | the page, both renderers | `LOG.md`, "Textures that arrive while the game runs" |
| A match's character packages wait for their files without stopping the game | the page, both renderers | `LOG.md`, "The first seconds of a first visit" |
| The page's cache thread forces a written package to disk in a moment without reads, writes in turns of 16 ms and joins a download in turns (it flushed after every write, 30 to 195 ms with the thread held) | the page, a first visit | with the next row: the frames over 60 ms in a first visit's first eight seconds from 13 (2.08 s in all) to 8 (1.22 s), in a browser window with ANGLE's OpenGL backend |
| `UObject::SaveConfig` that changes nothing in the ini writes nothing and loads nothing back (it wrote the file and reloaded the class's and every child class's defaults each time; the game saves its settings at every match's start) | every platform; a returning visit | measured with the row above; on a first visit the ini is new, the save does change it, and the reload stays (0.25 s) |
| Vertex declarations kept by their elements, as D3D9Drv's cache: the terrain's declaration made again at each change of tessellation no longer takes its vertex array objects along, each time a walk over all of them | UT3GL, maps with terrain | RR-Cx-CypressCoast, main against this, sessions in turn: a pinned view -11.4% +-1.7% of the frame, 12 bots -10.4% +-3.7% (`LOG.md`, "Vertex declarations kept by their elements") |
| `AActor::SetVolumes`, when a level begins play, leaves out a static volume whose box the actor is outside of (made once a call from the volume's BSP, `UModel::GetPointCheckInsideBox`); the rest take Epic's BSP point check, which made the brush's matrix and planes in world space at each call | every platform; maps with many volumes | RR-Cx-CypressCoast: `SetVolumes` 3.50 to 0.13 s; the page's "Finished loading level" 9.90 to 7.32 s, four pairs of loads in turns, with the next row (`LOG.md`, "Volumes set by boxes when a level begins play") |
| The async IO system has its own thread in a page, as natively, which the page's file layer serves on channels of its own (the front end's `fsreader` module): streamed textures' reads and their decompression, and async loading's reads, leave the engine's thread, and the stream-in budget that throttled them inside frames is gone | the page, both renderers | DM-Deck with four bots, a returning visit: 90% of the view's texture levels in 6.9 s after level-up against 13.9 s, 106.7 fps against 72.6 from 5 to 20 s; the level's load the same (`LOG.md`, "Texture reads on an IO thread") |
| `FArchiveAsync::Serialize` asks for a read again without a sleep when reads are inline: the read is done before `Precache` answers | the page; uncompressed packages | 707 sleeps a RR-Cx-CypressCoast load left out: about 0.1 s here, about 0.8 s on Windows, where the browser's shortest wait is a millisecond (inferred; `LOG.md`, "No sleep between two asks of an inline read") |
| A page reads the monotonic clock with `emscripten_get_now` (`appCycles`, `appSeconds`): `clock_gettime` there made two BigInts a call in script, 7,000 to 13,000 calls a second on the render worker in a match | the page | DM-Deck with bots, two fixed views, 1920x1080, no wrappers in the page: the render worker's script allocation 7.0 KB a frame to 3.7 and 1.3 KB, its young-generation collections 0.60 and 0.56 a second to 0.32 and 0.12 |

## Leads

| What was seen | Where it applies | What it might give, and what it takes |
|---|---|---|
| On SwiftShader (Chromium's software WebGL) SimpleGL in WebGL 2 ran slower than it did in WebGL 1: 1.3 and 1.4 frames a second at WAR-Torlan's start (GLES2, GLES3) against 1.8, one run an arm (`LOG.md`, "The simple renderer at two feature levels") | SimpleGL in a page without a usable GPU | not looked for. Enough runs to show it, then a profile of the GPU process at both |
| At SimpleGL's GLES2 level a page has no occlusion queries, but the engine still sets up the draws that the session then leaves out: 278 a frame at DM-Deck's start, 2,116 in its open middle, all without a material (`-simplecensus` does not tell query boxes from depth or shadow draws). At GLES3, where the boxes draw, 9 to 19 are left out. Each has had its shaders and parameters set | SimpleGL at GLES2 | not measured apart. The engine's own switch for a frame without queries (`GIgnoreAllOcclusionQueries`: the `TOGGLEOCCLUSION` command, `-NOOCCLUSIONQUERIES` for a run) where the renderer has none |
| Occlusion queries show as a tenth of the frame in the browser's calls (`getQueryParameter` 5.7%, `endQuery` 4.7%, `beginQuery` 2.3% of the demo's frames): 400 group queries and 300 to 500 single ones a frame | UT3GL | expected, not ours: the renderer issues the queries Epic's does on Direct3D 9 (some 900 a frame on the demo; four WebGL calls each, begin, end, "available?" and the result), and in a browser each call costs about 0.4 us (the binding, validation, the command buffer; Chromium also posts a task for each ended query, so its result can arrive at the next turn). It is not a wait: in a profile of the demo 84% of the time in those calls lies in stretches of one sample, over thousands of calls (1.5 ms a frame). Fewer queries gave nothing measurable ("Tried, not kept"), and without them the scene draws two to thirteen times as much (SimpleGL at its two levels, "Done"). One call a query could go: once a later query of the frame is known to be done, an earlier one's "available?" is too where results complete in order, as Chromium's do; WebGL does not promise it, and a wrong guess hides a primitive that is in view. Measured off altogether (`-NOOCCLUSIONQUERIES`, 1920x1080, bots): open views a little cheaper (no queries, no occluders' depth pass), enclosed ones up to twice the draws (DM-Deck 50 to 26 fps at one spot); `LOG.md`, "Safari's endQuery deadlock" |
| `getProgramParameter` 2.3% of the demo's frames | UT3GL | looked at: it is asked once per pair at the pair's first draw (is the program that was linked ahead complete, did it link), not every frame; a play-through's one-time cost |
| Materials no cache holds are compiled during play: 2.8% of the demo's frames in `FMaterial::Compile` (which is where the frame's text formatting was) | both | BLOCKERS, "Shader compiling: open ends": compile in the background with the default material meanwhile, or ship their shaders |
| Emscripten checks its views of the heap on every call that passes a pointer (`growMemViews`, 1.9%), because the memory can grow and is shared | both, and every call with a pointer | a fixed memory size, or fewer such calls |
| `FSceneRenderer::InitViews` 5 to 6% by itself (visibility of every primitive) | both | not looked into |
| A simple renderer's written programs (particles, terrain, trees) set every uniform on every draw, and each call looks its location up (`webglGetUniformLocation`, 1%) | SimpleGL | the comparison the mobile programs now make, per uniform |
| Reads still wait for the page's cache thread while it takes downloads in (13% of a first visit's slow frames now) | the page, a first visit | reads served by another thread than the one that writes |
| The first save of a game class's config on a fresh profile reloads every child class's defaults: 0.25 s in `UObject::LoadConfig` | every platform, first start | reload only the properties that were saved |
| Shader programs asked about at their first draw: 12% of a first visit's slow frames where the browser compiles in parallel (`KHR_parallel_shader_compile`: the draw is left out meanwhile), 30% where it does not and the frame is held (headless Chromium on Vulkan) | UT3GL | the shipped pair list covers more; where the browser cannot say whether a program is ready, leave the draw out for a few frames before asking |

Still to do for phones: a store in the page for the encoded levels (kept between runs natively, `GLCache/Encoded`;
in a page they are encoded on every visit: tens to hundreds of megabytes a map), and a look at a real phone.

## Memory in the page

The browser's processes during a bot match, headless Chromium on the GPU (`tools/web/page-memory.sh` beside
`tools/web/page-boot.sh`; proportional set sizes, the peak over the run and the steady figure):

| | DM-Deck, 8 bots, first visit | DM-Deck, returning | vCTF-Sandstorm, 12 bots |
|---|---|---|---|
| the page (renderer process) | 1,290 MB peak, 920 steady | 1,480 peak, 720 steady | 1,280 peak, 1,070 steady |
| graphics process | 660 | 580 | 650 |
| browser, network, storage, zygote | 200 | 200 | 200 |
| all together, at the highest | 2,080 | 2,200 | 2,070 |

The cgroup figure the boot tool prints (3 to 4.7 GB) also counts the file cache of what the page stores and reads,
a first visit's gigabyte of packages among it: not the page's memory.

- The page's process: the engine's heap stays at its first 512 MiB on both maps (it may grow to 4 GB); the files
  kept resident for the engine are some 130 MB (the reference shader cache 48, the map 29, UTGame.u 23, the
  localisation 15). The rest is the page's 34 threads, each worker a script heap of its own, and the module's
  compiled code. While a level loads the process stands 300 to 750 MB above its steady figure (downloads joined
  and copied, packages decompressed) and comes back.
- The graphics process: 255 MB of its 580 are the shader programs linked ahead (`-noglcache`: 320 MB), the price
  of not linking at a first draw. Its allocations are the driver's (`memdump`: malloc 407 MB, the GPU's own 27).

Nothing obvious to take away without giving something up. Ideas, none done:
- Pairs linked ahead by map: the list knows which pairs were drawn, not where; a level links every known pair of
  the shaders it makes, those of other maps among them. A list per map links fewer (part of the 255 MB) at the cost
  of a hitch where a pair of another map's list is first drawn here.
- A download written to the store in its pieces instead of joined first: no second full-size copy of a large
  package while it arrives (part of a first visit's load peak).
- Fewer threads where memory is short (the texture encoders, the shader compilers): each is a script heap.

## Tried, not kept

| What | Measured | Why it gave nothing |
|---|---|---|
| Every primitive tested with approximate occlusion in a page (hidden ones in groups, seen ones only now and then), as static meshes already are | the demo with UT3GL: 69.5 fps with, 70.0 without (two runs each) | it takes 200 of some 800 queries a frame away, and the frame does not notice |
| Larger groups of hidden primitives per query (24 and 64 for the engine's 8) | 70.3 fps with groups of 24, 70.0 with 8; 71.2 and 70.9 against 69.4 in the first pair of runs | 400 group queries a frame become 100 and the rate stays within the runs' spread of one in a hundred. The query calls' share of the profile (12.7%) is not paid per query |
| Only the changed range of a stage's register array sent (a diagnostic build's switch; 47 to 54% fewer uniform bytes) | RR-Cx-CypressCoast, a pinned view, adjacent 3-s windows with and without: -0.6% +-4.8% and -2.5% +-4.0% of the frame | the bytes are cheap: the graphics process pays per command and per draw |
| Calls that change nothing left out by a shadow of the context (a diagnostic build): uniform uploads equal to what the program holds, texture and sampler binds, fixed-function state, buffer and framebuffer binds | the same pairs, each kind alone: uniforms -2.0% +-3.4%, texture and sampler binds +0.3% +-4.1%, state -2.2% +-2.8%; all of them together -2.6 to -5.4% over five sessions, the graphics process's thread -2 to -6% | none measurable alone; together a few percent, for a layer over every call |

(Earlier rounds' are in `LOG.md`: search for "not kept".)
