# physcall: single PhysX 2 calls and the numbers they give, built over the layer (Source/NxCompat on PhysX 3.4).
# The same source against the PhysX 2.7.3 SDK is built by tools/dev/physcall/run.sh. Not part of a normal build:
#   cmake --build build-native --target physcall       (build-wasm: a program for node)
add_executable(physcall EXCLUDE_FROM_ALL physcall.cpp)
target_compile_options(physcall PRIVATE -fno-exceptions -fno-rtti)
target_link_libraries(physcall PRIVATE NxCompat physx34)
set_target_properties(physcall PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
if(EMSCRIPTEN)
  # (the page's build of the same calls, run under node: tools/dev/physcall/run.sh with UT3_BUILD=build-wasm)
  set_target_properties(physcall PROPERTIES SUFFIX .js)
  target_link_options(physcall PRIVATE -sENVIRONMENT=node,worker -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1 -sPTHREAD_POOL_SIZE=4 -sNODERAWFS=1)
endif()
