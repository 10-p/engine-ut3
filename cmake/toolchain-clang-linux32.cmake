# toolchain-clang-linux32.cmake — a 32-bit (i686) Linux binary on an x86-64 Linux host, with Clang.
#
# 32-bit like the Windows build: the 2008 engine, the retail bytecode and the native class layouts the retail
# script packages give are 32-bit (and so is wasm32, the last target). Needs the multilib C/C++ runtime
# (libc6-dev-i386, lib32stdc++) and, for the drivers, the i386 SDL2 and OpenAL development packages.
#
# Usage: `cmake --preset native`. The tools are found on PATH: `source ../env.sh`.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(CMAKE_C_COMPILER   clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_AR           llvm-ar)
set(CMAKE_RANLIB       llvm-ranlib)
set(CMAKE_C_FLAGS_INIT   "-m32")
set(CMAKE_CXX_FLAGS_INIT "-m32")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-m32")
# i386 libraries of the host's multiarch layout
set(CMAKE_LIBRARY_ARCHITECTURE i386-linux-gnu)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
