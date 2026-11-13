# Test switches and position commands

Names and formats are the same as in the other engines of the frontend (engine-uc2 and its siblings), so one
harness drives them all.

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

## Bots

A test has no bots unless bots are what it tests: one bot is enough to make two runs differ.

| URL | Result |
|---|---|
| `Map?SpectatorOnly=1?NumPlay=0` | a free camera and an empty map: the still, pinned views of A/B runs |
| `Map?NumPlay=1` | the player alone, with a pawn (the match waits for nobody with `?QuickStart=1`) |
| `Map?NumPlay=6?QuickStart=1` | a bot match that starts at once: the map and mod census |

Without `NumPlay` a deathmatch fills up with bots to the map's recommended player count.
