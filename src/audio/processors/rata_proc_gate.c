/* Gate: downward expander with hysteresis (table-driven).

   detector  : the signal itself or, when the Sidechain pin is wired, what arrives there; low / high cut on the detection signal only, then a peak follower (instant rise,
               held 15 ms so a low note never ripples, 10 ms fall); Stereo Link moves each
               channel's level toward the louder one
   state     : opens above the threshold, closes below threshold - hysteresis. Open, the gain is
               0 dB; closed, it follows rata_gate_curve_gr() (shared with the inspector's graph)
   timing    : the gain moves in dB: attack while opening, then Hold, then release
   lookahead : the audio is delayed, the detector is not, so the gate is open when the note
               arrives */

#include "rata_fx_family.h"
#include "rata_lanes.h"
#include "rata_proc.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Settings as process() uses them, worked out when they change */
typedef struct GteSet {
    float    thr, ratio, knee, range, hyst, ka, kr, link, t_mix, t_lis, k_pk, ks;
    uint32_t hold_n, la, pk_hold_n;
} GteSet;

typedef struct Gte {
    float    sr;
    GteSet   k;
    RataBq   lc, hc;
    bool     lc_on, hc_on;
    const float* sc;         /* external sidechain of this block, or NULL */
    RataDl   la[2];
    float    pk[2];
    uint32_t pk_hold[2];
    bool     open[2];
    float    gr[2];          /* smoothed gain, dB (<= 0) */
    uint32_t hold[2];
    float    s_mix, s_lis;
    bool     s_init;
    float    m_in, m_gr;     /* meters of the last block: loudest detector level, least reduction */
} Gte;

void* rata_gate_create(uint32_t sr)
{
    Gte* g = (Gte*)calloc(1, sizeof(Gte));
    if (!g) return NULL;
    g->sr = (float)(sr ? sr : 48000u);
    uint32_t n = (uint32_t)(RATA_DYN_MAX_LOOKAHEAD_MS * 0.001f * g->sr) + 8u;
    if (!rata_dl_alloc(&g->la[0], n) || !rata_dl_alloc(&g->la[1], n)) { rata_gate_destroy(g); return NULL; }
    rata_bq_identity(&g->lc);
    rata_bq_identity(&g->hc);
    g->m_in = -120.0f;
    return g;
}

void rata_gate_destroy(void* p)
{
    Gte* g = (Gte*)p;
    if (!g) return;
    rata_dl_free(&g->la[0]);
    rata_dl_free(&g->la[1]);
    free(g);
}

void rata_gate_reset(void* p)
{
    Gte* g = (Gte*)p;
    if (!g) return;
    rata_dl_clear(&g->la[0]);
    rata_dl_clear(&g->la[1]);
    rata_bq_clear(&g->lc);
    rata_bq_clear(&g->hc);
    memset(g->pk, 0, sizeof(g->pk));
    memset(g->pk_hold, 0, sizeof(g->pk_hold));
    memset(g->open, 0, sizeof(g->open));
    memset(g->gr, 0, sizeof(g->gr));
    memset(g->hold, 0, sizeof(g->hold));
    g->s_init = false;
    g->m_in = -120.0f;
    g->m_gr = 0.0f;
}

void rata_gate_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Gte* g = (Gte*)p;
    if (!g || !fx) return;
    double fs = (double)sr, nyq = fs * 0.45;
    double lo = fx->val[RATA_GTE_DET_LOWCUT], hi = fx->val[RATA_GTE_DET_HICUT];
    bool lc = lo > 10.5 && lo < nyq, hc = hi < 19990.0 && hi < nyq;
    if (lc) { rata_bq_hp(&g->lc, lo, 0.7071, fs); if (!g->lc_on) rata_bq_clear(&g->lc); }
    if (hc) { rata_bq_lp(&g->hc, hi, 0.7071, fs); if (!g->hc_on) rata_bq_clear(&g->hc); }
    g->lc_on = lc;
    g->hc_on = hc;

    const float* v = fx->val;
    const float  s = g->sr;
    GteSet* k = &g->k;
    k->thr       = v[RATA_GTE_THRESH];
    k->ratio     = rata_proc_clampf(v[RATA_GTE_RATIO], 1.0f, 100.0f);
    k->knee      = rata_proc_clampf(v[RATA_GTE_KNEE], 0.0f, 48.0f);
    k->range     = rata_proc_clampf(v[RATA_GTE_RANGE], 0.5f, 120.0f);
    k->hyst      = rata_proc_clampf(v[RATA_GTE_HYST], 0.0f, 48.0f);
    k->ka        = rata_coef_ms(rata_proc_clampf(v[RATA_GTE_ATTACK], 0.01f, 1000.0f), s);
    k->kr        = rata_coef_ms(rata_proc_clampf(v[RATA_GTE_RELEASE], 1.0f, 10000.0f), s);
    k->hold_n    = (uint32_t)(rata_proc_clampf(v[RATA_GTE_HOLD], 0.0f, 5000.0f) * 0.001f * s);
    k->link      = rata_proc_clampf(v[RATA_GTE_LINK] * 0.01f, 0.0f, 1.0f);
    k->la        = (uint32_t)(rata_proc_clampf(v[RATA_GTE_LOOKAHEAD], 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS) * 0.001f * s + 0.5f);
    k->t_mix     = rata_proc_clampf(v[RATA_GTE_MIX] * 0.01f, 0.0f, 1.0f);
    k->t_lis     = v[RATA_GTE_LISTEN] >= 0.5f ? 1.0f : 0.0f;
    k->pk_hold_n = (uint32_t)(0.015f * s);
    k->k_pk      = rata_coef_ms(10.0f, s);
    k->ks        = rata_coef_ms(20.0f, s);
}

