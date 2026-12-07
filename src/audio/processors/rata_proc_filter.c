/* Filter: resonant filter that moves (table-driven).

   filter   : trapezoidal state-variable filter (stable under any cutoff movement), low-pass to
              band-pass to high-pass in one control, 12 or 24 dB/oct (a first, unresonant section
              of the same type before the resonant one)
   cutoff   : in octaves: Cutoff + oscillator x Movement Depth + playing level x Follow Playing,
              smoothed by Glide
   envelope : level of the louder channel from Starts At (0) to Full After dB above it (1), with
              its own rise and fall, so the sweep depends on how hard a note is played
   retrigger: the oscillator starts over when a note starts (a fast level follower passes twice a
              slow one), so every note gets the same movement: the bubble
   drive    : saturation before the filter, tanh(a x) / a with antiderivative anti-aliasing
   Lows under Keep Lows skip the filter: x = low + (x - low), exact. */

#include "rata_lfo.h"
#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

typedef struct Flt {
    float   sr;
    RataLfo lfo;
    RataSplit low;               /* kept lows */
    float   ic[2][2][2];         /* [channel][section][state] */
    double  dx[2], dF[2];        /* drive: last input and its antiderivative */
    float   pk, env, fast, slow;
    uint32_t pk_hold, retrig_wait;
    float   oct[2];              /* smoothed cutoff, log2 Hz */
    float   s_k, s_morph, s_a, s_out, s_mix;
    bool    s_init;
} Flt;

void* rata_filter_create(uint32_t sr)
{
    Flt* q = (Flt*)calloc(1, sizeof(Flt));
    if (!q) return NULL;
    q->sr = (float)(sr ? sr : 48000u);
    return q;
}

void rata_filter_destroy(void* p) { free(p); }

void rata_filter_reset(void* p)
{
    Flt* q = (Flt*)p;
    if (!q) return;
    rata_split_clear(&q->low);
    rata_lfo_reset(&q->lfo);
    memset(q->ic, 0, sizeof(q->ic));
    memset(q->dx, 0, sizeof(q->dx));
    memset(q->dF, 0, sizeof(q->dF));
    q->pk = q->env = q->fast = q->slow = 0.0f;
    q->pk_hold = q->retrig_wait = 0u;
    q->s_init = false;
}

void rata_filter_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Flt* q = (Flt*)p;
    if (!q || !fx) return;
    rata_split_set(&q->low, fx->val[RATA_FLT_LOW_KEEP], (float)sr);
    rata_lfo_set(&q->lfo, (int)lroundf(fx->val[RATA_FLT_SHAPE]), &fx->curve[RATA_FLT_C_WAVE]);
}

/* ln cosh: antiderivative of tanh, safe for any size */
static inline double lncosh(double x)
{
    double a = fabs(x);
    return a + log1p(exp(-2.0 * a)) - 0.69314718055994531;
}

/* One section; the three outputs weighted by the type */
static inline float svf_tick(float ic[2], float x, float g, float k, float wl, float wb, float wh)
{
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float v3 = x - ic[1];
    float v1 = a1 * ic[0] + a2 * v3;
    float v2 = ic[1] + a2 * ic[0] + a3 * v3;
    ic[0] = rata_loop_limit(2.0f * v1 - ic[0], 4.0f);
    ic[1] = rata_loop_limit(2.0f * v2 - ic[1], 4.0f);
    return wl * v2 + wb * v1 + wh * (x - k * v1 - v2);
}

