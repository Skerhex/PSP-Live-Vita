#include <nds.h>
#include <stdio.h>
#include <string.h>

#include "views.h"
#include "storage.h"
#include "audio_ds.h"
#include "ui.h"
#include "skin.h"

#ifdef DSFL_PSP
#define TAB_W 41
#else
#define TAB_W 52
#endif
#define ROW_Y0 34
#define ROW_H 14
#define BTN_Y 152

#ifdef DSFL_PSP
enum { TAB_FILE = 0, TAB_LOOK, TAB_SET, TAB_EXPORT, TAB_HELP, TABS };
static const char *k_tabs[TABS] = { "File", "Look", "Setup", "Export", "Help" };
#else
enum { TAB_FILE = 0, TAB_LOOK, TAB_SET, TAB_HELP, TABS };
static const char *k_tabs[TABS] = { "File", "Look", "Settings", "Help" };
#endif

static void tabbar(App *a, Surf *s)
{
    gfx_grad(s, 0, 0, GW, TITLE_H - 1, C_TITLE_TOP, C_TITLE_BOT);
    gfx_hline(s, 0, TITLE_H - 1, GW, C_BORDER);
    ui_fruit(s, 1, 1);
    for (int i = 0; i < TABS; i++) ui_button(s, 18 + i * (TAB_W + 2), 1, TAB_W, 13, k_tabs[i], a->menuTab == i);
    ui_close(s, GW - 7, 8);
}

static void draw_new(App *a, Surf *s);
static void touch_new(App *a, int x, int y);

#define ROWS 8
static const int k_fbx[5] = { 4, 52, 114, 162, 208 }, k_fbw[5] = { 46, 60, 46, 44, 44 };

static void file_clamp(App *a)
{
    int n = act_song_count(), maxS = n > ROWS ? n - ROWS : 0;
    if (a->fileSel >= n) a->fileSel = n - 1;
    if (a->fileSel < 0) a->fileSel = 0;
    if (a->fileSel < a->fileScroll) a->fileScroll = a->fileSel;
    if (a->fileSel >= a->fileScroll + ROWS) a->fileScroll = a->fileSel - ROWS + 1;
    if (a->fileScroll > maxS) a->fileScroll = maxS;
    if (a->fileScroll < 0) a->fileScroll = 0;
}

