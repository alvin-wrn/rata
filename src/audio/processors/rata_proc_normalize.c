/* Normalize: slow automatic gain towards a target peak level, never above -0.1 dBFS. */

#include "rata_proc.h"

#include <math.h>

void rata_proc_normalize_bypass(RataProcState* d)
{
    d->norm_gain = 1.0f;
    d->norm_env  = 0.0f;
}

void rata_proc_normalize_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr)
{
    float target = powf(10.0f, nd->norm_target_db / 20.0f);
    target = rata_proc_clampf(target, 0.005f, 0.99f);
    float sr_sc = rata_proc_clampf(48000.0f / (float)(sr ? sr : 48000u), 0.25f, 1.2f);
    float c_env_att = 0.015f * sr_sc;
    float c_env_rel = 0.00018f * sr_sc;
    float c_g_att   = 0.03f * sr_sc;
    float c_g_rel   = 0.00035f * sr_sc;

    for (uint32_t f = 0; f < step; ++f) {
        float l = lr[f * 2u];
        float r = lr[f * 2u + 1u];
        float pk = fmaxf(fabsf(l), fabsf(r));
        d->norm_env += ((pk > d->norm_env) ? c_env_att : c_env_rel) * (pk - d->norm_env);

        float desired = 1.0f;
        if (d->norm_env > 0.0018f) desired = rata_proc_clampf(target / d->norm_env, 0.02f, 15.85f);
        d->norm_gain += ((desired < d->norm_gain) ? c_g_att : c_g_rel) * (desired - d->norm_gain);

        float nl = l * d->norm_gain;
        float nr = r * d->norm_gain;
        float npk = fmaxf(fabsf(nl), fabsf(nr));
        if (npk > 0.99f) {
            float pull = 0.99f / npk;
            d->norm_gain *= pull;
            nl *= pull;
            nr *= pull;
        }
        lr[f * 2u]      = nl;
        lr[f * 2u + 1u] = nr;
    }
}
