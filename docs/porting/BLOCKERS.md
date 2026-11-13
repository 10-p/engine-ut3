# Open items

| Item | Where it bites | Plan |
|---|---|---|
| Front end past the first screen | both exes stop at the CD key prompt on a fresh profile; menus, character customization, the campaign flow and the HUD have not been walked or compared | enter the key by hand once (or find where retail stores it), then script the walk |
| Shader compiling needs D3DX | mod materials compile only in the Direct3D build (`d3dx9_35.dll`); the null-driver build, Linux and the web have no HLSL compiler yet | plan steps 5.1 and 7 (load-time recook, vkd3d-shader candidate) |
| A/B views | still, paused views of two maps and the front end's first screen; no moving scene with a fixed time step, no vehicles, no terrain or SpeedTree map | add views as renderer work touches them |
| Warning counts against retail per map | the census runs on the null renderer, which retail's exe does not have; only spot runs were compared | a rendered retail census on the real GPU if a map misbehaves |
| `UWeb` natives unchecked at run time | written and layout-checked against retail's exe; the web admin has not been started (no `Web` folder in the install) | when WebAdmin matters |
| Mod behaviours compared with retail only at the log level | game classes, merged files and character builds match; no play-through comparison | spot checks as mods are used |
| Multisampling not compared | retail's exe draws black with 4x MSAA under wine's software GL | A/B on the real GPU |
| Screen quad and Bink shader types are not in the null-driver build | `ScreenRendering.cpp` is only referenced from the Direct3D driver, so the linker drops it from `windows-min`; 5 cached shaders are skipped there | none needed |
| Native behaviour only retail has | reconstructed from script, not yet checked against retail: Titan Pack classes (`UTLinkGenerator` and `UTSlowField` have no native tick yet; Betrayal team checks; Eradicator target), achievements (`UTProfileSettings`; which byte `IncrementGetALife` counts in is a guess), the achievement list rows of `UTUIDataProvider_AvailableContent`, `UTUIDynamicOptionList` | compare with retail `UT3.exe` when the game runs (steps 5f to 5i) |
| Natives that do nothing yet | `UTVehicle.SetMaxRadius`, `UTVehicle.VehicleHudCoordsFixup` (what retail changes is unknown); `UIDataStore_OnlineGameSearch.AddOfflineServer` / `AddJoinableOfflineServer` (the online service is gone); `UIScene` mouse bounds are stored, not applied to the cursor | as above |
| Members retail drives natively and nothing sets yet | `WorldInfo.bWithinDemoPlayback`, client-side demo recording flags (`Actor.bClientDemoRecording`, `bRepClientDemo`, `PlayerController.bClientDemo`), `Controller.FailedMoveTarget` / `MoveFailureCount`, `CoverLink.PerchWallHeight` / `PerchWallNudge` | demos: with step 5g; the rest when a use shows |
| UnrealEd sources are behind | `Cascade` and others still use the main line's particle LOD model and removed classes; UnrealEd is not built | when an editor matters |
| Main-line content (ExampleGame) | packages of version 513 to 530 load, but hold data for features this engine no longer has (spawn modules, fractured meshes, fluid surfaces) | it was the smoke test until retail content loads; retire it then |
| Reference physics is PhysX 2.7.2, retail is 2.7.3 | no drop has the 2.7.3 SDK and the 2.7.2 headers do not fit the 2.7.3 core. Cooked physics data in retail packages is stamped 2.7.3 and will be cooked again on every load; simulation differs slightly from retail | acceptable for a reference until physics is replaced; a 2.7.3 SDK (headers, `NxQuickLoad.lib`) would close it |
| No double-buffered PhysX scene (`Nxd`) in the reference | the library is in no drop for 2.7; the build takes the console path (`SUPPORT_DOUBLE_BUFFERING=0`), so scene writes during simulation are not deferred | watch for it in step 5 with retail maps |
| The client window ignores `-ResX/-ResY` under wine without a window manager | both executables behave the same, so comparisons hold | cosmetic |
| Crash after a critical error | `appError` during map load is reported correctly, then the shutdown path faults in `FOutputDevice::Logf` | low priority |
| Why Epic's exe gives `UTUIDataStore_Content` the default header on a full build | this tree's source would inherit `UIPrivate` from the Engine parent compiled in the same run; the compiler now ignores a parent in another package, which reproduces Epic's headers | understood only by its effect |
| `UTEditor` not built | `UTEditorEngine::PostScriptCompile` writes the ini entries for a mod author's mutators and weapons after `make`; the package's other classes need UnrealEd | split the package when mod authoring matters |
| SpeedTree | no SDK in any drop | compiled out until the alternative after step 8 |
| FaceFX | source for 1.61 (2007) and 1.74 (2011); retail uses 1.71 | step 5 |
| Bink | engine glue only in the 2013 tree | step 5, Windows reference only |
| Debug channel constants | `DebugServerDefs.h` values are ours, so Epic's Unreal Console tool will not connect | low priority |
| Game splash, icons | the launcher's resources (`.rc`, icons) are not built into the exe | cosmetic |
