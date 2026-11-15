#!/usr/bin/env python3
"""Compares the warnings of two map censuses (tools/dev/map-census.sh) by their text.

    warning-diff.py <census folder of the reference> <census folder of ours> [-v] [map-pattern]
    warning-diff.py ../.cache/census/retail-exe ../.cache/census/ut3-retail-linux2

For every map both folders have a log of, the lines that begin with Warning, ScriptWarning or Error are taken,
what differs from run to run is taken out of them (times, addresses, the numbers of object instances, numbers
with a fraction), and equal texts are counted. One row per map: how many warnings each side logged, how many
distinct texts, and how many texts only one side has. Then the texts only one side has, across all maps, with the
number of maps and of lines (-v: per map as well).
"""
import collections, fnmatch, os, re, sys

KINDS = ('Warning', 'ScriptWarning', 'Error')

def normal(line):
    line = line.rstrip('\r\n')
    line = re.sub(r'0x[0-9a-fA-F]+', '0x#', line)
    line = re.sub(r'\b[0-9a-fA-F]{8}\b', '#', line)
    line = re.sub(r'_\d+\b', '_#', line)
    line = re.sub(r'-?\d+\.\d+', '#.#', line)
    line = re.sub(r'\b\d{3,}\b', '#', line)
    return line

def warnings(path):
    found = collections.Counter()
    for line in open(path, errors='replace'):
        if line.startswith(KINDS) and ':' in line[:16]:
            found[normal(line)] += 1
    return found

def main():
    args = [a for a in sys.argv[1:] if a != '-v']; verbose = '-v' in sys.argv
    ref_dir, our_dir = args[0], args[1]; pattern = args[2] if len(args) > 2 else '*'
    maps = sorted(f[:-4] for f in os.listdir(ref_dir) if f.endswith('.log') and os.path.exists(os.path.join(our_dir, f)) and fnmatch.fnmatch(f[:-4], pattern))
    only_ref, only_ours = collections.defaultdict(lambda: [0, 0]), collections.defaultdict(lambda: [0, 0])
    print('%-28s %9s %9s %8s %8s %9s %9s' % ('map', 'reference', 'ours', 'texts', 'texts', 'only ref', 'only ours'))
    totals = [0, 0]
    for name in maps:
        a, b = warnings(os.path.join(ref_dir, name + '.log')), warnings(os.path.join(our_dir, name + '.log'))
        ra, rb = [t for t in a if t not in b], [t for t in b if t not in a]
        totals[0] += sum(a.values()); totals[1] += sum(b.values())
        print('%-28s %9d %9d %8d %8d %9d %9d' % (name, sum(a.values()), sum(b.values()), len(a), len(b), len(ra), len(rb)))
        for t in ra: only_ref[t][0] += 1; only_ref[t][1] += a[t]
        for t in rb: only_ours[t][0] += 1; only_ours[t][1] += b[t]
        if verbose:
            for t in ra: print('      reference only x%d: %s' % (a[t], t[:200]))
            for t in rb: print('      ours only      x%d: %s' % (b[t], t[:200]))
    print('%d maps; %d warnings on the reference, %d on ours' % (len(maps), totals[0], totals[1]))
    for title, table in (('only the reference logs', only_ref), ('only ours logs', only_ours)):
        print('\nTexts %s (%d): maps, lines, text' % (title, len(table)))
        for text, (maps_n, lines) in sorted(table.items(), key=lambda kv: (-kv[1][0], -kv[1][1]))[:60]:
            print('%4d %6d  %s' % (maps_n, lines, text[:220]))

if __name__ == '__main__':
    main()
