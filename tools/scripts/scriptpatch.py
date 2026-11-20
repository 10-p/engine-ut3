#!/usr/bin/env python3
"""Makes a script patch: what a set of script changes alters in a package, in the form the engine applies to the
shipped package in memory when it loads it (Core's script patcher: ULinkerLoad::IntegrateScriptPatches).

  scriptpatch.py make --package UTGame --shipped <dir> --base <dir> --patched <dir> --out <file> [--sets a,b]
  scriptpatch.py show <file>

  --shipped   the folder of the game's own (cooked) script packages: the ones a patch is applied to
  --base      script packages compiled from the script tree as it is
  --patched   script packages compiled from the script tree with the patch sets applied (patches/README.md)

Base and patched are compiles of one compiler, so what differs between them is what the sets changed. Each changed
thing is written as the patched compile has it, with every name and object reference turned into the shipped
package's own index for that name or object (found by name and path; a name or an object of another package that
the shipped package does not know is added to the patch and gets the index after the shipped ones).

What a patch can hold: the bytecode of a function or state that both compiles have (with the same parameters and
locals), the default properties of a class (the whole class default object), and the names of an enum. A set that
adds a function, a variable or a class needs more than that and is refused, as is anything else this tool cannot
express; nothing is written then.

Checks before a patch is written: every function the base compile and the shipped package agree on must come out
with the shipped function's every name and object index when its base bytecode is turned into the shipped
package's indices (the proof that the index translation is right); and the default properties a patch replaces must read the same in the base
compile and in the shipped package, since the patch replaces all of them.
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dev'))
import upk, ucode

MAGIC, VERSION = b'U3SP', 1
STRUCT_Immutable = 0x20
CPF_Localized = 0x8000


class Refused(Exception):
    """The sets change something a patch cannot hold."""


def fstr(s):
    b = s.encode('utf-8')
    return struct.pack('<i', len(b)) + b


class Tree:
    """A folder of script packages, opened as they are asked for."""
    def __init__(self, folder):
        self.folder, self.open = folder, {}

    def package(self, name):
        key = name.lower()
        if key not in self.open:
            path = next((os.path.join(self.folder, f) for f in os.listdir(self.folder)
                         if f.lower() == key + '.u'), None)
            if not path:
                raise Refused(f'no package {name}.u in {self.folder}')
            pk = upk.Package(path)
            pk.by_path = {pk.full_name(i + 1).lower(): i + 1 for i in range(len(pk.exports))}
            pk.package_name = name
            self.open[key] = pk
        return self.open[key]

    def resolve(self, pk, index):
        """An object reference of a package as (package, export index): followed into the package that holds it."""
        if index > 0:
            return pk, index
        path = pk.full_name(index)
        top, _, rest = path.partition('.')
        other = self.package(top)
        if rest.lower() not in other.by_path:
            raise Refused(f'{path}: not in {top}.u')
        return other, other.by_path[rest.lower()]


class Translator:
    """Names and object references of a compiled package as the shipped package's indices."""
    def __init__(self, compiled, shipped):
        self.c, self.s = compiled, shipped
        self.names = {n.lower(): i for i, n in reversed(list(enumerate(shipped.names)))}
        self.exports = {}
        for i in range(len(shipped.exports) - 1, -1, -1):
            self.exports[shipped.full_name(i + 1).lower()] = i + 1
        self.imports = {}
        for i in range(len(shipped.imports) - 1, -1, -1):
            self.imports[shipped.full_name(-(i + 1)).lower()] = -(i + 1)
        self.new_names, self.new_imports = [], []
        self.own = shipped.package_name.lower() + '.'

    def name(self, index):
        n = self.c.names[index]
        key = n.lower()
        if key not in self.names:
            self.names[key] = len(self.s.names) + len(self.new_names)
            self.new_names.append(n)
        return self.names[key]

    def obj(self, index):
        if index == 0:
            return 0
        path = self.c.full_name(index).lower()
        if index > 0:
            # one of the package's own objects
            if path not in self.exports:
                raise Refused(f'{self.c.full_name(index)}: the shipped package has no such object (a patch cannot add one)')
            return self.exports[path]
        # an object of another package: one the shipped package imports, or one cooked into it, or a new import
        if path in self.imports:
            return self.imports[path]
        if path in self.exports:
            return self.exports[path]
        imp = self.c.imports[-index - 1]
        outer = self.obj(imp['outer']) if imp['outer'] else 0
        self.new_imports.append(dict(name=imp['name'], class_name=imp['class_name'], class_package=imp['class_package'], outer=outer))
        self.imports[path] = -(len(self.s.imports) + len(self.new_imports))
        return self.imports[path]

    def fname(self, r, out, text=None):
        """An FName of the compiled package's data, written with the shipped package's index; returns the name."""
        index, number = r.i(), r.i()
        out += struct.pack('<ii', self.name(index), number)
        n = self.c.names[index]
        return n if number == 0 else f'{n}_{number - 1}'

    def ref(self, r, out):
        index = r.i()
        out += struct.pack('<i', self.obj(index))
        return self.c.full_name(index) if index else 'None'


