/* pcrecomp reads and writes through the save folder, but moved and deleted files in the player's own copy of the game: a saved game went there. */
#include "files.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { NOT_FOUND = 2, ACCESS_DENIED = 5, PATH = 1024 };
#define NAME(i) ((const char *)hle_ptr(A32(i)))

/* Where the file is, and whether that is the player's own copy: a write would then go elsewhere. */
static int find(const char *name, char path[PATH], int *own)
{
    char write[PATH];
    const int there = hle_host_path(name, path, PATH);
    hle_host_path_for_write(name, write, PATH, 0);
    *own = strcmp(path, write) != 0;
    return there;
}

static int copy(const char *from, const char *to)
{
    char part[65536];
    size_t n;
    int good = 1;
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    while (out && (n = fread(part, 1, sizeof part, in))) good &= fwrite(part, 1, n, out) == n;
    good &= out && !ferror(in);
    if (in) fclose(in);
    return out && !fclose(out) && good;
}

static uint32_t fail(uint32_t error) { hle_set_last_error(error); return 0; }

static uint32_t delete_file(const char *name)
{
    char path[PATH];
    int own;
    if (!find(name, path, &own)) return fail(NOT_FOUND);
    if (own) { fprintf(stderr, "[note] %s stays: it is in your copy of the game\n", name); return 1; }      /* the game replaces a file this way, and what it writes next is found first */
    if (unlink(path)) return fail(errno == ENOENT ? NOT_FOUND : ACCESS_DENIED);
    hle_path_changed();
    return 1;
}

static uint32_t move_file(const char *name, const char *to)
{
    char from[PATH], path[PATH];
    int own;
    if (!find(name, from, &own)) return fail(NOT_FOUND);
    hle_host_path_for_write(to, path, sizeof path, 0);
    if (own ? !copy(from, path) : rename(from, path)) return fail(ACCESS_DENIED);
    hle_path_changed();
    return 1;
}

static void f_DeleteFileA(void) { const uint32_t r = delete_file(NAME(0)); RET(r, 1); }
static void f_MoveFileA(void) { const uint32_t r = move_file(NAME(0), NAME(1)); RET(r, 2); }

const win32hle_shim file_shims[] = { { "DeleteFileA", f_DeleteFileA }, { "MoveFileA", f_MoveFileA }, { NULL, NULL } };
