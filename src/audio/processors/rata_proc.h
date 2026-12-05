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

void  rata_proc_compressor_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_compressor_bypass(RataProcState* d);

void  rata_proc_limiter_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_limiter_bypass(RataProcState* d);

void  rata_proc_normalize_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr);
void  rata_proc_normalize_bypass(RataProcState* d);

void  rata_proc_gain_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, bool on);

#endif
