# Decisions

## 1. Thirteen modules, each lifted at a fixed base

Jazz3d.exe and the twelve DLLs it loads are lifted one by one (`tools/lift.py`) and share one dispatch table. Each module is lifted at the base it is mapped at; Fire.dll, UWeb.dll and Editor.dll are rebased because their linked bases overlap others. Editor.dll is there for its native classes: the first level names `Editor.TransBuffer`. MSVCRT.dll ships with the game and is lifted like the rest, so its own C++ exception code runs as the game expects. The runtime maps the original files, checks them against the hashes the lift recorded, and binds imports between modules itself (`runtime/modules.c`).

## 2. Warnings the generated code may have

The generated code builds with `-Werror`, minus four warnings that come from how drive32 writes C, not from lift bugs: unused labels and variables (labels every body gets), a set-but-unused FPU compare flag, and infinite recursion (Core's 0x1016A840 really calls itself); with clang (macOS) also a register assigned to itself, as `mov eax, eax` lifts.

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

The patch's `JAZZ3D.ini` has `MusicVolume=0` (its defaults say 160, and its ReadMe lists the music volume not saving as a known problem), so the original is silent apart from sound effects. The runtime copies `JAZZ3D.ini` into the save folder, where the game reads and writes it, and raises a volume of 0 there to 160 at each start. The game folder is not changed, and the in-game option still works on the copy. It does so at each start, not only the first, because the game's scripts turn the music down now and then and Unreal saves whatever is set when it quits. So a volume of 0 chosen in the menu lasts until the next start; `MusicVolume=off` in `fixes.ini` (§16) keeps the music silent.

Why it does not save: opening a menu pauses the game, and the script for that (`SetPause` in `CalyGame.u`) sets the volume to half with `set ini:`, which writes `JAZZ3D.ini` at once. Closing the menu puts it back. A game that ends while a menu is open keeps the half, so each such end takes the volume down: 160, 80, 40, and at last 0. `runtime/fixes.c` asks at the moment the window closes whether the level is paused, and then the player's own volume is written at exit. A crash or `kill -9` in a menu still leaves the half.

## 10. The software renderer, not Direct3D

`JAZZ3D.ini` asks for `D3DDrv.D3DRenderDevice`, Unreal's renderer for Direct3D, the Windows interface to the 3D card. The runtime offers no Direct3D, so loading it fails and Unreal falls back to `SoftDrv.dll`, which draws every pixel on the processor and hands the frame to Windows as a plain bitmap. Direct3D 7 is a large COM interface (devices, texture surfaces, render states, `DrawPrimitive`) that would have to be rebuilt on the host's OpenGL for every target, and its pictures differ from card to card, so it could not be compared with the original pixel for pixel. The software renderer needs nothing from the host beyond a bitmap, runs the same on every target, and can be compared. Its cost is speed (the processor draws 1600×1024) and the look of 1999 software rendering, dithered texture smoothing included. The game also has `OpenGLDrv.dll`, which loads `opengl32.dll` itself; forwarding that to the host's OpenGL is the smaller way to hardware rendering, kept in docs/TODO.md.

Other ways to Direct3D were weighed. DXVK covers Direct3D 8 to 11 and needs Vulkan, which the browser and most webOS TVs lack. WineD3D covers Direct3D 7 on OpenGL, but it is large, tied to Wine and LGPL where this runtime is MIT, which is awkward on targets linked into one program (Switch, browser): a reference for how Direct3D 7 behaves, not code to take. dgVoodoo2 runs on Windows only and is closed. OpenGL ES 2.0 (WebGL in the browser) is the one interface every target has, so hardware rendering goes through `OpenGLDrv.dll`, with gl4es turning its OpenGL 1.x into ES 2.0 where there is no desktop OpenGL.

## 11. OpenGL through OpenGLDrv (`--opengl`)

With `--opengl` the save folder's `JAZZ3D.ini` names `OpenGLDrv.OpenGLRenderDevice` as the game's renderer (and the game's own choice again without it), and `OpenGLDrv.dll`, lifted like the other modules, draws through the host's OpenGL:

- `LoadLibrary("OpenGL32.dll")` gives a handle that is no lifted module; `GetProcAddress` on it answers every GL 1.1 call, and one the host cannot forward stops the game when it is made, not when it is asked for (OpenGLDrv asks for all 367 names).
- `runtime/opengl32_calls.c` is generated by `tools/gen_gl.py` from the system's `GL/gl.h` (and seven extension calls from `GL/glext.h`): each takes its arguments off the guest stack, turns pointers into host pointers and calls the host's function, found by name through SDL. Without a current context a call does nothing, as on Windows, where Unreal makes such calls before it makes its context.
- `glGetString(GL_EXTENSIONS)` lists only the extensions OpenGLDrv knows, of those the host has: a long modern list overflows the fixed buffers games of 1999 copy it into.
- The window is pcrecomp's OpenGL window (`hle_screen_gl`). The game draws into a framebuffer as big as its viewport (`glViewport` sets it), and each `SwapBuffers` scales that into the window, letterboxed, so a window of any size and full screen show the whole picture, and pictures for scripts are read from it at the game's own size. `GL_BACK` and `GL_FRONT` are mapped to that framebuffer.
- This OpenGLDrv ignores Unreal's Brightness setting, so walls and floors are darker than with the software renderer. That one multiplies every surface that has a light map by (1 + 2 × Brightness) / 1.5: measured at eleven settings from 0 to 1 against the OpenGL picture, within 2%. It is a plain factor, not a gamma curve, and the HUD, menus and flames are not part of it. OpenGLDrv draws exactly those surfaces with the second texture unit on, so with `OpenGLBrightness` (§16) that unit doubles its result and the colour takes half of the factor. The setting is read from the game's client object in each frame, so the menu's option works while playing. Without the fix the pictures are the same to the byte as before it.

Scripted runs take a fixed date (15 June 1999, 12:00) unless `--date` says otherwise: Unreal seeds its random numbers from it, and with it two runs give the same pictures to the byte.

## 12. Other targets

JJ3 builds from the same `runtime/` for every target, with the build files of jj2-recomp. `make targets` (`tests/test_targets.py`) starts the first level (`--args jvillage.unr`) at 640x480 with a short script and compares each target's pictures and sound with Ubuntu's, byte for byte. What JJ3 needed beyond JJ2:

- **Every module below 0x11700000.** On 32-bit hosts (the TV, the browser) a guest address is a host address, and the fixed images must stay below `HLE_FIXED_END`. MSVCRT.dll's own base is 0x78000000; it is lifted at 0x11600000 instead, above Editor.dll.
- **VirtualAlloc 64 KB-aligned on 32-bit hosts.** pcrecomp's flat host maps a reservation anywhere with a plain `mmap`, aligned to 4 KB. Unreal's allocator finds a block's pool from the address's top 16 bits, as Windows' 64 KB granularity allows, so it freed the wrong pool and crashed. `runtime/flat_align.c` wraps `hle_vm_reserve` on the TV and aligns it.
- **Unaligned floats on 32-bit ARM.** The lift writes x87 loads and stores as plain `float`/`double` casts, which machine.h's unaligned types never reach, and Core reads a `float` at an odd address. `tools/lift.py` turns those casts into `MEMF`/`MEMD`, which mean the same on other hosts (Ubuntu's pictures stay identical) and are unaligned reads on ARM.
- **Windows keeps writes out of the game folder.** pcrecomp's overlay only takes paths that start with `/`, so on a Windows host the game's settings and log were written into its own folder. `runtime/windows_paths.c` wraps pcrecomp's two path lookups there and sends every write under the game folder to the save folder, and lets reads find that copy first. The same fix is in jj2-recomp.
- **clang (macOS)** warns about a register assigned to itself (`mov eax, eax`); that warning is off for lifted code.
- **Exception frames and clang's tail calls.** A lifted body that installs an exception frame pops it (`RECOMP_EH_LEAVE`) after each indirect tail call. clang (the browser, macOS) makes that call a real jump (`musttail`), so the pop never ran, a dead frame stayed in the list, and the next frame pushed at the same stack address pointed to itself: the browser hung in Engine.dll's start-up, walking that list for ever. machine.h pops the frame before the jump on clang builds; gcc builds call and then pop, as before, so Ubuntu is unchanged. It was found with a Node build of the same wasm (`-DJAZZ_WASM_NODE=ON`) and V8's profiler.
- **The browser** asks for the folder that holds `System/Jazz3d.exe` and keeps all of it (172 MB) in the browser's storage, as JJ3 reads Maps, Music and Textures beside System.

## 13. Long play

Fifteen minutes of random keys in jvillage (three seeds) found two faults that short scripts never reach:

- **The host stack.** A tail jump between two pieces of a split function is `RECOMP_ITAIL` followed by `return`. pcrecomp's gcc form is "call, then reload the registers", which is no tail call, and the lifted code is built at `-O1`, which leaves gcc's tail calls out. So a loop that runs across pieces grew the host stack each time round; after a few minutes of play one in Engine passed the main thread's 8 MB (16 MB was measured with the limit raised). machine.h now returns straight after the call (the registers are already stored), and the lifted code gets `-foptimize-sibling-calls`, so gcc makes these 32,000 calls jumps. Pictures and sound are unchanged to the byte.
- **More than 1024 reservations.** pcrecomp's `VirtualAlloc` keeps 1024 reservations; past that it hands out the block without recording it, and `VirtualFree` of it fails. Unreal asserts on that (`VirtualFree( Ptr, 0, MEM_RELEASE )!=0`) and quits. `runtime/virtual.c` answers `VirtualAlloc`, `VirtualFree` and `VirtualQuery` with a sorted table that grows, under a lock.
- **Indirect calls.** Every indirect call goes through `recomp_lookup_manual` (runtime/seh.c), first for a catch's continuation and then a binary search of the 52,000-entry dispatch table, which took up to 45% of the time. The table never changes, so its answers are kept in a direct-mapped cache after the continuation check (pcrecomp's own cache would sit in front of that check). An idle minute in jvillage runs about 40% faster, with the same pictures.

