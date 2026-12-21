/* VirtualAlloc, VirtualFree and VirtualQuery over a table that grows: Unreal's allocator holds more reservations than pcrecomp's 1024. */
#include "machine.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define MEM_COMMIT 0x1000u
#define MEM_DECOMMIT 0x4000u
#define MEM_RELEASE 0x8000u
#define ERROR_NOT_ENOUGH_MEMORY 8u
#define ERROR_INVALID_PARAMETER 87u

typedef struct { uint32_t base, size; } Region;
static Region *g_regions;          /* sorted by base */
static size_t g_count, g_room;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* The index of the region holding a, or -1; with the lock held. */
static long find(uint32_t a)
{
    size_t lo = 0, hi = g_count;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (g_regions[mid].base <= a) lo = mid + 1; else hi = mid;
    }
    return lo && a - g_regions[lo - 1].base < g_regions[lo - 1].size ? (long)lo - 1 : -1;
}

static void add(uint32_t base, uint32_t size)
{
    if (g_count == g_room) {
        g_room = g_room ? g_room * 2 : 1024;
        g_regions = realloc(g_regions, g_room * sizeof *g_regions);
        if (!g_regions) hle_fatal("VirtualAlloc: out of host memory for %zu regions", g_room);
    }
    size_t at = 0;
    while (at < g_count && g_regions[at].base < base) at++;
    memmove(g_regions + at + 1, g_regions + at, (g_count - at) * sizeof *g_regions);
    g_regions[at] = (Region){ base, size };
    g_count++;
}

static void v_VirtualAlloc(void)                 /* (addr, size, type, protect) */
{
    const uint32_t addr = A32(0), size = (A32(1) + 0xFFFu) & ~0xFFFu;
    pthread_mutex_lock(&g_lock);
    if (addr && find(addr) >= 0) { pthread_mutex_unlock(&g_lock); RET(addr & ~0xFFFu, 4); }   /* commit inside a reservation */
    if (!size) { pthread_mutex_unlock(&g_lock); hle_set_last_error(ERROR_INVALID_PARAMETER); RET(0, 4); }
    const uint32_t p = hle_vm_reserve(addr, size);
    if (p) add(p, size);
    pthread_mutex_unlock(&g_lock);
    if (!p) { hle_set_last_error(ERROR_NOT_ENOUGH_MEMORY); RET(0, 4); }
    RET(p, 4);
}

static void v_VirtualFree(void)                  /* (addr, size, type) */
{
    const uint32_t addr = A32(0), size = A32(1), type = A32(2);
    pthread_mutex_lock(&g_lock);
    const long i = find(addr);
    if (i < 0) { pthread_mutex_unlock(&g_lock); hle_set_last_error(ERROR_INVALID_PARAMETER); RET(0, 3); }
    const Region r = g_regions[i];
    if (type & MEM_RELEASE) {
        /* as Windows: only a whole reservation, by its base and size 0 */
        if (addr != r.base || size) { pthread_mutex_unlock(&g_lock); hle_set_last_error(ERROR_INVALID_PARAMETER); RET(0, 3); }
        memmove(g_regions + i, g_regions + i + 1, (g_count - (size_t)i - 1) * sizeof *g_regions);
        g_count--;
        pthread_mutex_unlock(&g_lock);
        hle_vm_release(r.base, r.size);
        RET(1, 3);
    }
    pthread_mutex_unlock(&g_lock);
    if (type & MEM_DECOMMIT) {
        const uint32_t a = addr & ~0xFFFu, end = size ? (addr + size + 0xFFFu) & ~0xFFFu : r.base + r.size;
        hle_vm_zero(a, end - a);
    }
    RET(1, 3);
}

static void v_VirtualQuery(void)                 /* (addr, &MEMORY_BASIC_INFORMATION, len) */
{
    const uint32_t a = A32(0), m = A32(1);
    if (!m || A32(2) < 28) RET(0, 3);
    pthread_mutex_lock(&g_lock);
    const long i = find(a);
    const Region r = i >= 0 ? g_regions[i] : (Region){ 0, 0 };
    pthread_mutex_unlock(&g_lock);
    MEM32(m) = a & ~0xFFFu;
    MEM32(m + 4) = i >= 0 ? r.base : a & ~0xFFFFu;
    MEM32(m + 8) = 0x04u;
    MEM32(m + 12) = i >= 0 ? r.base + r.size - (a & ~0xFFFu) : 0x1000u;
    MEM32(m + 16) = MEM_COMMIT, MEM32(m + 20) = 0x04u, MEM32(m + 24) = 0x20000u;
    RET(28, 3);
}

#define SHIM(name) { #name, v_##name }
const win32hle_shim virtual_shims[] = { SHIM(VirtualAlloc), SHIM(VirtualFree), SHIM(VirtualQuery), { 0, 0 } };