void rata_gate_sidechain(void* p, const float* sc) { if (p) ((Gte*)p)->sc = sc; }

void rata_gate_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Gte* g = (Gte*)p;
    if (!g || !fx) return;
    const GteSet* k = &g->k;
    const float thr = k->thr, ratio = k->ratio, knee = k->knee, range = k->range, hyst = k->hyst, ka = k->ka, kr = k->kr, link = k->link;
    const float t_mix = k->t_mix, t_lis = k->t_lis, k_pk = k->k_pk, ks = k->ks;
    const uint32_t hold_n = k->hold_n, la = k->la, pk_hold_n = k->pk_hold_n;
    const float* sc = g->sc;
    g->sc = NULL;
    if (!g->s_init) {
        g->s_mix = t_mix;
        g->s_lis = t_lis;
        g->gr[0] = g->gr[1] = rata_gate_curve_gr(-120.0f, thr, ratio, knee, range);   /* starts closed */
        g->s_init = true;
    }
    float m_in = -120.0f, m_gr = -240.0f;

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u], lr[f * 2u + 1u] };
        float heard[2];
        g->s_mix += (t_mix - g->s_mix) * ks;
        g->s_lis += (t_lis - g->s_lis) * ks;
        for (int c = 0; c < 2; ++c) {
            float s = sc ? sc[f * 2u + (uint32_t)c] : x[c];
            if (g->lc_on) s = rata_bq_tick(&g->lc, c, s);
            if (g->hc_on) s = rata_bq_tick(&g->hc, c, s);
            heard[c] = s;
            s = fabsf(s);
            if (s >= g->pk[c])          { g->pk[c] = s; g->pk_hold[c] = pk_hold_n; }
            else if (g->pk_hold[c] > 0u) --g->pk_hold[c];
            else                        g->pk[c] += k_pk * (s - g->pk[c]);
        }
        float mx = fmaxf(g->pk[0], g->pk[1]);
        for (int c = 0; c < 2; ++c) {
            float l_db = rata_lin_to_db(g->pk[c] + link * (mx - g->pk[c]) + 1e-9f);
            if (l_db > m_in) m_in = l_db;
            if (l_db > thr)              g->open[c] = true;
            else if (l_db < thr - hyst)  g->open[c] = false;
            float target = g->open[c] ? 0.0f : rata_gate_curve_gr(l_db, thr, ratio, knee, range);
            if (target >= g->gr[c]) {
                g->gr[c] += ka * (target - g->gr[c]);
                g->hold[c] = hold_n;
            } else if (g->hold[c] > 0u) {
                --g->hold[c];
            } else {
                g->gr[c] += kr * (target - g->gr[c]);
            }
            if (g->gr[c] > m_gr) m_gr = g->gr[c];
            rata_dl_write(&g->la[c], x[c]);
            float xd = (la > 0u) ? rata_dl_read_int(&g->la[c], la + 1u) : x[c];
            float wet = xd * rata_db_to_lin(g->gr[c]);
            float y = xd + g->s_mix * (wet - xd);
            lr[f * 2u + (uint32_t)c] = y + g->s_lis * (heard[c] - y);
        }
    }
    for (int c = 0; c < 2; ++c) { g->pk[c] = rata_flush(g->pk[c]); g->gr[c] = rata_flush(g->gr[c]); }
    rata_bq_flush(&g->lc);
    rata_bq_flush(&g->hc);
    g->m_in = m_in;
    g->m_gr = m_gr;
}

