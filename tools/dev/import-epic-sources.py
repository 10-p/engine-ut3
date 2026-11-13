#!/usr/bin/env python3
"""One-shot import of the pristine Epic tree into the engine-ut3 layout.

Reads   <repo>/../epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3, or $UT3_EPIC_SOURCES (never written)
Writes  <repo>/Source, <repo>/Engine/{Config,Shaders,Localization}, <repo>/Thirdparty/{AgPerfMon,ConvexDecomposition}

Rules (see docs/SOURCE-LAYOUT.md):
  * only text files are imported; binaries (icons, bitmaps, editor resources, prebuilt tools) stay in epic-sources
  * code and script files get CRLF -> LF, bytes otherwise untouched; UTF-16 files are copied byte for byte
  * shader files (.usf) are copied byte for byte: the engine keys its shader caches on a CRC of their text
  * Windows-native project files (.vcproj/.sln/.vsprops/.rc/...) and ini/localization files are copied byte for byte
  * UnrealScript (Classes/*.uc) is imported: the native C++ headers are generated from it
The script refuses to overwrite: it is the record of how the first commit was made, not a sync tool.
"""
import os
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EPIC = os.path.abspath(os.environ.get("UT3_EPIC_SOURCES") or os.path.join(
    REPO, "..", "epic-sources", "ue3-2008-01-main-3717-utgame", "UnrealEngine3"))
SRC = os.path.join(EPIC, "Development", "Src")

SOURCE_ROOT_FILES = ["CMakeLists.txt", "PCHSupport.cmake", "UnrealMakefileRules.mak", "UnrealEngine3.sln", "build.xml",
                     "LocalSettings.vsprops", "LocalSettingsRelease.vsprops", "LocalSettingsReleaseShippingPC.vsprops",
                     "PropsForIncrementalLinking.vsprops", "PropsForNoIncrementalLinking.vsprops"]
THIRDPARTY_DIRS = {"AgPerfMon": "AgPerfMon", "ConvexDecomposition": "ConvexDecomposition"}
ENGINE_DIRS = ["Config", "Shaders", "Localization"]

LF_EXT = {".h", ".hpp", ".cpp", ".c", ".inl", ".inc", ".uc", ".uci", ".pl", ".txt", ".mak", ".cmake", ".vb"}
RAW_EXT = {".vcproj", ".sln", ".vsprops", ".upkg", ".rc", ".rc2", ".def", ".bat", ".cmd", ".xml", ".manifest", ".mc",
           ".ini", ".int", ".pol", ".jpn", ".hun", ".cze", ".rus", ".ita", ".fra", ".deu", ".esn", ".xlast",
           ".gdfmakerproject"}

stats = {"lf": 0, "raw": 0, "skipped": 0}
skipped_ext = {}


def classify(name):
    base = name.lower()
    ext = os.path.splitext(base)[1]
    if base.startswith("makefile") or ext in LF_EXT:
        return "lf"
    if ext in RAW_EXT:
        return "raw"
    return None


def copy(src, dst, mode):
    if os.path.exists(dst):
        sys.exit(f"refusing to overwrite {dst}")
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(src, "rb") as f:
        data = f.read()
    if mode == "lf" and data[:2] not in (b"\xff\xfe", b"\xfe\xff"):
        data = data.replace(b"\r\n", b"\n")
    else:
        mode = "raw"
    with open(dst, "wb") as f:
        f.write(data)
    stats[mode] += 1


def import_tree(src_root, dst_root):
    for cur, dirs, files in os.walk(src_root):
        dirs.sort()
        for name in sorted(files):
            src = os.path.join(cur, name)
            mode = classify(name)
            if mode is None:
                stats["skipped"] += 1
                ext = os.path.splitext(name.lower())[1] or "(noext)"
                skipped_ext[ext] = skipped_ext.get(ext, 0) + 1
                continue
            copy(src, os.path.join(dst_root, os.path.relpath(src, src_root)), mode)


for d in sorted(os.listdir(SRC)):
    if os.path.isdir(os.path.join(SRC, d)):
        import_tree(os.path.join(SRC, d), os.path.join(REPO, "Source", d))
for f in SOURCE_ROOT_FILES:
    copy(os.path.join(SRC, f), os.path.join(REPO, "Source", f), classify(f) or "raw")
for src, dst in THIRDPARTY_DIRS.items():
    import_tree(os.path.join(EPIC, "Development", "External", src), os.path.join(REPO, "Thirdparty", dst))
for d in ENGINE_DIRS:
    import_tree(os.path.join(EPIC, "engine", d), os.path.join(REPO, "Engine", d))

print(f"imported: {stats['lf']} LF-normalised, {stats['raw']} byte-for-byte; skipped {stats['skipped']} binary files")
print("skipped by extension:", ", ".join(f"{k}:{v}" for k, v in sorted(skipped_ext.items(), key=lambda kv: -kv[1])))
