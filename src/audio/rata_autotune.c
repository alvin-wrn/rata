/* Auto-Tune. Three parts:
 *
 * 1. What is sung, from rata_voice.c: the length of each period, with the moment it belongs to.
 * 2. Where it should be. The pitch is split in two: the middle of the note and the movement around
 *    it. Tune moves the middle, Steady removes the movement; each has its own control.
 * 3. The change. A reading head goes over the last milliseconds of sound at the speed the new pitch
 *    asks for. When it gets ahead or behind, it goes to the same point of another period, where the
 *    two resemble each other most, through a short crossfade. A voice corrected by half a semitone
 *    needs this a few times a second and is untouched in between; noise, drums and consonants go by at
 *    their own speed. The correction of each moment is applied to that moment: the head is as far
 *    behind as the measurement.
 *
 * Reading faster or slower also moves the formants. A filter puts them back: the outline of the
 * spectrum as it was over the outline as it is now, without delay (minimum phase). Near the
 * original pitch it does nothing. */
#if defined(__GNUC__)
#pragma GCC optimize("O3,tree-vectorize,associative-math,no-signed-zeros,no-trapping-math")   /* sums in any order: four at a time */
#endif

#include "audio/rata_autotune.h"
#include "audio/rata_fft.h"
#include "audio/rata_voice.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI2    6.28318530717958647692f
#define TAPS   32               /* interpolation */
#define PHASES 256
#define CUTS   6                /* narrower filters, for reading fast */
#define TRACK  512              /* corrections kept, one a measurement */
#define EFFT   2048             /* spectrum the outline comes from, at 44.1 / 48 kHz */
#define HFFT   1024             /* design of the formant filter */
#define FIRN   384

#define LEAST  (TAPS / 2 + 1)   /* samples the head needs ahead */
static const float kCut[CUTS] = { 1.0f, 0.86f, 0.72f, 0.58f, 0.43f, 0.28f };

struct RataAutotune {
    float      sr;
    int        mul;             /* 1 at 44.1 / 48 kHz, 2, 4 */
    uint32_t   hop;
    RataVoice* voice;

    int        size;            /* power of two */
    float     *hl, *hr, *hm;    /* input, written twice */
    int64_t    now;             /* samples in */
    double     pos, old;        /* reading heads: the one in use and the one fading out */
    int        fade, fade_n;    /* samples left of the crossfade; its length */
    float      rho;             /* how much both sides of it resemble */
    float     *sinc;            /* CUTS x (PHASES + 1) x TAPS */
    int        cut;
    float      rate;
    double     want;            /* delay in use, samples; 0 = none yet */
    bool       moved;           /* it is another one, the head still has to go there */

    /* The correction */
    bool       on;              /* there is a pitch */
    float      cur, slow, dec, mid, hi, lo, cor, c;
    int        age, leap, quiet, note;
    float      chord;
    bool       is_chord;
    float      track[TRACK];
    int64_t    tr_last;         /* cell of the newest */
    float      tr_slope;        /* semitones a sample */
    float      st_in, st_out;

    /* Formants */
    float     *etw, *ewin, *er, *ei, *pw, *cum, *lg;
    float     *fir, *fir_to, *fir_d;
    float     *zl, *zr;         /* shifted sound, written twice */
    int        firn, zpos;
    int        edue, espan;     /* measurements since the last design, and until the next */
    float      edone;           /* speed it was made for */
    bool       flat;            /* the filter is 1 and stays so */
    float      fw;
};

static float* fa(size_t n) { return (float*)calloc(n + 16u, sizeof(float)); }

