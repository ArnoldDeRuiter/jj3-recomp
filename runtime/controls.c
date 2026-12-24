/* The controls in a panel: a list box for Unreal, whose items are numbers with a height each, and faces for pcrecomp's other controls, which draw nothing (docs/decisions.md, 18). */
#include "panel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WM_CREATE = 1, WM_SIZE = 5, WM_SETFOCUS = 7, WM_KILLFOCUS = 8, WM_SETTEXT = 0xC, WM_GETTEXT = 0xD, WM_PAINT = 0xF, WM_CLOSE = 0x10, WM_DRAWITEM = 0x2B, WM_MEASUREITEM = 0x2C, WM_NCCREATE = 0x81, WM_NCDESTROY,
       WM_KEYDOWN = 0x100, WM_KEYUP, WM_CHAR = 0x102, WM_COMMAND = 0x111, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202, WM_LBUTTONDBLCLK = 0x203, WM_MOUSEWHEEL = 0x20A };
enum { KEY_ENTER = 0xD, KEY_ESC = 0x1B, KEY_PAGE_UP = 0x21, KEY_PAGE_DOWN, KEY_END, KEY_HOME, KEY_LEFT, KEY_UP, KEY_RIGHT, KEY_DOWN, KEY_DELETE = 0x2E };
enum { GWL_ID = -12, GWL_STYLE = -16, GW_CHILD = 5, GW_NEXT = 2, BAR = 13, FIELD_H = 21, SHOWN = 8 };
#define WS_VSCROLL 0x00200000u
#define NONE 0xFFFFFFFFu
#define WHITE 0xFFFFFFu
#define BLACK 0u
#define FACE 0xC8C8C8u
#define SHADE 0x808080u
#define CHOSEN 0x000080u

static const win32hle_shim *g_theirs;

/* user32.c registers its window procedures through this. */
int user32_register(const win32hle_shim *shims)
{
    g_theirs = shims;
    return win32hle_register(shims);
}

int control_is_builtin(uint32_t proc)
{
    for (const win32hle_shim *s = g_theirs; s && s->name; s++) if (hle_resolve(s->name) == proc) return 1;
    return 0;
}

static void theirs(const char *name)
{
    for (const win32hle_shim *s = g_theirs; s && s->name; s++) if (!strcmp(s->name, name)) { s->fn(); return; }
    hle_fatal("%s is missing", name);
}

static uint32_t other(uint32_t window, uint32_t m, uint32_t w, uint32_t l)
{
    const uint32_t args[4] = { window, m, w, l };
    return call_with("DefWindowProcA", 4, args);
}

/* Esc closes the panel when it comes up again: the game looks at the keys itself and would take it too. Text typed without Enter is dropped, as Unreal does. */
static int leaves(uint32_t m, uint32_t key)
{
    static int pressed;
    if ((m != WM_KEYDOWN && m != WM_KEYUP) || key != KEY_ESC || !panel_root()) return 0;
    if (m == WM_KEYUP && pressed) hle_post_message(panel_root(), WM_CLOSE, 0, 0);
    pressed = m == WM_KEYDOWN;
    return 1;
}

static uint32_t their(const char *proc, uint32_t window, uint32_t m, uint32_t w, uint32_t l)
{
    const uint32_t esp = g_esp, args[4] = { window, m, w, l };
    for (int i = 3; i >= 0; i--) PUSH32(g_esp, args[i]);
    PUSH32(g_esp, RECOMP_RETADDR);
    theirs(proc);
    g_esp = esp;
    return g_eax;
}

static uint32_t window_long(uint32_t window, int index) { return call2("GetWindowLongA", window, (uint32_t)index); }
static void redraw(uint32_t window) { const uint32_t args[3] = { window, 0, 1 }; call_with("InvalidateRect", 3, args); }
static void tell_parent(uint32_t window, uint32_t code) { hle_send(hle_window_parent(window), WM_COMMAND, (window_long(window, GWL_ID) & 0xFFFFu) | code << 16, window); }