## 14. Why a level slows down

Frames in jvillage cost more the longer the level runs, even when the player stands still. The game does this itself: `JazzWaterZone` spawns a `JazzWaterSplash` each time a pawn enters the water, and that actor spawns its droplets but never destroys itself and has a `LifeSpan` of 0, which means forever. Every one left behind is ticked in each frame and searched whenever any actor is destroyed.

- Recompiled, 640x480: 492 splashes after 10 game seconds, 3,509 after 50.
- The original in Wine, read from its memory: 2,108 after 10 seconds, 17,101 after 80. It piles up faster there, on the real clock.
- With `LifeSpan` set to 1 second in the class's defaults, for a trial, the level stayed at about 640 actors, and 10 game seconds took 16.3, 17.1 and 16.8 s of processor time in a row, against 15.9, 18.2 and 19.5 s without it.

The behaviour is the original's, so it stays the default, except on a TV, whose processor is the slowest and where `WaterSplashes` is on. `--fix-splashes` (`make jj3-fix-splashes`) corrects it: once a second `runtime/fixes.c` looks the class up in Unreal's object table and gives its defaults a `LifeSpan` of 1 second, and the same to splashes already there, as in a saved game. It looks again each time because a level change can throw the class away and load it anew.

## 15. Mouse look

`JAZZ3D.ini` has `UseDirectInput=False`, so the game reads the mouse from window messages: WinDrv captures it, takes each `WM_MOUSEMOVE` as a distance from the window's centre and puts the cursor back there. It captures only while `GetFocus` is its own window, and it gets there with `SetActiveWindow`. Windows gives an activated window the keyboard focus; pcrecomp's answer only marks it active, so the capture was refused and the view never turned. `runtime/mouse.c` answers four calls instead:

