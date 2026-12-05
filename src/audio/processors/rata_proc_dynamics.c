/* Compressor and Limiter (table-driven).

   Compressor, per channel:
     detector  : sidechain low cut (2nd order), then a blend of peak and RMS (sine-calibrated,
                 so a sine reads the same level both ways) over the RMS window; Stereo Link
                 moves each channel's level toward the louder one
     curve     : rata_comp_curve_gr() (threshold, ratio, soft knee, range), shared with the
                 inspector's transfer graph
     timing    : gain reduction smoothed in dB: attack toward more reduction, then Hold, then
                 release
     lookahead : the audio is delayed, the detector is not
     output    : makeup (or auto makeup), parallel mix against the delayed dry signal

   Limiter (brickwall with lookahead L samples):
     required gain r[n] = curve(level) / level (rata_lim_curve: input gain, ceiling, knee)
     m[n] = min(r[n - L .. n]); s[n] = mean(m[n - L + 1 .. n]); output x[n - L] * g[n]
     Every m in that mean is <= r[n - L], so s <= r[n - L]: no sample exceeds the ceiling, and the
     gain ramps down over the lookahead instead of jumping. Release only slows rises of s, so
     it keeps that bound. A final clamp to the ceiling covers rounding. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

/* ---- Compressor ---------------------------------------------------------------------------- */

typedef struct Cmp {
    float    sr;
    RataBq   hpf;
    bool     hpf_on;
    RataDl   la[2];
    float    ms[2];          /* mean square */
    float    gr[2];          /* smoothed gain reduction, dB (<= 0) */
    uint32_t hold[2];
    float    s_mk, s_mix;    /* smoothed makeup (linear) and mix */
    bool     s_init;
    float    m_in, m_gr;     /* meters of the last block: loudest detector level, deepest reduction */
} Cmp;

void* rata_comp_create(uint32_t sr)
{
    Cmp* c = (Cmp*)calloc(1, sizeof(Cmp));
    if (!c) return NULL;
    c->sr = (float)(sr ? sr : 48000u);
    uint32_t n = (uint32_t)(RATA_DYN_MAX_LOOKAHEAD_MS * 0.001f * c->sr) + 8u;
    if (!rata_dl_alloc(&c->la[0], n) || !rata_dl_alloc(&c->la[1], n)) { rata_comp_destroy(c); return NULL; }
    rata_bq_identity(&c->hpf);
    c->m_in = -120.0f;
    return c;
}

void rata_comp_destroy(void* p)
{
    Cmp* c = (Cmp*)p;
    if (!c) return;
    rata_dl_free(&c->la[0]);
    rata_dl_free(&c->la[1]);
    free(c);
}

void rata_comp_reset(void* p)
{
    Cmp* c = (Cmp*)p;
    if (!c) return;
    rata_dl_clear(&c->la[0]);
    rata_dl_clear(&c->la[1]);
    rata_bq_clear(&c->hpf);
    memset(c->ms, 0, sizeof(c->ms));
    memset(c->gr, 0, sizeof(c->gr));
    memset(c->hold, 0, sizeof(c->hold));
    c->s_init = false;
    c->m_in = -120.0f;
    c->m_gr = 0.0f;
}

void rata_comp_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Cmp* c = (Cmp*)p;
    if (!c || !fx) return;
    double f = fx->val[RATA_CMP_SC_HPF], fs = (double)sr;
    bool on = f > 20.5 && f < fs * 0.45;
    if (on) {
        rata_bq_hp(&c->hpf, f, 0.7071, fs);
        if (!c->hpf_on) rata_bq_clear(&c->hpf);
    }
    c->hpf_on = on;
}

