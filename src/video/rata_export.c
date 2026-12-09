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
#include "common/rata_text.h"
#include "media/rata_avi.h"
#include "media/rata_flac.h"
#include "media/rata_gif.h"
#include "media/rata_hdr.h"
#include "media/rata_image.h"
#include "media/rata_jpeg.h"
#include "media/rata_mp4.h"
#include "media/rata_wav.h"
#include "stream/rata_avenc.h"
#include "stream/rata_videnc.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------
   Media Foundation identifiers for MP3 (file-local, MinGW headers lack some of them)
   --------------------------------------------------------------------------------------------- */

#define MF_GUID_FOURCC(fcc) { (fcc), 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } }
static const GUID kAudMP3   = MF_GUID_FOURCC(0x00000055);
static const GUID kAudPCM   = MF_GUID_FOURCC(0x00000001);
static const GUID kTypeAud  = MF_GUID_FOURCC(0x73647561);
static const GUID kMtMajor  = { 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
static const GUID kMtSub    = { 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
static const GUID kMtAudCh  = { 0x37e48bf5, 0x645e, 0x4c5b, { 0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a } };
static const GUID kMtAudSr  = { 0x5faeeae7, 0x0290, 0x4c31, { 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba } };
static const GUID kMtAudBits= { 0xf2deb57f, 0x40fa, 0x4764, { 0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69 } };
static const GUID kMtAudBps = { 0x1aab75c8, 0xcfef, 0x451c, { 0xab, 0x95, 0xac, 0x03, 0x4b, 0x8e, 0x17, 0x31 } };
static const GUID kMtAudBlk = { 0x322de230, 0x9eeb, 0x43bd, { 0xab, 0x7a, 0xff, 0x41, 0x22, 0x51, 0x54, 0x1d } };
static const GUID kMtIndep  = { 0xc9173739, 0x5e56, 0x461c, { 0xb7, 0x13, 0x46, 0xfb, 0x99, 0x5c, 0xb9, 0x5f } };
static const GUID kSwNoThrottle = { 0x08b845d8, 0x2b74, 0x4afe, { 0x9d, 0x53, 0xbe, 0x16, 0xd2, 0xd5, 0xae, 0x4f } };

#define EXP_RING_FRAMES  131072u   /* ~2.7 s at 48 kHz: absorbs writer stalls */
#define EXP_RING_MASK    (EXP_RING_FRAMES - 1u)
#define EXP_AUDIO_PKT    1024u     /* also the length of an AAC frame */
#define EXP_VQ_LEN       256
#define EXP_VQ_BYTES     (256u << 20)   /* frames waiting for the encoder, at most */
#define EXP_MAX_FILES    (RATA_EXPORT_MAX_FILES + 1)
#define EXP_MAX_TRACKS   (RATA_EXPORT_MAX_FILES + 1)   /* every Audio Encoder and their mix */
#define EXP_MAX_STEP     1024u
#define HNS              10000000LL

static LONGLONG g_qpc_freq = 1;

/* ---------------------------------------------------------------------------------------------
   Recording clock: time since the start, without the pauses
   --------------------------------------------------------------------------------------------- */

typedef struct RecClock {
    LONGLONG        t0;          /* QPC */
    volatile LONG   paused;
    volatile LONG64 pause_at;    /* QPC of the running pause */
    volatile LONG64 skipped;     /* QPC ticks of all finished pauses; set before `paused` is cleared */
    /* Sound comes a while after it happened, so also after a pause or the stop began or ended */
    volatile LONG   seq;         /* odd while the pause changes */
    volatile LONG64 last_from, last_to, last_gone;   /* last finished pause: QPC, and what it added to skipped */
    volatile LONG64 stop_at;     /* QPC of the stop, 0 = running */
} RecClock;

static volatile LONG64 g_audio_age;   /* QPC ticks from when a sound happened to its arrival here */

static LONGLONG qpc_now(void) {
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}

/* QPC ticks since the start; stands still after the stop */
static LONGLONG clock_now(const RecClock* c) {
    LONG     p = InterlockedCompareExchange((volatile LONG*)&c->paused, 0, 0);
    LONGLONG e = InterlockedCompareExchange64((volatile LONG64*)&c->stop_at, 0, 0);
    LONGLONG q = p ? InterlockedCompareExchange64((volatile LONG64*)&c->pause_at, 0, 0) : e ? e : qpc_now();
    return q - InterlockedCompareExchange64((volatile LONG64*)&c->skipped, 0, 0) - c->t0;
}

/* Audio thread: the recording time of a block that ended at `end` (QPC) and lasts `len`; false when
   it happened during a pause or after the stop. Never waits: a pause that changes just now for too
   long costs the block. */
static bool clock_sound(const RecClock* c, LONGLONG end, LONGLONG len, LONGLONG* t) {
    LONGLONG mid = end - len / 2, stop = InterlockedCompareExchange64((volatile LONG64*)&c->stop_at, 0, 0);
    if (stop && end - len >= stop) return false;     /* what is after it in the last block is cut at the end */
    for (int k = 0; k < 64; k++) {
        LONG     q    = InterlockedCompareExchange((volatile LONG*)&c->seq, 0, 0);
        LONG     p    = InterlockedCompareExchange((volatile LONG*)&c->paused, 0, 0);
        LONGLONG at   = InterlockedCompareExchange64((volatile LONG64*)&c->pause_at, 0, 0);
        LONGLONG skip = InterlockedCompareExchange64((volatile LONG64*)&c->skipped, 0, 0);
        LONGLONG from = InterlockedCompareExchange64((volatile LONG64*)&c->last_from, 0, 0);
        LONGLONG to   = InterlockedCompareExchange64((volatile LONG64*)&c->last_to, 0, 0);
        LONGLONG gone = InterlockedCompareExchange64((volatile LONG64*)&c->last_gone, 0, 0);
        if ((q & 1) || InterlockedCompareExchange((volatile LONG*)&c->seq, 0, 0) != q) continue;
        if (p && mid >= at) return false;
        if (mid < to) {
            if (mid >= from) return false;
            skip -= gone;                        /* from before the last pause */
        }
        *t = end - skip - c->t0;
        return true;
    }
    return false;
}

static int64_t to_hns(LONGLONG ticks) { return ticks / g_qpc_freq * HNS + ticks % g_qpc_freq * HNS / g_qpc_freq; }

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
    /* Arrival stamp of the newest block: ring position after it and the recording time it was
       pushed at. Seqlock (odd while written): the writer measures the absolute A/V offset. */
    volatile LONG   stamp_seq;
    volatile LONG   stamp_w;
    volatile LONG64 stamp_t;
} AudioRing;

static void ring_stamp(AudioRing* rg, uint32_t wi, LONGLONG t) {
    InterlockedIncrement(&rg->stamp_seq);
    InterlockedExchange(&rg->stamp_w, (LONG)wi);
    InterlockedExchange64(&rg->stamp_t, t);
    InterlockedIncrement(&rg->stamp_seq);
}

static bool ring_read_stamp(AudioRing* rg, uint32_t* w, LONGLONG* t) {
    LONG s1 = InterlockedCompareExchange(&rg->stamp_seq, 0, 0);
    if (s1 == 0 || (s1 & 1)) return false;
    *w = (uint32_t)InterlockedCompareExchange(&rg->stamp_w, 0, 0);
    *t = InterlockedCompareExchange64(&rg->stamp_t, 0, 0);
    return InterlockedCompareExchange(&rg->stamp_seq, 0, 0) == s1;
}

static void ring_push(AudioRing* rg, const float* lr, uint32_t frames, uint32_t sr, bool silent, LONGLONG t) {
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
    ring_stamp(rg, wi, t);
    if (n < frames) {
        LONG lost = (LONG)(frames - n);
        if (InterlockedCompareExchange(&rg->gap_frames, 0, 0) == 0) InterlockedExchange(&rg->gap_pos, (LONG)wi);
        InterlockedExchangeAdd(&rg->gap_frames, lost);
        InterlockedExchangeAdd64(&rg->dropped_total, lost);
    }
}

/* ---------------------------------------------------------------------------------------------
   Audio output: from the ring to packets at the file rate, in step with the recording clock
   --------------------------------------------------------------------------------------------- */

/* Takes `frames` stereo frames, the first one being number `first` of the recording; false
   after a failure: nothing more is sent then */
typedef bool (*AudioSink)(void* user, const float* lr, uint32_t frames, uint64_t first);

typedef struct AudioOut {
    AudioRing*     ring;
    const RecClock* clock;
    uint32_t       sr;            /* Output sample rate */
    double         offset;        /* Sync offset set by the user, seconds (+ = later) */
    AudioSink      sink;
    void*          user;
    bool           failed;        /* The sink gave up, or no memory */

    /* Windowed-sinc resampler (see rs_*). Input positions are absolute frame counts of
       everything fed to it (ring audio and inserted silence); hist[0] is frame hist_base.
       While the two rates are the same nothing is resampled: the samples go through as they
       are, bit for bit (`direct`). */
    bool           direct;
    float*         hist;          /* RS_HIST_CAP stereo frames */
    uint32_t       hist_n;
    int64_t        hist_base;
    double         next_pos;      /* input position of the next output frame */
    float*         taps;          /* (RS_PHASES + 1) rows of 2 * hw floats */
    int            hw;            /* kernel half width, input frames */
    uint32_t       src_sr;        /* source rate in use, 0 = none yet */

    float          pkt[EXP_AUDIO_PKT * 2];
    uint32_t       pkt_fill;
    uint64_t       written;       /* frames handed to the sink */
    uint64_t       end;           /* no frames past this one (set when stopping) */
    int64_t        hold;          /* recording time (100 ns) the output may not pass yet, -1 = none */

    /* Video pts are recording time. Every audio block carries the time it happened; the writer
       measures where that block lands in the file against that time (absolute offset), aligns
       it once at the start and then keeps it there (see audio_sync). */
    double         ema, corr, integ;
    bool           armed;
    int            arm_n;         /* start: blocks measured so far, */
    double         arm_max;       /* the largest offset among them */
    LONGLONG       arm_t;         /* and when the first was */
    LONGLONG       last_t;
    volatile LONG  off_us;        /* smoothed absolute A/V offset, microseconds */
    volatile LONG  start_off_us;  /* offset found at the start, before aligning */
    volatile LONG  off_valid;
    LONGLONG       last_stamp;
    double         win_max;       /* largest offset of the current window */
    LONGLONG       win_t;
    int            win_n;
    uint64_t       skip;          /* frames a correction still has to drop */
} AudioOut;

static void audio_flush_packet(AudioOut* a) {
    if (a->pkt_fill && !a->failed) {
        if (!a->sink(a->user, a->pkt, a->pkt_fill, a->written)) a->failed = true;
        a->written += a->pkt_fill;
    }
    a->pkt_fill = 0u;
}

static inline void audio_emit(AudioOut* a, float l, float r) {
    if (a->written + a->pkt_fill >= a->end) return;
    a->pkt[a->pkt_fill * 2u]      = l;
    a->pkt[a->pkt_fill * 2u + 1u] = r;
    if (++a->pkt_fill >= EXP_AUDIO_PKT) audio_flush_packet(a);
}

static void audio_init(AudioOut* a, AudioRing* ring, const RecClock* clock, uint32_t sr, int offset_ms, AudioSink sink, void* user) {
    memset(a, 0, sizeof(*a));
    a->ring   = ring;
    a->clock  = clock;
    a->sr     = sr;
    a->offset = (double)offset_ms / 1000.0;
    a->sink   = sink;
    a->user   = user;
    a->end    = UINT64_MAX;
    a->hold   = -1;
}

static void audio_free(AudioOut* a) {
    free(a->hist);  a->hist = NULL;
    free(a->taps);  a->taps = NULL;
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

/* Kernel for src_sr -> a->sr */
static bool rs_kernel(AudioOut* a, uint32_t src_sr) {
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
    return true;
}

/* The source rate is known, or changed mid-file (the audio device was switched) */
static bool rs_setup(AudioOut* a, uint32_t src_sr) {
    if (!a->hist) {
        a->hist = (float*)calloc((size_t)RS_HIST_CAP * 2u, sizeof(float));
        if (!a->hist) return false;
        a->hist_n    = RS_MAX_HW;          /* silence before the first frame */
        a->hist_base = -(int64_t)RS_MAX_HW;
        a->next_pos  = 0.0;
    }
    bool direct = src_sr == a->sr;
    int64_t in_end = a->hist_base + (int64_t)a->hist_n;
    if (direct && !a->direct) {
        /* What the kernel still held goes out as it is, then every input frame is an output frame */
        for (int64_t i = (int64_t)llround(a->next_pos); i < in_end; i++) {
            if (i < a->hist_base) continue;
            const float* x = a->hist + (size_t)(i - a->hist_base) * 2u;
            audio_emit(a, x[0], x[1]);
        }
        a->next_pos = (double)in_end;
        a->corr = a->integ = a->ema = 0.0;
    }
    if (!direct) {
        if (!rs_kernel(a, src_sr)) return false;
        if (a->direct) {
            memset(a->hist, 0, (size_t)RS_MAX_HW * 2u * sizeof(float));
            a->hist_n    = RS_MAX_HW;
            a->hist_base = in_end - RS_MAX_HW;
            a->next_pos  = (double)in_end;
        }
    }
    a->direct = direct;
    a->src_sr = src_sr;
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
    if (a->direct) {
        for (uint64_t i = 0; i < n; i++) {
            if (ri_io) { audio_emit(a, rb[ri * 2u], rb[ri * 2u + 1u]); ri = (ri + 1u) & EXP_RING_MASK; }
            else         audio_emit(a, 0.0f, 0.0f);
        }
        a->hist_base += (int64_t)n;
        a->next_pos   = (double)(a->hist_base + (int64_t)a->hist_n);
        if (ri_io) *ri_io = ri;
        return;
    }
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

/* File time (s) at which absolute input frame `in_pos` lands */
static double audio_out_time(const AudioOut* a, double in_pos, double ratio) {
    return ((double)(a->written + a->pkt_fill) + (in_pos - a->next_pos) / ratio) / (double)a->sr;
}

/* Absolute A/V sync. `off` is file time minus the stamped time of a block (> 0: audio late).
   A block can only arrive late (the audio thread was delayed), never early, so each 0.5 s
   window keeps its largest offset as the measurement. A window that moved more than 10 ms
   (a stall, a device change) or any block past 250 ms is fixed at once. Slow drift is removed
   by trimming the resample ratio (at most 0.1%); samples that go through unchanged are left
   alone until they are 10 ms off, which the audio engine, paced by the same clock, does not
   get to.
   `exact` is false for the bound used while no audio arrives: it may only fill silence. */
#define SYNC_WINDOW_S  0.5
#define SYNC_STEP_S    0.010
static void audio_sync(AudioOut* a, double off, bool exact, LONGLONG now, double qpf,
                       uint32_t* ri, uint32_t* avail, double ratio) {
    double fix = 0.0;   /* seconds: > 0 insert silence, < 0 drop input */
    if (off < -0.25 || (exact && off > 0.25)) {
        fix = -off;
        a->ema = 0.0;
        a->corr = 0.0;
        a->win_n = 0;
        if (exact) a->last_t = now;
    } else if (exact) {
        if (a->win_n == 0 || off > a->win_max) a->win_max = off;
        if (a->win_n++ == 0) a->win_t = now;
        if ((double)(now - a->win_t) / qpf >= SYNC_WINDOW_S) {
            double m  = a->win_max;
            double dt = (double)(now - a->last_t) / qpf;
            a->win_n = 0;
            a->last_t = now;
            if (fabs(a->direct ? m : m - a->ema) > SYNC_STEP_S) {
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
                a->corr = a->direct ? 0.0 : corr;
            }
        }
    }
    if (fix > 0.0) {
        rs_feed(a, NULL, (uint64_t)llround(fix * (double)a->src_sr), ratio);
    } else if (fix < 0.0) {
        uint64_t n = (uint64_t)llround(-fix * (double)a->src_sr);
        if (n > *avail) {                        /* the rest as it arrives: one cut, not several */
            a->skip = n - *avail;
            n = *avail;
        }
        *ri = (*ri + (uint32_t)n) & EXP_RING_MASK;
        *avail -= (uint32_t)n;
    }
    if (exact) {
        InterlockedExchange(&a->off_us, (LONG)llround(a->ema * 1e6));
        InterlockedExchange(&a->off_valid, 1);
    }
}

/* Start: the first blocks stay in the ring until a few of them (0.12 s) were measured, then
   silence goes in front or the part before the recording is dropped, so that the file starts
   right and not one late block off. Returns false while there is nothing to write yet. */
static bool audio_arm(AudioOut* a, uint32_t* ri, uint32_t* avail, double qpf, double ratio, bool last) {
    if (a->arm_n == 0) return false;
    LONGLONG now = clock_now(a->clock);
    if (!last && a->arm_n < 32 && (double)(now - a->arm_t) / qpf < 0.12 && *avail < EXP_RING_FRAMES / 2u) return false;
    double off = a->arm_max;
    if (off > 0.0) {
        uint64_t n = (uint64_t)llround(off * (double)a->src_sr);
        if (n > *avail) {                       /* all of it is from before the start */
            *ri = (*ri + *avail) & EXP_RING_MASK;
            *avail = 0u;
            a->arm_n = 0;
            return true;
        }
        *ri = (*ri + (uint32_t)n) & EXP_RING_MASK;
        *avail -= (uint32_t)n;
    } else {
        rs_feed(a, NULL, (uint64_t)llround(-off * (double)a->src_sr), ratio);
    }
    InterlockedExchange(&a->start_off_us, (LONG)llround(off * 1e6));
    InterlockedExchange(&a->off_us, 0);
    InterlockedExchange(&a->off_valid, 1);
    a->ema    = 0.0;
    a->armed  = true;
    a->last_t = now;
    a->win_n  = 0;
    return true;
}

static void audio_drain(AudioOut* a, bool last) {
    if (a->failed) return;
    AudioRing* rg = a->ring;
    uint32_t src_sr = (uint32_t)InterlockedCompareExchange(&rg->push_sr, 0, 0);
    if (src_sr < 8000u) src_sr = a->sr;
    if (src_sr != a->src_sr && !rs_setup(a, src_sr)) {
        a->failed = true;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return;
    }
    double ratio = (double)src_sr / (double)a->sr * (1.0 + a->corr);

    LONG     gap = InterlockedCompareExchange(&rg->gap_frames, 0, 0);
    uint32_t ri  = (uint32_t)InterlockedCompareExchange(&rg->r, 0, 0);
    uint32_t wi  = (uint32_t)InterlockedCompareExchange(&rg->w, 0, 0);
    uint32_t avail = (wi - ri) & EXP_RING_MASK;
    if (gap > 0) a->skip = 0u;                   /* sound was lost anyway: measured again */
    if (a->skip > 0u) {
        uint32_t n = a->skip < (uint64_t)avail ? (uint32_t)a->skip : avail;
        a->skip -= n;
        avail   -= n;
        ri = (ri + n) & EXP_RING_MASK;
        if (a->skip > 0u) {
            InterlockedExchange(&rg->r, (LONG)ri);
            return;
        }
    }

    /* Measured before consuming, so a start or jump correction lands in front of the block */
    double   qpf    = (double)g_qpc_freq;
    double   in_abs = (double)(a->hist_base + (int64_t)a->hist_n);
    uint32_t sw;
    LONGLONG st;
    if (gap <= 0 && ring_read_stamp(rg, &sw, &st) && st != a->last_stamp) {
        uint32_t ahead = (sw - ri) & EXP_RING_MASK;
        if (ahead <= avail && st >= 0) {
            a->last_stamp = st;
            double off = audio_out_time(a, in_abs + (double)ahead, ratio) - (double)st / qpf - a->offset;
            if (a->armed) {
                audio_sync(a, off, true, clock_now(a->clock), qpf, &ri, &avail, ratio);
            } else {
                if (a->arm_n == 0) a->arm_t = clock_now(a->clock);
                if (a->arm_n == 0 || off > a->arm_max) a->arm_max = off;
                a->arm_n++;
            }
        }
    } else if (gap <= 0 && avail == 0u && a->armed) {
        /* Nothing arrived: the next frame lands no earlier than what would arrive now */
        LONGLONG now = clock_now(a->clock);
        double age = (double)InterlockedCompareExchange64(&g_audio_age, 0, 0) / qpf;
        audio_sync(a, audio_out_time(a, in_abs, ratio) - (double)now / qpf + age - a->offset, false, now, qpf, &ri, &avail, ratio);
    }
    if (!a->armed && !audio_arm(a, &ri, &avail, qpf, ratio, last)) return;

    int64_t hold = a->hold;
    if ((a->offset > 0.0 || InterlockedCompareExchange64((volatile LONG64*)&a->clock->stop_at, 0, 0)) && !last) {
        /* Moved later, or the rest after the stop: not written before its time, so the stop cuts it right */
        int64_t now = to_hns(clock_now(a->clock));
        if (hold < 0 || now < hold) hold = now;
    }
    if (hold >= 0) {                             /* the rest waits in the ring */
        in_abs = (double)(a->hist_base + (int64_t)a->hist_n);
        double room = ((double)hold / (double)HNS - audio_out_time(a, in_abs, ratio)) * (double)src_sr;
        uint32_t n = room > 0.0 ? (room < (double)avail ? (uint32_t)room : avail) : 0u;
        if (n < avail) { avail = n; gap = 0; }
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

/* End of recording at `stop` (recording time, QPC ticks): the track lasts exactly that long,
   completed with silence when audio stopped arriving or never came */
static void audio_finish(AudioOut* a, LONGLONG stop) {
    if (stop < 0) stop = 0;
    a->end  = (uint64_t)llround((double)stop / (double)g_qpc_freq * (double)a->sr);
    a->hold = -1;
    audio_drain(a, true);
    if (a->taps && !a->direct && !a->failed) rs_feed(a, NULL, (uint64_t)a->hw, (double)a->src_sr / (double)a->sr * (1.0 + a->corr));
    while (!a->failed && a->written + a->pkt_fill < a->end) audio_emit(a, 0.0f, 0.0f);
    audio_flush_packet(a);
}

/* Our own files put their header or index in order while recording, so a crash or a power cut
   leaves a playable file (an MP4 does it with every piece it writes) */
#define REFRESH_MS 2000u

/* ---------------------------------------------------------------------------------------------
   Files and sessions
   --------------------------------------------------------------------------------------------- */

typedef struct VFrame {
    IMFMediaBuffer* buf;
    int64_t         pts;          /* recording time, 100 ns */
} VFrame;

/* One file on the disk. A recording is one of them, or several when it is split; two are open
   around a split, until every track has passed it. */
typedef struct Part {
    bool            open;
    wchar_t         path[MAX_PATH];
    int64_t         t0;           /* recording time of its start, 100 ns */
    uint64_t        slot0;        /* AVI: first frame slot */
    RataMp4Writer*  mp4;
    RataAviWriter*  avi;
    RataGif*        gif;
    RataWavWriter*  wav;
    RataFlacWriter* flac;
    IMFSinkWriter*  sw;           /* MP3 */
    DWORD           sw_stream;
    bool            vcfg;         /* MP4: the video's configuration is in */
    float           cll, fall;    /* HDR10: nits of the brightest pixel, and of the brightest frame on average */
} Part;

typedef struct ExportFile ExportFile;

typedef struct ATrack {
    ExportFile*    file;
    int            index;         /* among the file's audio tracks */
    int            enc;           /* Encoder node feeding the ring, -1 = the session mix */
    char           name[64];
    AudioRing      ring;
    AudioOut       out;
    RataPcmConv    conv;          /* float -> the sample format of the track or its encoder, with dither */
    RataAac*       aac;
    uint64_t       aus;           /* AAC frames that came out */
    uint64_t       passed;        /* frames given to the newest part: past the split when > 0 */
} ATrack;

struct ExportFile {
    struct ExportSession* sess;
    /* Name: the parts of a path, put together when a file is created */
    wchar_t        dir[MAX_PATH], tmpl[128];
    const wchar_t* ext;
    wchar_t        ext_img[8];
    char           node_name[64];
    int            dup;           /* number behind the name, 1 = none: two files of a recording may be named alike */
    int            part_no;       /* of the newest part, from 1 */
    Part           parts[2];
    Part*          cur;
    Part*          next;          /* after a split, until the tracks have all passed it */
    /* Container */
    bool           is_avi, is_mp4, is_gif, is_wav, is_flac, is_mp3;
    RataPcmFormat  afmt;          /* WAV / AVI sample format */
    RataDither     dither;
    int            flac_level;
    DWORD          refresh_ms;
    /* Split: when the recording reaches split_at (the first picture from there on is a
       keyframe and starts the next file) */
    int64_t        split_every, split_at;     /* 100 ns, 0 / INT64_MAX = never */
    uint64_t       split_bytes;
    int64_t        split_t;       /* where `next` starts */
    bool           vpassed;
    /* Motion JPEG / uncompressed video (AVI) */
    uint8_t        jpeg_q, jpeg_sub;
    bool           bgra;          /* frames come as full RGB: uncompressed, and JPEG with more colour than NV12 has */
    RataJpegEnc*   jpeg;
    uint8_t*       rgb;           /* bottom-up RGB24 frame */
    RataGifOpts    gif;
    /* Image: one frame */
    bool            is_img;
    RataImageFormat img_fmt;
    RataImageDepth  img_depth;
    volatile LONG   img_took;     /* it is in the queue: no more are needed */
    uint64_t       vslots;        /* frame slots written (constant rate) */

    /* Video (from one Video Encoder run) */
    int            venc;          /* Index into sess->vencs, -1 = none */
    RataVideoCodec vcodec;
    uint32_t       vw, vh, fps_num, fps_den;
    RataVencPix    vpix;
    RataVideoEncOpts vo;
    char           engine[RATA_VIDEO_ENGINE_NAME];
    RataVideoEnc*  enc;
    int64_t        last_key;
    bool           vlock;         /* FPS Lock: missed grid slots repeat the frame */
    CRITICAL_SECTION vq_lock;
    VFrame         vq[EXP_VQ_LEN];
    int            vq_head, vq_count, vq_max;
    HANDLE         vq_ev;
    HRESULT        vhr;           /* first failure while writing video */
    volatile LONG64 vframes;
    volatile LONG64 vdropped;

    /* Audio */
    RataAudioCodec acodec;
    uint32_t       akbps, asr;
    ATrack*        at[EXP_MAX_TRACKS];
    int            nat;
    HRESULT        ahr;

    /* For the status (vq_lock) */
    char           enc_text[160];
    uint64_t       bytes_done;    /* of finished parts */
    volatile LONG64 bytes;        /* of all parts so far */
    volatile LONG64 free_bytes;   /* on the file's drive, -1 = unknown */
    DWORD          stat_ms;

    HANDLE         thread;
    volatile LONG  stop;
    volatile LONG  failed;
    char           error[96];
};

typedef struct VencSlot {
    struct ExportSession* sess;
    int            node;
    RataVencPix    pix;
    RataVencRun*   run;
    int            files[EXP_MAX_FILES]; /* Files fed by this encoder */
    int            nfiles;
} VencSlot;

typedef struct ExportSession {
    volatile LONG  active;        /* Audio thread may push */
    volatile LONG  audio_busy;    /* Audio thread is inside this session */
    volatile LONG  venc_on;       /* Frames may be queued */
    bool           running;       /* Between start and the end of finalizing */
    bool           stopping;
    bool           only_images;   /* stops by itself */
    RecClock       clock;
    volatile LONG64 resume_hns;   /* frames taken before this belong to a pause (encoder time) */
    LONGLONG       stop_t;        /* recording time of the stop, QPC ticks */
    uint32_t       grid_num, grid_den;       /* pauses are whole frames of this rate, 0 = no video */
    SYSTEMTIME     start_local;
    int            take;

    ExportFile     files[EXP_MAX_FILES];
    int            nfiles;
    VencSlot       vencs[RATA_EXPORT_MAX_FILES];
    int            nvencs;

    /* Mix of the audio encoders (single file), summed in the audio thread */
    AudioRing*     mix_ring;      /* NULL = none */
    bool           mix_member[RATA_MAX_NODES];
    float          mix_acc[EXP_MAX_STEP * 2u];

    bool           has_error;
    char           status[160];
} ExportSession;

/* One per Export node that has recorded, made when it first does and kept: the audio thread goes
   through them */
static ExportSession*          g_sess[RATA_MAX_NODES];
static ExportSession* volatile g_sess_list[RATA_MAX_NODES];
static volatile LONG           g_n_sess;
static bool          g_exp_inited = false;

void rata_export_init_all(void) {
    if (g_exp_inited) return;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_qpc_freq = f.QuadPart;
    g_exp_inited = true;
}

static RataExportStatus* g_far[RATA_MAX_NODES];      /* only the thread of the window */

void rata_export_far(int node, const RataExportStatus* s) {
    if (node < 0) { for (int i = 0; i < RATA_MAX_NODES; i++) rata_export_far(i, NULL); return; }
    if (node >= RATA_MAX_NODES) return;
    if (!s) { free(g_far[node]); g_far[node] = NULL; return; }
    if (!g_far[node]) g_far[node] = (RataExportStatus*)malloc(sizeof(RataExportStatus));
    if (g_far[node]) *g_far[node] = *s;
}

static ExportSession* sess_of(int node) {
    return g_exp_inited && node >= 0 && node < RATA_MAX_NODES ? g_sess[node] : NULL;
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
    /* Names of devices (CON, NUL, COM1...) cannot be files, with any extension */
    static const wchar_t* const dev[] = { L"CON", L"PRN", L"AUX", L"NUL", L"COM", L"LPT" };
    size_t base = wcscspn(out, L".");
    for (int i = 0; i < 6; i++) {
        bool num = i >= 4;
        if (_wcsnicmp(out, dev[i], 3) == 0 && base == (num ? 4u : 3u) && (!num || (out[3] >= L'0' && out[3] <= L'9')) && n + 1 < cap) {
            memmove(out + 1, out, (n + 1) * sizeof(wchar_t));
            out[0] = L'_';
            break;
        }
    }
}

static bool create_dir_tree(const wchar_t* path) {
    wchar_t tmp[MAX_PATH];
    wcsncpy(tmp, path, MAX_PATH - 1);
    tmp[MAX_PATH - 1] = L'\0';
    if (wcslen(tmp) > 3) {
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
    DWORD a = GetFileAttributesW(tmp);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* {date} {time} {take} {node} in a file name; `take` runs up until nothing is overwritten */
static bool expand_name(const ExportSession* s, const ExportFile* f, int take, wchar_t* out, size_t cap) {
    size_t n = 0;
    const SYSTEMTIME* t = &s->start_local;
    for (const wchar_t* p = f->tmpl; *p;) {
        wchar_t v[128] = L"";
        size_t  skip = 0;
        if (_wcsnicmp(p, L"{date}", 6) == 0)      { skip = 6; _snwprintf(v, 127, L"%04u-%02u-%02u", (unsigned)t->wYear, (unsigned)t->wMonth, (unsigned)t->wDay); }
        else if (_wcsnicmp(p, L"{time}", 6) == 0) { skip = 6; _snwprintf(v, 127, L"%02u-%02u-%02u", (unsigned)t->wHour, (unsigned)t->wMinute, (unsigned)t->wSecond); }
        else if (_wcsnicmp(p, L"{take}", 6) == 0) { skip = 6; _snwprintf(v, 127, L"%02d", take); }
        else if (_wcsnicmp(p, L"{node}", 6) == 0) { skip = 6; sanitize_name(f->node_name, v, 128); }
        if (!skip) { v[0] = *p; v[1] = L'\0'; skip = 1; }
        size_t k = wcslen(v);
        if (n + k + 1u > cap) return false;
        memcpy(out + n, v, k * sizeof(wchar_t));
        n += k;
        p += skip;
    }
    out[n] = L'\0';
    return n > 0;
}

static bool has_take(const ExportFile* f) {
    for (const wchar_t* p = f->tmpl; *p; p++) if (_wcsnicmp(p, L"{take}", 6) == 0) return true;
    return false;
}

/* Path of part `no` of the file: dir\name.ext, numbered when the recording is split, and with
   " (2)" ... when `dup` > 1. False when it is too long. */
static bool file_path(const ExportSession* s, const ExportFile* f, int take, int no, int dup, wchar_t* out) {
    wchar_t name[200], part[16] = L"", d[16] = L"";
    if (!expand_name(s, f, take, name, 200)) return false;
    if (!f->is_img && (f->split_every || f->split_bytes)) _snwprintf(part, 15, L"_%03d", no);
    if (dup > 1) _snwprintf(d, 15, L" (%d)", dup);
    size_t dl = wcslen(f->dir);
    bool   sl = dl && (f->dir[dl - 1] == L'\\' || f->dir[dl - 1] == L'/');
    int n = _snwprintf(out, MAX_PATH, L"%ls%ls%ls%ls%ls%ls", f->dir, sl ? L"" : L"\\", name, part, d, f->ext);
    if (n < 0 || n >= MAX_PATH) { out[MAX_PATH - 1] = L'\0'; return false; }
    return true;
}

static bool path_taken(const ExportSession* s, const ExportFile* self, const wchar_t* path) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return true;
    for (int i = 0; i < s->nfiles; i++) {
        const ExportFile* f = &s->files[i];
        if (f == self) break;
        if (f->parts[0].path[0] && _wcsicmp(f->parts[0].path, path) == 0) return true;
    }
    return false;
}

/* Free path for a part: never an existing file */
static bool unique_path(const ExportSession* s, ExportFile* f, int no, wchar_t* out) {
    for (; f->dup < 10000; f->dup++) {
        if (!file_path(s, f, s->take, no, f->dup, out)) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return false; }
        if (!path_taken(s, f, out)) return true;
    }
    SetLastError(ERROR_FILE_EXISTS);
    return false;
}

/* The take number is the same for all files of a recording: the first one free in all of them */
static void pick_take(ExportSession* s) {
    for (s->take = 1; s->take < 10000; s->take++) {
        bool used = false;
        for (int i = 0; i < s->nfiles && !used; i++) {
            wchar_t p[MAX_PATH];
            const ExportFile* f = &s->files[i];
            if (has_take(f) && file_path(s, f, s->take, 1, 1, p)) used = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
        }
        if (!used) return;
    }
}

static void resolve_dir(const RataNode* ex, const RataExportFile* ef, wchar_t* out) {
    const wchar_t* d = ex->exp_same_dir ? ex->exp_dir : (ef ? rata_text_w_get(ef->dir) : ex->exp_dir);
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
            ex->exp_files[i].dir      = 0u;
            ex->exp_files[i].name     = 0u;
            changed = true;
        }
    }
    for (int k = 0; k < nv + na; k++) {
        int e = (k < nv) ? venc[k] : aenc[k - nv];
        if (find_section(ex, e)) continue;
        RataExportFile* slot = find_section(ex, -1);
        if (!slot) break;
        slot->enc_node = e;
        slot->dir      = 0u;
        slot->name     = 0u;
        changed = true;
    }
    return changed;
}

bool rata_export_only_images(const RataAppState* st, int export_node) {
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, export_node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);
    for (int k = 0; k < nv; k++) if (st->nodes[venc[k]].kind != RATA_NODE_IMAGE_ENC) return false;
    return nv > 0 && na == 0;
}

bool rata_export_check(const RataAppState* st, int export_node, char* msg, size_t cap) {
    if (msg && cap) msg[0] = '\0';
    if (!st || export_node < 0 || export_node >= RATA_MAX_NODES) return false;
    const RataNode* ex = &st->nodes[export_node];
    if (!ex->used || ex->kind != RATA_NODE_EXPORT) return false;
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, export_node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);

    if (nv + na == 0) {
        if (msg) snprintf(msg, cap, "Connect a Video, Image or Audio Encoder");
        return false;
    }
    int nm_v = 0;
    for (int k = 0; k < nv; k++) nm_v += st->nodes[venc[k]].kind == RATA_NODE_VIDEO_ENC;
    bool split  = (ex->exp_mode != RATA_EXPORT_SINGLE);
    bool single = (ex->exp_mode != RATA_EXPORT_SPLIT) && nm_v + na > 0;
    if (single && nm_v > 1) {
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
    for (int k = 0; k < nv + na; k++) {
        int e = (k < nv) ? venc[k] : aenc[k - nv];
        if (!split && st->nodes[e].kind != RATA_NODE_IMAGE_ENC) continue;
        const RataExportFile* ef = NULL;
        for (int i = 0; i < RATA_EXPORT_MAX_FILES; i++) {
            if (ex->exp_files[i].enc_node == e) ef = &ex->exp_files[i];
        }
        wchar_t nm[128] = L"";
        if (ef) sanitize_name(rata_text_get(ef->name), nm, 128);
        if (!nm[0]) {
            if (msg) snprintf(msg, cap, "Enter a file name for %s", st->nodes[e].name);
            return false;
        }
    }
    return true;
}

/* ---- Failures ---- */

/* Windows error of the last failed call as an HRESULT (never S_OK) */
static HRESULT last_hr(void) {
    DWORD e = GetLastError();
    return e ? HRESULT_FROM_WIN32(e) : E_FAIL;
}

static void describe_hr(HRESULT hr, const char* what, char* out, size_t cap) {
    switch (HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : 0) {
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:     snprintf(out, cap, "Disk full"); break;
    case ERROR_ACCESS_DENIED:        snprintf(out, cap, "%s: Windows denies writing to the folder", what); break;
    case ERROR_WRITE_PROTECT:        snprintf(out, cap, "%s: the disk is write-protected", what); break;
    case ERROR_PATH_NOT_FOUND:       snprintf(out, cap, "%s: the folder is gone", what); break;
    case ERROR_FILENAME_EXCED_RANGE: snprintf(out, cap, "%s: the path is too long", what); break;
    case ERROR_FILE_TOO_LARGE:       snprintf(out, cap, "The file reached the largest size the disk or format allows"); break;
    case ERROR_NOT_READY:
    case ERROR_DEVICE_NOT_CONNECTED: snprintf(out, cap, "%s: the disk was removed", what); break;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:          snprintf(out, cap, "Out of memory"); break;
    default:                         snprintf(out, cap, "%s (0x%08lX)", what, (unsigned long)hr); break;
    }
}

/* Marks the file failed with the first reason; producers keep running, the file stops */
static void file_fail(ExportFile* f, const char* msg) {
    if (InterlockedCompareExchange(&f->failed, 0, 0)) return;
    snprintf(f->error, sizeof(f->error), "%s", msg);
    InterlockedExchange(&f->failed, 1);
}

/* ---- Codec settings ---- */

static uint32_t aac_sr(uint32_t sr)  { return (sr == 44100u || sr == 22050u || sr == 88200u) ? 44100u : 48000u; }
static uint32_t aac_kbps(uint32_t kbps) { return kbps <= 104u ? 96u : (kbps <= 144u ? 128u : (kbps <= 176u ? 160u : 192u)); }
static uint32_t mp3_kbps(uint32_t kbps) {
    static const uint32_t allowed[] = { 128u, 160u, 192u, 224u, 256u, 320u };
    uint32_t best = 192u;
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++) {
        if (allowed[i] <= kbps) best = allowed[i];
    }
    return (kbps < 128u) ? 128u : best;
}

/* Auto: from the size and the frame rate */
static uint32_t auto_kbps(const ExportFile* f) {
    double px_scale  = ((double)f->vw * (double)f->vh) / (1920.0 * 1080.0);
    double fps_scale = (double)f->fps_num / (double)f->fps_den / 30.0;
    double est = 8000.0 * px_scale * (0.65 + 0.35 * fps_scale);
    if (f->vcodec == RATA_VCODEC_HEVC || f->vcodec == RATA_VCODEC_AV1 || f->vcodec == RATA_VCODEC_AV2) est *= f->vo.color ? 0.8 : 0.65;       /* ten bits, and lights brighter than white */
    if (est < 1800.0) est = 1800.0;
    if (est > 120000.0) est = 120000.0;
    return (uint32_t)est;
}

/* ---- Parts ---- */

static IMFSinkWriter* open_mp3(const ExportFile* f, const wchar_t* path, DWORD* stream) {
    IMFAttributes* attr = NULL;
    MFCreateAttributes(&attr, 1);
    if (attr) IMFAttributes_SetUINT32(attr, &kSwNoThrottle, 1);
    IMFSinkWriter* sw = NULL;
    HRESULT hr = MFCreateSinkWriterFromURL(path, NULL, attr, &sw);
    if (attr) IMFAttributes_Release(attr);
    IMFMediaType *out = NULL, *in = NULL;
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&out);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&in);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(out, &kMtMajor, &kTypeAud);
        IMFMediaType_SetGUID(out, &kMtSub, &kAudMP3);
        IMFMediaType_SetUINT32(out, &kMtAudSr, f->asr);
        IMFMediaType_SetUINT32(out, &kMtAudCh, 2u);
        IMFMediaType_SetUINT32(out, &kMtAudBps, mp3_kbps(f->akbps) * 125u);
        hr = IMFSinkWriter_AddStream(sw, out, stream);
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(in, &kMtMajor, &kTypeAud);
        IMFMediaType_SetGUID(in, &kMtSub, &kAudPCM);
        IMFMediaType_SetUINT32(in, &kMtAudBits, 16u);
        IMFMediaType_SetUINT32(in, &kMtAudSr, f->asr);
        IMFMediaType_SetUINT32(in, &kMtAudCh, 2u);
        IMFMediaType_SetUINT32(in, &kMtAudBlk, 4u);
        IMFMediaType_SetUINT32(in, &kMtAudBps, f->asr * 4u);
        IMFMediaType_SetUINT32(in, &kMtIndep, 1u);
        hr = IMFSinkWriter_SetInputMediaType(sw, *stream, in, NULL);
    }
    if (SUCCEEDED(hr)) hr = IMFSinkWriter_BeginWriting(sw);
    if (out) IMFMediaType_Release(out);
    if (in)  IMFMediaType_Release(in);
    if (FAILED(hr) && sw) { IMFSinkWriter_Release(sw); sw = NULL; }
    if (FAILED(hr)) SetLastError(HRESULT_FACILITY(hr) == FACILITY_WIN32 ? (DWORD)HRESULT_CODE(hr) : (DWORD)hr);
    return sw;
}

