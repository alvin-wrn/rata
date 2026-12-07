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

    /* The detector listens at 44.1 / 48 kHz whatever the engine rate: every dec samples averaged */
    float       det_sr;
    uint32_t    dec, dec_n;
    float       dec_acc;
    float       mono[RATA_AT_RING];
    uint32_t    wp;
    uint32_t    hop_cnt;

    float       det_period;
    float       det_midi;
    bool        voiced;
    float       cur_st;
    float       hold_st;        /* last voiced correction, held across short dropouts */
    uint32_t    unvoiced_samps; /* samples since the last voiced detection */
    bool        hold_valid;
    bool        r_needs_reset;

    /* MIDI File / MIDI Input / Keyboard target state */
    const RataMidiSeq* midi_seq;
    float              trig_db;
    float              wait_s;
    bool               midi_playing;
    uint32_t           midi_cursor;
    double             midi_time_sec;
    double             midi_silence_sec;
    int                midi_ch;
    uint8_t            file_cnt[128];    /* channels and tracks holding each note */
    uint32_t           file_notes[4];
    int                file_last_note;
    int                last_tgt_midi;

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

static void clear_file_notes(RataAutotune* at) {
    memset(at->file_notes, 0, sizeof(at->file_notes));
    memset(at->file_cnt, 0, sizeof(at->file_cnt));
}

static void play_file_event(RataAutotune* at, const RataMidiSeq* seq, const RataMidiEvent* ev) {
    if (at->midi_ch > 0 ? (ev->ch != at->midi_ch - 1) : (ev->ch == 9u && !seq->only_drums)) return;
    uint8_t  n   = ev->note & 0x7Fu;
    uint32_t bit = 1u << (n & 31u);
    if (ev->on) {
        if (at->file_cnt[n] < 255u) at->file_cnt[n]++;
        at->file_notes[n >> 5] |= bit;
    } else if (at->file_cnt[n] > 0u && --at->file_cnt[n] == 0u) {
        at->file_notes[n >> 5] &= ~bit;
    }
}

const wchar_t* rata_autotune_mode_name(RataAtMode mode) {
    static const wchar_t* kMNames[RATA_AT_MODE_COUNT] = {
        L"Chromatic",
        L"Scale",
        L"MIDI File",
        L"MIDI Input",
        L"Keyboard"
    };
    int idx = (int)mode;
    if (idx < 0 || idx >= RATA_AT_MODE_COUNT) idx = 0;
    return kMNames[idx];
}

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
    at->wp               = 0;
    at->hop_cnt          = 0;
    at->dec_n            = 0u;
    at->dec_acc          = 0.0f;
    at->det_period       = at->det_sr / 220.0f;
    at->det_midi         = 57.0f;
    at->voiced           = false;
    at->cur_st           = 0.0f;
    at->hold_st          = 0.0f;
    at->unvoiced_samps   = 0u;
    at->hold_valid       = false;
    at->r_needs_reset    = false;
    at->midi_playing     = false;
    at->midi_cursor      = 0u;
    at->midi_time_sec    = 0.0;
    at->midi_silence_sec = 0.0;
    clear_file_notes(at);
    at->file_last_note   = -1;
    at->last_tgt_midi    = -1;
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
    at->trig_db    = -40.0f;
    at->wait_s     = 1.0f;
    at->dec        = (sr_u > 120000u) ? 4u : (sr_u > 60000u) ? 2u : 1u;
    at->det_sr     = (float)sr_u / (float)at->dec;
    at->hop_len    = 128u * at->dec;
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
    RataAtMode next_m = ((int)mode >= 0 && (int)mode < RATA_AT_MODE_COUNT) ? mode : RATA_AT_CHROMATIC;
    if (next_m != at->mode) {
        at->midi_playing     = false;
        at->midi_cursor      = 0u;
        at->midi_time_sec    = 0.0;
        at->midi_silence_sec = 0.0;
        clear_file_notes(at);
        at->file_last_note   = -1;
        at->last_tgt_midi    = -1;
    }
    at->mode = next_m;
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

void rata_autotune_set_midi_cfg(RataAutotune* at, float trig_db, float wait_s) {
    if (!at) return;
    if (trig_db < -60.0f) trig_db = -60.0f;
    if (trig_db >   0.0f) trig_db =   0.0f;
    if (wait_s  <  0.05f) wait_s  =  0.05f;
    if (wait_s  >  5.00f) wait_s  =  5.00f;
    at->trig_db = trig_db;
    at->wait_s  = wait_s;
}

