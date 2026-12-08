#ifndef RATA_PROC_H
#define RATA_PROC_H

/* Audio Processor nodes. Each processor type lives in its own rata_proc_<type>.c file;
   rata_proc.c dispatches one stereo block to the processor selected by the node's proc_type.
   Buffers are interleaved stereo float (L, R, L, R ...). */

#include <windows.h>
#include "../../common/rata_types.h"
#include "../rata_notesrc.h"

#define RATA_PROC_MAX_STEP   1024u
#define RATA_PROC_TUNER_RING 49152u    /* floats of working memory the engine allocates (zeroed) for a Tuner */

/* Filter that follows a drawn frequency curve (rata_proc_eq.c) */
#define RATA_EQ_RES 64                     /* resonators in parallel, multiple of 16 */
#define RATA_EQ_K   256                    /* frequencies a target is given at */
typedef struct RataEqBank {
    bool        active;                    /* false: costs nothing, the signal passes */
    bool        have_curve;
    uint32_t    sr, ramp, ramp_len;        /* samples left of the crossfade between weights */
    float       pr[RATA_EQ_RES], pi[RATA_EQ_RES];
    float       w0[2 * RATA_EQ_RES + 1], w1[2 * RATA_EQ_RES + 1];   /* from / to; the last is the direct path */
    float       re[2][RATA_EQ_RES], im[2][RATA_EQ_RES];
    RataEqCurve curve;
} RataEqBank;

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
    /* Unweighted mean square of each block, and the highest momentary / short-term since the start */
    double        bsq[2];
    float         msq[2][RATA_LOUD_HIST];
    float         max_mom, max_sht;    /* LUFS, -200: none yet */
} RataLoudMeter;

/* Runtime state of one Audio Processor node. Heavy instances (effects,
   tuner ring) are created outside the audio thread and handed over by the engine. */
typedef struct RataProcState {
    bool          inited;

    /* Compressor / Limiter (gain reduction is read by the UI) */
    float         comp_gr_db;
    float         lim_gr_db;
    float         dyn_in_db;     /* Compressor / Limiter detector level of the last block */

    float         on_fade;       /* 0 = the dry signal, 1 = processed (switching on / off) */

    /* Vibrato */
    struct RataVib* vib;

    /* Auto-Tune / Vocoder: what they hear and play now, for the inspector */
    RataNoteStatus notes;

    /* Overdrive / Distortion / Fuzz / Delay / Reverb / Mic */
    struct RataFxDsp* fx;

    /* Tuner */
    float*        tuner_ring;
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
    uint32_t rev;                /* The settings are those of the last block with the same one; 0 = they may be others */
    uint32_t ext_notes[4];       /* Auto-Tune / Vocoder: held notes of the MIDI input or the keyboard (128-bit mask) */
    const RataMidiSeq* seq;      /* and their MIDI file, NULL = none */
    const float* sc;             /* Compressor / Gate / Vocoder: what the Sidechain pin (dst_pin 2) receives, stereo; NULL = not wired */
    float*   dry_tmp;            /* Scratch of RATA_PROC_MAX_STEP * 2 floats for Dry/Wet */
} RataProcCtx;

/* rata_proc.c */
void  rata_proc_state_reset(RataProcState* d); /* Clears everything: release instances first */
/* rata_proc_process with up to RATA_FX_LANES of one type at once: the same sound for a fraction of the work */
void  rata_proc_many(RataProcState* const* d, const RataNode* const* nd, float* const* lr, const RataProcCtx* ctx, int count, uint32_t step);
/* It has not run for a while and is about to: what its tail was then is not played now */
void  rata_proc_restart(RataProcState* d);
void  rata_proc_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx);
/* Samples the processor delays the signal with its current settings (lookahead, oversampling,
   Gain delay not included: that one is asked for) */
uint32_t rata_proc_latency(const RataProcState* d, const RataNode* nd, uint32_t sr);
void  rata_proc_blend_dry_wet(float* wet_lr, const float* dry_lr, uint32_t step, float mix);
static inline float rata_proc_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* One file per processor */
void  rata_proc_loudness_process(RataLoudMeter* m, const float* lr, uint32_t step, uint32_t sr);
/* Gated integrated loudness (LUFS, -200 when none) from a copy of RataLoudMeter.ig */
float rata_proc_loudness_integrated(const uint32_t* ig);
/* Loudness Range (LU, negative when there is not enough) from a copy of RataLoudMeter.st_ig */
float rata_proc_loudness_range(const uint32_t* st_ig);
void  rata_proc_tuner_process(RataProcState* d, const float* lr, uint32_t step, uint32_t sr, float ref);   /* ref: A4 in Hz */
void  rata_proc_tuner_bypass(RataProcState* d);