RataAutotune* rata_autotune_create(uint32_t sr)
{
    RataAutotune* a = (RataAutotune*)calloc(1, sizeof(*a));
    if (!a) return NULL;
    if (sr < 8000u) sr = 48000u;
    a->sr    = (float)sr;
    a->mul   = sr > 100000u ? 4 : sr > 50000u ? 2 : 1;
    a->voice = rata_voice_create(sr);
    a->size  = 8192 * a->mul;
    a->firn  = FIRN * a->mul;
    const size_t n = (size_t)a->size, e = (size_t)(EFFT * a->mul), f = (size_t)a->firn;
    a->hl = fa(n * 2u); a->hr = fa(n * 2u); a->hm = fa(n * 2u);
    a->sinc = fa(CUTS * (PHASES + 1) * TAPS);
    a->etw = fa(e); a->ewin = fa(e); a->er = fa(e); a->ei = fa(e); a->pw = fa(e); a->cum = fa(e); a->lg = fa(e);
    a->fir = fa(f); a->fir_to = fa(f); a->fir_d = fa(f); a->zl = fa(f * 2u); a->zr = fa(f * 2u);
    if (!a->voice || !a->hl || !a->hr || !a->hm || !a->sinc || !a->etw || !a->ewin || !a->er || !a->ei || !a->pw || !a->cum || !a->lg ||
        !a->fir || !a->fir_to || !a->fir_d || !a->zl || !a->zr) {
        rata_autotune_destroy(a);
        return NULL;
    }
    a->hop = rata_voice_hop(a->voice);
    for (int c = 0; c < CUTS; ++c)
        for (int p = 0; p <= PHASES; ++p) {
            float* w = a->sinc + (c * (PHASES + 1) + p) * TAPS;
            double s = 0.0;
            for (int i = 0; i < TAPS; ++i) {
                double t = (double)(i - TAPS / 2 + 1) - (double)p / PHASES, x = 3.141592653589793 * t * kCut[c], u = t / (TAPS / 2.0);
                double k = fabs(u) >= 1.0 ? 0.0 : 0.42 + 0.5 * cos(3.141592653589793 * u) + 0.08 * cos(6.283185307179586 * u);
                w[i] = (float)((fabs(x) < 1e-9 ? 1.0 : sin(x) / x) * k);
                s += w[i];
            }
            for (int i = 0; i < TAPS; ++i) w[i] = (float)(w[i] / s);
        }
    const int en = EFFT * a->mul, up = en * 3 / 4;
    rata_fft_table(a->etw, en);
    for (int i = 0; i < en; ++i)
        a->ewin[i] = i < up ? 0.5f - 0.5f * cosf(0.5f * PI2 * ((float)i + 0.5f) / (float)up) : 0.5f + 0.5f * cosf(0.5f * PI2 * ((float)(i - up) + 0.5f) / (float)(en - up));
    rata_autotune_reset(a);
    return a;
}

void rata_autotune_destroy(RataAutotune* a)
{
    if (!a) return;
    rata_voice_destroy(a->voice);
    free(a->hl); free(a->hr); free(a->hm); free(a->sinc);
    free(a->etw); free(a->ewin); free(a->er); free(a->ei); free(a->pw); free(a->cum); free(a->lg);
    free(a->fir); free(a->fir_to); free(a->fir_d); free(a->zl); free(a->zr);
    free(a);
}

void rata_autotune_reset(RataAutotune* a)
{
    if (!a) return;
    rata_voice_reset(a->voice);
    const size_t n = (size_t)a->size * 2u * sizeof(float), f = (size_t)a->firn * sizeof(float);
    memset(a->hl, 0, n); memset(a->hr, 0, n); memset(a->hm, 0, n);
    memset(a->fir, 0, f); memset(a->fir_to, 0, f); memset(a->fir_d, 0, f);
    memset(a->zl, 0, f * 2u); memset(a->zr, 0, f * 2u);
    memset(a->track, 0, sizeof(a->track));
    a->fir[0] = a->fir_to[0] = 1.0f;
    a->flat = true;
    a->zpos = a->edue = 0;
    a->espan = 4;
    a->edone = 1.0f;
    a->fw   = 10.0f;
    a->now  = 0;
    a->pos  = a->old = -1.0e9;                  /* placed by the first block */
    a->fade = 0;
    a->cut  = 0;
    a->rate = 1.0f;
    a->want = 0.0;
    a->moved = false;
    a->on   = a->is_chord = false;
    a->cur = a->slow = a->dec = a->mid = a->hi = a->lo = a->cor = a->c = a->chord = a->st_in = a->st_out = a->tr_slope = 0.0f;
    a->age = a->leap = a->quiet = 0;
    a->note = -1;
    a->tr_last = 0;
}

uint32_t rata_autotune_latency(float ms, uint32_t sr)
{
    ms = ms > RATA_AUTOTUNE_MIN_MS ? (ms < RATA_AUTOTUNE_MAX_MS ? ms : RATA_AUTOTUNE_MAX_MS) : RATA_AUTOTUNE_MIN_MS;
    const uint32_t n = (uint32_t)(ms * 0.001f * (float)sr + 0.5f);
    return n > LEAST ? n : LEAST + 1u;
}

void rata_autotune_status(const RataAutotune* a, RataAutotuneStatus* o)
{
    o->in = a->st_in; o->out = a->st_out; o->note = a->note; o->shift = a->cor; o->chord = a->is_chord;
}

/* ---- Where the pitch should be ---- */

static int nearest(const uint32_t set[4], float m)
{
    int best = -1;
    float bd = 1e9f;
    for (int n = 0; n < 128; ++n) {
        if (!(set[n >> 5] & (1u << (n & 31)))) continue;
        float d = fabsf((float)n - m);
        if (d < bd) { bd = d; best = n; }
    }
    return best;
}

