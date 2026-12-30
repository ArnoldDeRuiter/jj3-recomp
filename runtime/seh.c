/* Structured exceptions over the guest's own handler chain at fs:[0]: the game's MSVCRT does C++ throw and catch itself. */
#include "machine.h"
#include "modules.h"
#include "fixes.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#define CHAIN_END 0xFFFFFFFFu
#define UNWINDING 2u
#define EXIT_UNWIND 4u
#define NESTED 0x10u
#define FRAME_REACH 64u                    /* a body's frame starts within so many bytes of its ebp, and frames further up lie higher */
#define SYSTEM_HANDLER 0x7EFF0000u          /* the system's own record around each handler it calls: no guest code */

uint32_t g_join_entry;

/* ---- landing pads: a handler that continues inside a lifted body further up the host stack longjmps into it ---- */

static __thread recomp_ehframe_t *t_frames;

void recomp_eh_push(recomp_ehframe_t *f) { f->prev = t_frames; t_frames = f; }

void recomp_eh_pop(recomp_ehframe_t *f)
{
    for (recomp_ehframe_t *p = t_frames; p; p = p->prev)
        if (p == f) { t_frames = f->prev; return; }
}

/* The guest function is still running in this frame, and no frame further up the host stack can take its catches: a loop across its pieces keeps one, not one each time round. */
int seh_keeps(recomp_ehframe_t *f)
{
    if (!f->resume_at || f->entry_esp != g_ebp + f->off) return 0;
    for (const recomp_ehframe_t *p = f->prev; p && p->entry_esp <= g_ebp + FRAME_REACH; p = p->prev)
        if (p->resume_at && p->entry_esp == g_ebp + p->off && *p->resume_at == *f->resume_at) return 0;
    return 1;
}

recomp_ehframe_t *recomp_eh_owner(uint32_t esp)
{
    for (recomp_ehframe_t *f = t_frames; f; f = f->prev)
        if (f->entry_esp > esp) return f;
    return NULL;
}

void recomp_eh_resume(recomp_ehframe_t *f, uint32_t resume)
{
    if (g_config.verbose) fprintf(stderr, "[seh] resume %08X in %08X (frame esp %08X), esp %08X ebp %08X\n", resume, f->func, f->entry_esp, g_esp, g_ebp);
    t_frames = f;
    f->resume = resume;
    g_cur_func = f->func;
    longjmp(f->jb, 1);
}

static recomp_ehframe_t *frame_resuming(uint32_t va)
{
    for (recomp_ehframe_t *f = t_frames; f && f->entry_esp <= g_ebp + FRAME_REACH; f = f->prev) {
        if (!f->resume_at || f->entry_esp != g_ebp + f->off) continue;
        for (const uint32_t *r = f->resume_at; *r; r++)
            if (*r == va) return f;
    }
    return NULL;
}

static int eh_jump(uint32_t va)
{
    recomp_ehframe_t *f = frame_resuming(va);
    if (f) recomp_eh_resume(f, va);
    return 0;
}

__attribute__((constructor)) static void install_jump_hook(void) { recomp_eh_jump_hook = eh_jump; }

machine_target g_target[MACHINE_TARGETS] = { { 1, NULL } };     /* address 0 is never known */

static int resumes(uint32_t va) { for (const uint32_t *r = resume_points; *r; r++) if (*r == va) return 1; return 0; }

/* Kept for next time, but not where a catch can continue: that has to come here each time. */
static recomp_func_t lookup_kept(uint32_t va)
{
    const recomp_func_t collector = garbage_replaces(va), replaced = collector ? collector : fixes_replaces(va), fn = replaced ? replaced : recomp_lookup(va);
    if (replaced && !MACHINE_REPLACES(va)) hle_fatal("machine.h does not know that %08X is replaced", va);
    if (fn && !resumes(va)) *MACHINE_TARGET(va) = (machine_target){ va, fn };
    return fn;
}

