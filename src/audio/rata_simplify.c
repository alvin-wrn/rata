#include "audio/rata_simplify.h"
#include "audio/processors/rata_proc.h"
#include "audio/processors/rata_fx_family.h"
#include "audio/rata_eq.h"
#include "audio/rata_fft.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef RataSimplifyStep Step;
typedef RataSimCand      Cand;

#define MAX_TH 16
#define MAX_C  512                     /* proposals looked at together */

struct RataSimplify {
    uint32_t            sr;
    HANDLE              th;
    volatile LONG       stop, done, runs;
    RataSimplifyResult  res;
};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---------------------------------------------------------------------------------------------
   The sounds it is tried on
   --------------------------------------------------------------------------------------------- */

#define TEST_S 8.0

static float noise(uint32_t* s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return (float)(int32_t)*s * (1.0f / 2147483648.0f); }

/* Noise that falls 3 dB each octave */
static float pink(uint32_t* s, float st[3])
{
    const float w = noise(s);
    st[0] = 0.99765f * st[0] + w * 0.0990460f;
    st[1] = 0.96300f * st[1] + w * 0.2965164f;
    st[2] = 0.57000f * st[2] + w * 1.0526913f;
    return (st[0] + st[1] + st[2] + w * 0.1848f) * 0.55f;
}

static void put(float* lr, uint32_t n, uint32_t i, double l, double r)
{
    if (i < n) { lr[2u * i] += (float)l; lr[2u * i + 1u] += (float)r; }
}

static void test_sound(float* lr, uint32_t n, double sr)
{
    uint32_t s = 0x2545F491u;
    float    p0[3] = { 0 }, p1[3] = { 0 }, p2[3] = { 0 };
    const uint32_t step = (uint32_t)(0.3 * sr);
    memset(lr, 0, (size_t)n * 2u * sizeof(float));
    /* Noise from hardly anything to over full scale, part of it different on each side */
    static const float kDb[8] = { -88.0f, -72.0f, -56.0f, -42.0f, -30.0f, -20.0f, -11.0f, -3.0f };
    for (uint32_t i = 0; i < 8u * step; ++i) {
        const float g = powf(10.0f, kDb[i / step] / 20.0f), c = pink(&s, p0), a = pink(&s, p1), b = pink(&s, p2);
        put(lr, n, i, g * (0.8f * c + 0.6f * a), g * (0.8f * c + 0.6f * b));
    }
    /* Plucked notes, louder and louder, from side to side */
    static const double kHz[9] = { 55.0, 82.4, 130.8, 220.0, 329.6, 523.3, 987.8, 1760.0, 110.0 };
    double at = 2.5;
    for (int k = 0; k < 9; ++k, at += 0.2) {
        const double g = pow(10.0, (-34.0 + 3.8 * k) / 20.0), pan = k % 3 == 0 ? 0.5 : k % 3 == 1 ? 0.1 : 0.9;
        for (uint32_t i = 0; i < (uint32_t)(0.45 * sr); ++i) {
            const double t = i / sr;
            double v = 0.0;
            for (int h = 1; h <= 24 && h * kHz[k] < 0.45 * sr; ++h) v += sin(2.0 * M_PI * h * kHz[k] * t + h * 0.7) * exp(-t * (4.0 + 1.5 * h)) / h;
            v *= g * 0.9 * (t < 0.001 ? t / 0.001 : 1.0);
            put(lr, n, (uint32_t)(at * sr) + i, v * 2.0 * (1.0 - pan), v * 2.0 * pan);
        }
    }
    /* Hits: a drum, a snare on the right, a click on the left */
    at = 4.75;
    for (int k = 0; k < 4; ++k, at += 0.24) {
        const double g = 0.25 * (k + 1);
        for (uint32_t i = 0; i < (uint32_t)(0.2 * sr); ++i) {
            const double t = i / sr, d = g * sin(2.0 * M_PI * (50.0 * t + 6.0 * (1.0 - exp(-t * 60.0)))) * exp(-t * 18.0), e = 0.5 * g * noise(&s) * exp(-t * 45.0);
            put(lr, n, (uint32_t)(at * sr) + i, d, d);
            put(lr, n, (uint32_t)((at + 0.12) * sr) + i, 0.2 * e, e);
        }
        put(lr, n, (uint32_t)((at + 0.06) * sr), 0.9 * g, 0.1 * g);
    }
    /* A voice that goes up, in the middle; with the highs of its consonants */
    static const double kF[4] = { 600.0, 1150.0, 2600.0, 3400.0 };
    double ph = 0.0, y1[4] = { 0 }, y2[4] = { 0 };
    for (uint32_t i = 0; i < (uint32_t)(0.9 * sr); ++i) {
        const double t = i / sr, f = 115.0 * pow(2.0, 0.9 * t + 0.03 * sin(2.0 * M_PI * 5.5 * t));
        double v = 0.0, x = 0.002 * noise(&s);
        ph += f / sr;
        if (ph >= 1.0) { ph -= 1.0; x += 1.0; }
        for (int k = 0; k < 4; ++k) {
            const double r = exp(-M_PI * (70.0 + 30.0 * k) / sr), y = x + 2.0 * r * cos(2.0 * M_PI * kF[k] / sr) * y1[k] - r * r * y2[k];
            y2[k] = y1[k]; y1[k] = y;
            v += y * (1.0 - r) * (k & 1 ? -1.0 : 1.0);
        }
        if (t > 0.5 && t < 0.6) v += 0.12 * noise(&s);
        v *= 2.2 * sin(M_PI * t / 0.9);
        put(lr, n, (uint32_t)(5.8 * sr) + i, v, v);
    }
    /* Held tones, one of them only in what is different between the sides; and then what rings, in silence */
    for (uint32_t i = 0; i < (uint32_t)(0.5 * sr); ++i) {
        const double t = i / sr, e = 0.09 * sin(M_PI * t / 0.5), a = e * (sin(2.0 * M_PI * 220.0 * t) + 0.5 * sin(2.0 * M_PI * 3300.0 * t)), b = e * sin(2.0 * M_PI * 660.0 * t);
        put(lr, n, (uint32_t)(6.7 * sr) + i, a + b, a - b);
    }
    /* Something far too loud: a limiter that waits for it is there for a reason */
    for (uint32_t i = 0; i < (uint32_t)(0.1 * sr); ++i) {
        const double t = i / sr, v = 4.0 * exp(-t * 30.0) * (sin(2.0 * M_PI * 180.0 * t) + 0.3 * noise(&s));
        put(lr, n, (uint32_t)(7.25 * sr) + i, v, 0.8 * v);
    }
}

/* ---------------------------------------------------------------------------------------------
   Hearing the difference
   --------------------------------------------------------------------------------------------- */

#define NBAND 40
#define NSIG  4                        /* left, right, middle, sides */

typedef struct Ear {
    int    n, hop, nb, frames, k0[NBAND], k1[NBAND];
    bool   low[NBAND];                 /* where the waveform counts too */
    float *win, *tw, *re, *im;         /* of the original: spectra, frames x n */
    float *mask;                       /* frames x NSIG x NBAND: what its own sound hides */
} Ear;

typedef struct Audio {
    uint32_t     sr, len;
    float       *in, *side;
    float*       want;                 /* what the original gives */
    uint32_t     want_lat;
    Ear          ear[2];               /* one fine in pitch, one fine in time */
    /* The sound before each step of the chain the proposals start from */
    float**      at;
    uint32_t*    at_lat;
    int          at_n;
} Audio;

static void ear_free(Ear* e) { free(e->win); free(e->tw); free(e->re); free(e->im); free(e->mask); memset(e, 0, sizeof(*e)); }

static void spectrum(const Ear* e, const float* lr, uint32_t len, int f, float* re, float* im)
{
    const uint32_t at = (uint32_t)f * (uint32_t)e->hop;
    for (int i = 0; i < e->n; ++i) {
        const uint32_t k = at + (uint32_t)i;
        re[i] = k < len ? lr[2u * k] * e->win[i] : 0.0f;
        im[i] = k < len ? lr[2u * k + 1u] * e->win[i] : 0.0f;
    }
    rata_fft(e->tw, e->n, e->n, re, im);
}

/* Line k of left, right, middle and sides, out of the transform of left + i right */
static inline void line_of(const float* re, const float* im, int n, int k, float v[8])
{
    const int   j = n - k;
    const float lr = 0.5f * (re[k] + re[j]), li = 0.5f * (im[k] - im[j]), rr = 0.5f * (im[k] + im[j]), ri = 0.5f * (re[j] - re[k]);
    v[0] = lr; v[1] = li; v[2] = rr; v[3] = ri;
    v[4] = 0.70711f * (lr + rr); v[5] = 0.70711f * (li + ri); v[6] = 0.70711f * (lr - rr); v[7] = 0.70711f * (li - ri);
}

