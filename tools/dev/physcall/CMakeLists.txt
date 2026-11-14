# physcall: single PhysX 2 calls and the numbers they give, built over the layer (Source/NxCompat on PhysX 3.4).
# The same source against the PhysX 2.7.3 SDK is built by tools/dev/physcall/run.sh. Not part of a normal build:
#   cmake --build build-native --target physcall
add_executable(physcall EXCLUDE_FROM_ALL physcall.cpp)
target_compile_options(physcall PRIVATE -fno-exceptions -fno-rtti)
target_link_libraries(physcall PRIVATE NxCompat physx34)
set_target_properties(physcall PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
