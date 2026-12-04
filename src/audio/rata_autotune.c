#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize")
#endif

#include "audio/rata_autotune.h"
#include "audio/rata_pitch.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define RATA_AT_RING      4096u
#define RATA_AT_MASK      (RATA_AT_RING - 1u)
#define RATA_AT_MAX_CHUNK 128u

struct RataAutotune {
    float       sr;
    RataAtMode  mode;
    int         key;
    RataAtScale scale;
    float       strictness;
    uint16_t    note_mask;
    uint32_t    hop_len;

    float       mono[RATA_AT_RING];
    uint32_t    wp;
    uint32_t    hop_cnt;

    float       det_period;
    float       det_midi;
    bool        voiced;
    float       cur_st;
    bool        r_needs_reset;

    RataPitch*  pitch_l;
    RataPitch*  pitch_r;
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

uint16_t rata_autotune_scale_mask(RataAtScale scale) {
    int sc = (int)scale;
    if (sc < 0 || sc >= RATA_SCALE_COUNT) sc = 0;
    return kScaleMasks[sc];
}

float rata_autotune_quantize_midi(float midi, RataAtMode mode, int key, RataAtScale scale, uint16_t note_mask) {
    uint16_t user_mask = note_mask & 0x0FFFu;
    if (mode == RATA_AT_CHROMATIC) {
        if (user_mask == 0u || user_mask == 0x0FFFu) return roundf(midi);
        int base = (int)floorf(midi);
        int best_m = base;
        float best_d = 1e9f;
        for (int m = base - 12; m <= base + 12; ++m) {
            int pc = ((m % 12) + 12) % 12;
            if ((user_mask & (1u << pc)) == 0u) continue;
            float d = fabsf((float)m - midi);
            if (d < best_d) { best_d = d; best_m = m; }
        }
        return (best_d < 1e8f) ? (float)best_m : roundf(midi);
    }

    uint16_t mask = rata_autotune_scale_mask(scale);
    int k = key % 12;
    if (k < 0) k += 12;

    int base = (int)floorf(midi);
    int best_m = base;
    float best_d = 1e9f;
    for (int m = base - 12; m <= base + 12; ++m) {
        int pc = ((m % 12) + 12) % 12;
        int deg = ((m - k) % 12 + 12) % 12;
        if ((mask & (1u << deg)) == 0u) continue;
        if (user_mask != 0u && (user_mask & (1u << pc)) == 0u) continue;
        float d = fabsf((float)m - midi);
        if (d < best_d) {
            best_d = d;
            best_m = m;
        }
    }
    if (best_d >= 1e8f && user_mask != 0u) {
        /* Fallback to full scale if all scale notes were masked off */
        return rata_autotune_quantize_midi(midi, mode, key, scale, 0x0FFFu);
    }
    return (float)best_m;
}

void rata_autotune_reset(RataAutotune* at) {
    if (!at) return;
    memset(at->mono, 0, sizeof(at->mono));
    at->wp            = 0;
    at->hop_cnt       = 0;
    at->det_period    = at->sr / 220.0f;
    at->det_midi      = 57.0f;
    at->voiced        = false;
    at->cur_st        = 0.0f;
    at->r_needs_reset = false;
    if (at->pitch_l) rata_pitch_reset(at->pitch_l);
    if (at->pitch_r) rata_pitch_reset(at->pitch_r);
}

RataAutotune* rata_autotune_create(uint32_t sample_rate) {
    RataAutotune* at = (RataAutotune*)calloc(1, sizeof(RataAutotune));
    if (!at) return NULL;
    uint32_t sr_u = (sample_rate >= 8000u) ? sample_rate : 48000u;
    at->sr         = (float)sr_u;
    at->mode       = RATA_AT_CHROMATIC;
    at->key        = 0;
    at->scale      = RATA_SCALE_IONIAN;
    at->strictness = 0.80f;
    at->note_mask  = 0x0FFFu;
    at->hop_len    = (sr_u > 60000u) ? 256u : 128u;
    at->pitch_l    = rata_pitch_create(sr_u);
    at->pitch_r    = rata_pitch_create(sr_u);
    if (!at->pitch_l || !at->pitch_r) {
        rata_autotune_destroy(at);
        return NULL;
    }
    rata_autotune_reset(at);
    return at;
}

void rata_autotune_destroy(RataAutotune* at) {
    if (!at) return;
    if (at->pitch_l) rata_pitch_destroy(at->pitch_l);
    if (at->pitch_r) rata_pitch_destroy(at->pitch_r);
    free(at);
}

void rata_autotune_set_params(RataAutotune* at, RataAtMode mode, int key,
                              RataAtScale scale, float strictness, uint16_t note_mask) {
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
    at->note_mask  = note_mask & 0x0FFFu;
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
    const int W = (at->sr > 60000.0f) ? 1024 : 640;
    int min_lag = (int)(at->sr / 1100.0f);
    int hi_lag  = (int)(at->sr / 65.0f);
    if (min_lag < 20)   min_lag = 20;
    if (hi_lag > 1600)  hi_lag = 1600;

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

    float cmnd[1604];
    int stride = (at->sr > 60000.0f) ? 3 : 2;
    float running = 0.0f;
    cmnd[0] = 1.0f;
    for (int tau = 1; tau <= hi_lag; tau += stride) {
        float d = yin_diff_at_lag(at->mono, base, W, tau);
        running += (float)stride * d;
        float val = (running > 1e-12f) ? (d * (float)(tau + stride / 2) / running) : 1.0f;
        for (int o = 0; o < stride && (tau + o) <= hi_lag; ++o) cmnd[tau + o] = val;
    }

    int best_tau = -1;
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

void rata_autotune_process_stereo(RataAutotune* at, float* lr, uint32_t frames) {
    if (!at || !lr || frames == 0u || !at->pitch_l) return;

    float s = at->strictness;
    if (s < 0.0f) s = 0.0f;
    if (s > 1.0f) s = 1.0f;
    float pull = (s < 0.01f) ? 0.0f : (0.25f + 0.75f * s);
    float tau_ms = 140.0f * (1.0f - s) * (1.0f - s) + 1.5f;

    uint32_t done = 0u;
    uint32_t hop_len = (at->hop_len > 0u) ? at->hop_len : 128u;
    float in_l[RATA_AT_MAX_CHUNK], out_l[RATA_AT_MAX_CHUNK];
    float in_r[RATA_AT_MAX_CHUNK], out_r[RATA_AT_MAX_CHUNK];

    while (done < frames) {
        uint32_t until_hop = (hop_len > at->hop_cnt) ? (hop_len - at->hop_cnt) : 1u;
        uint32_t rem = frames - done;
        uint32_t chunk = (rem < until_hop) ? rem : until_hop;
        if (chunk > RATA_AT_MAX_CHUNK) chunk = RATA_AT_MAX_CHUNK;

        bool same_lr = true;
        for (uint32_t f = 0; f < chunk; ++f) {
            float xl = lr[(done + f) * 2u];
            float xr = lr[(done + f) * 2u + 1u];
            if (same_lr && fabsf(xl - xr) > 1e-7f) same_lr = false;
            in_l[f] = xl;
            in_r[f] = xr;
            at->mono[at->wp & RATA_AT_MASK] = 0.5f * (xl + xr);
            at->wp++;
        }

        float target_st = 0.0f;
        float cur_tau_ms = 40.0f;
        if (at->voiced && pull > 0.0f) {
            float tgt_midi = rata_autotune_quantize_midi(at->det_midi, at->mode, at->key, at->scale, at->note_mask);
            target_st = (tgt_midi - at->det_midi) * pull;
            if (target_st >  12.0f) target_st =  12.0f;
            if (target_st < -12.0f) target_st = -12.0f;
            cur_tau_ms = tau_ms;
        }
        float alpha = 1.0f - expf(-(float)chunk / (0.001f * cur_tau_ms * at->sr));
        at->cur_st += alpha * (target_st - at->cur_st);
        if (fabsf(at->cur_st) < 0.002f && target_st == 0.0f) at->cur_st = 0.0f;

        rata_pitch_set_params(at->pitch_l, at->cur_st, false);
        rata_pitch_process(at->pitch_l, in_l, out_l, chunk);

        if (!same_lr && at->pitch_r) {
            if (at->r_needs_reset) {
                rata_pitch_reset(at->pitch_r);
                at->r_needs_reset = false;
            }
            rata_pitch_set_params(at->pitch_r, at->cur_st, false);
            rata_pitch_process(at->pitch_r, in_r, out_r, chunk);
            for (uint32_t f = 0; f < chunk; ++f) {
                lr[(done + f) * 2u]      = out_l[f];
                lr[(done + f) * 2u + 1u] = out_r[f];
            }
        } else {
            at->r_needs_reset = true;
            for (uint32_t f = 0; f < chunk; ++f) {
                lr[(done + f) * 2u]      = out_l[f];
                lr[(done + f) * 2u + 1u] = out_l[f];
            }
        }

        at->hop_cnt += chunk;
        if (at->hop_cnt >= hop_len) {
            at->hop_cnt = 0u;
            detect_pitch_fast(at);
        }
        done += chunk;
    }
}
