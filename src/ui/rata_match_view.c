#include "ui/rata_match_view.h"
#include "ui/rata_advice_draw.h"
#include "ui/rata_analyzer.h"
#include "ui/rata_diagnosis.h"
#include "audio/rata_audio.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHUNK 4096u
#define QUIET_DB (-60.0f)

/* What one input has played: silence between notes stays, dead air does not */
typedef struct Side {
    float*   lr;
    uint32_t n, cap;
    uint32_t quiet;                 /* frames of silence in a row */
    float    level;                 /* now, dB */
} Side;

typedef struct MatchState {
    uint32_t     sr, pos;
    Side         side[2];           /* 0 the main inputs, 1 the ring */
    int          base;              /* which of them is the base */
    unsigned     parts;
    RataMatch*   m;
    bool         off, applied, accepted, wake;
    RECT         b_main, b_drop, b_again[2];
} MatchState;

static MatchState* g_m[RATA_MAX_NODES];    /* one for each Match on the map */
static MatchState* g_cur;                  /* the one being drawn or clicked */
#define M (*g_cur)

static const RataAppState* g_st;
static float g_in[CHUNK * 2u], g_ref[CHUNK * 2u];

void rata_match_view_map(const RataAppState* st) { g_st = st; }

static void start_over(MatchState* m)
{
    rata_match_free(m->m);
    free(m->side[0].lr); free(m->side[1].lr);
    memset(m, 0, sizeof(*m));
}

void rata_match_view_close(int node)
{
    if (node < 0 || node >= RATA_MAX_NODES || !g_m[node]) return;
    start_over(g_m[node]);
    free(g_m[node]);
    g_m[node] = NULL;
}

const RataMatchResult* rata_match_view_accepted(int* node)
{
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!g_m[i] || !g_m[i]->accepted) continue;
        g_m[i]->accepted = false;
        *node = i;
        return rata_match_result(g_m[i]->m);
    }
    return NULL;
}

int rata_match_view_woken(void)
{
    for (int i = 0; i < rata_top.nodes; ++i) if (g_m[i] && g_m[i]->wake) { g_m[i]->wake = false; return i; }
    return -1;
}

static void forget(int side) { M.side[side].n = M.side[side].quiet = 0; }

static void drop_result(void) { rata_match_free(M.m); M.m = NULL; M.applied = false; }

static void remember(Side* s, const float* lr, uint32_t n)
{
    float pk = 0.0f;
    for (uint32_t i = 0; i < 2u * n; ++i) { float a = fabsf(lr[i]); if (a > pk) pk = a; }
    float db = pk > 1e-7f ? 20.0f * log10f(pk) : -140.0f;
    s->level = db > s->level ? db : s->level + (db - s->level) * 0.2f;
    s->quiet = db > QUIET_DB ? 0u : s->quiet + n;
    if (s->quiet > M.sr || (!s->n && s->quiet)) return;
    if (n > s->cap - s->n) n = s->cap - s->n;
    for (uint32_t i = 0; i < 2u * n; ++i) s->lr[2u * s->n + i] = isfinite(lr[i]) ? lr[i] : 0.0f;
    s->n += n;
}

static void hear(struct RataAudioEngine* audio, const RataNode* nd, int idx)
{
    uint32_t sr = rata_audio_get_sr(audio);
    if (M.sr != sr) {
        start_over(g_cur);
        M.sr = sr;
        M.base = nd->fx.val[RATA_AMT_BASE] > 0.5f;
        for (int i = 0; i < 2; ++i) {
            M.side[i].cap = (uint32_t)(RATA_MATCH_SECONDS * (float)sr);
            M.side[i].lr  = (float*)malloc((size_t)M.side[i].cap * 2u * sizeof(float));
            if (!M.side[i].lr) M.side[i].cap = 0;
            M.side[i].level = -140.0f;
        }
        M.pos = rata_analyzer_now(idx);
    }
    for (;;) {
        bool     ref;                                /* without one, silence */
        uint32_t n = rata_analyzer_next(audio, idx, &M.pos, CHUNK, g_in, g_ref, &ref, NULL);
        if (!n) break;
        remember(&M.side[0], g_in, n);
        remember(&M.side[1], g_ref, n);
    }
}

