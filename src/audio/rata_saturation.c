#include "audio/rata_saturation.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI2     6.283185307179586
#define BLK     1024            /* frames looked at together */
#define PRE     1024            /* of the past kept in front of them */
#define POST    1024            /* decisions wait for this much of the future */
#define RECENT  60              /* slots of "the last 3 s" */
#define TP_PH   8               /* true peak: points a sample */
#define TP_TAPS 24
#define LPC     12
#define TAPS    6               /* reference: frames of the past that may still sound */
#define DIM     (2 * TAPS)
#define MAXPK   400

typedef struct Cpx { float r, i; } Cpx;

struct RataSat {
    uint32_t sr;
    int      mul;
    /* time domain */
    float    buf[2][PRE + BLK + POST];
    int      fill;
    float    tp_h[TP_PH][TP_TAPS];
    float    last_over[2];      /* seconds since the last one */
    double   dc[2];
    float    lp[2][2];          /* cone: displacement and speed */
    float    last_click, pend_click;
    float    quiet_run[2];
    /* history */
    RataSatSlot slot[RATA_SAT_SLOTS], cur;
    uint32_t head;
    int      slot_n, slot_len;
    float    ev_clip[RATA_SAT_SLOTS], ev_over[RATA_SAT_SLOTS], ev_click[RATA_SAT_SLOTS], ev_gap[RATA_SAT_SLOTS];
    float    ev_lev[RATA_SAT_SLOTS], ev_len[RATA_SAT_SLOTS], ev_smp[RATA_SAT_SLOTS], ev_tp[RATA_SAT_SLOTS];
    float    c_clip, c_over, c_click, c_gap, c_lev, c_len, c_smp, c_tp, c_clipn, c_trav;
    /* long ring for the spectra: out L R, ref L R */
    float*   ring[4];
    uint32_t rlen, rpos;
    uint64_t total;
    /* held note */
    int      nn, n_hop, n_cnt;
    float   *nwin;
    float    f0, f0_prev, alias_db, alias_hz, trav_hz;
    int      held;
    /* transforms */
    int      tw_n;
    float   *twc, *tws, *re, *im;
    /* reference */
    int      rn, rhop, rcnt, rbins;
    float   *rwin;
    bool     has_ref;
    float    ref_idle;
    int      dly, have_dly, search_cnt;
    Cpx     *X;                 /* [bin][DIM] regressors, newest tap first */
    Cpx     *A;                 /* [bin][DIM*(DIM+1)/2] */
    Cpx     *B;                 /* [bin][2][DIM] */
    Cpx     *H;                 /* [bin][2][DIM] */
    float   *pe, *py, *pn;      /* error, output and noise power by bin */
    float   *yy;                /* [bin][2] output power, averaged like A and B */
    float    nw;                /* frames in the averages */
    float    nn_w, ne_w;
    double   lpast[TAPS];       /* levels of the last frames */
    int      warm;              /* frames until the past is known */
    int      solve_at;
    float    lv_e[RATA_SAT_LEVELS], lv_y[RATA_SAT_LEVELS], lv_w[RATA_SAT_LEVELS];
    float    dist_db;
    float    onset_db;
};

static float db10(double p) { return p > 1e-20 ? (float)(10.0 * log10(p)) : -200.0f; }
static float db20(double a) { return a > 1e-10 ? (float)(20.0 * log10(a)) : -200.0f; }

float rata_sat_col_hz(int c) { return 20.0f * powf(1000.0f, ((float)c + 0.5f) / (float)RATA_SAT_COLS); }

/* ---- FFT (radix 2, in place) ---- */

static void fft(const RataSat* s, float* re, float* im, int n)
{
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int h = len >> 1, st = s->tw_n / len;
        for (int i = 0; i < n; i += len) {
            float* restrict ar = re + i; float* restrict ai = im + i;
            float* restrict br = re + i + h; float* restrict bi = im + i + h;
            for (int k = 0; k < h; ++k) {
                float c = s->twc[k * st], d = s->tws[k * st];
                float tr = br[k] * c - bi[k] * d, ti = br[k] * d + bi[k] * c;
                br[k] = ar[k] - tr; bi[k] = ai[k] - ti;
                ar[k] += tr; ai[k] += ti;
            }
        }
    }
}

/* ---- Setup ---- */

