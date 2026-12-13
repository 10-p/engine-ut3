# ut3_game(<exe name> <GAMENAME value> <game packages...>)
#
# The game's executable, target launch-<exe name>, from the Launch sources, as Epic's PCLaunch-<Game> projects build theirs.
function(ut3_game NAME GAMENAME)
  set(EXE launch-${NAME})
  # LaunchMisc.cpp is the Windows crash dump (and Epic's wxWidgets application)
  if(WIN32)
    add_executable(${EXE} WIN32 Src/Launch.cpp Src/LaunchEngineLoop.cpp Src/LaunchMisc.cpp)
  elseif(ANDROID)
    # (Android: a library, lib<name>.so, whose SDL_main SDL's activity calls)
    add_library(${EXE} SHARED Src/Launch.cpp Src/LaunchEngineLoop.cpp)
  elseif(UT3_WITH_UNREALED)
    # (off Windows the file is the wxWidgets application only)
    add_executable(${EXE} Src/Launch.cpp Src/LaunchEngineLoop.cpp Src/LaunchMisc.cpp)
  else()
    add_executable(${EXE} Src/Launch.cpp Src/LaunchEngineLoop.cpp)
  endif()
  target_include_directories(${EXE} PRIVATE Inc Src ${CMAKE_SOURCE_DIR}/Source/Engine/Src)
  # CHECK_NATIVE_CLASS_SIZES: at start, every native class must have the size its script gives it
  target_compile_definitions(${EXE} PRIVATE GAMENAME=${GAMENAME} CHECK_NATIVE_CLASS_SIZES=1)
  set_target_properties(${EXE} PROPERTIES OUTPUT_NAME ${NAME} RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Binaries)
  set(_PKGS Core Engine GameFramework IpDrv UnrealScriptTest NullAudio ${ARGN})
  foreach(_OPT UnrealEd Editor WinDrv SDL2Drv SimpleGLDrv UT3GLDrv ALAudio D3D9Drv)
    if(TARGET ${_OPT})
      list(APPEND _PKGS ${_OPT})
    endif()
  endforeach()
  if(TARGET LibavMovie)
    list(APPEND _PKGS LibavMovie)
    target_compile_definitions(${EXE} PRIVATE UT3_WITH_LIBAVMOVIE=1)
  endif()
  target_link_libraries(${EXE} PRIVATE ${_PKGS})
  if(WIN32)
    # The icons (Epic's, by the numbers of Resources/resource.h: 119 the game's window, 112 the editor's as the
    # code asks for it, 120 as Epic's resource script names it; 1 is the game's again, so that it is the exe's own).
    # The toolchain has no resource compiler: the resource file (the icons and the dialog templates of
    # Resources/PCLaunch.rc) is written by tools/dev/mkres.py and given to the linker as it is.
    set(_RES ${CMAKE_BINARY_DIR}/ut3-icons.res)
    if(NOT TARGET ut3-icons)
      add_custom_command(OUTPUT ${_RES}
        COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/dev/mkres.py ${_RES}
          --dialogs ${CMAKE_CURRENT_SOURCE_DIR}/Resources/PCLaunch.rc ${CMAKE_CURRENT_SOURCE_DIR}/Resources/resource.h
          1 ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Envy.ico 112 ${CMAKE_CURRENT_SOURCE_DIR}/Resources/EnvyEditor.ico
          119 ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Envy.ico 120 ${CMAKE_CURRENT_SOURCE_DIR}/Resources/EnvyEditor.ico
        DEPENDS ${CMAKE_SOURCE_DIR}/tools/dev/mkres.py Resources/Envy.ico Resources/EnvyEditor.ico Resources/PCLaunch.rc Resources/resource.h)
      add_custom_target(ut3-icons DEPENDS ${_RES})
    endif()
    add_dependencies(${EXE} ut3-icons)
    target_link_options(${EXE} PRIVATE ${_RES})
    # (the exe names its debug information's file without a folder: Windows looks for it beside the exe)
    target_link_options(${EXE} PRIVATE "/PDBALTPATH:$<TARGET_PDB_FILE_NAME:${EXE}>")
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
    if(TARGET UnrealEd)
      # ConvexDecomposition is built from Thirdparty/; the sources name Epic's External/ path.
      target_link_options(${EXE} PRIVATE /nodefaultlib:../../External/ConvexDecomposition/Lib/ConvexDecomposition.lib)
      # What wxWidgets and the editor's dialogs take from Windows
      target_link_libraries(${EXE} PRIVATE comdlg32 winspool oleacc odbc32 msimg32 uxtheme)
    endif()
    # Epic's linker settings: a 3 MB stack, reserved and committed (the script compiler recurses deeply), and the
    # whole 32-bit address space.
    target_link_options(${EXE} PRIVATE /STACK:3145728,3145728 /LARGEADDRESSAWARE /NXCOMPAT)
  endif()
  if(UNIX AND NOT EMSCRIPTEN AND UT3_WITH_UNREALED)
    # The toolkit's libraries load the system's libpng, zlib, ogg and vorbis: the engine's own copies are the
    # program's alone and are not offered to them.
    target_link_options(${EXE} PRIVATE -Wl,--exclude-libs,libpng.a:libzlib.a:libogg.a:libvorbis.a)
  endif()
  if(EMSCRIPTEN)
    # The commandlet host: <Name>.js runs under Node on the real file system (commandlets, a server, the null
    # renderer). main() and the engine are on a thread, as they will be in a browser, so that threads the engine
    # starts come from the pool at once. Epic's 3 MB stack; threads get 2 MB (the default there is 64 KB).
    set_target_properties(${EXE} PROPERTIES SUFFIX ".js")
    target_link_options(${EXE} PRIVATE "SHELL:--pre-js ${CMAKE_SOURCE_DIR}/tools/web/crash-report.js"
      -sENVIRONMENT=node -sNODERAWFS=1 -sPROXY_TO_PTHREAD -sPTHREAD_POOL_SIZE=12 -sEXIT_RUNTIME=1
      -sSTACK_SIZE=3145728 -sDEFAULT_PTHREAD_STACK_SIZE=2097152
      -sINITIAL_MEMORY=536870912 -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=4294967296
      -sASSERTIONS=1 -sSTACK_OVERFLOW_CHECK=1)
  endif()
