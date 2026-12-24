/* The Unicode (W) calls the engine makes, answered by pcrecomp's ANSI (A) twins: strings in are narrowed, strings out widened. */
#include "machine.h"
#include "panel.h"
#include <stdio.h>
#include <string.h>

#define RING (256u * 1024u)
static uint32_t g_ring, g_ring_at;

/* n bytes of guest memory that stay valid for a while: a ring, so nested calls keep theirs. */
static uint32_t scratch(uint32_t n)
{
    if (!g_ring) g_ring = hle_va(hle_alloc(RING));
    n = (n + 7u) & ~7u;
    if (g_ring_at + n > RING) g_ring_at = 0;
    const uint32_t va = g_ring + g_ring_at;
    g_ring_at += n;
    memset(hle_ptr(va), 0, n);
    return va;
}

static uint32_t wide_length(uint32_t w)
{
    uint32_t n = 0;
    while (MEM16(w + 2 * n)) n++;
    return n;
}

/* A narrow copy of n characters (all of them for ~0u); a resource number or atom below 0x10000 stays as it is. */
static uint32_t narrow_n(uint32_t w, uint32_t n)
{
    if (w < 0x10000u) return w;
    if (n == ~0u) n = wide_length(w);
    const uint32_t a = scratch(n + 1);
    for (uint32_t k = 0; k < n; k++) {
        const uint16_t c = MEM16(w + 2 * k);
        MEM8(a + k) = (uint8_t)(c < 0x100 ? c : '?');
    }
    return a;
}
static uint32_t narrow(uint32_t w) { return narrow_n(w, ~0u); }

/* Up to max characters of a narrow string into a wide buffer, terminated; returns the characters copied. */
static uint32_t widen(uint32_t w, uint32_t a, uint32_t max)
{
    uint32_t n = 0;
    while (n + 1 < max && MEM8(a + n)) { MEM16(w + 2 * n) = MEM8(a + n); n++; }
    if (max) MEM16(w + 2 * n) = 0;
    return n;
}

#define ARG(i) MEM32(g_esp + 4 + 4 * (i))

/* Runs pcrecomp's answer to `name` on the arguments as they now are; it takes them off the stack and sets eax. */
static void call(const char *name)
{
    const recomp_func_t f = recomp_lookup_import(hle_resolve(name));
    if (!f) hle_fatal("%s has no answer to forward to", name);
    f();
}

static void call_a(void)
{
    char a[64];
    snprintf(a, sizeof a, "%s", g_cur_import);
    a[strlen(a) - 1] = 'A';
    call(a);
}

/* Calls whose only strings go in: which arguments they are. */
static const struct { const char *name; uint16_t strings; } g_simple[] = {
    { "CopyFileW", 3 }, { "CreateDirectoryW", 1 }, { "CreateFileW", 1 }, { "CreateMutexW", 4 }, { "CreateProcessW", 0x83 },
    { "DeleteFileW", 1 }, { "GetDriveTypeW", 1 }, { "GetFileAttributesW", 1 }, { "MoveFileW", 3 }, { "OutputDebugStringW", 1 },
    { "RemoveDirectoryW", 1 }, { "SetCurrentDirectoryW", 1 }, { "SetEnvironmentVariableW", 3 }, { "SetFileAttributesW", 1 },
    { "GlobalAddAtomW", 1 }, { "RegisterWindowMessageW", 1 }, { "LoadCursorW", 2 }, { "LoadIconW", 2 }, { "LoadMenuW", 2 },
    { "MessageBoxW", 6 }, { "DialogBoxParamW", 2 }, { "CreateDialogParamW", 2 }, { "CreateWindowExW", 6 }, { "ShellExecuteW", 0x1E },
    { "RegOpenKeyExW", 2 }, { "RegCreateKeyExW", 0xA }, { "CreateFontW", 0x2000 },
    { "DispatchMessageW", 0 }, { "GetMessageW", 0 }, { "PeekMessageW", 0 }, { "PostMessageW", 0 }, { "PostThreadMessageW", 0 },
    { "GetWindowLongW", 0 }, { "SetWindowLongW", 0 }, { "DefMDIChildProcW", 0 },
};

