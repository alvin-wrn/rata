#include "rata_match.h"
#include "processors/rata_proc.h"
#include "processors/rata_fx_family.h"
#include "../common/rata_fx.h"
#include "rata_eq.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI2  6.283185307179586
#define NB   RATA_HEARD_BANDS
#define NG   8                      /* octaves, 50 Hz .. 10 kHz */
#define G0   4                      /* first band of the first octave */

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float db10(double p) { return p > 1e-14 ? (float)(10.0 * log10(p)) : -140.0f; }
static float band_hz(int b) { return 1000.0f * powf(2.0f, (float)(b - 17) / 3.0f); }
static int   cmp_f(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }

static void fft(float* re, float* im, int n, const float* twc, const float* tws)
{
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int hl = len >> 1, st = n / len;
        for (int i = 0; i < n; i += len) {
            float* restrict ar = re + i; float* restrict ai = im + i;
            float* restrict br = re + i + hl; float* restrict bi = im + i + hl;
            for (int k = 0; k < hl; ++k) {
                float c = twc[k * st], d = tws[k * st], tr = br[k] * c - bi[k] * d, ti = br[k] * d + bi[k] * c;
                br[k] = ar[k] - tr; bi[k] = ai[k] - ti;
                ar[k] += tr; ai[k] += ti;
            }
        }
    }
}

/* ---- A sound seen in time and frequency ---- */

typedef struct Frame {
    float pw[NB];                   /* third octaves, power */
    float pk[NG];                   /* how much the tones stand out of what is between them, dB */
    float mid[3], side[3];          /* power, lows / mids / highs */
} Frame;

typedef struct Look { int nf, cap; Frame* f; } Look;

typedef struct Lens {               /* what is needed to look; one per thread */
    int    n, hop;
    float *win, *twc, *tws, *re, *im;
    int    k0[NB], k1[NB];
} Lens;

static void lens_free(Lens* l) { free(l->win); free(l->twc); free(l->tws); free(l->re); free(l->im); memset(l, 0, sizeof(*l)); }

static bool lens_make(Lens* l, uint32_t sr)
{
    memset(l, 0, sizeof(*l));
    l->n   = sr > 100000u ? 16384 : sr > 50000u ? 8192 : 4096;
    l->hop = l->n / 4;
    l->win = (float*)malloc((size_t)l->n * sizeof(float));
    l->twc = (float*)malloc((size_t)l->n * sizeof(float));
    l->tws = (float*)malloc((size_t)l->n * sizeof(float));
    l->re  = (float*)malloc((size_t)l->n * sizeof(float));
    l->im  = (float*)malloc((size_t)l->n * sizeof(float));
    if (!l->win || !l->twc || !l->tws || !l->re || !l->im) { lens_free(l); return false; }
    for (int i = 0; i < l->n; ++i) l->win[i] = (float)(0.5 - 0.5 * cos(PI2 * i / l->n));
    for (int i = 0; i < l->n / 2; ++i) { l->twc[i] = (float)cos(PI2 * i / l->n); l->tws[i] = (float)-sin(PI2 * i / l->n); }
    const float bin = (float)sr / (float)l->n;
    for (int b = 0; b < NB; ++b) {
        float f = band_hz(b);
        l->k0[b] = (int)ceilf(f * 0.8909f / bin); l->k1[b] = (int)ceilf(f * 1.1225f / bin);
        if (l->k1[b] <= l->k0[b]) { l->k0[b] = (int)(f / bin + 0.5f); l->k1[b] = l->k0[b] + 1; }
        if (l->k0[b] < 1) { l->k0[b] = 1; if (l->k1[b] < 2) l->k1[b] = 2; }
        if (l->k1[b] > l->n / 2) l->k1[b] = l->n / 2;
        if (l->k0[b] > l->k1[b]) l->k0[b] = l->k1[b];
    }
    return true;
}

static float fast_log10(float x)                /* within 0.002 dB of ten times it */
{
    union { float f; uint32_t u; } v = { x };
    int   e = (int)((v.u >> 23) & 255u) - 127;
    v.u = (v.u & 0x7FFFFFu) | 0x3F800000u;
    float m = v.f, t = (m - 1.0f) / (m + 1.0f), q = t * t;
    return 0.30103f * ((float)e + 2.8853f * t * (1.0f + q * (0.33316f + q * (0.2045f + q * 0.125f))));
}

static bool look(Look* o, Lens* l, const float* lr, uint32_t frames)
{
    const int n = l->n;
    int nf = (int)frames >= n ? ((int)frames - n) / l->hop + 1 : 0;
    if (nf > o->cap) {
        free(o->f);
        o->f = (Frame*)malloc((size_t)nf * sizeof(Frame));
        o->cap = o->f ? nf : 0;
    }
    o->nf = o->f ? nf : 0;
    const float nrm = 1.0f / (0.375f * (float)n * (float)n);
    for (int t = 0; t < o->nf; ++t) {
        const float* in = lr + 2 * (size_t)t * (size_t)l->hop;
        Frame* f = &o->f[t];
        for (int i = 0; i < n; ++i) { l->re[i] = in[2 * i] * l->win[i]; l->im[i] = in[2 * i + 1] * l->win[i]; }
        fft(l->re, l->im, n, l->twc, l->tws);
        float pk[NG] = { 0.0f }, pn[NG] = { 0.0f };
        memset(f->mid, 0, sizeof(f->mid)); memset(f->side, 0, sizeof(f->side));
        for (int b = 0; b < NB; ++b) {
            float p = 0.0f, g = 0.0f, mm = 0.0f, ss = 0.0f;
            const int w = l->k1[b] - l->k0[b];
            for (int k = l->k0[b]; k < l->k1[b]; ++k) {
                /* L and R are in the real and the imaginary part of one transform */
                float a = l->re[k], c = l->im[k], d = l->re[n - k], e = l->im[n - k];
                float lx = 0.5f * (a + d), ly = 0.5f * (c - e), rx = 0.5f * (c + e), ry = 0.5f * (d - a);
                float mx = lx + rx, my = ly + ry, sx = lx - rx, sy = ly - ry;
                float m2 = mx * mx + my * my, s2 = sx * sx + sy * sy, q = 0.5f * (m2 + s2) * nrm + 1e-15f;
                p += q; mm += m2; ss += s2;
                if (w >= 6) g += fast_log10(q);
            }
            f->pw[b] = p;
            const int j = (b - G0) / 3;
            if (b >= G0 && j < NG && w >= 6) { pk[j] += 10.0f * (fast_log10(p / (float)w) - g / (float)w); pn[j] += 1.0f; }
            if (b >= 7 && b < 29) { const int h = b < 14 ? 0 : b < 21 ? 1 : 2; f->mid[h] += mm * nrm; f->side[h] += ss * nrm; }
        }
        for (int j = 0; j < NG; ++j) f->pk[j] = pn[j] > 0.0f ? pk[j] / pn[j] : 0.0f;
    }
    return o->nf > 20;
}

/* ---- What does not depend on the notes ---- */

enum { F_SD = 0, F_PK = F_SD + NG, F_FALL = F_PK + NG, F_FALL2 = F_FALL + 3, F_RISE = F_FALL2 + 3, F_TAIL = F_RISE + 3, F_WIDE = F_TAIL + 6, F_N = F_WIDE + 3 };

typedef struct Feat { float v[F_N]; bool on[F_N]; float spec[NB], top; } Feat;

static float quant(float* v, int n, float q) { qsort(v, (size_t)n, sizeof(float), cmp_f); return v[(int)(q * (float)(n - 1) + 0.5f)]; }

