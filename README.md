# engine-ut3

Unreal Engine 3 (Epic's main line, build 3717, January 2008) carrying Unreal Tournament 3, being ported to Linux and
the web. The goal is the retail game (patch 2.1 with the Titan Pack) running from portable source, with published
mods loading as they are.

The repository holds source only. The game's content, Epic's source drops and the toolchain live beside it in the
work folder (`../ut3-assets`, `../ut3-mods`, `../epic-sources`, `../toolchains`).

- `BUILD.md`: how to build and run. `docs/CHEAT-COMMANDS.md`: test switches and position commands.
- `docs/SOURCE-LAYOUT.md`: what was imported from Epic's drop and what was added.
- `docs/porting/PLAN.md`: the plan (steps 4 to 8). `docs/porting/LOG.md`: what each step found.
  `docs/porting/BLOCKERS.md`: what is open.
- `CLAUDE.md`: working rules.

## State

The script, the native class layouts, the package format and the shader classes are those of retail 2.1. The
retail game's own script packages, cooked maps, inis and shader cache load unmodified.

| Build | What works |
|---|---|
| `windows-min` (Windows i686, no binary middleware) | Under wine, in a retail-mode run tree: all 66 retail maps load and the 62 gameplay maps start a six-player bot match in the client on the null renderer and the null audio device; a dedicated server. `make` compiles every script package (retail's twelve plus `OnlineSubsystemPC`) with no errors, and the compiled bytecode equals retail's. |
| `windows-ref` (Direct3D 9, PhysX 2.7.2) | The A/B reference. Under wine it runs the retail game through Direct3D 9 from retail's shader cache, and published mods from a user folder (game types, mutators, user-cooked maps whose materials it compiles on load, custom characters). Against retail's own `UT3.exe`, frame for frame on a pinned view of DM-Deck: 0.08% of pixels differ at the lowest quality bucket and 0.08% at the highest with 4x multisampling on the GPU; on a mod map 0.4% and 1.3%, all on animated items. The front end (main menu, Instant Action into a match with its HUD, Campaign to the first briefing) shows the same screens as retail's. |
| `native` (Linux i686, SDL 2 window and input, OpenGL) | Runs the retail game without wine. The OpenGL renderer (`UT3GLDrv`, OpenGL 3.3 core) draws from retail's Direct3D shader cache, every shader translated to GLSL as it is first used: the front end, bot matches with the HUD, a mod map. Frame for frame on the pinned view of DM-Deck: on Mesa's software renderer 0.001% of pixels differ from our Direct3D build and 0.08% from retail's exe (lowest bucket); on an NVIDIA GPU at the highest bucket 0.13% and 0.18% once textures have streamed in. On the null renderer, without a display: the same census as `windows-min` (66 maps load, 62 start a bot match, with the counts of errors the Windows build logs), a dedicated server, the seven mods of the Windows mod check. `make` writes script packages byte for byte equal to the Windows build's; native class layouts pass the size check against retail's script; OpenAL starts. Not yet: multisampling, a map census on the OpenGL renderer, audio compared, game controllers. |
| Web | Not started. |

Not there yet: the web build, the online service (GameSpy is gone; the local subsystem stands in), Bink movies,
FaceFX, SpeedTree, shader compiling without Direct3D's D3DX, the editor. `docs/porting/BLOCKERS.md` has the list.
