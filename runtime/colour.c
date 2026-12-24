/* Windows' window to choose a colour, for the level editor's colours in Options > Advanced. The game's button asks and hears "nothing chosen" while this
   opens over the panel; a colour that is chosen presses that button again, and then the game gets it at once. No loop runs inside the game's own. */
#include "panel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 236, HEIGHT = 216, TITLE_H = 15, ACROSS = 8, DOWN = 6, CELL_W = 27, CELL_H = 15, GRID_X = 10, GRID_Y = 22, BAR_X = 24, BAR_W = 170, BAR_Y = 120, BAR_STEP = 18, SHOW_Y = 176, BUTTON_Y = 194, BUTTON_W = 60, BUTTON_H = 16 };
enum { ON_GRID, ON_RED, ON_GREEN, ON_BLUE, ON_BUTTONS, ROWS };
enum { KEY_ENTER = 0x0D, KEY_ESC = 0x1B, KEY_PAGE_UP = 0x21, KEY_PAGE_DOWN, KEY_LEFT = 0x25, KEY_UP, KEY_RIGHT, KEY_DOWN, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202 };
enum { CHOOSE_RESULT = 12, CHOOSE_FLAGS = 20, CHOOSE_INIT = 1 };       /* CHOOSECOLORA */

/* The basic colours of Windows' own window, row by row, red highest. */
static const uint32_t basic[DOWN * ACROSS] = {
    0xFF8080, 0xFFFF80, 0x80FF80, 0x00FF80, 0x80FFFF, 0x0080FF, 0xFF80C0, 0xFF80FF, 0xFF0000, 0xFFFF00, 0x80FF00, 0x00FF40, 0x00FFFF, 0x0080C0, 0x8080C0, 0xFF00FF,
    0x804040, 0xFF8040, 0x00FF00, 0x008080, 0x004080, 0x8080FF, 0x800040, 0xFF0080, 0x800000, 0xFF8000, 0x008000, 0x008040, 0x0000FF, 0x0000A0, 0x800080, 0x8000FF,
    0x400000, 0x804000, 0x004000, 0x004040, 0x000080, 0x000040, 0x400040, 0x400080, 0x000000, 0x808000, 0x808040, 0x808080, 0x408080, 0xC0C0C0, 0x400000, 0xFFFFFF };

static int g_open, g_answered, g_row, g_cell, g_cancel, g_held = -1, g_changed, g_scale = 1, g_left, g_top;
static uint32_t g_button, g_was, g_now_is;     /* the button that asked, and the colours, red highest */
static uint8_t g_taken[256];                   /* keys that went down here come up here */

int colour_is_open(void)
{
    if (g_open && !hle_is_window(g_button)) g_open = 0;
    return g_open;
}

static uint32_t turned(uint32_t c) { return (c & 0xFF00u) | c >> 16 | (c & 0xFFu) << 16; }

static void c_ChooseColorA(void)               /* (CHOOSECOLORA *) */
{
    const uint32_t at = A32(0);
    if (g_answered) { g_answered = 0; MEM32(at + CHOOSE_RESULT) = turned(g_now_is); RET(1, 1); }
    g_button = control_clicked();
    g_now_is = g_was = MEM32(at + CHOOSE_FLAGS) & CHOOSE_INIT ? turned(MEM32(at + CHOOSE_RESULT) & 0xFFFFFFu) : 0;
    g_open = 1, g_row = ON_GRID, g_cell = 0, g_cancel = 0, g_held = -1, g_changed = 1;
    for (int k = 0; k < DOWN * ACROSS; k++) if (basic[k] == g_now_is) { g_cell = k; break; }
    RET(0, 1);
}
const win32hle_shim colour_shims[] = { { "ChooseColorA", c_ChooseColorA }, { NULL, NULL } };

static void finish(int chosen)
{
    g_open = 0;
    panel_changed();
    if (chosen && hle_is_window(g_button)) g_answered = 1, control_click(g_button);
}

static int part(int bar) { return (int)(g_now_is >> (16 - 8 * bar) & 0xFFu); }
static void set_part(int bar, int value)
{
    value = value < 0 ? 0 : value > 255 ? 255 : value;
    g_now_is = (g_now_is & ~(0xFFu << (16 - 8 * bar))) | (uint32_t)value << (16 - 8 * bar);
}

static void move(int across, int down, int page)
{
    if (g_row == ON_GRID) {
        const int x = g_cell % ACROSS + across, y = g_cell / ACROSS + down;
        if (y >= DOWN) { g_row = ON_RED; return; }
        g_cell = (y < 0 ? 0 : y) * ACROSS + (x < 0 ? 0 : x >= ACROSS ? ACROSS - 1 : x);
        g_now_is = basic[g_cell];
        return;
    }
    if (g_row <= ON_BLUE) set_part(g_row - ON_RED, part(g_row - ON_RED) + across + page * 16);
    else if (across) g_cancel = across > 0;
    g_row += down;
    if (g_row >= ROWS) g_row = ROWS - 1;
}

int colour_key(unsigned vk, int down)
{
    if (vk > 255 || (!down && !g_taken[vk])) return 0;
    if (!colour_is_open()) { g_taken[vk] = 0; return !down; }
    g_taken[vk] = (uint8_t)down, g_changed = 1;
    if (vk == KEY_ENTER && !down) finish(!(g_row == ON_BUTTONS && g_cancel));      /* as it comes up, as the panel's Esc does */
    else if (vk == KEY_ESC && !down) finish(0);
    else if (down) move((vk == KEY_RIGHT) - (vk == KEY_LEFT), (vk == KEY_DOWN) - (vk == KEY_UP), (vk == KEY_PAGE_DOWN) - (vk == KEY_PAGE_UP));
    return 1;
}

