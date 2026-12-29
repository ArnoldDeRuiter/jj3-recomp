/* The script's goto=X/Y and the like: finds the player in the game's memory and steers to a place with the keys a player has. It changes nothing in the game itself. */
#include "machine.h"
#include "fixes.h"
#include "walk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { VK_LEFT = 0x25, VK_RIGHT = 0x27, VK_FORWARD = 'W', VK_BACK = 'S', VK_SIDE_LEFT = 'A', VK_SIDE_RIGHT = 'D', VK_SPACE = 0x20, VK_DIVE = 0x11, VK_UP = 0x26, VK_DOWN = 0x28, SCAN_LEFT = 0x4B, SCAN_RIGHT = 0x4D, SCAN_FORWARD = 0x11, SCAN_BACK = 0x1F, SCAN_SIDE_LEFT = 0x1E, SCAN_SIDE_RIGHT = 0x20, SCAN_SPACE = 0x39, SCAN_DIVE = 0x1D, SCAN_UP = 0x48, SCAN_DOWN = 0x50 };
enum { NAMES = 0x10293848, NAME_TEXT = 12, TURN_FROM = 1200, LOOK_FROM = 400, WALK_BELOW = 6000, NEAR = 40, DEEP = 60, MOVED = 25, STUCK_US = 450000, JUMP_US = 300000, AGAIN_US = 600000, TELL_US = 1000000, TAP_US = 90000, STRAIGHT = 100, LONG_US = 700000, AIMED = 1500, AIMED_HIGH = 2300, IN_RANGE = 900, STOREY = 800, CLEAR = 350, CLEAR_HIGH = 150, CLEAR_US = 12000000, QUARTER_US = 250000, TOUCHING = 130, COMING = 40, STEP_BACK = 8000, LOOK_AGAIN_US = 300000, GIVE_WAY_US = 2500000, SIDE_US = 500000, ASIDE_US = 3000000, FIRE_US = 2500000, LOAD_US = 3500000 };
static uint32_t g_player, g_player_at, g_level;          /* the player, its place in the table of objects, and its level */
static uint32_t g_location, g_view, g_camera, g_in, g_user, g_health, g_speed;    /* offsets of the fields */
static struct { int x, y, z, how, taps, asides; uint64_t began_at, aside_until, tapped_at, moved_at, jumped_at, stopped_at, told_at, pressed_at; float start_x, start_y, from_x, from_y; int left, right, forward, back, side_left, side_right, space, dive, up, down, fire; } g_way;
static uint32_t g_enemy, g_enemy_at;                      /* whom fight= and shoot= shoot at */
static struct { float close; uint64_t side; } g_style = { 500, 2 * QUARTER_US };       /* how near fight= goes, and how long he runs to one side */
static struct { float within, back; uint64_t patience, from, until, looked_at; uint32_t foe; } g_guard;     /* guard=: who comes at him, since when, and until when he lets them */

uint32_t class_field(const char *class, const char *name)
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
            if (!g_user) g_user = class_field("PlayerPawn", "Player"), g_view = class_field("Pawn", "ViewRotation"), g_camera = class_field("JazzPlayer", "MyCameraRotation"), g_location = class_field("Actor", "Location"), g_in = class_field("Actor", "XLevel"), g_health = class_field("Pawn", "Health"), g_speed = class_field("Actor", "Velocity");
            if (MEM32(o + g_user) && MEM32(o + g_in)) { g_player = o, g_player_at = i; return 1; }
        }
    }
    return 0;
}

uint32_t player_now(void) { return find_player() ? g_player : 0; }

const char *level_name(uint32_t level)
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
    hold(&g_way.space, 0, VK_SPACE, SCAN_SPACE), hold(&g_way.dive, 0, VK_DIVE, SCAN_DIVE), hold(&g_way.up, 0, VK_UP, SCAN_UP), hold(&g_way.down, 0, VK_DOWN, SCAN_DOWN), fire(0);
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
        const float dx = MEMF(o + g_location) - (float)g_way.x, dy = MEMF(o + g_location + 4) - (float)g_way.y, dz = MEMF(o + g_location + 8) - MEMF(g_player + g_location + 8), d = dx * dx + dy * dy;
        if (dz > (float)STOREY || dz < (float)-STOREY) continue;
        if (g_way.how == WALK_CLEARING && (d > (float)(CLEAR * CLEAR) || dz > (float)CLEAR_HIGH || dz < (float)-CLEAR_HIGH)) continue;
        if (!g_enemy || d < best) g_enemy = o, g_enemy_at = i, best = d;
    }
}

