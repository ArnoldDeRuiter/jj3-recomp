/* Corrections of the original, each with its own switch in the save folder's fixes.ini; scripted runs never read that file. */
#include "machine.h"
#include "fixes.h"
#include <stdio.h>
#include <string.h>

enum { NAMES = 0x10293848, NAME_TEXT = 12, ACTOR_LIFE_SPAN = 0x44, CLIENT_BRIGHTNESS = 0x6C,             /* Core's FName::Names, and fields */
       SAVE_GAME = 0x1030336E, LEVEL_TICK = 0x103010F5, LEVEL_SPAWNED = 0x104, LEVEL_PAUSER_LENGTH = 0x3D0 };
#define LOOK_EVERY_US 1000000u
#define SPLASH_SECONDS 1.0f

int object_is_named(uint32_t object, const char *name)
{
    const uint32_t entry = MEM32(MEM32(NAMES) + 4 * MEM32(object + OBJECT_NAME));
    if (!entry) return 0;
    for (uint32_t i = 0;; i++) {
        if (MEM16(entry + NAME_TEXT + 2 * i) != (uint8_t)name[i]) return 0;
        if (!name[i]) return 1;
    }
}

static int change_life(uint32_t actor, float from, float to)
{
    if (MEMF(actor + ACTOR_LIFE_SPAN) != from) return 0;
    MEMF(actor + ACTOR_LIFE_SPAN) = to;
    return 1;
}

/* JazzWaterSplash never destroys itself (decisions §14): its class gets a life span, and so do splashes already there, as in a saved game.
   Switched off again, only new splashes are the original's. */
static void fix_splashes(int on)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    uint32_t splash = 0;
    for (uint32_t i = 0; i < count && !splash; i++) {
        const uint32_t o = MEM32(objects + 4 * i), class = o ? MEM32(o + OBJECT_CLASS) : 0;
        if (class && object_is_named(o, "JazzWaterSplash") && object_is_named(class, "Class")) splash = o;
    }
    if (!splash || MEM32(splash + CLASS_DEFAULTS + 4) < ACTOR_LIFE_SPAN + 4) return;
    if (!on) { change_life(MEM32(splash + CLASS_DEFAULTS), SPLASH_SECONDS, 0.0f); return; }
    if (change_life(MEM32(splash + CLASS_DEFAULTS), 0.0f, SPLASH_SECONDS) && g_config.verbose) fprintf(stderr, "[fix] water splashes now last %g s\n", (double)SPLASH_SECONDS);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (o && MEM32(o + OBJECT_CLASS) == splash) change_life(o, 0.0f, SPLASH_SECONDS);
    }
}

/* Saving collects garbage in the middle of a level's tick, and the level's list of actors new in that tick, { actor, next }, keeps those that are gone (decisions §20). */
static void drop_dead_actors(uint32_t level)
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t at = level + LEVEL_SPAWNED; MEM32(at);) {
        const uint32_t link = MEM32(at), actor = MEM32(link);
        uint32_t i = 0;
        while (i < count && MEM32(objects + 4 * i) != actor) i++;
        if (i < count) at = link + 4; else MEM32(at) = MEM32(link + 4);
    }
}

int g_fix_saves;
static uint32_t g_ticking;                     /* the level whose tick runs; at other times its list is only a leftover, as for a quick save from the keyboard */
static void level_tick(void)                   /* ULevel::Tick(type, seconds) */
{
    const uint32_t level = g_ticking = g_ecx;
    recomp_lookup(LEVEL_TICK)();
    g_ticking = 0;
    extras_tick(level);
}

static void save_game(void)                    /* UGameEngine::SaveGame(slot) */
{
    recomp_lookup(SAVE_GAME)();
    if (g_fix_saves && g_ticking) drop_dead_actors(g_ticking);
}
recomp_func_t fixes_replaces(uint32_t va) { return va == SAVE_GAME ? save_game : va == LEVEL_TICK ? level_tick : maps_replaces(va); }

