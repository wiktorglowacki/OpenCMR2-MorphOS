OpenCMR2 for MorphOS
====================

OpenCMR2 1.7.0 for MorphOS

Colin McRae Rally 2.0 (Codemasters, 2000) on MorphOS: OpenCMR2
(github.com/pablocpas/OpenCMR2), the decompiled PC game with an SDL3 port
layer, built for big-endian PowerPC with a TinyGL renderer. No game data is
included: you need your own copy of the original PC game.

Requirements
- MorphOS 3.20 or later (tested on 3.21, PowerPC G4 and AmigaOne X5000 e5500)
- TinyGL and a 3D card it drives (tested: tinygl.library 53.11 on AmigaOne
  X5000 with Radeon X1950 Pro and QEMU's emulated Radeon 9700)
- SDL3 Libraries 3.4.x (sdl3.library; tested with 3.4.17, MorphOS-Storage
  "SDL3 Libraries")
- The original Colin McRae Rally 2.0 for PC, from the CD. Tested with the
  Polish edition. The European, American and Japanese editions have the
  same folders and are chosen with sku and language (see Settings).

Game data
The game reads five folders of the PC game (about 600 MB): Game, FrontEnd,
Sounds, CountrySpecific and SetupRep. Put them in a Data folder next to the
program:
    Work:Games/OpenCMR2/opencmr2
    Work:Games/OpenCMR2/Data/Game            (Game/Bigfiles/common.bfl, ...)
    Work:Games/OpenCMR2/Data/FrontEnd
    Work:Games/OpenCMR2/Data/Sounds
    Work:Games/OpenCMR2/Data/CountrySpecific (one folder: Europe, Poland, ...)
    Work:Games/OpenCMR2/Data/SetupRep
Double-click OpenCMR2.install. Novice installs to Work:Games/OpenCMR2.
Average and Expert can choose a destination. With the CMR2: CD mounted, the
installer also copies the five data folders.
To install by hand instead:
    lha x OpenCMR2-MorphOS-1.7.0-<date>.lha Work:Games/
    Copy CMR2:Game Work:Games/OpenCMR2/Data/Game ALL CLONE
and the same for FrontEnd, Sounds, CountrySpecific and SetupRep. The folders
of an installed PC copy work as well, and a data folder elsewhere too:
    opencmr2 DATA Work:CMR2
Game/DemoRuns, the replays of the attract mode's three rally demos, is not
among the CD's folders: the PC installer unpacks it from its archive
data1.cab. Without it the game plays normally, but the menu shows only the
arcade demo (and DEMO repeats that race), after about 2 minutes
without input instead of 30 seconds. To get all four demos, copy
Game/DemoRuns (six small .rpl files) from an installed PC copy, or unpack it
from the CD with unshield (github.com/twogood/unshield) on another computer:
    unshield -d cab x data1.cab        (data1.hdr next to it)
and copy cab/Program_Executable_Files/Game/DemoRuns to
Work:Games/OpenCMR2/Data/Game/DemoRuns.

Settings
Settings, saves and opencmr2.log are kept next to the program (PROGDIR:).
opencmr2.ini is written on the first start; set the edition there:
    [install]
    sku = EUROPE
    language = English
    [video]
    fullscreen = 1
For example the Polish CD: sku = POLAND, language = Polish; the European
CD: sku = EUROPE and English, French, German, Italian or Spanish; the
American CD: sku = AMERICA, language = American. The Japanese SKU is JAPAN.
Set fullscreen to 0 to start in a window.
The resolution is chosen in Options, Graphics, Advanced graphics options.
It starts at 720 lines in the shape of the desktop: 1280x720 on a 16:9
desktop such as 2048x1152, 1152x720 on a 16:10 one such as 1440x900.
The original bitmap fonts and icons are used (outline_fonts, vector_flags,
vector_icons and vector_maps default to 0: TinyGL has no shaders for the
sharp ones).

Start
Double-click the opencmr2 icon in Ambient. The game opens its own window
and writes diagnostics to opencmr2.log. To see the same diagnostics in a
Shell, start the game with the DEBUG switch.

    cd Work:Games/OpenCMR2
    opencmr2
    opencmr2 DEBUG DEMO 60
DEMO SECONDS skips the logos and movies and runs the attract demo at
once, in a loop; Esc quits, and so does the clock after SECONDS (0: no
limit). A demo that runs to its end saves the settings, as the game does.

DATA selects the drawer with the PC game files. USERDIR selects the drawer
for settings, saves and the log. Quote drawer names containing spaces.
GAMEGAUGE turns off vertical sync for the run. Type opencmr2 ? in Shell
to see the argument template. Keywords are case-insensitive.

Controls
The arrow keys drive; Options, Controls lists every key (handbrake, gears,
cameras) and changes them. Esc pauses a stage and steps back in the menus.
Alt+Enter switches between window and fullscreen. Gamepads work through
SDL3.

Status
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
- Earlier measurements on a Finland stage (vsync = 0): ~89 fps at 1280x720 on AmigaOne X5000
  (e5500 + Radeon X1950 Pro; fullscreen verified at 2560x1440) and ~95 fps
  fullscreen at 2056x1329 on QEMU (emulated G4 + Radeon 9700).

Known limits
- TinyGL fades distant scenery into the backdrop. Exponential fog and bump
  mapping are unavailable.
- Network play is not built (no getaddrinfo in the libnix the port uses).

Credits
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
OpenCMR2 and this port are free software under the GNU General Public
License version 3 (see LICENSE): you may copy, change and pass them on under
its terms. There is NO WARRANTY. The bundled third-party code keeps its own
licence: Potrace (GPL-2.0-or-later), stb_truetype (public domain / MIT),
TeX Gyre Heros (GUST Font License / LPPL-1.3c), the Bink decoder
(LGPL-2.1). The complete source of this build is OpenCMR2-src.tar.gz.

Building
Cross-build with the MorphOS GCC, cmake and the SDL3 SDK:
    tar xzf OpenCMR2-src.tar.gz
    cd OpenCMR2-src
    make -f morphos/Makefile GG=/path/to/gg SDL3=/path/to/SDL3/SDK
