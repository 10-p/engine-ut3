# physcall (tools/dev/physcall/physcall.cpp) for Windows against PhysX 2.7.3, the version the retail game ships:
# the 2.7.3 SDK's headers and import libraries made from the retail game's own DLLs
# (Thirdparty/PhysX2/def273). Built and run under wine by tools/dev/physcall/run.sh; the DLLs it loads are the
# retail game's, from ut3-retail-binaries/Binaries.
#
#   cmake -S tools/dev/physcall/windows -B <dir> -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-clang-msvc.cmake \
#         -DPHYSX273_SDK=<the SDK's SDKs folder>
cmake_minimum_required(VERSION 3.20)
project(physcall273w CXX)
get_filename_component(REPO ${CMAKE_CURRENT_SOURCE_DIR}/../../../.. ABSOLUTE)
set(PHYSX273_SDK "" CACHE PATH "the PhysX 2.7.3 SDK's SDKs folder (headers)")
foreach(_l PhysXLoader NxCooking)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/${_l}.lib
    COMMAND ${CMAKE_AR} /def:${REPO}/Thirdparty/PhysX2/def273/${_l}.def /machine:x86 /out:${CMAKE_BINARY_DIR}/${_l}.lib
    DEPENDS ${REPO}/Thirdparty/PhysX2/def273/${_l}.def VERBATIM)
endforeach()
add_custom_target(physx273_importlibs DEPENDS ${CMAKE_BINARY_DIR}/PhysXLoader.lib ${CMAKE_BINARY_DIR}/NxCooking.lib)
add_executable(physcall273w ${REPO}/tools/dev/physcall/physcall.cpp)
add_dependencies(physcall273w physx273_importlibs)
target_compile_definitions(physcall273w PRIVATE PHYSCALL_REAL WIN32 _WINDOWS _CRT_SECURE_NO_WARNINGS)
target_include_directories(physcall273w PRIVATE ${PHYSX273_SDK}/Physics/include ${PHYSX273_SDK}/Foundation/include
  ${PHYSX273_SDK}/PhysXLoader/include ${PHYSX273_SDK}/Cooking/Include)
target_compile_options(physcall273w PRIVATE /W0)
target_link_libraries(physcall273w PRIVATE ${CMAKE_BINARY_DIR}/PhysXLoader.lib ${CMAKE_BINARY_DIR}/NxCooking.lib)
