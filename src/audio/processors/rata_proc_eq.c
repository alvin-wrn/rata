/* Curve bank: a drawn frequency curve as a zero-latency filter, shared by every processor that
   has an EQ curve.

   The bank is RATA_EQ_RES resonators in parallel whose poles never move: only their output
   weights follow the curve. That gives three things at once:
     - stability by construction and click-free edits (the output is linear in the weights, so a
       change is an exact per-sample crossfade, whatever the new curve is);
     - the curve as drawn, up to the top of the band (no bilinear cramping near Nyquist);
     - a loop of independent lanes that the compiler turns into SIMD code.

   Design: the curve gives the magnitude; its minimum phase comes from Bode's gain / phase
   relation, a matrix over ln tan(w / 2) where the integral is exact for piecewise linear
   curves; the weights are the least-squares solution for those fixed poles, also a matrix. Both
   matrices depend on the sample rate only and are built once (rata_eq_bank_prepare), so a new
   curve costs two matrix products. */

#include "rata_proc.h"
#include "rata_fxdsp.h"
#include "../rata_eq.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define EQ_K    RATA_EQ_K                 /* frequencies the curve is matched at */
#define EQ_U    (2 * RATA_EQ_RES + 1)     /* unknowns: two weights per resonator and the direct path */
#define EQ_RATES 8

typedef struct EqTables {
    uint32_t sr;
    float    pr[RATA_EQ_RES], pi[RATA_EQ_RES];
    float    hz[EQ_K];
    float    bode[EQ_K][EQ_K];            /* dB -> radians */
    float    fit[EQ_U][2 * EQ_K];         /* target (re, im) -> weights */
} EqTables;

static EqTables* volatile s_tables[EQ_RATES];

/* Integral of ln coth(|x| / 2) from 0 to v (odd in v): series in e^-x away from 0, and the
   complement to pi^2 / 4 is what the series sums */
static double bode_int(double v)
{
    double a = fabs(v), r;
    if (a < 1e-9) return 0.0;
    if (a < 0.5) {
        /* ln coth(x/2) = -ln(x/2) + x^2/12 - 7 x^4/1440 + ... */
        double a3 = a * a * a;
        r = a * (1.0 - log(a * 0.5)) + a3 / 36.0 - 7.0 * a3 * a * a / 7200.0 + 31.0 * a3 * a3 * a / 1270080.0;
    } else {
        double s = 0.0, e = exp(-a), p = e;
        for (int k = 1; k < 80; k += 2) { s += p / ((double)k * (double)k); p *= e * e; }
        r = M_PI * M_PI / 4.0 - 2.0 * s;
    }
    return v < 0.0 ? -r : r;
}

/* Response at w of the two outputs of resonator s[n] = p s[n-1] + x[n]: its real and imaginary parts */
static void res_resp(double pr, double pi, double w, double* re, double* im)
{
    double c = cos(w), s = -sin(w), r2 = pr * pr + pi * pi;
    double dr = 1.0 - 2.0 * pr * c + r2 * (c * c - s * s), di = -2.0 * pr * s + r2 * 2.0 * c * s;
    double d = dr * dr + di * di;
    double nr = 1.0 - pr * c, ni = -pr * s;
    re[0] = (nr * dr + ni * di) / d;  im[0] = (ni * dr - nr * di) / d;
    nr = pi * c; ni = pi * s;
    re[1] = (nr * dr + ni * di) / d;  im[1] = (ni * dr - nr * di) / d;
}