/* Loudness of a band for the ear, near enough */
static float ear_db(int b) { return b < 4 ? -14.0f : b < 7 ? -7.0f + 2.0f * (float)(b - 4) : b < 20 ? 0.0f : b < 28 ? 3.0f : -2.0f; }

/* eq: dB added to each band before looking, NULL none */
static void describe(const Look* k, const float* eq, Feat* o)
{
    memset(o, 0, sizeof(*o));
    const int n = k->nf;
    float* lv = (float*)malloc((size_t)n * 3u * sizeof(float));
    if (!lv) return;
    float *srt = lv + n, *act = lv + 2 * n;
    float g[NB], gl[NB], lin[NB];
    for (int b = 0; b < NB; ++b) { g[b] = eq ? eq[b] : 0.0f; gl[b] = powf(10.0f, 0.1f * g[b]); lin[b] = gl[b] * powf(10.0f, 0.1f * ear_db(b)); }
    for (int t = 0; t < n; ++t) {
        float p = 1e-14f;
        for (int b = 2; b < 29; ++b) p += lin[b] * k->f[t].pw[b];
        lv[t] = srt[t] = 10.0f * fast_log10(p);
    }
    const float top = quant(srt, n, 0.95f);
    o->top = top;
    int na = 0;
    double sp[NB] = { 0.0 }, m1 = 0.0, m2 = 0.0, mid[3] = { 0.0 }, sid[3] = { 0.0 };
    for (int t = 0; t < n; ++t) {
        act[t] = lv[t] > top - 30.0f && lv[t] > -95.0f;
        if (act[t] < 0.5f) continue;
        ++na;
        m1 += lv[t]; m2 += (double)lv[t] * lv[t];
        for (int b = 0; b < NB; ++b) sp[b] += k->f[t].pw[b];
        for (int h = 0; h < 3; ++h) { mid[h] += k->f[t].mid[h]; sid[h] += k->f[t].side[h]; }
    }
    if (na < 20) { free(lv); return; }
    for (int b = 0; b < NB; ++b) o->spec[b] = db10(sp[b] / na) + g[b];
    float hi = -200.0f;
    for (int b = 2; b < 29; ++b) if (o->spec[b] > hi) hi = o->spec[b];
    for (int j = 0; j < NG; ++j) {
        /* the octave: how it moves and how tonal it is while it sounds */
        double s1 = 0.0, s2 = 0.0, pk = 0.0, pw = 0.0;
        float  oct = -200.0f;
        for (int b = G0 + 3 * j; b < G0 + 3 * j + 3; ++b) if (o->spec[b] > oct) oct = o->spec[b];
        if (oct < hi - 60.0f) continue;
        const float io = powf(10.0f, -0.1f * oct);
        for (int t = 0; t < n; ++t) {
            if (act[t] < 0.5f) continue;
            float p = 1e-14f;
            for (int b = G0 + 3 * j; b < G0 + 3 * j + 3; ++b) p += k->f[t].pw[b] * gl[b];
            float d = 10.0f * fast_log10(p), w = sqrtf(p * io);
            if (d < oct - 35.0f) d = oct - 35.0f;
            s1 += d; s2 += (double)d * d;
            pk += w * k->f[t].pk[j]; pw += w;
        }
        double v = s2 / na - s1 / na * (s1 / na);
        o->v[F_SD + j] = (float)sqrt(v > 0.0 ? v : 0.0); o->on[F_SD + j] = j > 0;
        if (pw > 0.0) { o->v[F_PK + j] = (float)(pk / pw); o->on[F_PK + j] = j >= 2; }
    }
    /* the whole, in the place of the lowest octave */
    { double v = m2 / na - m1 / na * (m1 / na); o->v[F_SD] = (float)sqrt(v > 0.0 ? v : 0.0); o->on[F_SD] = true; }
    /* how fast it falls and rises, lows / mids / highs */
    static const int lo3[4] = { 7, 14, 21, 29 };
    for (int h = 0; h < 3; ++h) {
        int m = 0, q = 0;
        for (int t = 0; t < n; ++t) {
            float p = 1e-14f;
            for (int b = lo3[h]; b < lo3[h + 1]; ++b) p += k->f[t].pw[b] * gl[b];
            lv[t] = 10.0f * fast_log10(p);
        }
        for (int t = 4; t < n; ++t) if (act[t - 4] > 0.5f && lv[t - 4] > hi - 60.0f) srt[m++] = clampf(lv[t] - lv[t - 4], -40.0f, 40.0f);
        if (m > 40) {
            o->v[F_FALL + h] = quant(srt, m, 0.08f); o->v[F_FALL2 + h] = quant(srt, m, 0.30f);
            o->on[F_FALL + h] = o->on[F_FALL2 + h] = true;
        }
        for (int t = 4; t < n; ++t) if (act[t] > 0.5f && lv[t] > hi - 60.0f) srt[q++] = clampf(lv[t] - lv[t - 4], -40.0f, 40.0f);
        if (q > 40) { o->v[F_RISE + h] = quant(srt, q, 0.96f); o->on[F_RISE + h] = true; }
        /* what is left a quarter and a half of a second after it stops: the room, not the string */
        static const int far_[2] = { 12, 26 };
        for (int d = 0; d < 2; ++d) {
            m = 0;
            for (int t = far_[d]; t < n; ++t) if (act[t - far_[d]] > 0.5f && lv[t - far_[d]] > hi - 45.0f) srt[m++] = clampf(lv[t] - lv[t - far_[d]], -50.0f, 40.0f);
            if (m > 40) { o->v[F_TAIL + 3 * d + h] = quant(srt, m, 0.02f); o->on[F_TAIL + 3 * d + h] = true; }
        }
        o->v[F_WIDE + h] = clampf(db10(sid[h] / (mid[h] + 1e-12)), -42.0f, 6.0f); o->on[F_WIDE + h] = true;
    }
    free(lv);
}

/* The line at lag (samples, may be between two) in a stretch of the log spectrum: its size with the sign of an echo */
static float echo_line(const double* lg, int n, int k0, int k1, int w, double lag)
{
    double run = 0.0, sum = 0.0, c = 0.0;
    for (int k = k0 - w; k <= k0 + w; ++k) run += lg[k];
    for (int k = k0; k <= k1; ++k) {
        double x = lg[k] - run / (2 * w + 1), win = 0.5 - 0.5 * cos(PI2 * (k - k0 + 0.5) / (k1 - k0 + 1));
        x = x > 3.0 ? 3.0 : x < -3.0 ? -3.0 : x;
        c += x * win * cos(PI2 * fmod((double)k * lag, (double)n) / n); sum += win;
        run += lg[k + w + 1] - lg[k - w];
    }
    return (float)(c / sum);
}

/* ---- Echoes ----
   An echo after s seconds puts a ripple of 1/s Hz on the spectrum, whatever was played: in the spectrum of
   the (log) spectrum it is one sharp line. Notes and rhythm are smeared there. */
typedef struct Echo { float ms, gain, feedback; } Echo;                 /* gain 0: none */

