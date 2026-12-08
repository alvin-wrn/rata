#include "ui/rata_diagnosis.h"
#include "ui/rata_advice_draw.h"
#include "ui/rata_analyzer.h"
#include "audio/rata_audio.h"
#include "audio/rata_saturation.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHUNK    4096u
#define MAX_FIND 16
#define LEARN_S  3.0f           /* heard before anything is said about the sound as a whole */

typedef struct Find {
    float   sev;                /* 0..1 */
    bool    fix;                /* the repair takes care of it */
    wchar_t title[72];
    wchar_t text[220];
} Find;

typedef struct DiagState {
    uint32_t     sr, pos;
    RataSat*     sat;
    RataHeard*   ear;
    RataRepair*  rep;
    bool         applied, accepted, off, wake;
    RataGoal     goal;
    RataFeat     feat;
    ULONGLONG    feat_ms;
    RataSatView  v;
    RECT         b_main, b_drop;
} DiagState;

static DiagState* g_d[RATA_MAX_NODES];     /* one for each Diagnosis on the map */
static DiagState* g_cur;                   /* the one being drawn or clicked */
#define D (*g_cur)

static const COLORREF kBad = RGB(240, 86, 86);
static const RataAppState* g_st;
static float g_in[CHUNK * 2u], g_ref[CHUNK * 2u];

void rata_diagnosis_map(const RataAppState* st) { g_st = st; }

static void start_over(DiagState* d)
{
    rata_repair_free(d->rep);
    rata_sat_destroy(d->sat);
    rata_heard_destroy(d->ear);
    memset(d, 0, sizeof(*d));
}

static bool use(int node)
{
    if (!g_d[node]) g_d[node] = (DiagState*)calloc(1, sizeof(DiagState));
    g_cur = g_d[node];
    return g_cur != NULL;
}

void rata_diagnosis_close(int node)
{
    if (node < 0 || node >= RATA_MAX_NODES || !g_d[node]) return;
    start_over(g_d[node]);
    free(g_d[node]);
    g_d[node] = NULL;
}

const RataRepairResult* rata_diagnosis_accepted(int* node)
{
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!g_d[i] || !g_d[i]->accepted) continue;
        g_d[i]->accepted = false;
        *node = i;
        return rata_repair_result(g_d[i]->rep);
    }
    return NULL;
}

int rata_diagnosis_woken(void)
{
    for (int i = 0; i < rata_top.nodes; ++i) if (g_d[i] && g_d[i]->wake) { g_d[i]->wake = false; return i; }
    return -1;
}

/* ---- The map around the node ---- */

int rata_diagnosis_chain(const RataAppState* st, int node, int* out, int cap)
{
    int n = 0;
    while (st && n < cap) {
        int to = -1;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* q = &st->wires[w];
            if (!q->used || q->src_node != node) continue;
            if (q->dst_pin > 1 || (to >= 0 && to != q->dst_node)) return n;
            to = q->dst_node;
        }
        if (to < 0 || st->nodes[to].kind != RATA_NODE_AUDIO_PROC || !st->nodes[to].advised) return n;
        /* nothing else may come in: its settings are for this sound */
        for (int w = 0; w < rata_top.wires; ++w)
            if (st->wires[w].used && st->wires[w].dst_node == to && st->wires[w].src_node != node) return n;
        for (int i = 0; i < n; ++i) if (out[i] == to) return n;
        out[n++] = to;
        node = to;
    }
    return n;
}

void rata_diagnosis_offer(int node, const RataRepairStep* step, int n, wchar_t* out, int cap)
{
    int  c[RATA_REPAIR_STEPS + 2], m = rata_diagnosis_chain(g_st, node, c, RATA_REPAIR_STEPS + 2);
    bool same = m == n;
    for (int i = 0; i < n && same; ++i) same = g_st->nodes[c[i]].proc_type == step[i].type;
    if (same)   swprintf(out, (size_t)cap, n == 1 ? L"Set the one that follows" : L"Set the %d that follow", n);
    else if (m) swprintf(out, (size_t)cap, L"Replace the %d that follow%ls", m, m == 1 ? L"s" : L"");
    else        swprintf(out, (size_t)cap, n == 1 ? L"Add this processor" : L"Add these %d processors", n);
}