static void draw_file(App *a, Surf *s)
{
    char t[48];
    if (a->fileTpl) {
        draw_new(a, s);
        return;
    }
    file_clamp(a);
    snprintf(t, sizeof(t), "%s", a->proj.name[0] ? a->proj.name : "Untitled");
    if (gfx_text_w(F_BODY, t) <= 76) gfx_text(s, F_BODY, 6, 17, t, C_ACCENT);
    else gfx_text_fit(s, F_SMALL, 6, 19, 76, t, C_ACCENT);
#ifndef DSFL_PSP
    ui_button(s, 84, 17, 40, 16, "Wi-Fi", 0);
#endif
    ui_button(s, 128, 17, 58, 16, "Rename", 0);
    ui_button(s, 190, 17, 62, 16, "Save", 1);
    int n = act_song_count(), cur = act_song_current(a);
    if (!n) { gfx_text_c(s, F_SMALL, 0, GW, ROW_Y0 + 40, "No songs yet: Save keeps this one here", C_TEXT_DIM); }
    for (int r = 0; r < ROWS && a->fileScroll + r < n; r++) {
        int i = a->fileScroll + r;
        const SongInfo *si = act_song(i);
        int y = ROW_Y0 + r * ROW_H, sel = i == a->fileSel;
        ui_list_target(s, 2, y, GW - 10, ROW_H, r, ROWS, a->fileScroll, n);
        gfx_fill(s, 0, y, GW - 6, ROW_H, sel ? HEXC(0x626262) : (r & 1) ? HEXC(0x444444) : C_WIN);
        if (sel) gfx_fill(s, 0, y, 2, ROW_H, C_ACCENT);
        gfx_disc(s, 11, y + 7, 4, i == cur ? C_ACCENT : HEXC(0x8C6A4A));
        gfx_text_fit(s, F_BODY, 22, y, 104, si->name, C_TEXT);
        if (si->bpm > 0) snprintf(t, sizeof(t), "%d BPM  %d bar%s", si->bpm, si->bars, si->bars == 1 ? "" : "s");
        else t[0] = 0;
        gfx_text_fit(s, F_SMALL, 130, y + 1, 84, t, C_TEXT);
        if (i == cur) gfx_text_r(s, F_SMALL, GW - 9, y + 1, "open", C_ACCENT);
    }
    ui_scrollbar(s, GW - 5, ROW_Y0, 4, ROWS * ROW_H, a->fileScroll, ROWS, n);

    const SongInfo *si = act_song(a->fileSel);
    if (a->fileConfirm && si) {
        gfx_fill(s, 0, BTN_Y - 2, GW, 22, HEXC(0x3A2A2A));
        snprintf(t, sizeof(t), "Delete \"%s\"?", si->name);
        gfx_text_fit(s, F_SMALL, 6, BTN_Y + 2, 120, t, C_TEXT);
        ui_button(s, 130, BTN_Y, 58, 16, "Keep it", 0);
        ui_button(s, 192, BTN_Y, 60, 16, "Delete", 1);
        return;
    }
    static const char *lb[5] = { "Open", "Save new", "New...", "Delete", "Recover" };
    for (int k = 0; k < 5; k++) ui_button(s, k_fbx[k], BTN_Y, k_fbw[k], 16, lb[k], k == 0);
    if (!si) gfx_blend(s, k_fbx[0], BTN_Y, k_fbw[0], 16, C_WIN, 9);
    if (!si) gfx_blend(s, k_fbx[3], BTN_Y, k_fbw[3], 16, C_WIN, 9);
    if (!act_has_autosave()) gfx_blend(s, k_fbx[4], BTN_Y, k_fbw[4], 16, C_WIN, 9);
}

static void touch_file(App *a, int x, int y)
{
    if (a->fileTpl) {
        touch_new(a, x, y);
        return;
    }
    if (y >= 17 && y < 31 && x >= 190) {
        a->fileOpen = 0;
        act_song_save_ask(a, 0);
        ui_mark_all(a);
        return;
    }
    if (y >= 17 && y < 31 && x >= 128 && x < 186) {
        a->fileOpen = 0;
        kb_open(a, KB_PROJECT, 0);
        return;
    }
#ifndef DSFL_PSP
    if (y >= 17 && y < 31 && x >= 84 && x < 126) {
        act_web_open(a);
        return;
    }
#endif
    int n = act_song_count();
    if (y >= ROW_Y0 && y < ROW_Y0 + ROWS * ROW_H) {
        int i = a->fileScroll + (y - ROW_Y0) / ROW_H;
        if (i >= n) return;
        a->fileConfirm = 0;
        if (i == a->fileSel && a->frameNo - a->fileTapAt < 30) {
            a->fileOpen = 0;
            act_song_open(a, i);
            return;
        }
        a->fileSel = i;
        a->fileTapAt = a->frameNo;
        a->dirtyBot = 1;
        return;
    }
    if (y < BTN_Y || y >= BTN_Y + 18) return;
    const SongInfo *si = act_song(a->fileSel);
    if (a->fileConfirm) {
        if (x >= 192 && si) {
            a->fileConfirm = 0;
            act_song_delete(a, a->fileSel);
            file_clamp(a);
        } else if (x >= 130) a->fileConfirm = 0;
        ui_mark_all(a);
        return;
    }
    int k = -1;
    for (int j = 0; j < 5; j++)
        if (x >= k_fbx[j] && x < k_fbx[j] + k_fbw[j]) k = j;
    if (k == 0 && si) {
        a->fileOpen = 0;
        act_song_open(a, a->fileSel);
    } else if (k == 1) {
        a->fileOpen = 0;
        act_song_save_ask(a, 1);
    } else if (k == 2) {
        a->fileTpl = 1;
        a->tplSel = 0;
        a->tplScroll = 0;
        act_midi_count(1);
    } else if (k == 3 && si) a->fileConfirm = 1;
    else if (k == 4) {
        if (act_has_autosave()) {
            a->fileOpen = 0;
            act_load_autosave(a);
        } else app_status(a, "No autosave yet");
    }
    ui_mark_all(a);
}

