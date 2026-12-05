#ifndef RATA_AUDIO_H
#define RATA_AUDIO_H

#include "../common/rata_types.h"

typedef struct RataAudioEngine RataAudioEngine;

/* Starts the real-time WASAPI audio thread reading st (atomic st->seq). */
RataAudioEngine* rata_audio_start(RataAppState* st);

/* Reads the live internal engine sample rate (e.g. 44100, 48000, 88200, 96000). */
uint32_t rata_audio_get_sr(RataAudioEngine* eng);

/* Creates the heavy instances an Audio Processor node needs (pitch shifters, Auto-Tune,
   tuner, MIDI file) outside the audio thread; call after adding a node or changing its MIDI file. */
void rata_audio_prepare_node(RataAudioEngine* eng, int node_idx);

/* Signals engine that routing, mutes, DSP params, devices, buffer, or mode changed. */
void rata_audio_sync(RataAudioEngine* eng);

/* Reads the latest detected pitch for node_idx when its tuner is ON. Returns true if a pitch is locked. */
bool rata_audio_get_node_tuner(RataAudioEngine* eng, int node_idx, int* out_midi, float* out_cents, float* out_hz);

/* Reads live Auto-Tune status (playing MIDI File, active target MIDI note -1..127, MIDI file loaded). */
bool rata_audio_get_node_autotune_status(RataAudioEngine* eng, int node_idx, bool* out_playing, int* out_target_midi, bool* out_has_file);

/* Updates live QWERTY Keyboard Auto-Tune note state (lock-free, 0..127). */
void rata_audio_set_kbd_note(RataAudioEngine* eng, int node_idx, int midi_note, bool down);
void rata_audio_clear_kbd_notes(RataAudioEngine* eng);

/* Reads the latest compressor and limiter gain reduction (<= 0.0 dB) for node_idx. */
void rata_audio_get_node_dynamics(RataAudioEngine* eng, int node_idx, float* out_comp_gr_db, float* out_lim_gr_db);
/* Compressor / Limiter detector level (dB) of the last block */
void rata_audio_get_node_dyn_level(RataAudioEngine* eng, int node_idx, float* out_in_db);

/* Stops the audio thread and releases all WASAPI streams cleanly. */
void rata_audio_stop(RataAudioEngine* eng);

#endif
