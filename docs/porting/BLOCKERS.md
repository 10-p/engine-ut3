# Open items

| Item | Where it bites | Plan |
|---|---|---|
| Retail maps and script packages do not load | script here is at patch-1.1 level; retail carries 2.1 script, one-byte bytecode sizes, older property grouping and `TMap` | plan step 5 |
| `windows-ref` not built | D3D9Drv (needs a d3dx9_35 import library), PhysX 2.7 (2.7.2 headers, 2.7.3 DLLs: version match unconfirmed; `Nxd` double buffering absent) | plan step 4, second half |
| No A/B harness yet | screenshot and log comparison against Epic's prebuilt binaries | plan step 4, second half |
| `UTEditor` not built | `UTEditorEngine::PostScriptCompile` writes the ini entries for a mod author's mutators and weapons after `make`; the package's other classes need UnrealEd | split the package when mod authoring matters |
| SpeedTree | no SDK in any drop | compiled out until the alternative after step 8 |
| FaceFX | source for 1.61 (2007) and 1.74 (2011); retail uses 1.71 | step 5 |
| Bink | engine glue only in the 2013 tree | step 5, Windows reference only |
| Debug channel constants | `DebugServerDefs.h` values are ours, so Epic's Unreal Console tool will not connect | low priority |
| Game splash, icons | the launcher's resources (`.rc`, icons) are not built into the exe | cosmetic |
