#ifndef RATA_WAV_H
#define RATA_WAV_H

/* PCM sample conversion (float -> 16 / 24 / 32-bit integer or 32 / 64-bit float, with optional
   dither) and a WAV writer that becomes RF64 when the file passes 4 GB. */

#include "media/rata_mfile.h"

typedef enum RataPcmFormat {
    RATA_PCM_S16 = 0,
    RATA_PCM_S24,
    RATA_PCM_S32,
    RATA_PCM_F32,
    RATA_PCM_F64,
    RATA_PCM_COUNT
} RataPcmFormat;

typedef enum RataDither {
    RATA_DITHER_OFF = 0,     /* plain rounding */
    RATA_DITHER_TPDF,        /* triangular, 2 LSB peak to peak */
    RATA_DITHER_SHAPED,      /* TPDF with first-order noise shaping (noise moved up in frequency) */
    RATA_DITHER_COUNT
} RataDither;

static inline int rata_pcm_bytes(RataPcmFormat f) {
    static const int b[RATA_PCM_COUNT] = { 2, 3, 4, 4, 8 };
    return (f >= 0 && f < RATA_PCM_COUNT) ? b[f] : 2;
}
static inline bool rata_pcm_is_float(RataPcmFormat f) { return f == RATA_PCM_F32 || f == RATA_PCM_F64; }

#define RATA_PCM_MAX_CH 8

typedef struct RataPcmConv {
    RataPcmFormat fmt;
    RataDither    dither;
    int           channels;
    uint32_t      rng;
    float         err[RATA_PCM_MAX_CH];   /* noise shaping state */
} RataPcmConv;

void   rata_pcm_conv_init(RataPcmConv* c, RataPcmFormat fmt, RataDither dither, int channels);
/* frames of interleaved float (-1..1) into out (frames * channels * bytes); returns bytes */
size_t rata_pcm_convert(RataPcmConv* c, const float* in, size_t frames, uint8_t* out);
/* same, to int32 samples of `bits` bits (8..32), interleaved */
void   rata_pcm_quantize(RataPcmConv* c, const float* in, size_t frames, int bits, int32_t* out);

/* Writes the WAVEFORMATEX(TENSIBLE) of a PCM stream (also used by AVI). Returns its size. */
size_t rata_pcm_waveformat(uint8_t out[40], uint32_t rate, int channels, RataPcmFormat fmt);

/* What a file says about its recording (Broadcast WAV and iXML chunks, FLAC tags). `start` is
   the local time of its first sample: the time stamp editors and recorders line files up with. */
typedef struct RataMediaInfo {
    const char* title;       /* UTF-8, may be NULL */
    SYSTEMTIME  start;
} RataMediaInfo;

typedef struct RataWavWriter RataWavWriter;

/* info may be NULL: no recording information */
RataWavWriter* rata_wav_open(const wchar_t* path, uint32_t rate, int channels, RataPcmFormat fmt, RataDither dither,
                             const RataMediaInfo* info);
bool           rata_wav_write(RataWavWriter* w, const float* interleaved, size_t frames);
uint64_t       rata_wav_frames(const RataWavWriter* w);
uint64_t       rata_wav_size(const RataWavWriter* w);
/* Puts the true sizes in the header now (and flushes), so a crash leaves a playable file */
bool           rata_wav_refresh(RataWavWriter* w);
/* Finalizes sizes (RF64 past 4 GB) and frees; false if any write failed (what reached the disk
   is left as a playable file) */
bool           rata_wav_close(RataWavWriter* w);

#endif
