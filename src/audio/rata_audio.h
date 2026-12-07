#ifndef RATA_AUDIO_H
#define RATA_AUDIO_H

#include "../common/rata_types.h"

typedef struct RataAudioEngine RataAudioEngine;

/* Starts the engine on a copy of st's audio nodes, wires and buses. Call it (and sync) from the
   thread that owns st and runs a message loop: once a second a timer there takes another copy,
   so a change nobody announced is heard as well. No other thread ever reads st. */
RataAudioEngine* rata_audio_start(RataAppState* st);

/* Reads the live internal engine sample rate (e.g. 44100, 48000, 88200, 96000). */
uint32_t rata_audio_get_sr(RataAudioEngine* eng);

/* Same as rata_audio_sync: what an Audio Processor node needs (pitch shifters, Auto-Tune, tuner,
   MIDI file) is created by the engine's own threads. */
void rata_audio_prepare_node(RataAudioEngine* eng, int node_idx);

/* Tells the engine that routing, mutes, DSP params, devices, buffer, or mode changed. Cheap:
   copies the audio nodes and returns; devices are opened and instances created elsewhere. */
void rata_audio_sync(RataAudioEngine* eng);

/* Sound reaches every Audio Encoder this long after it happened, whatever it comes from and the
   processors it goes through. Nobody listens there, so the time is spent on waiting for packets
   Windows delivers late. When a source and its processors need more, all the encoders wait for it.
   The export is told the time with every block and takes it off again. */
#define RATA_AUDIO_REC_MS 120

/* ---- meters and status (any thread, any number of readers) ---- */

/* Peak of what leaves a node (linear, falls 20 dB in 0.6 s) and the blocks that reached full
   scale since the engine started. A Bus has two sides: to_app false = what its app sends back,
   true = what it receives. False when the node plays no part in the engine. */
bool rata_audio_node_level(RataAudioEngine* eng, int node_idx, bool to_app, float out_peak[2], uint32_t* out_clips);

typedef enum RataStreamState {
    RATA_STREAM_NONE      = 0,   /* the node has no device stream */
    RATA_STREAM_OPENING   = 1,
    RATA_STREAM_RUNNING   = 2,
    RATA_STREAM_NO_DEVICE = 3,   /* not connected or refused; tried again every second */
    RATA_STREAM_IN_USE    = 4,   /* another program has it in exclusive mode */
    RATA_STREAM_DENIED    = 5,   /* Windows privacy settings */
    RATA_STREAM_NO_APP    = 6    /* App node: that program is not running */
} RataStreamState;

typedef struct RataAudioStreamInfo {
    int      state;              /* RataStreamState; the rest only while RUNNING */
    bool     exclusive;
    bool     excl_refused;       /* Exclusive was asked for, the device plays shared */
    bool     is_float;
    bool     downmix;            /* loopback: every channel folded into stereo */
    uint32_t sample_rate, bits, channels;
    uint32_t ch_left, ch_right;  /* device channels used, from 1 */
    float    latency_ms;         /* buffers, conversion and what Windows tells about the device */
    float    drift_ppm;          /* device clock against the engine's */
    uint32_t underruns;          /* Input / Output: gaps heard because a side was late */
    uint32_t overruns;           /* Input / Output: audio dropped */
} RataAudioStreamInfo;
void rata_audio_node_stream(RataAudioEngine* eng, int node_idx, RataAudioStreamInfo* out);

typedef struct RataAudioBusInfo {
    bool     app_active;         /* an ASIO program is running on this bus */
    uint32_t app_sr;             /* its rate */
    uint32_t app_block;          /* its buffer */
    uint32_t dropouts;           /* gaps in what it sends, since the engine started */
} RataAudioBusInfo;
void rata_audio_bus_info(RataAudioEngine* eng, uint32_t bus_id, RataAudioBusInfo* out);

typedef struct RataAudioEngineInfo {
    uint32_t sample_rate, block;
    float    load;               /* average work per block / time of a block */
    float    load_peak;          /* worst block of the last seconds */
    uint32_t overloads;          /* blocks that took longer than they last */
    uint32_t stalls;             /* times Windows did not run the engine for over 40 ms */
} RataAudioEngineInfo;
void rata_audio_engine_info(RataAudioEngine* eng, RataAudioEngineInfo* out);

/* Analyzer tap: what reaches node_idx (an analyzer on screen) is kept in a ring of the last
   RATA_AUDIO_TAP_FRAMES stereo frames; -1 stops it. One node at a time. */
#define RATA_AUDIO_TAP_FRAMES 262144u   /* power of two: ~5.4 s at 48 kHz */
void     rata_audio_tap_set(RataAudioEngine* eng, int node_idx);
/* Copies the newest `frames` frames (interleaved L R) into dst (may be NULL) and returns the
   tap's write position: frames counted since it started (wraps). out_sr: the engine rate. */
uint32_t rata_audio_tap_read(RataAudioEngine* eng, float* dst, uint32_t frames, uint32_t* out_sr);
/* What reached the Sidechain pin of the same node in the same frames; false: nothing is wired there */
bool     rata_audio_tap_ref(RataAudioEngine* eng, float* dst, uint32_t pos, uint32_t frames);
/* Reads the tap in order from *pos (a write position from an earlier call), at most
   max_frames, and advances *pos past what was read. When *pos fell behind the ring, the frames
   that were overwritten are skipped and counted in *out_lost. Returns the frames read. */
uint32_t rata_audio_tap_read_from(RataAudioEngine* eng, float* dst, uint32_t* pos, uint32_t max_frames,
                                  uint32_t* out_sr, uint32_t* out_lost);
/* The Loudness node's meter (filled by the audio thread; read only), NULL if none */
struct RataLoudMeter;
const struct RataLoudMeter* rata_audio_node_loudness(RataAudioEngine* eng, int node_idx);
void     rata_audio_loudness_reset(RataAudioEngine* eng, int node_idx);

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

/* Stops the engine's threads and releases all WASAPI streams cleanly. */
void rata_audio_stop(RataAudioEngine* eng);

#endif
