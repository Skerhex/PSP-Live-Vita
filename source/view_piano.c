#include <nds.h>
#include <stdio.h>
#include <string.h>

#include "views.h"
#include "skin.h"
#include "audio_ds.h"
#ifdef DSFL_PSP
#include "pspscreen.h"
#endif

#define RULER_Y TITLE_H
#define RULER_H 10
#define GRID_Y (RULER_Y + RULER_H)
#ifdef DSFL_PSP
#define KROW 10
#else
#define KROW 8
#endif
#ifdef DSFL_PSP
#define NROWS 14
#else
#define NROWS 18
#endif
#define KEY_W 24
#define GRID_X KEY_W
#define STEP_PX (WIDE ? 28 : 14)
#define TOOL_X (WIDE ? GW - 112 : 144)
#define GRID_W (16 * STEP_PX)

enum { D_NONE, D_MOVE, D_RESIZE, D_KEYS, D_BOX, D_GROUP };
enum { T_DRAW = 0, T_SLIDE, T_DEL, T_SEL, T_COUNT };

#define CLIP_MAX 64
static Note s_clip[CLIP_MAX];
static int s_clipN = -1, s_clipBar, s_clipPat;
#ifdef DSFL_PSP
static int s_padTap = -1, s_padLen; /* an existing note that was pressed: removed if not moved */
#endif

static int pr_pages(App *a) { return (a->proj.pat[a->proj.curPat].lenSteps + 15) / 16; }
static int pat_ticks(App *a) { return a->proj.pat[a->proj.curPat].lenSteps * DSFL_TICKS_PER_STEP; }
static int tick_x(App *a, int t) { return GRID_X + (t - a->prPage * DSFL_TICKS_PER_BAR) * STEP_PX / DSFL_TICKS_PER_STEP; }
static int row_y(App *a, int key) { return GRID_Y + (NROWS - 1 - (key - a->prLowKey)) * KROW; }

static int grid_ticks(int snap)
{
    int g = snap;
    while (g * STEP_PX / DSFL_TICKS_PER_STEP < 3) g *= 2;
    return g;
}

const char *snap_name(int t)
{
    switch (t) {
    case 6: return "1/64";
    case 12: return "1/32";
    case 16: return "1/16T";
    case 24: return "1/16";
    case 32: return "1/8T";
    case 48: return "1/8";
    case 96: return "1/4";
    default: return "?";
    }
}

static void draw_note(Surf *s, int x, int y, int w, const Note *n, int sel, int ghost, Col tint)
{
    char b[8];
    if (w < 3) w = 3;
    if (ghost) {
        gfx_blend(s, x, y + 1, w - 1, KROW - 1, C_GHOST, 6);
        gfx_round_rect(s, x, y + 1, w - 1, KROW - 1, gfx_mix(C_PR_BG, C_GHOST, 9));
        return;
    }
    Col f = sel ? C_ACCENT : tint, d = gfx_mix(f, HEXC(0x000000), 7);
    gfx_round(s, x, y, w, KROW + 1, d);
    gfx_fill(s, x + 1, y + 1, w - 2, KROW - 1, f);
    if (n->flags & NOTE_SLIDE) {
        for (int i = 0; i < 5 && i < w - 2; i++) gfx_vline(s, x + 1 + i, y + KROW - 1 - i, i + 1, d);
    } else if (w >= 18) {
        gfx_text(s, F_SMALL, x + 2, y - 2, key_name(n->key, b), C_TEXT_DARK);
    }
    if (w >= 8) {
        gfx_vline(s, x + w - 3, y + 2, KROW - 3, d);
        if (sel) gfx_vline(s, x + w - 5, y + 2, KROW - 3, d);
    }
}

