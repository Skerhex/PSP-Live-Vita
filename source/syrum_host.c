#include <nds.h>
#ifdef DSFL_PSP
#include "gfx.h"
#include "pspscreen.h"
#endif
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "history.h"
#include "mixer.h"
#include "skin.h"
#include "storage.h"
#include "syrum/presets.h"
#include "syrum/synth.h"
#include "syrum/ui.h"
#include "syrum_host.h"
#include "ui.h"
#include "views.h"

_Static_assert(sizeof(SyrPatch) <= DSFL_SYR_BYTES, "Syrum patch does not fit the project");

#define USER_MAGIC 0x31435657u

static int s_ready, s_edit, s_skin, s_cpu;
static int s_editCh = -1; /* the channel the editor was opened on */
static uint32_t s_rate, s_tail[SYR_INSTANCES];
/* Each patch of the project that is sounding has an instrument of its own, so two patterns can play two presets together. */
static int s_owner[SYR_INSTANCES] = { -1, -1, -1, -1 };
static uint32_t s_stamp[SYR_INSTANCES], s_clock;
static volatile int s_home; /* the instrument the app thread sees: the one being edited, else the last one used */

void syrum_lock(void) { app_lock(); }
void syrum_unlock(void) { app_unlock(); }

static void default_into(SyrPatch *d) { syrum_preset_get(0, d); }

/* The instrument that plays patch `slot`; with load it is taken (and loaded) when there is none yet, else -1. */
static int inst_for(int slot, const SyrPatch *p, int load)
{
    int n = syrum_instances(), at = -1;
    for (int i = 0; i < n; i++)
        if (s_owner[i] == slot && syrum_inst_ready(i)) at = i;
    if (at < 0) {
        if (!load) return -1;
        int best = -1;
        for (int i = 0; i < n && best < 0; i++)
            if (!syrum_inst_ready(i)) best = i;
        if (best < 0 || !syrum_inst_open(best)) {
            best = -1;
            for (int pass = 0; pass < 2 && best < 0; pass++)
                for (int i = 0; i < n; i++) {
                    if (!syrum_inst_ready(i)) continue;
                    if (pass == 0 && (syrum_inst_voices(i) || s_tail[i])) continue;
                    if (best < 0 || s_stamp[i] < s_stamp[best]) best = i;
                }
        }
        if (best < 0) return -1;
        at = best;
        s_owner[at] = slot;
        s_tail[at] = 0;
    }
    if (load) {
        SyrPatch d;
        if (!p->name[0]) {
            default_into(&d);
            p = &d;
        }
        syrum_inst_use(at);
        if (memcmp(syrum_patch(), p, sizeof(SyrPatch))) syrum_load(p);
        s_stamp[at] = ++s_clock;
    }
    return at;
}

static int ext_select(const uint8_t *patch, int slot, int load)
{
    if (!s_ready) return -1;
    if (s_edit) return s_home; /* while the editor is open everything goes through its instrument */
    syrum_lock();
    int at = inst_for(slot, (const SyrPatch *)patch, load);
    if (at >= 0) {
        syrum_inst_use(at);
        s_home = at;
    }
    syrum_unlock();
    return at;
}

static void ext_on(int key, int vel) { syrum_note_on(key, vel); }
static void ext_off(int key) { syrum_note_off(key); }

/* run op on every instrument (only the edited one while the editor is open: the screen is looking at it) */
static void each_inst(void (*op)(int))
{
    if (s_edit) {
        op(s_home);
        return;
    }
    syrum_lock();
    for (int i = 0; i < syrum_instances(); i++)
        if (syrum_inst_ready(i)) {
            syrum_inst_use(i);
            op(i);
        }
    syrum_inst_use(s_home);
    syrum_unlock();
}

static void op_all_off(int i)
{
    (void)i;
    syrum_all_off();
}
static void op_reset(int i)
{
    syrum_kill();
    syrum_clear_fx();
    s_tail[i] = 0;
}
static void ext_all_off(void) { each_inst(op_all_off); }
static void ext_reset(void) { each_inst(op_reset); }

