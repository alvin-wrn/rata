#ifndef RATA_PITCH_H
#define RATA_PITCH_H

#include <stdint.h>
#include <stdbool.h>

typedef struct RataPitch RataPitch;

RataPitch* rata_pitch_create(uint32_t sample_rate);
void       rata_pitch_destroy(RataPitch* p);
void       rata_pitch_reset(RataPitch* p);
void       rata_pitch_set_params(RataPitch* p, float semitones, bool snap_semitone);
void       rata_pitch_process(RataPitch* p, const float* in, float* out, uint32_t frames);

#endif /* RATA_PITCH_H */
