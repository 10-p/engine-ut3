# PhysX 2.7 (Windows reference build only)

Used when `UT3_WITH_PHYSX2=ON`. Binary-only AGEIA SDK; not part of the portable build.

- `*/include/` and `lib/win32/` — headers and import libraries of PhysX 2.7.2 from Epic's March 2007 source drop
  (`Development/External/PhysX/SDKs`). Epic's January 2008 binaries and the retail game run PhysX 2.7.3, whose SDK
  is in none of the drops, so `Foundation/include/NxVersionNumber.h` is set to 2.7.3 by hand: the core DLL accepts
  only its own version number, and the engine stamps cooked physics data with it. The engine compiles against the
  2.7.2 headers unchanged and produces the same cooked data and the same frames as Epic's executable.
- The DLLs (`PhysXLoader.dll`, `PhysXCore.dll`, `NxCooking.dll`, `NxCharacter.dll`, `PhysXLocal/PhysXLoader.dll`)
  come from the January 2008 drop's `Binaries`; `tools/dev/mkrun.sh` copies them into the run tree.
- `PhysXLoader.dll` is delay-loaded, as in Epic's projects: `InitGameRBPhys` loads `PhysXLocal/PhysXLoader.dll`
  first so that the core DLL beside the executable is used and no PhysX system software has to be installed.
- The double-buffered scene wrapper (`Nxd`) is absent, so the build sets `SUPPORT_DOUBLE_BUFFERING=0`, the path the
  consoles use.