/* scales: bit n set = n semitones above the root belongs to it */
#define S(a, b, c, d, e, f, g, h, i) (1 << a | 1 << b | 1 << c | 1 << d | 1 << e | 1 << f | 1 << g | 1 << h | 1 << i)
static const struct {
    const char *name, *tag;
    uint16_t mask;
} k_scales[] = {
    { "Chromatic", "Chr", 0xFFF },
    { "Major", "Maj", S(0, 2, 4, 5, 7, 9, 11, 0, 0) },
    { "Minor", "Min", S(0, 2, 3, 5, 7, 8, 10, 0, 0) },
    { "Dorian", "Dor", S(0, 2, 3, 5, 7, 9, 10, 0, 0) },
    { "Phrygian", "Phr", S(0, 1, 3, 5, 7, 8, 10, 0, 0) },
    { "Lydian", "Lyd", S(0, 2, 4, 6, 7, 9, 11, 0, 0) },
    { "Mixolydian", "Mix", S(0, 2, 4, 5, 7, 9, 10, 0, 0) },
    { "Locrian", "Loc", S(0, 1, 3, 5, 6, 8, 10, 0, 0) },
    { "Superlocrian", "SLo", S(0, 1, 3, 4, 6, 8, 10, 0, 0) },
    { "Harmonic min.", "hMn", S(0, 2, 3, 5, 7, 8, 11, 0, 0) },
    { "Melodic min.", "mMn", S(0, 2, 3, 5, 7, 9, 11, 0, 0) },
    { "Phrygian dom.", "PhD", S(0, 1, 4, 5, 7, 8, 10, 0, 0) },
    { "Major penta", "P+", S(0, 2, 4, 7, 9, 0, 0, 0, 0) },
    { "Minor penta", "P-", S(0, 3, 5, 7, 10, 0, 0, 0, 0) },
    { "Lydian dom.", "LyD", S(0, 2, 4, 6, 7, 9, 10, 0, 0) },
    { "Blues", "Blu", S(0, 3, 5, 6, 7, 10, 0, 0, 0) },
    { "Major blues", "Bl+", S(0, 2, 3, 4, 7, 9, 0, 0, 0) },
    { "Double harm.", "DbH", S(0, 1, 4, 5, 7, 8, 11, 0, 0) },
    { "Hungarian", "Hun", S(0, 2, 3, 6, 7, 8, 11, 0, 0) },
    { "Neapol. min.", "Np-", S(0, 1, 3, 5, 7, 8, 11, 0, 0) },
    { "Neapol. maj.", "Np+", S(0, 1, 3, 5, 7, 9, 11, 0, 0) },
    { "Whole tone", "WhT", S(0, 2, 4, 6, 8, 10, 0, 0, 0) },
    { "Dimin. W-H", "Dim", S(0, 2, 3, 5, 6, 8, 9, 11, 0) },
    { "Dimin. H-W", "Dm2", S(0, 1, 3, 4, 6, 7, 9, 10, 0) },
    { "Augmented", "Aug", S(0, 3, 4, 7, 8, 11, 0, 0, 0) },
    { "Hirajoshi", "Hir", S(0, 2, 3, 7, 8, 0, 0, 0, 0) },
    { "In Sen", "InS", S(0, 1, 5, 7, 10, 0, 0, 0, 0) },
};
#undef S
#define SCALES (int)(sizeof(k_scales) / sizeof(k_scales[0]))
static const char *const k_roots[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

int piano_scale_count(void) { return SCALES; }
unsigned piano_scale_mask(int i) { return k_scales[i >= 0 && i < SCALES ? i : 0].mask; }
const char *piano_scale_name(int i) { return k_scales[i >= 0 && i < SCALES ? i : 0].name; }

static int in_scale(const App *a, int key) { return k_scales[a->scaleType].mask >> ((key - a->scaleRoot + 120) % 12) & 1; }

/* nearest note of the scale, upwards first */
static int scale_snap(const App *a, int key)
{
    for (int d = 0; d < 12; d++) {
        if (key + d <= 127 && in_scale(a, key + d)) return key + d;
        if (key - d >= 0 && in_scale(a, key - d)) return key - d;
    }
    return key;
}

#define GRID_BTN_X 15
#define GRID_BTN_W 29
#define SC_BTN_X 45
#define PASTE_END 143
#define SC_BTN_W 40
#define SC_ROOT_Y (TITLE_H + 2)
#define SC_LIST_Y (SC_ROOT_Y + 18)
#define SC_ROW 15

static void draw_scale_picker(App *a, Surf *s)
{
    ui_uncover(s, 0, TITLE_H, GW, DOCK_Y - TITLE_H);
    gfx_fill(s, 0, TITLE_H, GW, DOCK_Y - TITLE_H, C_WIN_DARK);
    for (int i = 0; i < 12; i++) ui_button(s, 2 + i * 21, SC_ROOT_Y, 20, 14, k_roots[i], a->scaleRoot == i);
    for (int i = 0; i < SCALES; i++) ui_button(s, 2 + i % 3 * 85, SC_LIST_Y + i / 3 * SC_ROW, 82, 14, k_scales[i].name, a->scaleType == i);
}

static void scale_picker_touch(App *a, int x, int y)
{
    if (y >= SC_ROOT_Y && y < SC_ROOT_Y + 14) {
        int r = (x - 2) / 21;
        a->scaleRoot = r < 0 ? 0 : r > 11 ? 11 : r;
    } else if (y >= SC_LIST_Y) {
        int c = (x - 2) / 85, i = (y - SC_LIST_Y) / SC_ROW * 3 + (c > 2 ? 2 : c);
        if (i < 0 || i >= SCALES) return;
        a->scaleType = i;
        a->scalePick = 0;
        char m[48];
        snprintf(m, sizeof(m), "Scale: %s %s", k_roots[a->scaleRoot], k_scales[i].name);
        app_status(a, m);
        act_save_settings(a);
    }
    ui_mark_all(a);
}

static uint16_t s_gStart[DSFL_MAX_NOTES];
static uint8_t s_gKey[DSFL_MAX_NOTES];

void pr_clear_marks(App *a)
{
    if (a->prMarks) {
        memset(a->prMark, 0, sizeof(a->prMark));
        a->prMarks = 0;
    }
}

static int marked(App *a, int i) { return i >= 0 && i < DSFL_MAX_NOTES && a->prMark[i]; }

static void set_mark(App *a, int i, int on)
{
    if (i < 0 || i >= DSFL_MAX_NOTES || !a->prMark[i] == !on) return;
    a->prMark[i] = (uint8_t)(on != 0);
    a->prMarks += on ? 1 : -1;
}

static void remove_note(App *a, int i)
{
    Project *p = &a->proj;
    int last = p->noteCount - 1;
    set_mark(a, i, 0);
    app_lock();
    engine_note_remove(p, i);
    app_unlock();
    if (i != last && last >= 0) {
        a->prMark[i] = a->prMark[last];
        a->prMark[last] = 0;
    }
    if (a->prSel == last) a->prSel = i;
    else if (a->prSel == i) a->prSel = -1;
}

/* grid sizes from coarse to fine; new notes are one cell long */
static void grid_change(App *a, int dir, int wrap)
{
    static const int k_grid[] = { 96, 48, 32, 24, 16, 12, 6 };
    int i = 0;
    while (i < 6 && k_grid[i] != a->prSnap) i++;
    i += dir;
    if (wrap) i = (i + 7) % 7;
    a->prSnap = k_grid[i < 0 ? 0 : i > 6 ? 6 : i];
    a->prLastLen = a->prSnap;
    char m[48];
    snprintf(m, sizeof(m), "Grid and new notes: %s", snap_name(a->prSnap));
    app_status(a, m);
    ui_mark_all(a);
}

static void delete_marked(App *a)
{
    Project *p = &a->proj;
    int n = 0;
    for (int i = p->noteCount - 1; i >= 0; i--)
        if (a->prMark[i]) {
            remove_note(a, i);
            n++;
        }
    pr_clear_marks(a);
    a->prSel = -1;
    char m[32];
    snprintf(m, sizeof(m), "Deleted %d notes", n);
    app_status(a, m);
    ui_mark_all(a);
}

static void move_marked(App *a, int dt, int dk, int fromOrig)
{
    Project *p = &a->proj;
    int ptk = pat_ticks(a), lo = -100000, hi = 100000, klo = -127, khi = 127;
    for (int i = 0; i < p->noteCount; i++) {
        if (!a->prMark[i]) continue;
        int st = fromOrig ? s_gStart[i] : p->notes[i].start, k = fromOrig ? s_gKey[i] : p->notes[i].key;
        if (-st > lo) lo = -st;
        if (ptk - p->notes[i].len - st < hi) hi = ptk - p->notes[i].len - st;
        if (-k > klo) klo = -k;
        if (127 - k < khi) khi = 127 - k;
    }
    dt = dt < lo ? lo : dt > hi ? hi : dt;
    dk = dk < klo ? klo : dk > khi ? khi : dk;
    app_lock();
    for (int i = 0; i < p->noteCount; i++) {
        if (!a->prMark[i]) continue;
        int st = fromOrig ? s_gStart[i] : p->notes[i].start, k = fromOrig ? s_gKey[i] : p->notes[i].key;
        p->notes[i].start = (uint16_t)(st + dt);
        p->notes[i].key = (uint8_t)(k + dk);
    }
    app_unlock();
}

static void pr_copy(App *a)
{
    Project *p = &a->proj;
    int b0 = a->prPage * DSFL_TICKS_PER_BAR, sel = a->prMarks > 0;
    if (sel) {
        int first = 1 << 30;
        for (int i = 0; i < p->noteCount; i++)
            if (a->prMark[i] && p->notes[i].start < first) first = p->notes[i].start;
        b0 = first / DSFL_TICKS_PER_BAR * DSFL_TICKS_PER_BAR;
    }
    s_clipN = 0;
    s_clipBar = b0 / DSFL_TICKS_PER_BAR;
    s_clipPat = p->curPat;
    for (int i = 0; i < p->noteCount && s_clipN < CLIP_MAX; i++) {
        const Note *n = &p->notes[i];
        if (sel ? !a->prMark[i] : (n->pat != p->curPat || n->ch != a->sel || n->start < b0 || n->start >= b0 + DSFL_TICKS_PER_BAR))
            continue;
        if (n->start < b0) continue;
        s_clip[s_clipN] = *n;
        s_clip[s_clipN].start = (uint16_t)(n->start - b0);
        s_clipN++;
    }
    char m[64];
    if (sel) snprintf(m, sizeof(m), "Copied %d picked notes", s_clipN);
    else snprintf(m, sizeof(m), "Copied %d notes from bar %d", s_clipN, a->prPage + 1);
    app_status(a, s_clipN ? m : "No notes in this bar to copy");
    if (!s_clipN) s_clipN = -1;
}

static void pr_paste(App *a)
{
    Project *p = &a->proj;
    if (s_clipN <= 0) {
        app_status(a, "Copy a bar first");
        return;
    }
    int bar = a->prPage;
    if (p->curPat == s_clipPat && bar == s_clipBar) bar++;
    if (bar >= DSFL_MAX_STEPS / 16) {
        app_status(a, "Pattern is full (4 bars)");
        return;
    }
    app_lock();
    Pattern *pt = &p->pat[p->curPat];
    if (pt->lenSteps < (bar + 1) * 16) pt->lenSteps = (uint8_t)((bar + 1) * 16);
    int b0 = bar * DSFL_TICKS_PER_BAR, added = 0;
    for (int i = 0; i < s_clipN; i++) {
        int end = b0 + s_clip[i].start + s_clip[i].len, need = (end + DSFL_TICKS_PER_BAR - 1) / DSFL_TICKS_PER_BAR * 16;
        if (need > DSFL_MAX_STEPS) need = DSFL_MAX_STEPS;
        if (pt->lenSteps < need) pt->lenSteps = (uint8_t)need;
    }
    pr_clear_marks(a);
    for (int i = 0; i < s_clipN; i++) {
        Note n = s_clip[i];
        n.start = (uint16_t)(n.start + b0);
        n.pat = p->curPat;
        n.ch = (uint8_t)a->sel;
        if (n.start + n.len > pt->lenSteps * DSFL_TICKS_PER_STEP) continue;
        int k = engine_note_add(p, &n);
        if (k >= 0) {
            added++;
            set_mark(a, k, 1);
        }
    }
    app_unlock();
    s_clipBar = bar;
    s_clipPat = p->curPat;
    a->prPage = bar;
    a->prSel = -1;
    char m[64];
    snprintf(m, sizeof(m), "Pasted %d notes into bar %d", added, bar + 1);
    app_status(a, m);
    ui_mark_all(a);
}

void piano_draw(App *a, Surf *s)
{
    Project *p = &a->proj;
    char b[24];
    ui_titlebar_to(s, "", "", SC_BTN_X - 1);
#ifdef DSFL_PSP
    if (g_wide) {
        char tn[40];
        snprintf(tn, sizeof(tn), "Piano roll - %s", p->ch[a->sel].name);
        gfx_text_fit(s, F_SMALL, PASTE_END + 8, 2, TOOL_X - PASTE_END - 16, tn, C_TEXT);
    }
#endif
    ui_button(s, GRID_BTN_X, 1, GRID_BTN_W, 13, snap_name(a->prSnap), 0);
    {
        char sc[12];
        snprintf(sc, sizeof(sc), "%s %s", k_roots[a->scaleRoot], k_scales[a->scaleType].tag);
        ui_button(s, SC_BTN_X, 1, SC_BTN_W, 13, sc, a->scalePick);
    }
    for (int k = 0; k < 2; k++) ui_target(s, GRID_X + k * GRID_W / 2 + 2, RULER_Y, GRID_W / 2 - 4, RULER_H - 1);
    for (int r = 0; r < NROWS; r++) ui_list_target(s, 0, GRID_Y + r * KROW, KEY_W, KROW, r, NROWS, 1, NROWS + 2);
    ui_button(s, 86, 1, 27, 13, "Copy", 0);
    ui_button(s, 114, 1, 29, 13, "Paste", 0);
    if (s_clipN <= 0) gfx_blend(s, 114, 1, 29, 13, C_TITLE_BOT, 8);

    static const char *tools[T_COUNT] = { "Draw", "Slide", "Del", "Sel" };
    static const int order[T_COUNT] = { T_DRAW, T_SLIDE, T_SEL, T_DEL };
    for (int k = 0; k < T_COUNT; k++) ui_button(s, TOOL_X + k * 28, 1, 27, 13, tools[order[k]], a->prTool == order[k]);

    gfx_grad(s, 0, RULER_Y, GW, RULER_H, HEXC(0x3E3E3E), HEXC(0x333333));
    gfx_hline(s, 0, RULER_Y + RULER_H - 1, GW, C_BORDER);
    {
        int gl = grid_ticks(a->prSnap), beat = DSFL_TICKS_PER_STEP * 4;
        for (int t = 0; t < DSFL_TICKS_PER_BAR; t += gl)
            if (t % beat) gfx_vline(s, tick_x(a, a->prPage * DSFL_TICKS_PER_BAR + t), RULER_Y + 6, RULER_H - 7, HEXC(0x595959));
        for (int bt = 0; bt < 4; bt++) {
            int x = GRID_X + bt * 4 * STEP_PX;
            sprintf(b, bt ? "%d.%d" : "%d", a->prPage + 1, bt + 1);
            gfx_text(s, F_SMALL, x + 2, RULER_Y - 2, b, bt ? C_TEXT_DIM : C_TEXT);
            gfx_vline(s, x, RULER_Y + 2, RULER_H - 3, HEXC(0x6C6C6C));
        }
    }
    if (pr_pages(a) > 1) {
        sprintf(b, "%d/%d", a->prPage + 1, pr_pages(a));
        int w = (int)strlen(b) * 4 + 3;
        gfx_round(s, GRID_X - 3 - w, RULER_Y + 1, w, 7, C_ACCENT);
        gfx_tiny(s, GRID_X - 3 - w + 2, RULER_Y + 2, b, ui_ink(C_ACCENT));
    }

    for (int r = 0; r < NROWS; r++) {
        int key = a->prLowKey + (NROWS - 1 - r);
        int y = GRID_Y + r * KROW;
        gfx_fill(s, GRID_X, y, GRID_W, KROW, key_is_black(key) ? C_PR_BLACK : C_PR_BG);
        if (a->scaleType && in_scale(a, key)) { /* the whole row of a note of the scale lights up, the root most */
            int root = (key - a->scaleRoot + 120) % 12 == 0;
            /* mixed after theming, so it is lighter than the theme's own grid whatever the theme (no 0x8000: final) */
            Col bg = (Col)(skin_map(C_PR_BG) | 0x8000);
            Col lit = gfx_mix(gfx_mix(bg, HEXC(0xFFFFFF), skin_is_light() ? 7 : 3), root ? C_ACCENT : C_KNOB, root ? 6 : 3);
            gfx_fill(s, GRID_X, y, GRID_W, KROW, (Col)(lit & 0x7FFF));
            gfx_hline(s, GRID_X, y + KROW - 1, GRID_W, C_PR_BEAT);
        }
        if (key % 12 == 0) gfx_hline(s, GRID_X, y + KROW - 1, GRID_W, HEXC(0x646464));
    }
    int patEnd = pat_ticks(a), t0g = a->prPage * DSFL_TICKS_PER_BAR;
    int gl = grid_ticks(a->prSnap);
    for (int t = 0; t <= DSFL_TICKS_PER_BAR; t += gl) {
        int x = tick_x(a, t0g + t);
        if (x >= GW) continue;
        int beat = DSFL_TICKS_PER_STEP * 4;
        Col c = t % DSFL_TICKS_PER_BAR == 0 ? C_PR_BAR : t % beat == 0 ? HEXC(0x646464) : C_PR_BEAT;
        if (gl < DSFL_TICKS_PER_STEP && t % DSFL_TICKS_PER_STEP == 0 && t % beat) c = gfx_mix(C_PR_BEAT, HEXC(0x646464), 10);
        else if (gl % 32 == 0 && gl % beat && t % beat) c = gfx_mix(C_PR_BEAT, HEXC(0x646464), 8);
        gfx_vline(s, x, GRID_Y, NROWS * KROW, c);
    }
    if (gl % 32 == 0)
        for (int t = 0; t < DSFL_TICKS_PER_BAR; t += DSFL_TICKS_PER_STEP * 4)
            gfx_vline(s, tick_x(a, t0g + t), GRID_Y, NROWS * KROW, t ? HEXC(0x646464) : C_PR_BAR);
    if (patEnd < t0g + DSFL_TICKS_PER_BAR) {
        int xe = tick_x(a, patEnd > t0g ? patEnd : t0g);
        gfx_blend(s, xe + 1, GRID_Y, GRID_X + GRID_W - xe - 1, NROWS * KROW, HEXC(0x000000), 7);
    }

    int t0 = a->prPage * DSFL_TICKS_PER_BAR, t1 = t0 + DSFL_TICKS_PER_BAR;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < p->noteCount; i++) {
            const Note *n = &p->notes[i];
            if (n->pat != p->curPat) continue;
            int mine = n->ch == a->sel;
            if (mine != pass) continue;
            if (n->start + n->len <= t0 || n->start >= t1) continue;
            if (n->key < a->prLowKey || n->key >= a->prLowKey + NROWS) continue;
            int x0 = tick_x(a, n->start), x1 = tick_x(a, n->start + n->len);
            if (x0 < GRID_X) x0 = GRID_X;
            if (x1 > GRID_X + GRID_W) x1 = GRID_X + GRID_W;
            draw_note(s, x0, row_y(a, n->key), x1 - x0, n, i == a->prSel || (mine && a->prMark[i]), !mine, CH_COL(&a->proj.ch[a->sel]));
        }
    if (a->drag == D_BOX) {
        int bx0 = a->dragB < a->dragC ? a->dragB : a->dragC, bx1 = a->dragB < a->dragC ? a->dragC : a->dragB;
        int by0 = a->prBoxY0 < a->prBoxY1 ? a->prBoxY0 : a->prBoxY1, by1 = a->prBoxY0 < a->prBoxY1 ? a->prBoxY1 : a->prBoxY0;
        gfx_blend(s, bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1, HEXC(0x9CC7DA), 4);
        gfx_rect(s, bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1, HEXC(0xE3E3E3));
    }

    for (int r = 0; r < NROWS; r++) {
        int key = a->prLowKey + (NROWS - 1 - r);
        int y = GRID_Y + r * KROW;
        if (key_is_black(key)) {
            gfx_fill(s, 0, y, KEY_W, KROW, KEYC(C_KEY_WHITE));
            gfx_fill(s, 0, y + 1, 15, KROW - 2, KEYC(C_KEY_BLACK));
            gfx_hline(s, 0, y + 1, 15, HEXC(0x525252));
        } else {
            gfx_fill(s, 0, y, KEY_W, KROW, KEYC(C_KEY_WHITE));
            int k = key % 12;
            if (k == 4 || k == 11 || k == 0) gfx_hline(s, 0, y + (k == 0 ? KROW - 1 : 0), KEY_W, HEXC(0xB6B6B6));
            if (k == 0) gfx_text_r(s, F_SMALL, KEY_W - 4, y - 2, key_name(key, b), KEYC(HEXC(0x4E4E4E)));
        }
    }
    if (a->scaleType)
        for (int r = 0; r < NROWS; r++) {
            int key = a->prLowKey + (NROWS - 1 - r);
            if (in_scale(a, key)) gfx_fill(s, KEY_W - 5, GRID_Y + r * KROW + 2, 3, KROW - 4, C_ACCENT);
        }
    gfx_vline(s, KEY_W - 1, GRID_Y, NROWS * KROW, C_BORDER);
    gfx_fill(s, 0, GRID_Y + NROWS * KROW, GW, DOCK_Y - (GRID_Y + NROWS * KROW), C_WIN_DARK);
    ui_scrollbar(s, GRID_X + GRID_W, GRID_Y, GW - GRID_X - GRID_W, NROWS * KROW, 127 - NROWS - a->prLowKey, NROWS, 128);
    if (a->scalePick) draw_scale_picker(a, s);
}

