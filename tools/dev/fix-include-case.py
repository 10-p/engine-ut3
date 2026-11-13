#!/usr/bin/env python3
"""Make #include paths match the files' real names: forward slashes and the on-disk letter case.

  tools/dev/fix-include-case.py [--write] [dir...]     (default: Source Thirdparty; without --write it only reports)

The sources were written on a case-insensitive file system. An include is rewritten only when it does not resolve
as written but resolves, ignoring case, to exactly one file: relative to the including file, or to a package's
Inc/ or Src/ folder, or (for system headers) inside $UT3_XWIN.
"""
import os
import re
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
write = "--write" in sys.argv
dirs = [a for a in sys.argv[1:] if not a.startswith("--")] or ["Source", "Thirdparty"]
INC = re.compile(rb'^(\s*#\s*include\s*)(["<])([^">\r\n]+)([">])', re.M)

roots = []
for pkg in sorted(os.listdir(os.path.join(REPO, "Source"))):
    for sub in ("Inc", "Src", ""):
        d = os.path.join(REPO, "Source", pkg, sub)
        if os.path.isdir(d):
            roots.append(d)
roots.append(os.path.join(REPO, "Source", "Core", "Inc", "Licensee"))
for d in ("zlib/Inc", "libPNG", "lzopro/include"):
    roots.append(os.path.join(REPO, "Thirdparty", d))
sysroots = []
xwin = os.environ.get("UT3_XWIN")
if xwin:
    sysroots = [os.path.join(xwin, p) for p in ("crt/include", "sdk/include/ucrt", "sdk/include/um", "sdk/include/shared")]

_listing = {}


def listing(d):
    if d not in _listing:
        try:
            _listing[d] = {n.lower(): n for n in os.listdir(d)}
        except OSError:
            _listing[d] = {}
    return _listing[d]


def resolve(base, rel):
    """Return rel with on-disk case if it exists under base ignoring case, else None."""
    cur, out = base, []
    for part in rel.split("/"):
        if part in ("", "."):
            continue
        if part == "..":
            cur = os.path.dirname(cur)
            out.append("..")
            continue
        real = listing(cur).get(part.lower())
        if real is None:
            return None
        out.append(real)
        cur = os.path.join(cur, real)
    return "/".join(out) if os.path.isfile(cur) else None


changed = unresolved = 0
for d in dirs:
    for cur, dn, files in os.walk(os.path.join(REPO, d)):
        dn.sort()
        for name in sorted(files):
            if not name.lower().endswith((".h", ".cpp", ".c", ".inl", ".uc", ".uci")):
                continue
            path = os.path.join(cur, name)
            data = open(path, "rb").read()

            def fix(m):
                global changed, unresolved
                rel = m.group(3).decode("latin-1").replace("\\", "/")
                bases = ([cur] if m.group(2) == b'"' else []) + roots + sysroots
                exact = any(os.path.isfile(os.path.join(b, rel)) for b in bases)
                if exact and rel == m.group(3).decode("latin-1"):
                    return m.group(0)
                found = []
                for b in bases:
                    r = resolve(b, rel)
                    if r and r not in found:
                        found.append(r)
                if exact:
                    found = [rel]
                if len(found) != 1:
                    if not found and ("\\" in m.group(3).decode("latin-1")):
                        unresolved += 1
                        print(f"unresolved: {os.path.relpath(path, REPO)}: {m.group(3).decode('latin-1')}")
                    return m.group(0)
                if found[0] == m.group(3).decode("latin-1"):
                    return m.group(0)
                changed += 1
                return m.group(1) + m.group(2) + found[0].encode("latin-1") + m.group(4)

            new = INC.sub(fix, data)
            if new != data and write:
                open(path, "wb").write(new)
print(f"{'rewrote' if write else 'would rewrite'} {changed} includes; {unresolved} with backslashes left unresolved")
