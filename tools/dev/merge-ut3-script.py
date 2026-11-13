#!/usr/bin/env python3
"""Build the script tree of retail UT3 2.1 with the native C++ blocks the public release left out.

Epic published the UnrealScript of every UT3 patch (UT3ScriptSource_1.5 = retail 2.1) with the cpptext and
structcpptext blocks removed.  The source drop this engine comes from has those blocks, for an older script level.
For each class of the retail tree this tool takes the retail text and puts back the blocks of the drop's class of
the same name, at the place the surrounding lines agree on.

  merge-ut3-script.py <retail Development/Src> <drop Development/Src> <out Source dir> [--dry] [Package...]

Written: <out>/<Package>/Classes/<Class>.uc (Latin-1, LF).  Classes the retail tree does not have are removed from
<out>.  Files other than .uc (.uci includes, .upkg) are left as they are.  A report goes to stdout: per package,
classes added and removed, and every block that could not be placed.
"""
import sys, os, re, difflib

def code_state(lines):
    """Per line: (brace depth, enclosing struct name) at the start of the line, comments and strings skipped."""
    out = []; depth = 0; in_block = False; structs = []   # structs: (depth of its body, name)
    pending = None                                        # struct name seen, waiting for its '{'
    for line in lines:
        out.append((depth, structs[-1][1] if structs else None))
        i = 0; n = len(line); code = []
        while i < n:
            c = line[i]
            if in_block:
                j = line.find('*/', i)
                if j < 0: i = n
                else: in_block = False; i = j + 2
                continue
            if c == '/' and line[i:i + 2] == '//': break
            if c == '/' and line[i:i + 2] == '/*': in_block = True; i += 2; continue
            if c == '"':
                j = i + 1
                while j < n and line[j] != '"': j += 2 if line[j] == '\\' else 1
                i = j + 1; code.append(' '); continue
            code.append(c); i += 1
        text = ''.join(code)
        m = re.search(r'\bstruct\b(.*)', text, re.I)
        if m and not re.match(r'\s*(structdefaultproperties|structcpptext)', text, re.I):
            decl = re.sub(r'\{[^}]*\}', ' ', m.group(1))           # drop a {CppName} alias
            decl = decl.split('{')[0].split(';')[0]
            words = re.findall(r'\w+', decl)
            if 'extends' in [w.lower() for w in words]:
                words = words[:[w.lower() for w in words].index('extends')]
            if words: pending = words[-1]
            text_after = m.group(1)
            # braces of a {CppName} alias must not count
            text = text[:m.start(1)] + re.sub(r'\{[^}]*\}(?=\s*\w)', ' ', text_after)
        for c in text:
            if c == '{':
                depth += 1
                if pending: structs.append((depth, pending)); pending = None
            elif c == '}':
                if structs and structs[-1][0] == depth: structs.pop()
                depth -= 1
            elif c == ';' and pending and depth == (structs[-1][0] if structs else 0):
                pending = None
    return out

BLOCK = re.compile(r'^\s*(cpptext|structcpptext)\s*(\{.*)?$', re.I)

def find_blocks(lines):
    """C++ blocks of a drop file: (first line, last line, kind, enclosing struct).  Braces are counted in C++ text,
    with comments, strings and character constants skipped."""
    state = code_state_lenient(lines); blocks = []; i = 0
    while i < len(lines):
        m = BLOCK.match(lines[i])
        if not m or state[i] is None: i += 1; continue
        kind = m.group(1).lower(); depth = 0; j = i; opened = False; in_block = False
        while j < len(lines):
            line = lines[j] if j > i else lines[j][m.end(1):]
            k = 0; n = len(line)
            while k < n:
                c = line[k]
                if in_block:
                    e = line.find('*/', k)
                    if e < 0: k = n
                    else: in_block = False; k = e + 2
                    continue
                if line[k:k + 2] == '//': break
                if line[k:k + 2] == '/*': in_block = True; k += 2; continue
                if c in '"\'':
                    e = k + 1
                    while e < n and line[e] != c: e += 2 if line[e] == '\\' else 1
                    k = e + 1; continue
                if c == '{': depth += 1; opened = True
                elif c == '}': depth -= 1
                k += 1
            if opened and depth == 0: break
            j += 1
        blocks.append((i, j, kind, state[i][1])); i = j + 1
    return blocks

