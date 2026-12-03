OpenCMR2-MorphOS 1.0
====================

Based on upstream OpenCMR2 1.7.0 (github.com/pablocpas/OpenCMR2).
Play Colin McRae Rally 2.0 (Codemasters, 2000) on PowerPC with SDL3 and
TinyGL. You need your own copy of the original PC game.

Requirements
------------
- MorphOS 3.20 or later. Tested on MorphOS 3.21 on the AmigaOne X5000
  and on an emulated PowerPC G4.
- A graphics card supported by TinyGL. The X5000 tests used a Radeon
  X1950 Pro and tinygl.library 53.11. The emulated G4 used a Radeon 9700.
- SDL3 Libraries 3.4.x from MorphOS-Storage. Tested with sdl3.library
  3.4.17.
- About 600 MB for the PC game data. The Polish edition was tested.
  The European, American and Japanese editions use the same drawer names.

Installation
------------
Extract OpenCMR2-MorphOS-1.0.lha and double-click OpenCMR2.install in
Ambient. The default destination is Work:Games/OpenCMR2. If the CMR2:
volume is mounted, the installer copies the game data. At higher user
levels, you can choose a destination and select a drawer containing an
installed PC copy when prompted.

Start the game
--------------
Open the installed drawer and double-click opencmr2. The game opens its
own window. By default, saves, settings and opencmr2.log go in PROGDIR:,
the drawer containing the executable.

From Shell, change to the installed drawer. For a one-minute demo with
diagnostics in the same Shell, enter:

    CD Work:Games/OpenCMR2
    opencmr2 DEMO 60 DEBUG

Enter opencmr2 ? to display the native Shell template:

    DATA/K,USERDIR/K,DEMO/K/N,DEBUG/S,GAMEGAUGE/S

    DATA       Drawer containing the PC game data.
    USERDIR    Drawer for saves, settings and the log.
    DEMO       Skip the intro and loop the demo for this many seconds.
               Use 0 to run until you press Esc.
    DEBUG      Print diagnostics in the launching Shell.
    GAMEGAUGE  Disable vertical sync for this run.

Keywords are case-insensitive. /K marks a keyword, /N a number and /S a
switch in the template. Type DEMO 60 or DEMO=60. Quote drawer names that
contain spaces. For example:

    opencmr2 DATA "Work:Rally Data" USERDIR "Work:Rally Saves"

A demo that reaches the end of its run saves the settings.

Manual installation
-------------------
To install by hand, extract the archive to Work:Games and create a Data
drawer next to opencmr2. Copy the five drawers from the PC CD or an
installed PC copy. For a CD mounted as CMR2:, the Shell commands are:

    LhA x OpenCMR2-MorphOS-1.0.lha Work:Games/
    CD Work:Games/OpenCMR2
    MakeDir Data
    Copy CMR2:Game TO Data/Game ALL CLONE
    Copy CMR2:FrontEnd TO Data/FrontEnd ALL CLONE
    Copy CMR2:Sounds TO Data/Sounds ALL CLONE
    Copy CMR2:CountrySpecific TO Data/CountrySpecific ALL CLONE
    Copy CMR2:SetupRep TO Data/SetupRep ALL CLONE

If the data is already on another volume, you can leave it there and
start the game with DATA, as shown above.

Attract-mode replays
--------------------
The PC installer extracts the rally replays from data1.cab and puts them
in Game/DemoRuns. With the CD drawers alone, the menu starts the arcade
demo after about two minutes, and DEMO repeats that race. With all six
.rpl files installed, the menu cycles through four demos after 30 seconds.

Copy Game/DemoRuns from an installed PC copy to
Work:Games/OpenCMR2/Data/Game/DemoRuns. Alternatively, on a computer
with unshield (github.com/twogood/unshield), put data1.cab and data1.hdr
in the same directory and run:

    unshield -d cab x data1.cab

Copy cab/Program_Executable_Files/Game/DemoRuns to the same destination.

Settings
--------
The game creates opencmr2.ini on first launch. Set sku and language to
match your PC edition. For the Polish edition, for example:

    [install]
    sku = POLAND
    language = Polish
    [video]
    fullscreen = 1

Use EUROPE with English, French, German, Italian or Spanish. Use
AMERICA with American. The Japanese SKU is JAPAN. Set fullscreen to 0
to start in a window.

To change resolution, open Options, then Graphics, then Advanced graphics
options. The game starts at 720 lines using the desktop aspect ratio:
1280x720 on a 16:9 desktop or 1152x720 on a 16:10 desktop. TinyGL uses
the original bitmap artwork. The settings outline_fonts, vector_flags,
vector_icons and vector_maps all default to 0.

Controls
--------
Drive with the arrow keys. Open Options, then Controls to view or change
the keys for the handbrake, gears and cameras. Esc pauses a stage or
goes back one menu. Alt+Enter switches between windowed and full-screen
play. Gamepads use SDL3.

Status
------
- Physics: 20 recorded runs (Finland, the eight arcade stages, the four
  super specials with their CPU opponent replays, the Rally Challenge, replay
  and results screens) give the same state, tick for tick, as the x86-64
  Linux build of the same sources and data.
- Graphics: the menus, movies, stages, cars and HUD look as with the
  OpenGL renderer on Linux (frame dumps compared), rain, snow, fog and
  night included. Near the car's lights the stage is lit by a GLSL program
  (or on the CPU), as TinyGL's point lights fade the wrong way.
- Sound: music, movie sound, engine sounds and co-driver calls.
- Saving and loading a championship; the options screens.
- An earlier build ran at about 89 fps on a Finland stage at 1280x720
  on an X5000 with a Radeon X1950 Pro. QEMU with an emulated G4 and
  Radeon 9700 reached about 95 fps at 2056x1329. Both ran with vsync off.
  Full-screen racing at 2560x1440 was verified on the X5000.

Known limits
------------
- TinyGL fades distant scenery into the backdrop. Exponential fog and bump
  mapping are unavailable.
- Network play is not built (no getaddrinfo in the libnix the port uses).

Credits
-------
- OpenCMR2 and CMR2Decomp (github.com/pablocpas/CMR2Decomp): Pablo Caño
  and contributors
- Silent, for SilentPatch, whose fixes OpenCMR2 has built in
- SDL (libsdl.org) and its MorphOS port (sdl3.library), Potrace,
  stb_truetype (Sean Barrett), TeX Gyre Heros (GUST), FFmpeg's Bink decoder
  (Konstantin Shishkov, Peter Ross, Daniel Verkamp)
- MorphOS port: Vic Tor, 2026
Colin McRae Rally 2.0 is a trademark of its owners. OpenCMR2 is an
unofficial project, not affiliated with or endorsed by Codemasters or
Electronic Arts.

Licence
-------
OpenCMR2 and this port are free software under the GNU General Public
License version 3 (see LICENSE): you may copy, change and pass them on under
its terms. There is NO WARRANTY. The bundled third-party code keeps its own
licence: Potrace (GPL-2.0-or-later), stb_truetype (public domain / MIT),
TeX Gyre Heros (GUST Font License / LPPL-1.3c), the Bink decoder
(LGPL-2.1). The complete source of this build is OpenCMR2-src.tar.gz.

Building
--------
Run these commands on the cross-build host with MorphOS GCC, CMake and
the SDL3 SDK installed:
    tar xzf OpenCMR2-src.tar.gz
    cd OpenCMR2-src
    make -f morphos/Makefile GG=/path/to/gg SDL3=/path/to/SDL3/SDK
