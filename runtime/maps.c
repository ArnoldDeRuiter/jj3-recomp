/* Corrections for maps the original cannot play: more surfaces in view than its renderer has room for, or no starting place for the player (decisions §21). */
#include "machine.h"
#include "fixes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Render's list of the surfaces whose cached lights a view must forget, emptied before the views inside it (mirrors, skies) are drawn. */
enum { ADD_SURFACE = 0x10B240A0, DRAW_VIEW = 0x10B19CD0, SURFACES = 0x10B58324, SURFACE_LIST = 0x10B58328, SURFACE_ROOM = 1024, CACHE = 0x10B59424, CACHE_SIZE = 0x10B5932C };
/* ULevel, UModel and its nodes: a plane, the zones below it, its two sides' zones, its corners and flags. */
enum { LEVEL_MODEL = 0x98, MODEL_NODES = 0x58, MODEL_ZONES = 0x100, NODE_ZONES_BELOW = 0x10, NODE_ZONE = 0x34, NODE_CORNERS = 0x36, NODE_FLAGS = 0x37, NOT_SOLID = 0x21 };
enum { STATIC = 1, NO_DELETE = 4, WIDE = 0x41A00000, HIGH = 0x42200000 };     /* bits of an actor; the room for a player, 20 and 40 as floats */
/* UGameEngine::LoadMap, ULevel::SpawnPlayActor, SpawnActor and FindSpot, the class PlayerStart, and the map in an FURL. */
enum { ADDRESS_MAP = 28, SPAWN_PLAYER = 0x10301FDC, LOAD_MAP = 0x1030343B, SPAWN_ACTOR = 0x1030169A, FIND_SPOT = 0x10303193, START_CLASS = 0x1055CA88 };

int g_fix_maps;
static uint32_t *g_more;
static size_t g_more_count, g_more_room;

static void add_surface(void)
{
    if (g_fix_maps && MEM32(SURFACES) >= SURFACE_ROOM) {
        if (g_more_count + SURFACE_ROOM > g_more_room && !(g_more = realloc(g_more, (g_more_room += 4 * SURFACE_ROOM) * sizeof *g_more))) hle_fatal("no memory for the surfaces in view");
        memcpy(g_more + g_more_count, hle_ptr(SURFACE_LIST), SURFACE_ROOM * sizeof *g_more);
        g_more_count += SURFACE_ROOM, MEM32(SURFACES) = 0;
    }
    recomp_lookup(ADD_SURFACE)();
}

static void forget_more(void)
{
    const uint32_t cache = MEM32(CACHE), size = MEM32(CACHE_SIZE);
    for (size_t i = 0; i < g_more_count; i++) if (g_more[i] < size) MEM32(cache + 4 * g_more[i]) = 0;
    g_more_count = 0;
}

static void draw_view(void)
{
    forget_more();
    recomp_lookup(DRAW_VIEW)();
    forget_more();
}

static uint32_t call_method(uint32_t object, uint32_t va, int n, const uint32_t *args)
{
    g_ecx = object;
    return hle_call_guest(va, n, args);
}

static int is_a(uint32_t object, const char *name)
{
    for (uint32_t c = MEM32(object + OBJECT_CLASS); c; c = MEM32(c + SUPER)) if (object_is_named(c, name)) return 1;
    return 0;
}

static uint32_t actor_field(const char *name)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (o && object_is_named(o, name) && MEM32(o + OBJECT_OUTER) && object_is_named(MEM32(o + OBJECT_OUTER), "Actor")) return MEM32(o + PROPERTY_OFFSET);
    }
    hle_fatal("Actor has no %s", name);
    return 0;
}

