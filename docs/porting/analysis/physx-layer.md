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

- The suspension is a row of the solver, measured on the library itself (next section): its force grows with
  the body's solver iteration count and is not a plain spring. The fit that stood here before (4.35 x spring
  number x compression) held for the vehicles it was fitted on and put a car 3 to 4 units too high.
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
| Scorpion | 28 | within 5 % | turns in a little later, squats a third more under throttle |
| Hellbender | 36 | within 10 % | |
| SPMA | 63 | 12 to 17 % faster | |
| Goliath | 12 until the turn ends (the reference then strikes something) | within 2 % | a moving turn at the reference's rate; on the spot 2.25 times too fast (below) |

A match of ten bots on DM-Deck made 3,006 bodies and 1,046 joints (ragdolls) in 4,591 steps without a message
from PhysX. `NXCOMPAT_LOG=1` prints PhysX's messages and one line of counts per scene.

## What the 2.7.3 library does, call by call

The PhysX 2.7.3 SDK for Linux (32-bit libraries and headers, in `../epic-sources/phys-x-sdk.zip`; evaluation
licence, so it is unpacked beside the repository and never shipped) runs on this machine. `tools/dev/physcall`
builds one program of single calls against it and against the layer and compares the numbers step by step
(`run.sh`, 92 cases); `tools/dev/physcall/probes` holds the programs that vary one thing at a time, from which
the laws below were read. Each law reproduces the library's numbers to five or six digits.

**A soft row.** Joint drives and wheel suspensions are rows of the solver with a spring k and a damper c. With
the step h, the row's response K (what a unit impulse changes of its velocity), s = h k + c, a = h K s and
q = 1 / (1 + a), one pass over the row is

    v = q v + (1 - q) (target velocity - 0.7 (h k / s) error / h)

The solver makes one pass per solver iteration of the body (the larger count of a joint's two bodies), then
integrates the positions, then makes one more pass without the error term. So a drive's strength grows with the
iteration count (0.7 times a plain spring at one iteration, 2.8 at four, 5.5 at eight), it takes 70 % of the
error per pass at most, its damper always acts, and it is stable at any stiffness. PhysX 3.4 solves a spring row
once and exactly: the layer gives it the spring and damper that leave the same velocity as the N passes
(`NpDrive`), and makes the pass after the integration itself (`PostStep`).

**Joint drives** (`NxD6Joint`):
- position bit: the soft row; the drive velocity counts only if the velocity bit is set too (linear and slerp);
- velocity bit alone: a rigid velocity motor, whatever spring and damper say;
- twist and swing with the velocity bit: rigid motors, with or without the position bit;
- the error of a twist is 2 sin(angle / 2), of a swing sin(angle): a swing drive is weakest near 180 degrees;
- the joint's x axis is its axis (twist), y its normal (swing 1), z the third (swing 2); a drive angular velocity
  turns the second body the other way round than its sign says;
- a slerp drive differs from a swing drive by a few per cent at 30 degrees and by a third at 150 with a damper.
  The layer gives a slerp drive as a twist and a swing drive; that difference is open.

**Dominance groups** act on joints as on contacts: of two jointed bodies, the one in the lower group is not moved
through the joint. PhysX 3.4's groups are for contacts only; the layer sets the joint's mass scales.

**Wheel suspension** (`NxWheelShape`): the same soft row, pushing only, along the suspension or the ground's
normal, with the error

    radius + travel - (skin width of the wheel + skin width of what it stands on) + target value - distance

(the target value is a length, not a share of the travel). A shape without a skin width of its own has the
library's (`NX_SKIN_WIDTH`). The force does not depend on `NX_WF_UNSCALED_SPRING_BEHAVIOR`. A wheel on a
kinematic body does nothing. The wheels of a body are passed over in turn, pass by pass.

**Equal already:** a body's linear and angular damping (v times 1 - d h per step), every force mode in one step
and in sub-steps (a force acts in every sub-step of the frame), the cap on angular velocity, sub-steps as the
engine asks for them.

**Angular limits of a D6 joint** (`probes/limit-law.cpp`, `probes/limit-swing.cpp`; physcall's `limit` and
`upright` cases, 24 of them, equal to five decimals). A limit is a row like a drive's, with these differences:
- Its measure is the tangent of a quarter of the angle: the gap is `tan(limit/4) - tan(angle/4)`. The row acts
  when the gap is below 0.025 (about 5.7 degrees before a small limit), and beyond the limit.
- It aims at a speed towards the limit of `0.7 x gap / h`: a body turning faster is slowed to that, so it closes
  0.175 of the remaining gap (in angle) per step and arrives without passing; one beyond the limit is moved back
  at the same rate. PhysX 3.4 turns freely up to its limit and stops there.
- With a spring and damper the row is soft exactly as a drive's is (`s = h k + c`, `q = 1 / (1 + h K s)`, target
  times `h k / s`): the limit holds less, and a torque pushes the body past it to where the passes balance it,
  several times nearer than the same spring would in PhysX 3.4.
- It only ever slows the approach, counted over the whole step: the passes before the bodies move and the pass
  after. That last pass aims at the same speed when the body is short of the limit, and at no speed when beyond.
