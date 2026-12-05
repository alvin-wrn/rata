#define COBJMACROS
#ifndef CINTERFACE
#define CINTERFACE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "video/rata_export.h"
#include "video/rata_stream.h"
#include "video/rata_screen.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"
#include "media/rata_avi.h"
#include "media/rata_flac.h"
#include "media/rata_jpeg.h"
#include "media/rata_wav.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------
   Media Foundation identifiers (file-local, MinGW headers lack some of them)
   --------------------------------------------------------------------------------------------- */

#define MF_GUID_FOURCC(fcc) { (fcc), 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } }
static const GUID kVidH264  = MF_GUID_FOURCC(0x34363248);
static const GUID kVidHEVC  = MF_GUID_FOURCC(0x43564548);
static const GUID kVidNV12  = MF_GUID_FOURCC(0x3231564E);
static const GUID kAudAAC   = MF_GUID_FOURCC(0x00001610);
static const GUID kAudMP3   = MF_GUID_FOURCC(0x00000055);
static const GUID kAudPCM   = MF_GUID_FOURCC(0x00000001);
static const GUID kTypeVid  = MF_GUID_FOURCC(0x73646976);
static const GUID kTypeAud  = MF_GUID_FOURCC(0x73647561);
static const GUID kMtMajor  = { 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
static const GUID kMtSub    = { 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
static const GUID kMtAvgBr  = { 0x20332624, 0xfb0d, 0x4d9e, { 0xbd, 0x0d, 0xcb, 0xf6, 0x78, 0x6c, 0x10, 0x2e } };
static const GUID kMtIlace  = { 0xe2724bb8, 0xe676, 0x4806, { 0xb4, 0xb2, 0xa8, 0xd6, 0xef, 0xb4, 0x4f, 0xdc } };
static const GUID kMtFSize  = { 0x1652c33d, 0xd6b2, 0x4012, { 0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d } };
static const GUID kMtFRate  = { 0xc459a2e8, 0x3d2c, 0x4e44, { 0xb1, 0x32, 0xfe, 0xe5, 0x15, 0x6c, 0x7b, 0xb0 } };
static const GUID kMtPAR    = { 0xc6376a1e, 0x8d0a, 0x4027, { 0xbe, 0x45, 0x6d, 0x9a, 0x0a, 0xd3, 0x9b, 0xb6 } };
static const GUID kMtYuvMat = { 0x3e23d450, 0x2c75, 0x4d25, { 0xa0, 0x0e, 0xb9, 0x16, 0x70, 0xd1, 0x23, 0x27 } };
static const GUID kMtNomRng = { 0xc21b8ee5, 0xb956, 0x4071, { 0x8d, 0xaf, 0x32, 0x5e, 0xdf, 0x5c, 0xab, 0x11 } };
static const GUID kMtPrim   = { 0xdbfbe4d7, 0x0740, 0x4ee0, { 0x81, 0x92, 0x85, 0x0a, 0xb0, 0xe2, 0x19, 0x35 } };
static const GUID kMtXfer   = { 0x5fb0fce9, 0xbe5c, 0x4935, { 0xa8, 0x11, 0xec, 0x83, 0x8f, 0x8e, 0xed, 0x93 } };
static const GUID kMtAudCh  = { 0x37e48bf5, 0x645e, 0x4c5b, { 0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a } };
static const GUID kMtAudSr  = { 0x5faeeae7, 0x0290, 0x4c31, { 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba } };
static const GUID kMtAudBits= { 0xf2deb57f, 0x40fa, 0x4764, { 0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69 } };
static const GUID kMtAudBps = { 0x1aab75c8, 0xcfef, 0x451c, { 0xab, 0x95, 0xac, 0x03, 0x4b, 0x8e, 0x17, 0x31 } };
static const GUID kMtAudBlk = { 0x322de230, 0x9eeb, 0x43bd, { 0xab, 0x7a, 0xff, 0x41, 0x22, 0x51, 0x54, 0x1d } };
static const GUID kMtIndep  = { 0xc9173739, 0x5e56, 0x461c, { 0xb7, 0x13, 0x46, 0xfb, 0x99, 0x5c, 0xb9, 0x5f } };
static const GUID kRwHw     = { 0xa634a91c, 0x822b, 0x41b9, { 0xa4, 0x94, 0x4d, 0xe4, 0x64, 0x36, 0x12, 0xb0 } };
/* Fragmented MP4: moov up front, then self-contained fragments, so a crash or power cut
   leaves a file playable up to the last fragment (a classic MP4 has no index until Finalize) */
static const GUID kTcContainer  = { 0x150ff23f, 0x4abc, 0x478b, { 0xac, 0x4f, 0xe1, 0x91, 0x6f, 0xba, 0x1c, 0xca } };
static const GUID kTcFMPEG4     = { 0x9ba876f1, 0x419f, 0x4b77, { 0xa1, 0xe0, 0x35, 0x95, 0x9d, 0x9d, 0x40, 0x04 } };
static const GUID kSwNoThrottle = { 0x08b845d8, 0x2b74, 0x4afe, { 0x9d, 0x53, 0xbe, 0x16, 0xd2, 0xd5, 0xae, 0x4f } };

#define EXP_RING_FRAMES  131072u   /* ~2.7 s at 48 kHz: absorbs writer stalls */
#define EXP_RING_MASK    (EXP_RING_FRAMES - 1u)
#define EXP_AUDIO_PKT    1024u
#define EXP_VQ_LEN       16
#define EXP_MAX_FILES    (RATA_EXPORT_MAX_FILES + 1)
#define EXP_MAX_STEP     1024u

/* ---------------------------------------------------------------------------------------------
   Audio ring: one producer (audio thread), one consumer (a file writer)
   --------------------------------------------------------------------------------------------- */

typedef struct AudioRing {
    float*          buf;
    volatile LONG   w;
    volatile LONG   r;
    volatile LONG   push_sr;
    /* Audio the producer could not store (ring full) becomes the same length of silence at
       the point it was lost. ring w is published before gap_frames; read the other way. */
    volatile LONG   gap_frames;
    volatile LONG   gap_pos;
    volatile LONG64 dropped_total;
    /* Arrival stamp of the newest block: ring position after it and the QPC time it was
       pushed. Seqlock (odd while written): the writer measures the absolute A/V offset. */
    volatile LONG   stamp_seq;
    volatile LONG   stamp_w;
    volatile LONG64 stamp_qpc;
} AudioRing;

static void ring_stamp(AudioRing* rg, uint32_t wi) {
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    InterlockedIncrement(&rg->stamp_seq);
    InterlockedExchange(&rg->stamp_w, (LONG)wi);
    InterlockedExchange64(&rg->stamp_qpc, q.QuadPart);
    InterlockedIncrement(&rg->stamp_seq);
}

static bool ring_read_stamp(AudioRing* rg, uint32_t* w, LONGLONG* qpc) {
    LONG s1 = InterlockedCompareExchange(&rg->stamp_seq, 0, 0);
    if (s1 == 0 || (s1 & 1)) return false;
    *w   = (uint32_t)InterlockedCompareExchange(&rg->stamp_w, 0, 0);
    *qpc = InterlockedCompareExchange64(&rg->stamp_qpc, 0, 0);
    return InterlockedCompareExchange(&rg->stamp_seq, 0, 0) == s1;
}

static void ring_push(AudioRing* rg, const float* lr, uint32_t frames, uint32_t sr, bool silent) {
    if (!rg->buf || frames == 0u) return;
    if (sr >= 8000u) InterlockedExchange(&rg->push_sr, (LONG)sr);
    uint32_t wi = (uint32_t)InterlockedCompareExchange(&rg->w, 0, 0);
    uint32_t ri = (uint32_t)InterlockedCompareExchange(&rg->r, 0, 0);
    uint32_t used = (wi - ri) & EXP_RING_MASK;
    uint32_t free_sp = EXP_RING_MASK - used;
    uint32_t n = (frames < free_sp) ? frames : free_sp;
    for (uint32_t f = 0; f < n; f++) {
        uint32_t idx = wi & EXP_RING_MASK;
        rg->buf[idx * 2u]      = (silent || !lr) ? 0.0f : lr[f * 2u];
        rg->buf[idx * 2u + 1u] = (silent || !lr) ? 0.0f : lr[f * 2u + 1u];
        wi = (wi + 1u) & EXP_RING_MASK;
    }
    MemoryBarrier();
    InterlockedExchange(&rg->w, (LONG)wi);
    ring_stamp(rg, wi);
    if (n < frames) {
        LONG lost = (LONG)(frames - n);
        if (InterlockedCompareExchange(&rg->gap_frames, 0, 0) == 0) InterlockedExchange(&rg->gap_pos, (LONG)wi);
        InterlockedExchangeAdd(&rg->gap_frames, lost);
        InterlockedExchangeAdd64(&rg->dropped_total, lost);
    }
}

/* ---------------------------------------------------------------------------------------------
   Audio output: resampling from the ring to the file rate, A/V drift control, packets
   --------------------------------------------------------------------------------------------- */

typedef struct AudioOut {
    AudioRing*     ring;
    uint32_t       sr;            /* File sample rate */
    uint32_t       bits;          /* MF encoder input: 16 or 24 */
    /* Destination: an MF sink writer stream (AAC / MP3 / MP4 audio), one of our own writers
       (WAV, FLAC, the PCM track of an AVI) */
    IMFSinkWriter* sw;
    DWORD          stream;
    RataWavWriter*  wav;
    RataFlacWriter* flac;
    RataAviWriter*  avi;
    RataPcmConv     avi_conv;     /* float -> the AVI track's PCM format, with dither */
    /* or a live consumer (Stream node): 16-bit stereo packets and their first frame index */
    void         (*pcm_cb)(void* user, const int16_t* lr, uint32_t frames, uint64_t first_frame);
    void*          pcm_user;
    DWORD          wav_hdr_ms;    /* last header refresh (crash recovery) */
    /* First write failure (disk full, encoder error): nothing more is written or counted */
    bool           io_failed;
    char           io_err[96];

    /* Windowed-sinc resampler (see rs_*). Input positions are absolute frame counts of
       everything fed to it (ring audio and inserted silence); hist[0] is frame hist_base. */
    float*         hist;          /* RS_HIST_CAP stereo frames */
    uint32_t       hist_n;
    int64_t        hist_base;
    double         next_pos;      /* input position of the next output frame */
    float*         taps;          /* (RS_PHASES + 1) rows of 2 * hw floats */
    int            hw;            /* kernel half width, input frames */
    uint32_t       taps_src_sr;   /* source rate the kernel was built for, 0 = none */

    float          pkt[EXP_AUDIO_PKT * 2];    /* stereo, still float: each destination converts */
    uint32_t       pkt_fill;
    uint64_t       frames_written;

    /* Video pts are QPC time since t0. Every audio block carries the QPC time it arrived;
       the writer measures where that block lands in the file against that time (absolute
       offset), aligns it once at the start and then trims the resample ratio so it stays
       there (see audio_sync). */
    LONGLONG       t0_qpc;
    LONGLONG       last_qpc;
    double         ema, corr, integ;
    bool           armed;
    volatile LONG  off_us;        /* smoothed absolute A/V offset, microseconds */
    volatile LONG  start_off_us;  /* offset measured on the first block, before aligning */
    volatile LONG  off_valid;
    LONGLONG       last_stamp;
    double         win_max;       /* largest offset of the current window */
    LONGLONG       win_qpc;
    int            win_n;
} AudioOut;

/* Windows error of the last failed call as an HRESULT (never S_OK) */
static HRESULT last_hr(void) {
    DWORD e = GetLastError();
    return e ? HRESULT_FROM_WIN32(e) : E_FAIL;
}

/* Readable reason for a failed write */
static void io_fail(AudioOut* a, const char* what, HRESULT hr, int err) {
    if (a->io_failed) return;
    a->io_failed = true;
    if (hr == (HRESULT)0x80070070L || err == ENOSPC) snprintf(a->io_err, sizeof(a->io_err), "Disk full");
    else if (hr != S_OK)                            snprintf(a->io_err, sizeof(a->io_err), "%s (0x%08lX)", what, (unsigned long)hr);
    else                                            snprintf(a->io_err, sizeof(a->io_err), "%s (errno %d)", what, err);
}

static inline int32_t quantize(float v, uint32_t bits) {
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return (bits == 24u) ? (int32_t)lrintf(v * 8388607.0f) : (int32_t)lrintf(v * 32767.0f);
}

static void audio_flush_packet(AudioOut* a) {
    if (a->pkt_fill == 0u) return;
    if (a->io_failed) { a->pkt_fill = 0u; return; }
    if (a->wav || a->flac || a->avi) {
        bool ok;
        if (a->wav)       ok = rata_wav_write(a->wav, a->pkt, a->pkt_fill);
        else if (a->flac) ok = rata_flac_write(a->flac, a->pkt, a->pkt_fill);
        else {
            uint8_t pcm[EXP_AUDIO_PKT * 2u * 8u];
            size_t n = rata_pcm_convert(&a->avi_conv, a->pkt, a->pkt_fill, pcm);
            ok = rata_avi_audio(a->avi, pcm, n, a->pkt_fill);
        }
        if (!ok) {
            io_fail(a, "Write error", last_hr(), 0);
            a->pkt_fill = 0u;
            return;
        }
        a->frames_written += a->pkt_fill;
        a->pkt_fill = 0u;
        return;
    }
    uint32_t bps = a->bits / 8u;
    DWORD bytes = a->pkt_fill * 2u * bps;
    uint8_t tmp[EXP_AUDIO_PKT * 2u * 3u];
    for (uint32_t i = 0; i < a->pkt_fill * 2u; i++) {
        int32_t v = quantize(a->pkt[i], a->bits);
        tmp[i * bps]      = (uint8_t)(v & 0xFF);
        tmp[i * bps + 1u] = (uint8_t)((v >> 8) & 0xFF);
        if (bps == 3u) tmp[i * bps + 2u] = (uint8_t)((v >> 16) & 0xFF);
    }
    if (a->pcm_cb) {
        a->pcm_cb(a->pcm_user, (const int16_t*)(const void*)tmp, a->pkt_fill, a->frames_written);
    } else if (a->sw) {
        HRESULT hr = E_OUTOFMEMORY;
        IMFMediaBuffer* buf = NULL;
        if (SUCCEEDED(MFCreateMemoryBuffer(bytes, &buf)) && buf) {
            BYTE* ptr = NULL;
            if (SUCCEEDED(hr = IMFMediaBuffer_Lock(buf, &ptr, NULL, NULL))) {
                memcpy(ptr, tmp, bytes);
                IMFMediaBuffer_Unlock(buf);
                IMFMediaBuffer_SetCurrentLength(buf, bytes);
                IMFSample* smp = NULL;
                if (SUCCEEDED(hr = MFCreateSample(&smp)) && smp) {
                    IMFSample_AddBuffer(smp, buf);
                    IMFSample_SetSampleTime(smp, (LONGLONG)((a->frames_written * 10000000ULL) / a->sr));
                    IMFSample_SetSampleDuration(smp, (LONGLONG)(((uint64_t)a->pkt_fill * 10000000ULL) / a->sr));
                    hr = IMFSinkWriter_WriteSample(a->sw, a->stream, smp);
                    IMFSample_Release(smp);
                }
            }
            IMFMediaBuffer_Release(buf);
        }
        if (FAILED(hr)) {
            io_fail(a, "Audio encoder error", hr, 0);
            a->pkt_fill = 0u;
            return;
        }
    }
    a->frames_written += a->pkt_fill;
    a->pkt_fill = 0u;
}

static inline void audio_emit(AudioOut* a, float l, float r) {
    a->pkt[a->pkt_fill * 2u]      = l;
    a->pkt[a->pkt_fill * 2u + 1u] = r;
    if (++a->pkt_fill >= EXP_AUDIO_PKT) audio_flush_packet(a);
}

/* ---- Resampler: Kaiser-windowed sinc, a polyphase table with linear interpolation between
   phases. The cutoff follows the lower of the two rates, so downsampling does not alias.
   Positions are absolute input frames, so the sync code knows where any input frame lands
   in the file (audio_out_time). ---- */
#define RS_ZEROS     48          /* sinc zero crossings on each side of the kernel */
#define RS_PHASES    256
#define RS_MAX_HW    256         /* longest half width (downsampling by more than ~5x) */
#define RS_HIST_CAP  8192u       /* stereo frames */
#define RS_BETA      9.0         /* Kaiser window: ~90 dB stopband */
#define RS_CUTOFF    0.94        /* of the lower Nyquist: flat to ~0.88, stopband at ~1.0 */

static double bessel_i0(double x) {
    double sum = 1.0, term = 1.0, q = x * x / 4.0;
    for (int k = 1; k < 200; k++) {
        term *= q / ((double)k * (double)k);
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}

/* Kernel for src_sr -> a->sr; the history is kept, so the source rate may change mid-file */
static bool rs_setup(AudioOut* a, uint32_t src_sr) {
    if (!a->hist) {
        a->hist = (float*)calloc((size_t)RS_HIST_CAP * 2u, sizeof(float));
        if (!a->hist) return false;
        a->hist_n    = RS_MAX_HW;          /* silence before the first frame */
        a->hist_base = -(int64_t)RS_MAX_HW;
        a->next_pos  = 0.0;
    }
    double r  = (double)src_sr / (double)a->sr;          /* input frames per output frame */
    double fc = (r > 1.0 ? 1.0 / r : 1.0) * RS_CUTOFF;   /* fraction of the input Nyquist */
    int hw = (int)ceil((double)RS_ZEROS / fc);
    if (hw > RS_MAX_HW) hw = RS_MAX_HW;
    int len = 2 * hw;
    float* t = (float*)malloc((size_t)(RS_PHASES + 1) * (size_t)len * sizeof(float));
    if (!t) return false;
    double i0b = bessel_i0(RS_BETA);
    for (int ph = 0; ph <= RS_PHASES; ph++) {
        double frac = (double)ph / (double)RS_PHASES;
        float* row = t + (size_t)ph * (size_t)len;
        double c[2 * RS_MAX_HW], sum = 0.0;
        for (int j = 0; j < len; j++) {
            double x  = (double)(j - hw + 1) - frac;      /* tap distance from the output point */
            double u  = x / (double)hw;
            double w  = (u <= -1.0 || u >= 1.0) ? 0.0 : bessel_i0(RS_BETA * sqrt(1.0 - u * u)) / i0b;
            double sx = 3.14159265358979323846 * fc * x;
            c[j] = ((fabs(sx) < 1e-12) ? 1.0 : sin(sx) / sx) * w;
            sum += c[j];
        }
        for (int j = 0; j < len; j++) row[j] = (float)(c[j] / sum);   /* unity gain at DC */
    }
    free(a->taps);
    a->taps = t;
    a->hw = hw;
    a->taps_src_sr = src_sr;
    return true;
}

/* Emits every output frame the history can complete, then drops history no longer needed */
static void rs_run(AudioOut* a, double ratio) {
    const int hw = a->hw, len = 2 * hw;
    const int64_t end = a->hist_base + (int64_t)a->hist_n;
    for (;;) {
        double  fl = floor(a->next_pos);
        int64_t i0 = (int64_t)fl;
        if (i0 + hw >= end) break;
        double fp = (a->next_pos - fl) * (double)RS_PHASES;
        int    ph = (int)fp;
        if (ph >= RS_PHASES) ph = RS_PHASES - 1;
        float  mu = (float)(fp - (double)ph);
        const float* k0 = a->taps + (size_t)ph * (size_t)len;
        const float* k1 = k0 + len;
        const float* x  = a->hist + (size_t)(i0 - hw + 1 - a->hist_base) * 2u;
        float l = 0.0f, r = 0.0f;
        for (int j = 0; j < len; j++) {
            float c = k0[j] + mu * (k1[j] - k0[j]);
            l += c * x[2 * j];
            r += c * x[2 * j + 1];
        }
        audio_emit(a, l, r);
        a->next_pos += ratio;
    }
    int64_t keep = (int64_t)floor(a->next_pos) - RS_MAX_HW + 1;
    if (keep > a->hist_base) {
        int64_t drop = keep - a->hist_base;
        if (drop > (int64_t)a->hist_n) drop = (int64_t)a->hist_n;
        a->hist_n -= (uint32_t)drop;
        memmove(a->hist, a->hist + (size_t)drop * 2u, (size_t)a->hist_n * 2u * sizeof(float));
        a->hist_base += drop;
    }
}

/* Feeds `n` input frames: from the ring at *ri_io, or silence when ri_io is NULL */
static void rs_feed(AudioOut* a, uint32_t* ri_io, uint64_t n, double ratio) {
    uint32_t ri = ri_io ? *ri_io : 0u;
    const float* rb = a->ring->buf;
    while (n > 0) {
        uint32_t space = RS_HIST_CAP - a->hist_n;
        uint32_t k = (n < (uint64_t)space) ? (uint32_t)n : space;
        float* dst = a->hist + (size_t)a->hist_n * 2u;
        if (!ri_io) {
            memset(dst, 0, (size_t)k * 2u * sizeof(float));
        } else {
            for (uint32_t i = 0; i < k; i++) {
                uint32_t idx = ri & EXP_RING_MASK;
                dst[2u * i]      = rb[idx * 2u];
                dst[2u * i + 1u] = rb[idx * 2u + 1u];
                ri = (ri + 1u) & EXP_RING_MASK;
            }
        }
        a->hist_n += k;
        n -= k;
        rs_run(a, ratio);
    }
    if (ri_io) *ri_io = ri;
}

/* Input frames still inside the kernel reach the file (end of recording) */
static void rs_flush(AudioOut* a) {
    if (a->taps) rs_feed(a, NULL, (uint64_t)a->hw, (double)a->taps_src_sr / (double)a->sr * (1.0 + a->corr));
}

/* File time (s) at which absolute input frame `in_pos` lands */
static double audio_out_time(const AudioOut* a, double in_pos, double ratio) {
    return ((double)(a->frames_written + a->pkt_fill) + (in_pos - a->next_pos) / ratio) / (double)a->sr;
}

/* Absolute A/V sync. `off` is file time minus arrival time of a block (> 0: audio late).
   A block can only arrive late (the audio thread was delayed), never early, so each 0.5 s
   window keeps its largest offset as the measurement. The first block aligns the start
   (silence in front, or the early part dropped); a window that moved more than 10 ms
   (a stall, a device change) or any block past 250 ms is fixed at once; slow drift is
   removed by trimming the resample ratio (at most 0.1%).
   `exact` is false for the bound used while no audio arrives: it may only fill silence. */
#define SYNC_WINDOW_S  0.5
#define SYNC_STEP_S    0.010
static void audio_sync(AudioOut* a, double off, bool exact, LONGLONG now, double qpf,
                       uint32_t src_sr, uint32_t* ri, uint32_t* avail, double ratio) {
    double fix = 0.0;   /* seconds: > 0 insert silence, < 0 drop input */
    if (!a->armed) {
        if (!exact) return;
        InterlockedExchange(&a->start_off_us, (LONG)llround(off * 1e6));
        if (fabs(off) > 0.001) fix = -off;
        a->ema = off + fix;
        a->armed = true;
        a->last_qpc = now;
        a->win_n = 0;
    } else if (off < -0.25 || (exact && off > 0.25)) {
        fix = -off;
        a->ema = 0.0;
        a->corr = 0.0;
        a->win_n = 0;
        if (exact) a->last_qpc = now;
    } else if (exact) {
        if (a->win_n == 0 || off > a->win_max) a->win_max = off;
        if (a->win_n++ == 0) a->win_qpc = now;
        if ((double)(now - a->win_qpc) / qpf >= SYNC_WINDOW_S) {
            double m  = a->win_max;
            double dt = (double)(now - a->last_qpc) / qpf;
            a->win_n = 0;
            a->last_qpc = now;
            if (fabs(m - a->ema) > SYNC_STEP_S) {
                fix = -m;
                a->ema = 0.0;
            } else {
                double k = dt / 2.0;
                if (k > 1.0) k = 1.0;
                a->ema += (m - a->ema) * k;
                a->integ += a->ema * dt / 3600.0;
                if (a->integ >  0.001) a->integ =  0.001;
                if (a->integ < -0.001) a->integ = -0.001;
                double corr = a->ema / 30.0 + a->integ;
                if (corr >  0.001) corr =  0.001;
                if (corr < -0.001) corr = -0.001;
                a->corr = corr;
            }
        }
    }
    if (fix > 0.0) {
        rs_feed(a, NULL, (uint64_t)llround(fix * (double)src_sr), ratio);
    } else if (fix < 0.0) {
        uint64_t n = (uint64_t)llround(-fix * (double)src_sr);
        if (n > *avail) n = *avail;
        *ri = (*ri + (uint32_t)n) & EXP_RING_MASK;
        *avail -= (uint32_t)n;
    }
    if (exact) {
        InterlockedExchange(&a->off_us, (LONG)llround(a->ema * 1e6));
        InterlockedExchange(&a->off_valid, 1);
    }
}

/* End of recording: audio that stopped arriving is completed with silence up to the stop
   time, so every track lasts the whole session */
static void audio_pad_to(AudioOut* a, LONGLONG stop_qpc) {
    if (a->io_failed || !a->taps || stop_qpc <= a->t0_qpc) return;
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    double ratio  = (double)a->taps_src_sr / (double)a->sr * (1.0 + a->corr);
    double in_abs = (double)(a->hist_base + (int64_t)a->hist_n);
    double short_s = (double)(stop_qpc - a->t0_qpc) / (double)freq.QuadPart - audio_out_time(a, in_abs, ratio);
    if (short_s > 0.0) rs_feed(a, NULL, (uint64_t)llround(short_s * (double)a->taps_src_sr), ratio);
}

static void audio_drain(AudioOut* a) {
    if (a->io_failed) return;
    AudioRing* rg = a->ring;
    uint32_t src_sr = (uint32_t)InterlockedCompareExchange(&rg->push_sr, 0, 0);
    if (src_sr < 8000u) src_sr = a->sr;
    if (src_sr != a->taps_src_sr && !rs_setup(a, src_sr)) {
        io_fail(a, "Out of memory", E_OUTOFMEMORY, 0);
        return;
    }
    double ratio = (double)src_sr / (double)a->sr * (1.0 + a->corr);

    LONG     gap = InterlockedCompareExchange(&rg->gap_frames, 0, 0);
    uint32_t ri  = (uint32_t)InterlockedCompareExchange(&rg->r, 0, 0);
    uint32_t wi  = (uint32_t)InterlockedCompareExchange(&rg->w, 0, 0);
    uint32_t avail = (wi - ri) & EXP_RING_MASK;

    /* Measured before consuming, so a start or jump correction lands in front of the block */
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    double   qpf    = (double)freq.QuadPart;
    double   in_abs = (double)(a->hist_base + (int64_t)a->hist_n);
    uint32_t sw;
    LONGLONG sq;
    if (gap <= 0 && ring_read_stamp(rg, &sw, &sq) && sq != a->last_stamp) {
        uint32_t ahead = (sw - ri) & EXP_RING_MASK;
        if (ahead <= avail && sq >= a->t0_qpc) {
            a->last_stamp = sq;
            double off = audio_out_time(a, in_abs + (double)ahead, ratio) - (double)(sq - a->t0_qpc) / qpf;
            audio_sync(a, off, true, now.QuadPart, qpf, src_sr, &ri, &avail, ratio);
        }
    } else if (gap <= 0 && avail == 0u && a->armed) {
        /* Nothing arrived: the next frame lands no earlier than now */
        double off = audio_out_time(a, in_abs, ratio) - (double)(now.QuadPart - a->t0_qpc) / qpf;
        audio_sync(a, off, false, now.QuadPart, qpf, src_sr, &ri, &avail, ratio);
    }

    if (gap > 0) {
        /* Ring overflow: the lost frames become silence at the point they were lost */
        uint32_t gp = (uint32_t)InterlockedCompareExchange(&rg->gap_pos, 0, 0);
        uint32_t before = (gp - ri) & EXP_RING_MASK;
        if (before > avail) before = avail;
        rs_feed(a, &ri, before, ratio);
        avail -= before;
        rs_feed(a, NULL, (uint64_t)gap, ratio);
        InterlockedExchangeAdd(&rg->gap_frames, -gap);
    }
    rs_feed(a, &ri, avail, ratio);
    MemoryBarrier();
    InterlockedExchange(&rg->r, (LONG)ri);
}

/* Our own audio files (WAV with RF64 past 4 GB, FLAC) refresh their header while recording,
   so a crash or power cut leaves a playable file */
#define WAV_HDR_REFRESH 2000u   /* ms */

/* ---------------------------------------------------------------------------------------------
   Files and sessions
   --------------------------------------------------------------------------------------------- */

typedef struct VFrame {
    IMFMediaBuffer* buf;
    LONGLONG        pts;
    LONGLONG        now;
} VFrame;

typedef struct ExportFile {
    struct ExportSession* sess;
    wchar_t        path[MAX_PATH];
    /* Container: MP4 / M4A / MP3 through Media Foundation, or our own AVI, WAV, FLAC */
    bool           is_avi, is_wav, is_flac;
    RataPcmFormat  afmt;          /* WAV / AVI sample format */
    RataDither     dither;
    int            flac_level;
    /* Motion JPEG / uncompressed video (AVI) */
    uint8_t        jpeg_q, jpeg_sub;
    RataJpegEnc*   jpeg;
    uint8_t*       rgb;           /* bottom-up RGB24 frame */
    uint64_t       vslots;        /* frame slots written (constant rate) */

    /* Video (from one Video Encoder run) */
    int            venc;          /* Index into sess->vencs, -1 = none */
    RataVideoCodec vcodec;
    uint32_t       vw, vh, fps, vkbps;
    bool           vlock;         /* FPS Lock: missed grid slots repeat the frame */
    CRITICAL_SECTION vq_lock;
    VFrame         vq[EXP_VQ_LEN];
    int            vq_head, vq_count;
    HANDLE         vq_ev;
    uint64_t       vframes;
    uint64_t       vdropped;

    /* Audio (one ring: an encoder's own, or the session mix) */
    bool           has_audio;
    RataAudioCodec acodec;
    uint32_t       akbps;
    AudioRing      ring;
    int            audio_enc;     /* Encoder node feeding the ring directly, -1 = session mix */
    AudioOut       aout;

    HANDLE         thread;
    volatile LONG  stop;
    volatile LONG  failed;
    char           error[96];
} ExportFile;

typedef struct VencSlot {
    struct ExportSession* sess;
    int            node;
    RataVencRun*   run;
    int            files[EXP_MAX_FILES]; /* Files fed by this encoder */
    int            nfiles;
} VencSlot;

typedef struct ExportSession {
    CRITICAL_SECTION lock;
    volatile LONG  active;        /* Audio thread may push */
    volatile LONG  audio_busy;    /* Audio thread is inside this session */
    bool           running;       /* Between start and the end of finalizing */
    bool           stopping;
    LONGLONG       t0_qpc;
    LONGLONG       stop_qpc;
    int            export_node;

    ExportFile     files[EXP_MAX_FILES];
    int            nfiles;
    VencSlot       vencs[RATA_EXPORT_MAX_FILES];
    int            nvencs;

    /* Single-mode mix of the audio encoders, summed in the audio thread */
    int            mix_file;      /* File index owning the mix ring, -1 = none */
    bool           mix_member[RATA_MAX_NODES];
    float          mix_acc[EXP_MAX_STEP * 2u];

    bool           has_error;
    char           status[160];
} ExportSession;

static ExportSession g_sess[RATA_MAX_NODES];
static bool          g_exp_inited = false;
static LONGLONG      g_qpc_freq   = 1;

void rata_export_init_all(void) {
    if (g_exp_inited) return;
    memset(g_sess, 0, sizeof(g_sess));
    for (int i = 0; i < RATA_MAX_NODES; i++) InitializeCriticalSection(&g_sess[i].lock);
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_qpc_freq = f.QuadPart;
    g_exp_inited = true;
}

/* ---- Names and paths ---- */

static void sanitize_name(const char* in, wchar_t* out, size_t cap) {
    wchar_t w[128] = L"";
    MultiByteToWideChar(CP_UTF8, 0, in ? in : "", -1, w, 128);
    size_t n = 0;
    for (size_t i = 0; w[i] && n + 1 < cap; i++) {
        wchar_t c = w[i];
        if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
        out[n++] = c;
    }
    while (n > 0 && (out[n - 1] == L' ' || out[n - 1] == L'.')) n--;   /* Windows trims these */
    out[n] = L'\0';
}

static void create_dir_tree(const wchar_t* path) {
    wchar_t tmp[MAX_PATH];
    wcsncpy(tmp, path, MAX_PATH - 1);
    tmp[MAX_PATH - 1] = L'\0';
    for (wchar_t* p = tmp + 3; *p; p++) {
        if (*p == L'\\' || *p == L'/') {
            wchar_t ch = *p;
            *p = L'\0';
            CreateDirectoryW(tmp, NULL);
            *p = ch;
        }
    }
    CreateDirectoryW(tmp, NULL);
}

static bool path_taken(const ExportSession* s, int upto, const wchar_t* path) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return true;
    for (int i = 0; i < upto; i++) {
        if (_wcsicmp(s->files[i].path, path) == 0) return true;
    }
    return false;
}

/* dir\name.ext, or dir\name (2).ext ... when taken: never overwrites */
static void make_unique_path(const ExportSession* s, int upto, const wchar_t* dir, const wchar_t* name,
                             const wchar_t* ext, wchar_t* out) {
    _snwprintf(out, MAX_PATH - 1, L"%ls\\%ls%ls", dir, name, ext);
    out[MAX_PATH - 1] = L'\0';
    for (int k = 2; k < 1000 && path_taken(s, upto, out); k++) {
        _snwprintf(out, MAX_PATH - 1, L"%ls\\%ls (%d)%ls", dir, name, k, ext);
        out[MAX_PATH - 1] = L'\0';
    }
}

static void resolve_dir(const RataNode* ex, const RataExportFile* ef, wchar_t* out) {
    const wchar_t* d = ex->exp_same_dir ? ex->exp_dir : (ef ? ef->dir : ex->exp_dir);
    if (d && d[0]) {
        wcsncpy(out, d, MAX_PATH - 1);
        out[MAX_PATH - 1] = L'\0';
    } else {
        rata_screen_default_save_dir(out, MAX_PATH);
    }
}

/* ---- Sections ---- */

static RataExportFile* find_section(RataNode* ex, int enc) {
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; i++) {
        if (ex->exp_files[i].enc_node == enc) return &ex->exp_files[i];
    }
    return NULL;
}

bool rata_export_sync_sections(RataAppState* st, int export_node) {
    if (!st || export_node < 0 || export_node >= RATA_MAX_NODES) return false;
    RataNode* ex = &st->nodes[export_node];
    if (!ex->used || ex->kind != RATA_NODE_EXPORT) return false;
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, export_node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);

    bool changed = false;
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; i++) {
        int e = ex->exp_files[i].enc_node;
        if (e < 0) continue;
        bool connected = false;
        for (int k = 0; k < nv; k++) if (venc[k] == e) connected = true;
        for (int k = 0; k < na; k++) if (aenc[k] == e) connected = true;
        if (!connected) {
            ex->exp_files[i].enc_node = -1;
            ex->exp_files[i].dir[0]   = L'\0';
            ex->exp_files[i].name[0]  = '\0';
            changed = true;
        }
    }
    for (int k = 0; k < nv + na; k++) {
        int e = (k < nv) ? venc[k] : aenc[k - nv];
        if (find_section(ex, e)) continue;
        RataExportFile* slot = find_section(ex, -1);
        if (!slot) break;
        slot->enc_node = e;
        slot->dir[0]   = L'\0';
        slot->name[0]  = '\0';
        changed = true;
    }
    return changed;
}