static int ext_busy(int inst)
{
    if (inst >= 0) return syrum_inst_ready(inst) && (s_tail[inst] > 0 || syrum_inst_voices(inst) > 0);
    for (int i = 0; i < syrum_instances(); i++)
        if (syrum_inst_ready(i) && (s_tail[i] > 0 || syrum_inst_voices(i) > 0)) return 1;
    return 0;
}

static void ext_render(int16_t *lr, uint32_t n, int inst)
{
    if (!syrum_inst_ready(inst) || (s_edit && inst != s_home)) {
        memset(lr, 0, n * 4);
        return;
    }
    if (s_edit) syrum_render(lr, (int)n);
    else {
        syrum_lock();
        syrum_inst_use(inst);
        syrum_render(lr, (int)n);
        syrum_inst_use(s_home);
        syrum_unlock();
    }
    if (syrum_inst_voices(inst)) s_tail[inst] = s_rate * 4;
    else s_tail[inst] = s_tail[inst] > n ? s_tail[inst] - n : 0;
}

static const MixExt k_ext = { ext_on, ext_off, ext_all_off, ext_render, ext_busy, ext_reset, ext_select, SYR_INSTANCES };

static void user_path(char *out, int len, const char *file)
{
    snprintf(out, len, "%s/syrum%s%s", storage_root(), file ? "/" : "", file ? file : "");
}

int syrum_host_load_user(SyrPatch *slots, int n)
{
    if (!storage_ok()) return 0;
    char path[DSFL_PATH_MAX];
    user_path(path, sizeof(path), "presets.bin");
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint32_t magic = 0, size = 0;
    int ok = fread(&magic, 4, 1, f) == 1 && fread(&size, 4, 1, f) == 1 && magic == USER_MAGIC && size == sizeof(SyrPatch);
    if (ok) ok = fread(slots, sizeof(SyrPatch), (size_t)n, f) == (size_t)n;
    fclose(f);
    return ok;
}

int syrum_host_save_user(const SyrPatch *slots, int n)
{
    if (!storage_ok()) return 0;
    char dir[DSFL_PATH_MAX], path[DSFL_PATH_MAX], tmp[DSFL_PATH_MAX + 4];
    user_path(dir, sizeof(dir), NULL);
    user_path(path, sizeof(path), "presets.bin");
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    mkdir(dir, 0777);
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    uint32_t magic = USER_MAGIC, size = sizeof(SyrPatch);
    int ok = fwrite(&magic, 4, 1, f) == 1 && fwrite(&size, 4, 1, f) == 1 && fwrite(slots, sizeof(SyrPatch), (size_t)n, f) == (size_t)n;
    ok = fclose(f) == 0 && ok;
    if (!ok) return 0;
    remove(path);
    return rename(tmp, path) == 0;
}

int syrum_host_cpu(void) { return s_cpu; }
int syrum_host_drops(void) { return 0; }

void syrum_host_swap(int on)
{
    if (on) lcdMainOnTop();
    else lcdMainOnBottom();
}

int syrum_host_ready(void) { return s_ready; }

int syrum_host_wave(int16_t *out, int n)
{
    if (!s_ready) return 0;
    syrum_morph_view(0, out, n);
    return 1;
}

int syrum_host_start(uint32_t rate)
{
    if (s_ready) return 1;
    if (!syrum_init((int)rate, isDSiMode())) return 0;
    syrum_ui_init();
    s_rate = rate;
    s_ready = 1;
    return 1;
}

void syrum_host_set_rate(uint32_t rate)
{
    if (!s_ready || rate == s_rate) return;
    SyrPatch keep[SYR_INSTANCES];
    for (int i = 0; i < syrum_instances(); i++)
        if (syrum_inst_ready(i)) {
            syrum_inst_use(i);
            keep[i] = *syrum_patch();
        }
    syrum_init((int)rate, isDSiMode());
    for (int i = 0; i < syrum_instances(); i++)
        if (syrum_inst_ready(i)) {
            syrum_inst_use(i);
            syrum_load(&keep[i]);
        }
    syrum_inst_use(s_home);
    s_rate = rate;
}

void syrum_host_attach(const void *mixer)
{
    g_mixExt = &k_ext;
    g_mixExtOwner = mixer;
}

