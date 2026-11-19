#!/usr/bin/env python3
"""hulls.py <points> <reference> <layer> [-v]: the hulls a map asks for, as two libraries cook them.

<points> is what the layer writes with NXCOMPAT_HULLS=<file> on a game run (one hull per line: flags, skin width,
points); <reference> and <layer> are physcall's "hulls" case run on that file (PHYSCALL_HULLS=<file>) over PhysX 2.7
and over the layer. Each hull is compared along the case's 168 directions: how far each library's hull reaches
past the points themselves (a hull grown by the skin width reaches that far, a sharp corner further), and how far
the two hulls are apart. Sizes in Unreal units (the points are in the library's, 50 to the unit). Hulls that are
the same points at the same flags are counted once.
"""
import sys, math, collections

U = 50.0

def directions():
    dirs = [(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)]
    n = 162
    for i in range(n):
        z = 1.0 - (2.0 * i + 1.0) / n
        r = math.sqrt(1.0 - z * z)
        phi = 2.39996323 * i
        dirs.append((r * math.cos(phi), r * math.sin(phi), z))
    return dirs

def load_points(path):
    hulls = []
    for line in open(path):
        t = line.split()
        flags, skin, n = int(t[0]), float(t[1]), int(t[2])
        pts = [tuple(float(x) for x in t[3 + 3 * i:6 + 3 * i]) for i in range(n)]
        hulls.append((flags, skin, pts, line))
    return hulls

def load_cooked(path):
    counts, reach = {}, {}
    for line in open(path):
        t = line.split()
        if not t or not t[0].startswith('hulls.'):
            continue
        name = t[0].split('.')
        if len(name) == 2:
            counts[int(name[1])] = (int(t[2]), int(t[3]))
        elif name[2] == 'reach':
            reach[int(name[1])] = [float(x) for x in t[2:]]
    return counts, reach

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    verbose = '-v' in sys.argv
    hulls = load_points(args[0])
    (rc, rr), (lc, lr) = load_cooked(args[1]), load_cooked(args[2])
    dirs = directions()
    seen = set()
    rows = []
    for i, (flags, skin, pts, line) in enumerate(hulls):
        if line in seen:
            continue
        seen.add(line)
        size = max(max(p[a] for p in pts) - min(p[a] for p in pts) for a in range(3)) * U
        if i not in rr or i not in lr:
            rows.append((i, flags, len(pts), size, rc.get(i), lc.get(i), None, None, None))
            continue
        own = [max(d[0] * p[0] + d[1] * p[1] + d[2] * p[2] for p in pts) for d in dirs]
        past_ref = max(a - b for a, b in zip(rr[i], own)) * U
        past_layer = max(a - b for a, b in zip(lr[i], own)) * U
        apart = max(abs(a - b) for a, b in zip(rr[i], lr[i])) * U
        rows.append((i, flags, len(pts), size, rc[i], lc[i], past_ref, past_layer, apart))
    made = [r for r in rows if r[6] is not None]
    print('%d hulls asked for, %d different; made by both %d, by the reference only %d, by the layer only %d, by neither %d'
          % (len(hulls), len(rows), len(made), sum(1 for r in rows if r[4] and r[4][0] >= 0 and not (r[5] and r[5][0] >= 0)),
             sum(1 for r in rows if r[5] and r[5][0] >= 0 and not (r[4] and r[4][0] >= 0)),
             sum(1 for r in rows if not (r[4] and r[4][0] >= 0) and not (r[5] and r[5][0] >= 0))))
    for label, col in (('the reference past the points', 6), ('the layer past the points', 7), ('the two apart', 8)):
        bins = collections.Counter()
        for r in made:
            v = r[col]
            bins['<= 0.1' if v <= 0.1 else '<= 1.3' if v <= 1.3 else '<= 5' if v <= 5 else '<= 25' if v <= 25 else '> 25'] += 1
        print('  %-32s %s' % (label, '  '.join('%s: %d' % (k, bins[k]) for k in ('<= 0.1', '<= 1.3', '<= 5', '<= 25', '> 25'))))
    print('  furthest apart (hull, flags, points, size, vertices and triangles reference/layer, past the points reference/layer, apart):')
    for r in sorted(made, key=lambda r: -r[8])[:30 if verbose else 12]:
        print('    %5d %3d %3d %8.1f  %9s %9s  %7.2f %7.2f  %7.2f' % (r[0], r[1], r[2], r[3], '%d/%d' % r[4], '%d/%d' % r[5], r[6], r[7], r[8]))

main()
