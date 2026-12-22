# Physics: every open item, and the plan that closes them

The physics outside Windows runs on PhysX 3.4 behind the engine's PhysX 2 calls (`Source/NxCompat`,
`physx-layer.md`). `tools/dev/certify-physics.py` compares it with the original (PhysX 2.7) in three parts and
fails in all three. This file is the whole list of what stands between that and a pass, and the order the items
are taken in. An item is struck from the list in one of two ways:

- **equal**: the test named for it passes at the certificate's tolerance, or
- **recorded**: what differs is said in a sentence and shown by a test of its own, and its measured size is
  its bound. Such an item is written into the certificate as a named exception with that bound; the
  certificate then passes only with that list printed under it, and anything that grows past its bound fails
  it again.

PhysX 3.4 is a rewrite of PhysX 2.7, not a copy: it cannot be made to match everything 2.7 did, and the game
already plays as the original does. So each item is worked for general rules, a law that holds across shapes,
grounds and cases, which get it almost all the way. What would take a condition per shape, per ground or per
case to remove, or is the rewrite's own solver showing through, is recorded and not chased. Planes matter only
to the probes (the game makes none): no rule is made for planes alone. Every item is still examined, so that
no gap is left unseen.

## Progress

Where the work stands; updated in the commit that moves it. Every stage is done: the physics is certified.

- Stage 1:
  - A1 **closed (equal)**: the single calls are judged against the retail game's own PhysX 2.7.3 DLLs (Windows,
    under wine: `tools/dev/physcall/windows`), which give the same numbers as the 2.7.3 library for Linux in all
    but 56 of 1,072 cases (rounding of another compiler). The game-side reference build is 2.7.3 too, with the
    retail game's DLLs (`Thirdparty/PhysX2/README.md`). Found on the way: what was taken for differences of 2.7.2
    and 2.7.3 (`strike.ground.*`) were differences of the two builds of 2.7.3; 2.7.2 and 2.7.3 for Windows differ
    in 9 cases (large turned hulls, a box pressed onto terrain that falls through it on 2.7.2).
  - A2 **closed**: a case is allowed what the library itself leaves undetermined, measured, not chosen: the 2.7.3
    library for Linux and the same with gravity a hundred-thousandth off are run beside the reference, and a value
    may differ as far as they stray (`compare.py --spread`). Six cases are equal only by that; the tumbling cases
    of `hover`, `steep` and `ledge` are not among them (the library's own runs stay together there), so they are
    real differences and stay in B.
  - A3 **closed**: the certificate counts what bodies do and what wheels and contacts report apart; both count.
  - B13 **closed (equal)**: a contact report names the actor made first as the pair's first, its forces are on
    that actor and its normals point towards it, and it gives no force per point; the layer had PhysX 3.4's
    order (`report`). The friction force is never filled on either.
  - B15 **closed (equal)**: PhysX 2.7 weighs a wheel as a cylinder about its suspension axis, not its axle
    (`masswheels`). Found by the same case: the layer's `NxVec3::operator[]` indexed from `x`'s own address,
    which the optimizer is free to break (it did: the case read zeros and NaNs); it indexes the object now.
  - B14 **closed (equal)**, in stage 6: PhysX 2.7.3's cooker turns a turned box of 23.95 to 25.36 units across
    into a hull or a box by its hull grower's own rules (the box it starts from, bevels, 35 planes: below, "the
    world under it"); with those in PhysX 3.4's grower the search (`PHYSCALL_HULLBOX=1`, 124 lines) is equal.
  - A4 **closed**: on the library itself a wheel pair's share is free (`skid.clamped.four.wheels`: a wheel carries
    212 or 189 for gravity a hundred-thousandth off), which the spread of A2 now allows; the layer's share does not
    move with such a nudge (207.14, 207.13, 207.10). The 32-bit builds already do their floating point in SSE.
  - A5 **closed**: ten vehicle maps were probed from high above (`probe <tag> <half> <step> <above>`) for flat
    terrain with nothing standing on it; the plain of WAR-Torlan (8,000 by 6,400 units within 60 of one height)
    carries seventeen more courses (`torlan-<vehicle>.txt`: top speed, a long turn, a stand; fliers land there),
    judged by the certificate beside the short ones. On the build before the contact laws below, 15 of the 17
    passed there.
  - A6 **closed**: the reference's ragdoll started a tenth of a unit away lies 3.6 units off at the hips, 18 at
    most for any body: the reference is repeatable, and its spread is part of the allowance (`run.sh refn`).
  - Stage 1 is done. Its certificate: in the table of `physx-layer.md`, "The certificate" (rewritten at the end
    of stage 2).