/* A paint: the window's dc and where it draws. */
typedef struct { uint32_t mark, ps, dc; Canvas to; int x, y, w, h, draws; } Paint;
static Paint paint_begin(uint32_t window)
{
    Paint p = { .mark = hle_scratch_mark() };
    p.ps = hle_scratch(64);
    p.dc = call2("BeginPaint", window, p.ps);
    client_size(window, &p.w, &p.h);
    p.draws = panel_shows(window) && gdi_canvas(p.dc, &p.to, &p.x, &p.y);
    return p;
}
static void paint_end(uint32_t window, const Paint *p) { call2("EndPaint", window, p->ps), hle_scratch_release(p->mark), panel_changed(); }

static void frame(const Canvas *to, int x, int y, int w, int h, uint32_t light, uint32_t dark)
{
    draw_box(to, x, y, w, 1, light), draw_box(to, x, y, 1, h, light), draw_box(to, x, y + h - 1, w, 1, dark), draw_box(to, x + w - 1, y, 1, h, dark);
}

static void arrow(const Canvas *to, int x, int y, int up)
{
    for (int i = 0; i < 3; i++) draw_box(to, x + i, y + (up ? 2 - i : i), 5 - 2 * i, 1, BLACK);
}

/* ---- the list box ---- */

typedef struct List { struct List *next; uint32_t window; int count, room, top, chosen; struct { uint32_t data; int h; } *items; } List;
static List *g_lists;

static List *list_of(uint32_t window)
{
    for (List *x = g_lists; x; x = x->next) if (x->window == window) return x;
    List *x = calloc(1, sizeof *x);
    if (!x) hle_fatal("no memory for a list");
    x->window = window, x->chosen = -1, x->next = g_lists, g_lists = x;
    if ((window_long(window, GWL_STYLE) & 0x30u) == 0 || window_long(window, GWL_STYLE) & 0x4Au) hle_fatal("a list box of style %08X, which is not done", window_long(window, GWL_STYLE));   /* text, sorted, several chosen */
    return x;
}

static void list_free(uint32_t window)
{
    for (List **at = &g_lists; *at; at = &(*at)->next)
        if ((*at)->window == window) { List *x = *at; *at = x->next; free(x->items), free(x); return; }
}

static int item_y(const List *x, int item)
{
    int y = 0;
    for (int i = x->top; i < item; i++) y += x->items[i].h;
    for (int i = item; i < x->top; i++) y -= x->items[i].h;
    return y;
}

static int item_at(const List *x, int y)       /* count: below the last */
{
    int i = x->top;
    for (; i < x->count && y >= x->items[i].h; i++) y -= x->items[i].h;
    return i;
}

static int last_top(const List *x)             /* the first item when the list is at its end */
{
    int w, h, i = x->count;
    client_size(x->window, &w, &h);
    while (i > 0 && h >= x->items[i - 1].h) h -= x->items[--i].h;
    return i;
}

static int list_has_bar(const List *x) { return x->count && last_top(x) > 0 && window_long(x->window, GWL_STYLE) & WS_VSCROLL; }

/* The fields that Unreal puts on the chosen item move with it. */
static void list_scroll(List *x, int top)
{
    const int most = last_top(x);
    top = top > most ? most : top < 0 ? 0 : top;
    if (top == x->top) return;
    const int up = item_y(x, top);
    x->top = top;
    int l, t, r, b, cl, ct;
    hle_window_screen_rect(x->window, &l, &t, &r, &b);
    for (uint32_t child = call2("GetWindow", x->window, GW_CHILD); child; child = call2("GetWindow", child, GW_NEXT))
        if (hle_window_screen_rect(child, &cl, &ct, &r, &b)) {
            const uint32_t args[7] = { child, 0, (uint32_t)(cl - l), (uint32_t)(ct - t - up), 0, 0, 5 };       /* SWP_NOSIZE, SWP_NOZORDER */
            call_with("SetWindowPos", 7, args);
        }
    redraw(x->window);
}