bool rata_export_check(const RataAppState* st, int export_node, char* msg, size_t cap) {
    if (msg && cap) msg[0] = '\0';
    if (!st || export_node < 0 || export_node >= RATA_MAX_NODES) return false;
    const RataNode* ex = &st->nodes[export_node];
    if (!ex->used || ex->kind != RATA_NODE_EXPORT) return false;
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, export_node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);

    if (nv + na == 0) {
        if (msg) snprintf(msg, cap, "Connect a Video or Audio Encoder");
        return false;
    }
    bool split  = (ex->exp_mode != RATA_EXPORT_SINGLE);
    bool single = (ex->exp_mode != RATA_EXPORT_SPLIT);
    if (single && nv > 1) {
        if (msg) snprintf(msg, cap, "Single file allows only one Video Encoder");
        return false;
    }
    if (single) {
        wchar_t nm[128];
        sanitize_name(ex->exp_mix_name, nm, 128);
        if (!nm[0]) {
            if (msg) snprintf(msg, cap, "Enter a name for the single file");
            return false;
        }
    }
    if (split) {
        for (int k = 0; k < nv + na; k++) {
            int e = (k < nv) ? venc[k] : aenc[k - nv];
            const RataExportFile* ef = NULL;
            for (int i = 0; i < RATA_EXPORT_MAX_FILES; i++) {
                if (ex->exp_files[i].enc_node == e) ef = &ex->exp_files[i];
            }
            wchar_t nm[128] = L"";
            if (ef) sanitize_name(ef->name, nm, 128);
            if (!nm[0]) {
                if (msg) snprintf(msg, cap, "Enter a file name for %s", st->nodes[e].name);
                return false;
            }
        }
    }
    return true;
}

