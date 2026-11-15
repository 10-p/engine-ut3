#!/usr/bin/env python3
"""UE3 package reader for the UT3 era (file versions ~491-530): summary, compressed chunks (LZO/zlib, and the
Zstandard of tools/web/recompress-packages.py), name, import
and export tables.  Library + CLI.

  upk.py info  FILE...           one line per package
  upk.py dump  FILE [--exports] [--imports] [--names]
  upk.py unpack FILE OUT         write the decompressed package image
"""
import ctypes, ctypes.util, struct, sys, zlib, collections, os

TAG = 0x9E2A83C1
PKG_Cooked, PKG_ContainsMap, PKG_ContainsScript, PKG_StoreCompressed = 0x8, 0x20000, 0x200000, 0x2000000
EF_ForcedExport = 1
_lzo = None

def lzo_decompress(src, out_len):
    global _lzo
    if _lzo is None:
        _lzo = ctypes.CDLL(ctypes.util.find_library('lzo2') or 'liblzo2.so.2')
        _lzo.__lzo_init_v2(1, *([-1] * 9))  # version check off: sizes passed as -1
    dst = ctypes.create_string_buffer(out_len); n = ctypes.c_ulong(out_len)
    rc = _lzo.lzo1x_decompress_safe(src, len(src), dst, ctypes.byref(n), None)
    if rc != 0 or n.value != out_len:
        raise ValueError(f"lzo rc={rc} got={n.value} want={out_len}")
    return dst.raw

class R:
    def __init__(s, d, o=0): s.d, s.o = d, o
    def i(s): v, = struct.unpack_from('<i', s.d, s.o); s.o += 4; return v
    def u(s): v, = struct.unpack_from('<I', s.d, s.o); s.o += 4; return v
    def q(s): v, = struct.unpack_from('<Q', s.d, s.o); s.o += 8; return v
    def raw(s, n): v = s.d[s.o:s.o + n]; s.o += n; return v
    def fstr(s):
        n = s.i()
        if n >= 0: return s.raw(n).rstrip(b'\0').decode('latin1')
        return s.raw(-2 * n).decode('utf-16le').rstrip('\0')

