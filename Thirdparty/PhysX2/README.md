# PhysX 2.7 (Windows reference build only)

Used when `UT3_WITH_PHYSX2=ON`. Binary-only AGEIA SDK; not part of the portable build.

- `*/include/` and `lib/win32/` — headers, import libraries and the static `NxQuickLoad.lib` of PhysX 2.7.2, from
  Epic's March 2007 source drop (`Development/External/PhysX/SDKs`).
- The run tree takes `PhysXCore.dll`, `NxCooking.dll` and `NxCharacter.dll` (2.7.2.5) from the same drop's
  `Binaries`, and `PhysXLocal/PhysXLoader.dll` from the January 2008 drop (`tools/dev/mkrun.sh`). That loader uses
  the core DLL beside the executable, so no PhysX system software has to be installed. `PhysXLoader.dll` is
  delay-loaded, as in Epic's projects, because `InitGameRBPhys` chooses which loader DLL to load.
- Epic's January 2008 binaries and the retail game run PhysX 2.7.3, and no drop has that SDK. The 2.7.2 headers do
  not fit the 2.7.3 core: with the version number forced, `NxQuickLoad` crashes and `createHeightField` fails. So
  this build is 2.7.2 throughout. Two consequences: cooked physics data stamped by 2.7.3 (retail packages) counts
  as out of date and is cooked again on load, and simulation results are close to but not the same as Epic's
  executable.
- The double-buffered scene wrapper (`Nxd`) is absent, so the build sets `SUPPORT_DOUBLE_BUFFERING=0`, the path the
  consoles use.