RataSat* rata_sat_create(uint32_t sr)
{
    RataSat* s = (RataSat*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    if (sr < 8000u) sr = 48000u;
    s->sr   = sr;
    s->mul  = sr > 100000u ? 4 : sr > 50000u ? 2 : 1;
    s->nn   = 16384 * s->mul;
    s->n_hop = s->nn / 2;
    s->rn   = 4096 * s->mul;
    s->rhop = s->rn / 4;
    s->rbins = s->rn / 2 + 1;
    s->tw_n = 65536 * s->mul;
    s->rlen = (uint32_t)(131072 * s->mul);
    s->slot_len = (int)(RATA_SAT_SLOT_S * (float)sr);
    const size_t b = (size_t)s->rbins;
    for (int i = 0; i < 4; ++i) s->ring[i] = (float*)calloc(s->rlen, sizeof(float));
    s->nwin = (float*)malloc((size_t)s->nn * sizeof(float));
    s->rwin = (float*)malloc((size_t)s->rn * sizeof(float));
    s->twc = (float*)malloc((size_t)s->tw_n / 2u * sizeof(float));
    s->tws = (float*)malloc((size_t)s->tw_n / 2u * sizeof(float));
    s->re = (float*)malloc((size_t)s->tw_n * sizeof(float));
    s->im = (float*)malloc((size_t)s->tw_n * sizeof(float));
    s->X = (Cpx*)malloc(b * DIM * sizeof(Cpx));
    s->A = (Cpx*)malloc(b * (DIM * (DIM + 1) / 2) * sizeof(Cpx));
    s->B = (Cpx*)malloc(b * 2 * DIM * sizeof(Cpx));
    s->H = (Cpx*)malloc(b * 2 * DIM * sizeof(Cpx));
    s->pe = (float*)malloc(b * sizeof(float));
    s->py = (float*)malloc(b * sizeof(float));
    s->pn = (float*)malloc(b * sizeof(float));
    s->yy = (float*)malloc(b * 2 * sizeof(float));
    if (!s->ring[0] || !s->ring[1] || !s->ring[2] || !s->ring[3] || !s->nwin || !s->rwin || !s->twc || !s->tws || !s->re || !s->im ||
        !s->X || !s->A || !s->B || !s->H || !s->pe || !s->py || !s->pn || !s->yy) {
        rata_sat_destroy(s);
        return NULL;
    }
    for (int k = 0; k < s->tw_n / 2; ++k) {
        s->twc[k] = (float)cos(PI2 * k / s->tw_n);
        s->tws[k] = (float)-sin(PI2 * k / s->tw_n);
    }
    for (int i = 0; i < s->nn; ++i) {        /* 4-term Blackman-Harris: -92 dB beside a partial */
        double a = PI2 * i / s->nn;
        s->nwin[i] = (float)(0.35875 - 0.48829 * cos(a) + 0.14128 * cos(2.0 * a) - 0.01168 * cos(3.0 * a));
    }
    for (int i = 0; i < s->rn; ++i) s->rwin[i] = (float)(0.5 - 0.5 * cos(PI2 * i / s->rn));
    for (int p = 0; p < TP_PH; ++p) {
        double sum = 0.0;
        for (int j = 0; j < TP_TAPS; ++j) {
            double t = (double)(j - TP_TAPS / 2 + 1) - (double)p / TP_PH;
            double w = 0.5 + 0.5 * cos(PI2 * t / (TP_TAPS + 1));
            double v = fabs(t) < 1e-9 ? 1.0 : sin(PI2 * 0.5 * t) / (PI2 * 0.5 * t);
            s->tp_h[p][j] = (float)(v * w);
            sum += v * w;
        }
        for (int j = 0; j < TP_TAPS; ++j) s->tp_h[p][j] = (float)(s->tp_h[p][j] / sum);
    }
    rata_sat_reset(s);
    return s;
}

void rata_sat_destroy(RataSat* s)
{
    if (!s) return;
    for (int i = 0; i < 4; ++i) free(s->ring[i]);
    free(s->nwin); free(s->rwin); free(s->twc); free(s->tws); free(s->re); free(s->im);
    free(s->X); free(s->A); free(s->B); free(s->H); free(s->pe); free(s->py); free(s->pn); free(s->yy);
    free(s);
}

static void ref_restart(RataSat* s)
{
    const size_t b = (size_t)s->rbins;
    memset(s->X, 0, b * DIM * sizeof(Cpx));
    memset(s->A, 0, b * (DIM * (DIM + 1) / 2) * sizeof(Cpx));
    memset(s->B, 0, b * 2 * DIM * sizeof(Cpx));
    memset(s->H, 0, b * 2 * DIM * sizeof(Cpx));
    memset(s->yy, 0, b * 2 * sizeof(float));
    memset(s->pe, 0, b * sizeof(float));
    memset(s->py, 0, b * sizeof(float));
    memset(s->lv_e, 0, sizeof(s->lv_e));
    memset(s->lv_y, 0, sizeof(s->lv_y));
    memset(s->lv_w, 0, sizeof(s->lv_w));
    s->nw = s->ne_w = 0.0f;
    s->solve_at = 0;
    s->warm = TAPS;
    memset(s->lpast, 0, sizeof(s->lpast));
    s->dist_db = s->onset_db = -200.0f;
}

static void cur_clear(RataSat* s)
{
    memset(&s->cur, 0, sizeof(s->cur));
    s->cur.alias_db = s->cur.travel_db = s->cur.dist_db = s->cur.peak_db = -200.0f;
    s->c_clip = s->c_over = s->c_click = s->c_gap = s->c_lev = s->c_len = s->c_smp = s->c_tp = s->c_clipn = s->c_trav = 0.0f;
}

void rata_sat_reset(RataSat* s)
{
    if (!s) return;
    memset(s->buf, 0, sizeof(s->buf));
    s->fill = 0;
    for (int i = 0; i < 4; ++i) memset(s->ring[i], 0, s->rlen * sizeof(float));
    s->rpos = 0; s->total = 0;
    memset(s->dc, 0, sizeof(s->dc));
    memset(s->lp, 0, sizeof(s->lp));
    s->last_over[0] = s->last_over[1] = s->last_click = 1.0f;
    s->pend_click = 0.0f;
    s->quiet_run[0] = s->quiet_run[1] = 0.0f;
    cur_clear(s);
    for (int i = 0; i < RATA_SAT_SLOTS; ++i) s->slot[i] = s->cur;
    memset(s->ev_clip, 0, sizeof(s->ev_clip)); memset(s->ev_over, 0, sizeof(s->ev_over));
    memset(s->ev_click, 0, sizeof(s->ev_click)); memset(s->ev_gap, 0, sizeof(s->ev_gap));
    memset(s->ev_lev, 0, sizeof(s->ev_lev)); memset(s->ev_len, 0, sizeof(s->ev_len));
    memset(s->ev_smp, 0, sizeof(s->ev_smp)); memset(s->ev_tp, 0, sizeof(s->ev_tp));
    s->head = 0; s->slot_n = 0; s->n_cnt = 0;
    s->f0 = s->f0_prev = 0.0f; s->alias_db = -200.0f; s->alias_hz = s->trav_hz = 0.0f; s->held = 0;
    s->has_ref = false; s->ref_idle = 10.0f; s->rcnt = 0;
    s->dly = 0; s->have_dly = 0; s->search_cnt = 0;
    memset(s->pn, 0, (size_t)s->rbins * sizeof(float));
    s->nn_w = 0.0f;
    ref_restart(s);
}

/* ---- Time domain ---- */

/* Clipped tops: a straight, nearly level piece between two corners. A rounded top bends the same
   everywhere; one that was cut bends only where the cut begins and ends, also after a DC blocker or
   a change of level. */
static void find_clips(RataSat* s, int c, float ref_peak)
{
    const float* x = s->buf[c];
    const int a = PRE, b = PRE + BLK;
    const float floor_ = ref_peak * 0.1f > 0.01f ? ref_peak * 0.1f : 0.01f;
    float side[2] = { 0.0f, 0.0f };                                    /* the highest on each side of zero */
    for (int i = PRE - 512; i < PRE + BLK + 256; ++i) { float v = x[i]; if (v > side[0]) side[0] = v; if (-v > side[1]) side[1] = -v; }
    for (int i = a; i < b; ++i) {
        const float v = fabsf(x[i]);
        if (v < floor_ || v < 0.97f * side[x[i] < 0.0f]) continue;
        const float tol = 4e-5f + 5e-5f * v;                           /* a step of 16 bits, and rounding */
        const float sg = x[i] < 0.0f ? -1.0f : 1.0f;
        const float d0 = sg * (x[i + 1] - x[i]);
        if (fabsf(d0) > 0.004f * v + tol) continue;
        int   e = i + 1;
        float bend = 0.0f;
        while (e < b + POST - 4) {
            float dd = fabsf(sg * (x[e + 1] - x[e]) - d0);
            float tot = fabsf(sg * (x[e + 1] - x[i]) - d0 * (float)(e + 1 - i));
            if (dd > 1.5f * tol || tot > 2.0f * tol) break;
            if (dd > bend) bend = dd;
            ++e;
        }
        const int n = e - i + 1;
        if (n < 3 || (n == 3 && fabsf(d0) > tol)) continue;
        /* Corners: how sharply it turns down on both sides */
        const float k0 = d0 - sg * (x[i] - x[i - 1]), k1 = sg * (x[e + 1] - x[e]) - d0;
        const float need = 8.0f * (bend + tol);
        if (k0 < 0.0f && k1 < 0.0f && -k0 > need && -k1 > need) {
            s->c_clip += 1.0f;
            s->c_clipn += (float)n;
            s->c_lev += db20(v);
            if ((float)n > s->c_len) s->c_len = (float)n;
        }
        i = e;
    }
}

static void find_peaks(RataSat* s, int c, float ceiling)
{
    const float* x = s->buf[c] + PRE;
    for (int i = 0; i < BLK; ++i) {
        float v = fabsf(x[i]), w = fabsf(x[i + 1]), top = v;
        if (v > s->c_smp) s->c_smp = v;
        if ((v > w ? v : w) > 0.5f * ceiling) {
            const float* t = x + i - TP_TAPS / 2 + 1;
            for (int p = 1; p < TP_PH; ++p) {
                float y = 0.0f;
                for (int j = 0; j < TP_TAPS; ++j) y += t[j] * s->tp_h[p][j];
                y = fabsf(y);
                if (y > top) top = y;
            }
        }
        if (top > s->c_tp) s->c_tp = top;
        s->last_over[c] += 1.0f / (float)s->sr;
        if (top > ceiling * 1.0001f) {
            if (s->last_over[c] > 0.001f) s->c_over += 1.0f;
            s->last_over[c] = 0.0f;
        }
    }
}

/* Clicks: what twelve samples of the past did not announce, alone in its surroundings. The attack of
   a drum is also a surprise, but the sound after it stays surprising; a click is over at once. The
   pulses of a voice or a saw wave come back, so a click must also stand well above its neighbours. */
static void find_clicks(RataSat* s, int c)
{
    const float* x = s->buf[c];
    const int len = PRE + BLK + POST;
    double r[LPC + 1], a[LPC + 1], e;
    for (int k = 0; k <= LPC; ++k) {
        double v = 0.0;
        for (int i = k; i < len; ++i) v += (double)x[i] * x[i - k];
        r[k] = v;
    }
    if (r[0] < 1e-7 * len) return;
    r[0] *= 1.0 + 1e-7;
    e = r[0];
    memset(a, 0, sizeof(a));
    for (int m = 1; m <= LPC; ++m) {
        double k = r[m], t[LPC + 1];
        for (int j = 1; j < m; ++j) k -= a[j] * r[m - j];
        k /= e;
        memcpy(t, a, sizeof(t));
        a[m] = k;
        for (int j = 1; j < m; ++j) a[j] = t[j] - k * t[m - j];
        e *= 1.0 - k * k;
        if (e <= 0.0) return;
    }
    static float q[PRE + BLK + POST];
    for (int i = 0; i < LPC; ++i) q[i] = 0.0f;
    for (int i = LPC; i < len; ++i) {
        double v = x[i];
        for (int k = 1; k <= LPC; ++k) v -= a[k] * x[i - k];
        q[i] = (float)fabs(v);
    }
    static float hf[PRE + BLK + POST];
    hf[0] = hf[1] = hf[2] = hf[len - 1] = hf[len - 2] = hf[len - 3] = 0.0f;
    for (int i = 3; i < len - 3; ++i)         /* the top octave: sixth difference */
        hf[i] = fabsf(20.0f * x[i] - 15.0f * (x[i - 1] + x[i + 1]) + 6.0f * (x[i - 2] + x[i + 2]) - (x[i - 3] + x[i + 3])) * (1.0f / 20.0f);
    const float peak = s->c_smp;
    for (int i = PRE; i < PRE + BLK; ++i) {
        const float v = q[i];
        if (v < 1e-3f || v < 0.004f * peak) continue;
        bool top = true;
        for (int j = i - 48; j <= i + 48 && top; ++j) if (q[j] > v) top = false;
        if (!top) continue;
        double before = 1e-12, after = 1e-12;
        float  other = 0.0f, oh = 0.0f, vh = 0.0f;
        for (int j = i - 3; j <= i + 3; ++j) if (hf[j] > vh) vh = hf[j];
        for (int j = i - 960; j < i - 48; ++j) { before += (double)q[j] * q[j]; if (q[j] > other) other = q[j]; if (hf[j] > oh) oh = hf[j]; }
        for (int j = i + 48; j < i + 960; ++j) { after += (double)q[j] * q[j]; if (q[j] > other) other = q[j]; if (hf[j] > oh) oh = hf[j]; }
        before /= 912.0; after /= 912.0;
        if ((double)v * v < 400.0 * before || (double)v * v < 400.0 * after || after > 6.0 * before || v < 3.0f * other || vh < 8.0f * oh) continue;
        if (s->last_click < 0.0f || s->last_click > 0.002f) s->c_click += 1.0f;
        s->last_click = 0.0f;
        i += 48;
    }
}

/* Gaps: exact zeros, short, with sound right before and after */
static void find_gaps(RataSat* s)
{
    const float *l = s->buf[0] + PRE, *r = s->buf[1] + PRE;
    for (int i = 0; i < BLK; ++i) {
        const bool z = fabsf(l[i]) < 1e-9f && fabsf(r[i]) < 1e-9f;
        if (z) { s->quiet_run[0] += 1.0f; continue; }
        if (s->quiet_run[0] >= 16.0f && s->quiet_run[0] < 0.1f * (float)s->sr && s->quiet_run[1] > 3e-3f) {
            double e = 0.0;
            for (int j = i; j < i + 200; ++j) e += (double)l[j] * l[j] + (double)r[j] * r[j];
            if (e / 200.0 > 1e-5) s->c_gap += 1.0f;
        }
        if (s->quiet_run[0] > 0.0f) s->quiet_run[1] = 0.0f;
        s->quiet_run[0] = 0.0f;
        float m = fabsf(l[i]) > fabsf(r[i]) ? fabsf(l[i]) : fabsf(r[i]);
        s->quiet_run[1] = m > s->quiet_run[1] ? m : s->quiet_run[1] * 0.999f;
    }
}

/* Cone: below the lowest note of the speaker it moves as far as the voltage says, above it less and
   less. 0 dB: a full-scale tone down there. */
static void cone(RataSat* s, float hz)
{
    const float w = 2.0f * sinf((float)(0.5 * PI2) * hz / (float)s->sr), q = 1.0f / 0.8f;
    for (int c = 0; c < 2; ++c) {
        const float* x = s->buf[c] + PRE;
        float lo = s->lp[c][0], bd = s->lp[c][1], m = s->c_trav;
        double dc = s->dc[c];
        const double kd = 1.0 / (0.5 * s->sr);
        for (int i = 0; i < BLK; ++i) {
            lo += w * bd;
            bd += w * (x[i] - lo - q * bd);
            float v = fabsf(lo);
            if (v > m) m = v;
            dc += kd * (x[i] - dc);
        }
        s->lp[c][0] = lo + 1e-20f; s->lp[c][1] = bd; s->c_trav = m; s->dc[c] = dc;
    }
}

static void slot_end(RataSat* s, const RataSatParams* p)
{
    const uint32_t k = s->head % RATA_SAT_SLOTS;
    s->cur.clip      = s->c_clipn / (float)(2 * s->slot_len);
    s->cur.over_db   = s->c_over > 0.0f ? db20(s->c_tp) - p->ceiling_db : 0.0f;
    s->cur.click     = s->c_click + s->c_gap;
    s->cur.alias_db  = s->held ? s->alias_db : -200.0f;
    s->cur.travel_db = db20(s->c_trav);
    s->cur.dist_db   = s->has_ref && s->nw > 30.0f ? s->cur.dist_db : -200.0f;
    s->cur.peak_db   = db20(s->c_tp > s->c_smp ? s->c_tp : s->c_smp);
    s->slot[k] = s->cur;
    s->ev_clip[k] = s->c_clip; s->ev_over[k] = s->c_over; s->ev_click[k] = s->c_click; s->ev_gap[k] = s->c_gap;
    s->ev_lev[k] = s->c_lev; s->ev_len[k] = s->c_len; s->ev_smp[k] = s->c_smp; s->ev_tp[k] = s->c_tp;
    s->head++;
    cur_clear(s);
}

static void block(RataSat* s, const RataSatParams* p)
{
    const float ceiling = powf(10.0f, p->ceiling_db / 20.0f);
    float pk = 0.0f;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < PRE + BLK + POST; ++i) { float v = fabsf(s->buf[c][i]); if (v > pk) pk = v; }
    for (int c = 0; c < 2; ++c) {
        find_clips(s, c, pk);
        find_peaks(s, c, ceiling);
        find_clicks(s, c);
    }
    s->last_click += (float)BLK / (float)s->sr;
    find_gaps(s);
    cone(s, p->speaker_hz);
    s->slot_n += BLK;
    if (s->slot_n >= s->slot_len) { s->slot_n -= s->slot_len; slot_end(s, p); }
}

