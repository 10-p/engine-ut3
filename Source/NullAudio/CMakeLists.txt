# Audio device without output: in every build, on every platform.
ut3_package(NullAudio
  SOURCES
    Src/NullAudio.cpp
  DEPENDS Engine
)