/* The node that feeds this input; "" none, its name otherwise */
static void fed_by(int idx, int side, wchar_t* o, int cap)
{
    o[0] = 0;
    int n = 0;
    for (int w = 0; g_st && w < rata_top.wires; ++w) {
        const RataWire* q = &g_st->wires[w];
        if (!q->used || q->dst_node != idx || (q->dst_pin > 1) != (side == 1) || q->src_node < 0 || q->src_node >= RATA_MAX_NODES) continue;
        wchar_t nm[64];
        MultiByteToWideChar(CP_UTF8, 0, g_st->nodes[q->src_node].name, -1, nm, 64);
        nm[63] = 0;
        if (n && wcscmp(o, nm) == 0) continue;
        if (!n) { wcsncpy(o, nm[0] ? nm : L"Something", (size_t)cap - 1u); o[cap - 1] = 0; }
        ++n;
    }
    if (n > 1) { size_t k = wcslen(o); if ((int)k < cap - 12) swprintf(o + k, (size_t)cap - k, L" and %d more", n - 1); }
}

static float secs(int side) { return M.sr ? (float)M.side[side].n / (float)M.sr : 0.0f; }
static bool  full(int side) { return M.side[side].cap && M.side[side].n >= M.side[side].cap; }

static void start(void)
{
    float* p[2] = { NULL, NULL };
    for (int i = 0; i < 2; ++i) {
        p[i] = (float*)malloc((size_t)M.side[i].n * 2u * sizeof(float) + 16u);
        if (p[i]) memcpy(p[i], M.side[i].lr, (size_t)M.side[i].n * 2u * sizeof(float));
    }
    const int b = M.base, t = 1 - M.base;
    M.applied = false;
    M.m = rata_match_start(p[b], M.side[b].n, p[t], M.side[t].n, M.sr, M.parts);
}

/* ---- Drawing ---- */

