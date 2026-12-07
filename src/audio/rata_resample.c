#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize")
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "audio/rata_resample.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RS_PHASES   512
#define RS_ZEROS    32          /* sinc zero crossings on each side */
#define RS_MAX_HALF 320         /* downsampling by up to 10 */
#define RS_BETA     9.8         /* Kaiser window: ~100 dB */
#define RS_HALF_TW  0.098       /* half of the transition band, in Nyquist units */

/* ---- shared tables ------------------------------------------------------------------------- */

typedef struct RsTable {
    struct RsTable* next;
    int    refs;
    int    half;                /* taps on each side */
    double fc;                  /* cutoff, 1 = Nyquist of the input */
    float* h;                   /* (RS_PHASES + 1) rows of 2 * half */
} RsTable;

static SRWLOCK  g_tab_lock = SRWLOCK_INIT;
static RsTable* g_tabs;

static double bessel_i0(double x)
{
    double s = 1.0, t = 1.0, q = 0.25 * x * x;
    for (int k = 1; k < 64; ++k) {
        t *= q / ((double)k * (double)k);
        s += t;
        if (t < 1e-17 * s) break;
    }
    return s;
}

static RsTable* table_get(int half, double fc)
{
    AcquireSRWLockExclusive(&g_tab_lock);
    RsTable* t = g_tabs;
    while (t && (t->half != half || t->fc != fc)) t = t->next;
    if (t) {
        t->refs++;
        ReleaseSRWLockExclusive(&g_tab_lock);
        return t;
    }
    t = (RsTable*)calloc(1, sizeof(*t));
    int n = 2 * half;
    if (t) t->h = (float*)malloc((size_t)(RS_PHASES + 1) * (size_t)n * sizeof(float));
    if (!t || !t->h) {
        free(t);
        ReleaseSRWLockExclusive(&g_tab_lock);
        return NULL;
    }
    double i0b = bessel_i0(RS_BETA);
    for (int ph = 0; ph <= RS_PHASES; ++ph) {
        float* row = t->h + (size_t)ph * (size_t)n;
        double frac = (double)ph / (double)RS_PHASES, sum = 0.0;
        for (int k = 0; k < n; ++k) {
            double d = frac + (double)(half - 1 - k);       /* tap to output, input frames */
            double u = d / (double)half;
            double w = (u > -1.0 && u < 1.0) ? bessel_i0(RS_BETA * sqrt(1.0 - u * u)) / i0b : 0.0;
            double x = M_PI * fc * d;
            double v = fc * (fabs(x) < 1e-9 ? 1.0 : sin(x) / x) * w;
            row[k] = (float)v;
            sum += v;
        }
        for (int k = 0; k < n; ++k) row[k] = (float)((double)row[k] / sum);   /* unity at DC on every phase */
    }
    t->refs = 1;
    t->half = half;
    t->fc   = fc;
    t->next = g_tabs;
    g_tabs  = t;
    ReleaseSRWLockExclusive(&g_tab_lock);
    return t;
}

static void table_put(RsTable* t)
{
    if (!t) return;
    AcquireSRWLockExclusive(&g_tab_lock);
    if (--t->refs == 0) {
        RsTable** pp = &g_tabs;
        while (*pp && *pp != t) pp = &(*pp)->next;
        if (*pp) *pp = t->next;
        free(t->h);
        free(t);
    }
    ReleaseSRWLockExclusive(&g_tab_lock);
}

/* ---- converter ----------------------------------------------------------------------------- */

struct RataRs {
    RsTable* tab;
    float*   hl;                /* history, one buffer per channel */
    float*   hr;
    uint32_t cap;
    uint32_t n;                 /* frames in the history */
    double   pos;               /* next output, in frames of the history */
};

