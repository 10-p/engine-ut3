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
| `windows-min` (Windows i686, no binary middleware) | Under wine, in a retail-mode run tree: a six-player bot match in the client on the null renderer and the null audio device; a dedicated server. `make` compiles every script package (retail's twelve plus `OnlineSubsystemPC`) with no errors, and the compiled bytecode equals retail's. |
| `windows-ref` (Direct3D 9, PhysX 2.7.2) | The A/B reference. Under wine it runs the retail game through Direct3D 9 from retail's shader cache. Against retail's own `UT3.exe` on a pinned view of DM-Deck: 0.004% of pixels differ at the lowest quality bucket, 0.05% at the highest (multisampling off). |
| Linux, web | Not started. |

Not there yet: the online service (GameSpy is gone; the local subsystem stands in), Bink movies, FaceFX, SpeedTree,
compiling shaders for materials that are in no cache (mods), the editor. `docs/porting/BLOCKERS.md` has the list.
