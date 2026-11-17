Build @COMMIT@ of @DATE@. The game's content is the retail game's (patch 2.1 with the Titan Pack), unmodified.
The executables are built from one portable source with Clang; they replace retail's UT3.exe and nothing else.

Start
-----
  Windows:  Binaries\UT3.exe                 the game
            Binaries\UT3.com <arguments>     the same from a console window, with the log printed there
  Linux:    ./UT3-linux.sh [map] [switches]  (or: cd Binaries && ./UT3)
                                             needs the 32-bit SDL 2 and OpenAL Soft libraries of the system
                                             (Debian and Ubuntu: libsdl2-2.0-0:i386 libopenal1:i386) and a
                                             32-bit OpenGL driver

Copy the whole folder anywhere you can write to (not under Program Files) and start it from there. Nothing is
installed and nothing outside this folder is touched: inis, profiles, saves, logs, screenshots, the local shader
cache and the OpenGL program cache all stay in UTGame\. Your retail installation and its profile in My Documents
are not used. Windows may ask about an unsigned program the first time. Both systems can use the same folder.

No product key is asked for: the key only existed for the GameSpy service, which is gone.

What to expect
--------------
Works: the menus, Instant Action and Campaign start, all 66 maps, bots, the HUD, sound (OpenAL), published mods
(see below), SpeedTree trees, facial animation (FaceFX), the movies (the start-up logos, the loading screens and
the campaign's cinematics with their subtitles: retail's Bink files, decoded by FFmpeg), physics (PhysX 2.7 on
Windows; on Linux PhysX 3.4 behind the same calls: vehicles drive and ragdolls fall, handling is close to Windows'
but not identical, and there is no cloth).
Not there yet: online play and the server browser (LAN only), game controllers.

Every character and every chapter of the campaign can be offered from the start, without playing for them:
  -ini:Game:[UTGame.UTProfileSettings]:bUnlockAll=True     for one run (or bUnlockAll=True in that section of
                                                            UTGame\Config\UTGame.ini to keep it)
Nothing is written into the profile: without the switch the profile's own progress applies again.

Vehicles (physics)
------------------
Windows drives on PhysX 2.7, as retail does; Linux on PhysX 3.4 behind the same calls, with a wheel model fitted
to recordings of the Windows build. To judge how the vehicles feel, alone on a map with them:
  ./UT3-linux.sh "VCTF-Sandstorm?NumPlay=1?QuickStart=1"         a vehicle capture-the-flag map
  ./UT3-linux.sh "WAR-Torlan?NumPlay=1?QuickStart=1"             Warfare, Axon vehicles
  ./UT3-linux.sh "WAR-Torlan_Leviathan?NumPlay=1?QuickStart=1"   with the Leviathan
  ./UT3-linux.sh "WAR-TankCrossing?NumPlay=1?QuickStart=1"       tanks
  ./UT3-linux.sh "WAR-Downtown?NumPlay=1?QuickStart=1"           Necris vehicles
In the console (the tilde key or F10; Tab for one line) "summon UTGameContent.UTVehicle_Goliath_Content" puts any vehicle class in front of
you (Scorpion, Hellbender, Manta, Raptor, Cicada, SPMA, Paladin, Goliath, Leviathan, Viper, Nemesis, Fury,
DarkWalker, Scavenger, StealthBender, NightShade: UTVehicle_<name>_Content).
The same URLs after Binaries\UT3.exe on Windows give the reference to compare with. Known: wheeled cars and the
Goliath's driving and moving turns follow the reference closely; the Goliath turns too fast on the spot; hover
and flying vehicles, the Leviathan and the walkers have not been compared yet.

The editor (UnrealEd)
---------------------
  Linux:    ./UnrealEd.sh [map]              the Linux editor (Binaries/UT3Ed; needs the system's 32-bit GTK 3
                                             and SDL 2 libraries; its windows are X11 windows)
            ./UnrealEd-wine.sh [map]         the Windows editor under wine, for comparison (wine with 32-bit
                                             support; the first start makes a wine prefix, .wine in this folder)
  Windows:  UnrealEd.bat [map]               the Windows editor (Binaries\UT3.exe editor [map] with this
                                             folder's settings)
A map is made as in retail's editor: a builder brush, Brush > Add, actors from the right-click menu (a
PlayerStart at least), Build > Build All, File > Save As. Maps are saved under
EditorUser/UTGame/Unpublished/CookedPC/CustomMaps (the Save dialog shows UTGame/CookedPC/CustomMaps: the
editor's folder stands for it). Play a saved map:
  ./play-map.sh DM-MyMap                     the Linux game on it (Windows: PlayMap.bat DM-MyMap)
The game's own maps open (./UnrealEd.sh DM-Deck.ut3) but are cooked and cannot be saved. Cascade (the particle
editor) and COLLADA import and export are there; FaceFX Studio and source control are not. In a view: left drag
flies, right drag turns, both slide; a click selects, a right click opens the actor menu. The box at the bottom left
takes console commands (BRUSH ADD, ACTOR ADD CLASS=PlayerStart, MAP REBUILD ALLVISIBLE).
The Linux editor: a view takes keys while the pointer is over it. UnrealEd.sh starts it so that GTK decodes its
icons without its sandbox tool (the script says why and how to leave GTK to itself).

