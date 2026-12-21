/* The guest's 4 GB as one heap block on the Switch: pcrecomp places "anywhere" reservations from 256 MB up, below hle_vm_any_hi. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "sys/mman.h"
#include <time.h>

#define GUEST_BYTES 0x14000000u          /* 320 MB: the images low, 64 MB for the game's own reservations */
extern uint32_t hle_vm_any_hi;
static uint8_t *g_block;

static int inside(const void *addr, size_t len)
{
    return g_block && (const uint8_t *)addr >= g_block && (size_t)((const uint8_t *)addr - g_block) + len <= GUEST_BYTES;
}

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
    (void)prot;
    if (!(flags & MAP_FIXED)) {          /* the reservation of the whole span */
        if (g_block || addr) return MAP_FAILED;
        g_block = aligned_alloc(0x10000, GUEST_BYTES);
        if (!g_block) { fprintf(stderr, "[switch] no %u MB for the game: start it from a game, not the album\n", GUEST_BYTES >> 20); return MAP_FAILED; }
        memset(g_block, 0, GUEST_BYTES);
        hle_vm_any_hi = GUEST_BYTES;
        return g_block;
    }
    if (!inside(addr, len)) return MAP_FAILED;
    memset(addr, 0, len);
    if (fd >= 0) {                       /* a file view: a copy, as on Windows hosts */
        if (lseek(fd, off, SEEK_SET) < 0) return MAP_FAILED;
        for (size_t done = 0; done < len;) {
            ssize_t got = read(fd, (uint8_t *)addr + done, len - done);
            if (got <= 0) break;
            done += (size_t)got;
        }
    }
    return addr;
}

int munmap(void *addr, size_t len) { if (inside(addr, len)) memset(addr, 0, len); return 0; }
int mprotect(void *addr, size_t len, int prot) { (void)addr, (void)len, (void)prot; return 0; }
int madvise(void *addr, size_t len, int advice) { if (advice == MADV_DONTNEED && inside(addr, len)) memset(addr, 0, len); return 0; }

/* struct tm in UTC to seconds since 1970, which newlib lacks. */
time_t timegm(struct tm *tm)
{
    int64_t y = tm->tm_year + 1900LL, m = tm->tm_mon + 1;
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + tm->tm_mday - 1;
    const int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return (time_t)(days * 86400 + tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec);
}

int getpagesize(void) { return 0x1000; }

/* d3d_raster asks how many cores to draw with: a game gets three of the Switch's four. */
long sysconf(int name) { (void)name; return 3; }

/* SetFileTime: the Switch's file system keeps no times a game can set. */
int futimens(int fd, const struct timespec times[2]) { (void)fd, (void)times; return 0; }
