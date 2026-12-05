#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize")
#endif

#include "audio/rata_pitch.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define NB            112
#define NM            7
#define CTRL_HOP      8
#define CTRL_MASK     (CTRL_HOP - 1)
#define INV_CTRL_HOP  (1.0f / (float)CTRL_HOP)

static inline float fast_atan2f(float y, float x) {
    float ax = fabsf(x), ay = fabsf(y);
    float mn = (ax < ay) ? ax : ay;
    float mx = (ax > ay) ? ax : ay;
    float a = mn / (mx + 1e-24f);
    float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0.0f) r = 3.14159274f - r;
    return (y < 0.0f) ? -r : r;
}

static inline void fast_sincosf(float x, float* s_out, float* c_out) {
    const float inv_2pi = 0.159154943f;
    const float two_pi  = 6.283185307f;
    float k = floorf(x * inv_2pi + 0.5f);
    x -= k * two_pi;
    float c_sign = 1.0f;
    if (x > 1.57079632f)       { x =  3.14159265f - x; c_sign = -1.0f; }
    else if (x < -1.57079632f) { x = -3.14159265f - x; c_sign = -1.0f; }
    float x2 = x * x;
    *s_out = x * (1.0f - x2 * (0.16666667f - x2 * (0.00833333f - x2 * 0.00019841f)));
    *c_out = c_sign * (1.0f - x2 * (0.5f - x2 * (0.04166667f - x2 * 0.00138889f)));
}

static inline void unit_csqrt(float uz, float vz, float* cr_out, float* ci_out) {
    if (uz >= 0.0f) {
        float cr = sqrtf(0.5f * (1.0f + (uz < 1.0f ? uz : 1.0f)));
        *cr_out = cr;
        *ci_out = vz / (2.0f * cr);
    } else {
        float aci = sqrtf(0.5f * (1.0f - (uz > -1.0f ? uz : -1.0f)));
        float ci = (vz >= 0.0f) ? aci : -aci;
        *cr_out = vz / (2.0f * ci);
        *ci_out = ci;
    }
}

struct RataPitch {
    float    sr;
    float    semitones;
    float    snap_semitone;
    float    dry_mix;
    float    alpha_mix;

    float    fc[NB], Q[NB], k[NB], g[NB], a1[NB], a2[NB], a3[NB];
    int      stages[NB];
    int      split_2_3_all;
    float    norm_gain[NB];
    int      b_oct[NB];

    float    c1_0[NB], c2_0[NB];
    float    c1_1[NB], c2_1[NB];
    float    c1_2[NB], c2_2[NB];

    float    prev_bp[NB], prev_lp[NB];
    float    acc_r2[NB], acc_dbp2[NB], acc_slp2[NB];

    float    env_dbp2[NB], env_slp2[NB];
    float    fast_R[NB], mean_R[NB], mean_R2[NB];

    float    cur_vs[NB],   step_vs[NB];
    float    cur_dcr[NB],  step_dcr[NB];
    float    cur_dci[NB],  step_dci[NB];
    float    cur_gain[NB], step_gain[NB];
    float    beat_gamma[NB];
    uint8_t  active[NB];
    uint8_t  peak[NB];      /* band whose oscillator this band is phase-locked to */

    float    sq1_r[NB], sq1_i[NB];
    float    sq2_r[NB], sq2_i[NB];
    float    prev_u[NB], prev_v[NB];
    float    osc_r[NB], osc_i[NB];

    float    m_a1[NM], m_a2[NM], m_a3[NM], m_k[NM];
    float    m_c1[NM], m_c2[NM], m_acc2[NM];
    float    m_fast[NM], m_res[NM], m_gmute[NM];

    float    alpha_freq_c, alpha_fastR_c, alpha_beat_c, alpha_fastM_c, alpha_mute_c;
    float    dc_x1, dc_y1, dc_r;
    uint32_t samp_cnt;
};