/* A level without a PlayerStart gets one at the light nearest its middle that has room for a player. */
static void add_missing_start(uint32_t level)
{
    static uint32_t spot;
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4), in = actor_field("XLevel"), location = actor_field("Location");
    const uint32_t flags = MEM32(START_CLASS + CLASS_DEFAULTS) + actor_field("bStatic");
    uint32_t args[13] = { START_CLASS, [11] = 1 };       /* class, name, owner, instigator, place, rotation, template, even if it touches something, remote */
    float nearest = 0.0f;
    int found = 0;
    if (!spot) spot = hle_va(hle_heap_alloc(12, 1));
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (!o || !is_a(o, "Actor") || MEM32(o + in) != level) continue;
        if (is_a(o, "PlayerStart")) return;
        const float x = MEMF(o + location), y = MEMF(o + location + 4), away = x * x + y * y;
        if (!is_a(o, "Light") || (found && away >= nearest)) continue;
        const uint32_t size[6] = { WIDE, WIDE, HIGH, spot, 0, 0 };
        memcpy(hle_ptr(spot), hle_ptr(o + location), 12);
        if (call_method(level, FIND_SPOT, 6, size)) found = 1, nearest = away, memcpy(args + 4, hle_ptr(spot), 12);
    }
    if (!found) return;
    const uint32_t was = MEM32(flags);
    MEM32(flags) = was & ~(uint32_t)(STATIC | NO_DELETE);          /* a running level makes nothing of such a class */
    call_method(level, SPAWN_ACTOR, 13, args);
    MEM32(flags) = was;
    fprintf(stderr, "[fix] this map has no starting place: starting at %.0f, %.0f, %.0f\n", (double)MEMF(spot), (double)MEMF(spot + 4), (double)MEMF(spot + 8));
}

/* A map saved without the editor's last build step has walls but no zones, and all of it counts as solid: every open space becomes zone 1. */
static void add_missing_zones(uint32_t level)
{
    const uint32_t model = MEM32(level + LEVEL_MODEL), nodes = MEM32(model + MODEL_NODES), count = MEM32(model + MODEL_NODES + 4);
    if (!count || MEM32(model + MODEL_ZONES)) return;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t node = nodes + 64 * i;
        const int wall = MEM8(node + NODE_CORNERS) && !(MEM8(node + NODE_FLAGS) & NOT_SOLID);
        MEM32(node + NODE_ZONES_BELOW) |= 1u << 1;
        MEM8(node + NODE_ZONE) = !wall, MEM8(node + NODE_ZONE + 1) = 1;
    }
    MEM32(model + MODEL_ZONES) = 2;
}

static void spawn_player(void)                 /* (player, role, address, error) */
{
    const uint32_t level = g_ecx, eax = g_eax, edx = g_edx;
    if (g_fix_maps) add_missing_zones(level), add_missing_start(level);
    g_ecx = level, g_eax = eax, g_edx = edx;
    recomp_lookup(SPAWN_PLAYER)();
}

/* Autoplay.unr holds four cameras of the editor and nothing else: the title level opens instead. */
static void load_map(void)                     /* (address, pending level, travel info, error) */
{
    static const char empty[] = "autoplay", title[] = "JJ3Splash.unr";
    static uint32_t name;
    const uint32_t map = A32(0) + ADDRESS_MAP, text = MEM32(map), length = MEM32(map + 4), room = MEM32(map + 8);
    uint32_t n = 0;
    while (g_fix_maps && n < length && n < sizeof empty - 1 && (MEM16(text + 2 * n) | 32) == empty[n]) n++;
    if (n < sizeof empty - 1 || (MEM16(text + 2 * n) && MEM16(text + 2 * n) != '.')) { recomp_lookup(LOAD_MAP)(); return; }
    fprintf(stderr, "[fix] Autoplay is an empty map: the title level opens instead\n");
    if (!name) name = hle_va(hle_heap_alloc(2 * sizeof title, 1));
    for (uint32_t k = 0; k < sizeof title; k++) MEM16(name + 2 * k) = (uint8_t)title[k];
    MEM32(map) = name, MEM32(map + 4) = MEM32(map + 8) = sizeof title;
    recomp_lookup(LOAD_MAP)();
    MEM32(map) = text, MEM32(map + 4) = length, MEM32(map + 8) = room;
}

recomp_func_t maps_replaces(uint32_t va) { return va == ADD_SURFACE ? add_surface : va == DRAW_VIEW ? draw_view : va == LOAD_MAP ? load_map : va == SPAWN_PLAYER ? spawn_player : NULL; }
