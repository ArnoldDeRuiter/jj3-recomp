/* A window of Unreal's own over the game's picture: its pixels, its frame, and the mouse on it. The picture is centred, as the fixes menu is. */
#include "panel.h"
#include <stdlib.h>
#include <string.h>

enum { TITLE_H = 15, EDGE = 1, CLOSE_W = 13, DOUBLE_CLICK_MS = 500, NEAR = 3 };
enum { WM_CLOSE_WINDOW = 0x10, WM_MOVE_MOUSE = 0x200, WM_LEFT_DOWN = 0x201, WM_LEFT_DOUBLE = 0x203, GW_CHILD = 5, GW_NEXT = 2 };
#define WS_CHILD 0x40000000u
#define WS_VISIBLE 0x10000000u
#define FACE 0xC8C8C8u
#define DARK 0x303030u
#define PAPER 0xF4F4F4u
#define CAPTION 0x000080u
#define WHITE 0xFFFFFFu

static uint32_t g_root;
static uint32_t *g_pixels, *g_out;             /* the window's own, and the framed picture at its scale */
static int g_w, g_h, g_dirty, g_out_w, g_out_h, g_scale, g_x, g_y, g_room_w, g_room_h;

uint32_t call1(const char *name, uint32_t a) { return call_with(name, 1, &a); }
uint32_t call2(const char *name, uint32_t a, uint32_t b) { const uint32_t args[2] = { a, b }; return call_with(name, 2, args); }

void client_size(uint32_t window, int *w, int *h)
{
    int l, t, r, b;
    *w = *h = 0;
    if (hle_window_screen_rect(window, &l, &t, &r, &b)) *w = r - l, *h = b - t;
}

static uint32_t root_of(uint32_t window)
{
    while (window && hle_window_style(window) & WS_CHILD) window = hle_window_parent(window);
    return window;
}

/* A visible window with a class of the game's own, once the game has the one it draws in. */
int panel_shows(uint32_t window)
{
    const uint32_t root = root_of(window);
    if (!root || !g_draw_window || root == g_draw_window || !(hle_window_style(root) & WS_VISIBLE)) return 0;
    const char *name = hle_window_class(root);
    if (*name == '#' || strstr(name, "Viewport")) return 0;
    if (!g_root || !hle_is_window(g_root)) g_root = root, g_dirty = 1, g_room_w = 0;
    return root == g_root;
}

uint32_t panel_root(void) { return g_root; }
void panel_changed(void) { g_dirty = 1; }

/* What a window inside the panel draws into: its place in the panel's pixels, cut off at every window around it. */
static void draw_window(uint32_t dc, uint32_t window)
{
    int l, t, r, b, w, h, rl, rt, rr, rb;
    client_size(g_root, &w, &h);
    if (w <= 0 || h <= 0 || !hle_window_screen_rect(window, &l, &t, &r, &b) || !hle_window_screen_rect(g_root, &rl, &rt, &rr, &rb)) return;
    if (w != g_w || h != g_h || !g_pixels) {
        free(g_pixels);
        g_pixels = malloc((size_t)w * (size_t)h * 4);
        if (!g_pixels) hle_fatal("no memory for a %dx%d window", w, h);
        g_w = w, g_h = h;
        for (int i = 0; i < w * h; i++) g_pixels[i] = PAPER;
    }
    int clip[4] = { l, t, r, b };
    for (uint32_t up = window; up != g_root && up;) {
        int ul, ut, ur, ub;
        up = hle_window_parent(up);
        if (!hle_window_screen_rect(up, &ul, &ut, &ur, &ub)) break;
        if (clip[0] < ul) clip[0] = ul;
        if (clip[1] < ut) clip[1] = ut;
        if (clip[2] > ur) clip[2] = ur;
        if (clip[3] > ub) clip[3] = ub;
    }
    clip[0] -= rl, clip[1] -= rt, clip[2] -= rl, clip[3] -= rt;
    gdi_draw_into(dc, g_pixels, w, h, l - rl, t - rt, clip);
    g_dirty = 1;
}

static recomp_func_t original(const char *name, const win32hle_shim *in)
{
    for (const win32hle_shim *s = in; s->name; s++) if (!strcmp(s->name, name)) return s->fn;
    hle_fatal("%s is missing", name);
    return 0;
}

