/* pcrecomp's MMX helpers do one lane after the other. These give the same bits with the host's own vectors, in the files that draw and mix with MMX (decisions §22). */
#pragma once
#include "machine.h"

#if defined(__SSE2__)
#include <emmintrin.h>
#define V(x) _mm_cvtsi64_si128((long long)(x))
#define U(x) ((uint64_t)_mm_cvtsi128_si64(x))
#define TWO(name, op) static inline uint64_t fast_##name(uint64_t a, uint64_t b) { return U(op(V(a), V(b))); }
#define COUNT(name, op) static inline uint64_t fast_##name(uint64_t a, uint32_t c) { return U(op(V(a), _mm_cvtsi32_si128((int)(c > 63 ? 64 : c)))); }
TWO(paddb, _mm_add_epi8)
TWO(paddw, _mm_add_epi16)
TWO(paddd, _mm_add_epi32)
TWO(psubb, _mm_sub_epi8)
TWO(psubw, _mm_sub_epi16)
TWO(psubd, _mm_sub_epi32)
TWO(paddsb, _mm_adds_epi8)
TWO(paddsw, _mm_adds_epi16)
TWO(paddusb, _mm_adds_epu8)
TWO(psubsw, _mm_subs_epi16)
TWO(punpcklbw, _mm_unpacklo_epi8)
TWO(punpcklwd, _mm_unpacklo_epi16)
TWO(pmulhw, _mm_mulhi_epi16)
TWO(pmaddwd, _mm_madd_epi16)
static inline uint64_t fast_punpckhwd(uint64_t a, uint64_t b) { return U(_mm_srli_si128(_mm_unpacklo_epi16(V(a), V(b)), 8)); }
static inline uint64_t fast_packuswb(uint64_t a, uint64_t b) { const __m128i both = _mm_unpacklo_epi64(V(a), V(b)); return U(_mm_packus_epi16(both, both)); }
static inline uint64_t fast_packsswb(uint64_t a, uint64_t b) { const __m128i both = _mm_unpacklo_epi64(V(a), V(b)); return U(_mm_packs_epi16(both, both)); }
static inline uint64_t fast_packssdw(uint64_t a, uint64_t b) { const __m128i both = _mm_unpacklo_epi64(V(a), V(b)); return U(_mm_packs_epi32(both, both)); }
COUNT(psllw, _mm_sll_epi16)
COUNT(psrlw, _mm_srl_epi16)
COUNT(psraw, _mm_sra_epi16)
COUNT(pslld, _mm_sll_epi32)
COUNT(psrld, _mm_srl_epi32)
COUNT(psrad, _mm_sra_epi32)
#undef TWO
#undef COUNT
#undef U
#undef V
#define MMX_IS_FAST
#elif defined(__ARM_NEON)
#include <arm_neon.h>
static inline uint64_t fast_paddb(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u8(vadd_u8(vreinterpret_u8_u64(vcreate_u64(a)), vreinterpret_u8_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_paddw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u16(vadd_u16(vreinterpret_u16_u64(vcreate_u64(a)), vreinterpret_u16_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_paddd(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u32(vadd_u32(vreinterpret_u32_u64(vcreate_u64(a)), vreinterpret_u32_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_psubb(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u8(vsub_u8(vreinterpret_u8_u64(vcreate_u64(a)), vreinterpret_u8_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_psubw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u16(vsub_u16(vreinterpret_u16_u64(vcreate_u64(a)), vreinterpret_u16_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_psubd(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u32(vsub_u32(vreinterpret_u32_u64(vcreate_u64(a)), vreinterpret_u32_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_paddsb(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_s8(vqadd_s8(vreinterpret_s8_u64(vcreate_u64(a)), vreinterpret_s8_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_paddsw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_s16(vqadd_s16(vreinterpret_s16_u64(vcreate_u64(a)), vreinterpret_s16_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_paddusb(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u8(vqadd_u8(vreinterpret_u8_u64(vcreate_u64(a)), vreinterpret_u8_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_psubsw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_s16(vqsub_s16(vreinterpret_s16_u64(vcreate_u64(a)), vreinterpret_s16_u64(vcreate_u64(b)))), 0); }
static inline uint64_t fast_punpcklbw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u8(vzip_u8(vreinterpret_u8_u64(vcreate_u64(a)), vreinterpret_u8_u64(vcreate_u64(b))).val[0]), 0); }
static inline uint64_t fast_punpcklwd(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u16(vzip_u16(vreinterpret_u16_u64(vcreate_u64(a)), vreinterpret_u16_u64(vcreate_u64(b))).val[0]), 0); }
static inline uint64_t fast_punpckhwd(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u16(vzip_u16(vreinterpret_u16_u64(vcreate_u64(a)), vreinterpret_u16_u64(vcreate_u64(b))).val[1]), 0); }
static inline uint64_t fast_pmulhw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_s16(vshrn_n_s32(vmull_s16(vreinterpret_s16_u64(vcreate_u64(a)), vreinterpret_s16_u64(vcreate_u64(b))), 16)), 0); }
static inline uint64_t fast_pmaddwd(uint64_t a, uint64_t b) { const int32x4_t p = vmull_s16(vreinterpret_s16_u64(vcreate_u64(a)), vreinterpret_s16_u64(vcreate_u64(b))); return vget_lane_u64(vreinterpret_u64_s32(vpadd_s32(vget_low_s32(p), vget_high_s32(p))), 0); }
static inline uint64_t fast_packuswb(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_u8(vqmovun_s16(vcombine_s16(vreinterpret_s16_u64(vcreate_u64(a)), vreinterpret_s16_u64(vcreate_u64(b))))), 0); }
static inline uint64_t fast_packsswb(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_s8(vqmovn_s16(vcombine_s16(vreinterpret_s16_u64(vcreate_u64(a)), vreinterpret_s16_u64(vcreate_u64(b))))), 0); }
static inline uint64_t fast_packssdw(uint64_t a, uint64_t b) { return vget_lane_u64(vreinterpret_u64_s16(vqmovn_s32(vcombine_s32(vreinterpret_s32_u64(vcreate_u64(a)), vreinterpret_s32_u64(vcreate_u64(b))))), 0); }
static inline uint64_t fast_psllw(uint64_t a, uint32_t c) { return vget_lane_u64(vreinterpret_u64_u16(vshl_u16(vreinterpret_u16_u64(vcreate_u64(a)), vdup_n_s16((int16_t)(int)(c > 16 ? 16 : c)))), 0); }
static inline uint64_t fast_psrlw(uint64_t a, uint32_t c) { return vget_lane_u64(vreinterpret_u64_u16(vshl_u16(vreinterpret_u16_u64(vcreate_u64(a)), vdup_n_s16((int16_t)-(int)(c > 16 ? 16 : c)))), 0); }
static inline uint64_t fast_psraw(uint64_t a, uint32_t c) { return vget_lane_u64(vreinterpret_u64_s16(vshl_s16(vreinterpret_s16_u64(vcreate_u64(a)), vdup_n_s16((int16_t)-(int)(c > 15 ? 15 : c)))), 0); }
static inline uint64_t fast_pslld(uint64_t a, uint32_t c) { return vget_lane_u64(vreinterpret_u64_u32(vshl_u32(vreinterpret_u32_u64(vcreate_u64(a)), vdup_n_s32((int32_t)(int)(c > 32 ? 32 : c)))), 0); }
static inline uint64_t fast_psrld(uint64_t a, uint32_t c) { return vget_lane_u64(vreinterpret_u64_u32(vshl_u32(vreinterpret_u32_u64(vcreate_u64(a)), vdup_n_s32((int32_t)-(int)(c > 32 ? 32 : c)))), 0); }
static inline uint64_t fast_psrad(uint64_t a, uint32_t c) { return vget_lane_u64(vreinterpret_u64_s32(vshl_s32(vreinterpret_s32_u64(vcreate_u64(a)), vdup_n_s32((int32_t)-(int)(c > 31 ? 31 : c)))), 0); }
#define MMX_IS_FAST
#endif

#ifdef MMX_IS_FAST
#define mmx_paddb fast_paddb
#define mmx_paddw fast_paddw
#define mmx_paddd fast_paddd
#define mmx_psubb fast_psubb
#define mmx_psubw fast_psubw
#define mmx_psubd fast_psubd
#define mmx_paddsb fast_paddsb
#define mmx_paddsw fast_paddsw
#define mmx_paddusb fast_paddusb
#define mmx_psubsw fast_psubsw
#define mmx_punpcklbw fast_punpcklbw
#define mmx_punpcklwd fast_punpcklwd
#define mmx_punpckhwd fast_punpckhwd
#define mmx_pmulhw fast_pmulhw
#define mmx_pmaddwd fast_pmaddwd
#define mmx_packuswb fast_packuswb
#define mmx_packsswb fast_packsswb
#define mmx_packssdw fast_packssdw
#define mmx_psllw fast_psllw
#define mmx_psrlw fast_psrlw
#define mmx_psraw fast_psraw
#define mmx_pslld fast_pslld
#define mmx_psrld fast_psrld
#define mmx_psrad fast_psrad
#endif
