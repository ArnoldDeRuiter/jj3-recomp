/* Corrections of the original's own bugs, each behind its own option and off unless asked for: comparisons run without them. */
#include "machine.h"
#include <stdio.h>
#include <string.h>

/* Core's tables (its exports GObjObjects and FName::Names) and the fields of Unreal 400's objects that are read here. */
enum { OBJECTS = 0x1029BC80, NAMES = 0x10293848, OBJECT_NAME = 0x20, OBJECT_CLASS = 0x24, NAME_TEXT = 12, CLASS_DEFAULTS = 0x4D4, ACTOR_LIFE_SPAN = 0x44 };
#define LOOK_EVERY_US 1000000u
#define SPLASH_SECONDS 1.0f

static int is_named(uint32_t object, const char *name)
{
    const uint32_t entry = MEM32(MEM32(NAMES) + 4 * MEM32(object + OBJECT_NAME));
    if (!entry) return 0;
    for (uint32_t i = 0;; i++) {
        if (MEM16(entry + NAME_TEXT + 2 * i) != (uint8_t)name[i]) return 0;
        if (!name[i]) return 1;
    }
}

static int live_forever(uint32_t actor)
{
    if (MEMF(actor + ACTOR_LIFE_SPAN) != 0.0f) return 0;
    MEMF(actor + ACTOR_LIFE_SPAN) = SPLASH_SECONDS;
    return 1;
}

/* JazzWaterSplash never destroys itself (decisions §14): its class gets a life span, and so do splashes already there, as in a saved game. */
static void fix_splashes(void)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    uint32_t splash = 0;
    for (uint32_t i = 0; i < count && !splash; i++) {
        const uint32_t o = MEM32(objects + 4 * i), class = o ? MEM32(o + OBJECT_CLASS) : 0;
        if (class && is_named(o, "JazzWaterSplash") && is_named(class, "Class")) splash = o;
    }
    if (!splash || MEM32(splash + CLASS_DEFAULTS + 4) < ACTOR_LIFE_SPAN + 4) return;
    if (live_forever(MEM32(splash + CLASS_DEFAULTS)) && g_config.verbose) fprintf(stderr, "[fix] water splashes now last %g s\n", (double)SPLASH_SECONDS);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (o && MEM32(o + OBJECT_CLASS) == splash) live_forever(o);
    }
}

/* Looks again every second: a level change can throw the class away and load it anew. */
void fixes_frame(void)
{
    static uint64_t next;
    if (!g_config.fix_splashes || g_now < next) return;
    next = g_now + LOOK_EVERY_US;
    fix_splashes();
}