void rata_comp_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Cmp* c = (Cmp*)p;
    if (!c || !fx) return;
    const float* v = fx->val;
    const float sr = c->sr;
    float thr   = v[RATA_CMP_THRESH];
    float ratio = rata_proc_clampf(v[RATA_CMP_RATIO], 1.0f, 100.0f);
    float knee  = rata_proc_clampf(v[RATA_CMP_KNEE], 0.0f, 48.0f);
    float range = rata_proc_clampf(v[RATA_CMP_RANGE], 0.5f, 96.0f);
    float ka    = rata_coef_ms(rata_proc_clampf(v[RATA_CMP_ATTACK], 0.01f, 1000.0f), sr);
    float kr    = rata_coef_ms(rata_proc_clampf(v[RATA_CMP_RELEASE], 1.0f, 10000.0f), sr);
    uint32_t hold_n = (uint32_t)(rata_proc_clampf(v[RATA_CMP_HOLD], 0.0f, 5000.0f) * 0.001f * sr);
    float det   = rata_proc_clampf(v[RATA_CMP_DETECT] * 0.01f, 0.0f, 1.0f);
    float krms  = rata_coef_ms(rata_proc_clampf(v[RATA_CMP_RMS_TIME], 0.5f, 1000.0f), sr);
    float link  = rata_proc_clampf(v[RATA_CMP_LINK] * 0.01f, 0.0f, 1.0f);
    uint32_t la = (uint32_t)(rata_proc_clampf(v[RATA_CMP_LOOKAHEAD], 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS) * 0.001f * sr + 0.5f);
    float mk_db = v[RATA_CMP_MAKEUP] + ((v[RATA_CMP_AUTO_MAKEUP] >= 0.5f) ? rata_comp_auto_makeup(thr, ratio, knee, range) : 0.0f);
    float t_mk  = rata_db_to_lin(mk_db);
    float t_mix = rata_proc_clampf(v[RATA_CMP_MIX] * 0.01f, 0.0f, 1.0f);
    if (!c->s_init) { c->s_mk = t_mk; c->s_mix = t_mix; c->s_init = true; }
    const float ks = rata_coef_ms(20.0f, sr);
    float m_in = -120.0f, m_gr = 0.0f;

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u], lr[f * 2u + 1u] };
        c->s_mk  += (t_mk - c->s_mk) * ks;
        c->s_mix += (t_mix - c->s_mix) * ks;

        float lvl[2];
        for (int ch = 0; ch < 2; ++ch) {
            float s = c->hpf_on ? rata_bq_tick(&c->hpf, ch, x[ch]) : x[ch];
            c->ms[ch] += krms * (s * s - c->ms[ch]);
            float pk  = fabsf(s);
            float rms = sqrtf(2.0f * c->ms[ch]);          /* sine-calibrated */
            lvl[ch] = pk + det * (rms - pk);
        }
        float mx = fmaxf(lvl[0], lvl[1]);
        for (int ch = 0; ch < 2; ++ch) {
            float l = lvl[ch] + link * (mx - lvl[ch]);
            float l_db = rata_lin_to_db(l + 1e-9f);
            if (l_db > m_in) m_in = l_db;
            float target = rata_comp_curve_gr(l_db, thr, ratio, knee, range);
            if (target < c->gr[ch]) {
                c->gr[ch] += ka * (target - c->gr[ch]);
                c->hold[ch] = hold_n;
            } else if (c->hold[ch] > 0u) {
                --c->hold[ch];
            } else {
                c->gr[ch] += kr * (target - c->gr[ch]);
            }
            if (c->gr[ch] < m_gr) m_gr = c->gr[ch];
        }
        for (int ch = 0; ch < 2; ++ch) {
            rata_dl_write(&c->la[ch], x[ch]);
            float xd = (la > 0u) ? rata_dl_read_int(&c->la[ch], la + 1u) : x[ch];
            float wet = xd * rata_db_to_lin(c->gr[ch]) * c->s_mk;
            lr[f * 2u + (uint32_t)ch] = xd + c->s_mix * (wet - xd);
        }
    }
    for (int ch = 0; ch < 2; ++ch) { c->ms[ch] = rata_flush(c->ms[ch]); c->gr[ch] = rata_flush(c->gr[ch]); }
    rata_bq_flush(&c->hpf);
    c->m_in = m_in;
    c->m_gr = m_gr;
}

