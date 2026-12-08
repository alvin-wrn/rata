/* Vocoder.
 *
 * Voice and instrument go through the same bank of filters (up to 48 bands, fourth order, narrower in
 * the lows) and each band of the instrument takes the strength of the voice there. There is no block
 * to fill: the only delay is what the filters themselves take to answer.
 *
 * What keeps it clear:
 *  - The strength of a band is its energy over exactly one period of the voice (rata_voice.c says how
 *    long it is): no ripple of the voice's own pitch gets into the instrument, and no slower than that.
 *  - Bands narrower than the distance between harmonics are read together with their neighbours, so
 *    that a note between two harmonics of the voice is not left without a mouth.
 *  - The instrument inside has a known spectrum: what each band needs is known beforehand.
 *  - An s or a t has no note: there the instrument is noise, band by band.
 *  - What is always there behind the voice (a fan, a street) is followed in each band and taken away. */
#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize,associative-math,no-signed-zeros,no-trapping-math")   /* bands four at a time */
#endif

#include "audio/rata_vocoder.h"
#include "audio/rata_fft.h"
#include "audio/rata_voice.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define NB      RATA_VOCODER_BANDS
#define STEP    16              /* samples between measurements of the bands, at 44.1 / 48 kHz */
#define MSTEP   (STEP * 4)
#define RING    128             /* measurements kept: 42 ms */
#define SLOTS   12              /* notes at once */
#define STRINGS 7
#define TAB     4096
#define LEVELS  19
#define F_LO    70.0f
#define F_HI    14000.0f
#define WARP    600.0f
#define PINK    5.3f            /* ln(F_HI / F_LO) */

/* What each delay does to be in time, and in between what is between them. ms: what it takes
   on speech, on average, from the voice to the instrument */
typedef struct Speed {
    float ms;
    float left;                 /* ms: lateness of the measurement that is not made up for */
    float noise;                /* ms: window where there is no note */
    float width;                /* Hz: narrowest band that listens to the voice */
    float less;                 /* ms: taken from Release */
} Speed;
static const Speed kSpeed[] = { { 2.5f, -1.0f, 1.0f, 220.0f, 5.0f }, { 4.0f, 1.5f, 3.0f, 150.0f, 3.6f }, { 6.5f, 6.0f, 5.0f, 0.0f, 0.0f }, { 8.5f, 12.0f, 8.0f, 0.0f, 0.0f } };

typedef struct Bank { float g1[NB], a1[NB], b1[NB], c1[NB], g2[NB], a2[NB], b2[NB], c2[NB]; } Bank;
typedef struct BankState { float s[4][NB]; } BankState;

typedef struct Slot {
    int      note;              /* -1 = none */
    bool     held;
    float    pitch, amp;
    uint32_t ph[STRINGS];
} Slot;

struct RataVocoder {
    float      sr;
    int        step;
    RataVoice* voice;
    float     *saw, *square;    /* LEVELS x (TAB + 4) */

    int        nb, want;        /* bands in use */
    Bank       bank, ear;       /* for the instrument, and for the voice */
    Speed      sp;
    float      wide[NB], late[NB];     /* of what is heard, the part of the band; and ms the filter takes */
    float      f[NB], width[NB], edge[NB + 1], sign[NB];
    BankState  sv, sl, sr_, sn;

    /* The voice */
    float      ring[RING][NB];
    int        rpos;
    float      acc[NB];
    float      env[NB], slow[NB], low[2][NB];     /* strength, and the least in the last seconds */
    float      low_t;
    float      unv, hiss;
    float      cd[NB];          /* Sidechain: its density */
    float      gt[NB], gn[NB];  /* gains now: tone and noise */

    /* The notes */
    Slot       slot[SLOTS];
    int        note;            /* the one nearest to the voice */
    float      m, off;          /* where the voice is, and how far from its note */
    int        turn;
    float      last, norm, key;
    float      st_in;
    uint32_t   seed;

    float      in[MSTEP], cl[MSTEP], cr[MSTEP], nz[MSTEP], out[MSTEP * 2];
    int        fill;
    float      yv[MSTEP * NB], yl[MSTEP * NB], yr[MSTEP * NB], yn[MSTEP * NB];
};

static float zf(float f) { return logf(1.0f + f / WARP); }
static float fz(float z) { return WARP * (expf(z) - 1.0f); }

/* ---- Filters ---- */

/* Section of a band: state variable, exact at w (rad/sample analogue, already bent) */
static void section(float w, float k, float scale, float* g, float* a, float* b, float* c)
{
    *a = 1.0f / (1.0f + w * (w + k));
    *b = w * *a;
    *c = w * *b;
    *g = k * scale;
}