def code_state_lenient(lines):
    """code_state for a file that still has its C++ blocks: lines inside a block get None."""
    # First find the blocks with a plain scan, then compute the state with the blocks blanked.
    blanked = list(lines); inside = [False] * len(lines); i = 0
    while i < len(lines):
        m = BLOCK.match(lines[i])
        if not m: i += 1; continue
        depth = 0; j = i; opened = False; in_block = False
        while j < len(lines):
            line = lines[j] if j > i else lines[j][m.end(1):]
            k = 0; n = len(line)
            while k < n:
                c = line[k]
                if in_block:
                    e = line.find('*/', k)
                    if e < 0: k = n
                    else: in_block = False; k = e + 2
                    continue
                if line[k:k + 2] == '//': break
                if line[k:k + 2] == '/*': in_block = True; k += 2; continue
                if c in '"\'':
                    e = k + 1
                    while e < n and line[e] != c: e += 2 if line[e] == '\\' else 1
                    k = e + 1; continue
                if c == '{': depth += 1; opened = True
                elif c == '}': depth -= 1
                k += 1
            if opened and depth == 0: break
            j += 1
        if not opened: i += 1; continue
        for k in range(i + 1, min(j + 1, len(lines))): blanked[k] = ''; inside[k] = True
        blanked[i] = ''; i = j + 1
    st = code_state(blanked)
    return [None if inside[k] else st[k] for k in range(len(lines))]

def is_native(lines):
    """Whether the class or interface declaration (up to its first ';') says native."""
    text = re.sub(r'/\*.*?\*/', ' ', '\n'.join(lines), flags=re.S)
    text = re.sub(r'//[^\n]*', ' ', text)
    m = re.search(r'^\s*(class|interface)\s+\w+[^;]*;', text, re.I | re.M)
    return bool(m and re.search(r'\bnative\b', m.group(0), re.I))

def merge(retail, drop, name, notes):
    blocks = find_blocks(drop)
    if not blocks: return retail
    if not is_native(retail):
        if any(kind == 'cpptext' for _, _, kind, _ in blocks):
            notes.append(f'{name}: not native in retail, {len(blocks)} C++ block(s) left out')
        blocks = [b for b in blocks if b[2] != 'cpptext']
        if not blocks: return retail
    # the drop file as the public release would have it: each block replaced by one empty line
    stripped = []; where = []          # where[b] = index in stripped of block b
    i = 0
    for b, (s, e, kind, owner) in enumerate(find_blocks(drop)):
        stripped += drop[i:s]
        if (s, e, kind, owner) in blocks: where.append(len(stripped))
        stripped.append(''); i = e + 1
    stripped += drop[i:]
    a = [l.rstrip() for l in stripped]; r = [l.rstrip() for l in retail]
    sm = difflib.SequenceMatcher(None, a, r, autojunk=False)
    to_retail = {}
    for i0, j0, n in sm.get_matching_blocks():
        for k in range(n): to_retail[i0 + k] = j0 + k
    rstate = code_state(retail + [''])
    inserts = {}                       # retail line index (insert before) -> list of block texts
    for b, (s, e, kind, owner) in enumerate(blocks):
        want = (1 if kind == 'structcpptext' else 0)
        at = None; k = where[b]
        # nearest matched line before the block, then first place after it with the right nesting
        while k >= 0 and k not in to_retail: k -= 1
        if k >= 0:
            j = to_retail[k] + 1
            if good_place(rstate, j, kind, owner): at = j
        if at is None and kind == 'cpptext':
            at = next((j for j, l in enumerate(retail)
                       if re.match(r'\s*defaultproperties\b', l, re.I) and rstate[j][0] == 0), None)
            if at is None: at = len(retail)
            notes.append(f'{name}: cpptext placed before defaultproperties')
        if at is None:
            # a struct block: the end of the struct of the same name
            ends = [j for j in range(1, len(rstate)) if rstate[j - 1][1] == owner and rstate[j][1] != owner
                    and rstate[j - 1][0] >= 1]
            if owner and ends:
                at = ends[0] - 1
                while at > 0 and not retail[at].strip().startswith('}'): at -= 1
                notes.append(f'{name}: structcpptext of {owner} placed at the end of the struct')
            else:
                notes.append(f'{name}: DROPPED structcpptext of struct {owner} (no such struct in retail)')
                continue
        inserts.setdefault(at, []).append(drop[s:e + 1])
    out = []
    for j, line in enumerate(retail + [None]):
        for blk in inserts.get(j, []): out += blk
        if line is not None: out.append(line)
    return out

