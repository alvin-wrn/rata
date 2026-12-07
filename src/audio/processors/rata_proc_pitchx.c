/* Pitch Experimental (table-driven): the node around rata_pitchx.c. The dry signal of Mix waits as
   long as the shifted one, so both are heard together. */

#include "rata_fx_family.h"
#include "rata_proc.h"
#include "audio/rata_pitchx.h"

#include <stdlib.h>
#include <string.h>

typedef struct Ptx {
    uint32_t    sr;
    RataPitchX* core;
    float*      dry;            /* interleaved ring */
    uint32_t    len, pos;
    float       s_mix;
    bool        s_init;
} Ptx;

static int delay_of(const RataFxSettings* fx) { return (int)(rata_proc_clampf(fx->val[RATA_PTX_DELAY], 0.0f, (float)(RATA_PITCHX_DELAYS - 1)) + 0.5f); }

uint32_t rata_ptx_latency(const RataFxSettings* fx, uint32_t sr) { return fx ? rata_pitchx_latency(delay_of(fx), sr) : 0u; }

void* rata_ptx_create(uint32_t sr)
{
    Ptx* d = (Ptx*)calloc(1, sizeof(Ptx));
    if (!d) return NULL;
    d->sr   = sr;
    d->len  = 2u * rata_pitchx_latency(RATA_PITCHX_DELAYS - 1, sr);      /* a power of two */
    d->core = rata_pitchx_create(sr);
    d->dry  = (float*)calloc((size_t)d->len * 2u, sizeof(float));
    if (!d->core || !d->dry) { rata_ptx_destroy(d); return NULL; }
    return d;
}

void rata_ptx_destroy(void* p)
{
    Ptx* d = (Ptx*)p;
    if (!d) return;
    rata_pitchx_destroy(d->core);
    free(d->dry);
    free(d);
}

void rata_ptx_reset(void* p)
{
    Ptx* d = (Ptx*)p;
    if (!d) return;
    rata_pitchx_reset(d->core);
    memset(d->dry, 0, (size_t)d->len * 2u * sizeof(float));
    d->s_init = false;
}

void rata_ptx_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Ptx* d = (Ptx*)p;
    if (!d || !fx) return;
    RataPitchXParams q;
    q.semitones = fx->val[RATA_PTX_SHIFT];
    q.keep      = fx->val[RATA_PTX_KEEP] >= 0.5f;
    q.formant   = q.keep ? rata_proc_clampf(fx->val[RATA_PTX_FORMANT], -24.0f, 24.0f) : 0.0f;
    q.delay     = delay_of(fx);
    const float    mix = rata_proc_clampf(fx->val[RATA_PTX_MIX] * 0.01f, 0.0f, 1.0f), ks = rata_coef_ms(15.0f, (float)d->sr);
    const uint32_t lat = rata_pitchx_latency(q.delay, d->sr), mask = d->len - 1u, at = d->pos;
    if (!d->s_init) { d->s_mix = mix; d->s_init = true; }

    for (uint32_t f = 0; f < n; ++f) {
        uint32_t w = (at + f) & mask;
        d->dry[w * 2u]      = lr[f * 2u];
        d->dry[w * 2u + 1u] = lr[f * 2u + 1u];
    }
    d->pos = (at + n) & mask;
    rata_pitchx_process(d->core, &q, lr, n);
    if (mix >= 0.9999f && d->s_mix >= 0.9999f) return;
    for (uint32_t f = 0; f < n; ++f) {
        uint32_t r = (at + f - lat) & mask;
        d->s_mix += (mix - d->s_mix) * ks;
        lr[f * 2u]      = d->dry[r * 2u]      + d->s_mix * (lr[f * 2u]      - d->dry[r * 2u]);
        lr[f * 2u + 1u] = d->dry[r * 2u + 1u] + d->s_mix * (lr[f * 2u + 1u] - d->dry[r * 2u + 1u]);
    }
}
