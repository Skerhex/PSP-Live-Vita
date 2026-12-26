#include "hires.h"
#include <math.h>
#include <string.h>

static const uint8_t k_nib[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16 };

#if SYR_HI
static inline Col mixc(Col a, Col b, int a16)
{
    if (a16 <= 0) return a;
    if (a16 >= 16) return b;
    int ar = a & 31, ag = (a >> 5) & 31, ab = (a >> 10) & 31;
    int br = b & 31, bg = (b >> 5) & 31, bb = (b >> 10) & 31;
    return (Col)((ar + (((br - ar) * a16) >> 4)) | ((ag + (((bg - ag) * a16) >> 4)) << 5) | ((ab + (((bb - ab) * a16) >> 4)) << 10) |
                 0x8000);
}

void hi_fill(Surf *s, int x, int y, int w, int h, Col c)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > SYR_HW) w = SYR_HW - x;
    if (y + h > SYR_HH) h = SYR_HH - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        Col *p = s->px + (y + j) * SYR_HW + x;
        for (int i = 0; i < w; i++) p[i] = c;
    }
}

void hi_blend_px(Surf *s, int x, int y, Col c, int a16)
{
    if ((unsigned)x >= SYR_HW || (unsigned)y >= SYR_HH || a16 <= 0) return;
    Col *p = s->px + y * SYR_HW + x;
    *p = mixc(*p, c, a16);
}

void hi_blend_rect(Surf *s, int x, int y, int w, int h, Col c, int a16)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > SYR_HW) w = SYR_HW - x;
    if (y + h > SYR_HH) h = SYR_HH - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        Col *p = s->px + (y + j) * SYR_HW + x;
        for (int i = 0; i < w; i++) p[i] = mixc(p[i], c, a16);
    }
}

void hi_text(Surf *s, const FFont *f, int x, int y, const char *t, Col c)
{
    for (; *t; t++) {
        unsigned ch = (unsigned char)*t;
        if (ch < 32 || ch > 126) ch = '?';
        const FGlyph *g = &f->g[ch - 32];
        const uint8_t *bits = f->bits + g->off;
        int n = 0;
        for (int j = 0; j < g->h; j++)
            for (int i = 0; i < g->w; i++, n++) {
                int nib = (bits[n >> 1] >> ((n & 1) * 4)) & 15;
                if (nib) hi_blend_px(s, x + g->x + i, y + g->y + j, c, k_nib[nib]);
            }
        x += g->adv;
    }
}

void hs_fill(Surf *s, int x, int y, int w, int h, Col c)
{
    if (!s->hi) {
        gfx_fill(s, x, y, w, h, c);
        return;
    }
    int x0 = hx_(x), x1 = hx_(x + w), y0 = hy_(y), y1 = hy_(y + h);
    if (x1 <= x0 && w > 0) x1 = x0 + 1;
    if (y1 <= y0 && h > 0) y1 = y0 + 1;
    hi_fill(s, x0, y0, x1 - x0, y1 - y0, c);
}
void hs_hline(Surf *s, int x, int y, int w, Col c) { hs_fill(s, x, y, w, 1, c); }
void hs_vline(Surf *s, int x, int y, int h, Col c) { hs_fill(s, x, y, 1, h, c); }
void hs_rect(Surf *s, int x, int y, int w, int h, Col c)
{
    hs_hline(s, x, y, w, c);
    hs_hline(s, x, y + h - 1, w, c);
    hs_vline(s, x, y, h, c);
    hs_vline(s, x + w - 1, y, h, c);
}

void hs_grad(Surf *s, int x, int y, int w, int h, Col top, Col bot)
{
    if (!s->hi) {
        gfx_grad(s, x, y, w, h, top, bot);
        return;
    }
    int x0 = hx_(x), x1 = hx_(x + w), y0 = hy_(y), y1 = hy_(y + h);
    int tr = top & 31, tg = (top >> 5) & 31, tb = (top >> 10) & 31, br = bot & 31, bg = (bot >> 5) & 31, bb = (bot >> 10) & 31;
    int n = y1 - y0;
    for (int j = 0; j < n; j++) {
        int t = n > 1 ? j * 256 / (n - 1) : 0;
        Col c = (Col)((tr + ((br - tr) * t >> 8)) | ((tg + ((bg - tg) * t >> 8)) << 5) | ((tb + ((bb - tb) * t >> 8)) << 10) | 0x8000);
        hi_fill(s, x0, y0 + j, x1 - x0, 1, c);
    }
}

