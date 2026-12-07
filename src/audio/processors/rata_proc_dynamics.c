/* Compressor and Limiter (table-driven).

   Compressor, per channel:
     detector  : the signal itself or, when the Sidechain pin is wired, what arrives there;
                 low and high cut (2nd order), then a blend of peak and RMS (sine-calibrated,
                 so a sine reads the same level both ways) over the RMS window; Stereo Link
                 moves each channel's level toward the louder one
     curve     : rata_comp_curve_gr() (threshold, ratio, soft knee, range), shared with the
                 inspector's transfer graph
     upward    : rata_comp_curve_up() raises what is under a second threshold, up to its range
     timing    : gain smoothed in dB: attack toward less gain, then Hold, then release. Adaptive
                 Release makes it up to 5 times longer the longer the reduction has lasted, so a
                 peak recovers fast and sustained sound does not pump
     lookahead : the audio is delayed, the detector is not
     output    : makeup (or auto makeup), parallel mix against the delayed dry signal

   Limiter (brickwall with lookahead L samples):
     required gain r[n] = curve(level) / level (rata_lim_curve: input gain, ceiling, knee)
     m[n] = min(r[n - L .. n]); s[n] = mean(m[n - L + 1 .. n]); output x[n - L] * g[n]
     Every m in that mean is <= r[n - L], so s <= r[n - L]: no sample exceeds the ceiling, and the
     gain ramps down over the lookahead instead of jumping. Release only slows rises of s, so
     it keeps that bound. A final clamp to the ceiling covers rounding.
     True peak: the level of a sample is the highest of the 8x oversampled signal on both sides of
     it (24 taps per phase, twice what BS.1770 meters use), 12 samples more of delay. Changing the
     lookahead rebuilds the running minimum from the levels already heard and crossfades the two
     delays: no gap. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

/* ---- Compressor ---------------------------------------------------------------------------- */

typedef struct Cmp {
    float    sr;
    RataBq   hpf, lpf;
    bool     hpf_on, lpf_on;
    const float* sc;         /* external sidechain of this block, or NULL */
    RataDl   la[2];
    float    ms[2];          /* mean square */
    float    gr[2];          /* smoothed gain, dB */
    float    busy[2];        /* 0..1: how long the reduction has lasted */
    uint32_t hold[2];
    float    s_mk, s_mix, s_lis;   /* smoothed makeup (linear), mix and detector listening */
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
    rata_bq_identity(&c->lpf);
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
    rata_bq_clear(&c->lpf);
    memset(c->busy, 0, sizeof(c->busy));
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
    f = fx->val[RATA_CMP_SC_LPF];
    on = f < 19990.0 && f < fs * 0.45;
    if (on) {
        rata_bq_lp(&c->lpf, f, 0.7071, fs);
        if (!c->lpf_on) rata_bq_clear(&c->lpf);
    }
    c->lpf_on = on;
}

void rata_comp_sidechain(void* p, const float* sc) { if (p) ((Cmp*)p)->sc = sc; }

/* Release of this sample. busy fills over 300 ms while the gain is being held down and empties
   three times slower while it returns: a peak has no past and keeps the set release. */
