@echo off
rem Starts UnrealEd on this folder's content: UnrealEd.bat [map] [switches]
rem   UnrealEd.bat                 an empty map
rem   UnrealEd.bat DM-Deck.ut3     a map of the game (retail's maps are cooked: they open, they cannot be saved)
rem Maps are saved under EditorUser\UTGame\Unpublished\CookedPC\CustomMaps (the Save dialog shows
rem UTGame\CookedPC\CustomMaps: the editor's folder stands for it); its settings and logs are in EditorUser.
rem Play a saved map with PlayMap.bat <name>.
if not exist "%~dp0EditorUser" mkdir "%~dp0EditorUser"
if not exist "%~dp0UTGame\CookedPC\CustomMaps" mkdir "%~dp0UTGame\CookedPC\CustomMaps"
cd /d "%~dp0Binaries"
start "" UT3.exe editor %* -seekfreeloading -USERDIR=..\EditorUser -ini:Editor:[Directories]:UNR=..\UTGame\CookedPC\CustomMaps\