class Remap(ucode.Dis):
    """A walk over a script that writes it again with the shipped package's indices."""
    def __init__(self, pk, code, translator):
        ucode.Dis.__init__(self, pk, code, 1, False)
        self.t, self.result = translator, bytearray(code)

    def obj(self):
        at = self.i
        index = self.i32()
        struct.pack_into('<i', self.result, at, self.t.obj(index))
        return index

    def name(self):
        at = self.i
        n = ucode.Dis.name(self)
        index, = struct.unpack_from('<i', self.c, at)
        struct.pack_into('<i', self.result, at, self.t.name(index))
        return n


class Operands(ucode.Dis):
    """A walk over a script that notes every name and object reference: (offset, kind, index)."""
    def __init__(self, pk, code):
        ucode.Dis.__init__(self, pk, code, 1, False)
        self.found = []

    def obj(self):
        at = self.i
        index = self.i32()
        self.found.append((at, 'object', index))
        return index

    def name(self):
        at = self.i
        n = ucode.Dis.name(self)
        self.found.append((at, 'name', struct.unpack_from('<i', self.c, at)[0]))
        return n


def operands(pk, code):
    walk = Operands(pk, code); walk.run()
    return walk.found


def listing(pk, index):
    """A struct's script as text with names and objects by name, and what else of it a patch does not carry."""
    f = ucode.Field(pk, index, listing='nolines')
    text = '\n'.join(f'{"  " * (d - 1)}{t}' for _, d, t in f.listing).lower()
    kids = []
    for c, cls in ucode.children(pk, f):
        if cls.endswith('Property'):
            p = ucode.read_property(pk, c)
            kids.append((p['name'].lower(), cls, p['dim'], p['flags'], tuple(x.lower() for x in p['refs'])))
        else:
            kids.append((pk.exports[c - 1]['name'].lower(), cls))
    rest = (getattr(f, 'flags', None), getattr(f, 'inative', None), tuple(kids))
    return f, text, rest


