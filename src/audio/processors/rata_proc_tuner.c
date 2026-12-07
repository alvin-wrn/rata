/* Tuner: pitch detection on the input, spread over the audio blocks. The audio is not touched.

   Every 15 ms the last moments are taken and the period is found in two stages:
     coarse : YIN (cumulative mean normalised difference) at 16 to 22 kHz, from 20 Hz to 4.5 kHz. A
              few lags per block: the cost of a block never depends on the note.
     fine   : at the full rate, the normalised correlation around one period and then around as many
              periods as fit in 40 ms; an error in the lag is divided by the number of periods.
              Also a few correlations per block.
   The channels are mixed by their energy, so a guitar on one side only is heard whole. */

#include "rata_proc.h"

#include <math.h>
#include <string.h>

#define TU_FULL  32768
#define TU_DEC   4096
#define TU_W     800         /* coarse window */
#define TU_LAG   1120        /* longest coarse lag */

typedef struct Tuner {       /* lives in the memory the engine hands over (tuner_ring) */
    float    full[TU_FULL], dec[TU_DEC];
    float    win[TU_W + TU_LAG], cmn[TU_LAG + 2];
    double   bq[2][2];       /* state of the two low-pass sections */
    double   co[2][5];       /* b0 b1 b2 a1 a2 */
    uint32_t sr, fpos, dpos;
    int      fac, cnt;
    float    e[2];
    int      stage;          /* 0 waiting, 1 coarse, 2 fine */
    int      wait, hop, lag, per_block_acc;
    double   sum;
    float    best;
    int      best_lag;
    double   period;         /* in full-rate samples */
    int      fine_step;
    /* search of a correlation peak in progress */
    uint32_t end;
    int      s_i, s_reach, s_c0;
    double   s_v[2 * 16 + 3];
} Tuner;

typedef char kChkTuner[(sizeof(Tuner) <= RATA_PROC_TUNER_RING * sizeof(float)) ? 1 : -1];

void rata_proc_tuner_bypass(RataProcState* d)
{
    if (d->tuner_midi != -1) {
        d->last_midi = -1;
        InterlockedExchange(&d->tuner_midi, -1);
    }
}

static void setup(Tuner* t, uint32_t sr)
{
    memset(t, 0, sizeof(*t));
    t->sr  = sr;
    t->fac = (int)(sr / 16000u);
    if (t->fac < 1) t->fac = 1;
    double f = 0.30 * (double)sr / t->fac, w = tan(3.14159265358979323846 * f / (double)sr);
    static const double q[2] = { 0.54119610, 1.30656296 };   /* Butterworth, 4th order */
    for (int i = 0; i < 2; ++i) {
        double n = 1.0 / (1.0 + w / q[i] + w * w);
        t->co[i][0] = w * w * n; t->co[i][1] = 2.0 * t->co[i][0]; t->co[i][2] = t->co[i][0];
        t->co[i][3] = 2.0 * (w * w - 1.0) * n;
        t->co[i][4] = (1.0 - w / q[i] + w * w) * n;
    }
    t->hop = (int)(sr / 66u);
}

static void silence(RataProcState* d)
{
    if (++d->silence_cnt >= 27) {        /* 0.4 s */
        if (d->last_midi != -1) {
            d->last_midi = -1;
            InterlockedExchange(&d->tuner_midi, -1);
            d->tuner_hz = 0.0f;
        }
        d->smooth_hz = 0.0f;
    }
}

static void begin(RataProcState* d, Tuner* t)
{
    const int total = TU_W + TU_LAG;
    uint32_t  at = t->dpos - (uint32_t)total;
    float     mean = 0.0f, e = 0.0f;
    for (int k = 0; k < total; ++k) { t->win[k] = t->dec[(at + (uint32_t)k) & (TU_DEC - 1)]; mean += t->win[k]; }
    mean /= (float)total;
    for (int k = 0; k < total; ++k) t->win[k] -= mean;
    for (int k = TU_LAG; k < total; ++k) e += t->win[k] * t->win[k];
    if (e / (float)TU_W <= 4e-7f) { silence(d); return; }   /* -64 dBFS */
    d->silence_cnt = 0;
    t->cmn[0] = 1.0f;
    t->lag = 1;
    t->sum = 0.0;
    t->best = 10.0f;
    t->best_lag = -1;
    t->stage = 1;
}