static void drag_file(App *a, Input *in)
{
    if (a->fileTpl || in->startY < ROW_Y0 || in->startY >= ROW_Y0 + ROWS * ROW_H) return;
    if (in->tdown) {
        a->dragB = a->fileScroll;
        return;
    }
    int dy = in->ty - in->startY, n = act_song_count(), maxS = n > ROWS ? n - ROWS : 0;
    if (dy > -6 && dy < 6) return;
    int sc = a->dragB - dy / ROW_H;
    sc = sc < 0 ? 0 : sc > maxS ? maxS : sc;
    if (sc != a->fileScroll) {
        a->fileScroll = sc;
        a->fileTapAt = 0;
        a->dirtyBot = 1;
    }
}

#define NEW_ROWS ((BTN_Y - 2 - ROW_Y0) / ROW_H)

static int new_count(void) { return 2 + act_midi_count(0); }

static void new_clamp(App *a)
{
    int n = new_count();
    if (a->tplSel >= n) a->tplSel = n - 1;
    if (a->tplSel < 0) a->tplSel = 0;
    if (a->tplSel < a->tplScroll) a->tplScroll = a->tplSel;
    if (a->tplSel >= a->tplScroll + NEW_ROWS) a->tplScroll = a->tplSel - NEW_ROWS + 1;
    int maxS = n > NEW_ROWS ? n - NEW_ROWS : 0;
    if (a->tplScroll > maxS) a->tplScroll = maxS;
    if (a->tplScroll < 0) a->tplScroll = 0;
}

static void draw_new(App *a, Surf *s)
{
    gfx_text(s, F_BODY, 6, 17, "New project", C_ACCENT);
    int nm = act_midi_count(0);
    gfx_text_r(s, F_SMALL, 250, 19, nm ? "MIDI files: from data/midi" : "add .mid files to data/midi", C_TEXT_DIM);
    static const char *t[2] = { "Starter beat", "Tutorial: your first beat" }, *d[2] = { "drums ready", "~5 minutes" };
    int n = new_count();
    new_clamp(a);
    for (int r = 0; r < NEW_ROWS; r++) {
        int i = a->tplScroll + r, y = ROW_Y0 + r * ROW_H, sel = i == a->tplSel;
        if (i < n) ui_list_target(s, 2, y, GW - 4, ROW_H, r, NEW_ROWS, a->tplScroll, n);
        if (i >= n) {
            gfx_fill(s, 0, y, GW, ROW_H, C_WIN);
            continue;
        }
        gfx_fill(s, 0, y, GW, ROW_H, sel ? HEXC(0x626262) : (i & 1) ? HEXC(0x444444) : C_WIN);
        if (sel) gfx_fill(s, 0, y, 2, ROW_H, C_ACCENT);
        if (i < 2) {
            gfx_round(s, 6, y + 2, 10, 10, i == 0 ? HEXC(0x7FB7D6) : HEXC(0x7DD34F));
            gfx_text_fit(s, F_BODY, 22, y, 160, t[i], C_TEXT);
            gfx_text_fit(s, F_SMALL, 186, y + 1, 66, d[i], C_TEXT);
        } else {
            gfx_round(s, 6, y + 2, 10, 10, HEXC(0xF0A23C));
            const char *f = act_midi_name(i - 2);
            char b[48];
            snprintf(b, sizeof(b), "%.*s", (int)(strrchr(f, '.') ? strrchr(f, '.') - f : (long)strlen(f)), f);
            gfx_text_fit(s, F_BODY, 22, y, 180, b, C_TEXT);
            gfx_text_fit(s, F_SMALL, 206, y + 1, 46, "import", C_TEXT);
        }
    }
    if (n > NEW_ROWS) ui_scrollbar(s, GW - 4, ROW_Y0, 3, NEW_ROWS * ROW_H, a->tplScroll, NEW_ROWS, n);
    ui_button(s, 4, BTN_Y, 60, 16, "Back", 0);
    ui_button(s, 154, BTN_Y, 98, 16, a->tplSel == 1 ? "Start" : a->tplSel >= 2 ? "Import" : "Create", 1);
}

