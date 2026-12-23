# To do

## Fixes menu

Bug fixes and changes on top of the original go in a menu where each one can be switched on or off, and every one is off when comparing with the original. Each fix is separate, says what it changes and why, and never touches the game folder.

- [x] A settings file: `fixes.ini` in the save folder (decisions §16), with the music volume, the water splashes and OpenGL.
- [ ] A menu on a key in the game that changes the same file.
- [x] **Music volume.** The patch ships `JAZZ3D.ini` with `MusicVolume=0` and its ReadMe lists the volume not saving. `MusicVolume=on` in `fixes.ini`, the default, starts a volume of 0 at 160 (decisions §9).
  - [ ] Find out why the volume does not save.
  - Found so far: the patch's scripts (`CalyGame.u`) change the volume with the console command `set ini:Engine.Engine.AudioDevice MusicVolume N`, from the options menu and also while loading a save and in the scripted tutorial, and Unreal writes every setting back when it exits. So a quit while a script has the music turned down keeps that value, which is the likely way `0` got into the shipped file. Still to check: change the volume in the menu, quit through the menu, and read `[Galaxy.GalaxyAudioSubsystem] MusicVolume` in the save folder.
- [x] **Water splashes that never go away.** `JazzWaterSplash` has no life span, so jvillage slows down by the minute (decisions §14). `WaterSplashes=on` in `fixes.ini` or `--fix-splashes` corrects it.

## Rendering

- [x] Hardware rendering through Unreal's own `OpenGLDrv.dll`: `--opengl`, `make jj3-opengl` (decisions §11). Title, menus, the first level and walking work on Ubuntu.
  - [x] A switch in `fixes.ini`; the software renderer stays the default and the reference for comparisons.
  - [ ] **Brightness with OpenGL.** OpenGLDrv ignores Unreal's Brightness setting, so its picture is darker than the software one; a correction (a gamma step when the framebuffer is shown) belongs in the fixes menu.
  - [x] Windows: `jj3.exe --opengl` works; under Wine with Mesa its pictures are identical to Ubuntu's OpenGL ones (title to jvillage, 6 s). A real Windows graphics driver is untried.
  - [ ] macOS: builds with the same code; untried (Captain's hardware checklist).
  - [ ] Pi, webOS, Switch, browser: OpenGL ES 2.0 / WebGL through gl4es (MIT), which turns GL 1.x fixed-function drawing into ES 2.0.

## Still open

- [x] Playing a level: walking, jumping, turning and strafing in jvillage (scripted, 15 s).
- [x] **The mouse** turns the view, in the software and OpenGL renderers (decisions §15). Checked with X11 pointer events on a virtual display; Captain to try it on a real desktop.
- [x] **A window bigger than the screen** stopped the game at start on X11 (`BadValue` from XFIXES; decisions §15).
- [ ] With OpenGL, a SIGTERM during a level does not end the game (seen on a virtual display with Mesa's software driver); the software renderer ends.
- [ ] A whole level played through. Fifteen minutes of random keys (three seeds) now run without a fault (decisions §13).
- [x] **Frames get slower the longer a level runs**, even standing still: the original's own bug, a splash actor that is never destroyed (decisions §14). The correction is in the list of the fixes menu.
- [x] Other targets: Raspberry Pi, Windows, webOS and the browser give the same pictures and sound as Ubuntu (`make targets`, decisions §12).
  - [ ] macOS and Switch build but cannot run here: on Captain's hardware checklist. The Switch build has not been tried with JJ3's memory needs.
  - [ ] Real TV and Pi speed: JJ3's software renderer is heavy; a smaller window may be needed there.