void hs_blend(Surf *s, int x, int y, int w, int h, Col c, int a16)
{
    if (!s->hi) {
        gfx_blend(s, x, y, w, h, c, a16);
        return;
    }
    hi_blend_rect(s, hx_(x), hy_(y), hx_(x + w) - hx_(x), hy_(y + h) - hy_(y), c, a16);
}

static int cov16(float c) { return c <= 0 ? 0 : c >= 1 ? 16 : (int)(c * 16 + 0.5f); }

void hs_disc(Surf *s, int cx, int cy, int r, Col c)
{
    if (!s->hi) {
        gfx_disc(s, cx, cy, r, c);
        return;
    }
    float fx = (cx + 0.5f) * HK_X, fy = (cy + 0.5f) * HK_Y, rad = (r + 0.5f) * HK_X;
    for (int y = (int)(fy - rad) - 1; y <= (int)(fy + rad) + 1; y++)
        for (int x = (int)(fx - rad) - 1; x <= (int)(fx + rad) + 1; x++) {
            float d = sqrtf((x + 0.5f - fx) * (x + 0.5f - fx) + (y + 0.5f - fy) * (y + 0.5f - fy));
            hi_blend_px(s, x, y, c, cov16(rad + 0.5f - d));
        }
}

void hi_poly(Surf *s, const float *xy, int n, Col c)
{
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    float p[16][2];
    for (int i = 0; i < n && i < 16; i++) {
        p[i][0] = xy[2 * i] * HK_X;
        p[i][1] = xy[2 * i + 1] * HK_Y;
        if (p[i][0] < minx) minx = p[i][0];
        if (p[i][0] > maxx) maxx = p[i][0];
        if (p[i][1] < miny) miny = p[i][1];
        if (p[i][1] > maxy) maxy = p[i][1];
    }
    for (int y = (int)miny - 1; y <= (int)maxy + 1; y++)
        for (int x = (int)minx - 1; x <= (int)maxx + 1; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float qx = x + (sx + 0.5f) / 4, qy = y + (sy + 0.5f) / 4;
                    int ok = 1, sign = 0;
                    for (int i = 0; i < n && ok; i++) {
                        int j = (i + 1) % n;
                        float cr = (p[j][0] - p[i][0]) * (qy - p[i][1]) - (p[j][1] - p[i][1]) * (qx - p[i][0]);
                        int sg = cr > 0 ? 1 : cr < 0 ? -1 : 0;
                        if (sg && sign && sg != sign) ok = 0;
                        if (sg) sign = sg;
                    }
                    in += ok;
                }
            hi_blend_px(s, x, y, c, in);
        }
}

void hi_line(Surf *s, float x0, float y0, float x1, float y1, float width, Col c)
{
    x0 *= HK_X, x1 *= HK_X, y0 *= HK_Y, y1 *= HK_Y;
    float hw = width * HK_X * 0.5f, dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    float minx = (x0 < x1 ? x0 : x1) - hw - 1, maxx = (x0 > x1 ? x0 : x1) + hw + 1;
    float miny = (y0 < y1 ? y0 : y1) - hw - 1, maxy = (y0 > y1 ? y0 : y1) + hw + 1;
    for (int y = (int)miny; y <= (int)maxy; y++)
        for (int x = (int)minx; x <= (int)maxx; x++) {
            float px = x + 0.5f - x0, py = y + 0.5f - y0;
            float t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float ex = px - t * dx, ey = py - t * dy, d = sqrtf(ex * ex + ey * ey);
            hi_blend_px(s, x, y, c, cov16(hw + 0.5f - d));
        }
}

/* the grid height of the curve at hi-res column X (1/16 hi pixels) */
static int curve16(int x0, const int *y16, int n, float xc)
{
    float t = xc / HK_X - x0 - 0.5f;
    int i = (int)floorf(t);
    float f = t - i;
    if (i < 0) return (int)(y16[0] * HK_Y);
    if (i >= n - 1) return (int)(y16[n - 1] * HK_Y);
    return (int)((y16[i] + (y16[i + 1] - y16[i]) * f) * HK_Y);
}

