#!/usr/bin/env python3
"""Reads a 32-bit Windows minidump the engine wrote (UTGame/Logs/unreal-*.dmp) and prints the exception, the
registers and a symbolized stack scan: every stack word that points into the exe's code, named through the PDB.

  minidump.py <dump.dmp> <UT3.exe> [words-of-stack-to-scan]

Needs llvm-symbolizer on PATH (source ../env.sh); the .pdb must sit beside the exe.
"""
import struct, subprocess, sys

def main():
    d = open(sys.argv[1], 'rb').read(); exe = sys.argv[2]; depth = int(sys.argv[3]) if len(sys.argv) > 3 else 400
    sig, ver, nstreams, dir_rva = struct.unpack_from('<IIII', d, 0)
    if sig != 0x504D444D: sys.exit('not a minidump')
    streams = {}
    for i in range(nstreams):
        t, size, rva = struct.unpack_from('<III', d, dir_rva + i * 12); streams[t] = (rva, size)
    # modules (stream 4): find the exe's load range
    rva, _ = streams[4]; n, = struct.unpack_from('<I', d, rva); mods = []
    for i in range(n):
        base, size, _, _, name_rva = struct.unpack_from('<QIIII', d, rva + 4 + i * 108)
        ln, = struct.unpack_from('<I', d, name_rva)
        mods.append((base, size, d[name_rva + 4:name_rva + 4 + ln].decode('utf-16le')))
    base, size, _ = next(m for m in mods if m[2].lower().endswith(exe.split('/')[-1].lower()))
    # memory ranges (stream 5)
    rva, _ = streams[5]; n, = struct.unpack_from('<I', d, rva)
    mem = [struct.unpack_from('<QII', d, rva + 4 + i * 16) for i in range(n)]
    def read(addr, ln):
        for start, sz, off in mem:
            if start <= addr and addr + ln <= start + sz: return d[off + addr - start:off + addr - start + ln]
    # exception (stream 6) and its thread context (x86 CONTEXT)
    rva, _ = streams[6]
    tid, _, code, flags, _, addr, nparams = struct.unpack_from('<IIIIQQI', d, rva)
    params = struct.unpack_from('<%dQ' % nparams, d, rva + 40)
    ctx_size, ctx_rva = struct.unpack_from('<II', d, rva + 8 + 152)
    c = d[ctx_rva:ctx_rva + ctx_size]
    edi, esi, ebx, edx, ecx, eax, ebp, eip, cs, efl, esp = struct.unpack_from('<11I', c, 0x9C)
    print(f'exception {code:08X} at {addr:08X}' + (f' ({"write" if params[0] else "read"} of {params[1]:08X})' if nparams >= 2 else ''))
    print(f'eax={eax:08X} ebx={ebx:08X} ecx={ecx:08X} edx={edx:08X} esi={esi:08X} edi={edi:08X} ebp={ebp:08X} esp={esp:08X} eip={eip:08X}')
    cands = [eip]
    stack = read(esp, 4) and next((d[off + esp - start:off + sz] for start, sz, off in mem if start <= esp < start + sz), b'')
    for i in range(0, min(len(stack or b''), depth * 4), 4):
        v, = struct.unpack_from('<I', stack, i)
        if base <= v < base + size: cands.append(v)
    out = subprocess.run(['llvm-symbolizer', '--obj=' + exe, '--functions=linkage', '--inlines', '--relativenames'] +
                         [hex(a) for a in cands], capture_output=True, text=True).stdout
    for a, block in zip(cands, out.strip().split('\n\n')):
        lines = block.split('\n')
        pairs = [f'{lines[i]} ({lines[i + 1].split("/")[-1] if i + 1 < len(lines) else "?"})' for i in range(0, len(lines), 2)]
        if pairs and not pairs[0].startswith('??'): print(f'  {a:08X} ' + ' <- '.join(pairs))

if __name__ == '__main__':
    main()
