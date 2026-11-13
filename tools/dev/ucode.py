#!/usr/bin/env python3
"""UnrealScript bytecode and field reader for UT3-era packages (file version 512), on top of upk.py.

Reads every Class, State, Function and ScriptStruct export of a package without the engine, decodes its bytecode
token by token, and reads the fields behind it to the last byte of the export.  A struct "decodes" when the token
walk ends exactly at the stored script size and the trailing fields end exactly at the export's end.

  ucode.py census [--vsize N] PATH...     decode everything under the paths; totals, failures by token
  ucode.py dis    [--vsize N] FILE [Name] listing of one object's script (Name: full path or a suffix), or all
  ucode.py props  FILE                    property chain of every class, struct, state and function
  ucode.py layout FILE                    the same in the form 'make -dumplayout' logs (see layout-diff.py)
  ucode.py natives FILE                   native functions: index, flags, owner, name
  ucode.py diff   FILE_A FILE_B           compare the bytecode of two builds of a package, struct by struct

--vsize is the width of a variable size in the bytecode: 1 in the UT3 branch (default), 2 in Epic's main line.
"""
import struct, sys, os, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import upk

EX = {
    0x00: 'LocalVariable', 0x01: 'InstanceVariable', 0x02: 'DefaultVariable', 0x04: 'Return', 0x05: 'Switch',
    0x06: 'Jump', 0x07: 'JumpIfNot', 0x08: 'Stop', 0x09: 'Assert', 0x0A: 'Case', 0x0B: 'Nothing', 0x0C: 'LabelTable',
    0x0D: 'GotoLabel', 0x0E: 'EatReturnValue', 0x0F: 'Let', 0x10: 'DynArrayElement', 0x11: 'New',
    0x12: 'ClassContext', 0x13: 'MetaCast', 0x14: 'LetBool', 0x15: 'EndParmValue', 0x16: 'EndFunctionParms',
    0x17: 'Self', 0x18: 'Skip', 0x19: 'Context', 0x1A: 'ArrayElement', 0x1B: 'VirtualFunction',
    0x1C: 'FinalFunction', 0x1D: 'IntConst', 0x1E: 'FloatConst', 0x1F: 'StringConst', 0x20: 'ObjectConst',
    0x21: 'NameConst', 0x22: 'RotationConst', 0x23: 'VectorConst', 0x24: 'ByteConst', 0x25: 'IntZero',
    0x26: 'IntOne', 0x27: 'True', 0x28: 'False', 0x29: 'NativeParm', 0x2A: 'NoObject', 0x2C: 'IntConstByte',
    0x2D: 'BoolVariable', 0x2E: 'DynamicCast', 0x2F: 'Iterator', 0x30: 'IteratorPop', 0x31: 'IteratorNext',
    0x32: 'StructCmpEq', 0x33: 'StructCmpNe', 0x34: 'UnicodeStringConst', 0x35: 'StructMember',
    0x36: 'DynArrayLength', 0x37: 'GlobalFunction', 0x38: 'PrimitiveCast', 0x39: 'DynArrayInsert',
    0x3A: 'ReturnNothing', 0x3B: 'EqualEqual_DelDel', 0x3C: 'NotEqual_DelDel', 0x3D: 'EqualEqual_DelFunc',
    0x3E: 'NotEqual_DelFunc', 0x3F: 'EmptyDelegate', 0x40: 'DynArrayRemove', 0x41: 'DebugInfo',
    0x42: 'DelegateFunction', 0x43: 'DelegateProperty', 0x44: 'LetDelegate', 0x45: 'Conditional',
    0x46: 'DynArrayFind', 0x47: 'DynArrayFindStruct', 0x48: 'LocalOutVariable', 0x49: 'DefaultParmValue',
    0x4A: 'EmptyParmValue', 0x4B: 'InstanceDelegate', 0x51: 'InterfaceContext', 0x52: 'InterfaceCast',
    0x53: 'EndOfScript', 0x54: 'DynArrayAdd', 0x55: 'DynArrayAddItem', 0x56: 'DynArrayRemoveItem',
    0x57: 'DynArrayInsertItem', 0x58: 'DynArrayIterator',
}
EX_ExtendedNative, EX_FirstNative = 0x60, 0x70
N = {v: k for k, v in EX.items()}
FUNC_Net, FUNC_Native = 0x40, 0x400
CPF_Net = 0x20
STRUCT_CLASSES = ('Class', 'State', 'Function', 'ScriptStruct')

