#!/usr/bin/env python3
"""Sets a run tree's video settings to one of the game's five quality buckets (1 = lowest, 5 = highest).

  set-quality.py <run-tree> <1..5> [--res 1024x768] [key=value ...]

The game picks a bucket by the graphics card it finds and writes that bucket's values into [SystemSettings] of
UTGame/Config/UTEngine.ini on its first start. This writes the chosen bucket of DefaultCompat.ini there instead
and records the level in [AppCompat] so the game does not choose again. The tree must have been started once (the
ini has to exist). Windowed, Direct3D 9 and the given size are forced so two runs can be compared; further
key=value pairs override single settings.
"""
import re, sys

def main():
    tree, level = sys.argv[1], int(sys.argv[2]); res = '1024x768'; extra = {}
    args = sys.argv[3:]
    while args:
        a = args.pop(0)
        if a == '--res': res = args.pop(0)
        else: k, v = a.split('=', 1); extra[k] = v
    cfg = tree + '/UTGame/Config/'
    compat = open(cfg + 'DefaultCompat.ini', encoding='latin1').read()
    m = re.search(r'^\[AppCompatBucket%d\]\r?\n(.*?)(?=^\[|\Z)' % level, compat, re.S | re.M)
    values = dict(l.split('=', 1) for l in m.group(1).splitlines() if '=' in l)
    values.update(Fullscreen='False', AllowD3D10='False', ResX=res.split('x')[0], ResY=res.split('x')[1])
    values.update(extra)
    p = cfg + 'UTEngine.ini'
    text = open(p, encoding='latin1', newline='').read()
    def patch(section, kv):
        nonlocal text
        m = re.search(r'^\[%s\]\r?\n(.*?)(?=^\[|\Z)' % re.escape(section), text, re.S | re.M)
        if not m: sys.exit(f'{p}: no [{section}] yet: start the game once in this tree first')
        lines = m.group(1).split('\r\n'); seen = set()
        for i, l in enumerate(lines):
            k = l.split('=', 1)[0]
            if k in kv: lines[i] = f'{k}={kv[k]}'; seen.add(k)
        tail = [f'{k}={v}' for k, v in kv.items() if k not in seen]
        body = [l for l in lines if l] + tail
        text = text[:m.start(1)] + '\r\n'.join(body) + '\r\n\r\n' + text[m.end(1):]
    patch('SystemSettings', values)
    patch('AppCompat', dict(CompatLevelComposite=str(level), CompatLevelCPU=str(level), CompatLevelGPU=str(level)))
    open(p, 'w', encoding='latin1', newline='').write(text)
    print(f'{p}: bucket {level}, {res}')

if __name__ == '__main__':
    main()
