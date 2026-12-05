#ifndef RATA_EXPORT_H
#define RATA_EXPORT_H

/* Export nodes: Record starts every encoder wired into the node and writes the files.
   Split  : one file per encoder (video-only .mp4 or .avi, audio .m4a/.mp3/.flac/.wav).
   Single : one file with the (only) video encoder and the mix of all audio encoders:
            .mp4 with AAC for H.264 / HEVC, .avi with PCM for Motion JPEG / uncompressed.
   MP4, M4A and MP3 go through Media Foundation; AVI (OpenDML), WAV (RF64) and FLAC are our
   own writers (src/media).
   Both   : the split files and the single file. */

#include "common/rata_types.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct RataExportStatus {
    bool     recording;
    bool     finishing;          /* Stopped, files still being finalized */
    bool     has_error;
    uint64_t elapsed_ms;
    int      num_files;
    int      gpu_encoders;       /* Video Encoders composing on the GPU / on the CPU */
    int      cpu_encoders;
    bool     av_valid;           /* Video and audio present and measured */
    int      av_offset_us;       /* Largest absolute A/V offset of the audio tracks (+ = audio late) */
    int      av_start_us;        /* Offset found on the first audio block, before aligning */
    char     status_text[160];
} RataExportStatus;

void rata_export_init_all(void);
void rata_export_shutdown_all(void);

/* Gives every encoder wired into the Export node a file section (free slots are reused,
   sections of disconnected encoders are released). Returns true when the node changed. */
bool rata_export_sync_sections(RataAppState* st, int export_node);

/* Checks the node can record: encoders connected, required names filled in, at most one
   video encoder in Single/Both. On failure writes a short reason to msg. */
bool rata_export_check(const RataAppState* st, int export_node, char* msg, size_t msg_cap);

bool rata_export_start(int export_node, const RataAppState* st, char* msg, size_t msg_cap);
void rata_export_stop(int export_node);
bool rata_export_is_recording(int export_node);
void rata_export_get_status(int export_node, RataExportStatus* out);

/* Graph or settings changed while recording: running video encoders re-read their views. */
void rata_export_update_live(const RataAppState* st);

/* Audio thread (lock-free, never blocks): one engine block of an Audio Encoder node, then
   the end of the engine block (commits the Single-mode mixes). */
void rata_export_push_audio(int enc_node, const float* interleaved_lr, uint32_t frames, uint32_t sr, bool muted);
void rata_export_audio_step_end(uint32_t frames, uint32_t sr);

/* Live audio of one Audio Encoder node for a Stream node: resampled to out_sr and kept in
   sync with video pts measured from t0_qpc, like a file track. `cb` gets 16-bit stereo
   packets of 1024 frames from rata_audio_feed_drain (call it from the consumer thread). */
typedef struct RataAudioFeed RataAudioFeed;
RataAudioFeed* rata_audio_feed_create(int enc_node, uint32_t out_sr, int64_t t0_qpc,
                                      void (*cb)(void* user, const int16_t* lr, uint32_t frames, uint64_t first_frame),
                                      void* user);
void rata_audio_feed_drain(RataAudioFeed* f);
void rata_audio_feed_destroy(RataAudioFeed* f);

#endif
