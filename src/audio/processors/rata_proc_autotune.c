/* Auto-Tune (table-driven): the node around rata_autotune.c. The dry signal of Mix waits as long as
   the corrected one, so both are heard together. */

#include "rata_fx_family.h"
#include "rata_dry.h"
#include "audio/rata_autotune.h"

#include <stdlib.h>

typedef struct Atn {
    uint32_t      sr;
    RataAutotune* core;
    RataNoteSrc   src;
    RataDry       dry;
} Atn;

uint32_t rata_atn_latency(const RataFxSettings* fx, uint32_t sr) { return fx ? rata_autotune_latency(fx->val[RATA_ATN_DELAY], sr) : 0u; }

void* rata_atn_create(uint32_t sr)
{
    Atn* d = (Atn*)calloc(1, sizeof(Atn));
    if (!d) return NULL;
    d->sr = sr;
    d->core = rata_autotune_create(sr);
    if (!d->core || !rata_dry_alloc(&d->dry, rata_autotune_latency(RATA_AUTOTUNE_MAX_MS, sr))) { rata_atn_destroy(d); return NULL; }
    return d;
}

void rata_atn_destroy(void* p)
{
    Atn* d = (Atn*)p;
    if (!d) return;
    rata_autotune_destroy(d->core);
    rata_dry_free(&d->dry);
    free(d);
}

void rata_atn_reset(void* p)
{
    Atn* d = (Atn*)p;
    if (!d) return;
    rata_autotune_reset(d->core);
    rata_notesrc_reset(&d->src);
    rata_dry_clear(&d->dry);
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
    q.delay_ms = v[RATA_ATN_DELAY];
    rata_dry_take(&d->dry, lr, n);
    rata_autotune_process(d->core, &q, lr, n);
    rata_dry_blend(&d->dry, lr, n, rata_autotune_latency(q.delay_ms, d->sr), rata_proc_clampf(v[RATA_ATN_MIX] * 0.01f, 0.0f, 1.0f), rata_coef_ms(15.0f, (float)d->sr));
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
