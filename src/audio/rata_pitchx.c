/* Pitch: each partial of the spectrum is moved to its new place.
 *
 * Three spectra follow the sound, with long frames for the low notes and short ones for the high
 * ones. Each frame ends at the newest sample and only a short piece at its end is ever heard: the
 * detail comes from the frame and the delay only from that piece, which Delay chooses.
 * A steady partial moves whole: its amplitude is fitted, the exact spectrum the window gives it
 * (spread wide by the short fall at the end, which is what is heard) is taken out, and put back at its
 * new place. Moving only the bins around its peak would carry its neighbours' tails at its own distance,
 * and on a low string those beat against the note as partials of another one. What is left (noise,
 * attacks, the rest of the tails) keeps its shape around each peak and moves as one, by the exact
 * (fractional) distance. Phases go on from the last frame. Both channels share the peaks and the
 * phases, so the stereo image stays. At 0 semitones the frames add up to the input again (within -55 to -65 dB).
 *
 * Formants: the outline of the spectrum is the power averaged over the width of one harmonic,
 * which leaves no trace of the harmonics themselves; every peak is raised or lowered from the
 * outline where it was to the outline where it arrives. */
#include "audio/rata_pitchx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI2    6.28318530717958647692f
#define NRES   3
#define GUARD  4                /* mirrored bins kept below 0 Hz */
#define PERN   1024             /* transform that finds the period of the voice */
#define ENV    1024             /* lines of the outline, up to half the sampling rate */

#define OUTN   2048             /* output ring */
#define QSIN   4096             /* a quarter of a sine, for the windows */

#define KOV    16               /* points of the lobe table a bin */
#define KMAX   32               /* bins of a lobe on each side, at most */

typedef struct Peak {
    int   pk, start, end;
    float hz;                   /* cycles a sample */
    float f;                    /* the same, in bins */
    float th, dw;               /* phase to turn by; shift in radians a sample */
    float g;
    bool  tone;                 /* a steady partial: it moves whole, with its lobe */
    float al, ali, ar, ari;     /* its amplitude at time 0, L and R */
} Peak;
typedef struct Res {
    int    n;                   /* frame length */
    int    k0, k1, e0, e1;      /* bins heard: rising k0..e0, full, falling e1..k1 */
    float *wa, *ws;             /* analysis window; synthesis window (s samples) */
    float *gw;                  /* share of each bin at the crossings */
    float *twr, *twi;
    float *pr, *pi, *qr, *qi;   /* last frame: L and R spectra */
    float *lr, *li, *rr, *ri;   /* this frame, with GUARD bins before 0 */
    float *pw;                  /* power of this frame */
    Peak  *pkv;
    int    npk;
    float *th;                  /* phase turned so far, by bin */
    float *dw;                  /* frequency shift of the last frame, by bin (radians a sample) */
    float *kt;                  /* spectrum of the analysis window, KOV points a bin, re/im */
    int    km;                  /* bins of it kept on each side */
} Res;

struct RataPitchX {
    uint32_t sr;
    int      s, hop;            /* heard piece, frame step */
    int      nmax;
    float   *hl, *hr;           /* input, written twice: any frame is one piece */
    int      hpos, fill;
    float   *ol, *or_;          /* output being summed, a ring */
    int      opos;
    Res      r[NRES];
    float   *zr, *zi, *xr, *xi; /* work */
    float   *yl, *yli, *yr, *yri;
    float   *ul, *uli, *ur, *uri; /* what is left of a frame once the steady partials are out */
    Res      per;               /* only its FFT tables are used */
    float   *qs;
    bool     fresh;             /* nothing heard yet */
    int      mul;
    float   *env, *cum;         /* outline (fourth root of the power, by line), running sum */
    float    width;             /* lines averaged */
};

/* ---- FFT: Stockham radix 4 (and one radix 2), the result ends in zr, zi ---- */

static void fft(const Res* r, float** pzr, float** pzi, float** pxr, float** pxi)
{
    float *ar = *pzr, *ai = *pzi, *br = *pxr, *bi = *pxi;
    const int N = r->n;
    int n = N, s = 1;
    while (n >= 4) {
        const int m = n / 4;
        for (int k = 0; k < m; ++k) {
            const float w1r = r->twr[k * s],     w1i = -r->twi[k * s];
            const float w2r = r->twr[2 * k * s], w2i = -r->twi[2 * k * s];
            const float w3r = w1r * w2r - w1i * w2i, w3i = w1r * w2i + w1i * w2r;
            const float* restrict a0 = ar + s * k;           const float* restrict c0 = ai + s * k;
            const float* restrict a1 = ar + s * (k + m);     const float* restrict c1 = ai + s * (k + m);
            const float* restrict a2 = ar + s * (k + 2 * m); const float* restrict c2 = ai + s * (k + 2 * m);
            const float* restrict a3 = ar + s * (k + 3 * m); const float* restrict c3 = ai + s * (k + 3 * m);
            float* restrict b0 = br + s * 4 * k;             float* restrict d0 = bi + s * 4 * k;
            for (int q = 0; q < s; ++q) {
                float tr0 = a0[q] + a2[q], ti0 = c0[q] + c2[q], tr1 = a0[q] - a2[q], ti1 = c0[q] - c2[q];
                float tr2 = a1[q] + a3[q], ti2 = c1[q] + c3[q], tr3 = c1[q] - c3[q], ti3 = a3[q] - a1[q];
                float x1r = tr1 + tr3, x1i = ti1 + ti3, x2r = tr0 - tr2, x2i = ti0 - ti2, x3r = tr1 - tr3, x3i = ti1 - ti3;
                b0[q]         = tr0 + tr2;                 d0[q]         = ti0 + ti2;
                b0[q + s]     = x1r * w1r - x1i * w1i;     d0[q + s]     = x1r * w1i + x1i * w1r;
                b0[q + 2 * s] = x2r * w2r - x2i * w2i;     d0[q + 2 * s] = x2r * w2i + x2i * w2r;
                b0[q + 3 * s] = x3r * w3r - x3i * w3i;     d0[q + 3 * s] = x3r * w3i + x3i * w3r;
            }
        }
        float* t = ar; ar = br; br = t;
        t = ai; ai = bi; bi = t;
        n = m; s *= 4;
    }
    if (n == 2) {
        for (int q = 0; q < s; ++q) {
            float a = ar[q], b = ar[q + s], c = ai[q], d = ai[q + s];
            br[q] = a + b; br[q + s] = a - b; bi[q] = c + d; bi[q + s] = c - d;
        }
        float* t = ar; ar = br; br = t;
        t = ai; ai = bi; bi = t;
    }
    *pzr = ar; *pzi = ai; *pxr = br; *pxi = bi;
}

