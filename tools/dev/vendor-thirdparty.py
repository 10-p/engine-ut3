#!/usr/bin/env python3
"""One-shot copy of the third-party library sources the engine builds from, out of Epic's drops.

Reads   <repo>/../epic-sources/ue3-2007-03-main-3127/UnrealEngine3/Development/External (never written)
        <repo>/../epic-sources/ue3-2011-05-main-8364-full/Development/External for libvorbis: the 2007 drop holds
        only Epic's SSE variant of it
Writes  <repo>/Thirdparty/{zlib,libPNG,lzopro,libogg,libvorbis,OpenAL,nvTriStrip}

Only text files (sources, headers, licences) are copied, CRLF -> LF; prebuilt .lib files stay in epic-sources.
The script refuses to overwrite: it is the record of where the vendored trees came from.
"""
import os
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EXT = os.path.abspath(os.environ.get("UT3_EPIC_EXTERNAL") or os.path.join(
    REPO, "..", "epic-sources", "ue3-2007-03-main-3127", "UnrealEngine3", "Development", "External"))

# source folder -> (destination, sub-folders to take; "" is the folder's own files)
EXT2011 = os.path.abspath(os.path.join(REPO, "..", "epic-sources", "ue3-2011-05-main-8364-full", "Development",
                                       "External"))
TREES = {
    "zlib": ("zlib", ["Inc", "Src"]),
    "libPNG": ("libPNG", [""]),
    "lzopro": ("lzopro", ["", "include", "src"]),
    "libogg-1.1.3": ("libogg", ["", "include", "src"]),
    "OpenAL-1.1": ("OpenAL", ["include"]),
    "nvTriStrip": ("nvTriStrip", ["Inc", "Src"]),
    "libvorbis-1.1.2-original": ("libvorbis", ["", "include", "lib"]),
}
ROOTS = {"libvorbis-1.1.2-original": EXT2011}
TEXT = {".c", ".cpp", ".h", ".ch", ".txt", ".1st", ".rsp"}
NAMES = {"license", "readme", "changes", "announce", "changelog", "faq", "index", "copying", "authors"}
count = 0


def take(name):
    base = name.lower()
    return os.path.splitext(base)[1] in TEXT or base in NAMES


def copy(src, dst):
    global count
    if os.path.exists(dst):
        sys.exit(f"refusing to overwrite {dst}")
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(src, "rb") as f:
        data = f.read().replace(b"\r\n", b"\n")
    with open(dst, "wb") as f:
        f.write(data)
    count += 1


for src, (dst, subs) in TREES.items():
    EXT_ROOT = ROOTS.get(src, EXT)
    if os.path.exists(os.path.join(REPO, "Thirdparty", dst)):
        continue                      # vendored by an earlier run
    for sub in subs:
        root = os.path.join(EXT_ROOT, src, sub)
        if sub == "":
            for name in sorted(os.listdir(root)):
                if os.path.isfile(os.path.join(root, name)) and take(name):
                    copy(os.path.join(root, name), os.path.join(REPO, "Thirdparty", dst, name))
            continue
        for cur, dirs, files in os.walk(root):
            dirs.sort()
            if sub == "Src" and cur == root and src == "zlib":
                dirs[:] = []          # zlib: the library itself, not contrib/ and the platform ports
            for name in sorted(files):
                if take(name):
                    s = os.path.join(cur, name)
                    copy(s, os.path.join(REPO, "Thirdparty", dst, os.path.relpath(s, os.path.join(EXT_ROOT, src))))
print(f"vendored {count} files")