/* ---- Sink writer setup ---- */

static HRESULT mt_set_pair(IMFMediaType* mt, REFGUID k, UINT32 hi, UINT32 lo) {
    return IMFMediaType_SetUINT64(mt, k, ((UINT64)hi << 32) | (UINT64)lo);
}

static uint32_t aac_sr(uint32_t sr)  { return (sr == 44100u || sr == 22050u || sr == 88200u) ? 44100u : 48000u; }
static uint32_t aac_bytes_per_sec(uint32_t kbps) {
    if (kbps <= 104u) return 12000u;   /*  96 kbps */
    if (kbps <= 144u) return 16000u;   /* 128 kbps */
    if (kbps <= 176u) return 20000u;   /* 160 kbps */
    return 24000u;                     /* 192 kbps */
}
static uint32_t mp3_kbps(uint32_t kbps) {
    static const uint32_t allowed[] = { 128u, 160u, 192u, 224u, 256u, 320u };
    uint32_t best = 192u;
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++) {
        if (allowed[i] <= kbps) best = allowed[i];
    }
    return (kbps < 128u) ? 128u : best;
}

static bool add_video_stream(IMFSinkWriter* sw, ExportFile* f, DWORD* out_stream) {
    uint32_t kbps = f->vkbps;
    if (kbps == 0u) {
        double px_scale  = ((double)f->vw * (double)f->vh) / (1920.0 * 1080.0);
        double fps_scale = (double)f->fps / 30.0;
        double est = 8000.0 * px_scale * (0.65 + 0.35 * fps_scale);
        if (f->vcodec == RATA_VCODEC_HEVC) est *= 0.65;
        if (est < 1800.0) est = 1800.0;
        if (est > 35000.0) est = 35000.0;
        kbps = (uint32_t)est;
    }
    IMFMediaType* out = NULL;
    if (FAILED(MFCreateMediaType(&out)) || !out) return false;
    IMFMediaType_SetGUID(out, &kMtMajor, &kTypeVid);
    IMFMediaType_SetGUID(out, &kMtSub, (f->vcodec == RATA_VCODEC_HEVC) ? &kVidHEVC : &kVidH264);
    IMFMediaType_SetUINT32(out, &kMtAvgBr, kbps * 1000u);
    IMFMediaType_SetUINT32(out, &kMtIlace, MFVideoInterlace_Progressive);
    mt_set_pair(out, &kMtFSize, f->vw, f->vh);
    mt_set_pair(out, &kMtFRate, f->fps, 1u);
    mt_set_pair(out, &kMtPAR, 1u, 1u);
    IMFMediaType_SetUINT32(out, &kMtYuvMat, 2u); /* BT.709 */
    IMFMediaType_SetUINT32(out, &kMtNomRng, 2u); /* 16..235 */
    IMFMediaType_SetUINT32(out, &kMtPrim, 2u);
    IMFMediaType_SetUINT32(out, &kMtXfer, 5u);
    HRESULT hr = IMFSinkWriter_AddStream(sw, out, out_stream);
    IMFMediaType_Release(out);
    if (FAILED(hr)) return false;

    IMFMediaType* in = NULL;
    if (FAILED(MFCreateMediaType(&in)) || !in) return false;
    IMFMediaType_SetGUID(in, &kMtMajor, &kTypeVid);
    IMFMediaType_SetGUID(in, &kMtSub, &kVidNV12);
    IMFMediaType_SetUINT32(in, &kMtIlace, MFVideoInterlace_Progressive);
    mt_set_pair(in, &kMtFSize, f->vw, f->vh);
    mt_set_pair(in, &kMtFRate, f->fps, 1u);
    mt_set_pair(in, &kMtPAR, 1u, 1u);
    IMFMediaType_SetUINT32(in, &kMtYuvMat, 2u);
    IMFMediaType_SetUINT32(in, &kMtNomRng, 2u);
    IMFMediaType_SetUINT32(in, &kMtPrim, 2u);
    IMFMediaType_SetUINT32(in, &kMtXfer, 5u);
    hr = IMFSinkWriter_SetInputMediaType(sw, *out_stream, in, NULL);
    IMFMediaType_Release(in);
    return SUCCEEDED(hr);
}