static void touch_new(App *a, int x, int y)
{
    if (y >= ROW_Y0 && y < ROW_Y0 + NEW_ROWS * ROW_H) {
        int i = a->tplScroll + (y - ROW_Y0) / ROW_H;
        if (i < new_count()) {
            a->tplSel = i;
            a->dirtyBot = 1;
        }
        return;
    }
    if (y < BTN_Y || y >= BTN_Y + 18) return;
    if (x < 65) {
        a->fileTpl = 0;
        ui_mark_all(a);
        return;
    }
    if (x < 153) return;
    a->fileOpen = 0;
    a->fileTpl = 0;
    if (a->tplSel == 0) act_new_project(a);
    else if (a->tplSel == 1) tut_start(a);
    else act_midi_import(a, a->tplSel - 2);
    ui_mark_all(a);
}

#define SET_Y0 19
#define SET_DY 17

static void opt_row(Surf *s, int y, const char *label, const char **opts, int n, int cur)
{
    gfx_text(s, F_SMALL, 6, y + 1, label, C_TEXT_DIM);
    for (int i = 0; i < n; i++) ui_button(s, 96 + i * 52, y, 50, 16, opts[i], i == cur);
}

#ifdef DSFL_PSP
/* Sound test: play every instrument on its own and write down how much signal the mixer got out of it.
   It tells "the instrument makes no signal" apart from "there is a signal and it cannot be heard". */
#define ST_MAX 9
#define ST_NOTE 36 /* frames a note is listened to */
#define ST_GAP 60 /* frames until the next one, so that the meter has fallen back */
static struct {
    int on, i, frame, n;
    uint8_t ch[ST_MAX];
    uint16_t level[ST_MAX];
} s_st;

static void sound_test_start(App *a)
{
    memset(&s_st, 0, sizeof(s_st));
    s_st.on = 1;
    /* one drum first, to compare with, then every instrument of the rack */
    for (int c = 0; c < a->proj.numChannels && !s_st.n; c++)
        if (a->proj.ch[c].type == CH_SAMPLER) s_st.ch[s_st.n++] = (uint8_t)c;
    for (int c = 0; c < a->proj.numChannels && s_st.n < ST_MAX; c++)
        if (a->proj.ch[c].type != CH_SAMPLER && a->proj.ch[c].type != CH_SLICER) s_st.ch[s_st.n++] = (uint8_t)c;
    audio_stop();
}

void sound_test_tick(App *a)
{
    if (!s_st.on || s_st.i >= s_st.n) return;
    if (!a->fileOpen || a->menuTab != TAB_SET) {
        s_st.on = 0;
        audio_stop();
        return;
    }
    if (s_st.frame == 0) audio_trigger(s_st.ch[s_st.i], 0);
    uint16_t pk = a->peaks[0][0] > a->peaks[0][1] ? a->peaks[0][0] : a->peaks[0][1];
    if (s_st.frame > 2 && s_st.frame <= ST_NOTE && pk > s_st.level[s_st.i]) s_st.level[s_st.i] = pk;
    if (s_st.frame == ST_NOTE) audio_stop();
    if (++s_st.frame >= ST_GAP) {
        s_st.frame = 0;
        s_st.i++;
        a->dirtyBot = 1;
    }
}