class BadToken(Exception):
    def __init__(self, tok, pos): Exception.__init__(self, f'bad token {tok:02x} at {pos}'); self.tok = tok

class Dis:
    """One walk over a script.  out: list of (offset, depth, text)."""
    def __init__(self, pk, code, vsize=1, listing=False):
        self.pk, self.c, self.i, self.vs, self.out, self.depth, self.listing = pk, code, 0, vsize, [], 0, listing
        self.unaligned_labels = 0; self.no_lines = False

    def u8(self): v = self.c[self.i]; self.i += 1; return v
    def u16(self): v, = struct.unpack_from('<H', self.c, self.i); self.i += 2; return v
    def i32(self): v, = struct.unpack_from('<i', self.c, self.i); self.i += 4; return v
    def f32(self): v, = struct.unpack_from('<f', self.c, self.i); self.i += 4; return v
    def vsz(self): return self.u8() if self.vs == 1 else self.u16()
    def obj(self):
        idx = self.i32()
        if not self.listing: return idx
        try: return self.pk.full_name(idx) if idx else 'None'
        except IndexError: return f'<obj {idx}>'
    def name(self):
        idx, num = self.i32(), self.i32()
        if not 0 <= idx < len(self.pk.names): raise ValueError(f'name index {idx} at {self.i - 8}')
        n = self.pk.names[idx]
        return n if num == 0 else f'{n}_{num - 1}'

    def emit(self, at, text):
        if self.listing: self.out.append((at, self.depth, text))

    def debug_info(self):
        # the debugger's optional record after a call: present when the next token is DebugInfo with version 100
        if self.i < len(self.c) and self.c[self.i] == N['DebugInfo'] and self.i + 5 <= len(self.c) \
           and struct.unpack_from('<i', self.c, self.i + 1)[0] == 100:
            self.expr()

    def parms(self):
        while self.expr() != N['EndFunctionParms']: pass
        self.debug_info()

    def expr(self):
        at = self.i; t = self.u8(); e = self.expr
        self.depth += 1
        try:
            if t >= EX_FirstNative:
                self.emit(at, f'Native {t}'); self.parms()
            elif t >= EX_ExtendedNative:
                n = ((t - EX_ExtendedNative) << 8) | self.u8()
                self.emit(at, f'Native {n}'); self.parms()
            elif t not in EX:
                raise BadToken(t, at)
            else:
                nm = EX[t]
                if nm == 'PrimitiveCast': self.emit(at, f'{nm} {self.u8():#x}'); e()
                elif nm in ('InterfaceCast', 'MetaCast', 'DynamicCast'): self.emit(at, f'{nm} {self.obj()}'); e()
                elif nm in ('Let', 'LetBool', 'LetDelegate', 'ArrayElement', 'DynArrayElement', 'DynArrayAdd'):
                    self.emit(at, nm); e(); e()
                elif nm == 'Jump': self.emit(at, f'{nm} ->{self.u16()}')
                elif nm in ('LocalVariable', 'InstanceVariable', 'DefaultVariable', 'LocalOutVariable',
                            'ReturnNothing', 'EatReturnValue', 'NativeParm', 'ObjectConst'):
                    self.emit(at, f'{nm} {self.obj()}')
                elif nm == 'DebugInfo':
                    self.emit(at, f'{nm} v{self.i32()} line {self.i32()} pos {self.i32()} op {self.u8()}')
                elif nm in ('BoolVariable', 'InterfaceContext', 'Return', 'DynArrayLength', 'GotoLabel'):
                    self.emit(at, nm); e()
                elif nm in ('Nothing', 'EndOfScript', 'EndFunctionParms', 'EmptyParmValue', 'IntZero', 'IntOne',
                            'True', 'False', 'NoObject', 'EmptyDelegate', 'Self', 'IteratorPop', 'Stop',
                            'IteratorNext', 'EndParmValue'):
                    self.emit(at, nm)
                elif nm == 'FinalFunction': self.emit(at, f'{nm} {self.obj()}'); self.parms()
                elif nm in ('VirtualFunction', 'GlobalFunction'): self.emit(at, f'{nm} {self.name()}'); self.parms()
                elif nm == 'DelegateFunction':
                    self.emit(at, f'{nm} local={self.u8()} {self.obj()} {self.name()}'); self.parms()
                elif nm in ('ClassContext', 'Context'):
                    self.emit(at, nm); e()
                    self.emit(self.i, f'  skip {self.u16()} size {self.vsz()}'); e()
                elif nm == 'DynArrayIterator':
                    self.emit(at, nm); e(); e(); self.emit(self.i, f'  index {self.u8()}'); e()
                    self.emit(self.i, f'  ->{self.u16()}')
                elif nm in ('DynArrayInsert', 'DynArrayRemove'): self.emit(at, nm); e(); e(); e()
                elif nm in ('DynArrayAddItem', 'DynArrayRemoveItem', 'DynArrayFind'):
                    self.emit(at, nm); e(); self.emit(self.i, f'  skip {self.u16()}'); e()
                elif nm in ('DynArrayInsertItem', 'DynArrayFindStruct'):
                    self.emit(at, nm); e(); self.emit(self.i, f'  skip {self.u16()}'); e(); e()
                elif nm == 'Conditional':
                    self.emit(at, nm); e(); self.emit(self.i, f'  skip {self.u16()}'); e()
                    self.emit(self.i, f'  skip {self.u16()}'); e()
                elif nm == 'New': self.emit(at, nm); e(); e(); e(); e()
                elif nm == 'IntConst': self.emit(at, f'{nm} {self.i32()}')
                elif nm == 'FloatConst': self.emit(at, f'{nm} {self.f32()!r}')
                elif nm == 'StringConst':
                    j = self.c.index(b'\0', self.i); s = self.c[self.i:j]; self.i = j + 1
                    self.emit(at, f'{nm} {s.decode("latin1")!r}')
                elif nm == 'UnicodeStringConst':
                    j = self.i
                    while self.c[j:j + 2] != b'\0\0':
                        j += 2
                        if j > len(self.c): raise ValueError('unterminated string')
                    s = self.c[self.i:j]; self.i = j + 2
                    self.emit(at, f'{nm} {s.decode("utf-16le")!r}')
                elif nm in ('NameConst', 'DelegateProperty', 'InstanceDelegate'): self.emit(at, f'{nm} {self.name()}')
                elif nm == 'RotationConst': self.emit(at, f'{nm} {self.i32()},{self.i32()},{self.i32()}')
                elif nm == 'VectorConst': self.emit(at, f'{nm} {self.f32()!r},{self.f32()!r},{self.f32()!r}')
                elif nm in ('ByteConst', 'IntConstByte'): self.emit(at, f'{nm} {self.u8()}')
                elif nm == 'JumpIfNot': self.emit(at, f'{nm} ->{self.u16()}'); e()
                elif nm == 'Iterator': self.emit(at, nm); e(); self.emit(self.i, f'  ->{self.u16()}')
                elif nm == 'Switch': self.emit(at, f'{nm} size {self.vsz()}'); e()
                elif nm == 'Assert':
                    line = self.u16(); self.emit(at, f'{nm} debug {self.u8()}' if self.no_lines else f'{nm} line {line} debug {self.u8()}'); e()
                elif nm == 'Case':
                    w = self.u16(); self.emit(at, f'{nm} ->{w}')
                    if w != 0xFFFF: e()
                elif nm == 'LabelTable':
                    self.unaligned_labels += at & 3 != 0
                    self.emit(at, nm)
                    while True:
                        n = self.name(); off = self.i32(); self.emit(self.i - 12, f'  {n} ->{off}')
                        if n == 'None': break
                elif nm == 'Skip': self.emit(at, f'{nm} {self.u16()}'); e()
                elif nm == 'DefaultParmValue':
                    self.emit(at, f'{nm} size {self.u16()}'); self.debug_info(); e(); self.debug_info()
                    end = self.u8()
                    if end != N['EndParmValue']: raise ValueError(f'default value not closed at {self.i - 1}')
                elif nm in ('StructCmpEq', 'StructCmpNe'): self.emit(at, f'{nm} {self.obj()}'); e(); e()
                elif nm == 'StructMember':
                    self.emit(at, f'{nm} {self.obj()} of {self.obj()} copy={self.u8()} modify={self.u8()}'); e()
                elif nm in ('EqualEqual_DelDel', 'NotEqual_DelDel', 'EqualEqual_DelFunc', 'NotEqual_DelFunc'):
                    self.emit(at, nm); self.parms()
                else:
                    raise BadToken(t, at)
        finally:
            self.depth -= 1
        return t

    def run(self):
        while self.i < len(self.c): self.expr()
        if self.i != len(self.c): raise ValueError(f'walked {self.i} of {len(self.c)} bytes')
        return self.out

