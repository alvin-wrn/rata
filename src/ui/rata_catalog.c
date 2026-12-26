#include "ui/rata_catalog.h"
#include "common/rata_node.h"

static const int kAudioProc[] = {
    RATA_APROC_GATE, RATA_APROC_COMPRESSOR, RATA_APROC_LIMITER, RATA_APROC_TRANSIENT,
    RATA_APROC_NORMALIZE, RATA_APROC_GAIN, RATA_APROC_DENOISE, RATA_APROC_HUM,
    RATA_APROC_EQ, RATA_APROC_FILTER, RATA_APROC_MIC,
    RATA_APROC_OVERDRIVE, RATA_APROC_DISTORTION, RATA_APROC_FUZZ,
    RATA_APROC_MODULATION, RATA_APROC_DELAY, RATA_APROC_REVERB,
    RATA_APROC_AUTOTUNE, RATA_APROC_PITCH, RATA_APROC_VOCODER, RATA_APROC_VIBRATO
};
static const int kAudioAna[] = {
    RATA_APROC_DIAGNOSIS, RATA_APROC_MATCH, RATA_APROC_WAVEFORM, RATA_APROC_SPECTRUM, RATA_APROC_STEREO, RATA_APROC_LOUDNESS, RATA_APROC_TONALITY, RATA_APROC_TUNER
};
static const int kVideoProc[] = {
    RATA_VPROC_HSL, RATA_VPROC_CURVE, RATA_VPROC_COLOR,
    RATA_VPROC_DETAIL, RATA_VPROC_STYLIZE,
    RATA_VPROC_KEYER,
    RATA_VPROC_TRANSFORM
};
static const int kVideoAna[] = {
    RATA_VPROC_ASSIST, RATA_VPROC_HISTOGRAM, RATA_VPROC_WAVEFORM, RATA_VPROC_VECTORSCOPE, RATA_VPROC_PALETTE, RATA_VPROC_ATTENTION
};

#define N_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))
typedef char kChkCat[(N_OF(kAudioProc) + N_OF(kAudioAna) == RATA_APROC_COUNT - 1 &&   /* all but RATA_APROC_PITCH_OLD */
                      N_OF(kVideoProc) + N_OF(kVideoAna) == RATA_VPROC_COUNT) ? 1 : -1];

int rata_catalog_list(RataNodeKind kind, bool analyzers, int* out, int cap) {
    const int* src;
    int n;
    if (kind == RATA_NODE_AUDIO_PROC) { src = analyzers ? kAudioAna : kAudioProc; n = analyzers ? N_OF(kAudioAna) : N_OF(kAudioProc); }
    else if (kind == RATA_NODE_VIDEO_PROC) { src = analyzers ? kVideoAna : kVideoProc; n = analyzers ? N_OF(kVideoAna) : N_OF(kVideoProc); }
    else return 0;
    int k = 0;
    for (; k < n && k < cap; ++k) out[k] = src[k];
    return k;
}

int rata_catalog_family_id(RataNodeKind kind, int t) {
    if (kind == RATA_NODE_AUDIO_PROC) {
        switch (t) {
        case RATA_APROC_GATE:
        case RATA_APROC_COMPRESSOR: case RATA_APROC_LIMITER: case RATA_APROC_TRANSIENT: return 1;
        case RATA_APROC_NORMALIZE:  case RATA_APROC_GAIN: case RATA_APROC_DENOISE: case RATA_APROC_HUM: return 2;
        case RATA_APROC_EQ:         case RATA_APROC_FILTER: case RATA_APROC_MIC:        return 3;
        case RATA_APROC_OVERDRIVE:  case RATA_APROC_DISTORTION: case RATA_APROC_FUZZ:   return 4;
        case RATA_APROC_MODULATION: case RATA_APROC_DELAY: case RATA_APROC_REVERB:      return 5;
        case RATA_APROC_AUTOTUNE:   case RATA_APROC_PITCH:
        case RATA_APROC_VOCODER:    case RATA_APROC_VIBRATO:                            return 6;
        case RATA_APROC_TUNER:                                                          return 11;
        default:                                                                        return 10;   /* scopes and meters */
        }
    }
    switch (t) {
    case RATA_VPROC_HSL: case RATA_VPROC_CURVE: case RATA_VPROC_COLOR: return 1;
    case RATA_VPROC_DETAIL: case RATA_VPROC_STYLIZE:                   return 2;
    case RATA_VPROC_KEYER:                                             return 3;
    case RATA_VPROC_TRANSFORM:                                         return 4;
    default:                                                           return 10;
    }
}