static void draw_sound_test(App *a, Surf *s)
{
    char t[64];
    gfx_text(s, F_SMALL, 6, 18, "SOUND TEST - you should hear one note per line", C_ACCENT);
    for (int k = 0; k < s_st.n; k++) {
        const Channel *c = &a->proj.ch[s_st.ch[k]];
        int y = 33 + k * 13;
        gfx_text_fit(s, F_SMALL, 6, y, 64, c->name, C_TEXT);
        gfx_text_fit(s, F_SMALL, 72, y, 56, chan_type_name(c), C_TEXT_DIM);
        snprintf(t, sizeof(t), "trk %d  vol %d%s", c->mixTrack, c->vol, engine_channel_audible(&a->proj, s_st.ch[k]) ? "" : "  MUTED");
        gfx_text_fit(s, F_SMALL, 130, y, 76, t, C_TEXT_DIM);
        if (k < s_st.i) {
            snprintf(t, sizeof(t), "signal %d%%", (s_st.level[k] * 100 + 32766) / 32767);
            gfx_text_r(s, F_SMALL, 250, y, t, s_st.level[k] ? C_ACCENT : C_REC);
        } else gfx_text_r(s, F_SMALL, 250, y, k == s_st.i ? "playing..." : "-", C_TEXT_DIM);
    }
    ui_button(s, 4, BTN_Y, 60, 16, "Back", 0);
    ui_button(s, 68, BTN_Y, 70, 16, "Again", s_st.i >= s_st.n);
}
#endif

void menu_settings_info(App *a, Surf *s)
{
    char t[64];
    int y = SET_Y0 + 6 * SET_DY + 3, v, f, m;
#ifdef DSFL_PSP
    if (s_st.on) return; /* the sound test has the whole page */
#endif
    ui_panel(s, 4, y, 248, 44);
    audio_cpu_split(&v, &f, &m);
#ifdef DSFL_PSP
    snprintf(t, sizeof(t), "PSP  |  333 MHz  |  audio %lu Hz", (unsigned long)audio_rate());
#else
    snprintf(t, sizeof(t), "%s  |  ARM9 %s  |  audio %lu Hz", isDSiMode() ? "DSi mode" : "DS mode", isDSiMode() ? "133 MHz" : "67 MHz",
            (unsigned long)audio_rate());
#endif
    gfx_text_fit(s, F_SMALL, 8, y + 2, 240, t, C_TEXT);
    snprintf(t, sizeof(t), "CPU %d%%   notes %d%%  effects %d%%  master %d%%", a->cpu, v, f, m);
    gfx_text_fit(s, F_SMALL, 8, y + 15, 240, t, a->cpu > 70 ? C_REC : C_ACCENT);
    snprintf(t, sizeof(t), "voices %d/%d   sample RAM %lu/%lu KB", audio_voices(), MIX_VOICES, (unsigned long)(audio_ram_used() / 1024),
            (unsigned long)(audio_ram_budget() / 1024));
    gfx_text_fit(s, F_SMALL, 8, y + 28, 240, t, C_TEXT);
    ui_rows(s, y, y + 44);
}

static void draw_settings(App *a, Surf *s)
{
    static const char *aud[2] = { "32 kHz", "Fast" }, *notes[3] = { "4", "6", "8" }, *met[3] = { "Soft", "Mid", "Loud" };
    static const char *aut[2] = { "Off", "3 min" }, *knob[3] = { "Slow", "Normal", "Fast" };
    int nv = audio_synth_voices();
#ifdef DSFL_PSP
    if (s_st.on) {
        draw_sound_test(a, s);
        return;
    }
    ui_button(s, 204, SET_Y0, 48, 16, "Test", 1);
#endif
    opt_row(s, SET_Y0, "AUDIO", aud, 2, audio_is_fast());
    opt_row(s, SET_Y0 + SET_DY, "NOTES / INSTR.", notes, 3, nv <= 4 ? 0 : nv <= 6 ? 1 : 2);
    opt_row(s, SET_Y0 + 2 * SET_DY, "METRONOME", met, 3, a->setMetro);
    opt_row(s, SET_Y0 + 3 * SET_DY, "AUTOSAVE", aut, 2, a->setAutosave);
    opt_row(s, SET_Y0 + 4 * SET_DY, "KNOB DRAG", knob, 3, a->setKnob);
    static const char *cin[2] = { "Off", "1 bar" };
    opt_row(s, SET_Y0 + 5 * SET_DY, "PAD COUNT-IN", cin, 2, a->setCountIn != 0);
    menu_settings_info(a, s);
}

