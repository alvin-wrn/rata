#include "rata_fx.h"
#include "rata_node.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define NCH(a) ((int)(sizeof(a) / sizeof((a)[0])))

#define NUM(k, l, u, dc, lg, d, lo, hi, hl, hh, vp, vm, sec) \
    { k, l, u, RATA_FXP_NUM, lg, dc, d, lo, hi, hl, hh, NULL, 0, vp, vm, sec, RATA_FXW_SLIDER }
/* Same as NUM with a non-slider control (RataFxWidget) */
#define NUMW(w, k, l, u, dc, lg, d, lo, hi, hl, hh, vp, vm, sec) \
    { k, l, u, RATA_FXP_NUM, lg, dc, d, lo, hi, hl, hh, NULL, 0, vp, vm, sec, w }
#define CHO(k, l, arr, d, vp, vm, sec) \
    { k, l, "", RATA_FXP_CHOICE, 0, 0, (float)(d), 0.0f, (float)(NCH(arr) - 1), 0.0f, (float)(NCH(arr) - 1), arr, (uint8_t)NCH(arr), vp, vm, sec, RATA_FXW_SLIDER }
#define TOG(k, l, d, vp, vm, sec) \
    { k, l, "", RATA_FXP_TOGGLE, 0, 0, (float)(d), 0.0f, 1.0f, 0.0f, 1.0f, NULL, 0, vp, vm, sec, RATA_FXW_SLIDER }
/* Entry a processor does not use: never shown, the DSP sees its neutral default */
#define HID(k, d) \
    { k, k, "", RATA_FXP_NUM, 0, 0, (float)(d), (float)(d) - 1.0f, (float)(d) + 1.0f, -1000.0f, 1000.0f, NULL, 0, -2, 0, NULL, RATA_FXW_SLIDER }

const char* const rata_fx_div_names[RATA_FX_DIV_COUNT] = {
    "4/1", "2/1", "1/1", "1/2.", "1/2", "1/2T", "1/4.", "1/4", "1/4T", "1/8.",
    "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32.", "1/32", "1/32T", "1/64"
};
static const float kDivBeats[RATA_FX_DIV_COUNT] = {
    16.0f, 8.0f, 4.0f, 3.0f, 2.0f, 4.0f / 3.0f, 1.5f, 1.0f, 2.0f / 3.0f, 0.75f,
    0.5f, 1.0f / 3.0f, 0.375f, 0.25f, 1.0f / 6.0f, 0.1875f, 0.125f, 1.0f / 12.0f, 0.0625f
};

/* Processors that need time say how much with one setting: Output Delay, Lookahead or, where it comes
   from the filters (0 to 0.125 ms at 48 kHz), Oversampling */
#define LA_LABEL "Lookahead (Output Delay)"
static const char* const kOs[]     = { "Off (1x), no delay", "2x, 0.08 ms delay", "4x, 0.10 ms delay", "8x, 0.13 ms delay", "16x, 0.13 ms delay" };
static const char* const kSync[]   = { "Milliseconds", "Tempo (BPM)" };
static const char* const kStages[] = { "1", "2", "3", "4" };
static const char* const kDlyModes[] = { "Stereo", "Ping-Pong", "Mono" };
static const char* const kPad[]      = { "0 dB", "-10 dB", "-20 dB" };

/* ---- Overdrive / Distortion / Fuzz --------------------------------------------------------
   One engine. Character comes from: what is filtered before clipping (tightness, mid focus,
   emphasis), how many stages share the gain and how they are coupled, the shape of the
   clipping curve (knee, asymmetry, even harmonics, bias, crossover, folding, rectification,
   hysteresis, slew, drawn curve / wave), the dynamics (sag, bias drift, gate), an optional
   push-pull power stage and a full tone stack. */
#define DRIVE_TABLE(OS, PLC, PHC, PMF, PMG, EMPH, EF, STG, DRV, DHI, CPL, ROL, KNEE, ASYM, EVEN, BIAS,  \
                    CROSS, SAG, DRIFT, GATE, PWR, BASS, MID, MF, TREB, PRES, POSTHC)                   \
    {                                                                                                   \
    CHO("os", "Oversampling", kOs, OS, -1, 0, "Input"),                                                 \
    NUM("input", "Input", "dB", 2, 0, 0.0f, -24.0f, 24.0f, -48.0f, 48.0f, -1, 0, NULL),                \
    NUM("split", "Band Split", "Hz", 0, 1, 10.0f, 10.0f, 1000.0f, 10.0f, 4000.0f, -1, 0, "Band Split"),   \
    NUM("low_level", "Clean Low Level", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, RATA_DRV_SPLIT, 0, NULL), \
    NUMW(RATA_FXW_RANGE, "pre_low_cut", "Low Cut", "Hz", 0, 1, PLC, 10.0f, 1000.0f, 10.0f, 5000.0f, -1, 0, "Pre-Shape"), \
    NUMW(RATA_FXW_RANGE_HI, "pre_high_cut", "High Cut", "Hz", 0, 1, PHC, 1000.0f, 20000.0f, 200.0f, 22000.0f, -1, 0, NULL), \
    NUM("pre_mid_freq", "Mid Focus Freq", "Hz", 0, 1, PMF, 200.0f, 4000.0f, 40.0f, 12000.0f, -1, 0, NULL), \
    NUM("pre_mid_gain", "Mid Focus", "dB", 2, 0, PMG, -12.0f, 12.0f, -24.0f, 24.0f, -1, 0, NULL),     \
    NUM("pre_mid_q", "Mid Focus Q", "", 2, 1, 0.8f, 0.3f, 4.0f, 0.1f, 10.0f, -1, 0, NULL),             \
    NUM("emphasis", "Emphasis", "dB", 2, 0, EMPH, -12.0f, 12.0f, -24.0f, 24.0f, -1, 0, NULL),          \
    NUM("emphasis_freq", "Emphasis Freq", "Hz", 0, 1, EF, 200.0f, 5000.0f, 50.0f, 12000.0f, -1, 0, NULL), \
    CHO("stages", "Gain Stages", kStages, STG, -1, 0, "Gain Stages"),                                    \
    NUM("drive", "Drive", "dB", 2, 0, DRV, 0.0f, DHI, 0.0f, 90.0f, -1, 0, NULL),                       \
    NUM("coupling", "Stage Coupling", "Hz", 0, 1, CPL, 5.0f, 500.0f, 1.0f, 2000.0f, RATA_DRV_STAGES, 0xEu, NULL),    \
    NUM("rolloff", "Stage Rolloff", "Hz", 0, 1, ROL, 1000.0f, 20000.0f, 200.0f, 22000.0f, RATA_DRV_STAGES, 0xEu, NULL), \
    TOG("invert", "Invert Between Stages", 1, RATA_DRV_STAGES, 0xEu, NULL),                                            \
    NUMW(RATA_FXW_DIAL, "knee", "Knee (Soft-Hard)", "%", 0, 0, KNEE, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Clipping Curve"), \
    NUM("asymmetry", "Asymmetry", "%", 0, 0, ASYM, -100.0f, 100.0f, -100.0f, 100.0f, -1, 0, NULL),     \
    NUM("even", "Even Harmonics", "%", 0, 0, EVEN, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),           \
    NUM("bias", "Bias", "%", 0, 0, BIAS, -100.0f, 100.0f, -100.0f, 100.0f, -1, 0, NULL),               \
    NUM("crossover", "Crossover", "%", 0, 0, CROSS, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),          \
    NUM("fold", "Fold", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),                     \
    NUM("rectify", "Rectify (Octave)", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),      \
    NUM("hysteresis", "Hysteresis", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),         \
    NUM("slew", "Slew Limit", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),               \
    NUM("curve_mix", "Drawn Curve", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),         \
    NUM("wave_mix", "Drawn Wave", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),           \
    NUM("sag", "Sag", "%", 0, 0, SAG, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Dynamics"),                  \
    NUM("sag_time", "Sag Recovery", "ms", 0, 1, 150.0f, 10.0f, 1000.0f, 1.0f, 5000.0f, -1, 0, NULL),   \
    NUM("bias_drift", "Bias Drift", "%", 0, 0, DRIFT, -100.0f, 100.0f, -100.0f, 100.0f, -1, 0, NULL),  \
    NUM("gate", "Gate", "dB", 2, 0, GATE, -120.0f, 0.0f, -120.0f, 0.0f, -1, 0, NULL),                  \
    NUM("gate_release", "Gate Release", "ms", 0, 1, 80.0f, 5.0f, 1000.0f, 1.0f, 5000.0f, -1, 0, NULL), \
    TOG("power", "Power Stage", PWR, -1, 0, "Power Stage"),                                             \
    NUM("power_drive", "Power Drive", "dB", 2, 0, 6.0f, -12.0f, 30.0f, -24.0f, 48.0f, RATA_DRV_POWER, 0x2u, NULL),  \
    NUMW(RATA_FXW_DIAL, "power_knee", "Power Knee", "%", 0, 0, 35.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_DRV_POWER, 0x2u, NULL), \
    NUM("power_crossover", "Power Crossover", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_DRV_POWER, 0x2u, NULL), \
    NUM("bass", "Bass", "dB", 2, 0, BASS, -15.0f, 15.0f, -24.0f, 24.0f, -1, 0, "Tone Stack"),          \
    NUM("bass_freq", "Bass Freq", "Hz", 0, 1, 120.0f, 30.0f, 500.0f, 20.0f, 1000.0f, -1, 0, NULL),     \
    NUM("mid", "Mid", "dB", 2, 0, MID, -15.0f, 15.0f, -24.0f, 24.0f, -1, 0, NULL),                     \
    NUM("mid_freq", "Mid Freq", "Hz", 0, 1, MF, 200.0f, 4000.0f, 50.0f, 10000.0f, -1, 0, NULL),        \
    NUM("mid_q", "Mid Q", "", 2, 1, 0.7f, 0.2f, 4.0f, 0.1f, 10.0f, -1, 0, NULL),                       \
    NUM("treble", "Treble", "dB", 2, 0, TREB, -15.0f, 15.0f, -24.0f, 24.0f, -1, 0, NULL),              \
    NUM("treble_freq", "Treble Freq", "Hz", 0, 1, 2800.0f, 1000.0f, 8000.0f, 500.0f, 16000.0f, -1, 0, NULL), \
    NUM("presence", "Presence", "dB", 2, 0, PRES, -12.0f, 12.0f, -24.0f, 24.0f, -1, 0, NULL),          \
    NUM("presence_freq", "Presence Freq", "Hz", 0, 1, 5000.0f, 2000.0f, 12000.0f, 1000.0f, 18000.0f, -1, 0, NULL), \
    NUMW(RATA_FXW_RANGE, "post_low_cut", "Low Cut", "Hz", 0, 1, 10.0f, 10.0f, 1000.0f, 10.0f, 5000.0f, -1, 0, NULL),    \
    NUMW(RATA_FXW_RANGE_HI, "post_high_cut", "High Cut", "Hz", 0, 1, POSTHC, 1000.0f, 20000.0f, 200.0f, 22000.0f, -1, 0, NULL), \
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, "Output"),          \
    TOG("auto_gain", "Auto Gain", 1, -1, 0, NULL),                                                       \
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),                     \
    }

/*                                         OS  LowCut  HiCut   MidF    MidG  Emph  EmphF   Stg Drive DrHi  Coupl  Rolloff  Knee  Asym  Even  Bias  Cross Sag   Drift Gate     Pwr Bass  Mid   MidF   Treb  Pres  PostHC */
static const RataFxParamDesc kOdParams[]   = DRIVE_TABLE(2, 90.0f,  9000.0f, 720.0f, 6.0f, 0.0f, 1000.0f, 0, 18.0f, 48.0f, 30.0f,  8000.0f, 25.0f, 15.0f, 20.0f, 0.0f,  0.0f,  20.0f, 10.0f, -120.0f, 0, 0.0f, 0.0f, 800.0f, 0.0f, 0.0f, 20000.0f);
static const RataFxParamDesc kDistParams[] = DRIVE_TABLE(3, 120.0f, 12000.0f, 900.0f, 0.0f, 6.0f, 1200.0f, 1, 30.0f, 60.0f, 120.0f, 9000.0f, 75.0f, 0.0f,  5.0f,  0.0f,  0.0f,  0.0f,  0.0f,  -120.0f, 0, 0.0f, 0.0f, 800.0f, 0.0f, 2.0f, 11000.0f);
static const RataFxParamDesc kFuzzParams[] = DRIVE_TABLE(3, 60.0f,  8000.0f, 900.0f, 0.0f, 0.0f, 800.0f,  1, 40.0f, 72.0f, 15.0f,  6000.0f, 50.0f, 35.0f, 30.0f, 20.0f, 10.0f, 30.0f, 30.0f, -70.0f,  0, 2.0f, -4.0f, 900.0f, 0.0f, 0.0f, 8000.0f);

static const RataFxCurveDesc kDrvCurves[] = {
    { "pre_eq",  "Pre EQ",         RATA_FXC_EQ,       -1, 0 },
    { "post_eq", "Post EQ",        RATA_FXC_EQ,       -1, 0 },
    { "shape",   "Transfer Curve", RATA_FXC_TRANSFER, RATA_DRV_CURVE_MIX, 0 },
    { "wave",    "Wave Shape",     RATA_FXC_WAVE,     RATA_DRV_WAVE_MIX, 0 },
};

