#include "media/rata_wav.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void rata_pcm_conv_init(RataPcmConv* c, RataPcmFormat fmt, RataDither dither, int channels) {
    memset(c, 0, sizeof(*c));
    c->fmt      = fmt;
    c->dither   = rata_pcm_is_float(fmt) ? RATA_DITHER_OFF : dither;
    c->channels = channels < 1 ? 1 : (channels > RATA_PCM_MAX_CH ? RATA_PCM_MAX_CH : channels);
    c->rng      = 0x9E3779B9u;
}

static inline float conv_rand(RataPcmConv* c) {   /* uniform 0..1 */
    c->rng ^= c->rng << 13;
    c->rng ^= c->rng >> 17;
    c->rng ^= c->rng << 5;
    return (float)(c->rng >> 8) * (1.0f / 16777216.0f);
}

/* one sample to an integer of `bits` bits, with the converter's dither */
static inline int32_t quant1(RataPcmConv* c, float s, int k, int bits) {
    double scale = (double)(1u << (bits - 1)), maxv = scale - 1.0;
    double x = (double)s * scale;
    if (c->dither != RATA_DITHER_OFF && bits < 32) {
        double d = (double)(conv_rand(c) - conv_rand(c));            /* TPDF, +-1 LSB */
        if (c->dither == RATA_DITHER_SHAPED) {
            double want = x - (double)c->err[k];
            double q = floor(want + d + 0.5);
            if (q > maxv) q = maxv;
            if (q < -scale) q = -scale;
            c->err[k] = (float)(q - want);
            x = q;
        } else {
            x = floor(x + d + 0.5);
        }
    } else {
        x = floor(x + 0.5);
    }
    if (x > maxv) x = maxv;
    if (x < -scale) x = -scale;
    return (int32_t)x;
}

void rata_pcm_quantize(RataPcmConv* c, const float* in, size_t frames, int bits, int32_t* out) {
    int ch = c->channels;
    size_t n = frames * (size_t)ch;
    for (size_t i = 0; i < n; ++i) out[i] = quant1(c, in[i], (int)(i % (size_t)ch), bits);
}

size_t rata_pcm_convert(RataPcmConv* c, const float* in, size_t frames, uint8_t* out) {
    int ch = c->channels, nb = rata_pcm_bytes(c->fmt);
    size_t n = frames * (size_t)ch;
    if (c->fmt == RATA_PCM_F32) {
        for (size_t i = 0; i < n; ++i) {
            float v = in[i];
            memcpy(out + i * 4u, &v, 4);
        }
        return n * 4u;
    }
    if (c->fmt == RATA_PCM_F64) {
        for (size_t i = 0; i < n; ++i) {
            double v = (double)in[i];
            memcpy(out + i * 8u, &v, 8);
        }
        return n * 8u;
    }
    int bits = nb * 8;
    for (size_t i = 0; i < n; ++i) {
        int64_t v = quant1(c, in[i], (int)(i % (size_t)ch), bits);
        uint8_t* o = out + i * (size_t)nb;
        for (int b = 0; b < nb; ++b) o[b] = (uint8_t)((uint64_t)v >> (8 * b));
    }
    return n * (size_t)nb;
}