static void echo_find(const float* lr, uint32_t frames, uint32_t sr, Echo* o)
{
    memset(o, 0, sizeof(*o));
    int n = sr > 50000u ? 262144 : 131072;
    if (frames < (uint32_t)n + (uint32_t)n / 2u) n /= 2;
    if (frames < (uint32_t)n) return;
    float*  re = (float*)malloc((size_t)n * 4u * sizeof(float));
    double* lg = (double*)calloc(3u * ((size_t)n / 2u + 1u), sizeof(double));
    if (!re || !lg) { free(re); free(lg); return; }
    double* half[2] = { lg + n / 2 + 1, lg + 2 * (n / 2 + 1) };
    float *im = re + n, *twc = re + 2 * (size_t)n, *tws = re + 3 * (size_t)n;
    for (int i = 0; i < n / 2; ++i) { twc[i] = (float)cos(PI2 * i / n); tws[i] = (float)-sin(PI2 * i / n); }
    const int segs = ((int)frames - n) / (n / 4) + 1;
    for (int s = 0; s < segs; ++s) {
        const float* in = lr + 2 * (size_t)s * (size_t)(n / 4);
        for (int i = 0; i < n; ++i) { re[i] = (in[2 * i] + in[2 * i + 1]) * (float)(0.5 - 0.5 * cos(PI2 * i / n)); im[i] = 0.0f; }
        fft(re, im, n, twc, tws);
        double* hv = half[2 * s >= segs];
        for (int k = 0; k <= n / 2; ++k) {
            double v = log((double)(re[k] * re[k] + im[k] * im[k]) + 1e-12);
            lg[k] += v / segs; hv[k] += v;
        }
    }
    /* Between 150 Hz and 6 kHz, without what changes slowly along the spectrum */
    const int k0 = (int)(150.0 * n / sr), k1 = (int)(6000.0 * n / sr), w = (int)(60.0 * n / sr);
    memset(re, 0, (size_t)n * sizeof(float)); memset(im, 0, (size_t)n * sizeof(float));
    double run = 0.0, sum = 0.0;
    for (int k = k0 - w; k <= k0 + w; ++k) run += lg[k];
    for (int k = k0; k <= k1; ++k) {
        double x = lg[k] - run / (2 * w + 1), win = 0.5 - 0.5 * cos(PI2 * (k - k0 + 0.5) / (k1 - k0 + 1));
        x = x > 3.0 ? 3.0 : x < -3.0 ? -3.0 : x;
        re[k] = (float)(x * win); sum += win;
        run += lg[k + w + 1] - lg[k - w];
    }
    fft(re, im, n, twc, tws);                                           /* half a spectrum: the size is what counts */
    const int a = (int)(0.045f * (float)sr), b = (int)(0.45f * (float)n);
    const int wide = (int)(0.012f * (float)sr);
    float best = 0.0f;
    int   at = 0;
    for (int i = 0; i < n / 2 + 1; ++i) re[i] = sqrtf(re[i] * re[i] + im[i] * im[i]) / (float)sum;
    for (int i = a; i < b; ++i) {
        if (re[i] < 0.03f || re[i] < re[i - 1] || re[i] < re[i + 1]) continue;
        double m = 0.0;                                                 /* against what is around it */
        int    c = 0;
        for (int q = wide / 6; q < wide; ++q) { m += re[i - q] + re[i + q]; c += 2; }
        float z = re[i] / (float)(m / c + 1e-6);
        if (z < 5.0f || re[i] <= best) continue;
        /* a note has a line at every period: those before this one are as strong. An echo has none */
        bool note = false;
        for (int d = 2; d <= 12 && i / d > (int)sr / 500 && i < (int)sr / 5 && !note; ++d)
            for (int q = i / d - 2; q <= i / d + 2; ++q) if (re[q] > 0.8f * re[i]) note = true;
        if (!note) { best = re[i]; at = i; }
    }
    if (at) {
        /* An echo is in every stretch of time and in the lows as in the highs; notes that come again are not */
        const int km = (int)(900.0 * n / sr);
        const double cnt[2] = { (segs + 1) / 2, segs / 2 };
        float lo = 1e9f, mean = 0.0f;
        int   q = 0;
        for (int h = 0; h < 2; ++h) {
            if (cnt[h] < 1.0) continue;
            for (int k = 0; k <= n / 2; ++k) half[h][k] /= cnt[h];
            for (int d = 0; d < 2; ++d) {
                float v = -1.0f;
                for (double e = -1.0; e <= 1.01; e += 0.25) v = fmaxf(v, echo_line(half[h], n, d ? km : k0, d ? k1 : km, w, at + e));
                lo = fminf(lo, v); mean += v; ++q;
            }
        }
        mean /= (float)q;
#ifdef RATA_MATCH_BENCH
        printf("echo? %.1f ms %.3f lowest %.3f mean %.3f\n", at * 1000.0 / sr, (double)best, (double)lo, (double)mean);
#endif
        if (mean < 0.03f || lo < 0.5f * mean) at = 0;
    }
    if (at) {
        /* the first of a row of repetitions: half or a third of the time with a line of its own is the delay */
        for (int d = 3; d >= 2; --d) {
            int c = at / d, r = 1 + at / 2000;
            float v = 0.0f; int vi = 0;
            for (int i = c - r; i <= c + r && i > 0; ++i) if (re[i] > v) { v = re[i]; vi = i; }
            if (c >= a && v > 0.6f * best) { at = vi; best = v; break; }
        }
        float y0 = re[at - 1], y1 = re[at], y2 = re[at + 1], den = y0 - 2.0f * y1 + y2;
        float f = den < 0.0f ? 0.5f * (y0 - y2) / den : 0.0f;
        o->ms = ((float)at + f) * 1000.0f / (float)sr;
        /* the window leaves less of it the later it comes */
        #define HANN_AT(x) ((1.0 - (x)) * (2.0 + cos(PI2 * (x))) / 3.0 + sin(PI2 * (x)) / PI2)
        const double x1 = (double)at / n, x2 = 2.0 * x1;
        o->gain = (float)(best / HANN_AT(x1));
        /* ln|1 + g z / (1 - f z)|^2: the second line is g (f - g / 2) */
        float v = 0.0f;
        int   r = 2 + at / 2000;
        if (2 * at + r < n / 2) for (int i = 2 * at - r; i <= 2 * at + r; ++i) if (re[i] > v) v = re[i];
        o->feedback = x2 < 0.45 && v > 0.012f ? clampf((float)(v / HANN_AT(x2)) / o->gain + 0.5f * o->gain, 0.0f, 0.85f) : 0.5f * o->gain;
        #undef HANN_AT
    }
    free(re); free(lg);
}

/* ---- The chain that is tried ---- */

enum { S_COMP = 0, S_DRIVE, S_DELAY, S_REVERB, S_N };                  /* the equalizer is solved, not tried */
enum { P_CTH = 0, P_CRATIO, P_CATT, P_DDB, P_DKNEE, P_DLOW, P_DEMPH, P_YMIX, P_YFB, P_RDEC, P_RMIX, P_RHF, P_N };
static const struct { int stage; float lo, hi, step; } kPar[P_N] = {
    { S_COMP, -36.0f, 6.0f, 6.0f },                                     /* threshold against the loud passages, dB */
    { S_COMP, 0.15f, 1.0f, 0.2f },                                      /* 1 - 1 / ratio */
    { S_COMP, 0.0f, 5.0f, 1.0f },                                       /* ln ms */
    { S_DRIVE, 0.0f, 66.0f, 5.0f }, { S_DRIVE, 0.0f, 100.0f, 25.0f },
    { S_DRIVE, 3.0f, 6.4f, 0.6f }, { S_DRIVE, -9.0f, 9.0f, 3.0f },      /* ln Hz; dB */
    { S_DELAY, 1.0f, 60.0f, 6.0f }, { S_DELAY, 0.0f, 80.0f, 10.0f },
    { S_REVERB, -1.4f, 2.3f, 0.4f }, { S_REVERB, 0.0f, 4.2f, 0.4f }, { S_REVERB, -2.3f, 0.2f, 0.4f } };   /* ln */

typedef struct Cand {
    bool  use[S_N];
    int   drive;                    /* RATA_APROC_OVERDRIVE .. FUZZ */
    float x[P_N];
    float cost;
    float eq[NB], lev;              /* solved: shape, and level on top */
    Feat  f;                        /* after the equalizer */
} Cand;