- `SetActiveWindow` and `SetForegroundWindow` give the window the focus too.
- `ClipCursor` with a rectangle means the game has the mouse, and 0 that it let go (Esc opens the menu). While it has it and the window has the desktop's focus, SDL reports movement alone, so the view turns past the screen's edge and no pointer has to be moved on Wayland. pcrecomp has such a mode too, but not with an OpenGL window.
- `SetCursorPos` only notes the new place while SDL reports movement.

WinDrv adds up every waiting move, each from the centre. Windows merges waiting moves into one and pcrecomp does not, so the next move is held until the game has put the cursor back (or for a tenth of a second).

- On a TV the remote gives a pointer that stops at the picture's edge, not movement alone. `runtime/mouse.c` takes the difference between two places as movement, and turns on by itself, up to 900 pixels a second, while the pointer rests in the outer 15% at a side. That ends 3 seconds after its last movement, or when the TV hides it.
- The game hides the cursor in play, so on a TV the runtime shows the system's while the game has the mouse.
- `User.ini` turns and looks with the arrows and walks with W, A, S and D, which a remote lacks. With `ArrowsWalk` the arrows press those in play. OK is a click only while the pointer is visible and Enter otherwise, so Enter presses the left button too.

pcrecomp sends a closed window (its button, or a terminate signal) as `WM_CLOSE` to the first window the game made, which for Unreal is a hidden dialog, so nothing happened. The event filter in `runtime/mouse.c` takes it and sends it to the window the game draws in, and Unreal shuts down. That had never run before, and it needed one more function: a destructor that is a single `ret` behind the linker's jump table, which the function finder leaves out. `tools/lift.py` now adds all of those (`bare_returns`).