void piano_top(App *a, Surf *s)
{
    Project *p = &a->proj;
    char t[48], v[16];
    snprintf(t, sizeof(t), "Piano roll - %s  (%s)", p->ch[a->sel].name, p->pat[p->curPat].name);
    ui_window(s, 3, PANEL_Y + 3, 250, 150, t);

    int ox = 9, oy = PANEL_Y + 21, ow = 238, oh = 54;
    ui_panel(s, ox, oy, ow, oh);
    int len = pat_ticks(a), lo = 127, hi = 0;
    for (int i = 0; i < p->noteCount; i++) {
        const Note *n = &p->notes[i];
        if (n->pat != p->curPat) continue;
        if (n->key < lo) lo = n->key;
        if (n->key > hi) hi = n->key;
    }
    if (hi < lo) {
        lo = a->prLowKey;
        hi = lo + NROWS;
    }
    lo -= 2;
    hi += 2;
    for (int b = 1; b * DSFL_TICKS_PER_BAR < len; b++)
        gfx_vline(s, ox + 1 + b * DSFL_TICKS_PER_BAR * (ow - 2) / len, oy + 1, oh - 2, HEXC(0x515151));
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < p->noteCount; i++) {
            const Note *n = &p->notes[i];
            if (n->pat != p->curPat || (n->ch == a->sel) != pass) continue;
            int x0 = ox + 1 + n->start * (ow - 2) / len, x1 = ox + 1 + (n->start + n->len) * (ow - 2) / len;
            int y = oy + oh - 3 - (n->key - lo) * (oh - 6) / (hi - lo);
            gfx_fill(s, x0, y, x1 - x0 > 1 ? x1 - x0 - 1 : 1, 2, pass ? (i == a->prSel ? C_NOTE_SEL : C_NOTE) : HEXC(0x797979));
        }
    if (!p->notesIn[p->curPat][a->sel]) {
        const Pattern *pt = &p->pat[p->curPat];
        uint8_t rack[DSFL_RACK];
        int rows = engine_rack(p, p->curPat, rack);
        if (rows > 8) rows = 8;
        int rh = rows ? (oh - 4) / rows : 1;
        for (int c = 0; c < rows; c++)
            for (int st = 0; st < pt->lenSteps; st++)
                if (pt->steps[rack[c]][st].on)
                    gfx_fill(s, ox + 2 + st * DSFL_TICKS_PER_STEP * (ow - 4) / len, oy + 2 + c * rh, 2, rh - 1 > 1 ? rh - 1 : 1,
                            HEXC(0x565656));
    }
    if (len > DSFL_TICKS_PER_BAR) {
        int vx0 = ox + 1 + a->prPage * DSFL_TICKS_PER_BAR * (ow - 2) / len;
        int vx1 = ox + 1 + (a->prPage + 1) * DSFL_TICKS_PER_BAR * (ow - 2) / len;
        if (vx0 < ox + 1) vx0 = ox + 1;
        if (vx1 > ox + ow - 1) vx1 = ox + ow - 1;
        if (vx1 - vx0 > 2) gfx_rect(s, vx0, oy + 1, vx1 - vx0, oh - 2, gfx_mix(C_ACCENT, C_LCD_BG, 5));
    }
    if (!p->notesIn[p->curPat][a->sel]) {
#ifdef DSFL_PSP
        static const char *hint = "Click the grid to draw notes";
#else
        static const char *hint = "Tap the grid below to draw notes";
#endif
        int hw = gfx_text_w(F_SMALL, hint) + 10, hy = oy + oh / 2 - 6;
        gfx_fill(s, ox + (ow - hw) / 2, hy, hw, 13, HEXC(0x2F2F2F));
        gfx_text_c(s, F_SMALL, ox, ow, hy + 1, hint, C_TEXT_DIM);
    }

    const Note *sn = (a->prSel >= 0 && a->prSel < p->noteCount) ? &p->notes[a->prSel] : NULL;
    char kn[8];
    if (sn)
        snprintf(t, sizeof(t), "%s  bar %d.%d  %s%s", key_name(sn->key, kn), sn->start / DSFL_TICKS_PER_BAR + 1,
                sn->start % DSFL_TICKS_PER_BAR / DSFL_TICKS_PER_STEP + 1, (sn->flags & NOTE_SLIDE) ? "slide" : "note", "");
    else t[0] = 0;
    gfx_text(s, F_SMALL, 10, oy + oh + 2, t, C_TEXT);

    int y = PANEL_Y + 118;
    sprintf(v, "%d", p->bpm);
    ui_knob(s, 36, y, 9, "TEMPO", v, p->bpm, DSFL_BPM_MIN, DSFL_BPM_MAX, 0, a->param == P_BPM);
    sprintf(v, "%d", sn ? sn->vel : 0);
    ui_knob(s, 96, y, 9, "VEL", sn ? v : "-", sn ? sn->vel : 0, 0, 127, 0, a->param == P_NOTE_VEL);
    if (sn) sprintf(v, "%d.%d st", sn->len / DSFL_TICKS_PER_STEP, sn->len % DSFL_TICKS_PER_STEP * 10 / DSFL_TICKS_PER_STEP);
    ui_knob(s, 156, y, 9, "LENGTH", sn ? v : "-", sn ? sn->len : 0, 0, 4 * DSFL_TICKS_PER_BAR, 0, a->param == P_NOTE_LEN);
    ui_knob(s, 216, y, 9, "SNAP", snap_name(a->prSnap), a->prSnap, 6, 96, 0, a->param == P_SNAP);
}