typedef struct Worker { struct RataMatch* m; HANDLE th; Lens lens; Look look; float* buf; RataNode* nd; } Worker;
#define MAX_TH 16

struct RataMatch {
    HANDLE          th;
    volatile LONG   stop, done, prog, runs;
    float          *in, *tg;
    uint32_t        n, nt, sr;
    unsigned        parts;          /* RATA_MATCH_DO_ */
    float           top_db;         /* loud passages of the base, dB of a full scale sine */
    Feat            want;
    Echo            echo;
    RataMatchResult res;
    /* the workers */
    Worker          w[MAX_TH];
    int             nw;
    Cand*           list;
    int             count;
    volatile LONG   next, left;
    HANDLE          go, idle;
    const float*    from;           /* input of the candidates, how much of it, and first stage to run */
    uint32_t        len;
    int             first;
    bool            draft;          /* while looking: less oversampling, what is heard of it is the same */
};

static void put(RataFxSettings* fx, int type, int p, float v) { rata_fx_set_value(fx, rata_fx_def(type), p, v); }

static int stage_type(const Cand* c, int s)
{
    static const int k[S_N] = { RATA_APROC_COMPRESSOR, 0, RATA_APROC_DELAY, RATA_APROC_REVERB };
    return s == S_DRIVE ? c->drive : k[s];
}

static void stage_fx(const RataMatch* m, const Cand* c, int s, RataFxSettings* fx)
{
    const float* x = c->x;
    const int    t = stage_type(c, s);
    rata_fx_init_defaults(fx, t);
    fx->on = true;
    switch (s) {
    case S_COMP:
        put(fx, t, RATA_CMP_THRESH, m->top_db + x[P_CTH]);
        put(fx, t, RATA_CMP_RATIO, x[P_CRATIO] < 0.97f ? 1.0f / (1.0f - x[P_CRATIO]) : 30.0f);
        put(fx, t, RATA_CMP_KNEE, 6.0f);
        put(fx, t, RATA_CMP_ATTACK, expf(x[P_CATT]));
        put(fx, t, RATA_CMP_RELEASE, 120.0f);
        break;
    case S_DRIVE:
        /* the tone after the clipping belongs to the equalizer */
        put(fx, t, RATA_DRV_DRIVE, x[P_DDB]);
        put(fx, t, RATA_DRV_KNEE, x[P_DKNEE]);
        put(fx, t, RATA_DRV_PRE_LOWCUT, expf(x[P_DLOW]));
        put(fx, t, RATA_DRV_PRE_MID_GAIN, 0.0f);
        put(fx, t, RATA_DRV_EMPH, x[P_DEMPH]);
        put(fx, t, RATA_DRV_BASS, 0.0f); put(fx, t, RATA_DRV_MID, 0.0f); put(fx, t, RATA_DRV_TREBLE, 0.0f);
        put(fx, t, RATA_DRV_PRESENCE, 0.0f); put(fx, t, RATA_DRV_POST_HICUT, 20000.0f);
        put(fx, t, RATA_DRV_GATE, -120.0f);
        if (m->draft) put(fx, t, RATA_DRV_OS, 1.0f);
        break;
    case S_DELAY:
        put(fx, t, RATA_DLY_SYNC, 0.0f);
        put(fx, t, RATA_DLY_TIME, m->echo.ms);
        put(fx, t, RATA_DLY_FEEDBACK, x[P_YFB]);
        put(fx, t, RATA_DLY_MIX, x[P_YMIX]);
        break;
    default:
        put(fx, t, RATA_RVB_DECAY, expf(x[P_RDEC]));
        put(fx, t, RATA_RVB_SIZE, clampf(8.0f + 7.0f * expf(x[P_RDEC]), 8.0f, 45.0f));
        put(fx, t, RATA_RVB_PREDELAY, clampf(6.0f * expf(x[P_RDEC]), 2.0f, 30.0f));
        put(fx, t, RATA_RVB_HF_MULT, expf(x[P_RHF]));
        if (m->want.v[F_WIDE + 1] < -38.0f) put(fx, t, RATA_RVB_WIDTH, 0.0f);   /* the target has no sides */
        put(fx, t, RATA_RVB_MIX, expf(x[P_RMIX]));
        break;
    }
}

static bool run_fx(RataMatch* m, int type, RataNode* nd, float* lr, uint32_t n)
{
    nd->used = true; nd->kind = RATA_NODE_AUDIO_PROC; nd->proc_type = type;
    RataFxDsp* f = rata_fx_dsp_create(type, m->sr, &nd->fx);
    if (!f) return false;
    for (uint32_t i = 0; i < n && !m->stop; i += 512u) rata_fx_dsp_process(f, nd, lr + 2u * (size_t)i, n - i < 512u ? n - i : 512u, NULL);
    rata_fx_dsp_destroy(f);
    InterlockedIncrement(&m->runs);
    return !m->stop;
}

/* What the equalizer has to add, smoothed: in the lows every note is a band of its own */
static void eq_solve(const Feat* have, const Feat* want, float* eq, float* lev)
{
    float d[NB], w[NB], ht = -200.0f, wt = -200.0f;
    for (int b = 2; b < 29; ++b) { if (have->spec[b] > ht) ht = have->spec[b]; if (want->spec[b] > wt) wt = want->spec[b]; }
    for (int b = 0; b < NB; ++b) {
        d[b] = want->spec[b] - have->spec[b];
        /* where one of them has nothing there is nothing to compare */
        float a = fminf(have->spec[b] - (ht - 62.0f), want->spec[b] - (wt - 62.0f));
        w[b] = b < 2 || b > 29 ? 0.0f : clampf(a / 10.0f, 0.001f, 1.0f);
        /* and the loud bands count more: what sounds is there */
        w[b] *= 0.15f + powf(10.0f, 0.05f * clampf(want->spec[b] - wt, -40.0f, 0.0f));
    }
    for (int b = 0; b < NB; ++b) {
        const float f = band_hz(b), r = f < 130.0f ? 4.5f : f < 300.0f ? 3.0f : f < 700.0f ? 1.7f : 1.0f;
        float s = 0.0f, q = 0.0f;
        for (int i = 0; i < NB; ++i) {
            float k = expf(-0.5f * (float)((i - b) * (i - b)) / (r * r * 0.5f)) * w[i];
            s += k * d[i]; q += k;
        }
        eq[b] = q > 1e-6f ? s / q : 0.0f;
    }
    float m = 0.0f, mw = 0.0f;
    for (int b = 9; b < 26; ++b) { m += eq[b] * w[b]; mw += w[b]; }
    m = mw > 0.0f ? m / mw : 0.0f;
    for (int b = 0; b < NB; ++b) eq[b] = clampf(eq[b] - m, -24.0f, 20.0f);
    *lev = m;
}

/* How far, with every aspect in units of how much it changes between two performances of the same sound */
static float unit_of(int i)
{
    if (i == F_SD)     return 1.0f;
    if (i < F_PK)      return 1.4f;
    if (i < F_FALL)    return 1.6f;
    if (i < F_FALL2)   return 1.8f;
    if (i < F_RISE)    return 0.8f;
    if (i < F_TAIL)    return 3.5f;
    if (i < F_WIDE)    return 6.0f;
    return 1.8f;
}
static int aspect_of(int i) { return i < F_PK ? RATA_MATCH_MOVE : i < F_FALL ? RATA_MATCH_DRIVE : i < F_TAIL ? RATA_MATCH_MOVE : RATA_MATCH_SPACE; }

