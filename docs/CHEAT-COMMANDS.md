# Test switches and position commands

Names and formats are the same as in the other engines of the frontend (engine-uc2 and its siblings), so one
harness drives them all. `AFTER` is this engine's own.

## `-ini:<File>:[<Section>]:<Key>=<Value>`

Sets one ini value from the command line, before any class reads its config.

```
UT3.exe DM-Deck -ini:Engine:[SystemSettings]:MaxMultisamples=1 -ini:Game:[Engine.GameInfo]:GoreLevel=2
```

- `<File>`: `Engine` (or `System`), `Game` (or `User`), `Input`, `UI`, `Editor`, `Compat` for the main inis; any
  other name is `<Game><File>.ini` in the game's Config folder (`Weapon` is `UTWeapon.ini`).
- The value is stored like any other and is written out with the ini.
- A value with spaces: put the whole switch in double quotes.
- The quality bucket is a different switch, Epic's `-CompatScale=<1..5>`, which retail's exe has too. It replaces
  `[SystemSettings]` with the bucket's values after the inis are read, so `-ini:` values for that section do not
  survive it; `tools/dev/set-quality.py` writes a bucket plus single overrides into a run tree instead.
- Retail's exe has no `-ini:`. An A/B run against it changes the files of both trees the same way.

## Where the game writes: its own folder

Everything the game writes (inis, profiles and saves, logs, screenshots, the local shader cache) goes into the
game's own folder, and mods are found in `UTGame\Published\CookedPC` there. Retail does that only with
`-nohomedir`; here it is the default, so several copies of the game never share state and a test never touches a
player's real profile.

| Switch | Effect |
|---|---|
| (none) | the game folder (retail's `-nohomedir`, which is still accepted) |
| `-usehomedir` | `My Documents\My Games\Unreal Tournament 3`, retail's default: a player's existing profile and installed mods are used (`-installed` is Epic's name for the same) |
| `-USERDIR=<folder>` | that folder as the user folder; relative to `Binaries`. Several instances from one game folder each get their own |

What to keep in mind: the game folder must be writable (not under `Program Files` without rights), and a mod
installer that writes to My Documents needs `-usehomedir` or its files moved to `UTGame\Published\CookedPC`.

## `WHEREAMI` and `TELEPORT <x> <y> <z> [<yaw> [<pitch>]]`

Console commands (the console, a key binding, an exec file given with `-exec=`).

- `WHEREAMI` prints the local player's position and view as `<x> <y> <z> <yaw> <pitch>` (world units with one
  decimal; yaw 0..65535, pitch -32768..32767) on the console, on the screen and in the log as
  `Cheat: WHEREAMI ...`.
- `TELEPORT` with those five numbers puts the player back exactly there: the pawn, or the camera of a spectator.
  Without yaw and pitch the view is kept. `TELEPORT` alone is the script's `CheatManager.Teleport`.
- Allowed in a standalone game and for the host of a listen server. A network client and a dedicated server
  refuse unless `[Engine.GameEngine] AllowNetCheats=True` (a harness sets it with `-ini:`; never in a shipped ini).
- Retail's exe has neither. Its equivalent is the script cheat `BugItGo <x> <y> <z> <pitch> <yaw> <roll>` (note the
  order), which this engine runs too: an A/B against retail pins the view with `BugItGo`.

## `AFTER <seconds> <command>`

Runs the command as the first local player once the world's game time has gone on that many seconds. An exec file
runs before the player's pawn exists, so commands that need it are given this way:

```
God
AFTER 1.5 TELEPORT 1408 1536 -752.8 37052 0
AFTER 1.8 AllWeapons
AFTER 2.0 SwitchWeapon 5
AFTER 3.2 StartAltFire
```

Each command is checked when it runs, as if typed then. Game time stops while the game is paused; with
`-benchmark` it advances 1/30 s a frame, so the commands land on the same frames every run. The match itself
starts once the player's character is built, which waits for its textures in real time (0.3 to 0.4 s of game time
in `DM-Deck?NumPlay=1?QuickStart=1` on Mesa's software renderer): a `TELEPORT` before the log's `START MATCH` puts
the pawn down on another frame, and it may rest a fraction of a unit higher or lower. The log has
`Cheat: AFTER <time>: <command>` when one is given and `Cheat: AFTER runs <command>` when it runs.

## Bots

A test has no bots unless bots are what it tests: one bot is enough to make two runs differ.

| URL | Result |
|---|---|
| `Map?SpectatorOnly=1?NumPlay=0` | a free camera and an empty map: the still, pinned views of A/B runs |
| `Map?NumPlay=1` | the player alone, with a pawn (the match waits for nobody with `?QuickStart=1`) |
| `Map?NumPlay=6?QuickStart=1` | a bot match that starts at once: the map and mod census |

Without `NumPlay` a deathmatch fills up with bots to the map's recommended player count.
