#include <nds.h>
#ifdef DSFL_PSP
#include "pspscreen.h"
#endif
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>

#include "app.h"
#include "audio_ds.h"
#include "export.h"
#include "engine.h"
#include "project.h"
#include "storage.h"
#include "ui.h"
#include "views.h"
#ifdef DSFL_PSP
#include "rec.h"
#endif
#include "wav.h"
#include "instr.h"
#include "skin.h"
#include "net.h"
#include "web.h"
#include "midi_import.h"
#include "history.h"
#include "syrum_host.h"

static App s_app;

void app_status(App *a, const char *msg)
{
    snprintf(a->status, sizeof(a->status), "%.60s", msg);
    a->statusTimer = 60 * 2;
    a->dirtyBar = 1;
}

/* a synth that will not be heard, and why: the usual surprise is an instrument with nothing written for it */
static void say_silent(App *a)
{
    const Project *p = &a->proj;
    for (int c = 0; c < p->numChannels; c++) {
        int t = p->ch[c].type, written = 0, placed = 0;
        if (t != CH_SYNTH && t != CH_ROMPLER && t != CH_DRAW && t != CH_SYRUM) continue;
        for (int pt = 0; pt < DSFL_PATTERNS; pt++) {
            int has = p->notesIn[pt][c] != 0;
            for (int i = 0; !has && i < p->pat[pt].lenSteps; i++) has = p->pat[pt].steps[c][i].on != 0;
            if (!has || (!p->songMode && pt != p->curPat)) continue;
            written = 1;
            for (int k = 0; k < DSFL_MAX_CLIPS; k++)
                if (p->clips[k].used && !(p->clips[k].flags & CLIP_AUDIO) && p->clips[k].pat == pt) placed = 1;
        }
        char m[64];
        if (!written && engine_in_rack(p, p->curPat, c)) snprintf(m, sizeof(m), "%s has no notes: piano roll", p->ch[c].name);
        else if (written && p->songMode && !placed) snprintf(m, sizeof(m), "%s: put the pattern in the playlist", p->ch[c].name);
        else continue;
        app_status(a, m);
        return;
    }
}

void act_play_toggle(App *a)
{
    if (a->tr.playing) audio_stop();
    else if (a->view == VIEW_LIVE) act_live_play(a);
    else {
        int count = a->setCountIn && a->padRec && a->view == VIEW_PADS;
        audio_play_ex(count, a->proj.songMode ? a->proj.playFrom : 0);
        if (count) app_status(a, "Count-in: 1 bar...");
        else if (a->proj.songMode && a->proj.playFrom > 0) {
            char m[40];
            snprintf(m, sizeof(m), "Playing from bar %d", a->proj.playFrom + 1);
            app_status(a, m);
        } else say_silent(a);
    }
    ui_mark_all(a);
}

#define BNC_MAGIC 0x42465344u
typedef struct {
    uint32_t magic, version, chSize, stepSize, noteSize, pats, steps, notes;
} BounceHdr;

