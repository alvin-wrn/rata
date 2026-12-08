#include "rata_repair.h"
#include "processors/rata_proc.h"
#include "processors/rata_fx_family.h"
#include "../common/rata_fx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI2    6.283185307179586
#define NB     RATA_HEARD_BANDS
#define HOPS   512                  /* frames remembered: 21.8 s at 48 kHz */
#define HUM_H  4                    /* harmonics of the mains looked at */

static float db10(double p) { return p > 1e-20 ? (float)(10.0 * log10(p)) : -200.0f; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float band_hz(int b) { return 1000.0f * powf(2.0f, (float)(b - 17) / 3.0f); }

/* ---- What is usual ----
   Third octaves in dB, only the shape matters. Voice: long-term average speech spectrum (Byrne and others,
   1994), with the presence a close microphone gives. Music: average of released recordings. */
static const float kVoice[NB] = {
    20, 24, 28, 32, 36, 40, 46, 54, 58, 59, 60.5f, 60.5f, 60, 61.5f, 61, 59.5f, 57, 55, 54.5f, 54,
    52.5f, 51.5f, 50.5f, 49.5f, 48.5f, 47.5f, 46, 44, 41, 37, 32 };
static const float kMusic[NB] = {
    44, 48, 54, 59, 62, 63.5f, 63.5f, 63, 62, 61, 60, 59, 58.5f, 58, 57.5f, 57, 56, 55.5f, 54.5f, 54,
    53, 52, 51, 50, 48.5f, 47, 45, 43, 40, 36, 30 };

/* ---- Ear ---- */

typedef struct Hop {
    float pw[NB];                   /* mean power of the band, L and R */
    float k;                        /* K-weighted power, L + R */
    float ll, rr, lr, dc[2], pk;
} Hop;

struct RataHeard {
    uint32_t sr;
    int      n, hop, fill;
    float   *win, *twc, *tws, *re, *im;
    float   *in;                    /* the last n frames, stereo */
    double   kf[2][5], kz[2][2][2];
    int      k0[NB], k1[NB];
    bool     hum_on;
    float    hc[2][HUM_H], hs[2][HUM_H], hr[2][HUM_H], hi[2][HUM_H];    /* oscillators at the mains */
    float    sr_[2][HUM_H][HOPS], si_[2][HUM_H][HOPS];
    Hop      cur, h[HOPS];
    uint32_t head, seen;
    float*   ring;                  /* the sound itself */
    uint32_t rlen, rpos, rgot;
};

static void kw_design(double kf[2][5], double fs)
{
    const double pi = PI2 * 0.5;
    double K = tan(pi * 1681.974450955533 / fs), Q = 0.7071752369554196, Vh = pow(10.0, 3.999843853973347 / 20.0), Vb = pow(Vh, 0.4996667741545416);
    double a0 = 1.0 + K / Q + K * K;
    kf[0][0] = (Vh + Vb * K / Q + K * K) / a0; kf[0][1] = 2.0 * (K * K - Vh) / a0; kf[0][2] = (Vh - Vb * K / Q + K * K) / a0;
    kf[0][3] = 2.0 * (K * K - 1.0) / a0; kf[0][4] = (1.0 - K / Q + K * K) / a0;
    K = tan(pi * 38.13547087602444 / fs); Q = 0.5003270373238773;
    a0 = 1.0 + K / Q + K * K;
    kf[1][0] = 1.0; kf[1][1] = -2.0; kf[1][2] = 1.0;
    kf[1][3] = 2.0 * (K * K - 1.0) / a0; kf[1][4] = (1.0 - K / Q + K * K) / a0;
}

static RataHeard* heard_new(uint32_t sr, bool full)
{
    RataHeard* h = (RataHeard*)calloc(1, sizeof(*h));
    if (!h) return NULL;
    if (sr < 8000u) sr = 48000u;
    h->sr  = sr;
    h->n   = sr > 100000u ? 16384 : sr > 50000u ? 8192 : 4096;
    h->hop = h->n / 2;
    h->hum_on = full;
    h->win = (float*)malloc((size_t)h->n * sizeof(float));
    h->twc = (float*)malloc((size_t)h->n / 2u * sizeof(float));
    h->tws = (float*)malloc((size_t)h->n / 2u * sizeof(float));
    h->re  = (float*)malloc((size_t)h->n * sizeof(float));
    h->im  = (float*)malloc((size_t)h->n * sizeof(float));
    h->in  = (float*)malloc((size_t)h->n * 2u * sizeof(float));
    h->rlen = full ? (uint32_t)(RATA_HEARD_S * (float)sr) : 0u;
    h->ring = full ? (float*)malloc((size_t)h->rlen * 2u * sizeof(float)) : NULL;
    if (!h->win || !h->twc || !h->tws || !h->re || !h->im || !h->in || (full && !h->ring)) { rata_heard_destroy(h); return NULL; }
    for (int i = 0; i < h->n; ++i) h->win[i] = (float)(0.5 - 0.5 * cos(PI2 * i / h->n));
    for (int i = 0; i < h->n / 2; ++i) { h->twc[i] = (float)cos(PI2 * i / h->n); h->tws[i] = (float)-sin(PI2 * i / h->n); }
    kw_design(h->kf, (double)sr);
    for (int b = 0; b < NB; ++b) {
        float f = band_hz(b), bin = (float)sr / (float)h->n;
        h->k0[b] = (int)ceilf(f * 0.8909f / bin); h->k1[b] = (int)ceilf(f * 1.1225f / bin);
        if (h->k1[b] <= h->k0[b]) { h->k0[b] = (int)(f / bin + 0.5f); h->k1[b] = h->k0[b] + 1; }
        if (h->k0[b] < 1) { h->k0[b] = 1; if (h->k1[b] < 2) h->k1[b] = 2; }
        if (h->k1[b] > h->n / 2) h->k1[b] = h->n / 2;
    }
    for (int m = 0; m < 2; ++m) for (int q = 0; q < HUM_H; ++q) {
        double w = PI2 * (m ? 60.0 : 50.0) * (q + 1) / sr;
        h->hc[m][q] = (float)cos(w); h->hs[m][q] = (float)sin(w);
    }
    rata_heard_reset(h);
    return h;
}

RataHeard* rata_heard_create(uint32_t sr) { return heard_new(sr, true); }

void rata_heard_destroy(RataHeard* h)
{
    if (!h) return;
    free(h->win); free(h->twc); free(h->tws); free(h->re); free(h->im); free(h->in); free(h->ring);
    free(h);
}

void rata_heard_reset(RataHeard* h)
{
    if (!h) return;
    memset(h->in, 0, (size_t)h->n * 2u * sizeof(float));
    memset(h->kz, 0, sizeof(h->kz));
    memset(&h->cur, 0, sizeof(h->cur));
    for (int m = 0; m < 2; ++m) for (int q = 0; q < HUM_H; ++q) { h->hr[m][q] = 1.0f; h->hi[m][q] = 0.0f; }
    memset(h->sr_, 0, sizeof(h->sr_));
    memset(h->si_, 0, sizeof(h->si_));
    h->fill = 0; h->head = h->seen = 0; h->rpos = h->rgot = 0;
}

static void ear_fft(RataHeard* h)
{
    const int n = h->n;
    float *re = h->re, *im = h->im;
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
                float c = h->twc[k * st], d = h->tws[k * st], tr = br[k] * c - bi[k] * d, ti = br[k] * d + bi[k] * c;
                br[k] = ar[k] - tr; bi[k] = ai[k] - ti;
                ar[k] += tr; ai[k] += ti;
            }
        }
    }
}