/* The nearest distortion that is on, upstream; -1 none */
static int drive_before(int node)
{
    if (!g_st) return -1;
    static bool seen[RATA_MAX_NODES];
    static int  q[RATA_MAX_NODES];
    int a = 0, b = 0;
    memset(seen, 0, sizeof(seen));
    q[b++] = node; seen[node] = true;
    while (a < b) {
        int n = q[a++];
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &g_st->wires[w];
            if (!wr->used || wr->dst_node != n || wr->dst_pin > 1 || wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES || seen[wr->src_node]) continue;
            const RataNode* s = &g_st->nodes[wr->src_node];
            if (s->kind == RATA_NODE_AUDIO_PROC && !s->bypass && s->fx.on &&
                (s->proc_type == RATA_APROC_OVERDRIVE || s->proc_type == RATA_APROC_DISTORTION || s->proc_type == RATA_APROC_FUZZ)) return wr->src_node;
            seen[wr->src_node] = true;
            q[b++] = wr->src_node;
        }
    }
    return -1;
}

static void name_of(int n, wchar_t* o, int cap)
{
    o[0] = 0;
    MultiByteToWideChar(CP_UTF8, 0, g_st->nodes[n].name, -1, o, cap);
    o[cap - 1] = 0;
}

static void hz_text(float f, wchar_t* o, int cap)
{
    if (f >= 1000.0f) swprintf(o, (size_t)cap, L"%.1f kHz", (double)(f / 1000.0f));
    else              swprintf(o, (size_t)cap, L"%.0f Hz", (double)f);
}

/* ---- What was found ---- */

static Find* add(Find* f, int* n, float sev, bool fix, const wchar_t* title)
{
    static Find spare;
    Find* p = *n < MAX_FIND ? &f[(*n)++] : &spare;
    p->sev = clampf(sev, 0.05f, 1.0f); p->fix = fix; p->text[0] = 0;
    wcsncpy(p->title, title, 71); p->title[71] = 0;
    return p;
}

