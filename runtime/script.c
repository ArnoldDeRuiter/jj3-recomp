/* Keys, pictures and waits at set times, in the syntax docs/scripts.md describes; addresses here are whole 32-bit ones. */
#include "machine.h"
#include "panel.h"
#include "pad.h"
#include "fixes.h"
#include "walk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { RELEASE, PRESS, SHOT, FILM, POKE, WAIT, END, MOUSE, BUTTON, POINT, PAD, STICK, GO, GUARD, STYLE };
enum { WAIT_LIMIT_US = 60000000 };
typedef struct { uint64_t at; int kind, order, bytes, depth; uint32_t value; uint8_t data[8]; } Event;
static Event *g_events;
static int g_count, g_next, g_shots;
static uint64_t g_shift, g_film_until;
static int g_at, g_at_x, g_at_y;                /* where at= put the pointer */

static const struct { const char *name; int scan; uint8_t vk; } keys[] = {
        { "enter", 0x1C, 0x0D }, { "space", 0x39, 0x20 }, { "esc", 0x01, 0x1B }, { "up", 0xE048, 0x26 }, { "down", 0xE050, 0x28 },
        { "left", 0xE04B, 0x25 }, { "right", 0xE04D, 0x27 }, { "ctrl", 0x1D, 0x11 }, { "alt", 0x38, 0x12 }, { "tab", 0x0F, 0x09 },
        { "shift", 0x2A, 0x10 }, { "y", 0x15, 'Y' }, { "n", 0x31, 'N' }, { "p", 0x19, 'P' }, { "f1", 0x3B, 0x70 }, { "f2", 0x3C, 0x71 },
        { "f3", 0x3D, 0x72 }, { "f6", 0x40, 0x75 }, { "f7", 0x41, 0x76 }, { "f8", 0x42, 0x77 }, { "f10", 0x44, 0x79 }, { "1", 2, '1' }, { "2", 3, '2' }, { "3", 4, '3' }, { "4", 5, '4' },
        { "w", 0x11, 'W' }, { "a", 0x1E, 'A' }, { "s", 0x1F, 'S' }, { "d", 0x20, 'D' } };

static void bad(const char *item) { fprintf(stderr, "script: bad item at %s\n", item); exit(2); }

static Event *add(uint64_t ms, int kind, uint32_t value)
{
    g_events = realloc(g_events, (size_t)(g_count + 1) * sizeof *g_events);
    if (!g_events) exit(1);
    g_events[g_count] = (Event){ .at = ms * 1000u, .kind = kind, .value = value, .order = g_count };
    return &g_events[g_count++];
}

static int by_time(const void *a, const void *b)
{
    const Event *x = a, *y = b;
    return x->at != y->at ? (x->at < y->at ? -1 : 1) : x->order - y->order;
}

static uint32_t key_named(const char *name, size_t n)
{
    for (uint32_t i = 0; i < sizeof keys / sizeof *keys; i++) if (strlen(keys[i].name) == n && !memcmp(keys[i].name, name, n)) return i;
    bad(name);
    return 0;
}

/* "@FILE" reads the script from a file: lines starting with # are skipped. */
static const char *script_text(const char *s)
{
    static char text[1 << 20];
    size_t n = 0;
    if (!s || *s != '@') return s;
    FILE *f = fopen(s + 1, "r");
    if (!f) { perror(s + 1); exit(1); }
    while (n + 1 < sizeof text && fgets(text + n, (int)(sizeof text - n), f))
        if (text[n] != '#') { n += strlen(text + n); while (n && (text[n - 1] == '\n' || text[n - 1] == '\r')) n--; }
    text[n] = 0;
    fclose(f);
    return text;
}

