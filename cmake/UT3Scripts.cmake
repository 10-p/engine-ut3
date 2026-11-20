#=============================================================================
# UT3Scripts.cmake -- the script patches as part of the build (patches/README.md).
#
# The game's logic is UnrealScript in the game folder's own packages, which the engine runs as they are. A change
# to it is a patch set (patches/<set>): diffs of the script tree. From the chosen sets a Linux host build makes
#
#   <build>/ScriptPatches/out/<Package>.bin              what the sets change in a package (tools/scripts/scriptbuild.py)
#   <build>/ScriptPatches/out/Localization/<LANG>/...    the localized text the sets bring
#
# which a game folder takes as UTGame/ScriptPatches/: the engine applies a patch to the package in memory when it
# loads it (Source/Core/Inc/UT3ScriptPatches.h). Without them the game runs the game folder's script unchanged.
#
# The patches need the game (its packages are what they are made for), UT3_GAME_DIR, and a build that runs on the
# host and has the script compiler. Every other build takes the host build's (the presets' build-native).
#=============================================================================

option(UT3_SCRIPT_PATCHES "Build the script patches of patches/ into <build>/ScriptPatches/out (a Linux host build with UT3_GAME_DIR)" ON)
set(UT3_SCRIPT_PATCH_SETS "default" CACHE STRING
    "Script patch sets to build, a ;- or ,-separated list of patches/sets.txt names (default: the sets marked on there)")
set(UT3_GAME_DIR "" CACHE PATH
    "The game folder (tools/cook.py's output), whose script packages the script patches are made for")

if(UT3_SCRIPT_PATCHES)
  set(_GAME "${UT3_GAME_DIR}")
  if(NOT _GAME AND EXISTS "${CMAKE_SOURCE_DIR}/../ut3-assets/UTGame/CookedPC/UTGame.u")
    # (the work folder's own link to the game folder)
    set(_GAME "${CMAKE_SOURCE_DIR}/../ut3-assets")
  endif()
  # (a preset for Linux on x86 runs on a Linux host, 32-bit or 64-bit: the build can use its own UT3)
  if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR EMSCRIPTEN OR NOT UT3_WITH_EDITOR_COMMANDLETS)
    message(STATUS "Script patches: not built by this preset (the Linux host presets build them)")
  elseif(NOT _GAME)
    message(STATUS "Script patches: not built, UT3_GAME_DIR is not set (the game folder they are made for)")
  else()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    string(REPLACE ";" "," _SETS "${UT3_SCRIPT_PATCH_SETS}")
    file(GLOB_RECURSE _PATCH_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/patches/*)
    file(GLOB _SCRIPT_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Source/*/Classes/*.uc ${CMAKE_SOURCE_DIR}/Source/*/*.uci)
    file(GLOB _SCRIPT_TOOLS ${CMAKE_SOURCE_DIR}/tools/scripts/*.py ${CMAKE_SOURCE_DIR}/tools/dev/upk.py ${CMAKE_SOURCE_DIR}/tools/dev/ucode.py)
    set(_OUT ${CMAKE_BINARY_DIR}/ScriptPatches)
    # (the game's own script packages: another game folder, or another build of the game, makes other patches)
    add_custom_command(
      OUTPUT ${_OUT}/stamp
      COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/scripts/scriptbuild.py
              --binary ${CMAKE_BINARY_DIR}/Binaries/UT3 --game ${_GAME} --work ${_OUT}/work --out ${_OUT}/out --sets ${_SETS}
      COMMAND ${CMAKE_COMMAND} -E touch ${_OUT}/stamp
      DEPENDS ${_PATCH_FILES} ${_SCRIPT_FILES} ${_SCRIPT_TOOLS} ${_GAME}/UTGame/CookedPC/UTGame.u
      COMMENT "Script patches: ${_SETS} for ${_GAME}"
      VERBATIM)
    add_custom_target(script-patches ALL DEPENDS ${_OUT}/stamp)
    # (the build's own UT3 compiles the scripts; a new UT3 alone makes no new patch)
    add_dependencies(script-patches launch-UT3)
    message(STATUS "Script patches: sets ${_SETS} for ${_GAME} -> ${_OUT}/out")
  endif()
endif()
