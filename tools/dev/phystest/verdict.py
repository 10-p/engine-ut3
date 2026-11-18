#!/usr/bin/env python3
"""verdict.py <script>...: the two records of a physics test (run.sh px, run.sh ref) judged frame by frame.

For each script one line: how far the tagged actor A travels on the reference, the furthest the two builds are apart
over the whole run and as a share of that path, the first moment they are more than a threshold apart (default 25
units, -t), what the reference was doing then (its speed, and whether it had just lost speed suddenly: a strike), and
the difference in heading at the end. With -v the two are listed every half second; -from <seconds> starts the
judgement there (a player-driven script: after the vehicle is made).
The frames of the two records fall on the same instants (run.sh gives both builds fixed frames and one seed).
"""
import sys, math

def load(name, side):
    rows = []
    for l in open('/home/ion/WorkUT3/.cache/px/%s-%s.log' % (name, side), errors='replace'):
        t = l.split()
        if len(t) >= 13 and t[0] == 'B' and t[3] == 'A':
            rows.append((int(t[1]), float(t[2]), [float(x) for x in t[4:13]]))
    return rows

def angle(a, b):
    return abs(((a - b + 32768) % 65536) - 32768) * 360.0 / 65536.0

def judge(name, threshold, verbose, start):
    ref, px = load(name, 'ref'), load(name, 'px')
    ref = [r for r in ref if r[1] >= start]; px = [r for r in px if r[1] >= start]
    if not ref or not px:
        return '%-20s no record' % name
    n = min(len(ref), len(px))
    path = 0.0; worst = 0.0; first = None; struck = None
    for i in range(n):
        r, p = ref[i][2], px[i][2]
        if i:
            path += math.dist(ref[i - 1][2][:3], r[:3])
            before, now = math.hypot(*ref[i - 1][2][6:9]), math.hypot(*r[6:9])
            if struck is None and before > 200 and now < 0.75 * before and before - now > 120:
                struck = ref[i][1]
        d = math.dist(r[:3], p[:3])
        worst = max(worst, d)
        if first is None and d > threshold:
            first = (ref[i][1], math.hypot(*r[6:9]), path)
        if verbose and i % 14 == 0:
            print('  %6.2f | ref %8.0f %8.0f %6.0f speed %5.0f | px %8.0f %8.0f %6.0f speed %5.0f | apart %6.1f heading %5.1f' % (
                ref[i][1], r[0], r[1], r[2], math.hypot(*r[6:9]), p[0], p[1], p[2], math.hypot(*p[6:9]), d, angle(r[4], p[4])))
    end = angle(ref[n - 1][2][4], px[n - 1][2][4])
    line = '%-20s path %6.0f | furthest apart %6.0f (%4.1f%%) | ' % (name, path, worst, 100.0 * worst / max(path, 1.0))
    if first is None:
        line += 'never more than %g apart' % threshold
    else:
        line += 'more than %g apart from %.2f s (after %.0f units, at %.0f units/s%s)' % (threshold, first[0], first[2], first[1],
            ', the reference struck something at %.2f s' % struck if struck is not None and struck <= first[0] else '')
    return line + ' | headings %.1f degrees apart at the end' % end

args = [a for a in sys.argv[1:] if not a.startswith('-')]
threshold = 25.0; start = 0.0
for i, a in enumerate(sys.argv):
    if a == '-t':
        threshold = float(sys.argv[i + 1]); args.remove(sys.argv[i + 1])
    if a == '-from':
        start = float(sys.argv[i + 1]); args.remove(sys.argv[i + 1])
for name in args:
    print(judge(name, threshold, '-v' in sys.argv, start))
