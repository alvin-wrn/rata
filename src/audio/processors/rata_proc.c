#include "rata_proc.h"
#include "../../common/rata_fx.h"

#include <math.h>
#include <string.h>

/* Scalar state only: instance pointers handed over by the engine are kept */
static void init_scalars(RataProcState* d)
{
    d->cur_gain       = 1.0f;
    d->norm_gain      = 1.0f;
    d->lim_gain       = 1.0f;
    d->last_midi      = -1;
    d->tuner_midi     = -1;
    d->at_status_midi = -1;
    d->inited         = true;
}

void rata_proc_state_reset(RataProcState* d)
{
    memset(d, 0, sizeof(*d));
    d->cur_gain       = 1.0f;
    d->norm_gain      = 1.0f;
    d->lim_gain       = 1.0f;
    d->last_midi      = -1;
    d->tuner_midi     = -1;
    d->at_status_midi = -1;
    d->inited         = true;
}

void rata_proc_blend_dry_wet(float* wet_lr, const float* dry_lr, uint32_t step, float mix)
{
    float m = rata_proc_clampf(mix, 0.0f, 1.0f);
    if (m >= 0.9999f) return;
    uint32_t n = step * 2u;
    if (m <= 0.0001f) {
        memcpy(wet_lr, dry_lr, n * sizeof(float));
        return;
    }
    for (uint32_t i = 0; i < n; ++i) {
        wet_lr[i] = dry_lr[i] + m * (wet_lr[i] - dry_lr[i]);
    }
}

/* Dry/Wet amount of processors that offer one (1.0 = fully processed) */
static float proc_mix(const RataNode* nd)
{
    switch (nd->proc_type) {
    case RATA_APROC_AUTOTUNE:   return nd->at_mix;
    case RATA_APROC_VIBRATO:    return nd->vib_mix;
    case RATA_APROC_PITCH:      return nd->pitch_mix;
    case RATA_APROC_EQ:         return nd->eq.mix;
    default:                    return 1.0f;
    }
}

void rata_proc_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx)
{
    if (!d || !nd || !lr || step == 0u || step > RATA_PROC_MAX_STEP) return;
    if (!d->inited) init_scalars(d);

    float mix = proc_mix(nd);
    bool use_mix = (mix < 0.9999f) && ctx->dry_tmp;
    /* Node bypass: every processor takes its own 'off' path, so its state resets the same way */
    bool byp = nd->bypass;

    if (nd->proc_type != RATA_APROC_LOUDNESS) d->loud.armed = false;   /* a Loudness node later starts fresh */
    switch (nd->proc_type) {
    case RATA_APROC_LOUDNESS:
        rata_proc_loudness_process(&d->loud, lr, step, ctx->sr);
        return;   /* measures only: the audio passes unchanged */
    case RATA_APROC_WAVEFORM:
    case RATA_APROC_SPECTRUM:
    case RATA_APROC_STEREO:
    case RATA_APROC_TONALITY:
        return;   /* Analyzers: audio passes unchanged (the engine's tap feeds the inspector) */

    case RATA_APROC_TUNER:
        /* Analysis only: audio passes through unchanged */
        if (nd->tuner_on && !byp) rata_proc_tuner_process(d, lr, step, ctx->sr);
        else              rata_proc_tuner_bypass(d);
        return;

    case RATA_APROC_AUTOTUNE:
        if (byp || !nd->at_on || !d->autotune) { rata_proc_autotune_bypass(d); return; }
        if (use_mix) memcpy(ctx->dry_tmp, lr, step * 2u * sizeof(float));
        rata_proc_autotune_process(d, nd, lr, step, ctx);
        break;

    case RATA_APROC_VIBRATO:
        if (byp || !nd->vib_on || !d->vib_pitch_l) { rata_proc_vibrato_bypass(d); return; }
        if (use_mix) memcpy(ctx->dry_tmp, lr, step * 2u * sizeof(float));
        rata_proc_vibrato_process(d, nd, lr, step, ctx->sr);
        break;

    case RATA_APROC_PITCH:
        if (byp || !nd->pitch_on || !d->pitch_l) { rata_proc_pitch_bypass(d); return; }
        if (use_mix) memcpy(ctx->dry_tmp, lr, step * 2u * sizeof(float));
        rata_proc_pitch_process(d, nd, lr, step);
        break;

    case RATA_APROC_EQ:
        if (byp || !nd->eq.enabled || !d->eq_active) return;
        if (use_mix) memcpy(ctx->dry_tmp, lr, step * 2u * sizeof(float));
        rata_proc_eq_process(d, lr, step);
        break;


    case RATA_APROC_NORMALIZE:
        if (byp || !nd->norm_on) { rata_proc_normalize_bypass(d); return; }
        rata_proc_normalize_process(d, nd, lr, step, ctx->sr);
        break;

    case RATA_APROC_GAIN:
        /* Gain ramps back to unity on its own when bypassed (no clicks) */
        rata_proc_gain_process(d, nd, lr, step, nd->gain_on && !byp);
        break;

    default:
        /* Table-driven processors: Mix, latency alignment and tails are handled inside */
        if (!rata_fx_is_fx(nd->proc_type)) return;
        if (byp || !nd->fx.on || !d->fx) {
            rata_fx_dsp_bypass(d->fx);
            d->comp_gr_db = d->lim_gr_db = 0.0f;
            d->dyn_in_db = -120.0f;
            return;
        }
        rata_fx_dsp_process(d->fx, nd, lr, step);
        {
            float in_db, gr_db;
            if (rata_fx_dsp_meters(d->fx, &in_db, &gr_db)) {
                d->dyn_in_db = in_db;
                if (nd->proc_type == RATA_APROC_COMPRESSOR) d->comp_gr_db = gr_db;
                else                                        d->lim_gr_db  = gr_db;
            }
        }
        break;
    }

    if (use_mix) rata_proc_blend_dry_wet(lr, ctx->dry_tmp, step, mix);
    /* No clamp here: chained processors keep headroom; Output and encoders clamp. A
       non-finite sample would poison every following node, so those are zeroed. */
    for (uint32_t i = 0; i < step * 2u; ++i) {
        if (!isfinite(lr[i])) lr[i] = 0.0f;
    }
}