static bool add_audio_stream(IMFSinkWriter* sw, ExportFile* f, DWORD* out_stream) {
    AudioOut* a = &f->aout;
    IMFMediaType* out = NULL;
    if (FAILED(MFCreateMediaType(&out)) || !out) return false;
    IMFMediaType_SetGUID(out, &kMtMajor, &kTypeAud);
    IMFMediaType_SetUINT32(out, &kMtAudSr, a->sr);
    IMFMediaType_SetUINT32(out, &kMtAudCh, 2u);
    switch (f->acodec) {
    case RATA_ACODEC_MP3:
        IMFMediaType_SetGUID(out, &kMtSub, &kAudMP3);
        IMFMediaType_SetUINT32(out, &kMtAudBps, mp3_kbps(f->akbps) * 125u);
        break;

    default:
        IMFMediaType_SetGUID(out, &kMtSub, &kAudAAC);
        IMFMediaType_SetUINT32(out, &kMtAudBits, 16u);
        IMFMediaType_SetUINT32(out, &kMtAudBps, aac_bytes_per_sec(f->akbps));
        break;
    }
    HRESULT hr = IMFSinkWriter_AddStream(sw, out, out_stream);
    IMFMediaType_Release(out);
    if (FAILED(hr)) return false;

    IMFMediaType* in = NULL;
    if (FAILED(MFCreateMediaType(&in)) || !in) return false;
    uint32_t block = 2u * (a->bits / 8u);
    IMFMediaType_SetGUID(in, &kMtMajor, &kTypeAud);
    IMFMediaType_SetGUID(in, &kMtSub, &kAudPCM);
    IMFMediaType_SetUINT32(in, &kMtAudBits, a->bits);
    IMFMediaType_SetUINT32(in, &kMtAudSr, a->sr);
    IMFMediaType_SetUINT32(in, &kMtAudCh, 2u);
    IMFMediaType_SetUINT32(in, &kMtAudBlk, block);
    IMFMediaType_SetUINT32(in, &kMtAudBps, a->sr * block);
    IMFMediaType_SetUINT32(in, &kMtIndep, 1u);
    hr = IMFSinkWriter_SetInputMediaType(sw, *out_stream, in, NULL);
    IMFMediaType_Release(in);
    return SUCCEEDED(hr);
}