void piano_head(App *a, Surf *s)
{
    if (a->scalePick || !a->tr.playing || (int)(a->tr.step / 16) != a->prPage) return;
    int x = GRID_X + (a->tr.step % 16) * STEP_PX;
    gfx_vline(s, x, GRID_Y, NROWS * KROW, C_ACCENT);
    gfx_tri(s, x - 3, RULER_Y + 4, 7, 5, 2, C_ACCENT);
    ui_ov_rect(x - 3, RULER_Y + 4, 7, GRID_Y + NROWS * KROW - RULER_Y - 4);
}

void piano_top_head(App *a, Surf *s)
{
    if (!a->tr.playing) return;
    int ox = 9, oy = PANEL_Y + 21, ow = 238, oh = 54, len = pat_ticks(a);
    int x = ox + 1 + a->tr.step * DSFL_TICKS_PER_STEP * (ow - 2) / len;
    gfx_vline(s, x, oy + 1, oh - 2, HEXC(0xFFFFFF));
    ui_ov_rect(x, oy + 1, 1, oh - 2);
}

static int touch_tick(App *a, int x) { return a->prPage * DSFL_TICKS_PER_BAR + (x - GRID_X) * DSFL_TICKS_PER_STEP / STEP_PX; }
static int touch_key(App *a, int y) { return a->prLowKey + (NROWS - 1 - (y - GRID_Y) / KROW); }

