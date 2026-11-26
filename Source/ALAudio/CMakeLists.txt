ut3_package(ALAudio PCH Src/ALAudioPrivate.h
  SOURCES
    Src/ALAudio.cpp
    Src/ALAudioDecompress.cpp
    Src/ALAudioDevice.cpp
    Src/ALAudioEffects.cpp
    Src/ALAudioMovie.cpp
  DEPENDS Engine openal_headers vorbis
)

# Thirdparty/libvorbis is the original Xiph library, not Epic's variant with shorter argument lists.
target_compile_definitions(ALAudio PRIVATE UT3_XIPH_VORBISFILE=1)

if(EMSCRIPTEN)
  # OpenAL Soft is linked in (root CMakeLists.txt); ALAudioWeb.cpp hands its functions to the device by name. That
  # file is OpenAL's own headers and nothing of the engine's.
  add_library(ALAudioWeb STATIC Src/ALAudioWeb.cpp)
  target_include_directories(ALAudioWeb PRIVATE Inc)
  target_link_libraries(ALAudioWeb PUBLIC OpenAL)
  target_link_libraries(ALAudio PUBLIC ALAudioWeb)
endif()

if(ANDROID)
  # (SDL's app events pause the output in the background: ALAudioDevice.cpp)
  target_link_libraries(ALAudio PRIVATE SDL2::SDL2)
endif()
