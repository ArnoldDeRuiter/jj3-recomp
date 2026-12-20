/* GDI calls win32hle lacks. They need its private bitmap and device context types, so its file is compiled as a part of this one. */
#include "gdidc.c"
#include "machine.h"

static void m_GetDIBColorTable(void)         /* (dc, first, count, RGBQUAD[]) */
{
    const dc_t *d = DC(A32(0));
    const gobj_t *g = d ? GOBJ(d->bmp) : NULL;
    const uint32_t first = A32(1), out = A32(3);
    uint32_t n = A32(2);
    if (!g || !g->pal || first >= 256) RET(0, 4);
    if (first + n > 256) n = 256 - first;
    for (uint32_t i = 0; i < n; i++) MEM32(out + 4 * i) = g->pal[first + i] & 0xFFFFFFu;
    RET(n, 4);
}
static void m_GetClipRgn(void)               /* (dc, region): 1 and the rectangle, or 0 without one */
{
    const dc_t *d = DC(A32(0));
    gobj_t *g = GOBJ(A32(1));
    if (!d || !g || !d->clip) RET(0, 2);
    g->style = d->cl, g->width = d->ct, g->w = d->cr, g->h = d->cb;
    RET(1, 2);
}
static void m_OffsetClipRgn(void)
{
    dc_t *d = DC(A32(0));
    const int x = (int)A32(1), y = (int)A32(2);
    if (d && d->clip) d->cl += x, d->cr += x, d->ct += y, d->cb += y;
    RET(2, 3);
}

/* An 8-bit screen: Windows' 20 fixed colours at both ends, as red, green, blue, flags; the games put their own between. */
static void m_GetSystemPaletteEntries(void)  /* (dc, first, count, PALETTEENTRY[]) */
{
    static const uint32_t ends[20] = { 0x000000, 0x000080, 0x008000, 0x008080, 0x800000, 0x800080, 0x808000, 0xC0C0C0, 0xC0DCC0, 0xF0CAA6,
                                       0xF0FBFF, 0xA4A0A0, 0x808080, 0x0000FF, 0x00FF00, 0x00FFFF, 0xFF0000, 0xFF00FF, 0xFFFF00, 0xFFFFFF };
    const uint32_t first = A32(1), out = A32(3);
    uint32_t count = A32(2);
    if (first >= 256) RET(0, 4);
    if (first + count > 256) count = 256 - first;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t slot = first + i;
        MEM32(out + 4 * i) = slot < 10 ? ends[slot] : slot >= 246 ? ends[slot - 236] : 0;
    }
    RET(count, 4);
}

#define SHIM(name) { #name, m_##name }
const win32hle_shim gdi_shims[] = { SHIM(GetDIBColorTable), SHIM(GetClipRgn), SHIM(OffsetClipRgn), SHIM(GetSystemPaletteEntries), { 0, 0 } };