/* Painted empty first, and its children after it, as they lie on top. */
static void p_BeginPaint(void)                 /* (window, PAINTSTRUCT *) */
{
    const uint32_t window = A32(0);
    original("BeginPaint", win32hle_user32)();
    if (!panel_shows(window)) return;
    const uint32_t dc = g_eax;
    Canvas to;
    int x, y;
    draw_window(dc, window);
    if (gdi_canvas(dc, &to, &x, &y)) draw_box(&to, to.left, to.top, to.right - to.left, to.bottom - to.top, PAPER);
    for (uint32_t child = call2("GetWindow", window, GW_CHILD); child; child = call2("GetWindow", child, GW_NEXT)) {
        const uint32_t args[3] = { child, 0, 1 };
        call_with("InvalidateRect", 3, args);
    }
    g_eax = dc;
}

static void p_GetDC(void)
{
    const uint32_t window = A32(0);
    if (!window || !panel_shows(window)) { original("GetDC", windows_shims)(); return; }
    const uint32_t dc = hle_gdi_window_dc();
    draw_window(dc, window);
    RET(dc, 1);
}

/* A panel that is taller than the picture has room for is made to fit, and one that closed gives the keyboard back to the game. */
void panel_frame(void)
{
    if (!g_root) return;
    if (!hle_is_window(g_root) || !(hle_window_style(g_root) & WS_VISIBLE)) {
        g_root = 0;
        call1("SetForegroundWindow", g_draw_window);
        return;
    }
    if (call_with("GetFocus", 0, NULL) == g_root) call1("SetFocus", call2("GetWindow", g_root, GW_CHILD));      /* so the arrows work before the first click */
    int w, h, gw, gh, l, t, r, b;
    client_size(g_draw_window, &gw, &gh);
    if (gw == g_room_w && gh == g_room_h) return;
    g_room_w = gw, g_room_h = gh, g_dirty = 1;
    g_scale = gw / 520 < gh / 360 ? gw / 520 : gh / 360;
    if (g_scale < 1) g_scale = 1;
    if (!hle_window_screen_rect(g_root, &l, &t, &r, &b)) return;
    const int most_w = gw / g_scale - 2 * EDGE, most_h = gh / g_scale - TITLE_H - 2 * EDGE;
    w = r - l > most_w ? most_w : r - l, h = b - t > most_h ? most_h : b - t;
    if (w == r - l && h == b - t) return;
    const uint32_t args[6] = { g_root, (uint32_t)l, (uint32_t)t, (uint32_t)w, (uint32_t)h, 1 };
    call_with("MoveWindow", 6, args);
}

/* The open list of a combo box: below its field, or above where there is no room. */
static int list_place(int *x, int *y, int *w, int *h)
{
    int l, t, r, b, rl, rt, rr, rb;
    const uint32_t combo = control_dropped();
    if (!combo || !hle_window_screen_rect(combo, &l, &t, &r, &b) || !hle_window_screen_rect(g_root, &rl, &rt, &rr, &rb)) return 0;
    *x = l - rl, *w = r - l, *h = control_list_height(), *y = b - rt;
    if (*y + *h > g_h && t - rt >= *h) *y = t - rt - *h;
    return 1;
}