/* Looks again every second: a level change can throw the class away and load it anew. */
void fixes_frame(void)
{
    static uint64_t next;
    static int was_on;
    if (g_config.fix_splashes == was_on && (!was_on || g_now < next)) return;
    next = g_now + LOOK_EVERY_US, was_on = g_config.fix_splashes;
    fix_splashes(was_on);
}

/* SoftDrv multiplies lit surfaces by this for the Brightness setting, measured at eleven settings (decisions §11). */
float fixes_light(void)
{
    static uint32_t client;
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t i = 0; i < count && !client; i++) {
        const uint32_t o = MEM32(objects + 4 * i), class = o ? MEM32(o + OBJECT_CLASS) : 0;
        if (class && object_is_named(class, "WindowsClient")) client = o;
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
        if (object_is_named(class, "LevelInfo")) paused |= MEM32(o + LEVEL_PAUSER_LENGTH) > 1;
        if (object_is_named(o, "MusicVolume") && MEM32(o + OBJECT_OUTER) && object_is_named(MEM32(o + OBJECT_OUTER), "JazzPlayer")) property = o;
        for (uint32_t c = class; c && !player; c = MEM32(c + SUPER)) if (object_is_named(c, "JazzPlayer")) player = o;
    }
    if (!g_config.fix_music || !paused || !property || !player) return -1;
    const float volume = MEMF(player + MEM32(property + PROPERTY_OFFSET));
    return volume >= 1.0f && volume <= 255.0f ? (int)volume : -1;
}

#ifdef TARGET_WEBOS
enum { SLOW_PROCESSOR = 1, REMOTE = 1 };      /* a TV's can't keep up with the software renderer, and its remote has no W, A, S and D */
#else
enum { SLOW_PROCESSOR = 0, REMOTE = 0 };
#endif

const Fix fixes[] = {
    { "MusicVolume", &g_config.fix_music, 1, 1, "Music volume", { "Music at volume 0 starts at 160.", "Turn this off if you want no music." },
      "; Music at volume 0 starts at 160. The patch ships it at 0, and the game can save 0 again by itself.\n"
      "; Turn this off if you want no music: with it on, a volume of 0 lasts until the next start.\n" },
    { "SaveGames", &g_fix_saves, 1, 1, "Saved games", { "Saving no longer ends the game, and", "loading works." },
      "; Saving no longer ends the game, and saved games can be loaded. In the original neither works.\n" },
    { "BrokenMaps", &g_fix_maps, 1, 0, "Broken maps", { "Maps without a starting place start, and", "one with too much in view does not crash." },
      "; Maps without a starting place for the player can be played, and one with too much in view no longer crashes.\n" },
    { "WaterSplashes", &g_config.fix_splashes, SLOW_PROCESSOR, 0, "Short water splashes", { "Splashes go away after a second. Without", "this a level gets slower and slower." },
      "; Water splashes go away after a second. The original keeps every one, so a level gets slower the longer it runs.\n" },
    { "OpenGL", &g_config.opengl, SLOW_PROCESSOR, 1, "OpenGL", { "Draw with the graphics card: smoother and", "faster." },
      "; Draw with the graphics card: smoother and faster.\n" },
    { "OpenGLBrightness", &g_config.fix_brightness, 1, 0, "OpenGL brightness", { "The Brightness setting works with OpenGL.", "Without this OpenGL is darker." },
      "; The Brightness setting in the options works with OpenGL as it does without. The original's OpenGL ignores it and is darker.\n" },
    { "ArrowsWalk", &g_arrows_walk, REMOTE, 0, "Arrows walk", { "The arrows walk and Enter (OK) shoots.", "Without this the arrows turn and look." },
      "; In play the arrow keys walk and Enter (OK on a TV remote) shoots. Without this the arrows turn and look, and W, A, S and D walk.\n" } };
enum { SWITCHES = sizeof fixes / sizeof *fixes };
const int fixes_count = SWITCHES;
static int g_next_start[SWITCHES];             /* what fixes.ini says, for the switches read only at the start */

int fix_is_on(int k) { return fixes[k].restart ? g_next_start[k] : *fixes[k].to; }

static void ini_path(char *path, size_t size) { snprintf(path, size, "%s/fixes.ini", g_config.save_dir); }