static int find_all(Find* f, const RataNode* nd, int idx)
{
    const RataSatView* v = &D.v;
    const RataFeat*    h = &D.feat;
    const float*       p = nd->fx.val;
    int     n = 0;
    Find*   q;
    wchar_t a[32], nm[72];
    const int drv = (v->clip_rate > 0.0f || v->alias_db > -199.0f) ? drive_before(idx) : -1;
    if (drv >= 0) name_of(drv, nm, 72);

    if (v->gap_rate > 0.0f) {
        q = add(f, &n, 0.95f, false, L"The sound is interrupted");
        swprintf(q->text, 220, L"%.1f gaps a second. A device or a program delivers too late: a larger buffer there, or less load on the computer.", (double)v->gap_rate);
    }
    if (v->clip_rate > 0.0f) {
        q = add(f, &n, drv >= 0 ? 0.3f : 0.6f + 0.3f * clampf(v->clip_rate / 50.0f, 0.0f, 1.0f), false, L"Clipped before it gets here");
        if (drv >= 0) swprintf(q->text, 220, L"%.0f tops a second are cut at %.1f dB. “%ls” does that on purpose; if it rasps, lower its Drive.", (double)v->clip_rate, (double)v->clip_db, nm);
        else if (v->clip_db > -0.5f) swprintf(q->text, 220, L"%.0f tops a second are cut at full scale, up to %.1f ms. What is cut cannot be brought back: lower the level at the source.", (double)v->clip_rate, (double)v->clip_ms);
        else swprintf(q->text, 220, L"%.0f tops a second are cut at %.1f dB: it clipped earlier and was turned down afterwards. Lower the level before the place where it happens.", (double)v->clip_rate, (double)v->clip_db);
    }
    if (v->alias_db > -70.0f) {
        hz_text(v->alias_hz, a, 32);
        q = add(f, &n, clampf((v->alias_db + 75.0f) / 45.0f, 0.2f, 0.85f), false, L"Rasp: tones that belong to no note");
        if (drv >= 0) swprintf(q->text, 220, L"Aliasing at %.0f dB, strongest at %ls, under a note of %.0f Hz. Raise Oversampling in “%ls”.", (double)v->alias_db, a, (double)v->f0, nm);
        else          swprintf(q->text, 220, L"Aliasing at %.0f dB, strongest at %ls, under a note of %.0f Hz. A distortion or a synthesizer without enough oversampling does this, before RATA.", (double)v->alias_db, a, (double)v->f0);
    }
    if (v->true_db > p[RATA_ADG_CEILING] + 0.1f && v->clip_rate <= 0.0f) {
        q = add(f, &n, 0.35f + 0.15f * (v->true_db - p[RATA_ADG_CEILING]), true, L"Peaks over the ceiling");
        swprintf(q->text, 220, L"They reach %+.1f dBTP%ls. Whatever plays or encodes it may clip.", (double)v->true_db,
                 v->sample_db <= 0.0f && v->true_db > 0.0f ? L" between samples, though no sample goes over 0 dB" : L"");
    }
    if (v->travel_db > p[RATA_ADG_TRAVEL]) {
        hz_text(v->travel_hz, a, 32);
        q = add(f, &n, 0.35f + 0.08f * (v->travel_db - p[RATA_ADG_TRAVEL]), true, L"Too much bass for the speaker");
        swprintf(q->text, 220, L"%ls moves the cone to %.1f dB of what full scale does. A small speaker breaks up there and takes everything else with it.", a, (double)v->travel_db);
    }
    if (v->click_rate > 0.0f) {
        q = add(f, &n, 0.3f + 0.1f * v->click_rate, false, L"Clicks");
        swprintf(q->text, 220, L"%.1f a second: the wave jumps from one sample to the next. A cut, a bad loop or lost samples at the source.", (double)v->click_rate);
    }
    if (v->ref == RATA_SAT_REF_OK && v->dist_db > -45.0f) {
        hz_text(v->dist_hz, a, 32);
        q = add(f, &n, clampf((v->dist_db + 50.0f) / 35.0f, 0.1f, 0.95f), false, L"The path adds distortion");
        int k = swprintf(q->text, 220, L"%.1f %% of what arrives is not in the reference and no filter, delay or room explains it. Most of it around %ls", 100.0 * pow(10.0, (double)v->dist_db / 20.0), a);
        if (v->onset_db > -100.0f && k > 0 && k < 180) swprintf(q->text + k, (size_t)(220 - k), L"; it starts when the reference passes %.0f dB.", (double)v->onset_db);
        else if (k > 0 && k < 218) wcscpy(q->text + k, L".");
    }
    if (h->lufs < -100.0f || h->active_s < LEARN_S) goto sorted;

    if (h->one_side) {
        q = add(f, &n, 0.8f, true, h->one_side == 1 ? L"Only the left side sounds" : L"Only the right side sounds");
        wcscpy(q->text, L"Usual with a microphone on one input of an interface.");
    } else if (h->corr < -0.5f) {
        q = add(f, &n, 0.8f, true, L"Left and right cancel each other");
        swprintf(q->text, 220, L"Correlation %.2f. In mono (a phone, a single speaker) it nearly disappears.", (double)h->corr);
    } else if (h->voice && fabsf(h->side_db) > 2.5f && h->corr > 0.8f) {
        q = add(f, &n, 0.3f, true, L"The voice is not in the middle");
        swprintf(q->text, 220, L"%.1f dB louder on the %ls.", (double)fabsf(h->side_db), h->side_db > 0.0f ? L"left" : L"right");
    }
    if (h->dc_db > h->lufs - 20.0f && h->dc_db > -60.0f) {
        q = add(f, &n, 0.3f, true, L"DC offset");
        swprintf(q->text, 220, L"The wave is not centred (%.0f dB): it takes headroom and clicks where it is cut.", (double)h->dc_db);
    }
    const float dl = h->lufs - p[RATA_ADG_LUFS];
    if (dl < -3.0f) {
        q = add(f, &n, 0.2f - 0.03f * dl, true, L"Too quiet");
        swprintf(q->text, 220, L"%.1f LUFS, %.1f under what is wanted.", (double)h->lufs, (double)-dl);
    } else if (dl > 3.0f) {
        q = add(f, &n, 0.2f + 0.04f * dl, true, L"Too loud");
        swprintf(q->text, 220, L"%.1f LUFS, %.1f over what is wanted.", (double)h->lufs, (double)dl);
    }
    if (h->spread > rata_feat_spread_goal(h->voice) + 2.0f && h->seconds > 6.0f) {
        q = add(f, &n, 0.2f + 0.05f * (h->spread - rata_feat_spread_goal(h->voice)), true, L"The level goes up and down");
        swprintf(q->text, 220, L"%.0f LU between loud and soft passages; %ls is easy to follow up to about %.0f.", (double)h->spread,
                 h->voice ? L"a voice" : L"music", (double)rata_feat_spread_goal(h->voice));
    }
    static const wchar_t* const kTone[3][2] = {
        { L"Thin: the lows stay behind", L"Boomy: too much in the lows" },
        { L"Hollow: the mids stay behind", L"Nasal: the mids stick out" },
        { L"Dull: the highs stay behind", L"Sharp: too much in the highs" } };
    static const wchar_t* const kWhere[3] = { L"under 300 Hz", L"between 300 Hz and 2 kHz", L"over 2 kHz" };
    for (int k = 0; k < 3; ++k) {
        float t = rata_feat_tone_off(h, k);
        if (t == 0.0f) continue;
        q = add(f, &n, 0.05f + 0.05f * fabsf(t), true, kTone[k][t > 0.0f]);
        swprintf(q->text, 220, L"%.0f dB %ls than usual for %ls %ls.", (double)fabsf(t), t > 0.0f ? L"more" : L"less", h->voice ? L"a voice" : L"music", kWhere[k]);
    }
    if (h->voice && h->ess_db > -2.0f) {
        q = add(f, &n, 0.35f + 0.05f * h->ess_db, true, L"The S hisses");
        swprintf(q->text, 220, L"Between 5 and 10 kHz it is %+.0f dB against the voice.", (double)h->ess_db);
    }
    if (h->hum_hz > 0.0f && h->hum_db > h->lufs - 45.0f) {
        q = add(f, &n, 0.3f + 0.015f * (h->hum_db - h->lufs + 45.0f), true, L"Mains hum");
        swprintf(q->text, 220, L"%.0f Hz and its harmonics, %.0f dB under the sound. At the source: another socket, a balanced cable, a ground lift.", (double)h->hum_hz, (double)(h->lufs - h->hum_db));
    }
    if (h->has_pauses && h->noise_db > -190.0f && h->lufs - h->noise_db < rata_feat_snr_goal(h->voice) - 5.0f) {
        float s = h->lufs - h->noise_db;
        q = add(f, &n, 0.75f - 0.015f * s, true, L"Noise in the pauses");
        swprintf(q->text, 220, L"Only %.0f LU under the sound; from about %.0f on it is not noticed.", (double)s, (double)rata_feat_snr_goal(h->voice));
    }
sorted:
    for (int i = 1; i < n; ++i) {
        Find t = f[i];
        int  j = i - 1;
        while (j >= 0 && f[j].sev < t.sev) { f[j + 1] = f[j]; --j; }
        f[j + 1] = t;
    }
    return n;
}

