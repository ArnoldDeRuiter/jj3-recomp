# To do

## Fixes menu

Bug fixes and changes on top of the original go in a menu where each one can be switched on or off, and every one is off when comparing with the original. Each fix is separate, says what it changes and why, and never touches the game folder.

- [x] A settings file: `fixes.ini` in the save folder (decisions §16), with the music volume, the water splashes and OpenGL.
- [x] A menu on a key in the game that changes the same file: F10 (decisions §16). Also on a controller's Back button and the red button of the TV remote (decisions §19).
- [x] **Music volume.** The patch ships `JAZZ3D.ini` with `MusicVolume=0` and its ReadMe lists the volume not saving. `MusicVolume=on` in `fixes.ini`, the default, starts a volume of 0 at 160 (decisions §9).
  - [x] Why the volume does not save: a menu halves it on disk, and a game that ends there keeps the half (decisions §9). Corrected when the window closes.
- [x] **Water splashes that never go away.** `JazzWaterSplash` has no life span, so jvillage slows down by the minute (decisions §14). `WaterSplashes=on` in `fixes.ini` or `--fix-splashes` corrects it.

- [x] **Extras** (F8): every map, and the enemies, cells, weapons and boards that no level holds (decisions §24).

## Rendering

- [x] Hardware rendering through Unreal's own `OpenGLDrv.dll`: `--opengl`, `make jj3-opengl` (decisions §11). Title, menus, the first level and walking work on Ubuntu.
  - [x] A switch in `fixes.ini`; the software renderer stays the default and the reference for comparisons.
  - [x] **Brightness with OpenGL**: `OpenGLBrightness` in `fixes.ini`, on by default (decisions §11).
  - [x] Windows: `jj3.exe --opengl` works; under Wine with Mesa its pictures are identical to Ubuntu's OpenGL ones (title to jvillage, 6 s). A real Windows graphics driver is untried.
  - [ ] macOS: builds with the same code; untried (Captain's hardware checklist).
  - [x] Pi, webOS, Switch, browser: OpenGL ES 2.0 / WebGL through `runtime/gles.c`, our own layer instead of gl4es (decisions §17). Pictures checked on Ubuntu, in Chrome and with the Pi build under qemu.
  - [ ] The TV and Switch builds have it, but no emulator here can draw it; real hardware is untried for all four.

## Still open

- [x] Playing a level: walking, jumping, turning and strafing in jvillage (scripted, 15 s).
- [x] **The mouse** turns the view, in the software and OpenGL renderers (decisions §15). Checked with X11 pointer events on a virtual display; Captain to try it on a real desktop.
- [x] **A window bigger than the screen** stopped the game at start on X11 (`BadValue` from XFIXES; decisions §15).
- [x] **Closing the window** did nothing, nor did a SIGTERM with OpenGL: the close went to a hidden window, and Unreal's shutdown lacked a function (decisions §15).
- [x] **Live play in the browser** hung the page: only headless runs had worked (decisions §17).
- [x] **Options > Advanced ended the game** in every renderer: it opens Unreal's own Windows settings window, whose list failed (`Result!=LB_ERR`, `Window.h` line 2904). The window now works and is drawn over the game's picture (decisions §18).
  - Its "..." button beside a colour of the level editor opens a window to choose one, as in Windows (decisions §18).
- [x] **A controller** plays the game and works all its menus (decisions §19). Checked with SDL's virtual controller on Ubuntu; a real one, the TV and the Switch are untried.
- [x] **Saving ended the game, and loading never worked**, both in the original too: `SaveGames` in `fixes.ini`, on by default (decisions §20).
- [x] Three whole levels played from start to exit, jvillage, JCanyon and JCastle, into JCastleBas: `make levels` (decisions §23).
  - [x] JCastleBas, from its start over its last boss back into JCastle: `tests/basement.txt`, also in `make levels`.
  - [x] The same on his own health (decisions §23).
  - [x] Three maps the original cannot play: `tomswamp`, `Autoplay` and `JRocket2Alec`. `BrokenMaps` in `fixes.ini`, on by default (decisions §21).
- [x] **Frames get slower the longer a level runs**, even standing still: the original's own bug, a splash actor that is never destroyed (decisions §14). The correction is in the list of the fixes menu.
- [x] Other targets: Raspberry Pi, Windows, webOS and the browser give the same pictures and sound as Ubuntu (`make targets`, decisions §12).
  - [ ] macOS and Switch build but cannot run here: on Captain's hardware checklist. The Switch build has not been tried with JJ3's memory needs.
  - [ ] Real TV and Pi speed: JJ3's software renderer is heavy, though a third faster since it uses the host's vectors (decisions §22); a smaller window may be needed there.
- [ ] By hand: the USB stick on a TV, and Homebrew Channel linking it into the app's folder when the app does not see it (rooted TV).
