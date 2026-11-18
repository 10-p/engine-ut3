#!/usr/bin/env python3
"""certify-physics.py [-keep] [calls] [courses] [ragdoll]: is the physics of the PhysX 3.4 build that of the game?

Three parts, each against the reference (PhysX 2.7), each with its tolerance stated, one verdict at the end:

  calls     tools/dev/physcall: every case of single calls on the 2.7.3 library and on the layer. A case passes when
            no value differs by more than 1 % of the range its column has in the reference's case (compare.py).
            Listed by group, with how many of the differing cases are off by five times that or more.
  courses   tools/dev/phystest/drive-<vehicle>.txt: each vehicle driven by the player in its seat on both builds,
            frame for frame. A course passes when the two are never more than 25 units or 2 % of the way driven
            apart (the larger of the two) and end within 2 degrees of heading.
  ragdoll   tools/dev/phystest/ragdoll.txt: the player down from standing and from a run. Passes when the hips are
            never more than 10 units apart while the body lies, and no body more than 30.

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
COURSE_APART, COURSE_SHARE, COURSE_HEADING = 25.0, 0.02, 2.0
HIPS_APART, BODY_APART = 10.0, 30.0

def run(command, env=None):
    return subprocess.run(command, cwd=REPO, env=dict(os.environ, **(env or {})), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout

def calls(keep):
    if not keep or not os.path.exists(CALLS):
        open(CALLS, 'w').write(run(['tools/dev/physcall/run.sh']))
    groups = collections.OrderedDict()
    for line in open(CALLS):
        t = line.split()
        if len(t) >= 6 and t[1].isdigit():
            g = groups.setdefault(t[0].split('.')[0], [0, 0, [], 0])
            g[0] += 1
            if 'DIFFERS' in line or 'missing' in line:
                g[1] += 1
                g[2].append(t[0])
                times = re.search(r'(\d+) times what is allowed', line)
                if not times or int(times.group(1)) >= 5:
                    g[3] += 1
    if not groups:
        print('calls: no comparison was made (%s)' % CALLS)
        return False
    print('calls (the 2.7.3 library against the layer, case by case)')
    print('  %-10s %6s %7s %8s   %s' % ('group', 'cases', 'differ', 'by 5x', 'the first that differ'))
    for name, (cases, differ, which, clearly) in groups.items():
        print('  %-10s %6d %7d %8d   %s' % (name, cases, differ, clearly, ', '.join(w[len(name) + 1:] for w in which[:4]) + (' ...' if len(which) > 4 else '')))
    total, differ, clearly = sum(g[0] for g in groups.values()), sum(g[1] for g in groups.values()), sum(g[3] for g in groups.values())
    print('  %-10s %6d %7d %8d   %s' % ('all', total, differ, clearly, 'PASS' if not differ else 'FAIL'))
    return differ == 0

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
    print('courses (each vehicle driven by the player, frame for frame; allowed: %g units or %g %% of the way, %g degrees at the end)' % (COURSE_APART, 100 * COURSE_SHARE, COURSE_HEADING))
    print('  %-14s %7s %9s %7s %9s   %s' % ('vehicle', 'way', 'furthest', 'share', 'heading', ''))
    passed = True
    for vehicle in VEHICLES:
        name = 'drive-' + vehicle
        if not keep:
            for side in ('px', 'ref'):
                run(['tools/dev/phystest/run.sh', side, name], {'PHYSTEST_CLIENT': '1'})
        ref, px = bodies(name, 'ref'), bodies(name, 'px')
        frames = sorted(set(ref) & set(px))
        if len(frames) < 100 or len(frames) < 0.9 * max(len(ref), len(px)):
            print('  %-14s no record of both builds (%d and %d frames)' % (vehicle, len(ref), len(px)))
            passed = False
            continue
        way = sum(math.dist(ref[a][:3], ref[b][:3]) for a, b in zip(frames, frames[1:]))
        apart = max(math.dist(ref[f][:3], px[f][:3]) for f in frames)
        turn = heading(ref[frames[-1]][4], px[frames[-1]][4])
        ok = apart <= max(COURSE_APART, COURSE_SHARE * way) and turn <= COURSE_HEADING
        passed = passed and ok
        print('  %-14s %7.0f %9.1f %6.1f%% %9.1f   %s' % (vehicle, way, apart, 100.0 * apart / max(way, 1.0), turn, 'pass' if ok else 'FAIL'))
    print('  %s' % ('PASS' if passed else 'FAIL'))
    return passed

def ragdoll(keep):
    name = 'ragdoll'
    if not keep:
        for side in ('px', 'ref'):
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
    ref, px = load('ref'), load('px')
    times = sorted(set(ref) & set(px))
    print('ragdoll (the player down from standing and from a run; allowed: the first body %g units, any body %g)' % (HIPS_APART, BODY_APART))
    if not times:
        print('  no record of both builds\n  FAIL')
        return False
    first = next(iter(ref[times[0]]))
    hips = most = 0.0
    for t in times:
        common = [k for k in ref[t] if k in px[t]]
        if first in common:
            hips = max(hips, math.dist(ref[t][first][:3], px[t][first][:3]))
        most = max([most] + [math.dist(ref[t][k][:3], px[t][k][:3]) for k in common])
    ok = hips <= HIPS_APART and most <= BODY_APART
    print('  %d frames as a ragdoll on both; %s furthest apart %.1f, any body %.1f\n  %s' % (len(times), first, hips, most, 'PASS' if ok else 'FAIL'))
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