static inline float wrap(float x) { return x - PI2 * floorf(x * (1.0f / PI2) + 0.5f); }

/* ---- Setup ---- */

static float* fa(size_t n) { return (float*)calloc(n + 16u, sizeof(float)); }

static bool tables(Res* r, int n)
{
    r->n = n;
    r->twr = fa((size_t)n); r->twi = fa((size_t)n);
    if (!r->twr || !r->twi) return false;
    for (int i = 0; i < n; ++i) {
        r->twr[i] = (float)cos(6.283185307179586 * i / n);
        r->twi[i] = (float)sin(6.283185307179586 * i / n);
    }
    return true;
}

static bool spectrum(float** v, int n)
{
    *v = fa((size_t)n / 2u + 1u + GUARD);
    if (!*v) return false;
    *v += GUARD;
    return true;
}

static void spectrum_free(float* v) { if (v) free(v - GUARD); }

static int mul_of(uint32_t sr) { return sr > 100000u ? 4 : sr > 50000u ? 2 : 1; }

/* The piece of each frame that is heard is the delay. Frames overlap from 2 to 8 times, more the
   longer it is, and a whole number of them fits in it: they add up to one. */
static void layout(float ms, uint32_t sr, int* s, int* hop)
{
    const int   mul = mul_of(sr);
    const float lo = RATA_PITCHX_MIN_MS, hi = RATA_PITCHX_MAX_MS;
    ms = ms > lo ? (ms < hi ? ms : hi) : lo;
    float w = ms * 0.001f * (float)sr;
    if (w > (float)(1024 * mul)) w = (float)(1024 * mul);
    const float u = w / (float)mul - 0.25f;                                         /* the setting has two decimals */
    int few = (int)((u + 0.5f) / 32.0f), k = (int)(u / 128.0f) + 1;        /* frames at 32 samples or more, and at 128 at most */
    few = few < 2 ? 2 : few > 4 ? 4 : few;
    k   = k > few ? k : few;
    int h = (int)(w / (float)k + 0.5f);
    if (k & 1) h = (int)(w / (float)(2 * k) + 0.5f) * 2;                    /* the middle is a sample */
    while (h * k > 1024 * mul) h -= 1 + (k & 1);
    *hop = h; *s = h * k;
}

static inline float qsin(const RataPitchX* p, float x)                      /* of x quarters of a turn, 0..1 */
{
    x *= (float)QSIN;
    int i = (int)x;
    if (i > QSIN - 1) i = QSIN - 1;
    return p->qs[i] + (x - (float)i) * (p->qs[i + 1] - p->qs[i]);
}

/* An angle that grows by the same step at every point, turned instead of computed (exact again every
   64 points) */
typedef struct Turn { double x0, dx, cr, ci, sr, si; } Turn;

static void turn_at(Turn* t, int q)
{
    const double x = t->x0 + t->dx * q;
    t->cr = cos(x); t->ci = sin(x);
}

static inline void turn_next(Turn* t)
{
    const double r = t->cr * t->sr - t->ci * t->si;
    t->ci = t->cr * t->si + t->ci * t->sr; t->cr = r;
}

/* What a steady partial leaves in the spectrum: K(v) = sum of wa[i] e^(i 2 pi v (i - c) / n), v in bins
   from the partial. The fast fall at the end spreads it far, and that spread is what is heard: a partial
   that moves has to take all of it with it, or it brings the tails of its neighbours along at its own
   distance, which beat against it. The window is two quarter sines, so each piece is a sum of two
   runs of turns: sum over m < L of e^(i(a + t m)) = e^(i(a + t (L - 1) / 2)) sin(t L / 2) / sin(t / 2).
   As wide as the spread, and narrower when the frames come so often that it would cost too much. */
static void lobe(Res* r, int up, int fall, int c, int cap)
{
    const int n = r->n;
    int m = 2 * n / fall;
    if (m > cap) m = cap;
    r->km = m < 8 ? 8 : m > KMAX ? KMAX : m;
    const int    cnt = 2 * (r->km + 2) * KOV + 1;
    const double al = 1.5707963267948966 / up, be = 1.5707963267948966 / fall;
    const double f0 = -6.283185307179586 * (r->km + 2) / n, df = 6.283185307179586 / ((double)KOV * n);
    /* the four runs: start of a, its step; start of t; length; for the rise e+ and e-, for the fall e+ and e- */
    const double a0[4] = { 0.5 * al - f0 * c, -0.5 * al - f0 * c, 0.5 * be + f0 * (up - c), -0.5 * be + f0 * (up - c) };
    const double a1[4] = { -df * c, -df * c, df * (up - c), df * (up - c) };
    const double t0[4] = { f0 + al, f0 - al, f0 + be, f0 - be };
    const int    L[4]  = { up, up, fall, fall };
    Turn num[4], den[4], ph[4];
    for (int k = 0; k < 4; ++k) {
        num[k] = (Turn){ 0.5 * t0[k] * L[k], 0.5 * df * L[k], 0, 0, 0, 0 };
        den[k] = (Turn){ 0.5 * t0[k], 0.5 * df, 0, 0, 0, 0 };
        ph[k]  = (Turn){ a0[k] + 0.5 * t0[k] * (L[k] - 1), a1[k] + 0.5 * df * (L[k] - 1), 0, 0, 0, 0 };
        Turn* all[3] = { &num[k], &den[k], &ph[k] };
        for (int j = 0; j < 3; ++j) { all[j]->sr = cos(all[j]->dx); all[j]->si = sin(all[j]->dx); }
    }
    for (int q = 0; q <= cnt; ++q) {
        double vr[4], vi[4];
        for (int k = 0; k < 4; ++k) {
            if ((q & 63) == 0) { turn_at(&num[k], q); turn_at(&den[k], q); turn_at(&ph[k], q); }
            else { turn_next(&num[k]); turn_next(&den[k]); turn_next(&ph[k]); }
            const double d = den[k].ci, v = fabs(d) < 1e-9 ? (double)L[k] : num[k].ci / d;
            vr[k] = v * ph[k].cr; vi[k] = v * ph[k].ci;
        }
        r->kt[2 * q]     = (float)(0.5 * (vi[0] - vi[1]) + 0.5 * (vr[2] + vr[3]));       /* sin = (e+ - e-) / 2i */
        r->kt[2 * q + 1] = (float)(-0.5 * (vr[0] - vr[1]) + 0.5 * (vi[2] + vi[3]));      /* cos = (e+ + e-) / 2 */
    }
}

