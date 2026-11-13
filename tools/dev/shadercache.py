#!/usr/bin/env python3
"""Reads a UE3 shader cache package (RefShaderCache-PC-D3D-SM3.upk) without the engine.

Each cached shader holds D3D9 bytecode followed by the parameter bindings its C++ class serialized. The bytecode's
constant table names every register, so the bindings can be named: this shows which parameters a shader class of
the engine that saved the cache has, and in which order.

  shadercache.py types  <cache.upk>              shader types with counts and the sizes of their binding data
  shadercache.py crcs   <cache.upk>              source CRC saved per shader type and vertex factory type
  shadercache.py show   <cache.upk> <Type> [n]   n-th shader of a type: constants, then its bindings, named
  shadercache.py sig    <cache.upk> [Type...]    per type: the binding records all its shaders share, named
  shadercache.py consts <cache.upk> [Type...]    per type: every constant name its shaders use, with counts
"""
import struct, sys, collections, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from upk import Package, R

class Shader:
    __slots__ = ('type', 'guid', 'freq', 'code', 'pre', 'tail', 'consts', 'ninstr')

def ctab(code):
    """Constants of a D3D9 shader: name -> (register set, register index, register count)."""
    out = {}
    n = len(code) // 4
    i = 1
    while i < n:
        tok, = struct.unpack_from('<I', code, i * 4)
        if tok & 0xFFFF != 0xFFFE: break
        ln = tok >> 16
        body = code[(i + 1) * 4:(i + 1 + ln) * 4]
        if body[:4] == b'CTAB':
            t = body[4:]
            _, _, _, count, info, _, _ = struct.unpack_from('<7I', t, 0)
            for c in range(count):
                name_off, rset, ridx, rcount, _, _, _ = struct.unpack_from('<IHHHHII', t, info + c * 20)
                name = t[name_off:t.index(b'\0', name_off)].decode('latin1')
                out[name] = (rset, ridx, rcount)
        i += 1 + ln
    return out

def load(path):
    p = Package(path)
    e = next(e for e in p.exports if p.class_of(e) == 'ShaderCache')
    r = R(p.image, e['off'])
    def fname():
        idx, num = r.i(), r.i()
        return p.names[idx] if num == 0 else f'{p.names[idx]}_{num - 1}'
    r.i()                                   # net index
    if fname() != 'None': raise ValueError('ShaderCache has tagged properties')
    platform = r.raw(1)[0]
    type_crc = {}
    for _ in range(r.i()): n = fname(); type_crc[n] = r.u()
    vf_crc = {}
    for _ in range(r.i()): n = fname(); vf_crc[n] = r.u()
    shaders = []
    for _ in range(r.i()):
        s = Shader(); s.type = fname(); s.guid = r.raw(16).hex(); skip = r.i()
        # some classes (Bink's) write bindings before the common part: find where the bytecode starts
        s.pre = b''
        while r.d[r.o + 8:r.o + 10] not in (b'\xff\xff', b'\xfe\xff'): s.pre += r.raw(6)
        r.raw(1); s.freq = r.raw(1)[0]
        s.code = r.raw(r.i()); r.u(); r.raw(16); fname(); s.ninstr = r.i()
        s.tail = s.pre + r.raw(skip - r.o)
        s.consts = ctab(s.code)
        shaders.append(s)
    return p, platform, type_crc, vf_crc, shaders, r

def names_for(s, a, b, c):
    """Constant names a 6-byte binding record (three WORDs) can stand for."""
    hits = []
    for name, (rset, ridx, rcount) in s.consts.items():
        if rset == 3:
            if a == ridx and b == rcount and c == ridx: hits.append(name + ':tex')
        elif a == ridx * 16 and b == rcount * 16 and c == 0: hits.append(name)
    return hits

def records(s, off=0):
    t = s.tail
    return [struct.unpack_from('<3H', t, o) for o in range(off, len(t) - 5, 6)]

def main():
    cmd, path, args = sys.argv[1], sys.argv[2], sys.argv[3:]
    p, platform, type_crc, vf_crc, shaders, r = load(path)
    by_type = collections.defaultdict(list)
    for s in shaders: by_type[s.type].append(s)
    if cmd == 'types':
        for t in sorted(by_type):
            sizes = collections.Counter(len(s.tail) for s in by_type[t])
            lo, hi = min(sizes), max(sizes)
            print(f'{len(by_type[t]):6d}  {t}  tail {lo}' + (f'..{hi}' if hi != lo else ''))
        print(f'{len(shaders)} shaders, {len(by_type)} types, platform {platform}')
    elif cmd == 'crcs':
        for n in sorted(type_crc): print(f'shader {n} {type_crc[n]:08X}')
        for n in sorted(vf_crc): print(f'vf {n} {vf_crc[n]:08X}')
    elif cmd == 'show':
        s = by_type[args[0]][int(args[1]) if len(args) > 1 else 0]
        print(f'{s.type} {s.guid} freq {s.freq} code {len(s.code)} instr {s.ninstr} tail {len(s.tail)}')
        for name, (rset, ridx, rcount) in sorted(s.consts.items(), key=lambda kv: (kv[1][0], kv[1][1])):
            print(f'  {"bifs"[rset]}{ridx:<3d} x{rcount:<2d} {name}')
        print('  tail:', s.tail.hex(' ', 2))
    elif cmd == 'consts':
        for t in (args or sorted(by_type)):
            c = collections.Counter(n for s in by_type[t] for n in s.consts)
            print(f'{t} ({len(by_type[t])}): ' + ', '.join(f'{n} {k}' for n, k in sorted(c.items())))
    elif cmd == 'sig':
        # Material shaders start with two arrays of uniform expression bindings (count, then 11 bytes each); when
        # every shader of a type parses that way and the rest has one length, the rest is listed front to back.
        # Otherwise the bindings are read back to front for as long as all shaders have the same length.
        def arrays_end(s):
            t = s.tail; o = 0
            for _ in range(2):
                if o + 4 > len(t): return None
                n, = struct.unpack_from('<i', t, o)
                if not 0 <= n <= 256: return None
                o += 4 + 11 * n
            return o if o <= len(t) else None
        for t in (args or sorted(by_type)):
            ss = by_type[t]
            ends = [arrays_end(s) for s in ss]
            rests = set(len(s.tail) - e for s, e in zip(ss, ends) if e is not None)
            varying = len(set(len(s.tail) for s in ss)) > 1
            if None not in ends and len(rests) == 1 and varying:
                rest = rests.pop(); n = rest // 6; front = True
                print(f'{t} ({len(ss)} shaders, uniform arrays + {rest} bytes)')
            else:
                fixed = min(len(s.tail) for s in ss); n = fixed // 6; front = False
                print(f'{t} ({len(ss)} shaders, tail {fixed}{"+" if varying else ""})')
            for k in range(n):
                names = collections.Counter(); unbound = 0; unknown = 0
                for s, e in zip(ss, ends):
                    o = e + k * 6 if front else len(s.tail) - (n - k) * 6
                    a, b, c = struct.unpack_from('<3H', s.tail, o)
                    if b == 0: unbound += 1; continue
                    h = names_for(s, a, b, c)
                    if h: names.update(h)
                    else: unknown += 1
                desc = ', '.join(f'{nm} {cnt}' for nm, cnt in names.most_common(4))
                print(f'  {k if front else k - n:<3d} {desc or "-"}  (unbound {unbound}, unnamed {unknown})')
    else:
        sys.exit(__doc__)

if __name__ == '__main__':
    main()
