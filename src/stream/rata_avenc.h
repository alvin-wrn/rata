#ifndef RATA_AVENC_H
#define RATA_AVENC_H

/* Live encoders for Stream nodes, on the Media Foundation transforms that ship with
   Windows: H.264 (constant bit rate, no B-frames, fixed keyframe interval, low latency)
   and AAC-LC. Output is already in the shape RTMP/FLV wants: AVCC (length-prefixed NAL
   units) with an AVCDecoderConfigurationRecord, raw AAC frames with an AudioSpecificConfig.
   The calling thread must have COM and Media Foundation started. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct RataH264 RataH264;

typedef struct RataH264Frame {
    const uint8_t* data;      /* AVCC NAL units of one frame */
    size_t         len;
    int64_t        pts;       /* 100 ns units, as given to rata_h264_encode */
    int64_t        dts;
    bool           keyframe;
} RataH264Frame;

typedef void (*RataH264Out)(void* user, const RataH264Frame* f);

RataH264* rata_h264_open(uint32_t w, uint32_t h, uint32_t fps, uint32_t kbps, uint32_t keyint_s, char* err, size_t err_cap);

/* Encodes one NV12 frame (luma pitch `pitch`, chroma plane right after h rows) taken at
   `pts` (100 ns). Finished frames go to `out`, possibly later than their input. */
bool rata_h264_encode(RataH264* e, const uint8_t* nv12, uint32_t pitch, int64_t pts, bool force_key,
                      RataH264Out out, void* user);

/* AVCDecoderConfigurationRecord, available once the first keyframe came out */
bool rata_h264_config(const RataH264* e, uint8_t* out, size_t cap, size_t* len);
void rata_h264_close(RataH264* e);

typedef struct RataAac RataAac;
typedef void (*RataAacOut)(void* user, const uint8_t* frame, size_t len, int64_t pts);

/* sr 44100 or 48000, 1 or 2 channels, kbps 96 / 128 / 160 / 192 */
RataAac* rata_aac_open(uint32_t sr, uint32_t channels, uint32_t kbps, char* err, size_t err_cap);
/* 16-bit interleaved PCM starting at `pts` (100 ns) */
bool rata_aac_encode(RataAac* e, const int16_t* pcm, uint32_t frames, int64_t pts, RataAacOut out, void* user);
/* AudioSpecificConfig (2 bytes for AAC-LC) */
size_t rata_aac_config(const RataAac* e, uint8_t out[2]);
void   rata_aac_close(RataAac* e);

#endif
