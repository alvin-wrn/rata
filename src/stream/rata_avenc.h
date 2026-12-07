#ifndef RATA_AVENC_H
#define RATA_AVENC_H

/* AAC-LC encoder for files and Stream nodes, on the Media Foundation transform that ships with
   Windows: raw AAC frames with an AudioSpecificConfig, what MP4 and RTMP want (the video
   encoder is in rata_videnc). The calling thread must have COM and Media Foundation started. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct RataAac RataAac;
typedef void (*RataAacOut)(void* user, const uint8_t* frame, size_t len, int64_t pts);

/* sr 44100 or 48000, 1 or 2 channels, kbps 96 / 128 / 160 / 192 */
RataAac* rata_aac_open(uint32_t sr, uint32_t channels, uint32_t kbps, char* err, size_t err_cap);
/* 16-bit interleaved PCM starting at `pts` (100 ns) */
bool rata_aac_encode(RataAac* e, const int16_t* pcm, uint32_t frames, int64_t pts, RataAacOut out, void* user);
/* Hands over the frames still inside; nothing more can be encoded after it */
bool rata_aac_finish(RataAac* e, RataAacOut out, void* user);
/* AudioSpecificConfig (2 bytes for AAC-LC) */
size_t rata_aac_config(const RataAac* e, uint8_t out[2]);
void   rata_aac_close(RataAac* e);

#endif
