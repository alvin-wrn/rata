#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize")
#endif

#include "audio/rata_autotune.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RATA_AT_RING      4096u
#define RATA_AT_MASK      (RATA_AT_RING - 1u)
#define RATA_AT_HOP       128u
#define RATA_AT_OUT_DELAY 700.0
#define RATA_AT_GRAINS    12
#define RATA_AT_EPOCHS    8
#define RATA_AT_HANN_LUT  256

typedef struct RataAtGrain {
    bool   active;
    double center;
    float  pos;
    int    half_w;
    float  inv_2hw;
} RataAtGrain;

struct RataAutotune {
    float       sr;
    RataAtMode  mode;
    int         key;
    RataAtScale scale;
    float       strictness;

    float       ring[RATA_AT_RING * 2u];
    float       mono[RATA_AT_RING];
    uint32_t    wp;
    uint32_t    hop_cnt;

    float       det_period;
    float       det_midi;
    bool        voiced;
    float       voiced_mix;
    float       cur_ratio;
    float       alpha_vm;

    double      epochs[RATA_AT_EPOCHS];
    int         epoch_head;
    double      ana_epoch;
    double      next_syn_peak;
    RataAtGrain grains[RATA_AT_GRAINS];

    float       hann_lut[RATA_AT_HANN_LUT + 1];
};

static const uint16_t kScaleMasks[RATA_SCALE_COUNT] = {
    /* RATA_SCALE_IONIAN     */ (1u<<0)|(1u<<2)|(1u<<4)|(1u<<5)|(1u<<7)|(1u<<9)|(1u<<11),
    /* RATA_SCALE_DORIAN     */ (1u<<0)|(1u<<2)|(1u<<3)|(1u<<5)|(1u<<7)|(1u<<9)|(1u<<10),
    /* RATA_SCALE_PHRYGIAN   */ (1u<<0)|(1u<<1)|(1u<<3)|(1u<<5)|(1u<<7)|(1u<<8)|(1u<<10),
    /* RATA_SCALE_LYDIAN     */ (1u<<0)|(1u<<2)|(1u<<4)|(1u<<6)|(1u<<7)|(1u<<9)|(1u<<11),
    /* RATA_SCALE_MIXOLYDIAN */ (1u<<0)|(1u<<2)|(1u<<4)|(1u<<5)|(1u<<7)|(1u<<9)|(1u<<10),
    /* RATA_SCALE_AEOLIAN    */ (1u<<0)|(1u<<2)|(1u<<3)|(1u<<5)|(1u<<7)|(1u<<8)|(1u<<10),
    /* RATA_SCALE_LOCRIAN    */ (1u<<0)|(1u<<1)|(1u<<3)|(1u<<5)|(1u<<6)|(1u<<8)|(1u<<10),
    /* RATA_SCALE_HARM_MINOR */ (1u<<0)|(1u<<2)|(1u<<3)|(1u<<5)|(1u<<7)|(1u<<8)|(1u<<11),
    /* RATA_SCALE_MEL_MINOR  */ (1u<<0)|(1u<<2)|(1u<<3)|(1u<<5)|(1u<<7)|(1u<<9)|(1u<<11),
    /* RATA_SCALE_MAJ_PENT   */ (1u<<0)|(1u<<2)|(1u<<4)|(1u<<7)|(1u<<9),
    /* RATA_SCALE_MIN_PENT   */ (1u<<0)|(1u<<3)|(1u<<5)|(1u<<7)|(1u<<10)
};

const wchar_t* rata_autotune_key_name(int key) {
    static const wchar_t* kNames[12] = {
        L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
    };
    int k = key % 12;
    if (k < 0) k += 12;
    return kNames[k];
}

const wchar_t* rata_autotune_scale_name(RataAtScale scale) {
    static const wchar_t* kSNames[RATA_SCALE_COUNT] = {
        L"Ionian (Major)",
        L"Dorian",
        L"Phrygian",
        L"Lydian",
        L"Mixolydian",
        L"Aeolian (Minor)",
        L"Locrian",
        L"Harmonic Minor",
        L"Melodic Minor",
        L"Major Pentatonic",
        L"Minor Pentatonic"
    };
    int idx = (int)scale;
    if (idx < 0 || idx >= RATA_SCALE_COUNT) idx = 0;
    return kSNames[idx];
}

