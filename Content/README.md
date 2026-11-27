# Content

What every game folder adds to the retail install, at the place it goes there. `tools/cook.py` copies this folder
into each game folder it cooks, as it stands; nothing else in the repository is game data.

| File | What it is | Where it comes from |
|---|---|---|
| `Binaries/wxRC`, `Binaries/wxRes`, `Binaries/EditorRes` | UnrealEd's window layouts (XRC), pictures and icons | Epic's January 2008 drop (`ue3-2008-01-main-3717-utgame/UnrealEngine3/Binaries`), which this repository's UnrealEd matches; retail's are older |
| `UTGame/CookedPC/OnlineSubsystemPC.u` | Our script package (the local online subsystem standing in for GameSpy) | `UT3 make` in a development tree (`tools/dev/mkrun.sh ut3-min-linux build-native`): `UTGame/Script/OnlineSubsystemPC.u` |
| `UTGame/GLCache/ProgramPairs.bin` | The OpenGL renderer's list of shader pairs play draws with, linked while a level loads | grown by `tools/dev/pairs-census.sh` and `tools/dev/map-census.sh` in `../run/ut3-retail-linux2`, and with the pairs players met (`tools/dev/glpairs.py add`) |

Each compile of a script package has its own GUID, and a server refuses a client whose copy differs: every game
folder, run tree and page carries this one `OnlineSubsystemPC.u`. When the script changes, compile it, copy the new
package here in the same commit, and cook again. A grown shader pair list is copied here the same way.
