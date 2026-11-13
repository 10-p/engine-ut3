ut3_package(WinDrv PCH Inc/WinDrv.h
  SOURCES
    Src/BaseDevice.cpp
    Src/CompatibilityEvaluator.cpp
    Src/HardwareID.cpp
    Src/VideoDevice.cpp
    Src/WinClient.cpp
    Src/WinDrv.cpp
    Src/WinSplash.cpp
    Src/WinViewport.cpp
    Src/XnaForceFeedbackManager.cpp
  DEPENDS Engine NullAudio
)