RataRs* rata_rs_create(double in_sr, double out_sr, uint32_t max_in)
{
    if (in_sr < 1000.0 || out_sr < 1000.0) return NULL;
    double ratio = in_sr > out_sr ? in_sr / out_sr : 1.0;
    int half = (int)ceil((double)RS_ZEROS * ratio);
    half = (half + 3) & ~3;                                 /* 8 taps at a time */
    if (half > RS_MAX_HALF) half = RS_MAX_HALF;
    /* Flat to 20 kHz where the lower rate allows it; what folds lands above 20 kHz */
    double nyq = 0.5 * (in_sr < out_sr ? in_sr : out_sr);
    double fc  = 20000.0 / nyq + RS_HALF_TW;
    if (fc < 0.90) fc = 0.90;
    if (fc > 1.00) fc = 1.00;

    RataRs* r = (RataRs*)calloc(1, sizeof(*r));
    if (!r) return NULL;
    r->tab = table_get(half, fc / ratio);
    r->cap = max_in + (uint32_t)(4 * half) + 64u;
    r->hl  = (float*)calloc(r->cap, sizeof(float));
    r->hr  = (float*)calloc(r->cap, sizeof(float));
    if (!r->tab || !r->hl || !r->hr) {
        rata_rs_destroy(r);
        return NULL;
    }
    rata_rs_reset(r);
    return r;
}

void rata_rs_destroy(RataRs* r)
{
    if (!r) return;
    table_put(r->tab);
    free(r->hl);
    free(r->hr);
    free(r);
}

void rata_rs_reset(RataRs* r)
{
    if (!r) return;
    /* Silence before the first frame: the first output sits on it */
    uint32_t pre = (uint32_t)r->tab->half;
    memset(r->hl, 0, pre * sizeof(float));
    memset(r->hr, 0, pre * sizeof(float));
    r->n   = pre;
    r->pos = (double)(pre - 1u);
}

double rata_rs_delay(const RataRs* r) { return r ? (double)r->tab->half : 0.0; }

uint32_t rata_rs_need(const RataRs* r, uint32_t out_frames, double step)
{
    if (out_frames == 0u) return 0u;
    uint32_t last = (uint32_t)(r->pos + (double)(out_frames - 1u) * step + 1e-6);
    uint32_t want = last + (uint32_t)r->tab->half + 1u;
    return want > r->n ? want - r->n : 0u;
}

/* Drops the history no output will look at again */
static void compact(RataRs* r)
{
    uint32_t i0   = (uint32_t)r->pos;
    uint32_t half = (uint32_t)r->tab->half;
    if (i0 + 1u <= half) return;
    uint32_t drop = i0 + 1u - half;
    if (drop > r->n) drop = r->n;
    r->n -= drop;
    memmove(r->hl, r->hl + drop, r->n * sizeof(float));
    memmove(r->hr, r->hr + drop, r->n * sizeof(float));
    r->pos -= (double)drop;
}

uint32_t rata_rs_room(const RataRs* r)
{
    uint32_t i0 = (uint32_t)r->pos, half = (uint32_t)r->tab->half;
    uint32_t drop = i0 + 1u > half ? i0 + 1u - half : 0u;
    if (drop > r->n) drop = r->n;
    return r->cap - (r->n - drop);
}

void rata_rs_feed(RataRs* r, const float* in_lr, uint32_t frames)
{
    compact(r);
    if (frames > r->cap - r->n) frames = r->cap - r->n;
    float* l = r->hl + r->n;
    float* q = r->hr + r->n;
    if (in_lr) {
        for (uint32_t i = 0; i < frames; ++i) { l[i] = in_lr[2u * i]; q[i] = in_lr[2u * i + 1u]; }
    } else {
        memset(l, 0, frames * sizeof(float));
        memset(q, 0, frames * sizeof(float));
    }
    r->n += frames;
}