/* Fourth order between two frequencies, bent: the same strength in the middle whatever the width */
static void band(Bank* b, int i, double lo, double hi, float sr)
{
    lo = tan(3.141592653589793 * lo / sr); hi = tan(3.141592653589793 * hi / sr);
    const double bw = (hi - lo) * 0.92, w2 = lo * hi;
    /* Butterworth of second order taken to a band: roots of s2 - p bw s + w2 for p = (-1 + j) / sqrt 2 */
    const double pr = -0.70710678118654752 * bw, pi = 0.70710678118654752 * bw;
    const double dr = pr * pr - pi * pi - 4.0 * w2, di = 2.0 * pr * pi, m = sqrt(sqrt(dr * dr + di * di)), an = 0.5 * atan2(di, dr);
    const double qr = m * cos(an), qi = m * sin(an);
    const double r1 = 0.5 * (pr + qr), i1 = 0.5 * (pi + qi), r2 = 0.5 * (pr - qr), i2 = 0.5 * (pi - qi);
    const double wa = sqrt(r1 * r1 + i1 * i1), wb = sqrt(r2 * r2 + i2 * i2), ka = -2.0 * r1 / wa, kb = -2.0 * r2 / wb;
    section((float)wa, (float)ka, 1.0f, &b->g1[i], &b->a1[i], &b->b1[i], &b->c1[i]);
    section((float)wb, (float)kb, (float)(bw * bw / (ka * wa * kb * wb)), &b->g2[i], &b->a2[i], &b->b2[i], &b->c2[i]);
}

static float delay_in(float ms) { return ms > RATA_VOCODER_MIN_MS ? (ms < RATA_VOCODER_MAX_MS ? ms : RATA_VOCODER_MAX_MS) : RATA_VOCODER_MIN_MS; }

static Speed speed_of(float ms)
{
    ms = delay_in(ms);
    int i = 0;
    while (i < 2 && ms > kSpeed[i + 1].ms) ++i;
    const Speed *a = &kSpeed[i], *b = a + 1;
    const float  u = (ms - a->ms) / (b->ms - a->ms);
    return (Speed){ ms, a->left + u * (b->left - a->left), a->noise + u * (b->noise - a->noise), a->width + u * (b->width - a->width), a->less + u * (b->less - a->less) };
}

uint32_t rata_vocoder_latency(float ms, uint32_t sr) { return (uint32_t)(delay_in(ms) * 0.001f * (float)sr + 0.5f); }

/* The bands that listen to the voice. A narrow filter is a slow one: with a short delay none is narrower
   than it can be. The instrument keeps its own, and loses nothing. */
static void ears_set(RataVocoder* v)
{
    memset(&v->ear, 0, sizeof(v->ear));
    for (int i = 0; i < v->nb; ++i) {
        float lo = v->edge[i], hi = v->edge[i + 1];
        const float more = v->sp.width - (hi - lo);
        if (more > 0.0f) {                                  /* same middle, in the scale of the filter: lo x hi */
            const float w = v->sp.width, f2 = lo * hi;
            lo = sqrtf(0.25f * w * w + f2) - 0.5f * w;
            hi = lo + w;
        }
        v->wide[i] = (v->edge[i + 1] - v->edge[i]) / (hi - lo);
        v->late[i] = 450.0f / (hi - lo);
        band(&v->ear, i, lo, hi, v->sr);
    }
}

static void bands_set(RataVocoder* v, int nb)
{
    const float top = F_HI < 0.43f * v->sr ? F_HI : 0.43f * v->sr;
    const double z0 = zf(F_LO), z1 = zf(top);
    memset(&v->bank, 0, sizeof(v->bank));
    v->nb = nb;
    for (int i = 0; i <= nb; ++i) v->edge[i] = fz((float)(z0 + (z1 - z0) * i / nb));
    for (int i = 0; i < nb; ++i) {
        band(&v->bank, i, v->edge[i], v->edge[i + 1], v->sr);
        v->f[i]     = sqrtf(v->edge[i] * v->edge[i + 1]);
        v->width[i] = (v->edge[i + 1] - v->edge[i]) * 1.02f;
        v->sign[i]  = i & 1 ? -1.0f : 1.0f;                 /* neighbours meet in opposite phase */
    }
    ears_set(v);
    memset(&v->sv, 0, sizeof(v->sv)); memset(&v->sl, 0, sizeof(v->sl)); memset(&v->sr_, 0, sizeof(v->sr_)); memset(&v->sn, 0, sizeof(v->sn));
    memset(v->ring, 0, sizeof(v->ring)); memset(v->env, 0, sizeof(v->env)); memset(v->slow, 0, sizeof(v->slow)); memset(v->cd, 0, sizeof(v->cd));
    memset(v->gt, 0, sizeof(v->gt)); memset(v->gn, 0, sizeof(v->gn));
    for (int i = 0; i < NB; ++i) v->low[0][i] = v->low[1][i] = 0.0f;
    v->low_t = 0.0f;
}

