/* The time calls of Windows, on the clock of time.c. */
#include "machine.h"
#include <time.h>
#include <string.h>

/* win32hle asks these instead of the real clock. */
uint32_t hle_ticks_ms(void) { if (!g_clock_virtual) clock_read(); return (uint32_t)(g_now / 1000u); }
int clock_vblank_sleep(const struct timespec *t, struct timespec *left)
{
    if (!g_clock_virtual) nanosleep(t, left);
    hle_block_end();                         /* the timers need the machine back */
    clock_flip();
    hle_block_begin();
    return 0;
}

uint64_t machine_rdtsc(void) { return clock_read() * 166u; }

static void c_timeGetTime(void) { RET((uint32_t)(clock_read() / 1000u), 0); }
static void c_QueryPerformanceFrequency(void)
{
    const uint32_t out = A32(0);
    MEM32(out) = 1000000u, MEM32(out + 4) = 0;
    RET(1, 1);
}
static void c_QueryPerformanceCounter(void)
{
    const uint32_t out = A32(0);
    const uint64_t now = clock_read();
    MEM32(out) = (uint32_t)now, MEM32(out + 4) = (uint32_t)(now >> 32);
    RET(1, 1);
}
static void c_Sleep(void) { clock_sleep(A32(0)); RETV(1); }
static void c_timeSetEvent(void)             /* (delay, resolution, proc, user, flags) */
{
    if (A32(4) > 1) hle_fatal("timeSetEvent: flags %x are not known", A32(4));
    const uint32_t id = timer_start(A32(0), A32(2), A32(3), A32(4) & 1);
    if (!id) hle_fatal("timeSetEvent: too many timers");
    RET(id, 5);
}
static void c_timeKillEvent(void) { RET(timer_stop(A32(0)) ? 0 : 97, 1); }       /* TIMERR_NOCANDO */

/* The date: the one given, or the start of the run, moving with the game's clock; the time zone is UTC. */
static void c_GetLocalTime(void) { uint16_t t[8]; clock_date(t); memcpy(hle_ptr(A32(0)), t, sizeof t); RETV(1); }
static void c_GetSystemTime(void) { uint16_t t[8]; clock_date(t); memcpy(hle_ptr(A32(0)), t, sizeof t); RETV(1); }
static void c_GetSystemTimeAsFileTime(void)
{
    const uint64_t t = ((uint64_t)(g_date_start + 11644473600) * 1000 + g_now / 1000u) * 10000u;
    MEM32(A32(0)) = (uint32_t)t, MEM32(A32(0) + 4) = (uint32_t)(t >> 32);
    RETV(1);
}
static void c_GetTimeZoneInformation(void) { memset(hle_ptr(A32(0)), 0, 172); RET(0, 1); }      /* TIME_ZONE_ID_UNKNOWN */

/* Windows calls a keyboard hook when the game takes a key from its messages; the games read all their keys in it. */
static void c_PeekMessageA(void)             /* (&message, window, first, last, remove) */
{
    static recomp_func_t original;
    const uint32_t message = A32(0), remove = A32(4) & 1;
    for (const win32hle_shim *s = win32hle_user32; !original && s->name; s++) if (!strcmp(s->name, "PeekMessageA")) original = s->fn;
    original();
    /* Scripted, only waiting moves the clock, as how many messages arrive depends on the system; live, every call runs the timers. */
    if (!g_eax || !g_clock_virtual) clock_peek();
    if (!g_eax) return;
    if (!remove || !g_keyboard_hook || MEM32(message + 4) < 0x100 || MEM32(message + 4) > 0x105) return;
    const uint32_t args[3] = { 0, MEM32(message + 8), MEM32(message + 12) };
    if (MEM32(message + 4) != 0x102 && MEM32(message + 4) != 0x103) hle_call_guest(g_keyboard_hook, 3, args);
    g_eax = 1;
}

#define SHIM(name) { #name, c_##name }
const win32hle_shim clock_shims[] = { SHIM(timeGetTime), SHIM(QueryPerformanceFrequency), SHIM(QueryPerformanceCounter), SHIM(Sleep),
        SHIM(timeSetEvent), SHIM(timeKillEvent), SHIM(PeekMessageA), SHIM(GetLocalTime), SHIM(GetSystemTime),
        SHIM(GetSystemTimeAsFileTime), SHIM(GetTimeZoneInformation), { 0, 0 } };