/* Where the lobe at f has bin j: point i of the table and the fraction t, the same for every j */
static inline const float* kern_at(const Res* r, float f, int j0, float* t)
{
    const float x = (f - (float)j0 + (float)(r->km + 2)) * (float)KOV;
    const int   i = (int)x;
    *t = x - (float)i;
    return r->kt + 2 * i;
}

static inline void kern(const Res* r, float v, float* re, float* im)
{
    float t;
    const float* k = kern_at(r, v, 0, &t);
    *re = k[0] + t * (k[2] - k[0]);
    *im = k[1] + t * (k[3] - k[1]);
}

static void windows(RataPitchX* p)
{
    /* With a short piece a fall of half of it loses about 3 dB of the low notes */
    const int s = p->s, most = 256 * p->mul, fall = s / 2 > most ? s / 2 : s < most ? s : most;
    for (int b = 0; b < NRES; ++b) {
        Res* r = &p->r[b];
        const int   n = r->n, up = n - fall;
        const float ku = 1.0f / (float)up, kf = 1.0f / (float)fall, ks = 2.0f / (float)s, g = 2.0f * (float)p->hop / (float)s / (float)n;
        for (int i = 0; i < up; ++i)   r->wa[i]      = qsin(p, ((float)i + 0.5f) * ku);         /* slow rise */
        for (int i = 0; i < fall; ++i) r->wa[up + i] = qsin(p, 1.0f - ((float)i + 0.5f) * kf);  /* quick fall at the end */
        for (int i = 0; i < s; ++i) {
            const float x = ((float)i + 0.5f) * ks, h = qsin(p, x < 1.0f ? x : 2.0f - x);
            r->ws[i] = h * h / r->wa[n - s + i] * g;
        }
        lobe(r, up, fall, n - s / 2, p->hop / 2);
    }
}

RataPitchX* rata_pitchx_create(uint32_t sr)
{
    RataPitchX* p = (RataPitchX*)calloc(1, sizeof(*p));
    if (!p) return NULL;
    if (sr < 8000u) sr = 48000u;
    p->sr = sr;
    const int mul = mul_of(sr);
    p->mul  = mul;
    p->nmax = 4096 * mul;
    p->qs   = fa(QSIN + 1u);
    const float split[NRES + 1] = { 0.0f, 520.0f, 2600.0f, 22050.0f };
    bool ok = p->qs && tables(&p->per, PERN);
    for (int b = 0; b < NRES && ok; ++b) {
        Res* r = &p->r[b];
        const int n = p->nmax >> b;
        const float bin = (float)sr / (float)n;
        const size_t h = (size_t)n / 2u + 1u;
        r->gw = fa(h);
        r->wa = fa((size_t)n); r->ws = fa((size_t)(1024 * mul));
        r->th = fa(h); r->dw = fa(h); r->pw = fa(h);
        r->pkv = (Peak*)calloc(h, sizeof(Peak));
        r->kt = fa((size_t)(4 * (KMAX + 2) * KOV + 4));
        ok = ok && r->kt && tables(r, n) && spectrum(&r->pr, n) && spectrum(&r->pi, n) && spectrum(&r->qr, n) && spectrum(&r->qi, n) &&
             spectrum(&r->lr, n) && spectrum(&r->li, n) && spectrum(&r->rr, n) && spectrum(&r->ri, n) &&
             r->wa && r->ws && r->gw && r->th && r->dw && r->pw && r->pkv;
        if (!ok) break;
        /* Edges in whole bins of the shorter frame: both sides of a crossing add up to one */
        const float wd = 0.3f;
        r->k0 = b == 0 ? 0 : (int)(split[b] * (1.0f - wd) / bin);
        r->e0 = b == 0 ? 0 : (int)(split[b] * (1.0f + wd) / bin) + 1;
        r->e1 = b == NRES - 1 ? n / 2 - 2 : (int)(split[b + 1] * (1.0f - wd) / (2.0f * bin)) * 2;
        r->k1 = b == NRES - 1 ? n / 2 - 2 : ((int)(split[b + 1] * (1.0f + wd) / (2.0f * bin)) + 1) * 2;
        for (int k = r->k0; k <= r->k1; ++k) {
            float g = 1.0f;
            if (b > 0 && k < r->e0) g = (float)(k - r->k0) / (float)(r->e0 - r->k0);
            else if (b < NRES - 1 && k > r->e1) g = (float)(r->k1 - k) / (float)(r->k1 - r->e1);
            r->gw[k] = 0.5f - 0.5f * cosf(0.5f * PI2 * g);
        }
    }
    size_t n = (size_t)p->nmax;
    const size_t om = (size_t)(OUTN * mul);
    p->hl = fa(n * 2u); p->hr = fa(n * 2u); p->ol = fa(om); p->or_ = fa(om);
    p->env = fa(ENV + 1u); p->cum = fa(ENV + 1u);
    p->zr = fa(n); p->zi = fa(n); p->xr = fa(n); p->xi = fa(n);
    p->yl = fa(n); p->yli = fa(n); p->yr = fa(n); p->yri = fa(n);
    if (ok) ok = spectrum(&p->ul, p->nmax) && spectrum(&p->uli, p->nmax) && spectrum(&p->ur, p->nmax) && spectrum(&p->uri, p->nmax);
    if (!ok ||!p->hl || !p->hr || !p->ol || !p->or_ || !p->env || !p->cum || !p->zr || !p->zi || !p->xr || !p->xi || !p->yl || !p->yli || !p->yr || !p->yri) {
        rata_pitchx_destroy(p);
        return NULL;
    }
    for (int i = 0; i <= QSIN; ++i) p->qs[i] = (float)sin(1.5707963267948966 * i / QSIN);
    layout(5.0f, sr, &p->s, &p->hop);
    windows(p);
    rata_pitchx_reset(p);
    return p;
}