void hi_plot(Surf *s, int x0, const int *y16, int n, Col c, int a16, int fillBase, int fillA)
{
    int hx0 = hx_(x0), hx1 = hx_(x0 + n), half = (int)(0.42f * HK_X * 16 + 0.5f), fb = hy_(fillBase);
    if (half < 9) half = 9;
    for (int X = hx0; X < hx1; X++) {
        int y = curve16(x0, y16, n, X + 0.5f), ya = curve16(x0, y16, n, X), yb = curve16(x0, y16, n, X + 1.0f);
        int lo = y, hi = y;
        if (ya < lo) lo = ya;
        if (yb < lo) lo = yb;
        if (ya > hi) hi = ya;
        if (yb > hi) hi = yb;
        lo -= half;
        hi += half;
        if (fillA && fb * 16 > hi) {
            int fy = (hi + 15) >> 4;
            hi_blend_rect(s, X, fy, 1, fb - fy, c, fillA);
        } else if (fillA && fb * 16 < lo) {
            int fy = lo >> 4;
            hi_blend_rect(s, X, fb, 1, fy - fb, c, fillA);
        }
        for (int py = lo >> 4; py <= hi >> 4; py++) {
            int top = py * 16 > lo ? py * 16 : lo, bot = (py + 1) * 16 < hi ? (py + 1) * 16 : hi;
            if (bot > top) hi_blend_px(s, X, py, c, (bot - top) * a16 / 16);
        }
    }
}

void hi_area(Surf *s, int x0, const int *y16, int n, int bottom, Col c)
{
    int hx0 = hx_(x0), hx1 = hx_(x0 + n), hb = hy_(bottom);
    for (int X = hx0; X < hx1; X++) {
        int t = (curve16(x0, y16, n, X + 0.5f) + 15) >> 4;
        if (hb > t) hi_fill(s, X, t, 1, hb - t, c);
    }
}
#else
const uint16_t *syr_hi_page(int view)
{
    (void)view;
    return 0;
}
void hs_fill(Surf *s, int x, int y, int w, int h, Col c) { gfx_fill(s, x, y, w, h, c); }
void hs_hline(Surf *s, int x, int y, int w, Col c) { gfx_hline(s, x, y, w, c); }
void hs_vline(Surf *s, int x, int y, int h, Col c) { gfx_vline(s, x, y, h, c); }
void hs_rect(Surf *s, int x, int y, int w, int h, Col c) { gfx_rect(s, x, y, w, h, c); }
void hs_grad(Surf *s, int x, int y, int w, int h, Col t, Col b) { gfx_grad(s, x, y, w, h, t, b); }
void hs_blend(Surf *s, int x, int y, int w, int h, Col c, int a) { gfx_blend(s, x, y, w, h, c, a); }
void hs_disc(Surf *s, int cx, int cy, int r, Col c) { gfx_disc(s, cx, cy, r, c); }
void hi_fill(Surf *s, int x, int y, int w, int h, Col c) { (void)s, (void)x, (void)y, (void)w, (void)h, (void)c; }
void hi_blend_px(Surf *s, int x, int y, Col c, int a) { (void)s, (void)x, (void)y, (void)c, (void)a; }
void hi_blend_rect(Surf *s, int x, int y, int w, int h, Col c, int a) { (void)s, (void)x, (void)y, (void)w, (void)h, (void)c, (void)a; }
void hi_text(Surf *s, const FFont *f, int x, int y, const char *t, Col c) { (void)s, (void)f, (void)x, (void)y, (void)t, (void)c; }
void hi_poly(Surf *s, const float *xy, int n, Col c) { (void)s, (void)xy, (void)n, (void)c; }
void hi_line(Surf *s, float a, float b, float c2, float d, float w, Col c)
{
    (void)s, (void)a, (void)b, (void)c2, (void)d, (void)w, (void)c;
}
void hi_plot(Surf *s, int x0, const int *y, int n, Col c, int a, int fb, int fa)
{
    (void)s, (void)x0, (void)y, (void)n, (void)c, (void)a, (void)fb, (void)fa;
}
void hi_area(Surf *s, int x0, const int *y, int n, int b, Col c) { (void)s, (void)x0, (void)y, (void)n, (void)b, (void)c; }
#endif
