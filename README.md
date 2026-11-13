# engine-ut3

Unreal Engine 3 (Epic's main line, build 3717, January 2008) carrying Unreal Tournament 3, being ported to Linux and
the web. The goal is the retail game (patch 2.1 with the Titan Pack) running from portable source, with published
mods loading as they are.

The repository holds source only. The game's content, Epic's source drops and the toolchain live beside it in the
work folder (`../ut3-assets`, `../ut3-mods`, `../epic-sources`, `../toolchains`).

- `BUILD.md`: how to build and run.
- `docs/SOURCE-LAYOUT.md`: what was imported from Epic's drop and what was added.
- `docs/porting/PLAN.md`: the plan (steps 4 to 8). `docs/porting/LOG.md`: what each step found.
  `docs/porting/BLOCKERS.md`: what is open.
- `CLAUDE.md`: working rules.

## State

| Build | What works |
|---|---|
| `windows-min` (Windows i686, no binary middleware) | Links `UT3.exe` and `ExampleGame.exe`. Under wine: `make` compiles every script package against the retail content with no errors; an ExampleGame dedicated server loads a map and runs on the null renderer. |
| `windows-ref` (Direct3D 9, PhysX 2.7) | Not built yet. |
| Linux, web | Not started. |

Retail maps do not load yet: the scripts this tree compiles are at the level of patch 1.1, and the retail packages
carry script compiled for 2.1 (step 5 of the plan).
