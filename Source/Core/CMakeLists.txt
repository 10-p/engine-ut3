# The platform layer: Epic's Windows files, or its Unix files with the 16-bit string functions.
if(WIN32)
  set(_CORE_PLATFORM
    Src/FFileManagerWindows.cpp
    Src/UnAsyncLoadingWindows.cpp
    Src/UnThreadingWindows.cpp
    Src/UnVcWin32.cpp)
else()
  set(_CORE_PLATFORM
    Src/FFileManagerUnix.cpp
    Src/UnAsyncLoadingUnix.cpp
    Src/UnTChar16.cpp
    Src/UnUnix.cpp
    Src/UnOperatorNew.cpp
    Src/UnThreadingUnix.cpp)
endif()

ut3_package(Core PCH Inc/CorePrivate.h
  SOURCES
    ${_CORE_PLATFORM}
    Src/BestFitAllocator.cpp
    Src/BitArray.cpp
    Src/Color.cpp
    Src/Core.cpp
    Src/Distributions.cpp
    Src/FCallbackDevice.cpp
    Src/FConfigCacheIni.cpp
    Src/FFileManagerGeneric.cpp
    Src/FMallocProfiler.cpp
    Src/FMallocProxySimpleTag.cpp
    Src/PerfCounter.cpp
    Src/PerfMem.cpp
    Src/SavePackage.cpp
    Src/ScopedDebugInfo.cpp
    Src/SHMath.cpp
    Src/StackTracker.cpp
    Src/TrackAllocSections.cpp
    Src/UExporter.cpp
    Src/UFactory.cpp
    Src/UHelpCommandlet.cpp
    Src/UnAnsi.cpp
    Src/UT3CoreNatives.cpp
    Src/UnArchive.cpp
    Src/UnAsyncLoading.cpp
    Src/UnAsyncWork.cpp
    Src/UnBits.cpp
    Src/UnBulkData.cpp
    Src/UnClass.cpp
    Src/UnCoreNative.cpp
    Src/UnCoreNet.cpp
    Src/UnCorSc.cpp
    Src/UnGUID.cpp
    Src/UnLinker.cpp
    Src/UnMath.cpp
    Src/UnMem.cpp
    Src/UnMisc.cpp
    Src/UnName.cpp
    Src/UnObj.cpp
    Src/UnObjectRedirector.cpp
    Src/UnObjGC.cpp
    Src/UnObjVer.cpp
    Src/UnOutputDevices.cpp
    Src/UnProp.cpp
    Src/UnScriptPatcher.cpp
    Src/UT3ContentDonors.cpp
    Src/UT3ScriptPatches.cpp
    Src/UnStats.cpp
    Src/UnStatsNotifyProviders.cpp
    Src/UnStatsNotifyProvidersBase.cpp
    Src/UnThreadingBase.cpp
  INCLUDES
    ${CMAKE_SOURCE_DIR}/Source/Engine/Inc
  DEPENDS zlib lzopro png zstddec
)

# Engine.h, which some of Core's files read (the Unix platform's through IpDrv), names the FaceFX SDK's headers.
if(UT3_WITH_FACEFX)
  target_include_directories(Core PRIVATE ${CMAKE_SOURCE_DIR}/Thirdparty/FaceFX/FxSDK/Inc)
endif()

# With Direct3D the SSE math header takes its matrix inverse from D3DX, as Epic's build does.
if(TARGET d3dx9)
  target_link_libraries(Core PUBLIC d3dx9)
endif()