/* Parabola through three points: where its extreme is, -0.5 .. 0.5 from the middle one */
static double vertex(double a, double b, double c)
{
    double q = a - 2.0 * b + c, v = fabs(q) > 1e-15 ? 0.5 * (a - c) / q : 0.0;
    return v < -0.5 ? -0.5 : v > 0.5 ? 0.5 : v;
}

static void coarse(Tuner* t, int lags)
{
    const float* cur = t->win + TU_LAG;
    const int    lo = (int)((double)t->sr / t->fac / 4500.0);
    int          found = -1;
    for (; lags > 0 && t->lag <= TU_LAG; --lags, ++t->lag) {
        const float* old = cur - t->lag;
        float s[8] = { 0.0f };
        for (int k = 0; k < TU_W; k += 8) for (int j = 0; j < 8; ++j) { float v = cur[k + j] - old[k + j]; s[j] += v * v; }
        double df = (double)s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + s[7];
        t->sum += df;
        float v = t->sum > 1e-12 ? (float)(df * t->lag / t->sum) : 1.0f;
        t->cmn[t->lag] = v;
        if (t->lag < lo) continue;
        if (v < t->best) { t->best = v; t->best_lag = t->lag; }
        /* The first dip that is deep enough is the period; the deepest one may be a multiple of it */
        if (t->lag > lo && t->cmn[t->lag - 1] < 0.16f && v > t->cmn[t->lag - 1]) { found = t->lag - 1; break; }
    }
    if (found < 0) {
        if (t->lag <= TU_LAG) return;                      /* more in the next block */
        if (t->best < 0.35f && t->best_lag < TU_LAG) found = t->best_lag;
        if (found < 0) { t->stage = 0; return; }
    }
    t->period = (found + vertex(t->cmn[found - 1], t->cmn[found], t->cmn[found + 1])) * t->fac;
    t->fine_step = 0;
    t->s_i = -1;
    t->end = t->fpos;
    t->stage = 2;
}

/* Normalised correlation of the last n samples with those lag before */
static double corr(const Tuner* t, uint32_t end, int n, int lag)
{
    double c = 0.0, e = 0.0;
    uint32_t a = end - (uint32_t)n, b = a - (uint32_t)lag;
    for (int k = 0; k < n; ) {
        uint32_t ia = (a + (uint32_t)k) & (TU_FULL - 1), ib = (b + (uint32_t)k) & (TU_FULL - 1);
        int m = n - k, ra = TU_FULL - (int)ia, rb = TU_FULL - (int)ib;
        if (m > ra) m = ra;
        if (m > rb) m = rb;
        const float *x = t->full + ia, *y = t->full + ib;
        float sc[8] = { 0.0f }, se[8] = { 0.0f };
        int i = 0;
        for (; i + 8 <= m; i += 8) for (int j = 0; j < 8; ++j) { sc[j] += x[i + j] * y[i + j]; se[j] += x[i + j] * x[i + j] + y[i + j] * y[i + j]; }
        for (; i < m; ++i) { sc[0] += x[i] * y[i]; se[0] += x[i] * x[i] + y[i] * y[i]; }
        for (int j = 0; j < 8; ++j) { c += sc[j]; e += se[j]; }
        k += m;
    }
    return e > 1e-20 ? 2.0 * c / e : 0.0;
}

/* Best correlation within reach of a lag: 0 = not finished, 1 = found, -1 = there is none */
static int peak_near(Tuner* t, int n, double at, int reach, double* out)
{
    if (t->s_i < 0) {
        t->s_c0 = (int)lround(at);
        t->s_reach = reach > 16 ? 16 : reach;
        if (t->s_c0 - t->s_reach - 1 < 1) return -1;
        t->s_i = 0;
    }
    int cnt = 2 * t->s_reach + 3, budget = 24000;
    for (; t->s_i < cnt && budget > 0; ++t->s_i, budget -= n) t->s_v[t->s_i] = corr(t, t->end, n, t->s_c0 + t->s_i - t->s_reach - 1);
    if (t->s_i < cnt) return 0;
    t->s_i = -1;
    int k = 1;
    for (int i = 2; i < cnt - 1; ++i) if (t->s_v[i] > t->s_v[k]) k = i;
    *out = t->s_c0 + k - t->s_reach - 1 + vertex(t->s_v[k - 1], t->s_v[k], t->s_v[k + 1]);
    return t->s_v[k] > 0.5 ? 1 : -1;
}