static void powers(const Ear* e, const float* re, const float* im, float* p)
{
    for (int b = 0; b < e->nb; ++b) {
        double s[NSIG] = { 0.0 };
        for (int k = e->k0[b]; k < e->k1[b]; ++k) {
            float v[8];
            line_of(re, im, e->n, k, v);
            for (int c = 0; c < NSIG; ++c) s[c] += (double)v[2 * c] * v[2 * c] + (double)v[2 * c + 1] * v[2 * c + 1];
        }
        for (int c = 0; c < NSIG; ++c) p[c * NBAND + b] = (float)s[c];
    }
}

/* n48: its length at 48 kHz */
static bool ear_make(Ear* e, int n48, const float* lr, uint32_t len, uint32_t sr)
{
    int n = n48;
    while (n * 48000.0 / sr < 0.71 * n48) n *= 2;
    while (n > 64 && n * 48000.0 / sr > 1.42 * n48) n /= 2;
    e->n = n; e->hop = n / 2;
    e->frames = (int)(len / (uint32_t)e->hop);
    e->win  = (float*)malloc((size_t)n * sizeof(float));
    e->tw   = (float*)malloc((size_t)n * sizeof(float));
    e->re   = (float*)malloc((size_t)e->frames * (size_t)n * sizeof(float));
    e->im   = (float*)malloc((size_t)e->frames * (size_t)n * sizeof(float));
    e->mask = (float*)malloc((size_t)e->frames * NSIG * NBAND * sizeof(float));
    if (!e->win || !e->tw || !e->re || !e->im || !e->mask) return false;
    for (int i = 0; i < n; ++i) e->win[i] = (float)((0.5 - 0.5 * cos(2.0 * M_PI * (i + 0.5) / n)) * sqrt(8.0 / 3.0) / n);
    rata_fft_table(e->tw, n);
    /* Bands as wide as those of the ear, at least one line */
    const double top = sr * 0.45 < 18000.0 ? sr * 0.45 : 18000.0;
    double f = 30.0;
    int    k = 1;
    e->nb = 0;
    while (e->nb < NBAND && f < top) {
        f += 24.7 * (4.37 * f / 1000.0 + 1.0);
        int q = (int)lround((f < top ? f : top) * n / sr);
        if (q <= k) continue;
        e->k0[e->nb] = k; e->k1[e->nb] = q;
        e->low[e->nb] = (double)k * sr / n < 2000.0;
        e->nb++;
        k = q;
    }
    /* What a sound hides: a little below it, more above, and for a moment after it; all 20 dB under it */
    const float down = powf(10.0f, -2.7f), up = 0.1f, later = powf(10.0f, -0.06f * 1000.0f * (float)e->hop / (float)sr);
    float p[NSIG * NBAND], old[NSIG * NBAND] = { 0 }, quiet[NBAND];
    for (int b = 0; b < e->nb; ++b) {                                  /* what nobody hears at all, with full scale as loud as it gets */
        const float f = 0.0005f * (float)(e->k0[b] + e->k1[b]) * (float)sr / (float)n, t = 3.64f * powf(f, -0.8f) - 6.5f * expf(-0.6f * (f - 3.3f) * (f - 3.3f)) + 0.001f * f * f * f * f;
        quiet[b] = powf(10.0f, 0.1f * (clampf(t, 5.0f, 40.0f) - 103.0f)) + 1e-10f;
    }
    for (int i = 0; i < e->frames; ++i) {
        float *re = e->re + (size_t)i * (size_t)n, *im = e->im + (size_t)i * (size_t)n, *m = e->mask + (size_t)i * NSIG * NBAND;
        spectrum(e, lr, len, i, re, im);
        powers(e, re, im, p);
        for (int c = NSIG - 1; c >= 0; --c) {
            float* q = p + c * NBAND;
            for (int b = 0; b < e->nb; ++b) q[b] += 0.003f * (p[b] + p[NBAND + b]);     /* the other side hides a little too */
            for (int b = 1; b < e->nb; ++b)      if (q[b - 1] * up > q[b])   q[b] = q[b - 1] * up;
            for (int b = e->nb - 2; b >= 0; --b) if (q[b + 1] * down > q[b]) q[b] = q[b + 1] * down;
            for (int b = 0; b < e->nb; ++b) {
                const float o = old[c * NBAND + b] * later;
                if (o > q[b]) q[b] = o;
                old[c * NBAND + b] = q[b];
                m[c * NBAND + b] = 0.01f * q[b] + quiet[b];
            }
        }
    }
    return true;
}

typedef struct Heard { double mean, p99, p999, moment, wave; } Heard;   /* dB; moment: the worst of all moments, over all bands */

/* Level of every band at every moment against the original, as far as it is heard. Under 2 kHz the waves
   have to be the same too, so it can still be mixed with other sounds of the same source. buf: 2 n floats */
static void ear_judge(const Ear* e, const float* lr, uint32_t len, Heard* o, float* buf)
{
    enum { H = 2000 };
    uint32_t hist[H + 1], cells = 0, wn = 0;
    double   sum = 0.0, we = 0.0, top = 0.0;
    o->moment = 0.0;
    float    pa[NSIG * NBAND], pb[NSIG * NBAND], *re = buf, *im = buf + e->n;
    memset(hist, 0, sizeof(hist));
    for (int i = 0; i < e->frames; ++i) {
        const float *ore = e->re + (size_t)i * (size_t)e->n, *oim = e->im + (size_t)i * (size_t)e->n, *m = e->mask + (size_t)i * NSIG * NBAND;
        spectrum(e, lr, len, i, re, im);
        powers(e, ore, oim, pa);
        powers(e, re, im, pb);
        double here = 0.0;
        for (int b = 0; b < e->nb; ++b) {
            for (int c = 0; c < NSIG; ++c) {
                const float k = m[c * NBAND + b], a = pa[c * NBAND + b], q = pb[c * NBAND + b];
                if (a < k && q < k) continue;
                float d = 10.0f * fabsf(log10f((q + k) / (a + k)));
                if (!(d < 100.0f)) d = 100.0f;
                sum += d; here += d; ++cells;
                if (d > top) top = d;
                const int h = (int)(d * 100.0f);
                hist[h < H ? h : H]++;
            }
            if (!e->low[b]) continue;
            double er[2] = { 0.0, 0.0 };
            for (int k = e->k0[b]; k < e->k1[b]; ++k) {
                float v[8], w[8];
                line_of(ore, oim, e->n, k, v);
                line_of(re, im, e->n, k, w);
                for (int c = 0; c < 2; ++c) er[c] += (double)(v[2 * c] - w[2 * c]) * (v[2 * c] - w[2 * c]) + (double)(v[2 * c + 1] - w[2 * c + 1]) * (v[2 * c + 1] - w[2 * c + 1]);
            }
            for (int c = 0; c < 2; ++c) {
                const float k = m[c * NBAND + b], a = pa[c * NBAND + b];
                if (a < k) continue;
                const double r = er[c] / (a + k);
                we += r < 4.0 ? r : 4.0; ++wn;
            }
        }
        here /= e->nb * NSIG;
        if (here > o->moment) o->moment = here;
    }
    uint32_t at = 0;
    o->p99 = o->p999 = -1.0;
    for (int h = H; h >= 0 && o->p99 < 0.0; --h) {
        at += hist[h];
        const double v = fmin((h + 1) * 0.01, top);
        if (o->p999 < 0.0 && at > cells / 1000u) o->p999 = v;
        if (at > cells / 200u) o->p99 = v;
    }
    if (o->p99 < 0.0) o->p99 = 0.0;
    if (o->p999 < 0.0) o->p999 = 0.0;
    o->mean = cells ? sum / cells : 0.0;
    o->wave  = wn ? we / wn : 0.0;
}

/* ---------------------------------------------------------------------------------------------
   Running chains
   --------------------------------------------------------------------------------------------- */

static bool run_step(RataSimplify* m, const Audio* a, const Step* st, float* lr, uint32_t* lat)
{
    RataProcState* d = (RataProcState*)calloc(1, sizeof(RataProcState));
    if (!d) return false;
    RataProcCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.sr = a->sr;
    rata_proc_state_reset(d);
    d->on_fade = 1.0f;
    if (st->nd.proc_type == RATA_APROC_VIBRATO) d->vib = rata_vib_create(a->sr);
    else                                        d->fx  = rata_fx_dsp_create(st->nd.proc_type, a->sr, &st->nd.fx);
    const bool ok = d->vib || d->fx;
    if (ok) {
        for (uint32_t i = 0; i < a->len && !m->stop; i += 256u) {
            ctx.sc = st->side ? a->side + 2u * (size_t)(i > *lat ? i - *lat : 0u) : NULL;
            rata_proc_process(d, &st->nd, lr + 2u * (size_t)i, a->len - i < 256u ? a->len - i : 256u, &ctx);
        }
        *lat += rata_proc_latency(d, &st->nd, a->sr);
    }
    if (d->vib) rata_vib_destroy(d->vib);
    if (d->fx)  rata_fx_dsp_destroy(d->fx);
    free(d);
    InterlockedIncrement(&m->runs);
    return ok && !m->stop;
}

static void audio_close(Audio* a)
{
    for (int i = 0; i < a->at_n; ++i) free(a->at[i]);
    free(a->at); free(a->at_lat);
    free(a->in); free(a->side); free(a->want);
    ear_free(&a->ear[0]); ear_free(&a->ear[1]);
    memset(a, 0, sizeof(*a));
}

