#include "rata_fxdsp.h"
#include "rata_lanes.h"
#include "../rata_eq.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------
   Biquads (RBJ cookbook designs, normalised by a0)
   --------------------------------------------------------------------------------------------- */

void rata_bq_identity(RataBq* q)
{
    q->b0 = 1.0f; q->b1 = q->b2 = q->a1 = q->a2 = 0.0f;
}

void rata_bq_clear(RataBq* q)
{
    q->s1[0] = q->s1[1] = q->s2[0] = q->s2[1] = 0.0f;
}

void rata_bq_flush(RataBq* q)
{
    for (int c = 0; c < 2; ++c) {
        q->s1[c] = rata_flush(q->s1[c]);
        q->s2[c] = rata_flush(q->s2[c]);
    }
}

bool rata_bq_is_identity(const RataBq* q)
{
    return q->b0 == 1.0f && q->b1 == 0.0f && q->b2 == 0.0f && q->a1 == 0.0f && q->a2 == 0.0f;
}

static void bq_set(RataBq* q, double b0, double b1, double b2, double a0, double a1, double a2)
{
    q->b0 = (float)(b0 / a0); q->b1 = (float)(b1 / a0); q->b2 = (float)(b2 / a0);
    q->a1 = (float)(a1 / a0); q->a2 = (float)(a2 / a0);
}

static double clamp_w0(double f, double sr)
{
    double w0 = 2.0 * M_PI * f / sr;
    if (w0 < 1e-5) w0 = 1e-5;
    if (w0 > M_PI * 0.995) w0 = M_PI * 0.995;
    return w0;
}

void rata_bq_lp(RataBq* q, double f, double Q, double sr)
{
    double w0 = clamp_w0(f, sr), cw = cos(w0), al = sin(w0) / (2.0 * Q);
    bq_set(q, (1.0 - cw) * 0.5, 1.0 - cw, (1.0 - cw) * 0.5, 1.0 + al, -2.0 * cw, 1.0 - al);
}

void rata_bq_hp(RataBq* q, double f, double Q, double sr)
{
    double w0 = clamp_w0(f, sr), cw = cos(w0), al = sin(w0) / (2.0 * Q);
    bq_set(q, (1.0 + cw) * 0.5, -(1.0 + cw), (1.0 + cw) * 0.5, 1.0 + al, -2.0 * cw, 1.0 - al);
}

void rata_bq_peak(RataBq* q, double f, double Q, double db, double sr)
{
    if (fabs(db) < 1e-4) { rata_bq_identity(q); return; }
    double A = pow(10.0, db / 40.0), w0 = clamp_w0(f, sr), cw = cos(w0), al = sin(w0) / (2.0 * Q);
    bq_set(q, 1.0 + al * A, -2.0 * cw, 1.0 - al * A, 1.0 + al / A, -2.0 * cw, 1.0 - al / A);
}

void rata_bq_lowshelf(RataBq* q, double f, double Q, double db, double sr)
{
    if (fabs(db) < 1e-4) { rata_bq_identity(q); return; }
    double A = pow(10.0, db / 40.0), w0 = clamp_w0(f, sr), cw = cos(w0), al = sin(w0) / (2.0 * Q);
    double sA = 2.0 * sqrt(A) * al;
    bq_set(q, A * ((A + 1.0) - (A - 1.0) * cw + sA), 2.0 * A * ((A - 1.0) - (A + 1.0) * cw),
              A * ((A + 1.0) - (A - 1.0) * cw - sA), (A + 1.0) + (A - 1.0) * cw + sA,
              -2.0 * ((A - 1.0) + (A + 1.0) * cw), (A + 1.0) + (A - 1.0) * cw - sA);
}

void rata_bq_highshelf(RataBq* q, double f, double Q, double db, double sr)
{
    if (fabs(db) < 1e-4) { rata_bq_identity(q); return; }
    double A = pow(10.0, db / 40.0), w0 = clamp_w0(f, sr), cw = cos(w0), al = sin(w0) / (2.0 * Q);
    double sA = 2.0 * sqrt(A) * al;
    bq_set(q, A * ((A + 1.0) + (A - 1.0) * cw + sA), -2.0 * A * ((A - 1.0) + (A + 1.0) * cw),
              A * ((A + 1.0) + (A - 1.0) * cw - sA), (A + 1.0) - (A - 1.0) * cw + sA,
              2.0 * ((A - 1.0) - (A + 1.0) * cw), (A + 1.0) - (A - 1.0) * cw - sA);
}

