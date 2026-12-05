/* Reverb: one 16-line feedback delay network driven by physical / structural controls instead
   of fixed algorithms. Small rooms, chambers, halls, plates, springs or impossible spaces come
   from configuration:

     pre-delay (ms or tempo) -> input dispersion (chirp allpass chain, blended)
       -> input diffusion (4 allpasses per channel, length scaled)
       -> early reflections (12 taps per side, scaled by room size and Early Size, decorrelated
          by Early Spread; they also feed the tank)
       -> FDN: 16 lines log-spaced around size / c with Line Spread as max/min ratio, fractional
          reads that glide when the size moves, quadrature-LFO modulation, an allpass per line
          for Density, an in-loop dispersion section, per-line decay with monotone bass and
          treble shelves (stable for any setting), fast Hadamard mixing
       -> early + late levels -> low cut / high cut -> Wet EQ -> width -> ducking -> output -> mix.

   Freeze sets every loop gain to 1, removes the losses and mutes the input. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define RV_N          16
#define RV_MAX_LINE_S 1.0f
#define RV_MAX_AP_S   0.12f
#define RV_MAX_PRE_MS 2000.0f
#define RV_MAX_ER_S   1.0f
#define RV_N_DIFF     4
#define RV_N_ER       12
#define RV_N_DISP_IN  12
#define RV_N_DISP_LP  3
#define RV_N_LFO      8

static const float kDiffMs[2][RV_N_DIFF] = { { 4.77f, 3.59f, 12.73f, 9.31f }, { 4.93f, 3.37f, 13.11f, 8.87f } };
/* Early reflection times at an 18 m room (ms) and gains */
static const float kErMs[RV_N_ER] = { 3.1f, 5.3f, 7.9f, 11.2f, 14.7f, 18.1f, 22.9f, 27.3f, 31.9f, 37.6f, 43.1f, 49.7f };
static const float kErG[RV_N_ER]  = { 0.84f, -0.71f, 0.66f, -0.58f, 0.52f, 0.47f, -0.41f, 0.37f, -0.33f, 0.29f, -0.26f, 0.22f };
/* Irregularity applied on top of the log spacing (keeps the modes from lining up) */
static const float kJit[RV_N] = { 1.000f, 1.031f, 0.987f, 1.017f, 0.993f, 1.023f, 0.979f, 1.011f,
                                  1.004f, 0.983f, 1.027f, 0.991f, 1.013f, 0.977f, 1.021f, 0.997f };
static const float kSgnL[RV_N] = { 1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, 1, -1, -1, 1, -1 };
static const float kSgnR[RV_N] = { 1, 1, -1, 1, 1, -1, -1, 1, -1, 1, 1, -1, -1, 1, -1, -1 };

typedef struct Reverb {
    float    sr;
    RataDl   pre[2], er[2], line[RV_N], ap[RV_N], diff[2][RV_N_DIFF];

    /* Targets from update() */
    float    len_tgt[RV_N];          /* samples */
    uint32_t ap_len[RV_N];
    float    gM[RV_N], kLo[RV_N], kHi[RV_N], cLo, cHi;
    uint32_t diff_len[2][RV_N_DIFF];
    float    er_t[2][RV_N_ER];
    float    disp_a;
    RataBq   lc, hc;
    bool     lc_on, hc_on;
    RataEqBiquad wet_eq[RATA_EQ_BANDS];
    bool     wet_on;

    /* State */
    float    len_cur[RV_N];
    bool     len_init;
    float    lp_lo[RV_N], lp_hi[RV_N];
    float    dsp_in_x[2][RV_N_DISP_IN], dsp_in_y[2][RV_N_DISP_IN];
    float    dsp_lp_x[RV_N][RV_N_DISP_LP], dsp_lp_y[RV_N][RV_N_DISP_LP];
    float    lfo_c[RV_N_LFO], lfo_s[RV_N_LFO];
    float    pre_cur;
    float    duck_env;
    float    s_er, s_late, s_out, s_mix, s_width, s_in;
    bool     s_init;
} Reverb;

static uint32_t ms_to_len(float ms, float sr) { return (uint32_t)(ms * 0.001f * sr); }

