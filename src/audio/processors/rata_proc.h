#ifndef RATA_PROC_H
#define RATA_PROC_H

/* Audio Processor nodes. Each processor type lives in its own rata_proc_<type>.c file;
   rata_proc.c dispatches one stereo block to the processor selected by the node's proc_type.
   Buffers are interleaved stereo float (L, R, L, R ...). */

#include <windows.h>
#include "../../common/rata_types.h"
#include "../rata_pitch.h"
#include "../rata_autotune.h"
#include "../rata_midi.h"

#define RATA_PROC_MAX_STEP   1024u
#define RATA_PROC_TUNER_RING 8192u
#define RATA_PROC_TUNER_MASK (RATA_PROC_TUNER_RING - 1u)

typedef struct RataEqBiquad {
    float b0, b1, b2, a1, a2;
    float z1[2], z2[2];
} RataEqBiquad;

/* Loudness analyzer (ITU-R BS.1770): metered in the audio thread for every Loudness node, so
   nothing is missed while the inspector is closed, the window is minimized or the UI is busy.
   Every 100 ms block publishes momentary (400 ms) and short-term (3 s) loudness and the block's
   sample peak into a ring the UI reads by block number; momentary values above -70 LUFS fill the
   histogram the integrated (gated) loudness is computed from. */
#define RATA_LOUD_HIST 600u            /* 60 s of 100 ms blocks */
#define RATA_LOUD_BINS 750             /* 0.1 LU bins from -70 LUFS */
#define RATA_LOUD_BIN_LO (-70.0f)

typedef struct RataLoudMeter {
    bool          armed;               /* false: the next block starts the meter over */
    uint32_t      sr, blk_len, blk_pos;
    double        kf[2][5];            /* [stage] b0 b1 b2 a1 a2 */
    double        kz[2][2][2];         /* [channel][stage] state */
    double        acc;
    float         bpk[2];
    double        blk[30];             /* mean square of the last 30 blocks, newest first */
    int           blk_n;
    volatile LONG reset_req;           /* the UI asks for a fresh start (Integrated reset) */
    volatile LONG gen;                 /* +1 at each start over */
    volatile LONG seq;                 /* blocks published since the engine started */
    volatile LONG seq0;                /* seq at the last start over: older blocks belong to before */
    float         mom[RATA_LOUD_HIST]; /* [block % RATA_LOUD_HIST], LUFS (-200: none yet) */
    float         sht[RATA_LOUD_HIST];
    float         pk[2][RATA_LOUD_HIST]; /* linear sample peak of the block */
    uint32_t      ig[RATA_LOUD_BINS];
    float         max_pk;              /* linear, since the start */
    /* True peak (BS.1770-4 annex 2): 4x oversampling, 48-tap windowed sinc in 4 phases */
    float         tp_h[4][12];
    float         tp_x[2][24];         /* last 12 input samples, written twice (no wrap) */
    int           tp_pos;
    int           tp_quiet[2];         /* consecutive near-silent samples: skip oversampling */
    float         btp[2];
    float         tp[2][RATA_LOUD_HIST]; /* linear true peak of the block */
    float         max_tp;              /* linear, since the start */
    /* Short-term values above -70 LUFS, 0.1 LU bins: Loudness Range (EBU Tech 3342) */
    uint32_t      st_ig[RATA_LOUD_BINS];
} RataLoudMeter;

/* Runtime state of one Audio Processor node. Heavy instances (pitch shifters, auto-tune,
   tuner ring) are created outside the audio thread and handed over by the engine. */
typedef struct RataProcState {
    bool          inited;

    /* EQ */
    bool          eq_active;
    RataEqBiquad  bq[RATA_EQ_BANDS];

    /* Compressor / Limiter (gain reduction is read by the UI) */
    float         comp_env;
    float         comp_gr_db;
    float         lim_gain;
    float         lim_gr_db;
    float         dyn_in_db;     /* Compressor / Limiter detector level of the last block */

    /* Gain / Normalize */
    float         cur_gain;
    float         norm_env;
    float         norm_gain;

    /* Pitch */
    RataPitch*    pitch_l;
    RataPitch*    pitch_r;

    /* Vibrato */
    RataPitch*    vib_pitch_l;
    RataPitch*    vib_pitch_r;
    double        vib_phase;
    bool          vib_active;
    uint64_t      vib_silence_frames;

    /* Auto-Tune */
    RataAutotune* autotune;
    volatile LONG at_status_playing;
    volatile LONG at_status_midi;
    volatile LONG at_status_has_file;

    /* Overdrive / Distortion / Fuzz / Delay / Reverb / Mic */
    struct RataFxDsp* fx;

    /* Tuner */
    float*        tuner_ring;
    int           tuner_rpos;
    int           tuner_hop;
    float         smooth_hz;
    float         hist_hz[3];
    int           hist_idx;
    int           last_midi;
    int           silence_cnt;
    volatile LONG tuner_midi;
    float         tuner_cents;
    float         tuner_hz;

    /* Loudness analyzer */
    RataLoudMeter loud;
} RataProcState;