void rata_autotune_set_midi_seq(RataAutotune* at, const RataMidiSeq* seq) {
    if (!at) return;
    if (at->midi_seq == seq) return;
    at->midi_seq         = seq;
    at->midi_playing     = false;
    at->midi_cursor      = 0u;
    at->midi_time_sec    = 0.0;
    at->midi_silence_sec = 0.0;
    clear_file_notes(at);
    at->file_last_note   = -1;
    at->last_tgt_midi    = -1;
}

void rata_autotune_set_midi_ch(RataAutotune* at, int ch) {
    if (!at || at->midi_ch == ch) return;
    at->midi_ch = ch;
    clear_file_notes(at);
    at->file_last_note = -1;
}

void rata_autotune_get_status(const RataAutotune* at, bool* out_playing, int* out_target_midi, bool* out_has_file) {
    if (!at) {
        if (out_playing)     *out_playing = false;
        if (out_target_midi) *out_target_midi = -1;
        if (out_has_file)    *out_has_file = false;
        return;
    }
    if (out_playing)     *out_playing = at->midi_playing;
    if (out_target_midi) *out_target_midi = at->last_tgt_midi;
    if (out_has_file)    *out_has_file = (at->midi_seq != NULL && at->midi_seq->count > 0u);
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
    int min_lag = (int)(at->det_sr / 1100.0f);
    int hi_lag  = (int)(at->det_sr / 65.0f);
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
    const int stride = 2;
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
        if (min_v > 0.21f) {
            at->voiced = false;
            return;
        }
    }

    /* Sub-harmonic guard: a periodic voice also dips at 2T, 3T, 4T. Both the tracking
     * branch and the global-minimum fallback can lock onto such a multiple (typically
     * right after a consonant or breath), which makes the corrector shift the voice up
     * by +12/+19/+24 st (high-pitched squeaks that are not in the MIDI). Prefer the
     * shortest lag whose dip is about as deep as the chosen one. */
    {
        float best_v = cmnd[best_tau];
        float accept = best_v + 0.06f;
        if (accept < 0.16f) accept = 0.16f;
        if (accept > 0.26f) accept = 0.26f;
        for (int k = 5; k >= 2; --k) {
            int tc = (best_tau + k / 2) / k;
            if (tc < min_lag) continue;
            int w  = (int)((float)tc * 0.07f) + 2;
            int q0 = tc - w; if (q0 < min_lag) q0 = min_lag;
            int q1 = tc + w; if (q1 > hi_lag)  q1 = hi_lag;
            float lv = 1e9f; int lt = -1;
            for (int tau = q0; tau <= q1; ++tau) {
                if (cmnd[tau] < lv) { lv = cmnd[tau]; lt = tau; }
            }
            if (lt > 0 && lv <= accept) { best_tau = lt; break; }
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
        at->det_midi   = 69.0f + 12.0f * log2f(at->det_sr / (period * 440.0f));
        at->voiced     = true;
    } else {
        at->voiced = false;
    }
}

static int pick_nearest_active_note(const uint32_t mask[4], float ref_midi) {
    if (!mask) return -1;
    int best = -1;
    float best_d = 1e9f;
    for (int w = 0; w < 4; ++w) {
        uint32_t word = mask[w];
        if (word == 0u) continue;
        for (int b = 0; b < 32; ++b) {
            if ((word & (1u << b)) == 0u) continue;
            int note = w * 32 + b;
            float d = fabsf((float)note - ref_midi);
            if (d < best_d) {
                best_d = d;
                best = note;
            }
        }
    }
    return best;
}