/* Keeps the sound before each step of s and returns the one after the last (the caller frees it) */
static float* audio_stages(RataSimplify* m, Audio* a, const Step* s, int n, uint32_t* lat)
{
    const size_t size = (size_t)a->len * 2u * sizeof(float);
    for (int i = 0; i < a->at_n; ++i) free(a->at[i]);
    a->at_n = 0;
    float* lr = (float*)malloc(size);
    if (!lr) return NULL;
    memcpy(lr, a->in, size);
    *lat = 0;
    for (int i = 0; i < n; ++i) {
        a->at[i] = (float*)malloc(size);
        if (!a->at[i]) { free(lr); return NULL; }
        memcpy(a->at[i], lr, size);
        a->at_lat[i] = *lat;
        a->at_n = i + 1;
        if (!run_step(m, a, &s[i], lr, lat)) { free(lr); return NULL; }
    }
    return lr;
}

/* Without the delay of what processors look ahead: RATA makes up for it wherever sounds meet */
static void undelay(float* lr, uint32_t len, uint32_t lat)
{
    if (!lat || lat >= len) return;
    memmove(lr, lr + 2u * (size_t)lat, (size_t)(len - lat) * 2u * sizeof(float));
    memset(lr + 2u * (size_t)(len - lat), 0, (size_t)lat * 2u * sizeof(float));
}

static bool audio_open(RataSimplify* m, Audio* a, const Step* s, int n)
{
    a->sr  = m->sr;
    a->len = (uint32_t)(TEST_S * m->sr);
    a->in     = (float*)malloc((size_t)a->len * 2u * sizeof(float));
    a->side   = (float*)calloc((size_t)a->len + 256u, 2u * sizeof(float));
    a->at     = (float**)calloc((size_t)n + 1u, sizeof(float*));
    a->at_lat = (uint32_t*)calloc((size_t)n + 1u, sizeof(uint32_t));
    if (!a->in || !a->side || !a->at || !a->at_lat) return false;
    test_sound(a->in, a->len, m->sr);
    /* What arrives at a Sidechain: the same kind of sound, at other moments */
    for (uint32_t i = 0; i < a->len; ++i) {
        const uint32_t k = (i + (uint32_t)(2.9 * m->sr)) % a->len;
        a->side[2u * i] = 0.7f * a->in[2u * k + 1u]; a->side[2u * i + 1u] = 0.7f * a->in[2u * k];
    }
    a->want = audio_stages(m, a, s, n, &a->want_lat);
    if (!a->want) return false;
    undelay(a->want, a->len, a->want_lat);
    return ear_make(&a->ear[0], 1024, a->want, a->len, a->sr) && ear_make(&a->ear[1], 256, a->want, a->len, a->sr);
}

static void audio_judge(RataSimplify* m, const Audio* a, Cand* c)
{
    const size_t size = (size_t)a->len * 2u * sizeof(float);
    uint32_t     lat = c->first < a->at_n ? a->at_lat[c->first] : 0u;
    float*       lr = (float*)malloc(size + 2u * (size_t)a->ear[0].n * sizeof(float));
    c->ok = false; c->cost = c->diff = 1e9f;
    if (!lr) return;
    memcpy(lr, a->at[c->first < a->at_n ? c->first : 0], size);
    for (int i = c->first; i < c->n; ++i) if (!run_step(m, a, &c->s[i], lr, &lat)) { free(lr); return; }
    if (lat <= a->want_lat) {
        undelay(lr, a->len, lat);
        c->ok = true; c->cost = c->diff = 0.0f;
        for (int e = 0; e < 2; ++e) {
            Heard h;
            ear_judge(&a->ear[e], lr, a->len, &h, lr + 2u * (size_t)a->len);
            if (h.mean > 0.12 || h.p99 > 0.6 || h.p999 > 2.0 || h.moment > 1.0 || h.wave > 0.02) c->ok = false;
            c->cost += (float)(h.mean * 4.0 + h.p99 + h.p999 * 0.3 + h.moment + h.wave * 10.0);
            if ((float)h.p99 > c->diff) c->diff = (float)h.p99;
        }
    }
    free(lr);
}

/* ---------------------------------------------------------------------------------------------
   Proposals
   --------------------------------------------------------------------------------------------- */

static bool set_val(Step* s, int i, float v)
{
    const RataFxDef* d = rata_node_fx_def(&s->nd);
    if (!d || i < 0 || i >= d->n_params || !(v >= d->params[i].hard_lo - 0.005f) || !(v <= d->params[i].hard_hi + 0.005f)) return false;
    rata_fx_set_value(&s->nd.fx, d, i, v);
    return true;
}
static float get_val(const Step* s, int i) { return s->nd.fx.val[i]; }

static void make_type(Step* s, int type)
{
    s->nd.proc_type = type;
    rata_node_init_defaults(&s->nd);
    s->side = false;
}

/* ---- Levels ---- */

/* Settings that are a level of what comes in: for a sound g dB lower, they are g lower too */
static int level_settings(const Step* s, int* o)
{
    const float* v = s->nd.fx.val;
    int n = 0;
    switch (s->nd.proc_type) {
    case RATA_APROC_COMPRESSOR: if (!s->side) { o[n++] = RATA_CMP_THRESH; if (v[RATA_CMP_UP_RANGE] > 0.0f) o[n++] = RATA_CMP_UP_THRESH; } break;
    case RATA_APROC_GATE:       if (!s->side) o[n++] = RATA_GTE_THRESH; break;
    case RATA_APROC_DELAY:      if (v[RATA_DLY_DUCK] > 0.0f) o[n++] = RATA_DLY_DUCK_THRESH; break;
    case RATA_APROC_REVERB:     if (v[RATA_RVB_DUCK] > 0.0f) o[n++] = RATA_RVB_DUCK_THRESH; break;
    case RATA_APROC_FILTER:     if (v[RATA_FLT_ENV] != 0.0f) o[n++] = RATA_FLT_ENV_THRESH; break;
    case RATA_APROC_EQ:
        for (int b = 0; b < RATA_EQ_NB; ++b)
            if (v[RATA_EQ_BAND(b, RATA_EQB_TYPE)] >= 0.5f && v[RATA_EQ_BAND(b, RATA_EQB_DYN)] >= 0.5f) o[n++] = RATA_EQ_BAND(b, RATA_EQB_THRESH);
        break;
    default: break;
    }
    return n;
}

static bool shift_levels(Step* s, float g)
{
    int  k[RATA_EQ_NB + 2];
    const int n = level_settings(s, k);
    bool ok = true;
    for (int i = 0; i < n; ++i) ok = ok && set_val(s, k[i], get_val(s, k[i]) + g);
    return ok;
}

/* g dB more at its output */
static bool add_output(Step* s, float g)
{
    int i = -1;
    switch (s->nd.proc_type) {
    case RATA_APROC_COMPRESSOR: i = RATA_CMP_MAKEUP; break;
    case RATA_APROC_EQ:         i = RATA_EQ_OUTPUT;  break;
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:       i = RATA_DRV_OUTPUT; break;
    case RATA_APROC_DELAY:      i = RATA_DLY_OUTPUT; break;
    case RATA_APROC_REVERB:     i = RATA_RVB_OUTPUT; break;
    case RATA_APROC_MIC:        i = RATA_MIC_OUTPUT; break;
    case RATA_APROC_TRANSIENT:  i = RATA_TRS_OUTPUT; break;
    case RATA_APROC_MODULATION: i = RATA_MOD_OUTPUT; break;
    case RATA_APROC_FILTER:     i = RATA_FLT_OUTPUT; break;
    case RATA_APROC_GAIN:       i = RATA_GAI_LEVEL;  break;
    case RATA_APROC_LIMITER:
        return set_val(s, RATA_LIM_INPUT, get_val(s, RATA_LIM_INPUT) + g) && set_val(s, RATA_LIM_CEILING, get_val(s, RATA_LIM_CEILING) + g);
    case RATA_APROC_NORMALIZE: {
        const int sd = (int)lroundf(get_val(s, RATA_NRM_STANDARD));
        if (sd > 0 && sd < RATA_LOUD_STD_COUNT) {          /* a standard's level, moved: it says it itself */
            if (!set_val(s, RATA_NRM_STANDARD, 0.0f) || !set_val(s, RATA_NRM_MEASURE, (float)RATA_NRMM_LOUDNESS) ||
                !set_val(s, RATA_NRM_TARGET, rata_loud_std[sd].lufs) || !set_val(s, RATA_NRM_CEILING, rata_loud_std[sd].tp - 0.5f)) return false;
        }
        return set_val(s, RATA_NRM_TARGET, get_val(s, RATA_NRM_TARGET) + g) && set_val(s, RATA_NRM_CEILING, get_val(s, RATA_NRM_CEILING) + g);
    }
    default: return false;
    }
    return set_val(s, i, get_val(s, i) + g);
}

