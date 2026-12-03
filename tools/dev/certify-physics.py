#!/usr/bin/env python3
"""certify-physics.py [-keep] [calls] [courses] [ragdoll] [world]: is the physics of the PhysX 3.4 build that of the game?

Four parts, each against the reference (PhysX 2.7), each with its tolerance stated, one verdict at the end:

  calls     tools/dev/physcall: every case of single calls on the retail game's PhysX 2.7.3 (Windows, under wine)
            and on the layer, every group of them (bodies meeting, wheels on bodies, joints and the ragdoll among
            them). A case passes when no value differs by more than 1 % of the range its column has in the
            reference's case, or by more than the library itself strays from it when built for Linux or given
            gravity a hundred-thousandth off (compare.py --spread). Listed by group, what bodies do apart from what
            wheels and contacts report (both count), with how many of the differing cases are off by five times
            what is allowed or more.
  courses   tools/dev/phystest/drive-<vehicle>.txt and torlan-<vehicle>.txt: each vehicle driven by the player in
            its seat on both builds, on the open ground of vCTF-Sandstorm and the plain of WAR-Torlan,
            frame for frame. A course passes when the two are never further apart than 25 units, 2 % of the way
            driven, or the reference from itself when started a tenth of a unit away (run.sh refn), whichever is
            most at that frame, and end within 2 degrees of heading (or the reference's own difference).
  ragdoll   tools/dev/phystest/ragdoll.txt: the player down from standing and from a run. Passes when the hips are
            never more than 10 units apart and no body more than 30, or than the reference from itself started a
            tenth of a unit away.

  world     tools/dev/phystest/deaths.txt, debris.txt, carbonfire.txt, stranded.txt and cloth.txt: ragdolls and
            gibs, what destroyed vehicles leave, the props two levels place, the CTF flags' cloth. Every body a script
            follows is judged as a course, every ragdoll as the ragdoll, every cloth by its particle that strays most.
Without a part named, all four. -keep judges the records of the last run instead of running again (the courses
take twenty minutes on both builds). The exit status is 0 only when every part passes.

What PhysX 3.4 cannot be made to do as 2.7 did by a general rule is recorded in tools/dev/physics-recorded.txt
(docs/porting/analysis/physics-closing.md): a named exception, the cases it covers, its measured size as a bound.
A case within its exception's bound is counted as recorded, not as differing, and the exceptions are printed under
the verdict; a case past its bound fails as any other, and an exception that no longer covers a differing case is
marked so it can be struck.
What differs only through PhysX 2.7.3's x87 extended precision, shown case by case, is listed in
tools/dev/physics-floor.txt: those cases are printed in a section of their own with their numbers now. They are
counted in their parts as they are, never as equal; the floor changes no bound and no recorded exception.
The reference side needs the Windows reference build in <work>/run/ut3-retail-ref and wine (run.sh ref); the
calls need the 2.7.3 SDK for Linux (tools/dev/physcall/run.sh says where).
"""
import sys, os, re, math, subprocess, collections, fnmatch

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WORK = os.path.dirname(REPO)
RECORDS = os.path.join(WORK, '.cache', 'px')
CALLS = os.path.join(WORK, '.cache', 'physcall', 'certify-calls.txt')
VEHICLES = ['scorpion', 'hellbender', 'stealthbender', 'goliath', 'nemesis', 'paladin', 'spma', 'eradicator', 'leviathan',
            'nightshade', 'manta', 'viper', 'scavenger', 'darkwalker', 'raptor', 'cicada', 'fury']
