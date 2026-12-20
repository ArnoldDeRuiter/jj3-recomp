# Census: Jazz Jackrabbit 3

Moved here from jj1-recomp on 2026-12-20.

Trial of 18 December 2026, from `Jazz Jackrabbit 3 + Unofficial Patch v1.3c.zip` unpacked to `games/jj3`. Nothing was
built or kept; the lift went to a throwaway folder.

**What it is.** Epic's unfinished 3D Jazz Jackrabbit 3 on Unreal Engine 1 build 400, the engine of Unreal Tournament
(compiled 17 November 1999). The game's own code is UnrealScript in `System/*.u`, run by the engine's virtual machine;
only the engine is x86. The unofficial patch 1.3c (by JazzGruff, 2011 to 2013) changes only data: `.u` packages, maps,
music and `.ini` files. Every program file is Epic's of 1999 and 2000.

**Programs the game loads**, from `System/JAZZ3D.ini`: `Jazz3d.exe` with Core, Engine, Window, WinDrv, Render, a render
device (`D3DDrv` is configured; `SoftDrv` draws in software), Galaxy (sound; the same library as Battery Check and JJ2),
Fire, IpDrv, UWeb and the shipped `MSVCRT.dll`. `Jazz3dEd.exe` (a Visual Basic 5 editor front end), `Editor.dll`,
`UCC.exe`, `Setup.exe` and the Glide, MeTaL, SGL and OpenGL drivers are not needed to play.

| Module | Functions | Lines of C | Lift errors | Not translated |
|---|---|---|---|---|
| Jazz3d.exe | 2,051 | 58,899 | 0 | 0 |
| Core.dll | 7,502 | 214,214 | 0 | 0 |
| Engine.dll | 13,181 | 469,980 | 0 | 50 (3DNow!) |
| Render.dll | 1,179 | 60,912 | 0 | 115 (3DNow!) |
| Window.dll | 3,043 | 84,980 | 0 | 0 |
| WinDrv.dll | 887 | 26,267 | 0 | 0 |
| SoftDrv.dll | 2,656 | 111,035 | 0 | 0 |
| D3DDrv.dll | 1,076 | 35,354 | 0 | 0 |
| Galaxy.dll | 1,482 | 94,861 | 0 | 179 (3DNow!) |
| Fire.dll | 621 | 30,499 | 0 | 0 |
| IpDrv.dll | 1,709 | 42,289 | 0 | 0 |
| UWeb.dll | 466 | 12,695 | 0 | 0 |
| MSVCRT.dll | 3,855 | 158,652 | 0 | 4 (`fnstenv`, `fldenv`) |
| Together | 39,708 | 1.4 million (74 MB) | 0 | 348 |

Functions were seeded from each module's entry and exports. The 3DNow! code runs only on AMD processors: the runtime
reports a Pentium MMX, as for the other games, so the engine takes its x87 and MMX paths.

**What it needs beyond Battery Check and JJ2:**

1. **Several modules at once.** Thirteen PE files, each lifted, loaded at its own base and calling each other by export.
   Our lift takes one program. pcrecomp has the parts (`runtime/native32/modules32.c`, `tools/pe/rebase.py`), proven on
   Unreal Tournament ([ut99-recomp](https://github.com/sp00nznet/ut99-recomp), 14 modules, playable).
2. **C++ exceptions and SEH.** Every module imports `_CxxThrowException`, `__CxxFrameHandler` and `_except_handler3`;
   Unreal's `guard`/`unguard` catches its own throws. pcrecomp has `native32/eh32.c` and `tools/lift/eh32.py` for it.
3. **Unicode Windows.** The engine runs in Unicode. About 106 imported calls have no answer, mostly the `W` forms of
   calls pcrecomp answers in ANSI: 50 in user32 (windows, messages, properties, menus), 36 in kernel32 (files, paths,
   modules), 5 in advapi32 (registry), 4 in gdi32, 5 in winmm (Galaxy's mixer and CD calls), and single ones in shell32,
   comctl32, comdlg32 and wsock32. The count is a lower bound: any name pcrecomp mentions counted as answered.
4. **A renderer.** `D3DDrv` needs Direct3D 7. `SoftDrv` draws into memory, which fits the Wine comparison and every
   target; the patch's "improved graphics" have to be checked in it.
5. **The size.** 1.4 million lines is about 15 times JJ2. Building takes long, and the 32-bit TV and browser will need
   their memory checked first.

**Verdict.** Feasible with pcrecomp's multi-module and exception support, with no lift errors to fix first. It is a
bigger job than JJ2: the module loader, exceptions and about a hundred Unicode calls come before the first picture.