void rata_filter_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Flt* q = (Flt*)p;
    if (!q || !fx) return;
    const float* v = fx->val;
    const float sr = q->sr;

    float inc   = rata_lfo_inc(v[RATA_FLT_SYNC] >= 0.5f, v[RATA_FLT_RATE], v[RATA_FLT_BPM], (int)lroundf(v[RATA_FLT_DIV]), sr);
    float ph_r  = rata_proc_clampf(v[RATA_FLT_PHASE], 0.0f, 180.0f) / 360.0f;
    float lfo_d = rata_proc_clampf(v[RATA_FLT_LFO], -8.0f, 8.0f);
    float env_d = rata_proc_clampf(v[RATA_FLT_ENV], -8.0f, 8.0f);
    float e_thr = v[RATA_FLT_ENV_THRESH];
    float e_spn = 1.0f / rata_proc_clampf(v[RATA_FLT_ENV_SPAN], 1.0f, 96.0f);
    float k_ea  = rata_coef_ms(rata_proc_clampf(v[RATA_FLT_ENV_ATT], 0.05f, 2000.0f), sr);
    float k_er  = rata_coef_ms(rata_proc_clampf(v[RATA_FLT_ENV_REL], 1.0f, 10000.0f), sr);
    float k_gl  = rata_coef_ms(rata_proc_clampf(v[RATA_FLT_GLIDE], 0.0f, 2000.0f) + 0.3f, sr);
    bool  trig  = v[RATA_FLT_RETRIG] >= 0.5f;
    bool  steep = v[RATA_FLT_SLOPE] >= 0.5f;
    float oct0  = log2f(rata_proc_clampf(v[RATA_FLT_CUTOFF], 20.0f, 20000.0f));
    float oct_lo = log2f(20.0f), oct_hi = log2f(sr * 0.45f);

    /* Resonance is logarithmic in the damping: Q 0.5 .. 25 */
    float t_k   = 2.0f * powf(0.02f, rata_proc_clampf(v[RATA_FLT_RES] * 0.01f, 0.0f, 1.0f));
    float t_m   = rata_proc_clampf(v[RATA_FLT_MORPH] * 0.01f, 0.0f, 1.0f);
    float t_a   = rata_db_to_lin(rata_proc_clampf(v[RATA_FLT_DRIVE], 0.0f, 48.0f)) - 1.0f;
    float t_out = rata_db_to_lin(v[RATA_FLT_OUTPUT]);
    float t_mix = rata_proc_clampf(v[RATA_FLT_MIX] * 0.01f, 0.0f, 1.0f);
    if (!q->s_init) {
        q->s_k = t_k; q->s_morph = t_m; q->s_a = t_a; q->s_out = t_out; q->s_mix = t_mix;
        q->oct[0] = q->oct[1] = oct0;
        q->s_init = true;
    }
    const float ks = rata_coef_ms(20.0f, sr);
    const float k_pk = rata_coef_ms(10.0f, sr), k_f = rata_coef_ms(1.0f, sr), k_fr = rata_coef_ms(25.0f, sr), k_s = rata_coef_ms(40.0f, sr);
    const uint32_t pk_hold_n = (uint32_t)(0.015f * sr), wait_n = (uint32_t)(0.060f * sr);
    const float trig_lv = rata_db_to_lin(e_thr);

    for (uint32_t f = 0; f < n; ++f) {
        float x[2] = { lr[f * 2u], lr[f * 2u + 1u] };
        q->s_k     += (t_k - q->s_k) * ks;
        q->s_morph += (t_m - q->s_morph) * ks;
        q->s_a     += (t_a - q->s_a) * ks;
        q->s_out   += (t_out - q->s_out) * ks;
        q->s_mix   += (t_mix - q->s_mix) * ks;

        /* Playing level */
        float a = fmaxf(fabsf(x[0]), fabsf(x[1]));
        if (a >= q->pk)           { q->pk = a; q->pk_hold = pk_hold_n; }
        else if (q->pk_hold > 0u) --q->pk_hold;
        else                      q->pk += k_pk * (a - q->pk);
        float e = rata_proc_clampf((rata_lin_to_db(q->pk + 1e-9f) - e_thr) * e_spn, 0.0f, 1.0f);
        q->env += (e - q->env) * (e > q->env ? k_ea : k_er);

        /* A note starts */
        q->fast += (q->pk - q->fast) * (q->pk > q->fast ? k_f : k_fr);
        if (q->retrig_wait > 0u) --q->retrig_wait;
        if (trig && q->retrig_wait == 0u && q->fast > trig_lv && q->fast > 1.6f * q->slow) {
            rata_lfo_reset(&q->lfo);
            q->retrig_wait = wait_n;
            q->slow = q->fast;
        }
        q->slow += (q->fast - q->slow) * k_s;

        float m  = q->s_morph;
        float wl = fmaxf(0.0f, 1.0f - 2.0f * m), wh = fmaxf(0.0f, 2.0f * m - 1.0f), wb = 1.0f - wl - wh;
        float k  = q->s_k;
        /* The resonance peak rises by 1/k: part of it is taken from the level */
        float comp = powf(0.5f * k, 0.35f) * q->s_out;
        float mk   = powf(1.0f + q->s_a, 0.6f);

        for (int c = 0; c < 2; ++c) {
            float l  = rata_lfo_value(&q->lfo, c ? ph_r : 0.0f, 7u);
            float oc = rata_proc_clampf(oct0 + lfo_d * l + env_d * q->env, oct_lo, oct_hi);
            q->oct[c] += (oc - q->oct[c]) * k_gl;
            float g  = tanf((float)M_PI * exp2f(q->oct[c]) / sr);

            float s = x[c], lo = 0.0f;
            if (q->low.on) { lo = rata_split_low(&q->low, c, s); s -= lo; }
            if (q->s_a > 1e-3f) {
                double ax = (double)(q->s_a * s), F = lncosh(ax), d = ax - q->dx[c];
                double y  = (fabs(d) > 1e-5) ? (F - q->dF[c]) / d : tanh(0.5 * (ax + q->dx[c]));
                q->dx[c] = ax;
                q->dF[c] = F;
                s = (float)y / q->s_a * mk;
            } else {
                q->dx[c] = q->dF[c] = 0.0;   /* a later drive starts from silence, not from an old sample */
            }
            if (steep) s = svf_tick(q->ic[c][0], s, g, 1.4142f, wl, wb * 1.4142f, wh);
            s = svf_tick(q->ic[c][1], s, g, k, wl, wb, wh) * comp;
            s += lo * q->s_out;
            lr[f * 2u + (uint32_t)c] = x[c] + q->s_mix * (s - x[c]);
        }
        rata_lfo_step(&q->lfo, inc);
    }
    rata_split_flush(&q->low);
    q->pk = rata_flush(q->pk); q->env = rata_flush(q->env); q->fast = rata_flush(q->fast); q->slow = rata_flush(q->slow);
    for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) for (int i = 0; i < 2; ++i) q->ic[c][s][i] = rata_flush(q->ic[c][s][i]);
}