static int tool_at(int x)
{
    static const int order[T_COUNT] = { T_DRAW, T_SLIDE, T_SEL, T_DEL };
    int k = (x - TOOL_X) / 28;
    return order[k < 0 ? 0 : k > 3 ? 3 : k];
}

static void box_pick(App *a, int add)
{
    Project *p = &a->proj;
    int bx0 = a->dragB < a->dragC ? a->dragB : a->dragC, bx1 = a->dragB < a->dragC ? a->dragC : a->dragB;
    int by0 = a->prBoxY0 < a->prBoxY1 ? a->prBoxY0 : a->prBoxY1, by1 = a->prBoxY0 < a->prBoxY1 ? a->prBoxY1 : a->prBoxY0;
    if (!add) pr_clear_marks(a);
    int t0 = touch_tick(a, bx0), t1 = touch_tick(a, bx1);
    int k1 = touch_key(a, by0), k0 = touch_key(a, by1);
    for (int i = 0; i < p->noteCount; i++) {
        const Note *n = &p->notes[i];
        if (n->pat != p->curPat || n->ch != a->sel) continue;
        if (n->key < k0 || n->key > k1 || n->start > t1 || n->start + n->len <= t0) continue;
        set_mark(a, i, 1);
    }
    char m[40];
    snprintf(m, sizeof(m), a->prMarks ? "%d notes picked: drag, D-pad, B = delete" : "Nothing picked", a->prMarks);
    app_status(a, m);
}