void* rata_reverb_create(uint32_t sr)
{
    Reverb* r = (Reverb*)calloc(1, sizeof(Reverb));
    if (!r) return NULL;
    r->sr = (float)(sr ? sr : 48000u);
    float fs = r->sr;
    bool ok = true;
    for (int c = 0; c < 2; ++c) {
        ok = ok && rata_dl_alloc(&r->pre[c], ms_to_len(RV_MAX_PRE_MS, fs) + 8u);
        ok = ok && rata_dl_alloc(&r->er[c], (uint32_t)(RV_MAX_ER_S * fs) + 8u);
        for (int a = 0; a < RV_N_DIFF; ++a) ok = ok && rata_dl_alloc(&r->diff[c][a], ms_to_len(kDiffMs[c][a] * 6.0f, fs) + 4u);
    }
    for (int i = 0; i < RV_N; ++i) {
        ok = ok && rata_dl_alloc(&r->line[i], (uint32_t)(RV_MAX_LINE_S * fs) + 64u);
        ok = ok && rata_dl_alloc(&r->ap[i], (uint32_t)(RV_MAX_AP_S * fs) + 4u);
    }
    if (!ok) { rata_reverb_destroy(r); return NULL; }
    rata_bq_identity(&r->lc);
    rata_bq_identity(&r->hc);
    for (int k = 0; k < RV_N_LFO; ++k) {
        double ph = 2.0 * M_PI * (double)k / (double)RV_N_LFO;
        r->lfo_c[k] = (float)cos(ph);
        r->lfo_s[k] = (float)sin(ph);
    }
    return r;
}

void rata_reverb_destroy(void* p)
{
    Reverb* r = (Reverb*)p;
    if (!r) return;
    for (int c = 0; c < 2; ++c) {
        rata_dl_free(&r->pre[c]);
        rata_dl_free(&r->er[c]);
        for (int a = 0; a < RV_N_DIFF; ++a) rata_dl_free(&r->diff[c][a]);
    }
    for (int i = 0; i < RV_N; ++i) { rata_dl_free(&r->line[i]); rata_dl_free(&r->ap[i]); }
    free(r);
}

void rata_reverb_reset(void* p)
{
    Reverb* r = (Reverb*)p;
    if (!r) return;
    for (int c = 0; c < 2; ++c) {
        rata_dl_clear(&r->pre[c]);
        rata_dl_clear(&r->er[c]);
        for (int a = 0; a < RV_N_DIFF; ++a) rata_dl_clear(&r->diff[c][a]);
    }
    for (int i = 0; i < RV_N; ++i) { rata_dl_clear(&r->line[i]); rata_dl_clear(&r->ap[i]); }
    memset(r->lp_lo, 0, sizeof(r->lp_lo));
    memset(r->lp_hi, 0, sizeof(r->lp_hi));
    memset(r->dsp_in_x, 0, sizeof(r->dsp_in_x));
    memset(r->dsp_in_y, 0, sizeof(r->dsp_in_y));
    memset(r->dsp_lp_x, 0, sizeof(r->dsp_lp_x));
    memset(r->dsp_lp_y, 0, sizeof(r->dsp_lp_y));
    rata_bq_clear(&r->lc);
    rata_bq_clear(&r->hc);
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        r->wet_eq[b].z1[0] = r->wet_eq[b].z1[1] = r->wet_eq[b].z2[0] = r->wet_eq[b].z2[1] = 0.0f;
    }
    r->duck_env = 0.0f;
    r->len_init = false;
    r->s_init = false;
}