static void simple(void)
{
    for (unsigned i = 0; i < sizeof g_simple / sizeof *g_simple; i++) {
        if (strcmp(g_simple[i].name, g_cur_import)) continue;
        for (int k = 0; k < 16; k++)
            if (g_simple[i].strings >> k & 1) ARG(k) = narrow(ARG(k));
        call_a();
        return;
    }
    hle_fatal("%s is in no table", g_cur_import);
}

/* ---- messages that carry text ---- */

#define WM_SETTEXT 0x000C
#define WM_GETTEXT 0x000D

/* Messages to a combo box: with a text, and the one that asks for one. */
static int combo_takes(uint32_t msg) { return msg == 0x143 || msg == 0x14A || msg == 0x14C || msg == 0x14D || msg == 0x158; }
#define CB_GETLBTEXT 0x148
#define EM_REPLACESEL 0xC2

/* (hwnd, msg, wparam, lparam) from argument `first`, on its way to a procedure of Windows': text goes in narrow and comes out wide. */
static void message(int first)
{
    const uint32_t msg = ARG(first + 1), wide = ARG(first + 3), max = msg == CB_GETLBTEXT ? 512 : ARG(first + 2);
    if (msg == WM_SETTEXT || msg == EM_REPLACESEL || combo_takes(msg)) ARG(first + 3) = narrow(wide);
    if (msg == CB_GETLBTEXT) {
        ARG(first + 3) = scratch(max);
        const uint32_t a = ARG(first + 3);
        call_a();
        if (g_eax != 0xFFFFFFFFu) g_eax = widen(wide, a, max);
        return;
    }
    if (msg != WM_GETTEXT) { call_a(); return; }
    ARG(first + 3) = scratch(max + 1);
    const uint32_t a = ARG(first + 3);
    call_a();
    g_eax = widen(wide, a, max);
}
/* The game's own procedures get their text as it was sent. */
static void w_SendMessageW(void)
{
    const char *const name = g_cur_import;
    const int builtin = control_is_builtin(call2("GetWindowLongA", ARG(0), (uint32_t)-4));
    g_cur_import = name;                                  /* the question changed it */
    if (builtin) message(0); else call_a();
}
static void w_DefWindowProcW(void) { message(0); }
static void w_CallWindowProcW(void) { if (control_is_builtin(ARG(0))) message(1); else call_a(); }

/* ---- strings and structures that come back ---- */

static void w_GetCommandLineW(void)
{
    static uint32_t wide;
    if (!wide) {
        call("GetCommandLineA");
        const uint32_t a = g_eax;
        g_esp -= 4;                                       /* GetCommandLineA took its return address; this call keeps its own */
        const uint32_t n = (uint32_t)strlen((const char *)hle_ptr(a));
        wide = hle_va(hle_alloc(2 * n + 2));
        widen(wide, a, n + 1);
    }
    RET(wide, 0);
}

/* (size, buffer) or (buffer, size): the A call writes a narrow copy, which goes into the caller's buffer wide. */
static void buffer_out(int buf, int size)
{
    const uint32_t wide = ARG(buf), max = ARG(size);
    ARG(buf) = scratch(max + 1);
    const uint32_t a = ARG(buf);
    call_a();
    if (g_eax && g_eax < max) widen(wide, a, max);
}
static void w_GetCurrentDirectoryW(void) { buffer_out(1, 0); }
static void w_GetSystemDirectoryW(void) { buffer_out(0, 1); }
static void w_GetWindowsDirectoryW(void) { buffer_out(0, 1); }

/* (buffer, size pointer) */
static void name_out(void)
{
    const uint32_t wide = ARG(0), size = ARG(1), max = MEM32(size);
    ARG(0) = scratch(max + 1);
    const uint32_t a = ARG(0);
    call_a();
    if (g_eax) widen(wide, a, max);
}

static void w_GetFullPathNameW(void)
{
    const uint32_t wide = ARG(2), max = ARG(1), part = ARG(3);
    ARG(0) = narrow(ARG(0));
    ARG(2) = scratch(max + 1);
    const uint32_t a = ARG(2);
    if (part) ARG(3) = scratch(4);
    const uint32_t a_part = ARG(3);
    call_a();
    if (!g_eax || g_eax >= max) return;
    widen(wide, a, max);
    if (part) MEM32(part) = MEM32(a_part) ? wide + 2 * (MEM32(a_part) - a) : 0;
}