/* Ticks per second of the MP4's video track: a frame is a whole number of them at every rate */
static uint32_t video_scale(const ExportFile* f) { return f->fps_den == 1u ? f->fps_num * 1000u : f->fps_num; }
static int64_t  to_scale(int64_t hns, uint32_t scale) {
    int64_t a = hns < 0 ? -hns : hns;
    int64_t v = a / HNS * scale + (a % HNS * scale + HNS / 2) / HNS;
    return hns < 0 ? -v : v;
}
static uint64_t track_frame(const ExportFile* f, int64_t hns) { return (uint64_t)to_scale(hns > 0 ? hns : 0, f->asr); }

/* Creates the next file of the recording, starting at recording time t0 */
static bool part_open(ExportFile* f, Part* p, int64_t t0) {
    ExportSession* s = f->sess;
    wchar_t path[MAX_PATH];
    if (f->part_no == 0) wcscpy(path, f->parts[0].path);             /* found when recording started */
    else if (!unique_path(s, f, f->part_no + 1, path)) return false;
    memset(p, 0, sizeof(*p));
    wcscpy(p->path, path);
    p->t0 = t0;

    /* Local time of its first sample, and a title: the name of the file */
    RataMediaInfo mi;
    char title[256] = "";
    const wchar_t* base = wcsrchr(path, L'\\');
    base = base ? base + 1 : path;
    const wchar_t* dot = wcsrchr(base, L'.');
    WideCharToMultiByte(CP_UTF8, 0, base, dot ? (int)(dot - base) : -1, title, (int)sizeof(title) - 1, NULL, NULL);
    FILETIME ft;
    SystemTimeToFileTime(&s->start_local, &ft);
    ULARGE_INTEGER u;
    u.LowPart  = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    u.QuadPart += (ULONGLONG)(t0 + to_hns(InterlockedCompareExchange64(&s->clock.skipped, 0, 0)));
    ft.dwLowDateTime  = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    FileTimeToSystemTime(&ft, &mi.start);
    mi.title = title;

    if (f->is_mp4) {
        RataMp4Track* tr = (RataMp4Track*)calloc((size_t)f->nat + 1u, sizeof(RataMp4Track));
        if (!tr) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
        int n = 0;
        if (f->venc >= 0) {
            tr[n].video = true;
            tr[n].codec = (uint8_t)f->vo.codec;
            tr[n].w = f->vw;
            tr[n].h = f->vh;
            tr[n].transfer = f->vo.color == RATA_VCOLOR_PQ ? 16 : f->vo.color == RATA_VCOLOR_HLG ? 18 : 0;
            tr[n++].timescale = video_scale(f);
        }
        for (int k = 0; k < f->nat; k++) {
            tr[n].timescale = f->asr;
            tr[n].channels  = 2;
            tr[n].kbps      = aac_kbps(f->akbps);
            snprintf(tr[n++].name, sizeof(tr[0].name), "%s", f->at[k]->name);
        }
        p->mp4 = rata_mp4_open(path, tr, n);
        free(tr);
        if (p->mp4 && f->venc >= 0) rata_mp4_timecode(p->mp4, &mi.start, f->fps_num, f->fps_den);
        for (int k = 0; p->mp4 && k < f->nat; k++) {
            uint8_t asc[2];
            size_t  al = rata_aac_config(f->at[k]->aac, asc);
            rata_mp4_config(p->mp4, k + (f->venc >= 0 ? 1 : 0), asc, al);
        }
        p->open = p->mp4 != NULL;
    } else if (f->is_avi) {
        RataAviConfig c;
        memset(&c, 0, sizeof(c));
        c.has_video = f->venc >= 0;
        c.vcodec    = (f->vcodec == RATA_VCODEC_RAW) ? RATA_AVI_RGB24 : RATA_AVI_MJPEG;
        c.width     = (int)f->vw;
        c.height    = (int)f->vh;
        c.fps_num   = f->fps_num;
        c.fps_den   = f->fps_den;
        c.audio_tracks = f->nat;
        c.rate      = f->asr;
        c.channels  = 2;
        c.afmt      = f->afmt;
        for (int k = 0; k < f->nat && k < RATA_AVI_MAX_AUDIO; k++) c.audio_names[k] = f->at[k]->name;
        p->avi   = rata_avi_open(path, &c);
        p->slot0 = f->vslots;
        p->open  = p->avi != NULL;
    } else if (f->is_gif) {
        f->gif.w = (int)f->vw;
        f->gif.h = (int)f->vh;
        p->gif   = rata_gif_open(path, &f->gif);
        p->open  = p->gif != NULL;
    } else if (f->is_wav) {
        p->wav  = rata_wav_open(path, f->asr, 2, f->afmt, f->dither, &mi);
        p->open = p->wav != NULL;
    } else if (f->is_flac) {
        RataFlacParams fp = rata_flac_level(f->flac_level);
        p->flac = rata_flac_open(path, f->asr, 2, f->afmt == RATA_PCM_S16 ? 16 : 24, &fp, f->dither, &mi);
        p->open = p->flac != NULL;
    } else {
        p->sw   = open_mp3(f, path, &p->sw_stream);
        p->open = p->sw != NULL;
    }
    if (p->open) f->part_no++;
    return p->open;
}

