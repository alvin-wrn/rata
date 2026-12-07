#include "media/rata_wav.h"

#include <math.h>
#include <stdio.h>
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
    uint64_t    fact_at;     /* sample count in the fact chunk, 0 = none */
    uint64_t    data_at;     /* position of the data chunk's size field */
    uint8_t*    tmp;
    size_t      tmp_cap;
};

/* Samples between midnight and the start of the recording */
static uint64_t time_reference(const SYSTEMTIME* t, uint32_t rate) {
    uint64_t ms = (((uint64_t)t->wHour * 60u + t->wMinute) * 60u + t->wSecond) * 1000u + t->wMilliseconds;
    return ms * rate / 1000u;
}

/* bext chunk (EBU Tech 3285): description, date, time, sample-exact time reference */
static void write_bext(RataWavWriter* w, const RataMediaInfo* in) {
    uint8_t b[602 + 80];
    memset(b, 0, sizeof(b));
    int n = in->title ? (int)strlen(in->title) : 0;
    if (n > 255) { n = 255; while (n > 0 && ((unsigned char)in->title[n] & 0xC0) == 0x80) n--; }
    if (n) memcpy(b, in->title, (size_t)n);                                  /* Description */
    memcpy(b + 256, "RATA", 4);                                              /* Originator */
    char tx[40];
    const SYSTEMTIME* s = &in->start;
    snprintf(tx, sizeof(tx), "RATA%04u%02u%02u%02u%02u%02u%03u", (unsigned)(s->wYear % 10000u), (unsigned)(s->wMonth % 100u), (unsigned)(s->wDay % 100u),
             (unsigned)(s->wHour % 100u), (unsigned)(s->wMinute % 100u), (unsigned)(s->wSecond % 100u), (unsigned)(s->wMilliseconds % 1000u));
    memcpy(b + 288, tx, strlen(tx));                                         /* OriginatorReference */
    snprintf(tx, sizeof(tx), "%04u-%02u-%02u%02u:%02u:%02u", (unsigned)(s->wYear % 10000u), (unsigned)(s->wMonth % 100u), (unsigned)(s->wDay % 100u),
             (unsigned)(s->wHour % 100u), (unsigned)(s->wMinute % 100u), (unsigned)(s->wSecond % 100u));
    memcpy(b + 320, tx, 18);                                                 /* date, then time */
    rata_put_le64(b + 338, time_reference(s, w->rate));
    rata_put_le16(b + 346, 2);                                               /* version 2; */
    for (int i = 0; i < 5; ++i) rata_put_le16(b + 412 + 2 * i, 0x7FFF);      /* loudness not measured */
    n = snprintf((char*)b + 602, 80, "A=%s,F=%u,W=%d,M=%s,T=RATA\r\n", rata_pcm_is_float(w->conv.fmt) ? "IEEE_FLOAT" : "PCM", (unsigned)w->rate,
                 rata_pcm_bytes(w->conv.fmt) * 8, w->channels == 1 ? "mono" : (w->channels == 2 ? "stereo" : "multichannel"));
    if (n & 1) n++;
    rata_mf_fourcc(&w->f, "bext");
    rata_mf_le32(&w->f, 602u + (uint32_t)n);
    rata_mf_write(&w->f, b, 602u + (size_t)n);
}

static size_t xml_text(char* out, size_t cap, const char* s) {
    size_t n = 0;
    for (; s && *s && n + 8 < cap; ++s) {
        const char* r = *s == '&' ? "&amp;" : (*s == '<' ? "&lt;" : (*s == '>' ? "&gt;" : NULL));
        if (r) { size_t k = strlen(r); memcpy(out + n, r, k); n += k; }
        else if ((unsigned char)*s >= 32) out[n++] = *s;
    }
    out[n] = '\0';
    return n;
}

