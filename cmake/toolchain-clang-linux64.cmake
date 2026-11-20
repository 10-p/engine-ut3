# toolchain-clang-linux64.cmake — a 64-bit (x86_64) Linux binary with Clang (preset native64).
#
# The engine at 64 bits: pointers are 8 bytes, and the script's bytecode keeps 4-byte object slots
# (SERIAL_POINTER_INDEX), so the retail packages' code reads as it is. Needs the system's SDL2 and OpenAL development
# packages of the host's own architecture.
#
# Usage: `cmake --preset native64`. The tools are found on PATH: `source ../env.sh`.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER   clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_AR           llvm-ar)
set(CMAKE_RANLIB       llvm-ranlib)
set(CMAKE_LIBRARY_ARCHITECTURE x86_64-linux-gnu)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
