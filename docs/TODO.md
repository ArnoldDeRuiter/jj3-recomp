# To do

## Fixes menu

Bug fixes and changes on top of the original go in a menu where each one can be switched on or off, and every one is off when comparing with the original. Each fix is separate, says what it changes and why, and never touches the game folder.

- [ ] The menu itself: where it lives (a key in the game, a launcher screen or a settings file first), and where the choices are kept (the save folder).
- [ ] **Music volume.** The patch ships `JAZZ3D.ini` with `MusicVolume=0` and its ReadMe lists the volume not saving. For now the runtime always raises it to 160 in the save folder's copy (`seed_settings` in `runtime/main.c`, decisions §9); move that into the menu, and find out why the volume does not save.

## Rendering

- [ ] Hardware rendering through Unreal's own `OpenGLDrv.dll`, as a switch in the fixes menu; the software renderer stays the default and the reference for comparisons (decisions §10). After the level-play checks.
  - [ ] Answer `opengl32.dll` (`wgl*` and the GL 1.x calls `OpenGLDrv` asks `GetProcAddress` for) by forwarding to the host's OpenGL.
  - [ ] Desktop targets (Ubuntu, Windows, macOS): desktop OpenGL directly.
  - [ ] Pi, webOS, Switch, browser: OpenGL ES 2.0 / WebGL through gl4es (MIT), which turns GL 1.x fixed-function drawing into ES 2.0.

## Still open

- [x] Playing a level: walking, jumping, turning and strafing in jvillage (scripted, 15 s).
- [ ] The mouse, and a whole level played through.
- [ ] Other targets: Raspberry Pi, Windows, macOS, webOS, Switch, browser.
