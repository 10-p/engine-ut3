# The socket layer: Epic's Winsock file, or its BSD sockets file.
if(WIN32)
  set(_IPDRV_SOCKETS Src/UnSocketWin.cpp)
else()
  set(_IPDRV_SOCKETS Src/UnSocketBSD.cpp)
endif()

ut3_package(IpDrv PCH Inc/UnIpDrv.h
  SOURCES
    Src/FDebugServer.cpp
    Src/FMultiThreadedRingBuffer.cpp
    Src/FRemotePropagator.cpp
    Src/FRemotePropagatorNet.cpp
    Src/HTTPDownload.cpp
    Src/InternetLink.cpp
    Src/IpDrv.cpp
    Src/OnlineGameInterfaceImpl.cpp
    Src/OnlineSubsystemCommonImpl.cpp
    Src/TcpNetDriver.cpp
    Src/UnSocket.cpp
    ${_IPDRV_SOCKETS}
    Src/UnStatsNotifyProviders_UDP.cpp
  DEPENDS Engine
)