static void hop_end(RataHeard* h)
{
    const int n = h->n;
    for (int i = 0; i < n; ++i) { h->re[i] = h->in[2 * i] * h->win[i]; h->im[i] = h->in[2 * i + 1] * h->win[i]; }
    ear_fft(h);
    const float nrm = 1.0f / (0.375f * (float)n * (float)n);        /* sum of all bins of a channel = its mean square */
    for (int b = 0; b < NB; ++b) {
        double e = 0.0;
        for (int k = h->k0[b]; k < h->k1[b]; ++k) {
            float a = h->re[k], c = h->im[k], d = h->re[n - k], f = h->im[n - k];
            e += a * a + c * c + d * d + f * f;
        }
        h->cur.pw[b] = (float)(e * 0.5) * nrm;                      /* the mean of L and R */
    }
    const float g = 1.0f / (float)h->hop;
    h->cur.k *= g; h->cur.ll *= g; h->cur.rr *= g; h->cur.lr *= g; h->cur.dc[0] *= g; h->cur.dc[1] *= g;
    const uint32_t k = h->head % HOPS;
    h->h[k] = h->cur;
    memset(&h->cur, 0, sizeof(h->cur));
    if (h->hum_on) {
        for (int m = 0; m < 2; ++m) for (int q = 0; q < HUM_H; ++q) {
            float r = h->hr[m][q], i = h->hi[m][q], s = 1.5f - 0.5f * (r * r + i * i);
            h->hr[m][q] = r * s; h->hi[m][q] = i * s;               /* the oscillators keep their size */
            uint32_t nx = (k + 1u) % HOPS;
            h->sr_[m][q][nx] = h->si_[m][q][nx] = 0.0f;
        }
    }
    h->head++;
    if (h->seen < HOPS) h->seen++;
    memmove(h->in, h->in + 2 * h->hop, (size_t)(n - h->hop) * 2u * sizeof(float));
}

void rata_heard_push(RataHeard* h, const float* lr, uint32_t frames)
{
    if (!h || !lr) return;
    while (frames) {
        uint32_t m = (uint32_t)(h->hop - h->fill);
        if (m > frames) m = frames;
        float* in = h->in + 2 * (h->n - h->hop + h->fill);
        for (uint32_t i = 0; i < 2u * m; ++i) in[i] = isfinite(lr[i]) ? lr[i] : 0.0f;
        double ksum = 0.0;
        float  ll = 0.0f, rr = 0.0f, x = 0.0f, pk = h->cur.pk, d0 = 0.0f, d1 = 0.0f;
        for (int c = 0; c < 2; ++c) {
            double z0 = h->kz[c][0][0], z1 = h->kz[c][0][1], y0 = h->kz[c][1][0], y1 = h->kz[c][1][1];
            const double *a = h->kf[0], *b = h->kf[1];
            for (uint32_t i = 0; i < m; ++i) {
                double v = in[2 * i + (uint32_t)c], y = a[0] * v + z0;
                z0 = a[1] * v - a[3] * y + z1; z1 = a[2] * v - a[4] * y;
                double w = y + y0;
                y0 = -2.0 * y - b[3] * w + y1; y1 = y - b[4] * w;
                ksum += w * w;
            }
            h->kz[c][0][0] = z0 + 1e-30; h->kz[c][0][1] = z1; h->kz[c][1][0] = y0 + 1e-30; h->kz[c][1][1] = y1;
        }
        for (uint32_t i = 0; i < m; ++i) {
            float l = in[2 * i], r = in[2 * i + 1], al = fabsf(l), ar = fabsf(r);
            ll += l * l; rr += r * r; x += l * r; d0 += l; d1 += r;
            if (al > pk) pk = al;
            if (ar > pk) pk = ar;
        }
        h->cur.k += (float)ksum; h->cur.ll += ll; h->cur.rr += rr; h->cur.lr += x; h->cur.dc[0] += d0; h->cur.dc[1] += d1; h->cur.pk = pk;
        if (h->hum_on) {
            const uint32_t k = h->head % HOPS;
            for (int q = 0; q < HUM_H; ++q) for (int p = 0; p < 2; ++p) {
                float c = h->hc[p][q], s = h->hs[p][q], r = h->hr[p][q], i0 = h->hi[p][q], a = 0.0f, b = 0.0f;
                for (uint32_t i = 0; i < m; ++i) {
                    float v = in[2 * i] + in[2 * i + 1], t = r * c - i0 * s;
                    a += v * r; b -= v * i0;
                    i0 = r * s + i0 * c; r = t;
                }
                h->hr[p][q] = r; h->hi[p][q] = i0;
                h->sr_[p][q][k] += a; h->si_[p][q][k] += b;
            }
            for (uint32_t i = 0; i < m; ++i) {
                h->ring[2u * h->rpos] = in[2 * i]; h->ring[2u * h->rpos + 1u] = in[2 * i + 1];
                if (++h->rpos == h->rlen) h->rpos = 0;
            }
            h->rgot = h->rgot + m < h->rlen ? h->rgot + m : h->rlen;
        }
        h->fill += (int)m;
        lr += 2u * m; frames -= m;
        if (h->fill == h->hop) { h->fill = 0; hop_end(h); }
    }
}

float* rata_heard_copy(const RataHeard* h, float seconds, uint32_t* frames)
{
    *frames = 0;
    if (!h || !h->ring || !h->rgot) return NULL;
    uint32_t n = (uint32_t)(seconds * (float)h->sr);
    if (n > h->rgot) n = h->rgot;
    float* p = (float*)malloc((size_t)n * 2u * sizeof(float) + 16u);
    if (!p) return NULL;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t k = (h->rpos + h->rlen - n + i) % h->rlen;
        p[2u * i] = h->ring[2u * k]; p[2u * i + 1u] = h->ring[2u * k + 1u];
    }
    *frames = n;
    return p;
}

static int cmp_f(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }
static float lufs_of(double k) { return k > 1e-12 ? (float)(-0.691 + 10.0 * log10(k)) : -200.0f; }

float rata_feat_spread_goal(bool voice) { return voice ? 8.0f : 11.0f; }
float rata_feat_snr_goal(bool voice)    { return voice ? 45.0f : 50.0f; }

/* Inside this much of the usual nothing is wrong: every voice and every mix has its own colour */
static const float kTol[3] = { 5.0f, 3.5f, 5.0f };
float rata_feat_tone_off(const RataFeat* f, int t)
{
    float d = f->tone[t];
    return d > kTol[t] ? d : d < -kTol[t] ? d : 0.0f;
}

