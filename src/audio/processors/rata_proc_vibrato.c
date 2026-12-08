/* Vibrato: a sine moves the reading head of rata_autotune.c, optionally started by an audio threshold.
   Output Delay is how much sound the head has to move in. */

#include "rata_dry.h"
#include "rata_fx_family.h"
#include "../rata_autotune.h"

#include <math.h>

struct RataVib {
    uint32_t      sr;
    RataAutotune* core;
    RataDry       dry;
    double        phase;
    bool          active, was;
    uint64_t      silence;      /* frames under the threshold */
};

uint32_t rata_vib_latency(const RataNode* nd, uint32_t sr) { return nd ? rata_autotune_latency(nd->vib_delay_ms, sr) : 0u; }

RataVib* rata_vib_create(uint32_t sr)
{
    RataVib* d = (RataVib*)calloc(1, sizeof(RataVib));
    if (!d) return NULL;
    d->sr   = sr ? sr : 48000u;
    d->core = rata_autotune_create(d->sr);
    if (!d->core || !rata_dry_alloc(&d->dry, rata_autotune_latency(RATA_AUTOTUNE_MAX_MS, d->sr))) { rata_vib_destroy(d); return NULL; }
    return d;
}

void rata_vib_destroy(RataVib* d)
{
    if (!d) return;
    rata_autotune_destroy(d->core);
    rata_dry_free(&d->dry);
    free(d);
}

void rata_vib_reset(RataVib* d)
{
    if (!d) return;
    rata_autotune_reset(d->core);
    rata_dry_clear(&d->dry);
    d->phase   = 0.0;
    d->active  = d->was = false;
    d->silence = 0u;
}

static void update_trigger(RataVib* d, const RataNode* nd, const float* lr, uint32_t step)
{
    if (!nd->vib_trig_on) {
        d->active  = true;
        d->silence = 0u;
        return;
    }
    float peak = 0.0f;
    for (uint32_t f = 0; f < step * 2u; ++f) {
        float a = fabsf(lr[f]);
        if (a > peak) peak = a;
    }
    const float    trig = powf(10.0f, rata_proc_clampf(nd->vib_trig_db, -60.0f, 0.0f) / 20.0f);
    const uint64_t wait = (uint64_t)llround((double)rata_proc_clampf(nd->vib_wait_s, 0.05f, 5.0f) * (double)d->sr);
    if (peak >= trig) {
        d->active  = true;
        d->silence = 0u;
    } else if (d->active) {
        d->silence += step;
        if (d->silence >= wait) {
            d->active  = false;
            d->silence = 0u;
        }
    }
}

void rata_vib_process(RataVib* d, const RataNode* nd, float* lr, uint32_t step)
{
    if (!d || !nd || step == 0u) return;
    update_trigger(d, nd, lr, step);
    RataVibratoParams q;
    q.lo       = rata_proc_clampf(nd->vib_min_st, -24.0f, 24.0f);
    q.hi       = rata_proc_clampf(nd->vib_max_st, -24.0f, 24.0f);
    q.hz       = nd->vib_rate_unit == RATA_VIB_BPM ? rata_proc_clampf(nd->vib_rate_bpm, 20.0f, 300.0f) / 60.0f
                                                   : 1000.0f / rata_proc_clampf(nd->vib_rate_ms, 20.0f, 5000.0f);
    q.on       = d->active;
    q.start    = d->active && !d->was;
    q.delay_ms = nd->vib_delay_ms;
    if (q.start) d->phase = 0.0;
    d->was = d->active;
    rata_dry_take(&d->dry, lr, step);
    rata_autotune_vibrato(d->core, &q, &d->phase, lr, step);
    rata_dry_blend(&d->dry, lr, step, rata_vib_latency(nd, d->sr), rata_proc_clampf(nd->vib_mix, 0.0f, 1.0f), rata_coef_ms(15.0f, (float)d->sr));
}
