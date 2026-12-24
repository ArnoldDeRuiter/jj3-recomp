/* The switches of fixes.ini, for the menu that changes them. */
#pragma once
#include "machine.h"
typedef struct {
    const char *name;                          /* in fixes.ini */
    int *to, on;                               /* what it switches, and its default */
    int restart;                               /* read only at the start: a change waits for the next one */
    const char *label, *help[2];               /* in the menu */
    const char *about;                         /* above it in fixes.ini */
} Fix;
extern const Fix fixes[];
extern const int fixes_count;
int fix_is_on(int k);                          /* now, or for one that waits, from the next start */
void fix_switch(int k);                        /* the other way, also in fixes.ini */

recomp_func_t fixes_replaces(uint32_t va);      /* the game's function at this address, corrected, or NULL */
extern int g_fix_saves;

/* menu.c: F10 */
int menu_key(unsigned vk, int down);           /* a Windows key code; nonzero: the menu took it */
const unsigned *menu_picture(int width, int height, int *w, int *h);   /* the panel for a picture of that size, blue lowest, top row first; while closed, that of a panel, or NULL */
int menu_is_open(void);
void menu_init(void);
void menu_draw(void);                          /* over the software renderer's picture */
void opengl_brightness(void);                  /* opengl32.c: the brightness fix went on or off */