/* Turned by the arrow keys to face a place: how far off he still is. */
static int face(float dx, float dy, uint32_t view, int from)
{
    const int off = (int16_t)(uint16_t)((int)(atan2f(dy, dx) * (32768.0f / 3.14159265f)) - (int32_t)MEM32(g_player + view + 4));
    hold(&g_way.left, off < -from, VK_LEFT, SCAN_LEFT), hold(&g_way.right, off > from, VK_RIGHT, SCAN_RIGHT);
    return off;
}

/* Whether he goes forward and yet does not come away from where he is. */
static int stands_still(float x, float y, int forward)
{
    const float mx = x - g_way.from_x, my = y - g_way.from_y;
    if (mx * mx + my * my > (float)(MOVED * MOVED) || !forward) g_way.from_x = x, g_way.from_y = y, g_way.moved_at = g_now;
    return g_now - g_way.moved_at > STUCK_US;
}

/* Where hopping does not help: steps aside, left and right in turn and each time for longer. */
static void step_aside(void)
{
    if (!g_way.aside_until && g_now - g_way.moved_at > ASIDE_US) g_way.aside_until = g_now + (uint64_t)++g_way.asides * SIDE_US;
    if (g_way.aside_until && g_now >= g_way.aside_until) g_way.aside_until = 0, g_way.moved_at = g_now;
    hold(&g_way.side_left, g_way.aside_until && (g_way.asides & 1), VK_SIDE_LEFT, SCAN_SIDE_LEFT), hold(&g_way.side_right, g_way.aside_until && !(g_way.asides & 1), VK_SIDE_RIGHT, SCAN_SIDE_RIGHT);
}

/* Jumps over what is in his way. */
static void hop(int stuck)
{
    if (g_way.space && g_now - g_way.jumped_at > JUMP_US) hold(&g_way.space, 0, VK_SPACE, SCAN_SPACE);
    else if (!g_way.space && stuck && g_now - g_way.jumped_at > 2 * JUMP_US) hold(&g_way.space, 1, VK_SPACE, SCAN_SPACE), g_way.jumped_at = g_now;
}

/* Aims up and down by the keys to look up and down: how far off he still is. A shot flies the way the camera looks, not the way he does. */
static int aim(float far, float dz)
{
    const int off = (int16_t)(uint16_t)((int)(atan2f(dz, far) * (32768.0f / 3.14159265f)) - (int32_t)MEM32(g_player + g_camera));
    hold(&g_way.down, off < -LOOK_FROM, VK_DOWN, SCAN_DOWN), hold(&g_way.up, off > LOOK_FROM, VK_UP, SCAN_UP);
    return off;
}

/* Somebody within reach of the guard who comes at him, or is about to touch him. Sentry towers stand still, so fight= is for them. */
static uint32_t threat(void)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    uint32_t found = 0;
    float best = g_guard.within;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (!o || !is_enemy(o) || object_is_named(MEM32(o + OBJECT_CLASS), "SentryTowerBall") || object_is_named(MEM32(o + OBJECT_CLASS), "JazzFairy")) continue;
        const float dx = MEMF(o + g_location) - MEMF(g_player + g_location), dy = MEMF(o + g_location + 4) - MEMF(g_player + g_location + 4), dz = MEMF(o + g_location + 8) - MEMF(g_player + g_location + 8), far = sqrtf(dx * dx + dy * dy);
        if (dz > (float)CLEAR_HIGH || dz < (float)-CLEAR_HIGH || far >= best) continue;
        const float coming = -(dx * MEMF(o + g_speed) + dy * MEMF(o + g_speed + 4)) / (far + 1.0f);
        if (o == g_guard.foe || coming >= (float)COMING || far <= (float)TOUCHING) found = o, best = far;
    }
    return found;
}

