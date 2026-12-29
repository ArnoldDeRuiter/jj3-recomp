/* pad.c: a game controller. */
#pragma once
#include <stddef.h>
void pad_init(void);
void pad_pump(void);
int pad_named(const char *name, size_t n);     /* a button for the script, or -1; the script's pad is then the only one */
void pad_script(int button, int down);
void pad_script_stick(int axis, int percent);  /* left x and y, right x and y */
int mouse_taken(void);                         /* mouse.c: the game holds the mouse, as it does in play and not in a menu */
void mouse_shoot(int down);                    /* mouse.c: the left button */
extern const win32hle_shim pad_shims[];
