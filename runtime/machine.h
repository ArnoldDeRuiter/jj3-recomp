/* The Windows PC the 32-bit games run on, where pcrecomp's win32hle is not used or not enough. Generated code includes this too. */
#pragma once
#include "recomp_types.h"

/* The processor is a Pentium MMX on every target, so each one runs the same routines. */
void machine_cpuid(void);
uint64_t machine_rdtsc(void);
#undef CPUID
#define CPUID(a, b, c, d) do { RECOMP_REGS_OUT(); machine_cpuid(); RECOMP_REGS_IN(); } while (0)
#undef __rdtsc
#define __rdtsc machine_rdtsc

#if defined(RECOMP_GENERATED_CODE)
/* A body's exception frame, if it has one: a tail call pops it first, as the RECOMP_EH_LEAVE after the call never runs. A jump to another piece of the same function keeps it, or a catch there could not come back. */
int seh_keeps(recomp_ehframe_t *f);
static recomp_ehframe_t *const _ehf_live __attribute__((unused)) = 0;
#undef RECOMP_EH_FRAME
#define RECOMP_EH_FRAME(off_, list_)                                          \
    recomp_ehframe_t _ehf;                                                    \
    recomp_ehframe_t *const _ehf_live __attribute__((unused)) = &_ehf;        \
    _ehf.entry_esp = g_esp;                                                   \
    _ehf.func = g_cur_func;                                                   \
    _ehf.off = (off_);                                                        \
    _ehf.resume_at = (list_);                                                 \
    recomp_eh_push(&_ehf);                                                    \
    if (setjmp(_ehf.jb)) { RECOMP_REGS_IN(); _flag_k = FK_NONE; RECOMP_X87_CLEAR(); \
                           _itail_tgt = _ehf.resume; goto _ljump; }
/* The search for an indirect call's target may continue in a catch instead (seh.c), which reads the registers. */
#undef RECOMP_RESOLVE_SITE
#define RECOMP_RESOLVE_SITE(va) (RECOMP_FLAGS_OUT(), RECOMP_REGS_OUT(), recomp_resolve(va))
#undef RECOMP_TAIL_CALL
#define SEH_LEAVE(fn) if (_ehf_live) { const int _kept = seh_keeps(_ehf_live); if (_kept) (fn)(); recomp_eh_pop(_ehf_live); if (_kept) return; }
#if defined(__clang__) && defined(__has_attribute) && __has_attribute(musttail)
#define RECOMP_TAIL_CALL(fn) { SEH_LEAVE(fn) __attribute__((musttail)) return (fn)(); }
#else
/* The registers are out already, so return right after: gcc makes that a jump, and a loop across a split body keeps the host stack flat. */
#define RECOMP_TAIL_CALL(fn) { SEH_LEAVE(fn) (fn)(); return; }
#endif
#endif

/* A body the lift shares between entries learns its entry here: every lifted function is void(void), as wasm tail calls need. */
extern uint32_t g_join_entry;
#if defined(__clang__) && defined(__has_attribute)
#if __has_attribute(musttail)
#define JOIN_ENTER(body) __attribute__((musttail)) return (body)()
#endif
#endif
#ifndef JOIN_ENTER
#define JOIN_ENTER(body) (body)()
#endif

#if defined(__arm__)
/* x86 reads 64-bit and floating-point values at any address; 32-bit ARM faults on them unless the type says unaligned. */
typedef uint64_t __attribute__((aligned(1), may_alias)) machine_u64;
typedef float __attribute__((aligned(1), may_alias)) machine_float;
typedef double __attribute__((aligned(1), may_alias)) machine_double;
#undef MEM64
#undef MEMF
#undef MEMD
#define MEM64(addr) (*(volatile machine_u64 *)ADDR(addr))
#define MEMF(addr) (*(volatile machine_float *)ADDR(addr))
#define MEMD(addr) (*(volatile machine_double *)ADDR(addr))
#endif

#ifndef RECOMP_GENERATED_CODE
#include <stddef.h>
#include "win32hle.h"

typedef struct {
    const char *game_dir, *save_dir, *script, *shot_dir, *audio_out, *date, *time_of_day;
    int window, fullscreen, verbose, realtime, opengl, fix_splashes, fix_music, fix_brightness, no_fixes;
} Config;
extern Config g_config;

/* time.c: microseconds. In a scripted run only the game's own calls move it; otherwise it is the real time. */
extern uint64_t g_now;
extern int g_clock_virtual;
void clock_init(void);
void clock_flip(void);
void clock_peek(void);
void clock_sleep(uint32_t ms);
uint64_t clock_read(void);
uint32_t timer_start(uint32_t ms, uint32_t proc, uint32_t user, int periodic);      /* 0: no room */
int timer_stop(uint32_t id);
extern int64_t g_date_start;                 /* seconds since 1970, UTC */
void clock_date(uint16_t out[8]);            /* SYSTEMTIME */
int clock_set_date(const char *date, const char *time_of_day);   /* YYYY-MM-DD and HH:MM:SS; -1 if malformed */

/* clock.c */
extern const win32hle_shim clock_shims[];
extern const win32hle_shim virtual_shims[];

/* sound.c: the looping waveOut buffer */
void sound_init(void);
void sound_run(uint64_t now);               /* play what the game mixed, up to now */
void sound_end(void);
extern const win32hle_shim sound_shims[];

/* script.c */
void script_init(void);
void script_run(void);
void script_frame(void);                     /* a flip: take the pictures that were asked for */

/* fixes.c */
void fixes_read(void);                      /* fixes.ini in the save folder, written on the first start */
void fixes_frame(void);                     /* once a frame: the corrections that were asked for */
int fixes_paused_volume(void);              /* the music volume to keep when the game ends in a menu, or -1 */
float fixes_light(void);                    /* how much brighter than OpenGLDrv the software renderer lights walls and floors now */

/* mouse.c */
void mouse_move(int dx, int dy);
extern int g_keep_volume;                    /* set when the window closes: fixes_paused_volume's answer */
void mouse_init(void);                      /* once the window is open: its events pass here first */
void mouse_pump(void);                      /* after the window's events, on its thread */
extern const win32hle_shim mouse_shims[];

/* seh.c */
extern const win32hle_shim seh_shims[];

/* unicode.c */
extern const win32hle_shim unicode_shims[];
uint32_t call_with(const char *name, int n, const uint32_t *args);   /* another Windows answer, on a frame of its own; its eax */

/* windows.c, gdi.c */
extern const win32hle_shim windows_shims[], gdi_shims[];
extern uint32_t g_keyboard_hook, g_draw_window;   /* the window the game last asked a DC of: what it draws in */
void windows_screen_opened(void);              /* keeps the screen's drawing on the window's thread */
_Noreturn void machine_exit(int code);
void opengl_init(void);                        /* before the screen opens: a window for OpenGL */
int opengl_frame(const uint8_t **pixels, int *w, int *h, int *pitch);   /* the last OpenGL frame, 32-bit BGRX, top row first */
extern const win32hle_shim opengl_shims[], gl_shims[];
#endif
