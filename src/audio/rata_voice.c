/* Pitch follower. The sound is compared with itself at every distance up to 33 ms, on a copy at
 * about 12 kHz, where a voice keeps most of its energy and noise does not. The comparison is summed
 * over two periods of each distance: short for high notes, long for low ones. A path through the
 * possible pitches (best score so far, moves cost) chooses among them, so a drum hit or a noisy
 * moment does not break the line. The spectrum has a say too: the right pitch also explains its
 * peaks, half of it or double does not. The exact period is then measured at that place alone.
 *
 * Chords have no period to find: there the peaks of a longer spectrum vote for the shift that
 * puts them on the allowed notes. */
#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize,associative-math,no-signed-zeros,no-trapping-math")   /* sums in any order: four at a time */
#endif

#include "audio/rata_voice.h"
#include "audio/rata_fft.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI2     6.28318530717958647692f
#define BLK     16              /* samples a measurement, at the low rate */
#define RING    4096
#define LAGS    400             /* longest distance, at the low rate */
#define KMAX    32              /* blocks kept */
#define STEPS   36              /* pitches an octave on the path */
#define STATES  170
#define F_LOW   50.0f
#define FFTN    2048
#define FINE    9               /* distances around the period, for its exact length */
#define COMBN   1024
#define CENTS   240             /* votes of a chord: 5 cents each, one octave */

struct RataVoice {
    float    sr, dsr;
    int      dec;
    float   *fir, *fx;          /* low rate: filter and what came in, written twice */
    int      flen, fpos, dcnt;
    float    hp_x, hp_y, hp_y2, hp_x2;

    float    x[RING * 2];       /* at the low rate, written twice */
    double   cum;
    double   e[RING * 2];       /* running sum of x squared */
    uint32_t n;                 /* samples in */
    float    prod[KMAX][LAGS + 8];
    uint32_t blk;               /* blocks done */
    float    like[LAGS + 8];    /* resemblance at each distance */

    float    lo, hi;            /* period range, low rate */
    float    score[STATES], next[STATES], emit[STATES];
    float    centre[STATES + 1];/* distance of each pitch */
    float    conf, level;
    int      on_cnt, off_cnt, loud_cnt;
    bool     voiced, noise;
    float    period, lag;

    float    hist[CENTS];       /* votes by pitch, A = 0 */
    float    tonal;
    float    cwin[COMBN], pk[COMBN / 2 + 8];
    float    comb[STATES];       /* how well a row of harmonics at each pitch explains the spectrum */
    float    win[FFTN];
    float    tw[FFTN];          /* of both transforms */
    int      since_fft;
    float    re[FFTN], im[FFTN], mag[FFTN / 2 + 1];
};

RataVoice* rata_voice_create(uint32_t sr)
{
    RataVoice* v = (RataVoice*)calloc(1, sizeof(*v));
    if (!v) return NULL;
    if (sr < 8000u) sr = 48000u;
    v->sr  = (float)sr;
    v->dec = (int)(sr / 11000u);
    if (v->dec < 1) v->dec = 1;
    v->dsr  = v->sr / (float)v->dec;
    v->flen = 16 * v->dec + 1;
    v->fir  = (float*)calloc((size_t)v->flen, sizeof(float));
    v->fx   = (float*)calloc((size_t)v->flen * 2u, sizeof(float));
    if (!v->fir || !v->fx) { rata_voice_destroy(v); return NULL; }
    double sum = 0.0;
    const double fc = 0.40 / v->dec;
    for (int i = 0; i < v->flen; ++i) {
        double t = i - 0.5 * (v->flen - 1), u = (i + 0.5) / v->flen;
        double s = fabs(t) < 1e-9 ? 2.0 * fc : sin(6.283185307179586 * fc * t) / (3.141592653589793 * t);
        v->fir[i] = (float)(s * (0.5 - 0.5 * cos(6.283185307179586 * u)));
        sum += v->fir[i];
    }
    for (int i = 0; i < v->flen; ++i) v->fir[i] = (float)(v->fir[i] / sum);
    for (int s = 0; s <= STATES; ++s) v->centre[s] = v->dsr / (F_LOW * powf(2.0f, (float)s / STEPS));
    for (int i = 0; i < FFTN; ++i) v->win[i] = 0.5f - 0.5f * cosf(PI2 * ((float)i + 0.5f) / FFTN);
    for (int i = 0; i < COMBN; ++i) { float u = ((float)i + 0.5f) / COMBN; v->cwin[i] = u < 0.8f ? 0.5f - 0.5f * cosf(0.5f * PI2 * u / 0.8f) : 0.5f + 0.5f * cosf(0.5f * PI2 * (u - 0.8f) / (1.0f - 0.8f)); }
    rata_fft_table(v->tw, FFTN);
    rata_voice_range(v, 65.0f, 1100.0f);
    rata_voice_reset(v);
    return v;
}