static void w_GetVersionExW(void)
{
    const uint32_t wide = ARG(0);
    ARG(0) = scratch(156);
    const uint32_t a = ARG(0);
    MEM32(a) = 148;
    call_a();
    memcpy(hle_ptr(wide + 4), hle_ptr(a + 4), 16);
    widen(wide + 20, a + 20, 128);
}

/* WIN32_FIND_DATA: 44 bytes alike, then the two names. */
static void find_data(uint32_t wide, uint32_t a)
{
    memcpy(hle_ptr(wide), hle_ptr(a), 44);
    widen(wide + 44, a + 44, 260);
    widen(wide + 44 + 520, a + 44 + 260, 14);
}
static void w_FindFirstFileW(void)
{
    const uint32_t wide = ARG(1);
    ARG(0) = narrow(ARG(0));
    ARG(1) = scratch(320);
    const uint32_t a = ARG(1);
    call_a();
    if (g_eax != 0xFFFFFFFFu) find_data(wide, a);
}
static void w_FindNextFileW(void)
{
    const uint32_t wide = ARG(1);
    ARG(1) = scratch(320);
    const uint32_t a = ARG(1);
    call_a();
    if (g_eax) find_data(wide, a);
}

static void w_RegisterClassExW(void)
{
    const uint32_t wide = ARG(0), a = scratch(48);
    memcpy(hle_ptr(a), hle_ptr(wide), 48);
    MEM32(a + 36) = narrow(MEM32(a + 36));                 /* lpszMenuName */
    MEM32(a + 40) = narrow(MEM32(a + 40));                 /* lpszClassName */
    ARG(0) = a;
    call_a();
}

static void w_GetTextExtentPoint32W(void)
{
    ARG(1) = narrow_n(ARG(1), ARG(2));
    call_a();
}

static void w_DrawTextW(void)
{
    const uint32_t n = ARG(2);
    ARG(1) = narrow_n(ARG(1), (int32_t)n < 0 ? ~0u : n);
    call_a();
}

static void w_DrawTextExW(void)
{
    const uint32_t n = ARG(2);
    ARG(1) = narrow_n(ARG(1), (int32_t)n < 0 ? ~0u : n);
    call_a();
}

static void w_AppendMenuW(void)
{
    if (!(ARG(1) & 0x104u)) ARG(3) = narrow(ARG(3));       /* MF_BITMAP, MF_OWNERDRAW: no string */
    call_a();
}

#define REG_SZ 1u
#define REG_EXPAND_SZ 2u

/* (key, name, reserved, type *, data, size *): strings come back wide, and twice the size. */
static void w_RegQueryValueExW(void)
{
    ARG(1) = narrow(ARG(1));
    const uint32_t data = ARG(4), size = ARG(5), max = size ? MEM32(size) : 0;
    if (!ARG(3)) ARG(3) = scratch(4);
    const uint32_t type = ARG(3);
    if (data) ARG(4) = scratch(max + 1);
    const uint32_t a = ARG(4);
    call_a();
    if (g_eax || !size || (MEM32(type) != REG_SZ && MEM32(type) != REG_EXPAND_SZ)) {
        if (!g_eax && data) memcpy(hle_ptr(data), hle_ptr(a), MEM32(size));
        return;
    }
    const uint32_t chars = MEM32(size);                     /* with the terminator */
    if (data && 2 * chars > max) { MEM32(size) = 2 * chars; g_eax = 234; return; }   /* ERROR_MORE_DATA */
    if (data) widen(data, a, chars);
    MEM32(size) = 2 * chars;
}

static void w_RegSetValueExW(void)
{
    ARG(1) = narrow(ARG(1));
    if ((ARG(3) == REG_SZ || ARG(3) == REG_EXPAND_SZ) && ARG(4)) {
        ARG(4) = narrow_n(ARG(4), ARG(5) / 2);
        ARG(5) = (uint32_t)strlen((const char *)hle_ptr(ARG(4))) + 1;
    }
    call_a();
}

