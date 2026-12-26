#ifndef RATA_FX_H
#define RATA_FX_H

/* Table-driven processors: Overdrive, Distortion, Fuzz, Delay, Reverb and Mic Placement.
   Each one is described by a table of parameters (value, default range, hard limits, display)
   and curves (edited with the same point editor as the EQ). The inspector, the config file
   and the DSP all work from these tables, so every parameter gets editable min/max bounds,
   exact manual entry and double-click reset the same way. */

#include "rata_types.h"
#include <wchar.h>

typedef enum RataFxParamKind {
    RATA_FXP_NUM    = 0,  /* Continuous value with editable range */
    RATA_FXP_CHOICE = 1,  /* One of a list (stored as its index) */
    RATA_FXP_TOGGLE = 2   /* 0 / 1 */
} RataFxParamKind;

typedef enum RataFxCurveKind {
    RATA_FXC_EQ       = 0, /* Frequency (Hz, log) vs gain (dB), like the EQ processor */
    RATA_FXC_TRANSFER = 1, /* Waveshaper transfer: input level vs output level */
    RATA_FXC_WAVE     = 2, /* One cycle of a reference sine as it comes out (phase vs level) */
    RATA_FXC_TONE     = 3, /* Picture tone curve: input 0..1 vs output 0..1 (identity = neutral) */
    RATA_FXC_HUE      = 4, /* Hue 0..360 deg vs adjustment -100..100 % (flat 0 = neutral, periodic) */
    RATA_FXC_LUMA     = 5  /* Luma 0..1 vs adjustment -100..100 % (flat 0 = neutral) */
} RataFxCurveKind;

typedef struct RataFxParamDesc {
    const char*        key;        /* Config key */
    const char*        label;      /* Inspector label */
    const char*        unit;       /* Display unit ("dB", "Hz", "ms", "%" ...) */
    uint8_t            kind;       /* RataFxParamKind */
    uint8_t            log;        /* Slider maps logarithmically; from a minimum of 0, by a cube (fine near 0) */
    int8_t             dec;        /* Display decimals */
    float              def, lo, hi;          /* Default value and default slider range */
    float              hard_lo, hard_hi;     /* Limits any value or bound is clamped to */
    const char* const* choices;
    uint8_t            n_choices;
    int8_t             vis_p;      /* Shown only when choice/toggle param vis_p has a value whose bit is in vis_m;
                                      for a numeric vis_p: when it is above its hard minimum ("off")
                                      (-1 = always, -2 = never) */
    uint32_t           vis_m;
    const char*        section;    /* Section title drawn before this parameter (NULL = none) */
    uint8_t            ui;         /* RataFxWidget: how the inspector presents it */
} RataFxParamDesc;

/* Inspector control of a parameter, chosen for the clearest, most direct handling:
   - SLIDER: value box, slider between editable min / max.
   - DIAL: rotary control. A parameter in degrees whose hard range fits one turn is shown as
     the real direction (mic angle, rotation, hue: drag around the centre); anything else
     sweeps 270 degrees over its min / max (drag up / down).
   - PAD: two consecutive parameters (this one = X, the next = Y, marked PAD_Y) edited as
     one point on a 2D field (position, white balance, mic placement).
   - WHEEL: color wheel for a master value and its R, G, B offsets (the next three
     parameters, marked WHEEL_CH): the wheel sets the balance between channels, a slider
     the master. Consecutive wheels share a grid.
   - RANGE: two consecutive parameters, the low and the high end of one span (this one = low,
     the next = high, marked RANGE_HI), on one track with two handles that cannot cross; the
     part between them moves both.
   - STEPS: a whole number (voices, colors): minus / plus buttons; never holds a fraction. */
typedef enum RataFxWidget {
    RATA_FXW_SLIDER = 0,
    RATA_FXW_DIAL,
    RATA_FXW_PAD,
    RATA_FXW_PAD_Y,
    RATA_FXW_WHEEL,
    RATA_FXW_WHEEL_CH,
    RATA_FXW_RANGE,
    RATA_FXW_RANGE_HI,
    RATA_FXW_STEPS
} RataFxWidget;

typedef struct RataFxCurveDesc {
    const char* key;
    const char* label;
    uint8_t     kind;              /* RataFxCurveKind */
    int8_t      vis_p;
    uint32_t    vis_m;
} RataFxCurveDesc;

typedef struct RataFxDef {
    int                    proc_type;
    int                    n_params;
    const RataFxParamDesc* params;
    int                    n_curves;
    const RataFxCurveDesc* curves;
} RataFxDef;

/* ---- Parameter indices --------------------------------------------------------------------
   Every processor is one engine whose continuous, combinable controls cover its whole field:
   there are no "models" of particular gear, any character is reached by configuration. */

/* Overdrive, Distortion and Fuzz are the same engine with the same controls; only their
   defaults and default ranges differ. */
