# The PhysX 2 calls on PhysX 3.4

The engine's physics code is written against PhysX 2.7 ("Nx"), which exists only as Windows binaries.
`Source/NxCompat` gives that code the same calls over PhysX 3.4 built from source (`Thirdparty/PhysX34`), for
every platform that has no PhysX 2: Linux and the web. `UT3_WITH_PHYSX3=ON` selects it (on in the `native` and
`wasm` presets). The Windows reference build keeps PhysX 2.7.3, the retail game's own DLLs, and is the side
everything is compared with.

The layer is certified: `tools/dev/certify-physics.py` judges single calls, the vehicles driven by the player,
a ragdoll, and deaths, debris and the levels' props against the reference with stated tolerances, and passes.
What PhysX 3.4 does otherwise and no general rule makes equal is recorded with its measured size as a bound the
certificate enforces (`tools/dev/physics-recorded.txt`, 43 exceptions; "What is recorded" below). How it was
closed, item by item: `physics-closing.md`.

## What the layer adds to PhysX 3.4

General laws of PhysX 2.7, each one rule over every shape, ground and case (measured on the 2.7.3 library call
by call, next section):

- Friction: a contact patch rubs at two anchors kept from step to step as 2.7.3 keeps them, along two directions
  fixed by the normal, each row with its whole response and within the friction times what holds the patch; patch
  friction is solved at the end of the position passes. A point on a height field is 2.7.3's record for it: its
  normal and its friction (a disc of its own normal impulse) solved together in every pass, its anchor kept by the
  contact cache's rule (`LOG.md`, "The friction law of 2.7.3 put into the layer").
