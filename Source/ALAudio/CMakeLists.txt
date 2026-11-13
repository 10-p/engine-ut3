ut3_package(ALAudio PCH Src/ALAudioPrivate.h
  SOURCES
    Src/ALAudio.cpp
    Src/ALAudioDecompress.cpp
    Src/ALAudioDevice.cpp
    Src/ALAudioEffects.cpp
  DEPENDS Engine openal_headers vorbis
)

# Thirdparty/libvorbis is the original Xiph library, not Epic's variant with shorter argument lists.
target_compile_definitions(ALAudio PRIVATE UT3_XIPH_VORBISFILE=1)
