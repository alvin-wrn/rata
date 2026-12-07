/* Modulation: chorus, flanger, doubler, vibrato, phaser, tremolo and auto-pan (table-driven).

   One oscillator (rate in Hz or note lengths, any shape, stereo phase, random drift) drives three
   stages in series; each one is neutral at its zero setting, so any mixture is possible:
     voices  : up to 8 reads of a delay line, spread over the oscillator's cycle, over the delay
               time and over the stereo field, with feedback (mean of the voices, high cut, so the
               loop gain never passes the Feedback setting)
     phaser  : 2 to 12 first-order all-pass stages whose corner sweeps in octaves, with feedback
     level   : tremolo (lows and highs in opposite directions when Harmonic is up) and
               constant-power auto-pan
   Lows under Keep Lows skip the whole thing: the split is x = low + (x - low), exact.
   Both feedback loops are scaled by sqrt(1 - fb^2), which keeps the loudness of a comb, and round
   off above +6 dBFS so extreme settings ring instead of running away. */

#include "rata_lfo.h"
#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define MOD_MAX_STAGES 12
#define MOD_MAX_MS     260.0f

typedef struct Mod {
    float   sr;
    RataLfo lfo;
    RataDl  dl[2];
    RataSplit low;                                /* kept lows */
    RataBq  hc, hc_out;                           /* voices high cut (loop, heard) */
    bool    hc_on;
    float   vd[2][RATA_MOD_MAX_VOICES];           /* smoothed delay of each voice, samples */
    float   vg[RATA_MOD_MAX_VOICES];              /* smoothed voice gain */
    float   ap_x[2][MOD_MAX_STAGES], ap_y[2][MOD_MAX_STAGES];
    float   ph_last[2], ph_oct[2];
    float   hs[2];                                /* one-pole low of the harmonic tremolo */
    float   tg[2], th[2], pan;                    /* smoothed oscillator of the level stage */
    float   s_vmix, s_fb, s_phmix, s_phfb, s_trem, s_harm, s_panw, s_width, s_out, s_mix;
    bool    s_init;
} Mod;

void* rata_mod_create(uint32_t sr)
{
    Mod* m = (Mod*)calloc(1, sizeof(Mod));
    if (!m) return NULL;
    m->sr = (float)(sr ? sr : 48000u);
    uint32_t n = (uint32_t)(MOD_MAX_MS * 0.001f * m->sr) + 8u;
    if (!rata_dl_alloc(&m->dl[0], n) || !rata_dl_alloc(&m->dl[1], n)) { rata_mod_destroy(m); return NULL; }
    rata_bq_identity(&m->hc);
    rata_bq_identity(&m->hc_out);
    return m;
}

void rata_mod_destroy(void* p)
{
    Mod* m = (Mod*)p;
    if (!m) return;
    rata_dl_free(&m->dl[0]);
    rata_dl_free(&m->dl[1]);
    free(m);
}

void rata_mod_reset(void* p)
{
    Mod* m = (Mod*)p;
    if (!m) return;
    rata_dl_clear(&m->dl[0]);
    rata_dl_clear(&m->dl[1]);
    rata_split_clear(&m->low);
    rata_bq_clear(&m->hc);
    rata_bq_clear(&m->hc_out);
    rata_lfo_reset(&m->lfo);
    memset(m->ap_x, 0, sizeof(m->ap_x));
    memset(m->ap_y, 0, sizeof(m->ap_y));
    memset(m->ph_last, 0, sizeof(m->ph_last));
    memset(m->hs, 0, sizeof(m->hs));
    m->s_init = false;
}

void rata_mod_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Mod* m = (Mod*)p;
    if (!m || !fx) return;
    double fs = (double)sr, nyq = fs * 0.45;
    double hc = fx->val[RATA_MOD_HICUT];
    bool h_on = hc < 19990.0 && hc < nyq;
    rata_split_set(&m->low, fx->val[RATA_MOD_LOW_KEEP], m->sr);
    if (h_on) {
        rata_bq_lp(&m->hc, hc, 0.7071, fs);
        rata_bq_lp(&m->hc_out, hc, 0.7071, fs);
        if (!m->hc_on) { rata_bq_clear(&m->hc); rata_bq_clear(&m->hc_out); }
    }
    m->hc_on = h_on;
    rata_lfo_set(&m->lfo, (int)lroundf(fx->val[RATA_MOD_SHAPE]), &fx->curve[RATA_MOD_C_WAVE]);
}