void rata_pitchx_destroy(RataPitchX* p)
{
    if (!p) return;
    for (int b = 0; b < NRES; ++b) {
        Res* r = &p->r[b];
        free(r->wa); free(r->ws); free(r->gw); free(r->twr); free(r->twi);
        spectrum_free(r->pr); spectrum_free(r->pi); spectrum_free(r->qr); spectrum_free(r->qi);
        spectrum_free(r->lr); spectrum_free(r->li); spectrum_free(r->rr); spectrum_free(r->ri);
        free(r->pw); free(r->th); free(r->dw); free(r->pkv); free(r->kt);
    }
    spectrum_free(p->ul); spectrum_free(p->uli); spectrum_free(p->ur); spectrum_free(p->uri);
    free(p->per.twr); free(p->per.twi); free(p->qs);
    free(p->hl); free(p->hr); free(p->ol); free(p->or_); free(p->env); free(p->cum); free(p->zr); free(p->zi); free(p->xr); free(p->xi);
    free(p->yl); free(p->yli); free(p->yr); free(p->yri);
    free(p);
}

void rata_pitchx_reset(RataPitchX* p)
{
    if (!p) return;
    memset(p->hl, 0, (size_t)p->nmax * 2u * sizeof(float));
    memset(p->hr, 0, (size_t)p->nmax * 2u * sizeof(float));
    memset(p->ol, 0, (size_t)(OUTN * p->mul) * sizeof(float));
    memset(p->or_, 0, (size_t)(OUTN * p->mul) * sizeof(float));
    p->width = 10.0f;
    for (int b = 0; b < NRES; ++b) {
        Res* r = &p->r[b];
        size_t h = ((size_t)r->n / 2u + 1u) * sizeof(float);
        memset(r->pr, 0, h); memset(r->pi, 0, h); memset(r->qr, 0, h); memset(r->qi, 0, h);
        memset(r->lr, 0, h); memset(r->li, 0, h); memset(r->rr, 0, h); memset(r->ri, 0, h);
        memset(r->th, 0, h); memset(r->dw, 0, h);
    }
    p->hpos = p->fill = p->opos = 0;
    p->fresh = true;
}

uint32_t rata_pitchx_latency(float ms, uint32_t sr)
{
    int s, hop;
    layout(ms, sr < 8000u ? 48000u : sr, &s, &hop);
    return (uint32_t)s;
}

/* ---- One frame: spectrum and peaks of each resolution ---- */

static inline void swap(float** a, float** b) { float* t = *a; *a = *b; *b = t; }

static void analyse(RataPitchX* p, int b, float ratio)
{
    Res* r = &p->r[b];
    const int n = r->n, h = n / 2, c = n - p->s / 2;
    const float H = (float)p->hop;

    /* The middle of the heard piece is time 0 of the spectrum */
    const float* restrict xl = p->hl + p->hpos + p->nmax - n;
    const float* restrict xr = p->hr + p->hpos + p->nmax - n;
    const float* restrict wa = r->wa;
    for (int i = c; i < n; ++i) { p->zr[i - c] = xl[i] * wa[i]; p->zi[i - c] = xr[i] * wa[i]; }
    for (int i = 0; i < c; ++i) { p->zr[n - c + i] = xl[i] * wa[i]; p->zi[n - c + i] = xr[i] * wa[i]; }
    fft(r, &p->zr, &p->zi, &p->xr, &p->xi);
    swap(&r->lr, &r->pr); swap(&r->li, &r->pi); swap(&r->rr, &r->qr); swap(&r->ri, &r->qi);
    const int ka = r->k0 > 4 ? r->k0 - 4 : 1, kb = r->k1 + 4 < h ? r->k1 + 4 : h;
    if (r->k0 == 0) { r->lr[0] = p->zr[0]; r->rr[0] = p->zi[0]; r->li[0] = r->ri[0] = 0.0f; r->pw[0] = p->zr[0] * p->zr[0] + p->zi[0] * p->zi[0] + 1e-20f; }
    const float* restrict mr = p->zr + n - ka;
    const float* restrict mi = p->zi + n - ka;
    for (int k = ka; k <= kb; ++k) {
        float a = p->zr[k], d = p->zi[k], e = mr[ka - k], g = mi[ka - k];
        r->lr[k] = 0.5f * (a + e); r->li[k] = 0.5f * (d - g);
        r->rr[k] = 0.5f * (d + g); r->ri[k] = 0.5f * (e - a);
    }
    for (int k = ka; k <= kb; ++k)
        r->pw[k] = r->lr[k] * r->lr[k] + r->li[k] * r->li[k] + r->rr[k] * r->rr[k] + r->ri[k] * r->ri[k] + 1e-20f;
    if (b == 0) {
        for (int k = 1; k <= 3; ++k) {
            r->lr[-k] = r->lr[k]; r->li[-k] = -r->li[k];
            r->rr[-k] = r->rr[k]; r->ri[-k] = -r->ri[k];
        }
    }

    int start = r->k0, k = r->k0;
    r->npk = 0;
    while (k < r->k1) {
        /* Next peak and the valley after it */
        while (k < r->k1 - 1 && r->pw[k + 1] >= r->pw[k]) ++k;
        Peak* q = &r->pkv[r->npk];
        const int pk = k;
        while (k < r->k1 - 1 && r->pw[k + 1] < r->pw[k]) ++k;
        int end = k >= r->k1 - 1 ? r->k1 : k;
        if (end <= start) end = start + 1;

        /* Its frequency, from the turn of the whole lobe since the last frame */
        float cr = 0.0f, ci = 0.0f;
        for (int t = pk > 1 ? pk - 1 : 0; t <= pk + 1; ++t) {
            cr += r->lr[t] * r->pr[t] + r->li[t] * r->pi[t] + r->rr[t] * r->qr[t] + r->ri[t] * r->qi[t];
            ci += r->li[t] * r->pr[t] - r->lr[t] * r->pi[t] + r->ri[t] * r->qr[t] - r->rr[t] * r->qi[t];
        }
        const float w0 = PI2 * (float)pk / (float)n, lim = 6.0f * PI2 / (float)n;
        float dv = wrap(atan2f(ci, cr) - w0 * H) / H;
        if (dv > lim) dv = lim; else if (dv < -lim) dv = -lim;
        q->pk = pk; q->start = start; q->end = end;
        q->hz  = (w0 + dv) / PI2;
        q->f   = q->hz * (float)n;
        q->dw  = (ratio - 1.0f) * (w0 + dv);
        q->th  = wrap(r->th[pk] + 0.5f * (q->dw + r->dw[pk]) * H);
        q->g   = 1.0f;
        ++r->npk;
        start = end;
        if (k < end) k = end;
    }
}