class Properties:
    """Tagged properties of the compiled package, read with the property definitions of the compiled tree and
    written with the shipped package's indices; also as text, for comparing two packages' values."""
    def __init__(self, tree, pk, translator):
        self.tree, self.pk, self.t = tree, pk, translator
        self.fields = {}

    def field(self, pk, index):
        key = (id(pk), index)
        if key not in self.fields:
            self.fields[key] = ucode.Field(pk, index)
        return self.fields[key]

    def chain(self, pk, index):
        """A struct's properties, its parents' first: (package, property export index, definition)."""
        f = self.field(pk, index)
        out = []
        if f.super:
            out += self.chain(*self.tree.resolve(pk, f.super))
        for c, cls in ucode.children(pk, f):
            if cls.endswith('Property'):
                out.append((pk, c, ucode.read_property(pk, c)))
        return out

    def find(self, pk, index, name):
        for dpk, c, p in self.chain(pk, index):
            if p['name'].lower() == name.lower():
                return dpk, c, p
        raise Refused(f'{pk.full_name(index)} has no property {name}')

    def tagged(self, r, pk, index, out, text, indent):
        """The tagged properties of an object or struct value whose type is (pk, index)."""
        while True:
            name = self.t.fname(r, out)
            if name == 'None':
                return
            typ = self.t.fname(r, out)
            size, array_index = r.i(), r.i()
            at = len(out)
            out += struct.pack('<ii', 0, array_index)
            if typ == 'StructProperty':
                self.t.fname(r, out)
            label = name if array_index == 0 else f'{name}[{array_index}]'
            if typ == 'BoolProperty':
                value = r.i()
                out += struct.pack('<i', value)
                text.append(f'{indent}{label} = {bool(value)}')
                continue
            dpk, c, p = self.find(pk, index, name)
            if p['cls'] != typ:
                raise Refused(f'{pk.full_name(index)}.{name}: saved as {typ}, declared {p["cls"]}')
            start, begin = r.o, len(out)
            self.item(r, dpk, c, p, out, text, indent, label)
            if r.o != start + size:
                raise Refused(f'{pk.full_name(index)}.{name}: read {r.o - start} of {size} bytes')
            struct.pack_into('<i', out, at, len(out) - begin)

    def item(self, r, dpk, c, p, out, text, indent, label):
        """One value of the property (dpk, c)."""
        if p['flags'] & CPF_Localized:
            # What a package holds of a localized property is replaced from the localization files when it is loaded
            # (a cooked package holds the cooking language's text): its value is carried, and not compared.
            self.value(r, dpk, c, p, out, [], indent, label)
            text.append(f'{indent}{label} = <localized>')
        else:
            self.value(r, dpk, c, p, out, text, indent, label)

    def value(self, r, dpk, c, p, out, text, indent, label):
        cls = p['cls']
        e = dpk.exports[c - 1]
        refs = self.raw_refs(dpk, c)
        if cls in ('IntProperty', 'FloatProperty'):
            b = r.raw(4); out += b
            text.append(f'{indent}{label} = {struct.unpack("<i" if cls == "IntProperty" else "<f", b)[0]!r}')
        elif cls == 'ByteProperty':
            if refs[0]:
                # a byte of an enum is saved as the value's name
                text.append(f'{indent}{label} = {self.t.fname(r, out).lower()}')
            else:
                b = r.raw(1); out += b
                text.append(f'{indent}{label} = {b[0]}')
        elif cls == 'BoolProperty':
            # (an element of an array or a member of a struct saved whole; a tagged one is in its tag)
            b = r.raw(1); out += b
            text.append(f'{indent}{label} = {bool(b[0])}')
        elif cls == 'NameProperty':
            text.append(f'{indent}{label} = {self.t.fname(r, out).lower()!r}')
        elif cls in ('ObjectProperty', 'ClassProperty', 'ComponentProperty', 'InterfaceProperty'):
            text.append(f'{indent}{label} = {self.t.ref(r, out).lower()}')
        elif cls == 'StrProperty':
            start = r.o
            s = r.fstr(); out += r.d[start:r.o]
            text.append(f'{indent}{label} = {s!r}')
        elif cls == 'DelegateProperty':
            o = self.t.ref(r, out); n = self.t.fname(r, out)
            text.append(f'{indent}{label} = {o.lower()}.{n.lower()}')
        elif cls == 'StructProperty':
            spk, sidx = self.tree.resolve(dpk, refs[0])
            text.append(f'{indent}{label} =')
            if self.field(spk, sidx).flags & STRUCT_Immutable:
                for mpk, mc, mp in self.chain(spk, sidx):
                    for element in range(mp['dim']):
                        self.item(r, mpk, mc, mp, out, text, indent + '  ', mp['name'] if mp['dim'] == 1 else f'{mp["name"]}[{element}]')
            else:
                self.tagged(r, spk, sidx, out, text, indent + '  ')
        elif cls == 'ArrayProperty':
            count = r.i(); out += struct.pack('<i', count)
            ipk, ic = self.tree.resolve(dpk, refs[0])
            ip = ucode.read_property(ipk, ic)
            text.append(f'{indent}{label} = {count} elements')
            for element in range(count):
                self.item(r, ipk, ic, ip, out, text, indent + '  ', f'[{element}]')
        else:
            raise Refused(f'{dpk.full_name(c)}: a {cls} is not something this tool can carry')

    def raw_refs(self, pk, index):
        """The object references at the end of a property's export (inner property, struct, class, enum), as indices."""
        e = pk.exports[index - 1]
        n = ucode.PROP_EXTRA.get(pk.class_of(e), 0)
        end = e['off'] + e['size']
        return list(struct.unpack_from(f'<{n}i', pk.image, end - 4 * n)) if n else []

    def default_object(self, cdo_index):
        """A class default object of the compiled package: (data in the shipped package's indices, its text)."""
        e = self.pk.exports[cdo_index - 1]
        cpk, cidx = self.tree.resolve(self.pk, e['cls'])
        r = upk.R(self.pk.image, e['off'])
        out, text = bytearray(), []
        out += struct.pack('<i', r.i())            # the net index
        self.tagged(r, cpk, cidx, out, text, '')
        if r.o != e['off'] + e['size']:
            raise Refused(f'{self.pk.full_name(cdo_index)}: {e["off"] + e["size"] - r.o} bytes after its properties (a component template?)')
        return bytes(out), text


