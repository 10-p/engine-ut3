#!/usr/bin/env python3
"""Builds the script patches of the chosen patch sets (patches/README.md): <out>/<Package>.bin for every package a
set changes, which the engine applies to the game's own package when it loads it (<game>/ScriptPatches/).

  scriptbuild.py --binary <UT3 of a Linux build> --game <the cooked game folder> --work <dir> --out <dir>
                 [--sets default|a,b]

Steps, all inside --work:
  1. tree-base, tree-patched   the script tree as it is, and with the sets applied (scriptsets.py)
  2. make                      a tree for the script compiler: the binary, the repository's Engine folder, the game's
                               inis, localization and content (as links), and the script tree to compile
  3. base, patched             the script packages of each tree (UT3 make -full)
  4. <out>/<Package>.bin       what differs, for the game's own packages (scriptpatch.py)
  5. <out>/Localization/       the localized text the sets bring, as the game's localization files are written

Nothing of the game folder is written to. A set that changes something a patch cannot hold stops the build with
the reason (scriptpatch.py).
"""
import argparse, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))


def link_files(source, dest, skip=lambda name: False):
    """dest as a folder of links to source's files, one link per file."""
    for folder, _, files in os.walk(source):
        target = os.path.join(dest, os.path.relpath(folder, source))
        os.makedirs(target, exist_ok=True)
        for f in files:
            if not skip(f):
                os.symlink(os.path.realpath(os.path.join(folder, f)), os.path.join(target, f))


def make_tree(tree, binary, game):
    if os.path.exists(tree):
        shutil.rmtree(tree)
    os.makedirs(os.path.join(tree, 'Binaries'))
    os.symlink(os.path.realpath(binary), os.path.join(tree, 'Binaries', 'UT3'))
    os.makedirs(os.path.join(tree, 'Engine'))
    for d in ('Config', 'Shaders', 'Localization'):
        os.symlink(os.path.join(REPO, 'Engine', d), os.path.join(tree, 'Engine', d))
    os.makedirs(os.path.join(tree, 'Development'))
    # The game's default inis, with its cooked content among the paths content is looked for in, and the online
    # subsystem of a build without GameSpy among the packages to compile.
    config = os.path.join(tree, 'UTGame', 'Config')
    os.makedirs(config)
    for f in os.listdir(os.path.join(game, 'UTGame', 'Config')):
        if f.lower().startswith('default') and f.lower().endswith('.ini'):
            shutil.copyfile(os.path.join(game, 'UTGame', 'Config', f), os.path.join(config, f))
    engine_ini = os.path.join(config, 'DefaultEngine.ini')
    text = open(engine_ini, encoding='latin-1', newline='').read()
    text = text.replace('+Paths=..\\UTGame\\Content', '+Paths=..\\UTGame\\Content\r\n+Paths=..\\UTGame\\CookedPC', 1)
    text = text.replace('+EditPackages=OnlineSubsystemGameSpy', '+EditPackages=OnlineSubsystemGameSpy\r\n+EditPackages=OnlineSubsystemPC', 1)
    open(engine_ini, 'w', encoding='latin-1', newline='').write(text)
    shutil.copyfile(engine_ini, os.path.join(config, 'DefaultEngineGameSpy.ini'))
    # The game's content, which default properties refer to, without its script packages; and its localization.
    link_files(os.path.join(game, 'UTGame', 'CookedPC'), os.path.join(tree, 'UTGame', 'CookedPC'),
               skip=lambda f: f.lower().endswith('.u') or f.startswith('LocalShaderCache-'))
    link_files(os.path.join(game, 'UTGame', 'Localization'), os.path.join(tree, 'UTGame', 'Localization'))