class Package:
    def __init__(self, path, tables=True):
        self.path = path
        with open(path, 'rb') as f: d = f.read()
        r = R(d)
        if r.u() != TAG: raise ValueError('not a UE3 package')
        v = r.u(); self.ver, self.lic = v & 0xFFFF, v >> 16
        self.header_size = r.i(); self.folder = r.fstr(); self.flags = r.u()
        self.name_count, self.name_off, self.export_count, self.export_off, self.import_count, self.import_off = \
            struct.unpack_from('<6i', d, r.o); r.o += 24
        if self.ver >= 415: self.depends_off = r.i()
        self.guid = r.raw(16).hex()
        self.generations = [(r.i(), r.i(), r.i() if self.ver >= 322 else 0) for _ in range(r.i())]
        self.engine = r.i(); self.cooker = r.i(); self.comp_flags_at = r.o; self.comp_flags = r.u()
        self.chunks = [(r.i(), r.i(), r.i(), r.i()) for _ in range(r.i())]  # uoff, usize, coff, csize
        self.summary_end = r.o
        self.file_size = len(d)
        self.image = None
        if tables:
            self.image = self._decompress(d) if self.chunks else d
            self._tables()

    cooked = property(lambda s: bool(s.flags & PKG_Cooked))
    is_map = property(lambda s: bool(s.flags & PKG_ContainsMap))
    has_script = property(lambda s: bool(s.flags & PKG_ContainsScript))

    def _decompress(self, d):
        total = max(u + n for u, n, _, _ in self.chunks)
        img = bytearray(total); img[:self.chunks[0][0]] = d[:self.chunks[0][0]]
        for uoff, usize, coff, csize in self.chunks:
            r = R(d, coff)
            if r.u() != TAG: raise ValueError('bad chunk tag')
            block = r.i(); r.i(); tot_u = r.i()
            nblocks = (tot_u + block - 1) // block
            sizes = [(r.i(), r.i()) for _ in range(nblocks)]
            pos = uoff
            for cs, us in sizes:
                raw = r.raw(cs)
                if self.comp_flags & 16:
                    import zstandard; out = zstandard.ZstdDecompressor().decompress(raw, max_output_size=us)
                elif self.comp_flags & 2: out = lzo_decompress(raw, us)
                elif self.comp_flags & 1: out = zlib.decompress(raw)
                else: raise ValueError(f'compression {self.comp_flags}')
                img[pos:pos + us] = out; pos += us
        return bytes(img)

    def _tables(self):
        r = R(self.image, self.name_off); self.names = []
        for _ in range(self.name_count):
            self.names.append(r.fstr()); r.q()
        def fname():
            idx, num = r.i(), r.i()
            n = self.names[idx] if 0 <= idx < len(self.names) else f'<bad{idx}>'
            return n if num == 0 else f'{n}_{num - 1}'
        r.o = self.import_off; self.imports = []
        for _ in range(self.import_count):
            cp, cn = fname(), fname(); outer = r.i(); on = fname()
            self.imports.append(dict(class_package=cp, class_name=cn, outer=outer, name=on))
        r.o = self.export_off; self.exports = []
        for _ in range(self.export_count):
            e = dict(cls=r.i(), sup=r.i(), outer=r.i(), name=fname(), arch=r.i(), oflags=r.q(), size=r.i(), off=r.i())
            if self.ver < 543: n = r.i(); r.o += 12 * n         # ComponentMap
            e['eflags'] = r.u() if self.ver >= 247 else 0
            if self.ver >= 322: n = r.i(); r.o += 4 * n          # GenerationNetObjectCount
            if self.ver >= 475: e['pkg_guid'] = r.raw(16).hex()
            if self.ver >= 494: e['pkg_flags'] = r.u()
            self.exports.append(e)

    def obj_name(self, idx):
        if idx == 0: return None
        return self.exports[idx - 1]['name'] if idx > 0 else self.imports[-idx - 1]['name']
    def class_of(self, e): return self.obj_name(e['cls']) or 'Class'
    def full_name(self, idx):
        parts = []
        while idx:
            o = self.exports[idx - 1] if idx > 0 else self.imports[-idx - 1]
            parts.append(o['name']); idx = o['outer']
        return '.'.join(reversed(parts))
    def import_top_package(self, i):
        idx = -(i + 1)
        while True:
            o = self.imports[-idx - 1]
            if o['outer'] == 0: return o['name']
            idx = o['outer']
            if idx > 0: return '<export>'

    def summary(self):
        kind = 'map' if self.is_map else ('script' if self.has_script else 'content')
        return (f"ver={self.ver}/{self.lic} engine={self.engine} cooker={self.cooker} "
                f"{'cooked' if self.cooked else 'UNCOOKED'} comp={self.comp_flags} {kind} "
                f"names={self.name_count} exports={self.export_count} imports={self.import_count}")

if __name__ == '__main__':
    cmd, args = sys.argv[1], sys.argv[2:]
    if cmd == 'info':
        for p in args:
            try: print(f"{p}: {Package(p, tables=False).summary()}")
            except Exception as ex: print(f"{p}: ERR {ex}")
    elif cmd == 'unpack':
        open(args[1], 'wb').write(Package(args[0]).image)
    elif cmd == 'dump':
        pk = Package(args[0]); print(pk.summary())
        if '--names' in args: print('\n'.join(pk.names))
        if '--imports' in args:
            for i, im in enumerate(pk.imports): print(f"I {im['class_package']}.{im['class_name']:<28} {pk.full_name(-(i + 1))}")
        if '--exports' in args:
            for i, e in enumerate(pk.exports):
                print(f"E {pk.class_of(e):<32} {e['size']:>9} {'F' if e['eflags'] & EF_ForcedExport else ' '} {pk.full_name(i + 1)}")
        if not set(args[1:]) & {'--names', '--imports', '--exports'}:
            c = collections.Counter(pk.class_of(e) for e in pk.exports)
            print(', '.join(f"{k}:{v}" for k, v in c.most_common(40)))