COURSE_FROM = 3.2       # seconds: the vehicle is made at 3.0
COURSE_SETS = ['drive', 'torlan']   # drive-<vehicle>.txt (vCTF-Sandstorm, short) and torlan-<vehicle>.txt (WAR-Torlan, long)
# The older scripts by a vehicle factory of vCTF-Sandstorm, driven by the script (the hoverboard by the player):
# a vehicle made onto another, a Cicada lifting off its hull, hover vehicles onto platforms at speed, the board.
OLDER_COURSES = ['leviathan-viper', 'cicada', 'manta', 'nightshade', 'darkwalker', 'hoverboard']
COURSE_APART, COURSE_SHARE, COURSE_HEADING = 25.0, 0.02, 2.0
HIPS_APART, BODY_APART = 10.0, 30.0
# The rest of the world (E2 to E5 of physics-closing.md): deaths (ragdolls, gibs), what destroyed vehicles leave, the
# props two levels place; each with what its run needs.
WORLD = [('deaths', {'PHYSTEST_CLIENT': '1'}), ('debris', {'PHYSTEST_CLIENT': '1'}),
         ('carbonfire', {'PHYSTEST_CLIENT': '1'}), ('stranded', {'PHYSTEST_CLIENT': '1'}), ('cloth', {})]
RECORDED = os.path.join(REPO, 'tools', 'dev', 'physics-recorded.txt')
FLOOR = os.path.join(REPO, 'tools', 'dev', 'physics-floor.txt')

class Exception_:
    """One recorded exception: the plan's item, the part, the cases (a name pattern), the bound, what differs."""
    def __init__(self, item, part, pattern, bound, what):
        self.item, self.part, self.pattern, self.bound, self.what = item, part, pattern, bound, what
        self.covered, self.worst, self.past = 0, 0.0, []

def load_recorded():
    """tools/dev/physics-recorded.txt: '<item> <part> <pattern> <bound> <what differs>', '#' starts a comment. For
    calls the bound is the most times what is allowed a case may reach ('any': a case of another length too); for
    courses the units the vehicle may be apart at the worst frame; for ragdoll ('hips' or 'body') the units."""
    found = []
    if os.path.exists(RECORDED):
        for line in open(RECORDED):
            line = line.split('#', 1)[0].strip()
            if line:
                item, part, pattern, bound, what = (line.split(None, 4) + [''])[:5]
                found.append(Exception_(item, part, pattern, float('inf') if bound == 'any' else float(bound), what))
    return found

GRECORDED = load_recorded()

def recorded_for(part, name, size):
    """The exception that covers this case at this size (None if none does); a covering one it is past notes it."""
    for e in GRECORDED:
        if e.part == part and fnmatch.fnmatchcase(name, e.pattern):
            if size <= e.bound:
                e.covered += 1
                e.worst = max(e.worst, size)
                return e
            e.past.append('%s %.4g' % (name, size))
    return None

def print_recorded(parts):
    judged = [e for e in GRECORDED if e.part in parts]
    if not judged:
        return
    print('recorded exceptions (tools/dev/physics-recorded.txt; the bound, the worst case now, how many it covers)')
    for e in judged:
        state = 'PAST ITS BOUND: ' + ', '.join(e.past[:3]) if e.past else ('covers nothing now: strike it' if not e.covered else '')
        bound = 'any' if e.bound == float('inf') else '%g' % e.bound
        print('  %-5s %-7s %-30s %6s %8.4g %4d   %s%s' % (e.item, e.part, e.pattern, bound, e.worst, e.covered, e.what, ('  ' + state) if state else ''))
    print()

def load_floor():
    """tools/dev/physics-floor.txt: '<part> <case> <evidence> <date>', '#' starts a comment."""
    found = []
    if os.path.exists(FLOOR):
        for line in open(FLOOR):
            if line.strip() and not line.lstrip().startswith('#'):
                t = line.split()
                found.append((t[0], t[1], ' '.join(t[2:-1]), t[-1]))
    return found

GFLOOR = load_floor()
GFLOOR_NOW = {}

def note_floor(part, name, now):
    """What a floor case measures in this run, as its part judged it."""
    if any(f[0] == part and f[1] == name for f in GFLOOR):
        GFLOOR_NOW[(part, name)] = now