static void touch_settings(App *a, int x, int y)
{
#ifdef DSFL_PSP
    if (s_st.on) {
        if (y >= BTN_Y && y < BTN_Y + 16 && x < 64) {
            s_st.on = 0;
            audio_stop();
        } else if (y >= BTN_Y && y < BTN_Y + 16 && x >= 68 && x < 138) sound_test_start(a);
        a->dirtyBot = 1;
        return;
    }
    if (y >= SET_Y0 && y < SET_Y0 + 16 && x >= 204) {
        sound_test_start(a);
        a->dirtyBot = 1;
        return;
    }
#endif
    int row = (y - SET_Y0) / SET_DY, i = (x - 96) / 52;
    if (y < SET_Y0 || row > 5 || x < 96 || i > 2) return;
    static const int nv[3] = { 4, 6, 8 };
    switch (row) {
    case 0:
        if (i < 2) act_set_audio(a, i, audio_synth_voices());
        break;
    case 1: act_set_audio(a, audio_is_fast(), nv[i]); break;
    case 2:
        a->setMetro = i;
        act_save_settings(a);
        break;
    case 3:
        if (i < 2) {
            a->setAutosave = i;
            act_save_settings(a);
        }
        break;
    case 4:
        a->setKnob = i;
        act_save_settings(a);
        break;
    case 5:
        if (i < 2) {
            a->setCountIn = i;
            act_save_settings(a);
        }
        break;
    }
    a->dirtyBot = 1;
}

static const uint8_t k_themeAt[SKIN_COUNT] = { SKIN_BETTER, SKIN_GREY, SKIN_CLASSIC, SKIN_DARK, SKIN_GAMEBOY, SKIN_CANDY, SKIN_MINE };
#define LK_THEME_Y 29
#define LK_VIS_Y 52
#define LK_ROLE_Y 84
#define LK_GRID_Y 110
#define LK_CELL_W 31
#define LK_CELL_H 11

static Col raw(uint32_t h) { return (Col)(HEXC(h) & 0x7FFF); }

static void draw_look(App *a, Surf *s)
{
    static const char *tn[SKIN_COUNT] = { "Better", "Grey", "Live", "Dark", "GBoy", "Candy", "Mine" };
    static const char *vis[3] = { "Off", "Spectrum", "Wave" };
    gfx_text(s, F_SMALL, 6, 17, "THEME", C_TEXT_DIM);
    for (int i = 0; i < SKIN_COUNT; i++) ui_button(s, 4 + i * 42, LK_THEME_Y, 40, 16, tn[i], a->setSkin == k_themeAt[i]);
    gfx_text(s, F_SMALL, 6, LK_VIS_Y + 1, "VISUALIZER", C_TEXT_DIM);
    for (int i = 0; i < 3; i++) ui_button(s, 96 + i * 52, LK_VIS_Y, 50, 16, vis[i], a->setVis == i);
    gfx_text(s, F_SMALL, 6, 71, "MY THEME", C_TEXT_DIM);
    gfx_text_r(s, F_SMALL, 250, 71, "tap a part, then a colour", C_TEXT_DIM);
    for (int r = 0; r < ROLE_COUNT; r++) {
        int x = 4 + r * 42, sel = r == a->lookRole;
        gfx_round(s, x, LK_ROLE_Y, 40, 13, sel ? C_ACCENT : C_BORDER);
        ui_target(s, x, LK_ROLE_Y, 40, 13);
        gfx_fill(s, x + 2, LK_ROLE_Y + 2, 36, 9, raw(skin_mine(r)));
        gfx_text_c(s, F_SMALL, x, 40, LK_ROLE_Y + 13, k_roleName[r], sel ? C_ACCENT : C_TEXT_DIM);
    }
    for (int i = 0; i < SKIN_SWATCHES; i++) {
        int x = 4 + (i % 8) * LK_CELL_W, y = LK_GRID_Y + (i / 8) * LK_CELL_H;
        gfx_fill(s, x, y, LK_CELL_W - 1, LK_CELL_H - 1, raw(k_swatch[i]));
        ui_target(s, x, y, LK_CELL_W - 1, LK_CELL_H - 1);
        if (k_swatch[i] == skin_mine(a->lookRole)) gfx_rect(s, x, y, LK_CELL_W - 1, LK_CELL_H - 1, C_ACCENT);
    }
}