static void list_show(List *x, int item)
{
    int w, h;
    if (item < 0 || item >= x->count) return;
    if (item < x->top) { list_scroll(x, item); return; }
    client_size(x->window, &w, &h);
    int top = x->top;
    while (top < item && item_y(x, item) - item_y(x, top) + x->items[item].h > h) top++;
    list_scroll(x, top);
}

static uint32_t list_choose(List *x, int item)
{
    x->chosen = item >= 0 && item < x->count ? item : -1;
    list_show(x, x->chosen);
    redraw(x->window);
    return (uint32_t)x->chosen;
}

static uint32_t list_insert(List *x, int at, uint32_t data)
{
    if (at < 0 || at > x->count) at = x->count;
    if (x->count == x->room) {
        x->room = x->room ? 2 * x->room : 64;
        x->items = realloc(x->items, (size_t)x->room * sizeof *x->items);
        if (!x->items) hle_fatal("no memory for a list");
    }
    memmove(x->items + at + 1, x->items + at, (size_t)(x->count - at) * sizeof *x->items);
    x->items[at].data = data, x->items[at].h = TEXT_HEIGHT, x->count++;
    if (x->chosen >= at) x->chosen++;
    int w, h;
    client_size(x->window, &w, &h);
    const uint32_t mark = hle_scratch_mark(), id = window_long(x->window, GWL_ID);
    const uint32_t ask[6] = { 2, id, (uint32_t)at, (uint32_t)w, TEXT_HEIGHT, data }, item = hle_scratch_copy(ask, sizeof ask);   /* MEASUREITEMSTRUCT of an ODT_LISTBOX */
    hle_send(hle_window_parent(x->window), WM_MEASUREITEM, id, item);
    if (MEM32(item + 16)) x->items[at].h = (int)(MEM32(item + 16) & 0xFFu);
    hle_scratch_release(mark);
    redraw(x->window);
    return (uint32_t)at;
}

static uint32_t list_remove(List *x, int at)
{
    if (at < 0 || at >= x->count) return NONE;
    memmove(x->items + at, x->items + at + 1, (size_t)(x->count - at - 1) * sizeof *x->items);
    x->count--;
    if (x->chosen == at) x->chosen = -1; else if (x->chosen > at) x->chosen--;
    const int most = last_top(x);
    if (x->top > most) x->top = most;
    redraw(x->window);
    return (uint32_t)x->count;
}

/* The bar's thumb, below the upper arrow. */
static void thumb(const List *x, int h, int *y, int *size)
{
    const int track = h - 2 * BAR, most = last_top(x);
    *size = track * (x->count - most) / x->count;
    if (*size < 8) *size = 8;
    *y = BAR + (most ? (track - *size) * x->top / most : 0);
}

static void list_paint(uint32_t window)
{
    Paint p = paint_begin(window);
    List *x = list_of(window);
    const uint32_t id = window_long(window, GWL_ID);
    const int bar = list_has_bar(x), wide = p.w - (bar ? BAR : 0);
    if (p.draws) {
        int y = 0;
        for (int i = x->top; i < x->count && y < p.h; y += x->items[i++].h) {
            const uint32_t state = (i == x->chosen ? 1u : 0u) | (i == x->chosen && call_with("GetFocus", 0, NULL) == window ? 0x10u : 0u);     /* ODS_SELECTED, ODS_FOCUS */
            const uint32_t draw[12] = { 2, id, (uint32_t)i, 1, state, window, p.dc, 0, (uint32_t)y, (uint32_t)wide, (uint32_t)(y + x->items[i].h), x->items[i].data };
            hle_send(hle_window_parent(window), WM_DRAWITEM, id, hle_scratch_copy(draw, sizeof draw));
        }
        if (bar) {
            int at, size;
            thumb(x, p.h, &at, &size);
            draw_box(&p.to, p.x + wide, p.y, BAR, p.h, 0xE4E4E4u);
            const int part[3][2] = { { 0, BAR }, { at, size }, { p.h - BAR, BAR } };
            for (int k = 0; k < 3; k++) draw_box(&p.to, p.x + wide, p.y + part[k][0], BAR, part[k][1], FACE), frame(&p.to, p.x + wide, p.y + part[k][0], BAR, part[k][1], WHITE, SHADE);
            arrow(&p.to, p.x + wide + 4, p.y + 5, 1), arrow(&p.to, p.x + wide + 4, p.y + p.h - 8, 0);
        }
    }
    paint_end(window, &p);
}

