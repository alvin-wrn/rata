#ifndef RATA_AUDIO_H
#define RATA_AUDIO_H

#include "../common/rata_types.h"
#include "rata_notesrc.h"

typedef struct RataAudioEngine RataAudioEngine;

/* Starts the engine on a copy of st's audio nodes, wires and buses. Call it (and sync) from the
   thread that owns st and runs a message loop: once a second a timer there takes another copy,
   so a change nobody announced is heard as well. No other thread ever reads st. */
RataAudioEngine* rata_audio_start(RataAppState* st);

/* Reads the live internal engine sample rate (e.g. 44100, 48000, 88200, 96000). */
uint32_t rata_audio_get_sr(RataAudioEngine* eng);

/* The nodes the user has in hand (selected, or open in the inspector): what RATA works out once for
   several, or not at all because nobody hears it, works for itself there */
void rata_audio_focus(RataAudioEngine* eng, const bool* sel, int open_node);

/* Tells the engine that routing, mutes, DSP params, devices, buffer, or mode changed, once after all
   of it. Copies the audio nodes and returns; devices are opened and what a processor needs is
   created by the engine's own threads. */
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

/* The same for each channel of a Bus */
void rata_audio_bus_levels(RataAudioEngine* eng, int node_idx, bool to_app, float* out_peak, int channels);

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
    bool     raw;                /* Input / Output, shared: without the effects of Windows and of the driver */
    bool     is_float;
    bool     downmix;            /* loopback: every channel folded into stereo */
    uint32_t sample_rate, bits, channels;
    uint32_t ch_left, ch_right;  /* device channels used, from 1 */
    float    latency_ms;         /* buffers, conversion and what Windows tells about the device */
    float    drift_ppm;          /* device clock against the engine's */
    uint32_t underruns;          /* Input / Output: gaps heard because a side was late */
    uint32_t overruns;           /* Input / Output: audio dropped */
} RataAudioStreamInfo;
/* Shared workspace: someone this computer does not want to hear. node: their Group Voice */
void rata_audio_voice_off(RataAudioEngine* eng, int node, bool off);
bool rata_audio_voice_is_off(RataAudioEngine* eng, int node);
void rata_audio_node_stream(RataAudioEngine* eng, int node_idx, RataAudioStreamInfo* out);

/* A program that runs the ASIO driver of a bus */
typedef struct RataAudioBusApp {
    char     prog[68];           /* its file */
    uint32_t sr, block;
    uint32_t channels;           /* it sends */
    uint32_t dropouts;           /* gaps in what it sends, since it started */
    uint32_t late;               /* blocks it took too long for */
} RataAudioBusApp;

typedef struct RataAudioBusInfo {
    int             n_apps;
    RataAudioBusApp app[16];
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

/* Analyzer taps: the last RATA_AUDIO_TAP_FRAMES stereo frames that reached each node that is looked at.
   All of them count with one clock: a position is the same moment of the engine in every tap. What a tap
   holds at a position happened `age` frames before (latency of the source and of the processors on the
   way), so the same sound is found at position + age in each of them. UI thread only. */
#define RATA_AUDIO_TAP_FRAMES 262144u   /* power of two: ~5.4 s at 48 kHz */
/* Opens the tap of a node, or keeps it open; ref: what reaches its Sidechain pin too. A new one is silent before now. */
bool     rata_audio_tap_ask(RataAudioEngine* eng, int node_idx, bool ref);
/* Once per paint: closes the taps nobody has asked for in 3 seconds */
void     rata_audio_tap_tidy(RataAudioEngine* eng);
/* The position after the newest complete frame (wraps) */
uint32_t rata_audio_tap_clock(RataAudioEngine* eng);
uint32_t rata_audio_tap_age(RataAudioEngine* eng, int node_idx);
/* Copies `frames` frames (interleaved L R) from pos on. False (and silence): no tap, or nothing is wired to that pin. */
bool     rata_audio_tap_copy(RataAudioEngine* eng, int node_idx, bool ref, float* dst, uint32_t pos, uint32_t frames);
/* The Loudness node's meter (filled by the audio thread; read only), NULL if none */
struct RataLoudMeter;
const struct RataLoudMeter* rata_audio_node_loudness(RataAudioEngine* eng, int node_idx);
void     rata_audio_loudness_reset(RataAudioEngine* eng, int node_idx);

/* Reads the latest detected pitch for node_idx when its tuner is ON. Returns true if a pitch is locked. */
bool rata_audio_get_node_tuner(RataAudioEngine* eng, int node_idx, int* out_midi, float* out_cents, float* out_hz);

/* What an Auto-Tune or Vocoder hears and plays now */
void rata_audio_get_node_notes(RataAudioEngine* eng, int node_idx, RataNoteStatus* out);

/* Updates live QWERTY Keyboard note state (Auto-Tune, Vocoder) (lock-free, 0..127). */
void rata_audio_set_kbd_note(RataAudioEngine* eng, int node_idx, int midi_note, bool down);
void rata_audio_clear_kbd_notes(RataAudioEngine* eng);

/* Reads the latest compressor and limiter gain reduction (<= 0.0 dB) for node_idx. */
void rata_audio_get_node_dynamics(RataAudioEngine* eng, int node_idx, float* out_comp_gr_db, float* out_lim_gr_db);
/* Compressor / Limiter detector level (dB) of the last block */
void rata_audio_get_node_dyn_level(RataAudioEngine* eng, int node_idx, float* out_in_db);

/* Stops the engine's threads and releases all WASAPI streams cleanly. */
void rata_audio_stop(RataAudioEngine* eng);

#endif