void rata_autotune_process_stereo_ext(RataAutotune* at, float* lr, uint32_t frames, const uint32_t ext_notes[4]) {
    if (!at || !lr || frames == 0u || !at->pitch_l) return;

    float s = at->strictness;
    if (s < 0.0f) s = 0.0f;
    if (s > 1.0f) s = 1.0f;
    bool hard_snap = (s >= 0.995f);
    float pull = (s < 0.01f) ? 0.0f : (0.25f + 0.75f * s);
    float tau_ms = hard_snap ? 0.0f : (140.0f * (1.0f - s) * (1.0f - s) + 0.5f);
    float trig_lin = powf(10.0f, at->trig_db / 20.0f);

    uint32_t done = 0u;
    uint32_t hop_len = (at->hop_len > 0u) ? at->hop_len : 128u;
    float in_l[RATA_AT_MAX_CHUNK], out_l[RATA_AT_MAX_CHUNK];
    float in_r[RATA_AT_MAX_CHUNK], out_r[RATA_AT_MAX_CHUNK];

    while (done < frames) {
        uint32_t until_hop = (hop_len > at->hop_cnt) ? (hop_len - at->hop_cnt) : 1u;
        uint32_t rem = frames - done;
        uint32_t chunk = (rem < until_hop) ? rem : until_hop;
        if (chunk > RATA_AT_MAX_CHUNK) chunk = RATA_AT_MAX_CHUNK;

        float peak_or_rms2 = 0.0f;
        for (uint32_t f = 0; f < chunk; ++f) {
            float xl = lr[(done + f) * 2u];
            float xr = lr[(done + f) * 2u + 1u];
            in_l[f] = xl;
            in_r[f] = xr;
            float mono = 0.5f * (xl + xr);
            float mag = fmaxf(fabsf(xl), fabsf(xr));
            peak_or_rms2 += mag * mag;
            if (at->dec == 1u) {
                at->mono[at->wp++ & RATA_AT_MASK] = mono;
            } else {
                at->dec_acc += mono;
                if (++at->dec_n == at->dec) {
                    at->mono[at->wp++ & RATA_AT_MASK] = at->dec_acc / (float)at->dec;
                    at->dec_acc = 0.0f;
                    at->dec_n   = 0u;
                }
            }
        }

        if (at->mode == RATA_AT_MIDI_FILE) {
            float chunk_rms = sqrtf(peak_or_rms2 / (float)chunk);
            bool gate_open = (chunk_rms >= trig_lin);
            const RataMidiSeq* seq = at->midi_seq;
            if (seq && seq->count > 0u) {
                double dt_sec = (double)chunk / (double)at->sr;
                if (!at->midi_playing) {
                    if (gate_open) {
                        at->midi_playing     = true;
                        at->midi_cursor      = 0u;
                        at->midi_time_sec    = 0.0;
                        at->midi_silence_sec = 0.0;
                        clear_file_notes(at);
                        at->file_last_note   = -1;
                    }
                }
                if (at->midi_playing) {
                    if (gate_open) {
                        at->midi_silence_sec = 0.0;
                    } else {
                        at->midi_silence_sec += dt_sec;
                    }
                    if (at->midi_silence_sec >= (double)at->wait_s) {
                        at->midi_playing     = false;
                        at->midi_cursor      = 0u;
                        at->midi_time_sec    = 0.0;
                        at->midi_silence_sec = 0.0;
                        clear_file_notes(at);
                        at->file_last_note   = -1;
                    } else {
                        at->midi_time_sec += dt_sec;
                        double loop_sec = (seq->loop_sec > 0.0) ? seq->loop_sec : seq->duration_sec;
                        if (loop_sec > 0.0 && at->midi_time_sec >= loop_sec) {
                            while (at->midi_cursor < seq->count &&
                                   seq->events[at->midi_cursor].time_sec <= loop_sec) {
                                play_file_event(at, seq, &seq->events[at->midi_cursor]);
                                at->midi_cursor++;
                            }
                            while (at->midi_time_sec >= loop_sec) {
                                at->midi_time_sec -= loop_sec;
                            }
                            at->midi_cursor = 0u;
                            clear_file_notes(at);
                        }
                        while (at->midi_cursor < seq->count &&
                               seq->events[at->midi_cursor].time_sec <= at->midi_time_sec) {
                            play_file_event(at, seq, &seq->events[at->midi_cursor]);
                            at->midi_cursor++;
                        }
                    }
                }
            } else {
                at->midi_playing = false;
                clear_file_notes(at);
            }
        }

        float target_st = 0.0f;
        float cur_tau_ms = 40.0f;
        bool active_target = false;
        if (at->mode == RATA_AT_MIDI_FILE || at->mode == RATA_AT_MIDI_IN || at->mode == RATA_AT_KEYBOARD) {
            int tgt_note = -1;
            if (at->mode == RATA_AT_MIDI_FILE) {
                if (at->midi_playing) {
                    tgt_note = pick_nearest_active_note(at->file_notes, at->voiced ? at->det_midi : 60.0f);
                    if (tgt_note >= 0) {
                        at->file_last_note = tgt_note;
                    } else {
                        /* Hold last MIDI File note across rests/gaps inside the file */
                        tgt_note = at->file_last_note;
                    }
                }
            } else {
                tgt_note = pick_nearest_active_note(ext_notes, at->voiced ? at->det_midi : 60.0f);
            }
            at->last_tgt_midi = tgt_note;
            if (tgt_note >= 0 && at->voiced && pull > 0.0f) {
                target_st = ((float)tgt_note - at->det_midi) * pull;
                if (target_st >  36.0f) target_st =  36.0f;
                if (target_st < -36.0f) target_st = -36.0f;
                cur_tau_ms = tau_ms;
                active_target = true;
            }
        } else {
            at->last_tgt_midi = -1;
            if (at->voiced && pull > 0.0f) {
                float tgt_midi = rata_autotune_quantize_midi(at->det_midi, at->mode, at->key, at->scale, at->note_mask);
                target_st = (tgt_midi - at->det_midi) * pull;
                if (target_st >  12.0f) target_st =  12.0f;
                if (target_st < -12.0f) target_st = -12.0f;
                cur_tau_ms = tau_ms;
                active_target = true;
            }
        }
        /* Short voicing dropouts (consonants, breath, note transitions) must not release
         * the correction: releasing toward 0 st for 2-3 hops and snapping back produced
         * audible warbles/crackle, worst near 100% strictness. Hold the last correction. */
        const uint32_t hold_len = (uint32_t)(0.090f * at->sr);
        if (active_target) {
            at->hold_st        = target_st;
            at->hold_valid     = true;
            at->unvoiced_samps = 0u;
        } else if (at->hold_valid && at->unvoiced_samps < hold_len &&
                   (at->mode < RATA_AT_MIDI_FILE || at->last_tgt_midi >= 0)) {
            target_st      = at->hold_st;
            cur_tau_ms     = tau_ms;
            active_target  = true;
            at->unvoiced_samps += chunk;
        } else {
            at->hold_valid = false;
        }

        /* Glide in small sub-blocks so the shift never jumps in one 128-sample step.
         * Even "hard snap" uses a ~1.5 ms time constant: perceptually instantaneous,
         * but it removes the waveform discontinuity that sounded like scratching. */
        float eff_tau_ms = (hard_snap && active_target) ? 1.5f : cur_tau_ms;
        if (eff_tau_ms < 1.5f) eff_tau_ms = 1.5f;
        const uint32_t SUB = 32u;
        for (uint32_t so = 0u; so < chunk; so += SUB) {
            uint32_t sn = (chunk - so < SUB) ? (chunk - so) : SUB;
            float alpha = 1.0f - expf(-(float)sn / (0.001f * eff_tau_ms * at->sr));
            at->cur_st += alpha * (target_st - at->cur_st);
            if (fabsf(at->cur_st) < 0.002f && target_st == 0.0f) at->cur_st = 0.0f;

            /* rata_pitch switches to a different exact-octave algorithm at exactly
             * +-12/+-24 st; a gliding corrector must never land on those values. */
            float st_apply = at->cur_st;
            float a_st = fabsf(st_apply);
            if (fabsf(a_st - 12.0f) < 0.004f || fabsf(a_st - 24.0f) < 0.004f) {
                st_apply += (st_apply >= 0.0f) ? 0.005f : -0.005f;
            }

            rata_pitch_set_params(at->pitch_l, st_apply, false);
            rata_pitch_process(at->pitch_l, in_l + so, out_l + so, sn);
            /* Always advance L and R pitch engines symmetrically so silent/mono passages
             * never reset only pitch_r and cause right-ear filter transients. */
            if (at->pitch_r) {
                rata_pitch_set_params(at->pitch_r, st_apply, false);
                rata_pitch_process(at->pitch_r, in_r + so, out_r + so, sn);
            }
        }

        if (at->pitch_r) {
            for (uint32_t f = 0; f < chunk; ++f) {
                lr[(done + f) * 2u]      = out_l[f];
                lr[(done + f) * 2u + 1u] = out_r[f];
            }
        } else {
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

void rata_autotune_process_stereo(RataAutotune* at, float* lr, uint32_t frames) {
    rata_autotune_process_stereo_ext(at, lr, frames, NULL);
}
