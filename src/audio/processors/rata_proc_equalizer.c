/* EQ (table-driven): a drawn curve plus RATA_EQ_NB parametric bands in series, no latency.

   filters  : each band is one or more second-order sections designed from its analog prototype.
              First by matching: the poles come from the analog poles (z = e^sT), the zeros from
              the analog magnitude at DC, at Nyquist and at the band's frequency. Then one least
              squares step moves the five coefficients together so the magnitude follows the
              analog one over everything audible. Bells and shelves near the top keep their
              analog shape instead of being squeezed against Nyquist, with no oversampling.
   channels : a band can work on the stereo signal or only on mid, side, left or right
   dynamics : the detector is the band's own region (band-pass, low-pass or high-pass); its level
              against the threshold moves the gain, up to Range, with attack and release. The
              two channels share one detector, so the stereo image never moves.
   changes  : frequency, gain and Q glide (20 ms); a change of type, slope or channels fades the
              band out, switches and fades back in (5 ms each way). */

#include "rata_fx_family.h"
#include "rata_lanes.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define EQ_CTL    16     /* samples between coefficient updates */
#define EQ_SECT   8

typedef struct Sect {
    double b0, b1, b2, a1, a2;
    double s1[2], s2[2];
} Sect;

typedef struct Band {
    int    type, slope, chan;    /* what the sections are built for */
    int    n;                    /* sections */
    Sect   s[EQ_SECT];
    Sect   det;                  /* the region the band works on */
    double lf, g, lq;            /* gliding ln frequency, gain (dB), ln Q */
    double dsg_lf, dsg_g, dsg_lq;  /* what the coefficients were designed for */
    bool   glide_init;
    float  fade;                 /* 0 = bypassed, 1 = in */
    float  lvl;                  /* detector peak follower */
    float  dyn;                  /* smoothed dynamic gain, dB */
} Band;

typedef struct Equ {
    double     sr;
    RataEqBank drawn;
    Band       b[RATA_EQ_NB];
    float      s_out, s_mix, s_listen;
    bool       s_init;
    bool       settled;          /* nothing on its way to a new value, no dynamics, all bands stereo: plain filters until the settings change */
    float      tmp[RATA_PROC_MAX_STEP * 2u];
    float      lis[RATA_PROC_MAX_STEP * 2u];
    volatile float m_gain[RATA_EQ_NB];
} Equ;

/* ---- Filter design -------------------------------------------------------------------------- */

typedef struct Analog { double n2, n1, n0, d2, d1, d0; } Analog;   /* s = j f / f0 */

static double analog_mag2(const Analog* p, double x)   /* x = f / f0 */
{
    double x2 = x * x;
    double nr = p->n0 - p->n2 * x2, ni = p->n1 * x;
    double dr = p->d0 - p->d2 * x2, di = p->d1 * x;
    return (nr * nr + ni * ni) / (dr * dr + di * di + 1e-300);
}

/* w0: 2 pi f0 / sr. hp: double zero at DC; notch: zeros on the unit circle at w0 */
static void match_section(Sect* q, const Analog* p, double w0, bool hp, bool notch)
{
    double a1, a2;
    if (p->d2 > 0.0) {
        double wn = w0 * sqrt(p->d0 / p->d2), z = p->d1 / (2.0 * sqrt(p->d0 * p->d2));
        double e = exp(-z * wn);
        if (z <= 1.0) a1 = -2.0 * e * cos(sqrt(1.0 - z * z) * wn);
        else {
            double s = sqrt(z * z - 1.0) * wn;
            a1 = -(exp(-z * wn + s) + exp(-z * wn - s));
        }
        a2 = e * e;
    } else {
        a1 = -exp(-w0 * p->d0 / p->d1);
        a2 = 0.0;
    }
    double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2), A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2), A2 = -4.0 * a2;
    /* The third point: the band's frequency, or as high as it can be told from Nyquist */
    double wc = w0 < 0.9 * M_PI ? w0 : 0.9 * M_PI;
    double f1 = sin(wc * 0.5), f0;
    f1 *= f1;
    f0 = 1.0 - f1;
    double f2 = 4.0 * f0 * f1;
    double num_c = analog_mag2(p, wc / w0) * (A0 * f0 + A1 * f1 + A2 * f2);
    double b0, b1, b2;
    if (notch) {
        double c = cos(w0 < M_PI ? w0 : M_PI), k = 2.0 - 2.0 * c;
        double g = (k > 1e-12) ? sqrt(A0) / k : 1.0;
        b0 = g; b1 = -2.0 * c * g; b2 = g;
    } else if (hp && p->d2 > 0.0) {
        b0 = sqrt(num_c) / (4.0 * f1);
        b1 = -2.0 * b0;
        b2 = b0;
    } else if (hp) {
        b0 = sqrt(num_c / (4.0 * f1));
        b1 = -b0;
        b2 = 0.0;
    } else {
        double B0 = analog_mag2(p, 0.0) * A0, B1 = analog_mag2(p, M_PI / w0) * A1;
        double B2 = (num_c - B0 * f0 - B1 * f1) / f2;
        double r0 = sqrt(B0), r1 = sqrt(B1);
        double W = 0.5 * (r0 + r1), disc = W * W + B2;
        if (disc < 0.0) disc = 0.0;
        b0 = 0.5 * (W + sqrt(disc));
        b1 = 0.5 * (r0 - r1);
        b2 = (b0 > 1e-12) ? -B2 / (4.0 * b0) : 0.0;
        if (p->d2 == 0.0) {   /* first order: match DC and Nyquist only */
            b0 = 0.5 * (r0 + r1);
            b2 = 0.0;
        }
    }
    q->b0 = b0; q->b1 = b1; q->b2 = b2; q->a1 = a1; q->a2 = a2;
}