static int word_is(const char *a, const char *b)
{
    while (*a && *b && (*a | 32) == (*b | 32)) a++, b++;
    return !*a && !*b;
}

/* Changes the word after "Name=" on every line of that name, and nothing else in the file. */
static void ini_write(const Fix *fix, int on)
{
    char path[1100], text[16384], name[64], value[64];
    ini_path(path, sizeof path);
    FILE *f = fopen(path, "rb");
    const size_t size = f ? fread(text, 1, sizeof text - 1, f) : 0;
    const int whole = f && feof(f);
    if (f) fclose(f);
    if (!whole) { fprintf(stderr, "[fix] %s cannot be read: %s is changed for this run only\n", path, fix->name); return; }
    text[size] = 0;
    if (!(f = fopen(path, "wb"))) { perror(path); return; }
    int found = 0;
    for (const char *line = text; *line;) {
        const size_t all = strcspn(line, "\n") + (strchr(line, '\n') != NULL);
        const size_t lead = strspn(line, " \t");
        int from = 0, to = 0;
        const int words = sscanf(line + lead, "%63[A-Za-z] = %n%63[A-Za-z0-9]%n", name, &from, value, &to);
        if (words == 2 && lead + (size_t)to <= all && word_is(name, fix->name)) {
            fwrite(line, 1, lead + (size_t)from, f), fputs(on ? "on" : "off", f), fwrite(line + lead + to, 1, all - lead - (size_t)to, f);
            found = 1;
        } else fwrite(line, 1, all, f);
        line += all;
    }
    if (!found) fprintf(f, "\n%s%s=%s\n", fix->about, fix->name, on ? "on" : "off");
    if (fclose(f)) perror(path);
}

void fix_switch(int k)
{
    const int on = !fix_is_on(k);
    if (fixes[k].restart) g_next_start[k] = on; else *fixes[k].to = on;
    if (fixes[k].to == &g_config.fix_brightness) opengl_brightness();
    if (!g_clock_virtual) ini_write(&fixes[k], on);
    fprintf(stderr, "[fix] %s is %s%s\n", fixes[k].name, on ? "on" : "off", fixes[k].restart ? " from the next start" : "");
}

/* An option on the command line turns a fix on whatever the file says. A switch the file lacks is added to it with its default. */
void fixes_read(void)
{
    char path[1100], line[512], name[64], value[64];
    int seen[SWITCHES] = { 0 };
    if (g_config.no_fixes) return;
    if (g_clock_virtual) {                     /* a script plays the same everywhere: short splashes, a TV's default, change what happens */
        for (int k = 0; k < SWITCHES; k++) if (fixes[k].to != &g_config.fix_splashes) g_next_start[k] |= fixes[k].on, *fixes[k].to |= fixes[k].on;
        return;
    }
    ini_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    const int fresh = !f;
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, " %63[A-Za-z] = %63[A-Za-z0-9]", name, value) != 2) continue;
        int k = 0;
        while (k < SWITCHES && !word_is(name, fixes[k].name)) k++;
        if (k == SWITCHES) { fprintf(stderr, "[fix] fixes.ini: there is no fix called %s\n", name); continue; }
        const int on = word_is(value, "on"), off = word_is(value, "off");
        if (!on && !off) fprintf(stderr, "[fix] fixes.ini: %s is %s, not on or off; using %s\n", fixes[k].name, value, fixes[k].on ? "on" : "off");
        seen[k] = 1;
        g_next_start[k] |= on || (!off && fixes[k].on);
        *fixes[k].to |= g_next_start[k];
    }
    if (f) fclose(f);
    f = NULL;
    for (int k = 0; k < SWITCHES; k++) {
        if (seen[k]) continue;
        g_next_start[k] = fixes[k].on;
        *fixes[k].to |= fixes[k].on;
        if (!f && !(f = fopen(path, "a"))) { perror(path); return; }
        if (fresh && !k) fputs("; Changes to the original game, on or off, read at each start.\n", f);
        fprintf(f, "\n%s%s=%s\n", fixes[k].about, fixes[k].name, fixes[k].on ? "on" : "off");
    }
    if (f) fclose(f);
}