void rata_reverb_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Reverb* r = (Reverb*)p;
    if (!r || !fx) return;
    const float* v = fx->val;
    const float fs = (float)sr;

    /* Line lengths: geometric mean = size / speed of sound, max / min = spread */
    float size   = rata_proc_clampf(v[RATA_RVB_SIZE], 0.5f, 500.0f);
    float spread = rata_proc_clampf(v[RATA_RVB_SPREAD], 1.01f, 64.0f);
    float mean_s = size / 343.0f;
    float lmin   = mean_s / sqrtf(spread), lmax = mean_s * sqrtf(spread);
    float cap    = RV_MAX_LINE_S - 0.01f;
    float dens   = rata_proc_clampf(v[RATA_RVB_DENSITY] * 0.01f, 0.0f, 1.0f);
    float t60    = rata_proc_clampf(v[RATA_RVB_DECAY], 0.01f, 600.0f);
    float bmul   = rata_proc_clampf(v[RATA_RVB_BASS_MULT], 0.05f, 20.0f);
    float hmul   = rata_proc_clampf(v[RATA_RVB_HF_MULT], 0.01f, 4.0f);
    for (int i = 0; i < RV_N; ++i) {
        float t = (float)i / (float)(RV_N - 1);
        float ls = lmin * powf(lmax / lmin, t) * kJit[i];
        if (ls > cap) ls = cap;
        if (ls < 0.0015f) ls = 0.0015f;
        r->len_tgt[i] = floorf(ls * fs + 0.5f);   /* integer: unmodulated lines read without interpolation */
        ls = r->len_tgt[i] / fs;
        /* Density allpass: a fraction of the line, staggered */
        float aps = ls * (0.11f + 0.05f * (float)((i * 7) % RV_N) / (float)RV_N);
        if (aps > RV_MAX_AP_S - 0.001f) aps = RV_MAX_AP_S - 0.001f;
        uint32_t al = (uint32_t)(aps * fs);
        r->ap_len[i] = al < 1u ? 1u : al;
        /* Decay of one pass (line + density allpass group delay at most) */
        float loop_s = ls + (dens > 0.0f ? aps : 0.0f);
        float gM = powf(10.0f, -3.0f * loop_s / t60);
        float gL = powf(10.0f, -3.0f * loop_s / (t60 * bmul));
        float gH = powf(10.0f, -3.0f * loop_s / (t60 * hmul));
        if (gL > 0.99995f) gL = 0.99995f;
        if (gH > 0.99995f) gH = 0.99995f;
        if (gM > 0.99995f) gM = 0.99995f;
        r->gM[i]  = gM;
        r->kLo[i] = gL / gM - 1.0f;          /* low shelf: x + kLo * LP(x) */
        r->kHi[i] = gH / gM;                 /* high shelf: kHi * y + (1 - kHi) * LP(y) */
    }
    double bf = rata_proc_clampf(v[RATA_RVB_BASS_FREQ], 10.0f, fs * 0.4f);
    double hf = rata_proc_clampf(v[RATA_RVB_HF_FREQ], 100.0f, fs * 0.45f);
    r->cLo = 1.0f - expf(-2.0f * (float)M_PI * (float)bf / fs);
    r->cHi = 1.0f - expf(-2.0f * (float)M_PI * (float)hf / fs);

    float dsz = rata_proc_clampf(v[RATA_RVB_DIFF_SIZE] * 0.01f, 0.1f, 6.0f);
    for (int c = 0; c < 2; ++c) {
        for (int a = 0; a < RV_N_DIFF; ++a) {
            uint32_t l = ms_to_len(kDiffMs[c][a] * dsz, fs);
            r->diff_len[c][a] = l < 1u ? 1u : l;
        }
    }

    float ers = rata_proc_clampf(v[RATA_RVB_ER_SIZE] * 0.01f, 0.05f, 6.0f) * (size / 18.0f);
    float erw = rata_proc_clampf(v[RATA_RVB_ER_SPREAD] * 0.01f, 0.0f, 1.0f);
    float er_cap = (RV_MAX_ER_S - 0.005f) * fs;
    for (int k = 0; k < RV_N_ER; ++k) {
        float base = kErMs[k] * 0.001f * fs * ers;
        float dev  = 0.13f * erw * ((k & 1) ? 1.0f : -1.0f) * (0.6f + 0.4f * (float)((k * 5) % 7) / 6.0f);
        float tl = base * (1.0f - dev), tr = base * (1.0f + dev);
        r->er_t[0][k] = rata_proc_clampf(tl, 2.0f, er_cap);
        r->er_t[1][k] = rata_proc_clampf(tr, 2.0f, er_cap);
    }

    double df = rata_proc_clampf(v[RATA_RVB_DISP_FREQ], 20.0f, fs * 0.45f);
    double tw = tan(M_PI * df / (double)fs);
    r->disp_a = (float)((tw - 1.0) / (tw + 1.0));

    double nyq = fs * 0.45;
    double lc = v[RATA_RVB_LOWCUT], hc = v[RATA_RVB_HICUT];
    r->lc_on = lc > 10.5 && lc < nyq;
    r->hc_on = hc < nyq && hc < 19990.0;
    if (r->lc_on) rata_bq_hp(&r->lc, lc, 0.7071, fs); else rata_bq_identity(&r->lc);
    if (r->hc_on) rata_bq_lp(&r->hc, hc, 0.7071, fs); else rata_bq_identity(&r->hc);
    r->wet_on = rata_eq_bank_design(r->wet_eq, &fx->curve[RATA_RVB_C_WET], sr);
}