void rata_heard_feat(const RataHeard* h, int content, RataFeat* o)
{
    memset(o, 0, sizeof(*o));
    o->lufs = o->peak_db = o->noise_db = o->dc_db = o->ess_db = o->hum_db = -200.0f;
    if (!h) return;
    /* The first frame of a window half empty is left out */
    const uint32_t n = h->seen < HOPS ? (h->seen ? h->seen - 1u : 0u) : HOPS;
    const float hs = (float)h->hop / (float)h->sr;
    o->seconds = (float)n * hs;
    if (o->seconds > RATA_HEARD_S) o->seconds = RATA_HEARD_S;
#define HOP(i) (&h->h[(h->head - n + (uint32_t)(i)) % HOPS])
    static _Thread_local float mom[HOPS], srt[HOPS];
    const uint32_t wm = (uint32_t)(0.4f / hs + 0.5f), ws = (uint32_t)(1.0f / hs + 0.5f);
    if (n < ws) return;
    /* Gated loudness */
    double s = 0.0, sum = 0.0;
    uint32_t cnt = 0;
    for (uint32_t i = 0; i < n; ++i) {
        s += HOP(i)->k;
        if (i >= wm) s -= HOP(i - wm)->k;
        mom[i] = i + 1u >= wm ? (float)(s > 0.0 ? s / wm : 0.0) : 0.0f;
        if (lufs_of(mom[i]) > -70.0f) { sum += mom[i]; ++cnt; }
    }
    if (!cnt) return;
    const double gate = sum / cnt * 0.1;
    sum = 0.0; cnt = 0;
    for (uint32_t i = 0; i < n; ++i) if (mom[i] > gate && lufs_of(mom[i]) > -70.0f) { sum += mom[i]; ++cnt; }
    if (!cnt) return;
    o->lufs = lufs_of(sum / cnt);
    /* Passages of 1 s, from the soft (10 %) to the loud (95 %) */
    uint32_t m = 0;
    s = 0.0;
    for (uint32_t i = 0; i < n; ++i) {
        s += HOP(i)->k;
        if (i >= ws) s -= HOP(i - ws)->k;
        if (i + 1u >= ws) { float l = lufs_of(s / ws); if (l > o->lufs - 20.0f && l > -70.0f) srt[m++] = l; }
    }
    if (m > ws) { qsort(srt, m, sizeof(float), cmp_f); o->spread = srt[(m - 1u) * 95u / 100u] - srt[(m - 1u) / 10u]; }
    /* What sounds */
    double act[NB] = { 0.0 }, ll = 0.0, rr = 0.0, lr = 0.0, dc[2] = { 0.0, 0.0 };
    float  pk = 0.0f;
    uint32_t na = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const Hop* p = HOP(i);
        if (p->pk > pk) pk = p->pk;
        dc[0] += p->dc[0]; dc[1] += p->dc[1];
        if (lufs_of(p->k) < o->lufs - 12.0f) continue;
        for (int b = 0; b < NB; ++b) act[b] += p->pw[b];
        ll += p->ll; rr += p->rr; lr += p->lr; ++na;
    }
    if (!na) return;
    o->active_s = (float)na * hs;
    o->peak_db  = 2.0f * db10(pk);
    dc[0] = fabs(dc[0] / n); dc[1] = fabs(dc[1] / n);
    o->dc_db    = 2.0f * db10(dc[0] > dc[1] ? dc[0] : dc[1]);
    o->corr     = ll > 0.0 && rr > 0.0 ? (float)(lr / sqrt(ll * rr)) : 1.0f;
    o->side_db  = clampf(db10(ll) - db10(rr), -60.0f, 60.0f);
    o->one_side = o->side_db > 30.0f ? 1 : o->side_db < -30.0f ? 2 : 0;
    for (int b = 0; b < NB; ++b) o->spec[b] = db10(act[b] / na);
    /* The pauses: the softest twentieth and what is about as soft */
    for (uint32_t i = 0; i < n; ++i) srt[i] = lufs_of(HOP(i)->k);
    qsort(srt, n, sizeof(float), cmp_f);
    const float fl = srt[n / 20u];
    uint32_t nq = 0, low = 0;
    double q = 0.0, body = 0.0;
    for (int b = 10; b < 24; ++b) body += act[b] / na;              /* 200 Hz .. 4 kHz: what a hum does not fill */
    for (uint32_t i = 0; i < n; ++i) {
        float l = lufs_of(HOP(i)->k);
        if (l < fl + 3.0f) { ++nq; q += HOP(i)->k; }
        double p = 0.0;
        for (int b = 10; b < 24; ++b) p += HOP(i)->pw[b];
        if (p < 0.03 * body) ++low;
    }
    o->has_pauses = fl < o->lufs - 12.0f && nq * 20u > n;
    if (o->has_pauses) o->noise_db = lufs_of(q / nq) > -90.0f ? lufs_of(q / nq) : -200.0f;
    /* Voice or music */
    double all = 0.0, sub = 0.0;
    for (int b = 0; b < NB; ++b) { all += act[b]; if (b < 7 && b != 4 && b != 5) sub += act[b]; }   /* without the mains */
    int vote = (low * 8u > n) + (o->corr > 0.9f || o->one_side) + (sub < 0.06 * all);
    o->voice = content == RATA_CONTENT_VOICE || (content == RATA_CONTENT_AUTO && vote >= 3);
    /* Balance: the mean difference does not count, only the shape */
    const float* tg = o->voice ? kVoice : kMusic;
    float top = -200.0f;
    for (int b = 0; b < NB; ++b) if (o->spec[b] > top) top = o->spec[b];
    o->low = o->voice ? 7 : 3;
    while (o->low < 11 && o->spec[o->low] < top - 14.0f) o->low++;
    const int b0 = o->low, b1 = 28;                                 /* .. 12.5 kHz */
    float d[NB], sm[NB], mean = 0.0f;
    for (int b = 0; b < NB; ++b) d[b] = o->spec[b] - tg[b];
    for (int r = 0; r < 2; ++r) {
        for (int b = 0; b < NB; ++b) sm[b] = 0.25f * d[b > 0 ? b - 1 : 0] + 0.5f * d[b] + 0.25f * d[b < NB - 1 ? b + 1 : b];
        memcpy(d, sm, sizeof(d));
    }
    /* the level is taken where the ear is: the middle of the range */
    for (int b = 10; b < 24; ++b) mean += d[b] / 14.0f;
    for (int b = 0; b < NB; ++b) o->dev[b] = d[b] - mean;
    float t[3] = { 0.0f, 0.0f, 0.0f }, w[3] = { 0.0f, 0.0f, 0.0f };
    for (int b = b0; b < b1; ++b) { int k = b < 12 ? 0 : b < 21 ? 1 : 2; t[k] += o->dev[b]; w[k] += 1.0f; }
    for (int k = 0; k < 3; ++k) if (w[k] > 0.0f) t[k] /= w[k];
    const float mid = t[1];
    o->tone[0] = t[0] - mid; o->tone[2] = t[2] - mid; o->tone[1] = mid - 0.5f * (t[0] + t[2]);
    /* both ends off to the same side is one fault, the mids; one end is a fault of that end */
    if (o->tone[0] * o->tone[2] <= 0.0f || fabsf(o->tone[0]) < kTol[0] || fabsf(o->tone[2]) < kTol[2]) o->tone[1] = 0.0f;
    else o->tone[0] = o->tone[2] = 0.0f;
    /* The S: the loudest tenth of 5 .. 10 kHz against a usual moment of the voice */
    uint32_t e = 0;
    double v = 0.0;
    for (uint32_t i = 0; i < n; ++i) {
        const Hop* p = HOP(i);
        if (lufs_of(p->k) < o->lufs - 15.0f) continue;
        double a = 0.0, c = 0.0;
        for (int b = 24; b < 28; ++b) a += p->pw[b];
        for (int b = 9; b < 23; ++b) c += p->pw[b];
        srt[e++] = (float)a; v += c;
    }
    if (e > 20) { qsort(srt, e, sizeof(float), cmp_f); o->ess_db = db10(srt[(e - 1u) * 93u / 100u]) - db10(v / e); }
    /* Hum: steady tones exactly at the mains and its harmonics, over 2 s, in the softest stretch */
    if (h->hum_on) {
        const uint32_t len = (uint32_t)(2.0f / hs + 0.5f);
        for (int p = 0; p < 2 && n > 2u * len; ++p) {
            int    good = 0;
            double lev = 0.0;
            for (int k = 0; k < HUM_H; ++k) {
                double best = -1.0, at = 0.0;
                for (uint32_t i0 = 0; i0 + len <= n; i0 += len / 4u) {
                    double a = 0.0, b = 0.0, c = 0.0;
                    for (uint32_t i = i0; i < i0 + len; ++i) {
                        uint32_t u = (h->head - n + i) % HOPS;
                        double x = h->sr_[p][k][u], y = h->si_[p][k][u];
                        a += x; b += y; c += x * x + y * y;
                    }
                    double g = 2.0 / ((double)len * h->hop) * 0.5;   /* amplitude of the tone */
                    double amp2 = (a * a + b * b) * g * g, coh = c > 0.0 ? (a * a + b * b) / (c * len) : 0.0;
                    if (best < 0.0 || amp2 < best) { best = amp2; at = coh; }
                }
                if (at > 0.8 && best > 1e-9) { ++good; lev += 0.5 * best; }
            }
            if (good >= 2 && db10(lev) > o->hum_db) { o->hum_hz = p ? 60.0f : 50.0f; o->hum_db = db10(lev); }
        }
        if (o->hum_hz <= 0.0f) o->hum_db = -200.0f;
    }
