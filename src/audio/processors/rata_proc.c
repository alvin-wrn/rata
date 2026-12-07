#include "rata_proc.h"
#include "../../common/rata_fx.h"

#include <math.h>
#include <string.h>

/* Scalar state only: instance pointers handed over by the engine are kept */
static void init_scalars(RataProcState* d)
{
    d->lim_gain       = 1.0f;
    d->last_midi      = -1;
    d->tuner_midi     = -1;
    d->at_status_midi = -1;
    d->inited         = true;
}

void rata_proc_state_reset(RataProcState* d)
{
    memset(d, 0, sizeof(*d));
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

/* Processors keep running for a moment after they are switched off (and start under the dry
   signal when switched on): the change is a crossfade, never a click */
#define PROC_FADE_MS 8.0f

/* Moves the fade towards on / off over the block and returns whether the processor has to run */
static bool fade_step(RataProcState* d, bool on, uint32_t step, uint32_t sr, float* from, float* to)
{
    float k = (float)step * 1000.0f / (PROC_FADE_MS * (float)(sr ? sr : 48000u));
    *from = d->on_fade;
    *to   = on ? (*from + k > 1.0f ? 1.0f : *from + k) : (*from - k < 0.0f ? 0.0f : *from - k);
    d->on_fade = *to;
    return *from > 0.0f || *to > 0.0f;
}

static void blend_fade(float* wet, const float* dry, uint32_t step, float from, float to)
{
    if (from >= 0.9999f && to >= 0.9999f) return;
    float dg = (to - from) / (float)step, g = from;
    for (uint32_t f = 0; f < step; ++f) {
        g += dg;
        wet[f * 2u]      = dry[f * 2u]      + g * (wet[f * 2u]      - dry[f * 2u]);
        wet[f * 2u + 1u] = dry[f * 2u + 1u] + g * (wet[f * 2u + 1u] - dry[f * 2u + 1u]);
    }
}

static void fx_idle(RataProcState* d)
{
    rata_fx_dsp_bypass(d->fx);
    d->comp_gr_db = d->lim_gr_db = 0.0f;
    d->dyn_in_db = -120.0f;
}

void rata_proc_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx)
{
    if (!d || !nd || !lr || step == 0u || step > RATA_PROC_MAX_STEP) return;
    if (!d->inited) init_scalars(d);

    const int type = nd->proc_type;
    if (type != RATA_APROC_LOUDNESS) d->loud.armed = false;   /* a Loudness node later starts fresh */

    /* Analyzers: the audio passes unchanged */
    switch (type) {
    case RATA_APROC_LOUDNESS:
        rata_proc_loudness_process(&d->loud, lr, step, ctx->sr);
        return;
    case RATA_APROC_WAVEFORM:
    case RATA_APROC_SPECTRUM:
    case RATA_APROC_STEREO:
    case RATA_APROC_TONALITY:
    case RATA_APROC_DIAGNOSIS:
    case RATA_APROC_MATCH:
        return;   /* the engine's tap feeds the inspector */
    case RATA_APROC_TUNER:
        if (nd->tuner_on && !nd->bypass) rata_proc_tuner_process(d, lr, step, ctx->sr, nd->tuner_ref);
        else                             rata_proc_tuner_bypass(d);
        return;
    default:
        break;
    }

    bool  on = !nd->bypass, ready = true, fx = false;
    float mix = 1.0f;
    switch (type) {
    case RATA_APROC_AUTOTUNE: on = on && nd->at_on;    ready = d->autotune != NULL;    mix = nd->at_mix;    break;
    case RATA_APROC_VIBRATO:  on = on && nd->vib_on;   ready = d->vib_pitch_l != NULL; mix = nd->vib_mix;   break;
    case RATA_APROC_PITCH:    on = on && nd->pitch_on; ready = d->pitch_l != NULL;     mix = nd->pitch_mix; break;
    default:
        if (!rata_fx_is_fx(type)) return;
        /* Table-driven processors: Mix, latency alignment and tails are handled inside */
        fx = true;
        on = on && nd->fx.on;
        ready = d->fx && rata_fx_dsp_type(d->fx) == type;
        break;
    }

    float from = 1.0f, to = 1.0f;
    if (!ready) d->on_fade = 0.0f;
    if (!ready || !fade_step(d, on, step, ctx->sr, &from, &to)) {
        switch (type) {
        case RATA_APROC_AUTOTUNE: rata_proc_autotune_bypass(d); break;
        case RATA_APROC_VIBRATO:  rata_proc_vibrato_bypass(d);  break;
        case RATA_APROC_PITCH:    rata_proc_pitch_bypass(d);    break;
        default:                  if (fx) fx_idle(d);           break;
        }
        return;
    }

    mix = rata_proc_clampf(mix, 0.0f, 1.0f);
    bool keep = ctx->dry_tmp && (mix < 0.9999f || from < 0.9999f || to < 0.9999f);
    if (keep) memcpy(ctx->dry_tmp, lr, step * 2u * sizeof(float));
    switch (type) {
    case RATA_APROC_AUTOTUNE: rata_proc_autotune_process(d, nd, lr, step, ctx);    break;
    case RATA_APROC_VIBRATO:  rata_proc_vibrato_process(d, nd, lr, step, ctx->sr); break;
    case RATA_APROC_PITCH:    rata_proc_pitch_process(d, nd, lr, step);            break;
    default: {
        float in_db, gr_db;
        rata_fx_dsp_process(d->fx, nd, lr, step, ctx->sc);
        if (rata_fx_dsp_meters(d->fx, &in_db, &gr_db)) {
            d->dyn_in_db = in_db;
            if (type == RATA_APROC_COMPRESSOR) d->comp_gr_db = gr_db;
            else                               d->lim_gr_db  = gr_db;
        }
        break;
    }
    }

    /* No clamp here: chained processors keep headroom; Output and encoders clamp. A
       non-finite sample would poison every following node, so those are zeroed. */
    for (uint32_t i = 0; i < step * 2u; ++i) {
        if (!isfinite(lr[i])) lr[i] = 0.0f;
    }
    if (keep) blend_fade(lr, ctx->dry_tmp, step, from * mix, to * mix);
}

uint32_t rata_proc_latency(const RataProcState* d, const RataNode* nd, uint32_t sr)
{
    if (!d || !nd || nd->bypass || nd->kind != RATA_NODE_AUDIO_PROC || !d->fx || !nd->fx.on) return 0u;
    return rata_fx_dsp_type(d->fx) == nd->proc_type ? rata_fx_dsp_latency(d->fx, &nd->fx, sr) : 0u;
}