def print_floor(parts):
    judged = [f for f in GFLOOR if f[0] in parts]
    if not judged:
        return
    print('the precision floor (tools/dev/physics-floor.txt: differing through 2.7.3\'s x87 precision alone; counted above as they are)')
    for part, name, evidence, date in judged:
        print('  %-7s %-24s %s' % (part, name, GFLOOR_NOW.get((part, name), 'not judged in this run')))
        print('          %s (%s)' % (evidence, date))
    print()

def run(command, env=None):
    return subprocess.run(command, cwd=REPO, env=dict(os.environ, **(env or {})), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout

# A line of a case that is what a wheel or a contact report says rather than where a body is and how it moves:
# its name ends in one of these.
REPORT_LINES = ('wheel', 'wheel0', 'wheel1', 'wheel2', 'wheel3', 'tire', 'load', 'loads', 'held', 'pair', 'hull',
                'event', 'patch', 'force')

def is_report(name):
    return name.split('.')[-1] in REPORT_LINES

def calls(keep):
    if not keep or not os.path.exists(CALLS):
        open(CALLS, 'w').write(run(['tools/dev/physcall/run.sh']))
    groups = collections.OrderedDict()
    for line in open(CALLS):
        t = line.split()
        # (a case of another length in the layer's output is a case that differs, with no size)
        if (len(t) >= 6 and t[1].isdigit()) or 'missing or of another length' in line:
            # cases, motion that differs, reports that differ, which, off by five times or more
            g = groups.setdefault(t[0].split('.')[0], [0, 0, 0, [], 0, 0])
            g[0] += 1
            note_floor('calls', t[0], 'equal now: strike it')
            if 'DIFFERS' in line or 'missing' in line:
                times = re.search(r'(\d+) times what is allowed', line)
                note_floor('calls', t[0], ('%s times what is allowed' % times.group(1)) if times else 'of another length')
                if recorded_for('calls', t[0], float(times.group(1)) if times else float('inf')):
                    GFLOOR_NOW[('calls', t[0])] = GFLOOR_NOW.get(('calls', t[0]), '') + ', recorded'
                    g[5] += 1
                    continue
                g[2 if is_report(t[0]) else 1] += 1
                g[3].append(t[0])
                if not times or int(times.group(1)) >= 5:
                    g[4] += 1
    if not groups:
        print('calls: no comparison was made (%s)' % CALLS)
        return False
    spread = re.search(r'\((\d+) more equal only within', open(CALLS).read())
    print('calls (the retail game\'s PhysX 2.7.3 against the layer, case by case)')
    print('  %-10s %6s %7s %8s %8s %9s   %s' % ('group', 'cases', 'motion', 'reports', 'by 5x', 'recorded', 'the first that differ'))
    for name, (cases, motion, reports, which, clearly, known) in groups.items():
        print('  %-10s %6d %7d %8d %8d %9d   %s' % (name, cases, motion, reports, clearly, known, ', '.join(w[len(name) + 1:] for w in which[:4]) + (' ...' if len(which) > 4 else '')))
    total = sum(g[0] for g in groups.values())
    motion, reports, clearly, known = (sum(g[i] for g in groups.values()) for i in (1, 2, 4, 5))
    print('  %-10s %6d %7d %8d %8d %9d   %s' % ('all', total, motion, reports, clearly, known, 'PASS' if not motion + reports else 'FAIL'))
    if spread:
        print('  (%s more cases are equal only within what the library itself leaves undetermined)' % spread.group(1))
    return motion + reports == 0

def bodies(name, side, older=False):
    rows = {}
    path = os.path.join(RECORDS, '%s-%s.log' % (name, side))
    if not os.path.exists(path):
        return rows
    for line in open(path, errors='replace'):
        t = line.split()
        if len(t) >= 13 and t[0] == 'B' and t[3] == 'A' and float(t[2]) >= (1.0 if older else COURSE_FROM):
            rows[int(t[1])] = [float(x) for x in t[4:13]]
    return rows

def heading(a, b):
    return abs(((a - b + 32768) % 65536) - 32768) * 360.0 / 65536.0

def courses(keep):
    print('courses (each vehicle driven by the player, frame for frame; allowed at each frame: %g units, %g %% of the way, or the'
          % (COURSE_APART, 100 * COURSE_SHARE))
    print('  reference from itself started a tenth of a unit away, whichever is most; %g degrees at the end, or the reference\'s own)' % COURSE_HEADING)
    print('  %-14s %7s %9s %7s %9s %9s %9s   %s' % ('vehicle', 'way', 'furthest', 'share', 'own', 'heading', 'own', ''))
    passed = True
    for vehicle, name in [(v, s + '-' + v) for s in COURSE_SETS for v in VEHICLES] + [(n, n) for n in OLDER_COURSES]:
        if name.startswith('torlan-') and vehicle == VEHICLES[0]:
            print('  (the same on the plain of WAR-Torlan: longer, faster, with landings)')
        if name == OLDER_COURSES[0]:
            print('  (the older scripts by a vehicle factory of vCTF-Sandstorm, from the moment the vehicle is made)')
        older = name in OLDER_COURSES
        if not keep:
            for side in ('px', 'ref', 'refn'):
                run(['tools/dev/phystest/run.sh', side, name], {'PHYSTEST_CLIENT': '1' if (not older or name == 'hoverboard') else '0'})
        ref, px, refn = bodies(name, 'ref', older), bodies(name, 'px', older), bodies(name, 'refn', older)
        frames = sorted(set(ref) & set(px))
        if len(frames) < (50 if older else 100) or len(frames) < 0.9 * max(len(ref), len(px)):
            print('  %-14s no record of both builds (%d and %d frames)' % (vehicle, len(ref), len(px)))
            passed = False
            continue
        way = sum(math.dist(ref[a][:3], ref[b][:3]) for a, b in zip(frames, frames[1:]))
        apart = own = worst = 0.0
        for f in frames:
            d = math.dist(ref[f][:3], px[f][:3])
            s = math.dist(ref[f][:3], refn[f][:3]) if f in refn else 0.0
            apart, own = max(apart, d), max(own, s)
            worst = max(worst, d / max(COURSE_APART, COURSE_SHARE * way, s))
        last = frames[-1]
        turn = heading(ref[last][4], px[last][4])
        own_turn = heading(ref[last][4], refn[last][4]) if last in refn else 0.0
        ok = worst <= 1.0 and turn <= max(COURSE_HEADING, own_turn)
        verdict = 'pass' if ok else 'FAIL'
        if not ok and recorded_for('courses', name, apart):
            ok, verdict = True, 'recorded'
        note_floor('courses', name, '%.1f units apart at the worst, %s' % (apart, verdict if verdict != 'pass' else 'pass: strike it'))
        passed = passed and ok
        print('  %-14s %7.0f %9.1f %6.1f%% %9.1f %9.1f %9.1f   %s' % (vehicle, way, apart, 100.0 * apart / max(way, 1.0), own, turn, own_turn,
            verdict))
    print('  %s' % ('PASS' if passed else 'FAIL'))
    return passed

def ragdoll(keep):
    name = 'ragdoll'
    if not keep:
        for side in ('px', 'pxn', 'ref', 'refn'):
            run(['tools/dev/phystest/run.sh', side, name], {'PHYSTEST_CLIENT': '1'})
    def load(side):
        frames = collections.OrderedDict()
        path = os.path.join(RECORDS, '%s-%s.log' % (name, side))
        if os.path.exists(path):
            for line in open(path, errors='replace'):
                t = line.split()
                if len(t) >= 11 and t[0] == 'R':
                    frames.setdefault(round(float(t[2]), 4), {})[t[4]] = [float(x) for x in t[5:11]]
        return frames
    ref, px, refn, pxn = load('ref'), load('px'), load('refn'), load('pxn')
    times = sorted(set(ref) & set(px))
    print('ragdoll (the player down from standing and from a run; allowed: the first body %g units, any body %g, or the reference'
          % (HIPS_APART, BODY_APART))
    print('  from itself started a tenth of a unit away)')
    if not times:
        print('  no record of both builds\n  FAIL')
        return False
    first = next(iter(ref[times[0]]))
    def apart(a, b):
        hips = most = 0.0
        for t in times:
            if t not in b:
                continue
            common = [k for k in a[t] if k in b[t]]
            if first in common:
                hips = max(hips, math.dist(a[t][first][:3], b[t][first][:3]))
            most = max([most] + [math.dist(a[t][k][:3], b[t][k][:3]) for k in common])
        return hips, most
    hips, most = apart(ref, px)
    own_hips, own_most = apart(ref, refn) if refn else (0.0, 0.0)
    ok_hips = hips <= max(HIPS_APART, own_hips) or recorded_for('ragdoll', 'hips', hips) is not None
    ok_most = most <= max(BODY_APART, own_most) or recorded_for('ragdoll', 'body', most) is not None
    ok = ok_hips and ok_most
    note_floor('ragdoll', 'hips', '%.1f units apart at the worst, %s' % (hips, 'within' if hips <= max(HIPS_APART, own_hips) else 'past what is allowed'))
    note_floor('ragdoll', 'body', '%.1f units apart at the worst, %s' % (most, 'within' if most <= max(BODY_APART, own_most) else 'past what is allowed'))
    print('  %d frames as a ragdoll on both; %s furthest apart %.1f (the reference from itself %.1f), any body %.1f (%.1f)'
          % (len(times), first, hips, own_hips, most, own_most))
    if pxn:
        # (run.sh pxn: whether the layer's own motion is as settled as the reference's, or a result is chance)
        print('  the layer from itself started a tenth of a unit away: %s %.1f, any body %.1f' % ((first,) + apart(px, pxn)))
    print('  %s' % ('PASS' if ok else 'FAIL'))
    return ok

def world(keep):
    print('world (deaths, debris, props: each body the script follows, as a course: %g units, %g %% of its way or the reference'
          % (COURSE_APART, 100 * COURSE_SHARE))
    print('  from itself; each ragdoll as the ragdoll: the first body %g units, any body %g, or the reference from itself)' % (HIPS_APART, BODY_APART))
    print('  %-16s %7s %9s %9s   %s' % ('body', 'way', 'furthest', 'own', ''))
    cloths = collections.defaultdict(dict)
    def load(name, side):
        tagged, ragdoll = collections.defaultdict(dict), collections.defaultdict(dict)
        cloths.clear()
        path = os.path.join(RECORDS, '%s-%s.log' % (name, side))
        if os.path.exists(path):
            for line in open(path, errors='replace'):
                t = line.split()
                if len(t) >= 7 and t[0] == 'B' and t[3] != 'A':
                    tagged[t[3]][int(t[1])] = [float(x) for x in t[4:7]]
                elif len(t) >= 8 and t[0] == 'R':
                    ragdoll[t[4]][int(t[1])] = [float(x) for x in t[5:8]]
                elif len(t) >= 5 and t[0] == 'L':
                    # (a cloth's particles, in the library's units: as unreal units)
                    v = [50.0 * float(x) for x in t[5:]]
                    cloths[t[3]][int(t[1])] = [v[i:i + 3] for i in range(0, len(v), 3)]
        return tagged, ragdoll
    def apart(a, b):
        common = sorted(set(a) & set(b))
        return max([math.dist(a[f], b[f]) for f in common] or [0.0]), common
    passed = True
    for name, env in WORLD:
        if not keep:
            for side in ('px', 'ref', 'refn'):
                run(['tools/dev/phystest/run.sh', side, name], env)
        rc = {}
        (rt, rr) = load(name, 'ref'); rc = dict(cloths)
        (pt, pr) = load(name, 'px'); pc = dict(cloths)
        (nt, nr) = load(name, 'refn'); nc = dict(cloths)
        for owner in sorted(rc):
            # (each frame the particle that strays most; the way is that of the particles' middle)
            def stray(a, b):
                common = sorted(set(a) & set(b))
                return max([max(math.dist(x, y) for x, y in zip(a[f], b[f])) for f in common] or [0.0]), common
            far, common = stray(rc[owner], pc.get(owner, {}))
            own, _ = stray(rc[owner], nc.get(owner, {}))
            middle = [[sum(p[k] for p in rc[owner][f]) / len(rc[owner][f]) for k in range(3)] for f in common]
            way = sum(math.dist(a, b) for a, b in zip(middle, middle[1:]))
            ok = len(common) >= 0.9 * len(rc[owner]) and far <= max(COURSE_APART, COURSE_SHARE * way, own)
            verdict = 'pass' if ok else 'FAIL'
            if not ok and recorded_for('world', name + '.' + owner, far):
                ok, verdict = True, 'recorded'
            note_floor('world', name + '.' + owner, '%.1f units apart at the worst, %s' % (far, verdict if verdict != 'pass' else 'pass: strike it'))
            passed = passed and ok
            print('  %-16s %7.0f %9.1f %9.1f   %s' % (name + '.' + owner, way, far, own, verdict))
        if not rt and not rr and not rc:
            print('  %-16s no record of the reference' % name)
            passed = False
            continue
        for tag in sorted(rt):
            far, common = apart(rt[tag], pt.get(tag, {}))
            own, _ = apart(rt[tag], nt.get(tag, {}))
            if len(common) < 0.9 * len(rt[tag]):
                print('  %-16s no record of both builds (%d and %d frames)' % (name + '.' + tag, len(rt[tag]), len(pt.get(tag, {}))))
                passed = False
                continue
            way = sum(math.dist(rt[tag][a], rt[tag][b]) for a, b in zip(common, common[1:]))
            ok = far <= max(COURSE_APART, COURSE_SHARE * way, own)
            verdict = 'pass' if ok else 'FAIL'
            if not ok and recorded_for('world', name + '.' + tag, far):
                ok, verdict = True, 'recorded'
            note_floor('world', name + '.' + tag, '%.1f units apart at the worst, %s' % (far, verdict if verdict != 'pass' else 'pass: strike it'))
            passed = passed and ok
            print('  %-16s %7.0f %9.1f %9.1f   %s' % (name + '.' + tag, way, far, own, verdict))
        if rr:
            first = next(iter(rr))
            for label, bodies_, limit in (('hips', [first], HIPS_APART), ('body', list(rr), BODY_APART)):
                far = max(apart(rr[k], pr.get(k, {}))[0] for k in bodies_)
                own = max(apart(rr[k], nr.get(k, {}))[0] for k in bodies_)
                ok = far <= max(limit, own)
                verdict = 'pass' if ok else 'FAIL'
                if not ok and recorded_for('world', name + '.' + label, far):
                    ok, verdict = True, 'recorded'
                note_floor('world', name + '.' + label, '%.1f units apart at the worst, %s' % (far, verdict if verdict != 'pass' else 'pass: strike it'))
                passed = passed and ok
                print('  %-16s %7s %9.1f %9.1f   %s' % (name + '.' + label, '', far, own, verdict))
    print('  %s' % ('PASS' if passed else 'FAIL'))
    return passed

def main():
    args = sys.argv[1:]
    keep = '-keep' in args
    parts = [a for a in args if a != '-keep'] or ['calls', 'courses', 'ragdoll', 'world']
    known = {'calls': calls, 'courses': courses, 'ragdoll': ragdoll, 'world': world}
    results = []
    for part in parts:
        if part not in known:
            print(__doc__)
            return 2
        results.append((part, known[part](keep)))
        print()
    print_floor(parts)
    print_recorded(parts)
    print('physics as the reference: %s (%s)' % ('CERTIFIED' if all(ok for _, ok in results) else 'NOT CERTIFIED',
        ', '.join('%s %s' % (part, 'pass' if ok else 'fail') for part, ok in results)))
    if GRECORDED and all(ok for _, ok in results):
        print('  with the %d recorded exceptions above' % len(GRECORDED))
    return 0 if all(ok for _, ok in results) else 1

if __name__ == '__main__':
    sys.exit(main())