def compile_tree(tree, scripts, out, log):
    """The script packages of the script tree `scripts`, compiled in the make tree, copied to `out`."""
    src = os.path.join(tree, 'Development', 'Src')
    if os.path.islink(src):
        os.remove(src)
    os.symlink(scripts, src)
    script_dir = os.path.join(tree, 'UTGame', 'Script')
    shutil.rmtree(script_dir, ignore_errors=True)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy')
    env.pop('DISPLAY', None); env.pop('WAYLAND_DISPLAY', None)
    with open(log, 'w') as f:
        # (-auto: a native class's header that the script no longer matches is written again, into the tree's copy)
        rc = subprocess.run(['./UT3', 'make', '-full', '-auto', '-unattended', '-nopause', '-nohomedir'],
                            cwd=os.path.join(tree, 'Binaries'), stdout=f, stderr=subprocess.STDOUT, env=env, timeout=3600).returncode
    tail = open(log, errors='replace').read()
    if rc != 0 or 'Success - 0 error(s)' not in tail:
        sys.exit(f'scriptbuild: the script compile failed (exit {rc}): see {log}')
    shutil.rmtree(out, ignore_errors=True)
    shutil.copytree(script_dir, out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    for a in ('--binary', '--game', '--work', '--out'): ap.add_argument(a, required=True)
    ap.add_argument('--sets', default='default')
    args = ap.parse_args()
    work, out = os.path.abspath(args.work), os.path.abspath(args.out)
    os.makedirs(work, exist_ok=True)
    py = [sys.executable]
    run = lambda cmd: subprocess.run(cmd, check=True)

    names = subprocess.run(py + [os.path.join(HERE, 'scriptsets.py'), 'list', '--sets', args.sets],
                           check=True, capture_output=True, text=True).stdout.strip()
    os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        if f.endswith('.bin'): os.remove(os.path.join(out, f))
    if not names:
        print('scriptbuild: no set chosen; no patch')
        return 0
    run(py + [os.path.join(HERE, 'scriptsets.py'), 'apply', '--sets', 'none', '--out', os.path.join(work, 'tree-base')])
    run(py + [os.path.join(HERE, 'scriptsets.py'), 'apply', '--sets', names, '--out', os.path.join(work, 'tree-patched')])

    tree = os.path.join(work, 'make')
    make_tree(tree, args.binary, args.game)
    for kind in ('base', 'patched'):
        print(f'scriptbuild: compiling the {kind} script tree', flush=True)
        compile_tree(tree, os.path.join(work, 'tree-' + kind), os.path.join(work, kind), os.path.join(work, f'make-{kind}.log'))

    # A set that changes what a native class declares (an enum, a struct, a variable) changes the header the
    # compiler writes for the C++ side, and the engine was built from the header as it is.
    changed = []
    for folder, _, files in os.walk(os.path.join(work, 'tree-patched')):
        if os.path.basename(folder) == 'Inc':
            for f in files:
                other = os.path.join(work, 'tree-base', os.path.relpath(os.path.join(folder, f), os.path.join(work, 'tree-patched')))
                if not os.path.exists(other) or open(other, 'rb').read() != open(os.path.join(folder, f), 'rb').read():
                    changed.append(os.path.relpath(os.path.join(folder, f), os.path.join(work, 'tree-patched')))
    if changed:
        print('scriptbuild: WARNING: the sets change the declarations of native classes; the engine\'s C++ is built '
              'from the unchanged headers and does not know of it: ' + ', '.join(sorted(changed)), flush=True)

    # The packages the sets' diffs name.
    packages = sorted({f[:-5] for n in names.split(',') for f in os.listdir(os.path.join(REPO, 'patches', n)) if f.endswith('.diff')})
    shipped = os.path.join(args.game, 'UTGame', 'CookedPC')
    for package in packages:
        run(py + [os.path.join(HERE, 'scriptpatch.py'), 'make', '--package', package, '--shipped', shipped,
                  '--base', os.path.join(work, 'base'), '--patched', os.path.join(work, 'patched'),
                  '--out', os.path.join(out, package + '.bin'), '--sets', names])
    # The localized text the sets bring: <set>/Localization/<LANG>/<Package>.<lang>, each key the last set's that has it.
    shutil.rmtree(os.path.join(out, 'Localization'), ignore_errors=True)
    merged = {}
    for n in names.split(','):
        loc = os.path.join(REPO, 'patches', n, 'Localization')
        for folder, _, files in os.walk(loc) if os.path.isdir(loc) else ():
            for f in files:
                key = os.path.join(os.path.relpath(folder, loc), f)
                section = None
                for line in open(os.path.join(folder, f), encoding='utf-8'):
                    line = line.rstrip('\r\n')
                    if line.startswith('[') and line.endswith(']'):
                        section = line
                    elif section and '=' in line and not line.startswith(';'):
                        merged.setdefault(key, {}).setdefault(section, {})[line.split('=', 1)[0]] = line
    for key, sections in merged.items():
        path = os.path.join(out, 'Localization', key)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-16', newline='') as f:
            for section, lines in sections.items():
                f.write(section + '\r\n' + ''.join(l + '\r\n' for l in lines.values()) + '\r\n')
        print(f'{path}: localized text of {len(sections)} sections')
    return 0


if __name__ == '__main__':
    sys.exit(main())
