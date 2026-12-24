/* The processor, and Windows calls win32hle lacks. The games draw a window frame of their own; full screen nobody sees it. */
#include "machine.h"
#include "fixes.h"
#include "panel.h"
#include "pad.h"
#include <stdio.h>
#include <pthread.h>
#include <string.h>

uint32_t g_keyboard_hook, g_draw_window;

void machine_cpuid(void)
{
    const uint32_t leaf = g_eax;
    g_eax = g_ebx = g_ecx = g_edx = 0;
    if (leaf == 0) g_eax = 1, g_ebx = 0x756E6547u, g_edx = 0x49656E69u, g_ecx = 0x6C65746Eu;       /* GenuineIntel */
    else if (leaf == 1) g_eax = 0x543u, g_edx = 1u | 1u << 4 | 1u << 8 | 1u << 23;                  /* FPU, TSC, CX8, MMX */
}

static void unseen(const char *name, const char *what) { if (g_config.verbose) fprintf(stderr, "windows: %s is not drawn (%s)\n", name, what); }

/* Only window frames and menus use these, which full screen never shows. */
static void w_ExcludeClipRect(void) { unseen("ExcludeClipRect", "window frame"); RET(2, 5); }
static void w_ExtTextOutA(void) { unseen("ExtTextOutA", "window frame"); RET(1, 8); }
static void w_DrawIconEx(void) { unseen("DrawIconEx", "window frame"); RET(1, 9); }
static void w_DrawFrameControl(void) { unseen("DrawFrameControl", "window frame"); RET(1, 4); }
static void w_InsertMenuItemA(void) { unseen("InsertMenuItemA", "menu"); RET(1, 4); }
static void w_GetWindowDC(void) { RET(hle_gdi_window_dc(), 1); }

/* GDI draws a window into one surface: as big as the client area of the window the game draws in, 32 bits. */
static void w_GetDC(void)
{
    static uint8_t *pixels;
    static int width, height;
    const uint32_t window = A32(0);
    if (window) {
        g_draw_window = window;
        static uint32_t rect;
        if (!rect) rect = hle_va(hle_heap_alloc(16, 1));
        const uint32_t args[2] = { window, rect };
        call_with("GetClientRect", 2, args);
        const int w = (int)MEM32(rect + 8), h = (int)MEM32(rect + 12);
        if (w > 0 && h > 0 && (w != width || h != height)) {
            free(pixels);
            pixels = calloc((size_t)w * (size_t)h, 4);
            if (!pixels) hle_fatal("no memory for a %dx%d window", w, h);
            width = w, height = h;
            hle_gdi_window_surface(pixels, w, h, w * 4, 32);
        }
    }
    RET(hle_gdi_window_dc(), 1);
}
static void w_HideCaret(void) { RET(1, 1); }
static void w_IsIconic(void) { RET(0, 1); }
static void w_IsZoomed(void) { RET(0, 1); }
static void w_RegFlushKey(void) { RET(0, 1); }
static void w_SuspendThread(void) { hle_fatal("SuspendThread: the game is stopping after an error; see its log in the save folder"); }

static void font(uint32_t at, int32_t weight)
{
    MEM32(at) = (uint32_t)-11, MEM32(at + 16) = (uint32_t)weight;
    strcpy(hle_ptr(at + 28), "MS Sans Serif");
}
static void w_SystemParametersInfoA(void)    /* (what, parameter, &value, flags) */
{
    const uint32_t out = A32(2);
    switch (A32(0)) {
    case 41: {                               /* SPI_GETNONCLIENTMETRICS, as Windows 98 has them */
        static const uint32_t sizes[] = { 1, 16, 16, 18, 18 };
        memset(hle_ptr(out + 4), 0, 336);
        memcpy(hle_ptr(out + 4), sizes, sizeof sizes);
        MEM32(out + 84) = 12, MEM32(out + 88) = 15, MEM32(out + 152) = 18, MEM32(out + 156) = 18;
        font(out + 24, 700), font(out + 92, 700), font(out + 160, 400), font(out + 220, 400), font(out + 280, 400);
        RET(1, 4);
    }
    case 14: case 79: case 83: case 84: case 16: case 114:   /* screen saver time-outs: never */
        if (out) MEM32(out) = 0;
        RET(1, 4);
    case 15: case 17: case 81: case 82: case 85: case 86: case 97: RET(1, 4);   /* and setting them */
    }
    hle_fatal("SystemParametersInfoA(%u) is not known", A32(0));
}

static void w_SetWindowsHookExA(void)        /* (kind, procedure, module, thread) */
{
    if (A32(0) != 2) hle_fatal("SetWindowsHookExA: kind %d is not known", (int)A32(0));
    g_keyboard_hook = A32(1);
    RET(0x00D00001u, 4);
}
static void w_UnhookWindowsHookEx(void) { g_keyboard_hook = 0; RET(1, 1); }
static void w_CallNextHookEx(void) { RET(0, 4); }

/* DirectSound is absent, here and in the Wine test, so the games mix into waveOut. */
static void w_CoCreateInstance(void)          /* (class, outer, context, interface, &out) */
{
    static recomp_func_t original;
    for (const win32hle_shim *s = win32hle_ole32; !original && s->name; s++) if (!strcmp(s->name, "CoCreateInstance")) original = s->fn;
    if (MEM32(A32(0)) == 0x47D4D946u) { MEM32(A32(4)) = 0; RET(0x80040154u, 5); }          /* CLSID_DirectSound: REGDB_E_CLASSNOTREG */
    original();
}

#define SHIM(name) { #name, w_##name }
const win32hle_shim windows_shims[] = { SHIM(ExcludeClipRect), SHIM(ExtTextOutA), SHIM(DrawIconEx), SHIM(DrawFrameControl), SHIM(InsertMenuItemA),
        SHIM(GetWindowDC), SHIM(GetDC), SHIM(HideCaret), SHIM(IsIconic), SHIM(IsZoomed), SHIM(RegFlushKey), SHIM(SuspendThread), SHIM(SystemParametersInfoA),
        SHIM(SetWindowsHookExA), SHIM(UnhookWindowsHookEx), SHIM(CallNextHookEx), SHIM(CoCreateInstance), { 0, 0 } };

/* A thread of the game's own that waits for messages must not draw: an OpenGL context belongs to the window's thread. */
pthread_t g_window_thread;
static void (*g_gdi_shown)(void);
static void pump(void) { if (pthread_equal(pthread_self(), g_window_thread)) hle_screen_pump(), mouse_pump(), pad_pump(); }
static void gdi_shown(void)
{
    if (!pthread_equal(pthread_self(), g_window_thread) || !g_gdi_shown) return;
    const int frame = !hle_dd_flipping();                /* a game that draws with GDI: each blit to its window is a frame */
    if (frame) clock_flip(), fixes_frame(), panel_frame(), menu_draw();
    g_gdi_shown();
    if (frame) script_frame();
}

static int panel_open(void) { return panel_root() != 0; }

void windows_screen_opened(void)
{
    g_window_thread = pthread_self();
    hle_set_pump_hook(pump);
    mouse_init();
    pad_init();
    hle_screen_cursor_hook = panel_open;
    if (!g_config.no_fixes) menu_init();
    g_gdi_shown = hle_gdi_window_hook, hle_gdi_window_hook = gdi_shown;
}