pcrecomp also keeps the mouse inside the picture with `SDL_SetWindowMouseRect`. On X11, SDL does that with XFixes pointer barriers, and the server refuses one past the screen's edge with `BadValue`, which ends the program: a window bigger than the screen stopped the game as soon as it got the focus. `screen.c` is compiled to call `mouse_window_rect` instead, which sets no rectangle on X11. The window's grab still holds the mouse there, black bars included.

## 16. fixes.ini

Changes to the original are switches in `fixes.ini` in the save folder, one `Name=on` or `Name=off` line each with a comment that says what it changes. The first start writes it, and a switch added later is appended with its default to a file that lacks it.

- On by default: `MusicVolume`, as the game has no music without it, `SaveGames` and `BrokenMaps`, as without them the game ends, and `OpenGLBrightness`, as it only matters to who chose OpenGL. Off: `WaterSplashes` and `OpenGL`. On a TV both are on by default. An LG G5 (Mali-G510, 1.4 GHz) drew 26 frames a second with OpenGL in the title menu and 13 to 20 in `jvillage`, against 9 and 13 with the software renderer, before the changes of §26. The processor is the limit either way, at over 90% of a core.
- `--fix-splashes` and `--opengl` turn a fix on whatever the file says. `--no-fixes` does not read the file and corrects nothing by itself.
- Scripted runs neither read nor write the file, so comparisons do not depend on what a player chose. They use the defaults, but for a TV's `WaterSplashes`, which changes what happens in a level.
- With `--headless` the file's `OpenGL` is ignored, as there is no window to draw in.
- F10, a controller's Back button or the TV remote's channel up opens a menu of the switches (`runtime/menu.c`). It is drawn by the runtime with letters of its own into the game's picture, not with pcrecomp's popup menu, which needs a font on the system and SDL's renderer, so it cannot appear over OpenGL. While it is open the game gets no keys, but it does go on, as stopping it would also stop its sound mixing.
- The menu changes one word in the file and leaves the rest of it alone. `MusicVolume` and `OpenGL` are read at the start only, so for those it shows what the next start will use. In scripted runs `f10` opens it too, and nothing is written.

## 17. OpenGL ES and WebGL

The Raspberry Pi, the TV, the Switch and the browser surely have only OpenGL ES 2.0 or WebGL, which lack the calls of 1.x. gl4es translates all of those, but OpenGLDrv.dll can call only 40 (each place that uses a function pointer it looked up was listed from its machine code), nearly always with the same arguments. `runtime/gles.c` does those and stops the game by name at anything else.

- Polygons are gathered as triangles and drawn when something they are drawn with changes. One shader does what the game uses: a texture times the colour, times a light map, with an alpha test at one half. Names, selection and clip planes are for the editor's mouse picking and are left out.
- Unreal saves clearing the depth buffer by giving every second frame the depth range from 1 down to 0.5. WebGL refuses a range that runs backwards, so the range is swapped and the matrix mirrors the depth.
- `--opengles` uses it on Ubuntu. `make opengl-test` compares it, and WebGL in Chrome, with desktop OpenGL: the mean difference of a picture is under 0.05 and 0.35 of 255. It is not to the byte, as rounding differs.
- **The browser** ran the game on the page's own thread, so a game with a window hung the page; the tests had only used `--headless`. The game now runs in a worker (`PROXY_TO_PTHREAD`). It never rests there, so a canvas of the worker's own would never be shown: each WebGL picture goes to the page as an ImageBitmap, and the game waits for the page to show it. SDL 2.32 reads the sound's rate from the wrong thread, which `sound.c` corrects.
- **Garbage collection.** Core marks objects by serializing each one from inside the one that refers to it, thousands of calls deep. Chrome gives a worker about half the stack of a page, which overflowed. `runtime/garbage.c` puts the objects in a list instead, on every target; the pictures and sound did not change.

## 18. The settings window

Options > Advanced opens a real Windows window of Unreal's `Window.dll`: a list that draws its own items, with a text field, a drop-down list or a button laid over the chosen one. pcrecomp keeps the state of such windows but draws nothing, and its list box broke the game: Unreal puts numbers in the list instead of texts and asks for the row of a number, pcrecomp looked for a text, found none, and the game stopped with `Result!=LB_ERR`.