static bool add_input(Step* s, float g)
{
    switch (s->nd.proc_type) {
    case RATA_APROC_LIMITER:    return set_val(s, RATA_LIM_INPUT, get_val(s, RATA_LIM_INPUT) + g);
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:       return set_val(s, RATA_DRV_INPUT, get_val(s, RATA_DRV_INPUT) + g);
    default:                    return shift_levels(s, -g) && add_output(s, g);
    }
}

static bool drawn(const Step* s) { const RataEqCurve* c = &s->nd.fx.curve[0]; return c->enabled && !rata_fx_curve_is_default(c, RATA_FXC_EQ); }

/* A processor that only changes the level, and by how much */
static bool only_level(const Step* s, float* g)
{
    if (s->nd.proc_type == RATA_APROC_GAIN) {
        float lv[2];
        if (!rata_gain_levels(&s->nd.fx, lv) || !(lv[0] > 1e-5f) || fabsf(lv[0] - lv[1]) > 1e-5f * lv[0]) return false;
        *g = 20.0f * log10f(lv[0]);
        return true;
    }
    if (s->nd.proc_type == RATA_APROC_EQ) {
        const float* v = s->nd.fx.val;
        for (int b = 0; b < RATA_EQ_NB; ++b) if (v[RATA_EQ_BAND(b, RATA_EQB_TYPE)] >= 0.5f) return false;
        *g = v[RATA_EQ_OUTPUT];
        return !drawn(s) && v[RATA_EQ_MIX] >= 99.99f;
    }
    return false;
}

/* ---- Gain and Gain ---- */

typedef struct GainAs { float m[2][2], lv[2], delay[2], mono; bool dc; } GainAs;

static void gain_read(const Step* s, GainAs* o)
{
    static const float kM[7][2][2] = {
        { { 1.0f, 0.0f }, { 0.0f, 1.0f } }, { { 0.0f, 1.0f }, { 1.0f, 0.0f } }, { { 0.5f, 0.5f }, { 0.5f, 0.5f } }, { { 1.0f, 0.0f }, { 1.0f, 0.0f } },
        { { 0.0f, 1.0f }, { 0.0f, 1.0f } }, { { 0.5f, 0.5f }, { 0.5f, 0.5f } }, { { 0.5f, -0.5f }, { -0.5f, 0.5f } } };
    const float* v = s->nd.fx.val;
    const int    c = (int)clampf(roundf(v[RATA_GAI_CHANNELS]), 0.0f, 6.0f);
    const float  w = clampf(v[RATA_GAI_WIDTH] * 0.01f, 0.0f, 4.0f), a = 0.5f * (1.0f + w), b = 0.5f * (1.0f - w), off = v[RATA_GAI_DELAY_LR];
    for (int i = 0; i < 2; ++i) { o->m[0][i] = a * kM[c][0][i] + b * kM[c][1][i]; o->m[1][i] = b * kM[c][0][i] + a * kM[c][1][i]; }
    rata_gain_levels(&s->nd.fx, o->lv);
    o->delay[0] = v[RATA_GAI_DELAY] + (off < 0.0f ? -off : 0.0f);
    o->delay[1] = v[RATA_GAI_DELAY] + (off > 0.0f ? off : 0.0f);
    o->mono = v[RATA_GAI_MONO_BELOW] > 10.5f ? v[RATA_GAI_MONO_BELOW] : 0.0f;
    o->dc   = v[RATA_GAI_DC] >= 0.5f;
}

static bool near0(float a, float s) { return fabsf(a) <= 2e-4f * s + 1e-9f; }

/* The channel routing, width and levels that make a matrix; false: none does */
static bool gain_matrix(float t[2][2], int* ch, float* width, float lv[2])
{
    const float s = fabsf(t[0][0]) + fabsf(t[0][1]) + fabsf(t[1][0]) + fabsf(t[1][1]);
    for (int c = 0; c < 2; ++c) {                                  /* as they come, and swapped */
        /* the rows are lv0 (p q) and lv1 (q p), with p + q = 1 and p - q the width */
        const float a = t[0][c], b = t[0][1 - c], d = t[1][c], e = t[1][1 - c], l0 = a + b, l1 = d + e;
        if (near0(l0, s) && near0(l1, s)) continue;
        const float w = fabsf(l0) > fabsf(l1) ? (a - b) / l0 : (e - d) / l1, p = 0.5f * (1.0f + w), q = 0.5f * (1.0f - w);
        if (w < -1e-4f || w > 4.0f || !near0(l0 * p - a, s) || !near0(l0 * q - b, s) || !near0(l1 * q - d, s) || !near0(l1 * p - e, s)) continue;
        *ch = c == 0 ? RATA_GCH_STEREO : RATA_GCH_SWAP; *width = w < 0.0f ? 0.0f : w; lv[0] = l0; lv[1] = l1;
        return true;
    }
    *width = 1.0f;
    if (near0(t[0][1], s) && near0(t[1][1], s)) { *ch = RATA_GCH_LEFT;  lv[0] = t[0][0]; lv[1] = t[1][0]; return true; }
    if (near0(t[0][0], s) && near0(t[1][0], s)) { *ch = RATA_GCH_RIGHT; lv[0] = t[0][1]; lv[1] = t[1][1]; return true; }
    if (near0(t[0][0] - t[0][1], s) && near0(t[1][0] - t[1][1], s)) { *ch = RATA_GCH_MONO; lv[0] = 2.0f * t[0][0]; lv[1] = 2.0f * t[1][0]; return true; }
    if (near0(t[0][0] + t[0][1], s) && near0(t[1][0] + t[1][1], s)) { *ch = RATA_GCH_SIDE; lv[0] = 2.0f * t[0][0]; lv[1] = 2.0f * t[1][1]; return true; }
    return false;
}

static bool merge_gain(const Step* a, const Step* b, Step* o)
{
    GainAs x, y;
    gain_read(a, &x);
    gain_read(b, &y);
    const bool diag = near0(y.m[0][1], 1.0f) && near0(y.m[1][0], 1.0f);     /* the second one does not mix the sides */
    if (!diag && (x.delay[0] != x.delay[1] || x.mono > 0.0f)) return false;
    if (y.mono > 0.0f && fabsf(x.lv[0] - x.lv[1]) > 1e-4f * fabsf(x.lv[0])) return false;
    float t[2][2], lv[2], w;
    int   ch;
    if (x.mono > 0.0f) {                                                   /* its lows are made mono before its levels */
        if (!gain_matrix(x.m, &ch, &w, lv)) return false;
        for (int i = 0; i < 2; ++i) lv[i] *= x.lv[i] * y.m[i][i] * y.lv[i];
    } else {
        for (int i = 0; i < 2; ++i) for (int k = 0; k < 2; ++k) t[i][k] = y.m[i][0] * x.lv[0] * x.m[0][k] + y.m[i][1] * x.lv[1] * x.m[1][k];
        if (!gain_matrix(t, &ch, &w, lv)) return false;
        for (int i = 0; i < 2; ++i) lv[i] *= y.lv[i];
    }
    const float p0 = fabsf(lv[0]), p1 = fabsf(lv[1]), hi = p0 > p1 ? p0 : p1, lo = p0 > p1 ? p1 : p0;
    const float d0 = x.delay[0] + y.delay[0], d1 = x.delay[1] + y.delay[1], mono = x.mono > y.mono ? x.mono : y.mono;
    float pan = hi > 0.0f ? acosf(clampf(lo / hi, 0.0f, 1.0f)) / 1.5707963f * 100.0f : 0.0f;
    if (pan < 0.1f) pan = 0.0f;
    *o = *a;
    make_type(o, RATA_APROC_GAIN);
    return set_val(o, RATA_GAI_LEVEL, hi > 1e-6f ? 20.0f * log10f(hi) : -120.0f) && set_val(o, RATA_GAI_PAN, p1 > p0 ? pan : -pan) &&
           set_val(o, RATA_GAI_CHANNELS, (float)ch) && set_val(o, RATA_GAI_WIDTH, w * 100.0f) && (mono <= 0.0f || set_val(o, RATA_GAI_MONO_BELOW, mono)) &&
           set_val(o, RATA_GAI_INV_L, lv[0] < 0.0f ? 1.0f : 0.0f) && set_val(o, RATA_GAI_INV_R, lv[1] < 0.0f ? 1.0f : 0.0f) &&
           set_val(o, RATA_GAI_DELAY, d0 < d1 ? d0 : d1) && set_val(o, RATA_GAI_DELAY_LR, d1 - d0) && set_val(o, RATA_GAI_DC, x.dc || y.dc ? 1.0f : 0.0f);
}

/* ---- Equalizers ---- */

#define NGRID RATA_SIMPLIFY_GRID
static float grid_hz(int i) { return 20.0f * powf(1000.0f, (float)i / (float)(NGRID - 1)); }

/* How far a drawn curve is from want: the most, and in sum (with more weight the farther) */
static float curve_miss(const RataEqCurve* c, const float* want, float* worst, int* at)
{
    float s = 0.0f, w = 0.0f;
    for (int i = 0; i < NGRID; ++i) {
        const float e = fabsf(want[i] - rata_eq_eval(c, (float)i / (float)(NGRID - 1)));
        s += e * e * e * e;
        if (e > w) { w = e; if (at) *at = i; }
    }
    *worst = w;
    return s;
}

