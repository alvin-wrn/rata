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
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

typedef struct Gte {
    float    sr;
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
}

void rata_gate_sidechain(void* p, const float* sc) { if (p) ((Gte*)p)->sc = sc; }

void rata_gate_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Gte* g = (Gte*)p;
    if (!g || !fx) return;
    const float* v = fx->val;
    const float sr = g->sr;
    float thr   = v[RATA_GTE_THRESH];
    float ratio = rata_proc_clampf(v[RATA_GTE_RATIO], 1.0f, 100.0f);
    float knee  = rata_proc_clampf(v[RATA_GTE_KNEE], 0.0f, 48.0f);
    float range = rata_proc_clampf(v[RATA_GTE_RANGE], 0.5f, 120.0f);
    float hyst  = rata_proc_clampf(v[RATA_GTE_HYST], 0.0f, 48.0f);
    float ka    = rata_coef_ms(rata_proc_clampf(v[RATA_GTE_ATTACK], 0.01f, 1000.0f), sr);
    float kr    = rata_coef_ms(rata_proc_clampf(v[RATA_GTE_RELEASE], 1.0f, 10000.0f), sr);
    uint32_t hold_n = (uint32_t)(rata_proc_clampf(v[RATA_GTE_HOLD], 0.0f, 5000.0f) * 0.001f * sr);
    float link  = rata_proc_clampf(v[RATA_GTE_LINK] * 0.01f, 0.0f, 1.0f);
    uint32_t la = (uint32_t)(rata_proc_clampf(v[RATA_GTE_LOOKAHEAD], 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS) * 0.001f * sr + 0.5f);
    float t_mix = rata_proc_clampf(v[RATA_GTE_MIX] * 0.01f, 0.0f, 1.0f);
    float t_lis = v[RATA_GTE_LISTEN] >= 0.5f ? 1.0f : 0.0f;
    const float* sc = g->sc;
    g->sc = NULL;
    const uint32_t pk_hold_n = (uint32_t)(0.015f * sr);
    const float k_pk = rata_coef_ms(10.0f, sr), ks = rata_coef_ms(20.0f, sr);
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

void rata_gate_meters(const void* p, float* in_db, float* gr_db)
{
    const Gte* g = (const Gte*)p;
    if (in_db) *in_db = g ? g->m_in : -120.0f;
    if (gr_db) *gr_db = g ? g->m_gr : 0.0f;
}
