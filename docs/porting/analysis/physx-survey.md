# PhysX: what is on this machine, and what the engine needs

Survey of November 2026, for plan step 9 (physics from a PhysX that has source). Read-only findings; nothing here
was built unless it says so.

## What exists

- **No PhysX 2.x core source exists anywhere here**: not in any Epic drop, not in the archives below. The Nx API
  cannot be built from source for Linux or for wasm.
- `../epic-sources/physx/` (52 MB) was an interrupted unpack of the archive.org item `phys-x-sdk`: a truncated
  `PhysX SDK.zip` and the item's metadata, every byte of it also inside the complete file. Deleted.
- `../epic-sources/phys-x-sdk.zip` (696 MB) is the complete item: 20 installers of AGEIA's and NVIDIA's binary
  SDKs, 2.6.4 to 2.8.4, all of the 2.x "Nx" API. Worth having from it:

| Member | What it gives |
|---|---|
| `PhysX_2.7.3_SDK_Core.exe` | the Windows SDK of retail's exact version: headers and import libraries (the reference build links 2.7.2 because nothing else was at hand). No `NxQuickLoad.lib` (Epic's own): convex data would be cooked again at load |
| `PhysX_2.7.3_SDK_CoreLinux_deb.tar.gz` (also 2.7.2, and rpm) | AGEIA's Linux i386 binaries: `libPhysXCore.so.1`, `libNxCooking.so.1`, `libNxCharacter.so.1`, `libPhysXLoader.so.1` (GCC 4.1.2, stripped; cloth, fluids, wheel shapes inside), with headers that know `LINUX`. Epic's own stale `CMakeLists.txt` of 2008 linked these. The loader finds the core through `$HOME/.PhysX.conf` or `/etc/PhysX.conf` |
| the 2.8.x installers | from 2.8.1 the character controller's source; nothing the engine uses |

- Licences: AGEIA's and NVIDIA's end user agreements, none of them open. The Linux packages are licensed "for
  evaluation, testing and non-commercial production purposes" and forbid decompiling. They can serve as an A/B
  reference on this machine; they cannot go into anything that is handed out.
- Later Epic drops ship PhysX 2.8.4 as binaries only (2011, 2013: Windows, consoles, Android, Mac; no Linux; Flash
  is a stub). UE 4.0 (2014) is on PhysX 3.3 and builds it for Linux and for HTML5 with Emscripten: its
  `Runtime/Engine/Private/PhysicsEngine/` (12,000 lines), `Collision/PhysXCollision.cpp` and `Vehicles/` are the
  worked example of this engine's physics on the Px API.
- The sibling `engine-ut2004` recovered its physics library (Karma) by decompiling it to portable C
  (`10-p/metoolkit-karma-decomp`), keeps MathEngine's prebuilt Linux archives as the A/B reference arm and has a
  third arm without physics. PhysX 2.x is several times that size, C++, and its licence forbids it.

## What the engine uses of PhysX 2.7 (`WITH_NOVODEX`)

36 files, about 13,000 lines inside the guard, 2,000 of them naming Nx types: 309 distinct identifiers, 288 methods.

| Area | Use |
|---|---|
| SDK, scenes | `NxPhysicsSDK`, `NxScene` (42 methods): actors, joints, cloth, fluids, materials, compartments, `simulate`/`fetchResults` on a separate thread with a fixed time step and an own scheduler, group and pair filtering |
| Actors and shapes | `NxActor` (48 methods): poses, velocities, kinematic moves, forces, mass, sleeping, dominance; box, sphere, capsule, plane, convex, triangle mesh, height field, wheel shapes; CCD skeletons |
| Joints | `NxD6Joint` only (drives, limits, breaking), one pulley joint, the spring-and-damper effector |
| Cooking | convex, triangle mesh, cloth mesh; Epic's QuickLoad format for convexes (`USE_QUICKLOAD_CONVEX`) |
| Cloth | `NxCloth` (about 55 methods: attach, tear, pressure, positions, raycast) |
| Fluids | `NxFluid`, emitters, particle data (the two fluid particle modules) |
| Vehicles | `NxWheelShape` (motor, brake, steer, suspension, tire functions, contact) in `UnSVehicle.cpp`, `UTVehicle.cpp` |
| Queries | one asynchronous scene query (`raycastAnyShape`), `NxShape::raycast`, `NxCloth::raycast`; overlaps and sweeps are Unreal's own |
| Callbacks | contact report and contact modify, notify, allocator, output stream, memory streams |
| Not used | force-field objects, the character controller |
| A trap | `UnNovodexSupport.cpp` reads and writes the reference count inside `NpTriangleMesh`/`NpConvexMesh` by assumed layout |

Cooked data in packages (`ULevel::CachedPhysBSPData`, the static mesh and per-triangle stores,
`URB_BodySetup::PreCachedPhysData`, brush and cloth caches) carries a version (`NX_PHYSICS_SDK_VERSION | 15`); on a
mismatch the engine cooks again at load from the geometry it stores, which is what any other library relies on.
Without `WITH_NOVODEX` there are no rigid bodies, ragdolls, vehicles, cloth or constraints; walking works, because
the convex face and edge data Unreal's own collision uses is in the packages.

## Routes

| Target | Route |
|---|---|
| Windows reference | move to the 2.7.3 SDK (retail's): cooked triangle meshes then load as they are |
| Linux i686 | AGEIA's 2.7.3 Linux binaries as the reference arm (`USE_QUICKLOAD_CONVEX=0`, no double buffering): physics on Linux at once, and a second platform for A/B numbers. Local use only |
| Web, and every build that is handed out | open-source PhysX 3.4 (it still has `PxCloth` and CPU particles; 4.x dropped both; UE 4.0 shows 3.3 under Emscripten) behind a layer that gives the engine the part of the Nx API it uses: an estimated 8 to 12 thousand lines (3 of declarations for about 95 types, the rest implementation), against rewriting 2,000 Nx lines in 36 files as UE4 did. Near 1:1: actors, shapes, materials, D6 joints, cooking, the raycast, contact callbacks, filtering. Own work: the wheel shape (a raycast wheel with tire functions), the pulley joint, the spring effector, the stepping model (one thread on the web). Optional: cloth without tearing and pressure, fluids left out |

The solver differs from 2.7 whatever is done, so vehicles and ragdolls are tuned against the reference: record
what crosses the boundary (poses, velocities, contacts, wheel contacts, joint drives) on both sides, frame by
frame, as `engine-ut2004` does for Karma.