void piano_touch(App *a, Input *in)
{
    Project *p = &a->proj;
    int x = in->tx, y = in->ty;
    if (in->tup) {
#ifdef DSFL_PSP
        if (s_padTap >= 0 && s_padTap < p->noteCount && (a->drag == D_MOVE || a->drag == D_RESIZE)) {
            const Note *n = &p->notes[s_padTap];
            if (n->start == a->dragB && n->key == a->dragC && n->len == s_padLen) {
                remove_note(a, s_padTap);
                a->prSel = -1;
                ui_mark_all(a);
            }
        }
        s_padTap = -1;
#endif
        if (a->drag == D_BOX) box_pick(a, (in->held & KEY_L) != 0);
        else if (a->drag == D_GROUP && !a->plMoved && a->dragA >= 0) {
            if (a->prMarkToggle) set_mark(a, a->dragA, 0);
        }
        if (a->drag == D_BOX || a->drag == D_GROUP) ui_mark_all(a);
        a->drag = D_NONE;
        return;
    }

    if (in->tdown) {
        a->drag = D_NONE;
#ifdef DSFL_PSP
        s_padTap = -1;
#endif
        if (y < TITLE_H && x >= SC_BTN_X && x < SC_BTN_X + SC_BTN_W) {
            a->scalePick = !a->scalePick;
            ui_mark_all(a);
            return;
        }
        if (a->scalePick) {
            if (y >= TITLE_H) scale_picker_touch(a, x, y);
            return;
        }
        if (y < TITLE_H) {
            if (x >= GRID_BTN_X && x < GRID_BTN_X + GRID_BTN_W) grid_change(a, 1, 1);
            else if (x >= TOOL_X && x < TOOL_X + 112) {
                int t = tool_at(x);
                if (t == T_DEL && a->prMarks) delete_marked(a);
                else {
                    a->prTool = t;
                    if (t != T_SEL) pr_clear_marks(a);
                }
                ui_mark_all(a);
            } else if (x >= 86 && x < 113) {
                pr_copy(a);
                a->dirtyBot = 1;
            } else if (x >= 113 && x < 143) pr_paste(a);
            return;
        }
        if (y < GRID_Y) {
            if (pr_pages(a) > 1) {
                a->prPage = (a->prPage + (x < GW / 2 ? pr_pages(a) - 1 : 1)) % pr_pages(a);
                ui_mark_all(a);
            }
            return;
        }
        if (y >= GRID_Y + NROWS * KROW) return;
        if (x < KEY_W) {
            a->drag = D_KEYS;
            a->dragB = a->prLowKey;
            act_audition(a, a->sel, touch_key(a, y) - DSFL_ROOT_KEY);
            return;
        }
        if (x >= GRID_X + GRID_W) return;

        int tick = touch_tick(a, x), key = touch_key(a, y);
        int idx = engine_note_at(p, p->curPat, a->sel, tick, key);
        int endGrab = -1;
        if (a->prTool == T_DRAW || a->prTool == T_SLIDE) {
            int best = 99;
            for (int i = 0; i < p->noteCount; i++) {
                const Note *n = &p->notes[i];
                if (n->pat != p->curPat || n->ch != a->sel || n->key != key) continue;
                int ex = tick_x(a, n->start + n->len), d = x - ex;
                if (d >= -2 && d < STEP_PX / 2 + 2 && d < best && (idx < 0 || idx == i)) {
                    best = d;
                    endGrab = i;
                }
            }
            if (endGrab >= 0) idx = endGrab;
        }
        if (a->prTool == T_SEL) {
            if (idx < 0) {
                a->drag = D_BOX;
                a->dragB = a->dragC = x;
                a->prBoxY0 = a->prBoxY1 = y;
                return;
            }
            a->prMarkToggle = marked(a, idx);
            set_mark(a, idx, 1);
            for (int i = 0; i < p->noteCount; i++)
                if (a->prMark[i]) {
                    s_gStart[i] = p->notes[i].start;
                    s_gKey[i] = p->notes[i].key;
                }
            a->drag = D_GROUP;
            a->dragA = idx;
            a->plMoved = 0;
            a->prGroupDT = a->prGroupDK = 0;
            a->prSel = idx;
            if (!(p->notes[idx].flags & NOTE_SLIDE)) act_audition(a, a->sel, p->notes[idx].key - DSFL_ROOT_KEY);
            ui_mark_all(a);
            return;
        }
        int del = a->prTool == T_DEL || (in->held & KEY_L);
        if (idx >= 0) {
            a->prTapNote = idx;
            a->prTapFrame = a->frameNo;
            if (del) {
                a->prTapNote = -1;
                remove_note(a, idx);
                a->prSel = -1;
            } else {
                Note *n = &p->notes[idx];
                a->prSel = idx;
                int nx0 = tick_x(a, n->start), nx1 = tick_x(a, n->start + n->len), w = nx1 - nx0;
                int zone = w <= 14 ? w * 2 / 3 : (w * 2 / 5 > 6 ? (w * 2 / 5 < 14 ? w * 2 / 5 : 14) : 6);
                a->drag = (idx == endGrab || x >= nx1 - zone) ? D_RESIZE : D_MOVE;
                a->dragA = idx;
                a->dragB = n->start;
                a->dragC = n->key;
#ifdef DSFL_PSP
                if (!(in->held & (KEY_L | KEY_R))) { /* Cross on a note takes it away, however the pointer got there */
                    s_padTap = idx;
                    s_padLen = n->len;
                }
#endif
                if (!(n->flags & NOTE_SLIDE)) act_audition(a, a->sel, n->key - DSFL_ROOT_KEY);
            }
        } else if (!del) {
            key = scale_snap(a, key);
            int snapped = tick / a->prSnap * a->prSnap;
            int len = a->prLastLen;
            if (snapped + len > pat_ticks(a)) len = pat_ticks(a) - snapped;
            if (len < 1) return;
            Note n = { (uint16_t)snapped, (uint16_t)len, (uint8_t)key, 100, (uint8_t)a->sel, p->curPat,
                (uint8_t)((a->prTool == T_SLIDE || (in->held & KEY_R)) ? NOTE_SLIDE : 0), { 0, 0, 0 } };
            app_lock();
            idx = engine_note_add(p, &n);
            app_unlock();
            if (idx < 0) {
                app_status(a, "Note limit reached");
                return;
            }
            a->prSel = idx;
            a->drag = D_MOVE;
            a->dragA = idx;
            a->dragB = n.start;
            a->dragC = n.key;
            if (!(n.flags & NOTE_SLIDE)) act_audition(a, a->sel, key - DSFL_ROOT_KEY);
        }
        ui_mark_all(a);
        return;
    }

    if (a->drag == D_BOX) {
        int cx = x < GRID_X ? GRID_X : x >= GRID_X + GRID_W ? GRID_X + GRID_W - 1 : x;
        int cy = y < GRID_Y ? GRID_Y : y >= GRID_Y + NROWS * KROW ? GRID_Y + NROWS * KROW - 1 : y;
        if (cx != a->dragC || cy != a->prBoxY1) {
            a->dragC = cx;
            a->prBoxY1 = cy;
            a->dirtyBot = 1;
        }
        return;
    }
    if (a->drag == D_GROUP) {
        int dx = x - in->startX, dy = y - in->startY;
        if (!a->plMoved && dx * dx + dy * dy < 16) return;
        a->plMoved = 1;
        int dt = dx * DSFL_TICKS_PER_STEP / STEP_PX;
        dt = (dt + (dt >= 0 ? a->prSnap / 2 : -a->prSnap / 2)) / a->prSnap * a->prSnap;
        int dk = -(dy / KROW);
        if (dt != a->prGroupDT || dk != a->prGroupDK) {
            a->prGroupDT = dt;
            a->prGroupDK = dk;
            move_marked(a, dt, dk, 1);
            ui_mark_all(a);
        }
        return;
    }
    if (a->drag == D_KEYS) {
        int k = a->dragB + (y - in->startY) / KROW;
        a->prLowKey = k < 0 ? 0 : k > 127 - NROWS ? 127 - NROWS : k;
        a->dirtyBot = 1;
        return;
    }
    if ((a->drag == D_MOVE || a->drag == D_RESIZE) && a->dragA < p->noteCount) {
        Note *n = &p->notes[a->dragA];
        int ptk = pat_ticks(a);
        if (a->drag == D_MOVE) {
            int dt = (x - in->startX) * DSFL_TICKS_PER_STEP / STEP_PX;
            int st = (a->dragB + dt + a->prSnap / 2) / a->prSnap * a->prSnap;
            if (st < 0) st = 0;
            if (st + n->len > ptk) st = ptk - n->len;
            int key = a->dragC - (y - in->startY) / KROW;
            key = key < 0 ? 0 : key > 127 ? 127 : key;
            if (key != a->dragC) key = scale_snap(a, key); /* moved up or down */
            if (st != n->start || key != n->key) {
                int oldKey = n->key;
                app_lock();
                n->start = (uint16_t)st;
                n->key = (uint8_t)key;
                app_unlock();
                if (key != oldKey && !(n->flags & NOTE_SLIDE)) act_audition(a, a->sel, key - DSFL_ROOT_KEY);
                ui_mark_all(a);
            }
        } else {
            int end = (touch_tick(a, x) + a->prSnap / 2) / a->prSnap * a->prSnap;
            int len = end - n->start;
            if (len < a->prSnap) len = a->prSnap;
            if (n->start + len > ptk) len = ptk - n->start;
            if (len != n->len) {
                app_lock();
                n->len = (uint16_t)len;
                app_unlock();
                a->prLastLen = len;
                ui_mark_all(a);
            }
        }
    }
}