#undef HOP
}

/* ---- Least squares (Levenberg-Marquardt) with limits ---- */

#define LM_P 20
#define LM_R 64
typedef int (*ResFn)(void* ctx, const double* x, int changed, double* r);   /* changed: the only one, -1 all */
typedef int (*JacFn)(void* ctx, const double* x, const double* d, int n, double (*r)[LM_R]);   /* all the r with x[j] + d[j], at once */

static double cost_of(const double* r, int m) { double c = 0.0; for (int i = 0; i < m; ++i) c += r[i] * r[i]; return c; }

static double lm(ResFn fn, JacFn jac, void* ctx, double* x, const double* lo, const double* hi, const double* step, int n, int iters, double tol)
{
    static _Thread_local double J[LM_R][LM_P];
    double r[LM_R], rt[LM_R], A[LM_P][LM_P + 1], xt[LM_P], lam = 1e-2;
    int m = fn(ctx, x, -1, r);
    if (m <= 0) return -1.0;
    double c = cost_of(r, m);
    for (int it = 0; it < iters; ++it) {
        static _Thread_local double rj[LM_P][LM_R];
        double d[LM_P];
        for (int j = 0; j < n; ++j) d[j] = x[j] + step[j] <= hi[j] ? step[j] : -step[j];
        if (jac) { if (jac(ctx, x, d, n, rj) != m) return -1.0; }
        else for (int j = 0; j < n; ++j) {
            memcpy(xt, x, (size_t)n * sizeof(double));
            xt[j] += d[j];
            if (fn(ctx, xt, j, rj[j]) != m) return -1.0;
        }
        for (int j = 0; j < n; ++j) for (int i = 0; i < m; ++i) J[i][j] = (rj[j][i] - r[i]) / d[j];
        bool better = false;
        for (int tries = 0; tries < 5 && !better; ++tries) {
            for (int a = 0; a < n; ++a) {
                double g = 0.0;
                for (int i = 0; i < m; ++i) g -= J[i][a] * r[i];
                /* one that is at its limit and pushes outwards stays there */
                bool held = (x[a] <= lo[a] && g < 0.0) || (x[a] >= hi[a] && g > 0.0);
                for (int b = 0; b < n; ++b) {
                    double v = 0.0;
                    for (int i = 0; i < m; ++i) v += J[i][a] * J[i][b];
                    A[a][b] = held ? (a == b ? 1.0 : 0.0) : v;
                }
                if (!held) A[a][a] += lam * (A[a][a] + 1e-9 / (step[a] * step[a]));
                A[a][n] = held ? 0.0 : g;
            }
            for (int p = 0; p < n; ++p) {
                int q = p;
                for (int i = p + 1; i < n; ++i) if (fabs(A[i][p]) > fabs(A[q][p])) q = i;
                if (fabs(A[q][p]) < 1e-18) { A[p][n] = 0.0; A[p][p] = 1.0; for (int b = p + 1; b < n; ++b) A[p][b] = 0.0; continue; }
                if (q != p) for (int b = p; b <= n; ++b) { double t = A[p][b]; A[p][b] = A[q][b]; A[q][b] = t; }
                for (int i = p + 1; i < n; ++i) { double f = A[i][p] / A[p][p]; for (int b = p; b <= n; ++b) A[i][b] -= f * A[p][b]; }
            }
            for (int p = n - 1; p >= 0; --p) { double v = A[p][n]; for (int b = p + 1; b < n; ++b) v -= A[p][b] * A[b][n]; A[p][n] = v / A[p][p]; }
            for (int a = 0; a < n; ++a) { xt[a] = x[a] + A[a][n]; xt[a] = xt[a] < lo[a] ? lo[a] : xt[a] > hi[a] ? hi[a] : xt[a]; }
            if (fn(ctx, xt, -1, rt) != m) return -1.0;
            double ct = cost_of(rt, m);
            if (ct < c) {
                better = true;
                double gain = (c - ct) / (c + 1e-12);
                memcpy(x, xt, (size_t)n * sizeof(double)); memcpy(r, rt, sizeof(r));
                c = ct; lam = lam > 1e-6 ? lam * 0.2 : lam;
                if (gain < tol) return c;
            } else lam *= 6.0;
        }
        if (!better) break;
    }
    return c;
}

/* ---- The chain ---- */

enum { S_GAIN = 0, S_NOISE, S_EQ, S_LEVEL, S_COMP, S_LIM, S_N };
static const int kType[S_N] = { RATA_APROC_GAIN, RATA_APROC_DENOISE, RATA_APROC_EQ, RATA_APROC_NORMALIZE, RATA_APROC_COMPRESSOR, RATA_APROC_LIMITER };
typedef char kChkSteps[S_N == RATA_REPAIR_STEPS ? 1 : -1];

struct RataRepair {
    HANDLE           th;
    volatile LONG    stop, done, prog;                              /* prog: 0..1000 */
    float*           in;
    uint32_t         n, sr, skip;                                   /* skip: frames the noise reduction needs to settle */
    RataGoal         goal;
    RataRepairResult res;
    volatile LONG    runs;
    struct RataRepair* up;                                          /* a copy: who to ask whether to stop */
    /* work */
    bool             use[S_N];
    RataNode*        nd[S_N];
    float*           buf[S_N];                                      /* output of each stage at x; NULL stages share the one before */
    float*           tmp;
    RataHeard*       ear;
    int              np, pstage[LM_P], ppar[LM_P];
    double           neutral[LM_P], soft[LM_P];
    int              kept;                                          /* stages whose buf is valid */
    RataFeat         feat;
};

static void set(RataRepair* r, int s, int p, float v) { rata_fx_set_value(&r->nd[s]->fx, rata_fx_def(kType[s]), p, v); }

static void stage_on(RataRepair* r, int s)
{
    r->use[s] = true;
    r->nd[s]->kind = RATA_NODE_AUDIO_PROC; r->nd[s]->used = true; r->nd[s]->proc_type = kType[s];
    rata_fx_init_defaults(&r->nd[s]->fx, kType[s]);
    r->nd[s]->fx.on = true;
}

static bool run_stage(RataRepair* r, int s, const float* in, float* out)
{
    memcpy(out, in, (size_t)r->n * 2u * sizeof(float));
    RataFxDsp* f = rata_fx_dsp_create(kType[s], r->sr, &r->nd[s]->fx);
    if (!f) return false;
    for (uint32_t i = 0; i < r->n; i += 512u) {
        if (r->stop || (r->up && r->up->stop)) break;
        rata_fx_dsp_process(f, r->nd[s], out + 2u * i, r->n - i < 512u ? r->n - i : 512u, NULL);
    }
    rata_fx_dsp_destroy(f);
    InterlockedIncrement(&r->runs);
    if (r->up) InterlockedIncrement(&r->up->runs);
    return !r->stop && !(r->up && r->up->stop);
}