static void list_drag(List *x, int h, int y)
{
    int at, size;
    thumb(x, h, &at, &size);
    const int track = h - 2 * BAR - size;
    if (track > 0) list_scroll(x, ((y - BAR - size / 2) * last_top(x) + track / 2) / track);
}

static uint32_t list_key(List *x, uint32_t key)
{
    int w, h, to = x->chosen;
    client_size(x->window, &w, &h);
    const int page = h / TEXT_HEIGHT > 2 ? h / TEXT_HEIGHT - 1 : 1;
    switch (key) {
    case KEY_UP: to--; break;
    case KEY_DOWN: to++; break;
    case KEY_PAGE_UP: to -= page; break;
    case KEY_PAGE_DOWN: to += page; break;
    case KEY_HOME: to = 0; break;
    case KEY_END: to = x->count - 1; break;
    default: return 0;
    }
    to = to >= x->count ? x->count - 1 : to < 0 ? 0 : to;
    if (x->count && to != x->chosen) list_choose(x, to), tell_parent(x->window, 1);          /* LBN_SELCHANGE */
    return 0;
}

static uint32_t list_message(uint32_t window, uint32_t m, uint32_t w, uint32_t l)
{
    if (m == WM_NCCREATE || m == WM_NCDESTROY) list_free(window);      /* a new window can have the number of one whose end was not passed on */
    if (leaves(m, w)) return 0;
    if (m != WM_PAINT && (m < 0x180 || m > 0x1AF) && (m < WM_KEYDOWN || m > WM_MOUSEWHEEL) && m != WM_SETFOCUS && m != WM_KILLFOCUS && m != WM_SIZE) return other(window, m, w, l);
    List *x = list_of(window);
    const int item = (int)w, there = item >= 0 && item < x->count, my = (int16_t)(l >> 16);
    int cw, ch;
    client_size(window, &cw, &ch);
    switch (m) {
    case 0x180: return list_insert(x, -1, l);                                          /* LB_ADDSTRING */
    case 0x181: return list_insert(x, item, l);
    case 0x182: return list_remove(x, item);
    case 0x184: x->count = x->top = 0, x->chosen = -1; redraw(window); return 0;        /* LB_RESETCONTENT */
    case 0x186: return list_choose(x, item);                                           /* LB_SETCURSEL */
    case 0x187: return there ? item == x->chosen : NONE;
    case 0x188: return (uint32_t)x->chosen;
    case 0x189: if (!there) return NONE; MEM32(l) = x->items[item].data; return 4;     /* LB_GETTEXT */
    case 0x18A: return there ? 4 : NONE;
    case 0x18B: return (uint32_t)x->count;
    case 0x18E: return (uint32_t)x->top;
    case 0x18F: case 0x1A2:                                                            /* LB_FINDSTRING(EXACT): the item that holds this number */
        for (int k = 1; k <= x->count; k++) { const int i = (item + k) % x->count; if (x->items[i].data == l) return (uint32_t)i; }
        return NONE;
    case 0x197: list_scroll(x, item); return 0;
    case 0x198:                                                                        /* LB_GETITEMRECT */
        if (!there) return NONE;
        MEM32(l) = 0, MEM32(l + 4) = (uint32_t)item_y(x, item), MEM32(l + 8) = (uint32_t)(cw - (list_has_bar(x) ? BAR : 0)), MEM32(l + 12) = (uint32_t)(item_y(x, item) + x->items[item].h);
        return 0;
    case 0x199: return there ? x->items[item].data : NONE;
    case 0x19A: if (there) x->items[item].data = l; return there ? 0 : NONE;
    case 0x19E: list_show(x, item); return 0;                                          /* LB_SETCARETINDEX */
    case 0x19F: return (uint32_t)(x->chosen < 0 ? 0 : x->chosen);
    case 0x1A0: if (there) x->items[item].h = (int)(l & 0xFFu), redraw(window); return there ? 0 : NONE;
    case 0x1A1: return there ? (uint32_t)x->items[item].h : NONE;
    case 0x1A9: { const int i = item_at(x, my); return i < x->count ? (uint32_t)i : (uint32_t)(x->count ? x->count - 1 : 0) | 0x10000u; }      /* LB_ITEMFROMPOINT */
    case WM_PAINT: list_paint(window); return 0;
    case WM_SETFOCUS: case WM_KILLFOCUS: redraw(window); return 0;
    case WM_SIZE: if (x->top > last_top(x)) list_scroll(x, x->top); redraw(window); return 0;
    case WM_KEYDOWN: return list_key(x, w);
    case WM_MOUSEWHEEL: list_scroll(x, x->top - (int16_t)(w >> 16) / 40); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        const int i = item_at(x, my);
        call1("SetFocus", window);
        if (i >= x->count) return 0;
        if (i != x->chosen) list_choose(x, i);
        tell_parent(window, 1);                                                                   /* also when it was chosen already: Unreal marks it before the click arrives */
        if (m == WM_LBUTTONDBLCLK && hle_is_window(window)) tell_parent(window, 2);              /* LBN_DBLCLK */
        return 0;
    }
    }
    if (m >= 0x180 && m <= 0x1AF) hle_fatal("list box message %04X, which is not done", m);
    return other(window, m, w, l);
}