static void track_put(RataAutotune* a, double t, float v, float slope)
{
    int64_t g = (int64_t)floor(t / (double)a->hop + 0.5);
    if (g > a->tr_last) {
        if (g - a->tr_last > TRACK / 2) a->tr_last = g - 1;
        const float v0 = a->track[a->tr_last & (TRACK - 1)];
        const int64_t g0 = a->tr_last;
        for (int64_t i = g0 + 1; i <= g; ++i) a->track[i & (TRACK - 1)] = v0 + (v - v0) * (float)(i - g0) / (float)(g - g0);
        a->tr_last = g;
    }
    a->tr_slope = slope;
}

static float track_at(const RataAutotune* a, double t)
{
    const double q = t / (double)a->hop;
    if (q >= (double)a->tr_last) {              /* not measured yet: it goes on as it was going */
        float d = (float)(t - (double)a->tr_last * (double)a->hop), top = 0.010f * a->sr;
        return a->track[a->tr_last & (TRACK - 1)] + a->tr_slope * (d < top ? d : top);
    }
    const int64_t i = (int64_t)floor(q);
    if (a->tr_last - i > TRACK - 2) return a->track[a->tr_last & (TRACK - 1)];
    const float f = (float)(q - (double)i);
    return a->track[i & (TRACK - 1)] + f * (a->track[(i + 1) & (TRACK - 1)] - a->track[i & (TRACK - 1)]);
}

