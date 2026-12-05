/* Transient Shaper: level-independent attack / sustain control.

   Detection (optionally band-limited, stereo-linked or per channel):
     peak    : instant attack, held 25 ms (a full cycle at 40 Hz, so no ripple on steady
               bass), then a 20 ms release
     attack  = 20 log10(peak / slow), slow follows the peak with Attack Length rise, instant fall
     sustain = 20 log10(tail / peak), tail follows the peak with instant rise, Sustain Length fall
   Both are exactly 0 dB on steady signals, so the result does not depend on the input level; they are
   scaled by Sensitivity and turned into one gain curve (smoothed, so low frequencies are not
   modulated into distortion). The audio can be delayed by a lookahead so the gain is already
   up when the attack arrives.
   The gain acts on the band between Band Low and Band High: lows and highs are split off with
   Linkwitz-Riley filters and the band is the exact remainder, so at 0 dB the output equals the
   input. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define TRS_MAX_LA_MS 20.0f

typedef struct Trs {
    float   sr;
    RataBq  det_lc, det_hc, lo[2], hi[2];
    bool    det_lc_on, det_hc_on, lo_on, hi_on;
    RataDl  la[2];
    float   pk[2], es[2], eh[2];
    uint32_t hold[2];
    float   g_db[2];
    float   s_out, s_mix;
    bool    s_init;
} Trs;

void* rata_transient_create(uint32_t sr)
{
    Trs* t = (Trs*)calloc(1, sizeof(Trs));
    if (!t) return NULL;
    t->sr = (float)(sr ? sr : 48000u);
    bool ok = true;
    for (int c = 0; c < 2; ++c) ok = ok && rata_dl_alloc(&t->la[c], (uint32_t)(TRS_MAX_LA_MS * 0.001f * t->sr) + 8u);
    if (!ok) { rata_transient_destroy(t); return NULL; }
    rata_bq_identity(&t->det_lc);
    rata_bq_identity(&t->det_hc);
    for (int i = 0; i < 2; ++i) { rata_bq_identity(&t->lo[i]); rata_bq_identity(&t->hi[i]); }
    return t;
}

void rata_transient_destroy(void* p)
{
    Trs* t = (Trs*)p;
    if (!t) return;
    for (int c = 0; c < 2; ++c) rata_dl_free(&t->la[c]);
    free(t);
}

void rata_transient_reset(void* p)
{
    Trs* t = (Trs*)p;
    if (!t) return;
    for (int c = 0; c < 2; ++c) rata_dl_clear(&t->la[c]);
    rata_bq_clear(&t->det_lc);
    rata_bq_clear(&t->det_hc);
    for (int i = 0; i < 2; ++i) { rata_bq_clear(&t->lo[i]); rata_bq_clear(&t->hi[i]); }
    memset(t->pk, 0, sizeof(t->pk));
    memset(t->es, 0, sizeof(t->es));
    memset(t->eh, 0, sizeof(t->eh));
    memset(t->hold, 0, sizeof(t->hold));
    memset(t->g_db, 0, sizeof(t->g_db));
    t->s_init = false;
}

void rata_transient_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Trs* t = (Trs*)p;
    if (!t || !fx) return;
    const float* v = fx->val;
    double fs = (double)sr, nyq = fs * 0.45;
    double dl = v[RATA_TRS_DET_LOWCUT], dh = v[RATA_TRS_DET_HICUT];
    double bl = v[RATA_TRS_BAND_LOW],   bh = v[RATA_TRS_BAND_HIGH];
    t->det_lc_on = dl > 10.5 && dl < nyq;
    t->det_hc_on = dh < 19990.0 && dh < nyq;
    if (t->det_lc_on) rata_bq_hp(&t->det_lc, dl, 0.7071, fs);
    if (t->det_hc_on) rata_bq_lp(&t->det_hc, dh, 0.7071, fs);
    bool lo_on = bl > 10.5 && bl < nyq;
    bool hi_on = bh < 19990.0 && bh < nyq;
    if (lo_on) {
        for (int i = 0; i < 2; ++i) rata_bq_lp(&t->lo[i], bl, 0.7071, fs);
        if (!t->lo_on) for (int i = 0; i < 2; ++i) rata_bq_clear(&t->lo[i]);
    }
    if (hi_on) {
        for (int i = 0; i < 2; ++i) rata_bq_hp(&t->hi[i], bh, 0.7071, fs);
        if (!t->hi_on) for (int i = 0; i < 2; ++i) rata_bq_clear(&t->hi[i]);
    }
    t->lo_on = lo_on;
    t->hi_on = hi_on;
}

void rata_transient_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Trs* t = (Trs*)p;
    if (!t || !fx) return;
    const float* v = fx->val;
    const float sr = t->sr;

    float att_g  = v[RATA_TRS_ATTACK];
    float sus_g  = v[RATA_TRS_SUSTAIN];
    float sens   = 1.0f / rata_proc_clampf(v[RATA_TRS_SENS], 0.5f, 96.0f);
    float alen   = rata_proc_clampf(v[RATA_TRS_ATTACK_TIME], 0.05f, 1000.0f);
    float slen   = rata_proc_clampf(v[RATA_TRS_SUSTAIN_TIME], 1.0f, 20000.0f);
    uint32_t hold_n = (uint32_t)(0.025f * sr);
    float k_pr   = rata_coef_ms(20.0f, sr);
    float k_sa   = rata_coef_ms(alen, sr);
    float k_hr   = rata_coef_ms(slen, sr);
    float k_g    = rata_coef_ms(rata_proc_clampf(v[RATA_TRS_SMOOTH], 0.01f, 200.0f), sr);
    float la     = rata_proc_clampf(v[RATA_TRS_LOOKAHEAD], 0.0f, TRS_MAX_LA_MS) * 0.001f * sr;
    uint32_t lai = (uint32_t)(la + 0.5f);
    bool  link   = v[RATA_TRS_LINK] >= 0.5f;
    bool  clip   = v[RATA_TRS_CLIP] >= 0.5f;
    float t_out  = rata_db_to_lin(v[RATA_TRS_OUTPUT]);
    float t_mix  = rata_proc_clampf(v[RATA_TRS_MIX] * 0.01f, 0.0f, 1.0f);
    const float floor_ = 1e-6f;
    if (!t->s_init) { t->s_out = t_out; t->s_mix = t_mix; t->s_init = true; }
    const float ks = rata_coef_ms(20.0f, sr);

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u], lr[f * 2u + 1u] };
        t->s_out += (t_out - t->s_out) * ks;
        t->s_mix += (t_mix - t->s_mix) * ks;

        /* Detection */
        float d[2];
        for (int c = 0; c < 2; ++c) {
            float s = x[c];
            if (t->det_lc_on) s = rata_bq_tick(&t->det_lc, c, s);
            if (t->det_hc_on) s = rata_bq_tick(&t->det_hc, c, s);
            d[c] = fabsf(s);
        }
        if (link) d[0] = d[1] = fmaxf(d[0], d[1]);
        int nd = link ? 1 : 2;
        for (int c = 0; c < nd; ++c) {
            if (d[c] >= t->pk[c]) { t->pk[c] = d[c]; t->hold[c] = hold_n; }
            else if (t->hold[c] > 0u) --t->hold[c];
            else t->pk[c] += k_pr * (d[c] - t->pk[c]);
            float pk = t->pk[c];
            t->es[c] = (pk < t->es[c]) ? pk : t->es[c] + k_sa * (pk - t->es[c]);
            t->eh[c] = (pk > t->eh[c]) ? pk : t->eh[c] + k_hr * (pk - t->eh[c]);
            float att = rata_lin_to_db((pk + floor_) / (t->es[c] + floor_));
            float sus = rata_lin_to_db((t->eh[c] + floor_) / (pk + floor_));
            float a = rata_proc_clampf(att * sens, 0.0f, 1.0f);
            float s = rata_proc_clampf(sus * sens, 0.0f, 1.0f);
            float gt = att_g * a + sus_g * s;
            t->g_db[c] += (gt - t->g_db[c]) * k_g;
        }
        if (link) t->g_db[1] = t->g_db[0];

        /* Lookahead and band gain */
        for (int c = 0; c < 2; ++c) {
            rata_dl_write(&t->la[c], x[c]);
            float xd = (lai > 0u) ? rata_dl_read_int(&t->la[c], lai + 1u) : x[c];
            float lo = 0.0f, hi = 0.0f;
            if (t->lo_on) lo = rata_bq_tick(&t->lo[1], c, rata_bq_tick(&t->lo[0], c, xd));
            if (t->hi_on) hi = rata_bq_tick(&t->hi[1], c, rata_bq_tick(&t->hi[0], c, xd));
            float band = xd - lo - hi;
            float g = rata_db_to_lin(t->g_db[c]);
            float y = lo + hi + g * band;
            if (clip) {
                float a = rata_proc_clampf(y, -1.5f, 1.5f);
                y = a - (4.0f / 27.0f) * a * a * a;   /* smooth, reaches 1.0 at 1.5 */
            }
            y *= t->s_out;
            lr[f * 2u + (uint32_t)c] = xd + t->s_mix * (y - xd);
        }
    }
    for (int c = 0; c < 2; ++c) {
        t->pk[c] = rata_flush(t->pk[c]); t->es[c] = rata_flush(t->es[c]);
        t->eh[c] = rata_flush(t->eh[c]);
        t->g_db[c] = rata_flush(t->g_db[c]);
    }
    rata_bq_flush(&t->det_lc);
    rata_bq_flush(&t->det_hc);
    for (int i = 0; i < 2; ++i) { rata_bq_flush(&t->lo[i]); rata_bq_flush(&t->hi[i]); }
}