#ifdef DSFL_PSP

void piano_grid(App *a)
{
    int cw = STEP_PX * a->prSnap / DSFL_TICKS_PER_STEP;
    if (!a->scalePick && cw > 0) psp_grid(GRID_X, GRID_Y, cw, KROW, GRID_W / cw, NROWS);
}
#endif

void piano_keys(App *a, Input *in)
{
    int step = (in->held & KEY_R) ? 12 : 1;
    if (a->scalePick) {
        if (in->down & KEY_B) {
            a->scalePick = 0;
            ui_mark_all(a);
        }
        return;
    }
    if ((in->held & KEY_Y) && (in->down & (KEY_UP | KEY_DOWN))) grid_change(a, (in->down & KEY_UP) ? 1 : -1, 0);
    if (a->prMarks && !(in->held & KEY_Y)) {
        int dt = ((in->rep & KEY_RIGHT) ? a->prSnap : 0) - ((in->rep & KEY_LEFT) ? a->prSnap : 0);
        int dk = ((in->rep & KEY_UP) ? step : 0) - ((in->rep & KEY_DOWN) ? step : 0);
        if (dt || dk) {
            move_marked(a, dt, dk, 0);
            ui_mark_all(a);
        }
        if (in->down & KEY_B) delete_marked(a);
    } else {
        if (in->rep & KEY_UP) {
            a->prLowKey += step;
            if (a->prLowKey > 127 - NROWS) a->prLowKey = 127 - NROWS;
            a->dirtyBot = 1;
        }
        if (in->rep & KEY_DOWN) {
            a->prLowKey -= step;
            if (a->prLowKey < 0) a->prLowKey = 0;
            a->dirtyBot = 1;
        }
        if ((in->down & KEY_B) && a->prSel >= 0 && a->prSel < a->proj.noteCount) {
            remove_note(a, a->prSel);
            a->prSel = -1;
            ui_mark_all(a);
        }
    }
    if (in->down & KEY_A) {
        a->prTool = (a->prTool + 1) % T_COUNT;
        if (a->prTool != T_SEL) pr_clear_marks(a);
        ui_mark_all(a);
    }
    if ((in->down & KEY_Y) && (in->held & KEY_L)) pr_copy(a);
    else if ((in->down & KEY_Y) && (in->held & KEY_R)) pr_paste(a);
    else if (in->down & KEY_Y) act_audition(a, a->sel, 0);
    if (a->tr.playing && !a->followLock && pr_pages(a) > 1 && a->tr.step / 16 != a->prPage && a->drag == D_NONE) {
        a->prPage = a->tr.step / 16;
        a->dirtyBot = 1;
    }
    if (a->prPage >= pr_pages(a)) a->prPage = 0;
}
