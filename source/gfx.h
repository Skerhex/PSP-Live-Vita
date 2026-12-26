#ifndef DSFL_GFX_H
#define DSFL_GFX_H

#include <stdint.h>
#include "font_data.h"

#ifdef DSFL_PSP
/* the PSP draws 480 wide; dialogs keep their 256 layout inside a narrowed, centred surface */
#define STRIDE 480
extern int g_gw, g_wide;
#define SYR_W 340 /* the width of a Syrum page on the PSP */
extern int g_syrView; /* which of Syrum's two pages shows: 0 the instrument, 1 all the parameters */
#define GW g_gw
#define WIDE g_wide /* 1: one 480-wide screen; 0: the two DS screens side by side */
#define DLG_X ((STRIDE - 256) / 2)
#else
#define STRIDE 256
#define GW 256
#define WIDE 0
#endif
#define GH 192
/* On the Vita the text is drawn on the real 960x544 screen, on a layer above the 480x272 picture (see gfx.c) */
#if defined(DSFL_PSP) && (defined(DSFL_OUT48) || (defined(SYR_HW) && SYR_HW == 960))
#define HITEXT 1
#endif

typedef uint16_t Col;
#define RGBC(r, g, b) ((Col)((((r) >> 3) & 31) | ((((g) >> 3) & 31) << 5) | ((((b) >> 3) & 31) << 10) | 0x8000))
#define HEXC(h) RGBC(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255)

typedef struct {
    Col *px;
    int hi; /* 1: a Syrum page drawn at the real size of the screen (see syrum/hires.h) */
} Surf;

extern const FFont *F_SMALL, *F_BODY, *F_TITLE;
void gfx_set_pixel_font(int on);
extern int g_flat; /* 1: the minimal look (square, no gradients); colours and layout are the same */

void gfx_fill(Surf *s, int x, int y, int w, int h, Col c);
void gfx_rect(Surf *s, int x, int y, int w, int h, Col c);
void gfx_hline(Surf *s, int x, int y, int w, Col c);
void gfx_vline(Surf *s, int x, int y, int h, Col c);
void gfx_round(Surf *s, int x, int y, int w, int h, Col c);
void gfx_round_rect(Surf *s, int x, int y, int w, int h, Col c);
void gfx_grad(Surf *s, int x, int y, int w, int h, Col top, Col bot);
void gfx_blend(Surf *s, int x, int y, int w, int h, Col c, int a16);
void gfx_pixel_blend(Surf *s, int x, int y, Col c, int a16);
Col gfx_mix(Col a, Col b, int a16);

void gfx_set_text_map(Col (*map)(Col));
void gfx_set_dst_map(Col (*map)(Col));
int gfx_tiny(Surf *s, int x, int y, const char *t, Col c);
void gfx_set_crisp(int on);
#ifdef HITEXT
void gfx_tl_reset(void);
void gfx_tl_clear(const Surf *s, int x, int y, int w, int h);
void gfx_tl_save(int idx, const Surf *s);
void gfx_tl_restore(int idx, const Surf *s, int x, int y, int w, int h);
const uint16_t *gfx_tl_col(int k);
const uint8_t *gfx_tl_alpha(int k);
#else
#define gfx_tl_reset() ((void)0)
#define gfx_tl_clear(s, x, y, w, h) ((void)0)
#define gfx_tl_save(i, s) ((void)0)
#define gfx_tl_restore(i, s, x, y, w, h) ((void)0)
#endif
int gfx_text(Surf *s, const FFont *f, int x, int y, const char *t, Col c);
int gfx_text_w(const FFont *f, const char *t);
void gfx_text_c(Surf *s, const FFont *f, int x, int w, int y, const char *t, Col c);
void gfx_text_ink(const FFont *f, const char *t, int *l, int *r);
void gfx_text_r(Surf *s, const FFont *f, int xr, int y, const char *t, Col c);
int gfx_text_fit(Surf *s, const FFont *f, int x, int y, int maxw, const char *t, Col c);

void gfx_disc(Surf *s, int cx, int cy, int r, Col c);
void gfx_ring(Surf *s, int cx, int cy, int r, Col c);
void gfx_line(Surf *s, int x0, int y0, int x1, int y1, Col c);
void gfx_tri(Surf *s, int x, int y, int w, int h, int dir, Col c);

const FFont *gfx_font_std(int which, int hi); /* 0 small, 1 body, 2 title: not the pixel ones */
int gfx_font_w(const FFont *f, const char *t);
void gfx_font_put(uint16_t *buf, int bw, int bh, const FFont *f, int x, int y, const char *t, Col c);
void gfx_dot(Surf *s, float cx, float cy, float r, Col c);
void gfx_icon_help(Surf *s, float cx, float cy, Col c);
void gfx_icon_metro(Surf *s, int x, int y, Col c);
void gfx_knob(Surf *s, int cx, int cy, int r, int val, int min, int max, int bipolar, int focus);
void gfx_led(Surf *s, int cx, int cy, int on, Col onCol);
int gfx_text_big(Surf *s, const FFont *f, int x, int y, const char *t, int scale, Col top, Col bot, Col outline, int shine);
void gfx_meter(Surf *s, int x, int y, int w, int h, int pct);

#endif