#define FORMAT_ALLOCATE 0x100u
#define FORMAT_FROM_STRING 0x400u

static void w_FormatMessageW(void)
{
    const uint32_t flags = ARG(0), buffer = ARG(4), max = ARG(5);
    if (flags & FORMAT_FROM_STRING) ARG(1) = narrow(ARG(1));
    if (flags & FORMAT_ALLOCATE) ARG(4) = scratch(4);
    else ARG(4) = scratch(max + 1);
    const uint32_t a = ARG(4);
    call_a();
    if (!g_eax) return;
    if (flags & FORMAT_ALLOCATE) {
        const uint32_t text = MEM32(a), wide = hle_va(hle_alloc(2 * g_eax + 2));
        widen(wide, text, g_eax + 1);
        MEM32(buffer) = wide;
    } else {
        widen(buffer, a, max);
    }
}

/* ---- calls pcrecomp has no answer for, built on those it has ---- */

/* Another answer with these arguments, on a frame of its own; returns its eax. */
uint32_t call_with(const char *name, int n, const uint32_t *args)
{
    const uint32_t esp = g_esp;
    for (int i = n - 1; i >= 0; i--) PUSH32(g_esp, args[i]);
    PUSH32(g_esp, RECOMP_RETADDR);
    call(name);
    g_esp = esp;
    return g_eax;
}

/* (parent, after, class, title): a top-level window, as FindWindow finds them. */
static void find_window(int wide)
{
    if (ARG(0) || ARG(1)) hle_fatal("%s below a parent or after a child, which is not done", g_cur_import);
    const uint32_t args[2] = { wide ? narrow(ARG(2)) : ARG(2), wide ? narrow(ARG(3)) : ARG(3) };
    RET(call_with("FindWindowA", 2, args), 4);
}
static void k_FindWindowExA(void) { find_window(0); }
static void k_FindWindowExW(void) { find_window(1); }

/* (process, minimum *, maximum *): Windows' defaults for a process that never set them. */
static void k_GetProcessWorkingSetSize(void)
{
    MEM32(ARG(1)) = 204800u;
    MEM32(ARG(2)) = 1413120u;
    RET(1, 3);
}

/* (dc, header, init, bits, info, usage): a DIB section of the same format, with the bits copied in when asked. */
static void k_CreateDIBitmap(void)
{
    const uint32_t header = ARG(1), init = ARG(2), bits = ARG(3), info = ARG(4) ? ARG(4) : ARG(1), out = scratch(4);
    const uint32_t args[6] = { ARG(0), info, ARG(5), out, 0, 0 };
    const uint32_t bitmap = call_with("CreateDIBSection", 6, args);
    if (bitmap && (init & 4u) && bits) {                    /* CBM_INIT */
        const int32_t width = (int32_t)MEM32(header + 4), height = (int32_t)MEM32(header + 8);
        const uint32_t depth = MEM16(header + 14), stride = ((uint32_t)width * depth + 31u) / 32u * 4u;
        memcpy(hle_ptr(MEM32(out)), hle_ptr(bits), stride * (uint32_t)(height < 0 ? -height : height));
    }
    RET(bitmap, 6);
}

/* (instance, class, WNDCLASSEX *): pcrecomp's WNDCLASS, four bytes further on, with the size first. */
static void class_info(int wide)
{
    const uint32_t name = ARG(1), ex = ARG(2), a = scratch(40);
    const uint32_t args[3] = { ARG(0), wide ? narrow(name) : name, a };
    const uint32_t found = call_with("GetClassInfoA", 3, args);
    if (found) {
        MEM32(ex) = 48;
        memcpy(hle_ptr(ex + 4), hle_ptr(a), 36);
        MEM32(ex + 40) = name, MEM32(ex + 44) = 0;
    }
    RET(found, 3);
}
static void k_GetClassInfoExA(void) { class_info(0); }
static void k_GetClassInfoExW(void) { class_info(1); }

/* Window properties: a name (or atom) and a value per window. */
#define PROPS 1024
static struct { uint32_t window, value; char key[64]; } g_props[PROPS];

