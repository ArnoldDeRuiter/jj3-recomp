# Scripts

`--script` takes items separated by commas, each `MILLISECONDS:WHAT`. Times are the game's own clock, not the wall
clock's: with a script the clock is virtual, so every run gives the same pictures and sound. `--script @FILE` reads the
items from a file, in which lines that start with `#` are skipped; `tests/` holds examples.

| Item | Effect |
|---|---|
| `32000:enter` | Press a key and let go 80 ms later |
| `32000:right*1500` | Hold it for 1500 ms |
| `32000:lmb*500` | The same for a mouse button, `lmb` or `rmb` |
| `32000:at=320/240` | Put the pointer at this pixel of the picture, for the buttons after it |
| `32000:mouse=40/-10` | Move the mouse by so many pixels |
| `32000:pad=a*200` | Hold a controller's button: `a b x y lb rb lt rt ls rs back start up down left right` |
| `32000:stick=0/100/0/0` | Both sticks (left x and y, right x and y) in percent, until the next one |
| `32000:shot` | Save the next picture |
| `32000:film*500` | Save every picture for 500 ms |
| `32000:poke=10A1C200=02` | Write bytes (hex, in memory order) at a 32-bit address |
| `32000:wait=10A1C200=05` | Hold everything after this item until those bytes are there; fails after a minute |
| `32000:end` | Stop |

Keys: `enter space esc up down left right ctrl alt shift tab y n p w a s d f1 f2 f3 f6 f7 f8 f10 1 2 3 4`.

## Walking and fighting

These steer Jazz through a level, by the keys and the mouse. What follows one of them waits until it is done. Places are
the level's own units.

| Item | Effect |
|---|---|
| `goto=X/Y` | Walk to this place |
| `dash=X/Y` | The same, dashing |
| `leap=X/Y`, `jump=X/Y` | Run, or dash, to this place and jump off there |
| `swim=X/Y/Z` | Swim to this place |
| `fight=X/Y` | Shoot the enemy nearest to this place until it is dead, moving |
| `shoot=X/Y` | The same, standing still |
| `clear=X/Y` | Shoot everyone close to this place, if there is anyone |
| `guard=WITHIN/BACK/SECONDS` | From here on, first shoot whoever comes this near, stepping back from those nearer than `BACK`, for so long at most; `guard=0/0/0` ends it |
| `style=CLOSE/QUARTERS` | From here on `fight=` goes this near, and runs to one side for so many quarters of a second |

How they work, and what was learnt from using them, is in decisions, section 23.

`--realtime` plays a script on the real clock, with window and sound, to try the live path. `--date YYYY-MM-DD` and
`--time HH:MM:SS` set the clock the game sees.
