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
extern int g_fix_saves, g_fix_maps, g_arrows_walk;
recomp_func_t maps_replaces(uint32_t va);      /* maps.c */
uint32_t call_method(uint32_t object, uint32_t va, int n, const uint32_t *args);     /* maps.c: a function of the game's own */
int object_is_a(uint32_t object, const char *name);                         /* maps.c: of this class or one that extends it */
uint32_t class_field(const char *class, const char *name);                 /* walk.c: its offset in an object */
uint32_t player_now(void);                     /* walk.c: the player's own pawn, or 0 */
const char *level_name(uint32_t level);        /* walk.c */

/* Core's table of objects (its export GObjObjects), and the fields of Unreal 400's objects, classes and properties. */
enum { OBJECTS = 0x1029BC80, OBJECT_OUTER = 0x18, OBJECT_NAME = 0x20, OBJECT_CLASS = 0x24, SUPER = 0x28, PROPERTY_OFFSET = 0x48, PROPERTY_MASK = 0x5C, CLASS_DEFAULTS = 0x4D4 };
int object_is_named(uint32_t object, const char *name);

/* menu.c: F10 */
int menu_key(unsigned vk, int down);           /* a Windows key code; nonzero: the menu took it */
const unsigned *menu_picture(int width, int height, int *w, int *h);   /* the panel for a picture of that size, blue lowest, top row first; while closed, that of a panel, or NULL */
int menu_is_open(void);
void menu_close(void);
void menu_init(void);
void menu_draw(void);                          /* over the software renderer's picture */
void opengl_brightness(void);                  /* opengl32.c: the brightness fix went on or off */

/* extras.c: F8 */
typedef struct { const char *name, *label, *kind, *help; } Extra;
enum { EXTRA_LEVELS, EXTRA_THINGS, EXTRA_LISTS };
extern const Extra *const extras[EXTRA_LISTS];
extern const int extras_count[EXTRA_LISTS];
void extras_choose(int list, int k);           /* done at the end of the level's tick */
const char *extras_said(void);                 /* why the last choice did not work, or NULL */
void extras_forget(void);                      /* that message */
void extras_tick(uint32_t level);