Window, input and renderer
--------------------------
Both systems use the same client (SDL 2) and the same renderer (OpenGL 3.3). On Windows the older ones are kept
for comparison:
  UT3.exe                      SDL 2 window and input, OpenGL                       (the default)
  UT3.exe -d3d9                SDL 2 window and input, Direct3D 9
  UT3.exe -windrv              the Windows client and Direct3D 9, as retail has them (the legacy stack)

Fullscreen (Alt+Enter, or the settings menu) is borderless: the window covers the screen at the screen's own
resolution, and the resolution you chose for the window is kept for when you leave fullscreen.
  -exclusivefullscreen         a display mode of the game's own instead; or in UTGame\Config\UTEngine.ini:
                               [SDL2Drv.SDL2Client]
                               BorderlessFullscreen=False
The window can be sized by its frame.

The first start with OpenGL on a machine takes longer (seconds to a minute): the driver compiles the game's
shader programs once and they are kept in UTGame\GLCache. A program the game has never drawn before still
causes one short stall when it first appears; it is remembered from then on. -noglcache runs without the cache.
  -nomsaa                      no multisampling, whatever the settings say
  -glcheck                     report OpenGL errors in the log
  -inputtrace                  log every window, key and mouse event (for reports about input or the window)

Switches that help when checking
--------------------------------
  UT3.exe DM-Deck?NumPlay=6?QuickStart=1        straight into a bot match
  UT3.exe DM-Deck?SpectatorOnly=1?NumPlay=0     a free camera on an empty map
  -windowed -ResX=1280 -ResY=720                window and size
  -CompatScale=1 ... -CompatScale=5             the game's quality bucket, lowest to highest
  -ini:Engine:[SystemSettings]:MaxMultisamples=1     set any ini value from the command line
                                                (-ini:<File>:[<Section>]:<Key>=<Value>; File: Engine, Game, Input, UI)
  -log                                          a log window (Windows)
  -usehomedir                                   use My Documents\My Games\Unreal Tournament 3 like retail does
                                                (your retail profile and the mods installed there)
  -USERDIR=<folder>                             use another folder for everything the game writes
(On Linux the same switches go after ./UT3; a map or URL comes first.)

Console (the tilde key or F10, or Tab for one line; T opens the say line):
  WHEREAMI                                      prints "x y z yaw pitch" of where you are
  TELEPORT x y z [yaw [pitch]]                  puts you exactly there: two people can look at the same view
  ToggleHUD, Pause, shot (F9: a screenshot in UTGame\ScreenShots)

Comparing with retail frame for frame: these executables and retail's accept
  -benchmark -dumpmovie -seconds=5
which runs at a fixed time step and saves every frame to UTGame\ScreenShots. With the same map, the same
-CompatScale and a spectator pinned by an exec file (-exec=pin.txt in Binaries, containing for example
"ToggleHUD" and "BugItGo 64 -768 -300 0 0 0"), frame N is the same moment in all of them.

Mods
----
Put a mod's files under UTGame\Published\CookedPC\ (what its readme says to put under
My Documents\My Games\Unreal Tournament 3\UTGame\Published\CookedPC), its inis in UTGame\Config and its
localization in UTGame\Localization. Or start with -usehomedir to use the mods already installed for retail.
Maps with their own materials compile shaders on first load, which takes a while once (up to a minute for a
map with many): on Linux with the engine's own compiler, on Windows with Direct3D's, so load such a map once
with -d3d9 there. Both keep what they compiled in the same file; the Windows build compiles again what the
Linux compiler wrote, and Linux uses what Windows wrote.

If something goes wrong
-----------------------
UTGame\Logs\Launch.log is the log of the last run; a crash on Windows also writes UTGame\Logs\unreal-*.dmp. Those
files, the command line and what you did are what is needed to look into it. UT3.pdb beside the exe gives
function names in the crash report: leave it there.
On Linux a crash, a failed assertion or an engine error prints a report on the terminal and into the log: what
stopped the program and at which address, the thread, the command line, and the stack with every function, its
source file and line. The names come from the debug information inside Binaries/UT3 and UT3Ed (do not strip
them) through addr2line (the binutils package); without addr2line the report has module offsets instead. The
whole report, from "=== Crash report ===" or "appError called" on, is what is needed. The editor's log is
EditorUser/UTGame/Logs/Launch.log.

Field of view (AutoFOV)
-----------------------
The game's field of view is the horizontal one, so on a wide screen the picture lost height (90 degrees showed
73.7 degrees of height at 4:3 but 58.7 at 16:9). AutoFOV, as in the sibling engines, widens the view on a screen
wider than 4:3 so that the height stays: 90 becomes 106.3 at 16:9 and 120.5 at 21:9; nothing changes at 4:3.
  UT3 ... -ini:Engine:[ufront.AutoFOV]:AutoFOV=0     off for one run (1 = always Hor+, 2 = the default)
  -UT3GLRENDERER | -SIMPLEGLRENDERER | -NULLRENDERER  on the command line: the renderer (full shaders, the simple
                                                      shaders, none). A renderer chosen this way is kept for the
                                                      next start, until another one is chosen.
  autofov off | horplus | adaptive                    in the console, for the session
[ufront.AutoFOV] in UTGame/Config/UTEngine.ini keeps it: AutoFOV, ReferenceAspect (1.333333),
SplitClampToFullScreen.
