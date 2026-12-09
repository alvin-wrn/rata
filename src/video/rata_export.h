#ifndef RATA_EXPORT_H
#define RATA_EXPORT_H

/* Export nodes: Record starts every encoder wired into the node and writes the files.
   Split  : one file per encoder (video-only .mp4 or .avi, audio .m4a/.mp3/.flac/.wav).
   Single : one file with the (only) video encoder and all audio encoders, mixed and / or as
            tracks of their own (exp_tracks): .mp4 with AAC for H.264 / HEVC, .avi with PCM for
            Motion JPEG / uncompressed.
   Both   : the split files and the single file.
   An Image Encoder is a file of its own in every mode: the picture of the moment it starts. With
   nothing else wired in, the node is done by itself once the images are written.
   Every container but MP3 is our own writer (src/media); all of them leave a playable file
   after a crash or a full disk. A long recording can be cut into several files by time or
   size, without losing a frame in between, and paused. */

#include "common/rata_types.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct RataExportStatus {
    bool     recording;
    bool     finishing;          /* Stopped, files still being finalized */
    bool     paused;
    bool     has_error;
    uint64_t elapsed_ms;
    int      num_files;
    int      gpu_encoders;       /* Video Encoders composing on the GPU / on the CPU */
    int      cpu_encoders;
    bool     av_valid;           /* Video and audio present and measured */
    int      av_offset_us;       /* Largest absolute A/V offset of the audio tracks (+ = audio late) */
    int      av_start_us;        /* Offset found on the first audio block, before aligning */
    uint64_t dropped_frames;     /* Video frames the encoders or the disk were too slow for */
    uint32_t lost_audio_ms;      /* Audio replaced by silence for the same reason */
    uint64_t bytes_written;
    uint32_t remain_s;           /* Until a drive is full at the rate so far, UINT32_MAX = unknown */
    char     enc_text[160];      /* Video encoder in use and the settings it applied */
    char     status_text[160];
} RataExportStatus;

void rata_export_init_all(void);
/* Stops every recording and waits for the files, 15 s at most; may be called again, and from
   WM_ENDSESSION */
void rata_export_shutdown_all(void);

/* Gives every encoder wired into the Export node a file section (free slots are reused,
   sections of disconnected encoders are released). Returns true when the node changed. */
bool rata_export_sync_sections(RataAppState* st, int export_node);

/* Checks the node can record: encoders connected, required names filled in, at most one
   video encoder in Single/Both. On failure writes a short reason to msg. */
bool rata_export_check(const RataAppState* st, int export_node, char* msg, size_t msg_cap);

/* Only Image Encoders are wired into it */
bool rata_export_only_images(const RataAppState* st, int export_node);

bool rata_export_start(int export_node, const RataAppState* st, char* msg, size_t msg_cap);
void rata_export_stop(int export_node);
/* While paused nothing is recorded; the files go on without a gap */
void rata_export_pause(int export_node, bool pause);
bool rata_export_is_recording(int export_node);
/* A node whose files are recorded on another computer of a shared workspace: what that one says, instead of
   anything here. NULL: no more; node -1: none of them */
void rata_export_far(int export_node, const RataExportStatus* s);
/* Any node recording or still finishing its files */
bool rata_export_any_active(void);
void rata_export_get_status(int export_node, RataExportStatus* out);

/* Graph or settings changed while recording: running video encoders re-read their views. */
void rata_export_update_live(const RataAppState* st);

/* Audio thread (lock-free, never blocks): one engine block of an Audio Encoder node, then
   the end of the engine block (commits the mixes of single files and streams). age: frames since
   the end of the block happened; files and streams put the sound there. */
void rata_export_push_audio(int enc_node, const float* interleaved_lr, uint32_t frames, uint32_t sr, bool muted, uint32_t age);
void rata_export_audio_step_end(uint32_t frames, uint32_t sr, uint32_t age);

/* Live audio of the given Audio Encoder nodes, mixed, for a Stream node: resampled to out_sr
   and kept in sync with video pts measured from t0_qpc, like a file track (offset_ms: later).
   `cb` gets 16-bit stereo packets of 1024 frames (dither: RataDither) from
   rata_audio_feed_drain (call it from the consumer thread). */
typedef struct RataAudioFeed RataAudioFeed;
RataAudioFeed* rata_audio_feed_create(const int* enc_nodes, int n, uint32_t out_sr, int64_t t0_qpc, int offset_ms, int dither,
                                      void (*cb)(void* user, const int16_t* lr, uint32_t frames, uint64_t first_frame),
                                      void* user);
void rata_audio_feed_drain(RataAudioFeed* f);
void rata_audio_feed_destroy(RataAudioFeed* f);

#endif
