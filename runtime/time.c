/* Time, and the timers that run on it. tools/winetest compiles this file too, so the original program gets the same clock. */
#include "machine.h"
#include <stdio.h>
#include <time.h>

#define VBLANK_US 16667u
enum { READ_US = 2, PEEK_US = 10, SHORTEST_SLEEP_US = 100, TIMERS = 16 };

uint64_t g_now;
int g_clock_virtual;
static uint64_t g_start;
static struct { uint32_t proc, user, period, id; uint64_t due; } g_timer[TIMERS];
static uint32_t g_last_id;
static int g_in_timer;

static uint64_t real_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint32_t)t.tv_nsec / 1000u;      /* 32 bits: a 32-bit processor divides 64 in software, and the game asks all the time */
}

void clock_init(void) { g_start = real_us(); }

/* Move to `to`, stopping at each timer on the way. Timers run on the game's thread, at calls where the original could be interrupted. */
static void advance(uint64_t to)
{
    if (g_in_timer) { if (to > g_now) g_now = to; return; }
    for (;;) {
        int next = -1;
        for (int i = 0; i < TIMERS; i++) if (g_timer[i].proc && g_timer[i].due <= to && (next < 0 || g_timer[i].due < g_timer[next].due)) next = i;
        if (next < 0) break;
        if (g_timer[next].due > g_now) g_now = g_timer[next].due;
        sound_run(g_now);
        const uint32_t proc = g_timer[next].proc, args[5] = { g_timer[next].id, 0, g_timer[next].user, 0, 0 };
        if (g_timer[next].period) {
            g_timer[next].due += g_timer[next].period;
            if (!g_clock_virtual && g_timer[next].due < g_now) g_timer[next].due = g_now + g_timer[next].period;
        } else g_timer[next].proc = 0;
        g_in_timer = 1;
        hle_call_guest(proc, 5, args);
        g_in_timer = 0;
    }
    if (to > g_now) g_now = to;
    sound_run(g_now);
}

static void step(uint64_t virtual_to) { advance(g_clock_virtual ? virtual_to : real_us() - g_start); }
uint64_t clock_read(void)
{
    if (g_clock_virtual) g_now += READ_US;
    else if (!g_in_timer) { const uint64_t now = real_us() - g_start; if (now > g_now) g_now = now; }
    return g_now;
}

void clock_flip(void) { step((g_now / VBLANK_US + 1) * VBLANK_US); script_run(); }
void clock_peek(void) { step(g_now + PEEK_US); }


void clock_sleep(uint32_t ms)
{
    if (!g_clock_virtual) {
        struct timespec t = { (time_t)(ms / 1000u), (long)(ms % 1000u) * 1000000L };
        hle_block_begin();
        nanosleep(&t, NULL);
        hle_block_end();
    }
    step(g_now + (ms ? ms * 1000ull : SHORTEST_SLEEP_US));
}

uint32_t timer_start(uint32_t ms, uint32_t proc, uint32_t user, int periodic)
{
    for (int i = 0; i < TIMERS; i++) {
        if (g_timer[i].proc) continue;
        g_timer[i].proc = proc, g_timer[i].user = user, g_timer[i].id = ++g_last_id;
        g_timer[i].period = periodic ? ms * 1000u : 0, g_timer[i].due = g_now + ms * 1000u;
        return g_last_id;
    }
    return 0;
}

int timer_stop(uint32_t id)
{
    for (int i = 0; i < TIMERS; i++) if (g_timer[i].proc && g_timer[i].id == id) { g_timer[i].proc = 0; return 1; }
    return 0;
}

int64_t g_date_start;

/* Windows' SYSTEMTIME of the game's present moment: the date it started at, plus its clock. */
void clock_date(uint16_t out[8])
{
    const int64_t ms = g_date_start * 1000 + (int64_t)(g_now / 1000u), seconds = ms / 1000, days = seconds / 86400, of_day = seconds % 86400;
    const int64_t z = days + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9;
    out[0] = (uint16_t)(yoe + era * 400 + (month <= 2)), out[1] = (uint16_t)month, out[2] = (uint16_t)((days + 4) % 7), out[3] = (uint16_t)day;
    out[4] = (uint16_t)(of_day / 3600), out[5] = (uint16_t)(of_day / 60 % 60), out[6] = (uint16_t)(of_day % 60), out[7] = (uint16_t)(ms % 1000);
}

int clock_set_date(const char *date, const char *time_of_day)
{
    int y, mo, d, h = 0, mi = 0, se = 0;
    if (sscanf(date, "%d-%d-%d", &y, &mo, &d) != 3 || (time_of_day && sscanf(time_of_day, "%d:%d:%d", &h, &mi, &se) != 3)) return -1;
    y -= mo <= 2;
    const int64_t era = y / 400, yoe = y - era * 400, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    g_date_start = (era * 146097 + doe - 719468) * 86400 + h * 3600 + mi * 60 + se;
    return 0;
}