static float feat_cost(const Feat* a, const Feat* b, float* aspect)
{
    float c = 0.0f, s[RATA_MATCH_ASPECTS] = { 0.0f }, n[RATA_MATCH_ASPECTS] = { 0.0f };
    for (int i = 0; i < F_N; ++i) {
        if (!a->on[i] || !b->on[i]) continue;
        float z = (a->v[i] - b->v[i]) / unit_of(i), e = 4.0f * log1pf(0.25f * z * z);   /* one that is far off does not decide alone */
        c += e;
        s[aspect_of(i)] += e; n[aspect_of(i)] += 1.0f;
    }
    if (aspect) for (int i = 0; i < RATA_MATCH_ASPECTS; ++i) if (n[i] > 0.0f) aspect[i] = 100.0f * expf(-0.09f * s[i] / n[i]);
    return c;
}

static float usual(const Cand* c, int p)
{
    static const float k[P_N] = { -12.0f, 0.7f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 25.0f, 30.0f, 0.3f, 2.5f, -0.7f };
    const int t = c->drive == RATA_APROC_OVERDRIVE ? 0 : c->drive == RATA_APROC_DISTORTION ? 1 : 2;
    static const float knee[3] = { 25.0f, 75.0f, 50.0f }, low[3] = { 4.5f, 4.8f, 4.1f }, emph[3] = { 0.0f, 6.0f, 0.0f };
    return p == P_DKNEE ? knee[t] : p == P_DLOW ? low[t] : p == P_DEMPH ? emph[t] : k[p];
}

static void judge(RataMatch* m, Cand* c, const Look* k)
{
    Feat f;
    describe(k, NULL, &f);
    eq_solve(&f, &m->want, c->eq, &c->lev);
    describe(k, c->eq, &c->f);
    c->cost = feat_cost(&c->f, &m->want, NULL);
    /* An equalizer that has to invent what is not there is the sign that something else is missing */
    for (int b = 5; b < 28; ++b) {
        float o = c->eq[b] > 8.0f ? (c->eq[b] - 8.0f) / 4.0f : c->eq[b] < -16.0f ? (-16.0f - c->eq[b]) / 6.0f : 0.0f;
        c->cost += 0.35f * o * o;
    }
    /* Between two that explain the same, the usual one */
    for (int s = 0; s < S_N; ++s) if (c->use[s] && s != S_DELAY) c->cost += 1.0f;
    for (int p = 0; p < P_N; ++p) {
        if (!c->use[kPar[p].stage] || p == P_DDB) continue;
        float z = (c->x[p] - usual(c, p)) / kPar[p].step;
        c->cost += (p == P_RDEC ? 0.2f : 0.06f) * z * z;
    }
}

static void run_one(RataMatch* m, Worker* w, Cand* c)
{
    c->cost = 1e9f;
    memcpy(w->buf, m->from, (size_t)m->len * 2u * sizeof(float));
    for (int s = m->first; s < S_N; ++s) {
        if (!c->use[s]) continue;
        stage_fx(m, c, s, &w->nd->fx);
        if (!run_fx(m, stage_type(c, s), w->nd, w->buf, m->len)) return;
    }
    if (look(&w->look, &w->lens, w->buf, m->len)) judge(m, c, &w->look);
}

static DWORD WINAPI work_main(LPVOID p)
{
    Worker*    w = (Worker*)p;
    RataMatch* m = w->m;
    for (;;) {
        WaitForSingleObject(m->go, INFINITE);
        if (m->stop) return 0;
        LONG i = InterlockedIncrement(&m->next) - 1;
        if (i < m->count) run_one(m, w, &m->list[i]);
        if (InterlockedDecrement(&m->left) == 0) SetEvent(m->idle);
    }
}

/* All of them, each in a thread; false when it was stopped */
static bool try_all(RataMatch* m, Cand* c, int n)
{
    if (n <= 0) return true;
    m->list = c; m->count = n; m->next = 0; m->left = n;
    ResetEvent(m->idle);
    ReleaseSemaphore(m->go, n, NULL);
    while (WaitForSingleObject(m->idle, 50) == WAIT_TIMEOUT) if (m->stop) break;
    while (m->stop && m->left > 0 && m->next < m->count) { if (WaitForSingleObject(m->go, 0) != WAIT_OBJECT_0) break; InterlockedDecrement(&m->left); }
    LONG p = m->prog + (960 - m->prog) / 12 + 1;
    InterlockedExchange(&m->prog, p < 960 ? p : 960);
    return !m->stop;
}

static int best_of(const Cand* c, int n) { int b = 0; for (int i = 1; i < n; ++i) if (c[i].cost < c[b].cost) b = i; return b; }

/* Pattern search: every setting one step up and down, then all the good steps together; shorter steps when nothing helps */
static bool refine(RataMatch* m, Cand* c, unsigned stages, int rounds)
{
    static const int MAXC = 2 * P_N + 1;
    Cand* t = (Cand*)malloc((size_t)MAXC * sizeof(Cand));
    if (!t) return false;
    float k = 1.0f;
    bool  ok = true;
    for (int r = 0; r < rounds && ok && k > 0.2f; ++r) {
        int n = 0, who[2 * P_N];
        for (int p = 0; p < P_N; ++p) {
            if (!c->use[kPar[p].stage] || !(stages & (1u << kPar[p].stage))) continue;
            for (int s = -1; s <= 1; s += 2) {
                float v = clampf(c->x[p] + (float)s * k * kPar[p].step, kPar[p].lo, kPar[p].hi);
                if (fabsf(v - c->x[p]) < 0.1f * k * kPar[p].step) continue;
                t[n] = *c; t[n].x[p] = v; who[n++] = p;
            }
        }
        if (!(ok = try_all(m, t, n))) break;
        int b = best_of(t, n);
        /* together: a fitted parabola for every setting that has both sides */
        Cand j = *c;
        int  moved = 0;
        for (int i = 0; i < n; ++i) {
            int p = who[i];
            if (i + 1 < n && who[i + 1] == p) {
                float a = t[i].cost, d = t[i + 1].cost, h = a - 2.0f * c->cost + d, s = k * kPar[p].step;
                float q = h > 1e-3f ? clampf(0.5f * (a - d) / h, -1.0f, 1.0f) : a < d ? -1.0f : 1.0f;
                if (h <= 1e-3f && fminf(a, d) >= c->cost) q = 0.0f;
                j.x[p] = clampf(c->x[p] + q * s, kPar[p].lo, kPar[p].hi);
                moved++; ++i;
            } else if (t[i].cost < c->cost) { j.x[p] = t[i].x[p]; moved++; }
        }
        if (moved > 1 && !(ok = try_all(m, &j, 1))) break;
        const float old = c->cost;
        if (moved > 1 && j.cost < t[b].cost && j.cost < old) *c = j;
        else if (n && t[b].cost < old) *c = t[b];
        if (c->cost > old - 0.15f) k *= 0.5f;
    }
    free(t);
    return ok;
}

/* Runs the stages before s once, for everything that only changes what comes from s on; to end it: m->from, m->first */
static bool hold(RataMatch* m, const Cand* c, int s, float* mem)
{
    memcpy(mem, m->from, (size_t)m->len * 2u * sizeof(float));
    for (int i = 0; i < s; ++i) {
        if (!c->use[i]) continue;
        stage_fx(m, c, i, &m->w[0].nd->fx);
        if (!run_fx(m, stage_type(c, i), m->w[0].nd, mem, m->len)) return false;
    }
    m->from = mem; m->first = s;
    return true;
}