void rata_mod_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Mod* m = (Mod*)p;
    if (!m || !fx) return;
    const float* v = fx->val;
    const float sr = m->sr;

    float inc = rata_lfo_inc(v[RATA_MOD_SYNC] >= 0.5f, v[RATA_MOD_RATE], v[RATA_MOD_BPM], (int)lroundf(v[RATA_MOD_DIV]), sr);
    float ph_r  = rata_proc_clampf(v[RATA_MOD_PHASE], 0.0f, 180.0f) / 360.0f;
    float drift = rata_proc_clampf(v[RATA_MOD_DRIFT] * 0.01f, 0.0f, 1.0f);

    int   nv    = (int)lroundf(rata_proc_clampf(v[RATA_MOD_VOICES], 0.0f, (float)RATA_MOD_MAX_VOICES));
    float base  = rata_proc_clampf(v[RATA_MOD_DELAY], 0.05f, 100.0f) * 0.001f * sr;
    float depth = rata_proc_clampf(v[RATA_MOD_DEPTH], 0.0f, 50.0f) * 0.001f * sr;
    float sprd  = rata_proc_clampf(v[RATA_MOD_SPREAD] * 0.01f, 0.0f, 1.0f) * 0.9f;
    float vpan  = rata_proc_clampf(v[RATA_MOD_VPAN] * 0.01f, 0.0f, 1.0f);
    int   stg   = 2 * (int)lroundf(v[RATA_MOD_STAGES]);
    if (stg < 0) stg = 0;
    if (stg > MOD_MAX_STAGES) stg = MOD_MAX_STAGES;
    float ph_oct0 = log2f(rata_proc_clampf(v[RATA_MOD_PH_FREQ], 20.0f, 15000.0f));
    float ph_swp  = rata_proc_clampf(v[RATA_MOD_PH_SWEEP], 0.0f, 6.0f);
    float oct_hi  = log2f(sr * 0.45f);
    float k_harm  = 1.0f - expf(-2.0f * (float)M_PI * rata_proc_clampf(v[RATA_MOD_HARM_FREQ], 50.0f, 12000.0f) / sr);

    float t_vmix  = nv > 0 ? rata_proc_clampf(v[RATA_MOD_VMIX] * 0.01f, 0.0f, 1.0f) : 0.0f;
    float t_fb    = rata_proc_clampf(v[RATA_MOD_FEEDBACK] * 0.01f, -0.98f, 0.98f);
    float t_phmix = stg > 0 ? rata_proc_clampf(v[RATA_MOD_PH_MIX] * 0.01f, 0.0f, 1.0f) : 0.0f;
    float t_phfb  = rata_proc_clampf(v[RATA_MOD_PH_FB] * 0.01f, -0.98f, 0.98f);
    float t_trem  = rata_proc_clampf(v[RATA_MOD_TREM] * 0.01f, 0.0f, 1.0f);
    float t_harm  = rata_proc_clampf(v[RATA_MOD_HARM] * 0.01f, 0.0f, 1.0f);
    float t_pan   = rata_proc_clampf(v[RATA_MOD_PAN] * 0.01f, 0.0f, 1.0f);
    float t_width = rata_proc_clampf(v[RATA_MOD_WIDTH] * 0.01f, 0.0f, 2.0f);
    float t_out   = rata_db_to_lin(v[RATA_MOD_OUTPUT]);
    float t_mix   = rata_proc_clampf(v[RATA_MOD_MIX] * 0.01f, 0.0f, 1.0f);

    /* Fixed place of each voice: phase in the cycle, delay and panning */
    float v_off[RATA_MOD_MAX_VOICES], v_base[RATA_MOD_MAX_VOICES], v_pan[2][RATA_MOD_MAX_VOICES], v_tg[RATA_MOD_MAX_VOICES];
    for (int k = 0; k < RATA_MOD_MAX_VOICES; ++k) {
        float u = (nv > 1) ? 2.0f * (float)k / (float)(nv - 1) - 1.0f : 0.0f;
        if (u > 1.0f) u = 1.0f;
        v_off[k]  = (nv > 0) ? (float)(k % nv) / (float)nv : 0.0f;
        v_base[k] = base * (1.0f + sprd * u);
        float a = (u * vpan + 1.0f) * 0.25f * (float)M_PI;
        v_pan[0][k] = 1.41421356f * cosf(a);
        v_pan[1][k] = 1.41421356f * sinf(a);
        v_tg[k] = (k < nv) ? 1.0f : 0.0f;
    }
    float v_norm = (nv > 0) ? 1.0f / sqrtf((float)nv) : 0.0f;
    float v_mean = (nv > 0) ? 1.0f / (float)nv : 0.0f;

    if (!m->s_init) {
        m->s_vmix = t_vmix; m->s_fb = t_fb; m->s_phmix = t_phmix; m->s_phfb = t_phfb;
        m->s_trem = t_trem; m->s_harm = t_harm; m->s_panw = t_pan;
        m->s_width = t_width; m->s_out = t_out; m->s_mix = t_mix;
        for (int k = 0; k < RATA_MOD_MAX_VOICES; ++k) { m->vg[k] = v_tg[k]; m->vd[0][k] = m->vd[1][k] = v_base[k]; }
        m->ph_oct[0] = m->ph_oct[1] = ph_oct0;
        m->tg[0] = m->tg[1] = m->th[0] = m->th[1] = m->pan = 0.0f;
        m->s_init = true;
    }
    const float ks = rata_coef_ms(20.0f, sr);
    const float kd = rata_coef_ms(5.0f, sr);      /* stepped shapes glide instead of clicking */
    const float kl = rata_coef_ms(1.5f, sr);
    const float lim = MOD_MAX_MS * 0.001f * sr;

    for (uint32_t f = 0; f < n; ++f) {
        m->s_vmix  += (t_vmix - m->s_vmix) * ks;
        m->s_fb    += (t_fb - m->s_fb) * ks;
        m->s_phmix += (t_phmix - m->s_phmix) * ks;
        m->s_phfb  += (t_phfb - m->s_phfb) * ks;
        m->s_trem  += (t_trem - m->s_trem) * ks;
        m->s_harm  += (t_harm - m->s_harm) * ks;
        m->s_panw  += (t_pan - m->s_panw) * ks;
        m->s_width += (t_width - m->s_width) * ks;
        m->s_out   += (t_out - m->s_out) * ks;
        m->s_mix   += (t_mix - m->s_mix) * ks;
        for (int k = 0; k < RATA_MOD_MAX_VOICES; ++k) m->vg[k] += (v_tg[k] - m->vg[k]) * ks;

        float dry_g = cosf(m->s_vmix * 0.5f * (float)M_PI), wet_g = sinf(m->s_vmix * 0.5f * (float)M_PI);
        float fb_in = sqrtf(1.0f - m->s_fb * m->s_fb);
        float ph_in = sqrtf(1.0f - m->s_phfb * m->s_phfb);
        bool  voices = nv > 0 || m->s_vmix > 1e-4f;
        bool  phaser = stg > 0 && m->s_phmix > 1e-5f;

        float x[2] = { lr[f * 2u], lr[f * 2u + 1u] }, y[2], lo[2] = { 0.0f, 0.0f };
        for (int c = 0; c < 2; ++c) {
            float off = c ? ph_r : 0.0f;
            float s = x[c];
            if (m->low.on) { lo[c] = rata_split_low(&m->low, c, s); s -= lo[c]; }

            /* Delayed voices */
            if (voices) {
                float sum = 0.0f, mean = 0.0f;
                for (int k = 0; k < RATA_MOD_MAX_VOICES; ++k) {
                    if (k >= nv && m->vg[k] < 1e-4f) continue;
                    float o  = v_off[k] + off;
                    if (o >= 1.0f) o -= 1.0f;
                    float l  = rata_lfo_value(&m->lfo, o, 1u + (uint32_t)k);
                    if (drift > 0.0f) l += drift * (rata_lfo_walk(&m->lfo, o, 101u + (uint32_t)k + 16u * (uint32_t)c) - l);
                    float d  = rata_proc_clampf(v_base[k] + depth * l, 2.0f, lim);
                    m->vd[c][k] += (d - m->vd[c][k]) * kd;
                    float r  = rata_dl_read(&m->dl[c], m->vd[c][k]) * m->vg[k];
                    sum  += r * v_pan[c][k];
                    mean += r;
                }
                sum *= v_norm;
                mean *= v_mean;
                if (m->hc_on) {
                    mean = rata_bq_tick(&m->hc, c, mean);
                    sum  = rata_bq_tick(&m->hc_out, c, sum);
                }
                rata_dl_write(&m->dl[c], rata_loop_limit(fb_in * s + m->s_fb * mean, 2.0f));
                s = dry_g * s + wet_g * sum;
            } else {
                rata_dl_write(&m->dl[c], s);
            }

            /* Phaser */
            if (phaser) {
                float l = rata_lfo_value(&m->lfo, off, 31u);
                if (drift > 0.0f) l += drift * (rata_lfo_walk(&m->lfo, off, 131u + (uint32_t)c) - l);
                m->ph_oct[c] += (ph_oct0 + ph_swp * l - m->ph_oct[c]) * kd;
                float oc = rata_proc_clampf(m->ph_oct[c], 4.0f, oct_hi);
                float t  = tanf((float)M_PI * exp2f(oc) / sr);
                float a  = (t - 1.0f) / (t + 1.0f);
                float q  = rata_loop_limit(ph_in * s + m->s_phfb * m->ph_last[c], 2.0f);
                for (int k = 0; k < stg; ++k) {
                    float r = a * q + m->ap_x[c][k] - a * m->ap_y[c][k];
                    m->ap_x[c][k] = q;
                    m->ap_y[c][k] = r;
                    q = r;
                }
                m->ph_last[c] = q;
                s += m->s_phmix * (q - s);
            }

            /* Tremolo */
            if (m->s_trem > 1e-5f) {
                float l = rata_lfo_value(&m->lfo, off, 61u);
                if (drift > 0.0f) l += drift * (rata_lfo_walk(&m->lfo, off, 161u) - l);
                m->tg[c] += (l - m->tg[c]) * kl;
                float g1 = 1.0f - m->s_trem * 0.5f * (1.0f - m->tg[c]);
                if (m->s_harm > 1e-5f) {
                    float l2 = m->tg[c] * (1.0f - 2.0f * m->s_harm);
                    float g2 = 1.0f - m->s_trem * 0.5f * (1.0f - l2);
                    m->hs[c] += k_harm * (s - m->hs[c]);
                    s = g1 * m->hs[c] + g2 * (s - m->hs[c]);
                } else {
                    s *= g1;
                }
            }
            y[c] = s;
        }

        /* Auto-pan */
        if (m->s_panw > 1e-5f) {
            float l = rata_lfo_value(&m->lfo, 0.0f, 91u);
            if (drift > 0.0f) l += drift * (rata_lfo_walk(&m->lfo, 0.0f, 191u) - l);
            m->pan += (l - m->pan) * kl;
            float a = (m->pan * m->s_panw + 1.0f) * 0.25f * (float)M_PI;
            y[0] *= 1.41421356f * cosf(a);
            y[1] *= 1.41421356f * sinf(a);
        }
        rata_lfo_step(&m->lfo, inc);

        float mid = 0.5f * (y[0] + y[1]), side = 0.5f * (y[0] - y[1]) * m->s_width;
        y[0] = mid + side;
        y[1] = mid - side;
        for (int c = 0; c < 2; ++c) {
            float w = (y[c] + lo[c]) * m->s_out;
            lr[f * 2u + (uint32_t)c] = x[c] + m->s_mix * (w - x[c]);
        }
    }

    rata_split_flush(&m->low);
    rata_bq_flush(&m->hc);
    rata_bq_flush(&m->hc_out);
    for (int c = 0; c < 2; ++c) {
        m->ph_last[c] = rata_flush(m->ph_last[c]);
        m->hs[c] = rata_flush(m->hs[c]);
        for (int k = 0; k < MOD_MAX_STAGES; ++k) { m->ap_x[c][k] = rata_flush(m->ap_x[c][k]); m->ap_y[c][k] = rata_flush(m->ap_y[c][k]); }
    }
}