void rata_voice_destroy(RataVoice* v)
{
    if (!v) return;
    free(v->fir);
    free(v->fx);
    free(v);
}

void rata_voice_reset(RataVoice* v)
{
    if (!v) return;
    memset(v->fx, 0, (size_t)v->flen * 2u * sizeof(float));
    v->fpos = v->dcnt = 0;
    v->hp_x = v->hp_y = v->hp_x2 = v->hp_y2 = 0.0f;
    memset(v->x, 0, sizeof(v->x));
    memset(v->e, 0, sizeof(v->e));
    memset(v->prod, 0, sizeof(v->prod));
    memset(v->like, 0, sizeof(v->like));
    memset(v->score, 0, sizeof(v->score));
    memset(v->hist, 0, sizeof(v->hist));
    memset(v->comb, 0, sizeof(v->comb));
    v->cum = 0.0;
    v->n = v->blk = 0u;
    v->conf = v->level = v->tonal = 0.0f;
    v->on_cnt = v->off_cnt = v->loud_cnt = v->since_fft = 0;
    v->voiced = false;
    v->noise  = true;
    v->period = v->sr / 200.0f;
    v->lag    = v->period;
}

void rata_voice_range(RataVoice* v, float lo_hz, float hi_hz)
{
    if (lo_hz < 55.0f) lo_hz = 55.0f;
    if (hi_hz > 1250.0f) hi_hz = 1250.0f;
    if (hi_hz < lo_hz * 1.5f) hi_hz = lo_hz * 1.5f;
    v->lo = v->dsr / hi_hz;
    v->hi = v->dsr / lo_hz;
}

uint32_t rata_voice_hop(const RataVoice* v)  { return (uint32_t)(BLK * v->dec); }
uint32_t rata_voice_left(const RataVoice* v) { return (uint32_t)(BLK * v->dec) - (v->n % BLK) * (uint32_t)v->dec - (uint32_t)v->dcnt; }

/* ---- Exact period: the resemblance near it, as a smooth curve, at its highest ---- */

static float between(const float* r, float t)
{
    float s = 0.0f, ws = 0.0f;
    for (int j = 0; j < FINE; ++j) {
        float d = t - (float)j, u = d / 4.6f;
        if (u <= -1.0f || u >= 1.0f) continue;
        float g = (fabsf(d) < 1e-5f ? 1.0f : sinf(0.5f * PI2 * d) / (0.5f * PI2 * d)) * (0.5f + 0.5f * cosf(0.5f * PI2 * u));
        s += g * r[j]; ws += g;
    }
    return s / ws;
}

