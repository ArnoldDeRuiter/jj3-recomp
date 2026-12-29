/* Starts a lifted 32-bit Windows game from the player's own copy. */
#define SDL_MAIN_HANDLED
#if defined(TARGET_WEBOS) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "machine.h"
#include "panel.h"
#include "fixes.h"
#include "pad.h"
#include "files.h"
#include "gles.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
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
#ifdef TARGET_WEBOS
#include <glob.h>
#include "webos_usb.h"
#endif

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
                    "  --opengl       draw with Unreal's OpenGL renderer on the graphics card, not its software one\n"
                    "  --opengles     the same through OpenGL ES 2.0, as on the Raspberry Pi, the TV, the Switch and in the browser\n"
                    "  --fix-splashes water splashes go away after a second; the original keeps them all and gets slower\n"
                    "                 fixes.ini in the save folder can turn both on for every start, and the music fix off\n"
                    "  --no-fixes     leave fixes.ini alone and correct nothing the other options do not ask for\n"
                    "  --args TEXT    the game's own command line, such as a map: --args jvillage.unr\n", PROGRAM_ID);
    exit(2);
}

static void shown(void)
{
    if (hle_dd_flipping()) clock_flip();
    if (g_show) g_show();
    if (hle_dd_flipping()) script_frame();
}

static void ini_set(const char *section, const char *key, const char *value);

_Noreturn void machine_exit(int code)
{
    char volume[16];
    if (g_keep_volume >= 0) snprintf(volume, sizeof volume, "%d", g_keep_volume), ini_set("Galaxy.GalaxyAudioSubsystem", "MusicVolume", volume);
    sound_run(g_now);
    sound_end();
    fprintf(stderr, "exit %d at %.3f s\n", code, (double)g_now / 1e6);
    fflush(NULL);
#ifdef __EMSCRIPTEN__
    emscripten_force_exit(code);               /* from the game's worker, _exit would leave the page waiting */
#endif
    _exit(code);
}

static const char *absolute(const char *path)
{
    char *full = realpath(path, NULL);
    if (!full) { perror(path); exit(2); }
    return full;
}

static void ini_path(char out[1100], const char *folder) { snprintf(out, 1100, "%s/System/JAZZ3D.ini", folder); }

/* The game reads and writes its settings in the save folder, which starts with the copy your game came with. */
static void seed_settings(void)
{
    char from[1100], to[1100], part[4096];
    size_t n;
    snprintf(to, sizeof to, "%s/System", g_config.save_dir);
    mkdir(to, 0777);
    ini_path(from, g_config.game_dir), ini_path(to, g_config.save_dir);
    if (!access(to, F_OK)) return;
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    while (out && (n = fread(part, 1, sizeof part, in))) fwrite(part, 1, n, out);
    if (in) fclose(in);
    if (out) fclose(out);
}

static int in_section(const char *line, const char *section)
{
    const size_t n = strlen(section);
    return !strncmp(line + 1, section, n) && line[1 + n] == ']';
}

/* One key of a folder's JAZZ3D.ini; out keeps what it held if there is none. */
static void ini_get(const char *folder, const char *section, const char *key, char out[256])
{
    char path[1100], line[4096];
    const size_t n = strlen(key);
    int inside = 0;
    ini_path(path, folder);
    FILE *in = fopen(path, "rb");
    while (in && fgets(line, sizeof line, in)) {
        if (line[0] == '[') inside = in_section(line, section);
        if (inside && !strncmp(line, key, n) && line[n] == '=') { line[n + 1 + strcspn(line + n + 1, "\r\n")] = 0; snprintf(out, 256, "%.255s", line + n + 1); break; }
    }
    if (in) fclose(in);
}

/* Sets one key of the save folder's JAZZ3D.ini, in its section, keeping the file's line ends. */
static void ini_set(const char *section, const char *key, const char *value)
{
    char path[1100], line[4096];
    ini_path(path, g_config.save_dir);
    FILE *in = fopen(path, "rb");
    if (!in) return;
    size_t size = 0, room = 1 << 16;
    char *text = malloc(room);
    const size_t n = strlen(key);
    int inside = 0;
    while (text && fgets(line, sizeof line, in)) {
        char changed[4200];
        if (line[0] == '[') inside = in_section(line, section);
        if (inside && !strncmp(line, key, n) && line[n] == '=') snprintf(changed, sizeof changed, "%s=%s%s", key, value, strchr(line, '\r') ? "\r\n" : "\n");
        const char *out = inside && !strncmp(line, key, n) && line[n] == '=' ? changed : line;
        const size_t len = strlen(out);
        if (size + len > room && !(text = realloc(text, room = 2 * (size + len)))) break;
        memcpy(text + size, out, len), size += len;
    }
    fclose(in);
    if (text && (in = fopen(path, "wb"))) fwrite(text, 1, size, in), fclose(in);
    free(text);
}