- The row sees the step's torques: the library adds forces to the velocities before its rows run.
- Twist has a row at each end. One swing limited alone is the same row about its axis, to either side. Both
  swings limited make a cone with one row, about the line the joint's axis is tilted around; its limit in that
  direction is `1 / (cos^2 / first + sin^2 / second)` in the same measure (15 degrees halfway between limits of
  10 and 30, where an ellipse has 13.4). An axis that is not tilted has no direction and no row.

The layer runs these rows itself (`NpD6Joint::StepLimits`, the last pass in `PostStep`), as changes of the
bodies' turning before and after PhysX 3.4's step. A limit with a spring is that row alone (the axis is free in
PhysX 3.4's joint); a hard limit keeps PhysX 3.4's own limit at it (half as wide again for a cone, whose shape
differs) for what the row cannot hold within a step, a contact pushing through it.

This is the joint that keeps a vehicle upright (`RB_StayUprightSetup`: both swings limited to 5 degrees with a
spring of 450 and a damper of 20 on the Manta): before, a vehicle tilted freely to the limit and met a weak
spring there. The Manta's pitch under full thrust is now the reference's (-951 against -940 units; -1290 before).

**Measured and not yet followed by the layer:**
- The tire across its rolling direction, without the clamped model (what the game's vehicles use):
  `probes/wheel-lateral.cpp`, a body on four wheels with its centre of mass at the height of the ground (the
  first probe, `wheel-tire.cpp`, tipped its body over and measured that). What is established:
  - It is a row that takes a share of the sideways speed at the wheel, not a force bounded by the load: with the
    game's kind of numbers (stiffness 20,000) a sideways speed of 1 or of 10 is down to 2 % after one step, and a
    spin of 3 radians a second is gone in one step. The layer's fitted tire (a force of 1.6 x value x load) lets
    the same body slide and spin on for many steps: vehicles "rotate too much", and a yaw kick turns the Manta 13
    degrees where the reference stops it at once.
  - In the first step after rest the share is the same for every speed, with or without forward speed. For a weak
    tire (stiffness 200, where nothing else interferes) what remains is `exp(-0.006536 (N + 1))` for N solver
    iterations: N passes and one more, each wheel taking `a / (1 + a)` of the speed per pass with
    `a = 9.64e-6 x stiffness x extremum value` at this body (independent of the body's mass, so the row's
    strength goes with the load).
  - Only the stiffness factor and the extremum value count; the extremum slip, the asymptote's slip and value,
    the forward speed, the suspension and the spring flag do not. The impulse the wheel reports is something
    else: curve value x load x step, the clamped model's bound, whichever model runs.
  - Not understood yet: the steps after the first. Sliding purely sideways the loss per step then swings between
    two sizes around a constant (as a force would give); with forward speed it shrinks with the square of the
    slip angle. And what the constant 9.64e-6 is made of (the step, the wheel's radius and mass and gravity were
    not varied).
  The clamped model is a plain bound: a loss of curve value x load x step per wheel and step.
  The layer's tire is still the one fitted to whole vehicles.
- A frame that is no whole number of sub-steps (the engine never asks for one): the library keeps the rest for
  the next frame in another way than the layer.
- Mass worked out from a box and a capsule together is 5 to 7 % off in inertia.
- Bodies rest in a surface by the skin width (0.05 of a unit box at the library's default); in the layer on it.

## What is open

- The Goliath's turning (below) and the tire in general. The hover board is compared (`hoverboard.txt`, the
  player riding: within 2 % of the reference in place and speed through 13 s); the other hover and flying
  vehicles, the Leviathan and the Darkwalker's legs have not been run.
- Ragdolls: drives, dominance and joint limits now follow the library; the slerp drive at large angles does not
  yet, and no ragdoll's motion has been compared as a whole.
- A hovering Manta kicked about its own axes (`phystest/manta-tilt.txt`): a pitch kick is answered as on the
  reference; a roll kick tilts it 30 to 36 % further (4.8 degrees against 3.5), and a yaw kick turns it 13
  degrees where the reference stops it within a step. Both go with the sideways force of its hover wheels'
  tires: the tire law, below.
- Cloth and fluids are not in the layer.
- Collision data is cooked again at every load (1,723 convex hulls in 0.12 s on vCTF-Sandstorm, 0.17 s in a
  browser): no cache yet.
- Skin width: PhysX 3's rest offset is left at 0, so bodies rest on a surface where PhysX 2 let them sink in by
  the skin width (the 4 units between the libraries' rays and the engine's own trace are the same either way).


## The one change inside the library

`Thirdparty/PhysX34` is NVIDIA's source with one change (marked `engine-ut3` in
`GeomUtils/src/pcm/GuPCMContactConvexCommon.h`): contact generation of a convex, a sphere or a capsule against a
mesh leaves out a triangle that has no area. Levels have triangles whose three corners lie on one line to within
a rounding step (DM-Morbias: corners 5.12 and 7.36 along one edge, the third 3e-7 off it). Cooking keeps them:
its cleaner drops a triangle only when its area is exactly zero. Turned into a hull's frame such a triangle can
come out exactly flat, its normal is then not a number, and a hull of more than 32 corners looks its support
point up in a table with that normal: a read far outside the table (the crash when Krall gibs landed on that
triangle; one match in four). physcall's `sliver` case holds 48 hulls of 64 corners against that triangle at
96,000 orientations: the 2.7.3 library and the layer keep every body's pose finite; the library without the
change crashes within the case.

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