static void touch_look(App *a, int x, int y)
{
    if (y >= LK_THEME_Y && y < LK_THEME_Y + 15 && x >= 4) {
        int i = (x - 4) / 42;
        if (i < SKIN_COUNT) act_set_skin(a, k_themeAt[i]);
    } else if (y >= LK_VIS_Y && y < LK_VIS_Y + 15 && x >= 96) {
        int i = (x - 96) / 52;
        if (i < 3) act_set_vis(a, i);
    } else if (y >= LK_ROLE_Y && y < LK_ROLE_Y + 22 && x >= 4) {
        int r = (x - 4) / 42;
        if (r < ROLE_COUNT) a->lookRole = r;
    } else if (y >= LK_GRID_Y && y < LK_GRID_Y + 4 * LK_CELL_H && x >= 4) {
        int i = (y - LK_GRID_Y) / LK_CELL_H * 8 + (x - 4) / LK_CELL_W;
        if (i >= 0 && i < SKIN_SWATCHES && (x - 4) / LK_CELL_W < 8) {
            if (a->setSkin != SKIN_MINE) skin_copy_to_mine(a->setSkin == SKIN_GAMEBOY ? SKIN_CLASSIC : a->setSkin);
            skin_set_mine(a->lookRole, k_swatch[i]);
            act_set_skin(a, SKIN_MINE);
        }
    }
    ui_mark_all(a);
}

#ifdef DSFL_PSP
/* past the last row the arrows can see: move the list on by one */
void menu_scroll(App *a, int d)
{
    if (a->menuTab != TAB_FILE || !d) return;
    if (a->fileTpl) a->tplSel = d > 0 ? a->tplScroll + NEW_ROWS : a->tplScroll - 1;
    else {
        a->fileSel = d > 0 ? a->fileScroll + ROWS : a->fileScroll - 1;
        a->fileConfirm = 0;
    }
}
#endif

#ifdef DSFL_PSP
#define EX_MODE_Y 22
#define EX_WAV_Y 48
#define EX_STEMS_Y 92

static void draw_export(App *a, Surf *s)
{
    gfx_text(s, F_SMALL, 8, EX_MODE_Y + 2, "WHAT", C_TEXT_DIM);
    ui_button(s, 56, EX_MODE_Y, 92, 16, "This pattern", !a->proj.songMode);
    ui_button(s, 152, EX_MODE_Y, 92, 16, "Whole song", a->proj.songMode);
    ui_button(s, 16, EX_WAV_Y, 224, 24, "Export WAV (the full mix)", 1);
    gfx_text_c(s, F_SMALL, 0, GW, EX_WAV_Y + 27, "one stereo file", C_TEXT_DIM);
    ui_button(s, 16, EX_STEMS_Y, 224, 24, "Export stems", 0);
    gfx_text_c(s, F_SMALL, 0, GW, EX_STEMS_Y + 27, "a folder with one WAV per channel", C_TEXT_DIM);
    gfx_text_c(s, F_SMALL, 0, GW, 140, "Files go to PSP/GAME/PSP-Live/data/exports", C_TEXT);
    gfx_text_c(s, F_SMALL, 0, GW, 154, "Copy them to a computer by USB", C_TEXT_DIM);
}

static void touch_export(App *a, int x, int y)
{
    if (y >= EX_MODE_Y && y < EX_MODE_Y + 16 && x >= 56) {
        int song = x >= 150;
        if (song != a->proj.songMode) {
            if (a->tr.playing) audio_stop();
            a->proj.songMode = (uint8_t)song;
            a->undoStale = 1;
        }
        ui_mark_all(a);
    } else if (x >= 16 && x < 240 && y >= EX_WAV_Y && y < EX_WAV_Y + 24) {
        a->fileOpen = 0;
        act_export_wav(a);
    } else if (x >= 16 && x < 240 && y >= EX_STEMS_Y && y < EX_STEMS_Y + 24) {
        a->fileOpen = 0;
        act_export_stems(a);
    }
}
#endif

