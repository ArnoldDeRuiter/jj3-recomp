/* A game controller, and a TV remote's own keys: the joystick the game knows while it plays, and the keyboard in its menus, the panel and the fixes menu. */
#include "machine.h"
#include "fixes.h"
#include "panel.h"
#include "pad.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

enum { LT = SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1, RT, BUTTONS, STICK_ON = 20000, STICK_OFF = 12000, TRIGGER = 12000, REPEAT_FIRST_MS = 400, REPEAT_MS = 90 };
enum { NOTHING, KEY, JOYSTICK, POINTER, WHEEL };
enum { UNPLUGGED = 167, CENTRE = 32768, POV_NONE = 0xFFFF };

/* What each button does in a menu (a key), and in play: the game's own number for it on an Xbox pad, or what the game has a key for but no button. */
typedef struct { const char *name; uint8_t vk, scan; uint8_t kind; uint32_t value; } Button;
static const Button buttons[BUTTONS] = {
    [SDL_CONTROLLER_BUTTON_A] = { "a", 0x0D, 0x1C, JOYSTICK, 1 }, [SDL_CONTROLLER_BUTTON_B] = { "b", 0x1B, 0x01, KEY, 0x11 | 0x1D << 8 },        /* Ctrl: duck */
    [SDL_CONTROLLER_BUTTON_X] = { "x", 0x20, 0x39, KEY, 'E' | 0x12 << 8 }, [SDL_CONTROLLER_BUTTON_Y] = { "y", 0, 0, JOYSTICK, 4 },              /* E: use an item */
    [SDL_CONTROLLER_BUTTON_LEFTSHOULDER] = { "lb", 0x21, 0x49, WHEEL, (uint32_t)-120 }, [SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = { "rb", 0x22, 0x51, WHEEL, 120 },
    [SDL_CONTROLLER_BUTTON_BACK] = { "back", 0x79, 0x44, KEY, 0x79 | 0x44 << 8 }, [SDL_CONTROLLER_BUTTON_START] = { "start", 0x1B, 0x01, KEY, 0x1B | 0x01 << 8 },
    [SDL_CONTROLLER_BUTTON_LEFTSTICK] = { "ls", 0, 0, JOYSTICK, 9 }, [SDL_CONTROLLER_BUTTON_RIGHTSTICK] = { "rs", 0, 0, KEY, 0x09 | 0x0F << 8 },     /* Tab: the inventory */
    [SDL_CONTROLLER_BUTTON_DPAD_UP] = { "up", 0x26, 0x48, NOTHING, 0 }, [SDL_CONTROLLER_BUTTON_DPAD_DOWN] = { "down", 0x28, 0x50, NOTHING, 0 },
    [SDL_CONTROLLER_BUTTON_DPAD_LEFT] = { "left", 0x25, 0x4B, NOTHING, 0 }, [SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = { "right", 0x27, 0x4D, NOTHING, 0 },
    [LT] = { "lt", 0, 0, POINTER, 0x204 }, [RT] = { "rt", 0x0D, 0x1C, POINTER, 0x201 } };

typedef struct { int16_t axis[4]; uint8_t down[BUTTONS]; } State;      /* left x and y, right x and y */
static State g_script, g_play;                 /* the script's pad, and what the game's joystick shows */
static int g_scripted;
static struct { int kind; uint32_t value; uint32_t repeat_at; } g_sent[BUTTONS];      /* what a held button pressed: it lets go of the same */

static void key(int down, uint32_t vk, uint32_t scan)
{
    if (!g_config.no_fixes && menu_key(vk, down)) return;
    hle_input_key(down, vk, scan);
}

static void send(int kind, uint32_t value, int down)
{
    int x, y;
    if (kind == KEY) key(down, value & 0xFFu, value >> 8);
    else if (kind == WHEEL && down) hle_input_wheel((int32_t)value);
    else if (kind == POINTER) hle_input_position(&x, &y), hle_input_mouse(value + !down, x, y);
}

/* The left stick is a D-pad too in menus. */
static void menu_stick(State *now)
{
    static uint8_t was[BUTTONS];
    static const struct { uint8_t button, axis; int8_t sign; } ways[] = { { SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0, -1 }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0, 1 }, { SDL_CONTROLLER_BUTTON_DPAD_UP, 1, -1 }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, 1, 1 } };
    for (int k = 0; k < 4; k++) now->down[ways[k].button] |= was[ways[k].button] = now->axis[ways[k].axis] * ways[k].sign > (was[ways[k].button] ? STICK_OFF : STICK_ON);
}

static void apply(State now)
{
    const int menus = !mouse_taken() || panel_root() || menu_is_open();
    const uint32_t ms = hle_ticks_ms();
    if (menus) menu_stick(&now);
    for (int b = 0; b < BUTTONS; b++) {
        const Button *is = &buttons[b];
        if (!now.down[b]) {
            if (g_sent[b].kind) send(g_sent[b].kind, g_sent[b].value, 0);
            g_sent[b].kind = NOTHING, g_play.down[b] = 0;
        } else if (g_sent[b].kind == KEY && g_sent[b].repeat_at && (int32_t)(ms - g_sent[b].repeat_at) >= 0) {
            send(KEY, g_sent[b].value, 1), g_sent[b].repeat_at = (ms + REPEAT_MS) | 1u;
        } else if (!g_sent[b].kind) {
            const int moves = is->vk >= 0x21 && is->vk <= 0x28;
            g_sent[b].kind = menus ? is->vk ? KEY : JOYSTICK : is->kind ? is->kind : JOYSTICK;
            g_sent[b].value = menus ? is->vk | (uint32_t)is->scan << 8 : is->value;
            g_sent[b].repeat_at = menus && moves ? (ms + REPEAT_FIRST_MS) | 1u : 0;
            g_play.down[b] = !menus;
            send(g_sent[b].kind, g_sent[b].value, 1);
        }
    }
    for (int a = 0; a < 4; a++) g_play.axis[a] = menus ? 0 : now.axis[a];
}