enum {
    RATA_DRV_OS = 0, RATA_DRV_INPUT,
    /* Band split: lows below the split bypass the clipper (clean low end under the crunch) */
    RATA_DRV_SPLIT, RATA_DRV_LOW_LEVEL,
    /* Pre-shaping (what reaches the clipper) */
    RATA_DRV_PRE_LOWCUT, RATA_DRV_PRE_HICUT, RATA_DRV_PRE_MID_FREQ, RATA_DRV_PRE_MID_GAIN, RATA_DRV_PRE_MID_Q,
    RATA_DRV_EMPH, RATA_DRV_EMPH_FREQ,
    /* Gain stages */
    RATA_DRV_STAGES, RATA_DRV_DRIVE, RATA_DRV_COUPLING, RATA_DRV_ROLLOFF, RATA_DRV_INVERT,
    /* Clipping curve */
    RATA_DRV_KNEE, RATA_DRV_ASYM, RATA_DRV_EVEN, RATA_DRV_BIAS, RATA_DRV_CROSSOVER, RATA_DRV_FOLD,
    RATA_DRV_RECTIFY, RATA_DRV_HYSTERESIS, RATA_DRV_SLEW, RATA_DRV_CURVE_MIX, RATA_DRV_WAVE_MIX,
    /* Dynamics */
    RATA_DRV_SAG, RATA_DRV_SAG_TIME, RATA_DRV_BIAS_DRIFT, RATA_DRV_GATE, RATA_DRV_GATE_REL,
    /* Power stage */
    RATA_DRV_POWER, RATA_DRV_POWER_DRIVE, RATA_DRV_POWER_KNEE, RATA_DRV_POWER_CROSS,
    /* Tone stack */
    RATA_DRV_BASS, RATA_DRV_BASS_FREQ, RATA_DRV_MID, RATA_DRV_MID_FREQ, RATA_DRV_MID_Q,
    RATA_DRV_TREBLE, RATA_DRV_TREBLE_FREQ, RATA_DRV_PRESENCE, RATA_DRV_PRESENCE_FREQ,
    RATA_DRV_POST_LOWCUT, RATA_DRV_POST_HICUT,
    /* Output */
    RATA_DRV_OUTPUT, RATA_DRV_AUTOGAIN, RATA_DRV_MIX, RATA_DRV_COUNT
};
enum { RATA_DRV_C_PRE = 0, RATA_DRV_C_POST, RATA_DRV_C_SHAPE, RATA_DRV_C_WAVE, RATA_DRV_C_COUNT };

/* Parameters of the static clipping curve (what the shaper tables are built from) */
typedef struct RataDriveCurveParams {
    float knee, asym, even, cross, fold, rect, hyst, curve_mix, wave_mix;
} RataDriveCurveParams;
void  rata_drive_curve_params(const RataFxSettings* fx, RataDriveCurveParams* cp);
/* Static transfer of the clipper for x (after drive and bias); also used to draw it.
   shape / wave: the curves sampled at n uniform points (rata_curve_sample), or NULL.
   aux receives the half gap between falling and rising branches (hysteresis / drawn wave). */
double rata_drive_curve_eval(const RataDriveCurveParams* cp, double x,
                             const float* shape, int shape_n, float shape_x0, float shape_x1,
                             const float* wave, int wave_n, double* aux);

enum {
    RATA_DLY_MODE = 0, RATA_DLY_SYNC, RATA_DLY_TIME, RATA_DLY_BPM, RATA_DLY_DIV, RATA_DLY_OFFSET,
    RATA_DLY_FEEDBACK, RATA_DLY_CROSSFEED, RATA_DLY_LOWCUT, RATA_DLY_HICUT, RATA_DLY_SAT, RATA_DLY_SAT_ASYM,
    RATA_DLY_DIFFUSE, RATA_DLY_DIFF_SIZE,
    RATA_DLY_MOD_RATE, RATA_DLY_MOD_DEPTH, RATA_DLY_MOD_PHASE, RATA_DLY_FLUTTER_RATE, RATA_DLY_FLUTTER_DEPTH,
    RATA_DLY_DRIFT, RATA_DLY_GLIDE,
    RATA_DLY_DUCK, RATA_DLY_DUCK_THRESH, RATA_DLY_DUCK_REL, RATA_DLY_WIDTH, RATA_DLY_FREEZE,
    RATA_DLY_OUTPUT, RATA_DLY_MIX, RATA_DLY_COUNT
};
enum { RATA_DLY_C_FB = 0, RATA_DLY_C_COUNT };
enum { RATA_DLY_MODE_STEREO = 0, RATA_DLY_MODE_PINGPONG, RATA_DLY_MODE_MONO };

enum {
    RATA_RVB_SYNC = 0, RATA_RVB_PREDELAY, RATA_RVB_BPM, RATA_RVB_DIV,
    /* Space */
    RATA_RVB_SIZE, RATA_RVB_SPREAD, RATA_RVB_DENSITY,
    /* Early reflections */
    RATA_RVB_ER_LEVEL, RATA_RVB_ER_SIZE, RATA_RVB_ER_SPREAD,
    /* Diffusion */
    RATA_RVB_DIFFUSION, RATA_RVB_DIFF_SIZE, RATA_RVB_DISPERSION, RATA_RVB_DISP_FREQ,
    /* Decay */
    RATA_RVB_DECAY, RATA_RVB_BASS_MULT, RATA_RVB_BASS_FREQ, RATA_RVB_HF_MULT, RATA_RVB_HF_FREQ,
    /* Modulation */
    RATA_RVB_MOD_RATE, RATA_RVB_MOD_DEPTH,
    /* Output */
    RATA_RVB_LATE_LEVEL, RATA_RVB_LOWCUT, RATA_RVB_HICUT, RATA_RVB_WIDTH, RATA_RVB_DUCK, RATA_RVB_DUCK_THRESH, RATA_RVB_DUCK_REL,
    RATA_RVB_FREEZE, RATA_RVB_OUTPUT, RATA_RVB_MIX, RATA_RVB_COUNT
};
enum { RATA_RVB_C_WET = 0, RATA_RVB_C_COUNT };

enum {
    /* Microphone (its own response, built from physical parameters) */
    RATA_MIC_PATTERN = 0, RATA_MIC_DIAPHRAGM, RATA_MIC_LF_ROLLOFF, RATA_MIC_PRES_FREQ, RATA_MIC_PRES_GAIN,
    RATA_MIC_PRES_Q, RATA_MIC_AIR_FREQ, RATA_MIC_AIR_GAIN, RATA_MIC_HF_ROLLOFF,
    /* Placement */
    RATA_MIC_SPEAKER, RATA_MIC_POSITION, RATA_MIC_DISTANCE, RATA_MIC_ANGLE,
    /* Electronics */
    RATA_MIC_NEEDS_PHANTOM, RATA_MIC_PHANTOM_MIN, RATA_MIC_PHANTOM, RATA_MIC_MAX_SPL, RATA_MIC_SPL,
    RATA_MIC_PAD, RATA_MIC_LOWCUT, RATA_MIC_NOISE,
    /* Output */
    RATA_MIC_ROOM, RATA_MIC_TOF, RATA_MIC_LEVEL_COMP, RATA_MIC_OS, RATA_MIC_OUTPUT, RATA_MIC_MIX, RATA_MIC_COUNT
};
enum { RATA_MIC_C_RESP = 0, RATA_MIC_C_COUNT };