/* ---- Formants: the outline of the spectrum ---- */

/* Average over w lines, with fractions of a line at both ends and less at the ends of the range */
static void box(const float* src, float* dst, float* cum, float w)
{
    cum[0] = 0.0f;
    for (int i = 0; i < ENV; ++i) cum[i + 1] = cum[i] + src[i];
    for (int i = 0; i < ENV; ++i) {
        float a = (float)i + 0.5f - 0.5f * w, b = (float)i + 0.5f + 0.5f * w;
        if (a < 0.0f) a = 0.0f;
        if (b > (float)ENV - 0.001f) b = (float)ENV - 0.001f;
        int ia = (int)a, ib = (int)b;
        float ca = cum[ia] + (a - (float)ia) * (cum[ia + 1] - cum[ia]), cb = cum[ib] + (b - (float)ib) * (cum[ib + 1] - cum[ib]);
        float v = (cb - ca) / (b - a);
        dst[i] = v > 0.0f ? v : 0.0f;
    }
}

static void outline(RataPitchX* p)
{
    /* Distance between harmonics: the spectrum of the spectrum */
    const Res *a = &p->r[0], *m = &p->r[1], *z = &p->r[2];
    memset(p->zr, 0, PERN * sizeof(float));
    memset(p->zi, 0, PERN * sizeof(float));
    const int la = (a->e1 + a->k1) / 2, lm = (m->e1 + m->k1) / 2;         /* where the resolutions change */
    const float na = 1.0f / (float)a->n, nm = 1.0f / (float)m->n, nz = 1.0f / (float)z->n;
    for (int k = 4; k < la && k < PERN / 2; ++k) p->zr[k] = sqrtf(a->pw[k]) * na;
    for (int k = la / 2; k < lm && 2 * k < PERN / 2; ++k) p->zr[2 * k] = 1.41421356f * sqrtf(m->pw[k]) * nm;
    fft(&p->per, &p->zr, &p->zi, &p->xr, &p->xi);
    const float step = (float)p->nmax / (float)PERN;                      /* samples a point */
    int lo = (int)((float)p->sr / 900.0f / step), hi = (int)((float)p->sr / 70.0f / step), at = 0;
    if (hi > PERN / 2 - 2) hi = PERN / 2 - 2;
    float top = 0.0f;
    for (int i = lo; i <= hi; ++i) if (p->zr[i] > top && p->zr[i] >= p->zr[i - 1] && p->zr[i] >= p->zr[i + 1]) top = p->zr[i];
    for (int i = lo; i <= hi && !at; ++i) if (p->zr[i] > 0.85f * top && p->zr[i] >= p->zr[i - 1] && p->zr[i] >= p->zr[i + 1]) at = i;
    const float line = 0.5f * (float)p->sr / (float)ENV;
    float w = 250.0f / line;                                              /* no clear voice */
    if (at && top > 0.25f * p->zr[0]) {
        float l = p->zr[at - 1], c = p->zr[at], r = p->zr[at + 1], d = l - 2.0f * c + r;
        float x = (float)at + (d < -1e-20f ? 0.5f * (l - r) / d : 0.0f);
        w = (float)p->sr / (x * step) / line;
    }
    p->width += 0.3f * (w - p->width);

    /* Power by line, the same for all the frame lengths */
    float* e = p->env;
    const int  u = p->nmax / (2 * ENV);                                   /* long bins a line */
    for (int i = 0; i < ENV; ++i) {
        float v = 0.0f;
        int   k = i * u;
        if (k < la) {                                                     /* bins u wide, centred on the line */
            for (int t = 1 - u / 2; t < u / 2; ++t) v += a->pw[k + t < 0 ? -k - t : k + t];
            v = (v + 0.5f * (a->pw[k < u / 2 ? u / 2 - k : k - u / 2] + a->pw[k + u / 2])) * na * na;
        } else if (k / 2 < lm) {
            for (int t = 1 - u / 4; t < u / 4; ++t) v += m->pw[k / 2 + t];
            v = (u >= 4 ? v + 0.5f * (m->pw[k / 2 - u / 4] + m->pw[k / 2 + u / 4]) : m->pw[k / 2]) * nm * nm;
        } else if (k / 4 < z->k1) {
            int q = k / 4;
            float w = 0.25f * (float)(k & 3);
            v = (z->pw[q] + w * (z->pw[q + 1] - z->pw[q])) * nz * nz * 0.25f * (float)u;
        }
        e[i] = v;
    }
    box(e, p->xr, p->cum, p->width);
    /* The first average holds the power of the nearest harmonic, the second joins one to the next:
       on the fourth root, so that a weak one is not buried by a strong neighbour */
    for (int i = 0; i < ENV; ++i) p->xr[i] = sqrtf(sqrtf(p->xr[i]));
    box(p->xr, e, p->cum, p->width);
}