uint32_t rata_rs_run(RataRs* r, float* out_lr, uint32_t max_out, double step)
{
    const int    half = r->tab->half;
    const int    taps = 2 * half;
    const float* h    = r->tab->h;
    double       pos  = r->pos;
    uint32_t     out  = 0u;

    while (out < max_out) {
        uint32_t i0 = (uint32_t)pos;
        if (i0 + (uint32_t)half >= r->n) break;
        double fp = (pos - (double)i0) * (double)RS_PHASES;
        int    ph = (int)fp;
        if (ph >= RS_PHASES) ph = RS_PHASES - 1;
        const float  f  = (float)(fp - (double)ph);
        const float* a  = h + (size_t)ph * (size_t)taps;
        const float* b  = a + taps;
        const float* xl = r->hl + (i0 + 1u - (uint32_t)half);
        const float* xr = r->hr + (i0 + 1u - (uint32_t)half);
        /* Eight sums per channel: the compiler keeps them in vector registers */
        float sl[8] = { 0 }, sr[8] = { 0 };
        for (int k = 0; k < taps; k += 8) {
            for (int j = 0; j < 8; ++j) {
                float c = a[k + j] + f * (b[k + j] - a[k + j]);
                sl[j] += c * xl[k + j];
                sr[j] += c * xr[k + j];
            }
        }
        out_lr[2u * out]      = (sl[0] + sl[4]) + (sl[1] + sl[5]) + (sl[2] + sl[6]) + (sl[3] + sl[7]);
        out_lr[2u * out + 1u] = (sr[0] + sr[4]) + (sr[1] + sr[5]) + (sr[2] + sr[6]) + (sr[3] + sr[7]);
        out++;
        pos += step;
    }
    r->pos = pos;
    return out;
}

/* ---- clock follower ------------------------------------------------------------------------ */

#define DRIFT_AGREE   0.0015    /* seconds: a second that gained this much more or less than most had a jump */
#define DRIFT_MAX     0.001     /* no sound device is further off */
#define DRIFT_AVG_S   2.0       /* averaging of the level */
#define DRIFT_GAIN    1e-6      /* ratio per frame (at 48 kHz) of level to correct */
#define DRIFT_CORR    0.0005    /* most of it: under a hundredth of a semitone */

static double drift_clamp(double v, double m) { return v > m ? m : (v < -m ? -m : v); }

void rata_drift_init(RataDrift* d, double sr)
{
    memset(d, 0, sizeof(*d));
    d->sr = sr;
}

void rata_drift_restart(RataDrift* d) { d->level_on = false; }

static void drift_rate(RataDrift* d)
{
    double s[RATA_DRIFT_N], sum = 0.0;
    int    ok = 0;
    for (int i = 0; i < d->n; ++i) {            /* sorted, for the middle one */
        int k = i;
        while (k > 0 && s[k - 1] > d->gain[i]) { s[k] = s[k - 1]; k--; }
        s[k] = d->gain[i];
    }
    double mid = 0.5 * (s[(d->n - 1) / 2] + s[d->n / 2]);
    for (int i = 0; i < d->n; ++i) {
        if (fabs(d->gain[i] - mid) > DRIFT_AGREE * d->sr) continue;
        sum += d->gain[i];
        ok++;
    }
    if (ok < 4 || ok * 2 < d->n) return;
    double n2 = (double)ok * (double)ok;
    d->rate = drift_clamp(sum / (double)ok / d->sr * n2 / (n2 + 16.0), DRIFT_MAX);
}

void rata_drift_point(RataDrift* d, int64_t idx, double t)
{
    if (!d->any || t - d->last_t > 0.5 || t - d->t0 < 0.0) {
        d->any  = true;
        d->have = false;
        d->idx0 = idx;
        d->t0   = t;
        d->sum  = 0.0;
        d->cnt  = d->sec = 0;
    } else if (t <= d->last_t) {
        return;
    }
    d->last_t = t;
    int sec = (int)(t - d->t0);
    if (sec != d->sec) {
        double avg = d->cnt ? d->sum / (double)d->cnt : 0.0;
        if (d->have) {
            d->gain[d->at] = avg - d->prev;
            d->at = (d->at + 1) % RATA_DRIFT_N;
            if (d->n < RATA_DRIFT_N) d->n++;
            drift_rate(d);
        }
        d->prev = avg;
        d->have = true;
        d->sum  = 0.0;
        d->cnt  = 0;
        d->sec  = sec;
    }
    d->sum += (double)(idx - d->idx0) - (t - d->t0) * d->sr;
    d->cnt++;
}

double rata_drift_level(RataDrift* d, double level, double target, double slack, double dt)
{
    if (!d->level_on) {
        d->level_on = true;
        d->level    = target;
    }
    d->level += (level - d->level) * (1.0 - exp(-dt / DRIFT_AVG_S));
    double e = d->level - target;
    e = e > slack ? e - slack : (e < -slack ? e + slack : 0.0);
    return drift_clamp(e * DRIFT_GAIN * 48000.0 / d->sr, DRIFT_CORR);
}
