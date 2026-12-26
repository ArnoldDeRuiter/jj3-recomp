/* The script's goto=X/Y and the like: finds the player in the game's memory and steers to a place with the keys a player has. It changes nothing in the game itself. */
#include "machine.h"
#include "fixes.h"
#include "walk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { VK_LEFT = 0x25, VK_RIGHT = 0x27, VK_FORWARD = 'W', VK_BACK = 'S', VK_SIDE_LEFT = 'A', VK_SIDE_RIGHT = 'D', VK_SPACE = 0x20, SCAN_LEFT = 0x4B, SCAN_RIGHT = 0x4D, SCAN_FORWARD = 0x11, SCAN_BACK = 0x1F, SCAN_SIDE_LEFT = 0x1E, SCAN_SIDE_RIGHT = 0x20, SCAN_SPACE = 0x39 };
enum { NAMES = 0x10293848, NAME_TEXT = 12, TURN_FROM = 1200, WALK_BELOW = 6000, NEAR = 40, MOVED = 25, STUCK_US = 450000, JUMP_US = 300000, AGAIN_US = 600000, TELL_US = 1000000, TAP_US = 90000, STRAIGHT = 100, LONG_US = 700000, AIMED = 2500, TOO_CLOSE = 200, CLOSE = 500, IN_RANGE = 900, SIDE_US = 500000, FIRE_US = 2500000, LOAD_US = 3500000 };
static uint32_t g_player, g_player_at, g_level;          /* the player, its place in the table of objects, and its level */
static uint32_t g_location, g_view, g_in, g_user, g_health, g_speed;    /* offsets of the fields */
static struct { int x, y, how, taps; uint64_t tapped_at, moved_at, jumped_at, stopped_at, told_at; float start_x, start_y, from_x, from_y; int left, right, forward, back, side_left, side_right, space, fire; } g_way;
static uint32_t g_enemy, g_enemy_at;                      /* whom fight= shoots at */

static uint32_t field(const char *class, const char *name)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (o && object_is_named(o, name) && MEM32(o + OBJECT_OUTER) && object_is_named(MEM32(o + OBJECT_OUTER), class)) return MEM32(o + PROPERTY_OFFSET);
    }
    hle_fatal("%s has no %s", class, name);
    return 0;
}

/* The one PlayerPawn that a viewport belongs to. */
static int find_player(void)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    if (g_player && g_player_at < count && MEM32(objects + 4 * g_player_at) == g_player && MEM32(g_player + g_user)) return 1;
    g_player = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        for (uint32_t c = o ? MEM32(o + OBJECT_CLASS) : 0; c; c = MEM32(c + SUPER)) {
            if (!object_is_named(c, "PlayerPawn")) continue;
            if (!g_user) g_user = field("PlayerPawn", "Player"), g_view = field("Pawn", "ViewRotation"), g_location = field("Actor", "Location"), g_in = field("Actor", "XLevel"), g_health = field("Pawn", "Health"), g_speed = field("Actor", "Velocity");
            if (MEM32(o + g_user) && MEM32(o + g_in)) { g_player = o, g_player_at = i; return 1; }
        }
    }
    return 0;
}

static const char *level_name(uint32_t level)
{
    static char name[64];
    const uint32_t outer = MEM32(level + OBJECT_OUTER), entry = outer ? MEM32(MEM32(NAMES) + 4 * MEM32(outer + OBJECT_NAME)) : 0;
    size_t n = 0;
    for (; entry && n + 1 < sizeof name && MEM16(entry + NAME_TEXT + 2 * n); n++) name[n] = (char)MEM16(entry + NAME_TEXT + 2 * n);
    name[n] = 0;
    return name;
}

static void hold(int *held, int down, uint8_t vk, uint32_t scan)
{
    if (*held != down) hle_input_key(*held = down, vk, scan);
}

static void fire(int down)
{
    int x, y;
    if (g_way.fire == down) return;
    hle_input_position(&x, &y);
    hle_input_mouse((g_way.fire = down) ? 0x201u : 0x202u, x, y);             /* WM_LBUTTONDOWN, WM_LBUTTONUP */
}