/* The renderer the game picks first: OpenGL if asked for, else what the game's own JAZZ3D.ini names (Direct3D, which falls back to software). */
static void choose_renderer(void)
{
    char device[256] = "D3DDrv.D3DRenderDevice";
    ini_get(g_config.game_dir, "Engine.Engine", "GameRenderDevice", device);
    ini_set("Engine.Engine", "GameRenderDevice", g_config.opengl ? "OpenGLDrv.OpenGLRenderDevice" : device);
}

/* The patch ships its music at volume 0, and the game can save 0 again by itself (decisions §9): it starts at Unreal's default instead. */
static void fix_music(void)
{
    char volume[256] = "";
    ini_get(g_config.save_dir, "Galaxy.GalaxyAudioSubsystem", "MusicVolume", volume);
    if (!g_config.fix_music || strcmp(volume, "0")) return;
    ini_set("Galaxy.GalaxyAudioSubsystem", "MusicVolume", "160");
    fprintf(stderr, "[fix] music volume raised from 0 to 160 in the save folder's JAZZ3D.ini\n");
}

/* Unreal takes "..\\Save\\Save1.usa" for a map called ".." and a place in it; a name with a drive stays whole (decisions §20). */
static void fix_save_path(void)
{
    static const char own[] = "../Save", whole[] = "C:\\Save";
    char path[256] = "";
    ini_get(g_config.save_dir, "Core.System", "SavePath", path);
    if (!strcmp(path, g_fix_saves ? own : whole)) ini_set("Core.System", "SavePath", g_fix_saves ? whole : own);
}

#ifdef TARGET_WEBOS
/* The TV: your copy is in the folder jazz on a USB stick. NULL if there is none. */
static const char *on_stick(const char *name)
{
    static const char *const places[] = { "/tmp/usb/*/*/jazz/", "/tmp/usb/*/jazz/" };
    static char found[1024];
    for (unsigned i = 0; !*found && i < 2 * (sizeof places / sizeof *places); i++) {
        if (i == sizeof places / sizeof *places && !webos_usb_bind()) break;      /* not there: ask for it and look again */
        char pattern[128];
        glob_t g;
        snprintf(pattern, sizeof pattern, "%s%s", places[i % (sizeof places / sizeof *places)], name);
        if (!glob(pattern, 0, NULL, &g) && g.gl_pathc) snprintf(found, sizeof found, "%s", g.gl_pathv[0]);
        globfree(&g);
    }
    return *found ? found : NULL;
}

/* Saves go beside the games, in jazz/saves/NAME. NULL if the stick can't be written to. */
static const char *saves_on_stick(const char *game, const char *name)
{
    static char folder[1100];
    const int length = (int)(strrchr(game, '/') - game);
    snprintf(folder, sizeof folder, "%.*s/saves", length, game);
    mkdir(folder, 0777);
    snprintf(folder, sizeof folder, "%.*s/saves/%s", length, game, name);
    mkdir(folder, 0777);
    return access(folder, W_OK) ? NULL : folder;
}
#endif

