#ifndef RATA_TONALITY_H
#define RATA_TONALITY_H

/* Key / scale detection, free of UI and OS calls: a power spectrum goes in, the pitch classes of
   its fundamentals come out, and an average of those is matched against scale profiles.
   Pitch classes are in quarter-tone units: 0 = C, 2 = C#/Db, 7 = E half-flat ... 23. */

#include <stdbool.h>
#include <wchar.h>

#define RATA_TON_PC 24

typedef struct RataTonFrame {
    float chroma[RATA_TON_PC];   /* strength of each pitch class; sums to 1 (all 0: no pitch) */
    float tonal;                 /* 0..1: share of the spectrum's level that stands out as peaks */
} RataTonFrame;

typedef struct RataTonKey {
    int   tonic;                 /* quarter-tone units, 0..23 */
    int   scale;
    float match;                 /* correlation with the scale's profile, -1..1 (not a probability) */
    float score;                 /* match plus the bias for everyday scales: what ranks */
} RataTonKey;

/* pw: power per bin 0..bins-1 of a Hann-windowed FFT, scaled so a full-scale sine reads 1;
   df: Hz per bin; ref: A4 in Hz. micro: listen on the quarter-tone grid, otherwise on the
   semitones (odd classes stay 0). Returns false, with an empty frame, when nothing has pitch. */
bool rata_ton_analyze(const float* pw, int bins, float df, float ref, bool micro, RataTonFrame* out);

/* The two best keys for a chroma. micro adds the maqamat, on all 24 tonics. */
void rata_ton_detect(const float* chroma, bool micro, RataTonKey* best, RataTonKey* second);

const wchar_t* rata_ton_scale_name(int scale);
/* Pitch class of degree 0..6 of a key */
int            rata_ton_degree(int tonic, int scale, int degree);
/* Its name: seven notes on seven letters, double and quarter-tone accidentals included */
void           rata_ton_spell(int tonic, int scale, int degree, wchar_t* out, int cap);
/* Name of a pitch class outside any key */
const wchar_t* rata_ton_pc_name(int pc);

#endif
