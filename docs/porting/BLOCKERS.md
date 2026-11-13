# Open items

| Item | Where it bites | Plan |
|---|---|---|
| Retail maps and script packages do not load | script here is at patch-1.1 level; retail carries 2.1 script, one-byte bytecode sizes, older property grouping and `TMap` | plan step 5 |
| Reference physics is PhysX 2.7.2, retail is 2.7.3 | no drop has the 2.7.3 SDK and the 2.7.2 headers do not fit the 2.7.3 core. Cooked physics data in retail packages is stamped 2.7.3 and will be cooked again on every load; simulation differs slightly from retail | acceptable for a reference until physics is replaced; a 2.7.3 SDK (headers, `NxQuickLoad.lib`) would close it |
| No double-buffered PhysX scene (`Nxd`) in the reference | the library is in no drop for 2.7; the build takes the console path (`SUPPORT_DOUBLE_BUFFERING=0`), so scene writes during simulation are not deferred | watch for it in step 5 with retail maps |
| A/B covers ExampleGame only | Epic's prebuilt `UTGame.exe` cannot load retail 2.1 content; retail `UT3.exe` becomes the reference in step 5 | plan step 5 |
| A/B frames come from the X screen, at whatever moment the run is stopped | fine for still views; no pinned camera or fixed time step yet | add a fixed-step, scripted-view mode when step 5 needs moving scenes compared |
| The client window ignores `-ResX/-ResY` under wine without a window manager | both executables behave the same, so comparisons hold | cosmetic |
| Crash after a critical error | `appError` during map load is reported correctly, then the shutdown path faults in `FOutputDevice::Logf` | low priority |
| 3 shaders of Epic's cache count as legacy | shader types that exist only in UnrealEd; unused by the game | none needed |
| Why Epic's exe gives `UTUIDataStore_Content` the default header on a full build | this tree's source would inherit `UIPrivate` from the Engine parent compiled in the same run; the compiler now ignores a parent in another package, which reproduces Epic's headers | understood only by its effect |
| `UTEditor` not built | `UTEditorEngine::PostScriptCompile` writes the ini entries for a mod author's mutators and weapons after `make`; the package's other classes need UnrealEd | split the package when mod authoring matters |
| SpeedTree | no SDK in any drop | compiled out until the alternative after step 8 |
| FaceFX | source for 1.61 (2007) and 1.74 (2011); retail uses 1.71 | step 5 |
| Bink | engine glue only in the 2013 tree | step 5, Windows reference only |
| Debug channel constants | `DebugServerDefs.h` values are ours, so Epic's Unreal Console tool will not connect | low priority |
| Game splash, icons | the launcher's resources (`.rc`, icons) are not built into the exe | cosmetic |
