# The PhysX 2 calls on PhysX 3.4: what the layer does, and what the A/B record shows

The engine's physics code is written against PhysX 2.7 ("Nx"), which exists as Windows binaries. `Source/NxCompat`
gives that code the same calls over PhysX 3.4 built from source (`Thirdparty/PhysX34`), for every platform that
has no PhysX 2: Linux and the web. `UT3_WITH_PHYSX3=ON` selects it. The Windows reference build keeps PhysX 2.7
and is the side the numbers are compared with.

## How the two are compared

`Source/Engine/Src/UT3PhysTest.cpp` runs a script of timed commands (spawn an actor, drive a vehicle with fixed
inputs, push it) and writes a record every frame: the body's place, turn and velocities, each wheel's contact,
suspension travel, spin, slips, contact force and impulses, and once per actor what the library was given and
made of it (mass, inertia, centre of mass, gravity, dampings). Both builds run it on a dedicated server with
`-benchmark`, so every frame has the same length. `tools/dev/phystest/run.sh px|ref <script>` runs one side;
the scripts are beside it.

## What the record has shown so far (Scorpion on vCTF-Sandstorm)

| Number | PhysX 2.7 | Layer, first | Layer, now | What it was |
|---|---|---|---|---|
| A body just made | asleep where it was put | awake, falls | asleep | PhysX 3 wakes a body when its filtering is reset or it is placed; the layer puts a sleeping body back to sleep |
| Terrain | holds | everything falls through | holds | the engine gives the height field a negative column scale (a mirrored field); PhysX 3 has no such scale and says nothing: the layer makes the field with its columns in reverse order |
| Mass | 26.0777 | 17.3646 | 26.0777 | PhysX 2 counts wheel shapes in a body's mass: the numbers fit a cylinder of the wheel's radius, as wide as that radius |
| Inertia | 36.827, 47.514, 78.338 | 12.18, 25.69, 33.08 | 36.827, 49.333, 76.519 | the same; two axes are still 4 % and 2 % off (their sum is equal) |
| Wheel load at rest | 424, 412, 236, 128 (as reported) | 60, 59, 59, 45, hull on the ground | 187, 184, 186, 141 | the suspension law: PhysX 2's force fits spring and damper times the square root of the mass per wheel; what it reports as contact force is about 2.27 times the force that holds the car |
| Height at rest | 213.2 | 197.6 | 198.4 | open: the car still sits about 15 units low, nose down |

## What is open

- Vehicles are not tuned: the rest pose above, and the driven part of the script moves neither side (a vehicle
  without a driver does not take throttle on the reference either: the script needs a driver).
- The tire model (forces from slip) has not been compared at all.
- The reported contact force and impulses are not yet in PhysX 2's units.
- Free fall differs by about 6 % in the velocity the engine reads per frame; not looked into.
- Cloth and fluids are not in the layer. Joints (ragdolls, constraints) have not been compared.
- Collision data is cooked again at every load (1,723 convex hulls in 0.12 s on vCTF-Sandstorm): no cache yet.
- Skin width: PhysX 3's rest offset is left at 0, so bodies rest on a surface where PhysX 2 let them sink in by
  the skin width.