void rata_bq_analog1(RataBq* q, double B1, double B0, double A1, double A0, double fw, double sr)
{
    double w = 2.0 * M_PI * fw;
    double wmax = M_PI * sr * 0.98;
    if (w > wmax) w = wmax;
    if (w < 1e-3) w = 1e-3;
    double K = w / tan(w / (2.0 * sr));
    double b0 = B1 * K + B0, b1 = B0 - B1 * K;
    double a0 = A1 * K + A0, a1 = A0 - A1 * K;
    q->b0 = (float)(b0 / a0); q->b1 = (float)(b1 / a0); q->b2 = 0.0f;
    q->a1 = (float)(a1 / a0); q->a2 = 0.0f;
}

void rata_bq_lp1(RataBq* q, double f, double sr)
{
    double w = 2.0 * M_PI * f;
    rata_bq_analog1(q, 0.0, w, 1.0, w, f, sr);
}

void rata_bq_hp1(RataBq* q, double f, double sr)
{
    double w = 2.0 * M_PI * f;
    rata_bq_analog1(q, 1.0, 0.0, 1.0, w, f, sr);
}

void rata_bq_run(RataBq* q, float* lr, uint32_t frames)
{
    if (rata_bq_is_identity(q)) return;
    float b0 = q->b0, b1 = q->b1, b2 = q->b2, a1 = q->a1, a2 = q->a2;
    float s1l = q->s1[0], s2l = q->s2[0], s1r = q->s1[1], s2r = q->s2[1];
    for (uint32_t f = 0; f < frames; ++f) {
        float xl = lr[f * 2u], xr = lr[f * 2u + 1u];
        float yl = b0 * xl + s1l;
        s1l = b1 * xl - a1 * yl + s2l;
        s2l = b2 * xl - a2 * yl;
        float yr = b0 * xr + s1r;
        s1r = b1 * xr - a1 * yr + s2r;
        s2r = b2 * xr - a2 * yr;
        lr[f * 2u] = yl; lr[f * 2u + 1u] = yr;
    }
    q->s1[0] = rata_flush(s1l); q->s2[0] = rata_flush(s2l);
    q->s1[1] = rata_flush(s1r); q->s2[1] = rata_flush(s2r);
}

double rata_bq_mag_db(const RataBq* q, double f, double sr)
{
    double w = 2.0 * M_PI * f / sr;
    double c1 = cos(w), s1 = sin(w), c2 = cos(2.0 * w), s2 = sin(2.0 * w);
    double nr = q->b0 + q->b1 * c1 + q->b2 * c2, ni = -(q->b1 * s1 + q->b2 * s2);
    double dr = 1.0 + q->a1 * c1 + q->a2 * c2,   di = -(q->a1 * s1 + q->a2 * s2);
    double n2 = nr * nr + ni * ni, d2 = dr * dr + di * di;
    if (d2 < 1e-30) d2 = 1e-30;
    if (n2 < 1e-30) n2 = 1e-30;
    return 10.0 * log10(n2 / d2);
}

/* ---------------------------------------------------------------------------------------------
   Half-band polyphase IIR filters: two parallel chains of first-order allpass sections in z^-2
   (elliptic design of the coefficients). A 2x stage costs one multiply per coefficient per
   sample and its group delay is a couple of samples, so the oversampling adds almost no
   latency.
   --------------------------------------------------------------------------------------------- */

static double hb_acc_num(double q, int order, int c)
{
    double acc = 0.0, term;
    int i = 0, j = 1;
    do {
        term = pow(q, (double)(i * (i + 1))) * sin((double)((i * 2 + 1) * c) * M_PI / (double)order) * (double)j;
        acc += term;
        j = -j;
        ++i;
    } while (fabs(term) > 1e-100 && i < 200);
    return acc;
}

static double hb_acc_den(double q, int order, int c)
{
    double acc = 0.0, term;
    int i = 1, j = -1;
    do {
        term = pow(q, (double)(i * i)) * cos((double)(i * 2 * c) * M_PI / (double)order) * (double)j;
        acc += term;
        j = -j;
        ++i;
    } while (fabs(term) > 1e-100 && i < 200);
    return acc;
}