static void publish(RataProcState* d, float hz, float ref)
{
    d->hist_hz[d->hist_idx] = hz;
    d->hist_idx = (d->hist_idx + 1) % 3;
    float a = d->hist_hz[0], b = d->hist_hz[1], c = d->hist_hz[2];
    float med = (a > b) ? ((b > c) ? b : ((a > c) ? c : a)) : ((a > c) ? a : ((b > c) ? c : b));
    if (med <= 15.0f) med = hz;
    if (d->smooth_hz > 15.0f && fabsf(med - d->smooth_hz) / d->smooth_hz < 0.045f) d->smooth_hz += 0.45f * (med - d->smooth_hz);
    else d->smooth_hz = med;
    if (!(ref > 200.0f && ref < 900.0f)) ref = 440.0f;
    float midi_f = 69.0f + 12.0f * log2f(d->smooth_hz / ref);
    int   midi = (int)roundf(midi_f);
    d->last_midi   = midi;
    d->tuner_hz    = d->smooth_hz;
    d->tuner_cents = (midi_f - (float)midi) * 100.0f;
    InterlockedExchange(&d->tuner_midi, (LONG)midi);
}

static void fine(RataProcState* d, Tuner* t, float ref)
{
    int    n = (int)(t->sr / 40u);                          /* 25 ms */
    double p = t->period, r;
    if (n < (int)(1.5 * p)) n = (int)(1.5 * p);
    const int keep = (int)(t->sr / 50u) + 1024;             /* what may be overwritten before this ends */
    if (n > TU_FULL - (int)p - keep) { t->stage = 0; return; }
    if (t->fine_step == 0) {
        int reach = t->fac < 2 ? 2 : t->fac;
        if (reach > (int)(0.4 * p)) reach = (int)(0.4 * p);
        int ok = peak_near(t, n, p, reach < 1 ? 1 : reach, &r);
        if (ok > 0)      { t->period = r; t->fine_step = 1; }
        else if (ok < 0) t->stage = 0;
        return;
    }
    int room = TU_FULL - n - keep, m = (int)(0.040 * (double)t->sr / p);
    if ((double)m * p > (double)room) m = (int)((double)room / p);
    int cap = 4;
    for (int i = 1; i < t->fine_step; ++i) cap *= 8;         /* 4, then 32 periods: never a whole period off */
    bool last = m <= cap;
    if (m > cap) m = cap;
    int ok = m >= 2 ? peak_near(t, n, p * m, 1, &r) : -1;
    if (ok == 0) return;
    if (ok > 0) t->period = r / m;
    else        last = true;
    if (!last && t->fine_step < 3) { t->fine_step++; return; }
    publish(d, (float)((double)t->sr / t->period), ref);
    t->stage = 0;
}

void rata_proc_tuner_process(RataProcState* d, const float* lr, uint32_t step, uint32_t sr, float ref)
{
    Tuner* t = (Tuner*)d->tuner_ring;
    if (!t || sr == 0u) return;
    if (t->sr != sr) setup(t, sr);

    float el = 0.0f, er = 0.0f;
    for (uint32_t i = 0; i < step; ++i) { el += lr[i * 2u] * lr[i * 2u]; er += lr[i * 2u + 1u] * lr[i * 2u + 1u]; }
    float k = (float)step / (0.1f * (float)sr);
    if (k > 1.0f) k = 1.0f;
    t->e[0] += k * (el / (float)step - t->e[0]);
    t->e[1] += k * (er / (float)step - t->e[1]);
    float gl = (t->e[0] + 1e-12f) / (t->e[0] + t->e[1] + 2e-12f), gr = 1.0f - gl;

    for (uint32_t i = 0; i < step; ++i) {
        float x = gl * lr[i * 2u] + gr * lr[i * 2u + 1u];
        if (!isfinite(x)) x = 0.0f;
        t->full[t->fpos++ & (TU_FULL - 1)] = x;
        double y = x + 1e-18;
        for (int s = 0; s < 2; ++s) {
            double in = y;
            y = t->co[s][0] * in + t->bq[s][0];
            t->bq[s][0] = t->co[s][1] * in - t->co[s][3] * y + t->bq[s][1];
            t->bq[s][1] = t->co[s][2] * in - t->co[s][4] * y;
        }
        if (++t->cnt >= t->fac) { t->cnt = 0; t->dec[t->dpos++ & (TU_DEC - 1)] = (float)y; }
    }

    t->wait += (int)step;
    if (t->stage == 0) {
        if (t->wait >= t->hop) { t->wait = 0; begin(d, t); }
    } else if (t->stage == 1) {
        coarse(t, (int)((uint64_t)TU_LAG * step / (sr / 100u)) + 1);   /* all of them in 10 ms */
    } else {
        fine(d, t, ref);
    }
}