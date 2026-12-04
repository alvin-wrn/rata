#ifndef RATA_AUDIO_H
#define RATA_AUDIO_H

#include "../common/rata_types.h"

typedef struct RataAudioEngine RataAudioEngine;

/* Starts the real-time WASAPI audio thread reading st (atomic st->seq). */
RataAudioEngine* rata_audio_start(RataAppState* st);

/* Reads the live internal engine sample rate (e.g. 44100, 48000, 88200, 96000). */
uint32_t rata_audio_get_sr(RataAudioEngine* eng);

/* Prepares DSP engine instances (Auto-Tune, Pitch, Tuner) before enabling them in the audio thread. */
void rata_audio_prepare_node(RataAudioEngine* eng, int node_idx, bool need_at, bool need_pitch, bool need_tuner);

/* Signals engine that routing, mutes, DSP params, devices, buffer, or mode changed. */
void rata_audio_sync(RataAudioEngine* eng);

/* Reads the latest detected pitch for node_idx when its tuner is ON. Returns true if a pitch is locked. */
bool rata_audio_get_node_tuner(RataAudioEngine* eng, int node_idx, int* out_midi, float* out_cents, float* out_hz);

/* Reads the latest compressor and limiter gain reduction (<= 0.0 dB) for node_idx. */
void rata_audio_get_node_dynamics(RataAudioEngine* eng, int node_idx, float* out_comp_gr_db, float* out_lim_gr_db);

/* Stops the audio thread and releases all WASAPI streams cleanly. */
void rata_audio_stop(RataAudioEngine* eng);

#endif
