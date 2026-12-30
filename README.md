# Jazz Jackrabbit 3 recompile pipeline

Turns **your own copy** of Jazz Jackrabbit 3 (Epic's unreleased Unreal Engine 1 game,
with the unofficial patch 1.3c) into C, and compiles that into a native program for Linux,
Raspberry Pi, Windows, macOS, LG webOS TVs, Switch and the browser. It is the original game code,
not a remake: the engine's x86 code is lifted, and UnrealScript runs in it as it always did.

All of this copy can be played, as far as its makers got: the game itself was never finished.

This repository holds only the tools and the runtime. There is no game data, no executable and no generated C in it.
The same is done for [the first game](https://github.com/ArnoldDeRuiter/jj1-recomp) and for
[Jazz Jackrabbit 2](https://github.com/ArnoldDeRuiter/jj2-recomp).

1. `scripts/decompile.sh` checks your copy against known checksums and lifts the program and its twelve DLLs to C in
   `gen-jj3/`.
2. `scripts/recompile.sh` compiles that with `runtime/`, which plays the part of Windows on SDL2, through
   [pcrecomp](https://github.com/sp00nznet/pcrecomp)'s Windows layer.
3. The result reads maps, textures, sounds and music from your copy while you play. Logs, saves and settings go to
   `~/.local/share/jazz-recompiled/jj3/`, never into your copy.

## What works

| | |
|---|---|
| Levels | all 25 that can be played, some of them only with the [fixes](#fixes) |
| Music and sound | yes; the patch ships the music at volume 0, which starts at 160 in your save folder, see [Fixes](#fixes) |
| Saved games | yes, which the original could not; see [Fixes](#fixes) |
| Keyboard, mouse, controller | yes; see [Controller](#controller) |
| Graphics | OpenGL on the graphics card with `make jj3-opengl` (recommended on Ubuntu and Windows), or Unreal's software renderer with `make jj3`; see [Graphics](#graphics) |

| Target | Checked with |
|---|---|
| Ubuntu | the original in Wine, at the start of the first level: 78% of pixels identical, 98% within 8 levels; the rest moves |
| Windows, browser | Ubuntu: byte for byte the same, in Wine and Chrome |
| Raspberry Pi, webOS | Ubuntu: byte for byte the same, in an emulator |
| macOS, Switch | builds |

How the game was taken apart is in [docs/census.md](docs/census.md), what the runtime does differently from the other games in
[docs/decisions.md](docs/decisions.md), and the work list in [docs/TODO.md](docs/TODO.md).

## What you need

- **Your own copy** of Jazz Jackrabbit 3 with the unofficial patch 1.3c, as a folder with `Maps`, `Music`, `System`
  and `Textures` in it. Other versions are refused: `versions/jj3.sha256` lists what is accepted.
- **Ubuntu or Debian:** `sudo apt install make cmake gcc git python3 python3-venv libsdl2-dev`
- Internet the first time: the pinned pcrecomp, and Capstone and pefile at the versions in `tools/requirements.txt`,
  which go into `work/venv`.

## Build and play

    git clone git@github.com:ArnoldDeRuiter/jj3-recomp.git && cd jj3-recomp
    make jj3 GAME=/path/to/your/jj3

The first time lifts your copy (several minutes; it is 52,000 functions), then builds and starts the game. Later runs
start right away. A `local.mk` with `GAME = /path/to/your/jj3` saves typing it.

| Command | Does |
|---|---|
| `make jj3` | lift once, build, play |
| `make jj3 ARGS=--fullscreen` | the same, full screen |
| `make jj3-opengl` | drawn with OpenGL on the graphics card instead of the software renderer |
| `make jj3-fix-splashes` | water splashes go away after a second; the original keeps them all, so a level gets slower the longer it runs (add `ARGS=--opengl` for OpenGL too) |
| `make jj3 TARGET=NAME` | build for `raspberrypi`, `windows`, `macos`, `switch`, `webos` or `wasm` (the browser), packaged in `build-jj3/NAME/package/` |
| `make targets` | build every target and compare each one that runs here with Ubuntu |
| `make decompile` | lift again |
| `make build` | build only |
| `make clean` / `make distclean` | remove the build / also the lifted code |

## Fixes

`fixes.ini` in `~/.local/share/jazz-recompiled/jj3/` switches the changes to the original on or off. The first start writes it.

**F10** opens a menu in the game that changes the same file: the arrow keys choose, Enter switches, F10 or Esc closes. The water splashes and the OpenGL brightness change at once, the music volume, the saved games and OpenGL at the next start. The game goes on behind the menu; open its own menu with Esc first to pause it.

| Line | Does | Default |
|---|---|---|
| `MusicVolume=on` | a music volume of 0 starts at 160, and closing the game in a menu no longer saves half the volume; turn it off if you want no music | on |
| `SaveGames=on` | saving no longer ends the game, and saved games can be loaded; neither works in the original | on |
| `BrokenMaps=on` | the map `tomswamp` can be played, `Autoplay` opens the title and `JRocket2Alec` no longer crashes | on |
| `WaterSplashes=on` | water splashes go away after a second, so a level does not get slower the longer it runs | off, on a TV on |
| `OpenGL=on` | draws with the graphics card | off, on a TV on |
| `OpenGLBrightness=on` | the Brightness option works with OpenGL as it does without | on |
| `ArrowsWalk=on` | in play the arrow keys walk and Enter shoots; off, they turn and look | off, on a TV on |

`--no-fixes` starts once without any of them, and without the menu.

## Extras

**F8**, or the last row of the F10 menu, opens a menu of what the game holds but does not lead you to. Left and Right change between its two lists, Enter goes, F8 or Esc closes.

- **Levels**: the 25 maps that can be played, the story's own included, and the title from before the patch, whose menu still works. Nine of them no other level leads to, such as the Lair of Wind and Carrotus Royal Village; some are unfinished. A level opened this way starts with empty hands, so save first.
- **Things**: puts an enemy, weapon cell, weapon, carrot or board in front of Jazz. Most of them are in no level at all. The blobs have no model, in the original either: they bite, but you cannot see them.

`--no-fixes` starts without this menu too. [docs/menus.md](docs/menus.md) says what to expect from everything in it.

## Controller

Any controller that SDL knows works, also when plugged in later.

| Button | In play | In menus |
|---|---|---|
| Left stick | walk and strafe | choose |
| Right stick | turn and look | |
| A | jump | Enter |
| B | duck | back |
| X | use the item | space |
| Y | next cell | |
| D-pad | choose a weapon | choose |
| LB, RB | previous, next weapon | Page Up, Page Down |
| LT, RT | right, left mouse button | RT: Enter |
| Right stick pressed | inventory | |
| Start | the game's menu | back |
| Back | the [fixes](#fixes) menu, with the [extras](#extras) in its last row | the fixes menu |

## Graphics

JJ3 was made for Direct3D 7, which the runtime does not provide (why: [docs/decisions.md](docs/decisions.md) §10).
Two of the game's own renderers work instead. You pick one per start, or for every start in [fixes.ini](#fixes); it is stored in the save folder's `JAZZ3D.ini`,
never in your copy.

**OpenGL** (`make jj3-opengl`, or `--opengl`) lifts the game's `OpenGLDrv.dll` and hands its drawing to your graphics
card. It looks and runs better than the software renderer:

- textures are filtered smoothly, with no dither pattern on the sky and walls;
- the graphics card does the work, so full screen at a high resolution stays smooth;
- where there is only OpenGL ES 2.0 or WebGL (the Raspberry Pi, the TV, the Switch, the browser) it draws the same
  picture through a layer of its own. `--opengles` uses that on Ubuntu.

The picture depends on the graphics card and driver, so it cannot be compared with the original to the pixel.

**Software** (`make jj3`) is Unreal's own renderer on the processor, as the original falls back to it without
Direct3D. It is what every target runs, and the reference for the comparisons with the original and between targets.
It shows the dithered smoothing of 1999 and is slow at large window sizes: the processor draws every pixel.

## More options

Run `build-jj3/ubuntu/jj3 --help` for the rest: scripted runs, pictures and sound to files, a fixed clock.

When the game stops on something the runtime does not handle, it says what on the terminal: that line is what to
report.

## Checks

`tests/test_targets.py GAME_DIR` plays one script on every target and compares each picture and the sound with Ubuntu's.
`make levels` does so with three levels played from start to exit, and with the castle's basement.

GitHub never sees the game. It plays `tests/stand-in/` instead, a small Windows program and DLL of our own: `tests/stand-in/make.sh`
compiles and lifts them, `tests/test_wine.py` holds the result against the same program in Wine, and
`tests/test_targets.py --stand-in` holds every target against Ubuntu.

## LG webOS TV

Copy your game to a USB stick as the folder `jazz/jj3`. Saves go to `jazz/saves/` on the stick, or to the TV if the stick can't be written to.

Remote: the arrows walk and OK shoots. Move its pointer to look and aim, and hold it near the left or right edge to keep turning. Channel up
jumps in play and opens the fixes menu everywhere else, channel down is Esc, and Back and Home leave the game. To turn and look with the arrows instead, switch off "Arrows walk" in the fixes menu: channel up then always opens that menu.

The package needs a TV with a 64-bit ARM processor. For an older one, add `-DWEBOS_CPU=cortex-a9` to the `scripts/recompile.sh webos` command.

Your own icon and splash screen: [docs/webos-pictures.md](docs/webos-pictures.md).

### If the app doesn't see the stick

webOS runs each app in a closed-off folder of its own (a jail), `/var/palm/jail/org.jazzrecompiled.jj3`. A stick that was plugged in
after that folder was set up is empty for the app. When the app finds no game, it asks Homebrew Channel to link the stick into that folder, and
looks again. That needs a rooted TV. By hand, over SSH as root, with the app closed:

    for m in /tmp/usb/*/*; do mkdir -p "/var/palm/jail/org.jazzrecompiled.jj3$m" && mount --bind "$m" "/var/palm/jail/org.jazzrecompiled.jj3$m"; done

On a TV without root, restart the TV with the stick plugged in.

## Licence

MIT, see [LICENSE](LICENSE). Jazz Jackrabbit 3 belongs to its rights holders; bring your own copy.
