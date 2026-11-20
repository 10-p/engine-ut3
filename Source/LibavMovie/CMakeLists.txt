# The full-screen movie player on FFmpeg's decoding libraries and dav1d, static libraries of the build's target
# (cmake/UT3Libav.cmake).
ut3_package(LibavMovie
  SOURCES
    Src/LibavMovie.cpp
  DEPENDS Engine
)
target_link_libraries(LibavMovie PUBLIC ut3_libav)
if(TARGET ut3_ffmpeg)
  add_dependencies(LibavMovie ut3_ffmpeg)
endif()