static int draw_side(RataSurface* s, const RataTheme* th, HFONT f, const wchar_t* role, int side, int idx, bool live, int x0, int x1, int y, POINT m)
{
    wchar_t nm[96], t[96];
    fed_by(idx, side, nm, 96);
    const COLORREF col = side == M.base ? kBlue : kWarn;
    rata_draw_circle_aa(s, (float)x0 + 4.0f, (float)y + 8.5f, 4.0f, col, 1.0f);
    text(s, (RECT){ x0 + 16, y, x0 + 66, y + 17 }, role, th->text, f, DT_LEFT | DT_VCENTER);
    if (nm[0]) text(s, (RECT){ x0 + 66, y, x1, y + 17 }, nm, th->text_soft, f, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    else text(s, (RECT){ x0 + 66, y, x1, y + 17 }, side ? L"wire it to the ring" : L"wire it to the two inputs", kWarn, f, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 20;
    RECT r = { x0 + 16, y, x1 - 62, y + 20 };
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
    const float k = clampf(secs(side) / RATA_MATCH_SECONDS, 0.0f, 1.0f);
    const int   w = (int)(k * (float)(r.right - r.left));
    if (w > 1) rata_fill_rect(s, (RECT){ r.left, r.bottom - 4, r.left + w, r.bottom - 1 }, col, 0.95f);
    if (full(side))                              swprintf(t, 96, L"%.0f s remembered", (double)secs(side));
    else if (live && nm[0] && M.side[side].level < QUIET_DB) swprintf(t, 96, secs(side) > 0.0f ? L"%.0f s, waiting for more" : L"waiting for it to sound", (double)secs(side));
    else                                         swprintf(t, 96, L"%.0f of %.0f s", (double)secs(side), (double)RATA_MATCH_SECONDS);
    text(s, (RECT){ r.left + 6, r.top - 1, r.right - 4, r.bottom - 3 }, t, th->text, f, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    M.b_again[side] = (RECT){ x1 - 56, y, x1, y + 20 };
    button(s, th, f, M.b_again[side], L"Again", false, m);
    return y + 28;
}

static int draw_like(RataSurface* s, const RataTheme* th, HFONT f, const RataMatchResult* o, int x0, int x1, int y)
{
    static const wchar_t* const kN[RATA_MATCH_ASPECTS] = { L"Balance", L"Breakup", L"Dynamics", L"Echo, room" };
    wchar_t t[48];
    caption(s, th, f, x0, x1, y, L"How alike", L"before and after");
    y += 18;
    for (int i = 0; i < RATA_MATCH_ASPECTS; ++i) {
        const int a = x0 + 78, b = x1 - 84;
        text(s, (RECT){ x0, y, a, y + 16 }, kN[i], th->text_soft, f, DT_LEFT | DT_VCENTER);
        rata_fill_round_rect(s, (RECT){ a, y + 5, b, y + 11 }, 3.0f, th->bg_canvas, th->border, 0.8f);
        const int wb = (int)(clampf(o->before[i], 0.0f, 100.0f) * 0.01f * (float)(b - a)), wa = (int)(clampf(o->after[i], 0.0f, 100.0f) * 0.01f * (float)(b - a));
        rata_fill_rect(s, (RECT){ a + 1, y + 6, a + wa, y + 10 }, kOk, 0.85f);
        rata_fill_rect(s, (RECT){ a + 1, y + 6, a + (wb < wa ? wb : wa), y + 10 }, kBlue, 1.0f);
        swprintf(t, 48, L"%.0f → %.0f %%", (double)o->before[i], (double)o->after[i]);
        text(s, (RECT){ b + 4, y, x1, y + 16 }, t, o->after[i] < o->before[i] - 2.0f ? kWarn : o->after[i] > 80.0f ? kOk : o->after[i] > 55.0f ? th->text_soft : kWarn, f, DT_RIGHT | DT_VCENTER);
        y += 17;
    }
    return y + 8;
}

static void curve(RataSurface* s, RECT r, const float* v, int lo, int hi, float top, COLORREF c, float w, bool dash)
{
    float xy[2 * RATA_HEARD_BANDS];
    int   n = 0;
    for (int i = lo; i < hi; ++i, ++n) {
        xy[2 * n]     = (float)r.left + 3.0f + (float)(r.right - r.left - 6) * (float)(i - lo) / (float)(hi - lo - 1);
        xy[2 * n + 1] = (float)r.top + 3.0f + (float)(r.bottom - r.top - 6) * clampf((top - v[i]) / 45.0f, 0.0f, 1.0f);
        if (dash && n && (n & 1)) rata_draw_polyline(s, xy + 2 * (n - 1), 2, w, c, 1.0f);
    }
    if (!dash) rata_draw_polyline(s, xy, n, w, c, 0.95f);
}

static int draw_balance(RataSurface* s, const RataTheme* th, HFONT f, const RataMatchResult* o, int x0, int x1, int y)
{
    caption(s, th, f, x0, x1, y, L"Balance", L"blue: base · amber: target · green: after");
    RECT r = { x0, y + 18, x1, y + 18 + 96 };
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
    float top = -200.0f;
    for (int i = o->lo; i < o->hi; ++i) { top = fmaxf(top, o->target[i]); top = fmaxf(top, o->base[i]); }
    curve(s, r, o->base, o->lo, o->hi, top + 3.0f, kBlue, 1.4f, false);
    curve(s, r, o->target, o->lo, o->hi, top + 3.0f, kWarn, 1.8f, false);
    if (o->n) curve(s, r, o->out, o->lo, o->hi, top + 3.0f, kOk, 1.8f, true);
    static const struct { int b; const wchar_t* t; } kT[5] = { { 4, L"50" }, { 10, L"200" }, { 17, L"1k" }, { 23, L"4k" }, { 27, L"10k" } };
    for (int i = 0; i < 5; ++i) {
        if (kT[i].b < o->lo || kT[i].b >= o->hi) continue;
        int x = r.left + 3 + (r.right - r.left - 6) * (kT[i].b - o->lo) / (o->hi - o->lo - 1);
        if (x < r.left + 8) x = r.left + 8;
        text(s, (RECT){ x - 20, r.bottom + 1, x + 20, r.bottom + 15 }, kT[i].t, th->text_muted, f, DT_CENTER | DT_VCENTER);
    }
    return r.bottom + 22;
}

static unsigned parts_of(const RataNode* nd)
{
    const float* v = nd->fx.val;
    return (v[RATA_AMT_EQ] > 0.5f ? RATA_MATCH_DO_EQ : 0u) | (v[RATA_AMT_DRIVE] > 0.5f ? RATA_MATCH_DO_DRIVE : 0u) |
           (v[RATA_AMT_DYN] > 0.5f ? RATA_MATCH_DO_DYN : 0u) | (v[RATA_AMT_SPACE] > 0.5f ? RATA_MATCH_DO_SPACE : 0u) |
           (v[RATA_AMT_LEVEL] > 0.5f ? RATA_MATCH_DO_LEVEL : 0u);
}

#define COL_GAP 22

void rata_match_view_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big, struct RataAudioEngine* audio,
                            const RataNode* nd, int idx, RECT box, POINT mpt)
{
    if (!g_m[idx]) g_m[idx] = (MatchState*)calloc(1, sizeof(MatchState));
    g_cur = g_m[idx];
    if (!g_cur) return;
    /* Left: what it hears and proposes. Right: how alike they are */
    const int x0 = box.left + 14, x1 = (box.left + box.right - COL_GAP) / 2, r0 = x1 + COL_GAP, r1 = box.right - 14;
    const int by = box.bottom - 38;                     /* the buttons */
    int       y  = box.top, yr = box.top + 4;
    if (nd->bypass) M.off = true;                       /* it rests; what it found stays in view */
    else {
        if (M.off) start_over(g_cur);                   /* turned on again: from the beginning */
        hear(audio, nd, idx);
    }
    SetRectEmpty(&M.b_main); SetRectEmpty(&M.b_drop); SetRectEmpty(&M.b_again[0]); SetRectEmpty(&M.b_again[1]);
    const int      base  = nd->fx.val[RATA_AMT_BASE] > 0.5f;
    const unsigned parts = parts_of(nd);
    if (!nd->bypass) {
        if ((base != M.base || parts != M.parts) && M.m) drop_result();
        M.base = base; M.parts = parts;
    }
    const RataMatchResult* o = rata_match_result(M.m);
    wchar_t t[200], nm[2][96];
    for (int i = 0; i < 2; ++i) fed_by(idx, i, nm[i], 96);
    const bool wired = nm[0][0] && nm[1][0], enough = secs(0) >= RATA_MATCH_MIN_S && secs(1) >= RATA_MATCH_MIN_S;
    if (!nd->bypass && !M.m && full(0) && full(1)) start();

    const wchar_t* head = nd->bypass ? L"Resting" : o ? (!o->ok ? L"No answer" : o->n ? L"Found" : L"Already alike")
                        : M.m ? L"Comparing…" : !wired ? L"Waiting for two sounds" : L"Listening…";
    text(s, (RECT){ x0, y, x1, y + 34 }, head, o && o->ok && !nd->bypass ? kOk : M.m ? th->accent_hi : th->text_muted, f_big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 38;

    if (nd->bypass) {
        y = para(s, x0, x1, y, o && M.applied ? L"The chain is after this node; Undo takes it back. To compare again, with other sounds or settings, let it listen."
                                              : L"It does nothing to the sound and does not listen. Let it listen to compare the two inputs again.", th->text_soft, f_sm) + 8;
        M.b_main = (RECT){ x0, by, x1, by + 26 };
        button(s, th, f_sm, M.b_main, L"Listen again", true, mpt);
        if (!o) return;
        rata_advice_steps(s, th, f_sm, o->step, o->n, x0, x1, y, by - 8);
        yr = draw_like(s, th, f_sm, o, r0, r1, yr);
        draw_balance(s, th, f_sm, o, r0, r1, yr);
        return;
    }

    y = draw_side(s, th, f_sm, L"Base", base, idx, !o, x0, x1, y, mpt);
    y = draw_side(s, th, f_sm, L"Target", 1 - base, idx, !o, x0, x1, y, mpt) + 4;

    if (M.m && !o) {
        RECT r = { x0, by, x1, by + 26 };
        rata_fill_round_rect(s, r, 5.0f, th->bg_chrome, th->border, 0.7f);
        int w = (int)((float)(r.right - r.left) * rata_match_progress(M.m));
        if (w > 8) rata_fill_round_rect(s, (RECT){ r.left, r.top, r.left + w, r.bottom }, 5.0f, th->accent_soft, th->border, 0.0f);
        text(s, r, L"Trying chains on the base…", th->text_soft, f_sm, DT_CENTER | DT_VCENTER);
    }
    if (!o) {
        if (!M.m && wired && enough) {
            M.b_main = (RECT){ x0, by, x1, by + 26 };
            button(s, th, f_sm, M.b_main, L"Compare with what there is", true, mpt);
        }
        para(s, r0, r1, yr, L"They do not have to sound at the same time, nor play the same notes. The closer the way of playing, the closer the result; "
                            L"the target best alone, without the rest of the song. It starts by itself when both are full.", th->text_muted, f_sm);
        return;
    }
    M.b_drop = (RECT){ x0, by, x1, by + 26 };
    if (!o->ok) {
        para(s, x0, x1, y, L"There was too little sound in one of them.", th->text_soft, f_sm);
        button(s, th, f_sm, M.b_drop, L"Listen again", false, mpt);
        return;
    }
    if (o->n) {
        rata_advice_steps(s, th, f_sm, o->step, o->n, x0, x1, y, by - 8);
        rata_diagnosis_offer(idx, o->step, o->n, t, 200);
        M.b_main = (RECT){ x0, by, x0 + (x1 - x0) * 62 / 100, by + 26 };
        M.b_drop.left = M.b_main.right + 8;
        button(s, th, f_sm, M.b_main, t, true, mpt);
    } else para(s, x0, x1, y, L"Nothing has to be added: what is different between them is less than between two takes of the same sound.", th->text_soft, f_sm);
    button(s, th, f_sm, M.b_drop, L"Listen again", false, mpt);

    yr = draw_like(s, th, f_sm, o, r0, r1, yr);
    yr = draw_balance(s, th, f_sm, o, r0, r1, yr);
    if (o->note[0]) {
        MultiByteToWideChar(CP_UTF8, 0, o->note, -1, t, 200);
        t[199] = 0;
        para(s, r0, r1, yr, t, kWarn, f_sm);
    }
}

bool rata_match_view_over(int node, POINT pt)
{
    const MatchState* m = node >= 0 && node < RATA_MAX_NODES ? g_m[node] : NULL;
    return m && (PtInRect(&m->b_again[0], pt) || PtInRect(&m->b_again[1], pt) || PtInRect(&m->b_drop, pt) || PtInRect(&m->b_main, pt));
}

bool rata_match_view_click(int node, POINT pt)
{
    if (!rata_match_view_over(node, pt)) return false;
    g_cur = g_m[node];
    for (int i = 0; i < 2; ++i) if (PtInRect(&M.b_again[i], pt)) { drop_result(); forget(i); return true; }
    if (PtInRect(&M.b_drop, pt)) { drop_result(); forget(0); forget(1); return true; }
    if (M.off) M.wake = true;
    else if (!M.m) start();
    else if (rata_match_result(M.m)) M.accepted = M.applied = true;
    return true;
}