static void let_go(void)
{
    hold(&g_way.left, 0, VK_LEFT, SCAN_LEFT), hold(&g_way.right, 0, VK_RIGHT, SCAN_RIGHT);
    hold(&g_way.forward, 0, VK_FORWARD, SCAN_FORWARD), hold(&g_way.back, 0, VK_BACK, SCAN_BACK), hold(&g_way.side_left, 0, VK_SIDE_LEFT, SCAN_SIDE_LEFT), hold(&g_way.side_right, 0, VK_SIDE_RIGHT, SCAN_SIDE_RIGHT);
    hold(&g_way.space, 0, VK_SPACE, SCAN_SPACE), fire(0);
}

static void report(const char *what)
{
    fprintf(stderr, "[walk] %.3f s, %s: %s at %.0f/%.0f/%.0f, health %d\n", (double)g_now / 1e6, level_name(MEM32(g_player + g_in)), what,
            (double)MEMF(g_player + g_location), (double)MEMF(g_player + g_location + 4), (double)MEMF(g_player + g_location + 8), (int32_t)MEM32(g_player + g_health));
}

static int is_enemy(uint32_t o)
{
    int hostile = 0;
    for (uint32_t c = MEM32(o + OBJECT_CLASS); c; c = MEM32(c + SUPER)) {
        if (object_is_named(c, "JazzNPC")) return 0;
        if (object_is_named(c, "JazzPawnAI")) hostile = 1;
    }
    return hostile && MEM32(o + g_in) == MEM32(g_player + g_in) && (int32_t)MEM32(o + g_health) > 0;
}

static void find_enemy(void)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    float best = 0;
    g_enemy = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (!o || !is_enemy(o)) continue;
        const float dx = MEMF(o + g_location) - (float)g_way.x, dy = MEMF(o + g_location + 4) - (float)g_way.y, d = dx * dx + dy * dy;
        if (!g_enemy || d < best) g_enemy = o, g_enemy_at = i, best = d;
    }
}

/* Turned by the arrow keys to face a place: how far off he still is. */
static int face(float dx, float dy)
{
    const int off = (int16_t)(uint16_t)((int)(atan2f(dy, dx) * (32768.0f / 3.14159265f)) - (int32_t)MEM32(g_player + g_view + 4));
    hold(&g_way.left, off < -TURN_FROM, VK_LEFT, SCAN_LEFT), hold(&g_way.right, off > TURN_FROM, VK_RIGHT, SCAN_RIGHT);
    return off;
}

/* Closes in and shoots from side to side, in bursts, as the ammunition only comes back in between. */
static int fight(void)
{
    const uint32_t objects = MEM32(OBJECTS);
    if (!g_enemy) return 0;
    if (g_enemy_at >= MEM32(OBJECTS + 4) || MEM32(objects + 4 * g_enemy_at) != g_enemy || !is_enemy(g_enemy)) { let_go(); report("won"); return 1; }
    const float dx = MEMF(g_enemy + g_location) - MEMF(g_player + g_location), dy = MEMF(g_enemy + g_location + 4) - MEMF(g_player + g_location + 4);
    const float far = sqrtf(dx * dx + dy * dy);
    const int off = face(dx, dy), right = (int)((g_now - g_way.moved_at) / SIDE_US & 1);
    if (far > (float)IN_RANGE) g_way.tapped_at = g_now;                        /* the burst starts in range */
    fire(off < AIMED && off > -AIMED && far <= (float)IN_RANGE && (g_now - g_way.tapped_at) % LOAD_US < FIRE_US);
    hold(&g_way.forward, far > (float)CLOSE, VK_FORWARD, SCAN_FORWARD), hold(&g_way.back, far < (float)TOO_CLOSE, VK_BACK, SCAN_BACK);
    hold(&g_way.side_left, !right, VK_SIDE_LEFT, SCAN_SIDE_LEFT), hold(&g_way.side_right, right, VK_SIDE_RIGHT, SCAN_SIDE_RIGHT);
    if (g_config.verbose && g_now - g_way.told_at > TELL_US) g_way.told_at = g_now, fprintf(stderr, "[walk] enemy at %.0f/%.0f, health %d\n", (double)MEMF(g_enemy + g_location), (double)MEMF(g_enemy + g_location + 4), (int32_t)MEM32(g_enemy + g_health)), report("fighting");
    return 0;
}