def comparable(text):
    """A default object's text without what a cooked package holds of the localization files: the cooker saved the
    object after the localized text was read in, which also gives an array of structs the elements the
    localization file names, with nothing but that text in them. Such trailing elements are left out, as the game
    makes them again when it reads the localization."""
    def empty(line):
        value = line.split(' = ', 1)[1] if ' = ' in line else ''
        return line.rstrip().endswith('=') or value in ('<localized>', '0', '0.0', "'none'", 'none', 'False', '0 elements', "''")
    out = list(text)
    i = 0
    while i < len(out):
        line = out[i]
        if line.rstrip().endswith(' elements') and ' = ' in line:
            depth = len(line) - len(line.lstrip())
            # the element blocks of this array: lines indented deeper, each block starting at depth + 2
            j = i + 1
            blocks = []
            while j < len(out) and len(out[j]) - len(out[j].lstrip()) > depth:
                if len(out[j]) - len(out[j].lstrip()) == depth + 2 and out[j].lstrip().startswith('['):
                    blocks.append([j, j + 1])
                elif blocks:
                    blocks[-1][1] = j + 1
                j += 1
            removed = 0
            while blocks and blocks[-1][1] - blocks[-1][0] > 1 and all(empty(l) for l in out[blocks[-1][0] + 1:blocks[-1][1]]):
                start, end = blocks.pop()
                del out[start:end]; removed += 1
            if removed:
                head, count = line.rsplit(' = ', 1)
                out[i] = f'{head} = {int(count.split()[0]) - removed} elements'
        i += 1
    return out


def enum_names(pk, index):
    """The names of an enum export: net index, no properties, super and next field, then the names."""
    e = pk.exports[index - 1]
    r = upk.R(pk.image, e['off'])
    r.i()
    if pk.names[r.i()] != 'None': raise Refused(f'{pk.full_name(index)}: an enum with properties')
    r.i(); r.i(); r.i()
    names = []
    for _ in range(r.i()):
        i, n = r.i(), r.i()
        names.append(pk.names[i] if n == 0 else f'{pk.names[i]}_{n - 1}')
    if r.o != e['off'] + e['size']: raise Refused(f'{pk.full_name(index)}: not read to its end')
    return names


def export_path_name(pk, index):
    """ULinker::GetExportPathName for one of the package's own objects: a ':' after a top-level object that is not
    a package, '.' elsewhere."""
    result = ''
    while index:
        e = pk.exports[index - 1]
        if result:
            outer_is_package = e['outer'] == 0 or pk.class_of(pk.exports[e['outer'] - 1]) == 'Package'
            result = (':' if outer_is_package and pk.class_of(e) != 'Package' else '.') + result
        result = e['name'] + result
        index = e['outer']
    return pk.package_name + '.' + result


