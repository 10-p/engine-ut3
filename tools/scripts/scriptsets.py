#!/usr/bin/env python3
"""The script patch sets (patches/README.md): makes a copy of the script tree with sets applied.

  scriptsets.py list  [--sets default|a,b]                 the sets that would be applied, in order
  scriptsets.py apply --out <dir> [--sets default|a,b]     <dir>/<Package>/{Classes,Inc,*.uci}: the tree with the sets applied
  scriptsets.py apply --out <dir> --sets none              the tree as it is (what a patch is compared against)

A set is patches/<name>/<Package>.diff, unified diffs of Source/<Package>/Classes/*.uc with paths from Source/
(patch -p0 there). patches/sets.txt lists the sets in the order they are applied: name, the sets it needs, and
whether it is on by default. A hunk must fit exactly: nothing is applied with an offset or fuzz.
"""
import argparse, os, shutil, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PATCHES = os.path.join(REPO, 'patches')


def read_sets():
    sets = []
    for line in open(os.path.join(PATCHES, 'sets.txt')):
        line = line.split('#')[0].split()
        if line:
            name, needs, default = line[0], ([] if line[1] == '-' else line[1].split(',')), line[2]
            sets.append((name, needs, default == 'on'))
    return sets


def chosen(spec):
    sets = read_sets()
    names = [n for n, _, _ in sets]
    if spec == 'none':
        return []
    want = [n for n, _, on in sets if on] if spec in (None, '', 'default') else [s for s in spec.replace(';', ',').split(',') if s]
    for w in want:
        if w not in names:
            sys.exit(f'scriptsets: no set {w} in patches/sets.txt')
    for name, needs, _ in sets:
        if name in want:
            for n in needs:
                if n not in want:
                    sys.exit(f'scriptsets: set {name} needs set {n}')
    return [n for n in names if n in want]


def apply(out, names):
    if os.path.exists(out):
        shutil.rmtree(out)
    source = os.path.join(REPO, 'Source')
    for package in sorted(os.listdir(source)):
        if os.path.isdir(os.path.join(source, package, 'Classes')):
            for sub in ('Classes', 'Inc'):
                if os.path.isdir(os.path.join(source, package, sub)):
                    shutil.copytree(os.path.join(source, package, sub), os.path.join(out, package, sub))
            # (a package's include file, Globals.uci, lies beside its Classes)
            for f in os.listdir(os.path.join(source, package)):
                if f.lower().endswith('.uci'):
                    shutil.copy2(os.path.join(source, package, f), os.path.join(out, package, f))
    for name in names:
        folder = os.path.join(PATCHES, name)
        diffs = sorted(f for f in os.listdir(folder) if f.endswith('.diff'))
        if not diffs:
            sys.exit(f'scriptsets: set {name} has no .diff')
        for diff in diffs:
            rc = subprocess.run(['patch', '-p0', '--fuzz=0', '--no-backup-if-mismatch', '--batch', '--silent',
                                 '-d', out, '-i', os.path.join(folder, diff)], capture_output=True, text=True)
            if rc.returncode or 'offset' in rc.stdout:
                sys.exit(f'scriptsets: {name}/{diff} does not apply exactly:\n{rc.stdout}{rc.stderr}')
    with open(os.path.join(out, 'sets.txt'), 'w') as f:
        f.write(','.join(names) + '\n')
    print(f'{out}: the script tree with {", ".join(names) if names else "no set"} applied')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('cmd', choices=('list', 'apply'))
    ap.add_argument('--sets'); ap.add_argument('--out')
    args = ap.parse_args()
    names = chosen(args.sets)
    if args.cmd == 'list':
        print(','.join(names))
    else:
        if not args.out: sys.exit('scriptsets: apply needs --out')
        apply(os.path.abspath(args.out), names)


if __name__ == '__main__':
    main()
