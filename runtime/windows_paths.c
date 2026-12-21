/* On a Windows host pcrecomp's overlay never applies: it takes only paths that start with '/', and these start with a drive.
   Linked with --wrap, these put every write under the game's folder into the save folder, and let reads find that copy first. */
#include "machine.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <direct.h>

int __real_hle_host_path(const char *guest, char *out, size_t n);
int __real_hle_host_path_for_write(const char *guest, char *out, size_t n, int keep);

static char g_game[1024], g_save[1024];

static void slashes(char *path) { for (char *c = path; *c; c++) if (*c == '\\') *c = '/'; }

/* The save folder's path for a host path under the game's folder, or 0. */
static int in_save(const char *host, char *out, size_t n)
{
    if (!g_game[0]) {
        if (!_fullpath(g_game, g_config.game_dir, sizeof g_game) || !_fullpath(g_save, g_config.save_dir, sizeof g_save)) return 0;
        slashes(g_game), slashes(g_save);
    }
    char full[1024];
    if (!_fullpath(full, host, sizeof full)) return 0;
    slashes(full);
    const size_t l = strlen(g_game);
    if (_strnicmp(full, g_game, l) || (full[l] && full[l] != '/') || !_strnicmp(full, g_save, strlen(g_save))) return 0;
    return snprintf(out, n, "%s%s", g_save, full + l) < (int)n;
}

int __wrap_hle_host_path(const char *guest, char *out, size_t n)
{
    const int exists = __real_hle_host_path(guest, out, n);
    char copy[1024];
    struct stat st;
    if (in_save(out, copy, sizeof copy) && !stat(copy, &st) && !S_ISDIR(st.st_mode)) { snprintf(out, n, "%s", copy); return 1; }
    return exists;
}

int __wrap_hle_host_path_for_write(const char *guest, char *out, size_t n, int keep)
{
    const int exists = __wrap_hle_host_path(guest, out, n);
    char copy[1024];
    if (!in_save(out, copy, sizeof copy)) return exists;
    for (char *s = copy + strlen(g_save); *s && (s = strchr(s + 1, '/')); ) { *s = 0; _mkdir(copy); *s = '/'; }   /* its folders */
    if (keep && exists) {
        FILE *in = fopen(out, "rb"), *to = in ? fopen(copy, "wb") : NULL;
        char buf[65536];
        size_t r;
        while (to && (r = fread(buf, 1, sizeof buf, in)) > 0) fwrite(buf, 1, r, to);
        if (in) fclose(in);
        if (to) fclose(to);
    }
    hle_path_changed();
    snprintf(out, n, "%s", copy);
    return keep && exists;
}