/* Runs the stages from `from` on. keep: their output is remembered */
static bool run_chain(RataRepair* r, int from, int to, bool keep, RataFeat* o)
{
    const float* cur = r->in;
    for (int s = 0; s < from; ++s) if (r->use[s]) cur = r->buf[s];
    float* t[2] = { r->tmp, r->tmp + (size_t)r->n * 2u };
    int flip = 0;
    for (int s = from; s <= to; ++s) {
        if (!r->use[s]) continue;
        float* out = keep ? r->buf[s] : t[flip ^= 1];
        if (!run_stage(r, s, cur, out)) return false;
        cur = out;
    }
    if (o) {
        rata_heard_reset(r->ear);
        rata_heard_push(r->ear, cur + 2u * (size_t)r->skip, r->n - r->skip);
        rata_heard_feat(r->ear, r->res.before.voice ? RATA_CONTENT_VOICE : RATA_CONTENT_MUSIC, o);
    }
    return true;
}

/* -- The equalizer: wanted correction by third octaves, fitted with few wide filters -- */

typedef struct EqFit { RataRepair* r; float want[NB], w[NB]; int nb; int type[6]; } EqFit;

static void eq_write(RataRepair* r, const EqFit* f, const double* x)
{
    for (int b = 0; b < f->nb; ++b) {
        int k = b + 1;                                              /* band 1 is the low cut */
        set(r, S_EQ, RATA_EQ_BAND(k, RATA_EQB_TYPE), (float)f->type[b]);
        set(r, S_EQ, RATA_EQ_BAND(k, RATA_EQB_FREQ), (float)exp(x[3 * b]));
        set(r, S_EQ, RATA_EQ_BAND(k, RATA_EQB_GAIN), (float)x[3 * b + 1]);
        set(r, S_EQ, RATA_EQ_BAND(k, RATA_EQB_Q), (float)exp(x[3 * b + 2]));
    }
}

static int eq_res(void* ctx, const double* x, int changed, double* o)
{
    (void)changed;
    EqFit* f = (EqFit*)ctx;
    static _Thread_local float hz[NB], db[NB];
    for (int b = 0; b < NB; ++b) hz[b] = band_hz(b);
    static _Thread_local RataFxSettings fx;
    fx = f->r->nd[S_EQ]->fx;
    const RataFxDef* def = rata_fx_def(RATA_APROC_EQ);
    for (int b = 0; b < RATA_EQ_NB; ++b) fx.val[RATA_EQ_BAND(b, RATA_EQB_TYPE)] = RATA_EQT_OFF;
    (void)def;
    for (int b = 0; b < f->nb; ++b) {                               /* exact values: rounding would spoil the differences */
        fx.val[RATA_EQ_BAND(b + 1, RATA_EQB_TYPE)] = (float)f->type[b];
        fx.val[RATA_EQ_BAND(b + 1, RATA_EQB_FREQ)] = (float)exp(x[3 * b]);
        fx.val[RATA_EQ_BAND(b + 1, RATA_EQB_GAIN)] = (float)x[3 * b + 1];
        fx.val[RATA_EQ_BAND(b + 1, RATA_EQB_Q)]    = (float)exp(x[3 * b + 2]);
    }
    rata_equ_response(&fx, (double)f->r->sr, NULL, hz, db, NB);
    int m = 0;
    for (int b = 2; b < NB; ++b) o[m++] = f->w[b] * (db[b] - f->want[b]);
    for (int b = 0; b < f->nb; ++b) { o[m++] = 0.25 * x[3 * b + 1]; o[m++] = 0.4 * (x[3 * b + 2] + 0.35); }
    return m;
}

/* want: correction in dB at each band. Adds one filter at a time where most is missing, then moves all */
static void eq_fit(RataRepair* r, const float* want, const float* w)
{
    static _Thread_local EqFit f;
    double x[LM_P], lo[LM_P], hi[LM_P], st[LM_P], res[LM_R], best = 1e30, keep[LM_P];
    int    keep_n = 0;
    memset(&f, 0, sizeof(f));
    f.r = r;
    memcpy(f.want, want, sizeof(f.want)); memcpy(f.w, w, sizeof(f.w));
    for (int k = 0; k < 5; ++k) {
        eq_res(&f, x, -1, res);
        /* Where most is missing, seen through an octave */
        float bv = 0.0f;
        int   at = -1;
        for (int b = 3; b < NB - 1; ++b) {
            float v = 0.0f, g = 0.0f;
            for (int q = b - 1; q <= b + 1; ++q) if (q >= 2) { v += (float)res[q - 2]; g += 1.0f; }
            v /= g;
            if (fabsf(v) > fabsf(bv)) { bv = v; at = b; }
        }
        if (at < 0 || fabsf(bv) < 0.5f) break;
        const bool first = k == 0;
        f.type[k] = first && band_hz(at) < 200.0f ? RATA_EQT_LOW_SHELF : first && band_hz(at) > 4500.0f ? RATA_EQT_HIGH_SHELF : RATA_EQT_BELL;
        if (k == 1 && f.type[0] != RATA_EQT_LOW_SHELF && band_hz(at) < 200.0f) f.type[k] = RATA_EQT_LOW_SHELF;
        if (k == 1 && f.type[0] != RATA_EQT_HIGH_SHELF && band_hz(at) > 4500.0f) f.type[k] = RATA_EQT_HIGH_SHELF;
        x[3 * k] = log(band_hz(at)); x[3 * k + 1] = -bv; x[3 * k + 2] = log(0.7);
        for (int j = 0; j <= k; ++j) {
            const bool sh = f.type[j] != RATA_EQT_BELL;
            lo[3 * j] = log(f.type[j] == RATA_EQT_HIGH_SHELF ? 1500.0 : 40.0);
            hi[3 * j] = log(f.type[j] == RATA_EQT_LOW_SHELF ? 500.0 : 14000.0);
            lo[3 * j + 1] = -12.0; hi[3 * j + 1] = 9.0;
            lo[3 * j + 2] = log(sh ? 0.45 : 0.4); hi[3 * j + 2] = log(sh ? 0.75 : 2.0);
            st[3 * j] = 0.01; st[3 * j + 1] = 0.05; st[3 * j + 2] = 0.02;
        }
        f.nb = k + 1;
        double c = lm(eq_res, NULL, &f, x, lo, hi, st, 3 * f.nb, 25, 1e-4);
        if (c < 0.0 || c > 0.85 * best) { f.nb = k; break; }         /* one more hardly helps */
        best = c; keep_n = f.nb;
        memcpy(keep, x, sizeof(keep));
    }
    f.nb = keep_n;
    for (int b = 1; b < 7; ++b) set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_TYPE), RATA_EQT_OFF);
    eq_write(r, &f, keep);
    for (int b = 0; b < keep_n; ++b) if (fabs(keep[3 * b + 1]) < 0.5) set(r, S_EQ, RATA_EQ_BAND(b + 1, RATA_EQB_TYPE), RATA_EQT_OFF);
}

static bool eq_any(const RataRepair* r)
{
    for (int b = 0; b < RATA_EQ_NB; ++b) if (r->nd[S_EQ]->fx.val[RATA_EQ_BAND(b, RATA_EQB_TYPE)] > 0.5f) return true;
    return false;
}

