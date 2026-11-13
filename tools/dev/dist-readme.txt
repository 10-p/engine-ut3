Unreal Tournament 3 on engine-ut3 (Windows, 32-bit)
====================================================
Build @COMMIT@ of @DATE@. The game's content is the retail game's (patch 2.1 with the Titan Pack), unmodified.
The executable is built from portable source with Clang; it replaces retail's UT3.exe and nothing else.

Start
-----
  Binaries\UT3.exe                    the game
  Binaries\UT3.com <arguments>        the same from a console window, with the log printed there

Copy the whole folder anywhere you can write to (not under Program Files) and start it from there. Nothing is
installed and nothing outside this folder is touched: inis, profiles, saves, logs, screenshots and the local
shader cache all stay in UTGame\. Your retail installation and its profile in My Documents are not used.
Windows may ask about an unsigned program the first time.

No product key is asked for: the key only existed for the GameSpy service, which is gone.

What to expect
--------------
Works: the menus, Instant Action and Campaign start, all 66 maps, bots, the HUD, physics, sound (OpenAL),
published mods (see below).
Not there yet: online play and the server browser (LAN only), movies (start-up, loading screens and campaign
cinematics are skipped), facial animation, SpeedTree trees.

Switches that help when checking
--------------------------------
  UT3.exe DM-Deck?NumPlay=6?QuickStart=1        straight into a bot match
  UT3.exe DM-Deck?SpectatorOnly=1?NumPlay=0     a free camera on an empty map
  -windowed -ResX=1280 -ResY=720                window and size
  -CompatScale=1 ... -CompatScale=5             the game's quality bucket, lowest to highest
  -ini:Engine:[SystemSettings]:MaxMultisamples=1     set any ini value from the command line
                                                (-ini:<File>:[<Section>]:<Key>=<Value>; File: Engine, Game, Input, UI)
  -log                                          a log window
  -usehomedir                                   use My Documents\My Games\Unreal Tournament 3 like retail does
                                                (your retail profile and the mods installed there)
  -USERDIR=<folder>                             use another folder for everything the game writes

Console (F10, or Tab for one line):
  WHEREAMI                                      prints "x y z yaw pitch" of where you are
  TELEPORT x y z [yaw [pitch]]                  puts you exactly there: two people can look at the same view
  ToggleHUD, Pause, shot (F9: a screenshot in UTGame\ScreenShots)

Comparing with retail frame for frame: both this exe and retail's accept
  -benchmark -dumpmovie -seconds=5
which runs at a fixed time step and saves every frame to UTGame\ScreenShots. With the same map, the same
-CompatScale and a spectator pinned by an exec file (-exec=pin.txt in Binaries, containing for example
"ToggleHUD" and "BugItGo 64 -768 -300 0 0 0"), frame N is the same moment in both.

Mods
----
Put a mod's files under UTGame\Published\CookedPC\ (what its readme says to put under
My Documents\My Games\Unreal Tournament 3\UTGame\Published\CookedPC), its inis in UTGame\Config and its
localization in UTGame\Localization. Or start with -usehomedir to use the mods already installed for retail.
Maps with their own materials compile shaders on first load, which takes a while once.

If something goes wrong
-----------------------
UTGame\Logs\Launch.log is the log of the last run; a crash also writes UTGame\Logs\unreal-*.dmp. Those two files,
the command line and what you did are what is needed to look into it. UT3.pdb beside the exe gives function
names in the crash report: leave it there.
