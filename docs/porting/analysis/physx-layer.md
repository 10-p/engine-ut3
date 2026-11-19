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
`-benchmarkfps=30 -fixedseed`: every frame has one length and the random numbers one seed, so a build's run
repeats to the byte and the two builds' frames fall on the same instants. (A server ignores `-benchmark`: its
frames followed the clock, the frame that loads a vehicle was 0.13 s long on one run and 0.28 s on another, and
the same build gave 1,555, 1,073 and 1,115 units "apart" for the Cicada in three runs. The record says so now
when a frame's length changes.) `tools/dev/phystest/run.sh px|ref <script>` runs one side; the scripts are
beside it. A pawn that is a ragdoll has a line for every body of it (`R`, and once `S`: what the library holds
for each body's shapes); `compare-bodies.py` lines the two sides' bodies up (`ragdoll.txt`, run with
`PHYSTEST_CLIENT=1`). A script can name its map (`# map <name>`), record an actor it did not make (`tag`),
list what stands around one (`near`) and probe the static world under one (`probe`); a record line ends with
whether the body is awake.

A vehicle is driven by the player in its seat (`PHYSTEST_CLIENT=1`: `player`, `ride <class> <ahead> <up>`, keys
held and released, the view turned; `drive-<vehicle>.txt`). The older `drive` verb sets a driver without the
engine ever giving the wheels their driven tires: everything it drove ran on parked tires (stiffness 20,000 where
a driven Manta has 0 and a Scorpion the clamped model). The record then also has what the game's own vehicle code
works with each frame (`V`: the speed ahead it reads, the throttle it has ramped to), each wheel's contact as the
library reports it (`C`), what the library was given for each wheel (`D`, again when the tires change), the
scene's timing (`T`) and, on request, the library's shapes around an actor (`shapes`, `H`). `verdict.py` judges
a course frame by frame; `near` with a large radius lists every colliding actor of a map, which is how a place
is found that has nothing standing in it (vCTF-Sandstorm has no clear circle wider than 950 units at the level
the game is played on: the courses are short and keep to terrain south of one factory's pad, east of that
factory's own Viper).

Single calls are compared by `tools/dev/physcall` (the 2.7.3 library for Linux against the layer, the same
program on both). `compare.py` allows a value 1 % of the range its own column has in the reference's case: a
line mixes speeds of hundredths with loads of hundreds, and one range for the whole line hid a car creeping down
a slope.

`tools/dev/certify-physics.py` runs all of it (the calls, the driven courses, the ragdoll) against stated
tolerances and ends with one verdict; see "The certificate".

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

**Where the vehicles stood with the scripted driver** (the same script on both builds, step for step: drop, pull
away or take off, turn, coast, come down or stop; the furthest the two are apart over the whole script;
`tools/dev/phystest`). These runs used the `drive` verb, so the wheels had their parked tires on both builds, and
several of the scripts met something on the site; they compare the two libraries on equal terms but not the
game as played. The courses driven by the player are in "The certificate".

| Vehicle | Apart | What is known of it |
|---|---|---|
| SPMA | 3 | |
| Goliath, driving and turning; turning on the spot (`goliath-spin.txt`) | 21; 0 | |
| Manta kicked about its axes (`manta-tilt.txt`) | 6 | |
| Nemesis | 14 | |
| Leviathan, on its own pad | 21 | it was 282: rests, sleeps, wakes, pulls away and stops as the reference since the stops are rows of the passes |
| Hellbender, Scorpion | 42, 68 | pull away wheel for wheel as the reference; both strike the site at 800 units/s and come away turned differently |
| Paladin, Fury, Scavenger | 56, 65, 67 | |
| Manta flying a line (`manta.txt`) | 128 | 16 through take-off and the first turn, then both fly onto a raised platform |
| Nightshade, Darkwalker | 184, 188 | within a unit for the first second of flight, then both run onto a raised platform at 700 units/s |
| Raptor | 212 | 8 at rest (it settles turned 0.5 degrees otherwise), 42 after 4,000 units of flight, apart once it comes down |
| Viper (`viper.txt`) | 987 | 2 until it strikes a rock at 1,230 units/s: the reference is stopped there (141 units/s after), the layer's glances off (1,076) |
| Cicada | 1,095 | rests on its hull turned 0.1 degrees from the reference; a kick as it lifts off (6 degrees of roll, 23 units) that the reference does not have; 59 through the flight, apart once it comes down |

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
suspension pushed in to its end is a stop: a row of its own in the passes, after the wheel's spring, that only
pushes. Once the ground is nearer than the wheel's radius the approach is taken up within the step but for a share
of what is left to the radius less the two skin widths, where the body comes to rest: 0.7 of it in the step that
meets the stop and 0.3 in each one after. The stop has a pass after the integration as the spring has: it ends
what approach is left and takes back of a parting what it gave (physcall `wheel.bottom`: with the stop made once,
after the passes, the load a landing wheel reports was 44,000 off the library's 121,000 in the step of the
landing; as a row with its pass after, 800). A wheel at its stop reports the ground at its rim (the engine draws
the wheel from that). A body whose wheels all stand on their stops (a Leviathan: springs of 50 under 200 of mass)
is held level by them while its tires pull: with the stop made after the passes the tires' rows saw a body free
to pitch and gave it a quarter less speed, and the wheels reported a third more load than the library's
(physcall `heavy`: the body's speed is within 1.5 % now; how the six stops share the load still differs, 520 to
1,120 where the library has 620 to 860, the sum equal). Driven, rolling, braked and sliding on its stops a body
moves as the library's to 1.5 to 2.5 % (`tire.bottom.*`).

**A ledge** (physcall `ledge`: a body on four wheels, a hover vehicle's or a car's, runs onto a step in the
ground). Up to what the suspension takes the two libraries agree to millimetres. Where the ground rises under a
wheel by more, so that the wheel is past the end of its travel from one step to the next:
- the stop's row asks for the speed that takes the wheel 0.7 of the way back in the step. The body's other rows
  see that speed in the passes (the springs behind push against the turn it gives the body), the body moves with
  it, and the stop's pass after the integration takes it back: a body on stiff springs is 0.026 higher and tilted
  0.022 after the first step on a ledge of 0.35 with a travel of 0.3 on both libraries, and keeps a twelfth of
  the speed that carried it there (0.13 a second);
- that pass is one sweep over the wheels, the last made first, each wheel's spring and then its stop: the
  library's body comes out of the first step turning about its length at -0.148 (the wheels of one side were
  taken first), the layer's at -0.144;
- a body that already stands on its stops is thrown when one wheel meets a ledge, on both libraries (soft
  springs, a ledge of 0.3 at 3 units a second: 1.90 a second upwards on the library, 1.96 on the layer): the
  other stops push back for good what the one wheel's way back turns the body by;
- the spring is pushed in no further than its travel;
- a ray that starts inside a box (or a hull, a sphere, a capsule) does not meet it: the wheels behind, whose
  rays start below the ledge's top once the body is tilted, go on standing on the ground under the ledge, and
  the body rides on tilted. PhysX 3.4 answers such a ray with that shape at no distance.
Through a run onto a high ledge the height follows the library's within a millimetre, the tilt within 0.002 and
the speed upwards within 0.04 a second (it was 0.27). Where a
wheel's ray grazes the ledge's edge the two libraries can see the ledge a step apart, or one sees the ledge's
side where the other sees its top, and the runs part (`ledge.high.hover.slant`, `ledge.high.soft`, where the tops
of the suspensions are level with the ledge's top: cases kept as they are, with others beside them that are clear
of it).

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
solver makes one pass more than the body's iteration count, over the wheels last made first; in a pass every
wheel's suspension (and stop) comes before any wheel's tire. With each wheel's tire straight after its own
suspension, as the layer had it, a tire's row saw the body half way through the suspensions of the pass, turning
under the first wheel's push, and a small motor torque moved a body 13 to 25 % less than on the library
(`tire.big.motor`, `tire.small.motor.weak`: equal now, with twenty other cases).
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
- How wheels that all stand on their stops share a load (physcall `heavy.*.loads`), and the turn a body comes
  out of its first step on a high ledge with about its width (0.04 against the library's 0.16).
- Landings on tires: the bodies' velocities differ by a few per cent for a step or two (physcall `tire.drop.*`).
- A frame that is no whole number of sub-steps (the engine never asks for one): the library keeps the rest for
  the next frame in another way than the layer.
- A hull pushed out of a triangle mesh it was made in keeps a tenth of the speed the library leaves it
  (`sleep.in.mesh.hull.awake`; the places agree).
- A body that has been put to sleep in the same frame takes a waking force on the library without waking.

**The probe must be set up as the engine sets the library up.** The engine turns the library's "adaptive force"
off (`NX_ADAPTIVE_FORCE`, `UnPhysLevel.cpp`); physcall did not, and with the library's default a body that
touches N static actors takes 1/N of gravity and of the forces given to it in a step. A body on four wheels that
stand on the ground and on a slab (two actors) rests 0.018 higher and its wheels report half their load; on
three actors a third, on five a fifth; a second shape of one actor does not count (physcall `stand`, `perch`,
`near`, which exist because of it). Every reference case with a ledge was taken that way until physcall set the
parameter: the low and middle ledges, 0.08 from the layer before, are 0.004 from it now.

**A body's hull and its wheels** (physcall `skid`: a body on driven wheels with a skid under its nose, or on four
wheels and its belly; smooth and rubbing, clamped tires and soft, 4, 8 and 16 solver iterations). PhysX 2.7 solves
a body's contacts and its wheels in one pass; PhysX 3.4 knows nothing of the wheels. The layer runs the wheels'
rows before PhysX 3.4's step, and with them the hull's contacts of the step before as rows that hold and rub but
give nothing (what they would give, PhysX 3.4 gives in its step):
- The points of a patch are taken in the order they stand on the shape (x, then y, then z): which wheel of a
  pair carries more follows it (132 and 155 on the library).
- A patch rubs at two of its points, each within the friction times all the patch is held with (below).
- What holds the hull is seen in every pass, after the tires. What rubs is seen in the body's last pass alone,
  before the clamped tires and before the tire of the body's first wheel. That is a fit: clamped tires behave
  as if they saw the friction throughout, soft tires as if one wheel saw it once, and a body on four soft tires
  and its belly stays where it is on the library.
The pull away of every case is within 0.4 of the library's speed (1.9 to 3.4 without the rows); the loads
reported at rest within 1.5 to 4 %.

**Friction** (physcall `rub`: a body sliding with materials as the engine makes them, on a face, two feet, an
edge, one ball, two and three balls). In both libraries a patch of two or more points rubs at two of them, each
within the friction times all the patch is held with: a box on its face or on an edge slows twice as fast as a
ball. A body at rest holds against more than that; a moving one does not. PhysX 2.7 counts a patch per pair of
shapes: a body on two or three balls slows as on one. PhysX 3.4 joins every pair of shapes between two bodies
into one patch for its solver (twice the friction) unless the pair's contacts are shown to the program before
they are solved: the layer asks that for every pair.

**A hull that is a box** (physcall `hullbox`). The engine reads a cooked hull back and makes a box shape of one
with eight corners and twelve triangles on three axes (`RepresentConvexAsBox`); box against box is parted gently
where a hull is thrown (`overlap`, `sunk`). The 2.7 cooker grows a box by its skin into a box however it is
turned, and past some 25 across its result is a little out of true and stays a hull. Both come from its hull
grower's rules, which PhysX 3.4's copy of that grower now has ("Changes inside the library"): a turned box comes
out of the layer as it does out of 2.7, in all 124 lines of the search over sizes and turns.

**A car that stands** (physcall `rock`: a body with a Scorpion's mass, inertia and wheels, dropped and left for
six seconds, braked or not, level and on slopes). On level ground both come to rest alike. With the clamped
model the slip along the wheel counts what the step's forces add, as the angle across does: a braked car on a
slope has gravity's part as its slip and is held (the layer took the motion alone, let the wheel go, caught it a
step later, and the car crept down at a step's fall). On a slope across its length the library's car creeps
0.002 a second sideways; the layer's stands.

**A wheel's ray** starts a hair (0.001) above the wheel's top: a ray that starts inside a box, a hull, a sphere
or a capsule does not meet it on PhysX 2.7, and one that starts exactly in a surface does. A ray that ends on a
face that looks sideways (the side of another vehicle, of a ledge the body comes to tilted) pushes along that
face's normal on both libraries, and a body sliding into such a face is slowed alike (physcall `steep`).

## The certificate

`tools/dev/certify-physics.py` (`-keep` judges the last records). At the end of stages 2 to 4 of
`physics-closing.md` it says **not certified**: the single calls pass with their residuals recorded
(`tools/dev/physics-recorded.txt`), the courses and the ragdoll do not yet (stages 5 and 6):

```
calls (the retail game's PhysX 2.7.3 against the layer, case by case)
  group       cases  motion  reports    by 5x  recorded   the first that differ
  damping        11       0        0        0         0   
  force          15       0        0        0         0   
  timing          3       0        0        0         0   
  drive          42       0        0        0         0   
  limit           8       0        0        0         0   
  upright        16       0        0        0         1   
  dominance      19       0        0        0         0   
  wheel          11       0        0        0         2   
  tire          207       0        0        0        66   
  contact         2       0        0        0         0   
  rubpoint       12       0        0        0         1   
  rubtip         28       0        0        0        15   
  rublaw         37       0        0        0        28   
  rub            40       0        0        0        26   
  report         18       0        0        0         8   
  mass           21       0        0        0         0   
  sleepdamp      15       0        0        0         0   
  wake           42       0        0        0         0   
  sleepcount     56       0        0        0         1   
  sleepground    116       0        0        0         0   
  depen         200       0        0        0        88   
  contacts       28       0        0        0        13   
  strike          9       0        0        0         7   
  hullbox        28       0        0        0         0   
  sliver          1       0        0        0         0   
  flat           46       0        0        0         0   
  inside          6       0        0        0         0   
  surface         8       0        0        0         0   
  sleep          96       0        0        0         4   
  heavy          28       0        0        0        18   
  ledge          36       0        0        0        27   
  perch          56       0        0        0        10   
  near           22       0        0        0         0   
  stand          16       0        0        0         6   
  stack          18       0        0        0         8   
  skid          112       0        0        0        63   
  steep          26       0        0        0        11   
  rock           40       0        0        0        35   
  reach          44       0        0        0         5   
  release         5       0        0        0         0   
  overlap        22       0        0        0         0   
  sunk           18       0        0        0         0   
  hover          77       0        0        0        65   
  all          1661       0        0        0       508   PASS
  (10 more cases are equal only within what the library itself leaves undetermined)

courses (each vehicle driven by the player, frame for frame; allowed at each frame: 25 units, 2 % of the way, or the
  reference from itself started a tenth of a unit away, whichever is most; 2 degrees at the end, or the reference's own)
  vehicle            way  furthest   share       own   heading       own   
  scorpion          1122      50.2    4.5%       2.8       4.8       0.2   FAIL
  hellbender         974      45.1    4.6%       3.1       1.6       0.1   FAIL
  stealthbender      810      46.8    5.8%       0.1       6.2       0.0   FAIL
  goliath           1308       2.9    0.2%       0.2       0.2       0.0   pass
  nemesis            994       7.6    0.8%       0.5       2.0       0.0   FAIL
  paladin            484       3.3    0.7%       0.4       0.3       0.0   pass
  spma               599       4.7    0.8%      26.5       0.0       0.0   pass
  eradicator         183       4.8    2.6%       0.1       0.0       0.0   pass
  leviathan          266      19.5    7.3%       0.5       1.1       0.0   pass
  nightshade         836       0.1    0.0%       0.2       0.0       0.0   pass
  manta             2902      51.3    1.8%       4.9       0.1       0.2   pass
  viper             2513      44.7    1.8%       2.0       0.3       0.0   pass
  scavenger         2438       5.6    0.2%       0.1       0.0       0.0   pass
  darkwalker        1045       0.1    0.0%       0.1       0.0       0.0   pass
  raptor            2195     110.2    5.0%      60.1       0.0       0.0   FAIL
  cicada            2987     305.3   10.2%       0.1       0.3       0.0   FAIL
  fury              3143     116.4    3.7%      67.8       0.0       0.0   FAIL
  (the same on the plain of WAR-Torlan: longer, faster, with landings)
  scorpion          5772      25.5    0.4%       4.3       1.0       0.1   pass
  hellbender        4902      60.9    1.2%       0.1       0.3       0.0   pass
  stealthbender     2943      64.0    2.2%       3.5       2.5       0.2   FAIL
  goliath           3654       3.3    0.1%       0.3       0.2       0.0   pass
  nemesis           3246       3.1    0.1%       0.1       0.2       0.0   pass
  paladin           2945      17.0    0.6%      35.6       0.2       0.3   pass
  spma              2813      39.5    1.4%       0.1       0.2       0.0   pass
  eradicator         186       7.3    3.9%       0.1       0.3       0.0   pass
  leviathan         2334      15.7    0.7%       0.1       0.1       0.0   pass
  nightshade        1583       0.0    0.0%       0.1       0.0       0.0   pass
  manta             5032      24.2    0.5%      21.5       0.1       0.1   pass
  viper             4437       1.3    0.0%       1.2       0.0       0.0   pass
  scavenger         3611       4.9    0.1%       0.1       0.0       0.0   pass
  darkwalker        1504       0.1    0.0%       0.1       0.0       0.0   pass
  raptor            4963     109.4    2.2%      23.5       0.1       0.1   FAIL
  cicada            5435      60.4    1.1%      71.9       1.1       0.6   pass
  fury              5191      92.5    1.8%      43.5       0.0       0.0   pass
  FAIL

ragdoll (the player down from standing and from a run; allowed: the first body 10 units, any body 30, or the reference
  from itself started a tenth of a unit away)
  232 frames as a ragdoll on both; b_Hips furthest apart 83.9 (the reference from itself 3.6), any body 123.6 (18.2)
  the layer from itself started a tenth of a unit away: b_Hips 4.9, any body 43.2
  FAIL

recorded exceptions (tools/dev/physics-recorded.txt; the bound, the worst case now, how many it covers)
  B1    calls   rub.*                              87       87   26   a sliding body: the speed it loses is equal, how it pitches and sinks while it slides and turns differs (solver)
  B1    calls   rublaw.*                           85       85   28   as rub, by height, length, friction and iterations; on a mesh and a hull its contacts are PhysX 3.4's
  B1    calls   rubtip.*                          111      111   15   a box or hull let down tipped or sunk: how it turns as it settles, most on a height field and a mesh
  B1    calls   rubpoint.*                         14       14    1   a ball sliding slowly: where it stops, by a few millimetres
  B1    calls   contacts.*                        any      inf   13   the contact points PhysX 3.4's generators make on height fields, meshes and hulls: other points, other numbers of them
  B13   calls   report.*                          146      146    8   what a contact reports while the bodies of B1 to B3 move otherwise
  B2    calls   strike.*                           73       73    7   a box sliding into a wall or striking one askew: where it ends, by millimetres, and its spin after
  B3    calls   stack.*                           339      339    8   ten and fifty boxes set down, dropped, jointed, on terrain: how far they sink and how they settle
  B4    calls   reach.*                          9524     9524    5   a box driven a third of a unit into the ground in one step: on a plane it leaves with half the speed, a height field holds it where 2.7 lets it through
  B4    calls   depen.*                          3086     3086   88   a body made sunk: the speed and spin left after it is pushed out on a height field and a mesh, past its own height, as the spin fades
  B5    calls   sleep.pair.fresh.awake              4        4    1   a box made into one that is about to sleep: how fast the lower one is let go
  B5    calls   sleep.in.*.hull.awake              54       54    2   a hull made inside a plane or a mesh: how fast it is pushed out
  B12   calls   upright.wide.inertia                1        1    1   a joint's hold on a body of very uneven inertia: at the tolerance
  B6    calls   heavy.*                         20617 2.062e+04   18   a heavy body down on the stops of six wheels: how they share its weight (the total is equal, the share free as in A4) and what each reports with its share
  B6    calls   wheel.*                           100      100    2   a wheel pushed in at one spring setting, a soft one on its stop: how it leaves and meets its stop
  B6    calls   stand.*                             2        2    6   wheels standing on slabs: their loads
  B6    calls   perch.*                            29       29   10   a car perched on a ledge: how its wheels share the load, and its speed while it settles
  B6    calls   sleep.wheels.bottomed               3        3    1   a body whose wheels are on their stops: how fast it settles before it sleeps
  B6    calls   sleepcount.plane.touch.wheel4      32       32    1   wheels without springs sunk in a plane: their stops turn the box
  B7    calls   tire.*                           2292     2292   66   tires: a landing or a drop (the body's speed for a step or two), slopes; tracks turning on the spot hold and slip in turn where 2.7's settle (their reports)
  B9    calls   rock.*                            229      229   35   a standing car: its loads a few per cent off on steep and twisted ground, its reports' signs and sizes while it stands
  B8    calls   skid.*                            427      418   63   a body on wheels whose hull or belly touches: the pull away within 0.4, a belly on soft tires creeps; loads per wheel a few per cent
  B10   calls   ledge.*                           523      523   27   soft springs or a hover body meeting a ledge below their travel, slanted ledges; a car going up one is within the tolerance
  B10   calls   steep.*                           500      500   11   sliding into a leaning face, steep slopes on soft springs: how the body tips
  B11   calls   hover.*                           218      218   65   a Manta-like body landing: sideways and heavy ones roll over (A2); at rest a push and a turn differ in the turn's rate

physics as the reference: NOT CERTIFIED (calls pass, courses fail, ragdoll fail)
```

How to read it:
- **calls**: a case is one situation run for some dozens of steps; it differs when any value of any step is off by
  more than 1 % of its column's range in the reference (or than the library strays from itself). "by 5x" counts
  those off by five times that or more. "recorded" counts the cases within a recorded exception's bound: what no
  general rule makes equal (the order and the residuals of PhysX 3.4's own solver and contact generators, how a
  load is shared where the share is free, bodies that tumble), each exception with its measured size, printed at
  the end; a case past its bound fails again.
- **courses**: ten of seventeen on vCTF-Sandstorm and fifteen of seventeen on WAR-Torlan stay within the
  tolerance. The cars with clamped tires (Scorpion, Hellbender, Stealthbender) end 45 to 50 units from the
  reference after 800 to 1,100 units of driving; the three that fly differ before a key is pressed (their hover
  settles lower on the layer).
- **ragdoll**: the hips 84 units apart at the worst, a limb 124; the layer's own run moved a tenth of a unit lies
  5 away at the hips (the reference's 3.6), so the difference is the layer's, not chance. It shows from the first
  frame, before the ragdoll lands (stage 6).
## What is open

The whole list, item by item, and the plan that closes it: `physics-closing.md`. The largest of them:

- **A standing car's small motions.** The game's throttle code branches on whether the car's speed ahead is
  above zero (`UUTVehicleSimCar::UpdateVehicle`), and a standing car's is never exactly zero: on uneven ground the
  reference's Scorpion keeps rocking (wheel loads 144 to 163 with a period of 0.7 s, the speed ahead swinging
  1.3 units a second either way, for as long as it stands), the layer's comes to rest within a second. Which
  branch the first frame of throttle takes then differs: 0.037 on the reference and 0.007 on the layer in the
  run looked at, a yaw of three degrees as the reference's car leaves and 8 % less speed after 0.7 s; every later
  difference of that course grows from there (seen on a platform of static meshes; on the certificate's
  terrain course both builds took the same branch). On level ground both stand still, and so does a Scorpion-like body
  on a level plane or a slope at the level of single calls (`rock`). What keeps the reference rocking on uneven
  ground is not found: the next thing to look for.
- **Braking a car with clamped tires to a stand, and what follows** (the Scorpion's course: 12 units and 2
  degrees in the second after the brake).
- **The hover of the flying vehicles** with a driver in and no key pressed (Raptor, Cicada, Fury: the heights
  differ by 20 to 40 units within three seconds).
- **Single calls that differ** (the certificate's table): the tires' reports and the landing steps of `tire`
  and `hover` (a body that tumbles after a hard landing follows the library for thirty steps and is elsewhere
  after sixty: the count is of whole cases), the loads wheels share on their stops (`heavy`, `stand`, `perch`),
  slanted ledges (a wheel's ray meets the ledge's side in one step on one library and the next on the other),
  stacks, strikes, sleep.
- **Bodies that strike something at speed**: which of glancing off and stopping happens is decided by a few
  units and a degree, so a course that reaches an obstacle a few units apart ends hundreds apart. The courses
  avoid obstacles for that reason; the strike itself is compared in `strike` (7 of 9 cases differ).
- **Ragdolls** (`ragdoll.txt`: the player down from standing, up, and down from a run; 35 bodies). From standing
  the two fall alike and lie with the hips 6 units apart and the limbs otherwise, up to 65. While the body
  collapses onto its feet, the reference's ankles stand on the ground and the layer's sink 8 units into it for
  a quarter second (a body of 0.05 under thirty-four others: the solver of PhysX 3.4 does not hold it).
- **A box body in a static hull** made there is parted gently in the reference's game and thrown at 6 m/s here
  where the static thing is a hull on both sides; at the level of single calls both libraries throw it
  (`sunk`). Turned box brushes are boxes on both sides now, which was most of it in the place it was seen.
- Not compared at all: cloth, fluids, vehicle debris, rigid props in a level, a ragdoll on a death.

## Changes inside the library

`Thirdparty/PhysX34` is NVIDIA's source with changes, each marked `engine-ut3` (`grep -rn engine-ut3
Thirdparty/PhysX34/Source`); the solver's are told with the items they close in `physics-closing.md`.

**The hull grower** (`PhysXCooking/src/convex/InflationConvexHullLib.cpp`). The engine asks for every hull grown
by its skin width (NX_CF_INFLATE_CONVEX), and PhysX 3.4 keeps PhysX 2.7's grower for that beside its newer
cooker, without three of 2.7's rules, measured on single calls (physcall `bevel`, and `hulls` for the hulls a
map asks for, written out by the layer with `NXCOMPAT_HULLS=<file>`; `tools/dev/physcall/hulls.py` compares
them). The box the grower cuts from is the points' bounds grown by two and a half skins. Every edge whose faces
meet at 60 degrees or less gets a plane of its own along its bisector, grown by the skin, kept unless a face lies
within 3 degrees of it; without it a sharp edge grown by the skin reaches out by skin / sin(half its angle).
And the box is cut by 35 planes at most, those that cut most first. With them 2,243 of vCTF-Sandstorm's 2,259
hulls come out within a tenth of a unit of 2.7's and none further than 9 units: faces that meet near the
grower's 3-degree merge angle, merged on one library and not on the other.

**A triangle without area** (`GeomUtils/src/pcm/GuPCMContactConvexCommon.h`): contact generation of a convex, a
sphere or a capsule against a mesh leaves out a triangle that has no area. Levels have triangles whose three corners lie on one line to within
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