void menu_draw(App *a, Surf *s)
{
    gfx_fill(s, 0, 0, GW, DOCK_Y, C_WIN);
    tabbar(a, s);
    if (a->menuTab == TAB_FILE) draw_file(a, s);
    else if (a->menuTab == TAB_LOOK) draw_look(a, s);
    else if (a->menuTab == TAB_SET) draw_settings(a, s);
#ifdef DSFL_PSP
    else if (a->menuTab == TAB_EXPORT) draw_export(a, s);
#endif
    else help_draw(a, s);
}

int menu_tick(App *a, Surf *s)
{
    if (a->menuTab == TAB_HELP) return help_tick(a, s);
    if (a->menuTab == TAB_SET && (a->frameNo & 15) == 0) {
        menu_settings_info(a, s);
        return 1;
    }
    return 0;
}

static void set_tab(App *a, int t)
{
#ifdef DSFL_PSP
    if (t == TAB_HELP) { /* the full-screen guide takes the place of the Help tab */
        a->fileOpen = 0;
        a->fileTpl = 0;
        guide_open(a);
        ui_mark_all(a);
        return;
    }
#endif
    a->menuTab = t;
    a->fileTpl = 0;
    if (t == TAB_FILE) {
        act_songs_refresh();
        a->fileConfirm = 0;
    }
    ui_mark_all(a);
}

void menu_touch(App *a, Input *in)
{
    if (a->menuTab == TAB_FILE) drag_file(a, in);
    if (!in->tdown) return;
    int x = in->tx, y = in->ty;
    if (y < TITLE_H) {
        if (x >= GW - 22) {
            a->fileOpen = 0;
            a->fileTpl = 0;
            ui_mark_all(a);
        } else if (x >= 18 && x < 18 + TABS * (TAB_W + 2)) set_tab(a, (x - 18) / (TAB_W + 2));
        return;
    }
    if (a->menuTab == TAB_FILE) touch_file(a, x, y);
    else if (a->menuTab == TAB_LOOK) touch_look(a, x, y);
    else if (a->menuTab == TAB_SET) touch_settings(a, x, y);
#ifdef DSFL_PSP
    else if (a->menuTab == TAB_EXPORT) touch_export(a, x, y);
#endif
    else help_touch(a, x, y);
}

void menu_keys(App *a, Input *in)
{
    if (a->menuTab == TAB_HELP) {
        help_keys(a, in);
        return;
    }
    if (a->menuTab == TAB_FILE && a->fileTpl) {
        if (in->rep & (KEY_UP | KEY_DOWN)) {
            int n = new_count();
            a->tplSel = (a->tplSel + ((in->rep & KEY_UP) ? n - 1 : 1)) % n;
            new_clamp(a);
            a->dirtyBot = 1;
        }
        if (in->down & KEY_A) {
            touch_new(a, 200, BTN_Y + 2);
            return;
        }
        if (in->down & KEY_B) {
            touch_new(a, 10, BTN_Y + 2);
            return;
        }
    } else if (a->menuTab == TAB_FILE) {
        int n = act_song_count();
        if (n && (in->rep & KEY_UP)) {
            a->fileSel = (a->fileSel + n - 1) % n;
            a->fileConfirm = 0;
            file_clamp(a);
            a->dirtyBot = 1;
        }
        if (n && (in->rep & KEY_DOWN)) {
            a->fileSel = (a->fileSel + 1) % n;
            a->fileConfirm = 0;
            file_clamp(a);
            a->dirtyBot = 1;
        }
        if (n && (in->down & KEY_A) && !a->fileConfirm) {
            a->fileOpen = 0;
            act_song_open(a, a->fileSel);
            return;
        }
    }
    if (in->down & KEY_R) set_tab(a, (a->menuTab + 1) % TABS);
}