/* The scroll bar is outside the window to Unreal, which would take a click on it for one on the item beside it. */
int control_scrolls(uint32_t message, int x, int y)
{
    static uint32_t dragged;
    int cx, cy, w, h, l, t, r, b;
    if (dragged && (message == WM_LBUTTONUP || !hle_is_window(dragged))) { dragged = 0; return 1; }
    if (dragged) {
        if (hle_window_screen_rect(dragged, &l, &t, &r, &b)) list_drag(list_of(dragged), b - t, y - t);
        return 1;
    }
    const uint32_t window = hle_window_at(x, y, &cx, &cy);
    List *list = g_lists;
    while (list && list->window != window) list = list->next;
    client_size(window, &w, &h);
    if (!list || !list_has_bar(list) || cx < w - BAR) return 0;
    if (message != WM_LBUTTONDOWN && message != WM_LBUTTONDBLCLK) return 1;
    if (cy < BAR) list_scroll(list, list->top - 1);
    else if (cy >= h - BAR) list_scroll(list, list->top + 1);
    else dragged = window, list_drag(list, h, cy);
    return 1;
}

static void c_ListBox(void) { const uint32_t r = list_message(A32(0), A32(1), A32(2), A32(3)); RET(r, 4); }

/* ---- the text field ---- */

static int text_of(uint32_t window, char *s, int most)
{
    const uint32_t mark = hle_scratch_mark(), at = hle_scratch((uint32_t)most);
    other(window, WM_GETTEXT, (uint32_t)most, at);
    snprintf(s, (size_t)most, "%s", (const char *)hle_ptr(at));
    hle_scratch_release(mark);
    return (int)strlen(s);
}

/* The first character shown: enough to keep the end of the selection in sight. */
static int field_start(const char *s, int end, int w)
{
    int from = 0;
    while (from < end && text_width(s + from, end - from) > w - 5) from++;
    return from;
}