/* Coefficients of a polynomial from its squared magnitude, written over f = sin^2(w/2) as
   P0 (1 - f) + P1 f + P2 4 f (1 - f), with its roots inside the unit circle. A numerator that
   comes out slightly negative is moved to the nearest one that exists; a denominator is refused. */
static bool factor_mag2(double P0, double P1, double P2, bool num, double c[3])
{
    if (num) { if (P0 < 0.0) P0 = 0.0; if (P1 < 0.0) P1 = 0.0; }
    if (!(P0 >= 0.0) || !(P1 >= 0.0)) return false;
    double r0 = sqrt(P0), r1 = sqrt(P1), W = 0.5 * (r0 + r1), d = W * W + P2;
    if (num && d < 0.0) d = 0.0;
    if (!(d >= 0.0)) return false;
    c[0] = 0.5 * (W + sqrt(d));
    if (!(c[0] > 1e-12)) return false;
    c[1] = 0.5 * (r0 - r1);
    c[2] = -P2 / (4.0 * c[0]);
    if (num && c[2] > c[0]) c[2] = c[0];
    return true;
}

/* a x = b for a symmetric positive a (k x k, b in column k); scaled first, so a band three
   octaves above DC is as well conditioned as one near the top */
static bool solve_normal(double a[5][6], int k, double* x)
{
    double sc[5];
    for (int i = 0; i < k; ++i) {
        if (!(a[i][i] > 1e-300)) return false;
        sc[i] = 1.0 / sqrt(a[i][i]);
    }
    for (int i = 0; i < k; ++i) {
        for (int j = i; j < k; ++j) { a[i][j] *= sc[i] * sc[j]; a[j][i] = a[i][j]; }
        a[i][5] *= sc[i];
        a[i][i] += 1e-13;
    }
    for (int i = 0; i < k; ++i) {
        if (!(a[i][i] > 1e-300)) return false;
        for (int r = i + 1; r < k; ++r) {
            double m = a[r][i] / a[i][i];
            for (int j = i; j < k; ++j) a[r][j] -= m * a[i][j];
            a[r][5] -= m * a[i][5];
        }
    }
    for (int i = k - 1; i >= 0; --i) {
        double s = a[i][5];
        for (int j = i + 1; j < k; ++j) s -= a[i][j] * x[j];
        x[i] = s / a[i][i];
    }
    for (int i = 0; i < k; ++i) x[i] *= sc[i];
    return true;
}

#define FIT_N 24

/* Largest ratio between the section's squared magnitude and the wanted one, either way */
static double fit_error(const Sect* q, const double* f, const double* m)
{
    double n0 = q->b0 + q->b1 + q->b2, n1 = q->b0 - q->b1 + q->b2, d0 = 1.0 + q->a1 + q->a2, d1 = 1.0 - q->a1 + q->a2;
    double worst = 1.0;
    n0 *= n0; n1 *= n1; d0 *= d0; d1 *= d1;
    for (int k = 0; k < FIT_N; ++k) {
        double h = 1.0 - f[k], g = 4.0 * f[k] * h;
        double r = (n0 * h + n1 * f[k] - 4.0 * q->b0 * q->b2 * g) / ((d0 * h + d1 * f[k] - 4.0 * q->a2 * g) * m[k]);
        if (!(r > 1e-9)) r = 1e-9;
        if (r < 1.0) r = 1.0 / r;
        if (r > worst) worst = r;
    }
    return worst;
}

/* Move a matched section towards the analog magnitude up to 20 kHz; kept only if it is closer.
   notch: the zeros stay where they are and only the poles and the level move. */