/* ---- Drawing ---- */

/* Balance: the sound against what is usual (the line in the middle), and after the repair */
static int draw_balance(RataSurface* s, const RataTheme* th, HFONT f, const RataFeat* a, const RataFeat* b, int x0, int x1, int y)
{
    caption(s, th, f, x0, x1, y, a->voice ? L"Balance against a usual voice" : L"Balance against usual music", b ? L"dashed: after" : L"±15 dB");
    RECT r = { x0, y + 18, x1, y + 18 + 92 };
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
    const float cy = 0.5f * (float)(r.top + r.bottom), k = 0.5f * (float)(r.bottom - r.top - 6) / 15.0f, w = (float)(r.right - r.left - 2) / (float)RATA_HEARD_BANDS;
    rata_fill_rect(s, (RECT){ r.left + 1, (int)(cy - 5.0f * k), r.right - 1, (int)(cy + 5.0f * k) }, kOk, 0.08f);
    rata_draw_rule(s, (RECT){ r.left + 1, (int)cy, r.right - 1, (int)cy + 1 }, th->text_muted, 0.5f);
    float xy[2 * RATA_HEARD_BANDS];
    for (int i = 0; i < RATA_HEARD_BANDS; ++i) {
        float v = clampf(a->dev[i], -15.0f, 15.0f), bx = (float)r.left + 1.0f + w * (float)i;
        if (i < a->low || i > 27) v = clampf(v, -15.0f, 0.0f);
        bool wide = fabsf(v) > 5.0f && i >= a->low && i <= 27;
        int  top = (int)(v > 0.0f ? cy - v * k : cy), bot = (int)(v > 0.0f ? cy : cy - v * k);
        rata_fill_rect(s, (RECT){ (int)bx + 1, top, (int)(bx + w), bot + 1 }, wide ? kWarn : kBlue, i < a->low || i > 27 ? 0.18f : 0.6f);
    }
    if (b) {
        int n = 0;
        for (int i = b->low; i <= 27; ++i) {
            xy[2 * n] = (float)r.left + 1.0f + w * ((float)i + 0.5f);
            xy[2 * n + 1] = cy - clampf(b->dev[i], -15.0f, 15.0f) * k;
            if (n && (i & 1)) rata_draw_polyline(s, xy + 2 * (n - 1), 2, 1.8f, th->accent_hi, 1.0f);
            ++n;
        }
    }
    static const struct { int b; const wchar_t* t; } kT[5] = { { 4, L"50" }, { 10, L"200" }, { 17, L"1k" }, { 23, L"4k" }, { 27, L"10k" } };
    for (int i = 0; i < 5; ++i) {
        int x = (int)((float)r.left + 1.0f + w * ((float)kT[i].b + 0.5f));
        text(s, (RECT){ x - 20, r.bottom + 1, x + 20, r.bottom + 15 }, kT[i].t, th->text_muted, f, DT_CENTER | DT_VCENTER);
    }
    return r.bottom + 22;
}

