# PhysX 2.7 (Windows reference build only)

Used when `UT3_WITH_PHYSX2=ON`. Binary-only AGEIA SDK; not part of the portable build.

- `*/include/` and `lib/win32/` — headers, import libraries and the static `NxQuickLoad.lib` of PhysX 2.7.2, from
  Epic's March 2007 source drop (`Development/External/PhysX/SDKs`).
- The run tree takes `PhysXCore.dll`, `NxCooking.dll` and `NxCharacter.dll` (2.7.2.5) from the same drop's
  `Binaries`, and `PhysXLocal/PhysXLoader.dll` from the January 2008 drop (`tools/dev/mkrun.sh`). That loader uses
  the core DLL beside the executable, so no PhysX system software has to be installed. `PhysXLoader.dll` is
  delay-loaded, as in Epic's projects, because `InitGameRBPhys` chooses which loader DLL to load.
- The retail game runs PhysX 2.7.3, and no drop has that SDK for Windows. The PhysX 2.7.3 SDK for Linux (the
  evaluation SDK of `epic-sources/phys-x-sdk.zip`, not in the repository) has headers that serve both platforms.
  Where they are found (`UT3_PHYSX273_SDK`, by default the folder `tools/dev/physcall/run.sh` unpacks them to), the
  reference build is 2.7.3: those headers, and import libraries made at build time from `def273/`, the export
  lists of the retail game's own `PhysXLoader.dll`, `NxCooking.dll` and `NxCharacter.dll`; the run tree then takes
  the retail game's DLLs (`tools/dev/mkrun.sh`). `NxQuickLoad` (a static library of the 2007 drop, for 2.7.2) is
  left out there: the engine makes its convex meshes the ordinary way (`USE_QUICKLOAD_CONVEX=0`). Without those
  headers the build is 2.7.2 throughout, as before: cooked physics data stamped by 2.7.3 (retail packages) counts
  as out of date and is cooked again on load, and the results differ from retail's in places (terrain: a box
  pressed onto a height field falls through it on 2.7.2 and not on 2.7.3; physcall `stack.terrain.pressed`).
- The double-buffered scene wrapper (`Nxd`) is absent, so the build sets `SUPPORT_DOUBLE_BUFFERING=0`, the path the
  consoles use.