- `runtime/controls.c` replaces the list box: numbers as items, a height for each one, a scroll bar, the mouse wheel and the keys. The text field, the button and the drop-down list keep pcrecomp's behaviour and get a face, with some corrections: a field now tells the game that its text was changed (without that the game ignored what was typed), and Enter no longer deletes the selected text.
- `runtime/panel.c` lets the window draw into a picture of its own and lays that over the game's, like the F10 menu. So it works in both renderers, full screen and on targets without windows. A picture of 1040 by 720 or more shows it at twice the size.
- The letters are `runtime/letters.c`, shared with the F10 menu, as no target can count on a system font.
- Compared with the original in Wine: the same groups, rows and controls. There the arrow keys do nothing until the first click; here they work at once, as a TV or a console may have no mouse.
- Esc closes the window, which the original does not do. It closes when the key comes up, because the game reads the keys itself and would leave its own menu on the same press.
- The "..." beside a colour opens a window like Windows' own (`runtime/colour.c`): the 48 basic colours, and red, green and blue. It works with the mouse, the keys and a controller. The game expects its call to wait for the answer, which would stop its own loop; instead the call answers "nothing chosen" at once, and a chosen colour presses the same button again and is then given at once.
- Some of those colours had lost their red: MSVCRT turns text into a number through a buffer of 20 letters and counts on Windows to fill it when the text is longer, and pcrecomp left it empty. So any number with that much text behind it was 0. Corrected in `runtime/unicode.c`; the colours now match the original in Wine.
- `make targets` opens the window, changes two settings and closes it on every target.

## 19. Controllers