/* ---- A held note: partials where no harmonic belongs ---- */

typedef struct Pk { float hz, p; bool used; } Pk;

static float comb_score(const Pk* v, int n, float f0, float nyq, float tol, double* kf, double* kk, float* got)
{
    double num = 0.0, den = 0.0;
    float  e = 0.0f, miss = 0.0f;
    for (int i = 0; i < n; ++i) {
        float k = floorf(v[i].hz / f0 + 0.5f);
        if (k >= 1.0f && fabsf(v[i].hz - k * f0) < tol + 0.0008f * v[i].hz) {
            num += (double)v[i].p * k * v[i].hz; den += (double)v[i].p * k * k; e += v[i].p;
        } else {
            miss += v[i].p;
        }
    }
    (void)nyq;
    *kf = num; *kk = den; *got = e;
    return e / (e + miss + 1e-20f);
}

static void held_note(RataSat* s, const RataSatParams* p)
{
    const int n = s->nn, h = n / 2;
    const float bin = (float)s->sr / (float)n;
    /* L and R in one transform; the powers are added */
    for (int i = 0; i < n; ++i) {
        uint32_t k = (s->rpos - (uint32_t)n + (uint32_t)i) & (s->rlen - 1u);
        s->re[i] = s->ring[0][k] * s->nwin[i];
        s->im[i] = s->ring[1][k] * s->nwin[i];
    }
    fft(s, s->re, s->im, n);
    static float pw[32768 + 1];
    const float nrm = 1.0f / (0.35875f * (float)n);                 /* a full-scale tone has 0 dB */
    double all = 0.0;
    for (int k = 1; k < h; ++k) {
        float a = s->re[k], b = s->im[k], c = s->re[n - k], d = s->im[n - k];
        pw[k] = 0.5f * nrm * nrm * (a * a + b * b + c * c + d * d) + 1e-24f;
        all += pw[k];
    }
    pw[0] = pw[h] = 1e-24f;
    /* Which low note pushes the cone */
    float best = 0.0f;
    const int top = (int)(4.0f * p->speaker_hz / bin);
    for (int k = (int)(15.0f / bin) + 1; k < top && k < h; ++k) {
        float f = (float)k * bin / p->speaker_hz, g = (1.0f - f * f) * (1.0f - f * f) + f * f / (0.8f * 0.8f);
        if (pw[k] / g > best) { best = pw[k] / g; s->trav_hz = (float)k * bin; }
    }

    s->held = 0; s->alias_db = -200.0f;
    if (all < 1e-7) { s->f0_prev = 0.0f; return; }
    /* Peaks, exact to a small part of a bin */
    static Pk v[MAXPK];
    int np = 0;
    float mx = 0.0f;
    for (int k = 4; k < h - 4; ++k) if (pw[k] > mx) mx = pw[k];
    const float lim = mx * 1e-9f > 1e-14f ? mx * 1e-9f : 1e-14f;
    for (int k = 5; k < h - 5 && np < MAXPK; ++k) {
        if (pw[k] < lim || pw[k] <= pw[k - 1] || pw[k] < pw[k + 1] || pw[k] < pw[k - 2] || pw[k] < pw[k + 2]) continue;
        /* a partial stands out from what is 5 bins away */
        if (pw[k] < 30.0f * pw[k - 5] && pw[k] < 30.0f * pw[k + 5]) continue;
        float l = logf(pw[k - 1]), c = logf(pw[k]), r = logf(pw[k + 1]), d = l - 2.0f * c + r;
        float x = d < -1e-9f ? 0.5f * (l - r) / d : 0.0f;
        v[np].hz = ((float)k + x) * bin; v[np].p = expf(c - 0.25f * (l - r) * x); v[np].used = false;
        ++np;
    }
    if (np < 3) { s->f0_prev = 0.0f; return; }
    /* Fundamental: one of the strongest partials divided by 1..8, the largest that explains the sound */
    int st[6], ns = 0;
    for (int q = 0; q < 6; ++q) {
        int b = -1;
        for (int i = 0; i < np; ++i) if (!v[i].used && v[i].hz < 5000.0f && (b < 0 || v[i].p > v[b].p)) b = i;
        if (b < 0) break;
        v[b].used = true; st[ns++] = b;
    }
    float f0 = 0.0f, sc0 = 0.0f;
    for (int q = 0; q < ns; ++q) {
        for (int d = 1; d <= 8; ++d) {
            float f = v[st[q]].hz / (float)d, g;
            if (f < 12.0f * bin || f < 35.0f) break;
            double a, b;
            float sc = comb_score(v, np, f, 0.0f, 1.5f * bin, &a, &b, &g);
            if (sc > sc0 + 0.02f || (sc > sc0 - 0.005f && f > f0 * 1.01f)) { if (sc > sc0) sc0 = sc; f0 = b > 0.0 ? (float)(a / b) : f; }
        }
    }
    if (f0 <= 0.0f || sc0 < 0.8f) { s->f0_prev = 0.0f; return; }
    /* Exact fundamental: first the low harmonics, then further and further up */
    for (int pass = 0; pass < 5; ++pass) {
        double a = 0.0, b = 0.0;
        const float upto = f0 * (float)(4 << pass);
        for (int i = 0; i < np; ++i) {
            float k = floorf(v[i].hz / f0 + 0.5f);
            if (v[i].hz > upto || k < 1.0f || fabsf(v[i].hz - k * f0) > 1.2f * bin) continue;
            double w = sqrt((double)v[i].p);
            a += w * k * v[i].hz; b += w * k * k;
        }
        if (b > 0.0) f0 = (float)(a / b);
    }
    const bool steady = s->f0_prev > 0.0f && fabsf(f0 - s->f0_prev) < 0.004f * f0;
    s->f0_prev = f0;
    if (!steady) return;
    s->f0 = f0; s->held = 1;

    /* A partial above half the sampling rate comes back at a place that only the sampling rate and
       the note decide: k f0 +- m sr. Few other things put sound exactly there. */
    const double fs = (double)s->sr;
    const float  tol = 0.6f * bin;
    double hit = 0.0, other = 0.0, harm = 0.0;
    float  hi = 0.0f;
    int    hits = 0, cand = 0;
    double th[6];
    int    nth = 0;
    for (int m = 1; m <= 3; ++m) {
        double t = fmod(m * fs, f0);
        if (t > 4.0 * bin && f0 - t > 4.0 * bin) { th[nth++] = t; th[nth++] = f0 - t; }
    }
    if (!nth) return;                           /* the folded partials fall on the harmonics: not audible as rasp */
    for (int i = 0; i < np; ++i) {
        double r = fmod(v[i].hz, f0), d = r < f0 - r ? r : f0 - r;
        if (d < 3.5 * bin) { harm += v[i].p; continue; }
        if (v[i].hz < 1.5f * f0 || v[i].hz > 18000.0f) { other += v[i].p; continue; }
        ++cand;
        bool in = false;
        for (int t = 0; t < nth && !in; ++t) in = fabs(r - th[t]) < tol;
        if (in) { hit += v[i].p; ++hits; if (v[i].p > hi) { hi = v[i].p; s->alias_hz = v[i].hz; } }
        else other += v[i].p;
    }
    /* By chance a few would be there as well */
    const double chance = nth * 2.0 * tol / (f0 - 7.0 * bin > 2.0f * bin ? f0 - 7.0 * bin : 2.0 * bin);
    if (hits >= 4 && (double)hits > 3.0 * chance * cand && hits > 2 * chance * cand + 3.0 && hit > 1.0 * other * chance)
        s->alias_db = db10(hit / (harm + hit + other));
}