static void decide(RataAutotune* a, const RataAutotuneParams* q)
{
    RataVoiceInfo v;
    rata_voice_info(a->voice, &v);
    const float hs = (float)a->hop / a->sr;     /* seconds a measurement */
    const bool  any = (q->notes[0] | q->notes[1] | q->notes[2] | q->notes[3]) != 0u;
    uint32_t    pcs = 0u;
    for (int n = 0; n < 128; ++n) if (q->notes[n >> 5] & (1u << (n & 31))) pcs |= 1u << (n % 12);

    float sure = 0.0f, shift = 0.0f;
    if (q->listen != RATA_AT_LISTEN_VOICE) shift = rata_voice_chord(a->voice, pcs, q->ref, pcs == 0xFFFu ? 0.5f : 1.0f, &sure);

    const bool voice = v.voiced && q->listen != RATA_AT_LISTEN_CHORDS;
    float slope = 0.0f;
    a->st_in = 0.0f;
    if (voice) {
        const float m = 69.0f + 12.0f * log2f(a->sr / (v.period * q->ref));
        a->quiet = 0;
        a->is_chord = false;
        const bool far = a->on && fabsf(m - a->cur) > 2.5f;
        a->leap = far ? a->leap + 1 : 0;
        if (far && a->leap < 10) {
            /* A leap, or a moment of doubt: as it was until it is clear */
        } else if (!a->on || far) {
            a->leap = 0;
            const bool leap = a->on;
            a->cur = a->slow = a->dec = a->mid = a->hi = a->lo = m;
            a->age = 1;
            a->note = nearest(q->notes, m);
            if (!leap) a->c = a->note >= 0 ? q->tune * ((float)a->note - m) : 0.0f;     /* a note starts in its place */
            a->on = true;
        } else {
            const float was = a->cur, ks = v.conf > 0.95f ? 1.0f : v.conf < 0.6f ? 0.3f : 0.3f + 0.7f * (v.conf - 0.6f) / 0.35f;
            const float dev = fabsf(m - a->cur) / 0.04f;                        /* a cent or two is not the voice */
            a->cur += ks * (dev > 1.0f ? 1.0f : 0.2f + 0.8f * dev) * (m - a->cur);
            slope = (a->cur - was) / (float)a->hop;
            a->age++;
            const float ka = fmaxf(1.0f / (float)a->age, hs / 0.180f);
            a->slow += ka * (a->cur - a->slow);
            a->dec  += (1.0f - expf(-hs / 0.012f)) * (a->cur - a->dec);
            /* Another note? At once when the voice goes clearly beyond where it has been moving (a
               vibrato comes back, a step does not); otherwise when it stays nearer to the other one */
            a->mid += (1.0f - expf(-hs / (0.004f + 0.100f * q->hold))) * (a->dec - a->mid);
            const float back = 1.0f - expf(-hs / 0.500f);
            const int   n = nearest(q->notes, a->dec), nm = nearest(q->notes, a->mid);
            int to = a->note;
            if (n < 0) to = -1;
            else if (a->note < 0 || !(q->notes[a->note >> 5] & (1u << (a->note & 31)))) to = n;
            else {
                const float sg = n > a->note ? 1.0f : -1.0f;
                const float d = (fabsf(a->dec - (float)a->note) - fabsf(a->dec - (float)n)) / fmaxf(fabsf((float)(n - a->note)), 1.0f);     /* 0 halfway, 1 there */
                const bool  out = sg > 0.0f ? a->dec > a->hi + 0.15f : a->dec < a->lo - 0.15f;
                if (n != a->note && ((out && d > 0.10f + 0.60f * q->hold) || fabsf(a->dec - (float)a->note) > 1.6f * fabsf((float)(n - a->note)) || (d > 0.5f && abs(n - a->note) > 2))) to = n;
                else if (nm != a->note) {
                    const float e = (fabsf(a->mid - (float)a->note) - fabsf(a->mid - (float)nm)) / fmaxf(fabsf((float)(nm - a->note)), 1.0f);
                    if (e > 0.05f + 0.30f * q->hold) to = nm;
                }
            }
            a->hi = a->dec > a->hi ? a->dec : a->hi + back * (a->slow - a->hi);
            a->lo = a->dec < a->lo ? a->dec : a->lo + back * (a->slow - a->lo);
            if (to != a->note) {
                const float keep = a->c + q->steady * (a->slow - a->cur);
                a->slow = a->mid = a->hi = a->lo = a->dec;
                a->age  = 1 + (int)(0.010f / hs);
                a->c    = keep - q->steady * (a->slow - a->cur);
                a->note = to;
            }
        }
        const float want = a->note >= 0 ? q->tune * ((float)a->note - a->slow) : 0.0f;
        a->c += (q->speed_ms < 0.5f ? 1.0f : 1.0f - expf(-hs * 1000.0f / q->speed_ms)) * (want - a->c);
        a->cor = a->note >= 0 ? a->c + q->steady * (a->slow - a->cur) : a->c;
        slope  = a->note >= 0 ? -q->steady * slope : 0.0f;
        a->st_in = a->cur; a->st_out = a->cur + a->cor;
    } else {
        if (a->quiet < 100000) a->quiet++;
        const float t = (float)a->quiet * hs;
        if (sure > 0.4f && any && (t > 0.030f || q->listen == RATA_AT_LISTEN_CHORDS)) {
            if (!a->is_chord) { a->is_chord = true; a->chord = shift; a->on = false; }
            a->chord += (1.0f - expf(-hs / 0.080f)) * (shift - a->chord);
            const float sp = q->speed_ms > 20.0f ? q->speed_ms : 20.0f;
            a->cor += (1.0f - expf(-hs * 1000.0f / sp)) * (q->tune * a->chord - a->cor);
            a->note = -1;
        } else if (a->is_chord && sure > 0.1f) {
            /* a drum over the chord: as it was */
        } else if (v.sure_noise || t > 0.080f) {
            a->cor *= expf(-hs / (v.sure_noise ? (fabsf(a->cor) > 2.0f ? 0.003f : 0.008f) : 0.030f));
            if (fabsf(a->cor) < 1e-4f) a->cor = 0.0f;
            a->is_chord = false;
            if (t > 0.020f) { a->on = false; a->note = -1; }
        }
        a->c = a->cor;
    }
    const float top = 36.0f;
    a->cor = a->cor > top ? top : a->cor < -top ? -top : a->cor;
    track_put(a, (double)a->now - (voice ? (double)v.lag : 0.5 * (double)a->hop), a->cor, slope);
}

/* ---- The reading head ---- */

/* Resemblance of what is around p with what is d samples before */
static float alike(const RataAutotune* a, int64_t p, int d, int w)
{
    const int mask = a->size - 1;
    const float* l = a->hl + ((p - w) & mask);
    const float* r = a->hr + ((p - w) & mask);
    const float* l2 = a->hl + ((p - w - d) & mask);
    const float* r2 = a->hr + ((p - w - d) & mask);
    float s = 0.0f, e = 1e-12f, f = 1e-12f;
    for (int i = 0; i < w; ++i) {
        s += l[i] * l2[i] + r[i] * r2[i];
        e += l[i] * l[i] + r[i] * r[i];
        f += l2[i] * l2[i] + r2[i] * r2[i];
    }
    return s / sqrtf(e * f);
}

/* How far to go in a voice: whole periods, at least 3 ms if there is room */
static float whole(const RataAutotune* a, const RataVoiceInfo* v, float room)
{
    float d = v->period;
    while (d < 0.003f * a->sr && d + v->period < room) d += v->period;
    return d;
}

/* Goes to the same point of another period: back when the head runs out of sound, forward when it
   falls behind. Returns false when it is better to wait. */