/* iXML chunk: what location sound recorders write, read by editors next to bext */
static void write_ixml(RataWavWriter* w, const RataMediaInfo* in) {
    char name[1024], x[4096];
    uint64_t t = time_reference(&in->start, w->rate);
    xml_text(name, sizeof(name), in->title);
    int n = snprintf(x, sizeof(x),
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<BWFXML><IXML_VERSION>1.61</IXML_VERSION><PROJECT>RATA</PROJECT>"
        "<SCENE>%s</SCENE><NOTE></NOTE><SPEED><FILE_SAMPLE_RATE>%u</FILE_SAMPLE_RATE><AUDIO_BIT_DEPTH>%d</AUDIO_BIT_DEPTH>"
        "<DIGITIZER_SAMPLE_RATE>%u</DIGITIZER_SAMPLE_RATE><TIMESTAMP_SAMPLE_RATE>%u</TIMESTAMP_SAMPLE_RATE>"
        "<TIMESTAMP_SAMPLES_SINCE_MIDNIGHT_HI>%u</TIMESTAMP_SAMPLES_SINCE_MIDNIGHT_HI>"
        "<TIMESTAMP_SAMPLES_SINCE_MIDNIGHT_LO>%u</TIMESTAMP_SAMPLES_SINCE_MIDNIGHT_LO></SPEED><TRACK_LIST><TRACK_COUNT>%d</TRACK_COUNT>",
        name, (unsigned)w->rate, rata_pcm_bytes(w->conv.fmt) * 8, (unsigned)w->rate, (unsigned)w->rate,
        (unsigned)(t >> 32), (unsigned)t, w->channels);
    for (int c = 0; c < w->channels && n > 0 && n < (int)sizeof(x) - 400; ++c)
        n += snprintf(x + n, sizeof(x) - (size_t)n, "<TRACK><CHANNEL_INDEX>%d</CHANNEL_INDEX><INTERLEAVE_INDEX>%d</INTERLEAVE_INDEX>"
                      "<NAME>%s</NAME></TRACK>", c + 1, c + 1, w->channels == 2 ? (c ? "Right" : "Left") : "");
    n += snprintf(x + n, sizeof(x) - (size_t)n, "</TRACK_LIST></BWFXML>\r\n");
    if (n & 1) x[n++] = '\n';
    rata_mf_fourcc(&w->f, "iXML");
    rata_mf_le32(&w->f, (uint32_t)n);
    rata_mf_write(&w->f, x, (size_t)n);
}

RataWavWriter* rata_wav_open(const wchar_t* path, uint32_t rate, int channels, RataPcmFormat fmt, RataDither dither,
                             const RataMediaInfo* info) {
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
    if (info) { write_bext(w, info); write_ixml(w, info); }
    rata_mf_fourcc(&w->f, "fmt ");
    rata_mf_le32(&w->f, (uint32_t)wfn);
    rata_mf_write(&w->f, wf, wfn);
    if (rata_pcm_is_float(fmt)) {              /* sample count, asked for with anything but integer PCM */
        rata_mf_fourcc(&w->f, "fact");
        rata_mf_le32(&w->f, 4);
        w->fact_at = rata_mf_tell(&w->f);
        rata_mf_le32(&w->f, 0);
    }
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
uint64_t rata_wav_size(const RataWavWriter* w) { return w ? rata_mf_tell(&w->f) : 0; }

/* Writes the sizes for everything so far (RF64 past 4 GB). pad: the data ends with its
   alignment byte (only at close: while recording more audio follows). */
static void wav_sizes(RataWavWriter* w, bool pad) {
    uint64_t data_bytes = w->frames * (uint64_t)w->channels * (uint64_t)rata_pcm_bytes(w->conv.fmt);
    if (pad && (data_bytes & 1u)) rata_mf_u8(&w->f, 0);   /* chunks are word aligned */
    uint64_t end = rata_mf_tell(&w->f);
    uint64_t riff = end - 8u;
    if (w->fact_at) rata_mf_patch32(&w->f, w->fact_at, w->frames > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)w->frames);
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
    bool ok = rata_mf_flush(&w->f);
    if (!ok) {
        /* Disk full: the file ends with the last whole frame that was written */
        uint64_t at = w->data_at + 4u, fb = (uint64_t)w->channels * (uint64_t)rata_pcm_bytes(w->conv.fmt);
        w->frames = w->f.disk > at ? (w->f.disk - at) / fb : 0u;
        if ((w->frames * fb) & 1u) w->frames--;
        rata_mf_rewind(&w->f, at + w->frames * fb);
    }
    wav_sizes(w, true);
    ok = rata_mf_close(&w->f) && ok;
    free(w->tmp);
    free(w);
    return ok;
}
