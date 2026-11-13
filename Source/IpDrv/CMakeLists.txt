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
    Src/UnSocketBSD.cpp
    Src/UnSocketWin.cpp
    Src/UnStatsNotifyProviders_UDP.cpp
  DEPENDS Engine
)