static bool jump(RataAutotune* a, const RataVoiceInfo* v, bool back, float room, bool must)
{
    const int   mul = a->mul;
    const float ms = 0.001f * a->sr;
    float d, like = 0.0f;
    if (v->voiced) {
        d = whole(a, v, room);
    } else {
        float lo = 3.0f * ms, hi = room > 6.0f * ms ? room : 6.0f * ms;
        d = rata_voice_repeat(a->voice, lo, hi, &like);
    }
    /* The exact distance, on the sound itself */
    const double base = a->pos;
    const int64_t p = (int64_t)floor(base);
    const int     w = (int)(v->voiced ? fmaxf(v->period, 2.5f * ms) : 6.0f * ms);
    int           s = (int)(v->voiced ? 0.02f * d + 4.0f * (float)mul : 6.0f * (float)mul);
    const int64_t q = back ? p : p + (int64_t)(d + 0.5f);       /* always compare the later one with the earlier */
    int64_t       end = q + w / 2;
    if (end > a->now) end = a->now;
    int   bi = 0;
    float bv = -2.0f, y[3] = { 0, 0, 0 };
    const int c = (int)(d + 0.5f);
    if (!back && end - c < 0) return false;
    for (int i = -s; i <= s; ++i) {
        float g = alike(a, end, c + i, w);
        if (g > bv) { bv = g; bi = i; }
    }
    for (int i = 0; i < 3; ++i) y[i] = alike(a, end, c + bi + i - 1, w);
    const float k = y[0] - 2.0f * y[1] + y[2];
    float o = k < -1e-9f ? 0.5f * (y[0] - y[2]) / k : 0.0f;
    o = o > 0.5f ? 0.5f : o < -0.5f ? -0.5f : o;
    if (!must && bv < 0.80f) return false;
    const double dist = (double)(c + bi) + (double)o;
    a->old = a->pos;
    a->pos = back ? a->pos - dist : a->pos + dist;
    a->rho = bv < 0.0f ? 0.0f : bv;

    float n = v->voiced ? fmaxf(1.0f * v->period, 2.0f * ms) : 8.0f * ms;
    const float r = fabsf(a->rate - 1.0f);
    if (r * n > 0.45f * (float)dist) n = 0.45f * (float)dist / r;       /* done before the next one */
    if (n < 0.5f * ms) n = 0.5f * ms;
    a->fade = a->fade_n = (int)n;
    return true;
}

/* Where there is no note any place will do: a consonant goes by with the delay that was asked for, and the
   next note starts there */
static void settle(RataAutotune* a, double want)
{
    const double d = (double)a->now - a->pos - want;
    const int    w = (int)(0.003f * a->sr);
    a->old = a->pos;
    a->pos += d;
    const int64_t e = (int64_t)floor(d > 0.0 ? a->pos : a->old);
    const float   r = alike(a, e, (int)(fabs(d) + 0.5), w);
    a->rho  = r < 0.0f ? 0.0f : r;
    a->fade = a->fade_n = (int)(0.004f * a->sr);
}

static inline void read_at(const RataAutotune* a, double pos, float* l, float* r)
{
    const int64_t i = (int64_t)floor(pos);
    const float   f = (float)(pos - (double)i) * PHASES;
    const int     p = (int)f;
    const float   t = f - (float)p;
    const float* restrict w0 = a->sinc + (a->cut * (PHASES + 1) + p) * TAPS;
    const float* restrict w1 = w0 + TAPS;
    const int at = (int)((i - TAPS / 2 + 1) & (a->size - 1));
    const float* restrict xl = a->hl + at;
    const float* restrict xr = a->hr + at;
    float sl = 0.0f, sr = 0.0f;
    for (int k = 0; k < TAPS; ++k) {
        const float w = w0[k] + t * (w1[k] - w0[k]);
        sl += w * xl[k]; sr += w * xr[k];
    }
    *l = sl; *r = sr;
}

/* ---- Formants ---- */

static void box(const float* src, float* dst, float* cum, int n, float w)
{
    cum[0] = 0.0f;
    for (int i = 0; i < n; ++i) cum[i + 1] = cum[i] + src[i];
    for (int i = 0; i < n; ++i) {
        float a = (float)i + 0.5f - 0.5f * w, b = (float)i + 0.5f + 0.5f * w;
        if (a < 0.0f) a = 0.0f;
        if (b > (float)n - 0.001f) b = (float)n - 0.001f;
        const int   ia = (int)a, ib = (int)b;
        const float ca = cum[ia] + (a - (float)ia) * (cum[ia + 1] - cum[ia]), cb = cum[ib] + (b - (float)ib) * (cum[ib + 1] - cum[ib]);
        const float v = (cb - ca) / (b - a);
        dst[i] = v > 0.0f ? v : 0.0f;
    }
}