static uint64_t part_size(const ExportFile* f, const Part* p) {
    if (!p || !p->open) return 0;
    if (p->mp4)  return rata_mp4_size(p->mp4);
    if (p->avi)  return rata_avi_size(p->avi);
    if (p->gif)  return rata_gif_size(p->gif);
    if (p->wav)  return rata_wav_size(p->wav);
    if (p->flac) return rata_flac_size(p->flac);
    uint64_t from = track_frame(f, p->t0), n = f->nat ? f->at[0]->out.written : 0u;
    return n > from ? (n - from) * mp3_kbps(f->akbps) * 125u / f->asr : 0u;
}

/* Finishes a file: indexes and sizes are written now (also after a failure). `end`: recording
   time it lasts until. */
static bool part_close(ExportFile* f, Part* p, int64_t end) {
    if (!p->open) return true;
    f->bytes_done += part_size(f, p);
    HRESULT hr = S_OK;
    bool ok = true;
    if (p->mp4)  rata_mp4_light(p->mp4, (uint32_t)ceilf(p->cll), (uint32_t)ceilf(p->fall));
    if (p->mp4)  ok = rata_mp4_close(p->mp4, end - p->t0);
    if (p->avi)  ok = rata_avi_close(p->avi);
    if (p->gif)  ok = rata_gif_close(p->gif, end - p->t0);
    if (p->wav)  ok = rata_wav_close(p->wav);
    if (p->flac) ok = rata_flac_close(p->flac);
    if (!ok) hr = last_hr();
    if (p->sw) {
        hr = IMFSinkWriter_Finalize(p->sw);
        IMFSinkWriter_Release(p->sw);
    }
    p->mp4 = NULL; p->avi = NULL; p->gif = NULL; p->wav = NULL; p->flac = NULL; p->sw = NULL;
    p->open = false;
    if (FAILED(hr)) {
        char msg[96];
        describe_hr(hr, "Cannot finish the file", msg, sizeof(msg));
        file_fail(f, msg);
    }
    return SUCCEEDED(hr);
}

