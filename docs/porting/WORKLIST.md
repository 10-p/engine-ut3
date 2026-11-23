# Work list

The owner's answers to the numbered list of pending things, and what follows from each. Order of work: every
question is answered first (the "Answer" lines), then the work starts. A line is edited as its item moves:
`open`, `doing`, `done`, `parked` (the owner's word), `dropped`, `waits` (on the owner).

Kinds: **Q** a question the owner asked that needs an answer, **W** work, **P** parked or dropped.

| # | Item | Owner's answer (short) | Kind | What is done about it | State |
|---|---|---|---|---|---|
| 1 | Vehicle feel | Hoverboards swing and fling until the rider hits the ground, sometimes fatally; bots stop using them. Fixes must be generic (a general damping fault is suspected). A/B at the level of function calls with arguments, as the Karma work did. Is the 2.7.3 SDK usable; can the Windows original be used for the tests? | Q+W | Answer below. Function-level A/B harness, then the damping fault, then the hoverboard. Done: `tools/dev/physcall` (single calls against the 2.7.3 library, 91 cases) and its probes; joint drives, joint dominance and wheel suspension now follow the library; the board is ridden by script on both builds (`phystest/hoverboard.txt`) and agrees within 2 %. The tire is done too: both friction models are rows of the solver read from the library (physcall `tire`, 169 cases; `analysis/physx-layer.md`), and Goliath, SPMA, Scorpion, Hellbender and Manta follow the reference wheel for wheel until they strike something. The slerp drive (the one that pulls ragdoll bones to a pose) has its own rows as the library's; skin widths are in (shapes rest inside each other as on PhysX 2: every hull was up to 2.5 units fatter); a hover vehicle's suspension no longer pushes a rising body on. Open: with 11. **Done, 18 Nov:** the crash under bots (`check(!Force.ContainsNaN())` in `UTHoverBoard.cpp`) and WAR-Islander's "outside the world bounds" lines had one cause, and it was not the boards: a volume whose brush is one flat polygon got a hull without a volume, which the physics library makes into a slab across the whole map, and every vehicle made inside it was thrown out at thousands of units a second (the real 2.7.3 library does exactly the same with such a slab). Epic's source from 2009 on discards such a hull, and retail's maps hold none for these brushes; the check is in now (LOG.md, "A flat brush that became a slab across the map"). VCTF-CBP3-InDust three times 200 s and WAR-Islander five times: no body out of bounds, no stop, no warning. **Done, 19 Nov:** certified (`tools/dev/certify-physics.py`: single calls on the retail game's PhysX 2.7.3, the vehicles driven by the player, a ragdoll, deaths, debris and the levels' props); what PhysX 3.4 does otherwise is recorded with its measured size (`analysis/physics-closing.md`, `analysis/physx-layer.md`). | done |
| 2 | Crashes gone? | Still testing. | P | Nothing until the owner reports. | waits |
| 3 | SpeedTree licence | Dropped: nor is UE3 itself. | P | Item removed from the open list. | dropped |
| 4 | Linux editor windows | Open them and work them a little: clicks, dialogs. | W | Kismet, material editor, property windows, UI editor, generic browser actions. Done: Kismet (it crashed on opening: fixed; draws DM-Deck's sequences), the menus, Actor Properties with its categories, the generic browser's tabs and package tree. Open: the material editor, the UI editor, editing a value, Kismet edits. **Done, 16 Nov:** the material editor (opened from the browser, a check box and a number edited), the UI editor (MidGameMenu opened, a widget selected), Kismet edits (a node added from the canvas menu, Ctrl+Z); on the way, double clicks in the editor, two crashes while a window is made and a dropped click (LOG.md, "UnrealEd on Linux"). Not walked yet, for later: the static mesh, AnimSet, sound cue, PhAT and Matinee editors. | done |
| 5 | Linux editor quirks | Use the Windows version to learn the original behaviour. Second monitor and GTK feature tests later. | Q+W | Compare with the Windows editor under wine; fix what differs. The command box keeping its text is Epic's behaviour. Open: a clicked view keeps the keyboard on Windows; on Linux keys reach a view only under the pointer (the X server sends keys to the window under the pointer inside the toolkit's window): needs the toolkit's key events passed on to the view that was clicked. Not small: giving the clicked view the X focus takes it from the toolkit, whose text boxes then get no keys; the toolkit's own key events have to be handed to the view. With the editor work (4, 10). **Done, 16 Nov:** a mouse button in a view gives it the keyboard until a window of the toolkit is clicked, which takes it back (LOG.md, "UnrealEd on Linux"); checked on the private X server: the clicked perspective view moves with the arrow keys while the pointer is over the top view, and a click in the command box types there. Not done (deferred with the second monitor): GTK feature tests. | done |
| 6 | Simple tier | Finish it. Ideally all shaders are simple and OpenGL ES 2 is enough: or does ES 3 stay required anyway? | Q+W | Second answer: a separate driver. Three renderers: D3D9, UT3GL (OpenGL ES 3, translated shaders), SimpleGL (OpenGL ES 2 / WebGL 1, Epic's mobile shaders only), as XOpenGL and NOpenGLES stand beside each other in engine-ut99. Done: `Source/SimpleGLDrv`, chosen by `-SIMPLEGLRENDERER`; its session is OpenGL ES 2 / WebGL 1 and no translated shader runs there. Static and skeletal meshes, BSP, translucent materials with Epic's mobile pair; particles, the canvas and the frame's last copy with programs written for it. A bot match on DM-Deck and the front end's menu draw in headless Chromium's WebGL 1, on the machine's GPU and on Mesa (`analysis/gles-fallback.md`, "The OpenGL ES 2 session"). Terrain (its layers blended by their weight maps, light-mapped), SpeedTree trees and instanced foliage have programs too: WAR-Torlan draws in WebGL 1. Left out on purpose for now (owner, 18 Nov): what has no base texture, height fog, post-process, dynamic lights. Measured in the page (`analysis/performance.md`): the recorded demo at 49 fps against UT3GL's 68, a pinned view at 108 against 113; before four cheap fixes (vertex array objects, no state queries, uniforms only when changed, the last binding tried first) it was 34.5 and 68. What keeps it slower is that WebGL 1 has no occlusion queries. **Owner, 18 Nov: parked.** Open when taken up again: decals, and the leads in that file. `-gles3` gives the earlier mixed renderer. | parked |
| 7 | Web page | Assemble and serve on all interfaces. All front end work on a branch, never merged to master. | W | Reassemble, serve, re-run tier and AutoFOV in a browser. Served over HTTPS on all interfaces, port 8095, from `frontend/serve-web-ut3`. | done |
| 8 | AutoFOV in the front end | Do exactly what the other engines do. | W | Copy the other targets. The shared AutoFOV tests are registered for ut3 and pass (4:3 unchanged, 24:9 widens to 126.87, the off switch). | done |
| 9 | Web crash reports | Nobody else has used it: serve it and see. | W | Covered by 7. | done |
| 10 | Web editor | Do it, last. | W | After everything else. **Owner, 16 Nov:** still last. Done so far (17 Nov): it runs in the game's page on the WebAssembly port of wxWidgets 3.1.5 (`wasm-ed`, the launcher's "launch the editor" link, `?editor=1`): menus, modal dialogs, the file dialog, a map opened and drawn in the perspective view, which takes the mouse. **Owner, 17 Nov:** the end goal is to make a map, save it, and find and start it from the map list of a new tab; the editor's Play opens the game in a new tab that starts the map, and a refresh of that tab plays it as saved. Done: Play saves the map (Save As for a new one) in the folder the page keeps, opens one tab of its own that launches the map, a reload plays it again, and a new tab lists it among the maps (the front end's `ut3-wasm-editor.spec.js`). Done too: every view draws (the views share the page's one canvas, clipped to what of them the toolkit's windows leave in view), wireframe draws as lines on WebGL, menus close before the dialog they open, context menus work, the Generic Browser's trail is gone. Open: the Generic Browser's background texture in a page, speed, memory (`docs/porting/analysis/editor.md`, "The web"). **Owner, 18 Nov:** left where it is: "a fun experiment, but one that is not really scalable nor usable". | parked |
| 11 | Tank turn and the rest of physics | Needs the proper A/B of 1. "What are you asking here?" | Q | Nothing was asked: it is work under 1. The tank's turn waits for the tire law. **Owner, 15 Nov:** "The manta tilts too much when turning and the other vehicles seem to rotate too much. As if the force to prevent them from capsizing or turning over is not getting applied." First suspect: the stay-upright constraint (`RB_StayUprightSetup`: a D6 joint whose swing limits are soft, with `StayUprightStiffness` and `StayUprightDamping`), since soft joint limits are the part of the 2.7.3 comparison not done yet; then `UprightLiftStrength`/`UprightTorqueStrength` of the vehicles. Measure the soft limit's law call by call first (physcall), then check the Manta's roll in a scripted turn on both builds. **Done, 15 Nov:** the 2.7.3 library's limit law is measured and in the layer (physcall `limit` and `upright`: 24 cases equal); the Manta's pitch under thrust equals the reference. **Done, 15 Nov:** the tire law (1): the Goliath turns on the spot at the reference's rate (heading -8,812 against -8,785 after two seconds; it was 2.25 times too fast), its wheels equal the reference's to three digits while it drives and turns, the Manta's roll kick is within 5 % and its yaw kick is stopped at once. A hull striking a wall: PhysX 2.7 answers as PhysX 3.4's older contact generator does, which the layer now uses (physcall `strike`); the Goliath's whole drive is within 8 units of the reference. Every vehicle now has a script and a reference record (`tools/dev/phystest`): the flying ones stay within 12 to 54 units over 4,000 of flight, Viper, Manta, Nemesis, Paladin and Scavenger within 13 to 64 until they clip something. **Done, 18 Nov:** the Leviathan "resting 11 units low" was the test, not the vehicle: beside vCTF-Sandstorm's factory it stood on the factory's Viper, in the ground or in blocking volumes (it is 1,100 units across), and both builds threw it. On its own factory's pad (WAR-Torlan_Leviathan) both rest at the same height. Found on the way and now as on PhysX 2.7.3 (physcall `surface`, `mass`, `sleep`, 512 cases in all): hulls grown by the skin width, a capsule's mass, which calls keep a body awake (a hover vehicle no longer dozes off while it settles; a parked car now sleeps, which it never did: every parked vehicle cost its rays every frame), a body coming down on the end of its suspension (LOG.md, "Sleeping bodies, grown hulls, and a Leviathan that was tested in the wrong place"). Left: the Leviathan pulls away faster than the reference (243 against 190 units a second after 1.3 s) and tops out 5 % higher, not explained yet (at the level of single calls a body like it is 24 % slower on the layer); the Nightshade and the Darkwalker part from the reference where they run onto a platform's edge at 700 units a second (a wheel meeting a ledge is as PhysX 2.7's now, physcall `ledge`, which brought the Goliath, Nemesis, Manta, Cicada and Raptor closer; the hull on the edge is not compared yet); ragdolls as a whole. **Done, 19 Nov:** certified (`tools/dev/certify-physics.py`: single calls on the retail game's PhysX 2.7.3, the vehicles driven by the player, a ragdoll, deaths, debris and the levels' props); what PhysX 3.4 does otherwise is recorded with its measured size (`analysis/physics-closing.md`, `analysis/physx-layer.md`). | done |
| 12 | PhysX 2.7.2 vs 2.7.3 | Did the 2.7.3 SDK with Linux binaries not work? | Q | Answer below. The 2.7.3 Linux library runs here and is the A/B's reference. The Windows reference runs on the retail game's own 2.7.3 DLLs (`analysis/physics-closing.md`, A1). | done |
| 13 | Double-buffered scene | What is it and why would the reference need it? | Q | Answer below. | dropped |
| 14 | Pointer lock, play in a browser | Test it or serve it locally; follow the front end template, nothing original. | W | Covered by 7, with the template's pointer lock. The page is served on all interfaces (HTTPS, port 8095); headless Chromium refuses a pointer lock, so the template's specs cannot check it, and the in-app browser needs its window on screen to take a click. Waits for a run in a browser window: the owner's, or the in-app one with the window shown. | open |
| 15 | Web memory and fetch sizes | Parked: needs more thought. | P | **Owner, 18 Nov:** whole packages in the background, the files per texture gone. Done: a level starts with the textures it carries; the engine asks the page for each texture package (`appBackgroundFileState`, the front end's `bgfile` module), the page stores them two at a time by priority, and the streaming manager reads a texture's larger levels only from a package that is on the device, a level's bytes at a time, within a share of each frame. DM-Deck from an empty cache, served locally: up 9.8 s after Start (16.7 s with every package first), all textures in 15 s later at 55 to 60 fps. `tools/web/split-mips.py`, `FindSplitMipFile` and the 1.1 GB of files are gone. The bots' character packages no longer stop the game for their download at a match's start, an evicted package comes back through the background, and no package is served compressed as a whole. At 50 Mbit/s a first visit plays 41 s after Start (190 s with every package first); for that, a character family whose packages are still arriving gives its players the default character for the match. Open: eight frames over 60 ms in a first visit's first eight seconds (the first config save, reads behind the cache thread, program links); textures for phones are encoded on other threads now, not kept between visits, and not seen on a phone yet (LOG, "Textures that arrive while the game runs", "The first seconds of a first visit"). | partly |
| 16 | Web leftovers | Finish them all. | W | Exit path, front end test spec, dependency prefetch, mouse speed under a render scale, release preset. Done: the shipping preset `wasm-perf` (the page's engine; the checked build is its debug engine). The exit line was there already. Done: dependency prefetch (the front end's `generate-deps` reads UT3 packages; a map's dependencies are its textures' own files, `tools/web/split-mips.py`, and its `_LOC_int` companion: a first match downloads 420 MB where it took 1,170), the boot precache list, and Zstandard 19 in the page's tree for the chunk-compressed packages and the textures' files (`tools/web/recompress-packages.py`; the engine reads it: 310 MB for that first match, a fifth less in the browser's cache). Mouse speed under a render scale was in the front end already. The front end's regular tests for ut3 pass with no known gap left (the language line, the player's name key and the log file's first line were the three). Open: the profile blocks nobody has written (`liveness`, `shot`, `renderConsistency`, `interactive`, `downloadFailure`, `wholeGame`); the shared layout and look rate of the other engines' pads are not asked of this one. The engine's inis survive a reload now (they were made afresh at every start in a page), and the game's own fullscreen asks the page. The HRTF switch (`[ALAudio.ALAudioDevice] UseHRTF`) and game pads are in, with the launcher-settings tests and the on-screen gamepad. **Done, 16 Nov:** the profile blocks are written and their tests pass run singly: `liveness-controls` (the level frozen with a TimeDilation under the minimum tick), `shot-aa`, `consistency[UT3GL (WebGL 2)]` (a still view of DM-Deck), `download-failure-offline`; `menu-precache` is a known gap (reaching the main menu downloads the front end map and its scene's texture mips, 222 MB beyond the 110 MB boot list: the open question of row 15); the whole download is a small game's test. On the way: the first-person weapon drawn white in a page (LOG.md). | done |
| 17 | Idle threads spin | Stop them, without breaking function or speed of what runs today. | W | The rendering thread sleeps on an event until a command is written, and the game thread on one until its fence is passed (they asked again every fraction of a millisecond). Measured on Linux with the frame rate capped at 60: the main menu takes 34 % of a processor in all where it took 40 %; the rest is drawing. The timed demo runs as fast either way (75 to 76 frames a second). `-renderpoll` gives the old waits. A page has no rendering thread. | done |
| 18 | OpenGL gaps | Were they in the D3D9 renderer? Then all go in, and work on WebGL. | Q+W | Answer below. Done: instancing (foliage draws; Torlan against the Direct3D frame). **Done, 18 Nov:** hardware-filtered shadows (a depth texture read through a shadow sampler, retail's own shaders for it). The engine's other path (its branching filter with the comparison by hand, `-NOHWPCF`) draws the same shadows; the note that it left nothing was out of date from that change on (LOG.md, "Hand-filtered shadows on OpenGL, looked at again"). | done |
| 19 | OpenGL coverage | No moving A/B. Maps without bots, WHEREAMI and TELEPORT. | W | Pinned views: vehicles, terrain, fog volumes. Done: WAR-Confrontation, a view over its walkways down into a fog volume (`tools/dev/ab-frames.sh 5 6 "WAR-Confrontation?SpectatorOnly=1?NumPlay=0"`, `BugItGo -15400 32780 2500 -3600 32768 0`, `AB_OURS=sdl-gl`): OpenGL against retail's Direct3D, 7 to 8% of pixels differ by more than 2, 91% of them on edges (the multisample patterns of the two renderers on Mesa) and the rest mostly two animated steam emitters. **Done, 18 Nov:** vehicles: the physics test drops a Goliath, a Scorpion and a Manta on the paved ground beside a factory of vCTF-Sandstorm (`tools/dev/phystest/view-vehicles.txt`, `-phystest=` on the frame tools' command line) and an exec file puts the spectator there (`BugItGo -7336 -6155 400 -5500 40435 0`): the Windows exe's OpenGL against its Direct3D 9 (`AB_OURS=sdl-gl`), 2.6 % of pixels differ by more than 2, all of them edges; the vehicles' shadows are in both (18). Retail's own exe cannot be put in that view (it has no way to make a vehicle without a match). | done |
| 20 | First-draw stall | Fine if cached for later. What was the plan to avoid it? | Q | Answer below. The pair list ships with the page and the page keeps a visitor's additions; pairs are linked during loading without waiting for the driver. **Owner, 15 Nov:** hard hitches in the browser at every new thing (firing a gun, another gun, an impact): are pairs missing? Yes: the shipped list came from still spectator views; a two-minute bot match as a player compiled 4 pairs at their first draw, and firing every weapon 40 more on one map alone. Done: the log names every such pair; `tools/dev/pairs-census.sh` grows the list from bot matches with a scripted player firing every weapon; `tools/dev/glpairs.py add` takes pairs from logs the owner sends; the shipped list reaches returning visitors through a second file (`ShippedPairs.bin`). The census ran over all 62 gameplay maps at bucket 5: 4,399 to 4,889 pairs, and three faults found and fixed on the way (a double free between the game and rendering threads on maps with a scene capture, a PhysX crash on a triangle without area, a crash report that hung in a damaged heap; `LOG.md`, "The pair census from play"). Done too: the census at bucket 1, the lowest quality (the highest, 5, had all maps), over the 57 maps it lacked: the list went from 4,901 to 4,946 pairs, 45 compiled at their first draw on 9 maps (25 on DM-OceanRelic, none on 48), every run ended cleanly; the page ships the 4,946. **Done, 18 Nov:** the census drives: the scripted player is put in the seat of each vehicle in turn (`pairs-census.sh -s driving`, phystest `ride`; 15 of the 16 vehicles and the hover board) on eight vehicle maps at buckets 5 and 1: 4,953 to 5,045 pairs, 92 that a driver would have met at their first draw; the front end, the mission map, the credits and the entry map played by themselves add none; the shadow shaders of 18 are on the list. A pair linked ahead that the browser has not finished when it is first drawn: left out until ready where the browser has `KHR_parallel_shader_compile` (done before); without the extension a browser compiles in the order of its commands and tells nothing until asked, so there the wait stays. **Owner, 15 Nov, performance:** profile and benchmark the web port; hitches from texture streaming and shader compiling; is the GPU ever the bottleneck; multi-threading; SIMD only if it measures faster; remove the 62 fps cap; report compiled pairs to telemetry; ASTC/ETC2 for phones. Done (`LOG.md`, "Where a frame went in the browser"): 30 to 60 fps (display-paced) on the test machine with 31 to 9 ms a frame; the stalls traced one by one (streaming downloads, the collector's verification pass, shader links, two debug maps); no cap by default and `FrameRateCap`; the pair summary line and the front end's `gpu`/`shader-pairs` pattern; SIMD measured, no gain, out; DXT to ASTC/ETC2. Open: encoding for phones behind the loading screen; the owner's 780M numbers. Not done, by the owner's choice (17 Nov): a rendering thread in the page. | doing |
| 21 | ES 3 / WebGL 2 gaps | Fix them: the goal is the web, WebGL first. | W | The renderer's OpenGL ES 3 session (`-gles` natively, WebGL 2 in a page) draws DM-Deck's held view to the pixel of the desktop OpenGL one. What ES 3 has only by extension now has a fallback or a warning (16-bit normalized targets, sRGB S3TC, float colour targets, S3TC itself by encoding again), tried with `-glwithout=`; `BLOCKERS.md` lists what is left (wireframe, hardware-filtered shadows under 18). | done |
| 22 | Shader compiling without D3DX | Linux and web must run without Windows. What is missing? | Q+W | vkd3d's HLSL compiler is in the Linux and web builds (`UT3_WITH_VKD3D`, `Thirdparty/vkd3d`, `Engine/Src/HlslCompilerVkd3d.cpp`; `analysis/hlsl-compiler.md`). DM-CBP3-Radiant with every material compiled by it draws the same frame as with D3DX's shaders (no pixel off by more than 1); 23 more mod maps compile 459 materials with no failure; in a browser the first load compiles (21.5 s for Radiant) and the page keeps the result (1.2 s after). Two patches to vkd3d (constant `clip()`, more than 32 temporaries), one translator fix (`texkill`'s write mask). **Done, 18 Nov:** the compile of a material runs on every processor (the engine notes a material's shaders in a first pass, threads compile them, the pass that fills the map finds them made; `analysis/hlsl-compiler.md`): DM-CBP3-Radiant's first load with an empty cache takes 2.9 s where it took 12.3 s, the cache written is the same. | done |
| 23 | A/B views are stills | Acceptable. | P | | dropped |
| 24 | Cascade | Build it and test it: a key part of the editor. | W | Done: Cascade is the March 2007 drop's, which is retail's particle model, fitted to this editor; in every editor build. Checked in the Linux editor: retail particle systems open and preview, modules are selected and their menu opens (`tools/dev/walks/editor-cascade.walk`; LOG.md, "Cascade, the particle editor"). Not yet walked under wine on the Windows editor. | done |
| 25 | COLLADA, FaceFX Studio, source control | Why is COLLADA missing (open libraries exist)? FaceFX Studio may stay out. What is source control? | Q+W | Answer below. Done: COLLADA import and export on FCollada 1.14 from the March 2007 drop (`Thirdparty/FCollada`, 16-bit characters off Windows), in the editor builds; checked in the Linux editor by importing a cube (`tools/dev/walks/editor-collada.walk`; LOG.md, "COLLADA import and export"). Not yet walked under wine on the Windows editor. | done |
| 26 | ExampleGame editor | Remove ExampleGame: this is the UT3 engine. | W | With 48. | done |
| 27 | Bink movies | Are movies the only thing to transcode? Then decode Bink ourselves (libavcodec, LGPL); the web transcodes to VP9 or AV1. | Q+W | Answer below. **Owner, 16 Nov:** VP9 for the web, not AV1 (a browser decodes it in software, which is heavy). The libavcodec build keeps Theora, VP9, AV1, Vorbis, Opus, Ogg, Matroska and WebM all the same, so that anything plays (loading screens may use Theora to spare the processor): nothing is restricted that need not be. Done: FFmpeg 8.0.1 and dav1d 1.5.1 from source, static for Linux, Windows and the page (built by the build tree, `cmake/UT3Libav.cmake`; owner's download 17 Nov), behind Epic's movie interface (`Source/LibavMovie`): retail's Bink movies on the desktops, VP9 and Opus in WebM in the page (made by the cooker, `tools/cook.py`), Theora, VP8, AV1, Vorbis, Opus, FLAC, Ogg, Matroska and WebM decoded the same; the sound mixed as retail's exe had Bink mix it (checked against the expected mix on Linux, Windows and in WebM); movie textures (`TextureMovie`) on the same decoders, checked with one the `MOVIETEXTURE` command builds. **Owner, 17 Nov:** no rendering thread in the page and so no loading movie there, for less latency and fewer ways to fail; the owner makes a map with a movie texture to check. Open: in BLOCKERS.md, "Movies: what is open". LOG.md, "Movies on FFmpeg". | done |
| 28 | FaceFX | Why compiled out? Say exactly what is missing so the owner can look for it. | Q | Second answer: fit the 1.74 source we have. Say how it is tested so the owner can help. Done: FaceFX 1.74 from source in every build (`Thirdparty/FaceFX`, `UT3_WITH_FACEFX`). Tested by `tools/dev/facefx-test.sh`: retail's exe and ours play the same line of the campaign intro on Reaper's face with a fixed time step and log eight face bones every frame; both play it for 290 frames, 2,692 of 2,700 values agree within 2 and the rest within 6. A fault found by it is fixed (a reattachment deleted the face's animation after one frame). Nothing in retail or the mods plays FaceFX: the faces are the campaign's cut-scene characters (LOG.md, "FaceFX"). | done |
| 29 | Online service | Stays gone. Needed: dedicated servers, listen servers, server browser by broadcast discovery. | W | Done on Linux: a dedicated server is found by Join LAN Game (broadcast) and joined from the list; join by address. Done too: a listen server (`tools/dev/listen-server-test.sh`: a game hosting DM-Deck with `?listen`, the URL Host Game makes, and a second game joining it by address; both list the two players) and the Windows build under wine joining a Linux dedicated server with bots (`tools/dev/windows-client-test.sh`). That join was first refused ("Package 'OnlineSubsystemPC' is not downloadable"): the run trees carried four different compiles of our OnlineSubsystemPC.u, each with its own GUID; every tree now carries the current one (CLAUDE.md). Done on the web: the page's network driver `WebRTCDrv` (the siblings' design on UE3's net driver, LOG.md "Multiplayer in a page"): a page hosts a listen game, another page joins it from an invite and is counted in the match (`frontend` `packages/e2e/ut3-wasm-net.spec.js`); the game's own Join LAN Game list is fed the room's games through the glue's discovery (the host's real LAN answer travels with its status). A page and a native game do not meet: no proxy, by the owner's decision. **Owner, 16 Nov:** no proxy support; the web gets a WebRTC driver only (this engine differs too much from vanilla for a proxy). The sibling engines have one (`engine-ut2004`, `engine-uc2`: `Source/WebRTCDrv`). | done |
| 30 | Front end pages | Follow the other engines to the letter. | W | With 7, 8, 14, 16. Done: the language control lists the nine languages retail's files carry, as the other targets list theirs; the shared language test passes in the page (French seeded, the engine answers in French, back to English). Done too, the owner's choice (17 Nov: in memory, as engine-uc2): the "Unlock all content" button seeds `[UTGame.UTProfileSettings] bUnlockAll=True` in UTGame.ini; the menus then offer the characters the campaign unlocks (and with them the Necris faction) and every chapter of the campaign, and the profile is never written (`LOG.md`, "Unlock all content"). Done too: the four the target's README listed as placeholders, each tested in the page as the other targets test theirs: the frame-rate cap (the shared `ini-settings` and `ini-typed`), the travel pills (every game type and mutator retail's inis register, with the game's own names and descriptions; `travel-pills` plays Betrayal with two mutators), a map uploaded as a mod (`mod-map`: a stock map zipped under a new name lands in CustomMaps and is played by name) and telemetry (`telemetry-browse`, `crash-details` with the endpoint a published page has). Left as the target's own values: capabilities, storage budgets, publish settings, branding. | done |
| 31 | Audio comparisons | OpenAL Soft is accepted. | P | | dropped |
| 32 | Mods at play | Play through them, run custom scripts. | W | Done: every map of the corpus and its game-mode and mutator mods played as a server with bots on retail's exe and ours, with a mutator of ours logging the play (`tools/dev/mod-play.sh`, `mod-play-diff.py`): all 67 runs start and play on ours (kills, flag and jail captures, Domination points, vehicles, custom characters), in the same range as retail. Fixed on the way: JB-Seven stopped the engine at each round's reset (a client-side matinee on a server). Open: hoverboards on VCTF-CBP3-InDust (row 1), a server compiling shaders it never draws (BLOCKERS.md). LOG.md, "Mods at play". | done | **Owner, 16 Nov:** "What mods?" The corpus in `../ut3-mods` (its README): WarfarePlus, Excessive Overkill, the Spartan character pack, the extended bot portraits, Jailbreak beta 2, Community Bonus Pack 3 volumes 1 to 5 and its extra maps (with the Domination and MultiTeam game types).
| 33 | Reconstructed natives | Can this be tested? | Q+W | Answer below. Yes: `tools/dev/natives-test.sh` runs a commandlet of ours (`Source/UT3NativesTest`) that calls UTProfileSettings' profile and achievement natives under retail's exe and ours; its 1,896 lines (answers, warnings, errors, the award lock's lines) are retail's to the line after the achievement natives, the 64-bit settings data and the getters by name were rebuilt from retail's code (LOG.md, "Testing the reconstructed natives"). Done too: retail's award lock (a cheat stops award progress for the session, a package a user saved while it is loaded; the front end's map does not count) and the Awards list, empty before (`UTUIDataProvider_AvailableContent` serves the achievement rows as retail's exe does); the natives test's last part checks the lock against retail (LOG.md, "The award list and the award lock"). Done: the native ticks of `UTSlowField` and `UTLinkGenerator`, read from retail's exe and equal to it frame for frame in `tools/dev/world-ab.sh` (`SlowFieldTest`, `LinkGeneratorTest`), Betrayal's team check, the Betrayal pawn's team number and native tick, and the Eradicator's target and weapon rotation made retail's (LOG.md, "Titan Pack natives read from retail's exe"). Done: those four and `HeroFits` (read from retail's exe: it grows the pawn crouched where it fits and moves it there) compared with retail in a game, each to the last digit (`HeroFitsTest`, `BetrayalTest`, `EradicatorTest`; LOG.md, "Titan Pack natives read from retail's exe"). **Owner, 16 Nov:** does the game track achievements when nothing shows them? Yes: retail on a PC keeps them in the local profile and shows them under Community, Awards, with no login (`UTUIFrontEnd_Community`: the login check is commented out for that entry); so does this build, and the page shows them too. | done |
| 34 | Natives that do nothing | The offline server list matters. Remove the CD key and account requirement. | W | With 29. Done: the history and favourites placeholders; the CD key and login were gone already; `UTVehicle.SetMaxRadius` and `VehicleHudCoordsFixup` do what retail's exe does (read from its code: the hover vehicles' engine sounds carry 9,500 and 15,000 units, and 24 vehicle classes get their place in the patched HUD texture and their seat marks from a table in the exe); a scene's mouse bounds hold the pointer (the campaign's two scenes set them). | done |
| 35 | Members retail drives natively | Check. Is demo recording simulation driven or position driven? | Q+W | Answer below. Done, read from retail's exe: demo recording as the UT3 branch has it (the two demo start events are called, so a playback knows it is one; a network client records through its own controller; `bClientDemoRecording`, `bRepClientDemo`, `bWithinDemoPlayback` driven; `CLIENT_DEMO` on; `tools/dev/demo-client-test.sh`), and `FailedMoveTarget`/`MoveFailureCount` with `FailMove` from the 2009 main line, which retail matches (LOG.md, "Demo recording as the UT3 branch has it", "Bots that fail a move"). `CoverLink.PerchWallHeight`/`PerchWallNudge` are designer settings that nothing in the 2.1 game or engine reads. | done |
| 36 | Web admin | What does it give? If hard, remove or disable. | Q | Answer below. Kept, off as retail has it. Its natives have now run: `tools/dev/uweb-test.sh` starts a dedicated server with the test application and fetches its pages (the form, the form's answer with the values sent, a redirect, 401 without the password). Not in the web build. | done |
| 37 | Warning counts | How can this be better? | Q | Answer below. Done: `tools/dev/warning-census.sh` and `warning-diff.py`; all 63 maps for 60 s with 6 bots on retail's exe (under wine) and on ours. First run: 15 of our servers died at start (fixed: a thread's `Init` now runs before its creator goes on, LOG.md). Second run: no crash; 142 warnings on retail, 88 on ours. Only retail logs the online-game error and the missing `UT3_Rankin` family (both on every map: what retail has installed that we do not), plus one bot-timing pair on DM-OceanRelic. Only ours logs: WAR-Islander's "outside the world bounds" (with 1), one SPMA divide by zero on vCTF-Stranded (bot aim), and on CTF-Searchlight two hidden movers (`InterpActor_16`, `_18`, group BlueFlagMarker) whose map saves `Physics=PHYS_Unused` and so log "unsupported physics mode 12" once. Found: retail patches fourteen maps in code as they come up for play (`FUTPatchHelper::FixupWorld`, the 2009 main line's mechanism, with retail 2.1's longer table read from its exe), and on CTF-Searchlight that fix sets the two markers' physics (they are wires the searchlights follow; the map saves their Physics as the name `PHYS_Unused`); a second piece, `AUTCTFFlag::PostBeginPlay`, bases each on its flag. Both are in (LOG.md, "Maps retail patches in code"). The SPMA's divide by zero is script retail has unchanged (`ProjectileFire` divides by the shell's horizontal speed) and came once in one run: chance in bot aim. | done |
| 38 | SDL client coverage | What do you suggest? | Q | Answer below. Done: game pads (`SDL2Pads.cpp`, the Windows client's Xbox 360 path on SDL's game controllers; the front end's pad and on-screen gamepad tests pass in the page), keys by position, force feedback (a local player without a manager gets `SDL2Drv.SDL2ForceFeedbackManager`; the waveform's levels go to `SDL_GameControllerRumble`, in a page to the pad's `vibrationActuator`; `PadRumble`, `PadRumbleScale`; `tools/dev/pad-rumble-test.sh` with a virtual pad: 40 Enforcer shots, 40 times 50 % and 60 % at the motors for 0.12 s). Done too: the clipboard (`appClipboardCopy`/`appClipboardPaste` were stubs on Unix: now SDL's clipboard; in a page the page's paste event types the text, as engine-uc2's `SDL2Paste.js`, and a copy goes to `navigator.clipboard`; Ctrl with a letter types the character Windows types, which is what an edit box's select all, copy, paste and cut listen for; `tools/dev/clipboard-test.sh` both ways on Linux; the page's side: the front end's `ut3-wasm-gamepad.spec.js` (`pad-rumble`: the Enforcer's 50 %/60 % for 120 ms through the pad's `vibrationActuator`, each stopped by a `reset`; a pad without an actuator has no rumble) and `ut3-wasm-paste.spec.js` (`paste-console`: Ctrl+V into the quick console runs the pasted command, Ctrl+C copies its line), both `@optin`, both pass). Not possible on this machine: other window managers, a second monitor, real Windows (E1). | waits |
| 39 | Exclusive fullscreen | Check it properly. | W | Checked on this machine's own display (`-exclusivefullscreen -fullscreen -ResX=1280 -ResY=720`): the display goes to 1280x720 at 240 Hz, a toggle to a window puts it back to 1920x1080, a second toggle takes the mode again, the frames are right in each state, and the display is back in its own mode after the game ends. The log now says what the window and the display are at every such change (`SDL2 viewport: ...`). Direct3D's own exclusive mode on Windows is for the real Windows machine (E1). | done |
| 40 | `-windrv` double clicks | Do you know the cause? If not, leave it for real Windows. | Q | Answer below. Left for real Windows. | waits |
| 41 | Unix file layer | Test it. | W | Run trees with every name in lower case and in mixed case play a dedicated server match with no extra warning and write into the folders that exist. `-usehomedir` wrote beside the home folder (`<home>.Unreal Tournament 3`): fixed, it is `<home>/.Unreal Tournament 3`. | done |
| 42 | Compilers | How does WebAssembly build? Can GCC build it, for parity with the other engines? | P | Second answer: GCC dropped. One compiler family, enough for Windows, Linux, web and Android. | done |
| 43 | `-ResX/-ResY` under wine | Is it a problem? An easy fix? | Q | Answer below. | dropped |
| 44 | Fault after a critical error | Fix it. | W | On Linux and the web an error ends the run once, with its report. Windows (under wine): the second fault came after the report, from statics destroyed at exit that log through a device already gone; the process ends after the report now (`debug assert`, `debug gpf`: one report, exit status 1). | done |
| 45 | Unreal Console | Fix it. Also: the console and the say line cannot be opened in the Linux game. | W | Second answer: console keys as UT2004 and UC2 have them (tilde opens the console). Say line fixed (the local subsystem allows chat); keys named by position. Done: say line, tilde for the console, keys by position. Open: Unreal Console's constants. Epic's debug channel header is back (untested against the tool). Our `FDebugServer.cpp` is nearly 2009's; `tools/dev/debug-channel-test.py [host] [command]` speaks the tool's side (written after WindowsTools' `NetworkManager.cpp`) and was run against a native dedicated server: the announce is answered (platform 16, traffic port 13502: the 13501 default collides with the listen port plus one and is moved, as Epic's code does). Only Windows gets the TCP stream; other platforms get datagrams sent to the client's address on the traffic port. Done: a Linux game and a dedicated server send their log and run a command sent over the channel (the Unix debug output now feeds the channel, the server loop ticks it and runs queued commands as Epic's 2011 loop does, and the computer name in the announce is the host's; LOG.md, "The debug channel (Unreal Console) on Linux"). Epic's tools of 2011 and 2013 find a PC game by another protocol, the remote console (UE3PING on 13650, the log and commands over TCP), which the game now has too, opened only with `-remoteconsole` (LOG.md, "Unreal Console against a PC game"); the 2013 tool starts on .NET 4 under wine and ends before showing a window. | done |
| 46 | Splash and icons | Do we have them? Then use them. | Q+W | Answer below. Done: the Windows exes carry Epic's game and editor icons (`tools/dev/mkres.py` writes the resource file: there is no resource compiler in the toolchain); on Linux the window has the icon and the retail splash bitmap shows while the game loads (`SDL2Splash.cpp`). A run tree needs `UTGame/Splash` for it (`mkrun.sh` copies it). | done |
| 47 | Shader types missing in the null build | Why is this an issue? | Q | Answer below. | dropped |
| 48 | ExampleGame content | Retire it. | W | With 26. | done |
| 49 | Script compiler behaviour | Investigate? What does it bring? | Q | Answer below. | dropped |
| 50 | Housekeeping | Delete what is recreated automatically. | W | Done: the editor scratch folder; the hand-over folder's wine prefix (1.2 GB, wine makes it again); in `.cache`, browser profiles kept as package caches, frame captures of earlier A/B runs and a disassembly of retail's exe (about 10 GB); two build trees no preset makes any more (`build-native-px`, `build-wasm-px`, older settings of `native` and `wasm`). | done |
| E1 | A real Windows machine | Available on request; taking it removes this machine's GPU. | P | Ask only when wine cannot answer. | waits |
| E3 | Android | Named as a fourth platform (with Windows, Linux, web). | W | After the web; the ES 2 and ES 3 drivers serve it. **Owner, 16 Nov:** can be started in the emulator, but only once the web is done. | open |
| E2 | Renderer choice on the web | Three: UT3GL, SimpleGL, Null. Sticky. Switches named as the other engines name theirs. | W | `-UT3GLRENDERER`, `-SIMPLEGLRENDERER`, `-NULLRENDERER` (as UT99's `-XOPENGLRENDERER`); the engine keeps the choice; the front end target lists the three. SimpleGL asks for a WebGL 1 context and gets one (the web build allowed WebGL 2 only before); the page's capability check already required WebGL and only recommended WebGL 2. | done |

## Where the work stands

**Owner, 16 Nov:** the rows worked now, in the owner's order: 4, 5, 16, 29, 33, 50, 24, 25, 27, 28, 32, 14, 30,
and 10 last. Not worked now and kept for later, each with what is open in its row:
- 20, hitches and performance: texture encoding for phones behind the loading screen, the owner's 780M numbers
  (no rendering thread in the page: owner, 17 Nov).
- Leftovers in rows marked done: 22 (compiling a map with many
  materials holds its first load), 45 (Unreal Console's constants; Epic's tool not run against ours).
- Waiting: 2 (the owner's crash reports), 38 (other window managers, a second monitor), 40 and E1 (a real
  Windows machine), 14 (pointer lock, which only a browser window on screen grants: the owner's run of the served
  page), 27's last check (the owner's map with a movie texture).
- Parked: 6 and E2 (SimpleGL, set aside by the owner), 15 (web memory and fetch sizes), 10 (the web editor, left
  by the owner on 18 Nov as it stands: what works and what is open are in its row and in `analysis/editor.md`).
- E3, Android: in the emulator, once the web is done.

How the work is checked meanwhile: the engine's own runs (`tools/dev/physcall`, `phystest`, the census and the
`*-test.sh` scripts in `tools/dev`). Front end E2E specs are added only for a feature being added, and run
singly; the whole suite and the remaining specs are a final stage. Run trees hold copies of the binary: after a
build of `build-native`, copy `Binaries/UT3` into the tree a test uses (`run/ut3-px`, `run/ut3-retail-linux2`).
Done outside the list (16 Nov): the top quality level on every system with motion blur off, and the advanced
video page's natives as retail has them (LOG.md, "The top quality level everywhere, and the advanced video page").

**Owner, 18 Nov, the order from here:** rows 1 and 11, then 18, 19, 20 and 22, then every item of `BLOCKERS.md`,
then 6 and E2 (SimpleGL, back from being set aside), and last 15. Row 10, the web editor, is left as it stands.
Where that order stands (19 Nov): 1 and 11 are certified, 18, 19 and 22 are done; next are 20's rest and the
items of `BLOCKERS.md`.

**Owner, 19 Nov, what is done here and in which order** (the rest needs the owner: play in a real browser
window, the 780M numbers, crash and pair logs, a map with a movie texture, a phone, other desktops and drivers,
real Windows, the SpeedTree and FaceFX licences):
1. Materials a map compiles at its first load: that is what the shader cache is for. What a player had to
   compile goes to telemetry so it can be added to the cache; one pass over the known maps and mods to find
   them, not exhaustive ("compilation is not too bad, users can survive that while we build the cache").
2. A first visit's hitches, and regular ones: find them. The owner has seen convex hulls cooked again by the
   physics as one cause.
3. Texture streaming on a slow connection: an indicator of its own while textures stream, so a player on a
   slow line knows why a texture is blurry.
4. Occlusion queries at a tenth of a frame: expected and unavoidable, or ours?
5. Memory: measure; reduce only what is obvious (a more modern game), otherwise report ideas.
6. Movies read whole: no fuss; only a loading movie would matter, and once cached nothing does.
7. Texture levels for cards without S3TC: encoded on another thread while streaming, so nothing hitches, and
   kept; built now, tested on a phone in the Android phase. Answer whether it can be part of the precache.
8. Multisampling: compared with retail's exe; it has to work.
9. SimpleGL: decals, height fog, materials without a base texture, dynamic lights with care; not post-process.
10. All of: the Linux editor's remaining editors walked, Cascade and COLLADA in the Windows editor under wine,
    Unreal Console against ours, the launcher's dialog templates.
11. Android: stop before it and report; the owner hands the page over to the front end port first, for the
    testing release.

Where that order stands (19 Nov, evening; LOG.md has each):
1. Done: a shipped shader cache for the known mods' materials, and the materials a run compiled at load go to
   telemetry (`Shaders: materials compiled at load`).
2. Done: a first visit's and the regular hitches are texture streaming's reads through the front end's cache worker
   and config saves; a hull set is cooked once a run.
3. Done (front end, `feat/ut3-target`): "Streaming textures" shows while files arrive during play.
4. Answered: about 900 occlusion queries a frame at four WebGL calls each, about 1.5 ms, spread over the calls:
   expected.
5. Measured (`tools/web/page-memory.sh`): about 1.5 GB steady, 2.2 GB at peak, all browser processes; ideas
   reported, nothing obvious to cut.
6. Done: only a loading movie would matter (BLOCKERS' movie row).
7. Done: texture levels for cards without S3TC are encoded on other threads and kept between runs; they cannot be
   made ahead in the precache (each card's format is its own). Phones test it in the Android phase.
8. Done: multisampling works on OpenGL; retail's D3D9 has none, its D3D10 path shows nothing under wine.
9. Done: SimpleGL draws materials without a base texture, height fog and decals; dynamic lights behind
   `-SIMPLEDYNAMICLIGHTS`; no post-process.
10. The Linux editor's AnimSet editor, PhAT, static mesh editor and Matinee open and draw (`analysis/editor.md`);
    the sound cue editor is opened from its context menu (a double click plays the cue, as in Epic's editor). The
    Windows editor runs under wine (its tree needed retail's PhysX 2.7.3 DLLs); Cascade and COLLADA there are not
    walked yet. Unreal Console: the game now has the remote console Epic's tool finds a PC game by (opened only with
    `-remoteconsole`), checked with
    `debug-channel-test.py --remote-console` on a Linux and a Windows server; Epic's 2013 tool starts on .NET 4 in
    its own wine prefix and ends before showing a window (the 2011 one needs .NET 2.0, which this wine cannot
    install). The launcher's dialog templates are done.
Also done on the owner's reports: the web editor's dragged windows draw nothing again and its floating frames have
title bars; lighting builds make texture light-maps again (rgbcx, where nvDXT was missing).

### Textures that arrive during play (row 15, the owner's idea of 18 Nov)

What happens today: a page has no IO thread (the front end's file layer serves one reader, the engine's thread),
so a read of a file that is not in the browser's cache holds the frame until the file is down. To keep that out of
play, every streamable texture's file is touched when the texture is made, behind the loading screen
(`appAsyncIOWillRead`): the level starts with every texture downloaded, and loading waits for all of them.

The idea, and why it works: a cooked package carries its textures up to 64x64, so the level can be drawn at once;
the streaming manager already asks for larger levels over time and never needs them at a given moment. What it
lacks in a page is a way to ask "is this file here?" without fetching it.
- Downloading needs no new thread: the front end's cache worker is one already, downloads several files at a time
  and stores them in the browser's cache (the prefetch does this today for a map's dependencies). The engine asks
  it for a texture's file by priority (what is drawn, nearest first) and goes on.
- The streaming manager asks for a texture's larger levels only once its file is local; until then the texture
  keeps the levels it has. A file that has arrived is read from the cache as now.
- Loading then waits for no texture: the level comes up with 64x64 textures and sharpens as files arrive.
- Hitches: a read from the cache, the Zstandard decode and the upload still run on the engine's thread, inside a
  frame. They are small per texture (a 1024x1024 DXT1 chain is 0.7 MB: about 1.5 ms to decode, a copy and an
  upload), so the first step is a budget per frame (milliseconds of stream-in work, the rest waits a frame), which
  is measured before anything else is built. If that is not smooth enough, the read and the decode move to an IO
  thread (the engine has one on the desktops); the front end's file layer then has to serve a second reader, which
  is the one real piece of threading work. Encoding for phones (ASTC or ETC2, seconds of work a level) has to be
  on worker threads either way.
- **Built as decided below** (LOG, "Textures that arrive while the game runs"): whole packages, asked for by the
  engine, read in parts once stored. What the first measurements showed is there too: the file layer made a whole
  package resident at its first read, which was the hitch, not the decode.
- **Owner, 18 Nov, decided:** whole packages. "Lets implement the texture streaming and revert mip splitting
  system, it was a good idea, but there are way too many mips and we're not transfer size limited." The file per
  texture (`tools/web/split-mips.py`, `FindSplitMipFile`, the front end's `bulk` dependency rule) goes; the
  packages are downloaded in the background and their textures stream in. The comparison below is kept as the
  record of what was weighed.
- Whole packages or a file per texture: with nothing blocking, this is one switch (`FindSplitMipFile` finds the
  file or reads the package), so both are measured on a slowed connection: time to the level, time until the view
  is sharp, hitches, bytes. The known sizes: DM-Deck's 247 streamed textures are 69 MB in 52 packages of 584 MB,
  so a first match needs about 41 MB as files against some 440 MB as packages; over the whole game it is 1,034 MB
  against about 1,450 MB, in 4,285 files against 240. A third way is asking the server for a part of a package
  (a range request), which needs no second copy of the textures in the tree.

## Answers

From the code and the records, before any work started. "Decision" is what the work follows unless the owner
says otherwise.

**1, 11, 12. Physics A/B, the 2.7.3 SDK, the Windows original.**
The 2.7.3 SDK is on disk and was never tried: `../epic-sources/phys-x-sdk.zip` holds the installers for 2.7.3 and
2.7.2, Windows and Linux (i386, with headers). What was deleted was `../epic-sources/physx/`, an interrupted
52 MB unpack whose files are all in the zip. Nothing records the Linux libraries being run: that was a miss, not
a failure of theirs. They are for evaluation and non-commercial use, so they serve the local A/B only, as the
AGEIA Windows binaries do.
Today's harness (`tools/dev/phystest`) drives whole vehicles and compares positions: the level the owner calls
unpredictable. It cannot drive a hoverboard at all (the board needs a rider).
Decision: a test program of single Nx calls (a body with damping, a force in each force mode, a D6 drive with
spring and damping, a soft limit, a wheel on a plane, a dominance pair, fixed and split time steps), built twice
on Linux: once against the real 2.7.3 library, once against `NxCompat` over 3.4. Same calls, same arguments, the
numbers compared step by step. No game, no wine, no vehicle. The Windows arm of the same program runs under wine
against retail's own 2.7.3.7 DLLs to check that the Linux 2.7.3 library and retail's agree. The Windows reference
build moves from 2.7.2 to 2.7.3 with the SDK's headers (convex data is cooked again at load: there is no 2.7.3
`NxQuickLoad.lib`, which was Epic's own).
Two faults in the layer already stand out for the hoverboard, both generic: (a) a joint drive's damping is
dropped when only the position bit is set, which is how the engine sets the board's upright spring and every
bone spring: they run undamped; (b) PhysX 2.7's dominance groups act on joints as well as contacts ("the rider
of a vehicle" is its documented use), PhysX 3.4's on contacts only, and the layer does nothing for joints: the
rider's ragdoll pulls the board around. The harness says which reading 2.7.3 takes before anything is changed.
Item 11 asked nothing: the tank's turn (2.25 times too fast) is work for the same harness.
Since then (19 Nov) it is done that way and closed: the single-call program is `tools/dev/physcall`, both faults
were 2.7.3's behaviour and the layer now has it (its `drive` and `dominance` cases are equal), the Goliath's
course stays within 3.4 units of the reference, and `tools/dev/certify-physics.py` passes as a whole
(`analysis/physx-layer.md`, "The certificate").

**13. The double-buffered scene.** PhysX 2.7 had an optional wrapper (`Nxd`) that queues changes made to a scene
while it is simulating on another thread and applies them afterwards. Retail's exe has it linked, and uses it
only on maps that set `WorldInfo.bSupportDoubleBufferedPhysics`, on machines with two or more threads. Neither
side of the A/B uses it, so it does not skew the comparison; it changes cloth most. Decision: the reference does
not need it; the item is dropped, after one check of whether any retail map sets the flag.

**6. Would OpenGL ES 2 do if every shader were a simple one?** No. The driver itself needs ES 3, whatever the
shaders: GLSL ES 3.00 text, up to 251 vertex uniform vectors (ES 2 promises 128), sampler objects, vertex array
objects, framebuffer blits (multisample resolve, depth copy, showing the frame), multisample renderbuffers,
occlusion queries, buffer range mapping, 32-bit indices, half-float attributes, single and two channel, float and
sRGB formats, mipmaps on textures of any size. An ES 2 renderer would be a second driver. WebGL 2 is in every
current browser. Decision: the tier is finished on ES 3 / WebGL 2; its purpose is speed on weak GPUs.

**18. Were the three in the D3D9 renderer?** Yes, all three.
Instancing: used for foliage, terrain foliage and instanced mesh particles; and with it off, the engine does not
draw foliage at all, so this is a missing feature on OpenGL, not a slower path. WebGL 2 has it in core: it goes in.
Depth-texture shadows: D3D9 uses hardware percentage-closer filtering where the card has it; OpenGL falls back
to the manual filter on a colour target. WebGL 2 has depth textures and shadow samplers in core: it goes in (the
translator has to learn which sampler is a shadow sampler). The Fetch4 variant was for ATI cards and needs
`textureGather`, which WebGL 2 lacks: not needed beside hardware filtering.
Depth bounds test: an NVIDIA-only optimization in D3D9 (skip pixels outside a light's depth range), with clip
planes as its fallback. WebGL has neither. The picture is the same without it. Decision: stays a no-op.

**20. Is a first-draw compile cached? What was the plan?** On Linux and Windows yes: the list of shader pairs and
the driver's linked programs are kept, and listed pairs are linked while a level loads. In a browser no, today:
program binaries are off there and the pair list is neither served nor saved, so every visit compiles at first
draw. Plan: serve the pair list the map census drew with the page and keep the visitor's additions with the saved
files; link the list during loading; use `KHR_parallel_shader_compile` so linking does not block the frame.

**22. What is missing to compile shaders without Windows?** The translator turns compiled Direct3D bytecode into
GLSL: that exists and covers every shader in retail's caches. What is missing is the step before it, for a
material that has no compiled shader anywhere: HLSL source to bytecode, which only Direct3D's D3DX library does
today. It bites three mods of the test set (Radiant, Suraj, Domination) and any material edited in the editor.
Candidate: vkd3d-shader's HLSL compiler (C, LGPL, writes shader model 3 bytecode with its constant table); it was
named in the plan and never evaluated. Decision: evaluate it against Epic's shader sources first (compile retail
materials and compare with retail's cached bytecode by drawing), then build it into Linux and web.

**25. COLLADA, source control.** Epic used FCollada 1.14 (MIT licence). The 2008 drop does not carry it, which is
why it was cut; the March 2007 drop has its full source. Decision: build it from there and turn the import back
on. "Source control" is the editor's client for Microsoft's source-control plug-in interface (in practice
Perforce: check a package out from inside the editor). Windows only, inert without a provider: left as it is.
FaceFX Studio stays out.

**27. Are movies the only thing to transcode?** On desktops yes. All 22 movies are Bink 1 (revision `i`),
1.8 GB; libavcodec decodes that video and its audio (LGPL). Decision: no transcode on desktops: a small static
libavcodec with only the Bink decoders and demuxer, behind the engine's movie player and movie textures. For the
web the movies are transcoded when the page is assembled (VP9; the cinematics are 160 to 360 MB each as Bink),
played the way the front end's other targets play theirs if they do, else by the same libavcodec in the page.

**28. FaceFX.** It is compiled out because the January 2008 drop has no `External/FaceFX` folder, which the
engine's glue includes and links. On disk: FaceFX SDK 1.61 source (March 2007 drop) and 1.74 source with a Linux
library (2011 and 2013 drops). Retail and Epic's 2008 exe both report 1.71. The exact missing thing: **OC3
Entertainment FaceFX SDK 1.7.1** (`FxSDK`, `FX_SDK_VERSION 1710`): the `FxSDK/Inc` and `FxSDK/Src` folders, as
they sat in `Development/External/FaceFX` of an Unreal Engine 3 drop from late 2007 or early 2008. Not strictly
needed: 1.74's source reads older data, and fitting it to the 2008 glue is the fallback. Decision: 1.74 unless
1.71 turns up. **Now:** 1.74 is built from source everywhere, and it plays retail's data as retail's 1.71 does. How it is tested, for the owner to repeat or extend: `tools/dev/facefx-test.sh` copies the test package (`Source/UT3NativesTest`, compiled by `UT3 make` in `run/ut3-min-linux`) into retail's tree and ours, starts DM-Deck with `?Mutator=UT3NativesTest.FaceFXTest` and `-BENCHMARK` on both, and compares the `FX` lines of the two logs (`.cache/facefx-test/{retail,ours}.txt`). Another line or face is two strings in `FaceFXTestActor.uc` (the set names in `CH_TwinSouls_Cine.upk`: `Reaper_Cine_Intro` and 22 more; each set's group has the set's name). What would help: a map or mod that uses FaceFX in play, to see it with sound and morph targets.

**33. Can reconstructed natives be tested?** Yes. Retail's exe runs under wine and takes the same `-exec=` files.
A small test mutator (script, loaded by both as any mod is) spawns the Titan Pack actors, runs a Betrayal round
with bots and logs their state every tick; the two logs are compared. Achievements: the same actions, then the
profile's bytes compared.

**35. Demo recording: simulation or position driven?** Position driven. A demo is the stream of network packets a
client would have received, replayed into a client-like world. Vehicles simulate locally between corrections and
are pulled to the recorded rigid-body states; ragdolls are local only. It cannot replay forces through the engine,
so it does not help a call-level physics comparison. The demo flags retail sets natively are work (item 35).

**36. Web admin.** `UWeb` is a small HTTP server inside a game server; with the WebAdmin package it gives a server
owner a page for the current game, chat, a console, map lists, voting and admins. Retail ships it off
(`bEnabled=false`), without the page templates and without WebAdmin's compiled script. Its natives here are
written and have never run. Decision: keep it, off as retail has it; one short run of its test page on a
dedicated server; not in the web build (a page cannot listen on a port).

**37. Warning counts.** Retail's exe needs no renderer as a dedicated server. Improvement: the census runs every
map as a dedicated server with bots on retail's exe (under wine) and on ours, for the same time, strips times and
addresses from the logs and compares warnings by text, per map, in one table.

**38. SDL client coverage, suggestion.** Now: SDL's own Wayland driver on this desktop (it is a Wayland session);
keys by position as the sibling engines map them (layout independent); game controllers and text input copied
from `engine-uc2`'s client, which the web needs anyway. Later: other window managers and two monitors when at
hand; real Windows with the Windows machine.

**40. `-windrv` double clicks.** The cause is not known. It happens with retail's exe too under wine; the legacy
client reads buttons from window messages and from DirectInput, which is a suspect and no more. Left for real
Windows.

**42. Compilers.** WebAssembly is built by Emscripten, which is Clang; there is no GCC for it, and the sibling
engines build their web targets the same way. Their Linux builds use the system GCC and their Windows builds
MinGW GCC. GCC 15 with 32-bit support is installed here. Decision: a GCC build of the Linux tree that passes the
same checks, then GCC as the Linux default as the siblings have it, Clang kept as the second compiler. Windows
stays on Clang in Microsoft mode while it links the AGEIA and D3DX binaries.

**43. `-ResX/-ResY` under wine without a window manager.** Not a problem for anyone: it shows only on the private
test display, on both exes alike. No cause is recorded, so no easy fix is known. Dropped.

**45. Console and say line.** The full console is on F10 and the quick console on Tab, as retail UT3 binds them
(the tilde key is not bound in UT3). The say line (T) cannot open: our local online subsystem leaves
`CanCommunicate` without a body, so the game is told chat is disabled. That is a fault of ours and is fixed
first. Keys are also read by layout instead of by position, unlike the sibling engines: changed with it.
Unreal Console: Epic's header with the port numbers is in the tree under a lower-case name and a rewritten one
is used, with two ports swapped: the fix is to use Epic's.

**46. Splash and icons.** We have them: the icons in Epic's drops, the splash bitmaps in the retail install.
Windows: the exe carries Epic's icons (a resource file written at build time), and the splash shows when the file
is present. Linux: the window has the icon and the splash shows the same bitmap.

**47. Shader types missing in the null build.** Not an issue: a null renderer never draws them and nothing is
marked stale. Dropped.

**49. Script compiler behaviour.** Understanding it would bring nothing practical: it decides only which
generated header a native class is written to, and a wrong guess shows as a build error, not as game behaviour.
Dropped.

**5. Linux editor quirks.** From the Windows code: a click gives a view the keyboard and it keeps it wherever
the pointer goes, so the Linux behaviour is wrong and is fixed. The command box keeping its text after Enter is
Epic's own behaviour: left. Both are confirmed against the Windows editor under wine.

**8, E2, 7, 14. What the front end's other targets do.** AutoFOV has no launcher option anywhere: it is a
`[ufront.AutoFOV]` section in each engine's web ini and a shared browser test. Renderer choice is a list in the
target's data; stickiness is the engine's job (it writes a successful choice to its ini, which the page keeps),
so the three entries need the engine's select-and-persist as engine-ut99 has it. Serving binds all interfaces by
default; a LAN address needs TLS, with the certificate the original front end already has. Pointer lock is the
shared shell's and needs nothing from a target.

**29, 34. Online.** The CD key check and the login screen are already gone here (the local subsystem accepts any
key and always has a local player). LAN broadcast discovery exists in Epic's code (`FLanBeacon`) and has never
been run; a client joining a server and a listen server have never been tried; the offline server list natives
only log. All of that is work.