class Field:
    """A Class, State, Function or ScriptStruct export read to its last byte."""
    def __init__(self, pk, index, vsize=1, listing=False):
        self.pk, self.index = pk, index
        e = pk.exports[index - 1]; self.cls = pk.class_of(e); self.export = e
        r = upk.R(pk.image, e['off']); end = e['off'] + e['size']
        self.net_index = r.i()
        if self.cls != 'Class':
            self.tags = self._skip_tags(r)
        self.super, self.next = r.i(), r.i()
        self.script_text, self.children, self.cpp_text, self.line, self.text_pos = (r.i() for _ in range(5))
        size = r.i()
        if size < 0 or r.o + size > end: raise ValueError(f'script size {size}')
        self.code = pk.image[r.o:r.o + size]; r.o += size
        d = Dis(pk, self.code, vsize, listing); d.no_lines = listing == 'nolines'
        self.listing = d.run(); self.unaligned_labels = d.unaligned_labels
        fname = lambda: self._name(r)
        if self.cls == 'Function':
            self.inative, self.precedence, self.flags = struct.unpack_from('<HBI', pk.image, r.o); r.o += 7
            self.rep_offset = None
            if self.flags & FUNC_Net: self.rep_offset, = struct.unpack_from('<H', pk.image, r.o); r.o += 2
            self.friendly = fname()
        elif self.cls == 'ScriptStruct':
            self.flags = r.u(); self.tags = self._skip_tags(r)
        else:
            self.probe, self.ignore = r.q(), r.q()
            self.label_table, self.state_flags = struct.unpack_from('<HI', pk.image, r.o); r.o += 6
            self.funcmap = [(fname(), r.i()) for _ in range(r.i())]
            if self.cls == 'Class':
                self.flags = r.u(); self.platform_flags = r.raw(1)[0]; self.within = r.i(); self.config = fname()
                self.hide = [fname() for _ in range(r.i())]
                self.components = [(fname(), r.i()) for _ in range(r.i())]
                self.interfaces = [(r.i(), r.i()) for _ in range(r.i())]
                self.auto_expand = [fname() for _ in range(r.i())]
                self.cdo = r.i()
        self.rest = end - r.o
        if self.rest: raise ValueError(f'{self.rest} bytes left after the fields')

    def _name(self, r):
        idx, num = r.i(), r.i()
        if not 0 <= idx < len(self.pk.names): raise ValueError(f'name index {idx} at {r.o - 8}')
        n = self.pk.names[idx]
        return n if num == 0 else f'{n}_{num - 1}'

    def _skip_tags(self, r):
        # tagged properties: Name, Type, Size, ArrayIndex, then per-type extras and the value
        n = 0
        while True:
            name = self._name(r)
            if name == 'None': return n
            typ = self._name(r); size = r.i(); r.i(); n += 1
            if typ == 'StructProperty': self._name(r)
            elif typ == 'BoolProperty': r.o += 4
            elif typ == 'ByteProperty' and self.pk.ver >= 633: self._name(r)
            r.o += size

