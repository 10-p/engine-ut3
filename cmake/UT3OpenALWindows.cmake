# The OpenAL the Windows builds play through: ALAudio asks for OpenAL32.dll by name at run time (AL_DLL), so the build
# needs that DLL beside the exe and nothing at link time. It is OpenAL Soft's implementation (soft_oal.dll) from the
# project's own release of prebuilt Windows binaries, fetched (nothing binary is kept in the repository), as the
# sibling engines take it. Without it the game plays no sound and says so.
include(FetchContent)
set(UT3_OPENAL_WINDOWS_VERSION "1.25.2" CACHE STRING "OpenAL Soft release whose Windows binaries the build takes")
set(UT3_OPENAL_WINDOWS_SHA256 "67a0c4b800bd860c93c04f38caf8cbe4875f9c84700ac430efc451f70e265434" CACHE STRING
  "SHA-256 of openal-soft-<version>-bin.zip")
FetchContent_Declare(OpenALWindows
  URL "https://github.com/kcat/openal-soft/releases/download/${UT3_OPENAL_WINDOWS_VERSION}/openal-soft-${UT3_OPENAL_WINDOWS_VERSION}-bin.zip"
  URL_HASH "SHA256=${UT3_OPENAL_WINDOWS_SHA256}"
  DOWNLOAD_DIR ${UT3_DOWNLOAD_DIR}
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(OpenALWindows)
if(UT3_MSVC_ARCH STREQUAL "x86")
  set(_dir Win32)
else()
  set(_dir Win64)
endif()
set(_dll "${openalwindows_SOURCE_DIR}/bin/${_dir}/soft_oal.dll")
if(NOT EXISTS "${_dll}")
  message(FATAL_ERROR "OpenAL Soft's Windows binaries: bin/${_dir}/soft_oal.dll is not in the archive")
endif()
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/Binaries")
file(COPY_FILE "${_dll}" "${CMAKE_BINARY_DIR}/Binaries/OpenAL32.dll" ONLY_IF_DIFFERENT)