enum {
    RATA_TRS_ATTACK = 0, RATA_TRS_ATTACK_TIME, RATA_TRS_SUSTAIN, RATA_TRS_SUSTAIN_TIME, RATA_TRS_SENS,
    RATA_TRS_SMOOTH, RATA_TRS_LOOKAHEAD,
    RATA_TRS_DET_LOWCUT, RATA_TRS_DET_HICUT, RATA_TRS_BAND_LOW, RATA_TRS_BAND_HIGH, RATA_TRS_LINK,
    RATA_TRS_CLIP, RATA_TRS_OUTPUT, RATA_TRS_MIX, RATA_TRS_COUNT
};
enum { RATA_TRS_C_COUNT = 0 };

/* Compressor: static curve (threshold, ratio, soft knee, range), timing (attack, hold,
   release in the gain-reduction domain), detector (peak to sine-calibrated RMS, sidechain low
   cut, stereo link, lookahead) and output (makeup, auto makeup, parallel mix) */
enum {
    RATA_CMP_THRESH = 0, RATA_CMP_RATIO, RATA_CMP_KNEE, RATA_CMP_RANGE,
    RATA_CMP_ATTACK, RATA_CMP_HOLD, RATA_CMP_RELEASE, RATA_CMP_ADAPT,
    RATA_CMP_DETECT, RATA_CMP_RMS_TIME, RATA_CMP_SC_HPF, RATA_CMP_SC_LPF, RATA_CMP_LINK, RATA_CMP_LOOKAHEAD, RATA_CMP_LISTEN,
    RATA_CMP_UP_RANGE, RATA_CMP_UP_THRESH, RATA_CMP_UP_RATIO,
    RATA_CMP_MAKEUP, RATA_CMP_AUTO_MAKEUP, RATA_CMP_MIX, RATA_CMP_COUNT
};
/* Limiter: input gain into a ceiling with a soft knee; lookahead brickwall (no sample above
   the ceiling), release, stereo link */
enum {
    RATA_LIM_INPUT = 0, RATA_LIM_CEILING, RATA_LIM_KNEE, RATA_LIM_RELEASE, RATA_LIM_ADAPT, RATA_LIM_LOOKAHEAD,
    RATA_LIM_LINK, RATA_LIM_TRUE_PEAK, RATA_LIM_COUNT
};
#define RATA_DYN_MAX_LOOKAHEAD_MS 20.0f

/* EQ: a drawn curve plus RATA_EQ_NB parametric bands. Each band is any filter type, works on the
   stereo signal or only on mid, side, left or right, and can be dynamic (its gain moves with the
   level inside the band), so one EQ is also a de-esser, a dynamic EQ and a multiband compressor
   or expander. The parameters of band b are RATA_EQ_BAND(b, RATA_EQB_...). */
#define RATA_EQ_NB 8
enum {
    RATA_EQB_TYPE = 0, RATA_EQB_FREQ, RATA_EQB_GAIN, RATA_EQB_Q, RATA_EQB_SLOPE, RATA_EQB_CHAN,
    RATA_EQB_DYN, RATA_EQB_THRESH, RATA_EQB_RATIO, RATA_EQB_RANGE, RATA_EQB_ATTACK, RATA_EQB_RELEASE,
    RATA_EQB_COUNT
};
enum { RATA_EQT_OFF = 0, RATA_EQT_BELL, RATA_EQT_LOW_SHELF, RATA_EQT_HIGH_SHELF, RATA_EQT_LOW_CUT, RATA_EQT_HIGH_CUT,
       RATA_EQT_NOTCH, RATA_EQT_BAND_PASS, RATA_EQT_TILT, RATA_EQT_COUNT };
enum { RATA_EQCH_STEREO = 0, RATA_EQCH_MID, RATA_EQCH_SIDE, RATA_EQCH_LEFT, RATA_EQCH_RIGHT };
enum { RATA_EQD_OFF = 0, RATA_EQD_ABOVE, RATA_EQD_BELOW };
enum { RATA_EQ_EDIT = 0, RATA_EQ_LISTEN, RATA_EQ_B0,
       RATA_EQ_OUTPUT = RATA_EQ_B0 + RATA_EQ_NB * RATA_EQB_COUNT, RATA_EQ_MIX, RATA_EQ_COUNT };
#define RATA_EQ_BAND(b, p) (RATA_EQ_B0 + (b) * RATA_EQB_COUNT + (p))
enum { RATA_EQ_C_DRAWN = 0, RATA_EQ_C_COUNT };
/* A type whose Gain parameter does something / one that is always on at its frequency */
static inline bool rata_eqt_has_gain(int t) { return t == RATA_EQT_BELL || t == RATA_EQT_LOW_SHELF || t == RATA_EQT_HIGH_SHELF || t == RATA_EQT_TILT; }
static inline bool rata_eqt_has_slope(int t) { return t == RATA_EQT_LOW_CUT || t == RATA_EQT_HIGH_CUT; }

/* Gain: everything done to a signal's level, channels and timing without changing its tone */
enum {
    RATA_GAI_LEVEL = 0, RATA_GAI_PAN, RATA_GAI_PAN_LAW, RATA_GAI_CHANNELS, RATA_GAI_WIDTH, RATA_GAI_MONO_BELOW,
    RATA_GAI_INV_L, RATA_GAI_INV_R, RATA_GAI_DELAY, RATA_GAI_DELAY_LR, RATA_GAI_DC, RATA_GAI_COUNT
};
enum { RATA_GCH_STEREO = 0, RATA_GCH_SWAP, RATA_GCH_MONO, RATA_GCH_LEFT, RATA_GCH_RIGHT, RATA_GCH_MID, RATA_GCH_SIDE };
#define RATA_GAI_MAX_DELAY_MS 1000.0f