void rata_comp_meters(const void* p, float* in_db, float* gr_db)
{
    const Cmp* c = (const Cmp*)p;
    if (in_db) *in_db = c ? c->m_in : -120.0f;
    if (gr_db) *gr_db = c ? c->m_gr : 0.0f;
}

/* ---- Limiter ------------------------------------------------------------------------------- */

typedef struct LimCh {
    float*   r;          /* required gain, ring (cap) */
    float*   m;          /* sliding minimum, ring (cap) */
    uint32_t* dq;        /* deque of sample indices into r, ring (cap) */
    uint32_t dq_h, dq_t; /* head (oldest), tail (one past newest) */
    double   sum;        /* sum of the last L values of m */
    float    g;          /* released gain */
} LimCh;

typedef struct Lim {
    float    sr;
    uint32_t cap, mask;
    RataDl   la[2];
    LimCh    ch[2];
    uint32_t idx;        /* samples seen since the pipeline was cleared */
    uint32_t la_n;       /* lookahead the pipeline is filled for */
    bool     primed;
    float    m_in, m_gr;
} Lim;

static void lim_clear(Lim* l)
{
    /* (process() sets the running sums for the current lookahead) */
    for (int c = 0; c < 2; ++c) {
        rata_dl_clear(&l->la[c]);
        for (uint32_t i = 0; i < l->cap; ++i) { l->ch[c].r[i] = 1.0f; l->ch[c].m[i] = 1.0f; }
        l->ch[c].dq_h = l->ch[c].dq_t = 0u;
        l->ch[c].sum = 0.0;
        l->ch[c].g = 1.0f;
    }
    l->idx = 0u;
    l->primed = false;
    l->m_in = -120.0f;
    l->m_gr = 0.0f;
}

void* rata_lim_create(uint32_t sr)
{
    Lim* l = (Lim*)calloc(1, sizeof(Lim));
    if (!l) return NULL;
    l->sr = (float)(sr ? sr : 48000u);
    uint32_t need = (uint32_t)(RATA_DYN_MAX_LOOKAHEAD_MS * 0.001f * l->sr) + 8u, cap = 64u;
    while (cap < need) cap <<= 1;
    l->cap = cap;
    l->mask = cap - 1u;
    bool ok = rata_dl_alloc(&l->la[0], cap) && rata_dl_alloc(&l->la[1], cap);
    for (int c = 0; c < 2 && ok; ++c) {
        l->ch[c].r  = (float*)malloc(cap * sizeof(float));
        l->ch[c].m  = (float*)malloc(cap * sizeof(float));
        l->ch[c].dq = (uint32_t*)malloc(cap * sizeof(uint32_t));
        ok = l->ch[c].r && l->ch[c].m && l->ch[c].dq;
    }
    if (!ok) { rata_lim_destroy(l); return NULL; }
    lim_clear(l);
    return l;
}

void rata_lim_destroy(void* p)
{
    Lim* l = (Lim*)p;
    if (!l) return;
    rata_dl_free(&l->la[0]);
    rata_dl_free(&l->la[1]);
    for (int c = 0; c < 2; ++c) { free(l->ch[c].r); free(l->ch[c].m); free(l->ch[c].dq); }
    free(l);
}

void rata_lim_reset(void* p)
{
    Lim* l = (Lim*)p;
    if (l) lim_clear(l);
}

void rata_lim_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    (void)p; (void)fx; (void)sr;   /* everything is read per block */
}

