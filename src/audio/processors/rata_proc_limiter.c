/* Limiter: instant attack, exponential release, hard ceiling. */

#include "rata_proc.h"

#include <math.h>

void rata_proc_limiter_bypass(RataProcState* d)
{
    d->lim_gain  = 1.0f;
    d->lim_gr_db = 0.0f;
}

void rata_proc_limiter_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr)
{
    float ceil_db  = rata_proc_clampf(nd->lim_ceiling_db, -24.0f, 0.0f);
    float rel_ms   = rata_proc_clampf(nd->lim_release_ms, 2.0f, 1000.0f);
    float ceil_lin = powf(10.0f, ceil_db / 20.0f);
    float rel_c    = 1.0f - expf(-1.0f / (0.001f * rel_ms * (float)sr));
    float min_gain = 1.0f;

    for (uint32_t f = 0; f < step; ++f) {
        float l = lr[f * 2u], r = lr[f * 2u + 1u];
        float pk = fmaxf(fabsf(l), fabsf(r));
        float req = (pk > ceil_lin && pk > 1e-7f) ? (ceil_lin / pk) : 1.0f;
        if (req < d->lim_gain) d->lim_gain = req;
        else                   d->lim_gain += rel_c * (req - d->lim_gain);
        if (d->lim_gain < min_gain) min_gain = d->lim_gain;
        lr[f * 2u]      = rata_proc_clampf(l * d->lim_gain, -ceil_lin, ceil_lin);
        lr[f * 2u + 1u] = rata_proc_clampf(r * d->lim_gain, -ceil_lin, ceil_lin);
    }
    d->lim_gr_db = (min_gain < 0.9999f) ? (20.0f * log10f(fmaxf(min_gain, 1e-4f))) : 0.0f;
}