`runtime/pad.c` reads a controller through SDL. While the game holds the mouse (play) the sticks and most buttons are the joystick that the game asks Windows for, so the bindings in its `User.ini` apply; the rest are keys and mouse buttons. Otherwise (the game's menu, the settings window, the F10 menu) the D-pad and left stick are the arrow keys, A is Enter and B is Esc.

- The game looks for a joystick at the start only. In a window one is always reported, at rest until a controller is plugged in, so it can be plugged in later.
- In scripted runs a joystick is reported only if the script uses `pad=` or `stick=`. Its presence alone changes what the companions in a level do, so pictures of a script with and one without cannot be compared.
- On the webOS TV the remote's channel down is Esc. Channel up is F10, and so is red on a remote that has it; in play, with "Arrows walk" on, channel up jumps. Back is left to the TV.

## 20. Saved games

Saving and loading were both broken in the original; the patch's ReadMe lists them as still to fix. `SaveGames=on`, the default, corrects both.

- **Loading:** Unreal reads `..\Save\Save1.usa` as a map called `..` and a place in it, and does not find it. A name that starts with a drive stays whole, so `SavePath` in the save folder's `JAZZ3D.ini` becomes `C:\Save`. Off puts `../Save` back.
- **Saving:** it collects garbage in the middle of a level's tick. Actors that were destroyed in that tick are freed, but stay in the level's list of new actors, which is walked right after. The original in Wine also stops after saving. The runtime takes them out of the list when `SaveGame` returns (`runtime/fixes.c`), if a level's tick is running: a quick save (F6) comes from the keyboard between two ticks, when the list is a leftover of the last one.
- **An error that the game catches could end the program,** for example a save that is not found. The lifter splits a large function into pieces, and the jump from one piece to the next dropped the function's exception frame, so the catch had nowhere to land. `runtime/seh.c` now keeps a frame that still belongs to the running function.
- **The player's own copy:** pcrecomp reads and writes through the save folder, but moved and deleted files in the game folder. `runtime/files.c` replaces both: saves go to `Save` in the save folder, and a save that came with the copy is hidden by a new one, never deleted. Builds before this one wrote saves into the game folder.

## 21. Every map

Each of the 29 maps was loaded and played with random keys, controller input, saves and loads for 25 seconds, and jvillage for a minute with six seeds.

The original cannot play three of them. `BrokenMaps=on` in `fixes.ini`, the default, corrects that (`runtime/maps.c`):

- `tomswamp` is a swamp with hills and trees that was saved unfinished. It has no starting place, and its walls have no zone numbers, so Unreal takes every place for solid rock and the player "fell out of the world". Every open space becomes zone 1, and the player starts at the light nearest the middle that has room.
- `Autoplay` holds four cameras of the level editor and nothing else: no walls, no floor. The title level opens instead.
- `JRocket2Alec` has more surfaces in view than the software renderer's list has room for: 1024, unchecked, and 1053 were needed. The list is only read to clear a cache after each view, so what does not fit is kept outside and cleared there.

## 22. MMX on the host's vectors

The software renderer and the music mixer are MMX code: four values in one instruction. pcrecomp's helpers do them one after the other. `runtime/mmx.h` gives the lifted files of `SoftDrv` and `Galaxy` the same operations on SSE2 (also in the browser, as WebAssembly SIMD) or NEON, with the same bits; other hosts keep pcrecomp's. `make mmx-test` compares each one with pcrecomp's on two million random values.

Nine seconds of jvillage at 640x480 on a laptop took 12.9 s of processor time before and 8.6 s after, of which a few percent come from a shorter search through the exception frames at each indirect call (`runtime/seh.c`). `-O2` for these files gave nothing on top. What is left is spread over the engine.

## 23. Playing a level to its end

`tests/levels.txt` plays from the start of jvillage through its exit, through all of JCanyon and through all of JCastle into its basement, with nothing in the game changed. `tests/basement.txt` plays the basement and back into JCastle, on his own health too. `make levels` compares the pictures and sound of both on Windows (Wine) and in Chrome with Ubuntu's.

- Fixed key times do not work for this: one bite from a turtle and every later turn is off. So a script can name places instead. What follows waits until he is there; after a minute without arriving, or when he dies, the run stops with code 3.
  - `goto=X/Y` walks there and `dash=X/Y` dashes there.
  - `leap=X/Y` runs to this place and jumps off it, `jump=X/Y` the same from a dash. What follows waits until he lands. A leap covers about 500 units, a jump about 600.
  - `fight=X/Y` shoots the enemy nearest to this place until it is dead. A shot flies the way the camera looks (`MyCameraRotation`), which is not quite the way he does, so that is what he aims with, by the arrow keys. Aimed by his own view, only enemies that walked into a shot were hit.
  - Where he does not get on, he hops, and after three seconds steps aside. That gets him around a pillar, not around a building.
  - `swim=X/Y/Z` swims there, up with the jump key and down with the duck key. He swims the way he looks, and a fight leaves him looking up, so it also levels his view: without that he rose past a lever under water and drowned before the closed gate.
- `runtime/walk.c` reads where the player and his enemy are from Unreal's own objects and uses the keys a player has: the arrows to turn, W, A, S, D, space and the left mouse button. Each step done is a `[walk]` line with his position and health; `--verbose` adds one a second.
- A level's exit takes him to the next level, which also counts as arriving.
- The first pickup of a kind opens a help message (`TutorialCheck`), and while it is open (`bShowTutorial`) he can neither walk nor turn. A player closes it with fire, so a script does the same and says `closes a message`. Before that, a fire cell dropped by the great red lizard stopped him for good beside its body.
- JCanyon's streams of lava cost 8 to 12 health a second, so he jumps over them: from a dash, where they are narrow, and over the last by a stone in its middle.
- JCastle's exit is behind the throne room. The way: from the gallery down into the library, to the switch between its shelves, through the hidden door this opens into the great hall, past the trigger that unlocks the throne room, and there the red lizard, whose death opens the last door. Fight it from north of the round basin between the door and its throne: in the basin his shots hit the rim.
- JCastleBas has a script of its own, `tests/basement.txt`, so that it can play next to the other three. He has 100 health there and six carrots of 8 on the way, so its script had to learn to fight; before that it filled his health up seventeen times. He now arrives with 18. The way:
  - The lever at -150/1824 opens the trapdoor at 0/1640. From the hall below, go east along the bridge at y -1160. The pit on both sides of it kills.
  - From 2720/-2500 swim through the tunnel by 2120/-3400, 640/-2860 and 370/-1960 into the flooded room, and climb out at 300/-820. At the tunnel's mouth he can get stuck just under the surface, probably on an enemy that followed him: go in by 2790/-3000 and 2780/-3085.
  - Along the ledge at y -560 to 2300/-600, down into the low hall, and along the corridor at y 0. Shoot the sentry tower at 4736/0 from 3900/0. The lever at 4864/420 opens a gate at 2240/-768, the one at 4864/-420 a cage with two carrots.
  - Behind that gate a red lizard, whose death opens the lift's gate at 2032/-2000. The lift at 1590/-2420 takes five seconds up and soon goes down again. At the top a carrot, a turtle and two sentry towers, and at -430/-2540 the wheel for the water gate at -480/-3376.
  - Back through the water and that gate to the south shore at -960/-3900, and by the crate at -2140/-3120 over the wall. The crate stands at an angle: jump square at the middle of a side, from -1990/-3405 to -2072/-3228, as at its corner he slides off. From the crate he lands on the wall's very edge, so he steps in to -2460/-2960 first. Shoot its two sentry towers from behind, or they shoot him off the platform.
  - The platform at -3440/-3328 leaves when he stands on it. At x -4450 a beam sweeps him off: jump onto the beam and down onto the platform again. `shoot=X/Y`, which is `fight=` standing still, is for the two towers after it.
  - Before the lift at -8448/-1792 two lizards, one waiting there and one that ran after him. Shoot both: one that comes to lie under the lift sends it back every 15 seconds, and with it every mover of its group, also the lever under water, whose return closes the gate it had opened.
  - That lift, the spiral stair at -6700/1330 and on top of it the bar at -6464/1302: "THE BASEMENT IS NOW OPEN". That is the door in the ramp at y -100.
  - Below it the corridor at y 600 ends in water. Two lizards follow him along it and block him in the water, so he waits for them at x -6350. Dive under the wall at -7240/675 and swim south to the lever at -7424/3984, which opens the passage west.
  - There the wheel at -8480/-1152/3136 opens the grate in the kitchen above. A wheel takes three seconds. All movers of the map share one group, and when the lift comes down on a lizard they all turn back, so he holds on to the wheel for a second try.
  - Round by the ramp to the kitchen, down the grate at -8620/-1160, and the second wheel opens the grate under water at -7424/3616.
  - Through that, along the tunnel, up the flooded shaft at -8700/3600 and west through the woods to two lifts. Wait beside the second one: under it he stops it. It comes down when he is within 200 of -14374/3858 and leaves after three seconds, so first shoot the two lizards and the turtle that follow him, away from it, and then give it eight seconds to go back up.
  - On the roof the great red lizard. Its death opens the door to the child, who stands in the way: pass on the south side, by -14940/3535, and only then turn to the portal at -15040/3586, which takes him within some 45 of its middle. The portal leads to the hall where the level began, and from there the stairs at 903/1392 back to JCastle.
  - What stays shut: the lock in the hall that asks for a gem has no event, so a gem does nothing there.
- What saves his health in the basement:
  - `guard=WITHIN/BACK/SECONDS`: from there on, on every walk and in every fight, he turns to an enemy within that distance who comes at him, shoots, and steps back when it is nearer than BACK. Touching them had cost most of his health: 6 for a turtle, 9 for a lizard, and he had walked into them.
  - `style=CLOSE/QUARTERS`: how near `fight=` goes, and for how many quarters of a second he runs to one side. Running wide at a distance of 800 lets every shot of the two towers on the wall miss; standing still cost him 72 there.
  - `dash=` through the corridor to the kitchen wheel, whose tower takes 150 damage: killing it cost more than passing it.
  - Which setting goes where was found by trying ten on each piece of the way and going on from the best. A run is the same every time, but any change early in it changes every later fight, so after an edit the pieces behind it may have to be tried again.
- `fight=` leaves out enemies more than 800 above or below him, such as one that fell down a lift shaft.
- `clear=X/Y` shoots every enemy within 350 of a place and at his height, for twelve seconds at most, and goes on at once when nobody is there. A turtle that follows him to the crate stands in his way in one run and not in the next.

## 24. Extras

`runtime/extras.c` holds the lists behind F8, `runtime/menu.c` draws them. The key is free: the game binds it to `Orders`, a command for Unreal's bots that no script here has.

- A level opens through `UGameEngine::SetClientTravel`, as the console's `open` does, but with an absolute address: a relative one would keep the `?load=` of a saved game.
- A thing is made by `UObject::StaticLoadClass` and `ULevel::SpawnActor`, not by the console's `summon`: that one needs `bCheatsEnabled`, which nothing in the scripts turns on. It is tried at a few distances and heights in front of the player, and the menu says so when none has room.
- Both wait for the end of the level's tick, as in the middle of it the game walks the list of actors that a new one is added to.
- Which maps no exit leads to, and which classes no map holds, was read from the packages. The copy has the patch 1.3c in it, so some of them may be the patch's: its ReadMe calls `Q` a test map and `JLow` work in progress.
- `BasicBlob`, `GiantBasicBlob`, `TinyBasicBlob` and `JazzTestCreature` have no mesh, and no package holds one for them. The four blobs in `JLow` are invisible for the same reason. Only `LavaBlob` has a model.
- The bubble and lightning cells fit no weapon in their own tables, so they can be picked up but not fired. All others fire; the arrows, sound, stone and water have no mesh and cannot be seen.
- `Maps` of this copy also holds an empty map in a file called `JMPAmazing`, without an ending, which Unreal finds before `JMPAmazing.unr`. The menu asks for the second. `Jazz3D.unr` is the title from before the patch (the logo on black, "JAZZ 3 VER 013D"); it is in the list, its menu works, and a thing cannot be made in it, as in the present title.
- Left out as there is nothing to see or do: `JazzTestCreature`, `JazzVehicleInventoryItem` ("Not implemented" in its script), and `JackrabbitGun` and `JazzNormalCell`, which Jazz always has.

## 25. Speed over a long play

Played through three levels by script (`tests/levels.txt`), a second of the game cost about the same processor time at the end as at the start (1.2 to 1.9 s before the change below, with another copy running beside it); only the splashes of §14 add to it, up to 1 s more by the end of jvillage. So nothing else piles up. The cost itself was spread thin over the lifted code, which kept the x86's registers in global variables and read them back after every write to the guest's memory.

pcrecomp has switches against that, now on for every target (`runtime/CMakeLists.txt`): `RECOMP_LOCAL_REGS` and `RECOMP_X87_LOCAL` keep the registers and the floating-point stack in a function's own variables between calls, and the guest's memory starts at a fixed address on 64-bit Linux (`RECOMP_MEM_BASE`) or at 0 in 32-bit programs (`RECOMP_FLAT_MEMORY`). Windows, macOS and the Switch keep the address in a variable, as a fixed one might be taken there.

Six seconds of a level at 640x480, with loading, in seconds of processor time on a laptop:

| Level | Before | After |
|---|---|---|
| jvillage | 6.8 | 3.5 |
| jcanyon | 5.0 | 2.8 |
| jcastle | 5.4 | 2.8 |

Our exception code continues in a catch from inside the search for an indirect call's target, and reads `ebp` there, so `runtime/machine.h` writes the registers back before each such search. Without that the first caught exception ended the program. `Fire.dll` stays without the switches: its code patches itself, and gcc 12 needed over 7 GB of memory for one such body.

## 26. Speed on a TV

The same six seconds of `jvillage`, from start to exit, on an LG G5 (Cortex-A78 at 1.4 GHz, a 32-bit program), with OpenGL:

| Change, each on top of the one before | Seconds |
|---|---|
| Before | 60.7 |
| Direct jumps, memory that is not volatile, `-O2`, a fixed address | 32.6 to 34.0 |
| Registers together, each in 8 bytes of its own, no SLP vectorizer | 26.2 to 28.4 |

Pictures and sound stay the same, byte for byte. In play, on the real clock, the same level went from 13 to 20 frames a second to 32 to 49, and the title menu from 26 to 50. A laptop gains as well: `tests/jj3.txt` takes 10.2 s instead of 21.2.

- **Jumps between the pieces of a function.** The lifter cuts a large function into pieces, and a jump from one to another went through the search for an indirect call's target. `tools/lift.py` turns those into calls of the piece itself where the address is known (`resume_points`).
- **Entries in the middle of a function** call that function as their last step. With the direct jumps clang folded such an entry into the jump and kept the call, so a loop through it filled the stack and the browser version stopped. The lifter now writes `JOIN_ENTER` there, which is a jump for clang.
- **Memory.** pcrecomp reads the guest's memory through `volatile`, so the compiler may keep nothing. Only one thread runs the game's code at a time, so `runtime/machine.h` drops it.
- **Fixed address.** On webOS the program is no longer position-independent and loads at 0x60000000, above the game's modules. A 32-bit ARM program otherwise computes the address of each global first.
- **Registers.** The x86's registers were loose global variables. Together in one struct (`runtime/registers.h`) they need one base address. That alone made it slower, 37 to 39 s: gcc then wrote and read neighbours two or four at a time, and a processor has to wait when it reads at once what was just written in parts. With 8 bytes for each, and `-fno-tree-slp-vectorize`, it can't.
- **The clock.** The game asks the time all the time, and dividing 64 bits is a function call on 32-bit ARM. The nanoseconds fit in 32.

pcrecomp declares those registers itself, so the build makes changed copies of two of its files in its own folder (`together`), and stops if pcrecomp's lines are no longer the ones it knows.

What is left is spread thin: no function takes over 10%.