float rata_simplify_fit(const float* want, RataEqCurve* c, float tol, float lo, float hi)
{
    const float gap = 0.004f;
    float worst = 0.0f;
    c->num_pts = 2;
    c->pts[0].y_db = want[0];
    c->pts[1].y_db = want[NGRID - 1];
    for (;;) {
        /* every point takes what is missing around it */
        RataEqCurve best = *c;
        float least = curve_miss(c, want, &worst, NULL);
        for (int r = 0; r < 12; ++r) {
            for (int k = 0; k < c->num_pts; ++k) {
                const float x0 = k > 0 ? c->pts[k - 1].x_norm : -1.0f, x1 = k < c->num_pts - 1 ? c->pts[k + 1].x_norm : 2.0f, x = c->pts[k].x_norm;
                float s = 0.0f, w = 0.0f;
                for (int i = 0; i < NGRID; ++i) {
                    const float q = (float)i / (float)(NGRID - 1);
                    if (q <= x0 || q >= x1) continue;
                    const float h = q < x ? (q - x0) / (x - x0) : (x1 - q) / (x1 - x);
                    s += h * h * (want[i] - rata_eq_eval(c, q)); w += h * h;
                }
                if (w > 0.0f) c->pts[k].y_db = clampf(c->pts[k].y_db + 0.8f * s / w, lo, hi);
            }
            const float m = curve_miss(c, want, &worst, NULL);
            if (m < least) { least = m; best = *c; }
        }
        *c = best;
        curve_miss(c, want, &worst, NULL);
        if (worst < tol || c->num_pts >= RATA_EQ_MAX_PTS) break;
        /* another one where most is missing, not on top of one that is there */
        int at = -1, seg = 0;
        float most = 0.0f;
        for (int i = 1; i < NGRID - 1; ++i) {
            const float x = (float)i / (float)(NGRID - 1), e = fabsf(want[i] - rata_eq_eval(c, x));
            int k = 1;
            while (c->pts[k].x_norm < x) k++;
            if (e > most && x - c->pts[k - 1].x_norm >= gap && c->pts[k].x_norm - x >= gap) { most = e; at = i; seg = k; }
        }
        if (at < 0 || most < 0.3f * tol) break;
        memmove(&c->pts[seg + 1], &c->pts[seg], (size_t)(c->num_pts - seg) * sizeof(c->pts[0]));
        c->pts[seg].x_norm = (float)at / (float)(NGRID - 1); c->pts[seg].y_db = want[at];
        c->num_pts++;
    }
    /* all of them used and still not there: each one is moved while it helps */
    float least = curve_miss(c, want, &worst, NULL);
    for (float st = 0.02f; st > 0.0006f && worst >= tol;) {
        bool moved = false;
        for (int k = 0; k < c->num_pts; ++k) for (int d = 0; d < 4; ++d) {
            const RataEqPoint old = c->pts[k];
            if (d < 2) {
                if (k == 0 || k == c->num_pts - 1) continue;
                c->pts[k].x_norm += d ? st : -st;
                if (c->pts[k].x_norm - c->pts[k - 1].x_norm < gap || c->pts[k + 1].x_norm - c->pts[k].x_norm < gap) { c->pts[k] = old; continue; }
            } else c->pts[k].y_db = clampf(old.y_db + (d == 2 ? st : -st) * (c->y_max - c->y_min) * 0.25f, lo, hi);
            float w;
            const float m = curve_miss(c, want, &w, NULL);
            if (m < least * 0.999f) { least = m; worst = w; moved = true; } else c->pts[k] = old;
        }
        if (!moved) st *= 0.5f;
    }
    return worst;
}

/* The same with a response in dB */
static float fit_curve(const float* want, RataEqCurve* c)
{
    rata_eq_init_default(c);
    c->enabled = true;
    const float worst = rata_simplify_fit(want, c, 0.06f, -60.0f, 60.0f);
    for (int k = 0; k < c->num_pts; ++k) {
        c->pts[k].y_db = roundf(c->pts[k].y_db * 100.0f) * 0.01f;
        while (c->y_min > c->pts[k].y_db) c->y_min -= 12.0f;
        while (c->y_max < c->pts[k].y_db) c->y_max += 12.0f;
    }
    return worst;
}

static void add_drawn(const Step* s, float* db)
{
    const RataEqCurve* c = &s->nd.fx.curve[0];
    if (!drawn(s)) return;
    for (int i = 0; i < NGRID; ++i) db[i] += rata_eq_eval(c, clampf(logf(grid_hz(i) / c->x_min) / logf(c->x_max / c->x_min), 0.0f, 1.0f));
}

static void band_response(const float* band, double sr, float* db)
{
    RataFxSettings* fx = (RataFxSettings*)calloc(1, sizeof(RataFxSettings));
    float hz[NGRID];
    memset(db, 0, NGRID * sizeof(float));
    if (!fx) return;
    for (int i = 0; i < NGRID; ++i) hz[i] = grid_hz(i);
    memcpy(&fx->val[RATA_EQ_BAND(0, 0)], band, RATA_EQB_COUNT * sizeof(float));
    rata_equ_response(fx, sr, NULL, hz, db, NGRID);
    free(fx);
}

/* way 0: the bands of both. 1: what is smoothest goes into the drawn curve until the rest fits in the
   bands. 2: everything smooth goes there */
static bool merge_eq(const Step* a, const Step* b, int way, double sr, Step* o)
{
    float band[2 * RATA_EQ_NB][RATA_EQB_COUNT], db[NGRID], r[NGRID];
    int   n = 0;
    const Step* from[2] = { a, b };
    for (int s = 0; s < 2; ++s) {
        const float* v = from[s]->nd.fx.val;
        if (v[RATA_EQ_MIX] < 99.99f) return false;
        for (int k = 0; k < RATA_EQ_NB; ++k) {
            const float* q = &v[RATA_EQ_BAND(k, 0)];
            const int    t = (int)lroundf(q[RATA_EQB_TYPE]);
            if (t == RATA_EQT_OFF) continue;
            const bool plain = q[RATA_EQB_DYN] < 0.5f && rata_eqt_has_gain(t);
            if (plain && fabsf(q[RATA_EQB_GAIN]) < 0.01f) continue;
            int same = -1;
            for (int i = 0; i < n && same < 0 && plain; ++i)
                if (band[i][RATA_EQB_DYN] < 0.5f && lroundf(band[i][RATA_EQB_TYPE]) == t && lroundf(band[i][RATA_EQB_CHAN]) == lroundf(q[RATA_EQB_CHAN]) &&
                    fabsf(band[i][RATA_EQB_FREQ] / q[RATA_EQB_FREQ] - 1.0f) < 1e-3f && fabsf(band[i][RATA_EQB_Q] - q[RATA_EQB_Q]) < 1e-3f * q[RATA_EQB_Q] &&
                    fabsf(band[i][RATA_EQB_GAIN] + q[RATA_EQB_GAIN]) < 24.0f) same = i;
            if (same >= 0) band[same][RATA_EQB_GAIN] += q[RATA_EQB_GAIN];
            else           memcpy(band[n++], q, sizeof(band[0]));
        }
    }
    if (way == 0 && n > RATA_EQ_NB) return false;
    bool draw = drawn(a) && drawn(b);
    RataEqCurve curve = drawn(a) ? a->nd.fx.curve[0] : b->nd.fx.curve[0];
    memset(db, 0, sizeof(db));
    add_drawn(a, db);
    add_drawn(b, db);
    if (way > 0) {
        bool moved = false;
        while (n > 0 && (way == 2 || n > RATA_EQ_NB)) {
            int   at = -1;
            float best = 1e9f;
            for (int i = 0; i < n; ++i) {
                if (band[i][RATA_EQB_DYN] >= 0.5f || lroundf(band[i][RATA_EQB_CHAN]) != RATA_EQCH_STEREO || !rata_eqt_has_gain((int)lroundf(band[i][RATA_EQB_TYPE]))) continue;
                const float e = band[i][RATA_EQB_Q] * fabsf(band[i][RATA_EQB_GAIN]);
                if (e < best) { best = e; at = i; }
            }
            if (at < 0) break;
            band_response(band[at], sr, r);
            for (int i = 0; i < NGRID; ++i) db[i] += r[i];
            --n;
            if (at != n) memcpy(band[at], band[n], sizeof(band[0]));
            moved = draw = true;
        }
        if (n > RATA_EQ_NB || !moved) return false;
    }
    if (draw && fit_curve(db, &curve) > 0.5f) return false;
    *o = *a;
    make_type(o, RATA_APROC_EQ);
    for (int k = 0; k < n; ++k) for (int p = 0; p < RATA_EQB_COUNT; ++p) if (!set_val(o, RATA_EQ_BAND(k, p), band[k][p])) return false;
    if (draw || drawn(a) || drawn(b)) o->nd.fx.curve[0] = curve;
    return set_val(o, RATA_EQ_OUTPUT, get_val(a, RATA_EQ_OUTPUT) + get_val(b, RATA_EQ_OUTPUT));
}

/* What two processors that only filter do to each frequency, seen from outside; false when they do not
   treat both sides alike or ring for long */