static inline float adaptive_release(float kr, float amount, bool down, float* busy, float k_busy)
{
    if (down) *busy += k_busy * (1.0f - *busy);
    else      *busy -= k_busy * 0.33f * *busy;
    return kr / (1.0f + 4.0f * amount * *busy);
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
    float t_lis = v[RATA_CMP_LISTEN] >= 0.5f ? 1.0f : 0.0f;
    float adapt = rata_proc_clampf(v[RATA_CMP_ADAPT] * 0.01f, 0.0f, 1.0f), k_busy = rata_coef_ms(300.0f, sr);
    float up_rg = rata_proc_clampf(v[RATA_CMP_UP_RANGE], 0.0f, 48.0f), up_thr = v[RATA_CMP_UP_THRESH];
    float up_rt = rata_proc_clampf(v[RATA_CMP_UP_RATIO], 1.0f, 100.0f);
    const float* sc = c->sc;
    c->sc = NULL;
    if (!c->s_init) { c->s_mk = t_mk; c->s_mix = t_mix; c->s_lis = t_lis; c->s_init = true; }
    const float ks = rata_coef_ms(20.0f, sr);
    float m_in = -120.0f, m_gr = 0.0f;

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u], lr[f * 2u + 1u] };
        c->s_mk  += (t_mk - c->s_mk) * ks;
        c->s_mix += (t_mix - c->s_mix) * ks;
        c->s_lis += (t_lis - c->s_lis) * ks;

        float lvl[2], heard[2];
        for (int ch = 0; ch < 2; ++ch) {
            float s = sc ? sc[f * 2u + (uint32_t)ch] : x[ch];
            if (c->hpf_on) s = rata_bq_tick(&c->hpf, ch, s);
            if (c->lpf_on) s = rata_bq_tick(&c->lpf, ch, s);
            heard[ch] = s;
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
            if (up_rg > 0.0f) target += rata_comp_curve_up(l_db, up_thr, up_rt, knee, up_rg);
            float rel = adaptive_release(kr, adapt, target < -0.1f && target <= 0.5f * c->gr[ch], &c->busy[ch], k_busy);
            if (target < c->gr[ch]) {
                c->gr[ch] += ka * (target - c->gr[ch]);
                c->hold[ch] = hold_n;
            } else if (c->hold[ch] > 0u) {
                --c->hold[ch];
            } else {
                c->gr[ch] += rel * (target - c->gr[ch]);
            }
            if (c->gr[ch] < m_gr) m_gr = c->gr[ch];
        }
        for (int ch = 0; ch < 2; ++ch) {
            rata_dl_write(&c->la[ch], x[ch]);
            float xd = (la > 0u) ? rata_dl_read_int(&c->la[ch], la + 1u) : x[ch];
            float wet = xd * rata_db_to_lin(c->gr[ch]) * c->s_mk;
            float y   = xd + c->s_mix * (wet - xd);
            lr[f * 2u + (uint32_t)ch] = y + c->s_lis * (heard[ch] - y);
        }
    }
    for (int ch = 0; ch < 2; ++ch) { c->ms[ch] = rata_flush(c->ms[ch]); c->gr[ch] = rata_flush(c->gr[ch]); c->busy[ch] = rata_flush(c->busy[ch]); }
    c->s_lis = rata_flush(c->s_lis);
    rata_bq_flush(&c->hpf);
    rata_bq_flush(&c->lpf);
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

#define LIM_TP_TAPS  24
#define LIM_TP_PH    7
#define LIM_TP_DELAY 12u

typedef struct LimCh {
    float*   r;          /* required gain, ring (cap) */
    float*   m;          /* sliding minimum, ring (cap) */
    uint32_t* dq;        /* deque of sample indices into r, ring (cap) */
    uint32_t dq_h, dq_t; /* head (oldest), tail (one past newest) */
    double   sum;        /* sum of the last L values of m */
    float    g;          /* released gain */
    float    busy;       /* 0..1: how long the reduction has lasted */
    float    h[2 * LIM_TP_TAPS];   /* last samples, written twice (no wrap) */
    float    seg;        /* highest interpolated value between the last two samples seen */
} LimCh;

typedef struct Lim {
    float    sr;
    uint32_t cap, mask;
    RataDl   la[2];
    LimCh    ch[2];
    uint32_t idx;        /* samples seen since the pipeline was cleared */
    uint32_t la_n;       /* lookahead the pipeline is filled for */
    bool     primed;
    uint32_t d_cur;
    uint32_t d_old;      /* delay being left, and the crossfade to the current one (1 = done) */
    float    d_fade;
    float    tp[LIM_TP_PH][LIM_TP_TAPS];   /* interpolator at 1/8 .. 7/8 of the way between two samples */
    int      near_n;     /* samples left that are close enough to a loud one to need it */
    int      h_pos;
    float    m_in, m_gr;
} Lim;