/* The last 12.8 s: the level, and where something happened */
static int draw_history(RataSurface* s, const RataTheme* th, HFONT f, const RataSatView* v, const float* p, int x0, int x1, int y)
{
    caption(s, th, f, x0, x1, y, L"Last 12 s", L"red: clip, click, gap · amber: over · violet: cone");
    RECT r = { x0, y + 18, x1, y + 18 + 70 };
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
    const int W = r.right - r.left - 2, H = r.bottom - r.top - 16;
    const uint32_t n = v->head < RATA_SAT_SLOTS ? v->head : RATA_SAT_SLOTS;
    int cy = r.bottom - 12 - (int)(clampf((p[RATA_ADG_CEILING] + 48.0f) / 54.0f, 0.0f, 1.0f) * (float)H);
    for (uint32_t i = 0; i < n; ++i) {
        const RataSatSlot* q = &v->slot[(v->head - n + i) % RATA_SAT_SLOTS];
        int a = r.left + 1 + (int)((uint32_t)W * (RATA_SAT_SLOTS - n + i) / RATA_SAT_SLOTS), b = r.left + 1 + (int)((uint32_t)W * (RATA_SAT_SLOTS - n + i + 1u) / RATA_SAT_SLOTS);
        if (b <= a) b = a + 1;
        int t = r.bottom - 12 - (int)(clampf((q->peak_db + 48.0f) / 54.0f, 0.0f, 1.0f) * (float)H);
        rata_fill_rect(s, (RECT){ a, t, b, r.bottom - 12 }, q->over_db > 0.1f ? kWarn : kBlue, 0.55f);
        if (q->clip > 0.0f || q->click > 0.0f) rata_fill_rect(s, (RECT){ a, r.bottom - 10, b, r.bottom - 6 }, kBad, 0.95f);
        if (q->travel_db > p[RATA_ADG_TRAVEL]) rata_fill_rect(s, (RECT){ a, r.bottom - 5, b, r.bottom - 2 }, RGB(178, 120, 255), 0.9f);
    }
    rata_draw_rule(s, (RECT){ r.left + 1, cy, r.right - 1, cy + 1 }, kWarn, 0.6f);
    return r.bottom + 10;
}

/* Reference: the sound, and the part the path added */
static int draw_added(RataSurface* s, const RataTheme* th, HFONT f, const RataSatView* v, int x0, int x1, int y)
{
    wchar_t t[64];
    swprintf(t, 64, L"delay %.1f ms", (double)v->delay_ms);
    caption(s, th, f, x0, x1, y, L"Sound, and what the path adds (red)", t);
    RECT r = { x0, y + 18, x1, y + 18 + 84 };
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
    float top = -120.0f;
    for (int c = 0; c < RATA_SAT_COLS; ++c) if (v->out_db[c] > top) top = v->out_db[c];
    top += 4.0f;
    const float H = (float)(r.bottom - r.top - 4), W = (float)(r.right - r.left - 2);
    float xy[2][2 * RATA_SAT_COLS];
    for (int c = 0; c < RATA_SAT_COLS; ++c) {
        float x = (float)r.left + 1.0f + W * ((float)c + 0.5f) / (float)RATA_SAT_COLS;
        xy[0][2 * c] = xy[1][2 * c] = x;
        xy[0][2 * c + 1] = (float)r.top + 2.0f + H * clampf((top - v->out_db[c]) / 80.0f, 0.0f, 1.0f);
        xy[1][2 * c + 1] = (float)r.top + 2.0f + H * clampf((top - v->add_db[c]) / 80.0f, 0.0f, 1.0f);
        rata_fill_rect(s, (RECT){ (int)(x - 0.5f * W / RATA_SAT_COLS), (int)xy[1][2 * c + 1], (int)(x + 0.5f * W / RATA_SAT_COLS) + 1, r.bottom - 2 }, kBad, 0.18f);
    }
    rata_draw_polyline(s, xy[0], RATA_SAT_COLS, 1.4f, kBlue, 0.95f);
    rata_draw_polyline(s, xy[1], RATA_SAT_COLS, 1.4f, kBad, 0.95f);
    y = r.bottom + 8;

    caption(s, th, f, x0, x1, y, L"Added distortion by level of the reference", L"-60 .. 0 dB");
    r = (RECT){ x0, y + 18, x1, y + 18 + 52 };
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
    const float bw = (float)(r.right - r.left - 2) / (float)RATA_SAT_LEVELS;
    for (int l = 0; l < RATA_SAT_LEVELS; ++l) {
        if (v->by_level[l] <= -199.0f) continue;
        float h = clampf((v->by_level[l] + 60.0f) / 60.0f, 0.02f, 1.0f) * (float)(r.bottom - r.top - 4);
        int   a = (int)((float)r.left + 1.0f + bw * (float)l);
        rata_fill_rect(s, (RECT){ a + 1, r.bottom - 2 - (int)h, a + (int)bw, r.bottom - 2 }, v->by_level[l] > -30.0f ? kBad : v->by_level[l] > -40.0f ? kWarn : kOk, 0.75f);
    }
    return r.bottom + 10;
}

