#ifndef RATA_LFO_H
#define RATA_LFO_H

/* Shared parts of the Modulation and Filter processors: the low-frequency oscillator, the band
   split and the loop safety.
   The position is a cycle number plus a phase, and the value is a pure function of both: any
   number of readers (voices, channels) can look at it with their own phase offset and stay
   locked together. Random shapes take one value per cycle from a hash of the cycle number. */

#include "rata_fxdsp.h"
#include "../../common/rata_fx.h"

#define RATA_LFO_N 1024

typedef struct RataLfo {
    float    tab[RATA_LFO_N + 1];   /* One cycle, -1 .. 1 (shapes that repeat) */
    int      shape;
    float    phase;                 /* 0 .. 1 */
    uint32_t cycle;
} RataLfo;

static inline float rata_lfo_hash(uint32_t n, uint32_t seed)
{
    uint32_t h = n * 0x9E3779B1u + seed * 0x85EBCA77u + 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return (float)(h >> 8) * (2.0f / 16777215.0f) - 1.0f;
}

/* Fills the table of the shape (drawn: the point curve) */
static inline void rata_lfo_set(RataLfo* o, int shape, const RataEqCurve* drawn)
{
    o->shape = shape;
    if (shape == RATA_LFO_RANDOM || shape == RATA_LFO_HOLD) return;
    if (shape == RATA_LFO_DRAWN) {
        rata_curve_sample(drawn, o->tab, RATA_LFO_N + 1);
        for (int i = 0; i <= RATA_LFO_N; ++i) {
            float v = o->tab[i];
            o->tab[i] = v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
        }
        return;
    }
    for (int i = 0; i <= RATA_LFO_N; ++i) {
        float p = (float)i / (float)RATA_LFO_N, v;
        switch (shape) {
        case RATA_LFO_TRIANGLE:  v = (p < 0.25f) ? 4.0f * p : (p < 0.75f) ? 2.0f - 4.0f * p : 4.0f * p - 4.0f; break;
        case RATA_LFO_RAMP_UP:   v = 2.0f * p - 1.0f; break;
        case RATA_LFO_RAMP_DOWN: v = 1.0f - 2.0f * p; break;
        case RATA_LFO_SQUARE:    v = (p < 0.5f) ? 1.0f : -1.0f; break;
        default:                 v = (float)sin(2.0 * M_PI * (double)p); break;
        }
        o->tab[i] = v;
    }
}

static inline void rata_lfo_reset(RataLfo* o) { o->phase = 0.0f; o->cycle = 0u; }

static inline void rata_lfo_step(RataLfo* o, float inc)
{
    o->phase += inc;
    while (o->phase >= 1.0f) { o->phase -= 1.0f; o->cycle++; }
}

/* Smooth random walk between one value per cycle */
static inline float rata_lfo_walk(const RataLfo* o, float off, uint32_t seed)
{
    float    p = o->phase + off;
    uint32_t c = o->cycle;
    if (p >= 1.0f) { p -= 1.0f; c++; }
    float a = rata_lfo_hash(c, seed), b = rata_lfo_hash(c + 1u, seed);
    return a + (b - a) * p * p * (3.0f - 2.0f * p);
}

/* Value (-1 .. 1) seen with a phase offset off (0 .. 1) */
static inline float rata_lfo_value(const RataLfo* o, float off, uint32_t seed)
{
    if (o->shape == RATA_LFO_RANDOM) return rata_lfo_walk(o, off, seed);
    float    p = o->phase + off;
    uint32_t c = o->cycle;
    if (p >= 1.0f) { p -= 1.0f; c++; }
    if (o->shape == RATA_LFO_HOLD) return rata_lfo_hash(c, seed);
    float u = p * (float)RATA_LFO_N;
    int   i = (int)u;
    if (i >= RATA_LFO_N) i = RATA_LFO_N - 1;
    return o->tab[i] + (u - (float)i) * (o->tab[i + 1] - o->tab[i]);
}

/* Safety of a feedback loop or a resonance: exact below t, rounded off to at most 2 t above */
static inline float rata_loop_limit(float v, float t)
{
    float a = fabsf(v);
    if (a <= t) return v;
    float y = t + t * (a - t) / a;
    return v < 0.0f ? -y : y;
}

/* Low-pass of a band split (2nd order Butterworth, trapezoidal): unlike a biquad, its frequency
   can jump while it runs without a transient. The rest of the band is the input minus this. */
typedef struct RataSplit {
    bool  on;
    float a1, a2, a3;
    float ic[2][2];
} RataSplit;

static inline void rata_split_clear(RataSplit* q) { q->ic[0][0] = q->ic[0][1] = q->ic[1][0] = q->ic[1][1] = 0.0f; }

static inline void rata_split_set(RataSplit* q, float hz, float sr)
{
    bool on = hz > 10.5f && hz < 0.45f * sr;
    if (on) {
        float g = tanf((float)M_PI * hz / sr);
        q->a1 = 1.0f / (1.0f + g * (g + 1.41421356f));
        q->a2 = g * q->a1;
        q->a3 = g * q->a2;
        if (!q->on) rata_split_clear(q);
    }
    q->on = on;
}

static inline float rata_split_low(RataSplit* q, int c, float x)
{
    float v3 = x - q->ic[c][1];
    float v1 = q->a1 * q->ic[c][0] + q->a2 * v3;
    float v2 = q->ic[c][1] + q->a2 * q->ic[c][0] + q->a3 * v3;
    q->ic[c][0] = 2.0f * v1 - q->ic[c][0];
    q->ic[c][1] = 2.0f * v2 - q->ic[c][1];
    return v2;
}

static inline void rata_split_flush(RataSplit* q)
{
    for (int c = 0; c < 2; ++c) for (int i = 0; i < 2; ++i) q->ic[c][i] = rata_flush(q->ic[c][i]);
}

/* Cycles per sample of a rate in Hz or of a note length at a tempo */
static inline float rata_lfo_inc(bool tempo, float hz, float bpm, int div, float sr)
{
    float f = tempo ? 1000.0f / rata_fx_div_ms(bpm, div) : hz;
    if (f < 0.0f) f = 0.0f;
    if (f > 100.0f) f = 100.0f;
    return f / sr;
}

#endif