static EqTables* tables_build(uint32_t sr)
{
    EqTables* t = (EqTables*)malloc(sizeof(EqTables));
    double*   A = (double*)malloc(sizeof(double) * EQ_U * 2 * EQ_K);   /* [unknown][row] */
    double*   N = (double*)calloc((size_t)EQ_U * EQ_U, sizeof(double));
    if (!t || !A || !N) { free(t); free(A); free(N); return NULL; }
    t->sr = sr;

    /* Poles: log spaced from 14 Hz to Nyquist, each as wide as 1.6 times the space around it */
    double f[RATA_EQ_RES], lo = 2.0 * M_PI * 14.0 / (double)sr, hi = M_PI * 0.985;
    for (int i = 0; i < RATA_EQ_RES; ++i) f[i] = lo * pow(hi / lo, (double)i / (double)(RATA_EQ_RES - 1));
    double dpr[RATA_EQ_RES], dpi[RATA_EQ_RES];
    for (int i = 0; i < RATA_EQ_RES; ++i) {
        double bw = (i == 0) ? f[1] - f[0] : (i == RATA_EQ_RES - 1) ? f[i] - f[i - 1] : 0.5 * (f[i + 1] - f[i - 1]);
        double r = exp(-0.8 * bw);
        /* Rounded to float first: the weights are fitted to the poles the audio loop really has */
        t->pr[i] = (float)(r * cos(f[i]));
        t->pi[i] = (float)(r * sin(f[i]));
        dpr[i] = (double)t->pr[i];
        dpi[i] = (double)t->pi[i];
    }

    double u[EQ_K], ua = log(tan(M_PI * 8.0 / (double)sr)), ub = log(tan(M_PI * 0.5 * 0.9995));
    double h = (ub - ua) / (double)(EQ_K - 1);
    for (int k = 0; k < EQ_K; ++k) {
        u[k] = ua + h * (double)k;
        double w = 2.0 * atan(exp(u[k]));
        t->hz[k] = (float)(w * (double)sr / (2.0 * M_PI));
        for (int s = 0; s < RATA_EQ_RES; ++s) {
            double re[2], im[2];
            res_resp(dpr[s], dpi[s], w, re, im);
            A[(2 * s) * 2 * EQ_K + k] = re[0];      A[(2 * s) * 2 * EQ_K + EQ_K + k] = im[0];
            A[(2 * s + 1) * 2 * EQ_K + k] = re[1];  A[(2 * s + 1) * 2 * EQ_K + EQ_K + k] = im[1];
        }
        A[(EQ_U - 1) * 2 * EQ_K + k] = 1.0;
        A[(EQ_U - 1) * 2 * EQ_K + EQ_K + k] = 0.0;
    }
    /* Toeplitz: the kernel only depends on the distance between grid points */
    for (int i = 0; i < EQ_K; ++i) {
        for (int j = 0; j < EQ_K; ++j) {
            double s = 0.0;
            if (j > 0)        s += (bode_int(u[j] - u[i]) - bode_int(u[j - 1] - u[i])) / h;
            if (j < EQ_K - 1) s -= (bode_int(u[j + 1] - u[i]) - bode_int(u[j] - u[i])) / h;
            t->bode[i][j] = (float)(s / M_PI * 0.11512925464970229);
        }
    }

    /* Normal equations with unit-norm columns and a trace of regularisation, by Cholesky */
    double sc[EQ_U];
    for (int i = 0; i < EQ_U; ++i) {
        double* a = &A[i * 2 * EQ_K], s = 0.0;
        for (int r = 0; r < 2 * EQ_K; ++r) s += a[r] * a[r];
        sc[i] = 1.0 / sqrt(s);
        for (int r = 0; r < 2 * EQ_K; ++r) a[r] *= sc[i];
    }
    for (int i = 0; i < EQ_U; ++i) {
        for (int j = 0; j <= i; ++j) {
            double s = 0.0;
            const double *a = &A[i * 2 * EQ_K], *b = &A[j * 2 * EQ_K];
            for (int r = 0; r < 2 * EQ_K; ++r) s += a[r] * b[r];
            if (i == j) s += 1e-9;
            for (int k = 0; k < j; ++k) s -= N[i * EQ_U + k] * N[j * EQ_U + k];
            N[i * EQ_U + j] = (i == j) ? sqrt(s > 1e-14 ? s : 1e-14) : s / N[j * EQ_U + j];
        }
    }
    for (int r = 0; r < 2 * EQ_K; ++r) {
        double x[EQ_U];
        for (int i = 0; i < EQ_U; ++i) {
            double s = A[i * 2 * EQ_K + r];
            for (int k = 0; k < i; ++k) s -= N[i * EQ_U + k] * x[k];
            x[i] = s / N[i * EQ_U + i];
        }
        for (int i = EQ_U - 1; i >= 0; --i) {
            double s = x[i];
            for (int k = i + 1; k < EQ_U; ++k) s -= N[k * EQ_U + i] * x[k];
            x[i] = s / N[i * EQ_U + i];
        }
        for (int i = 0; i < EQ_U; ++i) t->fit[i][r] = (float)(x[i] * sc[i]);
    }
    free(A);
    free(N);
    return t;
}