static void prop_key(uint32_t name, int wide, char *key)
{
    if (name < 0x10000u) { snprintf(key, 64, "#%u", name); return; }
    size_t k = 0;
    for (; k < 63 && (wide ? MEM16(name + 2 * k) : MEM8(name + k)); k++) key[k] = (char)(wide ? MEM16(name + 2 * k) : MEM8(name + k));
    key[k] = 0;
}
static int prop_find(uint32_t window, const char *key)
{
    for (int i = 0; i < PROPS; i++)
        if (g_props[i].window == window && !strcmp(g_props[i].key, key)) return i;
    return -1;
}
static void set_prop(int wide)
{
    char key[64];
    prop_key(ARG(1), wide, key);
    int i = prop_find(ARG(0), key);
    if (i < 0) i = prop_find(0, "");
    if (i < 0) hle_fatal("more than %d window properties", PROPS);
    g_props[i].window = ARG(0), g_props[i].value = ARG(2);
    snprintf(g_props[i].key, sizeof g_props[i].key, "%s", key);
    RET(1, 3);
}
static void get_prop(int wide)
{
    char key[64];
    prop_key(ARG(1), wide, key);
    const int i = prop_find(ARG(0), key);
    RET(i < 0 ? 0 : g_props[i].value, 2);
}
static void remove_prop(int wide)
{
    char key[64];
    prop_key(ARG(1), wide, key);
    const int i = prop_find(ARG(0), key);
    const uint32_t value = i < 0 ? 0 : g_props[i].value;
    if (i >= 0) g_props[i].window = 0, g_props[i].key[0] = 0;
    RET(value, 2);
}
static void k_SetPropA(void) { set_prop(0); }
static void k_SetPropW(void) { set_prop(1); }
static void k_GetPropA(void) { get_prop(0); }
static void k_GetPropW(void) { get_prop(1); }
static void k_RemovePropA(void) { remove_prop(0); }
static void k_RemovePropW(void) { remove_prop(1); }

/* The time of the last message: now, as the game's clock tells it. */
static void k_GetMessageTime(void) { RET(call_with("GetTickCount", 0, NULL), 0); }

/* (bitmap): drawn solid, as pcrecomp draws hatch brushes; said once. */
static void k_CreatePatternBrush(void)
{
    static int said;
    if (!said++) fprintf(stderr, "[note] CreatePatternBrush: its pattern is drawn as plain grey\n");
    const uint32_t grey = 0x808080u;
    RET(call_with("CreateSolidBrush", 1, &grey), 1);
}

/* (action, number, pointer, flags): the mouse's acceleration thresholds and level, which WinDrv reads and sets. */
static void k_SystemParametersInfoW(void)
{
    static uint32_t mouse[3] = { 6, 10, 1 };
    switch (ARG(0)) {
    case 3: memcpy(hle_ptr(ARG(2)), mouse, sizeof mouse); break;                       /* SPI_GETMOUSE */
    case 4: memcpy(mouse, hle_ptr(ARG(2)), sizeof mouse); break;                       /* SPI_SETMOUSE */
    default: hle_fatal("SystemParametersInfoW action %u, which is not done", ARG(0));
    }
    RET(1, 4);
}

/* (window, index[, value]): a class's style (GCL_STYLE), pcrecomp's until the game sets its own. */
#define GCL_STYLE ((uint32_t)-26)
static struct { char name[64]; uint32_t style; } g_styles[64];

