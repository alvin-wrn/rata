#ifndef RATA_AVI_H
#define RATA_AVI_H

/* AVI writer with OpenDML 1.02 extensions: the file is split into RIFF 'AVI ' / 'AVIX'
   segments of about 1 GB, each with standard indexes (ix00 / ix01) referenced from super
   indexes (indx) in the header, plus a legacy idx1 for the first segment, so old players read
   the first gigabyte and current ones the whole file (no 2 / 4 GB limit). One video stream
   (Motion JPEG or uncompressed RGB) and any number of PCM audio streams up to RATA_AVI_MAX_AUDIO. */

#include "media/rata_wav.h"

#define RATA_AVI_MAX_AUDIO 99   /* a stream has two digits in the file */

typedef enum RataAviVideoCodec {
    RATA_AVI_MJPEG = 0,      /* 'MJPG', one JPEG per frame (rata_jpeg) */
    RATA_AVI_RGB24,          /* uncompressed BI_RGB 24-bit, bottom-up */
    RATA_AVI_RGB32,          /* uncompressed BI_RGB 32-bit, bottom-up */
    RATA_AVI_VCODEC_COUNT
} RataAviVideoCodec;

typedef struct RataAviConfig {
    bool              has_video;
    RataAviVideoCodec vcodec;
    int               width, height;
    uint32_t          fps_num, fps_den;   /* frame rate = num / den */
    int               audio_tracks;       /* all in the format below */
    const char*       audio_names[RATA_AVI_MAX_AUDIO];   /* UTF-8, NULL = none */
    uint32_t          rate;
    int               channels;
    RataPcmFormat     afmt;
} RataAviConfig;

typedef struct RataAviWriter RataAviWriter;

RataAviWriter* rata_avi_open(const wchar_t* path, const RataAviConfig* cfg);
/* One frame: compressed data (MJPEG) or bottom-up rows for RGB. key = decodable on its own. */
bool           rata_avi_video(RataAviWriter* w, const void* data, size_t size, bool key);
/* Repeats the previous frame with an empty chunk (players hold the picture). */
bool           rata_avi_video_repeat(RataAviWriter* w);
/* Interleaved PCM bytes in the configured format; frames = sample frames in it */
bool           rata_avi_audio(RataAviWriter* w, int track, const void* pcm, size_t bytes, uint32_t frames);
uint64_t       rata_avi_video_frames(const RataAviWriter* w);
uint64_t       rata_avi_size(const RataAviWriter* w);
/* Puts the sizes and lengths so far in the headers and flushes, so a crash leaves a file that
   players can still read (by scanning: the indexes of the open segment are missing) */
bool           rata_avi_refresh(RataAviWriter* w);
/* Writes the indexes and the final sizes. After a full disk the last chunks make room for the
   index, so the file stays complete; still returns false then. */
bool           rata_avi_close(RataAviWriter* w);

#endif