def make(args):
    shipped_tree, base_tree, patched_tree = Tree(args.shipped), Tree(args.base), Tree(args.patched)
    S, B, P = (t.package(args.package) for t in (shipped_tree, base_tree, patched_tree))
    log = lambda s: print(s, flush=True)

    # The proof of the translation: every function base and shipped agree on, from base's bytes to shipped's.
    proof = Translator(B, S)
    same = differ = wrong = absent = 0
    structs = {}
    for i in ucode.struct_exports(B):
        path = B.full_name(i).lower()
        structs[path] = i
        if path not in S.by_path:
            absent += 1; continue
        try:
            fb, tb, rb = listing(B, i); fs, ts, rs = listing(S, S.by_path[path])
        except Exception as ex:
            raise Refused(f'{B.full_name(i)}: {ex}')
        if tb != ts:
            differ += 1; continue
        same += 1
        if fb.code:
            # (the bytes between the references are the base compile's own, and read the same as the shipped
            # ones: only an assert's source line may differ there)
            m = Remap(B, fb.code, proof); m.run()
            if len(m.result) != len(fs.code) or operands(S, bytes(m.result)) != operands(S, fs.code):
                wrong += 1
                if wrong <= 5: log(f'  translation differs from the shipped indices: {B.full_name(i)}')
    log(f'{args.package}: {same} functions, states and classes read the same in the base compile and the shipped '
        f'package, {differ} differ, {absent} are not in the shipped package; '
        f'{wrong} of the same ones do not translate to the shipped indices')
    if wrong:
        raise Refused('the index translation does not reproduce the shipped package')
    if proof.new_names or proof.new_imports:
        log(f'  (the base compile uses {len(proof.new_names)} names and {len(proof.new_imports)} imports the shipped package lacks)')

    t = Translator(P, S)
    scripts, defaults, enums = [], [], []

    # Functions, states and classes whose script the sets changed.
    for i in ucode.struct_exports(P):
        path = P.full_name(i).lower()
        if path not in structs:
            raise Refused(f'{P.full_name(i)}: the sets add it (a patch cannot add a function, a state, a struct or a class)')
        fp, tp, rp = listing(P, i); fb, tb, rb = listing(B, structs[path])
        if rp != rb:
            raise Refused(f'{P.full_name(i)}: the sets change its parameters, locals, members or flags')
        if tp == tb:
            continue
        if path not in S.by_path:
            raise Refused(f'{P.full_name(i)}: changed by the sets, and not in the shipped package')
        fs, ts, rs = listing(S, S.by_path[path])
        if ts != tb:
            raise Refused(f'{P.full_name(i)}: the shipped package\'s script is not the base compile\'s, so the change cannot be told apart')
        m = Remap(P, fp.code, t); m.run()
        scripts.append((export_path_name(S, S.by_path[path]), S.exports[S.by_path[path] - 1]['name'], bytes(m.result)))
        log(f'  script: {P.full_name(i)} ({len(fb.code)} -> {len(fp.code)} bytes)')
    for path in structs:
        if path not in P.by_path:
            raise Refused(f'{path}: the sets remove it')

    # Enums and class default objects.
    for i, e in enumerate(P.exports):
        index, cls, path = i + 1, P.class_of(e), P.full_name(i + 1).lower()
        if cls == 'Enum':
            if path not in B.by_path: raise Refused(f'{P.full_name(index)}: the sets add an enum')
            names = enum_names(P, index)
            if names != enum_names(B, B.by_path[path]):
                if path not in S.by_path: raise Refused(f'{P.full_name(index)}: not in the shipped package')
                if enum_names(S, S.by_path[path]) != enum_names(B, B.by_path[path]):
                    raise Refused(f'{P.full_name(index)}: the shipped enum is not the base compile\'s')
                enums.append((e['name'], export_path_name(S, S.by_path[path]), names))
                log(f'  enum: {P.full_name(index)}: {", ".join(names)}')
        elif e['name'].startswith('Default__') and e['outer'] == 0:
            if path not in B.by_path: raise Refused(f'{P.full_name(index)}: the sets add a class')
            try:
                data, text = Properties(patched_tree, P, t).default_object(index)
                base_text = Properties(base_tree, B, Translator(B, S)).default_object(B.by_path[path])[1]
            except Refused as ex:
                # an object this tool cannot read is not one a patch can carry: it must be the same in both compiles
                pe, be = e, B.exports[B.by_path[path] - 1]
                if pe['size'] != be['size']:
                    raise Refused(f'{P.full_name(index)}: its defaults seem to differ and cannot be read ({ex})')
                continue
            if comparable(text) == comparable(base_text):
                continue
            if path not in S.by_path: raise Refused(f'{P.full_name(index)}: not in the shipped package')
            shipped_text = Properties(shipped_tree, S, Translator(S, S)).default_object(S.by_path[path])[1]
            if comparable(shipped_text) != comparable(base_text):
                import difflib
                extra = [l for l in difflib.unified_diff(comparable(base_text), comparable(shipped_text), lineterm='', n=0) if l[0] in '+-'][2:10]
                raise Refused(f'{P.full_name(index)}: the shipped defaults are not the base compile\'s: ' + ' | '.join(l.strip() for l in extra))
            defaults.append((e['name'], data))
            changed = [l.strip() for l in text if l not in base_text]
            log(f'  defaults: {P.full_name(index)} ({len(data)} bytes; {len(changed)} lines differ, e.g. {changed[:2]})')

    if not (scripts or defaults or enums):
        log(f'{args.package}: the sets change nothing in this package; no patch written')
        if os.path.exists(args.out): os.remove(args.out)
        return 0
    log(f'  added to the shipped tables: {len(t.new_names)} names ({", ".join(t.new_names[:8])}), {len(t.new_imports)} imports')

    out = bytearray(MAGIC + struct.pack('<i', VERSION))
    out += fstr(args.package) + bytes.fromhex(S.guid) + struct.pack('<iii', len(S.names), len(S.imports), len(S.exports))
    out += fstr(args.sets or '')
    out += struct.pack('<i', len(t.new_names)) + b''.join(fstr(n) for n in t.new_names)
    out += struct.pack('<i', len(t.new_imports))
    for imp in t.new_imports:
        out += fstr(imp['name']) + fstr(imp['class_name']) + fstr(imp['class_package']) + struct.pack('<i', imp['outer'])
    out += struct.pack('<i', len(scripts))
    for path, name, code in scripts:
        out += fstr(path) + fstr(name) + struct.pack('<i', len(code)) + code
    out += struct.pack('<i', len(defaults))
    for name, data in defaults:
        out += fstr(name) + struct.pack('<i', len(data)) + data
    out += struct.pack('<i', len(enums))
    for name, path, names in enums:
        out += fstr(name) + fstr(path) + struct.pack('<i', len(names)) + b''.join(fstr(n) for n in names)
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, 'wb') as f: f.write(out)
    log(f'{args.out}: {len(out)} bytes: {len(scripts)} scripts, {len(defaults)} default objects, {len(enums)} enums')
    return 0