/* ---- Reference: what no filter, delay or room explains ---- */

/* The delay between reference and sound, by the phase of their cross spectrum */
static bool find_delay(RataSat* s)
{
    const int n = s->tw_n, h = n / 2;
    if (s->total < (uint64_t)n) return false;
    /* sound: the newest half; reference: all of it */
    double er = 0.0, eo = 0.0;
    for (int i = 0; i < n; ++i) {
        uint32_t k = (s->rpos - (uint32_t)n + (uint32_t)i) & (s->rlen - 1u);
        float o = 0.5f * (s->ring[0][k] + s->ring[1][k]), r = 0.5f * (s->ring[2][k] + s->ring[3][k]);
        float w = (float)(0.5 - 0.5 * cos(PI2 * i / n));
        s->re[i] = o * w; s->im[i] = r * w;
        eo += (double)s->re[i] * s->re[i]; er += (double)s->im[i] * s->im[i];
    }
    if (er < 1e-8 * n || eo < 1e-9 * n) return false;
    fft(s, s->re, s->im, n);
    const int kb = (int)(12000.0 / s->sr * n), ka = (int)(60.0 / s->sr * n);
    s->re[0] = s->im[0] = s->re[h] = s->im[h] = 0.0f;
    for (int k = 1; k < h; ++k) {
        float a = s->re[k], b = s->im[k], c = s->re[n - k], d = s->im[n - k];
        float orr = 0.5f * (a + c), oi = 0.5f * (b - d), rr = 0.5f * (b + d), ri = 0.5f * (c - a);
        float xr = orr * rr + oi * ri, xi = oi * rr - orr * ri;
        float m = k < ka || k > kb ? 0.0f : 1.0f / (sqrtf(xr * xr + xi * xi) + 1e-12f);
        xr *= m; xi *= m;
        s->re[k] = xr; s->im[k] = -xi; s->re[n - k] = xr; s->im[n - k] = xi;   /* conjugate: the inverse by a forward transform */
    }
    fft(s, s->re, s->im, n);
    const int lo = -(int)(0.1 * s->sr), hi = (int)(0.6 * s->sr);
    float best = 0.0f;
    double sum = 0.0;
    int at = 0;
    for (int t = lo; t <= hi; ++t) {
        float v = fabsf(s->re[t < 0 ? t + n : t]);
        sum += (double)v * v;
        if (v > best) { best = v; at = t; }
    }
    if ((double)best * best < 60.0 * sum / (hi - lo + 1)) return false;
    /* a filter starts a little before its main peak: one frame of the past of the delay is kept */
    s->dly = at - s->rhop;
    return true;
}