void colour_mouse(uint32_t message, int x, int y)
{
    x = (x - g_left) / g_scale, y = (y - g_top) / g_scale;
    if (message == WM_LBUTTONUP) { g_held = -1; return; }
    if (message == WM_LBUTTONDOWN) {
        const int column = (x - GRID_X) / CELL_W, row = (y - GRID_Y) / CELL_H, bar = (y - BAR_Y) / BAR_STEP;
        if (x >= GRID_X && y >= GRID_Y && column < ACROSS && row < DOWN) g_row = ON_GRID, g_cell = row * ACROSS + column, g_now_is = basic[g_cell];
        else if (y >= BAR_Y && bar < 3) g_held = bar, g_row = ON_RED + bar;
        else if (y >= BUTTON_Y && y < BUTTON_Y + BUTTON_H && x >= GRID_X && x < GRID_X + BUTTON_W) { finish(1); return; }
        else if (y >= BUTTON_Y && y < BUTTON_Y + BUTTON_H && x >= GRID_X + BUTTON_W + 8 && x < GRID_X + 2 * BUTTON_W + 8) { finish(0); return; }
    }
    if (g_held >= 0) set_part(g_held, (x - BAR_X) * 255 / (BAR_W - 1));
    g_changed = 1;
}

static void word(const Canvas *to, int x, int y, const char *s, uint32_t colour) { draw_text(to, x, y, s, (int)strlen(s), colour); }

const unsigned *colour_picture(int width, int height, int *w, int *h)
{
    static uint32_t plain[WIDTH * HEIGHT], *big;
    static int big_scale;
    int scale = width / 520 < height / 360 ? width / 520 : height / 360;
    if (scale < 1) scale = 1;
    if (WIDTH * scale > width || HEIGHT * scale > height) return NULL;
    *w = WIDTH * scale, *h = HEIGHT * scale;
    g_scale = scale, g_left = (width - *w) / 2, g_top = (height - *h) / 2;
    if (!g_changed && big && big_scale == scale) return big;
    if (big_scale != scale) {
        free(big);
        if (!(big = malloc((size_t)*w * (size_t)*h * 4))) hle_fatal("no memory for a %dx%d window", *w, *h);
        big_scale = scale;
    }
    g_changed = 0;
    const Canvas to = { plain, WIDTH, 0, 0, WIDTH, HEIGHT };
    const uint32_t face = 0xC8C8C8, dark = 0x303030, chosen = 0x000080;
    draw_box(&to, 0, 0, WIDTH, HEIGHT, dark), draw_box(&to, 1, 1, WIDTH - 2, HEIGHT - 2, face), draw_box(&to, 1, 1, WIDTH - 2, TITLE_H, chosen);
    word(&to, 5, 2, "Color", 0xFFFFFF);
    for (int k = 0; k < DOWN * ACROSS; k++) {
        const int x = GRID_X + k % ACROSS * CELL_W, y = GRID_Y + k / ACROSS * CELL_H;
        if (g_row == ON_GRID && k == g_cell) draw_box(&to, x, y, CELL_W, CELL_H, chosen);
        draw_box(&to, x + 2, y + 2, CELL_W - 4, CELL_H - 4, dark), draw_box(&to, x + 3, y + 3, CELL_W - 6, CELL_H - 6, basic[k]);
    }
    for (int bar = 0; bar < 3; bar++) {
        const int y = BAR_Y + bar * BAR_STEP, at = BAR_X + part(bar) * (BAR_W - 1) / 255;
        char value[8];
        snprintf(value, sizeof value, "%d", part(bar));
        if (g_row == ON_RED + bar) draw_box(&to, 6, y - 2, WIDTH - 12, BAR_STEP - 2, 0xF4F4F4);
        word(&to, 11, y, &"R\0G\0B"[2 * bar], 0);
        for (int i = 0; i < BAR_W; i++) draw_box(&to, BAR_X + i, y + 2, 1, 8, (g_now_is & ~(0xFFu << (16 - 8 * bar))) | (uint32_t)(i * 255 / (BAR_W - 1)) << (16 - 8 * bar));
        draw_box(&to, at - 2, y - 1, 5, 14, 0xFFFFFF), draw_box(&to, at - 1, y, 3, 12, 0);
        word(&to, BAR_X + BAR_W + 8, y, value, 0);
    }
    word(&to, GRID_X, SHOW_Y, "Now", 0), draw_box(&to, GRID_X + 28, SHOW_Y, 70, 12, g_was);
    word(&to, GRID_X + 112, SHOW_Y, "New", 0), draw_box(&to, GRID_X + 140, SHOW_Y, 70, 12, g_now_is);
    for (int k = 0; k < 2; k++) {
        const int x = GRID_X + k * (BUTTON_W + 8), on = g_row == ON_BUTTONS && g_cancel == k;
        draw_box(&to, x, BUTTON_Y, BUTTON_W, BUTTON_H, on ? chosen : dark), draw_box(&to, x + 1, BUTTON_Y + 1, BUTTON_W - 2, BUTTON_H - 2, on ? 0xF4F4F4 : 0xDCDCDC);
        word(&to, x + (k ? 14 : 24), BUTTON_Y + 2, k ? "Cancel" : "OK", 0);
    }
    for (int y = 0; y < *h; y++) for (int x = 0; x < *w; x++) big[y * *w + x] = plain[y / scale * WIDTH + x / scale];
    return big;
}
