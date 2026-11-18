#!/usr/bin/env python3
"""Lines up two outputs of physcall (tools/dev/physcall/physcall.cpp): the reference's and the layer's.

    compare.py <reference.txt> <layer.txt> [-v] [--spread <other.txt>]... [case-prefix...]

One row per case: the number of lines, the difference that is largest against what is allowed, where it is (step
and column), and the two values there. A value may differ by 1% of the range its own column has in the reference's
case (a line mixes speeds of hundredths with loads of hundreds: one range for all of them hid a car creeping down a
slope), by 1% of itself where the case is a single line, and by 0.002 in any case.

--spread names other runs of the reference's own library (another build of it, or the same build with a change
far below anything a game notices). Where such a run strays from the reference, the library leaves that value
undetermined to that extent, and the layer may differ by as much: a body that tumbles after a hard landing, which
of two equal wheels carries more. A case that passes only for that is marked "within the library's spread".
-v prints every line of the cases that differ, side by side.
"""
import sys

def load(path):
    cases = {}
    for line in open(path):
        parts = line.split()
        if len(parts) < 3:
            continue
        try:
            cases.setdefault(parts[0], []).append((int(parts[1]), [float(v) for v in parts[2:]]))
        except ValueError:
            continue
    return cases

def main():
    argv = sys.argv[1:]
    spreads = []
    while '--spread' in argv:
        i = argv.index('--spread')
        spreads.append(load(argv[i + 1]))
        del argv[i:i + 2]
    args = [a for a in argv if a != '-v']
    verbose = '-v' in argv
    ref, lay = load(args[0]), load(args[1])
    prefixes = args[2:]
    differ = by_spread = 0
    print('%-34s %5s %10s %6s %12s %12s' % ('case', 'lines', 'max diff', 'step', 'reference', 'layer'))
    for name in ref:
        if prefixes and not any(name.startswith(p) for p in prefixes):
            continue
        if name not in lay or len(lay[name]) != len(ref[name]):
            print('%-34s missing or of another length in the layer output' % name)
            differ += 1
            continue
        rows = ref[name]
        width = max(len(row) for _, row in rows)
        spans = []
        for c in range(width):
            column = [row[c] for _, row in rows if c < len(row)]
            spans.append(max(column) - min(column) if column else 0.0)
        others = [s[name] for s in spreads if name in s and len(s[name]) == len(rows)]
        worst = (0.0, 0.0, 0, 0.0, 0.0, 0)
        worst_strict = 0.0
        for r, ((step, a), (_, b)) in enumerate(zip(rows, lay[name])):
            for c, (x, y) in enumerate(zip(a, b)):
                base = max(0.01 * spans[c], 0.01 * abs(x) if len(rows) == 1 else 0.0, 0.002)
                spread = max([abs(o[r][1][c] - x) for o in others if c < len(o[r][1])] or [0.0])
                allowed = max(base, spread)
                worst_strict = max(worst_strict, abs(x - y) / base)
                if abs(x - y) / allowed > worst[0]:
                    worst = (abs(x - y) / allowed, abs(x - y), step, x, y, c)
        equal = worst[0] <= 1.0
        differ += 0 if equal else 1
        note = ''
        if not equal:
            note = 'DIFFERS (column %d, %.0f times what is allowed)' % (worst[5] + 1, worst[0])
        elif worst_strict > 1.0:
            note = 'within the library\'s spread'
            by_spread += 1
        print('%-34s %5d %10.5f %6d %12.5f %12.5f  %s' % (name, len(rows), worst[1], worst[2], worst[3], worst[4], note))
        if verbose and not equal:
            for (step, a), (_, b) in zip(ref[name], lay[name]):
                print('    %4d  %s   |   %s' % (step, ' '.join('%9.4f' % v for v in a), ' '.join('%9.4f' % v for v in b)))
    print('%d of %d cases differ%s' % (differ, len(ref), ' (%d more equal only within the library\'s spread)' % by_spread if spreads else ''))
    return 1 if differ else 0

if __name__ == '__main__':
    sys.exit(main())