/* Turns to whoever comes at him, shoots, and steps back from him, until he is dead or it takes too long. 1: busy with that. */
static int guard(void)
{
    if (g_guard.within <= 0 || g_now < g_guard.until) return 0;
    const uint32_t was = g_guard.foe;
    if (!was || !is_enemy(was) || g_now - g_guard.looked_at > LOOK_AGAIN_US) g_guard.foe = threat(), g_guard.looked_at = g_now;
    if (!g_guard.foe) {
        if (was) let_go(), g_guard.from = 0, g_way.moved_at = g_now;
        return 0;
    }
    if (!g_guard.from) let_go(), g_guard.from = g_now;
    if (g_now - g_guard.from > g_guard.patience) { let_go(); g_guard.foe = 0, g_guard.from = 0, g_guard.until = g_now + GIVE_WAY_US, g_way.moved_at = g_now; return 0; }
    const float dx = MEMF(g_guard.foe + g_location) - MEMF(g_player + g_location), dy = MEMF(g_guard.foe + g_location + 4) - MEMF(g_player + g_location + 4), far = sqrtf(dx * dx + dy * dy);
    const int off = face(dx, dy, g_camera, LOOK_FROM), high = aim(far, MEMF(g_guard.foe + g_location + 8) - MEMF(g_player + g_location + 8));
    fire(off < AIMED && off > -AIMED && high < AIMED_HIGH && high > -AIMED_HIGH && (g_now - g_guard.from) % LOAD_US < FIRE_US);
    hold(&g_way.back, far < g_guard.back && off < STEP_BACK && off > -STEP_BACK, VK_BACK, SCAN_BACK);
    return 1;
}

/* Closes in and shoots from side to side, or with shoot= from where he stands, in bursts, as the ammunition only comes back in between. */
static int fight(void)
{
    const uint32_t objects = MEM32(OBJECTS);
    if (!g_enemy) return g_way.how == WALK_CLEARING;
    if (g_way.how == WALK_CLEARING && g_now - g_way.began_at > CLEAR_US) { let_go(); report("moves on"); return 1; }
    if (g_enemy_at >= MEM32(OBJECTS + 4) || MEM32(objects + 4 * g_enemy_at) != g_enemy || !is_enemy(g_enemy)) {
        report("won");
        if (g_way.how == WALK_CLEARING) find_enemy(); else g_enemy = 0;
        if (!g_enemy) { let_go(); return 1; }
        return 0;
    }
    if (g_guard.within > 0 && threat() != g_enemy && guard()) { g_way.tapped_at = g_now; return 0; }
    const float dx = MEMF(g_enemy + g_location) - MEMF(g_player + g_location), dy = MEMF(g_enemy + g_location + 4) - MEMF(g_player + g_location + 4);
    const float far = sqrtf(dx * dx + dy * dy);
    const int off = face(dx, dy, g_camera, LOOK_FROM), right = (int)((g_now - g_way.began_at) / g_style.side & 1);
    const int high = aim(far, MEMF(g_enemy + g_location + 8) - MEMF(g_player + g_location + 8));
    const int stays = g_way.how == WALK_SHOOTING, in_range = stays || far <= (float)IN_RANGE;
    if (!in_range) g_way.tapped_at = g_now;                                    /* the burst starts in range */
    fire(off < AIMED && off > -AIMED && high < AIMED && high > -AIMED && in_range && (g_now - g_way.tapped_at) % LOAD_US < FIRE_US);
    if (!stays) {
        hold(&g_way.forward, far > g_style.close, VK_FORWARD, SCAN_FORWARD), hold(&g_way.back, far < g_style.close * 0.4f, VK_BACK, SCAN_BACK);
        hop(stands_still(MEMF(g_player + g_location), MEMF(g_player + g_location + 4), g_way.forward));
        hold(&g_way.side_left, !right, VK_SIDE_LEFT, SCAN_SIDE_LEFT), hold(&g_way.side_right, right, VK_SIDE_RIGHT, SCAN_SIDE_RIGHT);
    }
    if (g_config.verbose && g_now - g_way.told_at > TELL_US) g_way.told_at = g_now, fprintf(stderr, "[walk] enemy at %.0f/%.0f, off by %d and %d, health %d\n", (double)MEMF(g_enemy + g_location), (double)MEMF(g_enemy + g_location + 4), off, high, (int32_t)MEM32(g_enemy + g_health)), report("fighting");
    return 0;
}

void walk_begin(int x, int y, int z, int how)
{
    memset(&g_way, 0, sizeof g_way);
    g_way.x = x, g_way.y = y, g_way.z = z, g_way.how = how;
    g_way.began_at = g_way.moved_at = g_way.told_at = g_now;
    g_level = find_player() ? MEM32(g_player + g_in) : 0;
    if (g_level) g_way.start_x = MEMF(g_player + g_location), g_way.start_y = MEMF(g_player + g_location + 4);
    if (g_level && how >= WALK_FIGHTING && how <= WALK_CLEARING) { find_enemy(); if (!g_enemy) report("finds nobody to fight"); }
}