def struct_exports(pk):
    return [i + 1 for i, e in enumerate(pk.exports) if pk.class_of(e) in STRUCT_CLASSES]

def packages(paths):
    for p in paths:
        if os.path.isdir(p):
            for d, _, fs in sorted(os.walk(p)):
                for f in sorted(fs):
                    if f.lower().endswith(('.u', '.upk', '.ut3')): yield os.path.join(d, f)
        else: yield p

def census(paths, vsize):
    tot = collections.Counter(); bad = collections.Counter(); engines = collections.Counter(); shown = 0
    for path in packages(paths):
        try: pk = upk.Package(path)
        except Exception as ex:
            print(f'{path}: cannot open: {ex}'); tot['unreadable'] += 1; continue
        idxs = struct_exports(pk)
        if not idxs: continue
        tot['packages'] += 1; engines[pk.engine] += 1
        for i in idxs:
            tot['structs'] += 1
            try:
                f = Field(pk, i, vsize); tot['bytes'] += len(f.code)
                if f.code: tot['with code'] += 1
                tot['unaligned'] += f.unaligned_labels
            except Exception as ex:
                tot['failed'] += 1
                bad[f'token {ex.tok:02x}' if isinstance(ex, BadToken) else type(ex).__name__] += 1
                if shown < 12: shown += 1; print(f'FAIL {path}: {pk.full_name(i)}: {ex}')
    print(f"packages with script: {tot['packages']}  structs: {tot['structs']}  with code: {tot['with code']}  "
          f"code bytes: {tot['bytes']}  label tables off a 4-byte boundary: {tot['unaligned']}  failed: {tot['failed']}  unreadable packages: {tot['unreadable']}")
    print('saved by engine: ' + ', '.join(f'{k}:{v}' for k, v in sorted(engines.items())))
    if bad: print('failures: ' + ', '.join(f'{k}:{v}' for k, v in bad.most_common()))
    return 1 if tot['failed'] or tot['unreadable'] else 0