size_t rata_pcm_waveformat(uint8_t out[40], uint32_t rate, int channels, RataPcmFormat fmt) {
    int nb = rata_pcm_bytes(fmt);
    bool ext = channels > 2 || nb > 2;
    uint16_t tag = ext ? 0xFFFE : (rata_pcm_is_float(fmt) ? 3 : 1);
    memset(out, 0, 40);
    rata_put_le16(out + 0, tag);
    rata_put_le16(out + 2, (uint16_t)channels);
    rata_put_le32(out + 4, rate);
    rata_put_le32(out + 8, rate * (uint32_t)(channels * nb));
    rata_put_le16(out + 12, (uint16_t)(channels * nb));
    rata_put_le16(out + 14, (uint16_t)(nb * 8));
    if (!ext) { rata_put_le16(out + 16, 0); return 18; }
    rata_put_le16(out + 16, 22);
    rata_put_le16(out + 18, (uint16_t)(nb * 8));                    /* valid bits */
    static const uint32_t kMask[9] = { 0, 0x4, 0x3, 0x7, 0x33, 0x37, 0x3F, 0x13F, 0x63F };
    rata_put_le32(out + 20, kMask[channels >= 0 && channels <= 8 ? channels : 0]);
    /* KSDATAFORMAT_SUBTYPE_PCM / IEEE_FLOAT: {0000000x-0000-0010-8000-00aa00389b71} */
    static const uint8_t kGuidTail[14] = { 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
    rata_put_le16(out + 24, rata_pcm_is_float(fmt) ? 3 : 1);
    memcpy(out + 26, kGuidTail, 14);
    return 40;
}

struct RataWavWriter {
    RataMFile   f;
    RataPcmConv conv;
    uint32_t    rate;
    int         channels;
    uint64_t    frames;
    uint64_t    junk_at;     /* JUNK chunk reserved for ds64 */
    uint64_t    data_at;     /* position of the data chunk's size field */
    uint8_t*    tmp;
    size_t      tmp_cap;
};

RataWavWriter* rata_wav_open(const wchar_t* path, uint32_t rate, int channels, RataPcmFormat fmt, RataDither dither) {
    if (channels < 1 || channels > RATA_PCM_MAX_CH || rate < 1000 || fmt < 0 || fmt >= RATA_PCM_COUNT) return NULL;
    RataWavWriter* w = (RataWavWriter*)calloc(1, sizeof(*w));
    if (!w) return NULL;
    if (!rata_mf_open(&w->f, path)) { free(w); return NULL; }
    rata_pcm_conv_init(&w->conv, fmt, dither, channels);
    w->rate = rate;
    w->channels = channels;
    uint8_t wf[40];
    size_t wfn = rata_pcm_waveformat(wf, rate, channels, fmt);
    rata_mf_fourcc(&w->f, "RIFF");
    rata_mf_le32(&w->f, 0);
    rata_mf_fourcc(&w->f, "WAVE");
    w->junk_at = rata_mf_tell(&w->f);
    rata_mf_fourcc(&w->f, "JUNK");             /* becomes ds64 if the file passes 4 GB */
    rata_mf_le32(&w->f, 28);
    uint8_t zero[28] = { 0 };
    rata_mf_write(&w->f, zero, 28);
    rata_mf_fourcc(&w->f, "fmt ");
    rata_mf_le32(&w->f, (uint32_t)wfn);
    rata_mf_write(&w->f, wf, wfn);
    rata_mf_fourcc(&w->f, "data");
    w->data_at = rata_mf_tell(&w->f);
    rata_mf_le32(&w->f, 0);
    if (w->f.failed) { rata_mf_close(&w->f); free(w); return NULL; }
    return w;
}

bool rata_wav_write(RataWavWriter* w, const float* in, size_t frames) {
    if (!w) return false;
    size_t need = frames * (size_t)w->channels * (size_t)rata_pcm_bytes(w->conv.fmt);
    if (w->tmp_cap < need) {
        free(w->tmp);
        w->tmp = (uint8_t*)malloc(need);
        w->tmp_cap = w->tmp ? need : 0;
        if (!w->tmp) return false;
    }
    size_t nb = rata_pcm_convert(&w->conv, in, frames, w->tmp);
    w->frames += frames;
    return rata_mf_write(&w->f, w->tmp, nb);
}

uint64_t rata_wav_frames(const RataWavWriter* w) { return w ? w->frames : 0; }

/* Writes the sizes for everything so far (RF64 past 4 GB). pad: the data ends with its
   alignment byte (only at close: while recording more audio follows). */
static void wav_sizes(RataWavWriter* w, bool pad) {
    uint64_t data_bytes = w->frames * (uint64_t)w->channels * (uint64_t)rata_pcm_bytes(w->conv.fmt);
    if (pad && (data_bytes & 1u)) rata_mf_u8(&w->f, 0);   /* chunks are word aligned */
    uint64_t end = rata_mf_tell(&w->f);
    uint64_t riff = end - 8u;
    if (riff <= 0xFFFFFFFFull) {
        rata_mf_patch32(&w->f, 4, (uint32_t)riff);
        rata_mf_patch32(&w->f, w->data_at, (uint32_t)data_bytes);
    } else {
        /* RF64 (EBU Tech 3306): sizes move to the ds64 chunk */
        rata_mf_patch(&w->f, 0, "RF64", 4);
        rata_mf_patch32(&w->f, 4, 0xFFFFFFFFu);
        uint8_t ds[36];
        memcpy(ds, "ds64", 4);
        rata_put_le32(ds + 4, 28);
        rata_put_le64(ds + 8, riff);
        rata_put_le64(ds + 16, data_bytes);
        rata_put_le64(ds + 24, w->frames);
        rata_put_le32(ds + 32, 0);
        rata_mf_patch(&w->f, w->junk_at, ds, 36);
        rata_mf_patch32(&w->f, w->data_at, 0xFFFFFFFFu);
    }
}

bool rata_wav_refresh(RataWavWriter* w) {
    if (!w) return false;
    wav_sizes(w, false);
    return !w->f.failed;
}

bool rata_wav_close(RataWavWriter* w) {
    if (!w) return false;
    wav_sizes(w, true);
    bool ok = rata_mf_close(&w->f);
    free(w->tmp);
    free(w);
    return ok;
}