/* The best with and without this stage, starting from c */
static bool try_stage(RataMatch* m, Cand* c, int s, float* mem)
{
    if (s == S_REVERB && mem) {
        const float* from = m->from;
        bool done = hold(m, c, s, mem) && try_stage(m, c, s, NULL);
        m->from = from; m->first = 0;
        return done;
    }
    Cand* t = (Cand*)malloc(40u * sizeof(Cand));
    if (!t) return false;
    int n = 0;
    bool ok = true;
    if (s == S_DRIVE) {
        static const struct { int type; float knee, low, emph; } k[3] = {
            { RATA_APROC_OVERDRIVE, 25.0f, 4.5f, 0.0f }, { RATA_APROC_DISTORTION, 75.0f, 4.8f, 6.0f }, { RATA_APROC_FUZZ, 50.0f, 4.1f, 0.0f } };
        static const float db[7] = { 6.0f, 13.0f, 20.0f, 28.0f, 37.0f, 47.0f, 58.0f };
        for (int a = 0; a < 3; ++a) for (int b = 0; b < 7; ++b) {
            if (a == 1 && b == 0) continue;
            if (a == 2 && b < 3) continue;
            t[n] = *c; t[n].use[s] = true; t[n].drive = k[a].type;
            t[n].x[P_DDB] = db[b]; t[n].x[P_DKNEE] = k[a].knee; t[n].x[P_DLOW] = k[a].low; t[n].x[P_DEMPH] = k[a].emph; ++n;
        }
    } else if (s == S_COMP) {
        static const float th[4] = { -3.0f, -10.0f, -18.0f, -26.0f }, ra[3] = { 0.5f, 0.75f, 0.92f };
        for (int a = 0; a < 4; ++a) for (int b = 0; b < 3; ++b) { t[n] = *c; t[n].use[s] = true; t[n].x[P_CTH] = th[a]; t[n].x[P_CRATIO] = ra[b]; t[n].x[P_CATT] = 2.3f; ++n; }
    } else if (s == S_REVERB) {
        static const float de[5] = { -1.0f, -0.4f, 0.2f, 0.8f, 1.4f }, mx[4] = { 1.4f, 2.1f, 2.8f, 3.5f };
        for (int a = 0; a < 5; ++a) for (int b = 0; b < 4; ++b) { t[n] = *c; t[n].use[s] = true; t[n].x[P_RDEC] = de[a]; t[n].x[P_RMIX] = mx[b]; t[n].x[P_RHF] = -0.7f; ++n; }
    }
    Cand off = *c;
    if (off.use[s]) { off.use[s] = false; t[n++] = off; }
    ok = try_all(m, t, n);
    if (ok) {
        if (c->use[s]) off = t[n - 1];
        int b = best_of(t, c->use[s] ? n - 1 : n);
        Cand q = t[b];
        if (c->use[s] && c->cost < q.cost) q = *c;
        /* two drives that are about as good may end up in different places: the best of each kind goes on */
        ok = refine(m, &q, 1u << s, 4);
        if (ok && s == S_DRIVE) {
            for (int a = RATA_APROC_OVERDRIVE; a <= RATA_APROC_FUZZ && ok; ++a) {
                if (a == q.drive) continue;
                int e = -1;
                for (int i = 0; i < n; ++i) if (t[i].use[s] && t[i].drive == a && (e < 0 || t[i].cost < t[e].cost)) e = i;
                if (e < 0 || t[e].cost > q.cost * 1.35f + 3.0f) continue;
                Cand z = t[e];
                ok = refine(m, &z, 1u << s, 4);
                if (z.cost < q.cost) q = z;
            }
        }
#ifdef RATA_MATCH_BENCH
        printf("stage %d: with %.1f without %.1f\n", s, (double)q.cost, (double)off.cost);
#endif
        /* it stays only when the sound asks for it */
        *c = q.cost < 0.88f * off.cost - 1.5f ? q : off;
    }
    free(t);
    return ok;
}

#define CURVE_MAX RATA_EQ_MAX_PTS

/* The correction as a drawn curve of few points */
static void eq_curve(RataFxSettings* fx, const float* eq)
{
    RataEqCurve* c = &fx->curve[0];
    const double span = log(20000.0 / 20.0);
    bool keep[NB];
    int  n = NB - 1;
    for (int b = 0; b < NB; ++b) keep[b] = b > 0;
    /* the point whose loss is noticed least goes, until they fit and every loss would be heard */
    for (;;) {
        float best = 1e9f;
        int   at = -1;
        for (int b = 2; b < NB - 1; ++b) {
            if (!keep[b]) continue;
            int p = b - 1, q = b + 1;
            while (!keep[p]) --p;
            while (!keep[q]) ++q;
            float e = 0.0f;
            for (int i = p + 1; i < q; ++i) e = fmaxf(e, fabsf(eq[p] + (eq[q] - eq[p]) * (float)(i - p) / (float)(q - p) - eq[i]));
            if (e < best) { best = e; at = b; }
        }
        if (at < 0 || (n <= CURVE_MAX && best > 0.6f)) break;
        keep[at] = false; --n;
    }
    rata_eq_init_default(c);
    c->enabled = true;
    c->num_pts = 0;
    for (int b = 1; b < NB; ++b) if (keep[b] && c->num_pts < CURVE_MAX) {
        c->pts[c->num_pts].x_norm = clampf((float)(log(band_hz(b) / 20.0) / span), 0.0f, 1.0f);
        c->pts[c->num_pts++].y_db = floorf(eq[b] * 10.0f + 0.5f) * 0.1f;
    }
    c->pts[0].x_norm = 0.0f; c->pts[c->num_pts - 1].x_norm = 1.0f;
}

static float tone_like(const Feat* a, const Feat* b, int lo, int hi, float* da, float* db)
{
    float m[2] = { 0.0f, 0.0f }, e = 0.0f, n = (float)(hi - lo);
    for (int i = lo; i < hi; ++i) { m[0] += a->spec[i] / n; m[1] += b->spec[i] / n; }
    for (int i = 0; i < NB; ++i) {
        float x = 0.0f, y = 0.0f;                                       /* seen as wide as the equalizer sees it */
        for (int k = -1; k <= 1; ++k) { int q = i + k < 0 ? 0 : i + k > NB - 1 ? NB - 1 : i + k; x += a->spec[q] / 3.0f; y += b->spec[q] / 3.0f; }
        if (da) da[i] = x - m[0];
        if (db) db[i] = y - m[1];
        if (i >= lo && i < hi) e += fabsf(x - m[0] - y + m[1]) / n;
    }
    return 100.0f * expf(-e / 14.0f);
}