PROP_EXTRA = {'ByteProperty': 1, 'ObjectProperty': 1, 'ComponentProperty': 1, 'ClassProperty': 2,
              'InterfaceProperty': 1, 'ArrayProperty': 1, 'MapProperty': 2, 'StructProperty': 1,
              'DelegateProperty': 2}

def read_property(pk, index):
    e = pk.exports[index - 1]; cls = pk.class_of(e)
    r = upk.R(pk.image, e['off']); r.i()
    idx, num = r.i(), r.i()
    if pk.names[idx] != 'None': raise ValueError('property with tagged values')
    sup, nxt = r.i(), r.i()
    dim = r.i(); flags = r.q(); cat = pk.names[r.i()]; r.i(); enum = r.i()
    rep = None
    if flags & CPF_Net: rep, = struct.unpack_from('<H', pk.image, r.o); r.o += 2
    refs = [r.i() for _ in range(PROP_EXTRA.get(cls, 0))]
    left = e['off'] + e['size'] - r.o
    if left: raise ValueError(f'{cls} {pk.full_name(index)}: {left} bytes left')
    return dict(cls=cls, next=nxt, dim=dim, flags=flags, category=cat, rep=rep,
                refs=[pk.full_name(x) if x else 'None' for x in refs], name=e['name'])

def children(pk, f):
    """The Children chain of a struct: (export index, class name)."""
    i = f.children
    while i > 0:
        e = pk.exports[i - 1]; cls = pk.class_of(e); yield i, cls
        r = upk.R(pk.image, e['off']); r.i()
        if cls != 'Class':
            idx, num = r.i(), r.i()
            if pk.names[idx] != 'None': raise ValueError(f'{pk.full_name(i)} has tagged values')
        r.i(); i = r.i()

