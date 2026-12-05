/* Compressor: peak envelope, soft 2 dB knee, make-up gain. */

#include "rata_proc.h"

#include <math.h>

void rata_proc_compressor_bypass(RataProcState* d)
{
    d->comp_env   = 0.0f;
    d->comp_gr_db = 0.0f;
}

void rata_proc_compressor_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr)
{
    float att_ms = rata_proc_clampf(nd->comp_attack_ms,  0.2f, 200.0f);
    float rel_ms = rata_proc_clampf(nd->comp_release_ms, 5.0f, 2000.0f);
    float ratio  = rata_proc_clampf(nd->comp_ratio, 1.0f, 30.0f);
    float thresh = rata_proc_clampf(nd->comp_thresh_db, -60.0f, 0.0f);
    float makeup = rata_proc_clampf(nd->comp_makeup_db, -24.0f, 24.0f);

    float ca = 1.0f - expf(-1.0f / (0.001f * att_ms * (float)sr));
    float cr = 1.0f - expf(-1.0f / (0.001f * rel_ms * (float)sr));
    float makeup_lin = powf(10.0f, makeup / 20.0f);
    float slope = 1.0f - (1.0f / ratio);
    float worst_gr = 0.0f;

    for (uint32_t f = 0; f < step; ++f) {
        float l = lr[f * 2u], r = lr[f * 2u + 1u];
        float pk = fmaxf(fabsf(l), fabsf(r));
        float coeff = (pk > d->comp_env) ? ca : cr;
        d->comp_env += coeff * (pk - d->comp_env);

        float gr_db = 0.0f;
        if (d->comp_env > 1e-6f && slope > 0.001f) {
            float over = 20.0f * log10f(d->comp_env) - thresh;
            if (over > -1.0f) {
                if (over < 1.0f) {
                    float x = over + 1.0f;
                    gr_db = -slope * (x * x) * 0.25f;
                } else {
                    gr_db = -slope * over;
                }
            }
        }
        if (gr_db < worst_gr) worst_gr = gr_db;
        float gain = powf(10.0f, gr_db / 20.0f) * makeup_lin;
        lr[f * 2u]      = l * gain;
        lr[f * 2u + 1u] = r * gain;
    }
    d->comp_gr_db = worst_gr;
}
