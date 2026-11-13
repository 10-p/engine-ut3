# ut3_game(<exe name> <GAMENAME value> <game packages...>)
#
# One executable per game, target launch-<exe name>, from the same Launch sources, as Epic's PCLaunch-<Game> projects build them.
function(ut3_game NAME GAMENAME)
  set(EXE launch-${NAME})
  # LaunchMisc.cpp is the Windows crash dump (and Epic's wxWidgets application)
  if(WIN32)
    add_executable(${EXE} WIN32 Src/Launch.cpp Src/LaunchEngineLoop.cpp Src/LaunchMisc.cpp)
  else()
    add_executable(${EXE} Src/Launch.cpp Src/LaunchEngineLoop.cpp)
  endif()
  target_include_directories(${EXE} PRIVATE Inc Src ${CMAKE_SOURCE_DIR}/Source/Engine/Src)
  # CHECK_NATIVE_CLASS_SIZES: at start, every native class must have the size its script gives it
  target_compile_definitions(${EXE} PRIVATE GAMENAME=${GAMENAME} CHECK_NATIVE_CLASS_SIZES=1)
  set_target_properties(${EXE} PROPERTIES OUTPUT_NAME ${NAME} RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Binaries)
  set(_PKGS Core Engine GameFramework IpDrv UnrealScriptTest NullAudio ${ARGN})
  foreach(_OPT Editor WinDrv SDL2Drv UT3GLDrv ALAudio D3D9Drv)
    if(TARGET ${_OPT})
      list(APPEND _PKGS ${_OPT})
    endif()
  endforeach()
  target_link_libraries(${EXE} PRIVATE ${_PKGS})
  if(WIN32)
    target_link_libraries(${EXE} PRIVATE ws2_32 winmm comctl32 dbghelp psapi iphlpapi powrprof shell32 ole32 oleaut32
      uuid advapi32 user32 gdi32 version rpcrt4 shlwapi imm32 dinput8 dxguid xinput d3d9 wininet urlmon faultrep crypt32
      wtsapi32)
    # The libraries are named here; the sources' #pragma comment(lib) spellings do not all exist on a
    # case-sensitive file system, and libpng is built from Thirdparty/.
    target_link_options(${EXE} PRIVATE /nodefaultlib:Faultrep.lib /nodefaultlib:Crypt32.lib /nodefaultlib:WtsApi32.lib
      /nodefaultlib:Iphlpapi.lib /nodefaultlib:Imm32.lib /nodefaultlib:libpng.lib /errorlimit:0)
    if(TARGET physx2)
      # PhysX is linked through the physx2 target; the sources name Epic's External/ paths.
      target_link_options(${EXE} PRIVATE /nodefaultlib:../../External/PhysX/SDKs/lib/win32/NxCooking.lib
        /nodefaultlib:../../External/PhysX/SDKs/lib/win32/PhysXLoader.lib
        /nodefaultlib:../../External/PhysX/SDKs/lib/win32/NxQuickLoad.lib /nodefaultlib:DelayImp.lib)
      # Delay-loaded as in Epic's projects: InitGameRBPhys picks the loader DLL (installed or PhysXLocal/) itself.
      target_link_libraries(${EXE} PRIVATE delayimp)
      target_link_options(${EXE} PRIVATE /DELAYLOAD:PhysXLoader.dll)
    endif()
    # Epic's linker settings: a 3 MB stack, reserved and committed (the script compiler recurses deeply), and the
    # whole 32-bit address space.
    target_link_options(${EXE} PRIVATE /STACK:3145728,3145728 /LARGEADDRESSAWARE /NXCOMPAT)
  endif()
endfunction()

ut3_game(UT3 UTGAME UTGame UWeb OnlineSubsystemGameSpy OnlineSubsystemPC)
ut3_game(ExampleGame EXAMPLEGAME ExampleGame OnlineSubsystemPC)
