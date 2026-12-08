#ifndef RATA_FXDSP_H
#define RATA_FXDSP_H

/* DSP building blocks of the Overdrive / Distortion / Fuzz / Delay / Reverb / Mic processors:
   stereo biquads, low-latency polyphase IIR oversampling, LUT waveshapers with first-order
   antiderivative anti-aliasing (ADAA), curve sampling and fractional delay lines.
   Everything here is allocation-free once created and cheap enough for the audio thread. */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include "../../common/rata_types.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---- Biquad (transposed direct form II, two channels) -------------------------------------- */
typedef struct RataBq {
    float b0, b1, b2, a1, a2;
    float s1[2], s2[2];
} RataBq;

static inline float rata_bq_tick(RataBq* q, int ch, float x)
{
    float y = q->b0 * x + q->s1[ch];
    q->s1[ch] = q->b1 * x - q->a1 * y + q->s2[ch];
    q->s2[ch] = q->b2 * x - q->a2 * y;
    return y;
}

void   rata_bq_identity(RataBq* q);
void   rata_bq_clear(RataBq* q);
void   rata_bq_flush(RataBq* q);                 /* Flush denormal states (call once per block) */
bool   rata_bq_is_identity(const RataBq* q);
void   rata_bq_lp(RataBq* q, double f, double Q, double sr);
void   rata_bq_hp(RataBq* q, double f, double Q, double sr);
void   rata_bq_peak(RataBq* q, double f, double Q, double db, double sr);
void   rata_bq_lowshelf(RataBq* q, double f, double Q, double db, double sr);
void   rata_bq_highshelf(RataBq* q, double f, double Q, double db, double sr);
void   rata_bq_lp1(RataBq* q, double f, double sr);
void   rata_bq_hp1(RataBq* q, double f, double sr);
/* First-order analog prototype (B1 s + B0) / (A1 s + A0), bilinear with prewarp at fw */
void   rata_bq_analog1(RataBq* q, double B1, double B0, double A1, double A0, double fw, double sr);
/* Keeps coefficients, runs one block of interleaved stereo in place */
void   rata_bq_run(RataBq* q, float* lr, uint32_t frames);
double rata_bq_mag_db(const RataBq* q, double f, double sr);

/* ---- Polyphase IIR half-band oversampling (2x per stage, up to 16x) ------------------------ */
#define RATA_HB_MAX_COEF 14
#define RATA_OS_MAX_STAGES 4

typedef struct RataHbStage {
    int   nc;
    float c[RATA_HB_MAX_COEF];
    float ux[2][RATA_HB_MAX_COEF], uy[2][RATA_HB_MAX_COEF];   /* Upsampler states per channel */
    float dx[2][RATA_HB_MAX_COEF], dy[2][RATA_HB_MAX_COEF];   /* Downsampler states */
} RataHbStage;

typedef struct RataOs {
    int         stages;          /* 0 = 1x ... 4 = 16x */
    RataHbStage st[RATA_OS_MAX_STAGES];
    float*      tmp[2];          /* Two scratch buffers of RATA_OS_SCRATCH floats each */
    int         latency;         /* Base-rate samples of delay (low frequencies) for dry alignment */
} RataOs;

#define RATA_OS_SCRATCH (1024u * 16u * 2u)

/* Designs the filters for `stages` (keeps the scratch pointers); clears the state */
void   rata_os_setup(RataOs* os, int stages);
void   rata_os_clear(RataOs* os);
/* Upsamples `frames` stereo frames; returns the oversampled interleaved buffer (frames << stages) */
float* rata_os_up(RataOs* os, const float* lr, uint32_t frames);
/* Downsamples the buffer returned by rata_os_up (processed in place) back into lr */
void   rata_os_down(RataOs* os, const float* os_lr, float* lr, uint32_t frames);
/* Stopband rejection actually achieved by the design of one stage (for tests) */
int    rata_os_stage_coefs(int stage);

/* ---- LUT waveshaper with ADAA ------------------------------------------------------------- */
#define RATA_SHAPE_N 8192

typedef struct RataShape {
    float  range;                /* Table spans [-range, range] (one period when periodic) */
    float  scale;                /* RATA_SHAPE_N / (2 range) */
    bool   periodic;
    float  f[RATA_SHAPE_N + 1];
    double F[RATA_SHAPE_N + 1];  /* Exact antiderivative of the linearly interpolated f */
} RataShape;

typedef double (*RataShapeFn)(double x, const void* ctx);

void   rata_shape_build(RataShape* sh, RataShapeFn fn, const void* ctx, float range, bool periodic);
/* f[] filled by the caller: computes F */
void   rata_shape_finish(RataShape* sh);
float  rata_shape_f(const RataShape* sh, float x);
double rata_shape_F(const RataShape* sh, double x);

typedef struct RataAdaa {
    float  x1[2];
    double F1[2];
} RataAdaa;

