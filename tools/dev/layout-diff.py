#!/usr/bin/env python3
"""Compare the property chains our script compiler builds with the ones in retail script packages.

  layout-diff.py <make log> <dir with retail .u files> [--flags] [--show N]

The log comes from 'UT3.com make -full -dumplayout' (with -headersonly when the executable's native layout is
not the script's yet).  For every class, struct, state and function of every package in the log, the properties
must be the same ones in the same order with the same type and array size as in <dir>/<Package>.u; --flags also
compares the property flags.  Exit status 1 when anything differs.
"""
import sys, os, re, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import upk, ucode

def from_log(path):
    pkgs = collections.OrderedDict(); cur = None; st = None
    for line in open(path, encoding='latin1'):
        m = re.match(r'-+(\w+) - (Release|Debug)-+', line)
        if m: cur = pkgs.setdefault(m.group(1), collections.OrderedDict()); continue
        i = line.find('LAYOUT ')
        if i < 0 or cur is None: continue
        kind, rest = line[i + 7:].rstrip('\r\n').split(' ', 1)
        if kind == 'S':
            cls, path = rest.split(' ', 1); path = path.replace(':', '.')
            st = cur.setdefault(path.lower(), dict(cls=cls, path=path, props=[]))
        elif kind == 'P':
            name, cls, dim, fl = rest.rsplit(' ', 3); st['props'].append((name, cls, int(dim), int(fl, 16)))
    return pkgs

def from_package(path):
    pk = upk.Package(path); out = collections.OrderedDict()
    for i in ucode.struct_exports(pk):
        f = ucode.Field(pk, i); full = pk.full_name(i)
        props = []
        for c, cls in ucode.children(pk, f):
            if cls.endswith('Property'):
                p = ucode.read_property(pk, c); props.append((p['name'], cls, p['dim'], p['flags']))
        out[full.lower()] = dict(cls=f.cls, path=full, props=props)
    return out

def main(argv):
    flags = '--flags' in argv
    if flags: argv.remove('--flags')
    show = 15
    if '--show' in argv:
        k = argv.index('--show'); show = int(argv[k + 1]); del argv[k:k + 2]
    log, retail_dir = argv[:2]
    ours = from_log(log); bad = 0
    files = {f.lower(): f for f in os.listdir(retail_dir)}
    for pkg, structs in ours.items():
        f = files.get(pkg.lower() + '.u')
        if not f: print(f'== {pkg}: no retail package'); continue
        retail = from_package(os.path.join(retail_dir, f))
        only_ours = [s['path'] for k, s in structs.items() if k not in retail]
        only_retail = [s['path'] for k, s in retail.items() if k not in structs]
        differ = []; flagdiff = 0
        for k, s in structs.items():
            if k not in retail: continue
            a = [(n.lower(), c, d) for n, c, d, _ in s['props']]; b = [(n.lower(), c, d) for n, c, d, _ in retail[k]['props']]
            if a != b:
                i = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
                differ.append((s['path'], i, a[i] if i < len(a) else None, b[i] if i < len(b) else None, len(a), len(b)))
            elif flags:
                for (n, c, d, fa), (_, _, _, fb) in zip(s['props'], retail[k]['props']):
                    if fa != fb:
                        flagdiff += 1
                        if flagdiff <= show: print(f'   flags {s["path"]}.{n}: ours {fa:016X} retail {fb:016X}')
        print(f'== {pkg}: {len(structs)} structs ours, {len(retail)} retail; only ours {len(only_ours)}, '
              f'only retail {len(only_retail)}, property chains that differ {len(differ)}'
              + (f', flag differences {flagdiff}' if flags else ''))
        # classes without script (intrinsic ones) are in memory and not in the package: not listed
        for p in only_retail[:show]: print(f'   only retail: {p}')
        for path, i, a, b, na, nb in differ[:show]:
            print(f'   {path}: at {i}: ours {a} retail {b} (ours {na} properties, retail {nb})')
        bad += len(only_ours) + len(only_retail) + len(differ) + flagdiff
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