static void c_Edit(void)
{
    const uint32_t window = A32(0), m = A32(1), key = A32(2), l = A32(3);
    char s[512];
    static uint32_t changed;                   /* the field with text typed into it since the game set one */
    if (leaves(m, key)) RET(0, 4);
    if (m == 0xB8) RET(changed == window, 4);                                          /* EM_GETMODIFY */
    if (m == 0xB9) { changed = key ? window : changed == window ? 0 : changed; RET(0, 4); }
    if (m == WM_CHAR && key < 32 && key != 8) RET(0, 4);                               /* Enter is no text, but pcrecomp's field would drop the selection for it */
    if (m == WM_SETTEXT && changed == window) changed = 0;
    if ((m == WM_CHAR && (key == 8 || key >= 32)) || (m == WM_KEYDOWN && key == KEY_DELETE)) changed = window;
    if (m != WM_PAINT && m != WM_LBUTTONDOWN && m != WM_LBUTTONDBLCLK && !(m == WM_KEYDOWN && key == KEY_DELETE) && m != WM_MOUSEWHEEL && m != 0xB1) { theirs("hle.Edit"); return; }
    const uint32_t selection = their("hle.Edit", window, 0xB0, 0, 0);                  /* EM_GETSEL */
    const int from = (int)(selection & 0xFFFFu), to = (int)(selection >> 16), n = text_of(window, s, sizeof s);
    int w, h;
    client_size(window, &w, &h);
    const int start = field_start(s, to, w);
    if (m == WM_MOUSEWHEEL) hle_send(hle_window_parent(window), m, key, l);
    else if (m == 0xB1) their("hle.Edit", window, m, key, l), redraw(window);            /* EM_SETSEL */
    else if (m == WM_KEYDOWN) {
        if (from < to) their("hle.Edit", window, WM_CHAR, 8, 0);                          /* a selection goes whole */
        else their("hle.Edit", window, m, key, l);
    } else if (m == WM_LBUTTONDBLCLK) their("hle.Edit", window, 0xB1, 0, NONE), redraw(window);
    else if (m == WM_LBUTTONDOWN) {
        int at = start;
        while (at < n && 2 + text_width(s + start, at - start) + text_width(s + at, 1) / 2 < (int16_t)(l & 0xFFFFu)) at++;
        call1("SetFocus", window);
        their("hle.Edit", window, 0xB1, (uint32_t)at, (uint32_t)at), redraw(window);
    } else {
        const Paint p = paint_begin(window);
        if (p.draws) {
            const int y = p.y + (p.h - TEXT_HEIGHT) / 2, x = p.x + 2, focus = call_with("GetFocus", 0, NULL) == window;
            const int a = from > start ? from : start;
            draw_box(&p.to, p.x, p.y, p.w, p.h, WHITE);
            draw_text(&p.to, x, y, s + start, n - start, BLACK);
            if (focus && to > a) {
                const int at = x + text_width(s + start, a - start);
                draw_box(&p.to, at, y, text_width(s + a, to - a), TEXT_HEIGHT, CHOSEN), draw_text(&p.to, at, y, s + a, to - a, WHITE);
            }
            if (focus) draw_box(&p.to, x + text_width(s + start, to - start) - 1, y + 1, 1, TEXT_HEIGHT - 2, BLACK);
        }
        paint_end(window, &p);
    }
    RET(0, 4);
}

/* ---- the button ---- */

static uint32_t g_clicked;
uint32_t control_clicked(void) { return g_clicked; }
void control_click(uint32_t button) { hle_post_message(hle_window_parent(button), WM_COMMAND, window_long(button, GWL_ID) & 0xFFFFu, button); }

