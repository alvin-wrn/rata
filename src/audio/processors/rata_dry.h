#ifndef RATA_DRY_H
#define RATA_DRY_H

/* The dry signal of a processor whose output is late: it waits as long, so Mix blends one sound with
   itself. Another delay comes in with a crossfade. */

#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define RATA_DRY_FADE 256u

typedef struct RataDry {
    float*   x;                 /* interleaved ring */
    uint32_t len, pos;          /* frames, a power of two */
    uint32_t lat, old, fade;    /* delay in use, the one that goes out, frames left of that */
    float    mix;
    bool     on;
} RataDry;

static inline bool rata_dry_alloc(RataDry* d, uint32_t max_lat)
{
    for (d->len = 2048u; d->len < RATA_PROC_MAX_STEP + max_lat + 1u; d->len *= 2u) {}
    d->x = (float*)calloc((size_t)d->len * 2u, sizeof(float));
    return d->x != NULL;
}

static inline void rata_dry_free(RataDry* d) { free(d->x); d->x = NULL; }

static inline void rata_dry_clear(RataDry* d)
{
    memset(d->x, 0, (size_t)d->len * 2u * sizeof(float));
    d->on = false;
}

/* Before processing: keeps the block */
static inline void rata_dry_take(RataDry* d, const float* lr, uint32_t n)
{
    for (uint32_t f = 0; f < n; ++f) {
        const uint32_t w = (d->pos + f) & (d->len - 1u);
        d->x[w * 2u]      = lr[f * 2u];
        d->x[w * 2u + 1u] = lr[f * 2u + 1u];
    }
    d->pos = (d->pos + n) & (d->len - 1u);
}

/* After it: lr is the processed sound, lat frames late. ks: how fast Mix moves, per frame */
static inline void rata_dry_blend(RataDry* d, float* lr, uint32_t n, uint32_t lat, float mix, float ks)
{
    const uint32_t mask = d->len - 1u, at = d->pos - n;
    if (!d->on) { d->on = true; d->mix = mix; d->lat = lat; d->fade = 0u; }
    if (mix >= 0.9999f && d->mix >= 0.9999f) { d->lat = lat; d->fade = 0u; return; }
    for (uint32_t f = 0; f < n; ++f) {
        if (d->fade == 0u && d->lat != lat) { d->old = d->lat; d->lat = lat; d->fade = RATA_DRY_FADE; }
        const uint32_t r = (at + f - d->lat) & mask;
        float a = d->x[r * 2u], b = d->x[r * 2u + 1u];
        if (d->fade > 0u) {
            const uint32_t o = (at + f - d->old) & mask;
            const float    g = (float)d->fade-- / (float)(RATA_DRY_FADE + 1u);
            a += g * (d->x[o * 2u] - a);
            b += g * (d->x[o * 2u + 1u] - b);
        }
        d->mix += (mix - d->mix) * ks;
        lr[f * 2u]      = a + d->mix * (lr[f * 2u]      - a);
        lr[f * 2u + 1u] = b + d->mix * (lr[f * 2u + 1u] - b);
    }
}

#endif