static void op_init_bank(RataPitch* st) {
    float sr = st->sr;
    const float f_min = 26.5f;
    float f_max = 0.42f * sr;
    if (f_max > 14200.0f) f_max = 14200.0f;
    if (f_max < 4000.0f)  f_max = 4000.0f;

    float log_step = powf(f_max / f_min, 1.0f / (float)(NB - 1));
    float density  = (float)(NB - 1) / logf(f_max / f_min);

    st->split_2_3_all = 0;
    for (int b = 0; b < NB; ++b) {
        float fc = f_min * powf(log_step, (float)b);
        int stg = (fc < 155.0f) ? 2 : 3;
        if (stg == 2) st->split_2_3_all = b + 1;

        float qt;
        if (fc < 155.0f) {
            qt = 6.6f + 3.1f * (fc - f_min) / (155.0f - f_min);
        } else {
            float th = logf(fc / 155.0f) / logf(2100.0f / 155.0f);
            if (th > 1.0f) th = 1.0f;
            qt = 10.2f + 2.4f * th;
        }
        float bw = fc / qt;
        if (bw < 16.5f) bw = 16.5f;
        float Q = fc / bw;
        if (Q < 2.0f) Q = 2.0f;

        float k  = 1.0f / Q;
        float g  = tanf((float)M_PI * fc / sr);
        float a1 = 1.0f / (1.0f + g * (g + k));

        st->fc[b]     = fc;
        st->Q[b]      = Q;
        st->k[b]      = k;
        st->g[b]      = g;
        st->a1[b]     = a1;
        st->a2[b]     = g * a1;
        st->a3[b]     = g * g * a1;
        st->stages[b] = stg;
        st->norm_gain[b] = (stg == 3 ? 1.56f : 1.18f) * (Q / density) * 1.04f;
    }

    const float gfcs[NM] = { 55.0f, 110.0f, 220.0f, 440.0f, 880.0f, 1760.0f, 4200.0f };
    for (int o = 0; o < NM; ++o) {
        float mfc = gfcs[o];
        if (mfc > 0.40f * sr) mfc = 0.40f * sr;
        float g  = tanf((float)M_PI * mfc / sr);
        float k  = 1.35f;
        float a1 = 1.0f / (1.0f + g * (g + k));
        st->m_k[o]  = k;
        st->m_a1[o] = a1;
        st->m_a2[o] = g * a1;
        st->m_a3[o] = g * g * a1;
    }

    for (int b = 0; b < NB; ++b) {
        int bo = 0;
        float bd = 1e9f;
        for (int o = 0; o < NM; ++o) {
            float d = fabsf(logf(st->fc[b] / gfcs[o]));
            if (d < bd) { bd = d; bo = o; }
        }
        st->b_oct[b] = bo;
    }

    float sr_c = sr / (float)CTRL_HOP;
    st->alpha_freq_c  = 1.0f - expf(-2.0f * (float)M_PI * 22.0f  / sr_c);
    st->alpha_fastR_c = 1.0f - expf(-2.0f * (float)M_PI * 135.0f / sr_c);
    st->alpha_beat_c  = 1.0f - expf(-2.0f * (float)M_PI * 14.0f  / sr_c);
    st->alpha_fastM_c = 1.0f - expf(-2.0f * (float)M_PI * 165.0f / sr_c);
    st->alpha_mute_c  = 1.0f - expf(-2.0f * (float)M_PI * 85.0f  / sr_c);
    st->alpha_mix     = 1.0f - expf(-2.0f * (float)M_PI * 120.0f / sr);
    st->dc_r          = expf(-2.0f * (float)M_PI * 15.0f / sr);
}

