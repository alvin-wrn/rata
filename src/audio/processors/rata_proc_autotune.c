/* Auto-Tune (table-driven): the node around rata_autotune.c. The dry signal of Mix waits as long as
   the corrected one, so both are heard together. */

#include "rata_fx_family.h"
#include "rata_proc.h"
#include "audio/rata_autotune.h"

#include <stdlib.h>
#include <string.h>

typedef struct Atn {
    uint32_t      sr;
    RataAutotune* core;
    RataNoteSrc   src;
    float*        dry;          /* interleaved ring */
    uint32_t      len, pos;
    float         s_mix;
    bool          s_init;
} Atn;

static int delay_of(const RataFxSettings* fx) { return (int)(rata_proc_clampf(fx->val[RATA_ATN_DELAY], 0.0f, (float)(RATA_AUTOTUNE_DELAYS - 1)) + 0.5f); }

uint32_t rata_atn_latency(const RataFxSettings* fx, uint32_t sr) { return fx ? rata_autotune_latency(delay_of(fx), sr) : 0u; }

void* rata_atn_create(uint32_t sr)
{
    Atn* d = (Atn*)calloc(1, sizeof(Atn));
    if (!d) return NULL;
    d->sr = sr;
    for (d->len = 2048u; d->len < RATA_PROC_MAX_STEP + rata_autotune_latency(RATA_AUTOTUNE_DELAYS - 1, sr); d->len *= 2u) {}
    d->core = rata_autotune_create(sr);
    d->dry  = (float*)calloc((size_t)d->len * 2u, sizeof(float));
    if (!d->core || !d->dry) { rata_atn_destroy(d); return NULL; }
    return d;
}

void rata_atn_destroy(void* p)
{
    Atn* d = (Atn*)p;
    if (!d) return;
    rata_autotune_destroy(d->core);
    free(d->dry);
    free(d);
}

void rata_atn_reset(void* p)
{
    Atn* d = (Atn*)p;
    if (!d) return;
    rata_autotune_reset(d->core);
    rata_notesrc_reset(&d->src);
    memset(d->dry, 0, (size_t)d->len * 2u * sizeof(float));
    d->s_init = false;
}

void rata_atn_process(void* p, const RataNode* nd, float* lr, uint32_t n, const RataProcCtx* ctx)
{
    Atn* d = (Atn*)p;
    if (!d || !nd) return;
    const float* v = nd->fx.val;
    RataAutotuneParams q;
    const bool played = rata_notesrc_step(&d->src, nd, ctx ? ctx->seq : NULL, ctx ? ctx->ext_notes : NULL, lr, n, d->sr, q.notes);
    if (played && v[RATA_ATN_OCTAVE] >= 0.5f) {                 /* the note, in the octave it is sung */
        uint32_t pcs = 0u;
        for (int k = 0; k < 128; ++k) if (q.notes[k >> 5] >> (k & 31) & 1u) pcs |= 1u << (k % 12);
        for (int k = 0; k < 128; ++k) if (pcs >> (k % 12) & 1u) q.notes[k >> 5] |= 1u << (k & 31);
    }
    q.tune     = rata_proc_clampf(v[RATA_ATN_TUNE] * 0.01f, 0.0f, 1.0f);
    q.steady   = rata_proc_clampf(v[RATA_ATN_STEADY] * 0.01f, 0.0f, 1.0f);
    q.speed_ms = v[RATA_ATN_SPEED];
    q.hold     = rata_proc_clampf(v[RATA_ATN_HOLD] * 0.01f, 0.0f, 1.0f);
    q.ref      = v[RATA_ATN_REF];
    q.lo_hz    = v[RATA_ATN_LO];
    q.hi_hz    = v[RATA_ATN_HI];
    q.keep     = v[RATA_ATN_KEEP] >= 0.5f;
    q.formant  = q.keep ? rata_proc_clampf(v[RATA_ATN_FORMANT], -24.0f, 24.0f) : 0.0f;
    q.listen   = (int)(v[RATA_ATN_LISTEN] + 0.5f);
    q.delay    = delay_of(&nd->fx);
    const float    mix = rata_proc_clampf(v[RATA_ATN_MIX] * 0.01f, 0.0f, 1.0f), ks = rata_coef_ms(15.0f, (float)d->sr);
    const uint32_t lat = rata_autotune_latency(q.delay, d->sr), mask = d->len - 1u, at = d->pos;
    if (!d->s_init) { d->s_mix = mix; d->s_init = true; }

    for (uint32_t f = 0; f < n; ++f) {
        uint32_t w = (at + f) & mask;
        d->dry[w * 2u]      = lr[f * 2u];
        d->dry[w * 2u + 1u] = lr[f * 2u + 1u];
    }
    d->pos = (at + n) & mask;
    rata_autotune_process(d->core, &q, lr, n);
    if (mix >= 0.9999f && d->s_mix >= 0.9999f) return;
    for (uint32_t f = 0; f < n; ++f) {
        uint32_t r = (at + f - lat) & mask;
        d->s_mix += (mix - d->s_mix) * ks;
        lr[f * 2u]      = d->dry[r * 2u]      + d->s_mix * (lr[f * 2u]      - d->dry[r * 2u]);
        lr[f * 2u + 1u] = d->dry[r * 2u + 1u] + d->s_mix * (lr[f * 2u + 1u] - d->dry[r * 2u + 1u]);
    }
}

void rata_atn_status(const void* p, RataNoteStatus* o)
{
    const Atn* d = (const Atn*)p;
    RataAutotuneStatus s;
    rata_autotune_status(d->core, &s);
    o->playing = d->src.playing;
    o->note    = s.note;
    o->count   = s.note >= 0 ? 1 : 0;
    o->in      = s.in;
    o->out     = s.out;
    o->shift   = s.shift;
    o->chord   = s.chord;
}
