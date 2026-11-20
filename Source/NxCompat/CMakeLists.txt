# NxCompat: the PhysX 2 calls of the engine's physics code, given by PhysX 3.4 from source (Thirdparty/PhysX34).
# The implementation sees PhysX's headers and this package's own, nothing of the engine's, and is compiled with
# PhysX's flags (the physx34 target's interface).
add_library(NxCompat STATIC
  Src/NxCompatSDK.cpp
  Src/NxCompatScene.cpp
  Src/NxCompatActor.cpp
  Src/NxCompatJoint.cpp
  Src/NxCompatWheel.cpp
  Src/NxCompatCloth.cpp)
target_include_directories(NxCompat PUBLIC Inc)
target_compile_definitions(NxCompat INTERFACE USE_QUICKLOAD_CONVEX=0 SUPPORT_DOUBLE_BUFFERING=0)
if(MSVC)
  target_compile_options(NxCompat PRIVATE /GR- /EHs-c- /clang:-fno-strict-aliasing)
  target_compile_definitions(NxCompat PRIVATE _HAS_EXCEPTIONS=0)
else()
  target_compile_options(NxCompat PRIVATE -fno-exceptions -fno-rtti -fno-strict-aliasing)
endif()
target_link_libraries(NxCompat PRIVATE physx34)