/* ---- several at once ---- */

typedef struct GteL {
    RataLane  thr, close, r1, knee, range, ka, kr, link, t_mix, t_lis, ks, k_pk;
    RataLaneI hold_n, pk_hold_n;
    RataLane  pk[2], gr[2], s_mix, s_lis, m_in, m_gr;
    RataLaneI pk_hold[2], hold[2], open[2];
    RataBqL   f[2];
    RataLane  x[LB][2], h[LB][2], d[LB][2];
} GteL;

RATA_LANES_BODY gate_lanes_body(GteL* restrict q, uint32_t n, bool f0, bool f1)
{
    for (uint32_t f = 0; f < n; ++f) {
        RataLane mx;
        for (int c = 0; c < 2; ++c) {
            if (f0) rata_lanes_bq(&q->f[0], c, q->h[f][c]);
            if (f1) rata_lanes_bq(&q->f[1], c, q->h[f][c]);
        }
        EACH q->s_mix[l] += (q->t_mix[l] - q->s_mix[l]) * q->ks[l];
        EACH q->s_lis[l] += (q->t_lis[l] - q->s_lis[l]) * q->ks[l];
        for (int c = 0; c < 2; ++c) EACH {
            float   s = fabsf(q->h[f][c][l]), pk = q->pk[c][l], fall = pk + q->k_pk[l] * (s - pk);
            int32_t h = q->pk_hold[c][l];
            int     up = s >= pk;
            fall = h > 0 ? pk : fall;
            h    = h > 0 ? h - 1 : h;
            q->pk[c][l]      = up ? s : fall;
            q->pk_hold[c][l] = up ? q->pk_hold_n[l] : h;
        }
        EACH mx[l] = q->pk[0][l] > q->pk[1][l] ? q->pk[0][l] : q->pk[1][l];
        for (int c = 0; c < 2; ++c) {
            RataLane lv, db, tg, g;
            EACH lv[l] = q->pk[c][l] + q->link[l] * (mx[l] - q->pk[c][l]) + 1e-9f;
            rata_lanes_to_db(db, lv);
            EACH q->m_in[l] = db[l] > q->m_in[l] ? db[l] : q->m_in[l];
            EACH {
                int32_t o = q->open[c][l];
                o = db[l] < q->close[l] ? 0 : o;
                q->open[c][l] = db[l] > q->thr[l] ? 1 : o;
            }
            EACH {                                              /* rata_gate_curve_gr */
                float d = q->thr[l] - db[l], e = d + 0.5f * q->knee[l];
                float gk = -q->r1[l] * e * e / (2.0f * q->knee[l]), gl = -q->r1[l] * d;
                gl = d <= 0.0f ? 0.0f : gl;
                gl = (q->knee[l] > 0.01f ? 1 : 0) & (2.0f * fabsf(d) <= q->knee[l] ? 1 : 0) ? gk : gl;
                gl = gl < -q->range[l] ? -q->range[l] : gl;
                tg[l] = q->open[c][l] ? 0.0f : gl;
            }
            EACH {
                float   gr = q->gr[c][l], up = gr + q->ka[l] * (tg[l] - gr), dn = gr + q->kr[l] * (tg[l] - gr);
                int32_t h = q->hold[c][l];
                int     rise = tg[l] >= gr;
                dn = h > 0 ? gr : dn;
                h  = h > 0 ? h - 1 : h;
                q->gr[c][l]   = rise ? up : dn;
                q->hold[c][l] = rise ? q->hold_n[l] : h;
            }
            EACH q->m_gr[l] = q->gr[c][l] > q->m_gr[l] ? q->gr[c][l] : q->m_gr[l];
            rata_lanes_to_lin(g, q->gr[c]);
            EACH {
                float xd = q->d[f][c][l], y = xd + q->s_mix[l] * (xd * g[l] - xd);
                q->x[f][c][l] = y + q->s_lis[l] * (q->h[f][c][l] - y);
            }
        }
    }
}
RATA_LANES_MAKE(gate_lanes, (GteL* restrict q, uint32_t n, bool f0, bool f1), (q, n, f0, f1))

