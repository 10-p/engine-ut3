#!/usr/bin/env python3
# compare-bodies.py <script> [step seconds]: the ragdoll lines ("R") of the two records of a physics test (run.sh
# px, run.sh ref) side by side, by time: where the first body is on each side, how far apart the two sides' bodies
# are (the first body's, the mean and the largest over all bodies), and how fast the bodies move on each side.
import sys, math, collections
name = sys.argv[1]; step = float(sys.argv[2]) if len(sys.argv) > 2 else 0.25
def load(side):
    frames = collections.OrderedDict()
    for l in open(f'/home/ion/WorkUT3/.cache/px/{name}-{side}.log', errors='replace'):
        t = l.split()
        if len(t) >= 11 and t[0] == 'R':
            frames.setdefault(round(float(t[2]), 4), {})[t[4]] = [float(x) for x in t[5:11]]
    return frames
ref, px = load('ref'), load('px')
print('%d frames with a ragdoll on the reference, %d on the layer' % (len(ref), len(px)))
times = sorted(set(ref) & set(px))
if not times:
    print('no frame in common'); sys.exit(1)
first = next(iter(ref[times[0]]))
print(' time | %s ref: x y z | px: x y z | apart: %s  mean  most | speed ref  px' % (first, first))
last = -1e9; worst = 0.0; worst_mean = 0.0
for t in times:
    a, b = ref[t], px[t]
    common = [k for k in a if k in b]
    if not common:
        continue
    d = {k: math.dist(a[k][:3], b[k][:3]) for k in common}
    mean = sum(d.values()) / len(d); most = max(d.values())
    worst = max(worst, most); worst_mean = max(worst_mean, mean)
    if t - last >= step - 1e-6:
        last = t
        va = sum(math.hypot(*a[k][3:6]) for k in common) / len(common); vb = sum(math.hypot(*b[k][3:6]) for k in common) / len(common)
        fa = a.get(first, [0] * 6); fb = b.get(first, [0] * 6)
        print('%5.2f | %8.0f %8.0f %6.0f | %8.0f %8.0f %6.0f | %6.1f %6.1f %6.1f | %6.0f %6.0f' % (t, fa[0], fa[1], fa[2], fb[0], fb[1], fb[2], d.get(first, 0.0), mean, most, va, vb))
print('furthest apart: any body %.0f, the mean of the bodies %.0f' % (worst, worst_mean))
