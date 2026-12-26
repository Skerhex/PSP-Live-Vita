/* Syrum is laid out on a 340x192 grid. On the PSP and the Vita it is drawn straight at the size of the
   screen (480x272, or 960x544 on the Vita) instead of drawing it small and enlarging it: every
   rectangle starts and ends on a real pixel, text and curves are made for the size they are shown at. */
#ifndef SYRUM_HIRES_H
#define SYRUM_HIRES_H

#include "gfx.h"

#ifdef DSFL_PSP
#define SYR_HI 1
#ifndef SYR_HW
#ifdef DSFL_OUT48
#define SYR_HW 960
#else
#define SYR_HW 480
#endif
#endif
#define SYR_HH (SYR_HW * 272 / 480)
#else
#define SYR_HI 0
#define SYR_HW 340
#define SYR_HH 192
#endif

#define SYRG_W 340 /* the grid the layout is drawn on */
#define SYRG_H 192

static inline int hx_(int x) { return (x * SYR_HW + SYRG_W / 2) / SYRG_W; }
static inline int hy_(int y) { return (y * SYR_HH + SYRG_H / 2) / SYRG_H; }
#define HK_X ((float)SYR_HW / SYRG_W)
#define HK_Y ((float)SYR_HH / SYRG_H)

void hs_fill(Surf *s, int x, int y, int w, int h, Col c);
void hs_hline(Surf *s, int x, int y, int w, Col c);
void hs_vline(Surf *s, int x, int y, int h, Col c);
void hs_rect(Surf *s, int x, int y, int w, int h, Col c);
void hs_grad(Surf *s, int x, int y, int w, int h, Col top, Col bot);
void hs_blend(Surf *s, int x, int y, int w, int h, Col c, int a16);
void hs_disc(Surf *s, int cx, int cy, int r, Col c);

/* in hi-res pixels */
void hi_fill(Surf *s, int x, int y, int w, int h, Col c);
void hi_blend_px(Surf *s, int x, int y, Col c, int a16);
void hi_blend_rect(Surf *s, int x, int y, int w, int h, Col c, int a16);
void hi_text(Surf *s, const FFont *f, int x, int y, const char *t, Col c);
void hi_poly(Surf *s, const float *xy, int n, Col c); /* a convex polygon in grid units, edges softened */
void hi_line(Surf *s, float x0, float y0, float x1, float y1, float width, Col c); /* grid units */

/* a curve: y16[i] is the height of column x0+i of the grid, in 1/16 of a grid pixel */
void hi_plot(Surf *s, int x0, const int *y16, int n, Col c, int a16, int fillBase, int fillA);
void hi_area(Surf *s, int x0, const int *y16, int n, int bottom, Col c);

const uint16_t *syr_hi_page(int view);
#endif