static const EqTables* tables_get(uint32_t sr)
{
    for (int i = 0; i < EQ_RATES; ++i) {
        EqTables* t = s_tables[i];
        if (t && t->sr == sr) return t;
    }
    EqTables* t = tables_build(sr);
    if (!t) return NULL;
    for (int i = 0; i < EQ_RATES; ++i) {
        EqTables* was = (EqTables*)InterlockedCompareExchangePointer((PVOID volatile*)&s_tables[i], t, NULL);
        if (!was) return t;
        if (was->sr == sr) { free(t); return was; }
    }
    free(t);   /* more rates than a session can have */
    return NULL;
}

void rata_eq_bank_prepare(uint32_t sr)
{
    if (sr) (void)tables_get(sr);
}

void rata_eq_bank_clear(RataEqBank* q)
{
    memset(q->re, 0, sizeof(q->re));
    memset(q->im, 0, sizeof(q->im));
    /* Nothing sounds: the latest curve applies at once */
    if (q->ramp) { memcpy(q->w0, q->w1, sizeof(q->w0)); q->ramp = 0u; }
}

static void weights_now(const RataEqBank* q, float* out)
{
    float a = q->ramp ? 1.0f - (float)q->ramp / (float)q->ramp_len : 1.0f;
    for (int i = 0; i < EQ_U; ++i) out[i] = q->w0[i] + a * (q->w1[i] - q->w0[i]);
}

const float* rata_eq_bank_freqs(uint32_t sr)
{
    for (int i = 0; i < EQ_RATES; ++i) {
        EqTables* t = s_tables[i];
        if (t && t->sr == sr) return t->hz;
    }
    return NULL;
}

/* Starts a crossfade from what sounds now to the weights w */
static void weights_set(RataEqBank* q, const float* w, uint32_t ramp)
{
    if (!q->active) {
        memset(q->w0, 0, sizeof(q->w0));
        q->w0[EQ_U - 1] = 1.0f;
        q->active = true;
    } else {
        float now[EQ_U];
        weights_now(q, now);
        memcpy(q->w0, now, sizeof(now));
    }
    memcpy(q->w1, w, sizeof(q->w1));
    q->ramp = q->ramp_len = ramp ? ramp : 1u;
}

void rata_eq_bank_target(RataEqBank* q, const float* db, uint32_t sr, uint32_t ramp)
{
    const EqTables* t = tables_get(sr);
    if (!t) return;
    float w[EQ_U], target[2 * EQ_K];
    for (int i = 0; i < EQ_K; ++i) {
        float part[8] = { 0 };
        for (int j = 0; j < EQ_K; j += 8) for (int l = 0; l < 8; ++l) part[l] += t->bode[i][j + l] * db[j + l];
        float ph = part[0] + part[1] + part[2] + part[3] + part[4] + part[5] + part[6] + part[7];
        float m = rata_db_to_lin(db[i]);
        target[i]        = m * cosf(ph);
        target[EQ_K + i] = m * sinf(ph);
    }
    for (int i = 0; i < EQ_U; ++i) {
        float part[8] = { 0 };
        for (int r = 0; r < 2 * EQ_K; r += 8) for (int l = 0; l < 8; ++l) part[l] += t->fit[i][r + l] * target[r + l];
        w[i] = part[0] + part[1] + part[2] + part[3] + part[4] + part[5] + part[6] + part[7];
    }
    if (q->sr != sr) {
        memcpy(q->pr, t->pr, sizeof(q->pr));
        memcpy(q->pi, t->pi, sizeof(q->pi));
        memset(q->re, 0, sizeof(q->re));
        memset(q->im, 0, sizeof(q->im));
        q->sr = sr;
        q->active = false;
    }
    q->have_curve = true;
    weights_set(q, w, ramp);
}