static void match(RataMatch* m)
{
    RataMatchResult* o = &m->res;
    Worker* w = &m->w[0];
    Look    lk = { 0, 0, NULL };
    Cand    c;
    int     one = 0;
    memset(&c, 0, sizeof(c));

    /* A base on one side only goes to both before anything else */
    double ll = 1e-12, rr = 1e-12;
    for (uint32_t i = 0; i < m->n; ++i) { ll += (double)m->in[2 * i] * m->in[2 * i]; rr += (double)m->in[2 * i + 1] * m->in[2 * i + 1]; }
    if (ll > 1000.0 * rr) one = 1; else if (rr > 1000.0 * ll) one = 2;
    if (one) for (uint32_t i = 0; i < m->n; ++i) m->in[2 * i] = m->in[2 * i + 1] = m->in[2 * i + (one == 2)];
    ll = rr = 1e-12;
    for (uint32_t i = 0; i < m->nt; ++i) { ll += (double)m->tg[2 * i] * m->tg[2 * i]; rr += (double)m->tg[2 * i + 1] * m->tg[2 * i + 1]; }
    if (ll > 1000.0 * rr || rr > 1000.0 * ll) { int s = rr > ll; for (uint32_t i = 0; i < m->nt; ++i) m->tg[2 * i] = m->tg[2 * i + 1] = m->tg[2 * i + s]; }

    if (!look(&lk, &w->lens, m->tg, m->nt)) return;
    describe(&lk, NULL, &m->want);
    Feat base;
    if (!look(&lk, &w->lens, m->in, m->n)) return;
    describe(&lk, NULL, &base);
    if (m->want.top < -90.0f || base.top < -90.0f) return;
    m->top_db = base.top;
    o->ok = true;
    float ht = -200.0f, wt = -200.0f;
    for (int b = 2; b < 29; ++b) { if (base.spec[b] > ht) ht = base.spec[b]; if (m->want.spec[b] > wt) wt = m->want.spec[b]; }
    o->lo = 4; o->hi = 29;
    while (o->lo < 12 && m->want.spec[o->lo] < wt - 35.0f) o->lo++;
    while (o->hi > 18 && m->want.spec[o->hi - 1] < wt - 60.0f) o->hi--;
    feat_cost(&base, &m->want, o->before);
    o->before[RATA_MATCH_TONE] = tone_like(&base, &m->want, o->lo, o->hi, o->base, o->target);

    /* Echoes are read off the sounds; the rest is tried */
    Echo eb;
    echo_find(m->in, m->n, m->sr, &eb);
    echo_find(m->tg, m->nt, m->sr, &m->echo);
    if ((eb.gain > 0.0f && fabsf(eb.ms - m->echo.ms) < 1.0f) || !(m->parts & RATA_MATCH_DO_SPACE)) m->echo.gain = 0.0f;
    /* The stretch with most sound, to look for the chain; the whole to finish it */
    const uint32_t part = m->n < 8u * m->sr ? m->n : 8u * m->sr;
    float* mem = (float*)malloc((size_t)m->n * 2u * sizeof(float));
    if (!mem) { free(lk.f); return; }
    uint32_t at = 0;
    {
        const int hop = w->lens.hop, win = ((int)part - w->lens.n) / hop + 1;
        int sum = 0, most = -1;
        for (int t = 0; t < lk.nf; ++t) {
            float p = 1e-14f, q = 1e-14f;
            for (int b = 4; b < 28; ++b) { p += lk.f[t].pw[b]; if (t >= win) q += lk.f[t - win].pw[b]; }
            const float th = base.top - 25.0f;
            sum += 10.0f * fast_log10(p) > th;
            if (t >= win) sum -= 10.0f * fast_log10(q) > th;
            if (t >= win - 1 && sum > most) { most = sum; at = (uint32_t)((t - win + 1) * hop); }
        }
        if (at + part > m->n) at = m->n - part;
    }
    m->from = m->in + 2 * (size_t)at; m->len = part; m->first = 0; m->draft = true;
    for (int p = 0; p < P_N; ++p) c.x[p] = 0.5f * (kPar[p].lo + kPar[p].hi);
    c.drive = RATA_APROC_OVERDRIVE;
    if (m->echo.gain > 0.0f) {
        c.use[S_DELAY] = true;
        float g = clampf(m->echo.gain, 0.02f, 0.9f);
        c.x[P_YMIX] = clampf(100.0f * g / (1.0f + g), 1.0f, 60.0f);
        c.x[P_YFB] = 100.0f * m->echo.feedback;
    }
    bool ok = try_all(m, &c, 1);
    /* The stage that explains most goes in first; the others only have to explain what is left */
    static const struct { int s; unsigned part; } kTry[3] = { { S_DRIVE, RATA_MATCH_DO_DRIVE }, { S_REVERB, RATA_MATCH_DO_SPACE }, { S_COMP, RATA_MATCH_DO_DYN } };
    for (int r = 0; r < 3 && ok; ++r) {
        Cand next = c;
        for (int i = 0; i < 3 && ok; ++i) {
            if (c.use[kTry[i].s] || !(m->parts & kTry[i].part)) continue;
            Cand t = c;
            ok = try_stage(m, &t, kTry[i].s, mem);
            if (ok && t.cost < next.cost) next = t;
        }
        if (next.cost >= c.cost) break;
        c = next;
    }
    /* once more the kind of breakup, now that the room is known */
    if (ok && c.use[S_DRIVE] && c.use[S_REVERB]) ok = try_stage(m, &c, S_DRIVE, NULL);
#ifdef RATA_MATCH_BENCH
    printf("after the search: cost %.1f comp %d drive %d reverb %d\n", (double)c.cost, c.use[0], c.use[1] ? c.drive : 0, c.use[3]);
#endif
    free(mem);
    m->from = m->in; m->len = m->n;
    ok = ok && try_all(m, &c, 1) && refine(m, &c, 0xFu & ~(1u << S_DELAY), 5);
    /* One that could as well not be there goes */
    for (int s = 0; s < S_N && ok; ++s) {
        if (!c.use[s] || s == S_DELAY) continue;
        Cand t = c;
        t.use[s] = false;
        ok = try_all(m, &t, 1);
#ifdef RATA_MATCH_BENCH
        printf("without %d: %.1f instead of %.1f\n", s, (double)t.cost, (double)c.cost);
#endif
        if (ok && t.cost < 1.12f * c.cost + 1.5f) c = t;
    }
    m->draft = false;
    if (!ok) { free(lk.f); return; }
    InterlockedExchange(&m->prog, 965);

    /* The equalizer: the whole chain with its real curve, corrected once by what came out */
    RataFxSettings eq;
    Feat  out;
    float want[NB], lev = c.lev;
    memcpy(want, c.eq, sizeof(want));
    float* dry = (float*)malloc((size_t)m->n * 2u * sizeof(float));
    if (!dry) { free(lk.f); o->ok = false; return; }
    memcpy(dry, m->in, (size_t)m->n * 2u * sizeof(float));
    int na = 0;
    if (one) {
        o->step[na].type = RATA_APROC_GAIN;
        rata_fx_init_defaults(&o->step[na].fx, RATA_APROC_GAIN);
        o->step[na].fx.on = true;
        put(&o->step[na].fx, RATA_APROC_GAIN, RATA_GAI_CHANNELS, (float)(one == 1 ? RATA_GCH_LEFT : RATA_GCH_RIGHT));
        strcpy(o->step[na++].why, "Both sides get the only one that sounds");
    }
    for (int s = S_COMP; s <= S_DRIVE; ++s) {
        if (!c.use[s]) continue;
        stage_fx(m, &c, s, &w->nd->fx);
        o->step[na].type = stage_type(&c, s); o->step[na].fx = w->nd->fx;
        strcpy(o->step[na++].why, s == S_COMP ? "Loud and soft as close as in the target" : "Breaks up as much as the target");
        if (!run_fx(m, stage_type(&c, s), w->nd, dry, m->n)) { free(dry); o->ok = false; return; }
    }
    const int at_eq = na;
    bool use_eq = false, use_lev = false;                               /* the first pass shows whether they are needed */
    float peak = 0.0f;
    for (int pass = 0; pass < 4; ++pass) {
        rata_fx_init_defaults(&eq, RATA_APROC_EQ);
        eq.on = true;
        if (use_eq) eq_curve(&eq, want);
        put(&eq, RATA_APROC_EQ, RATA_EQ_OUTPUT, use_eq || use_lev ? lev : 0.0f);
        memcpy(w->buf, dry, (size_t)m->n * 2u * sizeof(float));
        na = at_eq;
        if (use_eq || use_lev) {
            o->step[na].type = RATA_APROC_EQ; o->step[na].fx = eq;
            strcpy(o->step[na++].why, use_eq && use_lev ? "The balance and the level of the target" : use_eq ? "The balance of the target" : "The level of the target");
            w->nd->fx = eq;
            if (!run_fx(m, RATA_APROC_EQ, w->nd, w->buf, m->n)) { free(dry); o->ok = false; return; }
        }
        for (int s = S_DELAY; s <= S_REVERB; ++s) {
            if (!c.use[s]) continue;
            stage_fx(m, &c, s, &w->nd->fx);
            o->step[na].type = stage_type(&c, s); o->step[na].fx = w->nd->fx;
            if (s == S_DELAY) snprintf(o->step[na].why, sizeof(o->step[na].why), "The echo of the target, every %.0f ms", (double)m->echo.ms);
            else strcpy(o->step[na].why, "The room of the target");
            ++na;
            if (!run_fx(m, stage_type(&c, s), w->nd, w->buf, m->n)) { free(dry); o->ok = false; return; }
        }
        peak = 0.0f;
        for (uint32_t i = 0; i < 2u * m->n; ++i) { float a = fabsf(w->buf[i]); if (a > peak) peak = a; }
        if (!look(&lk, &w->lens, w->buf, m->n)) break;
        describe(&lk, NULL, &out);
        float d[NB], l;
        eq_solve(&out, &m->want, d, &l);
        if (pass == 0) {
            use_eq  = (m->parts & RATA_MATCH_DO_EQ) && tone_like(&out, &m->want, o->lo, o->hi, NULL, NULL) < 94.5f;
            /* the level it had, when that of the target is not wanted: the chain must not change it */
            if (!(m->parts & RATA_MATCH_DO_LEVEL)) l = base.top - out.top;
            use_lev = fabsf(l) > 2.0f;
            if (!use_eq && !use_lev) break;
            memcpy(want, d, sizeof(want)); lev = l;
            continue;
        }
        if (pass == 3 || !use_eq) break;
        for (int b = 0; b < NB; ++b) want[b] = clampf(want[b] + 0.8f * d[b], -24.0f, 20.0f);
        if (m->parts & RATA_MATCH_DO_LEVEL) lev += l; else lev += base.top - out.top;
    }
    o->n = na;
    /* never into the ceiling because of the level alone */
    if (peak > 0.89f && (use_eq || use_lev)) put(&o->step[at_eq].fx, RATA_APROC_EQ, RATA_EQ_OUTPUT, lev - 20.0f * log10f(peak / 0.89f));
    feat_cost(&out, &m->want, o->after);
    o->after[RATA_MATCH_TONE] = tone_like(&out, &m->want, o->lo, o->hi, o->out, NULL);

    /* What no processor gives */
    const float dr = base.v[F_PK + 5] - m->want.v[F_PK + 5];
    if (!c.use[S_REVERB] && base.v[F_WIDE + 1] > m->want.v[F_WIDE + 1] + 6.0f)
        strcpy(o->note, "The base has more room around it than the target. That cannot be taken off: record it closer or drier.");
    else if (!c.use[S_DRIVE] && dr < -5.0f && o->after[RATA_MATCH_DRIVE] < 60.0f)
        strcpy(o->note, "The base is already more distorted than the target. That cannot be undone: give it a cleaner sound.");
    else if (o->after[RATA_MATCH_DRIVE] < 45.0f || o->after[RATA_MATCH_MOVE] < 45.0f)
        strcpy(o->note, "They are still different in how they are played. Play the same part, or let the target sound alone, without the rest of the song.");
    free(dry);
    free(lk.f);
#ifdef RATA_MATCH_BENCH
    printf("cost %.1f  echo %.1f ms %.3f %.3f  feats(want/out):\n", (double)c.cost, (double)m->echo.ms, (double)m->echo.gain, (double)m->echo.feedback);
    for (int i = 0; i < F_N; ++i) printf(" %.1f/%.1f", (double)m->want.v[i], (double)out.v[i]);
    puts("");
#endif
}

