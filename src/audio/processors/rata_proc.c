#include "rata_proc.h"
#include "../../common/rata_fx.h"

#include <math.h>
#include <string.h>

/* Scalar state only: instance pointers handed over by the engine are kept */
static void init_scalars(RataProcState* d)
{
    d->last_midi      = -1;
    d->tuner_midi     = -1;
    d->notes.note     = -1;
    d->inited         = true;
}

void rata_proc_state_reset(RataProcState* d)
{
    memset(d, 0, sizeof(*d));
    d->last_midi      = -1;
    d->tuner_midi     = -1;
    d->notes.note     = -1;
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
    memset(&d->notes, 0, sizeof(d->notes));
    d->notes.note = -1;
}

void rata_proc_restart(RataProcState* d)
{
    if (d->vib_pitch_l) rata_proc_vibrato_bypass(d);
    if (d->fx) fx_idle(d);
}

/* A sample that is no number would poison every following node: it becomes silence */
static void no_nan(float* x, uint32_t n)
{
    float s[8] = { 0.0f };
    uint32_t i = 0;
    for (; i + 8u <= n; i += 8u) for (int k = 0; k < 8; ++k) s[k] += x[i + (uint32_t)k] * 0.0f;
    for (; i < n; ++i) s[0] += x[i] * 0.0f;
    if ((s[0] + s[1]) + (s[2] + s[3]) + (s[4] + s[5]) + (s[6] + s[7]) == 0.0f) return;
    for (i = 0; i < n; ++i) if (!isfinite(x[i])) x[i] = 0.0f;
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
    case RATA_APROC_VIBRATO:  on = on && nd->vib_on;   ready = d->vib_pitch_l != NULL; mix = nd->vib_mix;   break;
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
        case RATA_APROC_VIBRATO:  rata_proc_vibrato_bypass(d);  break;
        default:                  if (fx) fx_idle(d);           break;
        }
        return;
    }

    mix = rata_proc_clampf(mix, 0.0f, 1.0f);
    bool keep = ctx->dry_tmp && (mix < 0.9999f || from < 0.9999f || to < 0.9999f);
    if (keep) memcpy(ctx->dry_tmp, lr, step * 2u * sizeof(float));
    switch (type) {
    case RATA_APROC_VIBRATO:  rata_proc_vibrato_process(d, nd, lr, step, ctx->sr); break;
    default: {
        float in_db, gr_db;
        rata_fx_dsp_process(d->fx, nd, lr, step, ctx);
        rata_fx_dsp_notes(d->fx, &d->notes);
        if (rata_fx_dsp_meters(d->fx, &in_db, &gr_db)) {
            d->dyn_in_db = in_db;
            if (type == RATA_APROC_COMPRESSOR) d->comp_gr_db = gr_db;
            else                               d->lim_gr_db  = gr_db;
        }
        break;
    }
    }

    /* No clamp here: chained processors keep headroom; Output and encoders clamp. */
    no_nan(lr, step * 2u);
    if (keep) blend_fade(lr, ctx->dry_tmp, step, from * mix, to * mix);
}

void rata_proc_many(RataProcState* const* d, const RataNode* const* nd, float* const* lr, const RataProcCtx* ctx, int count, uint32_t step)
{
    RataFxDsp*      f[RATA_FX_LANES];
    const RataNode* n[RATA_FX_LANES];
    float*          x[RATA_FX_LANES];
    RataProcCtx     c[RATA_FX_LANES];
    RataProcState*  s[RATA_FX_LANES];
    int k = 0;
    if (step == 0u || step > RATA_PROC_MAX_STEP) return;
    for (int l = 0; l < count && l < RATA_FX_LANES; ++l) {
        if (!d[l]->inited || nd[l]->bypass || !nd[l]->fx.on || d[l]->on_fade < 1.0f || !d[l]->fx || rata_fx_dsp_type(d[l]->fx) != nd[l]->proc_type) {
            rata_proc_process(d[l], nd[l], lr[l], step, &ctx[l]);
            continue;
        }
        f[k] = d[l]->fx; n[k] = nd[l]; x[k] = lr[l]; c[k] = ctx[l]; s[k++] = d[l];
    }
    if (k > 0) rata_fx_dsp_many(f, n, x, c, k, step);
    for (int l = 0; l < k; ++l) {
        float in_db, gr_db;
        if (rata_fx_dsp_meters(f[l], &in_db, &gr_db)) {
            s[l]->dyn_in_db = in_db;
            if (n[l]->proc_type == RATA_APROC_COMPRESSOR) s[l]->comp_gr_db = gr_db;
            else                                          s[l]->lim_gr_db  = gr_db;
        }
        no_nan(x[l], step * 2u);
    }
}

uint32_t rata_proc_latency(const RataProcState* d, const RataNode* nd, uint32_t sr)
{
    if (!d || !nd || nd->bypass || nd->kind != RATA_NODE_AUDIO_PROC || !d->fx || !nd->fx.on) return 0u;
    return rata_fx_dsp_type(d->fx) == nd->proc_type ? rata_fx_dsp_latency(d->fx, &nd->fx, sr) : 0u;
}