static inline float rata_adaa_tick(const RataShape* sh, RataAdaa* a, int ch, float x)
{
    double F0 = rata_shape_F(sh, (double)x);
    float  d  = x - a->x1[ch];
    float  y;
    if (d > 1e-5f || d < -1e-5f) y = (float)((F0 - a->F1[ch]) / (double)d);
    else                         y = rata_shape_f(sh, 0.5f * (x + a->x1[ch]));
    a->x1[ch] = x;
    a->F1[ch] = F0;
    return y;
}

/* ---- Curves ------------------------------------------------------------------------------- */
/* Samples a point curve (same spline as the editor) at n uniform x_norm positions */
void   rata_curve_sample(const RataEqCurve* c, float* out, int n);

/* ---- Fractional delay line (power-of-two ring, one channel) -------------------------------- */
typedef struct RataDl {
    float*   buf;
    uint32_t mask;
    uint32_t w;
} RataDl;

bool   rata_dl_alloc(RataDl* d, uint32_t min_len);
void   rata_dl_free(RataDl* d);
void   rata_dl_clear(RataDl* d);

static inline void rata_dl_write(RataDl* d, float x)
{
    d->buf[d->w] = x;
    d->w = (d->w + 1u) & d->mask;
}

/* Read before writing the current sample: x[n - delay] (delay >= 2 for the 4-point
   interpolation), cubic Hermite */
static inline float rata_dl_read(const RataDl* d, float delay)
{
    if (delay < 2.0f) delay = 2.0f;
    float    fl = (float)(int)delay;
    float    t  = delay - fl;
    uint32_t i  = (d->w - (uint32_t)fl) & d->mask;   /* sample at integer delay fl */
    float y0 = d->buf[(i + 1u) & d->mask];             /* delay fl - 1 */
    float y1 = d->buf[i];                              /* delay fl     */
    float y2 = d->buf[(i - 1u) & d->mask];             /* delay fl + 1 */
    float y3 = d->buf[(i - 2u) & d->mask];             /* delay fl + 2 */
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

static inline float rata_dl_read_int(const RataDl* d, uint32_t delay)
{
    return d->buf[(d->w - delay) & d->mask];
}

/* Channel c of an interleaved block goes in, and comes out `delay` samples later (0: as it is) at o[0], o[stride] ... */
static inline void rata_dl_block(RataDl* d, const float* lr, uint32_t c, uint32_t delay, float* o, uint32_t stride, uint32_t n)
{
    for (uint32_t f = 0; f < n; ) {
        const uint32_t w = d->w, r = (w - delay) & d->mask;
        uint32_t k = d->mask + 1u - (w > r ? w : r);
        if (k > n - f) k = n - f;
        if (delay > 0u && k > delay) k = delay;                 /* what it reads is written by then */
        float *in = d->buf + w, *out = d->buf + r;
        for (uint32_t i = 0; i < k; ++i) in[i] = lr[(f + i) * 2u + c];
        for (uint32_t i = 0; i < k; ++i) o[(f + i) * stride] = out[i];
        d->w = (w + k) & d->mask;
        f += k;
    }
}

/* ---- Small helpers ------------------------------------------------------------------------ */
/* Detectors do these for every sample. Written out they cost a third of the library's, and a loop
   over several values becomes vectors. Good to a few units in the last place of a float. */
static inline float rata_db_to_lin(float db)
{
    float x = db * 0.16609640474436813f;                 /* 2^x */
    x = x > -126.0f ? x : -126.0f;
    x = x < 127.0f ? x : 127.0f;
    int32_t k = (int32_t)(x + 256.5f) - 256;
    float   r = x - (float)k;
    float   p = 1.0f + r * (0.69314718f + r * (0.24022651f + r * (0.055504109f + r * (0.0096181291f + r * (0.0013333558f + r * (0.00015403530f + r * 0.000015252734f))))));
    union { int32_t i; float f; } e;
    e.i = (k + 127) * 8388608;
    return p * e.f;
}

static inline float rata_lin_to_db(float g)
{
    g = g > 1e-12f ? g : 1e-12f;
    g = g < 1e30f ? g : 1e30f;
    union { float f; int32_t i; } m;
    m.f = g;
    int32_t k = (m.i - 0x3F3504F3) >> 23;                /* the mantissa from 0.707 to 1.414 */
    m.i -= k * 8388608;
    float s = (m.f - 1.0f) / (m.f + 1.0f), q = s * s;
    float l = s * (17.371779f + q * (5.7905931f + q * (3.4743558f + q * (2.4816827f + q * 1.9301977f))));
    return g > 1e-12f ? l + (float)k * 6.0205999f : -240.0f;
}

static inline float rata_coef_ms(float ms, float sr) { return (ms > 0.0f) ? 1.0f - expf(-1000.0f / (ms * sr)) : 1.0f; }
static inline float rata_flush(float v) { return (v > 1e-20f || v < -1e-20f) ? v : 0.0f; }

#endif