/* ---- Delay -------------------------------------------------------------------------------- */
static const RataFxParamDesc kDlyParams[] = {
    CHO("mode", "Mode", kDlyModes, 0, -1, 0, "Delay"),
    CHO("sync", "Time Base", kSync, 1, -1, 0, NULL),
    NUM("time", "Time", "ms", 2, 1, 375.0f, 10.0f, 2000.0f, 1.0f, 5000.0f, RATA_DLY_SYNC, 1u << 0, NULL),
    NUM("bpm", "Tempo", "BPM", 2, 0, 120.0f, 40.0f, 240.0f, 10.0f, 999.0f, RATA_DLY_SYNC, 1u << 1, NULL),
    CHO("division", "Division", rata_fx_div_names, 7, RATA_DLY_SYNC, 1u << 1, NULL),
    NUM("offset_r", "Right Offset", "%", 1, 0, 0.0f, -50.0f, 50.0f, -99.0f, 100.0f, RATA_DLY_MODE, 0x3u, NULL),
    NUM("feedback", "Feedback", "%", 1, 0, 40.0f, 0.0f, 100.0f, 0.0f, 120.0f, -1, 0, "Feedback"),
    NUM("crossfeed", "Cross Feed", "%", 1, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_DLY_MODE, 0x1u, NULL),
    NUMW(RATA_FXW_RANGE, "low_cut", "Low Cut", "Hz", 0, 1, 80.0f, 10.0f, 2000.0f, 10.0f, 10000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE_HI, "high_cut", "High Cut", "Hz", 0, 1, 8000.0f, 1000.0f, 20000.0f, 200.0f, 22000.0f, -1, 0, NULL),
    NUM("saturation", "Saturation", "dB", 2, 0, 0.0f, 0.0f, 24.0f, 0.0f, 36.0f, -1, 0, NULL),
    NUM("sat_asym", "Sat Asymmetry", "%", 0, 0, 0.0f, -100.0f, 100.0f, -100.0f, 100.0f, -1, 0, NULL),
    NUM("diffusion", "Diffusion", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("diffusion_size", "Diffusion Size", "%", 0, 1, 100.0f, 25.0f, 400.0f, 10.0f, 800.0f, -1, 0, NULL),
    NUM("mod_rate", "Wow Rate", "Hz", 2, 1, 0.6f, 0.05f, 10.0f, 0.01f, 40.0f, -1, 0, "Modulation"),
    NUM("mod_depth", "Wow Depth", "ms", 2, 1, 0.0f, 0.0f, 10.0f, 0.0f, 50.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "mod_phase", "Stereo Phase", "\xC2\xB0", 0, 0, 90.0f, 0.0f, 180.0f, 0.0f, 180.0f, -1, 0, NULL),
    NUM("flutter_rate", "Flutter Rate", "Hz", 2, 1, 7.0f, 2.0f, 30.0f, 1.0f, 80.0f, -1, 0, NULL),
    NUM("flutter_depth", "Flutter Depth", "ms", 3, 1, 0.0f, 0.0f, 1.0f, 0.0f, 5.0f, -1, 0, NULL),
    NUM("drift", "Random Drift", "ms", 2, 1, 0.0f, 0.0f, 10.0f, 0.0f, 50.0f, -1, 0, NULL),
    NUM("glide", "Time Glide", "ms", 0, 1, 120.0f, 0.0f, 2000.0f, 0.0f, 10000.0f, -1, 0, NULL),
    NUM("duck", "Ducking", "dB", 1, 0, 0.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, "Output"),
    NUM("duck_threshold", "Duck Threshold", "dB", 1, 0, -30.0f, -60.0f, 0.0f, -90.0f, 0.0f, -1, 0, NULL),
    NUM("duck_release", "Duck Release", "ms", 0, 1, 250.0f, 20.0f, 2000.0f, 5.0f, 10000.0f, -1, 0, NULL),
    NUM("width", "Width", "%", 0, 0, 100.0f, 0.0f, 200.0f, 0.0f, 200.0f, -1, 0, NULL),
    TOG("freeze", "Freeze", 0, -1, 0, NULL),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 35.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kDlyCurves[] = {
    { "fb_eq", "Feedback EQ", RATA_FXC_EQ, -1, 0 },
};

/* ---- Reverb --------------------------------------------------------------------------------
   One 16-line feedback delay network. Rooms, halls, plates, chambers or springs come from the
   space (size, line spread, density), early reflections, diffusion and dispersion settings. */
static const RataFxParamDesc kRvbParams[] = {
    CHO("sync", "Pre-Delay Base", kSync, 0, -1, 0, "Pre-Delay"),
    NUM("predelay", "Pre-Delay", "ms", 1, 1, 20.0f, 0.0f, 250.0f, 0.0f, 2000.0f, RATA_RVB_SYNC, 1u << 0, NULL),
    NUM("bpm", "Tempo", "BPM", 2, 0, 120.0f, 40.0f, 240.0f, 10.0f, 999.0f, RATA_RVB_SYNC, 1u << 1, NULL),
    CHO("division", "Pre-Delay Div", rata_fx_div_names, 16, RATA_RVB_SYNC, 1u << 1, NULL),
    NUM("size", "Size", "m", 1, 1, 18.0f, 2.0f, 60.0f, 0.5f, 150.0f, -1, 0, "Space"),
    NUM("spread", "Line Spread", "x", 2, 1, 3.0f, 1.2f, 8.0f, 1.05f, 16.0f, -1, 0, NULL),
    NUM("density", "Density", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("early", "Early Level", "dB", 1, 0, -8.0f, -60.0f, 6.0f, -90.0f, 12.0f, -1, 0, "Early Reflections"),
    NUM("early_size", "Early Size", "%", 0, 1, 100.0f, 20.0f, 300.0f, 5.0f, 600.0f, -1, 0, NULL),
    NUM("early_spread", "Early Spread", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("diffusion", "Diffusion", "%", 0, 0, 75.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Diffusion"),
    NUM("diffusion_size", "Diffusion Size", "%", 0, 1, 100.0f, 25.0f, 300.0f, 10.0f, 600.0f, -1, 0, NULL),
    NUM("dispersion", "Dispersion", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("dispersion_freq", "Dispersion Freq", "Hz", 0, 1, 1500.0f, 200.0f, 6000.0f, 50.0f, 12000.0f, RATA_RVB_DISPERSION, 0, NULL),
    NUM("decay", "Decay", "s", 2, 1, 2.5f, 0.1f, 20.0f, 0.05f, 60.0f, -1, 0, "Decay"),
    NUM("bass_mult", "Bass Decay", "x", 2, 1, 1.2f, 0.25f, 4.0f, 0.1f, 8.0f, -1, 0, NULL),
    NUM("bass_freq", "Bass Freq", "Hz", 0, 1, 250.0f, 50.0f, 1000.0f, 20.0f, 2000.0f, -1, 0, NULL),
    NUM("treble_mult", "Treble Decay", "x", 2, 1, 0.5f, 0.05f, 1.5f, 0.02f, 2.0f, -1, 0, NULL),
    NUM("treble_freq", "Treble Freq", "Hz", 0, 1, 4500.0f, 1000.0f, 16000.0f, 500.0f, 20000.0f, -1, 0, NULL),
    NUM("mod_rate", "Mod Rate", "Hz", 2, 1, 0.8f, 0.05f, 5.0f, 0.01f, 20.0f, -1, 0, "Modulation"),
    NUM("mod_depth", "Mod Depth", "%", 0, 0, 30.0f, 0.0f, 100.0f, 0.0f, 200.0f, -1, 0, NULL),
    NUM("late", "Late Level", "dB", 1, 0, 0.0f, -60.0f, 6.0f, -90.0f, 12.0f, -1, 0, "Output"),
    NUMW(RATA_FXW_RANGE, "low_cut", "Low Cut", "Hz", 0, 1, 100.0f, 10.0f, 1000.0f, 10.0f, 5000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE_HI, "high_cut", "High Cut", "Hz", 0, 1, 12000.0f, 1000.0f, 20000.0f, 200.0f, 22000.0f, -1, 0, NULL),
    NUM("width", "Width", "%", 0, 0, 100.0f, 0.0f, 200.0f, 0.0f, 200.0f, -1, 0, NULL),
    NUM("duck", "Ducking", "dB", 1, 0, 0.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, NULL),
    NUM("duck_threshold", "Duck Threshold", "dB", 1, 0, -24.0f, -60.0f, 0.0f, -90.0f, 0.0f, -1, 0, NULL),
    NUM("duck_release", "Duck Release", "ms", 0, 1, 300.0f, 20.0f, 2000.0f, 5.0f, 10000.0f, -1, 0, NULL),
    TOG("freeze", "Freeze", 0, -1, 0, NULL),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 25.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kRvbCurves[] = {
    { "wet_eq", "Wet EQ", RATA_FXC_EQ, -1, 0 },
};

/* ---- Mic Placement -------------------------------------------------------------------------
   The microphone is described by its physics (pattern, diaphragm, roll-offs, presence and air
   resonances, phantom needs, max SPL, self noise), so any capsule can be dialled in. */
static const RataFxParamDesc kMicParams[] = {
    NUM("pattern", "Pattern (Omni-Fig8)", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Microphone"),
    NUM("diaphragm", "Diaphragm", "cm", 2, 1, 2.0f, 0.5f, 3.5f, 0.2f, 5.0f, -1, 0, NULL),
    NUM("lf_rolloff", "LF Roll-off", "Hz", 0, 1, 50.0f, 15.0f, 200.0f, 5.0f, 500.0f, -1, 0, NULL),
    NUM("presence_freq", "Presence Freq", "Hz", 0, 1, 5000.0f, 1500.0f, 10000.0f, 500.0f, 16000.0f, -1, 0, NULL),
    NUM("presence_gain", "Presence", "dB", 2, 0, 4.0f, -6.0f, 9.0f, -12.0f, 18.0f, -1, 0, NULL),
    NUM("presence_q", "Presence Q", "", 2, 1, 1.0f, 0.3f, 4.0f, 0.1f, 10.0f, -1, 0, NULL),
    NUM("air_freq", "Air Freq", "Hz", 0, 1, 12000.0f, 6000.0f, 18000.0f, 3000.0f, 20000.0f, -1, 0, NULL),
    NUM("air_gain", "Air", "dB", 2, 0, 0.0f, -6.0f, 9.0f, -12.0f, 18.0f, -1, 0, NULL),
    NUM("hf_rolloff", "HF Roll-off", "Hz", 0, 1, 14000.0f, 4000.0f, 20000.0f, 1000.0f, 22000.0f, -1, 0, NULL),
    NUM("speaker", "Speaker Size", "in", 1, 0, 12.0f, 6.0f, 18.0f, 3.0f, 21.0f, -1, 0, "Placement"),
    NUMW(RATA_FXW_PAD, "position", "Position (Cap-Edge)", "%", 0, 0, 30.0f, 0.0f, 100.0f, 0.0f, 150.0f, -1, 0, NULL),
    NUMW(RATA_FXW_PAD_Y, "distance", "Distance", "cm", 2, 1, 2.5f, 0.5f, 100.0f, 0.2f, 500.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "angle", "Mic Angle", "\xC2\xB0", 1, 0, 0.0f, -90.0f, 90.0f, -90.0f, 90.0f, -1, 0, NULL),
    TOG("needs_phantom", "Needs Phantom", 0, -1, 0, "Electronics"),
    NUM("phantom_min", "Phantom Minimum", "V", 2, 0, 11.0f, 5.0f, 48.0f, 1.0f, 60.0f, RATA_MIC_NEEDS_PHANTOM, 0x2u, NULL),
    NUM("phantom", "Phantom Power", "V", 2, 0, 48.0f, 0.0f, 48.0f, 0.0f, 60.0f, RATA_MIC_NEEDS_PHANTOM, 0x2u, NULL),
    NUM("max_spl", "Max SPL", "dB SPL", 1, 0, 150.0f, 110.0f, 160.0f, 80.0f, 180.0f, -1, 0, NULL),
    NUM("spl", "Source Level", "dB SPL", 1, 0, 110.0f, 80.0f, 140.0f, 60.0f, 160.0f, -1, 0, NULL),
    CHO("pad", "Pad", kPad, 0, -1, 0, NULL),
    NUM("low_cut", "Low Cut", "Hz", 0, 1, 10.0f, 10.0f, 300.0f, 10.0f, 1000.0f, -1, 0, NULL),
    NUM("self_noise", "Self Noise", "dBA", 1, 0, 0.0f, 0.0f, 30.0f, 0.0f, 60.0f, -1, 0, NULL),
    NUM("room", "Room", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Output"),
    TOG("time_of_flight", "Time of Flight", 0, -1, 0, NULL),
    TOG("level_comp", "Distance Level Comp", 1, -1, 0, NULL),
    CHO("os", "Oversampling", kOs, 1, -1, 0, NULL),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kMicCurves[] = {
    { "resp_eq", "Response EQ", RATA_FXC_EQ, -1, 0 },
};

/* ---- Transient Shaper ----------------------------------------------------------------------
   Differential envelopes split the signal into attack and sustain phases, each with its own
   gain; detection can be filtered (react only to the pluck, the kick, the pick) and the gain
   can act on one band only (the knock of a bass, the snap of a snare). */
static const RataFxParamDesc kTrsParams[] = {
    NUM("attack", "Attack", "dB", 2, 0, 0.0f, -24.0f, 24.0f, -48.0f, 48.0f, -1, 0, "Shape"),
    NUM("attack_time", "Attack Length", "ms", 2, 1, 15.0f, 1.0f, 100.0f, 0.2f, 500.0f, -1, 0, NULL),
    NUM("sustain", "Sustain", "dB", 2, 0, 0.0f, -24.0f, 24.0f, -48.0f, 48.0f, -1, 0, NULL),
    NUM("sustain_time", "Sustain Length", "ms", 0, 1, 250.0f, 20.0f, 2000.0f, 5.0f, 10000.0f, -1, 0, NULL),
    NUM("sensitivity", "Sensitivity", "dB", 2, 0, 12.0f, 3.0f, 30.0f, 1.0f, 48.0f, -1, 0, NULL),
    NUM("smoothing", "Gain Smoothing", "ms", 2, 1, 1.0f, 0.1f, 20.0f, 0.05f, 100.0f, -1, 0, NULL),
    NUM("lookahead", LA_LABEL, "ms", 2, 1, 0.0f, 0.0f, 5.0f, 0.0f, 20.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "detect_low_cut", "Detect Low Cut", "Hz", 0, 1, 10.0f, 10.0f, 2000.0f, 10.0f, 10000.0f, -1, 0, "Detection"),
    NUMW(RATA_FXW_RANGE_HI, "detect_high_cut", "Detect High Cut", "Hz", 0, 1, 20000.0f, 200.0f, 20000.0f, 50.0f, 22000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "band_low", "Band Low", "Hz", 0, 1, 10.0f, 10.0f, 2000.0f, 10.0f, 10000.0f, -1, 0, "Band"),
    NUMW(RATA_FXW_RANGE_HI, "band_high", "Band High", "Hz", 0, 1, 20000.0f, 200.0f, 20000.0f, 50.0f, 22000.0f, -1, 0, NULL),
    TOG("stereo_link", "Stereo Link", 1, -1, 0, NULL),
    TOG("soft_clip", "Soft Clip", 0, -1, 0, "Output"),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
typedef char kChk5[(NCH(kTrsParams) == RATA_TRS_COUNT) ? 1 : -1];

/* ---- Compressor ----------------------------------------------------------------------------
   The transfer graph of the inspector edits threshold and ratio directly; the knee is a dial. */
static const RataFxParamDesc kCmpParams[] = {
    NUM("threshold", "Threshold", "dB", 2, 0, -18.0f, -60.0f, 0.0f, -80.0f, 12.0f, -1, 0, "Curve"),
    NUM("ratio", "Ratio", ":1", 2, 1, 4.0f, 1.0f, 20.0f, 1.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "knee", "Knee", "dB", 1, 0, 6.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, NULL),
    NUM("range", "Range (Max Reduction)", "dB", 1, 0, 60.0f, 1.0f, 60.0f, 0.5f, 96.0f, -1, 0, NULL),
    NUM("attack", "Attack", "ms", 2, 1, 10.0f, 0.1f, 200.0f, 0.01f, 1000.0f, -1, 0, "Timing"),
    NUM("hold", "Hold", "ms", 0, 1, 0.0f, 0.0f, 500.0f, 0.0f, 5000.0f, -1, 0, NULL),
    NUM("release", "Release", "ms", 0, 1, 120.0f, 5.0f, 2000.0f, 1.0f, 10000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "adaptive", "Adaptive Release", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("detect", "Detector (Peak-RMS)", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Detector"),
    NUM("rms_time", "RMS Window", "ms", 1, 1, 10.0f, 1.0f, 100.0f, 0.5f, 1000.0f, RATA_CMP_DETECT, 0, NULL),
    NUM("sc_low_cut", "Sidechain Low Cut", "Hz", 0, 1, 20.0f, 20.0f, 500.0f, 20.0f, 2000.0f, -1, 0, NULL),
    NUM("sc_high_cut", "Sidechain High Cut", "Hz", 0, 1, 20000.0f, 500.0f, 20000.0f, 100.0f, 20000.0f, -1, 0, NULL),
    NUM("link", "Stereo Link", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("lookahead", LA_LABEL, "ms", 2, 1, 0.0f, 0.0f, 10.0f, 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS, -1, 0, NULL),
    TOG("sc_listen", "Hear the Detector", 0, -1, 0, NULL),
    NUM("up_range", "Raise Quiet Sounds Up To", "dB", 1, 0, 0.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, "Upward"),
    NUM("up_threshold", "Below", "dB", 1, 0, -40.0f, -80.0f, 0.0f, -100.0f, 0.0f, RATA_CMP_UP_RANGE, 0, NULL),
    NUM("up_ratio", "Upward Ratio", ":1", 2, 1, 2.0f, 1.0f, 10.0f, 1.0f, 100.0f, RATA_CMP_UP_RANGE, 0, NULL),
    NUM("makeup", "Makeup", "dB", 2, 0, 0.0f, -12.0f, 24.0f, -48.0f, 48.0f, -1, 0, "Output"),
    TOG("auto_makeup", "Auto Makeup", 0, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
typedef char kChk6[(NCH(kCmpParams) == RATA_CMP_COUNT) ? 1 : -1];

/* ---- Limiter -------------------------------------------------------------------------------- */
static const RataFxParamDesc kLimParams[] = {
    NUM("input", "Input Gain", "dB", 2, 0, 0.0f, 0.0f, 24.0f, -24.0f, 48.0f, -1, 0, "Limiter"),
    NUM("ceiling", "Ceiling", "dB", 2, 0, -1.0f, -24.0f, 0.0f, -60.0f, 0.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "knee", "Knee", "dB", 1, 0, 0.0f, 0.0f, 12.0f, 0.0f, 24.0f, -1, 0, NULL),
    NUM("release", "Release", "ms", 1, 1, 60.0f, 1.0f, 1000.0f, 0.5f, 5000.0f, -1, 0, "Timing"),
    NUMW(RATA_FXW_DIAL, "adaptive", "Adaptive Release", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("lookahead", LA_LABEL, "ms", 2, 1, 0.0f, 0.0f, 10.0f, 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS, -1, 0, NULL),
    NUM("link", "Stereo Link", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    TOG("true_peak", "True Peak, Between Samples (+0.25 ms)", 0, -1, 0, NULL),
};
typedef char kChk7[(NCH(kLimParams) == RATA_LIM_COUNT) ? 1 : -1];

/* ---- EQ -------------------------------------------------------------------------------------
   Only the band picked in Edit Band is shown (rata_fx_param_visible); all of them sound. */
static const char* const kEqEdit[]  = { "Band 1", "Band 2", "Band 3", "Band 4", "Band 5", "Band 6", "Band 7", "Band 8" };
static const char* const kEqType[]  = { "Off", "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt" };
static const char* const kEqSlope[] = { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct", "72 dB/oct", "96 dB/oct" };
static const char* const kEqChan[]  = { "Stereo", "Mid", "Side", "Left", "Right" };
static const char* const kEqDyn[]   = { "Off", "Above Threshold", "Below Threshold" };
#define EQ_BAND(n, f) \
    CHO("b" n "_type", "Type", kEqType, RATA_EQT_OFF, -1, 0, NULL), \
    NUM("b" n "_freq", "Frequency", "Hz", 1, 1, f, 20.0f, 20000.0f, 5.0f, 40000.0f, -1, 0, NULL), \
    NUM("b" n "_gain", "Gain", "dB", 2, 0, 0.0f, -24.0f, 24.0f, -60.0f, 48.0f, -1, 0, NULL), \
    NUMW(RATA_FXW_DIAL, "b" n "_q", "Q (Wide-Narrow)", "", 3, 1, 0.707f, 0.1f, 20.0f, 0.05f, 200.0f, -1, 0, NULL), \
    CHO("b" n "_slope", "Slope", kEqSlope, 1, -1, 0, NULL), \
    CHO("b" n "_channel", "Works On", kEqChan, RATA_EQCH_STEREO, -1, 0, NULL), \
    CHO("b" n "_dynamic", "Dynamic", kEqDyn, RATA_EQD_OFF, -1, 0, NULL), \
    NUM("b" n "_threshold", "Threshold", "dB", 1, 0, -30.0f, -80.0f, 0.0f, -120.0f, 12.0f, -1, 0, NULL), \
    NUM("b" n "_ratio", "Ratio", ":1", 2, 1, 4.0f, 1.0f, 20.0f, 1.0f, 100.0f, -1, 0, NULL), \
    NUM("b" n "_range", "Range (Gain Change)", "dB", 1, 0, -12.0f, -24.0f, 24.0f, -60.0f, 48.0f, -1, 0, NULL), \
    NUM("b" n "_attack", "Attack", "ms", 2, 1, 5.0f, 0.1f, 200.0f, 0.02f, 2000.0f, -1, 0, NULL), \
    NUM("b" n "_release", "Release", "ms", 0, 1, 80.0f, 5.0f, 2000.0f, 1.0f, 10000.0f, -1, 0, NULL)
static const RataFxParamDesc kEqParams[] = {
    CHO("edit_band", "Edit Band", kEqEdit, 0, -1, 0, "Bands"),
    TOG("listen", "Hear Only What It Works On", 0, -1, 0, NULL),
    EQ_BAND("1", 80.0f), EQ_BAND("2", 160.0f), EQ_BAND("3", 400.0f), EQ_BAND("4", 1000.0f),
    EQ_BAND("5", 2500.0f), EQ_BAND("6", 5000.0f), EQ_BAND("7", 8000.0f), EQ_BAND("8", 12000.0f),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, "Output"),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kEqCurves[] = {
    { "drawn", "EQ", RATA_FXC_EQ, -1, 0 },
};

/* ---- Gain ---------------------------------------------------------------------------------- */
static const char* const kGaiCh[] = { "Stereo", "Swap Left / Right", "Mono Sum", "Left to Both", "Right to Both", "Mid Only", "Side Only" };
static const RataFxParamDesc kGaiParams[] = {
    NUM("level", "Level", "dB", 2, 0, 0.0f, -24.0f, 24.0f, -120.0f, 60.0f, -1, 0, "Level"),
    NUMW(RATA_FXW_DIAL, "pan", "Pan (Left-Right)", "%", 1, 0, 0.0f, -100.0f, 100.0f, -100.0f, 100.0f, -1, 0, "Stereo"),
    NUM("pan_law", "Center Level (Pan Law)", "dB", 1, 0, 0.0f, -6.0f, 0.0f, -6.0f, 0.0f, -1, 0, NULL),
    CHO("channels", "Channels", kGaiCh, RATA_GCH_STEREO, -1, 0, NULL),
    NUM("width", "Width", "%", 0, 0, 100.0f, 0.0f, 200.0f, 0.0f, 400.0f, -1, 0, NULL),
    NUM("mono_below", "Mono Below", "Hz", 0, 1, 10.0f, 10.0f, 500.0f, 10.0f, 20000.0f, -1, 0, NULL),
    TOG("invert_l", "Invert Polarity Left", 0, -1, 0, "Phase and Time"),
    TOG("invert_r", "Invert Polarity Right", 0, -1, 0, NULL),
    NUM("delay", "Delay", "ms", 3, 1, 0.0f, 0.0f, 50.0f, 0.0f, RATA_GAI_MAX_DELAY_MS, -1, 0, NULL),
    NUM("delay_lr", "Left / Right Offset", "ms", 3, 0, 0.0f, -10.0f, 10.0f, -100.0f, 100.0f, -1, 0, NULL),
    TOG("dc", "Remove DC Offset", 0, -1, 0, NULL),
};

/* ---- Delivery loudness ------------------------------------------------------------------------ */
const RataLoudStd rata_loud_std[RATA_LOUD_STD_COUNT] = {
    { L"Custom",                   0.0f,  0.0f,  0.0f },
    { L"EBU R128 (TV, Europe)",  -23.0f, 0.5f, -1.0f },   /* +-1 LU live */
    { L"ATSC A/85 (TV, US)",     -24.0f, 2.0f, -2.0f },
    { L"ARIB TR-B32 (TV, Japan)", -24.0f, 1.0f, -1.0f },
    { L"OP-59 (TV, Australia)",  -24.0f, 1.0f, -2.0f },
    { L"Streaming (Spotify, YouTube)", -14.0f, 1.0f, -1.0f },
    { L"Apple Music & Podcasts", -16.0f, 1.0f, -1.0f },
};
static const char* const kLoudStd[RATA_LOUD_STD_COUNT] = { "Custom", "EBU R128 (TV, Europe) -23 LUFS", "ATSC A/85 (TV, US) -24 LKFS",
    "ARIB TR-B32 (TV, Japan) -24 LKFS", "OP-59 (TV, Australia) -24 LKFS", "Streaming -14 LUFS", "Apple Music & Podcasts -16 LUFS" };

/* ---- Normalize ------------------------------------------------------------------------------ */
static const char* const kNrmMeasure[] = { "Loudness (LUFS)", "RMS", "Peak" };
static const RataFxParamDesc kNrmParams[] = {
    CHO("standard", "Delivery Standard", kLoudStd, 0, -1, 0, "Target"),
    NUM("target", "Target Level", "dB", 1, 0, -18.0f, -40.0f, 0.0f, -60.0f, 0.0f, RATA_NRM_STANDARD, 1u, NULL),
    CHO("measure", "Measured As", kNrmMeasure, RATA_NRMM_LOUDNESS, RATA_NRM_STANDARD, 1u, NULL),
    NUM("window", "Measured Over", "ms", 0, 1, 400.0f, 50.0f, 5000.0f, 10.0f, 30000.0f, -1, 0, NULL),
    NUM("rise", "Turns Up", "dB/s", 1, 1, 6.0f, 0.5f, 60.0f, 0.1f, 500.0f, -1, 0, "Speed"),
    NUM("fall", "Turns Down", "dB/s", 1, 1, 24.0f, 0.5f, 240.0f, 0.1f, 2000.0f, -1, 0, NULL),
    NUM("max_gain", "Most Gain", "dB", 1, 0, 24.0f, 0.0f, 40.0f, 0.0f, 60.0f, -1, 0, "Limits"),
    NUM("max_cut", "Most Reduction", "dB", 1, 0, 24.0f, 0.0f, 40.0f, 0.0f, 60.0f, -1, 0, NULL),
    NUM("gate", "Holds Below (Pauses)", "dB", 1, 0, -50.0f, -80.0f, -20.0f, -120.0f, 0.0f, -1, 0, NULL),
    NUM("ceiling", "Peak Ceiling", "dB", 2, 0, -1.0f, -24.0f, 0.0f, -60.0f, 0.0f, RATA_NRM_STANDARD, 1u, NULL),
};

/* ---- Noise Reduction ------------------------------------------------------------------------ */
static const char* const kDnsProfile[] = { "Follow the Noise", "Learn Now", "Use What Was Learned" };
static const RataFxParamDesc kDnsParams[] = {
    CHO("profile", "Noise Profile", kDnsProfile, RATA_DNSP_FOLLOW, -1, 0, "Noise"),
    NUM("reduce", "Reduction", "dB", 1, 0, 12.0f, 0.0f, 40.0f, 0.0f, 80.0f, -1, 0, NULL),
    NUM("threshold", "Threshold Over Noise", "dB", 1, 0, 6.0f, -6.0f, 24.0f, -24.0f, 48.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "knee", "Knee", "dB", 1, 0, 8.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, NULL),
    NUM("attack", "Opens In", "ms", 1, 1, 3.0f, 1.0f, 100.0f, 0.5f, 1000.0f, -1, 0, "Movement"),
    NUM("release", "Closes In", "ms", 0, 1, 80.0f, 10.0f, 1000.0f, 1.0f, 5000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "onset", "Keep Attacks", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("smooth", "Smoothing Across Frequency", "oct", 2, 0, 0.2f, 0.0f, 1.0f, 0.0f, 3.0f, -1, 0, NULL),
    NUM("adapt", "Follows Changes In", "s", 1, 1, 3.0f, 0.5f, 20.0f, 0.2f, 120.0f, RATA_DNS_PROFILE, 1u << RATA_DNSP_FOLLOW, NULL),
    NUMW(RATA_FXW_RANGE, "range_lo", "From", "Hz", 0, 1, 20.0f, 20.0f, 20000.0f, 10.0f, 20000.0f, -1, 0, "Range"),
    NUMW(RATA_FXW_RANGE_HI, "range_hi", "To", "Hz", 0, 1, 20000.0f, 20.0f, 20000.0f, 10.0f, 24000.0f, -1, 0, NULL),
    NUM("lookahead", LA_LABEL, "ms", 1, 1, 0.0f, 0.0f, 20.0f, 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS, -1, 0, NULL),
    NUM("hum", "Hum Removal", "dB", 1, 0, 0.0f, 0.0f, 48.0f, 0.0f, 80.0f, -1, 0, "Hum"),
    NUM("hum_freq", "Mains Frequency", "Hz", 2, 0, 50.0f, 49.0f, 61.0f, 20.0f, 400.0f, RATA_DNS_HUM, 0, NULL),
    NUMW(RATA_FXW_STEPS, "hum_harmonics", "Harmonics", "", 0, 0, 6.0f, 1.0f, 16.0f, 1.0f, 24.0f, RATA_DNS_HUM, 0, NULL),
    NUM("hum_width", "Notch Width", "Hz", 2, 1, 2.0f, 0.5f, 10.0f, 0.1f, 40.0f, RATA_DNS_HUM, 0, NULL),
    TOG("listen", "Hear Only What Is Removed", 0, -1, 0, "Output"),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kDnsCurves[] = {
    { "weight", "Reduction by Frequency", RATA_FXC_EQ, -1, 0 },
};
/* ---- Hum Removal ---------------------------------------------------------------------------- */
static const char* const kHumMains[] = { "Auto", "50 Hz", "60 Hz" };
static const RataFxParamDesc kHumParams[] = {
    CHO("mains", "Mains", kHumMains, 0, -1, 0, "Hum"),
    NUM("amount", "Amount", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("up_to", "Harmonics Up To", "Hz", 0, 1, 8000.0f, 500.0f, 16000.0f, 200.0f, 20000.0f, -1, 0, NULL),
    NUM("follow", "Follows Changes In", "ms", 0, 1, 150.0f, 30.0f, 1000.0f, 10.0f, 5000.0f, -1, 0, "Movement"),
    TOG("hold", "Leave the Notes Alone While Playing", 1, -1, 0, NULL),
    TOG("listen", "Hear Only What Is Removed", 0, -1, 0, "Output"),
};
typedef char kChkHum[(NCH(kHumParams) == RATA_HUM_COUNT && NCH(kHumMains) == 3) ? 1 : -1];

/* ---- Pitch ---------------------------------------------------------------------------------- */
static const RataFxParamDesc kPtxParams[] = {
    NUM("shift", "Shift", "st", 2, 0, 0.0f, -12.0f, 12.0f, -48.0f, 48.0f, -1, 0, NULL),
    TOG("keep_formants", "Keep Formants", 0, -1, 0, "Voice"),
    NUM("formant", "Formant Shift", "st", 2, 0, 0.0f, -12.0f, 12.0f, -24.0f, 24.0f, RATA_PTX_KEEP, 1u << 1, NULL),
    NUM("output_delay", "Output Delay", "ms", 2, 1, 5.33f, 0.67f, 21.33f, 0.67f, 21.34f, -1, 0, "Output"),    /* "delay" and "latency" in old files: one of a few (load_fx_key) */
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
typedef char kChkPtx[(NCH(kPtxParams) == RATA_PTX_COUNT) ? 1 : -1];

/* ---- Auto-Tune ------------------------------------------------------------------------------ */
static const char* const kAtnListen[] = { "Auto", "Voice", "Chords" };
static const RataFxParamDesc kAtnParams[] = {
    TOG("played", "Played", 0, -2, 0, NULL),
    NUM("tune", "Tune", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Correction"),
    NUM("steady", "Steady (Less Vibrato)", "%", 0, 0, 35.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("speed", "Speed", "ms", 0, 1, 40.0f, 0.0f, 400.0f, 0.0f, 2000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "hold", "Note Hold", "%", 0, 0, 60.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    TOG("my_octave", "Stay in the Octave That Is Sung", 1, RATA_ATN_PLAYED, 1u << 1, NULL),
    TOG("keep_formants", "Keep Formants", 1, -1, 0, "Voice"),
    NUM("formant", "Formant Shift", "st", 2, 0, 0.0f, -12.0f, 12.0f, -24.0f, 24.0f, RATA_ATN_KEEP, 1u << 1, NULL),
    CHO("listen", "Listen For", kAtnListen, 0, -1, 0, "Listening"),
    NUMW(RATA_FXW_RANGE, "voice_low", "Lowest Note", "Hz", 0, 1, 65.0f, 40.0f, 2000.0f, 40.0f, 2000.0f, RATA_ATN_LISTEN, 3u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "voice_high", "Highest Note", "Hz", 0, 1, 1100.0f, 40.0f, 2000.0f, 40.0f, 2000.0f, RATA_ATN_LISTEN, 3u, NULL),
    NUM("reference", "Reference A4", "Hz", 1, 0, 440.0f, 415.0f, 466.0f, 390.0f, 494.0f, -1, 0, NULL),
    NUM("output_delay", "Output Delay", "ms", 2, 1, 6.0f, 0.5f, 20.0f, 0.5f, 40.0f, -1, 0, "Output"),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};

/* ---- Vocoder -------------------------------------------------------------------------------- */
static const char* const kVocCarrier[] = { "Saw", "Square", "Strings", "Noise", "Sidechain" };
static const char* const kVocHarmony[] = { "One Note", "Octave", "Fifth", "Triad", "Seventh" };
#define VNOTES 7u       /* carriers with notes */
static const RataFxParamDesc kVocParams[] = {
    TOG("played", "Played", 0, -2, 0, NULL),
    CHO("carrier", "Instrument", kVocCarrier, 0, -1, 0, "Instrument"),
    NUMW(RATA_FXW_DIAL, "spread", "Spread", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VOC_P_CARRIER, 1u << 2, NULL),
    NUM("even", "Even Out Its Tone", "%", 0, 0, 80.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VOC_P_CARRIER, 1u << 4, NULL),
    CHO("harmony", "Harmony", kVocHarmony, 0, RATA_VOC_P_CARRIER, VNOTES, NULL),
    NUMW(RATA_FXW_STEPS, "octave", "Octave", "", 0, 0, 0.0f, -3.0f, 3.0f, -3.0f, 3.0f, RATA_VOC_P_CARRIER, VNOTES, NULL),
    NUM("follow", "Follow the Voice", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VOC_P_CARRIER, VNOTES, NULL),
    NUM("glide", "Glide", "ms", 0, 1, 20.0f, 0.0f, 500.0f, 0.0f, 3000.0f, RATA_VOC_P_CARRIER, VNOTES, NULL),
    NUMW(RATA_FXW_STEPS, "bands", "Bands", "", 0, 0, 32.0f, 8.0f, 48.0f, 8.0f, 48.0f, -1, 0, "Voice"),
    NUM("formant", "Formant Shift", "st", 2, 0, 0.0f, -12.0f, 12.0f, -24.0f, 24.0f, -1, 0, NULL),
    NUM("consonants", "Consonants", "%", 0, 0, 70.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("clean", "Remove Background", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("attack", "Attack", "ms", 1, 1, 0.0f, 0.0f, 100.0f, 0.0f, 1000.0f, -1, 0, NULL),
    NUM("release", "Release", "ms", 0, 1, 5.0f, 0.0f, 500.0f, 0.0f, 5000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "voice_low", "Lowest Note", "Hz", 0, 1, 65.0f, 40.0f, 2000.0f, 40.0f, 2000.0f, -1, 0, "Listening"),
    NUMW(RATA_FXW_RANGE_HI, "voice_high", "Highest Note", "Hz", 0, 1, 1100.0f, 40.0f, 2000.0f, 40.0f, 2000.0f, -1, 0, NULL),
    NUM("reference", "Reference A4", "Hz", 1, 0, 440.0f, 415.0f, 466.0f, 390.0f, 494.0f, RATA_VOC_P_CARRIER, VNOTES, NULL),
    NUM("output_delay", "Output Delay", "ms", 2, 1, 4.0f, 2.5f, 8.5f, 2.5f, 8.5f, -1, 0, "Output"),
    NUM("level", "Level", "dB", 1, 0, 0.0f, -24.0f, 24.0f, -60.0f, 48.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
typedef char kChkAtn[(NCH(kAtnParams) == RATA_ATN_COUNT && NCH(kVocParams) == RATA_VOC_P_COUNT) ? 1 : -1];

typedef char kChk9[(NCH(kEqParams) == RATA_EQ_COUNT && RATA_EQ_COUNT <= RATA_FX_MAX_PARAMS && NCH(kEqCurves) == RATA_EQ_C_COUNT &&
                    NCH(kEqEdit) == RATA_EQ_NB && NCH(kEqType) == RATA_EQT_COUNT && NCH(kGaiParams) == RATA_GAI_COUNT &&
                    NCH(kNrmParams) == RATA_NRM_COUNT && NCH(kDnsParams) == RATA_DNS_COUNT && NCH(kDnsCurves) == RATA_DNS_C_COUNT) ? 1 : -1];

/* ---- Gate ----------------------------------------------------------------------------------
   The transfer graph of the inspector edits threshold and ratio directly. */
static const RataFxParamDesc kGteParams[] = {
    NUM("threshold", "Threshold", "dB", 2, 0, -48.0f, -90.0f, 0.0f, -120.0f, 12.0f, -1, 0, "Curve"),
    NUM("ratio", "Ratio (Expander-Gate)", ":1", 2, 1, 10.0f, 1.0f, 20.0f, 1.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "knee", "Knee", "dB", 1, 0, 3.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, NULL),
    NUM("range", "Range (Max Reduction)", "dB", 1, 0, 60.0f, 1.0f, 90.0f, 0.5f, 120.0f, -1, 0, NULL),
    NUM("hysteresis", "Hysteresis (Stays Open)", "dB", 1, 0, 4.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, NULL),
    NUM("attack", "Attack", "ms", 2, 1, 1.0f, 0.05f, 100.0f, 0.01f, 1000.0f, -1, 0, "Timing"),
    NUM("hold", "Hold", "ms", 0, 1, 40.0f, 0.0f, 500.0f, 0.0f, 5000.0f, -1, 0, NULL),
    NUM("release", "Release", "ms", 0, 1, 120.0f, 5.0f, 2000.0f, 1.0f, 10000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "detect_low_cut", "Detect Low Cut", "Hz", 0, 1, 10.0f, 10.0f, 2000.0f, 10.0f, 10000.0f, -1, 0, "Detector"),
    NUMW(RATA_FXW_RANGE_HI, "detect_high_cut", "Detect High Cut", "Hz", 0, 1, 20000.0f, 200.0f, 20000.0f, 50.0f, 22000.0f, -1, 0, NULL),
    NUM("link", "Stereo Link", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("lookahead", LA_LABEL, "ms", 2, 1, 0.0f, 0.0f, 10.0f, 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS, -1, 0, NULL),
    TOG("sc_listen", "Hear the Detector", 0, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Output"),
};

/* ---- Modulation ----------------------------------------------------------------------------
   Chorus, flanger, doubler, vibrato, phaser, tremolo, harmonic tremolo and auto-pan are settings
   of one engine, and can sound together. */
static const char* const kRateBase[] = { "Hertz", "Tempo (BPM)" };
static const char* const kLfoShape[] = { "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Random (Smooth)", "Sample & Hold", "Drawn" };
static const char* const kPhStages[] = { "Off", "2", "4", "6", "8", "10", "12" };
#define VDRAWN (1u << RATA_LFO_DRAWN)
static const RataFxParamDesc kModParams[] = {
    CHO("sync", "Rate Base", kRateBase, 0, -1, 0, "Movement"),
    NUM("rate", "Rate", "Hz", 2, 1, 0.8f, 0.05f, 12.0f, 0.01f, 40.0f, RATA_MOD_SYNC, 1u << 0, NULL),
    NUM("bpm", "Tempo", "BPM", 2, 0, 120.0f, 40.0f, 240.0f, 10.0f, 999.0f, RATA_MOD_SYNC, 1u << 1, NULL),
    CHO("division", "Cycle Length", rata_fx_div_names, 4, RATA_MOD_SYNC, 1u << 1, NULL),
    CHO("shape", "Shape", kLfoShape, 0, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "phase", "Stereo Phase", "\xC2\xB0", 0, 0, 90.0f, 0.0f, 180.0f, 0.0f, 180.0f, -1, 0, NULL),
    NUM("drift", "Drift (Random)", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_STEPS, "voices", "Voices", "", 0, 0, 2.0f, 0.0f, 8.0f, 0.0f, (float)RATA_MOD_MAX_VOICES, -1, 0, "Delayed Voices"),
    NUM("delay", "Delay", "ms", 2, 1, 9.0f, 0.2f, 50.0f, 0.05f, 100.0f, RATA_MOD_VOICES, 0, NULL),
    NUM("depth", "Depth", "ms", 2, 1, 2.0f, 0.0f, 10.0f, 0.0f, 50.0f, RATA_MOD_VOICES, 0, NULL),
    NUM("voice_spread", "Delay Spread", "%", 0, 0, 20.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_MOD_VOICES, 0, NULL),
    NUM("voice_pan", "Voice Panning", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_MOD_VOICES, 0, NULL),
    NUM("feedback", "Feedback", "%", 1, 0, 0.0f, -95.0f, 95.0f, -98.0f, 98.0f, RATA_MOD_VOICES, 0, NULL),
    NUM("voice_mix", "Voices Mix", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_MOD_VOICES, 0, NULL),
    CHO("stages", "All-Pass Stages", kPhStages, 0, -1, 0, "Phaser"),
    NUM("phaser_freq", "Center", "Hz", 0, 1, 700.0f, 100.0f, 5000.0f, 20.0f, 15000.0f, RATA_MOD_STAGES, 0x7Eu, NULL),
    NUM("phaser_sweep", "Sweep", "oct", 2, 0, 1.5f, 0.0f, 4.0f, 0.0f, 6.0f, RATA_MOD_STAGES, 0x7Eu, NULL),
    NUM("phaser_feedback", "Feedback", "%", 1, 0, 30.0f, -95.0f, 95.0f, -98.0f, 98.0f, RATA_MOD_STAGES, 0x7Eu, NULL),
    NUM("phaser_mix", "Phaser Mix", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_MOD_STAGES, 0x7Eu, NULL),
    NUM("tremolo", "Tremolo", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Level"),
    NUM("harmonic", "Harmonic (Lows vs Highs)", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_MOD_TREM, 0, NULL),
    NUM("harmonic_freq", "Harmonic Split", "Hz", 0, 1, 700.0f, 100.0f, 4000.0f, 50.0f, 12000.0f, RATA_MOD_HARM, 0, NULL),
    NUM("pan", "Auto-Pan", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("low_keep", "Keep Lows Below", "Hz", 0, 1, 10.0f, 10.0f, 1000.0f, 10.0f, 4000.0f, -1, 0, "Output"),
    NUM("high_cut", "Voices High Cut", "Hz", 0, 1, 20000.0f, 1000.0f, 20000.0f, 200.0f, 22000.0f, RATA_MOD_VOICES, 0, NULL),
    NUM("width", "Width", "%", 0, 0, 100.0f, 0.0f, 200.0f, 0.0f, 200.0f, -1, 0, NULL),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kModCurves[] = {
    { "lfo_wave", "Movement Shape", RATA_FXC_WAVE, RATA_MOD_SHAPE, VDRAWN },
};

/* ---- Filter --------------------------------------------------------------------------------
   A resonant filter that moves: by hand (wah), with an oscillator (wobble), with the playing
   (auto-wah, envelope filter) or with each note's start (bubble). */
static const char* const kFltSlope[] = { "12 dB/oct", "24 dB/oct" };
static const RataFxParamDesc kFltParams[] = {
    NUMW(RATA_FXW_PAD, "cutoff", "Cutoff", "Hz", 0, 1, 800.0f, 40.0f, 12000.0f, 20.0f, 20000.0f, -1, 0, "Filter"),
    NUMW(RATA_FXW_PAD_Y, "resonance", "Resonance", "%", 1, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "type", "Low - Band - High Pass", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    CHO("slope", "Slope", kFltSlope, 0, -1, 0, NULL),
    NUM("drive", "Drive", "dB", 2, 0, 0.0f, 0.0f, 24.0f, 0.0f, 48.0f, -1, 0, NULL),
    CHO("sync", "Rate Base", kRateBase, 0, -1, 0, "Movement"),
    NUM("rate", "Rate", "Hz", 2, 1, 2.0f, 0.05f, 20.0f, 0.01f, 60.0f, RATA_FLT_SYNC, 1u << 0, NULL),
    NUM("bpm", "Tempo", "BPM", 2, 0, 120.0f, 40.0f, 240.0f, 10.0f, 999.0f, RATA_FLT_SYNC, 1u << 1, NULL),
    CHO("division", "Cycle Length", rata_fx_div_names, 10, RATA_FLT_SYNC, 1u << 1, NULL),
    CHO("shape", "Shape", kLfoShape, 0, -1, 0, NULL),
    NUM("lfo_depth", "Movement Depth", "oct", 2, 0, 0.0f, -4.0f, 4.0f, -8.0f, 8.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "phase", "Stereo Phase", "\xC2\xB0", 0, 0, 0.0f, 0.0f, 180.0f, 0.0f, 180.0f, -1, 0, NULL),
    TOG("retrigger", "Restart on Each Note", 0, -1, 0, NULL),
    NUM("env_depth", "Follow Playing", "oct", 2, 0, 0.0f, -4.0f, 4.0f, -8.0f, 8.0f, -1, 0, "Envelope"),
    NUM("env_threshold", "Starts At", "dB", 1, 0, -40.0f, -70.0f, 0.0f, -96.0f, 0.0f, -1, 0, NULL),
    NUM("env_span", "Full After", "dB", 1, 0, 30.0f, 3.0f, 48.0f, 1.0f, 96.0f, -1, 0, NULL),
    NUM("env_attack", "Rise", "ms", 2, 1, 5.0f, 0.1f, 200.0f, 0.05f, 2000.0f, -1, 0, NULL),
    NUM("env_release", "Fall", "ms", 0, 1, 150.0f, 5.0f, 2000.0f, 1.0f, 10000.0f, -1, 0, NULL),
    NUM("glide", "Glide", "ms", 1, 1, 2.0f, 0.0f, 200.0f, 0.0f, 2000.0f, -1, 0, "Output"),
    NUM("low_keep", "Keep Lows Below", "Hz", 0, 1, 10.0f, 10.0f, 1000.0f, 10.0f, 4000.0f, -1, 0, NULL),
    NUM("output", "Output", "dB", 2, 0, 0.0f, -24.0f, 12.0f, -60.0f, 24.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kFltCurves[] = {
    { "lfo_wave", "Movement Shape", RATA_FXC_WAVE, RATA_FLT_SHAPE, VDRAWN },
};
typedef char kChk8[(NCH(kGteParams) == RATA_GTE_COUNT && NCH(kModParams) == RATA_MOD_COUNT && NCH(kModCurves) == RATA_MOD_C_COUNT &&
                    NCH(kFltParams) == RATA_FLT_COUNT && NCH(kFltCurves) == RATA_FLT_C_COUNT && NCH(kLfoShape) == RATA_LFO_SHAPE_COUNT) ? 1 : -1];

float rata_comp_curve_gr(float x, float t, float r, float w, float range)
{
    if (r < 1.0f) r = 1.0f;
    float s = 1.0f / r - 1.0f, y;
    float d = x - t;
    if (w > 0.01f && 2.0f * fabsf(d) <= w) y = x + s * (d + 0.5f * w) * (d + 0.5f * w) / (2.0f * w);
    else if (2.0f * d < -w || d <= 0.0f)   y = x;
    else                                   y = t + d / r;
    float gr = y - x;
    if (gr > 0.0f) gr = 0.0f;
    if (range > 0.0f && gr < -range) gr = -range;
    return gr;
}

/* Mirror image of the compressor around the threshold: levels under it fall with the ratio */
float rata_gate_curve_gr(float x, float t, float r, float w, float range)
{
    if (r < 1.0f) r = 1.0f;
    float d = t - x, gr;                        /* dB under the threshold */
    if (w > 0.01f && 2.0f * fabsf(d) <= w) gr = -(r - 1.0f) * (d + 0.5f * w) * (d + 0.5f * w) / (2.0f * w);
    else if (d <= 0.0f)                    gr = 0.0f;
    else                                   gr = -(r - 1.0f) * d;
    if (range > 0.0f && gr < -range) gr = -range;
    return gr;
}

float rata_comp_curve_up(float in_db, float thresh, float ratio, float knee, float range)
{
    if (range <= 0.0f || ratio <= 1.0f) return 0.0f;
    float g = -rata_comp_curve_gr(-in_db, -thresh, ratio, knee, range);
    return g > 0.0f ? g : 0.0f;
}

float rata_comp_auto_makeup(float t, float r, float w, float range)
{
    return -0.5f * rata_comp_curve_gr(0.0f, t, r, w, range);
}

float rata_lim_curve(float x, float c, float w)
{
    if (w > 0.01f) {
        float d = x - c;
        if (2.0f * d < -w) return x;
        if (2.0f * d <= w) return x - (d + 0.5f * w) * (d + 0.5f * w) / (2.0f * w);
        return c;
    }
    return (x < c) ? x : c;
}
/* Every table must have exactly one entry per index */
typedef char kChk1[(NCH(kOdParams) == RATA_DRV_COUNT && NCH(kDistParams) == RATA_DRV_COUNT && NCH(kFuzzParams) == RATA_DRV_COUNT) ? 1 : -1];
typedef char kChk2[(NCH(kDrvCurves) == RATA_DRV_C_COUNT && NCH(kDlyParams) == RATA_DLY_COUNT && NCH(kDlyCurves) == RATA_DLY_C_COUNT) ? 1 : -1];
typedef char kChk3[(NCH(kRvbParams) == RATA_RVB_COUNT && NCH(kRvbCurves) == RATA_RVB_C_COUNT && NCH(kMicParams) == RATA_MIC_COUNT && NCH(kMicCurves) == RATA_MIC_C_COUNT) ? 1 : -1];
typedef char kChk4[(RATA_DRV_COUNT <= RATA_FX_MAX_PARAMS && RATA_DLY_COUNT <= RATA_FX_MAX_PARAMS && RATA_RVB_COUNT <= RATA_FX_MAX_PARAMS && RATA_MIC_COUNT <= RATA_FX_MAX_PARAMS) ? 1 : -1];

/* ---- Analyzers ---------------------------------------------------------------------------- */
static const char* const kAwfCh[]   = { "L + R Overlaid", "L / R Split", "Mid / Side", "Mono Sum" };
static const char* const kAspCh[]   = { "L + R Sum", "L / R", "Mid / Side" };
static const char* const kAspSize[] = { "2048 (fast)", "4096", "8192", "16384 (fine)" };
static const char* const kAspSm[]   = { "Off", "1/24 Octave", "1/12 Octave", "1/6 Octave", "1/3 Octave" };
static const char* const kAspView[] = { "Curve", "Spectrogram", "Curve + Spectrogram" };
static const char* const kAspWin[]  = { "Hann", "Blackman-Harris", "Flat Top (exact levels)", "Rectangular" };
static const char* const kAstView[] = { "Goniometer", "Polar Level" };
static const char* const kAldRms[]  = { "dBFS", "K-12", "K-14", "K-20" };
static const RataFxParamDesc kAwfParams[] = {
    CHO("channels", "Channels", kAwfCh, RATA_AWF_CH_OVERLAY, -1, 0, "Display"),
    NUM("time", "Time Window", "ms", 1, 1, 40.0f, 5.0f, 1000.0f, 1.0f, 4000.0f, -1, 0, NULL),
    NUM("gain", "Vertical Gain", "dB", 1, 0, 0.0f, 0.0f, 24.0f, -12.0f, 60.0f, -1, 0, NULL),
    TOG("trigger", "Trigger (rising zero crossing)", 1, -1, 0, NULL),
    TOG("freeze", "Freeze", 0, -1, 0, NULL),
};
static const RataFxParamDesc kAspParams[] = {
    CHO("channels", "Channels", kAspCh, RATA_ASPC_CH_SUM, -1, 0, "Analysis"),
    CHO("size", "Resolution", kAspSize, 2, -1, 0, NULL),
    CHO("smooth", "Smoothing", kAspSm, 2, -1, 0, NULL),
    NUM("slope", "Slope", "dB/oct", 1, 0, 3.0f, 0.0f, 6.0f, -6.0f, 12.0f, -1, 0, NULL),
    NUM("fall", "Fall Time", "ms", 0, 1, 400.0f, 20.0f, 3000.0f, 1.0f, 10000.0f, -1, 0, NULL),
    TOG("peak", "Peak Hold", 1, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "f_lo", "Lowest Frequency", "Hz", 0, 1, 20.0f, 10.0f, 1000.0f, 5.0f, 20000.0f, -1, 0, "Range"),
    NUMW(RATA_FXW_RANGE_HI, "f_hi", "Highest Frequency", "Hz", 0, 1, 20000.0f, 1000.0f, 24000.0f, 100.0f, 96000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "floor", "Floor", "dB", 0, 0, -96.0f, -144.0f, -40.0f, -200.0f, 0.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE_HI, "ceil", "Ceiling", "dB", 0, 0, 0.0f, -40.0f, 12.0f, -100.0f, 40.0f, -1, 0, NULL),
    TOG("freeze", "Freeze", 0, -1, 0, NULL),
    CHO("view", "View", kAspView, RATA_ASPC_VIEW_CURVE, -1, 0, "Display"),
    CHO("window", "Window", kAspWin, RATA_ASPC_WIN_HANN, -1, 0, NULL),
    NUM("avg", "Averaging Time", "ms", 0, 1, 0.0f, 0.0f, 3000.0f, 0.0f, 30000.0f, -1, 0, NULL),
    NUM("peak_fall", "Peak Fall (0 = hold)", "dB/s", 1, 0, 3.0f, 0.0f, 24.0f, 0.0f, 200.0f, RATA_ASPC_PEAK, 2u, NULL),
    NUM("sg_len", "Spectrogram Length", "s", 1, 1, 5.0f, 5.0f, 60.0f, 5.0f, 600.0f, RATA_ASPC_VIEW, 6u, NULL),
    TOG("ref", "Reference (kept from when it is switched on)", 0, -1, 0, NULL),
};
static const RataFxParamDesc kAstParams[] = {
    NUM("gain", "Display Gain", "dB", 1, 0, 0.0f, -12.0f, 24.0f, -24.0f, 60.0f, -1, 0, "Display"),
    TOG("auto", "Auto Gain", 1, -1, 0, NULL),
    NUM("decay", "Persistence", "ms", 0, 1, 250.0f, 20.0f, 2000.0f, 1.0f, 10000.0f, -1, 0, NULL),
    CHO("view", "View", kAstView, RATA_AST_VIEW_GONIO, -1, 0, NULL),
    NUM("time", "Correlation Time", "ms", 0, 1, 300.0f, 50.0f, 3000.0f, 10.0f, 30000.0f, -1, 0, NULL),
    TOG("bands", "Correlation per Band", 0, -1, 0, NULL),
};
static const RataFxParamDesc kAldParams[] = {
    CHO("standard", "Delivery Standard", kLoudStd, 0, -1, 0, "Targets"),
    NUM("target", "Target Loudness", "LUFS", 1, 0, -14.0f, -30.0f, -6.0f, -60.0f, 0.0f, RATA_ALD_STANDARD, 1u, NULL),
    NUM("peak_warn", "True Peak Warning", "dBTP", 1, 0, -1.0f, -12.0f, 0.0f, -40.0f, 6.0f, RATA_ALD_STANDARD, 1u, NULL),
    NUM("hold", "Peak Hold", "s", 1, 0, 2.0f, 0.0f, 10.0f, 0.0f, 60.0f, -1, 0, NULL),
    NUM("span", "History Length", "s", 0, 0, 30.0f, 5.0f, 59.0f, 5.0f, 59.0f, -1, 0, "Display"),
    CHO("rms", "RMS Scale", kAldRms, 0, -1, 0, NULL),
};
static const char* const kTonMode[]   = { "Real-time", "Temporal" };
static const char* const kTonSize[]   = { "4096 (fast)", "8192", "16384 (fine)" };
static const RataFxParamDesc kTonParams[] = {
    CHO("mode", "Mode", kTonMode, RATA_ATON_MODE_LIVE, -1, 0, "Analysis"),
    TOG("micro", "Microtonal scales", 1, -1, 0, NULL),
    CHO("size", "Resolution", kTonSize, 1, -1, 0, NULL),
    NUM("smooth", "Smoothing", "s", 1, 1, 0.3f, 0.05f, 1.0f, 0.02f, 3.0f, RATA_ATON_MODE, 1u << RATA_ATON_MODE_LIVE, NULL),
    NUM("window", "Response Time", "s", 1, 1, 12.0f, 2.0f, 60.0f, 1.0f, 300.0f, RATA_ATON_MODE, 1u << RATA_ATON_MODE_TEMPORAL, NULL),
    NUM("ref", "Reference A4", "Hz", 1, 0, 440.0f, 415.0f, 466.0f, 390.0f, 494.0f, -1, 0, NULL),
    TOG("freeze", "Freeze", 0, -1, 0, NULL),
};
static const char* const kAdgContent[] = { "Find Out", "Voice", "Music" };
static const RataFxParamDesc kAdgParams[] = {
    CHO("content", "What It Hears", kAdgContent, 0, -1, 0, "Goal"),
    NUM("target", "Loudness Wanted", "LUFS", 1, 0, -14.0f, -30.0f, -6.0f, -60.0f, 0.0f, -1, 0, NULL),
    NUM("ceiling", "Highest True Peak", "dBTP", 1, 0, -1.0f, -12.0f, 0.0f, -40.0f, 0.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "strength", "Repair Strength", "%", 0, 0, 80.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("speaker", "Lowest Note It Can Play", "Hz", 0, 1, 60.0f, 25.0f, 400.0f, 10.0f, 2000.0f, -1, 0, "Speaker"),
    NUM("travel", "Cone Travel Warning", "dB", 1, 0, -3.0f, -30.0f, 0.0f, -60.0f, 12.0f, -1, 0, NULL),
};
static const char* const kAmtBase[] = { "The two inputs", "The ring" };
static const RataFxParamDesc kAmtParams[] = {
    CHO("base", "Base Arrives At", kAmtBase, 0, -1, 0, "Inputs"),
    TOG("balance", "Balance", 1, -1, 0, "What to Match"),
    TOG("drive", "Breakup", 1, -1, 0, NULL),
    TOG("dynamics", "Dynamics", 1, -1, 0, NULL),
    TOG("space", "Echo and Room", 1, -1, 0, NULL),
    TOG("level", "Level", 1, -1, 0, NULL),
};
typedef char kChkA1[(NCH(kAwfParams) == RATA_AWF_COUNT && NCH(kAspParams) == RATA_ASPC_COUNT &&
                     NCH(kAstParams) == RATA_AST_COUNT && NCH(kAldParams) == RATA_ALD_COUNT &&
                     NCH(kTonParams) == RATA_ATON_COUNT && NCH(kAdgParams) == RATA_ADG_COUNT && NCH(kAmtParams) == RATA_AMT_COUNT) ? 1 : -1];

static const RataFxDef kDefs[] = {
    { RATA_APROC_WAVEFORM,   RATA_AWF_COUNT, kAwfParams,  0, NULL },
    { RATA_APROC_SPECTRUM,   RATA_ASPC_COUNT, kAspParams,  0, NULL },
    { RATA_APROC_STEREO,     RATA_AST_COUNT, kAstParams,  0, NULL },
    { RATA_APROC_LOUDNESS,   RATA_ALD_COUNT, kAldParams,  0, NULL },
    { RATA_APROC_TONALITY,   RATA_ATON_COUNT, kTonParams, 0, NULL },
    { RATA_APROC_DIAGNOSIS,  RATA_ADG_COUNT, kAdgParams,  0, NULL },
    { RATA_APROC_MATCH,      RATA_AMT_COUNT, kAmtParams,  0, NULL },
    { RATA_APROC_OVERDRIVE,  RATA_DRV_COUNT, kOdParams,   RATA_DRV_C_COUNT, kDrvCurves },
    { RATA_APROC_DISTORTION, RATA_DRV_COUNT, kDistParams, RATA_DRV_C_COUNT, kDrvCurves },
    { RATA_APROC_FUZZ,       RATA_DRV_COUNT, kFuzzParams, RATA_DRV_C_COUNT, kDrvCurves },
    { RATA_APROC_DELAY,      RATA_DLY_COUNT, kDlyParams,  RATA_DLY_C_COUNT, kDlyCurves },
    { RATA_APROC_REVERB,     RATA_RVB_COUNT, kRvbParams,  RATA_RVB_C_COUNT, kRvbCurves },
    { RATA_APROC_MIC,        RATA_MIC_COUNT, kMicParams,  RATA_MIC_C_COUNT, kMicCurves },
    { RATA_APROC_TRANSIENT,  RATA_TRS_COUNT, kTrsParams,  RATA_TRS_C_COUNT, NULL },
    { RATA_APROC_COMPRESSOR, RATA_CMP_COUNT, kCmpParams,  0, NULL },
    { RATA_APROC_LIMITER,    RATA_LIM_COUNT, kLimParams,  0, NULL },
    { RATA_APROC_GATE,       RATA_GTE_COUNT, kGteParams,  0, NULL },
    { RATA_APROC_MODULATION, RATA_MOD_COUNT, kModParams,  RATA_MOD_C_COUNT, kModCurves },
    { RATA_APROC_FILTER,     RATA_FLT_COUNT, kFltParams,  RATA_FLT_C_COUNT, kFltCurves },
    { RATA_APROC_EQ,         RATA_EQ_COUNT,  kEqParams,   RATA_EQ_C_COUNT,  kEqCurves },
    { RATA_APROC_GAIN,       RATA_GAI_COUNT, kGaiParams,  0, NULL },
    { RATA_APROC_NORMALIZE,  RATA_NRM_COUNT, kNrmParams,  0, NULL },
    { RATA_APROC_DENOISE,    RATA_DNS_COUNT, kDnsParams,  RATA_DNS_C_COUNT, kDnsCurves },
    { RATA_APROC_PITCH,      RATA_PTX_COUNT, kPtxParams,  0, NULL },
    { RATA_APROC_AUTOTUNE,   RATA_ATN_COUNT, kAtnParams,  0, NULL },
    { RATA_APROC_VOCODER,    RATA_VOC_P_COUNT, kVocParams, 0, NULL },
    { RATA_APROC_HUM,        RATA_HUM_COUNT, kHumParams,  0, NULL },
};

/* ---- Video: Color -------------------------------------------------------------------------
   First, when the footage is a camera's log, its scene light: exposure and white balance there, the camera's
   colours into the frame's, a shoulder above white (video/rata_camlog.h).
   Per channel (tables): exposure and white balance in linear light, input levels,
   contrast around a pivot, shadows / highlights, lift / gamma / gain / offset (master and per
   channel), output levels and the tone curves. Then across channels: channel mixer, hue rotation,
   saturation, vibrance and the hue / saturation / luma curves, then the output range. A .cube LUT
   runs before or after all of it. */
static const char* const kRange[] = { "Full (0-255)", "Limited (16-235)" };
static const char* const kLutPos[] = { "Before Grading", "After Grading" };
#define WHEEL(k, l, sec) \
    NUMW(RATA_FXW_WHEEL, k, l, "", 2, 0, 0.0f, -1.0f, 1.0f, -4.0f, 4.0f, -1, 0, sec), \
    NUMW(RATA_FXW_WHEEL_CH, k "_r", l " R", "", 2, 0, 0.0f, -1.0f, 1.0f, -4.0f, 4.0f, -1, 0, NULL), \
    NUMW(RATA_FXW_WHEEL_CH, k "_g", l " G", "", 2, 0, 0.0f, -1.0f, 1.0f, -4.0f, 4.0f, -1, 0, NULL), \
    NUMW(RATA_FXW_WHEEL_CH, k "_b", l " B", "", 2, 0, 0.0f, -1.0f, 1.0f, -4.0f, 4.0f, -1, 0, NULL)
/* In the order of RataCamLog */
static const char* const kVccCam[] = { "None (Video)", "Sony S-Log3 / S-Gamut3.Cine", "Sony S-Log3 / S-Gamut3",
    "ARRI LogC3 / AWG3", "ARRI LogC4 / AWG4", "Panasonic V-Log / V-Gamut", "Canon Log 3 / Cinema Gamut",
    "RED Log3G10 / RWG", "Fujifilm F-Log / F-Gamut", "Fujifilm F-Log2 / F-Gamut", "ACEScct / AP1" };
static const RataFxParamDesc kVccParams[] = {
    CHO("camera", "Camera Log", kVccCam, 0, -1, 0, "Camera Input"),
    NUM("exposure", "Exposure", "EV", 2, 0, 0.0f, -4.0f, 4.0f, -10.0f, 10.0f, -1, 0, "Exposure & Balance"),
    NUMW(RATA_FXW_PAD, "temperature", "Temperature", "", 2, 0, 0.0f, -100.0f, 100.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUMW(RATA_FXW_PAD_Y, "tint", "Tint", "", 2, 0, 0.0f, -100.0f, 100.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("contrast", "Contrast", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 400.0f, -1, 0, "Tone"),
    NUM("pivot", "Contrast Pivot", "", 3, 0, 0.5f, 0.1f, 0.9f, 0.0f, 1.0f, -1, 0, NULL),
    NUM("shadows", "Shadows", "%", 2, 0, 0.0f, -100.0f, 100.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("highlights", "Highlights", "%", 2, 0, 0.0f, -100.0f, 100.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "black_in", "Input Black", "", 3, 0, 0.0f, 0.0f, 0.5f, 0.0f, 0.95f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE_HI, "white_in", "Input White", "", 3, 0, 1.0f, 0.5f, 1.0f, 0.05f, 1.0f, -1, 0, NULL),
    NUM("black_out", "Output Black", "", 3, 0, 0.0f, 0.0f, 0.5f, 0.0f, 1.0f, -1, 0, NULL),
    NUM("white_out", "Output White", "", 3, 0, 1.0f, 0.5f, 1.0f, 0.0f, 1.0f, -1, 0, NULL),
    WHEEL("lift", "Lift", "Lift / Gamma / Gain"),
    WHEEL("gamma", "Gamma", NULL),
    WHEEL("gain", "Gain", NULL),
    WHEEL("offset", "Offset", NULL),
    NUM("saturation", "Saturation", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 300.0f, -1, 0, "Color"),
    NUM("vibrance", "Vibrance", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 200.0f, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "hue", "Hue Rotation", "\xC2\xB0", 2, 0, 0.0f, -180.0f, 180.0f, -180.0f, 180.0f, -1, 0, NULL),
    CHO("range", "Output Range", kRange, 0, -1, 0, "Output"),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("shadow_range", "Shadows Range", "%", 1, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Tone Ranges"),
    NUM("highlight_range", "Highlights Range", "%", 1, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("mix_rr", "Red from Red", "%", 1, 0, 100.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, "Channel Mixer"),
    NUM("mix_rg", "Red from Green", "%", 1, 0, 0.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_rb", "Red from Blue", "%", 1, 0, 0.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_gr", "Green from Red", "%", 1, 0, 0.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_gg", "Green from Green", "%", 1, 0, 100.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_gb", "Green from Blue", "%", 1, 0, 0.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_br", "Blue from Red", "%", 1, 0, 0.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_bg", "Blue from Green", "%", 1, 0, 0.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    NUM("mix_bb", "Blue from Blue", "%", 1, 0, 100.0f, -100.0f, 200.0f, -200.0f, 200.0f, -1, 0, NULL),
    CHO("lut_position", "LUT Position", kLutPos, 1, -1, 0, "LUT (.cube)"),
    NUM("lut_mix", "LUT Mix", "%", 1, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
};
static const RataFxCurveDesc kVccCurves[] = {
    { "tone_rgb", "Tone Curve (RGB)", RATA_FXC_TONE, -1, 0 },
    { "tone_r", "Red Curve", RATA_FXC_TONE, -1, 0 },
    { "tone_g", "Green Curve", RATA_FXC_TONE, -1, 0 },
    { "tone_b", "Blue Curve", RATA_FXC_TONE, -1, 0 },
    { "hue_sat", "Hue vs Saturation", RATA_FXC_HUE, -1, 0 },
    { "hue_hue", "Hue vs Hue (100% = 180\xC2\xB0)", RATA_FXC_HUE, -1, 0 },
    { "luma_sat", "Luma vs Saturation", RATA_FXC_LUMA, -1, 0 },
    { "hue_luma", "Hue vs Luma", RATA_FXC_HUE, -1, 0 },
    { "sat_sat", "Saturation vs Saturation", RATA_FXC_LUMA, -1, 0 },
    { "luma_luma", "Luma vs Luma", RATA_FXC_LUMA, -1, 0 },
};

/* ---- Video: Detail ------------------------------------------------------------------------
   Edge-preserving denoise, blur (any aspect: horizontal streak to vertical), clarity (local
   contrast at a large radius, negative softens) and an unsharp mask with a noise threshold. */
static const RataFxParamDesc kVdtParams[] = {
    NUM("denoise", "Denoise", "%", 2, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Denoise"),
    NUM("denoise_radius", "Denoise Radius", "px", 2, 0, 2.0f, 1.0f, 4.0f, 1.0f, 8.0f, RATA_VDT_DENOISE, 0, NULL),
    NUM("denoise_threshold", "Edge Threshold", "%", 2, 0, 12.0f, 1.0f, 50.0f, 0.5f, 100.0f, RATA_VDT_DENOISE, 0, NULL),
    NUM("blur", "Blur Radius", "px", 2, 1, 0.0f, 0.0f, 50.0f, 0.0f, 200.0f, -1, 0, "Blur"),
    NUM("blur_aspect", "Blur Aspect (H-V)", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 100.0f, RATA_VDT_BLUR, 0, NULL),
    NUM("clarity", "Clarity", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 300.0f, -1, 0, "Clarity"),
    NUM("clarity_radius", "Clarity Radius", "px", 2, 1, 30.0f, 5.0f, 100.0f, 2.0f, 200.0f, -1, 0, NULL),
    NUM("sharpen", "Sharpen", "%", 2, 0, 0.0f, 0.0f, 200.0f, 0.0f, 500.0f, -1, 0, "Sharpen"),
    NUM("sharpen_radius", "Sharpen Radius", "px", 2, 1, 1.0f, 0.3f, 5.0f, 0.2f, 20.0f, -1, 0, NULL),
    NUM("sharpen_threshold", "Sharpen Threshold", "", 2, 0, 2.0f, 0.0f, 30.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Output"),
};

/* ---- Video: Keyer -------------------------------------------------------------------------
   Chroma key on the hue circle (key hue, width, soft edge, minimum saturation, kept luma range)
   or luma key; the matte can be choked / grown, feathered and shaped; spill of the key color
   is pulled back to neutral on what remains. Transparent output lets lower Layout views show
   through. */
static const char* const kKeyMode[] = { "Chroma Key", "Luma Key", "None (Shape Only)" };
static const char* const kKeyView[] = { "Composite", "Matte", "Source" };
static const char* const kKeyBg[]   = { "Transparent", "Color" };
static const RataFxParamDesc kVkyParams[] = {
    CHO("mode", "Key Mode", kKeyMode, 0, -1, 0, "Key"),
    NUMW(RATA_FXW_DIAL, "key_hue", "Key Hue", "\xC2\xB0", 2, 0, 120.0f, 0.0f, 360.0f, 0.0f, 360.0f, RATA_VKY_MODE, 1u << 0, NULL),
    NUM("key_saturation", "Min Saturation", "%", 2, 0, 20.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VKY_MODE, 1u << 0, NULL),
    NUM("tolerance", "Hue Width", "\xC2\xB0", 2, 0, 35.0f, 1.0f, 120.0f, 0.5f, 180.0f, RATA_VKY_MODE, 1u << 0, NULL),
    NUM("softness", "Hue Softness", "\xC2\xB0", 2, 0, 20.0f, 0.0f, 90.0f, 0.0f, 180.0f, RATA_VKY_MODE, 1u << 0, NULL),
    NUMW(RATA_FXW_RANGE, "luma_low", "Luma Low", "%", 2, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE_HI, "luma_high", "Luma High", "%", 2, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("luma_softness", "Luma Softness", "%", 2, 0, 5.0f, 0.0f, 50.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("choke", "Choke / Grow", "px", 2, 0, 0.0f, -10.0f, 10.0f, -40.0f, 40.0f, -1, 0, "Matte"),
    NUM("feather", "Feather", "px", 2, 0, 1.0f, 0.0f, 20.0f, 0.0f, 80.0f, -1, 0, NULL),
    NUM("matte_gamma", "Matte Gamma", "", 2, 1, 1.0f, 0.25f, 4.0f, 0.1f, 10.0f, -1, 0, NULL),
    TOG("invert", "Invert Matte", 0, -1, 0, NULL),
    NUM("spill", "Spill Suppression", "%", 2, 0, 60.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VKY_MODE, 1u << 0, "Spill"),
    NUM("spill_range", "Spill Hue Width", "\xC2\xB0", 2, 0, 70.0f, 10.0f, 180.0f, 1.0f, 180.0f, RATA_VKY_MODE, 1u << 0, NULL),
    CHO("view", "View", kKeyView, 0, -1, 0, "Output"),
    CHO("background", "Background", kKeyBg, 0, -1, 0, NULL),
    NUM("bg_r", "Background R", "", 0, 0, 0.0f, 0.0f, 255.0f, 0.0f, 255.0f, RATA_VKY_BG, 1u << 1, NULL),
    NUM("bg_g", "Background G", "", 0, 0, 0.0f, 0.0f, 255.0f, 0.0f, 255.0f, RATA_VKY_BG, 1u << 1, NULL),
    NUM("bg_b", "Background B", "", 0, 0, 0.0f, 0.0f, 255.0f, 0.0f, 255.0f, RATA_VKY_BG, 1u << 1, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("saturation_softness", "Saturation Softness", "%", 1, 0, 8.0f, 0.0f, 50.0f, 0.0f, 100.0f, RATA_VKY_MODE, 1u << 0, "Key Refinement"),
    NUMW(RATA_FXW_RANGE, "clip_black", "Matte Black Clip", "%", 1, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE_HI, "clip_white", "Matte White Clip", "%", 1, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    TOG("shape", "Shape Mask", 0, -1, 0, "Shape"),
    NUMW(RATA_FXW_PAD, "shape_x", "Shape X", "%", 2, 0, 0.0f, -50.0f, 50.0f, -200.0f, 200.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    NUMW(RATA_FXW_PAD_Y, "shape_y", "Shape Y", "%", 2, 0, 0.0f, -50.0f, 50.0f, -200.0f, 200.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    NUM("shape_w", "Width (of Height)", "%", 1, 0, 100.0f, 1.0f, 200.0f, 0.1f, 400.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    NUM("shape_h", "Height", "%", 1, 0, 100.0f, 1.0f, 100.0f, 0.1f, 400.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    NUMW(RATA_FXW_DIAL, "shape_rotate", "Shape Rotation", "\xC2\xB0", 2, 0, 0.0f, -180.0f, 180.0f, -180.0f, 180.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    NUM("shape_round", "Roundness", "%", 1, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    NUM("shape_feather", "Shape Feather", "px", 1, 0, 2.0f, 0.0f, 100.0f, 0.0f, 400.0f, RATA_VKY_SHAPE, 1u << 1, NULL),
    TOG("shape_invert", "Invert Shape", 0, RATA_VKY_SHAPE, 1u << 1, NULL),
};

/* ---- Video: Stylize ------------------------------------------------------------------------ */
static const RataFxParamDesc kVstParams[] = {
    NUM("vignette", "Vignette", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 100.0f, -1, 0, "Vignette"),
    NUM("vignette_size", "Size", "%", 2, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VST_VIGNETTE, 0, NULL),
    NUM("vignette_round", "Roundness", "%", 2, 0, 0.0f, -100.0f, 100.0f, -100.0f, 100.0f, RATA_VST_VIGNETTE, 0, NULL),
    NUM("vignette_feather", "Feather", "%", 2, 0, 50.0f, 1.0f, 100.0f, 1.0f, 100.0f, RATA_VST_VIGNETTE, 0, NULL),
    NUM("glow", "Glow", "%", 2, 0, 0.0f, 0.0f, 200.0f, 0.0f, 500.0f, -1, 0, "Glow"),
    NUM("glow_threshold", "Glow Threshold", "%", 2, 0, 70.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VST_GLOW, 0, NULL),
    NUM("glow_radius", "Glow Radius", "px", 2, 1, 20.0f, 1.0f, 100.0f, 0.5f, 200.0f, RATA_VST_GLOW, 0, NULL),
    NUM("aberration", "Chromatic Aberration", "px", 2, 0, 0.0f, -10.0f, 10.0f, -40.0f, 40.0f, -1, 0, "Lens"),
    NUM("grain", "Grain", "%", 2, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Grain"),
    NUM("grain_size", "Grain Size", "px", 2, 0, 1.5f, 1.0f, 4.0f, 1.0f, 16.0f, RATA_VST_GRAIN, 0, NULL),
    NUM("grain_color", "Grain Color", "%", 2, 0, 20.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VST_GRAIN, 0, NULL),
    TOG("grain_animated", "Animated Grain", 1, RATA_VST_GRAIN, 0, NULL),
    NUMW(RATA_FXW_STEPS, "posterize", "Posterize Levels", "", 0, 1, 256.0f, 2.0f, 256.0f, 2.0f, 256.0f, -1, 0, "Graphic"),
    NUM("pixelate", "Pixel Size", "px", 0, 1, 1.0f, 1.0f, 64.0f, 1.0f, 256.0f, -1, 0, NULL),
    NUM("scanlines", "Scanlines", "%", 2, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("scan_spacing", "Scanline Spacing", "px", 2, 0, 4.0f, 2.0f, 20.0f, 2.0f, 64.0f, RATA_VST_SCANLINES, 0, NULL),
    NUM("mix", "Mix", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Output"),
};

/* ---- Video: Transform ---------------------------------------------------------------------- */
static const char* const kEdge[] = { "Black", "Transparent", "Stretch Edge", "Mirror", "Repeat" };
static const RataFxParamDesc kVtrParams[] = {
    TOG("flip_h", "Flip Horizontal", 0, -1, 0, "Orientation"),
    TOG("flip_v", "Flip Vertical", 0, -1, 0, NULL),
    NUMW(RATA_FXW_DIAL, "rotate", "Rotation", "\xC2\xB0", 2, 0, 0.0f, -180.0f, 180.0f, -180.0f, 180.0f, -1, 0, NULL),
    NUM("zoom", "Zoom", "%", 2, 1, 100.0f, 25.0f, 400.0f, 1.0f, 2000.0f, -1, 0, "Scale"),
    NUM("zoom_x", "Stretch X", "%", 2, 1, 100.0f, 25.0f, 400.0f, 1.0f, 2000.0f, -1, 0, NULL),
    NUM("zoom_y", "Stretch Y", "%", 2, 1, 100.0f, 25.0f, 400.0f, 1.0f, 2000.0f, -1, 0, NULL),
    NUMW(RATA_FXW_PAD, "pan_x", "Position X", "%", 2, 0, 0.0f, -100.0f, 100.0f, -400.0f, 400.0f, -1, 0, "Position"),
    NUMW(RATA_FXW_PAD_Y, "pan_y", "Position Y", "%", 2, 0, 0.0f, -100.0f, 100.0f, -400.0f, 400.0f, -1, 0, NULL),
    NUMW(RATA_FXW_PAD, "skew_x", "Skew X", "\xC2\xB0", 2, 0, 0.0f, -45.0f, 45.0f, -80.0f, 80.0f, -1, 0, NULL),
    NUMW(RATA_FXW_PAD_Y, "skew_y", "Skew Y", "\xC2\xB0", 2, 0, 0.0f, -45.0f, 45.0f, -80.0f, 80.0f, -1, 0, NULL),
    CHO("edge", "Outside Picture", kEdge, 0, -1, 0, "Edges"),
};
typedef char kChkV1[(NCH(kVccParams) == RATA_VCC_COUNT && NCH(kVccCurves) == RATA_VCC_C_COUNT && NCH(kVdtParams) == RATA_VDT_COUNT) ? 1 : -1];
typedef char kChkV2[(NCH(kVkyParams) == RATA_VKY_COUNT && NCH(kVstParams) == RATA_VST_COUNT && NCH(kVtrParams) == RATA_VTR_COUNT) ? 1 : -1];
typedef char kChkV3[(RATA_VCC_COUNT <= RATA_FX_MAX_PARAMS && RATA_VCC_C_COUNT <= RATA_FX_MAX_CURVES) ? 1 : -1];

static const char* const kVhsMode[]  = { "RGB Overlaid", "Luma", "RGB Parade" };
static const char* const kVhsScale[] = { "Linear", "Logarithmic" };
static const char* const kVwfMode[]  = { "Luma", "RGB Parade", "RGB Overlaid", "YCbCr Parade" };
static const char* const kVwfUnit[]  = { "Percent", "Code Values (0-255)", "Video Levels (16-235)" };
static const char* const kVvsZoom[]  = { "1x", "2x", "4x" };
static const RataFxParamDesc kVhsParams[] = {
    CHO("mode", "Mode", kVhsMode, RATA_VHS_RGB, -1, 0, "Display"),
    CHO("scale", "Scale", kVhsScale, 0, -1, 0, NULL),
};
static const RataFxParamDesc kVwfParams[] = {
    CHO("mode", "Mode", kVwfMode, RATA_VWF_LUMA, -1, 0, "Display"),
    NUM("intensity", "Trace Intensity", "%", 0, 0, 60.0f, 5.0f, 100.0f, 1.0f, 100.0f, -1, 0, NULL),
    TOG("guides", "Level Guides", 1, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "lo", "Lowest Level", "%", 1, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Scale"),
    NUMW(RATA_FXW_RANGE_HI, "hi", "Highest Level", "%", 1, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    CHO("unit", "Unit", kVwfUnit, 0, RATA_VWF_GUIDES, 2u, NULL),
    TOG("tall", "Tall (one row per level)", 0, -1, 0, NULL),
};
static const char* const kVvsLevel[] = { "75%", "100%" };
static const char* const kVvsView[]  = { "Cb / Cr", "CIE 1931 xy", "CIE 1976 u'v'" };
static const RataFxParamDesc kVvsParams[] = {
    CHO("zoom", "Zoom", kVvsZoom, 0, -1, 0, "Display"),
    NUM("intensity", "Trace Intensity", "%", 0, 0, 60.0f, 5.0f, 100.0f, 1.0f, 100.0f, -1, 0, NULL),
    TOG("targets", "Color Targets", 1, RATA_VVS_VIEW, 1u, NULL),
    TOG("skin", "Skin Tone Line", 1, RATA_VVS_VIEW, 1u, NULL),
    NUM("fine", "Fine Zoom", "x", 2, 0, 1.0f, 1.0f, 2.0f, 1.0f, 2.0f, -1, 0, NULL),
    CHO("level", "Target Level", kVvsLevel, 0, RATA_VVS_VIEW, 1u, NULL),
    CHO("view", "View", kVvsView, RATA_VVS_CBCR, -1, 0, NULL),
    TOG("gamuts", "Gamuts (Rec. 709, P3, Rec. 2020)", 1, RATA_VVS_VIEW, 6u, NULL),
};
static const char* const kVplMode[] = { "Measured", "Monochromatic", "Analogous", "Complementary", "Split Complementary", "Triadic", "Tetradic" };
static const RataFxParamDesc kVplParams[] = {
    CHO("harmony", "Harmony", kVplMode, RATA_VPL_COMPLEMENTARY, -1, 0, "Palette"),
    NUMW(RATA_FXW_STEPS, "colors", "Colors", "", 0, 0, 5.0f, 3.0f, 8.0f, 3.0f, 8.0f, -1, 0, NULL),
    TOG("neutrals", "Count Neutrals", 0, -1, 0, NULL),
};
static const char* const kVatView[] = { "Heatmap + Gaze Path", "Heatmap", "Gaze Path" };
static const RataFxParamDesc kVatParams[] = {
    CHO("view", "View", kVatView, RATA_VAT_BOTH, -1, 0, "Display"),
    NUMW(RATA_FXW_STEPS, "fixations", "Fixations", "", 0, 0, 5.0f, 2.0f, 10.0f, 1.0f, 12.0f, -1, 0, NULL),
    NUM("center_bias", "Center Bias", "%", 0, 0, 30.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    TOG("thirds", "Rule of Thirds", 1, -1, 0, NULL),
    TOG("balance", "Visual Balance", 0, -1, 0, "Composition"),
    TOG("level", "Horizon", 0, -1, 0, NULL),
};
static const char* const kVasPeak[]   = { "Red", "Green", "Blue", "Yellow", "White" };
static const char* const kVasSpiral[] = { "Off", "Upper Right", "Upper Left", "Lower Right", "Lower Left" };
static const char* const kVasMask[]   = { "Off", "9:16", "4:5", "1:1", "4:3", "16:9", "1.85:1", "2:1", "2.39:1", "Custom" };
static const RataFxParamDesc kVasParams[] = {
    NUM("zoom", "Zoom (around the probe)", "x", 1, 1, 1.0f, 1.0f, 8.0f, 1.0f, 32.0f, -1, 0, "Picture"),
    TOG("mono", "Black and White", 0, -1, 0, NULL),
    TOG("clip", "Clipping Warning", 1, -1, 0, "Exposure"),
    NUMW(RATA_FXW_RANGE, "clip_lo", "Clipped Shadows", "%", 1, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_CLIP, 2u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "clip_hi", "Clipped Highlights", "%", 1, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_CLIP, 2u, NULL),
    TOG("zebra", "Zebra", 0, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "zebra_lo", "Zebra From", "%", 1, 0, 70.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_ZEBRA, 2u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "zebra_hi", "Zebra To", "%", 1, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_ZEBRA, 2u, NULL),
    TOG("false", "False Color", 0, -1, 0, NULL),
    NUMW(RATA_FXW_RANGE, "fc_black", "Violet Up To", "%", 1, 0, 2.0f, 0.0f, 30.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "fc_dark", "Blue Up To", "%", 1, 0, 10.0f, 0.0f, 30.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE, "fc_grey_lo", "Green From (middle grey)", "%", 1, 0, 43.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "fc_grey_hi", "Green To", "%", 1, 0, 49.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE, "fc_skin_lo", "Pink From (light skin)", "%", 1, 0, 60.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "fc_skin_hi", "Pink To", "%", 1, 0, 70.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE, "fc_bright", "Yellow From", "%", 1, 0, 92.0f, 70.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    NUMW(RATA_FXW_RANGE_HI, "fc_clip", "Red From", "%", 1, 0, 99.0f, 70.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_FALSE, 2u, NULL),
    TOG("peaking", "Focus Peaking", 0, -1, 0, "Focus"),
    NUM("peak_sens", "Sensitivity", "%", 0, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_PEAKING, 2u, NULL),
    CHO("peak_color", "Peaking Color", kVasPeak, 0, RATA_VAS_PEAKING, 2u, NULL),
    TOG("thirds", "Rule of Thirds", 1, -1, 0, "Guides"),
    TOG("golden", "Golden Ratio", 0, -1, 0, NULL),
    CHO("spiral", "Golden Spiral Towards", kVasSpiral, 0, -1, 0, NULL),
    TOG("diagonals", "Diagonals", 0, -1, 0, NULL),
    TOG("center", "Center", 0, -1, 0, NULL),
    TOG("safe", "Safe Areas", 0, -1, 0, NULL),
    NUM("safe_action", "Action Safe", "%", 1, 0, 93.0f, 80.0f, 100.0f, 10.0f, 100.0f, RATA_VAS_SAFE, 2u, NULL),
    NUM("safe_title", "Title Safe", "%", 1, 0, 90.0f, 80.0f, 100.0f, 10.0f, 100.0f, RATA_VAS_SAFE, 2u, NULL),
    CHO("mask", "Aspect Mask", kVasMask, RATA_VAS_MASK_OFF, -1, 0, NULL),
    NUM("mask_ratio", "Width / Height", ":1", 3, 1, 1.5f, 0.5f, 3.0f, 0.1f, 10.0f, RATA_VAS_MASK, 1u << RATA_VAS_MASK_CUSTOM, NULL),
    NUM("mask_dim", "Mask Opacity", "%", 0, 0, 70.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_VAS_MASK, 0x3FEu, NULL),
    NUM("guide_alpha", "Guide Opacity", "%", 0, 0, 55.0f, 5.0f, 100.0f, 5.0f, 100.0f, -1, 0, NULL),
    NUMW(RATA_FXW_PAD, "probe_x", "Position X", "%", 2, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Probe"),
    NUMW(RATA_FXW_PAD_Y, "probe_y", "Position Y", "%", 2, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("probe_size", "Area (0 = one pixel)", "%", 1, 0, 2.0f, 0.0f, 25.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("white_nits", "White Level", "nits", 0, 1, 100.0f, 80.0f, 500.0f, 10.0f, 10000.0f, -1, 0, NULL),
};
typedef char kChkVas[(NCH(kVasParams) == RATA_VAS_COUNT && NCH(kVasMask) == RATA_VAS_MASK_CUSTOM + 1) ? 1 : -1];
typedef char kChkVA[(NCH(kVhsParams) == RATA_VHS_COUNT && NCH(kVwfParams) == RATA_VWF_COUNT && NCH(kVvsParams) == RATA_VVS_COUNT &&
                     NCH(kVplParams) == RATA_VPL_COUNT && NCH(kVatParams) == RATA_VAT_COUNT && NCH(kVplMode) == RATA_VPL_MODE_COUNT) ? 1 : -1];

/* ---- Sources ------------------------------------------------------------------------------- */
const uint16_t rata_cam_res[RATA_CAM_RES_N][2] = { { 0, 0 }, { 320, 240 }, { 640, 360 }, { 640, 480 }, { 800, 600 }, { 960, 540 }, { 1280, 720 },
    { 1280, 960 }, { 1600, 1200 }, { 1920, 1080 }, { 2560, 1440 }, { 2592, 1944 }, { 3840, 2160 }, { 7680, 4320 } };
const uint16_t rata_cam_fps[RATA_CAM_FPS_N] = { 0, 5, 10, 15, 20, 24, 25, 30, 50, 60, 90, 120 };
static const char* const kCamRes[] = { "Auto", "320x240", "640x360", "640x480", "800x600", "960x540", "1280x720", "1280x960", "1600x1200",
                                       "1920x1080", "2560x1440", "2592x1944", "3840x2160", "7680x4320" };
static const char* const kCamFps[] = { "Auto", "5", "10", "15", "20", "24", "25", "30", "50", "60", "90", "120" };
static const char* const kCamFmt[] = { "Auto", "NV12", "YUY2", "MJPEG", "RGB", "H.264" };
#define CAMC(id, key, label, sec) \
    TOG(key "_on", "Set " label, 0, -1, 0, sec), \
    NUM(key, label, "%", 1, 0, 50.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_CAM_CTL + 2 * (id), 2u, NULL)
static const RataFxParamDesc kCamParams[] = {
    CHO("res", "Resolution", kCamRes, 0, -1, 0, "Camera Mode (the nearest it offers)"),
    CHO("fps", "Frame Rate", kCamFps, 0, -1, 0, NULL),
    CHO("fmt", "Format", kCamFmt, 0, -1, 0, NULL),
    CAMC(RATA_CAMC_EXPOSURE,   "exposure",   "Exposure",      "Exposure and Focus"),
    CAMC(RATA_CAMC_IRIS,       "iris",       "Iris",          NULL),
    CAMC(RATA_CAMC_GAIN,       "gain",       "Gain",          NULL),
    CAMC(RATA_CAMC_BACKLIGHT,  "backlight",  "Backlight Compensation", NULL),
    CAMC(RATA_CAMC_FOCUS,      "focus",      "Focus",         NULL),
    CAMC(RATA_CAMC_WHITE,      "white",      "White Balance", "Color"),
    CAMC(RATA_CAMC_BRIGHTNESS, "brightness", "Brightness",    NULL),
    CAMC(RATA_CAMC_CONTRAST,   "contrast",   "Contrast",      NULL),
    CAMC(RATA_CAMC_SATURATION, "saturation", "Saturation",    NULL),
    CAMC(RATA_CAMC_HUE,        "hue",        "Hue",           NULL),
    CAMC(RATA_CAMC_GAMMA,      "gamma",      "Gamma",         NULL),
    CAMC(RATA_CAMC_SHARPNESS,  "sharpness",  "Sharpness",     NULL),
    CAMC(RATA_CAMC_ZOOM,       "zoom",       "Zoom",          "Lens"),
    CAMC(RATA_CAMC_PAN,        "pan",        "Pan",           NULL),
    CAMC(RATA_CAMC_TILT,       "tilt",       "Tilt",          NULL),
};
typedef char kChkCam[(NCH(kCamParams) == RATA_CAM_COUNT && RATA_CAM_COUNT <= RATA_SRC_V && NCH(kCamRes) == RATA_CAM_RES_N &&
                      NCH(kCamFps) == RATA_CAM_FPS_N && NCH(kCamFmt) == RATA_CAMF_COUNT) ? 1 : -1];
static const RataFxDef kCamDef = { -1, RATA_CAM_COUNT, kCamParams, 0, NULL };

/* A color: hue on a dial, saturation and brightness on a field */
#define HSV(k, l, h, s, v, vp, vm, sec) \
    NUMW(RATA_FXW_DIAL, k "hue", l " Hue", "\xC2\xB0", 1, 0, h, 0.0f, 360.0f, 0.0f, 360.0f, vp, vm, sec), \
    NUMW(RATA_FXW_PAD, k "sat", l " Saturation", "%", 1, 0, s, 0.0f, 100.0f, 0.0f, 100.0f, vp, vm, NULL), \
    NUMW(RATA_FXW_PAD_Y, k "val", l " Brightness", "%", 1, 0, v, 0.0f, 100.0f, 0.0f, 100.0f, vp, vm, NULL)
static const char* const kColFill[] = { "Solid", "Linear", "Radial" };
static const RataFxParamDesc kColParams[] = {
    CHO("fill", "Fill", kColFill, 0, -1, 0, "Color"),
    HSV("", "Color", 215.0f, 60.0f, 70.0f, -1, 0, NULL),
    NUM("alpha", "Opacity", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    HSV("b_", "Second", 265.0f, 70.0f, 30.0f, RATA_COL_FILL, 6u, "Gradient To"),
    NUM("b_alpha", "Second Opacity", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, RATA_COL_FILL, 6u, NULL),
    NUMW(RATA_FXW_DIAL, "angle", "Direction", "\xC2\xB0", 1, 0, 180.0f, 0.0f, 360.0f, 0.0f, 360.0f, RATA_COL_FILL, 2u, NULL),
    NUM("width", "Width", "px", 0, 1, 1920.0f, 16.0f, 3840.0f, 16.0f, 3840.0f, -1, 0, "Size"),
    NUM("height", "Height", "px", 0, 1, 1080.0f, 16.0f, 3840.0f, 16.0f, 3840.0f, -1, 0, NULL),
};
static const char* const kTxtAlign[] = { "Left", "Center", "Right" };
static const RataFxParamDesc kTxtParams[] = {
    NUM("size", "Size", "px", 0, 1, 96.0f, 8.0f, 400.0f, 4.0f, 1000.0f, -1, 0, "Text"),
    TOG("bold", "Bold", 0, -1, 0, NULL),
    TOG("italic", "Italic", 0, -1, 0, NULL),
    CHO("align", "Align", kTxtAlign, 0, -1, 0, NULL),
    NUM("spacing", "Letter Spacing", "%", 1, 0, 0.0f, -10.0f, 50.0f, -20.0f, 200.0f, -1, 0, NULL),
    NUM("line", "Line Height", "%", 0, 0, 100.0f, 70.0f, 200.0f, 50.0f, 400.0f, -1, 0, NULL),
    NUM("wrap", "Wrap At (0 = never)", "px", 0, 0, 0.0f, 0.0f, 1920.0f, 0.0f, 3840.0f, -1, 0, NULL),
    HSV("", "Text", 0.0f, 0.0f, 100.0f, -1, 0, "Color"),
    NUM("alpha", "Opacity", "%", 0, 0, 100.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, NULL),
    NUM("outline", "Outline", "px", 1, 0, 0.0f, 0.0f, 20.0f, 0.0f, 100.0f, -1, 0, "Outline"),
    HSV("o_", "Outline", 0.0f, 0.0f, 0.0f, RATA_TXT_OUTLINE, 0, NULL),
    NUM("back", "Background Opacity", "%", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, -1, 0, "Background"),
    HSV("b_", "Background", 215.0f, 60.0f, 20.0f, RATA_TXT_BACK, 0, NULL),
    NUM("round", "Round Corners", "px", 0, 0, 0.0f, 0.0f, 100.0f, 0.0f, 1000.0f, RATA_TXT_BACK, 0, NULL),
    NUM("pad", "Margin", "px", 0, 0, 12.0f, 0.0f, 100.0f, 0.0f, 500.0f, -1, 0, NULL),
};
typedef char kChkGen[(NCH(kColParams) == RATA_COL_COUNT && NCH(kTxtParams) == RATA_TXT_COUNT && RATA_TXT_COUNT <= RATA_SRC_V) ? 1 : -1];
static const RataFxDef kColDef = { -1, RATA_COL_COUNT, kColParams, 0, NULL };
static const RataFxDef kTxtDef = { -1, RATA_TXT_COUNT, kTxtParams, 0, NULL };

const RataFxDef* rata_fx_def_source(const wchar_t* dev_id)
{
    if (!dev_id) return NULL;
    if (wcsncmp(dev_id, L"CAM:", 4) == 0) return &kCamDef;
    if (wcsncmp(dev_id, L"COL:", 4) == 0) return &kColDef;
    if (wcsncmp(dev_id, L"TXT:", 4) == 0) return &kTxtDef;
    return NULL;
}

static const RataFxDef kVDefs[] = {
    { RATA_VPROC_HISTOGRAM,   RATA_VHS_COUNT, kVhsParams, 0, NULL },
    { RATA_VPROC_WAVEFORM,    RATA_VWF_COUNT, kVwfParams, 0, NULL },
    { RATA_VPROC_VECTORSCOPE, RATA_VVS_COUNT, kVvsParams, 0, NULL },
    { RATA_VPROC_PALETTE,     RATA_VPL_COUNT, kVplParams, 0, NULL },
    { RATA_VPROC_ATTENTION,   RATA_VAT_COUNT, kVatParams, 0, NULL },
    { RATA_VPROC_ASSIST,      RATA_VAS_COUNT, kVasParams, 0, NULL },
    { RATA_VPROC_COLOR,     RATA_VCC_COUNT, kVccParams, RATA_VCC_C_COUNT, kVccCurves },
    { RATA_VPROC_DETAIL,    RATA_VDT_COUNT, kVdtParams, 0, NULL },
    { RATA_VPROC_KEYER,     RATA_VKY_COUNT, kVkyParams, 0, NULL },
    { RATA_VPROC_STYLIZE,   RATA_VST_COUNT, kVstParams, 0, NULL },
    { RATA_VPROC_TRANSFORM, RATA_VTR_COUNT, kVtrParams, 0, NULL },
};

const RataFxDef* rata_fx_def_video(int vproc_type)
{
    for (int i = 0; i < NCH(kVDefs); ++i) {
        if (kVDefs[i].proc_type == vproc_type) return &kVDefs[i];
    }
    return NULL;
}

const RataFxDef* rata_fx_def_for(bool video, int proc_type)
{
    return video ? rata_fx_def_video(proc_type) : rata_fx_def(proc_type);
}

bool rata_fx_is_fx(int proc_type)
{
    return rata_fx_def(proc_type) != NULL && !rata_aproc_is_analyzer(proc_type);
}

const RataFxDef* rata_fx_def(int proc_type)
{
    for (int i = 0; i < NCH(kDefs); ++i) {
        if (kDefs[i].proc_type == proc_type) return &kDefs[i];
    }
    return NULL;
}

/* ---- Clipping curve ----------------------------------------------------------------------- */

static double satp(double x, double p)
{
    double a = fabs(x);
    if (a < 1e-12) return x;
    return x / pow(1.0 + pow(a, p), 1.0 / p);
}

static float samp_lookup(const float* s, int n, float xn)
{
    if (xn <= 0.0f) return s[0];
    if (xn >= 1.0f) return s[n - 1];
    float u = xn * (float)(n - 1);
    int   i = (int)u;
    if (i >= n - 1) i = n - 2;
    float t = u - (float)i;
    return s[i] + t * (s[i + 1] - s[i]);
}

static float pc(const RataFxSettings* fx, int i, float lo, float hi)
{
    float v = fx->val[i] * 0.01f;
    return v < lo ? lo : (v > hi ? hi : v);
}

void rata_drive_curve_params(const RataFxSettings* fx, RataDriveCurveParams* cp)
{
    cp->knee      = pc(fx, RATA_DRV_KNEE, 0.0f, 1.0f);
    cp->asym      = pc(fx, RATA_DRV_ASYM, -1.0f, 1.0f);
    cp->even      = pc(fx, RATA_DRV_EVEN, 0.0f, 1.0f);
    cp->cross     = pc(fx, RATA_DRV_CROSSOVER, 0.0f, 1.0f);
    cp->fold      = pc(fx, RATA_DRV_FOLD, 0.0f, 1.0f);
    cp->rect      = pc(fx, RATA_DRV_RECTIFY, 0.0f, 1.0f);
    cp->hyst      = pc(fx, RATA_DRV_HYSTERESIS, 0.0f, 1.0f);
    cp->curve_mix = pc(fx, RATA_DRV_CURVE_MIX, 0.0f, 1.0f);
    cp->wave_mix  = pc(fx, RATA_DRV_WAVE_MIX, 0.0f, 1.0f);
}

/* Built from smooth pieces only (no kinks unless the knee asks for them), so the oversampled
   ADAA shaper stays clean:
     crossover : u = x - dz tanh(x / dz)            dead zone with rounded edges
     even      : u += 0.6 e s^2, s = u / (1 + |u|)  bounded second-order term (DC is blocked later)
     clip      : L satp(u / L, p), p = 40^knee      soft (p = 1) to practically hard (p = 40),
                 separate ceilings per side from the asymmetry (100% = half-wave)
     fold      : towards L sin(u / L)               same slope at the origin, folds past the ceiling
     drawn     : towards the transfer curve and the drawn wave (rising / falling branches)
     rectify   : towards |y|                        full-wave, an octave up
     hysteresis: aux gap that opens where the curve is steep and closes in saturation */
double rata_drive_curve_eval(const RataDriveCurveParams* cp, double x,
                             const float* shape, int shape_n, float shape_x0, float shape_x1,
                             const float* wave, int wave_n, double* aux)
{
    double w = 0.0;
    double u = x;
    double dz = 0.35 * (double)cp->cross;
    if (dz > 1e-6) u = x - dz * tanh(x / dz);
    if (cp->even > 0.0f) {
        double s = u / (1.0 + fabs(u));
        u += 0.6 * (double)cp->even * s * s;
    }
    double lp = 1.0, ln = 1.0;
    if (cp->asym > 0.0f) ln = 1.0 - 0.98 * (double)cp->asym;
    else                 lp = 1.0 + 0.98 * (double)cp->asym;
    double L = (u >= 0.0) ? lp : ln;
    double p = pow(40.0, (double)cp->knee);
    double y = L * satp(u / L, p);
    if (cp->fold > 0.0f) y += (double)cp->fold * (L * sin(u / L) - y);

    if (shape && shape_n > 1 && cp->curve_mix > 0.0f) {
        float span = shape_x1 - shape_x0;
        float xn = (span > 1e-6f) ? (float)((x - (double)shape_x0) / (double)span) : 0.5f;
        y += (double)cp->curve_mix * ((double)samp_lookup(shape, shape_n, xn) - y);
    }
    if (wave && wave_n > 1 && cp->wave_mix > 0.0f) {
        double xc = (x < -1.0) ? -1.0 : (x > 1.0 ? 1.0 : x);
        double ph = asin(xc) / (2.0 * M_PI);                        /* -0.25 .. 0.25 */
        double up = (double)samp_lookup(wave, wave_n, (float)(ph < 0.0 ? ph + 1.0 : ph));
        double dn = (double)samp_lookup(wave, wave_n, (float)(0.5 - ph));
        y += (double)cp->wave_mix * (0.5 * (up + dn) - y);
        w += (double)cp->wave_mix * 0.5 * (dn - up);
    }
    if (cp->rect > 0.0f) y += (double)cp->rect * (fabs(y) - y);
    if (cp->hyst > 0.0f) {
        double sy = fabs(y);
        if (sy > 1.0) sy = 1.0;
        w += (double)cp->hyst * 0.15 * (1.0 - sy * sy);
    }
    if (!isfinite(y)) y = 0.0;
    if (aux) *aux = isfinite(w) ? w : 0.0;
    return y;
}

float rata_fx_div_ms(float bpm, int div)
{
    if (bpm < 1.0f) bpm = 1.0f;
    if (div < 0) div = 0;
    if (div >= RATA_FX_DIV_COUNT) div = RATA_FX_DIV_COUNT - 1;
    return kDivBeats[div] * 60000.0f / bpm;
}

void rata_fx_curve_default(RataEqCurve* c, int kind)
{
    memset(c, 0, sizeof(*c));
    c->mix = 1.0f;
    if (kind == RATA_FXC_TRANSFER) {
        c->enabled = true;
        c->x_min = -1.0f; c->x_max = 1.0f;
        c->y_min = -1.0f; c->y_max = 1.0f;
        c->num_pts = 5;
        for (int i = 0; i < 5; ++i) c->pts[i] = (RataEqPoint){ (float)i / 4.0f, -1.0f + 0.5f * (float)i };
    } else if (kind == RATA_FXC_WAVE) {
        c->enabled = true;
        c->x_min = 0.0f;  c->x_max = 360.0f;
        c->y_min = -1.0f; c->y_max = 1.0f;
        c->num_pts = 9;
        for (int i = 0; i < 9; ++i) {
            float xn = (float)i / 8.0f;
            float y = (float)sin(2.0 * M_PI * xn);
            if (fabsf(y) < 1e-6f) y = 0.0f;
            c->pts[i] = (RataEqPoint){ xn, y };
        }
    } else if (kind == RATA_FXC_TONE) {
        c->enabled = true;
        c->x_min = 0.0f; c->x_max = 1.0f;
        c->y_min = 0.0f; c->y_max = 1.0f;
        c->num_pts = 2;
        c->pts[0] = (RataEqPoint){ 0.0f, 0.0f };
        c->pts[1] = (RataEqPoint){ 1.0f, 1.0f };
    } else if (kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA) {
        c->enabled = true;
        c->x_min = 0.0f; c->x_max = (kind == RATA_FXC_HUE) ? 360.0f : 1.0f;
        c->y_min = -100.0f; c->y_max = 100.0f;
        c->num_pts = 2;
        c->pts[0] = (RataEqPoint){ 0.0f, 0.0f };
        c->pts[1] = (RataEqPoint){ 1.0f, 0.0f };
    } else {
        c->enabled = false;
        c->x_min = 20.0f;  c->x_max = 20000.0f;
        c->y_min = -24.0f; c->y_max = 24.0f;
        c->num_pts = 2;
        c->pts[0] = (RataEqPoint){ 0.0f, 0.0f };
        c->pts[1] = (RataEqPoint){ 1.0f, 0.0f };
    }
}

float rata_fx_curve_default_y(const RataEqCurve* c, int kind, float x_norm)
{
    float y = 0.0f;
    if (kind == RATA_FXC_TRANSFER || kind == RATA_FXC_TONE) y = c->x_min + x_norm * (c->x_max - c->x_min);
    else if (kind == RATA_FXC_WAVE) y = (float)sin(2.0 * M_PI * x_norm);
    if (y < c->y_min) y = c->y_min;
    if (y > c->y_max) y = c->y_max;
    return y;
}

bool rata_fx_curve_is_default(const RataEqCurve* c, int kind)
{
    if (!c || c->num_pts < 2) return true;
    for (int k = 0; k < c->num_pts && k < RATA_EQ_MAX_PTS; ++k) {
        if (fabsf(c->pts[k].y_db - rata_fx_curve_default_y(c, kind, c->pts[k].x_norm)) > 1e-4f) return false;
    }
    return true;
}

void rata_fx_init_defaults(RataFxSettings* fx, int proc_type)
{
    rata_fx_init_defaults_def(fx, rata_fx_def(proc_type));
}

void rata_fx_init_defaults_def(RataFxSettings* fx, const RataFxDef* def)
{
    memset(fx, 0, sizeof(*fx));
    if (!def) {
        for (int c = 0; c < RATA_FX_MAX_CURVES; ++c) rata_fx_curve_default(&fx->curve[c], RATA_FXC_EQ);
        return;
    }
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) {
        fx->val[i] = def->params[i].def;
        fx->lo[i]  = def->params[i].lo;
        fx->hi[i]  = def->params[i].hi;
    }
    for (int c = 0; c < RATA_FX_MAX_CURVES; ++c) {
        rata_fx_curve_default(&fx->curve[c], (c < def->n_curves) ? def->curves[c].kind : RATA_FXC_EQ);
    }
}

static bool vis_test(const RataFxSettings* fx, const RataFxDef* def, int vp, uint32_t vm)
{
    if (vp == -1) return true;
    if (vp < 0 || vp >= def->n_params) return false;
    if (def->params[vp].kind == RATA_FXP_NUM) return fx->val[vp] > def->params[vp].hard_lo + 1e-4f;
    int v = (int)lroundf(fx->val[vp]);
    if (v < 0 || v > 31) return false;
    return (vm & (1u << v)) != 0u;
}

bool rata_fx_param_visible(const RataFxSettings* fx, const RataFxDef* def, int i)
{
    if (!fx || !def || i < 0 || i >= def->n_params) return false;
    if (def->params == kEqParams && i >= RATA_EQ_B0 && i < RATA_EQ_OUTPUT) {
        /* The band being edited, and of it only what its type and mode use */
        int b = (i - RATA_EQ_B0) / RATA_EQB_COUNT, p = (i - RATA_EQ_B0) % RATA_EQB_COUNT;
        if (b != (int)lroundf(fx->val[RATA_EQ_EDIT])) return false;
        int t = (int)lroundf(fx->val[RATA_EQ_BAND(b, RATA_EQB_TYPE)]);
        if (p == RATA_EQB_TYPE) return true;
        if (t == RATA_EQT_OFF) return false;
        if (p == RATA_EQB_GAIN)  return rata_eqt_has_gain(t);
        if (p == RATA_EQB_SLOPE) return rata_eqt_has_slope(t);
        if (p == RATA_EQB_DYN)   return rata_eqt_has_gain(t);
        if (p > RATA_EQB_DYN)    return rata_eqt_has_gain(t) && fx->val[RATA_EQ_BAND(b, RATA_EQB_DYN)] >= 0.5f;
        return true;
    }
    if (def->params == kVocParams && (i == RATA_VOC_P_HARMONY || i == RATA_VOC_P_FOLLOW) && fx->val[RATA_VOC_P_PLAYED] >= 0.5f) return false;   /* what is played is what sounds */
    return vis_test(fx, def, def->params[i].vis_p, def->params[i].vis_m);
}

bool rata_fx_curve_visible(const RataFxSettings* fx, const RataFxDef* def, int i)
{
    if (!fx || !def || i < 0 || i >= def->n_curves) return false;
    return vis_test(fx, def, def->curves[i].vis_p, def->curves[i].vis_m);
}

float rata_fx_to_norm(const RataFxParamDesc* d, float v, float lo, float hi)
{
    float t;
    if (d->log && lo > 0.0f && hi > lo && v > 0.0f) t = logf(v / lo) / logf(hi / lo);
    else if (d->log && lo == 0.0f && hi > 0.0f)     t = (v > 0.0f) ? cbrtf(v / hi) : 0.0f;
    else t = (hi - lo > 1e-9f) ? (v - lo) / (hi - lo) : 0.5f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t;
}

float rata_fx_from_norm(const RataFxParamDesc* d, float t, float lo, float hi)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    if (d->log && lo > 0.0f && hi > lo) return lo * expf(t * logf(hi / lo));
    if (d->log && lo == 0.0f && hi > 0.0f) return hi * t * t * t;   /* from zero: fine steps near it */
    return lo + t * (hi - lo);
}

/* Values keep two decimals, or more when the parameter displays more */
static float round_dec(float v, int dec)
{
    double m = (dec > 2) ? pow(10.0, (double)(dec > 6 ? 6 : dec)) : 100.0;
    double r = (v >= 0.0f) ? floor((double)v * m + 0.5) : ceil((double)v * m - 0.5);
    return (r == 0.0) ? 0.0f : (float)(r / m);
}

void rata_fx_set_value(RataFxSettings* fx, const RataFxDef* def, int i, float v)
{
    if (!fx || !def || i < 0 || i >= def->n_params || !isfinite(v)) return;
    const RataFxParamDesc* d = &def->params[i];
    if (d->kind != RATA_FXP_NUM) {
        int n = (d->kind == RATA_FXP_TOGGLE) ? 2 : d->n_choices;
        int iv = (int)lroundf(v);
        if (iv < 0) iv = 0;
        if (iv > n - 1) iv = n - 1;
        fx->val[i] = (float)iv;
        return;
    }
    v = (d->ui == RATA_FXW_STEPS) ? roundf(v) : round_dec(v, d->dec);
    if (v < d->hard_lo) v = d->hard_lo;
    if (v > d->hard_hi) v = d->hard_hi;
    if (v < fx->lo[i]) fx->lo[i] = v;
    if (v > fx->hi[i]) fx->hi[i] = v;
    fx->val[i] = v;
}

void rata_fx_set_bound(RataFxSettings* fx, const RataFxDef* def, int i, int which, float v)
{
    if (!fx || !def || i < 0 || i >= def->n_params || !isfinite(v)) return;
    const RataFxParamDesc* d = &def->params[i];
    if (d->kind != RATA_FXP_NUM) return;
    v = round_dec(v, d->dec);
    if (v < d->hard_lo) v = d->hard_lo;
    if (v > d->hard_hi) v = d->hard_hi;
    float gap = (d->hard_hi - d->hard_lo) * 0.001f;
    if (gap < 0.01f) gap = 0.01f;
    if (which == 0) {
        if (v > fx->hi[i] - gap) v = fx->hi[i] - gap;
        if (d->log && v < 0.0f) v = 0.0f;
        fx->lo[i] = v;
    } else {
        if (v < fx->lo[i] + gap) v = fx->lo[i] + gap;
        fx->hi[i] = v;
    }
    if (fx->val[i] < fx->lo[i]) fx->val[i] = fx->lo[i];
    if (fx->val[i] > fx->hi[i]) fx->val[i] = fx->hi[i];
}

void rata_fx_reset_value(RataFxSettings* fx, const RataFxDef* def, int i)
{
    if (!fx || !def || i < 0 || i >= def->n_params) return;
    rata_fx_set_value(fx, def, i, def->params[i].def);
}

/* A typed unit (or prefix) after the number; the factor to the parameter's own unit. False: not
   one this unit knows. */
static bool unit_factor(const char* unit, const char* t, double* k)
{
    *k = 1.0;
    if (!t[0] || _stricmp(t, unit) == 0) return true;
    bool hz = strcmp(unit, "Hz") == 0, ms = strcmp(unit, "ms") == 0, s = strcmp(unit, "s") == 0;
    if (_stricmp(t, "k") == 0) { *k = 1000.0; return true; }
    if (hz)  { if (_stricmp(t, "khz") == 0) { *k = 1000.0; return true; } return false; }
    if (ms)  {
        if (_stricmp(t, "s") == 0 || _stricmp(t, "sec") == 0) { *k = 1000.0; return true; }
        if (_stricmp(t, "us") == 0) { *k = 0.001; return true; }
        return false;
    }
    if (s)   { if (_stricmp(t, "ms") == 0) { *k = 0.001; return true; } if (_stricmp(t, "sec") == 0) return true;
               if (_stricmp(t, "min") == 0) { *k = 60.0; return true; } return false; }
    if (strcmp(unit, "st") == 0) { if (_stricmp(t, "ct") == 0 || _stricmp(t, "c") == 0) { *k = 0.01; return true; }
                                   if (_stricmp(t, "oct") == 0) { *k = 12.0; return true; } return false; }
    if (strcmp(unit, "oct") == 0) { if (_stricmp(t, "st") == 0) { *k = 1.0 / 12.0; return true; } return false; }
    if (strcmp(unit, "\xC2\xB0") == 0) return _stricmp(t, "deg") == 0;
    if (_stricmp(unit, "kbps") == 0) { if (_stricmp(t, "m") == 0 || _stricmp(t, "mbps") == 0) { *k = 1000.0; return true; } return false; }
    if (_stricmp(t, "x") == 0 || strcmp(t, ":1") == 0) return unit[0] == '\0' || strcmp(unit, ":1") == 0 || strcmp(unit, "x") == 0;
    return false;
}

/* "A4", "c#3", "Bb2": the note's frequency at A4 = 440 Hz, 0 when it is not one */
static double note_hz(const char* t)
{
    static const int kSemi[7] = { 9, 11, 0, 2, 4, 5, 7 };   /* A B C D E F G */
    int c = t[0] & ~0x20;
    if (c < 'A' || c > 'G') return 0.0;
    int n = kSemi[c - 'A'];
    ++t;
    if (*t == '#') { ++n; ++t; } else if (*t == 'b') { --n; ++t; }
    char* end = NULL;
    long oct = strtol(t, &end, 10);
    if (end == t || *end || oct < -1 || oct > 10) return 0.0;
    return 440.0 * pow(2.0, (double)(n - 9 + 12 * (int)(oct - 4)) / 12.0);
}

bool rata_fx_parse_text(const char* unit, const char* text, float* out)
{
    char b[64];
    size_t n = 0;
    if (!unit) unit = "";
    if (!text || !out) return false;
    for (const char* p = text; *p && n + 1 < sizeof(b); ++p) if (*p != ' ') b[n++] = (*p == ',') ? '.' : *p;
    b[n] = '\0';
    if (!b[0]) return false;
    bool db = strcmp(unit, "dB") == 0;
    if (db && (_stricmp(b, "-inf") == 0 || _stricmp(b, "-infdb") == 0)) { *out = -1000.0f; return true; }
    if (strcmp(unit, "Hz") == 0) { double f = note_hz(b); if (f > 0.0) { *out = (float)f; return true; } }
    /* strtod also takes "inf", "nan" and hexadecimal: only plain numbers here */
    const char* q = b + (b[0] == '-' || b[0] == '+');
    if (!((*q >= '0' && *q <= '9') || *q == '.') || (q[0] == '0' && (q[1] | 0x20) == 'x' && q[2])) return false;
    char* end = NULL;
    double v = strtod(b, &end);
    if (end == b) return false;
    if (*end == '/') {   /* a fraction */
        char* e2 = NULL;
        double den = strtod(end + 1, &e2);
        if (e2 == end + 1 || !(fabs(den) > 1e-12)) return false;
        v /= den;
        end = e2;
    }
    double k = 1.0;
    if (db && _stricmp(end, "x") == 0) {   /* times louder */
        if (v <= 0.0) return false;
        v = 20.0 * log10(v);
    } else if (!unit_factor(unit, end, &k)) {
        return false;
    }
    v *= k;
    if (!isfinite((float)v)) return false;
    *out = (float)v;
    return true;
}

void rata_fx_format_value(const RataFxParamDesc* d, float v, wchar_t* out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = L'\0';
    if (!d) return;
    if (d->kind == RATA_FXP_CHOICE) {
        int iv = (int)lroundf(v);
        if (iv < 0) iv = 0;
        if (iv >= d->n_choices) iv = d->n_choices - 1;
        MultiByteToWideChar(CP_UTF8, 0, d->choices[iv], -1, out, cap);
        return;
    }
    if (d->kind == RATA_FXP_TOGGLE) {
        swprintf(out, (size_t)cap, L"%ls", v >= 0.5f ? L"On" : L"Off");
        return;
    }
    const char* u = d->unit ? d->unit : "";
    wchar_t unit[24];
    MultiByteToWideChar(CP_UTF8, 0, u, -1, unit, 24);
    if (strcmp(u, "Hz") == 0 && v >= 1000.0f) {
        swprintf(out, (size_t)cap, L"%.2f kHz", (double)v * 0.001);
    } else if (u[0] == '\0') {
        swprintf(out, (size_t)cap, L"%.*f", (int)d->dec, (double)v);
    } else if (strcmp(u, "\xC2\xB0") == 0) {
        swprintf(out, (size_t)cap, L"%.*f%ls", (int)d->dec, (double)v, unit);
    } else {
        swprintf(out, (size_t)cap, L"%.*f %ls", (int)d->dec, (double)v, unit);
    }
}
