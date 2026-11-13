#!/usr/bin/env python3
"""List what one of Epic's Visual Studio 2005 projects compiles.

  tools/dev/vcproj-sources.py Source/Core/Core.vcproj [--config "Release|Win32"]

Prints the C/C++ files built in that configuration (files marked ExcludedFromBuild are left out), the include
directories, the preprocessor definitions and the precompiled header. Used to write the packages' CMakeLists.txt.
"""
import re
import sys
import xml.etree.ElementTree as ET

path = sys.argv[1]
config = sys.argv[sys.argv.index("--config") + 1] if "--config" in sys.argv else "Release|Win32"
root = ET.fromstring(open(path, "rb").read().decode("latin-1").split("?>", 1)[1])

for cfg in root.iter("Configuration"):
    if cfg.get("Name") != config:
        continue
    for tool in cfg.iter("Tool"):
        if tool.get("Name") == "VCCLCompilerTool":
            print("includes:", tool.get("AdditionalIncludeDirectories", ""))
            print("defines:", tool.get("PreprocessorDefinitions", ""))
            print("pch:", tool.get("PrecompiledHeaderThrough", ""))
        if tool.get("Name") in ("VCLinkerTool", "VCLibrarianTool") and tool.get("AdditionalDependencies"):
            print("libs:", tool.get("AdditionalDependencies"))

for f in root.iter("File"):
    rel = f.get("RelativePath").replace("\\", "/")
    rel = re.sub(r"^\./", "", rel)
    if not rel.lower().endswith((".cpp", ".c")):
        continue
    excluded = any(fc.get("Name") == config and fc.get("ExcludedFromBuild") == "true" for fc in f.iter("FileConfiguration"))
    nopch = any(fc.get("Name") == config and any(t.get("UsePrecompiledHeader") == "0" for t in fc.iter("Tool"))
                for fc in f.iter("FileConfiguration"))
    print(("excluded " if excluded else "source ") + rel + (" nopch" if nopch else ""))
