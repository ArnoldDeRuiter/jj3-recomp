/* Corrections of the original, each with its own switch in the save folder's fixes.ini; scripted runs never read that file. */
#include "machine.h"
#include <stdio.h>
#include <string.h>

/* Core's tables (its exports GObjObjects and FName::Names) and the fields of Unreal 400's objects that are read here. */
enum { OBJECTS = 0x1029BC80, NAMES = 0x10293848, OBJECT_OUTER = 0x18, OBJECT_NAME = 0x20, OBJECT_CLASS = 0x24, NAME_TEXT = 12, CLASS_DEFAULTS = 0x4D4, ACTOR_LIFE_SPAN = 0x44, CLIENT_BRIGHTNESS = 0x6C,
       SUPER = 0x28, PROPERTY_OFFSET = 0x48, LEVEL_PAUSER_LENGTH = 0x3D0 };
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

/* SoftDrv multiplies lit surfaces by this for the Brightness setting, measured at eleven settings (decisions §11). */
float fixes_light(void)
{
    static uint32_t client;
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t i = 0; i < count && !client; i++) {
        const uint32_t o = MEM32(objects + 4 * i), class = o ? MEM32(o + OBJECT_CLASS) : 0;
        if (class && is_named(class, "WindowsClient")) client = o;
    }
    const float set = client ? MEMF(client + CLIENT_BRIGHTNESS) : 0.5f;
    return (1.0f + 2.0f * (set >= 0.0f && set <= 1.0f ? set : 0.5f)) / 1.5f;
}

/* A menu pauses the game, and the script for that writes half the music volume into JAZZ3D.ini until the menu closes (decisions §9).
   The player's own volume if the game is paused now, else -1. */
int fixes_paused_volume(void)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    uint32_t property = 0, player = 0;
    int paused = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i), class = o ? MEM32(o + OBJECT_CLASS) : 0;
        if (!class) continue;
        if (is_named(class, "LevelInfo")) paused |= MEM32(o + LEVEL_PAUSER_LENGTH) > 1;
        if (is_named(o, "MusicVolume") && MEM32(o + OBJECT_OUTER) && is_named(MEM32(o + OBJECT_OUTER), "JazzPlayer")) property = o;
        for (uint32_t c = class; c && !player; c = MEM32(c + SUPER)) if (is_named(c, "JazzPlayer")) player = o;
    }
    if (!g_config.fix_music || !paused || !property || !player) return -1;
    const float volume = MEMF(player + MEM32(property + PROPERTY_OFFSET));
    return volume >= 1.0f && volume <= 255.0f ? (int)volume : -1;
}

static const struct { const char *name; int *to, on; const char *about; } switches[] = {
    { "MusicVolume", &g_config.fix_music, 1,
      "; Music at volume 0 starts at 160. The patch ships it at 0, and the game can save 0 again by itself.\n"
      "; Turn this off if you want no music: with it on, a volume of 0 lasts until the next start.\n" },
    { "WaterSplashes", &g_config.fix_splashes, 0,
      "; Water splashes go away after a second. The original keeps every one, so a level gets slower the longer it runs.\n" },
    { "OpenGL", &g_config.opengl, 0,
      "; Draw with the graphics card: smoother and faster. Ubuntu and Windows only.\n" },
    { "OpenGLBrightness", &g_config.fix_brightness, 1,
      "; The Brightness setting in the options works with OpenGL as it does without. The original's OpenGL ignores it and is darker.\n" } };
enum { SWITCHES = sizeof switches / sizeof *switches };

static int word_is(const char *a, const char *b)
{
    while (*a && *b && (*a | 32) == (*b | 32)) a++, b++;
    return !*a && !*b;
}

/* An option on the command line turns a fix on whatever the file says. A switch the file lacks is added to it with its default. */
void fixes_read(void)
{
    char path[1100], line[512], name[64], value[64];
    int seen[SWITCHES] = { 0 };
    if (g_config.no_fixes) return;
    if (g_clock_virtual) { g_config.fix_music = g_config.fix_brightness = 1; return; }
    snprintf(path, sizeof path, "%s/fixes.ini", g_config.save_dir);
    FILE *f = fopen(path, "r");
    const int fresh = !f;
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, " %63[A-Za-z] = %63[A-Za-z0-9]", name, value) != 2) continue;
        int k = 0;
        while (k < SWITCHES && !word_is(name, switches[k].name)) k++;
        if (k == SWITCHES) { fprintf(stderr, "[fix] fixes.ini: there is no fix called %s\n", name); continue; }
        const int on = word_is(value, "on"), off = word_is(value, "off");
        if (!on && !off) fprintf(stderr, "[fix] fixes.ini: %s is %s, not on or off; using %s\n", switches[k].name, value, switches[k].on ? "on" : "off");
        seen[k] = 1;
        *switches[k].to |= on || (!off && switches[k].on);
    }
    if (f) fclose(f);
    f = NULL;
    for (int k = 0; k < SWITCHES; k++) {
        if (seen[k]) continue;
        *switches[k].to |= switches[k].on;
        if (!f && !(f = fopen(path, "a"))) { perror(path); return; }
        if (fresh && !k) fputs("; Changes to the original game, on or off, read at each start.\n", f);
        fprintf(f, "\n%s%s=%s\n", switches[k].about, switches[k].name, switches[k].on ? "on" : "off");
    }
    if (f) fclose(f);
}