static void bank_run(const Bank* restrict b, BankState* restrict st, int nb, const float* restrict x, int n, float* restrict y)
{
    float* restrict s0 = st->s[0];
    float* restrict s1 = st->s[1];
    float* restrict s2 = st->s[2];
    float* restrict s3 = st->s[3];
    nb = (nb + 3) & ~3;
    for (int i = 0; i < n; ++i, y += NB) {
        const float in = x[i];
        for (int k = 0; k < nb; ++k) {
            const float d = in - s1[k];
            const float p = b->a1[k] * s0[k] + b->b1[k] * d, q = s1[k] + b->b1[k] * s0[k] + b->c1[k] * d;
            s0[k] = 2.0f * p - s0[k]; s1[k] = 2.0f * q - s1[k];
            const float u = p * b->g1[k], e = u - s3[k];
            const float r = b->a2[k] * s2[k] + b->b2[k] * e, t = s3[k] + b->b2[k] * s2[k] + b->c2[k] * e;
            s2[k] = 2.0f * r - s2[k]; s3[k] = 2.0f * t - s3[k];
            y[k] = r * b->g2[k];
        }
    }
}

/* ---- Creation ---- */

RataVocoder* rata_vocoder_create(uint32_t sr)
{
    RataVocoder* v = (RataVocoder*)calloc(1, sizeof(*v));
    if (!v) return NULL;
    if (sr < 8000u) sr = 48000u;
    v->sr     = (float)sr;
    v->step   = STEP * (sr > 100000u ? 4 : sr > 50000u ? 2 : 1);
    v->voice  = rata_voice_create(sr);
    v->saw    = (float*)calloc((size_t)LEVELS * (TAB + 4), sizeof(float));
    v->square = (float*)calloc((size_t)LEVELS * (TAB + 4), sizeof(float));
    float* t  = (float*)malloc(sizeof(float) * TAB * 3);
    if (!v->voice || !v->saw || !v->square || !t) { free(t); rata_vocoder_destroy(v); return NULL; }
    /* One turn of each wave, with fewer harmonics at each level. Power falls as 1 / f: the same in every octave. */
    rata_fft_table(t, TAB);
    for (int w = 0; w < 2; ++w)
        for (int l = 0; l < LEVELS; ++l) {
            float *re = t + TAB, *im = re + TAB, *o = (w ? v->square : v->saw) + l * (TAB + 4);
            memset(re, 0, sizeof(float) * TAB * 2);
            const int top = (int)(640.0f * powf(2.0f, -0.5f * (float)l) + 0.5f);
            for (int h = 1; h <= top; h += 1 + w) im[h] = (w ? 1.41421356f : 1.0f) / sqrtf((float)h);
            rata_fft(t, TAB, TAB, re, im);
            for (int i = 0; i < TAB + 4; ++i) o[i] = re[(i - 1) & (TAB - 1)];
        }
    free(t);
    v->want = 0;
    v->sp   = speed_of(4.0f);
    rata_vocoder_reset(v);
    return v;
}

void rata_vocoder_destroy(RataVocoder* v)
{
    if (!v) return;
    rata_voice_destroy(v->voice);
    free(v->saw); free(v->square); free(v);
}

void rata_vocoder_reset(RataVocoder* v)
{
    if (!v) return;
    rata_voice_reset(v->voice);
    bands_set(v, v->want >= 8 ? v->want : 32);
    memset(v->in, 0, sizeof(v->in)); memset(v->cl, 0, sizeof(v->cl)); memset(v->cr, 0, sizeof(v->cr)); memset(v->out, 0, sizeof(v->out));
    v->fill = v->rpos = v->turn = 0;
    v->seed = 22222u;
    for (int i = 0; i < SLOTS; ++i) {
        Slot* s = &v->slot[i];
        s->note = -1; s->held = false; s->pitch = 48.0f; s->amp = 0.0f;
        for (int k = 0; k < STRINGS; ++k) { v->seed = v->seed * 1664525u + 1013904223u; s->ph[k] = v->seed; }
    }
    v->note = -1;
    v->m = v->off = v->st_in = v->last = v->unv = v->hiss = v->key = 0.0f;
    v->norm = 1.0f;
}

