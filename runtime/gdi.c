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

/* A window in a picture that holds several. */
#include "panel.h"
static int max_of(int a, int b) { return a > b ? a : b; }
static int min_of(int a, int b) { return a < b ? a : b; }

void gdi_draw_into(uint32_t dc, uint32_t *pixels, int w, int h, int x, int y, const int clip[4])
{
    dc_t *d = DC(dc);
    if (!d) return;
    d->px = (uint8_t *)pixels, d->w = w, d->h = h, d->pitch = w * 4, d->bpp = 32, d->win = 0;
    d->vox = x, d->voy = y, d->clip = 1, d->cl = clip[0], d->ct = clip[1], d->cr = clip[2], d->cb = clip[3];
}

int gdi_canvas(uint32_t dc, Canvas *to, int *x, int *y)
{
    const dc_t *d = DC(dc);
    if (!d || !d->px || d->bpp != 32 || d->pitch < 0) return 0;
    *to = (Canvas){ (uint32_t *)d->px, d->pitch / 4, 0, 0, d->w, d->h };
    if (d->clip) to->left = max_of(d->cl, 0), to->top = max_of(d->ct, 0), to->right = min_of(d->cr, d->w), to->bottom = min_of(d->cb, d->h);
    *x = d->vox - d->wox, *y = d->voy - d->woy;
    return 1;
}

enum { DT_CENTER = 1, DT_RIGHT = 2, DT_VCENTER = 4, DT_BOTTOM = 8, DT_SINGLELINE = 0x20, DT_NOCLIP = 0x100, DT_CALCRECT = 0x400, DT_NOPREFIX = 0x800 };

/* Lines end where the text says so; none is broken to fit. */
static int draw_lines(uint32_t dc, const char *s, int n, uint32_t rect, uint32_t flags)
{
    const dc_t *d = DC(dc);
    Canvas to;
    int x0, y0, lines = 1, widest = 0;
    char line[512];
    const int left = (int)MEM32(rect), top = (int)MEM32(rect + 4), right = (int)MEM32(rect + 8), bottom = (int)MEM32(rect + 12);
    if (n < 0) n = (int)strlen(s);
    if (!(flags & DT_SINGLELINE)) for (int k = 0; k < n; k++) lines += s[k] == '\n' && k + 1 < n;
    const int high = lines * TEXT_HEIGHT, draws = !(flags & DT_CALCRECT) && d && gdi_canvas(dc, &to, &x0, &y0);
    int y = !(flags & DT_SINGLELINE) ? top : flags & DT_VCENTER ? top + (bottom - top - high) / 2 : flags & DT_BOTTOM ? bottom - high : top;
    if (draws && !(flags & DT_NOCLIP)) {
        to.left = max_of(to.left, left + x0), to.top = max_of(to.top, top + y0);
        to.right = min_of(to.right, right + x0), to.bottom = min_of(to.bottom, bottom + y0);
    }
    for (int k = 0; k <= n; y += TEXT_HEIGHT) {
        int m = 0, mark = -1;
        for (; k < n && (s[k] != '\n' || flags & DT_SINGLELINE); k++) {
            if (s[k] == '\r') continue;
            if (s[k] == '&' && !(flags & DT_NOPREFIX) && k + 1 < n) { if (s[k + 1] != '&') { mark = m; continue; } k++; }
            if (m < (int)sizeof line) line[m++] = s[k];
        }
        k++;
        const int w = text_width(line, m);
        widest = max_of(widest, w);
        if (!draws) continue;
        const int x = x0 + (flags & DT_CENTER ? left + (right - left - w) / 2 : flags & DT_RIGHT ? right - w : left);
        if (d->bkmode == OPAQUE) draw_box(&to, x, y + y0, w, TEXT_HEIGHT, pack(d, d->bk));
        draw_text(&to, x, y + y0, line, m, pack(d, d->text));
        if (mark >= 0) draw_box(&to, x + text_width(line, mark), y + y0 + TEXT_TOP + 8, text_width(line + mark, 1) - 1, 1, pack(d, d->text));
    }
    if (flags & DT_CALCRECT) MEM32(rect + 8) = (uint32_t)(left + widest), MEM32(rect + 12) = (uint32_t)(top + high);
    return high;
}
static void m_DrawTextA(void) { RET((uint32_t)draw_lines(A32(0), APTR(1), (int)A32(2), A32(3), A32(4)), 5); }
static void m_DrawTextExA(void) { RET((uint32_t)draw_lines(A32(0), APTR(1), (int)A32(2), A32(3), A32(4)), 6); }
static void m_GetTextExtentPoint32A(void)    /* (dc, text, count, SIZE *) */
{
    MEM32(A32(3)) = (uint32_t)text_width(APTR(1), (int)A32(2)), MEM32(A32(3) + 4) = TEXT_HEIGHT;
    RET(1, 4);
}
const win32hle_shim text_shims[] = { SHIM(DrawTextA), SHIM(DrawTextExA), SHIM(GetTextExtentPoint32A), { 0, 0 } };
