/* The fixes menu (F10): drawn into the game's own picture, so it looks and works the same with both renderers and on every target. */
#include "machine.h"
#include "fixes.h"
#include "panel.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

enum { COLUMNS = 44, CELL_W = 6, CELL_H = 11, MARGIN = 8, MOST = 6 };
enum { VK_BACK_KEY = 0x08, VK_ENTER = 0x0D, VK_ESC = 0x1B, VK_SPACEBAR = 0x20, VK_LEFT_KEY = 0x25, VK_UP_KEY, VK_RIGHT_KEY, VK_DOWN_KEY, VK_F10_KEY = 0x79 };
#define PANEL 0x101C48u
#define EDGE 0x3C8CFFu
#define CHOSEN 0x20408Cu
#define TITLE 0xFFC020u
#define TEXT 0xE8ECFFu
#define FAINT 0x98A4D0u
#define ON 0x60F070u
#define OFF 0xFF7060u

static int g_open, g_row;
static uint8_t g_took[256];                    /* keys whose press the menu took: it takes their release too */

static uint32_t g_panel[(COLUMNS * CELL_W + 2 * MARGIN) * 8 * ((9 + MOST) * CELL_H + 2 * MARGIN) * 8];
static int g_w, g_h, g_scale;

static void box(int x, int y, int w, int h, uint32_t colour)
{
    for (int j = y * g_scale; j < (y + h) * g_scale; j++) for (int i = x * g_scale; i < (x + w) * g_scale; i++) g_panel[j * g_w + i] = colour;
}

static void text(int column, int y, const char *s, uint32_t colour)
{
    for (int x = MARGIN + column * CELL_W; *s && column < COLUMNS; s++, column++, x += CELL_W) {
        const uint8_t *row = letter(*s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s);
        for (int j = 0; j < LETTER_ROWS; j++) for (int i = 0; i < 5; i++) if (row[j] >> (4 - i) & 1) box(x + i, y + 2 + j, 1, 1, colour);
    }
}

const unsigned *menu_picture(int width, int height, int *w, int *h)
{
    if (!g_open) return panel_picture(width, height, w, h);
    const int wide = COLUMNS * CELL_W + 2 * MARGIN, high = (fixes_count + 7) * CELL_H + 2 * MARGIN;
    g_scale = height / 240 < width / 320 ? height / 240 : width / 320;
    g_scale = g_scale < 1 ? 1 : g_scale > 8 ? 8 : g_scale;
    if (wide > width || high > height) return NULL;
    g_w = wide * g_scale, g_h = high * g_scale;
    box(0, 0, wide, high, EDGE), box(1, 1, wide - 2, high - 2, PANEL);
    int y = MARGIN;
    text(0, y, "Fixes to the original game", TITLE), y += 2 * CELL_H;
    for (int k = 0; k < fixes_count; k++, y += CELL_H) {
        const int on = fix_is_on(k);
        if (k == g_row) box(MARGIN / 2, y, wide - MARGIN, CELL_H, CHOSEN);
        text(1, y, fixes[k].label, TEXT), text(26, y, on ? "on" : "off", on ? ON : OFF);
        if (fixes[k].restart) text(31, y, "next start", FAINT);
    }
    y += CELL_H;
    text(1, y, fixes[g_row].help[0], TEXT), text(1, y + CELL_H, fixes[g_row].help[1], TEXT), y += 3 * CELL_H;
    text(1, y, "Up, down: choose  Enter: switch  F10: close", FAINT);
    *w = g_w, *h = g_h;
    return g_panel;
}

int menu_is_open(void) { return g_open; }

void menu_draw(void)
{
    const uint8_t *pixels;
    int w, h, pitch, bits, mw, mh;
    unsigned seq;
    if (!hle_gdi_window_frame(&pixels, &w, &h, &pitch, &bits, &seq) || bits != 32) return;
    const uint32_t *menu = menu_picture(w, h, &mw, &mh);
    if (!menu) return;
    uint8_t *to = (uint8_t *)(uintptr_t)pixels + (h - mh) / 2 * pitch + (w - mw) / 2 * 4;      /* the runtime's own memory: w_GetDC gave it */
    for (int y = 0; y < mh; y++) memcpy(to + y * pitch, menu + y * mw, (size_t)mw * 4);
}

