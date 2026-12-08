#ifndef RATA_LANES_H
#define RATA_LANES_H

/* Several processors of a type worked out at once, whatever their settings and their sound: each
   takes one lane of the vectors, so eight cost about what one does. Every step is the same
   operation as in the function for a single one, in the same order: what comes out is the same,
   bit by bit.

   The kernels are plain C with loops over the lanes. Each is built twice, for the vectors every
   x64 has (4 floats) and for AVX2 (8), and RATA_LANES_PICK takes the one that can run here. */

#include "rata_fxdsp.h"
#include <string.h>

#define LW 8                     /* lanes */
#define LB 64                    /* frames a kernel does at a time */

typedef float   RataLane[LW];
typedef int32_t RataLaneI[LW];

#if defined(__GNUC__) && defined(__x86_64__)
#define RATA_LANES_BODY static inline __attribute__((always_inline)) void
#define RATA_LANES_AVX2 __attribute__((target("avx2")))
bool rata_lanes_avx2(void);
#define RATA_LANES_MAKE(name, args, call) \
    static RATA_LANES_AVX2 void name##_avx2 args { name##_body call; } \
    static void name##_base args { name##_body call; } \
    static void name args { if (rata_lanes_avx2()) name##_avx2 call; else name##_base call; }
#else
#define RATA_LANES_BODY static inline void
#define RATA_LANES_MAKE(name, args, call) static void name args { name##_body call; }
#endif

/* One operation in every lane. Left alone the compiler writes so short a loop out before it looks for vectors. */
#if defined(__GNUC__)
#define EACH _Pragma("GCC unroll 1") for (int l = 0; l < LW; ++l)
#define RATA_LANES_INLINE static inline __attribute__((always_inline))
#else
#define EACH for (int l = 0; l < LW; ++l)
#define RATA_LANES_INLINE static inline
#endif

/* A RataBq in every lane; one that is off lets the sound through as it is */
typedef struct RataBqL { RataLane b0, b1, b2, a1, a2, s1[2], s2[2]; } RataBqL;

static inline void rata_lanes_bq_load(RataBqL* q, int l, const RataBq* b, bool on)
{
    q->b0[l] = on ? b->b0 : 1.0f; q->b1[l] = on ? b->b1 : 0.0f; q->b2[l] = on ? b->b2 : 0.0f;
    q->a1[l] = on ? b->a1 : 0.0f; q->a2[l] = on ? b->a2 : 0.0f;
    for (int c = 0; c < 2; ++c) { q->s1[c][l] = on ? b->s1[c] : 0.0f; q->s2[c][l] = on ? b->s2[c] : 0.0f; }
}

static inline void rata_lanes_bq_store(const RataBqL* q, int l, RataBq* b, bool on)
{
    for (int c = 0; c < 2 && on; ++c) { b->s1[c] = rata_flush(q->s1[c][l]); b->s2[c] = rata_flush(q->s2[c][l]); }
}

RATA_LANES_INLINE void rata_lanes_bq(RataBqL* restrict q, int c, float* restrict x)
{
    EACH {
        float in = x[l], y = q->b0[l] * in + q->s1[c][l];
        q->s1[c][l] = q->b1[l] * in - q->a1[l] * y + q->s2[c][l];
        q->s2[c][l] = q->b2[l] * in - q->a2[l] * y;
        x[l] = y;
    }
}

/* rata_lin_to_db and rata_db_to_lin in every lane */
RATA_LANES_INLINE void rata_lanes_to_db(float* restrict o, const float* restrict in)
{
    RataLane  g, m, k;
    RataLaneI b, e;
    EACH g[l] = in[l] > 1e-12f ? in[l] : 1e-12f;
    EACH g[l] = g[l] < 1e30f ? g[l] : 1e30f;
    memcpy(b, g, sizeof(b));
    EACH e[l] = (b[l] - 0x3F3504F3) >> 23;
    EACH b[l] -= e[l] * 8388608;
    memcpy(m, b, sizeof(m));
    EACH k[l] = (float)e[l];
    EACH {
        float s = (m[l] - 1.0f) / (m[l] + 1.0f), q = s * s;
        float v = s * (17.371779f + q * (5.7905931f + q * (3.4743558f + q * (2.4816827f + q * 1.9301977f))));
        o[l] = g[l] > 1e-12f ? v + k[l] * 6.0205999f : -240.0f;
    }
}

RATA_LANES_INLINE void rata_lanes_to_lin(float* restrict o, const float* restrict db)
{
    RataLane  x, e;
    RataLaneI k;
    EACH x[l] = db[l] * 0.16609640474436813f;
    EACH x[l] = x[l] > -126.0f ? x[l] : -126.0f;
    EACH x[l] = x[l] < 127.0f ? x[l] : 127.0f;
    EACH k[l] = (int32_t)(x[l] + 256.5f) - 256;
    EACH x[l] = x[l] - (float)k[l];
    EACH k[l] = (k[l] + 127) * 8388608;
    memcpy(e, k, sizeof(e));
    EACH {
        float r = x[l];
        o[l] = (1.0f + r * (0.69314718f + r * (0.24022651f + r * (0.055504109f + r * (0.0096181291f + r * (0.0013333558f + r * (0.00015403530f + r * 0.000015252734f))))))) * e[l];
    }
}

#endif