/* What rata_gate_process does with each of them; sidechains are set as for it */
void rata_gate_many(void* const* p, float* const* lr, int count, uint32_t n)
{
    GteL q;
    const float* sc[LW];
    uint32_t la[LW];
    bool f0 = false, f1 = false;
    memset(&q, 0, offsetof(GteL, x));
    EACH {
        Gte* g = (Gte*)p[l < count ? l : 0];                    /* empty lanes do the work of the first again */
        const GteSet* k = &g->k;
        q.thr[l] = k->thr; q.close[l] = k->thr - k->hyst; q.r1[l] = k->ratio - 1.0f; q.knee[l] = k->knee; q.range[l] = k->range;
        q.ka[l] = k->ka; q.kr[l] = k->kr; q.hold_n[l] = (int32_t)k->hold_n; q.link[l] = k->link; la[l] = k->la;
        q.t_mix[l] = k->t_mix; q.t_lis[l] = k->t_lis; q.pk_hold_n[l] = (int32_t)k->pk_hold_n; q.k_pk[l] = k->k_pk; q.ks[l] = k->ks;
        if (!g->s_init) {
            g->s_mix = q.t_mix[l];
            g->s_lis = q.t_lis[l];
            g->gr[0] = g->gr[1] = rata_gate_curve_gr(-120.0f, k->thr, k->ratio, k->knee, k->range);
            g->s_init = true;
        }
        q.s_mix[l] = g->s_mix; q.s_lis[l] = g->s_lis;
        for (int k = 0; k < 2; ++k) {
            q.pk[k][l] = g->pk[k]; q.gr[k][l] = g->gr[k];
            q.pk_hold[k][l] = (int32_t)g->pk_hold[k]; q.hold[k][l] = (int32_t)g->hold[k]; q.open[k][l] = g->open[k] ? 1 : 0;
        }
        q.m_in[l] = -120.0f;
        q.m_gr[l] = -240.0f;
        sc[l] = g->sc;
        rata_lanes_bq_load(&q.f[0], l, &g->lc, g->lc_on);
        rata_lanes_bq_load(&q.f[1], l, &g->hc, g->hc_on);
        f0 = f0 || g->lc_on;
        f1 = f1 || g->hc_on;
    }
    for (int l = 0; l < count; ++l) ((Gte*)p[l])->sc = NULL;
    for (uint32_t at = 0; at < n; at += LB) {
        const uint32_t m = n - at < LB ? n - at : LB;
        for (int l = 0; l < count; ++l) {
            Gte* g = (Gte*)p[l];
            const float *x = lr[l] + 2u * at, *s = sc[l] ? sc[l] + 2u * at : x;
            for (uint32_t f = 0; f < m; ++f) { q.h[f][0][l] = s[f * 2u]; q.h[f][1][l] = s[f * 2u + 1u]; }
            for (int k = 0; k < 2; ++k) {
                rata_dl_block(&g->la[k], x, (uint32_t)k, la[l], &q.d[0][k][l], 2u * LW, m);
            }
        }
        for (int l = count; l < LW; ++l) for (uint32_t f = 0; f < m; ++f) for (int k = 0; k < 2; ++k) { q.h[f][k][l] = q.h[f][k][0]; q.d[f][k][l] = q.d[f][k][0]; }
        gate_lanes(&q, m, f0, f1);
        for (int l = 0; l < count; ++l) for (uint32_t f = 0; f < m; ++f) { lr[l][2u * (at + f)] = q.x[f][0][l]; lr[l][2u * (at + f) + 1u] = q.x[f][1][l]; }
    }
    for (int l = 0; l < count; ++l) {
        Gte* g = (Gte*)p[l];
        for (int k = 0; k < 2; ++k) {
            g->pk[k] = rata_flush(q.pk[k][l]); g->gr[k] = rata_flush(q.gr[k][l]);
            g->pk_hold[k] = (uint32_t)q.pk_hold[k][l]; g->hold[k] = (uint32_t)q.hold[k][l]; g->open[k] = q.open[k][l] != 0;
        }
        g->s_mix = q.s_mix[l]; g->s_lis = q.s_lis[l];
        rata_lanes_bq_store(&q.f[0], l, &g->lc, g->lc_on);
        rata_lanes_bq_store(&q.f[1], l, &g->hc, g->hc_on);
        g->m_in = q.m_in[l];
        g->m_gr = q.m_gr[l];
    }
}

void rata_gate_meters(const void* p, float* in_db, float* gr_db)
{
    const Gte* g = (const Gte*)p;
    if (in_db) *in_db = g ? g->m_in : -120.0f;
    if (gr_db) *gr_db = g ? g->m_gr : 0.0f;
}
