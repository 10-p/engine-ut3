# The UT3 demo

The demo of October 2007 (`UT3Demo.exe`, changelist 198460, built 11 Oct 2007) runs on this engine with the
engine's own script, alongside the demo's maps, content, menus, inis and text. Nothing of it changes how retail or
the Titan Pack run.

## What the demo is

- **The folder:** a raw install of about 1 GB: LZO packages and Bink movies. Its maps are DM-HeatRay, DM-ShangriLa and
  VCTF-Suspense, plus its front end (`UTFrontEnd`), `UTM-MissionSelection` and `EnvyEntry`.
- **Versions:** packages are file version 511 with engine version 3464, against retail 2.1's 512 / 3809. The engine
  reads them as they are.
- **Its own script cannot run here.** `tools/dev/ucode.py layout` on the two builds' script packages gives:
  - Core, GameFramework and IpDrv are laid out alike;
  - 20 native classes of Engine differ, among them `Actor`, `Pawn`, `Controller` and `WorldInfo` (retail's patches
    added fields to each);
  - 50 native classes of UTGame differ (`UTPawn` alone gained over 30 fields);
  - the demo has native classes this engine's C++ lacks: its script stops at "Can't bind to native class
    UTDataStore_GameSearchDM".
  - Running it would take a second build with October 2007's C++, which none of the source drops has.
- **Retail's cooked script on the demo's content** carries retail-only textures (the later patches' hero effects)
  and is not the demo's to ship.

## How it runs

The game runs the engine's own script: the packages a development tree compiles from `Source/*/Classes`
(`run/ut3-min-linux/UTGame/Script`, `UT3_DEMO_SCRIPT` for another), as `OnlineSubsystemPC.u` already is. The demo keeps its maps,
content packages, menus' packages, inis and localization. Its play is therefore this engine's (retail 2.1's
script), on the demo's maps and content; the demo's own pre-release play is not reproduced.

Three things make that work:

1. **Content donors** (`Source/Core/Inc/UT3ContentDonors.h`, `Src/UT3ContentDonors.cpp`, `UnLinker.cpp`).
   - **The problem.** A cooked game keeps the content its script uses (weapon, pickup, vehicle and announcer sounds,
     footsteps, interface art) as forced exports inside its cooked script packages, under the names of the packages
     they came from. The demo has no file `A_Pickups.upk`; its pickup sounds are inside its `UTGame.u`. The engine's
     script asks for `A_Pickups` and finds nothing.
   - **What it does.** The demo's `UTGame.u` is put beside the engine's script as `UTGameDemo.u`, named in the
     engine ini:

     ```
     [ContentDonors]
     +Donor=(File=UTGameDemo,Package=UTGame)
     ```

   - **How an import resolves.** When an import names a top-level package that has no file of that name, and a
     donor holds it, the import is taken from the donor: the donor's own linker creates those forced exports. What
     they refer to of the donor's own objects (its classes, their defaults and templates) is the same object of the
     engine's `UTGame`.
   - **What it gives the demo.** Of 53 packages the engine's script names and the demo has no file of, the donor
     holds 30 (it holds 103 in all). The other 23 the demo never had: later patches' hero and Titan Pack content,
     and retail's names for the character voice packs. Those stay silent or empty.
   - **Gated.** Nothing happens unless an ini names a donor, and a package's own file is always taken first. In the
     editor and the commandlets it is off.
2. **Characters the game has no files for** (`UTCustomChar.cpp`, `UUTCustomChar_Data::LoadFamilyAssets`).
   - The engine's script picks bots from retail's character families. The demo has only the Iron Guard men's packages;
     its own list also names Iron Guard women and TwinSouls characters, whose packages it lacks.
   - A family whose package has no file now gives its players the default character, as a family does whose parts
     cannot be loaded. Before, the asynchronous loader stopped the game ("Couldn't find file for package ...
     requested by async loading code").
3. **A texture whose package has no file** (`Texture2D.cpp`, `UTexture2D::CreateResource`).
   - The demo's maps carry some character textures (`CH_RTeam_*`) without those packages.
   - Such a texture now shows the levels it holds, with a warning. Before, it failed a check that stops the game in
     any non-editor run.

The last two are branches retail never takes: it has every file, and taking them stopped the game.

## Running it

```
tools/dev/mkrun.sh --demo ut3-demo-linux build-native
bin/native-run.sh run/ut3-demo-linux ... UT3 -seekfreeloading            (the front end)
bin/native-run.sh run/ut3-demo-linux ... UT3 "DM-HeatRay?NumPlay=6" -seekfreeloading
```

What the tree is made of:
- **From the demo folder:** links to its content (`UT3_DEMO_ASSETS`, read-only), with its script packages left out
  and its `UTGame.u` linked as `UTGameDemo.u`; its inis, with the donor line added; its localization and movies.
- **From this repository and the builds:** the engine's compiled script, the shared `OnlineSubsystemPC.u`, and
  `Engine/`.

Run it seek-free: the demo's content is cooked, and its maps load only that way.

## Checks

The demo's front end and maps differ from retail's, so nothing written for retail's menus or views (UI walks,
pinned views) is used on it as it is.

- **Front end:** with the demo's own inis and localization, it comes up with the main menu, drawn from the demo's
  interface packages with the engine's script behind them.
- **Matches:** DM-HeatRay, DM-ShangriLa and VCTF-Suspense with 4 to 6 bots run to the end of a 75 s run, with the
  HUD, weapons, pickups, flags and minimap drawn.
- **Firing:** an audio recording of DM-HeatRay with a firing walk (`tools/dev/audio-capture.sh`, the walk in
  `.cache/scratch/fire.walk`) rises from about −30 dBFS of ambience to −15 to −25 dBFS while firing, and the ammo
  count drops from 50 to 45.
- **Retail and the Titan Pack:**
  - the pinned DM-Deck frame at the lowest and highest quality is equal, pixel for pixel, to the previous binary's;
  - DM-Morbias and CTF-FacingWorlds with 8 bots load their character families as before;
  - no donor, character or texture line appears in their logs.

## Open

- **Menus walked in part:** the menus are the engine script's behaviour on the demo's interface packages. Settings
  (its Video and Player pages) opened and worked on Android; Instant Action has not been walked.
- **Not served on the web:** `tools/cook.py` expects retail's engine version and makes no demo folder; a demo
  page needs a cook option for it (the donor line, the engine's script, `UTGameDemo.u`).
- **Network:** a demo tree's script packages are this build's own compile, so it plays only with servers that carry
  the same packages.
- **The 23 packages** the demo never had leave some sounds and the hero effects empty.
- **Strings the demo's text has not:** the 2.1 script asks for some the demo's localization lacks; the Settings
  pages' button bar shows `?int?UTGameUI.ButtonCallouts.ModSettings?` where retail shows "MOD SETTINGS".
