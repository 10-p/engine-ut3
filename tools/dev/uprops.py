#!/usr/bin/env python3
"""Tagged properties of objects in UT3-era packages (file version 512), read without the engine.

  uprops.py FILE [ClassName] [NamePart]    print the properties of the exports of a class (default Material)

Library: props(pkg, export) -> dict of property name -> value. Structs without a native serializer are dicts,
arrays are lists, object references are export/import indices (pkg.full_name(i) names them), names are strings.
"""
import struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from upk import Package, R

# structs the engine serializes as raw bytes (their layout is fixed), with their sizes
IMMUTABLE = {'Vector': '<3f', 'Rotator': '<3i', 'Color': '<4B', 'LinearColor': '<4f', 'Guid': '<4I', 'Vector2D': '<2f',
             'Quat': '<4f', 'Plane': '<4f', 'IntPoint': '<2i', 'Box': '<6fB', 'Matrix': '<16f', 'TwoVectors': '<6f'}
# element types of the arrays this reader is asked about (the tag of version 512 does not say)
ARRAY_OF_STRUCT = {'TextureParameterValues', 'ScalarParameterValues', 'VectorParameterValues', 'FontParameterValues',
                   'Expressions', 'ReferencedTextures'}

class Reader:
    def __init__(self, pkg, data, off=0):
        self.pkg, self.r = pkg, R(data, off)
    def fname(self):
        idx, num = self.r.i(), self.r.i()
        n = self.pkg.names[idx] if 0 <= idx < len(self.pkg.names) else f'<bad{idx}>'
        return n if num == 0 else f'{n}_{num - 1}'
    def tagged(self, end=None):
        out = {}
        while end is None or self.r.o < end:
            name = self.fname()
            if name == 'None': break
            typ = self.fname(); size = self.r.i(); index = self.r.i()
            sname = self.fname() if typ == 'StructProperty' else None
            if typ == 'BoolProperty':
                val = bool(self.r.i())
            else:
                start = self.r.o
                val = self.value(name, typ, sname, size)
                self.r.o = start + size
            key = name if index == 0 else f'{name}[{index}]'
            out[key] = val
        return out
    def value(self, name, typ, sname, size):
        r = self.r
        if typ == 'IntProperty': return r.i()
        if typ == 'FloatProperty': return struct.unpack_from('<f', r.raw(4))[0]
        if typ in ('ObjectProperty', 'ComponentProperty', 'ClassProperty', 'InterfaceProperty'): return r.i()
        if typ == 'NameProperty': return self.fname()
        if typ == 'StrProperty': return r.fstr()
        if typ == 'ByteProperty': return self.fname() if size == 8 else r.raw(1)[0]
        if typ == 'StructProperty':
            if sname in IMMUTABLE:
                return struct.unpack_from(IMMUTABLE[sname], r.raw(struct.calcsize(IMMUTABLE[sname])))
            return Reader(self.pkg, r.d, r.o).tagged(r.o + size)
        if typ == 'ArrayProperty':
            end = r.o + size; n = r.i()
            if n == 0: return []
            per = (size - 4) // n if n else 0
            if name in ARRAY_OF_STRUCT and name != 'Expressions' and name != 'ReferencedTextures':
                sub = Reader(self.pkg, r.d, r.o); items = []
                for _ in range(n): items.append(sub.tagged(end))
                return items
            if per == 4 and (size - 4) % n == 0: return [r.i() for _ in range(n)]
            return ('raw', n, size)
        return ('raw', typ, size)

def props(pkg, e):
    """Properties of an export. Version 512 objects start with their net index; a Component has more before."""
    rd = Reader(pkg, pkg.image, e['off'])
    rd.r.i()                                   # NetIndex
    return rd.tagged(e['off'] + e['size'])

if __name__ == '__main__':
    pk = Package(sys.argv[1]); cls = sys.argv[2] if len(sys.argv) > 2 else 'Material'; part = sys.argv[3] if len(sys.argv) > 3 else ''
    for i, e in enumerate(pk.exports):
        if pk.class_of(e) == cls and part in pk.full_name(i + 1):
            print(pk.full_name(i + 1))
            try:
                for k, v in props(pk, e).items(): print('   ', k, '=', v)
            except Exception as ex: print('    ERR', ex)