/* Normalize: rides the level toward a target, measured as loudness (K-weighted), RMS or peak */
enum {
    RATA_NRM_STANDARD = 0, RATA_NRM_TARGET, RATA_NRM_MEASURE, RATA_NRM_WINDOW, RATA_NRM_RISE, RATA_NRM_FALL,
    RATA_NRM_MAX_GAIN, RATA_NRM_MAX_CUT, RATA_NRM_GATE, RATA_NRM_CEILING, RATA_NRM_COUNT
};
enum { RATA_NRMM_LOUDNESS = 0, RATA_NRMM_RMS, RATA_NRMM_PEAK };

/* Noise Reduction: learns or follows the noise and removes it through a zero-latency filter
   redesigned from the spectrum; hum has its own notches */
enum {
    RATA_DNS_PROFILE = 0, RATA_DNS_REDUCE, RATA_DNS_THRESH, RATA_DNS_KNEE, RATA_DNS_ATTACK, RATA_DNS_RELEASE, RATA_DNS_ONSET,
    RATA_DNS_SMOOTH, RATA_DNS_ADAPT, RATA_DNS_LO, RATA_DNS_HI, RATA_DNS_LOOKAHEAD,
    RATA_DNS_HUM, RATA_DNS_HUM_FREQ, RATA_DNS_HUM_HARM, RATA_DNS_HUM_WIDTH,
    RATA_DNS_LISTEN, RATA_DNS_MIX, RATA_DNS_COUNT
};
enum { RATA_DNSP_FOLLOW = 0, RATA_DNSP_LEARN, RATA_DNSP_HOLD };
enum { RATA_DNS_C_WEIGHT = 0, RATA_DNS_C_COUNT };

/* Hum Removal: the mains (found or chosen) and its harmonics up to Up To, followed and subtracted */
enum { RATA_HUM_MAINS = 0, RATA_HUM_AMOUNT, RATA_HUM_UPTO, RATA_HUM_FOLLOW, RATA_HUM_HOLD, RATA_HUM_LISTEN, RATA_HUM_COUNT };
enum { RATA_HUMM_AUTO = 0, RATA_HUMM_50, RATA_HUMM_60 };      /* the same as RATA_DEHUM_* (audio/rata_dehum.h) */

/* Pitch: moves the partials of the spectrum; formants can stay or move on their own */
enum { RATA_PTX_SHIFT = 0, RATA_PTX_KEEP, RATA_PTX_FORMANT, RATA_PTX_DELAY, RATA_PTX_MIX, RATA_PTX_COUNT };

/* Auto-Tune and Vocoder. Their notes come from the at_* settings of the node; PLAYED follows at_mode
   (1: a MIDI file, a device or the keyboard plays them) and is not shown. */
enum {
    RATA_ATN_PLAYED = 0, RATA_ATN_TUNE, RATA_ATN_STEADY, RATA_ATN_SPEED, RATA_ATN_HOLD, RATA_ATN_OCTAVE,
    RATA_ATN_KEEP, RATA_ATN_FORMANT,
    RATA_ATN_LISTEN, RATA_ATN_LO, RATA_ATN_HI, RATA_ATN_REF,
    RATA_ATN_DELAY, RATA_ATN_MIX, RATA_ATN_COUNT
};
enum {
    RATA_VOC_P_PLAYED = 0, RATA_VOC_P_CARRIER, RATA_VOC_P_SPREAD, RATA_VOC_P_EVEN, RATA_VOC_P_HARMONY, RATA_VOC_P_OCTAVE,
    RATA_VOC_P_FOLLOW, RATA_VOC_P_GLIDE,
    RATA_VOC_P_BANDS, RATA_VOC_P_FORMANT, RATA_VOC_P_CONSONANTS, RATA_VOC_P_CLEAN, RATA_VOC_P_ATTACK, RATA_VOC_P_RELEASE,
    RATA_VOC_P_LO, RATA_VOC_P_HI, RATA_VOC_P_REF,
    RATA_VOC_P_DELAY, RATA_VOC_P_LEVEL, RATA_VOC_P_MIX, RATA_VOC_P_COUNT
};
typedef char RataChkPlayed[(int)RATA_ATN_PLAYED == (int)RATA_VOC_P_PLAYED ? 1 : -1];

/* Gate: downward expander (threshold, ratio, knee, range) with a hysteresis that keeps it open,
   attack / hold / release, filtered detector, lookahead. A high ratio is a gate, a low one a
   gentle expander. */
enum {
    RATA_GTE_THRESH = 0, RATA_GTE_RATIO, RATA_GTE_KNEE, RATA_GTE_RANGE, RATA_GTE_HYST,
    RATA_GTE_ATTACK, RATA_GTE_HOLD, RATA_GTE_RELEASE,
    RATA_GTE_DET_LOWCUT, RATA_GTE_DET_HICUT, RATA_GTE_LINK, RATA_GTE_LOOKAHEAD, RATA_GTE_LISTEN,
    RATA_GTE_MIX, RATA_GTE_COUNT
};

/* Modulation oscillator shapes (Modulation and Filter) */
enum { RATA_LFO_SINE = 0, RATA_LFO_TRIANGLE, RATA_LFO_RAMP_UP, RATA_LFO_RAMP_DOWN, RATA_LFO_SQUARE,
       RATA_LFO_RANDOM, RATA_LFO_HOLD, RATA_LFO_DRAWN, RATA_LFO_SHAPE_COUNT };

/* Modulation: one oscillator moves three things that can be combined: delayed voices (chorus,
   flanger, doubler, vibrato), an all-pass chain (phaser) and the level (tremolo, harmonic
   tremolo, auto-pan) */