static inline float outline_at(const RataPitchX* p, float hz)             /* cycles a sample */
{
    float x = hz * 2.0f * (float)ENV;
    if (x < 0.0f) x = 0.0f;
    if (x > (float)ENV - 1.001f) x = (float)ENV - 1.001f;
    int i = (int)x;
    return p->env[i] + (x - (float)i) * (p->env[i + 1] - p->env[i]);
}

static void formants(RataPitchX* p, float ratio, float shift)
{
    for (int b = 0; b < NRES; ++b) {
        Res* r = &p->r[b];
        for (int i = 0; i < r->npk; ++i) {
            Peak* q = &r->pkv[i];
            float g = (outline_at(p, q->hz * ratio / shift) + 1e-5f) / (outline_at(p, q->hz) + 1e-5f);
            g *= g;
            q->g = g < 8.0f ? g : 8.0f;
        }
    }
}
/* ---- Every peak with its surroundings to its new place, and back to time ---- */

/* Takes a lobe of amplitude (lre, lim) (rre, rim) at f bins out of the spectrum, between lo and hi.
   Below 0 Hz it comes back mirrored; bin 0 holds both halves. */
static void take(const Res* r, RataPitchX* p, int lo, int hi, float f, float lre, float lim, float rre, float rim)
{
    const int j0 = (int)ceilf(f - (float)r->km), j1 = (int)floorf(f + (float)r->km);
    float u;
    const float* k0 = kern_at(r, f, j0, &u);
    const int a = j0 > 1 ? (j0 > lo ? j0 : lo) : (lo > 1 ? lo : 1), b = j1 < hi ? j1 : hi;
    const float* restrict k = k0 - 2 * KOV * (a - j0);
    float* restrict ul = p->ul; float* restrict uli = p->uli; float* restrict ur = p->ur; float* restrict uri = p->uri;
    for (int j = a; j <= b; ++j, k -= 2 * KOV) {
        const float kr = k[0] + u * (k[2] - k[0]), ki = k[1] + u * (k[3] - k[1]);
        ul[j] -= lre * kr - lim * ki; uli[j] -= lre * ki + lim * kr;
        ur[j] -= rre * kr - rim * ki; uri[j] -= rre * ki + rim * kr;
    }
    /* below 0 Hz it comes back mirrored; bin 0 holds both halves */
    for (int j = j0; j <= 0 && j <= j1; ++j) {
        const int t = -j;
        if (t < lo || t > hi) continue;
        const float* q = k0 - 2 * KOV * (j - j0);
        const float kr = q[0] + u * (q[2] - q[0]), ki = q[1] + u * (q[3] - q[1]);
        const float zlr = lre * kr - lim * ki, zli = lre * ki + lim * kr, zrr = rre * kr - rim * ki, zri = rre * ki + rim * kr;
        if (j == 0) { ul[0] -= 2.0f * zlr; ur[0] -= 2.0f * zrr; }
        else        { ul[t] -= zlr; uli[t] += zli; ur[t] -= zrr; uri[t] += zri; }
    }
}

/* Puts the whole lobe, moved sh bins, at f + sh into the output spectrum (bin 0 holds half, as in the
   regions). Each bin keeps the share of the crossing where it comes from, as the regions do: what this
   resolution leaves out the other one has. */
static void put(const Res* r, RataPitchX* p, int h, float f, float sh, float lre, float lim, float rre, float rim)
{
    const float to = f + sh, km = (float)r->km;
    const int   j0 = (int)ceilf(to - km), j1 = (int)floorf(to + km);
    float u;
    const float* k0 = kern_at(r, to, j0, &u);
    float* restrict yl = p->yl; float* restrict yli = p->yli; float* restrict yr = p->yr; float* restrict yri = p->yri;
    const int a = j0 > 1 ? j0 : 1, b = j1 < h - 1 ? j1 : h - 1;
    if ((r->k0 == 0 || f - km >= (float)r->e0) && f + km <= (float)r->e1) {
        /* all of it where this resolution has it all */
        const float* restrict k = k0 - 2 * KOV * (a - j0);
        for (int j = a; j <= b; ++j, k -= 2 * KOV) {
            const float kr = k[0] + u * (k[2] - k[0]), ki = k[1] + u * (k[3] - k[1]);
            yl[j] += lre * kr - lim * ki; yli[j] += lre * ki + lim * kr;
            yr[j] += rre * kr - rim * ki; yri[j] += rre * ki + rim * kr;
        }
        if (j0 > 0) return;
    }
    else if (j0 > 0) {
        const float* restrict k = k0 - 2 * KOV * (a - j0);
        for (int j = a; j <= b; ++j, k -= 2 * KOV) {
            const float x = fabsf((float)j - sh);
            if (x >= (float)r->k1) continue;
            const int   i = (int)x;
            const float w = r->gw[i] + (x - (float)i) * (r->gw[i + 1] - r->gw[i]);
            const float kr = w * (k[0] + u * (k[2] - k[0])), ki = w * (k[1] + u * (k[3] - k[1]));
            yl[j] += lre * kr - lim * ki; yli[j] += lre * ki + lim * kr;
            yr[j] += rre * kr - rim * ki; yri[j] += rre * ki + rim * kr;
        }
        return;
    }
    /* Close to 0 Hz, bin by bin: below it the lobe comes back mirrored */
    const bool all = (r->k0 == 0 || f - km >= (float)r->e0) && f + km <= (float)r->e1;
    for (int j = j0; j <= j1; ++j) {
        const int t = j < 0 ? -j : j;
        if (t >= h || (all && j >= 1)) continue;
        float x = (float)j - sh;
        x = x < 0.0f ? -x : x;
        if (x >= (float)r->k1) continue;
        const int   i = (int)x;
        const float w = r->gw[i] + (x - (float)i) * (r->gw[i + 1] - r->gw[i]);
        const float* k = k0 - 2 * KOV * (j - j0);
        const float kr = w * (k[0] + u * (k[2] - k[0])), ki = w * (k[1] + u * (k[3] - k[1]));
        const float zlr = lre * kr - lim * ki, zli = lre * ki + lim * kr, zrr = rre * kr - rim * ki, zri = rre * ki + rim * kr;
        if (j > 0)       { yl[t] += zlr; yli[t] += zli; yr[t] += zrr; yri[t] += zri; }
        else if (j == 0) { yl[0] += zlr; yr[0] += zrr; }
        else             { yl[t] += zlr; yli[t] -= zli; yr[t] += zrr; yri[t] -= zri; }
    }
}