/* Per-block context supplied by the engine */
typedef struct RataProcCtx {
    uint32_t sr;                 /* Engine sample rate */
    uint32_t ext_notes[4];       /* Auto-Tune MIDI In / Keyboard held notes (128-bit mask) */
    float*   dry_tmp;            /* Scratch of RATA_PROC_MAX_STEP * 2 floats for Dry/Wet */
} RataProcCtx;

/* rata_proc.c */
void  rata_proc_state_reset(RataProcState* d); /* Clears everything: release instances first */
void  rata_proc_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx);
void  rata_proc_blend_dry_wet(float* wet_lr, const float* dry_lr, uint32_t step, float mix);
static inline float rata_proc_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* One file per processor */
void  rata_proc_loudness_process(RataLoudMeter* m, const float* lr, uint32_t step, uint32_t sr);
/* Gated integrated loudness (LUFS, -200 when none) from a copy of RataLoudMeter.ig */
float rata_proc_loudness_integrated(const uint32_t* ig);
/* Loudness Range (LU, negative when there is not enough) from a copy of RataLoudMeter.st_ig */
float rata_proc_loudness_range(const uint32_t* st_ig);
void  rata_proc_tuner_process(RataProcState* d, const float* lr, uint32_t step, uint32_t sr);
void  rata_proc_tuner_bypass(RataProcState* d);

void  rata_proc_autotune_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx);
void  rata_proc_autotune_bypass(RataProcState* d);

void  rata_proc_vibrato_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_vibrato_bypass(RataProcState* d);

void  rata_proc_pitch_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step);
void  rata_proc_pitch_bypass(RataProcState* d);

void  rata_proc_eq_update(RataProcState* d, const RataEqCurve* c, uint32_t sr); /* Outside the audio block */
void  rata_proc_eq_process(RataProcState* d, float* lr, uint32_t step);

/* EQ bank of a drawn curve (RATA_EQ_BANDS biquads), shared with the other processors' curves.
   design() returns false when the curve is off or flat (the bank is then left untouched). */
bool   rata_eq_bank_design(RataEqBiquad* bq, const RataEqCurve* c, uint32_t sr);
void   rata_eq_bank_process(RataEqBiquad* bq, float* lr, uint32_t step);
float  rata_eq_bank_tick(RataEqBiquad* bq, int ch, float x);
void   rata_eq_bank_flush(RataEqBiquad* bq);
double rata_eq_bank_mag_db(const RataEqBiquad* bq, double f, double sr);

/* Table-driven processors (Overdrive, Distortion, Fuzz, Delay, Reverb, Mic, Transient):
   one heap instance per node, created outside the audio thread for the engine's sample rate
   and the node's current settings (init may be NULL for defaults). */
typedef struct RataFxDsp RataFxDsp;
RataFxDsp* rata_fx_dsp_create(int proc_type, uint32_t sr, const RataFxSettings* init);
void       rata_fx_dsp_destroy(RataFxDsp* f);
int        rata_fx_dsp_type(const RataFxDsp* f);
uint32_t   rata_fx_dsp_sr(const RataFxDsp* f);
void       rata_fx_dsp_process(RataFxDsp* f, const RataNode* nd, float* lr, uint32_t step);
void       rata_fx_dsp_bypass(RataFxDsp* f);   /* Clears tails once, cheap to call every block */
/* Compressor / Limiter meters of the last block; false for other types */
bool       rata_fx_dsp_meters(const RataFxDsp* f, float* in_db, float* gr_db);
/* Frequency response of a Mic Placement setting (dB at each hz[k]), for the inspector */
void       rata_mic_response(const RataFxSettings* fx, double sr, const float* hz, float* db, int n);
/* Response (dB at each hz[k]) of the fixed filters that work beside EQ curve curve of a
   processor (Drive pre / post, Delay feedback, Reverb wet); false when that curve has none */
bool       rata_fx_filter_response(const RataFxSettings* fx, int proc_type, int curve, double sr,
                                    const float* hz, float* db, int n);

void  rata_proc_compressor_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_compressor_bypass(RataProcState* d);

void  rata_proc_limiter_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_limiter_bypass(RataProcState* d);

void  rata_proc_normalize_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_normalize_bypass(RataProcState* d);

void  rata_proc_gain_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, bool on);

#endif