def good_place(rstate, j, kind, owner):
    if j >= len(rstate): return kind == 'cpptext'
    depth, st = rstate[j]
    if kind == 'cpptext': return depth == 0
    return st == owner and depth >= 1

def read_retail(path):
    raw = open(path, 'rb').read()
    try: text = raw.decode('utf-8-sig')
    except UnicodeDecodeError: text = raw.decode('cp1252')
    return text.replace('\r\n', '\n').replace('\r', '\n').split('\n')

def main(argv):
    dry = '--dry' in argv
    if dry: argv.remove('--dry')
    retail_root, drop_root, out_root = argv[:3]; only = argv[3:]
    total = dict(written=0, same=0, blocks=0)
    for pkg in sorted(os.listdir(retail_root)):
        if only and pkg not in only: continue
        rdir = os.path.join(retail_root, pkg, 'Classes')
        if not os.path.isdir(rdir): continue
        ddir = os.path.join(drop_root, pkg, 'Classes'); odir = os.path.join(out_root, pkg, 'Classes')
        dfiles = {f.lower(): f for f in os.listdir(ddir)} if os.path.isdir(ddir) else {}
        ofiles = {f.lower(): f for f in os.listdir(odir)} if os.path.isdir(odir) else {}
        rfiles = {f.lower(): f for f in os.listdir(rdir) if f.lower().endswith('.uc')}
        notes = []; added = []; nblocks = 0
        for low, f in sorted(rfiles.items()):
            retail = read_retail(os.path.join(rdir, f))
            if low in dfiles:
                drop = open(os.path.join(ddir, dfiles[low]), encoding='latin1').read().replace('\r\n', '\n').split('\n')
                merged = merge(retail, drop, f'{pkg}.{f[:-3]}', notes)
                nblocks += len(find_blocks(drop))
            else:
                merged = retail; added.append(f[:-3])
            text = '\n'.join(merged)
            if not text.endswith('\n'): text += '\n'
            try: data = text.encode('latin1')
            except UnicodeEncodeError:
                data = text.encode('latin1', 'replace')     # U+FFFD in a few comments of the release
            target = os.path.join(odir, ofiles.get(low, f))
            old = open(target, 'rb').read() if os.path.exists(target) else None
            if old == data: total['same'] += 1
            else:
                total['written'] += 1
                if not dry:
                    os.makedirs(odir, exist_ok=True); open(target, 'wb').write(data)
        removed = sorted(f for low, f in ofiles.items() if low.endswith('.uc') and low not in rfiles)
        if not dry:
            for f in removed: os.remove(os.path.join(odir, f))
        total['blocks'] += nblocks
        print(f'== {pkg}: {len(rfiles)} classes, {nblocks} C++ blocks in the drop, {len(added)} new, {len(removed)} removed')
        if added: print('   new: ' + ' '.join(added))
        if removed: print('   removed: ' + ' '.join(f[:-3] for f in removed))
        for n in notes: print('   ' + n)
    print(f"files written: {total['written']}  unchanged: {total['same']}  blocks seen: {total['blocks']}")

if __name__ == '__main__':
    main(sys.argv[1:])
