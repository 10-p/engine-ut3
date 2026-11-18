#!/usr/bin/env python3
"""certify-physics.py [-keep] [calls] [courses] [ragdoll]: is the physics of the PhysX 3.4 build that of the game?

Three parts, each against the reference (PhysX 2.7), each with its tolerance stated, one verdict at the end:

  calls     tools/dev/physcall: every case of single calls on the retail game's PhysX 2.7.3 (Windows, under wine)
            and on the layer. A case passes when no value differs by more than 1 % of the range its column has in
            the reference's case, or by more than the library itself strays from it when built for Linux or given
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

Without a part named, all three. -keep judges the records of the last run instead of running again (the courses
take twenty minutes on both builds). The exit status is 0 only when every part passes.
The reference side needs the Windows reference build in <work>/run/ut3-retail-ref and wine (run.sh ref); the
calls need the 2.7.3 SDK for Linux (tools/dev/physcall/run.sh says where).
"""
import sys, os, re, math, subprocess, collections

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WORK = os.path.dirname(REPO)
RECORDS = os.path.join(WORK, '.cache', 'px')
CALLS = os.path.join(WORK, '.cache', 'physcall', 'certify-calls.txt')
VEHICLES = ['scorpion', 'hellbender', 'stealthbender', 'goliath', 'nemesis', 'paladin', 'spma', 'eradicator', 'leviathan',
            'nightshade', 'manta', 'viper', 'scavenger', 'darkwalker', 'raptor', 'cicada', 'fury']
COURSE_FROM = 3.2       # seconds: the vehicle is made at 3.0
COURSE_SETS = ['drive', 'torlan']   # drive-<vehicle>.txt (vCTF-Sandstorm, short) and torlan-<vehicle>.txt (WAR-Torlan, long)
COURSE_APART, COURSE_SHARE, COURSE_HEADING = 25.0, 0.02, 2.0
HIPS_APART, BODY_APART = 10.0, 30.0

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
        if len(t) >= 6 and t[1].isdigit():
            # cases, motion that differs, reports that differ, which, off by five times or more
            g = groups.setdefault(t[0].split('.')[0], [0, 0, 0, [], 0])
            g[0] += 1
            if 'DIFFERS' in line or 'missing' in line:
                g[2 if is_report(t[0]) else 1] += 1
                g[3].append(t[0])
                times = re.search(r'(\d+) times what is allowed', line)
                if not times or int(times.group(1)) >= 5:
                    g[4] += 1
    if not groups:
        print('calls: no comparison was made (%s)' % CALLS)
        return False
    spread = re.search(r'\((\d+) more equal only within', open(CALLS).read())
    print('calls (the retail game\'s PhysX 2.7.3 against the layer, case by case)')
    print('  %-10s %6s %7s %8s %8s   %s' % ('group', 'cases', 'motion', 'reports', 'by 5x', 'the first that differ'))
    for name, (cases, motion, reports, which, clearly) in groups.items():
        print('  %-10s %6d %7d %8d %8d   %s' % (name, cases, motion, reports, clearly, ', '.join(w[len(name) + 1:] for w in which[:4]) + (' ...' if len(which) > 4 else '')))
    total = sum(g[0] for g in groups.values())
    motion, reports, clearly = (sum(g[i] for g in groups.values()) for i in (1, 2, 4))
    print('  %-10s %6d %7d %8d %8d   %s' % ('all', total, motion, reports, clearly, 'PASS' if not motion + reports else 'FAIL'))
    if spread:
        print('  (%s more cases are equal only within what the library itself leaves undetermined)' % spread.group(1))
    return motion + reports == 0

def bodies(name, side):
    rows = {}
    path = os.path.join(RECORDS, '%s-%s.log' % (name, side))
    if not os.path.exists(path):
        return rows
    for line in open(path, errors='replace'):
        t = line.split()
        if len(t) >= 13 and t[0] == 'B' and t[3] == 'A' and float(t[2]) >= COURSE_FROM:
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
    for vehicle, name in [(v, s + '-' + v) for s in COURSE_SETS for v in VEHICLES]:
        if name.startswith('torlan-') and vehicle == VEHICLES[0]:
            print('  (the same on the plain of WAR-Torlan: longer, faster, with landings)')
        if not keep:
            for side in ('px', 'ref', 'refn'):
                run(['tools/dev/phystest/run.sh', side, name], {'PHYSTEST_CLIENT': '1'})
        ref, px, refn = bodies(name, 'ref'), bodies(name, 'px'), bodies(name, 'refn')
        frames = sorted(set(ref) & set(px))
        if len(frames) < 100 or len(frames) < 0.9 * max(len(ref), len(px)):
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
        passed = passed and ok
        print('  %-14s %7.0f %9.1f %6.1f%% %9.1f %9.1f %9.1f   %s' % (vehicle, way, apart, 100.0 * apart / max(way, 1.0), own, turn, own_turn,
            'pass' if ok else 'FAIL'))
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
    ok = hips <= max(HIPS_APART, own_hips) and most <= max(BODY_APART, own_most)
    print('  %d frames as a ragdoll on both; %s furthest apart %.1f (the reference from itself %.1f), any body %.1f (%.1f)'
          % (len(times), first, hips, own_hips, most, own_most))
    if pxn:
        # (run.sh pxn: whether the layer's own motion is as settled as the reference's, or a result is chance)
        print('  the layer from itself started a tenth of a unit away: %s %.1f, any body %.1f' % ((first,) + apart(px, pxn)))
    print('  %s' % ('PASS' if ok else 'FAIL'))
    return ok

def main():
    args = sys.argv[1:]
    keep = '-keep' in args
    parts = [a for a in args if a != '-keep'] or ['calls', 'courses', 'ragdoll']
    known = {'calls': calls, 'courses': courses, 'ragdoll': ragdoll}
    results = []
    for part in parts:
        if part not in known:
            print(__doc__)
            return 2
        results.append((part, known[part](keep)))
        print()
    print('physics as the reference: %s (%s)' % ('CERTIFIED' if all(ok for _, ok in results) else 'NOT CERTIFIED',
        ', '.join('%s %s' % (part, 'pass' if ok else 'fail') for part, ok in results)))
    return 0 if all(ok for _, ok in results) else 1

if __name__ == '__main__':
    sys.exit(main())