/* What is missing at each band; nothing is raised where there is only noise */
static void eq_want(const RataRepair* r, const RataFeat* f, const float* have, float* want, float* w)
{
    const float st = r->goal.strength;
    float top = -200.0f;
    for (int b = 0; b < NB; ++b) if (f->spec[b] > top) top = f->spec[b];
    for (int b = 0; b < NB; ++b) {
        float d = f->dev[b] - have[b], tol = 2.5f;                  /* have: what the equalizer already did */
        d = d > tol ? d - tol : d < -tol ? d + tol : 0.0f;
        want[b] = clampf(-d * st, -10.0f, 7.0f);
        w[b] = 1.0f;
        if (f->spec[b] < top - 65.0f) { w[b] = 0.15f; if (want[b] > 0.0f) want[b] = 0.0f; }
        if (b < f->low) { w[b] = 0.3f; if (want[b] > 0.0f) want[b] = 0.0f; }
        if (b > 27) { w[b] = 0.3f; if (want[b] > 3.0f) want[b] = 3.0f; }
        if (r->goal.low_cut && band_hz(b) < 1.3f * r->goal.speaker_hz && want[b] > 0.0f) want[b] = 0.0f;
    }
}

/* -- Everything that depends on the level: fitted on the sound itself -- */

static void par(RataRepair* r, int stage, int p, double x0, double soft)
{
    r->pstage[r->np] = stage; r->ppar[r->np] = p; r->neutral[r->np] = x0; r->soft[r->np] = soft;
    r->np++;
}

static int chain_res(void* ctx, const double* x, int changed, double* o)
{
    RataRepair* r = (RataRepair*)ctx;
    int from = S_N;
    for (int i = 0; i < r->np; ++i) {
        r->nd[r->pstage[i]]->fx.val[r->ppar[i]] = (float)x[i];
        if (r->pstage[i] < from && (changed < 0 || changed == i)) from = r->pstage[i];
    }
    RataFeat f;
    if (!run_chain(r, from, S_LIM, changed < 0, &f)) return -1;
    if (changed < 0) {
        r->feat = f;
        LONG p = r->prog + (950 - r->prog) / 5;
        InterlockedExchange(&r->prog, p);
    }
    const bool v = r->res.before.voice;
    int m = 0;
    o[m++] = (f.lufs - r->goal.lufs) / 0.4;
    const float sg = r->res.before.spread + (rata_feat_spread_goal(v) - r->res.before.spread) * r->goal.strength;
    const double sp = f.spread - sg;
    o[m++] = r->use[S_COMP] || r->use[S_LEVEL] ? (sp > 0.0 ? sp : 0.0) / 0.8 : 0.0;
    const double plr = f.peak_db - f.lufs, pl0 = v ? 10.0 : 8.0;    /* peaks over the loudness: less sounds crushed */
    o[m++] = plr < pl0 ? (pl0 - plr) / 1.5 : 0.0;
    double nz = 0.0;
    if (r->use[S_NOISE] && f.noise_db > -190.0f) {
        double g = rata_feat_snr_goal(v) - (f.lufs - f.noise_db);
        nz = g > 0.0 ? g / 6.0 : 0.0;
    }
    o[m++] = nz;
    for (int i = 0; i < r->np; ++i) o[m++] = (x[i] - r->neutral[i]) * r->soft[i];
    return m;
}

/* Each difference in a thread of its own, with a copy of what changes; the stages before are shared */
typedef struct Col { RataRepair r; double x[LM_P]; int j, m; double* o; } Col;

static DWORD WINAPI col_main(LPVOID p)
{
    Col* c = (Col*)p;
    c->m = chain_res(&c->r, c->x, c->j, c->o);
    return 0;
}

static int chain_jac(void* ctx, const double* x, const double* d, int n, double (*o)[LM_R])
{
    RataRepair* r = (RataRepair*)ctx;
    Col*   c[LM_P] = { NULL };
    HANDLE th[LM_P] = { NULL };
    int    m = 0;
    for (int j = 0; j < n; ++j) {
        c[j] = (Col*)calloc(1, sizeof(Col));
        if (!c[j]) { m = -1; break; }
        c[j]->r = *r; c[j]->r.up = r; c[j]->j = j; c[j]->o = o[j];
        memcpy(c[j]->x, x, (size_t)n * sizeof(double));
        c[j]->x[j] += d[j];
        bool ok = true;
        for (int s = 0; s < S_N; ++s) { c[j]->r.nd[s] = (RataNode*)malloc(sizeof(RataNode)); if (c[j]->r.nd[s]) *c[j]->r.nd[s] = *r->nd[s]; else ok = false; }
        c[j]->r.tmp = (float*)malloc((size_t)r->n * 4u * sizeof(float));
        c[j]->r.ear = heard_new(r->sr, false);
        if (!ok || !c[j]->r.tmp || !c[j]->r.ear) { m = -1; continue; }
        th[j] = CreateThread(NULL, 0, col_main, c[j], 0, NULL);
        if (th[j]) SetThreadPriority(th[j], THREAD_PRIORITY_BELOW_NORMAL);
        else col_main(c[j]);
    }
    for (int j = 0; j < n && c[j]; ++j) {
        if (th[j]) { WaitForSingleObject(th[j], INFINITE); CloseHandle(th[j]); }
        if (c[j]->m <= 0) m = -1;
        else if (m >= 0) m = c[j]->m;
        for (int s = 0; s < S_N; ++s) free(c[j]->r.nd[s]);
        free(c[j]->r.tmp);
        rata_heard_destroy(c[j]->r.ear);
        free(c[j]);
    }
    return m;
}

static float true_peak(const float* lr, uint32_t n, uint32_t sr)
{
    static const uint32_t step = 1024u;
    RataLoudMeter* m = (RataLoudMeter*)calloc(1, sizeof(*m));
    if (!m) return 0.0f;
    /* a little of silence at the end pushes the last block out */
    static const float z[2048];
    for (uint32_t i = 0; i < n; i += step) rata_proc_loudness_process(m, lr + 2u * i, n - i < step ? n - i : step, sr);
    for (uint32_t i = 0; i < sr / 5u; i += step) rata_proc_loudness_process(m, z, step, sr);
    float p = m->max_tp > m->max_pk ? m->max_tp : m->max_pk;
    free(m);
    return 2.0f * db10(p);
}

