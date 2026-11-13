# toolchain-clang-msvc.cmake — cross-compile a Windows binary from Linux with Clang in MSVC-compatible mode.
#
# clang-cl and lld-link produce binaries with the Microsoft C++ ABI, so the engine links the binary-only SDKs it
# was written against (PhysX 2.7, Bink, D3DX). The Microsoft CRT and Windows SDK headers and import libraries
# come from an xwin "splat" directory, UT3_XWIN (see BUILD.md).
#
# 32-bit (i686) by default: the 2008 engine and the retail bytecode are 32-bit.
#
# Usage: `cmake --preset windows-min` (the presets point here). The tools are found on PATH: `source ../env.sh`.

set(CMAKE_SYSTEM_NAME Windows)
set(UT3_MSVC_ARCH "x86" CACHE STRING "Windows target architecture: x86 or x86_64")
if(UT3_MSVC_ARCH STREQUAL "x86")
  set(CMAKE_SYSTEM_PROCESSOR x86)
  set(_UT3_TRIPLE i686-pc-windows-msvc)
else()
  set(CMAKE_SYSTEM_PROCESSOR AMD64)
  set(_UT3_TRIPLE x86_64-pc-windows-msvc)
endif()

if(NOT UT3_XWIN)
  set(UT3_XWIN "$ENV{UT3_XWIN}")
endif()
if(NOT EXISTS "${UT3_XWIN}/crt/include")
  message(FATAL_ERROR "UT3_XWIN (${UT3_XWIN}) is not an xwin splat directory: source env.sh, or pass -DUT3_XWIN=")
endif()
set(UT3_XWIN "${UT3_XWIN}" CACHE PATH "xwin splat directory with the Microsoft CRT and Windows SDK")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES UT3_XWIN UT3_MSVC_ARCH)

set(CMAKE_C_COMPILER   clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_C_COMPILER_TARGET   ${_UT3_TRIPLE})
set(CMAKE_CXX_COMPILER_TARGET ${_UT3_TRIPLE})
set(CMAKE_LINKER lld-link)
set(CMAKE_AR     llvm-lib)
# No manifest tool and no resource compiler in this toolchain: the exes carry no embedded manifest.
set(CMAKE_MT "")

set(_UT3_INC "/imsvc ${UT3_XWIN}/crt/include /imsvc ${UT3_XWIN}/sdk/include/ucrt /imsvc ${UT3_XWIN}/sdk/include/um /imsvc ${UT3_XWIN}/sdk/include/shared")
set(CMAKE_C_FLAGS_INIT   "${_UT3_INC}")
set(CMAKE_CXX_FLAGS_INIT "${_UT3_INC}")
set(_UT3_LIB "/libpath:${UT3_XWIN}/crt/lib/${UT3_MSVC_ARCH} /libpath:${UT3_XWIN}/sdk/lib/ucrt/${UT3_MSVC_ARCH} /libpath:${UT3_XWIN}/sdk/lib/um/${UT3_MSVC_ARCH} /manifest:no")
set(CMAKE_EXE_LINKER_FLAGS_INIT    "${_UT3_LIB}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_UT3_LIB}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_UT3_LIB}")

# The static CRT: the exe needs no Visual C++ redistributable beside it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

set(CMAKE_FIND_ROOT_PATH "${UT3_XWIN}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
