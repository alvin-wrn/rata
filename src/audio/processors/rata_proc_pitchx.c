/* Pitch (table-driven): the node around rata_pitchx.c. The dry signal of Mix waits as
   long as the shifted one, so both are heard together. */

#include "rata_fx_family.h"
#include "rata_dry.h"
#include "audio/rata_pitchx.h"

#include <stdlib.h>

typedef struct Ptx {
    uint32_t    sr;
    RataPitchX* core;
    RataDry     dry;
} Ptx;

uint32_t rata_ptx_latency(const RataFxSettings* fx, uint32_t sr) { return fx ? rata_pitchx_latency(fx->val[RATA_PTX_DELAY], sr) : 0u; }

void* rata_ptx_create(uint32_t sr)
{
    Ptx* d = (Ptx*)calloc(1, sizeof(Ptx));
    if (!d) return NULL;
    d->sr   = sr;
    d->core = rata_pitchx_create(sr);
    if (!d->core || !rata_dry_alloc(&d->dry, rata_pitchx_latency(RATA_PITCHX_MAX_MS, sr))) { rata_ptx_destroy(d); return NULL; }
    return d;
}

void rata_ptx_destroy(void* p)
{
    Ptx* d = (Ptx*)p;
    if (!d) return;
    rata_pitchx_destroy(d->core);
    rata_dry_free(&d->dry);
    free(d);
}

void rata_ptx_reset(void* p)
{
    Ptx* d = (Ptx*)p;
    if (!d) return;
    rata_pitchx_reset(d->core);
    rata_dry_clear(&d->dry);
}

void rata_ptx_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Ptx* d = (Ptx*)p;
    if (!d || !fx) return;
    RataPitchXParams q;
    q.semitones = fx->val[RATA_PTX_SHIFT];
    q.keep      = fx->val[RATA_PTX_KEEP] >= 0.5f;
    q.formant   = q.keep ? rata_proc_clampf(fx->val[RATA_PTX_FORMANT], -24.0f, 24.0f) : 0.0f;
    q.delay_ms  = fx->val[RATA_PTX_DELAY];
    rata_dry_take(&d->dry, lr, n);
    rata_pitchx_process(d->core, &q, lr, n);
    rata_dry_blend(&d->dry, lr, n, rata_pitchx_latency(q.delay_ms, d->sr), rata_proc_clampf(fx->val[RATA_PTX_MIX] * 0.01f, 0.0f, 1.0f), rata_coef_ms(15.0f, (float)d->sr));
}