/* Once a round of the window's events, on its thread. */
void pad_pump(void)
{
    static SDL_GameController *pad;
    if (g_scripted) { apply(g_script); return; }
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) return;
    if (pad && !SDL_GameControllerGetAttached(pad)) SDL_GameControllerClose(pad), pad = NULL;
    for (int i = 0; !pad && i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i) && (pad = SDL_GameControllerOpen(i))) fprintf(stderr, "[pad] %s\n", SDL_GameControllerName(pad) ? SDL_GameControllerName(pad) : "a controller");
    State now = { 0 };
    for (int a = 0; pad && a < 4; a++) now.axis[a] = SDL_GameControllerGetAxis(pad, (SDL_GameControllerAxis)a);
    for (int b = 0; pad && b < LT; b++) now.down[b] = SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)b);
    now.down[LT] = pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER;
    now.down[RT] = pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER;
    apply(now);
}

void pad_init(void)
{
    if (!g_config.window || g_config.script) return;
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)) fprintf(stderr, "[pad] none: %s\n", SDL_GetError());
}

int pad_named(const char *name, size_t n)
{
    for (int b = 0; b < BUTTONS; b++) if (buttons[b].name && strlen(buttons[b].name) == n && !memcmp(buttons[b].name, name, n)) { g_scripted = 1; return b; }
    return -1;
}
void pad_script(int button, int down) { g_script.down[button] = (uint8_t)down; }
void pad_script_stick(int axis, int percent) { g_scripted = 1; g_script.axis[axis] = (int16_t)(percent * 32767 / 100); }

/* ---- the joystick, as winmm shows an Xbox pad ---- */

/* The game looks for one at its start only, so in live play it is always there, at rest until one is plugged in. */
static int there(uint32_t id) { return id == 0 && (g_scripted || (g_config.window && !g_config.script)); }

static void j_joyGetNumDevs(void) { RET(there(0), 0); }

static void j_joyGetDevCapsA(void)             /* (id, JOYCAPSA *, size) */
{
    const uint32_t caps = A32(1), size = A32(2);
    if (!there(A32(0))) RET(UNPLUGGED, 3);
    if (size < 404) hle_fatal("joyGetDevCapsA with %u bytes, which is not done", size);
    memset(hle_ptr(caps), 0, 404);
    strcpy(hle_ptr(caps + 4), "Controller");
    MEM32(caps + 40) = MEM32(caps + 48) = MEM32(caps + 56) = MEM32(caps + 76) = MEM32(caps + 84) = MEM32(caps + 92) = 65535;      /* the axes' largest values */
    MEM32(caps + 60) = 10, MEM32(caps + 64) = 10, MEM32(caps + 68) = 1000;                                                           /* buttons, period */
    MEM32(caps + 96) = 2 | 4 | 16 | 32, MEM32(caps + 100) = 6, MEM32(caps + 104) = 4, MEM32(caps + 108) = 32;                       /* JOYCAPS_HASR, HASU, HASPOV, POV4DIR */
    RET(0, 3);
}

static void j_joyGetPosEx(void)                /* (id, JOYINFOEX *) */
{
    static const uint16_t degrees[3][3] = { { 31500, 0, 4500 }, { 27000, POV_NONE, 9000 }, { 22500, 18000, 13500 } };
    const uint32_t info = A32(1);
    const uint8_t *down = g_play.down;
    if (!there(A32(0))) RET(UNPLUGGED, 2);
    uint32_t held = 0, count = 0;
    for (int b = 0; b < BUTTONS; b++) if (down[b] && buttons[b].kind == JOYSTICK) held |= 1u << (buttons[b].value - 1), count++;
    MEM32(info + 8) = (uint32_t)(g_play.axis[0] + CENTRE), MEM32(info + 12) = (uint32_t)(g_play.axis[1] + CENTRE), MEM32(info + 16) = CENTRE;
    MEM32(info + 20) = (uint32_t)(g_play.axis[3] + CENTRE), MEM32(info + 24) = (uint32_t)(g_play.axis[2] + CENTRE), MEM32(info + 28) = CENTRE;
    MEM32(info + 32) = held, MEM32(info + 36) = count;
    MEM32(info + 40) = degrees[1 - down[SDL_CONTROLLER_BUTTON_DPAD_UP] + down[SDL_CONTROLLER_BUTTON_DPAD_DOWN]][1 - down[SDL_CONTROLLER_BUTTON_DPAD_LEFT] + down[SDL_CONTROLLER_BUTTON_DPAD_RIGHT]];
    RET(0, 2);
}

const win32hle_shim pad_shims[] = { { "joyGetNumDevs", j_joyGetNumDevs }, { "joyGetDevCapsA", j_joyGetDevCapsA }, { "joyGetPosEx", j_joyGetPosEx }, { NULL, NULL } };
