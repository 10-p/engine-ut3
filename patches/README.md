# Script patches

The game's logic is UnrealScript, compiled into the game folder's own packages (`UTGame.u` and the others). The
engine runs those packages as they are: published mods are compiled against them, and a server and its clients
must hold the same ones. So this repository changes no script the engine depends on. Where a feature needs a script
change (a menu entry, mostly), the change is a **patch set** here, and what the game gets is a small **patch file**
that the engine applies to the package **in memory, when it loads it**. The package on disk stays the game's, with
its GUID; without the patch file the game runs its script unchanged and the engine's features are set through the
inis.

| Set | What it changes |
|---|---|
| `postfx-menu` | The Post Processing list of the Settings menu's Video page gets the entry **Natural**, the engine's Natural tone mapper (`docs/porting/analysis/postfx.md`). `UTGame`: the list's entry in `UTProfileSettings`' defaults; `UTPlayerController.LoadSettingsFromProfile` sets the tone mapper with the `postfx` console command, Legacy for the game's four looks. Its name is localized text of the set. |

## What is where

```
patches/sets.txt                              the sets in the order they are applied: name, needs, default
patches/<set>/<Package>.diff                  unified diffs of Source/<Package>/Classes/*.uc, paths from Source/
patches/<set>/Localization/<LANG>/<Package>.<lang>   localized text the set adds or replaces (optional)
tools/scripts/scriptsets.py                   a copy of the script tree with sets applied
tools/scripts/scriptpatch.py                  the patch of one package: base compile, patched compile, the game's package
tools/scripts/scriptbuild.py                  the whole build: both trees, both compiles, the patches
cmake/UT3Scripts.cmake                        the build as part of a Linux host preset
Source/Core/Inc/UT3ScriptPatches.h, Src/UT3ScriptPatches.cpp   the engine's side: the patch files read into Epic's script patcher
```

`Source/<Package>/Classes` stays the game's script: a set's changes live only in its diffs.

## Building

A Linux host preset (`native`, `native64`, `native-ed`) builds the patches with everything else when it knows the
game folder (`-DUT3_GAME_DIR=<folder>`; the work folder's `../ut3-assets` is found by itself):

```
cmake --build --preset native       # -> build-native/ScriptPatches/out/UTGame.bin, out/Localization/INT/UTGame.int
```

| Option | Default | |
|---|---|---|
| `UT3_SCRIPT_PATCHES` | ON | OFF: no patches are built |
| `UT3_SCRIPT_PATCH_SETS` | `default` | the sets, `;` or `,` separated; `default` = those marked `on` in `sets.txt` |
| `UT3_GAME_DIR` | | the game folder whose packages the patches are made for |

What the build does (`tools/scripts/scriptbuild.py`, about two and a half minutes, again only when a set, a script or
a tool changed): it copies the script tree twice, as it is and with the sets applied (`patch`, exact context only);
compiles both with the build's own `UT3 make -full` in a tree of its own (the game folder's content as links,
nothing of it written to); and writes, for every package a set's diffs name, what differs between the two compiles
in the form the game's own package takes (`scriptpatch.py`).

Other presets build no patches: a patch is data, the same for every platform. `tools/dev/mkrun.sh --retail` and
`tools/web/page-assemble.sh` copy `build-native/ScriptPatches/out` into a tree as `UTGame/ScriptPatches`.

## What a patch holds, and the checks

A patch (`scriptpatch.py show <file>` lists one) holds, for one package:

- the **bytecode of functions and states** the sets changed, which both compiles have with the same parameters and
  locals;
- the **default properties of classes** whose defaults the sets changed (the whole class default object);
- the **names of enums** the sets changed;
- the names and imports those refer to that the game's package does not have yet.

Every name and object in them is written as the game's package's own index for it, found by name and path, since
the two compiles and the game's (cooked) package number them differently.

A set that needs more than that is **refused** with the reason and nothing is written: a new function, variable,
local, state or class; a changed signature or flag; a class default object with component templates.

Before a patch is written:

1. **The index translation is proved on the whole package**: every function, state and class that reads the same
   in the base compile and in the game's package (UTGame: all 8,819) must, with its base bytecode translated, have
   the game's package's every name and object index.
2. **Defaults a patch replaces must be the game's**: a class's default properties in the base compile must read as
   they do in the game's package, localized text aside (a cooked package holds the cooking language's text, which
   the game reads again from its localization files). This check found the script tree naming a gamepad action
   in fifteen default lists that the game's package does not have; the tree was corrected.
3. A function a set changes must read the same in the base compile and in the game's package, or the change
   could not be told from a difference that was already there.

The build also says when the sets change what a **native class** declares (an enum, a struct, a variable of a class
with C++ behind it): the script compiler then writes another C++ header, into the build's copy of the tree, and the
engine was built from the header as it is. A new value at an enum's end that only script uses is harmless (tried:
`PPP_Natural` added to `EPostProcessPreset`, which the patch then carries as the enum's names); anything the C++
reads by position or size is not.

## At run time

`Source/Core/Inc/UT3ScriptPatches.h`. The engine reads `UTGame/ScriptPatches/*.bin` once, when the first package
is loaded, into Epic's own script patcher (`ULinkerLoad::IntegrateScriptPatches`, in the engine since the console
versions, unused on the PC), which replaces a patched function's bytecode, a patched class's defaults and a patched
enum's names as the package's objects are read. The log says what it read:

```
Init: Script patch ../UTGame/ScriptPatches/UTGame.bin: for UTGame, sets postfx-menu: 1 functions, 1 class defaults, 0 enums, 0 names and 0 imports added
```

- A patch names the package it was made for by GUID. For any other build of the package (a mod's replacement, a
  development tree's own compile) it is left out, with a line in the log.
- No file, `[ScriptPatches] Enabled=False` in the engine ini, or `-NOSCRIPTPATCH`: the game's script as it is. The
  script compiler (`make`) never sees a patch.
- **Localized text**: `UTGame/ScriptPatches/Localization/<LANG>/<Package>.<lang>` holds the keys a set adds or
  replaces, in the form of the game's localization files. A key found there (the language's file, then `INT`'s) is
  used in place of the game's. `postfx-menu` needs it: the game's localization gives a list of names exactly as
  many entries as it names, so a fifth entry of the Post Processing list exists only with its name.

## Changing a set, adding one

1. `tools/scripts/scriptsets.py apply --out <dir> --sets <the sets it needs>` gives a tree to edit; edit the `.uc`
   files there.
2. `diff -u` each changed file against `Source/` with paths from `Source/` (`UTGame/Classes/X.uc`) into
   `patches/<set>/<Package>.diff`; add the set to `sets.txt`.
3. Build. A refusal names what the set changes that a patch cannot hold.

A set applied after others is a diff against the tree with those applied (`needs` in `sets.txt`).

## Limits

- What a patch cannot hold (above). Epic's patcher can add objects to a package; this tool does not write them yet.
- A mod's own copy of a patched function is not patched: foxMod's split-screen player controller carries its own
  copy of the settings function, so under that mutator the list's Natural entry sets nothing.
- Epic's own patch maker (the `PatchScript` commandlet, compiled only with `SUPPORTS_SCRIPTPATCH_CREATION`) is not used: it compares whole packages, and
  the game's cooked packages differ from a compile in thousands of places that are no set's.
