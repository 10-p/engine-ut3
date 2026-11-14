#!/usr/bin/env python3
"""Lines up two outputs of physcall (tools/dev/physcall/physcall.cpp): the reference's and the layer's.

    compare.py <reference.txt> <layer.txt> [-v] [case-prefix...]

One row per case: the number of lines, the largest difference of any value, where it is, and the two values there.
A case counts as equal when no value differs by more than 1% of the reference's range in that case (and 0.002).
-v prints every line of the cases that differ, side by side.
"""
import sys

def load(path):
    cases = {}
    for line in open(path):
        parts = line.split()
        if len(parts) < 3:
            continue
        cases.setdefault(parts[0], []).append((int(parts[1]), [float(v) for v in parts[2:]]))
    return cases

def main():
    args = [a for a in sys.argv[1:] if a != '-v']
    verbose = '-v' in sys.argv
    ref, lay = load(args[0]), load(args[1])
    prefixes = args[2:]
    differ = 0
    print('%-34s %5s %10s %6s %12s %12s' % ('case', 'lines', 'max diff', 'step', 'reference', 'layer'))
    for name in ref:
        if prefixes and not any(name.startswith(p) for p in prefixes):
            continue
        if name not in lay or len(lay[name]) != len(ref[name]):
            print('%-34s missing or of another length in the layer output' % name)
            differ += 1
            continue
        values = [v for _, row in ref[name] for v in row]
        span = max(values) - min(values) if values else 0.0
        worst = (0.0, 0, 0.0, 0.0)
        for (step, a), (_, b) in zip(ref[name], lay[name]):
            for x, y in zip(a, b):
                if abs(x - y) > worst[0]:
                    worst = (abs(x - y), step, x, y)
        equal = worst[0] <= max(0.01 * span, 0.002)
        differ += 0 if equal else 1
        print('%-34s %5d %10.5f %6d %12.5f %12.5f  %s' % (name, len(ref[name]), worst[0], worst[1], worst[2], worst[3], '' if equal else 'DIFFERS'))
        if verbose and not equal:
            for (step, a), (_, b) in zip(ref[name], lay[name]):
                print('    %4d  %s   |   %s' % (step, ' '.join('%9.4f' % v for v in a), ' '.join('%9.4f' % v for v in b)))
    print('%d of %d cases differ' % (differ, len(ref)))
    return 1 if differ else 0

if __name__ == '__main__':
    sys.exit(main())
