/* Delay: stereo / ping-pong / cross-feedback / mono, time in ms or tempo divisions.
   Feedback path: low cut, high cut, Feedback EQ curve, diffusion allpasses and saturation,
   with a soft safety limiter so feedback above 100% swells instead of exploding.
   Time changes glide (tape-like pitch bend) and an LFO modulates the read point. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define DLY_MAX_MS   5000.0f
#define DLY_N_AP     4
#define DLY_AP_MAXSC 8.0f

static const float kApMs[2][DLY_N_AP] = { { 4.71f, 7.37f, 11.13f, 15.91f }, { 5.03f, 7.91f, 10.67f, 16.43f } };

typedef struct Delay {
    float        sr;
    RataDl       dl[2];
    RataDl       ap[2][DLY_N_AP];
    uint32_t     ap_len[2][DLY_N_AP];
    RataBq       lc, hc;
    bool         lc_on, hc_on;
    RataEqBiquad fb_eq[RATA_EQ_BANDS];
    bool         fb_on;
    float        t_cur[2];
    bool         t_init;
    double       lfo_ph, fl_ph;
    float        drift_cur[2], drift_tgt[2];
    uint32_t     drift_cnt, rng;
    float        duck_env;
    float        s_fb, s_out, s_mix, s_width, s_in;
    bool         s_init;
} Delay;

void* rata_delay_create(uint32_t sr)
{
    Delay* d = (Delay*)calloc(1, sizeof(Delay));
    if (!d) return NULL;
    d->sr = (float)(sr ? sr : 48000u);
    bool ok = true;
    uint32_t len = (uint32_t)((DLY_MAX_MS + 120.0f) * 0.001f * d->sr) + 8u;
    for (int c = 0; c < 2; ++c) {
        ok = ok && rata_dl_alloc(&d->dl[c], len);
        for (int a = 0; a < DLY_N_AP; ++a) {
            d->ap_len[c][a] = (uint32_t)(kApMs[c][a] * 0.001f * d->sr);
            if (d->ap_len[c][a] < 1u) d->ap_len[c][a] = 1u;
            ok = ok && rata_dl_alloc(&d->ap[c][a], (uint32_t)((float)d->ap_len[c][a] * DLY_AP_MAXSC) + 4u);
        }
    }
    if (!ok) { rata_delay_destroy(d); return NULL; }
    rata_bq_identity(&d->lc);
    rata_bq_identity(&d->hc);
    d->rng = 0x9E3779B9u;
    return d;
}

void rata_delay_destroy(void* p)
{
    Delay* d = (Delay*)p;
    if (!d) return;
    for (int c = 0; c < 2; ++c) {
        rata_dl_free(&d->dl[c]);
        for (int a = 0; a < DLY_N_AP; ++a) rata_dl_free(&d->ap[c][a]);
    }
    free(d);
}

void rata_delay_reset(void* p)
{
    Delay* d = (Delay*)p;
    if (!d) return;
    for (int c = 0; c < 2; ++c) {
        rata_dl_clear(&d->dl[c]);
        for (int a = 0; a < DLY_N_AP; ++a) rata_dl_clear(&d->ap[c][a]);
    }
    rata_bq_clear(&d->lc);
    rata_bq_clear(&d->hc);
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        d->fb_eq[b].z1[0] = d->fb_eq[b].z1[1] = d->fb_eq[b].z2[0] = d->fb_eq[b].z2[1] = 0.0f;
    }
    d->t_init = false;
    d->s_init = false;
    d->duck_env = 0.0f;
    d->lfo_ph = d->fl_ph = 0.0;
    d->drift_cur[0] = d->drift_cur[1] = d->drift_tgt[0] = d->drift_tgt[1] = 0.0f;
}

void rata_delay_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Delay* d = (Delay*)p;
    if (!d || !fx) return;
    double fs = (double)sr, nyq = fs * 0.45;
    double lc = fx->val[RATA_DLY_LOWCUT], hc = fx->val[RATA_DLY_HICUT];
    d->lc_on = lc > 10.5 && lc < nyq;
    d->hc_on = hc < nyq && hc < 19990.0;
    if (d->lc_on) rata_bq_hp(&d->lc, lc, 0.7071, fs); else rata_bq_identity(&d->lc);
    if (d->hc_on) rata_bq_lp(&d->hc, hc, 0.7071, fs); else rata_bq_identity(&d->hc);
    d->fb_on = rata_eq_bank_design(d->fb_eq, &fx->curve[RATA_DLY_C_FB], sr);
}

/* Safety limiter of the loop: exactly linear up to 1.0, then a knee with continuous slope
   towards +-2, so feedback above 100% swells instead of exploding */