static void fit_section(Sect* q, const Analog* p, double w0, double sr, bool notch)
{
    double wt = 2.0 * M_PI * 20000.0 / sr, f[FIT_N], m[FIT_N];
    if (wt > 0.92 * M_PI) wt = 0.92 * M_PI;
    /* Points: spread over the octaves, and five around each of the two resonances */
    double fr[2] = { w0, w0 }, qr[2] = { 0.7, 0.7 };
    if (p->d2 > 0.0)                                 { fr[0] = w0 * sqrt(p->d0 / p->d2); qr[0] = sqrt(p->d0 * p->d2) / p->d1; }
    else                                             fr[0] = w0 * p->d0 / p->d1;
    if (p->n2 > 0.0 && p->n0 > 0.0)                  { fr[1] = w0 * sqrt(p->n0 / p->n2); if (p->n1 > 0.0) qr[1] = sqrt(p->n0 * p->n2) / p->n1; }
    double lo = 0.1 * (fr[0] < fr[1] ? fr[0] : fr[1]);
    if (lo > 0.05 * wt) lo = 0.05 * wt;
    double step = pow(wt / lo, 1.0 / 13.0), w = lo;
    int n = 0;
    for (int i = 0; i < 14; ++i, w *= step) f[n++] = w;
    for (int r = 0; r < 2; ++r) {
        double bw = 0.35 / (qr[r] > 0.7 ? qr[r] : 0.7);
        for (int i = -2; i <= 2; ++i) {
            double v = fr[r] * (1.0 + i * bw);
            f[n++] = (v > wt) ? wt * (1.0 - 0.06 * (i + 3) - 0.03 * r) : v;
        }
    }
    for (int k = 0; k < FIT_N; ++k) {
        m[k] = analog_mag2(p, f[k] / w0);
        if (m[k] < 1e-6) m[k] = 1e-6;
        double s = sin(0.5 * f[k]);
        f[k] = s * s;
    }

    double a[5][6] = { { 0.0 } }, x[5], nb[3], na[3];
    Sect   c = *q;
    if (notch) {
        double n0 = q->b0 + q->b1 + q->b2, n1 = q->b0 - q->b1 + q->b2;
        for (int k = 0; k < FIT_N; ++k) {
            double h = 1.0 - f[k], g = 4.0 * f[k] * h;
            double num = n0 * n0 * h + n1 * n1 * f[k] - 4.0 * q->b0 * q->b2 * g;
            if (m[k] < 1e-3 || !(num > 0.0)) continue;
            double iw = m[k] / num, r[3] = { h * iw, f[k] * iw, g * iw };
            for (int i = 0; i < 3; ++i) { for (int j = i; j < 3; ++j) a[i][j] += r[i] * r[j]; a[i][5] += r[i]; }
        }
        if (!solve_normal(a, 3, x) || !factor_mag2(x[0], x[1], x[2], false, na)) return;
        nb[0] = q->b0; nb[1] = q->b1; nb[2] = q->b2;
    } else {
        double d0 = 1.0 + q->a1 + q->a2, d1 = 1.0 - q->a1 + q->a2;
        d0 *= d0; d1 *= d1;
        for (int k = 0; k < FIT_N; ++k) {
            double h = 1.0 - f[k], g = 4.0 * f[k] * h, iw = 1.0 / (m[k] * (d0 * h + d1 * f[k] - 4.0 * q->a2 * g)), mw = m[k] * iw;
            double r[6] = { h * iw, f[k] * iw, g * iw, -f[k] * mw, -g * mw, d0 * h * mw };
            for (int i = 0; i < 5; ++i) for (int j = i; j < 6; ++j) a[i][j] += r[i] * r[j];
        }
        if (!solve_normal(a, 5, x) || !factor_mag2(x[0], x[1], x[2], true, nb) || !factor_mag2(d0, x[3], x[4], false, na)) return;
    }
    double g = 1.0 / na[0];
    c.b0 = nb[0] * g; c.b1 = nb[1] * g; c.b2 = nb[2] * g;
    c.a1 = na[1] * g; c.a2 = na[2] * g;
    if (!(fabs(c.a2) < 0.99999) || !(fabs(c.a1) < 1.0 + c.a2)) return;
    if (notch || fit_error(&c, f, m) < fit_error(q, f, m)) *q = c;
}

/* A full section: matched (through its inverse when that one has the lower poles, which are the
   ones the sampling can place), then fitted. Far below Nyquist the match alone is exact. */
static void make_section(Sect* q, const Analog* p, double w0, double sr)
{
    double fp = (p->d2 > 0.0) ? p->d0 * p->n2 : p->d0 * p->n1, fz = (p->d2 > 0.0) ? p->n0 * p->d2 : p->n0 * p->d1;
    if (p->n0 > 0.0 && (p->n2 > 0.0) == (p->d2 > 0.0) && fp > fz * 1.0000001) {
        Analog r = { p->d2, p->d1, p->d0, p->n2, p->n1, p->n0 };
        Sect   t;
        match_section(&t, &r, w0, false, false);
        double g = 1.0 / t.b0;
        q->b0 = g; q->b1 = t.a1 * g; q->b2 = t.a2 * g;
        q->a1 = t.b1 * g; q->a2 = t.b2 * g;
    } else {
        match_section(q, p, w0, false, false);
    }
    if (w0 > 0.05) fit_section(q, p, w0, sr, false);
}

static void identity_section(Sect* q) { q->b0 = 1.0; q->b1 = q->b2 = q->a1 = q->a2 = 0.0; }

static const int kSlopeOrder[8] = { 1, 2, 3, 4, 6, 8, 12, 16 };

static int band_sections(int type, int slope)
{
    if (type == RATA_EQT_OFF) return 0;
    if (!rata_eqt_has_slope(type)) return 1;
    return (kSlopeOrder[slope & 7] + 1) / 2;
}