static bool path_is_mp4(const wchar_t* path) {
    const wchar_t* ext = wcsrchr(path, L'.');
    return ext && (_wcsicmp(ext, L".mp4") == 0 || _wcsicmp(ext, L".m4a") == 0);
}

static IMFSinkWriter* open_sink_writer_ex(ExportFile* f, DWORD* vstream, const char** why, bool fragmented) {
    IMFAttributes* attr = NULL;
    MFCreateAttributes(&attr, 3);
    if (attr) {
        IMFAttributes_SetUINT32(attr, &kRwHw, 1);
        IMFAttributes_SetUINT32(attr, &kSwNoThrottle, 1);
        if (fragmented) IMFAttributes_SetGUID(attr, &kTcContainer, &kTcFMPEG4);
    }
    IMFSinkWriter* sw = NULL;
    HRESULT hr = MFCreateSinkWriterFromURL(f->path, NULL, attr, &sw);
    if (attr) IMFAttributes_Release(attr);
    if (FAILED(hr) || !sw) { *why = "Cannot create the file"; return NULL; }

    if (f->venc >= 0 && !add_video_stream(sw, f, vstream)) {
        *why = (f->vcodec == RATA_VCODEC_HEVC) ? "HEVC encoder not available" : "H.264 encoder not available";
        IMFSinkWriter_Release(sw);
        return NULL;
    }
    if (f->has_audio && !add_audio_stream(sw, f, &f->aout.stream)) {
        *why = (f->acodec == RATA_ACODEC_MP3) ? "MP3 encoder not available" : "AAC encoder not available";
        IMFSinkWriter_Release(sw);
        return NULL;
    }
    /* Do NOT enable CODECAPI_AVLowLatencyMode: on AMD hardware MFTs it drops frames and
       breaks chroma of reference frames. */
    if (FAILED(IMFSinkWriter_BeginWriting(sw))) {
        *why = "Encoder refused the settings";
        IMFSinkWriter_Release(sw);
        return NULL;
    }
    return sw;
}

static IMFSinkWriter* open_sink_writer(ExportFile* f, DWORD* vstream, const char** why) {
    if (path_is_mp4(f->path)) {
        IMFSinkWriter* sw = open_sink_writer_ex(f, vstream, why, true);
        if (sw) return sw;
        DeleteFileW(f->path);   /* our own empty attempt; retried as a classic MP4 */
    }
    return open_sink_writer_ex(f, vstream, why, false);
}

/* ---- Writer thread ---- */

static bool vq_pop(ExportFile* f, VFrame* out) {
    bool ok = false;
    EnterCriticalSection(&f->vq_lock);
    if (f->vq_count > 0) {
        *out = f->vq[f->vq_head];
        f->vq_head = (f->vq_head + 1) % EXP_VQ_LEN;
        f->vq_count--;
        ok = true;
    }
    LeaveCriticalSection(&f->vq_lock);
    return ok;
}

static HRESULT write_sample(IMFSinkWriter* sw, DWORD vs, IMFMediaBuffer* buf, LONGLONG t, LONGLONG dur, uint64_t* cnt) {
    IMFSample* smp = NULL;
    HRESULT hr = MFCreateSample(&smp);
    if (SUCCEEDED(hr) && smp) {
        IMFSample_AddBuffer(smp, buf);
        IMFSample_SetSampleTime(smp, t);
        IMFSample_SetSampleDuration(smp, dur);
        hr = IMFSinkWriter_WriteSample(sw, vs, smp);
        if (SUCCEEDED(hr)) (*cnt)++;
        IMFSample_Release(smp);
    }
    return hr;
}

/* Marks the file failed with the first reason; producers keep running, the file stops */
static void file_fail(ExportFile* f, const char* msg) {
    if (InterlockedCompareExchange(&f->failed, 0, 0)) return;
    snprintf(f->error, sizeof(f->error), "%s", msg);
    InterlockedExchange(&f->failed, 1);
}

/* Drops queued video and audio until the session stops, so producers never back up */
static void file_discard_until_stop(ExportFile* f) {
    for (;;) {
        bool stopping = InterlockedCompareExchange(&f->stop, 0, 0) != 0;
        VFrame fr;
        while (vq_pop(f, &fr)) IMFMediaBuffer_Release(fr.buf);
        if (f->has_audio) InterlockedExchange(&f->ring.r, InterlockedCompareExchange(&f->ring.w, 0, 0));
        if (stopping) break;
        WaitForSingleObject(f->vq_ev, 50);
    }
}

/* ---- AVI video: Motion JPEG or uncompressed RGB at a constant frame rate ---- */

static inline uint8_t clamp_u8(int v) { return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); }

/* NV12 (BT.709, 16..235) -> bottom-up BGR rows padded to 4 bytes, as BI_RGB wants */
static void nv12_to_rgb24_bu(const uint8_t* y, const uint8_t* uv, int w, int h, uint8_t* out) {
    size_t stride = (size_t)((w * 3 + 3) & ~3);
    for (int j = 0; j < h; ++j) {
        const uint8_t* yr = y + (size_t)j * (size_t)w;
        const uint8_t* cr = uv + (size_t)(j / 2) * (size_t)w;
        uint8_t* o = out + (size_t)(h - 1 - j) * stride;
        for (int i = 0; i < w; ++i) {
            int c = (yr[i] - 16) * 298;
            int u = cr[i & ~1] - 128, v = cr[(i & ~1) + 1] - 128;
            o[i * 3]     = clamp_u8((c + 541 * u + 128) >> 8);
            o[i * 3 + 1] = clamp_u8((c - 55 * u - 136 * v + 128) >> 8);
            o[i * 3 + 2] = clamp_u8((c + 459 * v + 128) >> 8);
        }
        for (size_t k = (size_t)w * 3u; k < stride; ++k) o[k] = 0;
    }
}

/* Frame slot (0, 1, 2 ...) of a time in 100 ns units */
static uint64_t avi_slot(const ExportFile* f, LONGLONG t) {
    if (t <= 0) return 0;
    return (uint64_t)((t * (LONGLONG)f->fps + 5000000LL) / 10000000LL);
}

/* Writes one frame into `count` slots: Motion JPEG repeats the same JPEG (every player and
   editor shows it), uncompressed RGB repeats with empty chunks (6 MB a copy otherwise) */