void rata_pitch_reset(RataPitch* st) {
    if (!st) return;

    memset(st->c1_0, 0, sizeof(st->c1_0)); memset(st->c2_0, 0, sizeof(st->c2_0));
    memset(st->c1_1, 0, sizeof(st->c1_1)); memset(st->c2_1, 0, sizeof(st->c2_1));
    memset(st->c1_2, 0, sizeof(st->c1_2)); memset(st->c2_2, 0, sizeof(st->c2_2));

    memset(st->prev_bp, 0, sizeof(st->prev_bp));
    memset(st->prev_lp, 0, sizeof(st->prev_lp));
    memset(st->acc_r2,   0, sizeof(st->acc_r2));
    memset(st->acc_dbp2, 0, sizeof(st->acc_dbp2));
    memset(st->acc_slp2, 0, sizeof(st->acc_slp2));

    memset(st->fast_R,   0, sizeof(st->fast_R));
    memset(st->mean_R,   0, sizeof(st->mean_R));
    memset(st->mean_R2,  0, sizeof(st->mean_R2));

    memset(st->step_vs,   0, sizeof(st->step_vs));
    memset(st->step_dcr,  0, sizeof(st->step_dcr));
    memset(st->step_dci,  0, sizeof(st->step_dci));
    memset(st->cur_dci,   0, sizeof(st->cur_dci));
    memset(st->cur_gain,  0, sizeof(st->cur_gain));
    memset(st->step_gain, 0, sizeof(st->step_gain));
    memset(st->beat_gamma,0, sizeof(st->beat_gamma));
    memset(st->active,    0, sizeof(st->active));

    memset(st->sq1_i,  0, sizeof(st->sq1_i));
    memset(st->sq2_i,  0, sizeof(st->sq2_i));
    memset(st->prev_v, 0, sizeof(st->prev_v));
    memset(st->osc_i,  0, sizeof(st->osc_i));

    for (int b = 0; b < NB; ++b) {
        st->peak[b]     = (uint8_t)b;
        st->env_dbp2[b] = 1e-22f;
        st->env_slp2[b] = 1e-22f;
        st->cur_vs[b]   = 1.0f;
        st->cur_dcr[b]  = 1.0f;
        st->sq1_r[b]    = 1.0f;
        st->sq2_r[b]    = 1.0f;
        st->prev_u[b]   = 1.0f;
        st->osc_r[b]    = 1.0f;
    }

    memset(st->m_c1,   0, sizeof(st->m_c1));
    memset(st->m_c2,   0, sizeof(st->m_c2));
    memset(st->m_acc2, 0, sizeof(st->m_acc2));
    memset(st->m_fast, 0, sizeof(st->m_fast));
    memset(st->m_res,  0, sizeof(st->m_res));
    for (int o = 0; o < NM; ++o) st->m_gmute[o] = 1.0f;

    st->dc_x1    = 0.0f;
    st->dc_y1    = 0.0f;
    st->samp_cnt = 0;
    st->dry_mix  = (fabsf(st->semitones) < 0.001f) ? 1.0f : 0.0f;
}

RataPitch* rata_pitch_create(uint32_t sample_rate) {
    RataPitch* st = (RataPitch*)calloc(1, sizeof(RataPitch));
    if (!st) return NULL;
    st->sr            = (sample_rate > 0) ? (float)sample_rate : 48000.0f;
    st->semitones     = 0.0f;
    st->snap_semitone = 0.0f;
    op_init_bank(st);
    rata_pitch_reset(st);
    return st;
}

void rata_pitch_destroy(RataPitch* p) {
    free(p);
}

void rata_pitch_set_params(RataPitch* p, float semitones, bool snap_semitone) {
    if (!p || !isfinite(semitones)) return;
    p->semitones     = semitones;
    p->snap_semitone = snap_semitone ? 1.0f : 0.0f;
}