def props(path):
    pk = upk.Package(path)
    for i in struct_exports(pk):
        f = Field(pk, i)
        sup = pk.full_name(f.super) if f.super else '-'
        print(f'{f.cls} {pk.full_name(i)} : {sup}')
        for c, cls in children(pk, f):
            if cls.endswith('Property'):
                p = read_property(pk, c)
                t = cls[:-8] + (f"<{','.join(p['refs'])}>" if p['refs'] else '')
                print(f"  {p['name']} {t} dim={p['dim']} flags={p['flags']:#x}")

def layout(path):
    """The lines make -dumplayout logs, for a package on disk: 'S class path' then 'P name class dim flags'."""
    pk = upk.Package(path)
    for i in struct_exports(pk):
        f = Field(pk, i)
        print(f'S {f.cls} {pk.full_name(i)}')
        for c, cls in children(pk, f):
            if cls.endswith('Property'):
                p = read_property(pk, c)
                print(f"P {p['name']} {cls} {p['dim']} {p['flags']:016X}")

def code_diff(path_a, path_b, show=10):
    """Compare the bytecode of two builds of a package struct by struct, as listings with object and name
    references resolved (so differing table indices do not matter)."""
    def load(path):
        pk = upk.Package(path); out = {}
        for i in struct_exports(pk):
            try: f = Field(pk, i, listing='nolines')        # an assert's source line is not compared
            except Exception as ex: out[pk.full_name(i).lower()] = ('ERR', str(ex), 0); continue
            text = '\n'.join(f'{"  " * (d - 1)}{t}' for _, d, t in f.listing)
            flags = getattr(f, 'flags', 0) if f.cls == 'Function' else 0
            out[pk.full_name(i).lower()] = (text, pk.full_name(i), flags)
        return out
    a, b = load(path_a), load(path_b)
    same = differ = 0; flagdiff = 0; shown = 0
    for k in sorted(a):
        if k not in b: continue
        if a[k][0].lower() == b[k][0].lower(): same += 1    # names differ in case between builds: not a difference
        else:
            differ += 1
            if shown < show:
                shown += 1; la, lb = a[k][0].split('\n'), b[k][0].split('\n')
                i = next((i for i in range(min(len(la), len(lb))) if la[i].lower() != lb[i].lower()), min(len(la), len(lb)))
                print(f'DIFF {a[k][1]}: line {i}: {la[i].strip() if i < len(la) else "<end>"!r} | {lb[i].strip() if i < len(lb) else "<end>"!r}')
        if a[k][2] != b[k][2]: flagdiff += 1
    print(f'structs: {len(a)} / {len(b)}; in both: {same + differ}; same code: {same}; different: {differ}; '
          f'only first: {sum(1 for k in a if k not in b)}; only second: {sum(1 for k in b if k not in a)}; function flags differ: {flagdiff}')
    return 1 if differ else 0

def natives(path):
    pk = upk.Package(path)
    for i in struct_exports(pk):
        if pk.class_of(pk.exports[i - 1]) != 'Function': continue
        f = Field(pk, i)
        if f.flags & FUNC_Native: print(f'{f.inative}\t{f.flags:#010x}\t{pk.full_name(i)}')

def main(argv):
    vsize = 1
    if '--vsize' in argv:
        k = argv.index('--vsize'); vsize = int(argv[k + 1]); del argv[k:k + 2]
    cmd, args = argv[0], argv[1:]
    if cmd == 'census': return census(args, vsize)
    if cmd == 'props': return props(args[0])
    if cmd == 'layout': return layout(args[0])
    if cmd == 'diff': return code_diff(args[0], args[1])
    if cmd == 'natives': return natives(args[0])
    if cmd == 'dis':
        pk = upk.Package(args[0]); want = args[1] if len(args) > 1 else None
        for i in struct_exports(pk):
            full = pk.full_name(i)
            if want and not (full == want or full.endswith('.' + want)): continue
            f = Field(pk, i, vsize, listing=True)
            if not f.code: continue
            print(f'== {f.cls} {full} ({len(f.code)} bytes)')
            for at, depth, text in f.listing: print(f'{at:5d} {"  " * (depth - 1)}{text}')
        return 0
    print(__doc__); return 2

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