static void design_band(Sect* s, int type, int slope, double f, double db, double Q, double sr)
{
    double w0 = 2.0 * M_PI * f / sr;
    bool   above = w0 >= M_PI * 0.999;   /* the band sits above what this rate can carry */
    if (w0 < 1e-5) w0 = 1e-5;
    if (Q < 0.02) Q = 0.02;
    double A = pow(10.0, db / 40.0), rA = sqrt(A);
    Analog p = { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
    switch (type) {
    case RATA_EQT_BELL:
        p.n1 = A / Q; p.d1 = 1.0 / (A * Q);
        make_section(&s[0], &p, w0, sr);
        break;
    case RATA_EQT_LOW_SHELF:
        p.n2 = A; p.n1 = A * rA / Q; p.n0 = A * A; p.d2 = A; p.d1 = rA / Q; p.d0 = 1.0;
        make_section(&s[0], &p, w0, sr);
        break;
    case RATA_EQT_HIGH_SHELF:
        p.n2 = A * A; p.n1 = A * rA / Q; p.n0 = A; p.d2 = 1.0; p.d1 = rA / Q; p.d0 = A;
        make_section(&s[0], &p, w0, sr);
        break;
    case RATA_EQT_TILT:
        p.n2 = 0.0; p.n1 = A * A; p.n0 = 1.0; p.d2 = 0.0; p.d1 = 1.0; p.d0 = A * A;
        make_section(&s[0], &p, w0, sr);
        break;
    case RATA_EQT_NOTCH:
        if (above) { identity_section(&s[0]); break; }
        p.n1 = 0.0; p.d1 = 1.0 / Q;
        match_section(&s[0], &p, w0, false, true);
        if (w0 > 0.05) fit_section(&s[0], &p, w0, sr, true);
        break;
    case RATA_EQT_BAND_PASS:
        p.n2 = p.n0 = 0.0; p.n1 = p.d1 = 1.0 / Q;
        make_section(&s[0], &p, w0, sr);
        break;
    case RATA_EQT_LOW_CUT:
    case RATA_EQT_HIGH_CUT: {
        /* Butterworth of the slope's order; Q above / below 0.707 raises / lowers the last,
           sharpest section, so it is a resonance at the corner */
        int  N = kSlopeOrder[slope & 7], k = 0;
        bool hp = type == RATA_EQT_LOW_CUT;
        if (above && !hp) { for (int i = 0; i < band_sections(type, slope); ++i) identity_section(&s[i]); break; }
        if (N & 1) {
            Analog o = { 0.0, hp ? 1.0 : 0.0, hp ? 0.0 : 1.0, 0.0, 1.0, 1.0 };
            match_section(&s[k++], &o, w0, hp, false);
        }
        for (int i = 0; i < N / 2; ++i) {
            double q = 1.0 / (2.0 * cos(M_PI * (2.0 * i + 1.0 + (N & 1)) / (2.0 * N)));
            if (i == N / 2 - 1) q *= Q / 0.70710678;
            Analog o = { hp ? 1.0 : 0.0, 0.0, hp ? 0.0 : 1.0, 1.0, 1.0 / q, 1.0 };
            if (hp) match_section(&s[k++], &o, w0, true, false);
            else    make_section(&s[k++], &o, w0, sr);
        }
        break;
    }
    default:
        break;
    }
}

/* What the band works on: for a cut, what it takes away */
static void design_region(Sect* s, int type, double f, double Q, double sr)
{
    double w0 = 2.0 * M_PI * f / sr;
    if (w0 < 1e-5) w0 = 1e-5;
    Analog p = { 0.0, 0.0, 0.0, 1.0, 1.41421356, 1.0 };
    switch (type) {
    case RATA_EQT_LOW_SHELF: case RATA_EQT_LOW_CUT:
        p.n0 = 1.0; match_section(s, &p, w0, false, false); break;
    case RATA_EQT_HIGH_SHELF: case RATA_EQT_HIGH_CUT: case RATA_EQT_TILT:
        p.n2 = 1.0; match_section(s, &p, w0, true, false); break;
    default:
        p.n1 = p.d1 = 1.0 / (Q > 0.1 ? Q : 0.1); match_section(s, &p, w0, false, false); break;
    }
}

static double sect_mag_db(const Sect* q, double w)
{
    double s = sin(w * 0.5), f1 = s * s, f0 = 1.0 - f1, f2 = 4.0 * f0 * f1;
    double n0 = q->b0 + q->b1 + q->b2, n1 = q->b0 - q->b1 + q->b2, d0 = 1.0 + q->a1 + q->a2, d1 = 1.0 - q->a1 + q->a2;
    double n = n0 * n0 * f0 + n1 * n1 * f1 - 4.0 * q->b0 * q->b2 * f2;
    double d = d0 * d0 * f0 + d1 * d1 * f1 - 4.0 * q->a2 * f2;
    return 10.0 * log10((n > 1e-20 ? n : 1e-20) / (d > 1e-300 ? d : 1e-300));
}

/* ---- Instance ------------------------------------------------------------------------------- */

void* rata_equ_create(uint32_t sr)
{
    Equ* e = (Equ*)calloc(1, sizeof(Equ));
    if (!e) return NULL;
    e->sr = (double)(sr ? sr : 48000u);
    rata_eq_bank_prepare((uint32_t)e->sr);
    return e;
}

void rata_equ_destroy(void* p) { free(p); }

static void sect_clear(Sect* s) { s->s1[0] = s->s1[1] = s->s2[0] = s->s2[1] = 0.0; }

void rata_equ_reset(void* p)
{
    Equ* e = (Equ*)p;
    if (!e) return;
    rata_eq_bank_clear(&e->drawn);
    for (int b = 0; b < RATA_EQ_NB; ++b) {
        for (int i = 0; i < EQ_SECT; ++i) sect_clear(&e->b[b].s[i]);
        sect_clear(&e->b[b].det);
        e->b[b].lvl = e->b[b].dyn = 0.0f;
        e->b[b].glide_init = false;
        e->m_gain[b] = 0.0f;
    }
    e->s_init = e->settled = false;
}

void rata_equ_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Equ* e = (Equ*)p;
    if (e && fx) rata_eq_bank_design(&e->drawn, &fx->curve[RATA_EQ_C_DRAWN], sr);
    if (e) e->settled = false;
}