/* The steady partials out of the frame: each one's amplitude from its own bin, less what the others
   leave there (two rounds, one after the other), and its whole lobe taken out of what is left */
static void partials(RataPitchX* p, int b)
{
    Res* r = &p->r[b];
    const int h = r->n / 2, ka = r->k0 > 4 ? r->k0 - 4 : 1, kb = r->k1 + 4 < h ? r->k1 + 4 : h, lo = r->k0 == 0 ? 0 : ka;
    const size_t sz = (size_t)(kb - lo + 1) * sizeof(float);
    memcpy(p->ul + lo, r->lr + lo, sz); memcpy(p->uli + lo, r->li + lo, sz);
    memcpy(p->ur + lo, r->rr + lo, sz); memcpy(p->uri + lo, r->ri + lo, sz);
    for (int i = 0; i < r->npk; ++i) {
        Peak* v = &r->pkv[i];
        v->tone = v->f >= 1.0f && fabsf(v->f - (float)v->pk) <= 0.75f && v->pk >= lo && v->pk <= kb;
        v->al = v->ali = v->ar = v->ari = 0.0f;
    }
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < r->npk; ++i) {
            Peak* v = &r->pkv[i];
            if (!v->tone) continue;
            float kr, ki;
            kern(r, v->f - (float)v->pk, &kr, &ki);
            const float d = kr * kr + ki * ki;
            if (d < 1e-12f) { v->tone = false; continue; }
            const float l = p->ul[v->pk], li = p->uli[v->pk], rr = p->ur[v->pk], ri = p->uri[v->pk];
            const float dlr = (l * kr + li * ki) / d, dli = (li * kr - l * ki) / d, drr = (rr * kr + ri * ki) / d, dri = (ri * kr - rr * ki) / d;
            v->al += dlr; v->ali += dli; v->ar += drr; v->ari += dri;
            take(r, p, lo, kb, v->f, dlr, dli, drr, dri);
        }
    if (b == 0)
        for (int k = 1; k <= 3; ++k) {
            p->ul[-k] = p->ul[k]; p->uli[-k] = -p->uli[k];
            p->ur[-k] = p->ur[k]; p->uri[-k] = -p->uri[k];
        }
}