/* Vibrato: one heap instance per node, as the table-driven ones below */
typedef struct RataVib RataVib;
RataVib* rata_vib_create(uint32_t sr);
void     rata_vib_destroy(RataVib* d);
void     rata_vib_reset(RataVib* d);
void     rata_vib_process(RataVib* d, const RataNode* nd, float* lr, uint32_t step);
uint32_t rata_vib_latency(const RataNode* nd, uint32_t sr);


/* prepare() builds the tables of a sample rate (tens of ms, once): call it outside the audio
   thread. A bank starts zeroed; design() takes a new curve at any time and crossfades to it
   (a curve that is off or flat fades out and then costs nothing). */
void   rata_eq_bank_prepare(uint32_t sr);
void   rata_eq_bank_design(RataEqBank* q, const RataEqCurve* c, uint32_t sr);
/* Same from a target in dB at the RATA_EQ_K frequencies of rata_eq_bank_freqs (NULL until
   prepared), crossfading over ramp samples */
const float* rata_eq_bank_freqs(uint32_t sr);
void   rata_eq_bank_target(RataEqBank* q, const float* db, uint32_t sr, uint32_t ramp);
void   rata_eq_bank_process(RataEqBank* q, float* lr, uint32_t step);
float  rata_eq_bank_tick(RataEqBank* q, int ch, float x);   /* L then R of each frame */
void   rata_eq_bank_flush(RataEqBank* q);
void   rata_eq_bank_clear(RataEqBank* q);
double rata_eq_bank_mag_db(const RataEqBank* q, double f, double sr);

/* Table-driven processors (Overdrive, Distortion, Fuzz, Delay, Reverb, Mic, Transient):
   one heap instance per node, created outside the audio thread for the engine's sample rate
   and the node's current settings (init may be NULL for defaults). */
typedef struct RataFxDsp RataFxDsp;
RataFxDsp* rata_fx_dsp_create(int proc_type, uint32_t sr, const RataFxSettings* init);
void       rata_fx_dsp_destroy(RataFxDsp* f);
int        rata_fx_dsp_type(const RataFxDsp* f);
uint32_t   rata_fx_dsp_sr(const RataFxDsp* f);
#define RATA_FX_LANES 8
bool       rata_fx_dsp_lanes(int proc_type);     /* rata_fx_dsp_many knows how to do several of this type at once */
void       rata_fx_dsp_many(RataFxDsp* const* f, const RataNode* const* nd, float* const* lr, const RataProcCtx* ctx, int count, uint32_t step);
void       rata_fx_dsp_process(RataFxDsp* f, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx);   /* ctx NULL: nothing but the sound */
uint32_t   rata_fx_dsp_latency(const RataFxDsp* f, const RataFxSettings* fx, uint32_t sr);
void       rata_fx_dsp_bypass(RataFxDsp* f);   /* Clears tails once, cheap to call every block */
/* What an Auto-Tune or Vocoder hears and plays; false for other types */
bool       rata_fx_dsp_notes(const RataFxDsp* f, RataNoteStatus* o);
/* Compressor / Limiter meters of the last block; false for other types */
bool       rata_fx_dsp_meters(const RataFxDsp* f, float* in_db, float* gr_db);
/* Gain of each band of an EQ now, dynamics included; false for other types */
bool       rata_fx_dsp_eq_gains(const RataFxDsp* f, float* db);
/* Frequency response of a Mic Placement setting (dB at each hz[k]), for the inspector */
void       rata_mic_response(const RataFxSettings* fx, double sr, const float* hz, float* db, int n);
/* Response (dB at each hz[k]) of the fixed filters that work beside EQ curve curve of a
   processor (Drive pre / post, Delay feedback, Reverb wet); false when that curve has none */
bool       rata_fx_filter_response(const RataFxSettings* fx, int proc_type, int curve, double sr,
                                    const float* hz, float* db, int n);

#endif