/* Up and down by the jump and the duck key, forward along the way he faces. */
static int swim(float dx, float dy, float dz)
{
    const int there = dx * dx + dy * dy < (float)(NEAR * NEAR);
    if (there && dz < (float)DEEP && dz > (float)-DEEP) { let_go(); report("reached"); return 1; }
    const int off = face(dx, dy, g_view, TURN_FROM), tilt = (int16_t)(uint16_t)MEM32(g_player + g_view);      /* he swims the way he looks, and a fight leaves him looking up or down */
    hold(&g_way.down, tilt > LOOK_FROM, VK_DOWN, SCAN_DOWN), hold(&g_way.up, tilt < -LOOK_FROM, VK_UP, SCAN_UP);
    hold(&g_way.forward, !there && off < WALK_BELOW && off > -WALK_BELOW, VK_FORWARD, SCAN_FORWARD);
    hold(&g_way.space, dz > (float)NEAR, VK_SPACE, SCAN_SPACE), hold(&g_way.dive, dz < (float)-NEAR && g_now - g_way.began_at > TAP_US, VK_DIVE, SCAN_DIVE);      /* let go and pressed in one frame counts as let go */
    if (g_config.verbose && g_now - g_way.told_at > TELL_US) g_way.told_at = g_now, report("swims");
    return 0;
}

/* The first cell, gem or weapon opens a message that takes his keys away until a player presses fire. */
static int message_open(void)
{
    static uint32_t field, mask;
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t i = 0; !mask && i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (o && object_is_named(o, "bShowTutorial") && MEM32(o + OBJECT_OUTER) && object_is_named(MEM32(o + OBJECT_OUTER), "JazzPlayer")) field = MEM32(o + PROPERTY_OFFSET), mask = MEM32(o + PROPERTY_MASK);
    }
    if (!mask) hle_fatal("JazzPlayer has no bShowTutorial");
    return (MEM32(g_player + field) & mask) != 0;
}

/* Once a frame until it says 1: there, or taken to another level on the way. -1: he died. */
int walk_step(void)
{
    if (!find_player()) return 0;
    const uint32_t level = MEM32(g_player + g_in);
    if (!g_level) g_level = level;
    if (level != g_level) { let_go(); report("arrived"); return 1; }
    if ((int32_t)MEM32(g_player + g_health) <= 0) return -1;
    if (message_open()) {
        const int down = g_way.fire;
        let_go(), g_way.moved_at = g_now;
        if (!down && g_now - g_way.pressed_at > AGAIN_US) fire(1), g_way.pressed_at = g_now, report("closes a message");
        return 0;
    }
    if (g_way.how >= WALK_FIGHTING && g_way.how <= WALK_CLEARING) return fight();
    if ((g_way.how == WALK || g_way.how == WALK_DASHING) && guard()) return 0;
    const float x = MEMF(g_player + g_location), y = MEMF(g_player + g_location + 4), dx = (float)g_way.x - x, dy = (float)g_way.y - y;
    if (g_way.how == WALK_SWIMMING) return swim(dx, dy, (float)g_way.z - MEMF(g_player + g_location + 8));
    const float vz = MEMF(g_player + g_speed + 8);
    const int jumping = g_way.how == WALK_LEAPING || g_way.how == WALK_JUMPING;
    const int past = dx * ((float)g_way.x - g_way.start_x) + dy * ((float)g_way.y - g_way.start_y) <= 0, near = dx * dx + dy * dy < (float)(NEAR * NEAR);
    if (jumping ? g_way.jumped_at && g_now - g_way.jumped_at > TAP_US && vz == 0 : near) { let_go(); report(jumping ? "landed" : "reached"); return 1; }
    const int off = face(dx, dy, g_view, TURN_FROM);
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
    const int stuck = stands_still(x, y, forward);
    if (jumping) {
        if (!g_way.jumped_at && past && vz == 0) hold(&g_way.space, 1, VK_SPACE, SCAN_SPACE), g_way.jumped_at = g_now, report("jumps");
        else if (g_way.space && g_now - g_way.jumped_at > LONG_US) hold(&g_way.space, 0, VK_SPACE, SCAN_SPACE);
    } else hop(stuck), step_aside();
    if (g_config.verbose && g_now - g_way.told_at > TELL_US) g_way.told_at = g_now, report("on the way");
    return 0;
}

void walk_end(void) { if (g_player) let_go(), report((int32_t)MEM32(g_player + g_health) > 0 ? "gave up" : "died"); }

void walk_guard(int within, int back, int seconds)
{
    memset(&g_guard, 0, sizeof g_guard);
    g_guard.within = (float)within, g_guard.back = (float)back, g_guard.patience = (uint64_t)seconds * 1000000u;
}

void walk_style(int close, int quarters) { g_style.close = (float)close, g_style.side = (uint64_t)quarters * QUARTER_US; }
