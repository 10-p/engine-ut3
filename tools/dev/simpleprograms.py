#!/usr/bin/env python3
"""The SimpleGL renderer's list of programs players met (Source/SimpleGLDrv/Src/SimplePrograms.inl), from -simplelog logs.

  tools/dev/simpleprograms.py <Launch.log or console.log>... > Source/SimpleGLDrv/Src/SimplePrograms.inl
  tools/dev/simpleprograms.py --count <log>...        the pairs of each log, and of all

Each entry is a pixel shader (the hash of its bytecode) and a program it was drawn with: a mobile program's features,
or a hand-written program's source and variant with the top bit set (SIMPLE_NAMED_KEY), as the engine's lines
`SimpleGL: pixel shader <hash> draws with program <key>` name them. The renderer asks for a shader's programs as the
shader is created."""
import re, sys

LINE = re.compile(r'SimpleGL: pixel shader ([0-9A-F]{16}) draws with program ([0-9A-F]{8})')


def pairs_of(path):
    out = set()
    for line in open(path, encoding='utf-8', errors='replace'):
        m = LINE.search(line)
        if m:
            out.add((int(m.group(1), 16), int(m.group(2), 16)))
    return out


def main():
    args = sys.argv[1:]
    count = args[:1] == ['--count']
    if count:
        args = args[1:]
    met = {}
    for path in args:
        pairs = pairs_of(path)
        if count:
            print(f'{len(pairs):6d} {path}')
        for p in pairs:
            met[p] = met.get(p, 0) + 1
    if count:
        print(f'{len(met):6d} in all, {len(set(k for _, k in met))} programs, {len(set(h for h, _ in met))} pixel shaders')
        return
    print('// The programs players met, by the pixel shader they were drawn with (SimpleGLDrv.cpp, LoadSimpleProgramList): the')
    print('// hash of the shader\'s bytecode, and a mobile program\'s features or a hand-written program\'s source and variant with')
    print(f'// the top bit set. Made by tools/dev/simpleprograms.py from {len(args)} logs.')
    for h, k in sorted(met):
        print(f'{{ 0x{h:016X}ull, 0x{k:08X} }},')


main()