static void repair(RataRepair* r)
{
    RataRepairResult* o = &r->res;
    RataHeard* e = heard_new(r->sr, true);
    if (!e) return;
    rata_heard_push(e, r->in, r->n);
    rata_heard_feat(e, r->goal.content, &o->before);
    rata_heard_destroy(e);
    const RataFeat f0 = o->before;
    const bool v = f0.voice;
    if (f0.lufs < -100.0f || f0.active_s < 1.0f) return;
    const float st = r->goal.strength;
    float have[NB] = { 0.0f };

    /* 1. Channels and offset: there is one right answer */
    stage_on(r, S_GAIN);
    r->use[S_GAIN] = false;
    char why[96] = "";
    if (f0.one_side) {
        set(r, S_GAIN, RATA_GAI_CHANNELS, (float)(f0.one_side == 1 ? RATA_GCH_LEFT : RATA_GCH_RIGHT));
        r->use[S_GAIN] = true; strcpy(why, "Both sides get the only one that sounds");
    } else if (f0.corr < -0.5f) {
        set(r, S_GAIN, RATA_GAI_INV_R, 1.0f);
        r->use[S_GAIN] = true; strcpy(why, "Left and right were against each other");
    } else if (v && fabsf(f0.side_db) > 2.5f && f0.corr > 0.8f) {
        set(r, S_GAIN, RATA_GAI_CHANNELS, (float)RATA_GCH_MONO);
        r->use[S_GAIN] = true; strcpy(why, "The voice goes to the middle");
    }
    if (f0.dc_db > f0.lufs - 20.0f && f0.dc_db > -60.0f) {
        set(r, S_GAIN, RATA_GAI_DC, 1.0f);
        if (!r->use[S_GAIN]) strcpy(why, "Takes the DC offset away");
        r->use[S_GAIN] = true;
    }
    /* 2. Noise and hum */
    const float snr = f0.lufs - f0.noise_db, snr_goal = rata_feat_snr_goal(v);
    const bool noisy = f0.has_pauses && f0.noise_db > -190.0f && snr < snr_goal - 5.0f;
    const bool hum   = f0.hum_hz > 0.0f && f0.hum_db > f0.lufs - 45.0f;
    stage_on(r, S_NOISE);
    r->use[S_NOISE] = noisy || hum;
    set(r, S_NOISE, RATA_DNS_REDUCE, noisy ? clampf((snr_goal - snr) * st, 3.0f, 18.0f) : 0.0f);
    if (hum) { set(r, S_NOISE, RATA_DNS_HUM, 24.0f); set(r, S_NOISE, RATA_DNS_HUM_FREQ, f0.hum_hz); set(r, S_NOISE, RATA_DNS_HUM_HARM, 8.0f); }
    if (r->use[S_NOISE]) { uint32_t k = 3u * r->sr; r->skip = k < r->n / 3u ? k : r->n / 3u; }

    if (!run_chain(r, 0, S_NOISE, true, &r->feat)) return;
    InterlockedExchange(&r->prog, 100);

    /* 3. Balance: the equalizer, solved by its response */
    stage_on(r, S_EQ);
    float want[NB], w[NB];
    bool  tone = false;
    for (int k = 0; k < 3; ++k) if (rata_feat_tone_off(&f0, k) != 0.0f) tone = true;
    for (int b = f0.low; b < 26; ++b) if (fabsf(f0.dev[b]) > 9.0f && f0.spec[b] > f0.lufs - 50.0f) tone = true;   /* a narrow one */
    eq_want(r, &r->feat, have, want, w);
    if (tone) eq_fit(r, want, w);
    if (r->goal.low_cut || (v && f0.dev[4] > 8.0f)) {
        set(r, S_EQ, RATA_EQ_BAND(0, RATA_EQB_TYPE), (float)RATA_EQT_LOW_CUT);
        set(r, S_EQ, RATA_EQ_BAND(0, RATA_EQB_FREQ), r->goal.low_cut ? (v && r->goal.speaker_hz < 75.0f ? 75.0f : r->goal.speaker_hz) : 75.0f);
        set(r, S_EQ, RATA_EQ_BAND(0, RATA_EQB_SLOPE), 2.0f);
    }
    const bool ess = v && f0.ess_db > -2.0f;
    if (ess) {
        const int b = RATA_EQ_NB - 1;
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_TYPE), (float)RATA_EQT_BELL);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_FREQ), 7000.0f);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_Q), 1.0f);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_DYN), (float)RATA_EQD_ABOVE);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_THRESH), clampf(r->feat.lufs - 8.0f, -80.0f, 0.0f));
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_RATIO), 4.0f);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_RANGE), -10.0f * st);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_ATTACK), 2.0f);
        set(r, S_EQ, RATA_EQ_BAND(b, RATA_EQB_RELEASE), 60.0f);
    }
    r->use[S_EQ] = eq_any(r);
    if (r->use[S_EQ] && !run_chain(r, S_EQ, S_EQ, true, &r->feat)) return;
    /* Once more with what came out: the pauses and the neighbours of each filter have moved */
    if (tone && r->use[S_EQ]) {
        float hz[NB];
        for (int b = 0; b < NB; ++b) hz[b] = band_hz(b);
        rata_equ_response(&r->nd[S_EQ]->fx, (double)r->sr, NULL, hz, have, NB);
        RataFxSettings old = r->nd[S_EQ]->fx;
        const RataFeat fe = r->feat;
        double c0 = 0.0, c1 = 0.0;
        for (int b = f0.low; b < 27; ++b) { double d = fabs(fe.dev[b]) - 2.5; if (d > 0.0) c0 += d * d; }
        float mean = 0.0f;
        for (int b = 10; b < 24; ++b) mean += have[b] / 14.0f;
        for (int b = 0; b < NB; ++b) have[b] -= mean;               /* dev has no level of its own */
        eq_want(r, &fe, have, want, w);
        eq_fit(r, want, w);
        if (!run_chain(r, S_EQ, S_EQ, true, &r->feat)) return;
        for (int b = f0.low; b < 27; ++b) { double d = fabs(r->feat.dev[b]) - 2.5; if (d > 0.0) c1 += d * d; }
        if (c1 >= c0) { r->nd[S_EQ]->fx = old; if (!run_chain(r, S_EQ, S_EQ, true, &r->feat)) return; }
    }
    InterlockedExchange(&r->prog, 250);

    /* 4. Level and how even it is: fitted together, each one changes the others */
    const RataFeat fl = r->feat;
    const float    sg = rata_feat_spread_goal(v);
    const bool uneven = fl.spread > sg + 2.0f;
    const bool level  = fabsf(fl.lufs - r->goal.lufs) > 1.5f;
    const float tp    = true_peak(r->use[S_EQ] ? r->buf[S_EQ] : r->use[S_NOISE] ? r->buf[S_NOISE] : r->use[S_GAIN] ? r->buf[S_GAIN] : r->in, r->n, r->sr);
    const bool over   = tp > r->goal.ceiling_db + 0.1f;
    stage_on(r, S_LEVEL); stage_on(r, S_COMP); stage_on(r, S_LIM);
    r->use[S_COMP]  = uneven;
    r->use[S_LEVEL] = fl.spread > sg + 5.0f;
    r->use[S_LIM]   = level || over || uneven;
    const bool only_gain = level && !over && !uneven && tp + r->goal.lufs - fl.lufs < r->goal.ceiling_db && !r->use[S_GAIN];
    double x[LM_P], lo[LM_P], hi[LM_P], dx[LM_P];
    if (only_gain) {                                               /* a plain change of level needs no limiter */
        r->use[S_LIM] = false; r->use[S_GAIN] = true;
        set(r, S_GAIN, RATA_GAI_LEVEL, r->goal.lufs - fl.lufs);
        strcpy(why, "Brings the level where it belongs");
        if (!run_chain(r, 0, S_LIM, true, &r->feat)) return;
    } else if (r->use[S_LIM]) {
        set(r, S_LIM, RATA_LIM_CEILING, r->goal.ceiling_db);
        set(r, S_LIM, RATA_LIM_ADAPT, 50.0f);
        set(r, S_LIM, RATA_LIM_LOOKAHEAD, 1.5f);
        set(r, S_LIM, RATA_LIM_TRUE_PEAK, 1.0f);
        if (r->use[S_LEVEL]) {
            set(r, S_LEVEL, RATA_NRM_TARGET, clampf(fl.lufs, -50.0f, -6.0f));
            set(r, S_LEVEL, RATA_NRM_WINDOW, v ? 400.0f : 3000.0f);
            set(r, S_LEVEL, RATA_NRM_RISE, v ? 6.0f : 2.0f);
            set(r, S_LEVEL, RATA_NRM_FALL, v ? 24.0f : 6.0f);
            set(r, S_LEVEL, RATA_NRM_CEILING, 0.0f);
            float g = fl.noise_db > -190.0f ? fl.noise_db + 8.0f : fl.lufs - 30.0f;
            set(r, S_LEVEL, RATA_NRM_GATE, clampf(g > fl.lufs - 22.0f ? fl.lufs - 22.0f : g, -80.0f, -20.0f));
            double a = clampf(0.6f * (fl.spread - sg) * st, 2.0f, 15.0f);
            lo[r->np] = 0.0; hi[r->np] = 18.0; dx[r->np] = 1.0; x[r->np] = a;
            par(r, S_LEVEL, RATA_NRM_MAX_GAIN, 0.0, 0.02);
            lo[r->np] = 0.0; hi[r->np] = 18.0; dx[r->np] = 1.0; x[r->np] = a;
            par(r, S_LEVEL, RATA_NRM_MAX_CUT, 0.0, 0.02);
        }
        if (r->use[S_COMP]) {
            set(r, S_COMP, RATA_CMP_KNEE, 9.0f);
            set(r, S_COMP, RATA_CMP_ATTACK, v ? 8.0f : 25.0f);
            set(r, S_COMP, RATA_CMP_RELEASE, v ? 120.0f : 250.0f);
            set(r, S_COMP, RATA_CMP_ADAPT, 50.0f);
            set(r, S_COMP, RATA_CMP_DETECT, 70.0f);
            set(r, S_COMP, RATA_CMP_SC_HPF, v ? 100.0f : 60.0f);
            lo[r->np] = fl.lufs - 18.0f; hi[r->np] = fl.lufs + 12.0f; dx[r->np] = 1.0; x[r->np] = fl.lufs - 2.0f;
            par(r, S_COMP, RATA_CMP_THRESH, x[r->np], 0.03);
            lo[r->np] = 1.0; hi[r->np] = v ? 6.0 : 3.5; dx[r->np] = 0.2; x[r->np] = v ? 2.5 : 1.8;
            par(r, S_COMP, RATA_CMP_RATIO, 1.0, 0.25);
        }
        lo[r->np] = -24.0; hi[r->np] = 48.0; dx[r->np] = 0.5; x[r->np] = clampf(r->goal.lufs - fl.lufs, -24.0f, 48.0f);
        par(r, S_LIM, RATA_LIM_INPUT, x[r->np], 0.0);
        if (lm(chain_res, chain_jac, r, x, lo, hi, dx, r->np, 6, 5e-3) < 0.0) return;
        for (int i = 0; i < r->np; ++i) set(r, r->pstage[i], r->ppar[i], (float)x[i]);
        /* one that came out doing nothing goes */
        const int first = r->pstage[0];
        const float *vl = r->nd[S_LEVEL]->fx.val, *vc = r->nd[S_COMP]->fx.val;
        if (r->use[S_LEVEL] && vl[RATA_NRM_MAX_GAIN] + vl[RATA_NRM_MAX_CUT] < 3.0f) r->use[S_LEVEL] = false;
        if (r->use[S_COMP] && vc[RATA_CMP_RATIO] < 1.1f) r->use[S_COMP] = false;
        if (!run_chain(r, first, S_LIM, true, &r->feat)) return;
        set(r, S_LIM, RATA_LIM_INPUT, (float)x[r->np - 1] + r->goal.lufs - r->feat.lufs);
        if (!run_chain(r, S_LIM, S_LIM, true, &r->feat)) return;
    }
    o->after = r->feat;
    const float* out = r->in;
    for (int s = 0; s < S_N; ++s) if (r->use[s]) out = r->buf[s];
    o->peak_after = true_peak(out + 2u * (size_t)r->skip, r->n - r->skip, r->sr);

    /* What each one is there for */
    for (int s = 0; s < S_N; ++s) {
        if (!r->use[s]) continue;
        RataRepairStep* t = &o->step[o->n++];
        t->type = kType[s];
        t->fx = r->nd[s]->fx;
        switch (s) {
        case S_GAIN:  strcpy(t->why, why); break;
        case S_NOISE:
            if (noisy && hum) snprintf(t->why, sizeof(t->why), "Lowers the background noise and the %.0f Hz hum", (double)f0.hum_hz);
            else if (hum)     snprintf(t->why, sizeof(t->why), "Takes the %.0f Hz hum away", (double)f0.hum_hz);
            else if ((o->after.lufs - o->after.noise_db) - snr > 2.0f) strcpy(t->why, "Lowers the background noise");
            else              strcpy(t->why, "Keeps the noise from coming up with the level");
            break;
        case S_EQ:
            if (tone && ess)            strcpy(t->why, "Evens lows, mids and highs, softens the S");
            else if (tone)              strcpy(t->why, "Evens lows, mids and highs");
            else if (ess)               strcpy(t->why, "Softens the S");
            else if (r->goal.low_cut)   strcpy(t->why, "Keeps from the speaker what it cannot play");
            else                        strcpy(t->why, "Removes the rumble");
            break;
        case S_LEVEL: strcpy(t->why, "Rides the level: far and near sound alike"); break;
        case S_COMP:  strcpy(t->why, "Brings loud and soft closer"); break;
        default:      strcpy(t->why, level ? "Brings the level up without a peak over the ceiling" : "No peak goes over the ceiling");
                      if (level && r->nd[S_LIM]->fx.val[RATA_LIM_INPUT] < 0.0f) strcpy(t->why, "Brings the level down, no peak over the ceiling");
                      break;
        }
    }
}