static void outline(RataAutotune* a, const RataVoiceInfo* v, float ratio, float shift)
{
    const int n = EFFT * a->mul, h = n / 2, m = HFFT * a->mul;
    const float* x = a->hm + (((a->now - n) & (a->size - 1)));
    for (int i = 0; i < n; ++i) { a->er[i] = x[i] * a->ewin[i]; a->ei[i] = 0.0f; }
    rata_fft(a->etw, n, n, a->er, a->ei);
    float top = 0.0f;
    for (int k = 0; k < h; ++k) { a->pw[k] = a->er[k] * a->er[k] + a->ei[k] * a->ei[k]; if (a->pw[k] > top) top = a->pw[k]; }
    const float w = v->voiced ? (float)n / v->period : 250.0f * (float)n / a->sr;
    a->fw += 0.5f * (w - a->fw);
    /* The power averaged over one harmonic, and again on its fourth root: no trace of them is left */
    box(a->pw, a->lg, a->cum, h, a->fw);
    for (int k = 0; k < h; ++k) a->lg[k] = sqrtf(sqrtf(a->lg[k]));
    box(a->lg, a->pw, a->cum, h, a->fw);
    const float fl = sqrtf(sqrtf(top)) * 0.03f + 1e-9f;
    for (int k = 0; k < h; ++k) a->pw[k] = 2.0f * logf(a->pw[k] + fl);          /* of the amplitude */

    /* Filter: from the outline as it arrives to the outline as it should be. Nothing is raised when the
       voice has ended: what comes next (a t, a k) is not what the outline says. */
    const float most = v->voiced || fabsf(ratio - 1.0f) < 0.25f ? 1.6f : 0.0f;
    for (int k = 0; k <= m / 2; ++k) {
        const float f = (float)(2 * k);
        float q0 = f / shift, q1 = f / ratio, y[2];
        for (int j = 0; j < 2; ++j) {
            float q = j ? q1 : q0;
            if (q > (float)h - 1.001f) q = (float)h - 1.001f;
            const int i = (int)q;
            y[j] = a->pw[i] + (q - (float)i) * (a->pw[i + 1] - a->pw[i]);
        }
        float g = y[0] - y[1];
        g = g > most ? most : g < -4.5f ? -4.5f : g;
        a->er[k] = g; a->ei[k] = 0.0f;
        if (k && k < m / 2) { a->er[m - k] = g; a->ei[m - k] = 0.0f; }
    }
    /* Minimum phase */
    rata_fft(a->etw, n, m, a->er, a->ei);
    const float s = 1.0f / (float)m;
    a->er[0] *= s; a->er[m / 2] *= s;
    for (int k = 1; k < m / 2; ++k) a->er[k] *= 2.0f * s;
    for (int k = m / 2 + 1; k < m; ++k) a->er[k] = 0.0f;
    memset(a->ei, 0, (size_t)m * sizeof(float));
    rata_fft(a->etw, n, m, a->er, a->ei);
    for (int k = 0; k < m; ++k) {
        const float g = expf(a->er[k]), p = a->ei[k];
        a->er[k] = g * cosf(p); a->ei[k] = -g * sinf(p);                        /* conjugate: the forward transform goes back */
    }
    rata_fft(a->etw, n, m, a->er, a->ei);
    const int tail = a->firn / 4;
    for (int k = 0; k < a->firn; ++k) {
        float g = a->er[k] * s;
        if (k >= a->firn - tail) g *= 0.5f + 0.5f * cosf(0.5f * PI2 * ((float)(k - a->firn + tail) + 0.5f) / (float)tail);
        a->fir_to[k] = g;
    }
}

static void formants(RataAutotune* a, float* lr, uint32_t n)
{
    const int     f = a->firn;
    const float   sp = 1.0f / (float)((uint32_t)a->espan * a->hop);
    uint32_t done = 0u;
    while (done < n) {
        uint32_t m = n - done < 16u ? n - done : 16u;
        if (!a->flat) for (int k = 0; k < f; ++k) a->fir[k] += a->fir_d[k] * (float)m * sp;
        for (uint32_t i = 0; i < m; ++i) {
            float* o = lr + (done + i) * 2u;
            if (--a->zpos < 0) a->zpos = f - 1;
            a->zl[a->zpos] = a->zl[a->zpos + f] = o[0];
            a->zr[a->zpos] = a->zr[a->zpos + f] = o[1];
            if (a->flat) continue;
            const float* restrict zl = a->zl + a->zpos;
            const float* restrict zr = a->zr + a->zpos;
            const float* restrict h  = a->fir;
            float l = 0.0f, r = 0.0f;
            for (int k = 0; k < f; ++k) { l += h[k] * zl[k]; r += h[k] * zr[k]; }
            o[0] = l; o[1] = r;
        }
        done += m;
    }
}