static void bounce_paths(App *a, int ch, char *wav, int len)
{
    char base[16];
    int j = 0;
    for (const char *s = a->proj.ch[ch].name; *s && j < 10; s++)
        base[j++] = (char)(((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9')) ? *s : '_');
    base[j] = 0;
    if (!j) snprintf(base, sizeof(base), "ch%d", ch + 1);
    for (int n = 1; n < 1000; n++) {
        snprintf(wav, len, "%s/bounces/%s_%02d.wav", storage_root(), base, n);
        FILE *f = fopen(wav, "rb");
        if (!f) return;
        fclose(f);
    }
}

int rk_n(const App *a)
{
    uint8_t r[DSFL_RACK];
    return engine_rack(&a->proj, a->proj.curPat, r);
}

int rk_ch(const App *a, int row)
{
    uint8_t r[DSFL_RACK];
    int n = engine_rack(&a->proj, a->proj.curPat, r);
    return row >= 0 && row < n ? r[row] : -1;
}

int rk_row(const App *a, int ch)
{
    uint8_t r[DSFL_RACK];
    int n = engine_rack(&a->proj, a->proj.curPat, r);
    for (int i = 0; i < n; i++)
        if (r[i] == ch) return i;
    return -1;
}

void rk_show(App *a, int ch)
{
    int row = rk_row(a, ch);
    if (row < 0) return;
    if (row < a->rackScroll) a->rackScroll = row;
    if (row >= a->rackScroll + 8) a->rackScroll = row - 7;
}

/* What the channels looked like a frame ago: an edit to one that other patterns share gives them a copy. */
static Channel s_was[DSFL_CHANNELS];
static uint8_t s_wasSyr[DSFL_SYR_PATCHES][DSFL_SYR_BYTES];
static int s_wasN, s_wasPat = -1, s_wasRow;

void act_rack_resync(App *a)
{
    Project *p = &a->proj;
    s_wasPat = p->curPat;
    engine_rack_seed(p, p->curPat, 0);
    if (rk_row(a, a->sel) < 0) {
        int n = rk_n(a);
        a->sel = rk_ch(a, s_wasRow < n ? s_wasRow : n - 1);
        if (a->sel < 0) a->sel = 0;
    }
    s_wasRow = rk_row(a, a->sel);
    s_wasN = p->numChannels;
    memcpy(s_was, p->ch, sizeof(s_was));
    memcpy(s_wasSyr, p->syrum, sizeof(s_wasSyr));
}

static int channel_changed(const Project *p, int c)
{
    Channel x = s_was[c], y = p->ch[c];
    x.pats = y.pats = 0; /* where it sits and what is being listened to alone are not edits to the sound */
    x.line = y.line = 0;
    x.solo = y.solo = 0;
    if (memcmp(&x, &y, sizeof(x))) return 1;
    int k = y.patch % DSFL_SYR_PATCHES;
    return y.type == CH_SYRUM && memcmp(s_wasSyr[k], p->syrum[k], DSFL_SYR_BYTES) != 0;
}

void act_rack_tick(App *a)
{
    Project *p = &a->proj;
    if (s_wasPat != p->curPat) { /* another pattern: a new one copies the rack it was opened from */
        engine_rack_seed(p, p->curPat, s_wasPat < 0 ? 0 : s_wasPat);
        if (rk_row(a, a->sel) < 0) {
            int n = rk_n(a);
            a->sel = rk_ch(a, s_wasRow >= 0 && s_wasRow < n ? s_wasRow : 0);
        }
        a->rackScroll = 0;
        rk_show(a, a->sel);
        act_rack_resync(a);
        return;
    }
    for (int c = 0; c < s_wasN && c < p->numChannels; c++) {
        if (!channel_changed(p, c)) continue;
        Channel before = s_was[c];
        before.solo = p->ch[c].solo;
        app_lock();
        int n = engine_rack_split(p, p->curPat, c, &before, s_wasSyr[before.patch % DSFL_SYR_PATCHES]);
        app_unlock();
        char err[48];
        if (n >= 0 && !audio_setup_channel(n, err, sizeof(err)) && err[0]) app_status(a, err);
        if (n == -2) app_status(a, "No room left: this changes the other patterns too");
    }
    act_rack_resync(a);
}

static void bak_path(const char *wav, char *out, int len) { snprintf(out, len, "%.*s.bak", (int)strlen(wav) - 4, wav); }

int act_is_bounced(App *a, int ch)
{
    if (ch < 0 || ch >= a->proj.numChannels) return 0;
    const Channel *c = &a->proj.ch[ch];
    if (c->type != CH_SLICER || !strstr(c->samplePath, "/bounces/")) return 0;
    char bp[DSFL_PATH_MAX + 8];
    bak_path(c->samplePath, bp, sizeof(bp));
    FILE *f = fopen(bp, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static void bounce_progress(int pct, void *u)
{
    (void)u;
    Surf *s = &g_bot;
    gfx_blend(s, 0, 0, GW, GH, HEXC(0x000000), 8);
    ui_window(s, 38, 70, 180, 52, "Rendering to audio");
    gfx_fill(s, 48, 94, 160, 10, HEXC(0x191919));
    gfx_fill(s, 48, 94, pct * 160 / 100, 10, C_ACCENT);
    char b[8];
    sprintf(b, "%d%%", pct);
    gfx_text_c(s, F_SMALL, 48, 160, 105, b, C_TEXT);
    ui_present(1, 0);
}

static void act_bounce(App *a, int ch)
{
    Project *p = &a->proj;
    if (!storage_ok()) {
        app_status(a, "No SD card - can't render");
        return;
    }
    if (p->ch[ch].type == CH_SLICER && strstr(p->ch[ch].samplePath, "/bounces/")) {
        app_status(a, "Already rendered");
        return;
    }
    int pats[DSFL_PATTERNS], np = 0;
    for (int pt = 0; pt < DSFL_PATTERNS; pt++)
        if (bounce_has_part(p, ch, pt)) pats[np++] = pt;
    if (!np) {
        app_status(a, "Nothing to render on this channel");
        return;
    }
    audio_stop();
    char wav[DSFL_PATH_MAX], bp[DSFL_PATH_MAX + 8], err[48];
    uint32_t seg[DSFL_PATTERNS];
    bounce_paths(a, ch, wav, sizeof(wav));
    if (!audio_bounce(ch, wav, pats, np, seg, bounce_progress, a, err, sizeof(err))) {
        app_status(a, err);
        ui_mark_all(a);
        return;
    }
    bak_path(wav, bp, sizeof(bp));
    FILE *f = fopen(bp, "wb");
    int nn = 0;
    for (int i = 0; i < p->noteCount; i++)
        if (p->notes[i].ch == ch) nn++;
    int syr = p->ch[ch].type == CH_SYRUM;
    BounceHdr h = { BNC_MAGIC, syr ? 2u : 1u, sizeof(Channel), sizeof(Step), sizeof(Note), DSFL_PATTERNS, DSFL_MAX_STEPS, (uint32_t)nn };
    int ok = f && fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(&p->ch[ch], sizeof(Channel), 1, f) == 1;
    for (int pt = 0; ok && pt < DSFL_PATTERNS; pt++) ok = fwrite(p->pat[pt].steps[ch], sizeof(Step), DSFL_MAX_STEPS, f) == DSFL_MAX_STEPS;
    for (int i = 0; ok && i < p->noteCount; i++)
        if (p->notes[i].ch == ch) ok = fwrite(&p->notes[i], sizeof(Note), 1, f) == 1;
    if (ok && syr) ok = fwrite(p->syrum[p->ch[ch].patch % DSFL_SYR_PATCHES], DSFL_SYR_BYTES, 1, f) == 1;
    if (f && fclose(f) != 0) ok = 0;
    if (!ok) {
        remove(bp);
        app_status(a, "Couldn't save the render backup");
        ui_mark_all(a);
        return;
    }

    pr_clear_marks(a);
    app_lock();
    for (int pt = 0; pt < DSFL_PATTERNS; pt++) engine_clear_channel(p, pt, ch);
    Channel *c = &p->ch[ch];
    c->type = CH_SLICER;
    c->kit = KIT_NONE;
    c->flags = CH_FLAG_BOUNCE;
    c->pitch = 0;
    c->fine = 0;
    c->drive = 0;
    c->srcBpm = 0;
    c->arpMode = 0;
    c->preset = 0;
    memset(c->prm, 0, SP_COUNT);
    c->prm[SP_SUS] = 127;
    c->prm[SP_REL] = 4;
    c->prm[SP_CUT] = 127;
    snprintf(c->samplePath, DSFL_PATH_MAX, "%s", wav);
    c->nSlices = (uint8_t)np;
    for (int i = 0; i < DSFL_SLICES; i++) c->slice[i] = i < np ? seg[i] : 0;
    for (int i = 0; i < np; i++) {
        Note n = { 0, (uint16_t)(p->pat[pats[i]].lenSteps * DSFL_TICKS_PER_STEP), (uint8_t)(DSFL_ROOT_KEY + i), 127, (uint8_t)ch,
            (uint8_t)pats[i], 0, { 0, 0, 0 } };
        engine_note_add(p, &n);
    }
    engine_rebuild_cache(p);
    app_unlock();
    act_rack_resync(a);
    audio_setup_channel(ch, err, sizeof(err));
    char m[64];
    snprintf(m, sizeof(m), "Rendered %d pattern%s to audio (L+B = undo)", np, np > 1 ? "s" : "");
    app_status(a, m);
    ui_mark_all(a);
}

static void act_unbounce(App *a, int ch)
{
    Project *p = &a->proj;
    char bp[DSFL_PATH_MAX + 8], err[48];
    bak_path(p->ch[ch].samplePath, bp, sizeof(bp));
    FILE *f = fopen(bp, "rb");
    BounceHdr h;
    if (!f || fread(&h, sizeof(h), 1, f) != 1 || h.magic != BNC_MAGIC || h.version > 2 || h.chSize != sizeof(Channel) ||
            h.stepSize != sizeof(Step) || h.noteSize != sizeof(Note) || h.pats != DSFL_PATTERNS || h.steps != DSFL_MAX_STEPS) {
        if (f) fclose(f);
        app_status(a, "Render backup missing or from another version");
        return;
    }
    static Channel c;
    static Step st[DSFL_PATTERNS][DSFL_MAX_STEPS];
    int ok = fread(&c, sizeof(c), 1, f) == 1;
    for (int pt = 0; ok && pt < DSFL_PATTERNS; pt++) ok = fread(st[pt], sizeof(Step), DSFL_MAX_STEPS, f) == DSFL_MAX_STEPS;
    if (!ok) {
        fclose(f);
        app_status(a, "Render backup is damaged");
        return;
    }
    if (c.type == CH_SYRUM) {
        uint8_t r[DSFL_RACK];
        for (int pt = 0; pt < DSFL_PATTERNS; pt++) {
            int n = engine_rack(p, pt, r);
            for (int i = 0; engine_in_rack(p, pt, ch) && i < n; i++)
                if (r[i] != ch && p->ch[r[i]].type == CH_SYRUM) {
                    fclose(f);
                    app_status(a, "One live Syrum per pattern: render the other one first");
                    return;
                }
        }
    }
    audio_stop();
    pr_clear_marks(a);
    app_lock();
    for (int pt = 0; pt < DSFL_PATTERNS; pt++) engine_clear_channel(p, pt, ch);
    uint8_t vol = p->ch[ch].vol, mt = p->ch[ch].mixTrack;
    int8_t pan = p->ch[ch].pan;
    uint8_t mute = p->ch[ch].mute, solo = p->ch[ch].solo;
    c.pats = p->ch[ch].pats;
    c.line = p->ch[ch].line;
    c.patch = p->ch[ch].type == CH_SYRUM ? p->ch[ch].patch : (uint8_t)(c.patch % DSFL_SYR_PATCHES);
    if (c.type == CH_SYRUM) {
        int k = engine_syrum_patch_free(p);
        c.patch = (uint8_t)(k < 0 ? 0 : k);
    }
    p->ch[ch] = c;
    p->ch[ch].vol = vol;
    p->ch[ch].pan = pan;
    p->ch[ch].mixTrack = mt;
    p->ch[ch].mute = mute;
    p->ch[ch].solo = solo;
    for (int pt = 0; pt < DSFL_PATTERNS; pt++) memcpy(p->pat[pt].steps[ch], st[pt], sizeof(st[pt]));
    int lost = 0;
    for (uint32_t i = 0; i < h.notes; i++) {
        Note n;
        if (fread(&n, sizeof(n), 1, f) != 1) break;
        n.ch = (uint8_t)ch;
        if (engine_note_add(p, &n) < 0) lost++;
    }
    if (h.version == 2 && fread(p->syrum[p->ch[ch].patch], DSFL_SYR_BYTES, 1, f) != 1) syrum_host_default_patch(p, p->ch[ch].patch);
    engine_rebuild_cache(p);
    app_unlock();
    fclose(f);
    act_rack_resync(a);
    audio_setup_channel(ch, err, sizeof(err));
    app_status(a, lost ? "Unrendered (some notes didn't fit)" : "Unrendered: the instrument is back");
    ui_mark_all(a);
}

void act_channel_menu(App *a, int ch, int cmd)
{
    Project *p = &a->proj;
    if (ch < 0 || ch >= p->numChannels) return;
    if (cmd != CM_RENAME && cmd != CM_PLUGIN) pr_clear_marks(a);
    switch (cmd) {
    case CM_PLUGIN:
        act_select_channel(a, ch);
        a->plugOpen = 1;
        ui_mark_all(a);
        return;
    case CM_RENAME: kb_open(a, KB_CHANNEL, ch); return;
    case CM_DUP: {
        if (p->ch[ch].type == CH_SYRUM) {
            app_status(a, "One live Syrum per project: render it to audio first");
            break;
        }
        if (p->numChannels >= DSFL_CHANNELS || rk_n(a) >= DSFL_RACK) {
            app_status(a, "Channel rack is full (16)");
            break;
        }
        audio_stop();
        app_lock();
        int d = engine_channel_dup(p, ch);
        if (d >= 0) { /* the copy belongs to this pattern only, right under the original */
            int line = p->ch[ch].line;
            for (int i = 0; i < p->numChannels; i++)
                if (i != d && p->ch[i].line > line && p->ch[i].line < 255) p->ch[i].line++;
            p->ch[d].line = (uint8_t)(line < 255 ? line + 1 : line);
            p->ch[d].pats = (uint16_t)(1u << p->curPat);
            for (int pt = 0; pt < DSFL_PATTERNS; pt++)
                if (pt != p->curPat) engine_clear_channel(p, pt, d);
            engine_rebuild_cache(p);
        }
        app_unlock();
        audio_channels_shifted(d);
        act_rack_resync(a);
        act_select_channel(a, d);
        rk_show(a, d);
        app_status(a, "Channel duplicated");
        break;
    }
    case CM_BOUNCE:
        if (act_is_bounced(a, ch)) act_unbounce(a, ch);
        else act_bounce(a, ch);
        return;
    case CM_CLEAR:
        app_lock();
        engine_clear_channel(p, p->curPat, ch);
        engine_rebuild_cache(p);
        app_unlock();
        app_status(a, "Steps + notes cleared  (L+B = undo)");
        break;
    case CM_DELETE: { /* out of this pattern's rack; the sound leaves the song when no other rack holds it */
        int row = rk_row(a, ch);
        if (row < 0 || rk_n(a) <= 1) {
            app_status(a, "Can't delete the last channel");
            break;
        }
        int gone = !(p->ch[ch].pats & ~(1u << p->curPat));
        if (gone) audio_stop();
        app_lock();
        int r = engine_rack_remove(p, p->curPat, ch);
        app_unlock();
        if (r == 1) audio_channels_shifted(ch);
        int n = rk_n(a);
        a->sel = rk_ch(a, row < n ? row : n - 1);
        if (a->rackScroll > 0 && a->rackScroll + 8 > n + 1) a->rackScroll = n > 7 ? n - 7 : 0;
        act_rack_resync(a);
        a->prSel = a->plSel = -1;
        a->plBrushAudio = -1;
        a->plugOpen = 0;
        a->tweak = 0;
        app_status(a, "Channel deleted  (L+B = undo)");
        break;
    }
    }
    ui_mark_all(a);
}

void act_audition(App *a, int ch, int semis)
{
    (void)a;
    audio_trigger(ch, semis);
}

void act_select_channel(App *a, int ch)
{
    if (ch < 0 || ch >= a->proj.numChannels) return;
    if (ch == a->sel) return;
    if (ch != a->sel) {
        a->prSel = -1;
        pr_clear_marks(a);
    }
    a->sel = ch;
    ui_mark_all(a);
}

void act_set_view(App *a, View v)
{
    if (v == a->view) return;
    if (a->view == VIEW_BROWSER && v != VIEW_BROWSER && v != VIEW_PLAYLIST && v != VIEW_LIVE) a->brTarget = 0;
    if (a->view == VIEW_BROWSER) a->brBack = 0;
    a->picker = 0;
    a->stepEd = 0;
    a->dd = 0;
    a->scalePick = 0;
    a->recWin = 0;
    if (a->view == VIEW_PADS) {
        a->padHeld = a->padKey = -1;
        audio_set_repeat(-1, 0, 0);
        if (a->chHeld >= 0) {
            for (int i = 0; i < a->chN; i++) audio_hold(a->sel, a->chSemis[i], 0, 0);
            a->chHeld = -1;
        }
        if (!a->xyLatch) {
            a->xyActive = 0;
            audio_set_xy(0, 175, 70, 0);
        }
    }
    if (a->plugOpen) {
        a->plugOpen = 0;
        a->tweak = 0;
    }
    a->view = v;
    a->drag = 0;
    a->graphMode = 0;
    if (v == VIEW_BROWSER) browser_enter(a);
    ui_mark_all(a);
}

void act_set_pattern(App *a, int pat)
{
    if (pat < 0 || pat >= DSFL_PATTERNS) return;
    a->proj.curPat = (uint8_t)pat;
    act_rack_tick(a);
    pr_clear_marks(a);
    a->rackPage = a->prPage = 0;
    a->prSel = -1;
    a->plBrush = pat;
    a->plBrushAudio = -1;
    app_status(a, a->proj.pat[pat].name);
    ui_mark_all(a);
}

int act_load_sample(App *a, int ch, const char *path)
{
    char err[48];
    Channel *c = &a->proj.ch[ch];
    if (c->type == CH_SLICER) {
        audio_slicer_off(ch);
    } else if (c->type != CH_SAMPLER) {
        app_lock();
        c->type = CH_SAMPLER;
        c->kit = KIT_NONE;
        c->flags = 0;
        app_unlock();
        audio_setup_channel(ch, err, sizeof(err));
    }
    if (audio_load_wav(ch, path, err, sizeof(err))) {
        snprintf(a->proj.ch[ch].samplePath, DSFL_PATH_MAX, "%s", path);
        const char *bn = strrchr(path, '/');
        bn = bn ? bn + 1 : path;
        char nm[DSFL_NAME_MAX];
        int i = 0;
        for (; bn[i] && bn[i] != '.' && i < DSFL_NAME_MAX - 1; i++) nm[i] = bn[i];
        nm[i] = 0;
        if (i) memcpy(a->proj.ch[ch].name, nm, sizeof(nm));
        ui_mark_all(a);
        return 1;
    }
    if (!audio_is_custom(ch)) a->proj.ch[ch].samplePath[0] = 0;
    char msg[64];
    snprintf(msg, sizeof(msg), "%s: %s", a->proj.ch[ch].name, err);
    app_status(a, msg);
    return 0;
}

static void apply_bank(Channel *c, int bank, int inst)
{
    instr_apply_rom(c, 0);
    const char *nm = audio_bank_inst(bank, inst);
    snprintf(c->samplePath, DSFL_PATH_MAX, "%s/%s", audio_bank_name(bank), nm);
    c->preset = (uint8_t)inst;
    const uint8_t *bp = audio_bank_params(bank, inst);
    if (bp) {
        c->prm[SP_ATK] = bp[0];
        c->prm[SP_DEC] = bp[1];
        c->prm[SP_SUS] = bp[2];
        c->prm[SP_REL] = bp[3];
        c->prm[SP_CUT] = bp[4];
    }
    const char *w = nm;
    if (w[0] >= '0' && w[0] <= '9' && w[1] >= '0' && w[1] <= '9' && w[2] >= '0' && w[2] <= '9' && w[3] == ' ') w += 4;
    char first[DSFL_NAME_MAX] = "", last[DSFL_NAME_MAX] = "";
    const char *sp = strchr(w, ' '), *lsp = strrchr(w, ' ');
    int fl = sp ? (int)(sp - w) : (int)strlen(w);
    memset(c->name, 0, DSFL_NAME_MAX);
    if (!sp && fl < DSFL_NAME_MAX) {
        snprintf(c->name, DSFL_NAME_MAX, "%s", w);
        return;
    }
    if (fl >= 4 && fl < DSFL_NAME_MAX) {
        memcpy(first, w, fl);
        snprintf(c->name, DSFL_NAME_MAX, "%s", first);
        return;
    }
    if (lsp && strlen(lsp + 1) >= 3) {
        snprintf(last, DSFL_NAME_MAX, "%.7s", lsp + 1);
        snprintf(c->name, DSFL_NAME_MAX, "%s", last);
        return;
    }
    int k = 0;
    for (const char *q = w; *q && k < DSFL_NAME_MAX - 1; q++)
        if (*q != ' ') c->name[k++] = *q;
}

static int syrum_taken(App *a)
{
    int ch = -1;
    for (int r = 0; r < rk_n(a); r++)
        if (a->proj.ch[rk_ch(a, r)].type == CH_SYRUM) ch = rk_ch(a, r);
    if (ch < 0) return 0;
    app_status(a, "One live Syrum per pattern: render it to audio first");
    act_select_channel(a, ch);
    return 1;
}

int act_add_channel(App *a, int type, int which)
{
    Project *p = &a->proj;
    if (rk_n(a) >= DSFL_RACK) {
        app_status(a, "Channel rack is full (16)");
        return -1;
    }
    if (p->numChannels >= DSFL_CHANNELS) {
        app_status(a, "No room for more sounds in this song");
        return -1;
    }
    if (type == CH_SYRUM) {
        if (syrum_taken(a)) return -1;
        if (!syrum_host_start(audio_rate())) {
            app_status(a, "Not enough memory for Syrum");
            return -1;
        }
    }
    int ch = p->numChannels;
    char err[48];
    app_lock();
    engine_init_channel(&p->ch[ch], ch);
    Channel *c = &p->ch[ch];
    if (type == CH_SYNTH) {
        instr_apply_synth(c, which);
        c->mixTrack = 3;
    } else if (type == CH_ROMPLER && which >= ADD_BANK) {
        apply_bank(c, which - ADD_BANK, 0);
        c->mixTrack = 4;
    } else if (type == CH_ROMPLER) {
        instr_apply_rom(c, which);
        c->mixTrack = 4;
    } else if (type == CH_DRAW) {
        instr_apply_draw(c);
        c->mixTrack = 3;
    } else if (type == CH_SYRUM) {
        c->type = CH_SYRUM;
        c->kit = KIT_NONE;
        snprintf(c->name, DSFL_NAME_MAX, "Syrum");
        c->mixTrack = 3;
        int k = engine_syrum_patch_free(p);
        c->patch = (uint8_t)(k < 0 ? 0 : k);
        syrum_host_default_patch(p, c->patch);
    } else if (which < KIT_COUNT) {
        engine_set_kit_defaults(c, which);
        snprintf(c->name, DSFL_NAME_MAX, "%s", which == KIT_808 ? "808" : "Sample");
        c->mixTrack = which == KIT_808 ? 1 : 0;
    }
    for (int pt = 0; pt < DSFL_PATTERNS; pt++) engine_clear_channel(p, pt, ch);
    p->numChannels++;
    engine_rack_add(p, p->curPat, ch);
    app_unlock();
    act_rack_resync(a);
    if (type == CH_ROMPLER) {
        app_status(a, "Loading instrument...");
        ui_draw(a);
        ui_present(0, 1);
    }
    if (!audio_setup_channel(ch, err, sizeof(err)) && err[0]) app_status(a, err);
    act_select_channel(a, ch);
    rk_show(a, ch);
    return ch;
}

void act_set_preset(App *a, int ch, int preset)
{
    Channel *c = &a->proj.ch[ch];
    char err[48];
    int nRom = instr_rom_count();
    if (c->type == CH_SYNTH) {
        int vol = c->vol;
        int8_t pan = c->pan, pitch = c->pitch;
        uint8_t mt = c->mixTrack;
        app_lock();
        instr_apply_synth(c, instr_synth_at(preset));
        c->vol = (uint8_t)vol;
        c->pan = pan;
        c->pitch = pitch;
        c->mixTrack = mt;
        app_unlock();
    } else if (c->type == CH_ROMPLER) {
        int vol = c->vol;
        int8_t pan = c->pan, pitch = c->pitch;
        uint8_t mt = c->mixTrack;
        app_status(a, "Loading instrument...");
        ui_draw(a);
        ui_present(1, 1);
        int bank = audio_bank_of(c->samplePath, NULL);
        app_lock();
        if (bank >= 0) apply_bank(c, bank, preset);
        else if (preset < nRom) instr_apply_rom(c, preset);
        else {
            instr_apply_rom(c, 0);
            snprintf(c->samplePath, DSFL_PATH_MAX, "%s", audio_rom_pack_name(preset - nRom));
            memset(c->name, 0, DSFL_NAME_MAX);
            for (int i = 0; i < DSFL_NAME_MAX - 1 && c->samplePath[i]; i++) c->name[i] = c->samplePath[i];
        }
        c->vol = (uint8_t)vol;
        c->pan = pan;
        c->pitch = pitch;
        c->mixTrack = mt;
        app_unlock();
        if (!audio_setup_channel(ch, err, sizeof(err))) app_status(a, err[0] ? err : "Couldn't load instrument");
        else app_status(a, preset_name(a, ch, preset));
    }
    if (!a->tr.playing) act_audition(a, ch, 0);
    ui_mark_all(a);
}

int act_import_audio(App *a, const char *path)
{
    Project *p = &a->proj;
    for (int ch = 0; ch < p->numChannels; ch++)
        if (p->ch[ch].type == CH_SAMPLER && !strcmp(p->ch[ch].samplePath, path) &&
                (engine_in_rack(p, p->curPat, ch) || rk_n(a) < DSFL_RACK)) {
            engine_rack_add(p, p->curPat, ch);
            return ch;
        }
    int ch = act_add_channel(a, CH_SAMPLER, KIT_NONE);
    if (ch < 0) return -1;
    p->ch[ch].mixTrack = 5;
    if (!act_load_sample(a, ch, path)) {
        app_lock();
        p->numChannels--;
        app_unlock();
        act_rack_resync(a);
        return -1;
    }
    uint32_t fr = audio_frames(ch), rate = audio_sample_rate(ch);
    if (fr && rate && fr > rate * 3 / 2) {
        const char *bn = strrchr(path, '/');
        int bpm = engine_guess_bpm(bn ? bn + 1 : path, (uint32_t)((uint64_t)fr * 1000 / rate), p->bpm);
        app_lock();
        p->ch[ch].srcBpm = (uint16_t)bpm;
        app_unlock();
    }
    return ch;
}

static char s_exportTitle[40] = "Exporting WAV";

static void export_progress(int pct, void *u)
{
    (void)u;
    Surf *s = &g_bot;
    int x = GW / 2 - 90;
    gfx_blend(s, 0, 0, GW, GH, HEXC(0x000000), 8);
    ui_window(s, x, 70, 180, 52, s_exportTitle);
    gfx_fill(s, x + 10, 94, 160, 10, HEXC(0x191919));
    gfx_fill(s, x + 10, 94, pct * 160 / 100, 10, C_ACCENT);
    char b[8];
    sprintf(b, "%d%%", pct);
    gfx_text_c(s, F_SMALL, x + 10, 160, 105, b, C_TEXT);
    ui_present(1, 0);
}

/* a name made of letters and digits, safe on the Memory Stick */
static void file_name(char *out, int len, const char *src)
{
    int j = 0;
    for (int i = 0; src[i] && j < len - 1; i++) {
        char c = src[i];
        out[j++] = (char)(((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_');
    }
    out[j] = 0;
}

/* would this channel be heard in what is being exported? */
static int stem_has_part(const Project *p, int ch)
{
    if (!engine_channel_audible(p, ch)) return 0;
    if (!p->songMode) return bounce_has_part(p, ch, p->curPat);
    for (int i = 0; i < DSFL_MAX_CLIPS; i++) {
        const Clip *c = &p->clips[i];
        if (!c->used) continue;
        if (c->flags & CLIP_AUDIO) {
            if (c->pat == ch) return 1;
        } else if (bounce_has_part(p, ch, c->pat)) return 1;
    }
    return 0;
}

void act_export_stems(App *a)
{
    Project *p = &a->proj;
    if (!storage_ok()) {
        app_status(a, "No SD card - can't export");
        return;
    }
    int n = 0;
    for (int c = 0; c < p->numChannels; c++) n += stem_has_part(p, c);
    if (!n) {
        app_status(a, p->songMode ? "Playlist is empty" : "This pattern is empty");
        ui_mark_all(a);
        return;
    }
    if (a->tr.playing) audio_stop();
    char base[16], dir[DSFL_PATH_MAX], err[48] = "";
    file_name(base, 13, p->songMode ? "song" : p->pat[p->curPat].name);
    for (int i = 1; i < 100; i++) { /* a new folder every time */
        snprintf(dir, sizeof(dir), "%s/exports/%s_stems_%02d", storage_root(), base, i);
        if (mkdir(dir, 0777) == 0) break;
    }
    ui_draw(a);
    int done = 0, ok = 1;
    for (int c = 0; c < p->numChannels && ok; c++) {
        if (!stem_has_part(p, c)) continue;
        char name[DSFL_NAME_MAX], path[DSFL_PATH_MAX + 32];
        file_name(name, sizeof(name), p->ch[c].name);
        snprintf(path, sizeof(path), "%s/%02d_%s.wav", dir, c + 1, name);
        snprintf(s_exportTitle, sizeof(s_exportTitle), "Stem %d of %d: %.12s", ++done, n, p->ch[c].name);
        ok = audio_export_stem(c, path, p->songMode, export_progress, a, err, sizeof(err));
    }
    snprintf(s_exportTitle, sizeof(s_exportTitle), "Exporting WAV");
    if (ok) {
        char msg[64];
        snprintf(msg, sizeof(msg), "%d stems in exports/%s", done, strrchr(dir, '/') + 1);
        app_status(a, msg);
        a->statusTimer = 600; /* long enough to read where they went */
    } else app_status(a, err);
    ui_mark_all(a);
}

static void do_export(App *a)
{
    if (!storage_ok()) {
        app_status(a, "No SD card - can't export");
        return;
    }
    if (a->tr.playing) audio_stop();
    char base[16], path[DSFL_PATH_MAX], err[48];
    const char *src = a->proj.songMode ? "song" : a->proj.pat[a->proj.curPat].name;
    int j = 0;
    for (int i = 0; src[i] && j < 12; i++) {
        char c = src[i];
        base[j++] = (char)(((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_');
    }
    base[j] = 0;
    for (int n = 1; n < 100; n++) {
        snprintf(path, sizeof(path), "%s/exports/%s_%02d.wav", storage_root(), base, n);
        FILE *f = fopen(path, "rb");
        if (!f) break;
        fclose(f);
    }
    ui_draw(a);
    if (audio_export(path, a->proj.songMode, export_progress, a, err, sizeof(err))) {
        const char *bn = strrchr(path, '/');
        char msg[64];
        snprintf(msg, sizeof(msg), "Exported %.50s", bn ? bn + 1 : path);
        app_status(a, msg);
        char png[DSFL_PATH_MAX];
        share_write_card(a, path, png, sizeof(png));
        snprintf(a->sharePath, sizeof(a->sharePath), "%s", bn ? bn + 1 : path);
        a->shareOpen = 1;
        a->tutExported = 1;
    } else app_status(a, err);
    ui_mark_all(a);
}

void act_export_wav(App *a) { do_export(a); }

void act_project_changed(App *a, const char *ok)
{
    history_reset(a);
    audio_stop();
    audio_update_clipper();
    a->statusTimer = 0;
    app_status(a, "Loading instruments...");
    ui_draw(a);
    ui_present(1, 1);
    a->statusTimer = 0;
    char msg[64];
    audio_load_kit_and_channels(msg, sizeof(msg));
    engine_rack_fix(&a->proj);
    act_rack_resync(a);
    a->prSel = a->plSel = -1;
    pr_clear_marks(a);
    a->plBrushAudio = -1;
    app_status(a, msg[0] ? msg : ok);
    ui_mark_all(a);
}

void act_new_project(App *a)
{
    static Project p;
    engine_default_project(&p);
    audio_stop();
    audio_replace_project(&p);
    a->projFile[0] = 0;
    act_project_changed(a, "New project");
}

static int name_eq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'a' && *a <= 'z' ? *a - 32 : *a, y = *b >= 'a' && *b <= 'z' ? *b - 32 : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

int act_load_kit(App *a, const char *dir)
{
    enum { CORE = 8, MAXK = 32 };
    char p[DSFL_PATH_MAX + 16], line[160];
    char file[MAXK][64], name[MAXK][DSFL_NAME_MAX];
    int n = 0;
    snprintf(p, sizeof(p), "%s/kit.txt", dir);
    FILE *f = fopen(p, "r");
    if (!f) {
        app_status(a, "Not a kit folder");
        return 0;
    }
    while (n < MAXK && fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || !strchr(line, '|')) continue;
        char fn[64] = "", nm[16] = "";
        if (sscanf(line, "%63[^|]|%15[^|\r\n]", fn, nm) < 2) continue;
        snprintf(file[n], sizeof(file[0]), "%s", fn);
        snprintf(name[n], sizeof(name[0]), "%s", nm);
        n++;
    }
    fclose(f);
    if (!n) {
        app_status(a, "Empty kit");
        return 0;
    }

    uint8_t used[MAXK] = { 0 };
    int loaded = 0, added = 0, failed = 0;
    app_status(a, "Loading kit...");
    ui_draw(a);
    ui_present(0, 1);
    for (int row = 0; row < rk_n(a); row++) {
        int ch = rk_ch(a, row);
        Channel *c = &a->proj.ch[ch];
        if (c->type != CH_SAMPLER) continue;
        for (int k = 0; k < n; k++) {
            if (used[k] || !name_eq(c->name, name[k])) continue;
            snprintf(p, sizeof(p), "%s/%s", dir, file[k]);
            char keep[DSFL_NAME_MAX];
            memcpy(keep, c->name, sizeof(keep));
            if (act_load_sample(a, ch, p)) {
                memcpy(c->name, keep, sizeof(keep));
                loaded++;
            } else failed++;
            used[k] = 1;
            break;
        }
    }
    for (int k = 0; k < n && k < CORE; k++) {
        if (used[k]) continue;
        if (a->proj.numChannels >= DSFL_CHANNELS || rk_n(a) >= DSFL_RACK) break;
        int ch = act_add_channel(a, CH_SAMPLER, KIT_NONE);
        if (ch < 0) break;
        snprintf(p, sizeof(p), "%s/%s", dir, file[k]);
        if (!act_load_sample(a, ch, p)) {
            failed++;
            continue;
        }
        Channel *c = &a->proj.ch[ch];
        snprintf(c->name, DSFL_NAME_MAX, "%s", name[k]);
        c->mixTrack = 1;
        if (!strncmp(name[k], "808", 3) || !strncmp(name[k], "Hat", 3)) c->flags |= CH_FLAG_MONO;
        used[k] = 1;
        added++;
    }
    const char *kn = strrchr(dir, '/');
    char msg[64];
    if (failed) snprintf(msg, sizeof(msg), "Kit: %d swapped, %d added, %d failed", loaded, added, failed);
    else snprintf(msg, sizeof(msg), "%s: %d sounds swapped, %d added", kn ? kn + 1 : dir, loaded, added);
    app_status(a, msg);
    ui_mark_all(a);
    return loaded + added;
}

void act_new_tutorial(App *a)
{
    static Project p;
    engine_default_project(&p);
    p.noteCount = 0;
    memset(p.clips, 0, sizeof(p.clips));
    for (int i = 0; i < DSFL_PATTERNS; i++) engine_init_pattern(&p.pat[i], i);
    snprintf(p.pat[0].name, sizeof(p.pat[0].name), "My beat");
    snprintf(p.name, sizeof(p.name), "My first beat");
    p.bpm = 140;
    p.songMode = 0;
    p.curPat = 0;
    p.numChannels = 4;
    static const char *nm[4] = { "Kick", "Clap", "Hat", "808" };
    static const uint8_t kit[4] = { KIT_KICK, KIT_CLAP, KIT_HAT, KIT_808 };
    for (int i = 0; i < DSFL_CHANNELS; i++) {
        engine_init_channel(&p.ch[i], i);
        if (i >= 4) p.ch[i].used = 0;
        else p.ch[i].pats = 1;
    }
    for (int i = 0; i < 4; i++) {
        Channel *c = &p.ch[i];
        engine_set_kit_defaults(c, kit[i]);
        snprintf(c->name, DSFL_NAME_MAX, "%s", nm[i]);
        c->mixTrack = i == 3 ? 2 : 1;
        if (i >= 2) c->flags |= CH_FLAG_MONO;
    }
    audio_stop();
    audio_replace_project(&p);
    a->projFile[0] = 0;
    a->rackScroll = 0;
    a->rackPage = 0;
    a->sel = 0;
    act_project_changed(a, "Tutorial: let's make a beat");
}

static void do_save(App *a) { act_song_save_ask(a, 0); }

#ifdef DSFL_PSP
#define MICSYNC_FMT "micsync=%d\n"
#define MICSYNC_ARG , rec_sync()
#else
#define MICSYNC_FMT ""
#define MICSYNC_ARG
#endif
void act_save_settings(App *a)
{
    audio_set_metro_level(a->setMetro);
    if (!storage_ok()) return;
    char p[DSFL_PATH_MAX];
    snprintf(p, sizeof(p), "%s/settings.txt", storage_root());
    FILE *f = fopen(p, "w");
    if (f) {
        fprintf(f, "fast=%d\nsynthvoices=%d\nmetro=%d\nautosave=%d\nknob=%d\ncountin=%d\nskin3=%d\nvis=%d\n" MICSYNC_FMT "mine=",
                audio_is_fast(), audio_synth_voices(), a->setMetro, a->setAutosave, a->setKnob, a->setCountIn, a->setSkin,
                a->setVis MICSYNC_ARG);
        for (int r = 0; r < ROLE_COUNT; r++) fprintf(f, "%06lX%s", (unsigned long)skin_mine(r), r + 1 < ROLE_COUNT ? "," : "\n");
        fprintf(f, "scale=%d\nroot=%d\n", a->scaleType, a->scaleRoot);
#ifdef DSFL_PSP
        fprintf(f, "wide=%d\n", g_wide);
#endif
        fclose(f);
    }
}

void act_save_recent(App *a)
{
    if (!storage_ok()) return;
    char p[DSFL_PATH_MAX];
    snprintf(p, sizeof(p), "%s/recent.txt", storage_root());
    FILE *f = fopen(p, "w");
    if (!f) return;
    for (int i = 0; i < a->br.nRecent; i++) fprintf(f, "%s\n", a->br.recPath[i]);
    fclose(f);
}

static void load_recent(App *a)
{
    char p[DSFL_PATH_MAX], line[DSFL_PATH_MAX + 4];
    snprintf(p, sizeof(p), "%s/recent.txt", storage_root());
    FILE *f = fopen(p, "r");
    if (!f) return;
    a->br.nRecent = 0;
    while (a->br.nRecent < BR_RECENT && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        FILE *t = line[0] ? fopen(line, "rb") : NULL;
        if (!t) continue;
        fclose(t);
        if (strlen(line) < DSFL_PATH_MAX) strcpy(a->br.recPath[a->br.nRecent++], line);
    }
    fclose(f);
}

void act_set_skin(App *a, int id)
{
    a->setSkin = id;
    skin_set(id);
    act_save_settings(a);
    ui_mark_all(a);
}

void act_set_vis(App *a, int mode)
{
    static const char *n[3] = { "Visualizer off", "Visualizer: spectrum", "Visualizer: waveform" };
    a->setVis = mode < 0 || mode > 2 ? 0 : mode;
    audio_scope_enable(a->setVis != 0);
    act_save_settings(a);
    app_status(a, n[a->setVis]);
    ui_mark_all(a);
}

void act_set_audio(App *a, int fast, int synthVoices)
{
    int was = audio_is_fast();
    audio_set_synth_voices(synthVoices);
    if (fast != was) {
        audio_set_fast(fast);
        app_status(a, fast ? "Fast audio: 22 kHz (less CPU)" : "High quality audio: 32 kHz");
    } else {
        char m[40];
        snprintf(m, sizeof(m), "Up to %d notes per instrument", synthVoices);
        app_status(a, m);
    }
    act_save_settings(a);
    ui_mark_all(a);
}

void act_load_settings(App *a)
{
    a->setMetro = 1;
    a->setAutosave = 1;
    a->setKnob = 1;
    a->setCountIn = 1;
    a->setSkin = SKIN_BETTER;
    a->setVis = 2;
    if (storage_ok()) {
        char p[DSFL_PATH_MAX], line[96];
        snprintf(p, sizeof(p), "%s/settings.txt", storage_root());
        FILE *f = fopen(p, "r");
        if (f) {
            int fast = 0, sv = 4;
            while (fgets(line, sizeof(line), f)) {
                sscanf(line, "fast=%d", &fast);
                sscanf(line, "synthvoices=%d", &sv);
                sscanf(line, "metro=%d", &a->setMetro);
                sscanf(line, "autosave=%d", &a->setAutosave);
                sscanf(line, "knob=%d", &a->setKnob);
                sscanf(line, "countin=%d", &a->setCountIn);
                sscanf(line, "skin3=%d", &a->setSkin); /* new key: everyone starts on Better once */
                sscanf(line, "vis=%d", &a->setVis);
#ifdef DSFL_PSP
                int ms;
                if (sscanf(line, "micsync=%d", &ms) == 1) rec_set_sync(ms);
#endif
                sscanf(line, "scale=%d", &a->scaleType);
                sscanf(line, "root=%d", &a->scaleRoot);
                unsigned long m[ROLE_COUNT];
                if (sscanf(line, "mine=%lx,%lx,%lx,%lx,%lx,%lx", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) == ROLE_COUNT)
                    for (int r = 0; r < ROLE_COUNT; r++) skin_set_mine(r, (uint32_t)m[r]);
            }
            fclose(f);
            audio_set_synth_voices(sv);
            if (fast) audio_set_fast(1);
        }
    }
    if (a->scaleType < 0 || a->scaleType >= piano_scale_count()) a->scaleType = 0;
    if (a->scaleRoot < 0 || a->scaleRoot > 11) a->scaleRoot = 0;
    audio_set_metro_level(a->setMetro);
    skin_set(a->setSkin);
#ifdef SKIN_ENV
    if (getenv("DSFL_SKIN")) skin_set(atoi(getenv("DSFL_SKIN")));
#endif
    audio_scope_enable(a->setVis != 0);
    if (storage_ok()) load_recent(a);
}

void act_open_menu(App *a, int tab)
{
    a->fileOpen = 1;
    a->menuTab = tab;
    a->dd = 0;
    a->picker = 0;
    a->stepEd = 0;
    a->fileConfirm = 0;
    act_songs_refresh();
    int cur = act_song_current(a);
    a->fileSel = cur >= 0 ? cur : 0;
    a->fileScroll = a->fileSel > 3 ? a->fileSel - 3 : 0;
    ui_mark_all(a);
}

static void poll_audio(App *a, u32 frame)
{
    audio_set_meters(a->view == VIEW_MIXER);
#ifdef DSFL_PSP
    sound_test_tick(a);
#endif
    for (int ch = 0; ch < DSFL_CHANNELS; ch++) {
        u8 t = audio_trig_count(ch);
        if (t != a->seenTrig[ch]) {
            a->seenTrig[ch] = t;
            if (!a->flash[ch] && a->view == VIEW_RACK) rack_flash(a, ch);
            if (!a->flash[ch] && a->view == VIEW_PADS && rk_row(a, ch) >= 0) a->padDirty |= (uint16_t)(1u << rk_row(a, ch));
            a->flash[ch] = 4;
        }
        if (a->flash[ch] && --a->flash[ch] == 0) {
            if (a->view == VIEW_RACK) rack_flash(a, ch);
            if (a->view == VIEW_PADS && rk_row(a, ch) >= 0) a->padDirty |= (uint16_t)(1u << rk_row(a, ch));
        }
    }
    static int lastStep = -1, lastBar = -1;
    if (a->tr.step != lastStep || a->tr.bar != lastBar) {
        lastStep = a->tr.step;
        lastBar = a->tr.bar;
        if (a->view == VIEW_RACK) a->rackHead = 1;
        a->headDirty = 1;
        a->dirtyBar = 1;
    }
    if ((frame % 4) == 0) {
        uint16_t pk[MIX_TRACKS][2];
        int cl;
        audio_peaks(pk, &cl);
        for (int k = 0; k < MIX_TRACKS; k++)
            for (int c = 0; c < 2; c++) {
                int decayed = a->peaks[k][c] * 3 / 4;
                a->peaks[k][c] = (uint16_t)(pk[k][c] > decayed ? pk[k][c] : decayed);
            }
        a->clipLed = cl ? 8 : (a->clipLed > 0 ? a->clipLed - 1 : 0);
        if ((frame % 16) == 0) {
            int c = audio_cpu_percent();
            syrum_host_cpu_load(c);
            if (c != a->cpu) {
                a->cpu = c;
                a->dirtyBar = 1;
            }
        }
        if (a->view == VIEW_MIXER) {
            a->mixMeters = 1;
            if (a->mixSel == 0 && !a->tweak) a->dirtyTop = 1;
        }
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    defaultExceptionHandler();
    if (isDSiMode()) setCpuClock(true);

    App *a = &s_app;
    memset(a, 0, sizeof(*a));
    engine_default_project(&a->proj);
    a->view = VIEW_RACK;
    a->brush = 1;
    a->prLowKey = 52;
    a->prSnap = DSFL_TICKS_PER_STEP;
#ifdef DSFL_PSP
    a->prLastLen = DSFL_TICKS_PER_STEP; /* one grid cell, so notes entered with the D-pad never overlap */
#else
    a->prLastLen = 2 * DSFL_TICKS_PER_STEP;
#endif
    a->prSel = a->plSel = -1;
    a->param = P_CH_PAN;
    a->rackHeadDrawn = -1;
    a->prTapNote = -1;
    a->padHeld = a->padKey = -1;
    a->chopSel = -1;
    a->chopHear = -1;
    a->presetPend = -1;
    a->padSlicer = -1;
    a->chHeld = -1;
    a->chKey = 0;
    a->chScale = 1;
    a->chType = 1;
    a->chOct = 5;
    a->xyX = 255;
    a->xyY = 150;
    a->xyRes = 1;
    history_init(isDSiMode() ? 16 : 4);

    a->plBrushAudio = -1;
    a->twParam = -1;

    ui_init();
#ifdef DSFL_PSP
    g_gw = 256;
    psp_mode(PSP_SPLASH);
#endif
    ui_splash(0);
    ui_present(1, 1);
    storage_init();
    audio_init(&a->proj, &a->tr);
    char msg[64];
    act_load_settings(a);
    audio_load_kit_and_channels(msg, sizeof(msg));
    history_reset(a);
    audio_play_chime();
    int splFocus = 1, splGo = -1;
    ui_splash_focus(splFocus);
#ifdef DSFL_PSP
    unsigned long long introAt = psp_time_us();
#endif
    for (int f = 1; splGo < 0; f++) {
        swiWaitForVBlank();
#ifdef DSFL_PSP
        /* 60 steps a second whatever the frame rate: a slow frame skips ahead */
        f = 1 + (int)((psp_time_us() - introAt) / 16683u);
#endif
        int botChanged = ui_splash(f);
        ui_present(botChanged, 1);
        scanKeys();
        u32 k = keysDown();
        if (k & KEY_LEFT) {
            splFocus = 0;
            ui_splash_focus(0);
        }
        if (k & KEY_RIGHT) {
            splFocus = 1;
            ui_splash_focus(1);
        }
        if (f <= 20) continue;
        if (k & KEY_TOUCH) {
            touchPosition tp;
            touchRead(&tp);
            int hit = ui_splash_hit(tp.px, tp.py);
#ifdef DSFL_PSP
            if (tp.z1) hit = -1;
#endif
            if (hit >= 0) {
                splFocus = hit;
                ui_splash_focus(hit);
                ui_present(ui_splash(f), 1);
                splGo = hit;
            }
        }
        if (k & (KEY_A | KEY_START)) splGo = splFocus;
        if (k & KEY_B) splGo = 1;
    }
#ifdef DSFL_PSP
    ui_set_wide(a, g_wide);
#endif
    if (splGo == 0) act_open_menu(a, 2);
    if (msg[0]) app_status(a, msg);
    else if (!storage_ok()) app_status(a, "No SD access: using the built-in kit");
    else app_status(a, "Welcome to PSP-Live. START = play");
    keysSetRepeat(18, 4);
    ui_mark_all(a);

    Input in;
    memset(&in, 0, sizeof(in));
    u32 frame = 0;
    while (1) {
        if (a->webOpen) net_vblank();
        else swiWaitForVBlank();
        frame++;

        scanKeys();
        int wasTouching = in.touching;
        in.down = (int)keysDown();
        in.held = (int)keysHeld();
        in.rep = (int)keysDownRepeat();
        in.touching = (in.held & KEY_TOUCH) != 0;
        in.tdown = (in.down & KEY_TOUCH) != 0;
        in.tup = wasTouching && !in.touching;
        if (in.touching) {
            touchPosition tp;
            touchRead(&tp);
#ifdef DSFL_PSP
            in.tx = (int16_t)tp.px; /* drags may leave the knob strip upwards */
            in.ty = (int16_t)tp.py;
#else
            in.tx = tp.px;
            in.ty = tp.py;
#endif
#ifdef DSFL_PSP
            in.other = tp.z1;
#endif
            if (in.tdown) {
                in.startX = in.tx;
                in.startY = in.ty;
                in.frames = 0;
            } else in.frames++;
        }

        if (a->webOpen) {
            a->frameNo++;
            int wt = web_touch(a, &in);
            if (wt == 1) act_web_close(a);
            else if (wt == 2) {
                web_stop();
                net_begin();
                app_status(a, "Trying again...");
                ui_mark_all(a);
            } else wifi_tick(a);
            int drawn = ui_draw(a);
            ui_present(drawn & 1, drawn & 2);
            continue;
        }

        if (!a->tr.playing || !a->proj.songMode) syrum_host_sync(&a->proj, a->sel);
        if (a->plugOpen && !syrum_edit_active() && a->sel < a->proj.numChannels && a->proj.ch[a->sel].type == CH_SYRUM) {
            if (syrum_host_ready()) syrum_edit_open(a);
            else {
                a->plugOpen = 0;
                app_status(a, "Not enough memory for Syrum");
            }
        }
        if (syrum_edit_active()) {
            a->frameNo++;
            if (in.down & KEY_START) act_play_toggle(a);
            if (in.down & KEY_Y) syrum_edit_close(a);
            else syrum_edit_frame(a, &in);
            poll_audio(a, frame);
            history_autosave_tick(a, in.touching);
            if (!syrum_edit_active()) {
                int drawn = ui_draw(a);
                ui_present(drawn & 1, drawn & 2);
            }
            continue;
        }

        int L = (in.held & KEY_L) != 0;
        if ((in.down & KEY_START) && (in.held & KEY_R)) {
            in.down &= ~KEY_START;
            act_set_vis(a, (a->setVis + 1) % 3);
        }
        if (in.down & KEY_START) {
            if (L) {
                do_save(a);
                in.down &= ~KEY_START; /* or the name screen takes it as its OK */
            } else act_play_toggle(a);
        }
        if ((in.down & KEY_SELECT) && (in.held & KEY_R)) {
            in.down &= ~KEY_SELECT;
            a->proj.metro ^= 1;
            a->undoStale = 1;
            app_status(a, a->proj.metro ? "Metronome on" : "Metronome off");
            a->dirtyBar = 1;
        }
        if (in.down & KEY_SELECT) {
            if (L) act_open_menu(a, 0);
            else {
                int was = a->tr.playing;
                if (was) audio_stop();
                a->proj.songMode ^= 1;
                a->undoStale = 1;
                if (was) audio_play();
                app_status(a, a->proj.songMode ? "SONG mode" : "PATTERN mode");
                ui_mark_all(a);
            }
        }
        if ((in.down & KEY_X) && L) {
            in.down &= ~KEY_X;
            do_export(a);
        }
        if ((in.down & KEY_B) && (L || (in.held & KEY_R)) && !in.touching) {
            in.down &= ~KEY_B;
            in.rep &= ~KEY_B;
            history_undo(a, !L);
        }

        int keyEdit = (in.down | in.rep) & (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN);
        if (in.tdown || (keyEdit && !in.touching)) history_checkpoint(a);
        ui_input(a, &in);
#ifdef DSFL_PSP
        ui_psp_grid(a);
#endif
        act_rack_tick(a);
        if (in.tup || (keyEdit && !in.touching)) history_commit(a, !in.tup);
#ifdef DSFL_PSP
        rec_tick(a);
#endif
        if (a->undoStale) {
            history_idle(a);
            a->undoStale = 0;
        }

        tut_tick(a);
        poll_audio(a, frame);
        history_autosave_tick(a, in.touching);
        if (a->statusTimer > 0 && --a->statusTimer == 0) a->dirtyBar = 1;

        int drawn = ui_draw(a);
        ui_present(drawn & 1, drawn & 2);
    }
    return 0;
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
int audio_diag_voices(int ch);

/* browser trial only: a text snapshot of the song, for bug reports */
EMSCRIPTEN_KEEPALIVE const char *web_diag(void)
{
    static char out[4096];
    static int peak[DSFL_CHANNELS];
    static int wasPlaying;
    const App *a = &s_app;
    const Project *p = &a->proj;
    if (a->tr.playing && !wasPlaying) memset(peak, 0, sizeof(peak));
    wasPlaying = a->tr.playing;
    int len = snprintf(out, sizeof(out), "%s play=%d pattern=%d view=%d channel=%d notes=%d\n", p->songMode ? "SNG" : "PAT", a->tr.playing,
            p->curPat + 1, (int)a->view, a->sel + 1, p->noteCount);
    for (int c = 0; c < p->numChannels && len < (int)sizeof(out) - 160; c++) {
        int v = audio_diag_voices(c), here = 0, first = -1;
        if (v > peak[c]) peak[c] = v;
        for (int i = 0; i < p->noteCount; i++)
            if (p->notes[i].ch == c && p->notes[i].pat == p->curPat) {
                if (first < 0) first = i;
                here++;
            }
        const Channel *ch = &p->ch[c];
        len += snprintf(out + len, sizeof(out) - len, "%d %s type=%d flags=%d vol=%d mix=%d notes=%d voices=%d", c + 1, ch->name, ch->type,
                ch->flags, ch->vol, ch->mixTrack, here, peak[c]);
        if (first >= 0)
            len += snprintf(out + len, sizeof(out) - len, " [%d,%d,%d,%d]", p->notes[first].start, p->notes[first].len, p->notes[first].key,
                    p->notes[first].vel);
        len += snprintf(out + len, sizeof(out) - len, "\n");
    }
    for (int t = 0; t < 9 && len < (int)sizeof(out) - 80; t++)
        len += snprintf(out + len, sizeof(out) - len, "t%d vol=%d mute=%d solo=%d duck=%d; ", t, p->mix[t].vol, p->mix[t].mute,
                p->mix[t].solo, p->mix[t].duckAmt);
    return out;
}
#endif