float rata_autotune_quantize_midi(float midi, RataAtMode mode, int key, RataAtScale scale) {
    if (mode == RATA_AT_CHROMATIC) {
        return roundf(midi);
    }
    int sc = (int)scale;
    if (sc < 0 || sc >= RATA_SCALE_COUNT) sc = 0;
    uint16_t mask = kScaleMasks[sc];
    int k = key % 12;
    if (k < 0) k += 12;

    int base = (int)floorf(midi);
    int best_m = base;
    float best_d = 1e9f;
    for (int m = base - 6; m <= base + 7; ++m) {
        int pc = ((m - k) % 12 + 12) % 12;
        if ((mask & (1u << pc)) == 0u) continue;
        float d = fabsf((float)m - midi);
        if (d < best_d) {
            best_d = d;
            best_m = m;
        }
    }
    return (float)best_m;
}

static inline float lookup_hann(const float* lut, float norm_m1_to_p1) {
    /* norm_m1_to_p1 in [-1, 1] -> u in [0, 1] */
    float u = 0.5f * (norm_m1_to_p1 + 1.0f);
    if (u <= 0.0f || u >= 1.0f) return 0.0f;
    float fu = u * (float)RATA_AT_HANN_LUT;
    int i0 = (int)fu;
    if (i0 >= RATA_AT_HANN_LUT) return 0.0f;
    float fr = fu - (float)i0;
    return lut[i0] + (lut[i0 + 1] - lut[i0]) * fr;
}

static void init_hann_lut(RataAutotune* at) {
    for (int i = 0; i <= RATA_AT_HANN_LUT; ++i) {
        float phase = (float)i / (float)RATA_AT_HANN_LUT;
        at->hann_lut[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * phase));
    }
}

void rata_autotune_reset(RataAutotune* at) {
    if (!at) return;
    memset(at->ring, 0, sizeof(at->ring));
    memset(at->mono, 0, sizeof(at->mono));
    memset(at->grains, 0, sizeof(at->grains));
    memset(at->epochs, 0, sizeof(at->epochs));
    at->wp         = (uint32_t)RATA_AT_OUT_DELAY + 64u;
    at->hop_cnt    = 0;
    at->det_period = at->sr / 220.0f;
    at->det_midi   = 57.0f;
    at->voiced     = false;
    at->voiced_mix = 0.0f;
    at->cur_ratio  = 1.0f;
    at->epoch_head = 0;
    at->ana_epoch  = (double)at->wp - 200.0;
    at->next_syn_peak = (double)at->wp - RATA_AT_OUT_DELAY;
    for (int i = 0; i < RATA_AT_EPOCHS; ++i) {
        at->epochs[i] = at->ana_epoch;
    }
}

RataAutotune* rata_autotune_create(uint32_t sample_rate) {
    RataAutotune* at = (RataAutotune*)calloc(1, sizeof(RataAutotune));
    if (!at) return NULL;
    at->sr         = (sample_rate >= 8000u) ? (float)sample_rate : 48000.0f;
    at->mode       = RATA_AT_CHROMATIC;
    at->key        = 0;
    at->scale      = RATA_SCALE_IONIAN;
    at->strictness = 0.80f;
    at->alpha_vm   = 1.0f - expf(-1.0f / (0.006f * at->sr));
    init_hann_lut(at);
    rata_autotune_reset(at);
    return at;
}

void rata_autotune_destroy(RataAutotune* at) {
    free(at);
}

void rata_autotune_set_params(RataAutotune* at, RataAtMode mode, int key,
                              RataAtScale scale, float strictness) {
    if (!at) return;
    at->mode = (mode == RATA_AT_SCALE) ? RATA_AT_SCALE : RATA_AT_CHROMATIC;
    int k = key % 12;
    if (k < 0) k += 12;
    at->key = k;
    int sc = (int)scale;
    if (sc < 0 || sc >= RATA_SCALE_COUNT) sc = 0;
    at->scale = (RataAtScale)sc;
    if (strictness < 0.0f) strictness = 0.0f;
    if (strictness > 1.0f) strictness = 1.0f;
    at->strictness = strictness;
}