void rata_vocoder_status(const RataVocoder* v, RataVocoderStatus* o)
{
    o->in = v->st_in; o->note = -1; o->count = 0;
    for (int i = 0; i < SLOTS; ++i) {
        if (!v->slot[i].held) continue;
        if (o->note < 0 || v->slot[i].note < o->note) o->note = v->slot[i].note;
        o->count++;
    }
}

/* ---- Which notes ---- */

static bool in_set(const uint32_t set[4], int n) { return n >= 0 && n < 128 && (set[n >> 5] & (1u << (n & 31))) != 0u; }

static int nearest(const uint32_t set[4], float m)
{
    int best = -1;
    float bd = 1e9f;
    for (int n = 0; n < 128; ++n) {
        const float d = fabsf((float)n - m);
        if (d < bd && in_set(set, n)) { bd = d; best = n; }
    }
    return best;
}

static int steps_up(const uint32_t set[4], int n, int k)
{
    const int from = n;
    while (k > 0 && n < 127) if (in_set(set, ++n)) --k;
    return k ? from : n;
}

/* Each measurement of the voice: the note it is nearest to */
static void follow(RataVocoder* v, const RataVocoderParams* q)
{
    RataVoiceInfo i;
    rata_voice_info(v->voice, &i);
    v->unv += (i.voiced ? 0.35f : i.sure_noise ? 0.5f : 0.0f) * ((i.voiced ? 0.0f : 1.0f) - v->unv);
    if (!i.voiced) {
        v->st_in = 0.0f;
        if (v->note >= 0 && !in_set(q->notes, v->note)) v->note = nearest(q->notes, (float)v->note);
        return;
    }
    const float m = 69.0f + 12.0f * log2f(v->sr / (i.period * q->ref));
    const bool  fresh = v->st_in == 0.0f;
    v->m = fresh || fabsf(m - v->m) > 1.5f ? m : v->m + 0.25f * (m - v->m);
    v->st_in = v->m;
    const int n = nearest(q->notes, v->m);
    if (n == v->note) v->turn = 0;
    else {
        const float d = v->note < 0 ? 9.0f : fabsf(v->m - (float)v->note) - fabsf(v->m - (float)n);
        if (v->note >= 0 && d > 4.0f) v->turn += 2;                             /* a leap: is it sure? */
        else if (fresh || d > 0.9f || !in_set(q->notes, v->note)) v->turn += 8;
        else v->turn = d > 0.25f ? v->turn + 1 : 0;
        if (v->turn >= 8) { v->note = n; v->turn = 0; }
    }
    v->off = v->note >= 0 ? v->m - (float)v->note : 0.0f;
    v->off = v->off > 3.0f ? 3.0f : v->off < -3.0f ? -3.0f : v->off;
}

static void notes(RataVocoder* v, const RataVocoderParams* q, float secs)
{
    if (q->played) {
        int  held = 0;
        bool has[128] = { false };
        for (int n = 0; n < 128; ++n) held += in_set(q->notes, n);
        for (int i = 0; i < SLOTS; ++i) {
            Slot* s = &v->slot[i];
            s->held = s->held && in_set(q->notes, s->note) && !has[s->note];
            if (s->held) has[s->note] = true;
        }
        for (int n = 0; n < 128; ++n) {
            if (has[n] || !in_set(q->notes, n)) continue;
            Slot* b = NULL;
            for (int i = 0; i < SLOTS; ++i) if (!v->slot[i].held && (!b || v->slot[i].amp < b->amp)) b = &v->slot[i];
            if (!b) break;
            b->pitch = held == 1 && v->last > 0.0f ? v->last : (float)n;        /* one key after another: it slides */
            b->note = n; b->held = true;
        }
        if (held == 1) for (int i = 0; i < SLOTS; ++i) if (v->slot[i].held) v->last = v->slot[i].pitch;
        if (held > 1) v->last = 0.0f;
    } else {
        int at[4] = { -1, -1, -1, -1 };
        int n = v->note;
        if (n < 0) n = nearest(q->notes, 48.0f);                                /* nobody has sung yet */
        if (n >= 0) {
            int pcs = 0;
            for (int k = 60; k < 72; ++k) pcs += in_set(q->notes, k);
            const bool all = pcs > 8;                                           /* chromatic: a major chord */
            at[0] = n;
            if (q->harmony == RATA_VOC_OCTAVE) at[1] = n - 12;
            if (q->harmony == RATA_VOC_FIFTH)  at[1] = all ? n + 7 : nearest(q->notes, (float)n + 7.0f);
            if (q->harmony >= RATA_VOC_TRIAD) { at[1] = all ? n + 4 : steps_up(q->notes, n, 2); at[2] = all ? n + 7 : steps_up(q->notes, n, 4); }
            if (q->harmony == RATA_VOC_SEVENTH) at[3] = all ? n + 11 : steps_up(q->notes, n, 6);
        }
        for (int i = 0; i < SLOTS; ++i) {
            Slot* s = &v->slot[i];
            if (i >= 4 || at[i] < 0 || at[i] > 127) { s->held = false; continue; }
            if (!s->held && s->amp < 1e-3f) s->pitch = (float)at[i];
            s->note = at[i]; s->held = true;
        }
    }
    const float kg = q->glide_ms < 0.5f ? 1.0f : 1.0f - expf(-secs * 3000.0f / q->glide_ms);
    const float mv = q->played ? 0.0f : q->follow * v->off;
    for (int i = 0; i < SLOTS; ++i) if (v->slot[i].held) v->slot[i].pitch += kg * ((float)v->slot[i].note + mv - v->slot[i].pitch);
}