const wchar_t* rata_catalog_family(RataNodeKind kind, int t) {
    if (kind == RATA_NODE_AUDIO_PROC) {
        switch (t) {
        case RATA_APROC_GATE:
        case RATA_APROC_COMPRESSOR: case RATA_APROC_LIMITER: case RATA_APROC_TRANSIENT: return L"Dynamics";
        case RATA_APROC_NORMALIZE:  case RATA_APROC_GAIN:                               return L"Level";
        case RATA_APROC_EQ:         case RATA_APROC_FILTER: case RATA_APROC_MIC:        return L"Tone";
        case RATA_APROC_DENOISE: case RATA_APROC_HUM:                                    return L"Cleanup";
        case RATA_APROC_MODULATION:                                                      return L"Motion";
        case RATA_APROC_OVERDRIVE:  case RATA_APROC_DISTORTION: case RATA_APROC_FUZZ:   return L"Drive";
        case RATA_APROC_DELAY:                                                           return L"Time";
        case RATA_APROC_REVERB:                                                          return L"Space";
        case RATA_APROC_WAVEFORM:                                                        return L"Scope";
        case RATA_APROC_SPECTRUM:                                                        return L"FFT";
        case RATA_APROC_STEREO:                                                          return L"Phase";
        case RATA_APROC_LOUDNESS:                                                        return L"LUFS";
        case RATA_APROC_TONALITY:                                                        return L"Key";
        case RATA_APROC_DIAGNOSIS:                                                       return L"Repair";
        case RATA_APROC_MATCH:                                                           return L"Tone";
        default:                                                                         return L"Pitch";
        }
    }
    switch (t) {
    case RATA_VPROC_HSL:         return L"Color";
    case RATA_VPROC_CURVE:       return L"Tone";
    case RATA_VPROC_COLOR:       return L"Grading";
    case RATA_VPROC_DETAIL:      return L"Detail";
    case RATA_VPROC_KEYER:       return L"Key";
    case RATA_VPROC_STYLIZE:     return L"Look";
    case RATA_VPROC_HISTOGRAM:   return L"Levels";
    case RATA_VPROC_WAVEFORM:    return L"Scope";
    case RATA_VPROC_VECTORSCOPE: return L"Chroma";
    case RATA_VPROC_PALETTE:     return L"Harmony";
    case RATA_VPROC_ATTENTION:   return L"Gaze";
    case RATA_VPROC_ASSIST:      return L"Assist";
    default:                     return L"Geometry";
    }
}

RataIconId rata_catalog_icon(RataNodeKind kind, int t) {
    if (kind == RATA_NODE_AUDIO_PROC) {
        switch (t) {
        case RATA_APROC_WAVEFORM: return RATA_ICON_AN_WAVE;
        case RATA_APROC_SPECTRUM: return RATA_ICON_AN_SPECTRUM;
        case RATA_APROC_STEREO:   return RATA_ICON_AN_STEREO;
        case RATA_APROC_LOUDNESS: return RATA_ICON_AN_LOUDNESS;
        case RATA_APROC_TONALITY: return RATA_ICON_AN_TONALITY;
        case RATA_APROC_DIAGNOSIS: return RATA_ICON_AN_DIAGNOSIS;
        case RATA_APROC_MATCH:    return RATA_ICON_AN_MATCH;
        case RATA_APROC_TUNER:    return RATA_ICON_AN_TUNER;
        default:                  return RATA_ICON_SLIDERS;
        }
    }
    if (kind == RATA_NODE_VIDEO_PROC) {
        switch (t) {
        case RATA_VPROC_HISTOGRAM:   return RATA_ICON_AN_HISTOGRAM;
        case RATA_VPROC_WAVEFORM:    return RATA_ICON_AN_SCOPE;
        case RATA_VPROC_VECTORSCOPE: return RATA_ICON_AN_VECTOR;
        case RATA_VPROC_PALETTE:     return RATA_ICON_AN_PALETTE;
        case RATA_VPROC_ATTENTION:   return RATA_ICON_AN_ATTENTION;
        case RATA_VPROC_ASSIST:      return RATA_ICON_SCREEN;
        default:                     return RATA_ICON_SLIDERS;
        }
    }
    return RATA_ICON_SLIDERS;
}
