/* Mouse look: the game takes the mouse, reads each move from its window's centre and puts the cursor back there. */
#include "machine.h"
#include "host.h"
#include "pad.h"
#include <SDL.h>
#include <string.h>

#ifdef TARGET_WEBOS
/* The TV's SDL is 2.0.14: these two are newer, and it has no mouse to hold. */
void SDL_SetWindowMouseGrab(SDL_Window *window, SDL_bool grabbed) { (void)window, (void)grabbed; }
int SDL_SetWindowMouseRect(SDL_Window *window, const SDL_Rect *rect) { (void)window, (void)rect; return 0; }
#endif

enum { BUTTONS = 32, RECENTRE_MS = 100 };
static int g_taken, g_relative;                 /* the game clips the cursor to its window; SDL gives movement alone */
static int g_dx, g_dy, g_buttons;               /* what SDL reported since the last look, for the game's thread */
static uint32_t g_button[BUTTONS];
static uint32_t g_moved_at;                     /* a move the game has not answered with SetCursorPos yet */

int mouse_taken(void) { return g_taken; }

static recomp_func_t original(const char *name)
{
    for (const win32hle_shim *s = win32hle_user32; s->name; s++) if (!strcmp(s->name, name)) return s->fn;
    hle_fatal("%s is missing", name);
    return 0;
}

/* Windows gives the window it activates the keyboard focus, and the game takes the mouse only with the focus. */
static void focus_with(uint32_t window)
{
    const uint32_t focus = call_with("GetFocus", 0, NULL), args[2] = { window, focus };
    if (window && focus != window && (!focus || !call_with("IsChild", 2, args))) call_with("SetFocus", 1, args);
}
static void m_SetActiveWindow(void) { focus_with(A32(0)); original("SetActiveWindow")(); }
static void m_SetForegroundWindow(void) { focus_with(A32(0)); original("SetForegroundWindow")(); }

static void m_ClipCursor(void)               /* (rectangle, or 0: free again) */
{
    g_taken = A32(0) != 0, g_moved_at = 0;
    RET(1, 1);
}

static void m_SetCursorPos(void)
{
    g_moved_at = 0;
    if (!g_relative) { original("SetCursorPos")(); return; }
    hle_input_cursor((int)A32(0), (int)A32(1));     /* no pointer to move: moving it would come back as movement */
    RET(1, 2);
}

/* Not kept inside the screen: the game reads how far from the centre, on a window that may be bigger than the screen it asked about. */
void mouse_move(int dx, int dy)
{
    int x, y;
    if (!g_taken) { hle_input_motion(dx, dy); return; }
    hle_input_position(&x, &y);
    hle_input_mouse(0x200u, x + dx, y + dy);                                     /* WM_MOUSEMOVE */
}

/* pcrecomp sends a closed window to the first one the game made, for Unreal a hidden dialog; its own window has to get it. */
static volatile int g_closing;
int g_keep_volume = -1;
static int SDLCALL take(void *unused, SDL_Event *e)
{
    (void)unused;
    if (e->type == SDL_QUIT) { g_closing = 1; return 0; }
    if (g_config.script && ((e->type >= SDL_KEYDOWN && e->type <= SDL_MOUSEWHEEL) || (e->type == SDL_WINDOWEVENT && e->window.event != SDL_WINDOWEVENT_CLOSE && e->window.event != SDL_WINDOWEVENT_EXPOSED))) return 0;      /* a script plays alone, the same with a window as without */
    if (!g_relative) return 1;
    if (e->type == SDL_MOUSEMOTION) { g_dx += e->motion.xrel, g_dy += e->motion.yrel; return 0; }
    if (e->type != SDL_MOUSEBUTTONDOWN && e->type != SDL_MOUSEBUTTONUP) return 1;
    const uint32_t down = e->button.button == SDL_BUTTON_RIGHT ? 0x204u : e->button.button == SDL_BUTTON_MIDDLE ? 0x207u : 0x201u;
    if (g_buttons < BUTTONS) g_button[g_buttons++] = down + (e->type == SDL_MOUSEBUTTONUP);
    return 0;
}

void mouse_init(void) { SDL_SetEventFilter(take, NULL); }

/* After the window's events, on its thread. One move at a time: the game adds up every one it finds, each from the centre. */
void mouse_pump(void)
{
    SDL_Window *window = hle_screen_sdl_window();
    if (!window) return;
    if (g_closing) {
        g_closing = 0, g_keep_volume = fixes_paused_volume();
        if (g_draw_window) hle_post_message(g_draw_window, 0x10u, 0, 0); else hle_exit(0);   /* WM_CLOSE */
    }
    const int want = g_taken && !g_config.script && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS);
    if (want != g_relative) {
        static int refused;
        if (want && refused) return;
        SDL_FlushEvent(SDL_MOUSEMOTION);
        refused = SDL_SetRelativeMouseMode(want ? SDL_TRUE : SDL_FALSE) && want;
        g_relative = want && !refused;
        g_dx = g_dy = g_buttons = 0, g_moved_at = 0;
    }
    if (!g_relative) return;
    int x, y;
    for (int i = 0; i < g_buttons; i++) hle_input_position(&x, &y), hle_input_mouse(g_button[i], x, y);
    g_buttons = 0;
    if ((!g_dx && !g_dy) || (g_moved_at && SDL_GetTicks() - g_moved_at < RECENTRE_MS)) return;
    mouse_move(g_dx, g_dy);
    g_dx = g_dy = 0, g_moved_at = SDL_GetTicks() | 1u;
}

/* pcrecomp's screen.c calls this for SDL's. On X11 SDL fences the rectangle with XFixes barriers, and one past the screen's edge ends the program: there the window's grab alone holds the mouse. */
#if SDL_VERSION_ATLEAST(2, 0, 18)
int mouse_window_rect(SDL_Window *window, const SDL_Rect *rect)
{
    const char *driver = SDL_GetCurrentVideoDriver();
    return SDL_SetWindowMouseRect(window, driver && !strcmp(driver, "x11") ? NULL : rect);
}
#endif

const win32hle_shim mouse_shims[] = { { "SetActiveWindow", m_SetActiveWindow }, { "SetForegroundWindow", m_SetForegroundWindow },
        { "ClipCursor", m_ClipCursor }, { "SetCursorPos", m_SetCursorPos }, { NULL, NULL } };
