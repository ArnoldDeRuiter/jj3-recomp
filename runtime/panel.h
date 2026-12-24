/* A window of Unreal's own beside the game's (Options > Advanced), laid over the game's picture: panel.c. Its controls: controls.c. */
#pragma once
#include "machine.h"
#include "letters.h"

int panel_shows(uint32_t window);              /* the window is the panel or inside it */
uint32_t panel_root(void);                     /* the panel's own window, or 0 */
void panel_changed(void);
void panel_frame(void);                        /* once a frame, on the window's thread */
const unsigned *panel_picture(int width, int height, int *w, int *h);     /* as menu_picture; NULL without a panel */
void panel_mouse(uint32_t message, int x, int y);                          /* in the game's screen coordinates */
extern const win32hle_shim panel_shims[], control_shims[], text_shims[];

int colour_is_open(void);                      /* colour.c: the window to choose a colour, over the panel */
int colour_key(unsigned vk, int down);         /* nonzero: it took the key */
void colour_mouse(uint32_t message, int x, int y);                         /* in the game's picture */
const unsigned *colour_picture(int width, int height, int *w, int *h);
extern const win32hle_shim colour_shims[];
uint32_t control_clicked(void);                /* the button that was pressed last */
void control_click(uint32_t button);           /* press it again, soon */

uint32_t control_dropped(void);                /* the combo box whose list is open, or 0 */
void control_draw_list(const Canvas *to, int x, int y, int w);             /* that list, w wide */
int control_list_height(void);
void control_pick(int y);                      /* a click so far down in it; -1: beside it */
int control_scrolls(uint32_t message, int x, int y);                       /* the mouse is on a list's scroll bar, which took it */
int control_is_builtin(uint32_t proc);         /* a window procedure of Windows' own */

uint32_t call1(const char *name, uint32_t a);
uint32_t call2(const char *name, uint32_t a, uint32_t b);
void client_size(uint32_t window, int *w, int *h);
void gdi_draw_into(uint32_t dc, uint32_t *pixels, int w, int h, int x, int y, const int clip[4]);     /* gdi.c: a window at x, y in a picture */
int gdi_canvas(uint32_t dc, Canvas *to, int *x, int *y);                    /* gdi.c: where it draws; 0 for nowhere */