enum {
    RATA_MOD_SYNC = 0, RATA_MOD_RATE, RATA_MOD_BPM, RATA_MOD_DIV, RATA_MOD_SHAPE, RATA_MOD_PHASE, RATA_MOD_DRIFT,
    RATA_MOD_VOICES, RATA_MOD_DELAY, RATA_MOD_DEPTH, RATA_MOD_SPREAD, RATA_MOD_VPAN, RATA_MOD_FEEDBACK, RATA_MOD_VMIX,
    RATA_MOD_STAGES, RATA_MOD_PH_FREQ, RATA_MOD_PH_SWEEP, RATA_MOD_PH_FB, RATA_MOD_PH_MIX,
    RATA_MOD_TREM, RATA_MOD_HARM, RATA_MOD_HARM_FREQ, RATA_MOD_PAN,
    RATA_MOD_LOW_KEEP, RATA_MOD_HICUT, RATA_MOD_WIDTH, RATA_MOD_OUTPUT, RATA_MOD_MIX, RATA_MOD_COUNT
};
enum { RATA_MOD_C_WAVE = 0, RATA_MOD_C_COUNT };
#define RATA_MOD_MAX_VOICES 8

/* Filter: resonant filter (low-pass to band-pass to high-pass) whose cutoff follows an
   oscillator and the level of the playing */
enum {
    RATA_FLT_CUTOFF = 0, RATA_FLT_RES, RATA_FLT_MORPH, RATA_FLT_SLOPE, RATA_FLT_DRIVE,
    RATA_FLT_SYNC, RATA_FLT_RATE, RATA_FLT_BPM, RATA_FLT_DIV, RATA_FLT_SHAPE, RATA_FLT_LFO, RATA_FLT_PHASE, RATA_FLT_RETRIG,
    RATA_FLT_ENV, RATA_FLT_ENV_THRESH, RATA_FLT_ENV_SPAN, RATA_FLT_ENV_ATT, RATA_FLT_ENV_REL,
    RATA_FLT_GLIDE, RATA_FLT_LOW_KEEP, RATA_FLT_OUTPUT, RATA_FLT_MIX, RATA_FLT_COUNT
};
enum { RATA_FLT_C_WAVE = 0, RATA_FLT_C_COUNT };

/* Gain reduction (dB, <= 0) of the compressor's static curve for a detector level in dB */
float rata_comp_curve_gr(float in_db, float thresh, float ratio, float knee, float range);
/* Gain (dB, <= 0) of the gate's static curve for a detector level in dB, with the gate closed */
float rata_gate_curve_gr(float in_db, float thresh, float ratio, float knee, float range);
/* Auto makeup of a compressor setting (dB) */
/* Upward compression: gain (dB, >= 0) of a level under its threshold, up to range */
float rata_comp_curve_up(float in_db, float thresh, float ratio, float knee, float range);
float rata_comp_auto_makeup(float thresh, float ratio, float knee, float range);
/* Limiter static curve: output level (dB) of an input level (dB, after input gain); never
   above the ceiling, the knee starts knee / 2 below it */
float rata_lim_curve(float in_db, float ceiling, float knee);

/* ---- Video processors ----------------------------------------------------------------------
   Same idea as the audio side: one engine per field, every control continuous and combinable.
   Pixel sizes (radii, offsets) are given for a 1080-line picture and scale with the view. */

/* Color: primary and secondary grading */
enum {
    RATA_VCC_CAMERA = 0,                                   /* RataCamLog (video/rata_camlog.h) */
    RATA_VCC_EXPOSURE, RATA_VCC_TEMP, RATA_VCC_TINT,
    RATA_VCC_CONTRAST, RATA_VCC_PIVOT, RATA_VCC_SHADOWS, RATA_VCC_HIGHLIGHTS,
    RATA_VCC_BLACK_IN, RATA_VCC_WHITE_IN, RATA_VCC_BLACK_OUT, RATA_VCC_WHITE_OUT,
    RATA_VCC_LIFT, RATA_VCC_LIFT_R, RATA_VCC_LIFT_G, RATA_VCC_LIFT_B,
    RATA_VCC_GAMMA, RATA_VCC_GAMMA_R, RATA_VCC_GAMMA_G, RATA_VCC_GAMMA_B,
    RATA_VCC_GAIN, RATA_VCC_GAIN_R, RATA_VCC_GAIN_G, RATA_VCC_GAIN_B,
    RATA_VCC_OFFSET, RATA_VCC_OFFSET_R, RATA_VCC_OFFSET_G, RATA_VCC_OFFSET_B,
    RATA_VCC_SAT, RATA_VCC_VIBRANCE, RATA_VCC_HUE,
    RATA_VCC_RANGE, RATA_VCC_MIX,
    RATA_VCC_SH_RANGE, RATA_VCC_HL_RANGE,
    RATA_VCC_MIX_RR, RATA_VCC_MIX_RG, RATA_VCC_MIX_RB,   /* channel mixer: output R from R, G, B ... */
    RATA_VCC_MIX_GR, RATA_VCC_MIX_GG, RATA_VCC_MIX_GB,
    RATA_VCC_MIX_BR, RATA_VCC_MIX_BG, RATA_VCC_MIX_BB,
    RATA_VCC_LUT_POS, RATA_VCC_LUT_MIX, RATA_VCC_COUNT
};
enum {
    RATA_VCC_C_RGB = 0, RATA_VCC_C_R, RATA_VCC_C_G, RATA_VCC_C_B,
    RATA_VCC_C_HUE_SAT, RATA_VCC_C_HUE_HUE, RATA_VCC_C_LUMA_SAT,
    RATA_VCC_C_HUE_LUMA, RATA_VCC_C_SAT_SAT, RATA_VCC_C_LUMA_LUMA, RATA_VCC_C_COUNT
};