static inline void run_sect(Sect* q, int ch, float* x, int stride, uint32_t n)
{
    double b0 = q->b0, b1 = q->b1, b2 = q->b2, a1 = q->a1, a2 = q->a2, s1 = q->s1[ch], s2 = q->s2[ch];
    for (uint32_t i = 0; i < n; ++i, x += stride) {
        double in = (double)*x, y = b0 * in + s1;
        s1 = b1 * in - a1 * y + s2;
        s2 = b2 * in - a2 * y;
        *x = (float)y;
    }
    if (!(fabs(s1) > 1e-20)) s1 = 0.0;
    if (!(fabs(s2) > 1e-20)) s2 = 0.0;
    q->s1[ch] = s1;
    q->s2[ch] = s2;
}

/* Gain change the dynamics ask for at a level (dB), soft around the threshold */
static float dyn_target(float lv, float thr, float ratio, float range, int mode)
{
    float over = (mode == RATA_EQD_BELOW) ? thr - lv : lv - thr;
    const float w = 6.0f;
    if (over <= -0.5f * w) return 0.0f;
    if (over < 0.5f * w) over = (over + 0.5f * w) * (over + 0.5f * w) / (2.0f * w);
    float amt = over * (1.0f - 1.0f / ratio), lim = fabsf(range);
    if (amt > lim) amt = lim;
    return range < 0.0f ? -amt : amt;
}