static float fine_period(const RataVoice* v, float p, float* like, float* lag)
{
    /* Over several periods for high notes, where one is only a few samples */
    int k = (int)(40.0f / p);
    if (k < 1) k = 1;
    const int   c = (int)(p * (float)k + 0.5f), w = (int)(p * (float)k * (v->conf > 0.96f ? 1.0f : v->conf < 0.66f ? 1.0f + 3.0f : 1.0f + 10.0f * (0.96f - v->conf)) + 8.5f);
    const float* a = v->x + (v->n & (RING - 1)) + RING - w;
    float  r[FINE];
    double ea = 0.0;
    for (int i = 0; i < w; ++i) ea += (double)(a[i] * a[i]);
    for (int j = 0; j < FINE; ++j) {
        const float* b = a - (c + j - FINE / 2);
        float s = 0.0f, eb = 0.0f;
        for (int i = 0; i < w; ++i) { s += a[i] * b[i]; eb += b[i] * b[i]; }
        r[j] = s / (float)sqrt(ea * (double)eb + 1e-12);
    }
    int m = FINE / 2;
    for (int j = 1; j < FINE - 1; ++j) if (r[j] > r[m] && abs(j - FINE / 2) <= 2) m = j;
    /* Between samples: band-limited, then the top of a parabola through three of those */
    float best = -2.0f, at = (float)m, y[3];
    for (int q = -8; q <= 8; ++q) {
        float t = (float)m + (float)q / 8.0f, s = between(r, t);
        if (s > best) { best = s; at = t; }
    }
    for (int i = 0; i < 3; ++i) y[i] = between(r, at + (float)(i - 1) / 8.0f);
    float d = y[0] - 2.0f * y[1] + y[2];
    if (d < -1e-9f) { float o = 0.5f * (y[0] - y[2]) / d; at += (o > 1.0f ? 1.0f : o < -1.0f ? -1.0f : o) / 8.0f; }
    *like = best;
    const float l = (float)c + at - (float)(FINE / 2);
    *lag = 0.5f * ((float)w + l);
    return l / (float)k;
}

/* The same question to the spectrum: how well a row of harmonics explains its peaks */
static void harmonics(RataVoice* v)
{
    const float* x = v->x + (v->n & (RING - 1)) + RING - COMBN;
    for (int i = 0; i < COMBN; ++i) { v->re[i] = x[i] * v->cwin[i]; v->im[i] = 0.0f; }
    rata_fft(v->tw, FFTN, COMBN, v->re, v->im);
    float m[COMBN / 2 + 1], c[COMBN / 2 + 2];
    c[0] = 0.0f;
    for (int k = 0; k <= COMBN / 2; ++k) {
        m[k] = sqrtf(sqrtf(v->re[k] * v->re[k] + v->im[k] * v->im[k]));
        c[k + 1] = c[k] + m[k];
    }
    const float bin = v->dsr / COMBN;
    const int   w = (int)(180.0f / bin);
    for (int k = 0; k <= COMBN / 2; ++k) {                      /* above the surroundings */
        int a = k - w < 0 ? 0 : k - w, b = k + w > COMBN / 2 ? COMBN / 2 : k + w;
        float g = (float)(b - a + 1) * m[k] / (c[b + 1] - c[a] + 1e-9f) - 1.0f;
        v->pk[k] = g < 0.0f ? 0.0f : g > 2.0f ? 2.0f : g;
    }
    const int top = (int)(2600.0f / bin);
    float all = 1e-6f;
    for (int k = 2; k <= top; ++k) all += v->pk[k];
    for (int s = 0; s < STATES; ++s) {
        const float f = (float)COMBN / v->centre[s];
        float t = 0.0f, ws = 0.0f, own = 0.0f;
        for (int h = 1; h <= 24; ++h) {
            float q = f * (float)h;
            if (q > (float)top) break;
            float wt = 1.0f / sqrtf((float)h + 1.0f);
            int   i = (int)q;
            float u = q - (float)i, p = v->pk[i] + u * (v->pk[i + 1] - v->pk[i]);
            i = (int)(q + 0.5f);
            own += v->pk[i - 1] + v->pk[i] + v->pk[i + 1];
            q -= 0.5f * f; i = (int)q; u = q - (float)i;
            if (h <= 12) t += wt * (p - 0.5f * (v->pk[i] + u * (v->pk[i + 1] - v->pk[i])));
            if (h <= 12) ws += wt;
        }
        own /= all;
        v->comb[s] = ws > 0.0f ? t / ws + 0.5f * (own > 1.0f ? 1.0f : own) : 0.0f;
    }
}
/* ---- One measurement ---- */