static HRESULT avi_put_frame(ExportFile* f, RataAviWriter* avi, IMFMediaBuffer* buf, uint64_t count) {
    if (count == 0u) return S_OK;
    BYTE* p = NULL;
    DWORD len = 0;
    if (FAILED(IMFMediaBuffer_Lock(buf, &p, NULL, &len))) return E_FAIL;
    size_t px = (size_t)f->vw * (size_t)f->vh;
    HRESULT hr = S_OK;
    if (len < px * 3u / 2u) {
        hr = E_UNEXPECTED;
    } else if (f->jpeg) {
        const uint8_t* j = NULL;
        size_t n = rata_jpeg_encode_nv12(f->jpeg, p, (int)f->vw, p + px, (int)f->vw, &j);
        if (n == 0u) hr = E_OUTOFMEMORY;
        for (uint64_t k = 0; SUCCEEDED(hr) && k < count; ++k) {
            if (rata_avi_video(avi, j, n, true)) f->vframes++;
            else hr = last_hr();
        }
    } else {
        nv12_to_rgb24_bu(p, p + px, (int)f->vw, (int)f->vh, f->rgb);
        size_t bytes = (size_t)((f->vw * 3u + 3u) & ~3u) * f->vh;
        if (rata_avi_video(avi, f->rgb, bytes, true)) f->vframes++;
        else hr = last_hr();
        for (uint64_t k = 1; SUCCEEDED(hr) && k < count; ++k) {
            if (rata_avi_video_repeat(avi)) f->vframes++;
            else hr = last_hr();
        }
    }
    IMFMediaBuffer_Unlock(buf);
    f->vslots += count;
    return hr;
}

/* Opens our own container for the file; false with a reason */
static bool open_own_writer(ExportFile* f, RataAviWriter** avi, const char** why) {
    AudioOut* a = &f->aout;
    if (f->is_avi) {
        RataAviConfig c;
        memset(&c, 0, sizeof(c));
        c.has_video = f->venc >= 0;
        c.vcodec    = (f->vcodec == RATA_VCODEC_RAW) ? RATA_AVI_RGB24 : RATA_AVI_MJPEG;
        c.width     = (int)f->vw;
        c.height    = (int)f->vh;
        c.fps_num   = f->fps ? f->fps : 30u;
        c.fps_den   = 1u;
        c.has_audio = f->has_audio;
        c.rate      = a->sr;
        c.channels  = 2;
        c.afmt      = f->afmt;
        if (c.has_video) {
            if (c.vcodec == RATA_AVI_MJPEG) {
                f->jpeg = rata_jpeg_create((int)f->vw, (int)f->vh, f->jpeg_q, (RataJpegSub)f->jpeg_sub, 0);
                if (!f->jpeg) { *why = "Out of memory"; return false; }
            } else {
                f->rgb = (uint8_t*)malloc((size_t)((f->vw * 3u + 3u) & ~3u) * f->vh);
                if (!f->rgb) { *why = "Out of memory"; return false; }
            }
        }
        *avi = rata_avi_open(f->path, &c);
        if (!*avi) { *why = "Cannot create the file"; return false; }
        if (f->has_audio) {
            a->avi = *avi;
            rata_pcm_conv_init(&a->avi_conv, f->afmt, f->dither, 2);
        }
        return true;
    }
    if (f->is_wav) {
        a->wav = rata_wav_open(f->path, a->sr, 2, f->afmt, f->dither);
        if (!a->wav) { *why = "Cannot create the file"; return false; }
        return true;
    }
    RataFlacParams fp = rata_flac_level(f->flac_level);
    a->flac = rata_flac_open(f->path, a->sr, 2, f->afmt == RATA_PCM_S16 ? 16 : 24, &fp, f->dither);
    if (!a->flac) { *why = "Cannot create the file"; return false; }
    return true;
}

static DWORD WINAPI file_writer_thread(LPVOID param) {
    ExportFile* f = (ExportFile*)param;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);

    IMFSinkWriter* sw = NULL;
    RataAviWriter* avi = NULL;
    DWORD vstream = 0;
    const char* why = "Media Foundation unavailable";
    bool own = f->is_avi || f->is_wav || f->is_flac;
    bool opened = false;
    if (own) {
        opened = open_own_writer(f, &avi, &why);
        f->aout.wav_hdr_ms = GetTickCount();
    } else if (SUCCEEDED(hr_mf)) {
        sw = open_sink_writer(f, &vstream, &why);
        f->aout.sw = sw;
        opened = sw != NULL;
    }
    if (!opened) {
        file_fail(f, why);
        file_discard_until_stop(f);
        if (avi) rata_avi_close(avi);
        if (SUCCEEDED(hr_mf)) MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 1;
    }

    LONGLONG frame_dur = 10000000LL / (LONGLONG)(f->fps ? f->fps : 30u);
    LONGLONG last_pts  = -1;
    IMFMediaBuffer* pend_buf = NULL;
    LONGLONG pend_pts = 0;
    bool locked = f->vlock;
    HRESULT vhr = S_OK;   /* first video write failure */

    for (;;) {
        bool stopping = InterlockedCompareExchange(&f->stop, 0, 0) != 0;
        VFrame fr;
        bool any = false;
        while (vq_pop(f, &fr)) {
            any = true;
            LONGLONG pts = fr.pts;
            /* The first frame covers the encoder start-up from t0: a video-only file would
               otherwise be rebased to its first frame and drift from the split audio files */
            if (last_pts < 0) pts = 0;
            if (pts <= last_pts) pts = last_pts + 1000LL;
            last_pts = pts;
            if (pend_buf) {
                if (avi) {
                    /* AVI has a constant frame rate: the frame fills the slots up to the next
                       one (none when a newer frame replaced it within the same slot) */
                    uint64_t end = avi_slot(f, pts);
                    HRESULT hr = avi_put_frame(f, avi, pend_buf, end > f->vslots ? end - f->vslots : 0u);
                    if (FAILED(hr) && SUCCEEDED(vhr)) vhr = hr;
                } else {
                    /* A frame is written when the next arrives, so it carries its real
                       duration; with FPS Lock missed grid slots repeat the frame. */
                    LONGLONG gap = pts - pend_pts;
                    if (locked && gap > frame_dur + frame_dur / 2) {
                        for (uint64_t k = 0;; k++) {
                            LONGLONG t0 = pend_pts + (LONGLONG)((k * 10000000ULL) / f->fps);
                            if (k > 0 && t0 + frame_dur / 2 > pts) break;
                            LONGLONG t1 = pend_pts + (LONGLONG)(((k + 1) * 10000000ULL) / f->fps);
                            if (t1 > pts) t1 = pts;
                            HRESULT hr = write_sample(sw, vstream, pend_buf, t0, t1 - t0, &f->vframes);
                            if (FAILED(hr) && SUCCEEDED(vhr)) vhr = hr;
                        }
                    } else {
                        HRESULT hr = write_sample(sw, vstream, pend_buf, pend_pts, gap, &f->vframes);
                        if (FAILED(hr) && SUCCEEDED(vhr)) vhr = hr;
                    }
                }
                IMFMediaBuffer_Release(pend_buf);
            }
            pend_buf = fr.buf;
            pend_pts = pts;
            if (f->has_audio) audio_drain(&f->aout);
        }
        if (f->has_audio) audio_drain(&f->aout);
        if (f->aout.wav && !f->aout.io_failed && (DWORD)(GetTickCount() - f->aout.wav_hdr_ms) >= WAV_HDR_REFRESH) {
            /* Keeps the header true, so a crash or power cut leaves a playable file */
            f->aout.wav_hdr_ms = GetTickCount();
            if (!rata_wav_refresh(f->aout.wav)) io_fail(&f->aout, "Write error", last_hr(), 0);
        }
        if (FAILED(vhr) || f->aout.io_failed) {
            char msg[96];
            if (f->aout.io_failed)                snprintf(msg, sizeof(msg), "%s", f->aout.io_err);
            else if (vhr == (HRESULT)0x80070070L) snprintf(msg, sizeof(msg), "Disk full");
            else if (avi)                         snprintf(msg, sizeof(msg), "Write error (0x%08lX)", (unsigned long)vhr);
            else                                  snprintf(msg, sizeof(msg), "Video encoder error (0x%08lX)", (unsigned long)vhr);
            file_fail(f, msg);
            file_discard_until_stop(f);
            break;
        }
        if (stopping && !any) break;
        WaitForSingleObject(f->vq_ev, 8);
    }

    bool failed = InterlockedCompareExchange(&f->failed, 0, 0) != 0;
    if (pend_buf) {
        if (!failed) {
            HRESULT hr;
            if (avi) {
                /* the last frame lasts until the stop, like the audio */
                LONGLONG stop_t = (f->sess->stop_qpc - f->sess->t0_qpc) * 10000000LL / g_qpc_freq;
                uint64_t end = avi_slot(f, stop_t);
                if (end <= f->vslots) end = f->vslots + 1u;
                hr = avi_put_frame(f, avi, pend_buf, end - f->vslots);
            } else {
                hr = write_sample(sw, vstream, pend_buf, pend_pts, frame_dur, &f->vframes);
            }
            if (FAILED(hr)) file_fail(f, hr == (HRESULT)0x80070070L ? "Disk full" : (avi ? "Write error" : "Video encoder error"));
        }
        IMFMediaBuffer_Release(pend_buf);
    }
    if (f->has_audio && !failed) {
        audio_drain(&f->aout);
        audio_pad_to(&f->aout, f->sess->stop_qpc);
        rs_flush(&f->aout);
        audio_flush_packet(&f->aout);
        if (f->aout.io_failed) file_fail(f, f->aout.io_err);
    }
    if (sw) {
        /* Finalized even after a failure: whatever was written stays as playable as possible */
        HRESULT hr = IMFSinkWriter_Finalize(sw);
        if (FAILED(hr)) {
            char msg[96];
            snprintf(msg, sizeof(msg), hr == (HRESULT)0x80070070L ? "Disk full" : "Cannot finalize the file (0x%08lX)",
                     (unsigned long)hr);
            file_fail(f, msg);
        }
        IMFSinkWriter_Release(sw);
    }
    /* Our own containers: indexes and sizes are written now (also after a failure) */
    bool closed_ok = true;
    if (avi)          closed_ok = rata_avi_close(avi);
    if (f->aout.wav)  closed_ok = rata_wav_close(f->aout.wav) && closed_ok;
    if (f->aout.flac) closed_ok = rata_flac_close(f->aout.flac) && closed_ok;
    f->aout.avi = NULL;
    f->aout.wav = NULL;
    f->aout.flac = NULL;
    if (!closed_ok) file_fail(f, "Cannot finalize the file");
    if (f->jpeg) { rata_jpeg_destroy(f->jpeg); f->jpeg = NULL; }
    free(f->rgb);
    f->rgb = NULL;
    if (SUCCEEDED(hr_mf)) MFShutdown();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}