void script_init(void)
{
    const char *s = script_text(g_config.script);
    while (s && *s) {
        char *name;
        const uint64_t ms = strtoull(s, &name, 10);
        if (name == s || *name++ != ':') bad(s);
        const size_t n = strcspn(name, ",*");
        uint64_t hold = 80;
        s = name + n;
        if (*s == '*') { char *end; hold = strtoull(s + 1, &end, 10); s = end; }
        if (*s == ',') s++; else if (*s) bad(s);
        if (n == 4 && !memcmp(name, "shot", 4)) add(ms, SHOT, 0);
        else if (n == 4 && !memcmp(name, "film", 4)) add(ms, FILM, (uint32_t)hold);
        else if (n == 3 && !memcmp(name, "end", 3)) add(ms, END, 0);
        else if (n > 5 && (!memcmp(name, "poke=", 5) || !memcmp(name, "wait=", 5))) {
            char *hex;
            Event *e = add(ms, *name == 'p' ? POKE : WAIT, 0);
            e->value = (uint32_t)strtoul(name + 5, &hex, 16);
            for (unsigned byte; e->bytes < 8 && hex + 2 < name + n && sscanf(hex + 1, "%2x", &byte) == 1; hex += 2) e->data[e->bytes++] = (uint8_t)byte;
            if (!e->bytes || hex + 1 != name + n) bad(name);
        } else if (n > 6 && !memcmp(name, "mouse=", 6)) {          /* mouse=DX/DY: the mouse moved by so many pixels */
            int dx, dy;
            if (sscanf(name + 6, "%d/%d", &dx, &dy) != 2) bad(name);
            add(ms, MOUSE, (uint32_t)(uint16_t)(int16_t)dx | (uint32_t)(uint16_t)(int16_t)dy << 16);
        } else if (n > 5 && (!memcmp(name, "goto=", 5) || !memcmp(name, "leap=", 5) || !memcmp(name, "dash=", 5) || !memcmp(name, "jump=", 5))) {      /* goto=X/Y: walk to this place of the level, dash= dashing, leap= and jump= jump off there from a run or a dash; what follows waits */
            int x, y;
            if (sscanf(name + 5, "%d/%d", &x, &y) != 2) bad(name);
            Event *e = add(ms, GO, (uint32_t)(uint16_t)(int16_t)x | (uint32_t)(uint16_t)(int16_t)y << 16);
            e->bytes = *name == 'l' ? WALK_LEAPING : *name == 'd' ? WALK_DASHING : *name == 'j' ? WALK_JUMPING : WALK;
        } else if (n > 6 && (!memcmp(name, "fight=", 6) || !memcmp(name, "shoot=", 6) || !memcmp(name, "clear=", 6))) {      /* fight=X/Y: shoot the enemy nearest to this place until it is dead, shoot= standing still, clear= everyone close to it, if any; what follows waits */
            int x, y;
            if (sscanf(name + 6, "%d/%d", &x, &y) != 2) bad(name);
            add(ms, GO, (uint32_t)(uint16_t)(int16_t)x | (uint32_t)(uint16_t)(int16_t)y << 16)->bytes = *name == 'f' ? WALK_FIGHTING : *name == 's' ? WALK_SHOOTING : WALK_CLEARING;
        } else if (n > 6 && !memcmp(name, "guard=", 6)) {            /* guard=WITHIN/BACK/SECONDS: from here on he first shoots who comes at him, stepping back when they are nearer than BACK, for so long at most; WITHIN 0: no more */
            int within, back, seconds;
            if (sscanf(name + 6, "%d/%d/%d", &within, &back, &seconds) != 3 || within < 0 || back < 0 || seconds < 0) bad(name);
            add(ms, GUARD, (uint32_t)(uint16_t)within | (uint32_t)(uint16_t)back << 16)->depth = seconds;
        } else if (n > 6 && !memcmp(name, "style=", 6)) {            /* style=CLOSE/QUARTERS: from here on fight= goes this near and runs to one side for so many quarters of a second */
            int close, quarters;
            if (sscanf(name + 6, "%d/%d", &close, &quarters) != 2 || close < 0 || quarters < 1) bad(name);
            add(ms, STYLE, (uint32_t)close)->depth = quarters;
        } else if (n > 5 && !memcmp(name, "swim=", 5)) {             /* swim=X/Y/Z: swim to this place; what follows waits */
            int x, y, z;
            if (sscanf(name + 5, "%d/%d/%d", &x, &y, &z) != 3) bad(name);
            Event *e = add(ms, GO, (uint32_t)(uint16_t)(int16_t)x | (uint32_t)(uint16_t)(int16_t)y << 16);
            e->bytes = WALK_SWIMMING, e->depth = z;
        } else if (n > 3 && !memcmp(name, "at=", 3)) {               /* at=X/Y: the pointer at this pixel of the picture, for the buttons after it */
            int x, y;
            if (sscanf(name + 3, "%d/%d", &x, &y) != 2) bad(name);
            add(ms, POINT, (uint32_t)(uint16_t)(int16_t)x | (uint32_t)(uint16_t)(int16_t)y << 16);
        } else if (n > 4 && !memcmp(name, "pad=", 4)) {              /* pad=NAME: a controller's button, held like a key */
            const int b = pad_named(name + 4, n - 4);
            if (b < 0) bad(name);
            add(ms, PAD, (uint32_t)b << 1 | 1), add(ms + hold, PAD, (uint32_t)b << 1);
        } else if (n > 6 && !memcmp(name, "stick=", 6)) {            /* stick=LX/LY/RX/RY: both sticks, in percent, until the next one */
            int way[4];
            if (sscanf(name + 6, "%d/%d/%d/%d", way, way + 1, way + 2, way + 3) != 4) bad(name);
            pad_script_stick(0, 0);
            for (int k = 0; k < 4; k++) { if (abs(way[k]) > 100) bad(name); add(ms, STICK, (uint32_t)k << 8 | (uint8_t)way[k]); }
        } else if (n == 3 && (!memcmp(name, "lmb", 3) || !memcmp(name, "rmb", 3))) {   /* a mouse button, held like a key */
            const uint32_t down = *name == 'l' ? 0x201u : 0x204u;                       /* WM_LBUTTONDOWN, WM_RBUTTONDOWN */
            add(ms, BUTTON, down), add(ms + hold, BUTTON, down + 1);
        } else { const uint32_t k = key_named(name, n); add(ms, PRESS, k); add(ms + hold, RELEASE, k); }
    }
    if (g_count) qsort(g_events, (size_t)g_count, sizeof *g_events, by_time);
}