void rata_lim_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Lim* l = (Lim*)p;
    if (!l || !fx) return;
    const float* v = fx->val;
    float in_g  = rata_db_to_lin(rata_proc_clampf(v[RATA_LIM_INPUT], -24.0f, 48.0f));
    float ceil  = rata_proc_clampf(v[RATA_LIM_CEILING], -60.0f, 0.0f);
    float ceil_l = rata_db_to_lin(ceil);
    float knee  = rata_proc_clampf(v[RATA_LIM_KNEE], 0.0f, 24.0f);
    float kr    = rata_coef_ms(rata_proc_clampf(v[RATA_LIM_RELEASE], 0.5f, 5000.0f), l->sr);
    float link  = rata_proc_clampf(v[RATA_LIM_LINK] * 0.01f, 0.0f, 1.0f);
    uint32_t L  = (uint32_t)(rata_proc_clampf(v[RATA_LIM_LOOKAHEAD], 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS) * 0.001f * l->sr + 0.5f);
    if (L > l->cap - 4u) L = l->cap - 4u;
    if (!l->primed || L != l->la_n) {
        lim_clear(l);   /* m is all 1.0: the running sums start at L */
        l->la_n = L;
        l->primed = true;
        for (int c = 0; c < 2; ++c) l->ch[c].sum = (double)L;
    }
    const uint32_t M = l->mask;
    float m_in = -120.0f, m_gr = 0.0f;

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u] * in_g, lr[f * 2u + 1u] * in_g };
        float a[2] = { fabsf(x[0]), fabsf(x[1]) };
        float mx = fmaxf(a[0], a[1]);
        uint32_t i = l->idx;
        for (int c = 0; c < 2; ++c) {
            LimCh* q = &l->ch[c];
            float lv = a[c] + link * (mx - a[c]);
            float ldb = rata_lin_to_db(lv + 1e-12f);
            if (ldb > m_in) m_in = ldb;
            float r = 1.0f;
            if (ldb > ceil - 0.5f * knee - 0.001f) r = rata_db_to_lin(rata_lim_curve(ldb, ceil, knee) - ldb);
            if (r > 1.0f) r = 1.0f;
            q->r[i & M] = r;
            /* sliding minimum over r[i - L .. i] */
            while (q->dq_t != q->dq_h && q->r[q->dq[(q->dq_t - 1u) & M] & M] >= r) q->dq_t--;
            q->dq[q->dq_t & M] = i;
            q->dq_t++;
            while (i - q->dq[q->dq_h & M] > L) q->dq_h++;
            float mn = q->r[q->dq[q->dq_h & M] & M];
            /* mean of the last L minima (L = 0: the minimum itself) */
            float s;
            if (L > 0u) {
                q->sum += (double)mn - (double)q->m[(i - L) & M];
                q->m[i & M] = mn;
                s = (float)(q->sum / (double)L);
                if (s > 1.0f) s = 1.0f;
            } else {
                q->m[i & M] = mn;
                s = mn;
            }
            q->g = (s < q->g) ? s : q->g + kr * (s - q->g);
            float gdb = rata_lin_to_db(q->g);
            if (gdb < m_gr) m_gr = gdb;
            rata_dl_write(&l->la[c], x[c]);
            float xd = (L > 0u) ? rata_dl_read_int(&l->la[c], L + 1u) : x[c];
            lr[f * 2u + (uint32_t)c] = rata_proc_clampf(xd * q->g, -ceil_l, ceil_l);
        }
        l->idx = i + 1u;
        /* the running sums are rebuilt now and then so float error never builds up */
        if ((l->idx & 0xFFFFu) == 0u && L > 0u) {
            for (int c = 0; c < 2; ++c) {
                double t = 0.0;
                for (uint32_t k = 0; k < L; ++k) t += (double)l->ch[c].m[(l->idx - 1u - k) & M];
                l->ch[c].sum = t;
            }
        }
    }
    l->m_in = m_in;
    l->m_gr = m_gr;
}

void rata_lim_meters(const void* p, float* in_db, float* gr_db)
{
    const Lim* l = (const Lim*)p;
    if (in_db) *in_db = l ? l->m_in : -120.0f;
    if (gr_db) *gr_db = l ? l->m_gr : 0.0f;
}