static float yin_diff_at_lag(const float* mono, uint32_t base_idx, int W, int tau) {
    float acc = 0.0f;
    for (int j = 0; j < W; j += 2) {
        float a = mono[(base_idx + (uint32_t)j) & RATA_AT_MASK];
        float b = mono[(base_idx + (uint32_t)j + (uint32_t)tau) & RATA_AT_MASK];
        float d = a - b;
        acc += d * d;
    }
    return acc;
}

static void detect_pitch_fast(RataAutotune* at) {
    const int W = 640;
    int min_lag = (int)(at->sr / 1000.0f);
    int hi_lag  = (int)(at->sr / 75.0f);
    if (min_lag < 20) min_lag = 20;
    if (hi_lag > 600) hi_lag = 600;

    uint32_t total = (uint32_t)(W + hi_lag + 2);
    uint32_t base  = at->wp - total;

    float rms2 = 0.0f;
    for (int j = 0; j < W; j += 2) {
        float s = at->mono[(base + (uint32_t)hi_lag + (uint32_t)j) & RATA_AT_MASK];
        rms2 += s * s;
    }
    float rms = sqrtf(rms2 / (float)(W / 2));
    if (rms < 0.0020f) {
        at->voiced = false;
        return;
    }

    float cmnd[604];
    float running = 0.0f;
    cmnd[0] = 1.0f;
    for (int tau = 1; tau <= hi_lag; tau += 2) {
        float d = yin_diff_at_lag(at->mono, base, W, tau);
        running += 2.0f * d;
        float val = (running > 1e-12f) ? (d * (float)(tau + 1) / running) : 1.0f;
        cmnd[tau] = val;
        if (tau + 1 <= hi_lag) cmnd[tau + 1] = val;
    }

    int best_tau = -1;
    /* Continuity preference near previous voiced period to avoid octave flips */
    if (at->voiced && at->det_period >= (float)min_lag && at->det_period <= (float)hi_lag) {
        int p0 = (int)(at->det_period * 0.86f);
        int p1 = (int)(at->det_period * 1.14f);
        if (p0 < min_lag) p0 = min_lag;
        if (p1 > hi_lag)  p1 = hi_lag;
        float lv = 1e9f;
        int lt = -1;
        for (int tau = p0; tau <= p1; tau += 2) {
            if (cmnd[tau] < lv) { lv = cmnd[tau]; lt = tau; }
        }
        if (lv < 0.22f) best_tau = lt;
    }

    if (best_tau < 0) {
        for (int tau = min_lag; tau <= hi_lag; tau += 2) {
            if (cmnd[tau] < 0.15f) {
                while (tau + 2 <= hi_lag && cmnd[tau + 2] < cmnd[tau]) tau += 2;
                best_tau = tau;
                break;
            }
        }
    }
    if (best_tau < 0) {
        float min_v = 1e9f;
        for (int tau = min_lag; tau <= hi_lag; tau += 2) {
            if (cmnd[tau] < min_v) { min_v = cmnd[tau]; best_tau = tau; }
        }
        if (min_v > 0.28f) {
            at->voiced = false;
            return;
        }
    }

    /* Refine +/- 2 samples at 1-sample resolution + parabolic interpolation */
    int r0 = best_tau - 2; if (r0 < min_lag) r0 = min_lag;
    int r1 = best_tau + 2; if (r1 > hi_lag)  r1 = hi_lag;
    float d_loc[7];
    int n_loc = r1 - r0 + 1;
    float min_d = 1e30f;
    int min_idx = 0;
    for (int k = 0; k < n_loc; ++k) {
        d_loc[k] = yin_diff_at_lag(at->mono, base, W, r0 + k);
        if (d_loc[k] < min_d) { min_d = d_loc[k]; min_idx = k; }
    }

    float period = (float)(r0 + min_idx);
    if (min_idx > 0 && min_idx + 1 < n_loc) {
        float s0 = d_loc[min_idx - 1], s1 = d_loc[min_idx], s2 = d_loc[min_idx + 1];
        float denom = 2.0f * (s0 - 2.0f * s1 + s2);
        if (fabsf(denom) > 1e-12f) {
            float sh = (s0 - s2) / denom;
            if (sh > 0.5f) sh = 0.5f;
            if (sh < -0.5f) sh = -0.5f;
            period += sh;
        }
    }

    if (period >= (float)min_lag && period <= (float)hi_lag) {
        at->det_period = period;
        at->det_midi   = 69.0f + 12.0f * log2f(at->sr / (period * 440.0f));
        at->voiced     = true;
    } else {
        at->voiced = false;
    }
}

