/* Gain: smoothed level change in dB. When bypassed it glides back to unity. */

#include "rata_proc.h"

#include <math.h>

void rata_proc_gain_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step)
{
    float target = nd->gain_on ? powf(10.0f, nd->gain_db / 20.0f) : 1.0f;
    if (!isfinite(target) || target < 0.0f) target = 1.0f;
    if (target > 32.0f) target = 32.0f;
    if (!nd->gain_on && fabsf(d->cur_gain - 1.0f) <= 0.001f) {
        d->cur_gain = 1.0f;
        return;
    }
    for (uint32_t f = 0; f < step; ++f) {
        d->cur_gain += 0.02f * (target - d->cur_gain);
        lr[f * 2u]      *= d->cur_gain;
        lr[f * 2u + 1u] *= d->cur_gain;
    }
}