static void part_refresh(Part* p) {
    if (!p || !p->open) return;
    if (p->wav)  rata_wav_refresh(p->wav);
    if (p->flac) rata_flac_refresh(p->flac);
    if (p->avi)  rata_avi_refresh(p->avi);
}

/* ---- Split ---- */

/* The next file starts at recording time t */
static bool split_begin(ExportFile* f, int64_t t) {
    Part* p = f->cur == &f->parts[0] ? &f->parts[1] : &f->parts[0];
    if (!part_open(f, p, t)) return false;
    f->next    = p;
    f->split_t = t;
    f->vpassed = f->venc < 0;
    for (int k = 0; k < f->nat; k++) f->at[k]->passed = 0;
    f->split_at = INT64_MAX;
    if (f->split_every) f->split_at = (t / f->split_every + 1) * f->split_every;
    return true;
}

/* Closes the previous file once every track writes to the next one */
static void split_end(ExportFile* f) {
    if (!f->next || !f->vpassed) return;
    for (int k = 0; k < f->nat; k++) if (!f->at[k]->passed) return;
    Part* old = f->cur;
    f->cur  = f->next;
    f->next = NULL;
    part_close(f, old, f->cur->t0);
}

/* A size limit becomes a time: half a second ahead, so that no track is past it yet */
static void split_by_size(ExportFile* f, int64_t now) {
    if (f->split_bytes && !f->next && part_size(f, f->cur) >= f->split_bytes && f->split_at > now + HNS / 2) f->split_at = now + HNS / 2;
}

/* ---- Audio tracks ---- */

static void on_aac(void* user, const uint8_t* data, size_t len, int64_t pts) {
    (void)pts;                                   /* frames come in order, 1024 samples each */
    ATrack* t = (ATrack*)user;
    ExportFile* f = t->file;
    uint64_t at = t->aus++ * EXP_AUDIO_PKT;
    Part* p = f->cur;
    int64_t from = (int64_t)track_frame(f, p->t0);
    if (f->next) {
        int64_t b = (int64_t)track_frame(f, f->split_t);
        if ((int64_t)at + (int64_t)EXP_AUDIO_PKT / 2 >= b) { p = f->next; from = b; t->passed++; }
    }
    int64_t dts = (int64_t)at - from;
    if (SUCCEEDED(f->ahr) && !rata_mp4_write(p->mp4, t->index + (f->venc >= 0 ? 1 : 0), data, len, dts, dts, true)) f->ahr = last_hr();
}

static HRESULT mp3_write(Part* p, const uint8_t* pcm, uint32_t frames, uint64_t first, uint32_t sr) {
    IMFMediaBuffer* buf = NULL;
    IMFSample* smp = NULL;
    BYTE* ptr = NULL;
    HRESULT hr = MFCreateMemoryBuffer(frames * 4u, &buf);
    if (SUCCEEDED(hr)) hr = IMFMediaBuffer_Lock(buf, &ptr, NULL, NULL);
    if (SUCCEEDED(hr)) {
        memcpy(ptr, pcm, frames * 4u);
        IMFMediaBuffer_Unlock(buf);
        IMFMediaBuffer_SetCurrentLength(buf, frames * 4u);
        hr = MFCreateSample(&smp);
    }
    if (SUCCEEDED(hr)) {
        IMFSample_AddBuffer(smp, buf);
        IMFSample_SetSampleTime(smp, (LONGLONG)(first * 10000000ULL / sr));
        IMFSample_SetSampleDuration(smp, (LONGLONG)((uint64_t)frames * 10000000ULL / sr));
        hr = IMFSinkWriter_WriteSample(p->sw, p->sw_stream, smp);
        IMFSample_Release(smp);
    }
    if (buf) IMFMediaBuffer_Release(buf);
    return hr;
}

static HRESULT pcm_write(ATrack* t, Part* p, const float* lr, uint32_t n, uint64_t first) {
    ExportFile* f = t->file;
    uint8_t pcm[EXP_AUDIO_PKT * 2u * 8u];
    if (p->wav)  return rata_wav_write(p->wav, lr, n) ? S_OK : last_hr();
    if (p->flac) return rata_flac_write(p->flac, lr, n) ? S_OK : last_hr();
    size_t bytes = rata_pcm_convert(&t->conv, lr, n, pcm);
    if (p->avi)  return rata_avi_audio(p->avi, t->index, pcm, bytes, n) ? S_OK : last_hr();
    return mp3_write(p, pcm, n, first - track_frame(f, p->t0), f->asr);
}

static bool track_sink(void* user, const float* lr, uint32_t n, uint64_t first) {
    ATrack* t = (ATrack*)user;
    ExportFile* f = t->file;
    if (f->is_mp4) {
        int16_t s16[EXP_AUDIO_PKT * 2u];
        rata_pcm_convert(&t->conv, lr, n, (uint8_t*)s16);
        if (n < EXP_AUDIO_PKT) memset(s16 + n * 2u, 0, (size_t)(EXP_AUDIO_PKT - n) * 4u);     /* the last one is completed */
        if (f->venc < 0 && !f->next && f->split_at != INT64_MAX && first + n > track_frame(f, f->split_at) && !split_begin(f, f->split_at)) {
            f->ahr = last_hr();
            return false;
        }
        if (!rata_aac_encode(t->aac, s16, EXP_AUDIO_PKT, (int64_t)(first * 10000000ULL / f->asr), on_aac, t) && SUCCEEDED(f->ahr)) f->ahr = E_FAIL;
        return SUCCEEDED(f->ahr);
    }
    while (n > 0) {
        /* Without video the audio itself says when a file is full */
        if (f->venc < 0 && !f->next && f->split_at != INT64_MAX && first + n > track_frame(f, f->split_at) && !split_begin(f, f->split_at)) {
            f->ahr = last_hr();
            return false;
        }
        Part*    p = f->cur;
        uint32_t k = n;
        if (f->next) {
            uint64_t b = track_frame(f, f->split_t);
            if (first >= b)          { p = f->next; t->passed += n; }
            else if (first + n > b)    k = (uint32_t)(b - first);
        }
        HRESULT hr = pcm_write(t, p, lr, k, first);
        if (FAILED(hr)) { f->ahr = hr; return false; }
        lr    += k * 2u;
        first += k;
        n     -= k;
        split_end(f);
    }
    return true;
}