static inline float safe_limit(float x)
{
    float a = fabsf(x);
    if (a <= 1.0f) return x;
    float u = a - 1.0f;
    float y = 1.0f + u / (1.0f + u);
    return x < 0.0f ? -y : y;
}

/* Tape-like saturation curve (2 tanh(x / 2) approximation) */
static inline float soft_limit(float x)
{
    float a = x * 0.5f;
    if (a > 3.0f) a = 3.0f;
    if (a < -3.0f) a = -3.0f;
    return 2.0f * a * (27.0f + a * a) / (27.0f + 9.0f * a * a);
}

static inline float rng_uni(uint32_t* s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return (float)(x >> 8) * (1.0f / 16777216.0f);   /* 0 .. 1 */
}

void rata_delay_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Delay* d = (Delay*)p;
    if (!d || !fx) return;
    const float* v = fx->val;
    const float sr = d->sr;

    int   mode   = (int)lroundf(v[RATA_DLY_MODE]);
    bool  sync   = v[RATA_DLY_SYNC] >= 0.5f;
    float ms     = sync ? rata_fx_div_ms(v[RATA_DLY_BPM], (int)lroundf(v[RATA_DLY_DIV])) : v[RATA_DLY_TIME];
    ms = rata_proc_clampf(ms, 1.0f, DLY_MAX_MS);
    float off    = (mode == RATA_DLY_MODE_MONO) ? 0.0f : rata_proc_clampf(v[RATA_DLY_OFFSET] * 0.01f, -0.99f, 1.0f);
    float ms_r   = rata_proc_clampf(ms * (1.0f + off), 1.0f, DLY_MAX_MS);
    float tgt[2] = { ms * 0.001f * sr, ms_r * 0.001f * sr };
    bool  freeze = v[RATA_DLY_FREEZE] >= 0.5f;
    float t_fb   = freeze ? 1.0f : rata_proc_clampf(v[RATA_DLY_FEEDBACK] * 0.01f, 0.0f, 1.2f);
    float xf     = (mode == RATA_DLY_MODE_STEREO) ? rata_proc_clampf(v[RATA_DLY_CROSSFEED] * 0.01f, 0.0f, 1.0f) : 0.0f;
    float t_in   = freeze ? 0.0f : 1.0f;
    float t_out  = rata_db_to_lin(v[RATA_DLY_OUTPUT]);
    float t_mix  = rata_proc_clampf(v[RATA_DLY_MIX] * 0.01f, 0.0f, 1.0f);
    float t_wid  = rata_proc_clampf(v[RATA_DLY_WIDTH] * 0.01f, 0.0f, 2.0f);
    float sat_g  = rata_db_to_lin(v[RATA_DLY_SAT]);
    bool  sat_on = v[RATA_DLY_SAT] > 0.01f && !freeze;
    float sat_b  = rata_proc_clampf(v[RATA_DLY_SAT_ASYM] * 0.01f, -1.0f, 1.0f) * 0.6f;
    float sat_b0 = soft_limit(sat_b);
    float diff_g = freeze ? 0.0f : rata_proc_clampf(v[RATA_DLY_DIFFUSE] * 0.01f, 0.0f, 1.0f) * 0.62f;
    float dsc    = rata_proc_clampf(v[RATA_DLY_DIFF_SIZE] * 0.01f, 0.1f, DLY_AP_MAXSC);
    uint32_t apl[2][DLY_N_AP];
    for (int c = 0; c < 2; ++c) {
        for (int a = 0; a < DLY_N_AP; ++a) {
            uint32_t l = (uint32_t)((float)d->ap_len[c][a] * dsc);
            apl[c][a] = l < 1u ? 1u : l;
        }
    }
    bool  filt   = !freeze;
    float depth  = rata_proc_clampf(v[RATA_DLY_MOD_DEPTH], 0.0f, 50.0f) * 0.001f * sr;
    double lfo_inc = 2.0 * M_PI * (double)rata_proc_clampf(v[RATA_DLY_MOD_RATE], 0.001f, 100.0f) / (double)sr;
    double lfo_off = (double)rata_proc_clampf(v[RATA_DLY_MOD_PHASE], 0.0f, 180.0f) * M_PI / 180.0;
    float fdepth = rata_proc_clampf(v[RATA_DLY_FLUTTER_DEPTH], 0.0f, 5.0f) * 0.001f * sr;
    double fl_inc = 2.0 * M_PI * (double)rata_proc_clampf(v[RATA_DLY_FLUTTER_RATE], 0.1f, 200.0f) / (double)sr;
    float ddepth = rata_proc_clampf(v[RATA_DLY_DRIFT], 0.0f, 50.0f) * 0.001f * sr;
    float kdrift = rata_coef_ms(180.0f, sr);
    uint32_t drift_period = (uint32_t)(sr * 0.12f) + 1u;
    float glide  = v[RATA_DLY_GLIDE];
    float kg     = (glide <= 0.0f) ? 1.0f : rata_coef_ms(glide * 0.35f, sr);
    float duck   = v[RATA_DLY_DUCK];
    float duck_t = v[RATA_DLY_DUCK_THRESH];
    float kda    = rata_coef_ms(5.0f, sr);
    float kdr    = rata_coef_ms(rata_proc_clampf(v[RATA_DLY_DUCK_REL], 5.0f, 10000.0f), sr);
    float ks     = rata_coef_ms(20.0f, sr);
    float maxlen = (float)d->dl[0].mask - depth - fdepth - ddepth - 8.0f;

    if (!d->t_init) { d->t_cur[0] = tgt[0]; d->t_cur[1] = tgt[1]; d->t_init = true; }
    if (!d->s_init) {
        d->s_fb = t_fb; d->s_out = t_out; d->s_mix = t_mix; d->s_width = t_wid; d->s_in = t_in;
        d->s_init = true;
    }

    for (uint32_t f = 0; f < n; ++f) {
        float inl = lr[f * 2u], inr = lr[f * 2u + 1u];
        d->s_fb    += (t_fb - d->s_fb) * ks;
        d->s_in    += (t_in - d->s_in) * ks;
        d->s_out   += (t_out - d->s_out) * ks;
        d->s_mix   += (t_mix - d->s_mix) * ks;
        d->s_width += (t_wid - d->s_width) * ks;

        /* Read-point modulation: wow (slow LFO), flutter (fast LFO), random drift */
        float mod[2] = { 0.0f, 0.0f };
        if (depth > 0.0f) {
            mod[0] += depth * (float)(0.5 + 0.5 * sin(d->lfo_ph));
            mod[1] += depth * (float)(0.5 + 0.5 * sin(d->lfo_ph + lfo_off));
            d->lfo_ph += lfo_inc;
            if (d->lfo_ph > 2.0 * M_PI) d->lfo_ph -= 2.0 * M_PI;
        }
        if (fdepth > 0.0f) {
            mod[0] += fdepth * (float)(0.5 + 0.5 * sin(d->fl_ph));
            mod[1] += fdepth * (float)(0.5 + 0.5 * sin(d->fl_ph + lfo_off));
            d->fl_ph += fl_inc;
            if (d->fl_ph > 2.0 * M_PI) d->fl_ph -= 2.0 * M_PI;
        }
        if (ddepth > 0.0f) {
            if (++d->drift_cnt >= drift_period) {
                d->drift_cnt = 0u;
                d->drift_tgt[0] = rng_uni(&d->rng);
                d->drift_tgt[1] = rng_uni(&d->rng);
            }
            for (int c = 0; c < 2; ++c) {
                d->drift_cur[c] += (d->drift_tgt[c] - d->drift_cur[c]) * kdrift;
                mod[c] += ddepth * d->drift_cur[c];
            }
        }

        float y[2];
        for (int c = 0; c < 2; ++c) {
            d->t_cur[c] += (tgt[c] - d->t_cur[c]) * kg;
            float t = d->t_cur[c] + mod[c];
            if (t > maxlen) t = maxlen;
            y[c] = rata_dl_read(&d->dl[c], t);
        }

        /* Feedback path */
        float fbs[2];
        for (int c = 0; c < 2; ++c) {
            float x = y[c];
            if (filt) {
                if (d->lc_on) x = rata_bq_tick(&d->lc, c, x);
                if (d->hc_on) x = rata_bq_tick(&d->hc, c, x);
                if (d->fb_on) x = rata_eq_bank_tick(d->fb_eq, c, x);
            }
            if (diff_g > 0.0f) {
                for (int a = 0; a < DLY_N_AP; ++a) {
                    float z = rata_dl_read_int(&d->ap[c][a], apl[c][a]);
                    float w = x - diff_g * z;
                    rata_dl_write(&d->ap[c][a], w);
                    x = z + diff_g * w;
                }
            }
            if (sat_on) x = (soft_limit(x * sat_g * 0.5f + sat_b) - sat_b0) * 2.0f / sat_g;
            fbs[c] = x * d->s_fb;
        }

        float inm = 0.5f * (inl + inr) * d->s_in;
        float wl, wr;
        switch (mode) {
        case RATA_DLY_MODE_PINGPONG: wl = inm + fbs[1]; wr = fbs[0]; break;
        case RATA_DLY_MODE_MONO:     wl = inm + fbs[0]; wr = wl;     break;
        default:
            wl = inl * d->s_in + fbs[0] + xf * (fbs[1] - fbs[0]);
            wr = inr * d->s_in + fbs[1] + xf * (fbs[0] - fbs[1]);
            break;
        }
        /* Freeze: input faded out, feedback 1 and filters off, so the loop keeps cycling */
        rata_dl_write(&d->dl[0], safe_limit(wl));
        rata_dl_write(&d->dl[1], safe_limit(wr));

        /* Wet: width, ducking, output */
        float ol = y[0], or_ = (mode == RATA_DLY_MODE_MONO) ? y[0] : y[1];
        float m = 0.5f * (ol + or_), s = 0.5f * (ol - or_) * d->s_width;
        ol = m + s; or_ = m - s;
        float g = d->s_out;
        if (duck > 0.0f) {
            float a = fmaxf(fabsf(inl), fabsf(inr));
            d->duck_env += ((a > d->duck_env) ? kda : kdr) * (a - d->duck_env);
            /* Starts at the threshold, full depth 12 dB above it */
            float amt = rata_proc_clampf((rata_lin_to_db(d->duck_env) - duck_t) * (1.0f / 12.0f), 0.0f, 1.0f);
            g *= rata_db_to_lin(-duck * amt);
        }
        lr[f * 2u]      = inl + d->s_mix * (ol * g - inl);
        lr[f * 2u + 1u] = inr + d->s_mix * (or_ * g - inr);
    }
    rata_bq_flush(&d->lc);
    rata_bq_flush(&d->hc);
    if (d->fb_on) rata_eq_bank_flush(d->fb_eq);
    d->duck_env = rata_flush(d->duck_env);
}