/* Video Encoder thread: hand the frame to every file it feeds */
static void on_venc_frame(void* user, void* mf_buffer, int64_t pts, int64_t now) {
    VencSlot* vs = (VencSlot*)user;
    ExportSession* s = vs->sess;
    for (int i = 0; i < vs->nfiles; i++) {
        ExportFile* f = &s->files[vs->files[i]];
        EnterCriticalSection(&f->vq_lock);
        if (f->vq_count < EXP_VQ_LEN) {
            int slot = (f->vq_head + f->vq_count) % EXP_VQ_LEN;
            f->vq[slot].buf = (IMFMediaBuffer*)mf_buffer;
            f->vq[slot].pts = pts;
            f->vq[slot].now = now;
            IMFMediaBuffer_AddRef((IMFMediaBuffer*)mf_buffer);
            f->vq_count++;
        } else {
            f->vdropped++;    /* Encoder far behind: drop rather than block the capture */
        }
        LeaveCriticalSection(&f->vq_lock);
        SetEvent(f->vq_ev);
    }
}

/* ---- Session start / stop ---- */

static void file_free(ExportFile* f) {
    if (f->vq_ev) { CloseHandle(f->vq_ev); f->vq_ev = NULL; }
    VFrame fr;
    while (vq_pop(f, &fr)) IMFMediaBuffer_Release(fr.buf);
    DeleteCriticalSection(&f->vq_lock);
    if (f->ring.buf) { free(f->ring.buf); f->ring.buf = NULL; }
    free(f->aout.hist);  f->aout.hist = NULL;
    free(f->aout.taps);  f->aout.taps = NULL;
    if (f->thread) { CloseHandle(f->thread); f->thread = NULL; }
}

static void session_release(ExportSession* s) {
    for (int i = 0; i < s->nfiles; i++) file_free(&s->files[i]);
    s->nfiles = 0;
    s->nvencs = 0;
    s->running = false;
    s->stopping = false;
}

static int add_file(ExportSession* s) {
    if (s->nfiles >= EXP_MAX_FILES) return -1;
    int i = s->nfiles++;
    ExportFile* f = &s->files[i];
    memset(f, 0, sizeof(*f));
    f->sess = s;
    f->venc = -1;
    f->audio_enc = -1;
    InitializeCriticalSection(&f->vq_lock);
    f->vq_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    return i;
}

static int venc_slot_for(ExportSession* s, int node) {
    for (int i = 0; i < s->nvencs; i++) if (s->vencs[i].node == node) return i;
    if (s->nvencs >= RATA_EXPORT_MAX_FILES) return -1;
    VencSlot* v = &s->vencs[s->nvencs];
    memset(v, 0, sizeof(*v));
    v->sess = s;
    v->node = node;
    return s->nvencs++;
}

static void file_set_video(ExportSession* s, ExportFile* f, int fi, const RataNode* enc, int enc_node) {
    int v = venc_slot_for(s, enc_node);
    if (v < 0) return;
    f->venc   = v;
    f->vcodec = enc->venc_codec;
    rata_screen_resolve_dims(enc, &f->vw, &f->vh);
    f->fps    = (enc->scr_fps < 5u) ? 5u : (enc->scr_fps > 120u ? 120u : enc->scr_fps);
    f->vkbps  = enc->scr_bitrate_kbps;
    f->vlock  = enc->scr_fps_lock;
    f->is_avi = rata_video_codec_is_avi(f->vcodec);
    f->jpeg_q = (enc->venc_jpeg_q >= 1u && enc->venc_jpeg_q <= 100u) ? enc->venc_jpeg_q : 90u;
    f->jpeg_sub = enc->venc_jpeg_sub < 3u ? enc->venc_jpeg_sub : 1u;
    s->vencs[v].files[s->vencs[v].nfiles++] = fi;
}

/* container: the audio file of the encoder's own format (0), the AAC track of an MP4 (1)
   or the PCM track of an AVI (2) */
#define AUDIO_OWN_FILE 0
#define AUDIO_IN_MP4   1
#define AUDIO_IN_AVI   2
static bool file_set_audio(ExportFile* f, const RataNode* enc, int enc_node, int container) {
    f->has_audio = true;
    f->audio_enc = enc_node;
    f->acodec    = (container == AUDIO_IN_MP4) ? RATA_ACODEC_AAC : enc->aenc_codec;
    f->akbps     = enc->aenc_bitrate_kbps;
    f->aout.ring = &f->ring;
    uint32_t sr  = enc->aenc_sample_rate ? enc->aenc_sample_rate : 48000u;
    bool lossy   = container != AUDIO_IN_AVI && (f->acodec == RATA_ACODEC_AAC || f->acodec == RATA_ACODEC_MP3);
    f->aout.sr   = lossy ? aac_sr(sr) : sr;
    f->aout.bits = 16u;
    f->afmt      = (enc->aenc_fmt < RATA_PCM_COUNT) ? (RataPcmFormat)enc->aenc_fmt : RATA_PCM_S24;
    f->dither    = (enc->aenc_dither < RATA_DITHER_COUNT) ? (RataDither)enc->aenc_dither : RATA_DITHER_TPDF;
    f->flac_level = enc->aenc_flac_level <= 8u ? enc->aenc_flac_level : 5;
    if (container == AUDIO_OWN_FILE) {
        f->is_wav  = (f->acodec == RATA_ACODEC_WAV);
        f->is_flac = (f->acodec == RATA_ACODEC_FLAC);
        if (f->is_flac && f->afmt > RATA_PCM_S24) f->afmt = RATA_PCM_S24;
    }
    f->ring.buf  = (float*)calloc((size_t)EXP_RING_FRAMES * 2u, sizeof(float));
    return f->ring.buf != NULL;
}

bool rata_export_start(int export_node, const RataAppState* st, char* msg, size_t cap) {
    if (!g_exp_inited) rata_export_init_all();
    if (msg && cap) msg[0] = '\0';
    if (!rata_export_check(st, export_node, msg, cap)) return false;
    ExportSession* s = &g_sess[export_node];
    if (rata_export_is_recording(export_node) || s->running) {
        if (msg) snprintf(msg, cap, "Still finishing the previous files");
        return false;
    }

    const RataNode* ex = &st->nodes[export_node];
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, export_node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);

    EnterCriticalSection(&s->lock);
    s->nfiles = 0;
    s->nvencs = 0;
    s->mix_file = -1;
    memset(s->mix_member, 0, sizeof(s->mix_member));
    memset(s->mix_acc, 0, sizeof(s->mix_acc));
    s->export_node = export_node;
    s->has_error = false;
    s->stopping = false;
    s->status[0] = '\0';
    LeaveCriticalSection(&s->lock);

    bool ok = true;
    bool split  = (ex->exp_mode != RATA_EXPORT_SINGLE);
    bool single = (ex->exp_mode != RATA_EXPORT_SPLIT);

    if (split) {
        for (int k = 0; k < nv + na && ok; k++) {
            int e = (k < nv) ? venc[k] : aenc[k - nv];
            const RataNode* en = &st->nodes[e];
            const RataExportFile* ef = NULL;
            for (int i = 0; i < RATA_EXPORT_MAX_FILES; i++) if (ex->exp_files[i].enc_node == e) ef = &ex->exp_files[i];
            int fi = add_file(s);
            if (fi < 0) { ok = false; break; }
            ExportFile* f = &s->files[fi];
            wchar_t dir[MAX_PATH], name[128];
            resolve_dir(ex, ef, dir);
            sanitize_name(ef ? ef->name : "", name, 128);
            create_dir_tree(dir);
            if (k < nv) {
                file_set_video(s, f, fi, en, e);
                make_unique_path(s, fi, dir, name, rata_video_codec_ext(f->vcodec), f->path);
            } else {
                ok = file_set_audio(f, en, e, AUDIO_OWN_FILE);
                make_unique_path(s, fi, dir, name, rata_audio_codec_ext(f->acodec), f->path);
            }
        }
    }
    if (single && ok) {
        int fi = add_file(s);
        if (fi < 0) ok = false;
        else {
            ExportFile* f = &s->files[fi];
            wchar_t dir[MAX_PATH], name[128];
            resolve_dir(ex, NULL, dir);
            sanitize_name(ex->exp_mix_name, name, 128);
            create_dir_tree(dir);
            if (nv > 0) file_set_video(s, f, fi, &st->nodes[venc[0]], venc[0]);
            if (na > 0) {
                /* Mixed track: settings of the first audio encoder. With video it is the AAC
                   track of an MP4, or a PCM track (the encoder's sample format) in an AVI. */
                int cont = nv == 0 ? AUDIO_OWN_FILE : (f->is_avi ? AUDIO_IN_AVI : AUDIO_IN_MP4);
                ok = file_set_audio(f, &st->nodes[aenc[0]], -1, cont);
                f->audio_enc = -1;
                s->mix_file = fi;
                for (int k = 0; k < na; k++) s->mix_member[aenc[k]] = true;
            }
            const wchar_t* ext = (nv > 0) ? rata_video_codec_ext(f->vcodec) : rata_audio_codec_ext(f->acodec);
            make_unique_path(s, fi, dir, name, ext, f->path);
        }
    }
    if (!ok) {
        session_release(s);
        if (msg) snprintf(msg, cap, "Out of memory");
        return false;
    }

    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    s->t0_qpc = t0.QuadPart;
    for (int i = 0; i < s->nfiles; i++) s->files[i].aout.t0_qpc = s->t0_qpc;

    /* Writers first (they open the files), then the producers */
    for (int i = 0; i < s->nfiles; i++) {
        s->files[i].thread = CreateThread(NULL, 0, file_writer_thread, &s->files[i], 0, NULL);
    }
    for (int v = 0; v < s->nvencs; v++) {
        s->vencs[v].run = rata_venc_start(s->vencs[v].node, st, s->t0_qpc, on_venc_frame, &s->vencs[v]);
        if (!s->vencs[v].run) {
            s->has_error = true;
            snprintf(s->status, sizeof(s->status), "Cannot start %s", st->nodes[s->vencs[v].node].name);
        }
    }
    s->running = true;
    MemoryBarrier();
    InterlockedExchange(&s->active, 1);
    if (!s->has_error) {
        snprintf(s->status, sizeof(s->status), "Recording %d file%s", s->nfiles, s->nfiles == 1 ? "" : "s");
    }
    return true;
}

