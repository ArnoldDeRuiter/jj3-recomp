/* Starts a lifted 32-bit Windows game from the player's own copy. */
#define SDL_MAIN_HANDLED
#include "machine.h"
#include "modules.h"
#include "host.h"
#include "program.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

Config g_config = { .window = 1 };
static void (*g_show)(void);
static const char *g_game_args;                  /* the game's own command line after its name: a map to start in, say */

static void usage(void)
{
    fprintf(stderr, "usage: %s [options] [GAME_DIR]\n"
                    "  GAME_DIR       your copy of " PROGRAM_TITLE "; default: game, beside this program\n"
                    "  --save DIR     where the game writes; it never writes to your copy\n"
                    "  --fullscreen   start full screen (F11 switches)\n"
                    "  --script S     press keys and take pictures at set times, in virtual time: docs/scripts.md\n"
                    "  --realtime     run the script on the real clock\n"
                    "  --date YYYY-MM-DD  --time HH:MM:SS   the clock the game sees; default now, as UTC\n"
                    "  --shots DIR    where those pictures go\n"
                    "  --audio FILE   write what is played, as raw samples\n"
                    "  --headless     no window and no sound\n"
                    "  --verbose      say more on the terminal\n"
                    "  --trace        name every Windows call\n"
                    "  --args TEXT    the game's own command line, such as a map: --args jvillage.unr\n", PROGRAM_ID);
    exit(2);
}

static void shown(void)
{
    if (hle_dd_flipping()) clock_flip();
    if (g_show) g_show();
    if (hle_dd_flipping()) script_frame();
}

_Noreturn void machine_exit(int code)
{
    sound_run(g_now);
    sound_end();
    fprintf(stderr, "exit %d at %.3f s\n", code, (double)g_now / 1e6);
    fflush(NULL);
    _exit(code);
}

static const char *absolute(const char *path)
{
    char *full = realpath(path, NULL);
    if (!full) { perror(path); exit(2); }
    return full;
}

/* The patch ships JAZZ3D.ini with music at volume 0 (its ReadMe lists the volume not saving): the save folder's first copy gets its default, 160. */
static void seed_settings(void)
{
    char from[1100], to[1100], line[4096];
    snprintf(from, sizeof from, "%s/System/JAZZ3D.ini", g_config.game_dir);
    snprintf(to, sizeof to, "%s/System", g_config.save_dir);
    mkdir(to, 0777);
    snprintf(to, sizeof to, "%s/System/JAZZ3D.ini", g_config.save_dir);
    if (!access(to, F_OK)) return;
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    int galaxy = 0, raised = 0;
    while (out && fgets(line, sizeof line, in)) {
        if (line[0] == '[') galaxy = !strncmp(line, "[Galaxy.GalaxyAudioSubsystem]", 29);
        if (galaxy && !strncmp(line, "MusicVolume=0", 13) && (line[13] == '\r' || line[13] == '\n')) { fputs(line[13] == '\r' ? "MusicVolume=160\r\n" : "MusicVolume=160\n", out); raised = 1; continue; }
        fputs(line, out);
    }
    if (in) fclose(in);
    if (out) fclose(out);
    if (raised) fprintf(stderr, "[note] music volume raised from 0 to 160 in the save folder's JAZZ3D.ini\n");
}

int main(int argc, char **argv)
{
    SDL_SetMainReady();
    static char beside[4096], program[4200], registry[4200];
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        static const struct { const char *name; const char **to; } texts[] = { { "--game", &g_config.game_dir }, { "--save", &g_config.save_dir },
                { "--script", &g_config.script }, { "--shots", &g_config.shot_dir }, { "--audio", &g_config.audio_out }, { "--date", &g_config.date }, { "--time", &g_config.time_of_day }, { "--args", &g_game_args } };
        static const struct { const char *name; int *to, value; } flags[] = { { "--headless", &g_config.window, 0 },
                { "--fullscreen", &g_config.fullscreen, 1 }, { "--verbose", &g_config.verbose, 1 }, { "--realtime", &g_config.realtime, 1 }, { "--trace", &win32hle_trace, 1 } };
        unsigned k = 0;
        while (k < sizeof texts / sizeof *texts && strcmp(a, texts[k].name)) k++;
        if (k < sizeof texts / sizeof *texts) { if (++i == argc) usage(); *texts[k].to = argv[i]; continue; }
        k = 0;
        while (k < sizeof flags / sizeof *flags && strcmp(a, flags[k].name)) k++;
        if (k < sizeof flags / sizeof *flags) { *flags[k].to = flags[k].value; continue; }
        if (*a == '-' || g_config.game_dir) usage();
        g_config.game_dir = a;
    }
    if (!g_config.game_dir) {
        char *base = SDL_GetBasePath();
        snprintf(beside, sizeof beside, "%sgame", base ? base : "");
        SDL_free(base);
        g_config.game_dir = beside;
    }
    if (!g_config.save_dir) g_config.save_dir = SDL_GetPrefPath("jazz-recompiled", PROGRAM_ID);
    if (!g_config.save_dir) { fprintf(stderr, "%s: no folder for saves: %s\n", PROGRAM_ID, SDL_GetError()); return 2; }
    mkdir(g_config.save_dir, 0777);
    g_config.game_dir = absolute(g_config.game_dir), g_config.save_dir = absolute(g_config.save_dir);
    if (g_config.shot_dir) g_config.shot_dir = absolute(g_config.shot_dir);
    g_clock_virtual = g_config.script && !g_config.realtime;
    g_date_start = (int64_t)time(NULL);
    if (g_config.date && clock_set_date(g_config.date, g_config.time_of_day)) usage();
    snprintf(program, sizeof program, "%s/System", g_config.game_dir);
    sound_init();
    script_init();

    if (chdir(program)) { perror(program); return 2; }
    hle_set_drive('c', g_config.game_dir);
    hle_set_drive('z', g_config.game_dir);
    hle_set_overlay(g_config.game_dir, g_config.save_dir);
    seed_settings();
    /* Unreal leaves Running.ini when a run did not end: next time it asks about safe mode in a dialog nobody can see. */
    char running[1100];
    snprintf(running, sizeof running, "%s/System/Running.ini", g_config.save_dir);
    if (!unlink(running)) fprintf(stderr, "[note] the last run did not end cleanly; starting normally, not in safe mode\n");
    snprintf(registry, sizeof registry, "%s/registry.txt", g_config.save_dir);
    hle_reg_load(registry);                  /* the settings the game keeps in the registry, saved on every change */
    win32hle_register(module_shims);         /* the first answer to a name wins */
    win32hle_register(seh_shims);
    win32hle_register(unicode_shims);
    win32hle_register(clock_shims);
    win32hle_register(sound_shims);
    win32hle_register(windows_shims);
    win32hle_register(gdi_shims);
    recomp_host_init();
    static char line[4400];
    snprintf(line, sizeof line, "%s%s%s", PROGRAM_FILE, g_game_args ? " " : "", g_game_args ? g_game_args : "");
    hle_set_command_line(line);
    hle_on_exit = machine_exit;
    modules_load(program);                   /* a call nobody answers stops the game when it is made */
    if (hle_screen_open(PROGRAM_TITLE, g_config.fullscreen, !g_config.window)) return 1;
    windows_screen_opened();
    g_show = hle_dd_primary_hook;
    hle_dd_primary_hook = shown;
    clock_init();
    mach_enter();
    modules_attach(PROGRAM_FILE);            /* the DllMains of what the program imports, as Windows runs them before it */
    mach_leave();
    machine_exit((int)hle_call_guest(modules_entry(), 0, NULL));
}