static void solve_bin(RataSat* s, int k)
{
    struct { double r, i; } L[DIM][DIM], w[DIM];
    const Cpx* A = s->A + (size_t)k * (DIM * (DIM + 1) / 2);
    double tr = 0.0;
    for (int i = 0, q = 0; i < DIM; ++i) for (int j = 0; j <= i; ++j, ++q) { L[i][j].r = A[q].r; L[i][j].i = A[q].i; if (i == j) tr += A[q].r; }
    const double load = 3e-7 * tr / DIM + 1e-14;
    for (int i = 0; i < DIM; ++i) {
        for (int j = 0; j <= i; ++j) {
            double r = L[i][j].r + (i == j ? load : 0.0), m = L[i][j].i;
            for (int t = 0; t < j; ++t) {
                r -= L[i][t].r * L[j][t].r + L[i][t].i * L[j][t].i;
                m -= L[i][t].i * L[j][t].r - L[i][t].r * L[j][t].i;
            }
            if (i == j) { L[i][i].r = r > load ? sqrt(r) : sqrt(load); L[i][i].i = 0.0; }
            else { double d = 1.0 / L[j][j].r; L[i][j].r = r * d; L[i][j].i = m * d; }
        }
    }
    double err = 0.0, all = 0.0;
    for (int o = 0; o < 2; ++o) {
        const Cpx* b = s->B + ((size_t)k * 2 + (size_t)o) * DIM;
        Cpx* H = s->H + ((size_t)k * 2 + (size_t)o) * DIM;
        for (int i = 0; i < DIM; ++i) {
            double r = b[i].r, m = b[i].i;
            for (int t = 0; t < i; ++t) { r -= L[i][t].r * w[t].r - L[i][t].i * w[t].i; m -= L[i][t].r * w[t].i + L[i][t].i * w[t].r; }
            w[i].r = r / L[i][i].r; w[i].i = m / L[i][i].r;
        }
        for (int i = DIM - 1; i >= 0; --i) {
            double r = w[i].r, m = w[i].i;
            for (int t = i + 1; t < DIM; ++t) { r -= L[t][i].r * w[t].r + L[t][i].i * w[t].i; m -= L[t][i].r * w[t].i - L[t][i].i * w[t].r; }
            w[i].r = r / L[i][i].r; w[i].i = m / L[i][i].r;
        }
        for (int i = 0; i < DIM; ++i) { H[i].r = (float)w[i].r; H[i].i = (float)w[i].i; }
        double q = 0.0;
        for (int i = 0; i < DIM; ++i) q += b[i].r * w[i].r + b[i].i * w[i].i;
        const double y = s->yy[2 * k + o];
        err += y > q ? y - q : 0.0;
        all += y;
    }
    /* a fit with DIM unknowns explains a part by chance; overlapping frames count as about 0.4 */
    const double neff = 0.4 * s->nw;
    s->pe[k] = (float)(err * (neff > 2.0 * DIM ? neff / (neff - DIM) : 2.0));
    s->py[k] = (float)all;
}