static void synth(RataPitchX* p, int b)
{
    Res* r = &p->r[b];
    const int n = r->n, h = n / 2, s = p->s;
    size_t sz = ((size_t)h + 1u) * sizeof(float);
    memset(p->yl, 0, sz); memset(p->yli, 0, sz); memset(p->yr, 0, sz); memset(p->yri, 0, sz);
    partials(p, b);

    for (int i = 0; i < r->npk; ++i) {
        Peak* v = &r->pkv[i];
        /* Where two resolutions meet, the finer one gives the phase: the halves must add */
        if (b > 0 && v->pk < r->e0) v->th = p->r[b - 1].th[2 * v->pk];
        for (int q = v->start; q < v->end; ++q) { r->th[q] = v->th; r->dw[q] = v->dw; }

        float sh = v->dw * (float)n / PI2;
        int   j0 = (int)ceilf((float)v->start + sh), j1 = (int)ceilf((float)v->end + sh);
        int   is = (int)floorf(sh);
        float f  = 1.0f - (sh - (float)is);              /* source = j - is - 1 + f */
        const float c0 = -f * (f - 1.0f) * (f - 2.0f) / 6.0f, c1 = (f + 1.0f) * (f - 1.0f) * (f - 2.0f) / 2.0f;
        const float c2 = -(f + 1.0f) * f * (f - 2.0f) / 2.0f, c3 = (f + 1.0f) * f * (f - 1.0f) / 6.0f;
        const float cs = v->g * cosf(v->th), sn = v->g * sinf(v->th);
        if (v->start == 0) --j0;                         /* the half of bin 0 that belongs to it */
        if (j1 > h) j1 = h;
        if (j1 > h + is - 1) j1 = h + is - 1;            /* source within the spectrum */
        int j = j0;
        if (b == 0 && (j0 < 1 || j0 - is - 1 < 1)) {
            for (; j < j1 && (j < 1 || j - is - 1 < 1); ++j) {
                int q = j - is - 1;
                if (q < -1 || j <= -h) continue;
                float g = q < 1 ? (float)q + f + 0.5f : 1.0f;
                g = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g;
                float ar = c0 * p->ul[q - 1] + c1 * p->ul[q] + c2 * p->ul[q + 1] + c3 * p->ul[q + 2];
                float ai = c0 * p->uli[q - 1] + c1 * p->uli[q] + c2 * p->uli[q + 1] + c3 * p->uli[q + 2];
                float br = c0 * p->ur[q - 1] + c1 * p->ur[q] + c2 * p->ur[q + 1] + c3 * p->ur[q + 2];
                float bi = c0 * p->uri[q - 1] + c1 * p->uri[q] + c2 * p->uri[q + 1] + c3 * p->uri[q + 2];
                int   t = j < 0 ? -j : j;                /* below 0 Hz it comes back mirrored */
                float m = j < 0 ? -g : g;
                p->yl[t]  += g * (ar * cs - ai * sn); p->yli[t] += m * (ar * sn + ai * cs);
                p->yr[t]  += g * (br * cs - bi * sn); p->yri[t] += m * (br * sn + bi * cs);
            }
        }
        if (j < is + 2) j = is + 2;
        if (j < 1) j = 1;
        const float *lr = p->ul - is - 1, *li = p->uli - is - 1, *rr = p->ur - is - 1, *ri = p->uri - is - 1, *gw = r->gw - is - 1;
        for (; j < j1; ++j) {
            float g  = gw[j] + f * (gw[j + 1] - gw[j]);
            float ar = c0 * lr[j - 1] + c1 * lr[j] + c2 * lr[j + 1] + c3 * lr[j + 2];
            float ai = c0 * li[j - 1] + c1 * li[j] + c2 * li[j + 1] + c3 * li[j + 2];
            float br = c0 * rr[j - 1] + c1 * rr[j] + c2 * rr[j + 1] + c3 * rr[j + 2];
            float bi = c0 * ri[j - 1] + c1 * ri[j] + c2 * ri[j + 1] + c3 * ri[j + 2];
            p->yl[j]  += g * (ar * cs - ai * sn); p->yli[j] += g * (ar * sn + ai * cs);
            p->yr[j]  += g * (br * cs - bi * sn); p->yri[j] += g * (br * sn + bi * cs);
        }
        if (v->tone)
            put(r, p, h, v->f, sh, v->al * cs - v->ali * sn, v->al * sn + v->ali * cs, v->ar * cs - v->ari * sn, v->ar * sn + v->ari * cs);
    }
    /* Through the forward transform with real and imaginary exchanged */
    p->zi[0] = 2.0f * p->yl[0]; p->zr[0] = 2.0f * p->yr[0];
    p->zr[h] = p->zi[h] = 0.0f;
    for (int q = 1; q < h; ++q) {
        float ar = p->yl[q], ai = p->yli[q], br = p->yr[q], bi = p->yri[q];
        p->zi[q]     = ar - bi; p->zr[q]     = ai + br;
        p->zi[n - q] = ar + bi; p->zr[n - q] = br - ai;
    }
    fft(r, &p->zr, &p->zi, &p->xr, &p->xi);
    const float* ws = r->ws;
    for (int half = 0; half < 2; ++half) {
        const float* restrict yl = half ? p->zi : p->zi + n - s / 2;
        const float* restrict yr = half ? p->zr : p->zr + n - s / 2;
        const float* restrict w  = ws + half * s / 2;
        int at = (p->opos + half * s / 2) & (OUTN * p->mul - 1), m = s / 2 < OUTN * p->mul - at ? s / 2 : OUTN * p->mul - at;
        float* restrict ol = p->ol + at;
        float* restrict or_ = p->or_ + at;
        for (int i = 0; i < m; ++i) { ol[i] += w[i] * yl[i]; or_[i] += w[i] * yr[i]; }
        ol = p->ol - m; or_ = p->or_ - m;
        for (int i = m; i < s / 2; ++i) { ol[i] += w[i] * yl[i]; or_[i] += w[i] * yr[i]; }
    }
}

/* The three frames end at the same sample: what each leaves out at a crossing the other one has */
static void step(RataPitchX* p, const RataPitchXParams* q, float ratio)
{
    for (int b = 0; b < NRES; ++b) analyse(p, b, ratio);
    if (q->keep) {
        outline(p);
        formants(p, ratio, powf(2.0f, q->formant / 12.0f));
    }
    for (int b = 0; b < NRES; ++b) synth(p, b);
}

void rata_pitchx_process(RataPitchX* p, const RataPitchXParams* q, float* lr, uint32_t frames)
{
    if (!p || !q || !lr) return;
    int s, hop;
    layout(q->delay_ms, p->sr, &s, &hop);
    float st = isfinite(q->semitones) ? q->semitones : 0.0f;
    st = st < -48.0f ? -48.0f : st > 48.0f ? 48.0f : st;
    const float ratio = powf(2.0f, st / 12.0f);
    while (frames > 0u) {
        if (p->fill == 0 && s != p->s) {
            /* Another delay, between two frames: what the old ones still have to say fades out as the new
               ones come in. The next one needs a frame like itself before it. */
            p->s = s; p->hop = hop;
            windows(p);
            if (!p->fresh) for (int b = 0; b < NRES; ++b) analyse(p, b, ratio);
        }
        p->fresh = false;
        /* Up to the next frame or the end of a ring */
        int m = p->hop - p->fill;
        if ((uint32_t)m > frames) m = (int)frames;
        if (m > p->nmax - p->hpos) m = p->nmax - p->hpos;
        if (m > OUTN * p->mul - p->opos) m = OUTN * p->mul - p->opos;
        float *hl = p->hl + p->hpos, *hr = p->hr + p->hpos;
        for (int i = 0; i < m; ++i) {
            float l = lr[i * 2], r = lr[i * 2 + 1];
            hl[i] = hl[i + p->nmax] = isfinite(l) ? l : 0.0f;
            hr[i] = hr[i + p->nmax] = isfinite(r) ? r : 0.0f;
        }
        p->hpos = (p->hpos + m) & (p->nmax - 1);
        p->fill += m;
        float *ol = p->ol + p->opos, *or_ = p->or_ + p->opos;
        for (int i = 0; i < m; ++i) {
            lr[i * 2] = ol[i]; lr[i * 2 + 1] = or_[i];
            ol[i] = or_[i] = 0.0f;
        }
        p->opos = (p->opos + m) & (OUTN * p->mul - 1);
        if (p->fill >= p->hop) { p->fill = 0; step(p, q, ratio); }
        lr += m * 2;
        frames -= (uint32_t)m;
    }
}