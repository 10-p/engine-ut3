ut3_package(Core PCH Inc/CorePrivate.h
  SOURCES
    Src/BestFitAllocator.cpp
    Src/BitArray.cpp
    Src/Color.cpp
    Src/Core.cpp
    Src/Distributions.cpp
    Src/FCallbackDevice.cpp
    Src/FConfigCacheIni.cpp
    Src/FFileManagerGeneric.cpp
    Src/FFileManagerUnix.cpp
    Src/FFileManagerWindows.cpp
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
    Src/UnAsyncLoadingUnix.cpp
    Src/UnAsyncLoadingWindows.cpp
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
    Src/UnStats.cpp
    Src/UnStatsNotifyProviders.cpp
    Src/UnStatsNotifyProvidersBase.cpp
    Src/UnThreadingBase.cpp
    Src/UnThreadingWindows.cpp
    Src/UnUnix.cpp
    Src/UnVcWin32.cpp
  INCLUDES
    ${CMAKE_SOURCE_DIR}/Source/Engine/Inc
  DEPENDS zlib lzopro png
)

# With Direct3D the SSE math header takes its matrix inverse from D3DX, as Epic's build does.
if(TARGET d3dx9)
  target_link_libraries(Core PUBLIC d3dx9)
endif()