static void tracks_drain(ExportFile* f) {
    for (int k = 0; k < f->nat; k++) {
        /* Around a split the audio waits for the picture that starts the next file */
        f->at[k]->out.hold = (f->venc >= 0 && f->split_at != INT64_MAX && !f->next) ? f->split_at : -1;
        audio_drain(&f->at[k]->out, false);
        if (f->at[k]->out.failed && SUCCEEDED(f->ahr)) f->ahr = last_hr();
    }
    split_end(f);
}

/* ---- Video ---- */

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

/* Drops queued video and audio until the session stops, so producers never back up */
static void file_discard_until_stop(ExportFile* f) {
    for (;;) {
        bool stopping = InterlockedCompareExchange(&f->stop, 0, 0) != 0;
        VFrame fr;
        while (vq_pop(f, &fr)) IMFMediaBuffer_Release(fr.buf);
        for (int k = 0; k < f->nat; k++) InterlockedExchange(&f->at[k]->ring.r, InterlockedCompareExchange(&f->at[k]->ring.w, 0, 0));
        if (stopping) break;
        WaitForSingleObject(f->vq_ev, 50);
    }
}

/* Time of frame k of the constant rate, 100 ns */
static int64_t grid_time(const ExportFile* f, uint64_t k) {
    uint64_t d = (uint64_t)f->fps_den * HNS;
    return (int64_t)(k / f->fps_num * d + (k % f->fps_num * d + f->fps_num / 2u) / f->fps_num);
}

/* Encoded H.264 / HEVC / AV1 / AV2 frame */
static void on_video(void* user, const RataVideoFrame* v) {
    ExportFile* f = (ExportFile*)user;
    if (v->keyframe && v->pts > f->last_key) f->last_key = v->pts;
    if (FAILED(f->vhr)) return;
    if (f->next && !f->vpassed && v->keyframe && v->pts >= f->split_t) f->vpassed = true;
    Part* p = (f->next && f->vpassed) ? f->next : f->cur;
    if (!p->vcfg) {
        uint8_t cfg[1600];
        size_t  n = 0;
        if (!rata_video_config(f->enc, cfg, sizeof(cfg), &n) || !rata_mp4_config(p->mp4, 0, cfg, n)) return;
        p->vcfg = true;
    }
    uint32_t ts = video_scale(f);
    if (!rata_mp4_write(p->mp4, 0, v->data, v->len, to_scale(v->pts - p->t0, ts), to_scale(v->dts - p->t0, ts), v->keyframe)) f->vhr = last_hr();
    else InterlockedIncrement64(&f->vframes);
}

static void mp4_put_frame(ExportFile* f, IMFMediaBuffer* buf, int64_t t) {
    if (FAILED(f->vhr)) return;
    bool key = false;
    split_by_size(f, t);
    if (!f->next && t >= f->split_at) {
        if (!split_begin(f, t)) { f->vhr = last_hr(); return; }
        key = true;
    }
    /* By time as well: with a varying frame rate the encoder's own count is not the interval */
    if (f->vo.keyint_ms && t - f->last_key >= (int64_t)f->vo.keyint_ms * 10000) key = true;
    if (key) f->last_key = t;
    BYTE* px = NULL;
    if (f->vo.color == RATA_VCOLOR_PQ && SUCCEEDED(IMFMediaBuffer_Lock(buf, &px, NULL, NULL))) {
        Part* p = f->next ? f->next : f->cur;
        float hi, avg;
        rata_hdr_light((const uint16_t*)(const void*)px, (int)f->vw, (int)f->vh, &hi, &avg);
        if (hi > p->cll)   p->cll  = hi;
        if (avg > p->fall) p->fall = avg;
        IMFMediaBuffer_Unlock(buf);
    }
    if (!rata_video_encode(f->enc, buf, t, key, on_video, f) && SUCCEEDED(f->vhr)) {
        RataVideoEncInfo in;
        rata_video_info(f->enc, &in);
        char msg[96];
        snprintf(msg, sizeof(msg), "Video encoder error (0x%08lX)", (unsigned long)in.hr);
        file_fail(f, msg);
        f->vhr = FAILED(in.hr) ? (HRESULT)in.hr : E_FAIL;
    }
}

/* BGRA, top row first -> bottom-up BGR rows padded to 4 bytes, as BI_RGB wants */
static void bgra_to_rgb24_bu(const uint8_t* p, int w, int h, uint8_t* out) {
    size_t stride = (size_t)((w * 3 + 3) & ~3);
    for (int j = 0; j < h; ++j) {
        const uint8_t* s = p + (size_t)j * (size_t)w * 4u;
        uint8_t* o = out + (size_t)(h - 1 - j) * stride;
        for (int i = 0; i < w; ++i) {
            o[i * 3]     = s[i * 4];
            o[i * 3 + 1] = s[i * 4 + 1];
            o[i * 3 + 2] = s[i * 4 + 2];
        }
        for (size_t k = (size_t)w * 3u; k < stride; ++k) o[k] = 0;
    }
}

/* Frame slot (0, 1, 2 ...) of a time in 100 ns units */
static uint64_t avi_slot(const ExportFile* f, int64_t t) {
    if (t <= 0) return 0;
    uint64_t d = (uint64_t)f->fps_den * HNS;
    return ((uint64_t)t / d) * f->fps_num + ((uint64_t)t % d * f->fps_num + d / 2u) / d;
}

/* Writes one frame into the slots up to `end`: Motion JPEG repeats the same JPEG (every player
   and editor shows it), uncompressed RGB repeats with empty chunks (6 MB a copy otherwise) */
static void avi_put_frame(ExportFile* f, IMFMediaBuffer* buf, uint64_t end) {
    if (end <= f->vslots || FAILED(f->vhr)) return;
    BYTE* p = NULL;
    DWORD len = 0;
    if (FAILED(f->vhr = IMFMediaBuffer_Lock(buf, &p, NULL, &len))) return;
    size_t px = (size_t)f->vw * (size_t)f->vh, bytes = 0;
    const uint8_t* data = NULL;
    if (len < (f->bgra ? px * 4u : px * 3u / 2u)) {
        f->vhr = E_UNEXPECTED;
    } else if (f->jpeg) {
        bytes = f->bgra ? rata_jpeg_encode_bgra(f->jpeg, p, (int)f->vw * 4, &data)
                        : rata_jpeg_encode_nv12(f->jpeg, p, (int)f->vw, p + px, (int)f->vw, &data);
        if (!bytes) f->vhr = E_OUTOFMEMORY;
    } else {
        bgra_to_rgb24_bu(p, (int)f->vw, (int)f->vh, f->rgb);
        data  = f->rgb;
        bytes = (size_t)((f->vw * 3u + 3u) & ~3u) * f->vh;
    }
    IMFMediaBuffer_Unlock(buf);
    bool whole = true;                           /* the first copy in a file carries the picture */
    while (SUCCEEDED(f->vhr) && f->vslots < end) {
        int64_t t = grid_time(f, f->vslots);
        split_by_size(f, t);
        if (!f->next && t >= f->split_at) {
            if (!split_begin(f, t)) { f->vhr = last_hr(); break; }
            f->vpassed = whole = true;
        }
        Part* q = f->next ? f->next : f->cur;
        bool ok = (whole || f->jpeg) ? rata_avi_video(q->avi, data, bytes, true) : rata_avi_video_repeat(q->avi);
        if (!ok) { f->vhr = last_hr(); break; }
        whole = false;
        f->vslots++;
        InterlockedIncrement64(&f->vframes);
    }
}

static void gif_put_frame(ExportFile* f, IMFMediaBuffer* buf, int64_t t) {
    if (FAILED(f->vhr)) return;
    split_by_size(f, t);
    if (!f->next && t >= f->split_at) {
        if (!split_begin(f, t)) { f->vhr = last_hr(); return; }
        f->vpassed = true;
    }
    Part* q   = f->next ? f->next : f->cur;
    BYTE* p   = NULL;
    DWORD len = 0;
    if (FAILED(f->vhr = IMFMediaBuffer_Lock(buf, &p, NULL, &len))) return;
    if (len < (size_t)f->vw * (size_t)f->vh * 4u) f->vhr = E_UNEXPECTED;
    else if (!rata_gif_frame(q->gif, p, (int)f->vw * 4, t - q->t0)) f->vhr = last_hr();
    else InterlockedIncrement64(&f->vframes);
    IMFMediaBuffer_Unlock(buf);
}

/* Frame `buf`, taken at `t`, is followed by another at `end`; `again`: it is in the file already */
static void put_frame(ExportFile* f, IMFMediaBuffer* buf, int64_t t, int64_t end, bool again) {
    if (f->is_avi) {
        /* AVI has a constant frame rate: the frame fills the slots up to the next one (none
           when a newer frame replaced it within the same slot) */
        avi_put_frame(f, buf, avi_slot(f, end));
        return;
    }
    if (f->is_gif) {
        if (!again) gif_put_frame(f, buf, t);
        return;
    }
    if (!again) mp4_put_frame(f, buf, t);
    if (!f->vlock) return;
    /* With FPS Lock missed grid slots repeat the frame */
    int64_t half = grid_time(f, 1) / 2;
    for (uint64_t k = 1; t + grid_time(f, k) + half <= end && SUCCEEDED(f->vhr); k++) mp4_put_frame(f, buf, t + grid_time(f, k));
}

/* ---- Writer thread ---- */

static bool codecs_open(ExportFile* f, char* why, size_t cap) {
    if (f->venc >= 0 && f->is_mp4) {
        f->enc = rata_video_open(&f->vo, why, cap);
        if (!f->enc) return false;
    }
    if (f->venc >= 0 && f->is_avi) {
        if (f->vcodec == RATA_VCODEC_RAW) f->rgb = (uint8_t*)malloc((size_t)((f->vw * 3u + 3u) & ~3u) * f->vh);
        else f->jpeg = rata_jpeg_create((int)f->vw, (int)f->vh, f->jpeg_q, (RataJpegSub)f->jpeg_sub, 0);
        if (!f->rgb && !f->jpeg) { snprintf(why, cap, "Out of memory"); return false; }
    }
    for (int k = 0; k < f->nat && f->is_mp4; k++) {
        f->at[k]->aac = rata_aac_open(f->asr, 2, aac_kbps(f->akbps), why, cap);
        if (!f->at[k]->aac) return false;
    }
    return true;
}

static void codecs_close(ExportFile* f) {
    rata_video_close(f->enc);
    f->enc = NULL;
    for (int k = 0; k < f->nat; k++) { rata_aac_close(f->at[k]->aac); f->at[k]->aac = NULL; }
    if (f->jpeg) { rata_jpeg_destroy(f->jpeg); f->jpeg = NULL; }
    free(f->rgb);
    f->rgb = NULL;
}

static void file_publish(ExportFile* f) {
    f->stat_ms = GetTickCount();
    InterlockedExchange64(&f->bytes, (LONG64)(f->bytes_done + part_size(f, f->cur) + part_size(f, f->next)));
    ULARGE_INTEGER fr;
    InterlockedExchange64(&f->free_bytes, GetDiskFreeSpaceExW(f->dir, &fr, NULL, NULL) ? (LONG64)fr.QuadPart : -1);
    if (f->enc) {
        RataVideoEncInfo in;
        char tx[160];
        rata_video_info(f->enc, &in);
        rata_video_describe(&in, f->vo.codec, tx, sizeof(tx));
        EnterCriticalSection(&f->vq_lock);
        memcpy(f->enc_text, tx, sizeof(tx));
        LeaveCriticalSection(&f->vq_lock);
    }
}

/* A failed write or encoder ends the file; false then */
static bool file_ok(ExportFile* f) {
    if (SUCCEEDED(f->vhr) && SUCCEEDED(f->ahr)) return InterlockedCompareExchange(&f->failed, 0, 0) == 0;
    char msg[96];
    describe_hr(FAILED(f->vhr) ? f->vhr : f->ahr, "Write error", msg, sizeof(msg));
    file_fail(f, msg);
    return false;
}

/* The sound up to the stop arrives a while after it */
static bool audio_all_in(const ExportFile* f) {
    LONGLONG stop = InterlockedCompareExchange64(&f->sess->clock.stop_at, 0, 0);
    return f->nat == 0 || qpc_now() - stop > InterlockedCompareExchange64(&g_audio_age, 0, 0) + g_qpc_freq * 3 / 100;
}