/* win32hle asks here for every address that is no lifted function: a handler's continuation goes to its landing pad, anything else stops the game. */
recomp_func_t recomp_lookup_manual(uint32_t va)
{
    const machine_target *known = MACHINE_TARGET(va);
    if (known->va == va) return known->fn;
    recomp_ehframe_t *f = frame_resuming(va);
    if (f) recomp_eh_resume(f, va);                       /* before the table: a split lift can make a resume point an entry too */
    const recomp_func_t lifted = lookup_kept(va);
    if (lifted || va == RECOMP_RETADDR) return lifted;
    const recomp_func_t copied = modules_copied_code(va);
    if (copied) return copied;
    hle_fatal("the program went to %08X, which was not lifted, from %08X", va, g_cur_func);
    return 0;
}

/* ---- RaiseException and RtlUnwind ---- */

/* EXCEPTION_RECORD and a CONTEXT below the guest's stack, as the system would build them. */
static uint32_t build(uint32_t code, uint32_t flags, uint32_t nargs, uint32_t args, uint32_t where, uint32_t *context)
{
    g_esp -= 0x2CC;
    const uint32_t c = g_esp;
    memset(hle_ptr(c), 0, 0x2CC);
    MEM32(c) = 0x10007u;                                   /* CONTEXT_FULL | CONTEXT_FLOATING_POINT */
    MEM32(c + 0x9C) = g_edi, MEM32(c + 0xA0) = g_esi, MEM32(c + 0xA4) = g_ebx;
    MEM32(c + 0xA8) = g_edx, MEM32(c + 0xAC) = g_ecx, MEM32(c + 0xB0) = g_eax;
    MEM32(c + 0xB4) = g_ebp, MEM32(c + 0xB8) = where, MEM32(c + 0xC4) = g_esp + 0x2CC;
    g_esp -= 80;
    const uint32_t r = g_esp;
    memset(hle_ptr(r), 0, 80);
    if (nargs > 15) nargs = 15;
    MEM32(r) = code, MEM32(r + 4) = flags, MEM32(r + 12) = where, MEM32(r + 16) = nargs;
    for (uint32_t i = 0; i < nargs; i++) MEM32(r + 20 + 4 * i) = MEM32(args + 4 * i);
    *context = c;
    return r;
}

static int in_stack(uint32_t record)
{
    return record != CHAIN_END && record >= MEM32(FS_BASE + 8) && record < MEM32(FS_BASE + 4) && !(record & 3);
}

/* Records go up the stack, each above the one before: anything else is a chain the game did not build. */
static void check_chain(uint32_t code)
{
    uint32_t below = 0;
    for (uint32_t frame = MEM32(FS_BASE); frame != CHAIN_END; frame = MEM32(frame)) {
        if (g_config.verbose) fprintf(stderr, "[seh]   frame %08X handler %08X next %08X\n", frame, MEM32(frame + 4), MEM32(frame));
        if (!in_stack(frame) || frame <= below) hle_fatal("exception %08X: the handler chain is broken at %08X", code, frame);
        below = frame;
    }
}

/* What a C++ throw carries: its first type's decorated name, and the text when that is a string. */
static void describe(uint32_t code, uint32_t nargs, uint32_t args)
{
    static int told;
    if (told++ >= 20) return;
    if (code != 0xE06D7363u || nargs < 3) { fprintf(stderr, "[seh] exception %08X\n", code); return; }
    const uint32_t object = MEM32(args + 4), info = MEM32(args + 8);
    const uint32_t types = info ? MEM32(info + 12) : 0, type = types && MEM32(types) ? MEM32(MEM32(types + 4) + 4) : 0;
    const char *name = type ? (const char *)hle_ptr(type + 8) : "?";
    char text[200] = "";
    if (object && (!strncmp(name, ".PBG", 4) || !strncmp(name, ".PAG", 4) || !strncmp(name, ".PB_W", 5) || !strncmp(name, ".PA_W", 5))) {
        const uint32_t w = MEM32(object);
        for (unsigned k = 0; w && k + 1 < sizeof text && MEM16(w + 2 * k); k++) text[k] = (char)MEM16(w + 2 * k), text[k + 1] = 0;
    }
    fprintf(stderr, "[seh] C++ throw of %s %s\n", name, text);
}

