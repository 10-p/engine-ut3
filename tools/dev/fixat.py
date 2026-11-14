#!/usr/bin/env python3
"""Apply a text substitution only at the lines a compiler reported.

  tools/dev/fixat.py <build log> <error regex> <search regex> <replacement> [--dry] [--near N]

Every "file:line:col: error: ..." of the log whose message matches <error regex> names a line; <search regex> is
replaced by <replacement> (Python re syntax, \\1 groups) on that line only (or within N lines after it with
--near, for a statement that spans lines). Files are Latin-1. Prints what changed and what did not match.
"""
import re, sys
args = [a for a in sys.argv[1:] if not a.startswith('--')]
dry = '--dry' in sys.argv
near = 0
if '--near' in sys.argv:
    near = int(sys.argv[sys.argv.index('--near') + 1]); args.remove(str(near))
log, err, search, repl = args
sites = {}
for line in open(log, encoding='latin-1'):
    m = re.match(r'(/[^:]+):(\d+):\d+: (?:fatal )?error: (.*)', line)
    if m and re.search(err, m.group(3)) and '/toolchains/' not in m.group(1):
        sites.setdefault(m.group(1), set()).add(int(m.group(2)))
changed = missed = 0
for path, lines in sorted(sites.items()):
    text = open(path, encoding='latin-1').read().split('\n')
    dirty = False
    for n in sorted(lines):
        done = False
        for k in range(n - 1, min(n + near, len(text))):
            new = re.sub(search, repl, text[k])
            if new != text[k]:
                print('%s:%d\n  - %s\n  + %s' % (path.split('/Source/')[-1], k + 1, text[k].strip(), new.strip()))
                text[k] = new; dirty = done = True; changed += 1
                break
        if not done:
            missed += 1; print('%s:%d  NOT MATCHED: %s' % (path.split('/Source/')[-1], n, text[n - 1].strip()))
    if dirty and not dry:
        open(path, 'w', encoding='latin-1').write('\n'.join(text))
print('%d changed, %d not matched' % (changed, missed))