/* A scripted mouse starts in the middle of the game's window, as a player's would be. */
static void over_window(void)
{
    int x, y, l, t, r, b;
    hle_input_position(&x, &y);
    if (g_draw_window && hle_window_screen_rect(g_draw_window, &l, &t, &r, &b) && (x < l || x >= r || y < t || y >= b)) hle_input_cursor((l + r) / 2, (t + b) / 2);
}

void script_run(void)
{
    for (; g_next < g_count && g_events[g_next].at + g_shift <= g_now; g_next++) {
        const Event *e = &g_events[g_next];
        if (e->kind <= PRESS && menu_key(keys[e->value].vk, e->kind == PRESS)) continue;
        else if (e->kind <= PRESS) hle_input_key(e->kind == PRESS, keys[e->value].vk, (uint32_t)keys[e->value].scan & 0x7Fu);
        else if (e->kind == SHOT) g_shots++;
        else if (e->kind == FILM) g_film_until = g_now + e->value * 1000ull;
        else if (e->kind == GO) {
            static int walking;
            if (!walking) walk_begin((int16_t)(e->value & 0xFFFFu), (int16_t)(e->value >> 16), e->depth, e->bytes), walking = 1;
            const int there = walk_step();
            if (there != 1) {
                if (!there && g_now - (e->at + g_shift) <= WAIT_LIMIT_US) return;
                walk_end();
                machine_exit(3);
            }
            walking = 0, g_shift = g_now - e->at;
        }
        else if (e->kind == GUARD) walk_guard((int)(e->value & 0xFFFFu), (int)(e->value >> 16), e->depth);
        else if (e->kind == STYLE) walk_style((int)e->value, e->depth);
        else if (e->kind == POKE) memcpy(hle_ptr(e->value), e->data, (size_t)e->bytes);
        else if (e->kind == END) machine_exit(0);
        else if (e->kind == PAD) pad_script((int)(e->value >> 1), e->value & 1);
        else if (e->kind == STICK) pad_script_stick((int)(e->value >> 8), (int8_t)(uint8_t)e->value);
        else if (e->kind == MOUSE) {
            over_window();
            mouse_move((int16_t)(e->value & 0xFFFFu), (int16_t)(e->value >> 16));
        } else if (e->kind == POINT) panel_mouse(0x200u, g_at_x = (int16_t)(e->value & 0xFFFFu), g_at_y = (int16_t)(e->value >> 16)), g_at = 1;
        else if (e->kind == BUTTON && g_at) panel_mouse(e->value, g_at_x, g_at_y);
        else if (e->kind == BUTTON) { int x, y; over_window(); hle_input_position(&x, &y); hle_input_mouse(e->value, x, y); }
        else if (memcmp(hle_ptr(e->value), e->data, (size_t)e->bytes)) {
            if (g_now - (e->at + g_shift) > WAIT_LIMIT_US) { fprintf(stderr, "script: waited a minute for %08X\n", e->value); machine_exit(3); }
            return;
        } else g_shift = g_now - e->at;
    }
}

static uint32_t swap_red_blue(uint32_t c) { return (c & 0xFF00u) | (c >> 16 & 0xFFu) | (c & 0xFFu) << 16; }   /* a 32-bit DIB: blue, green, red */

static void save_picture(const char *path)
{
    const uint8_t *px;
    const uint32_t *palette = NULL;
    int w, h, pitch, bits;
    unsigned seq;
    const int dd = hle_dd_frame(&px, &w, &h, &pitch, &bits, &palette, &seq) && bits == 8 && palette;
    if (!dd && g_config.opengl) { if (!opengl_frame(&px, &w, &h, &pitch)) return; }
    else if (!dd && !(hle_gdi_window_frame(&px, &w, &h, &pitch, &bits, &seq) && bits == 32)) return;
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint32_t c = dd ? palette[px[y * pitch + x]] : swap_red_blue(((const uint32_t *)(px + y * pitch))[x]);
            const uint8_t rgb[3] = { (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16) };      /* as Windows keeps them: red, green, blue, flags */
            fwrite(rgb, 1, 3, f);
        }
    if (fclose(f)) { perror(path); exit(1); }
}

void script_frame(void)
{
    char path[1100];
    if (!g_config.shot_dir || (!g_shots && g_now >= g_film_until)) return;
    if (g_shots) g_shots--;
    snprintf(path, sizeof path, "%s/shot%09llu.ppm", g_config.shot_dir, (unsigned long long)g_now);
    save_picture(path);
}