void rata_pitch_process(RataPitch* st, const float* in, float* out, uint32_t num_frames) {
    if (!st || !in || !out) return;

    float pitch_st = st->semitones;
    if (st->snap_semitone >= 0.5f) {
        float nearest = roundf(pitch_st);
        if (fabsf(pitch_st - nearest) < 0.35f) pitch_st = nearest;
    }

    bool is_zero_pitch = (fabsf(pitch_st) < 0.001f);

    if (is_zero_pitch && st->dry_mix > 0.9995f) {
        st->dry_mix = 1.0f;
        int sp2 = st->split_2_3_all;
        for (uint32_t i = 0; i < num_frames; ++i) {
            float x_dry = in[i];
            float in_s  = x_dry + 1e-24f;
            out[i] = x_dry;

            for (int o = 0; o < NM; ++o) {
                float v3 = in_s - st->m_c2[o];
                float v1 = st->m_a1[o] * st->m_c1[o] + st->m_a2[o] * v3;
                float v2 = st->m_c2[o] + st->m_a2[o] * st->m_c1[o] + st->m_a3[o] * v3;
                st->m_c1[o] = 2.0f * v1 - st->m_c1[o];
                st->m_c2[o] = 2.0f * v2 - st->m_c2[o];
            }

            for (int b = 0; b < sp2; ++b) {
                float a1 = st->a1[b], a2 = st->a2[b], a3 = st->a3[b], kb = st->k[b];
                float v3 = in_s - st->c2_0[b];
                float v1 = a1 * st->c1_0[b] + a2 * v3;
                float v2 = st->c2_0[b] + a2 * st->c1_0[b] + a3 * v3;
                st->c1_0[b] = 2.0f * v1 - st->c1_0[b];
                st->c2_0[b] = 2.0f * v2 - st->c2_0[b];

                float s1 = kb * v1;
                float w3 = s1 - st->c2_1[b];
                float w1 = a1 * st->c1_1[b] + a2 * w3;
                float w2 = st->c2_1[b] + a2 * st->c1_1[b] + a3 * w3;
                st->c1_1[b] = 2.0f * w1 - st->c1_1[b];
                st->c2_1[b] = 2.0f * w2 - st->c2_1[b];
                st->prev_bp[b] = kb * w1;
                st->prev_lp[b] = kb * w2;
            }
            for (int b = sp2; b < NB; ++b) {
                float a1 = st->a1[b], a2 = st->a2[b], a3 = st->a3[b], kb = st->k[b];
                float v3 = in_s - st->c2_0[b];
                float v1 = a1 * st->c1_0[b] + a2 * v3;
                float v2 = st->c2_0[b] + a2 * st->c1_0[b] + a3 * v3;
                st->c1_0[b] = 2.0f * v1 - st->c1_0[b];
                st->c2_0[b] = 2.0f * v2 - st->c2_0[b];

                float s1 = kb * v1;
                float w3 = s1 - st->c2_1[b];
                float w1 = a1 * st->c1_1[b] + a2 * w3;
                float w2 = st->c2_1[b] + a2 * st->c1_1[b] + a3 * w3;
                st->c1_1[b] = 2.0f * w1 - st->c1_1[b];
                st->c2_1[b] = 2.0f * w2 - st->c2_1[b];

                float s2 = kb * w1;
                float u3 = s2 - st->c2_2[b];
                float u1 = a1 * st->c1_2[b] + a2 * u3;
                float u2 = st->c2_2[b] + a2 * st->c1_2[b] + a3 * u3;
                st->c1_2[b] = 2.0f * u1 - st->c1_2[b];
                st->c2_2[b] = 2.0f * u2 - st->c2_2[b];
                st->prev_bp[b] = kb * u1;
                st->prev_lp[b] = kb * u2;
            }
        }
        return;
    }

    float ratio = powf(2.0f, pitch_st / 12.0f);
    int mode = 0;
    if      (fabsf(pitch_st - (-12.0f)) < 1e-3f) mode = -1;
    else if (fabsf(pitch_st - (-24.0f)) < 1e-3f) mode = -2;
    else if (fabsf(pitch_st -   12.0f ) < 1e-3f) mode =  1;
    else if (fabsf(pitch_st -   24.0f ) < 1e-3f) mode =  2;

    float dd_blend = (ratio > 1.0f) ? ((ratio - 1.0f) < 1.0f ? (ratio - 1.0f) : 1.0f) : 0.0f;
    /* Keep gain continuous across ratio = 1.0 so Auto-Tune vibrato crossing 0st has no 1dB step click */
    float level_trim = (ratio < 1.0f) ? (0.92f + 0.16f * (1.0f - ratio)) : 0.92f;
    float target_dry = is_zero_pitch ? 1.0f : 0.0f;

    uint8_t in_range[NB];
    int b_end = 0;
    for (int b = 0; b < NB; ++b) {
        float ft = st->fc[b] * ratio;
        in_range[b] = (ft >= 14.0f && ft <= 0.46f * st->sr) ? 1 : 0;
        if (in_range[b]) b_end = b + 1;
    }
    for (int b = b_end; b < NB; ++b) {
        st->active[b]    = 0;
        st->cur_gain[b]  = 0.0f;
        st->step_gain[b] = 0.0f;
    }
    int split_2_3 = (st->split_2_3_all < b_end) ? st->split_2_3_all : b_end;

    float bp_cur[NB], lp_cur[NB];

    for (uint32_t i = 0; i < num_frames; ++i) {
        float x_dry = in[i];
        float in_s  = x_dry + 1e-24f;

        for (int o = 0; o < NM; ++o) {
            float v3 = in_s - st->m_c2[o];
            float v1 = st->m_a1[o] * st->m_c1[o] + st->m_a2[o] * v3;
            float v2 = st->m_c2[o] + st->m_a2[o] * st->m_c1[o] + st->m_a3[o] * v3;
            st->m_c1[o] = 2.0f * v1 - st->m_c1[o];
            st->m_c2[o] = 2.0f * v2 - st->m_c2[o];
            float bp = st->m_k[o] * v1, lp = st->m_k[o] * v2;
            st->m_acc2[o] += bp * bp + lp * lp;
        }

        for (int b = 0; b < split_2_3; ++b) {
            float a1 = st->a1[b], a2 = st->a2[b], a3 = st->a3[b], kb = st->k[b], gb = st->g[b];
            float v3 = in_s - st->c2_0[b];
            float v1 = a1 * st->c1_0[b] + a2 * v3;
            float v2 = st->c2_0[b] + a2 * st->c1_0[b] + a3 * v3;
            st->c1_0[b] = 2.0f * v1 - st->c1_0[b];
            st->c2_0[b] = 2.0f * v2 - st->c2_0[b];

            float s1 = kb * v1;
            float w3 = s1 - st->c2_1[b];
            float w1 = a1 * st->c1_1[b] + a2 * w3;
            float w2 = st->c2_1[b] + a2 * st->c1_1[b] + a3 * w3;
            st->c1_1[b] = 2.0f * w1 - st->c1_1[b];
            st->c2_1[b] = 2.0f * w2 - st->c2_1[b];

            float bp = kb * w1, lp = kb * w2;
            float dbp = bp - st->prev_bp[b];
            float slp = gb * (lp + st->prev_lp[b]);
            st->prev_bp[b] = bp; st->prev_lp[b] = lp;
            st->acc_r2[b]   += bp * bp + lp * lp;
            st->acc_dbp2[b] += dbp * dbp;
            st->acc_slp2[b] += slp * slp;
            bp_cur[b] = bp; lp_cur[b] = lp;
        }
        for (int b = split_2_3; b < b_end; ++b) {
            float a1 = st->a1[b], a2 = st->a2[b], a3 = st->a3[b], kb = st->k[b], gb = st->g[b];
            float v3 = in_s - st->c2_0[b];
            float v1 = a1 * st->c1_0[b] + a2 * v3;
            float v2 = st->c2_0[b] + a2 * st->c1_0[b] + a3 * v3;
            st->c1_0[b] = 2.0f * v1 - st->c1_0[b];
            st->c2_0[b] = 2.0f * v2 - st->c2_0[b];

            float s1 = kb * v1;
            float w3 = s1 - st->c2_1[b];
            float w1 = a1 * st->c1_1[b] + a2 * w3;
            float w2 = st->c2_1[b] + a2 * st->c1_1[b] + a3 * w3;
            st->c1_1[b] = 2.0f * w1 - st->c1_1[b];
            st->c2_1[b] = 2.0f * w2 - st->c2_1[b];

            float s2 = kb * w1;
            float u3 = s2 - st->c2_2[b];
            float u1 = a1 * st->c1_2[b] + a2 * u3;
            float u2 = st->c2_2[b] + a2 * st->c1_2[b] + a3 * u3;
            st->c1_2[b] = 2.0f * u1 - st->c1_2[b];
            st->c2_2[b] = 2.0f * u2 - st->c2_2[b];

            float bp = kb * u1, lp = kb * u2;
            float dbp = bp - st->prev_bp[b];
            float slp = gb * (lp + st->prev_lp[b]);
            st->prev_bp[b] = bp; st->prev_lp[b] = lp;
            st->acc_r2[b]   += bp * bp + lp * lp;
            st->acc_dbp2[b] += dbp * dbp;
            st->acc_slp2[b] += slp * slp;
            bp_cur[b] = bp; lp_cur[b] = lp;
        }

        if ((st->samp_cnt & CTRL_MASK) == (CTRL_HOP - 1)) {
            float oct_r2[NM] = { 0 };
            for (int o = 0; o < NM; ++o) {
                float fe = sqrtf(st->m_acc2[o] * INV_CTRL_HOP);
                st->m_acc2[o] = 0.0f;
                st->m_fast[o] += st->alpha_fastM_c * (fe - st->m_fast[o]);
            }

            float global_peak_out = 1e-12f;

            for (int b = 0; b < b_end; ++b) {
                float r2_blk   = st->acc_r2[b]   * INV_CTRL_HOP;
                float dbp2_blk = st->acc_dbp2[b] * INV_CTRL_HOP;
                float slp2_blk = st->acc_slp2[b] * INV_CTRL_HOP;
                st->acc_r2[b] = 0.0f; st->acc_dbp2[b] = 0.0f; st->acc_slp2[b] = 0.0f;

                float rawR = sqrtf(r2_blk);
                st->fast_R[b]  += st->alpha_fastR_c * (rawR - st->fast_R[b]);
                st->mean_R[b]  += st->alpha_beat_c  * (rawR - st->mean_R[b]);
                st->mean_R2[b] += st->alpha_beat_c  * (r2_blk - st->mean_R2[b]);

                float rms_slow = sqrtf(st->mean_R2[b] + 1e-30f);
                float bg = rawR / (rms_slow + 1e-20f);
                if (bg > 1.0f) bg = 1.0f;
                float af = st->alpha_freq_c * bg * bg;

                st->env_dbp2[b] += af * (dbp2_blk - st->env_dbp2[b]);
                st->env_slp2[b] += af * (slp2_blk - st->env_slp2[b]);

                float vs = sqrtf(sqrtf((st->env_dbp2[b] + 1e-32f) / (st->env_slp2[b] + 1e-32f)));
                if (vs < 0.72f) vs = 0.72f;
                if (vs > 1.38f) vs = 1.38f;
                st->step_vs[b] = (vs - st->cur_vs[b]) * INV_CTRL_HOP;

                float t_cr = 1.0f, t_ci = 0.0f;
                if (dd_blend > 0.0f) {
                    float delta = dd_blend * st->Q[b] * (vs - 1.0f / vs);
                    if (delta < -1.25f) delta = -1.25f;
                    if (delta >  1.25f) delta =  1.25f;
                    float inv = 1.0f / sqrtf(1.0f + delta * delta);
                    float c1 = inv, s1 = delta * inv;
                    t_cr = c1 * c1 - s1 * s1;
                    t_ci = 2.0f * c1 * s1;
                    if (st->stages[b] == 3) {
                        float nr = t_cr * c1 - t_ci * s1;
                        float ni = t_cr * s1 + t_ci * c1;
                        t_cr = nr; t_ci = ni;
                    }
                }
                st->step_dcr[b] = (t_cr - st->cur_dcr[b]) * INV_CTRL_HOP;
                st->step_dci[b] = (t_ci - st->cur_dci[b]) * INV_CTRL_HOP;

                float ratio_m2 = (st->mean_R[b] * st->mean_R[b]) / (st->mean_R2[b] + 1e-30f);
                float g_beat = (1.0f - ratio_m2) / 0.1894f;
                if (g_beat < 0.0f) g_beat = 0.0f;
                if (g_beat > 1.0f) g_beat = 1.0f;
                st->beat_gamma[b] = g_beat;

                float rn = rawR * st->norm_gain[b];
                oct_r2[st->b_oct[b]] += rn * rn;
                if (rn > global_peak_out) global_peak_out = rn;
            }

            for (int o = 0; o < NM; ++o) {
                st->m_res[o] += st->alpha_fastM_c * (sqrtf(oct_r2[o]) - st->m_res[o]);
                float tg = (st->m_fast[o] * 2.8f + 1e-12f) / (st->m_res[o] + 1e-12f);
                if (tg > 1.0f) tg = 1.0f;
                st->m_gmute[o] += st->alpha_mute_c * (tg - st->m_gmute[o]);
            }

            const float tau4 = 0.42f * 0.42f * 0.42f * 0.42f;
            float act_thresh = global_peak_out * 0.0002f;
            if (act_thresh < 1e-9f) act_thresh = 1e-9f;

            for (int b = 0; b < b_end; ++b) {
                if (!in_range[b]) {
                    st->active[b] = 0;
                    st->cur_gain[b] = 0.0f;
                    st->step_gain[b] = 0.0f;
                    continue;
                }
                float sm = st->fast_R[b];
                float ceil_r = sm;
                float dec = 1.0f;
                for (int d = 1; d <= 7; ++d) {
                    dec *= 0.74f;
                    if (b - d >= 0 && st->fast_R[b - d] * dec > ceil_r) ceil_r = st->fast_R[b - d] * dec;
                    if (b + d < b_end && st->fast_R[b + d] * dec > ceil_r) ceil_r = st->fast_R[b + d] * dec;
                }
                float rho = (sm + 1e-20f) / (ceil_r + 1e-20f);
                float r2 = rho * rho, r4 = r2 * r2;
                float w_mask = r4 / (r4 + tau4);
                float target_gain = st->norm_gain[b] * level_trim * w_mask * st->m_gmute[st->b_oct[b]];

                if (sm * target_gain < act_thresh) {
                    target_gain = 0.0f;
                    if (st->cur_gain[b] < 1e-7f) {
                        st->active[b] = 0;
                        st->cur_gain[b] = 0.0f;
                        st->step_gain[b] = 0.0f;
                        continue;
                    }
                }
                st->active[b] = 1;
                st->step_gain[b] = (target_gain - st->cur_gain[b]) * INV_CTRL_HOP;
            }

            /* Peak phase locking. A partial lying between two band centres is picked up
             * by both bands; with free-running oscillators their outputs drift out of
             * phase and cancel, so the response was a comb with -15..-21 dB notches
             * between bands (e.g. 220/262/311/370/440 Hz at +0.5 st). For voices above
             * ~250 Hz this randomly erased the fundamental (h1/h2 from 0.06 to 6.6),
             * heard as thin, squeaky Auto-Tune. A band now emits in phase with its
             * neighbouring spectral peak when that peak is clearly resolved; flat
             * response within ~1 dB, and lower inharmonic energy than before. */
            for (int b = 0; b < b_end; ++b) {
                int p = b;
                if (b - 1 >= 0    && st->fast_R[b - 1] > st->fast_R[p]) p = b - 1;
                if (b + 1 < b_end && st->fast_R[b + 1] > st->fast_R[p]) p = b + 1;
                if (p != b) {
                    /* Only lock to a resolved partial (>= 5x the valley 3 bands away). Where
                     * harmonics are denser than the bands (low voices, upper bands) locking
                     * would smear neighbouring partials together, so bands stay free. */
                    int q0 = (p - 3 < 0) ? 0 : p - 3;
                    int q1 = (p + 3 >= b_end) ? b_end - 1 : p + 3;
                    float vmin = (st->fast_R[q0] < st->fast_R[q1]) ? st->fast_R[q0] : st->fast_R[q1];
                    if (st->fast_R[p] < 5.0f * vmin + 1e-20f) p = b;
                }
                st->peak[b] = (uint8_t)p;
            }
        }
        st->samp_cnt++;

        float acc = 0.0f;
        float l_amp[NB];
        uint8_t l_ok[NB];
        for (int b = 0; b < b_end; ++b) {
            l_ok[b] = 0;
            float vs  = st->cur_vs[b]  + st->step_vs[b];
            float dcr = st->cur_dcr[b] + st->step_dcr[b];
            float dci = st->cur_dci[b] + st->step_dci[b];
            st->cur_vs[b] = vs; st->cur_dcr[b] = dcr; st->cur_dci[b] = dci;

            if (!st->active[b]) continue;
            float g_cur = st->cur_gain[b] + st->step_gain[b];
            st->cur_gain[b] = g_cur;

            float u = bp_cur[b];
            float v = lp_cur[b] * vs;
            float R2 = u * u + v * v;
            if (R2 < 1e-26f) continue;
            float R = sqrtf(R2);
            float invR = 1.0f / R;
            float uz0 = u * invR, vz0 = v * invR;

            float uz, vz;
            if (dd_blend > 0.0f) {
                uz = uz0 * dcr - vz0 * dci;
                vz = uz0 * dci + vz0 * dcr;
                float nm_d = 1.5f - 0.5f * (uz * uz + vz * vz);
                uz *= nm_d; vz *= nm_d;
            } else {
                uz = uz0; vz = vz0;
            }

            float out_u;
            float env_amp = R;

            if (mode == -1) {
                float cr, ci;
                unit_csqrt(uz, vz, &cr, &ci);
                if (cr * st->sq1_r[b] + ci * st->sq1_i[b] < 0.0f) { cr = -cr; ci = -ci; }
                st->sq1_r[b] = cr; st->sq1_i[b] = ci;
                st->osc_r[b] = cr; st->osc_i[b] = ci;
                out_u = cr;
            } else if (mode == -2) {
                float cr, ci, qr, qi;
                unit_csqrt(uz, vz, &cr, &ci);
                if (cr * st->sq1_r[b] + ci * st->sq1_i[b] < 0.0f) { cr = -cr; ci = -ci; }
                st->sq1_r[b] = cr; st->sq1_i[b] = ci;
                unit_csqrt(cr, ci, &qr, &qi);
                if (qr * st->sq2_r[b] + qi * st->sq2_i[b] < 0.0f) { qr = -qr; qi = -qi; }
                st->sq2_r[b] = qr; st->sq2_i[b] = qi;
                st->osc_r[b] = qr; st->osc_i[b] = qi;
                out_u = qr;
            } else if (mode == 1) {
                float dr = uz * uz - vz * vz;
                float di = 2.0f * uz * vz;
                st->osc_r[b] = dr; st->osc_i[b] = di;
                out_u = dr;
                float gm = st->beat_gamma[b];
                if (gm > 0.02f) {
                    float rms_s = sqrtf(st->mean_R2[b] + 1e-28f);
                    float signed_env = 1.41421356f * (R2 - st->mean_R2[b]) / (rms_s + 1e-20f);
                    if (signed_env >  2.5f * R) signed_env =  2.5f * R;
                    if (signed_env < -2.5f * R) signed_env = -2.5f * R;
                    env_amp = (1.0f - gm) * R + gm * signed_env;
                }
            } else if (mode == 2) {
                float dr = uz * uz - vz * vz, di = 2.0f * uz * vz;
                float qr = dr * dr - di * di, qi = 2.0f * dr * di;
                st->osc_r[b] = qr; st->osc_i[b] = qi;
                out_u = qr;
            } else {
                /* General ratio: only spectral-peak bands run a free oscillator here;
                 * the bands around a peak are phase-locked to it in the pass below. */
                if (st->peak[b] == (uint8_t)b || !st->active[st->peak[b]]) {
                    float dcos = uz * st->prev_u[b] + vz * st->prev_v[b];
                    float dsin = vz * st->prev_u[b] - uz * st->prev_v[b];
                    float sphi = fast_atan2f(dsin, dcos) * ratio;
                    float rs, rc;
                    fast_sincosf(sphi, &rs, &rc);
                    float nr = st->osc_r[b] * rc - st->osc_i[b] * rs;
                    float ni = st->osc_r[b] * rs + st->osc_i[b] * rc;
                    float nm = 1.5f - 0.5f * (nr * nr + ni * ni);
                    nr *= nm; ni *= nm;
                    st->osc_r[b] = nr; st->osc_i[b] = ni;
                }
                l_amp[b] = env_amp * g_cur;
                l_ok[b]  = 1;
                st->prev_u[b] = uz;
                st->prev_v[b] = vz;
                continue;
            }
            st->prev_u[b] = uz;
            st->prev_v[b] = vz;
            acc += (env_amp * g_cur) * out_u;
        }

        if (mode == 0) {
            for (int b = 0; b < b_end; ++b) {
                if (!l_ok[b]) continue;
                int p = st->peak[b];
                float nr, ni;
                if (p == b || !l_ok[p]) {
                    nr = st->osc_r[b]; ni = st->osc_i[b];
                } else {
                    /* Emit in phase with the peak so both bands add instead of cancelling;
                     * the band keeps the locked phase so it resumes smoothly if freed. */
                    nr = st->osc_r[p]; ni = st->osc_i[p];
                    st->osc_r[b] = nr; st->osc_i[b] = ni;
                }
                st->sq1_r[b] = nr; st->sq1_i[b] = ni;
                st->sq2_r[b] = nr; st->sq2_i[b] = ni;
                acc += l_amp[b] * nr;
            }
        }

        float wet = acc - st->dc_x1 + st->dc_r * st->dc_y1;
        st->dc_x1 = acc;
        st->dc_y1 = wet;

        st->dry_mix += st->alpha_mix * (target_dry - st->dry_mix);
        out[i] = st->dry_mix * x_dry + (1.0f - st->dry_mix) * wet;
    }
}