/* ---- The instrument ---- */

static void wave(const RataVocoder* v, const float* tab, uint32_t* phase, float hz, float a0, float a1, float gl, float gr, int n, float* l, float* r)
{
    const float top = 18000.0f < 0.48f * v->sr ? 18000.0f : 0.48f * v->sr;
    int lv = (int)ceilf(2.0f * log2f(640.0f * hz / top));
    lv = lv < 0 ? 0 : lv > LEVELS - 1 ? LEVELS - 1 : lv;
    if (hz > top) return;
    tab += lv * (TAB + 4);
    const uint32_t inc = (uint32_t)((double)hz / v->sr * 4294967296.0);
    uint32_t ph = *phase;
    const float da = (a1 - a0) / (float)n;
    for (int i = 0; i < n; ++i) {
        const float* y = tab + (ph >> 20);
        const float  t = (float)(ph & 0xFFFFFu) * (1.0f / 1048576.0f);
        const float  c1 = 0.5f * (y[2] - y[0]), c2 = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3], c3 = 0.5f * (y[3] - y[0]) + 1.5f * (y[1] - y[2]);
        const float  s = (((c3 * t + c2) * t + c1) * t + y[1]) * a0;
        l[i] += gl * s; r[i] += gr * s;
        a0 += da; ph += inc;
    }
    *phase = ph;
}

static void instrument(RataVocoder* v, const RataVocoderParams* q, int n)
{
    static const float kAt[STRINGS]  = { 0.0f, -1.0f, 1.0f, -0.62f, 0.57f, -0.27f, 0.31f };
    static const float kPan[STRINGS] = { 0.0f, -0.8f, 0.8f, 0.5f, -0.5f, -0.9f, 0.9f };
    const float secs = (float)n / v->sr;
    notes(v, q, secs);
    int held = 0;
    for (int i = 0; i < SLOTS; ++i) held += v->slot[i].held;
    const float ka = 1.0f - expf(-secs / 0.004f), kr = 1.0f - expf(-secs / 0.025f), was = v->norm;
    if (held) v->norm += (1.0f - expf(-secs / 0.010f)) * (1.0f / sqrtf((float)held) - v->norm);
    v->key += (held ? ka : kr) * ((held ? 1.0f : 0.0f) - v->key);
    memset(v->cl, 0, sizeof(float) * (size_t)n); memset(v->cr, 0, sizeof(float) * (size_t)n);
    for (int i = 0; i < SLOTS; ++i) {
        Slot* s = &v->slot[i];
        const float a0 = s->amp * was;
        s->amp += (s->held ? ka : kr) * ((s->held ? 1.0f : 0.0f) - s->amp);
        if (!s->held && s->amp < 1e-4f) { s->amp = 0.0f; s->note = -1; continue; }
        const float a1 = s->amp * v->norm, hz = q->ref * powf(2.0f, (s->pitch + 12.0f * (float)q->octave - 69.0f) / 12.0f);
        if (q->carrier == RATA_VOC_STRINGS) {
            for (int k = 0; k < STRINGS; ++k) {
                const float p = kPan[k] * q->spread, g = 1.0f / sqrtf((float)STRINGS);
                wave(v, v->saw, &s->ph[k], hz * powf(2.0f, kAt[k] * (0.04f + 0.30f * q->spread) / 12.0f), a0, a1, g * sqrtf(1.0f - p), g * sqrtf(1.0f + p), n, v->cl, v->cr);
            }
        } else wave(v, q->carrier == RATA_VOC_SQUARE ? v->square : v->saw, &s->ph[0], hz, a0, a1, 1.0f, 1.0f, n, v->cl, v->cr);
    }
}