void syrum_host_default_patch(Project *p, int patch)
{
    SyrPatch d;
    syrum_preset_get(0, &d);
    uint8_t *to = p->syrum[patch % DSFL_SYR_PATCHES];
    memset(to, 0, DSFL_SYR_BYTES);
    memcpy(to, &d, sizeof(d));
}

void syrum_host_cpu_load(int pct)
{
    s_cpu = pct;
    if (s_ready) syrum_cpu_feedback(pct);
}

static void op_overload(int i)
{
    if (syrum_inst_voices(i)) syrum_overload();
}
void syrum_host_overload(void)
{
    if (s_ready) each_inst(op_overload);
}

/* the instrument is chosen when a note starts, so there is nothing to prepare while idle */
void syrum_host_sync(Project *p, int ch)
{
    (void)p;
    (void)ch;
}

int syrum_edit_active(void) { return s_edit; }

/* the editor works on the live engine: copy it into the patch of the channel it was opened on */
static void syrum_keep(App *a)
{
    if (s_editCh < 0 || s_editCh >= a->proj.numChannels || a->proj.ch[s_editCh].type != CH_SYRUM) return;
    memcpy(a->proj.syrum[a->proj.ch[s_editCh].patch % DSFL_SYR_PATCHES], syrum_patch(), sizeof(SyrPatch));
}

void syrum_edit_open(App *a)
{
    if (!s_ready) return;
    s_editCh = a->sel;
    if (s_editCh < 0 || s_editCh >= a->proj.numChannels || a->proj.ch[s_editCh].type != CH_SYRUM) return;
    {
        int k = a->proj.ch[s_editCh].patch % DSFL_SYR_PATCHES;
        if (!((const SyrPatch *)a->proj.syrum[k])->name[0]) syrum_host_default_patch(&a->proj, k);
        syrum_lock();
        int at = inst_for(k, (const SyrPatch *)a->proj.syrum[k], 1);
        if (at < 0) at = 0;
        syrum_inst_use(at);
        s_home = at;
        s_edit = 1;
        syrum_unlock();
    }
    history_checkpoint(a);
    s_skin = skin_get();
    skin_set(SKIN_CLASSIC);
#ifdef DSFL_PSP
    g_gw = SYR_W; /* one page at a time, over the whole screen */
    psp_mode(PSP_SYRUM);
#endif
    syrum_ui_open();
    syrum_ui_toast("Triangle: flip page");
    for (int k = 0; k < 2; k++) g_syrDirty[k].n = 0;
    ui_rows(&g_top, 0, GH);
    ui_rows(&g_bot, 0, GH);
    ui_present(1, 1);
}

void syrum_edit_close(App *a)
{
    if (!s_edit) return;
    syrum_ui_close();
    syrum_keep(a);
    act_rack_tick(a);
    history_commit(a, 0);
    s_edit = 0;
    lcdMainOnBottom();
#ifdef DSFL_PSP
    psp_layout();
#endif
    skin_set(s_skin);
    a->plugOpen = 0;
    a->tweak = 0;
    ui_mark_all(a);
}

static int keys_of(int k)
{
    static const struct {
        int ds, syr;
    } map[] = { { KEY_A, K_A }, { KEY_B, K_B }, { KEY_X, K_X }, { KEY_SELECT, K_SELECT }, { KEY_LEFT, K_LEFT }, { KEY_RIGHT, K_RIGHT },
        { KEY_UP, K_UP }, { KEY_DOWN, K_DOWN }, { KEY_L, K_L }, { KEY_R, K_R } };
    int o = 0;
    for (unsigned i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (k & map[i].ds) o |= map[i].syr;
    return o;
}

void syrum_edit_frame(App *a, const Input *in)
{
    SyrInput si = { keys_of(in->down), keys_of(in->held), in->touching, in->tx, in->ty, in->other };
    syrum_ui_frame(&si);
    syrum_keep(a);
    if (syrum_ui_wants_exit()) {
        syrum_edit_close(a);
        return;
    }
    for (int k = 0; k < 2; k++) {
        SyrBands *b = &g_syrDirty[k];
        for (int i = 0; i < b->n; i++) ui_rows(k ? &g_bot : &g_top, b->y0[i], b->y1[i]);
        b->n = 0;
    }
    ui_present(1, 1);
}