static void measure(RataVoice* v)
{
    /* Products of the newest block with everything before it */
    const uint32_t at = v->n & (RING - 1);
    const float* restrict a = v->x + at + RING - BLK;
    float* restrict p = v->prod[v->blk % KMAX];
    memset(p, 0, sizeof(v->prod[0]));
    for (int i = 0; i < BLK; ++i) {
        const float g = a[i];
        const float* restrict b = a + i - LAGS;                 /* b[LAGS - l] is l samples before */
        for (int l = 0; l <= LAGS; ++l) p[l] += g * b[l];       /* stored from the longest distance down */
    }
    v->blk++;

    const double* e = v->e + at + RING;
    const double now = e[-1];
    for (int l = (int)(0.8f * v->dsr / 1250.0f); l <= LAGS; l += 1) {
        int kb = (2 * l) / BLK + 1;
        if (kb < 12) kb = 12;
        if (kb > KMAX) kb = KMAX;
        float s = 0.0f;
        for (int k = 1; k <= kb; ++k) s += v->prod[(v->blk - (uint32_t)k) % KMAX][LAGS - l];
        const int w = kb * BLK;
        double ea = now - e[-1 - w], eb = e[-1 - l] - e[-1 - l - w];
        v->like[l] = ea > 1e-9 && eb > 1e-9 ? s / (float)sqrt(ea * eb) : 0.0f;
    }
    const float lev = (float)sqrt(fmax(now - e[-1 - 8 * BLK], 0.0) / (8.0 * BLK));
    v->level = lev;

    if (v->blk & 1u) harmonics(v);
    /* The path */
    float top = 0.0f;
    for (int s = 0; s < STATES; ++s) if (v->score[s] > top) top = v->score[s];
    float bs = -1.0f;
    int   bi = 0;
    for (int s = 0; s < STATES; ++s) {
        const float c = v->centre[s];
        float g = 0.0f;
        if (c >= v->lo && c <= v->hi) {
            const float h = c * 0.0097f;                        /* half a step */
            int i0 = (int)ceilf(c - h), i1 = (int)floorf(c + h);
            if (i1 < i0) {                                      /* between two distances */
                int i = (int)c;
                float y0 = v->like[i - 1], y1 = v->like[i], y2 = v->like[i + 1], y3 = v->like[i + 2], t = c - (float)i;
                g = y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)));
            } else for (int i = i0; i <= i1; ++i) if (v->like[i] > g) g = v->like[i];
            if (g < 0.0f) g = 0.0f;
            else {                                              /* a low tone resembles itself at any short distance: only the tops count */
                int i = (int)(c * 0.94f), j = (int)(c * 1.06f) + 1;
                if (v->like[i] > g || v->like[j] > g) g *= 0.4f;
            }
            g = 0.85f * g + 0.8f * v->comb[s] - 0.028f * log2f(c / v->lo);                     /* two periods resemble as much as one */
        } else g = -0.5f;
        v->emit[s] = g;
        float from = v->score[s];
        for (int d = 1; d <= 3; ++d) {
            if (s >= d && v->score[s - d] - 0.06f * (float)d > from) from = v->score[s - d] - 0.06f * (float)d;
            if (s + d < STATES && v->score[s + d] - 0.06f * (float)d > from) from = v->score[s + d] - 0.06f * (float)d;
        }
        if (top - 1.1f > from) from = top - 1.1f;
        v->next[s] = 0.92f * from + g;
        if (v->next[s] > bs) { bs = v->next[s]; bi = s; }
    }
    memcpy(v->score, v->next, sizeof(v->score));

    const float c = v->centre[bi];
    int   i0 = (int)(c * 0.965f), i1 = (int)(c * 1.035f + 1.0f), bl = (int)(c + 0.5f);
    if (i0 < 2) i0 = 2;
    if (i1 > LAGS) i1 = LAGS;
    for (int i = i0; i <= i1; ++i) if (v->like[i] > v->like[bl]) bl = i;
    float like = 0.0f, lag = 0.0f, per = fine_period(v, (float)bl, &like, &lag);
    if (fabsf(per / c - 1.0f) > 0.08f) per = (float)bl;
    float cf = like > v->like[bl] ? 0.5f * (like + v->like[bl]) : like;
    if (v->like[(int)(c * 0.92f)] > v->like[bl] || (bl < LAGS - 1 && v->like[(int)(c * 1.08f) + 1] > v->like[bl])) cf = 0.0f;
    v->conf += 0.35f * (cf - v->conf);

    const bool loud = lev > 2.0e-4f;
    v->loud_cnt = loud ? v->loud_cnt + 1 : 0;
    if (!v->voiced) {
        v->on_cnt = loud && cf > 0.52f ? v->on_cnt + (cf > 0.85f ? 2 : 1) : 0;
        if (v->on_cnt >= 4 && v->loud_cnt >= 10) { v->voiced = true; v->off_cnt = 0; v->conf = cf; }
    } else {
        v->off_cnt = !loud || cf < 0.36f ? v->off_cnt + 1 : 0;
        if (v->off_cnt >= 3) { v->voiced = false; v->on_cnt = 0; }
    }
    v->noise = !loud || (v->conf < 0.30f && !v->voiced);
    if (cf > 0.36f || !v->voiced) {
        v->period = per * (float)v->dec;
        v->lag    = lag * (float)v->dec + 0.5f * (float)v->flen;
    }
}