static void ref_frame(RataSat* s)
{
    const int n = s->rn, B = s->rbins;
    static float xr[2][8193 * 2], xi[2][8193 * 2];
    double pr = 0.0, po = 0.0;
    /* a negative delay: the sound is taken late instead */
    const int dr = s->dly > 0 ? s->dly : 0, dout = s->dly < 0 ? -s->dly : 0;
    for (int q = 0; q < 2; ++q) {
        const uint32_t back = (uint32_t)n + (uint32_t)(q ? dr : dout);
        float* re = xr[q]; float* im = xi[q];
        float* z = s->re; float* y = s->im;
        for (int i = 0; i < n; ++i) {
            uint32_t k = (s->rpos - back + (uint32_t)i) & (s->rlen - 1u);
            z[i] = s->ring[q * 2][k] * s->rwin[i]; y[i] = s->ring[q * 2 + 1][k] * s->rwin[i];
        }
        fft(s, z, y, n);
        for (int k = 0; k < B; ++k) {
            int m = (n - k) & (n - 1);
            float a = z[k], b = y[k], c = z[m], d = y[m];
            re[2 * k] = 0.5f * (a + c); im[2 * k] = 0.5f * (b - d);        /* L */
            re[2 * k + 1] = 0.5f * (b + d); im[2 * k + 1] = 0.5f * (c - a); /* R */
        }
    }
    for (int k = 2; k < B; ++k) {
        for (int c = 0; c < 2; ++c) {
            po += (double)xr[0][2 * k + c] * xr[0][2 * k + c] + (double)xi[0][2 * k + c] * xi[0][2 * k + c];
            pr += (double)xr[1][2 * k + c] * xr[1][2 * k + c] + (double)xi[1][2 * k + c] * xi[1][2 * k + c];
        }
    }
    /* Hann, both sides of the spectrum, two channels: back to the mean power of a sample */
    const double nrm = 2.0 / (0.375 * (double)n * n) * 0.5;
    const double lr_ms = pr * nrm, lo_ms = po * nrm;
    double lmax = lr_ms;                        /* the loudest that may still sound */
    for (int i = TAPS - 1; i > 0; --i) { s->lpast[i] = s->lpast[i - 1]; if (s->lpast[i] > lmax) lmax = s->lpast[i]; }
    s->lpast[0] = lr_ms;
    /* Nothing is being played: what sounds is the noise of the room */
    if (lr_ms < 1e-8) {
        s->ref_idle += (float)s->rhop / (float)s->sr;
        for (int k = 0; k < B; ++k) memmove(s->X + (size_t)k * DIM + 2, s->X + (size_t)k * DIM, (DIM - 2) * sizeof(Cpx));
        for (int k = 0; k < B; ++k) s->X[(size_t)k * DIM] = s->X[(size_t)k * DIM + 1] = (Cpx){ 0.0f, 0.0f };
        if (s->ref_idle > 0.7f) {
            s->nn_w = s->nn_w < 60.0f ? s->nn_w + 1.0f : 60.0f;
            for (int k = 0; k < B; ++k) {
                float e = xr[0][2 * k] * xr[0][2 * k] + xi[0][2 * k] * xi[0][2 * k] + xr[0][2 * k + 1] * xr[0][2 * k + 1] + xi[0][2 * k + 1] * xi[0][2 * k + 1];
                s->pn[k] += (e - s->pn[k]) / s->nn_w;
            }
        }
        return;
    }
    s->ref_idle = 0.0f;
    if (!s->have_dly) return;
    if (s->warm > 0) {
        --s->warm;
        for (int k = 0; k < B; ++k) {
            Cpx* X = s->X + (size_t)k * DIM;
            memmove(X + 2, X, (DIM - 2) * sizeof(Cpx));
            X[0] = (Cpx){ xr[1][2 * k], xi[1][2 * k] };
            X[1] = (Cpx){ xr[1][2 * k + 1], xi[1][2 * k + 1] };
        }
        return;
    }

    const float life = 5.0f * (float)s->sr / (float)s->rhop;            /* frames remembered: 5 s */
    s->nw = s->nw + 1.0f < life ? s->nw + 1.0f : life;
    const float g = 1.0f / s->nw;
    double fe = 0.0, fy = 0.0, bc = 0.0, bp = 0.0, by = 0.0, bn = 0.0;
    int band = 8;
    const bool known = s->nw > 3.0f * DIM;
    if (known) s->ne_w = s->ne_w + 1.0f < life ? s->ne_w + 1.0f : life;
    for (int k = 0; k < B; ++k) {
        Cpx* X = s->X + (size_t)k * DIM;
        memmove(X + 2, X, (DIM - 2) * sizeof(Cpx));
        X[0] = (Cpx){ xr[1][2 * k], xi[1][2 * k] };
        X[1] = (Cpx){ xr[1][2 * k + 1], xi[1][2 * k + 1] };

        for (int o = 0; o < 2; ++o) {
            const float yr = xr[0][2 * k + o], yi = xi[0][2 * k + o];
            if (known) {
                const Cpx* w = s->H + ((size_t)k * 2 + (size_t)o) * DIM;
                float pr_ = 0.0f, pi_ = 0.0f;
                for (int i = 0; i < DIM; ++i) { pr_ += w[i].r * X[i].r - w[i].i * X[i].i; pi_ += w[i].r * X[i].i + w[i].i * X[i].r; }
                bc += pr_ * yr + pi_ * yi;
                bp += pr_ * pr_ + pi_ * pi_;
                by += yr * yr + yi * yi;
            }
            s->yy[2 * k + o] += g * (yr * yr + yi * yi - s->yy[2 * k + o]);
            Cpx* b = s->B + ((size_t)k * 2 + (size_t)o) * DIM;
            for (int i = 0; i < DIM; ++i) {
                b[i].r += g * (yr * X[i].r + yi * X[i].i - b[i].r);
                b[i].i += g * (yi * X[i].r - yr * X[i].i - b[i].i);
            }
        }
        Cpx* A = s->A + (size_t)k * (DIM * (DIM + 1) / 2);
        for (int i = 0, q = 0; i < DIM; ++i) {
            for (int j = 0; j <= i; ++j, ++q) {          /* conj(Xi) Xj, so that A w = b */
                A[q].r += g * (X[i].r * X[j].r + X[i].i * X[j].i - A[q].r);
                A[q].i += g * (X[i].r * X[j].i - X[i].i * X[j].r - A[q].i);
            }
        }
        if (known) {
            /* The level may follow the sound (a compressor): each half octave with its own gain */
            bn += s->pn[k];
            if (k + 1 >= band || k + 1 == B) {
                double gain = bp > 0.0 ? bc / bp : 0.0, e = by - gain * bc;
                if (k >= 2) { fe += e > bn ? e - bn : 0.0; fy += by; }
                bc = bp = by = bn = 0.0;
                band = (int)(1.41f * (float)(k + 1)) + 2;
            }
        }
    }
    /* A part of the bins each time: no spikes */
    const int parts = s->nw < 4.0f * DIM ? 4 : 12;
    for (int k = s->solve_at; k < B; k += parts) solve_bin(s, k);
    s->solve_at = (s->solve_at + 1) % parts;

    if (known && lo_ms > 1e-9 && s->ne_w > 12.0f) {
        float d = db10(fe / (fy + 1e-20));
        if (d > s->cur.dist_db) s->cur.dist_db = d;
        /* by the level that came in (peak of a tone with this power) */
        int l = RATA_SAT_LEVELS - 1 + (int)floorf((db10(2.0 * lmax) + 1.5f) / 3.0f);
        if (l >= RATA_SAT_LEVELS) l = RATA_SAT_LEVELS - 1;
        if (l >= 0) {
            s->lv_w[l] = s->lv_w[l] < 200.0f ? s->lv_w[l] + 1.0f : 200.0f;
            s->lv_e[l] += ((float)fe - s->lv_e[l]) / s->lv_w[l];
            s->lv_y[l] += ((float)fy - s->lv_y[l]) / s->lv_w[l];
        }
    }
}