int menu_key(unsigned vk, int down)
{
    vk &= 0xFF;
    if (colour_key(vk, down)) return 1;
    if (g_config.no_fixes) return 0;
    if (!down) { const int took = g_took[vk]; g_took[vk] = 0; return took; }
    if (!g_open && vk != VK_F10_KEY) return 0;
    const int again = g_took[vk];              /* held down: only moving repeats */
    g_took[vk] = 1;
    if (vk == VK_UP_KEY) g_row = (g_row + fixes_count - 1) % fixes_count;
    else if (vk == VK_DOWN_KEY) g_row = (g_row + 1) % fixes_count;
    else if (again) return 1;
    else if (vk == VK_F10_KEY) g_open = !g_open;
    else if (vk == VK_ESC || vk == VK_BACK_KEY) g_open = 0;
    else if (vk == VK_ENTER || vk == VK_SPACEBAR || vk == VK_LEFT_KEY || vk == VK_RIGHT_KEY) fix_switch(g_row);
    return 1;
}

/* The window's keys come as SDL's: those the menu knows, as Windows' codes; any other is only kept from the game while it is open. */
static int window_key(int scancode, int down)
{
#ifdef TARGET_WEBOS
    static const struct { int scancode; uint8_t vk, scan; } remote[] = { { 482, VK_ESC, 0x01 }, { 486, VK_F10_KEY, 0x44 } };       /* Back, and red for the fixes menu */
    for (size_t k = 0; k < sizeof remote / sizeof *remote; k++) {
        if (remote[k].scancode != scancode) continue;
        if (!menu_key(remote[k].vk, down)) hle_input_key(down, remote[k].vk, remote[k].scan);
        return 1;
    }
#endif
    static const struct { int scancode; unsigned vk; } keys[] = { { SDL_SCANCODE_F10, VK_F10_KEY }, { SDL_SCANCODE_ESCAPE, VK_ESC }, { SDL_SCANCODE_UP, VK_UP_KEY },
            { SDL_SCANCODE_DOWN, VK_DOWN_KEY }, { SDL_SCANCODE_LEFT, VK_LEFT_KEY }, { SDL_SCANCODE_RIGHT, VK_RIGHT_KEY }, { SDL_SCANCODE_RETURN, VK_ENTER },
            { SDL_SCANCODE_KP_ENTER, VK_ENTER }, { SDL_SCANCODE_SPACE, VK_SPACEBAR }, { SDL_SCANCODE_BACKSPACE, VK_BACK_KEY }, { SDL_SCANCODE_PAGEUP, 0x21 }, { SDL_SCANCODE_PAGEDOWN, 0x22 } };
    static uint8_t took[SDL_NUM_SCANCODES];
    for (size_t k = 0; k < sizeof keys / sizeof *keys; k++) {
        if (keys[k].scancode != scancode) continue;
        if (scancode == SDL_SCANCODE_RETURN && SDL_GetModState() & KMOD_ALT) return 0;      /* full screen */
        return menu_key(keys[k].vk, down);
    }
    if (scancode == SDL_SCANCODE_F11 || scancode == SDL_SCANCODE_F12 || scancode < 0 || scancode >= SDL_NUM_SCANCODES) return 0;    /* the window's own */
    if (!down) { const int was = took[scancode]; took[scancode] = 0; return was; }
    return took[scancode] = (uint8_t)(g_open || colour_is_open());
}

void menu_init(void)
{
    hle_screen_key_hook = window_key;
    if (g_config.window && !g_config.no_fixes) fprintf(stderr, "[fix] F10 opens the menu of fixes\n");
}
