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

## What the records have shown

On vCTF-Sandstorm, beside a vehicle factory, on level ground (the pads themselves hold the factories' own vehicles,
which throw a second one into the air in both builds).

| Number | PhysX 2.7 | Layer at first | Layer now | What it was |
|---|---|---|---|---|
| A body just made | asleep where it was put | awake, falls | asleep | PhysX 3 wakes a body when its filtering is reset or it is placed; the layer puts a sleeping body back to sleep |
| The static world, probed on a grid | | terrain held nothing | equal to the unit | the engine gives a height field a negative column scale (a mirrored field); PhysX 3 has no such scale and says nothing: the layer makes the field with its columns in reverse order. Both libraries then answer rays alike, 4 units under the engine's own trace |
| Mass (Scorpion) | 26.0777 | 17.3646 | 26.0777 | PhysX 2 counts wheel shapes in a body's mass: the numbers fit a cylinder of the wheel's radius, as wide as that radius. Hellbender, SPMA and Goliath match to the last digit too |
| Inertia (Scorpion) | 36.827, 47.514, 78.338 | 12.18, 25.69, 33.08 | 36.827, 49.333, 76.519 | the same; two axes are 4 % and 2 % off (their sum is equal), under 1 % for the other vehicles |
| Suspension travel at rest (Scorpion) | 9.21, 9.21, 8.41, 8.41 | on its hull | 9.30, 9.33, 8.51, 8.54 | the spring law, below |
| Height and pitch at rest | 68, 77 | 54, bouncing | 68, 76 | the same, and wheels that each cancelled the whole sideways speed |
| Speed 0.4 s after full throttle | 160 | 28 | 175 | the wheel's spin, below |
| Heading after a 0.7 s turn at speed | -7,500 | -4,900 | -6,950 to -8,200 | the tire across |

**The wheel as PhysX 2.7 has it** (fitted; none of it is in a document):

- Spring force = 4.35 x spring number x (compression + target value x (travel + radius)); damper about twice
  4.35 x damper number x closing speed. Not scaled by mass (five vehicles from 26 to 196 units of mass give 4.31
  to 4.65). The same at 20, 30 and 60 frames a second, and within 5 % with a physics step 40 % shorter: a
  constant, not something of the step.
- A wheel on the ground has no spin of its own: its rim runs at the ground's speed plus what the motor torque
  times the inverse wheel mass adds in the step. The car gains exactly that (each wheel moves its share, the
  body's mass over the wheel count), as far as the tire function allows. The slip reported is the step's gain
  over the faster of rim and ground, not below 1.5 units a second. A wheel whose car hits a wall stops with it.
- The tire function rises in a straight line to its extremum (about 1.2 times the line through it), then falls
  as its own curve. In the clamped model its value times the load is the most the tire holds; in the other
  model its value times 4.35 times the stiffness.
- The contact force and impulses it reports are not in plain units (the forces of a car at rest add up to 0.95
  to 1.13 of its weight); the layer reports the forces it applies.

**Where the vehicles stand** (the same script on both builds: drop, pull away, turn, coast, reverse, stop; the
furthest the two are apart in 4.6 s of driving):

| Vehicle | Apart | Speeds | Open |
|---|---|---|---|
| Scorpion | 57 | within 5 % | turns in a little later, squats a third more under throttle |
| Hellbender | 36 | within 10 % | |
| SPMA | 63 | 12 to 17 % faster | |
| Goliath | 12 until the turn ends (the reference then strikes something) | within 2 % | a moving turn at the reference's rate; on the spot 2.25 times too fast (below) |

A match of ten bots on DM-Deck made 3,006 bodies and 1,046 joints (ragdolls) in 4,591 steps without a message
from PhysX. `NXCOMPAT_LOG=1` prints PhysX's messages and one line of counts per scene.

## What is open

- The Goliath's turning (below); hover and flying vehicles, the Leviathan, the Darkwalker's legs have not been run.
- Ragdolls and constraints run, but their motion has not been compared (joint limits and drives are mapped by the
  book, not by a record).
- Cloth and fluids are not in the layer.
- Collision data is cooked again at every load (1,723 convex hulls in 0.12 s on vCTF-Sandstorm, 0.17 s in a
  browser): no cache yet.
- Skin width: PhysX 3's rest offset is left at 0, so bodies rest on a surface where PhysX 2 let them sink in by
  the skin width (the 4 units between the libraries' rays and the engine's own trace are the same either way).


## The tire limit without the clamped model: what the Goliath's records say

The reference's own wheel report (`W` lines: slip, load, impulses) during `goliath.txt` fits one formula in every
phase, along the wheel and across it, although the Goliath is not on the clamped friction model:

    reported impulse = tire function's value at the slip (slope 1.2 below the extremum) x load x step

| Phase | Wheels | Reported over formula |
|---|---|---|
| pulling away (6.18 to 6.62 s) | middle left, along | 1.04, 1.04, 1.02, 1.01, 1.00, 0.99, 0.98 |
| mid-turn (6.985 s), along | three left wheels with loads 750, 728, 620 and one slip | 0.98 each: the impulses are in proportion to the loads |
| mid-turn, across | the middle wheels (full grip) and the four steering wheels | within 15%, with the engine's grip scale (3% while the tracks differ) inside the tire function's values |
| the end of the turn (7.32 to 7.39 s) | loads of 1,850 to 2,140 on the outer side | along 0.92, across 0.82 |

A tire function's stiffness (250 along, 20,000 across) does not show in the reported impulses at all. The body
gains 1.5 to 1.7 times the momentum that the reported impulses along account for while it pulls away (six wheels,
four steps between two records): the layer's limit without the clamped model is therefore **1.6 x value x load**,
along and across (`NpUnclampedLoadScale`), which is numerically what the earlier stiffness-based limit
(4.35 x 250) gave a Goliath standing on its static load.

| Model | Pulling away | Yaw in a moving turn (reference -626, -1524 at 7.0, 7.2 s) | Turn on the spot (reference -6,500 units/s) | SPMA, furthest apart |
|---|---|---|---|---|
| before: stiffness-based limits (across: 4.35 x 20,000, in effect no limit) | within 2% | -159, -515 (a third) | -680 (a tenth) | 48 |
| load-based without the factor | two thirds of the speed | -218, -841 | | |
| stiffness-based along, load-based across | within 2% | -444, -1504 | | |
| **now: 1.6 x value x load both ways** | within 2% | -452, -1519 | -14,600 (2.25 times) | 63 |

Scorpion and Hellbender (clamped model, untouched) stay at 28 and 36 units. Open:

- **On the spot the Goliath now turns 2.25 times too fast** (`goliath-spin.txt`), where before it hardly turned.
  The reference's tracks slip more there than the model's; what holds it back (a larger share of the load across
  the wheel than along it, or something outside the tires) is the next thing to find, with both Goliath scripts.
- In `goliath.txt` the reference comes to rest within a tenth of a second after the turn (its speed falls from
  171 to 38 units/s in two steps while the wheels report driving impulses: no tire does that; the hull strikes
  something of the site). The layer's Goliath, on a slightly different line, passes that place: the records
  after 7.3 s of that script cannot be compared.
- The factor's origin is not known (the report's unit, or a second push from the solver's friction rows).
