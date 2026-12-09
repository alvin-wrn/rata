#ifndef RATA_MP4_H
#define RATA_MP4_H

/* MP4 writer (own implementation) for already encoded H.264 / HEVC / AV1 / AV2 video and AAC audio.

   While recording the file is a fragmented MP4: every second or two one complete piece with
   its own index goes to the disk, so a crash or a power cut costs the last piece and nothing
   else. At close the index of the whole file is added behind it and the pieces become plain
   data of an ordinary MP4, which every player and editor opens at once and can seek in. Sizes
   and offsets are 64 bits where they need to be: no 4 GB limit. */

#include "media/rata_mfile.h"

#define RATA_MP4_MAX_TRACKS 130

typedef struct RataMp4Track {
    bool     video;
    uint8_t  codec;               /* video: 0 H.264, 1 HEVC, 2 AV1, 3 AV2 */
    uint8_t  transfer;            /* video: 0 BT.709; 16 PQ, 18 HLG: BT.2100 (numbers of H.273) */
    uint32_t w, h;
    uint32_t timescale;           /* ticks per second of this track's times (audio: sample rate) */
    uint32_t channels, kbps;      /* audio */
    char     name[64];            /* UTF-8, shown by editors as the track's name */
} RataMp4Track;

typedef struct RataMp4Writer RataMp4Writer;

/* Creates the file (never over an existing one); Windows' last error tells why it failed */
RataMp4Writer* rata_mp4_open(const wchar_t* path, const RataMp4Track* tracks, int n);
/* Decoder configuration: the avcC / hvcC / av1C / av2C record, or AAC's AudioSpecificConfig. Needed before
   the first piece can be written. */
bool           rata_mp4_config(RataMp4Writer* w, int track, const uint8_t* cfg, size_t len);
/* One frame in decoding order. Times in ticks of the track, 0 = start of the recording (dts may
   be negative); every frame lasts until the next one. */
bool           rata_mp4_write(RataMp4Writer* w, int track, const uint8_t* data, size_t len, int64_t pts, int64_t dts, bool key);
/* Time code: a QuickTime timecode track (tmcd) starting at the local time of day of the first frame, at the
   frame rate num / den (non-drop frame, 24 hours), linked to the video. Editors line recordings up by it. */
void           rata_mp4_timecode(RataMp4Writer* w, const SYSTEMTIME* start, uint32_t num, uint32_t den);
/* HDR10: the brightest pixel and the highest average of a frame of the whole file, in nits; before the end */
void           rata_mp4_light(RataMp4Writer* w, uint32_t max_cll, uint32_t max_fall);
uint64_t       rata_mp4_size(const RataMp4Writer* w);
/* Writes what is left and the final index. `end_hns`: length of the recording (100 ns units),
   until which the last picture stays; 0 = unknown. False if a write failed; after a full disk
   the file ends with the last piece that leaves room for the index. */
bool           rata_mp4_close(RataMp4Writer* w, int64_t end_hns);

#endif