int main(int argc, char **argv)
{
#ifdef TARGET_WEBOS
    /* webOS starts an app with its launch parameters, as JSON. */
    if (argc == 2 && argv[1][0] == '{') argc = 1;
#endif
    SDL_SetMainReady();
    static char beside[4096], program[4200], registry[4200];
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        static const struct { const char *name; const char **to; } texts[] = { { "--game", &g_config.game_dir }, { "--save", &g_config.save_dir },
                { "--script", &g_config.script }, { "--shots", &g_config.shot_dir }, { "--audio", &g_config.audio_out }, { "--date", &g_config.date }, { "--time", &g_config.time_of_day }, { "--args", &g_game_args } };
        static const struct { const char *name; int *to, value; } flags[] = { { "--headless", &g_config.window, 0 },
                { "--fullscreen", &g_config.fullscreen, 1 }, { "--verbose", &g_config.verbose, 1 }, { "--realtime", &g_config.realtime, 1 }, { "--trace", &win32hle_trace, 1 }, { "--opengl", &g_config.opengl, 1 }, { "--opengles", &g_gles, 1 }, { "--fix-splashes", &g_config.fix_splashes, 1 }, { "--no-fixes", &g_config.no_fixes, 1 } };
        unsigned k = 0;
        while (k < sizeof texts / sizeof *texts && strcmp(a, texts[k].name)) k++;
        if (k < sizeof texts / sizeof *texts) { if (++i == argc) usage(); *texts[k].to = argv[i]; continue; }
        k = 0;
        while (k < sizeof flags / sizeof *flags && strcmp(a, flags[k].name)) k++;
        if (k < sizeof flags / sizeof *flags) { *flags[k].to = flags[k].value; continue; }
        if (*a == '-' || g_config.game_dir) usage();
        g_config.game_dir = a;
    }
#ifdef TARGET_WEBOS
    if (!g_config.game_dir && (g_config.game_dir = on_stick(PROGRAM_ID)) && !g_config.save_dir) g_config.save_dir = saves_on_stick(g_config.game_dir, PROGRAM_ID);
#endif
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
    if (g_clock_virtual && !g_config.date) g_config.date = "1999-06-15", g_config.time_of_day = g_config.time_of_day ? g_config.time_of_day : "12:00:00";   /* a scripted run is the same every time: Unreal seeds from the date */
    if (g_config.date && clock_set_date(g_config.date, g_config.time_of_day)) usage();
    snprintf(program, sizeof program, "%s/System", g_config.game_dir);
    sound_init();
    script_init();

    if (chdir(program)) { perror(program); return 2; }
    hle_set_drive('c', g_config.game_dir);
    hle_set_drive('z', g_config.game_dir);
    hle_set_overlay(g_config.game_dir, g_config.save_dir);
    g_config.opengl |= g_gles;
    const int asked = g_config.opengl;
    fixes_read();
    if (!g_config.window) g_config.opengl = asked;   /* fixes.ini may ask for OpenGL; --headless has none */
#ifdef ONLY_GLES
    g_gles = g_config.opengl;
#endif
    seed_settings();
    choose_renderer();
    fix_music();
    fix_save_path();
    /* Unreal leaves Running.ini when a run did not end: next time it asks about safe mode in a dialog nobody can see. */
    char running[1100];
    snprintf(running, sizeof running, "%s/System/Running.ini", g_config.save_dir);
    if (!unlink(running)) fprintf(stderr, "[note] the last run did not end cleanly; starting normally, not in safe mode\n");
    snprintf(registry, sizeof registry, "%s/registry.txt", g_config.save_dir);
    hle_reg_load(registry);                  /* the settings the game keeps in the registry, saved on every change */
    if (g_config.opengl) {
        if (!g_config.window) { fprintf(stderr, "%s: --opengl needs a window, so not --headless\n", PROGRAM_ID); return 2; }
        if (g_gles) win32hle_register(gles_shims);
        win32hle_register(opengl_shims);
        win32hle_register(gl_shims);
        opengl_init();
    }
    win32hle_register(panel_shims);
    win32hle_register(colour_shims);
    win32hle_register(control_shims);
    win32hle_register(text_shims);
    win32hle_register(file_shims);
    win32hle_register(module_shims);         /* the first answer to a name wins */
    win32hle_register(virtual_shims);
    win32hle_register(seh_shims);
    win32hle_register(unicode_shims);
    win32hle_register(clock_shims);
    win32hle_register(sound_shims);
    win32hle_register(mouse_shims);
    win32hle_register(pad_shims);
    win32hle_register(windows_shims);
    win32hle_register(gdi_shims);
    recomp_host_init();
    static char line[4400];
    snprintf(line, sizeof line, "%s%s%s", PROGRAM_FILE, g_game_args ? " " : "", g_game_args ? g_game_args : "");
    hle_set_command_line(line);
    hle_on_exit = machine_exit;
    modules_load(program);                   /* a call nobody answers stops the game when it is made */
#ifdef TARGET_WEBOS
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");      /* else the TV leaves the program on Back */
#endif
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