- Sleep: a body sleeps when its energy stays below its threshold (2.7's strict comparison) for 0.4 s, damped as
  its counter runs out; a velocity given below the sleep speed neither wakes a body nor keeps it awake; a push
  given to a sleeping body without waking it, or a force given before it was put to sleep, waits for its first step
  awake; a body that fell asleep in a frame takes none of the frame's forces in its later steps; a sleeping body that
  an awake one touches is in the whole step it wakes in, its wheels and kept pushes included.
- Interactions are counted per pair of actors (joints by 2.7's rule), which sets each body's sleep threshold.
- The contact modification callback is called for a pair whose actor, actor pair or actor groups ask for it
  (`NX_AF_CONTACT_MODIFICATION`, `NX_NOTIFY_CONTACT_MODIFICATION`), for no other (`probes/modify-flags`).
- `getParameter` answers 2.7.3's value for a parameter never set (`probes/sdk-parameters`); the step reads only the
  skin width, the bounce threshold, the largest spin and the sleep speeds.
- A pair of actors that stops touching (no contact at or inside touching, where it had one the step before) gives its
  bodies 0.4 s to sleep again, waking a sleeping one.
- An island's pairs are solved newest first (pairs made in the same step: the shape made last first), those of one
  pair of actors together where its newest stands.
- A box touches a plane at its corners on or under it, at most six in 2.7.3's corner order (x, then y, then z), made
  again every step (no contact cache for the pair); a
  capsule touches a box by PhysX 2.7's own generator (`Gu::contactCapsuleBox27`: touching only, the box's edges in
  its order, then the segment's ends), in its order. Two boxes are clipped against either box's face without the
  contact distance, their face depths summed in double as 2.7's x87 does (equal depths stay equal: the first axis),
  afresh every step (no contact cache for the pair).
  A ball's contact with a hull is at the ball's deepest point; a capsule touches a hull by PhysX 2.7's own generator
  (`Gu::contactCapsuleConvex27`: touching only, one contact per triangle of the hull's polygons strictly within the
  radius, by 2.7's segment-triangle distance).
- Wheels: the stop, the suspension and the tire are rows of PhysX 3.4's solver, solved in its iterations before the
  contacts, the stops newest first, then the springs, then the tires (`NpWheelRows`); a wheel on the ground spins
  with the ground plus what the motor and brake change; a wheel's reach is a volume; the rows act against the body the wheel first stood on, each body moved as the pair's dominance lets it, at the
  point the ray found taken in the frame of what it met; a tire's load is the force times the normal's cosine to
  the wheel's axis, its patch has its place from the wheel's first step on the ground, and its last pass comes
  after the positions move; the step after the ray last met something, the rows are made once more from that
  contact as it was.
- Joints: drives (linear, twist, swing and slerp) and soft limits (angular and linear) are rows as the library's,
  solved in its passes with the step's other rows; dominance acts
  on joints too. A joint's rows are made and ordered as the library's and solved as they are (a locked point along
  its error, each body about its own anchor, the angular rows before the linear ones, none made independent of
  the others); the joints of an island are solved in the library's order.
- Islands: each is solved as if it were alone, its bodies in the order they were made: what a body does does not
  depend on islands it never touches.
- Hulls from the packages: the retail game's cooked hulls (NxQuickLoad's three dwords, then PhysX 2.7.3's cooked
  hull) are read, not cooked again. Their vertices, polygons (rings and planes, in their order), bounds and mass
  properties go into the PhysX 3.4 mesh as they are, and the layer gives back their own triangles (`ReadHull27`,
  `PxCookConvexHull27`); edges, the polygons of each edge and vertex, a large hull's support map and the inner
  sphere and box are made from them, as PhysX 3.4 makes them (its rule gives 2.7.3's stored edges and their
  polygons). On vCTF-Sandstorm all 1,721 hulls are 2.7.3's to the bit. So are the packages' triangle meshes (a
  level's BSP, the static meshes it collides with per triangle): their vertices, triangles in their order, materials
  and each triangle's convex edges as 2.7.3 cooked them, neither cleaned nor welded again (`ReadMesh27`,
  `PxCookTriangleMesh27`).
- Cooking, where no package holds the hull: PhysX 2.7's hull grower (`InflationConvexHullLib`, below); points
  without volume along an axis make a box as 2.7's cleaner does; thin points are cooked as they are.
- The order contacts come out of a pair: the ground's along x, z, then y; a hull's on a height field in the order 2.7's
  cooker numbers its vertices (the order its polygons first use them); a capsule's from the end its axis points to on a plane;
  on a box or a height field, its generator's.

Conditions on a kind of shape or ground, each the generator PhysX 2.7 has for it, each needed (switched off on its
own, single calls fail; `physics-closing.md`, Stage 8):

- On a height field each contact is solved on its own as 2.7.3's field record (its normal and friction rows along the
  shortest turn from x to its normal), and a box touches at its corners
  under the surface (a sunk box's top ones too, in x, y, z order) and the field's peaks inside it. A capsule touches a
  field by PhysX 2.7's own generator (`Gu::contactCapsuleHeightfield27`: touching only, each end as a ball over the
  triangles, then the edges and turning vertices of the cells the ends reach, in 2.7's numbering of the field, the
  values 2.7.3 keeps in the x87's registers kept as doubles), a ball by the same generator's end with the cells' edges
  and vertices too (`Gu::contactSphereHeightfield27`). A hull touches a field at 2.7's
  own points: its corners under the surface and where its edges cross a ridge of the field, on the ridge
  (`Gu::contactConvexHeightfield27`: PhysX 3.4's older field contacts without the field's vertices and with ridge
  crossings only). A shape whose middle has
  sunk under the field's surface while some of it still reaches the surface is held as by solid ground: where
  PhysX 3.4's height field contacts (triangles seen from above) find nothing for it, its older ones are taken; so
  for one wholly under the surface when the two touched (within a ten-thousandth) at the start of the step. A
  field holds a shape only where they overlap (PhysX 3.4's field contacts reach out to the contact offset).
  When a box's contacts with a field fill PhysX 3.4's buffer (64 points; a large box on fine cells), its older
  contacts, the box's corners, are taken instead.
- A capsule on a plane has its contacts on the ground, from the end its axis points to (2.7's capsule and plane
  generator), and a plane counts as near a shape from 0.125 above it.
  The game makes no planes; the single calls stand on them.
- A box against a box: an offset of exactly 0 is taken as negative.
- A hover tire's axle is tied to the ground only where the tire grips along it.

The engine keeps the retail game's way to its hulls (`USE_QUICKLOAD_CONVEX`, NxQuickLoad's calls in
`NxQuickLoad.h`), and three changes: cooked data of PhysX 2.7.3's version count as current beside the layer's own
(`CachedPhysDataUsable`; the layer stamps what it cooks with its own version, so a package saved here is cooked again
by the retail game); cached data that cannot be read are cooked again (a hull's elements from the package,
`FKAggregateGeom::InstanceNovodexGeom`; the BSP, `ULevel::InitLevelBSPPhysMesh`; a static mesh per triangle,
`UStaticMeshComponent::InitComponentRBPhys`); and brush volumes keep the package's hulls when only their cooked form
is out of date (`UBrushComponent::InitComponentRBPhys`).

Switches in the environment: `NXCOMPAT_LOG=1` (PhysX's messages, one line of counts per scene),
`NXCOMPAT_TIMING=1` (where a step's time goes, every 600 steps), `NXCOMPAT_HULLS=<file>` (every hull asked for,
for `tools/dev/physcall/hulls.py`), `NXCOMPAT_PCM=1` (PhysX 3.4's newer contact generation, to compare),
`NXCOMPAT_NANCHECK=<speed>` (where a body's numbers first went wrong). The time it costs: a vehicle match spends
0.3 to 0.6 ms a step in the physics, sixteen ragdolls falling at once 1.0 to 1.1 ms, of a program step of 4 to
6 ms; the contacts shown to the layer 0.001 to 0.024 ms of it.

## How it is checked

`Source/Engine/Src/UT3PhysTest.cpp` runs a script of timed commands (spawn or tag an actor, ride a vehicle as
the player, hold keys, push, kill, take a census) and writes a record every frame: each followed body's place,
turn, velocities and whether it sleeps; each wheel's contact, suspension travel, spin, slips, force and impulses;
each ragdoll body (`R`); the impulses the engine gives a followed actor (`I`); once per actor what the library was
given and made of it (mass, inertia, centre of mass, gravity, dampings). Both builds run it with
`-benchmarkfps=30 -fixedseed`: every frame has one length and the random numbers one seed, so a build's run
repeats to the byte and the two builds' frames fall on the same instants. `tools/dev/phystest/run.sh
px|ref|refn|pxn <script>` runs one side (`refn` and `pxn` start a tenth of a unit away: how far a build's own
record moves for so small a change); the scripts are beside it and the header of `UT3PhysTest.cpp` lists every
command and record line.

`deathanim.txt` (`PHYSTEST_CLIENT=1`) is the one script with a check of its own: deaths that play an animation, and
`held.py <record>` says how far the hips are from the animated bone (settled: 26 degrees at most on 2.7.3
with the game's characters, 58 with RuneStorm's light skeleton).

Single calls are compared by `tools/dev/physcall`: one program built against the retail game's PhysX 2.7.3 DLLs
(Windows, under wine: the reference), against the 2.7.3 SDK for Linux (run as it is and with gravity a
hundred-thousandth off: what the library itself leaves undetermined), and over the layer, natively or built for
the page and run under node (`UT3_BUILD=build-wasm`). `compare.py` allows a value 1 % of the range its own column
has in the reference's case, or as far as the library strays from itself.

`tools/dev/certify-physics.py [-keep] [calls] [courses] [ragdoll] [world]` runs all of it and ends with one
verdict ("The certificate" below). `tools/dev/phystest/census.sh` takes a census of every map on both builds
(bodies, sleep, the world's bounds, shapes by kind, and the hulls each map asks for cooked on both libraries).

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
once and exactly. The layer's PhysX 3.4 has the soft row itself (`Px1DConstraintFlag::eRELAXED`; a joint's drive asks
for it with `PxD6JointDriveFlag::eNX27_SOFT`), solved in every pass beside the joints' hard rows and the contacts, its
pass after the integration PhysX's velocity pass. That matters in a chain: a row run before the solver from one body's
own inertia is undone by what hangs on the body (physcall `ragdoll.held.*` below).

**Joint drives** (`NxD6Joint`; physcall `driverow`: two bodies, or one and the world, moved off the anchor, turned and
spinning, one and eight iterations, beside locks and limits):
- position bit: the soft row, whatever the force limit; the drive velocity is its target only if the velocity bit is
  set too (linear and slerp);
- velocity bit alone: a rigid velocity motor, whatever spring and damper say, of at most the force limit (an impulse,
  summed over the step's passes): none at a limit of 0;
- twist and swing with both bits: two rows each, the soft one and then the motor's (twist, swing 1, swing 2);
- the error of a twist is 2 sin(angle / 2), of a swing sin(angle), both of the second body's joint frame in the frame
  the drive pulls to: a swing drive is weakest near 180 degrees;
- a soft twist or swing turns about the second body's axes, a motor's swing about the first's;
- a linear drive turns each body about its own anchor, not about the other's;
- a joint's drives come before its locks and limits;
- the joint's x axis is its axis (twist), y its normal (swing 1), z the third (swing 2); a drive angular velocity
  turns the second body the other way round than its sign says;
- a slerp drive that pulls to a pose is three soft rows, one per axis e of the frame it pulls to. With (v, w) the
  quaternion of the second body's joint frame in that frame, a row's error is `2 v.e` and it turns about
  `w e + v x e`, the rate of that error: its reach shrinks with the cosine of half the angle about its own axis,
  which is what tells it from a swing drive at large angles (`probes/drive-slerp.cpp`; a third stronger at 30
  degrees with a damper, 13 times at 150). The hover board's rider and a death animation's hips are held by such a
  drive. With a target speed that is not zero the slerp drive behaves otherwise (partly a rigid motor) and is given as
  twist and swing; with the velocity bit alone and a force limit it is one row on 2.7.3, about the third axis, three
  on the layer.

**A ragdoll held by a death animation** (physcall `ragdoll.held.*`; `UTPawn.PlayDying` for a damage type with a
`DeathAnim`, one death in two: the sniper rifle's head shot, the Stinger). The hips are on a joint to the world whose
linear and slerp drives (10,000 and 500) pull them to the animated bone, the other joints' twist and swing drives (50
and 1) pull to the pose, all let go when the animation ends. With the slerp drive's rows run before the solver from the
hips' own inertia, a hundredth of the ragdoll's, the hips stayed at their place and turned with whatever the body did:
pushed, 79 degrees off after 120 steps where 2.7.3 is 9. In the solver they are where the library has them: 0.1 degrees
apart over all of them.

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
suspension pushed in to its end is a stop: a row of its own in the passes, before every wheel's spring, that only
pushes. Once the ground is nearer than the wheel's radius the approach is taken up within the step but for a share
of what is left to the radius less the two skin widths, where the body comes to rest: 0.7 of it in every step. The
stops come before the springs (a body down on its stop rests the spring's last push higher, h^2 x spring x error /
mass), and the newest first (the stop met in the latest step; `probes/wheel-share`). The stop has a pass after the
integration as the spring has: it ends
what approach is left and takes back of a parting what it gave (physcall `wheel.bottom`: with the stop made once,
after the passes, the load a landing wheel reports was 44,000 off the library's 121,000 in the step of the
landing; as a row with its pass after, 800). A wheel at its stop reports the ground at its rim (the engine draws
the wheel from that). A body whose wheels all stand on their stops (a Leviathan: springs of 50 under 200 of mass)
is held level by them while its tires pull: with the stop made after the passes the tires' rows saw a body free
to pitch and gave it a quarter less speed, and the wheels reported a third more load than the library's
(physcall `heavy`: the body's speed is within 1.5 %; the six stops share the load as the library's, which follows
the steps they were met in). Driven, rolling, braked and sliding on its stops a body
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
The load is the force the suspension gave in the step before, its pass after the integration included, times the
cosine of the ground's normal to the wheel's axis (`probes/wheel-slope`: on a slope turned by 0.3, 0.6 and 1.0 the
tire reports and gives 0.9553, 0.8253, 0.5403 of value x force x step); the force reported is the whole of it: a
wheel's first step on the ground has no load, and a body that wakes has one step without. (Without a load 2.7.3
still pushes a little across, which the layer does not: physics-closing.md, open.)

*Without the clamped model* (tanks, hover vehicles) each direction is a soft row. One pass gives it the impulse

    -(v + b) / (K + g)        g = h / (6.5545e-8 x stiffness factor x V x load)

with v the row's velocity (the forces of the step already in it) and K what a unit impulse changes of it. The
solver makes as many passes as the body's iterations before the positions move and one after, over the wheels last
made first (`probes/wheel-land`); in a pass every wheel's stop and suspension come before any wheel's tire. With each wheel's tire straight after its own
suspension, as the layer had it, a tire's row saw the body half way through the suspensions of the pass, turning
under the first wheel's push, and a small motor torque moved a body 13 to 25 % less than on the library
(`tire.big.motor`, `tire.small.motor.weak`: equal now, with twenty other cases).
- The patch holds to a place on what the wheel stands on, a point of it moved and turned with it, set where the
  ray meets in the wheel's first step on the ground (which has no load). While where the ray meets is
  within the skin width (`NX_SKIN_WIDTH`) of the place in the ground's plane, V is the function's extremum value,
  whatever the slip, and every pass before the positions move asks 0.7 of that offset back within the step
  (`b = 0.7 offset / h`); the pass after does not.
- Further away the tire lets go for one step: the place becomes where the ray meets, V is the function at the
  slip, b is 0. On a ball's side the ray's point leaps where the patch hardly moves (`probes/wheel-ball`).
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
step's forces in the velocity (a wheel that stands has gravity's part and so no angle). Where the body turns under
its stops and springs, 2.7.3 reaches that bound within the step where the layer does not (two wheels side by side
slid across: physics-closing.md, open).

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
- A sleeping body that an awake body touches wakes where 2.7's step finds its pairs, before the wheels and the
  forces: its wheels make their rows and the pushes it kept act in that step (`probes/wake-touch`; a vehicle made
  onto an awake one, `leviathan-viper`). PhysX 3.4 wakes it inside its own step, after the layer's wheels; the
  layer wakes it first, by PhysX 3.4's overlap test of the shapes the scene lets collide (`NpScene::WakeTouched`).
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
- Every row of the step has its pass after the positions move, in the passes' order: a joint's rows, then the
  contacts, along the rows as they stood before the step (`probes/joint-contact.cpp`, read in the library under
  gdb: the solver body's speed after each row). A contact's last pass takes back what a soft row's gave, as far as
  the contact's own impulse of the step reaches: a box on the ground pulled down by a soft limit at its corner keeps
  the speed the positions moved with from two iterations on, and with one keeps about half the soft row's last push.
- The row sees the step's torques: the library adds forces to the velocities before its rows run.
- Twist has a row at each end. One swing limited alone is the same row about its axis, to either side. Both
  swings limited make a cone with one row, about the line the joint's axis is tilted around; its limit in that
  direction is `1 / (cos^2 / first + sin^2 / second)` in the same measure (15 degrees halfway between limits of
  10 and 30, where an ellipse has 13.4). An axis that is not tilted has no direction and no row.

A limit with a spring is PhysX 3.4's own row made as the library's, solved as the library's soft row (below, the
linear limit with a spring), its last pass PhysX 3.4's velocity pass, with the contacts'. A hard limit is PhysX 3.4's own row, made as
the library's ("Changes inside the library": the measure, the 0.025 before the limit, the
cone and the single swing; the share of the gap from "A joint's error" below), so that it is solved with every
other row of the step. Run from outside the solver, as it was, a hard limit held a single joint but gave way in a
chain: a ragdoll's knee, the body falling onto it, went 30 degrees past its limit where 2.7.3 goes 11, and with
PhysX's limit at the limit behind the row the knee stopped there and sprang back 18 degrees.

**A joint's error** (physcall `lock`: an elbow and a cone of the game's masses, started turned about a locked axis,
past a limit or off the anchor, as the game's animated pose leaves a ragdoll's joints when its bodies begin to
move). The library takes back 0.7 of a joint's error in a step, PhysX 3.4 all of it: a forearm turned 20 degrees
about its locked twist is at 5.86, 1.75, 0.53 after the first three steps on 2.7.3, at once at 0 on PhysX 3.4;
the same for the linear lock (the anchor 0.02 off: 0.0060, 0.0018) and the hard linear limit (a body 1 beyond a
limit of 6: 0.3, then 0.09). A hard limit lets a body approach it at 0.7 of its gap a step, and takes one beyond
it back at that share. The layer's PhysX 3.4 takes that share for the hard rows of a joint and for the speed of
an approach ("Changes inside the library"); the springs of the drives take all of their error, as before. With it
every one-axis `lock` case equals the library to four digits (a twist of 20 to 160 degrees, the anchor, the
elbow taken back from 70 degrees for its first four steps).

**A joint's rows** (`probes/joint-rows.cpp`, physcall `jointrow`: a light box and a heavy one on a joint, moved off
its anchor and turned, one solver iteration, so that each row's direction and place in the order shows). The
library solves a joint's rows as they are, one after another; PhysX 3.4 first makes its hard rows independent of
each other (the layer turns that off, `eDISABLE_PREPROCESSING`). With every row made independent a body moved off
several locked axes at once was taken back to rest; on 2.7.3 it keeps a speed (two equal bodies' anchors 0.022 apart
in two axes: a third of the error taken back in the step, the anchors still closing at 0.21 a second after it).
- A point locked in all three axes is three rows: one along the step from the first anchor to the second, which
  takes the error back, then two square to it, the plane space of its direction (`t1 = (-n.y, n.x, 0) / |...|`,
  `t2 = n x t1`, or the same from y and z when `|n.z|` is over the square root of a half). When the step's square
  is within the float epsilon (1.19e-7, a step of 0.000345) the rows are the first body's frame's axes.
- Each body turns about its own anchor (PhysX 3.4 took the second body's anchor for the first body's arm), with
  some linear axes free too.
- A joint's angular rows come first, its locks before its limits, then its linear ones; PhysX 3.4 sorted the hard
  limits last.
- A joint with all six axes locked between two actors (an angular axis limited to nothing without a spring counts as
  locked) is held at the second body's centre of mass: the library moves the second anchor there and the first by
  the same step, carried from the second's joint frame into the first's, so the linear rows turn the first body
  alone (`probes/lock-fixed.cpp`; physcall `lock.fixed.mixed.pair`). The layer builds the joint's frames so.

Measured, not followed: 2.7.3 makes the rows' pass after the step with the bodies' arms and turning as they were
before the bodies moved (`upright.wide.inertia` equal with it); made so for rows of the layer's own (then drives and soft limits)
it moved `tow.wall.inside` and the Manta's course away.

**The order of the joints** (`probes/joint-order.cpp`, physcall `jointorder`: a chain of four bodies on three point
joints, the bodies and the joints made in different orders). The library takes an island's bodies in the order
they were made and, for each, its joints the newest first, solving a joint where it is first met; PhysX 3.4 sorted
them newest first over the island and put them into partitions by the first one both bodies leave free, which
reorders a chain. The layer's PhysX 3.4 sorts them so (the first made of a joint's moving bodies, then the newest
first) and gives each the partition after the last either body has used, so that the order holds ("Changes inside
the library"). Made means counted as made (`creationSerial` of a body and of a joint): PhysX 3.4 gives a new body or
joint the place of one released before, and its own numbers follow what the scene made and released before.

This is the joint that keeps a vehicle upright (`RB_StayUprightSetup`: both swings limited to 5 degrees with a
spring of 450 and a damper of 20 on the Manta): before, a vehicle tilted freely to the limit and met a weak
spring there. The Manta's pitch under full thrust is now the reference's (-951 against -940 units; -1290 before).

**The linear limit of a D6 joint with a spring** (`probes/limit-linear.cpp`; physcall's `linlimit` and `tow`
cases). The angular limits' row, along the line from the first anchor to the second in the limited axes of the
first body's joint frame (all three: a sphere; two: a circle; one: a slab), its gap the limit less that distance:
- it acts from 0.01 short of the limit (in length, whatever the limit), and beyond it;
- soft as a drive is (`s = h k + c`, one pass `q = 1 / (1 + h K s)`, the target `0.7 x gap / h` times `h k / s`),
  the passes before the bodies move and the pass after, which aims at the same speed when the body was short of
  the limit and at no speed when beyond; it only ever slows the parting, counted over the step;
- a limit of no size is such a row too, not a lock;
- the row sees gravity and the step's forces, a kinematic body's velocity towards where it was moved to.
PhysX 3.4's sprung linear limit is a spring of force: on a body of the hoverboard's mass the library's row pulls
about five times as hard and damps eight times as much. The layer's PhysX 3.4 solves the row as the library's soft
row (`Px1DConstraintFlag::eRELAXED`: each pass takes the share `1 - q` of the way to the target, whatever the row
applied before) in every pass with the step's contacts, as the library does, and its pass after the step is PhysX's
velocity pass, with the contacts' after it, the row's impulse over the step never pulling. The angular soft limits
(twist, swing, the stay-upright cone) are such rows too. All 14 soft `linlimit` cases equal the library to five
digits. Solved before the step instead, as the layer did, the row was another wherever a contact acted in the same
step: the tow cable's board striking the box it is pulled into lost 0.002 of its speed where 2.7.3's loses 0.009,
and a body spinning on an off-centre soft limit (`probes/limit-linear-arm.cpp`) left the first step with twice
2.7.3's speed (0.287 for 0.141; now 0.142).
A hard linear limit is PhysX 3.4's row with the first body turned about its own anchor, as the library turns it
("A joint's rows"): PhysX 3.4 took the second body's anchor for its arm, so that a body limited along one axis, the
others free, turned about the far anchor instead of moving back (`linlimit.hard.x`: 0.05 of the way back in the
first step and no more, where 2.7.3 takes 0.7 of it a step).

This is the hoverboard's tow cable (`AUTVehicle_Hoverboard::AttachTowCable`: a kinematic stand-in for the towing
vehicle, the board's front on a soft limit of spring 30 and damper 6, the limit its length; holding forward
shortens it by 300 units a second to nothing). With PhysX 3.4's spring the board trailed, and at the length of
nothing the layer locked the joint: the board was taken to the tow point at once, inside the vehicle when the
point is in its hull (the Goliath's are at its treads), and held there against the contacts (physcall
`tow.wall.dyn`: 0.86 to 0.90 inside a box of a vehicle's dominance group, 2.7.3 0.050; `tow.wall`: slid along a
fixed box at 2.4 to 4.1 a second, 2.7.3 below 0.07). Now every `tow` case follows the library: the board comes to
rest two skins in, as on 2.7.3.

**Measured and not yet followed by the layer:**
- The solver's arithmetic: 2.7.3 computes each value in the x87's precision and stores it as a float, and gives what it
  gives at extended precision at double precision too; in float precision 150 physcall cases leave the reference.
  PhysX 3.4's solver computes in floats (LOG.md, "PhysX 2.7.3's arithmetic").
- A D6 joint's soft limits are rows of the layer solved outside PhysX 3.4's solver; 2.7.3 solves them with the
  contacts and the wheels' rows (`rock.upright.askew`, `.at`, `.past`, `.twisted` part at step 5; `rock.askew` equal).
- How wheels that all stand on their stops share a load (physcall `heavy.*.loads`), and the turn a body comes
  out of its first step on a high ledge with about its width (0.04 against the library's 0.16).
- Landings on tires: the bodies' velocities differ by a few per cent for a step or two (physcall `tire.drop.*`).
- A frame that is no whole number of sub-steps (the engine never asks for one): the library keeps the rest for
  the next frame in another way than the layer.
- A hull pushed out of a triangle mesh it was made in keeps a tenth of the speed the library leaves it
  (`sleep.in.mesh.hull.awake`; the places agree).
- A body that has been put to sleep in the same frame takes a waking force on the library without waking.
- Bodies of the game's kinds meeting (physcall `pair`: a Scorpion's mass on clamped tires, a heavy vehicle of a
  Leviathan's mass, a Manta's on hover wheels, in the engine's default group 15 with the Goliath's turret thrown
  off, a gib and a KActor; the hoverboard in group 16, a ragdoll's body in 20; one sent at the other). Bodies
  without wheels meet as on 2.7.3, and the board passes a ragdoll's body as there. Where vehicles on wheels meet
  the blow parts within its first step (two cars head on: the first keeps 0.99 a second on 2.7.3, 1.30 on the
  layer) and what follows parts by 0.5 to 3 units in four seconds (a heavy vehicle into a parked car 3.1, a car
  into a heavy one 0.6, aside 1.4); a Manta driven into a parked car wedges under it on both, and the two part half
  a second after the blow (25.5). The same bodies with their wheels taken off (`probes/pair-nowheels`) meet as on
  2.7.3 to four digits: the wheels' and the hull's rows.
- A body in a lower group sinking into one of a higher (`ride.over`, `wheelon.dominating`): the lower one falls
  through as on 2.7.3, and both throw the higher one out at 32 a second (the case prints the speed along z alone:
  2.5 and 20.7); the direction differs, the two having parted at step 9, when the rider's wheel stops met the
  car's roof (the stops gave the car 0.34 along and a spin on 2.7.3, 0.19 and none on the layer).
- A body pressed between the ground and something that cannot be moved by it (`probes/squeeze`): 2.7.3 solves its
  contact with a static actor after every other, and of two with movers the one with the actor made later; PhysX
  3.4 solves contacts with movers first and those with static and kinematic actors after, in the order the pairs
  were found, so that a kinematic body pressing a body into the ground drives it in on the layer and not on 2.7.3.
- A capsule pushed out of the ground, in its second step (`depen.capsule.*`): 2.7.3 rubs while the capsule leaves
  the ground, to a limit; PhysX 3.4 takes the friction back with the normal impulse.
- A box sunk past its own height in a plane (`depen.box.0.2`, `.0.4`): 2.7.3 has six of its corners (the four
  below and the upper two at -x, in the order x, y, z), PhysX 3.4 all eight.
- A box on a triangle mesh (`contacts.box.mesh`): 2.7.3 makes, for each triangle under it, the box's corners over
  that triangle; PhysX 3.4 two points. (Both skip a triangle whose plane the hull's centre is not in front of, as
  2.7.3 does.)
- A box landing on an edge while it turns (`probes/land-rub`, the landing of `kick`): equal without friction or
  without the turn, apart in the landing's first step with both.
- A wheel run aside of a ball's middle or along a box's edge at speed (`wheelrow.*.roll.aside`): the third step
  within a few hundredths of the light body's spin. Wheels whose body has no other shape that collides
  (`wheelon.ghost.*`): the rider tips off its one wheel a few steps earlier on 2.7.3 and the slab under it drifts
  five times faster; the game's vehicles all have a hull.
- A light body jointed under a heavy one (physcall `stack.jointed.*`): the joint's rows are the library's (with
  the ground taken away after the first step the two agree to the fifth digit); the foot's four corner contacts
  with the ground, one solver iteration, part from 2.7.3 by 8e-5 a second in the step after a turn, which the
  tumbling stack carries on (`stack.jointed.fifty` 0.55 apart at the 56th step).
- A joint with all six axes locked, two bodies moved off and turned about several axes (`probes/joint-rows.cpp`,
  `gen.lockang`): the library's rows are neither PhysX 3.4's nor those of the joints above.
- A linear limit with a spring whose anchor is off a spinning body's centre (`probes/limit-linear-arm.cpp`): its
  first step differs by 1.6e-4.

**The probe must be set up as the engine sets the library up.** The engine turns the library's "adaptive force"
off (`NX_ADAPTIVE_FORCE`, `UnPhysLevel.cpp`); physcall did not, and with the library's default a body that
touches N static actors takes 1/N of gravity and of the forces given to it in a step. A body on four wheels that
stand on the ground and on a slab (two actors) rests 0.018 higher and its wheels report half their load; on
three actors a third, on five a fifth; a second shape of one actor does not count (physcall `stand`, `perch`,
`near`, which exist because of it). Every reference case with a ledge was taken that way until physcall set the
parameter: the low and middle ledges, 0.08 from the layer before, are 0.004 from it now.

**A body's hull and its wheels** (physcall `skid`: a body on driven wheels with a skid under its nose, or on four
wheels and its belly; smooth and rubbing, clamped tires and soft, 4, 8 and 16 solver iterations). PhysX 2.7 solves
a body's contacts and its wheels in one pass, the wheels' rows first (`probes/wheel-contact`: a damped spring beside
a box's contacts carries what the library's does at every iteration count only so). The wheels' rows are a
constraint of PhysX 3.4's solved with the contacts in every iteration, before them (`NpWheelRows`); the hull's
contacts and their rubbing are PhysX 3.4's. The pull away of every case is within 0.4 of the library's speed; a body
on four soft tires and its belly stays where it is (`skid.belly.soft.rough`, 41 times what is allowed at most); with
a skid that rubs, the front pair shares its load 2 to 4 times what is allowed apart from the library's.

What the hull touches may move (physcall `bump`: a parked car of `rock` with a box driven into its back). A
body in a higher dominance group than the car (the game's hoverboard, 16, against a vehicle's 15) does not move it
on PhysX 2.7, at any speed or car mass; one in the car's group shares the push with it. The car's tires and the
contact are rows of one solver, each moving the bodies as the pair's dominance lets it.

**What a wheel's rows act against** (physcall `wheelrow`: a body on one wheel pressed into a box or a ball, free
with three masses, kinematic or fixed, in each pairing of groups, still or sliding, under the wheel or aside of it,
either made first; `probes/wheel-pairs`, `wheel-gap`, `wheel-plane`, `wheel-bounds`, `wheel-static`,
`wheel-board-ball`, `wheel-pair-cases`). On PhysX 2.7 a wheel's rows belong to the pair of its body with the body
it first stood on, and stay with that body while the two bodies' bounds meet (and for the step after) and the wheel
stands on something in every step; what the ray meets meanwhile gives only the place and the normal. A body's
bounds are those of all its shapes, a wheel's being the segment of its ray. A step with nothing under the wheel
ends the hold; which body was made first, and an older pair the ray never met, do not matter. So a wheel run from
the ground onto a body lying there takes it as ground: the board is pushed back by a ragdoll's body and the body
does not move (`pair.board.ragbody`), a car's wheel over the board's box is lifted and the box not pushed
(`bump.under`). The stop at the suspension's end acts on what the ray meets (a car's wheel come down on the
Goliath's turret pushes it down, `pair.car.debris`). Each row moves the two bodies as the pair's dominance lets
it, as a contact: a wheel's body over the other's group is not held up by it and pushes it away with the whole row
(`wheelrow.over`), one under it is held and moves nothing (physcall `ride`: a hoverboard's wheels on a vehicle move
the board alone); a kinematic body above the wheel's group neither holds nor is pushed. A fixed actor in any group
but 0 holds no wheel (the engine leaves fixed actors in 0). The layer keeps the owner (`NpWheelShape::Owner`) and
two sides (`FSide`: the spring and the tire against the owner, the stop against what the ray meets), each a
constraint of the wheel's body with that actor, its dominance as the constraint's scales of the two bodies' masses;
a body a wheel pushes into the ground is held by the ground in the same iterations. The iteration after the
positions move takes the rows as they stood before the step. The pair keeps its contact in each actor's frame: where the ray meets another body
than the owner, the owner is pushed at that point and along that normal taken in the frame of what the ray met and
put in the owner's (`probes/wheel-switch`). The step after the ray last met something, the ray meeting nothing, the
rows are made once more from that contact as it was: each body takes its side where it was on that body (moved and
turned with it), with the spring's error, the tire's load, values, rim speed, offset and whether it slid as they
were; nothing is reported (`probes/wheel-ball`, `wheel-edge`; physcall `ride`: a board driven off a car's roof is
not pushed on by its motor in that step). A wheel whose collision is switched off does the same in that step
(`probes/wheel-disable`; the game switches a parked hover vehicle's wheels off as it wakes).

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
or a capsule does not meet it on PhysX 2.7, nor one that starts on its face; one that starts outside it by the least
amount (6e-8) does (`probes/wheel-inside`). The hair lets PhysX 3.4 meet what the wheel's top lies just above; a
shape met within two hairs counts only when the top is outside it (physcall `steep.slope84.come.low`: a wheel whose
top was 0.0004 inside a leaning slab's top met it with the hair alone, and the body was thrown up a step early). A ray that ends on a
face that looks sideways (the side of another vehicle, of a ledge the body comes to tilted) pushes along that
face's normal on both libraries, and a body sliding into such a face is slowed alike (physcall `steep`).

**Islands** (`probes/islands.cpp`: a chain of six boxes on limited joints tumbling onto the ground, alone, with a box
falling far away, with a stack of five resting far away, with both). The library gives the chain the same motion to
the last bit in all four. PhysX 3.4 solves islands together in batches of 128 bodies; it balanced the partitions
over the whole batch, moving an island's joints and contacts between partitions for what its other islands held, and
it took an island's bodies in the order its island manager gathered them, which follows what the scene did before.
It also solved four rows of a partition at once wherever four of one kind stood together, whichever islands they
came from, and a row solved four-wide rounds otherwise than one solved alone. The stack far away moved the chain, and
in the game a Scorpion falling 20,000 units above the map moved the player's ragdoll by 16 units. The layer's PhysX
3.4 leaves the partitions unbalanced, takes an island's bodies in the order they were made (counted as made,
`creationSerial`) and fills a four-wide block from one island: the chain is the same to the last bit in all four and
the ragdoll the same with and without the Scorpion. The batches of 128 stay (one island to a batch cost a fifth more
of the step); with 32 small islands the shorter blocks cost 8 % of the step natively and 10 % on the page, against
20 % for no four-wide blocks at all, and 1 % at most, within the noise, in the game's deaths, debris and Fury scenes.
How an island's bodies are ordered changes how its contacts are solved: physcall's ragdoll cases moved, after they
first part from 2.7.3 at their contacts, in both directions; which order 2.7.3 solves an island's contacts in is not
measured.

## The certificate

`tools/dev/certify-physics.py` runs the four parts on both builds (an hour and forty minutes; `-keep` judges the
last records again, a part named runs that part alone). On the committed tree, with both builds made from it:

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
  cloth           7       0        0        0         7
  strike          9       0        0        0         7
  kick           12       0        0        0        12
  hullbox        28       0        0        0         0
  sliver          1       0        0        0         0
  flat          126       0        0        0         0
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
  bevel          82       0        0        0         0
  all          1842       0        0        0       527   PASS
  (17 more cases are equal only within what the library itself leaves undetermined)

courses (each vehicle driven by the player, frame for frame; allowed at each frame: 25 units, 2 % of the way, or the
  reference from itself started a tenth of a unit away, whichever is most; 2 degrees at the end, or the reference's own)
  vehicle            way  furthest   share       own   heading       own
  scorpion          1121      50.7    4.5%       2.6       4.9       0.2   recorded
  hellbender         974      46.6    4.8%       0.5       1.6       0.0   recorded
  stealthbender      810      21.9    2.7%       0.4       2.4       0.0   recorded
  goliath           1308       2.7    0.2%       0.2       0.1       0.0   pass
  nemesis            995       7.6    0.8%       0.5       2.6       0.0   recorded
  paladin            459      22.2    4.9%       0.2       0.4       0.0   pass
  spma               599       4.7    0.8%      26.4       0.0       0.0   pass
  eradicator         183       4.5    2.5%       0.1       0.1       0.0   pass
  leviathan          281      13.4    4.8%       0.8       0.4       0.0   pass
  nightshade         836       0.1    0.0%       0.2       0.0       0.0   pass
  manta             2909      63.8    2.2%       8.2       0.4       0.0   recorded
  viper             2497       7.0    0.3%       0.1       0.3       0.0   pass
  scavenger         2438       5.6    0.2%       0.1       0.0       0.0   pass
  darkwalker        1045       0.1    0.0%       0.1       0.0       0.0   pass
  raptor            2252      19.0    0.8%       0.1       0.0       0.0   pass
  cicada            3148      55.1    1.8%       0.1       0.2       0.0   pass
  fury              2836      30.3    1.1%       2.0       0.0       0.0   pass
  (the same on the plain of WAR-Torlan: longer, faster, with landings)
  scorpion          5772      28.2    0.5%       0.3       1.0       0.0   pass
  hellbender        4902      60.9    1.2%       0.1       0.3       0.0   pass
  stealthbender     2943      64.3    2.2%       3.2       2.5       0.2   recorded
  goliath           3654       3.4    0.1%       0.5       0.2       0.0   pass
  nemesis           3246       3.1    0.1%       0.1       0.2       0.0   pass
  paladin           2945      17.0    0.6%      35.8       0.2       0.3   pass
  spma              2856       7.0    0.2%      46.4       0.0       0.2   pass
  eradicator         186       7.3    3.9%       0.1       0.3       0.0   pass
  leviathan         2334      15.8    0.7%       0.3       0.1       0.0   pass
  nightshade        1583       0.0    0.0%       0.1       0.0       0.0   pass
  manta             5038      19.0    0.4%       0.1       0.1       0.0   pass
  viper             4437       1.4    0.0%       0.1       0.0       0.0   pass
  scavenger         3611       4.9    0.1%       0.1       0.0       0.0   pass
  darkwalker        1504       0.1    0.0%       0.1       0.0       0.0   pass
  raptor            4963      35.1    0.7%       0.1       0.1       0.0   pass
  cicada            5409      71.5    1.3%       0.1       0.6       0.0   pass
  fury              5191      65.8    1.3%       0.1       0.0       0.0   pass
  (the older scripts by a vehicle factory of vCTF-Sandstorm, from the moment the vehicle is made)
  leviathan-viper      48      25.8   53.4%       1.5       0.3       0.1   recorded
  cicada            8674     723.1    8.3%      95.2      31.9       5.4   recorded
  manta             1589     242.9   15.3%      37.2      64.9      12.3   recorded
  nightshade        2821     512.5   18.2%     602.3      11.7      15.6   recorded
  darkwalker        1862     151.8    8.2%       0.3       3.2       0.0   recorded
  hoverboard        9845     223.6    2.3%       0.3       5.9       0.0   recorded
  PASS

ragdoll (the player down from standing and from a run; allowed: the first body 10 units, any body 30, or the reference
  from itself started a tenth of a unit away)
  232 frames as a ragdoll on both; b_Hips furthest apart 15.1 (the reference from itself 16.4), any body 66.3 (30.1)
  the layer from itself started a tenth of a unit away: b_Hips 4.8, any body 43.7
  PASS

world (deaths, debris, props: each body the script follows, as a course: 25 units, 2 % of its way or the reference
  from itself; each ragdoll as the ragdoll: the first body 10 units, any body 30, or the reference from itself)
  body                 way  furthest       own
  deaths.G0            368     176.5      84.6   recorded
  deaths.G1            331     150.6     110.4   recorded
  deaths.G2            227     149.0      93.5   recorded
  deaths.G3           1104     942.5     764.2   recorded
  deaths.hips                   58.0      31.9   recorded
  deaths.body                  123.7      53.9   recorded
  debris.T            1940     211.1      18.7   recorded
  debris.V             242       1.9       0.1   pass
  debris.W             148       4.4       0.1   pass
  carbonfire.K0      15688     760.9       0.0   recorded
  carbonfire.K1      13358     784.9       0.0   recorded
  carbonfire.K2       7668       4.4       0.0   pass
  stranded.K0            0       0.0       0.0   pass
  stranded.K1            0       0.0       0.0   pass
  stranded.K2            0       7.8       0.0   pass
  stranded.K3          150      74.1       4.8   recorded
  stranded.K4          138      85.9       1.0   recorded
  stranded.K5            0       0.1       0.0   pass
  PASS

recorded exceptions (tools/dev/physics-recorded.txt; the bound, the worst case now, how many it covers)
  B1    calls   rub.*                              87       87   26   a sliding body: the speed it loses is equal, how it pitches and sinks while it slides and turns differs (solver)
  B1    calls   rublaw.*                           85       85   28   as rub, by height, length, friction and iterations; on a mesh and a hull its contacts are PhysX 3.4's
  B1    calls   rubtip.*                          111      111   15   a box or hull let down tipped or sunk: how it turns as it settles, most on a height field and a mesh
  B1    calls   rubpoint.*                         14       14    1   a ball sliding slowly: where it stops, by a few millimetres
  B1    calls   contacts.*                        any      inf   13   the contact points PhysX 3.4's generators make on height fields, meshes and hulls: other points, other numbers of them
  B13   calls   report.*                          146      146    8   what a contact reports while the bodies of B1 to B3 move otherwise
  B2    calls   strike.*                           73       73    7   a box sliding into a wall or striking one askew: where it ends, by millimetres, and its spin after
  B2    calls   kick.*                            433      433   12   a light body resting against a wall kicked into it, up and sideways (a life ring blown off it): the rebound within a few per cent, its spin after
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
  C1    courses drive-scorpion                   50.7    50.67    1   a car with clamped tires braked to a stand: a few degrees apart after the brake, the turn that follows carries it on
  C1    courses drive-hellbender                 46.6    46.56    1   as the Scorpion
  C1    courses drive-stealthbender              21.9    21.87    1   as the Scorpion: 2.4 degrees at the end
  C1    courses torlan-stealthbender             64.3    64.28    1   as the Scorpion
  C3    courses drive-nemesis                     7.7    7.632    1   the Nemesis' heading at the end, 2 degrees
  B11   courses drive-manta                      63.9    63.84    1   the Manta equal for 8.5 s, then its jump while the hover wheels are pressed (1 % of the speed) and a hard landing on them
  C7    courses leviathan-viper                  25.9    25.83    1   a Leviathan made into a factory's Viper: pushed out faster on the reference (B4), it rises higher, then rests 10 units higher on its springs where the layer's rests on its stops (B6)
  C9    courses cicada                          723.1    723.1    1   the Cicada lifting off from its hull and flown: the kick of roll as it lifts, then its flight
  C8    courses manta                             243    242.9    1   a Manta driven fast onto a platform: both ride onto it, land and come to rest 170 units apart
  C8    courses nightshade                      512.5    512.5    1   the Nightshade onto the platforms
  C8    courses darkwalker                      151.8    151.8    1   the Darkwalker onto the platforms
  E1    courses hoverboard                      223.6    223.6    1   the player on the hoverboard: 2 % of its way, 10 degrees at the end
  D1    ragdoll body                             66.3    66.26    1   any body, the cloth chain and the limbs: up to 66 units (the reference from itself 30)
  E6    calls   cloth.*                           105      105    7   a sheet hung, softened, damped, in the wind, dropped onto a box: its middle, size and lowest row
  E5    world   deaths.G*                       942.6    942.5    4   gibs thrown by a rocket's death: where they bounce to (the reference from itself up to 764)
  D2    world   deaths.hips                        58    57.99    1   ragdolls of a death standing, at a jump's top, by the player's own rocket: the hips up to 58 (the reference from itself 32)
  D2    world   deaths.body                     123.7    123.7    1   the same, any body: the head up to 124 (the reference from itself 54)
  E4    world   debris.T                        211.1    211.1    1   the Goliath's turret thrown off: equal in flight to its first landing (1.3), then the reference's rolls 200 units further
  E3    world   carbonfire.K[01]                784.9    784.9    2   three props hung beside each other and swung by the level's force: equal for 15 s, then two of them knock into each other otherwise
  E2    world   stranded.K[34]                     86    85.95    2   life rings standing against a wall, blown off it by a rocket: the rebound off the wall (B2), 74 and 86 units

physics as the reference: CERTIFIED (calls pass, courses pass, ragdoll pass, world pass)
  with the 46 recorded exceptions above
```

How to read it:
- **calls**: a case is one situation run for some dozens of steps; it differs when any value of any step is off by
  more than 1 % of its column's range in the reference (or than the library strays from itself). "by 5x" counts
  those off by five times that or more. "recorded" counts the cases within a recorded exception's bound: what no
  general rule makes equal (the order and the residuals of PhysX 3.4's own solver and contact generators, how a
  load is shared where the share is free, bodies that tumble). Of 1,842 cases none differs outside them.
- **courses**: each vehicle driven by the player from the same keys, frame for frame. "way" is how far it went,
  "furthest" how far apart the two builds came, "own" how far the reference strays from itself when started a
  tenth of a unit away. Twenty-eight of the thirty-four drives stay within the tolerance; the six recorded are the
  cars with clamped tires braked to a stand (a few degrees after the brake, carried on by the turn), the Nemesis'
  heading and the Manta's hard landing. The factory scripts and the hoverboard are recorded whole: bodies that
  land, tumble or knock into the platforms, where the reference itself strays up to 600 units.
- **ragdoll**: the hips are as far from the reference as the reference is from itself; the limbs and the cloth
  chain up to 66 units (the reference from itself 30).
- **world**: what the levels and the weapons do with bodies the game makes itself: gibs and ragdolls of four deaths,
  a Goliath blown apart, props a level swings, life rings blown off a wall. The gibs bounce where the reference
  itself strays as far; the rest is the rebound of B2 and a collision between two props after fifteen equal
  seconds.
- Each exception prints its bound, the worst case now and how many cases it covers; a case past its bound fails
  the part again, and an exception that covers nothing is printed to be struck.

## What is recorded

Each exception in `tools/dev/physics-recorded.txt` names its item of `physics-closing.md`, the cases it covers,
its bound (the size it was measured at) and what differs; the certificate prints them under its verdict, fails a
case that grows past its bound, and marks an exception that no longer covers anything so that it is struck. By
kind:

- PhysX 3.4's own solver and contact generators (B1 to B3, B13): how a sliding body pitches and sinks, the contact
  points on height fields, meshes and hulls, how stacks settle, where a struck body ends and how it spins after
  (`strike`, and `kick`: a light body kicked into a wall it rests against), the reports that follow such motion.
- Pushing out (B4, B5): the speed left in a body made inside another, after it is pushed out; a Leviathan made
  into a Viper (C7).
- Shares that are free (B6, B9): how wheels on their stops share a heavy body's weight (the total is equal), a
  standing car's loads on twisted ground.
- Tires on landings, slopes and tracks turning on the spot, ledges and steep faces, a hover body's landing (B7,
  B8, B10, B11).
- Cars with clamped tires braked to a stand (C1, C3): a few degrees apart after the brake, which the next turn
  carries on; 46.6 to 64.3 units over 800 to 2,900 of driving.
- Runs onto platforms and a lift-off (C8, C9, E1): the Manta, Nightshade and Darkwalker onto vCTF-Sandstorm's
  raised platforms at speed, the Cicada lifting off its hull, the hoverboard (2 % of its way).
- Ragdolls and explosions (D1, D2, E5): a limb up to 66 units, the hips of explosion deaths 58 (the reference
  from itself 32), gibs.
- Cloth (E6): PhysX 2.7's sheet of stiffness 1 stretches 3 % and sways, PhysX 3.4's cloth solver holds it.
- The world (E2 to E4): a thrown turret's roll after its first landing, two props hung together that knock into
  each other otherwise, life rings blown off a wall.

Not in the layer, because nothing uses them (`tools/dev/scan-physx-features.py` over the 1,019 packages it
reads): PhysX force fields and fluids.

## Changes inside the library

`Thirdparty/PhysX34` is NVIDIA's source with changes, each marked `engine-ut3` (`grep -rn engine-ut3
Thirdparty/PhysX34/Source`); the solver's are told with the items they close in `physics-closing.md`:

| Change | Files |
|---|---|
| Friction along two directions fixed by the normal | `DyContactPrep`, `DyContactPrep4` |
| Patch friction solved at the end of the position passes | `DySolverControl`, `DySolverConstraints`, `DySolverContact`, `DySolverContext` |
| Patch friction as 2.7.3's: directions, whole response, anchors and their keeping, runs of four, slip | `DyContactPrep`, `DyContactPrep4`, `DyContactPrepShared`, `DyFrictionCorrelation`, `DySolverConstraints`, `DySolverConstraintsBlock` |
| A height field's point as 2.7.3's record: one patch per contact, normal and friction together, the contact cache's anchors | `DyDynamics`, `DyContactPrep`, `DyContactPrep4`, `DyFrictionCorrelation`, `DySolverConstraints`, `DySolverContact` |
| A box on a height field at 2.7.3's points; a hull's plane points in its cooker's order | `PxcContact`, `GuLegacyContactBoxHeightField`, `GuContactPlaneConvex` |
| An island's pairs newest first, each pair of actors' together (each pair's making step, each shape's serial) | `DyDynamics`, `PxsContactManager`, `ScShapeCore`, `ScShapeInteraction` |
| A hull's polygon contacts all kept, in the polygon's order | `GuContactPolygonPolygon` |
| A box's plane contacts at its corners on or under the plane, made every step | `GuContactPlaneBox`, `PxcContactCache` |
| The sleep test's strict comparison | `DyBodyCoreIntegrator` |
| A body's step as 2.7's: h v rounded once, the closed form's turn in extended precision and not normalised | `DyBodyCoreIntegrator` |
| A NEON lane splat's index kept in range in the branches it does not take, which clang checks (32-bit ARM) | `PxShared/.../neon/PsUnixNeonInlineAoS.h` |
| Interactions counted per pair of actors, joints by 2.7's rule | `ScShapeInteraction`, `ScScene`, `ScBodySim`, `ScConstraintInteraction`, `ScNPhaseCore` |
| A plane near a shape from 0.125 | `GuBounds` |
| A box-box offset of exactly 0 taken as negative | `GuContactBoxBox` |
| A joint's hard rows take back 0.7 of their error in a step, and a hard limit lets a body approach it at that share of its gap; a spring row all of its error | `DyConstraintSetup`, `DyConstraintSetupBlock`, `DySolverConstraint1D` |
| A D6 joint's hard angular limits as 2.7's: measured in the tangent of a quarter of the angle from 0.025 before the limit; both swings a cone of `1 / (cos^2 / first + sin^2 / second)`; one swing alone the angle about its axis | `ExtD6JointSolverPrep` |
| A locked point's rows along its error and its plane space, each body turned about its own anchor (a hard linear limit's row too), a joint's linear rows after its limits | `ExtConstraintHelper`, `ExtD6JointSolverPrep` |
| A soft limit as 2.7's soft row: each pass takes a share of the way to its target, whatever it applied before; its velocity pass is 2.7's pass after the positions move, without the part that pushes back inside (`Px1DConstraintFlag::eRELAXED`); a soft linear limit acts from 0.01 short | `PxConstraintDesc`, `DySolverConstraint1D`, `ExtConstraintHelper` |
| A joint's drives as 2.7's: soft rows (`PxD6JointDriveFlag::eNX27_SOFT`), a velocity motor's rows beside them (`eNX27_MOTOR`), 2.7's errors and axes, each body turned about its own anchor | `PxD6Joint`, `ExtConstraintHelper`, `ExtD6JointSolverPrep`, `DySolverConstraint1D` |
| An island's joints in 2.7's order (its bodies in the order made, each body's joints the newest first), kept by the partitions | `DyDynamics`, `DyConstraintPartition` |
| Joints counted as made too (`creationSerial`), their order by it | `DyConstraint`, `ScConstraintSim`, `DyDynamics` |
| A wheel's rows as rows of the solver (`PxConstraintFlag::eROW_FORCES`): PhysX 2.7's soft row and tire row with give (`Px1DConstraintFlag::eNX27_SOFT`, `eNX27_GIVE`), up to 64 rows solved in the order given and never batched, each row's impulse written back; such a constraint is no joint where interactions are counted | `PxConstraint`, `PxConstraintDesc`, `DyConstraintPrep`, `DyConstraintSetup`, `DyConstraintSetupBlock`, `DyConstraintWriteBack`, `DySolverConstraint1D`, `DySolverConstraints`, `ScConstraintInteraction`, `ScShapeInteraction` |
| A shape sunk into a height field held while any of it reaches the surface: the older field contacts where the unified find none | `PxcContact`, `GuLegacyContactSphereHeightField` |
| A triangle without area left out (below) | `GuPCMContactConvexCommon` |
| PhysX 2.7's hull grower (below) | `InflationConvexHullLib` |
| A hull as PhysX 2.7's cooker left it, taken as it is: its polygons in their order, nothing validated, a vertex on fewer than three polygons kept, its bounds and mass properties (`cooking/PxConvexHull27.h`) | `ConvexMeshBuilder`, `ConvexHullBuilder`, `Cooking` |
| A triangle mesh as PhysX 2.7's cooker left it: neither cleaned nor welded, each triangle's convex edges given (`cooking/PxTriangleMesh27.h`) | `TriangleMeshBuilder`, `Cooking` |
| Bodies counted as made (`creationSerial`) and an island's bodies taken in that order; the partitions not balanced over a batch of islands; a four-wide block of rows from one island | `PxcRigidBody`, `DyDynamics`, `DyConstraintPartition` |
| The float functions (`PxTan`, `PxAtan2`, `PxSin` ...) computed in double and rounded once: the same in every C library, natively as on the page | `PxMath`, `PxUnixIntrinsics`, `PxWindowsIntrinsics` |
| The SSE reciprocal and square-root estimates (`_mm_rcp_ps`, `_mm_rsqrt_ps`) replaced by exact divides, as WebAssembly computes them: the cloth solver's and the vector library's | `PsUnixSse2InlineAoS`, `PsWindowsInlineAoS`, `LowLevelCloth/sse2` |
| A cloth mesh's edges in the order PhysX 2.7's cooker gives them, and the cloth solved as PhysX 2.7 solves it, in the layer (no longer PhysX 3.4's cloth) | `NxCompatCloth` |
| The step and cooking without flush-to-zero and denormals-are-zero: tiny numbers kept, as WebAssembly and 2.7's x87 keep them | `PsUnixFPU`, `PsWindowsFPU` |
| An anisotropic material's contact as 2.7's point record: rubbed across and along the material's direction, each row within its own bounds; a height field with a hole sample met as an ordinary shape, its anisotropic points with the shape's own material (`solver/PxMaterial27.h`) | `DyDynamics`, `DyContactPrep`, `DyContactPrepShared`, `DySolverConstraints`, `DySolverContact`, `PxSolverDefs`, `NpMaterial` |

**The hull grower** (`PhysXCooking/src/convex/InflationConvexHullLib.cpp`). The engine asks for every hull grown
by its skin width (NX_CF_INFLATE_CONVEX), and PhysX 3.4 keeps PhysX 2.7's grower for that beside its newer
cooker, without three of 2.7's rules, measured on single calls (physcall `bevel`, and `hulls` for the hulls a
map asks for, written out by the layer with `NXCOMPAT_HULLS=<file>`; `tools/dev/physcall/hulls.py` compares
them). The box the grower cuts from is the points' bounds grown by two and a half skins. Every edge whose faces
meet at 60 degrees or less gets a plane of its own along its bisector, grown by the skin, kept unless a face lies
within 3 degrees of it; without it a sharp edge grown by the skin reaches out by skin / sin(half its angle).
And the box is cut by 35 planes at most, those that cut most first. With them 2,243 of vCTF-Sandstorm's 2,259
hulls come out within a tenth of a unit of 2.7's and none further than 9 units: faces that meet near the
grower's 3-degree merge angle, merged on one library and not on the other. Last, a plane with corners of the box
over it and none under it cuts all of it away, and 2.7 then cooks no hull. Such a plane comes of points far
thinner across than they are long, whose faces lie within the grower's paper width (a thousandth of the box's
diagonal) of every corner; PhysX 3.4's cut gives nothing for it and the grower kept the uncut box, grown by half
the points' length on its sides (physcall `needle`). The layer then makes no hull either, as 2.7.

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