static void run_band(Equ* e, Band* b, const float* v, float* lr, uint32_t n, bool listen, volatile float* meter)
{
    const double sr = e->sr;
    int type  = (int)lroundf(v[RATA_EQB_TYPE]);
    int slope = (int)lroundf(v[RATA_EQB_SLOPE]);
    int chan  = (int)lroundf(v[RATA_EQB_CHAN]);
    int dynm  = (int)lroundf(v[RATA_EQB_DYN]);
    if (type < 0 || type >= RATA_EQT_COUNT) type = RATA_EQT_OFF;
    if (!rata_eqt_has_gain(type)) dynm = RATA_EQD_OFF;

    float fade_to = 1.0f;
    if (type != b->type || slope != b->slope || chan != b->chan) {
        if (b->type == RATA_EQT_OFF || b->fade <= 0.0f) {
            b->type = type; b->slope = slope; b->chan = chan;
            b->n = band_sections(type, slope);
            for (int i = 0; i < EQ_SECT; ++i) sect_clear(&b->s[i]);
            sect_clear(&b->det);
            b->fade = 0.0f;
            b->lvl = b->dyn = 0.0f;
            b->glide_init = false;
        } else {
            fade_to = 0.0f;
        }
    }
    if (b->type == RATA_EQT_OFF) { *meter = 0.0f; return; }

    double t_lf = log((double)rata_proc_clampf(v[RATA_EQB_FREQ], 5.0f, 40000.0f));
    double t_lq = log((double)rata_proc_clampf(v[RATA_EQB_Q], 0.05f, 200.0f));
    double t_g  = (double)rata_proc_clampf(v[RATA_EQB_GAIN], -60.0f, 48.0f);
    if (!b->glide_init) { b->lf = t_lf; b->lq = t_lq; b->g = t_g; }
    float thr = v[RATA_EQB_THRESH], ratio = rata_proc_clampf(v[RATA_EQB_RATIO], 1.0f, 100.0f);
    float range = rata_proc_clampf(v[RATA_EQB_RANGE], -60.0f, 48.0f);
    float gain_now = 0.0f;

    for (uint32_t done = 0; done < n; ) {
        uint32_t m = n - done;
        if (m > EQ_CTL) m = EQ_CTL;
        float* x = lr + done * 2u;
        double k = 1.0 - exp(-(double)m / (0.020 * sr));
        b->lf += (t_lf - b->lf) * k;
        b->lq += (t_lq - b->lq) * k;
        b->g  += (t_g - b->g) * k;
        if (fabs(t_lf - b->lf) < 1e-5) b->lf = t_lf;
        if (fabs(t_lq - b->lq) < 1e-4) b->lq = t_lq;
        if (fabs(t_g - b->g) < 1e-3)   b->g = t_g;
        bool moved = !b->glide_init || b->lf != b->dsg_lf || b->lq != b->dsg_lq;
        if (moved) design_region(&b->det, b->type, exp(b->lf), exp(b->lq), sr);

        /* One channel layout for the detector and the filters */
        float c0[EQ_CTL], c1[EQ_CTL];
        bool two = b->chan == RATA_EQCH_STEREO;
        switch (b->chan) {
        case RATA_EQCH_MID:   for (uint32_t i = 0; i < m; ++i) c0[i] = 0.5f * (x[2u * i] + x[2u * i + 1u]); break;
        case RATA_EQCH_SIDE:  for (uint32_t i = 0; i < m; ++i) c0[i] = 0.5f * (x[2u * i] - x[2u * i + 1u]); break;
        case RATA_EQCH_RIGHT: for (uint32_t i = 0; i < m; ++i) c0[i] = x[2u * i + 1u]; break;
        case RATA_EQCH_LEFT:  for (uint32_t i = 0; i < m; ++i) c0[i] = x[2u * i]; break;
        default:              for (uint32_t i = 0; i < m; ++i) { c0[i] = x[2u * i]; c1[i] = x[2u * i + 1u]; } break;
        }

        if (dynm != RATA_EQD_OFF || listen) {
            float d0[EQ_CTL], d1[EQ_CTL], pk = 0.0f;
            memcpy(d0, c0, m * sizeof(float));
            run_sect(&b->det, 0, d0, 1, m);
            if (two) { memcpy(d1, c1, m * sizeof(float)); run_sect(&b->det, 1, d1, 1, m); }
            for (uint32_t i = 0; i < m; ++i) {
                float a = fabsf(d0[i]);
                if (a > pk) pk = a;
                if (two) { a = fabsf(d1[i]); if (a > pk) pk = a; }
            }
            if (pk > b->lvl) b->lvl = pk;
            else             b->lvl += (pk - b->lvl) * (1.0f - expf(-(float)m / (0.010f * (float)sr)));
            b->lvl = rata_flush(b->lvl);
            if (listen) {
                float* o = e->lis + done * 2u;
                for (uint32_t i = 0; i < m; ++i) {
                    o[2u * i]      = (b->chan == RATA_EQCH_RIGHT) ? 0.0f : d0[i];
                    o[2u * i + 1u] = (b->chan == RATA_EQCH_LEFT) ? 0.0f : two ? d1[i] : (b->chan == RATA_EQCH_SIDE) ? -d0[i] : d0[i];
                }
            }
        }
        float dt = (dynm != RATA_EQD_OFF) ? dyn_target(rata_lin_to_db(b->lvl + 1e-7f), thr, ratio, range, dynm) : 0.0f;
        bool  to_more = fabsf(dt) > fabsf(b->dyn);
        float ms = (dynm == RATA_EQD_OFF) ? 20.0f : to_more ? rata_proc_clampf(v[RATA_EQB_ATTACK], 0.02f, 2000.0f)
                                                            : rata_proc_clampf(v[RATA_EQB_RELEASE], 1.0f, 10000.0f);
        b->dyn += (dt - b->dyn) * (1.0f - expf(-(float)m * 1000.0f / (ms * (float)sr)));
        b->dyn = rata_flush(b->dyn);

        double g = b->g + (double)b->dyn;
        if (moved || fabs(g - b->dsg_g) > 0.005) {
            design_band(b->s, b->type, b->slope, exp(b->lf), g, exp(b->lq), sr);
            b->dsg_lf = b->lf; b->dsg_lq = b->lq; b->dsg_g = g;
            b->glide_init = true;
        }
        gain_now = (float)g;

        float y0[EQ_CTL], y1[EQ_CTL];
        memcpy(y0, c0, m * sizeof(float));
        if (two) memcpy(y1, c1, m * sizeof(float));
        for (int i = 0; i < b->n; ++i) {
            run_sect(&b->s[i], 0, y0, 1, m);
            if (two) run_sect(&b->s[i], 1, y1, 1, m);
        }
        float step = 1.0f / (0.005f * (float)sr);
        for (uint32_t i = 0; i < m; ++i) {
            if (b->fade < fade_to)      { b->fade += step; if (b->fade > 1.0f) b->fade = 1.0f; }
            else if (b->fade > fade_to) { b->fade -= step; if (b->fade < 0.0f) b->fade = 0.0f; }
            float d = b->fade * (y0[i] - c0[i]);
            switch (b->chan) {
            case RATA_EQCH_MID:   x[2u * i] += d; x[2u * i + 1u] += d; break;
            case RATA_EQCH_SIDE:  x[2u * i] += d; x[2u * i + 1u] -= d; break;
            case RATA_EQCH_LEFT:  x[2u * i] += d; break;
            case RATA_EQCH_RIGHT: x[2u * i + 1u] += d; break;
            default:              x[2u * i] += d; x[2u * i + 1u] += b->fade * (y1[i] - c1[i]); break;
            }
        }
        done += m;
    }
    *meter = rata_eqt_has_gain(b->type) ? gain_now : 0.0f;
}

/* ---- settled: several at once ---- */

#define EL (2 * LW)              /* left and right of every node */

/* One band of every node over n frames: W nodes, up to ns sections each (c: b0 b1 b2 a1 a2) */
static inline
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
void equ_band_body(float (*restrict x)[EL], double (*restrict c)[5][EL], double (*restrict s1)[EL], double (*restrict s2)[EL], int ns, uint32_t n, const int W)
{
    float in[LB][EL];
    for (uint32_t f = 0; f < n; ++f) for (int l = 0; l < W; ++l) in[f][l] = x[f][l];
    for (int i = 0; i < ns; ++i) {
        double a[EL], b[EL];
        for (int l = 0; l < W; ++l) { a[l] = s1[i][l]; b[l] = s2[i][l]; }
        for (uint32_t f = 0; f < n; ++f) {
            for (int l = 0; l < W; ++l) {
                double v = (double)x[f][l], y = c[i][0][l] * v + a[l];
                a[l] = c[i][1][l] * v - c[i][3][l] * y + b[l];
                b[l] = c[i][2][l] * v - c[i][4][l] * y;
                x[f][l] = (float)y;
            }
        }
        for (int l = 0; l < W; ++l) { s1[i][l] = a[l]; s2[i][l] = b[l]; }
    }
    for (uint32_t f = 0; f < n; ++f) for (int l = 0; l < W; ++l) x[f][l] = in[f][l] + (x[f][l] - in[f][l]);
}