static void ref_totals(RataSat* s)
{
    double e = 0.0, y = 0.0;
    for (int k = 2; k < s->rbins; ++k) {
        float v = s->pe[k] - s->pn[k];
        e += v > 0.0f ? v : 0.0f;
        y += s->py[k];
    }
    s->dist_db = s->ne_w > 30.0f && y > 0.0 ? db10(e / y) : -200.0f;
    /* Where it starts: the lowest level from which it is 6 dB above the quiet levels and stays there */
    s->onset_db = -200.0f;
    float base = 0.0f;
    bool  have = false;
    for (int l = 0; l < RATA_SAT_LEVELS; ++l) {
        if (s->lv_w[l] < 8.0f || s->lv_y[l] <= 0.0f) continue;
        float d = db10(s->lv_e[l] / s->lv_y[l]);
        if (!have) { base = d; have = true; continue; }
        if (d < base) base = d;
        if (d > base + 6.0f) { if (s->onset_db <= -200.0f) s->onset_db = -3.0f * (float)(RATA_SAT_LEVELS - 1 - l); }
        else s->onset_db = -200.0f;
    }
}

/* ---- In and out ---- */

void rata_sat_push(RataSat* s, const RataSatParams* p, const float* lr, const float* ref, uint32_t frames)
{
    if (!s || !p || !lr) return;
    if ((ref != NULL) != s->has_ref) {
        s->has_ref = ref != NULL;
        s->have_dly = 0; s->search_cnt = 0; s->nn_w = 0.0f; s->total = 0;
        memset(s->pn, 0, (size_t)s->rbins * sizeof(float));
        ref_restart(s);
    }
    for (uint32_t f = 0; f < frames; ++f) {
        float v[4] = { lr[2 * f], lr[2 * f + 1], ref ? ref[2 * f] : 0.0f, ref ? ref[2 * f + 1] : 0.0f };
        for (int i = 0; i < 4; ++i) {
            if (!isfinite(v[i])) v[i] = 0.0f;
            s->ring[i][s->rpos] = v[i];
        }
        s->rpos = (s->rpos + 1u) & (s->rlen - 1u);
        s->buf[0][PRE + POST + s->fill] = v[0];
        s->buf[1][PRE + POST + s->fill] = v[1];
        s->total++;
        if (++s->fill == BLK) {
            s->fill = 0;
            block(s, p);
            for (int c = 0; c < 2; ++c) memmove(s->buf[c], s->buf[c] + BLK, (PRE + POST) * sizeof(float));
        }
        if (++s->n_cnt >= s->n_hop) { s->n_cnt = 0; if (s->total >= (uint64_t)s->nn) held_note(s, p); }
        if (ref && ++s->rcnt >= s->rhop) {
            s->rcnt = 0;
            ref_frame(s);                       /* without a delay it only learns the noise */
            if (s->have_dly) {
                if ((++s->search_cnt & 15) == 0) ref_totals(s);
                /* the wrong place, or the path has changed: look again */
                if (s->search_cnt > 400 && s->dist_db > -3.0f) {
                    int old = s->dly;
                    if (find_delay(s) && abs(s->dly - old) > s->rn / 16) ref_restart(s);
                    s->search_cnt = 0;
                }
            } else if (++s->search_cnt >= 24) {
                s->search_cnt = 0;
                if (find_delay(s)) { s->have_dly = 1; ref_restart(s); }
            }
        }
    }
}

