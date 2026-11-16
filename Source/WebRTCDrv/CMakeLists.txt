# The browser's network driver: engine packets over the front end's WebRTC data channels (vendor/glue/net-shim.js
# forwards the ue_net_* imports of vendor/glue/ue_abi.h to @ufront/glue). Web build only: natively the game keeps
# IpDrv.TcpNetDriver, and the driver has no transport outside a browser.
if(NOT EMSCRIPTEN)
  return()
endif()
ut3_package(WebRTCDrv
  SOURCES
    Src/WebRTCDrv.cpp
    Src/WebRTCNetDriver.cpp
    Src/WebRTCConnection.cpp
    Src/WebRTCLan.cpp
  INCLUDES ${CMAKE_SOURCE_DIR}/vendor/glue
  DEPENDS Engine IpDrv
)
