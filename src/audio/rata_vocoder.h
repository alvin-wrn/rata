#ifndef RATA_VOCODER_H
#define RATA_VOCODER_H

/* Vocoder: an instrument speaks with the mouth of a voice. The voice is measured band by band and
   the bands of the instrument are given the same strength. The instrument is inside (it plays the
   notes it is given, or the note nearest to the voice) or is what arrives at the Sidechain. */

#include <stdbool.h>
#include <stdint.h>

#define RATA_VOCODER_BANDS 48       /* at most */
#define RATA_VOCODER_MIN_MS 2.5f
#define RATA_VOCODER_MAX_MS 8.5f

typedef enum RataVocCarrier { RATA_VOC_SAW = 0, RATA_VOC_SQUARE, RATA_VOC_STRINGS, RATA_VOC_NOISE, RATA_VOC_SIDECHAIN } RataVocCarrier;
typedef enum RataVocHarmony { RATA_VOC_ONE = 0, RATA_VOC_OCTAVE, RATA_VOC_FIFTH, RATA_VOC_TRIAD, RATA_VOC_SEVENTH } RataVocHarmony;

typedef struct RataVocoderParams {
    uint32_t notes[4];      /* 128 bits, by MIDI note */
    bool     played;        /* those notes sound, all together; otherwise the nearest one to the voice */
    int      harmony;       /* RataVocHarmony: what is added to it, within the allowed notes */
    int      carrier;       /* RataVocCarrier */
    int      octave;        /* -3 .. 3 */
    float    spread;        /* 0..1: Strings, how far apart they are */
    float    follow;        /* 0..1: how much of the movement of the voice stays (not when played) */
    float    glide_ms;
    int      bands;         /* 8 .. RATA_VOCODER_BANDS */
    float    formant;       /* semitones */
    float    attack_ms, release_ms;
    float    consonants;    /* 0..1 */
    float    clean;         /* 0..1: steady noise behind the voice */
    float    even;          /* 0..1: Sidechain, its own colour goes */
    float    ref;           /* A4, Hz */
    float    lo_hz, hi_hz;  /* where the voice is looked for */
    float    gain;          /* linear */
    float    delay_ms;      /* how long the mouth of the instrument may take to follow the voice */
} RataVocoderParams;

typedef struct RataVocoderStatus {
    float in;               /* MIDI note of the voice, 0 = none */
    int   note;             /* the one that sounds (the lowest of several), -1 = none */
    int   count;            /* how many */
} RataVocoderStatus;

typedef struct RataVocoder RataVocoder;

RataVocoder* rata_vocoder_create(uint32_t sample_rate);
void         rata_vocoder_destroy(RataVocoder* vc);
void         rata_vocoder_reset(RataVocoder* vc);
/* side: interleaved stereo, the instrument of RATA_VOC_SIDECHAIN (NULL = silence) */
void         rata_vocoder_process(RataVocoder* vc, const RataVocoderParams* q, float* lr, const float* side, uint32_t frames);
uint32_t     rata_vocoder_latency(float delay_ms, uint32_t sample_rate);
void         rata_vocoder_status(const RataVocoder* vc, RataVocoderStatus* o);

#endif /* RATA_VOCODER_H */