/* First-order allpass section (a + z^-1) / (1 + a z^-1) */
static inline float ap1(float x, float a, float* x1, float* y1)
{
    float y = a * x + *x1 - a * *y1;
    *x1 = x;
    *y1 = y;
    return y;
}

void rata_reverb_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Reverb* r = (Reverb*)p;
    if (!r || !fx) return;
    const float* v = fx->val;
    const float sr = r->sr;

    bool  freeze = v[RATA_RVB_FREEZE] >= 0.5f;
    bool  sync   = v[RATA_RVB_SYNC] >= 0.5f;
    float pre_ms = sync ? rata_fx_div_ms(v[RATA_RVB_BPM], (int)lroundf(v[RATA_RVB_DIV])) : v[RATA_RVB_PREDELAY];
    float pre_t  = rata_proc_clampf(pre_ms, 0.0f, RV_MAX_PRE_MS) * 0.001f * sr;
    float diff_g = rata_proc_clampf(v[RATA_RVB_DIFFUSION] * 0.01f, 0.0f, 1.0f);
    float dens_g = rata_proc_clampf(v[RATA_RVB_DENSITY] * 0.01f, 0.0f, 1.0f) * 0.62f;
    float disp   = freeze ? 0.0f : rata_proc_clampf(v[RATA_RVB_DISPERSION] * 0.01f, 0.0f, 1.0f);
    float t_er   = rata_db_to_lin(v[RATA_RVB_ER_LEVEL]);
    float t_late = rata_db_to_lin(v[RATA_RVB_LATE_LEVEL]);
    float t_out  = rata_db_to_lin(v[RATA_RVB_OUTPUT]);
    float t_mix  = rata_proc_clampf(v[RATA_RVB_MIX] * 0.01f, 0.0f, 1.0f);
    float t_wid  = rata_proc_clampf(v[RATA_RVB_WIDTH] * 0.01f, 0.0f, 2.0f);
    float t_in   = freeze ? 0.0f : 1.0f;
    float duck   = v[RATA_RVB_DUCK];
    float kda    = rata_coef_ms(5.0f, sr);
    float kdr    = rata_coef_ms(rata_proc_clampf(v[RATA_RVB_DUCK_REL], 5.0f, 10000.0f), sr);
    float ks     = rata_coef_ms(20.0f, sr);
    float kl     = rata_coef_ms(150.0f, sr);
    float mdep   = rata_proc_clampf(v[RATA_RVB_MOD_DEPTH] * 0.01f, 0.0f, 4.0f) * 12.0f * (sr / 48000.0f);
    float mw     = 2.0f * (float)M_PI * rata_proc_clampf(v[RATA_RVB_MOD_RATE], 0.001f, 50.0f) / sr;
    float mcw    = cosf(mw), msw = sinf(mw);
    float da     = r->disp_a;
    float cLo    = freeze ? 0.0f : r->cLo, cHi = freeze ? 0.0f : r->cHi;
    float lmax   = (float)r->line[0].mask - mdep - 8.0f;

    if (!r->len_init) {
        memcpy(r->len_cur, r->len_tgt, sizeof(r->len_cur));
        r->pre_cur = pre_t;
        r->len_init = true;
    }
    if (!r->s_init) {
        r->s_er = t_er; r->s_late = t_late; r->s_out = t_out; r->s_mix = t_mix; r->s_width = t_wid; r->s_in = t_in;
        r->s_init = true;
    }

    for (uint32_t f = 0; f < n; ++f) {
        float inl = lr[f * 2u], inr = lr[f * 2u + 1u];
        r->s_er    += (t_er - r->s_er) * ks;
        r->s_late  += (t_late - r->s_late) * ks;
        r->s_out   += (t_out - r->s_out) * ks;
        r->s_mix   += (t_mix - r->s_mix) * ks;
        r->s_width += (t_wid - r->s_width) * ks;
        r->s_in    += (t_in - r->s_in) * ks;
        r->pre_cur += (pre_t - r->pre_cur) * kl;

        /* Pre-delay */
        float x[2];
        rata_dl_write(&r->pre[0], inl * r->s_in);
        rata_dl_write(&r->pre[1], inr * r->s_in);
        float pt = r->pre_cur + 1.0f;
        x[0] = (pt < 2.5f) ? inl * r->s_in : rata_dl_read(&r->pre[0], pt);
        x[1] = (pt < 2.5f) ? inr * r->s_in : rata_dl_read(&r->pre[1], pt);

        /* Input dispersion (spring-like chirp), blended */
        if (disp > 0.0f) {
            for (int c = 0; c < 2; ++c) {
                float y = x[c];
                for (int k = 0; k < RV_N_DISP_IN; ++k) y = ap1(y, da, &r->dsp_in_x[c][k], &r->dsp_in_y[c][k]);
                x[c] += disp * (y - x[c]);
            }
        }

        /* Early reflections from the dispersed input */
        float er[2] = { 0.0f, 0.0f };
        for (int c = 0; c < 2; ++c) {
            rata_dl_write(&r->er[c], x[c]);
            float s = 0.0f;
            for (int k = 0; k < RV_N_ER; ++k) s += kErG[k] * rata_dl_read_int(&r->er[c], (uint32_t)r->er_t[c][k]);
            er[c] = s * 0.45f;
        }

        /* Input diffusion */
        if (diff_g > 0.0f) {
            for (int c = 0; c < 2; ++c) {
                float y = x[c];
                for (int a = 0; a < RV_N_DIFF; ++a) {
                    float g = diff_g * ((a < 2) ? 0.75f : 0.625f);
                    float z = rata_dl_read_int(&r->diff[c][a], r->diff_len[c][a]);
                    float w = y - g * z;
                    rata_dl_write(&r->diff[c][a], w);
                    y = z + g * w;
                }
                x[c] = y;
            }
        }
        float inj0 = (x[0] + 0.5f * er[0]) * 0.5f, inj1 = (x[1] + 0.5f * er[1]) * 0.5f;

        /* LFOs (quadrature oscillators) */
        if (mdep > 0.0f) {
            for (int k = 0; k < RV_N_LFO; ++k) {
                float c0 = r->lfo_c[k], s0 = r->lfo_s[k];
                r->lfo_c[k] = c0 * mcw - s0 * msw;
                r->lfo_s[k] = c0 * msw + s0 * mcw;
            }
        }

        /* Tank */
        float o[RV_N];
        float outl = 0.0f, outr = 0.0f;
        for (int i = 0; i < RV_N; ++i) {
            float dl = r->len_tgt[i] - r->len_cur[i];
            bool  modl = mdep > 0.0f && (i & 1);
            float y;
            if (!modl && dl < 0.01f && dl > -0.01f) {
                /* Settled and unmodulated: exact integer read, no interpolation loss */
                r->len_cur[i] = r->len_tgt[i];
                y = rata_dl_read_int(&r->line[i], (uint32_t)r->len_tgt[i]);
            } else {
                r->len_cur[i] += dl * kl;
                float t = r->len_cur[i];
                if (modl) t += mdep * (1.0f + r->lfo_s[i >> 1]);
                if (t > lmax) t = lmax;
                y = rata_dl_read(&r->line[i], t);
            }

            /* Density allpass (lossless) */
            if (dens_g > 0.0f) {
                float z = rata_dl_read_int(&r->ap[i], r->ap_len[i]);
                float w = y - dens_g * z;
                rata_dl_write(&r->ap[i], w);
                y = z + dens_g * w;
            }
            /* In-loop dispersion, blended (|1 - m + m e^jphi| <= 1, stays stable) */
            if (disp > 0.0f) {
                float yd = y;
                for (int k = 0; k < RV_N_DISP_LP; ++k) yd = ap1(yd, da, &r->dsp_lp_x[i][k], &r->dsp_lp_y[i][k]);
                y += disp * 0.6f * (yd - y);
            }
            /* Decay: bass shelf, treble shelf, broadband gain */
            if (!freeze) {
                r->lp_lo[i] += cLo * (y - r->lp_lo[i]);
                y += r->kLo[i] * r->lp_lo[i];
                r->lp_hi[i] += cHi * (y - r->lp_hi[i]);
                y = r->kHi[i] * y + (1.0f - r->kHi[i]) * r->lp_hi[i];
                y *= r->gM[i];
            }
            o[i] = y;
            outl += kSgnL[i] * y;
            outr += kSgnR[i] * y;
        }

        /* Fast Walsh-Hadamard (16), orthonormal */
        for (int h = 1; h < RV_N; h <<= 1) {
            for (int i = 0; i < RV_N; i += h << 1) {
                for (int j = i; j < i + h; ++j) {
                    float a = o[j], b = o[j + h];
                    o[j] = a + b;
                    o[j + h] = a - b;
                }
            }
        }
        for (int i = 0; i < RV_N; ++i) {
            float inj = (i & 1) ? inj1 : inj0;
            rata_dl_write(&r->line[i], o[i] * 0.25f + kSgnL[i] * inj);
        }

        float wl = r->s_er * er[0] + r->s_late * outl * 0.25f;
        float wr = r->s_er * er[1] + r->s_late * outr * 0.25f;
        if (r->lc_on) { wl = rata_bq_tick(&r->lc, 0, wl); wr = rata_bq_tick(&r->lc, 1, wr); }
        if (r->hc_on) { wl = rata_bq_tick(&r->hc, 0, wl); wr = rata_bq_tick(&r->hc, 1, wr); }
        if (r->wet_on) { wl = rata_eq_bank_tick(r->wet_eq, 0, wl); wr = rata_eq_bank_tick(r->wet_eq, 1, wr); }
        float m = 0.5f * (wl + wr), s = 0.5f * (wl - wr) * r->s_width;
        wl = m + s; wr = m - s;
        float g = r->s_out;
        if (duck > 0.0f) {
            float a = fmaxf(fabsf(inl), fabsf(inr));
            r->duck_env += ((a > r->duck_env) ? kda : kdr) * (a - r->duck_env);
            g *= rata_db_to_lin(-duck * fminf(1.0f, r->duck_env * 4.0f));
        }
        lr[f * 2u]      = inl + r->s_mix * (wl * g - inl);
        lr[f * 2u + 1u] = inr + r->s_mix * (wr * g - inr);
    }

    /* Keep the oscillators on the unit circle, flush denormals */
    for (int k = 0; k < RV_N_LFO; ++k) {
        float m2 = r->lfo_c[k] * r->lfo_c[k] + r->lfo_s[k] * r->lfo_s[k];
        float gk = (3.0f - m2) * 0.5f;
        r->lfo_c[k] *= gk;
        r->lfo_s[k] *= gk;
    }
    for (int i = 0; i < RV_N; ++i) {
        r->lp_lo[i] = rata_flush(r->lp_lo[i]);
        r->lp_hi[i] = rata_flush(r->lp_hi[i]);
        for (int k = 0; k < RV_N_DISP_LP; ++k) r->dsp_lp_y[i][k] = rata_flush(r->dsp_lp_y[i][k]);
    }
    for (int c = 0; c < 2; ++c) {
        for (int k = 0; k < RV_N_DISP_IN; ++k) r->dsp_in_y[c][k] = rata_flush(r->dsp_in_y[c][k]);
    }
    rata_bq_flush(&r->lc);
    rata_bq_flush(&r->hc);
    if (r->wet_on) rata_eq_bank_flush(r->wet_eq);
    r->duck_env = rata_flush(r->duck_env);
}