static DWORD WINAPI file_writer_thread(LPVOID param) {
    ExportFile* f = (ExportFile*)param;
    ExportSession* s = f->sess;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);

    char why[200] = "";
    f->cur = &f->parts[0];
    bool opened = codecs_open(f, why, sizeof(why));
    if (opened && !part_open(f, f->cur, 0)) {
        describe_hr(last_hr(), "Cannot create the file", why, sizeof(why));
        opened = false;
    }
    if (!opened) {
        file_fail(f, why);
        file_discard_until_stop(f);
        codecs_close(f);
        if (SUCCEEDED(hr_mf)) MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 1;
    }
    f->refresh_ms = GetTickCount();
    file_publish(f);

    int64_t last_pts = -1, pend_pts = 0;
    IMFMediaBuffer* pend = NULL;
    bool again = false;
    bool ok = true;

    while (ok) {
        bool stopping = InterlockedCompareExchange(&f->stop, 0, 0) != 0;
        VFrame fr;
        bool any = false;
        while (ok && vq_pop(f, &fr)) {
            any = true;
            int64_t pts = fr.pts;
            /* The first frame covers the encoder start-up, so all files start together */
            if (last_pts < 0) pts = 0;
            if (pts <= last_pts) pts = last_pts + 1000;
            last_pts = pts;
            if (pend) {
                put_frame(f, pend, pend_pts, pts, again);
                IMFMediaBuffer_Release(pend);
            }
            pend = fr.buf;
            pend_pts = pts;
            again = false;
            tracks_drain(f);
            ok = file_ok(f);
        }
        if (!ok) break;
        if (pend && f->split_at != INT64_MAX && !f->next && pend_pts < f->split_at && to_hns(clock_now(&s->clock)) > f->split_at + HNS / 2) {
            /* No new picture (a still source): the last one starts the next file */
            int64_t t = f->split_at;
            put_frame(f, pend, pend_pts, t, again);
            if (f->is_avi)      avi_put_frame(f, pend, avi_slot(f, t) + 2u);
            else if (f->is_gif) gif_put_frame(f, pend, t);
            else                mp4_put_frame(f, pend, t);
            pend_pts = last_pts = t;
            again = true;
        }
        if (f->enc && !rata_video_pump(f->enc, on_video, f) && SUCCEEDED(f->vhr)) f->vhr = E_FAIL;
        if (f->venc < 0) split_by_size(f, f->nat ? (int64_t)(f->at[0]->out.written * 10000000ULL / f->asr) : 0);
        tracks_drain(f);
        DWORD now = GetTickCount();
        if (now - f->refresh_ms >= REFRESH_MS) { f->refresh_ms = now; part_refresh(f->cur); part_refresh(f->next); }
        if (now - f->stat_ms >= 1000u) file_publish(f);
        ok = file_ok(f);
        if (stopping && !any && audio_all_in(f)) break;
        WaitForSingleObject(f->vq_ev, 8);
    }
    if (!ok) file_discard_until_stop(f);

    int64_t stop_hns = to_hns(s->stop_t);
    if (ok && pend) {
        /* The last frame lasts until the stop, like the audio */
        f->split_at = INT64_MAX;
        int64_t end = stop_hns;
        if (f->is_avi && avi_slot(f, end) <= f->vslots) end = grid_time(f, f->vslots + 1u);
        if (end <= pend_pts) end = pend_pts + 1;
        put_frame(f, pend, pend_pts, end, again);
    }
    if (pend) IMFMediaBuffer_Release(pend);
    if (ok && f->enc && !rata_video_finish(f->enc, on_video, f) && SUCCEEDED(f->vhr)) f->vhr = E_FAIL;
    f->vpassed = true;
    for (int k = 0; ok && k < f->nat; k++) {
        ATrack* t = f->at[k];
        audio_finish(&t->out, s->stop_t);
        if (t->aac && !rata_aac_finish(t->aac, on_aac, t) && SUCCEEDED(f->ahr)) f->ahr = E_FAIL;
        if (t->out.failed && SUCCEEDED(f->ahr)) f->ahr = last_hr();
    }
    if (ok) file_ok(f);
    /* Closed even after a failure: whatever was written stays playable */
    part_close(f, f->cur, f->next ? f->split_t : stop_hns);
    if (f->next) part_close(f, f->next, stop_hns);
    f->next = NULL;
    file_publish(f);
    codecs_close(f);
    if (SUCCEEDED(hr_mf)) MFShutdown();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

/* An image: the first frame, written whole; then it is done */
static DWORD WINAPI image_writer_thread(LPVOID param) {
    ExportFile* f = (ExportFile*)param;
    VFrame      fr;
    bool        got = false;
    while (!(got = vq_pop(f, &fr)) && !InterlockedCompareExchange(&f->stop, 0, 0)) WaitForSingleObject(f->vq_ev, 50);
    if (!got) got = vq_pop(f, &fr);
    if (!got) { file_fail(f, "There was no picture yet"); return 1; }
    BYTE*   p   = NULL;
    DWORD   len = 0;
    HRESULT hr  = IMFMediaBuffer_Lock(fr.buf, &p, NULL, &len);
    if (SUCCEEDED(hr)) {
        const bool   deep = f->vpix == RATA_VENC_F16;
        const size_t row  = (size_t)f->vw * (deep ? 8u : 4u);
        const RataImage im = { (int)f->vw, (int)f->vh, !deep ? RATA_IMAGE_BGRA8 : f->img_depth == RATA_IMAGE_HDR ? RATA_IMAGE_RGBA_F16_HDR : RATA_IMAGE_RGBA_F16, p, row };
        if (len < row * f->vh) hr = E_UNEXPECTED;
        else if (!rata_image_write(f->parts[0].path, &im, f->img_fmt, f->img_depth, f->jpeg_q, (RataJpegSub)f->jpeg_sub)) hr = last_hr();
        IMFMediaBuffer_Unlock(fr.buf);
    }
    IMFMediaBuffer_Release(fr.buf);
    if (FAILED(hr)) {
        char msg[96];
        describe_hr(hr, "Cannot write the image", msg, sizeof(msg));
        file_fail(f, msg);
        return 1;
    }
    f->part_no = 1;
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(f->parts[0].path, GetFileExInfoStandard, &a))
        InterlockedExchange64(&f->bytes, (LONG64)((ULONGLONG)a.nFileSizeHigh << 32 | a.nFileSizeLow));
    return 0;
}