static bool response_of(RataSimplify* m, const Step* a, const Step* b, float* db)
{
    enum { N = 1 << 15 };
    Audio au;
    memset(&au, 0, sizeof(au));
    au.sr = m->sr; au.len = N;
    float *lr = (float*)calloc(2u * N, sizeof(float)), *tw = (float*)malloc(N * sizeof(float)), *re = (float*)malloc(N * sizeof(float)), *im = (float*)malloc(N * sizeof(float));
    uint32_t lat = 0;
    const uint32_t at = 4096u;                         /* settings have settled by then */
    bool ok = lr && tw && re && im;
    if (ok) { lr[2u * at] = lr[2u * at + 1u] = 0.1f; ok = run_step(m, &au, a, lr, &lat) && (!b || run_step(m, &au, b, lr, &lat)); }
    if (ok) {
        double e = 0.0, d = 0.0, tail = 0.0;
        for (uint32_t i = 0; i < N; ++i) {
            const double l = lr[2u * i], r = lr[2u * i + 1u];
            e += l * l; d += (l - r) * (l - r);
            if (i > at + lat + N / 2) tail += l * l;
            re[i] = i >= at ? (float)(l * 10.0) : 0.0f; im[i] = 0.0f;
        }
        ok = e > 0.0 && d < 1e-6 * e && tail < 1e-5 * e;
    }
    if (ok) {
        rata_fft_table(tw, N);
        rata_fft(tw, N, N, re, im);
        for (int i = 0; i < NGRID; ++i) {
            const float x = fminf(grid_hz(i) * (float)N / (float)m->sr, 0.49f * (float)N);
            const int   k = (int)x;
            const double p = hypot(re[k], im[k]), q = hypot(re[k + 1], im[k + 1]);
            db[i] = (float)(20.0 * log10(p + (q - p) * (x - (float)k) + 1e-6));
        }
    }
    free(lr); free(tw); free(re); free(im);
    return ok;
}

/* How far a response is from another but for a level (in lev); what is far under the rest hardly counts */
static float shape_error(const float* a, const float* b, float* lev)
{
    float top = -1e9f, s = 0.0f, w = 0.0f, e = 0.0f, k[NGRID];
    for (int i = 0; i < NGRID; ++i) top = fmaxf(top, a[i]);
    for (int i = 0; i < NGRID; ++i) { k[i] = a[i] > top - 60.0f ? powf(10.0f, (a[i] - top) / 40.0f) + 0.02f : 0.0f; s += k[i] * (a[i] - b[i]); w += k[i]; }
    *lev = s / w;
    for (int i = 0; i < NGRID; ++i) { const float d = a[i] - b[i] - *lev; e += k[i] * d * d; }
    return sqrtf(e / w);
}

typedef struct Cut { int n; float band[2][RATA_EQB_COUNT], lev, err; } Cut;

static void cut_judge(Cut* c, const float* want, double sr)
{
    float sum[NGRID] = { 0.0f }, r[NGRID];
    for (int k = 0; k < c->n; ++k) { band_response(c->band[k], sr, r); for (int i = 0; i < NGRID; ++i) sum[i] += r[i]; }
    c->err = shape_error(want, sum, &c->lev);
}

/* Filters of any kind as one EQ: a steep band for each end that needs one, and the rest drawn. When one
   of them already is an EQ with room for it, only the other one has to be found */
static bool merge_filters(RataSimplify* m, const Step* a, const Step* b, int way, Step* o)
{
    static const int kBand[5][2] = { { RATA_EQT_OFF, RATA_EQT_OFF }, { RATA_EQT_HIGH_CUT, RATA_EQT_OFF }, { RATA_EQT_LOW_CUT, RATA_EQT_OFF },
                                     { RATA_EQT_BAND_PASS, RATA_EQT_OFF }, { RATA_EQT_LOW_CUT, RATA_EQT_HIGH_CUT } };
    const RataFxDef* def = rata_fx_def(RATA_APROC_EQ);
    float want[NGRID], left[NGRID], r[NGRID], top = -1e9f;
    const Step* eq = a->nd.proc_type == RATA_APROC_EQ ? a : b->nd.proc_type == RATA_APROC_EQ ? b : NULL;
    const int   need = way == 0 ? 0 : way == 4 ? 2 : 1;
    int room = 0;
    for (int k = 0; eq && k < RATA_EQ_NB; ++k) if (eq->nd.fx.val[RATA_EQ_BAND(k, RATA_EQB_TYPE)] < 0.5f) room++;
    if (a->nd.proc_type == b->nd.proc_type || room < need || (eq && (drawn(eq) || eq->nd.fx.val[RATA_EQ_MIX] < 99.99f))) eq = NULL;
    if (!(eq ? response_of(m, eq == a ? b : a, NULL, want) : response_of(m, a, b, want))) return false;
    int peak = 0;
    for (int i = 0; i < NGRID; ++i) if (want[i] > top) { top = want[i]; peak = i; }
    Cut best;
    memset(&best, 0, sizeof(best));
    best.err = 1e9f;
    const int nb = need, slopes = way == 0 || way == 3 ? 1 : 5;
    for (int slope = 1; slope <= slopes && !m->stop; ++slope) {
        Cut c;
        memset(&c, 0, sizeof(c));
        c.n = nb;
        for (int k = 0; k < nb; ++k) {
            int i = peak;
            for (int p = 0; p < RATA_EQB_COUNT; ++p) c.band[k][p] = def->params[RATA_EQ_BAND(0, p)].def;
            if (kBand[way][k] == RATA_EQT_HIGH_CUT) while (i < NGRID - 1 && want[i] > top - 3.0f) ++i;
            if (kBand[way][k] == RATA_EQT_LOW_CUT)  while (i > 0 && want[i] > top - 3.0f) --i;
            c.band[k][RATA_EQB_TYPE] = (float)kBand[way][k];
            c.band[k][RATA_EQB_CHAN] = (float)RATA_EQCH_STEREO;
            c.band[k][RATA_EQB_DYN]  = (float)RATA_EQD_OFF;
            c.band[k][RATA_EQB_SLOPE] = (float)slope;
            c.band[k][RATA_EQB_FREQ] = grid_hz(i);
            c.band[k][RATA_EQB_Q]    = way == 3 ? 1.0f : 0.707f;
        }
        cut_judge(&c, want, m->sr);
        for (float st = 0.25f; nb && st > 0.0005f;) {
            Cut t = c;
            for (int p = 0; p < 4 * nb; ++p) {
                Cut q = c;
                q.band[p / 4][p & 2 ? RATA_EQB_Q : RATA_EQB_FREQ] *= powf(2.0f, p & 1 ? -st : st);
                cut_judge(&q, want, m->sr);
                if (q.err < t.err) t = q;
            }
            if (t.err < c.err - 1e-5f) c = t; else st *= 0.5f;
        }
        if (c.err < best.err) best = c;
    }
    memset(left, 0, sizeof(left));
    for (int k = 0; k < nb; ++k) { band_response(best.band[k], m->sr, r); for (int i = 0; i < NGRID; ++i) left[i] += r[i]; }
    bool flat = true;
    for (int i = 0; i < NGRID; ++i) {
        const float lim = nb && want[i] < top - 55.0f ? 1.0f : 40.0f;     /* down there nobody hears it */
        left[i] = clampf(want[i] - left[i] - best.lev, -lim, lim);
        if (fabsf(left[i]) > 0.05f) flat = false;
    }
    if (eq) *o = *eq;
    else { *o = *a; make_type(o, RATA_APROC_EQ); }
    for (int k = 0, at = 0; k < nb; ++k, ++at) {
        while (o->nd.fx.val[RATA_EQ_BAND(at, RATA_EQB_TYPE)] >= 0.5f) ++at;
        for (int p = 0; p < RATA_EQB_COUNT; ++p) if (!set_val(o, RATA_EQ_BAND(at, p), best.band[k][p])) return false;
    }
    if (!flat && fit_curve(left, &o->nd.fx.curve[0]) > 1.5f) return false;
    return set_val(o, RATA_EQ_OUTPUT, get_val(o, RATA_EQ_OUTPUT) + best.lev);
}

static bool is_filter(const Step* s)
{
    const float* v = s->nd.fx.val;
    float g;
    switch (s->nd.proc_type) {
    case RATA_APROC_EQ:
        for (int b = 0; b < RATA_EQ_NB; ++b)
            if (v[RATA_EQ_BAND(b, RATA_EQB_TYPE)] >= 0.5f && (v[RATA_EQ_BAND(b, RATA_EQB_DYN)] >= 0.5f || v[RATA_EQ_BAND(b, RATA_EQB_CHAN)] >= 0.5f)) return false;
        return true;
    case RATA_APROC_FILTER: return v[RATA_FLT_LFO] == 0.0f && v[RATA_FLT_ENV] == 0.0f;
    case RATA_APROC_MIC:    return true;
    case RATA_APROC_GAIN:   return only_level(s, &g);
    default:                return false;
    }
}

/* ---- Two of a kind ---- */

