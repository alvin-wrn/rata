#ifndef RATA_VOICE_H
#define RATA_VOICE_H

/* What is being sung or played, followed as it sounds: the pitch of a voice (or of any sound with
   one pitch) also under noise, drums or other instruments, and, when several notes sound
   together, how far the whole chord is from a set of notes. Used by Auto-Tune and Vocoder. */

#include <stdbool.h>
#include <stdint.h>

typedef struct RataVoice RataVoice;

RataVoice* rata_voice_create(uint32_t sr);
void       rata_voice_destroy(RataVoice* v);
void       rata_voice_reset(RataVoice* v);
void       rata_voice_range(RataVoice* v, float lo_hz, float hi_hz);

/* Samples from one measurement to the next. feed() takes at most those left until the next one
   and returns true when it has just been made. */
uint32_t   rata_voice_hop(const RataVoice* v);
uint32_t   rata_voice_left(const RataVoice* v);
bool       rata_voice_feed(RataVoice* v, const float* mono, uint32_t n);

typedef struct RataVoiceInfo {
    bool  voiced;          /* there is one clear pitch */
    bool  sure_noise;      /* clearly without pitch (an s, a drum), not just a doubt */
    float period;          /* samples, at the rate of the input */
    float lag;             /* samples between the middle of what was measured and now */
    float conf;            /* 0..1: how much one period resembles the one before */
    float level;           /* RMS of the last milliseconds */
} RataVoiceInfo;
void       rata_voice_info(const RataVoice* v, RataVoiceInfo* o);

/* Distance at which the last piece of sound resembles itself most, within lo..hi samples;
   *like receives how much (-1..1) */
float      rata_voice_repeat(const RataVoice* v, float lo, float hi, float* like);

/* Several notes at once: shift in semitones, the smallest that puts them on the allowed notes
   (12-bit mask from C; ref: A4 in Hz), within span semitones each way. *sure: 0..1. */
float      rata_voice_chord(RataVoice* v, uint32_t mask, float ref, float span, float* sure);

#endif
