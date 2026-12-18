@echo off
rem Plays a map saved by the editor (UnrealEd.bat): PlayMap.bat <map name> [switches]
rem   PlayMap.bat DM-MyMap
rem   PlayMap.bat "DM-MyMap?NumPlay=4"
if "%~1"=="" (echo usage: PlayMap.bat ^<map name^> [switches] & exit /b 2)
cd /d "%~dp0Binaries"
start "" UT3.exe %* -USERDIR=..\EditorUser -useunpublished
