# SDL 2 for the Windows builds

Headers and the 32-bit Windows import library and DLL of SDL 2.30.2 (zlib licence, `COPYING.txt`), as libsdl.org
publishes them in `SDL2-devel-2.30.2-VC.zip`; copied from the neighbouring `engine-unreal1` tree. Used by the
Windows presets that build `SDL2Drv` (`UT3_WITH_SDL2`); `SDL2.dll` goes beside the exe (`tools/dev/mkrun.sh`
copies it). The Linux build uses the system's SDL 2 and takes nothing from here.
