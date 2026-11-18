# Performance: what was measured, what was done, what is still to be had

One list for every optimisation found, on any renderer or in the page, so that none is lost between rounds of
work. A row moves from "Leads" to "Done" with the number it gave, or to "Tried, not kept" with the number that
decided it (an optimisation is kept only when a measurement shows a gain). The measurements are the page's unless
a row says otherwise: headless Chromium (ANGLE on Vulkan), Quadro P620, 1280x720, frames as fast as they come
(`tools/web/page-bench.sh`, or the recorded demo `demoplay benchdeck?timedemo`, which plays the same 1,390 frames
every time; a live bot match is no measure: the same build gave 63 and 214 fps in two runs).

## Where the two web renderers stand

| Scene (DM-Deck) | UT3GL (WebGL 2, highest level) | SimpleGL (WebGL 1) before this round | SimpleGL now |
|---|---|---|---|
| A spectator's pinned view, nobody playing | 113 fps | 68 fps | 108 fps |
| The same view at 1920x1080 | 68 fps | 67 fps | not measured again |
| The recorded demo (eight players, every weapon fired) | 68 to 70 fps | 34.5 fps | 49.4 fps |

A caution about the absolute numbers: when these were taken the card had 1.3 of its 2 GB in use with nothing of
ours running (a state seen before on this machine, cause unknown; 350 MB is the clean one). The comparisons of
SimpleGL with itself are of work on the engine's thread and stand; UT3GL's rates, and anything at 1920x1080, may
be lower than on a clean card and are to be taken again before they are quoted.

SimpleGL does not change with the picture's size: it is limited by the engine's thread, not by the graphics card.
It is still slower than UT3GL in a busy scene although it draws with far simpler shaders, for the first reason
under "Leads".

## Done

| What | Where it applies | Gain |
|---|---|---|
| Vertex array objects by extension in an OpenGL ES 2 session (`OES_vertex_array_object`): without them every draw bound every buffer and set every attribute again (15% of the frame in `bindBuffer` and `vertexAttribPointer`). `-glnovao` turns them off | SimpleGL (UT3GL has them in its own session) | with the next row: pinned view 68 to 100 fps |
| No questions to the context during a copy: the copy quad of a session without a blit asked which of four states were on, each time (`getParameter`, 7% of the frame); the driver knows them | SimpleGL (the copy quad is that session's) | measured with the row above |
| A simple program's uniforms are set only when they differ from what it holds (the view's matrix, the light map's scale, the sky colours; the samplers and what belongs to a material once per change of binding) | SimpleGL's mobile programs | pinned view 100 to 108 fps; with the rows above the demo 34.5 to 46.2 fps |
| The binding of the draw before is tried first, saving a map look-up a draw | SimpleGL | demo 46.2 to 49.4 fps |
| A page's file layer reads a streamed package in parts, with the file's handle kept open (earlier: the whole package into memory at its first read) | the page, both renderers | `LOG.md`, "Textures that arrive while the game runs" |
| A match's character packages wait for their files without stopping the game | the page, both renderers | `LOG.md`, "The first seconds of a first visit" |

## Leads

| What was seen | Where it applies | What it might give, and what it takes |
|---|---|---|
| WebGL 1 has no occlusion queries, so SimpleGL draws everything in the view's frustum: 2,650 draws a frame in a match where the engine with queries draws some 450 to 700. The base pass is 40% of its frame | SimpleGL | the largest by far. The simple programs are GLSL ES 1.00, which a WebGL 2 context takes as well: SimpleGL could ask for WebGL 2 where the browser has it (queries, and vertex arrays and instancing without extensions) and keep WebGL 1 as the fallback. A decision about what SimpleGL is, not only a change |
| The engine still runs the passes whose draws an OpenGL ES 2 session drops: the depth-only pass (1,400 draws a frame on DM-Deck), each dynamic light's pass, shadow depths. Each dropped draw has had its shaders and parameters set | SimpleGL | not measured apart. A renderer's flag like `GRHINoLightPasses` that makes the scene renderer skip those passes |
| Occlusion queries cost the browser's side a tenth of the frame: `getQueryParameter` 5.7%, `endQuery` 4.7%, `beginQuery` 2.3% of the demo's frames | UT3GL | fewer queries (none for what is near or small, or every other frame for what was visible), results asked for less often. Known since "Where a frame went in the browser" |
| `getProgramParameter` 2.3% of the frame: the link status of programs still linking is asked every frame | UT3GL | ask a few a frame, or only the ones a draw is waiting for |
| Emscripten checks its views of the heap on every call that passes a pointer (`growMemViews`, 1.9%), because the memory can grow and is shared | both, and every call with a pointer | a fixed memory size, or fewer such calls |
| Text is formatted every frame (`tc16vsnprintf`, 0.9 to 1.2%) | both | find the caller (a HUD or statistics string made whether shown or not) |
| `FSceneRenderer::InitViews` 5 to 6% by itself (visibility of every primitive) | both | not looked into |
| A simple renderer's written programs (particles, terrain, trees) set every uniform on every draw, and each call looks its location up (`webglGetUniformLocation`, 1%) | SimpleGL | the comparison the mobile programs now make, per uniform |
| UT3GL sends the whole register array of a stage whenever one register changed (`uniform4fv`, 1.5%) | UT3GL | only the range that changed; small |
| Reads of streamed textures and packages are on the engine's thread (`callSync`, 2.5 to 3.4% during the demo; more in a level's first seconds) | the page, both | an IO thread, which needs the page's file layer to serve a second reader |
| The page's cache thread flushes each stored package (30 to 195 ms), and a read that arrives then waits | the page, a first visit | reads served by another thread than the one that writes |
| Shader programs linked at their first draw are 30% of a first visit's slow frames, `UObject::LoadConfig` of what a match spawns 13% | UT3GL (links), both (config) | the shipped pair list covers more; config values read once per class |

## Tried, not kept

Nothing in this round. (Earlier rounds' are in `LOG.md`: search for "not kept".)