static float lim_true_level(Lim* l, LimCh* q)
{
    const float* h = q->h + l->h_pos + 1;   /* oldest .. newest; the interpolated spots are between h[11] and h[12] */
    float seg = 0.0f;
    if (l->near_n > 0) {
        float y[LIM_TP_PH] = { 0.0f };
        for (int p = 0; p < LIM_TP_PH; ++p) {
            float s[4] = { 0.0f };
            for (int k = 0; k < LIM_TP_TAPS; k += 4) for (int j = 0; j < 4; ++j) s[j] += l->tp[p][k + j] * h[k + j];
            y[p] = fabsf(s[0] + s[1] + s[2] + s[3]);
        }
        for (int p = 0; p < LIM_TP_PH; ++p) if (y[p] > seg) seg = y[p];
    }
    float a = fabsf(h[LIM_TP_TAPS / 2 - 1]);   /* the sample the level is for: LIM_TP_DELAY ago */
    if (q->seg > a) a = q->seg;
    q->seg = seg;
    return a > seg ? a : seg;
}

/* Running minimum and its sum for lookahead L from the required gains already in the ring */
static void lim_rebuild(Lim* l, uint32_t L)
{
    const uint32_t M = l->mask, i0 = l->idx;   /* next index to be written */
    for (int c = 0; c < 2; ++c) {
        LimCh* q = &l->ch[c];
        q->dq_h = q->dq_t = 0u;
        q->sum = 0.0;
        for (uint32_t k = 2u * L; k >= 1u; --k) {
            uint32_t i = i0 - k;
            float r = q->r[i & M];
            while (q->dq_t != q->dq_h && q->r[q->dq[(q->dq_t - 1u) & M] & M] >= r) q->dq_t--;
            q->dq[q->dq_t & M] = i;
            q->dq_t++;
            while (i - q->dq[q->dq_h & M] > L) q->dq_h++;
            if (k <= L) { q->m[i & M] = q->r[q->dq[q->dq_h & M] & M]; q->sum += (double)q->m[i & M]; }
        }
    }
}