static int line2(RataSurface* s, const RataTheme* th, HFONT f, int x0, int x1, int y, const wchar_t* n, const wchar_t* a, const wchar_t* b)
{
    int w = x1 - x0;
    text(s, (RECT){ x0, y, x0 + w * 46 / 100, y + 17 }, n, th->text_soft, f, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    text(s, (RECT){ x0 + w * 46 / 100, y, x0 + w * 70 / 100, y + 17 }, a, th->text_muted, f, DT_RIGHT | DT_VCENTER);
    text(s, (RECT){ x0 + w * 70 / 100, y, x1, y + 17 }, b, th->text, f, DT_RIGHT | DT_VCENTER);
    return y + 17;
}

int rata_advice_steps(RataSurface* s, const RataTheme* th, HFONT f, const RataRepairStep* step, int n, int x0, int x1, int y, int bottom)
{
    wchar_t    title[RATA_REPAIR_STEPS + 2][100], why[RATA_REPAIR_STEPS + 2][96], a[80];
    AdviceItem it[RATA_REPAIR_STEPS + 2];
    if (n > RATA_REPAIR_STEPS + 2) n = RATA_REPAIR_STEPS + 2;
    for (int i = 0; i < n; ++i) {
        MultiByteToWideChar(CP_UTF8, 0, rata_audio_proc_name(step[i].type), -1, a, 80);
        a[79] = 0;
        MultiByteToWideChar(CP_UTF8, 0, step[i].why, -1, why[i], 96);
        why[i][95] = 0;
        swprintf(title[i], 100, L"%d  %ls", i + 1, a);
        it[i] = (AdviceItem){ title[i], why[i], 0, th->accent_hi, false };
    }
    return advice_list(s, th, f, it, n, x0, x1, y, bottom);
}

static int draw_change(RataSurface* s, const RataTheme* th, HFONT f, const RataRepairResult* o, int x0, int x1, int y)
{
    wchar_t a[96], b[96];
    const RataFeat *p = &o->before, *q = &o->after;
    y = line2(s, th, f, x0, x1, y, L"", L"before", L"after");
    swprintf(a, 96, L"%.1f", (double)p->lufs); swprintf(b, 96, L"%.1f LUFS", (double)q->lufs);
    y = line2(s, th, f, x0, x1, y, L"Loudness", a, b);
    swprintf(a, 96, L"%.1f", (double)p->spread); swprintf(b, 96, L"%.1f LU", (double)q->spread);
    y = line2(s, th, f, x0, x1, y, L"Loud to soft", a, b);
    float d[2] = { 0.0f, 0.0f };
    const int n = 28 - p->low;
    for (int i = p->low; i < 28; ++i) { d[0] += fabsf(p->dev[i]) / (float)n; d[1] += fabsf(q->dev[i]) / (float)n; }
    swprintf(a, 96, L"%.1f", (double)d[0]); swprintf(b, 96, L"%.1f dB", (double)d[1]);
    y = line2(s, th, f, x0, x1, y, L"Off balance, mean", a, b);
    if (p->noise_db > -190.0f) {
        swprintf(a, 96, L"%.0f", (double)(p->noise_db - p->lufs));
        if (q->noise_db > -190.0f) swprintf(b, 96, L"%.0f LU", (double)(q->noise_db - q->lufs)); else wcscpy(b, L"silent");
        y = line2(s, th, f, x0, x1, y, L"Noise under the sound", a, b);
    }
    swprintf(a, 96, L"%.1f", (double)p->peak_db); swprintf(b, 96, L"%.1f dBTP", (double)o->peak_after);
    return line2(s, th, f, x0, x1, y, L"Highest peak", a, b) + 8;
}

static void hear(struct RataAudioEngine* audio, const RataNode* nd, int idx)
{
    uint32_t sr = rata_audio_get_sr(audio);
    if (D.sr != sr) {
        start_over(g_cur);
        D.sr  = sr;
        D.sat = rata_sat_create(sr);
        D.ear = rata_heard_create(sr);
        D.pos = rata_analyzer_now(idx);
    }
    if (!D.sat || !D.ear) return;
    const RataSatParams sp = { nd->fx.val[RATA_ADG_CEILING], nd->fx.val[RATA_ADG_SPEAKER], nd->fx.val[RATA_ADG_TRAVEL] };
    for (;;) {
        bool     ref = false;
        uint32_t lost = 0, n = rata_analyzer_next(audio, idx, &D.pos, CHUNK, g_in, g_ref, &ref, &lost);
        if (!n) break;
        if (lost) rata_sat_reset(D.sat);          /* the window was not drawn for seconds: no false gaps or clicks */
        rata_sat_push(D.sat, &sp, g_in, ref ? g_ref : NULL, n);
        rata_heard_push(D.ear, g_in, n);
    }
    rata_sat_view(D.sat, &D.v);
    ULONGLONG now = GetTickCount64();
    if (now - D.feat_ms > 250u) { D.feat_ms = now; rata_heard_feat(D.ear, (int)nd->fx.val[RATA_ADG_CONTENT], &D.feat); }
}

#define COL_GAP 22

static RataGoal goal_of(const RataNode* nd)
{
    const float* p = nd->fx.val;
    RataGoal g;
    g.content = D.feat.voice ? RATA_CONTENT_VOICE : RATA_CONTENT_MUSIC;
    g.lufs = p[RATA_ADG_LUFS]; g.ceiling_db = p[RATA_ADG_CEILING]; g.speaker_hz = p[RATA_ADG_SPEAKER];
    g.low_cut = D.v.travel_db > p[RATA_ADG_TRAVEL];
    g.strength = p[RATA_ADG_STRENGTH] / 100.0f;
    return g;
}

void rata_diagnosis_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big, struct RataAudioEngine* audio,
                           const RataNode* nd, int idx, RECT box, POINT mpt)
{
    if (!use(idx)) return;
    /* Left: what it says and does. Right: what it sees */
    const int x0 = box.left + 14, x1 = (box.left + box.right - COL_GAP) / 2, r0 = x1 + COL_GAP, r1 = box.right - 14;
    const int by = box.bottom - 38;                     /* the buttons */
    int       y  = box.top, yr = box.top + 4;
    SetRectEmpty(&D.b_main); SetRectEmpty(&D.b_drop);
    if (nd->bypass) {
        /* It rests; the repair that was accepted stays in view */
        D.off = true;
        const RataRepairResult* o = D.applied ? rata_repair_result(D.rep) : NULL;
        text(s, (RECT){ x0, y, x1, y + 34 }, L"Resting", th->text_muted, f_big, DT_LEFT | DT_VCENTER);
        y = para(s, x0, x1, y + 38, o ? L"The repair is after this node; Undo takes it back. Let it listen to judge the sound that arrives here again."
                                      : L"It does not listen. Let it listen to judge the sound that arrives here.", th->text_soft, f_sm) + 8;
        D.b_main = (RECT){ x0, by, x1, by + 26 };
        button(s, th, f_sm, D.b_main, L"Listen again", true, mpt);
        if (!o) return;
        rata_advice_steps(s, th, f_sm, o->step, o->n, x0, x1, y, by - 8);
        yr = draw_balance(s, th, f_sm, &o->before, &o->after, r0, r1, yr);
        draw_change(s, th, f_sm, o, r0, r1, yr);
        return;
    }
    if (D.off) start_over(g_cur);                       /* turned on again: from the beginning */
    hear(audio, nd, idx);
    D.goal = goal_of(nd);
    static Find f[MAX_FIND];
    const int   n = find_all(f, nd, idx);
    const bool  some = D.feat.lufs > -100.0f, known = some && D.feat.active_s >= LEARN_S;
    wchar_t     t[160];

    /* What it says in one line */
    bool fix = false;
    for (int i = 0; i < n; ++i) fix = fix || f[i].fix;
    if (n)           swprintf(t, 160, n == 1 ? L"1 problem" : L"%d problems", n);
    else if (known)  wcscpy(t, L"Nothing wrong");
    else             wcscpy(t, some ? L"Listening…" : L"No sound yet");
    text(s, (RECT){ x0, y, x1, y + 34 }, t, n ? th->accent_hi : known ? kOk : th->text_muted, f_big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 36;
    if (known) swprintf(t, 160, L"%ls · %.1f LUFS · %.1f dBTP · last %.0f s", D.feat.voice ? L"Voice" : L"Music", (double)D.feat.lufs, (double)D.v.true_db, (double)D.feat.seconds);
    else       wcscpy(t, L"It judges the sound as a whole after 3 seconds of it");
    text(s, (RECT){ x0, y, x1, y + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 24;

    const wchar_t* ref = D.v.ref == RATA_SAT_REF_SEARCH ? L"Reference: looking for the same sound in what arrives…"
                       : D.v.ref == RATA_SAT_REF_LEARN  ? L"Reference: learning the path…"
                       : D.v.ref == RATA_SAT_REF_OTHER  ? L"Reference: it is not the sound that arrives here. Wire to the ring what goes into the path (or what the speaker plays)." : NULL;
    const RataRepairResult* o = rata_repair_result(D.rep);
    const bool buttons = D.rep || (known && fix);
    int        bottom = buttons ? by - 8 : box.bottom - 8;
    int        steps  = o && o->n ? o->n * 18 + 8 : o ? 40 : 0;      /* what the repair needs at least */

    AdviceItem it[MAX_FIND];
    for (int i = 0; i < n; ++i) it[i] = (AdviceItem){ f[i].title, f[i].text, f[i].sev > 0.6f ? kBad : f[i].sev > 0.3f ? kWarn : kBlue, th->text, true };
    if (ref) {
        GdiFlush();
        int h = rata_measure_text_wrap(s->hdc, ref, f_sm, x1 - x0);
        bottom -= h + 6;
        para(s, x0, x1, bottom + 2, ref, D.v.ref == RATA_SAT_REF_OTHER ? kWarn : th->text_muted, f_sm);
    }
    y = advice_list(s, th, f_sm, it, n, x0, x1, y, bottom - steps) + 4;

    /* The repair */
    if (D.rep && !o) {
        RECT r = { x0, by, x1, by + 26 };
        rata_fill_round_rect(s, r, 5.0f, th->bg_chrome, th->border, 0.7f);
        int w = (int)((float)(r.right - r.left) * rata_repair_progress(D.rep));
        if (w > 8) rata_fill_round_rect(s, (RECT){ r.left, r.top, r.left + w, r.bottom }, 5.0f, th->accent_soft, th->border, 0.0f);
        text(s, r, L"Trying processors on what was just heard…", th->text_soft, f_sm, DT_CENTER | DT_VCENTER);
    } else if (o && o->n) {
        rata_advice_steps(s, th, f_sm, o->step, o->n, x0, x1, y, bottom);
        rata_diagnosis_offer(idx, o->step, o->n, t, 160);
        D.b_main = (RECT){ x0, by, x0 + (x1 - x0) * 68 / 100, by + 26 };
        D.b_drop = (RECT){ D.b_main.right + 8, by, x1, by + 26 };
        button(s, th, f_sm, D.b_main, t, true, mpt);
        button(s, th, f_sm, D.b_drop, L"Discard", false, mpt);
    } else if (o) {
        para(s, x0, x1, y, L"No processor makes this better: what is listed is repaired at its source.", th->text_soft, f_sm);
        D.b_drop = (RECT){ x0, by, x1, by + 26 };
        button(s, th, f_sm, D.b_drop, L"Close", false, mpt);
    } else if (known && fix) {
        D.b_main = (RECT){ x0, by, x1, by + 26 };
        button(s, th, f_sm, D.b_main, L"Find a repair", true, mpt);
    }

    /* Right */
    if (known) yr = draw_balance(s, th, f_sm, o && o->n ? &o->before : &D.feat, o && o->n ? &o->after : NULL, r0, r1, yr);
    if (o && o->n) yr = draw_change(s, th, f_sm, o, r0, r1, yr);
    if (!(o && o->n && D.v.ref == RATA_SAT_REF_OK)) yr = draw_history(s, th, f_sm, &D.v, nd->fx.val, r0, r1, yr);
    if (D.v.ref == RATA_SAT_REF_OK) draw_added(s, th, f_sm, &D.v, r0, r1, yr);
    else if (D.v.ref == RATA_SAT_REF_NONE && !(o && o->n))
        para(s, r0, r1, yr, L"To measure a path or a speaker, wire what goes into it to the ring: the sound before the chain, or the music while a microphone listens to the speaker.", th->text_muted, f_sm);
}

bool rata_diagnosis_over(int node, POINT pt) { return node >= 0 && node < RATA_MAX_NODES && g_d[node] && (PtInRect(&g_d[node]->b_drop, pt) || PtInRect(&g_d[node]->b_main, pt)); }

bool rata_diagnosis_click(int node, POINT pt)
{
    if (!rata_diagnosis_over(node, pt)) return false;
    g_cur = g_d[node];
    if (PtInRect(&D.b_drop, pt)) {
        rata_repair_free(D.rep);
        D.rep = NULL; D.applied = false;
        return true;
    }
    if (D.off) { D.wake = true; return true; }
    if (!D.rep) {
        uint32_t n = 0;
        float* lr = rata_heard_copy(D.ear, 12.0f, &n);
        if (lr) D.rep = rata_repair_start(lr, n, D.sr, &D.goal);
        D.applied = false;
    } else if (rata_repair_result(D.rep)) {
        D.accepted = D.applied = true;
    }
    return true;
}