/* RaiseException(code, flags, nargs, args): each handler is asked in turn. A C++ catch or an __except block does not come back here. */
static void k_RaiseException(void)
{
    const uint32_t code = A32(0), flags = A32(1) & 1u, nargs = A32(2), args = A32(3), where = MEM32(g_esp);
    const uint32_t esp = g_esp;
    uint32_t context;
    const uint32_t record = build(code, flags, nargs, args, where, &context);
    const uint32_t dispatcher = (g_esp -= 4);
    static int asked;
    if (g_config.verbose) describe(code, nargs, args);
    check_chain(code);
    for (uint32_t frame = MEM32(FS_BASE); frame != CHAIN_END; frame = MEM32(frame)) {
        if (!in_stack(frame)) hle_fatal("exception %08X: the handler chain is broken at %08X", code, frame);
        if (MEM32(frame + 4) == SYSTEM_HANDLER) { MEM32(record + 4) |= NESTED; continue; }   /* raised while a handler ran */
        const uint32_t call[4] = { record, frame, context, dispatcher };
        g_esp -= 12;                                          /* as Windows calls a handler: its own record on top */
        const uint32_t system = g_esp;
        MEM32(system) = MEM32(FS_BASE), MEM32(system + 4) = SYSTEM_HANDLER, MEM32(system + 8) = frame;
        MEM32(FS_BASE) = system;
        if (g_config.verbose && MEM8(MEM32(frame + 4)) == 0xB8) {
            const uint32_t fi = MEM32(MEM32(frame + 4) + 1);
            fprintf(stderr, "[seh]   asking %08X: state %d, funcinfo %08X max %d tries %d map %08X, flags %X\n", frame, (int32_t)MEM32(frame + 8), fi,
                    (int32_t)MEM32(fi + 4), (int32_t)MEM32(fi + 12), MEM32(fi + 16), MEM32(record + 4));
        }
        const uint32_t answer = guest_call(MEM32(frame + 4), 4, call);
        MEM32(FS_BASE) = MEM32(system);
        g_esp += 12;
        if (g_config.verbose && asked++ < 60) fprintf(stderr, "[seh]   handler %08X of frame %08X answered %u\n", MEM32(frame + 4), frame, answer);
        if (answer == 0) {                                    /* ExceptionContinueExecution */
            if (flags) hle_fatal("exception %08X cannot be continued, and a handler did", code);
            g_esp = esp;
            RET(0, 4);
        }
        if (answer != 1) hle_fatal("exception %08X: handler %08X answered %u", code, MEM32(frame + 4), answer);
    }
    hle_fatal("exception %08X from %08X: nothing in the game caught it", code, where);
}

/* RtlUnwind(target frame, target ip, record, return value): the handlers below the target clean up, then it heads the chain. */
static void k_RtlUnwind(void)
{
    const uint32_t target = A32(0), given = A32(2), value = A32(3), where = MEM32(g_esp);
    const uint32_t esp = g_esp, ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp;
    uint32_t context, record = given;
    if (!record) record = build(0xC0000027u, 0, 0, 0, where, &context);   /* STATUS_UNWIND */
    else build(0, 0, 0, 0, where, &context);
    MEM32(record + 4) |= target ? UNWINDING : UNWINDING | EXIT_UNWIND;
    if (g_config.verbose) fprintf(stderr, "[seh] unwind to %08X, then %08X\n", target, A32(1));
    const uint32_t dispatcher = (g_esp -= 4);
    for (uint32_t frame = MEM32(FS_BASE); frame != CHAIN_END && frame != target; frame = MEM32(FS_BASE)) {
        if (!in_stack(frame)) hle_fatal("unwinding: the handler chain is broken at %08X", frame);
        if (MEM32(frame + 4) == SYSTEM_HANDLER) { MEM32(FS_BASE) = MEM32(frame); continue; }
        const uint32_t call[4] = { record, frame, context, dispatcher };
        const uint32_t answer = guest_call(MEM32(frame + 4), 4, call);
        if (answer != 1) hle_fatal("unwinding: handler %08X answered %u", MEM32(frame + 4), answer);
        MEM32(FS_BASE) = MEM32(frame);
    }
    g_esp = esp, g_ebx = ebx, g_esi = esi, g_edi = edi, g_ebp = ebp;
    RET(value, 4);
}

const win32hle_shim seh_shims[] = {
    { "RaiseException", k_RaiseException },
    { "RtlUnwind", k_RtlUnwind },
    { NULL, NULL }
};