/* Detail: denoise, blur, local contrast, sharpening */
enum {
    RATA_VDT_DENOISE = 0, RATA_VDT_DN_RADIUS, RATA_VDT_DN_THRESH,
    RATA_VDT_BLUR, RATA_VDT_BLUR_ASPECT,
    RATA_VDT_CLARITY, RATA_VDT_CL_RADIUS,
    RATA_VDT_SHARPEN, RATA_VDT_SH_RADIUS, RATA_VDT_SH_THRESH,
    RATA_VDT_MIX, RATA_VDT_COUNT
};
enum { RATA_VDT_C_COUNT = 0 };

/* Keyer: chroma / luma key with a real alpha matte */
enum {
    RATA_VKY_MODE = 0, RATA_VKY_KEY_HUE, RATA_VKY_KEY_SAT, RATA_VKY_TOLERANCE, RATA_VKY_SOFTNESS,
    RATA_VKY_LUMA_LOW, RATA_VKY_LUMA_HIGH, RATA_VKY_LUMA_SOFT,
    RATA_VKY_CHOKE, RATA_VKY_FEATHER, RATA_VKY_MATTE_GAMMA, RATA_VKY_INVERT,
    RATA_VKY_SPILL, RATA_VKY_SPILL_RANGE,
    RATA_VKY_VIEW, RATA_VKY_BG, RATA_VKY_BG_R, RATA_VKY_BG_G, RATA_VKY_BG_B,
    RATA_VKY_MIX,
    RATA_VKY_SAT_SOFT, RATA_VKY_CLIP_BLACK, RATA_VKY_CLIP_WHITE,
    RATA_VKY_SHAPE, RATA_VKY_SHAPE_X, RATA_VKY_SHAPE_Y, RATA_VKY_SHAPE_W, RATA_VKY_SHAPE_H, RATA_VKY_SHAPE_ROT,
    RATA_VKY_SHAPE_ROUND, RATA_VKY_SHAPE_FEATHER, RATA_VKY_SHAPE_INVERT, RATA_VKY_COUNT
};
enum { RATA_VKY_C_COUNT = 0 };
enum { RATA_VKY_MODE_CHROMA = 0, RATA_VKY_MODE_LUMA, RATA_VKY_MODE_NONE /* shape only */ };
enum { RATA_VKY_VIEW_COMPOSITE = 0, RATA_VKY_VIEW_MATTE, RATA_VKY_VIEW_SOURCE };

/* Stylize: lens and film character */
enum {
    RATA_VST_VIGNETTE = 0, RATA_VST_VIG_SIZE, RATA_VST_VIG_ROUND, RATA_VST_VIG_FEATHER,
    RATA_VST_GLOW, RATA_VST_GLOW_THRESH, RATA_VST_GLOW_RADIUS,
    RATA_VST_CA,
    RATA_VST_GRAIN, RATA_VST_GRAIN_SIZE, RATA_VST_GRAIN_COLOR, RATA_VST_GRAIN_ANIM,
    RATA_VST_POSTERIZE, RATA_VST_PIXELATE, RATA_VST_SCANLINES, RATA_VST_SCAN_SPACING,
    RATA_VST_MIX, RATA_VST_COUNT
};
enum { RATA_VST_C_COUNT = 0 };

/* Transform: geometry of the picture inside its box */
enum {
    RATA_VTR_FLIP_H = 0, RATA_VTR_FLIP_V, RATA_VTR_ROTATE, RATA_VTR_ZOOM, RATA_VTR_ZOOM_X, RATA_VTR_ZOOM_Y,
    RATA_VTR_PAN_X, RATA_VTR_PAN_Y, RATA_VTR_SKEW_X, RATA_VTR_SKEW_Y, RATA_VTR_EDGE, RATA_VTR_COUNT
};
enum { RATA_VTR_C_COUNT = 0 };
enum { RATA_VTR_EDGE_BLACK = 0, RATA_VTR_EDGE_TRANSPARENT, RATA_VTR_EDGE_CLAMP, RATA_VTR_EDGE_MIRROR, RATA_VTR_EDGE_WRAP };

/* ---- API ---------------------------------------------------------------------------------- */

/* True for the audio processor types described here */
/* ---- Analyzers (settings of what the inspector shows; the signal is not touched) ---------- */
enum { RATA_AWF_CHANNELS = 0, RATA_AWF_TIME, RATA_AWF_GAIN, RATA_AWF_TRIGGER, RATA_AWF_FREEZE, RATA_AWF_COUNT };
enum { RATA_AWF_CH_OVERLAY = 0, RATA_AWF_CH_SPLIT, RATA_AWF_CH_MIDSIDE, RATA_AWF_CH_MONO };
enum { RATA_ASPC_CHANNELS = 0, RATA_ASPC_SIZE, RATA_ASPC_SMOOTH, RATA_ASPC_SLOPE, RATA_ASPC_FALL, RATA_ASPC_PEAK,
       RATA_ASPC_F_LO, RATA_ASPC_F_HI, RATA_ASPC_FLOOR, RATA_ASPC_CEIL, RATA_ASPC_FREEZE, RATA_ASPC_VIEW,
       RATA_ASPC_WINDOW, RATA_ASPC_AVG, RATA_ASPC_PEAK_FALL, RATA_ASPC_SG_LEN, RATA_ASPC_REF, RATA_ASPC_COUNT };
enum { RATA_ASPC_WIN_HANN = 0, RATA_ASPC_WIN_BH, RATA_ASPC_WIN_FLAT, RATA_ASPC_WIN_RECT };
enum { RATA_ASPC_CH_SUM = 0, RATA_ASPC_CH_LR, RATA_ASPC_CH_MIDSIDE };
enum { RATA_ASPC_VIEW_CURVE = 0, RATA_ASPC_VIEW_SPECTROGRAM, RATA_ASPC_VIEW_BOTH };
enum { RATA_AST_GAIN = 0, RATA_AST_AUTO, RATA_AST_DECAY, RATA_AST_VIEW, RATA_AST_TIME, RATA_AST_BANDS, RATA_AST_COUNT };
enum { RATA_AST_VIEW_GONIO = 0, RATA_AST_VIEW_POLAR };
/* Loudness wanted by those who take the programme (Normalize and the Loudness analyzer); 0 is the node's own.
   Integrated loudness (ITU-R BS.1770), its tolerance, and the highest true peak */