bool rata_simplify_same(const Step* a, const Step* b, int way, Step* o)
{
    const RataFxDef* d = rata_node_fx_def(&a->nd);
    if (!d || a->side || b->side) return false;
    *o = *b;
    int clash = 0;
    for (int i = 0; i < d->n_params; ++i) {
        const float x = get_val(a, i), y = get_val(b, i), def = d->params[i].def;
        if (fabsf(x - def) < 1e-4f || fabsf(x - y) < 1e-4f) continue;
        if (fabsf(y - def) < 1e-4f) { if (!set_val(o, i, x)) return false; continue; }
        clash++;
        if (way == 0 && d->params[i].kind == RATA_FXP_NUM && !set_val(o, i, x + y - def)) return false;
    }
    for (int c = 0; c < d->n_curves; ++c) {
        if (rata_fx_curve_is_default(&a->nd.fx.curve[c], d->curves[c].kind)) continue;
        if (rata_fx_curve_is_default(&b->nd.fx.curve[c], d->curves[c].kind)) o->nd.fx.curve[c] = a->nd.fx.curve[c];
        else clash++;
    }
    return way == 0 || clash > 0;
}

/* Two that hold the level, as one that starts where the first of them does and holds as much as both */
static bool merge_dynamics(const Step* a, const Step* b, Step* o)
{
    if (a->side || b->side) return false;
    if (a->nd.proc_type == RATA_APROC_COMPRESSOR) {
        const float ma = get_val(a, RATA_CMP_MAKEUP), ta = get_val(a, RATA_CMP_THRESH), tb = get_val(b, RATA_CMP_THRESH) - ma;
        *o = get_val(a, RATA_CMP_ATTACK) < get_val(b, RATA_CMP_ATTACK) ? *a : *b;
        return set_val(o, RATA_CMP_THRESH, ta < tb ? ta : tb) && set_val(o, RATA_CMP_RATIO, get_val(a, RATA_CMP_RATIO) * get_val(b, RATA_CMP_RATIO)) &&
               set_val(o, RATA_CMP_MAKEUP, ma + get_val(b, RATA_CMP_MAKEUP));
    }
    if (a->nd.proc_type == RATA_APROC_LIMITER) {
        const float ib = get_val(b, RATA_LIM_INPUT), ca = get_val(a, RATA_LIM_CEILING) + ib, cb = get_val(b, RATA_LIM_CEILING);
        *o = ca < cb ? *a : *b;
        return set_val(o, RATA_LIM_INPUT, get_val(a, RATA_LIM_INPUT) + ib) && set_val(o, RATA_LIM_CEILING, ca < cb ? ca : cb);
    }
    if (a->nd.proc_type == RATA_APROC_GATE) {
        *o = get_val(a, RATA_GTE_THRESH) > get_val(b, RATA_GTE_THRESH) ? *a : *b;
        return true;
    }
    return false;
}

/* The settings of such a one that can be moved to come closer, and how far at first (0: a share of it) */
typedef struct Tune { int type, n, p[7]; float step[7]; } Tune;
static const Tune kTune[3] = {
    { RATA_APROC_COMPRESSOR, 7, { RATA_CMP_THRESH, RATA_CMP_RATIO, RATA_CMP_KNEE, RATA_CMP_ATTACK, RATA_CMP_RELEASE, RATA_CMP_MAKEUP, RATA_CMP_HOLD }, { 3.0f, 0.0f, 4.0f, 0.0f, 0.0f, 1.0f, 2.0f } },
    { RATA_APROC_GATE, 7, { RATA_GTE_THRESH, RATA_GTE_RATIO, RATA_GTE_KNEE, RATA_GTE_RANGE, RATA_GTE_ATTACK, RATA_GTE_RELEASE, RATA_GTE_HOLD }, { 3.0f, 0.0f, 3.0f, 6.0f, 0.0f, 0.0f, 5.0f } },
    { RATA_APROC_LIMITER, 4, { RATA_LIM_INPUT, RATA_LIM_CEILING, RATA_LIM_KNEE, RATA_LIM_RELEASE }, { 0.5f, 0.5f, 1.0f, 0.0f } } };

static int tune_of(int type) { for (int i = 0; i < 3; ++i) if (kTune[i].type == type) return i; return -1; }

/* One step that may do what a and b do, way = 0, 1, 2...; -1 there are no more, 0 not this one, 1 here it is */
static int audio_merge(RataSimplify* m, const Step* a, const Step* b, int way, Step* o)
{
    const int x = a->nd.proc_type, y = b->nd.proc_type;
    if (x == RATA_APROC_GAIN && y == RATA_APROC_GAIN) return way > 0 ? -1 : merge_gain(a, b, o);
    if (x == RATA_APROC_EQ && y == RATA_APROC_EQ && way < 3) return merge_eq(a, b, way, m->sr, o);
    if (is_filter(a) && is_filter(b)) return way > 7 ? -1 : way >= 3 && merge_filters(m, a, b, way - 3, o);
    if (x != y || way > 2) return -1;
    return way < 2 ? rata_simplify_same(a, b, way, o) : merge_dynamics(a, b, o);
}

/* It stays as it is and where it is: what it does depends on who plays it, on what it learned or on
   something that is being listened to right now */
static bool audio_fixed(const Step* s)
{
    const float* v = s->nd.fx.val;
    if (rata_aproc_is_analyzer(s->nd.proc_type)) return true;
    switch (s->nd.proc_type) {
    case RATA_APROC_AUTOTUNE:   return s->nd.at_mode >= RATA_AT_MIDI_FILE;
    case RATA_APROC_VOCODER:    return true;
    case RATA_APROC_HUM:        return true;      /* it follows the hum it hears where it is */
    case RATA_APROC_DENOISE:    return lroundf(v[RATA_DNS_PROFILE]) != RATA_DNSP_FOLLOW || v[RATA_DNS_LISTEN] >= 0.5f;
    case RATA_APROC_DELAY:      return v[RATA_DLY_FREEZE] >= 0.5f;
    case RATA_APROC_REVERB:     return v[RATA_RVB_FREEZE] >= 0.5f;
    case RATA_APROC_COMPRESSOR: return v[RATA_CMP_LISTEN] >= 0.5f;
    case RATA_APROC_GATE:       return v[RATA_GTE_LISTEN] >= 0.5f;
    case RATA_APROC_EQ:         return v[RATA_EQ_LISTEN] >= 0.5f;
    default:                    return false;
    }
}

static bool audio_idle(const Step* s)
{
    if (rata_aproc_is_analyzer(s->nd.proc_type)) return false;
    return s->nd.bypass || (s->nd.proc_type == RATA_APROC_VIBRATO ? !s->nd.vib_on : !s->nd.fx.on);
}

/* ---------------------------------------------------------------------------------------------
   The search
   --------------------------------------------------------------------------------------------- */

typedef struct Work {
    RataSimplify* m;
    const Audio*  a;
    const RataSimVideo* v;
    Cand*         c;
    int           n;
    bool          all;                 /* all of them, not only up to the first good one */
    volatile LONG next, good;          /* the first one that was good so far */
} Work;

static DWORD WINAPI work_main(LPVOID p)
{
    Work* w = (Work*)p;
    while (!w->m->stop) {
        const LONG i = InterlockedIncrement(&w->next) - 1;
        if (i >= w->n) break;
        if (!w->all && i > w->good) continue;
        if (w->v) { rata_simv_judge(w->v, &w->c[i]); InterlockedIncrement(&w->m->runs); }
        else      audio_judge(w->m, w->a, &w->c[i]);
        for (LONG g = w->good; w->c[i].ok && i < g; g = w->good) InterlockedCompareExchange(&w->good, i, g);
    }
    if (w->v) rata_simv_thread_end();
    return 0;
}

/* The first good one of c, -1 none */
static int try_all(RataSimplify* m, const Audio* a, const RataSimVideo* v, Cand* c, int n, bool all)
{
    if (n <= 0 || m->stop) return -1;
    Work w = { m, a, v, c, n, all, 0, n };
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    HANDLE th[MAX_TH];
    int    t = (int)si.dwNumberOfProcessors * 3 / 4, k = 0;       /* some of it is left to the sound that is playing meanwhile */
    t = t < 1 ? 1 : t > MAX_TH ? MAX_TH : t;
    for (int i = 0; i < t && i < n; ++i) {
        th[k] = CreateThread(NULL, 0, work_main, &w, 0, NULL);
        if (th[k]) SetThreadPriority(th[k++], THREAD_PRIORITY_BELOW_NORMAL);
    }
    if (!k) work_main(&w);
    for (int i = 0; i < k; ++i) { WaitForSingleObject(th[i], INFINITE); CloseHandle(th[i]); }
    return !m->stop && w.good < n ? (int)w.good : -1;
}

typedef struct List { Cand* c; int n; } List;

static void list_clear(List* l) { while (l->n > 0) free(l->c[--l->n].s); }
static void list_drop(List* l) { free(l->c[--l->n].s); }