/* ---- The bands ---- */

/* Sum of the measurements from `from` to `from + len` blocks ago, parts of a block included */
static void ring_sum(const RataVocoder* v, float from, float len, float* e)
{
    memset(e, 0, sizeof(float) * NB);
    const float to = from + len;
    for (int j = (int)from; (float)j < to && j < RING; ++j) {
        const float a = from > (float)j ? from - (float)j : 0.0f, b = to < (float)(j + 1) ? to - (float)j : 1.0f, k = b - a;
        const float* r = v->ring[(v->rpos - 1 - j) & (RING - 1)];
        for (int i = 0; i < NB; ++i) e[i] += k * r[i];
    }
}

/* Energy per Hz, averaged over at least span Hz around each band */
static void density(const RataVocoder* v, const float* e, float span, float* d)
{
    const int nb = v->nb;
    float cum[NB + 1];
    cum[0] = 0.0f;
    for (int i = 0; i < nb; ++i) { d[i] = e[i] / v->width[i]; cum[i + 1] = cum[i] + e[i]; }
    for (int i = 0; i < nb && v->width[i] < span; ++i) {
        float a = v->f[i] - 0.5f * span, b = v->f[i] + 0.5f * span, c[2];
        if (a < v->edge[0]) a = v->edge[0];
        if (b > v->edge[nb]) b = v->edge[nb];
        for (int j = 0; j < 2; ++j) {
            const float f = j ? b : a;
            int k = i;
            while (k > 0 && v->edge[k] > f) --k;
            while (k < nb - 1 && v->edge[k + 1] < f) ++k;
            c[j] = cum[k] + (cum[k + 1] - cum[k]) * (f - v->edge[k]) / (v->edge[k + 1] - v->edge[k]);
        }
        d[i] = (c[1] - c[0]) / ((b - a) * 1.02f);
    }
}