void rata_eq_bank_design(RataEqBank* q, const RataEqCurve* c, uint32_t sr)
{
    bool flat = true;
    if (c && c->enabled && sr > 0u && c->x_min > 0.0f && c->x_max > c->x_min) {
        for (int p = 0; p < c->num_pts && p < RATA_EQ_MAX_PTS; ++p) if (fabsf(c->pts[p].y_db) > 0.005f) flat = false;
    }
    if (flat) {
        if (!q->active || !q->have_curve) return;
        float w[EQ_U] = { 0 };
        w[EQ_U - 1] = 1.0f;
        q->have_curve = false;
        weights_set(q, w, q->sr / 100u);
        return;
    }
    /* Same curve as before: some other setting of the processor changed */
    if (q->active && q->have_curve && q->sr == sr && memcmp(c, &q->curve, sizeof(*c)) == 0) return;
    const EqTables* t = tables_get(sr);
    if (!t) return;

    float db[EQ_K], smp[EQ_K], lx = (float)(EQ_K - 1) / logf(c->x_max / c->x_min);
    rata_curve_sample(c, smp, EQ_K);
    for (int k = 0; k < EQ_K; ++k) {
        float x = logf(t->hz[k] / c->x_min) * lx;
        if (x <= 0.0f)                   db[k] = smp[0];
        else if (x >= (float)(EQ_K - 1)) db[k] = smp[EQ_K - 1];
        else { int i = (int)x; db[k] = smp[i] + (x - (float)i) * (smp[i + 1] - smp[i]); }
    }
    q->curve = *c;
    rata_eq_bank_target(q, db, sr, sr / 100u);
}
/* Ramp finished: the new weights are the weights, and a flat curve costs nothing again */
static void ramp_done(RataEqBank* q)
{
    memcpy(q->w0, q->w1, sizeof(q->w0));
    q->ramp = 0u;
    if (!q->have_curve) {
        q->active = false;
        memset(q->re, 0, sizeof(q->re));
        memset(q->im, 0, sizeof(q->im));
    }
}

#define LN 8    /* resonators per pass: independent lanes, two SIMD registers */
#define BLK 64

/* One channel, one group of LN resonators over n samples, adding to LN output lanes (summed at
   the end: adding across lanes per sample would cost more than the filters). The weights are
   applied to the new state, so the output has no extra delay. */
static void run_group(const float* restrict pr, const float* restrict pi, float* restrict re, float* restrict im,
                      const float* restrict w, const float* restrict x, float (*restrict acc)[LN], uint32_t n)
{
    float a[LN], b[LN], cr[LN], ci[LN], p[LN], q[LN];
    for (int l = 0; l < LN; ++l) { a[l] = re[l]; b[l] = im[l]; cr[l] = w[2 * l]; ci[l] = w[2 * l + 1]; p[l] = pr[l]; q[l] = pi[l]; }
    for (uint32_t f = 0; f < n; ++f) {
        float in = x[f], na[LN], nb[LN];
        for (int l = 0; l < LN; ++l) na[l] = p[l] * a[l] - q[l] * b[l] + in;
        for (int l = 0; l < LN; ++l) nb[l] = p[l] * b[l] + q[l] * a[l];
        for (int l = 0; l < LN; ++l) acc[f][l] += cr[l] * na[l] + ci[l] * nb[l];
        for (int l = 0; l < LN; ++l) a[l] = na[l];
        for (int l = 0; l < LN; ++l) b[l] = nb[l];
    }
    for (int l = 0; l < LN; ++l) { re[l] = a[l]; im[l] = b[l]; }
}

static void run_channel(const RataEqBank* q, float* re, float* im, const float* w, const float* x, float* y, uint32_t n)
{
    float acc[BLK][LN];
    memset(acc, 0, n * sizeof(acc[0]));
    for (int s = 0; s < RATA_EQ_RES; s += LN) run_group(q->pr + s, q->pi + s, re + s, im + s, w + 2 * s, x, acc, n);
    for (uint32_t f = 0; f < n; ++f) {
        float h[4];
        for (int l = 0; l < 4; ++l) h[l] = acc[f][l] + acc[f][l + 4];
        y[f] = w[EQ_U - 1] * x[f] + ((h[0] + h[1]) + (h[2] + h[3]));
    }
}