bool rata_voice_feed(RataVoice* v, const float* mono, uint32_t n)
{
    bool done = false;
    for (uint32_t i = 0; i < n; ++i) {
        v->fx[v->fpos] = v->fx[v->fpos + v->flen] = mono[i];
        if (++v->fpos == v->flen) v->fpos = 0;
        if (++v->dcnt < v->dec) continue;
        v->dcnt = 0;
        const float* h = v->fx + v->fpos;
        float s = 0.0f;
        for (int k = 0; k < v->flen; ++k) s += v->fir[k] * h[k];
        /* Rumble out, and the lows down: a voice keeps its harmonics, noise and drums lose most */
        const float r = 1.0f - PI2 * 45.0f / v->dsr, r1 = expf(-PI2 * 500.0f / v->dsr);
        float y = s - v->hp_x + r1 * v->hp_y;
        v->hp_x = s; v->hp_y = y;
        float z = y - v->hp_x2 + r * v->hp_y2;
        v->hp_x2 = y; v->hp_y2 = z;
        if (!(fabsf(z) < 1e6f)) z = v->hp_y = v->hp_y2 = v->hp_x = v->hp_x2 = 0.0f;
        const uint32_t q = v->n & (RING - 1);
        v->x[q] = v->x[q + RING] = z;
        v->cum += (double)z * z;
        v->e[q] = v->e[q + RING] = v->cum;
        v->n++;
        if ((v->n & (RING - 1)) == 0u) {                        /* the running sum starts over: no loss of precision */
            double b = v->e[0];
            for (int k = 0; k < RING; ++k) v->e[k + RING] = v->e[k] -= b;
            v->cum -= b;
        }
        if (v->n % BLK == 0u) { measure(v); v->since_fft++; done = true; }
    }
    return done;
}

void rata_voice_info(const RataVoice* v, RataVoiceInfo* o)
{
    o->voiced = v->voiced; o->sure_noise = v->noise; o->period = v->period; o->lag = v->lag; o->conf = v->conf; o->level = v->level;
}

float rata_voice_repeat(const RataVoice* v, float lo, float hi, float* like)
{
    int a = (int)(lo / (float)v->dec), b = (int)(hi / (float)v->dec), m = 0;
    if (a < 12) a = 12;
    if (b > LAGS - 1) b = LAGS - 1;
    for (int i = a; i <= b; ++i) if (!m || v->like[i] > v->like[m]) m = i;
    if (!m) { if (like) *like = 0.0f; return lo; }
    if (like) *like = v->like[m];
    return (float)(m * v->dec);
}

/* ---- Chords ---- */