#define EQU_ARGS (float (*restrict x)[EL], double (*restrict c)[5][EL], double (*restrict s1)[EL], double (*restrict s2)[EL], int ns, uint32_t n, bool one)
RATA_LANES_BODY equ_band_l_body EQU_ARGS
{
    if (one) equ_band_body(x, c, s1, s2, ns, n, 2);
    else     equ_band_body(x, c, s1, s2, ns, n, EL);
}
RATA_LANES_MAKE(equ_band_l, EQU_ARGS, (x, c, s1, s2, ns, n, one))

static double no_denormal(double s) { return fabs(s) > 1e-20 ? s : 0.0; }

static void equ_settled(Equ* const* e, float* const* lr, int count, uint32_t n)
{
    int nb[LW], band[LW][RATA_EQ_NB], most = 0;
    for (int l = 0; l < count; ++l) {
        memcpy(e[l]->tmp, lr[l], n * 2u * sizeof(float));
        nb[l] = 0;
        for (int b = 0; b < RATA_EQ_NB; ++b) if (e[l]->b[b].type != RATA_EQT_OFF) band[l][nb[l]++] = b;
        if (nb[l] > most) most = nb[l];
    }
    const int W = count == 1 ? 1 : LW;
    float  x[LB][EL];
    double c[RATA_EQ_NB][EQ_SECT][5][EL], s1[RATA_EQ_NB][EQ_SECT][EL], s2[RATA_EQ_NB][EQ_SECT][EL];
    int    ns[RATA_EQ_NB];
    for (int k = 0; k < most; ++k) {
        ns[k] = 0;
        for (int l = 0; l < count; ++l) if (k < nb[l] && e[l]->b[band[l][k]].n > ns[k]) ns[k] = e[l]->b[band[l][k]].n;
        for (int i = 0; i < ns[k]; ++i) for (int l = 0; l < W; ++l) {
            const Band* b = l < count && k < nb[l] ? &e[l]->b[band[l][k]] : NULL;
            const Sect* q = b && i < b->n ? &b->s[i] : NULL;
            for (int h = 0; h < 2; ++h) {
                const int a = 2 * l + h;
                c[k][i][0][a] = q ? q->b0 : 1.0; c[k][i][1][a] = q ? q->b1 : 0.0; c[k][i][2][a] = q ? q->b2 : 0.0;
                c[k][i][3][a] = q ? q->a1 : 0.0; c[k][i][4][a] = q ? q->a2 : 0.0;
                s1[k][i][a] = q ? q->s1[h] : 0.0; s2[k][i][a] = q ? q->s2[h] : 0.0;
            }
        }
    }
    for (uint32_t at = 0; most > 0 && at < n; at += LB) {
        const uint32_t m = n - at < LB ? n - at : LB;
        for (int l = 0; l < W; ++l) {
            const float* s = lr[l < count ? l : 0] + 2u * at;
            for (uint32_t f = 0; f < m; ++f) { x[f][2 * l] = s[2u * f]; x[f][2 * l + 1] = s[2u * f + 1u]; }
        }
        for (int k = 0; k < most; ++k) equ_band_l(x, c[k], s1[k], s2[k], ns[k], m, count == 1);
        for (int l = 0; l < count; ++l) {
            float* d = lr[l] + 2u * at;
            for (uint32_t f = 0; f < m; ++f) { d[2u * f] = x[f][2 * l]; d[2u * f + 1u] = x[f][2 * l + 1]; }
        }
    }
    for (int l = 0; l < count; ++l) for (int k = 0; k < nb[l]; ++k) {
        Band* b = &e[l]->b[band[l][k]];
        for (int i = 0; i < b->n; ++i) for (int h = 0; h < 2; ++h) { b->s[i].s1[h] = no_denormal(s1[k][i][2 * l + h]); b->s[i].s2[h] = no_denormal(s2[k][i][2 * l + h]); }
    }
    for (int l = 0; l < count; ++l) {
        rata_eq_bank_process(&e[l]->drawn, lr[l], n);
        const float mix = e[l]->s_mix, out = e[l]->s_out, *restrict dry = e[l]->tmp;
        float* restrict y = lr[l];
        for (uint32_t i = 0; i < n * 2u; ++i) y[i] = dry[i] + mix * (y[i] * out - dry[i]);
    }
}

/* What rata_equ_process does with each of them */
void rata_equ_many(void* const* p, const RataFxSettings* const* fx, float* const* lr, int count, uint32_t n)
{
    Equ*   e[LW];
    float* x[LW];
    int    k = 0;
    if (n > RATA_PROC_MAX_STEP) return;
    for (int l = 0; l < count; ++l) {
        if (((Equ*)p[l])->settled) { e[k] = (Equ*)p[l]; x[k++] = lr[l]; }
        else                       rata_equ_process(p[l], fx[l], lr[l], n);
    }
    if (k > 0) equ_settled(e, x, k, n);
}