void walk_begin(int x, int y, int how)
{
    memset(&g_way, 0, sizeof g_way);
    g_way.x = x, g_way.y = y, g_way.how = how;
    g_way.moved_at = g_way.told_at = g_now;
    g_level = find_player() ? MEM32(g_player + g_in) : 0;
    if (g_level) g_way.start_x = MEMF(g_player + g_location), g_way.start_y = MEMF(g_player + g_location + 4);
    if (g_level && how == WALK_FIGHTING) { find_enemy(); if (!g_enemy) report("finds nobody to fight"); }
}

/* Once a frame until it says 1: there, or taken to another level on the way. -1: he died. */
int walk_step(void)
{
    if (!find_player()) return 0;
    const uint32_t level = MEM32(g_player + g_in);
    if (!g_level) g_level = level;
    if (level != g_level) { let_go(); report("arrived"); return 1; }
    if ((int32_t)MEM32(g_player + g_health) <= 0) return -1;
    if (g_way.how == WALK_FIGHTING) return fight();
    const float x = MEMF(g_player + g_location), y = MEMF(g_player + g_location + 4), dx = (float)g_way.x - x, dy = (float)g_way.y - y;
    const float vz = MEMF(g_player + g_speed + 8);
    const int jumping = g_way.how == WALK_LEAPING || g_way.how == WALK_JUMPING;
    const int past = dx * ((float)g_way.x - g_way.start_x) + dy * ((float)g_way.y - g_way.start_y) <= 0, near = dx * dx + dy * dy < (float)(NEAR * NEAR);
    if (jumping ? g_way.jumped_at && g_now - g_way.jumped_at > TAP_US && vz == 0 : near) { let_go(); report(jumping ? "landed" : "reached"); return 1; }
    const int off = face(dx, dy);
    const int straight = jumping && (g_way.jumped_at || dx * dx + dy * dy < (float)(STRAIGHT * STRAIGHT));      /* no turning at the take-off or in the air: it costs speed */
    if (straight) hold(&g_way.left, 0, VK_LEFT, SCAN_LEFT), hold(&g_way.right, 0, VK_RIGHT, SCAN_RIGHT);
    int forward = straight || (off < WALK_BELOW && off > -WALK_BELOW);
    const int ready = g_way.how == WALK_DASHING || (g_way.how == WALK_JUMPING && (g_way.taps || (vz == 0 && !g_way.left && !g_way.right)));
    if (forward && ready && g_way.taps < 4) {                                    /* down, up, down, up, and then it stays down */
        if (g_now - g_way.tapped_at < TAP_US) return 0;
        g_way.tapped_at = g_now, forward = g_way.taps++ & 1, g_way.stopped_at = 0;
        hold(&g_way.forward, forward, VK_FORWARD, SCAN_FORWARD);
        return 0;
    }
    if (g_way.forward && !forward) g_way.stopped_at = g_now;
    if (forward && !g_way.forward && g_way.stopped_at && g_now - g_way.stopped_at < AGAIN_US) return 0;        /* forward twice in half a second is a dash */
    hold(&g_way.forward, forward, VK_FORWARD, SCAN_FORWARD);
    const float mx = x - g_way.from_x, my = y - g_way.from_y;
    if (mx * mx + my * my > (float)(MOVED * MOVED) || !forward) g_way.from_x = x, g_way.from_y = y, g_way.moved_at = g_now;
    if (jumping) {
        if (!g_way.jumped_at && past && vz == 0) hold(&g_way.space, 1, VK_SPACE, SCAN_SPACE), g_way.jumped_at = g_now, report("jumps");
        else if (g_way.space && g_now - g_way.jumped_at > LONG_US) hold(&g_way.space, 0, VK_SPACE, SCAN_SPACE);
    } else if (g_way.space && g_now - g_way.jumped_at > JUMP_US) hold(&g_way.space, 0, VK_SPACE, SCAN_SPACE);
    else if (!g_way.space && forward && g_now - g_way.jumped_at > 2 * JUMP_US && g_now - g_way.moved_at > STUCK_US) hold(&g_way.space, 1, VK_SPACE, SCAN_SPACE), g_way.jumped_at = g_now;
    if (g_config.verbose && g_now - g_way.told_at > TELL_US) g_way.told_at = g_now, report("on the way");
    return 0;
}

void walk_end(void) { if (g_player) let_go(), report((int32_t)MEM32(g_player + g_health) > 0 ? "gave up" : "died"); }