static int class_style(uint32_t window, uint32_t *style)
{
    const uint32_t name = scratch(64), wc = scratch(40);
    const uint32_t ask[3] = { window, name, 64 };
    if (!call_with("GetClassNameA", 3, ask)) return -1;
    for (int i = 0; i < 64; i++)
        if (g_styles[i].name[0] && !strcmp(g_styles[i].name, (const char *)hle_ptr(name))) { *style = g_styles[i].style; return i; }
    const uint32_t info[3] = { 0, name, wc };
    *style = call_with("GetClassInfoA", 3, info) ? MEM32(wc) : 0;
    for (int i = 0; i < 64; i++)
        if (!g_styles[i].name[0]) { snprintf(g_styles[i].name, sizeof g_styles[i].name, "%s", (const char *)hle_ptr(name)); g_styles[i].style = *style; return i; }
    hle_fatal("more than 64 window classes");
    return -1;
}
static void k_GetClassLong(void)
{
    uint32_t style = 0;
    if (ARG(1) != GCL_STYLE) hle_fatal("%s index %d, which is not done", g_cur_import, (int32_t)ARG(1));
    class_style(ARG(0), &style);
    RET(style, 2);
}
static void k_SetClassLong(void)
{
    uint32_t style = 0;
    if (ARG(1) != GCL_STYLE) hle_fatal("%s index %d, which is not done", g_cur_import, (int32_t)ARG(1));
    const int i = class_style(ARG(0), &style);
    if (i >= 0) g_styles[i].style = ARG(2);
    RET(style, 3);
}

/* A rectangle of a system colour; RECT r at guest r. */
static void fill(uint32_t dc, uint32_t r, uint32_t colour_index)
{
    const uint32_t brush = call_with("GetSysColorBrush", 1, &colour_index), args[3] = { dc, r, brush };
    call_with("FillRect", 3, args);
}

/* (dc, rect, edge, flags): two rings at most, outer then inner, each a top-left and a bottom-right colour. */
static void k_DrawEdge(void)
{
    const uint32_t dc = ARG(0), rect = ARG(1), edge = ARG(2), flags = ARG(3), r = scratch(16);
    int32_t left = (int32_t)MEM32(rect), top = (int32_t)MEM32(rect + 4), right = (int32_t)MEM32(rect + 8), bottom = (int32_t)MEM32(rect + 12);
    static const uint32_t ring[4][2] = { { 22, 21 }, { 16, 20 }, { 20, 16 }, { 21, 22 } };   /* raised/sunken outer, raised/sunken inner */
    for (int pass = 0; pass < 2; pass++) {
        const uint32_t bits = edge >> (2 * pass) & 3u;
        if (!bits || right - left < 2 || bottom - top < 2) continue;
        const uint32_t *c = ring[2 * pass + (bits & 1u ? 0 : 1)];
        const int32_t side[4][4] = { { left, top, left + 1, bottom }, { left, top, right, top + 1 },
                                     { right - 1, top, right, bottom }, { left, bottom - 1, right, bottom } };
        for (int k = 0; k < 4; k++) {
            if (!(flags >> k & 1u)) continue;
            for (int j = 0; j < 4; j++) MEM32(r + 4 * j) = (uint32_t)side[k][j];
            fill(dc, r, k < 2 ? c[0] : c[1]);
        }
        if (flags & 1u) left++;
        if (flags & 2u) top++;
        if (flags & 4u) right--;
        if (flags & 8u) bottom--;
    }
    if (flags & 0x800u) {                                         /* BF_MIDDLE */
        const int32_t mid[4] = { left, top, right, bottom };
        for (int j = 0; j < 4; j++) MEM32(r + 4 * j) = (uint32_t)mid[j];
        fill(dc, r, 15);
    }
    if (flags & 0x2000u) {                                        /* BF_ADJUST */
        MEM32(rect) = (uint32_t)left, MEM32(rect + 4) = (uint32_t)top, MEM32(rect + 8) = (uint32_t)right, MEM32(rect + 12) = (uint32_t)bottom;
    }
    RET(1, 4);
}

/* A text too long for its buffer fills it and then fails, as on Windows: MSVCRT's _wtoi counts on that for a number with more text behind it. */
static void convert(const char *name)          /* (code page, flags, from, length, to, room, ...) */
{
    const uint32_t from = A32(2), room = A32(5), wide = *name == 'W';
    uint32_t length = A32(3);
    if (from && length == ~0u) length = (wide ? wide_length(from) : (uint32_t)strlen(hle_ptr(from))) + 1;
    const int too_long = from && room && length > room;
    if (too_long) MEM32(g_esp + 16) = room;
    for (const win32hle_shim *t = win32hle_kernel32_crt; t->name; t++) if (!strcmp(t->name, name)) { t->fn(); break; }
    if (too_long) hle_set_last_error(122), g_eax = 0;                 /* ERROR_INSUFFICIENT_BUFFER */
}
static void k_MultiByteToWideChar(void) { convert("MultiByteToWideChar"); }
static void k_WideCharToMultiByte(void) { convert("WideCharToMultiByte"); }

