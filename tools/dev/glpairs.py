#!/usr/bin/env python3
"""The OpenGL renderer's list of shader pairs (GLCache/ProgramPairs.bin): which vertex shader was drawn with
which pixel shader, by the hashes of their bytecode. Pairs of the list are linked while a level loads; a pair
that is not in it is compiled when it is first drawn with, which holds that frame up, and the engine's log says so:

    Log: OpenGL: shader pair 0123456789ABCDEF 0123456789ABCDEF was compiled at its first draw (41.3 ms)
    Log: OpenGL: shader pairs compiled at their first draw: 0123456789ABCDEF 0123456789ABCDEF; 0123... (a summary
         of the lines above, which a page reports home as telemetry: gpu / shader-pairs, the list as its data)

  glpairs.py count <ProgramPairs.bin>...              how many pairs each list holds
  glpairs.py add <ProgramPairs.bin> <log or list>...  adds the pairs those lines name in logs (a game log, a
                                                       browser console log), the pairs of other lists, and the
                                                       pairs of a telemetry export (a text file of the reported
                                                       lists, e.g. the "data" column of the gpu / shader-pairs rows)
  glpairs.py missing <ProgramPairs.bin> <log>...      the pairs logs name that the list lacks, without changing it
"""
import re, struct, sys

MAGIC = 0x50334C47
LINE = re.compile(r'shader pair ([0-9A-Fa-f]{16}) ([0-9A-Fa-f]{16}) was compiled at its first draw')
# the summary line (what a page reports home; a telemetry export holds only what follows the colon)
SUMMARY = re.compile(r'shader pairs compiled at their first draw: (.*)')
PAIR = re.compile(r'\b([0-9A-Fa-f]{16}) ([0-9A-Fa-f]{16})\b')

def load(path):
    data = open(path, 'rb').read()
    magic, count = struct.unpack_from('<II', data, 0)
    if magic != MAGIC:
        sys.exit('%s is not a pair list' % path)
    return [struct.unpack_from('<QQ', data, 8 + 16 * i) for i in range(count)]

def save(path, pairs):
    with open(path, 'wb') as f:
        f.write(struct.pack('<II', MAGIC, len(pairs)))
        for vs, ps in pairs:
            f.write(struct.pack('<QQ', vs, ps))

def pairs_of(path):
    data = open(path, 'rb').read()
    if data[:4] == struct.pack('<I', MAGIC):
        return load(path)
    text = data.decode('latin-1')
    found = [(int(m.group(1), 16), int(m.group(2), 16)) for m in LINE.finditer(text)]
    summaries = [m.group(1) for m in SUMMARY.finditer(text)]
    if not found and not summaries:
        # neither kind of line: an export of what pages reported, the lists alone
        summaries = [text]
    for summary in summaries:
        found += [(int(m.group(1), 16), int(m.group(2), 16)) for m in PAIR.finditer(summary)]
    return found

def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ('count', 'add', 'missing'):
        sys.exit(__doc__)
    if sys.argv[1] == 'count':
        for path in sys.argv[2:]:
            print('%6d pairs  %s' % (len(load(path)), path))
        return
    pairs = load(sys.argv[2])
    known = set(pairs)
    new = []
    for path in sys.argv[3:]:
        found = pairs_of(path)
        fresh = [p for p in dict.fromkeys(found) if p not in known]
        known.update(fresh)
        new += fresh
        print('%6d named, %d new  %s' % (len(found), len(fresh), path))
    if sys.argv[1] == 'add' and new:
        save(sys.argv[2], pairs + new)
    print('%d pairs %s %s (%d before)' % (len(new), 'added to' if sys.argv[1] == 'add' else 'missing from', sys.argv[2], len(pairs)))

if __name__ == '__main__':
    main()
