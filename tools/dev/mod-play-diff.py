#!/usr/bin/env python3
"""Sets two mod play censuses (tools/dev/mod-play.sh) side by side, run by run.

    mod-play-diff.py <folder of the reference> <folder of ours>
    mod-play-diff.py ../.cache/modplay/retail-mods ../.cache/modplay/ut3-mods-all-linux

One row per run both summaries have: the game class (one name when equal), whether the match started, crashes,
errors, warnings, script warnings and "Accessed None" lines, then the play the census mutator counted by the last
10-second line (kills, suicides, objectives, live pawns, vehicles, team scores), reference/ours. A run is marked
when ours did not start, stopped on an error, logged errors the reference did not, or played nothing (no kill, no
suicide and no objective) where the reference played. The warnings' texts are compared by
tools/dev/warning-diff.py on the same folders.
"""
import sys

COLS = ('game', 'started', 'crash', 'error', 'warn', 'scriptwarn', 'none', 'kills', 'suicides', 'objectives',
        'pawns', 'vehicles', 'teams')

def load(folder):
    rows = {}
    with open(f'{folder}/summary.tsv') as f:
        for line in f:
            cells = line.rstrip('\n').split('\t')
            if len(cells) == len(COLS) + 1 and cells[0] != 'run':
                rows[cells[0]] = dict(zip(COLS, cells[1:]))
    return rows

def num(v):
    try:
        return int(v)
    except ValueError:
        return 0

ref, ours = load(sys.argv[1]), load(sys.argv[2])
marked = 0
print('run\tgame\tstarted\tcrash\terror\twarn\tscriptwarn\tnone\tkills\tsuicides\tobjectives\tpawns\tvehicles\tteams\tmark')
for run in sorted(set(ref) & set(ours)):
    a, b = ref[run], ours[run]
    cells = [a['game'] if a['game'] == b['game'] else f"{a['game']}/{b['game']}"]
    cells += [f'{a[c] or "-"}/{b[c] or "-"}' for c in COLS[1:]]
    played = lambda r: num(r['kills']) + num(r['suicides']) + num(r['objectives']) > 0
    why = []
    if num(b['started']) < num(a['started']): why.append('not started')
    if num(b['crash']) > 0: why.append('stopped on an error')
    if num(b['error']) > num(a['error']): why.append('more errors')
    if played(a) and not played(b): why.append('no play')
    marked += bool(why)
    print(run + '\t' + '\t'.join(cells) + '\t' + ', '.join(why))
only = sorted(set(ref) ^ set(ours))
print(f'{len(set(ref) & set(ours))} runs on both sides, {marked} marked' + (f'; on one side only: {" ".join(only)}' if only else ''))
sys.exit(min(marked, 254))