void rata_export_stop(int export_node) {
    if (!g_exp_inited || export_node < 0 || export_node >= RATA_MAX_NODES) return;
    ExportSession* s = &g_sess[export_node];
    if (!s->running || s->stopping) return;
    s->stopping = true;
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    s->stop_qpc = q.QuadPart;
    /* Producers stop first so the writers see every last frame and block */
    InterlockedExchange(&s->active, 0);
    for (int spin = 0; spin < 2000 && InterlockedCompareExchange(&s->audio_busy, 0, 0); spin++) Sleep(0);
    for (int v = 0; v < s->nvencs; v++) {
        rata_venc_stop(s->vencs[v].run);
        s->vencs[v].run = NULL;
    }
    for (int i = 0; i < s->nfiles; i++) {
        InterlockedExchange(&s->files[i].stop, 1);
        SetEvent(s->files[i].vq_ev);
    }
    snprintf(s->status, sizeof(s->status), "Finishing files...");
}

/* Reaps a stopped session once all writers have finished. */
static void session_reap(ExportSession* s) {
    if (!s->running || !s->stopping) return;
    for (int i = 0; i < s->nfiles; i++) {
        if (s->files[i].thread && WaitForSingleObject(s->files[i].thread, 0) != WAIT_OBJECT_0) return;
    }
    int failed = 0;
    uint64_t lost = 0;
    char first_err[96] = "";
    for (int i = 0; i < s->nfiles; i++) {
        ExportFile* f = &s->files[i];
        if (f->failed) {
            if (!failed) snprintf(first_err, sizeof(first_err), "%s", f->error);
            failed++;
        }
        if (f->has_audio) lost += (uint64_t)f->ring.dropped_total;
    }
    int n = s->nfiles;
    if (failed) {
        s->has_error = true;
        snprintf(s->status, sizeof(s->status), "%d of %d file%s failed: %s", failed, n, n == 1 ? "" : "s", first_err);
    } else if (lost > 0) {
        snprintf(s->status, sizeof(s->status), "Saved %d file%s (%.1f s audio lost -> silence)",
                 n, n == 1 ? "" : "s", (double)lost / 48000.0);
    } else {
        snprintf(s->status, sizeof(s->status), "Saved %d file%s", n, n == 1 ? "" : "s");
    }
    session_release(s);
}

bool rata_export_is_recording(int export_node) {
    if (!g_exp_inited || export_node < 0 || export_node >= RATA_MAX_NODES) return false;
    ExportSession* s = &g_sess[export_node];
    session_reap(s);
    return s->running && !s->stopping;
}

void rata_export_get_status(int export_node, RataExportStatus* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!g_exp_inited || export_node < 0 || export_node >= RATA_MAX_NODES) return;
    ExportSession* s = &g_sess[export_node];
    session_reap(s);
    out->recording = s->running && !s->stopping;
    out->finishing = s->running && s->stopping;
    out->num_files = s->nfiles;
    bool any_failed = false;
    if (s->running) {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        LONGLONG end = s->stopping ? s->stop_qpc : q.QuadPart;
        out->elapsed_ms = (uint64_t)((end - s->t0_qpc) * 1000LL / g_qpc_freq);
        for (int v = 0; v < s->nvencs; v++) {
            if (!s->vencs[v].run) continue;
            if (rata_venc_uses_gpu(s->vencs[v].run)) out->gpu_encoders++;
            else                                     out->cpu_encoders++;
        }
        for (int i = 0; i < s->nfiles && s->nvencs > 0; i++) {
            AudioOut* a = &s->files[i].aout;
            if (!s->files[i].has_audio || !InterlockedCompareExchange(&a->off_valid, 0, 0)) continue;
            int off = (int)InterlockedCompareExchange(&a->off_us, 0, 0);
            if (!out->av_valid || abs(off) > abs(out->av_offset_us)) {
                out->av_offset_us = off;
                out->av_start_us  = (int)InterlockedCompareExchange(&a->start_off_us, 0, 0);
            }
            out->av_valid = true;
        }
        for (int i = 0; i < s->nfiles; i++) {
            if (InterlockedCompareExchange(&s->files[i].failed, 0, 0)) {
                any_failed = true;
                if (!s->stopping) snprintf(s->status, sizeof(s->status), "Failed: %s", s->files[i].error);
            }
        }
    }
    out->has_error = s->has_error || any_failed;
    snprintf(out->status_text, sizeof(out->status_text), "%s", s->status);
}

void rata_export_update_live(const RataAppState* st) {
    rata_stream_update_live(st);   /* live Stream nodes follow the same graph changes */
    if (!g_exp_inited || !st) return;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        ExportSession* s = &g_sess[i];
        if (!s->running || s->stopping) continue;
        for (int v = 0; v < s->nvencs; v++) {
            /* A deleted encoder keeps recording its last sources; a node that reuses the slot
               is not it, so it does not take over */
            const RataNode* en = &st->nodes[s->vencs[v].node];
            if (s->vencs[v].run && en->used && en->kind == RATA_NODE_VIDEO_ENC) rata_venc_update_live(s->vencs[v].run, st);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
   Live audio feeds (Stream nodes): the same ring, resampler and A/V sync as a file track,
   delivering 16-bit packets to a callback instead of a writer
   --------------------------------------------------------------------------------------------- */
#define FEED_MAX 16
struct RataAudioFeed {
    int           slot;
    int           enc_node;
    AudioRing     ring;
    AudioOut      out;
};
static RataAudioFeed* volatile g_feeds[FEED_MAX];
static volatile LONG           g_feed_busy[FEED_MAX];   /* audio thread inside slot i: set before reading it */

RataAudioFeed* rata_audio_feed_create(int enc_node, uint32_t out_sr, int64_t t0_qpc,
                                      void (*cb)(void*, const int16_t*, uint32_t, uint64_t), void* user) {
    if (enc_node < 0 || enc_node >= RATA_MAX_NODES || !cb) return NULL;
    RataAudioFeed* f = (RataAudioFeed*)calloc(1, sizeof(RataAudioFeed));
    if (!f) return NULL;
    f->enc_node     = enc_node;
    f->ring.buf     = (float*)calloc((size_t)EXP_RING_FRAMES * 2u, sizeof(float));
    f->out.ring     = &f->ring;
    f->out.sr       = out_sr;
    f->out.bits     = 16u;
    f->out.t0_qpc   = (LONGLONG)t0_qpc;
    f->out.pcm_cb   = cb;
    f->out.pcm_user = user;
    if (!f->ring.buf) { free(f); return NULL; }
    for (int i = 0; i < FEED_MAX; i++) {
        f->slot = i;
        if (InterlockedCompareExchangePointer((PVOID volatile*)&g_feeds[i], f, NULL) == NULL) return f;
    }
    free(f->ring.buf);
    free(f);
    return NULL;
}

void rata_audio_feed_drain(RataAudioFeed* f) {
    if (f && !f->out.io_failed) audio_drain(&f->out);
}

void rata_audio_feed_destroy(RataAudioFeed* f) {
    if (!f) return;
    InterlockedCompareExchangePointer((PVOID volatile*)&g_feeds[f->slot], NULL, f);
    while (InterlockedCompareExchange(&g_feed_busy[f->slot], 0, 0)) Sleep(0);   /* a push in flight ends */
    free(f->ring.buf);
    free(f->out.hist);
    free(f->out.taps);
    free(f);
}

static void feeds_push(int enc_node, const float* lr, uint32_t frames, uint32_t sr, bool muted) {
    for (int i = 0; i < FEED_MAX; i++) {
        if (!g_feeds[i]) continue;
        InterlockedExchange(&g_feed_busy[i], 1);
        /* destroy() clears the slot, then waits for busy to drop: a feed read here stays valid */
        RataAudioFeed* f = (RataAudioFeed*)InterlockedCompareExchangePointer((PVOID volatile*)&g_feeds[i], NULL, NULL);
        if (f && f->enc_node == enc_node) ring_push(&f->ring, lr, frames, sr, muted);
        InterlockedExchange(&g_feed_busy[i], 0);
    }
}

void rata_export_push_audio(int enc_node, const float* lr, uint32_t frames, uint32_t sr, bool muted) {
    if (enc_node < 0 || enc_node >= RATA_MAX_NODES || frames == 0u || frames > EXP_MAX_STEP) return;
    feeds_push(enc_node, lr, frames, sr, muted);
    if (!g_exp_inited) return;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        ExportSession* s = &g_sess[i];
        if (!InterlockedCompareExchange(&s->active, 0, 0)) continue;
        InterlockedExchange(&s->audio_busy, 1);
        if (InterlockedCompareExchange(&s->active, 0, 0)) {
            for (int k = 0; k < s->nfiles; k++) {
                ExportFile* f = &s->files[k];
                if (f->has_audio && f->audio_enc == enc_node) ring_push(&f->ring, lr, frames, sr, muted);
            }
            if (s->mix_file >= 0 && s->mix_member[enc_node] && !muted && lr) {
                for (uint32_t n = 0; n < frames * 2u; n++) s->mix_acc[n] += lr[n];
            }
        }
        InterlockedExchange(&s->audio_busy, 0);
    }
}

void rata_export_audio_step_end(uint32_t frames, uint32_t sr) {
    if (!g_exp_inited || frames == 0u || frames > EXP_MAX_STEP) return;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        ExportSession* s = &g_sess[i];
        if (!InterlockedCompareExchange(&s->active, 0, 0)) continue;
        InterlockedExchange(&s->audio_busy, 1);
        if (InterlockedCompareExchange(&s->active, 0, 0) && s->mix_file >= 0) {
            ring_push(&s->files[s->mix_file].ring, s->mix_acc, frames, sr, false);
            memset(s->mix_acc, 0, frames * 2u * sizeof(float));
        }
        InterlockedExchange(&s->audio_busy, 0);
    }
}

void rata_export_shutdown_all(void) {
    if (!g_exp_inited) return;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        ExportSession* s = &g_sess[i];
        if (!s->running) continue;
        rata_export_stop(i);
        /* Give the writers time to finalize so the files stay playable */
        for (int k = 0; k < s->nfiles; k++) {
            if (s->files[k].thread) WaitForSingleObject(s->files[k].thread, 15000);
        }
        session_reap(s);
    }
}