const win32hle_shim unicode_shims[] = {
    { "MultiByteToWideChar", k_MultiByteToWideChar }, { "WideCharToMultiByte", k_WideCharToMultiByte },
    { "DrawEdge", k_DrawEdge },
    { "GetClassLongA", k_GetClassLong }, { "GetClassLongW", k_GetClassLong },
    { "SetClassLongA", k_SetClassLong }, { "SetClassLongW", k_SetClassLong },
    { "SystemParametersInfoW", k_SystemParametersInfoW },
    { "CreatePatternBrush", k_CreatePatternBrush },
    { "GetClassInfoExA", k_GetClassInfoExA }, { "GetClassInfoExW", k_GetClassInfoExW },
    { "SetPropA", k_SetPropA }, { "SetPropW", k_SetPropW }, { "GetPropA", k_GetPropA }, { "GetPropW", k_GetPropW },
    { "RemovePropA", k_RemovePropA }, { "RemovePropW", k_RemovePropW }, { "GetMessageTime", k_GetMessageTime },
    { "CreateDIBitmap", k_CreateDIBitmap },
    { "GetProcessWorkingSetSize", k_GetProcessWorkingSetSize },
    { "FindWindowExA", k_FindWindowExA }, { "FindWindowExW", k_FindWindowExW },
    { "CopyFileW", simple }, { "CreateDirectoryW", simple }, { "CreateFileW", simple }, { "CreateMutexW", simple },
    { "CreateProcessW", simple }, { "DeleteFileW", simple }, { "GetDriveTypeW", simple }, { "GetFileAttributesW", simple },
    { "MoveFileW", simple }, { "OutputDebugStringW", simple }, { "RemoveDirectoryW", simple }, { "SetCurrentDirectoryW", simple },
    { "SetEnvironmentVariableW", simple }, { "SetFileAttributesW", simple }, { "GlobalAddAtomW", simple },
    { "RegisterWindowMessageW", simple }, { "LoadCursorW", simple }, { "LoadIconW", simple }, { "LoadMenuW", simple },
    { "MessageBoxW", simple }, { "DialogBoxParamW", simple }, { "CreateDialogParamW", simple }, { "CreateWindowExW", simple },
    { "ShellExecuteW", simple }, { "RegOpenKeyExW", simple }, { "RegCreateKeyExW", simple }, { "CreateFontW", simple },
    { "DispatchMessageW", simple }, { "GetMessageW", simple }, { "PeekMessageW", simple }, { "PostMessageW", simple },
    { "PostThreadMessageW", simple }, { "GetWindowLongW", simple }, { "SetWindowLongW", simple }, { "DefMDIChildProcW", simple },
    { "SendMessageW", w_SendMessageW }, { "DefWindowProcW", w_DefWindowProcW }, { "CallWindowProcW", w_CallWindowProcW },
    { "GetCommandLineW", w_GetCommandLineW }, { "GetCurrentDirectoryW", w_GetCurrentDirectoryW },
    { "GetSystemDirectoryW", w_GetSystemDirectoryW }, { "GetWindowsDirectoryW", w_GetWindowsDirectoryW },
    { "GetComputerNameW", name_out }, { "GetUserNameW", name_out }, { "GetFullPathNameW", w_GetFullPathNameW },
    { "GetVersionExW", w_GetVersionExW }, { "FindFirstFileW", w_FindFirstFileW }, { "FindNextFileW", w_FindNextFileW },
    { "RegisterClassExW", w_RegisterClassExW }, { "GetTextExtentPoint32W", w_GetTextExtentPoint32W }, { "DrawTextW", w_DrawTextW }, { "DrawTextExW", w_DrawTextExW },
    { "AppendMenuW", w_AppendMenuW }, { "RegQueryValueExW", w_RegQueryValueExW }, { "RegSetValueExW", w_RegSetValueExW },
    { "FormatMessageW", w_FormatMessageW },
    { NULL, NULL }
};