def show(path):
    d = open(path, 'rb').read()
    r = upk.R(d)
    def s():
        n = r.i(); return r.raw(n).decode('utf-8')
    if r.raw(4) != MAGIC: sys.exit(f'{path}: not a script patch')
    version = r.i(); package = s(); guid = r.raw(16).hex(); counts = (r.i(), r.i(), r.i()); sets = s()
    print(f'{path}: version {version}, package {package} (guid {guid}; {counts[0]} names, {counts[1]} imports, {counts[2]} exports), sets: {sets}')
    print('names:', ', '.join(s() for _ in range(r.i())) or '-')
    for _ in range(r.i()): print('import:', s(), s(), s(), r.i())
    for _ in range(r.i()):
        p, n = s(), s(); size = r.i(); r.raw(size); print(f'script: {p} ({size} bytes)')
    for _ in range(r.i()):
        n = s(); size = r.i(); r.raw(size); print(f'defaults: {n} ({size} bytes)')
    for _ in range(r.i()):
        n, p = s(), s(); print(f'enum: {p}: {", ".join(s() for _ in range(r.i()))}')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    m = sub.add_parser('make')
    for a in ('--package', '--shipped', '--base', '--patched', '--out'): m.add_argument(a, required=True)
    m.add_argument('--sets')
    sh = sub.add_parser('show'); sh.add_argument('file')
    args = ap.parse_args()
    if args.cmd == 'show':
        show(args.file); return 0
    try:
        return make(args)
    except Refused as ex:
        print(f'scriptpatch: refused: {ex}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