static void lim_clear(Lim* l)
{
    /* (process() sets the running sums for the current lookahead) */
    for (int c = 0; c < 2; ++c) {
        rata_dl_clear(&l->la[c]);
        for (uint32_t i = 0; i < l->cap; ++i) { l->ch[c].r[i] = 1.0f; l->ch[c].m[i] = 1.0f; }
        l->ch[c].dq_h = l->ch[c].dq_t = 0u;
        l->ch[c].sum = 0.0;
        l->ch[c].g = 1.0f;
        l->ch[c].busy = l->ch[c].seg = 0.0f;
        memset(l->ch[c].h, 0, sizeof(l->ch[c].h));
    }
    l->h_pos = 0;
    l->near_n = 0;
    l->d_fade = 1.0f;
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
    uint32_t need = (uint32_t)(RATA_DYN_MAX_LOOKAHEAD_MS * 0.001f * l->sr) * 2u + 32u, cap = 64u;   /* two lookaheads of history */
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
    for (int p = 0; p < LIM_TP_PH; ++p) {
        double sum = 0.0, h[LIM_TP_TAPS];
        for (int k = 0; k < LIM_TP_TAPS; ++k) {
            double x = (double)k - (LIM_TP_TAPS / 2 - 1) - (p + 1) / (LIM_TP_PH + 1.0), w = cos(M_PI * x / (LIM_TP_TAPS + 1.0));
            h[k] = sin(M_PI * x) / (M_PI * x) * w;
            sum += h[k];
        }
        for (int k = 0; k < LIM_TP_TAPS; ++k) l->tp[p][k] = (float)(h[k] / sum);
    }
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
    if (L > l->cap / 2u - 16u) L = l->cap / 2u - 16u;
    bool tp = v[RATA_LIM_TRUE_PEAK] >= 0.5f;
    uint32_t D = L + (tp ? LIM_TP_DELAY : 0u);   /* delay of the audio */
    float adapt = rata_proc_clampf(v[RATA_LIM_ADAPT] * 0.01f, 0.0f, 1.0f), k_busy = rata_coef_ms(300.0f, l->sr);
    const float fstep = 1.0f / (0.005f * l->sr);
    if (!l->primed) {
        lim_clear(l);   /* m is all 1.0: the running sums start at L */
        l->la_n = L;
        l->primed = true;
        l->d_cur = D;
        for (int c = 0; c < 2; ++c) l->ch[c].sum = (double)L;
    } else if (D != l->d_cur && l->d_fade >= 1.0f) {
        if (L != l->la_n) lim_rebuild(l, L);
        l->la_n = L;
        l->d_old = l->d_cur;
        l->d_cur = D;
        l->d_fade = 0.0f;
    }
    /* A change that arrives during a crossfade waits for it */
    L = l->la_n;
    D = l->d_cur;
    tp = D != L;
    const uint32_t M = l->mask;
    const float act = rata_db_to_lin(ceil - 0.5f * knee - 0.001f);   /* level where the curve starts */
    float in_pk = 0.0f, g_min = 1.0f;

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u] * in_g, lr[f * 2u + 1u] * in_g };
        float a[2] = { fabsf(x[0]), fabsf(x[1]) };
        if (tp) {
            /* What lies between samples cannot matter when all of them are far (8 dB) under the curve */
            if (fmaxf(a[0], a[1]) > 0.4f * act) l->near_n = LIM_TP_TAPS + 1;
            else if (l->near_n > 0)             --l->near_n;
            for (int c = 0; c < 2; ++c) {
                l->ch[c].h[l->h_pos] = l->ch[c].h[l->h_pos + LIM_TP_TAPS] = x[c];
                a[c] = lim_true_level(l, &l->ch[c]);
            }
            l->h_pos = (l->h_pos + 1) % LIM_TP_TAPS;
        }
        float mx = fmaxf(a[0], a[1]);
        uint32_t i = l->idx;
        for (int c = 0; c < 2; ++c) {
            LimCh* q = &l->ch[c];
            float lv = a[c] + link * (mx - a[c]);
            if (lv > in_pk) in_pk = lv;
            float r = 1.0f;
            if (lv > act) {
                if (knee <= 0.01f) r = ceil_l / lv;
                else { float ldb = rata_lin_to_db(lv); r = rata_db_to_lin(rata_lim_curve(ldb, ceil, knee) - ldb); }
            }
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
            float rel = adaptive_release(kr, adapt, s < 0.99f && 1.0f - s >= 0.5f * (1.0f - q->g), &q->busy, k_busy);
            q->g = (s < q->g) ? s : q->g + rel * (s - q->g);
            if (q->g < g_min) g_min = q->g;
            rata_dl_write(&l->la[c], x[c]);
            float xd = (D > 0u) ? rata_dl_read_int(&l->la[c], D + 1u) : x[c];
            if (l->d_fade < 1.0f) {
                float xo = (l->d_old > 0u) ? rata_dl_read_int(&l->la[c], l->d_old + 1u) : x[c];
                xd = xo + l->d_fade * (xd - xo);
            }
            lr[f * 2u + (uint32_t)c] = rata_proc_clampf(xd * q->g, -ceil_l, ceil_l);
        }
        if (l->d_fade < 1.0f) l->d_fade += fstep;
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
    for (int c = 0; c < 2; ++c) l->ch[c].busy = rata_flush(l->ch[c].busy);
    l->m_in = in_pk > 1e-6f ? rata_lin_to_db(in_pk) : -120.0f;
    l->m_gr = g_min < 1.0f ? rata_lin_to_db(g_min) : 0.0f;
}

uint32_t rata_lim_latency(const RataFxSettings* fx, uint32_t sr)
{
    float ms = rata_proc_clampf(fx->val[RATA_LIM_LOOKAHEAD], 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS);
    return (uint32_t)(ms * 0.001f * (float)sr + 0.5f) + (fx->val[RATA_LIM_TRUE_PEAK] >= 0.5f ? LIM_TP_DELAY : 0u);
}

void rata_lim_meters(const void* p, float* in_db, float* gr_db)
{
    const Lim* l = (const Lim*)p;
    if (in_db) *in_db = l ? l->m_in : -120.0f;
    if (gr_db) *gr_db = l ? l->m_gr : 0.0f;
}
