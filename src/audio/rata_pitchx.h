#ifndef RATA_PITCHX_H
#define RATA_PITCHX_H

#include <stdint.h>
#include <stdbool.h>

#define RATA_PITCHX_MIN_MS (32.0f / 48.0f)
#define RATA_PITCHX_MAX_MS (1024.0f / 48.0f)

typedef struct RataPitchX RataPitchX;

typedef struct RataPitchXParams {
    float semitones;
    float formant;      /* semitones the formants move by; used when keep is on */
    bool  keep;         /* the formants stay where they are */
    float delay_ms;     /* RATA_PITCHX_MIN_MS .. MAX_MS, any: the longer, the cleaner */
} RataPitchXParams;

RataPitchX* rata_pitchx_create(uint32_t sample_rate);
void        rata_pitchx_destroy(RataPitchX* p);
void        rata_pitchx_reset(RataPitchX* p);
uint32_t    rata_pitchx_latency(float delay_ms, uint32_t sample_rate);      /* samples: the nearest it can do, within 0.1 ms */
void        rata_pitchx_process(RataPitchX* p, const RataPitchXParams* q, float* lr, uint32_t frames);   /* stereo, in place */

#endif /* RATA_PITCHX_H */