/* Video Encoder thread: hand the frame to every file it feeds */
static void on_venc_frame(void* user, void* mf_buffer, int64_t pts, int64_t now) {
    (void)now;
    VencSlot* vs = (VencSlot*)user;
    ExportSession* s = vs->sess;
    if (!InterlockedCompareExchange(&s->venc_on, 0, 0) || InterlockedCompareExchange(&s->clock.paused, 0, 0)) return;
    if (pts < InterlockedCompareExchange64(&s->resume_hns, 0, 0)) return;        /* taken during the pause */
    pts -= to_hns(InterlockedCompareExchange64(&s->clock.skipped, 0, 0));
    for (int i = 0; i < vs->nfiles; i++) {
        ExportFile* f = &s->files[vs->files[i]];
        if (f->is_img && InterlockedExchange(&f->img_took, 1)) continue;
        EnterCriticalSection(&f->vq_lock);
        if (f->vq_count < f->vq_max) {
            int slot = (f->vq_head + f->vq_count) % EXP_VQ_LEN;
            f->vq[slot].buf = (IMFMediaBuffer*)mf_buffer;
            f->vq[slot].pts = pts;
            IMFMediaBuffer_AddRef((IMFMediaBuffer*)mf_buffer);
            f->vq_count++;
        } else if (!InterlockedCompareExchange(&f->failed, 0, 0)) {
            InterlockedIncrement64(&f->vdropped);    /* Encoder far behind: drop rather than block the capture */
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
    for (int k = 0; k < f->nat; k++) {
        free(f->at[k]->ring.buf);
        audio_free(&f->at[k]->out);
        free(f->at[k]);
        f->at[k] = NULL;
    }
    f->nat = 0;
    if (f->thread) { CloseHandle(f->thread); f->thread = NULL; }
}

static void session_release(ExportSession* s) {
    InterlockedExchange(&s->active, 0);          /* the audio thread leaves before its rings go */
    while (InterlockedCompareExchange(&s->audio_busy, 0, 0)) Sleep(0);
    s->mix_ring = NULL;
    for (int i = 0; i < s->nfiles; i++) file_free(&s->files[i]);
    s->nfiles = 0;
    s->nvencs = 0;
    s->running = false;
    s->stopping = false;
}

static ExportFile* add_file(ExportSession* s, const RataNode* ex, const RataExportFile* ef, const char* name, const char* node_name) {
    if (s->nfiles >= EXP_MAX_FILES) return NULL;
    ExportFile* f = &s->files[s->nfiles++];
    memset(f, 0, sizeof(*f));
    f->sess      = s;
    f->venc      = -1;
    f->fps_num   = 30u;
    f->fps_den   = 1u;
    snprintf(f->node_name, sizeof(f->node_name), "%s", node_name);
    f->free_bytes = -1;
    f->last_key  = 0;
    f->dup       = 1;
    InitializeCriticalSection(&f->vq_lock);
    f->vq_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    resolve_dir(ex, ef, f->dir);
    sanitize_name(name, f->tmpl, 128);
    f->split_every = (int64_t)ex->exp_split_min * 60 * HNS;
    f->split_bytes = (uint64_t)ex->exp_split_mb * 1000000u;
    f->split_at    = f->split_every ? f->split_every : INT64_MAX;
    return f;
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

static void file_set_video(ExportSession* s, ExportFile* f, const RataNode* enc, int enc_node) {
    int v = venc_slot_for(s, enc_node);
    if (v < 0) return;
    f->venc   = v;
    s->vencs[v].files[s->vencs[v].nfiles++] = (int)(f - s->files);
    if (enc->kind == RATA_NODE_IMAGE_ENC) {
        f->is_img      = true;
        f->img_fmt     = (RataImageFormat)enc->img_fmt;
        f->img_depth   = rata_image_depth(enc);
        f->jpeg_q      = (enc->venc_jpeg_q >= 1u && enc->venc_jpeg_q <= 100u) ? enc->venc_jpeg_q : 90u;
        f->jpeg_sub    = enc->venc_jpeg_sub < 3u ? enc->venc_jpeg_sub : 1u;
        f->split_every = 0;
        f->split_bytes = 0;
        f->split_at    = INT64_MAX;
        _snwprintf(f->ext_img, 7, L".%ls", rata_image_ext(f->img_fmt));
        f->ext  = f->ext_img;
        f->vpix = s->vencs[v].pix = rata_venc_color(enc) != RATA_VCOLOR_SDR ? RATA_VENC_F16 : RATA_VENC_BGRA;
        return;
    }
    f->vcodec = enc->venc_codec;
    f->vlock  = enc->scr_fps_lock;
    f->is_avi = rata_video_codec_is_avi(f->vcodec);
    f->is_gif = f->vcodec == RATA_VCODEC_GIF;
    f->is_mp4 = !f->is_avi && !f->is_gif;
    f->gif.colors  = enc->venc_gif_colors;
    f->gif.dither  = enc->venc_gif_dither;
    f->gif.quality = enc->venc_gif_q;
    f->gif.loop    = !enc->venc_gif_once;
    f->ext    = rata_video_codec_ext(f->vcodec);
    f->jpeg_q = (enc->venc_jpeg_q >= 1u && enc->venc_jpeg_q <= 100u) ? enc->venc_jpeg_q : 90u;
    f->jpeg_sub = enc->venc_jpeg_sub < 3u ? enc->venc_jpeg_sub : 1u;
    f->bgra   = f->is_gif || f->vcodec == RATA_VCODEC_RAW || (f->vcodec == RATA_VCODEC_MJPEG && f->jpeg_sub != RATA_JPEG_420);
    f->vo.color     = (uint32_t)rata_venc_color(enc);
    f->vpix = s->vencs[v].pix = f->bgra ? RATA_VENC_BGRA : f->vo.color ? RATA_VENC_P010 : RATA_VENC_NV12;
    f->vo.codec     = f->vcodec == RATA_VCODEC_AV2 ? RATA_VIDEO_AV2 : f->vcodec == RATA_VCODEC_AV1 ? RATA_VIDEO_AV1 : f->vcodec == RATA_VCODEC_HEVC ? RATA_VIDEO_HEVC : RATA_VIDEO_H264;
    f->vo.rc        = enc->venc_rc;
    f->vo.kbps      = enc->scr_bitrate_kbps;
    f->vo.max_kbps  = enc->venc_max_kbps;
    f->vo.quality   = enc->venc_quality;
    f->vo.keyint_ms = (uint32_t)enc->venc_keyint_ds * 100u;
    f->vo.bframes   = f->vcodec == RATA_VCODEC_AV1 || f->vcodec == RATA_VCODEC_AV2 ? 0u : enc->venc_bframes;
    f->vo.profile   = enc->venc_profile;
    f->vo.speed     = enc->venc_speed;
    snprintf(f->engine, sizeof(f->engine), "%s", enc->venc_engine);
    f->vo.engine    = f->engine;
}

/* Size and rate the encoder really runs at: one that was already running for another export
   keeps what it started with */
static void file_video_format(ExportFile* f, const RataNode* enc, RataVencRun* run) {
    uint32_t fps = 0;
    rata_venc_get_info(run, &f->vw, &f->vh, &fps, NULL, NULL);
    if (!f->vw || !f->vh) rata_screen_resolve_dims(enc, &f->vw, &f->vh);
    if (f->is_img) return;
    rata_node_fps(enc, &f->fps_num, &f->fps_den);
    if (fps && fps != enc->scr_fps) { f->fps_num = fps; f->fps_den = 1u; }
    f->vo.w       = f->vw;
    f->vo.h       = f->vh;
    f->vo.fps_num = f->fps_num;
    f->vo.fps_den = f->fps_den;
    if (!f->vo.kbps) f->vo.kbps = auto_kbps(f);
    uint32_t sz = f->bgra ? f->vw * f->vh * 4u : f->vpix == RATA_VENC_P010 ? f->vw * f->vh * 3u : f->vw * f->vh * 3u / 2u;
    f->vq_max = sz ? (int)(EXP_VQ_BYTES / sz) : 16;
    if (f->vq_max < 8) f->vq_max = 8;
    if (f->vq_max > EXP_VQ_LEN) f->vq_max = EXP_VQ_LEN;
}

/* Format of the file's audio, from its (first) Audio Encoder. In an MP4 it is AAC, in an AVI
   PCM with the encoder's sample format, else the encoder's own format. */
static void file_set_audio(ExportFile* f, const RataNode* enc) {
    f->acodec  = f->is_mp4 ? RATA_ACODEC_AAC : enc->aenc_codec;
    f->akbps   = enc->aenc_bitrate_kbps;
    f->asr     = enc->aenc_sample_rate ? enc->aenc_sample_rate : 48000u;
    f->afmt    = (enc->aenc_fmt < RATA_PCM_COUNT) ? (RataPcmFormat)enc->aenc_fmt : RATA_PCM_S24;
    f->dither  = (enc->aenc_dither < RATA_DITHER_COUNT) ? (RataDither)enc->aenc_dither : RATA_DITHER_TPDF;
    f->flac_level = enc->aenc_flac_level <= 8u ? enc->aenc_flac_level : 5;
    if (!f->is_avi && (f->acodec == RATA_ACODEC_AAC || f->acodec == RATA_ACODEC_MP3)) f->asr = aac_sr(f->asr);
    if (f->venc < 0) {
        f->ext     = rata_audio_codec_ext(f->acodec);
        f->is_wav  = (f->acodec == RATA_ACODEC_WAV);
        f->is_flac = (f->acodec == RATA_ACODEC_FLAC);
        f->is_mp3  = (f->acodec == RATA_ACODEC_MP3);
        f->is_mp4  = !f->is_wav && !f->is_flac && !f->is_mp3;
        if (f->is_flac && f->afmt > RATA_PCM_S24) f->afmt = RATA_PCM_S24;
    }
}

/* enc_node -1: the session mix */
static bool file_add_track(ExportFile* f, const RataNode* enc, int enc_node, const char* name) {
    if (f->nat >= EXP_MAX_TRACKS) return false;
    ATrack* t = (ATrack*)calloc(1, sizeof(ATrack));
    if (!t) return false;
    t->ring.buf = (float*)calloc((size_t)EXP_RING_FRAMES * 2u, sizeof(float));
    if (!t->ring.buf) { free(t); return false; }
    t->file  = f;
    t->index = f->nat;
    t->enc   = enc_node;
    snprintf(t->name, sizeof(t->name), "%s", name);
    audio_init(&t->out, &t->ring, &f->sess->clock, f->asr, enc->aenc_offset_ms, track_sink, t);
    rata_pcm_conv_init(&t->conv, f->is_avi ? f->afmt : RATA_PCM_S16, f->dither, 2);
    f->at[f->nat++] = t;
    if (enc_node < 0) f->sess->mix_ring = &t->ring;
    return true;
}

static bool start_failed(ExportSession* s, char* msg, size_t cap, const char* why) {
    if (msg) snprintf(msg, cap, "%s", why);
    InterlockedExchange(&s->venc_on, 0);
    for (int v = 0; v < s->nvencs; v++) {
        if (s->vencs[v].run) rata_venc_stop(s->vencs[v].run);
        s->vencs[v].run = NULL;
    }
    session_release(s);
    return false;
}

bool rata_export_start(int export_node, const RataAppState* st, char* msg, size_t cap) {
    if (!g_exp_inited) rata_export_init_all();
    if (msg && cap) msg[0] = '\0';
    if (!rata_export_check(st, export_node, msg, cap)) return false;
    ExportSession* s = g_sess[export_node];
    if (!s) {
        s = g_sess[export_node] = (ExportSession*)calloc(1, sizeof(ExportSession));
        if (!s) { if (msg) snprintf(msg, cap, "Out of memory"); return false; }
        g_sess_list[g_n_sess] = s;
        InterlockedIncrement(&g_n_sess);
    }
    if (rata_export_is_recording(export_node) || s->running) {
        if (msg) snprintf(msg, cap, "Still finishing the previous files");
        return false;
    }

    const RataNode* ex = &st->nodes[export_node];
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, export_node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);

    s->nfiles = 0;
    s->nvencs = 0;
    s->mix_ring = NULL;
    memset(s->mix_member, 0, sizeof(s->mix_member));
    memset(s->mix_acc, 0, sizeof(s->mix_acc));
    memset(&s->clock, 0, sizeof(s->clock));
    s->resume_hns = 0;
    s->has_error = false;
    s->stopping = false;
    s->status[0] = '\0';
    s->grid_num = 0;
    GetLocalTime(&s->start_local);

    int v0 = -1;                                 /* the picture of the single file */
    for (int k = nv - 1; k >= 0; k--) if (st->nodes[venc[k]].kind == RATA_NODE_VIDEO_ENC) v0 = venc[k];
    bool split  = (ex->exp_mode != RATA_EXPORT_SINGLE);
    bool single = (ex->exp_mode != RATA_EXPORT_SPLIT) && (v0 >= 0 || na > 0);
    bool ok = true;

    for (int k = 0; ok && k < nv + na; k++) {
        int e = (k < nv) ? venc[k] : aenc[k - nv];
        const RataNode* en = &st->nodes[e];
        if (!split && en->kind != RATA_NODE_IMAGE_ENC) continue;
        const RataExportFile* ef = NULL;
        for (int i = 0; i < RATA_EXPORT_MAX_FILES; i++) if (ex->exp_files[i].enc_node == e) ef = &ex->exp_files[i];
        ExportFile* f = add_file(s, ex, ef, ef ? rata_text_get(ef->name) : "", en->name);
        if (!f) { ok = false; break; }
        if (k < nv) {
            file_set_video(s, f, en, e);
        } else {
            file_set_audio(f, en);
            ok = file_add_track(f, en, e, en->name);
        }
    }
    if (single && ok) {
        ExportFile* f = add_file(s, ex, NULL, ex->exp_mix_name, ex->name);
        ok = f != NULL;
        if (ok && v0 >= 0) file_set_video(s, f, &st->nodes[v0], v0);
        if (ok && na > 0 && !f->is_gif) {
            const RataNode* a0 = &st->nodes[aenc[0]];
            file_set_audio(f, a0);
            /* Tracks: the mix, every encoder on its own, or both (the mix first: players use it) */
            bool many = na > 1 && (f->is_mp4 || f->is_avi) && ex->exp_tracks != RATA_TRACKS_MIXED;
            if (!many || ex->exp_tracks == RATA_TRACKS_BOTH) {
                ok = file_add_track(f, a0, -1, na > 1 ? "Mix" : a0->name);
                for (int k = 0; k < na; k++) s->mix_member[aenc[k]] = true;
            }
            for (int k = 0; many && ok && k < na; k++) ok = file_add_track(f, &st->nodes[aenc[k]], aenc[k], st->nodes[aenc[k]].name);
        }
    }
    if (!ok) return start_failed(s, msg, cap, "Out of memory");

    /* Where the files go, before anything starts */
    for (int i = 0; i < s->nfiles; i++) {
        if (!create_dir_tree(s->files[i].dir)) {
            char why[160];
            snprintf(why, sizeof(why), "Cannot use the folder of %s", s->files[i].node_name);
            return start_failed(s, msg, cap, why);
        }
    }
    pick_take(s);
    for (int i = 0; i < s->nfiles; i++) {
        if (!unique_path(s, &s->files[i], 1, s->files[i].parts[0].path)) {
            return start_failed(s, msg, cap, GetLastError() == ERROR_FILENAME_EXCED_RANGE ? "The path of the file is too long" : "No free file name in the folder");
        }
    }

    /* The encoders first (they say what size they run at; frames wait in the queues), then the
       writers */
    s->clock.t0 = qpc_now();
    for (int v = 0; v < s->nvencs; v++) {
        const RataNode* en = &st->nodes[s->vencs[v].node];
        for (int k = 0; k < s->vencs[v].nfiles; k++) s->files[s->vencs[v].files[k]].vq_max = 8;
        InterlockedExchange(&s->venc_on, 1);
        s->vencs[v].run = rata_venc_start_ex(s->vencs[v].node, st, s->clock.t0, s->vencs[v].pix, on_venc_frame, &s->vencs[v]);
        if (!s->vencs[v].run) {
            char why[160];
            snprintf(why, sizeof(why), "Cannot start %s", en->name);
            return start_failed(s, msg, cap, why);
        }
        for (int k = 0; k < s->vencs[v].nfiles; k++) {
            ExportFile* f = &s->files[s->vencs[v].files[k]];
            file_video_format(f, en, s->vencs[v].run);
            if (!s->grid_num && !f->is_img) { s->grid_num = f->fps_num; s->grid_den = f->fps_den; }
        }
    }
    s->running = true;
    for (int i = 0; i < s->nfiles; i++) {
        s->files[i].thread = CreateThread(NULL, 0, s->files[i].is_img ? image_writer_thread : file_writer_thread, &s->files[i], 0, NULL);
        if (!s->files[i].thread) file_fail(&s->files[i], "Cannot start writing");
    }
    MemoryBarrier();
    InterlockedExchange(&s->active, 1);
    s->only_images = !single && na == 0 && v0 < 0;
    snprintf(s->status, sizeof(s->status), "%s %d file%s", s->only_images ? "Saving" : "Recording", s->nfiles, s->nfiles == 1 ? "" : "s");
    return true;
}

void rata_export_pause(int export_node, bool pause) {
    if (!rata_export_is_recording(export_node)) return;
    ExportSession* s = g_sess[export_node];
    bool is = InterlockedCompareExchange(&s->clock.paused, 0, 0) != 0;
    if (pause == is) return;
    LONGLONG now = qpc_now();
    if (pause) {
        InterlockedIncrement(&s->clock.seq);
        InterlockedExchange64(&s->clock.pause_at, now);
        InterlockedExchange(&s->clock.paused, 1);
        InterlockedIncrement(&s->clock.seq);
        return;
    }
    LONGLONG gone = now - s->clock.pause_at;
    if (s->grid_num) {
        /* Whole frames, all pauses together, so the pictures stay on their grid */
        double fr = (double)s->grid_num / (double)s->grid_den / (double)g_qpc_freq;
        double n  = floor((double)(s->clock.skipped + gone) * fr);
        LONGLONG total = (LONGLONG)llround(n / fr);
        gone = total > s->clock.skipped ? total - s->clock.skipped : 0;
    }
    InterlockedExchange64(&s->resume_hns, to_hns(now - s->clock.t0));
    InterlockedIncrement(&s->clock.seq);
    InterlockedExchange64(&s->clock.last_from, s->clock.pause_at);
    InterlockedExchange64(&s->clock.last_to, now);
    InterlockedExchange64(&s->clock.last_gone, gone);
    InterlockedExchangeAdd64(&s->clock.skipped, gone);
    InterlockedExchange(&s->clock.paused, 0);
    InterlockedIncrement(&s->clock.seq);
}

static void session_stop(ExportSession* s) {
    if (!s->running || s->stopping) return;
    s->stopping = true;
    LONGLONG now = qpc_now();
    InterlockedExchange64(&s->clock.stop_at, now);
    s->stop_t = clock_now(&s->clock);
    /* The pictures stop first so the writers see every last one; the audio thread goes on until
       the sound of this moment has come (clock_sound, audio_all_in) */
    for (int v = 0; v < s->nvencs; v++) {
        if (s->vencs[v].run) rata_venc_stop(s->vencs[v].run);
        s->vencs[v].run = NULL;
    }
    InterlockedExchange(&s->venc_on, 0);
    for (int i = 0; i < s->nfiles; i++) {
        InterlockedExchange(&s->files[i].stop, 1);
        SetEvent(s->files[i].vq_ev);
    }
    snprintf(s->status, sizeof(s->status), "Finishing files...");
}

void rata_export_stop(int export_node) {
    ExportSession* s = sess_of(export_node);
    if (s) session_stop(s);
}

/* What was lost on the way, for the status */
static void session_losses(const ExportSession* s, uint64_t* frames, double* audio_s) {
    *frames = 0;
    *audio_s = 0.0;
    for (int i = 0; i < s->nfiles; i++) {
        const ExportFile* f = &s->files[i];
        *frames += (uint64_t)InterlockedCompareExchange64((volatile LONG64*)&f->vdropped, 0, 0);
        if (InterlockedCompareExchange((volatile LONG*)&f->failed, 0, 0)) continue;
        for (int k = 0; k < f->nat; k++) {
            LONG sr = InterlockedCompareExchange((volatile LONG*)&f->at[k]->ring.push_sr, 0, 0);
            double d = (double)InterlockedCompareExchange64((volatile LONG64*)&f->at[k]->ring.dropped_total, 0, 0) / (double)(sr > 0 ? sr : 48000);
            if (d > *audio_s) *audio_s = d;
        }
    }
}

/* Encoders whose images have their picture are not needed any more; with nothing but images the session ends */
static void session_images(ExportSession* s) {
    if (!s->running || s->stopping) return;
    bool all = s->only_images;
    for (int v = 0; v < s->nvencs; v++) {
        bool took = true;
        for (int k = 0; k < s->vencs[v].nfiles; k++) {
            ExportFile* f = &s->files[s->vencs[v].files[k]];
            took = took && f->is_img && (InterlockedCompareExchange(&f->img_took, 0, 0) || InterlockedCompareExchange(&f->failed, 0, 0));
        }
        if (took && s->vencs[v].run) {
            rata_venc_stop(s->vencs[v].run);
            s->vencs[v].run = NULL;
        }
        all = all && took;
    }
    if (all) session_stop(s);
}

/* Reaps a stopped session once all writers have finished. */
static void session_reap(ExportSession* s) {
    session_images(s);
    if (!s->running || !s->stopping) return;
    for (int i = 0; i < s->nfiles; i++) {
        if (s->files[i].thread && WaitForSingleObject(s->files[i].thread, 0) != WAIT_OBJECT_0) return;
    }
    int failed = 0, n = 0;
    char first_err[96] = "";
    for (int i = 0; i < s->nfiles; i++) {
        ExportFile* f = &s->files[i];
        n += f->part_no > 0 ? f->part_no : 1;
        if (f->failed) {
            if (!failed) snprintf(first_err, sizeof(first_err), "%s", f->error);
            failed++;
        }
    }
    uint64_t lost_v;
    double   lost_a;
    session_losses(s, &lost_v, &lost_a);
    if (failed) {
        s->has_error = true;
        snprintf(s->status, sizeof(s->status), "%d of %d file%s failed: %s", failed, s->nfiles, s->nfiles == 1 ? "" : "s", first_err);
    } else {
        int k = snprintf(s->status, sizeof(s->status), "Saved %d file%s", n, n == 1 ? "" : "s");
        if (lost_v) k += snprintf(s->status + k, sizeof(s->status) - (size_t)k, " · %llu video frames dropped", (unsigned long long)lost_v);
        if (lost_a > 0.0) snprintf(s->status + k, sizeof(s->status) - (size_t)k, " · %.1f s of audio lost (silence)", lost_a);
    }
    session_release(s);
}

bool rata_export_is_recording(int export_node) {
    if (export_node >= 0 && export_node < RATA_MAX_NODES && g_far[export_node]) return g_far[export_node]->recording;
    ExportSession* s = sess_of(export_node);
    if (!s) return false;
    session_reap(s);
    return s->running && !s->stopping;
}

bool rata_export_any_active(void) {
    if (!g_exp_inited) return false;
    for (int i = 0; i < g_n_sess; i++) {
        session_reap(g_sess_list[i]);
        if (g_sess_list[i]->running) return true;
    }
    return false;
}

void rata_export_get_status(int export_node, RataExportStatus* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->remain_s = UINT32_MAX;
    if (export_node >= 0 && export_node < RATA_MAX_NODES && g_far[export_node]) { *out = *g_far[export_node]; return; }
    ExportSession* s = sess_of(export_node);
    if (!s) return;
    session_reap(s);
    out->recording = s->running && !s->stopping;
    out->finishing = s->running && s->stopping;
    out->paused    = out->recording && InterlockedCompareExchange(&s->clock.paused, 0, 0) != 0;
    out->num_files = s->nfiles;
    bool any_failed = false;
    if (s->running) {
        LONGLONG t = s->stopping ? s->stop_t : clock_now(&s->clock);
        out->elapsed_ms = t > 0 ? (uint64_t)(to_hns(t) / 10000) : 0u;
        for (int v = 0; v < s->nvencs; v++) {
            if (!s->vencs[v].run) continue;
            if (rata_venc_uses_gpu(s->vencs[v].run)) out->gpu_encoders++;
            else                                     out->cpu_encoders++;
        }
        for (int i = 0; i < s->nfiles; i++) {
            ExportFile* f = &s->files[i];
            for (int k = 0; k < f->nat && s->nvencs > 0; k++) {
                AudioOut* a = &f->at[k]->out;
                if (!InterlockedCompareExchange(&a->off_valid, 0, 0)) continue;
                int off = (int)InterlockedCompareExchange(&a->off_us, 0, 0);
                if (!out->av_valid || abs(off) > abs(out->av_offset_us)) {
                    out->av_offset_us = off;
                    out->av_start_us  = (int)InterlockedCompareExchange(&a->start_off_us, 0, 0);
                }
                out->av_valid = true;
            }
            out->bytes_written += (uint64_t)InterlockedCompareExchange64(&f->bytes, 0, 0);
            if (f->enc_text[0] && !out->enc_text[0]) {
                EnterCriticalSection(&f->vq_lock);
                memcpy(out->enc_text, f->enc_text, sizeof(out->enc_text));
                LeaveCriticalSection(&f->vq_lock);
            }
            if (InterlockedCompareExchange(&f->failed, 0, 0)) {
                any_failed = true;
                if (!s->stopping) snprintf(s->status, sizeof(s->status), "Failed: %s", f->error);
            }
        }
        double lost_a;
        session_losses(s, &out->dropped_frames, &lost_a);
        out->lost_audio_ms = (uint32_t)(lost_a * 1000.0);
        /* How long the drives last: every file on a drive fills it at its average rate so far */
        for (int i = 0; i < s->nfiles && out->elapsed_ms >= 3000u; i++) {
            LONG64 fr = InterlockedCompareExchange64(&s->files[i].free_bytes, 0, 0);
            if (fr < 0) continue;
            double rate = 0.0;
            for (int k = 0; k < s->nfiles; k++) {
                if (_wcsnicmp(s->files[k].dir, s->files[i].dir, 2) == 0 && !s->files[k].failed)
                    rate += (double)InterlockedCompareExchange64(&s->files[k].bytes, 0, 0) * 1000.0 / (double)out->elapsed_ms;
            }
            if (rate <= 0.0) continue;
            double left = (double)fr / rate;
            if (left < (double)out->remain_s) out->remain_s = (uint32_t)left;
        }
    }
    out->has_error = s->has_error || any_failed;
    snprintf(out->status_text, sizeof(out->status_text), "%s", s->status);
}

void rata_export_update_live(const RataAppState* st) {
    rata_stream_update_live(st);   /* live Stream nodes follow the same graph changes */
    if (!g_exp_inited || !st) return;
    for (int i = 0; i < g_n_sess; i++) {
        ExportSession* s = g_sess_list[i];
        if (!s->running || s->stopping) continue;
        for (int v = 0; v < s->nvencs; v++) {
            /* A deleted encoder keeps recording its last sources; a node that reuses the slot
               is not it, so it does not take over */
            const RataNode* en = &st->nodes[s->vencs[v].node];
            if (s->vencs[v].run && en->used && rata_node_is_venc(en->kind)) rata_venc_update_live(s->vencs[v].run, st);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
   Live audio feeds (Stream nodes): the same ring, resampler and A/V sync as a file track,
   delivering 16-bit packets to a callback instead of a writer
   --------------------------------------------------------------------------------------------- */
#define FEED_MAX 256
struct RataAudioFeed {
    int           slot;
    bool          member[RATA_MAX_NODES];     /* the encoder nodes it mixes */
    RecClock      clock;
    AudioRing     ring;
    AudioOut      out;
    RataPcmConv   conv;
    void        (*cb)(void* user, const int16_t* lr, uint32_t frames, uint64_t first_frame);
    void*         user;
    float         acc[EXP_MAX_STEP * 2u];     /* audio thread: sum of the members in this step */
};
static RataAudioFeed* volatile g_feeds[FEED_MAX];
static volatile LONG           g_feed_top;              /* slots used so far */
static volatile LONG           g_feed_busy[FEED_MAX];   /* audio thread inside slot i: set before reading it */

static bool feed_sink(void* user, const float* lr, uint32_t n, uint64_t first) {
    RataAudioFeed* f = (RataAudioFeed*)user;
    int16_t s16[EXP_AUDIO_PKT * 2u];
    rata_pcm_convert(&f->conv, lr, n, (uint8_t*)s16);
    f->cb(f->user, s16, n, first);
    return true;
}

RataAudioFeed* rata_audio_feed_create(const int* enc_nodes, int n, uint32_t out_sr, int64_t t0_qpc, int offset_ms, int dither,
                                      void (*cb)(void*, const int16_t*, uint32_t, uint64_t), void* user) {
    if (!enc_nodes || n < 1 || !cb) return NULL;
    if (!g_exp_inited) rata_export_init_all();
    RataAudioFeed* f = (RataAudioFeed*)calloc(1, sizeof(RataAudioFeed));
    if (!f) return NULL;
    bool any = false;
    for (int i = 0; i < n; i++) if (enc_nodes[i] >= 0 && enc_nodes[i] < RATA_MAX_NODES) f->member[enc_nodes[i]] = any = true;
    f->ring.buf = (float*)calloc((size_t)EXP_RING_FRAMES * 2u, sizeof(float));
    f->clock.t0 = (LONGLONG)t0_qpc;
    f->cb       = cb;
    f->user     = user;
    audio_init(&f->out, &f->ring, &f->clock, out_sr, offset_ms, feed_sink, f);
    rata_pcm_conv_init(&f->conv, RATA_PCM_S16, (dither >= 0 && dither < RATA_DITHER_COUNT) ? (RataDither)dither : RATA_DITHER_TPDF, 2);
    if (!f->ring.buf || !any) { free(f->ring.buf); free(f); return NULL; }
    for (int i = 0; i < FEED_MAX; i++) {
        f->slot = i;
        if (InterlockedCompareExchangePointer((PVOID volatile*)&g_feeds[i], f, NULL) != NULL) continue;
        if (i >= g_feed_top) InterlockedExchange(&g_feed_top, i + 1);
        return f;
    }
    free(f->ring.buf);
    free(f);
    return NULL;
}

void rata_audio_feed_drain(RataAudioFeed* f) {
    if (f) audio_drain(&f->out, false);
}

void rata_audio_feed_destroy(RataAudioFeed* f) {
    if (!f) return;
    InterlockedCompareExchangePointer((PVOID volatile*)&g_feeds[f->slot], NULL, f);
    while (InterlockedCompareExchange(&g_feed_busy[f->slot], 0, 0)) Sleep(0);   /* a push in flight ends */
    free(f->ring.buf);
    audio_free(&f->out);
    free(f);
}

/* Audio thread: one encoder's block joins the mix of the feeds it belongs to, or (enc_node < 0,
   end of the engine block) the finished mixes go to their rings */
static void feeds_step(int enc_node, const float* lr, uint32_t frames, uint32_t sr, LONGLONG end) {
    for (int i = 0; i < g_feed_top; i++) {
        if (!g_feeds[i]) continue;
        InterlockedExchange(&g_feed_busy[i], 1);
        /* destroy() clears the slot, then waits for busy to drop: a feed read here stays valid */
        RataAudioFeed* f = (RataAudioFeed*)InterlockedCompareExchangePointer((PVOID volatile*)&g_feeds[i], NULL, NULL);
        if (f && enc_node < 0) {
            ring_push(&f->ring, f->acc, frames, sr, false, end - f->clock.t0);
            memset(f->acc, 0, frames * 2u * sizeof(float));
        } else if (f && f->member[enc_node]) {
            for (uint32_t n = 0; n < frames * 2u; n++) f->acc[n] += lr[n];
        }
        InterlockedExchange(&g_feed_busy[i], 0);
    }
}

/* When the end of a block happened (QPC) */
static LONGLONG sound_end(uint32_t age, uint32_t sr) {
    return qpc_now() - (LONGLONG)((double)age / (double)sr * (double)g_qpc_freq);
}

void rata_export_push_audio(int enc_node, const float* lr, uint32_t frames, uint32_t sr, bool muted, uint32_t age) {
    if (enc_node < 0 || enc_node >= RATA_MAX_NODES || frames == 0u || frames > EXP_MAX_STEP || sr == 0u) return;
    if (!muted && lr) feeds_step(enc_node, lr, frames, sr, 0);
    if (!g_exp_inited) return;
    LONGLONG end = sound_end(age, sr), len = (LONGLONG)frames * g_qpc_freq / (LONGLONG)sr, t;
    for (int i = 0; i < g_n_sess; i++) {
        ExportSession* s = g_sess_list[i];
        if (!InterlockedCompareExchange(&s->active, 0, 0)) continue;
        InterlockedExchange(&s->audio_busy, 1);
        if (InterlockedCompareExchange(&s->active, 0, 0)) {
            bool in = clock_sound(&s->clock, end, len, &t);
            for (int k = 0; in && k < s->nfiles; k++) {
                ExportFile* f = &s->files[k];
                for (int a = 0; a < f->nat; a++) if (f->at[a]->enc == enc_node) ring_push(&f->at[a]->ring, lr, frames, sr, muted, t);
            }
            if (s->mix_ring && s->mix_member[enc_node] && !muted && lr) {
                for (uint32_t n = 0; n < frames * 2u; n++) s->mix_acc[n] += lr[n];
            }
        }
        InterlockedExchange(&s->audio_busy, 0);
    }
}

void rata_export_audio_step_end(uint32_t frames, uint32_t sr, uint32_t age) {
    if (frames == 0u || frames > EXP_MAX_STEP || sr == 0u) return;
    LONGLONG end = sound_end(age, sr), len = (LONGLONG)frames * g_qpc_freq / (LONGLONG)sr, t;
    InterlockedExchange64(&g_audio_age, (LONGLONG)((double)age / (double)sr * (double)g_qpc_freq));
    feeds_step(-1, NULL, frames, sr, end);
    if (!g_exp_inited) return;
    for (int i = 0; i < g_n_sess; i++) {
        ExportSession* s = g_sess_list[i];
        if (!InterlockedCompareExchange(&s->active, 0, 0)) continue;
        InterlockedExchange(&s->audio_busy, 1);
        if (InterlockedCompareExchange(&s->active, 0, 0) && s->mix_ring) {
            if (clock_sound(&s->clock, end, len, &t)) ring_push(s->mix_ring, s->mix_acc, frames, sr, false, t);
            memset(s->mix_acc, 0, frames * 2u * sizeof(float));
        }
        InterlockedExchange(&s->audio_busy, 0);
    }
}

void rata_export_shutdown_all(void) {
    if (!g_exp_inited) return;
    for (int i = 0; i < rata_top.nodes; i++) rata_export_stop(i);            /* all together, then wait */
    /* Time for the writers to finish; one that does not leaves a file that plays up to its last
       second or two */
    ULONGLONG end = GetTickCount64() + 15000;
    for (int i = 0; i < g_n_sess; i++) {
        ExportSession* s = g_sess_list[i];
        for (int k = 0; s->running && k < s->nfiles; k++) {
            ULONGLONG now = GetTickCount64();
            if (s->files[k].thread) WaitForSingleObject(s->files[k].thread, now < end ? (DWORD)(end - now) : 0);
        }
        session_reap(s);
    }
}