const unsigned *panel_picture(int width, int height, int *w, int *h)
{
    if (!g_root || !g_pixels || !g_scale || !hle_is_window(g_root)) return NULL;
    if (colour_is_open()) return colour_picture(width, height, w, h);
    const int wide = g_w + 2 * EDGE, high = g_h + TITLE_H + 2 * EDGE;
    if (wide * g_scale > width || high * g_scale > height) return NULL;
    *w = wide * g_scale, *h = high * g_scale;
    g_x = (width - *w) / 2, g_y = (height - *h) / 2;
    if (!g_dirty && g_out && g_out_w == *w && g_out_h == *h) return g_out;
    g_dirty = 0;
    if (!g_out || g_out_w != *w || g_out_h != *h) {
        free(g_out);
        g_out = malloc((size_t)*w * (size_t)*h * 4), g_out_w = *w, g_out_h = *h;
        if (!g_out) hle_fatal("no memory for a %dx%d window", *w, *h);
    }
    uint32_t *plain = malloc((size_t)wide * (size_t)high * 4);
    if (!plain) hle_fatal("no memory for a %dx%d window", wide, high);
    const Canvas all = { plain, wide, 0, 0, wide, high };
    static uint32_t title;
    if (!title) title = hle_va(hle_heap_alloc(256, 1));
    const int close = wide - EDGE - CLOSE_W;
    int lx, ly, lw, lh;
    MEM8(title) = 0;
    call_with("DefWindowProcA", 4, (const uint32_t[4]){ g_root, 0x0Du, 256, title });                /* WM_GETTEXT */
    draw_box(&all, 0, 0, wide, high, DARK);
    draw_box(&all, EDGE, EDGE, wide - 2 * EDGE, TITLE_H, CAPTION);
    draw_text(&all, 5, EDGE + 1, hle_ptr(title), (int)strlen(hle_ptr(title)), WHITE);
    draw_box(&all, close, EDGE + 1, CLOSE_W - 1, TITLE_H - 2, FACE);
    for (int i = 0; i < 7; i++) draw_box(&all, close + 2 + i, EDGE + 4 + i, 2, 1, 0), draw_box(&all, close + 8 - i, EDGE + 4 + i, 2, 1, 0);
    for (int y = 0; y < g_h; y++) memcpy(plain + (y + TITLE_H + EDGE) * wide + EDGE, g_pixels + y * g_w, (size_t)g_w * 4);
    if (list_place(&lx, &ly, &lw, &lh)) control_draw_list(&(Canvas){ plain, wide, EDGE, EDGE + TITLE_H, wide - EDGE, high - EDGE }, lx + EDGE, ly + EDGE + TITLE_H, lw);
    for (int y = 0; y < *h; y++) for (int x = 0; x < *w; x++) g_out[y * *w + x] = plain[y / g_scale * wide + x / g_scale];
    free(plain);
    return g_out;
}

/* While a panel is open the mouse works in it alone. */
void panel_mouse(uint32_t message, int x, int y)
{
    static uint32_t pressed_at;
    static int pressed_x, pressed_y;
    int l, t, r, b, gl, gt, lx, ly, lw, lh;
    if (!g_root || !g_scale || !hle_window_screen_rect(g_draw_window, &gl, &gt, &r, &b) || !hle_window_screen_rect(g_root, &l, &t, &r, &b)) {
        hle_input_mouse(message, x, y);
        return;
    }
    if (colour_is_open()) { colour_mouse(message, x - gl, y - gt); return; }
    const int px = x - gl - g_x, py = y - gt - g_y;
    const int cx = (px < 0 ? px - g_scale + 1 : px) / g_scale - EDGE, cy = (py < 0 ? py - g_scale + 1 : py) / g_scale - EDGE - TITLE_H;
    if (list_place(&lx, &ly, &lw, &lh)) {
        if (message == WM_LEFT_DOWN) control_pick(cx >= lx && cx < lx + lw && cy >= ly && cy < ly + lh ? cy - ly : -1), g_dirty = 1;
        return;
    }
    if (control_scrolls(message, l + cx, t + cy)) return;
    if (!call_with("GetCapture", 0, NULL)) {
        if (message == WM_LEFT_DOWN && cy < 0 && cy >= -TITLE_H && cx >= g_w - CLOSE_W && cx < g_w) { hle_post_message(g_root, WM_CLOSE_WINDOW, 0, 0); return; }
        if (cx < 0 || cy < 0 || cx >= g_w || cy >= g_h) return;
    }
    if (message == WM_LEFT_DOWN) {
        const uint32_t now = hle_ticks_ms();
        if (pressed_at && now - pressed_at < DOUBLE_CLICK_MS && abs(cx - pressed_x) <= NEAR && abs(cy - pressed_y) <= NEAR) message = WM_LEFT_DOUBLE, pressed_at = 0;
        else pressed_at = now | 1u, pressed_x = cx, pressed_y = cy;
    }
    hle_input_mouse(message, l + cx, t + cy);
}

const win32hle_shim panel_shims[] = { { "BeginPaint", p_BeginPaint }, { "GetDC", p_GetDC }, { NULL, NULL } };
