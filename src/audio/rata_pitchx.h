#ifndef RATA_PITCHX_H
#define RATA_PITCHX_H

#include <stdint.h>
#include <stdbool.h>

#define RATA_PITCHX_DELAYS  5
#define RATA_PITCHX_DEFAULT 2

typedef struct RataPitchX RataPitchX;

typedef struct RataPitchXParams {
    float semitones;
    float formant;      /* semitones the formants move by; used when keep is on */
    bool  keep;         /* the formants stay where they are */
    int   delay;        /* 0 .. 4: 64, 128, 256, 512, 1024 samples (twice as many above 50 kHz, four times above 100) */
} RataPitchXParams;

RataPitchX* rata_pitchx_create(uint32_t sample_rate);
void        rata_pitchx_destroy(RataPitchX* p);
void        rata_pitchx_reset(RataPitchX* p);
uint32_t    rata_pitchx_latency(int delay, uint32_t sample_rate);
void        rata_pitchx_process(RataPitchX* p, const RataPitchXParams* q, float* lr, uint32_t frames);   /* stereo, in place */

#endif /* RATA_PITCHX_H */