static void push_epoch(RataAutotune* at, double ep) {
    at->epoch_head = (at->epoch_head + 1) % RATA_AT_EPOCHS;
    at->epochs[at->epoch_head] = ep;
}

static void advance_epochs(RataAutotune* at) {
    double horizon = (double)at->wp - 160.0;
    double T0 = (double)at->det_period;
    if (T0 < 20.0) T0 = 20.0;

    if (at->ana_epoch < horizon - T0 * 3.0 || at->ana_epoch > horizon) {
        at->ana_epoch = horizon - T0;
        push_epoch(at, at->ana_epoch);
    }

    int guard = 0;
    while (at->ana_epoch + T0 * 1.24 <= horizon && guard++ < 8) {
        double target = at->ana_epoch + T0;
        int search_rad = (int)(0.24 * T0);
        if (search_rad < 4) search_rad = 4;
        int t_int = (int)llround(target);

        float best_val = -1e30f;
        int best_off = 0;
        for (int off = -search_rad; off <= search_rad; ++off) {
            float v = at->mono[(uint32_t)(t_int + off) & RATA_AT_MASK];
            if (v > best_val) {
                best_val = v;
                best_off = off;
            }
        }
        int p_idx = t_int + best_off;
        float s0 = at->mono[(uint32_t)(p_idx - 1) & RATA_AT_MASK];
        float s1 = at->mono[(uint32_t)p_idx & RATA_AT_MASK];
        float s2 = at->mono[(uint32_t)(p_idx + 1) & RATA_AT_MASK];
        float denom = 2.0f * (s0 - 2.0f * s1 + s2);
        double frac = 0.0;
        if (fabsf(denom) > 1e-12f) {
            frac = (double)(s0 - s2) / (double)denom;
            if (frac > 0.5) frac = 0.5;
            if (frac < -0.5) frac = -0.5;
        }
        at->ana_epoch = (double)p_idx + frac;
        push_epoch(at, at->ana_epoch);
    }
}

static double pick_epoch_for_peak(const RataAutotune* at, double peak_t, double max_center) {
    double best = max_center;
    double best_d = 1e18;
    for (int i = 0; i < RATA_AT_EPOCHS; ++i) {
        double ep = at->epochs[i];
        if (ep > max_center) continue;
        double d = fabs(ep - peak_t);
        if (d < best_d) {
            best_d = d;
            best = ep;
        }
    }
    return best;
}

static void spawn_grain(RataAutotune* at, double center, float pos_init, int half_w) {
    int slot = -1;
    int max_pos = -1000000;
    int oldest = 0;
    for (int i = 0; i < RATA_AT_GRAINS; ++i) {
        if (!at->grains[i].active) { slot = i; break; }
        if ((int)at->grains[i].pos > max_pos) {
            max_pos = (int)at->grains[i].pos;
            oldest = i;
        }
    }
    if (slot < 0) slot = oldest;
    RataAtGrain* g = &at->grains[slot];
    g->active  = true;
    g->center  = center;
    g->pos     = pos_init;
    g->half_w  = half_w;
    g->inv_2hw = 1.0f / (float)half_w;
}

