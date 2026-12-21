# Decisions

## 1. Thirteen modules, each lifted at a fixed base

Jazz3d.exe and the twelve DLLs it loads are lifted one by one (`tools/lift.py`) and share one dispatch table. Each module is lifted at the base it is mapped at; Fire.dll, UWeb.dll and Editor.dll are rebased because their linked bases overlap others. Editor.dll is there for its native classes: the first level names `Editor.TransBuffer`. MSVCRT.dll ships with the game and is lifted like the rest, so its own C++ exception code runs as the game expects. The runtime maps the original files, checks them against the hashes the lift recorded, and binds imports between modules itself (`runtime/modules.c`).

## 2. Warnings the generated code may have

The generated code builds with `-Werror`, minus four warnings that come from how drive32 writes C, not from lift bugs: unused labels and variables (labels every body gets), a set-but-unused FPU compare flag, and infinite recursion (Core's 0x1016A840 really calls itself).

## 3. Exceptions

`RaiseException` and `RtlUnwind` walk the guest's own handler chain (`runtime/seh.c`). Each handler is called under a record of the system's own, as Windows does: MSVC's `_UnwindNestedFrames` and `_JumpToContinuation` take that record off the chain and put it back, and without it a throw from a catch block made the chain loop.

A catch's continuation is a jump into the function that caught. That function's body is further up the host stack, so the jump longjmps into its landing pad, before the dispatch table is asked, because chunk splitting can make the same address an alias entry.

## 4. Functions that install an exception frame are functions of their own

After a call that never returns, MSVC pads with a `nop`. pcrecomp's walk stops at the next function only right after the call, so it ran on into the next function, which became an alias and got no landing pad. `tools/lift.py` finds every prologue that installs an MSVC exception frame (checked by pcrecomp's `eh32.frame`), seeds it, and stops every walk at the next one. Core went from 11 landing pads to 48. The catch blocks each frame names are seeded too: those that always throw again have no resume point, so pcrecomp found none of them, but MSVCRT calls them.

## 5. Code outside `.text`

- **Fire.dll** keeps hand-written loops in `.data`, and they write their own operands (table addresses) before they run. The lift treats Fire's `.data` as code, and every absolute write into it marks a patch site, which pcrecomp then reads from memory at run time.
- **Galaxy.dll** builds its mixers by copying templates from its `.text` into memory it allocates, patching table addresses in. Every template is self-contained, so the lift records them (`code_templates` in the generated `modules.c`). A jump to an address that is not lifted but holds a template's bytes runs the lifted template, after its patched dwords are copied back into the template.

## 6. A GDI frame is a frame

Unreal's software renderer draws into a DIB and blits it to its window with GDI. The runtime gives GDI a window surface the size of the client area the game asks a DC for. Each blit to the window counts as one frame: it moves the frame clock and takes the script's pictures, as a DirectDraw flip does in the other games.

## 7. Notes, not stops

`CreatePatternBrush` draws its pattern as plain grey and says so once on the terminal. pcrecomp already draws hatch brushes as solid ones. Every other call the runtime does not answer stops the game with the call's name.

## 8. Comparison with the original in Wine

`tools/winetest/run.sh` runs the original in Wine, with Direct3D off so it takes the same software renderer, and takes the screen at given seconds. Unreal times itself with `rdtsc`, so unlike Battery Check and JJ2 the Wine side is on the real clock: compare scenes that hold still (the level start with `--args jvillage.unr`), not moments, and expect differences where things move. First result at the start of jvillage: 78% of pixels identical, 98% within 8 levels, the rest on the torches, the view through the tunnel and Jazz, which all animate. The software renderer's dithered texture smoothing (a fixed checkerboard, clearest on the sky) is in the original's pictures too.

## 9. Music volume

The patch's `JAZZ3D.ini` has `MusicVolume=0` (its defaults say 160, and its ReadMe lists the music volume not saving as a known problem), so the original is silent apart from sound effects. On a first start the runtime copies `JAZZ3D.ini` into the save folder, where the game reads and writes it, with only that line raised to 160. The game folder is not changed, and the in-game option still works on the copy.
