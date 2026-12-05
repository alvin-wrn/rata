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
    RATA_FXC_WAVE     = 2  /* One cycle of a reference sine as it comes out (phase vs level) */
} RataFxCurveKind;

typedef struct RataFxParamDesc {
    const char*        key;        /* Config key */
    const char*        label;      /* Inspector label */
    const char*        unit;       /* Display unit ("dB", "Hz", "ms", "%" ...) */
    uint8_t            kind;       /* RataFxParamKind */
    uint8_t            log;        /* Slider maps logarithmically (both bounds must be > 0) */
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
} RataFxParamDesc;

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
    RATA_RVB_LATE_LEVEL, RATA_RVB_LOWCUT, RATA_RVB_HICUT, RATA_RVB_WIDTH, RATA_RVB_DUCK, RATA_RVB_DUCK_REL,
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
    RATA_MIC_ROOM, RATA_MIC_TOF, RATA_MIC_LEVEL_COMP, RATA_MIC_OUTPUT, RATA_MIC_MIX, RATA_MIC_COUNT
};
enum { RATA_MIC_C_RESP = 0, RATA_MIC_C_COUNT };

enum {
    RATA_TRS_ATTACK = 0, RATA_TRS_ATTACK_TIME, RATA_TRS_SUSTAIN, RATA_TRS_SUSTAIN_TIME, RATA_TRS_SENS,
    RATA_TRS_SMOOTH, RATA_TRS_LOOKAHEAD,
    RATA_TRS_DET_LOWCUT, RATA_TRS_DET_HICUT, RATA_TRS_BAND_LOW, RATA_TRS_BAND_HIGH, RATA_TRS_LINK,
    RATA_TRS_CLIP, RATA_TRS_OUTPUT, RATA_TRS_MIX, RATA_TRS_COUNT
};
enum { RATA_TRS_C_COUNT = 0 };

/* ---- API ---------------------------------------------------------------------------------- */

/* True for the processor types described here */
bool             rata_fx_is_fx(int proc_type);
const RataFxDef* rata_fx_def(int proc_type);           /* NULL for other types */

/* Defaults of every parameter and curve of a type (fx->on is left false) */
void  rata_fx_init_defaults(RataFxSettings* fx, int proc_type);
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

/* "18.00 dB", "1.25 kHz", "Tube Triode" ... */
void  rata_fx_format_value(const RataFxParamDesc* d, float v, wchar_t* out, int cap);

/* Tempo sync: note divisions (dotted and triplet) */
#define RATA_FX_DIV_COUNT 19
extern const char* const rata_fx_div_names[RATA_FX_DIV_COUNT];
float rata_fx_div_ms(float bpm, int div);   /* Length of one division at bpm, in ms */

#endif