/* tbw: transition band relative to the oversampled rate (passband ends at 0.25 - tbw) */
static int hb_design(double tbw, double atten_db, float* coefs, int max_coefs)
{
    double k = tan((1.0 - 2.0 * tbw) * M_PI / 4.0);
    k *= k;
    double kksqrt = pow(1.0 - k * k, 0.25);
    double e  = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
    double e2 = e * e, e4 = e2 * e2;
    double q  = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));

    double ap = pow(10.0, -atten_db / 10.0);
    double a  = ap / (1.0 - ap);
    int order = (int)ceil(log(a * a / 16.0) / log(q));
    if ((order & 1) == 0) ++order;
    if (order < 3) order = 3;
    int n = (order - 1) / 2;
    if (n > max_coefs) n = max_coefs;
    order = n * 2 + 1;

    for (int idx = 0; idx < n; ++idx) {
        int c = idx + 1;
        double num  = hb_acc_num(q, order, c) * pow(q, 0.25);
        double den  = hb_acc_den(q, order, c) + 0.5;
        double ww   = num / den;
        double wwsq = ww * ww;
        double x    = sqrt((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
        coefs[idx]  = (float)((1.0 - x) / (1.0 + x));
    }
    return n;
}

/* Transition bands of the cascade: the first stage keeps 0..0.46 of the base rate, the later
   ones only need to reject the images of that band, so they get much cheaper. */
static const double kStageTbw[RATA_OS_MAX_STAGES] = { 0.0200, 0.1350, 0.1925, 0.2212 };

int rata_os_stage_coefs(int stage)
{
    float c[RATA_HB_MAX_COEF];
    return hb_design(kStageTbw[stage], 110.0, c, RATA_HB_MAX_COEF);
}

static inline void hb_up(const RataHbStage* s, float* x, float* y, float in, float* o0, float* o1)
{
    float even = in, odd = in;
    int n = s->nc;
    for (int i = 0; i < n; i += 2) {
        float t = even;
        even = (even - y[i]) * s->c[i] + x[i];
        x[i] = t; y[i] = even;
        if (i + 1 < n) {
            float u = odd;
            odd = (odd - y[i + 1]) * s->c[i + 1] + x[i + 1];
            x[i + 1] = u; y[i + 1] = odd;
        }
    }
    *o0 = even;
    *o1 = odd;
}

static inline float hb_down(const RataHbStage* s, float* x, float* y, float in0, float in1)
{
    float even = in1, odd = in0;
    int n = s->nc;
    for (int i = 0; i < n; i += 2) {
        float t = even;
        even = (even - y[i]) * s->c[i] + x[i];
        x[i] = t; y[i] = even;
        if (i + 1 < n) {
            float u = odd;
            odd = (odd - y[i + 1]) * s->c[i + 1] + x[i + 1];
            x[i + 1] = u; y[i + 1] = odd;
        }
    }
    return 0.5f * (even + odd);
}

void rata_os_clear(RataOs* os)
{
    for (int s = 0; s < RATA_OS_MAX_STAGES; ++s) {
        memset(os->st[s].ux, 0, sizeof(os->st[s].ux));
        memset(os->st[s].uy, 0, sizeof(os->st[s].uy));
        memset(os->st[s].dx, 0, sizeof(os->st[s].dx));
        memset(os->st[s].dy, 0, sizeof(os->st[s].dy));
    }
}

void rata_os_setup(RataOs* os, int stages)
{
    if (stages < 0) stages = 0;
    if (stages > RATA_OS_MAX_STAGES) stages = RATA_OS_MAX_STAGES;
    os->stages = stages;
    for (int s = 0; s < RATA_OS_MAX_STAGES; ++s) {
        os->st[s].nc = hb_design(kStageTbw[s], 110.0, os->st[s].c, RATA_HB_MAX_COEF);
    }
    rata_os_clear(os);

    /* Latency at low frequencies, measured on the real cascade: centre of mass of the
       up/down impulse response (used to line up the dry signal for Mix) */
    os->latency = 0;
    if (stages > 0) {
        double num = 0.0, den = 0.0;
        float  probe[2], outp[2];
        float* save0 = os->tmp[0];
        float* save1 = os->tmp[1];
        if (save0 && save1) {
            for (int n = 0; n < 256; ++n) {
                probe[0] = probe[1] = (n == 0) ? 1.0f : 0.0f;
                float* up = rata_os_up(os, probe, 1u);
                rata_os_down(os, up, outp, 1u);
                double v = (double)outp[0];
                num += (double)n * v;
                den += v;
            }
            if (fabs(den) > 1e-9) os->latency = (int)lround(num / den);
            if (os->latency < 0) os->latency = 0;
            rata_os_clear(os);
        }
    }
}

float* rata_os_up(RataOs* os, const float* lr, uint32_t frames)
{
    if (os->stages == 0) {
        memcpy(os->tmp[0], lr, (size_t)frames * 2u * sizeof(float));
        return os->tmp[0];
    }
    const float* src = lr;
    uint32_t n = frames;
    int cur = 0;
    for (int s = 0; s < os->stages; ++s) {
        RataHbStage* st = &os->st[s];
        float* dst = os->tmp[cur];
        for (uint32_t i = 0; i < n; ++i) {
            float a0, a1, b0, b1;
            hb_up(st, st->ux[0], st->uy[0], src[i * 2u], &a0, &a1);
            hb_up(st, st->ux[1], st->uy[1], src[i * 2u + 1u], &b0, &b1);
            dst[i * 4u]      = a0;
            dst[i * 4u + 1u] = b0;
            dst[i * 4u + 2u] = a1;
            dst[i * 4u + 3u] = b1;
        }
        src = dst;
        n <<= 1;
        cur ^= 1;
    }
    return (float*)src;
}

void rata_os_down(RataOs* os, const float* os_lr, float* lr, uint32_t frames)
{
    if (os->stages == 0) {
        if (os_lr != lr) memcpy(lr, os_lr, (size_t)frames * 2u * sizeof(float));
        return;
    }
    uint32_t n = frames << os->stages;
    const float* src = os_lr;
    /* Write each stage into the scratch buffer the source is not in */
    for (int s = os->stages - 1; s >= 0; --s) {
        RataHbStage* st = &os->st[s];
        uint32_t half = n >> 1;
        float* dst = (s == 0) ? lr : ((src == os->tmp[0]) ? os->tmp[1] : os->tmp[0]);
        for (uint32_t i = 0; i < half; ++i) {
            float l = hb_down(st, st->dx[0], st->dy[0], src[i * 4u],      src[i * 4u + 2u]);
            float r = hb_down(st, st->dx[1], st->dy[1], src[i * 4u + 1u], src[i * 4u + 3u]);
            dst[i * 2u]      = l;
            dst[i * 2u + 1u] = r;
        }
        src = dst;
        n = half;
    }
}

/* ---------------------------------------------------------------------------------------------
   LUT waveshaper. f is linearly interpolated; F is its exact antiderivative (piecewise
   quadratic), so ADAA sees one consistent function. Outside the table: flat continuation
   (clamped mode) or wrap (periodic, zero-mean functions).
   --------------------------------------------------------------------------------------------- */

void rata_shape_finish(RataShape* sh)
{
    double h = 1.0 / (double)sh->scale;
    if (sh->periodic) {
        double mean = 0.0;
        for (int i = 0; i < RATA_SHAPE_N; ++i) mean += 0.5 * ((double)sh->f[i] + (double)sh->f[i + 1]);
        mean /= (double)RATA_SHAPE_N;
        for (int i = 0; i <= RATA_SHAPE_N; ++i) sh->f[i] = (float)((double)sh->f[i] - mean);
    }
    sh->F[0] = 0.0;
    for (int i = 0; i < RATA_SHAPE_N; ++i) {
        sh->F[i + 1] = sh->F[i] + 0.5 * h * ((double)sh->f[i] + (double)sh->f[i + 1]);
    }
    /* Centre F so its values stay small (better ADAA precision) */
    double mid = sh->F[RATA_SHAPE_N / 2];
    for (int i = 0; i <= RATA_SHAPE_N; ++i) sh->F[i] -= mid;
}

void rata_shape_build(RataShape* sh, RataShapeFn fn, const void* ctx, float range, bool periodic)
{
    sh->range    = range;
    sh->scale    = (float)RATA_SHAPE_N / (2.0f * range);
    sh->periodic = periodic;
    for (int i = 0; i <= RATA_SHAPE_N; ++i) {
        double x = -(double)range + (double)i / (double)sh->scale;
        double y = fn(x, ctx);
        if (!isfinite(y)) y = 0.0;
        sh->f[i] = (float)y;
    }
    rata_shape_finish(sh);
}

float rata_shape_f(const RataShape* sh, float x)
{
    float R = sh->range;
    if (sh->periodic) {
        float p = 2.0f * R;
        x -= p * floorf((x + R) / p);
    } else {
        if (x <= -R) return sh->f[0];
        if (x >= R)  return sh->f[RATA_SHAPE_N];
    }
    float u = (x + R) * sh->scale;
    int   i = (int)u;
    if (i < 0) i = 0;
    if (i >= RATA_SHAPE_N) i = RATA_SHAPE_N - 1;
    float t = u - (float)i;
    return sh->f[i] + t * (sh->f[i + 1] - sh->f[i]);
}

double rata_shape_F(const RataShape* sh, double x)
{
    double R = (double)sh->range;
    if (sh->periodic) {
        double p = 2.0 * R;
        x -= p * floor((x + R) / p);
    } else {
        if (x <= -R) return sh->F[0] + (double)sh->f[0] * (x + R);
        if (x >= R)  return sh->F[RATA_SHAPE_N] + (double)sh->f[RATA_SHAPE_N] * (x - R);
    }
    double u = (x + R) * (double)sh->scale;
    int    i = (int)u;
    if (i < 0) i = 0;
    if (i >= RATA_SHAPE_N) i = RATA_SHAPE_N - 1;
    double t  = u - (double)i;
    double h  = 1.0 / (double)sh->scale;
    double f0 = (double)sh->f[i], f1 = (double)sh->f[i + 1];
    return sh->F[i] + h * t * (f0 + 0.5 * (f1 - f0) * t);
}

/* ---------------------------------------------------------------------------------------------
   Curves: the same monotone-limited Hermite spline as rata_eq_eval, with the tangents computed
   once for the whole sweep.
   --------------------------------------------------------------------------------------------- */

void rata_curve_sample(const RataEqCurve* c, float* out, int n)
{
    if (n <= 0) return;
    int np = c ? c->num_pts : 0;
    if (np > RATA_EQ_MAX_PTS) np = RATA_EQ_MAX_PTS;
    if (np < 2) {
        for (int i = 0; i < n; ++i) out[i] = 0.0f;
        return;
    }
    const RataEqPoint* p = c->pts;
    float m[RATA_EQ_MAX_PTS], d[RATA_EQ_MAX_PTS];
    for (int i = 0; i < np - 1; ++i) {
        float dx = p[i + 1].x_norm - p[i].x_norm;
        m[i] = (dx > 1e-6f) ? (p[i + 1].y_db - p[i].y_db) / dx : 0.0f;
    }
    d[0] = m[0];
    d[np - 1] = m[np - 2];
    for (int i = 1; i < np - 1; ++i) {
        float dxp = p[i].x_norm - p[i - 1].x_norm;
        float dxn = p[i + 1].x_norm - p[i].x_norm;
        float den = dxp + dxn;
        float cat = (den > 1e-6f) ? (p[i + 1].y_db - p[i - 1].y_db) / den : 0.0f;
        float wtd = (den > 1e-6f) ? (m[i - 1] * dxn + m[i] * dxp) / den : 0.0f;
        if (m[i - 1] * m[i] <= 0.0f) {
            d[i] = 0.25f * cat;
        } else {
            d[i] = 0.5f * (cat + wtd);
            float mn = fabsf(m[i - 1]) < fabsf(m[i]) ? fabsf(m[i - 1]) : fabsf(m[i]);
            float mx = 3.0f * mn;
            if (fabsf(d[i]) > mx) d[i] = (d[i] >= 0.0f) ? mx : -mx;
        }
    }
    int seg = 0;
    for (int i = 0; i < n; ++i) {
        float x = (n > 1) ? (float)i / (float)(n - 1) : 0.0f;
        if (x <= p[0].x_norm)      { out[i] = p[0].y_db; continue; }
        if (x >= p[np - 1].x_norm) { out[i] = p[np - 1].y_db; continue; }
        while (seg < np - 2 && x > p[seg + 1].x_norm) ++seg;
        float dx = p[seg + 1].x_norm - p[seg].x_norm;
        if (dx < 1e-6f) { out[i] = p[seg].y_db; continue; }
        float u = (x - p[seg].x_norm) / dx, u2 = u * u, u3 = u2 * u;
        out[i] = (2.0f * u3 - 3.0f * u2 + 1.0f) * p[seg].y_db + (u3 - 2.0f * u2 + u) * dx * d[seg]
               + (-2.0f * u3 + 3.0f * u2) * p[seg + 1].y_db + (u3 - u2) * dx * d[seg + 1];
    }
}

/* ---------------------------------------------------------------------------------------------
   Delay lines
   --------------------------------------------------------------------------------------------- */

bool rata_dl_alloc(RataDl* d, uint32_t min_len)
{
    uint32_t len = 16u;
    while (len < min_len + 4u && len < (1u << 26)) len <<= 1;
    d->buf  = (float*)calloc(len, sizeof(float));
    d->mask = len - 1u;
    d->w    = 0u;
    return d->buf != NULL;
}

void rata_dl_free(RataDl* d)
{
    free(d->buf);
    d->buf = NULL;
}

void rata_dl_clear(RataDl* d)
{
    if (d->buf) memset(d->buf, 0, ((size_t)d->mask + 1u) * sizeof(float));
    d->w = 0u;
}

#if defined(__GNUC__) && defined(__x86_64__)
bool rata_lanes_avx2(void)
{
    static int have = -1;                    /* the same from every thread */
    if (have < 0) have = __builtin_cpu_supports("avx2") ? 1 : 0;
    return have == 1;
}
#endif