endfunction()

if(UT3_WITH_UNREALED)
  # With the editor the game brings its editor package.
  ut3_game(UT3 UTGAME UTGame UTEditor UWeb OnlineSubsystemGameSpy OnlineSubsystemPC)
else()
  ut3_game(UT3 UTGAME UTGame UWeb OnlineSubsystemGameSpy OnlineSubsystemPC)
endif()

if(EMSCRIPTEN)
  # The page build: the same engine linked for a browser, as the artifact the front end hosts
  # (docs/porting/analysis/frontend-target-survey.md): build-wasm/web/SDLLaunch.{js,wasm} and meta.json. The names
  # are the front end's. main() and the engine are on one thread, which owns the page's canvas and returns to its
  # event loop every frame (no Asyncify); files come from the host through WasmFS and the glue's shims.
  if(UT3_WITH_UNREALED)
    ut3_game(UT3Page UTGAME UTGame UTEditor UWeb OnlineSubsystemGameSpy OnlineSubsystemPC)
  else()
    ut3_game(UT3Page UTGAME UTGame UWeb OnlineSubsystemGameSpy OnlineSubsystemPC)
  endif()
  set(_PAGE launch-UT3Page)
  # The network driver is the page's alone: its ue_net_* imports come from the front end's glue (net-shim.js),
  # which the Node host does not have.
  target_link_libraries(${_PAGE} PRIVATE WebRTCDrv)
  target_compile_definitions(${_PAGE} PRIVATE UT3_WEB_PAGE=1 UT3_WITH_WEBRTCDRV=1)
  set_target_properties(${_PAGE} PROPERTIES OUTPUT_NAME SDLLaunch RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/web)
  file(STRINGS ${CMAKE_SOURCE_DIR}/vendor/glue/ue_abi.h _ABI_LINE REGEX "#define UE_ABI_VERSION")
  string(REGEX MATCH "[0-9]+" UT3_UE_ABI_VERSION "${_ABI_LINE}")
  set(_PAGE_FLAGS
    -sENVIRONMENT=web,worker -sPROXY_TO_PTHREAD -sPTHREAD_POOL_SIZE=8
    -sSTACK_SIZE=3145728 -sDEFAULT_PTHREAD_STACK_SIZE=2097152
    -sINITIAL_MEMORY=536870912 -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=2147483648
    -sOFFSCREENCANVAS_SUPPORT "-sOFFSCREENCANVASES_TO_PTHREAD=#canvas"
    -sFORCE_FILESYSTEM -sWASMFS
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sGL_ENABLE_GET_PROC_ADDRESS=1)
  # The shipping build (preset wasm-perf) has the highest optimization and none of the runtime's own checks; the
  # other one (preset wasm) keeps the checks, and is what the page loads for debugging. Both keep function names:
  # a crash's stack and a browser's profile are read by them.
  if(UT3_WEB_PERF)
    list(APPEND _PAGE_FLAGS -sASSERTIONS=0)
    set(_PAGE_OPT -O3 --profiling-funcs)
  else()
    list(APPEND _PAGE_FLAGS -sASSERTIONS=1 -sSTACK_OVERFLOW_CHECK=1)
    set(_PAGE_OPT ${UT3_WEB_OPT})
  endif()
  # (the Node host's options, set by ut3_game for every wasm executable, do not belong here; the property also
  # held the options every wasm link gets, which go back in)
  set_property(TARGET ${_PAGE} PROPERTY LINK_OPTIONS "")
  if(UT3_WITH_UNREALED)
    # The editor's page: the toolkit's page script (installed beside its wx-config by cmake/deps/wx/wasm-finish.cmake)
    # and the elements it draws on.
    get_filename_component(_WX_PREFIX ${UT3_WX_CONFIG} DIRECTORY)
    set(_WX_JS ${_WX_PREFIX}/../share/wx-wasm/wx.js)
    target_link_options(${_PAGE} PRIVATE "SHELL:--pre-js ${_WX_JS}" "SHELL:--pre-js ${CMAKE_SOURCE_DIR}/tools/web/editor-shell.js")
    # (what the toolkit's script takes from the module besides the page build's own list)
    set(_PAGE_RUNTIME_EXTRA ",'HEAP8','HEAP32','ccall'")
    set_property(TARGET ${_PAGE} APPEND PROPERTY LINK_DEPENDS ${_WX_JS} ${CMAKE_SOURCE_DIR}/tools/web/editor-shell.js)
  endif()
  target_link_options(${_PAGE} PRIVATE -pthread -fwasm-exceptions ${_PAGE_OPT} ${_PAGE_FLAGS}
    "-sEXPORTED_FUNCTIONS=['_main','_malloc','_free','_close','_ue_exec_command','_wasmfs_create_jsimpl_backend','_wasmfs_create_file','_ufront_wasmfs_register','_ufront_wasmfs_set_pending']"
    "-sEXPORTED_RUNTIME_METHODS=['callMain','stringToUTF8','UTF8ToString','HEAPU8','stackSave','stackAlloc','stackRestore','lengthBytesUTF8','PThread','FS'${_PAGE_RUNTIME_EXTRA}]"
    "-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=['$ueWorkerBoot']"
    "SHELL:--pre-js ${CMAKE_SOURCE_DIR}/tools/web/crash-report.js"
    "SHELL:--js-library ${CMAKE_SOURCE_DIR}/vendor/glue/wasmfs-shim.js"
    "SHELL:--js-library ${CMAKE_SOURCE_DIR}/vendor/glue/webgl-shim.js"
    "SHELL:--js-library ${CMAKE_SOURCE_DIR}/vendor/glue/net-shim.js"
    "SHELL:--js-library ${CMAKE_SOURCE_DIR}/vendor/glue/bgfile-shim.js"
    "SHELL:--js-library ${CMAKE_SOURCE_DIR}/vendor/glue/fsreader-shim.js"
    "SHELL:--js-library ${CMAKE_SOURCE_DIR}/vendor/glue/pagemovie-shim.js")
  target_include_directories(${_PAGE} PRIVATE ${CMAKE_SOURCE_DIR}/vendor/glue)
  # The page's log says when its engine was linked (a browser may still hold an older one): the time is written
  # before every link and goes into the module's JavaScript.
  add_custom_command(TARGET ${_PAGE} PRE_LINK
    COMMAND ${CMAKE_COMMAND} -DOUT=${CMAKE_BINARY_DIR}/web-build-stamp.js -P ${CMAKE_SOURCE_DIR}/cmake/WriteBuildStamp.cmake
    VERBATIM)
  target_link_options(${_PAGE} PRIVATE "SHELL:--pre-js ${CMAKE_BINARY_DIR}/web-build-stamp.js")
  set_property(TARGET ${_PAGE} APPEND PROPERTY LINK_DEPENDS
    ${CMAKE_SOURCE_DIR}/vendor/glue/wasmfs-shim.js ${CMAKE_SOURCE_DIR}/vendor/glue/webgl-shim.js
    ${CMAKE_SOURCE_DIR}/vendor/glue/net-shim.js ${CMAKE_SOURCE_DIR}/vendor/glue/bgfile-shim.js
    ${CMAKE_SOURCE_DIR}/vendor/glue/fsreader-shim.js ${CMAKE_SOURCE_DIR}/vendor/glue/pagemovie-shim.js
    ${CMAKE_SOURCE_DIR}/tools/web/crash-report.js)
  find_program(NODE_EXECUTABLE node REQUIRED)
  string(JOIN " " _PAGE_FLAGS_TEXT ${_PAGE_FLAGS})
  add_custom_command(TARGET ${_PAGE} POST_BUILD
    COMMAND ${NODE_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/web/emit-artifact-meta.mjs
      --out=$<TARGET_FILE_DIR:${_PAGE}> --abi=${UT3_UE_ABI_VERSION} --emcc=${EMSCRIPTEN_VERSION} "--flags=${_PAGE_FLAGS_TEXT}"
    COMMENT "Writing the page artifact's meta.json" VERBATIM)
endif()