- Stage 2:
  - B1, under way. Laws measured and made (commit "contacts rub and are solved in PhysX 2.7's way"): friction
    along directions fixed by the normal, each limited on its own; a patch's friction solved once, at the end of
    the position iterations; a pair with a height field rubbing point by point; a box or hull on a height field
    touching at its own corners; the contacts of a body with a plane or a height field in the order they stand
    on its shape. A box or hull on a height field keeps all PhysX 3.4 found unless three corners or more of it
    lie on the field (a light box under a heavy one fell through with fewer). Open in B1: a body on a triangle
    mesh (its contacts differ from PhysX 3.4's: `rublaw.mesh.*`), a hull let down on terrain (the order or set
    of its points: `rubtip.terrain.hull.*`), two balls and edges.
    2.7.3's own friction law, read from its core library, is in (LOG "The friction law of 2.7.3 put into the
    layer"): patches as 2.7.3 rubs them, a height field's points as its own record, a box's and a capsule's field
    points, a hull's plane points in its cooker's order; physcall 755 to 616 differ (140 equal now). Moved away
    and traced: `rub.balls` (pair order), `kick.disc.*` (the disc's cooked numbering), `kick.box.e0/e3` (box on
    box), `strike.ground.rough/bouncy`, nine `skid.*` (wheel loads); `kick.disc.e0.hard` 474 is past its bound.
    Then (LOG "One body's pairs in 2.7.3's order, a pair that stops touching, a box sunk in a field"): an island's
    pairs newest first, each pair of actors' together; a pair of actors that stops touching wakes its bodies; a box
    sunk in a field at all its corners in 2.7.3's order; a hull's contacts only where it touches, all of its
    polygon's points: physcall 616 to 599 differ, `rub.balls`, `kick.*` but `kick.box.e0` (19) and `kick.disc.e3`
    (27), `strike.ground.*`, `stack.terrain.pressed`, `reach.terrain.box.out0` equal; against `cdfd17e1` only the
    nine `skid.*` lines are further, and with the wheels branch merged (its head `5d440d0b`) they are equal or
    within one time what is allowed, nothing further than on that branch alone.
    Then (LOG "A box on a plane, made afresh at its corners on or under it", "A ragdoll's thigh made into its
    cloth's box"): a box's plane contacts only at its corners on or under the plane, made every step; a capsule
    made before its box takes its points from its axis' end: physcall 599 to 590 differ, `kick.box.e0`, `rub.face.*`
    (six), `report.wall.*`, `stack.set.ten` equal; the game's ragdoll any body 61.5 to 46.6 units at worst. The
    certificate's calls part: 250 in motion, 4 in reports, 216 by five times, 336 recorded (345 before), no recorded
    bound passed; `rubtip.*` and `sleep.in.*.hull.awake` cover nothing and are struck; the page's physcall is the
    native one line for line.
    Then (LOG "A capsule on a box: PhysX 2.7's own contacts", "Two boxes: clipped without the contact distance"):
    2.7.3's capsule-box generator in place of PhysX 3.4's (the order rule for a capsule on a box taken out), two
    boxes clipped without the contact distance and their depths summed as 2.7.3's x87 does: at 2.7.3's poses after
    the floating ragdoll's first step every capsule-box pair and nine of seventeen box-box pairs are equal (the
    other eight: which of two faces equally deep to the last bits is the reference). physcall 590 differ as
    before (`pair.car.car`, `report.stack.first.force` nearer; `pair.hover.car` one time further after its own
    parting); the game's ragdoll the hips 20.1 to 19.2, any body 46.6 to 59.6 (it parts in its first frame at
    the ankle's box in the terrain, the cloth and the joints, before and after). The calls part as before: 250,
    4, 216, 336 recorded, no recorded bound passed; the page's physcall is the native one line for line. Open
    (LOG "The head gib, two courses' first partings and B13's reports"): the gibs' start, the Cicada's wake in
    two terrain fields, the older Manta's last hover push (the wheels), `report.stack.force`, `kick.disc.e3`.
    Then (LOG "A box deep under a plane"): a box's plane corners at most six, in 2.7.3's order: physcall 590 to
    582 differ (`depen.box.0.4.*`, `depen.box.0.2.*` and `reach.plane.box.*` equal or nearly; `depen.box.0.2.iter1`
    and `.iter2` further in their second step, one patch of six on 2.7.3 against two). The calls part: 250, 4,
    216, 328 recorded, no recorded bound passed; the page's physcall is the native one line for line.
    Then (LOG "Two boxes: the second box's faces clipped without the contact distance too", "A ball on a hull"):
    two boxes clipped exactly against either box's face (the floating ragdoll's first step: every pair of boxes
    at 2.7.3's points; `pair.hover.car` 298 to 284) and a ball's contact with a hull on the ball: physcall 582 to
    580 differ. Measured, not closed (LOG "A square box's anchors, a capsule level in a field, ..."): the square
    box's anchors (a tie of its two edges, the floor), the capsule level in a field (2.7.3's four points, eleven
    on the layer), `kick.disc.e3`, `tow.wall.inside` (the tow), the Darkwalker's and the Stealthbender's frames.
    Then (LOG "A box on a height field: its points at its corners themselves"): a box's field contacts at its
    corners: `stack.terrain.jointed` 72 to 71 (its step 5 rows now 2.7.3's masses; it parts at step 6). The calls
    part: 250, 4, 216, 326 recorded (328 before the round), no recorded bound passed; the page's physcall is the
    native one line for line.
    Then (LOG "A capsule on a height field: PhysX 2.7's own generator"): a capsule on a field by 2.7.3's generator:
    physcall 580 to 578 (`depen.capsule.0.2.field` and `.across.0.2.field`, 59 times what is allowed, equal).
    Then (LOG "A point on a height field: its normal row along its frame's first axis"): physcall 578 to 577.
    Then (LOG "A box or a hull on a mesh: a triangle through the hull's centre gives no contact"): 577 to 576.
    Then (LOG "A capsule on a hull: PhysX 2.7's own generator"): 576 to 575 (`contacts.capsule.hull.0.03` equal).
    Then (LOG "A ball on a height field: PhysX 2.7's own generator"): 575 to 573 (`contacts.ball.field.*` equal).
    Then (LOG "Two boxes: their contacts made afresh every step"): 573 to 572 (`report.stack.first.patch` equal,
    `report.stack.first.force` 72 to 4).
    Then (LOG "A patch's anchors measured as 2.7.3 for Windows measures them"): 572 to 574 (`depen.box.0.06.iter4`
    and `.0.2.iter4` equal; four lines further at ties of a square face's edges that the two 2.7.3 builds decide
    apart, `rublaw.box.short` at a patch 2.7.3 renews and the layer keeps).
    Then (LOG "A kept patch's friction: the older body's normal, the newer body's anchor"): 574 to 573
    (`report.stack.first.force` equal).
    Then (LOG "A report's normals: each point's own, through the contact's frame"): 573 to 575
    (`report.stack.force` 32 to 12 times what is allowed, its rest one float step of a normal; two cases one time
    over for the same reason).
    Then (LOG "A ball on a mesh: PhysX 2.7's own generator"): 575 to 573 (`contacts.ball.mesh.*` equal).
    Then (LOG "A capsule on a hull: 2.7's point-triangle distance, its contacts made afresh"): 573, the capsule's
    second step on a hull made as 2.7.3 makes it (no longer from the contact cache).
    Then (LOG "A plane's frame as 2.7.3 makes it"): 573 to 575 (`rub.feet.pushed`, `depen.box.0.2.iter8` and
    `.iter16` equal); on the integration tree 179 to 173 (`report.wall.*` equal).
    Then (LOG "A ball touches a plane only on or under it"): 575 to 574 (`reach.plane.ball.out2` equal again); on the
    integration tree 173 to 172. Every `rub.*` case equal on both trees: its recorded line struck.
  - B5, under way. Laws measured and made: PhysX 2.7's sleep is PhysX 3.4's own counter (0.4 s; below 0.2 s the
    step's velocities are summed and their energy per mass tested against the threshold, times one and the
    body's interactions; a test passed resets the counter by the energy's share) with these differences, now in
    the layer and in `Thirdparty/PhysX34`. The test is strict (an energy just equal to the threshold lets the
    counter run). A body about to sleep is damped each step by (counter / 0.2)^(sleepDamping * dt), the counter
    no less than 0.01 (15 `sleepdamp` cases equal to the sixth digit, the step each falls asleep included).
    putToSleep and wakeUp wait for the next step: isSleeping tells the state after the last step, a body put to
    sleep keeps its velocity until then and loses what is given to it meanwhile, only wakeUp takes the call
    back, and a push that is not to wake a sleeping body is dropped (`wake`: 42 cases). The interactions are
    counted per pair of actors, not of shapes; a plane counts from 0.125 away, whatever the body's size or skin;
    a wheel counts what its sphere meets along its travel (a shape of its own in PhysX 3.4 that makes no
    contacts); a shape that does not collide counts, a pair kept apart by groups or by the actors' flags does
    not; a joint counts once for its pair of bodies with what else joins them, once each to the world, not at
    all to a static actor (`sleepcount`, `sleepground`: 172 cases). The layer's earlier fit that kept a body on
    wheels awake while it moved is gone. `sleep` went from 23 differing cases to 4: a body on wheels on its
    stops (`wheels.bottomed`, the stop's dynamics: B6), a box made inside a sleeping one
    (`pair.fresh.awake`), and a hull made inside a plane or a mesh (`in.*.hull.awake`, how far and how fast it
    is pushed out: with B1 and B4). A frame that needs more steps than allowed keeps one step of the
    rest for the next frame (the layer dropped it): `timing` is equal.
  - B4, under way: a box made at the very middle of another leaves along that box's first axis on PhysX 2.7 and
    went the other way here, PhysX 3.4's box-box test sending an offset of exactly 0 to the other side:
    `inside` is equal.
  - B12, under way: a sheet thinner than two skins that is grown by its skin is a box one skin larger every way
    on the 2.7.3 library for Linux (the Windows build of the same library makes a hull of ten corners of it,
    0.04 larger and 0.02 off: what the library leaves undetermined); PhysX 3.4's growing cooker made it smaller
    and off its middle. Such a box is grown by the layer now: `flat` is equal within the library's spread.
  - A body made sunk into the ground (`depen`: a box, a capsule lying three ways, a ball; five depths; 1 to 16
    iterations; plane, height field, mesh, box) is pushed out by 0.8 of its depth beyond two skins a step on
    both, with the same speed left over on a plane. A capsule's two contacts are solved from the end its axis
    points to on a plane, where they lie on the plane and not at the bottom of its spheres, and from the other
    end on a box (its spin was the mirror image, or 9 % off): now equal at a depth of 0.1 whichever way it
    lies. Open there: how its spin fades in the steps after (0.5 %), a body sunk past its own height, a box
    wholly under a plane (spun the other way: the game makes no planes), and the height field and the mesh,
    where the speed left over and which shapes are pushed at all differ.
  - `contacts` prints every contact point a pair reports, in the library's order (where on the body, normal,
    depth). A box half sunk into a flat height field has its four lower corners on PhysX 2.7, in the order of
    the law above; PhysX 3.4 makes sixteen there (where the field's triangle edges cross the box, and at its
    middle), of which only two are corners, so the layer's corner rule kept them all. A capsule on the field:
    three or four on 2.7, twelve on 3.4. A capsule on a mesh: in the first step two (one triangle's) on 2.7,
    four on 3.4; the same four after.
  - PhysX 3.4's legacy height field contacts (`PxRegisterLegacyHeightFields`, the code that descends from 2.x)
    come nearer the library's than the unified ones the layer registers: a box has its corners and the points
    where its edges cross the field's grid (ten), a capsule three, as on 2.7, though one is elsewhere. Over all
    the cases they change only `stack` (8 differing to 6) and `reach` (5 to 10). Not taken yet: with the corner
    rule above they may give the library's own set; to be tried again with `contacts`.
  - The ragdoll differs from its first recorded frame (the hips 1.7 units, an ankle 6, where the reference's
    own spread is 0.1): before it lands, so how it is made and its first step come first in stage 6.
  - Checked against the ragdoll (D, stage 6), each contact law of B1 switched off in turn: none brings the
    layer's ragdoll nearer. Without the friction solved at the end of the iterations the layer's ragdoll is
    chaotic (started a tenth of a unit away it lies 71 units elsewhere; with the law 4, the reference 3.6), so
    the law stays and the ragdoll's 84 units are a difference of its own. `run.sh pxn` and the certificate now
    show the layer's own spread beside the reference's.

  - Stage 2 is done (B1 to B5, B12, C6). The general laws above are in the layer; what they leave is recorded
    with its measured bound in `tools/dev/physics-recorded.txt` (B1 rubbing and contact sets, B2 strikes, B3
    stacks, B4 bodies driven or made sunk into the ground, B5 a body made into a sleeping one and a hull made
    inside the ground, B12 the one joint case at the tolerance, B13 the reports that follow those motions). C6's
    single calls (`inside`) are equal; the vehicle made in a blocking volume is looked at again with the courses.
- Stage 3 (B6, B7, B9): one law found, a tire without grip along itself keeps its own spin (the hover tires'
  reports equal). Recorded: how six wheels on their stops share a heavy body's weight (the total equal, the share
  free as in A4), a wheel meeting its stop, a car perched on a ledge, the tires' landings and drops, tracks
  turning on the spot (they hold and slip in turn where 2.7's settle), a standing car's loads and reports. Done.
- Stage 4 (B8, B10, B11): the hull's rubbing is seen by the clamped tires only (the place given also to a body's
  first wheel was a condition no case needed). Recorded: a hull or belly on soft tires, ledges met below the
  travel, steep faces, the hover body's landings and its turn at rest. Done. The whole certificate at this point
  is in `physx-layer.md` ("The certificate"): the calls pass with 508 cases recorded, courses 10 and 15 of 17,
  the ragdoll 84 units at the hips.
- Stage 5 **done** (C1 to C5, C7 to C9, E1).
  - An instrument fault first: the game's random numbers. On Unix appRand was the C library's rand() and
    appFrand drew from appSRand's stream, so every random force (a chopper's jostle, MaxRandForce; a script's
    Rand and FRand) differed from the Windows reference whatever the seed. Unix and the page now draw
    Microsoft's rand() sequence and range, a stream for each thread: the Cicada's course on vCTF-Sandstorm went
    from 305 units apart to 40 and passes.
  - C2: a hovering flier is chaotic in the original too: the reference against itself started a tenth of a unit
    away parts by 45 to 54 units within three seconds of hover (Raptor, Fury); the layer parts from it as the
    flier climbs. Recorded.
  - C4: a car standing on uneven static meshes rocks on the reference and comes to rest on the layer; not
    reproduced by single calls; on the certificate's courses both builds take the same throttle branch, so it
    decides none of them. Recorded.
  - The Leviathan's course showed that the hull's rubbing is to be seen by the body's first wheel's tire too
    (19.5 units with it, 38.7 without): no single call needs it, the game does. Kept, and the lesson kept: a
    rule is not dropped until the courses have run without it.
  - D1, looked at here: PhysX 3.4's legacy height field contacts (the line of PhysX 2's) give a box on a field
    its corners, and the ragdoll's feet then stand on terrain from the first frame as on the reference (the
    ankles 5.4 units up against 5.5; they were at 0), the single calls as before. But cars on the same terrain
    pull away 15 % slower (the Hellbender's course 46 units to 97) and the Cicada lands otherwise (40 to 168):
    not taken; the unified ones stay.
  - The older scripts, judged like courses: the Leviathan made onto a Viper (C7) passes (11 units); the Cicada
    lifting off (C9), the Manta, Nightshade and Darkwalker onto platforms (C8) and the hoverboard (E1) part by
    224 to 3,770 units, the Manta stopping at an edge the reference rides over. `run.sh refn` now moves a
    spawnat's offset too, so that their reference's own spread is measured before they are judged.
  - The ragdoll script is two falls in a row; the pawn is now put back where it stood before the run, so that
    the second fall no longer carries where and when the first came to rest. Both falls lie some 20 units from
    the reference's at the hips, 60 for a limb (the layer steady to 7 units): recorded (D1 above for the feet).
  - The older scripts are in the certificate as a third set of courses. With the 40 recorded exceptions
    (`tools/dev/physics-recorded.txt`) the whole certificate passes: calls, courses and the ragdoll. Stage 5 is
    done.
- Stage 6 **done** (D1 to D5, E2 to E8): the ragdoll part passes, every script of E is in the certificate (its
  fourth part, `world`), and the census is explained (E8).
  - E7 closed: no retail map or package uses PhysX force fields or fluids (`tools/dev/scan-physx-features.py`
    over the 1,019 packages: RB_ForceFieldActor, NxForceField, the fluid emitter modules nowhere; the radial
    force actor of DM-CarbonFire is the engine's own push through forces, which the layer has).
  - E6 done: cloth is used (the CTF flag, UTCTFFlag: bEnableClothSimulation and wind, in every CTF and vCTF
    map), and the layer now has it (`NxCompatCloth.cpp`, over PhysX 3.4's cloth solver, which is in the
    library on both the native and the page's builds; the engine is built with cloth on). A cloth mesh is the
    cooked points and triangles, made into a fabric when the first cloth of it is; a cloth's particles stand in
    the world, each weighing the density times a third of its triangles' area; what is attached (to a place,
    to a shape it follows) is a particle without weight put where it belongs before every step; the wind and
    every addForceAtVertex are the particles' accelerations; it collides with the scene's shapes by the groups
    masks; after every step its particles and their normals go into the engine's mesh data. On
    vCTF-Sandstorm the four flag cloths are made, the one in view waves (NXCOMPAT_LOG reports their bounds
    each second), those out of view are frozen as the flag asks. Against PhysX 2.7 (`physcall cloth`: a sheet
    hung, softened, damped, in the wind, dropped onto a box) the solvers differ: 2.7's stiff sheet stretches
    3 % and sways, 3.4's holds; recorded. Left as values without effect: pressure, tearing, two-way
    collision and attachment, valid bounds.
  - D5, E2 to E5 **recorded**, the certificate's fourth part (`world`): `deaths.txt` (a death standing, at a
    jump's top, by the player's own rocket, one that gibs), `debris.txt` (a Scorpion destroyed where it stands,
    then a Goliath whose turret is thrown off), `carbonfire.txt` and `stranded.txt` (the props of the only two
    levels that place any, `tools/dev/scan-physics-actors.py`: three hung on joints beside a force actor, six
    life rings, one on a hinge). The game gives both builds the same pushes (the record's `I` lines). Equal: the
    burning Scorpion (1.9 units), the Goliath's wreck (4.4), the hung prop the others leave alone (4.4 over 7,700
    units of swinging), the props nothing touches. Recorded: the turret is equal in flight to its first landing
    (1.3) and rolls 200 units further on the reference; life rings blown off a wall rebound otherwise (B2; the
    single call `kick` has the rebound within a few per cent, the spin after not); the two hung props knock
    into each other otherwise after 15 s; gibs and ragdolls of explosions (the hips 58, the reference from
    itself 32). On the way: the harness read a destroyed actor through a stale pointer (a crash once the memory
    was used again; it now lets go of actors that left the world), the debris script made the Goliath into the
    player and onto the Scorpion's remains (both builds pushed it out, B4), and bots made the props' level
    another match on each run.
  - E8, the census (`tools/dev/phystest/census.sh`; the harness's `census` writes the scene's bodies, joints,
    cloths and shapes by kind) found the reference at fault, not the layer: the retail packages' cached convex
    hulls are cooked for NxQuickLoad, the reference build makes convex meshes without it, and every cached hull
    failed, so its static meshes with simple collision had no rigid-body collision at all (vCTF-Sandstorm: 28
    static bodies against the layer's 2,368, no convex or box shape among them; 1,643 "Could not create new
    Shape"). The layer never read that cache (its SDK version makes it out of date) and cooks the hulls on load.
    The engine now cooks the elements again when the first hull of cached data cannot be read; the reference
    then has the layer's shapes to one hull (3,453 convex and 153 boxes on static bodies against 3,452 and 153).
    Every course and ragdoll record before this was taken against a reference world without those shapes, so
    the courses and the ragdoll are measured again and their recorded bounds set anew.
  - Measured again: the platform scripts came closer (the Manta 3,099 units to 1,106, the Nightshade 852 to 366,
    the Darkwalker 385 to 150, the Cicada lifting off 849 to 764, the Fury 257 to 223); on vCTF-Sandstorm the
    Cicada (142), Manta (65) and Raptor (98) parted from the first frames. Those are the vehicles whose game code
    adds random forces (UTVehicleSimChopper's MaxRandForce, the air vehicles' jostle of 200 every frame they
    hover slowly), and the harness's `rand` showed the two builds' random streams one draw apart right after the
    vehicle is made. gdb on the layer named the draws: the weapon lockers' proximity check sets its next time
    to `TimeSeconds + 0.15 + 0.1 * appFrand()` and draws again when the clock passes it, a float comparison on
    the game's clock, no physics in it. The Windows builds were compiled with Epic's /fp:fast, which reorders such
    sums, and the Linux build with strict SSE: a check falls a frame apart, the stream shifts by one, and every
    random force after it differs. The Windows builds now use /fp:precise, the same arithmetic as the others.
  - Three more causes, each found by tracing every draw (script Rand and FRand by function, the lockers, the
    jostle) on both builds: the layer's run tree had kept compatibility level 1 from an earlier run and turned
    every pawn's shadow off when the player entered a vehicle (an FRand each), so `run.sh` now runs both sides
    at level 5 (-CompatScale=5); a player's character is made when its streamed textures are in, on a frame the
    disk chose (the reference also strayed from itself between runs, the Raptor by 56 units), so the harness
    finishes background loads and texture streaming every frame; and `FVector(appFrand(), appFrand(),
    appFrand())`, the air vehicles' jostle, gets its three numbers in the other order on Linux (Visual C++
    evaluates a call's arguments last to first, Clang on Unix first to last), so such draws are now made into
    locals in Visual C++'s order (the jostle, a uniform vector distribution, a light environment's sample
    points; the rule is in CLAUDE.md). With that the two builds draw the same numbers, the reference repeats
    itself exactly, and the vCTF-Sandstorm courses come to: Cicada 141.8 units to 17.8, Raptor 98.3 to 31.2
    (both pass), Manta 63.8 (equal to 0.05 for 8.5 s, then its jump while the hover wheels are pressed, 1 % of
    the speed, and a hard landing on them: the wheel residuals of B6 and B11).
  - The Leviathan made onto a factory's Viper went from 11 units to 26 with the reference's hulls restored, and
    the world under it was the cause: of 6,493 rays down over 4,000 units around the factory (`probe`), 255 met
    other heights on the two builds, the layer's within half a unit of the engine's own trace, the reference's
    up to 105 units above it. The hulls a map asks for are now written out by the layer (`NXCOMPAT_HULLS=<file>`)
    and cooked again on both libraries (physcall `hulls`, `tools/dev/physcall/hulls.py`): PhysX 3.4's copy of the
    old hull grower lacked three of 2.7's rules, measured on single calls (`bevel`: wedges of every edge angle,
    size and turn, needle pyramids, balls of 12 to 128 points) and now in `Thirdparty/PhysX34`. The box the grower
    cuts from is the points' bounds grown by two and a half skins (it was the bounds: a hull did not grow past
    its points where no face of it cut the box). Every edge whose faces meet at 60 degrees or less gets a plane
    of its own along its bisector, grown by the skin, which cuts when it cuts enough (a sharp edge grown by the
    skin otherwise reaches out by skin / sin(half its angle): 200 units on a rock of vCTF-Sandstorm). And the box
    is cut by 35 planes at most, those that cut most first (it was 256). The single calls are equal but for an
    edge of exactly 60 degrees, which 2.7 itself bevels or not by the wedge's size; of the 2,259 different hulls
    of vCTF-Sandstorm 2,243 are equal within a tenth of a unit (1,013 before) and none is further apart than 9
    units (35 were more than 25). With these rules the layer's own conditions on boxes did no work any more and
    are gone: a turned box grown into a box up to 25.25 across, an upright box thinner than two skins, and the
    check that a grown hull fits its points; the cooking cases stay equal and the search over turned boxes is
    equal in all its 124 lines (it was two off): B14 is closed, its "no rule found" was the grower's missing
    rules. Courses and ragdoll measured again on the new world.
  - On the new world the certificate passes with 39 recorded exceptions (40 before). Around the factory's
    Viper every ray within 600 units now meets the same height on both builds; of the 143 of 6,493 rays further
    out that still differ, 122 meet the engine's own trace on the layer and not on the reference. The Leviathan
    made into the Viper is not the world, then: it is pushed out of the Viper faster on the reference (B4),
    rises 28 units, and comes to rest 10 units higher on its springs where the layer's rests on its stops (B6);
    recorded under C7 (25.8 units). The Manta's course is recorded under B11 (63.8). The Raptor's and Fury's
    hover (C2) and the ragdoll's hips (15.4 units, the reference from itself 16.4) now pass and are struck; the
    other bounds are set to the new measurements, the platform scripts' much lower than before (the Manta 3,099
    to 1,971).
  - E8, the census of all 66 maps (bot matches of six, a minute) on both builds: no body leaves the world on
    either (vCTF-Necropolis 3 and 3). Three differences, each followed to its cause:
    - Brush volumes: the layer's cooked-data version is not 2.7's, so the engine took the brushes' cached data
      as out of date and made their hulls anew from the brush (with the plain cooking), where the reference and
      retail cook the hulls the package holds; two volumes of vCTF-Containment came out with no hull at all, and
      the volumes' own line checks use those hulls too. The engine now keeps the package's hulls and only cooks
      them again (`UBrushComponent::InitComponentRBPhys`); vCTF-Containment's static shapes are then equal in
      kind, one by one, but for a sliver (7,000 by 8,000 units, 5 thick) 2.7 refuses to cook.
    - Boxes or hulls: the engine makes a box of a cooked hull with eight corners and three pairs of faces square
      to a thousandth of a radian (`RepresentConvexAsBox`). Near-boxes whose corners are off by a ten-thousandth
      pass that or not by chance: 2.7.3 for Windows and for Linux differ on them too (vCTF-Suspense: 20 pillars
      of one such hull). The same geometry either way.
    - Bodies that never sleep: a vehicle's own gravity is a force given each frame without waking it
      (`AddForceNoWake`); when the body fell asleep in the frame's first step, PhysX 3.4 woke it again in the
      second for the force (it wakes a sleeping body for any force, autowake or not). The factories' Mantas of
      vCTF-Containment stayed awake and reported their hull's contact every frame (6,525 reports to 77). The
      layer now gives a body that fell asleep in the frame none of the frame's forces (2.7 steps no sleeping
      body); the Mantas sleep from the same frame as the reference's, and the census of that map with one
      player is equal (34 awake on both, 77 and 77 reports).
    The rest is the bot matches themselves: bots that get stuck against a wall in one run and not the other make
    thousands of reports (vCTF-Suspense: a Hellbender on the level's own geometry 1,042 to 43, a Manta on terrain
    19 to 515 the other way). `census-detail.txt` counts the reports by the pair's classes and lists every body
    that does not move with its shapes.
    With both fixes, the census again on the layer (the reference build unchanged): static shapes equal in kind on
    51 of 65 maps, 11 more differ only as near-boxes made boxes or hulls, three have one blocking volume with one
    hull more (a hull 2.7 refuses to cook, as vCTF-Containment's sliver); contact reports over all maps 101,600
    (156,900 before, the reference 118,700), bodies awake after a minute 843 (925, the reference 689). E8 is
    explained.
- Stage 7 **done** (F1, F2):
  - F1 **passes**: the single calls built for the page (`UT3_BUILD=build-wasm tools/dev/physcall/run.sh`, run
    under node) print what the native build prints, every line of the 2,427 cases: PhysX's float functions are
    computed in double, its reciprocal estimates are exact divides, and physcall's scenes take their angles in
    double (`docs/porting/LOG.md`, "Islands, one stream, one arithmetic").
  - F2 **measured** (`NXCOMPAT_TIMING=1`: where a step's time goes, every 600 steps). A vehicle match (WAR-Torlan,
    eleven bots): the physics takes 0.29 to 0.58 ms a step (1.05 at its busiest) of the program's 3.6 to 5.9;
    of it PhysX 3.4's solver 0.16 to 0.33 (0.67), the contacts the layer is shown within it 0.001 to 0.005 ms
    (0.023), the wheels' rows 0.07 to 0.17, the joints' 0.05 to 0.08 (0.21). Sixteen ragdolls falling at once
    (`speed-ragdolls.txt`, three times): 1.0 to 1.1 ms a step of the program's 4.2 to 6.0, the solver 0.6 to 0.7,
    the ragdolls' joint rows 0.2, the contacts shown 0.02. What the layer adds to PhysX 3.4 is the wheels' and
    joints' rows that stand for 2.7's own; the contacts shown to it cost next to nothing.
  - The whole certificate on the committed tree, both builds made from it: **CERTIFIED** (calls, courses, ragdoll
    and world pass) with the 46 recorded exceptions of `tools/dev/physics-recorded.txt`; its output is in
    `physx-layer.md`, "The certificate". `physx-layer.md` now describes the layer as finished (what it adds to
    PhysX 3.4, how it is checked, what is recorded, the changes inside the library), and the physics rows of
    `BLOCKERS.md` and `WORKLIST.md` are gone.
- Stage 8 **done**: every behaviour the layer and the engine-ut3 changes in Thirdparty/PhysX34 add was read again;
  each condition was switched off on its own and judged by the certificate. The certificate is CERTIFIED with 39
  recorded exceptions.
  - Kept, as laws of PhysX 2.7 over every shape, ground and case: friction along two directions fixed by the
    normal; patch friction solved at the end of the position passes; the sleep test's strict comparison and its
    damping; interactions counted per pair of actors, joints by 2.7's rule; the hull grower's start box, bevels
    and 35 planes; the order contacts come out of the ground (x, z, then y); a wheel's reach as a volume; a hover
    tire's axle tied to the ground only where the tire grips along.
  - Kept, as conditions on a kind of shape or ground, each the generator 2.7 has for it and each needed (switched
    off, single calls fail): a capsule's contacts on a plane and on a box in 2.7's order (on a plane 27 cases
    fail without it; the game makes no planes, the single calls stand on them); a plane near a shape from 0.125
    (31 cases); on a height field, a shape lying with a face on it (three corners or more) touches at its corners
    (with one corner or two, stacks and rubbing on terrain fail); each contact of a height field its own patch;
    a box-box offset of exactly 0 taken as negative; points without volume along an axis made a box. The plain
    cooking's retry with moved and quantized points is the 3.4 cooker's own need, not a 2.7 behaviour.
  - Replaced: the hull's rubbing was seen by the clamped tires and by the tire of each body's first wheel (a
    fit); now by the clamped tires alone. The single calls are as they were; of the courses the Manta onto the
    platforms comes from 1,971 to 243 units (both now ride onto it), the Stealthbender from 46.6 to 21.9, the
    Raptor 31 to 19, the Cicada's flight 773 to 723; the Scorpion and Hellbender grow by under a unit, the
    Nightshade onto the platforms 409 to 513, the hoverboard 213 to 224, a ragdoll's limb 63 to 66: bounds set to
    those.
  - Removed: the plain cooking widened points thinner than two skins to two skins; 2.7 cooks them as thick as
    they are (physcall `flat`, slabs of 0.002 to 0.08), and so does 3.4's cooker without it.
  - Added on the way (E8 above): brush volumes keep the package's hulls; a body that fell asleep in a frame takes
    none of the frame's forces.
- Closing the gaps, joints, ragdolls and cloth (`docs/porting/LOG.md`, "A joint's rows, their order, and the order
  of the joints"): a joint's rows as 2.7.3 makes them (a locked point along its error and its plane space, each
  body about its own anchor, the angular rows first, solved as they are), the joints of an island in 2.7.3's order
  by when their bodies and they were made, each island solved as if alone (the partitions not balanced over a batch,
  its bodies in the order they were made, a four-wide block from one island), a joint's soft limits PhysX's rows
  solved with the step's contacts as 2.7.3's soft rows (`Px1DConstraintFlag::eRELAXED`), their pass after the step
  PhysX 3.4's velocity pass with the contacts' after it (LOG.md, "A soft row's pass after the step, with the
  contacts'"). The `lock` cases taken back from beyond a limit and turned about several axes now equal too, and
  `upright.wide.inertia` (B12 struck); `tow.wall.inside` stays apart (28 times what is allowed: its board sleeps
  later than 2.7.3's, at none of the 240 steps for 215). B3's jointed stacks
  come to 2 and 21 times what is allowed (77 and 65): what is left is the foot's corner contacts (B1). D1, D2 and E3
  stay recorded: the ragdoll parts from the reference in its first frame at the feet on the height field and at
  its cloth chain against the limbs (contacts); the hung props of DM-CarbonFire keep to the reference 4 to 7 times
  longer and still part after 57 s. E6: 2.7.3's cloth is made in the layer (`docs/porting/LOG.md`, "Cloth: the cooker's order read from its code"): the
  cooker's edge order and the law; the calls part keeps 3 recorded cases (76 of the bound 105), and the blue flag is
  32.5 units from the reference's, past the course bound.
  - 2.7.3's cloth, read on single triangles, squares and strips (`probes/cloth.cpp`, to 1e-7): every particle gets
    gravity and the external acceleration, moves by its velocity, then the edges, and with NX_CLF_BENDING the
    vertices opposite each shared edge, are made their rest length one after another, sorted by their vertices,
    each pair moved by its inverse masses (a third of its triangles' area times the density; a held particle
    none), by the stiffness `1 - (1 - k)^(1 / iterations)`; after each iteration the held particles go back to
    where they are held; the velocity is the step's move; with NX_CLF_DAMPING each edge in the cooked order then
    brings its two free ends' velocities together by half the coefficient of their difference (LOG.md, "Cloth:
    damping along the edges"). The
    edges are made in the order the cooked mesh lists them (`probes/clothcook.cpp` dumps it): with that order the
    law reproduces grids of 2 by 2 to 3 by 3, both ways cut, to 2e-7 over 12 steps, on 2.7.3 for Linux and on the
    retail game's DLLs alike, which cook the same stream. The cooker's order does not follow the input's triangle
    order; it follows the vertices' order (the same grid with its vertices given shuffled lists the same edges in
    another order) and the cut, and is not yet derived (`NxCookClothMesh`, 0x6a42a in libNxCooking.so). No cooked
    cloth comes with the game: it cooks a flag's cloth from the mesh when it loads (`UnSkeletalTools.cpp`). Against
    a plane, a box or a sphere a particle is kept half the thickness and 0.0001 off the shape (the layer keeps it
    the whole thickness off), and the speed along the shape of a particle that touched it is multiplied by one less
    the friction in each step (the layer's slows by the friction times what holds it). More laws read on the
    library and not in the layer, because the sheet's and the flags' edges are not yet solved in 2.7.3's order and
    each of them moves a flag further (LOG.md, "Cloth: the mesh data, the box faces and the first collision pass
    taken out again").
- The wheels again, to close what stage 3 and 4 recorded (B6 to B11) and what the wheel rule left: laws read
  from the 2.7.3 library by probes that vary one thing (`probes/wheel-switch`, `wheel-slope`, `wheel-land`,
  `wheel-ball`, `wheel-edge`), each in the layer now (`docs/porting/LOG.md`, "A wheel's rows against PhysX 2.7.3
  again"): the pair keeps its contact in each actor's frame; a tire's load is the force times the normal's cosine to
  the wheel's axis; a tire's last pass comes after the positions move, without the share of the offset; its patch
  has its place from the wheel's first step on the ground, a point of what it stands on, and the offset is where the
  ray meets less that point, in the ground's plane; the step after the ray last met something, the rows are made
  once more from that contact as it was; a hull's rubbing has a pass after the tires' once the positions have
  moved; the passes after the positions move push along the rows as they stood before the step. physcall against
  the Windows library: 759 of 2,388 cases differed, 532 now (`wheelrow` 120 to 8, `tire` 65 to 13, `hover` 59 to
  10, `heavy` 18 to 13, `steep` 6 to 4, `ride` 6 to 3); 229 cases became equal, 2 that were equal differ by a
  little (`bump.under.fast`, `skid.clamped.rough.few.rest`), and the belly on driven soft tires
  (`skid.belly.soft.rough`) is past B8's bound (457 and 468 times what is allowed for 427).
  The courses against references made again with the reference build (WorkUT3's records of the fliers, the
  Darkwalker and the short Manta course were stale: the new ones lie 80 to 1,640 units from them, the others are
  equal to them), on `b9a65ccf` and on these laws: the Manta's short course and the hoverboard pass on both (their
  records, B11 and E1, are struck); the Leviathan's short course passes on the laws (64.0 to 4.7). The Hellbender
  and the Stealthbender part from the reference by 9.7 units in the 103rd frame on both binaries alike, and what
  follows from that parts otherwise on every commit of the laws, nearer and further by turns (the Stealthbender's
  short course 21.9 on `b9a65ccf`, 22.9, 22.9, 43.6, 22.9, 43.6 on the commits; the Manta onto a platform 323, 243,
  235, 240, 531, 310): past their records now are the Hellbender's (95.8 for 46.6) and the Stealthbender's short
  courses (43.6 for 21.9), the Stealthbender on the plain (71.0 for 64.3) and the Nightshade onto the platforms
  (521 for 512.5). The Fury on the plain fails on both (82.3), unrecorded: it parts at the 88th frame by 1.05 on both.
  The ragdoll and the world parts move between binaries though no wheel is in them (not counted here).

- The wheels' rows in PhysX 3.4's solver (`docs/porting/LOG.md`, "A wheel's rows in PhysX 3.4's solver, with the
  contacts"): on 2.7.3 a wheel's rows and the contacts are rows of one solver, the wheels' first
  (`probes/wheel-contact`, equal to six digits now); its stops take 0.7 of the gap in every step, come before the
  springs, and are solved newest first, which is how six stops share a heavy body's weight (`probes/wheel-share`:
  the share follows the steps the wheels met their stops in, on 2.7.3 as here). physcall against the Windows library:
  532 differing cases to 467; the records of `ledge.*` and `sleep.wheels.bottomed` are struck (equal), `heavy.*`
  went from 15,500 to 3 times what is allowed, `skid.*` from 350 to 41, `perch.*` from 29 to 5, `hover.*` from 100
  to 5; 17 lines part more (a standing car's tire reports on twisted ground, the rubbing skid's rest share).

- A wheel whose collision is switched off makes its rows once more from what it stood on, in that step
  (`probes/wheel-disable`): the Manta and the Nightshade over a factory, whose hover wheels the game switches off as
  they wake, first part from the reference at frames 73 and 205 where they parted at 58 and 60 (the older scripts:
  the Manta 49.8 to 55.6 units at worst, the Nightshade 400 to 376).

- The closing round (the owner: "close all of the physics gaps"; closed means equal, no exception added or
  raised), contacts part, on `b9a65ccf`: physcall 759 of 2,388 cases differ.
  - Friction rows as 2.7.3's (`LOG.md`, "Friction rows as PhysX 2.7's"): a row takes all of the slip, the row
    along the normal's cross with the first direction first, the second anchor only as far from the first as the
    patch is across; a height field's points keep PhysX 3.4's rows. 732 differ; `rubpoint` equal and struck, the
    rest of B1, B2, B13 and the depen boxes nearer.
  - Contacts made anew every step, as 2.7.3's (PhysX 3.4's contact cache off): 731 differ; the stacks nearer.
  - D1's terrain part: a shape sunk into a height field is held while any of it reaches the surface (PhysX 3.4's
    older field contacts where the unified find none); the ragdoll's feet stand on the terrain from the first step
    as on 2.7.3. 730 differ. A capsule's points on a field in a plane's order. A field touches only where it
    overlaps: `reach.terrain.box.out2` (B4's 9,524) equal, `reach.*` bound 98; 729 differ. A box made after a
    capsule in the box's order: the ragdoll's single calls 3,524 to 3,128 times the allowance in sum. The whole
    certificate on these laws: calls 475 recorded (505), three courses and `stranded.K4` past their bounds, the
    ragdoll's limbs within D1 (LOG.md, "The contacts part's certificate").
  - The friction rows out again (each part moves cases away: LOG.md, "The friction rows taken out again").
  - The contact cache on again (LOG.md, "Contacts made anew every step taken out again"): no single call further
    from 2.7.3 than on main.
  - The box's order against a capsule out again: physcall's ragdoll 3,273 with it, 3,023 without (main 3,141).
  - A field holds a shape under it that touched it at the start of the step: `reach.terrain.box.out0` 98 to 5,
    `stack.terrain.pressed` 103 to 5; B4's `reach.*` bound 5.
  - A box or hull whose field contacts fill PhysX 3.4's buffer takes the older ones (its corners): a flat strike as
    on 2.7.3 (`probes/hull-slope`); physcall unchanged; the courses to be judged after the determinism merge.
  - After the determinism merge (baseline `b9a65ccf` with it: 759 differ; the laws 757, the page's build the same):
    the certificate's calls 216 cases five times off on both, 505 and 503 recorded; past bounds on the laws and not
    on the baseline `drive-raptor` 46.2 (19.0; parts from the baseline at frame 324), `torlan-stealthbender` 84.0
    (64.2; its first landing 2.95 units off where the baseline is 9.12), the Cicada's factory script 729.2 (723.1);
    the ragdoll's hips 34.7 (22.8), any body 51.6 (71.4).
  - 2.7.3's points on a height field (LOG.md, "A box and a hull on a height field"): a box's corners under the
    surface and the field's peaks inside it, a hull's corners in its cooker's order and its crossings of ridges.
    PhysX 3.4's older contacts without their edge test give a box's: equal without friction, the slope's strike
    equal; not made, `depen.box.0.2.field` (127 to 258) and the ragdoll's calls going further by a field point's
    friction while pushed out, not found.
  - A hull on a height field touches at 2.7.3's points, in 2.7.3's cooker's order (LOG.md, "A hull on a height
    field"): `rubtip.terrain.hull.level.deep` and `.tipped` equal, `.tipped.rough` 101 to 57; the hull's strike on
    a slope equal through its landing. 755 differ. The courses as before; `stranded.K2` 7.7 to 0.7 units,
    `deaths.G0` 114.6 to 117.5 (a gib apart from its first frame on).
  - An island's joints and pairs solved in one list, body by body, as 2.7.3 lists them (LOG.md, "An island's
    joints and pairs in one list"): the floating ragdoll's first step equal pass by pass (3e-5; 5.7 rad/s apart
    before); physcall 192 to 185 differ, nothing outside the ragdolls further (`pair.car.heavy`, `pair.heavy.car`,
    `bump.board.equal`, `bump.vehicle` equal; `pair.hover.car` 47 to 2, `pair.car.car` 16 to 1 times what is
    allowed); the ragdoll lines' first partings summed 1,865 to 4,335 steps.
  - A box's corners on a plane in its generator's order whichever face lies on it (LOG.md, "A box's corners on a
    plane"): `stack.jointed.ten` and `.fifty` equal (off the floor list), `wheelon.dominated`, `.light` and
    `.equal` equal; physcall 185 to 180 differ, nothing further.
  - A point on a height field pushed along its 2.7.3 frame's first axis, and a pose's turn taken from its matrix as
    2.7.3's setGlobalPose takes it (LOG.md, "A point on a height field pushes along its frame's first axis"): the
    turned field's normal tilted 3.45e-4 as on 2.7.3; the rag probe's first step nearer (pushed 0.0122 to under
    1e-3); physcall 180 to 180 differ; further six ragdoll lines and `depen.capsule.across.0.1.field` (the
    capsule-field generator, unread).
  - A box's or a hull's points on a hull only at or under its surface (LOG.md, "A box or a hull on a hull"):
    `kick.disc.e3` equal, so every `kick.*` case is and B2's recorded line is struck; physcall 180 to 179 differ,
    nothing further.
  - An anisotropic material's contact as 2.7.3's point record, rubbed across and along the material's direction,
    each row within its own bounds; a height field with a hole sample met as an ordinary shape, an anisotropic point
    on it with the field shape's own material (LOG.md, "An anisotropic material's contacts", "A height field with
    a hole"; UT3's vehicle hulls are anisotropic, its terrain shapes have material 0): physcall's new `aniso` group
    equal (179 of 2,450 differ); the courses' landings as on 2.7.3: the Stealthbender 21.3 to 2.5 and on Torlan
    21.1 to 3.7, the Hellbender on Torlan 14.4 to 2.3, the Scorpion on Torlan 33.7 to 27.1, the Nemesis 4.7 to 0.0,
    the Leviathan 12.4 to 7.7; the older scripts' Cicada 965.1 to 108.7, Manta 343.7 to 26.9 (C8's recorded line
    struck) and Nightshade 495.7 to 70.8; the ragdoll's hips 24.2 to 18.0 and any body 91.8 to 54.2;
    `deaths.G0`-`G3` 204/208/193/839 to 125/123/89/747, `debris.T` 187.6 to 92.0. Further, within what is
    allowed: the SPMA 0.1 to 26.3 (the reference from itself 26.4; its landing as near as before, apart from its
    pull-away on), the Scorpion 21.5 to 21.8, the Hellbender 11.6 to 11.7, `deaths.hips` 21.0 to 21.9.

- A wheel's ray meets a box, a hull, a sphere or a capsule only when the wheel's top is outside it, not on its face
  (`probes/wheel-inside`): `steep.slope84.come.low`, a body sliding into a leaning slab, is equal (56 and 100 times
  what is allowed before); physcall 467 differing cases to 465, nothing else moves.

- A soft row's damper is no less than 1e-5 (`docs/porting/LOG.md`, "A soft row's least damper", read in the 2.7.3
  library): a tire without a load is a row across of give 1 / (1e-5 h), and every tire's and spring's row has that
  floor. physcall 445 differing cases to 437; the eight `wheelrow.*.ball.m013.roll.aside` lines are equal.
- A wheel takes the contact of every shape its ray meets, kind by kind and pair by pair as they began, and one on
  another shape than the last puts the patch's place where it meets (`docs/porting/LOG.md`, "A wheel's contacts,
  shape by shape", read in the 2.7.3 library). physcall 437 differing cases to 435: `rock.twisted.askew` and
  `rock.aslant.more` equal, the twisted car follows 2.7.3 for fifteen steps (it parted in the third).
- The clamped tire's values stay inside the friction circle as the other tire's do (`docs/porting/LOG.md`, "The
  friction circle in the clamped model too", read in the 2.7.3 library). physcall 435 differing cases to 432; B9's
  recorded lines 25 to 20.
- The courses on these three laws: the Scorpion's short course passes (41.1 to 22.1), on the plain the Scorpion 79.9
  to 27.2; the Hellbender's short course 18.4 to 89.5, the Paladin's on the plain 7.0 to 162.5 (both from the sign of
  the standing vehicle's speed where the script gives gas, B9), the Leviathan's short course 15.5 to 32.8 (a braked
  creep, not yet traced); the Stealthbender on the plain still parts at frame 103, the hull's strike (77.3 to 82.8).
- A body steps as PhysX 2.7 steps it: h v rounded once, the closed form's turn in extended precision, and the
  quaternion not normalised (`docs/porting/LOG.md`, "A body's step: PhysX 2.7 does not normalise a turn", read in the
  2.7.3 library; `DyBodyCoreIntegrator`). It was the twisted car's step-2 residual, which the tires' rows had been
  blamed for: the car follows 2.7.3 within 1e-6 for ten steps. physcall 432 differing cases to 434 (`rock.twisted.tire`
  141 to 51, `rock.braked.tire` 9 to 1; ragdoll lines both ways, a few lines by one in their last digits). Courses:
  the Leviathan's short course 32.8 to 3.1 and the Paladin on the plain 162.5 to 28.3 pass, the Leviathan on the plain
  29.6 to 1.1; the Scorpion on the plain 27.2 to 82.3 (within 2 %), `stranded.K4` 85.9 to 86.1 (E2's 86.0); the
  Hellbender's short course stays 89.5 (its hull's strike at its landing, frame 103). C1's Scorpion line covers nothing:
  struck.
- A body's wheels are gone over kind of shape by kind of shape their rays meet, then in the order they were made
  (`docs/porting/LOG.md`, "The order PhysX 2.7 goes over a body's wheels in", read in the 2.7.3 library). physcall
  434 differing cases to 428: the six `perch.high*` lines and `stand.left.slab.loads` equal; `perch.mid.front.load`
  0 to 2 (a plane's pair below a ray's end, not read yet).
- A wheel's pair begins in the step whose bounds pass found it, before the step's wheels, a plane's from 0.125 above
  the ray's end (`docs/porting/LOG.md`, "A wheel's pairs begin before its pass", measured on the 2.7.3 library to a
  thousandth). physcall 428 differing cases to 427: `perch.mid.front.load` 2 to 0. The Manta's older course 86.9 to
  103.5 (within C8), moved from frame 177, 11 units from the reference already.
- The step and cooking keep tiny numbers (no flush-to-zero, no denormals-are-zero; LOG.md, "Tiny numbers"): every
  physcall case prints the same natively and on the page again.
- A body's free velocity is stepped as PhysX 2.7 steps it (`docs/porting/LOG.md`, "A body's free velocity", read in
  the 2.7.3 library): h g, then 1 - h d, then the largest speed, each stage from extended precision stored as a float;
  `probes/free-velocity` equal to the bit (80 of 360 lines before). physcall 427 differing cases to 423
  (`rock.aslant.more.tire` 34 to 0); the 18 cases further each traced there (the joints' rows, the precision floor).
- A body keeps the pushes it is given asleep, and the forces given before it was put to sleep, for its first step
  awake (`docs/porting/LOG.md`, "Pushes kept while a body sleeps", measured on the 2.7.3 library): the Darkwalker's
  older course falls and lands as the reference does (it parted at frame 84, the wake); physcall prints the same.
- A body's forces and torques are accelerations summed call by call, the torque's with the world inverse inertia of
  the moment it is given, and the step adds the linear sum to gravity before its free velocity (`docs/porting/LOG.md`,
  "Forces and torques", read in the 2.7.3 library): `probes/force-accelerations` gives the velocities of a box pushed
  every step to the bit (12 of 320 lines before), but for a local force and for a body whose mass frame is made off at
  its creation. physcall prints the same in every case.
- A wheel's frame in the world (its ray, up, axle and forward) is made as PhysX 2.7 makes a shape's: the actor's
  quaternion times the local one, the axes from it with the library's roundings (`docs/porting/LOG.md`, "A shape's
  frame in the world", read in the 2.7.3 library and fitted to the bit on its records). physcall: `rock.aslant.tire`
  79 to 2, `tire.big.roll.wheel`, `tire.brake.to.stop.wheel`, `tire.drop.forward.wheel`, `tire.side.strong.wheel`,
  `rock.aslant` equal; the cars on sloped planes part more until the next law, the rest traced there.
- A wheel on a plane takes the plane's normal as it was given (`docs/porting/LOG.md`, "A plane's normal as it was
  given"): physcall 423 differing cases to 420 (`hover.rest.slide.turn.wheel2`, `rock.aslant.more.tire`,
  `rock.aslant.more` equal); `probes/walker-slope` has no sideways speed or turn, as the library.
- A wheel's load is rounded as the 2.7.3 library rounds it (the spring's impulse times 1 / h, then the stop's added;
  `docs/porting/LOG.md`, "A wheel's load rounded"): physcall 420 differing cases to 422 (`rock.twisted.tire` 53 to 41;
  three rock tire lines and two floor cases further, at the precision floor).
- A step's wheel pairs go by the shape met, in the order shapes were made, before the wheel (`docs/porting/LOG.md`,
  "A step's wheel pairs, the shape they meet first", read in the 2.7.3 library's rows): physcall 422 differing cases to
  417, the five `stand.*slab*` lines equal; the Leviathan's short course 32.2 to 3.2 (passes); the Leviathan made into
  a Viper 25.2 to 32.3, past its record of 26.2, after its first parting at frame 29 left in place.
- The tire's patch is kept in its body's mass frame and its offset measured in extended precision, as the 2.7.3 library
  does (`docs/porting/LOG.md`, "The tire's patch: its place in the body's mass frame, its offset in extended
  precision"): physcall 417 differing cases to 418, two nearer, two further until the next law.
- A wheel's soft rows (suspension, tire) take their mass as the 2.7.3 library makes it, 1/K then times 1 / (1 + give /
  K) (`docs/porting/LOG.md`, "A wheel's soft rows: their mass as 2.7.3 makes it"): physcall 418 differing cases to 416
  (`pair.car.car.aside` 53 to 4, `rock.aslant.more.tire` 34 to 0); ten lines further by one, at the floor or after
  first partings left in place.
- A wheel's stop acts on what it stands on where its spring does, turned with that body when the contact is made once
  more (`docs/porting/LOG.md`, "A wheel's stop acts where its spring does", read in the 2.7.3 library's rows): physcall
  416 differing cases as before, `ride.over` 795 to 782, `pair.car.car.aside` 4 to 18 after its first parting.
- A wheel's ray meets a plane where the plane as it was given is (`docs/porting/LOG.md`, "Where a wheel's ray meets a
  plane"): physcall 416 differing cases to 413 (`rock.twisted.tire` 42 to 13, `rock.twisted` and `heavy.parked.*`
  equal); five floor cases further, first differences where they were.
- A wheel's sideways report takes its sign from the slip angle (`docs/porting/LOG.md`, "The sign of a wheel's sideways
  report"): `rock.braked.soft.tire` 194 to 3; nothing further.
- A wheel's stop pushes along the ground's normal, the spring along the wheel's axis where its flag asks for it
  (`docs/porting/LOG.md`, "A wheel's stop pushes along the ground's normal", read in the 2.7.3 library's rows): the
  walker probe's step 3 from 2.08e-5 to 1.32533e-4 against 1.32552e-4; physcall as before.
- A tire row's spring is made as the 2.7.3 library makes it, (0.016 / h)^4 x stiffness x V x (cos x load x h), V the
  extremum only where the offset along the row is not nothing (`docs/porting/LOG.md`, "A tire row's spring as 2.7.3
  makes it"): physcall 413 differing cases to 409; the walker probe equal within 1e-6 to step 9.
- Measured, not changed (`docs/porting/LOG.md`, "PhysX 2.7.3's arithmetic: float, double and extended"): the 2.7.3
  library computes in the x87's precision and stores floats; at double precision it prints what it prints at extended,
  at float precision 150 physcall cases leave the reference (all 88 ragdoll lines, `heavy.small.*`,
  `tire.drop.braked`/`.tracks.wheel`, rock tires, bumps, `hover.rest.turn.wheel2` ...), 136 of the layer's 427 among
  them. The upright cars on slopes (`rock.upright.askew`, `.at`, `.past`, `.twisted`) part with the joint's soft swing
  row, which the layer solves outside the solver; without the joint they are equal.
- A clamped tire holds its patch as the other tire does (`docs/porting/LOG.md`, "The clamped tire holds its patch",
  read in the 2.7.3 library): its rows ask 0.7 of the patch's offset back in a step, within the bound. The clamped
  probe is equal within 1.2e-4 where it was 0.008 apart; physcall 460 differing cases to 445 (B9's lines 35 to 25,
  B7's 13 to 7); the car standing on twisted ground and the bump and rough-skid cases part more after their first
  steps.
- A body's wheel rows are solved newest first, as PhysX 2.7 makes them (`docs/porting/LOG.md`, "A body's wheel rows,
  newest first", read in the 2.7.3 library): a wheel that stands anew makes every spring and stop of its body again,
  after its own tire rows. physcall 465 differing cases to 460; `steep` is equal (B10 struck), the tracks dropped onto
  a slope too; `probes/wheel-order` without the clamped model equal through its 60 steps.
- The courses on these two laws (references as above): the Hellbender's and the Stealthbender's short courses pass
  (44.3 to 18.4 units, 23.3 to 13.1; their C1 lines struck), on the plain the Paladin 28.6 to 7.0, the SPMA 46.0 to
  5.1; the Scorpion on the plain 29.9 to 79.9 (within 2 % of its way), the Stealthbender there 72.0 to 77.3 (past its
  record of 64.3 before and after), the Leviathan's short course 10.3 to 15.5, the Paladin's 1.5 to 1.8.
- Cloth again (`docs/porting/LOG.md`, "Cloth: physcall's sheet made of the same points on every build" to "Cloth:
  the mesh data written when 2.7.3 writes it, again"): physcall's sheet is made of the same points on every build
  and its references made again (`cloth.hung.damped` equal); a box meets a cloth particle at one face a step, found
  from the particle's move and held as that face's plane in every pass (read in the core library); every hold and
  every free wakes a cloth; the mesh data is written when 2.7.3 writes it. physcall `cloth.dropped` 90 to 27 times
  what is allowed, `.bending` 92 to 39 (E6's bound 105). The CTF flags' first frame is 0.03 units from the
  reference's (1.2 before) and they first part in frame 2 (a particle of the flag's edge that 2.7.3 puts back onto
  the pole's face in a substep where the layer's move does not enter it): blue 32.5 to 32.2 units, still past the
  bound of 25, red 20.1 to 19.6. Held back, measured: the cloth's friction after a push-out (`cloth.dropped` 27 to 29,
  `.bending` 39 to 41).
- A force, an acceleration or a torque given to a body put to sleep in the same frame, or given to a sleeping body
  without waking it, waits for the body's next frame awake (`docs/porting/LOG.md`, "A force given to a body put to
  sleep waits for its next frame awake"): the Darkwalker's course is equal through its wake (it parted at 3.08 s)
  and first parts at 8.25 s, where the walker lands on a platform (vz -54.373 against -54.541 units a second); its
  furthest stays 248.8 (C8's bound 151.8). physcall's `keep.*` cases equal; nothing else in physcall moves.

- The contacts' head `3407d239` and the wheels' `6f3b2d0f` merged; the cloth's step as 2.7.3's (`docs/porting/LOG.md`,
  "Cloth: the step's contacts, a held particle and the boxes near a particle"): contacts found before the first
  edges and nothing put out there, a held particle stepping free until the first edges, the shapes gathered within
  0.05 once a step and a box near a particle giving it a plane. physcall `cloth.dropped` 27 to 11 times what is
  allowed, `.bending` 39 to 19; the probe's CTF flag over 8 frames 7.4e-5 from 2.7.3 (1.7e-3); the game's blue flag
  32.2 to 22.5 units (within 25), the red 19.6 to 28.1 (a particle across the 0.01 a near box reaches, from the
  cloth's last digits through the wind). Where the Stealthbender, the Darkwalker, the ragdoll and `report.wall` part
  on the merged tree: LOG.md, "The merged tree: where the Stealthbender, the Darkwalker, the ragdoll and the wall's
  box part".
- A joint locked in every axis between two actors is held at the second body's centre of mass (`docs/porting/LOG.md`,
  "A joint locked in every axis holds the second body's centre of mass", read in the 2.7.3 library): physcall
  `lock.fixed.mixed.pair` equal (0.0328 to 0.0065 at worst), 205 to 204 differing cases, nothing else moves.
- The precision floor (the owner: "Accept the floor for good"): `tools/dev/physics-floor.txt` lists the cases that
  differ only through 2.7.3's x87 precision, each with its evidence (the library moves it with a part in float; its
  first parting has equal inputs and a rounding-size difference; no rule differs there), and the certificate prints
  them in a section of their own with their numbers, counted as they are. First lines: `report.wall`'s three cases (a
  square face's equal sides decide the friction anchors by the last bit) and the red flag (the cloth cooker's
  precision, through the wind). Measured and still open (LOG.md, "The jointed stack on terrain and the wall's box"):
  `stack.terrain.jointed` parts in step 5 at the box's corners sunk in the field (0.6 to 2.6 % in their first
  impulses), the contacts' part.
- A cloth's friction as 2.7.3's (`docs/porting/LOG.md`, "Cloth: the friction of a particle that met a shape", read
  in the core library): once a step, after the damping, a free particle with a box's plane for the step or pushed out
  of another shape loses its speed into it and keeps 1 - friction of its speed along it. physcall `cloth.dropped` 11
  to equal, `.dropped.bending` 19 to equal: E6 struck (the cloth group equal); the game's flags record the same.
- The parts' final heads merged (wheels `3518d438`, contacts `f1625f72`): one implementation of the pushes kept
  while a body sleeps (the wheels', on the accelerations' sums; `force-keep`, `wake-pushes` and the walker's probe
  equal), a slerp drive's pending turn from the same sums, the contacts' report normals and plane frame beside the
  field frame. physcall 179 to 142 of 2,450 differing cases; the certificate's calls 104/0/80/75 to 98/0/72/44.
  Courses: torlan-paladin 162.5 to 5.2 (pass), the older Cicada 108.7 to 92.2 (pass), the hoverboard 128.2 to 24.4;
  further, each from an unchanged first parting: drive-hellbender 11.7 to 90.6 and leviathan-viper 19.6 to 41.2 (as
  on the wheels' head). Recorded lines struck, covering nothing: B4 `reach.*`, B6 `stand.*` and `perch.*`, C1, C3,
  C9, E5 and D2's `deaths.body`. The floor list: twelve cases now equal leave it; the contacts' anchor ties
  (`depen.box.0.1.iter4`, `.0.4.iter1`), the patch's keep test (`rublaw.box.short`), a capsule's normal on a field,
  the stack's first report and the floating ragdoll's six differing lines (its first step traced record by record)
  join it.
- A sleeping body that an awake one touches is in the whole step it wakes in, its wheels and the pushes it kept
  included (`docs/porting/LOG.md`, "A body touched awake is in the whole step", measured on the 2.7.3 library,
  `probes/wake-touch`): the Leviathan the engine makes asleep onto an awake Viper loads its wheels in its first step
  as on the reference. `leviathan-viper` 41.2 to 2.5 (pass); C7 struck. physcall prints the same; `debris.W` 2.5 to
  0.9, `debris.T` 94.2 to 101.3 (within E4, from a first parting now nearer).
- The contact modification callback only for the pairs that ask for it, as 2.7.3 calls it (`docs/porting/LOG.md`,
  "Contact modification only for the pairs that ask for it", `probes/modify-flags`): the layer had called the game's
  terrain callback for every pair (10,026 calls on `drive-hellbender`), which kept and changed nothing there.
  physcall, the courses, the ragdoll and the world as they were.
- Hulls from the packages as the retail game reads them (`docs/porting/LOG.md`, "The hulls from the packages, as the
  retail game reads them"): NxQuickLoad's calls in the layer and PhysX 2.7.3's cooked hull read as it is.
  vCTF-Sandstorm's 1,721 hulls equal to retail's to the bit (0 before; 148 as sets). physcall the same to the byte.
  Courses: the three open ones unchanged (their first partings are not the hulls); the older Cicada 92.2 to 112.7 and
  the older Manta 27.1 to 50.6 now fail, deaths.G0 43.0 to 125.9 fails (each traced in LOG.md: a strike through PhysX
  3.4's hull contacts on a hull the layer cooked, or a parting before the hulls matter); `stranded.K3` and `.K4` equal
  (E2 struck), carbonfire.K1 785.2 to 632.3.
- Triangle meshes from the packages as the retail game reads them (`docs/porting/LOG.md`, "The triangle meshes from
  the packages, as the retail game reads them"): a level's BSP and its static meshes met per triangle read as PhysX
  2.7.3 cooked them, their convex edges included. vCTF-Sandstorm's BSP: 2,671 to 2,687 vertices (the stream's), 4,913
  to 4,925 of its triangles 2.7.3's, convex edges 4,733 of 4,913 to all 4,925. The certificate: only `stranded.K4`
  moves (24.9 to 24.8). vCTF-Sandstorm loads in 0.70 s (1.02 s before the hulls' and the meshes' reading).
- A joint's drives as rows of the solver (`docs/porting/LOG.md`, "Death animations: a joint's drives solved with its
  other rows"): the slerp drive ran before the solver and gave way in a chain, so a death animation's ragdoll turned
  about its hips. physcall `driverow` and `ragdoll.held.*` are the check; against the 2.7.3 SDK for Linux nothing else
  moves. The hoverboard 24.4 to 9.2; the walkers, the Manta, feign death and ordinary deaths to the last digit as before.

## A. The instruments (wrong here, everything after is in doubt)

| | Item | What is known |
|---|---|---|
| A1 | The game-side reference is PhysX 2.7.2; retail is 2.7.3 | The Windows reference build links 2.7.2 (no 2.7.3 SDK for Windows in any drop). The same probe on 2.7.2 (Windows, under wine) and 2.7.3 (Linux) differs in `strike.ground.rough/bouncy/slow` and `flat.thin.middle/corners` only, which are among the cases the layer fails. The layer must follow 2.7.3; the courses and the ragdoll are judged against 2.7.2. |
| A2 | Cases that tumble are judged to their last step | A body that rolls over after a hard landing agrees for thirty steps and is elsewhere after sixty (`hover.land.*`, `steep.*.come.*`, slanted ledges): one differing case each, though nothing may be wrong. No rule yet for where such a case stops being a comparison. |
| A3 | What a wheel reports is counted with what a body does | 184 of the 382 differing cases are report lines (slip, impulse, load of a wheel) of cases whose motion agrees or nearly. The engine reads those reports (slip for effects and sounds, load for nothing else), so they count, but apart. |
| A4 | A wheel pair's shares depend on the last digit | The 32-bit build's arithmetic changed which wheel of a pair carries more when an unrelated line of code moved (`skid.clamped.four.wheels`: 207 to 192 against the library's 212). Anything that reads one wheel of a pair is not repeatable across builds. |
| A5 | The courses are short and in one place | vCTF-Sandstorm has no clear circle wider than 950 units. Top speed, long turns, slopes, jumps and landings from a flight are in no course; the Leviathan's is 266 units long. |
| A6 | The ragdoll's reference is one run | One sample of a motion that is sensitive to its first frames; no measure of how far two runs of the *reference* differ when started a frame apart. The layer's own run moved from 45 to 60 units at the hips when friction and the contact offset changed. |

## B. Single calls (physcall, the 2.7.3 library against the layer: 382 of 1,072 cases differ)

Counted as cases of motion / cases of wheel reports, and of those how many are off by five times the tolerance
or more.

| | Group | Differ | What it is |
|---|---|---|---|
| B1 | `rub` | 11 / 1 (11 / 1) | Friction's size is right. The library's sliding box pitches as it slides (0.2 a second) and the layer's does not; sliding askew and pushed from rest follow. |
| B2 | `strike` | 7 / 0 (6) | A box sliding on the ground into a wall (`ground.*`, 41 to 78 times the tolerance) and free strikes at shallow angles. See A1 for three of them. |
| B3 | `stack` | 8 / 0 (8) | Ten and fifty boxes, set down, dropped, jointed, on terrain: the layer's stacks sink and settle otherwise. |
| B4 | `reach`, `inside` | 7 / 0 (4) | A box exactly touching terrain (the library waits for an overlap); a body made inside a room of walls leaves the other way (`inside.room`: +36 against -36). |
| B5 | `sleep`, `timing` | 26 / 0 (16) | When a parked car on wheels falls asleep (step 25 on the library, never in the case's span on the layer), a force on a body put to sleep in the same frame, a frame that is no whole number of sub-steps, a hull pushed out of a mesh it was made in. |
| B6 | `wheel`, `heavy`, `stand`, `perch` | 10 / 26 (2 / 14) | How wheels that stand on their stops share a load; a wheel pushed at one spring setting (`push.k4000.c300`) loses contact on one side only. |
| B7 | `tire` | 32 / 41 (15 / 31) | Landings on tires (the bodies' speeds for a step or two), drops sideways and on slopes, tracks; reports: a tire without stiffness reports a slip of 20 where the library reports 0, a spinning track's impulse 1.5 against 9.2. |
| B8 | `skid` | 17 / 55 (8 / 29) | A body on wheels and its hull: the pull away is within 0.4, the belly cases 51 and 188 times the tolerance (a body on four soft tires and its belly creeps on the layer); loads per wheel 1.5 to 4 % off. The place the hull's friction enters is a fit to ten cases. |
| B9 | `rock` | 15 / 20 (6 / 19) | A standing car: on steep and twisted ground the loads differ by a few per cent; a slope across the car, where the library's creeps 0.002 a second; the reports' signs and sizes while standing. |
| B10 | `ledge`, `steep` | 32 / 6 (23 / 4) | Soft springs meeting a ledge below their travel (`lower.soft`, `low.soft`: 30 to 170 times), the first four steps on a high one, slanted ledges and sliding into a leaning face (A2). |
| B11 | `hover` | 30 / 35 (22 / 22) | A Manta-like body landing: straight is close, sideways and heavy ones roll over (A2); at rest, a push and a turn differ by up to 22 times in the turn's rate. |
| B12 | `upright`, `flat` | 3 / 0 (1) | One joint case with a wide inertia; a hull thinner than two skins (A1 for two of them). |
| B13 | Reports of a contact | | `sumFrictionForce` is never filled (the engine copies it into its impact record); `sumNormalForce` has the other sign than the library's. Found by the way, in no case yet. |
| B14 | A box cooked large and turned | | Past about 25 across the 2.7 cooker gives a hull a little out of true; the layer's line misplaces 2 of 96. Closed: the grower's own rules (Progress). |
| B15 | Mass of a body with wheels | | The Scorpion's inertia is 4 % and 2 % off on two axes (their sum is equal); under 1 % for the others. |

## C. The game (courses driven by the player: 7 of 17 outside 25 units or 2 % of the way, 2 degrees)

| | Item | What is known |
|---|---|---|
| C1 | A car with clamped tires braked to a stand | Scorpion: within a unit through the pull away to 770 units a second, 12 units and 2 degrees apart in the second after the brake, 48 after the turn that follows. Hellbender 49, Stealthbender 42. |
| C2 | The flying vehicles with a driver in | Raptor, Cicada, Fury: their speeds differ 0.3 s after they are made, the Raptor's hover settles 20 to 40 units lower, 60 to 93 apart before a key is pressed; 93 to 285 by the end. |
| C3 | The Nemesis' heading | 12 units, 3.5 degrees. |
| C4 | A standing car's small motions | On uneven ground the reference's Scorpion keeps rocking (loads 144 to 163, 0.7 s) and the layer's comes to rest; the game's throttle code branches on the sign of the speed ahead, so the first frame of throttle is 0.037 or 0.007. Not reproduced at the level of single calls, with or without the stay-upright joint. |
| C5 | The ones that pass by little | Paladin 22 units of 459 (4.9 %), Leviathan 25 of 266 (9.3 %): inside "25 units" only because their courses are short (A5). |
| C6 | A body made inside a static thing | A vehicle made 28 units inside a blocking volume is parted gently in the reference and thrown at 6 m/s here. Turned box brushes are boxes on both sides since; not looked at again. |
| C7 | Strikes at speed, vehicle on vehicle | A wheel running up another vehicle's hull at 390 units a second cost the reference 29 units a second and the layer 88; a Goliath landing on a Viper rests on it in the reference and is thrown up here. Seen by accident, tested nowhere. |
| C8 | A hover vehicle onto a platform at speed | Nightshade, Darkwalker and Manta parted by 130 to 190 units there on the old scripts (parked tires); not in the new courses. |
| C9 | The Cicada lifting off from its hull | A kick of 6 degrees of roll the reference does not have (old script). |

## D. Ragdolls (`ragdoll.txt`: the player down from standing, up, down from a run; 35 bodies)

| | Item | What is known |
|---|---|---|
| D1 | The feet under the falling body | The reference's ankles stand on the ground (5.5 units up); the layer's sink 8 units into it for a quarter second. A body of mass 0.05 under thirty-four others. |
| D2 | Where it comes to lie | Hips up to 60 units apart, a limb up to 93 (the certificate allows 10 and 30). From standing the first quarter second agrees within 2 units. |
| D3 | After it lies | The reference's body shifts 30 units over two seconds, the layer's over one. |
| D4 | From a run | Hips at rest 43 apart after 115 units of tumbling (A6: how far two reference runs differ is not known). |
| D5 | Never compared | A death (the script uses feign death), a death in the air or by an explosion, a ragdoll struck by a vehicle or a shot, the rider thrown from a hoverboard and the tow rope, gibs, getting up again from the ragdoll's pose. |

## E. Not compared at all

| | Item | What is known |
|---|---|---|
| E1 | The hoverboard under the player | Compared once with the scripted rider (within 2 %); not from the seat. |
| E2 | Rigid props of a level and what moves them | Kismet-moved and free bodies, impulses and radial impulses of weapons, thrusters, a pawn walking into a body. `weapons.txt` and `world.txt` exist and are in no certificate. |
| E3 | Joints a level places | Hinges, prismatic joints, breakable ones, motors of constraint actors. Single calls for drives and limits agree; nothing is compared in a game. |
| E4 | What a destroyed vehicle leaves | Debris, the burning hull, a turret thrown off. |
| E5 | Contact reports the game acts on | Impact sounds and effects, damage by collision: when a report comes, and with what force (B13). |
| E6 | Cloth | Left out of the layer (`NX_DISABLE_CLOTH`). Whether retail's content uses it (the flags) is not established. |
| E7 | Force fields and fluids | Left out. Whether any retail map or mod of the corpus uses them is not established. |
| E8 | The rest of the maps | Everything above is one map. No run says that bodies rest, sleep and stay in the world on all 62. |

## F. The other builds of the same layer

| | Item | What is known |
|---|---|---|
| F1 | The page (WebAssembly) | The same source, other arithmetic (A4). No case of the certificate has run there. |
| F2 | Speed | Every pair of shapes now has its contacts shown to the program before they are solved, and the wheels' rows are longer. Not measured since. |

## The plan

Eight stages. Each ends in a test that is run and kept; a stage is not left with an item of it open. The
certificate is run whole at the end of every stage and its counts go into `physx-layer.md`, so a stage that
breaks an earlier one shows at once.

**Stage 1. The instruments (A1 to A6, B13 to B15).** Nothing else first: three of the later stages would
otherwise chase the 2.7.2 against 2.7.3 difference or the last digit.
- A1: build the probe's 2.7.2 Windows arm into the certificate, so every case has three columns and a case where
  the two libraries differ is judged against 2.7.3 and marked. For the game side: try the 2.7.3 runtime from
  retail's install under the reference build (its headers do not fit, the calls the probe makes may); if it
  cannot be had, the courses whose difference lies in a marked case are judged with that known.
- A2: a case that tumbles is compared up to the step where the *two libraries' own* runs part when one is started
  with its body moved by a thousandth (run the reference twice): beyond that step it is not a comparison. The
  rule is computed by the tool, not chosen per case.
- A3: the certificate lists motion and reports apart, both must pass.
- A4: every case that reads one wheel of a pair reads the pair's sum and its difference; a difference that
  flips with a thousandth of start offset on the library itself is marked as free. Check the build's arithmetic
  (x87 against SSE in the 32-bit build) and make it one.
- A5: longer courses on a map with room (the search by `near` over the vehicle maps; WAR-Torlan's plain first),
  one flight with a landing, one slope; the Leviathan on its own pad.
- A6: the reference's ragdoll run three times from starts a frame apart: the spread is the tolerance's floor.
- B13, B14, B15: small and exact; done here because every later comparison reads them.
Exit: the certificate prints three columns, motion and reports apart, tumble limits and free shares computed;
its counts are the baseline of the stages after.

**Stage 2. Bodies without wheels (B1 to B5, B12, C6).** The ground everything else stands on: friction's
torque on a sliding box, strikes, stacks, a box on terrain, a body inside a static thing, sleep, the odd frame.
Each is a difference of PhysX 3.4's solver or contact generation from 2.7's, so each gets the same treatment
the tire got: measure the library's law on cases that isolate it, then make it (a row of the layer's own beside
PhysX 3.4's step, a changed contact in `onContactModify`, or a marked change in `Thirdparty/PhysX34`).
Exit: `rub`, `strike`, `stack`, `reach`, `inside`, `sleep`, `timing`, `upright`, `flat`, `overlap`, `sunk` pass.

**Stage 3. Wheels on their own (B6, B7, B9).** Stops and shares, landings on tires, slopes, tracks, and every
report a wheel gives.
Exit: `wheel`, `heavy`, `stand`, `perch`, `tire`, `rock` pass, reports included.

**Stage 4. Wheels with the rest of the body (B8, B10, B11).** The hull beside the wheels read from the library
instead of fitted (more cases that vary one thing: iterations, the number of wheels, where the hull touches),
ledges with soft springs, the hover body's landings and its turn at rest.
Exit: `skid`, `ledge`, `steep`, `hover` pass. With that the calls part of the certificate passes, or lists its
recorded exceptions.

**Stage 5. The vehicles in the game (C1 to C5, C7 to C9, E1).** By now a difference in a course is either one of
the game's own code reading something the layer reports otherwise, or something no single call shows. Each is
traced the way the throttle was: record what the game's code reads (`V` lines, extended to the flying and
hovering simulations' inputs), find the first frame that differs, reproduce it as a single call, fix it there.
In order: C4 (it decides the first frame of every car), C1, C3, C2 and C9, C8, C7, E1, then C5 on the longer
courses.
Exit: the courses part passes on the longer courses, hoverboard included.

**Stage 6. Ragdolls and the rest of the world (D1 to D5, E2 to E8).**
- D1 first, as a single call (a chain of thirty-five bodies of the ragdoll's masses standing on one of 0.05):
  it is the one plain fault. Then D2 to D4 against the spread from A6, then D5's scripts (a death, a death in the
  air, an explosion, a vehicle's strike, the board's rider).
- E2 to E5: scripts for props, impulses, placed joints, debris and reports, each judged like a course.
- E6, E7: read retail's packages and the mod corpus for cloth, force fields and fluids. Used: implement over
  PhysX 3.4 and compare. Not used anywhere: recorded as absent, with the search that shows it.
- E8: a census of all 62 maps with bots and vehicles on both builds: bodies made, asleep after a minute, out of
  the world, PhysX messages.
Exit: the ragdoll part passes; every script of E is in the certificate; the census is equal or explained.

**Stage 7. The other builds, and the close (F1, F2).** The calls part compiled for the page and run under node
against the same references; frame times of a vehicle match and a ragdoll pile before and after. Then the
certificate once more, whole, on a clean tree; `physx-layer.md` rewritten as the description of a finished
thing; the rows of `BLOCKERS.md` and `WORKLIST.md` removed.
Exit: `certify-physics.py` ends with CERTIFIED, with the recorded exceptions (if any) printed under it.

**Stage 8. The layer read again for rules, not cases.** Much of stages 2 to 5 was done before the closing rule
above was set, and some of it after it only in part. Every behaviour the layer and the engine-ut3 changes in
Thirdparty/PhysX34 add is read again and sorted: a general law (one rule over shapes, grounds and cases),
or a condition on a shape, a ground, a kind of body, a size or a case. A condition stays only where no rule
does the work and it was the last resort; then the reason is in its comment. One that a rule can replace is
replaced; one that only fits the probe it was measured on is removed and what it fixed is recorded instead.
Each change is judged by the whole certificate, which must stay as good (it may record more, as long as the
game drives and falls as it did).
Exit: a list in this file of what was kept and why, what was replaced, what was removed; the certificate
CERTIFIED again.

What is not known before it is done: how many items end as "recorded". Many will: what is left after the
general rules is mostly the order and the residuals of the rewritten solver. The stages are in order of
dependency, not of size: stages 2 and 4 are the large ones.
