/* Pitch: constant pitch shift in semitones. */

#include "rata_proc.h"

void rata_proc_pitch_bypass(RataProcState* d)
{
    if (d->pitch_l) rata_pitch_reset(d->pitch_l);
    if (d->pitch_r) rata_pitch_reset(d->pitch_r);
}

void rata_proc_pitch_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step)
{
    if (!d->pitch_l || step == 0u || step > RATA_PROC_MAX_STEP) return;

    float st = rata_proc_clampf(nd->pitch_st, -48.0f, 48.0f);
    float in_l[RATA_PROC_MAX_STEP], out_l[RATA_PROC_MAX_STEP];
    float in_r[RATA_PROC_MAX_STEP], out_r[RATA_PROC_MAX_STEP];

    for (uint32_t f = 0; f < step; ++f) {
        in_l[f] = lr[f * 2u];
        in_r[f] = lr[f * 2u + 1u];
    }
    rata_pitch_set_params(d->pitch_l, st, false);
    rata_pitch_process(d->pitch_l, in_l, out_l, step);
    /* Both channels advance every block so neither side goes stale */
    if (d->pitch_r) {
        rata_pitch_set_params(d->pitch_r, st, false);
        rata_pitch_process(d->pitch_r, in_r, out_r, step);
    }
    for (uint32_t f = 0; f < step; ++f) {
        lr[f * 2u]      = out_l[f];
        lr[f * 2u + 1u] = d->pitch_r ? out_r[f] : out_l[f];
    }
}