static DWORD WINAPI match_main(LPVOID p)
{
    RataMatch* m = (RataMatch*)p;
    LARGE_INTEGER a, b, q;
    QueryPerformanceFrequency(&q);
    QueryPerformanceCounter(&a);
    match(m);
    QueryPerformanceCounter(&b);
    m->res.runs = (int)m->runs;
    m->res.ms = (float)((double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)q.QuadPart);
    InterlockedExchange(&m->prog, 1000);
    InterlockedExchange(&m->done, 1);
    return 0;
}

RataMatch* rata_match_start(float* base, uint32_t nb, float* target, uint32_t nt, uint32_t sr, unsigned parts)
{
    RataMatch* m = base && target && nb > 2u * sr && nt > 2u * sr ? (RataMatch*)calloc(1, sizeof(*m)) : NULL;
    if (!m) { free(base); free(target); return NULL; }
    m->in = base; m->n = nb; m->tg = target; m->nt = nt; m->sr = sr; m->parts = parts;
    m->go = CreateSemaphoreW(NULL, 0, 100000, NULL);
    m->idle = CreateEventW(NULL, TRUE, FALSE, NULL);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    /* some of the processor is left to the sound that is playing meanwhile */
    int  want = (int)si.dwNumberOfProcessors * 3 / 4;
    want = want < 1 ? 1 : want > MAX_TH ? MAX_TH : want;
    bool ok = m->go && m->idle;
    for (int i = 0; i < want && ok; ++i) {
        Worker* w = &m->w[m->nw++];
        w->m = m;
        w->buf = (float*)malloc((size_t)nb * 2u * sizeof(float));
        w->nd  = (RataNode*)calloc(1, sizeof(RataNode));
        ok = w->buf && w->nd && lens_make(&w->lens, sr);
        if (ok) w->th = CreateThread(NULL, 0, work_main, w, 0, NULL);
        if (w->th) SetThreadPriority(w->th, THREAD_PRIORITY_BELOW_NORMAL); else ok = false;
    }
    if (ok) m->th = CreateThread(NULL, 0, match_main, m, 0, NULL);
    if (!m->th) { rata_match_free(m); return NULL; }
    SetThreadPriority(m->th, THREAD_PRIORITY_BELOW_NORMAL);
    return m;
}

float rata_match_progress(const RataMatch* m) { return m ? (float)m->prog / 1000.0f : 0.0f; }
const RataMatchResult* rata_match_result(const RataMatch* m) { return m && m->done ? &m->res : NULL; }

void rata_match_free(RataMatch* m)
{
    if (!m) return;
    InterlockedExchange(&m->stop, 1);
    if (m->go) ReleaseSemaphore(m->go, MAX_TH, NULL);
    for (int i = 0; i < m->nw; ++i) if (m->w[i].th) { WaitForSingleObject(m->w[i].th, INFINITE); CloseHandle(m->w[i].th); }
    if (m->idle) SetEvent(m->idle);
    if (m->th) { WaitForSingleObject(m->th, INFINITE); CloseHandle(m->th); }
    for (int i = 0; i < m->nw; ++i) { free(m->w[i].buf); free(m->w[i].nd); free(m->w[i].look.f); lens_free(&m->w[i].lens); }
    if (m->go) CloseHandle(m->go);
    if (m->idle) CloseHandle(m->idle);
    free(m->in); free(m->tg);
    free(m);
}

#ifdef RATA_MATCH_BENCH
void rata_match_bench_feat(const float* lr, uint32_t n, uint32_t sr, float* v, float* spec, int* nv)
{
    Lens l; Look k = { 0 }; Feat f;
    lens_make(&l, sr); look(&k, &l, lr, n); describe(&k, NULL, &f);
    for (int i = 0; i < F_N; ++i) v[i] = f.on[i] ? f.v[i] : NAN;
    memcpy(spec, f.spec, sizeof(f.spec)); *nv = F_N;
    free(k.f); lens_free(&l);
}
#endif