/* A proposal that starts as s; NULL when there is no room */
static Cand* list_add(List* l, const Step* s, int n, int first)
{
    if (l->n >= MAX_C) return NULL;
    Cand* c = &l->c[l->n];
    memset(c, 0, sizeof(*c));
    c->s = (Step*)malloc((size_t)n * sizeof(Step));
    if (!c->s) return NULL;
    memcpy(c->s, s, (size_t)n * sizeof(Step));
    c->n = n;
    c->first = first;
    l->n++;
    return c;
}

static void cand_remove(Cand* c, int i)
{
    memmove(&c->s[i], &c->s[i + 1], (size_t)(c->n - i - 1) * sizeof(Step));
    c->n--;
}

/* Without one of them */
static void propose_less(List* l, const Step* s, int n)
{
    for (int i = 0; i < n; ++i) { Cand* c = list_add(l, s, n, i); if (c) cand_remove(c, i); }
}

/* A level that moves into another one, the nearest that takes it */
static void propose_levels(List* l, const Step* s, int n)
{
    for (int d = 1; d < n; ++d) for (int i = 0; i < n; ++i) for (int w = -1; w <= 1; w += 2) {
        const int j = i + w * d;
        float g;
        if (j < 0 || j >= n || !only_level(&s[i], &g)) continue;
        Cand* c = list_add(l, s, n, i < j ? i : j);
        if (!c) return;
        bool fits = true;
        for (int k = i + w; k != j; k += w) fits = fits && shift_levels(&c->s[k], w > 0 ? -g : g);
        if (fits && (w > 0 ? add_input(&c->s[j], g) : add_output(&c->s[j], g))) cand_remove(c, i);
        else list_drop(l);
    }
}

/* Two that are d apart as one, in the place of the first or of the second */
static void propose_pairs(RataSimplify* m, List* l, const Step* s, int n, int d, bool video)
{
    Step* o = (Step*)malloc(sizeof(Step));
    for (int i = 0; o && i + d < n && !m->stop; ++i) for (int way = 0;; ++way) {
        bool soft = false;
        const int r = video ? rata_simv_merge(&s[i], &s[i + d], way, o, &soft) : audio_merge(m, &s[i], &s[i + d], way, o);
        if (r < 0) break;
        for (int at = 0; r > 0 && at < (d > 1 ? 2 : 1); ++at) {
            const int keep = at ? i + d : i, gone = at ? i : i + d;
            Cand* c = list_add(l, s, n, i);
            if (!c) break;
            c->s[keep] = *o;
            /* a node that is already what comes out of it stays */
            c->s[keep].from = o->nd.proc_type == s[keep].nd.proc_type || o->nd.proc_type != s[gone].nd.proc_type ? s[keep].from : s[gone].from;
            c->soft = soft;
            cand_remove(c, gone);
        }
    }
    free(o);
}

/* Moves the settings of step k of c while it comes closer; true when it got there */
static bool tune(RataSimplify* m, const Audio* a, Cand* c, int k)
{
    const Tune* t = &kTune[tune_of(c->s[k].nd.proc_type)];
    List  l = { (Cand*)malloc(16 * sizeof(Cand)), 0 };
    float f = 1.0f;
    for (int r = 0; l.c && r < 14 && !c->ok && f > 0.04f && !m->stop; ++r) {
        for (int i = 0; i < t->n; ++i) for (int d = -1; d <= 1; d += 2) {
            Cand* q = list_add(&l, c->s, c->n, c->first);
            if (!q) continue;
            const float v = get_val(&q->s[k], t->p[i]);
            if (!set_val(&q->s[k], t->p[i], t->step[i] > 0.0f ? v + (float)d * f * t->step[i] : v * powf(2.0f, 0.7f * (float)d * f))) list_drop(&l);
        }
        try_all(m, a, NULL, l.c, l.n, true);
        int b = -1;
        for (int i = 0; i < l.n; ++i) if (l.c[i].cost < (b < 0 ? c->cost : l.c[b].cost)) b = i;
        if (b >= 0) { Cand old = *c; *c = l.c[b]; l.c[b] = old; } else f *= 0.5f;
        list_clear(&l);
    }
    free(l.c);
    return c->ok;
}

/* s (n steps, all of them free to change) with as few as can be; returns how many are left */
static int simplify(RataSimplify* m, Step* s, int n, bool video, float* diff)
{
    Audio         a;
    RataSimVideo* v = NULL;
    List          l = { (Cand*)malloc(MAX_C * sizeof(Cand)), 0 };
    bool          tuned[3] = { false, false, false };
    const int     was = n;
    memset(&a, 0, sizeof(a));
    bool ok = l.c && (video ? (v = rata_simv_open(s, n)) != NULL : audio_open(m, &a, s, n));
    while (ok && n > 0 && !m->stop) {
        propose_less(&l, s, n);
        int good = try_all(m, &a, v, l.c, l.n, false);
        if (good < 0 && !video) {
            list_clear(&l);
            propose_levels(&l, s, n);
            good = try_all(m, &a, v, l.c, l.n, false);
        }
        for (int d = 1; d < n && good < 0 && !m->stop; ++d) {
            list_clear(&l);
            propose_pairs(m, &l, s, n, d, video);
            good = try_all(m, &a, v, l.c, l.n, !video && d == 1);
            if (good >= 0 || video || d > 1) continue;
            /* two that hold the level and nearly are one */
            int b = -1;
            for (int i = 0; i < l.n; ++i) {
                const int t = tune_of(l.c[i].s[l.c[i].first].nd.proc_type);
                if (t >= 0 && !tuned[t] && l.c[i].cost < (b < 0 ? 12.0f : l.c[b].cost)) b = i;
            }
            if (b < 0) continue;
            const int t = tune_of(l.c[b].s[l.c[b].first].nd.proc_type);
            if (t < 0) continue;
            tuned[t] = true;
            if (tune(m, &a, &l.c[b], l.c[b].first)) good = b;
        }
        if (good < 0 || m->stop) break;
        n = l.c[good].n;
        memcpy(s, l.c[good].s, (size_t)n * sizeof(Step));
        *diff = l.c[good].diff;
        list_clear(&l);
        if (!video && n) {
            uint32_t lat;
            float* end = audio_stages(m, &a, s, n, &lat);
            ok = end != NULL;
            free(end);
        }
    }
    list_clear(&l);
    free(l.c);
    rata_simv_close(v);
    audio_close(&a);
    return m->stop ? was : n;
}

static void simplify_chain(RataSimplify* m, RataSimplifyChain* c)
{
    c->was = c->n;
    c->diff = 0.0f;
    if (!c->n) return;
    const bool video = c->step[0].nd.kind == RATA_NODE_VIDEO_PROC;
    /* What is off does nothing */
    c->n = 0;
    for (int i = 0; i < c->was; ++i) {
        if (video ? rata_simv_idle(&c->step[i]) : audio_idle(&c->step[i])) continue;
        if (c->n != i) c->step[c->n] = c->step[i];
        c->n++;
    }
    /* The pieces between those that stay as they are */
    for (int i = 0; i < c->n && !m->stop;) {
        int k = i;
        while (k < c->n && k - i < RATA_SIMPLIFY_MAX && !(video ? rata_simv_fixed(&c->step[k]) : audio_fixed(&c->step[k]))) k++;
        if (k == i) { i++; continue; }
        float d = 0.0f;
        const int left = simplify(m, &c->step[i], k - i, video, &d);
        memmove(&c->step[i + left], &c->step[k], (size_t)(c->n - k) * sizeof(Step));
        c->n -= k - i - left;
        if (d > c->diff) c->diff = d;
        i += left;
    }
}

static DWORD WINAPI simplify_main(LPVOID p)
{
    RataSimplify* m = (RataSimplify*)p;
    LARGE_INTEGER a, b, q;
    QueryPerformanceFrequency(&q);
    QueryPerformanceCounter(&a);
    for (int i = 0; i < m->res.n && !m->stop; ++i) simplify_chain(m, &m->res.chain[i]);
    QueryPerformanceCounter(&b);
    m->res.ms = (float)((double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)q.QuadPart);
    m->res.runs = (int)m->runs;
    InterlockedExchange(&m->done, 1);
    return 0;
}

RataSimplify* rata_simplify_start(RataSimplifyChain* chain, int n, uint32_t sr)
{
    RataSimplify* m = (RataSimplify*)calloc(1, sizeof(*m));
    if (!m) {
        for (int i = 0; i < n; ++i) free(chain[i].step);
        free(chain);
        return NULL;
    }
    m->sr = sr ? sr : 48000u;
    m->res.chain = chain; m->res.n = n;
    m->th = CreateThread(NULL, 0, simplify_main, m, 0, NULL);
    if (!m->th) { rata_simplify_free(m); return NULL; }
    SetThreadPriority(m->th, THREAD_PRIORITY_BELOW_NORMAL);
    return m;
}

const RataSimplifyResult* rata_simplify_result(const RataSimplify* m) { return m && m->done ? &m->res : NULL; }

void rata_simplify_free(RataSimplify* m)
{
    if (!m) return;
    InterlockedExchange(&m->stop, 1);
    if (m->th) { WaitForSingleObject(m->th, INFINITE); CloseHandle(m->th); }
    for (int i = 0; i < m->res.n; ++i) free(m->res.chain[i].step);
    free(m->res.chain);
    free(m);
}
