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
the scripts are beside it. A script can name its map (`# map <name>`), record an actor it did not make (`tag`),
list what stands around one (`near`) and probe the static world under one (`probe`); a record line ends with
whether the body is awake.

## What the records have shown

On vCTF-Sandstorm, beside a vehicle factory, on level ground (the pads themselves hold the factories' own vehicles,
which throw a second one into the air in both builds). The Leviathan does not fit there (it is 1,100 units
across and stood on the factory's Viper and in the structures behind): its script drives the one on its own
factory's pad in WAR-Torlan_Leviathan.

| Number | PhysX 2.7 | Layer at first | Layer now | What it was |
|---|---|---|---|---|
| A body just made | asleep where it was put | awake, falls | asleep | PhysX 3 wakes a body when its filtering is reset or it is placed; the layer puts a sleeping body back to sleep |
| The static world, probed on a grid | | terrain held nothing | equal to the unit | the engine gives a height field a negative column scale (a mirrored field); PhysX 3 has no such scale and says nothing: the layer makes the field with its columns in reverse order. Both libraries then answer rays alike, 4 units under the engine's own trace |
| Mass (Scorpion) | 26.0777 | 17.3646 | 26.0777 | PhysX 2 counts wheel shapes in a body's mass: the numbers fit a cylinder of the wheel's radius, as wide as that radius. Hellbender, SPMA and Goliath match to the last digit too |
| Inertia (Scorpion) | 36.827, 47.514, 78.338 | 12.18, 25.69, 33.08 | 36.827, 49.333, 76.519 | the same; two axes are 4 % and 2 % off (their sum is equal), under 1 % for the other vehicles |
| Suspension travel at rest (Scorpion) | 9.21, 9.21, 8.41, 8.41 | on its hull | 9.30, 9.33, 8.51, 8.54 | the spring law, below |
| Height and pitch at rest | 68, 77 | 54, bouncing | 68, 76 | the same, and wheels that each cancelled the whole sideways speed |
| Speed 0.4 s after full throttle | 160 | 28 | 175 | the wheel's spin, below |
| Heading after a 0.7 s turn at speed | -7,500 | -4,900 | -7,290 | the tire across |

**The wheel as PhysX 2.7 has it** (none of it is in a document; all of it is now measured on the library itself,
next section):

- The suspension is a row of the solver: its force grows with the body's solver iteration count and is not a
  plain spring.
- A wheel on the ground has no spin of its own: its rim runs at the ground's speed plus what the motor torque
  times the inverse wheel mass adds in the step, less what the brake takes.
- The tire is two more rows, with or without the clamped friction model. A tire function's stiffness is the
  strength of the row; its value at the slip times the load is what the wheel reports, and the clamped
  model's limit.
- The contact force a wheel reports, and the load its tire works with, are the suspension's of the step before.

**Where the vehicles stand** (the same script on both builds: drop, pull away, turn, coast, reverse, stop; the
furthest the two are apart in 5 s of driving; `tools/dev/phystest`):

| Vehicle | Apart | What differs |
|---|---|---|
| Scorpion | 32 | pulls away wheel for wheel as the reference (spin, slips, loads to three digits); 4 % further round after 0.3 s of turning; then both strike the site at 800 units/s and come away turned 5 % apart |
| Hellbender | 35 | the same picture |
| SPMA | 3 | |
| Goliath, driving and turning | 11 | the strike at 7.3 s as the reference's since the contacts are made by the older generator (the end of this document) |
| Goliath, turning on the spot (`goliath-spin.txt`) | 1 | |
| Manta kicked about its axes (`manta-tilt.txt`) | 3 while hovering | a roll kick tilts it 5 % further (it was a third); a yaw kick is stopped as on the reference |
| Manta flying a line (`manta.txt`) | 13 through take-off and the first turn | then both fly into a structure at 850 units/s: the reference stops there, the layer's Manta comes away from it |
| Viper (`viper.txt`) | 7 until it grazes a rock at 1,240 units/s | it comes to rest turned 0.2 degrees from the reference's heading and so meets the rock 4 units deeper: the reference glances off (it keeps 400 units/s and flies on), the layer's is stopped |
| Raptor, Cicada, Fury (flying up, ahead, a turn, down) | 12 to 54 over 4,000 units of flight | apart only once they come down |
| Nemesis, Paladin, Scavenger | 9, 37, 23 | |
| Nightshade, Darkwalker | 153, 263 | identical to within 1 unit for the first second of flight, then both builds run onto a raised platform at 700 units/s and come off it differently (below) |
| Leviathan, on its own pad | 282 | rests, sleeps and wakes as the reference; pulls away faster and tops out 5 % higher (open, below) |

The two builds' frames do not fall on the same instants (3 ms apart in these runs), so a scripted command can
take effect a frame later on one of them: the ranges above are with and without that frame.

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
- a slerp drive that pulls to a pose is three soft rows, one per axis e of the frame it pulls to. With (v, w) the
  quaternion of the second body's joint frame in that frame, a row's error is `2 v.e` and it turns about
  `w e + v x e`, the rate of that error: its reach shrinks with the cosine of half the angle about its own axis,
  which is what tells it from a swing drive at large angles (`probes/drive-slerp.cpp`; a third stronger at 30
  degrees with a damper, 13 times at 150). The row keeps its axis and response for the pass after the
  integration. The layer runs these rows itself (`NpD6Joint::StepSlerp`): the drives that pull ragdoll bones to
  an animated pose (a pawn's hit reactions, the hover board's rider) are of this kind. With a target speed that
  is not zero the slerp drive behaves otherwise (partly a rigid motor) and is still given as twist and swing.

**Dominance groups** act on joints as on contacts: of two jointed bodies, the one in the lower group is not moved
through the joint. PhysX 3.4's groups are for contacts only; the layer sets the joint's mass scales.

**Wheel suspension** (`NxWheelShape`): the same soft row, pushing only, along the suspension or the ground's
normal, with the error

    radius + travel - (skin width of the wheel + skin width of what it stands on) + target value - distance

(the target value is a length, not a share of the travel). A shape without a skin width of its own has the
library's (`NX_SKIN_WIDTH`). The force does not depend on `NX_WF_UNSCALED_SPRING_BEHAVIOR`. A wheel on a
kinematic body does nothing. The wheels of a body are passed over in turn, pass by pass. The pass after the integration takes back
of a body that is parting what the passes before it gave (the row's sum over the step never pulls): without that a
hover vehicle whose suspension lengthens step by step rose a fifth too fast (physcall `wheel.raise`). A
suspension pushed in to its end is a stop: once the ground is nearer than the wheel's radius the approach is taken
up within the step but for a share of what is left to the radius less the two skin widths, where the body comes to
rest: 0.7 of it in the step that meets the stop and 0.3 in each one after (physcall `wheel.bottom`: the body's
height is within 2.5 mm of the library's from the step the stop is met, and equal at rest; with a twentieth per
step, as it was, a heavy vehicle took two seconds to come down and one that fell asleep first stood high). A wheel
at its stop reports the ground at its rim (the engine draws the wheel from that), and a load 5 to 8 % under the
library's. Driven, rolling, braked and sliding on its stops a body moves as the library's to 1.5 to 2.5 %
(`tire.bottom.*`).

**A ledge** (physcall `ledge`: a body on four wheels, a hover vehicle's or a car's, runs onto a step in the
ground). Up to what the suspension takes the two libraries agree. Where the ground rises under a wheel by more,
so that the wheel is past the end of its travel from one step to the next:
- the body is moved back, 0.7 of the way per step, and gains no speed from it: a body on soft springs that runs
  onto a ledge of 0.35 with a travel of 0.3 is 0.12 higher after one step and still has no speed upwards. The
  layer gave it the speed that would carry it there (1.2 to 1.8 a second) and it flew up, its hull met the ledge
  and it was thrown back;
- the spring is pushed in no further than its travel (the layer's kept growing with the ground's nearness);
- a ray that starts inside a box (or a hull, a sphere, a capsule) does not meet it: the wheels behind, whose
  rays start below the ledge's top once the body is tilted, go on standing on the ground under the ledge, and
  the body rides on tilted. PhysX 3.4 answers such a ray with that shape at no distance.
With these the soft body's height and tilt follow the library's within 2 cm and 0.03 through the whole run; a
body on stiff springs is within 6 mm in the first steps and gains its speed upwards twice as fast in the first
two (0.49 against 0.28 after two steps, equal after five).

**Tires** (`probes/wheel-lateral-vary.cpp`, which varies one thing from its command line, and
`probes/wheel-directions.cpp`; physcall's `tire` cases, 169 of them: bodies on four wheels sliding, rolling,
braked, driven, steered, on tracks, dropped, on slopes, pressed down). On the ground a wheel has two directions:
along is square to the axle and to the ground's normal, across is square to that and the normal. The velocity is
the body's at the point on the ground. The rim's speed is the ground's speed along the wheel when the step
starts plus `motor torque x inverse wheel mass x h`, less the brake's `brake torque x inverse wheel mass x h`
(a brake stops the rim and no more); with the axle speed override it is the speed given. The slips:

    along   (speed along - rim's speed) / max(|rim's speed|, 1)
    across  atan2(speed across, all the rest of the velocity)

"All the rest" counts a fall too: a wheel that lands has almost no angle, a wheel that stands a quarter turn.
A tire function's value V at a slip x is `ev (t + t^2 - t^3)`, `t = x / extremum slip`, up to the extremum, the
smooth step from `ev` down to the asymptote's value between the two slips, and the asymptote's value beyond.
What the wheel reports as its impulses is `V x load x h` each way, against the slip, whatever the rows give.
The load is the force the suspension gave in the step before, its pass after the integration included: a
wheel's first step on the ground has no tire, and a body that wakes has one step without.

*Without the clamped model* (tanks, hover vehicles) each direction is a soft row. One pass gives it the impulse

    -(v + b) / (K + g)        g = h / (6.5545e-8 x stiffness factor x V x load)

with v the row's velocity (the forces of the step already in it) and K what a unit impulse changes of it. The
solver makes one pass more than the body's iteration count, over the wheels last made first, each wheel's
suspension before its tire.
- The patch holds to a place on the ground while it is within the skin width (`NX_SKIN_WIDTH`) of it. Then V is
  the function's extremum value, whatever the slip, and every pass but the first asks 0.7 of the offset back
  within the step (`b = 0.7 offset / h`). The offset grows by the patch's velocity after the passes times h.
- Further away the tire lets go for one step: the place becomes the patch, V is the function at the slip, b is 0.
  After such a step the offset is h times the velocity that one more pass, made as holding tires and without b,
  would leave (a pass that is tried only).
- Across, this is all. Along, a wheel whose rim turns never holds: its row pulls the body's speed towards the
  rim's with V at the slip. A wheel that does not turn (braked to a stop, or an axle speed of 0 given) holds
  along as it does across.
- Slipping both ways at once, the two values are scaled down together until
  `(V across / ev across)^2 + (V along / ev along)^2 = 1`; the holding rows are not.

So the stiffness factors the game gives (20,000 across, 250 along a Goliath's wheel, 20,000 both ways parked)
set how much of a slip a step removes: with 20,000 nearly all of it at rest, a share that grows with the slip
angle at speed.

*With the clamped model* (cars) each direction is a row without give: a pass gives it `-v / K` (along: the
difference to the rim's speed), the row's sum over the passes staying within `V x load x h`. Nothing is held,
the stiffness factors do nothing, the two values are not scaled together, and the slip angle is taken with the
step's forces in the velocity (a wheel that stands has gravity's part and so no angle).

**Rows see the step's forces.** The solver starts from velocities that already hold gravity and every force
given for the step. The layer's wheel rows are made before PhysX 3.4's step, so they add both themselves
(`NpStepGain`): a body pressed down sinks at the library's rate (it sank 60 % faster on gravity alone).

**Skin width.** Two shapes are let into each other by their skin widths and held there: a box rests 0.05 inside a
plane at the default 0.025 each, and the engine makes its own shapes that much larger to make up for it. PhysX 3.4
says the same with a rest offset below zero, which the layer gives every shape (`NpShape::ApplySkin`), and the
scene's threshold for friction is wider by two skins so that a contact made that far further out still rubs.
With it physcall's contact cases under dominance groups equal the library to five digits, a body that arrives at
a wall is taken up over three or four steps as on 2.7 (not in one), and a body put on the ground slides its
first five steps without friction as there. In the game every hull was 1.25 to 2.5 units fatter than on the
reference before: a Viper that grazes a rock at 1,270 units/s on the reference was caught and pinned by it.

**Hulls are grown by the skin width.** The engine cooks every hull with `NX_CF_INFLATE_CONVEX`, and the 2.7.3
cooker then moves each face out by the cooker's skin width (0.025, so 1.25 units; more across a steep edge): a ray
meets a slab 0.025 above its points, and a box rests 0.025 nearer to it than two skins would leave it (physcall
`surface`). PhysX 3.4 has the same under `PxConvexMeshCookingType::eINFLATION_INCREMENTAL_HULL` with
`PxConvexFlag::eINFLATE_CONVEX`, which the layer's cooker now uses when the flag is asked for: ray and rest
heights equal to four digits on a slab, a wedge and a steep hull.

**Mass from shapes.** A capsule weighs as a cylinder of its whole length (height plus two radii), not as a
cylinder with two half spheres: physcall `mass` equals to seven digits for a box and a capsule together, a sphere
and a hull (a wedge's inertia is 0.4 % off: the two cookers grow it differently).

**Sleep** (physcall `sleep`, 96 cases):
- `putToSleep` on a new body (the engine does that to every body it makes): the body stays asleep through
  everything the engine then sets up: centre of mass, inertia, mass, dampings, groups, solver count, body flags,
  a new place, a joint, shape groups, flags and places, every wheel setter, a new shape, a static shape made in
  it. It also stays asleep with its box or hull inside a plane, a box, a hull or a triangle mesh, and on top of
  another sleeping body. Asked before a step has passed, 2.7 calls it awake; the layer says asleep at once.
- A force, a torque or a force at a point that may wake (`addForce`'s last argument, true by default) starts the
  time to sleep again, even a force of nothing, and so does `wakeUp`: a body pushed every step never falls
  asleep. A force that may not wake leaves the time running. The layer's forces are kept for the step and woke
  only a body that slept: a hover vehicle, which its own forces hold up every tick, fell asleep 0.4 s after it
  touched down, still tilting.
- A velocity given to a body is no reason to be awake. A sleeping body wakes (in the next step) when the speed is
  above 0.15 or the spin above 0.14 (`NX_DEFAULT_SLEEP_LIN_VEL_SQUARED`, `..._ANG_...`, or the body's own), and
  stays asleep below; a slow body given its own velocity again every step falls asleep when it would have.
  PhysX 3.4 wakes for any velocity but zero and starts the time again.
- A new place (`setGlobalPosition`) does not start the time again either.
- A body resting on its wheels falls asleep (25 to 56 steps after it was dropped, with the engine's thresholds
  or the library's own); the layer's wheel impulses woke it every step, so no parked vehicle ever slept. The step
  in which a body falls asleep differs by up to 17 (PhysX 3.4's test is on the speeds of the last steps added
  up, 2.7's is not known): a body still bobbing on soft springs can stop 6 mm from where the reference does.
- The wheel of a sleeping body goes on reporting what it stood on.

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
- Landings: where a suspension bottoms out within a step the layer stops it after the passes, the library within
  them; the bodies' velocities differ by a few per cent for a step or two (physcall `tire.drop.*`).
- A ledge met at a slant by a hover vehicle past its travel (`ledge.high.hover.slant`): the turn it takes differs
  in the first steps (0.34 against -0.73 about the line of travel).
- A frame that is no whole number of sub-steps (the engine never asks for one): the library keeps the rest for
  the next frame in another way than the layer.
- A small motor torque moves a body 13 to 25 % less than on the library (`tire.big.motor`, `tire.small.motor.weak`:
  torques of 2 on wheels of 0.4 and of 1.8; with 20 and more the two agree to 2 %).
- A hull pushed out of a triangle mesh it was made in keeps a tenth of the speed the library leaves it
  (`sleep.in.mesh.hull.awake`; the places agree).
- A body that has been put to sleep in the same frame takes a waking force on the library without waking.

## What is open

- A Nightshade and a Darkwalker follow the reference to within a unit until they run onto the edge of a raised
  platform (50 units high) at 700 units a second, 1.3 s into their drive (`nightshade.txt`, `darkwalker.txt`);
  from there the two builds part: the reference loses more speed there (388 against 556 units a second after the
  edge) and turns less. A wheel that meets a ledge is as the library's now (physcall `ledge`), and the Goliath,
  the Nemesis and the Manta came closer with it; what a hovering hull does on such an edge at that speed is not
  compared at the level of single calls yet.
- The Leviathan (`leviathan.txt`: the one on its factory's pad in WAR-Torlan_Leviathan) rests as the reference's
  and falls asleep and wakes in the same frames, but pulls away faster (243 against 190 units a second after
  1.3 s of full throttle), tops out 5 % higher and brakes later, with the same slips and impulses reported by its
  wheels. A body built like it and driven by single calls (physcall `heavy`: 208 of mass, six wheels of 1.8,
  springs of 50, the engine's tire curve, a torque that grows) is 24 % slower on the layer than on the library
  while it stands on the ends of its suspension under the game's gravity, and 3 to 5 % slower with small wheels,
  with half the gravity or with springs that carry it; the layer's rear wheels then report a third more load
  than the library's. The two levels do not agree, and neither is explained.
- Ragdolls: drives (slerp too), dominance and joint limits follow the library; no ragdoll's motion has been
  compared as a whole.
- Cloth and fluids are not in the layer.
- Collision data is cooked again at every load (1,723 convex hulls in 0.12 s on vCTF-Sandstorm, 0.17 s in a
  browser): no cache yet.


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

## Contacts: PhysX 3.4's older generator

`goliath.txt`, `scorpion.txt` and `hellbender.txt` drive into something of the vehicle factory's site near the end
of their turn (the Goliath's speed falls from 494 to 172 units/s within a frame at 7.3 s). With PhysX 3.4's
default contact generation (PCM) the Goliath came away from that turning at 1.09 radians a second where the
reference has 0.70, and ended 890 units of heading further round.

physcall's `strike` cases are a box of a hull's size sliding into a wall. Head-on and at 30 degrees the two
libraries leave the same speeds and spin within a tenth. At a shallow angle (9 degrees, friction 0.7,
restitution 0.3) they did not:

| | speed along the wall | speed off the wall | spin |
|---|---|---|---|
| PhysX 2.7.3 | 2.34 | -1.54 | -0.95 |
| PhysX 3.4, PCM | 1.06 | -2.36 | -0.49 |
| PhysX 3.4, PCM, contact offset 0.002 | 2.07 | -2.03 | -0.93 |
| PhysX 3.4, the older generator | 2.30 | -1.68 | -1.05 |

PCM answers with points spread over the face that is nearly parallel to the wall; 2.7 and 3.4's older generator
with the corner that struck. The layer's scenes therefore turn PCM off (`NxCompatScene.cpp`;
`NXCOMPAT_PCM=1` in the environment keeps it, to compare). Every other physcall case gives the same numbers
either way, the sliver case included; the generator costs 18 % more time in that case (48 hulls of 64 corners on
a mesh) and nothing measurable in a match. With it the Goliath's whole script stays within 8 units of the
reference (heading -2,535 against -2,461 at the end), and Scorpions dropped on six pads rest within 7 units
(11 before).

Still different: 2.7 takes three or four steps to take up a body that arrives at a wall (it lets it into the skin
width first), 3.4 one; and a body put exactly on the ground slides five steps on 2.7 before friction starts.