static void formants_step(RataAutotune* a, const RataAutotuneParams* q, const RataVoiceInfo* v)
{
    const bool quick = fabsf(a->rate / a->edone - 1.0f) > 0.10f;         /* a change of note or the end of a voice: no waiting */
    if (++a->edue < a->espan) return;
    if (a->flat && !q->keep) return;
    a->edue  = 0;
    a->espan = quick ? 1 : 4;
    a->edone = a->rate;
    memcpy(a->fir, a->fir_to, (size_t)a->firn * sizeof(float));                 /* arrived */
    const bool need = q->keep && (fabsf(a->rate - 1.0f) > 2e-4f || fabsf(q->formant) > 0.005f);
    if (need) outline(a, v, a->rate, powf(2.0f, q->formant / 12.0f));
    else {
        if (a->flat) return;
        memset(a->fir_to, 0, (size_t)a->firn * sizeof(float));
        a->fir_to[0] = 1.0f;
    }
    bool same = !need;
    for (int k = 0; k < a->firn; ++k) {
        a->fir_d[k] = a->fir_to[k] - a->fir[k];
        if (a->fir_d[k] != 0.0f) same = false;
    }
    a->flat = same;
}

/* ---- */

static void set_delay(RataAutotune* a, float ms)
{
    const double want = (double)rata_autotune_latency(ms, (uint32_t)a->sr);
    if (a->want > 0.0 && want != a->want) a->moved = true;
    a->want = want;
    if (a->pos < (double)a->now - (double)a->size * 0.5) { a->pos = (double)a->now - want; a->fade = 0; a->moved = false; }
}

static void store(RataAutotune* a, const float* lr, float* mono, uint32_t m)
{
    const int mask = a->size - 1;
    for (uint32_t i = 0; i < m; ++i) {
        float l = lr[i * 2u], r = lr[i * 2u + 1u];
        if (!isfinite(l)) l = 0.0f;
        if (!isfinite(r)) r = 0.0f;
        const int p = (int)((a->now + i) & mask);
        a->hl[p] = a->hl[p + a->size] = l;
        a->hr[p] = a->hr[p + a->size] = r;
        a->hm[p] = a->hm[p + a->size] = mono[i] = 0.5f * (l + r);
    }
    a->now += m;
}

/* m samples are about to be read at r0..r1: too near the newest sound, or too far from it? */
static void stay(RataAutotune* a, const RataVoiceInfo* v, float r0, float r1, uint32_t m)
{
    if (a->fade != 0) return;
    const double want = a->want, least = LEAST, d = (double)(a->now - (int64_t)m) - a->pos;        /* delay now */
    if (a->moved) { a->moved = false; settle(a, want + (double)m); return; }
    const float  up = r1 > r0 ? r1 : r0, run = (float)m * fabsf(up - 1.0f);
    float room = (float)(2.0 * (want - least));                         /* how far a jump may go and stay around the middle */
    const float half = 0.5f * (v->voiced ? whole(a, v, room) : room);
    const double low = want - half > least ? want - half : least;
    if (v->sure_noise && !v->voiced && fabsf(r1 - 1.0f) < 0.003f && fabs(d - want) > 0.0007 * (double)a->sr) settle(a, want + (double)m);
    else if (r1 > 1.0f) {
        const double hard = least + run + (double)(up - 1.0f) * fmaxf(v->voiced ? v->period : 0.0f, 0.008f * a->sr) * 0.5 + 1.0;
        if (d < (low > hard ? low : hard)) jump(a, v, true, room, d < hard + 2.0 * run || v->voiced);
    } else if (r1 < 1.0f) {
        const double high = low + 2.0 * half + run + 2.0;
        if (d > high) jump(a, v, false, room, d > high + 0.25 * want || v->voiced);
    }
}