void rata_sat_view(const RataSat* s, RataSatView* o)
{
    if (!o) return;
    memset(o, 0, sizeof(*o));
    if (!s) return;
    float clips = 0.0f, lev = 0.0f, len = 0.0f, smp = 0.0f, tp = 0.0f, over = 0.0f, clk = 0.0f, gap = 0.0f, trav = -200.0f;
    uint32_t n = s->head < RECENT ? s->head : RECENT;
    for (uint32_t q = 0; q < n; ++q) {
        uint32_t k = (s->head - 1u - q) % RATA_SAT_SLOTS;
        clips += s->ev_clip[k]; lev += s->ev_lev[k]; over += s->ev_over[k]; clk += s->ev_click[k]; gap += s->ev_gap[k];
        if (s->ev_len[k] > len) len = s->ev_len[k];
        if (s->ev_smp[k] > smp) smp = s->ev_smp[k];
        if (s->ev_tp[k] > tp) tp = s->ev_tp[k];
        if (s->slot[k].travel_db > trav) trav = s->slot[k].travel_db;
    }
    const float per = 1.0f / ((float)(n < 20u ? 20u : n) * RATA_SAT_SLOT_S);
    if (clips < 3.0f) clips = 0.0f;                        /* one may be chance */
    o->clip_rate = clips * per;
    o->clip_db   = clips > 0.0f ? lev / clips : -200.0f;
    o->clip_ms   = clips > 0.0f ? len * 1000.0f / (float)s->sr : 0.0f;
    o->sample_db = db20(smp);
    o->true_db   = db20(tp);
    o->over_rate = over * per;
    o->click_rate = clk * per;
    o->gap_rate  = gap * per;
    o->travel_db = trav;
    o->travel_hz = s->trav_hz;
    o->dc_db     = db20(fabs(s->dc[0]) > fabs(s->dc[1]) ? fabs(s->dc[0]) : fabs(s->dc[1]));
    o->note      = s->held ? RATA_SAT_NOTE_HELD : RATA_SAT_NOTE_NONE;
    o->f0        = s->f0;
    o->alias_db  = s->held ? s->alias_db : -200.0f;
    o->alias_hz  = s->alias_hz;
    o->ref       = !s->has_ref ? RATA_SAT_REF_NONE : !s->have_dly ? RATA_SAT_REF_SEARCH : s->dist_db <= -200.0f ? RATA_SAT_REF_LEARN : s->dist_db > -4.0f ? RATA_SAT_REF_OTHER : RATA_SAT_REF_OK;
    o->delay_ms  = s->have_dly ? (float)(s->dly + s->rhop) * 1000.0f / (float)s->sr : 0.0f;
    o->dist_db   = s->dist_db;
    o->onset_db  = s->onset_db;
    o->slot      = s->slot;
    o->head      = s->head;
    const double nrm = 2.0 / (0.5 * s->rn * 0.5 * s->rn) * 1.0;     /* a full-scale tone has 0 dB */
    const float  bin = (float)s->sr / (float)s->rn;
    float top = -200.0f;
    for (int c = 0; c < RATA_SAT_COLS; ++c) {
        float a = 20.0f * powf(1000.0f, (float)c / RATA_SAT_COLS) / bin, b = 20.0f * powf(1000.0f, (float)(c + 1) / RATA_SAT_COLS) / bin;
        double y = 0.0, e = 0.0;
        int k0 = (int)ceilf(a), k1 = (int)ceilf(b);
        if (k1 <= k0) { k0 = (int)(0.5f * (a + b) + 0.5f); k1 = k0 + 1; }
        if (k0 < 1) k0 = 1;
        for (int k = k0; k < k1 && k < s->rbins; ++k) {
            float v = s->pe[k] - s->pn[k];
            y += s->py[k]; e += v > 0.0f ? v : 0.0f;
        }
        o->out_db[c] = k0 < s->rbins ? db10(y * nrm) : -200.0f;
        o->add_db[c] = k0 < s->rbins ? db10(e * nrm) : -200.0f;
        if (o->add_db[c] > top) { top = o->add_db[c]; o->dist_hz = rata_sat_col_hz(c); }
    }
    for (int l = 0; l < RATA_SAT_LEVELS; ++l)
        o->by_level[l] = s->lv_w[l] >= 8.0f && s->lv_y[l] > 0.0f ? db10(s->lv_e[l] / s->lv_y[l]) : -200.0f;
}