static bool equ_is_settled(const Equ* e, const float* v)
{
    for (int i = 0; i < RATA_EQ_NB; ++i) {
        const Band*  b = &e->b[i];
        const float* q = &v[RATA_EQ_BAND(i, 0)];
        int type = (int)lroundf(q[RATA_EQB_TYPE]);
        if (type <= RATA_EQT_OFF || type >= RATA_EQT_COUNT) { if (b->type != RATA_EQT_OFF) return false; continue; }
        if (b->type != type || b->slope != (int)lroundf(q[RATA_EQB_SLOPE]) || b->chan != (int)lroundf(q[RATA_EQB_CHAN]) || b->chan != RATA_EQCH_STEREO) return false;
        if (rata_eqt_has_gain(type) && (int)lroundf(q[RATA_EQB_DYN]) != RATA_EQD_OFF) return false;
        if (!b->glide_init || b->fade != 1.0f || b->dyn != 0.0f || b->lf != b->dsg_lf || b->lq != b->dsg_lq) return false;
        if (b->lf != log((double)rata_proc_clampf(q[RATA_EQB_FREQ], 5.0f, 40000.0f)) || b->lq != log((double)rata_proc_clampf(q[RATA_EQB_Q], 0.05f, 200.0f)) ||
            b->g != (double)rata_proc_clampf(q[RATA_EQB_GAIN], -60.0f, 48.0f)) return false;
    }
    return true;
}

void rata_equ_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    if (p && fx && n <= RATA_PROC_MAX_STEP && ((Equ*)p)->settled) {
        Equ* one = (Equ*)p;
        equ_settled(&one, &lr, 1, n);
        return;
    }
    Equ* e = (Equ*)p;
    if (!e || !fx || n > RATA_PROC_MAX_STEP) return;
    const float* v = fx->val;
    float t_out = rata_db_to_lin(v[RATA_EQ_OUTPUT]), t_mix = rata_proc_clampf(v[RATA_EQ_MIX] * 0.01f, 0.0f, 1.0f);
    int   sel   = (int)lroundf(v[RATA_EQ_EDIT]);
    bool  lis   = v[RATA_EQ_LISTEN] >= 0.5f && sel >= 0 && sel < RATA_EQ_NB && v[RATA_EQ_BAND(sel, RATA_EQB_TYPE)] >= 0.5f;
    float t_lis = lis ? 1.0f : 0.0f;
    if (!e->s_init) { e->s_out = t_out; e->s_mix = t_mix; e->s_listen = t_lis; e->s_init = true; }

    memcpy(e->tmp, lr, n * 2u * sizeof(float));
    bool use_lis = lis || e->s_listen > 1e-4f;
    if (use_lis) memset(e->lis, 0, n * 2u * sizeof(float));
    for (int b = 0; b < RATA_EQ_NB; ++b) {
        run_band(e, &e->b[b], &v[RATA_EQ_BAND(b, 0)], lr, n, lis && b == sel, &e->m_gain[b]);
    }
    rata_eq_bank_process(&e->drawn, lr, n);

    float ks = rata_coef_ms(15.0f, (float)e->sr);
    for (uint32_t f = 0; f < n; ++f) {
        e->s_out += (t_out - e->s_out) * ks;
        e->s_mix += (t_mix - e->s_mix) * ks;
        e->s_listen += (t_lis - e->s_listen) * ks;
        for (uint32_t c = 0; c < 2u; ++c) {
            float dry = e->tmp[f * 2u + c], y = dry + e->s_mix * (lr[f * 2u + c] * e->s_out - dry);
            if (use_lis) y += e->s_listen * (e->lis[f * 2u + c] - y);
            lr[f * 2u + c] = y;
        }
    }
    if (fabsf(e->s_out - t_out) < 1e-6f * t_out && fabsf(e->s_mix - t_mix) < 1e-6f && !lis && e->s_listen < 1e-4f && equ_is_settled(e, v)) {
        e->s_out     = t_out;
        e->s_mix     = t_mix;
        e->s_listen  = 0.0f;
        e->settled   = true;
    }
}

void rata_equ_band_gains(const void* p, float* db)
{
    const Equ* e = (const Equ*)p;
    for (int b = 0; b < RATA_EQ_NB; ++b) db[b] = e ? e->m_gain[b] : 0.0f;
}

void rata_equ_response(const RataFxSettings* fx, double sr, const float* dyn_gain, const float* hz, float* db, int n)
{
    for (int k = 0; k < n; ++k) db[k] = 0.0f;
    for (int b = 0; b < RATA_EQ_NB; ++b) {
        const float* v = &fx->val[RATA_EQ_BAND(b, 0)];
        int type = (int)lroundf(v[RATA_EQB_TYPE]), slope = (int)lroundf(v[RATA_EQB_SLOPE]);
        int ns = band_sections(type, slope);
        if (ns <= 0) continue;
        Sect s[EQ_SECT];
        float g = (dyn_gain && v[RATA_EQB_DYN] >= 0.5f && rata_eqt_has_gain(type)) ? dyn_gain[b] : v[RATA_EQB_GAIN];
        design_band(s, type, slope, v[RATA_EQB_FREQ], g, v[RATA_EQB_Q], sr);
        for (int k = 0; k < n; ++k) {
            if (hz[k] >= sr * 0.5) continue;
            for (int i = 0; i < ns; ++i) db[k] += (float)sect_mag_db(&s[i], 2.0 * M_PI * hz[k] / sr);
        }
    }
}