static void gains(RataVocoder* v, const RataVocoderParams* q, int n, float* gt, float* gn)
{
    const int   nb = v->nb;
    const float secs = (float)n / v->sr;
    float e[NB], d[NB], g[NB];
    RataVoiceInfo in;
    rata_voice_info(v->voice, &in);

    /* Over whole periods of the voice, or some milliseconds when there is none */
    const float ms = 0.001f * v->sr / (float)n;
    const Speed* sp = &v->sp;
    float w = in.voiced ? in.period / (float)n : sp->noise * ms;
    if (in.voiced) { const float p = w; while (w < 2.8f * ms) w += p; }
    if (w > RING / 2 - 1) w = RING / 2 - 1;
    ring_sum(v, 0.0f, w, e);
    for (int i = 0; i < NB; ++i) e[i] /= w;

    /* What was measured is half a window old, and older by what the filter takes. The delay asked for is less:
       the energy goes on as it has been going since the same point of the period before. A held sound is the
       same as there, so it is as even as without this. */
    if (in.voiced) {
        float s0[NB], s1[NB];
        const float m = 0.5f * w;
        ring_sum(v, 0.0f, m, s0);
        ring_sum(v, w, m, s1);
        for (int i = 0; i < nb; ++i) {
            const float late = (0.5f * w + 1.0f) / ms + v->late[i];
            float x = (late - sp->left) * ms / w;
            if (x <= 0.0f) continue;
            if (x > 2.0f) x = 2.0f;
            const float f = 0.06f * e[i] * m + 1e-20f;                          /* from silence it does not leap */
            e[i] *= powf((s0[i] + f) / (s1[i] + f), x);
        }
    }

    /* What is always there: the least of the last two to four seconds. A held note is not noise, time stops for it. */
    const float ks = 1.0f - expf(-secs / 0.060f);
    if (!in.voiced) v->low_t += secs;
    const bool next = v->low_t > 2.0f;
    if (next) v->low_t = 0.0f;
    for (int i = 0; i < nb; ++i) {
        v->slow[i] += ks * (e[i] - v->slow[i]);
        if (next) { v->low[1][i] = v->low[0][i]; v->low[0][i] = v->slow[i]; }
        if (v->slow[i] < v->low[0][i]) v->low[0][i] = v->slow[i];
        const float fl = v->low[0][i] < v->low[1][i] ? v->low[0][i] : v->low[1][i];
        if (q->clean > 0.0f) {
            float r = 1.0f - 3.0f * q->clean * fl / (e[i] + 1e-20f);
            const float least = 1.0f - 0.97f * q->clean;
            r = r < least ? least : r;
            e[i] *= powf(r, 1.0f + q->clean);
        }
    }

    /* An s: more energy above than below */
    float hi = 0.0f, all = 1e-12f;
    for (int i = 0; i < nb; ++i) { all += e[i]; if (v->f[i] > 3200.0f) hi += e[i]; }
    float h = (hi / all - 0.25f) / 0.35f;
    h = h < 0.0f ? 0.0f : h > 1.0f ? 1.0f : h;
    v->hiss += (h > v->hiss ? 1.0f - expf(-secs / 0.001f) : 1.0f - expf(-secs / 0.010f)) * (h - v->hiss);

    density(v, e, in.voiced ? v->sr / in.period : 0.0f, d);

    /* Strength, with its own times up and down */
    const float ku = q->attack_ms < 0.2f ? 1.0f : 1.0f - expf(-secs * 1000.0f / q->attack_ms), rel = q->release_ms - sp->less;
    const float kd = rel < 0.2f ? 1.0f : 1.0f - expf(-secs * 1000.0f / rel);
    for (int i = 0; i < nb; ++i) {
        const float a = sqrtf(d[i]);
        v->env[i] += (a > v->env[i] ? ku : kd) * (a - v->env[i]);
    }
    if (fabsf(q->formant) > 0.01f) {
        const float r = powf(2.0f, -q->formant / 12.0f), z0 = zf(v->edge[0]), dz = (zf(v->edge[nb]) - z0) / (float)nb;
        for (int i = 0; i < nb; ++i) {
            float x = (zf(v->f[i] * r) - z0) / dz - 0.5f, fade = 1.0f;
            if (x > (float)(nb - 1)) { fade = 1.0f / (1.0f + 2.0f * (x - (float)(nb - 1))); x = (float)(nb - 1); }
            if (x < 0.0f) x = 0.0f;
            const int k = (int)x, k1 = k + 1 < nb ? k + 1 : k;
            g[i] = fade * (v->env[k] + (x - (float)k) * (v->env[k1] - v->env[k]));
        }
    } else memcpy(g, v->env, sizeof(g));

    const float key = q->carrier <= RATA_VOC_STRINGS ? v->key : 1.0f;
    const float nd = sqrtf(0.5f * v->sr * 3.0f);                                /* noise of -1..1, per Hz */
    for (int i = 0; i < nb; ++i) {
        float u = v->f[i] > 2000.0f && v->hiss > v->unv ? v->hiss : v->unv;
        u *= q->consonants;
        if (q->carrier == RATA_VOC_NOISE) u = 1.0f;
        const float t = q->carrier == RATA_VOC_SIDECHAIN ? v->cd[i] : sqrtf(2.0f * v->f[i]);
        gt[i] = v->sign[i] * 0.80f * q->gain * g[i] * sqrtf(1.0f - u) * t;
        gn[i] = v->sign[i] * 0.80f * q->gain * g[i] * sqrtf(u) * key * nd;
    }
}

/* Sidechain: what each of its bands needs to be even, one over its amplitude per Hz */
static void side_level(RataVocoder* v, const RataVocoderParams* q, int n)
{
    const int nb = v->nb;
    float e[NB], d[NB], all = 0.0f;
    memset(e, 0, sizeof(e));
    for (int j = 0; j < n; ++j) {
        const float *l = v->yl + j * NB, *r = v->yr + j * NB;
        for (int i = 0; i < NB; ++i) e[i] += l[i] * l[i] + r[i] * r[i];
    }
    for (int i = 0; i < nb; ++i) { e[i] *= 0.5f / (float)n; }
    const float secs = (float)n / v->sr, ku = 1.0f - expf(-secs / 0.004f), kd = 1.0f - expf(-secs / 0.080f);
    float* s = v->acc;                                                          /* followed energy */
    for (int i = 0; i < nb; ++i) { s[i] += (e[i] > s[i] ? ku : kd) * (e[i] - s[i]); all += s[i]; }
    density(v, s, 220.0f, d);
    for (int i = 0; i < nb; ++i) {
        const float p = all / (PINK * v->f[i]) + 1e-12f;                        /* as if it were as strong in every octave */
        const float x = d[i] > 1e-4f * p ? d[i] : 1e-4f * p;                    /* nothing is raised by more than 40 dB */
        const float floor_ = 1e-6f / (PINK * v->f[i]);                          /* below -60 dB it is silence */
        v->cd[i] = 1.0f / sqrtf(p * powf(x / p, q->even) + floor_);
    }
}