void rata_autotune_process_stereo(RataAutotune* at, float* lr, uint32_t frames) {
    if (!at || !lr || frames == 0u) return;

    float s = at->strictness;
    if (s < 0.0f) s = 0.0f;
    if (s > 1.0f) s = 1.0f;
    float pull = (s < 0.01f) ? 0.0f : (0.25f + 0.75f * s);
    float tau_ms = 160.0f * (1.0f - s) * (1.0f - s) + 1.5f;
    float alpha_r = 1.0f - expf(-1.0f / (0.001f * tau_ms * at->sr));

    for (uint32_t f = 0; f < frames; ++f) {
        float xl = lr[f * 2u];
        float xr = lr[f * 2u + 1u];

        uint32_t widx = at->wp & RATA_AT_MASK;
        at->ring[widx * 2u]      = xl;
        at->ring[widx * 2u + 1u] = xr;
        at->mono[widx]           = 0.5f * (xl + xr);

        at->hop_cnt++;
        if (at->hop_cnt >= RATA_AT_HOP) {
            at->hop_cnt = 0;
            detect_pitch_fast(at);
        }

        if (at->voiced) {
            advance_epochs(at);
        }

        float desired_ratio = 1.0f;
        if (at->voiced && pull > 0.0f) {
            float tgt_midi = rata_autotune_quantize_midi(at->det_midi, at->mode, at->key, at->scale);
            float shift_st = (tgt_midi - at->det_midi) * pull;
            if (shift_st > 12.0f) shift_st = 12.0f;
            if (shift_st < -12.0f) shift_st = -12.0f;
            desired_ratio = powf(2.0f, shift_st / 12.0f);
        }
        at->cur_ratio += alpha_r * (desired_ratio - at->cur_ratio);
        float ratio = at->cur_ratio;
        if (ratio < 0.45f) ratio = 0.45f;
        if (ratio > 2.25f) ratio = 2.25f;

        float T0 = (at->det_period >= 24.0f && at->det_period <= 620.0f) ? at->det_period : 200.0f;
        float T1 = T0 / ratio;
        if (T1 < 24.0f) T1 = 24.0f;
        if (T1 > 620.0f) T1 = 620.0f;

        double cur_out_t = (double)at->wp - RATA_AT_OUT_DELAY;
        int half_w = (int)roundf(((T1 > T0) ? T1 : T0) * 1.05f);
        if (half_w < 48)  half_w = 48;
        if (half_w > 600) half_w = 600;

        if (at->next_syn_peak < cur_out_t - (double)T1 * 2.0) {
            at->next_syn_peak = cur_out_t;
        }
        int spawn_guard = 0;
        while ((at->next_syn_peak - (double)half_w) <= cur_out_t && spawn_guard++ < 4) {
            double max_c = (double)at->wp - (double)half_w - 4.0;
            double center = at->voiced
                ? pick_epoch_for_peak(at, at->next_syn_peak, max_c)
                : (at->next_syn_peak <= max_c ? at->next_syn_peak : max_c);
            float pos_init = (float)(cur_out_t - at->next_syn_peak);
            if (pos_init < (float)half_w) {
                spawn_grain(at, center, pos_init, half_w);
            }
            at->next_syn_peak += (double)T1;
        }

        uint32_t dry_idx = (at->wp - (uint32_t)RATA_AT_OUT_DELAY) & RATA_AT_MASK;
        float dry_l = at->ring[dry_idx * 2u];
        float dry_r = at->ring[dry_idx * 2u + 1u];

        float sum_l = 0.0f, sum_r = 0.0f, wsum = 0.0f;
        for (int g = 0; g < RATA_AT_GRAINS; ++g) {
            RataAtGrain* gr = &at->grains[g];
            if (!gr->active) continue;
            if (gr->pos >= (float)gr->half_w) {
                gr->active = false;
                continue;
            }
            float w = lookup_hann(at->hann_lut, gr->pos * gr->inv_2hw);
            if (w > 1e-6f) {
                double sp = gr->center + (double)gr->pos;
                int32_t i0 = (int32_t)floor(sp);
                float frac = (float)(sp - (double)i0);
                uint32_t u0 = ((uint32_t)i0 & RATA_AT_MASK) * 2u;
                uint32_t u1 = ((uint32_t)(i0 + 1) & RATA_AT_MASK) * 2u;
                float sl = at->ring[u0]      + (at->ring[u1]      - at->ring[u0])      * frac;
                float sr = at->ring[u0 + 1u] + (at->ring[u1 + 1u] - at->ring[u0 + 1u]) * frac;
                sum_l += w * sl;
                sum_r += w * sr;
                wsum  += w;
            }
            gr->pos += 1.0f;
            if (gr->pos >= (float)gr->half_w) {
                gr->active = false;
            }
        }

        float wet_l = (wsum > 1e-4f) ? (sum_l / wsum) : dry_l;
        float wet_r = (wsum > 1e-4f) ? (sum_r / wsum) : dry_r;

        float target_vm = (at->voiced && s >= 0.01f && fabsf(ratio - 1.0f) > 0.002f) ? 1.0f : 0.0f;
        at->voiced_mix += at->alpha_vm * (target_vm - at->voiced_mix);

        lr[f * 2u]      = dry_l + at->voiced_mix * (wet_l - dry_l);
        lr[f * 2u + 1u] = dry_r + at->voiced_mix * (wet_r - dry_r);

        at->wp++;
    }
}