void rata_eq_bank_process(RataEqBank* q, float* lr, uint32_t step)
{
    if (!q->active) return;
    float x[BLK], y0[BLK], y1[BLK];
    while (step > 0u && q->active) {
        uint32_t n = step > BLK ? BLK : step;
        bool ramp = q->ramp > 0u;
        if (ramp && q->ramp < n) n = q->ramp;
        for (int c = 0; c < 2; ++c) {
            for (uint32_t f = 0; f < n; ++f) x[f] = lr[f * 2u + (uint32_t)c];
            if (ramp) {
                float re[RATA_EQ_RES], im[RATA_EQ_RES];
                memcpy(re, q->re[c], sizeof(re));
                memcpy(im, q->im[c], sizeof(im));
                run_channel(q, re, im, q->w1, x, y1, n);
            }
            run_channel(q, q->re[c], q->im[c], q->w0, x, y0, n);
            if (ramp) {
                float g = 1.0f / (float)q->ramp_len;
                for (uint32_t f = 0; f < n; ++f) {
                    float a = 1.0f - (float)(q->ramp - f) * g;
                    y0[f] += a * (y1[f] - y0[f]);
                }
            }
            for (uint32_t f = 0; f < n; ++f) lr[f * 2u + (uint32_t)c] = y0[f];
        }
        if (ramp) { q->ramp -= n; if (q->ramp == 0u) ramp_done(q); }
        lr += n * 2u;
        step -= n;
    }
    rata_eq_bank_flush(q);
}
/* One sample of one channel (for feedback loops). Channel 1 closes the frame: ramps advance there. */
float rata_eq_bank_tick(RataEqBank* q, int ch, float x)
{
    if (!q->active) return x;
    float y = q->w0[EQ_U - 1] * x, o[LN] = { 0 }, o1[LN] = { 0 };
    bool ramp = q->ramp > 0u;
    for (int s = 0; s < RATA_EQ_RES; s += LN) {
        float *re = q->re[ch] + s, *im = q->im[ch] + s, na[LN], nb[LN];
        const float *pr = q->pr + s, *pi = q->pi + s, *w = q->w0 + 2 * s;
        for (int l = 0; l < LN; ++l) na[l] = pr[l] * re[l] - pi[l] * im[l] + x;
        for (int l = 0; l < LN; ++l) nb[l] = pr[l] * im[l] + pi[l] * re[l];
        for (int l = 0; l < LN; ++l) o[l] += w[2 * l] * na[l] + w[2 * l + 1] * nb[l];
        if (ramp) {
            w = q->w1 + 2 * s;
            for (int l = 0; l < LN; ++l) o1[l] += w[2 * l] * na[l] + w[2 * l + 1] * nb[l];
        }
        for (int l = 0; l < LN; ++l) re[l] = na[l];
        for (int l = 0; l < LN; ++l) im[l] = nb[l];
    }
    for (int l = 0; l < LN; ++l) y += o[l];
    if (ramp) {
        float y1 = q->w1[EQ_U - 1] * x;
        for (int l = 0; l < LN; ++l) y1 += o1[l];
        y += (1.0f - (float)q->ramp / (float)q->ramp_len) * (y1 - y);
        if (ch == 1 && --q->ramp == 0u) ramp_done(q);
    }
    return y;
}
void rata_eq_bank_flush(RataEqBank* q)
{
    for (int c = 0; c < 2; ++c) {
        for (int s = 0; s < RATA_EQ_RES; ++s) {
            q->re[c][s] = rata_flush(q->re[c][s]);
            q->im[c][s] = rata_flush(q->im[c][s]);
        }
    }
}

double rata_eq_bank_mag_db(const RataEqBank* q, double f, double sr)
{
    if (!q->active) return 0.0;
    double w = 2.0 * M_PI * f / sr, r = (double)q->w1[EQ_U - 1], i = 0.0;
    for (int s = 0; s < RATA_EQ_RES; ++s) {
        double re[2], im[2];
        res_resp((double)q->pr[s], (double)q->pi[s], w, re, im);
        r += (double)q->w1[2 * s] * re[0] + (double)q->w1[2 * s + 1] * re[1];
        i += (double)q->w1[2 * s] * im[0] + (double)q->w1[2 * s + 1] * im[1];
    }
    return 10.0 * log10(r * r + i * i + 1e-30);
}