static void block(RataVocoder* v, const RataVocoderParams* q)
{
    const int n = v->step, nb = v->nb, n4 = (nb + 3) & ~3;
    for (int i = 0; i < n; ++i) {
        v->seed ^= v->seed << 13; v->seed ^= v->seed >> 17; v->seed ^= v->seed << 5;
        v->nz[i] = (float)(int32_t)v->seed * (1.0f / 2147483648.0f);
    }
    bank_run(&v->ear, &v->sv, nb, v->in, n, v->yv);
    float* r = v->ring[v->rpos & (RING - 1)];
    memset(r, 0, sizeof(float) * NB);
    for (int j = 0; j < n; ++j) {
        const float* y = v->yv + j * NB;
        for (int i = 0; i < NB; ++i) r[i] += y[i] * y[i];
    }
    for (int i = 0; i < NB; ++i) r[i] *= v->wide[i] / (float)n;
    v->rpos = (v->rpos + 1) & (RING - 1);

    if (q->carrier <= RATA_VOC_STRINGS) instrument(v, q, n);
    const bool tone = q->carrier != RATA_VOC_NOISE, two = q->carrier >= RATA_VOC_STRINGS;
    if (tone) bank_run(&v->bank, &v->sl, nb, v->cl, n, v->yl);
    if (tone && two) bank_run(&v->bank, &v->sr_, nb, v->cr, n, v->yr);
    bank_run(&v->bank, &v->sn, nb, v->nz, n, v->yn);
    if (q->carrier == RATA_VOC_SIDECHAIN) side_level(v, q, n);

    float gt[NB] = { 0 }, gn[NB] = { 0 }, dt[NB], dn[NB];
    gains(v, q, n, gt, gn);
    for (int i = 0; i < NB; ++i) { dt[i] = (gt[i] - v->gt[i]) / (float)n; dn[i] = (gn[i] - v->gn[i]) / (float)n; }
    for (int j = 0; j < n; ++j) {
        const float *yl = v->yl + j * NB, *yr = (two ? v->yr : v->yl) + j * NB, *yn = v->yn + j * NB;
        const float  k = (float)(j + 1);
        float l = 0.0f, o = 0.0f, s = 0.0f;
        if (tone) for (int i = 0; i < n4; ++i) { const float g = v->gt[i] + k * dt[i]; l += g * yl[i]; o += g * yr[i]; }
        for (int i = 0; i < n4; ++i) s += (v->gn[i] + k * dn[i]) * yn[i];
        v->out[j * 2] = l + s; v->out[j * 2 + 1] = o + s;
    }
    memcpy(v->gt, gt, sizeof(gt)); memcpy(v->gn, gn, sizeof(gn));
}

void rata_vocoder_process(RataVocoder* v, const RataVocoderParams* q, float* lr, const float* side, uint32_t frames)
{
    if (!v || !q || !lr) return;
    int want = q->bands < 8 ? 8 : q->bands > NB ? NB : q->bands;
    if (want != v->want) { v->want = want; memset(v->acc, 0, sizeof(v->acc)); bands_set(v, want); }
    if (delay_in(q->delay_ms) != v->sp.ms) { v->sp = speed_of(q->delay_ms); ears_set(v); }
    rata_voice_range(v->voice, q->lo_hz, q->hi_hz);
    while (frames > 0u) {
        uint32_t m = rata_voice_left(v->voice);
        if (m > frames) m = frames;
        if (m > (uint32_t)(v->step - v->fill)) m = (uint32_t)(v->step - v->fill);
        float* mono = v->in + v->fill;
        for (uint32_t i = 0; i < m; ++i) {
            const float x = 0.5f * (lr[i * 2u] + lr[i * 2u + 1u]);
            mono[i] = isfinite(x) ? x : 0.0f;
            if (q->carrier == RATA_VOC_SIDECHAIN) {
                const float a = side ? side[i * 2u] : 0.0f, b = side ? side[i * 2u + 1u] : 0.0f;
                v->cl[v->fill + (int)i] = isfinite(a) ? a : 0.0f;
                v->cr[v->fill + (int)i] = isfinite(b) ? b : 0.0f;
            }
            lr[i * 2u] = v->out[(v->fill + (int)i) * 2]; lr[i * 2u + 1u] = v->out[(v->fill + (int)i) * 2 + 1];
        }
        if (rata_voice_feed(v->voice, mono, m)) follow(v, q);
        v->fill += (int)m;
        if (v->fill == v->step) { block(v, q); v->fill = 0; }
        if (side) side += m * 2u;
        lr += m * 2u;
        frames -= m;
    }
}
