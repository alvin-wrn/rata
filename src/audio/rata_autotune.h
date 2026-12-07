#ifndef RATA_AUTOTUNE_H
#define RATA_AUTOTUNE_H

#include "../common/rata_types.h"
#include "rata_midi.h"
#include <stdint.h>
#include <stdbool.h>

typedef struct RataAutotune RataAutotune;

RataAutotune* rata_autotune_create(uint32_t sample_rate);
void          rata_autotune_destroy(RataAutotune* at);
void          rata_autotune_reset(RataAutotune* at);
void          rata_autotune_set_params(RataAutotune* at, RataAtMode mode, int key,
                                       RataAtScale scale, float strictness, uint16_t note_mask);
void          rata_autotune_set_midi_cfg(RataAutotune* at, float trig_db, float wait_s);
void          rata_autotune_set_midi_seq(RataAutotune* at, const RataMidiSeq* seq);
void          rata_autotune_set_midi_ch(RataAutotune* at, int ch);   /* MIDI file: 1 .. 16, 0 = all but the drums */
void          rata_autotune_process_stereo_ext(RataAutotune* at, float* lr, uint32_t frames, const uint32_t ext_notes[4]);
void          rata_autotune_process_stereo(RataAutotune* at, float* lr, uint32_t frames);
void          rata_autotune_get_status(const RataAutotune* at, bool* out_playing, int* out_target_midi, bool* out_has_file);

/* Utility helpers exposed for tests and UI */
uint16_t       rata_autotune_scale_mask(RataAtScale scale);
float          rata_autotune_quantize_midi(float midi, RataAtMode mode, int key, RataAtScale scale, uint16_t note_mask);
const wchar_t* rata_autotune_mode_name(RataAtMode mode);
const wchar_t* rata_autotune_key_name(int key);
const wchar_t* rata_autotune_scale_name(RataAtScale scale);

#endif /* RATA_AUTOTUNE_H */
