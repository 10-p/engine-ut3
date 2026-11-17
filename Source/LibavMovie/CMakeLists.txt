# The full-screen movie player on FFmpeg's decoding libraries and dav1d: static libraries of the build's target,
# made by tools/dev/build-ffmpeg.sh in <work>/toolchains/ffmpeg-<target> (UT3_LIBAV_DIR).
ut3_package(LibavMovie
  SOURCES
    Src/LibavMovie.cpp
  DEPENDS Engine
)
target_include_directories(LibavMovie PRIVATE ${UT3_LIBAV_DIR}/include)
set(_L ${UT3_LIBAV_DIR}/lib)
set(_LIBAV ${_L}/libavformat.a ${_L}/libavcodec.a ${_L}/libswscale.a ${_L}/libswresample.a ${_L}/libavutil.a)
if(WIN32)
  target_link_libraries(LibavMovie PUBLIC ${_LIBAV} ${_L}/dav1d.lib bcrypt ole32 user32)
elseif(EMSCRIPTEN)
  target_link_libraries(LibavMovie PUBLIC ${_LIBAV} ${_L}/libdav1d.a)
else()
  target_link_libraries(LibavMovie PUBLIC ${_LIBAV} ${_L}/libdav1d.a m atomic pthread)
endif()