static DWORD WINAPI repair_main(LPVOID p)
{
    RataRepair* r = (RataRepair*)p;
    LARGE_INTEGER a, b, q;
    QueryPerformanceFrequency(&q);
    QueryPerformanceCounter(&a);
    repair(r);
    QueryPerformanceCounter(&b);
    r->res.runs = (int)r->runs;
    r->res.ms = (float)((double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)q.QuadPart);
    InterlockedExchange(&r->prog, 1000);
    InterlockedExchange(&r->done, 1);
    return 0;
}

RataRepair* rata_repair_start(float* lr, uint32_t frames, uint32_t sr, const RataGoal* goal)
{
    if (!lr || frames < sr * 2u || !goal) { free(lr); return NULL; }
    RataRepair* r = (RataRepair*)calloc(1, sizeof(*r));
    if (!r) { free(lr); return NULL; }
    r->in = lr; r->n = frames; r->sr = sr; r->goal = *goal;
    bool ok = true;
    for (int s = 0; s < S_N; ++s) {
        r->nd[s]  = (RataNode*)calloc(1, sizeof(RataNode));
        r->buf[s] = (float*)malloc((size_t)frames * 2u * sizeof(float));
        ok = ok && r->nd[s] && r->buf[s];
    }
    r->tmp = (float*)malloc((size_t)frames * 4u * sizeof(float));
    r->ear = heard_new(sr, false);
    ok = ok && r->tmp && r->ear;
    if (ok) r->th = CreateThread(NULL, 0, repair_main, r, 0, NULL);
    if (!r->th) { rata_repair_free(r); return NULL; }
    SetThreadPriority(r->th, THREAD_PRIORITY_BELOW_NORMAL);
    return r;
}

float rata_repair_progress(const RataRepair* r) { return r ? (float)r->prog / 1000.0f : 0.0f; }
const RataRepairResult* rata_repair_result(const RataRepair* r) { return r && r->done ? &r->res : NULL; }

void rata_repair_free(RataRepair* r)
{
    if (!r) return;
    InterlockedExchange(&r->stop, 1);
    if (r->th) { WaitForSingleObject(r->th, INFINITE); CloseHandle(r->th); }
    for (int s = 0; s < S_N; ++s) { free(r->nd[s]); free(r->buf[s]); }
    free(r->tmp); free(r->in);
    rata_heard_destroy(r->ear);
    free(r);
}