typedef struct RataLoudStd { const wchar_t* name; float lufs, tol, tp; } RataLoudStd;
#define RATA_LOUD_STD_COUNT 7
extern const RataLoudStd rata_loud_std[RATA_LOUD_STD_COUNT];
enum { RATA_ALD_STANDARD = 0, RATA_ALD_TARGET, RATA_ALD_PEAK_WARN, RATA_ALD_HOLD, RATA_ALD_SPAN, RATA_ALD_RMS, RATA_ALD_COUNT };
enum { RATA_ATON_MODE = 0, RATA_ATON_MICRO, RATA_ATON_SIZE, RATA_ATON_SMOOTH, RATA_ATON_WINDOW, RATA_ATON_REF, RATA_ATON_FREEZE, RATA_ATON_COUNT };
enum { RATA_ATON_MODE_LIVE = 0, RATA_ATON_MODE_TEMPORAL };
enum { RATA_ADG_CONTENT = 0, RATA_ADG_LUFS, RATA_ADG_CEILING, RATA_ADG_STRENGTH, RATA_ADG_SPEAKER, RATA_ADG_TRAVEL, RATA_ADG_COUNT };
enum { RATA_AMT_BASE = 0, RATA_AMT_EQ, RATA_AMT_DRIVE, RATA_AMT_DYN, RATA_AMT_SPACE, RATA_AMT_LEVEL, RATA_AMT_COUNT };
enum { RATA_VHS_MODE = 0, RATA_VHS_SCALE, RATA_VHS_COUNT };
enum { RATA_VHS_RGB = 0, RATA_VHS_LUMA, RATA_VHS_PARADE };
enum { RATA_VWF_MODE = 0, RATA_VWF_INTENSITY, RATA_VWF_GUIDES, RATA_VWF_LO, RATA_VWF_HI, RATA_VWF_UNIT, RATA_VWF_TALL, RATA_VWF_COUNT };
enum { RATA_VWF_LUMA = 0, RATA_VWF_PARADE, RATA_VWF_OVERLAY, RATA_VWF_YCBCR };
enum { RATA_VVS_ZOOM = 0, RATA_VVS_INTENSITY, RATA_VVS_TARGETS, RATA_VVS_SKIN, RATA_VVS_FINE, RATA_VVS_LEVEL, RATA_VVS_VIEW, RATA_VVS_GAMUTS, RATA_VVS_COUNT };
enum { RATA_VVS_CBCR = 0, RATA_VVS_XY, RATA_VVS_UV };
enum { RATA_VPL_MODE = 0, RATA_VPL_COLORS, RATA_VPL_NEUTRALS, RATA_VPL_COUNT };
enum { RATA_VPL_MEASURED = 0, RATA_VPL_MONO, RATA_VPL_ANALOGOUS, RATA_VPL_COMPLEMENTARY, RATA_VPL_SPLIT, RATA_VPL_TRIADIC, RATA_VPL_TETRADIC, RATA_VPL_MODE_COUNT };
enum { RATA_VAT_VIEW = 0, RATA_VAT_FIXATIONS, RATA_VAT_CENTER, RATA_VAT_THIRDS, RATA_VAT_BALANCE, RATA_VAT_LEVEL, RATA_VAT_COUNT };
enum { RATA_VAT_BOTH = 0, RATA_VAT_HEAT, RATA_VAT_PATH };
/* Monitor. Levels are luma (Rec. 709) in percent of full scale. */
enum { RATA_VAS_ZOOM = 0, RATA_VAS_MONO, RATA_VAS_CLIP, RATA_VAS_CLIP_LO, RATA_VAS_CLIP_HI, RATA_VAS_ZEBRA, RATA_VAS_ZEBRA_LO, RATA_VAS_ZEBRA_HI,
       RATA_VAS_FALSE, RATA_VAS_FC_BLACK, RATA_VAS_FC_DARK, RATA_VAS_FC_GREY_LO, RATA_VAS_FC_GREY_HI, RATA_VAS_FC_SKIN_LO, RATA_VAS_FC_SKIN_HI,
       RATA_VAS_FC_BRIGHT, RATA_VAS_FC_CLIP,
       RATA_VAS_PEAKING, RATA_VAS_PEAK_SENS, RATA_VAS_PEAK_COLOR,
       RATA_VAS_THIRDS, RATA_VAS_GOLDEN, RATA_VAS_SPIRAL, RATA_VAS_DIAGONALS, RATA_VAS_CENTER, RATA_VAS_SAFE, RATA_VAS_SAFE_ACTION, RATA_VAS_SAFE_TITLE,
       RATA_VAS_MASK, RATA_VAS_MASK_RATIO, RATA_VAS_MASK_DIM, RATA_VAS_GUIDE_ALPHA,
       RATA_VAS_PROBE_X, RATA_VAS_PROBE_Y, RATA_VAS_PROBE_SIZE, RATA_VAS_WHITE_NITS, RATA_VAS_COUNT };
/* Settings of a Screen node, by the kind of its source (rata_fx_def_source). Camera: the mode (0 = the
   camera's own choice), then a switch and a value for each control, in this order. A value is in percent of
   the camera's own range; with its switch off a control is left as the driver has it. */
