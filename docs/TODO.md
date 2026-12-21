# To do

## Fixes menu

Bug fixes and changes on top of the original go in a menu where each one can be switched on or off, and every one is off when comparing with the original. Each fix is separate, says what it changes and why, and never touches the game folder.

- [ ] The menu itself: where it lives (a key in the game, a launcher screen or a settings file first), and where the choices are kept (the save folder).
- [ ] **Music volume.** The patch ships `JAZZ3D.ini` with `MusicVolume=0` and its ReadMe lists the volume not saving. For now the runtime always raises it to 160 in the save folder's copy (`seed_settings` in `runtime/main.c`, decisions §9); move that into the menu, and find out why the volume does not save.

## Rendering

- [ ] Hardware rendering through Unreal's own `OpenGLDrv.dll`, as an option beside the software renderer (see the README section on Direct3D).

## Still open

- [ ] Playing a level: moving, jumping, keyboard and mouse.
- [ ] Other targets: Raspberry Pi, Windows, macOS, webOS, Switch, browser.