static void c_Button(void)
{
    const uint32_t window = A32(0), m = A32(1), style = window_long(window, GWL_STYLE) & 0xFu;
    if (leaves(m, A32(2))) RET(0, 4);
    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK || m == WM_KEYDOWN) g_clicked = window;
    if (m == WM_LBUTTONDBLCLK) { their("hle.Button", window, WM_LBUTTONDOWN, A32(2), A32(3)); RET(0, 4); }
    if (m != WM_PAINT) { theirs("hle.Button"); return; }
    const Paint p = paint_begin(window);
    const uint32_t state = their("hle.Button", window, 0xF2, 0, 0);                    /* BM_GETSTATE */
    const int down = (state & 4u) != 0;
    if (p.draws && style == 0xB) {                                                     /* BS_OWNERDRAW */
        const uint32_t id = window_long(window, GWL_ID), draw[12] = { 4, id, 0, 1, (down ? 1u : 0u) | (state & 8u ? 0x10u : 0u), window, p.dc, 0, 0, (uint32_t)p.w, (uint32_t)p.h, 0 };
        hle_send(hle_window_parent(window), WM_DRAWITEM, id, hle_scratch_copy(draw, sizeof draw));
    } else if (p.draws) {
        char s[128];
        const int n = text_of(window, s, sizeof s), check = style == 2 || style == 3;
        draw_box(&p.to, p.x, p.y, p.w, p.h, FACE);
        if (check) {
            draw_box(&p.to, p.x + 1, p.y + p.h / 2 - 4, 9, 9, WHITE), frame(&p.to, p.x + 1, p.y + p.h / 2 - 4, 9, 9, SHADE, SHADE);
            if (state & 3u) draw_box(&p.to, p.x + 3, p.y + p.h / 2 - 2, 5, 5, BLACK);
        } else frame(&p.to, p.x, p.y, p.w, p.h, down ? SHADE : WHITE, down ? WHITE : SHADE);
        draw_text(&p.to, p.x + down + (check ? 14 : (p.w - text_width(s, n)) / 2), p.y + down + (p.h - TEXT_HEIGHT) / 2, s, n, BLACK);
    }
    paint_end(window, &p);
    RET(0, 4);
}

/* ---- the combo box: a field, and a list the panel lays on top ---- */

static uint32_t g_dropped;
static int g_list_top;

static uint32_t combo(uint32_t window, uint32_t m, uint32_t w, uint32_t l) { return their("hle.ComboBox", window, m, w, l); }
static int combo_count(void) { return (int)combo(g_dropped, 0x146, 0, 0); }

uint32_t control_dropped(void)
{
    if (g_dropped && (!hle_is_window(g_dropped) || !combo(g_dropped, 0x157, 0, 0))) g_dropped = 0;       /* CB_GETDROPPEDSTATE */
    return g_dropped;
}

int control_list_height(void)
{
    const int n = combo_count();
    return (n > SHOWN ? SHOWN : n ? n : 1) * TEXT_HEIGHT + 2;
}

static int combo_text(uint32_t window, uint32_t item, char *s, int most)
{
    const uint32_t mark = hle_scratch_mark(), at = hle_scratch(512);
    const uint32_t n = combo(window, 0x148, item, at);                                 /* CB_GETLBTEXT */
    snprintf(s, (size_t)most, "%s", n == NONE ? "" : (const char *)hle_ptr(at));
    hle_scratch_release(mark);
    return (int)strlen(s);
}

void control_draw_list(const Canvas *to, int x, int y, int w)
{
    const int h = control_list_height(), n = combo_count(), chosen = (int)combo(g_dropped, 0x147, 0, 0);
    draw_box(to, x, y, w, h, WHITE), frame(to, x, y, w, h, BLACK, BLACK);
    for (int k = 0; k < SHOWN && g_list_top + k < n; k++) {
        char s[256];
        const int len = combo_text(g_dropped, (uint32_t)(g_list_top + k), s, sizeof s), on = g_list_top + k == chosen;
        if (on) draw_box(to, x + 1, y + 1 + k * TEXT_HEIGHT, w - 2, TEXT_HEIGHT, CHOSEN);
        const Canvas inside = { to->pixels, to->stride, to->left, to->top, to->right < x + w - 1 ? to->right : x + w - 1, to->bottom };
        draw_text(&inside, x + 3, y + 1 + k * TEXT_HEIGHT, s, len, on ? WHITE : BLACK);
    }
}