enum { RATA_CAM_RES = 0, RATA_CAM_FPS, RATA_CAM_FMT, RATA_CAM_CTL };
enum { RATA_CAMC_EXPOSURE = 0, RATA_CAMC_IRIS, RATA_CAMC_GAIN, RATA_CAMC_BACKLIGHT, RATA_CAMC_FOCUS, RATA_CAMC_WHITE, RATA_CAMC_BRIGHTNESS,
       RATA_CAMC_CONTRAST, RATA_CAMC_SATURATION, RATA_CAMC_HUE, RATA_CAMC_GAMMA, RATA_CAMC_SHARPNESS, RATA_CAMC_ZOOM, RATA_CAMC_PAN,
       RATA_CAMC_TILT, RATA_CAMC_COUNT };
enum { RATA_CAM_COUNT = RATA_CAM_CTL + 2 * RATA_CAMC_COUNT };
enum { RATA_CAMF_AUTO = 0, RATA_CAMF_NV12, RATA_CAMF_YUY2, RATA_CAMF_MJPG, RATA_CAMF_RGB, RATA_CAMF_H264, RATA_CAMF_COUNT };
#define RATA_CAM_RES_N 14
#define RATA_CAM_FPS_N 12
extern const uint16_t rata_cam_res[RATA_CAM_RES_N][2];   /* width, height of each RATA_CAM_RES; 0 = auto */
extern const uint16_t rata_cam_fps[RATA_CAM_FPS_N];
/* Color ("COL:") and text ("TXT:font|text", \n in the text = new line) sources. Sizes are pixels of the picture. */
enum { RATA_COL_FILL = 0, RATA_COL_H, RATA_COL_S, RATA_COL_V, RATA_COL_A, RATA_COL_H2, RATA_COL_S2, RATA_COL_V2, RATA_COL_A2, RATA_COL_ANGLE,
       RATA_COL_W, RATA_COL_HT, RATA_COL_COUNT };
enum { RATA_COLF_SOLID = 0, RATA_COLF_LINEAR, RATA_COLF_RADIAL };
enum { RATA_TXT_SIZE = 0, RATA_TXT_BOLD, RATA_TXT_ITALIC, RATA_TXT_ALIGN, RATA_TXT_SPACING, RATA_TXT_LINE, RATA_TXT_WRAP,
       RATA_TXT_H, RATA_TXT_S, RATA_TXT_V, RATA_TXT_A,
       RATA_TXT_OUTLINE, RATA_TXT_OH, RATA_TXT_OS, RATA_TXT_OV,
       RATA_TXT_BACK, RATA_TXT_BH, RATA_TXT_BS, RATA_TXT_BV, RATA_TXT_ROUND, RATA_TXT_PAD, RATA_TXT_COUNT };
#define RATA_SRC_V 40                      /* the most any source uses */
enum { RATA_VAS_MASK_OFF = 0, RATA_VAS_MASK_CUSTOM = 9 };

/* An audio type with a table that runs DSP (analyzers have a table but no DSP) */
bool             rata_fx_is_fx(int proc_type);
const RataFxDef* rata_fx_def(int proc_type);           /* Audio; NULL for other types */
const RataFxDef* rata_fx_def_video(int vproc_type);    /* Video; NULL for other types */
/* Table of a node: video = processor of a Video Processor node, else of an Audio Processor */
const RataFxDef* rata_fx_def_for(bool video, int proc_type);
const RataFxDef* rata_fx_def_source(const wchar_t* dev_id);   /* NULL: a source without settings */

/* Defaults of every parameter and curve of a table (def may be NULL; fx->on is left false) */
void  rata_fx_init_defaults_def(RataFxSettings* fx, const RataFxDef* def);
void  rata_fx_init_defaults(RataFxSettings* fx, int proc_type);
/* Neutral curves stay neutral: true when the curve is the default of its kind */
bool  rata_fx_curve_is_default(const RataEqCurve* c, int kind);
/* Curves whose ends are the same point (wave cycle, hue circle) */
static inline bool rata_fx_curve_periodic(int kind) { return kind == RATA_FXC_WAVE || kind == RATA_FXC_HUE; }
void  rata_fx_curve_default(RataEqCurve* c, int kind);
/* Value a point of a curve returns to on double-click */
float rata_fx_curve_default_y(const RataEqCurve* c, int kind, float x_norm);

bool  rata_fx_param_visible(const RataFxSettings* fx, const RataFxDef* def, int i);
bool  rata_fx_curve_visible(const RataFxSettings* fx, const RataFxDef* def, int i);

/* Value <-> slider position (0..1) within the parameter's current range */
float rata_fx_to_norm(const RataFxParamDesc* d, float v, float lo, float hi);
float rata_fx_from_norm(const RataFxParamDesc* d, float t, float lo, float hi);

/* Sets a value: rounded to 2 decimals, clamped to the hard limits; a value outside the slider
   range widens the range. Choices/toggles are clamped to their list. */
void  rata_fx_set_value(RataFxSettings* fx, const RataFxDef* def, int i, float v);
/* Sets one bound (which = 0: min, 1: max): kept inside the hard limits and apart from the
   other bound; the value is pulled inside the new range */
void  rata_fx_set_bound(RataFxSettings* fx, const RataFxDef* def, int i, int which, float v);
/* Double-click: back to the default value (the range widens if it no longer contains it) */
void  rata_fx_reset_value(RataFxSettings* fx, const RataFxDef* def, int i);

/* A typed value in the unit of a parameter: "2.5k", "1,2 s", "-6 dB", "2x", "4:1", "3/4", a note
   for a frequency ("A4", "F#2"). Without a unit it is in the parameter's own. */
bool  rata_fx_parse_text(const char* unit, const char* text, float* out);

/* "18.00 dB", "1.25 kHz", "Tube Triode" ... */
void  rata_fx_format_value(const RataFxParamDesc* d, float v, wchar_t* out, int cap);

/* Tempo sync: note divisions (dotted and triplet) */
#define RATA_FX_DIV_COUNT 19
extern const char* const rata_fx_div_names[RATA_FX_DIV_COUNT];
float rata_fx_div_ms(float bpm, int div);   /* Length of one division at bpm, in ms */

#endif