static void votes(RataVoice* v)
{
    const float* x = v->x + (v->n & (RING - 1)) + RING - FFTN;
    for (int i = 0; i < FFTN; ++i) { v->re[i] = x[i] * v->win[i]; v->im[i] = 0.0f; }
    rata_fft(v->tw, FFTN, FFTN, v->re, v->im);
    float sum = 0.0f, pk = 0.0f;
    for (int k = 0; k <= FFTN / 2; ++k) v->mag[k] = logf(v->re[k] * v->re[k] + v->im[k] * v->im[k] + 1e-12f);
    float h[CENTS];
    memset(h, 0, sizeof(h));
    const float bin = v->dsr / FFTN;
    const int k0 = (int)(70.0f / bin), k1 = (int)(1800.0f / bin);
    for (int k = k0; k <= k1; ++k) sum += expf(0.25f * v->mag[k]);
    for (int k = k0; k <= k1; ++k) {
        const float l = v->mag[k - 1], c = v->mag[k], r = v->mag[k + 1];
        if (c < l || c <= r) continue;
        const float lo = v->mag[k - 3], hi = v->mag[k + 3];
        const float out = c - 0.5f * (lo + hi);                 /* above its surroundings */
        if (out < 1.8f) continue;
        const float o = 0.5f * (l - r) / (l - 2.0f * c + r - 1e-9f);
        const float f = ((float)k + o) * bin, w = expf(0.25f * c);
        pk += 3.0f * w;
        float st = 12.0f * log2f(f / 440.0f);                   /* semitones from 440 Hz */
        st -= 12.0f * floorf(st / 12.0f);
        const float q = st * (CENTS / 12.0f);
        const int   i = (int)q;
        const float t = q - (float)i;
        h[i % CENTS] += w * (1.0f - t);
        h[(i + 1) % CENTS] += w * t;
    }
    v->tonal += 0.25f * ((sum > 0.0f ? pk / sum : 0.0f) - v->tonal);
    const float nrm = sum > 0.0f ? 1.0f / sum : 0.0f;
    for (int i = 0; i < CENTS; ++i) v->hist[i] += 0.18f * (h[i] * nrm - v->hist[i]);
}

float rata_voice_chord(RataVoice* v, uint32_t mask, float ref, float span, float* sure)
{
    if (v->since_fft >= 8) { v->since_fft = 0; votes(v); }
    *sure = 0.0f;
    mask &= 0xFFFu;
    if (!mask) return 0.0f;
    float tot = 0.0f;
    for (int i = 0; i < CENTS; ++i) tot += v->hist[i];
    if (tot < 1e-6f || v->tonal < 0.30f) return 0.0f;
    /* How near each pitch is to an allowed note: 1 on it, 0 from 30 cents on */
    static const int kOne = CENTS / 12;
    float near_[CENTS];
    for (int i = 0; i < CENTS; ++i) {
        near_[i] = 0.0f;
        for (int pc = 0; pc < 12; ++pc) {
            if (!(mask & (1u << pc))) continue;
            int d = abs(i - ((pc + 3) % 12) * kOne);            /* A is pitch class 9, at 0 here */
            if (d > CENTS / 2) d = CENTS - d;
            float u = (float)d / ((float)kOne * 0.3f);
            if (u < 1.0f) near_[i] = 1.0f - u * u;
        }
    }
    const float off = 12.0f * log2f(ref / 440.0f) * (float)kOne;
    const int   s1 = (int)(span * (float)kOne);
    float bv = -1.0f, sc[3] = { 0, 0, 0 }, prev = 0.0f, best = 0.0f;
    bool  want = false;
    for (int s = -s1 - 1; s <= s1 + 1; ++s) {
        int   d = (int)floorf((float)s - off + 0.5f);
        float g = 0.0f;
        for (int i = 0; i < CENTS; ++i) g += v->hist[i] * near_[((i + d) % CENTS + CENTS) % CENTS];
        g = g / tot - 0.012f * fabsf((float)s) / (float)kOne;
        if (want) { sc[2] = g; want = false; }
        if (g > bv && s >= -s1 && s <= s1) { bv = g; best = (float)s; sc[0] = prev; sc[1] = g; sc[2] = g; want = true; }
        prev = g;
    }
    float d = sc[0] - 2.0f * sc[1] + sc[2];
    if (d < -1e-9f) { float o = 0.5f * (sc[0] - sc[2]) / d; best += o > 0.5f ? 0.5f : o < -0.5f ? -0.5f : o; }
    float q = (bv - 0.35f) / 0.25f;
    *sure = q < 0.0f ? 0.0f : q > 1.0f ? 1.0f : q;
    return best / (float)kOne;
}