static void combo_close(uint32_t window, int took)
{
    tell_parent(window, took ? 9 : 10);                                                       /* CBN_SELENDOK, CBN_SELENDCANCEL */
    if (hle_is_window(window)) combo(window, 0x14F, 0, 0);
    if (took && hle_is_window(window)) tell_parent(window, 1);                                 /* CBN_SELCHANGE */
    if (hle_is_window(window)) redraw(window);
    g_dropped = 0;
    panel_changed();
}

void control_pick(int y)
{
    const uint32_t window = g_dropped;
    const int row = g_list_top + (y - 1) / TEXT_HEIGHT;
    const int took = y >= 1 && row < combo_count();
    if (took) combo(window, 0x14E, (uint32_t)row, 0);                                   /* CB_SETCURSEL */
    combo_close(window, took);
}

static void list_keep(uint32_t window)
{
    const int chosen = (int)combo(window, 0x147, 0, 0);
    if (chosen < g_list_top) g_list_top = chosen < 0 ? 0 : chosen;
    if (chosen >= g_list_top + SHOWN) g_list_top = chosen - SHOWN + 1;
    panel_changed();
}

static void c_ComboBox(void)
{
    const uint32_t window = A32(0), m = A32(1), w = A32(2), l = A32(3);
    const int open = control_dropped() == window;
    int cw, ch;
    switch (m) {
    case WM_SIZE:                              /* the height asked for is the open list's: the field's own is that of its text */
        client_size(window, &cw, &ch);
        if (ch > FIELD_H) {
            const uint32_t args[7] = { window, 0, 0, 0, (uint32_t)cw, FIELD_H, 6 };       /* SWP_NOMOVE, SWP_NOZORDER */
            call_with("SetWindowPos", 7, args);
        }
        RET(0, 4);
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        g_list_top = 0;
        combo(window, WM_LBUTTONDOWN, w, l);
        if (hle_is_window(window) && combo(window, 0x157, 0, 0)) g_dropped = window, list_keep(window);
        RET(0, 4);
    case WM_KEYUP: if (leaves(m, w)) RET(0, 4); break;
    case WM_MOUSEWHEEL: if (!open) hle_send(hle_window_parent(window), m, w, l); RET(0, 4);
    case WM_KEYDOWN:
        if (open && (w == KEY_ENTER || w == KEY_ESC)) { combo_close(window, w == KEY_ENTER); RET(0, 4); }
        if (leaves(m, w)) RET(0, 4);
        combo(window, m, w, l);
        if (open && hle_is_window(window)) list_keep(window);
        RET(0, 4);
    case WM_SETFOCUS: case WM_KILLFOCUS:
        if (open && m == WM_KILLFOCUS) combo_close(window, 0);
        redraw(window);
        RET(0, 4);
    case WM_PAINT: {
        const Paint p = paint_begin(window);
        if (p.draws) {
            char s[256];
            const int chosen = (int)combo(window, 0x147, 0, 0), n = chosen < 0 ? 0 : combo_text(window, (uint32_t)chosen, s, sizeof s);
            draw_box(&p.to, p.x, p.y, p.w, p.h, WHITE);
            draw_text(&p.to, p.x + 2, p.y + (p.h - TEXT_HEIGHT) / 2, s, n, BLACK);
            const int seen = p.x + p.w - p.to.left, wide = seen < 2 * BAR ? seen : BAR, x = p.x + p.w - wide;       /* Unreal shows little more than the button */
            draw_box(&p.to, x, p.y, wide, p.h, FACE), frame(&p.to, x, p.y, wide, p.h, WHITE, SHADE);
            arrow(&p.to, x + (wide - 5) / 2, p.y + p.h / 2 - 1, 0);
        }
        paint_end(window, &p);
        RET(0, 4);
    }
    }
    theirs("hle.ComboBox");
}

const win32hle_shim control_shims[] = { { "hle.ListBox", c_ListBox }, { "hle.Edit", c_Edit }, { "hle.Button", c_Button }, { "hle.ComboBox", c_ComboBox }, { NULL, NULL } };
