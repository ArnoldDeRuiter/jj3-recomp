/* Every helper of runtime/mmx.h against pcrecomp's own, on random values. */
#include "mmx.h"
#include <stdio.h>
#define SAME(name, b_) { const uint64_t fast = mmx_##name(a, b_); if (fast != plain_##name(a, b_)) { printf(#name " differs for %016llx %016llx\n", (unsigned long long)a, (unsigned long long)(b_)); return 1; } }
#ifndef MMX_IS_FAST
int main(void) { puts("no vectors here: pcrecomp's own are used"); return 0; }
#else
#undef mmx_paddb
static uint64_t plain_paddb(uint64_t a, uint64_t b) { return mmx_paddb(a, b); }
#define mmx_paddb fast_paddb
#undef mmx_paddw
static uint64_t plain_paddw(uint64_t a, uint64_t b) { return mmx_paddw(a, b); }
#define mmx_paddw fast_paddw
#undef mmx_paddd
static uint64_t plain_paddd(uint64_t a, uint64_t b) { return mmx_paddd(a, b); }
#define mmx_paddd fast_paddd
#undef mmx_psubb
static uint64_t plain_psubb(uint64_t a, uint64_t b) { return mmx_psubb(a, b); }
#define mmx_psubb fast_psubb
#undef mmx_psubw
static uint64_t plain_psubw(uint64_t a, uint64_t b) { return mmx_psubw(a, b); }
#define mmx_psubw fast_psubw
#undef mmx_psubd
static uint64_t plain_psubd(uint64_t a, uint64_t b) { return mmx_psubd(a, b); }
#define mmx_psubd fast_psubd
#undef mmx_paddsb
static uint64_t plain_paddsb(uint64_t a, uint64_t b) { return mmx_paddsb(a, b); }
#define mmx_paddsb fast_paddsb
#undef mmx_paddsw
static uint64_t plain_paddsw(uint64_t a, uint64_t b) { return mmx_paddsw(a, b); }
#define mmx_paddsw fast_paddsw
#undef mmx_paddusb
static uint64_t plain_paddusb(uint64_t a, uint64_t b) { return mmx_paddusb(a, b); }
#define mmx_paddusb fast_paddusb
#undef mmx_psubsw
static uint64_t plain_psubsw(uint64_t a, uint64_t b) { return mmx_psubsw(a, b); }
#define mmx_psubsw fast_psubsw
#undef mmx_punpcklbw
static uint64_t plain_punpcklbw(uint64_t a, uint64_t b) { return mmx_punpcklbw(a, b); }
#define mmx_punpcklbw fast_punpcklbw
#undef mmx_punpcklwd
static uint64_t plain_punpcklwd(uint64_t a, uint64_t b) { return mmx_punpcklwd(a, b); }
#define mmx_punpcklwd fast_punpcklwd
#undef mmx_punpckhwd
static uint64_t plain_punpckhwd(uint64_t a, uint64_t b) { return mmx_punpckhwd(a, b); }
#define mmx_punpckhwd fast_punpckhwd
#undef mmx_pmulhw
static uint64_t plain_pmulhw(uint64_t a, uint64_t b) { return mmx_pmulhw(a, b); }
#define mmx_pmulhw fast_pmulhw
#undef mmx_pmaddwd
static uint64_t plain_pmaddwd(uint64_t a, uint64_t b) { return mmx_pmaddwd(a, b); }
#define mmx_pmaddwd fast_pmaddwd
#undef mmx_packuswb
static uint64_t plain_packuswb(uint64_t a, uint64_t b) { return mmx_packuswb(a, b); }
#define mmx_packuswb fast_packuswb
#undef mmx_packsswb
static uint64_t plain_packsswb(uint64_t a, uint64_t b) { return mmx_packsswb(a, b); }
#define mmx_packsswb fast_packsswb
#undef mmx_packssdw
static uint64_t plain_packssdw(uint64_t a, uint64_t b) { return mmx_packssdw(a, b); }
#define mmx_packssdw fast_packssdw
#undef mmx_psllw
static uint64_t plain_psllw(uint64_t a, uint64_t b) { return mmx_psllw(a, (uint32_t)b); }
#define mmx_psllw fast_psllw
#undef mmx_psrlw
static uint64_t plain_psrlw(uint64_t a, uint64_t b) { return mmx_psrlw(a, (uint32_t)b); }
#define mmx_psrlw fast_psrlw
#undef mmx_psraw
static uint64_t plain_psraw(uint64_t a, uint64_t b) { return mmx_psraw(a, (uint32_t)b); }
#define mmx_psraw fast_psraw
#undef mmx_pslld
static uint64_t plain_pslld(uint64_t a, uint64_t b) { return mmx_pslld(a, (uint32_t)b); }
#define mmx_pslld fast_pslld
#undef mmx_psrld
static uint64_t plain_psrld(uint64_t a, uint64_t b) { return mmx_psrld(a, (uint32_t)b); }
#define mmx_psrld fast_psrld
#undef mmx_psrad
static uint64_t plain_psrad(uint64_t a, uint64_t b) { return mmx_psrad(a, (uint32_t)b); }
#define mmx_psrad fast_psrad
int main(void)
{
    uint64_t r = 88172645463325252u;
    for (int i = 0; i < 2000000; i++) {
        uint64_t v[2];
        for (int k = 0; k < 2; k++) r ^= r << 13, r ^= r >> 7, r ^= r << 17, v[k] = i & 1 << k ? r : (r & 0x8001800180018001u) * ((r >> 40 & 1) ? 0xFFFF : 1);
        const uint64_t a = v[0], b = v[1];
        const uint32_t c = i % 8 ? (uint32_t)(r % 40) : (uint32_t)r;
        SAME(paddb, b)
        SAME(paddw, b)
        SAME(paddd, b)
        SAME(psubb, b)
        SAME(psubw, b)
        SAME(psubd, b)
        SAME(paddsb, b)
        SAME(paddsw, b)
        SAME(paddusb, b)
        SAME(psubsw, b)
        SAME(punpcklbw, b)
        SAME(punpcklwd, b)
        SAME(punpckhwd, b)
        SAME(pmulhw, b)
        SAME(pmaddwd, b)
        SAME(packuswb, b)
        SAME(packsswb, b)
        SAME(packssdw, b)
        SAME(psllw, c)
        SAME(psrlw, c)
        SAME(psraw, c)
        SAME(pslld, c)
        SAME(psrld, c)
        SAME(psrad, c)
    }
    puts("the same");
    return 0;
}
#endif