/* The last m samples stored, heard while the speed goes to r1 */
static void read_out(RataAutotune* a, float* lr, uint32_t m, float r1)
{
    const int64_t t0 = a->now - (int64_t)m;
    const float   dr = (r1 - a->rate) / (float)m;
    for (uint32_t i = 0; i < m; ++i) {
        a->rate += dr;
        const double lim = (double)(t0 + (int64_t)i) - (double)LEAST + 1.0;
        float l, r;
        if (a->pos > lim) a->pos = lim;
        read_at(a, a->pos, &l, &r);
        if (a->fade > 0) {
            float l2, r2;
            if (a->old > lim) a->old = lim;
            read_at(a, a->old, &l2, &r2);
            const float u = (float)a->fade / (float)(a->fade_n + 1), g = 0.5f - 0.5f * cosf(0.5f * PI2 * u), h = 1.0f - g;
            const float k = 1.0f / sqrtf(g * g + h * h + 2.0f * a->rho * g * h);
            l = k * (h * l + g * l2); r = k * (h * r + g * r2);
            a->old += a->rate;
            --a->fade;
        }
        a->pos += a->rate;
        lr[i * 2u] = l; lr[i * 2u + 1u] = r;
    }
    a->rate = r1;
}

static void pick_cut(RataAutotune* a, float r1)
{
    a->cut = 0;
    for (int c = 1; c < CUTS; ++c) if (r1 * kCut[c - 1] > 1.06f) a->cut = c;
}

void rata_autotune_vibrato(RataAutotune* a, const RataVibratoParams* q, double* phase, float* lr, uint32_t frames)
{
    if (!a || !q || !lr) return;
    set_delay(a, q->delay_ms);
    const float  mid = 0.5f * (q->lo + q->hi), amp = 0.5f * fabsf(q->hi - q->lo), hz = q->hz > 0.01f ? q->hz : 0.01f;
    const float  k = 0.0577622650f * amp, w = PI2 * hz / a->sr;
    const double swing = (double)(k / w);                                       /* samples each way */
    /* A vibrato around the note goes and comes back: the delay swings around the one asked for. The
       average speed of equal steps up and down is a hair over 1 (1.4 cents with a semitone each way):
       without it the head would creep forward and have to jump now and then. */
    const float  mean = powf(2.0f, mid / 12.0f) * (1.0f + 0.25f * k * k * (1.0f + 0.0625f * k * k));
    const bool   loop = fabsf(mean - 1.0f) < 0.002f && a->want - swing > (double)LEAST + 2.0;
    if (q->start && q->on && loop) a->moved = true;                             /* nothing was sounding: to the start of the swing */
    while (frames > 0u) {
        uint32_t m = 32u * (uint32_t)a->mul;
        if (!loop && rata_voice_left(a->voice) < m) m = rata_voice_left(a->voice);
        if (m > frames) m = frames;
        float mono[128];
        RataVoiceInfo v;
        memset(&v, 0, sizeof(v));
        store(a, lr, mono, m);
        if (!loop) { rata_voice_feed(a->voice, mono, m); rata_voice_info(a->voice, &v); }

        float r1 = 1.0f;
        const double aim = a->want + (double)m + (loop && q->on ? swing * cos(*phase) : 0.0);      /* as the piece begins */
        if (q->on) {
            *phase += (double)w * (double)m;
            while (*phase >= 6.283185307179586) *phase -= 6.283185307179586;
            r1 = powf(2.0f, (mid + amp * (float)sin(*phase)) / 12.0f);
        }
        if (loop) {
            const double d = (double)a->now - a->pos;
            if (q->on) r1 /= mean;
            if (a->moved && a->fade == 0) { a->moved = false; settle(a, aim); }
            else if (a->fade == 0) {                                            /* what is left of a change of settings goes slowly */
                double e = (d - aim) / (0.15 * (double)a->sr);
                r1 += (float)(e > 0.02 ? 0.02 : e < -0.02 ? -0.02 : e);
            }
        } else stay(a, &v, a->rate, r1, m);
        pick_cut(a, r1);
        read_out(a, lr, m, r1);
        lr += m * 2u;
        frames -= m;
    }
}

void rata_autotune_process(RataAutotune* a, const RataAutotuneParams* q, float* lr, uint32_t frames)
{
    if (!a || !q || !lr) return;
    set_delay(a, q->delay_ms);
    rata_voice_range(a->voice, q->lo_hz, q->hi_hz);

    while (frames > 0u) {
        uint32_t m = rata_voice_left(a->voice);
        if (m > frames) m = frames;
        float mono[1024];
        if (m > 1024u) m = 1024u;
        store(a, lr, mono, m);
        RataVoiceInfo v;
        if (rata_voice_feed(a->voice, mono, m)) {
            decide(a, q);
            rata_voice_info(a->voice, &v);
            formants_step(a, q, &v);
        }
        rata_voice_info(a->voice, &v);

        const float r1 = powf(2.0f, track_at(a, a->pos + (double)m * a->rate) / 12.0f);        /* speed over this piece */
        pick_cut(a, r1);
        stay(a, &v, a->rate, r1, m);
        read_out(a, lr, m, r1);
        formants(a, lr, m);
        lr += m * 2u;
        frames -= m;
    }
}
